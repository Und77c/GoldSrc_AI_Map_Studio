#include "apps/desktop/brush_reshape.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QMenu>
#include <QTest>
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
                scene.advanceWalker(state, eye, velocity, {0, 1, 0}, false, 0.025f);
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
        auto owner = d.convertBrush(0, 1, "func_wall");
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
    auto owner = d.convertBrush(0, 0, "func_wall");
    ASSERT_TRUE(owner);
    ASSERT_TRUE(d.addBox({-16, -16, 0}, {16, 16, 32}, "TOOL"));
    auto tool = d.convertBrush(0, 0, "func_wall");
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
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto& d = *static_cast<EntityStudio*>(tabs->widget(1))->activeDraft();
    ASSERT_TRUE(d.addBox({-96, -8, 0}, {96, 8, 112}, "WALL"));
    ASSERT_TRUE(d.addBox({-32, -24, 0}, {32, 24, 80}, "TOOL"));
    static_cast<EntityStudio*>(tabs->widget(1))->refreshDraft();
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
