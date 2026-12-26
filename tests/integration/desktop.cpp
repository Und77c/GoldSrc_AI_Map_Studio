#include "apps/desktop/window.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/release_updates.h"
#include "services/updates/compiler_install.h"
#include <QtCore/private/qzipwriter_p.h>
#include <QBuffer>
#include <QDesktopServices>
#include <QTextBrowser>
#include "apps/desktop/history_log.h"
#include "apps/desktop/compile_options.h"
#include "apps/desktop/game_fgd_profiles.h"
#include "apps/desktop/bsp_assets.h"
#include "apps/desktop/map_editor.h"
#include "core/map_core/source.h"
#include "services/compiler/snapshot.h"
#include "services/compiler/map_diagnostics.h"
#include "tests/fixtures/synthetic.h"
#include "tests/fixtures/leaf_ranking.h"
#include "tests/fixtures/light_styles.h"
#include "tests/fixtures/face_geometry.h"
#include "tests/fixtures/t_junction.h"
#include <QApplication>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QElapsedTimer>
#include <QGroupBox>
#include <QJsonDocument>
#include <QMenu>
#include <QProcess>
#include <QRadioButton>
#include <QDoubleSpinBox>
#include <QColorDialog>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollBar>
#include <QStatusBar>
#include <QStyleHints>
#include <QScrollArea>
#include <QDirIterator>
#include <QTemporaryDir>
#include <QThread>
#include <QToolBar>
#include <QTextTable>
#include <QTextBlock>
#include <gtest/gtest.h>
#include <QCryptographicHash>
#include <QTest>
#include <QtEndian>
using namespace gams;
namespace {
bool wait(Window& w) {
    QElapsedTimer clock;
    clock.start();
    while (w.busy() && clock.elapsed() < 15000) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return !w.busy();
}
void probeConfiguredTools(Window& window, QString& report) {
    QTimer::singleShot(0, &window, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto dismiss = qScopeGuard([&] { d->reject(); });
        EXPECT_EQ(d->findChild<QPushButton*>("updateBundledCompilers")->text(), "在线更新编译器…");
        EXPECT_FALSE(d->findChild<QPushButton*>("updateCompiler"));
        auto* probe = d->findChild<QPushButton*>("probeConfiguredCompilers");
        auto* results = d->findChild<QPlainTextEdit*>("configurationProbeResults");
        ASSERT_TRUE(probe && probe->isVisible() && results);
        probe->click();
        ASSERT_TRUE(wait(window));
        report = results->toPlainText();
    });
    window.findChild<QAction*>("configureCompiler")->trigger();
    ASSERT_FALSE(report.isEmpty());
}
} // namespace
TEST(Desktop, ToolsMenuOpensIndependentReusableWindows) {
    Window window;
    window.show();
    auto* map = window.centralWidget();
    auto* bar = window.findChild<QToolBar*>("mapFileBar");
    auto* menu = window.findChild<QMenu*>("studioToolsMenu");
    ASSERT_TRUE(map && bar && menu);
    QList<QWidget*> opened;
    auto check = [&](QAction* action) {
        const auto id = action->objectName().sliced(5);
        auto* content = window.findChild<QWidget*>(id);
        ASSERT_TRUE(content);
        action->trigger();
        auto* dialog = qobject_cast<QDialog*>(content->window());
        ASSERT_TRUE(dialog);
        EXPECT_TRUE(content->isVisible());
        EXPECT_FALSE(dialog->isModal());
        EXPECT_EQ(dialog->windowTitle(), action->text());
        EXPECT_FALSE(opened.contains(dialog));
        opened << dialog;
        dialog->resize(dialog->size() + QSize(12, 8));
        const auto size = dialog->size();
        dialog->close();
        EXPECT_TRUE(dialog->isHidden());
        action->trigger();
        EXPECT_EQ(content->window(), dialog);
        EXPECT_EQ(dialog->size(), size);
        EXPECT_TRUE(map->isVisible() && bar->isVisible());
    };
    const QMap<QString, QStringList> groups{
        {"编译与检查", {"编译历史", "检查报告"}}};
    for (auto* action : menu->actions()) {
        if (action->menu()) {
            QStringList entries;
            for (auto* tool : action->menu()->actions()) {
                entries << tool->text();
                check(tool);
            }
            EXPECT_EQ(entries, groups.value(action->text()));
        } else if (action->objectName().startsWith("open_")) {
            check(action);
        }
    }
    ASSERT_EQ(opened.size(), 4);
    for (auto* id : {"open_console", "open_wadBrowser", "open_projectExplorer", "open_mapStudio", "open_toolDetection"})
        EXPECT_FALSE(window.findChild<QAction*>(id)) << id;
    auto* dock = window.findChild<QDockWidget*>("editorMessages");
    ASSERT_TRUE(dock);
    EXPECT_EQ(dock->widget(), window.findChild<QPlainTextEdit*>("console"));
    for (auto* dialog : opened) EXPECT_TRUE(dialog->isVisible());
    auto* issues = window.findChild<QListWidget*>("issues");
    ASSERT_TRUE(issues);
    auto* last = opened.last();
    ASSERT_TRUE(QTest::qWaitFor([&] { return QApplication::activeWindow() == last; }));
    QTest::keyClick(last, Qt::Key_F2);
    EXPECT_TRUE(last->isHidden());
    EXPECT_TRUE(map->isVisible());
    window.findChild<QAction*>("showBuildIssues")->trigger();
    EXPECT_TRUE(issues->isVisible());
    EXPECT_GT(issues->viewport()->height(), 60);
    EXPECT_TRUE(opened.contains(issues->window()));
    const auto screenshots = qEnvironmentVariable("GAMS_TOOL_PAGE_SCREENSHOTS");
    if (!screenshots.isEmpty()) {
        EXPECT_TRUE(issues->window()->grab().save(QDir(screenshots).filePath("build-diagnostics.png")));
        auto* studio = window.findChild<QWidget*>("mapStudio");
        EXPECT_TRUE(studio->window()->grab().save(QDir(screenshots).filePath("entity-studio.png")));
    }
}
TEST(Desktop, CompilerConfigurationProbesPendingSelectionWithoutSaving) {
    Window window;
    // Old test profiles still resolve their selected family without listing it for new users.
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    window.show();
    auto* original = window.findChild<QLineEdit*>("toolDir");
    const auto before = original->text();
    bool visited = false;
    QTimer::singleShot(0, &window, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto dismiss = qScopeGuard([&] { d->reject(); });
        visited = true;
        d->findChild<QPushButton*>("advancedCompilerSettings")->click();
        for (int i = 0; i < 4; ++i)
            d->findChild<QLineEdit*>("programPath" + stageNames[i])->setText(MockAdapter().resolveProgram(Stage(i), MOCK_DIR));
        d->findChild<QPushButton*>("backToMainCompiler")->click();
        auto* probe = d->findChild<QPushButton*>("probeConfiguredCompilers");
        auto* results = d->findChild<QPlainTextEdit*>("configurationProbeResults");
        ASSERT_TRUE(probe && probe->isVisible() && results);
        probe->click();
        ASSERT_TRUE(wait(window));
        EXPECT_TRUE(probe->isEnabled());
        for (auto name : {"gams_mock_csg", "gams_mock_bsp", "gams_mock_vis", "gams_mock_rad"})
            EXPECT_TRUE(results->toPlainText().contains(name)) << results->toPlainText().toStdString();
        probe->click();
        d->findChild<QLineEdit*>("programPathCSG")->clear();
        ASSERT_TRUE(wait(window));
        EXPECT_FALSE(results->toPlainText().contains("gams_mock_csg"));
        EXPECT_TRUE(results->toPlainText().contains("重新检测"));
    });
    window.findChild<QAction*>("configureCompiler")->trigger();
    EXPECT_TRUE(visited);
    EXPECT_EQ(original->text(), before);
}

TEST(Desktop, AutosaveAndViewportPreferencesApplyAndCancel) {
    QTemporaryDir dir;
    Window w;
    w.show();
    ASSERT_TRUE(w.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto snapshot = prefs.allKeys();
    QVariantMap saved;
    for (const auto& key : snapshot) saved.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    auto* timer = w.findChild<QTimer*>("mapAutosaveTimer");
    ASSERT_TRUE(timer);
    QTimer::singleShot(0, &w, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
        auto* enabled = d->findChild<QCheckBox*>("editor/backup/enabled");
        auto* mapKeep = d->findChild<QSpinBox*>("editor/backup/mapKeep");
        auto* wadKeep = d->findChild<QSpinBox*>("editor/backup/wadKeep");
        ASSERT_TRUE(enabled && mapKeep && wadKeep);
        enabled->setChecked(false);
        EXPECT_TRUE(mapKeep->isEnabled() && wadKeep->isEnabled());
        EXPECT_EQ(mapKeep->value(),5);
        EXPECT_EQ(wadKeep->value(),5);
        mapKeep->setValue(3);
        wadKeep->setValue(0);
        auto* beside = d->findChild<QCheckBox*>("editor/backup/beside");
        auto* folder = d->findChild<QLineEdit*>("autosaveDirectory");
        auto* bars = d->findChild<QCheckBox*>("editor/grid/scrollbars");
        auto* buttons = d->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(enabled && beside && folder && bars && buttons);
        enabled->setChecked(true);
        beside->setChecked(false);
        folder->setText(dir.path());
        bars->setChecked(true);
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_TRUE(timer->isActive());
        const auto runningTimer = timer->timerId();
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_EQ(timer->timerId(), runningTimer);
        EXPECT_EQ(prefs.value("editor/backup/mapKeep").toInt(),3);
        EXPECT_EQ(prefs.value("editor/backup/wadKeep",-1).toInt(),0);
        mapKeep->setValue(10);
        wadKeep->setValue(11);
        enabled->setChecked(false);
        bars->setChecked(false);
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    w.findChild<QAction*>("configureStudio")->trigger();
    EXPECT_TRUE(timer->isActive());
    EXPECT_EQ(prefs.value("editor/backup/mapKeep").toInt(),3);
    EXPECT_EQ(prefs.value("editor/backup/wadKeep",-1).toInt(),0);
    auto* top = w.findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    top->grab();
    auto* bar = top->findChild<QScrollBar*>();
    ASSERT_TRUE(bar);
    EXPECT_FALSE(bar->isHidden());
    auto recoveries = [&] {
        QStringList files;
        QDirIterator it(dir.path(), {"*.map"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) files << it.next();
        return files;
    };
    auto tick = [&] { EXPECT_TRUE(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection)); };
    tick();
    EXPECT_TRUE(recoveries().isEmpty());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname","info_target"}}));
    tick();
    auto files = recoveries();
    ASSERT_EQ(files.size(), 1);
    ASSERT_TRUE(MapDocument::read(files.first()));
    EXPECT_EQ(MapDocument::read(files.first()).value().sha256(), draft->document().sha256());
    tick();
    EXPECT_EQ(recoveries(), files);
    ASSERT_TRUE(QFile::remove(files.first()));
    tick();
    ASSERT_EQ(recoveries().size(), 1);
    EXPECT_TRUE(draft->dirty());
}
TEST(Desktop, DetectedSteamModelDirectoryFollowsProfileWithoutSavingPaths) {
    QTemporaryDir steam;
    ASSERT_TRUE(steam.isValid());
    const auto previous = qgetenv("GAMS_STEAM_ROOT");
    const auto restore = qScopeGuard([&] { qputenv("GAMS_STEAM_ROOT", previous); });
    qputenv("GAMS_STEAM_ROOT", steam.path().toUtf8());
    const auto mod = steam.filePath("steamapps/common/Half-Life/cstrike");
    ASSERT_TRUE(QDir().mkpath(mod + "/models"));
    ASSERT_TRUE(writeFile(steam.filePath("steamapps/appmanifest_10.acf"), "\"installdir\" \"Half-Life\""));
    Window window;
    window.show();
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* label = dialog->findChild<QLabel*>("detectedModelDirectories");
        auto* games = dialog->findChild<QComboBox*>("gameProfiles");
        ASSERT_TRUE(label && games);
        EXPECT_TRUE(label->text().contains(mod));
        games->setCurrentText("Half-Life");
        EXPECT_FALSE(label->text().contains(mod));
        games->setCurrentText("Counter-Strike");
        EXPECT_TRUE(label->text().contains(mod));
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    window.findChild<QAction*>("configureStudio")->trigger();
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto resources = prefs.value("editor/game/resources").toMap();
    EXPECT_TRUE(resources.value("modDir").toString().isEmpty());
    EXPECT_TRUE(resources.value("baseDir").toString().isEmpty());
}

TEST(Desktop, FgdAssetReportUsesCompletedPreloadResultsAndFiltersMissingFiles) {
    QTemporaryDir dir;
    const auto custom = dir.filePath("report.fgd");
    ASSERT_TRUE(writeFile(custom, R"fgd(
        @PointClass iconsprite("report.spr") = report_icon []
        @PointClass studio("lost.mdl") = report_missing []
        @PointClass studio("broken.mdl") = report_failed []
    )fgd"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/sdk_signal.spr"), dir.filePath("report.spr")));
    ASSERT_TRUE(writeFile(dir.filePath("broken.mdl"), "broken"));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    auto paths = bundledGameFgds("Counter-Strike");
    paths << custom;
    prefs.setValue("editor/game/fgds", paths);
    Window window;
    window.show();
    auto* action = window.findChild<QAction*>("fgdAssetReport");
    ASSERT_TRUE(action);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    const auto revision = studio->activeDraft()->revision();
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        auto* table = dialog->findChild<QTableWidget*>("fgdAssetTable");
        auto* filter = dialog->findChild<QComboBox*>("fgdAssetFilter");
        auto* summary = dialog->findChild<QLabel*>("fgdAssetSummary");
        ASSERT_TRUE(table && filter && summary);
        ASSERT_TRUE(QTest::qWaitFor([&] { return table->rowCount() > 0; }, 5000));
        auto rowFor = [&](const QString& ref) {
            auto cells = table->findItems(ref, Qt::MatchExactly);
            return cells.isEmpty() ? -1 : cells.first()->row();
        };
        const int local = rowFor("report.spr"), missing = rowFor("lost.mdl"), failed = rowFor("broken.mdl");
        const int bundled = rowFor("sprites/CS/AmbientGeneric.spr");
        ASSERT_TRUE(local >= 0 && missing >= 0 && failed >= 0 && bundled >= 0);
        EXPECT_EQ(table->item(local, 0)->text(), "已预加载");
        EXPECT_EQ(QDir::fromNativeSeparators(table->item(local, 2)->text()), dir.filePath("report.spr"));
        EXPECT_EQ(table->item(local, 3)->text(), "report_icon");
        EXPECT_EQ(table->item(missing, 0)->text(), "未找到");
        EXPECT_EQ(table->item(failed, 0)->text(), "加载失败");
        EXPECT_TRUE(table->item(failed, 2)->text().endsWith("broken.mdl"));
        EXPECT_FALSE(table->item(failed, 0)->toolTip().isEmpty());
        EXPECT_EQ(table->item(bundled, 0)->text(), "已预加载");
        EXPECT_TRUE(table->item(bundled, 2)->text().contains(":/fgd/Counter-Strike/sprites/CS/AmbientGeneric.spr"));
        filter->setCurrentText("未找到");
        EXPECT_FALSE(table->isRowHidden(missing));
        EXPECT_TRUE(table->isRowHidden(local) && table->isRowHidden(bundled) && table->isRowHidden(failed));
        ASSERT_TRUE(studio->importFgds({}));
        ASSERT_TRUE(QTest::qWaitFor([&] { return table->rowCount() == 0 && summary->text().contains("没有"); }, 5000));
    });
    action->trigger();
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
}
TEST(Desktop, BundledGameDefinitionsLoadOnStartupAndSwitch) {
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* picker = window.findChild<QComboBox*>("editorPointClass");
    ASSERT_TRUE(picker);
    EXPECT_GE(picker->findText("hostage_entity"), 0);
    EXPECT_TRUE(studio->catalog().classes().contains("func_buyzone"));
    QTimer::singleShot(0, &window, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
        auto* games = d->findChild<QComboBox*>("gameProfiles");
        auto* files = d->findChild<QListWidget*>("configurationFgdFiles");
        auto* buttons = d->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(games && files && buttons);
        ASSERT_EQ(games->count(), 13);
        EXPECT_EQ(games->findText("Sven Co-op 4.8"), -1);
        for (int i = 0; i < games->count(); ++i) {
            games->setCurrentIndex(i);
            SCOPED_TRACE(games->currentText().toStdString());
            ASSERT_EQ(files->count(), 1);
            const auto parsed = FgdCatalog::read(files->item(0)->text());
            ASSERT_TRUE(parsed) << parsed.error().location.toStdString() << " " << parsed.error().message.toStdString();
            EXPECT_TRUE(parsed.value().classes().contains("worldspawn"));
        }
        games->setCurrentText("Half-Life");
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    window.findChild<QAction*>("configureStudio")->trigger();
    EXPECT_GE(picker->findText("monster_scientist"), 0);
    EXPECT_EQ(picker->findText("hostage_entity"), -1);
    Window reopened;
    EXPECT_EQ(reopened.findChild<QComboBox*>("editorPointClass")->findText("hostage_entity"), -1);
    auto* restored = static_cast<EntityStudio*>(reopened.findChild<QWidget*>("mapStudio"));
    const auto gameFgds = bundledGameFgds("Half-Life");
    EXPECT_EQ(restored->gameFgdPaths(), gameFgds);
    EXPECT_EQ(restored->fgdPaths(), gameFgds + compilerResources(automaticCompiler(), {}).fgds);
}

TEST(Desktop, RetiredBuiltInProfileDoesNotHideLocalFilesOrReturnAfterSeeding) {
    const QString name = "Sven Co-op 4.8";
    const QString old = ":/fgd/Sven Co-op 4.8/sven-coop4.8.fgd";
    EXPECT_TRUE(bundledGameFgds(name).isEmpty());
    EXPECT_FALSE(QFile::exists(old));
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    QSettings settings(temp.filePath("profiles.ini"), QSettings::IniFormat);
    settings.setValue("editor/game/twhlProfilesAdded", true);
    settings.setValue("editor/game/profile", name);
    settings.setValue("editor/game/fgds", QStringList{old});
    QVariantMap saved{{name, QVariantMap{{"fgds", QStringList{old}}, {"point", "light"}}},
                      {"Local", QVariantMap{{"fgds", QStringList{old, "custom.fgd"}}}}};
    settings.setValue("editor/game/profiles", saved);
    EXPECT_FALSE(gameProfiles(settings).contains(name));
    EXPECT_EQ(activeGameProfile(settings), "Counter-Strike");
    EXPECT_EQ(activeGameFgds(settings), QStringList{csFgdOriginal});
    EXPECT_EQ(gameProfiles(settings).value("Local").toMap().value("fgds").toStringList(),
              QStringList{"custom.fgd"});
    EXPECT_EQ(settings.value("editor/game/profiles").toMap(), saved);
    settings.setValue("editor/game/fgds", QStringList{old, "custom.fgd"});
    EXPECT_EQ(activeGameProfile(settings), name);
    EXPECT_EQ(activeGameFgds(settings), QStringList{"custom.fgd"});
    saved.insert(name, QVariantMap{{"fgd", "local.fgd"}});
    settings.setValue("editor/game/profiles", saved);
    settings.remove("editor/game/fgds");
    EXPECT_EQ(activeGameProfile(settings), name);
    EXPECT_EQ(activeGameFgds(settings), QStringList{"local.fgd"});
}

TEST(Desktop, ClearedOrLegacyFgdSettingsTakePriorityAndBundledFileCanBeRestored) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/fgd", "legacy.fgd");
    EXPECT_EQ(activeGameFgds(prefs), QStringList{"legacy.fgd"});
    prefs.setValue("editor/game/fgds", QStringList{});
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    EXPECT_TRUE(studio->fgdPaths().isEmpty());
    QTimer::singleShot(0, &window, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
        auto* restore = d->findChild<QPushButton*>("useBundledFgd");
        ASSERT_TRUE(restore && restore->isEnabled());
        restore->click();
        EXPECT_TRUE(studio->fgdPaths().isEmpty());
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    window.findChild<QAction*>("configureStudio")->trigger();
    EXPECT_TRUE(studio->catalog().classes().contains("hostage_entity"));
    EXPECT_EQ(activeGameFgds(prefs), bundledGameFgds("Counter-Strike"));
}

TEST(Desktop, ObjectPickerTracksActivePointDefinitions) {
    QTemporaryDir dir;
    const auto main = dir.filePath("main.fgd");
    const auto extra = dir.filePath("extra.fgd");
    ASSERT_TRUE(writeFile(dir.filePath("base.fgd"),
        "@BaseClass = Light [brightness(integer)]\n@PointClass base(Light) = light []"));
    ASSERT_TRUE(writeFile(main, "@include \"base.fgd\"\n@PointClass = env_sprite []\n@SolidClass = wall []"));
    ASSERT_TRUE(writeFile(extra, "@PointClass = ambient_generic []\n@PointClass = ENV_SPRITE []"));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto priorFiles = prefs.value("editor/game/fgds");
    const auto priorPoint = prefs.value("editor/defaultPointClass");
    const auto restore = qScopeGuard([&] {
        if (priorFiles.isValid()) prefs.setValue("editor/game/fgds", priorFiles);
        else prefs.remove("editor/game/fgds");
        if (priorPoint.isValid()) prefs.setValue("editor/defaultPointClass", priorPoint);
        else prefs.remove("editor/defaultPointClass");
    });
    prefs.setValue("editor/game/fgds", QStringList{main, extra});
    prefs.setValue("editor/defaultPointClass", "env_sprite");
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* picker = window.findChild<QComboBox*>("editorPointClass");
    ASSERT_TRUE(picker && studio->activeDraft());
    const auto revision = studio->activeDraft()->revision();
    ASSERT_EQ(picker->count(), 3);
    EXPECT_EQ(picker->itemText(0), "ambient_generic");
    EXPECT_EQ(picker->itemText(1), "env_sprite");
    EXPECT_EQ(picker->itemText(2), "light");
    EXPECT_EQ(picker->currentText(), "env_sprite");
    ASSERT_TRUE(studio->importFgd(main));
    EXPECT_EQ(picker->currentText(), "env_sprite");
    EXPECT_EQ(picker->count(), 2);
    EXPECT_FALSE(studio->importFgd(dir.filePath("missing.fgd")));
    EXPECT_EQ(picker->currentText(), "env_sprite");
    EXPECT_EQ(picker->count(), 2);
    ASSERT_TRUE(writeFile(extra, "@SolidClass = wall []"));
    ASSERT_TRUE(studio->importFgd(extra));
    EXPECT_EQ(picker->count(), 0);
    EXPECT_FALSE(picker->isEnabled());
    ASSERT_TRUE(studio->importFgds({}));
    EXPECT_TRUE(picker->isEnabled());
    EXPECT_EQ(picker->currentText(), "info_player_start");
    EXPECT_EQ(picker->findText("env_sprite"), -1);
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
}
TEST(Desktop, MissingFgdSurvivesApplyAndCanBeRestored) {
    QTemporaryDir fixture;
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto old = prefs.value("editor/game/fgds");
    const auto cleanup = qScopeGuard([&] {
        if (old.isValid()) prefs.setValue("editor/game/fgds",old); else prefs.remove("editor/game/fgds");
    });
    const QStringList files{fixture.filePath("unavailable.fgd")};
    prefs.setValue("editor/game/fgds", files);
    Window w;
    w.show();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->fgdPaths().isEmpty());
    QTimer::singleShot(0,&w,[&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
        auto* list = d->findChild<QListWidget*>("configurationFgdFiles");
        ASSERT_EQ(list->count(),1);
        EXPECT_EQ(list->item(0)->text(),files.first());
        auto* buttons = d->findChild<QDialogButtonBox*>();
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_EQ(prefs.value("editor/game/fgds").toStringList(),files);
        ASSERT_TRUE(writeFile(files.first(),"@PointClass = repaired_fixture : \"Restored\" []\n"));
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    w.findChild<QAction*>("configureStudio")->trigger();
    EXPECT_TRUE(studio->catalog().classes().contains("repaired_fixture"));
}
TEST(Desktop, PackedWadInProjectRootLoadsOnFirstOpen) {
    QTemporaryDir dir;
    Project project;
    project.root = dir.path();
    project.map = dir.filePath("test.map");
    ASSERT_TRUE(QDir(dir.path()).mkdir("assets"));
    project.assetRoots << dir.filePath("assets");
    ASSERT_TRUE(writeFile(project.map,"{\"classname\" \"worldspawn\" \"wad\" \"brick.wad\"}"));
    ASSERT_TRUE(project.create());
    QFile wad(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad"));
    ASSERT_TRUE(wad.open(QIODevice::ReadOnly));
    const auto bytes = wad.readAll();
    QByteArray header(12,0), entry(64,0);
    header.replace(0,4,"PACK");
    qToLittleEndian<quint32>(12 + bytes.size(),header.data()+4);
    qToLittleEndian<quint32>(64,header.data()+8);
    entry.replace(0,9,"brick.wad");
    qToLittleEndian<quint32>(12,entry.data()+56);
    qToLittleEndian<quint32>(bytes.size(),entry.data()+60);
    ASSERT_TRUE(writeFile(dir.filePath("assets/pak0.pak"),header+bytes+entry));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto old = prefs.value("editor/textures/pak");
    const auto cleanup = qScopeGuard([&] {
        if (old.isValid()) prefs.setValue("editor/textures/pak",old); else prefs.remove("editor/textures/pak");
    });
    prefs.setValue("editor/textures/pak",true);
    Window w;
    w.show();
    ASSERT_TRUE(w.openProject(dir.filePath("project.gams")));
    QTimer::singleShot(0,&w,[&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { d->reject(); });
        auto* list = d->findChild<QListWidget*>("loadedMapWads");
        ASSERT_TRUE(list);
        ASSERT_EQ(list->count(),1);
        QFile loaded(list->item(0)->text());
        ASSERT_TRUE(loaded.open(QIODevice::ReadOnly));
        EXPECT_EQ(loaded.readAll(),bytes);
        auto* packed = d->findChild<QCheckBox*>("editor/textures/pak");
        auto* buttons = d->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(packed && buttons && buttons->button(QDialogButtonBox::Apply));
        packed->setChecked(false);
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_EQ(list->count(),0);
    });
    w.findChild<QAction*>("configureStudio")->trigger();
}
TEST(Desktop, SwitchProfileLoadsItsToolsAndOnlyCommitsOnApply) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap original;
    for (const auto& key : prefs.allKeys()) original.insert(key,prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it=original.cbegin(); it!=original.cend(); ++it) prefs.setValue(it.key(),it.value());
    });
    prefs.setValue("editor/game/profile","Primary");
    prefs.setValue("family", int(Family::SDHLT));
    prefs.setValue("editor/compiler/BSP/family", 1 + int(Family::VHLT));
    prefs.setValue("editor/game/profiles", QVariantMap{{"Primary", QVariantMap{}},
                   {"Secondary", QVariantMap{{"tools", "secondary-tools"},{"enabled",false},
                                             {"programs", QVariantMap{{"CSG", "secondary-csg.exe"}}}}}});
    Window w;
    w.show();
    const QString originalDir = w.findChild<QLineEdit*>("toolDir")->text();
    auto visit = [&](bool apply) {
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* profile = dialog->findChild<QComboBox*>("gameProfiles");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(profile && buttons);
            profile->setCurrentText("Secondary");
            EXPECT_EQ(dialog->findChild<QLineEdit*>("programPathCSG")->text(), "secondary-csg.exe");
            EXPECT_EQ(w.findChild<QLineEdit*>("toolDir")->text(),originalDir);
            EXPECT_TRUE(dialog->findChild<QLabel*>("compilerSelectionSummary")->text().contains("ZHLT"));
            for (const auto& stage : {"BSP","VIS","RAD"})
                EXPECT_TRUE(dialog->findChild<QLineEdit*>("programPath" + QString(stage))->text().isEmpty());
            buttons->button(apply ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        w.findChild<QAction*>("configureStudio")->trigger();
    };
    visit(false);
    EXPECT_EQ(prefs.value("editor/game/profile").toString(),"Primary");
    visit(true);
    EXPECT_EQ(prefs.value("editor/game/profile").toString(),"Secondary");
    EXPECT_FALSE(prefs.value("editor/game/enabled").toBool());
    EXPECT_EQ(w.findChild<QLineEdit*>("toolDir")->text(),"secondary-tools");
    EXPECT_EQ(w.findChild<QComboBox*>("family")->currentData(), "ZHLT");
    for (const auto& stage : stageNames)
        EXPECT_EQ(w.findChild<QComboBox*>(stage + "Family")->currentData(), "inherit");
}
TEST(Desktop, LocalCompilerUpdateValidatesAllStagesAndCommitsOnApply) {
    QTemporaryDir complete, incomplete;
    ASSERT_TRUE(complete.isValid() && incomplete.isValid());
    MockAdapter mock;
    for (auto* dir : {&complete, &incomplete}) {
        for (const auto& stage : stageNames) {
            if (dir == &incomplete && stage == "RAD") continue;
            const auto name = "hl" + stage.toLower();
            ASSERT_TRUE(QFile::copy(QDir(MOCK_DIR).filePath(mock.candidates(Stage::CSG).first()),
                                    dir->filePath(name + ".exe")));
            ASSERT_TRUE(writeFile(dir->filePath(name + ".mock-help"), name.toUtf8() + " v3.4 Final\nusage: mapfile\n"));
        }
    }
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("toolDir", "previous-tools");
    prefs.setValue("editor/compiler/VIS/family", 1 + int(Family::VHLT));
    prefs.setValue("editor/compiler/VIS/directory", "previous-vis");
    prefs.setValue("editor/compiler/programs", QVariantMap{{"CSG", "previous-csg.exe"}});
    Window window;
    window.show();
    auto visit = [&](bool save) {
        QTimer::singleShot(0, &window, [&] {
            auto* settings = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(settings);
            const auto close = qScopeGuard([&] { settings->reject(); });
            EXPECT_FALSE(settings->findChild<QPushButton*>("updateCompiler"));
            settings->findChild<QPushButton*>("advancedCompilerSettings")->click();
            auto* check = settings->findChild<QPushButton*>("probeConfiguredCompilers");
            auto* report = settings->findChild<QPlainTextEdit*>("configurationProbeResults");
            ASSERT_TRUE(check && report);
            EXPECT_EQ(settings->findChild<QLineEdit*>("programPathCSG")->text(), "previous-csg.exe");
            auto fill = [&](const QTemporaryDir& path) {
                for (const auto& stage : stageNames)
                    settings->findChild<QLineEdit*>("programPath" + stage)->setText(path.filePath("hl" + stage.toLower() + ".exe"));
                settings->findChild<QPushButton*>("backToMainCompiler")->click();
                check->click();
                ASSERT_TRUE(wait(window));
            };
            if (!save) {
                fill(incomplete);
                EXPECT_TRUE(report->toPlainText().contains("RAD"));
                EXPECT_FALSE(report->toPlainText().contains("hlrad v3.4 Final"));
                settings->findChild<QPushButton*>("advancedCompilerSettings")->click();
            }
            fill(complete);
            for (const auto& stage : stageNames)
                EXPECT_TRUE(report->toPlainText().contains("hl" + stage.toLower() + " v3.4 Final"));
            settings->findChild<QDialogButtonBox*>()->button(save ? QDialogButtonBox::Apply : QDialogButtonBox::Cancel)->click();
        });
        window.findChild<QAction*>("configureCompiler")->trigger();
    };
    visit(false);
    EXPECT_EQ(prefs.value("toolDir").toString(), "previous-tools");
    EXPECT_EQ(prefs.value("editor/compiler/VIS/directory").toString(), "previous-vis");
    EXPECT_EQ(prefs.value("editor/compiler/programs").toMap().value("CSG").toString(), "previous-csg.exe");
    visit(true);
    Window reopened;
    EXPECT_EQ(reopened.findChild<QLineEdit*>("toolDir")->text(), "previous-tools");
    EXPECT_FALSE(prefs.value("editor/compiler/automatic").toBool());
    const auto programs = prefs.value("editor/compiler/programs").toMap();
    ASSERT_EQ(programs.size(), 4);
    for (const auto& stage : stageNames)
        EXPECT_EQ(programs.value(stage).toString(), complete.filePath("hl" + stage.toLower() + ".exe"));
}
TEST(Desktop, CompilerBrowserFallbackAcceptsOnlyNewCompleteZip) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    QFile mock(QDir(MOCK_DIR).filePath("gams_mock_csg.exe"));
    ASSERT_TRUE(mock.open(QIODevice::ReadOnly));
    QByteArray data;
    QBuffer buffer(&data);
    ASSERT_TRUE(buffer.open(QIODevice::WriteOnly));
    QZipWriter writer(&buffer);
    writer.addFile("hltools.exe", mock.readAll());
    writer.addFile("release-help", QByteArray("fixture"));
    writer.close();
    QFile pins(":/updates/compilers.json");
    ASSERT_TRUE(pins.open(QIODevice::ReadOnly));
    ASSERT_EQ(updates::pinnedCompilers(pins.readAll()).size(), 2);
    const QUrl url("https://github.com/speedrun-16/hltools/releases/tag/v1.0.0");
    const updates::Release r{"HLTools", "v1.0.0", 0, url,
        QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex(), data.size(),
        QUrl("invalid:/hltools-windows-x64.zip")};
    const auto root = updates::compilerInstallRoot(temp.path());
    QFile original(temp.filePath(r.packageUrl.fileName()));
    ASSERT_TRUE(original.open(QIODevice::WriteOnly));
    ASSERT_EQ(original.write(data), data.size());
    original.close();
    QDialog dialog;
    QVBoxLayout layout(&dialog);
    addCompilerUpdateControls(dialog, layout, r, root, temp.path());
    dialog.resize(500, 240);
    dialog.show();
    class BrowserStub final : public QTextBrowser {
        QVariant loadResource(int, const QUrl&) override { return QString("<p>release</p>"); }
    } browser;
    QDesktopServices::setUrlHandler("https", &browser, "setSource");
    const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
    auto* open = dialog.findChild<QPushButton*>("githubHLTools");
    auto* online = dialog.findChild<QPushButton*>("updateBundledHLTools");
    auto* status = dialog.findChild<QLabel*>("compilerStatusHLTools");
    ASSERT_TRUE(open && online && status);
    online->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return online->isEnabled(); }, 3000));
    EXPECT_TRUE(status->text().contains("GitHub"));
    EXPECT_TRUE(open->isEnabled());
    open->click();
    EXPECT_EQ(browser.source(), url);
    QFile incoming(temp.filePath("hltools-windows-x64 (1).zip"));
    ASSERT_TRUE(incoming.open(QIODevice::WriteOnly));
    ASSERT_EQ(incoming.write(data.left(64)), 64);
    incoming.close();
    QTest::qWait(1600);
    EXPECT_FALSE(QFileInfo::exists(root));
    ASSERT_TRUE(incoming.open(QIODevice::Append));
    ASSERT_EQ(incoming.write(data.mid(64)), data.size() - 64);
    incoming.close();
    ASSERT_TRUE(QTest::qWaitFor([&] { return open->isHidden(); }, 20000));
    // The archive contains our native mock. Auto follows Windows, which can be
    // 64-bit even when the fixture and the editor under test are both 32-bit.
    constexpr auto fixtureArch = sizeof(void*) == 8 ? ToolArchitecture::X64 : ToolArchitecture::X86;
    const auto installed = bundledCompilerDirectory(Family::UnifiedHLTools, fixtureArch, temp.path());
    ASSERT_FALSE(installed.isEmpty());
    EXPECT_EQ(bundledCompilerDirectory(Family::UnifiedHLTools, ToolArchitecture::Auto, temp.path()),
              systemToolArchitecture() == fixtureArch ? installed : QString{});
    EXPECT_TRUE(incoming.exists());
    EXPECT_FALSE(dialog.property("installingCompiler").toBool());
}

TEST(Desktop, PublishedCompilerInstallActions) {
    if (!qEnvironmentVariableIsSet("GAMS_LIVE_COMPILER_UPDATE_UI")) GTEST_SKIP() << "Live feed check is opt-in";
    Window window;
    window.show();
    auto* action = window.findChild<QAction*>("checkReleaseUpdates");
    ASSERT_TRUE(action);
    action->trigger();
    QDialog* updates{};
    ASSERT_TRUE(QTest::qWaitFor([&] {
        for (auto* panel : window.findChildren<QDialog*>())
            if (panel->isVisible() && panel->windowTitle() == "软件和编译器更新") { updates = panel; return true; }
        return false;
    }, 45000));
    for (const auto* name : {"HLTools", "SDHLT"}) {
        bool found = false;
        for (auto* button : updates->findChildren<QPushButton*>())
            found |= button->isEnabled() && button->text().startsWith(QString("安装并使用 %1 ").arg(name));
        EXPECT_TRUE(found) << name;
    }
    ASSERT_TRUE(updates->findChild<QCheckBox*>());
    EXPECT_TRUE(updates->findChild<QCheckBox*>()->isChecked());
    updates->close();
}
TEST(Desktop, HltoolsSelectionSurvivesRestartAndProbesAllStages) {
#ifndef Q_OS_WIN
    GTEST_SKIP() << "This test runs a Windows fixture.";
#endif
    // MOCK_DIR contains a program built for the test process, including under WoW64.
    constexpr auto arch = sizeof(void*) == 8 ? ToolArchitecture::X64 : ToolArchitecture::X86;
    const QString folder = arch == ToolArchitecture::X64 ? "Win64" : "Win32";
    QTemporaryDir package;
    ASSERT_TRUE(QDir(package.path()).mkpath(folder));
    const auto name = UnifiedHLToolsAdapter().candidates(Stage::CSG).first();
    const auto program = package.filePath(folder + "/" + name);
    ASSERT_TRUE(writeFile(package.filePath(name), "wrong machine"));
    ASSERT_TRUE(QFile::copy(QDir(MOCK_DIR).filePath(MockAdapter().candidates(Stage::CSG).first()), program));
    Window window;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto dismiss = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        dialog->findChild<QPushButton*>("advancedCompilerSettings")->click();
        EXPECT_FALSE(dialog->findChild<QComboBox*>("compilerArchitecture"));
        EXPECT_EQ(windowsToolArchitecture(program), arch);
        for (const auto& stage : stageNames)
            dialog->findChild<QLineEdit*>("programPath" + stage)->setText(program);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    window.findChild<QAction*>("configureCompiler")->trigger();
    Window restored;
    QString report;
    ASSERT_NO_FATAL_FAILURE(probeConfiguredTools(restored, report));
    EXPECT_EQ(report.count(QFileInfo(program).canonicalFilePath()), 4) << report.toStdString();
}
TEST(Desktop, ChineseFgdEditionPreservesGameSchema) {
    const auto original = FgdCatalog::read(csFgdOriginal);
    const auto chinese = FgdCatalog::read(csFgdChinese);
    ASSERT_TRUE(original && chinese);
    EXPECT_EQ(chinese.value().classes().keys(), original.value().classes().keys());
    for (const auto& cls : original.value().classes()) {
        SCOPED_TRACE(cls.name.toStdString());
        const auto localized = chinese.value().classes().value(cls.name.toLower());
        EXPECT_EQ(localized.kind, cls.kind);
        EXPECT_EQ(localized.bases, cls.bases);
        EXPECT_EQ(localized.fields.keys(), cls.fields.keys());
        for (const auto& field : cls.fields) {
            const auto other = localized.fields.value(field.key.toLower());
            EXPECT_EQ(other.key, field.key);
            EXPECT_EQ(other.type, field.type);
            EXPECT_EQ(other.defaultValue, field.defaultValue);
            ASSERT_EQ(other.options.size(), field.options.size());
            for (int i = 0; i < field.options.size(); ++i) {
                EXPECT_EQ(other.options[i].value, field.options[i].value);
                EXPECT_EQ(other.options[i].checked, field.options[i].checked);
            }
        }
    }
    EXPECT_EQ(chinese.value().classes().value("light").description, "不可见点光源");
    ASSERT_TRUE(chinese.value().field("light", "_light"));
    EXPECT_EQ(chinese.value().field("light", "_light")->label, "亮度");
    EXPECT_EQ(chinese.value().field("light", "spawnflags")->options.first().label, "初始熄灭");
}

TEST(Desktop, BundledCsNumericChoicesRecognizeZeroAndLegacyEmptyValues) {
    for (const auto& path : {csFgdOriginal, csFgdChinese}) {
        const auto catalog = FgdCatalog::read(path);
        ASSERT_TRUE(catalog);
        for (const auto& cls : catalog.value().classes()) {
            for (const auto& field : cls.fields) {
                if (field.type != "choices") continue;
                SCOPED_TRACE((path + " " + cls.name + "." + field.key).toStdString());
                QMap<QString, QString> labels;
                for (const auto& option : field.options)
                    labels.insert(option.value, option.label);
                if (!labels.contains(QString{})) continue;
                ASSERT_TRUE(labels.contains("0"));
                EXPECT_EQ(labels.value("0"), labels.value(QString{}));
                ASSERT_TRUE(field.defaultValue && !field.defaultValue->isEmpty());
                EXPECT_TRUE(labels.contains(*field.defaultValue));
            }
        }
    }
}

TEST(Desktop, ChineseCompilerCaptionsFollowInstalledFieldsAndValues) {
    QTemporaryDir dir;
    for (const auto& name : {QString("sdhlt.fgd"), QString("ZHLT.FGD")}) {
        const auto path = dir.filePath(name);
        ASSERT_TRUE(writeFile(path, R"(@PointClass = light_shadow [target(target_destination) : "Target solid entity"
            style(choices) : "Appearance" : 99 = [10 : "Fluorescent flicker" 99 : "Extra option"]
            custom(string) : "Extra key" : "custom-default"] )"));
        EntityStudio studio;
        ASSERT_TRUE(studio.importFgds({csFgdChinese}, {path}));
        const auto* field = studio.catalog().field("light_shadow", "style");
        ASSERT_TRUE(field);
        EXPECT_EQ(field->defaultValue.value(), "99");
        ASSERT_EQ(field->options.size(), 2);
        EXPECT_EQ(field->options.first().label, "荧光灯闪烁");
        EXPECT_EQ(field->options.last().label, "Extra option");
        EXPECT_EQ(studio.catalog().field("light_shadow", "target")->label, "目标笔刷实体");
        EXPECT_EQ(studio.catalog().field("light_shadow", "custom")->label, "Extra key");
        EXPECT_FALSE(studio.catalog().field("light_shadow", "convertto"));
        ASSERT_TRUE(studio.importFgds({csFgdOriginal}, {path}));
        EXPECT_EQ(studio.catalog().field("light_shadow", "target")->label, "Target solid entity");
    }
}

TEST(Desktop, ChineseFgdEditionAppliesCancelsAndSurvivesRestart) {
    QTemporaryDir dir;
    const auto custom = dir.filePath("custom.fgd");
    ASSERT_TRUE(writeFile(custom, "@PointClass = custom_fixture []"));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/fgds", QStringList{custom, csFgdOriginal});
    Window window;
    auto selectEdition = [&](Window& w, int index, QDialogButtonBox::StandardButton action) {
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* choice = dialog->findChild<QComboBox*>("configurationFgdEdition");
            ASSERT_TRUE(choice && !choice->isHidden());
            choice->setCurrentIndex(index);
            dialog->findChild<QDialogButtonBox*>()->button(action)->click();
        });
        w.findChild<QAction*>("configureStudio")->trigger();
    };
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    const auto before = studio->activeDraft()->document().originalBytes();
    selectEdition(window, 1, QDialogButtonBox::Cancel);
    EXPECT_EQ(studio->gameFgdPaths(), (QStringList{custom, csFgdOriginal}));
    selectEdition(window, 1, QDialogButtonBox::Apply);
    EXPECT_EQ(studio->gameFgdPaths(), (QStringList{custom, csFgdChinese}));
    EXPECT_EQ(activeGameFgds(prefs), studio->gameFgdPaths());
    EXPECT_EQ(studio->activeDraft()->document().originalBytes(), before);
    Window restored;
    auto* after = static_cast<EntityStudio*>(restored.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(after && after->catalog().field("light", "_light"));
    EXPECT_EQ(after->catalog().field("light", "_light")->label, "亮度");
    selectEdition(restored, 0, QDialogButtonBox::Ok);
    EXPECT_EQ(after->gameFgdPaths(), (QStringList{custom, csFgdOriginal}));
    EXPECT_EQ(after->catalog().field("light", "_light")->label, "Brightness");
}

TEST(Desktop, CompilerResourcesSelectOnlyTheMatchingPair) {
    QTemporaryDir fixture;
    QDir root(fixture.path());
    ASSERT_TRUE(root.mkpath("tools/Win64"));
    ASSERT_TRUE(root.mkpath("shared"));
    auto file = [&](const QString& path) {
        const auto full = root.filePath(path);
        EXPECT_TRUE(writeFile(full, "synthetic"));
        return QFileInfo(full).canonicalFilePath();
    };
    const auto shared = root.filePath("shared");
    const auto zhlt = file("shared/zhlt.fgd");
    const auto wad = file("shared/zhlt.wad");
    const auto sd = file("tools/sdhlt.fgd");
    file("tools/vhlt.fgd");
    const auto package = root.filePath("tools/Win64");
    auto resolve = [&](Family family) {
        return compilerResources(family, package, ToolArchitecture::Auto, shared);
    };
    EXPECT_EQ(resolve(Family::SDHLT).fgds, QStringList{sd});
    EXPECT_TRUE(resolve(Family::SDHLT).wads.isEmpty());
    const auto sdWad = file("shared/sdhlt.wad");
    EXPECT_EQ(resolve(Family::SDHLT).wads, QStringList{sdWad});
    for (const auto family : {Family::ZHLT, Family::VHLT, Family::ValveSDK, Family::Mock}) {
        SCOPED_TRACE(familyNames[int(family)].toStdString());
        const auto files = resolve(family);
        EXPECT_EQ(files.fgds, QStringList{zhlt});
        EXPECT_EQ(files.wads, QStringList{wad});
    }
    EXPECT_EQ(resolve(Family::UnifiedHLTools).wads, QStringList{sdWad});
    EXPECT_EQ(resolve(Family::UnifiedHLTools).fgds, QStringList{":/fgd-locales/hltools.fgd"});
    file("tools/zhlt.wad");
    file("tools/hltools.wad");
    const auto local = file("tools/sdhlt.wad");
    EXPECT_EQ(resolve(Family::UnifiedHLTools).wads, QStringList{sdWad});
    EXPECT_EQ(resolve(Family::SDHLT).wads, QStringList{sdWad});
    ASSERT_TRUE(QFile::remove(sdWad));
    for (const auto family : {Family::SDHLT, Family::UnifiedHLTools})
        EXPECT_EQ(resolve(family).wads, QStringList{local});
    ASSERT_TRUE(QFile::remove(local));
    EXPECT_TRUE(resolve(Family::UnifiedHLTools).wads.isEmpty());
}
TEST(Desktop, HLToolsBilingualDefinitionsMatch) {
    const auto en = FgdCatalog::read(":/fgd-locales/hltools.fgd");
    const auto zh = FgdCatalog::read(":/fgd-locales/hltools.zh-CN.fgd");
    ASSERT_TRUE(en && zh);
    EXPECT_TRUE(en.value().diagnostics().isEmpty());
    EXPECT_TRUE(zh.value().diagnostics().isEmpty());
    const auto& classes = en.value().classes();
    const auto& translated = zh.value().classes();
    ASSERT_EQ(classes.keys(), translated.keys());
    int placeable = 0;
    for (const auto& cls : classes) {
        SCOPED_TRACE(cls.name.toStdString());
        const auto& other = translated.constFind(cls.name.toLower()).value();
        EXPECT_EQ(cls.kind, other.kind);
        EXPECT_EQ(cls.bases, other.bases);
        EXPECT_EQ(cls.color, other.color);
        if (cls.kind != "baseclass") {
            ++placeable;
            EXPECT_NE(cls.description, other.description);
        }
        ASSERT_EQ(cls.fields.keys(), other.fields.keys());
        for (const auto& f : cls.fields) {
            SCOPED_TRACE(f.key.toStdString());
            const auto& g = other.fields.constFind(f.key.toLower()).value();
            EXPECT_EQ(f.type, g.type);
            EXPECT_EQ(f.defaultValue, g.defaultValue);
            if (!f.label.isEmpty()) EXPECT_NE(f.label, g.label);
            ASSERT_EQ(f.options.size(), g.options.size());
            for (int i = 0; i < f.options.size(); ++i) {
                EXPECT_EQ(f.options[i].value, g.options[i].value);
                EXPECT_EQ(f.options[i].checked, g.options[i].checked);
                EXPECT_NE(f.options[i].label, g.options[i].label);
            }
        }
    }
    EXPECT_EQ(placeable, 18);
    EXPECT_EQ(classes.value("info_compile_parameters").fields.size(), 107);
}

TEST(Desktop, HLToolsChineseBspProfileAndMapShareCompilerCaptions) {
    BspProfile profile;
    profile.fgds = {csFgdChinese};
    profile.compilerFgds = compilerResources(Family::UnifiedHLTools, {}).fgds;
    QTemporaryDir dir;
    auto assets = BspAssets::load(profile, dir.filePath("synthetic.bsp"), {}, {});
    const auto* field = assets->catalog.field("info_portal", "neighbor");
    ASSERT_TRUE(field);
    EXPECT_EQ(field->label, "源端扩展层数（0–16）");
}

TEST(Desktop, HLToolsClearedRecipeValueInheritsWhileExplicitZeroSurvives) {
    Window window;
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->activeDraft());
    ASSERT_TRUE(studio->importFgds({csFgdChinese}, compilerResources(Family::UnifiedHLTools, {}).fgds));
    auto* draft = studio->activeDraft();
    const auto e = draft->createPoint(draft->revision(), {{"classname", "info_compile_parameters"},
        {"origin", "0 0 32"}, {"rad_bounce", "3"}, {"rad_minlight", "0"}, {"rad_blur", ""}});
    ASSERT_TRUE(e);
    studio->refreshDraft();
    editor->locateEntity(e.value(), true);
    ASSERT_EQ(editor->selectedEntity(), e.value());
    const auto before = draft->document().originalBytes();
    bool opened = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = editor->findChild<QDialog*>("objectProperties");
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* table = dialog->findChild<QTableWidget*>("mapFields");
        ASSERT_TRUE(table);
        auto rows = table->findItems("rad_bounce", Qt::MatchExactly);
        ASSERT_EQ(rows.size(), 1);
        table->item(rows.first()->row(), 1)->setText({});
        opened = true;
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    editor->properties();
    QApplication::processEvents();
    ASSERT_TRUE(opened);
    auto after = draft->document().originalBytes();
    EXPECT_FALSE(after.contains("\"rad_bounce\""));
    EXPECT_TRUE(after.contains("\"rad_minlight\" \"0\""));
    EXPECT_TRUE(after.contains("\"rad_blur\" \"\""));
    EXPECT_FALSE(after.contains("\"vis_fast\""));
    EXPECT_NE(after, before);
}

TEST(Desktop, HLToolsAddsCompilerFieldsWithoutChangingGameOrCustomDefinitions) {
    const auto files = compilerResources(Family::UnifiedHLTools, {}).fgds;
    EntityStudio studio;
    for (const auto& game : {csFgdOriginal, csFgdChinese}) {
        ASSERT_TRUE(studio.importFgds({game}, files));
        const auto& c = studio.catalog();
        const auto* neighbor = c.field("info_portal", "neighbor");
        ASSERT_TRUE(neighbor);
        EXPECT_EQ(neighbor->defaultValue, QString("0"));
        EXPECT_EQ(neighbor->label, game == csFgdChinese ? "源端扩展层数（0–16）" : "Source leaf hops (0–16)");
        ASSERT_TRUE(c.field("info_portal", "target") && c.field("info_leaf", "targetname"));
        EXPECT_EQ(c.field("info_portal", "target")->type, "target_destination");
        EXPECT_EQ(c.field("info_leaf", "targetname")->type, "target_source");
        EXPECT_FALSE(c.field("info_portal", "reverse"));
        EXPECT_FALSE(c.field("info_portal", "targetneighbor"));
        for (auto key : {"csg_cliptype", "bsp_maxnodesize", "bsp_allleaks", "vis_fast", "rad_bounce",
                         "rad_ao", "rad_lightradius", "rad_softsamples"}) {
            auto* f = c.field("info_compile_parameters", key);
            ASSERT_TRUE(f) << key;
            EXPECT_TRUE(f->defaultValue.value_or(QString{}).isEmpty());
        }
        for (auto key : {"csg_onlyents", "vis_maxdistance", "estimate", "verbose"})
            EXPECT_FALSE(c.field("info_compile_parameters", key));
        EXPECT_TRUE(c.classes().value("info_compile_parameters").visual);
        EXPECT_TRUE(c.field("func_door", "zhlt_embedlightmapresolution"));
        EXPECT_TRUE(c.field("func_door", "speed"));
        EXPECT_TRUE(c.field("worldspawn", "wadcfgfile"));
        EXPECT_TRUE(c.field("light_environment", "_diffuse_light2"));
        EXPECT_TRUE(c.field("light_spot", "_fast"));
        EXPECT_TRUE(c.field("light_spot", "_radius"));
        EXPECT_TRUE(c.field("light", "zhlt_stylecoring"));
        EXPECT_FALSE(c.field("light_environment", "_radius"));
        ASSERT_TRUE(c.field("func_door", "zhlt_lightflags"));
        EXPECT_TRUE(c.field("func_door", "zhlt_lightflags")->hint("10").isEmpty());
        EXPECT_FALSE(c.field("info_leaf", "zhlt_striprad"));
        EXPECT_FALSE(c.field("light", "zhlt_studioshadow"));
        ASSERT_TRUE(c.field("light_surface", "_scale"));
        EXPECT_EQ(c.field("light_surface", "_scale")->defaultValue, QString("1"));
        ASSERT_TRUE(c.field("info_hullshape", "defaulthulls"));
        EXPECT_EQ(c.field("info_hullshape", "defaulthulls")->type, "flags");
        ASSERT_TRUE(studio.importFgds({game}, {}));
        EXPECT_TRUE(studio.catalog().field("info_compile_parameters", "estimate"));
        EXPECT_FALSE(studio.catalog().field("func_door", "zhlt_embedlightmapresolution"));
        EXPECT_FALSE(studio.catalog().classes().contains("info_portal"));
    }
    QTemporaryDir dir;
    const auto custom = dir.filePath("custom.fgd");
    ASSERT_TRUE(writeFile(custom, "@PointClass = info_compile_parameters [mine(string)]"));
    ASSERT_TRUE(studio.importFgds({custom, csFgdChinese}, files));
    EXPECT_TRUE(studio.catalog().field("info_compile_parameters", "mine"));
    EXPECT_FALSE(studio.catalog().field("info_compile_parameters", "vis_fast"));
}

TEST(Desktop, HLToolsTextureTablesAcceptTextureNamesButPortalTyposStillWarn) {
    EntityStudio studio;
    ASSERT_TRUE(studio.importFgds({csFgdChinese}, compilerResources(Family::UnifiedHLTools, {}).fgds));
    QByteArray data = R"({"classname" "worldspawn"}
        {"classname" "info_portal" "target" "to" "neigbor" "1"}
        {"classname" "info_leaf" "targetname" "to"})";
    for (auto name : {"info_texlights", "info_minlights", "info_unlittextures", "info_chopscale",
                      "info_smoothvalue", "info_translucent", "info_angularfade"}) {
        ASSERT_TRUE(studio.catalog().classes().contains(name)) << name;
        data += QByteArray("\n{\"classname\" \"") + name + "\" \"GRID\" \"1\"}";
    }
    auto map = MapDocument::parse(data);
    ASSERT_TRUE(map);
    int warnings = 0;
    for (const auto& finding : checkMapInput(map.value(), false, studio.catalog())) {
        if (finding.rule_id != "map.undeclared_entity_field") continue;
        ++warnings;
        EXPECT_TRUE(finding.description.contains("neigbor"));
    }
    EXPECT_EQ(warnings, 1);
}

TEST(Desktop, CompilerResourcesFollowApplyActivationAndRestart) {
    QTemporaryDir fixture;
    ASSERT_TRUE(fixture.isValid());
    auto root = QDir(fixture.path());
    ASSERT_TRUE(root.mkpath("sd/Win64"));
    ASSERT_TRUE(root.mkpath("zh"));
    const auto game = fixture.filePath("game.fgd");
    const auto sd = fixture.filePath("sd/SDHLT.FGD");
    const auto zh = fixture.filePath("zh/zhlt.fgd");
    ASSERT_TRUE(writeFile(game, "@PointClass = game_fixture []"));
    ASSERT_TRUE(writeFile(sd, "@PointClass = sd_fixture []"));
    ASSERT_TRUE(writeFile(zh, "@PointClass = zh_fixture []"));
    const auto sample = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad");
    ASSERT_TRUE(writeFile(fixture.filePath("sd/zhlt.fgd"), "@PointClass = sd_zhlt_shared []"));
    const auto sdWad = fixture.filePath("sd/sdhlt.wad");
    const auto zhWad = fixture.filePath("zh/zhlt.wad");
    ASSERT_TRUE(QFile::copy(sample, fixture.filePath("sd/Zhlt.wad")));
    ASSERT_TRUE(QFile::copy(sample, zhWad));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad"),
                           sdWad));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/fgds", QStringList{game});
    prefs.setValue("family", int(Family::Mock));
    Project project;
    project.root = fixture.path();
    project.map = fixture.filePath("test.map");
    ASSERT_TRUE(writeFile(project.map, "{\"classname\" \"worldspawn\" \"wad\" \"sdhlt.wad;zhlt.wad\"}"));
    ASSERT_TRUE(project.create());
    Window w;
    ASSERT_TRUE(w.openProject(fixture.filePath("project.gams")));
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor);
    const auto initialFgds = studio->fgdPaths();
    auto configure = [&](bool apply) {
        QTimer::singleShot(0, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(d);
            const auto close = qScopeGuard([&] { d->reject(); });
            d->findChild<QPushButton*>("advancedCompilerSettings")->click();
            d->findChild<QLineEdit*>("programPathCSG")->setText(fixture.filePath("sd/Win64/sdHLCSG_x64.exe"));
            d->findChild<QPushButton*>("backToMainCompiler")->click();
            const auto summary = d->findChild<QLabel*>("configurationCompilerResources")->text();
            EXPECT_FALSE(summary.contains("zhlt.fgd"));
            EXPECT_TRUE(summary.contains("SDHLT.FGD"));
            EXPECT_FALSE(summary.contains("Zhlt.wad"));
            EXPECT_TRUE(summary.contains("sdhlt.wad"));
            EXPECT_FALSE(studio->catalog().classes().contains("sd_fixture"));
            if (apply) {
                d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
                auto* wads = d->findChild<QListWidget*>("loadedMapWads");
                ASSERT_EQ(wads->count(), 1);
                EXPECT_EQ(QFileInfo(wads->item(0)->text()), QFileInfo(sdWad));
                EXPECT_EQ(prefs.value("editor/compiler/programs").toMap().value("CSG").toString(),
                          fixture.filePath("sd/Win64/sdHLCSG_x64.exe"));
                EXPECT_FALSE(studio->catalog().classes().contains("sd_zhlt_shared"));
                EXPECT_TRUE(studio->catalog().classes().contains("sd_fixture"));
            }
        });
        w.findChild<QAction*>("configureCompiler")->trigger();
    };
    configure(false);
    EXPECT_EQ(prefs.value("editor/compiler/architecture").toInt(), int(ToolArchitecture::Auto));
    EXPECT_EQ(studio->fgdPaths(), initialFgds);
    configure(true);
    EXPECT_TRUE(editor->hasMaterial("GRID"));
    EXPECT_FALSE(editor->hasMaterial("GAMS_RELAY"));
    EXPECT_EQ(studio->gameFgdPaths(), QStringList{game});
    EXPECT_TRUE(studio->catalog().classes().contains("game_fixture"));
    EXPECT_EQ(activeGameFgds(prefs), QStringList{game});
    EXPECT_TRUE(prefs.value("editor/game/resources").toMap().value("wads").toStringList().isEmpty());
    Window reopened;
    auto* restored = static_cast<EntityStudio*>(reopened.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->fgdPaths(), studio->fgdPaths());
    ASSERT_TRUE(w.activateCompilerUpdate(w.compilerUpdateContext(), Family::ZHLT, fixture.filePath("zh"), false));
    EXPECT_FALSE(editor->hasMaterial("GRID"));
    EXPECT_TRUE(editor->hasMaterial("GAMS_RELAY"));
    for (auto* view : {studio, restored}) {
        EXPECT_TRUE(view->catalog().classes().contains("game_fixture"));
        EXPECT_TRUE(view->catalog().classes().contains("zh_fixture"));
        EXPECT_FALSE(view->catalog().classes().contains("sd_fixture"));
    }
    QTimer::singleShot(0, &w, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { d->reject(); });
        auto* wads = d->findChild<QListWidget*>("loadedMapWads");
        ASSERT_EQ(wads->count(), 1);
        EXPECT_EQ(QFileInfo(wads->item(0)->text()), QFileInfo(zhWad));
    });
    w.findChild<QAction*>("configureStudio")->trigger();
    ASSERT_TRUE(studio->importFgds({game, zh}));
    EXPECT_EQ(studio->fgdPaths().size(), 2);
    w.findChild<QLineEdit*>("toolDir")->clear();
    EXPECT_EQ(studio->gameFgdPaths(), (QStringList{game, zh}));
    EXPECT_FALSE(studio->catalog().classes().contains("sd_fixture"));
    ASSERT_TRUE(w.activateCompilerUpdate(w.compilerUpdateContext(), Family::SDHLT, fixture.filePath("sd"), false));
    EXPECT_TRUE(editor->hasMaterial("GRID"));
    EXPECT_FALSE(editor->hasMaterial("GAMS_RELAY"));
    EXPECT_TRUE(studio->catalog().classes().contains("sd_fixture"));
    EXPECT_TRUE(studio->gameFgdPaths().contains(zh));
}
TEST(Desktop, InvalidCompilerFgdKeepsGameDefinitionsAndCanBeRetried) {
    QTemporaryDir fixture;
    const auto fgd = fixture.filePath("sdhlt.fgd");
    const auto game = fixture.filePath("game.fgd");
    ASSERT_TRUE(writeFile(game, "@PointClass = game_fixture []"));
    ASSERT_TRUE(writeFile(fgd, "@include \"missing.fgd\""));
    EntityStudio studio;
    const auto zhlt = fixture.filePath("zhlt.fgd");
    ASSERT_TRUE(writeFile(zhlt, "@PointClass = zh_fixture []"));
    ASSERT_TRUE(studio.importFgds({game}, {fgd, zhlt}));
    EXPECT_EQ(studio.fgdPaths(), (QStringList{game, zhlt}));
    ASSERT_TRUE(writeFile(fgd, "@PointClass = sd_fixture []"));
    ASSERT_TRUE(studio.importFgds({game}));
    EXPECT_TRUE(studio.catalog().classes().contains("sd_fixture"));
    EXPECT_TRUE(studio.catalog().classes().contains("game_fixture"));
}
TEST(Desktop, DiskBuildResolvesDeclaredCompilerWadFromToolDirectory) {
    QTemporaryDir fixture;
    ASSERT_TRUE(fixture.isValid());
    ASSERT_TRUE(QDir(fixture.path()).mkdir("tools"));
    const auto tools = fixture.filePath("tools");
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad"),
                           tools + "/Sdhlt.wad"));
    Project p;
    p.root = fixture.path();
    p.map = fixture.filePath("test.map");
    const QByteArray map = "{\"classname\" \"worldspawn\" \"wad\" \"sdhlt.wad\"}";
    ASSERT_TRUE(writeFile(p.map, map));
    ASSERT_TRUE(p.create());
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("family", int(Family::SDHLT));
    prefs.setValue("toolDir", tools);
    for (const auto& stage : stageNames) {
        prefs.setValue("editor/compiler/" + stage + "/family", int(Family::Mock) + 1);
        prefs.setValue("editor/compiler/" + stage + "/directory", MOCK_DIR);
    }
    Window w;
    ASSERT_TRUE(w.openProject(fixture.filePath("project.gams")));
    w.compile();
    ASSERT_TRUE(wait(w));
    auto* status = w.findChild<QLabel*>("buildStatus");
    ASSERT_EQ(status->text(), "编译成功") << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
    const auto archived = QDir(fixture.filePath("build_qa")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    ASSERT_EQ(archived.size(), 1);
    const QDir snapshot(fixture.filePath("build_qa/" + archived.first() + "/snapshot"));
    EXPECT_EQ(hashFile(snapshot.filePath("Sdhlt.wad")).value(), hashFile(tools + "/Sdhlt.wad").value());
    EXPECT_EQ(readMapBytes(p.map).value(), map);
}
TEST(Desktop, ManagedCompilerActivationPersistsAndPreservesLaterOverrides) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/compiler/VIS/family", int(Family::VHLT) + 1);
    prefs.setValue("editor/compiler/programs", QVariantMap{{"VIS", "previous.exe"}});
    Window w;
    auto before = w.compilerUpdateContext();
    ASSERT_TRUE(w.activateCompilerUpdate(before, Family::UnifiedHLTools, "managed-first", false));
    EXPECT_EQ(w.compilerUpdateContext().value("tools").toString(), "managed-first");
    EXPECT_EQ(w.compilerUpdateContext().value("VIS").toString(), "inherit");
    EXPECT_TRUE(prefs.value("editor/compiler/programs").toMap().isEmpty());
    EXPECT_FALSE(w.activateCompilerUpdate(before, Family::SDHLT, "stale", false));
    w.findChild<QComboBox*>("VISFamily")->setCurrentIndex(int(Family::VHLT) + 1);
    w.findChild<QLineEdit*>("VISDirectory")->setText("my-vis");
    prefs.setValue("editor/compiler/programs", QVariantMap{{"VIS", "my-vis.exe"}});
    ASSERT_TRUE(w.activateCompilerUpdate(w.compilerUpdateContext(), Family::UnifiedHLTools, "managed-next", true));
    Window reopened;
    const auto updated = reopened.compilerUpdateContext();
    EXPECT_EQ(updated.value("tools").toString(), "managed-next");
    EXPECT_EQ(updated.value("VIS").toString(), "VHLT");
    EXPECT_EQ(updated.value("VISDir").toString(), "my-vis");
    EXPECT_EQ(updated.value("programs").toMap().value("VIS").toString(), "my-vis.exe");
    const auto saved = prefs.value("editor/game/profiles").toMap().value(updated.value("profile").toString()).toMap();
    EXPECT_EQ(saved.value("tools").toString(), "managed-next");
    EXPECT_EQ(saved.value("visDir").toString(), "my-vis");
}
TEST(Desktop, AutomaticCompilerUsesSystemBitnessAndCompleteTools) {
    EXPECT_EQ(systemToolArchitecture("i386"), ToolArchitecture::X86);
    EXPECT_EQ(systemToolArchitecture("x86_64"), ToolArchitecture::X64);
    EXPECT_EQ(systemToolArchitecture("arm64"), ToolArchitecture::X64);
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const auto sd = root.filePath("compiler-toolsets/sdhlt");
    const auto hl = root.filePath("compiler-toolsets/hltools");
    ASSERT_TRUE(QDir().mkpath(sd) && QDir().mkpath(hl));
    // Only a PE header is needed for selection. These fixtures never execute.
    auto header = [](quint16 machine) {
        QByteArray bytes(70, 0);
        bytes.replace(0, 2, "MZ");
        qToLittleEndian<quint32>(64, bytes.data() + 60);
        bytes.replace(64, 2, "PE");
        qToLittleEndian<quint16>(machine, bytes.data() + 68);
        return bytes;
    };
    for (const auto& name : stageNames) {
        const auto prefix = sd + "/sdhl" + name.toLower();
        ASSERT_TRUE(writeFile(prefix + ".exe", header(0x14c)));
        ASSERT_TRUE(writeFile(prefix + "_x64.exe", header(0x8664)));
    }
    EXPECT_EQ(automaticCompiler(ToolArchitecture::X64, root.path()), Family::SDHLT);
    ASSERT_TRUE(writeFile(hl + "/hltools.exe", header(0x8664)));
    EXPECT_EQ(automaticCompiler(ToolArchitecture::X64, root.path()), Family::UnifiedHLTools);
    EXPECT_EQ(automaticCompiler(ToolArchitecture::X86, root.path()), Family::SDHLT);
    for (auto arch : {ToolArchitecture::X64, ToolArchitecture::X86}) {
        auto tools = adapterFor(automaticCompiler(arch, root.path()));
        tools->architecture = arch;
        auto folder = bundledCompilerDirectory(tools->family(), arch, root.path());
        ASSERT_FALSE(folder.isEmpty());
        for (int i = 0; i < 4; ++i)
            EXPECT_EQ(windowsToolArchitecture(tools->resolveProgram(Stage(i), folder)), arch);
    }
    ASSERT_TRUE(writeFile(hl + "/hltools.exe", header(0x14c)));
    EXPECT_EQ(automaticCompiler(ToolArchitecture::X64, root.path()), Family::SDHLT);
    EXPECT_EQ(bundledToolArchitecture(root.path()), systemToolArchitecture());
    // Simulate the x86 ZIP without launching any tool.
    for (const auto& name : stageNames)
        ASSERT_TRUE(QFile::remove(sd + "/sdhl" + name.toLower() + "_x64.exe"));
    if (sizeof(void*) == 4) {
        EXPECT_EQ(bundledToolArchitecture(root.path()), ToolArchitecture::X86);
        EXPECT_EQ(automaticCompiler(ToolArchitecture::Auto, root.path()), Family::SDHLT);
        EXPECT_FALSE(bundledCompilerDirectory(Family::SDHLT, ToolArchitecture::Auto, root.path()).isEmpty());
    }
    EXPECT_TRUE(bundledCompilerDirectory(Family::SDHLT, ToolArchitecture::X64, root.path()).isEmpty());
}

TEST(Desktop, BundledProgramsMatchPortableArchitecture) {
    if (!qEnvironmentVariableIsSet("GAMS_VERIFY_PORTABLE_TOOLS")) GTEST_SKIP();
    const auto expected = sizeof(void*) == 8 ? ToolArchitecture::X64 : ToolArchitecture::X86;
    const auto family = automaticCompiler();
    ASSERT_EQ(family, sizeof(void*) == 8 ? Family::UnifiedHLTools : Family::SDHLT);
    EXPECT_EQ(bundledToolArchitecture(), expected);
    const auto adapter = adapterFor(family);
    for (int i = 0; i < stageNames.size(); ++i)
        EXPECT_EQ(windowsToolArchitecture(adapter->resolveProgram(Stage(i), {})), expected);
}

TEST(Desktop, AutomaticCompilerPagesPreserveSettingsUntilExplicitReset) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto preferred = automaticCompiler();
    EXPECT_EQ(profileCompilerFamily("Half-Life", {}), preferred);
    EXPECT_EQ(profileCompilerFamily("Half-Life", {{"family", "ZHLT"}}), Family::ZHLT);
    prefs.setValue("family", int(Family::SDHLT)); // Previous default with no custom paths.
    auto visit = [&](bool customize, bool save) {
        Window window;
        QTimer::singleShot(0, &window, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(d);
            const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
            auto* overview = d->findChild<QWidget*>("compilerOverview");
            auto* custom = d->findChild<QWidget*>("compilerCustom");
            auto* summary = d->findChild<QLabel*>("compilerSelectionSummary");
            EXPECT_FALSE(d->findChild<QTabWidget*>("customCompilerStages"));
            EXPECT_FALSE(d->findChild<QComboBox*>("configurationMainFamily"));
            EXPECT_FALSE(d->findChild<QLineEdit*>("configurationToolDirectory"));
            auto* path = d->findChild<QLineEdit*>("programPathVIS");
            auto* advanced = d->findChild<QPushButton*>("advancedCompilerSettings");
            auto* back = d->findChild<QPushButton*>("backToMainCompiler");
            auto* reset = d->findChild<QPushButton*>("restoreAutomaticCompiler");
            ASSERT_TRUE(overview && custom && summary && path && advanced && back && reset);
            EXPECT_FALSE(d->findChild<QPushButton*>("updateCompiler"));
            EXPECT_TRUE(summary->isVisible() && !path->isVisible());
            EXPECT_TRUE(overview->isVisible() && !custom->isVisible());
            const auto size = d->size();
            auto capture = [&](const QString& file) {
                const auto evidence = qEnvironmentVariable("GAMS_RUN_MAP_SCREENSHOTS");
                QApplication::processEvents();
                if (!evidence.isEmpty() && customize && save)
                    EXPECT_TRUE(d->grab().save(QDir(evidence).filePath(file)));
            };
            capture("automatic.png");
            if (customize) {
                EXPECT_EQ(window.findChild<QComboBox*>("family")->currentData(), familyNames[int(preferred)]);
                EXPECT_TRUE(summary->text().contains("自动"));
                EXPECT_TRUE(summary->text().contains(systemToolArchitecture() == ToolArchitecture::X64 ? "x64" : "x86"));
                EXPECT_FALSE(reset->isEnabled());
            } else {
                EXPECT_EQ(window.findChild<QComboBox*>("VISFamily")->currentData(), "VHLT");
                EXPECT_EQ(path->text(), "D:/VHLT/tools/hlvis_x64.exe");
                ASSERT_TRUE(reset->isEnabled());
                reset->click();
                EXPECT_TRUE(path->text().isEmpty());
                EXPECT_FALSE(reset->isEnabled());
            }
            advanced->click();
            EXPECT_TRUE(!overview->isVisible() && custom->isVisible());
            EXPECT_TRUE(!summary->isVisible() && !advanced->isVisible() && back->isVisible());
            EXPECT_FALSE(d->findChild<QPushButton*>("probeConfiguredCompilers")->isVisible());
            EXPECT_TRUE(custom->findChildren<QComboBox*>().isEmpty());
            ASSERT_EQ(custom->findChildren<QLineEdit*>().size(), 4);
            int lastBottom = -1;
            for (const auto& stage : stageNames) {
                auto* field = custom->findChild<QLineEdit*>("programPath" + stage);
                ASSERT_TRUE(field && field->isVisible());
                EXPECT_TRUE(field->accessibleName().startsWith(stage == "RAD" ? QString("LIGHT") : stage));
                EXPECT_GT(field->geometry().top(), lastBottom);
                lastBottom = field->geometry().bottom();
                if (customize) field->setText("D:/VHLT/tools/hl" + stage.toLower() + "_x64.exe");
            }
            ASSERT_EQ(custom->findChildren<QPushButton*>().size(), 5);
            capture("advanced.png");
            EXPECT_EQ(size, d->size());
            back->click();
            EXPECT_TRUE(summary->isVisible() && !custom->isVisible());
            if (customize) {
                EXPECT_TRUE(reset->isEnabled());
                EXPECT_TRUE(d->findChild<QLabel*>("compilerStageSummary")->text().contains("hlvis_x64.exe"));
                advanced->click();
                EXPECT_EQ(path->text(), "D:/VHLT/tools/hlvis_x64.exe");
                back->click();
            }
            d->findChild<QDialogButtonBox*>()->button(save ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        window.findChild<QAction*>("configureCompiler")->trigger();
    };
    visit(true, false);
    EXPECT_TRUE(prefs.value("editor/compiler/programs").toMap().isEmpty());
    visit(true, true);
    EXPECT_EQ(prefs.value("editor/compiler/VIS/family").toInt(), 1 + int(Family::VHLT));
    visit(false, false);
    EXPECT_EQ(prefs.value("editor/compiler/programs").toMap().value("VIS").toString(), "D:/VHLT/tools/hlvis_x64.exe");
    visit(false, true);
    EXPECT_TRUE(prefs.value("editor/compiler/automatic").toBool());
    EXPECT_TRUE(prefs.value("editor/compiler/programs").toMap().isEmpty());
    EXPECT_EQ(prefs.value("editor/compiler/VIS/family").toInt(), 0);
}

TEST(Desktop, FourProgramPathsSelectMixedToolsAndReadClassicBanners) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const auto dir = root.filePath("mixed tools");
    ASSERT_TRUE(QDir().mkpath(dir));
    const auto mock = MockAdapter().resolveProgram(Stage::CSG, MOCK_DIR);
    const QStringList names{"sdhlcsg", "hlbsp", "hlvis", "hltools"};
    const QList<QByteArray> help{
        "sdHLCSG v1.2.0\nusage: mapfile\n  -brushunion # : overlap\n",
        "hlbsp v3.4 VL34\nusage: mapfile\n  -maxnodesize # : size\n",
        "hlvis v3.4 Final\nusage: bspfile\n  -fast : quick\n",
        "usage\n  hltools rad [options] <map>\n  -gpu    lighting\n"};
    for (int i = 0; i < names.size(); ++i) {
        ASSERT_TRUE(QFile::copy(mock, dir + "/" + names[i] + ".exe"));
        ASSERT_TRUE(writeFile(dir + "/" + (i == 3 ? QString("rad") : names[i]) + ".mock-help", help[i]));
    }
    Window w;
    QTimer::singleShot(0, &w, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
        d->findChild<QPushButton*>("advancedCompilerSettings")->click();
        for (int i = 0; i < names.size(); ++i) {
            auto* field = d->findChild<QLineEdit*>("programPath" + stageNames[i]);
            ASSERT_TRUE(field && field->isVisible());
            field->setText('"' + QDir::toNativeSeparators(dir + "/" + names[i] + ".exe") + '"');
        }
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    w.findChild<QAction*>("configureCompiler")->trigger();
    Window reopened;
    const auto programs = reopened.compilerUpdateContext().value("programs").toMap();
    for (int i = 0; i < names.size(); ++i)
        EXPECT_EQ(programs.value(stageNames[i]).toString(), dir + "/" + names[i] + ".exe");
    QTimer::singleShot(0, &reopened, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        const auto close = qScopeGuard([&] { d->reject(); });
        auto* stages = d->findChild<QComboBox*>("compilerParameterStage");
        auto* options = d->findChild<QComboBox*>("compilerParameterOption");
        ASSERT_TRUE(stages && options);
        const QStringList expected{"SDHLT", "VHLT", "ZHLT", "HLTools"};
        const QStringList flags{"-brushunion", "-maxnodesize", "-fast", "-gpu"};
        for (int i = 0; i < names.size(); ++i) {
            stages->setCurrentText(stageNames[i]);
            ASSERT_TRUE(QTest::qWaitFor([&] { return options->findText(flags[i]) >= 0; }, 15000));
            EXPECT_TRUE(options->accessibleName().startsWith(expected[i]));
        }
    });
    reopened.findChild<QAction*>("editorBuildOptions")->trigger();
}

TEST(Desktop, CounterStrikeDefaultsAndAdvancedSingleStageOverrides) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/compiler/localDirectories", QVariantMap{{"VHLT", "vhlt-tools"}});
    Window w;
    w.show();
    auto* main = w.findChild<QComboBox*>("family");
    ASSERT_TRUE(main);
    EXPECT_EQ(main->currentData(), familyNames[int(automaticCompiler())]);
    for (const auto& name : stageNames)
        EXPECT_EQ(w.findChild<QComboBox*>(name + "Family")->currentData(), "inherit");
    for (const auto& name : stageNames) {
        QTimer::singleShot(0, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(d);
            const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
            auto* toggle = d->findChild<QPushButton*>("advancedCompilerSettings");
            auto* program = d->findChild<QLineEdit*>("programPath" + name);
            ASSERT_TRUE(toggle && program);
            EXPECT_FALSE(program->isVisible());
            toggle->click();
            EXPECT_TRUE(program->isVisible());
            program->setText("D:/VHLT/tools/hl" + name.toLower() + "_x64.exe");
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
            for (const auto& stage : stageNames)
                EXPECT_EQ(w.findChild<QComboBox*>(stage + "Family")->currentData(), stage == name ? "VHLT" : "inherit");
            program->clear();
            d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        w.findChild<QAction*>("configureCompiler")->trigger();
        EXPECT_EQ(main->currentData(), familyNames[int(automaticCompiler())]);
        EXPECT_EQ(w.findChild<QComboBox*>(name + "Family")->currentData(), "inherit");
    }
    // An old profile could have saved the former default without writing a global family index.
    prefs.remove("family");
    prefs.setValue("editor/game/profiles", QVariantMap{{"Counter-Strike", QVariantMap{{"family", "ZHLT"}}}});
    Window reopened;
    EXPECT_EQ(reopened.findChild<QComboBox*>("family")->currentData(), "ZHLT");
}
TEST(Desktop, ConfigurationPagesAndApplyCancel) {
    // Isolate the two FGD fixtures from the built-in HLTools entity classes.
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("family", int(Family::Mock));
    QTemporaryDir fixture;
    ASSERT_TRUE(fixture.isValid());
    const auto fgd = fixture.filePath("layout.fgd");
    ASSERT_TRUE(writeFile(fgd, "@PointClass = layout_fixture : \"Layout test\" []\n"));
    const auto additional = fixture.filePath("extra.fgd");
    ASSERT_TRUE(writeFile(additional, "@PointClass = extra_fixture : \"Second FGD\" []\n"));
    Window w;
    w.show();
    auto* grid = w.findChild<QComboBox*>("editorGrid");
    auto* tools = w.findChild<QLineEdit*>("toolDir");
    ASSERT_TRUE(grid && tools);
    const QString oldPath = tools->text();
    const QString oldGrid = grid->currentText();
    const QString newGrid = oldGrid == "32" ? "16" : "32";
    QStringList names{"常规", "2D视图", "3D视图", "游戏配置", "杂项"};
    QList<QStringList> groups{{"编辑器窗口", "显示与纹理", "选择与编辑", "内存使用量"}, {"选项", "网格"},
                                    {"性能表现", "相机", "导航"}, {"配置设置"}, {"备份"}};
#ifdef GAMS_GEMINI_ASSISTANT
    names << "AI 接口";
    groups.append(QStringList{"Google Gemini"});
#endif
    names << "快捷键";
    groups.append(QStringList{});
    auto visit = [&](const char* action, auto inspect) {
        bool visited = false;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            visited = true;
            inspect(dialog);
        });
        timer.start(0);
        auto* entry = w.findChild<QAction*>(action);
        ASSERT_TRUE(entry);
        entry->trigger();
        EXPECT_TRUE(visited);
    };
    visit("configureStudio", [&](QDialog* d) {
        auto* tabs = d->findChild<QTabWidget*>("configurationTabs");
        auto* nested = d->findChild<QTabWidget*>("gameConfigurationTabs");
        ASSERT_TRUE(tabs && nested);
        ASSERT_EQ(tabs->count(), names.size());
        EXPECT_EQ(tabs->currentIndex(), 0);
        ASSERT_EQ(nested->count(), 4);
        const QStringList subNames{"游戏", "目录", "纹理", "编译器"};
        for (int i = 0; i < 4; ++i) EXPECT_EQ(nested->tabText(i), subNames[i]);
        auto* buttons = d->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(buttons);
        const auto output = qEnvironmentVariable("GAMS_CONFIGURATION_SCREENSHOTS");
        auto footerBounds = [&] {
            const QList<QDialogButtonBox::StandardButton> order{
                QDialogButtonBox::Ok, QDialogButtonBox::Cancel, QDialogButtonBox::Apply};
            int lastRight = -1;
            for (auto role : order) {
                auto* button = buttons->button(role);
                const QRect bounds(button->mapTo(d, QPoint()), button->size());
                EXPECT_TRUE(button->isVisible() && d->rect().contains(bounds));
                EXPECT_GT(bounds.left(), lastRight);
                EXPECT_GT(bounds.top(), tabs->geometry().bottom());
                lastRight = bounds.right();
            }
        };
        const auto normalSize = d->size();
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QApplication::processEvents();
            EXPECT_EQ(tabs->tabText(i), names[i]);
            QStringList titles;
            for (auto* box : tabs->currentWidget()->findChildren<QGroupBox*>())
                titles << box->title();
            for (const auto& expected : groups[i]) EXPECT_TRUE(titles.contains(expected));
            EXPECT_TRUE(buttons->isVisible());
            footerBounds();
            if (i == 4) {
                auto* maps = d->findChild<QSpinBox*>("editor/backup/mapKeep");
                auto* wads = d->findChild<QSpinBox*>("editor/backup/wadKeep");
                ASSERT_TRUE(maps && wads);
                EXPECT_TRUE(maps->isVisible() && wads->isVisible());
                EXPECT_EQ(maps->mapTo(d,QPoint()).x(),wads->mapTo(d,QPoint()).x());
                EXPECT_EQ(maps->width(),wads->width());
                const auto shot = qEnvironmentVariable("GAMS_BACKUP_SCREENSHOT");
                if (!shot.isEmpty()) EXPECT_TRUE(d->grab().save(shot));
                auto* minutes = d->findChild<QSpinBox*>("editor/backup/minutes");
                auto* keep = d->findChild<QSpinBox*>("editor/backup/keep");
                ASSERT_TRUE(minutes && keep);
                EXPECT_EQ(minutes->mapTo(d, QPoint()).x(), keep->mapTo(d, QPoint()).x());
                EXPECT_EQ(minutes->width(), keep->width());
            }
            EXPECT_FALSE(titles.contains("Steam 云"));
            if (!output.isEmpty())
                EXPECT_TRUE(d->grab().save(QDir(output).filePath(QString("configuration-%1.png").arg(i + 1))));
        }
        // A short display scrolls the page body while keeping every footer action accessible.
        d->resize(normalSize.boundedTo(QSize(430, 380)));
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QApplication::processEvents();
            auto* scroll = qobject_cast<QScrollArea*>(tabs->currentWidget());
            ASSERT_TRUE(scroll);
            auto* bar = scroll->verticalScrollBar();
            bar->setValue(bar->maximum());
            footerBounds();
            bar->setValue(0);
        }
        d->resize(normalSize);
        auto* edit = d->findChild<QComboBox*>("configGridSize");
        auto* path = d->findChild<QLineEdit*>("programPathBSP");
        ASSERT_TRUE(edit && path);
        edit->setCurrentText(newGrid);
        path->setText(MockAdapter().resolveProgram(Stage::BSP, MOCK_DIR));
        EXPECT_EQ(grid->currentText(), oldGrid);
        EXPECT_EQ(tools->text(), oldPath);
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_TRUE(d->isVisible());
        EXPECT_EQ(grid->currentText(), newGrid);
        edit->setCurrentText(oldGrid);
        path->setText("discarded");
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    EXPECT_EQ(grid->currentText(), newGrid);
    EXPECT_EQ(tools->text(), oldPath);
    visit("configureCompiler", [&](QDialog* d) {
        EXPECT_EQ(d->findChild<QTabWidget*>("configurationTabs")->currentIndex(), 3);
        EXPECT_EQ(d->findChild<QTabWidget*>("gameConfigurationTabs")->currentIndex(), 3);
        auto* path = d->findChild<QLineEdit*>("programPathBSP");
        EXPECT_EQ(path->text(), MockAdapter().resolveProgram(Stage::BSP, MOCK_DIR));
        path->clear();
        d->findChild<QComboBox*>("configGridSize")->setCurrentText(oldGrid);
        auto* files = d->findChild<QListWidget*>("configurationFgdFiles");
        files->clear();
        files->addItem(fgd);
        files->addItem(additional);
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
        auto* point = d->findChild<QComboBox*>("configurationPointClass");
        auto* brush = d->findChild<QComboBox*>("configurationBrushClass");
        ASSERT_TRUE(point && brush);
        EXPECT_EQ(point->maxVisibleItems(), 10);
        EXPECT_EQ(brush->maxVisibleItems(), 10);
        ASSERT_EQ(point->count(), 2);
        point->setCurrentText("layout_fixture");
        EXPECT_TRUE(point->currentData(Qt::ToolTipRole).toString().isEmpty());
        auto* source = d->findChild<QLabel*>("configurationPointClassSource");
        ASSERT_TRUE(source);
        EXPECT_TRUE(source->text().contains("layout.fgd"));
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    Window reopened;
    EXPECT_EQ(reopened.findChild<QComboBox*>("editorGrid")->currentText(), oldGrid);
    EXPECT_EQ(reopened.findChild<QLineEdit*>("toolDir")->text(), oldPath);
    auto* studio = static_cast<EntityStudio*>(reopened.findChild<QWidget*>("mapStudio"));
    EXPECT_TRUE(studio->catalog().classes().contains("layout_fixture"));
    EXPECT_TRUE(studio->catalog().classes().contains("extra_fixture"));
    EXPECT_EQ(reopened.findChild<QComboBox*>("editorPointClass")->currentText(), "layout_fixture");
    prefs.remove("editor/game/fgds");
    prefs.remove("editor/defaultPointClass");
}
static void configureAppearance(Window& window, auto edit) {
    bool visited = false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* choice = dialog->findChild<QComboBox*>("appearance/theme");
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(choice && buttons);
        visited = true;
        edit(*choice, *buttons);
    });
    auto* action = window.findChild<QAction*>("configureStudio");
    ASSERT_TRUE(action);
    timer.start(0);
    action->trigger();
    EXPECT_TRUE(visited);
}

TEST(Desktop, WorkspaceTitleFollowsWelcomeAndEditorTheme) {
    auto* hints = QApplication::styleHints();
    if (hints->colorScheme() == Qt::ColorScheme::Unknown) GTEST_SKIP() << "No platform color scheme";
    const auto restore = qScopeGuard([&] { hints->unsetColorScheme(); });
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("assistant/beginnerGuideShown", true);
    prefs.setValue("appearance/theme", "light");
    hints->setColorScheme(Qt::ColorScheme::Dark);
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    EXPECT_EQ(hints->colorScheme(), Qt::ColorScheme::Light);
    const auto caption = [&](QString name, bool dark) {
        SCOPED_TRACE(name.toStdString());
        QApplication::processEvents();
        EXPECT_FALSE(host.windowFlags().testFlag(Qt::FramelessWindowHint));
        // Pixel checks require a visible, unobstructed Windows desktop.
        const auto output = qEnvironmentVariable("GAMS_TITLE_SCREENSHOTS");
        if (output.isEmpty() || QApplication::platformName() != "windows") return;
        QTest::qWait(250);
        const auto frame = host.frameGeometry().intersected(host.screen()->geometry());
        const auto top = host.mapToGlobal(QPoint(0, 0));
        const int height = top.y() - frame.top();
        ASSERT_GT(height, 10);
        const auto strip = host.screen()->grabWindow(0, top.x() - host.screen()->geometry().x(),
            frame.top() - host.screen()->geometry().y(), host.width(), height + 25).toImage();
        ASSERT_FALSE(strip.isNull());
        ASSERT_TRUE(strip.save(output + "/" + name + ".png"));
        const auto color = strip.pixelColor(strip.width() * 2 / 3, qRound(height * .6 * strip.devicePixelRatio()));
        EXPECT_EQ(color.lightness() < 128, dark) << color.name().toStdString();
    };
    caption("welcome", true);
    host.showMaximized();
    caption("maximized", true);
    ASSERT_TRUE(host.open([](Window&) -> Result<bool> { return true; }));
    auto* document = host.activeDocument();
    ASSERT_TRUE(document);
    caption("light", false);
    auto selectTheme = [&](const QString& key) {
        configureAppearance(*document, [&](QComboBox& choice, QDialogButtonBox& buttons) {
            choice.setCurrentIndex(choice.findData(key));
            buttons.button(QDialogButtonBox::Ok)->click();
        });
        EXPECT_EQ(prefs.value("appearance/theme").toString(), key);
    };
    selectTheme("dark");
    EXPECT_EQ(hints->colorScheme(), Qt::ColorScheme::Dark);
    caption("dark", true);
    selectTheme("light");
    EXPECT_EQ(hints->colorScheme(), Qt::ColorScheme::Light);
    caption("light-again", false);
    selectTheme("system");
    caption("system", hints->colorScheme() == Qt::ColorScheme::Dark);
    host.requestClose(document);
    ASSERT_FALSE(host.activeDocument());
    caption("welcome-again", true);
}

TEST(Desktop, AppearanceAppliesToLogsAndRestoresSavedTheme) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap saved;
    for (const auto& key : prefs.allKeys()) saved.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) prefs.setValue(it.key(), it.value());
        QApplication::styleHints()->unsetColorScheme();
    });
    prefs.clear();

    const QString sample = "CSG 完成\nBSP 完成";
    auto expectLogTheme = [](const QPlainTextEdit& log, Qt::ColorScheme scheme) {
        const auto palette = log.viewport()->palette();
        const int background = palette.color(QPalette::Active, QPalette::Base).lightness();
        const int text = palette.color(QPalette::Active, QPalette::Text).lightness();
        SCOPED_TRACE(log.objectName().toStdString());
        if (scheme == Qt::ColorScheme::Dark) EXPECT_GT(text - background, 100);
        if (scheme == Qt::ColorScheme::Light) EXPECT_GT(background - text, 100);
    };
    Qt::ColorScheme systemScheme;
    {
        Window window;
        window.show();
        // The first viewport paint logs the renderer before we seed the theme test's log.
        ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
        QApplication::processEvents();
        systemScheme = QApplication::styleHints()->colorScheme();
        auto* console = window.findChild<QPlainTextEdit*>("console");
        auto* dock = window.findChild<QDockWidget*>("editorMessages");
        ASSERT_TRUE(console && dock);
        auto* messages = qobject_cast<QPlainTextEdit*>(dock->widget());
        ASSERT_TRUE(messages);
        console->setPlainText(sample);
        configureAppearance(window, [&](QComboBox& choice, QDialogButtonBox& buttons) {
            ASSERT_EQ(choice.count(), 3);
            EXPECT_EQ(choice.itemText(0), "跟随系统");
            EXPECT_EQ(choice.itemText(1), "浅色");
            EXPECT_EQ(choice.itemText(2), "深色");
            EXPECT_EQ(choice.currentData().toString(), "system");
            choice.setCurrentIndex(choice.findData("light"));
            buttons.button(QDialogButtonBox::Apply)->click();
            QApplication::processEvents();
            EXPECT_EQ(prefs.value("appearance/theme").toString(), "light");
            if (systemScheme != Qt::ColorScheme::Unknown) {
                EXPECT_EQ(QApplication::styleHints()->colorScheme(), Qt::ColorScheme::Light);
                expectLogTheme(*console, Qt::ColorScheme::Light);
                expectLogTheme(*messages, Qt::ColorScheme::Light);
            }
            choice.setCurrentIndex(choice.findData("dark"));
            EXPECT_EQ(prefs.value("appearance/theme").toString(), "light");
            buttons.button(QDialogButtonBox::Ok)->click();
        });
        QApplication::processEvents();
        EXPECT_EQ(console->toPlainText(), sample);
        EXPECT_EQ(messages->toPlainText(), sample);
        if (systemScheme != Qt::ColorScheme::Unknown) {
            SCOPED_TRACE("existing window after Apply/OK");
            EXPECT_EQ(QApplication::styleHints()->colorScheme(), Qt::ColorScheme::Dark);
            expectLogTheme(*console, Qt::ColorScheme::Dark);
            expectLogTheme(*messages, Qt::ColorScheme::Dark);
        }
    }
    prefs.sync();
    ASSERT_EQ(prefs.status(), QSettings::NoError);
    ASSERT_EQ(prefs.value("appearance/theme").toString(), "dark");
    // The application palette survives the first window in this process.
    QApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);

    Window reopened;
    reopened.show();
    QApplication::processEvents();
    auto* console = reopened.findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(console);
    if (systemScheme != Qt::ColorScheme::Unknown) {
        SCOPED_TRACE("reopened window");
        EXPECT_EQ(QApplication::styleHints()->colorScheme(), Qt::ColorScheme::Dark);
        expectLogTheme(*console, Qt::ColorScheme::Dark);
    }
    QTemporaryDir build;
    ASSERT_TRUE(build.isValid());
    ASSERT_TRUE(writeFile(build.filePath("build.log"), sample.toUtf8()));
    auto* history = reopened.findChild<QListWidget*>("history");
    auto* logs = reopened.findChild<QPushButton*>("viewStageLogs");
    ASSERT_TRUE(history && logs);
    auto* item = new QListWidgetItem("模拟构建", history);
    item->setData(Qt::UserRole, build.path());
    history->setCurrentItem(item);
    ASSERT_TRUE(logs->isEnabled());
    bool viewedLog = false;
    QTimer::singleShot(0, &reopened, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        auto* viewer = dialog->findChild<QPlainTextEdit*>("stageLogText");
        ASSERT_TRUE(viewer);
        viewedLog = true;
        EXPECT_EQ(viewer->toPlainText(), sample);
        if (systemScheme != Qt::ColorScheme::Unknown) expectLogTheme(*viewer, Qt::ColorScheme::Dark);
    });
    logs->click();
    EXPECT_TRUE(viewedLog);

    configureAppearance(reopened, [](QComboBox& choice, QDialogButtonBox& buttons) {
        EXPECT_EQ(choice.currentData().toString(), "dark");
        choice.setCurrentIndex(choice.findData("system"));
        buttons.button(QDialogButtonBox::Cancel)->click();
    });
    EXPECT_EQ(prefs.value("appearance/theme").toString(), "dark");
    configureAppearance(reopened, [](QComboBox& choice, QDialogButtonBox& buttons) {
        EXPECT_EQ(choice.currentData().toString(), "dark");
        choice.setCurrentIndex(choice.findData("system"));
        buttons.button(QDialogButtonBox::Ok)->click();
    });
    QApplication::processEvents();
    EXPECT_EQ(prefs.value("appearance/theme").toString(), "system");
    EXPECT_EQ(QApplication::styleHints()->colorScheme(), systemScheme);
    expectLogTheme(*console, systemScheme);
}
TEST(Desktop, RunMapUsesConfiguredProgramsAndOpensFailedStageLogs) {
    QTemporaryDir root;
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap original;
    for (const auto& key : prefs.allKeys()) original.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = original.cbegin(); it != original.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Project p;
    p.root = root.path();
    p.map = root.filePath("sample.map");
    ASSERT_TRUE(writeFile(p.map, "{\n\"classname\" \"worldspawn\"\n}\n"));
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(p));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->clear();
    MockAdapter adapter;
    auto capture = [](QWidget* widget, const QString& name) {
        const auto output = qEnvironmentVariable("GAMS_WINDOW_OPTIONS_QA");
        if (!output.isEmpty()) {
            QApplication::processEvents();
            EXPECT_TRUE(widget->grab().save(QDir(output).filePath(name)));
        }
    };
    QTimer::singleShot(0, &w, [&] {
        auto* run = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(run);
        auto close = qScopeGuard([&] { if (run->isVisible()) run->reject(); });
        QTimer::singleShot(0, run, [&] {
            auto* config = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(config);
            auto closeConfig = qScopeGuard([&] { if (config->isVisible()) config->reject(); });
            auto* buttons = config->findChild<QDialogButtonBox*>();
            for (int i = 0; i < stageNames.size(); ++i) {
                auto* field = config->findChild<QLineEdit*>("programPath" + stageNames[i]);
                ASSERT_TRUE(field);
                field->setText(adapter.resolveProgram(Stage(i), MOCK_DIR));
            }
            capture(config, "programs.png");
            buttons->button(QDialogButtonBox::Apply)->click();
            config->findChild<QLineEdit*>("programPathBSP")->setText("discarded.exe");
            buttons->button(QDialogButtonBox::Cancel)->click();
        });
        run->findChild<QPushButton*>("runMapConfigureTools")->click();
        run->findChild<QPushButton*>("compileModeSwitch")->click();
        auto* stages = run->findChild<QListWidget*>("compileCommands");
        stages->setCurrentRow(0);
        run->findChild<QLineEdit*>("stageArgumentsCSG")->setText(R"(-threads 2 -verbose -label "$file expert run" "$bspdir/$file")");
        run->findChild<QLineEdit*>("expectedOutputCSG")->setText("$bspdir/$file.p0");
        EXPECT_TRUE(run->findChild<QLabel*>("editorBuildPlan")->text().contains("附加参数：CSG"));
        QTimer::singleShot(0, run, [&] {
            auto* copies = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(copies);
            const auto closeCopies = qScopeGuard([&] { if (copies->isVisible()) copies->reject(); });
            copies->findChild<QPushButton*>("addFileCopy")->click();
            auto* rows = copies->findChild<QTableWidget*>("copyFileRows");
            ASSERT_EQ(rows->rowCount(), 1);
            rows->editItem(rows->item(0, 1));
            auto* editor = rows->findChild<QLineEdit*>();
            ASSERT_TRUE(editor);
            editor->setText("room hull.p0");
            capture(copies, "copy-files.png");
            copies->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        run->findChild<QPushButton*>("editStageFileCopies")->click();
        EXPECT_TRUE(run->findChild<QLabel*>("editorBuildPlan")->text().contains("复制 1 个文件"));
        capture(run, "extra-arguments.png");
        stages->setCurrentRow(1);
        run->findChild<QLineEdit*>("expectedOutputBSP")->setText("absent.prt");
        run->findChild<QLineEdit*>("expectedOutputVIS")->setText("level.prt");
        capture(run, "output-check.png");
        QTimer::singleShot(0, run, [&] {
            auto* manager = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(manager);
            const auto closeManager = qScopeGuard([&] { if (manager->isVisible()) manager->reject(); });
            manager->findChild<QPushButton*>("duplicateProfile")->click();
            manager->findChild<QLineEdit*>("profileEditName")->setText("房间/阶段检查");
            manager->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        run->findChild<QPushButton*>("editCompileProfiles")->click();
        run->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    w.findChild<QAction*>("compileEditorDraft")->trigger();
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译失败");
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    auto* table = w.findChild<QTableWidget*>("buildProvenance");
    ASSERT_TRUE(table);
    EXPECT_EQ(table->findItems("level.p0 → exports/CSG/room hull.p0 · 已复制", Qt::MatchExactly).size(), 1);
    EXPECT_TRUE(w.findChild<QPushButton*>("openBuildCopies")->isEnabled());
    QFile copy(QDir(history->currentItem()->data(Qt::UserRole).toString()).filePath("exports/CSG/room hull.p0"));
    ASSERT_TRUE(copy.open(QIODevice::ReadOnly)) << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
    EXPECT_EQ(copy.readAll(), "mesh");
    EXPECT_EQ(table->findItems("absent.prt · 缺失", Qt::MatchExactly).size(), 1);
    EXPECT_EQ(table->findItems("level.prt · 未执行检查", Qt::MatchExactly).size(), 1);
    auto* logs = w.findChild<QPushButton*>("viewStageLogs");
    ASSERT_TRUE(logs->isEnabled());
    QTimer::singleShot(0, &w, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        auto close = qScopeGuard([&] { d->reject(); });
        auto* viewer = d->findChild<QPlainTextEdit*>("stageLogText");
        auto* files = d->findChild<QComboBox*>("stageLogFiles");
        EXPECT_TRUE(viewer->toPlainText().contains("absent.prt"));
        EXPECT_TRUE(viewer->toPlainText().contains(R"("-threads","2","-verbose","-label","level expert run","level")"));
        files->setCurrentIndex(files->findData("BSP.stdout.log"));
        EXPECT_TRUE(viewer->toPlainText().contains("Starting bsp"));
        capture(d, "stage-log.png");
        EXPECT_EQ(files->findData("VIS.stdout.log"), -1);
    });
    logs->click();
    QString probeOutput;
    ASSERT_NO_FATAL_FAILURE(probeConfiguredTools(w, probeOutput));
    EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "已检测到四个编译阶段");
    // Correct the failed check and update the same named profile in Shift+F9.
    QTimer::singleShot(0, &w, [&] {
        auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(options);
        const auto closeOptions = qScopeGuard([&] { if (options->isVisible()) options->reject(); });
        EXPECT_TRUE(options->windowTitle().contains(QStringLiteral("专家")));
        options->findChild<QLineEdit*>("expectedOutputBSP")->setText("$file.bsp");
        QTimer::singleShot(0, options, [&] {
            auto* manager = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(manager);
            const auto closeManager = qScopeGuard([&] { if (manager->isVisible()) manager->reject(); });
            auto* list = manager->findChild<QListWidget*>("profileList");
            const auto target = list->findItems("房间/阶段检查", Qt::MatchExactly);
            ASSERT_EQ(target.size(), 1);
            list->setCurrentItem(target.first());
            manager->findChild<QPushButton*>("replaceProfile")->click();
            capture(manager, "edit-profiles.png");
            manager->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        options->findChild<QPushButton*>("editCompileProfiles")->click();
        options->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
    });
    w.findChild<QAction*>("editorBuildOptions")->trigger();
    QTimer::singleShot(0, &w, [&] {
        auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(options);
        const auto closeOptions = qScopeGuard([&] { if (options->isVisible()) options->reject(); });
        auto* profiles = options->findChild<QComboBox*>("compileProfiles");
        profiles->setCurrentText("标准编译");
        profiles->setCurrentText("房间/阶段检查");
        EXPECT_EQ(options->findChild<QLineEdit*>("expectedOutputBSP")->text(), "$file.bsp");
        options->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    w.findChild<QAction*>("compileEditorDraft")->trigger();
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功");
    ASSERT_EQ(history->count(), 2);
    EXPECT_EQ(history->findItems("房间/阶段检查", Qt::MatchContains).size(), 2);
    auto* console = w.findChild<QPlainTextEdit*>("console");
    EXPECT_TRUE(console->toPlainText().contains("exports/CSG/room hull.p0"));
    EXPECT_TRUE(console->toPlainText().contains("expert run"));
}
TEST(Desktop, CompiledSyntheticRoomDisplaysAndExportsTopTenLightFaces) {
    QTemporaryDir temp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                           .filePath("light-faces-XXXXXX"));
    ASSERT_TRUE(temp.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    Window window;
    ASSERT_TRUE(window.createProject({temp.path(), fixtures + "room/room.map", {}, fixtures + "compiled/room.bsp",
                                      {fixtures + "room/grid.wad"}}));
    window.inspect(fixtures + "compiled/room.bsp");
    ASSERT_TRUE(wait(window));
    window.findChild<QAction*>("open_qaReport")->trigger();
    auto* report = window.findChild<QTextBrowser*>("qaReportBody");
    ASSERT_TRUE(report);
    EXPECT_TRUE(report->toPlainText().contains("光照采样数最多的 10 个面"));
    QTextTable* ranking = nullptr;
    for (auto* frame : report->document()->rootFrame()->childFrames()) {
        auto* table = qobject_cast<QTextTable*>(frame);
        if (table && table->columns() == 3 &&
            table->cellAt(0, 2).firstCursorPosition().block().text() == "RGB 采样数") ranking = table;
    }
    ASSERT_TRUE(ranking);
    ASSERT_EQ(ranking->rows(), 11);
    auto cell = [&](int row, int col) {
        return ranking->cellAt(row, col).firstCursorPosition().block().text();
    };
    EXPECT_EQ(cell(0, 0), "BSP 面号");
    EXPECT_EQ(cell(0, 1), "纹理名");
    EXPECT_EQ(cell(0, 2), "RGB 采样数");
    // The room's largest light grids are two 15x15, four 15x9, and four 15x3 (or 3x15).
    const int ids[] = {3, 7, 9, 11, 13, 15, 1, 2, 5, 6};
    const int counts[] = {225, 225, 135, 135, 135, 135, 45, 45, 45, 45};
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(cell(i + 1, 0), QString::number(ids[i]));
        EXPECT_EQ(cell(i + 1, 1), "GRID");
        EXPECT_EQ(cell(i + 1, 2), QString::number(counts[i]));
    }

    auto* save = window.findChild<QPushButton*>("exportQa");
    ASSERT_TRUE(save && save->isEnabled());
    save->click();
    QDirIterator files(temp.filePath("build_qa"), {"qa.json"}, QDir::Files, QDirIterator::Subdirectories);
    ASSERT_TRUE(files.hasNext());
    QFile json(files.next());
    ASSERT_TRUE(json.open(QIODevice::ReadOnly));
    const auto rows = QJsonDocument::fromJson(json.readAll())["statistics"]["lightmap_summary"]["top_faces"].toArray();
    ASSERT_EQ(rows.size(), 10);
    QFile html(QFileInfo(json).dir().filePath("qa.html"));
    ASSERT_TRUE(html.open(QIODevice::ReadOnly));
    const auto savedHtml = QString::fromUtf8(html.readAll());
    qsizetype previous = -1;
    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(rows[i].toObject()["face_index"].toInt(-1), ids[i]);
        EXPECT_EQ(rows[i].toObject()["texture"].toString(), "GRID");
        EXPECT_EQ(rows[i].toObject()["rgb_samples"].toInt(-1), counts[i]);
        const auto row = QString("<td>%1</td><td>GRID</td><td>%2</td>").arg(ids[i]).arg(counts[i]);
        const auto position = savedHtml.indexOf(row);
        EXPECT_GT(position, previous);
        previous = position;
    }
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) {
        temp.setAutoRemove(false);
        RecordProperty("report", html.fileName().toStdString());
    }
}

TEST(Desktop, TJunctionReportClearsWhenTheSharedMidpointIsAddedToTheLongEdge) {
    QTemporaryDir temp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                           .filePath("t-junction-XXXXXX"));
    ASSERT_TRUE(temp.isValid());
    Window window;
    const QString room = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (bool split : {false, true}) {
        const QDir dir(temp.filePath(split ? "split" : "original"));
        ASSERT_TRUE(dir.mkpath("."));
        const auto path = dir.filePath("three-rectangles.bsp");
        ASSERT_TRUE(writeFile(path, fixture::tJunctionBsp(split)));
        ASSERT_TRUE(window.createProject({dir.path(), room + "room.map", {}, path, {room + "grid.wad"}}));
        window.inspect(path);
        ASSERT_TRUE(wait(window));
        window.findChild<QAction*>("open_qaReport")->trigger();
        const auto page = window.findChild<QTextBrowser*>("qaReportBody")->toPlainText();
        const QString expected = "世界面 0 在接点 (32, 0, 0) 存在疑似 T 形接缝";
        EXPECT_EQ(page.count("bsp.t_junction"), split ? 0 : 1);
        EXPECT_EQ(page.contains(expected), !split);
        auto* save = window.findChild<QPushButton*>("exportQa");
        ASSERT_TRUE(save && save->isEnabled());
        save->click();
        QDirIterator files(dir.filePath("build_qa"), {"qa.json"}, QDir::Files, QDirIterator::Subdirectories);
        ASSERT_TRUE(files.hasNext());
        QFile json(files.next());
        ASSERT_TRUE(json.open(QIODevice::ReadOnly));
        int warnings = 0;
        for (const auto item : QJsonDocument::fromJson(json.readAll())["items"].toArray()) {
            const auto row = item.toObject();
            if (row["severity"] != "WARNING") continue;
            ++warnings;
            EXPECT_EQ(row["rule_id"], "bsp.t_junction");
            EXPECT_EQ(row["location"], "Faces[0]");
            EXPECT_TRUE(row["description"].toString().contains(expected));
        }
        EXPECT_EQ(warnings, split ? 0 : 1);
        QFile html(QFileInfo(json).dir().filePath("qa.html"));
        ASSERT_TRUE(html.open(QIODevice::ReadOnly));
        EXPECT_EQ(QString::fromUtf8(html.readAll()).count(expected), split ? 0 : 1);
        RecordProperty(split ? "split" : "original", html.fileName().toStdString());
    }
    if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) temp.setAutoRemove(false);
}

TEST(Desktop, FaceGeometryWarningsAppearInTheReportAndClearAfterRepair) {
    QTemporaryDir temp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                           .filePath("face-geometry-XXXXXX"));
    ASSERT_TRUE(temp.isValid());
    Window window;
    const QString room = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (bool fixed : {false, true}) {
        const QDir dir(temp.filePath(fixed ? "repaired" : "original"));
        ASSERT_TRUE(dir.mkpath("."));
        const auto path = dir.filePath("three-faces.bsp");
        ASSERT_TRUE(writeFile(path, fixture::faceGeometryBsp(fixed)));
        ASSERT_TRUE(window.createProject({dir.path(), room + "room.map", {}, path, {room + "grid.wad"}}));
        window.inspect(path);
        ASSERT_TRUE(wait(window));
        window.findChild<QAction*>("open_qaReport")->trigger();
        const auto text = window.findChild<QTextBrowser*>("qaReportBody")->toPlainText();
        EXPECT_EQ(text.count("bsp.face_geometry"), fixed ? 0 : 2);
        EXPECT_EQ(text.contains("BSP 面 1（纹理 STRIPE）的面积为零"), !fixed);
        EXPECT_EQ(text.contains("BSP 面 2（纹理 PANEL）的顶点偏离所属平面，最大距离 4 单位"), !fixed);
        auto* save = window.findChild<QPushButton*>("exportQa");
        ASSERT_TRUE(save && save->isEnabled());
        save->click();
        QDirIterator reports(dir.filePath("build_qa"), {"qa.json"}, QDir::Files, QDirIterator::Subdirectories);
        ASSERT_TRUE(reports.hasNext());
        QFile json(reports.next());
        ASSERT_TRUE(json.open(QIODevice::ReadOnly));
        QStringList locations;
        for (const auto item : QJsonDocument::fromJson(json.readAll())["items"].toArray())
            if (item.toObject()["rule_id"] == "bsp.face_geometry")
                locations << item.toObject()["location"].toString();
        EXPECT_EQ(locations, (fixed ? QStringList{} : QStringList{"Faces[1]", "Faces[2]"}));
        QFile html(QFileInfo(json).dir().filePath("qa.html"));
        ASSERT_TRUE(html.open(QIODevice::ReadOnly));
        EXPECT_EQ(html.readAll().count("bsp.face_geometry"), fixed ? 0 : 2);
        RecordProperty(fixed ? "repaired" : "original", html.fileName().toStdString());
    }
    if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) temp.setAutoRemove(false);
}

TEST(Desktop, SyntheticBspReportsOnlyTheFaceUsingAllFourLightStyles) {
    QTemporaryDir root(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                           .filePath("three-style-faces-XXXXXX"));
    ASSERT_TRUE(root.isValid());
    const auto bsp = root.filePath("three-faces.bsp");
    ASSERT_TRUE(writeFile(bsp, fixture::lightStyleFacesBsp()));
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    Window window;
    ASSERT_TRUE(window.createProject({root.path(), fixtures + "room.map", {}, bsp, {fixtures + "grid.wad"}}));
    window.inspect(bsp);
    ASSERT_TRUE(wait(window));
    window.findChild<QAction*>("open_qaReport")->trigger();
    auto* page = window.findChild<QTextBrowser*>("qaReportBody");
    ASSERT_TRUE(page);
    EXPECT_TRUE(page->toPlainText().contains("四个光照样式槽均已用满的面"));
    EXPECT_FALSE(page->toPlainText().contains("溢出"));
    QTextTable* styles = nullptr;
    for (auto* frame : page->document()->rootFrame()->childFrames()) {
        auto* table = qobject_cast<QTextTable*>(frame);
        if (table && table->columns() == 3 &&
            table->cellAt(0, 2).firstCursorPosition().block().text() == "样式编号") styles = table;
    }
    ASSERT_TRUE(styles);
    ASSERT_EQ(styles->rows(), 2);
    EXPECT_EQ(styles->cellAt(1, 0).firstCursorPosition().block().text(), "2");
    EXPECT_EQ(styles->cellAt(1, 1).firstCursorPosition().block().text(), "GRID");
    EXPECT_EQ(styles->cellAt(1, 2).firstCursorPosition().block().text(), "0, 32, 7, 63");
    auto* save = window.findChild<QPushButton*>("exportQa");
    ASSERT_TRUE(save && save->isEnabled());
    save->click();
    QDirIterator files(root.filePath("build_qa"), {"qa.html"}, QDir::Files, QDirIterator::Subdirectories);
    ASSERT_TRUE(files.hasNext());
    QFile html(files.next());
    ASSERT_TRUE(html.open(QIODevice::ReadOnly));
    EXPECT_TRUE(html.readAll().contains("<td>2</td><td>GRID</td><td>0, 32, 7, 63</td>"));
    if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) {
        root.setAutoRemove(false);
        RecordProperty("report", html.fileName().toStdString());
    }
}

TEST(Desktop, InspectsThreeLeafRankingAndExportsWithAndWithoutVis) {
    QTemporaryDir temp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                           .filePath("leaf-ranking-XXXXXX"));
    ASSERT_TRUE(temp.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    Window window;
    for (bool withVis : {true, false}) {
        const QDir dir(temp.filePath(withVis ? "with-vis" : "without-vis"));
        ASSERT_TRUE(dir.mkpath("."));
        const auto path = dir.filePath("three-leaves.bsp");
        ASSERT_TRUE(writeFile(path, fixture::threeLeafRankingBsp(withVis)));
        ASSERT_TRUE(window.createProject({dir.path(), fixtures + "room.map", {}, path, {fixtures + "grid.wad"}}));
        window.inspect(path);
        ASSERT_TRUE(wait(window));
        window.findChild<QAction*>("open_qaReport")->trigger();
        auto* page = window.findChild<QTextBrowser*>("qaReportBody");
        ASSERT_TRUE(page);
        EXPECT_TRUE(page->toPlainText().contains("候选世界面最多的 10 个叶区"));
        EXPECT_EQ(page->toPlainText().contains("无法判断"), !withVis);
        QTextTable* ranking = nullptr;
        for (auto* frame : page->document()->rootFrame()->childFrames()) {
            auto* table = qobject_cast<QTextTable*>(frame);
            if (table && table->cellAt(0, 0).firstCursorPosition().block().text() == "BSP 叶区号") ranking = table;
        }
        if (withVis) {
            ASSERT_TRUE(ranking);
            ASSERT_EQ(ranking->rows(), 4);
            ASSERT_EQ(ranking->columns(), 3);
            const int expected[3][3]{{2, 3, 6}, {3, 2, 5}, {1, 2, 3}};
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    EXPECT_EQ(ranking->cellAt(i + 1, j).firstCursorPosition().block().text(),
                              QString::number(expected[i][j]));
        } else {
            EXPECT_EQ(ranking, nullptr);
        }
        auto* save = window.findChild<QPushButton*>("exportQa");
        ASSERT_TRUE(save && save->isEnabled());
        save->click();
        QDirIterator files(dir.filePath("build_qa"), {"qa.json"}, QDir::Files, QDirIterator::Subdirectories);
        ASSERT_TRUE(files.hasNext());
        QFile json(files.next());
        ASSERT_TRUE(json.open(QIODevice::ReadOnly));
        const auto stats = QJsonDocument::fromJson(json.readAll())["statistics"]["visibility_summary"];
        EXPECT_EQ(stats["status"].toString(), withVis ? "available" : "unavailable");
        EXPECT_EQ(stats["top_leaves"].toArray().size(), withVis ? 3 : 0);
        QFile html(QFileInfo(json).dir().filePath("qa.html"));
        ASSERT_TRUE(html.open(QIODevice::ReadOnly));
        const auto content = html.readAll();
        EXPECT_TRUE(content.contains("Top 10 leaves by candidate world faces"));
        EXPECT_TRUE(content.contains(withVis ? "<td>2</td><td>3</td><td>6</td>" : "Cannot determine"));
        if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) {
            temp.setAutoRemove(false);
            RecordProperty(withVis ? "with_vis" : "without_vis", html.fileName().toStdString());
        }
    }
}

TEST(Desktop, ProjectProbeBuildInspectHistoryAndDiagnosticNavigation) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("test.map");
    QByteArray source = "{\"classname\" \"worldspawn\"}\n";
    ASSERT_TRUE(writeFile(p.map, source));
    Window w;
    w.show();
    QApplication::processEvents();
    EXPECT_TRUE(w.isVisible());
    ASSERT_TRUE(w.createProject(p));
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* family = w.findChild<QComboBox*>("family");
    auto* dir = w.findChild<QLineEdit*>("toolDir");
    auto* status = w.findChild<QLabel*>("buildStatus");
    auto* table = w.findChild<QTableWidget*>("lumps");
    ASSERT_NE(family, nullptr);
    ASSERT_NE(dir, nullptr);
    ASSERT_NE(status, nullptr);
    ASSERT_NE(table, nullptr);
    family->setCurrentIndex(int(Family::Mock));
    dir->setText(MOCK_DIR);
    QString probeOutput;
    ASSERT_NO_FATAL_FAILURE(probeConfiguredTools(w, probeOutput));
    EXPECT_EQ(status->text(), "已检测到四个编译阶段");
    auto* buildButton = w.findChild<QPushButton*>("build");
    ASSERT_NE(buildButton, nullptr);
    buildButton->click();
    ASSERT_TRUE(w.busy());
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(status->text(), "编译成功");
    EXPECT_EQ(table->rowCount(), 15);
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_NE(history, nullptr);
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    history->itemActivated(history->currentItem());
    auto* console = w.findChild<QPlainTextEdit*>("console");
    ASSERT_NE(console, nullptr);
    EXPECT_TRUE(console->toPlainText().contains("Starting rad"));
    auto f = root.filePath("read.bsp");
    ASSERT_TRUE(writeFile(f, fixture::bsp()));
    w.inspect(f);
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(table->rowCount(), 15);
    ASSERT_TRUE(writeFile(f, "bad"));
    w.inspect(f);
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(status->text(), "BSP 检查失败");
    ASSERT_TRUE(writeFile(p.map, source + "// fail-csg"));
    w.compile();
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(status->text(), "编译失败");
    auto* list = w.findChild<QListWidget*>("issues");
    ASSERT_NE(list, nullptr);
    // Preflight warnings may precede the compiler error in the same build.
    const auto failedStage = list->findItems("synthetic stage failure", Qt::MatchContains);
    ASSERT_FALSE(failedStage.isEmpty());
    list->itemActivated(failedStage.first());
    EXPECT_TRUE(console->textCursor().selectedText().contains("synthetic stage failure"));
}
class RelightDesktop : public testing::TestWithParam<bool> {};
TEST(Desktop, HistoryRestoresActualStageInvocationsForF9AndWorkbench) {
    QTemporaryDir root;
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap saved;
    for (const auto& key : prefs.allKeys()) saved.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Project p;
    p.root = root.path();
    p.map = root.filePath("room.map");
    p.wads = {root.filePath("grid.wad")};
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    ASSERT_TRUE(QFile::copy(fixtures + "room.map", p.map));
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", p.wads.first()));
    const auto local = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    const bool syntheticTool = local.isEmpty();
    const auto family = syntheticTool ? Family::Mock : Family::VHLT;
    const QString toolRoot = syntheticTool ? QString(MOCK_DIR) : local;
    const auto alternate = syntheticTool ? root.filePath("alternate tools") : local;
    const auto vis = adapterFor(family)->resolveProgram(Stage::VIS, toolRoot);
    const auto alternateVis = QDir(alternate).filePath(QFileInfo(vis).fileName());
    if (syntheticTool) {
        ASSERT_TRUE(QDir().mkpath(alternate));
        ASSERT_TRUE(QFile::copy(vis, alternateVis));
    }

    QVariantMap arguments;
    for (const auto& name : stageNames) arguments[name] = syntheticTool ? "-label \"room " + name + "\"" : "-verbose";
    arguments["BSP"] = "-threads 2 " + arguments["BSP"].toString();
    const QVariantMap checks{{"CSG", "$file.p0"}, {"BSP", "$file.prt"}, {"RAD", "$file.bsp"}};
    const QVariantList commands{
        QVariantMap{{"enabled", true}, {"source", "$file.prt"}, {"destination", "room portal.prt"}},
        QVariantMap{{"enabled", false}, {"source", "skip.txt"}, {"destination", "skip.txt"}},
        QVariantMap{{"enabled", true}, {"source", "$file.bsp"}, {"destination", "before light.bsp"}}};
    prefs.setValue("editor/build/stageArguments", arguments);
    prefs.setValue("editor/build/expectedOutputs", checks);
    prefs.setValue("editor/build/requireUpdatedOutputs", QStringList{"CSG", "BSP"});
    prefs.setValue("editor/build/fileCopies", QVariantMap{{"BSP", commands}});
    prefs.setValue("editor/build/lightFirst", true);
    prefs.setValue("visQuality", "fast");
    prefs.setValue("extraRad", true);
    prefs.setValue("editor/compiler/VIS/family", int(family) + 1);
    prefs.setValue("editor/compiler/VIS/directory", alternate);
    prefs.setValue("family", int(family));
    prefs.setValue("toolDir", toolRoot);
    prefs.setValue("threads", 5);
    prefs.setValue("timeout", 17);
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(p));
    auto* history = w.findChild<QListWidget*>("history");
    auto* apply = w.findChild<QPushButton*>("restoreBuildSettings");
    ASSERT_TRUE(apply);
    auto f9 = [&] {
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            EXPECT_TRUE(ok->isEnabled());
            if (ok->isEnabled()) ok->click(); else dialog->reject();
        });
        w.findChild<QAction*>("compileEditorDraft")->trigger();
    };
    auto read = [](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const QStringList order{"CSG", "BSP", "RAD", "VIS"};
    QJsonArray baseline;
    QString original;
    QSet<QString> processed;
    for (int run = 0; run < 3; ++run) {
        if (run > 0) {
            w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::ZHLT));
            w.findChild<QComboBox*>("VISFamily")->setCurrentIndex(0);
            w.findChild<QLineEdit*>("VISDirectory")->clear();
            w.findChild<QLineEdit*>("toolDir")->clear();
            w.findChild<QSpinBox*>("buildThreads")->setValue(1);
            w.findChild<QSpinBox*>("stageTimeout")->setValue(1);
            w.findChild<QComboBox*>("stage")->setCurrentIndex(1);
            w.findChild<QComboBox*>("visQuality")->setCurrentIndex(0);
            w.findChild<QCheckBox*>("extraRad")->setChecked(false);
            prefs.remove("editor/build");
            prefs.setValue("editor/build/bspMode", "off");
            prefs.setValue("editor/compiler/programs", QVariantMap{{"BSP", "absent.exe"}});
            for (int i = 0; i < history->count(); ++i)
                if (history->item(i)->data(Qt::UserRole) == original) history->setCurrentRow(i);
            ASSERT_TRUE(apply->isEnabled());
            apply->click();
            EXPECT_EQ(w.findChild<QLineEdit*>("VISDirectory")->text(), alternate);
            EXPECT_EQ(prefs.value("editor/build/expectedOutputs").toMap(), checks);
            EXPECT_EQ(prefs.value("editor/build/fileCopies").toMap()["BSP"].toList(), commands);
        }
        if (run < 2) f9(); else w.findChild<QPushButton*>("build")->click();
        ASSERT_TRUE(wait(w));
        ASSERT_EQ(history->count(), run + 1);
        QString path;
        for (int i = 0; i < history->count(); ++i) {
            const auto dir = history->item(i)->data(Qt::UserRole).toString();
            if (!processed.contains(dir)) path = dir;
        }
        ASSERT_FALSE(path.isEmpty());
        processed.insert(path);
        if (run == 0) original = path;
        const auto manifest = QJsonDocument::fromJson(read(path + "/manifest.json")).object();
        const auto log = read(path + "/build.log");
        ASSERT_EQ(manifest["status"], "succeeded") << log.toStdString();
        EXPECT_EQ(manifest["input_kind"], run == 2 ? "disk" : "draft");
        EXPECT_EQ(manifest["planned_stages"], QJsonArray::fromStringList(order));
        EXPECT_EQ(manifest["options"].toObject()["threads"], 5);
        EXPECT_EQ(manifest["timeout_ms"], 17000);
        EXPECT_FALSE(read(path + "/exports/BSP/room portal.prt").isEmpty());
        EXPECT_TRUE(readBsp(path + "/exports/BSP/before light.bsp"));
        EXPECT_FALSE(QFileInfo::exists(path + "/exports/BSP/skip.txt"));
        QJsonArray actual;
        qsizetype last = -1;
        for (int i = 0; i < order.size(); ++i) {
            const auto name = order[i];
            const auto row = manifest["stages"].toArray().at(i).toObject();
            const QByteArray receipt = syntheticTool ? "Invocation: " : "Command line: ";
            const auto stdoutLog = read(path + "/" + name + ".stdout.log");
            const auto start = stdoutLog.indexOf(receipt);
            ASSERT_GE(start, 0);
            const auto received = stdoutLog.mid(start + receipt.size()).split('\n').first().trimmed();
            auto argv = syntheticTool ? QJsonDocument::fromJson(received).array() :
                QJsonArray::fromStringList(QProcess::splitCommand(QString::fromLocal8Bit(received)));
            ASSERT_FALSE(argv.isEmpty());
            argv[0] = QFileInfo(argv[0].toString()).canonicalFilePath();
            const auto position = log.indexOf(name.toUtf8() + " stdout | " + receipt);
            EXPECT_GT(position, last);
            last = position;
            actual.append(argv);
            EXPECT_EQ(argv.takeAt(0), row["program"]);
            EXPECT_EQ(argv, row["argv"]);
            EXPECT_TRUE(argv.contains(syntheticTool ? "room " + name : "-verbose"));
            EXPECT_TRUE(argv.contains(name == "BSP" ? "2" : "5"));
            if (name == "VIS") {
                EXPECT_EQ(row["program"], QFileInfo(alternateVis).canonicalFilePath());
                EXPECT_TRUE(argv.contains("-fast"));
            }
            if (name == "RAD") EXPECT_TRUE(argv.contains("-extra"));
            if (checks.contains(name)) EXPECT_EQ(row["output_check_result"], name == "RAD" ? "exists" : "created");
        }
        if (run == 0) baseline = actual;
        else EXPECT_EQ(actual, baseline);
    }
    RecordProperty("actual_stage_invocations", QJsonDocument(baseline).toJson(QJsonDocument::Compact).toStdString());
    auto old = QJsonDocument::fromJson(read(original + "/manifest.json")).object();
    auto rows = old["stages"].toArray();
    auto changed = rows.last().toObject();
    changed["program_sha256"] = QString(64, '0');
    rows[rows.size() - 1] = changed;
    old["stages"] = rows;
    ASSERT_TRUE(writeFile(original + "/manifest.json", QJsonDocument(old).toJson()));
    w.findChild<QSpinBox*>("buildThreads")->setValue(9);
    for (int i = 0; i < history->count(); ++i)
        if (history->item(i)->data(Qt::UserRole) == original) history->setCurrentRow(i);
    apply->click();
    EXPECT_EQ(w.findChild<QSpinBox*>("buildThreads")->value(), 9);
    EXPECT_TRUE(w.statusBar()->currentMessage().contains("VIS 工具缺失或已更改"));
}
TEST(CompileOptions, RadTitleFollowsManualBounceAndSkippedStage) {
    QTemporaryDir dir;
    QSettings prefs(dir.filePath("bounce.ini"), QSettings::IniFormat);
    CompileOptions dialog(prefs, "normal", "normal", nullptr);
    auto* group = dialog.findChild<QGroupBox*>("compileRadGroup");
    auto* args = dialog.findChild<QLineEdit*>("stageArgumentsRAD");
    ASSERT_TRUE(group && args);
    EXPECT_TRUE(group->title().contains("反射次数由编译器决定"));
    args->setText("-verbose -BOUNCE \"0\"");
    EXPECT_TRUE(group->title().endsWith("反射 0 次"));
    dialog.findChild<QRadioButton*>("editorRadMode_off")->click();
    EXPECT_TRUE(group->title().endsWith("本次跳过"));
    dialog.findChild<QRadioButton*>("editorRadMode_extra")->click();
    EXPECT_TRUE(group->title().endsWith("反射 0 次"));
    args->setText("-bounce");
    EXPECT_TRUE(group->title().contains("请检查 -bounce 参数"));
}

TEST_P(RelightDesktop, F9AndWorkbenchRelightTheSameRoomBsp) {
    const bool seedHasFastVis = GetParam();
    QTemporaryDir root;
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap saved;
    for (const auto& key : prefs.allKeys()) saved.insert(key, prefs.value(key));
    auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Project project;
    project.root = root.path();
    project.map = root.filePath("room.map");
    project.wads = {root.filePath("grid.wad")};
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    ASSERT_TRUE(QFile::copy(fixture + "room.map", project.map));
    ASSERT_TRUE(QFile::copy(fixture + "grid.wad", project.wads.first()));

    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(project));
    const auto vhlt = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    const auto sdhlt = qEnvironmentVariable("GAMS_RUN_MAP_SDHLT");
    const bool native = !sdhlt.isEmpty() || !vhlt.isEmpty();
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(!sdhlt.isEmpty() ? Family::SDHLT : native ? Family::VHLT : Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(!sdhlt.isEmpty() ? sdhlt : native ? vhlt : QString(MOCK_DIR));
    auto* history = w.findChild<QListWidget*>("history");
    auto runF9 = [&](bool relight, const QString& seed = {}, bool checkOldPortal = false) {
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = QApplication::activeModalWidget();
            ASSERT_TRUE(dialog);
            dialog->findChild<QRadioButton*>(relight ? "editorCsgMode_off" : "editorCsgMode_normal")->click();
            dialog->findChild<QRadioButton*>(relight ? "editorBspMode_off" : "editorBspMode_normal")->click();
            dialog->findChild<QRadioButton*>(!relight && seedHasFastVis ? "editorVisMode_fast" : "editorVisMode_off")->click();
            dialog->findChild<QRadioButton*>(relight ? "editorRadMode_normal" : "editorRadMode_off")->click();
            EXPECT_TRUE(dialog->findChild<QGroupBox*>("compileRadGroup")->title().endsWith(relight ? "反射 4 次" : "本次跳过"));
            dialog->findChild<QLineEdit*>("compileSeedDirectory")->setText(seed);
            if (relight) {
                dialog->findChild<QPushButton*>("compileModeSwitch")->click();
                dialog->findChild<QListWidget*>("compileCommands")->setCurrentRow(3);
                dialog->findChild<QLineEdit*>("expectedOutputRAD")->setText(checkOldPortal ? "$file.prt" : "$file.bsp");
                dialog->findChild<QComboBox*>("outputCheckModeRAD")->setCurrentText(
                    checkOldPortal || native ? "本阶段新建或更新" : "文件存在");
            }
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        w.findChild<QAction*>("compileEditorDraft")->trigger();
        return wait(w);
    };
    ASSERT_TRUE(runF9(false));
    ASSERT_EQ(history->count(), 1);
    const auto seed = history->item(0)->data(Qt::UserRole).toString();
    EXPECT_EQ(QFileInfo::exists(seed + "/VIS.stdout.log"), seedHasFastVis);
    const auto seedHash = hashFile(seed + "/level.bsp");
    ASSERT_TRUE(seedHash);
    RecordProperty("seed_bsp_sha256", seedHash.value().toStdString());
    // Configure a texture directly in the F9 window after producing the BSP.
    QTimer::singleShot(0, &w, [&] {
        auto* options = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(options);
        options->findChild<QRadioButton*>("editorRadMode_normal")->click();
        options->findChild<QLineEdit*>("stageArgumentsRAD")->setText("-bounce 2");
        auto* radGroup = options->findChild<QGroupBox*>("compileRadGroup");
        ASSERT_TRUE(radGroup && radGroup->isVisible());
        EXPECT_TRUE(radGroup->title().endsWith("反射 2 次"));
        QTimer::singleShot(0, options, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* textures = dialog->findChild<QComboBox*>("radTexture");
            auto* value = dialog->findChild<QDoubleSpinBox*>("radBrightness");
            ASSERT_TRUE(textures && value);
            ASSERT_GE(textures->findText("GRID"), 0);
            textures->setCurrentText("GRID");
            const auto nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
            auto restoreDialogs = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled); });
            QTimer::singleShot(0, dialog, [] {
                auto* picker = qobject_cast<QColorDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(picker);
                picker->setCurrentColor(QColor(255,96,24));
                picker->accept();
            });
            dialog->findChild<QPushButton*>("radColor")->click();
            value->setValue(850);
            auto* bounces = dialog->findChild<QSpinBox*>("radPreviewBounces");
            ASSERT_TRUE(bounces);
            bounces->setValue(4);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            ASSERT_EQ(dialog->result(), QDialog::Accepted);
            close.dismiss();
        });
        options->findChild<QPushButton*>("compileTextureLights")->click();
        EXPECT_TRUE(radGroup->title().endsWith("反射 4 次"));
        const auto displayed = options->findChild<QListWidget*>("compileCommands")->item(3)->text();
        EXPECT_TRUE(displayed.contains("-bounce 4"));
        EXPECT_FALSE(displayed.contains("-bounce 2"));
        QTimer::singleShot(0, options, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            dialog->findChild<QSpinBox*>("radPreviewBounces")->setValue(8);
            dialog->reject();
        });
        options->findChild<QPushButton*>("compileTextureLights")->click();
        EXPECT_TRUE(radGroup->title().endsWith("反射 4 次"));
        RecordProperty("f9RadTitle", radGroup->title().toStdString());
        options->reject();
    });
    w.findChild<QAction*>("compileEditorDraft")->trigger();
    QFile radFile(root.filePath("room.rad"));
    ASSERT_TRUE(radFile.open(QIODevice::ReadOnly));
    const auto lightBytes = radFile.readAll();
    EXPECT_EQ(lightBytes, "// GAMS_RAD_BOUNCES 4\nGRID 255 96 24 850\n");
    radFile.close();
    ASSERT_TRUE(runF9(true, seed));
    ASSERT_EQ(history->count(), 2);
    w.findChild<QComboBox*>("buildInput")->setCurrentIndex(0); // Same MAP bytes on disk.
    w.findChild<QComboBox*>("stage")->setCurrentIndex(int(Stage::RAD) + 1);
    w.findChild<QComboBox*>("visQuality")->setCurrentIndex(2); // Unused Full VIS setting.
    w.findChild<QPushButton*>("build")->click();
    ASSERT_TRUE(wait(w));
    ASSERT_EQ(history->count(), 3);
    QSet<QString> sources;
    QString relitHash;
    for (int i = 0; i < history->count(); ++i) {
        const auto dir = history->item(i)->data(Qt::UserRole).toString();
        if (dir == seed) continue;
        QFile frozen(dir + "/snapshot/input.rad");
        ASSERT_TRUE(frozen.open(QIODevice::ReadOnly));
        EXPECT_EQ(frozen.readAll(), lightBytes);
        QFile file(dir + "/manifest.json");
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        const auto record = QJsonDocument::fromJson(file.readAll()).object();
        QFile log(dir + "/build.log");
        ASSERT_TRUE(log.open(QIODevice::ReadOnly));
        ASSERT_EQ(record["status"], "succeeded") << log.readAll().toStdString();
        EXPECT_EQ(record["seed_build_id"], QFileInfo(seed).fileName());
        EXPECT_EQ(record["planned_stages"].toArray(), QJsonArray{"RAD"});
        const auto stages = record["stages"].toArray();
        ASSERT_EQ(stages.size(), 1);
        EXPECT_TRUE(stages.first().toObject()["completed"].toBool());
        EXPECT_EQ(stages.first().toObject()["output_check_result"], native ? "updated" : "exists");
        const auto argv = stages.first().toObject()["argv"].toVariant().toStringList();
        ASSERT_EQ(argv.count("-bounce"), 1);
        EXPECT_EQ(argv.value(argv.indexOf("-bounce") + 1), "4");
        if (!sdhlt.isEmpty()) {
            QFile output(dir + "/RAD.stdout.log");
            ASSERT_TRUE(output.open(QIODevice::ReadOnly));
            const auto seen = QRegularExpression(R"(bounces\s*\[\s*4\s*\])").match(QString::fromLatin1(output.readAll()));
            EXPECT_TRUE(seen.hasMatch());
            RecordProperty("sdhlt_bounces", seen.captured().toStdString());
        }
        EXPECT_FALSE(record["options"].toObject()["full_vis"].toBool());
        sources.insert(record["input_kind"].toString());
        const auto bsp = readBsp(dir + "/level.bsp");
        ASSERT_TRUE(bsp);
        if (native) EXPECT_GT(bsp.value().litFaces, 0);
        if (relitHash.isEmpty()) relitHash = bsp.value().sha256;
        else EXPECT_EQ(bsp.value().sha256, relitHash);
    }
    EXPECT_EQ(sources, (QSet<QString>{"disk", "draft"}));
    RecordProperty("relit_bsp_sha256", relitHash.toStdString());
    if (!seedHasFastVis) {
        ASSERT_TRUE(QFileInfo::exists(seed + "/level.prt"));
        ASSERT_TRUE(runF9(true, seed, true));
        auto* buildButton = w.findChild<QPushButton*>("build");
        auto* provenance = w.findChild<QTableWidget*>("buildProvenance");
        for (bool workbench : {false, true}) {
            if (workbench) {
                buildButton->click();
                ASSERT_TRUE(wait(w));
            }
            EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译失败");
            history->setCurrentRow(0);
            EXPECT_EQ(provenance->findItems("level.prt · 本阶段新建或更新 · 内容未变", Qt::MatchExactly).size(), 1);
        }
        ASSERT_EQ(history->count(), 5);
    }
    EXPECT_EQ(hashFile(seed + "/level.bsp").value(), seedHash.value());
}
INSTANTIATE_TEST_SUITE_P(Room, RelightDesktop, testing::Bool(), [](const testing::TestParamInfo<bool>& p) {
    return p.param ? "WithFastVis" : "GeometryOnly";
});
TEST(Desktop, JackShortcutsConfigureShowAndExportMessages) {
    QTemporaryDir root;
    const bool oldDialogs = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, oldDialogs); });
    Window w;
    w.show();
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &w; }));
    bool configured = false;
    QTimer::singleShot(0, &w, [&] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (d) { configured = true; d->reject(); }
    });
    QTest::keyClick(&w, Qt::Key_F2);
    ASSERT_TRUE(configured);
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &w; }));
    auto* dock = w.findChild<QDockWidget*>("editorMessages");
    const bool wasVisible = dock->isVisible();
    QTest::keyClick(&w, Qt::Key_F3, Qt::AltModifier);
    EXPECT_TRUE(QTest::qWaitFor([&] { return dock->isVisible() != wasVisible; }));
    auto* console = w.findChild<QPlainTextEdit*>("console");
    const QString sample = "CSG 完成\nBSP 完成";
    console->setPlainText(sample);
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitFor([&] { return QApplication::activeWindow() == &w; }));
    QString path = root.filePath("messages.log");
    QTimer::singleShot(0, &w, [&] {
        auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (picker) {
            picker->selectFile(path);
            QMetaObject::invokeMethod(picker, "accept");
        }
    });
    QTest::keyClick(&w, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), sample.toUtf8());
}
TEST(Desktop, BreakCancelsActiveBuildFromConsole) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    Project project;
    project.root = root.path();
    project.map = root.filePath("wait.map");
    ASSERT_TRUE(writeFile(project.map, "{\n\"classname\" \"worldspawn\"\n}\n// wait-csg\n"));
    Window w;
    w.show();
    w.activateWindow();
    ASSERT_TRUE(w.createProject(project));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    auto* cancel = w.findChild<QAction*>("cancelBuild");
    ASSERT_TRUE(cancel);
    EXPECT_FALSE(cancel->isEnabled());
    auto* console = w.findChild<QPlainTextEdit*>("console");
    w.findChild<QDockWidget*>("editorMessages")->show();
    console->setFocus();
    w.compile();
    ASSERT_TRUE(QTest::qWaitFor([&] { return console->toPlainText().contains("Starting csg"); }, 10000));
    EXPECT_TRUE(cancel->isEnabled());
    QTest::keyClick(console, Qt::Key_Pause);
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "已取消编译");
    EXPECT_FALSE(cancel->isEnabled());
}
TEST(Desktop, KeyboardF9CancelInterruptAndRetry) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    Project project;
    project.root = root.path();
    project.map = root.filePath("keyboard.map");
    ASSERT_TRUE(writeFile(project.map, "{\n\"classname\" \"worldspawn\"\n}\n// wait-csg\n"));
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(project));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    auto* console = w.findChild<QPlainTextEdit*>("console");
    auto* history = w.findChild<QListWidget*>("history");
    auto* status = w.findChild<QLabel*>("buildStatus");

    auto pressF9 = [&](Qt::Key response, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        w.activateWindow();
        if (!QTest::qWaitFor([&] { return QApplication::activeWindow() == &w; }))
            return false;
        bool opened = false;
        QTimer responder;
        responder.setSingleShot(true);
        QObject::connect(&responder, &QTimer::timeout, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            opened = true;
            dialog->activateWindow();
            EXPECT_TRUE(QTest::qWaitFor([&] { return dialog->isActiveWindow(); }));
            auto* box = dialog->findChild<QDialogButtonBox*>();
            auto* confirm = box ? box->button(modifiers == Qt::ShiftModifier ? QDialogButtonBox::Save
                                                                            : QDialogButtonBox::Ok) : nullptr;
            EXPECT_TRUE(confirm && confirm->isDefault());
            QTest::keyClick(dialog->focusWidget() ? dialog->focusWidget() : dialog, response);
            if (dialog->isVisible()) {
                ADD_FAILURE() << "Dialog did not handle its confirmation or cancellation key";
                dialog->reject();
            }
        });
        responder.start(0);
        QTest::keyClick(w.centralWidget(), Qt::Key_F9, modifiers);
        return opened;
    };

    EXPECT_TRUE(pressF9(Qt::Key_Return, Qt::ShiftModifier));
    EXPECT_TRUE(pressF9(Qt::Key_Escape));
    EXPECT_FALSE(w.busy());
    EXPECT_EQ(history->count(), 0);
    ASSERT_TRUE(pressF9(Qt::Key_Return));
    ASSERT_TRUE(QTest::qWaitFor([&] { return console->toPlainText().contains("Starting csg"); }, 10000));
    EXPECT_FALSE(pressF9(Qt::Key_Escape));
    // Windows can report Ctrl+Break as the non-text Cancel key.
    QTest::sendKeyEvent(QTest::Click, console, Qt::Key_Cancel, QString(), Qt::ControlModifier);
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(status->text(), "已取消编译");
    EXPECT_EQ(history->count(), 1);
    ASSERT_TRUE(pressF9(Qt::Key_Return));
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(status->text(), "编译成功");
    EXPECT_EQ(history->count(), 2);
}
TEST(Desktop, EntityWarningDoubleClickPropertiesAndSnapshotIdentity) {
    QTemporaryDir dir;
    auto path = dir.filePath("same.bsp");
    auto bytes = fixture::bspWithEntities(R"(
        {"classname" "worldspawn"}
        {"classname" "custom_trigger" "key" "one" "key" "two" "target" "end" "killtarget" "missing"}
        {"targetname" "end"}{"targetname" "end"}
    )");
    ASSERT_TRUE(writeFile(path, bytes));
    Window window;
    window.show();
    window.inspect(path);
    ASSERT_TRUE(wait(window));
    auto* warnings = window.findChild<QListWidget*>("entityWarnings");
    auto* report = window.findChild<QTextBrowser*>("qaReportBody");
    auto* list = window.findChild<QListWidget*>("entityList");
    auto* props = window.findChild<QTableWidget*>("entityProperties");
    auto* links = window.findChild<QListWidget*>("entityLinks");
    auto* identity = window.findChild<QLabel*>("entityIdentity");
    ASSERT_TRUE(warnings && report && list && props && links && identity);
    window.findChild<QAction*>("open_qaReport")->trigger();
    QApplication::processEvents();
    EXPECT_TRUE(report->toPlainText().contains("BSP 检查报告"));
    EXPECT_TRUE(report->toPlainText().contains("严重程度"));
    ASSERT_TRUE(warnings->isVisible());
    ASSERT_EQ(warnings->count(), 1);
    QPoint pos = warnings->visualItemRect(warnings->item(0)).center();
    QTest::mouseClick(warnings->viewport(), Qt::LeftButton, {}, pos);
    QTest::mouseDClick(warnings->viewport(), Qt::LeftButton, {}, pos);
    QApplication::processEvents();
    EXPECT_TRUE(props->isVisible());
    EXPECT_EQ(list->currentRow(), 1);
    EXPECT_EQ(props->editTriggers(), QAbstractItemView::NoEditTriggers);
    ASSERT_EQ(props->rowCount(), 5);
    EXPECT_EQ(props->item(1, 1)->text(), "one");
    EXPECT_EQ(props->item(2, 1)->text(), "two");
    auto digest = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    EXPECT_TRUE(identity->text().contains(digest));
    props->setCurrentCell(3, 0);
    ASSERT_EQ(links->count(), 2);
    links->itemActivated(links->item(0));
    EXPECT_EQ(list->currentRow(), 2);
    ASSERT_EQ(links->count(), 1);
    links->itemActivated(links->item(0));
    EXPECT_EQ(list->currentRow(), 1);
    EXPECT_EQ(props->currentRow(), 3);
    auto* browser = static_cast<EntityBrowser*>(props->window());
    ASSERT_TRUE(writeFile(path, fixture::bsp()));
    window.inspect(path);
    ASSERT_TRUE(wait(window));
    EXPECT_FALSE(browser->locate(digest, 0));
    EXPECT_EQ(warnings->count(), 0);
    ASSERT_TRUE(writeFile(path, "bad"));
    window.inspect(path);
    ASSERT_TRUE(wait(window));
    EXPECT_EQ(list->count(), 0);
    EXPECT_FALSE(props->isVisible());
}

TEST(Desktop, PartialHistoryExportKeepsNewMessagesAcrossSeeksAndRejectsReplacedFile) {
    QTemporaryDir root;
    const auto path = root.filePath("build.log"), output = root.filePath("copy.log");
    const QByteArray row = QByteArray(1023, 'a') + '\n';
    const auto bytes = row.repeated(32768) + "last\n";
    ASSERT_TRUE(writeFile(path, bytes));
    QPlainTextEdit console;
    historyLog::load(console, path);
    console.appendPlainText("附加消息");
    ASSERT_TRUE(historyLog::save(console, output));
    auto read = [](const QString& file) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    const auto first = bytes + QStringLiteral("附加消息").toUtf8();
    EXPECT_TRUE(read(output) == first);
    ASSERT_EQ(historyLog::locate(console, 32769).text(), "last");
    QElapsedTimer clock;
    clock.start();
    for (int i = 0; i < 12; ++i)
        ASSERT_EQ(historyLog::locate(console, 32769).text(), "last");
    qInfo("repeat_seeks_us=%lld", qlonglong(clock.nsecsElapsed()/1000));
    console.appendPlainText("second");
    ASSERT_TRUE(historyLog::save(console, output));
    EXPECT_TRUE(read(output) == first + "\nsecond");
    EXPECT_FALSE(historyLog::save(console, path));
    EXPECT_TRUE(read(path) == bytes);
    ASSERT_TRUE(writeFile(path, "other file\n"));
    EXPECT_FALSE(historyLog::locate(console, 1).isValid());
    EXPECT_FALSE(historyLog::save(console, output));
    EXPECT_TRUE(read(output) == first + "\nsecond");
}
TEST(Desktop, MessagesAddedBeforeLiveTruncationSurviveExport) {
    QTemporaryDir root;
    const auto path = root.filePath("build.log"), copy = root.filePath("copy.log");
    ASSERT_TRUE(writeFile(path, "first\nhidden\nlast\n"));
    QPlainTextEdit console;
    historyLog::appendLive(console, "first", path, false);
    console.appendPlainText("viewport");
    historyLog::appendLive(console, "last", path, true);
    historyLog::finishLive(console);
    console.appendPlainText("after");
    ASSERT_TRUE(historyLog::save(console, copy));
    QFile exported(copy);
    ASSERT_TRUE(exported.open(QIODevice::ReadOnly));
    EXPECT_EQ(exported.readAll(), "first\nhidden\nlast\nviewport\nafter");
    EXPECT_EQ(historyLog::locate(console, 2).text(), "hidden");
}
TEST(Desktop, LargeReportCannotReplaceNewerHistorySelection) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("test.map");
    ASSERT_TRUE(writeFile(p.map, "{}"));
    Window w;
    ASSERT_TRUE(w.createProject(p));
    QStringList paths;
    for (const auto name : {"older", "newer"}) {
        const auto archive = newWorkspace(p, false);
        ASSERT_TRUE(archive);
        paths << archive.value();
        ASSERT_TRUE(writeFile(archive.value() + "/manifest.json", R"({"status":"succeeded"})"));
        Report report;
        report.items.append({"synthetic", "WARNING", name, {}, {}});
        const auto bytes = QByteArray(paths.size() == 1 ? 8 * 1024 * 1024 : 0, ' ') +
                           QJsonDocument(report.json()).toJson();
        ASSERT_TRUE(writeFile(archive.value() + "/qa.json", bytes));
    }
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* history = w.findChild<QListWidget*>("history");
    auto* issues = w.findChild<QListWidget*>("issues");
    ASSERT_TRUE(history && issues);
    ASSERT_EQ(history->count(), 2);
    for (const auto& path : paths) {
        history->setCurrentRow(history->item(0)->data(Qt::UserRole).toString() == path ? 0 : 1);
        history->itemActivated(history->currentItem());
    }
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.findChild<QObject*>("historyReportReader"); }, 5000));
    ASSERT_EQ(issues->count(), 1);
    EXPECT_TRUE(issues->item(0)->text().contains("newer"));
}
TEST(Desktop, DiskCompileKeepsBoundedConsoleAndAllExportedProgress) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("test.map");
    ASSERT_TRUE(writeFile(p.map, "{\n\"classname\" \"worldspawn\"\n}\n// many-lines-csg\n"));
    ASSERT_TRUE(p.create());
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("family", int(Family::Mock));
    prefs.setValue("toolDir", MOCK_DIR);
    Window w;
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* console = w.findChild<QPlainTextEdit*>("console");
    auto* stage = w.findChild<QComboBox*>("stage");
    ASSERT_TRUE(console && stage);
    stage->setCurrentIndex(1);
    if (qEnvironmentVariableIsSet("GAMS_QA_DISK_MAP")) {
        QFile file(p.map);
        ASSERT_TRUE(file.open(QIODevice::Append));
        const QByteArray padding = "//" + QByteArray(1021, 'x') + "\n";
        ASSERT_EQ(file.write(padding.repeated(32768)), 32 * 1024 * 1024);
    }
    QElapsedTimer clock;
    clock.start();
    w.compile();
    const auto submission = clock.nsecsElapsed()/1000;
    ASSERT_TRUE(wait(w));
    qInfo("disk_submit_us=%lld blocks=%d", qlonglong(submission), console->blockCount());
    EXPECT_LE(console->blockCount(), 8192);
    EXPECT_TRUE(console->toPlainText().contains("last diagnostic"));
    const auto output = root.filePath("export.log");
    ASSERT_TRUE(historyLog::save(*console, output));
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll().count("Working 42%"), 30000);
    EXPECT_TRUE(historyLog::locate(*console, 10000).text().contains("Working 42%"));
}
TEST(Desktop, HistoryAcceptsVerifiedSkyAndHullOutsideBrowserFormats) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("sky.map");
    const auto caption = QStringLiteral("中文天空");
    ASSERT_TRUE(writeFile(p.map, "//" + caption.toLocal8Bit() +
        "\n{\n\"classname\" \"worldspawn\"\n\"skyname\" \"test\"\n}\n"));
    ASSERT_TRUE(QDir(p.root).mkpath("gfx/env"));
    const auto pixel = QByteArray::fromHex("000002000000000000000000010001001800ffffff");
    for (const auto side : {"rt", "lf", "bk", "ft", "up", "dn"})
        ASSERT_TRUE(writeFile(root.filePath(QString("gfx/env/test%1.tga").arg(side)), pixel));
    ASSERT_TRUE(writeFile(root.filePath("collision.hull"), "32 32 72\n64 64 64\n32 32 36\n"));
    Window w;
    ASSERT_TRUE(w.createProject(p));
    const auto archive = newWorkspace(p, false);
    ASSERT_TRUE(archive);
    const QDir dir(archive.value());
    QList<Error> errors;
    if (qEnvironmentVariableIsSet("GAMS_QA_DISK_MAP")) {
        const auto wad = root.filePath("large.wad");
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad"), wad));
        QFile file(wad);
        ASSERT_TRUE(file.open(QIODevice::ReadWrite));
        ASSERT_TRUE(file.resize(64 * 1024 * 1024));
        p.wads.append(wad);
    }
    auto frozen = freezeInputs(p, {}, dir, {}, errors, "collision.hull");
    ASSERT_TRUE(frozen);
    ASSERT_TRUE(errors.isEmpty());
    const auto& snapshot = frozen.value().snapshot;
    ASSERT_EQ(snapshot.archivedResources(dir).size(), 6);
    const QJsonObject manifest{{"status","succeeded"}, {"build_id",dir.dirName()}, {"snapshot_id",snapshot.id}};
    ASSERT_TRUE(writeFile(dir.filePath("manifest.json"), QJsonDocument(manifest).toJson()));
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* history = w.findChild<QListWidget*>("history");
    auto* inspect = w.findChild<QPushButton*>("inspectBuildAssets");
    auto* status = w.findChild<QLabel*>("assetStatus");
    ASSERT_TRUE(history && inspect && status);
    history->setCurrentRow(0);
    ASSERT_TRUE(inspect->isEnabled());
    QElapsedTimer submit;
    submit.start();
    inspect->click();
    qInfo("archive_submit_us=%lld", qlonglong(submit.nsecsElapsed()/1000));
    EXPECT_TRUE(status->text().contains("正在建立"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return !status->text().contains("正在建立"); }, 10000));
    EXPECT_TRUE(status->toolTip().contains(snapshot.identity["map_sha256"].toString()))
        << status->text().toStdString();
    auto* view = w.findChild<QPushButton*>("viewFrozenMap");
    ASSERT_TRUE(view && view->isEnabled());
    bool readCaption = false;
    QTimer::singleShot(0, &w, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        if (auto* text = dialog->findChild<QPlainTextEdit*>())
            readCaption = QTest::qWaitFor([&] { return text->toPlainText().contains(caption); }, 5000);
        dialog->accept();
    });
    view->click();
    EXPECT_TRUE(readCaption);
    ASSERT_TRUE(writeFile(dir.filePath("snapshot/input.hull"), "modified"));
    EXPECT_FALSE(verifySnapshot(dir, snapshot.id));
}
TEST(Desktop, HistoryHandlesLargeReportsAndLogsAndExplainsBrokenJson) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("test.map");
    ASSERT_TRUE(writeFile(p.map, "{}"));
    Window w;
    ASSERT_TRUE(w.createProject(p));
    const auto archive = newWorkspace(p, false);
    ASSERT_TRUE(archive);
    const QDir dir(archive.value());
    ASSERT_TRUE(writeFile(dir.filePath("manifest.json"), R"({"status":"failed"})"));
    const auto qa = dir.filePath("qa.json");
    const auto log = dir.filePath("build.log");
    const auto report = R"({"items":[{"severity":"ERROR","rule_id":"test","description":"last-error","location":"build.log:1"}]})";
    constexpr int padding = sizeof(void*) == 8 ? 96 * 1024 * 1024 : 1024;
    ASSERT_TRUE(writeFile(qa, QByteArray(padding, ' ') + report));
    QFile file(log);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_TRUE(file.write("first-line\n") > 0);
    const QByteArray row = QByteArray(1023, 'x') + '\n';
    for (int i = 0; i < 32768; ++i) ASSERT_EQ(file.write(row), row.size());
    ASSERT_TRUE(file.write("last-line\n") > 0);
    file.close();
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* history = w.findChild<QListWidget*>("history");
    auto* issues = w.findChild<QListWidget*>("issues");
    auto* console = w.findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(history && issues && console);
    history->setCurrentRow(0);
    QElapsedTimer submit;
    submit.start();
    history->itemActivated(history->currentItem());
    qInfo("report_submit_us=%lld", qlonglong(submit.nsecsElapsed()/1000));
    if constexpr (sizeof(void*) == 8) EXPECT_EQ(issues->count(), 0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return issues->count() == 1; }, 10000));
    EXPECT_TRUE(console->toPlainText().contains("last-line"));
    ASSERT_EQ(issues->count(), 1);
    EXPECT_TRUE(issues->item(0)->text().contains("last-error"));
    issues->itemActivated(issues->item(0));
    EXPECT_EQ(console->textCursor().selectedText(), "first-line");
    EXPECT_EQ(historyLog::locate(*console, 32770).text(), "last-line");
    const auto copy = root.filePath("export.log");
    ASSERT_TRUE(historyLog::save(*console, copy));
    EXPECT_EQ(hashFile(log).value(), hashFile(copy).value());
    historyLog::clear(*console);
    console->appendPlainText("new build");
    ASSERT_TRUE(historyLog::save(*console, copy));
    EXPECT_EQ(QFileInfo(copy).size(), 9);
    ASSERT_TRUE(writeFile(qa, "{"));
    history->itemActivated(history->currentItem());
    ASSERT_EQ(issues->count(), 1);
    EXPECT_TRUE(issues->item(0)->text().contains("qa.json"));
    QFile oversized(qa);
    ASSERT_TRUE(oversized.open(QIODevice::WriteOnly));
    ASSERT_TRUE(oversized.resize(257LL * 1024 * 1024));
    oversized.close();
    history->itemActivated(history->currentItem());
    ASSERT_EQ(issues->count(), 1);
    EXPECT_TRUE(issues->item(0)->text().contains("MiB"));
}
TEST(Desktop, LargeDiagnosticsBuildsOnlyRequestedRowsAndKeepsLogNumbers) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("test.map");
    ASSERT_TRUE(writeFile(p.map, "{}"));
    Window w;
    ASSERT_TRUE(w.createProject(p));
    const auto archive = newWorkspace(p, false);
    ASSERT_TRUE(archive);
    ASSERT_TRUE(writeFile(archive.value() + "/manifest.json", R"({"status":"succeeded"})"));
    Report report;
    for (int i = 1; i <= 8193; ++i)
        report.items.append({"compiler.warning", i % 2 ? "WARNING" : "INFO", "diagnostic",
                             QString("build.log:%1").arg(i), {}});
    ASSERT_TRUE(writeFile(archive.value() + "/qa.json", QJsonDocument(report.json()).toJson()));
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* history = w.findChild<QListWidget*>("history");
    auto* issues = w.findChild<QListWidget*>("issues");
    ASSERT_TRUE(history && issues);
    history->setCurrentRow(0);
    QElapsedTimer timer;
    timer.start();
    history->itemActivated(history->currentItem());
    const auto submitted = timer.nsecsElapsed() / 1000;
    ASSERT_TRUE(QTest::qWaitFor([&] { return issues->count() == 512; }, 10000));
    qInfo("diagnostics_us=%lld rows=%d submit_us=%lld", qlonglong(timer.nsecsElapsed()/1000),
          issues->count(), qlonglong(submitted));
    ASSERT_EQ(issues->count(), 512);
    auto* page = w.findChild<QSpinBox*>("issuePage");
    ASSERT_TRUE(page);
    EXPECT_EQ(page->maximum(), 9);
    page->setValue(9);
    ASSERT_EQ(issues->count(), 1);
    EXPECT_EQ(issues->item(0)->data(Qt::UserRole).toInt(), 8193);
    history->itemActivated(history->currentItem());
    ASSERT_TRUE(QTest::qWaitFor([&] { return issues->count() == 512; }, 10000));
    EXPECT_EQ(page->value(), 1);
    EXPECT_EQ(issues->count(), 512);
}
TEST(Desktop, ReportPagesKeepAllIssuesAndExportFullArchive) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("test.map");
    ASSERT_TRUE(writeFile(p.map, "{}"));
    Window w;
    ASSERT_TRUE(w.createProject(p));
    const auto archive = newWorkspace(p, false);
    ASSERT_TRUE(archive);
    ASSERT_TRUE(writeFile(archive.value() + "/manifest.json", R"({"status":"succeeded"})"));
    Report report;
    for (int i = 1; i <= 65; ++i)
        report.items.append({"compiler.warning", "WARNING", QString("warning-%1!").arg(i),
                             QString("build.log:%1").arg(i), "check"});
    ASSERT_TRUE(report.save(archive.value()));
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* history = w.findChild<QListWidget*>("history");
    auto* body = w.findChild<QTextBrowser*>("qaReportBody");
    auto* issues = w.findChild<QListWidget*>("issues");
    ASSERT_TRUE(history && body && issues);
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    history->itemActivated(history->currentItem());
    EXPECT_EQ(body->toPlainText().count("warning-"), 32);
    EXPECT_TRUE(body->toPlainText().contains("warning-1!"));
    EXPECT_FALSE(body->toPlainText().contains("warning-33!"));
    auto* page = w.findChild<QSpinBox*>("qaPage");
    auto* next = w.findChild<QPushButton*>("qaNext");
    auto* prev = w.findChild<QPushButton*>("qaPrevious");
    ASSERT_TRUE(page && next && prev);
    EXPECT_EQ(page->maximum(), 3);
    EXPECT_FALSE(prev->isEnabled());
    next->click();
    EXPECT_TRUE(body->toPlainText().contains("warning-33!"));
    EXPECT_TRUE(body->toPlainText().contains("warning-64!"));
    page->setValue(3);
    EXPECT_FALSE(next->isEnabled());
    EXPECT_EQ(body->toPlainText().count("warning-"), 1);
    EXPECT_TRUE(body->toPlainText().contains("warning-65!"));
    ASSERT_EQ(issues->count(), 65);
    EXPECT_EQ(issues->item(64)->data(Qt::UserRole).toInt(), 65);
    auto* save = w.findChild<QPushButton*>("exportQa");
    ASSERT_TRUE(save && save->isEnabled());
    save->click();
    QDirIterator files(root.filePath("build_qa"), {"qa.json"}, QDir::Files, QDirIterator::Subdirectories);
    int exports = 0;
    while (files.hasNext()) {
        QFile json(files.next());
        if (files.fileInfo().absolutePath() == archive.value()) continue;
        ASSERT_TRUE(json.open(QIODevice::ReadOnly));
        EXPECT_EQ(QJsonDocument::fromJson(json.readAll()).object()["items"].toArray().size(), 65);
        QFile html(files.fileInfo().absolutePath() + "/qa.html");
        ASSERT_TRUE(html.open(QIODevice::ReadOnly));
        EXPECT_EQ(html.readAll().count("warning-"), 65);
        ++exports;
    }
    EXPECT_EQ(exports, 1);
    prev->click();
    EXPECT_EQ(page->value(), 2);
    report.items.resize(1);
    ASSERT_TRUE(report.save(archive.value()));
    history->itemActivated(history->currentItem());
    EXPECT_TRUE(page->isHidden());
    EXPECT_EQ(page->value(), 1);
    EXPECT_TRUE(body->toPlainText().contains("warning-1!"));
    EXPECT_EQ(issues->count(), 1);
}
TEST(Desktop, HistoryRefreshReusesRowsAndDetectsExternalChanges) {
    QTemporaryDir root;
    Project p;
    p.root = root.path();
    p.map = root.filePath("test.map");
    ASSERT_TRUE(writeFile(p.map, "{\"classname\" \"worldspawn\"}\n"));
    Window w;
    ASSERT_TRUE(w.createProject(p));
    auto add = [&](const QString& name) {
        const auto dir = root.filePath("build_qa/" + name);
        return QDir().mkpath(dir) && writeFile(dir + "/manifest.json", R"({"status":"succeeded"})");
    };
    ASSERT_TRUE(add("unchanged"));
    ASSERT_TRUE(add("edited"));
    ASSERT_TRUE(add("removed"));
    ASSERT_TRUE(w.openProject(root.filePath("project.gams")));
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_TRUE(history);
    ASSERT_EQ(history->count(), 3);
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    w.findChild<QComboBox*>("buildOutputMode")->setCurrentIndex(0);
    w.findChild<QComboBox*>("stage")->setCurrentIndex(1);
    ASSERT_TRUE(add("external"));
    ASSERT_TRUE(writeFile(root.filePath("build_qa/edited/manifest.json"),
                          R"({"status":"failed","editor_profile":"changed-profile"})"));
    ASSERT_TRUE(QFile::remove(root.filePath("build_qa/removed/manifest.json")));
    w.compile();
    ASSERT_TRUE(wait(w));
    ASSERT_EQ(history->count(), 4);
    EXPECT_EQ(history->findItems("external", Qt::MatchContains).size(), 1);
    EXPECT_EQ(history->findItems("changed-profile", Qt::MatchContains).size(), 1);
    EXPECT_TRUE(history->findItems("removed", Qt::MatchContains).isEmpty());
    int inserted = 0, resets = 0;
    QObject::connect(history->model(), &QAbstractItemModel::rowsInserted, history,
                     [&](const QModelIndex&, int first, int last) { inserted += last - first + 1; });
    QObject::connect(history->model(), &QAbstractItemModel::modelReset, history, [&] { ++resets; });
    w.compile();
    ASSERT_TRUE(wait(w));
    EXPECT_EQ(history->count(), 5);
    EXPECT_EQ(resets, 0);
    EXPECT_EQ(inserted, 1);
}
TEST(Desktop, HistoryLargeProjectLoadsBothGroupsWithoutCrossingProjects) {
    QTemporaryDir first, second;
    Project p;
    p.root = first.path();
    p.map = first.filePath("test.map");
    ASSERT_TRUE(writeFile(p.map, "{}"));
    Window w;
    ASSERT_TRUE(w.createProject(p));
    for (int i = 0; i < 40; ++i) {
        const auto dir = first.filePath(QString(i < 38 ? "build_qa/%1" : "build_release/%1").arg(i));
        ASSERT_TRUE(QDir().mkpath(dir));
        ASSERT_TRUE(writeFile(dir + "/manifest.json", i == 0 ? "{" : R"({"status":"succeeded"})"));
    }
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_TRUE(history);
    ASSERT_TRUE(w.openProject(first.filePath("project.gams")));
    ASSERT_TRUE(QTest::qWaitFor([&] { return history->count() == 39; }, 5000));
    for (int i = 0; i < 39; ++i) {
        const auto dir = history->item(i)->data(Qt::UserRole).toString();
        EXPECT_TRUE(dir.startsWith(first.filePath(i < 37 ? "build_qa/" : "build_release/")));
    }
    ASSERT_TRUE(w.openProject(first.filePath("project.gams")));
    p.root = second.path();
    p.map = second.filePath("second.map");
    ASSERT_TRUE(writeFile(p.map, "{}"));
    ASSERT_TRUE(w.createProject(p));
    QTest::qWait(200);
    EXPECT_EQ(history->count(), 0);
}
TEST(Desktop, OpensArchivedV1ReportAndNewEntityHistory) {
    QTemporaryDir root;
    Project project;
    project.root = root.path();
    project.map = root.filePath("test.map");
    ASSERT_TRUE(writeFile(project.map, "{}"));
    Window window;
    ASSERT_TRUE(window.createProject(project));
    auto workspace = newWorkspace(project, false);
    ASSERT_TRUE(workspace);
    QDir build(workspace.value());
    ASSERT_TRUE(writeFile(build.filePath("manifest.json"), R"({"status":"succeeded"})"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/docs/qa/results/sdk-room/qa.json"),
                            build.filePath("qa.json")));
    ASSERT_TRUE(window.openProject(root.filePath("project.gams")));
    auto* history = window.findChild<QListWidget*>("history");
    auto* open = window.findChild<QPushButton*>("openEntities");
    auto* lumps = window.findChild<QTableWidget*>("lumps");
    ASSERT_TRUE(history && open && lumps);
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    history->itemActivated(history->currentItem());
    EXPECT_EQ(lumps->rowCount(), 15);
    auto* provenance = window.findChild<QTableWidget*>("buildProvenance");
    ASSERT_NE(provenance, nullptr);
    EXPECT_TRUE(provenance->findItems("构建总用时", Qt::MatchExactly).isEmpty());
    EXPECT_TRUE(provenance->findItems("F9 编译方案", Qt::MatchExactly).isEmpty());
    EXPECT_FALSE(window.findChild<QPushButton*>("reuseBuildQuality")->isEnabled());
    EXPECT_FALSE(open->isEnabled());
    auto report = evaluate(inspectBsp(fixture::bspWithEntities(R"({"target" "missing"})")));
    ASSERT_TRUE(report.save(build.path()));
    history->itemActivated(history->currentItem());
    EXPECT_TRUE(open->isEnabled());
    auto* warnings = window.findChild<QListWidget*>("entityWarnings");
    ASSERT_EQ(warnings->count(), 1);
    warnings->itemActivated(warnings->item(0));
    EXPECT_TRUE(window.findChild<QLabel*>("entityIdentity")->text().contains(
        report.stats.value("entity_qa").toObject().value("bsp_sha256").toString()));
}
TEST(Desktop, InspectionSharesReportWithoutLegacyToolWindows) {
    QTemporaryDir dir;
    const auto path = dir.filePath("inspect.bsp");
    const auto bytes = fixture::bsp();
    ASSERT_TRUE(writeFile(path, bytes));
    Window window;
    window.show();
    for (auto* id : {"open_compilerStudio", "open_assetManager", "open_bspInspector",
                     "open3DPreview", "close3DPreview", "previewProgram"})
        EXPECT_FALSE(window.findChild<QObject*>(id)) << id;
    window.inspect(path);
    ASSERT_TRUE(wait(window));
    auto* tabs = window.findChild<QTabWidget*>("reportTabs");
    ASSERT_TRUE(tabs && tabs->isVisible());
    ASSERT_EQ(tabs->count(), 3);
    tabs->setCurrentIndex(2);
    auto* table = tabs->findChild<QTableWidget*>("lumps");
    ASSERT_TRUE(table && table->isVisible());
    EXPECT_EQ(table->rowCount(), 15);
    EXPECT_EQ(table->item(0, 0)->text(), "Entities");
    EXPECT_TRUE(window.findChild<QPushButton*>("openEntities")->isEnabled());
    EXPECT_TRUE(window.findChild<QPushButton*>("viewReportBsp")->isEnabled());
    window.findChild<QPushButton*>("reportBspAssets")->click();
    auto* resources = window.findChild<QTabWidget*>("resourceTabs");
    ASSERT_TRUE(resources && resources->isVisible());
    EXPECT_EQ(resources->currentWidget()->objectName(), "assetManager");
    const auto dirName = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dirName.isEmpty()) {
        EXPECT_TRUE(tabs->window()->grab().save(QDir(dirName).filePath("report.png")));
        EXPECT_TRUE(resources->window()->grab().save(QDir(dirName).filePath("index.png")));
    }
    window.findChild<QAction*>("open_qaReport")->trigger();
    EXPECT_EQ(tabs->currentIndex(), 0);
    QFile source(path);
    ASSERT_TRUE(source.open(QIODevice::ReadOnly));
    EXPECT_EQ(source.readAll(), bytes);
}

// Windows within a test share preferences. Each test starts with its own user profile.
class IsolatedPreferences final : public testing::EmptyTestEventListener {
    QTemporaryDir profiles;
    int next{};
    void OnTestStart(const testing::TestInfo&) override {
        ASSERT_TRUE(profiles.isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profiles.filePath(QString::number(++next)));
    }
};
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QTemporaryDir steam;
    if (!steam.isValid()) return 1;
    qputenv("GAMS_STEAM_ROOT", steam.path().toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    testing::InitGoogleTest(&argc, argv);
    testing::UnitTest::GetInstance()->listeners().Append(new IsolatedPreferences);
    return RUN_ALL_TESTS();
}
