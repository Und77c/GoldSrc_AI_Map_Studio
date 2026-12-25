#include "apps/desktop/walk_entities.h"
#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/brush_reshape.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/carve_merge.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "core/bsp_core/bsp.h"
#include "services/compiler/carve_seams.h"
#include "services/compiler/history.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/carve_stamp.h"
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QMenu>
#include <QTest>
#include <QtEndian>
#include <gtest/gtest.h>

namespace gams {
namespace {
MapDraft world(bool valve = true) {
    return MapDraft(MapDocument::parse(valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                                             : "{\n\"classname\" \"worldspawn\"\n}\n")
                        .value());
}
bool inside(const SceneBrush& brush, QVector3D p) {
    for (const auto& face : brush.faces)
        if (QVector3D::dotProduct(face.inward, p) <= face.distance)
            return false;
    return true;
}
TEST(BrushCarve, DoorAndWindowLeaveIndependentTexturedWallsAndSingleUndo) {
    for (bool valve : {false, true}) {
        for (int sill : {0, 32}) {
            auto d = world(valve);
            ASSERT_TRUE(d.addBox({-128, -96, -16}, {128, 96, 0}, "FLOOR"));
            ASSERT_TRUE(d.addBox({-96, -8, 0}, {96, 8, 112}, "BRICK"));
            ASSERT_TRUE(d.paintFace(0, 1, 0, "TRIM", FaceMapping{{13, -5}, {2, 0.5}}));
            ASSERT_TRUE(d.addBox({-32, -24, double(sill)}, {32, 24, 88}, "CUTTER"));
            auto group = QUuid::createUuid();
            ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), {{0, 0}, {0, 1}}, group));
            const auto before = d.document().originalBytes();
            const auto rev = d.revision();
            auto original = BrushScene::build(d);
            auto result = BrushReshape::carve(d, original, {0, 2});
            ASSERT_TRUE(result) << result.error().message.toStdString();
            EXPECT_EQ(result.value(), 1);
            EXPECT_EQ(d.revision(), rev + 1);
            auto scene = BrushScene::build(d);
            ASSERT_EQ(scene.omitted, 0);
            ASSERT_EQ(scene.brushes.size(), sill ? 5 : 4);
            EXPECT_EQ(scene.brushes.first().group, group);
            for (int i = 1; i < scene.brushes.size(); ++i)
                EXPECT_TRUE(scene.brushes[i].group.isNull());
            for (auto& brush : d.document().entities().first().brushes) {
                for (auto& face : brush.faces) {
                    EXPECT_EQ(face.projection, valve ? MapProjection::Valve220 : MapProjection::Classic);
                    EXPECT_NE(d.display(face.texture), "CUTTER");
                    if (d.display(face.texture) == "TRIM") {
                        EXPECT_EQ(face.shift[0], 13);
                        EXPECT_EQ(face.scale[1], 0.5);
                    }
                }
            }
            for (float x = -107.5f; x < 110; x += 8) {
                for (float z = 1.25f; z < 122; z += 7) {
                    const QVector3D p(x, 3.5f, z);
                    int count = 0;
                    for (const auto& b : scene.brushes)
                        count += inside(b, p);
                    EXPECT_EQ(count, inside(original.brushes[1], p) && !inside(original.brushes[2], p));
                }
            }
            QVector3D eye(0, -64, 36.015f);
            WalkerState state;
            QVector3D velocity;
            for (int step = 0; step < 30; ++step)
                movePlayer({scene}, state, eye, velocity, {0, 1, 0}, false, 0.025f);
            if (sill)
                EXPECT_LT(eye.y(), 0);
            else
                EXPECT_GT(eye.y(), 40);
            const auto carved = d.document().originalBytes();
            EXPECT_FALSE(BrushReshape::carve(d, original, {0, 2}));
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), before);
            ASSERT_TRUE(d.redo());
            EXPECT_EQ(d.document().originalBytes(), carved);
            ASSERT_TRUE(d.paintBrush(0, 1, "EDITED"));
            scene = BrushScene::build(d);
            EXPECT_EQ(scene.brushes[1].faces.first().texture, "EDITED");
            EXPECT_NE(scene.brushes[2].faces.first().texture, "EDITED");
        }
    }
}

TEST(BrushCarve, ObliqueCutterUsesActualPlanesAcrossOwnersAndPreservesHiddenBrush) {
    for (auto shape : {BrushPrimitive::Wedge, BrushPrimitive::Cylinder}) {
        auto d = world();
        ASSERT_TRUE(d.addBox({-72, -20, 0}, {72, -6, 80}, "FIRST"));
        ASSERT_TRUE(d.addBox({-72, 5, 0}, {72, 20, 80}, "SECOND"));
        auto owner = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
        ASSERT_TRUE(owner);
        ASSERT_TRUE(
            d.apply(d.revision(), {{PairAction::Append, owner.value().first, 0, "targetname", "wall"}}));
        ASSERT_TRUE(d.addBox({-8, -2, 20}, {8, 2, 36}, "CLIP"));
        ASSERT_TRUE(d.addPrimitive(shape, {-36, -36, 8}, {36, 36, 72}, 2, 8, "CUT"));
        const auto before = d.document().originalBytes();
        auto source = BrushScene::build(d);
        auto result = BrushReshape::carve(d, source, {0, 2}, ClipGroup);
        ASSERT_TRUE(result) << result.error().message.toStdString();
        EXPECT_EQ(result.value(), 2);
        EXPECT_EQ(d.firstValue(owner.value().first, "targetname"), "wall");
        EXPECT_TRUE(d.document().view(d.document().entities().at(d.rowOfEntity(owner.value().first)).span)
                        .toByteArray().contains("GAMS-CARVED"));
        auto scene = BrushScene::build(d);
        EXPECT_EQ(scene.omitted, 0);
        int hidden = 0;
        for (const auto& b : scene.brushes)
            hidden += (b.displayGroups & ClipGroup) != 0;
        EXPECT_EQ(hidden, 1);
        for (float y : {-12.5f, 12.5f}) {
            const int expectedOwner = y < 0 ? 0 : owner.value().first;
            for (float x = -71.375f; x < 72; x += 4) {
                for (float z = 0.625f; z < 80; z += 4) {
                    QVector3D p(x, y, z);
                    int walls = 0;
                    for (const auto& b : scene.brushes) {
                        if (inside(b, p)) {
                            ++walls;
                            EXPECT_EQ(b.entity, expectedOwner);
                        }
                    }
                    ASSERT_EQ(walls, inside(source.brushes[2], p) ? 0 : 1);
                }
            }
        }
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), before);
    }
}

TEST(BrushCarve, RecessDoesNotSplitFloorWithPlanesAboveIt) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-62, -81, -15}, {75, 65, 17}, 0, 16, "GRID", false));
    const auto before = d.document().originalBytes();
    const auto src = BrushScene::build(d);
    ASSERT_TRUE(BrushReshape::carve(d, src, {0, 1}));
    const auto reopened = MapDocument::parse(d.document().originalBytes());
    ASSERT_TRUE(reopened);
    const auto& floor = reopened.value().entities().front().brushes;
    // Two end caps and the bottom eight facets of the horizontal cylinder.
    EXPECT_EQ(floor.size(), 10);
    for (const auto& piece : floor)
        EXPECT_GT(convexBrushVolume(piece).value_or(0), 8.);
    auto scene = BrushScene::build(d);
    EXPECT_EQ(scene.omitted, 0);
    for (float y = -143.5f; y < 144; y += 1)
        for (float z = -15.75f; z < 0; z += .5f) {
            const QVector3D p(2, y, z);
            int hits = 0;
            for (const auto& b : scene.brushes)
                hits += inside(b, p);
            ASSERT_EQ(hits, !inside(src.brushes[1], p)) << y << " " << z;
        }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, ShallowRockFoldPreservesTheWallAndUndoAcrossMapRoundTrip) {
    for (bool valve : {false, true}) {
        auto d = world(valve);
        ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {-68, -81, -11}, {75, 65, 17}, 2, 8, "CUT", true,
                                   false, 1., 37));
        const auto original = d.document().originalBytes();
        const auto src = BrushScene::build(d);
        ASSERT_EQ(src.brushes.size(), 2);
        ASSERT_TRUE(BrushReshape::carve(d, src, {0, 1}));
        const auto reopened = MapDocument::parse(d.document().originalBytes());
        ASSERT_TRUE(reopened);
        MapDraft copy(reopened.value());
        const auto scene = BrushScene::build(copy);
        ASSERT_EQ(scene.omitted, 0);
        // The two almost coplanar triangles now share one cap.
        EXPECT_EQ(scene.brushes.size(), 12);
        for (const auto& brush : scene.brushes)
            for (const auto& face : brush.faces)
                EXPECT_EQ(face.texture, "GRID");
        for (float x = -80.25f; x < 84; x += 4)
            for (float y = -87.75f; y < 72; y += 4)
                for (float z = -15.375f; z < 0; z += 1) {
                    const QVector3D point(x, y, z);
                    float depth = 1000;
                    for (const auto& face : src.brushes[1].faces)
                        depth = std::min(depth, QVector3D::dotProduct(face.inward, point) - face.distance);
                    int hits = 0;
                    for (const auto& piece : scene.brushes)
                        hits += inside(piece, point);
                    ASSERT_LE(hits, 1);
                    if (depth < -.001f || depth > .126f)
                        ASSERT_EQ(hits, depth < 0) << x << " " << y << " " << z;
                }
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), original);
    }
}

TEST(BrushCarve, CrossingGroovesKeepUsableTextureAxesAndUndo) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-95, -34, -10}, {95, 34, 13}, 0, 12, "CUT", false));
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 1}));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-33, -91, -12}, {37, 91, 12}, 1, 12, "CUT", false));
    const auto before = d.document().originalBytes();
    const auto source = BrushScene::build(d);
    ASSERT_TRUE(BrushReshape::carve(d, source, {0, source.brushes.last().index}));
    const auto result = BrushScene::build(d);
    ASSERT_EQ(result.omitted, 0);
    for (const auto& piece : result.brushes)
        for (const auto& face : piece.faces) {
            EXPECT_EQ(face.texture, "GRID");
            const auto n = QVector3D::crossProduct(face.u.normalized(), face.v.normalized());
            EXPECT_GE(std::abs(QVector3D::dotProduct(n, face.inward)), .02f);
        }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, CrossingRoundGroovesAvoidSmallFragmentsWithoutFillingTheCut) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-95, -34, -10}, {95, 34, 13}, 0, 20, "CUT", true));
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 1}));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-35, -91, -12}, {35, 91, 12}, 1, 20, "CUT", true));
    const auto before = d.document().originalBytes();
    const auto scene = BrushScene::build(d);
    ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}));
    const auto result = BrushScene::build(d);
    EXPECT_EQ(result.omitted, 0);
    for (const auto& b : d.document().entities().first().brushes)
        EXPECT_GE(convexBrushVolume(b).value_or(0), 8.);
    for (float x = -98.37f; x < 99; x += 4)
        for (float y = -93.29f; y < 95; y += 4)
            for (float z : {-13.3f, -8.71f, -2.19f}) {
                const QVector3D p(x, y, z);
                auto count = [&](const BrushScene& s) {
                    return std::count_if(s.brushes.cbegin(), s.brushes.cend(),
                                         [&](const SceneBrush& b) { return inside(b, p); });
                };
                EXPECT_EQ(count(result), inside(scene.brushes.last(), p) ? 0 : count(scene));
            }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, SecondCutRejoinsAlignedFragmentsButKeepsEditedSeams) {
    auto d = world();
    ASSERT_TRUE(d.addBox({0, 0, 0}, {32, 32, 4}, "GRID"));
    ASSERT_TRUE(d.addBox({1, 1, -1}, {40, 40, 5}, "CUT"));
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 1}));
    const auto first = BrushScene::build(d);
    ASSERT_EQ(first.brushes.size(), 2);
    const bool alongX = first.brushes[0].high.x() < 32;
    ASSERT_TRUE(d.addBox({alongX ? -1. : .5, alongX ? .5 : -1., -1}, {40, 40, 5}, "CUT"));
    for (bool edited : {false, true}) {
        auto bytes = d.document().originalBytes();
        if (edited)
            bytes.replace(" GRID ", " STONE ");
        MapDraft reopened(MapDocument::parse(bytes).value());
        const auto scene = BrushScene::build(reopened);
        int risk = -1;
        ASSERT_TRUE(BrushReshape::carve(reopened, scene, {0, 2}, 0, &risk));
        EXPECT_EQ(risk, edited ? 1 : 0);
        const auto& pieces = reopened.document().entities().first().brushes;
        EXPECT_EQ(pieces.size(), edited ? 2 : 1) << reopened.document().originalBytes().constData();
        if (!edited) {
            ASSERT_EQ(pieces.size(), 1);
            EXPECT_FALSE(verifiedStamp(reopened.document().view(pieces.first().span).toByteArray()).isEmpty());
        }
        double volume = 0;
        for (const auto& piece : pieces)
            volume += convexBrushVolume(piece).value_or(0);
        EXPECT_NEAR(volume, 64., .001);
        ASSERT_TRUE(reopened.undo());
        EXPECT_EQ(reopened.document().originalBytes(), bytes);
    }
}

TEST(BrushCarve, RidgeCheckRejectsGapsAndOverlapsAtTheSamePivot) {
    // Two prisms fill a square. The separator pivots around the Z axis.
    const CarveRidge ridge{{{0, 0, 0}, {0, 0, 16}}};
    const QByteArray caps =
        "( 1 1 0 ) ( 2 1 0 ) ( 1 2 0 ) GRID 0 0 0 1 1\n"
        "( 1 1 16 ) ( 1 2 16 ) ( 2 1 16 ) GRID 0 0 0 1 1\n"
        "( 64 0 0 ) ( 64 0 16 ) ( 64 64 0 ) GRID 0 0 0 1 1\n";
    auto pair = [&](int top, int bottom) {
        return "{\n" + caps +
            "( 0 0 0 ) ( 0 64 0 ) ( 0 0 16 ) GRID 0 0 0 1 1\n"
            "( 0 64 0 ) ( 64 64 0 ) ( 0 64 16 ) GRID 0 0 0 1 1\n"
            "( 0 0 0 ) ( 0 0 16 ) ( 64 " + QByteArray::number(top) + " 0 ) GRID 0 0 0 1 1\n}\n{\n" + caps +
            "( 0 0 0 ) ( 0 0 16 ) ( 64 0 0 ) GRID 0 0 0 1 1\n"
            "( 0 0 0 ) ( 64 " + QByteArray::number(bottom) + " 0 ) ( 0 0 16 ) GRID 0 0 0 1 1\n}";
    };
    const auto original = pair(16, 16);
    EXPECT_TRUE(sameCarveBoundary(original, pair(32, 32), &ridge));
    EXPECT_FALSE(sameCarveBoundary(original, pair(33, 32), &ridge));
    EXPECT_FALSE(sameCarveBoundary(original, pair(32, 33), &ridge));
    const CarveRidge invalid{};
    EXPECT_FALSE(sameCarveBoundary(original, original, &invalid));
}

TEST(BrushCarve, BoundaryCheckDistinguishesEqualVolumeFromEqualShape) {
    auto d = world();
    ASSERT_TRUE(d.addBox({0, 0, 0}, {64, 80, 10}, "GRID"));
    auto part = [&](int i) {
        return d.document().view(d.document().entities().first().brushes[i].span).toByteArray();
    };
    const auto original = part(0);
    auto cut = BrushReshape::cut(d, BrushScene::build(d).brushes.first(), {32, 0, 0}, {32, 80, 0},
                                 {0, 0, 10}, ClipSide::Both);
    ASSERT_TRUE(cut);
    ASSERT_TRUE(cut.value().commit(d));
    ASSERT_EQ(d.document().entities().first().brushes.size(), 2);
    EXPECT_TRUE(sameCarveBoundary(original, part(1) + '\n' + part(0)));
    EXPECT_FALSE(sameCarveBoundary(original, part(0) + '\n' + part(0)));
    EXPECT_FALSE(sameCarveBoundary(original, part(1)));
    EXPECT_FALSE(sameCarveBoundary(original, "{"));
    const auto& halves = d.document().entities().first().brushes;
    EXPECT_TRUE(sameSplitUnion(halves[0], halves[1], halves[1], halves[0]));
    EXPECT_FALSE(sameSplitUnion(halves[0], halves[1], halves[1], halves[1]));
}

TEST(BrushCarve, CrossingFractionalGroovesKeepThePlanesAndAvoidSmallCaps) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-95, -34, -10}, {95, 34, 13}, 0, 10, "CUT", false));
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 1}));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-34, -91, -12}, {36, 91, 12}, 1, 10, "CUT", false));
    const auto before = d.document().originalBytes();
    const auto scene = BrushScene::build(d);
    int risk = -1;
    ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}, 0, &risk));
    EXPECT_EQ(risk, 0);
    for (const auto& brush : d.document().entities().first().brushes)
        EXPECT_GE(convexBrushVolume(brush).value_or(0), 8.);
    const auto result = BrushScene::build(d);
    ASSERT_EQ(result.omitted, 0);
    for (float x = -41.37f; x < 42; x += 2)
        for (float y = -40.29f; y < 41; y += 2)
            for (float z : {-11.71f, -8.27f, -3.61f}) {
                const QVector3D p(x, y, z);
                const auto hits = [&](const BrushScene& s) {
                    return std::count_if(s.brushes.cbegin(), s.brushes.cend(),
                                         [&](const SceneBrush& b) { return inside(b, p); });
                };
                ASSERT_EQ(hits(result), inside(scene.brushes.last(), p) ? 0 : hits(scene));
            }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, RepartitionThinWallAcrossPreviousCutWithoutFillingEitherOpening) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-104, -1, 0}, {104, 1, 112}, "GRID"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-74, -17, 12}, {8, 17, 97}, 1, 16, "CUT", true));
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 1}));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-8, -14, 22}, {75, 14, 89}, 1, 16, "CUT", true));
    const auto scene = BrushScene::build(d);
    const auto before = d.document().originalBytes();
    int risks = -1;
    ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}, 0, &risks));
    EXPECT_EQ(risks, 0);
    for (const auto& brush : d.document().entities().first().brushes)
        EXPECT_GE(convexBrushVolume(brush).value_or(0), 8.);
    const auto result = BrushScene::build(d);
    ASSERT_EQ(result.omitted, 0);
    for (float x = -16.31f; x < 17; x += .5f)
        for (float z = .17f; z < 112; z += .5f) {
            const QVector3D p(x, .25f, z);
            auto hits = [&](const BrushScene& group) {
                return std::count_if(group.brushes.cbegin(), group.brushes.cend(),
                                     [&](const SceneBrush& b) { return inside(b, p); });
            };
            ASSERT_EQ(hits(result), inside(scene.brushes.last(), p) ? 0 : hits(scene));
        }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, RemovingTetrahedralCapKeepsTheFractionalRockOutline) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {-83, -62, -10}, {31, 65, 14}, 2, 6, "GRID", false, false, 1., 49));
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 1}));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-17, -81, -9}, {58, 78, 13}, 1, 6, "GRID", false));
    const auto second = BrushScene::build(d);
    ASSERT_TRUE(BrushReshape::carve(d, second, {0, second.brushes.last().index}));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cone, {-33, -36, -13}, {85, 38, 16}, 2, 6, "GRID", false));
    const auto scene = BrushScene::build(d);
    const auto before = d.document().originalBytes();
    int risks = -1;
    ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}, 0, &risks));
    EXPECT_EQ(risks, 0);
    const auto& doc = d.document();
    for (const auto& brush : doc.entities().first().brushes) {
        EXPECT_GE(convexBrushVolume(brush).value_or(0), 8.);
        EXPECT_FALSE(verifiedStamp(doc.view(brush.span).toByteArray()).isEmpty());
    }
    EXPECT_EQ(BrushScene::build(d).omitted, 0);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, SphereAcrossFourTilesAvoidsShortSeams) {
    auto d = world();
    for (int x = 0; x < 2; ++x)
        for (int y = 0; y < 2; ++y)
            ASSERT_TRUE(d.addBox({-144. + 144 * x, -144. + 144 * y, -16}, {144. * x, 144. * y, 0}, "GRID"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Sphere, {-66, -81, -14}, {75, 65, 17}, 2, 8, "GRID", true));
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 4}));
    const auto result = BrushScene::build(d);
    ASSERT_EQ(result.omitted, 0);
    ASSERT_GT(result.brushes.size(), 4);
    for (const auto& b : result.brushes)
        for (const auto& f : b.faces)
            for (int i = 0; i < f.vertices.size(); ++i)
                EXPECT_GE((f.vertices[i] - f.vertices[(i + 1) % f.vertices.size()]).length(), .5f);
}

TEST(BrushCarve, ObliqueRidgeKeepsTheSphericalRecessOnTheRamp) {
    for (double left : {-55., -53.}) {
        SCOPED_TRACE(left);
        auto d = world();
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge, {-88, -76, 0}, {88, 76, 72}, 1, 8, "GRID"));
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Sphere, {left, -58, 5}, {63, 55, 79}, 2, 16, "GRID", false));
        const auto scene = BrushScene::build(d);
        const auto before = d.document().originalBytes();
        int risks = -1;
        ASSERT_TRUE(BrushReshape::carve(d, scene, {0, 1}, 0, &risks));
        EXPECT_EQ(risks, 0);
        for (const auto& brush : d.document().entities().first().brushes)
            EXPECT_GE(convexBrushVolume(brush).value_or(0), 8.);
        const auto result = BrushScene::build(d);
        ASSERT_EQ(result.omitted, 0);
        for (float x = -61.37f; x < 70; x += 2)
            for (float y = 24.13f; y < 62; y += 1)
                for (float z : {32.33f, 39.21f, 42.17f, 43.73f, 46.39f, 51.1f}) {
                    const QVector3D p(x, y, z);
                    const auto count = std::count_if(result.brushes.cbegin(), result.brushes.cend(),
                                                     [&](const SceneBrush& b) { return inside(b, p); });
                    ASSERT_EQ(count, inside(scene.brushes[0], p) && !inside(scene.brushes[1], p) ? 1 : 0);
                }
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), before);
    }
}

TEST(BrushCarve, WarnsAboutUnavoidableSliverWithoutDeletingIt) {
    auto d = world();
    ASSERT_TRUE(d.addBox({0, 0, 0}, {32, 1, 32}, "WALL"));
    ASSERT_TRUE(d.addBox({.0625, -1, -1}, {33, 2, 33}, "CUT"));
    const auto before = d.document().originalBytes();
    int risk = -1;
    auto result = BrushReshape::carve(d, BrushScene::build(d), {0, 1}, 0, &risk);
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value(), 1);
    EXPECT_EQ(risk, 1);
    const auto& pieces = d.document().entities().first().brushes;
    ASSERT_EQ(pieces.size(), 1);
    EXPECT_NEAR(convexBrushVolume(pieces.first()).value_or(0), 2., .001);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, RockBevelsPreserveSolidAndAvoidFragileSplits) {
    for (bool deep : {false, true}) {
        SCOPED_TRACE(deep);
        auto d = world();
        ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
        QByteArray before;
        for (int i = 0; i < 4; ++i) {
            const double x = i % 2 ? 30 : -30, y = i / 2 ? 30 : -30;
            ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {x - 48, y - 48, deep ? -14. : -10.},
                                       {x + 48, y + 48, 15}, 2, deep ? 6 : 20, "GRID", true, false, 1.,
                                       (deep ? 43 : 42) + i));
            const auto scene = BrushScene::build(d);
            before = d.document().originalBytes();
            ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}));
        }
        const auto result = BrushScene::build(d);
        ASSERT_EQ(result.omitted, 0);
        int bevels = 0;
        for (const auto& b : result.brushes) {
            if (!deep && !inside(b, {2.6063f, -9.6175f, -8.8233f}))
                continue;
            ++bevels;
            float previousWidth = 1000;
            for (const auto& face : b.faces) {
                const auto& v = face.vertices;
                if (deep) {
                    // A thin slice formerly left a facet of area 0.13016.
                    QVector3D twiceArea;
                    for (int j = 2; j < v.size(); ++j)
                        twiceArea += QVector3D::crossProduct(v[j - 1] - v[0], v[j] - v[0]);
                    EXPECT_GE(twiceArea.length(), .5f);
                } else {
                    ASSERT_EQ(b.faces.size(), 5);
                    float width = 0;
                    for (const auto& side : b.faces)
                        for (auto p : side.vertices)
                            width = std::max(width, QVector3D::dotProduct(face.inward, p - v.first()));
                    EXPECT_LE(width, previousWidth);
                    previousWidth = width;
                }
            }
        }
        if (!deep)
            EXPECT_EQ(bevels, 1);
        double volume = 0;
        for (const auto& b : d.document().entities().first().brushes) {
            ASSERT_FALSE(verifiedStamp(d.document().view(b.span).toByteArray()).isEmpty());
            const auto piece = convexBrushVolume(b);
            ASSERT_TRUE(piece);
            volume += *piece;
        }
        // Reference volumes of the established cuts, including cutter stabilization.
        EXPECT_NEAR(volume, deep ? 1120466.94 : 1159669.58, .15);
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), before);
    }
}

TEST(BrushCarve, RockCutsKeepVerticesClearOfUnrelatedPlanes) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    QByteArray before;
    for (int i = 0; i < 4; ++i) {
        const double x = i % 2 ? 30 : -30, y = i / 2 ? 30 : -30;
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {x - 48, y - 48, -10}, {x + 48, y + 48, 15}, 2, 10,
                                   "GRID", true, false, 1., 39 + i));
        const auto scene = BrushScene::build(d);
        before = d.document().originalBytes();
        ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}));
    }
    const auto result = BrushScene::build(d);
    ASSERT_EQ(result.omitted, 0);
    // A long edge may still end just 0.00846 units from another clipping plane.
    float clearance = 1;
    for (const auto& brush : result.brushes) {
        for (const auto& face : brush.faces)
            for (const auto& side : brush.faces)
                for (const auto& p : side.vertices) {
                    const auto distance = QVector3D::dotProduct(face.inward, p) - face.distance;
                    if (distance > .001f)
                        clearance = std::min(clearance, distance);
                }
    }
    EXPECT_GE(clearance, .04f);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, FractionalRockCutsRejoinShortSeamsWithoutFillingTheRecess) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    QList<SceneBrush> cutters;
    QByteArray before;
    for (int i = 0; i < 4; ++i) {
        const double x = i % 2 ? 30 : -30, y = i / 2 ? 30 : -30;
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {x - 48, y - 48, -10}, {x + 48, y + 48, 15}, 2, 6,
                                   "GRID", false, false, 1., 49 + i));
        const auto scene = BrushScene::build(d);
        cutters << scene.brushes.last();
        before = d.document().originalBytes();
        ASSERT_TRUE(BrushReshape::carve(d, scene, {0, cutters.last().index}));
    }
    const auto result = BrushScene::build(d);
    ASSERT_EQ(result.omitted, 0);
    // The old split left 79 fragments, 15 of them with an edge shorter than half a unit.
    EXPECT_LE(result.brushes.size(), 77);
    int shortPieces = 0;
    for (const auto& b : result.brushes) {
        bool shortEdge = false;
        for (const auto& face : b.faces) {
            const auto& points = face.vertices;
            for (int i = 0; i < points.size(); ++i)
                shortEdge |= (points[i] - points[(i + 1) % points.size()]).length() < .5f;
        }
        shortPieces += shortEdge;
    }
    EXPECT_LE(shortPieces, 13);
    for (const auto& b : d.document().entities().first().brushes)
        EXPECT_FALSE(verifiedStamp(d.document().view(b.span).toByteArray()).isEmpty());
    for (float x = -80.31f; x < 81; x += 4)
        for (float y = -80.49f; y < 81; y += 4)
            for (float z : {-13.25f, -7.51f, -2.17f}) {
                const QVector3D p(x, y, z);
                const bool cut = std::any_of(cutters.cbegin(), cutters.cend(), [&](const auto& b) { return inside(b, p); });
                const auto hits = std::count_if(result.brushes.cbegin(), result.brushes.cend(),
                                                [&](const auto& b) { return inside(b, p); });
                ASSERT_EQ(hits, cut ? 0 : 1) << x << " " << y << " " << z;
            }
    const auto after = d.document().originalBytes();
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
    ASSERT_TRUE(d.redo());
    EXPECT_EQ(d.document().originalBytes(), after);
}

TEST(BrushCarve, SuccessiveRockCutsKeepTheFloorContinuous) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    QList<SceneBrush> tools;
    for (int i = 0; i < 4; ++i) {
        const double x = i % 2 ? 30 : -30, y = i / 2 ? 30 : -30;
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {x - 48, y - 48, -10}, {x + 48, y + 48, 15}, 2, 8,
                                   "GRID", true, false, 1., 38 + i));
        const auto scene = BrushScene::build(d);
        tools << scene.brushes.last();
        ASSERT_TRUE(BrushReshape::carve(d, scene, {0, tools.last().index}));
    }
    const auto result = BrushScene::build(d);
    ASSERT_EQ(result.omitted, 0);
    for (float x = -94.31f; x < 96; x += 4)
        for (float y = -94.49f; y < 96; y += 4)
            for (float z : {-13.25f, -7.51f, -2.17f}) {
                const QVector3D p(x, y, z);
                int hits = 0;
                for (const auto& piece : result.brushes)
                    hits += inside(piece, p);
                float depth = -1e6f;
                for (const auto& tool : tools) {
                    float dist = 1e6f;
                    for (const auto& face : tool.faces)
                        dist = std::min(dist, QVector3D::dotProduct(face.inward, p) - face.distance);
                    depth = std::max(depth, dist);
                }
                if (depth < -.01f || depth > .126f)
                    ASSERT_EQ(hits, depth < 0) << x << " " << y << " " << z;
            }
    for (const auto& piece : d.document().entities().first().brushes)
        ASSERT_GT(convexBrushVolume(piece).value_or(0), .001);
}

TEST(BrushCarve, OnlyUnmodifiedPreviousCutsAreSimplifiedAndUndoRestoresSource) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-144, -144, -16}, {144, 144, 0}, "GRID"));
    for (int i = 0; i < 3; ++i) {
        const double x = i % 2 ? 30 : -30, y = i / 2 ? 30 : -30;
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {x - 48, y - 48, -10}, {x + 48, y + 48, 15}, 2, 8,
                                   "GRID", true, false, 1., 38 + i));
        if (i == 2)
            break;
        const auto scene = BrushScene::build(d);
        ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}));
    }
    for (const bool edited : {false, true}) {
        auto bytes = d.document().originalBytes();
        ASSERT_TRUE(bytes.contains("// GAMS-CARVED "));
        if (edited)
            bytes.replace(" GRID ", " STONE ");
        MapDraft reopened(MapDocument::parse(bytes).value());
        const auto scene = BrushScene::build(reopened);
        int simplified = -1;
        ASSERT_TRUE(
            BrushReshape::carve(reopened, scene, {0, scene.brushes.last().index}, 0, nullptr, &simplified));
        EXPECT_EQ(simplified, edited ? 0 : 1);
        ASSERT_TRUE(reopened.undo());
        EXPECT_EQ(reopened.document().originalBytes(), bytes);
    }
}

TEST(BrushCarve, SnappedFlatCylinderKeepsTwentyDistinctSides) {
    for (int axis = 0; axis < 3; ++axis) {
        auto d = world();
        std::array<double, 3> lo{-16, -81, -9}, hi{58, 78, 13};
        std::swap(lo[axis], lo[1]);
        std::swap(hi[axis], hi[1]);
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, lo, hi, axis, 20, "GRID", true));
        const auto scene = BrushScene::build(d);
        ASSERT_EQ(scene.brushes.size(), 1);
        const auto& cylinder = scene.brushes.first();
        EXPECT_EQ(cylinder.faces.size(), 22);
        for (int i = 0; i < 3; ++i) {
            EXPECT_NEAR(cylinder.low[i], lo[i], .001);
            EXPECT_NEAR(cylinder.high[i], hi[i], .001);
        }
        for (const auto& face : cylinder.faces)
            for (auto vertex : face.vertices)
                for (int i = 0; i < 3; ++i)
                    EXPECT_NEAR(vertex[i], std::round(vertex[i]), .001);
    }
}

enum class Recess { Rock, Slope, Corner, RepeatedRocks, DeepRocks, ClosePlanes, Mixed, Liquid, Submodel, Tiles, TileSeam, Sphere, NarrowEdge, SideRock };

void checkCompiledRecess(Recess kind, bool repair = false) {
    const auto tools = qEnvironmentVariable("GAMS_VIS_TEST_SDHLT");
    if (tools.isEmpty())
        GTEST_SKIP() << "Optional synthetic room with local SDHLT";
    QTemporaryDir tmp(
        QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("rock-cut-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const auto fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    QFile room(fixtures + "room.map");
    ASSERT_TRUE(room.open(QIODevice::ReadOnly));
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", tmp.filePath("grid.wad")));
    const bool slope = kind == Recess::Slope;
    const bool corner = kind == Recess::Corner;
    auto input = room.readAll();
    const bool single = kind == Recess::Sphere || kind == Recess::NarrowEdge || kind == Recess::SideRock;
    if (kind != Recess::Rock && !single) {
        input.replace("0 0 48", "-92 -92 48");
        input.replace("0 0 96", "-88 -88 96");
    }
    if (kind == Recess::Tiles || kind == Recess::TileSeam) {
        const auto start = input.indexOf("{\n(");
        ASSERT_GE(start, 0);
        input.remove(start, input.indexOf("}\n", start) + 2 - start);
    }
    MapDraft d(MapDocument::parse(input).value());
    const bool deep = kind == Recess::DeepRocks;
    if (kind == Recess::SideRock) {
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {-66, -81, -11}, {75, 65, 17}, 0, 20, "GRID", false,
                                   false, 1., 38));
        ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 6}));
    } else if (single) {
        const bool sphere = kind == Recess::Sphere;
        ASSERT_TRUE(d.addPrimitive(sphere ? BrushPrimitive::Sphere : BrushPrimitive::Rock,
                                   {sphere ? -68. : -66., -81, -11}, {75, 65, 17}, 2, sphere ? 24 : 10, "GRID",
                                   sphere, false, 1., sphere ? 37 : 38));
        ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 6}));
    } else if (kind == Recess::Tiles || kind == Recess::TileSeam) {
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j)
                ASSERT_TRUE(d.addBox({-144. + 144 * i, -144. + 144 * j, -16}, {144. * i, 144. * j, 0}, "GRID"));
        if (kind == Recess::TileSeam) {
            ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Sphere, {-68, -81, -14}, {75, 65, 17}, 2, 12, "GRID",
                                       false, false, 1., 58));
        } else {
            ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Sphere, {-68, -81, -10}, {75, 65, 17}, 2, 20, "GRID", true));
        }
        ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 9}));
    } else if (kind == Recess::Mixed || kind == Recess::Liquid || kind == Recess::Submodel) {
        auto cut = [&](BrushPrimitive shape, std::array<double, 3> lo, std::array<double, 3> hi, int axis,
                       int seed) {
            ASSERT_TRUE(d.addPrimitive(shape, lo, hi, axis, 20, "GRID", true, false, 1., seed));
            const auto scene = BrushScene::build(d);
            ASSERT_TRUE(BrushReshape::carve(d, scene, {0, scene.brushes.last().index}));
        };
        cut(BrushPrimitive::Rock, {-83, -62, -14}, {31, 65, 14}, 2, 48);
        cut(BrushPrimitive::Cylinder, {-14, -81, -9}, {58, 78, 13}, 1, 49);
        cut(BrushPrimitive::Cone, {-33, -36, -13}, {85, 38, 16}, 2, 50);
    } else if (kind == Recess::RepeatedRocks || deep || kind == Recess::ClosePlanes) {
        const bool closePlanes = kind == Recess::ClosePlanes;
        const double bottom = closePlanes ? -14 : -10;
        const int sides = closePlanes ? 10 : deep ? 20 : 8;
        const int seed = closePlanes ? 57 : deep ? 54 : 38;
        for (int i = 0; i < 4; ++i) {
            const double x = i % 2 ? 30 : -30, y = i / 2 ? 30 : -30;
            ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {x - 48, y - 48, bottom}, {x + 48, y + 48, 15}, 2,
                                       sides, "GRID", !deep && !closePlanes, false, 1., seed + i));
            const auto scene = BrushScene::build(d);
            const auto result = BrushReshape::carve(d, scene, {0, scene.brushes.last().index});
            ASSERT_TRUE(result);
            EXPECT_GT(result.value(), 0);
        }
    } else if (corner) {
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {63, 65, -10}, {139, 138, 52}, 2, 20, "GRID", false,
                                   false, 1., 54));
        ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 6}));
    } else if (slope) {
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge, {-88, -76, 0}, {88, 76, 72}, 1, 8, "GRID"));
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Sphere, {-53, -58, 5}, {63, 55, 79}, 2, 16, "GRID", true));
        ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 7}));
    } else {
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Rock, {-68, -81, -11}, {75, 65, 17}, 2, 8, "GRID", true,
                                   false, 1., 37));
        ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), {0, 6}));
    }
    QFile map(tmp.filePath("test.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    auto bytes = d.document().originalBytes();
    if (kind == Recess::Liquid) {
        QFile grid(fixtures + "grid.wad"), water(tmp.filePath("pool.wad"));
        ASSERT_TRUE(grid.open(QIODevice::ReadOnly) && water.open(QIODevice::WriteOnly));
        const auto wad = grid.readAll().replace("GRID", "!H2O");
        ASSERT_EQ(water.write(wad), wad.size());
        water.close();
        ASSERT_TRUE(d.addBox({-50, -50, -15}, {50, 50, 32}, "!H2O"));
        ASSERT_TRUE(d.addBox({-120, 60, 0}, {-95, 95, 44}, "CLIP"));
        ASSERT_TRUE(d.addBox({-120, -24, 0}, {-105, 20, 60}, "GRID"));
        ASSERT_TRUE(gams::fixtures::bindBrush(d, 0, d.document().entities().first().brushes.size() - 1, "func_wall"));
        bytes = d.document().originalBytes().replace("grid.wad", "grid.wad;pool.wad");
    }
    if (kind == Recess::Submodel) {
        bytes = input + "\n{\n\"classname\" \"func_wall\"\n\"targetname\" \"carved\"\n";
        for (const auto& b : d.document().entities().first().brushes) {
            const auto part = d.document().view(b.span).toByteArray();
            if (part.contains("GAMS-CARVED"))
                bytes += part + '\n';
        }
        bytes += "}\n";
    }
    const auto compiledSource = MapDocument::parse(bytes);
    ASSERT_TRUE(compiledSource);
    ASSERT_EQ(map.write(bytes), bytes.size());
    map.close();
    for (QString stage : {"CSG", "BSP"}) {
        QProcess proc;
        proc.setWorkingDirectory(tmp.path());
        proc.setProcessChannelMode(QProcess::MergedChannels);
        QStringList args{"-threads", "1"};
        const bool compatible = stage == "CSG" && (kind == Recess::Liquid || kind == Recess::Submodel);
        if (compatible)
            args << "-cliptype" << "smallest";
        proc.start(QDir(tools).absoluteFilePath("sdHL" + stage + "_x64.exe"), args << "test");
        ASSERT_TRUE(proc.waitForFinished(30000)) << proc.errorString().toStdString();
        const auto log = proc.readAll();
        ASSERT_EQ(proc.exitCode(), 0) << log.toStdString();
        if (compatible)
            EXPECT_FALSE(log.toLower().contains("edge without opposite face")) << log.toStdString();
        if (kind == Recess::ClosePlanes)
            EXPECT_FALSE(log.toLower().contains("warning:")) << log.toStdString();
    }
    if (kind == Recess::RepeatedRocks)
        return;
    const auto data = readBspBytes(tmp.filePath("test.bsp"));
    ASSERT_TRUE(data);
    const auto bsp = inspectBsp(data.value());
    ASSERT_TRUE(bsp) << bsp.error().message.toStdString();
    if (kind == Recess::ClosePlanes)
        return;
    if (repair) {
        const auto fixed = repairCarveSeams(compiledSource.value(), data.value());
        ASSERT_FALSE(fixed.bytes.isEmpty()) << fixed.message.toStdString();
        EXPECT_GT(fixed.openEdges, 0);
        EXPECT_GT(fixed.rebuiltNodes, 0);
        const auto rebuilt = inspectBsp(fixed.bytes);
        ASSERT_TRUE(rebuilt);
        for (int id : {0, 1, 2, 4, 6, 8, 9}) {
            const auto& before = bsp.value().lumps[id];
            const auto& after = rebuilt.value().lumps[id];
            EXPECT_EQ(data.value().mid(before.offset, before.length), fixed.bytes.mid(after.offset, after.length));
        }
        const auto second = repairCarveSeams(compiledSource.value(), fixed.bytes);
        EXPECT_TRUE(second.bytes.isEmpty());
        EXPECT_EQ(second.openEdges, 0);
        EXPECT_EQ(second.message, QString("未发现未配对边"));
        if (kind == Recess::Liquid || kind == Recess::Submodel) {
            const auto& before = bsp.value().lumps;
            const auto& after = rebuilt.value().lumps;
            ASSERT_EQ(after[14].count, 2);
            EXPECT_GT(after[9].count, 0);
            const auto faceCount = [](const QByteArray& raw, const Lump& models, int model) {
                return qFromLittleEndian<int>(raw.constData() + models.offset + 64 * model + 60);
            };
            const int untouched = kind == Recess::Liquid ? 1 : 0;
            EXPECT_EQ(faceCount(data.value(), before[14], untouched), faceCount(fixed.bytes, after[14], untouched));
            bool water = false;
            for (int i = 0; i < after[10].count; ++i) {
                const int contents = qFromLittleEndian<int>(fixed.bytes.constData() + after[10].offset + 28 * i);
                EXPECT_EQ(contents, qFromLittleEndian<int>(data.value().constData() + before[10].offset + 28 * i));
                water |= contents == -3;
            }
            EXPECT_EQ(water, kind == Recess::Liquid);
            return;
        }
        if (kind == Recess::TileSeam) {
            // A tiny sphere cut must not grow into a wedge in the far corner of the room.
            const auto& vertices = rebuilt.value().lumps[3];
            for (int i = 0; i < vertices.count; ++i) {
                const auto* v = fixed.bytes.constData() + vertices.offset + i * 12;
                const float z = qFromLittleEndian<float>(v + 8);
                if (qFromLittleEndian<float>(v + 4) > 84)
                    EXPECT_TRUE(z <= .001f || z >= 127.999f) << z;
            }
            return;
        }
        auto unmarked = MapDocument::parse(QByteArray(bytes).replace("GAMS-CARVED", "untagged"));
        ASSERT_TRUE(unmarked);
        EXPECT_TRUE(repairCarveSeams(unmarked.value(), data.value()).bytes.isEmpty());
        EXPECT_TRUE(repairCarveSeams(compiledSource.value(), data.value().chopped(1)).bytes.isEmpty());

        BuildRequest request;
        request.project.root = tmp.path();
        request.project.map = map.fileName();
        request.project.wads = {tmp.filePath("grid.wad")};
        request.toolDirectory = tools;
        request.repairCarvedSurfaces = true;
        request.stageArguments[Stage::CSG] = "-cliptype smallest";
        request.options.threads = 1;
        auto backend = adapterFor(Family::SDHLT);
        backend->architecture = ToolArchitecture::X64;
        const auto result = build(request, *backend);
        ASSERT_EQ(result.status, "succeeded") << result.directory.toStdString();
        QFile manifest(result.directory + "/manifest.json");
        ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
        const auto record = QJsonDocument::fromJson(manifest.readAll()).object();
        const auto history = readHistoricalBuild(record);
        ASSERT_TRUE(history);
        EXPECT_TRUE(history.value().request.repairCarvedSurfaces);
        EXPECT_EQ(history.value().request.stageArguments.value(Stage::CSG), "-cliptype smallest");
        QFile csgLog(result.directory + "/CSG.stdout.log");
        ASSERT_TRUE(csgLog.open(QIODevice::ReadOnly));
        EXPECT_FALSE(csgLog.readAll().toLower().contains("edge without opposite face"));
        ASSERT_EQ(record["stages"].toArray().size(), 4);
        EXPECT_GT(record["stages"].toArray()[1].toObject()["carve_rebuilt_nodes"].toInt(), 0);
        const auto bspStage = record["stages"].toArray()[1].toObject();
        ASSERT_GT(bspStage["precision_scale"].toInt(), 1);
        ASSERT_FALSE(bspStage["precision_attempts"].toArray().isEmpty());
        QFile resolved(result.directory + "/BSP.precision.log");
        ASSERT_TRUE(resolved.open(QIODevice::ReadOnly));
        const auto log = resolved.readAll().toLower();
        EXPECT_FALSE(log.isEmpty());
        EXPECT_FALSE(log.contains("warning:"));
        EXPECT_FALSE(log.contains("leak in hull"));
        for (const auto& item : result.report.items)
            EXPECT_FALSE(item.severity == "WARNING" && item.description.contains("Ambiguous leafnode content"));
        ASSERT_TRUE(QFileInfo::exists(result.directory + "/level.before-seams.prt"));
        ASSERT_TRUE(readBsp(result.directory + "/level.before-seams.bsp"));
        const auto final = readBsp(result.directory + "/level.bsp");
        ASSERT_TRUE(final);
        EXPECT_GT(final.value().litFaces, 0);
        EXPECT_TRUE(final.value().faceGeometryIssues.empty());
        int checkedPieces = 0;
        for (const auto& item : result.report.items) {
            if (item.rule_id != "map.small_brush") continue;
            ++checkedPieces;
            EXPECT_EQ(item.severity, "INFO");
            EXPECT_TRUE(item.description.contains("编译空间"));
        }
        EXPECT_GT(checkedPieces, 0);
        EXPECT_EQ(bspStage["precision_brushes"].toInt(), checkedPieces);
        EXPECT_GE(bspStage["precision_min_volume"].toDouble(), request.smallBrushVolume);
        const auto finished = readBspBytes(result.directory + "/level.bsp");
        const auto initial = readBspBytes(result.directory + "/level.before-seams.bsp");
        ASSERT_TRUE(finished && initial);
        const auto original = inspectBsp(initial.value());
        ASSERT_TRUE(original);
        const auto& old = original.value().lumps;
        const auto& now = final.value().lumps;
        QFile ext(result.directory + "/level.ext");
        ASSERT_TRUE(ext.open(QIODevice::ReadOnly));
        EXPECT_EQ(ext.readLine().trimmed().toInt(), now[7].count);
        EXPECT_EQ(ext.readAll().count('\n'), now[7].count);
        EXPECT_GT(now[4].length, 0);
        EXPECT_GT(now[9].count, 0);
        EXPECT_EQ(finished.value().mid(now[0].offset, now[0].length), initial.value().mid(old[0].offset, old[0].length));
        EXPECT_EQ(finished.value().mid(now[14].offset, 36), initial.value().mid(old[14].offset, 36));
        EXPECT_TRUE(final.value().solidPlayerSpawns.empty());

        // The compatibility switch is independent of the surface repair.
        // Never replace a user-selected collision scheme during a retry.
        request.stageArguments[Stage::CSG] = "-cliptype simple";
        const auto custom = build(request, *backend);
        ASSERT_EQ(custom.status, "succeeded");
        EXPECT_FALSE(QFileInfo::exists(custom.directory + "/BSP.precision.log"));
        EXPECT_TRUE(std::any_of(custom.report.items.cbegin(), custom.report.items.cend(), [](const auto& item) {
            return item.rule_id == "map.small_brush" && item.severity == "WARNING";
        }));
        QFile customLog(custom.directory + "/BSP.stdout.log");
        ASSERT_TRUE(customLog.open(QIODevice::ReadOnly));
        EXPECT_TRUE(customLog.readAll().contains("Ambiguous leafnode content"));
        EXPECT_TRUE(map.open(QIODevice::ReadOnly));
        EXPECT_EQ(map.readAll(), bytes);
        return;
    }
    const auto& level = bsp.value();
    const auto lump = [&](int i) { return data.value().constData() + level.lumps[i].offset; };
    // Check actual world polygons. The compiler can silently drop a triangle even on success.
    QPointF probe(18.67, 30.33);
    switch (kind) {
    case Recess::Sphere:
        probe = {7.02, -6.01885};
        break;
    case Recess::NarrowEdge:
        probe = {-47.45, -27.49086};
        break;
    case Recess::SideRock:
        probe = {32.21, -13.11067};
        break;
    case Recess::DeepRocks:
        probe = {-40, -38.49};
        break;
    case Recess::Tiles:
        probe = {-24, -1.14};
        break;
    case Recess::Mixed:
        probe = {31, 71.5};
        break;
    case Recess::Slope:
        probe = {0, -100};
        break;
    case Recess::Corner:
        probe = {91, 99};
        break;
    default:
        break;
    }
    bool covered = false;
    double area = 0;
    for (int i = level.firstWorldFace; i < level.firstWorldFace + level.worldFaceCount; ++i) {
        const auto face = lump(7) + i * 20;
        QPolygonF xy;
        for (int j = 0; j < qFromLittleEndian<quint16>(face + 8); ++j) {
            const int edge =
                qFromLittleEndian<qint32>(lump(13) + 4 * (qFromLittleEndian<qint32>(face + 4) + j));
            const int vertex = qFromLittleEndian<quint16>(lump(12) + 4 * std::abs(edge) + (edge < 0 ? 2 : 0));
            const auto point = lump(3) + 12 * vertex;
            const auto z = qFromLittleEndian<float>(point + 8);
            if (z > (corner ? 53.f : .1f) || (slope && z < -.1f)) {
                xy.clear();
                break;
            }
            xy.append({qFromLittleEndian<float>(point), qFromLittleEndian<float>(point + 4)});
        }
        if (xy.isEmpty())
            continue;
        covered |= xy.containsPoint(probe, Qt::OddEvenFill);
        double twice = 0;
        for (int j = 0; j < xy.size(); ++j) {
            const auto a = xy[j], b = xy[(j + 1) % xy.size()];
            twice += a.x() * b.y() - a.y() * b.x();
        }
        // An undercut projects onto the floor twice with opposite windings.
        // Preserve the sign so the overhang is not counted as extra floor.
        area += twice * .5;
    }
    EXPECT_TRUE(covered);
    if (deep || kind == Recess::Mixed || kind == Recess::Tiles || single)
        return;
    EXPECT_NEAR(std::abs(area), 256 * 256 - (slope ? 176 * 152 : 0), .25);
}

TEST(BrushCarve, PrecisionOnlyCarvesKeepOriginalCollisionTrees) {
    const auto tools = qEnvironmentVariable("GAMS_VIS_TEST_SDHLT");
    if (tools.isEmpty()) GTEST_SKIP() << "Optional synthetic room with local SDHLT";
    const auto fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (int n : {4, 19}) {
        SCOPED_TRACE(n);
        QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("hulls-XXXXXX"));
        ASSERT_TRUE(tmp.isValid());
        QFile room(fixtures + "room.map");
        ASSERT_TRUE(room.open(QIODevice::ReadOnly));
        auto bytes = room.readAll().replace("0 0 48", "-92 -92 48").replace("0 0 96", "-88 -88 96");
        MapDraft draft(MapDocument::parse(bytes).value());
        int seed = 37 + n;
        auto cut = [&](BrushPrimitive shape, std::array<double, 3> lo, std::array<double, 3> hi, int axis) {
            ASSERT_TRUE(draft.addPrimitive(shape, lo, hi, axis, n == 4 ? 16 : 8, "GRID", n == 4, false, 1., seed++));
            auto scene = BrushScene::build(draft);
            ASSERT_TRUE(BrushReshape::carve(draft, scene, {0, scene.brushes.last().index}));
        };
        cut(BrushPrimitive::Rock, {-83, -62, n == 4 ? -10. : -14.}, {31, 65, 14}, 2);
        cut(BrushPrimitive::Cylinder, {n == 4 ? -17. : -14., -81, -9}, {58, 78, 13}, 1);
        cut(BrushPrimitive::Cone, {-33, -36, -13}, {85, 38, 16}, 2);

        BuildRequest req;
        req.project.root = tmp.path();
        req.project.map = tmp.filePath("test.map");
        req.project.wads = {tmp.filePath("grid.wad")};
        ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", req.project.wads.first()));
        QFile map(req.project.map);
        ASSERT_TRUE(map.open(QIODevice::WriteOnly));
        const auto input = draft.document().originalBytes();
        ASSERT_EQ(map.write(input), input.size());
        map.close();
        req.toolDirectory = tools;
        req.stageArguments[Stage::CSG] = "-cliptype smallest";
        req.repairCarvedSurfaces = req.embedTextures = true;
        req.options.threads = 1;
        auto backend = adapterFor(Family::SDHLT);
        backend->architecture = ToolArchitecture::X64;
        const auto result = build(req, *backend);
        ASSERT_EQ(result.status, "succeeded");
        ASSERT_TRUE(QFileInfo::exists(result.directory + "/BSP.precision.log"));
        const auto original = readBspBytes(result.directory + "/level.before-seams.bsp");
        const auto final = readBspBytes(result.directory + "/level.bsp");
        ASSERT_TRUE(original && final);
        const auto a = inspectBsp(original.value()), b = inspectBsp(final.value());
        ASSERT_TRUE(a && b);
        EXPECT_TRUE(b.value().faceGeometryIssues.empty());
        const auto& old = a.value().lumps;
        const auto& now = b.value().lumps;
        EXPECT_TRUE(original.value().mid(old[9].offset, old[9].length) ==
                    final.value().mid(now[9].offset, now[9].length));
        EXPECT_TRUE(original.value().mid(old[1].offset, old[1].length) ==
                    final.value().mid(now[1].offset, old[1].length));
        ASSERT_EQ(old[14].count, now[14].count);
        for (int m = 0; m < old[14].count; ++m)
            EXPECT_TRUE(original.value().mid(old[14].offset + m * 64 + 40, 12) ==
                        final.value().mid(now[14].offset + m * 64 + 40, 12));
    }
}

TEST(BrushCarve, CompiledSeamsPreserveLiquidAndInlineWall) { checkCompiledRecess(Recess::Liquid, true); }
TEST(BrushCarve, CompiledSeamsRepairInlineWallSeparately) { checkCompiledRecess(Recess::Submodel, true); }
TEST(BrushCarve, CompiledSeamsStayWithinTheTileCut) { checkCompiledRecess(Recess::TileSeam, true); }
TEST(BrushCarve, CompiledSeamsCloseAndKeepCollisionAndTextureData) { checkCompiledRecess(Recess::Mixed, true); }
TEST(BrushCarve, CompiledSideRockKeepsTheFloor) { checkCompiledRecess(Recess::SideRock); }
TEST(BrushCarve, CompiledDeepRocksKeepTheFloor) { checkCompiledRecess(Recess::DeepRocks); }
TEST(BrushCarve, CompiledCloseRockPlanesHaveNoWarnings) { checkCompiledRecess(Recess::ClosePlanes); }
TEST(BrushCarve, CompiledMixedCutsKeepTheFloor) { checkCompiledRecess(Recess::Mixed); }
TEST(BrushCarve, CompiledTilesKeepTheFloor) { checkCompiledRecess(Recess::Tiles); }
TEST(BrushCarve, CompiledSphereKeepsShortEdgesCovered) { checkCompiledRecess(Recess::Sphere); }
TEST(BrushCarve, CompiledNarrowRockKeepsShortEdgesCovered) { checkCompiledRecess(Recess::NarrowEdge); }

TEST(BrushCarve, CompiledIntersectingRocksStayInsideWorld) { checkCompiledRecess(Recess::RepeatedRocks); }

TEST(BrushCarve, CompiledCornerKeepsShallowTriangleBetweenTwoWalls) { checkCompiledRecess(Recess::Corner); }

TEST(BrushCarve, CompiledRockRecessCoversTheFloorAcrossTheShallowFold) { checkCompiledRecess(Recess::Rock); }

TEST(BrushCarve, CompiledSlopeRecessLeavesAdjacentFloorIntact) { checkCompiledRecess(Recess::Slope); }

TEST(BrushCarve, ContactAndDisjointOverlappingBoundsLeaveHistoryAndCutterAlone) {
    auto d = world();
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-64, -64, 0}, {64, 64, 64}, 2, 8, "TOOL"));
    ASSERT_TRUE(d.addBox({54, 54, 8}, {66, 66, 40}, "OUTSIDE"));
    ASSERT_TRUE(d.addBox({-20, -20, 64}, {20, 20, 80}, "TOUCH"));
    auto before = d.document().originalBytes();
    auto rev = d.revision();
    auto result = BrushReshape::carve(d, BrushScene::build(d), {0, 0});
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value(), 0);
    EXPECT_EQ(d.revision(), rev);
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(BrushCarve, CompletelyCoveredBrushEntitiesAndCutterDisappearTogether) {
    auto d = world();
    ASSERT_TRUE(d.addBox({-8, -8, 8}, {8, 8, 16}, "TARGET"));
    auto owner = gams::fixtures::bindBrush(d, 0, 0, "func_wall");
    ASSERT_TRUE(owner);
    ASSERT_TRUE(d.addBox({-16, -16, 0}, {16, 16, 32}, "TOOL"));
    auto tool = gams::fixtures::bindBrush(d, 0, 0, "func_wall");
    ASSERT_TRUE(tool);
    auto before = d.document().originalBytes();
    auto rev = d.revision();
    ASSERT_TRUE(BrushReshape::carve(d, BrushScene::build(d), tool.value()));
    EXPECT_EQ(d.revision(), rev + 1);
    EXPECT_EQ(d.document().entities().size(), 1);
    EXPECT_EQ(d.rowOfEntity(owner.value().first), -1);
    EXPECT_EQ(d.rowOfEntity(tool.value().first), -1);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
    EXPECT_EQ(d.rowOfEntity(owner.value().first), 1);
    EXPECT_EQ(d.rowOfEntity(tool.value().first), 2);
}

TEST(BrushCarve, FourViewContextActionAndShortcutCarveSelectedTool) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto& d = *static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    ASSERT_TRUE(d.addBox({-96, -8, 0}, {96, 8, 112}, "WALL"));
    ASSERT_TRUE(d.addBox({-32, -24, 0}, {32, 24, 80}, "TOOL"));
    static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* action = w.findChild<QAction*>("carveBrush");
    ASSERT_TRUE(action && top);
    EXPECT_FALSE(action->isEnabled());
    auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto pos = [&](int x, int y) {
        return QPoint(qRound(top->width() * 0.5 + x * scale), qRound(top->height() * 0.5 - y * scale));
    };
    auto before = d.document().originalBytes();
    for (bool shortcut : {false, true}) {
        w.activateWindow();
        top->setFocus();
        QApplication::processEvents();
        // J.A.C.K.-style 2D selection picks edges or a center cross.
        QTest::mouseClick(top, Qt::LeftButton, {}, pos(0, 24));
        ASSERT_TRUE(action->isEnabled());
        QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, pos(80, 8));
        EXPECT_FALSE(action->isEnabled());
        QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, pos(80, 8));
        ASSERT_TRUE(action->isEnabled());
        auto rev = d.revision();
        if (shortcut) {
            QTest::keyClick(top, Qt::Key_C, Qt::ControlModifier | Qt::ShiftModifier);
        } else {
            QTest::mouseClick(top, Qt::RightButton, {}, pos(0, 24));
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu && menu->actions().contains(action));
            menu->setActiveAction(action);
            QTest::keyClick(menu, Qt::Key_Return);
        }
        ASSERT_EQ(d.revision(), rev + 1);
        auto scene = BrushScene::build(d);
        ASSERT_EQ(scene.brushes.size(), 3);
        EXPECT_FALSE(scene.blocksCamera({0, 0, 36}));
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(), before);
    }
}
} // namespace
} // namespace gams
