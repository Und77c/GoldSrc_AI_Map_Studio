#include "release_updates.h"
#include "ui_language.h"
#include "window.h"
#include "map_workspace.h"
#include "services/updates/compiler_install.h"
#include "services/updates/feed.h"
#include "services/compiler/bundled.h"
#include <QFileDialog>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLocale>
#include <QMainWindow>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace gams {
namespace {
QNetworkRequest request(const QUrl& url) {
    QNetworkRequest r(url);
    r.setTransferTimeout(30000);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    r.setMaximumRedirectsAllowed(5);
    r.setRawHeader("User-Agent", "GAMS-Updater");
    r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    return r;
}

void restartForUpdate(QDialog* dialog, QPushButton* restart, QLabel* status, std::shared_ptr<QTemporaryDir> staging,
                      const QByteArray& digest) {
    QWidget* editor = dialog->parentWidget()->window();
    auto canClose = [dialog, editor] {
        QList<Window*> docs;
        if (auto* workspace = dynamic_cast<MapWorkspace*>(editor)) docs = workspace->documents();
        else if (auto* single = dynamic_cast<Window*>(editor)) docs.append(single);
        return !QApplication::activeModalWidget() && !dialog->property("installingCompiler").toBool() &&
               std::none_of(docs.cbegin(), docs.cend(), [](Window* doc) { return doc->busy(); });
    };
    if (!canClose()) {
        status->setText(uiText("请在编译或配置结束后重新检查更新。"));
        return;
    }
    // Each attempt has its own ticket. Cancelling a dirty-document prompt
    // removes this ticket and cannot arm an installation on a later exit.
    auto ticket = std::make_shared<QTemporaryDir>(staging->filePath("restart-XXXXXX"));
    const QString helper = staging->filePath("install_app.ps1");
    if (!ticket->isValid() || (!QFile::exists(helper) && !QFile::copy(":/updates/install_app.ps1", helper))) {
        status->setText(uiText("无法准备更新程序。"));
        return;
    }
    const auto shell = QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/WindowsPowerShell/v1.0/powershell.exe");
    const QStringList args{"-NoLogo", "-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden",
                           "-ExecutionPolicy", "RemoteSigned", "-File", QDir::toNativeSeparators(helper),
                           "-ApplicationPath", QDir::toNativeSeparators(QCoreApplication::applicationFilePath()),
                           "-ParentId", QString::number(QCoreApplication::applicationPid()), "-Sha256",
                           QString::fromLatin1(digest), "-Ticket", QDir::toNativeSeparators(ticket->path())};
    // The helper waits for this process to exit, then checks for approval.
    if (!QProcess::startDetached(shell, args, QDir::tempPath())) {
        status->setText(uiText("无法启动更新程序。"));
        return;
    }
    restart->setEnabled(false);
    auto* poll = new QTimer(dialog);
    QObject::connect(poll, &QTimer::timeout, dialog, [=, attempts = 0]() mutable {
        const bool ready = QFile::exists(ticket->filePath("ready"));
        if (!ready && ++attempts < 150) return;
        poll->stop();
        poll->deleteLater();
        restart->setEnabled(true);
        if (!ready) { status->setText(uiText("无法启动更新程序。")); return; }
        if (!canClose()) { status->setText(uiText("请在编译或配置结束后重新检查更新。")); return; }
        QSaveFile approval(ticket->filePath("approved"));
        if (!approval.open(QIODevice::WriteOnly)) { status->setText(approval.errorString()); return; }
        if (!editor->close()) return;
        if (approval.commit()) {
            ticket->setAutoRemove(false);
            staging->setAutoRemove(false);
        } else {
            QMessageBox::critical(nullptr, uiText("无法准备更新程序。"), approval.errorString());
        }
    });
    poll->start(100);
}

QString byteSize(qint64 bytes) {
    if (bytes < 1000) return QString::number(bytes) + " B";
    return QLocale::c().formattedDataSize(bytes, 2, QLocale::DataSizeSIFormat);
}

QString timeLeft(qint64 seconds) {
    const auto minutes = QString("%1:%2").arg(seconds / 60 % 60, 2, 10, QChar('0'))
                                          .arg(seconds % 60, 2, 10, QChar('0'));
    return seconds < 3600 ? minutes : QString::number(seconds / 3600) + ":" + minutes;
}

void trackDownload(QNetworkReply* reply, QLabel* status, const std::shared_ptr<QSaveFile>& file, qint64 total) {
    // Sample bytes actually written. A timer also refreshes the estimate during network stalls.
    auto* timer = new QTimer(reply);
    QElapsedTimer clock;
    clock.start();
    using Sample = QPair<qint64, qint64>;
    auto refresh = [=, samples = QList<Sample>{{0, 0}}]() mutable {
        const auto now = clock.elapsed();
        const auto done = file->pos();
        while (samples.size() > 1 && samples.at(1).first <= now - 2000)
            samples.removeFirst();
        const auto [start, previous] = samples.constFirst();
        const auto elapsed = now - start;
        const auto received = done - previous;
        QString speed = QStringLiteral("—"), remaining = speed;
        if (elapsed > 0 && (done > 0 || elapsed >= 2000)) {
            speed = byteSize(qRound64(received * 1000. / elapsed)) + "/s";
            if (received > 0)
                remaining = timeLeft(qint64(std::ceil((total - done) * double(elapsed) / (1000. * received))));
        }
        status->setText(uiText("已下载 %1 / %2").arg(byteSize(done), byteSize(total)) + "\n" +
                        uiText("下载速度 %1    预计剩余 %2").arg(speed, remaining));
        if (now > 0) samples.append({now, done});
    };
    refresh();
    QObject::connect(timer, &QTimer::timeout, status, std::move(refresh));
    QObject::connect(reply, &QNetworkReply::finished, timer, &QTimer::stop);
    timer->start(250);
}

void downloadZip(QDialog* dialog, QPushButton* button, QPushButton* restart, QLabel* status, QProgressBar* progress,
                 QNetworkAccessManager* network, const updates::Release& app) {
    auto staging = std::make_shared<QTemporaryDir>(QDir::temp().filePath("GAMS-app-update-XXXXXX"));
    if (!staging->isValid()) { status->setText(staging->errorString()); return; }
    auto file = std::make_shared<QSaveFile>(staging->filePath("package.zip"));
    if (!file->open(QIODevice::WriteOnly)) { status->setText(file->errorString()); return; }
    dialog->setProperty("downloadingApp", true);
    button->setEnabled(false);
    progress->setValue(0);
    progress->show();
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    auto* reply = network->get(request(app.url));
    reply->setReadBufferSize(256 * 1024);
    trackDownload(reply, status, file, app.bytes);
    QObject::connect(dialog, &QDialog::finished, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    auto writeOk = std::make_shared<bool>(true);
    auto drain = [=] {
        if (!*writeOk) return;
        const auto bytes = reply->readAll();
        if (file->pos() + bytes.size() > app.bytes || file->write(bytes) != bytes.size()) {
            *writeOk = false;
            file->cancelWriting();
            reply->abort();
            return;
        }
        hash->addData(bytes);
        progress->setValue(int(file->pos() * 100 / app.bytes));
    };
    QObject::connect(reply, &QIODevice::readyRead, dialog, drain);
    QObject::connect(reply, &QNetworkReply::finished, dialog, [=] {
        dialog->setProperty("downloadingApp", false);
        button->setEnabled(true);
        progress->hide();
        if (reply->error() != QNetworkReply::NoError ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
            file->cancelWriting();
            status->setText(uiText("软件下载失败，请重试。"));
            return;
        }
        drain();
        if (!*writeOk || file->pos() != app.bytes || hash->result().toHex() != app.sha256 || !file->commit()) {
            file->cancelWriting();
            status->setText(uiText("软件包校验或保存失败。"));
            return;
        }
        button->hide();
        restart->show();
        dialog->setProperty("appReady", true);
        status->setText(uiText("更新已校验。请保存地图，然后重启以安装到当前目录。"));
        QObject::connect(restart, &QPushButton::clicked, dialog, [=] {
            restartForUpdate(dialog, restart, status, staging, app.sha256);
        });
    });
}

struct UpdateSources {
    updates::Feed feed;
    QMap<QString, updates::Release> upstream;
    QString appError;
    int remaining{};
};

// A missing or invalid GAMS manifest must not block access to the two compiler projects.
void fetchReleases(QObject* parent, QNetworkAccessManager& network, bool checkApp,
                   std::function<void(const UpdateSources&)> done) {
    auto sources = std::make_shared<UpdateSources>();
    QStringList projects{"SDHLT"};
    if constexpr (sizeof(void*) == 8) projects << "HLTools";
    if (checkApp) projects << "GAMS";
    sources->remaining = projects.size();
    for (const auto& name : projects) {
        const bool app = name == "GAMS";
        const int limit = app ? 65536 : 512 * 1024;
        auto query = request(app ? QUrl(updates::manifestUrl) : updates::compilerApi(name));
        if (!app) {
            query.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
            query.setRawHeader("Accept", "application/vnd.github+json");
        }
        auto* reply = network.get(query);
        reply->setReadBufferSize(limit + 1);
        QTimer::singleShot(15000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
        QObject::connect(reply, &QIODevice::readyRead, reply, [reply, limit] {
            if (reply->bytesAvailable() > limit) reply->abort();
        });
        QObject::connect(reply, &QNetworkReply::finished, parent, [=] {
            reply->deleteLater();
            const bool ok = reply->error() == QNetworkReply::NoError && reply->bytesAvailable() <= limit &&
                            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
            if (app) {
                if (!ok) sources->appError = uiText("无法连接更新服务器。");
                else if (const auto feed = updates::readFeed(reply->readAll())) sources->feed = feed.value();
                else sources->appError = uiText("发布清单验证失败。");
            } else if (ok) {
                auto release = updates::githubCompiler(name, reply->readAll());
                if (!release.packageUrl.isEmpty()) sources->upstream.insert(name, release);
            }
            if (--sources->remaining) return;
            QFile pins(":/updates/compilers.json");
            QList<updates::Release> candidates;
            if (pins.open(QIODevice::ReadOnly)) candidates = updates::pinnedCompilers(pins.readAll());
            candidates += sources->feed.compilers;
            sources->feed.compilers.clear();
            for (const auto& project : projects) {
                if (project == "GAMS") continue;
                auto selected = sources->upstream.value(project);
                // Prefer a signed or embedded digest for a pinned version, never roll back.
                for (const auto& pin : candidates)
                    if (pin.name == project && !pin.packageUrl.isEmpty() &&
                        updates::compilerVersion(pin.version) >= updates::compilerVersion(selected.version))
                        selected = pin;
                if (!selected.packageUrl.isEmpty()) sources->feed.compilers.append(selected);
            }
            done(*sources);
        });
    }
}

Family compilerFamily(const updates::Release& release) {
    return release.name == "SDHLT" ? Family::SDHLT : Family::UnifiedHLTools;
}

bool compilerBusy(QDialog* panel) {
    if (QApplication::activeModalWidget() && QApplication::activeModalWidget() != panel) return true;
    for (auto* widget : QApplication::allWidgets())
        if (auto* doc = dynamic_cast<Window*>(widget); doc && doc->busy()) return true;
    return false;
}

class CompilerRow final : public QWidget {
    QDialog* panel;
    QPointer<Window> owner;
    updates::Release release;
    Family family;
    QString root, downloads;
    QLabel* status = new QLabel;
    QPushButton* online = new QPushButton;
    QPushButton* browser = new QPushButton;
    QPushButton* choose = new QPushButton;
    QPushButton* activate = nullptr;
    QTimer poll;
    QMap<QString, QDateTime> previous;
    std::shared_ptr<CompilerAdapter> job;
    bool useAfterInstall{}, switchToBrowser{};
    QVariantMap activationContext;
    QVariantMap context;

    QString downloadedFile() {
        if (downloads.isEmpty()) return {};
        const auto stem = QFileInfo(release.packageUrl.fileName()).completeBaseName();
        const QRegularExpression match("^" + QRegularExpression::escape(stem) + R"((?: \(\d+\))?\.zip$)",
                                       QRegularExpression::CaseInsensitiveOption);
        const auto files = QDir(downloads).entryInfoList({stem + "*.zip"}, QDir::Files | QDir::NoSymLinks, QDir::Time);
        QString candidate;
        for (const auto& file : files) {
            if (!match.match(file.fileName()).hasMatch() || file.size() != release.bytes) continue;
            const auto path = file.absoluteFilePath();
            if (previous.value(path) != file.lastModified() && candidate.isEmpty()) candidate = path;
            previous.insert(path, file.lastModified());
        }
        return candidate;
    }
    void manual() {
        if (job) {
            switchToBrowser = true;
            job->cancel();
            return;
        }
        previous.clear();
        downloadedFile();
        poll.start(1250);
        const auto opened = QDesktopServices::openUrl(release.url);
        status->setText(uiText("请下载 %1，保留此窗口。保存到系统下载目录后会自动校验并更新，也可选择 ZIP。")
                            .arg(release.packageUrl.fileName()) + "\n" +
                        (opened ? QDir::toNativeSeparators(downloads) : release.url.toString()));
    }
    void activateBundled(const QVariantMap& before, bool preserve) {
        if (!owner || !owner->activateCompilerUpdate(before, family, {}, preserve)) {
            status->setText(uiText("请在编译或配置结束后重新检查更新。"));
            return;
        }
        status->setText(uiText("已安装并启用 %1 %2").arg(release.name, release.version));
        activate->hide();
    }
    void start(const QString& archive = {}) {
        if (job || compilerBusy(panel)) {
            status->setText(uiText("请在编译或配置结束后重新检查更新。"));
            return;
        }
        poll.stop();
        context = owner ? owner->compilerUpdateContext() : QVariantMap{};
        if (useAfterInstall && activationContext != context) useAfterInstall = false;
        online->setEnabled(false);
        choose->setEnabled(false);
        if (activate) activate->setEnabled(false);
        browser->setEnabled(archive.isEmpty());
        panel->setProperty("installingCompiler", panel->property("installingCompiler").toInt() + 1);
        status->setText(archive.isEmpty() ? uiText("正在下载、校验并检测 %1…").arg(release.name)
                                         : uiText("正在检测编译器…"));
        job = adapterFor(family);
        job->architecture = sizeof(void*) == 8 ? ToolArchitecture::X64 : ToolArchitecture::X86;
        auto* watcher = new QFutureWatcher<Result<updates::PreparedToolset>>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher] {
            const auto result = watcher->result();
            watcher->deleteLater();
            const auto adapter = std::exchange(job, {});
            panel->setProperty("installingCompiler", panel->property("installingCompiler").toInt() - 1);
            online->setEnabled(true);
            choose->setEnabled(true);
            browser->setEnabled(true);
            if (activate) activate->setEnabled(true);
            if (!panel->isVisible()) return;
            if (std::exchange(switchToBrowser, false)) { manual(); return; }
            if (adapter->isCancelled()) return;
            if (!result) {
                status->setText(uiText("安装失败：%1").arg(result.error().message) + "\n" +
                                uiText("可打开 GitHub 手动下载 %1，再选择 ZIP。").arg(release.packageUrl.fileName()));
                return;
            }
            if (compilerBusy(panel) || (owner && owner->compilerUpdateContext() != context)) {
                status->setText(uiText("请在编译或配置结束后重新检查更新。"));
                return;
            }
            const auto installed = updates::publishCompiler(result.value(), release, root, *adapter);
            if (!installed) {
                status->setText(uiText("安装失败：%1").arg(installed.error().message));
                return;
            }
            installedState();
            if (useAfterInstall && owner) activateBundled(context, context.value("family") == familyNames[int(family)]);
        });
        watcher->setFuture(archive.isEmpty() ? QtConcurrent::run(updates::downloadCompiler, release, root, job)
                                            : QtConcurrent::run(updates::importCompiler, archive, release, root, job));
    }
    void installedState() {
        online->hide();
        choose->hide();
        browser->hide();
        status->setText(uiText("已安装 %1 %2").arg(release.name, release.version));
    }
  public:
    CompilerRow(QDialog* dialog, Window* window, const updates::Release& r, const QString& destination,
                const QString& downloadDir, bool automatic, bool migrate)
        : QWidget(dialog), panel(dialog), owner(window), release(r), family(compilerFamily(r)),
          root(destination), downloads(downloadDir), useAfterInstall(migrate),
          activationContext(window ? window->compilerUpdateContext() : QVariantMap{}) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 4, 0, 4);
        const auto current = activeToolset(family, root);
        const auto installed = updates::compilerVersion(current.version);
        const auto target = updates::compilerVersion(r.version);
        const bool ready = installed >= target && updates::hasInstalledCompiler(*adapterFor(family), root, current.directory);
        online->setText(uiText("更新内置 %1 到 %2").arg(r.name, r.version));
        online->setObjectName("updateBundled" + r.name);
        layout->addWidget(online);
        if (owner) {
            activate = new QPushButton(uiText("安装并使用 %1 %2").arg(r.name, ready ? current.version : r.version));
            layout->addWidget(activate);
            connect(activate, &QPushButton::clicked, this, [this] {
                if (!owner || compilerBusy(panel)) return;
                if (!online->isHidden()) {
                    useAfterInstall = true;
                    activationContext = owner->compilerUpdateContext();
                    start();
                } else {
                    const auto before = owner->compilerUpdateContext();
                    activateBundled(before, before.value("family") == familyNames[int(family)]);
                }
            });
        }
        auto* actions = new QHBoxLayout;
        layout->addLayout(actions);
        browser->setText(uiText("打开 %1 GitHub 手动下载").arg(r.name));
        browser->setObjectName("github" + r.name);
        choose->setText(uiText("选择已下载的 ZIP…"));
        choose->setObjectName("import" + r.name);
        actions->addWidget(browser);
        actions->addWidget(choose);
        status->setTextFormat(Qt::PlainText);
        status->setObjectName("compilerStatus" + r.name);
        status->setWordWrap(true);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(status);
        if (ready) {
            release.version = current.version;
            installedState();
            if (automatic && migrate) activateBundled(owner->compilerUpdateContext(), true);
            return;
        }
        if (installed > target) {
            setEnabled(false);
            status->setText(uiText("已安装 %1 %2").arg(r.name, current.version));
            return;
        }
        connect(online, &QPushButton::clicked, this, [this, migrate] { useAfterInstall = migrate; start(); });
        connect(browser, &QPushButton::clicked, this, &CompilerRow::manual);
        connect(choose, &QPushButton::clicked, this, [this] {
            const auto path = QFileDialog::getOpenFileName(this, release.packageUrl.fileName(), downloads, "ZIP (*.zip)");
            if (!path.isEmpty()) start(path);
        });
        connect(&poll, &QTimer::timeout, this, [this] {
            if (compilerBusy(panel)) return;
            const auto path = downloadedFile();
            if (!path.isEmpty()) start(path);
        });
        connect(panel, &QDialog::finished, this, [this] { poll.stop(); if (job) job->cancel(); });
        if (automatic) QTimer::singleShot(0, this, [this] { start(); });
    }
    ~CompilerRow() override { if (job) job->cancel(); }
};

QLabel* fallbackLabel(const updates::Release& release) {
    auto* label = new QLabel(uiText("未能确认 %1 最新版，使用已知版本 %2。").arg(release.name, release.version));
    label->setWordWrap(true);
    return label;
}

class UpdateChecks final : public QObject {
  public:
    explicit UpdateChecks(bool automatic) : QObject(qApp) {
        if (automatic) {
            QTimer::singleShot(2500, this, [this] { check(false); });
            auto* timer = new QTimer(this);
            connect(timer, &QTimer::timeout, this, [this] { check(false); });
            timer->start(6 * 60 * 60 * 1000);
        }
    }
    void attach(QMainWindow& owner, QAction& action) {
        connect(&action, &QAction::triggered, this, [this, &owner] { window = &owner; check(true); });
    }
  private:
    QPointer<QMainWindow> window;
    QNetworkAccessManager network;
    QSettings settings{QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio"};
    QPointer<QDialog> panel;
    bool fetching{}, manual{};

    void check(bool byUser) {
        if (!byUser || !window) {
            window = qobject_cast<QMainWindow*>(QApplication::activeWindow());
            if (!window)
                for (auto* widget : QApplication::topLevelWidgets())
                    if (auto* main = qobject_cast<QMainWindow*>(widget); main && main->isVisible()) { window = main; break; }
        }
        if (auto* workspace = dynamic_cast<MapWorkspace*>(window.data())) window = workspace->activeDocument();
        if (!window) return;
        if (panel && byUser) {
            panel->raise();
            panel->activateWindow();
            return;
        }
        manual |= byUser;
        if (byUser) window->statusBar()->showMessage(uiText("正在检查更新…"), 30000);
        if (fetching) return;
        fetching = true;
        fetchReleases(this, network, true, [this](const UpdateSources& sources) {
            fetching = false;
            const bool requested = std::exchange(manual, false);
            if (!window) return;
            if (requested) window->statusBar()->clearMessage();
            show(sources, requested);
        });
    }

    void show(const UpdateSources& sources, bool requested) {
        const auto& feed = sources.feed;
        const bool newApp = updates::shouldNotify(feed.app.revision, GAMS_RELEASE_REVISION,
                                                   settings.value("updates/seen/GAMS").toInt());
        QPointer<Window> owner = dynamic_cast<Window*>(window.data());
        const auto context = owner ? owner->compilerUpdateContext() : QVariantMap{};
        const auto profile = context.value("profile").toString();
        const auto managed = settings.value("updates/managedToolsets").toMap().value(profile).toMap();
        const auto root = updates::compilerInstallRoot(QCoreApplication::applicationDirPath());
        const bool automatic = !requested && settings.value("updates/autoInstall", true).toBool();
        QList<updates::Release> compilers;
        QSet<QString> migrate, pending;
        for (const auto& r : feed.compilers) {
            const bool legacy = owner && managed.value("name") == r.name &&
                !managed.value("path").toString().isEmpty() && context.value("tools") == managed.value("path") &&
                context.value("family") == managed.value("family");
            const auto installed = activeToolset(compilerFamily(r), root);
            const auto version = updates::compilerVersion(r.version);
            const bool newer = version > updates::compilerVersion(installed.version);
            if (legacy && version > updates::compilerVersion(managed.value("version").toString())) migrate.insert(r.name);
            if (automatic && (migrate.contains(r.name) || (newer && !installed.directory.isEmpty())))
                pending.insert(r.name);
            const auto seen = settings.value("updates/seenVersion/" + r.name).toString();
            if (requested || pending.contains(r.name) || (newer && version > updates::compilerVersion(seen)))
                compilers.append(r);
        }
        if (!requested && !newApp && compilers.isEmpty()) return;
        if (panel) {
            if (panel->property("downloadingApp").toBool() || panel->property("installingCompiler").toBool() ||
                panel->property("appReady").toBool()) return;
            panel->close();
        }
        panel = new QDialog(window);
        panel->setAttribute(Qt::WA_DeleteOnClose);
        panel->setWindowTitle(uiText("软件和编译器更新"));
        auto* layout = new QVBoxLayout(panel);
        if (feed.app.revision > GAMS_RELEASE_REVISION) {
            addAppUpdateControls(*panel, *layout, network, feed.app);
        } else if (requested) {
            layout->addWidget(new QLabel(sources.appError.isEmpty() ? uiText("GAMS 已是当前发布版本。") : sources.appError));
        }
        auto* autoInstall = new QCheckBox(uiText("自动更新由 GAMS 安装的内置工具组"));
        autoInstall->setChecked(settings.value("updates/autoInstall", true).toBool());
        autoInstall->setVisible(!compilers.isEmpty());
        layout->addWidget(autoInstall);
        connect(autoInstall, &QCheckBox::toggled, panel, [this](bool on) { settings.setValue("updates/autoInstall", on); });
        for (const auto& r : compilers) {
            if (!sources.upstream.contains(r.name)) layout->addWidget(fallbackLabel(r));
            layout->addWidget(new CompilerRow(panel, owner, r, root, QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                              pending.contains(r.name), migrate.contains(r.name)));
            const auto key = "updates/seenVersion/" + r.name;
            if (updates::compilerVersion(r.version) > updates::compilerVersion(settings.value(key).toString()))
                settings.setValue(key, r.version);
        }
        auto* close = new QPushButton(uiText("关闭"));
        layout->addWidget(close);
        connect(close, &QPushButton::clicked, panel, &QDialog::accept);
        panel->show();
        if (newApp) settings.setValue("updates/seen/GAMS", feed.app.revision);
    }
};
}

void addCompilerUpdateControls(QDialog& dialog, QVBoxLayout& layout, const updates::Release& release,
                               const QString& root, const QString& downloads) {
    layout.addWidget(new CompilerRow(&dialog, nullptr, release, root, downloads, false, false));
}

void showCompilerUpdates(QWidget* parent) {
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("在线更新编译器…"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* status = new QLabel(uiText("正在检查更新…"));
    layout->addWidget(status);
    QNetworkAccessManager network;
    fetchReleases(&dialog, network, false, [&](const UpdateSources& sources) {
        status->setText(uiText("编译器安装目录") + "\n" + QDir::toNativeSeparators(
                            updates::compilerInstallRoot(QCoreApplication::applicationDirPath())));
        for (const auto& r : sources.feed.compilers) {
            if (!sources.upstream.contains(r.name)) layout->addWidget(fallbackLabel(r));
            addCompilerUpdateControls(dialog, *layout, r, updates::compilerInstallRoot(QCoreApplication::applicationDirPath()),
                                      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
        }
        dialog.adjustSize();
    });
    dialog.exec();
}

void addAppUpdateControls(QDialog& dialog, QVBoxLayout& layout, QNetworkAccessManager& network,
                          const updates::Release& app) {
    layout.addWidget(new QLabel(uiText("GAMS 新版 %1").arg(app.version)));
    auto* download = new QPushButton(uiText("下载软件更新"));
    auto* restart = new QPushButton(uiText("重启并安装更新"));
    download->setObjectName("downloadAppUpdate");
    restart->setObjectName("restartAppUpdate");
    restart->hide();
    auto* status = new QLabel;
    status->setObjectName("appDownloadStatus");
    const auto example = uiText("下载速度 %1    预计剩余 %2").arg("999.99 MB/s", "99:59:59");
    status->setMinimumWidth(status->fontMetrics().horizontalAdvance(example) + 12);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    auto* progress = new QProgressBar;
    progress->hide();
    layout.addWidget(download);
    layout.addWidget(restart);
    layout.addWidget(progress);
    layout.addWidget(status);
    QObject::connect(download, &QPushButton::clicked, &dialog, [=, &dialog, &network] {
        downloadZip(&dialog, download, restart, status, progress, &network, app);
    });
}
void enableReleaseUpdates(QMainWindow& window, QAction& action, bool automatic) {
    static QPointer<UpdateChecks> checks;
    if (!checks) checks = new UpdateChecks(automatic);
    checks->attach(window, action);
}
}
