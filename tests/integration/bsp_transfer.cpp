#include "apps/desktop/bsp_transfer.h"
#include "apps/desktop/brush_clipboard.h"
#include "apps/desktop/bsp_assets.h"
#include "apps/desktop/bsp_page.h"
#include "apps/desktop/bsp_view.h"
#include "apps/desktop/entity_graph_save.h"
#include "apps/desktop/map_import.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/user_preferences.h"
#include "apps/desktop/viewport_layout.h"
#include "apps/desktop/window.h"
#include "core/map_core/map_copy.h"
#include "core/wad_core/archive.h"
#include "tests/fixtures/synthetic.h"
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QElapsedTimer>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenuBar>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QScopeGuard>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTabBar>
#include <QTest>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <bit>
#include <cstdio>
#include <gtest/gtest.h>

using namespace gams;
namespace {
QByteArray points() {
    return fixture::bspWithEntities(R"({"classname" "worldspawn"}
{"classname" "info_target" "origin" "10.125 20 30" "targetname" "lamp" "comment" "房间" "tag" "a" "tag" "b"}
{"classname" "light" "origin" "42.125 20 30" "target" "lamp" "_light" "255 240 190 200"}
{"classname" "info_target" "origin" "broken"})");
}
bool writeInput(const QString& path, const QByteArray& data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}
QByteArray tileWad(QColor color, int size = 16) {
    QImage tile(size, size, QImage::Format_ARGB32);
    tile.fill(color);
    for (int i = 0; i < size; ++i) {
        tile.setPixelColor(i, 0, Qt::black);
        tile.setPixelColor(0, i, Qt::black);
    }
    return wad::fromImage(tile, "GRID").value();
}
QByteArray embeddedTile(QByteArray data, const QByteArray& wadBytes) {
    const auto entries = wad::directory(wadBytes);
    const auto& tile = entries.value().first();
    QByteArray lump(8, 0);
    fixture::put(lump, 0, 1);
    fixture::put(lump, 4, 8);
    lump += wadBytes.mid(tile.offset, tile.diskSize);
    fixture::put(data, 20, int(data.size()));
    fixture::put(data, 24, int(lump.size()));
    return data + lump;
}
QByteArray boxBsp() {
    using fixture::put;
    QByteArray data = fixture::bspWithEntities(R"({"classname" "worldspawn"}
{"classname" "func_door" "model" "*1" "targetname" "exit"}
{"classname" "info_target" "origin" "72 12 48" "target" "exit"})");
    auto replace = [&](int id, const QByteArray& lump) {
        put(data, 4 + 8 * id, int(data.size()));
        put(data, 8 + 8 * id, int(lump.size()));
        data += lump;
    };
    QByteArray planes(120, 0), vertices(96, 0), faces(120, 0), edges(100, 0), surfedges(96, 0), tex(240, 0);
    auto fp = [](float value) { return std::bit_cast<quint32>(value); };
    for (int v = 0; v < 8; ++v)
        for (int axis = 0; axis < 3; ++axis)
            put(vertices, 12 * v + 4 * axis, fp((v & (1 << axis)) ? 64 : 0));
    for (int i = 0; i < 6; ++i) {
        const int axis = i / 2, u = (axis + 1) % 3, v = (axis + 2) % 3;
        put(planes, i * 20 + 4 * axis, fp(1));
        put(planes, i * 20 + 12, fp((i % 2) * 64));
        put(tex, i * 40 + 4 * u, fp(1));
        put(tex, i * 40 + 16 + 4 * v, fp(1));
        put(faces, i * 20, quint16(i));
        put(faces, i * 20 + 2, quint16(1 - i % 2));
        put(faces, i * 20 + 4, 4 * i);
        put(faces, i * 20 + 8, qint16(4));
        put(faces, i * 20 + 10, qint16(i));
        put(faces, i * 20 + 16, -1);
        const int a = (i % 2) << axis;
        const int ids[] = {a, a + (1 << u), a + (1 << u) + (1 << v), a + (1 << v)};
        for (int j = 0; j < 4; ++j) {
            const int edge = 4 * i + j + 1;
            put(edges, 4 * edge, quint16(ids[j]));
            put(edges, 4 * edge + 2, quint16(ids[(j + 1) % 4]));
            put(surfedges, 4 * (edge - 1), edge);
        }
    }
    QByteArray models(128, 0);
    put(models, 52, 1);
    put(models, 64 + 60, 6);
    replace(1, planes);
    replace(3, vertices);
    replace(6, tex);
    replace(7, faces);
    replace(12, edges);
    replace(13, surfedges);
    replace(14, models);
    return data;
}
} // namespace

QByteArray hullBox(bool trigger, bool valid = true) {
    using fixture::put;
    auto bytes = boxBsp();
    auto replace = [&](int id, const QByteArray& lump) {
        put(bytes, 4 + 8 * id, int(bytes.size()));
        put(bytes, 8 + 8 * id, int(lump.size()));
        bytes += lump;
    };
    QByteArray records = trigger ? R"({"classname" "worldspawn"}
        {"classname" "trigger_multiple" "target" "healingdoor" "zhlt_invisible" "1" "model" "*1"}
        {"classname" "info_target" "targetname" "healingdoor" "origin" "120 24 80"})"
                                 : R"({"classname" "worldspawn"}
        {"classname" "func_door" "angles" "90 0 0" "speed" "150" "model" "*1"})";
    records.append(char(0));
    replace(0, records);
    QByteArray nodes(6 * 24, 0);
    for (int i = 0; i < 6; ++i) {
        put(nodes, 24 * i, i);
        const auto next = qint16(i == 5 ? -1 : i + 1);
        put(nodes, 24 * i + 4, qint16(i % 2 ? -2 : next));
        put(nodes, 24 * i + 6, qint16(i % 2 ? next : -2));
    }
    replace(5, nodes);
    const int model = qFromLittleEndian<int>(bytes.constData() + 4 + 8 * 14) + 64;
    for (int i = 0; i < 3; ++i)
        put(bytes, model + 12 + 4 * i, std::bit_cast<quint32>(64.f));
    put(bytes, model + 36, valid ? 0 : -2);
    put(bytes, model + 60, trigger ? 0 : 5);
    return bytes;
}

TEST(BspTransfer, MissingDoorFaceAndInvisibleTriggerUseHullNotEstimatedBounds) {
    QTemporaryDir dir;
    const auto path = dir.filePath("cell.bsp");
    for (bool trigger : {false, true}) {
        for (bool valid : {false, true}) {
            ASSERT_TRUE(writeInput(path, hullBox(trigger, valid)));
            auto loaded = BspSource::read(path);
            ASSERT_TRUE(loaded) << loaded.error().message.toStdString();
            const auto& s = loaded.value();
            const auto records = s.graph["records"].toArray();
            auto fragment = bspSelection(records, {1}, &s.scene, &s.cells);
            if (!valid) {
                EXPECT_FALSE(fragment);
                EXPECT_TRUE(s.cells.isEmpty());
                continue;
            }
            ASSERT_TRUE(fragment) << fragment.error().message.toStdString();
            EXPECT_FALSE(fragment.value().contains("\"*1\""));
            ASSERT_EQ(s.cells.value(1).size(), 1);
            ASSERT_EQ(s.cells.value(1).first().faces.size(), 6);
            EXPECT_TRUE(fragment.value().contains(trigger ? "AAATRIGGER" : "NULL"));
            auto clip = BrushClipboard::readAssembly(fragment.value());
            ASSERT_TRUE(clip);
            auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
            MapDraft target(doc.value());
            ASSERT_TRUE(clip.value().pasteSeries(target, {}));
            const auto scene = BrushScene::build(target);
            ASSERT_EQ(scene.brushes.size(), 1);
            EXPECT_EQ(scene.brushes.first().low, QVector3D());
            EXPECT_EQ(scene.brushes.first().high, QVector3D(64, 64, 64));
            const auto id = target.entityIdAt(1);
            if (trigger) {
                EXPECT_EQ(target.firstValue(id, "target"), "healingdoor");
                EXPECT_EQ(target.firstValue(id, "zhlt_invisible"), "1");
            } else
                EXPECT_EQ(target.firstValue(id, "angles"), "90 0 0");
            EXPECT_TRUE(target.undo());
        }
    }
}

TEST(BspTransfer, SplitTriggerKeepsBothVolumesAndTheGapInOneEntity) {
    using fixture::put;
    auto bytes = hullBox(true);
    auto planes = bytes.mid(qFromLittleEndian<int>(bytes.constData() + 12), 120);
    auto nodes = bytes.mid(qFromLittleEndian<int>(bytes.constData() + 44), 144);
    planes.append(QByteArray(40, 0));
    nodes.append(QByteArray(48, 0));
    // Exclude the middle slab 16 < x < 48 from the solid leaf.
    put(nodes, 5 * 24 + 6, qint16(6));
    for (int i : {6, 7}) {
        put(planes, 20 * i, std::bit_cast<quint32>(1.f));
        put(planes, 20 * i + 12, std::bit_cast<quint32>(i == 6 ? 16.f : 48.f));
        put(nodes, 24 * i, i);
        put(nodes, 24 * i + 4, qint16(i == 6 ? 7 : -1));
        put(nodes, 24 * i + 6, qint16(i == 6 ? -1 : -2));
    }
    put(bytes, 12, int(bytes.size()));
    put(bytes, 16, int(planes.size()));
    bytes += planes;
    put(bytes, 44, int(bytes.size()));
    put(bytes, 48, int(nodes.size()));
    bytes += nodes;
    QTemporaryDir dir;
    const auto path = dir.filePath("split.bsp");
    ASSERT_TRUE(writeInput(path, bytes));
    auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded) << loaded.error().message.toStdString();
    const auto& s = loaded.value();
    ASSERT_EQ(s.cells.value(1).size(), 2);
    auto fragment = bspSelection(s.graph["records"].toArray(), {1}, &s.scene, &s.cells);
    ASSERT_TRUE(fragment) << fragment.error().message.toStdString();
    auto clip = BrushClipboard::readAssembly(fragment.value());
    ASSERT_TRUE(clip);
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    MapDraft target(doc.value());
    ASSERT_TRUE(clip.value().pasteSeries(target, {}));
    const auto scene = BrushScene::build(target);
    ASSERT_EQ(scene.brushes.size(), 2);
    EXPECT_EQ(scene.brushes[0].entity, scene.brushes[1].entity);
    EXPECT_EQ(std::max(scene.brushes[0].low.x(), scene.brushes[1].low.x()), 48);
    EXPECT_EQ(std::min(scene.brushes[0].high.x(), scene.brushes[1].high.x()), 16);
    EXPECT_TRUE(target.undo());
    EXPECT_TRUE(BrushScene::build(target).brushes.isEmpty());
}

TEST(BspTransfer, HullClipsRedundantPlanesAndRejectsUnboundedCells) {
    QList<BrushPolygon> planes;
    for (int i = 0; i < 3; ++i) {
        QVector3D n;
        n[i] = 1;
        planes.append({n, 0, {}});
        planes.append({-n, -32, {}});
    }
    const auto diagonal = QVector3D(1, 1, 0).normalized();
    planes.append({diagonal, -16, {}});
    planes.append({-diagonal, -40 * diagonal.x(), {}});
    QVector3D low, high;
    ASSERT_TRUE(meshBspCell(planes, low, high));
    EXPECT_EQ(planes.size(), 7);
    EXPECT_EQ(low, QVector3D());
    EXPECT_EQ(high, QVector3D(32, 32, 32));
    planes.removeAt(5);
    EXPECT_FALSE(meshBspCell(planes, low, high));
}

TEST(BspWorkspace, VulkanInvisibleTriggerCanBePickedHiddenAndLocated) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("trigger.bsp");
    ASSERT_TRUE(writeInput(path, hullBox(true)));
    MapWorkspace host;
    host.resize(1300, 800);
    host.show();
    host.activateWindow();
    auto opened = host.openBsp(path);
    ASSERT_TRUE(opened);
    auto* page = opened.value();
    auto* view = page->perspective;
    ASSERT_TRUE(QTest::qWaitFor(
        [&] { return view->property("vulkanFrame").toBool() && view->labelRect(1).isValid(); }));
    auto* list = page->findChild<QDockWidget*>("bspEntitiesDock")->findChild<QListWidget*>("entityList");
    EXPECT_TRUE(list->item(1)->text().contains("healingdoor"));
    QTest::mouseClick(view, Qt::LeftButton, {}, view->labelRect(1).center());
    EXPECT_EQ(list->currentRow(), 1);
    ASSERT_EQ(view->targetLinks().visible.size(),1);
    EXPECT_EQ(view->targetLinks().visible.first().kind,TargetLine::Outgoing);
    EXPECT_FLOAT_EQ(view->targetLinks().visible.first().from.x(),64.f);
    QTest::mouseDClick(view, Qt::LeftButton, {}, view->labelRect(1).center());
    QApplication::processEvents();
    const auto& cam = view->currentCamera();
    EXPECT_LT(QVector3D::crossProduct(QVector3D(32, 32, 32) - cam.eye, cam.forward()).length(), .01f);
    if (const auto shot = qEnvironmentVariable("GAMS_TRIGGER_SCREENSHOT"); !shot.isEmpty())
        EXPECT_TRUE(host.grab().save(shot));
    auto* visibility = page->findChild<QCheckBox*>("bspTriggers");
    ASSERT_TRUE(visibility);
    auto shown = view->grab().toImage();
    visibility->click();
    EXPECT_TRUE(view->targetLinks().visible.isEmpty());
    EXPECT_NE(view->grab().toImage(), shown);
    EXPECT_TRUE(view->labelRect(1).isEmpty());
    visibility->click();
    EXPECT_EQ(view->targetLinks().visible.size(),1);
    page->findChild<QCheckBox*>("bspLabels")->click();
    list->setCurrentRow(0);
    QApplication::processEvents();
    QTest::mouseClick(view, Qt::LeftButton, {}, view->rect().center());
    EXPECT_EQ(list->currentRow(), 1);
}

TEST(BspWorkspace, VulkanGameCompilerFgdAndExplicitModelsUseConfiguredRoots) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    auto root = dir.filePath("mod");
    ASSERT_TRUE(QDir().mkpath(root + "/models") && QDir().mkpath(root + "/sprites"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                            root + "/models/fan.mdl"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/sdk_signal.spr"),
                            root + "/sprites/icon.spr"));
    const auto game = dir.filePath("game.fgd"), compiler = dir.filePath("zhlt.fgd");
    ASSERT_TRUE(writeInput(
        game,
        R"fgd(@PointClass studio("models/fan.mdl") = qa_model [ scale(string) : "Model size" : "1" ])fgd"));
    ASSERT_TRUE(writeInput(compiler, R"fgd(@PointClass iconsprite("sprites/icon.spr") = qa_compiler [])fgd"));
    auto prefs = userPreferences::store();
    QVariantMap saved;
    for (const auto& key : {"editor/game/fgds", "editor/game/resources", "family", "toolDir"})
        saved.insert(key, prefs.value(key));
    auto restore = qScopeGuard([&] {
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) {
            if (it.value().isValid())
                prefs.setValue(it.key(), it.value());
            else
                prefs.remove(it.key());
        }
    });
    prefs.setValue("editor/game/fgds", QStringList{game});
    prefs.setValue("editor/game/resources", QVariantMap{{"modDir", root}});
    prefs.setValue("family", int(Family::ZHLT));
    prefs.setValue("toolDir", dir.path());
    const auto path = dir.filePath("assets.bsp");
    ASSERT_TRUE(writeInput(path, fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "qa_model" "origin" "0 0 32" "scale" "0.5"}
        {"classname" "qa_compiler" "origin" "70 -5 32"}
        {"classname" "custom_mdl" "origin" "32 96 32" "model" "models/fan.mdl"}
        {"classname" "custom_spr" "origin" "-20 56 32" "model" "sprites/icon.spr"}
        {"classname" "missing" "origin" "-40 96 32" "model" "models/missing.mdl"}
        {"classname" "invalid" "origin" "60 -35 32" "model" "../mod/models/fan.mdl"})")));
    MapWorkspace host;
    host.resize(1320, 800);
    host.show();
    auto opened = host.openBsp(path);
    ASSERT_TRUE(opened);
    auto* page = opened.value();
    auto* view = page->perspective;
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->assets() && view->property("vulkanFrame").toBool(); }));
    const auto& assets = *view->assets();
    EXPECT_TRUE(assets.paths.contains(game));
    EXPECT_TRUE(assets.paths.contains(compiler));
    EXPECT_EQ(assets.mdlCount, 2);
    EXPECT_EQ(assets.spriteCount, 1);
    const auto& models = assets.models;
    ASSERT_TRUE(models.get(1) && models.get(3) && models.marker(2) && models.sprite(4));
    EXPECT_FLOAT_EQ(models.get(1)->scale, .5f);
    EXPECT_EQ(models.get(1)->mesh, models.get(3)->mesh);
    EXPECT_FALSE(models.sprite(2));
    EXPECT_FALSE(models.sprite(4)->editorIcon);
    EXPECT_FALSE(models.get(5));
    EXPECT_FALSE(models.get(6));
    EXPECT_EQ(view->currentCamera().models, &models);
    auto* panel = page->findChild<QDockWidget*>("bspEntitiesDock");
    panel->findChild<QListWidget*>("entityList")->setCurrentRow(1);
    auto* counts = page->findChild<QLabel*>("bspAssetStatus");
    auto* position = page->findChild<QLabel*>("bspCameraStatus");
    ASSERT_TRUE(counts && position);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return counts->width() >= counts->sizeHint().width() && position->width() >= position->sizeHint().width()
               && !view->labelRect(1).isEmpty();
    }));
    EXPECT_TRUE(counts->text().contains("SPR 1"));
    const auto shot = view->grab().toImage();
    ASSERT_FALSE(shot.isNull());
    if (const auto file = qEnvironmentVariable("GAMS_ASSET_SCREENSHOT"); !file.isEmpty())
        EXPECT_TRUE(host.grab().save(file));
    auto* properties = panel->findChild<QTableWidget*>("entityProperties");
    auto fields = properties->findItems("scale", Qt::MatchExactly);
    ASSERT_FALSE(fields.isEmpty());
    QTextDocument hint;
    hint.setHtml(fields.first()->toolTip());
    EXPECT_TRUE(hint.toPlainText().contains("Model size")) << fields.first()->toolTip().toStdString();
}

TEST(BspTransfer, ClosedDoorBecomesRealMapBrushWithPointAndNoLocalModelNumber) {
    QTemporaryDir dir;
    const auto path = dir.filePath("door.bsp");
    ASSERT_TRUE(writeInput(path, boxBsp()));
    const auto source = BspSource::read(path);
    ASSERT_TRUE(source) << source.error().message.toStdString();
    auto scene = source.value().scene;
    ASSERT_EQ(scene.brushes.size(), 1);
    const auto records = source.value().graph["records"].toArray();
    const auto raw = bspSelection(records, {1, 2}, &scene);
    ASSERT_TRUE(raw) << raw.error().message.toStdString();
    EXPECT_FALSE(raw.value().contains("*1"));
    auto clip = BrushClipboard::readAssembly(raw.value());
    ASSERT_TRUE(clip);
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft target(doc.value());
    const auto paste = clip.value().pasteSeries(target, {1, {32, 0, 0}});
    ASSERT_TRUE(paste) << paste.error().message.toStdString();
    ASSERT_EQ(target.document().entities().size(), 3);
    const auto placed = BrushScene::build(target);
    ASSERT_EQ(placed.brushes.size(), 1);
    EXPECT_EQ(placed.brushes.first().low, QVector3D(32, 0, 0));
    EXPECT_EQ(placed.brushes.first().high, QVector3D(96, 64, 64));
    EXPECT_EQ(target.firstValue(target.entityIdAt(1), "classname"), "func_door");
    EXPECT_EQ(target.firstValue(target.entityIdAt(2), "target"), "exit");
    EXPECT_TRUE(target.undo());
    EXPECT_EQ(target.document().originalBytes(), doc.value().originalBytes());
    const auto duplicate = scene.brushes.first().faces.first();
    scene.brushes.first().faces.append(duplicate);
    EXPECT_FALSE(bspSelection(records, {1}, &scene));
    scene.brushes.first().faces.removeLast();
    scene.brushes.first().faces.removeLast();
    EXPECT_FALSE(bspSelection(records, {1, 2}, &scene));
    EXPECT_FALSE(bspSelection(records, {1}, nullptr));
}

TEST(BspTransfer, DamagedFilesAndInvalidGroupsFailWithoutPublishingPartialFragments) {
    QTemporaryDir dir;
    const auto path = dir.filePath("damaged.bsp");
    for (auto data :
         {points().chopped(1), QByteArray("bad"),
          fixture::bspWithEntities(R"({"classname" "worldspawn"}{"classname" "func_door" "model" "*7"})")}) {
        ASSERT_TRUE(writeInput(path, data));
        EXPECT_FALSE(BspSource::read(path));
        EXPECT_FALSE(readEditorMap(path, {}));
    }
    ASSERT_TRUE(writeInput(path, points()));
    const auto src = BspSource::read(path);
    ASSERT_TRUE(src);
    const auto records = src.value().graph["records"].toArray();
    EXPECT_FALSE(bspSelection(records, {0, 1}, nullptr));
    EXPECT_FALSE(bspSelection(records, {1, 3}, nullptr));
    EXPECT_TRUE(bspSelection(records, {1}, nullptr));
}

TEST(BspTransfer, CompiledSyntheticRoomEntitiesSurviveSaveAndReopen) {
    const QString path = QString(GAMS_SOURCE_DIR) + "/tests/fixtures/compiled/room.bsp";
    const auto source = BspSource::read(path);
    ASSERT_TRUE(source);
    const auto& scene = source.value().scene;
    ASSERT_EQ(scene.brushes.size(), 1);
    EXPECT_EQ(scene.brushes.first().faces.size(), 16);
    ASSERT_EQ(scene.points.size(), 2);
    const auto raw = bspSelection(source.value().graph["records"].toArray(), {1, 2}, &scene);
    ASSERT_TRUE(raw);
    const auto clip = BrushClipboard::readAssembly(raw.value());
    ASSERT_TRUE(clip);
    QTemporaryDir dir;
    const auto target = dir.filePath("empty.map");
    const QByteArray original = "{\n\"classname\" \"worldspawn\"\n\"message\" \"destination\"\n}\n";
    ASSERT_TRUE(writeInput(target, original));
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(target));
    auto& draft = *studio.activeDraft();
    ASSERT_TRUE(clip.value().pasteSeries(draft, {}));
    const auto output = dir.filePath("merged.map");
    auto saved = PendingMapCopy::prepare(draft, draft.revision(), output);
    ASSERT_TRUE(saved);
    ASSERT_TRUE(saved.value()->publish(draft));
    ASSERT_TRUE(studio.openMap(output));
    const auto& merged = *studio.draft();
    ASSERT_EQ(merged.document().entities().size(), 3);
    EXPECT_EQ(merged.firstValue(merged.entityIdAt(0), "message"), "destination");
    EXPECT_EQ(merged.firstValue(merged.entityIdAt(1), "classname"), "info_player_start");
    EXPECT_EQ(merged.firstValue(merged.entityIdAt(1), "origin"), "0 0 48");
    EXPECT_EQ(merged.firstValue(merged.entityIdAt(2), "_light"), "255 240 210 250");
    EXPECT_EQ(MapDocument::read(target).value().originalBytes(), original);
}

TEST(BspTransfer, OpenSearchCopyAndBothPasteCommandsPreserveDraftAndSource) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses the isolated clipboard";
    QTemporaryDir dir;
    const auto path = dir.filePath("source.BSP");
    ASSERT_TRUE(writeInput(path, points()));
    Window window;
    window.show();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-16, -16, -16}, {16, 16, 0}, "GRID"));
    studio->refreshDraft();
    const auto id = draft.documentId();
    const auto before = draft.document().originalBytes();
    const auto count = draft.document().entities().size();
    const bool native = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
    QTimer::singleShot(0, &window, [&] {
        auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(picker);
        EXPECT_TRUE(picker->nameFilters().first().contains("*.bsp"));
        picker->selectFile(path);
        static_cast<QDialog*>(picker)->accept();
    });
    window.findChild<QAction*>("openEditorMap")->trigger();
    auto* browser = window.findChild<QDialog*>("bspBrowser");
    ASSERT_TRUE(browser);
    EXPECT_EQ(studio->activeDraft()->documentId(), id);
    EXPECT_EQ(draft.document().originalBytes(), before);
    auto* list = browser->findChild<QListWidget*>("entityList");
    browser->findChild<QLineEdit*>("bspSearch")->setText("房间");
    EXPECT_EQ(list->currentRow(), 1);
    browser->findChild<QLineEdit*>("bspSearch")->setText("lamp");
    EXPECT_TRUE(list->item(0)->isHidden());
    list->setCurrentRow(1);
    list->item(2)->setSelected(true);
    browser->activateWindow();
    list->setFocus();
    QApplication::processEvents();
    QTest::keyClick(list, Qt::Key_C, Qt::ControlModifier);
    const auto* mime = QApplication::clipboard()->mimeData();
    ASSERT_TRUE(mime && mime->hasFormat(bspEntitiesMime));
    const auto raw = mime->data(bspEntitiesMime);
    EXPECT_TRUE(raw.contains("房间"));
    EXPECT_TRUE(raw.contains("\"tag\" \"a\"\n\"tag\" \"b\""));
    browser->findChild<QLineEdit*>("bspSearch")->clear();
    list->setCurrentRow(0);
    browser->findChild<QPushButton*>("copyBspEntities")->click();
    EXPECT_EQ(QApplication::clipboard()->mimeData()->data(bspEntitiesMime), raw);
    browser->close();
    window.activateWindow();
    QApplication::processEvents();
    auto* special = window.findChild<QAction*>("specialPaste");
    ASSERT_TRUE(special && special->isEnabled());
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] {
            if (dialog->isVisible())
                dialog->reject();
        });
        EXPECT_EQ(dialog->findChild<QDoubleSpinBox*>("pasteOffsetX")->value(), 0);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        EXPECT_FALSE(dialog->isVisible());
    });
    special->trigger();
    ASSERT_EQ(draft.document().entities().size(), count + 2);
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(count), "origin"), "10.125 20 30");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(count + 1), "target"), "lamp");
    ASSERT_TRUE(draft.undo());
    studio->refreshDraft();
    EXPECT_EQ(draft.document().originalBytes(), before);
    auto* top = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    window.findChild<QAction*>("pasteBrush")->trigger();
    ASSERT_EQ(draft.document().entities().size(), count + 2);
    auto placed = BrushScene::build(draft);
    ASSERT_EQ(placed.points.size(), 2);
    EXPECT_EQ(placed.points[1].position - placed.points[0].position, QVector3D(32, 0, 0));
    EXPECT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_EQ(readBspBytes(path).value(), points());
}

TEST(BspTransfer, RepeatedWadAcrossMaps) {
    if (!qEnvironmentVariableIsSet("GAMS_WAD_QA")) GTEST_SKIP();
    QTemporaryDir dir;
    const auto path=dir.filePath("shared.wad");
    ASSERT_TRUE(writeInput(path,tileWad(Qt::green,512)));
    QList<BspTextures> maps;
    for (int i=0;i<64;++i) {
        BspTextures map;
        map.sizes.insert("GRID",{512,512});
        QElapsedTimer t;
        t.start();
        ASSERT_TRUE(map.loadWads({path},false).isEmpty());
        const auto ns=t.nsecsElapsed();
        const auto image=map.images.value("GRID");
        ASSERT_FALSE(image.isNull());
        if (i) {
            ASSERT_EQ(image,maps.constFirst().images.value("GRID"));
            EXPECT_EQ(image.cacheKey(),maps.constFirst().images.value("GRID").cacheKey());
        }
        qInfo("wad %d %lld %lld",i,ns,image.cacheKey());
        maps.append(map);
    }
    const auto output=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!output.isEmpty()) EXPECT_TRUE(maps.first().images.value("GRID").save(output+"/green.png"));
    maps[1].images["GRID"].fill(Qt::black);
    EXPECT_NE(maps[1].images.value("GRID"),maps[0].images.value("GRID"));
    ASSERT_TRUE(writeInput(path,tileWad(Qt::blue,512)));
    ASSERT_TRUE(maps.last().loadWads({path},true).isEmpty());
    EXPECT_NE(maps.last().images.value("GRID"),maps[0].images.value("GRID"));
    if (!output.isEmpty()) EXPECT_TRUE(maps.last().images.value("GRID").save(output+"/blue.png"));
}

TEST(BspTransfer, EmbeddedAndExternalTexturePriorityAndMissingResources) {
    QTemporaryDir dir;
    ASSERT_TRUE(QDir(dir.path()).mkdir("maps"));
    const auto path = dir.filePath("maps/level.bsp");
    const auto a = dir.filePath("a.wad"), b = dir.filePath("b.wad");
    const auto wrong = dir.filePath("wrong.wad"), bad = dir.filePath("bad.wad");
    ASSERT_TRUE(writeInput(a, tileWad(Qt::green)));
    ASSERT_TRUE(writeInput(b, tileWad(Qt::blue)));
    ASSERT_TRUE(writeInput(wrong, tileWad(Qt::cyan, 32)));
    ASSERT_TRUE(writeInput(bad, "broken"));
    const auto bytes = fixture::bspWithEntities(R"({"classname" "worldspawn" "wad" "D:\other\a.wad;b.wad;"})");
    ASSERT_TRUE(writeInput(path, bytes));
    const auto source = BspSource::read(path);
    ASSERT_TRUE(source);
    auto textures = source.value().textures;
    EXPECT_TRUE(textures.images.isEmpty());
    EXPECT_EQ(textures.findWads(path, {}), QStringList({a, b}));
    EXPECT_FALSE(textures.loadWads({bad, wrong}, true).isEmpty());
    EXPECT_TRUE(textures.images.isEmpty());
    auto reversed = source.value().textures;
    reversed.loadWads({b, a}, false);
    EXPECT_EQ(reversed.archives.value("GRID"), b);
    EXPECT_EQ(reversed.images.value("GRID").pixelColor(4, 4), QColor(Qt::blue));
    textures.loadWads(textures.findWads(path, {}), false);
    ASSERT_EQ(textures.images.size(), 1);
    EXPECT_EQ(textures.images.value("GRID").pixelColor(4, 4), QColor(Qt::green));
    EXPECT_EQ(textures.archives.value("GRID"), a);
    EXPECT_TRUE(textures.loadWads({b}, true).isEmpty());
    EXPECT_EQ(textures.images.value("GRID").pixelColor(4, 4), QColor(Qt::blue));
    EXPECT_EQ(readBspBytes(path).value(), bytes);

    ASSERT_TRUE(writeInput(path, embeddedTile(bytes, tileWad(Qt::red))));
    const auto embedded = BspSource::read(path);
    ASSERT_TRUE(embedded);
    textures = embedded.value().textures;
    ASSERT_EQ(textures.images.size(), 1);
    EXPECT_TRUE(textures.findWads(path, {}).isEmpty());
    textures.loadWads({a}, true);
    EXPECT_EQ(textures.images.value("GRID").pixelColor(4, 4), QColor(Qt::red));
    EXPECT_EQ(textures.images.value("GRID").pixelColor(0, 0), QColor(Qt::black));
    EXPECT_TRUE(textures.archives.isEmpty());
}

TEST(BspTransfer, BrowserLoadsWadInBackgroundAndShowsFilteredPreview) {
    QTemporaryDir dir;
    const auto path = dir.filePath("demo.bsp");
    ASSERT_TRUE(writeInput(path, boxBsp()));
    ASSERT_TRUE(writeInput(dir.filePath("local.wad"), tileWad(Qt::green)));
    QWidget parent;
    const auto opened = EntityBrowser::openBsp(&parent, path);
    ASSERT_TRUE(opened);
    auto* browser = opened.value();
    auto* browse = browser->findChild<QPushButton*>("bspBrowseTextures");
    auto* view = static_cast<BspView*>(browser->findChild<QWidget*>("bspView"));
    ASSERT_TRUE(browse && view);
    ASSERT_TRUE(QTest::qWaitFor([&] { return browse->isEnabled(); }));
    EXPECT_EQ(view->materials().images.size(), 1);
    EXPECT_TRUE(browse->text().contains("1 / 1"));
    bool visited = false;
    QTimer::singleShot(0, browser, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { dialog->reject(); });
        auto* list = dialog->findChild<QListWidget*>("bspTextureNames");
        auto* preview = dialog->findChild<QLabel*>("bspTexturePreview");
        auto* filter = dialog->findChild<QLineEdit*>();
        ASSERT_TRUE(list && preview && filter);
        ASSERT_EQ(list->count(), 1);
        EXPECT_FALSE(preview->pixmap().isNull());
        filter->setText("not_here");
        EXPECT_TRUE(list->item(0)->isHidden());
        filter->setText("grid");
        EXPECT_FALSE(list->item(0)->isHidden());
        EXPECT_FALSE(preview->pixmap().isNull());
        visited = true;
    });
    browse->click();
    EXPECT_TRUE(visited);
    const auto replacement = dir.filePath("replacement.wad");
    ASSERT_TRUE(writeInput(replacement, tileWad(Qt::blue)));
    const bool native = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
    QTimer::singleShot(0, browser, [&] {
        auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(picker);
        picker->selectFile(replacement);
        static_cast<QDialog*>(picker)->accept();
    });
    browser->findChild<QPushButton*>("bspLoadWad")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return browse->isEnabled(); }));
    EXPECT_EQ(view->materials().archives.value("GRID"), replacement);
    EXPECT_EQ(view->materials().images.value("GRID").pixelColor(4, 4), QColor(Qt::blue));
}

TEST(BspTransfer, VulkanFreeFlightStartsAtSpawnMovesTurnsAndStopsOnFocusLoss) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("flying.bsp");
    const auto source = fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "info_player_start" "origin" "16 32 48"})");
    ASSERT_TRUE(writeInput(path, embeddedTile(source, tileWad(Qt::green))));
    QWidget parent;
    const auto opened = EntityBrowser::openBsp(&parent, path);
    ASSERT_TRUE(opened);
    auto* browser = opened.value();
    auto* view = static_cast<BspView*>(browser->findChild<QWidget*>("bspView"));
    auto* fly = browser->findChild<QPushButton*>("bspFreeFlight");
    browser->activateWindow();
    fly->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->hasFocus() && view->property("vulkanFrame").toBool(); }));
    ASSERT_TRUE(view->flying());
    const auto start = view->currentCamera().eye;
    EXPECT_EQ(start, QVector3D(16, 32, 64));
    QTest::keyPress(view, Qt::Key_W);
    ASSERT_TRUE(QTest::qWaitFor([&] { return (view->currentCamera().eye - start).length() > 1; }));
    QTest::keyRelease(view, Qt::Key_W);
    EXPECT_GT(QVector3D::dotProduct(view->currentCamera().eye - start, view->currentCamera().forward()), 0);
    QTest::keyPress(view, Qt::Key_E);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->currentCamera().eye.z() > start.z(); }));
    browser->findChild<QLineEdit*>("bspSearch")->setFocus();
    QApplication::processEvents();
    const auto stopped = view->currentCamera().eye;
    QTest::qWait(60);
    EXPECT_EQ(view->currentCamera().eye, stopped);
    const auto yaw = view->currentCamera().yaw;
    const auto center = view->rect().center();
    QTest::mousePress(view, Qt::RightButton, {}, center);
    QMouseEvent move(QEvent::MouseMove, QPointF(center + QPoint(40, 0)),
                     QPointF(view->mapToGlobal(center + QPoint(40, 0))), Qt::NoButton, Qt::RightButton,
                     Qt::NoModifier);
    QApplication::sendEvent(view, &move);
    QTest::mouseRelease(view, Qt::RightButton, {}, center);
    EXPECT_NE(view->currentCamera().yaw, yaw);
    EXPECT_EQ(view->currentCamera().eye, stopped);
    QTest::keyClick(view, Qt::Key_Escape);
    EXPECT_TRUE(browser->isVisible());
    EXPECT_FALSE(view->flying());
    EXPECT_TRUE(view->property("vulkanFrame").toBool());
    EXPECT_FALSE(browser->findChild<QPushButton*>("bspPerspective"));
}

TEST(BspTransfer, VulkanTextureToggleChangesVisiblePixelsAndRestoresImage) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("textured.bsp");
    ASSERT_TRUE(writeInput(path, embeddedTile(boxBsp(), tileWad(Qt::green))));
    QWidget parent;
    const auto opened = EntityBrowser::openBsp(&parent, path);
    ASSERT_TRUE(opened);
    auto* browser = opened.value();
    auto* view = browser->findChild<QWidget*>("bspView");
    auto* toggle = browser->findChild<QCheckBox*>("bspTextured");
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool(); }));
    const auto textured = view->grab().toImage();
    int green = 0;
    for (int y = 0; y < textured.height(); ++y)
        for (int x = 0; x < textured.width(); ++x) {
            const auto c = textured.pixelColor(x, y);
            if (c.green() > 100 && c.red() < 10 && c.blue() < 10)
                ++green;
        }
    EXPECT_GT(green, 100);
    toggle->click();
    EXPECT_NE(view->grab().toImage(), textured);
    toggle->click();
    EXPECT_EQ(view->grab().toImage(), textured);
    if (const auto file = qEnvironmentVariable("GAMS_TEXTURE_SCREENSHOT"); !file.isEmpty())
        EXPECT_TRUE(browser->grab().save(file));
}

TEST(BspTransfer, VulkanFlightInsideCompiledRoomUpdatesAfterExternalWadArrives) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("room.bsp");
    ASSERT_TRUE(QFile::copy(QString(GAMS_SOURCE_DIR) + "/tests/fixtures/compiled/room.bsp", path));
    ASSERT_TRUE(writeInput(dir.filePath("grid.wad"), tileWad(QColor(46, 176, 220))));
    QWidget parent;
    const auto opened = EntityBrowser::openBsp(&parent, path);
    ASSERT_TRUE(opened);
    auto* browser = opened.value();
    auto* view = static_cast<BspView*>(browser->findChild<QWidget*>("bspView"));
    browser->findChild<QPushButton*>("bspFreeFlight")->click();
    ASSERT_TRUE(view->flying());
    EXPECT_EQ(view->currentCamera().eye, QVector3D(0, 0, 64));
    ASSERT_TRUE(QTest::qWaitFor(
        [&] { return view->property("vulkanFrame").toBool() && view->materials().images.contains("GRID"); }));
    const auto room = view->grab().toImage();
    int tiles = 0;
    for (int y = 0; y < room.height(); ++y)
        for (int x = 0; x < room.width(); ++x) {
            const auto color = room.pixelColor(x, y);
            if (color.blue() > 70 && color.blue() > 3 * color.red() && color.green() > 2 * color.red())
                ++tiles;
        }
    EXPECT_GT(tiles, room.width() * room.height() / 4);
    if (const auto file = qEnvironmentVariable("GAMS_BSP_ROOM_SCREENSHOT"); !file.isEmpty())
        EXPECT_TRUE(browser->grab().save(file));
}

void inspectBspEntity(QWidget* target, QPoint point, bool fromReport, bool world = false) {
    QObject callbacks;
    bool activated = false;
    QTimer::singleShot(0, &callbacks, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        ASSERT_TRUE(menu);
        const auto close = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
        ASSERT_EQ(menu->objectName(), "bspEntityMenu");
        auto* inspect = menu->findChild<QAction*>("bspEntityProperties");
        ASSERT_TRUE(inspect && inspect->isEnabled());
        EXPECT_EQ(menu->findChild<QAction*>("bspOpenEntityGraph") == nullptr, world);
        EXPECT_EQ(menu->findChild<QAction*>("bspSaveKit") == nullptr, world);
        EXPECT_EQ(menu->findChild<QAction*>("bspCopySelected") == nullptr, world);
        EXPECT_EQ(menu->findChild<QAction*>("bspCopyChain") == nullptr, world);
        menu->setActiveAction(inspect);
        const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!fromReport && !shots.isEmpty()) EXPECT_TRUE(menu->grab().save(shots + "/properties-menu.png"));
        QTest::keyClick(menu, Qt::Key_Return);
        activated = true;
    });
    if (fromReport) {
        QContextMenuEvent event(QContextMenuEvent::Mouse, point, target->mapToGlobal(point));
        QApplication::sendEvent(target, &event);
    } else {
        QTest::mouseClick(target, Qt::RightButton, {}, point);
    }
    ASSERT_TRUE(activated);
    QApplication::processEvents();
}

TEST(BspWorkspace, VulkanRightClickPropertiesRevealsReportAndKeepsOtherSelections) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("properties.bsp");
    const auto bytes = fixture::bspWithEntities(R"({"classname" "worldspawn" "skyname" "desert"}
        {"classname" "trigger_relay" "origin" "-96 96 32" "targetname" "button" "target" "relay"}
        {"classname" "multi_manager" "origin" "0 0 48" "targetname" "relay" "lamp" "1" "lamp" "2.50"
          "message" "一号通道 <test> 0001 01234567890123456789012345678901234567890123456789"}
        {"classname" "light" "origin" "80 -80 32" "targetname" "lamp" "_light" "255 240 190 200"})");
    ASSERT_TRUE(writeInput(path,bytes));
    const auto source = BspSource::read(path);
    ASSERT_TRUE(source);
    BspPage page(path,source.value(),{},nullptr,dir.path());
    page.resize(1180,760);
    page.show();
    page.activateWindow();
    auto* view = page.perspective;
    auto* report = page.findChild<QDockWidget*>("bspEntitiesDock");
    auto* list = page.findChild<QListWidget*>("entityList");
    auto* details = page.findChild<QPushButton*>("bspDetails");
    auto* props = page.findChild<QTableWidget*>("entityProperties");
    auto* title = page.findChild<QLabel*>("bspPropertyTitle");
    auto* value = page.findChild<QPlainTextEdit*>("bspPropertyValue");
    auto* fold = page.findChild<QToolButton*>("bspFoldReport");
    auto* toggle = page.findChild<QAction*>("bspToggleReport");
    ASSERT_TRUE(report && list && details && props && title && value && fold && toggle);
    const int listWidth = report->width();
    list->setCurrentRow(1);
    list->item(2)->setSelected(true);
    fold->click();
    toggle->setChecked(false);
    ASSERT_FALSE(report->isVisible());
    ASSERT_TRUE(view->locate(2));
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool() && view->labelRect(2).isValid(); }));
    const auto camera = view->currentCamera();
    inspectBspEntity(view,view->labelRect(2).center(),false);
    EXPECT_EQ(view->currentCamera().eye,camera.eye);
    EXPECT_EQ(view->currentCamera().yaw,camera.yaw);
    EXPECT_TRUE(toggle->isChecked() && !fold->isChecked() && details->isChecked());
    EXPECT_TRUE(props->isVisible() && !list->isVisible());
    EXPECT_GT(report->width(),listWidth);
    EXPECT_EQ(list->currentRow(),2);
    EXPECT_EQ(list->selectedItems().size(),2);
    EXPECT_TRUE(title->text().contains("#2") && title->text().contains("multi_manager"));
    EXPECT_EQ(props->editTriggers(),QAbstractItemView::NoEditTriggers);
    EXPECT_TRUE(value->isReadOnly());
    ASSERT_EQ(props->rowCount(),6);
    EXPECT_EQ(value->toPlainText(),"multi_manager");
    EXPECT_EQ(props->item(3,0)->text(),"lamp");
    EXPECT_EQ(props->item(4,0)->text(),"lamp");
    EXPECT_EQ(props->item(4,1)->text(),"2.50");
    EXPECT_FALSE(props->item(4,1)->flags().testFlag(Qt::ItemIsEditable));
    props->setCurrentCell(5,1);
    EXPECT_EQ(value->toPlainText(),"一号通道 <test> 0001 01234567890123456789012345678901234567890123456789");
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(report->grab().save(shots + "/properties-value.png"));
    props->setCurrentCell(2,0);
    auto* links = page.findChild<QListWidget*>("entityLinks");
    ASSERT_TRUE(links && links->count()==1);
    if (!shots.isEmpty()) EXPECT_TRUE(report->grab().save(shots + "/properties-panel.png"));
    view->picked(3,false);
    EXPECT_EQ(value->toPlainText(),"light");
    details->click();
    EXPECT_EQ(report->width(),listWidth);
    auto* search = page.findChild<QLineEdit*>("bspSearch");
    search->setText("relay");
    inspectBspEntity(list->viewport(),list->visualItemRect(list->item(1)).center(),true);
    EXPECT_EQ(search->text(),"relay");
    EXPECT_EQ(value->toPlainText(),"trigger_relay");
    EXPECT_TRUE(details->isChecked());
    search->setText("no_entities_match_here");
    EXPECT_TRUE(value->toPlainText().isEmpty());
    EXPECT_EQ(props->rowCount(),0);
    details->click();
    search->clear();
    inspectBspEntity(list->viewport(),list->visualItemRect(list->item(0)).center(),true,true);
    EXPECT_EQ(value->toPlainText(),"worldspawn");
    EXPECT_EQ(props->item(1,1)->text(),"desert");
    EXPECT_EQ(readBspBytes(path).value(),bytes);
}

TEST(BspWorkspace, StandaloneRightClickPropertiesRestoresCollapsedColumn) {
    QTemporaryDir dir;
    const auto path = dir.filePath("column.bsp");
    ASSERT_TRUE(writeInput(path,points()));
    QWidget host;
    const auto opened = EntityBrowser::openBsp(&host,path);
    ASSERT_TRUE(opened);
    auto* browser = opened.value();
    auto* split = browser->findChild<QSplitter*>();
    auto* list = browser->findChild<QListWidget*>("entityList");
    auto* value = browser->findChild<QPlainTextEdit*>("bspPropertyValue");
    ASSERT_TRUE(split && list && value);
    QApplication::processEvents();
    split->setSizes({250,650,0});
    ASSERT_EQ(split->sizes().last(),0);
    inspectBspEntity(list->viewport(),list->visualItemRect(list->item(2)).center(),true);
    EXPECT_GT(split->sizes().last(),0);
    EXPECT_EQ(value->toPlainText(),"light");
    browser->findChild<QTableWidget*>("entityProperties")->setCurrentCell(3,1);
    EXPECT_EQ(value->toPlainText(),"255 240 190 200");
    if (QGuiApplication::platformName() == "offscreen") {
        value->setFocus();
        value->selectAll();
        QTest::keyClick(value,Qt::Key_C,Qt::ControlModifier);
        EXPECT_EQ(QApplication::clipboard()->text(),value->toPlainText());
    }
    browser->close();
}

TEST(BspWorkspace, VulkanRightClickSavesSelectionChainAndIsolatedEntityWithoutGraph) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("direct.bsp");
    const auto bytes = fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "trigger_relay" "origin" "-96 96 32" "targetname" "button" "target" "relay"}
        {"classname" "multi_manager" "origin" "0 0 48" "targetname" "relay" "lamp" "1" "lamp#2" "2"}
        {"classname" "light" "origin" "80 -80 32" "targetname" "lamp" "target" "reset"}
        {"classname" "trigger_relay" "origin" "40 -40 136" "targetname" "reset" "target" "lamp"}
        {"classname" "info_target" "origin" "24 32 -48" "targetname" "alone"})");
    ASSERT_TRUE(writeInput(path, bytes));
    const auto source = BspSource::read(path);
    ASSERT_TRUE(source);
    BspPage page(path, source.value(), {}, nullptr, dir.path());
    page.resize(1240, 800);
    page.show();
    page.activateWindow();
    auto* view = page.perspective;
    auto* list = page.findChild<QListWidget*>("entityList");
    auto* search = page.findChild<QLineEdit*>("bspSearch");
    ASSERT_TRUE(list && search);
    search->setText("multi_manager");
    ASSERT_TRUE(list->item(1)->isHidden());
    ASSERT_TRUE(view->locate(2));
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool() && view->labelRect(2).isValid(); }));
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    auto save = [&](QWidget* widget, QPoint point, const QString& name, int selected, int scopes) {
        QObject callbacks;
        bool finished = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu);
            auto dismiss = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
            ASSERT_EQ(menu->objectName(), "bspEntityMenu");
            auto* chain = menu->findChild<QAction*>("bspCopyChain");
            ASSERT_TRUE(chain && chain->isEnabled());
            if (name == "Chain" && !shots.isEmpty()) {
                menu->setActiveAction(chain);
                EXPECT_TRUE(menu->grab().save(shots + "/copy-chain.png"));
            }
            auto* action = menu->findChild<QAction*>("bspSaveKit");
            ASSERT_TRUE(action && action->isEnabled());
            menu->setActiveAction(action);
            if (name == "Chain" && !shots.isEmpty()) EXPECT_TRUE(menu->grab().save(shots + "/menu.png"));
            QTimer::singleShot(0, &callbacks, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(dialog);
                auto cancel = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
                ASSERT_EQ(dialog->objectName(), "graphSaveKitDialog");
                EXPECT_FALSE(page.findChild<QDialog*>("bspEntityGraphDialog"));
                auto* scope = dialog->findChild<QComboBox*>("graphKitScope");
                auto* confirm = dialog->findChild<QPushButton*>("graphKitConfirm");
                auto* input = dialog->findChild<QLineEdit*>("graphKitName");
                ASSERT_TRUE(scope && confirm && input);
                ASSERT_EQ(scope->count(), scopes);
                EXPECT_TRUE(scope->currentText().contains(QString::number(selected)));
                input->setText(name);
                if (name == "Chain") {
                    scope->setCurrentIndex(2);
                    EXPECT_EQ(dialog->findChild<QListWidget*>("graphKitMembers")->count(), 4);
                    if (!shots.isEmpty()) EXPECT_TRUE(dialog->grab().save(shots + "/chain.png"));
                }
                ASSERT_TRUE(confirm->isEnabled());
                confirm->click();
                finished = !dialog->isVisible();
            });
            QTest::keyClick(menu, Qt::Key_Return);
        });
        QTest::mouseClick(widget, Qt::RightButton, {}, point);
        if (widget != view && !finished) {
            QContextMenuEvent context(QContextMenuEvent::Mouse, point, widget->mapToGlobal(point));
            QApplication::sendEvent(widget, &context);
        }
        EXPECT_TRUE(finished);
    };
    const auto eye = view->currentCamera().eye;
    const auto yaw = view->currentCamera().yaw;
    save(view, view->labelRect(2).center(), "Chain", 1, 3);
    EXPECT_EQ(view->currentCamera().eye, eye);
    EXPECT_EQ(view->currentCamera().yaw, yaw);
    EXPECT_EQ(search->text(), "multi_manager");
    const auto library = entityKitLibrary(dir.path());
    const auto chain = library.storedShape("Chain");
    ASSERT_TRUE(chain);
    EXPECT_EQ(chain.value().bytes.count("\"classname\""), 5);
    EXPECT_TRUE(chain.value().bytes.contains("\"lamp#2\" \"2\""));
    EXPECT_FALSE(chain.value().bytes.contains("alone"));
    search->clear();
    list->setCurrentRow(2);
    list->item(3)->setSelected(true);
    view->repaint();
    save(view, view->rect().center(), "Group", 2, 2);
    EXPECT_EQ(list->selectedItems().size(), 2);
    const auto group = library.storedShape("Group");
    ASSERT_TRUE(group);
    EXPECT_EQ(group.value().bytes.count("\"classname\""), 3);
    EXPECT_TRUE(group.value().bytes.contains("multi_manager"));
    EXPECT_TRUE(group.value().bytes.contains("\"light\""));
    save(list->viewport(), list->visualItemRect(list->item(2)).center(), "ReportGroup", 2, 2);
    const auto report = library.storedShape("ReportGroup");
    ASSERT_TRUE(report);
    EXPECT_EQ(report.value().bytes, group.value().bytes);
    save(list->viewport(), list->visualItemRect(list->item(5)).center(), "Single", 1, 1);
    const auto single = library.storedShape("Single");
    ASSERT_TRUE(single);
    EXPECT_EQ(single.value().bytes.count("\"classname\""), 2);
    EXPECT_TRUE(single.value().bytes.contains("alone"));
    EXPECT_EQ(readBspBytes(path).value(), bytes);
}

TEST(BspWorkspace, VulkanBspGraphSavesMixedChainAndSelectionWithoutAnOpenMap) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("chain.bsp");
    // A recovered trigger, a repeated output and a cycle. Leave gaps in the row
    // numbers so an incorrect layout remapping cannot pass by coincidence.
    auto bytes = hullBox(true);
    QByteArray lump = R"({"classname" "worldspawn"}
        {"classname" "trigger_multiple" "model" "*1" "target" "relay"}
        {"classname" "info_target" "origin" "10 20 30" "targetname" "unused"}
        {"classname" "multi_manager" "origin" "120 24 48" "targetname" "relay" "lamp" "1" "lamp#2" "2"}
        {"classname" "light" "origin" "190 52 108" "targetname" "lamp" "target" "reset"}
        {"classname" "trigger_relay" "origin" "208 36 28" "targetname" "reset" "target" "lamp"})";
    lump.append(char(0));
    fixture::put(bytes, 4, int(bytes.size()));
    fixture::put(bytes, 8, int(lump.size()));
    bytes += lump;
    ASSERT_TRUE(writeInput(path, bytes));
    auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded);
    BspPage page(path, loaded.value(), {}, nullptr, dir.path());
    page.resize(1150, 760);
    page.show();
    page.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&page));
    auto* list = page.findChild<QListWidget*>("entityList");
    auto* open = page.findChild<QAction*>("bspEntityGraph");
    ASSERT_TRUE(list && open);
    list->setCurrentRow(1);
    const auto library = entityKitLibrary(dir.path());
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    bool saved = false, shortcut = false;
    QTimer::singleShot(0, &page, [&] {
        auto* graph = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(graph);
        auto close = qScopeGuard([&] { graph->reject(); });
        auto* save = graph->findChild<QPushButton*>("graphSaveKit");
        auto* board = graph->findChild<QWidget*>("graphBoard");
        ASSERT_TRUE(board && save && save->isEnabled());
        if (!shots.isEmpty()) EXPECT_TRUE(graph->grab().save(shots + "/bsp-save.png"));
        QTimer::singleShot(0, graph, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog && dialog != graph);
            auto cancel = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* scope = dialog->findChild<QComboBox*>("graphKitScope");
            auto* members = dialog->findChild<QListWidget*>("graphKitMembers");
            auto* confirm = dialog->findChild<QPushButton*>("graphKitConfirm");
            auto* name = dialog->findChild<QLineEdit*>("graphKitName");
            auto* usage = dialog->findChild<QLineEdit*>("graphKitDescription");
            auto* preview = dialog->findChild<QWidget*>("kitPreview");
            ASSERT_TRUE(scope && members && confirm && name && usage && preview);
            ASSERT_EQ(scope->count(), 3);
            EXPECT_FALSE(confirm->isEnabled());
            EXPECT_EQ(scope->currentIndex(), 0);
            EXPECT_EQ(members->count(), 2);
            EXPECT_FALSE(members->item(1)->flags().testFlag(Qt::ItemIsEnabled));
            scope->setCurrentIndex(1);
            EXPECT_EQ(members->count(), 2);
            EXPECT_TRUE(members->item(1)->flags().testFlag(Qt::ItemIsEnabled));
            scope->setCurrentIndex(2);
            ASSERT_EQ(members->count(), 4);
            EXPECT_TRUE(members->item(1)->text().startsWith("#3"));
            EXPECT_TRUE(members->item(3)->text().startsWith("#5"));
            name->setText("Relay");
            usage->setText("触发灯光与复位");
            ASSERT_TRUE(confirm->isEnabled());
            const auto image = dialog->grab();
            EXPECT_EQ(preview->property("renderer").toString(), "Vulkan");
            if (!shots.isEmpty()) EXPECT_TRUE(image.save(shots + "/bsp-chain.png"));
            confirm->click();
            saved = !dialog->isVisible();
        });
        save->click();
        ASSERT_TRUE(saved);
        auto* center = board->findChild<QAbstractButton*>("graphCenter");
        auto* out = board->findChild<QAbstractButton*>("graphOut");
        ASSERT_TRUE(center && out && out->isVisible());
        ASSERT_TRUE(QTest::qWaitFor([&] { return graph->isActiveWindow(); }));
        QTest::mouseClick(center, Qt::LeftButton, Qt::ControlModifier);
        QTest::mouseClick(out, Qt::LeftButton, Qt::ControlModifier);
        board->setFocus();
        QTimer::singleShot(150, graph, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog && dialog != graph);
            auto cancel = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* scope = dialog->findChild<QComboBox*>("graphKitScope");
            auto* name = dialog->findChild<QLineEdit*>("graphKitName");
            auto* confirm = dialog->findChild<QPushButton*>("graphKitConfirm");
            ASSERT_TRUE(scope && name && confirm);
            EXPECT_TRUE(scope->currentText().contains("2"));
            name->setText("Relay");
            confirm->click();
            ASSERT_TRUE(dialog->isVisible()); // Duplicate name cannot replace the whole chain.
            name->setText("Partial");
            confirm->click();
            shortcut = !dialog->isVisible();
        });
        QTest::keyClick(board, Qt::Key_S, Qt::ControlModifier | Qt::ShiftModifier);
        EXPECT_TRUE(QTest::qWaitFor([&] { return shortcut; }, 1000));
    });
    open->trigger();
    ASSERT_TRUE(saved && shortcut);
    EXPECT_EQ(readBspBytes(path).value(), bytes);
    EXPECT_EQ(list->currentRow(), 1);
    ASSERT_EQ(library.savedNames().size(), 2);
    const auto part = library.storedShape("Partial");
    ASSERT_TRUE(part);
    EXPECT_EQ(part.value().bytes.count("\"classname\""), 3);
    EXPECT_FALSE(part.value().bytes.contains("\"light\""));
    const auto whole = library.storedShape("Relay");
    ASSERT_TRUE(whole);
    const auto& kit = whole.value();
    EXPECT_FALSE(kit.bytes.contains("unused"));
    EXPECT_FALSE(kit.bytes.contains("\"*1\""));
    EXPECT_EQ(kit.bytes.count("\"classname\""), 5);
    EXPECT_EQ(kitDescription(kit.kitMetadata), "触发灯光与复位");
    const auto prefs = kitGraphLayout(kit.kitMetadata, {11, 21, 31, 41});
    EXPECT_EQ(prefs.focus, 11);
    EXPECT_TRUE(prefs.layout.positions.contains("a/21"));
    MapDraft map(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    const auto prepared = prepareKit(map.document(), {EntityKit::Saved, "demo"}, kit.bytes);
    ASSERT_TRUE(prepared);
    ASSERT_TRUE(prepared.value().clip.pasteSeries(map, {}));
    ASSERT_EQ(map.document().entities().size(), 5);
    EXPECT_EQ(map.document().entities().at(1).brushes.size(), 1);
    EXPECT_EQ(map.firstValue(map.entityIdAt(1), "target"), "demo_relay");
    EXPECT_EQ(map.firstValue(map.entityIdAt(2), "demo_lamp#2"), "2");
    EXPECT_EQ(map.firstValue(map.entityIdAt(3), "targetname"), "demo_lamp");
    EXPECT_EQ(map.firstValue(map.entityIdAt(4), "target"), "demo_lamp");
    EXPECT_TRUE(map.undo());
}

TEST(BspWorkspace, BspGraphSaveRejectsInvalidChainAndContextSavesOnlyValidCardWithoutClipboard) {
    if (QGuiApplication::platformName() != "offscreen") GTEST_SKIP() << "Uses the isolated clipboard";
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("incomplete.bsp");
    const auto original = hullBox(true, false);
    ASSERT_TRUE(writeInput(path, original));
    const auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded);
    BspPage page(path, loaded.value(), {}, nullptr, dir.path());
    page.show();
    page.findChild<QListWidget*>("entityList")->setCurrentRow(2);
    QApplication::clipboard()->setText("unchanged");
    bool checked = false;
    QTimer::singleShot(0, &page, [&] {
        auto* graph = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(graph);
        auto close = qScopeGuard([&] { graph->reject(); });
        QTimer::singleShot(0, graph, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog && dialog != graph);
            auto cancel = qScopeGuard([&] { dialog->reject(); });
            auto* scope = dialog->findChild<QComboBox*>("graphKitScope");
            auto* confirm = dialog->findChild<QPushButton*>("graphKitConfirm");
            auto* error = dialog->findChild<QLabel*>("graphKitError");
            ASSERT_TRUE(scope && confirm && error);
            dialog->findChild<QLineEdit*>("graphKitName")->setText("Invalid");
            EXPECT_TRUE(confirm->isEnabled());
            ASSERT_EQ(scope->count(), 2);
            scope->setCurrentIndex(1);
            EXPECT_FALSE(confirm->isEnabled());
            EXPECT_TRUE(error->text().contains("#1"));
            scope->setCurrentIndex(0);
            EXPECT_TRUE(confirm->isEnabled());
            checked = true;
        });
        graph->findChild<QPushButton*>("graphSaveKit")->click();
        ASSERT_TRUE(checked);
        EXPECT_TRUE(entityKitLibrary(dir.path()).savedNames().isEmpty());
        auto* center = graph->findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(center);
        QTimer::singleShot(0, graph, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu);
            auto dismiss = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
            auto* save = menu->findChild<QAction*>("graphSaveKitAction");
            ASSERT_TRUE(save && save->isEnabled());
            menu->setActiveAction(save);
            QTimer::singleShot(0, graph, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(dialog && dialog != graph);
                auto cancel = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
                dialog->findChild<QLineEdit*>("graphKitName")->setText("Point");
                dialog->findChild<QPushButton*>("graphKitConfirm")->click();
            });
            QTest::keyClick(menu, Qt::Key_Return);
        });
        const auto point = center->rect().center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, point, center->mapToGlobal(point));
        QApplication::sendEvent(center, &event);
    });
    page.findChild<QAction*>("bspEntityGraph")->trigger();
    EXPECT_TRUE(checked);
    const auto library = entityKitLibrary(dir.path());
    ASSERT_EQ(library.savedNames(), QStringList{"Point"});
    const auto saved = library.storedShape("Point");
    ASSERT_TRUE(saved);
    EXPECT_TRUE(saved.value().bytes.contains("info_target"));
    EXPECT_FALSE(saved.value().bytes.contains("trigger_multiple"));
    EXPECT_EQ(QApplication::clipboard()->text(), "unchanged");
    EXPECT_EQ(readBspBytes(path).value(), original);
}

TEST(BspWorkspace, VulkanRightClickGraphFocusesHitInViewAndReportWithoutMovingCamera) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("graph-menu.bsp");
    const auto bytes = fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "trigger_relay" "origin" "-96 96 32" "targetname" "button" "target" "relay"}
        {"classname" "multi_manager" "origin" "0 0 48" "targetname" "relay" "lamp" "1"}
        {"classname" "light" "origin" "80 -80 32" "targetname" "lamp"}
        {"classname" "light" "origin" "64 112 64" "targetname" "lamp"}
        {"classname" "info_target" "origin" "24 32 -48" "targetname" "alone"})");
    ASSERT_TRUE(writeInput(path,bytes));
    const auto source = BspSource::read(path);
    ASSERT_TRUE(source);
    BspPage page(path,source.value(),{},nullptr,dir.path());
    page.resize(1240,800);
    page.show();
    page.activateWindow();
    auto* view = page.perspective;
    auto* list = page.findChild<QListWidget*>("entityList");
    auto* search = page.findChild<QLineEdit*>("bspSearch");
    ASSERT_TRUE(list && search);
    ASSERT_TRUE(view->locate(2));
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool() && view->labelRect(2).isValid(); }));
    const auto camera = view->currentCamera();
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    auto choose = [&](int expected, bool linked, auto open) {
        QObject callbacks;
        bool activated = false, focused = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu);
            auto dismiss = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
            auto* action = menu->findChild<QAction*>("bspOpenEntityGraph");
            ASSERT_TRUE(action && action->isEnabled());
            menu->setActiveAction(action);
            if (expected == 2 && !shots.isEmpty()) EXPECT_TRUE(menu->grab().save(shots + "/graph-menu.png"));
            QTimer::singleShot(0, &callbacks, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(dialog);
                auto close = qScopeGuard([&] { dialog->reject(); });
                ASSERT_TRUE(linked);
                ASSERT_EQ(dialog->objectName(),"bspEntityGraphDialog");
                auto* center = dialog->findChild<QAbstractButton*>("graphCenter");
                auto* matches = dialog->findChild<QComboBox*>("graphMatches");
                ASSERT_TRUE(center && center->isVisible() && matches);
                EXPECT_TRUE(center->text().contains(QString("\n#%1 ").arg(expected)));
                EXPECT_TRUE(matches->currentText().startsWith(QString("#%1 ").arg(expected)));
                EXPECT_EQ(matches->count(),4);
                if (expected == 2) {
                    EXPECT_TRUE(dialog->findChild<QAbstractButton*>("graphIn")->isVisible());
                    EXPECT_TRUE(dialog->findChild<QAbstractButton*>("graphOut")->isVisible());
                    if (!shots.isEmpty()) EXPECT_TRUE(dialog->grab().save(shots + "/graph-focus.png"));
                }
                focused = true;
            });
            QTest::keyClick(menu,Qt::Key_Return);
            activated = true;
        });
        open();
        EXPECT_TRUE(activated);
        EXPECT_EQ(focused,linked);
        EXPECT_EQ(view->currentCamera().eye,camera.eye);
        EXPECT_EQ(view->currentCamera().yaw,camera.yaw);
    };
    auto report = [&](int row) {
        const auto pos = list->visualItemRect(list->item(row)).center();
        QContextMenuEvent event(QContextMenuEvent::Mouse,pos,list->viewport()->mapToGlobal(pos));
        QApplication::sendEvent(list->viewport(),&event);
    };
    list->setCurrentRow(1);
    list->item(2)->setSelected(true);
    choose(2,true,[&] { QTest::mouseClick(view,Qt::RightButton,{},view->labelRect(2).center()); });
    EXPECT_EQ(list->selectedItems().size(),2);
    EXPECT_EQ(list->currentRow(),1);
    // The two lights have identical names. The filter hides their upstream timer.
    search->setText("light");
    list->item(4)->setSelected(true);
    choose(4,true,[&] { report(4); });
    EXPECT_EQ(list->currentRow(),3);
    EXPECT_EQ(list->selectedItems().size(),2);
    EXPECT_EQ(search->text(),"light");
    choose(3,true,[&] { view->entityMenu(-1,view->mapToGlobal(view->rect().center())); });
    search->clear();
    choose(5,false,[&] { report(5); });
    EXPECT_TRUE(page.statusBar()->currentMessage().contains("#5"));
    EXPECT_TRUE(page.statusBar()->currentMessage().contains("无关联"));
    EXPECT_EQ(readBspBytes(path).value(),bytes);
}

TEST(BspWorkspace, VulkanBspGraphOpensLinkedOverviewAndFocusFromReport) {
    QTemporaryDir dir;
    const auto path = dir.filePath("overview.bsp");
    ASSERT_TRUE(writeInput(path, fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "multi_manager" "origin" "0 0 48" "targetname" "relay" "lamp" "1" "reset" "2"}
        {"classname" "trigger_relay" "origin" "56 166 -12" "targetname" "button" "target" "relay"}
        {"classname" "light" "origin" "166 56 -12" "targetname" "lamp"}
        {"classname" "trigger_relay" "origin" "120 120 60" "targetname" "reset" "target" "relay"}
        {"classname" "info_target" "origin" "0 80 10" "targetname" "unused" "target" "unused"})")));
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(1260, 800);
    host.show();
    ASSERT_TRUE(host.openBsp(path));
    auto* page = host.activeBsp();
    auto* action = page->findChild<QAction*>("bspEntityGraph");
    auto* list = page->findChild<QListWidget*>("entityList");
    ASSERT_TRUE(action && list);
    ASSERT_TRUE(QTest::qWaitFor([&] { return page->perspective->property("vulkanFrame").toBool(); }));
    for (int row : {0, 1}) {
        list->setCurrentRow(row);
        bool visited = false;
        QTimer::singleShot(0, &host, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto guard = qScopeGuard([&] { dialog->reject(); });
            auto* matches = dialog->findChild<QComboBox*>("graphMatches");
            auto* center = dialog->findChild<QAbstractButton*>("graphCenter");
            auto* toggle = dialog->findChild<QPushButton*>("bspGraphOverview");
            ASSERT_TRUE(matches && center && toggle);
            EXPECT_EQ(matches->count(), 4);
            EXPECT_EQ(center->isVisible(), row == 1);
            if (const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !shots.isEmpty())
                EXPECT_TRUE(dialog->grab().save(shots + (row ? "/graph.png" : "/overview.png")));
            toggle->click();
            EXPECT_EQ(center->isVisible(), row == 0);
            visited = true;
        });
        action->trigger();
        ASSERT_TRUE(visited);
        EXPECT_EQ(list->currentRow(), row);
    }
}

TEST(BspWorkspace, RightClickCopiesWholeChainFromViewAndReportToMapWithoutGraph) {
    if (QGuiApplication::platformName() != "offscreen") GTEST_SKIP() << "Uses the isolated clipboard";
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("right-click.bsp");
    auto bytes = hullBox(true);
    QByteArray lump = R"({"classname" "worldspawn"}
        {"classname" "trigger_multiple" "model" "*1" "target" "relay"}
        {"classname" "multi_manager" "origin" "120 24 48" "targetname" "relay" "lamp" "1" "lamp#2" "2"}
        {"classname" "light" "origin" "190 52 108" "targetname" "lamp" "target" "reset"}
        {"classname" "trigger_relay" "origin" "208 36 28" "targetname" "reset" "target" "lamp"}
        {"classname" "light" "origin" "10 40 120" "targetname" "lamp"}
        {"classname" "info_target" "origin" "80 90 60" "targetname" "other"}
        {"classname" "env_laser" "origin" "60 80 30" "LaserTarget" "other"}
        {"classname" "trigger_relay" "origin" "10 20 30" "target" "invalid"}
        {"classname" "info_target" "origin" "broken" "targetname" "invalid"})";
    lump.append(char(0));
    fixture::put(bytes, 4, int(bytes.size()));
    fixture::put(bytes, 8, int(lump.size()));
    bytes += lump;
    ASSERT_TRUE(writeInput(path, bytes));
    MapWorkspace host;
    host.resize(1280, 800);
    host.show();
    host.activateWindow();
    auto* map = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(map->findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    const auto before = draft.document().originalBytes();
    ASSERT_TRUE(host.openBsp(path));
    auto* page = host.activeBsp();
    auto* view = page->perspective;
    auto* list = page->findChild<QListWidget*>("entityList");
    auto* search = page->findChild<QLineEdit*>("bspSearch");
    ASSERT_TRUE(list && search);
    QApplication::processEvents();
    QApplication::clipboard()->setText("before");
    auto data = [] { return QApplication::clipboard()->mimeData()->data(bspEntitiesMime); };
    auto choose = [&](const QString& actionName, int reportRow) {
        QObject callbacks;
        bool activated = false;
        QTimer::singleShot(0, &callbacks, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu);
            auto close = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
            ASSERT_EQ(menu->objectName(), "bspEntityMenu");
            auto* action = menu->findChild<QAction*>(actionName);
            ASSERT_TRUE(action && action->isEnabled());
            menu->setActiveAction(action);
            QTimer::singleShot(0, &callbacks, [] {
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    ADD_FAILURE() << "Direct copy opened a dialog";
                    dialog->reject();
                }
            });
            QTest::keyClick(menu, Qt::Key_Return);
            activated = true;
        });
        if (reportRow < 0) {
            QTest::mouseClick(view, Qt::RightButton, {}, view->rect().center());
        } else {
            auto* item = list->item(reportRow);
            list->scrollToItem(item);
            const auto point = list->visualItemRect(item).center();
            QContextMenuEvent event(QContextMenuEvent::Mouse, point, list->viewport()->mapToGlobal(point));
            QApplication::sendEvent(list->viewport(), &event);
        }
        EXPECT_TRUE(activated);
        EXPECT_FALSE(host.findChild<QDialog*>("bspEntityGraphDialog"));
    };

    // Only the timer is visible in the report. Its upstream brush, two lamps
    // sharing a name and the cycle are still part of the requested chain.
    search->setText("multi_manager");
    ASSERT_EQ(list->currentRow(), 2);
    ASSERT_TRUE(list->item(1)->isHidden() && list->item(3)->isHidden());
    choose("bspCopySelected", 2);
    EXPECT_EQ(data().count("\"classname\""), 2); // Envelope and selected timer only.
    choose("bspCopyChain", 2);
    const auto chain = data();
    ASSERT_EQ(chain.count("\"classname\""), 6);
    EXPECT_TRUE(chain.contains("AAATRIGGER"));
    EXPECT_FALSE(chain.contains("other") || chain.contains("invalid"));
    EXPECT_TRUE(page->statusBar()->currentMessage().contains("5"));
    EXPECT_EQ(list->selectedItems().size(), 1);
    EXPECT_EQ(search->text(), "multi_manager");
    search->clear();
    list->setCurrentRow(2);
    list->item(3)->setSelected(true);
    list->item(6)->setSelected(true);
    choose("bspCopyChain", 2);
    EXPECT_EQ(list->selectedItems().size(), 3);
    EXPECT_EQ(data().count("\"classname\""), 8);
    EXPECT_TRUE(data().contains("env_laser"));
    // A right click on a different entity switches the seed to that entity.
    list->setCurrentRow(6, QItemSelectionModel::ClearAndSelect);
    ASSERT_TRUE(view->locate(2));
    choose("bspCopyChain", -1);
    EXPECT_EQ(list->currentRow(), 2);
    ASSERT_EQ(data(), chain);
    choose("bspCopyChain", 8);
    EXPECT_TRUE(page->statusBar()->currentMessage().contains("#9"));
    ASSERT_EQ(data(), chain); // Bad origin cannot overwrite the previous successful copy.
    EXPECT_EQ(readBspBytes(path).value(), bytes);

    // Switch with a real tab click so keyboard focus returns from the popup.
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(tabs);
    host.activateWindow();
    QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(0).center());
    ASSERT_TRUE(QTest::qWaitFor([&] { return host.activeDocument() == map && QApplication::focusWidget(); }));
    EXPECT_EQ(draft.document().originalBytes(), before);
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_V, Qt::ControlModifier);
    ASSERT_EQ(draft.document().entities().size(), 6);
    EXPECT_EQ(draft.document().entities().at(1).brushes.size(), 1);
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1), "target"), "relay");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(2), "origin"), "120 24 48");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(2), "lamp#2"), "2");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(3), "target"), "reset");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(4), "target"), "lamp");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(5), "targetname"), "lamp");
    ASSERT_TRUE(QApplication::focusWidget());
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(draft.document().originalBytes(), before);
}

TEST(BspWorkspace, BspGraphCopiesSelectionAndTimedChainToMapWithoutEditingSource) {
    if (QGuiApplication::platformName() != "offscreen") GTEST_SKIP() << "Uses the isolated clipboard";
    QTemporaryDir dir;
    const auto path = dir.filePath("chain.bsp");
    const auto bytes = fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "multi_manager" "origin" "0 0 48" "targetname" "relay" "lamp" "1" "lamp#2" "2"}
        {"classname" "trigger_relay" "origin" "56 166 -12" "targetname" "button" "target" "relay"}
        {"classname" "light" "origin" "166 56 -12" "targetname" "lamp"}
        {"classname" "info_target" "origin" "0 80 10" "targetname" "unused"}
        {"classname" "info_target" "origin" "broken" "targetname" "invalid"}
        {"classname" "env_laser" "origin" "80 90 60" "LaserTarget" "invalid"})");
    ASSERT_TRUE(writeInput(path, bytes));
    MapWorkspace host;
    host.resize(1280, 800);
    host.show();
    host.activateWindow();
    auto* map = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(map->findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(host.openBsp(path));
    auto* page = host.activeBsp();
    auto* action = page->findChild<QAction*>("bspEntityGraph");
    auto* list = page->findChild<QListWidget*>("entityList");
    ASSERT_TRUE(action && list);
    list->setCurrentRow(1);
    bool tested = false;
    QTimer::singleShot(0, &host, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto guard = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        ASSERT_EQ(dialog->objectName(), "bspEntityGraphDialog");
        auto* board = dialog->findChild<QWidget*>("graphBoard");
        auto* matches = dialog->findChild<QComboBox*>("graphMatches");
        auto* search = dialog->findChild<QLineEdit*>("graphSearch");
        auto* copy = dialog->findChild<QPushButton*>("bspGraphCopy");
        auto* chain = dialog->findChild<QPushButton*>("bspGraphCopyChain");
        ASSERT_TRUE(board && matches && search && copy && chain);
        EXPECT_EQ(matches->count(), 5);
        EXPECT_TRUE(matches->currentText().contains("multi_manager"));
        EXPECT_FALSE(dialog->findChild<QPushButton*>("graphCreate"));
        auto* center = board->findChild<QAbstractButton*>("graphCenter");
        auto* upstream = board->findChild<QAbstractButton*>("graphIn");
        ASSERT_TRUE(center && upstream && upstream->isVisible() && center->isVisible());
        auto data = [] { return QApplication::clipboard()->mimeData()->data(bspEntitiesMime); };
        copy->click();
        EXPECT_TRUE(data().contains("multi_manager"));
        EXPECT_FALSE(data().contains("trigger_relay"));
        QTest::mouseClick(center, Qt::LeftButton, Qt::ControlModifier);
        QTest::mouseClick(upstream, Qt::LeftButton, Qt::ControlModifier);
        QTest::keyClick(board, Qt::Key_C, Qt::ControlModifier);
        EXPECT_TRUE(data().contains("trigger_relay") && data().contains("multi_manager"));
        EXPECT_FALSE(data().contains("\"light\""));
        for (auto key : {Qt::Key_V, Qt::Key_D}) QTest::keyClick(board, key, Qt::ControlModifier);
        QTest::keyClick(board, Qt::Key_Delete);
        EXPECT_EQ(matches->count(), 5);
        chain->click();
        const auto all = data();
        EXPECT_TRUE(all.contains("\"light\""));
        EXPECT_FALSE(all.contains("unused") || all.contains("env_laser"));
        QTest::mouseClick(center, Qt::LeftButton, Qt::ControlModifier);
        QTest::mouseClick(upstream, Qt::LeftButton, Qt::ControlModifier);
        search->setText("env_laser");
        ASSERT_EQ(matches->count(), 1);
        QTest::keyClick(search, Qt::Key_Return);
        EXPECT_TRUE(matches->currentText().contains("env_laser"));
        chain->click();
        EXPECT_EQ(data(), all); // Invalid origin in this component blocks the whole copy.
        auto* locate = dialog->findChild<QPushButton*>("graphLocate");
        ASSERT_TRUE(locate);
        locate->click();
        tested = true;
    });
    action->trigger();
    ASSERT_TRUE(tested);
    EXPECT_EQ(list->currentRow(), 6);
    EXPECT_EQ(readBspBytes(path).value(), bytes);
    host.findChild<QTabBar*>("mapDocumentTabs")->setCurrentIndex(0);
    QApplication::processEvents();
    ASSERT_EQ(host.activeDocument(), map);
    auto* paste = map->findChild<QAction*>("pasteBrush");
    ASSERT_TRUE(paste && paste->isEnabled());
    paste->trigger();
    ASSERT_EQ(draft.document().entities().size(), 4);
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1), "lamp#2"), "2");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(2), "target"), "relay");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(3), "targetname"), "lamp");
    EXPECT_TRUE(draft.undo());
}

TEST(BspWorkspace, ReportOpensTheInspectedBspInTheSharedWorkspace) {
    QTemporaryDir dir;
    const auto path = dir.filePath("data.bsp");
    ASSERT_TRUE(writeInput(path, points()));
    MapWorkspace host;
    host.show();
    auto* map = host.activeDocument();
    ASSERT_TRUE(map);
    map->inspect(path);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !map->busy(); }));
    auto* open = map->findChild<QPushButton*>("viewReportBsp");
    ASSERT_TRUE(open && open->isVisible() && open->isEnabled());
    open->click();
    auto* bsp = host.activeBsp();
    ASSERT_TRUE(bsp);
    EXPECT_EQ(bsp->path, path);
    auto* report = map->findChild<QTableWidget*>("lumps");
    auto* panel = bsp->findChild<QTableWidget*>("bspLumpRows");
    ASSERT_TRUE(report && panel);
    ASSERT_EQ(report->rowCount(), 15);
    ASSERT_EQ(panel->rowCount(), report->rowCount());
    for (int row = 0; row < 15; ++row)
        for (int col = 0; col < 4; ++col)
            EXPECT_EQ(panel->item(row, col)->text(), report->item(row, col)->text());
}

TEST(BspWorkspace, OpenActionAddsReadOnlyTabCopiesToDirtyMapAndClosesWithoutChangingUndo) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses the isolated clipboard";
    QTemporaryDir dir;
    const auto path = dir.filePath("source.BSP");
    ASSERT_TRUE(writeInput(path, points()));
    MapWorkspace host;
    host.resize(1280, 800);
    host.show();
    host.activateWindow();
    QApplication::processEvents();
    auto* map = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(map->findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-16, -16, 0}, {16, 16, 32}, "GRID"));
    studio->refreshDraft();
    const auto before = draft.document().originalBytes();
    const auto native = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
    QTimer::singleShot(0, &host, [&] {
        auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(picker);
        picker->selectFile(path);
        static_cast<QDialog*>(picker)->accept();
    });
    map->findChild<QAction*>("openEditorMap")->trigger();
    QApplication::processEvents();
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    auto* bsp = host.activeBsp();
    ASSERT_TRUE(bsp && tabs);
    auto* toggle = bsp->findChild<QAction*>("toggleBspData");
    auto* rows = bsp->findChild<QTableWidget*>("bspLumpRows");
    ASSERT_TRUE(toggle && rows);
    EXPECT_FALSE(rows->isVisible());
    toggle->trigger();
    EXPECT_TRUE(rows->isVisible());
    ASSERT_EQ(rows->rowCount(), 15);
    EXPECT_EQ(rows->item(0, 0)->text(), "Entities");
    toggle->trigger();
    EXPECT_FALSE(rows->isVisible());
    ASSERT_EQ(tabs->count(), 2);
    EXPECT_EQ(tabs->currentIndex(), 1);
    EXPECT_EQ(tabs->tabText(1), "source.BSP");
    EXPECT_TRUE(tabs->tabText(0).contains('*'));
    EXPECT_EQ(host.activeDocument(), nullptr);
    EXPECT_EQ(host.documents().size(), 1);
    EXPECT_EQ(host.openBsp(path).value(), bsp);
    EXPECT_EQ(tabs->count(), 2);
    EXPECT_FALSE(host.openBsp(dir.filePath("missing.bsp")));
    ASSERT_EQ(host.activeBsp(), bsp);
    auto* panel = bsp->findChild<QDialog*>("bspBrowser");
    ASSERT_TRUE(panel && panel->isVisible() && !panel->isWindow());
    auto* list = panel->findChild<QListWidget*>("entityList");
    list->setCurrentRow(1);
    list->item(2)->setSelected(true);
    host.activateWindow();
    list->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return list->hasFocus(); }));
    QTest::keyClick(list, Qt::Key_C, Qt::ControlModifier);
    const auto* copied = QApplication::clipboard()->mimeData();
    ASSERT_TRUE(copied && copied->hasFormat(bspEntitiesMime));
    auto* menu = host.findChild<QToolButton*>("mapDocumentList")->menu();
    menu->aboutToShow();
    ASSERT_EQ(menu->actions().size(), 2);
    EXPECT_TRUE(menu->actions().last()->isChecked());
    QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(0).center());
    QApplication::processEvents();
    ASSERT_EQ(host.activeDocument(), map);
    ASSERT_EQ(draft.document().originalBytes(), before);
    auto* paste = map->findChild<QAction*>("pasteBrush");
    ASSERT_TRUE(paste && paste->isEnabled());
    auto* top = map->findChild<QWidget*>("topView");
    ASSERT_TRUE(top && top->isVisible());
    auto* focused = QApplication::focusWidget();
    ASSERT_TRUE(focused);
    EXPECT_TRUE(focused->actions().contains(paste));
    bool triggered = false;
    QObject::connect(paste, &QAction::triggered, &host, [&] { triggered = true; });
    QTest::keyClick(focused, Qt::Key_V, Qt::ControlModifier);
    ASSERT_TRUE(triggered);
    ASSERT_EQ(draft.document().entities().size(), 3);
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1), "origin"), "10.125 20 30");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(2), "origin"), "42.125 20 30");
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(2), "target"), "lamp");
    EXPECT_TRUE(draft.undo());
    studio->refreshDraft();
    EXPECT_EQ(draft.document().originalBytes(), before);
    tabs->setCurrentIndex(1);
    ASSERT_EQ(host.activeBsp(), bsp);
    EXPECT_EQ(list->selectedItems().size(), 2);
    bsp->layout->mapWindow()->close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_EQ(host.activeDocument(), map);
    EXPECT_EQ(tabs->count(), 1);
    EXPECT_TRUE(draft.canUndo());
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_EQ(readBspBytes(path).value(), points());
}

static void verifyBrushPaste(const QByteArray& bytes, const QString& classname) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses the isolated clipboard";
    QTemporaryDir dir;
    const auto path = dir.filePath("door.bsp");
    ASSERT_TRUE(writeInput(path, bytes));
    MapWorkspace host;
    host.show();
    host.activateWindow();
    auto* map = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(map->findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    const auto before = draft.document().originalBytes();
    ASSERT_TRUE(host.openBsp(path));
    auto* bsp = host.activeBsp();
    auto* view = bsp->perspective;
    auto* list = bsp->findChild<QDockWidget*>("bspEntitiesDock")->findChild<QListWidget*>("entityList");
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(QTest::qWaitForWindowActive(&host));
    const auto spot = list->visualItemRect(list->item(1)).center();
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, spot);
    QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, spot);
    ASSERT_TRUE(view->hasFocus());
    QTest::keyClick(view, Qt::Key_C, Qt::ControlModifier);
    ASSERT_TRUE(QApplication::clipboard()->mimeData());
    ASSERT_TRUE(QApplication::clipboard()->mimeData()->data(bspEntitiesMime).contains(classname.toLatin1()));
    QTest::mouseClick(tabs, Qt::LeftButton, {}, tabs->tabRect(0).center());
    ASSERT_EQ(host.activeDocument(), map);
    ASSERT_TRUE(QApplication::focusWidget());
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_V, Qt::ControlModifier);
    ASSERT_EQ(draft.document().entities().size(), 2);
    const auto id = draft.entityIdAt(1);
    EXPECT_EQ(draft.firstValue(id, "classname"), classname);
    EXPECT_TRUE(draft.firstValue(id, "model").isEmpty());
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 1);
    EXPECT_EQ(scene.brushes.first().low, QVector3D(0, 0, 0));
    EXPECT_EQ(scene.brushes.first().high, QVector3D(64, 64, 64));
    EXPECT_EQ(scene.brushes.first().faces.size(), 6);
    EXPECT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), before);
}

TEST(BspWorkspace, LocateBrushCopyFromViewAndPasteInPlaceAfterTabChange) {
    verifyBrushPaste(boxBsp(), "func_door");
}

TEST(BspWorkspace, CopyFiveFaceDoorAndPasteFromViewWithShortcuts) {
    verifyBrushPaste(hullBox(false), "func_door");
}

TEST(BspWorkspace, CopyZeroFaceTriggerAndPasteFromViewWithShortcuts) {
    verifyBrushPaste(hullBox(true), "trigger_multiple");
}

TEST(BspWorkspace, MultipleBspTabsSurviveLastMapClosingAndReturnToEmptyWorkspace) {
    QTemporaryDir dir;
    ASSERT_TRUE(QDir(dir.path()).mkdir("other"));
    const auto first = dir.filePath("room.bsp"), second = dir.filePath("other/room.bsp");
    ASSERT_TRUE(writeInput(first, points()));
    ASSERT_TRUE(writeInput(second, boxBsp()));
    MapWorkspace host;
    host.show();
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(host.openBsp(first));
    ASSERT_TRUE(host.openBsp(second));
    ASSERT_EQ(tabs->count(), 3);
    EXPECT_TRUE(tabs->tabText(2).contains("other"));
    tabs->tabCloseRequested(0);
    QApplication::processEvents();
    ASSERT_EQ(tabs->count(), 2);
    ASSERT_TRUE(host.activeBsp());
    EXPECT_TRUE(host.documents().isEmpty());
    EXPECT_FALSE(host.findChild<QWidget*>("mapStartPage"));
    tabs->setCurrentIndex(0);
    ASSERT_TRUE(host.activeBsp());
    EXPECT_EQ(host.activeBsp()->path, first);
    tabs->tabCloseRequested(0);
    ASSERT_TRUE(host.activeBsp());
    EXPECT_EQ(host.activeBsp()->path, second);
    tabs->tabCloseRequested(0);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    EXPECT_EQ(tabs->count(), 0);
    EXPECT_TRUE(host.isVisible());
    EXPECT_EQ(host.activeBsp(), nullptr);
    auto* start = host.findChild<QWidget*>("mapStartPage");
    ASSERT_TRUE(start && start->isVisible());
    EXPECT_FALSE(tabs->isVisible());
    ASSERT_TRUE(host.openBsp(first));
    ASSERT_TRUE(host.activeBsp());
    EXPECT_TRUE(tabs->isVisible());
    ASSERT_TRUE(host.open([](Window&) -> Result<bool> { return true; }));
    ASSERT_TRUE(host.activeDocument());
    EXPECT_EQ(tabs->count(), 2);
}

TEST(BspWorkspace, VulkanSingleViewPicksFliesAndKeepsMapLayoutAcrossTabs) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("room.bsp");
    ASSERT_TRUE(QFile::copy(QString(GAMS_SOURCE_DIR) + "/tests/fixtures/compiled/room.bsp", path));
    ASSERT_TRUE(writeInput(dir.filePath("grid.wad"), tileWad(QColor(46, 176, 220))));
    MapWorkspace host;
    host.resize(1320, 830);
    host.show();
    host.activateWindow();
    auto* map = host.activeDocument();
    auto* editorWindow = host.findChild<QMdiSubWindow*>("mapDocumentWindow");
    ASSERT_TRUE(editorWindow && editorWindow->isMaximized());
    ASSERT_TRUE(host.openBsp(path));
    auto* bsp = host.activeBsp();
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(bsp && tabs);
    auto* work = bsp->layout;
    const auto panes = work->allViews();
    ASSERT_EQ(panes.size(), 1);
    EXPECT_EQ(panes.first(), bsp->perspective);
    EXPECT_FALSE(bsp->findChild<QAction*>("equalizeViews"));
    EXPECT_FALSE(bsp->findChild<QAction*>("maximizeView"));
    EXPECT_FALSE(bsp->findChild<QPushButton*>("bspPerspective"));
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return bsp->perspective->property("vulkanFrame").toBool() &&
               bsp->perspective->materials().images.contains("GRID");
    }));
    EXPECT_TRUE(bsp->perspective->isVisible());
    EXPECT_EQ(bsp->perspective->accessibleName(), ViewportLayout::modeTitle(0));
    EXPECT_GT(bsp->perspective->height(), host.height() * .7);
    auto* list = bsp->findChild<QDockWidget*>("bspEntitiesDock")->findChild<QListWidget*>("entityList");
    auto* view = bsp->perspective;
    const auto start = view->currentCamera().eye;
    const auto spot = list->visualItemRect(list->item(1)).center();
    QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, spot);
    QApplication::processEvents();
    EXPECT_EQ(view->currentCamera().eye, start);
    QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, spot);
    QApplication::processEvents();
    EXPECT_NE(view->currentCamera().eye, start);
    EXPECT_LT((view->currentCamera().eye + 96 * view->currentCamera().forward() - QVector3D(0, 0, 48)).length(),
              .01f);
    list->clearSelection();
    QTest::mouseClick(bsp->perspective, Qt::LeftButton, {}, bsp->perspective->rect().center());
    EXPECT_TRUE(list->item(1)->isSelected());
    EXPECT_EQ(work->activeView(), bsp->perspective);
    QTest::keyClick(bsp->perspective, Qt::Key_F5);
    ASSERT_TRUE(bsp->perspective->flying());
    tabs->setCurrentIndex(0);
    ASSERT_EQ(host.activeDocument(), map);
    EXPECT_TRUE(editorWindow->isMaximized());
    tabs->setCurrentIndex(1);
    EXPECT_TRUE(work->mapWindow()->isMaximized());
    ASSERT_EQ(host.activeBsp(), bsp);
    EXPECT_TRUE(bsp->perspective->flying());
    bsp->perspective->setFocus();
    QApplication::processEvents();
    QTest::keyClick(bsp->perspective, Qt::Key_Escape);
    EXPECT_FALSE(bsp->perspective->flying());
    EXPECT_TRUE(bsp->perspective->isVisible());
    EXPECT_EQ(work->allViews().size(), 1);
}

TEST(BspWorkspace, SelectedTargetArrowsFollowViewportReportAndToggle) {
    QTemporaryDir dir;
    const auto path = dir.filePath("relay.bsp");
    const auto input = fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "multi_manager" "origin" "0 0 48" "targetname" "relay" "lamp" "1" "lamp#2" "2" "reset" "3"}
        {"classname" "trigger_relay" "origin" "-65 65 16" "targetname" "button" "target" "relay"}
        {"classname" "light" "origin" "80 -80 30" "targetname" "lamp"}
        {"classname" "trigger_relay" "origin" "40 -40 136" "targetname" "reset" "target" "relay"}
        {"classname" "info_target" "origin" "0 0 -36" "targetname" "unused" "target" "unused"}
        {"classname" "light" "targetname" "lamp"}
        {"classname" "info_target" "origin" "64 -64 -32" "targetname" "extra" "target" "lamp"})");
    ASSERT_TRUE(writeInput(path,input));
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(1260,800);
    host.show();
    host.activateWindow();
    ASSERT_TRUE(host.openBsp(path));
    auto* page = host.activeBsp();
    auto* view = page->perspective;
    auto* list = page->findChild<QListWidget*>("entityList");
    auto* toggle = page->findChild<QCheckBox*>("bspTargetLinks");
    auto* names = page->findChild<QCheckBox*>("bspLabels");
    auto* legend = page->findChild<QLabel*>("bspLinkLegend");
    ASSERT_TRUE(list && toggle && toggle->isChecked() && names && legend);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return view->property("vulkanFrame").toBool() && view->assets() && view->labelRect(1).isValid();
    }));
    const auto& links = view->targetLinks();
    EXPECT_TRUE(links.visible.isEmpty());
    const auto eye = view->currentCamera().eye;
    const auto center = projectSegment({0,0,48},{0,0,48},view->currentCamera(),view->size());
    ASSERT_TRUE(center);
    QTest::mouseClick(view,Qt::LeftButton,{},center->p1().toPoint());
    ASSERT_EQ(list->currentRow(),1);
    ASSERT_EQ(links.visible.size(),3);
    EXPECT_EQ(links.relation(2),TargetLine::Incoming);
    EXPECT_EQ(links.relation(3),TargetLine::Outgoing);
    EXPECT_EQ(links.relation(4),TargetLine::Both);
    EXPECT_EQ(links.relation(7),TargetLine::Overview);
    EXPECT_EQ(view->currentCamera().eye,eye);
    ASSERT_TRUE(QTest::qWaitFor([&] { return legend->isVisible(); }));
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(host.grab().save(shots+"/links.png"));
    names->click();
    auto pixels = [&] {
        const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
        QHash<QRgb,int> counts;
        for (int y=0; y<image.height(); ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x=0; x<image.width(); ++x)
                if (row[x]==TargetLine::colorFor(TargetLine::Incoming) ||
                    row[x]==TargetLine::colorFor(TargetLine::Outgoing) ||
                    row[x]==TargetLine::colorFor(TargetLine::Both)) ++counts[row[x]];
        }
        return counts;
    };
    const auto rendered = pixels();
    for (auto kind : {TargetLine::Incoming,TargetLine::Outgoing,TargetLine::Both})
        EXPECT_GT(rendered.value(TargetLine::colorFor(kind)),100);
    toggle->click();
    EXPECT_TRUE(links.visible.isEmpty());
    EXPECT_TRUE(pixels().isEmpty());
    EXPECT_EQ(list->currentRow(),1);
    toggle->click();
    EXPECT_EQ(links.visible.size(),3);
    names->click();
    list->setCurrentRow(3);
    EXPECT_EQ(links.visible.size(),2);
    EXPECT_EQ(links.relation(1),TargetLine::Incoming);
    EXPECT_EQ(links.relation(7),TargetLine::Incoming);
    EXPECT_EQ(links.relation(2),TargetLine::Overview);
    list->item(1)->setSelected(true);
    EXPECT_EQ(links.visible.size(),4);
    list->setCurrentRow(5,QItemSelectionModel::ClearAndSelect);
    EXPECT_TRUE(links.visible.isEmpty());
    list->setCurrentRow(0);
    EXPECT_TRUE(links.visible.isEmpty());
    EXPECT_EQ(readBspBytes(path).value(),input);
}

TEST(BspWorkspace, VulkanBspSpeedAffectsWasdVerticalAndBoostAcrossBrowsersAndDragSkipsMenu) {
    auto settings = userPreferences::store();
    const auto key = QStringLiteral("editor/bsp/flightSpeed");
    const auto before = settings.value(key);
    auto restore = qScopeGuard([&] {
        if (before.isValid()) settings.setValue(key, before);
        else settings.remove(key);
    });
    settings.setValue(key, -200);
    QTemporaryDir dir;
    const auto path = dir.filePath("speed.bsp");
    ASSERT_TRUE(writeInput(path, points()));
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(1210, 740);
    host.show();
    host.activateWindow();
    ASSERT_TRUE(host.openBsp(path));
    auto* page = host.activeBsp();
    auto* view = page->perspective;
    auto* speed = page->findChild<QSpinBox*>("bspFlightSpeed");
    auto* options = page->findChild<QToolButton*>("bspDisplayOptions");
    ASSERT_TRUE(speed && options && options->menu());
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool(); }));
    options->menu()->popup(options->mapToGlobal(QPoint(0,options->height())));
    ASSERT_TRUE(QTest::qWaitFor([&] { return speed->isVisible(); }));
    EXPECT_EQ(speed->value(), 320);
    const auto eye = view->currentCamera().eye;
    speed->selectAll();
    QTest::keyClicks(speed, "64");
    EXPECT_EQ(speed->value(), 64);
    EXPECT_EQ(view->currentCamera().eye, eye);
    if (const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !shots.isEmpty())
        EXPECT_TRUE(options->menu()->grab().save(shots + "/speed.png"));
    options->menu()->hide();
    view->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->hasFocus(); }));
    // Hold without pumping timer events so key release integrates exactly one
    // step. The viewport caps that step at 100 ms even if the OS stalls.
    auto travel = [&](Qt::Key k, Qt::KeyboardModifiers modifiers = {}) {
        const auto from = view->currentCamera().eye;
        QTest::keyPress(view, k, modifiers);
        QTest::qSleep(110);
        QTest::keyRelease(view, k, modifiers);
        return (view->currentCamera().eye - from).length();
    };
    EXPECT_NEAR(travel(Qt::Key_W), 6.4f, .1f);
    speed->setValue(640);
    EXPECT_EQ(settings.value(key).toInt(), 640);
    EXPECT_NEAR(travel(Qt::Key_D), 64.f, .1f);
    EXPECT_NEAR(travel(Qt::Key_E), 64.f, .1f);
    EXPECT_NEAR(travel(Qt::Key_S, Qt::ShiftModifier), 240.f, .1f);
    page->findChild<QListWidget*>("entityList")->setCurrentRow(1);
    const auto start = view->rect().center();
    const auto end = start + QPoint(80, 20);
    const auto yaw = view->currentCamera().yaw;
    int menus = 0;
    view->entityMenu = [&](int, QPoint) { ++menus; };
    QTest::mousePress(view, Qt::RightButton, {}, start);
    QMouseEvent drag(QEvent::MouseMove, QPointF(end), QPointF(view->mapToGlobal(end)),
                     Qt::NoButton, Qt::RightButton, Qt::NoModifier);
    QApplication::sendEvent(view, &drag);
    QTest::mouseRelease(view, Qt::RightButton, {}, start);
    EXPECT_NE(view->currentCamera().yaw, yaw);
    EXPECT_EQ(menus, 0);
    const auto opened = EntityBrowser::openBsp(&host, path);
    ASSERT_TRUE(opened);
    auto* other = opened.value()->findChild<QSpinBox*>("bspFlightSpeed");
    ASSERT_TRUE(other);
    EXPECT_EQ(other->value(), 640);
    opened.value()->close();
}

TEST(BspWorkspace, DirectWasdMovesFromCurrentViewWithoutStealingSearchInput) {
    QTemporaryDir dir;
    const auto path = dir.filePath("movement.bsp");
    ASSERT_TRUE(writeInput(path,fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "info_player_start" "origin" "16 32 48"}
        {"classname" "light" "origin" "72 8 48" "targetname" "east"})")));
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.show();
    host.activateWindow();
    ASSERT_TRUE(host.openBsp(path));
    auto* page = host.activeBsp();
    auto* view = page->perspective;
    auto* fly = page->findChild<QPushButton*>("bspFreeFlight");
    auto* search = page->findChild<QLineEdit*>("bspSearch");
    ASSERT_TRUE(search && fly);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool(); }));
    QTest::mouseClick(view,Qt::LeftButton,{},QPoint(view->width()-30,80));
    ASSERT_TRUE(view->hasFocus());
    EXPECT_FALSE(view->flying());
    const auto& camera = view->currentCamera();
    QTest::keyClick(view,Qt::Key_D,Qt::ControlModifier);
    EXPECT_FALSE(view->flying());
    for (auto key : {Qt::Key_W,Qt::Key_A,Qt::Key_S,Qt::Key_D}) {
        const auto start = camera.eye;
        const auto direction = key==Qt::Key_W ? camera.forward() : key==Qt::Key_S ? -camera.forward() :
                               key==Qt::Key_D ? camera.right() : -camera.right();
        QTest::keyPress(view,key);
        EXPECT_EQ(camera.eye,start);
        EXPECT_TRUE(fly->isChecked() && view->flying());
        const bool moved = QTest::qWaitFor([&] { return QVector3D::dotProduct(camera.eye-start,direction)>1; },1000);
        QTest::keyRelease(view,key);
        ASSERT_TRUE(moved);
    }
    QTest::keyPress(view,Qt::Key_W);
    search->setFocus();
    QApplication::processEvents();
    const auto stopped = camera.eye;
    QTest::keyClicks(search,"wasd");
    QTest::qWait(60);
    EXPECT_EQ(search->text(),"wasd");
    EXPECT_EQ(camera.eye,stopped);
    view->setFocus();
    QTest::keyClick(view,Qt::Key_Escape);
    EXPECT_FALSE(fly->isChecked() || view->flying());
}

TEST(BspWorkspace, OverlayReportFiltersPairsAndFollowsTheView) {
    QTemporaryDir dir;
    const auto path = dir.filePath("report.bsp");
    ASSERT_TRUE(writeInput(path,points()));
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(1110,730);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    const auto result = host.openBsp(path);
    ASSERT_TRUE(result);
    auto* page = result.value();
    auto* view = page->perspective;
    auto* report = page->findChild<QDockWidget*>("bspEntitiesDock");
    ASSERT_TRUE(report && report->parentWidget()==view);
    auto* list = report->findChild<QListWidget*>("entityList");
    auto* classes = report->findChild<QComboBox*>("bspClassFilter");
    auto* key = report->findChild<QLineEdit*>("bspKey");
    auto* value = report->findChild<QLineEdit*>("bspValue");
    auto* count = report->findChild<QLabel*>("bspEntityCount");
    auto* partial = report->findChild<QCheckBox*>("bspPartial");
    auto* invert = report->findChild<QCheckBox*>("bspInvert");
    ASSERT_TRUE(list && classes && key && value && count && partial && invert);
    ASSERT_TRUE(QTest::qWaitFor([&] { return list->isVisible() && view->width()>host.width()-30; }));
    EXPECT_TRUE(view->rect().contains(report->geometry()));
    EXPECT_LT(report->x(),40);
    classes->setCurrentText("info_target");
    EXPECT_EQ(count->text(),"显示 2 / 共 4 个实体");
    key->setText("tag");
    value->setText("B");
    EXPECT_EQ(count->text(),"显示 1 / 共 4 个实体");
    EXPECT_EQ(list->currentRow(),1);
    value->setText("房间");
    EXPECT_EQ(list->currentRow(),-1);
    EXPECT_EQ(count->text(),"显示 0 / 共 4 个实体");
    classes->setCurrentIndex(0);
    key->setText("target");
    value->setText("lamp");
    EXPECT_EQ(count->text(),"显示 2 / 共 4 个实体");
    partial->click();
    EXPECT_EQ(list->currentRow(),2);
    EXPECT_EQ(count->text(),"显示 1 / 共 4 个实体");
    invert->click();
    EXPECT_EQ(count->text(),"显示 3 / 共 4 个实体");
    view->picked(2,false);
    EXPECT_EQ(count->text(),"显示 4 / 共 4 个实体");
    EXPECT_EQ(list->currentRow(),2);
    auto* details = report->findChild<QPushButton*>("bspDetails");
    auto* props = report->findChild<QTableWidget*>("entityProperties");
    ASSERT_TRUE(details && props);
    details->click();
    EXPECT_TRUE(props->isVisible() && !list->isVisible());
    EXPECT_EQ(props->item(0,1)->text(),"light");
    props->setCurrentCell(2,0);
    auto* links = report->findChild<QListWidget*>("entityLinks");
    ASSERT_TRUE(links && links->count()==1);
    links->itemActivated(links->item(0));
    EXPECT_EQ(list->currentRow(),1);
    details->click();
    classes->setCurrentText("light");
    report->findChild<QPushButton*>("bspResetFilters")->click();
    EXPECT_EQ(count->text(),"显示 4 / 共 4 个实体");
    auto* grip = report->findChild<QLabel*>("reportDrag");
    ASSERT_TRUE(grip);
    const auto before = report->pos();
    QTest::mousePress(grip,Qt::LeftButton,{},QPoint(10,10));
    QTest::mouseMove(grip,QPoint(120,40));
    QTest::mouseRelease(grip,Qt::LeftButton);
    EXPECT_NE(report->pos(),before);
    auto* fold = report->findChild<QToolButton*>("bspFoldReport");
    ASSERT_TRUE(fold);
    fold->click();
    QApplication::processEvents();
    EXPECT_FALSE(list->isVisible());
    EXPECT_LT(report->height(),50);
    fold->click();
    EXPECT_TRUE(list->isVisible());
    report->findChild<QToolButton*>("bspHideReport")->click();
    EXPECT_FALSE(report->isVisible());
    page->setCompact(true);
    page->setCompact(false);
    EXPECT_FALSE(report->isVisible());
    page->findChild<QAction*>("bspToggleReport")->trigger();
    EXPECT_TRUE(list->isVisible());
    host.resize(806,520);
    QApplication::processEvents();
    EXPECT_TRUE(view->rect().contains(report->geometry()));
    EXPECT_TRUE(list->isVisible() && value->isVisible());
}

TEST(BspWorkspace, VulkanNamedLabelsPickAndLocateWhileFlying) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    auto path = dir.filePath("atrium.bsp");
    QFile file(QString(GAMS_SOURCE_DIR) + "/tests/fixtures/compiled/room.bsp");
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    auto bytes = file.readAll();
    QByteArray records = R"({"classname" "worldspawn" "wad" "grid.wad"}
{"classname" "info_player_start" "origin" "0 0 48" "targetname" "start"}
{"classname" "info_target" "origin" "66 -12 35" "targetname" "gate_east"}
{"classname" "light" "origin" "34 94 80" "targetname" "light_01"}
{"classname" "path_corner" "origin" "-50 32 48" "targetname" "path_02"}
{"classname" "info_target" "origin" "84 65 24" "targetname" "出口"}
{"classname" "info_target" "targetname" "no_position"})";
    records.append(char(0));
    fixture::put(bytes, 4, int(bytes.size()));
    fixture::put(bytes, 8, int(records.size()));
    ASSERT_TRUE(writeInput(path, bytes + records));
    ASSERT_TRUE(writeInput(dir.filePath("grid.wad"), tileWad(QColor(46, 176, 220))));
    MapWorkspace host;
    host.resize(1320, 830);
    host.show();
    host.activateWindow();
    const auto page = host.openBsp(path);
    ASSERT_TRUE(page) << page.error().message.toStdString();
    auto* bsp = page.value();
    auto* view = bsp->perspective;
    auto* list = bsp->findChild<QDockWidget*>("bspEntitiesDock")->findChild<QListWidget*>("entityList");
    // Start inside the room, close enough to read the second entity's name.
    auto* count = bsp->findChild<QLabel*>("bspEntityCount");
    auto* search = bsp->findChild<QLineEdit*>("bspSearch");
    ASSERT_TRUE(count && search);
    EXPECT_EQ(count->text(),"显示 7 / 共 7 个实体");
    search->setText("info_target");
    EXPECT_EQ(count->text(),"显示 3 / 共 7 个实体");
    search->clear();
    EXPECT_EQ(count->text(),"显示 7 / 共 7 个实体");
    ASSERT_TRUE(view->locate(1));
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return view->property("vulkanFrame").toBool() && view->materials().images.contains("GRID") &&
               view->labelRect(2).isValid();
    }));
    EXPECT_EQ(view->source().entityLabels.value(5), "出口");
    auto label = view->labelRect(2).center();
    const auto initial = view->currentCamera().eye;
    QTest::mouseClick(view, Qt::LeftButton, {}, label);
    QApplication::processEvents();
    EXPECT_EQ(list->currentRow(), 2);
    EXPECT_EQ(view->currentCamera().eye, initial);
    QTest::mouseDClick(view, Qt::LeftButton, {}, view->labelRect(2).center());
    auto centered = [&](QVector3D p) {
        const auto& c = view->currentCamera();
        return (c.eye + 96 * c.forward() - p).length() < .01f;
    };
    EXPECT_TRUE(centered({66, -12, 35}));
    bsp->findChild<QPushButton*>("bspFreeFlight")->click();
    auto jump = [&](int row) {
        auto pos = list->visualItemRect(list->item(row)).center();
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, pos);
        QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, pos);
        QApplication::processEvents();
    };
    jump(1);
    EXPECT_TRUE(view->flying());
    EXPECT_TRUE(centered({0, 0, 48}));
    auto* status = bsp->findChild<QLabel*>("bspSelectionStatus");
    ASSERT_TRUE(status);
    EXPECT_TRUE(status->text().contains("start - info_player_start"));
    EXPECT_TRUE(bsp->findChild<QLabel*>("bspCameraStatus")->text().contains("Angles"));
    if (const auto shot = qEnvironmentVariable("GAMS_BSP_LAYOUT_SCREENSHOT"); !shot.isEmpty())
        EXPECT_TRUE(host.grab().save(shot));
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    QTest::keyClick(view, Qt::Key_F11);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return host.isFullScreen() && !tabs->isVisible() && !list->isVisible() && view->isVisible() &&
               view->width() >= host.width() - 10 && view->height() >= host.height() - 65;
    }));
    if (const auto shot = qEnvironmentVariable("GAMS_BSP_LAYOUT_SCREENSHOT"); !shot.isEmpty())
        EXPECT_TRUE(host.grab().save(QFileInfo(shot).dir().filePath("fullscreen.png")));
    QTest::keyClick(view, Qt::Key_F11);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return !host.isFullScreen() && tabs->isVisible() && list->isVisible() &&
               view->width() >= host.width() - 30;
    }));
    jump(6);
    EXPECT_TRUE(centered({0, 0, 48}));
    EXPECT_FALSE(bsp->findChild<QLabel*>("bspCopyStatus")->text().isEmpty());
    jump(1);
    auto* names = bsp->findChild<QCheckBox*>("bspLabels");
    ASSERT_TRUE(names);
    names->click();
    EXPECT_TRUE(view->labelRect(1).isEmpty());
    names->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->labelRect(1).isValid(); }));
    jump(3);
    if (const auto shot = qEnvironmentVariable("GAMS_BSP_LAYOUT_SCREENSHOT"); !shot.isEmpty()) {
        QApplication::processEvents();
        EXPECT_TRUE(host.grab().save(QFileInfo(shot).dir().filePath("report.png")));
        bsp->findChild<QPushButton*>("bspDetails")->click();
        QApplication::processEvents();
        EXPECT_TRUE(host.grab().save(QFileInfo(shot).dir().filePath("properties.png")));
    }
}

TEST(BspWorkspace, VulkanLabelDistanceAppliesImmediatelyAndPersistsAcrossBrowsers) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    auto settings = userPreferences::store();
    const auto key = QStringLiteral("editor/bsp/labelDistance");
    const auto before = settings.value(key);
    auto restore = qScopeGuard([&] {
        if (before.isValid()) settings.setValue(key, before);
        else settings.remove(key);
    });
    settings.remove(key);
    QTemporaryDir dir;
    const auto path = dir.filePath("distance.bsp");
    ASSERT_TRUE(writeInput(path, hullBox(true)));
    MapWorkspace host;
    host.resize(1200, 760);
    host.show();
    ASSERT_TRUE(host.openBsp(path));
    auto* page = host.activeBsp();
    auto* view = page->perspective;
    auto* distance = page->findChild<QSpinBox*>("bspLabelDistance");
    ASSERT_TRUE(distance);
    auto* options = page->findChild<QToolButton*>("bspDisplayOptions");
    ASSERT_TRUE(options && options->menu() && options->isVisible());
    options->menu()->popup(options->mapToGlobal(QPoint(0,options->height())));
    EXPECT_EQ(distance->value(), 512);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return distance->isVisible() && view->property("vulkanFrame").toBool() && view->labelRect(1).isValid();
    }));
    EXPECT_GT(distance->height(),distance->fontMetrics().height());
    const auto eye = view->currentCamera().eye;
    distance->selectAll();
    QTest::keyClicks(distance, "128");
    EXPECT_TRUE(view->labelRect(1).isEmpty());
    view->repaint();
    EXPECT_TRUE(view->labelRect(1).isEmpty());
    distance->setValue(1024);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->labelRect(1).isValid(); }));
    EXPECT_EQ(view->currentCamera().eye, eye);
    EXPECT_EQ(settings.value(key).toInt(), 1024);
    if (const auto file = qEnvironmentVariable("GAMS_BSP_DISTANCE_SCREENSHOT"); !file.isEmpty())
        EXPECT_TRUE(host.grab().save(file));
    if (const auto shot = qEnvironmentVariable("GAMS_BSP_LAYOUT_SCREENSHOT"); !shot.isEmpty())
        EXPECT_TRUE(options->menu()->grab().save(QFileInfo(shot).dir().filePath("display.png")));
    options->menu()->hide();
    auto opened = EntityBrowser::openBsp(&host, path);
    ASSERT_TRUE(opened);
    auto* other = opened.value()->findChild<QSpinBox*>("bspLabelDistance");
    ASSERT_TRUE(other);
    EXPECT_EQ(other->value(), 1024);
    opened.value()->close();
    distance->setValue(0);
    EXPECT_FALSE(distance->specialValueText().isEmpty());
    EXPECT_EQ(settings.value(key).toInt(), 0);
}

static SceneBrush wallAt(SceneBrush wall, float x) {
    wall.entity = 0;
    wall.displayGroups = wall.renderMode = 0;
    wall.low = {x, -512, -512};
    wall.high = {x + 8, 512, 512};
    for (auto& face : wall.faces) {
        face.texture = "BRICK";
        for (auto& p : face.vertices)
            for (int axis = 0; axis < 3; ++axis)
                p[axis] = p[axis] > 32 ? wall.high[axis] : wall.low[axis];
        face.distance = QVector3D::dotProduct(face.inward, face.vertices.first());
    }
    return wall;
}

TEST(BspWorkspace, VulkanAnimatedViewSleepsInBackgroundAndResumes) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    QTemporaryDir dir;
    const auto path=dir.filePath("idle.bsp");
    ASSERT_TRUE(writeInput(path,hullBox(true)));
    const auto loaded=BspSource::read(path);
    ASSERT_TRUE(loaded);
    BspView view(loaded.value(),nullptr);
    auto assets=std::make_shared<BspAssets>();
    assets->animated=true;
    view.setAssets(assets);
    view.show();
    view.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&view));
    ASSERT_TRUE(QTest::qWaitFor([&]{return view.renderedFrames()>3;}));
    ASSERT_TRUE(view.property("vulkanFrame").toBool());
    QWidget other;
    other.show();
    other.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&other));
    QTest::qWait(200);
    const auto frames=view.renderedFrames();
    QTest::qWait(450);
    EXPECT_EQ(view.renderedFrames(),frames);
    other.hide();
    view.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&view));
    const auto back=view.renderedFrames();
    EXPECT_TRUE(QTest::qWaitFor([&]{return view.renderedFrames()>back+3;},1000));
}

TEST(BspWorkspace, VulkanLinkedEndpointsAndArrowsCrossWallWhileUnrelatedEntitiesStayHidden) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("relay.bsp");
    ASSERT_TRUE(writeInput(path, hullBox(true)));
    const auto cube = BspSource::read(path);
    ASSERT_TRUE(cube);
    ASSERT_TRUE(writeInput(path, fixture::bspWithEntities(R"({"classname" "worldspawn"}
        {"classname" "multi_manager" "origin" "0 0 48" "targetname" "relay" "lamp" "1" "reset" "2"}
        {"classname" "trigger_relay" "origin" "56 166 -12" "targetname" "button" "target" "relay"}
        {"classname" "light" "origin" "166 56 -12" "targetname" "lamp"}
        {"classname" "trigger_relay" "origin" "120 120 60" "targetname" "reset" "target" "relay"}
        {"classname" "info_target" "origin" "80 80 -70" "targetname" "unused"})")));
    auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded);
    auto source = loaded.value();
    source.scene.brushes = {wallAt(cube.value().scene.brushes.first(), 22)};
    BspView view(source, nullptr);
    view.resize(1000, 640);
    view.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&view));
    view.setTargetLinksVisible(false);
    view.setLabelDistance(0);
    ASSERT_TRUE(view.locate(1));
    view.repaint();
    ASSERT_TRUE(view.property("vulkanFrame").toBool());
    EXPECT_TRUE(view.labelRect(1).isValid());
    for (int row = 2; row <= 5; ++row) EXPECT_TRUE(view.labelRect(row).isEmpty());
    view.setTargetLinksVisible(true);
    const auto frame = view.grab();
    if (const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !shots.isEmpty())
        EXPECT_TRUE(frame.save(shots + "/through.png"));
    for (int row = 2; row <= 4; ++row) EXPECT_TRUE(view.labelRect(row).isValid()) << row;
    EXPECT_TRUE(view.labelRect(5).isEmpty());
    int picked = -1;
    view.picked = [&](int row, bool) { picked = row; };
    QTest::mouseClick(&view, Qt::LeftButton, {}, view.labelRect(3).center());
    EXPECT_EQ(picked, 3);
    view.setLabelDistance(16);
    view.select(3);
    view.repaint();
    EXPECT_TRUE(view.labelRect(3).isValid()); // Selected end behind the wall.
    EXPECT_TRUE(view.labelRect(1).isValid());
    EXPECT_TRUE(view.labelRect(2).isEmpty());
    EXPECT_TRUE(view.labelRect(4).isEmpty());
    view.select(1);
    view.setLabelsVisible(false);
    const auto pixels = view.grab().toImage();
    const auto scale = pixels.devicePixelRatio();
    const QList<QVector3D> endpoints{{56,166,-12}, {166,56,-12}, {120,120,60}};
    for (int i = 0; i < endpoints.size(); ++i) {
        const auto ray = projectSegment({0,0,48}, endpoints.at(i), view.currentCamera(), view.size());
        ASSERT_TRUE(ray);
        const auto color = TargetLine::colorFor(view.targetLinks().relation(i + 2));
        // Sample the far end of each line behind the wall, outside its handle.
        auto containsColor = [&](QPointF point) {
            const auto p = (point * scale).toPoint();
            const auto area = QRect(p - QPoint(4,4), QSize(9,9)).intersected(pixels.rect());
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x)
                    if (pixels.pixel(x,y) == color) return true;
            return false;
        };
        EXPECT_TRUE(containsColor(ray->pointAt(.84))) << i;
        EXPECT_TRUE(containsColor(ray->p2())) << i;
        picked = -1;
        QTest::mouseClick(&view, Qt::LeftButton, {}, ray->p2().toPoint());
        EXPECT_EQ(picked, i + 2);
    }
    view.setTargetLinksVisible(false);
    view.repaint();
    const auto center = projectSegment(endpoints.first(), endpoints.first(), view.currentCamera(), view.size());
    ASSERT_TRUE(center);
    QTest::mouseClick(&view, Qt::LeftButton, {}, center->p1().toPoint());
    EXPECT_EQ(picked, 0);
}

TEST(BspWorkspace, VulkanLabelsRequireNearbyUnobstructedEntitiesEvenWhenSelected) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("near.bsp");
    ASSERT_TRUE(writeInput(path, hullBox(true)));
    auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded);
    auto source = loaded.value();
    source.scene.points.first().position = {32, 32, 32};
    BspView view(source, nullptr);
    view.resize(800, 600);
    view.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&view));
    view.setTriggersVisible(false);
    ASSERT_TRUE(view.locate(2));
    view.setFreeFlight(true);
    view.repaint();
    ASSERT_TRUE(view.property("vulkanFrame").toBool());
    ASSERT_TRUE(view.labelRect(2).isValid());
    const auto zoom = [&](int steps) {
        const auto p = view.rect().center();
        QWheelEvent wheel(p, view.mapToGlobal(p), {}, {0, 120 * steps}, Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(&view, &wheel);
        view.repaint();
    };
    zoom(-14); // 96 + 14 * 32 = 544 units
    EXPECT_TRUE(view.labelRect(2).isEmpty());
    view.setLabelDistance(0);
    view.repaint();
    EXPECT_TRUE(view.labelRect(2).isValid());
    view.setLabelDistance(512);
    zoom(2);
    EXPECT_TRUE(view.labelRect(2).isValid());
    view.hide();

    // Insert an opaque wall between the same camera and both entities.
    auto wall = wallAt(source.scene.brushes.first(), -24);
    source.scene.brushes.prepend(wall);
    BspView blocked(source, nullptr);
    blocked.resize(800, 600);
    blocked.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&blocked));
    blocked.setLabelDistance(0);
    blocked.setTargetLinksVisible(false);
    ASSERT_TRUE(blocked.locate(2));
    const auto behindWall = blocked.grab().toImage();
    ASSERT_TRUE(blocked.property("vulkanFrame").toBool());
    EXPECT_TRUE(blocked.labelRect(1).isEmpty());
    EXPECT_TRUE(blocked.labelRect(2).isEmpty());
    blocked.select(1);
    EXPECT_EQ(blocked.grab().toImage(), behindWall);
    blocked.setTriggersVisible(false);
    blocked.setLabelsVisible(false);
    blocked.select(0);
    EXPECT_EQ(blocked.grab().toImage(), behindWall);
    int picked = -1;
    blocked.picked = [&](int row, bool) { picked = row; };
    blocked.setTriggersVisible(true);
    blocked.setLabelsVisible(true);
    blocked.repaint();
    QTest::mouseClick(&blocked, Qt::LeftButton, {}, blocked.rect().center());
    EXPECT_EQ(picked, 0);
    blocked.hide();

    // Cut the wall at the center ray. Only the open (left) side may change when
    // the trigger is toggled. This also checks partially occluded long edges.
    wall.high.setY(-24);
    for (auto& face : wall.faces) {
        for (auto& p : face.vertices)
            p.setY(std::min(p.y(), wall.high.y()));
        face.distance = QVector3D::dotProduct(face.inward, face.vertices.first());
    }
    source.scene.brushes[0] = wall;
    source.scene.points.clear();
    BspView partial(source, nullptr);
    partial.resize(800, 600);
    partial.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&partial));
    ASSERT_TRUE(partial.locate(1));
    partial.select(0);
    partial.setLabelsVisible(false);
    const auto shown = partial.grab().toImage();
    partial.setTriggersVisible(false);
    const auto hidden = partial.grab().toImage();
    const QRect right(shown.width() * 3 / 5, 0, shown.width() * 2 / 5, shown.height());
    EXPECT_EQ(shown.copy(right), hidden.copy(right));
    EXPECT_NE(shown, hidden);
    if (const auto file = qEnvironmentVariable("GAMS_BSP_CLIP_SCREENSHOT"); !file.isEmpty())
        EXPECT_TRUE(shown.save(file));
}

TEST(BspWorkspace, VulkanFrameRateTracksVisibleBspAndSleepsWhenStill) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("fps.bsp");
    ASSERT_TRUE(writeInput(path, embeddedTile(boxBsp(), tileWad(Qt::green))));
    MapWorkspace host;
    host.resize(1200, 730);
    host.show();
    host.activateWindow();
    auto* bar = host.menuBar();
    auto* fps = bar->findChild<QLabel*>("bspFrameRate");
    ASSERT_TRUE(fps);
    EXPECT_FALSE(fps->isVisible());
    ASSERT_TRUE(host.openBsp(path));
    auto* view = host.activeBsp()->perspective;
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return fps->isVisible() && view->property("vulkanFrame").toBool() && view->assets();
    }));
    ASSERT_TRUE(QTest::qWaitFor([&] { return fps->text() == "0 FPS"; }, 4000));
    const auto still = view->renderedFrames();
    QTest::qWait(550);
    EXPECT_EQ(view->renderedFrames(), still);
    view->setFreeFlight(true);
    QTest::keyPress(view, Qt::Key_W);
    ASSERT_TRUE(QTest::qWaitFor([&] { return fps->text().section(' ', 0, 0).toInt() > 5; }));
    EXPECT_TRUE(fps->text().endsWith(" FPS"));
    EXPECT_GT(fps->x(), bar->width() / 2);
    EXPECT_TRUE(bar->rect().contains(fps->geometry()));
    if (auto* corner = bar->cornerWidget(); corner && corner->isVisible())
        EXPECT_FALSE(corner->geometry().intersects(fps->geometry()));
    if (const auto file = qEnvironmentVariable("GAMS_BSP_FPS_SCREENSHOT"); !file.isEmpty())
        EXPECT_TRUE(host.grab().save(file));
    QTest::keyRelease(view, Qt::Key_W);
    QTest::keyClick(view, Qt::Key_F11);
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return host.isFullScreen() && fps->isVisible() && bar->rect().contains(fps->geometry()) &&
               fps->x() > bar->width() / 2;
    }));
    QTest::keyClick(view, Qt::Key_F11);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !host.isFullScreen(); }));
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    tabs->setCurrentIndex(0);
    EXPECT_FALSE(fps->isVisible());
    tabs->setCurrentIndex(1);
    EXPECT_TRUE(fps->isVisible());
    EXPECT_EQ(fps->text(), QStringLiteral("— FPS"));
}

TEST(BspWorkspace, VulkanStaticSelectionAndFixedPlusTextureRespectChanges) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("switch.bsp");
    ASSERT_TRUE(writeInput(path, boxBsp()));
    auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded);
    auto scene = loaded.value().scene;
    scene.points.clear();
    for (auto& face : scene.brushes.first().faces)
        face.texture = "+0GRID";
    QHash<QString, QImage> textures;
    QImage tile(16, 16, QImage::Format_ARGB32);
    tile.fill(Qt::green);
    textures.insert("+0GRID", tile);
    tile.fill(Qt::blue);
    textures.insert("+1GRID", tile);
    WalkGpu gpu(BrushApi::Vulkan);
    gpu.setBspMarkers(true);
    EditorCamera camera{{-100,32,32}, 0, 0};
    camera.cacheStaticBrushes = true;
    auto draw = [&](bool selected) {
        return renderMapGpu(gpu, scene, camera, {320, 240}, textures, selected ? 1 : 0, selected ? 0 : -1,
                            {}, {}, RenderStyle::Shaded, true);
    };
    const auto first = draw(false);
    ASSERT_FALSE(first.isNull());
    ASSERT_GT(gpu.staticBufferBytes(), 0);
    const auto highlighted = draw(true);
    ASSERT_FALSE(highlighted.isNull());
    EXPECT_NE(first.pixel(160, 120), highlighted.pixel(160, 120));
    EXPECT_GT(gpu.staticBufferBytes(), 0);
    EXPECT_EQ(highlighted, draw(true));
    EXPECT_EQ(first, draw(false));
    camera.animationFrame = 1;
    const auto animated = draw(false);
    EXPECT_EQ(gpu.staticBufferBytes(), 0);
    EXPECT_GT(qBlue(animated.pixel(160, 120)), qGreen(animated.pixel(160, 120)));
    camera.animationFrame = -1;
    EXPECT_EQ(first, draw(false));
    textures["+0GRID"].fill(Qt::yellow);
    EXPECT_NE(first, draw(false));
}

TEST(BspWorkspace, VulkanDenseBspPicksMatchFullGeometry) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("pick.bsp");
    ASSERT_TRUE(writeInput(path, boxBsp()));
    auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded);
    auto source = loaded.value();
    auto& brush = source.scene.brushes.first();
    const auto original = brush.faces;
    for (int i = 1; i <= 12; ++i) {
        auto faces = original;
        const QVector3D shift(0, i * 96, 0);
        for (auto& face : faces) {
            for (auto& v : face.vertices)
                v += shift;
            face.distance += QVector3D::dotProduct(face.inward, shift);
        }
        brush.faces += faces;
        brush.high.setY(64 + shift.y());
    }
    BspView view(source, nullptr);
    view.setLabelsVisible(false);
    view.resize(640, 360);
    view.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&view));
    int picked = -1, hits = 0, misses = 0;
    view.picked = [&](int id, bool) { picked = id; };
    for (int row : {0, 2}) {
        ASSERT_TRUE(view.locate(row));
        view.repaint();
        ASSERT_TRUE(view.property("vulkanFrame").toBool());
        const auto& camera = view.currentCamera();
        for (int y = 20; y < 360; y += 40) {
            for (int x = 20; x < 640; x += 50) {
                const QPoint pixel(x, y);
                int expected = pickMapPoint(source.scene, camera, view.size(), pixel, {}, 0, RenderStyle::Shaded);
                if (expected < 0) {
                    auto hit = pickMapSurface(source.scene, camera, view.size(), pixel, {}, 0, RenderStyle::Shaded);
                    expected = hit ? hit->entity : -1;
                }
                picked = -1;
                QTest::mouseClick(&view, Qt::LeftButton, {}, pixel);
                EXPECT_EQ(picked, expected) << row << " at " << x << ", " << y;
                if (expected == 1) ++hits;
                if (expected < 0) ++misses;
            }
        }
    }
    EXPECT_GT(hits, 0);
    EXPECT_GT(misses, 0);
}

// Opt in on the native Windows platform. Paint synchronously so vsync, timer cadence and
// unrelated input do not obscure the cost of the BSP renderer and its Qt overlays.
TEST(BspWorkspace, DISABLED_VulkanBrowserTiming) {
    QTemporaryDir dir;
    const auto path = dir.filePath("bench.bsp");
    ASSERT_TRUE(writeInput(path, embeddedTile(boxBsp(), tileWad(Qt::green))));
    auto loaded = BspSource::read(path);
    ASSERT_TRUE(loaded);
    auto source = loaded.value();
    auto& scene = source.scene;
    auto box = scene.brushes.first();
    scene.brushes.clear();
    scene.points.clear();
    scene.entityLabels.clear();
    QJsonArray records;
    for (int i = 0; i < 400; ++i)
        records.append(QJsonObject{{"classname", i <= 64 ? "func_wall" : "info_target"}});
    source.graph["records"] = records;
    SceneBrush world{};
    for (int i = 0; i < 2048; ++i) {
        auto b = box;
        const QVector3D delta((i % 64 - 32) * 88, (i / 64 - 16) * 88, (i % 4) * 12);
        b.low += delta;
        b.high += delta;
        for (auto& face : b.faces) {
            face.distance += QVector3D::dotProduct(face.inward, delta);
            for (auto& v : face.vertices) v += delta;
        }
        if (i % 32 == 0) {
            b.entity = i / 32 + 1;
            if (b.entity > 16) {
                b.displayGroups = TriggerGroup;
                b.renderMode = 2;
                b.renderAmount = 144;
            }
            scene.brushes.append(b);
        } else {
            world.faces += b.faces;
            for (int k = 0; k < 3; ++k) {
                world.low[k] = std::min(world.low[k], b.low[k]);
                world.high[k] = std::max(world.high[k], b.high[k]);
            }
        }
        if (i % 8 == 0) {
            const int id = 65 + i / 8;
            scene.points.append({id, delta + QVector3D(32, 32, 124), "info_target"});
            scene.entityLabels.insert(id, QString("target_%1").arg(id));
        }
    }
    scene.brushes.prepend(world);
    source.textures.images.insert("+0GRID", source.textures.images.value("GRID"));
    auto stats = [](QList<qint64> times) {
        std::sort(times.begin(), times.end());
        return QString("%1/%2").arg(times[times.size()/2] / 1e6, 0, 'f', 3)
                                .arg(times[(times.size()*95-1)/100] / 1e6, 0, 'f', 3);
    };
    for (const auto& mode : {"still", "orbit", "flight", "brush", "point", "plus", "bare"}) {
        const QByteArray name(mode);
        scene.brushes[0].faces[0].texture = name == "plus" ? "+0GRID" : "GRID";
        BspView view(source, nullptr);
        view.resize(1280, 720);
        int paints = 0;
        view.status = [&](const auto&, const auto&) { ++paints; };
        view.picked = [](int, bool) {};
        view.show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(&view));
        if (name != "orbit" && name != "still") view.setFreeFlight(true);
        if (name == "bare") {
            view.setLabelsVisible(false);
            view.setTriggersVisible(false);
        }
        view.select(name == "brush" ? 2 : name == "point" ? 65 : 0);
        const QPoint center(640, 360);
        QTest::mousePress(&view, Qt::RightButton, {}, center);
        QList<qint64> frames, picks;
        QElapsedTimer clock;
        for (int i = -8; i < 80; ++i) {
            const QPoint pos = center + QPoint((i + 8) % 20, 0);
            QMouseEvent move(QEvent::MouseMove, QPointF(pos), QPointF(view.mapToGlobal(pos)),
                             Qt::NoButton, Qt::RightButton, Qt::NoModifier);
            const auto before = paints;
            clock.start();
            if (name != "still") QApplication::sendEvent(&view, &move);
            if (view.flying() && i % 4 == 0) {
                QWheelEvent wheel(pos, view.mapToGlobal(pos), {}, {0, 120}, Qt::RightButton,
                                  Qt::NoModifier, Qt::NoScrollPhase, false);
                QApplication::sendEvent(&view, &wheel);
            }
            view.repaint();
            const auto elapsed = clock.nsecsElapsed();
            ASSERT_GT(paints, before);
            if (i >= 0) frames.append(elapsed);
        }
        QTest::mouseRelease(&view, Qt::RightButton, {}, center);
        ASSERT_TRUE(view.property("vulkanFrame").toBool());
        for (int i = 0; i < 25; ++i) {
            const auto p = center + QPoint(i * 9 - 108, 79);
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(p), QPointF(view.mapToGlobal(p)),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            clock.start();
            QApplication::sendEvent(&view, &press);
            picks.append(clock.nsecsElapsed());
        }
        std::printf("BSP-ms %s frame %s pick %s\n", mode, qPrintable(stats(frames)), qPrintable(stats(picks)));
        const auto out = qEnvironmentVariable("GAMS_BSP_BENCH_DIR");
        if (!out.isEmpty()) ASSERT_TRUE(view.grab().save(out + "/" + name + ".png"));
    }
}

TEST(BspTransfer, VulkanPreviewRendersSelectedEntity) {
    if (QGuiApplication::platformName() == "offscreen")
        GTEST_SKIP() << "Requires native Vulkan";
    QTemporaryDir dir;
    const auto path = dir.filePath("door.bsp");
    ASSERT_TRUE(writeInput(path, boxBsp()));
    QWidget parent;
    const auto browser = EntityBrowser::openBsp(&parent, path);
    ASSERT_TRUE(browser);
    auto* view = browser.value()->findChild<QWidget*>("bspView");
    auto* list = browser.value()->findChild<QListWidget*>("entityList");
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool(); }));
    QTest::mouseClick(view, Qt::LeftButton, {}, view->rect().center());
    ASSERT_EQ(list->currentRow(), 1);
    auto* bspView = static_cast<BspView*>(view);
    const auto initial = bspView->currentCamera().eye;
    QTest::mouseDClick(view, Qt::LeftButton, {}, view->rect().center());
    EXPECT_NE(initial, bspView->currentCamera().eye);
    const auto& cam = bspView->currentCamera();
    EXPECT_LT(QVector3D::crossProduct(QVector3D(32, 32, 32) - cam.eye, cam.forward()).length(), .01f);
    ASSERT_TRUE(QTest::qWaitFor([&] { return view->property("vulkanFrame").toBool(); }));
    auto shot = view->grab().toImage();
    EXPECT_NE(shot.pixel(shot.rect().center()), shot.pixel(0, 0));
    list->clearSelection();
    QTest::mouseClick(view, Qt::LeftButton, {}, view->rect().center());
    EXPECT_TRUE(list->item(1)->isSelected());
    if (const auto file = qEnvironmentVariable("GAMS_BSP_SCREENSHOT"); !file.isEmpty())
        EXPECT_TRUE(browser.value()->grab().save(file));
}
