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
#include <QFileDialog>
#include <QLabel>
#include <QMainWindow>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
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

void downloadZip(QDialog* dialog, QPushButton* button, QLabel* status, QProgressBar* progress,
                 QNetworkAccessManager* network, const updates::Release& app) {
    const QString path = QFileDialog::getSaveFileName(dialog, uiText("保存新版软件包"), app.url.fileName(), "ZIP (*.zip)");
    if (path.isEmpty()) return;
    auto file = std::make_shared<QSaveFile>(path);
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
    auto drain = [=] {
        const auto bytes = reply->readAll();
        if (file->pos() + bytes.size() > app.bytes || file->write(bytes) != bytes.size()) {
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
        if (file->pos() != app.bytes || hash->result().toHex() != app.sha256 || !file->commit()) {
            file->cancelWriting();
            status->setText(uiText("软件包校验或保存失败。"));
            return;
        }
        status->setText(uiText("软件包已校验。解压后运行 gams.exe。") + "\n" + path);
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
            if (panel->property("downloadingApp").toBool() || panel->property("installingCompiler").toBool()) return;
            panel->close();
        }
        panel = new QDialog(window);
        panel->setAttribute(Qt::WA_DeleteOnClose);
        panel->setWindowTitle(uiText("软件和编译器更新"));
        auto* layout = new QVBoxLayout(panel);
        if (acceptsAppPackage && feed.app.revision > GAMS_RELEASE_REVISION) {
            layout->addWidget(new QLabel(uiText("GAMS 新版 %1").arg(feed.app.version)));
            auto* save = new QPushButton(uiText("保存新版软件包"));
            auto* status = new QLabel;
            status->setTextFormat(Qt::PlainText);
            status->setWordWrap(true);
            auto* progress = new QProgressBar;
            progress->hide();
            layout->addWidget(save);
            layout->addWidget(progress);
            layout->addWidget(status);
            connect(save, &QPushButton::clicked, panel, [this, save, status, progress, app = feed.app] {
                downloadZip(panel, save, status, progress, &network, app);
            });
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
void enableReleaseUpdates(QMainWindow& window, QAction& action, bool automatic) {
    static QPointer<UpdateChecks> checks;
    if (!checks) checks = new UpdateChecks(automatic);
    checks->attach(window, action);
}
}
