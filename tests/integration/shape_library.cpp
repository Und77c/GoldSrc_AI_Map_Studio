#include "apps/desktop/walk_entities.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/shape_library_dialog.h"
#include "core/map_core/freehand.h"
#include "core/map_core/terrain_section.h"
#include "core/map_core/terrain_seam.h"
#include <QLabel>
#include "apps/desktop/entity_studio.h"
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QListWidget>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSpinBox>
#include <QTabBar>
#include <QtConcurrentRun>
#include <QTimer>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace gams {
namespace {
const QByteArray world = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n";

TEST(ShapeLibrary, LocalRoadChangesOnlyTheChosenSharedCorners) {
    const int road = ShapeLibrary::terrainNames().indexOf(uiText("平路"));
    const auto source = ShapeLibrary::terrain(road);
    ASSERT_TRUE(source) << source.error().message.toStdString();
    const auto before = source.value().terrainSurface();
    ASSERT_EQ(before.size(), 96);
    const auto peak = before[40][0];
    const auto pit = before[62][1];
    ASSERT_NE(peak[0], pit[0]);
    auto raised = source.value().moveTerrainPoint(peak, 12);
    ASSERT_TRUE(raised);
    auto both = raised.value().moveTerrainPoint(pit, -8);
    ASSERT_TRUE(both);
    const auto after = both.value().terrainSurface();
    ASSERT_EQ(before.size(), after.size());
    int up = 0, down = 0;
    for (int i = 0; i < before.size(); ++i) {
        for (int j = 0; j < 3; ++j) {
            const auto& p = before[i][j];
            const auto& q = after[i][j];
            EXPECT_NEAR(p[2], 32., .001);
            EXPECT_NEAR(q[0], p[0], .001);
            EXPECT_NEAR(q[1], p[1], .001);
            EXPECT_NEAR(q[2], p == peak ? 44. : p == pit ? 24. : 32., .001);
            up += p == peak;
            down += p == pit;
        }
    }
    EXPECT_GT(up, 1);
    EXPECT_GT(down, 1);
    const auto under = source.value().moveTerrainPoint(pit, -32);
    ASSERT_FALSE(under);
    EXPECT_EQ(under.error().code, "shape.floor");
    std::stop_source stop;
    stop.request_stop();
    EXPECT_FALSE(source.value().moveTerrainPoint(pit, 1, stop.get_token()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(both.value().paste(draft, {16, -32, 8}));
    BrushScene preview;
    both.value().appendPreview(preview);
    const auto placed = BrushScene::build(draft);
    ASSERT_EQ(placed.brushes.size(), after.size());
    for (int i = 0; i < placed.brushes.size(); ++i) {
        const auto& brush = placed.brushes[i];
        EXPECT_NEAR(brush.low.z(), 8, .001);
        EXPECT_NEAR(brush.high.z(), preview.brushes[i].high.z() + 8, .001);
        for (const auto& face : brush.faces) {
            EXPECT_EQ(face.texture, "GRID");
            if (face.inward.z() >= 0) continue;
            for (const auto& vertex : face.vertices) {
                EXPECT_TRUE(std::any_of(after[i].begin(), after[i].end(), [&](const auto& p) {
                    return (vertex - QVector3D(p[0] + 16, p[1] - 32, p[2] + 8)).length() < .001f;
                }));
            }
        }
    }
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), world);
}

TEST(ShapeLibrary, LocalRoadOnCurvedRerolledTerrainPreservesUnrelatedBrushesAndMapping) {
    MapDraft draft(MapDocument::parse(world).value());
    FreehandStroke stroke;
    stroke.points = {{0, 0}, {100, 20}, {200, 0}};
    stroke.terrain = StrokeTerrain::Mountain;
    stroke.width = 96;
    stroke.depth = 24;
    stroke.integerPoints = true;
    ASSERT_TRUE(draft.addFreehand(stroke, "MUD", false, .5));
    const auto clip = BrushClipboard::read(draft.document().originalBytes());
    ASSERT_TRUE(clip);
    const auto varied = clip.value().terrainVariation(13);
    ASSERT_TRUE(varied);
    const auto before = varied.value().terrainSurface();
    ASSERT_FALSE(before.isEmpty());
    const auto pick = before[before.size() / 2][0];
    const auto edited = varied.value().moveTerrainPoint(pick, 5);
    ASSERT_TRUE(edited);
    const auto after = edited.value().terrainSurface();
    ASSERT_EQ(before.size(), after.size());
    const auto oldMap = MapDocument::parse(varied.value().bytes());
    const auto newMap = MapDocument::parse(edited.value().bytes());
    ASSERT_TRUE(oldMap && newMap);
    const auto& oldBrushes = oldMap.value().entities().first().brushes;
    const auto& newBrushes = newMap.value().entities().first().brushes;
    ASSERT_EQ(oldBrushes.size(), before.size());
    ASSERT_EQ(newBrushes.size(), after.size());
    BrushScene oldScene, newScene;
    varied.value().appendPreview(oldScene);
    edited.value().appendPreview(newScene);
    int unchanged = 0, shared = 0;
    for (int i = 0; i < before.size(); ++i) {
        const auto& a = oldScene.brushes[i];
        const auto& b = newScene.brushes[i];
        bool affected = false;
        for (int j = 0; j < 3; ++j) {
            const auto& p = before[i][j];
            const bool hit = std::hypot(p[0] - pick[0], p[1] - pick[1]) < .001;
            affected |= hit;
            shared += hit;
            EXPECT_NEAR(after[i][j][2], p[2] + (hit ? 5 : 0), .001);
        }
        if (!affected) {
            ++unchanged;
            EXPECT_EQ(oldMap.value().view(oldBrushes[i].span), newMap.value().view(newBrushes[i].span));
        }
        ASSERT_EQ(a.faces.size(), b.faces.size());
        for (int j = 0; j < a.faces.size(); ++j) {
            EXPECT_EQ(a.faces[j].texture, b.faces[j].texture);
            EXPECT_EQ(a.faces[j].u, b.faces[j].u);
            EXPECT_EQ(a.faces[j].v, b.faces[j].v);
        }
    }
    EXPECT_GT(unchanged, 0);
    EXPECT_GT(shared, 1);
}

TEST(ShapeLibrary, LocalRoadDialogPicksResetsProtectsSourceAndPlacesLatest) {
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    const int road = ShapeLibrary::terrainNames().indexOf(uiText("平路"));
    const auto flat = ShapeLibrary::terrain(road);
    ASSERT_TRUE(flat);
    ASSERT_TRUE(library.saveFragment("我的路面", flat.value(), "terrain"));
    QDialog parent;
    QTimer::singleShot(0, &parent, [&] {
        auto* dialog = parent.findChild<QDialog*>();
        auto reject = qScopeGuard([&] { dialog->reject(); });
        auto* list = dialog->findChild<QListWidget*>();
        auto* plan = dialog->findChild<QWidget*>("terrainPlan");
        auto* up = dialog->findChild<QPushButton*>("terrainRaise");
        auto* down = dialog->findChild<QPushButton*>("terrainLower");
        auto* reset = dialog->findChild<QPushButton*>("terrainReset");
        auto* step = dialog->findChild<QSpinBox*>("terrainStep");
        auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
        auto* preview = dialog->findChild<QLabel*>("shapePreview");
        auto* status = dialog->findChild<QLabel*>("shapePreviewStatus");
        ASSERT_TRUE(list && plan && up && down && reset && step && place && preview && status);
        auto ready = [&] { return QTest::qWaitFor([&] { return place->isEnabled(); }); };
        list->setCurrentRow(road);
        ASSERT_TRUE(ready());
        ASSERT_TRUE(plan->isVisible());
        EXPECT_FALSE(up->isEnabled());
        const auto original = preview->pixmap().toImage();
        auto pick = [&](int column) {
            const auto scale = std::min((plan->width() - 28) / 384., (plan->height() - 28) / 128.);
            QTest::mouseClick(plan, Qt::LeftButton, {}, QPoint(plan->width() / 2 + qRound(column * 32 * scale),
                                                                plan->height() / 2));
        };
        pick(0);
        ASSERT_TRUE(up->isEnabled());
        up->click();
        EXPECT_FALSE(place->isEnabled());
        ASSERT_TRUE(ready());
        EXPECT_NE(original, preview->pixmap().toImage());
        reset->click();
        EXPECT_EQ(original, preview->pixmap().toImage());
        EXPECT_FALSE(up->isEnabled());
        pick(0);
        up->click();
        list->setCurrentRow(ShapeLibrary::terrainNames().indexOf(uiText("巨石")));
        ASSERT_TRUE(ready());
        EXPECT_FALSE(plan->isVisible());
        list->setCurrentItem(list->findItems("我的路面", Qt::MatchExactly).first());
        ASSERT_TRUE(ready());
        if (auto* tabs = dialog->findChild<QTabBar*>("roadTabs")) tabs->setCurrentIndex(1);
        ASSERT_TRUE(plan->isVisible());
        EXPECT_FALSE(up->isEnabled());
        pick(-2);
        ASSERT_TRUE(up->isEnabled());
        up->click();
        ASSERT_TRUE(ready());
        up->click();
        ASSERT_TRUE(ready());
        pick(2);
        ASSERT_TRUE(down->isEnabled());
        step->setValue(12);
        down->click();
        ASSERT_TRUE(ready());
        const auto edited = preview->pixmap().toImage();
        EXPECT_NE(original, edited);
        const auto shot = qEnvironmentVariable("GAMS_ROAD_SHOT");
        if (!shot.isEmpty()) EXPECT_TRUE(dialog->grab().save(shot));
        step->setValue(32);
        down->click();
        ASSERT_TRUE(ready());
        EXPECT_EQ(status->text(), uiText("不能压到路底，请减小步长。"));
        EXPECT_EQ(edited, preview->pixmap().toImage());
        reject.dismiss();
        place->click();
    });
    const auto chosen = chooseLibraryShape(&parent, library, {});
    ASSERT_TRUE(chosen);
    EXPECT_EQ(library.readEntry("我的路面", "terrain").value(), flat.value().bytes());
    QSet<int> heights;
    for (const auto& tri : chosen->terrainSurface())
        for (const auto& p : tri) heights.insert(qRound(p[2]));
    EXPECT_EQ(heights, (QSet<int>{20, 32, 48}));
}

TEST(ShapeLibrary, TerrainRerollsKeepSeamsFootprintMaterialsAndSavedSource) {
    MapDraft draft(MapDocument::parse(world).value());
    FreehandStroke stroke;
    stroke.points = {{0, 0}, {100, 20}, {200, 0}};
    stroke.terrain = StrokeTerrain::Mountain;
    stroke.width = 96;
    stroke.depth = 24;
    stroke.integerPoints = true;
    ASSERT_TRUE(draft.addFreehand(stroke, "MUD", false, .5));
    BrushKeys keys;
    const auto& brushes = draft.document().entities().first().brushes;
    for (int i = 0; i < brushes.size(); ++i)
        keys.insert({0, i});
    auto bytes = draft.document().originalBytes();
    const auto texture = brushes.first().faces.last().texture;
    bytes.replace(texture.begin, texture.end - texture.begin, "WETMUD");
    MapDraft painted(MapDocument::parse(bytes).value());
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    ASSERT_TRUE(library.save("泥地", painted, keys, "terrain"));
    const auto original = library.load("泥地", "terrain");
    ASSERT_TRUE(original && original.value().canVaryTerrain());
    const auto first = original.value().terrainVariation(13);
    const auto second = original.value().terrainVariation(31);
    ASSERT_TRUE(first && second);
    EXPECT_NE(first.value().bytes(), second.value().bytes());
    EXPECT_EQ(first.value().bytes(), original.value().terrainVariation(13).value().bytes());
    EXPECT_EQ(original.value().bytes(), library.readEntry("泥地", "terrain").value());
    EXPECT_EQ(library.savedNames("terrain").size(), 1);
    BrushScene before, after;
    original.value().appendPreview(before);
    second.value().appendPreview(after);
    ASSERT_EQ(before.brushes.size(), after.brushes.size());
    EXPECT_LT((original.value().center() - second.value().center()).length(), .001);
    QMap<QPair<int, int>, float> heights;
    int changed = 0, shared = 0;
    for (int i = 0; i < before.brushes.size(); ++i) {
        const auto& a = before.brushes[i];
        const auto& b = after.brushes[i];
        EXPECT_NEAR(a.low.z(), b.low.z(), .001);
        for (int j = 0; j < a.faces.size(); ++j) {
            const auto& face = a.faces[j];
            const auto& varied = b.faces[j];
            EXPECT_EQ(face.texture, varied.texture);
            EXPECT_EQ(face.u, varied.u);
            EXPECT_EQ(face.v, varied.v);
            if (face.inward.z() >= 0)
                continue;
            for (auto point : face.vertices) {
                auto nearest =
                    std::min_element(varied.vertices.begin(), varied.vertices.end(), [&](auto l, auto r) {
                        return std::hypot(l.x() - point.x(), l.y() - point.y()) <
                               std::hypot(r.x() - point.x(), r.y() - point.y());
                    });
                ASSERT_NE(nearest, varied.vertices.end());
                EXPECT_NEAR(nearest->x(), point.x(), .001);
                EXPECT_NEAR(nearest->y(), point.y(), .001);
                if (std::abs(nearest->z() - point.z()) > .01)
                    ++changed;
                const auto xy = qMakePair(qRound(point.x()), qRound(point.y()));
                if (heights.contains(xy)) {
                    ++shared;
                    EXPECT_NEAR(heights.value(xy), nearest->z(), .001);
                }
                heights.insert(xy, nearest->z());
            }
        }
    }
    EXPECT_GT(changed, 0);
    EXPECT_GT(shared, 0);
    std::stop_source stopped;
    stopped.request_stop();
    EXPECT_FALSE(original.value().terrainVariation(17, stopped.get_token()));
}

TEST(ShapeLibrary, RerollButtonPlacesLatestPreviewAndReopeningRestoresTemplate) {
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain, {0, 0, 0}, {256, 128, 24}, 2, 4, "MUD"));
    BrushKeys keys;
    for (int i = 0; i < draft.document().entities().first().brushes.size(); ++i)
        keys.insert({0, i});
    ASSERT_TRUE(library.save("mud", draft, keys, "terrain"));
    ASSERT_TRUE(draft.addBox({300, 0, 0}, {320, 20, 20}, "STONE"));
    ASSERT_TRUE(library.save("box", draft, {{0, int(keys.size())}}, "terrain"));
    const auto saved = library.readEntry("mud", "terrain").value();
    QDialog parent;
    for (bool vary : {true, false}) {
        QTimer::singleShot(0, &parent, [&, vary] {
            auto* dialog = parent.findChild<QDialog*>();
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>();
            auto* reroll = dialog->findChild<QPushButton*>("rerollLibraryShape");
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            auto* preview = dialog->findChild<QLabel*>("shapePreview");
            list->setCurrentItem(list->findItems("box", Qt::MatchExactly).first());
            ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
            EXPECT_FALSE(reroll->isVisible());
            list->setCurrentItem(list->findItems("mud", Qt::MatchExactly).first());
            ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
            ASSERT_TRUE(reroll->isVisible());
            if (vary)
                for (int i = 0; i < 2; ++i) {
                    const auto previous = preview->pixmap().toImage();
                    reroll->click();
                    EXPECT_FALSE(place->isEnabled());
                    ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
                    EXPECT_NE(preview->pixmap().toImage(), previous);
                }
            close.dismiss();
            place->click();
        });
        const auto chosen = chooseLibraryShape(&parent, library, {});
        ASSERT_TRUE(chosen);
        EXPECT_EQ(chosen->bytes() == saved, !vary);
        EXPECT_EQ(library.readEntry("mud", "terrain").value(), saved);
        MapDraft dest(MapDocument::parse(world).value());
        ASSERT_TRUE(chosen->paste(dest, {64, 16, 8}));
        BrushScene preview;
        chosen->appendPreview(preview);
        const auto placed = BrushScene::build(dest);
        ASSERT_EQ(placed.brushes.size(), preview.brushes.size());
        for (int i = 0; i < placed.brushes.size(); ++i)
            EXPECT_NEAR(placed.brushes[i].high.z(), preview.brushes[i].high.z() + 8, .001);
        ASSERT_TRUE(dest.undo());
        EXPECT_EQ(dest.document().originalBytes(), world);
    }
}

TEST(ShapeLibrary, PassageProfilesKeepPortalsAndChangeOnlyChosenStations) {
    for (auto kind : {TerrainSection::Tunnel, TerrainSection::Cave}) {
        const int length = kind == TerrainSection::Tunnel ? 320 : 384;
        const auto base = terrainSectionGeometry(kind);
        ASSERT_TRUE(base);
        auto corners = [](const QList<PrimitiveSolid>& solids, int y) {
            std::set<PrimitivePoint> points;
            for (const auto& solid : solids)
                for (const auto& face : solid)
                    for (const auto& p : face)
                        if (p[1] == y) points.insert(p);
            return points;
        };
        const auto original = passagePlan(kind, {});
        std::array<std::set<PrimitivePoint>, 5> untouched;
        for (int i = 0; i < 5; ++i) {
            PassageProfile profile{};
            profile[i] = {32, 125, -8};
            const auto edited = terrainSectionGeometry(kind, profile);
            ASSERT_TRUE(edited);
            const auto plan = passagePlan(kind, profile);
            EXPECT_EQ(corners(base.value(), 0), corners(edited.value(), 0));
            EXPECT_EQ(corners(base.value(), length), corners(edited.value(), length));
            for (int j = 1; j <= 5; ++j) {
                const auto& row = plan[j];
                if (j != i+1) {
                    EXPECT_EQ(row.left, original[j].left);
                    EXPECT_EQ(row.right, original[j].right);
                    EXPECT_EQ(row.floor, original[j].floor);
                    // The original unsplit tunnel has no interior rings. Compare
                    // each untouched ring across edits at the other four positions.
                    const auto control = corners(edited.value(), row.y);
                    ASSERT_FALSE(control.empty());
                    if (untouched[j-1].empty()) untouched[j-1] = control;
                    EXPECT_EQ(untouched[j-1], control);
                    continue;
                }
                EXPECT_EQ(row.floor, 8);
                EXPECT_GT(row.right - row.left, original[j].right - original[j].left);
                const auto points = corners(edited.value(), row.y);
                EXPECT_TRUE(points.contains({double(row.left), double(row.y), 8.}));
                EXPECT_TRUE(points.contains({double(row.right), double(row.y), 8.}));
            }
        }
        for (int n = 0; n < 12; ++n) {
            PassageProfile profile{};
            for (int i = 0; i < 5; ++i) {
                const int sign = (i+n)%2 ? 1 : -1;
                profile[i] = {48 * sign, 75 + 25 * ((n + i) % 4), (n%3 - 1) * 16 * sign};
            }
            const auto map = terrainSectionMap(kind, profile);
            ASSERT_TRUE(map) << map.error().message.toStdString();
            const auto clip = BrushClipboard::read(map.value());
            ASSERT_TRUE(clip) << clip.error().message.toStdString();
            EXPECT_FALSE(clip.value().canVaryTerrain());
            const auto solids = terrainSectionGeometry(kind, profile);
            ASSERT_TRUE(solids);
            const auto plan = passagePlan(kind, profile);
            for (int j = 1; j <= 5; ++j) {
                std::set<PrimitivePoint> before, after;
                for (const auto& solid : solids.value()) {
                    bool beforePlane = false;
                    for (const auto& face : solid)
                        for (const auto& p : face)
                            if (p[1] < plan[j].y) beforePlane = true;
                    for (const auto& face : solid)
                        for (const auto& p : face)
                            if (p[1] == plan[j].y) (beforePlane ? before : after).insert(p);
                }
                ASSERT_FALSE(before.empty());
                EXPECT_EQ(before, after);
            }
        }
        for (const auto invalid : {PassageAdjustment{49,100,0}, PassageAdjustment{0,76,0},
                                   PassageAdjustment{0,100,-17}}) {
            PassageProfile profile{};
            profile[2] = invalid;
            EXPECT_FALSE(terrainSectionMap(kind, profile));
        }
    }
}

TEST(ShapeLibrary, PassageProfilesWalkAcrossEditedAndOriginalSections) {
    for (auto kind : {TerrainSection::Tunnel, TerrainSection::Cave}) {
        SCOPED_TRACE(kind == TerrainSection::Tunnel ? "tunnel" : "cave");
        const float length = kind == TerrainSection::Tunnel ? 320.f : 384.f;
        PassageProfile profile{{{-16, 100, 4}, {-24, 125, 12}, {0, 75, 0}, {24, 125, -12}, {16, 100, -4}}};
        const auto changed = terrainSectionMap(kind, profile);
        ASSERT_TRUE(changed);
        auto shape = BrushClipboard::read(changed.value());
        ASSERT_TRUE(shape);
        const auto original = BrushClipboard::read(terrainSectionMap(kind).value());
        ASSERT_TRUE(original);
        MapDraft draft(MapDocument::parse(world).value());
        ASSERT_TRUE(shape.value().paste(draft, {}));
        ASSERT_TRUE(original.value().paste(draft, {0, length, 0}));
        const auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.omitted, 0);
        for (int sign : {-1,1}) {
            SCOPED_TRACE(sign);
            QVector3D pos(0, sign > 0 ? 4 : 2*length-4, 52.02f), velocity;
            EXPECT_FALSE(scene.blocksCamera(pos));
            EXPECT_FALSE(scene.blocksCamera({0, length, 52.02f}));
            WalkerState state;
            const float goal = sign > 0 ? 2*length-4 : 4;
            float low = 52, high = 52;
            for (int i = 0; i < 500 && (goal-pos.y())*sign > 0; ++i) {
                movePlayer({scene}, state, pos, velocity, {0, float(sign), 0}, false, .01f);
                low = std::min(low, pos.z());
                high = std::max(high, pos.z());
            }
            EXPECT_LE((goal-pos.y())*sign, 0) << pos.y();
            EXPECT_NEAR(pos.z(), 52, .1);
            EXPECT_GT(high, 62);
            EXPECT_LT(low, 48);
        }
    }
}

TEST(ShapeLibrary, PassageEditorSelectsRerollsRestoresAndPlacesLatestShape) {
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    QDialog parent;
    const auto names = ShapeLibrary::terrainNames();
    for (const auto* name : {"拱形隧道","洞穴通道"}) {
        SCOPED_TRACE(name);
        const int row = names.indexOf(uiText(name));
        const auto kind = ShapeLibrary::terrainSection(row);
        const auto source = ShapeLibrary::terrain(row);
        ASSERT_TRUE(kind && source);
        PassageProfile expected{};
        expected[1] = {-32, 125, 12};
        expected[3] = {24, 75, -8};
        QTimer::singleShot(0, &parent, [&] {
            auto* dialog = parent.findChild<QDialog*>();
            auto reject = qScopeGuard([&] { dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>();
            auto* plan = dialog->findChild<QWidget*>("passagePlan");
            auto* pos = dialog->findChild<QComboBox*>("passagePosition");
            auto* offset = dialog->findChild<QSpinBox*>("passageOffset");
            auto* width = dialog->findChild<QComboBox*>("passageWidth");
            auto* rise = dialog->findChild<QSpinBox*>("passageRise");
            auto* reset = dialog->findChild<QPushButton*>("passageReset");
            auto* resetOne = dialog->findChild<QPushButton*>("passageResetPoint");
            auto* reroll = dialog->findChild<QPushButton*>("rerollLibraryShape");
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            auto* preview = dialog->findChild<QLabel*>("shapePreview");
            ASSERT_TRUE(list && plan && pos && offset && width && rise && reset && resetOne && reroll && place && preview);
            auto ready = [&] { return QTest::qWaitFor([&] { return place->isEnabled(); }); };
            list->setCurrentRow(row);
            ASSERT_TRUE(ready());
            ASSERT_TRUE(plan->isVisible() && reroll->isVisible());
            const auto initial = preview->pixmap().toImage();
            reroll->click();
            ASSERT_TRUE(ready());
            EXPECT_NE(initial, preview->pixmap().toImage());
            offset->setValue(48);
            reset->click();
            EXPECT_EQ(initial, preview->pixmap().toImage());
            EXPECT_EQ(offset->value(), 0);
            EXPECT_EQ(width->currentData().toInt(), 100);
            EXPECT_EQ(rise->value(), 0);
            offset->setValue(-48);
            list->setCurrentRow(names.indexOf(uiText("平路")));
            ASSERT_TRUE(ready());
            EXPECT_FALSE(plan->isVisible());
            list->setCurrentRow(row);
            ASSERT_TRUE(ready());
            EXPECT_EQ(initial, preview->pixmap().toImage());
            auto pick = [&](int i) {
                const auto point = QPoint(plan->width()/2, qRound(plan->height()-20-i*(plan->height()-40)/6.));
                QTest::mouseClick(plan, Qt::LeftButton, {}, point);
                EXPECT_EQ(pos->currentIndex(), i-1);
            };
            pick(2);
            offset->setValue(-32);
            width->setCurrentIndex(width->findData(125));
            rise->setValue(12);
            EXPECT_FALSE(place->isEnabled());
            pick(3);
            offset->setValue(-40);
            resetOne->click();
            EXPECT_EQ(offset->value(), 0);
            pick(4);
            offset->setValue(24);
            width->setCurrentIndex(width->findData(75));
            rise->setValue(-8);
            ASSERT_TRUE(ready());
            EXPECT_NE(initial, preview->pixmap().toImage());
            pick(2);
            EXPECT_EQ(offset->value(), -32);
            EXPECT_EQ(width->currentData().toInt(), 125);
            EXPECT_EQ(rise->value(), 12);
            const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
            if (!dir.isEmpty())
                EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath(QString("edit-%1.png").arg(row))));
            reject.dismiss();
            place->click();
        });
        const auto chosen = chooseLibraryShape(&parent, library, {});
        ASSERT_TRUE(chosen);
        ASSERT_EQ(chosen->bytes(), terrainSectionMap(*kind, expected).value());
        EXPECT_EQ(chosen->center(), source.value().center());
        EXPECT_EQ(ShapeLibrary::terrain(row).value().bytes(), source.value().bytes());
        MapDraft draft(MapDocument::parse(world).value());
        ASSERT_TRUE(chosen->paste(draft, {32, 64, 0}));
        EXPECT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), world);
    }
}

TEST(ShapeLibrary, TerrainSectionsHaveValidGridSolidsAndDistinctEntries) {
    const auto names = ShapeLibrary::terrainNames();
    ASSERT_FALSE(ShapeLibrary::terrain(names.size()));
    for (const auto& [name, kind] : std::array{
             std::pair{"拱形隧道", TerrainSection::Tunnel}, std::pair{"洞穴通道", TerrainSection::Cave},
             std::pair{"弯曲河床", TerrainSection::RiverBend}, std::pair{"直河床", TerrainSection::StraightRiver}}) {
        SCOPED_TRACE(name);
        const auto geometry = terrainSectionGeometry(kind);
        ASSERT_TRUE(geometry) << geometry.error().message.toStdString();
        const auto shape = ShapeLibrary::terrain(names.indexOf(uiText(name)));
        ASSERT_TRUE(shape) << shape.error().message.toStdString();
        EXPECT_EQ(shape.value().bytes(), terrainSectionMap(kind).value());
        const auto doc = MapDocument::parse(shape.value().bytes());
        ASSERT_TRUE(doc);
        const auto& brushes = doc.value().entities().first().brushes;
        ASSERT_EQ(brushes.size(), geometry.value().size());
        for (int i = 0; i < brushes.size(); ++i) {
            const auto& brush = brushes[i];
            EXPECT_EQ(brush.faces.size(), geometry.value()[i].size());
            EXPECT_GT(convexBrushVolume(brush).value_or(0), 1.);
            for (const auto& face : brush.faces) {
                EXPECT_EQ(face.projection, MapProjection::Valve220);
                EXPECT_EQ(doc.value().view(face.texture), "GRID");
                for (const auto& point : face.points)
                    for (double v : point) EXPECT_EQ(v, std::round(v));
            }
        }
    }
}

TEST(ShapeLibrary, TerrainSectionsCanWalkBothWaysThroughJoinedPassages) {
    for (const auto& [name, length] : {std::pair{"拱形隧道", 320.f}, std::pair{"洞穴通道", 384.f}}) {
        SCOPED_TRACE(name);
        const auto shape = ShapeLibrary::terrain(ShapeLibrary::terrainNames().indexOf(uiText(name)));
        ASSERT_TRUE(shape);
        EXPECT_FALSE(shape.value().canVaryTerrain());
        MapDraft draft(MapDocument::parse(world).value());
        ASSERT_TRUE(shape.value().paste(draft, {}));
        ASSERT_TRUE(shape.value().paste(draft, {0, length, 0}));
        const auto scene = BrushScene::build(draft);
        EXPECT_EQ(scene.omitted, 0);
        EXPECT_EQ(scene.brushes.size(), 2 * shape.value().previewKeys().size());
        for (float y = 4; y < 2*length; y += 8) {
            ASSERT_FALSE(scene.blocksCamera({0, y, 52.1f})) << y;
            ASSERT_TRUE(scene.blocksCamera({0, y, 48})) << y;
            ASSERT_TRUE(scene.blocksCamera({0, y, 168})) << y;
            for (float sign : {-1.f, 1.f}) {
                bool blocked = false;
                for (float x = 24; x < 208 && !blocked; x += 8)
                    blocked = scene.blocksCamera({x*sign, y, 52.1f});
                ASSERT_TRUE(blocked) << y;
            }
        }
        for (float direction : {-1.f, 1.f}) {
            QVector3D pos(0, direction > 0 ? 4 : 2*length-4, 52.02f), velocity;
            WalkerState state;
            const float goal = direction > 0 ? 2*length-4 : 4;
            for (int i = 0; i < 400 && (goal-pos.y())*direction > 0; ++i)
                movePlayer({scene}, state, pos, velocity, {0, direction, 0}, false, .01f);
            EXPECT_LE((goal-pos.y())*direction, 0) << pos.y();
            EXPECT_NEAR(pos.z(), 52, .1);
            EXPECT_FALSE(scene.blocksCamera(pos));
        }
    }
}

TEST(ShapeLibrary, TerrainSectionsRiverBanksMatchAndCanBeAdjustedLocally) {
    const auto names = ShapeLibrary::terrainNames();
    const auto bend = ShapeLibrary::terrain(names.indexOf(uiText("弯曲河床")));
    const auto straight = ShapeLibrary::terrain(names.indexOf(uiText("直河床")));
    ASSERT_TRUE(bend && straight);
    auto profile = [](const BrushClipboard& clip, int x) {
        QMap<int,int> heights;
        for (const auto& t : clip.terrainSurface())
            for (const auto& p : t) {
                if (qRound(p[0]) != x) continue;
                const int y = qRound(p[1]), z = qRound(p[2]);
                if (heights.contains(y)) EXPECT_EQ(heights.value(y), z);
                heights.insert(y, z);
            }
        return heights;
    };
    const QMap<int,int> portal{{-144,96}, {-112,88}, {-56,32}, {0,24}, {56,32}, {112,88}, {144,96}};
    for (const auto* shape : {&bend.value(), &straight.value()}) {
        EXPECT_TRUE(shape->canVaryTerrain());
        EXPECT_EQ(profile(*shape, 0), portal);
        EXPECT_EQ(profile(*shape, qRound(shape->halfSize().x()*2)), portal);
        EXPECT_NEAR(shape->center().y(), 0.f, .001);
        EXPECT_NEAR(shape->center().z(), 48.f, .001);
    }
    for (int i = 0; i <= 12; ++i) {
        const auto heights = profile(bend.value(), i*64);
        ASSERT_EQ(heights.size(), 7);
        EXPECT_EQ(heights.first(), 96);
        EXPECT_EQ(heights.last(), 96);
        EXPECT_EQ(heights.values()[3], 24);
        if (i == 4) EXPECT_GT(heights.keys()[3], 80);
        if (i == 8) EXPECT_LT(heights.keys()[3], -80);
    }
    const auto lowered = bend.value().moveTerrainPoint({256,96,24}, -8);
    ASSERT_TRUE(lowered);
    EXPECT_EQ(profile(lowered.value(), 256).value(96), 16);
    EXPECT_EQ(profile(lowered.value(), 0), portal);
    EXPECT_EQ(profile(lowered.value(), 768), portal);

    // Place the two centers 512 units apart, as they would be in the top view.
    MapDraft joined(MapDocument::parse(world).value());
    ASSERT_TRUE(lowered.value().paste(joined, {-384, 0, 0}));
    ASSERT_TRUE(straight.value().paste(joined, {384, 0, 0}));
    const auto scene = BrushScene::build(joined);
    ASSERT_EQ(scene.omitted, 0);
    std::array<QMap<int,int>,2> banks;
    for (const auto& brush : scene.brushes) {
        for (const auto& face : brush.faces) {
            if (face.inward.z() >= 0) continue;
            for (const auto& point : face.vertices)
                if (std::abs(point.x() - 384) < .001)
                    banks[brush.low.x() >= 384].insert(qRound(point.y()), qRound(point.z()));
        }
    }
    EXPECT_EQ(banks[0], portal);
    EXPECT_EQ(banks[1], portal);
}

TEST(ShapeLibrary, RiverPointsPreserveBothJoinsWhileChangingChannelAndDepth) {
    RiverProfile profile;
    profile.natural = false;
    profile.points = {{{-64,100,100},{-96,125,150},{0,100,100},{96,75,50},{64,100,100}}};
    const auto rows = riverStations(true,768,288,96,profile);
    const auto straight = riverStations(false,256,288,96);
    ASSERT_TRUE(rows && straight);
    ASSERT_EQ(rows.value().size(),13);
    EXPECT_EQ(rows.value().first().top,straight.value().first().top);
    auto alignedEnd = straight.value().last().top;
    for (auto& p : alignedEnd) p[0] += 768-256;
    EXPECT_EQ(rows.value().last().top,alignedEnd);
    int controls = 0;
    std::set<PrimitivePoint> expected;
    for (const auto& row : rows.value()) {
        expected.insert(row.top.begin(),row.top.end());
        EXPECT_EQ(row.top.front()[2],96);
        EXPECT_EQ(row.top.back()[2],96);
        EXPECT_EQ(row.top[1][2],88);
        EXPECT_EQ(row.top[5][2],88);
        if (!row.control) continue;
        ASSERT_EQ(row.control,++controls);
        const auto& point = profile.points[controls-1];
        EXPECT_EQ(row.top[3][1],-point.offset);
        EXPECT_EQ(row.top[4][1]-row.top[2][1],112*point.widthPercent/100.);
        EXPECT_EQ(96-row.top[3][2],72*point.depthPercent/100.);
    }
    EXPECT_EQ(controls,5);
    const auto map = riverBedMap(true,768,288,96,profile);
    ASSERT_TRUE(map) << map.error().message.toStdString();
    const auto clip = BrushClipboard::read(map.value());
    ASSERT_TRUE(clip);
    const auto surface = clip.value().terrainSurface();
    ASSERT_EQ(surface.size(),144);
    std::set<PrimitivePoint> actual;
    for (const auto& triangle : surface)
        for (const auto& p : triangle)
            actual.insert({std::round(p[0]),std::round(p[1]),std::round(p[2])});
    EXPECT_EQ(actual,expected);
    EXPECT_TRUE(clip.value().moveTerrainPoint({256,96,-12},4));
    auto deeper = profile;
    deeper.points[1].depthPercent = 200;
    auto wider = profile;
    wider.points[1].widthPercent = 150;
    const auto widened = riverStations(true,768,288,96,wider);
    ASSERT_TRUE(widened);
    const auto adjusted = riverStations(true,768,288,96,deeper);
    ASSERT_TRUE(adjusted);
    for (int i = 0; i <= 12; ++i) {
        const auto& before = rows.value()[i].top;
        const auto& after = adjusted.value()[i].top;
        if (i <= 2 || i >= 6) EXPECT_EQ(before,after);
        if (i <= 2 || i >= 6) EXPECT_EQ(before,widened.value()[i].top);
        for (int j : {0,1,5,6}) EXPECT_EQ(before[j],after[j]);
    }
    for (const auto& size : std::array{std::array{128,96,24},std::array{768,288,96},std::array{4096,2048,1024}}) {
        const auto [length,width,height] = size;
        deeper.points[1] = {-128,150,200};
        deeper.points[3] = {128,50,25};
        const auto solids = riverBedGeometry(true,length,width,height,deeper);
        ASSERT_TRUE(solids) << solids.error().message.toStdString();
        EXPECT_TRUE(terrainStripJoined(solids.value(),12,false,6));
        const auto bytes = riverBedMap(true,length,width,height,deeper);
        ASSERT_TRUE(bytes);
        const auto doc = MapDocument::parse(bytes.value());
        ASSERT_TRUE(doc);
        for (const auto& brush : doc.value().entities().first().brushes)
            ASSERT_GT(convexBrushVolume(brush).value_or(0),1.);
    }
    profile.points[2].depthPercent = 201;
    EXPECT_FALSE(riverBedMap(true,768,288,96,profile));
    profile.points[2] = {0,49,100};
    EXPECT_FALSE(riverBedMap(true,768,288,96,profile));
    profile.points[2] = {257,100,100};
    EXPECT_FALSE(riverBedMap(true,768,288,96,profile));
}

TEST(ShapeLibrary, RiverPointsPickBothChartsAndPlaceLatestSShape) {
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    QDialog parent;
    const int preset = ShapeLibrary::terrainNames().indexOf(uiText("弯曲河床"));
    ASSERT_GE(preset,0);
    QTimer::singleShot(0,&parent,[&] {
        auto* dialog = parent.findChild<QDialog*>();
        auto reject = qScopeGuard([&] { dialog->reject(); });
        auto* list = dialog->findChild<QListWidget*>();
        auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
        ASSERT_TRUE(list && place);
        list->setCurrentRow(preset);
        auto* path = dialog->findChild<QComboBox*>("riverPath");
        auto* position = dialog->findChild<QComboBox*>("riverPosition");
        auto* offset = dialog->findChild<QSpinBox*>("riverOffset");
        auto* width = dialog->findChild<QSpinBox*>("riverWidthPercent");
        auto* depth = dialog->findChild<QSpinBox*>("riverDepthPercent");
        auto* reset = dialog->findChild<QPushButton*>("riverResetPoint");
        auto* clear = dialog->findChild<QPushButton*>("riverResetAll");
        auto* plan = dialog->findChild<QWidget*>("riverPlan");
        auto* tabs = dialog->findChild<QTabBar*>("riverTabs");
        auto* local = dialog->findChild<QWidget*>("terrainPlan");
        ASSERT_TRUE(path && position && offset && width && depth && reset && clear && plan && tabs && local);
        auto ready = [&] { return QTest::qWaitFor([&] { return place->isEnabled(); }); };
        ASSERT_TRUE(ready());
        EXPECT_TRUE(plan->isVisible());
        path->setCurrentIndex(1);
        position->setCurrentIndex(1);
        EXPECT_EQ(offset->value(),-96);
        depth->setValue(125);
        width->setValue(85);
        reset->click();
        EXPECT_EQ(offset->value(),0);
        EXPECT_EQ(width->value(),100);
        EXPECT_EQ(depth->value(),100);
        clear->click();
        position->setCurrentIndex(3);
        EXPECT_EQ(offset->value(),0);
        path->setCurrentIndex(2);
        path->setCurrentIndex(1);
        ASSERT_TRUE(ready());
        const double scale = std::min((plan->width()-28.)/480.,(plan->height()-80.)/768.);
        QTest::mouseClick(plan,Qt::LeftButton,{},QPoint(qRound(plan->width()*.5-96*scale),
            qRound((plan->height()-52)*.5+128*scale)));
        ASSERT_EQ(position->currentIndex(),1);
        width->setValue(125);
        depth->setValue(150);
        QTest::mouseClick(plan,Qt::LeftButton,{},QPoint(12+(plan->width()-24)*2/3,plan->height()-26));
        ASSERT_EQ(position->currentIndex(),3);
        depth->setValue(50);
        width->setValue(75);
        EXPECT_FALSE(place->isEnabled());
        ASSERT_TRUE(ready());
        tabs->setCurrentIndex(1);
        EXPECT_TRUE(local->isVisible());
        EXPECT_FALSE(plan->isVisible());
        tabs->setCurrentIndex(0);
        EXPECT_EQ(depth->value(),50);
        EXPECT_TRUE(plan->isVisible());
        const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath("s-river.png")));
        reject.dismiss();
        place->click();
    });
    const auto chosen = chooseLibraryShape(&parent,library,{});
    ASSERT_TRUE(chosen);
    RiverProfile profile;
    profile.natural = false;
    profile.points = {{{-64,100,100},{-96,125,150},{0,100,100},{96,75,50},{64,100,100}}};
    auto expected = riverBedMap(true,768,288,96,profile);
    ASSERT_TRUE(expected);
    EXPECT_EQ(chosen->bytes(),expected.value());
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(chosen->paste(draft,{16,32,0}));
    const auto scene = BrushScene::build(draft);
    EXPECT_EQ(scene.omitted,0);
    EXPECT_EQ(scene.brushes.size(),144);
    EXPECT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),world);
}

TEST(ShapeLibrary, TerrainSectionsDialogPreviewsAndPlacesEachEntry) {
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    QDialog parent;
    const auto names = ShapeLibrary::terrainNames();
    for (const auto* name : {"拱形隧道","洞穴通道","弯曲河床","直河床"}) {
        SCOPED_TRACE(name);
        const int row = names.indexOf(uiText(name));
        ASSERT_GE(row, 0);
        const auto preset = ShapeLibrary::terrain(row);
        ASSERT_TRUE(preset);
        QTimer::singleShot(0, &parent, [&] {
            auto* dialog = parent.findChild<QDialog*>();
            auto reject = qScopeGuard([&] { dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>();
            auto* plan = dialog->findChild<QWidget*>("terrainPlan");
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            auto* preview = dialog->findChild<QLabel*>("shapePreview");
            ASSERT_TRUE(list && plan && place && preview);
            list->setCurrentRow(row);
            ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
            EXPECT_FALSE(preview->pixmap().isNull());
            EXPECT_TRUE(list->viewport()->rect().contains(list->visualItemRect(list->currentItem())));
            if (auto* tabs = dialog->findChild<QTabBar*>("riverTabs")) {
                EXPECT_EQ(ShapeLibrary::terrainSection(row),TerrainSection::RiverBend);
                tabs->setCurrentIndex(1);
            }
            EXPECT_EQ(plan->isVisible(), preset.value().canVaryTerrain());
            const auto* status = dialog->findChild<QLabel*>("shapePreviewStatus");
            ASSERT_TRUE(status);
            const auto size = preset.value().halfSize() * 2;
            EXPECT_TRUE(status->text().contains(QString::number(qRound(plan->isVisible() ? size.x() : size.y()))));
            const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
            if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath(QString::number(row)+".png")));
            reject.dismiss();
            place->click();
        });
        const auto chosen = chooseLibraryShape(&parent, library, {});
        ASSERT_TRUE(chosen);
        EXPECT_EQ(chosen->bytes(), preset.value().bytes());
    }
}

TEST(ShapeLibrary, RoadPointsPreserveEndsAndFormSolidSCurves) {
    for (int incline : {0,12,-12}) {
        for (int segments : {6,12,17,32}) {
            CurvedRoad road;
            road.straightLength = 512;
            road.incline = incline;
            road.segments = segments;
            const auto original = roadStations(road);
            ASSERT_TRUE(original);
            road.points = {{{-48,100,0},{-64,125,52},{0,100,0},{64,75,-64},{48,100,0}}};
            const auto stations = roadStations(road);
            ASSERT_TRUE(stations);
            const auto& rows = stations.value();
            EXPECT_EQ(rows.first().top,original.value().first().top);
            EXPECT_EQ(rows.last().top,original.value().last().top);
            int count = 0;
            for (int i = 0; i < rows.size(); ++i) {
                const auto& row = rows[i];
                if (!row.control) continue;
                EXPECT_EQ(row.control,++count);
                const auto& point = road.points[row.control-1];
                EXPECT_EQ(row.top[2][1],-point.offset);
                EXPECT_EQ(row.top[0][1]-row.top[4][1],road.width*point.widthPercent/100.);
                EXPECT_EQ(row.top[2][2],original.value()[i].top[2][2]+point.rise);
            }
            EXPECT_EQ(count,5);
            const auto shape = curvedRoadGeometry(road);
            ASSERT_TRUE(shape) << shape.error().message.toStdString();
            EXPECT_TRUE(terrainStripJoined(shape.value(),segments,false));
            const auto map = curvedRoadMap(road);
            ASSERT_TRUE(map);
            const auto clip = BrushClipboard::read(map.value());
            ASSERT_TRUE(clip);
            const auto surface = clip.value().terrainSurface();
            ASSERT_EQ(surface.size(),segments*8);
            std::set<PrimitivePoint> expected;
            for (const auto& row : rows) expected.insert(row.top.begin(),row.top.end());
            for (const auto& triangle : surface)
                for (const auto& p : triangle) {
                    const PrimitivePoint point{std::round(p[0]),std::round(p[1]),std::round(p[2])};
                    EXPECT_TRUE(expected.contains(point));
                }
            const auto doc = MapDocument::parse(map.value());
            ASSERT_TRUE(doc);
            for (const auto& brush : doc.value().entities().first().brushes)
                ASSERT_GT(convexBrushVolume(brush).value_or(0),1.);
        }
    }
    for (int turn : {-90,90}) {
        CurvedRoad road;
        road.turn = turn;
        auto initial = roadStations(road);
        ASSERT_TRUE(initial);
        road.points[2] = {24,125,-20};
        auto edited = roadStations(road);
        ASSERT_TRUE(edited);
        EXPECT_EQ(edited.value().first().top,initial.value().first().top);
        EXPECT_EQ(edited.value().last().top,initial.value().last().top);
        EXPECT_EQ(edited.value()[4].top,initial.value()[4].top);
        EXPECT_EQ(edited.value()[8].top,initial.value()[8].top);
        EXPECT_NE(edited.value()[6].top,initial.value()[6].top);
        EXPECT_TRUE(curvedRoadMap(road));
        road.points[2].offset = 129;
        EXPECT_FALSE(curvedRoadMap(road));
        road.radius = 128;
        road.points[2] = {turn > 0 ? -96 : 96,150,0};
        EXPECT_FALSE(curvedRoadMap(road));
    }
}

TEST(ShapeLibrary, RoadPointsDialogSelectsBothChartsResetsAndPlacesCurrentProfile) {
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    QDialog parent;
    for (const auto* name : {"弯曲路面","弯曲斜坡"}) {
        const int preset = ShapeLibrary::terrainNames().indexOf(uiText(name));
        ASSERT_GE(preset,0);
        auto settings = *ShapeLibrary::parameters(preset);
        auto& road = *settings.road;
        road.straightLength = 512;
        road.points = {{{-48,100,0},{-64,125,48},{0,100,0},{64,75,-36},{48,100,0}}};
        QTimer::singleShot(0,&parent,[&] {
            auto* dialog = parent.findChild<QDialog*>();
            auto reject = qScopeGuard([&] { dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>();
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            ASSERT_TRUE(list && place);
            list->setCurrentRow(preset);
            auto* path = dialog->findChild<QComboBox*>("roadPath");
            auto* position = dialog->findChild<QComboBox*>("roadPosition");
            auto* offset = dialog->findChild<QSpinBox*>("roadOffset");
            auto* width = dialog->findChild<QSpinBox*>("roadWidthPercent");
            auto* rise = dialog->findChild<QSpinBox*>("roadRise");
            auto* reset = dialog->findChild<QPushButton*>("roadResetPoint");
            auto* clear = dialog->findChild<QPushButton*>("roadResetAll");
            auto* plan = dialog->findChild<QWidget*>("roadPlan");
            auto* tabs = dialog->findChild<QTabBar*>("roadTabs");
            auto* local = dialog->findChild<QWidget*>("terrainPlan");
            auto* status = dialog->findChild<QLabel*>("shapePreviewStatus");
            auto* radius = dialog->findChild<QSpinBox*>("roadRadius");
            auto* length = dialog->findChild<QSpinBox*>("roadLength");
            ASSERT_TRUE(status && radius && length);
            ASSERT_TRUE(path && position && offset && width && rise && reset && clear && plan && tabs && local);
            auto ready = [&] { return QTest::qWaitFor([&] { return place->isEnabled(); }); };
            ASSERT_TRUE(ready());
            EXPECT_TRUE(radius->isVisible());
            EXPECT_FALSE(length->isVisible());
            radius->setValue(128);
            offset->setValue(-96);
            ASSERT_TRUE(QTest::qWaitFor([&] { return status->text() == uiText("内弯过紧，请减小偏移或路宽。"); }));
            EXPECT_FALSE(place->isEnabled());
            reset->click();
            radius->setValue(256);
            path->setCurrentIndex(1);
            ASSERT_TRUE(ready());
            EXPECT_TRUE(length->isVisible());
            EXPECT_FALSE(radius->isVisible());
            ASSERT_TRUE(plan->isVisible());
            EXPECT_FALSE(local->isVisible());
            position->setCurrentIndex(1);
            EXPECT_EQ(offset->value(),-64);
            width->setValue(70);
            reset->click();
            EXPECT_EQ(width->value(),100);
            EXPECT_EQ(offset->value(),0);
            clear->click();
            position->setCurrentIndex(3);
            EXPECT_EQ(offset->value(),0);
            path->setCurrentIndex(2);
            path->setCurrentIndex(1);
            ASSERT_TRUE(ready());
            // Click station 2 in the top view, then station 4 in the height chart.
            const double scale = std::min((plan->width()-28.)/256.,(plan->height()-80.)/512.);
            QTest::mouseClick(plan,Qt::LeftButton,{},QPoint(qRound(plan->width()*.5-64*scale),
                qRound((plan->height()-52)*.5+85*scale)));
            ASSERT_EQ(position->currentIndex(),1);
            width->setValue(125);
            rise->setValue(48);
            QTest::mouseClick(plan,Qt::LeftButton,{},QPoint(12+(plan->width()-24)*2/3,plan->height()-26));
            ASSERT_EQ(position->currentIndex(),3);
            width->setValue(75);
            rise->setValue(-36);
            EXPECT_FALSE(place->isEnabled());
            ASSERT_TRUE(ready());
            const int beforeSwitch = dialog->height();
            tabs->setCurrentIndex(1);
            EXPECT_TRUE(local->isVisible());
            EXPECT_FALSE(plan->isVisible());
            tabs->setCurrentIndex(0);
            EXPECT_TRUE(plan->isVisible());
            EXPECT_LE(dialog->height(),beforeSwitch + 48);
            EXPECT_EQ(rise->value(),-36);
            const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
            if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath(settings.slope ? "s-ramp.png" : "s-road.png")));
            reject.dismiss();
            place->click();
        });
        const auto chosen = chooseLibraryShape(&parent,library,{});
        ASSERT_TRUE(chosen);
        const auto generated = ShapeLibrary::generate(preset,settings);
        ASSERT_TRUE(generated);
        EXPECT_EQ(chosen->bytes(),generated.value().bytes());
        MapDraft draft(MapDocument::parse(world).value());
        ASSERT_TRUE(chosen->paste(draft,{16,32,0}));
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(),world);
    }
}

TEST(ShapeLibrary, CurvedRoadSignedGradeAndSharedGridCorners) {
    const auto names = ShapeLibrary::terrainNames();
    const int slope = names.indexOf(uiText("弯曲斜坡"));
    const int flat = names.indexOf(uiText("弯曲路面"));
    ASSERT_GE(slope,0);
    ASSERT_GE(flat,0);
    auto settings = *ShapeLibrary::parameters(slope);
    auto& road = *settings.road;
    for (int turn : {90,-90}) {
        road.turn = turn;
        for (int angle : {-18,0,18}) {
            road.incline = angle;
            auto clip = ShapeLibrary::generate(angle ? slope : flat, settings);
            ASSERT_TRUE(clip) << clip.error().message.toStdString();
            const auto surface = clip.value().terrainSurface();
            EXPECT_EQ(surface.size(),8 * road.segments);
            std::map<std::pair<int,int>,int> heights;
            for (const auto& triangle : surface)
                for (const auto& p : triangle) {
                    for (double value : p) EXPECT_NEAR(value,std::round(value),.001);
                    auto [it,inserted] = heights.emplace(std::pair{qRound(p[0]),qRound(p[1])},qRound(p[2]));
                    EXPECT_EQ(it->second,qRound(p[2]));
                }
            EXPECT_EQ(heights.size(),5*(road.segments+1));
            const int rise = heights.at({256,turn > 0 ? 256 : -256}) - heights.at({0,0});
            const double pi = std::acos(-1.);
            const double length = 2 * 256 * 12 * std::sin(pi/48);
            EXPECT_NEAR(std::atan2(rise,length)*180/pi,angle,.1);
        }
    }
    road.width = 200;
    road.radius = 128;
    EXPECT_FALSE(curvedRoadGeometry(road));
    road.radius = 320;
    road.incline = 36;
    EXPECT_FALSE(curvedRoadGeometry(road));
    EXPECT_FALSE(riverBedMap(true,0,288,96));
}

TEST(ShapeLibrary, FavoriteKeysSurviveReopenAndSeparateSameNamedSavedObjects) {
    QTemporaryDir temp;
    const QDir folder(temp.path());
    const ShapeLibrary library(folder);
    ASSERT_EQ(library.quickEntries().size(),2);
    for (const auto& entry : library.quickEntries()) ASSERT_TRUE(library.setFavorite(entry.key(),false));
    EXPECT_TRUE(ShapeLibrary(folder).quickEntries().isEmpty());
    const auto source = ShapeLibrary::terrain(0);
    ASSERT_TRUE(source);
    for (const auto& category : {QString("furniture"),QString("vehicles")}) {
        ASSERT_TRUE(library.saveFragment("A",source.value(),category));
        const ShapeEntry entry{-1,category,"A"};
        ASSERT_TRUE(library.setFavorite(entry.key(),true));
        ASSERT_TRUE(library.setFavorite(entry.key(),true));
    }
    const auto entries = ShapeLibrary(folder).quickEntries();
    ASSERT_EQ(entries.size(),2);
    EXPECT_NE(entries[0].key(),entries[1].key());
    ASSERT_TRUE(library.setFavorite(entries[0].key(),false));
    ASSERT_EQ(ShapeLibrary(folder).quickEntries().size(),1);
    EXPECT_EQ(library.quickEntries().first().key(),entries[1].key());
    EXPECT_EQ(library.readEntry("A",entries[0].category).value(),source.value().bytes());
}

TEST(ShapeLibrary, FavoriteCheckboxesPreviewAndPlaceLatestFromCreationPanel) {
    QTemporaryDir temp;
    const QDir folder(temp.filePath("shape-library"));
    QFile map(temp.filePath("test.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(world),world.size());
    map.close();
    EntityStudio studio;
    MapEditor editor(studio,nullptr,folder.absolutePath());
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(map.fileName()));
    editor.resize(1100,760);
    editor.show();
    QApplication::processEvents();
    auto& draft = *studio.activeDraft();
    const auto original = draft.document().originalBytes();
    auto* top = editor.findChild<QWidget*>("topView");
    auto* open = editor.findChild<QPushButton*>("openShapeLibrary");
    auto* combo = editor.findChild<QComboBox*>("brushPrimitive");
    auto* quick = static_cast<QuickShapePanel*>(editor.findChild<QWidget*>("quickShapePanel"));
    ASSERT_TRUE(top && open && combo && quick);
    auto* place = quick->findChild<QPushButton*>("quickPlace");
    auto* view = qobject_cast<QListView*>(combo->view());
    ASSERT_TRUE(place && view);
    const auto names = ShapeLibrary::terrainNames();
    const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
    const int slope = names.indexOf(uiText("弯曲斜坡"));
    ASSERT_GE(slope,0);
    auto toggle = [&](bool pin) {
        QTimer::singleShot(0,&editor,[&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>();
            ASSERT_TRUE(list);
            for (const auto* name : {"山体","岩壁","弯曲路面","弯曲斜坡","拱形隧道","弯曲河床"}) {
                const auto index = names.indexOf(uiText(name));
                auto* item = list->item(index);
                ASSERT_TRUE(item);
                const bool native = ShapeLibrary::nativePrimitive(index).has_value();
                const auto check = native != pin ? Qt::Checked : Qt::Unchecked;
                EXPECT_NE(item->checkState(),check);
                item->setCheckState(check);
            }
            if (!pin) return;
            list->setCurrentRow(slope);
            auto* angle = dialog->findChild<QSpinBox*>("roadIncline");
            auto* accept = dialog->findChild<QPushButton*>("placeLibraryShape");
            ASSERT_TRUE(angle && accept);
            angle->setValue(-15);
            ASSERT_TRUE(QTest::qWaitFor([&] { return accept->isEnabled(); }));
            if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath("slope.png")));
        });
        open->click();
        for (const auto* name : {"山体","岩壁"}) {
            const auto index = combo->findText(uiText(name));
            ASSERT_GE(index,0);
            EXPECT_EQ(view->isRowHidden(index),pin);
            EXPECT_EQ(bool(combo->model()->flags(combo->model()->index(index,0)) & Qt::ItemIsEnabled),!pin);
        }
        EXPECT_EQ(combo->findText(uiText("弯曲斜坡")) >= 0,pin);
    };
    toggle(true);
    ASSERT_EQ(ShapeLibrary(folder).quickEntries().size(),4);
    auto ready = [&] { return quick->isVisible() && place->isEnabled() && quick->selection().has_value(); };
    combo->setCurrentText(uiText("弯曲斜坡"));
    ASSERT_TRUE(QTest::qWaitFor(ready));
    auto* angle = quick->findChild<QSpinBox*>("roadIncline");
    auto* width = quick->findChild<QSpinBox*>("roadWidth");
    auto* direction = quick->findChild<QComboBox*>("roadDirection");
    auto* turn = quick->findChild<QSpinBox*>("roadTurn");
    ASSERT_TRUE(angle && width && direction && turn);
    EXPECT_EQ(angle->value(),12);
    angle->setValue(-22);
    angle->setValue(18);
    width->setValue(144);
    direction->setCurrentIndex(1);
    turn->setValue(75);
    turn->setValue(90);
    EXPECT_FALSE(quick->selection());
    ASSERT_TRUE(QTest::qWaitFor(ready));
    auto expected = *ShapeLibrary::parameters(slope);
    expected.road->incline = 18;
    expected.road->width = 144;
    expected.road->turn = -90;
    const auto target = ShapeLibrary::generate(slope,expected);
    ASSERT_TRUE(target);
    EXPECT_EQ(quick->selection()->bytes(),target.value().bytes());
    auto* plan = quick->findChild<QWidget*>("terrainPlan");
    auto* raise = quick->findChild<QPushButton*>("quickRaise");
    auto* reset = quick->findChild<QPushButton*>("quickReset");
    ASSERT_TRUE(plan && raise && reset);
    const auto size = target.value().halfSize()*2;
    const auto scale = std::min((plan->width()-28)/size.x(),(plan->height()-28)/size.y());
    const auto p = target.value().terrainSurface().first()[0];
    const auto center = target.value().center();
    QTest::mouseClick(plan,Qt::LeftButton,{},QPoint(qRound(plan->width()*.5+(p[0]-center.x())*scale),
                                                   qRound(plan->height()*.5-(p[1]-center.y())*scale)));
    ASSERT_TRUE(raise->isEnabled());
    raise->click();
    ASSERT_TRUE(QTest::qWaitFor(ready));
    EXPECT_NE(quick->selection()->bytes(),target.value().bytes());
    reset->click();
    EXPECT_EQ(quick->selection()->bytes(),target.value().bytes());
    if (!dir.isEmpty()) {
        EXPECT_TRUE(quick->grab().save(QDir(dir).filePath("quick.png")));
        EXPECT_TRUE(editor.grab().save(QDir(dir).filePath("editor.png")));
    }
    EXPECT_EQ(draft.document().originalBytes(),original);
    QTest::mouseClick(top,Qt::LeftButton,{},top->rect().center());
    ASSERT_TRUE(QTest::qWaitFor([&] { return draft.document().originalBytes() != original; }));
    EXPECT_EQ(BrushScene::build(draft).brushes.size(),target.value().previewKeys().size());
    const auto placed = BrushClipboard::read(draft.document().originalBytes());
    ASSERT_TRUE(placed);
    const auto actual = placed.value().terrainSurface();
    const auto preview = target.value().terrainSurface();
    ASSERT_EQ(actual.size(),preview.size());
    ASSERT_FALSE(actual.isEmpty());
    for (int i = 0; i < actual.size(); ++i)
        for (int j = 0; j < 3; ++j)
            for (int axis = 0; axis < 3; ++axis)
                EXPECT_NEAR(actual[i][j][axis]-preview[i][j][axis],
                            actual[0][0][axis]-preview[0][0][axis],.001);
    editor.undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
    combo->setCurrentText(uiText("弯曲路面"));
    ASSERT_TRUE(QTest::qWaitFor(ready));
    auto* path = quick->findChild<QComboBox*>("roadPath");
    auto* position = quick->findChild<QComboBox*>("roadPosition");
    auto* offsetInput = quick->findChild<QSpinBox*>("roadOffset");
    auto* widthInput = quick->findChild<QSpinBox*>("roadWidthPercent");
    auto* riseInput = quick->findChild<QSpinBox*>("roadRise");
    auto* segments = quick->findChild<QSpinBox*>("roadSegments");
    ASSERT_TRUE(path && position && offsetInput && widthInput && riseInput && segments);
    segments->setValue(4);
    path->setCurrentIndex(1);
    EXPECT_EQ(segments->value(),6);
    segments->setValue(18);
    position->setCurrentIndex(1);
    offsetInput->setValue(-80);
    widthInput->setValue(125);
    riseInput->setValue(32);
    position->setCurrentIndex(3);
    riseInput->setValue(-24);
    widthInput->setValue(75);
    ASSERT_TRUE(QTest::qWaitFor(ready));
    const int road = names.indexOf(uiText("弯曲路面"));
    auto custom = *ShapeLibrary::parameters(road);
    custom.road->segments = 18;
    custom.road->straightLength = 512;
    custom.road->points = {{{-48,100,0},{-80,125,32},{0,100,0},{64,75,-24},{48,100,0}}};
    const auto curved = ShapeLibrary::generate(road,custom);
    ASSERT_TRUE(curved);
    EXPECT_EQ(quick->selection()->bytes(),curved.value().bytes());
    if (!dir.isEmpty()) EXPECT_TRUE(quick->grab().save(QDir(dir).filePath("quick-road.png")));
    combo->setCurrentText(uiText("拱形隧道"));
    ASSERT_TRUE(QTest::qWaitFor(ready));
    const auto tunnel = quick->selection()->bytes();
    auto* offset = quick->findChild<QSpinBox*>("passageOffset");
    ASSERT_TRUE(offset && offset->isVisible());
    offset->setValue(16);
    ASSERT_TRUE(QTest::qWaitFor(ready));
    EXPECT_NE(quick->selection()->bytes(),tunnel);
    if (!dir.isEmpty()) EXPECT_TRUE(quick->grab().save(QDir(dir).filePath("tunnel.png")));
    combo->setCurrentText(uiText("弯曲河床"));
    ASSERT_TRUE(QTest::qWaitFor(ready));
    auto* length = quick->findChild<QSpinBox*>("libraryLength");
    ASSERT_TRUE(length);
    length->setValue(960);
    ASSERT_TRUE(QTest::qWaitFor(ready));
    EXPECT_NEAR(quick->selection()->halfSize().x(),480,.01);
    auto* riverPath = quick->findChild<QComboBox*>("riverPath");
    auto* riverPosition = quick->findChild<QComboBox*>("riverPosition");
    auto* riverOffset = quick->findChild<QSpinBox*>("riverOffset");
    auto* riverWidth = quick->findChild<QSpinBox*>("riverWidthPercent");
    auto* riverDepth = quick->findChild<QSpinBox*>("riverDepthPercent");
    ASSERT_TRUE(riverPath && riverPosition && riverOffset && riverWidth && riverDepth);
    riverPath->setCurrentIndex(1);
    riverPosition->setCurrentIndex(1);
    riverOffset->setValue(-120);
    riverWidth->setValue(125);
    riverDepth->setValue(150);
    riverPosition->setCurrentIndex(3);
    riverWidth->setValue(75);
    riverDepth->setValue(50);
    EXPECT_FALSE(quick->selection());
    ASSERT_TRUE(QTest::qWaitFor(ready));
    RiverProfile river;
    river.natural = false;
    river.points = {{{-64,100,100},{-120,125,150},{0,100,100},{96,75,50},{64,100,100}}};
    const auto riverMap = riverBedMap(true,960,288,96,river);
    ASSERT_TRUE(riverMap);
    EXPECT_EQ(quick->selection()->bytes(),riverMap.value());
    EXPECT_EQ(quick->selection()->center(),QVector3D(480,0,48));
    if (!dir.isEmpty()) EXPECT_TRUE(quick->grab().save(QDir(dir).filePath("quick-river.png")));
    toggle(false);
    EXPECT_EQ(combo->currentIndex(),0);
    EXPECT_TRUE(quick->isHidden());
    EXPECT_EQ(ShapeLibrary(folder).quickEntries().size(),2);
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(ShapeLibrary, CustomTerrainRecognizesAndReshapesOriginalMeshes) {
    QTemporaryDir folder;
    const ShapeLibrary library(QDir(folder.path()));
    const auto names = ShapeLibrary::terrainNames();
    for (auto [label,kind] : std::initializer_list<std::pair<const char*,TerrainKind>>{
            {"平路",TerrainKind::Road},{"弯曲路面",TerrainKind::Road},{"弯曲斜坡",TerrainKind::Ramp},
            {"弯曲河床",TerrainKind::River},{"直河床",TerrainKind::River},{"山体",TerrainKind::Mountain},
            {"岩壁",TerrainKind::Cliff},{"拱形隧道",TerrainKind::Tunnel},{"洞穴通道",TerrainKind::Cave},
            {"缓坡",TerrainKind::Ramp}}) {
        SCOPED_TRACE(label);
        const auto name = uiText(label);
        const auto generated = ShapeLibrary::terrain(names.indexOf(name));
        ASSERT_TRUE(generated);
        auto bytes = generated.value().bytes();
        bytes.replace("GRID","STONE");
        const auto original = BrushClipboard::read(bytes);
        ASSERT_TRUE(original);
        EXPECT_EQ(detectTerrain(original.value()),kind);
        ASSERT_TRUE(library.saveFragment(name,original.value(),"terrain"));
        const auto reopened = ShapeLibrary(QDir(folder.path())).storedShape(name,"terrain");
        ASSERT_TRUE(reopened);
        EXPECT_EQ(reopened.value().kind,kind);
        EXPECT_EQ(reopened.value().bytes,bytes);
        auto t = describeTerrain(original.value(),kind);
        auto identity = reshapeTerrain(original.value(),t);
        ASSERT_TRUE(identity);
        EXPECT_EQ(identity.value().bytes(),bytes);
        t.length = 125;
        t.width = 110;
        t.height = 120;
        if (kind == TerrainKind::River) {
            t.river.points[1] = {-32,125,150};
            t.river.points[3] = {32,75,50};
        } else {
            t.points[1] = {-24,125,12};
            t.points[3] = {24,75,-8};
        }
        if (kind == TerrainKind::Ramp) t.incline = 5;
        auto edited = reshapeTerrain(original.value(),t);
        EXPECT_TRUE(edited) << (edited ? "" : edited.error().message.toStdString());
        if (!edited) continue;
        EXPECT_NE(edited.value().bytes(),bytes);
        EXPECT_FALSE(edited.value().bytes().contains("GRID"));
        EXPECT_TRUE(edited.value().bytes().contains("STONE"));
        EXPECT_NEAR(edited.value().halfSize()[t.axis]*2,t.span*1.25,.02);
        MapDraft draft(MapDocument::parse(world).value());
        ASSERT_TRUE(edited.value().paste(draft,{16,32,0}));
        const auto scene = BrushScene::build(draft);
        EXPECT_EQ(scene.omitted,0);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(),world);
        EXPECT_EQ(library.readEntry(name,"terrain").value(),bytes);
    }
}

TEST(ShapeLibrary, CustomTerrainControlsChangeTheSelectedSectionAndKeepTextureAndOwner) {
    QTemporaryDir folder;
    ShapeLibrary library(QDir(folder.path()));
    const auto flat = ShapeLibrary::terrain(ShapeLibrary::terrainNames().indexOf(uiText("平路")));
    ASSERT_TRUE(flat);
    auto bytes = flat.value().bytes();
    bytes.replace("// GAMS-PRIMITIVE mountain","// hand-made");
    bytes.replace("GRID","MUD");
    bytes.replace("worldspawn","func_wall\"\n\"targetname\" \"bank");
    const auto original = BrushClipboard::read(world+bytes);
    ASSERT_TRUE(original);
    EXPECT_EQ(detectTerrain(original.value()),TerrainKind::Road);
    auto terrain = describeTerrain(original.value(),TerrainKind::Road);
    ASSERT_EQ(terrain.axis,0);
    terrain.points[1] = {-32,125,16};
    terrain.points[3] = {32,75,-8};
    const auto result = reshapeTerrain(original.value(),terrain);
    ASSERT_TRUE(result);
    const auto surface = result.value().terrainSurface();
    ASSERT_FALSE(surface.isEmpty());
    std::map<int,std::pair<double,double>> bounds;
    for (const auto& tri : surface)
        for (auto p : tri) {
            const int x = qRound(p[0]);
            auto it = bounds.try_emplace(x,p[1],p[1]).first;
            it->second.first = std::min(it->second.first,p[1]);
            it->second.second = std::max(it->second.second,p[1]);
            if (x == 128) EXPECT_NEAR(p[2],48,.001);
            if (x == 256) EXPECT_NEAR(p[2],24,.001);
        }
    ASSERT_TRUE(bounds.contains(128) && bounds.contains(256));
    EXPECT_NEAR(bounds[128].second-bounds[128].first,160,.001);
    EXPECT_NEAR(bounds[256].second-bounds[256].first,96,.001);
    EXPECT_NEAR((bounds[128].second+bounds[128].first)*.5,32,.001);
    EXPECT_NEAR((bounds[256].second+bounds[256].first)*.5,96,.001);
    EXPECT_EQ(bounds[0],bounds[384]);
    EXPECT_TRUE(result.value().bytes().contains("\"targetname\" \"bank\""));
    EXPECT_EQ(result.value().bytes().count("MUD"),bytes.count("MUD"));
    ASSERT_TRUE(library.saveFragment("岸",original.value(),"terrain",TerrainKind::River));
    ASSERT_TRUE(library.saveFragment("岸",original.value(),"user-山谷",TerrainKind::Object));
    EXPECT_EQ(library.storedShape("岸","terrain").value().kind,TerrainKind::River);
    auto bed = describeTerrain(original.value(),TerrainKind::River);
    bed.river.points[1].depthPercent = 150;
    const auto deeper = reshapeTerrain(original.value(),bed);
    ASSERT_TRUE(deeper);
    double lowest = 32;
    for (const auto& tri : deeper.value().terrainSurface())
        for (const auto& p : tri) {
            if (p[0] == 128) lowest = std::min(lowest,p[2]);
            if (p[1] == 0 || p[1] == 128) EXPECT_NEAR(p[2],32,.001);
        }
    EXPECT_NEAR(lowest,24,.001);
    EXPECT_EQ(library.storedShape("岸","user-山谷").value().kind,TerrainKind::Object);
    EXPECT_FALSE(library.saveFragment("岸",original.value(),"terrain",TerrainKind::Ramp));
    EXPECT_EQ(library.storedShape("岸","terrain").value().kind,TerrainKind::River);
    terrain.width = 0;
    EXPECT_FALSE(reshapeTerrain(original.value(),terrain));
    EXPECT_EQ(library.readEntry("岸","terrain").value(),original.value().bytes());
}

TEST(ShapeLibrary, CustomTerrainHandBuiltTunnelAndLongRoadUseRealSelectionAlongY) {
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({128,32,0},{256,416,16},"FLOOR"));
    ASSERT_TRUE(draft.addBox({128,32,144},{256,416,160},"ROOF"));
    ASSERT_TRUE(draft.addBox({128,32,16},{144,416,144},"LEFT"));
    ASSERT_TRUE(draft.addBox({240,32,16},{256,416,144},"RIGHT"));
    ASSERT_TRUE(draft.addBox({320,32,0},{352,64,32},"BOX"));
    const auto cube = BrushClipboard::capture(draft,{{0,4}});
    ASSERT_TRUE(cube);
    EXPECT_EQ(detectTerrain(cube.value()),TerrainKind::Object);
    const auto slab = BrushClipboard::capture(draft,{{0,0}});
    ASSERT_TRUE(slab);
    EXPECT_EQ(detectTerrain(slab.value()),TerrainKind::Road);
    QTemporaryDir folder;
    const ShapeLibrary library(QDir(folder.path()));
    ASSERT_TRUE(library.save("通道",draft,{{0,0},{0,1},{0,2},{0,3}},"terrain"));
    auto saved = library.storedShape("通道","terrain");
    ASSERT_TRUE(saved);
    EXPECT_EQ(saved.value().kind,TerrainKind::Tunnel);
    const auto tunnel = library.load("通道","terrain");
    ASSERT_TRUE(tunnel);
    for (auto* clip : {&slab.value(),&tunnel.value()}) {
        auto t = describeTerrain(*clip,detectTerrain(*clip));
        ASSERT_EQ(t.axis,1);
        t.points[1] = {-24,125,16};
        t.points[3] = {24,75,-8};
        auto result = reshapeTerrain(*clip,t);
        ASSERT_TRUE(result);
        BrushScene scene;
        result.value().appendPreview(scene);
        ASSERT_EQ(scene.brushes.size(),6*clip->previewKeys().size());
        EXPECT_EQ(result.value().bytes().count("FLOOR"),36);
        EXPECT_NEAR(scene.brushes[1].low.x(),88,.001);
        EXPECT_NEAR(scene.brushes[1].high.x(),256,.001);
        EXPECT_NEAR(scene.brushes[1].high.z(),32,.001);
        EXPECT_NEAR(scene.brushes[1].high.y(),160,.001);
        EXPECT_NEAR(scene.brushes[2].low.y(),160,.001);
        EXPECT_NEAR(scene.brushes[3].high.x(),264,.001);
        if (t.kind == TerrainKind::Tunnel) {
            EXPECT_EQ(result.value().bytes().count("ROOF"),36);
            EXPECT_GT(scene.brushes[7].low.z(),scene.brushes[1].high.z());
        }
    }
}

TEST(ShapeLibrary, CustomTerrainSavedPassagesRerollAndResetToOriginal) {
    QTemporaryDir folder;
    ShapeLibrary library(QDir(folder.path()));
    QDialog parent;
    for (const auto name : {uiText("拱形隧道"),uiText("洞穴通道")}) {
        const auto source = ShapeLibrary::terrain(ShapeLibrary::terrainNames().indexOf(name));
        ASSERT_TRUE(source);
        ASSERT_TRUE(library.saveFragment(name,source.value(),"terrain"));
        QTimer::singleShot(0,&parent,[&] {
            auto* dialog = parent.findChild<QDialog*>();
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>();
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            auto* reroll = dialog->findChild<QPushButton*>("rerollLibraryShape");
            ASSERT_TRUE(list && place && reroll);
            auto ready = [&] { return QTest::qWaitFor([&] { return place->isEnabled(); }); };
            list->setCurrentItem(list->findItems(name,Qt::MatchExactly).first());
            ASSERT_TRUE(ready());
            auto* width = dialog->findChild<QSpinBox*>("roadWidthPercent");
            auto* axis = dialog->findChild<QComboBox*>("customAxis");
            auto* reset = dialog->findChild<QPushButton*>("customRestore");
            ASSERT_TRUE(width && axis && reset && reroll->isVisible() && reroll->isEnabled());
            const int originalAxis = axis->currentIndex();
            EXPECT_EQ(originalAxis,1);
            axis->setCurrentIndex(1-originalAxis);
            ASSERT_TRUE(ready());
            reset->click();
            ASSERT_TRUE(ready());
            EXPECT_EQ(axis->currentIndex(),originalAxis);
            width->setValue(105);
            ASSERT_TRUE(ready());
            reroll->click();
            EXPECT_NE(width->value(),105);
            ASSERT_TRUE(ready());
            const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
            if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath(
                name == uiText("拱形隧道") ? "custom-tunnel.png" : "custom-cave.png")));
            reset->click();
            ASSERT_TRUE(ready());
            EXPECT_EQ(width->value(),100);
            close.dismiss();
            place->click();
        });
        const auto restored = chooseLibraryShape(&parent,library,{});
        ASSERT_TRUE(restored);
        EXPECT_EQ(restored->bytes(),source.value().bytes());
    }
}

TEST(ShapeLibrary, CustomTerrainSaveOverrideFavoritePreviewResetAndPlace) {
    QTemporaryDir folder;
    const ShapeLibrary library(QDir(folder.path()));
    const auto source = ShapeLibrary::terrain(ShapeLibrary::terrainNames().indexOf(uiText("平路")));
    ASSERT_TRUE(source);
    const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
    QDialog parent;
    const QString name = "我的山路";
    QTimer::singleShot(0,&parent,[&] {
        auto* dialog = parent.findChild<QDialog*>();
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { dialog->reject(); });
        auto* list = dialog->findChild<QListWidget*>();
        auto* save = dialog->findChild<QPushButton*>("saveLibrarySelection");
        auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
        ASSERT_TRUE(list && save && place);
        QTimer::singleShot(0,dialog,[&] {
            auto* input = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(input);
            auto cancel = qScopeGuard([&] { input->reject(); });
            auto* type = input->findChild<QComboBox*>("saveTerrainKind");
            ASSERT_TRUE(type);
            EXPECT_EQ(type->currentData().toInt(),int(TerrainKind::Road));
            input->findChild<QLineEdit*>("shapeName")->setText(name);
            if (!dir.isEmpty()) EXPECT_TRUE(input->grab().save(QDir(dir).filePath("detect.png")));
            type->setCurrentIndex(type->findData(int(TerrainKind::Ramp)));
            cancel.dismiss();
            input->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
        });
        save->click();
        auto ready = [&] { return QTest::qWaitFor([&] { return place->isEnabled(); }); };
        ASSERT_TRUE(ready());
        ASSERT_EQ(list->currentItem()->text(),name);
        list->currentItem()->setCheckState(Qt::Checked);
        auto* kind = dialog->findChild<QLabel*>("customTerrainType");
        auto* grade = dialog->findChild<QSpinBox*>("customIncline");
        auto* curve = dialog->findChild<QPushButton*>("customBend");
        auto* reset = dialog->findChild<QPushButton*>("customRestore");
        auto* width = dialog->findChild<QSpinBox*>("roadWidthPercent");
        auto* select = dialog->findChild<QComboBox*>("roadPosition");
        auto* rise = dialog->findChild<QSpinBox*>("roadRise");
        ASSERT_TRUE(kind && grade && curve && reset && width && select && rise);
        EXPECT_EQ(kind->text(),uiText("斜坡"));
        grade->setValue(8);
        curve->click();
        select->setCurrentIndex(1);
        width->setValue(135);
        rise->setValue(20);
        EXPECT_FALSE(place->isEnabled());
        ASSERT_TRUE(ready());
        if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath("custom.png")));
        reset->click();
        ASSERT_TRUE(ready());
        EXPECT_EQ(width->value(),100);
        EXPECT_EQ(rise->value(),0);
        EXPECT_EQ(grade->value(),0);
        close.dismiss();
        place->click();
    });
    auto restored = chooseLibraryShape(&parent,library,[&] { return source; });
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored->bytes(),source.value().bytes());
    const auto saved = library.storedShape(name,"terrain");
    ASSERT_TRUE(saved);
    EXPECT_EQ(saved.value().kind,TerrainKind::Ramp);
    QComboBox combo;
    combo.addItem(uiText("方块"),int(BrushPrimitive::Block));
    std::optional<BrushClipboard> placed;
    QWidget host;
    QuickShapePanel quick(ShapeLibrary(QDir(folder.path())),&combo,[&](BrushClipboard clip) { placed = clip; });
    quick.setParent(&host);
    quick.resize(240,1000);
    const int index = combo.findData(ShapeEntry{-1,"terrain",name}.key(),Qt::UserRole+1);
    ASSERT_GE(index,0);
    combo.setCurrentIndex(index);
    quick.showCurrent(true);
    auto ready = [&] { return QTest::qWaitFor([&] { return quick.selection().has_value(); }); };
    ASSERT_TRUE(ready());
    auto* length = quick.findChild<QSpinBox*>("customLength");
    auto* grade = quick.findChild<QSpinBox*>("customIncline");
    auto* rise = quick.findChild<QSpinBox*>("roadRise");
    auto* offset = quick.findChild<QSpinBox*>("roadOffset");
    auto* width = quick.findChild<QSpinBox*>("roadWidthPercent");
    auto* place = quick.findChild<QPushButton*>("quickPlace");
    ASSERT_TRUE(length && grade && rise && offset && width && place);
    length->setValue(125);
    grade->setValue(6);
    rise->setValue(16);
    offset->setValue(-32);
    width->setValue(125);
    EXPECT_FALSE(place->isEnabled());
    ASSERT_TRUE(ready());
    if (!dir.isEmpty()) EXPECT_TRUE(quick.grab().save(QDir(dir).filePath("quick-custom.png")));
    auto t = describeTerrain(source.value(),TerrainKind::Ramp);
    t.length = 125;
    t.incline = 6;
    t.points[2] = {-32,125,16};
    const auto expected = reshapeTerrain(source.value(),t);
    ASSERT_TRUE(expected);
    EXPECT_EQ(quick.selection()->bytes(),expected.value().bytes());
    place->click();
    ASSERT_TRUE(placed);
    EXPECT_EQ(placed->bytes(),expected.value().bytes());
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(placed->paste(draft,{16,32,0}));
    EXPECT_EQ(BrushScene::build(draft).omitted,0);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),world);
    EXPECT_EQ(library.readEntry(name,"terrain").value(),source.value().bytes());
}

TEST(ShapeLibrary, CustomTerrainCanReopenOlderRiverAndUntypedOrdinaryShapes) {
    QTemporaryDir folder;
    const ShapeLibrary library(QDir(folder.path()));
    QDialog parent;
    const auto source = ShapeLibrary::terrain(ShapeLibrary::terrainNames().indexOf(uiText("弯曲河床")));
    ASSERT_TRUE(source);
    const auto original = source.value().bytes();
    ASSERT_TRUE(QDir(folder.path()).mkpath("category-terrain"));
    QFile file(folder.filePath("category-terrain/shape-旧河床.gshape"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(original),original.size());
    file.close();
    ASSERT_TRUE(library.saveFragment("普通",source.value(),"terrain",TerrainKind::Object));
    QTimer::singleShot(0,&parent,[&] {
        auto* dialog = parent.findChild<QDialog*>();
        auto close = qScopeGuard([&] { dialog->reject(); });
        auto* list = dialog->findChild<QListWidget*>();
        auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
        auto ready = [&] { return QTest::qWaitFor([&] { return place->isEnabled(); }); };
        list->setCurrentItem(list->findItems("普通",Qt::MatchExactly).first());
        ASSERT_TRUE(ready());
        EXPECT_FALSE(dialog->findChild<QLabel*>("customTerrainType"));
        list->setCurrentItem(list->findItems("旧河床",Qt::MatchExactly).first());
        ASSERT_TRUE(ready());
        auto* depth = dialog->findChild<QSpinBox*>("riverDepthPercent");
        auto* position = dialog->findChild<QComboBox*>("riverPosition");
        ASSERT_TRUE(depth && position);
        position->setCurrentIndex(1);
        depth->setValue(150);
        ASSERT_TRUE(ready());
        const auto dir = qEnvironmentVariable("GAMS_SECTION_SHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(QDir(dir).filePath("legacy-river.png")));
        close.dismiss();
        place->click();
    });
    auto chosen = chooseLibraryShape(&parent,library,{});
    ASSERT_TRUE(chosen);
    EXPECT_NE(chosen->bytes(),original);
    EXPECT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(),original);
}

TEST(ShapeLibrary, EveryTerrainPresetCanBePlacedAndUndone) {
    const auto names = ShapeLibrary::terrainNames();
    ASSERT_GE(names.size(), 6);
    QSet<QByteArray> distinct;
    MapDraft dest(MapDocument::parse(world).value());
    for (int i = 0; i < names.size(); ++i) {
        SCOPED_TRACE(names[i].toStdString());
        const auto shape = ShapeLibrary::terrain(i);
        ASSERT_TRUE(shape) << shape.error().message.toStdString();
        distinct.insert(shape.value().bytes());
        const auto placed = shape.value().paste(dest, {32, -48, 16});
        ASSERT_TRUE(placed) << placed.error().message.toStdString();
        EXPECT_EQ(placed.value().size(), shape.value().previewKeys().size());
        ASSERT_TRUE(dest.undo());
        EXPECT_EQ(dest.document().originalBytes(), world);
    }
    EXPECT_EQ(distinct.size(), names.size());
    EXPECT_FALSE(ShapeLibrary::terrain(-1));
}

TEST(ShapeLibrary, SharedBrushSourceRetainsGeometryValidationAndCanStop) {
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    auto bytes = draft.document().originalBytes();
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = BrushClipboard::read(bytes, stop.get_token());
    ASSERT_FALSE(cancelled);
    EXPECT_EQ(cancelled.error().code, "shape.cancelled");
    const auto face = draft.document().entities().first().brushes.first().faces.first().span;
    bytes.remove(face.begin, face.end - face.begin);
    ASSERT_TRUE(MapDocument::parse(bytes));
    EXPECT_FALSE(BrushClipboard::read(bytes));
}

TEST(ShapeLibrary, ReopenedLibraryRetainsOnlySelectedBrushesAndOwnerFields) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QDir folder(dir.filePath("library"));
    {
        ShapeLibrary library(folder);
        MapDraft seed(MapDocument::parse(world).value());
        ASSERT_TRUE(seed.addBox({0, 0, 32}, {96, 48, 40}, "WOOD"));
        ASSERT_TRUE(seed.addBox({0, 0, 0}, {8, 8, 32}, "METAL"));
        auto bytes = seed.document().originalBytes();
        bytes += "{\n\"classname\" \"func_wall\"\n\"targetname\" \"leg\"\n" +
                 seed.document().view(seed.document().entities()[0].brushes[1].span).toByteArray() + "\n}\n";
        MapDraft source(MapDocument::parse(bytes).value());
        ASSERT_TRUE(library.save("桌子", source, {{0, 0}, {1, 0}}));
        EXPECT_FALSE(library.save("桌子", source, {{0, 1}}));
        EXPECT_FALSE(library.save("../outside", source, {{0, 1}}));
        EXPECT_FALSE(library.save("empty", source, {}));
        EXPECT_EQ(source.document().originalBytes(), bytes);
    }
    ShapeLibrary reopened(folder);
    EXPECT_EQ(reopened.savedNames(), QStringList{"桌子"});
    auto shape = reopened.load("桌子");
    ASSERT_TRUE(shape);
    MapDraft dest(MapDocument::parse(world).value());
    ASSERT_TRUE(shape.value().paste(dest, {128, 0, 0}));
    auto scene = BrushScene::build(dest);
    ASSERT_EQ(scene.brushes.size(), 2);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(128, 0, 32));
    EXPECT_EQ(scene.brushes[1].low, QVector3D(128, 0, 0));
    EXPECT_EQ(scene.brushes[0].faces.first().texture, "WOOD");
    EXPECT_EQ(scene.brushes[1].faces.first().texture, "METAL");
    EXPECT_EQ(dest.firstValue(dest.entityIdAt(1), "targetname"), "leg");
    QFile broken(folder.filePath("shape-broken.gshape"));
    ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
    broken.write("invalid");
    broken.close();
    EXPECT_FALSE(reopened.load("broken"));
    EXPECT_TRUE(reopened.load("桌子"));
}

TEST(ShapeLibrary, CategoriesKeepLegacyFilesAndIsolateSameNames) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const ShapeLibrary library(QDir(dir.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    auto legacy = BrushClipboard::capture(draft, {{0, 0}});
    ASSERT_TRUE(legacy);
    QFile original(dir.filePath("shape-样件.gshape"));
    ASSERT_TRUE(original.open(QIODevice::WriteOnly));
    ASSERT_EQ(original.write(legacy.value().bytes()), legacy.value().bytes().size());
    original.close();
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "METAL"));
    ASSERT_TRUE(library.save("样件", draft, {{0, 1}}, "terrain"));
    ASSERT_TRUE(library.save("样件", draft, {{0, 1}}, "user-庭院"));
    EXPECT_FALSE(library.save("样件", draft, {{0, 0}}, "user-庭院"));
    EXPECT_FALSE(library.save("样件", draft, {{0, 0}}, "user-../庭院"));
    EXPECT_FALSE(library.save("样件", draft, {{0, 0}}, "user-"));
    const ShapeLibrary reopened(QDir(dir.path()));
    const auto categories = reopened.categories();
    EXPECT_TRUE(std::any_of(categories.begin(), categories.end(), [](const ShapeCategory& c) {
        return c.id == "user-庭院" && c.label == "庭院";
    }));
    EXPECT_TRUE(reopened.savedNames("vehicles").isEmpty());
    EXPECT_EQ(reopened.savedNames(), QStringList{"样件"});
    EXPECT_EQ(reopened.savedNames("terrain"), QStringList{"样件"});
    EXPECT_EQ(reopened.savedNames("user-庭院"), QStringList{"样件"});
    auto old = reopened.load("样件");
    auto saved = reopened.load("样件", "user-庭院");
    ASSERT_TRUE(old && saved);
    EXPECT_EQ(old.value().bytes(), legacy.value().bytes());
    EXPECT_NE(saved.value().bytes(), old.value().bytes());
}

TEST(ShapeLibrary, RevisitingReusesPreviewAndSameSizeReplacementRefreshesPlacedShape) {
    QTemporaryDir dir;
    ShapeLibrary library(QDir(dir.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    ASSERT_TRUE(library.save("sample", draft, {{0, 0}}, "vehicles"));
    QDialog parent;
    QTimer::singleShot(0, [&] {
        auto* dialog = parent.findChild<QDialog*>();
        ASSERT_TRUE(dialog);
        auto rejectOnFailure = qScopeGuard([&] { dialog->reject(); });
        auto* categories = dialog->findChild<QComboBox*>("browseShapeCategory");
        auto* preview = dialog->findChild<QLabel*>("shapePreview");
        auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
        ASSERT_TRUE(categories && preview && place);
        const int row = categories->findData("vehicles");
        const int empty = categories->findData("furniture");
        auto revisit = [&] {
            categories->setCurrentIndex(empty);
            categories->setCurrentIndex(row);
        };
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        ASSERT_FALSE(preview->pixmap().isNull());
        const auto key = preview->pixmap().cacheKey();
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        EXPECT_EQ(preview->pixmap().cacheKey(), key);
        const auto bytes = library.readEntry("sample", "vehicles");
        ASSERT_TRUE(bytes);
        auto changed = bytes.value();
        changed.replace("WOOD", "IRON");
        ASSERT_NE(changed, bytes.value());
        QFile file(dir.filePath("category-vehicles/shape-sample.gshape"));
        auto replace = [&](const QByteArray& data) {
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            const bool ok = file.write(data) == data.size() && file.flush();
            file.close();
            return ok;
        };
        ASSERT_TRUE(replace(changed));
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        EXPECT_NE(preview->pixmap().cacheKey(), key);
        ASSERT_TRUE(replace("broken"));
        revisit();
        auto* status = dialog->findChild<QLabel*>("shapePreviewStatus");
        ASSERT_TRUE(status);
        ASSERT_TRUE(QTest::qWaitFor([&] { return status->text() != uiText("正在载入预览…"); }));
        EXPECT_FALSE(place->isEnabled());
        EXPECT_TRUE(preview->pixmap().isNull());
        ASSERT_TRUE(replace(changed));
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        rejectOnFailure.dismiss();
        place->click();
    });
    auto selected = chooseLibraryShape(&parent, library, {});
    ASSERT_TRUE(selected);
    EXPECT_TRUE(selected->bytes().contains("IRON"));
    EXPECT_FALSE(selected->bytes().contains("WOOD"));
}

TEST(ShapeLibrary, PendingPreviewAllowsCancelAndDoubleClickPlacesOnlyCurrentSelection) {
    QTemporaryDir dir;
    const ShapeLibrary library(QDir(dir.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "IRON"));
    ASSERT_TRUE(library.save("a", draft, {{0, 0}}, "vehicles"));
    ASSERT_TRUE(library.save("b", draft, {{0, 1}}, "vehicles"));

    // Hold the executor so pending, superseded and closed requests are deterministic.
    auto* pool = QThreadPool::globalInstance();
    const int limit = pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    QSemaphore release;
    auto blocked = QtConcurrent::run(pool, [&] { release.acquire(); });
    auto cleanup = qScopeGuard([&] {
        release.release();
        blocked.waitForFinished();
        pool->setMaxThreadCount(limit);
    });
    QDialog parent;
    for (bool close : {true, false}) {
        QTimer::singleShot(0, &parent, [&, close] {
            auto* dialog = parent.findChild<QDialog*>();
            ASSERT_TRUE(dialog);
            auto rejectOnFailure = qScopeGuard([&] { dialog->reject(); });
            auto* categories = dialog->findChild<QComboBox*>("browseShapeCategory");
            auto* list = dialog->findChild<QListWidget*>();
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            ASSERT_TRUE(categories && list && place);
            categories->setCurrentIndex(categories->findData("vehicles"));
            ASSERT_EQ(list->count(), 2);
            list->itemDoubleClicked(list->currentItem());
            list->setCurrentRow(1);
            EXPECT_FALSE(place->isEnabled());
            if (close) return;
            release.release();
            ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
            ASSERT_TRUE(dialog->isVisible()); // The double click was for row zero.
            list->setCurrentRow(0);
            list->setCurrentRow(1);
            list->itemDoubleClicked(list->currentItem());
            // Bound the test if deferred placement fails.
            QTimer::singleShot(5000, dialog, &QDialog::reject);
            rejectOnFailure.dismiss();
        });
        const auto result = chooseLibraryShape(&parent, library, {});
        if (close) EXPECT_FALSE(result);
        else {
            ASSERT_TRUE(result);
            EXPECT_TRUE(result->bytes().contains("IRON"));
            EXPECT_FALSE(result->bytes().contains("WOOD"));
        }
    }
}

TEST(ShapeLibrary, PanelSavesSelectionReopensPreviewsCancelsAndPlacesCopy) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QDir folder(temp.filePath("shape-library"));
    const QString name = "桌椅", custom = "客厅";
    const auto customDir = folder.filePath("category-user-" + custom);
    const auto file = "shape-" + name + ".gshape";
    QFile map(temp.filePath("test.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(world), world.size());
    map.close();
    EntityStudio studio;
    MapEditor editor(studio, nullptr, folder.absolutePath());
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(map.fileName()));
    editor.resize(1100, 760);
    editor.show();
    QApplication::processEvents();
    auto& draft = *studio.activeDraft();
    ASSERT_TRUE(draft.addBox({-32, -32, 0}, {32, 32, 32}, "WOOD"));
    studio.refreshDraft();
    editor.frame();
    auto* top = editor.findChild<QWidget*>("topView");
    auto* open = editor.findChild<QPushButton*>("openShapeLibrary");
    ASSERT_TRUE(top && open);
    const auto center = top->rect().center();
    QTest::mouseClick(top, Qt::LeftButton, {}, center);
    const auto before = draft.document().originalBytes();
    ASSERT_TRUE(open->isEnabled());
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto screenshot = qEnvironmentVariable("GAMS_SHAPE_LIBRARY_SCREENSHOT");
        if (!screenshot.isEmpty()) EXPECT_TRUE(dialog->grab().save(screenshot));
        auto* save = dialog->findChild<QPushButton*>("saveLibrarySelection");
        EXPECT_TRUE(save && save->isEnabled());
        if (save && save->isEnabled()) {
          for (bool create : {false, true}) {
            QTimer::singleShot(0, [&, create] {
                auto* input = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(input);
                input->findChild<QLineEdit*>("shapeName")->setText(name);
                auto* category = input->findChild<QComboBox*>("saveShapeCategory");
                if (create) category->setEditText(custom);
                else category->setCurrentIndex(category->findData("furniture"));
                input->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
                if (input->isVisible()) { input->reject(); FAIL() << "Save failed"; }
            });
            save->click();
            auto* browse = dialog->findChild<QComboBox*>("browseShapeCategory");
            EXPECT_EQ(browse->currentData().toString(), create ? "user-" + custom : "furniture");
            ASSERT_TRUE(dialog->findChild<QListWidget*>()->currentItem());
            EXPECT_EQ(dialog->findChild<QListWidget*>()->currentItem()->text(), name);
          }
        }
        dialog->reject();
    });
    open->click();
    ASSERT_TRUE(QFileInfo::exists(QDir(customDir).filePath(file)));
    ASSERT_TRUE(QFileInfo::exists(folder.filePath("category-furniture/" + file)));
    ASSERT_EQ(draft.document().originalBytes(), before);
    for (bool cancel : {true, false}) {
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto* category = dialog->findChild<QComboBox*>("browseShapeCategory");
            auto* list = dialog->findChild<QListWidget*>();
            EXPECT_EQ(category->currentData().toString(), "terrain");
            EXPECT_GE(list->count(), ShapeLibrary::terrainNames().size());
            category->setCurrentIndex(category->findData(cancel ? "furniture" : "user-" + custom));
            const auto items = list->findItems(name, Qt::MatchExactly);
            if (items.isEmpty()) { dialog->reject(); FAIL() << "Saved entry missing"; }
            list->setCurrentItem(items.first());
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            if (!QTest::qWaitFor([&] { return place->isEnabled(); })) {
                dialog->reject();
                FAIL() << "Cannot place saved entry";
            }
            place->click();
        });
        open->click();
        const auto target = center + QPoint(64, 32);
        QTest::mouseMove(top, target);
        EXPECT_EQ(draft.document().originalBytes(), before);
        if (cancel) QTest::keyClick(top, Qt::Key_Escape);
        else QTest::mouseClick(top, Qt::LeftButton, {}, target);
    }
    EXPECT_EQ(BrushScene::build(draft).brushes.size(), 2);
    editor.undo(false);
    EXPECT_EQ(draft.document().originalBytes(), before);
}
} // namespace
} // namespace gams
