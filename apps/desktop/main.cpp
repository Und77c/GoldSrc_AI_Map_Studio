#include "window.h"
#include "diagnostics.h"
#include "map_workspace.h"
#include "ui_language.h"
#include "view_renderer.h"
#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QPointer>
#include <QTemporaryDir>
#include <QTimer>
#include <QStandardPaths>
#include "vulkan_defaults.h"
#include "hardware_profile.h"
#include <QDebug>
#ifdef GAMS_VIEWPORT_LAB
#include <QDir>
#include <QMessageBox>
#endif

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    // Leave QWidget composition to Qt. Forcing a second Vulkan context here
    // retains native handles across windows. The 3D backend is selected independently.
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/gams.png")));
    app.setApplicationVersion(QStringLiteral(GAMS_RELEASE_VERSION));
    QTemporaryDir smokeSettings;
#ifdef GAMS_VIEWPORT_LAB
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/test-profile");
#endif
    if (app.arguments().contains("--smoke-test")) {
        if (!smokeSettings.isValid()) return 1;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, smokeSettings.path());
    }
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
#if defined(Q_OS_WIN) && !defined(GAMS_VIEWPORT_LAB)
    if (gams::hardware::firstRun(settings)) {
        const auto report=gams::hardware::measure(app.primaryScreen());
        const bool applied=gams::hardware::initialize(settings,report);
        if (app.arguments().contains("--smoke-test"))
            qInfo().noquote() << gams::hardware::summary(report)
                << "applied" << applied << "preset" << settings.value("editor/render/preset",-1).toInt()
                << "suggested" << settings.value("editor/render/initialRecommendation",-1).toInt()
                << "probe_ms" << report.elapsedMs;
    }
    gams::upgradeVulkanDefaults(settings);
#endif
    gams::loadUiLanguage(settings);
    app.setProperty("gamsAutomaticUpdateChecks", !app.arguments().contains("--smoke-test"));
#ifdef GAMS_VIEWPORT_LAB
    app.setProperty("gamsAutomaticUpdateChecks",false);
#endif
    std::optional<gams::diagnostics::Session> session;
#if defined(Q_OS_WIN) && !defined(GAMS_VIEWPORT_LAB)
    const auto local = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!local.isEmpty() && !app.arguments().contains("--smoke-test"))
        session.emplace(local + "/diagnostics");
#endif
    auto start = gams::MapWorkspace::Start::Blank;
#ifndef GAMS_VIEWPORT_LAB
    if (!app.arguments().contains("--smoke-test") && !app.arguments().contains("--run-map"))
        start = gams::MapWorkspace::Start::Choose;
#endif
    auto* window = new gams::MapWorkspace(start);
    QPointer<gams::MapWorkspace> liveWindow(window);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    if (start==gams::MapWorkspace::Start::Choose && app.arguments().size()>1)
        QTimer::singleShot(0, window, [window, args = app.arguments().mid(1)] { window->openStartupMaps(args); });
    if (session && !session->previous.isEmpty())
        QTimer::singleShot(0, window, [window, incident = session->previous] {
            gams::diagnostics::showReport(window, incident);
        });
#ifdef GAMS_VIEWPORT_LAB
    if (app.arguments().contains("--lab-demo")) {
        const auto dir=QDir(app.applicationDirPath()).filePath("viewport-demo");
        auto project=window->activeDocument()->openProject(QDir(dir).filePath("project.gams"));
        if (!project) {
            QMessageBox::warning(window,"3D 对照测试",project.error().message);
        } else {
            app.setProperty("viewportDemoDirectory",dir);
            auto* action=window->activeDocument()->findChild<QAction*>("openViewportLab");
            if (action) QTimer::singleShot(0,action,&QAction::trigger);
        }
    }
#endif
    if (app.arguments().contains("--run-map"))
        QTimer::singleShot(0, window->findChild<QAction*>("compileEditorDraft"), &QAction::trigger);
    if (app.arguments().contains("--smoke-test"))
        QTimer::singleShot(80, window, [&app, window] {
            const bool iconLoaded = !window->windowIcon().pixmap(16, 16).isNull();
            app.exit(window->isVisible() && iconLoaded ? 0 : 1);
        });
    const int result = app.exec();
    delete liveWindow.data();
    return result;
}
