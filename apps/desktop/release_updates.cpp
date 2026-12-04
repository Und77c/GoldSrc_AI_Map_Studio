#include "release_updates.h"
#include "ui_language.h"
#include "window.h"
#include "map_workspace.h"
#include "services/updates/compiler_install.h"
#include "services/updates/feed.h"
#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QLabel>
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
#include <memory>
#include <utility>

namespace gams {
namespace {
QNetworkRequest request(const QUrl& url) {
    QNetworkRequest r(url);
    r.setTransferTimeout(30000);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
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

void downloadZip(QDialog* dialog, QPushButton* button, QPushButton* restart, QLabel* status, QProgressBar* progress,
                 QNetworkAccessManager* network, const updates::Release& app) {
    auto staging = std::make_shared<QTemporaryDir>(QDir::temp().filePath("GAMS-app-update-XXXXXX"));
    if (!staging->isValid()) { status->setText(staging->errorString()); return; }
    auto file = std::make_shared<QSaveFile>(staging->filePath("package.zip"));
    if (!file->open(QIODevice::WriteOnly)) { status->setText(file->errorString()); return; }
    dialog->setProperty("downloadingApp", true);
    button->setEnabled(false);
    status->setText(uiText("正在下载并校验软件包…"));
    progress->setValue(0);
    progress->show();
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    auto* reply = network->get(request(app.url));
    reply->setReadBufferSize(256 * 1024);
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
        auto* reply = network.get(request(QUrl(QString::fromLatin1(updates::baseUrl) + "latest.json")));
        reply->setReadBufferSize(65537);
        connect(reply, &QIODevice::readyRead, reply, [reply] {
            if (reply->bytesAvailable() > 65536) reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            reply->deleteLater();
            fetching = false;
            const bool requested = std::exchange(manual, false);
            if (!window) return;
            if (reply->error() != QNetworkReply::NoError ||
                reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
                if (requested) window->statusBar()->showMessage(uiText("无法连接更新服务器。"), 12000);
                return;
            }
            const auto feed = updates::readFeed(reply->readAll());
            if (!feed) {
                if (requested) window->statusBar()->showMessage(uiText("发布清单验证失败。"), 12000);
                return;
            }
            if (requested) window->statusBar()->clearMessage();
            show(feed.value(), requested);
        });
    }

    void show(const updates::Feed& feed, bool requested) {
        const auto seen = [&](const updates::Release& r) { return settings.value("updates/seen/" + r.name).toInt(); };
        // The signed software feed currently distributes the Windows x64 package.
        constexpr bool acceptsAppPackage = sizeof(void*) == 8;
        const bool newApp = acceptsAppPackage && updates::shouldNotify(feed.app.revision, GAMS_RELEASE_REVISION, seen(feed.app));
        QPointer<Window> owner = dynamic_cast<Window*>(window.data());
        const auto context = owner ? owner->compilerUpdateContext() : QVariantMap{};
        const auto profile = context.value("profile").toString();
        const auto managed = settings.value("updates/managedToolsets").toMap().value(profile).toMap();
        auto follows = [&](const updates::Release& r) {
            return owner && !r.packageUrl.isEmpty() && managed.value("name").toString() == r.name &&
                   context.value("tools") == managed.value("path") && context.value("family") == managed.value("family");
        };
        auto pending = [&](const updates::Release& r) {
            return follows(r) && settings.value("updates/autoInstall", true).toBool() &&
                   r.revision > managed.value("revision").toInt();
        };
        QList<updates::Release> compilers;
        for (const auto& r : feed.compilers)
            if (requested || pending(r) || updates::shouldNotify(r.revision, 0, seen(r))) compilers.append(r);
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
        if (acceptsAppPackage && feed.app.revision > GAMS_RELEASE_REVISION) {
            addAppUpdateControls(*panel, *layout, network, feed.app);
        } else if (requested) {
            layout->addWidget(new QLabel(acceptsAppPackage ? uiText("GAMS 已是当前发布版本。")
                                                          : uiText("请从项目发布页下载 Windows x86 更新包。")));
        }
        auto* tools = new QWidget;
        auto* rows = new QVBoxLayout(tools);
        rows->setContentsMargins(0, 0, 0, 0);
        layout->addWidget(tools);
        auto* autoInstall = new QCheckBox(uiText("自动更新当前配置中由 GAMS 安装的工具组"));
        autoInstall->setChecked(settings.value("updates/autoInstall", true).toBool());
        autoInstall->setVisible(owner && !compilers.isEmpty());
        rows->addWidget(autoInstall);
        connect(autoInstall, &QCheckBox::toggled, panel, [this](bool on) { settings.setValue("updates/autoInstall", on); });
        auto* installStatus = new QLabel;
        installStatus->setTextFormat(Qt::PlainText);
        installStatus->setWordWrap(true);
        layout->addWidget(installStatus);
        const auto root = updates::compilerInstallRoot(QCoreApplication::applicationDirPath());
        if (owner && std::any_of(compilers.cbegin(), compilers.cend(), [](const updates::Release& r) {
                return !r.packageUrl.isEmpty();
            })) {
            auto* destination = new QLabel(uiText("编译器安装目录") + "\n" + QDir::toNativeSeparators(root));
            destination->setTextFormat(Qt::PlainText);
            destination->setWordWrap(true);
            destination->setTextInteractionFlags(Qt::TextSelectableByMouse);
            rows->addWidget(destination);
        }
        for (const auto& r : compilers) {
            auto* link = new QPushButton(uiText("查看 %1 %2 的官方发布说明").arg(r.name, r.version));
            rows->addWidget(link);
            connect(link, &QPushButton::clicked, panel, [url = r.url] { QDesktopServices::openUrl(url); });
            if (!owner || r.packageUrl.isEmpty()) continue;
            const auto next = r.name == "SDHLT" ? Family::SDHLT : Family::UnifiedHLTools;
            auto* install = new QPushButton(uiText("安装并使用 %1 %2").arg(r.name, r.version));
            rows->addWidget(install);
            const auto installedDirectory = managed.value("path").toString();
            const bool tracked = follows(r);
            const int installedRevision = managed.value("revision").toInt();
            if (tracked && (installedRevision > r.revision ||
                            (installedRevision == r.revision &&
                             updates::hasInstalledCompiler(*adapterFor(next), root, installedDirectory)))) {
                install->setText(uiText("已安装 %1 %2").arg(r.name, managed.value("version").toString()));
                install->setEnabled(false);
                continue;
            }
            auto start = [=, this](bool automatic) {
                const auto atStart = owner ? owner->compilerUpdateContext() : QVariantMap{};
                if (!owner || profile != atStart.value("profile").toString() || (automatic && atStart != context) ||
                    owner->busy() || QApplication::activeModalWidget()) {
                    installStatus->setText(uiText("请在编译或配置结束后重新检查更新。"));
                    return;
                }
                tools->setEnabled(false);
                panel->setProperty("installingCompiler", true);
                installStatus->setText(uiText("正在下载、校验并检测 %1…").arg(r.name));
                const auto adapter = adapterFor(next);
                const bool preserveOverrides = automatic ||
                    (tracked && atStart.value("tools").toString() == installedDirectory &&
                     atStart.value("family").toString() == familyNames[int(next)]);
                auto* watcher = new QFutureWatcher<Result<updates::PreparedToolset>>(panel);
                connect(panel, &QDialog::finished, watcher, [adapter] { adapter->cancel(); });
                connect(panel, &QObject::destroyed, watcher, [adapter] { adapter->cancel(); });
                connect(watcher, &QFutureWatcherBase::finished, panel, [=, this] {
                    const auto result = watcher->result();
                    watcher->deleteLater();
                    tools->setEnabled(true);
                    panel->setProperty("installingCompiler", false);
                    if (adapter->isCancelled()) return;
                    if (!result) {
                        installStatus->setText(uiText("安装失败：%1").arg(result.error().message));
                        return;
                    }
                    if (!owner || !owner->activateCompilerUpdate(atStart, next, result.value().directory, preserveOverrides)) {
                        installStatus->setText(uiText("请在编译或配置结束后重新检查更新。"));
                        return;
                    }
                    result.value().storage->setAutoRemove(false);
                    auto states = settings.value("updates/managedToolsets").toMap();
                    states.insert(profile, QVariantMap{{"name", r.name}, {"version", r.version}, {"revision", r.revision},
                                                       {"family", familyNames[int(next)]}, {"path", result.value().directory}});
                    settings.setValue("updates/managedToolsets", states);
                    installStatus->setText(uiText("已安装并启用 %1 %2").arg(r.name, r.version) + "\n" + result.value().directory);
                    install->setEnabled(false);
                });
                watcher->setFuture(QtConcurrent::run(updates::downloadCompiler, r, root, adapter));
            };
            connect(install, &QPushButton::clicked, panel, [start] { start(false); });
            if (!requested && pending(r)) QTimer::singleShot(0, panel, [start] { start(true); });
        }
        auto* close = new QPushButton(uiText("关闭"));
        layout->addWidget(close);
        connect(close, &QPushButton::clicked, panel, &QDialog::accept);
        panel->show();
        if (newApp) settings.setValue("updates/seen/GAMS", feed.app.revision);
        for (const auto& r : compilers)
            if (r.revision > seen(r)) settings.setValue("updates/seen/" + r.name, r.revision);
    }
};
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
