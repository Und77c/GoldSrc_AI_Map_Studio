#include "apps/desktop/brush_reshape.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "core/map_core/brush_group.h"
#include <QDialogButtonBox>
#include <QTest>
#include <QAbstractItemView>
#include <gtest/gtest.h>

namespace gams {
namespace {
MapDocument emptyWorld(bool valve = true) {
    auto field = valve ? QByteArray("\"mapversion\" \"220\"\n") : QByteArray{};
    return MapDocument::parse("// outside\n{\n\"classname\" \"worldspawn\"\n" + field + "}\n").value();
}
const QVector3D start{-96, 0, 0}, end{96, 0, 64}, extrude{0, -64, 0};
TEST(RoadSeam, CurvedRisingRoadMeetsEveryCliffFootSectionWithOneUndo) {
    for (int cliffShape : {0, 1, 2}) {
        SCOPED_TRACE(cliffShape);
        MapDraft draft(emptyWorld());
        const int y[]{0, 16, 4, 28}, z[]{12, 20, 14, 26};
        BrushKeys roads, cliffs;
        for (int i = 0; i < 3; ++i) {
            const double x = i * 64.;
            ASSERT_TRUE(
                draft.addBox({x, y[i] - 32., z[i] - 8.}, {x + 64., double(y[i]), double(z[i])}, "ROAD"));
            const auto b = BrushScene::build(draft).brushes.last();
            QList<QVector3D> endPoints;
            for (auto p : brushCorners(b))
                if (p.x() > x + 63.)
                    endPoints.append(p);
            auto ramp =
                BrushReshape::drag(draft, b, endPoints, {0, float(y[i + 1] - y[i]), float(z[i + 1] - z[i])});
            ASSERT_TRUE(ramp);
            ASSERT_TRUE(ramp.value().commit(draft));
            roads.insert({b.entity, b.index});
        }
        if (cliffShape == 2) {
            const int outer[]{60, 86, 72};
            for (int i = 0; i < 2; ++i) {
                ASSERT_TRUE(draft.addBox({96. * i, double(outer[i]), -30}, {96. * (i + 1), outer[i] + 32., 48},
                                         "CLIFF"));
                const auto b = BrushScene::build(draft).brushes.last();
                QList<QVector3D> ends;
                for (auto p : brushCorners(b))
                    if (p.x() > 96 * (i + 1) - 1)
                        ends.append(p);
                auto bent = BrushReshape::drag(draft, b, ends, {0, float(outer[i + 1] - outer[i]), 0});
                ASSERT_TRUE(bent);
                ASSERT_TRUE(bent.value().commit(draft));
            }
        } else if (cliffShape == 1) {
            ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Cliff, {0, 60, -30}, {192, 92, 48}, 2, 5, "CLIFF",
                                           true, false, 1., 37));
        } else {
            ASSERT_TRUE(draft.addBox({0, 60, -30}, {192, 92, 48}, "CLIFF"));
        }
        const auto before = draft.document().originalBytes();
        const auto initial = BrushScene::build(draft);
        for (const auto& b : initial.brushes)
            if (b.index >= 3)
                cliffs.insert({b.entity, b.index});
        auto seam = BrushReshape::fitCliffToRoad(draft, initial, roads, cliffs);
        ASSERT_TRUE(seam) << seam.error().message.toStdString();
        ASSERT_EQ(before, draft.document().originalBytes());
        const auto rev = draft.revision();
        ASSERT_TRUE(seam.value().commit(draft));
        ASSERT_EQ(draft.revision(), rev + 1);
        EXPECT_FALSE(seam.value().commit(draft));
        const auto result = BrushScene::build(draft);
        ASSERT_EQ(result.omitted, 0);
        for (int i = 0; i < 3; ++i) {
            EXPECT_EQ(result.brushes[i].low, initial.brushes[i].low);
            for (int j = 0; j <= 8; ++j) {
                const float t = j / 8.f;
                QVector3D foot((i + t) * 64, (1 - t) * y[i] + t * y[i + 1], (1 - t) * z[i] + t * z[i + 1]);
                bool contact = false;
                for (const auto& b : result.brushes) {
                    if (b.index < 3)
                        continue;
                    bool inside = true, underside = false;
                    for (const auto& f : b.faces) {
                        const float distance = QVector3D::dotProduct(f.inward, foot) - f.distance;
                        inside &= distance >= -.02f;
                        underside |= f.inward.z() > .01f && std::abs(distance) < .02f;
                        EXPECT_EQ(f.texture, "CLIFF");
                    }
                    contact |= inside && underside;
                }
                ASSERT_TRUE(contact) << i << " / " << j;
            }
        }
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), before);
    }
}
TEST(RoadSeam, RejectsBrokenStripsAndSharedSelectionWithoutEditing) {
    MapDraft d(emptyWorld());
    ASSERT_TRUE(d.addBox({0, -20, 0}, {48, 0, 8}, "ROAD"));
    ASSERT_TRUE(d.addBox({64, -20, 0}, {128, 0, 8}, "ROAD"));
    ASSERT_TRUE(d.addBox({0, 12, -10}, {128, 32, 48}, "ROCK"));
    const auto scene = BrushScene::build(d);
    const auto original = d.document().originalBytes();
    EXPECT_FALSE(BrushReshape::fitCliffToRoad(d, scene, {{0, 0}, {0, 1}}, {{0, 2}}));
    EXPECT_FALSE(BrushReshape::fitCliffToRoad(d, scene, {{0, 0}}, {{0, 0}, {0, 2}}));
    EXPECT_EQ(d.document().originalBytes(), original);
}
TEST(RoadSeam, FitsTwoExistingFreehandBendsWithDifferentTessellations) {
    MapDraft d(emptyWorld());
    FreehandStroke road;
    road.points={{0,0},{80,0},{160,32},{240,24},{320,24}};
    road.width=32;
    road.depth=12;
    road.pointsAreControls=true;
    road.integerPoints=true;
    ASSERT_TRUE(d.addFreehand(road,"ROAD"));
    const int firstCliff=int(d.document().entities()[0].brushes.size());
    auto cliff=road;
    cliff.terrain=StrokeTerrain::Cliff;
    cliff.terrainSegments=7;
    cliff.width=44;
    cliff.depth=86;
    cliff.base=-27;
    cliff.seed=37;
    cliff.points={{0,88},{64,88},{120,104},{190,88},{264,80},{320,80}};
    ASSERT_TRUE(d.addFreehand(cliff,"CLIFF"));
    const auto initial=BrushScene::build(d);
    BrushKeys roads,cliffs;
    for (const auto& b : initial.brushes) (b.index<firstCliff ? roads : cliffs).insert({b.entity,b.index});
    auto plan=BrushReshape::fitCliffToRoad(d,initial,roads,cliffs);
    ASSERT_TRUE(plan) << plan.error().message.toStdString();
    ASSERT_TRUE(plan.value().commit(d));
    const auto joined=BrushScene::build(d);
    ASSERT_EQ(joined.omitted,0);
    for (float x=2.5f;x<320;x+=4) {
        float y=-1000;
        for (const auto& b : initial.brushes) {
            if (b.index>=firstCliff) continue;
            for (const auto& face : b.faces) {
                if (face.inward.z()>-.9f) continue;
                auto a=face.vertices.last();
                for (auto v : face.vertices) {
                    if ((a.x()<x)!=(v.x()<x))
                        y=std::max(y,float(std::lerp(a.y(),v.y(),(x-a.x())/(v.x()-a.x()))));
                    a=v;
                }
            }
        }
        ASSERT_GT(y,-1000);
        const QVector3D contact(x,y,12);
        bool touches=false;
        for (const auto& b : joined.brushes) {
            if (b.index<firstCliff) continue;
            touches |= std::all_of(b.faces.cbegin(),b.faces.cend(),[&](const auto& f) {
                return QVector3D::dotProduct(f.inward,contact)>=f.distance-.02f;
            });
        }
        ASSERT_TRUE(touches) << x;
    }
}
TEST(RoadSeam, KeepsOwnersGroupCommentsAndRoadBytesAndRejectsStalePreview) {
    MapDraft seed(emptyWorld());
    ASSERT_TRUE(seed.addBox({-128, -32, 0}, {128, 0, 8}, "ROAD"));
    ASSERT_TRUE(seed.addBox({-80, 20, 40}, {80, 32, 64}, "CLIFF"));
    const auto owner = seed.convertBrush(0, 1, "func_wall");
    ASSERT_TRUE(owner);
    const auto& brush = seed.document().entities().last().brushes.first();
    const auto group = QUuid::createUuid();
    auto block = withBrushGroup(seed.document().view(brush.span).toByteArray(), group);
    block.insert(block.indexOf('\n') + 1, "// authored cliff\n");
    auto raw = seed.document().originalBytes();
    raw.replace(brush.span.begin, brush.span.end - brush.span.begin, block);
    MapDraft d(MapDocument::parse(raw).value());
    const BrushKeys roads{{d.entityIdAt(0), 0}}, cliffs{{d.entityIdAt(1), 0}};
    auto plan = [&] { return BrushReshape::fitCliffToRoad(d, BrushScene::build(d), roads, cliffs); };
    auto stale = plan();
    ASSERT_TRUE(stale);
    ASSERT_TRUE(d.addBox({250, 12, -16}, {270, 32, 0}, "OTHER"));
    EXPECT_FALSE(stale.value().commit(d));
    auto fit = plan();
    ASSERT_TRUE(fit) << fit.error().message.toStdString();
    auto roadBytes = [&] {
        return d.document().view(d.document().entities().first().brushes.first().span).toByteArray();
    };
    const auto fixed = roadBytes();
    const auto before = d.document().originalBytes();
    ASSERT_TRUE(fit.value().commit(d));
    EXPECT_EQ(roadBytes(), fixed);
    EXPECT_TRUE(d.document().originalBytes().contains("// authored cliff"));
    const auto result = BrushScene::build(d).brushes.last();
    EXPECT_EQ(result.group, group);
    EXPECT_EQ(d.firstValue(result.entity, "classname"), "func_wall");
    EXPECT_EQ(result.low, QVector3D(-128, 0, 8));
    EXPECT_EQ(result.high, QVector3D(128, 12, 32));
    EXPECT_FALSE(plan());
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}
TEST(RoadSeam, PanelPreviewsCancelsAndCommitsTaggedAndLegacySelections) {
    for (int mode : {0, 1, 2}) {
        SCOPED_TRACE(mode);
        Window w;
        w.resize(1440, 900);
        w.show();
        QApplication::processEvents();
        auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
        auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
        auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
        auto& d = *studio->activeDraft();
        ASSERT_TRUE(d.addBox({-80, -40, 0}, {80, -8, 8}, "ROAD"));
        if (mode == 0) {
            ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cliff, {-80, 8, 14}, {80, 40, 48}, 2, 4, "ROCK", true,
                                       false, 1., 12));
        } else
            ASSERT_TRUE(d.addBox({-80, 8, 14}, {80, 40, 48}, "ROCK"));
        studio->refreshDraft();
        editor->frame();
        auto* top = editor->findChild<QWidget*>("topView");
        auto* action = editor->findChild<QPushButton*>("autoRoadSeam");
        const float scale = std::clamp(.82f * std::min(top->width() / 256.f, top->height() / 128.f), .01f, 2.f);
        auto at = [&](int x, int y) {
            return QPoint(qRound(top->width() * .5 + x * scale), qRound(top->height() * .5 - y * scale));
        };
        if (mode == 2) {
            QTest::mouseClick(top, Qt::LeftButton, {}, at(0, -24));
        } else {
            QTest::mousePress(top, Qt::LeftButton, {}, at(-94, -50));
            QTest::mouseRelease(top, Qt::LeftButton, {}, at(94, 50));
        }
        ASSERT_TRUE(action && action->isVisible());
        if (mode == 2) {
            action->click();
            QTest::mouseClick(top, Qt::LeftButton, {}, at(0, 24));
        }
        const auto before = d.document().originalBytes();
        const auto rev = d.revision();
        for (bool accept : {false, true}) {
            bool opened = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg)
                    return;
                opened = dlg->objectName() == "roadSeamPreview";
                auto* swap = dlg->findChild<QPushButton*>("swapRoadSeam");
                EXPECT_EQ(swap->isVisible(), mode == 1);
                if (mode == 1 && !accept)
                    swap->click();
                EXPECT_EQ(d.document().originalBytes(), before);
                if (accept)
                    dlg->accept();
                else
                    dlg->reject();
            });
            action->click();
            QApplication::processEvents();
            ASSERT_TRUE(opened);
            EXPECT_EQ(d.revision(), rev + int(accept));
        }
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(), before);
    }
}
TEST(BrushReshape, PreservingMergeRejoinsDiagonalCutWithOriginalExteriorFaceRecords) {
    for (bool valve : {false, true}) {
        MapDraft draft(emptyWorld(valve));
        ASSERT_TRUE(draft.addBox({0, 0, 0}, {64, 192, 64}, "BRICK"));
        ASSERT_TRUE(draft.paintFace(0, 0, 0, "GRID", FaceMapping{{11, -3}, {.5, 2}, 90}));
        auto records = [&] {
            QSet<QByteArray> faces;
            for (const auto& face : draft.document().entities()[0].brushes[0].faces)
                faces.insert(draft.document().view(face.span).toByteArray());
            return faces;
        };
        const auto original = records();
        auto cut = BrushReshape::cut(draft, BrushScene::build(draft).brushes.first(),
                                     {0, 0, 0}, {64, 192, 0}, {0, 0, 64}, ClipSide::Both);
        ASSERT_TRUE(cut);
        ASSERT_TRUE(cut.value().commit(draft));
        auto joined = BrushReshape::mergePreservingShape(draft, BrushScene::build(draft), {{0, 0}, {0, 1}});
        ASSERT_TRUE(joined);
        ASSERT_EQ(joined.value().size(), 1);
        EXPECT_EQ(records(), original);
        EXPECT_EQ(BrushScene::build(draft).omitted, 0);
    }
}
TEST(BrushReshape, PreservingMergeKeepsOpeningAndUnselectedBrushAndRemapsSelection) {
    MapDraft draft(emptyWorld());
    // Two side posts and a lintel split into three blocks, with a separate unselected detail.
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 64}, "WALL"));
    ASSERT_TRUE(draft.addBox({0, 0, 64}, {16, 16, 80}, "WALL"));
    ASSERT_TRUE(draft.addBox({16, 0, 64}, {64, 16, 80}, "WALL"));
    ASSERT_TRUE(draft.addBox({32, 4, 8}, {36, 8, 12}, "DETAIL"));
    ASSERT_TRUE(draft.addBox({64, 0, 64}, {80, 16, 80}, "WALL"));
    ASSERT_TRUE(draft.addBox({64, 0, 0}, {80, 16, 64}, "WALL"));
    const auto before = draft.document().originalBytes();
    const auto detail = draft.document().view(draft.document().entities()[0].brushes[3].span).toByteArray();
    const auto revision = draft.revision();
    auto joined = BrushReshape::mergePreservingShape(draft, BrushScene::build(draft),
                                                      {{0, 0}, {0, 1}, {0, 2}, {0, 4}, {0, 5}});
    ASSERT_TRUE(joined);
    const BrushKeys expected{{0, 0}, {0, 1}, {0, 3}};
    EXPECT_EQ(joined.value(), expected);
    EXPECT_EQ(draft.revision(), revision + 1);
    const auto& brushes = draft.document().entities()[0].brushes;
    ASSERT_EQ(brushes.size(), 4);
    EXPECT_EQ(draft.document().view(brushes[2].span).toByteArray(), detail);
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.omitted, 0);
    for (int x = 1; x < 80; x += 2)
        for (int z = 1; z < 80; z += 2) {
            int occupied = 0;
            for (const auto& b : scene.brushes)
                if (joined.value().contains({0, b.index}))
                    occupied += b.low.x() < x && x < b.high.x() && b.low.z() < z && z < b.high.z();
            ASSERT_EQ(occupied, (x < 16 || x > 64 || z > 64) ? 1 : 0);
        }
    const auto after = draft.document().originalBytes();
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), before);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.document().originalBytes(), after);
}
TEST(BrushReshape, PreservingMergeKeepsGapsPartialContactAndTextureSeams) {
    const BrushKeys keys{{0, 0}, {0, 1}};
    auto expectUnchanged = [&](MapDraft& draft) {
        const auto before = draft.document().originalBytes();
        const auto revision = draft.revision();
        auto result = BrushReshape::mergePreservingShape(draft, BrushScene::build(draft), keys);
        ASSERT_TRUE(result);
        EXPECT_EQ(result.value(), keys);
        EXPECT_EQ(draft.document().originalBytes(), before);
        EXPECT_EQ(draft.revision(), revision);
    };
    for (const auto shift : {0.000001, 16.}) {
        MapDraft draft(emptyWorld());
        ASSERT_TRUE(draft.addBox({16000, 0, 0}, {16032, 32, 32}, "GRID"));
        ASSERT_TRUE(draft.addBox({16032 + shift, 0, 0}, {16064, 32, 32}, "GRID"));
        expectUnchanged(draft);
    }
    for (int y : {1, 32}) {
        MapDraft draft(emptyWorld());
        ASSERT_TRUE(draft.addBox({0, 0, 0}, {32, 32, 32}, "GRID"));
        ASSERT_TRUE(draft.addBox({32, double(y), 0}, {64, 64, 32}, "GRID"));
        expectUnchanged(draft);
    }
    for (bool valve : {false, true}) {
        MapDraft draft(emptyWorld(valve));
        ASSERT_TRUE(draft.addBox({0, 0, 0}, {32, 32, 32}, "GRID"));
        ASSERT_TRUE(draft.addBox({32, 0, 0}, {64, 32, 32}, "GRID"));
        const auto faces = BrushScene::build(draft).brushes[1].faces;
        const auto top = std::find_if(faces.cbegin(), faces.cend(), [](const auto& f) { return f.inward.z() < -.9f; });
        ASSERT_NE(top, faces.cend());
        const int slot = int(top - faces.cbegin());
        ASSERT_TRUE(draft.paintFace(0, 1, slot, "WOOD"));
        expectUnchanged(draft);
        for (auto mapping : {FaceMapping{{1, 0}, {1, 1}}, FaceMapping{{0, 0}, {.5, 1}},
                             FaceMapping{{0, 0}, {1, 1}, 90}}) {
            ASSERT_TRUE(draft.paintFace(0, 1, slot, "GRID", mapping));
            expectUnchanged(draft);
        }
    }
}
TEST(BrushReshape, PreservingMergeOverlappingWallsKeepTheirOuterEndsAndGroup) {
    MapDraft draft(emptyWorld());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {48, 32, 32}, "GRID"));
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {80, 32, 32}, "GRID"));
    const BrushKeys keys{{0, 0}, {0, 1}};
    const auto group = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(draft, BrushScene::build(draft), keys, group));
    ASSERT_TRUE(BrushSelection::setGroup(draft, BrushScene::build(draft), {{0, 1}}, {}));
    auto unchanged = BrushReshape::mergePreservingShape(draft, BrushScene::build(draft), keys);
    ASSERT_TRUE(unchanged);
    EXPECT_EQ(unchanged.value(), keys);
    ASSERT_TRUE(BrushSelection::setGroup(draft, BrushScene::build(draft), keys, group));
    const auto scene = BrushScene::build(draft);
    auto joined = BrushReshape::mergePreservingShape(draft, scene, keys);
    ASSERT_TRUE(joined);
    const auto result = BrushScene::build(draft);
    ASSERT_EQ(result.brushes.size(), 1);
    EXPECT_EQ(result.brushes[0].low, QVector3D(0, 0, 0));
    EXPECT_EQ(result.brushes[0].high, QVector3D(80, 32, 32));
    EXPECT_EQ(result.brushes[0].group, group);
    EXPECT_FALSE(BrushReshape::mergePreservingShape(draft, scene, keys));
}
TEST(BrushReshape, PreservingMergeRevisitsPairsAfterBothRowsAreComplete) {
    MapDraft draft(emptyWorld());
    BrushKeys keys;
    for (int y : {0, 32})
        for (int x : {0, 32, 64}) {
            keys.insert({0, int(keys.size())});
            ASSERT_TRUE(draft.addBox({double(x), double(y), 0}, {double(x + 32), double(y + 32), 32}, "GRID"));
        }
    const auto revision = draft.revision();
    auto joined = BrushReshape::mergePreservingShape(draft, BrushScene::build(draft), keys);
    ASSERT_TRUE(joined);
    EXPECT_EQ(joined.value().size(), 1);
    EXPECT_EQ(draft.revision(), revision + 1);
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 1);
    EXPECT_EQ(scene.brushes.first().low, QVector3D(0, 0, 0));
    EXPECT_EQ(scene.brushes.first().high, QVector3D(96, 64, 32));
}
TEST(BrushReshape, HollowShellIsTheOuterBrushMinusItsInset) {
    for (auto direction : {ShellDirection::Inward, ShellDirection::Outward})
        for (bool valve : {false, true})
            for (auto shape : {BrushPrimitive::Block, BrushPrimitive::Wedge, BrushPrimitive::Cylinder}) {
                MapDraft draft(emptyWorld(valve));
                ASSERT_TRUE(draft.addPrimitive(shape, {-128, -96, 0}, {128, 96, 160}, 2, 8, "GRID"));
                ASSERT_TRUE(draft.paintFace(0, 0, 0, "BRICK", FaceMapping{{8, -4}, {0.5, 2}}));
                const auto bytes = draft.document().originalBytes();
                const auto original = BrushScene::build(draft).brushes.first();
                const auto rev = draft.revision();
                auto hollow = BrushReshape::hollow(draft, original, 16, direction);
                ASSERT_TRUE(hollow) << hollow.error().message.toStdString();
                EXPECT_EQ(draft.revision(), rev);
                EXPECT_EQ(hollow.value().pieces().size(), original.faces.size());
                ASSERT_TRUE(hollow.value().commit(draft));
                EXPECT_FALSE(hollow.value().commit(draft));
                auto result = BrushScene::build(draft);
                EXPECT_EQ(result.omitted, 0);
                auto clearance = [](const SceneBrush& b, QVector3D p) {
                    float distance = 1e9f;
                    for (const auto& f : b.faces)
                        distance = std::min(distance, QVector3D::dotProduct(f.inward, p) - f.distance);
                    return distance;
                };
                int cavity = 0, shell = 0;
                const float inner = direction == ShellDirection::Inward ? 16.f : 0.f;
                for (float x = -163.25f; x < 168; x += 15)
                    for (float y = -121.75f; y < 130; y += 17)
                        for (float z = -22.625f; z < 190; z += 11) {
                            QVector3D p{x, y, z};
                            float distance = clearance(original, p);
                            int walls = 0;
                            for (const auto& piece : result.brushes)
                                walls += clearance(piece, p) > 0;
                            ASSERT_EQ(walls, (distance > inner - 16 && distance < inner) ? 1 : 0);
                            cavity += distance > inner;
                            shell += walls;
                        }
                EXPECT_GT(cavity, 0);
                EXPECT_GT(shell, 0);
                int brickFaces = 0;
                for (const auto& b : draft.document().entities().first().brushes)
                    for (const auto& f : b.faces) {
                        EXPECT_EQ(f.projection, valve ? MapProjection::Valve220 : MapProjection::Classic);
                        if (draft.display(f.texture) == "BRICK") {
                            ++brickFaces;
                            EXPECT_EQ(f.shift[0], 8);
                            EXPECT_EQ(f.scale[1], 2);
                        }
                    }
                EXPECT_GE(brickFaces, 2);
                ASSERT_TRUE(draft.undo());
                EXPECT_EQ(draft.document().originalBytes(), bytes);
                ASSERT_TRUE(draft.redo());
                EXPECT_EQ(BrushScene::build(draft).brushes.size(), original.faces.size());
            }
}
TEST(BrushReshape, HollowRejectsOverflowAndKeepsBrushEntityOwnership) {
    MapDraft d(emptyWorld());
    ASSERT_TRUE(d.addBox({32600, 0, 0}, {32768, 64, 80}, "GRID"));
    const auto original = BrushScene::build(d).brushes.first();
    EXPECT_FALSE(BrushReshape::hollow(d, original, 8, ShellDirection::Outward));
    EXPECT_FALSE(BrushReshape::hollow(d, original, 32));
    EXPECT_FALSE(BrushReshape::hollow(d, original, 0));
    auto owner = d.convertBrush(0, 0, "func_wall");
    ASSERT_TRUE(owner);
    auto id = owner.value().first;
    EXPECT_FALSE(BrushReshape::hollow(d, original, 8));
    auto source = BrushScene::build(d).brushes.first();
    auto shape = BrushReshape::hollow(d, source, 8);
    ASSERT_TRUE(shape);
    ASSERT_TRUE(shape.value().commit(d));
    EXPECT_TRUE(d.document().entities()[0].brushes.isEmpty());
    EXPECT_EQ(d.document().entities()[d.rowOfEntity(id)].brushes.size(), 6);
    EXPECT_EQ(d.firstValue(id, "classname"), "func_wall");
}
TEST(BrushReshape, HollowDialogCanCancelAndRejectThicknessThenWalkInside) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-128, -128, 0}, {128, 128, 160}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    auto* button = editor->findChild<QPushButton*>("hollowBrushButton");
    ASSERT_TRUE(button && button->isEnabled());
    const auto bytes = d.document().originalBytes();
    auto rev = d.revision();
    for (bool cancel : {true, false}) {
        w.activateWindow();
        top->setFocus();
        QApplication::processEvents();
        bool visited = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg)
                return;
            visited = true;
            auto* thickness = dlg->findChild<QSpinBox*>("wallThickness");
            auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            thickness->setValue(81);
            EXPECT_FALSE(ok->isEnabled());
            auto* direction = dlg->findChild<QComboBox*>("wallDirection");
            direction->setCurrentIndex(1);
            EXPECT_TRUE(ok->isEnabled());
            direction->setCurrentIndex(0);
            thickness->setValue(16);
            EXPECT_TRUE(ok->isEnabled());
            EXPECT_EQ(d.revision(), rev);
            if (cancel)
                dlg->reject();
            else
                ok->click();
        });
        if (cancel)
            button->click();
        else
            QTest::keyClick(top, Qt::Key_H, Qt::ControlModifier);
        ASSERT_TRUE(visited);
        if (cancel)
            EXPECT_EQ(d.document().originalBytes(), bytes);
    }
    EXPECT_EQ(d.revision(), rev + 1);
    ASSERT_EQ(BrushScene::build(d).brushes.size(), 6);
    w.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    QTest::keyClick(top, Qt::Key_F5);
    auto pos = editor->walkingPosition();
    ASSERT_TRUE(pos);
    EXPECT_GT(pos->z(), 50);
    EXPECT_LT(pos->z(), 58);
    EXPECT_NEAR(pos->x(), 0, 0.1);
    EXPECT_FALSE(BrushScene::build(d).blocksCamera(*pos));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::keyPress(camera, Qt::Key_W);
    ASSERT_TRUE(QTest::qWaitFor(
        [&] {
            auto p = editor->walkingPosition();
            return p && (*p - *pos).length() > 8;
        },
        1500));
    QTest::keyRelease(camera, Qt::Key_W);
    QTest::keyClick(camera, Qt::Key_Escape);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), bytes);
}
TEST(BrushReshape, ClipSidesSplitSaveRoundTripAndOneUndo) {
    for (bool valve : {false, true}) {
        MapDraft draft(emptyWorld(valve));
        ASSERT_TRUE(draft.addBox({-96, -48, 0}, {96, 48, 64}, "GRID"));
        auto source = draft.document().originalBytes();
        auto solid = BrushScene::build(draft).brushes.first();
        for (auto side : {ClipSide::Arrow, ClipSide::Opposite, ClipSide::Both}) {
            auto cut = BrushReshape::cut(draft, solid, start, end, extrude, side);
            ASSERT_TRUE(cut) << cut.error().message.toStdString();
            EXPECT_EQ(draft.document().originalBytes(), source);
            auto before = draft.revision();
            ASSERT_TRUE(cut.value().commit(draft));
            EXPECT_EQ(draft.revision(), before + 1);
            MapDraft reopened(MapDocument::parse(draft.document().originalBytes()).value());
            auto scene = BrushScene::build(reopened);
            ASSERT_EQ(scene.omitted, 0);
            ASSERT_EQ(scene.brushes.size(), side == ClipSide::Both ? 2 : 1);
            for (int i = 0; i < scene.brushes.size(); ++i) {
                EXPECT_EQ(scene.brushes[i].faces.size(), 5);
                EXPECT_EQ(brushCorners(scene.brushes[i]).size(), 6);
                const bool lower = i == 0 && side != ClipSide::Opposite;
                for (auto p : brushCorners(scene.brushes[i])) {
                    const auto above = p.z() - (p.x() + 96) / 3;
                    EXPECT_LE(lower ? above : -above, 0.02f);
                }
                for (const auto& face : reopened.document().entities()[0].brushes[i].faces) {
                    EXPECT_EQ(face.projection, valve ? MapProjection::Valve220 : MapProjection::Classic);
                    EXPECT_EQ(reopened.display(face.texture), "GRID");
                }
            }
            EXPECT_FALSE(cut.value().commit(draft));
            ASSERT_TRUE(draft.undo());
            EXPECT_EQ(draft.document().originalBytes(), source);
            ASSERT_TRUE(draft.redo());
            ASSERT_TRUE(draft.undo());
        }
        EXPECT_FALSE(BrushReshape::cut(draft, solid, start, start, extrude, ClipSide::Arrow));
        EXPECT_FALSE(BrushReshape::cut(draft, solid, {-96, 0, 64}, {96, 0, 64}, extrude, ClipSide::Both));
        EXPECT_EQ(draft.document().originalBytes(), source);
    }
}
TEST(BrushReshape, SingleCornerRetessellatesAndCollapsedEdgeWelds) {
    MapDraft draft(emptyWorld());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {64, 64, 64}, "BRICK"));
    auto original = draft.document().originalBytes();
    auto solid = BrushScene::build(draft).brushes.first();
    auto moved = BrushReshape::drag(draft, solid, {{64, 64, 64}}, {0, 0, 32});
    ASSERT_TRUE(moved) << moved.error().message.toStdString();
    ASSERT_TRUE(moved.value().commit(draft));
    auto after = BrushScene::build(draft).brushes.first();
    EXPECT_EQ(brushCorners(after).size(), 8);
    EXPECT_GE(after.faces.size(), 7);
    EXPECT_TRUE(brushCorners(after).contains(QVector3D(64, 64, 96)));
    EXPECT_TRUE(brushCorners(after).contains(QVector3D(64, 0, 64)));
    EXPECT_FALSE(BrushReshape::drag(draft, solid, {{64, 64, 64}}, {0, 0, 16}));
    ASSERT_TRUE(draft.undo());
    auto wedge = BrushReshape::drag(draft, solid, {{0, 0, 64}, {0, 64, 64}}, {0, 0, -64});
    ASSERT_TRUE(wedge);
    ASSERT_TRUE(wedge.value().commit(draft));
    EXPECT_EQ(brushCorners(BrushScene::build(draft).brushes.first()).size(), 6);
    ASSERT_TRUE(draft.undo());
    EXPECT_FALSE(
        BrushReshape::drag(draft, solid, {{0, 0, 64}, {0, 64, 64}, {64, 0, 64}, {64, 64, 64}}, {0, 0, -64}));
    EXPECT_FALSE(BrushReshape::drag(draft, solid, {{64, 64, 64}}, {-32, -32, -32}));
    EXPECT_EQ(draft.document().originalBytes(), original);
}
TEST(BrushReshape, WalkFromFloorUpRampAndBackDownButStopAtWall) {
    MapDraft draft(emptyWorld());
    ASSERT_TRUE(draft.addBox({-200, -96, -16}, {180, 96, 0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-96, -48, 0}, {96, 48, 64}, "RAMP"));
    ASSERT_TRUE(draft.addBox({96, -48, 0}, {120, 48, 160}, "WALL"));
    auto box = BrushScene::build(draft).brushes[1];
    auto cut = BrushReshape::cut(draft, box, start, end, extrude, ClipSide::Arrow);
    ASSERT_TRUE(cut);
    ASSERT_TRUE(cut.value().commit(draft));
    auto scene = BrushScene::build(draft);
    QVector3D eye(-144, 0, 36.02f);
    WalkerState state;
    QVector3D velocity;
    for (int i = 0; i < 190; ++i)
        scene.advanceWalker(state, eye, velocity, {1, 0, 0}, false, 0.01f);
    EXPECT_NEAR(eye.x(), 96 - 16 - .03125f, .001f);
    EXPECT_GT(eye.z(), 98);
    EXPECT_FALSE(scene.blocksCamera(eye));
    for (int i = 0; i < 120 && eye.x() >= -130; ++i)
        scene.advanceWalker(state, eye, velocity, {-1, 0, 0}, false, 0.01f);
    EXPECT_LT(eye.x(), -125);
    EXPECT_NEAR(eye.z(), 36, 0.2f);
}
TEST(BrushReshape, BatchClipRemapsIndicesOwnersAndUndoWithoutTouchingOtherBrushes) {
    for (bool valve : {false,true}) {
        MapDraft d(emptyWorld(valve));
        ASSERT_TRUE(d.addBox({-64,-16,0},{64,16,32},"CUT"));
        ASSERT_TRUE(d.addBox({96,-16,0},{128,16,32},"RIGHT"));
        ASSERT_TRUE(d.addBox({-128,-16,0},{-96,16,32},"UNSELECTED"));
        ASSERT_TRUE(d.addBox({-160,-16,0},{-144,16,32},"LEFT"));
        const auto owner = d.convertBrush(0,3,"func_wall");
        ASSERT_TRUE(owner);
        const BrushKeys keys{{0,0},{0,1},owner.value()};
        const auto before = d.document().originalBytes();
        const auto rev = d.revision();
        const auto scene = BrushScene::build(d);
        auto clip = [&](ClipSide side) {
            return BrushReshape::cutSelection(d,scene,keys,{0,-16,0},{0,16,0},{0,0,64},side);
        };
        auto both = clip(ClipSide::Both);
        ASSERT_TRUE(both);
        EXPECT_EQ(both.value().resultSelection().size(),4);
        EXPECT_EQ(both.value().selectionPreview()->brushes.size(),5);
        auto arrow = clip(ClipSide::Arrow);
        ASSERT_TRUE(arrow);
        EXPECT_EQ(d.revision(),rev);
        ASSERT_TRUE(arrow.value().commit(d));
        EXPECT_EQ(d.rowOfEntity(owner.value().first),-1);
        EXPECT_EQ(d.document().entities()[0].brushes.size(),3);
        EXPECT_EQ(d.revision(),rev+1);
        EXPECT_FALSE(both.value().commit(d));
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(),before);
        both = clip(ClipSide::Both);
        ASSERT_TRUE(both);
        ASSERT_TRUE(both.value().commit(d));
        const auto built = BrushScene::build(d);
        const auto& preview = both.value().selectionPreview()->brushes;
        ASSERT_EQ(built.brushes.size(),preview.size());
        for (int i=0;i<preview.size();++i) {
            EXPECT_EQ(built.brushes[i].index,preview[i].index);
            EXPECT_EQ(built.brushes[i].entity,preview[i].entity);
            EXPECT_EQ(built.brushes[i].low,preview[i].low);
            EXPECT_EQ(built.brushes[i].high,preview[i].high);
        }
        EXPECT_EQ(built.brushes[3].faces[0].texture,"UNSELECTED");
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(),before);
    }
}
TEST(BrushReshape, SharedEdgeAcrossTwoSelectedBrushesMovesTogetherAndRejectsInvalidDrag) {
    MapDraft d(emptyWorld());
    ASSERT_TRUE(d.addBox({-32,-32,0},{0,32,32},"A"));
    ASSERT_TRUE(d.addBox({0,-32,0},{32,32,32},"B"));
    auto scene = BrushScene::build(d);
    const QList<QVector3D> edge{{0,-32,32},{0,32,32}};
    const BrushKeys both{{0,0},{0,1}};
    auto before = d.document().originalBytes();
    auto moved = BrushReshape::dragSelection(d,scene,both,edge,{0,0,16});
    ASSERT_TRUE(moved);
    ASSERT_TRUE(moved.value().commit(d));
    for (const auto& b : BrushScene::build(d).brushes) {
        const auto corners = brushCorners(b);
        EXPECT_EQ(std::count_if(corners.begin(),corners.end(),[](auto p){return std::abs(p.x()) < 0.002f && std::abs(p.z()-48) < 0.002f;}),2);
    }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(),before);
    auto rev = d.revision();
    EXPECT_FALSE(BrushReshape::dragSelection(d,scene,both,edge,{0,0,32768}));
    EXPECT_EQ(d.revision(),rev);
}
TEST(BrushReshape, ViewBadgeEdgeHandleAndClipTwoBrushesFromTop) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-96,-32,0},{-32,32,64},"WALL_A"));
    ASSERT_TRUE(d.addBox({32,-32,0},{96,32,64},"WALL_B"));
    studio->refreshDraft();
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* top = editor->findChild<QWidget*>("topView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    auto* picker = camera->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(picker && picker->isVisible());
    const auto quad = top->property("viewMode");
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    for (int mode : {1,3,2,4,5,6,0}) {
        QTest::mouseClick(picker,Qt::LeftButton,{},QPoint(picker->width()-8,picker->height()/2));
        auto* list = picker->view();
        ASSERT_TRUE(QTest::qWaitFor([&] {return list->isVisible();}));
        const auto item = picker->model()->index(picker->findData(mode),0);
        ASSERT_TRUE(item.isValid());
        const auto pos = list->visualRect(item).center();
        QTest::qWait(QApplication::doubleClickInterval()+20);
        QTest::mouseMove(list->viewport(),pos);
        QTest::mouseClick(list->viewport(),Qt::LeftButton,{},pos,40);
        ASSERT_TRUE(QTest::qWaitFor([&] {return !list->isVisible() && camera->property("viewMode").toInt()==mode;},1000));
        EXPECT_EQ(top->property("viewMode"),quad);
    }
    const auto scale = std::clamp(0.82f*std::min(top->width()/256.f,top->height()/128.f),0.01f,2.f);
    auto xy = [&](int x,int y) { return QPoint(qRound(top->width()*.5+x*scale),qRound(top->height()*.5-y*scale)); };
    tool->setCurrentIndex(0);
    QTest::mouseClick(top,Qt::LeftButton,{},xy(-64,0));
    const auto before = d.document().originalBytes();
    tool->setCurrentIndex(4);
    // Top edge midpoint has two projected copies. Move just the upper edge.
    QTest::mousePress(top,Qt::LeftButton,{},xy(-64,32));
    QTest::mouseRelease(top,Qt::LeftButton,{},xy(-64,48));
    ASSERT_EQ(d.revision(),3);
    auto corners = brushCorners(BrushScene::build(d).brushes.first());
    EXPECT_EQ(std::count_if(corners.begin(),corners.end(),[](auto v){return v.y()==48 && v.z()==64;}),2);
    EXPECT_EQ(std::count_if(corners.begin(),corners.end(),[](auto v){return v.y()==32 && v.z()==0;}),2);
    editor->undo(false);
    ASSERT_EQ(d.document().originalBytes(),before);
    tool->setCurrentIndex(0);
    QTest::mouseClick(top,Qt::LeftButton,{},xy(-64,0));
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,xy(64,0));
    tool->setCurrentIndex(3);
    auto* side = editor->findChild<QComboBox*>("clipSide");
    ASSERT_TRUE(side);
    side->setCurrentIndex(2);
    const auto rev = d.revision();
    const auto withoutPlane = camera->grab().toImage();
    QTest::mousePress(top,Qt::LeftButton,{},xy(-64,-48));
    QTest::mouseRelease(top,Qt::LeftButton,{},xy(-64,48));
    EXPECT_EQ(d.revision(),rev);
    EXPECT_NE(withoutPlane,camera->grab().toImage());
    // Move the start handle. The fixed endpoint still lies at x=-64.
    QTest::mousePress(top,Qt::LeftButton,{},xy(-64,-48));
    QTest::mouseRelease(top,Qt::LeftButton,{},xy(-32,-48));
    EXPECT_EQ(d.revision(),rev);
    const auto shot = qEnvironmentVariable("GAMS_CLIP_PLANE_SCREENSHOT");
    QApplication::processEvents();
    EXPECT_TRUE(side->isVisible());
    if (!shot.isEmpty()) EXPECT_TRUE(w.grab().save(shot));
    QSettings counts(QSettings::defaultFormat(), QSettings::UserScope,"GAMS","CompilerStudio");
    const auto clips = counts.value("editor/statistics/clip").toLongLong();
    QTest::keyClick(top,Qt::Key_Return);
    EXPECT_EQ(counts.value("editor/statistics/clip").toLongLong(), clips+1);
    ASSERT_EQ(d.revision(),rev+1);
    EXPECT_EQ(d.document().entities().first().brushes.size(),3);
    const auto after = BrushScene::build(d);
    EXPECT_NEAR(after.brushes[0].low.x(),-58.6667,0.1);
    EXPECT_EQ(after.brushes[2].faces[0].texture,"WALL_B");
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}
TEST(BrushReshape, PerspectiveHandlesCommitOneCornerDrag) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-64, -64, -64}, {64, 64, 64}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* front = editor->findChild<QWidget*>("frontView");
    auto* view = editor->findChild<QWidget*>("cameraView");
    QTest::mouseClick(front, Qt::LeftButton, {}, front->rect().center());
    QTest::keyClick(front, Qt::Key_V, Qt::ShiftModifier);
    ASSERT_EQ(editor->findChild<QComboBox*>("editorTool")->currentIndex(), 4);
    EditorCamera camera;
    camera.yaw = 45;
    camera.pitch = -25;
    camera.eye = -camera.forward() * QVector3D(128, 128, 128).length() * 1.35f;
    const auto v = QVector3D(-64, -64, 64) - camera.eye;
    const float scale = view->width() * 0.68f / QVector3D::dotProduct(camera.forward(), v);
    auto up = QVector3D::crossProduct(camera.right(), camera.forward());
    QPoint handle(qRound(view->width() * 0.5 + QVector3D::dotProduct(camera.right(), v) * scale),
                  qRound(view->height() * 0.5 - QVector3D::dotProduct(up, v) * scale));
    const auto before = draft.document().originalBytes();
    QTest::mousePress(view, Qt::LeftButton, {}, handle);
    QTest::mouseRelease(view, Qt::LeftButton, {}, handle - QPoint(0, 24));
    ASSERT_EQ(draft.revision(), 2);
    EXPECT_GT(BrushScene::build(draft).brushes.first().high.z(), 64);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), before);
}
TEST(BrushReshape, FourViewsClipVertexDragCancelAndF5Walk) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto* d = studio->activeDraft();
    ASSERT_TRUE(d->addBox({-96, -48, 0}, {96, 48, 64}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* front = editor->findChild<QWidget*>("frontView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    auto* side = editor->findChild<QComboBox*>("clipSide");
    ASSERT_TRUE(front && tool && side);
    auto scale = std::clamp(0.82f * std::min(front->width() / 256.f, front->height() / 128.f), 0.01f, 2.f);
    auto xy = [&](int x, int z) {
        return QPoint(qRound(front->width() * 0.5 + x * scale),
                      qRound(front->height() * 0.5 - (z - 32) * scale));
    };
    QTest::mouseClick(front, Qt::LeftButton, {}, xy(0, 32));
    tool->setCurrentIndex(3);
    auto line = [&] {
        QTest::mousePress(front, Qt::LeftButton, {}, xy(-96, 0));
        QTest::mouseRelease(front, Qt::LeftButton, {}, xy(96, 64));
    };
    const auto before = d->document().originalBytes();
    auto checkEdges = [&](QColor lower, QColor upper) {
        const auto frame = front->grab().toImage();
        auto hasColor = [&](QPoint at, QColor color) {
            const auto center = at * frame.devicePixelRatio();
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    if (frame.pixelColor(center + QPoint(dx, dy)) == color) return true;
            return false;
        };
        EXPECT_TRUE(hasColor(xy(48, 0), lower));
        EXPECT_TRUE(hasColor(xy(-48, 64), upper));
    };
    const QColor discarded("#ff4545");
    line();
    checkEdges(Qt::white, discarded);
    side->setCurrentIndex(1);
    checkEdges(discarded, Qt::white);
    side->setCurrentIndex(2);
    checkEdges(Qt::white, Qt::white);
    QTest::keyClick(front, Qt::Key_F5);
    EXPECT_FALSE(editor->walkingPosition());
    EXPECT_EQ(d->document().originalBytes(), before);
    checkEdges(Qt::white, Qt::white);
    QTest::keyClick(front, Qt::Key_Escape);
    QTest::keyClick(front, Qt::Key_Return);
    ASSERT_EQ(d->revision(), 1);
    line();
    side->setCurrentIndex(0);
    QTest::keyClick(front, Qt::Key_Enter, Qt::KeypadModifier);
    ASSERT_EQ(d->revision(), 2);
    const auto kept = BrushScene::build(*d).brushes.first();
    ASSERT_EQ(kept.faces.size(), 5);
    EXPECT_TRUE(brushCorners(kept).contains({96, -48, 0}));
    EXPECT_FALSE(brushCorners(kept).contains({-96, -48, 64}));
    tool->setCurrentIndex(4);
    QTest::mousePress(front, Qt::LeftButton, Qt::ShiftModifier, xy(96, 64));
    QTest::mouseMove(front, xy(96, 80));
    QTest::keyClick(front, Qt::Key_Escape);
    QTest::mouseRelease(front, Qt::LeftButton, {}, xy(96, 80));
    EXPECT_EQ(d->revision(), 2);
    QTest::mousePress(front, Qt::LeftButton, Qt::ShiftModifier, xy(96, 64));
    QTest::mouseRelease(front, Qt::LeftButton, Qt::ShiftModifier, xy(96, 80));
    ASSERT_EQ(d->revision(), 3);
    EXPECT_EQ(BrushScene::build(*d).brushes.first().high.z(), 80);
    auto screenshot = qEnvironmentVariable("GAMS_RAMP_SCREENSHOT");
    if (!screenshot.isEmpty()) {
        QApplication::processEvents();
        EXPECT_TRUE(w.grab().save(screenshot));
    }
    QTest::keyClick(front, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    const auto initial = *editor->walkingPosition();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::keyPress(camera, Qt::Key_W);
    EXPECT_TRUE(QTest::qWaitFor(
        [&] { return editor->walkingPosition() && editor->walkingPosition()->z() > initial.z() + 40; }, 2500));
    QTest::keyRelease(camera, Qt::Key_W);
    QTest::keyClick(camera, Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    ASSERT_EQ(d->revision(), 3);
    EXPECT_FALSE(w.busy());
}
} // namespace
} // namespace gams
