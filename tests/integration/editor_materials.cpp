#include "apps/desktop/texture_replace_dialog.h"
#include "tests/fixtures/brush_operations.h"
#include "tests/fixtures/import_texture.h"
#include "apps/desktop/editor_materials.h"
#include "apps/desktop/brush_paint.h"
#include "core/map_core/autosave.h"
#include "core/map_core/map_copy.h"
#include "apps/desktop/texture_light_file.h"
#include "apps/desktop/texture_light_dialog.h"
#include "apps/desktop/zhlt_texture_help.h"
#include "apps/desktop/wad_browser.h"
#include "apps/desktop/game_textures.h"
#include "apps/desktop/game_resources.h"
#include "apps/desktop/installed_game_models.h"
#include "apps/desktop/game_fgd_profiles.h"
#include <QSlider>
#include <QSpinBox>
#include <QColorDialog>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPainter>
#include <QtEndian>
#include <QDockWidget>
#include <QGroupBox>
#include <QScrollArea>
#include <QScrollBar>
#include "apps/desktop/editor_render.h"
#include "apps/desktop/surface_mapping.h"
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <cmath>
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QCheckBox>
#include <QRadioButton>
#include <QDialogButtonBox>
#include <QListView>
#include <QMenu>
#include <QScopeGuard>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
TEST(TextureLights, LiveViewportFollowsSliderAndOpenPickerThenRestoresOnCancel) {
    QTemporaryDir dir;
    Project project;
    project.root = dir.path();
    project.map = dir.filePath("live.map");
    project.rad = dir.filePath("live.rad");
    project.wads = {QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad")};
    const QByteArray saved = "GRID 255 0 0 140\n";
    ASSERT_TRUE(writeFile(project.rad, saved));
    ASSERT_TRUE(writeFile(project.map, "{\n\"classname\" \"worldspawn\"\n}\n"));
    Window window;
    window.resize(1200, 800);
    window.show();
    ASSERT_TRUE(window.createProject(project));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->activeDraft()->addBox({-48,-48,0},{48,48,96},"GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* modes = camera->findChild<QComboBox*>("viewportModePicker");
    QString renderer;
    const auto clearReporter = qScopeGuard([&] { editor->reportWalkRenderer = {}; });
    editor->reportWalkRenderer = [&](const QString& message) { renderer = message; };
    editor->setViewRenderer(ViewRenderer::Vulkan);
    modes->activated(modes->findData(6));
    ASSERT_EQ(camera->property("viewMode").toInt(), 6);
    QApplication::processEvents();
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    ASSERT_EQ(editor->selectedEntity(), 0);
    auto pixels = [&] {
        const auto image = camera->grab().toImage();
        const int x = image.width()/2, y = image.height()/2;
        QVector3D total;
        for (int j = -10; j <= 10; ++j)
            for (int i = -10; i <= 10; ++i) {
                const auto c = image.pixelColor(x+i, y+j);
                total += QVector3D(c.red(), c.green(), c.blue());
            }
        return total / 441;
    };
    ASSERT_TRUE(QTest::qWaitFor([&] { const auto c = pixels(); return c.x() > c.z()+30; }));
    const auto initial = pixels();
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto cancel = qScopeGuard([&] { dialog->reject(); });
        ASSERT_EQ(camera->property("viewMode").toInt(), 9);
        ASSERT_TRUE(QTest::qWaitFor([&] { const auto c = pixels(); return c.x() > c.z()+10; }));
        auto* slider = dialog->findChild<QSlider*>("radBrightnessSlider");
        ASSERT_TRUE(slider);
        const auto lit = pixels();
        slider->setValue(0);
        ASSERT_TRUE(QTest::qWaitFor([&] { return pixels().x() < lit.x()-10; }));
        dialog->findChild<QDoubleSpinBox*>("radBrightness")->setValue(200);
        QTimer::singleShot(0, dialog, [&] {
            auto* picker = qobject_cast<QColorDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(picker);
            auto close = qScopeGuard([&] { picker->reject(); });
            picker->setCurrentColor(Qt::blue);
            EXPECT_TRUE(QTest::qWaitFor([&] { const auto c = pixels(); return c.z() > c.x()+10; }));
            QFile file(project.rad);
            ASSERT_TRUE(file.open(QIODevice::ReadOnly));
            EXPECT_EQ(file.readAll(), saved);
        });
        dialog->findChild<QPushButton*>("radColor")->click();
        EXPECT_TRUE(QTest::qWaitFor([&] { const auto c = pixels(); return c.x() > c.z()+10; }));
    });
    editor->selectMaterial("GRID");
    editor->findChild<QPushButton*>("dockTextureLight")->click();
    EXPECT_EQ(camera->property("viewMode").toInt(), 6);
    EXPECT_TRUE(QTest::qWaitFor([&] { return (pixels()-initial).length() < 1.; }));
    RecordProperty("renderer", renderer.toStdString());
    QFile file(project.rad);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), saved);
}
TEST(TextureLights, BounceSelectorPersistsOnlyOnSaveAndReopensAtSavedDepth) {
    QTemporaryDir dir;
    const auto path = dir.filePath("lamp.rad");
    const QByteArray original = "PANEL 255 0 0 3600\n";
    ASSERT_TRUE(writeFile(path, original));
    for (int visit = 0; visit < 3; ++visit) {
        const bool save = visit == 1;
        const int initial = visit == 2 ? 8 : 1;
        QList<int> received;
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* count = dialog->findChild<QSpinBox*>("radPreviewBounces");
            ASSERT_TRUE(count);
            EXPECT_EQ(count->value(), initial);
            EXPECT_EQ(received, QList<int>{initial});
            for (int depth : {0, 2, 8}) {
                count->setValue(depth);
                ASSERT_TRUE(QTest::qWaitFor([&] { return received.last() == depth; }));
            }
            if (save) {
                close.dismiss();
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            }
        });
        auto preview = [&](const QHash<QString,QVector3D>& values, int bounces) {
            EXPECT_EQ(values.value("PANEL"), QVector3D(20,0,0));
            received.append(bounces);
        };
        EXPECT_EQ(editTextureLightDialog(nullptr,path,{"PANEL"},"PANEL",nullptr,preview), save);
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        EXPECT_EQ(file.readAll(), visit ? "// GAMS_RAD_BOUNCES 8\n" + original : original);
    }
}

TEST(TextureLights, PreserveOtherEntriesCommentsAndConcurrentChanges) {
    QTemporaryDir dir;
    const auto path = dir.filePath("sample.rad");
    const QByteArray prefix = QByteArray::fromHex("efbbbf") + "// custom\r\nOTHER  200\r\n";
    const auto source = prefix + "lamp  60 70 90 300\t// first\r\nLAMP  80 90 100 ; duplicate\r\n";
    ASSERT_TRUE(writeFile(path, source));
    const auto first = TextureLightFile::open(path), second = TextureLightFile::open(path);
    ASSERT_TRUE(first && second);
    EXPECT_EQ(first.value().entries().value("OTHER").brightness, 200);
    EXPECT_EQ(first.value().entries().value("LAMP").color.name(), "#505a64");
    ASSERT_TRUE(first.value().save({{"LAMP", {QColor(240,98,20), 600}}, {"+0~GLOW", {Qt::white, 0}}}));
    EXPECT_FALSE(second.value().save({{"OTHER", {Qt::white, 10}}}));
    QFile written(path);
    ASSERT_TRUE(written.open(QIODevice::ReadOnly));
    EXPECT_EQ(written.readAll(), prefix + "lamp  240 98 20 600\t// first\r\nLAMP  240 98 20 600 ; duplicate\r\n+0~GLOW 255 255 255 0\r\n");
}
TEST(TextureLights, ChangingOnlyBounceCountPreservesBomCommentsAndDetectsConcurrentEdits) {
    QTemporaryDir dir;
    const auto path = dir.filePath("levels.rad");
    const auto bom = QByteArray::fromHex("efbbbf");
    const QByteArray definitions = "// my notes\r\nLAMP 200\r\n";
    ASSERT_TRUE(writeFile(path, bom + definitions));
    const auto before = TextureLightFile::open(path);
    ASSERT_TRUE(before);
    ASSERT_TRUE(before.value().save({}, 4));
    EXPECT_FALSE(before.value().save({}, 0));
    const auto four = TextureLightFile::open(path);
    ASSERT_TRUE(four);
    EXPECT_EQ(four.value().bounces(), 4);
    ASSERT_TRUE(four.value().save({}, 0));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), bom + "// GAMS_RAD_BOUNCES 0\r\n" + definitions);
}

TEST(TextureLights, SwitchingTexturesRemembersEditsAndCancelLeavesSidecarUntouched) {
    QTemporaryDir dir;
    const auto path = dir.filePath("room.rad");
    for (bool save : {false, true}) {
        QTimer::singleShot(0, [save] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* names = dialog->findChild<QComboBox*>("radTexture");
            auto* power = dialog->findChild<QDoubleSpinBox*>("radBrightness");
            ASSERT_TRUE(names && power);
            ASSERT_EQ(names->currentText(), "WALL");
            power->setValue(450);
            names->setCurrentText("PANEL");
            power->setValue(1900);
            names->setCurrentText("WALL");
            EXPECT_EQ(power->value(), 450);
            if (!save) return;
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            ASSERT_EQ(dialog->result(), QDialog::Accepted);
            close.dismiss();
        });
        EXPECT_EQ(editTextureLightDialog(nullptr, path, {"PANEL","WALL"}, "wall"), save);
        ASSERT_EQ(QFileInfo::exists(path), save);
    }
    auto finished = TextureLightFile::open(path);
    ASSERT_TRUE(finished);
    EXPECT_EQ(finished.value().entries().value("PANEL").brightness, 1900);
    EXPECT_EQ(finished.value().entries().value("WALL").brightness, 450);
}
TEST(TextureLights, FaceMenuUsesHitTextureAndPaletteUsesCurrentTextureInConfiguredFile) {
    QTemporaryDir dir;
    Project project;
    project.root = dir.path();
    project.map = dir.filePath("test.map");
    project.rad = dir.filePath("custom.rad");
    ASSERT_TRUE(writeFile(project.map, "{\n\"classname\" \"worldspawn\"\n}\n"));
    Window window;
    window.show();
    ASSERT_TRUE(window.createProject(project));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->activeDraft()->addBox({-48,-48,0}, {48,48,96}, "LAMP"));
    studio->refreshDraft();
    editor->frame();
    QApplication::processEvents();
    editor->findChild<QLineEdit*>("activeMaterial")->setText("OTHER");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    auto* menu = editor->findChild<QMenu*>("selectionContextMenu");
    ASSERT_TRUE(menu);
    auto* face = menu->findChild<QAction*>("faceTextureLight");
    ASSERT_TRUE(face);
    menu->hide();
    const auto revision = studio->activeDraft()->revision();
    for (const bool fromFace : {true, false}) {
        QTimer::singleShot(0, &window, [fromFace] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* names = dialog->findChild<QComboBox*>("radTexture");
            ASSERT_TRUE(names);
            EXPECT_EQ(names->currentText(), fromFace ? "LAMP" : "OTHER");
            dialog->findChild<QDoubleSpinBox*>("radBrightness")->setValue(fromFace ? 600 : 700);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            ASSERT_EQ(dialog->result(), QDialog::Accepted);
            close.dismiss();
        });
        if (fromFace) face->trigger();
        else editor->findChild<QPushButton*>("dockTextureLight")->click();
    }
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
    const auto file = TextureLightFile::open(project.rad);
    ASSERT_TRUE(file);
    EXPECT_EQ(file.value().entries().value("LAMP").brightness, 600);
    EXPECT_EQ(file.value().entries().value("OTHER").brightness, 700);
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("test.rad")));
}
TEST(InstalledGameModels, RefreshRespectsNewHigherPriorityRootAndChangedSearchOrder) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto first = dir.filePath("first"), last = dir.filePath("last");
    MapModels models;
    models.roots = {first, last};
    ASSERT_TRUE(QDir().mkpath(last + "/models"));
    ASSERT_TRUE(QFile::copy(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl", last + "/models/test.mdl"));
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}\n{\"classname\" \"cycler\" "
        "\"origin\" \"0 0 0\" \"model\" \"models/test.mdl\"}").value(), dir.filePath("scene.map"));
    const auto points = BrushScene::build(draft).points;
    ASSERT_EQ(points.size(), 1);
    auto resolved = [&] {
        models.refresh(draft, points);
        const auto* model = models.get(points.first().entity);
        return model ? model->mesh->source : QString{};
    };
    EXPECT_EQ(resolved(), QFileInfo(last + "/models/test.mdl").canonicalFilePath());
    ASSERT_TRUE(QDir().mkpath(first + "/models"));
    ASSERT_TRUE(QFile::copy(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl", first + "/models/test.mdl"));
    EXPECT_EQ(resolved(), QFileInfo(first + "/models/test.mdl").canonicalFilePath());
    models.roots.swapItemsAt(0, 1);
    EXPECT_EQ(resolved(), QFileInfo(last + "/models/test.mdl").canonicalFilePath());
}
TEST(InstalledGameModels, SharedModelIsResolvedAgainAfterFileAppears) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    MapModels models;
    for (int i = 0; i < 6; ++i) {
        const auto root = dir.filePath(QString::number(i));
        ASSERT_TRUE(QDir().mkpath(root + "/models"));
        models.roots << root;
    }
    constexpr int instances = 3000;
    const QByteArray entity = "{\n\"classname\" \"cycler\"\n\"origin\" \"0 0 16\"\n\"model\" \"models/fan.mdl\"\n}\n";
    const auto document = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n" + entity.repeated(instances));
    ASSERT_TRUE(document);
    MapDraft draft(document.value(), dir.filePath("scene.map"));
    const auto points = BrushScene::build(draft).points;
    ASSERT_EQ(points.size(), instances);
    QElapsedTimer timer;
    timer.start();
    models.refresh(draft, points);
    RecordProperty("missing_refresh_ms", int(timer.elapsed()));
    EXPECT_EQ(models.loadReport().unresolved, instances);
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                            models.roots.last() + "/models/fan.mdl"));
    timer.restart();
    models.refresh(draft, points);
    RecordProperty("present_refresh_ms", int(timer.elapsed()));
    ASSERT_TRUE(models.get(points.first().entity));
    ASSERT_TRUE(models.get(points.last().entity));
    EXPECT_EQ(models.get(points.first().entity)->mesh, models.get(points.last().entity)->mesh);
    EXPECT_EQ(models.loadReport().unresolved, 0);
}

TEST(InstalledGameModels, LocalizedModAndSecondarySteamLibraryRespectSearchOrder) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto steam = dir.filePath("Steam");
    const QDir library(dir.filePath("Steam Library"));
    const QString local = dir.filePath("Standalone");
    const QString game = library.filePath("steamapps/common/GoldSrc Fixture");
    for (const auto& path : {steam + "/steamapps", local + "/cstrike_tchinese/models", local + "/cstrike/models",
                             local + "/valve/models", game + "/cstrike/models", game + "/valve/models"})
        ASSERT_TRUE(QDir().mkpath(path));
    const auto libraryFile = steam + "/steamapps/libraryfolders.vdf";
    const auto escaped = QDir::toNativeSeparators(library.path()).replace("\\", "\\\\").toUtf8();
    ASSERT_TRUE(writeFile(libraryFile, "\"libraryfolders\"\n{\n\"1\"\n{\n\"path\" \"" + escaped + "\"\n}\n}"));
    const auto manifest = library.filePath("steamapps/appmanifest_10.acf");
    ASSERT_TRUE(writeFile(manifest, "\"AppState\"\n{\n\"installdir\" \"GoldSrc Fixture\"\n}"));
    const auto fgds = bundledGameFgds("Counter-Strike");
    const QVariantMap manual{{"modDir", local + "/cstrike_tchinese"}, {"baseDir",local}};
    const QStringList detected{game + "/cstrike", game + "/valve"};
    EXPECT_EQ(installedModelRoots("Counter-Strike", {}, {}, steam), detected);
    const QStringList manualRoots{local + "/cstrike_tchinese", local + "/cstrike", local + "/valve"};
    EXPECT_EQ(installedModelRoots("Renamed profile", fgds, manual, steam), manualRoots + detected);
    EXPECT_TRUE(installedModelRoots("Half-Life", {}, {}, steam).isEmpty());
    ASSERT_TRUE(writeFile(libraryFile, "\"LibraryFolders\" {\n\"1\" \"" + escaped + "\"\n}"));
    EXPECT_EQ(installedModelRoots("Counter-Strike", {}, {}, steam), detected);
    ASSERT_TRUE(writeFile(manifest, "\"installdir\" \"..\""));
    EXPECT_EQ(installedModelRoots("Counter-Strike", {}, manual, steam), manualRoots);
}

TEST(InstalledGameModels, CharacterDefaultsStayWarmBeforePlacementAndReleaseOnSwitch) {
    QTemporaryDir dir;
    const auto paths = bundledGameFgds("Counter-Strike");
    const auto cs = FgdCatalog::readFiles(paths);
    ASSERT_TRUE(cs);
    const auto fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl");
    const QStringList defaults{"models/hostage.mdl", "models/player/gsg9/gsg9.mdl",
                              "models/player/guerilla/guerilla.mdl", "models/player/vip/vip.mdl"};
    for (const auto& name : defaults) {
        const auto path = dir.filePath(name);
        ASSERT_TRUE(QDir().mkpath(QFileInfo(path).path()));
        ASSERT_TRUE(QFile::copy(fixture, path));
    }
    const auto document = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "hostage_entity" "origin" "0 0 0"}
        {"classname" "info_player_start" "origin" "64 0 0"}
        {"classname" "info_player_deathmatch" "origin" "128 0 0"}
        {"classname" "info_vip_start" "origin" "192 0 0"})");
    ASSERT_TRUE(document);
    MapDraft draft(document.value());
    MapModels models;
    models.installedRoots = {dir.path()};
    models.preloadLocalFgdAssets(cs.value()).waitForFinished();
    const auto points = BrushScene::build(draft).points;
    models.refresh(draft, points, cs.value());
    for (int row = 1; row <= defaults.size(); ++row) {
        const auto* instance = models.get(draft.entityIdAt(row));
        ASSERT_TRUE(instance);
        EXPECT_EQ(instance->mesh->source, dir.filePath(defaults[row-1]));
        EXPECT_TRUE(draft.firstValue(draft.entityIdAt(row), "model").isEmpty());
    }
    const std::weak_ptr<const mdl::Model> hostage = models.get(draft.entityIdAt(1))->mesh;
    models.refresh(draft, {}, cs.value());
    EXPECT_FALSE(hostage.expired());
    models.preloadLocalFgdAssets({}).waitForFinished();
    models.refresh(draft, {});
    EXPECT_TRUE(hostage.expired());
}

TEST(InstalledGameModels, FgdHelpersDefaultsAndChoiceValuesWarmOnlyReferencedLocalArt) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto root = dir.filePath("mod");
    ASSERT_TRUE(QDir().mkpath(root + "/sprites") && QDir().mkpath(root + "/models"));
    const auto mdlFile = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl");
    const auto sprFile = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/sdk_signal.spr");
    ASSERT_TRUE(QFile::copy(mdlFile, root + "/models/fan.mdl"));
    for (const auto name : {"icon", "glow", "beam", "alternate", "unused"})
        ASSERT_TRUE(QFile::copy(sprFile, root + "/sprites/" + name + ".spr"));
    ASSERT_TRUE(QFile::copy(sprFile, dir.filePath("outside.spr")));
    ASSERT_TRUE(writeFile(root + "/sprites/broken.spr", "bad file"));
    const auto catalog = FgdCatalog::parse(R"fgd(
        @BaseClass = Effects [ texture(sprite) : "Beam" : "sprites/beam.spr" ]
        @PointClass base(Effects) studio("models\fan.mdl") = fan []
        @PointClass iconsprite("sprites/icon.spr") = sound []
        @PointClass sprite() = glow [ model(choices) : "Image" : "sprites/glow.spr" = [
            "sprites/alternate.spr" : "sprites/unused.spr"
            "sprites/ALTERNATE.SPR" : "Uppercase reference"
            "sprites/missing.spr" : "Missing"
            "sprites/broken.spr" : "Broken"
            "../outside.spr" : "Outside"
        ] ]
    )fgd");
    ASSERT_TRUE(catalog);
    MapModels cache;
    cache.installedRoots = {root};
    cache.preloadLocalFgdAssets(catalog.value());
    auto empty = cache.preloadLocalFgdAssets({});
    EXPECT_TRUE(empty.result().sprites.isEmpty());
    auto loaded = cache.preloadLocalFgdAssets(catalog.value()).result();
    ASSERT_EQ(loaded.models.size(), 1);
    ASSERT_EQ(loaded.sprites.size(), 4);
    QSet<QString> names;
    for (const auto& sprite : loaded.sprites) names.insert(QFileInfo(sprite->source).fileName().toCaseFolded());
    EXPECT_EQ(names, (QSet<QString>{"icon.spr", "beam.spr", "glow.spr", "alternate.spr"}));
    const auto doc = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "fan" "origin" "0 0 0"}
        {"classname" "sound" "origin" "64 0 0"}
        {"classname" "glow" "origin" "128 0 0" "model" "sprites/alternate.spr"})");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    cache.refresh(draft, BrushScene::build(draft).points, catalog.value());
    ASSERT_TRUE(cache.get(draft.entityIdAt(1)));
    EXPECT_EQ(cache.get(draft.entityIdAt(1))->mesh, loaded.models.cbegin().value());
    for (int row : {2, 3}) {
        const auto* sprite = cache.sprite(draft.entityIdAt(row));
        ASSERT_TRUE(sprite);
        EXPECT_TRUE(loaded.sprites.values().contains(sprite->asset));
        EXPECT_EQ(QFileInfo(sprite->asset->source).fileName().toCaseFolded(), row == 2 ? "icon.spr" : "alternate.spr");
    }
    EXPECT_FALSE(draft.dirty());
    const auto next = FgdCatalog::parse(R"fgd(@PointClass iconsprite("sprites/glow.spr") = effect [])fgd");
    ASSERT_TRUE(next);
    auto switched = cache.preloadLocalFgdAssets(next.value()).result();
    EXPECT_TRUE(switched.models.isEmpty());
    ASSERT_EQ(switched.sprites.size(), 1);
    EXPECT_TRUE(loaded.sprites.values().contains(switched.sprites.cbegin().value()));
}

TEST(InstalledGameModels, DetectsAnInstallationContainingOnlySprites) {
    QTemporaryDir dir;
    const auto mod = dir.filePath("cstrike");
    ASSERT_TRUE(QDir().mkpath(mod + "/sprites"));
    EXPECT_EQ(installedModelRoots("Counter-Strike", {}, {{"baseDir", dir.path()}}, {}), QStringList{mod});
}
namespace {
QString sample(const QString& name) { return QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/") + name; }
TEST(EditorMaterials, ViewCullingPreservesCrossingAndTranslatedBrushes) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    const auto scene = BrushScene::build(MapDraft(map.value(), {}));
    ASSERT_FALSE(scene.brushes.isEmpty());
    ASSERT_EQ(scene.omitted, 0);
    auto reference = scene;
    for (auto& brush : reference.brushes) brush.low = brush.high;
    EditorCamera camera;
    camera.eye = {0, 0, 40};
    camera.pitch = -5;
    const BrushKeys moving{{scene.brushes.first().entity, scene.brushes.first().index}};
    for (float yaw : {0.f, 95.f, 210.f}) {
        camera.yaw = yaw;
        for (auto style : {RenderStyle::Textured, RenderStyle::Wireframe}) {
            const auto draw = [&](const BrushScene& input) {
                return renderMap(input, camera, {240, 140}, {}, -1, -1, 0, moving, {60, -12, 4}, style);
            };
            EXPECT_EQ(draw(scene), draw(reference));
        }
    }
}
TEST(EditorMaterials, WideAndThinTrianglesPreserveCoverageAndRepeatingPaddedTextures) {
    const QSize size(512, 320);
    const QPointF a(-15, 3), b(505, 315);
    EditorCamera camera;
    camera.eye = {};
    camera.pitch = camera.yaw = 0;
    camera.focalRatio = .5;
    QImage indexed(3, 5, QImage::Format_Indexed8);
    indexed.setColorTable({qRgb(220,40,90), qRgb(12,85,216), qRgb(83,165,20)});
    for (int y = 0; y < indexed.height(); ++y)
        for (int x = 0; x < indexed.width(); ++x)
            indexed.setPixel(x, y, (x + y) % 3);
    QByteArray padded(32 * 5, char(0));
    QImage rgb(reinterpret_cast<uchar*>(padded.data()), 3, 5, 32, QImage::Format_ARGB32);
    for (int y = 0; y < rgb.height(); ++y)
        for (int x = 0; x < rgb.width(); ++x) rgb.setPixel(x, y, indexed.pixel(x,y));

    for (const QPointF c : {QPointF(7,299), QPointF(502,315), QPointF(504,310)}) {
        SceneBrush solid{};
        BrushSurface face{};
        face.inward = {1,0,0};
        face.distance = 256;
        face.texture = "TEST";
        face.u = {0,1,0};
        face.v = {0,0,1};
        face.shift = {.25,-.125};
        for (auto p : {a,b,c}) face.vertices.append({256, float(256-p.x()), float(160-p.y())});
        solid.faces.append(face);
        BrushScene scene;
        scene.brushes.append(solid);
        auto render = [&](const QImage& texture) {
            return renderMap(scene, camera, size, {{"TEST",texture}}, -1,-1,0,{}, {},RenderStyle::Textured);
        };
        for (bool filter : {false, true}) {
            camera.filter = filter;
            const auto image = render(indexed);
            EXPECT_EQ(image, render(rgb));
            auto cross = [](QPointF u, QPointF v) { return u.x()*v.y() - u.y()*v.x(); };
            const double area = cross(b-a, c-a);
            int coverageErrors = 0;
            for (int y = 0; y < size.height(); ++y) for (int x = 0; x < size.width(); ++x) {
                const QPointF p(x+.5,y+.5);
                const double weight = std::min({cross(b-p,c-p)/area, cross(c-p,a-p)/area, cross(a-p,b-p)/area});
                if (std::abs(weight + .00001) < 1.e-6) continue;
                const bool painted = image.pixel(x,y) != qRgb(28,34,41);
                coverageErrors += painted != (weight >= -.00001);
            }
            EXPECT_EQ(coverageErrors, 0);
        }
    }
}
TEST(EditorMaterials, ZhltHelpCoversTheV34TextureNames) {
    const QStringList names{"AAATRIGGER","BEVEL","black_HIDDEN","BOUNDINGBOX","CLIP","CLIPBEVEL",
        "CLIPBEVELBRUSH","CLIPHULL1","CLIPHULL2","CLIPHULL3","CONTENTEMPTY","CONTENTWATER",
        "HINT","NOCLIP","NULL","ORIGIN","SKIP","sky","SOLIDHINT"};
    for (const auto& name : names) {
        EXPECT_FALSE(zhltTextureHelp("folder/ZhLt.WaD", name.toLower()).isEmpty()) << name.toStdString();
        EXPECT_EQ(zhltTextureHelp("wads/SdHLT.WaD", name), zhltTextureHelp("folder/zhlt.wad", name));
        EXPECT_TRUE(zhltTextureHelp("folder/another.wad", name).isEmpty());
    }
    EXPECT_TRUE(zhltTextureHelp("zhlt.wad", "ordinary").isEmpty());
}
TEST(EditorMaterials, SdhltHelpExplainsWaterDirectionsAndExtraTools) {
    const QString pack = "wads/sdhlt.wad";
    const QMap<QString, QString> directions{{"!cur_0", "+X"}, {"!cur_90", "+Y"}, {"!cur_180", "-X"},
                                            {"!cur_270", "-Y"}, {"!cur_up", "+Z"}, {"!cur_dwn", "-Z"}};
    for (auto it = directions.cbegin(); it != directions.cend(); ++it) {
        EXPECT_TRUE(zhltTextureHelp(pack, it.key()).contains(it.value())) << it.key().toStdString();
    }
    EXPECT_TRUE(zhltTextureHelp(pack, "bevelhint").contains("碰撞"));
    EXPECT_TRUE(zhltTextureHelp(pack, "splitface").contains("切分"));
    EXPECT_TRUE(zhltTextureHelp(pack, "!cur_45").isEmpty());
    EXPECT_TRUE(zhltTextureHelp(pack, "STONE").isEmpty());
    EXPECT_TRUE(zhltTextureHelp("wads/my-sdhlt.wad", "SPLITFACE").isEmpty());
}
TEST(EditorMaterials, SdhltClickShowsPurposeInFooterAndClearsItForOrdinaryTextures) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("sdhlt.wad");
    wad::ImagePack pack;
    QImage image(32, 32, QImage::Format_RGB32);
    const QMap<QString, QColor> colors{{"HINT", Qt::blue}, {"SPLITFACE", Qt::darkRed}, {"STONE", Qt::gray}};
    for (const auto& [name, color] : colors.asKeyValueRange()) {
        image.fill(color);
        const auto entry = wad::fromImage(image, name);
        ASSERT_TRUE(entry);
        ASSERT_TRUE(pack.append(entry.value()));
    }
    ASSERT_TRUE(writeFile(path, pack.finish()));
    EditorMaterials model;
    ASSERT_TRUE(model.load({path}).isEmpty());
    QWidget owner;
    QTimer::singleShot(0, &owner, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        auto* details = dialog->findChild<QLabel*>("materialDetails");
        auto* list = dialog->findChild<QListView*>("materialTiles");
        ASSERT_TRUE(details && list);
        auto click = [&](const QString& name) {
            auto* tiles = list->model();
            const auto matches = tiles->match(tiles->index(0, 0), Qt::DisplayRole, name, 1, Qt::MatchFixedString);
            ASSERT_EQ(matches.size(), 1);
            list->scrollTo(matches.front());
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualRect(matches.front()).center());
            QApplication::processEvents();
            EXPECT_EQ(list->currentIndex(), matches.front());
        };
        click("SPLITFACE");
        const auto help = zhltTextureHelp(path, "SPLITFACE");
        ASSERT_FALSE(help.isEmpty());
        EXPECT_TRUE(details->isVisible() && details->text().contains(help));
        EXPECT_TRUE(details->text().contains("sdhlt.wad"));
        EXPECT_TRUE(details->text().contains("32 × 32"));
        EXPECT_GE(details->height(), details->heightForWidth(details->width()));
        const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!shots.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(shots).filePath("splitface.png")));
        click("HINT");
        EXPECT_TRUE(details->text().contains("SKIP"));
        EXPECT_FALSE(details->text().contains(help));
        click("STONE");
        EXPECT_FALSE(details->text().contains("SKIP"));
        EXPECT_FALSE(details->text().contains(help));
    });
    EXPECT_FALSE(model.pick(&owner, "HINT", false, 0));
}
TEST(EditorMaterials, SelectedZhltHelpFollowsTheEntryAcrossTextureViews) {
    QTemporaryDir dir;
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::gray);
    const auto wad = wad::fromImage(image, "NULL");
    ASSERT_TRUE(wad);
    const auto tool = dir.filePath("ZHLT.wad"), other = dir.filePath("other.wad");
    ASSERT_TRUE(writeFile(tool, wad.value()));
    ASSERT_TRUE(writeFile(other, wad.value()));
    const auto help = zhltTextureHelp(tool, "NULL");
    ASSERT_TRUE(help.contains("碰撞"));
    Window window;
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(editor);
    auto* active = editor->findChild<QLineEdit*>("activeMaterial");
    auto* dock = editor->findChild<QLabel*>("dockMaterialDetails");
    auto* face = editor->findChild<QLabel*>("faceMaterialHelp");
    ASSERT_TRUE(active && dock && face);
    editor->setWads({tool, other});
    active->setText("NULL");
    EXPECT_TRUE(dock->text().contains(help));
    EXPECT_EQ(face->text(), help);
    editor->setWads({other, tool});
    EXPECT_FALSE(dock->text().contains(help));
    EXPECT_TRUE(face->isHidden());

    EditorMaterials model;
    ASSERT_TRUE(model.load({other, tool}).isEmpty());
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        auto* details = dialog->findChild<QLabel*>("materialDetails");
        auto* packs = dialog->findChild<QTabBar*>("materialPack");
        ASSERT_TRUE(details && packs);
        EXPECT_FALSE(details->text().contains(help));
        packs->setCurrentIndex(2);
        EXPECT_TRUE(details->text().contains(help));
        EXPECT_TRUE(details->text().contains("优先级"));
        dialog->findChild<QLineEdit*>("materialSearch")->setText("missing");
        EXPECT_FALSE(details->text().contains(help));
    });
    model.pick(&window, "NULL", false, -1);
    WadBrowser browser;
    ASSERT_TRUE(browser.openWads({tool}));
    auto* details = browser.findChild<QLabel*>("wadDetails");
    ASSERT_TRUE(details);
    EXPECT_TRUE(details->text().contains(help));
    ASSERT_TRUE(browser.openWads({other}));
    EXPECT_FALSE(details->text().contains(help));
}
TEST(EditorMaterials, MapWadFollowsMapAndSurvivesRecoveryAndRemoval) {
    QTemporaryDir dir;
    QImage image(32,32,QImage::Format_RGB32);
    image.fill(Qt::yellow);
    const auto png = dir.filePath("tile.png");
    const auto map = dir.filePath("123.map");
    const auto pack = dir.filePath("123.wad");
    ASSERT_TRUE(image.save(png));
    QString temp, recovery;
    {
        Window window;
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        auto* draft = studio->activeDraft();
        const auto first = gams::testImport::importTexture(window, png, "ONE");
        ASSERT_TRUE(first);
        temp = first.value();
        ASSERT_TRUE(gams::testImport::importTexture(window, png, "TWO"));
        EXPECT_TRUE(draft->ownsTemporaryWad(temp));
        EXPECT_FALSE(QFileInfo::exists(pack));
        const auto old = saveRecoveryMap(*draft,dir.path(),1);
        ASSERT_TRUE(old) << old.error().message.toStdString();
        auto previousWad = old.value().chopped(4)+".wad";
        ASSERT_TRUE(QFileInfo::exists(previousWad));
        const auto latest = saveRecoveryMap(*draft,dir.path(),1);
        ASSERT_TRUE(latest);
        recovery = latest.value();
        EXPECT_FALSE(QFileInfo::exists(previousWad));
        EXPECT_FALSE(QFileInfo::exists(old.value()));
        const auto staged = PendingMapCopy::prepare(*draft,draft->revision(),map);
        ASSERT_TRUE(staged) << staged.error().message.toStdString();
        ASSERT_TRUE(staged.value()->publish(*draft));
        EXPECT_FALSE(draft->dirty());
        EXPECT_TRUE(draft->undo());
        EXPECT_TRUE(draft->dirty());
        EXPECT_TRUE(draft->redo());
        EXPECT_FALSE(draft->dirty());
    }
    EXPECT_FALSE(QFileInfo::exists(temp));
    EXPECT_TRUE(QFileInfo::exists(png));
    const auto archive = wad::Archive::open(pack);
    ASSERT_TRUE(archive && archive.value().isImagePack());
    ASSERT_EQ(archive.value().entries().size(),2);
    EXPECT_EQ(archive.value().entries().first().name,"ONE");
    EXPECT_EQ(archive.value().entries().last().name,"TWO");
    const auto saved = MapDocument::read(map);
    ASSERT_TRUE(saved);
    EXPECT_EQ(MapDraft(saved.value()).firstValue(0,"wad"),"123.wad");
    ASSERT_TRUE(QDir(dir.path()).mkdir("moved"));
    const auto moved = dir.filePath("moved/123.map");
    const auto movedPack = dir.filePath("moved/123.wad");
    ASSERT_TRUE(QFile::rename(map,moved));
    ASSERT_TRUE(QFile::rename(pack,movedPack));
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->openMap(recovery));
    EXPECT_TRUE(editor->hasMaterial("ONE") && editor->hasMaterial("TWO"));
    ASSERT_TRUE(studio->openMap(moved));
    EXPECT_TRUE(editor->hasMaterial("ONE") && editor->hasMaterial("TWO"));
    ASSERT_TRUE(editor->removeImportedTexture(movedPack,"ONE"));
    EXPECT_FALSE(editor->hasMaterial("ONE"));
    EXPECT_TRUE(editor->hasMaterial("TWO"));
    auto* draft = studio->activeDraft();
    EXPECT_FALSE(PendingMapCopy::prepare(*draft,draft->revision(),moved));
    const auto detached = PendingMapCopy::prepare(*draft,draft->revision(),moved,{},MapSaveMode::Current);
    ASSERT_FALSE(detached);
    EXPECT_EQ(detached.error().code,"copy.wad_exists");
    EXPECT_TRUE(draft->dirty());
    const auto next = PendingMapCopy::prepare(*draft,draft->revision(),dir.filePath("456.map"));
    ASSERT_TRUE(next);
    ASSERT_TRUE(next.value()->publish(*draft));
    const auto reduced = wad::Archive::open(dir.filePath("456.wad"));
    ASSERT_TRUE(reduced);
    ASSERT_EQ(reduced.value().entries().size(),1);
    EXPECT_EQ(reduced.value().entryHash(0),archive.value().entryHash(1));
    EXPECT_EQ(wad::Archive::open(movedPack).value().sha256(),archive.value().sha256());
    ASSERT_TRUE(draft->undo());
    studio->refreshDraft();
    EXPECT_TRUE(editor->hasMaterial("ONE"));
    ASSERT_TRUE(gams::testImport::importTexture(window, png, "THREE"));
    const auto combined = PendingMapCopy::prepare(*draft,draft->revision(),dir.filePath("789.map"));
    ASSERT_TRUE(combined);
    ASSERT_TRUE(combined.value()->publish(*draft));
    const auto merged = wad::Archive::open(dir.filePath("789.wad"));
    ASSERT_TRUE(merged);
    ASSERT_EQ(merged.value().entries().size(),3);
    EXPECT_EQ(merged.value().entries().last().name,"THREE");
    EXPECT_EQ(wad::Archive::open(movedPack).value().sha256(),archive.value().sha256());
}

TEST(EditorMaterials, MapWadMergeReopensAndExtendsBackupWithoutRewritingSource) {
    QTemporaryDir dir;
    const auto source = dir.filePath("123.map");
    const auto wadPath = dir.filePath("123.wad");
    const auto png = dir.filePath("tile.png");
    QImage tile(32,32,QImage::Format_RGB32);
    tile.fill(Qt::red);
    ASSERT_TRUE(tile.save(png));
    {
        Window window;
        ASSERT_TRUE(gams::testImport::importTexture(window, png, "FIRST"));
        auto& draft = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        auto initial = PendingMapCopy::prepare(draft,draft.revision(),source);
        ASSERT_TRUE(initial && initial.value()->publish(draft));
    }
    const auto initialMap = MapDocument::read(source).value().originalBytes();
    const auto initialPack = wad::Archive::open(wadPath).value().contents();
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(source));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(gams::testImport::importTexture(window, png, "SECOND"));
    const auto recovery = saveRecoveryMap(draft,dir.path(),1);
    ASSERT_TRUE(recovery);
    EXPECT_FALSE(QFileInfo::exists(wadPath+".bak"));
    EXPECT_EQ(wad::Archive::open(wadPath).value().contents(),initialPack);
    EXPECT_EQ(wad::Archive::open(recovery.value().chopped(4)+".wad").value().entries().size(),2);
    auto update = PendingMapCopy::prepare(draft,draft.revision(),source);
    ASSERT_TRUE(update) << update.error().message.toStdString();
    ASSERT_FALSE(QFileInfo::exists(wadPath+".bak"));
    auto result = update.value()->publish(draft);
    ASSERT_TRUE(result) << result.error().message.toStdString();
    EXPECT_EQ(update.value()->wadBackup(),wadPath+".bak");
    ASSERT_TRUE(wad::Archive::open(wadPath+".bak"));
    EXPECT_EQ(wad::Archive::open(wadPath+".bak").value().contents(),initialPack);
    EXPECT_EQ(MapDocument::read(source).value().originalBytes(),initialMap);
    EXPECT_EQ(draft.firstValue(0,"wad"),"123.wad");
    EXPECT_FALSE(draft.dirty());
    studio->refreshDraft();
    const auto second = wad::Archive::open(wadPath);
    ASSERT_TRUE(second && second.value().isImagePack());
    ASSERT_EQ(second.value().entries().size(),2);
    EXPECT_EQ(second.value().entries().last().name,"SECOND");
    auto noop = PendingMapCopy::prepare(draft,draft.revision(),source);
    ASSERT_TRUE(noop && noop.value()->publish(draft));
    EXPECT_TRUE(noop.value()->wadBackup().isEmpty());
    ASSERT_TRUE(gams::testImport::importTexture(window, png, "THIRD"));
    ASSERT_TRUE(draft.addBox({0,0,0},{64,64,64},"THIRD"));
    EXPECT_FALSE(PendingMapCopy::prepare(draft,draft.revision(),source));
    auto copy = studio->prepareMapCopy(draft,draft.revision(),dir.filePath("copy.map"));
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy.value()->publish(draft));
    EXPECT_EQ(copy.value()->wadBackup(),wadPath+".1.bak");
    EXPECT_EQ(wad::Archive::open(wadPath+".bak").value().contents(),initialPack);
    EXPECT_EQ(wad::Archive::open(wadPath+".1.bak").value().contents(),second.value().contents());
    EXPECT_EQ(wad::Archive::open(wadPath).value().entries().size(),3);
    EXPECT_EQ(MapDocument::read(source).value().originalBytes(),initialMap);
    EXPECT_EQ(MapDraft(MapDocument::read(dir.filePath("copy.map")).value()).firstValue(0,"wad"),"123.wad");
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("copy.wad")));
    EXPECT_FALSE(draft.dirty());
}

TEST(EditorMaterials, MapWadConflictAsksForNameAndPreservesExistingFile) {
    QTemporaryDir dir;
    const auto map = dir.filePath("123.map");
    const auto original = dir.filePath("123.wad");
    QImage image(32,32,QImage::Format_RGB32);
    image.fill(Qt::blue);
    const auto png = dir.filePath("blue.png");
    ASSERT_TRUE(image.save(png));
    const auto thirdParty = wad::fromImage(image,"BASE");
    ASSERT_TRUE(thirdParty && writeFile(original,thirdParty.value()));
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    const auto source = dir.filePath("source.map");
    ASSERT_TRUE(writeFile(source,"{\n\"classname\" \"worldspawn\"\n\"wad\" \"123.wad\"\n}\n"));
    ASSERT_TRUE(studio->openMap(source));
    ASSERT_TRUE(gams::testImport::importTexture(window, png, "BLUE"));
    auto& draft = *studio->activeDraft();
    for (const auto& invalid : {"../escape","D:/escape","CON.wad","a;b"}) {
        auto bad = PendingMapCopy::prepare(draft,draft.revision(),map,invalid);
        ASSERT_FALSE(bad);
        EXPECT_EQ(bad.error().code,"copy.wad_name");
    }
    QTimer::singleShot(0,studio,[] {
        auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(input);
        input->reject();
    });
    const auto cancelled = studio->prepareMapCopy(draft,draft.revision(),map);
    ASSERT_FALSE(cancelled);
    EXPECT_EQ(cancelled.error().code,"copy.cancelled");
    EXPECT_FALSE(QFileInfo::exists(map));
    EXPECT_TRUE(draft.dirty());
    QTimer::singleShot(0,studio,[] {
        auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(input);
        input->setTextValue("my_tiles");
        input->accept();
    });
    const auto staged = studio->prepareMapCopy(draft,draft.revision(),map);
    ASSERT_TRUE(staged);
    ASSERT_TRUE(staged.value()->publish(draft));
    const auto saved = MapDocument::read(map);
    ASSERT_TRUE(saved);
    const auto refs = MapDraft(saved.value()).firstValue(0,"wad").split(';');
    EXPECT_EQ(refs,QStringList({"123.wad","my_tiles.wad"}));
    EXPECT_EQ(wad::Archive::open(original).value().contents(),thirdParty.value());
    const auto custom = wad::Archive::open(dir.filePath("my_tiles.wad"));
    ASSERT_TRUE(custom && custom.value().isImagePack());
    {
        Window reopened;
        auto* session = static_cast<EntityStudio*>(reopened.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(session->openMap(map));
        auto* editor = static_cast<MapEditor*>(reopened.findChild<QWidget*>("mapEditor"));
        EXPECT_TRUE(editor->hasMaterial("BASE") && editor->hasMaterial("BLUE"));
        EXPECT_FALSE(editor->removeImportedTexture(original,"BASE"));
    }
    auto late = PendingMapCopy::prepare(draft,draft.revision(),dir.filePath("late.map"));
    ASSERT_TRUE(late);
    ASSERT_TRUE(writeFile(dir.filePath("late.wad"),thirdParty.value()));
    EXPECT_FALSE(late.value()->publish(draft));
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("late.map")));
    EXPECT_EQ(wad::Archive::open(dir.filePath("late.wad")).value().contents(),thirdParty.value());
}

TEST(EditorMaterials, MapWadDiscardAndTamperProtection) {
    QTemporaryDir dir;
    QImage image(32,32,QImage::Format_RGB32);
    image.fill(Qt::red);
    const auto png = dir.filePath("red.png");
    ASSERT_TRUE(image.save(png));
    QString path;
    {
        Window window;
        const auto staged = gams::testImport::importTexture(window, png, "TILE");
        ASSERT_TRUE(staged);
        path = staged.value();
        const auto archive = wad::Archive::open(path);
        ASSERT_TRUE(archive);
        auto bytes = archive.value().contents();
        bytes[30] ^= 1;
        EXPECT_FALSE(wad::ImagePack::verified(bytes));
        ASSERT_TRUE(writeFile(path,bytes));
        auto& draft = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        EXPECT_FALSE(PendingMapCopy::prepare(draft,draft.revision(),dir.filePath("bad.map")));
        EXPECT_FALSE(saveRecoveryMap(draft,dir.path(),1));
        ASSERT_TRUE(QFile::remove(path));
        EXPECT_FALSE(PendingMapCopy::prepare(draft,draft.revision(),dir.filePath("missing.map")));
    }
    EXPECT_FALSE(QFileInfo::exists(QFileInfo(path).absolutePath()));
    EXPECT_TRUE(QFileInfo::exists(png));
}
TEST(EditorMaterials, IndependentWadSurvivesMapResetAndReloadUntilReturningToMap) {
    EditorMaterials materials;
    ASSERT_TRUE(materials.load({sample("workshop.wad")}).isEmpty());
    WadBrowser browser;
    browser.followMaterials(materials);
    auto* details = browser.findChild<QLabel*>("wadDetails");
    ASSERT_TRUE(details && details->text().contains("workshop.wad"));
    ASSERT_TRUE(browser.openWads({sample("alternate.wad")}));
    ASSERT_TRUE(materials.load({}).isEmpty());
    EXPECT_TRUE(details->text().contains("alternate.wad"));
    ASSERT_TRUE(materials.load({sample("workshop.wad")}).isEmpty());
    browser.findChild<QPushButton*>("wadReload")->click();
    EXPECT_TRUE(details->text().contains("alternate.wad"));
    auto* back = browser.findChild<QPushButton*>("wadFollowMap");
    ASSERT_TRUE(back);
    back->click();
    EXPECT_TRUE(details->text().contains("workshop.wad"));
    ASSERT_TRUE(materials.load({}).isEmpty());
    EXPECT_TRUE(details->text().isEmpty());
}

TEST(EditorMaterials, WadDetailsFollowTheMapEvenWhenTheLastPackIsRemoved) {
    EditorMaterials materials;
    ASSERT_TRUE(materials.load({sample("workshop.wad")}).isEmpty());
    WadBrowser browser;
    browser.followMaterials(materials);
    auto* entries = browser.findChild<QTableView*>("wadEntries");
    auto* details = browser.findChild<QLabel*>("wadDetails");
    ASSERT_TRUE(entries && details && entries->model()->rowCount() > 0);
    ASSERT_FALSE(details->text().isEmpty());
    ASSERT_TRUE(materials.load({}).isEmpty());
    EXPECT_EQ(entries->model()->rowCount(), 0);
    EXPECT_TRUE(details->text().isEmpty());
    EXPECT_TRUE(details->toolTip().isEmpty());
    ASSERT_TRUE(materials.load({sample("alternate.wad")}).isEmpty());
    EXPECT_TRUE(details->text().contains("alternate.wad"));
}
TEST(EditorMaterials, RemoveImportedTextureChecksUsageConfirmationAndUndo) {
    QTemporaryDir dir;
    QImage image(64,32,QImage::Format_RGB32);
    image.fill(Qt::yellow);
    const auto png = dir.filePath("tile.png");
    ASSERT_TRUE(image.save(png));
    Window window;
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* browse = editor->findChild<QPushButton*>("browseMaterial");
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(browse && draft);
    const auto tile = gams::testImport::importTexture(window, png, "MY_TILE");
    ASSERT_TRUE(tile);
    const auto other = gams::testImport::importTexture(window, png, "KEEP");
    ASSERT_TRUE(other);
    const auto before = draft->document().originalBytes();
    const auto open = [&](bool used, bool confirm) {
        editor->selectMaterial("MY_TILE");
        bool visited = false, asked = false;
        QTimer::singleShot(0,&window,[&] {
            auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!picker) return;
            const auto close = qScopeGuard([&] {picker->reject();});
            visited = true;
            picker->findChild<QTabBar*>("materialPack")->setCurrentIndex(0);
            picker->findChild<QCheckBox*>("usedMaterialsOnly")->setChecked(false);
            picker->findChild<QLineEdit*>("materialSearch")->setText("MY_TILE");
            auto* remove = picker->findChild<QPushButton*>("removeTextureImage");
            ASSERT_TRUE(remove && remove->isVisible());
            const auto shot = qEnvironmentVariable("GAMS_REMOVE_SHOT");
            if (!shot.isEmpty()) EXPECT_TRUE(picker->grab().save(shot + (used ? "-used.png" : "-free.png")));
            if (used) {
                EXPECT_FALSE(remove->isEnabled());
                EXPECT_TRUE(picker->findChild<QLabel*>("materialDetails")->text().contains("使用"));
                return;
            }
            ASSERT_TRUE(remove->isEnabled());
            auto* tabs = picker->findChild<QTabWidget*>("textureBrowserTabs");
            ASSERT_TRUE(tabs);
            tabs->setCurrentIndex(1);
            auto* rows = picker->findChild<QTableView*>("wadEntries");
            ASSERT_TRUE(rows && rows->model());
            const auto contains = [rows](const QString& name) {
                return !rows->model()->match(rows->model()->index(0,0), Qt::DisplayRole, name, 1, Qt::MatchExactly).isEmpty();
            };
            ASSERT_TRUE(contains("MY_TILE"));
            tabs->setCurrentIndex(0);
            QTimer::singleShot(0,picker,[&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked = true;
                EXPECT_TRUE(box->text().contains("MY_TILE"));
                EXPECT_EQ(box->defaultButton(),box->button(QMessageBox::Cancel));
                if (!shot.isEmpty()) EXPECT_TRUE(box->grab().save(shot + "-confirm.png"));
                box->button(confirm ? QMessageBox::Yes : QMessageBox::Cancel)->click();
            });
            remove->click();
            EXPECT_EQ(editor->hasMaterial("MY_TILE"),!confirm);
            EXPECT_TRUE(editor->hasMaterial("KEEP"));
            tabs->setCurrentIndex(1);
            EXPECT_EQ(contains("MY_TILE"), !confirm);
            EXPECT_TRUE(contains("KEEP"));
        });
        browse->click();
        EXPECT_TRUE(visited);
        EXPECT_EQ(asked,!used);
    };
    open(false,false);
    EXPECT_EQ(draft->document().originalBytes(),before);
    ASSERT_TRUE(draft->addBox({0,0,0},{128,128,128},"my_tile"));
    studio->refreshDraft();
    const auto painted = draft->document().originalBytes();
    open(true,false);
    EXPECT_EQ(draft->document().originalBytes(),painted);
    ASSERT_TRUE(draft->undo());
    studio->refreshDraft();
    open(false,true);
    EXPECT_FALSE(draft->firstValue(0,"wad").contains("MY_TILE"));
    EXPECT_TRUE(draft->firstValue(0,"wad").contains("KEEP"));
    EXPECT_TRUE(QFileInfo::exists(tile.value()));
    EXPECT_EQ(QImage(png),image);
    ASSERT_TRUE(draft->undo());
    studio->refreshDraft();
    EXPECT_EQ(draft->document().originalBytes(),before);
    EXPECT_TRUE(editor->hasMaterial("MY_TILE"));
}
TEST(EditorMaterials, RemoveImportedTextureProtectsOrdinaryAndChangedWads) {
    QTemporaryDir dir;
    Window window;
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(editor->setWads({sample("workshop.wad")}).isEmpty());
    editor->selectMaterial("GAMS_RELAY");
    QTimer::singleShot(0,&window,[&] {
        auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(picker);
        const auto close = qScopeGuard([&]{picker->reject();});
        picker->findChild<QTabBar*>("materialPack")->setCurrentIndex(0);
        picker->findChild<QCheckBox*>("usedMaterialsOnly")->setChecked(false);
        picker->findChild<QLineEdit*>("materialSearch")->setText("GAMS_RELAY");
        EXPECT_TRUE(picker->findChild<QListView*>("materialTiles")->currentIndex().isValid());
        EXPECT_FALSE(picker->findChild<QPushButton*>("removeTextureImage")->isEnabled());
    });
    editor->findChild<QPushButton*>("browseMaterial")->click();
    QImage image(16,16,QImage::Format_RGB32);
    image.fill(Qt::yellow);
    const auto png = dir.filePath("mine.png");
    ASSERT_TRUE(image.save(png));
    const auto imported = gams::testImport::importTexture(window, png, "MINE");
    ASSERT_TRUE(imported);
    const auto path = imported.value();
    const auto original = wad::Archive::open(path);
    ASSERT_TRUE(original);
    ASSERT_TRUE(editor->removeImportedTexture(path,"MINE"));
    EXPECT_TRUE(draft->firstValue(0,"wad").isEmpty());
    EXPECT_FALSE(editor->hasMaterial("MINE"));
    const auto again = gams::testImport::importTexture(window, png, "MINE");
    ASSERT_TRUE(again);
    EXPECT_EQ(again.value(),path);
    ASSERT_TRUE(editor->removeImportedTexture(path,"MINE"));
    image.fill(Qt::red);
    ASSERT_TRUE(image.save(png));
    const auto changed = gams::testImport::importTexture(window, png, "MINE");
    ASSERT_TRUE(changed);
    EXPECT_NE(changed.value(),path);
    EXPECT_EQ(wad::Archive::open(path).value().sha256(),original.value().sha256());
    ASSERT_TRUE(draft->undo());
    ASSERT_TRUE(draft->undo());
    studio->refreshDraft();
    const auto snapshot = draft->document().originalBytes();
    EXPECT_EQ(draft->firstValue(0,"wad"),path);
    ASSERT_TRUE(writeFile(path,wad::fromImage(image,"MINE").value()));
    EXPECT_FALSE(editor->removeImportedTexture(path,"MINE"));
    EXPECT_EQ(draft->document().originalBytes(),snapshot);
}
TEST(EditorMaterials, RemoveImportedTextureRespectsPendingPreviewsAndRelativePaths) {
    QTemporaryDir dir;
    const auto map = dir.filePath("preview.map");
    ASSERT_TRUE(writeFile(map,"{\n\"classname\" \"worldspawn\"\n}\n"));
    Window window;
    window.show();
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(map));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-48,-48,0},{48,48,8},"GRID"));
    studio->refreshDraft();
    QImage image(64,64,QImage::Format_RGB32);
    image.fill(Qt::cyan);
    const auto png = dir.filePath("blue.png");
    ASSERT_TRUE(image.save(png));
    const auto blue = gams::testImport::importTexture(window, png, "BLUE");
    ASSERT_TRUE(blue);
    const auto extra = gams::testImport::importTexture(window, png, "EXTRA");
    ASSERT_TRUE(extra);
    EXPECT_FALSE(draft.firstValue(0,"wad").contains(dir.path()));
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(5);
    QApplication::processEvents();
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::mouseClick(camera,Qt::LeftButton,{},camera->rect().center());
    auto* texture = editor->findChild<QLineEdit*>("faceMaterialName");
    ASSERT_EQ(texture->text(),"GRID");
    texture->setText("BLUE");
    const auto revision = draft.revision();
    EXPECT_FALSE(editor->removeImportedTexture(blue.value(),"BLUE"));
    EXPECT_EQ(draft.revision(),revision);
    bool checked = false;
    QTimer::singleShot(0,&window,[&] {
        auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!picker) return;
        const auto close = qScopeGuard([&]{picker->reject();});
        picker->findChild<QTabBar*>("materialPack")->setCurrentIndex(0);
        picker->findChild<QCheckBox*>("usedMaterialsOnly")->setChecked(false);
        auto* filter = picker->findChild<QLineEdit*>("materialSearch");
        auto* remove = picker->findChild<QPushButton*>("removeTextureImage");
        filter->setText("BLUE");
        EXPECT_FALSE(remove->isEnabled());
        filter->setText("EXTRA");
        ASSERT_TRUE(remove->isEnabled());
        QTimer::singleShot(0,picker,[] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box) box->button(QMessageBox::Yes)->click();
        });
        remove->click();
        checked = true;
    });
    editor->findChild<QPushButton*>("surfaceBrowseMaterial")->click();
    EXPECT_TRUE(checked);
    EXPECT_EQ(draft.revision(),revision+1);
    EXPECT_TRUE(editor->hasMaterial("BLUE"));
    EXPECT_FALSE(editor->hasMaterial("EXTRA"));
    EXPECT_EQ(texture->text(),"BLUE");
    EXPECT_TRUE(draft.firstValue(0,"wad").contains(QFileInfo(blue.value()).fileName()));
    EXPECT_FALSE(draft.firstValue(0,"wad").contains(QFileInfo(extra.value()).fileName()));
}
TEST(EditorMaterials, BrowserConvertsImageToSelectedWadWithoutCreatingBrushes) {
    QTemporaryDir dir;
    QImage source(803,300,QImage::Format_ARGB32);
    source.fill(Qt::red);
    { QPainter p(&source); p.setCompositionMode(QPainter::CompositionMode_Source);
      p.fillRect(400,0,403,300,Qt::transparent); }
    const auto path=dir.filePath("sample.png");
    ASSERT_TRUE(source.save(path));
    // The image reader can reject this oversized BMP from its header alone.
    const auto oversized=dir.filePath("too-large.bmp");
    ASSERT_TRUE(source.save(oversized));
    QFile header(oversized);
    ASSERT_TRUE(header.open(QIODevice::ReadWrite) && header.seek(18));
    char dimensions[8];
    qToLittleEndian<qint32>(8001,dimensions);
    qToLittleEndian<qint32>(4000,dimensions+4);
    ASSERT_EQ(header.write(dimensions,sizeof(dimensions)),sizeof(dimensions));
    header.close();
    Window window;
    auto* editor=static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    const auto previous=studio->activeDraft()->document().originalBytes();
    auto* browse=editor->findChild<QPushButton*>("browseMaterial");
    ASSERT_TRUE(browse);
    QTimer::singleShot(0,&window,[&] {
        auto* picker=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(picker);
        const auto close=qScopeGuard([&]{ if (picker->isVisible()) picker->reject(); });
        picker->findChild<QLineEdit*>("materialSearch")->setText("missing_texture");
        picker->findChild<QCheckBox*>("usedMaterialsOnly")->setChecked(true);
        auto* add=picker->findChild<QPushButton*>("addTextureImage");
        ASSERT_TRUE(add && add->isVisible());
        auto* tabs = picker->findChild<QTabWidget*>("textureBrowserTabs");
        ASSERT_TRUE(tabs);
        tabs->setCurrentIndex(1);
        auto* entries = picker->findChild<QTableView*>("wadEntries");
        ASSERT_TRUE(entries && entries->model());
        const int before = entries->model()->rowCount();
        tabs->setCurrentIndex(0);
        for (bool commit : {false,true}) {
            QTimer::singleShot(0,picker,[&,commit] {
                auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(dialog);
                const auto closeForm=qScopeGuard([&]{ if (dialog->isVisible()) dialog->reject(); });
                auto* ok=dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                auto* input=dialog->findChild<QLineEdit*>("textureImagePath");
                input->setText(dir.filePath("invalid.png"));
                EXPECT_FALSE(ok->isEnabled());
                input->setText(oversized);
                EXPECT_FALSE(ok->isEnabled());
                EXPECT_TRUE(dialog->findChild<QLabel*>("textureImportStatus")->text().contains("3200"));
                input->setText(path);
                EXPECT_EQ(dialog->findChild<QLineEdit*>("textureImageName")->text(),"{SAMPLE");
                EXPECT_EQ(dialog->findChild<QLabel*>("textureImageVerdict")->text(),"可添加，会自动转换");
                const auto size=dialog->findChild<QLabel*>("textureConversionSize")->text();
                EXPECT_TRUE(size.contains("803 × 300") && size.contains("512 × 192"));
                ASSERT_TRUE(ok->isEnabled());
                if (commit) ok->click();
            });
            add->click();
            if (!commit) EXPECT_EQ(studio->activeDraft()->document().originalBytes(),previous);
            tabs->setCurrentIndex(1);
            EXPECT_EQ(entries->model()->rowCount(), before + int(commit));
            tabs->setCurrentIndex(0);
        }
        auto* tiles=picker->findChild<QListView*>("materialTiles");
        EXPECT_EQ(tiles->currentIndex().data().toString(),"{SAMPLE");
        EXPECT_TRUE(picker->findChild<QTabBar*>("materialPack")->currentIndex()>0);
        picker->accept();
    });
    browse->click();
    auto* draft=studio->activeDraft();
    EXPECT_TRUE(draft->document().entities().first().brushes.isEmpty());
    EXPECT_TRUE(editor->hasMaterial("{SAMPLE"));
    const auto ref=draft->firstValue(draft->entityIdAt(0),"wad");
    const auto archive=wad::Archive::open(ref);
    ASSERT_TRUE(archive) << ref.toStdString();
    const auto pixels=archive.value().image(0,0);
    ASSERT_TRUE(pixels);
    EXPECT_EQ(pixels.value().size(),QSize(512,192));
    EXPECT_EQ(pixels.value().pixelColor(8,8),QColor(Qt::red));
    EXPECT_EQ(pixels.value().pixelColor(500,8).alpha(),0);
    EXPECT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(),previous);
}
TEST(EditorMaterials, ImageImportChecksTypeAndRoundTripsWaterAndBlueKey) {
    QTemporaryDir dir;
    QImage image(128, 128, QImage::Format_ARGB32);
    image.fill(qRgb(0, 0, 255));
    const auto blue = dir.filePath("blue.png");
    ASSERT_TRUE(image.save(blue));
    for (int y = 0; y < 128; ++y)
        for (int x = 64; x < 128; ++x) image.setPixel(x, y, qRgb(10, 50, 80));
    const auto path = dir.filePath("pool.bmp");
    ASSERT_TRUE(image.save(path));
    const auto lake = dir.filePath("!water1234567890.png");
    ASSERT_TRUE(image.save(lake));
    Window window;
    auto* action = window.findChild<QAction*>("importImageTexture");
    ASSERT_TRUE(action);
    for (bool water : {true, false}) {
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&]{ if (dialog->isVisible()) dialog->reject(); });
            auto* input = dialog->findChild<QLineEdit*>("textureImagePath");
            auto* name = dialog->findChild<QLineEdit*>("textureImageName");
            auto* type = dialog->findChild<QComboBox*>("textureImageType");
            auto* key = dialog->findChild<QCheckBox*>("textureBlueKey");
            auto* fog = dialog->findChild<QSpinBox*>("textureFogDensity");
            auto* verdict = dialog->findChild<QLabel*>("textureImageVerdict");
            auto* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            ASSERT_TRUE(input && name && type && key && fog && verdict && ok);
            input->setText(lake);
            EXPECT_TRUE(fog->isVisible());
            EXPECT_EQ(name->text(), "!WATER123456789");
            EXPECT_TRUE(ok->isEnabled());
            input->setText(path);
            EXPECT_FALSE(fog->isVisible());
            EXPECT_EQ(verdict->text(), "规格符合");
            EXPECT_FALSE(dialog->findChild<QLabel*>("textureImagePreview")->pixmap().isNull());
            EXPECT_EQ(name->text(), "POOL");
            type->setCurrentIndex(3);
            EXPECT_EQ(name->text(), "{POOL");
            EXPECT_TRUE(key->isVisible());
            EXPECT_FALSE(ok->isEnabled());
            EXPECT_EQ(verdict->text(), "规格不符合");
            key->setChecked(true);
            EXPECT_TRUE(ok->isEnabled());
            type->setCurrentIndex(1);
            EXPECT_EQ(name->text(), "POOL");
            EXPECT_EQ(verdict->text(), "规格符合");
            type->setCurrentIndex(3);
            input->setText(blue);
            EXPECT_FALSE(ok->isEnabled());
            EXPECT_TRUE(dialog->findChild<QLabel*>("textureImportStatus")->text().contains("整张图"));
            input->setText(path);
            name->setText("123456789012345");
            EXPECT_FALSE(ok->isEnabled());
            name->setText("LAKE");
            if (!water) {
                type->setCurrentIndex(2);
                EXPECT_FALSE(ok->isEnabled());
                EXPECT_TRUE(dialog->findChild<QLabel*>("textureImportStatus")->text().contains("同名"));
                type->setCurrentIndex(3);
            }
            if (water) {
                type->setCurrentIndex(2);
                EXPECT_EQ(name->text(), "!LAKE");
                EXPECT_TRUE(fog->isVisible());
                EXPECT_FALSE(key->isVisible());
                fog->setValue(101);
            } else {
                EXPECT_FALSE(fog->isVisible());
                EXPECT_EQ(verdict->text(), "可添加，会自动转换");
            }
            ASSERT_TRUE(ok->isEnabled());
            const auto shots = qEnvironmentVariable("GAMS_TEXTURE_QA");
            if (!shots.isEmpty()) {
                QApplication::processEvents();
                EXPECT_TRUE(dialog->grab().save(QDir(shots).filePath(water ? "water.png" : "masked.png")));
            }
            ok->click();
        });
        action->trigger();
        const QString label = water ? "!LAKE" : "{LAKE";
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        const auto output = studio->activeDraft()->firstValue(0,"wad").split(';').last();
        const auto archive = wad::Archive::open(output);
        ASSERT_TRUE(archive) << output.toStdString();
        EXPECT_EQ(archive.value().entries().first().name, label);
        const auto pixels = archive.value().image(0, 0);
        ASSERT_TRUE(pixels);
        EXPECT_EQ(pixels.value().pixelColor(0, 0).alpha(), water ? 255 : 0);
        EXPECT_EQ(pixels.value().pixelColor(127, 0), QColor(10, 50, 80));
        if (water) EXPECT_EQ(qRed(pixels.value().color(4)), 101);
    }
}
TEST(EditorMaterials, MissingMapTexturesUseFourSquaresUntilTheirWadIsLoaded) {
    const QString room = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    const auto map = MapDocument::read(room + "room.map");
    ASSERT_TRUE(map);
    const auto scene = BrushScene::build(MapDraft(map.value(), {}));
    EditorMaterials materials;
    materials.updateUsed({{"GRID", 1}});
    const auto tile = materials.renderImages().value("GRID");
    ASSERT_EQ(tile.size(), QSize(32, 32));
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x)
            ASSERT_EQ(tile.pixel(x, y), (x < 16) == (y < 16) ? qRgb(255, 0, 255) : qRgb(0, 0, 0));
    EXPECT_EQ(materials.previewImage("grid", {192, 192}).toImage().convertToFormat(tile.format()), tile);
    EXPECT_TRUE(materials.previewImage("").isNull());
    EXPECT_EQ(materials.find("GRID"), -1);
    EXPECT_EQ(materials.unavailableUsedTextures(), QStringList{"GRID"});

    EditorCamera camera;
    camera.eye = {0, 0, 40};
    auto draw = [&] {
        return renderMap(scene, camera, {320, 240}, materials.renderImages(), -1, -1, 0, {}, {}, RenderStyle::Textured);
    };
    const auto missing = draw();
    int magenta = 0, black = 0;
    for (int y = 0; y < missing.height(); ++y)
        for (int x = 0; x < missing.width(); ++x) {
            const auto pixel = missing.pixel(x, y);
            magenta += pixel == qRgb(255, 0, 255);
            black += pixel == qRgb(0, 0, 0);
        }
    EXPECT_GT(magenta, 100);
    EXPECT_GT(black, 100);

    auto animatedScene = scene;
    for (auto& brush : animatedScene.brushes)
        for (auto& face : brush.faces) face.texture = "+0PANEL";
    QImage realFrame(32, 32, QImage::Format_ARGB32);
    realFrame.fill(Qt::green);
    camera.animationFrame = 1;
    EXPECT_EQ(renderMap(animatedScene, camera, missing.size(), {{"+0PANEL", tile}, {"+1PANEL", realFrame}},
                        -1, -1, 0, {}, {}, RenderStyle::Textured), missing);

    ASSERT_TRUE(materials.load({room + "grid.wad"}).isEmpty());
    materials.updateUsed({{"GRID", 1}});
    EXPECT_TRUE(materials.unavailableUsedTextures().isEmpty());
    EXPECT_NE(draw(), missing);
}

TEST(EditorMaterials, SurfacePropertiesShowMissingPreviewWithoutRenamingTheTexture) {
    Window window;
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* name = window.findChild<QLineEdit*>("faceMaterialName");
    auto* swatch = window.findChild<QLabel*>("toolMaterialPreview");
    ASSERT_TRUE(editor && name && swatch);
    editor->setWads({});
    editor->selectMaterial("GAMS_RELAY");
    ASSERT_EQ(name->text(), "GAMS_RELAY");
    ASSERT_FALSE(name->actions().isEmpty());
    const auto icon = name->actions().first()->icon().pixmap(32, 32).toImage();
    ASSERT_EQ(icon.size(), QSize(32, 32));
    EXPECT_EQ(icon.pixelColor(2, 2), QColor(Qt::magenta));
    EXPECT_EQ(icon.pixelColor(20, 2), QColor(Qt::black));
    ASSERT_FALSE(swatch->pixmap().isNull());
    EXPECT_EQ(swatch->pixmap().toImage().pixelColor(0, 0), QColor(Qt::magenta));
    auto* panel = window.findChild<QGroupBox*>("faceMappingPanel");
    ASSERT_TRUE(panel);
    const auto labels = panel->findChildren<QLabel*>();
    EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [](auto* label) { return label->text() == "32 × 32"; }));
    EXPECT_FALSE(editor->hasMaterial("GAMS_RELAY"));
    const auto screenshot = qEnvironmentVariable("GAMS_MISSING_TEXTURE_PANEL");
    if (!screenshot.isEmpty()) EXPECT_TRUE(panel->grab().save(screenshot));
    editor->setWads({sample("workshop.wad")});
    EXPECT_EQ(name->text(), "GAMS_RELAY");
    EXPECT_TRUE(editor->hasMaterial("GAMS_RELAY"));
    EXPECT_TRUE(std::any_of(labels.begin(), labels.end(), [](auto* label) { return label->text() == "128 × 96"; }));
}

TEST(EditorMaterials, FaceCountsMergeCaseVariantsAcrossReloadAndUndo) {
    Window window;
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({0,0,0},{32,32,32},"GAMS_RELAY"));
    ASSERT_TRUE(draft.addBox({64,0,0},{96,32,32},"gams_relay"));
    studio->refreshDraft();
    ASSERT_TRUE(editor->setWads({sample("workshop.wad")}).isEmpty());
    EditorMaterials* model = nullptr;
    for (auto* child : editor->children())
        if ((model = dynamic_cast<EditorMaterials*>(child))) break;
    ASSERT_TRUE(model);
    const auto usage = [&] {
        return model->index(model->find("GAMS_RELAY")).data(EditorMaterials::UsedRole).toInt();
    };
    EXPECT_EQ(usage(),12);
    ASSERT_TRUE(draft.undo());
    studio->refreshDraft();
    EXPECT_EQ(usage(),6);
}

TEST(EditorMaterials, LargeDecodePreservesBudgetOrderAndMaskedPixels) {
    QTemporaryDir dir;
    QStringList paths;
    QHash<QString,int> used;
    for (int i = 0; i < 6; ++i) {
        QImage image(512,512,QImage::Format_ARGB32);
        image.fill(qRgb(25+i,60,110));
        image.setPixel(8,8,qRgba(0,0,255,0));
        const auto name = QString("{TILE%1").arg(i);
        const auto bytes = wad::fromImage(image,name);
        ASSERT_TRUE(bytes);
        paths << dir.filePath(name+".wad");
        ASSERT_TRUE(writeFile(paths.last(),bytes.value()));
        used.insert(name,1);
    }
    EditorMaterials model;
    model.setCacheOptions(4,true,false);
    ASSERT_TRUE(model.load(paths).isEmpty());
    model.updateUsed(used);
    ASSERT_EQ(model.renderImages().size(),4);
    for (int i = 0; i < 4; ++i) {
        const auto name = QString("{TILE%1").arg(i);
        const auto pixels = model.renderImages().value(name);
        ASSERT_EQ(pixels.size(),QSize(512,512));
        EXPECT_EQ(qAlpha(pixels.pixel(8,8)),0);
        EXPECT_EQ(pixels.pixel(0,0),qRgb(25+i,60,110));
    }
    model.setBrightness(50);
    EXPECT_EQ(model.renderImages().value("{TILE0").pixel(0,0),qRgb(13,30,55));
    EXPECT_EQ(qAlpha(model.renderImages().value("{TILE0").pixel(8,8)),0);
}
TEST(EditorMaterials, NamesRespectWadOrderAndOnlyUsedFacesOccupyRenderCache) {
    EditorMaterials model;
    auto primary = sample("workshop.wad"), secondary = sample("alternate.wad");
    ASSERT_TRUE(model.load({primary, secondary}).isEmpty());
    EXPECT_EQ(model.rowCount(), 5);
    EXPECT_EQ(model.find("notes"), -1);
    auto relay = model.index(model.find("gams_relay"));
    ASSERT_TRUE(relay.isValid());
    EXPECT_TRUE(relay.data(Qt::ToolTipRole).toString().contains("workshop.wad"));
    EXPECT_FALSE(model.thumbnail(relay.row()).isNull());
    const auto& textures = model.renderImages();
    model.updateUsed({{"GAMS_RELAY", 1}, {"{VENT_GRID", 2}});
    ASSERT_EQ(textures.size(), 2);
    EXPECT_EQ(textures["GAMS_RELAY"].size(), QSize(128, 96));
    EXPECT_EQ(textures["GAMS_RELAY"].pixel(0, 0), qRgb(64, 79, 87));
    EXPECT_EQ(qAlpha(textures["{VENT_GRID"].pixel(8, 8)), 0);
    model.setPreviewTextures({"BRICK_OXIDE"});
    EXPECT_TRUE(textures.contains("BRICK_OXIDE"));
    EXPECT_EQ(model.index(model.find("BRICK_OXIDE")).data(EditorMaterials::UsedRole).toInt(), 0);
    model.setPreviewTextures({});
    EXPECT_FALSE(textures.contains("BRICK_OXIDE"));
    model.updateUsed({{"BRICK_OXIDE", 1}});
    EXPECT_EQ(textures.size(), 1);
    EXPECT_TRUE(textures.contains("BRICK_OXIDE"));
    model.updateUsed({{"GAMS_RELAY", 1}});
    ASSERT_TRUE(model.load({secondary, primary}, true).isEmpty());
    EXPECT_TRUE(textures.isEmpty());
    model.updateUsed({{"GAMS_RELAY", 1}});
    EXPECT_EQ(textures["GAMS_RELAY"].size(), QSize(32, 16));
    EXPECT_EQ(model.rowCount(), 5);
    model.setCacheOptions(1, false, false);
    EXPECT_EQ(textures.size(), 4);
    model.setCacheOptions(1, true, false);
    EXPECT_EQ(textures.size(), 1);
}
TEST(EditorMaterials, PrefetchChecksSnapshotDigestAndIgnoresOldCatalog) {
    QTemporaryDir dir;
    const auto a = dir.filePath("first.wad");
    const auto b = dir.filePath("second.wad");
    ASSERT_TRUE(QFile::copy(sample("alternate.wad"), a));
    ASSERT_TRUE(QFile::copy(sample("sdk_tile.wad"), b));
    EditorMaterials library(nullptr, 2); // Only one of the two archives fits at a time.
    ASSERT_TRUE(library.load({a,b}).isEmpty());
    auto wait = [&] {
        return QTest::qWaitFor([&] { return !library.prefetchPending(); });
    };
    library.prefetchGallery({0,0});
    ASSERT_TRUE(library.prefetchPending());
    ASSERT_TRUE(wait());
    ASSERT_TRUE(QFile::remove(a));
    EXPECT_FALSE(library.thumbnail(0).isNull());
    ASSERT_TRUE(QFile::copy(sample("alternate.wad"), a));
    ASSERT_TRUE(library.load({a,b}).isEmpty());
    ASSERT_TRUE(QFile::remove(a));
    ASSERT_TRUE(QFile::copy(sample("sdk_tile.wad"), a));
    library.prefetchGallery({0});
    ASSERT_TRUE(wait());
    EXPECT_TRUE(library.thumbnail(0).isNull());
    ASSERT_TRUE(library.load({a,b}).isEmpty());
    library.prefetchGallery({0});
    ASSERT_TRUE(library.load({sample("alternate.wad")}).isEmpty());
    ASSERT_TRUE(wait());
    EXPECT_EQ(library.galleryImage(0, {32,16}).size(), QSize(32,16));
}

TEST(EditorMaterials, ParallelCatalogKeepsDuplicatesAndErrorsInFileOrder) {
    EditorMaterials model;
    const QStringList paths{sample("alternate.wad"), sample("one-missing.wad"), sample("workshop.wad"),
                            sample("two-missing.wad"), sample("sdk_tile.wad"), sample("alternate.wad")};
    const auto errors = model.load(paths);
    ASSERT_EQ(errors.size(), 2);
    EXPECT_TRUE(errors[0].startsWith("one-missing.wad"));
    EXPECT_TRUE(errors[1].startsWith("two-missing.wad"));
    EXPECT_EQ(model.sourcePaths(), QStringList({paths[0], paths[2], paths[4], paths[5]}));
    EXPECT_EQ(model.textureSize("gams_relay"), QSize(32,16));
    EXPECT_EQ(model.rowCount(), 7);
}
TEST(EditorMaterials, SortedPaletteSurvivesSourceOrderChangeAndPackFilter) {
    EditorMaterials materials;
    QLineEdit active;
    std::unique_ptr<QWidget> panel(materials.createPalette(nullptr, &active));
    auto* packs = panel->findChild<QComboBox*>("dockMaterialPack");
    auto* list = panel->findChild<QListView*>("dockMaterialTiles");
    ASSERT_TRUE(packs && list);
    QStringList paths{sample("workshop.wad"), sample("alternate.wad")};
    for (int i = 0; i < 2; ++i) {
        ASSERT_TRUE(materials.load(paths, true).isEmpty());
        packs->setCurrentIndex(0);
        auto* model = list->model();
        ASSERT_EQ(model->rowCount(), 4);
        QString previous;
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            const auto name = index.data().toString();
            EXPECT_LT(previous.compare(name, Qt::CaseInsensitive), 0);
            EXPECT_TRUE(index.data(EditorMaterials::EffectiveRole).toBool());
            previous = name;
        }
        packs->setCurrentIndex(i ? 1 : 2);
        ASSERT_EQ(model->rowCount(), 1);
        EXPECT_EQ(model->index(0,0).data(EditorMaterials::SizeRole).toSize(), QSize(32,16));
        paths.swapItemsAt(0, 1);
    }
}
TEST(EditorMaterials, ReloadInWadTabRefreshesTheMapPaletteAndRetriesMissingFiles) {
    QTemporaryDir dir;
    const auto path = dir.filePath("terrain.wad");
    ASSERT_TRUE(QFile::copy(sample("workshop.wad"), path));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/resources", QVariantMap{{"wads", QStringList{path}}});
    Window window;
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    EditorMaterials* palette = nullptr;
    for (auto* child : editor->children())
        if ((palette = dynamic_cast<EditorMaterials*>(child))) break;
    ASSERT_TRUE(palette);
    ASSERT_EQ(palette->textureSize("GAMS_RELAY"), QSize(128, 96));
    bool visited = false;
    QTimer::singleShot(0, &window, [&] {
        auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(picker);
        const auto close = qScopeGuard([&] { picker->reject(); });
        visited = true;
        picker->findChild<QTabWidget*>("textureBrowserTabs")->setCurrentIndex(1);
        auto* reload = picker->findChild<QPushButton*>("wadReload");
        auto* entries = picker->findChild<QTableView*>("wadEntries");
        ASSERT_TRUE(reload && entries);
        const auto stamp = QFileInfo(path).lastModified();
        const auto size = QFileInfo(path).size();
        const auto original = palette->originalImage("GAMS_RELAY");
        QFile changed(path);
        ASSERT_TRUE(changed.open(QIODevice::ReadWrite));
        const auto bytes = changed.readAll();
        const int entry = bytes.indexOf("GAMS_RELAY");
        ASSERT_GE(entry, 12);
        // WAD3 miptex stores its first pixel offset after name, width and height.
        const auto pixel = entry + qFromLittleEndian<quint32>(bytes.constData() + entry + 24);
        ASSERT_LT(pixel, bytes.size());
        ASSERT_TRUE(changed.seek(pixel));
        ASSERT_EQ(changed.write(QByteArray(1, char(bytes.at(pixel) ^ 127))), 1);
        ASSERT_TRUE(changed.flush());
        ASSERT_TRUE(changed.setFileTime(stamp, QFileDevice::FileModificationTime));
        changed.close();
        ASSERT_EQ(QFileInfo(path).size(), size);
        ASSERT_EQ(QFileInfo(path).lastModified(), stamp);
        reload->click();
        EXPECT_NE(palette->originalImage("GAMS_RELAY"), original);
        ASSERT_TRUE(QFile::remove(path));
        ASSERT_TRUE(QFile::copy(sample("alternate.wad"), path));
        reload->click();
        EXPECT_EQ(palette->textureSize("GAMS_RELAY"), QSize(32, 16));
        EXPECT_EQ(palette->originalImage("GAMS_RELAY").size(), QSize(32, 16));
        ASSERT_TRUE(QFile::remove(path));
        reload->click();
        EXPECT_EQ(entries->model()->rowCount(), 0);
        EXPECT_FALSE(editor->hasMaterial("GAMS_RELAY"));
        ASSERT_TRUE(QFile::copy(sample("workshop.wad"), path));
        reload->click();
        EXPECT_EQ(palette->textureSize("GAMS_RELAY"), QSize(128, 96));
        EXPECT_GT(entries->model()->rowCount(), 0);
    });
    editor->findChild<QPushButton*>("browseMaterial")->click();
    EXPECT_TRUE(visited);
}
TEST(EditorMaterials, PaletteReuseReopensChangedArchiveAndReportsMissingFile) {
    QTemporaryDir dir;
    const auto path = dir.filePath("terrain.wad");
    ASSERT_TRUE(QFile::copy(sample("workshop.wad"), path));
    EditorMaterials model;
    ASSERT_TRUE(model.load({path}).isEmpty());
    EXPECT_TRUE(model.currentSource(path));
    ASSERT_TRUE(QFile::remove(path));
    ASSERT_TRUE(QFile::copy(sample("alternate.wad"), path));
    EXPECT_FALSE(model.currentSource(path));
    ASSERT_TRUE(model.load({path}, true).isEmpty());
    EXPECT_EQ(model.textureSize("GAMS_RELAY"), QSize(32, 16));
    ASSERT_TRUE(QFile::remove(path));
    EXPECT_FALSE(model.currentSource(path));
    EXPECT_FALSE(model.load({path}, true).isEmpty());
    EXPECT_EQ(model.rowCount(), 0);
}
TEST(EditorMaterials, ProfileBrightnessAndInitialMapping) {
    EditorMaterials materials;
    ASSERT_TRUE(materials.load({sample("workshop.wad")}).isEmpty());
    materials.updateUsed({{"GAMS_RELAY", 1}, {"{VENT_GRID", 1}});
    const auto original = materials.thumbnail(materials.find("GAMS_RELAY")).toImage();
    materials.setBrightness(200);
    EXPECT_EQ(materials.renderImages()["GAMS_RELAY"].pixel(0, 0), qRgb(128, 158, 174));
    EXPECT_EQ(qAlpha(materials.renderImages()["{VENT_GRID"].pixel(8, 8)), 0);
    EXPECT_NE(materials.thumbnail(materials.find("GAMS_RELAY")).toImage(), original);
    materials.setBrightness(100);
    EXPECT_EQ(materials.thumbnail(materials.find("GAMS_RELAY")).toImage(), original);
    for (bool valve : {false, true}) {
        const auto raw = valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n" :
                                 "{\n\"classname\" \"worldspawn\"\n}\n";
        MapDraft draft(MapDocument::parse(raw).value());
        ASSERT_TRUE(draft.addBox({0,0,0}, {32,32,32}, "OLD"));
        ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Block, {48,0,0}, {80,32,32}, 2, 4, "NEW", false, false, .375));
        const auto& brushes = draft.document().entities().first().brushes;
        for (const auto& face : brushes.first().faces) EXPECT_EQ(face.scale[1], 1.);
        for (const auto& face : brushes.last().faces) {
            EXPECT_EQ(face.scale[0], .375);
            EXPECT_EQ(face.scale[1], .375);
        }
    }
}
TEST(EditorMaterials, Building26SegmentCliffWithLoadedPalette) {
    QTemporaryDir dir;
    const auto wadPath = dir.filePath("terrain.wad");
    ASSERT_TRUE(QFile::copy(sample("workshop.wad"), wadPath));
    QFile wad(wadPath);
    ASSERT_TRUE(wad.open(QIODevice::ReadWrite));
    ASSERT_TRUE(wad.resize(64 * 1024 * 1024));
    wad.close();
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/resources", QVariantMap{{"wads", QStringList{wadPath}}});
    Window window;
    window.resize(1280, 720);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    ASSERT_TRUE(editor->hasMaterial("GAMS_RELAY"));
    auto* top = editor->findChild<QWidget*>("topView");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
    editor->findChild<QComboBox*>("brushPrimitive")->setCurrentText("岩壁");
    editor->findChild<QSpinBox*>("primitiveSides")->setValue(26);
    editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(168);
    editor->selectMaterial("GAMS_RELAY");
    editor->frame();
    const QPoint center = top->rect().center();
    const auto zoom = std::clamp(.82f * std::min(top->width()/256.f, top->height()/128.f), .01f, 2.f);
    const QPoint half(qRound(88.5 * zoom), qRound(61.5 * zoom));
    QTest::mousePress(top, Qt::LeftButton, {}, center - half);
    QTest::mouseMove(top, center + half);
    QTest::mouseRelease(top, Qt::LeftButton, {}, center + half);
    QApplication::processEvents();
    EditorMaterials* palette = nullptr;
    for (auto* child : editor->children())
        if ((palette = dynamic_cast<EditorMaterials*>(child))) break;
    ASSERT_TRUE(palette);
    int resets = 0;
    QObject::connect(palette, &QAbstractItemModel::modelReset, &window, [&] { ++resets; });
    QElapsedTimer elapsed;
    elapsed.start();
    QTest::keyClick(top, Qt::Key_Return);
    QApplication::processEvents();
    RecordProperty("confirm_ms", int(elapsed.elapsed()));
    RecordProperty("palette_resets", resets);
    EXPECT_EQ(resets, 0);
    ASSERT_EQ(draft->document().entities().first().brushes.size(), 208);
    EXPECT_TRUE(draft->firstValue(0, "wad").contains("terrain.wad"));
    EXPECT_TRUE(draft->undo());
    EXPECT_TRUE(draft->document().entities().first().brushes.isEmpty());
}
TEST(EditorMaterials, ConfigurationCountsOnlyDecodableEntriesAndKeepsErrors) {
    QTemporaryDir dir;
    const auto broken = dir.filePath("broken.wad");
    ASSERT_TRUE(writeFile(broken, "WAD3"));
    GameTextures panel;
    panel.setAttribute(Qt::WA_DontShowOnScreen);
    panel.show();
    panel.addFiles({sample("workshop.wad"), sample("alternate.wad"), broken, dir.filePath("missing.wad")});
    auto* table = panel.findChild<QTableWidget*>("profileWads");
    ASSERT_TRUE(table);
    ASSERT_EQ(table->rowCount(), 4);
    EXPECT_EQ(table->currentRow(), 3);
    table->selectRow(1);
    panel.addFiles({sample("workshop.wad")});
    EXPECT_EQ(table->currentRow(), 1);
    EXPECT_EQ(table->rowCount(), 4);
    EXPECT_EQ(table->item(0, 1)->text(), "4");
    EXPECT_EQ(table->item(1, 1)->text(), "1");
    EXPECT_TRUE(table->item(2, 1)->toolTip().contains("WAD3"));
    EXPECT_FALSE(table->item(3, 1)->toolTip().isEmpty());
}

TEST(EditorMaterials, ConfigurationStagesWadsAndDirectoriesUntilApply) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap prior;
    for (const auto& key : prefs.allKeys()) prior.insert(key, prefs.value(key));
    const auto reset = qScopeGuard([&] {
        prefs.clear();
        for (auto it=prior.cbegin(); it!=prior.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Window window;
    window.show();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* draft = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ASSERT_TRUE(QDir(dir.path()).mkdir("cstrike"));
    const auto first = sample("workshop.wad"), other = sample("alternate.wad");
    for (bool accept : {false, true}) {
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            dialog->findChild<QTabWidget*>("configurationTabs")->setCurrentIndex(3);
            auto* sections = dialog->findChild<QTabWidget*>("gameConfigurationTabs");
            auto* table = dialog->findChild<QTableWidget*>("profileWads");
            ASSERT_TRUE(sections && table);
            auto* widget = static_cast<GameTextures*>(table->parentWidget());
            const auto shots = qEnvironmentVariable("GAMS_CONFIGURATION_SCREENSHOTS");
            auto capture = [&](const QString& name) {
                QApplication::processEvents();
                if (!shots.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(shots).filePath(name)));
            };
            sections->setCurrentIndex(1);
            dialog->findChild<QLineEdit*>("profile_gameExe")->setText(dir.filePath("hl.exe"));
            dialog->findChild<QLineEdit*>("profile_modDir")->setText("cstrike");
            capture("game-directories.png");
            sections->setCurrentIndex(2);
            widget->addFiles({first, other, first});
            ASSERT_EQ(table->rowCount(), 2);
            ASSERT_TRUE(table->item(1,1));
            EXPECT_EQ(table->item(1,1)->text(), "1");
            table->selectRow(1);
            dialog->findChild<QPushButton*>("profileWadUp")->click();
            EXPECT_EQ(QFileInfo(table->item(0,0)->text()), QFileInfo(other));
            dialog->findChild<QDoubleSpinBox*>("profileTextureScale")->setValue(.375);
            dialog->findChild<QSlider*>("profileBrightness")->setValue(125);
            capture("game-textures.png");
            sections->setCurrentIndex(3);
            capture("game-compilers.png");
            EXPECT_FALSE(editor->hasMaterial("GAMS_RELAY"));
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            buttons->button(accept ? QDialogButtonBox::Apply : QDialogButtonBox::Cancel)->click();
            if (accept) {
                EXPECT_TRUE(editor->hasMaterial("GAMS_RELAY"));
                widget->restore({});
                buttons->button(QDialogButtonBox::Cancel)->click();
            }
        });
        window.findChild<QAction*>("configureStudio")->trigger();
        EXPECT_EQ(editor->hasMaterial("GAMS_RELAY"), accept);
        EXPECT_EQ(draft->revision(), revision);
    }
    const auto saved = prefs.value("editor/game/resources").toMap();
    EXPECT_EQ(saved.value("scale").toDouble(), .375);
    EXPECT_EQ(saved.value("brightness").toInt(), 125);
    EXPECT_EQ(gameSearchRoots(saved, {}, dir.path()), (QStringList{dir.path(), dir.filePath("cstrike")}));
    ASSERT_EQ(saved.value("wads").toStringList().size(), 2);
    EXPECT_EQ(QFileInfo(saved.value("wads").toStringList().first()), QFileInfo(other));
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    auto* top = editor->findChild<QWidget*>("topView");
    auto* material = editor->findChild<QLineEdit*>("activeMaterial");
    ASSERT_TRUE(tool && top && material);
    tool->setCurrentIndex(1);
    material->setText("GAMS_RELAY");
    QApplication::processEvents();
    const auto center = top->rect().center();
    QTest::mousePress(top, Qt::LeftButton, {}, center - QPoint(42, 28));
    QTest::mouseRelease(top, Qt::LeftButton, {}, center + QPoint(42, 28));
    QTest::keyClick(top, Qt::Key_Return);
    const auto& brushes = draft->document().entities().first().brushes;
    ASSERT_EQ(brushes.size(), 1);
    for (const auto& face : brushes.first().faces) {
        EXPECT_DOUBLE_EQ(face.scale[0], .375);
        EXPECT_DOUBLE_EQ(face.scale[1], .375);
    }
    EXPECT_TRUE(draft->firstValue(0, "wad").contains("alternate.wad"));
    EXPECT_FALSE(draft->firstValue(0, "wad").contains("workshop.wad"));
}
TEST(SurfaceProperties, ReplaceFaceAndDeclareWadInOneUndo) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {32, 32, 32}, "WALL"));
    const auto before = draft.document().originalBytes();
    const auto revision = draft.revision();
    const QList<SurfaceEdit> edits{{{0, 0, 2}, "BRICK", {}}};
    EXPECT_FALSE(draft.paintFacesWithWadField(revision, edits, {PairAction::Append, 99, 0, "wad", "test.wad"}));
    EXPECT_EQ(draft.revision(), revision);
    EXPECT_EQ(draft.document().originalBytes(), before);
    ASSERT_TRUE(draft.paintFacesWithWadField(revision, edits, {PairAction::Append, 0, 0, "wad", "test.wad"}));
    EXPECT_EQ(draft.revision(), revision + 1);
    EXPECT_EQ(draft.firstValue(0, "wad"), "test.wad");
    EXPECT_EQ(draft.document().originalBytes().count("BRICK"), 1);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_TRUE(draft.firstValue(0, "wad").isEmpty());
}
TEST(SurfaceProperties, BulkPaintSharesOnlyMatchingPlanesAndUpdatesToolGroups) {
    MapDraft seed(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(seed.addBox({0,0,0},{32,32,32},"GRID"));
    const auto box = seed.document().view(seed.document().entities().first().brushes.first().span).toByteArray();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"\n"+(box+"\n").repeated(64)+"}").value());
    BrushMeshCache cache;
    const auto before = draft.document();
    const auto old = BrushScene::build(draft,nullptr,&cache);
    QList<SurfaceEdit> changes;
    for (int b=0;b<64;++b) for (int f=0;f<6;++f)
        changes.append({{0,b,f},b%2 ? "HINT" : "BRICK_LONG",{}});
    ASSERT_TRUE(draft.paintFaces(draft.revision(),changes));
    const auto painted = buildAfterPaint(draft,before,cache);
    const auto rebuilt = BrushScene::build(draft);
    ASSERT_EQ(painted.brushes.size(),64);
    ASSERT_EQ(rebuilt.brushes.size(),64);
    for (int b=0;b<64;++b) {
        EXPECT_EQ(painted.brushes[b].displayGroups,rebuilt.brushes[b].displayGroups);
        for (int f=0;f<6;++f) {
            const auto& face = painted.brushes[b].faces[f];
            EXPECT_TRUE(face.vertices.isSharedWith(old.brushes[b].faces[f].vertices));
            EXPECT_EQ(face.texture,rebuilt.brushes[b].faces[f].texture);
            EXPECT_EQ(face.u,rebuilt.brushes[b].faces[f].u);
        }
    }
    MapDraft moved(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(moved.addBox({4,0,0},{36,32,32},"BRICK_LONG"));
    EXPECT_EQ(buildAfterPaint(moved,draft.document(),cache).brushes.constFirst().low.x(),4);
}

TEST(SurfaceProperties, BulkRenameRebasesAcrossWorkerBoundariesAndFields) {
    MapDraft seed(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(seed.addBox({0,0,0},{16,16,16},"GRID"));
    const auto box = seed.document().view(seed.document().entities().first().brushes.first().span).toByteArray()+"\r\n";
    constexpr int count = 11003;
    const auto raw = "{\"classname\" \"worldspawn\"\n"+box.repeated(2750)+
                     "\"middle\" \"keep\"\n"+box.repeated(count-2750)+"\"tail\" \"still here\"\n}";
    MapDraft draft(MapDocument::parse(raw).value());
    QList<SurfaceEdit> edits;
    for (int b=0;b<count;++b) for (int f=0;f<6;++f)
        edits.emplaceBack(FaceKey{0,b,f},b<6001 ? QStringLiteral("X") : QStringLiteral("LONG_BRICK"),std::nullopt);
    ASSERT_TRUE(draft.paintFaces(draft.revision(),edits));
    const auto& doc = draft.document();
    const auto parsed = MapDocument::parse(doc.originalBytes()).value();
    EXPECT_EQ(doc.sha256(),parsed.sha256());
    EXPECT_EQ(draft.firstValue(0,"middle"),"keep");
    EXPECT_EQ(draft.firstValue(0,"tail"),"still here");
    ASSERT_EQ(parsed.entities().first().brushes.size(),count);
    for (int b=0;b<count;++b) {
        const auto& brush = doc.entities().first().brushes[b];
        const auto& expected = parsed.entities().first().brushes[b];
        ASSERT_EQ(brush.span.begin,expected.span.begin);
        ASSERT_EQ(brush.span.end,expected.span.end);
        for (int f=0;f<6;++f) {
            ASSERT_EQ(brush.faces[f].texture.begin,expected.faces[f].texture.begin);
            ASSERT_EQ(brush.faces[f].texture.end,expected.faces[f].texture.end);
            ASSERT_EQ(draft.display(brush.faces[f].texture),b<6001 ? "X" : "LONG_BRICK");
        }
    }
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),raw);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.document().originalBytes(),parsed.originalBytes());
}

TEST(SurfaceProperties, BulkTextureEditsMatchFullParseAndUndo) {
    QByteArray boxes;
    for (bool valve : {false,true}) {
        MapDraft seed(MapDocument::parse(valve ? "{\"classname\" \"worldspawn\" \"mapversion\" \"220\"}"
                                               : "{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(seed.addBox({0,0,0},{32,32,32},"GRID"));
        auto box = seed.document().view(seed.document().entities().first().brushes.first().span).toByteArray();
        if (valve && !box.contains("\"GRID\"")) box.replace("GRID","\"GRID\"");
        boxes += (box + "\r\n// separator\r\n").repeated(32);
        if (!valve) boxes += "\"middle\" \"untouched\"\r\n";
    }
    const QByteArray raw = "\xef\xbb\xbf{\r\n\"classname\" \"worldspawn\"\r\n" + boxes +
        "\"after\" \"a\"\r\n}\r\n{\r\n\"classname\" \"func_wall\"\r\n" + boxes +
        "}\r\n{\r\n\"classname\" \"info_target\"\r\n}\r\n";
    const auto original = MapDocument::parse(raw).value();
    ASSERT_EQ(original.region(),MapRegion::Known);
    for (const QByteArray name : {QByteArray("BRIK"),QByteArray("WALL_LONG"),QByteArray("X")}) {
        MapDraft draft(original);
        QList<SurfaceEdit> edits;
        for (int row=0; row<2; ++row) {
            ASSERT_EQ(original.entities()[row].brushes.size(),64);
            for (int b=0;b<64;++b) for (int f=0;f<6;++f)
                edits.append({{draft.entityIdAt(row),b,f},QString::fromLatin1(name),{}});
        }
        const auto revision = draft.revision();
        auto invalid = edits;
        invalid.last() = invalid.first();
        EXPECT_FALSE(draft.paintFaces(revision,invalid));
        invalid.last().texture = "bad name";
        EXPECT_FALSE(draft.paintFaces(revision,invalid));
        EXPECT_EQ(draft.revision(),revision);
        ASSERT_TRUE(draft.paintFaces(revision,edits));
        EXPECT_FALSE(draft.paintFaces(revision,edits));
        const auto expected = QByteArray(raw).replace("GRID",name);
        const auto fresh = MapDocument::parse(expected).value();
        const auto& got = draft.document();
        EXPECT_EQ(got.originalBytes(),expected);
        EXPECT_EQ(got.sha256(),fresh.sha256());
        if (name.size()==4) EXPECT_TRUE(got.entities().isSharedWith(original.entities()));
        auto same = [](MapSpan a,MapSpan b) {
            EXPECT_EQ(a.begin,b.begin);
            EXPECT_EQ(a.end,b.end);
        };
        ASSERT_EQ(got.entities().size(),fresh.entities().size());
        for (int i=0;i<fresh.entities().size();++i) {
            const auto& a = got.entities()[i];
            const auto& b = fresh.entities()[i];
            same(a.span,b.span);
            ASSERT_EQ(a.pairs.size(),b.pairs.size());
            for (int j=0;j<a.pairs.size();++j) {
                same(a.pairs[j].span,b.pairs[j].span);
                same(a.pairs[j].key,b.pairs[j].key);
                same(a.pairs[j].value,b.pairs[j].value);
            }
            ASSERT_EQ(a.brushes.size(),b.brushes.size());
            for (int j=0;j<a.brushes.size();++j) {
                same(a.brushes[j].span,b.brushes[j].span);
                for (int k=0;k<6;++k) {
                    same(a.brushes[j].faces[k].span,b.brushes[j].faces[k].span);
                    same(a.brushes[j].faces[k].texture,b.brushes[j].faces[k].texture);
                }
            }
        }
        ASSERT_TRUE(draft.paintFaces(draft.revision(),edits));
        EXPECT_EQ(draft.revision(),revision+1);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(),raw);
        ASSERT_TRUE(draft.redo());
        EXPECT_EQ(draft.document().originalBytes(),expected);
    }
    // Interleaved shorter, longer and unchanged tokens. Leave half the
    // faces untouched and verify subsequent edits still address the right face.
    MapDraft mixed(original);
    QList<SurfaceEdit> sparse;
    MapReplacements changes;
    for (int row=0;row<2;++row) for (int b=0;b<64;++b) for (int f : {0,2,4}) {
        const auto& face = original.entities()[row].brushes[b].faces[f];
        const QString name = f==0 ? "X" : f==2 ? "GRID" : "LONGNAME";
        sparse.append({{mixed.entityIdAt(row),b,f},name,FaceMapping{face.shift,face.scale,face.rotation}});
        changes.insert(face.texture.begin,{face.texture,name.toLatin1()});
    }
    const auto rewritten = rewriteMapSpans(raw,0,changes);
    ASSERT_TRUE(rewritten);
    ASSERT_TRUE(mixed.paintFaces(mixed.revision(),sparse));
    EXPECT_EQ(mixed.document().originalBytes(),rewritten.value());
    const auto parsed = MapDocument::parse(rewritten.value()).value();
    for (int row=0;row<2;++row) for (int b=0;b<64;++b) for (int f=0;f<6;++f) {
        const auto& got = mixed.document().entities()[row].brushes[b].faces[f];
        const auto& expected = parsed.entities()[row].brushes[b].faces[f];
        EXPECT_EQ(got.texture.begin,expected.texture.begin);
        EXPECT_EQ(got.texture.end,expected.texture.end);
    }
    sparse.last().mapping->scale[0] = 2;
    ASSERT_TRUE(mixed.paintFaces(mixed.revision(),sparse));
    EXPECT_EQ(mixed.document().entities()[1].brushes[63].faces[4].scale[0],2);
    std::reverse(sparse.begin(),sparse.end());
    sparse.first().texture = "REVERSE";
    ASSERT_TRUE(mixed.paintFaces(mixed.revision(),sparse));
    EXPECT_EQ(mixed.display(mixed.document().entities()[1].brushes[63].faces[4].texture),"REVERSE");
}
TEST(SurfaceProperties, FitAdjacentFacesAndUndoInClassicAndValve220) {
    for (bool valve : {false, true}) {
        const auto raw = valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                               : "{\n\"classname\" \"worldspawn\"\n}\n";
        MapDraft d(MapDocument::parse(raw).value());
        ASSERT_TRUE(d.addBox({0, 0, 0}, {32, 48, 8}, "BRICK"));
        ASSERT_TRUE(d.addBox({32, 0, 0}, {64, 48, 8}, "BRICK"));
        auto owner = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
        ASSERT_TRUE(owner);
        ASSERT_TRUE(d.paintFace(owner.value().first, 0, 5, "BRICK", FaceMapping{{19, -6}, {2, 3}}));
        const auto before = d.document().originalBytes();
        QList<EditableSurface> faces;
        for (const auto& b : BrushScene::build(d).brushes) {
            const auto& f = d.document().entities()[d.rowOfEntity(b.entity)].brushes[0].faces[5];
            faces.append({{b.entity, 0, 5}, f, b.faces[5], "BRICK", {128, 96}});
        }
        auto individual = faces;
        ASSERT_TRUE(justifyTextures(individual, TextureJustify::Fit, false));
        EXPECT_NEAR(individual[0].face.scale[0], 0.25, 1e-8);
        EXPECT_NEAR(individual[1].face.scale[0], 0.25, 1e-8);
        ASSERT_TRUE(justifyTextures(faces, TextureJustify::Fit, true));
        const auto revision = d.revision();
        ASSERT_TRUE(d.paintFaces(revision, {faces[0].edit(), faces[1].edit()}));
        EXPECT_EQ(d.revision(), revision + 1);
        for (const auto& b : BrushScene::build(d).brushes) {
            const auto& f = b.faces[5];
            EXPECT_NEAR(QVector3D::dotProduct(f.u, {32, 48, 8}) + f.shift.x(), 64, 1e-5);
            EXPECT_NEAR(QVector3D::dotProduct(f.v, {32, 48, 8}) + f.shift.y(), 0, 1e-5);
        }
        auto blocked = faces[1].edit();
        blocked.mapping->scale[0] = 0;
        auto first = faces[0].edit();
        first.texture = "CHANGE";
        const auto saved = d.document().originalBytes();
        EXPECT_FALSE(d.paintFaces(d.revision(), {first, blocked}));
        EXPECT_FALSE(d.paintFaces(revision, {first}));
        EXPECT_EQ(saved, d.document().originalBytes());
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), before);
        const auto plan = planTextureReplacement(d, {"brick", "LONGER_NAME", TextureMatch::Exact,
                                                    false, true, false, 1.}, {}, {}, {}, false);
        ASSERT_TRUE(plan);
        EXPECT_EQ(plan.value().edits.size(), 12);
        ASSERT_TRUE(d.paintFaces(d.revision(), plan.value().edits));
        auto expected = before;
        expected.replace("BRICK", "LONGER_NAME");
        EXPECT_EQ(d.document().originalBytes(), expected);
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), before);
    }
}
TEST(SurfaceProperties, AlignEdgesRotateAndOrientSlope) {
    for (bool valve : {false, true}) {
        MapDraft d(MapDocument::parse(valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                                             : "{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge, {8,16,0}, {72,48,32}, 2, 4, "A"));
        const auto b = BrushScene::build(d).brushes.first();
        const auto it = std::find_if(b.faces.begin(), b.faces.end(), [](const BrushSurface& s) {
            return std::abs(s.inward.x()) > 0.1f && std::abs(s.inward.z()) > 0.1f;
        });
        ASSERT_NE(it, b.faces.end());
        const int fi = int(it - b.faces.begin());
        auto face = d.document().entities()[0].brushes[0].faces[fi];
        EditableSurface initial{{0,0,fi}, face, *it, "A", {128,96}};
        for (const auto op : {TextureJustify::Left, TextureJustify::Right, TextureJustify::Top,
                              TextureJustify::Bottom, TextureJustify::Center}) {
            QList<EditableSurface> items{initial};
            ASSERT_TRUE(justifyTextures(items, op, false));
            const auto& f = items.first().face;
            if (op == TextureJustify::Left) EXPECT_NEAR(f.shift[0], -8, 1e-5);
            if (op == TextureJustify::Right) EXPECT_NEAR(f.shift[0], 128-72, 1e-5);
            if (op == TextureJustify::Top) EXPECT_NEAR(f.shift[1], 48, 1e-5);
            if (op == TextureJustify::Bottom) EXPECT_NEAR(f.shift[1], 96+16, 1e-5);
            if (op == TextureJustify::Center) {
                EXPECT_NEAR(f.shift[0], 64-40, 1e-5);
                EXPECT_NEAR(f.shift[1], 48+32, 1e-5);
            }
        }
        auto oriented = initial;
        ASSERT_TRUE(orientTexture(oriented, true));
        if (valve) {
            for (auto axis : oriented.face.axes) {
                QVector3D v(axis[0], axis[1], axis[2]);
                EXPECT_NEAR(QVector3D::dotProduct(v, it->inward), 0, 1e-5);
            }
        }
        ASSERT_TRUE(orientTexture(oriented, false));
        const auto uv = textureVectors(oriented.face, it->inward);
        rotateTexture(oriented, 90);
        ASSERT_TRUE(d.paintFaces(d.revision(), {oriented.edit()}));
        const auto& rotated = d.document().entities()[0].brushes[0].faces[fi];
        const auto newUV = textureVectors(rotated, it->inward);
        for (int i = 0; i < 3; ++i)
            EXPECT_NEAR(newUV[0][i]*rotated.scale[0], -uv[1][i]*oriented.face.scale[1], 1e-5);
        QList<EditableSurface> missing{initial};
        missing[0].size = {};
        EXPECT_FALSE(justifyTextures(missing, TextureJustify::Fit, false));
    }
}
TEST(SurfaceProperties, SelectedFaceBlendsRedOverVisibleTexelsAndKeepsUVMarkers) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-64,-64,0}, {64,64,8},"GAMS_RELAY"));
    EditorMaterials materials;
    ASSERT_TRUE(materials.load({sample("workshop.wad")}).isEmpty());
    materials.updateUsed({{"GAMS_RELAY",6}});
    EditorCamera camera;
    camera.yaw = 45;
    camera.pitch = -55;
    camera.eye = QVector3D(0,0,4) - camera.forward()*200;
    QList<FaceKey> selection{{0,0,5}};
    auto render = [&](bool show, bool mask = true) {
        return renderMap(BrushScene::build(draft),camera,{480,360},materials.renderImages(),0,0,
                         0,{}, {},RenderStyle::Textured,show,&selection,mask);
    };
    const auto base = render(false);
    const auto marked = render(true);
    const auto arrowsOnly = render(true, false);
    auto regionScene = BrushScene::build(draft);
    regionScene.brushes.first().faces[5].texture = "TEST_REGION";
    auto regionTextures = materials.renderImages();
    QImage solid(1, 1, QImage::Format_RGB32);
    solid.fill(qRgb(253, 1, 249));
    regionTextures.insert("TEST_REGION", solid);
    const auto region = renderMap(regionScene, camera, base.size(), regionTextures, -1, -1,
                                  0, {}, {}, RenderStyle::Textured, false);
    int blended = 0, yellow = 0, cyan = 0, unexpected = 0;
    for (int y=0;y<base.height();++y)
        for (int x=0;x<base.width();++x) {
            const auto pixel = marked.pixel(x,y), original = base.pixel(x,y);
            const auto isMarker = pixel == qRgb(255,211,60) || pixel == qRgb(58,235,255) ||
                                  pixel == qRgb(250,250,250) || pixel == qRgb(25,25,25);
            unexpected += arrowsOnly.pixel(x,y) != (isMarker ? pixel : original);
            if (region.pixel(x,y) != solid.pixel(0,0)) {
                unexpected += pixel != original;
            } else if (pixel == qRgb(255,211,60)) ++yellow;
            else if (pixel == qRgb(58,235,255)) ++cyan;
            else if (pixel == qRgb((2*qRed(original)+255)/3, 2*qGreen(original)/3, 2*qBlue(original)/3)) ++blended;
            else if (pixel != qRgb(250,250,250) && pixel != qRgb(25,25,25)) ++unexpected;
        }
    EXPECT_GT(yellow, 10);
    EXPECT_GT(cyan, 10);
    EXPECT_GT(blended, 1000);
    EXPECT_EQ(unexpected, 0);
    const auto shot=qEnvironmentVariable("GAMS_SURFACE_VIEW");
    if (!shot.isEmpty()) EXPECT_TRUE(marked.save(shot));
    ASSERT_TRUE(draft.addBox({-90,-90,9}, {90,90,16},"GAMS_RELAY"));
    EXPECT_EQ(render(true), render(false));
}
TEST(SurfaceProperties, UndoRedoRestoresTexturePreviewAndAppliedFaceWithFieldFocus) {
    Window window;
    window.show();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    const auto empty = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(empty);
    MapDraft fixture(empty.value(), {});
    ASSERT_TRUE(fixture.addBox({-48,-48,0}, {48,48,8}, "GAMS_RELAY"));
    QTemporaryDir temp;
    QFile map(temp.filePath("undo.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    map.write(fixture.document().originalBytes());
    map.close();
    ASSERT_TRUE(studio->openMap(map.fileName()));
    auto& draft = *studio->activeDraft();
    ASSERT_FALSE(draft.canUndo());
    editor->setWads({sample("workshop.wad")});
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(5);
    QApplication::processEvents();
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    auto* panel = editor->findChild<QGroupBox*>("faceMappingPanel");
    auto* texture = panel->findChild<QLineEdit*>("faceMaterialName");
    auto* shift = panel->findChild<QDoubleSpinBox*>("faceMapping0");
    auto* buttons = panel->findChild<QDialogButtonBox*>();
    ASSERT_TRUE(buttons->isVisible());
    ASSERT_EQ(texture->text(), "GAMS_RELAY");
    const auto before = draft.document().originalBytes();
    const auto view = camera->grab().toImage();
    const auto revision = draft.revision();
    shift->setValue(17);
    texture->setText("BRICK_OXIDE");
    const auto preview = camera->grab().toImage();
    ASSERT_NE(view, preview);
    texture->setFocus();
    QTest::keyClick(texture, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(texture->text(), "GAMS_RELAY");
    EXPECT_EQ(shift->value(), 0);
    EXPECT_EQ(camera->grab().toImage(), view);
    EXPECT_EQ(draft.revision(), revision);
    QTest::keyClick(texture, Qt::Key_Y, Qt::ControlModifier);
    ASSERT_EQ(texture->text(), "BRICK_OXIDE");
    ASSERT_EQ(shift->value(), 17);
    ASSERT_EQ(camera->grab().toImage(), preview);
    buttons->button(QDialogButtonBox::Apply)->click();
    const auto painted = draft.document().originalBytes();
    ASSERT_NE(painted, before);
    camera->setFocus();
    QTest::keyClick(camera, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_TRUE(buttons->isVisible());
    EXPECT_EQ(texture->text(), "GAMS_RELAY");
    EXPECT_EQ(shift->value(), 0);
    EXPECT_EQ(camera->grab().toImage(), view);
    QTest::keyClick(camera, Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(draft.document().originalBytes(), painted);
    EXPECT_EQ(texture->text(), "BRICK_OXIDE");
    EXPECT_EQ(shift->value(), 17);
    EXPECT_EQ(camera->grab().toImage(), preview);
    const auto committedRevision = draft.revision();
    shift->setValue(33);
    shift->setFocus();
    QTest::keyClick(shift, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(shift->value(), 17);
    EXPECT_EQ(draft.revision(), committedRevision);
    shift->setValue(22);
    QTest::keyClick(shift, Qt::Key_Y, Qt::ControlModifier);
    EXPECT_EQ(shift->value(), 22);
    EXPECT_EQ(draft.document().originalBytes(), painted);
}
TEST(SurfaceProperties, DockedSelectionApplyMarkersCancelAndReplaceFromViewport) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64,-32,0},{0,32,8},"GAMS_RELAY"));
    ASSERT_TRUE(d.addBox({0,-32,0},{64,32,8},"GAMS_RELAY"));
    studio->refreshDraft();
    editor->setWads({sample("workshop.wad")});
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    tool->setCurrentIndex(5);
    EditorCamera pose;
    pose.yaw = 45; pose.pitch = -25;
    pose.eye = QVector3D(0,0,4) - pose.forward()*240;
    auto pixel = [&](int x, int y = 0) {
        const auto ray = QVector3D(x,y,8) - pose.eye;
        const auto k = camera->width()*pose.focalRatio / QVector3D::dotProduct(ray,pose.forward());
        return QPoint(qRound(camera->width()*0.5 + QVector3D::dotProduct(ray,pose.right())*k),
                      qRound(camera->height()*0.5 - QVector3D::dotProduct(ray,QVector3D::crossProduct(pose.right(),pose.forward()))*k));
    };
    auto* dock = editor->findChild<QDockWidget*>("mapPropertiesDock");
    ASSERT_TRUE(dock && dock->isVisible() && !dock->isFloating());
    auto* panel = dock->findChild<QGroupBox*>("faceMappingPanel");
    ASSERT_TRUE(panel && panel->isVisible() && panel->window() == &w);
    auto* workbench = qobject_cast<QMainWindow*>(dock->parentWidget());
    ASSERT_TRUE(workbench);
    EXPECT_EQ(workbench->dockWidgetArea(dock), Qt::RightDockWidgetArea);
    workbench->resizeDocks({dock}, {250}, Qt::Horizontal);
    QApplication::processEvents();
    const auto originalBrushes = d.document().originalBytes();
    const auto initialRevision = d.revision();
    auto* paintSource = editor->findChild<QLineEdit*>("activeMaterial");
    ASSERT_TRUE(paintSource);
    paintSource->setText("BRICK_OXIDE");
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ControlModifier, pixel(32));
    EXPECT_TRUE(panel->title().contains("1 个面"));
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ShiftModifier, pixel(-32));
    EXPECT_TRUE(panel->title().contains("6 个面"));
    for (int count : {7, 6, 7}) {
        QTest::mouseClick(camera, Qt::LeftButton, Qt::ControlModifier, pixel(32));
        EXPECT_TRUE(panel->title().contains(QString("%1 个面").arg(count)));
    }
    auto toggleBrush = [&](int x, int expectedCount) {
        QTest::mouseClick(camera, Qt::LeftButton, Qt::ControlModifier | Qt::ShiftModifier, pixel(x));
        EXPECT_EQ(panel->title(), expectedCount ? QString("表面特性 · %1 个面").arg(expectedCount) : QString("表面特性"));
    };
    toggleBrush(-32, 1); // Keep the right brush's individually selected top face.
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ControlModifier, pixel(32));
    EXPECT_EQ(panel->title(), "表面特性");
    toggleBrush(-32, 6);
    toggleBrush(-32, 0);
    toggleBrush(-32, 6);
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ControlModifier, pixel(32));
    toggleBrush(32, 12);
    toggleBrush(32, 6);
    toggleBrush(32, 12);
    EXPECT_EQ(d.revision(), initialRevision);
    EXPECT_EQ(paintSource->text(), "BRICK_OXIDE");
    EXPECT_EQ(d.document().originalBytes(), originalBrushes);
    auto* groupOffset = panel->findChild<QDoubleSpinBox*>("faceMapping0");
    auto* groupActions = panel->findChild<QDialogButtonBox*>();
    ASSERT_TRUE(groupOffset && groupActions);
    groupOffset->setValue(26);
    groupActions->button(QDialogButtonBox::Apply)->click();
    const auto& boxes = d.document().entities()[0].brushes;
    for (const auto& face : boxes[0].faces) EXPECT_EQ(face.shift[0], 26);
    for (const auto& face : boxes[1].faces) EXPECT_EQ(face.shift[0], 26);
    editor->undo(false);
    ASSERT_EQ(d.document().originalBytes(), originalBrushes);
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(-32));
    EXPECT_TRUE(panel->title().contains("1 个面"));
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ControlModifier, pixel(32));
    EXPECT_TRUE(panel->title().contains("2 个面"));
    QApplication::processEvents();
    auto* scroll = dock->findChild<QScrollArea*>("textureToolScroll");
    ASSERT_TRUE(scroll);
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
    const auto before = d.document().originalBytes();
    auto rev = d.revision();
    bool visited = false;
    {
        EXPECT_TRUE(panel->isVisible());
        EXPECT_TRUE(panel->title().contains("2 个面"));
        auto button = [&](QString text) -> QPushButton* {
            for (auto* b : panel->findChildren<QPushButton*>()) if (b->text() == text) return b;
            return nullptr;
        };
        auto* hide = button("隐藏遮罩");
        ASSERT_TRUE(hide);
        const auto marked = camera->grab().toImage();
        hide->click();
        const auto arrowsOnly = camera->grab().toImage();
        EXPECT_NE(marked, arrowsOnly);
        int uPixels = 0, vPixels = 0;
        for (int y = 0; y < marked.height(); ++y)
            for (int x = 0; x < marked.width(); ++x) {
                const auto color = marked.pixel(x, y);
                if (color != qRgb(255,211,60) && color != qRgb(58,235,255)) continue;
                ASSERT_EQ(arrowsOnly.pixel(x, y), color);
                if (color == qRgb(255,211,60)) ++uPixels;
                else ++vPixels;
            }
        EXPECT_GT(uPixels, 0);
        EXPECT_GT(vPixels, 0);
        hide->click();
        EXPECT_EQ(marked, camera->grab().toImage());
        EXPECT_TRUE(panel->title().contains("2 个面"));
        EXPECT_EQ(d.revision(), rev);
        hide->click();
        for (auto* check : panel->findChildren<QCheckBox*>()) {
            ASSERT_TRUE(check->isEnabled());
            if (check->text() == "视为一体") check->click();
            else EXPECT_TRUE(check->isChecked());
        }
        auto* fit = button("Fit"); auto* rot = button("60");
        ASSERT_TRUE(fit && rot && button("45") && button("90"));
        EXPECT_LT(button("45")->geometry().right(), rot->geometry().left());
        EXPECT_LT(rot->geometry().right(), button("90")->geometry().left());
        const auto originalView = camera->grab().toImage();
        auto* shift = panel->findChild<QDoubleSpinBox*>("faceMapping0");
        auto* name = panel->findChild<QLineEdit*>("faceMaterialName");
        ASSERT_TRUE(shift && name);
        struct PaintObserver final : QObject {
            bool painted{};
            bool eventFilter(QObject*, QEvent* event) override {
                if (event->type() == QEvent::Paint) painted = true;
                return false;
            }
        } observer;
        QApplication::processEvents();
        camera->installEventFilter(&observer);
        shift->selectAll();
        QTest::keyClicks(shift, "17");
        EXPECT_TRUE(QTest::qWaitFor([&] { return observer.painted; }, 1500));
        EXPECT_NE(originalView, camera->grab().toImage());
        shift->setValue(0);
        EXPECT_EQ(originalView, camera->grab().toImage());
        name->setText("BRICK_OXIDE");
        EXPECT_NE(originalView, camera->grab().toImage());
        name->setText("GAMS_RELAY");
        EXPECT_EQ(originalView, camera->grab().toImage());
        fit->click();
        const auto fittedView = camera->grab().toImage();
        EXPECT_NE(originalView, fittedView);
        EXPECT_EQ(d.revision(), rev);
        EXPECT_EQ(d.document().originalBytes(), before);
        const auto screenshot = qEnvironmentVariable("GAMS_SURFACE_SCREENSHOT");
        if (!screenshot.isEmpty()) {
            QApplication::processEvents();
            EXPECT_TRUE(panel->grab().save(screenshot));
        }
        auto* buttons = panel->findChild<QDialogButtonBox*>();
        ASSERT_TRUE(buttons);
        scroll->ensureWidgetVisible(buttons);
        EXPECT_TRUE(scroll->viewport()->rect().contains(buttons->mapTo(scroll->viewport(), buttons->rect().center())));
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_EQ(fittedView, camera->grab().toImage());
        EXPECT_EQ(d.revision(), rev + 1);
        for (const auto& b : d.document().entities()[0].brushes)
            EXPECT_NEAR(b.faces[5].scale[1], 64./96., 1e-6);
        rot->click();
        EXPECT_NE(fittedView, camera->grab().toImage());
        auto* angle = panel->findChild<QDoubleSpinBox*>("faceMapping4");
        ASSERT_TRUE(angle);
        EXPECT_EQ(angle->value(), 60);
        button("45")->click();
        EXPECT_EQ(angle->value(), 105);
        button("90")->click();
        EXPECT_EQ(std::remainder(angle->value(), 360.), -165);
        button("重置")->click();
        EXPECT_EQ(angle->value(), 0);
        EXPECT_EQ(panel->findChild<QDoubleSpinBox*>("faceMapping3")->value(), 1);
        rot->click();
        visited = true;
        panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
        EXPECT_EQ(fittedView, camera->grab().toImage());
    }
    ASSERT_TRUE(visited);
    for (const auto& b : d.document().entities()[0].brushes) EXPECT_EQ(b.faces[5].rotation, 0);
    const auto fitted = d.document().originalBytes();
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(32));
    {
        for (auto* b : panel->findChildren<QPushButton*>()) if (b->text() == "替换…") {
            QTimer::singleShot(0, panel, [] {
                auto* replace = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(replace);
                auto close = qScopeGuard([&] { if (replace->isVisible()) replace->reject(); });
                auto* target = replace->findChild<QLineEdit*>("replaceTextureTo");
                ASSERT_TRUE(target);
                target->setText("BRICK_OXIDE");
                replace->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
            b->click();
            break;
        }
    }
    EXPECT_EQ(d.document().originalBytes().count("BRICK_OXIDE"), 12);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), fitted);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), before);
    ASSERT_TRUE(d.paintFace(0, 0, 5, "BRICK_OXIDE"));
    ASSERT_TRUE(d.paintFace(0, 1, 5, "GAMS_RELAY", FaceMapping{{7, -12}, {.25, 2}}));
    studio->refreshDraft();
    editor->frame();
    const auto originalPair = d.document().originalBytes();
    auto* active = editor->findChild<QLineEdit*>("activeMaterial");
    ASSERT_TRUE(active);
    active->setText("GRID");
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(-32));
    auto* palette = editor->findChild<QGroupBox*>("faceMappingPanel");
    ASSERT_TRUE(palette && palette->isVisible() && !palette->isWindow());
    EXPECT_FALSE(QApplication::activeModalWidget());
    auto* offset = palette->findChild<QDoubleSpinBox*>("faceMapping0");
    auto* texture = palette->findChild<QLineEdit*>("faceMaterialName");
    auto* footer = palette->findChild<QDialogButtonBox*>();
    ASSERT_TRUE(offset && texture && footer);
    EXPECT_EQ(texture->text(), "BRICK_OXIDE");
    const auto leftBefore = camera->grab().toImage();
    offset->setValue(47);
    texture->setText("{VENT_GRID");
    const auto leftPreview = camera->grab().toImage();
    EXPECT_NE(leftBefore, leftPreview);
    // Compare texels away from the UV arrows, which follow the current selection.
    const QRect leftPatch(pixel(-47,17) - QPoint(2,2), QSize(5,5));
    EXPECT_NE(leftBefore.copy(leftPatch), leftPreview.copy(leftPatch));
    const QRect rightPatch(pixel(32) - QPoint(4,4), QSize(9,9));
    EXPECT_EQ(leftBefore.copy(rightPatch), leftPreview.copy(rightPatch));
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(32));
    EXPECT_TRUE(palette->isVisible());
    EXPECT_EQ(texture->text(), "GAMS_RELAY");
    EXPECT_EQ(offset->value(), 7);
    EXPECT_EQ(leftPreview.copy(leftPatch), camera->grab().toImage().copy(leftPatch));
    EXPECT_EQ(d.document().originalBytes(), originalPair);
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(-32));
    EXPECT_EQ(offset->value(), 47);
    EXPECT_EQ(texture->text(), "{VENT_GRID");
    EXPECT_EQ(leftPreview, camera->grab().toImage());
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(32));
    offset->setValue(63);
    const auto bothPreviews = camera->grab().toImage();
    footer->button(QDialogButtonBox::Apply)->click();
    EXPECT_EQ(bothPreviews, camera->grab().toImage());
    EXPECT_EQ(d.document().entities()[0].brushes[1].faces[5].shift[0], 63);
    EXPECT_NE(d.document().entities()[0].brushes[0].faces[5].shift[0], 47);
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ControlModifier, pixel(32));
    EXPECT_FALSE(footer->button(QDialogButtonBox::Apply)->isEnabled());
    EXPECT_EQ(bothPreviews.copy(leftPatch), camera->grab().toImage().copy(leftPatch));
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(-32));
    EXPECT_EQ(offset->value(), 47);
    footer->button(QDialogButtonBox::Cancel)->click();
    EXPECT_EQ(texture->text(), "BRICK_OXIDE");
    EXPECT_NE(bothPreviews, camera->grab().toImage());
    editor->undo(false);
    EXPECT_EQ(originalPair, d.document().originalBytes());
    const auto pairRevision = d.revision();
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(-32));
    EXPECT_EQ(active->text(), "BRICK_OXIDE");
    EXPECT_EQ(d.revision(), pairRevision);
    QTest::mouseClick(camera, Qt::RightButton, {}, pixel(32));
    ASSERT_EQ(d.revision(), pairRevision + 1);
    const auto& target = d.document().entities()[0].brushes[1].faces[5];
    EXPECT_EQ(d.display(target.texture), "BRICK_OXIDE");
    EXPECT_EQ(target.shift[0], 7);
    EXPECT_EQ(target.shift[1], -12);
    EXPECT_EQ(target.scale[0], .25);
    EXPECT_EQ(target.scale[1], 2);
    EXPECT_EQ(d.document().originalBytes().count("BRICK_OXIDE"), 2);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), originalPair);
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(32));
    offset->setValue(81);
    texture->setText("{VENT_GRID");
    dock->hide();
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ShiftModifier, pixel(32));
    EXPECT_TRUE(dock->isVisible() && panel->isVisible());
    EXPECT_TRUE(panel->title().contains("6 个面"));
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(32));
    EXPECT_EQ(offset->value(), 81);
    EXPECT_EQ(texture->text(), "{VENT_GRID");
    const auto previewBeforeSwitch = camera->grab().toImage();
    const auto revisionBeforeSwitch = d.revision();
    tool->setCurrentIndex(6);
    EXPECT_FALSE(panel->isVisible());
    EXPECT_EQ(d.revision(), revisionBeforeSwitch + 1);
    EXPECT_EQ(d.display(d.document().entities()[0].brushes[1].faces[5].texture), "{VENT_GRID");
    EXPECT_EQ(d.document().entities()[0].brushes[1].faces[5].shift[0], 81);
    tool->setCurrentIndex(5);
    EXPECT_EQ(camera->grab().toImage(), previewBeforeSwitch);
    EXPECT_EQ(texture->text(), "{VENT_GRID");
    EXPECT_EQ(active->text(), "{VENT_GRID");
    auto* combo = qobject_cast<QComboBox*>(texture->parentWidget());
    ASSERT_TRUE(combo);
    EXPECT_EQ(combo->itemText(combo->currentIndex()), "{VENT_GRID");
    EXPECT_EQ(combo->itemText(0), "{VENT_GRID");
    int unused = combo->findText("CAUTION_STRIP");
    ASSERT_GE(unused, 0);
    for (const auto& used : {"{VENT_GRID", "GAMS_RELAY", "BRICK_OXIDE"}) {
        const int row = combo->findText(used);
        ASSERT_GE(row, 0);
        EXPECT_LT(row, unused);
        EXPECT_FALSE(combo->itemIcon(row).isNull());
    }
    // The face panel follows the restored face. The paint source remains available for the next click.
    editor->undo(false);
    EXPECT_TRUE(texture->isVisible());
    EXPECT_EQ(texture->text(), "GAMS_RELAY");
    EXPECT_EQ(combo->itemText(combo->currentIndex()), "GAMS_RELAY");
    EXPECT_EQ(active->text(), "{VENT_GRID");
    EXPECT_LT(combo->findText("{VENT_GRID"), combo->findText("CAUTION_STRIP"));
    EXPECT_EQ(d.document().originalBytes(), originalPair);
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(32));
    combo->setCurrentIndex(combo->findText("{VENT_GRID"));
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(-32));
    combo->setCurrentIndex(combo->findText("CAUTION_STRIP"));
    tool->setCurrentIndex(0);
    const auto& painted = d.document().entities()[0].brushes;
    EXPECT_EQ(d.display(painted[0].faces[5].texture), "CAUTION_STRIP");
    EXPECT_EQ(d.display(painted[1].faces[5].texture), "{VENT_GRID");
    tool->setCurrentIndex(5);
    EXPECT_EQ(texture->text(), "CAUTION_STRIP");
    EXPECT_EQ(combo->itemText(0), "CAUTION_STRIP");
    EXPECT_EQ(combo->itemText(1), "{VENT_GRID");
    const auto paintedRevision = d.revision();
    active->setText("{VENT_GRID");
    QTest::mouseClick(camera, Qt::RightButton, {}, pixel(32));
    EXPECT_EQ(d.revision(), paintedRevision);
    EXPECT_EQ(combo->itemText(0), "{VENT_GRID");
    EXPECT_EQ(combo->itemText(1), "CAUTION_STRIP");
    combo->setCurrentIndex(combo->findText("GAMS_RELAY"));
    combo->showPopup();
    EXPECT_EQ(combo->itemText(0), "GAMS_RELAY");
    combo->hidePopup();
    footer->button(QDialogButtonBox::Cancel)->click();
    // Follow a texture near the end of the list without staging a paint operation.
    {
        const QSignalBlocker followingFace(texture);
        combo->setCurrentIndex(combo->count() - 1);
    }
    const auto displayed = combo->currentText();
    combo->view()->setMaximumHeight(50);
    combo->showPopup();
    QApplication::processEvents();
    ASSERT_GT(combo->view()->verticalScrollBar()->maximum(), 0);
    EXPECT_EQ(combo->itemText(0), "{VENT_GRID");
    EXPECT_EQ(combo->itemText(1), "CAUTION_STRIP");
    EXPECT_EQ(combo->currentText(), displayed);
    EXPECT_EQ(combo->view()->indexAt(QPoint(5, 5)).row(), 0);
    const auto rowHeight = combo->view()->visualRect(combo->model()->index(0, 0)).height();
    EXPECT_GE(rowHeight, 22);
    EXPECT_LE(rowHeight, std::max(22, combo->fontMetrics().height()) + 6);
    EXPECT_EQ(combo->itemIcon(0).actualSize(combo->iconSize()), QSize(22, 22));
    combo->hidePopup();
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), originalPair);
    QTest::mouseClick(camera, Qt::LeftButton, {}, pixel(32));
    texture->clear();
    tool->setCurrentIndex(0);
    EXPECT_EQ(tool->currentIndex(), 5);
    EXPECT_EQ(d.document().originalBytes(), originalPair);
    footer->button(QDialogButtonBox::Cancel)->click();
    tool->setCurrentIndex(0);
    EXPECT_EQ(tool->currentIndex(), 0);
    EXPECT_EQ(d.document().originalBytes(), originalPair);
}
TEST(SurfaceProperties, ClassicProjectionKeepsTheViewCoordinatesOnTheFace) {
    BrushSurface target{};
    target.inward = {0, 0, -1};
    const QVector3D anchor{4, 12, 32};
    FaceMapping source{{14, -7}, {.5, 2}, 0, FaceAxes{{{1,0,0}, {0,.6,.8}}}};
    const auto result = projectTextureMapping(source, MapProjection::Classic, target, anchor);
    ASSERT_TRUE(result);
    const auto& classic = result.value();
    EXPECT_FALSE(classic.axes.has_value());
    MapFace stored{};
    stored.scale = classic.scale;
    stored.rotation = *classic.rotation;
    const auto uv = textureVectors(stored, target.inward);
    for (auto p : {anchor, QVector3D{15,-9,32}}) {
        EXPECT_NEAR(uv[0][0]*p.x() + uv[0][1]*p.y() + classic.shift[0], p.x()/.5 + 14, 1e-5);
        EXPECT_NEAR(uv[1][0]*p.x() + uv[1][1]*p.y() + classic.shift[1], (.6*p.y()+.8*p.z())/2 - 7, 1e-5);
    }
    source.axes = FaceAxes{{{0,0,1}, {1,0,0}}};
    EXPECT_FALSE(projectTextureMapping(source, MapProjection::Classic, target, anchor));
}
TEST(SurfaceProperties, MouseModesAndShortcutsPaintTheClickedBrush) {
    Window w;
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    QTemporaryDir dir;
    QFile file(dir.filePath("surface.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    file.close();
    ASSERT_TRUE(studio->openMap(file.fileName()));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-64,-32,0}, {0,32,8}, "SOURCE"));
    ASSERT_TRUE(draft.addBox({0,-32,0}, {64,32,8}, "TARGET"));
    const FaceAxes axes{{{0,1,0}, {-1,0,0}}};
    ASSERT_TRUE(draft.paintFace(0, 0, 5, "SOURCE", FaceMapping{{17,23}, {.5,2}, 0, axes}));
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(5);
    QApplication::processEvents();
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* mode = editor->findChild<QPushButton*>("facePaintMode");
    auto* active = editor->findChild<QLineEdit*>("activeMaterial");
    auto* panelName = editor->findChild<QLineEdit*>("faceMaterialName");
    ASSERT_TRUE(camera && mode && mode->isVisible() && mode->menu() && active && panelName);
    EditorCamera pose;
    pose.yaw = 45; pose.pitch = -25;
    pose.eye = QVector3D(0,0,4) - pose.forward()*240;
    auto click = [&](int x) {
        const auto ray = QVector3D(x,0,8) - pose.eye;
        const auto k = camera->width()*pose.focalRatio / QVector3D::dotProduct(ray,pose.forward());
        const QPoint at(qRound(camera->width()*.5 + k*QVector3D::dotProduct(ray,pose.right())),
                        qRound(camera->height()*.5 - k*QVector3D::dotProduct(ray,QVector3D::crossProduct(pose.right(),pose.forward()))));
        QTest::mouseClick(camera, Qt::LeftButton, {}, at);
    };
    QList<QAction*> actions;
    for (auto* action : mode->menu()->actions()) if (!action->isSeparator()) actions.append(action);
    ASSERT_EQ(actions.size(), 9);
    auto setMode = [&](int n) {
        QTest::keyClick(camera, Qt::Key(Qt::Key_F1+n-1), Qt::ShiftModifier);
        EXPECT_TRUE(actions[n-1]->isChecked()) << n;
        EXPECT_TRUE(mode->text().contains(actions[n-1]->text()));
    };
    const auto original = draft.document().originalBytes();
    setMode(1); click(-32);
    EXPECT_EQ(active->text(), "SOURCE");
    EXPECT_EQ(panelName->text(), "SOURCE");
    setMode(2); click(32);
    EXPECT_EQ(active->text(), "TARGET");
    EXPECT_EQ(panelName->text(), "SOURCE");
    setMode(3); click(-32);
    EXPECT_EQ(active->text(), "TARGET");
    setMode(2); click(-32);
    setMode(3); click(32);
    EXPECT_EQ(active->text(), "SOURCE");
    EXPECT_EQ(panelName->text(), "TARGET");
    EXPECT_EQ(draft.document().originalBytes(), original);
    auto target = [&]() { return draft.document().entities()[0].brushes[1].faces[5]; };
    const auto originalTarget = target();
    setMode(4); click(32);
    EXPECT_EQ(draft.display(target().texture), "SOURCE");
    EXPECT_EQ(target().shift, originalTarget.shift);
    EXPECT_EQ(target().axes, originalTarget.axes);
    setMode(5); click(32);
    EXPECT_EQ(target().shift[0], 17);
    EXPECT_EQ(target().scale[1], 2);
    EXPECT_EQ(target().axes, originalTarget.axes);
    setMode(6); click(32);
    EXPECT_EQ(target().axes, axes);
    setMode(7); click(32);
    EXPECT_EQ(draft.document().originalBytes().count("NULL"), 1);
    EXPECT_EQ(draft.display(target().texture), "NULL");
    editor->undo(false);
    const auto beforeNull = draft.document().originalBytes();
    setMode(8); click(32);
    EXPECT_EQ(draft.document().originalBytes().count("NULL"), 5);
    EXPECT_EQ(draft.display(target().texture), "SOURCE");
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), beforeNull);
    setMode(9); click(32);
    const auto viewAxes = target().axes;
    const auto down = QVector3D::crossProduct(pose.forward(), pose.right());
    for (int k = 0; k < 3; ++k) {
        EXPECT_NEAR(viewAxes[0][k], pose.right()[k], 1e-6);
        EXPECT_NEAR(viewAxes[1][k], down[k], 1e-6);
    }
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), beforeNull);
    actions.first()->trigger();
    EXPECT_EQ(mode->text(), "模式：提升+选择");
}

TEST(EditorMaterials, DockSelectionBrowserZoomMarkAndReplace) {
    Window window;
    window.show();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {32, 32, 32}, "GAMS_RELAY"));
    studio->refreshDraft();
    editor->setWads({sample("workshop.wad"), sample("alternate.wad")});
    auto* dock = editor->findChild<QDockWidget*>("mapTextureDock");
    auto* grid = editor->findChild<QListView*>("dockMaterialTiles");
    auto* active = editor->findChild<QLineEdit*>("activeMaterial");
    auto* browse = editor->findChild<QPushButton*>("browseMaterial");
    ASSERT_TRUE(dock && grid && active && browse);
    dock->show();
    dock->raise();
    QApplication::processEvents();
    auto findName = [](QListView* view, const QString& name) {
        auto* model = view->model();
        for (int row = 0; row < model->rowCount(); ++row)
            if (model->index(row,0).data().toString() == name) return model->index(row,0);
        return QModelIndex{};
    };
    const auto brick = findName(grid, "BRICK_OXIDE");
    ASSERT_TRUE(brick.isValid());
    grid->scrollTo(brick);
    const auto before = draft.document().originalBytes();
    QTest::mouseClick(grid->viewport(), Qt::LeftButton, {}, grid->visualRect(brick).center());
    EXPECT_EQ(active->text(), "BRICK_OXIDE");
    EXPECT_EQ(before, draft.document().originalBytes());
    const auto shot = qEnvironmentVariable("GAMS_DOCK_SCREENSHOT");
    if (!shot.isEmpty()) EXPECT_TRUE(dock->grab().save(shot));
    for (bool replace : {false, true}) {
        QTimer::singleShot(0,&window,[&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* list = dialog->findChild<QListView*>("materialTiles");
            auto* zoom = dialog->findChild<QComboBox*>("materialZoom");
            auto* button = dialog->findChild<QPushButton*>(replace ? "replaceMaterial" : "markMaterial");
            ASSERT_TRUE(list && zoom && button);
            const auto ix = findName(list, replace ? "BRICK_OXIDE" : "GAMS_RELAY");
            ASSERT_TRUE(ix.isValid());
            list->setCurrentIndex(ix);
            EXPECT_EQ(zoom->currentData().toInt(), replace ? 200 : 100);
            zoom->setCurrentIndex(2);
            const auto normal = list->visualRect(ix).width();
            zoom->setCurrentIndex(3);
            EXPECT_GT(list->visualRect(ix).width(), normal);
            ASSERT_TRUE(button->isEnabled());
            if (replace) QTimer::singleShot(0, &window, [] {
                auto* confirm = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(confirm);
                auto close = qScopeGuard([&] { if (confirm->isVisible()) confirm->reject(); });
                ASSERT_EQ(confirm->objectName(), "replaceTextureDialog");
                EXPECT_EQ(confirm->findChild<QLineEdit*>("replaceTextureFrom")->text(), "GAMS_RELAY");
                confirm->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
            button->click();
        });
        browse->click();
        if (!replace) {
            EXPECT_EQ(before, draft.document().originalBytes());
            auto* properties = editor->findChild<QPushButton*>("dockSurfaceProperties");
            ASSERT_TRUE(properties && properties->isEnabled());
            properties->click();
            auto* panel = editor->findChild<QGroupBox*>("faceMappingPanel");
            ASSERT_TRUE(panel && panel->isVisible());
            EXPECT_TRUE(panel->title().contains("6 个面"));
            panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
        }
    }
    EXPECT_EQ(draft.document().originalBytes().count("BRICK_OXIDE"), 6);
    editor->undo(false);
    EXPECT_EQ(before, draft.document().originalBytes());
}
TEST(SurfaceProperties, ReplaceDialogScopesPreviewScaleMarkAndHiddenObjects) {
    Window w;
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({0, 0, 0}, {32, 32, 32}, "WALL_A"));
    ASSERT_TRUE(d.addBox({64, 0, 0}, {96, 32, 32}, "WALL_B"));
    ASSERT_TRUE(d.addBox({128, 0, 0}, {160, 32, 32}, "WALL_C"));
    auto hidden = gams::fixtures::bindBrush(d, 0, 2, "func_wall");
    ASSERT_TRUE(hidden);
    auto other = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
    ASSERT_TRUE(other);
    studio->refreshDraft();
    editor->locateEntity(hidden.value().first, false);
    w.findChild<QAction*>("barHide")->trigger();
    editor->locateEntity(0, false);
    editor->findChild<QComboBox*>("editorTool")->setCurrentText("纹理应用模式");
    auto* panel = editor->findChild<QGroupBox*>("faceMappingPanel");
    auto* replace = panel->findChild<QPushButton*>("surfaceReplaceTexture");
    ASSERT_TRUE(replace && replace->isEnabled());
    auto run = [&](auto interact) {
        bool opened = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            opened = true;
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            interact(*dialog);
        });
        replace->click();
        QApplication::processEvents();
        EXPECT_TRUE(opened);
    };
    auto ok = [](QDialog& dlg) { dlg.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click(); };
    const auto original = d.document().originalBytes();
    auto* shift = panel->findChild<QDoubleSpinBox*>("faceMapping0");
    shift->setValue(13);
    run([](QDialog& dlg) { dlg.reject(); });
    EXPECT_EQ(shift->value(), 13);
    EXPECT_EQ(d.document().originalBytes(), original);
    const auto revision = d.revision();
    run([&](QDialog& dlg) {
        dlg.findChild<QRadioButton*>("replaceSelectedOnly")->setChecked(true);
        dlg.findChild<QRadioButton*>("replaceSubstring")->setChecked(true);
        dlg.findChild<QLineEdit*>("replaceTextureFrom")->setText("wall");
        auto* to = dlg.findChild<QLineEdit*>("replaceTextureTo");
        to->setText("123456789012345");
        ok(dlg);
        EXPECT_TRUE(dlg.isVisible());
        EXPECT_EQ(d.revision(), revision);
        to->setText("TRIM");
        dlg.findChild<QCheckBox*>("replaceRescale")->setChecked(true);
        dlg.findChild<QDoubleSpinBox*>("replaceScaleFactor")->setValue(2);
        ok(dlg);
    });
    EXPECT_EQ(d.revision(), revision + 1);
    EXPECT_EQ(d.document().originalBytes().count("TRIM_A"), 6);
    EXPECT_EQ(d.document().originalBytes().count("WALL_B"), 6);
    for (const auto& f : d.document().entities()[0].brushes[0].faces) {
        EXPECT_EQ(f.shift[0], 13);
        EXPECT_EQ(f.scale[0], 2);
    }
    run([&](QDialog& dlg) {
        dlg.findChild<QRadioButton*>("replaceContains")->setChecked(true);
        dlg.findChild<QLineEdit*>("replaceTextureFrom")->setText("WALL");
        dlg.findChild<QCheckBox*>("replaceMarkOnly")->setChecked(true);
        ok(dlg);
    });
    EXPECT_EQ(editor->selectedEntity(), other.value().first);
    EXPECT_EQ(d.revision(), revision + 1);
    run([&](QDialog& dlg) {
        dlg.findChild<QRadioButton*>("replaceContains")->setChecked(true);
        dlg.findChild<QLineEdit*>("replaceTextureFrom")->setText("WALL");
        dlg.findChild<QLineEdit*>("replaceTextureTo")->setText("ROCK");
        dlg.findChild<QCheckBox*>("replaceIncludeHidden")->setChecked(true);
        ok(dlg);
    });
    EXPECT_EQ(d.document().originalBytes().count("ROCK"), 12);
    editor->undo(false);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), original);
}

TEST(EditorMaterials, PickFilterCancelPaintOneFaceOrPaintTheWholeBrush) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48, -48, 0}, {48, 48, 96}, "GAMS_RELAY"));
    ASSERT_TRUE(d.paintFace(0, 0, 3, "GAMS_RELAY", FaceMapping{{7, -12}, {0.25, 2}}));
    studio->refreshDraft();
    editor->frame();
    editor->setWads({sample("workshop.wad"), sample("alternate.wad")});
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* material = editor->findChild<QLineEdit*>("activeMaterial");
    auto* open = editor->findChild<QPushButton*>("browseMaterial");
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    ASSERT_EQ(editor->selectedEntity(), 0);
    const auto before = d.document().originalBytes();
    auto revision = d.revision();

    enum Mode { Cancel, Pick, Whole };
    auto choose = [&](Mode mode, QString name) {
        w.activateWindow();
        camera->setFocus();
        QApplication::processEvents();
        bool visited = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dlg);
            auto release = qScopeGuard([&] {
                if (dlg->isVisible())
                    dlg->reject();
            });
            visited = true;
            auto* list = dlg->findChild<QListView*>("materialTiles");
            auto* search = dlg->findChild<QLineEdit*>("materialSearch");
            auto* used = dlg->findChild<QCheckBox*>("usedMaterialsOnly");
            auto* apply = dlg->findChild<QPushButton*>("applyBrushMaterial");
            ASSERT_TRUE(list && search && used && apply);
            auto* model = list->model();
            ASSERT_EQ(model->rowCount(), 4);
            auto* pack = dlg->findChild<QTabBar*>("materialPack");
            ASSERT_TRUE(pack);
            pack->setCurrentIndex(2);
            EXPECT_EQ(model->rowCount(), 1);
            EXPECT_FALSE(apply->isEnabled());
            pack->setCurrentIndex(0);
            used->setChecked(true);
            EXPECT_EQ(model->rowCount(), mode == Whole ? 2 : 1);
            used->setChecked(false);
            search->setText("not_in_this_pack");
            EXPECT_EQ(model->rowCount(), 0);
            EXPECT_FALSE(apply->isEnabled());
            search->setText(name.toLower());
            ASSERT_EQ(model->rowCount(), 1);
            EXPECT_EQ(list->currentIndex().data().toString(), name);
            EXPECT_TRUE(dlg->findChild<QLabel*>("materialDetails")->text().contains("workshop.wad"));
            const auto shot = qEnvironmentVariable("GAMS_MATERIAL_SCREENSHOT");
            if (mode == Cancel && !shot.isEmpty()) {
                search->clear();
                QApplication::processEvents();
                EXPECT_TRUE(dlg->grab().save(shot));
            }
            if (mode == Cancel)
                dlg->reject();
            else if (mode == Pick)
                QTest::keyClick(search, Qt::Key_Return);
            else
                apply->click();
        });
        if (mode == Cancel)
            QTest::keyClick(camera, Qt::Key_T, Qt::ShiftModifier);
        else
            open->click();
        ASSERT_TRUE(visited);
    };
    choose(Cancel, "BRICK_OXIDE");
    EXPECT_EQ(d.revision(), revision);
    EXPECT_EQ(material->text(), "GRID");
    choose(Pick, "BRICK_OXIDE");
    EXPECT_EQ(material->text(), "BRICK_OXIDE");
    EXPECT_EQ(d.revision(), revision);
    EXPECT_FALSE(open->icon().isNull());
    const auto center = camera->rect().center();
    QTest::mouseClick(camera, Qt::LeftButton, {}, center);
    EXPECT_EQ(material->text(), "GAMS_RELAY");
    EXPECT_EQ(d.document().originalBytes(), before);
    EXPECT_EQ(d.revision(), revision);
    material->setText("BRICK_OXIDE");
    QTest::mousePress(camera, Qt::RightButton, {}, center);
    QTest::mouseMove(camera, center + QPoint(30, 12));
    QTest::mouseRelease(camera, Qt::RightButton, {}, center + QPoint(30, 12));
    EXPECT_EQ(d.revision(), revision);
    editor->frame();
    QTest::mouseClick(camera, Qt::RightButton, {}, center);
    ASSERT_EQ(d.revision(), ++revision);
    const auto selectedBytes = d.document().originalBytes();
    EXPECT_EQ(selectedBytes.count("BRICK_OXIDE"), 1);
    choose(Whole, "CAUTION_STRIP");
    ASSERT_EQ(d.revision(), ++revision);
    auto expected = selectedBytes;
    expected.replace("BRICK_OXIDE", "CAUTION_STRIP").replace("GAMS_RELAY", "CAUTION_STRIP");
    EXPECT_EQ(d.document().originalBytes(), expected);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), selectedBytes);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), before);
    editor->setWads({});
    const auto fallback = open->icon().pixmap(32, 32).toImage();
    ASSERT_FALSE(fallback.isNull());
    EXPECT_EQ(fallback.pixelColor(0, 0), QColor(Qt::magenta));
    EXPECT_EQ(fallback.pixelColor(31, 0), QColor(Qt::black));
}
} // namespace
} // namespace gams
