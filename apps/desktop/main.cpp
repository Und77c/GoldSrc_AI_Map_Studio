#include "window.h"
#include "map_workspace.h"
#include "ui_language.h"
#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QTemporaryDir>
#include <QTimer>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/gams.png")));
    app.setApplicationVersion(QStringLiteral(GAMS_RELEASE_VERSION));
    QTemporaryDir smokeSettings;
    if (app.arguments().contains("--smoke-test")) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, smokeSettings.path());
    }
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    gams::loadUiLanguage(settings);
    app.setProperty("gamsAutomaticUpdateChecks", !app.arguments().contains("--smoke-test"));
    auto* window = new gams::MapWorkspace;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->show();
    if (app.arguments().contains("--run-map"))
        QTimer::singleShot(0, window->findChild<QAction*>("compileEditorDraft"), &QAction::trigger);
    if (app.arguments().contains("--smoke-test"))
        QTimer::singleShot(80, window, [&app, window] {
            const bool iconLoaded = !window->windowIcon().pixmap(16, 16).isNull();
            app.exit(window->isVisible() && iconLoaded ? 0 : 1);
        });
    return app.exec();
}
