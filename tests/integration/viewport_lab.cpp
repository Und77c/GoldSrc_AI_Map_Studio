#include "apps/desktop/viewport_lab.h"
#include "apps/desktop/map_workspace.h"
#include "tests/fixtures/preview.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

namespace gams::lab {
namespace {
const QByteArray polygon = "3 0 1 (0 0 0) (8 0 0) (0 8 0)\n";
TEST(ViewportLab, PortalVariantsAndLeakPaths) {
    for (auto header : {"PRT1\n2\n1\n", "2\n1\n", "2\n1\n1\n1\n"}) {
        auto parsed = parseOverlay(header + polygon, true);
        ASSERT_TRUE(parsed);
        EXPECT_TRUE(parsed.value().closed);
        EXPECT_EQ(parsed.value().regionCount, 2);
        ASSERT_EQ(parsed.value().portalRegions.size(), 1);
        EXPECT_EQ(parsed.value().portalRegions.first(), qMakePair(0, 1));
        EXPECT_EQ(parsed.value().paths.first().last(), QVector3D(0, 8, 0));
    }
    EXPECT_FALSE(parseOverlay("PRT1\n2\n2\n" + polygon, true));
    EXPECT_FALSE(parseOverlay("2\n1\n" + polygon + "junk", true));
    EXPECT_TRUE(parseOverlay("32 0 10\r\n48 -9 20", false));
    const auto segments = parseOverlay("0 0 0 - 4 4 4\n4 4 4 - 8 8 8\n", false);
    ASSERT_TRUE(segments);
    EXPECT_EQ(segments.value().paths.size(), 2);
    EXPECT_FALSE(parseOverlay("0 0 0\n1 nan 2", false));
}
TEST(ViewportLab, WorldLeafPvsAndDamagedRuns) {
    auto data = fixture::previewBsp();
    auto parsed = BspWorld::load(data);
    ASSERT_TRUE(parsed);
    auto& world = parsed.value();
    EXPECT_EQ(world.polygons.size(), 1);
    EXPECT_EQ(world.polygons[0].size(), 3);
    EXPECT_EQ(world.leafAt({0, 0, -5}), 1);
    EXPECT_EQ(world.leafAt({0, 0, 5}), 0);
    EXPECT_EQ(world.visibility(1).faces.count(true), 1);
    EXPECT_FALSE(world.visibility(0).unavailable.isEmpty());
    for (auto row :
         {QByteArray(), QByteArray::fromHex("00"), QByteArray::fromHex("0000"), QByteArray::fromHex("0002")}) {
        auto copy = data;
        fixture::replaceLump(copy, 4, row);
        auto broken = BspWorld::load(copy);
        ASSERT_TRUE(broken);
        EXPECT_FALSE(broken.value().visibility(1).unavailable.isEmpty());
    }
    fixture::replaceLump(data, 4, QByteArray::fromHex("0001"));
    auto empty = BspWorld::load(data);
    ASSERT_TRUE(empty);
    EXPECT_TRUE(empty.value().visibility(1).unavailable.isEmpty());
    EXPECT_EQ(empty.value().visibility(1).faces.count(true), 0);
}
TEST(ViewportLab, ShortestPathPicksTheFewestPortalsAndKeepsTheirFileIndices) {
    QByteArray bytes = "PRT1\n6\n8\n";
    // 0–1–2–4 is longer than 0–3–4. Portals 4 and 5 connect the same pair.
    for (const auto& ends : {"0 1", "1 2", "2 4", "0 3", "4 3", "3 4", "3 3", "2 0"})
        bytes += QByteArray("3 ") + ends + " (0 0 0) (8 0 0) (0 8 0)\n";
    const auto graph = parseOverlay(bytes, true);
    ASSERT_TRUE(graph);
    const auto path = graph.value().shortestPortalPath(0, 4);
    ASSERT_TRUE(path);
    EXPECT_EQ(path->regions, (QList<int>{0, 3, 4}));
    EXPECT_EQ(path->portals, (QList<int>{3, 4}));
    EXPECT_FALSE(graph.value().shortestPortalPath(0, 5));
}
TEST(ViewportLab, ThreeRegionChainShowsOnlyIncidentPortalEdgesAndNeighborIds) {
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    const auto source = MapDocument::read(fixtures + "room/vis-region-chain.map");
    ASSERT_TRUE(source);
    MapDraft draft(source.value());
    const auto scene = BrushScene::build(draft);
    const QHash<QString, QImage> textures;
    EditorCamera camera;
    camera.eye = {-112, 114, 64};
    camera.yaw = -16;
    camera.pitch = 0;
    ViewportLab dialog(draft, {}, scene, textures, camera);
    dialog.show();
    auto* selector = dialog.findChild<QSpinBox*>("labPortalRegion");
    auto* destination = dialog.findChild<QSpinBox*>("labPortalDestination");
    auto* summary = dialog.findChild<QLineEdit*>("labPortalNeighbors");
    auto* canvas = dialog.findChild<QWidget*>("labCanvas");
    ASSERT_TRUE(selector && destination && summary && canvas);
    EXPECT_FALSE(selector->isVisible());
    auto path = fixtures + "viewport_lab/vis-region-chain.prt";
    const auto compiled = qEnvironmentVariable("GAMS_REGION_TEST_SAMPLE");
    if (!compiled.isEmpty()) {
        ASSERT_TRUE(dialog.loadFile(QDir(compiled).filePath("room.bsp")));
        path = QDir(compiled).filePath("room.prt");
    }
    ASSERT_TRUE(dialog.loadFile(path));
    ASSERT_TRUE(selector->isVisible());
    ASSERT_EQ(selector->maximum(), 2);
    ASSERT_EQ(selector->value(), -1);
    EXPECT_FALSE(destination->isEnabled());

    // Sample the middle of a distinct vertical edge of each compiled portal.
    auto greenEdge = [&](const QImage& image, int x, int y) {
        const auto edge = projectSegment({float(x), float(y), 0}, {float(x), float(y), 128}, camera, canvas->size());
        if (!edge) return false;
        const auto center = (edge->center() * image.devicePixelRatio()).toPoint();
        for (int dx = -2; dx <= 2; ++dx) {
            const auto pixel = center + QPoint(dx, 0);
            if (image.rect().contains(pixel) && image.pixelColor(pixel) == QColor("#65e49b"))
                return true;
        }
        return false;
    };
    auto check = [&](int region, const QString& expected, bool portal02, bool portal01, int end = -1) {
        SCOPED_TRACE(region);
        SCOPED_TRACE(end);
        selector->setValue(region);
        destination->setValue(end);
        QApplication::processEvents();
        EXPECT_EQ(summary->text(), expected);
        const auto image = canvas->grab().toImage();
        EXPECT_EQ(greenEdge(image, -48, 128), portal02);
        EXPECT_EQ(greenEdge(image, 48, -28), portal01);
        const auto output = qEnvironmentVariable("GAMS_VIEWPORT_TEST_IMAGES");
        if (!output.isEmpty() && region >= 0) {
            const auto name = end < 0 ? QString("region-%1.png").arg(region)
                                      : QString("path-%1-%2.png").arg(region).arg(end);
            EXPECT_TRUE(dialog.grab().save(QDir(output).filePath(name)));
        }
    };
    check(2, "1 个门户 · 邻区编号：0", true, false);
    check(0, "2 个门户 · 邻区编号：1、2", true, true);
    check(1, "1 个门户 · 邻区编号：0", false, true);
    EXPECT_TRUE(destination->isEnabled());
    check(2, "最少 2 扇门户 · 2 → 0 → 1", true, true, 1);
    check(0, "最少 1 扇门户 · 0 → 1", false, true, 1);
    check(2, "最少 0 扇门户 · 2", false, false, 2);
    check(2, "1 个门户 · 邻区编号：0", true, false);
    check(0, "最少 1 扇门户 · 0 → 1", false, true, 1);
    ASSERT_TRUE(dialog.loadFile(fixtures + "viewport_lab/vis-region-isolated.prt"));
    EXPECT_EQ(destination->value(), -1);
    ASSERT_EQ(destination->maximum(), 3);
    check(1, "最少 2 扇门户 · 1 → 0 → 2", true, true, 2);
    check(2, "无连通路径", false, false, 3);
    check(3, "最少 0 扇门户 · 3", false, false, 3);
    ASSERT_TRUE(dialog.loadFile(path));
    EXPECT_EQ(selector->value(), -1);
    EXPECT_EQ(destination->value(), -1);
    check(-1, "区域编号范围：0–2", true, true);

    // Two different portals lead to the same neighbor; region 2 now has no portals.
    QTemporaryDir temp;
    QFile parallel(temp.filePath("parallel.prt"));
    ASSERT_TRUE(parallel.open(QIODevice::WriteOnly));
    parallel.write("PRT1\n3\n2\n" + polygon + "3 1 0 (0 0 8) (8 0 8) (0 8 8)\n");
    parallel.close();
    ASSERT_TRUE(dialog.loadFile(parallel.fileName()));
    selector->setValue(0);
    EXPECT_EQ(summary->text(), "2 个门户 · 邻区编号：1");
    selector->setValue(2);
    EXPECT_EQ(summary->text(), "0 个门户 · 邻区编号：无");
}

TEST(ViewportLab, EditorToolbarOpensCompiledRoomAndRestoresSurfaceSelection) {
    auto fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams");
    const auto sample = qEnvironmentVariable("GAMS_VIEWPORT_TEST_SAMPLE");
    if (!sample.isEmpty())
        fixture = QDir(sample).filePath("project.gams");
    MapWorkspace editor;
    editor.show();
    auto* doc = editor.activeDocument();
    ASSERT_TRUE(doc->openProject(fixture));
    auto* action = doc->findChild<QAction*>("openViewportLab");
    ASSERT_NE(action, nullptr);
    if (!sample.isEmpty())
        qApp->setProperty("viewportDemoDirectory", sample);
    bool visited = false, choseFace = false, sawPortals = false, readBsp = false;
    QTimer::singleShot(50, [&] {
        auto* dialog = dynamic_cast<ViewportLab*>(QApplication::activeModalWidget());
        if (!dialog) {
            if (auto* other = QApplication::activeModalWidget())
                other->close();
            return;
        }
        visited = true;
        if (!sample.isEmpty()) {
            auto* canvas = dialog->findChild<QWidget*>("labCanvas");
            auto* mode = dialog->findChild<QComboBox*>("labMode");
            mode->setCurrentIndex(1);
            readBsp = mode->currentIndex() == 1;
            for (auto* label : dialog->findChildren<QLabel*>())
                sawPortals |= label->text().contains("15 个门户");
            const auto screenshot = qEnvironmentVariable("GAMS_VIEWPORT_TEST_IMAGES");
            if (!screenshot.isEmpty())
                dialog->grab().save(QDir(screenshot).filePath("bsp.png"));
            mode->setCurrentIndex(0);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
            auto* hits = dialog->findChild<QListWidget*>("labHits");
            if (hits->count() > 1)
                hits->setCurrentRow(1);
            if (!screenshot.isEmpty())
                dialog->grab().save(QDir(screenshot).filePath("map.png"));
            dialog->findChild<QPushButton*>("labEditFace")->click();
            choseFace = dialog->editFace.has_value();
        }
        dialog->close();
    });
    action->trigger();
    EXPECT_TRUE(visited);
    if (!sample.isEmpty()) {
        EXPECT_TRUE(readBsp);
        EXPECT_TRUE(sawPortals);
        EXPECT_TRUE(choseFace);
    }
}
TEST(ViewportLab, OverlapSelectionFieldLocationAndCameraAcrossModes) {
    QTemporaryDir temp;
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" "
                                  "\"info_target\"\n\"origin\" \"96 0 0\"\n\"target\" \"absent\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(), temp.filePath("pair.map"));
    ASSERT_TRUE(draft.addBox({40, -16, -16}, {52, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({60, -16, -16}, {80, 16, 16}, "GRID"));
    auto scene = BrushScene::build(draft);
    EditorCamera initial;
    initial.yaw = initial.pitch = 0;
    const auto stack = pickStack(scene, initial, {501, 301}, {250, 150});
    ASSERT_EQ(stack.size(), 3);
    EXPECT_EQ(stack[0].distance, 40);
    EXPECT_EQ(stack[1].distance, 60);
    EXPECT_EQ(stack[2].key[1], -1);
    FgdCatalog catalog;
    QHash<QString, QImage> textures;
    ViewportLab dialog(draft, catalog, scene, textures, initial);
    dialog.show();
    QApplication::processEvents();
    auto* canvas = dialog.findChild<QWidget*>("labCanvas");
    auto* hits = dialog.findChild<QListWidget*>("labHits");
    QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
    ASSERT_EQ(hits->count(), 3);
    EXPECT_EQ(hits->currentRow(), 0);
    QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
    EXPECT_EQ(hits->currentRow(), 1);
    auto* issues = dialog.findChild<QListWidget*>("labIssues");
    ASSERT_EQ(issues->count(), 1);
    issues->itemDoubleClicked(issues->item(0));
    auto* fields = dialog.findChild<QTableWidget*>("labFields");
    ASSERT_GE(fields->currentRow(), 0);
    EXPECT_EQ(fields->item(fields->currentRow(), 0)->text(), "target");
    QTest::keyClick(canvas, Qt::Key_W);
    const auto saved = dialog.camera();
    auto click = [&](QString text) {
        for (auto* b : dialog.findChildren<QPushButton*>())
            if (b->text() == text) {
                b->click();
                return true;
            }
        return false;
    };
    QTimer::singleShot(0, [] {
        if (auto* d = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            d->setTextValue("KZ test");
            d->accept();
        }
    });
    ASSERT_TRUE(click("存机位…"));
    const auto path = temp.filePath("sample.bsp");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(fixture::previewBsp());
    file.close();
    ASSERT_TRUE(dialog.loadFile(path));
    auto* mode = dialog.findChild<QComboBox*>("labMode");
    EXPECT_EQ(mode->currentIndex(), 1);
    EXPECT_EQ(dialog.camera().eye, saved.eye);
    QTest::keyClick(canvas, Qt::Key_W);
    EXPECT_NE(dialog.camera().eye, saved.eye);
    ASSERT_TRUE(click("回到机位"));
    EXPECT_EQ(dialog.camera().eye, saved.eye);
    EXPECT_FALSE(dialog.loadFile(temp.filePath("missing.bsp")));
    EXPECT_EQ(mode->currentIndex(), 1);
    mode->setCurrentIndex(0);
    EXPECT_EQ(dialog.camera().focalRatio, saved.focalRatio);
    ViewportLab reopened(draft, catalog, scene, textures, initial);
    EXPECT_EQ(reopened.findChild<QComboBox*>("labBookmarks")->count(), 1);
    ASSERT_TRUE(click("删除机位"));
    QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
    dialog.findChild<QPushButton*>("labEditFace")->click();
    ASSERT_TRUE(dialog.editFace);
    EXPECT_EQ((*dialog.editFace)[1], 0);
}
} // namespace
} // namespace gams::lab
