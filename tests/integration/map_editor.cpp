#include "tests/fixtures/brush_operations.h"
#include "tests/fixtures/import_texture.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/stroke_drag.h"
#include "apps/desktop/assistant_questions.h"
#include "apps/desktop/ui_language.h"
#include <QTextBrowser>
#include "apps/desktop/object_distance.h"
#include <QLabel>
#include <QWheelEvent>
#include "core/map_core/brush_group.h"
#include "apps/desktop/compile_options.h"
#include "apps/desktop/brush_scene.h"
#include "apps/desktop/brush_mdl.h"
#include "apps/desktop/editor_materials.h"
#include "apps/desktop/brush_reshape.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/window.h"
#include "apps/desktop/model_browser.h"
#include "apps/desktop/sprite_browser.h"
#include "apps/desktop/wad_browser.h"
#include "core/map_core/source.h"
#include "core/map_core/map_copy.h"
#include "core/map_core/primitive_profile.h"
#include "core/assets/index.h"
#include "core/bsp_core/bsp.h"
#include "core/mdl_core/model.h"
#include "services/compiler/map_diagnostics.h"
#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QListView>
#include <QMenuBar>
#include <QContextMenuEvent>
#include <QMenu>
#include <QRadioButton>
#include <QProgressDialog>
#include <QSemaphore>
#include <QThreadPool>
#include <QPainter>
#include <QDoubleSpinBox>
#include <QScopeGuard>
#include <QStyleHints>
#include <QJsonDocument>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QTest>
#include <QtEndian>
#include <QtMath>
#include <gtest/gtest.h>
#include <algorithm>
#include <functional>
#include <set>

namespace gams {
namespace {
QByteArray emptyMap() { return "// keep\r\n{\r\n\"classname\" \"worldspawn\"\r\n}\r\n"; }
void acceptNextEditorBuildDialog(Window& window) {
    QTimer::singleShot(0, &window, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto* box = dialog->findChild<QDialogButtonBox*>();
        auto* start = box ? box->button(QDialogButtonBox::Ok) : nullptr;
        if (!start) {
            dialog->reject();
            FAIL() << "Missing start build button";
        }
        EXPECT_EQ(start->text(), "开始编译");
        start->click();
    });
}
void confirmEditorBuild(Window& window) {
    acceptNextEditorBuildDialog(window);
    window.findChild<QAction*>("compileEditorDraft")->trigger();
}
TEST(MapEditor, SolidTransactionGeometryUndoAndHitVolume) {
    MapDraft d(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(d.addBox({-64, -32, -16}, {64, 32, 0}, "GRID"));
    auto original = d.document().originalBytes();
    int id = d.entityIdAt(0);
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 1);
    ASSERT_EQ(scene.brushes.first().faces.size(), 6);
    EXPECT_EQ(scene.brushes.first().low, QVector3D(-64, -32, -16));
    EXPECT_EQ(scene.brushes.first().high, QVector3D(64, 32, 0));
    EXPECT_TRUE(scene.blocksCamera({0, 0, 35}));
    EXPECT_FALSE(scene.blocksCamera({0, 0, 36}));
    ASSERT_TRUE(BrushSelection::transform(d, BrushScene::build(d), {{id, 0}}, {16, 16, 8}, 0, 1, 0, false));
    EXPECT_EQ(BrushScene::build(d).brushes.first().low, QVector3D(-48, -16, -8));
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), original);
    ASSERT_TRUE(BrushSelection::transformComponents(d, BrushScene::build(d), {{id, 0}},
        ComponentTransform{.scale = {2, 1, 1}, .lockMove = false, .lockScale = false, .pivot = QVector3D{-64, -32, -16}, .texture = "BRICK"}));
    const auto resized = BrushScene::build(d);
    EXPECT_EQ(resized.brushes.first().high, QVector3D(192, 32, 0));
    EXPECT_EQ(resized.brushes.first().faces.first().texture, "BRICK");
    ASSERT_TRUE(d.undo());
    ASSERT_TRUE(d.removeBrush(id, 0));
    EXPECT_TRUE(BrushScene::build(d).brushes.isEmpty());
    ASSERT_TRUE(d.undo());
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), emptyMap());
    EXPECT_FALSE(d.addBox({0, 0, 0}, {0, 1, 2}, "GRID"));
    EXPECT_FALSE(d.addBox({0, 0, 0}, {1, 1, 2}, "bad texture"));
    EXPECT_FALSE(d.removeBrush(id, 1));
}
TEST(MapEditor, PrimitivesFitDrawnBoundsInAllPlanes) {
    for (auto shape : {BrushPrimitive::Cylinder,BrushPrimitive::Wedge}) {
        for (int axis = 0; axis < 3; ++axis) {
            for (int sides : {3, 8, 15, 32}) {
                MapDraft d(MapDocument::parse(emptyMap()).value());
                ASSERT_TRUE(d.addPrimitive(shape, {-48, -32, -16}, {64, 80, 40}, axis, sides, "GRID"));
                auto scene = BrushScene::build(d);
                ASSERT_EQ(scene.brushes.size(), 1);
                const auto& b = scene.brushes.first();
                EXPECT_EQ(b.faces.size(), shape == BrushPrimitive::Cylinder ? sides + 2 : 5);
                EXPECT_LT((b.low - QVector3D(-48, -32, -16)).length(), 0.02f);
                EXPECT_LT((b.high - QVector3D(64, 80, 40)).length(), 0.02f);
                ASSERT_TRUE(d.undo());
                EXPECT_EQ(d.document().originalBytes(), emptyMap());
            }
        }
    }
    MapDraft d(MapDocument::parse(emptyMap()).value());
    EXPECT_FALSE(d.addPrimitive(BrushPrimitive::Cylinder, {0, 0, 0}, {32, 32, 32}, 2, 2, "GRID"));
}
TEST(MapEditor, RoundedCylinderRejectsCollapsedFacesAndKeepsFractionalMode) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    auto before = d.revision();
    EXPECT_FALSE(d.addPrimitive(BrushPrimitive::Cylinder,{0,0,0},{2,2,4},2,16,"GRID",true));
    EXPECT_EQ(d.revision(),before);
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder,{0,0,0},{64,64,48},2,7,"GRID",true));
    auto rounded = d.document().originalBytes();
    ASSERT_TRUE(d.undo());
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder,{0,0,0},{64,64,48},2,7,"GRID",false));
    EXPECT_NE(d.document().originalBytes(),rounded);
}
TEST(MapEditor, NewPrimitiveShapesFitBoundsAndArchHasAnOpenMiddle) {
    for (auto shape : {BrushPrimitive::Cone, BrushPrimitive::Sphere, BrushPrimitive::Rock, BrushPrimitive::Arch})
        for (int axis = 0; axis < 3; ++axis)
            for (bool integer : {false,true}) {
                SCOPED_TRACE(testing::Message() << int(shape) << " axis " << axis << " round " << integer);
                MapDraft d(MapDocument::parse(emptyMap()).value());
                auto result = d.addPrimitive(shape, {-64,-64,-64}, {64,64,64}, axis, 8, "GRID", integer, true);
                ASSERT_TRUE(result) << result.error().message.toStdString();
                const auto scene = BrushScene::build(d);
                ASSERT_EQ(scene.brushes.size(), shape == BrushPrimitive::Arch ? 8 : 1);
                QVector3D low(100,100,100), high(-100,-100,-100);
                for (const auto& brush : scene.brushes) {
                    for (int k = 0; k < 3; ++k) {
                        low[k] = std::min(low[k],brush.low[k]); high[k] = std::max(high[k],brush.high[k]);
                    }
                    if (shape == BrushPrimitive::Arch) {
                        QVector3D opening;
                        opening[axis == 2 ? 1 : 2] = -48;
                        bool inside = true;
                        for (const auto& face : brush.faces)
                            inside &= QVector3D::dotProduct(face.inward,opening) >= face.distance-.01f;
                        EXPECT_FALSE(inside);
                    }
                }
                EXPECT_LT((low-QVector3D(-64,-64,-64)).length(), .02f);
                EXPECT_LT((high-QVector3D(64,64,64)).length(), .02f);
                ASSERT_TRUE(d.undo());
                EXPECT_EQ(d.document().originalBytes(),emptyMap());
            }
}
TEST(MapEditor, EntityConversionAndFaceTexturePreserveOtherBrushesAndIds) {
    MapDraft d(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(d.addBox({0, 0, 0}, {32, 32, 32}, "GRID"));
    ASSERT_TRUE(d.addBox({64, 0, 0}, {96, 32, 32}, "GRID"));
    auto lamp = d.createPoint(d.revision(), {{"classname", "light"}, {"origin", "4 5 6"}});
    ASSERT_TRUE(lamp);
    const auto field = d.pairId(lamp.value(), 1);
    const auto before = d.document().originalBytes();
    auto entity = gams::fixtures::bindBrush(d, 0, 0, "func_wall");
    ASSERT_TRUE(entity);
    EXPECT_EQ(d.firstValue(entity.value().first, "classname"), "func_wall");
    EXPECT_EQ(d.document().entities().first().brushes.size(), 1);
    ASSERT_TRUE(d.paintFace(entity.value().first, 0, 1, "BRICK", FaceMapping{{8, -16}, {0.5, 2}}));
    const auto& painted = d.document().entities().last().brushes[0].faces[1];
    EXPECT_EQ(painted.shift[1], -16);
    EXPECT_EQ(painted.scale[0], 0.5);
    EXPECT_FALSE(d.paintFace(entity.value().first, 0, 1, "BRICK", FaceMapping{{0, 0}, {0, 1}}));
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 2);
    EXPECT_EQ(scene.brushes.last().faces[1].texture, "BRICK");
    EXPECT_EQ(scene.brushes.last().faces[0].texture, "GRID");
    auto restored = gams::fixtures::bindBrush(d, entity.value().first, 0, "worldspawn");
    ASSERT_TRUE(restored);
    EXPECT_EQ(restored.value(), std::make_pair(0, 1));
    EXPECT_EQ(d.rowOfEntity(entity.value().first), -1);
    EXPECT_EQ(d.pairId(lamp.value(), 1), field);
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}
TEST(BrushOwnership, BindManyToOneAndDetachAcrossOwnersAreSingleHistoryEntries) {
    for (bool valve : {false, true}) {
        MapDraft d(
            MapDocument::parse(
                valve ? QByteArray("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n") : emptyMap())
                .value());
        ASSERT_TRUE(d.addBox({0, 0, 0}, {16, 32, 64}, "A"));
        ASSERT_TRUE(d.addBox({32, 0, 0}, {48, 32, 64}, "B"));
        ASSERT_TRUE(d.addBox({64, 0, 0}, {80, 32, 64}, "C"));
        ASSERT_TRUE(d.addBox({96, 0, 0}, {112, 32, 64}, "D"));
        ASSERT_TRUE(d.paintFace(0, 2, 1, "TRIM", FaceMapping{{4, -5}, {0.5, 2}}));
        auto group = QUuid::createUuid();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), {{0, 0}, {0, 2}}, group));
        const auto original = d.document();
        const auto& world = original.entities().first();
        const auto rev = d.revision();
        auto bind = d.convertBrushes({{0, 2}, {0, 0}, {0, 1}}, "func_door");
        ASSERT_TRUE(bind);
        EXPECT_EQ(d.revision(), rev + 1);
        const int door = bind.value().cbegin()->first;
        EXPECT_EQ(bind.value(), (BrushKeys{{door, 0}, {door, 1}, {door, 2}}));
        EXPECT_EQ(d.firstValue(door, "classname"), "func_door");
        const auto bound = d.document();
        ASSERT_EQ(bound.entities().size(), 2);
        ASSERT_EQ(bound.entities().last().brushes.size(), 3);
        const auto entityGroup = brushGroup(bound.view(bound.entities().last().brushes.first().span));
        ASSERT_FALSE(entityGroup.isNull());
        for (int i = 0; i < 3; ++i) {
            const auto actual = bound.view(bound.entities().last().brushes[i].span);
            EXPECT_EQ(brushGroup(actual), entityGroup);
            EXPECT_EQ(actual, withBrushGroup(original.view(world.brushes[i].span).toByteArray(), entityGroup));
        }
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), original.originalBytes());
        ASSERT_TRUE(d.redo());
        EXPECT_EQ(d.document().originalBytes(), bound.originalBytes());
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "targetname", "door_a"}}));
        const auto field = d.pairId(door, 1);
        auto wall = gams::fixtures::bindBrush(d, 0, 0, "func_wall");
        ASSERT_TRUE(wall);
        const int wallId = wall.value().first;
        const auto beforeDetach = d.document().originalBytes();
        const auto beforeRev = d.revision();
        auto detach = d.convertBrushes({{door, 0}, {door, 2}, {wallId, 0}}, "worldspawn");
        ASSERT_TRUE(detach);
        EXPECT_EQ(detach.value(), (BrushKeys{{0, 0}, {0, 1}, {0, 2}}));
        EXPECT_EQ(d.revision(), beforeRev + 1);
        EXPECT_EQ(d.rowOfEntity(wallId), -1);
        EXPECT_EQ(d.firstValue(door, "targetname"), "door_a");
        EXPECT_EQ(d.pairId(door, 1), field);
        ASSERT_EQ(d.document().entities()[d.rowOfEntity(door)].brushes.size(), 1);
        EXPECT_EQ(d.document().view(d.document().entities()[d.rowOfEntity(door)].brushes[0].span),
                  bound.view(bound.entities().last().brushes[1].span));
        auto scene = BrushScene::build(d);
        EXPECT_EQ(scene.brushes[0].group, entityGroup);
        EXPECT_EQ(scene.brushes[1].group, entityGroup);
        const auto afterDetach = d.document().originalBytes();
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), beforeDetach);
        EXPECT_GE(d.rowOfEntity(wallId), 0);
        ASSERT_TRUE(d.redo());
        EXPECT_EQ(d.document().originalBytes(), afterDetach);
        EXPECT_EQ(d.pairId(door, 1), field);
    }
}
TEST(BrushOwnership, MixedSourcesPreserveOtherMembersAndRejectInvalidSelectionAtomically) {
    MapDraft seed(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(seed.addBox({-8, -8, 0}, {8, 8, 16}, "GRID"));
    const auto brush =
        seed.document().view(seed.document().entities().first().brushes.first().span).toByteArray();
    const auto source = "{\n\"classname\" \"func_wall\"\n\"targetname\" \"first\"\n" + brush + "\n" + brush +
                        "\n}\n{\n\"classname\" \"worldspawn\"\n" + brush + "\n" + brush + "\n}\n" +
                        "{\n\"classname\" \"func_wall\"\n" + brush + "\n}\n";
    MapDraft d(MapDocument::parse(source).value());
    const auto rev = d.revision();
    EXPECT_FALSE(d.convertBrushes({{0, 0}, {1, 100}}, "func_wall"));
    EXPECT_FALSE(d.convertBrushes({{0, 0}, {1, 0}}, "light"));
    EXPECT_FALSE(d.convertBrushes({}, "func_door"));
    EXPECT_EQ(d.revision(), rev);
    EXPECT_EQ(d.document().originalBytes(), source);
    const auto field = d.pairId(0, 1);
    auto mixed = d.convertBrushes({{0, 1}, {1, 0}, {2, 0}}, "func_wall");
    ASSERT_TRUE(mixed);
    const int wall = mixed.value().cbegin()->first;
    EXPECT_EQ(d.firstValue(wall, "classname"), "func_wall");
    EXPECT_EQ(mixed.value(), (BrushKeys{{wall, 0}, {wall, 1}, {wall, 2}}));
    EXPECT_EQ(d.document().entities()[d.rowOfEntity(0)].brushes.size(), 1);
    EXPECT_EQ(d.rowOfEntity(2), -1);
    EXPECT_EQ(d.firstValue(0, "targetname"), "first");
    EXPECT_EQ(d.pairId(0, 1), field);
    auto mixedDetach = d.convertBrushes({{1, 0}, {0, 0}, {wall, 1}}, "worldspawn");
    ASSERT_TRUE(mixedDetach);
    EXPECT_EQ(mixedDetach.value(), (BrushKeys{{1, 0}, {1, 1}, {1, 2}}));
    EXPECT_EQ(d.rowOfEntity(0), -1);
    EXPECT_EQ(d.entityIdAt(0), 1);
    EXPECT_EQ(d.document().entities()[d.rowOfEntity(wall)].brushes.size(), 2);
    ASSERT_TRUE(d.undo());
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), source);
    EXPECT_EQ(d.pairId(0, 1), field);
}
TEST(MapEditor, ConvertingOneOfTwoBrushesPreservesOwnerFieldsBeforeWorldspawn) {
    MapDraft seed(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(seed.addBox({0, 0, 0}, {16, 32, 48}, "GRID"));
    auto raw = seed.document().view(seed.document().entities().first().brushes.first().span).toByteArray();
    auto source =
        "{\n\"classname\" \"func_wall\"\n\"targetname\" \"wall_a\"\n" + raw + "\n" + raw + "\n}\n" + emptyMap();
    MapDraft draft(MapDocument::parse(source).value());
    auto field = draft.pairId(0, 1);
    auto one = gams::fixtures::bindBrush(draft, 0, 0, "worldspawn");
    ASSERT_TRUE(one);
    EXPECT_EQ(one.value(), std::make_pair(1, 0));
    EXPECT_EQ(draft.document().entities().first().brushes.size(), 1);
    EXPECT_EQ(draft.firstValue(0, "targetname"), "wall_a");
    EXPECT_EQ(draft.pairId(0, 1), field);
    auto two = gams::fixtures::bindBrush(draft, 0, 0, "worldspawn");
    ASSERT_TRUE(two);
    EXPECT_EQ(two.value(), std::make_pair(1, 1));
    EXPECT_EQ(draft.entityIdAt(0), 1);
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), source);
}
TEST(MapEditor, ClipVisibilityControlsDrawingAndPickingWithoutEditingMap) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-32, -32, 0}, {32, 32, 48}, "CLIP"));
    studio->refreshDraft();
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* clip = editor->findChild<QAction*>("displayGroup4");
    ASSERT_TRUE(clip);
    const auto saved = d.document().originalBytes();
    const auto rev = d.revision();
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(editor->selectedEntity(), 0);
    const auto visible = camera->grab().toImage().pixelColor(camera->rect().center());
    clip->setChecked(false);
    EXPECT_EQ(editor->selectedEntity(), -1);
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(editor->selectedEntity(), -1);
    EXPECT_NE(camera->grab().toImage().pixelColor(camera->rect().center()), visible);
    clip->setChecked(true);
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(editor->selectedEntity(), 0);
    EXPECT_EQ(d.revision(), rev);
    EXPECT_EQ(d.document().originalBytes(), saved);
}
TEST(MapEditor, WorkbenchGripsPrimitivesPathsPaintAndDecals) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    shape->setCurrentIndex(2);
    editor->findChild<QSpinBox*>("primitiveSides")->setValue(6);
    const QPoint middle = top->rect().center();
    const QPoint a = middle - QPoint(40, 28), b = middle + QPoint(40, 28);
    QTest::mousePress(top, Qt::LeftButton, {}, a);
    QTest::mouseMove(top, b);
    QTest::keyClick(top, Qt::Key_Escape);
    QTest::mouseRelease(top, Qt::LeftButton, {}, b);
    EXPECT_TRUE(d.document().entities().first().brushes.isEmpty());
    QTest::mousePress(top, Qt::LeftButton, {}, a);
    QTest::mouseRelease(top, Qt::LeftButton, {}, b);
    EXPECT_TRUE(d.document().entities().first().brushes.isEmpty());
    QTest::keyClick(top, Qt::Key_Return);
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 1);
    ASSERT_EQ(scene.brushes.first().faces.size(), 8);
    tool->setCurrentIndex(0);
    editor->frame();
    auto orig = scene.brushes.first();
    const auto span = orig.high - orig.low;
    const float scale = std::clamp(
        0.82f * std::min(top->width() / std::max(256.f, span.x()), top->height() / std::max(128.f, span.y())),
        0.01f, 2.f);
    QPoint rightGrip(qRound(top->width() * 0.5 + span.x() * scale / 2 + 5), qRound(top->height() * 0.5));
    QTest::mousePress(top, Qt::LeftButton, {}, rightGrip);
    QTest::mouseRelease(top, Qt::LeftButton, {}, rightGrip + QPoint(qRound(32 * scale), 0));
    const auto resized = BrushScene::build(d).brushes.first();
    EXPECT_LT((resized.low - orig.low).length(), 0.02f);
    EXPECT_NEAR(resized.high.x(), orig.high.x() + 32, 0.02f);
    auto* into = editor->findChild<QPushButton*>("brushToEntity");
    ASSERT_TRUE(into->isEnabled());
    into->click();
    EXPECT_EQ(d.firstValue(editor->selectedEntity(), "classname"), "func_wall");
    editor->findChild<QPushButton*>("brushToWorld")->click();
    EXPECT_EQ(editor->selectedEntity(), 0);
    editor->frame();
    auto* mat = editor->findChild<QLineEdit*>("activeMaterial");
    ASSERT_TRUE(mat && mat->isVisible());
    mat->setText("BRICK");
    tool->setCurrentIndex(5);
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    scene = BrushScene::build(d);
    EXPECT_EQ(std::count_if(scene.brushes.first().faces.begin(), scene.brushes.first().faces.end(),
                            [](auto& f) { return f.texture == "BRICK"; }),
              1);
    QTest::mouseClick(camera, Qt::LeftButton, Qt::ShiftModifier, camera->rect().center());
    auto* dlg = editor->findChild<QWidget*>("faceMappingPanel");
    ASSERT_TRUE(dlg && dlg->isVisible());
    auto* shiftX = dlg->findChild<QDoubleSpinBox*>("faceMapping0");
    auto* scaleX = dlg->findChild<QDoubleSpinBox*>("faceMapping2");
    ASSERT_TRUE(shiftX && scaleX);
    shiftX->setValue(24);
    scaleX->setValue(0.5);
    dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
    const auto& faces = d.document().entities().first().brushes.first().faces;
    EXPECT_TRUE(std::any_of(faces.begin(), faces.end(),
                            [](const auto& f) { return f.shift[0] == 24 && f.scale[0] == 0.5; }));
    mat->setText("GRID");
    tool->setCurrentIndex(6);
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(mat->text(), "BRICK");
    mat->setText("{MARK");
    tool->setCurrentIndex(7);
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(d.firstValue(editor->selectedEntity(), "classname"), "infodecal");
    EXPECT_EQ(d.firstValue(editor->selectedEntity(), "texture"), "{MARK");
    auto rev = d.revision();
    tool->setCurrentIndex(8);
    QTest::mouseClick(top, Qt::LeftButton, {}, a);
    QTest::mouseClick(top, Qt::LeftButton, {}, b);
    EXPECT_EQ(rev, d.revision());
    QTest::keyClick(top, Qt::Key_Return);
    ASSERT_EQ(d.revision(), rev + 1);
    auto src = editor->selectedEntity();
    EXPECT_EQ(d.firstValue(src, "target"),
              d.firstValue(d.entityIdAt(d.document().entities().size() - 1), "targetname"));
    EXPECT_EQ(d.firstValue(src, "classname"), "path_corner");
    editor->undo(false);
    EXPECT_EQ(d.rowOfEntity(src), -1);
}
TEST(MapEditor, PerspectivePlacesPointOnlyOnVisibleSurface) {
    Window window;
    window.resize(1240, 800);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    auto* view = editor->findChild<QWidget*>("cameraView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    auto* classes = editor->findChild<QComboBox*>("editorPointClass");
    tool->setCurrentIndex(2);
    classes->setCurrentText("trigger_relay");
    ASSERT_EQ(classes->currentText(), "trigger_relay");
    const auto center = view->rect().center();
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "info_target"}, {"origin", "0 0 0"}}));
    studio->refreshDraft();
    editor->frame();
    const auto before = draft.revision();
    QTest::mouseClick(view, Qt::LeftButton, {}, center);
    EXPECT_EQ(draft.revision(), before);
    ASSERT_TRUE(draft.addBox({-80, -80, -8}, {80, 80, 0}, "GRID"));
    for (bool brushEntity : {false, true}) {
        if (brushEntity) {
            ASSERT_TRUE(draft.convertBrushes({{draft.entityIdAt(0), 0}}, "func_wall"));
            auto* modes = view->findChild<QComboBox*>("viewportModePicker");
            modes->setCurrentIndex(modes->findData(4));
            modes->activated(modes->currentIndex());
        }
        studio->refreshDraft();
        editor->frame();
        const auto original = draft.document().originalBytes();
        const auto revision = draft.revision();
        const auto target = center + QPoint(13, 0);
        QTest::mousePress(view, Qt::LeftButton, {}, target);
        QTest::keyClick(view, Qt::Key_Escape);
        QTest::mouseRelease(view, Qt::LeftButton, {}, target);
        EXPECT_EQ(draft.revision(), revision);
        QTest::mouseClick(view, Qt::LeftButton, {}, target);
        ASSERT_EQ(draft.revision(), revision + 1);
        EXPECT_EQ(draft.firstValue(editor->selectedEntity(), "classname"), "trigger_relay");
        EXPECT_EQ(draft.firstValue(editor->selectedEntity(), "delay"), "0");
        const auto point = BrushScene::build(draft).points.last().position;
        EXPECT_NEAR(point.z(), 0.f, .001f);
        EXPECT_GT(point.length(), 1.f);
        EXPECT_LT(std::abs(point.x()), 80.f);
        EXPECT_LT(std::abs(point.y()), 80.f);
        const int placed = editor->selectedEntity();
        QTest::mouseClick(view, Qt::LeftButton, {}, QPoint(8, view->height() - 8));
        EXPECT_EQ(editor->selectedEntity(), placed);
        EXPECT_EQ(draft.revision(), revision + 1);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(), original);
    }
}
TEST(MapEditor, PerspectivePlacesSpawnFeetAndFgdBoundsOnRaisedFloor) {
    Window window;
    window.resize(1240, 800);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    QTemporaryDir dir;
    QFile fgd(dir.filePath("bounds.fgd"));
    ASSERT_TRUE(fgd.open(QIODevice::WriteOnly));
    fgd.write("@PointClass size(16 16 16) = info_player_start []\n"
              "@PointClass = info_player_deathmatch []\n"
              "@PointClass size(-4 -5 -12, 8 9 30) = fixture []\n");
    fgd.close();
    ASSERT_TRUE(studio->importFgd(fgd.fileName()));
    ASSERT_TRUE(draft.addBox({-96,-96,10}, {96,96,23}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* view = editor->findChild<QWidget*>("cameraView");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(2);
    auto* classes = editor->findChild<QComboBox*>("editorPointClass");
    const auto initial = draft.document().originalBytes();
    for (const auto* type : {"info_player_start", "info_player_deathmatch", "fixture"}) {
        classes->setCurrentText(type);
        ASSERT_EQ(classes->currentText(), type);
        const auto revision = draft.revision();
        QTest::mouseClick(view, Qt::LeftButton, {}, view->rect().center());
        ASSERT_EQ(draft.revision(), revision + 1);
        const auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.points.size(), 1);
        const auto origin = scene.points.first().position;
        if (classes->currentText() == "fixture") {
            EXPECT_FLOAT_EQ(origin.z(), 35.f);
        } else {
            EXPECT_FLOAT_EQ(origin.z(), 59.f);
            EXPECT_FALSE(scene.blocksCamera(origin));
            EXPECT_TRUE(scene.blocksCamera(origin - QVector3D(0,0,1)));
        }
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(), initial);
    }
}
TEST(MapEditor, PlacementHullTouchesEachFaceOfWedge) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge, {-96,-96,-48}, {96,96,48}, 2, 4, "GRID"));
    const auto scene = BrushScene::build(draft);
    const auto half = WalkerHull{}.extents();
    for (const auto& face : scene.brushes.front().faces) {
        QVector3D center;
        for (auto vertex : face.vertices) center += vertex;
        center /= face.vertices.size();
        const auto direction = face.inward;
        EditorCamera camera;
        camera.eye = center - direction * 180;
        camera.yaw = qRadiansToDegrees(std::atan2(direction.y(), direction.x()));
        camera.pitch = qRadiansToDegrees(std::asin(direction.z()));
        const auto hit = pickMapSurface(scene, camera, {301,301}, {150,150}, {}, 0, RenderStyle::Shaded);
        ASSERT_TRUE(hit);
        EXPECT_LT((hit->position - center).length(), .001f);
        EXPECT_LT((hit->normal + direction).length(), .001f);
        const auto origin = hit->placementOrigin(-half, half);
        EXPECT_FALSE(scene.blocksCamera(origin));
        EXPECT_TRUE(scene.blocksCamera(origin + direction));
    }
}
TEST(MapEditor, RemovingMiddlePointKeepsLaterEntityIdentityAndDiff) {
    auto bytes = emptyMap() + "{\"classname\" \"light\" \"origin\" \"0 0 32\"}\n"
                              "{\"classname\" \"info_target\" \"origin\" \"16 0 32\"}\n";
    MapDraft draft(MapDocument::parse(bytes).value());
    const int later = draft.entityIdAt(2);
    const auto key = draft.pairId(later, 1);
    ASSERT_TRUE(draft.removePoint(1));
    EXPECT_FALSE(draft.removePoint(0));
    EXPECT_EQ(draft.rowOfEntity(later), 1);
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set, later, key, "origin", "32 0 32"}}));
    auto diff = draft.changes();
    EXPECT_EQ(diff.size(), 3);
    EXPECT_EQ(diff.first().entityId, later);
    EXPECT_EQ(diff.first().originalEntityRow, 2);
    EXPECT_EQ(diff.first().entityRow, 1);
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), bytes);
}
TEST(MapEditor, UncompiledRoomHasTexturedWallsAndOccludesFartherGeometry) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    MapDraft d(map.value());
    auto scene = BrushScene::build(d);
    EXPECT_EQ(scene.omitted, 0);
    ASSERT_EQ(scene.brushes.size(), 6);
    EXPECT_EQ(scene.points.size(), 2);
    EXPECT_TRUE(scene.blocksCamera({125, 0, 60}));
    EXPECT_FALSE(scene.blocksCamera({0, 0, 60}));
    EditorCamera camera{{0, 0, 60}, 0, 0};
    QImage tex(4, 4, QImage::Format_ARGB32);
    tex.fill(Qt::red);
    QHash<QString, QImage> textures{{"GRID", tex}};
    auto image = renderMap(scene, camera, {180, 120}, textures, -1, -1);
    auto color = image.pixelColor(90, 60);
    EXPECT_GT(color.red(), 80);
    EXPECT_EQ(color.blue(), 0);
    auto pixel = [&](RenderStyle style) {
        return renderMap(scene, camera, {180, 120}, textures, -1, -1, 0, {}, {}, style).pixelColor(90, 60);
    };
    EXPECT_EQ(pixel(RenderStyle::Textured), QColor(Qt::red));
    EXPECT_GT(pixel(RenderStyle::Flat).blue(), 60);
    EXPECT_EQ(pixel(RenderStyle::Wireframe), QColor(28, 34, 41));
    camera.farClip = 8;
    EXPECT_EQ(pixel(RenderStyle::Textured), QColor(28, 34, 41));
    camera.farClip = 0;
    QImage masked(4,4,QImage::Format_ARGB32);
    masked.fill(qRgba(255,0,0,0));
    textures["GRID"] = masked;
    EXPECT_NE(pixel(RenderStyle::Textured), QColor(Qt::red));
    camera.masked = false;
    EXPECT_EQ(pixel(RenderStyle::Textured), QColor(Qt::red));
    camera.masked = true;
    textures["GRID"] = tex;
    std::reverse(scene.brushes.begin(), scene.brushes.end());
    EXPECT_EQ(image, renderMap(scene, camera, {180, 120}, textures, -1, -1));
    ASSERT_TRUE(d.addBox({32, -32, 0}, {64, 32, 100}, "BOX"));
    tex.fill(Qt::blue);
    textures.insert("BOX", tex);
    auto closer = renderMap(BrushScene::build(d), camera, {180, 120}, textures, -1, -1);
    EXPECT_GT(closer.pixelColor(90, 60).blue(), 80);
    EXPECT_EQ(closer.pixelColor(90, 60).red(), 0);
}
QPoint emptyFramePixel(QWidget* view, int u, int v) {
    const float scale = std::clamp(.82f * std::min(view->width() / 256.f, view->height() / 128.f), .01f, 2.f);
    return QPoint(qRound(view->width() * .5 + u * scale), qRound(view->height() * .5 - v * scale));
}
void dragPreview(QWidget* view, QPoint from, QPoint to) {
    QTest::mousePress(view, Qt::LeftButton, {}, from);
    QTest::mouseMove(view, to);
    QTest::mouseRelease(view, Qt::LeftButton, {}, to);
}
static std::optional<ObjectDistance> measureObjects(const BrushScene& scene, DistanceKey a, DistanceKey b) {
    QWidget owner;
    DistanceTool ruler(&owner);
    ruler.pick(scene, a);
    ruler.pick(scene, b);
    return ruler.measurement();
}

TEST(ObjectDistance, BoxesMeasureBoundaryClearanceInThreeDimensions) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addBox({-64,-16,-16},{0,16,16},"GRID"));
    ASSERT_TRUE(draft.addBox({0,-16,-16},{64,16,16},"GRID"));
    ASSERT_TRUE(draft.addBox({3,20,28},{19,36,44},"GRID"));
    const auto scene = BrushScene::build(draft);
    const int owner = draft.entityIdAt(0);
    const auto touching = measureObjects(scene,{owner,0},{owner,1});
    ASSERT_TRUE(touching);
    EXPECT_EQ(touching->from, touching->to);
    EXPECT_EQ(touching->from.x(), 0);
    const auto diagonal = measureObjects(scene,{owner,0},{owner,2});
    ASSERT_TRUE(diagonal);
    EXPECT_FLOAT_EQ(diagonal->from.distanceToPoint(diagonal->to),13);
    EXPECT_FALSE(measureObjects(scene,{owner,1},{owner,1}));
    EXPECT_FALSE(measureObjects(scene,{owner,0},{owner,5}));
}

TEST(ObjectDistance, SlopingFacesUseRealGeometryEvenWhenBoundsIntersect) {
    BrushScene scene;
    // Right triangular prism with its diagonal at x+y=10.
    SceneBrush prism{};
    prism.entity = 1;
    prism.low = {0,0,-5};
    prism.high = {10,10,5};
    BrushSurface bottom{}, top{};
    bottom.vertices = {{0,0,-5},{10,0,-5},{0,10,-5}};
    top.vertices = {{0,0,5},{10,0,5},{0,10,5}};
    prism.faces = {bottom,top};
    scene.brushes << prism;
    // Keep the near corner at (8,8), outside the prism, for the current marker size.
    constexpr float center = 8.f + pointCubeHalfSize;
    scene.points << ScenePoint{2,{center,center,0},"light"} << ScenePoint{3,{1,2,0},"light"};
    const auto gap = measureObjects(scene,{1,0},{2,-1});
    ASSERT_TRUE(gap);
    EXPECT_NEAR(gap->from.x(),5,1e-5);
    EXPECT_NEAR(gap->from.y(),5,1e-5);
    EXPECT_NEAR(gap->from.distanceToPoint(gap->to),std::sqrt(18.),1e-5);
    const auto inside = measureObjects(scene,{3,-1},{1,0});
    ASSERT_TRUE(inside);
    EXPECT_EQ(inside->from,inside->to);
    auto& second = scene.brushes.emplaceBack(prism);
    second.entity = 4;
    for (auto& face : second.faces)
        for (auto& vertex : face.vertices)
            vertex = {10-vertex.x()+2,10-vertex.y()+2,vertex.z()};
    second.low += QVector3D(2,2,0);
    second.high += QVector3D(2,2,0);
    const auto between = measureObjects(scene,{4,0},{1,0});
    ASSERT_TRUE(between);
    EXPECT_NEAR(between->from.distanceToPoint(between->to),std::sqrt(8.),1e-5);
}

TEST(ObjectDistance, AsymmetricEntityBoundsAndPerspectiveEdgeSnapping) {
    const auto fgd = FgdCatalog::parse(R"(@PointClass size(-8 -6 -4, 16 6 8) = probe [ ])");
    ASSERT_TRUE(fgd);
    BrushScene scene;
    scene.points << ScenePoint{1,{0,0,0},"probe"} << ScenePoint{2,{48,0,0},"probe"};
    MapModels models;
    QWidget owner;
    DistanceTool ruler(&owner);
    ruler.begin(scene,{},fgd.value(),models);
    ruler.pick(scene, {1,-1});
    ruler.pick(scene, {2,-1});
    const auto result = ruler.measurement();
    ASSERT_TRUE(result);
    EXPECT_EQ(result->from.x(),16);
    EXPECT_EQ(result->to.x(),40);
    EXPECT_FLOAT_EQ(result->from.distanceToPoint(result->to),24);
    // A sloping edge at depths 10 and 30 projects to x=0 and x=100.
    SceneBrush solid{};
    solid.entity = 3;
    BrushSurface face{};
    face.vertices = {{0,0,10},{30,0,30},{0,20,10}};
    solid.faces << face;
    scene.brushes << solid;
    const auto snap = [&](QPointF p) {
        const QVector3D eye{};
        return ruler.snap(scene,{3,0},p,[](QVector3D v) { return QPointF(100*v.x()/v.z(),100*v.y()/v.z()); },
                          [](QVector3D v) { return v.z(); },&eye);
    };
    const auto corner = snap({2,1}), edge = snap({50,1});
    ASSERT_TRUE(corner && edge);
    EXPECT_EQ(*corner,QVector3D(0,0,10));
    EXPECT_EQ(*edge,QVector3D(7.5,0,15));
    EXPECT_FALSE(snap({35,35}));
}

TEST(MapEditor, MeasureDistancePicksTwoObjectsWithoutMovingOrEditingThem) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-96,-32,-16},{-64,0,16},"GRID"));
    ASSERT_TRUE(draft.addBox({64,0,-16},{96,32,16},"GRID"));
    const auto first = draft.createPoint(draft.revision(),{{"classname","light"},{"origin","-32 24 0"}});
    ASSERT_TRUE(first);
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","32 -24 0"}}));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* action = editor->findChild<QAction*>("measureDistance");
    auto* readout = editor->findChild<QLabel*>("distanceReadout");
    ASSERT_TRUE(top && action && readout && action->isEnabled());
    const auto before = draft.document().originalBytes();
    const auto revision = draft.revision();
    auto click = [&](int x, int y, Qt::KeyboardModifiers mods = {}) {
        QTest::mouseClick(top,Qt::LeftButton,mods,emptyFramePixel(top,x,y));
        QApplication::processEvents();
    };
    action->trigger();
    ASSERT_TRUE(action->isChecked());
    click(-80,-16);
    click(80,16);
    EXPECT_TRUE(readout->text().contains("最短间距 128 单位")) << readout->text().toStdString();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    EditorCamera view;
    view.pitch = -25;
    view.yaw = 45;
    view.eye = -view.forward() * (QVector3D(192,64,32).length()*1.35f);
    for (const auto pos : {QVector3D(-80,-32,0),QVector3D(80,0,0)}) {
        const auto projected = projectSegment(pos,pos,view,camera->size());
        ASSERT_TRUE(projected);
        QTest::mouseClick(camera,Qt::LeftButton,{},projected->p1().toPoint());
        if (pos.x() < 0) EXPECT_TRUE(readout->text().contains("第二个对象"));
    }
    EXPECT_TRUE(readout->text().contains("最短间距 128 单位")) << readout->text().toStdString();
    for (const auto pos : {QVector3D(-96,-32,16),QVector3D(96,32,16)}) {
        const auto projected = projectSegment(pos,pos,view,camera->size());
        ASSERT_TRUE(projected);
        QTest::mouseClick(camera,Qt::LeftButton,{},projected->p1().toPoint());
    }
    EXPECT_TRUE(readout->text().contains("边角距离 202.386 单位")) << readout->text().toStdString();
    click(-32,24);
    click(32,-24);
    EXPECT_TRUE(readout->text().contains("最短间距 66.03 单位")) << readout->text().toStdString();
    EXPECT_TRUE(readout->text().contains("X 54  Y 38  Z 0"));
    EXPECT_FALSE(readout->text().contains("中心"));
    click(-37,29);
    click(37,-29);
    EXPECT_TRUE(readout->text().contains("边角距离 94.021 单位")) << readout->text().toStdString();
    EXPECT_TRUE(readout->text().contains("X 74  Y 58  Z 0"));
    click(-80,-16);
    click(-32,24);
    EXPECT_TRUE(readout->text().contains("最短间距 33.015 单位")) << readout->text().toStdString();
    const auto screenshots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!screenshots.isEmpty()) EXPECT_TRUE(w.grab().save(QDir(screenshots).filePath("distance.png")));
    click(-96,-16);
    click(-64,-16);
    EXPECT_TRUE(readout->text().contains("边角距离 32 单位")) << readout->text().toStdString();
    click(-96,-32);
    click(-64,-32);
    EXPECT_TRUE(readout->text().contains("边角距离 32 单位")) << readout->text().toStdString();
    click(-96,-32);
    click(96,32);
    EXPECT_TRUE(readout->text().contains("边角距离 202.386 单位")) << readout->text().toStdString();
    EXPECT_TRUE(readout->text().contains("X 192  Y 64  Z 0"));
    if (!screenshots.isEmpty()) EXPECT_TRUE(w.grab().save(QDir(screenshots).filePath("distance-corners.png")));
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_FALSE(action->isChecked());
    EXPECT_FALSE(readout->isVisible());
    click(-80,-16);
    click(80,16,Qt::ControlModifier);
    top->setFocus();
    QTest::keyClick(top,Qt::Key_D,Qt::ControlModifier | Qt::ShiftModifier);
    EXPECT_TRUE(action->isChecked());
    EXPECT_TRUE(readout->text().contains("最短间距 128 单位"));
    click(-116,48);
    EXPECT_FALSE(readout->text().contains("128 单位"));
    studio->refreshDraft();
    EXPECT_EQ(draft.revision(),revision);
    EXPECT_EQ(draft.document().originalBytes(),before);
}
TEST(MapEditor, PreparedBrushesRequireTheSameDocumentAndRevision) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    auto saved = draft.forkForBrushEdit();
    ASSERT_TRUE(saved->addBox({0,0,0}, {16,16,16}, "GRID"));
    EXPECT_FALSE(draft.canUndo());
    MapDraft other(draft.document());
    EXPECT_FALSE(other.commitBrushEdit(0, *saved));
    ASSERT_TRUE(draft.createPoint(0, {{"classname","info_target"}}));
    EXPECT_FALSE(draft.commitBrushEdit(0, *saved));
    EXPECT_TRUE(draft.document().entities().first().brushes.isEmpty());
}

TEST(MapEditor, CancelPendingEntityConversionKeepsOriginalBrushes) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft->addBox({0,0,0}, {16,16,16}, "GRID"));
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->locateEntity(draft->entityIdAt(0), false);
    auto* bind = window.findChild<QAction*>("bindBrushSelection");
    ASSERT_TRUE(bind && bind->isEnabled());
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    // Hold the worker so even fast machines exercise the actual progress dialog.
    QSemaphore started, release;
    auto* pool = QThreadPool::globalInstance();
    const int previous = pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    pool->start([&] { started.release(); release.acquire(); });
    const auto cleanup = qScopeGuard([&] {
        release.release();
        pool->waitForDone();
        pool->setMaxThreadCount(previous);
    });
    ASSERT_TRUE(started.tryAcquire(1, 5000));
    bool cancelled = false;
    QTimer modal;
    QObject::connect(&modal, &QTimer::timeout, &window, [&] {
        auto* progress = window.findChild<QProgressDialog*>("brushEditProgress");
        if (!progress || !progress->isVisible()) return;
        if (auto* cancel = progress->findChild<QPushButton*>()) {
            cancelled = true;
            cancel->click();
        }
    });
    modal.start(10);
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &window, [&] { release.release(); });
    deadline.start(5000);
    bind->trigger();
    EXPECT_TRUE(cancelled);
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST(MapEditor, LargeSceneKeepsSourceIndicesAcrossOmittedBrushes) {
    MapDraft one(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(one.addBox({-32,-32,-16}, {32,32,16}, "GRID"));
    const auto box = one.document().view(one.document().entities().first().brushes.first().span).toByteArray();
    const auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n" +
        (box + '\n').repeated(512) + "{\n( 0 0 0 ) ( 0 1 0 ) ( 0 0 1 ) GRID 0 0 0 1 1\n}\n" +
        (box + '\n').repeated(512) + "}\n");
    ASSERT_TRUE(doc);
    const auto scene = BrushScene::build(MapDraft(doc.value()));
    EXPECT_EQ(scene.omitted, 1);
    ASSERT_EQ(scene.brushes.size(), 1024);
    for (int i = 0; i < scene.brushes.size(); ++i) {
        const auto& b = scene.brushes.at(i);
        ASSERT_EQ(b.index, i + (i >= 512));
        ASSERT_EQ(b.faces.size(), 6);
        EXPECT_EQ(b.faces.first().texture, "GRID");
    }
}
TEST(MapEditor, LargeBrushGenerationAndConversionDispatchUiEventsBeforeCommit) {
    QTemporaryDir dir;
    MapDraft one(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(one.addBox({-32,-32,-16}, {32,32,16}, "GRID"));
    const auto brush = one.document().view(one.document().entities().first().brushes.first().span).toByteArray();
    constexpr int count = 8000;
    const auto path = dir.filePath("many.map");
    ASSERT_TRUE(writeFile(path, "{\n\"classname\" \"worldspawn\"\n" + (brush + '\n').repeated(count) + "}\n"));
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio->openMap(path));
    window.resize(1000, 720);
    window.show();
    QApplication::processEvents();
    auto* draft = studio->activeDraft();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    tool->setCurrentIndex(1);
    dragPreview(top, top->rect().center()+QPoint(25,25), top->rect().center()+QPoint(95,85));
    auto measure = [&](const char* name, auto perform) {
        const auto revision = draft->revision();
        int ticks = 0;
        bool sawProgress = false;
        QElapsedTimer elapsed;
        elapsed.start();
        QTimer timer;
        timer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer, &QTimer::timeout, &window, [&] {
            if (draft->revision() == revision) ++ticks;
            auto* progress = window.findChild<QWidget*>("brushEditProgress");
            if (progress && progress->isVisible()) sawProgress = true;
        });
        timer.start(5);
        perform();
        RecordProperty(std::string(name) + "_ms", int(elapsed.elapsed()));
        RecordProperty(std::string(name) + "_ui_ticks", ticks);
        RecordProperty(std::string(name) + "_progress_visible", int(sawProgress));
        EXPECT_GT(ticks, 0);
        EXPECT_EQ(draft->revision(), revision + 1);
    };
    measure("generate", [&] { QTest::keyClick(top, Qt::Key_Return); });
    ASSERT_EQ(draft->document().entities().first().brushes.size(), count + 1);
    tool->setCurrentIndex(0);
    editor->locateEntity(draft->entityIdAt(0), false);
    auto* bind = window.findChild<QAction*>("bindBrushSelection");
    ASSERT_TRUE(bind && bind->isEnabled());
    const auto before = draft->document().originalBytes();
    measure("convert", [&] { bind->trigger(); });
    ASSERT_EQ(draft->document().entities().last().brushes.size(), count + 1);
    ASSERT_TRUE(draft->undo());
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST(MapEditor, StrokeExtensionProjectionKeepsVisibleFacesAndClipsBothEnds) {
    EditorCamera camera{{0,0,0},0,0};
    camera.focalRatio=.5f;
    camera.farClip=8;
    auto project=[&](float a,float b) {
        return projectPolygon({{a,1,1},{b,1,1},{b,1,-1},{a,1,-1}},camera,{160,120});
    };
    const QPolygonF visible{{0,-20},{70,50},{70,70},{0,140}};
    EXPECT_EQ(project(1,8),visible);
    EXPECT_EQ(project(0,9),visible);
    EXPECT_TRUE(project(-2,0).isEmpty());
    EXPECT_TRUE(project(9,12).isEmpty());
    camera.farClip=0;
    EXPECT_EQ(project(1,16).at(1),QPointF(75,55));
}

TEST(MapEditor, StrokeExtensionDragMatchesFinalBoundsAndRejectsFoldbacks) {
    for (bool terrain : {false,true}) {
        SCOPED_TRACE(terrain);
        MapDraft draft(MapDocument::parse(emptyMap()).value());
        if (terrain) {
            ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-256,-48,-16},{0,48,128},
                                           2,16,"STONE",false,false,1.,37));
        } else {
            ASSERT_TRUE(draft.addBox({-256,-48,-16},{0,48,128},"STONE"));
        }
        const auto original=draft.document().originalBytes();
        const auto scene=BrushScene::build(draft);
        BrushKeys keys;
        for (const auto& brush : scene.brushes) keys.insert({brush.entity,brush.index});
        const QList<QPointF> path{{0,0},{80,0},{200,64},{320,75}};
        const auto preview=previewStrokeDrag(draft,scene,keys,path,8);
        const auto finalMesh=extendAlongStroke(draft,scene,keys,path,8);
        ASSERT_TRUE(preview && finalMesh);
        ASSERT_FALSE(preview.value().edges.isEmpty());
        auto bounds=[](const QList<QList<QVector3D>>& faces) {
            std::array<QVector3D,2> box{QVector3D(32768,32768,32768),QVector3D(-32768,-32768,-32768)};
            for (const auto& face : faces) for (const auto& v : face) for (int axis=0;axis<3;++axis) {
                box[0][axis]=std::min(box[0][axis],v[axis]);
                box[1][axis]=std::max(box[1][axis],v[axis]);
            }
            return box;
        };
        const auto during=bounds(preview.value().faces), after=bounds(finalMesh.value().faces);
        for (int end : {0,1}) EXPECT_LT((during[end]-after[end]).length(),.02f);
        EXPECT_FALSE(previewStrokeDrag(draft,scene,keys,{{0,0},{80,0},{0,0}},8));
        EXPECT_FALSE(previewStrokeDrag(draft,scene,keys,{{-128,0},{80,0}},8));
        EXPECT_EQ(draft.document().originalBytes(),original);
    }
}

TEST(MapEditor, StrokeExtensionReusesOnlyUnchangedSectionsAcrossBends) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-128,-16,0},{0,16,48},2,16,"STONE",false,false,1.,37));
    const auto scene=BrushScene::build(draft);
    BrushKeys keys;
    for (const auto& brush : scene.brushes) keys.insert({brush.entity,brush.index});
    StrokeDragCache cache;
    QList<QPointF> path{{0,0},{60,0},{140,24},{220,24},{320,16}};
    auto compare=[&](bool expectReuse) {
        const auto cached=previewStrokeDrag(draft,scene,keys,path,8,&cache);
        const auto fresh=previewStrokeDrag(draft,scene,keys,path,8);
        ASSERT_TRUE(cached && fresh);
        EXPECT_EQ(cached.value().faces,fresh.value().faces);
        EXPECT_EQ(cached.value().edges,fresh.value().edges);
        EXPECT_EQ(cached.value().reusedSections>0,expectReuse);
        EXPECT_LT(cached.value().reusedSections,cached.value().sections);
    };
    compare(false);
    path.last()={350,40};
    compare(true);
    // An earlier turn changes the cumulative sampling distance down the straight.
    path[1]={64,10};
    compare(false);
    EXPECT_FALSE(previewStrokeDrag(draft,scene,keys,{{0,0},{80,0},{0,0}},8,&cache));
    path.last()={330,16};
    compare(true);
    const auto same=previewStrokeDrag(draft,scene,keys,path,8,&cache);
    ASSERT_TRUE(same);
    EXPECT_EQ(same.value().reusedSections,same.value().sections);
}

TEST(MapEditor, StrokeExtensionKeepsTheSelectedBrushEntityAndLeftEnd) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addBox({-40,-8,7},{40,8,31},"BRICK"));
    const auto converted=gams::fixtures::bindBrush(draft, draft.entityIdAt(0),0,"func_wall");
    ASSERT_TRUE(converted);
    const auto [id,index]=converted.value();
    const auto scene=BrushScene::build(draft);
    const auto result=extendAlongStroke(draft,scene,{{id,index}},{{-40,0},{-72,0},{-120,24}},4);
    ASSERT_TRUE(result) << result.error().message.toStdString();
    const auto& ext=result.value();
    ASSERT_EQ(ext.count,2);
    ASSERT_TRUE(draft.appendStrokeExtension(ext.document,ext.revision,ext.owner,ext.bytes,ext.count));
    EXPECT_TRUE(draft.document().entities().first().brushes.isEmpty());
    const auto updated=BrushScene::build(draft);
    ASSERT_EQ(updated.brushes.size(),3);
    for (const auto& brush : updated.brushes) {
        EXPECT_EQ(brush.entity,id);
        EXPECT_NEAR(brush.low.z(),7,.01);
        EXPECT_NEAR(brush.high.z(),31,.01);
    }
}

TEST(MapEditor, StrokeExtensionJoinsAllMountainCapsAndUndoesAsOneEdit) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-256,-48,-16},{0,48,128},2,16,"STONE",false,false,1.,37));
    const auto original=draft.document().originalBytes();
    const auto scene=BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),128);
    BrushKeys keys;
    for (const auto& brush : scene.brushes) keys.insert({brush.entity,brush.index});
    const auto extension=extendAlongStroke(draft,scene,keys,{{0,0},{80,0},{200,64},{320,75}},8);
    ASSERT_TRUE(extension) << extension.error().message.toStdString();
    auto& ext=extension.value();
    EXPECT_FALSE(extendAlongStroke(draft,scene,keys,{{-128,0},{50,0}},8));
    EXPECT_FALSE(extendAlongStroke(draft,scene,keys,{{0,0},{160,0},{0,0}},8));
    EXPECT_EQ(draft.document().originalBytes(),original);
    ASSERT_TRUE(draft.appendStrokeExtension(ext.document,ext.revision,ext.owner,ext.bytes,ext.count));
    EXPECT_FALSE(draft.appendStrokeExtension(ext.document,ext.revision,ext.owner,ext.bytes,ext.count));
    const auto built=BrushScene::build(draft);
    ASSERT_EQ(built.brushes.size(),128+ext.count);
    QList<QVector3D> seam;
    float peak=-16;
    for (const auto& piece : built.brushes.sliced(128)) {
        EXPECT_NEAR(piece.low.z(),-16,.02);
        peak=std::max(peak,piece.high.z());
        for (const auto& face : piece.faces) {
            EXPECT_EQ(face.texture,"STONE");
            for (auto p : face.vertices) if (std::abs(p.x())<.02) seam.append(p);
        }
    }
    EXPECT_GT(peak,100);
    BrushKeys generated;
    for (int i=128;i<built.brushes.size();++i) generated.insert({ext.owner,i});
    const auto next=extendAlongStroke(draft,built,generated,{{320,75},{400,96}},8);
    ASSERT_TRUE(next) << next.error().message.toStdString();
    for (const auto& brush : scene.brushes) for (const auto& face : brush.faces) for (auto p : face.vertices)
        if (std::abs(p.x())<.02) EXPECT_TRUE(std::any_of(seam.begin(),seam.end(),[&](auto q){return (p-q).length()<.02;}));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, StrokeExtensionAutoSplitsAt2048AndChecksAcrossTheJoin) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    const int owner=draft.entityIdAt(0);
    BrushKeys keys;
    for (int i=0;i<8;++i) {
        const double y=8.*i-32;
        ASSERT_TRUE(draft.addBox({-32,y,0},{0,y+8,32},"STONE"));
        keys.insert({owner,i});
    }
    const auto initial=BrushScene::build(draft);
    const auto& faces=initial.brushes.first().faces;
    for (int i=0;i<faces.size();++i)
        if (faces[i].inward.x()<-.999f) ASSERT_TRUE(draft.paintFace(owner,0,i,"SOLIDHINT"));
    const auto before=draft.document().originalBytes();
    const auto scene=BrushScene::build(draft);
    QList<QPointF> path;
    for (int i=0;i<=256;++i) path.append({i*16.,0});
    const auto exact=extendAlongStroke(draft,scene,keys,path,8,true);
    ASSERT_TRUE(exact) << exact.error().message.toStdString();
    ASSERT_EQ(exact.value().count,2048);
    EXPECT_EQ(exact.value().batchCounts,QList<int>{2048});
    EXPECT_EQ(exact.value().bytes.count(" SOLIDHINT "),255);
    path.append({4112,0});
    const auto drag=previewStrokeDrag(draft,scene,keys,path,8);
    EXPECT_TRUE(drag);
    const auto next=extendAlongStroke(draft,scene,keys,path,8,true);
    ASSERT_TRUE(next) << next.error().message.toStdString();
    const auto& ext=next.value();
    EXPECT_EQ(ext.count,2056);
    EXPECT_EQ(ext.batchCounts,(QList<int>{2048,8}));
    EXPECT_EQ(ext.bytes.count(" SOLIDHINT "),256);
    EXPECT_EQ(draft.document().originalBytes(),before);
    ASSERT_TRUE(draft.appendStrokeExtension(ext.document,ext.revision,owner,ext.bytes,ext.count));
    const auto built=BrushScene::build(draft);
    ASSERT_EQ(built.brushes.size(),2064);
    EXPECT_EQ(built.omitted,0);
    int joined=0;
    for (const auto& b : built.brushes) {
        if (b.low.x()==4096 && b.high.x()==4112) ++joined;
        for (const auto& face : b.faces)
            if (face.inward.x()<-.999f && b.high.x()==4112) EXPECT_EQ(face.texture,"STONE");
    }
    EXPECT_EQ(joined,8);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),before);
    EXPECT_FALSE(draft.appendStrokeExtension(ext.document,ext.revision,owner,ext.bytes,ext.count));
    path.append({4200,0});
    path.append({4200,200});
    path.append({3000,200});
    path.append({3000,-200});
    EXPECT_FALSE(previewStrokeDrag(draft,scene,keys,path,8));
    EXPECT_FALSE(extendAlongStroke(draft,scene,keys,path,8));
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(MapEditor, StrokeExtensionAutoSplitsAfterTerrainRoofSubdivision) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-48,-16,0},{0,16,48},2,16,"STONE",false,false,1.,37));
    const auto before=draft.document().originalBytes();
    const auto scene=BrushScene::build(draft);
    BrushKeys keys;
    for (const auto& b : scene.brushes) keys.insert({b.entity,b.index});
    const QList<QPointF> path{{0,0},{110,0},{110,160},{280,160},{280,-160},{110,-160},{110,-80},{200,-80}};
    const auto preview=previewStrokeDrag(draft,scene,keys,path,8);
    ASSERT_TRUE(preview);
    EXPECT_LT(preview.value().sections,2048);
    const auto next=extendAlongStroke(draft,scene,keys,path,8);
    ASSERT_TRUE(next) << next.error().message.toStdString();
    const auto& ext=next.value();
    ASSERT_GT(ext.count,2048);
    ASSERT_GE(ext.batchCounts.size(),2);
    int total=0;
    for (const int batch : ext.batchCounts) {
        EXPECT_GT(batch,0);
        EXPECT_LE(batch,2048);
        total+=batch;
    }
    EXPECT_EQ(total,ext.count);
    EXPECT_EQ(ext.bytes.count("// GAMS-EXTENDED-TERRAIN"),ext.count);
    ASSERT_TRUE(draft.appendStrokeExtension(ext.document,ext.revision,ext.owner,ext.bytes,ext.count));
    const auto built=BrushScene::build(draft);
    EXPECT_EQ(built.omitted,0);
    EXPECT_EQ(built.brushes.size(),128+ext.count);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(MapEditor, StrokeExtensionLargeDragKeepsBendsWithoutDrawingEverySlice) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-48,-16,0},{0,16,48},2,16,"STONE",false,false,1.,37));
    const auto scene=BrushScene::build(draft);
    BrushKeys keys;
    for (const auto& b : scene.brushes) keys.insert({b.entity,b.index});
    QList<QPointF> path;
    for (int i=0;i<=36;++i) path.append({i*192.,i%2 ? 48. : 0.});
    StrokeDragCache cache;
    const auto preview=previewStrokeDrag(draft,scene,keys,path,8,&cache);
    ASSERT_TRUE(preview);
    const auto& mesh=preview.value();
    ASSERT_GT(mesh.sections,8000);
    EXPECT_LT(mesh.faces.size(),mesh.sections);
    EXPECT_LT(mesh.edges.size(),mesh.sections);
    RecordProperty("full_sections",mesh.sections);
    RecordProperty("preview_faces",int(mesh.faces.size()));
    const auto focused=previewStrokeDrag(draft,scene,keys,path,8,&cache,18);
    ASSERT_TRUE(focused);
    EXPECT_EQ(focused.value().sections,mesh.sections);
    EXPECT_GT(focused.value().faces.size(),mesh.faces.size());
    EXPECT_GT(focused.value().reusedSections,0);
    EXPECT_LT(focused.value().faces.size(),mesh.sections);
    float highest=0;
    for (const auto& face : mesh.faces) for (const auto v : face) highest=std::max(highest,v.z());
    EXPECT_GT(highest,32);
    // The two adjacent tangents at every interior handle have opposite Y components.
    // Its miter therefore spans the full width at that exact X.
    for (int i=1;i<path.size()-1;++i) {
        const auto point=path[i];
        double low=32768,high=-32768;
        for (const auto& face : mesh.faces) for (const auto& v : face) {
            if (std::abs(v.x()-point.x())>.01) continue;
            low=std::min(low,double(v.y()));
            high=std::max(high,double(v.y()));
        }
        EXPECT_LT(low,point.y()-15);
        EXPECT_GT(high,point.y()+15);
    }
    path[1].ry()+=16;
    const auto changed=previewStrokeDrag(draft,scene,keys,path,8,&cache);
    const auto fresh=previewStrokeDrag(draft,scene,keys,path,8);
    ASSERT_TRUE(changed && fresh);
    EXPECT_EQ(changed.value().faces,fresh.value().faces);
    EXPECT_EQ(changed.value().edges,fresh.value().edges);
    auto crossing=path;
    crossing.append({7104,0});
    crossing.append({7104,240});
    crossing.append({3000,240});
    crossing.append({3000,-240});
    const auto crossed=previewStrokeDrag(draft,scene,keys,crossing,8,&cache,36);
    ASSERT_FALSE(crossed);
    EXPECT_EQ(crossed.error().message,uiText("笔画与前面的山段相交，请拉开路径。"));
    path[30]=path[28];
    EXPECT_FALSE(previewStrokeDrag(draft,scene,keys,path,8,&cache));
}

TEST(MapEditor, StrokeExtensionAutoSplitsLongMountainAndCancelsWithoutPartialEdits) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-48,-16,0},{0,16,48},2,16,"STONE",false,false,1.,37));
    const auto before=draft.document().originalBytes();
    const auto scene=BrushScene::build(draft);
    BrushKeys keys;
    for (const auto& b : scene.brushes) keys.insert({b.entity,b.index});
    QList<QPointF> path;
    for (int i=0;i<=20;++i) path.append({192.*i,0});
    const auto drag=previewStrokeDrag(draft,scene,keys,path,8);
    ASSERT_TRUE(drag);
    EXPECT_GT(drag.value().sections,4096);
    int polls=0;
    const auto cancelled=extendAlongStroke(draft,scene,keys,path,8,false,{},[&]{return ++polls>900;});
    EXPECT_FALSE(cancelled);
    EXPECT_EQ(draft.document().originalBytes(),before);
    const auto next=extendAlongStroke(draft,scene,keys,path,8);
    ASSERT_TRUE(next) << next.error().message.toStdString();
    const auto& ext=next.value();
    ASSERT_GE(ext.batchCounts.size(),3);
    ASSERT_TRUE(draft.appendStrokeExtension(ext.document,ext.revision,ext.owner,ext.bytes,ext.count));
    const auto after=draft.document().originalBytes();
    const auto built=BrushScene::build(draft);
    ASSERT_EQ(built.brushes.size(),128+ext.count);
    int first=128;
    float start=0;
    for (const int count : ext.batchCounts) {
        ASSERT_GT(count,0);
        ASSERT_LE(count,2048);
        float low=32768, high=-32768;
        for (int i=first;i<first+count;++i) {
            low=std::min(low,built.brushes[i].low.x());
            high=std::max(high,built.brushes[i].high.x());
        }
        EXPECT_NEAR(low,start,.02);
        start=high;
        first+=count;
    }
    EXPECT_EQ(first,built.brushes.size());
    EXPECT_NEAR(start,3840,.02);
    RecordProperty("generated",ext.count);
    RecordProperty("batches",int(ext.batchCounts.size()));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),before);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.document().originalBytes(),after);
}

TEST(MapEditor, StrokeExtensionKeepsSolidHintOnlyOnNewFullyBuriedFaces) {
    enum class Contact { Partial, Flat, Fold };
    for (const bool supported : {false,true}) for (const auto contact : {Contact::Partial,Contact::Flat,Contact::Fold}) {
        SCOPED_TRACE(testing::Message() << supported << '/' << int(contact));
        MapDraft draft(MapDocument::parse(emptyMap()).value());
        const auto id = draft.entityIdAt(0);
        ASSERT_TRUE(draft.addBox({-64,0,0},{0,16,32},"STONE"));
        ASSERT_TRUE(draft.addBox({-64,-16,0},{0,0,contact == Contact::Partial ? 16. : 32.},"BRICK"));
        if (contact == Contact::Fold) {
            const auto scene = BrushScene::build(draft);
            QList<QVector3D> handles;
            for (const auto corner : brushCorners(scene.brushes.last()))
                if (corner.y() < -15 && corner.z() > 31) handles.append(corner);
            ASSERT_EQ(handles.size(),2);
            auto fold = BrushReshape::dragSelection(draft,scene,{{id,1}},handles,{0,0,8});
            ASSERT_TRUE(fold);
            ASSERT_TRUE(fold.value().commit(draft));
        }
        const auto original = BrushScene::build(draft);
        QList<SurfaceEdit> marked;
        for (int face = 0; face < original.brushes.first().faces.size(); ++face) {
            const auto normal = original.brushes.first().faces[face].inward;
            if (normal.y() > .999f || normal.x() < -.999f)
                marked.append({{id,0,face},"solidHint",{}});
        }
        ASSERT_EQ(marked.size(),2);
        ASSERT_TRUE(draft.paintFaces(draft.revision(),marked));
        const auto before = draft.document().originalBytes();
        const auto next = extendAlongStroke(draft,BrushScene::build(draft),{{id,0},{id,1}},
                                            {{0,0},{64,0},{128,0}},8,supported);
        ASSERT_TRUE(next) << next.error().message.toStdString();
        const auto& run = next.value();
        ASSERT_EQ(run.count,4);
        EXPECT_EQ(run.bytes.count(" SOLIDHINT "),supported ? (contact == Contact::Flat ? 3 : 1) : 0);
        ASSERT_TRUE(draft.appendStrokeExtension(run.document,run.revision,run.owner,run.bytes,run.count));
        const auto extended = BrushScene::build(draft);
        ASSERT_EQ(extended.omitted,0);
        for (const auto& brush : extended.brushes.sliced(2)) for (const auto& face : brush.faces) {
            if (face.texture == "SOLIDHINT") {
                EXPECT_TRUE(std::any_of(extended.brushes.cbegin(),extended.brushes.cend(),[&](const auto& other) {
                    return brush.index != other.index && jointCoversFace(face,other);
                }));
            } else {
                EXPECT_TRUE(face.texture == "STONE" || face.texture == "BRICK");
            }
            if (face.inward.x() < -.999f && std::abs(face.distance + 128) < .01f)
                EXPECT_EQ(face.texture,brush.low.y() >= 0 ? "STONE" : "BRICK");
        }
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(),before);
    }
}

TEST(MapEditor, StrokeExtensionCanUseActiveTextureWhenAllSourceFacesUseSolidHint) {
    for (const bool valve : {false,true}) {
        const auto bytes = valve ? QByteArray("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n") : emptyMap();
        MapDraft draft(MapDocument::parse(bytes).value());
        ASSERT_TRUE(draft.addBox({-64,-16,0},{0,16,32},"SOLIDHINT"));
        const auto scene = BrushScene::build(draft);
        const BrushKeys keys{{draft.entityIdAt(0),0}};
        const QList<QPointF> path{{0,0},{64,0}};
        EXPECT_FALSE(extendAlongStroke(draft,scene,keys,path,8,false,"NULL"));
        const auto next = extendAlongStroke(draft,scene,keys,path,8,false,"STONE");
        ASSERT_TRUE(next) << next.error().message.toStdString();
        EXPECT_EQ(next.value().bytes.count(" STONE "),6);
        EXPECT_FALSE(next.value().bytes.contains(" SOLIDHINT "));
    }
}

TEST(MapEditor, StrokeExtensionSplitsFoldedTerrainRoofWithoutMovingItsPlanes) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addBox({-64,-24,0},{0,24,64},"STONE"));
    const auto scene = BrushScene::build(draft);
    const auto& document = draft.document();
    const auto& brush = document.entities().first().brushes.first();
    const QList<QVector3D> vertices{{0,-24,0},{0,24,0},{96,-24,0},{96,24,0},
                                    {0,-24,44},{0,24,80},{96,-24,32},{96,24,52}};
    const auto whole = curveSector(scene.brushes.first(),document,brush,vertices,{},{},1,0);
    ASSERT_TRUE(whole);
    StrokeSectorMaterials terrain{"STONE",true};
    const auto split = curveSector(scene.brushes.first(),document,brush,vertices,{},{},1,0,&terrain);
    ASSERT_TRUE(split);
    const QByteArray world = "{\n\"classname\" \"worldspawn\"\n";
    const auto original = MapDocument::parse(world+whole.value()+"}\n");
    const auto replacement = MapDocument::parse(world+split.value()+"}\n");
    ASSERT_TRUE(original && replacement);
    const auto& oldBrush = original.value().entities().first().brushes.first();
    const auto& pieces = replacement.value().entities().first().brushes;
    ASSERT_EQ(oldBrush.faces.size(),7);
    ASSERT_EQ(pieces.size(),2);
    const auto originalVolume = convexBrushVolume(oldBrush);
    ASSERT_TRUE(originalVolume);
    double volume = 0;
    for (const auto& piece : pieces) {
        ASSERT_EQ(piece.faces.size(),5);
        const auto part = convexBrushVolume(piece);
        ASSERT_TRUE(part);
        volume += *part;
        for (const auto& face : piece.faces.sliced(0,4)) {
            EXPECT_TRUE(std::any_of(oldBrush.faces.cbegin(),oldBrush.faces.cend(),[&](const auto& source) {
                return face.points == source.points;
            }));
        }
    }
    EXPECT_NEAR(volume,*originalVolume,.01);
    EXPECT_EQ(pieces[0].faces.last().points[0],pieces[1].faces.last().points[0]);
    EXPECT_EQ(pieces[0].faces.last().points[1],pieces[1].faces.last().points[2]);
    EXPECT_EQ(pieces[0].faces.last().points[2],pieces[1].faces.last().points[1]);
}

TEST(MapEditor, StrokeExtensionCliffDocksAfterOpeningAndCompilesWithoutRepainting) {
    const auto native = qEnvironmentVariable("GAMS_TEST_TERRAIN_ZHLT");
    const auto root = qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath());
    QTemporaryDir temp(QDir(root).filePath("cliff-dock-XXXXXX"));
    ASSERT_TRUE(temp.isValid());
    if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) temp.setAutoRemove(false);
    RecordProperty("sample_project", temp.path().toStdString());
    const QByteArray world = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n\"wad\" \"grid.wad\"\n}\n";
    const auto sourcePath = temp.filePath("room.map");
    QFile source(sourcePath);
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    ASSERT_EQ(source.write(world), world.size());
    source.close();
    const auto wad = temp.filePath("grid.wad");
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad"), wad));

    Window window;
    window.show();
    ASSERT_TRUE(window.createProject({temp.path(), sourcePath, {}, {}, {wad}}));
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(native.isEmpty() ? Family::Mock : Family::ZHLT));
    window.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
    window.findChild<QSpinBox*>("buildThreads")->setValue(1);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    const int id = draft.entityIdAt(0);
    FreehandStroke stroke;
    stroke.points = {{-432,-96},{-344,-33},{-260,-55},{-174,-87},{-88,0},{0,0}};
    stroke.pointsAreControls = true;
    stroke.terrain = StrokeTerrain::Cliff;
    stroke.width = 96;
    stroke.base = -16;
    stroke.seed = 37;
    stroke.terrainSegments = 18;
    stroke.pointHeights = {80,134,102,176,118,144};
    ASSERT_TRUE(draft.addFreehand(stroke, "GRID"));
    const auto initial = BrushScene::build(draft);
    ASSERT_EQ(initial.brushes.size(), 136);
    BrushKeys cliff, fixed;
    for (const auto& brush : initial.brushes) {
        cliff.insert({id,brush.index});
        for (const auto& face : brush.faces)
            if (face.inward.x() < -.9999f && std::abs(face.distance) < .002f)
                fixed.insert({id,brush.index});
    }
    ASSERT_EQ(fixed.size(), 4);
    const auto extension = extendAlongStroke(draft, initial, cliff, {{0,0},{136,0},{256,64},{369,38},{498,121}}, 8);
    ASSERT_TRUE(extension) << extension.error().message.toStdString();
    const auto& ext = extension.value();
    ASSERT_GT(ext.count, 84);
    ASSERT_TRUE(draft.appendStrokeExtension(ext.document, ext.revision, ext.owner, ext.bytes, ext.count));
    BrushKeys moving;
    QList<QVector3D> handles;
    for (const auto& brush : BrushScene::build(draft).brushes) {
        if (brush.index < initial.brushes.size() || std::abs(brush.low.x()) > .002f) continue;
        moving.insert({id,brush.index});
        for (auto corner : brushCorners(brush))
            if (std::abs(corner.x()) < .002f) handles.append(corner);
    }
    ASSERT_GE(moving.size(), 4);
    ASSERT_FALSE(handles.isEmpty());

    // The four floor panels leave a 20 by 8 window that only the rock joint can seal.
    constexpr double r = 672, wall = 16, base = -16, roof = 272;
    ASSERT_TRUE(draft.addBox({-r,-r,base-wall},{-8,r,base},"GRID"));
    ASSERT_TRUE(draft.addBox({12,-r,base-wall},{r,r,base},"GRID"));
    ASSERT_TRUE(draft.addBox({-8,-r,base-wall},{12,-4,base},"GRID"));
    ASSERT_TRUE(draft.addBox({-8,4,base-wall},{12,r,base},"GRID"));
    ASSERT_TRUE(draft.addBox({-r-wall,-r-wall,base-wall},{-r,r+wall,roof},"GRID"));
    ASSERT_TRUE(draft.addBox({r,-r-wall,base-wall},{r+wall,r+wall,roof},"GRID"));
    ASSERT_TRUE(draft.addBox({-r,-r-wall,base-wall},{r,-r,roof},"GRID"));
    ASSERT_TRUE(draft.addBox({-r,r,base-wall},{r,r+wall,roof},"GRID"));
    ASSERT_TRUE(draft.addBox({-r-wall,-r-wall,roof},{r+wall,r+wall,roof+wall},"GRID"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","info_player_start"},{"origin","0 -576 64"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"},{"origin","0 0 232"},
                                                    {"_light","255 242 229 400"}}));
    auto check = [&](QString phase) {
        SCOPED_TRACE(phase.toStdString());
        const auto copy = MapDocument::parse(draft.document().originalBytes());
        ASSERT_TRUE(copy);
        const auto& brushes = copy.value().entities().first().brushes;
        ASSERT_GE(brushes.size(), initial.brushes.size()+ext.count+9);
        EXPECT_EQ(BrushScene::build(draft).omitted, 0);
        for (int i = 0; i < brushes.size(); ++i) {
            const auto volume = convexBrushVolume(brushes[i]);
            EXPECT_TRUE(volume && *volume > 0) << i;
        }
        for (const auto& finding : checkMapInput(copy.value(), false))
            ADD_FAILURE() << finding.rule_id.toStdString() << " " << finding.location.toStdString();
        QFile snapshot(temp.filePath(phase + ".map"));
        ASSERT_TRUE(snapshot.open(QIODevice::WriteOnly));
        const auto bytes = copy.value().originalBytes();
        ASSERT_EQ(snapshot.write(bytes), bytes.size());
    };
    auto compile = [&](const char* phase, bool expectLeak) {
        SCOPED_TRACE(phase);
        auto* history = window.findChild<QListWidget*>("history");
        const int count = history->count();
        const auto bytes = draft.document().originalBytes();
        bool confirmed = false;
        window.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* vis = dialog->findChild<QComboBox*>("editorVisMode");
            auto* play = dialog->findChild<QCheckBox*>("playtestAfterBuild");
            ASSERT_TRUE(vis && play);
            vis->setCurrentIndex(vis->findData("fast"));
            play->setChecked(false);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            confirmed = true;
        });
        QTest::keyClick(&window, Qt::Key_F9);
        ASSERT_TRUE(confirmed);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !window.busy() && history->count() == count+1; }, 60000));
        const QDir output(history->item(0)->data(Qt::UserRole).toString());
        RecordProperty(phase, output.absolutePath().toStdString());
        QFile manifest(output.filePath("manifest.json")), logFile(output.filePath("build.log"));
        ASSERT_TRUE(manifest.open(QIODevice::ReadOnly) && logFile.open(QIODevice::ReadOnly));
        const auto build = QJsonDocument::fromJson(manifest.readAll()).object();
        const auto log = logFile.readAll();
        EXPECT_EQ(log.contains("LEAK in hull"), expectLeak) << log.toStdString();
        EXPECT_EQ(QFileInfo(output.filePath("level.lin")).size() > 0, expectLeak);
        if (!expectLeak) {
            ASSERT_EQ(build["status"], "succeeded") << log.toStdString();
            const auto stages = build["stages"].toArray();
            ASSERT_EQ(stages.size(),4);
            for (const auto& stage : stages) EXPECT_EQ(stage.toObject()["exit_code"].toInt(-1),0);
            EXPECT_GT(QFileInfo(output.filePath("level.bsp")).size(),0);
        }
        EXPECT_EQ(draft.document().originalBytes(),bytes);
    };

    ASSERT_NO_FATAL_FAILURE(check("extended"));
    if (!native.isEmpty()) ASSERT_NO_FATAL_FAILURE(compile("extended_f9",false));
    const auto drag = BrushReshape::dragSelection(draft, BrushScene::build(draft), moving, handles, {4,0,0});
    ASSERT_TRUE(drag) << drag.error().message.toStdString();
    ASSERT_TRUE(drag.value().commit(draft));
    ASSERT_NO_FATAL_FAILURE(check("cracked"));
    if (!native.isEmpty()) ASSERT_NO_FATAL_FAILURE(compile("cracked_f9",true));
    const auto dock = BrushReshape::dockVertexRow(draft, BrushScene::build(draft), moving, fixed);
    ASSERT_TRUE(dock) << dock.error().message.toStdString();
    ASSERT_TRUE(dock.value().commit(draft));
    ASSERT_NO_FATAL_FAILURE(check("repaired"));
    ASSERT_NO_FATAL_FAILURE(compile("repaired_f9",false));
}

TEST(MapEditor, AssistantStrokeChecksAndReversesPreviewOnlyForSelectedOwner) {
    for (bool bound : {false,true}) {
        SCOPED_TRACE(bound);
        Window window;
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1440,900);
        window.show();
        QApplication::processEvents();
        auto* editor=static_cast<MapEditor*>(window.centralWidget());
        editor->showQuestions();
        auto* chat=static_cast<AssistantQuestions*>(window.findChild<QDockWidget*>("assistantQuestions"));
        auto* page=chat->findChild<QTextBrowser*>("questionHistory");
        auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        auto& draft=*studio->activeDraft();
        auto* xy=editor->findChild<QWidget*>("topView");
        auto* extend=editor->findChild<QPushButton*>("extendSelectedStroke");
        ASSERT_TRUE(page && xy && extend);
        ASSERT_TRUE(draft.addBox({-64,-32,0},{0,32,64},"GRID"));
        if (bound) ASSERT_TRUE(gams::fixtures::bindBrush(draft, 0,0,"func_wall"));
        studio->refreshDraft();
        QApplication::processEvents();
        editor->frame();
        const auto at=[&](int x,int y){return emptyFramePixel(xy,x+32,y);};
        QTest::mouseClick(xy,Qt::LeftButton,{},at(-32,-32));
        ASSERT_TRUE(extend->isVisible());
        const auto bytes=draft.document().originalBytes();
        const auto revision=draft.revision();
        chat->ask("检查选中的固体或者实体笔画错误");
        EXPECT_TRUE(page->toPlainText().contains(bound ? "func_wall" : "worldspawn"));
        EXPECT_TRUE(page->toPlainText().contains("1 个固体"));
        extend->click();
        dragPreview(xy,at(64,0),at(0,0));
        chat->ask("检查笔画错误");
        EXPECT_TRUE(page->toPlainText().contains("反向"));
        chat->ask("不要修复笔画");
        QTest::keyClick(xy,Qt::Key_Return);
        EXPECT_EQ(draft.revision(),revision);
        chat->ask(bound ? "处理选择固体或者实体笔画错误" : "修复笔画");
        EXPECT_TRUE(page->toPlainText().contains("已修正预览"));
        EXPECT_EQ(draft.document().originalBytes(),bytes);
        EXPECT_EQ(draft.revision(),revision);
        QTest::keyClick(xy,Qt::Key_Return);
        ASSERT_EQ(draft.revision(),revision+1);
        EXPECT_EQ(draft.document().entities()[bound ? 1 : 0].brushes.size(),2);
        if (bound) EXPECT_TRUE(draft.document().entities().first().brushes.isEmpty());
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),bytes);
    }
}

TEST(MapEditor, AssistantStrokeRepairsTightTerrainOnlyAfterExplicitRequest) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    editor->showQuestions();
    auto* chat=static_cast<AssistantQuestions*>(window.findChild<QDockWidget*>("assistantQuestions"));
    auto* page=chat->findChild<QTextBrowser*>("questionHistory");
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* top=editor->findChild<QWidget*>("topView");
    auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
    auto* width=editor->findChild<QDoubleSpinBox*>("freehandWidth");
    const auto before=draft.document().originalBytes();
    shape->setCurrentText("自由画线");
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
    width->setValue(96);
    QApplication::processEvents();
    editor->frame();
    const auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
    QTest::mousePress(top,Qt::LeftButton,{},at(-72,-32));
    QTest::mouseMove(top,at(48,-32));
    QTest::mouseMove(top,at(48,32));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(-72,32));
    shape->setCurrentText("山体");
    QApplication::processEvents();
    chat->ask("怎么修复笔画错误？");
    EXPECT_TRUE(page->toPlainText().contains("线宽")) << page->toPlainText().toStdString();
    EXPECT_EQ(width->value(),96);
    auto* repair=chat->findChild<QAction*>("questionRepairDrawing");
    ASSERT_TRUE(repair);
    repair->trigger();
    EXPECT_LT(width->value(),96) << page->toPlainText().toStdString();
    EXPECT_TRUE(page->toPlainText().contains("已修正预览"));
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(MapEditor, AssistantStrokeSeparatesPointEntitiesAndMixedOwners) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    editor->showQuestions();
    auto* chat=static_cast<AssistantQuestions*>(window.findChild<QDockWidget*>("assistantQuestions"));
    auto* page=chat->findChild<QTextBrowser*>("questionHistory");
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    chat->ask("检查笔刷错误");
    EXPECT_TRUE(page->toPlainText().contains("请先用选择工具"));
    ASSERT_TRUE(draft.addBox({-96,-32,0},{-48,32,64},"GRID"));
    ASSERT_TRUE(draft.addBox({48,-32,0},{96,32,64},"GRID"));
    ASSERT_TRUE(gams::fixtures::bindBrush(draft, 0,1,"func_wall"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","0 0 0"}}));
    const auto before=draft.document().originalBytes();
    studio->refreshDraft();
    QApplication::processEvents();
    editor->frame();
    auto* top=editor->findChild<QWidget*>("topView");
    const auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
    QTest::mouseClick(top,Qt::LeftButton,{},at(0,0));
    chat->ask("处理选择实体笔画错误");
    EXPECT_TRUE(page->toPlainText().contains("没有绑定固体")) << page->toPlainText().toStdString();
    QTest::mouseClick(top,Qt::LeftButton,{},at(-72,-32));
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(72,-32));
    chat->ask("续建失败");
    EXPECT_TRUE(page->toPlainText().contains("跨 2 个实体")) << page->toPlainText().toStdString();
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(MapEditor, StrokeExtensionDrawsFromSelectionPreviewsCancelsAndCommits) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* xy=editor->findChild<QWidget*>("topView");
    auto* tool=editor->findChild<QComboBox*>("editorTool");
    auto* button=editor->findChild<QPushButton*>("extendSelectedStroke");
    ASSERT_EQ(editor->findChild<QComboBox*>("brushPrimitive")->findText("沿笔画续建"), -1);
    tool->setCurrentIndex(1);
    editor->findChild<QComboBox*>("brushPrimitive")->setCurrentText("山体");
    editor->findChild<QSpinBox*>("primitiveSides")->setValue(16);
    editor->frame();
    auto at=[&](int x,int y){return emptyFramePixel(xy,x,y);};
    dragPreview(xy,at(-80,-16),at(0,16));
    QTest::keyClick(xy,Qt::Key_Return);
    tool->setCurrentIndex(0);
    ASSERT_TRUE(button && button->isVisible());
    ASSERT_EQ(draft.document().entities()[0].brushes.size(),128);
    const auto original=draft.document().originalBytes();
    const auto revision=draft.revision();
    button->click();
    auto draw=[&] {
        QTest::mousePress(xy,Qt::LeftButton,{},at(0,0));
        QTest::mouseMove(xy,at(48,0));
        QTest::mouseRelease(xy,Qt::LeftButton,{},at(96,36));
        EXPECT_EQ(draft.revision(),revision);
    };
    draw();
    QTest::keyClick(xy,Qt::Key_Escape);
    EXPECT_EQ(draft.document().originalBytes(),original);
    draw();
    if (const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !dir.isEmpty())
        EXPECT_TRUE(window.grab().save(QDir(dir).filePath("selected-mountain-path.png")));
    QTest::keyClick(xy,Qt::Key_Return);
    EXPECT_EQ(draft.revision(),revision+1);
    ASSERT_GT(BrushScene::build(draft).brushes.size(),128);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, StrokeExtensionMeshesLargeFractionalMountainAwayFromOrigin) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-7000,-432,-64},{-3800,432,1136},2,16,"ROCK",false,true,1.,173));
    const auto scene=BrushScene::build(draft);
    BrushKeys keys;
    for (const auto& b : scene.brushes) keys.insert({b.entity,b.index});
    ASSERT_EQ(keys.size(),128);
    const auto ext=extendAlongStroke(draft,scene,keys,{{-3798,1},{-2700,0},{-1900,180},{-400,1024}},24);
    ASSERT_TRUE(ext) << ext.error().message.toStdString();
    ASSERT_GT(ext.value().count,4);
}

static bool strokeHint(QWidget& window, const QString& text) {
    for (auto* label : window.findChildren<QLabel*>())
        if (label->isVisible() && label->text().contains(text)) return true;
    return false;
}

static void startMountainExtension(Window& window) {
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1920,1040);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    editor->setViewRenderer(ViewRenderer::Vulkan);
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-48,-16,0},{0,16,48},2,16,"STONE",false,false,1.,37));
    BrushKeys keys;
    for (const auto& b : BrushScene::build(draft).brushes) keys.insert({b.entity,b.index});
    ASSERT_TRUE(BrushSelection::setGroup(draft,BrushScene::build(draft),keys,QUuid::createUuid()));
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->frame();
    auto* xy=editor->findChild<QWidget*>("topView");
    QTest::mouseClick(xy,Qt::LeftButton,{},emptyFramePixel(xy,0,0));
    editor->findChild<QPushButton*>("extendSelectedStroke")->click();
    QApplication::processEvents();
}

TEST(MapEditor, StrokeExtensionDragsOverTenThousandBrushesInVulkan) {
    Window window;
    ASSERT_NO_FATAL_FAILURE(startMountainExtension(window));
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto original=draft.document().originalBytes();
    auto* xy=editor->findChild<QWidget*>("topView");
    const QPointF anchor(40,xy->height()*.5);
    QWheelEvent wheel(anchor,xy->mapToGlobal(anchor),{},QPoint(0,-15*120),Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(xy,&wheel);
    const auto origin=(anchor+QPointF((xy->width()*.5-anchor.x()+48)*std::pow(.8,15),0)).toPoint();
    auto point=[&](int i){return origin+QPoint(14*i,i%2 ? -4 : 4);};
    QTest::mousePress(xy,Qt::LeftButton,{},origin);
    for (int i=1;i<24;++i) QTest::mouseMove(xy,point(i));
    QTest::mouseRelease(xy,Qt::LeftButton,{},point(24));
    ASSERT_TRUE(QTest::qWaitFor([&]{return strokeHint(window,"自动分为");},15000));
    const auto renderer=window.findChild<QPlainTextEdit*>("console")->toPlainText().split('\n').filter(uiText("3D 绘制方式 · ")).value(0);
    RecordProperty("drag_renderer",renderer.toStdString());
    QList<double> times;
    QTest::mousePress(xy,Qt::LeftButton,{},point(1));
    QApplication::processEvents();
    for (int i=0;i<17;++i) {
        const auto pos=point(1)+QPoint(0,8-std::abs(8-(i+1)%16));
        QMouseEvent move(QEvent::MouseMove,QPointF(pos),QPointF(xy->mapToGlobal(pos)),
                         Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QElapsedTimer timer;
        timer.start();
        QApplication::sendEvent(xy,&move);
        QApplication::processEvents();
        times.append(timer.nsecsElapsed()/1.e6);
    }
    std::sort(times.begin(),times.end());
    RecordProperty("move_and_events_median_ms",QString::number(times[8],'f',3).toStdString());
    EXPECT_TRUE(strokeHint(window,"拖动控制点调整路径"));
    QTest::mouseRelease(xy,Qt::LeftButton,{},point(1)+QPoint(0,1));
    ASSERT_EQ(draft.document().originalBytes(),original);
    QTest::keyClick(xy,Qt::Key_Return);
    ASSERT_TRUE(QTest::qWaitFor([&]{return draft.document().originalBytes()!=original;},15000));
    const int added=int(draft.document().entities().first().brushes.size())-128;
    RecordProperty("brushes",added);
    EXPECT_GT(added,10000);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, StrokeExtensionReportsDraftChangeDuringValidation) {
    Window window;
    ASSERT_NO_FATAL_FAILURE(startMountainExtension(window));
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* xy=window.findChild<QWidget*>("topView");
    QTest::mousePress(xy,Qt::LeftButton,{},emptyFramePixel(xy,24,0));
    QTest::mouseRelease(xy,Qt::LeftButton,{},emptyFramePixel(xy,136,0));
    ASSERT_TRUE(strokeHint(window,"正在载入预览"));
    QTest::keyClick(xy,Qt::Key_Return);
    // Change the revision before the UI processes the worker's result.
    ASSERT_TRUE(draft.addBox({-192,-32,0},{-128,32,64},"GRID"));
    const auto updated=draft.document().originalBytes();
    EXPECT_TRUE(QTest::qWaitFor([&]{return strokeHint(window,"草稿已改变，请重新选择固体");},5000));
    EXPECT_EQ(draft.document().originalBytes(),updated);
}

TEST(MapEditor, StrokeExtensionOnlyCommitsLatestCheckedRelease) {
    Window window;
    ASSERT_NO_FATAL_FAILURE(startMountainExtension(window));
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto original=draft.document().originalBytes();
    auto* xy=editor->findChild<QWidget*>("topView");
    auto at=[&](int x){return emptyFramePixel(xy,x+24,0);};

    // Hold validation until several competing user actions have been dispatched.
    auto* pool=QThreadPool::globalInstance();
    const int threads=pool->maxThreadCount();
    QSemaphore started, release;
    pool->setMaxThreadCount(1);
    pool->start([&]{ started.release(); release.tryAcquire(1,10000); });
    const auto cleanup=qScopeGuard([&]{
        release.release();
        pool->waitForDone();
        pool->setMaxThreadCount(threads);
    });
    ASSERT_TRUE(started.tryAcquire(1,5000));
    auto drag=[&](int from,int to) {
        QTest::mousePress(xy,Qt::LeftButton,{},at(from));
        QTest::mouseRelease(xy,Qt::LeftButton,{},at(to));
    };
    drag(0,112);
    ASSERT_TRUE(strokeHint(window,uiText("正在载入预览…")));
    QTest::keyClick(xy,Qt::Key_Return);
    QTest::keyClick(xy,Qt::Key_Escape);
    ASSERT_EQ(draft.document().originalBytes(),original);
    drag(0,112);
    QTest::keyClick(xy,Qt::Key_Return);
    drag(112,128);
    QTest::keyClick(xy,Qt::Key_Return);
    editor->undo(false);
    drag(112,144);
    QTest::mouseClick(xy,Qt::RightButton,{},at(144));
    ASSERT_EQ(draft.document().originalBytes(),original);
    release.release();
    ASSERT_TRUE(QTest::qWaitFor([&]{return draft.document().originalBytes()!=original;},5000));
    const auto scene=BrushScene::build(draft);
    float end=0;
    for (const auto& b : scene.brushes) end=std::max(end,b.high.x());
    EXPECT_NEAR(end,144,1);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, StrokeExtensionTurnsCameraWithDensePreviewBeforeCommit) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1920,1040);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    editor->setViewRenderer(ViewRenderer::Vulkan);
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain,{-48,-16,0},{0,16,48},2,16,"STONE",false,false,1.,37));
    BrushKeys keys;
    for (const auto& b : BrushScene::build(draft).brushes) keys.insert({b.entity,b.index});
    ASSERT_EQ(keys.size(),128);
    ASSERT_TRUE(BrushSelection::setGroup(draft,BrushScene::build(draft),keys,QUuid::createUuid()));
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->frame();
    auto* xy=editor->findChild<QWidget*>("topView");
    auto* camera=editor->findChild<QWidget*>("cameraView");
    auto at=[&](int x,int y){return emptyFramePixel(xy,x+24,y);};
    QTest::mouseClick(xy,Qt::LeftButton,{},at(-48,0));
    auto* extend=editor->findChild<QPushButton*>("extendSelectedStroke");
    ASSERT_TRUE(extend->isVisible());
    extend->click();
    QApplication::processEvents();
    const auto original=draft.document().originalBytes();
    const auto sourceView=camera->grab().toImage();
    QTest::mousePress(xy,Qt::LeftButton,{},at(0,0));
    for (auto pos : {at(60,0),at(84,-18),at(84,-54)}) QTest::mouseMove(xy,pos);
    QTest::mouseRelease(xy,Qt::LeftButton,{},at(60,-72));
    ASSERT_TRUE(QTest::qWaitFor([&]{return strokeHint(window,"续建预览 · ");}));
    ASSERT_EQ(draft.document().originalBytes(),original);
    EXPECT_NE(camera->grab().toImage(),sourceView);
    QList<double> clicks;
    for (int i=0;i<12;++i) {
        QElapsedTimer clock;
        clock.start();
        QTest::mouseClick(xy,Qt::LeftButton,{},i%2 ? at(0,0) : at(60,-72));
        clicks.append(clock.nsecsElapsed()/1.e6);
    }
    std::sort(clicks.begin(),clicks.end());
    RecordProperty("handle_click_median_ms",QString::number((clicks[5]+clicks[6])/2,'f',3).toStdString());
    RecordProperty("handle_click_p95_ms",QString::number(clicks.last(),'f',3).toStdString());
    // Use the same dense path and viewport for every sample. Measure mouse dispatch
    // separately from the interval between successive top-view paint events.
    struct PaintTimes : QObject {
        QElapsedTimer timer;
        QList<double> samples;
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type()==QEvent::Paint) {
                if (timer.isValid()) samples.append(timer.nsecsElapsed()/1.e6);
                timer.start();
            }
            return false;
        }
    } paints;
    QTest::mousePress(xy,Qt::LeftButton,{},at(60,0));
    QApplication::processEvents();
    xy->installEventFilter(&paints);
    QList<double> moves;
    const auto start=at(60,0);
    for (int i=0;i<41;++i) {
        const auto pos=start+QPoint(0,10-std::abs(10-(i+1)%20));
        QMouseEvent move(QEvent::MouseMove,QPointF(pos),QPointF(xy->mapToGlobal(pos)),
                         Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QElapsedTimer elapsed;
        elapsed.start();
        QApplication::sendEvent(xy,&move);
        moves.append(elapsed.nsecsElapsed()/1.e6);
        QApplication::processEvents();
    }
    xy->removeEventFilter(&paints);
    const auto duringDrag=camera->grab().toImage();
    EXPECT_NE(duringDrag,sourceView);
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) {
        EXPECT_TRUE(duringDrag.save(QDir(dir).filePath("extension-drag-camera.png")));
        EXPECT_TRUE(xy->grab().save(QDir(dir).filePath("extension-drag-top.png")));
    }
    QTest::mouseRelease(xy,Qt::LeftButton,{},start+QPoint(0,1));
    ASSERT_TRUE(QTest::qWaitFor([&]{return !strokeHint(window,uiText("正在载入预览…"));}));
    if (!dir.isEmpty()) {
        EXPECT_TRUE(camera->grab().save(QDir(dir).filePath("extension-final-camera.png")));
        EXPECT_TRUE(xy->grab().save(QDir(dir).filePath("extension-final-top.png")));
    }
    const auto log=window.findChild<QPlainTextEdit*>("console")->toPlainText();
    RecordProperty("drag_renderer",log.split('\n').filter(uiText("3D 绘制方式 · ")).value(0).toStdString());
    ASSERT_EQ(draft.document().originalBytes(),original);
    auto report=[](std::string name, QList<double> samples) {
        ASSERT_FALSE(samples.isEmpty());
        std::sort(samples.begin(),samples.end());
        const int size=int(samples.size());
        RecordProperty(name+"_samples",size);
        RecordProperty(name+"_median_ms",QString::number((samples[(size-1)/2]+samples[size/2])/2,'f',3).toStdString());
        RecordProperty(name+"_p95_ms",QString::number(samples[qCeil(.95*size)-1],'f',3).toStdString());
    };
    report("drag_move",moves);
    report("drag_paint",paints.samples);
    editor->undo(false);
    ASSERT_TRUE(QTest::qWaitFor([&]{return strokeHint(window,"续建预览 · ");}));
    ASSERT_EQ(draft.document().originalBytes(),original);
    // Redraw the live perspective pane while the preview is still pending.
    const auto center=camera->rect().center();
    QTest::mousePress(camera,Qt::RightButton,{},center);
    QList<double> frames;
    QImage pixels(camera->size(),QImage::Format_RGB32);
    for (int i=0;i<16;++i) {
        QTest::mouseMove(camera,center+QPoint(i%2 ? 18 : -18,0));
        QElapsedTimer clock;
        clock.start();
        camera->render(&pixels);
        frames.append(clock.nsecsElapsed()/1.e6);
    }
    QTest::mouseRelease(camera,Qt::RightButton,{},center+QPoint(18,0));
    std::sort(frames.begin(),frames.end());
    RecordProperty("median_view_ms",QString::number(frames[8],'f',2).toStdString());
    QWheelEvent closer(center,camera->mapToGlobal(center),{},QPoint(0,9*120),Qt::NoButton,Qt::NoModifier,
                       Qt::NoScrollPhase,false);
    QApplication::sendEvent(camera,&closer);
    QElapsedTimer closeClock;
    closeClock.start();
    camera->render(&pixels);
    RecordProperty("close_view_ms",QString::number(closeClock.nsecsElapsed()/1.e6,'f',2).toStdString());
    ASSERT_EQ(draft.document().originalBytes(),original);
    QTest::keyClick(xy,Qt::Key_Return);
    const auto count=draft.document().entities()[0].brushes.size()-128;
    RecordProperty("extension_brushes",int(count));
    EXPECT_GE(count,196);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, MovePrimitiveBetweenViewsAndEditItsProfileBeforeEnter) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto& draft = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* xz = editor->findChild<QWidget*>("frontView");
    auto* xy = editor->findChild<QWidget*>("topView");
    auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
    auto* sides = editor->findChild<QSpinBox*>("primitiveSides");
    auto* depth = editor->findChild<QDoubleSpinBox*>("primitiveThickness");
    ASSERT_TRUE(xz && xy && shape && sides && depth);
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    editor->frame();
    const auto revision = draft.revision();
    const auto original = draft.document().originalBytes();
    dragPreview(xz, emptyFramePixel(xz, -32, -16), emptyFramePixel(xz, 32, 16));
    dragPreview(xz, emptyFramePixel(xz, 0, 0), emptyFramePixel(xz, 32, 16));
    dragPreview(xy, emptyFramePixel(xy, 32, 32), emptyFramePixel(xy, 32, 16));
    const auto blockImage = xz->grab().toImage();
    shape->setCurrentIndex(int(BrushPrimitive::Wedge));
    const auto wedgeImage = xz->grab().toImage();
    EXPECT_NE(blockImage, wedgeImage);
    shape->setCurrentIndex(int(BrushPrimitive::Cylinder));
    const auto cylinderImage = xz->grab().toImage();
    EXPECT_NE(wedgeImage, cylinderImage);
    sides->setValue(5);
    EXPECT_NE(cylinderImage, xz->grab().toImage());
    const auto beforeThickness = xy->grab().toImage();
    depth->setFocus();
    depth->selectAll();
    QTest::keyClicks(depth, "32");
    EXPECT_NE(beforeThickness, xy->grab().toImage());
    EXPECT_EQ(draft.revision(), revision);
    EXPECT_EQ(draft.document().originalBytes(), original);
    QTest::keyClick(depth, Qt::Key_Return);
    ASSERT_EQ(draft.revision(), revision + 1);
    QTest::keyClick(xy, Qt::Key_Return);
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 1);
    EXPECT_EQ(scene.brushes.first().faces.size(), 7);
    EXPECT_LT((scene.brushes.first().low - QVector3D(0, -16, 0)).length(), .02f);
    EXPECT_LT((scene.brushes.first().high - QVector3D(64, 16, 32)).length(), .02f);
    EXPECT_EQ(draft.revision(), revision + 1);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), original);
}
TEST(MapEditor, RandomMountainsAndCliffsKeepAllBaseVerticesLevel) {
    for (auto shape : {BrushPrimitive::Mountain, BrushPrimitive::Cliff, BrushPrimitive::Rock}) {
        auto make = [shape](quint32 seed) {
            return primitiveGeometry(shape, {-128,-64,-32}, {128,64,64}, 2, 8, true, seed);
        };
        const auto first = make(1);
        ASSERT_TRUE(first);
        const auto repeat = make(1);
        ASSERT_TRUE(repeat);
        EXPECT_TRUE(first.value() == repeat.value());
        for (quint32 seed = 2; seed <= 32; ++seed) {
            SCOPED_TRACE(seed);
            const auto other = make(seed);
            ASSERT_TRUE(other);
            EXPECT_NE(first.value(), other.value());
            if (shape == BrushPrimitive::Rock) continue;
            bool changedTop = false;
            double lowest = 64, highestBottom = -32, highest = -32;
            for (int i = 0; i < other.value().size(); ++i) {
                const auto& piece = other.value()[i];
                const auto& old = first.value()[i];
                for (int j = 0; j < 3; ++j) {
                    changedTop |= piece[0][j][2] != old[0][j][2];
                    lowest = std::min(lowest,piece[1][j][2]);
                    highestBottom = std::max(highestBottom,piece[1][j][2]);
                    highest = std::max(highest,piece[0][j][2]);
                }
            }
            EXPECT_TRUE(changedTop);
            EXPECT_EQ(lowest,-32);
            EXPECT_EQ(highestBottom,-32);
            EXPECT_EQ(highest,64);
        }
    }
}

TEST(MapEditor, CliffBaseUsesDrawingBoundsWithOrWithoutGridRounding) {
    for (bool integer : {false,true}) for (int axis : {0,1,2}) {
        auto mesh = primitiveGeometry(BrushPrimitive::Cliff, {-80,-64,-13.75}, {80,64,65.5},
                                      axis, 5, integer, 49);
        ASSERT_TRUE(mesh);
        for (const auto& brush : mesh.value()) {
            ASSERT_GE(brush.size(),2);
            for (const auto& p : brush[1]) EXPECT_EQ(p[2],integer ? -14. : -13.75);
        }
    }
}

TEST(MapEditor, CutRockHasBroadFacesAndFitsThePlacementBox) {
    for (bool snap : {false,true}) for (int axis : {0,1,2}) for (int sides : {3,4,5,8,16,32}) {
        for (quint32 seed : {1u, 17u, 781u}) {
            SCOPED_TRACE(testing::Message() << axis << "/" << sides << "/" << seed << "/" << snap);
            const PrimitivePoint lo{-481,-507,7}, hi{515,486,996};
            const auto mesh = primitiveGeometry(BrushPrimitive::Rock,lo,hi,axis,sides,snap,seed,RockProfile::Cut);
            ASSERT_TRUE(mesh);
            ASSERT_EQ(mesh.value().size(),1);
            int broadFaces = 0;
            std::map<PrimitivePoint,int> incidence;
            auto minimum = hi, maximum = lo;
            for (const auto& polygon : mesh.value().first()) {
                broadFaces += polygon.size() >= 4;
                for (const auto& vertex : polygon) {
                    ++incidence[vertex];
                    for (int k = 0; k < 3; ++k) {
                        minimum[k] = std::min(minimum[k],vertex[k]);
                        maximum[k] = std::max(maximum[k],vertex[k]);
                    }
                }
            }
            for (const auto& [vertex,count] : incidence) EXPECT_LE(count,4);
            EXPECT_GE(broadFaces,3);
            for (int k=0; k<3; ++k) {
                EXPECT_NEAR(minimum[k],lo[k],1.e-8);
                EXPECT_NEAR(maximum[k],hi[k],1.e-8);
            }
        }
    }
}

TEST(MapEditor, BoulderFitsDefaultGridAcrossSeeds) {
    for (quint32 seed = 1; seed <= 256; ++seed) {
        SCOPED_TRACE(seed);
        const auto mesh = primitiveGeometry(BrushPrimitive::Rock,{0,0,0},{64,64,64},2,8,true,seed);
        ASSERT_TRUE(mesh);
    }
}

TEST(MapEditor, BoulderHasVolumeBetweenBothEndsInAllThreeViews) {
    const PrimitivePoint lo{-100,-25,-87}, hi{203,65,99};
    for (int drawAxis : {0,1,2}) for (bool snap : {false,true}) for (quint32 seed=1; seed<=64; ++seed) {
        SCOPED_TRACE(testing::Message() << seed << "/" << drawAxis << "/" << snap);
        const auto mesh = primitiveGeometry(BrushPrimitive::Rock,lo,hi,drawAxis,12,snap,seed);
        ASSERT_TRUE(mesh);
        ASSERT_EQ(mesh.value().size(),1);
        std::array<std::set<double>,3> levels;
        for (const auto& face : mesh.value().first())
            for (const auto& vertex : face)
                for (int k=0; k<3; ++k) levels[k].insert(vertex[k]);
        for (int k=0; k<3; ++k) {
            EXPECT_NEAR(*levels[k].begin(),lo[k],1.e-7);
            EXPECT_NEAR(*levels[k].rbegin(),hi[k],1.e-7);
            EXPECT_GE(levels[k].size(),6u);
        }
    }
}

TEST(MapEditor, BoulderScreenshotDimensionsRenderFromSavedBrushes) {
    QImage samples(840,400,QImage::Format_RGB32);
    samples.fill(QColor("#1c2228"));
    QPainter painter(&samples);
    painter.setRenderHint(QPainter::Antialiasing);
    int row = 0;
    for (quint32 seed : {8u,202u}) {
        MapDraft draft(MapDocument::parse(emptyMap()).value());
        ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Rock,{-100,-25,-87},{203,65,99},1,12,"STONE",true,false,1.,seed));
        const auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(),1);
        EditorCamera camera;
        camera.yaw = 64;
        camera.pitch = -19;
        camera.eye = QVector3D(51.5f,20,6) - camera.forward()*340.f;
        QImage stone(2,2,QImage::Format_ARGB32);
        stone.fill(QColor(182,163,138));
        painter.drawImage(0,row,renderMap(scene,camera,{320,200},{{"STONE",stone}},-1,-1));
        painter.setPen(QColor("#b0c7c9"));
        for (int h : {0,1}) {
            const QPointF center(h == 0 ? 450 : 710,row+106);
            auto project = [&](QVector3D p) {
                return center + .8*QPointF(p[h]-(h==0 ? 51.5 : 20),6-p.z());
            };
            for (const auto& face : scene.brushes.first().faces)
                for (int i=0; i<face.vertices.size(); ++i)
                    painter.drawLine(project(face.vertices[i]),project(face.vertices[(i+1)%face.vertices.size()]));
        }
        row += 200;
    }
    painter.end();
    if (const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !dir.isEmpty())
        EXPECT_TRUE(samples.save(QDir(dir).filePath("boulder-12.png")));
}

TEST(MapEditor, LegacySeededRockRetainsPointedProfileAfterResegment) {
    const auto mesh = primitiveGeometry(BrushPrimitive::Rock,{-64,-48,0},{64,48,64},2,8,true,56,
                                        RockProfile::LegacyPointed);
    ASSERT_TRUE(mesh);
    QByteArray bytes = "{\n\"classname\" \"worldspawn\"\n{\n// GAMS-PRIMITIVE rock\n// GAMS-VARIATION 56\n";
    for (const auto& face : mesh.value().first()) {
        for (int i=0; i<3; ++i) {
            bytes += "( ";
            for (double x : face[i]) bytes += QByteArray::number(x) + ' ';
            bytes += ") ";
        }
        bytes += "GRID 0 0 0 1 1\n";
    }
    bytes += "}\n}\n";
    MapDraft draft(MapDocument::parse(bytes).value());
    const auto scene = BrushScene::build(draft);
    const auto params = BrushReshape::identifyPrimitive(draft,scene,{{0,0}},true);
    ASSERT_TRUE(params);
    EXPECT_EQ(params->rockProfile,RockProfile::LegacyPointed);
    const auto change = BrushReshape::resegmentPrimitive(draft,scene,*params,9);
    ASSERT_TRUE(change);
    ASSERT_TRUE(change.value().commit(draft));
    ASSERT_EQ(draft.document().entities().first().brushes.first().faces.size(),18);
}

TEST(MapEditor, RandomRockCanChangeSegmentsAfterReopening) {
    MapDraft original(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(original.addPrimitive(BrushPrimitive::Rock, {-64,-48,0}, {64,48,64}, 2, 8,
                                      "STONE", true, false, 1., 987654));
    MapDraft draft(MapDocument::parse(original.document().originalBytes()).value());
    const auto scene = BrushScene::build(draft);
    auto params = BrushReshape::identifyPrimitive(draft, scene, {{0,0}}, true);
    ASSERT_TRUE(params);
    EXPECT_EQ(params->seed,987654u);
    EXPECT_EQ(params->rockProfile,RockProfile::Boulder);
    auto changed = BrushReshape::resegmentPrimitive(draft, scene, *params, 10);
    ASSERT_TRUE(changed);
    ASSERT_TRUE(changed.value().commit(draft));
    params = BrushReshape::identifyPrimitive(draft, BrushScene::build(draft), {{0,0}}, true);
    ASSERT_TRUE(params);
    EXPECT_EQ(params->seed,987654u);
    EXPECT_EQ(params->segments,10);
}

TEST(MapEditor, TerrainDrawingRerollsPreviewsCommitsAndUndoes) {
    Window window;
    window.resize(1440,900);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto& draft = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* xy = editor->findChild<QWidget*>("topView");
    auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
    auto* depth = editor->findChild<QDoubleSpinBox*>("primitiveThickness");
    auto* segments = editor->findChild<QSpinBox*>("primitiveSides");
    const auto original = draft.document().originalBytes();
    for (auto label : {"岩壁","山体","岩石"}) {
        SCOPED_TRACE(label);
        editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
        shape->setCurrentText(QString::fromUtf8(label));
        ASSERT_EQ(shape->currentText(),label);
        ASSERT_TRUE(segments->isEnabled());
        segments->setValue(8);
        depth->setValue(64);
        editor->frame();
        auto draw = [&] {
            dragPreview(xy,emptyFramePixel(xy,-96,-48),emptyFramePixel(xy,96,48));
            EXPECT_EQ(draft.document().originalBytes(),original);
        };
        draw();
        QTest::keyClick(xy,Qt::Key_Escape);
        EXPECT_EQ(draft.document().originalBytes(),original);
        draw();
        auto* reroll = editor->findChild<QPushButton*>("rerollShape");
        ASSERT_TRUE(reroll && reroll->isVisible() && reroll->isEnabled());
        auto* front = editor->findChild<QWidget*>("frontView");
        const auto before = front->grab().toImage();
        reroll->click();
        EXPECT_NE(before, front->grab().toImage());
        if (shape->currentData().toInt() == int(BrushPrimitive::Rock)) {
            auto* camera = editor->findChild<QWidget*>("cameraView");
            const auto previousMode = camera->property("viewMode");
            auto frame = [&](int mode) {
                camera->setProperty("viewMode",mode);
                camera->update();
                QTest::qWait(120);
                return camera->grab().toImage().convertToFormat(QImage::Format_RGB32);
            };
            const auto wire = frame(4), shaded = frame(5);
            int filled = 0;
            for (int y=0; y<wire.height(); ++y)
                for (int x=0; x<wire.width(); ++x) filled += wire.pixel(x,y) != shaded.pixel(x,y);
            EXPECT_GT(filled,500);
            EXPECT_EQ(draft.document().originalBytes(),original);
            camera->setProperty("viewMode",previousMode);
        }
        QTest::keyClick(xy,Qt::Key_Return);
        const auto scene = BrushScene::build(draft);
        const bool rock = shape->currentData().toInt() == int(BrushPrimitive::Rock);
        ASSERT_EQ(scene.brushes.size(),rock ? 1 : 64);
        if (shape->currentData().toInt() == int(BrushPrimitive::Mountain)) {
            const auto floor = scene.brushes.first().low.z();
            for (const auto& brush : scene.brushes) {
                EXPECT_NEAR(brush.low.z(),floor,.01);
                EXPECT_TRUE(std::any_of(brush.faces.cbegin(),brush.faces.cend(),[&](const auto& face) {
                    return face.inward.z() > .99999f && std::abs(face.distance-floor) < .01f;
                }));
            }
        }
        if (const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !dir.isEmpty()) {
            const bool cliff=shape->currentData().toInt()==int(BrushPrimitive::Cliff);
            EditorCamera camera;
            camera.yaw=72;
            camera.pitch=-24;
            camera.eye=QVector3D(0,0,28)-camera.forward()*224.f;
            QImage stone(2,2,QImage::Format_ARGB32);
            stone.fill(QColor(185,170,147));
            const auto name=scene.brushes.front().faces.front().texture;
            const auto image=renderMap(scene,camera,{640,360},{{name,stone}},-1,-1);
            EXPECT_TRUE(image.save(QDir(dir).filePath(rock ? "terrain-rock.png" : cliff ? "terrain-cliff.png" : "terrain-mountain.png")));
        }
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),original);
    }
}
TEST(MapEditor, PreviewEdgesClipAtNearAndFarPlanes) {
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.focalRatio = 1;
    camera.farClip = 10;
    EXPECT_FALSE(projectSegment({-3,1,0}, {0,1,0}, camera, {200,100}));
    EXPECT_FALSE(projectSegment({11,1,0}, {12,1,0}, camera, {200,100}));
    const auto line = projectSegment({20,1,0}, {-2,1,0}, camera, {200,100});
    ASSERT_TRUE(line);
    EXPECT_NEAR(line->x1(), -100, .001);
    EXPECT_NEAR(line->x2(), 80, .001);
}
constexpr QRgb stretchWireColor = qRgb(255,69,69);
QSet<int> previewPixels(QWidget* view, QRgb color = qRgb(255,211,107)) {
    const auto image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
    QSet<int> pixels;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.pixel(x,y) == color) pixels.insert(y*image.width()+x);
    return pixels;
}
TEST(MapEditor, FreehandTerrainHeightCanBeSetPerHandleAndReset) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before=draft.document().originalBytes();
    auto* top=editor->findChild<QWidget*>("topView");
    auto* camera=editor->findChild<QWidget*>("cameraView");
    auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
    auto* height=editor->findChild<QDoubleSpinBox*>("freehandPointHeight");
    ASSERT_NE(height,nullptr);
    shape->setCurrentText("自由画线");
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
    editor->findChild<QDoubleSpinBox*>("freehandWidth")->setValue(32);
    editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(44);
    QApplication::processEvents();
    editor->frame();
    auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
    QTest::mousePress(top,Qt::LeftButton,{},at(-88,-24));
    QTest::mouseMove(top,at(-36,20));
    QTest::mouseMove(top,at(24,28));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(88,-12));
    shape->setCurrentText("山体");
    QApplication::processEvents();
    ASSERT_TRUE(height->isVisible());
    EXPECT_FALSE(height->isEnabled());
    // Read the centres of the rendered handles after the terrain controls resize the pane.
    const auto ink=top->grab().toImage().convertToFormat(QImage::Format_RGB32);
    QList<QPoint> handles;
    for (int x=0; x<ink.width(); ++x) for (int y=0; y<ink.height(); ++y)
        if (ink.pixel(x,y)==qRgb(194,244,255) && (handles.isEmpty() || x-handles.last().x()>10)) {
            handles.append(QPoint(x+2,y+1));
            break;
        }
    ASSERT_EQ(handles.size(),4);
    QTest::mouseClick(top,Qt::LeftButton,{},handles[1]);
    ASSERT_TRUE(height->isEnabled());
    const auto automatic=camera->grab().toImage();
    auto* side=editor->findChild<QWidget*>("sideView");
    auto skyline=[&] {
        const auto pixels=previewPixels(side);
        return pixels.isEmpty() ? side->height() : *std::min_element(pixels.begin(),pixels.end())/side->width();
    };
    const int initialSkyline=skyline();
    height->setValue(100);
    EXPECT_NE(camera->grab().toImage(),automatic);
    EXPECT_LT(skyline(),initialSkyline-20);
    QTest::mouseClick(top,Qt::LeftButton,{},handles[2]);
    EXPECT_EQ(height->value(),0);
    height->setValue(24);
    shape->setCurrentText("岩壁");
    EXPECT_EQ(height->value(),24);
    QTest::mouseClick(top,Qt::LeftButton,{},handles[1]);
    EXPECT_EQ(height->value(),100);
    shape->setCurrentText("山体");
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) EXPECT_TRUE(window.grab().save(QDir(dir).filePath("ridge-point-heights.png")));
    dragPreview(top,handles[1],handles[1]+QPoint(-4,6));
    EXPECT_EQ(height->value(),100);
    height->setValue(0);
    QTest::mouseClick(top,Qt::LeftButton,{},handles[2]);
    EXPECT_EQ(height->value(),24);
    EXPECT_EQ(draft.document().originalBytes(),before);
    QTest::keyClick(top,Qt::Key_Return);
    ASSERT_TRUE(draft.document().originalBytes().contains("freehand-mountain"));
    EXPECT_FALSE(height->isVisible());
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(MapEditor, FreehandTerrainElevationHandlesDragUpAndDownBeforeCommit) {
    for (const QString shapeName : {QStringLiteral("山体"),QStringLiteral("岩壁")}) {
        Window window;
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1440,900);
        window.show();
        QApplication::processEvents();
        auto* editor=static_cast<MapEditor*>(window.centralWidget());
        auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        const auto before=draft.document().originalBytes();
        auto* top=editor->findChild<QWidget*>("topView");
        auto* elevation=editor->findChild<QWidget*>(shapeName=="山体" ? "frontView" : "sideView");
        auto* camera=editor->findChild<QWidget*>("cameraView");
        auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
        auto* height=editor->findChild<QDoubleSpinBox*>("freehandPointHeight");
        shape->setCurrentText("自由画线");
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
        editor->findChild<QDoubleSpinBox*>("freehandWidth")->setValue(32);
        editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(40);
        QApplication::processEvents();
        editor->frame();
        auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
        QTest::mousePress(top,Qt::LeftButton,{},at(-88,-36));
        QTest::mouseMove(top,at(-20,20));
        QTest::mouseMove(top,at(44,32));
        QTest::mouseRelease(top,Qt::LeftButton,{},at(88,12));
        shape->setCurrentText(shapeName);
        QApplication::processEvents();
        constexpr auto handleColor=qRgb(194,244,255);
        const auto dots=previewPixels(elevation,handleColor);
        ASSERT_FALSE(dots.isEmpty());
        // Start at the topmost visible automatic crest without selecting a point in plan.
        const int pixel=*std::min_element(dots.begin(),dots.end());
        const QPoint start(pixel%elevation->width(),pixel/elevation->width()+2);
        QTest::mouseClick(elevation,Qt::LeftButton,{},start);
        ASSERT_TRUE(height->isEnabled());
        EXPECT_EQ(height->value(),0);
        dragPreview(elevation,start,start+QPoint(18,0));
        EXPECT_EQ(height->value(),0);
        const auto planHandles=previewPixels(top,handleColor);
        const auto previous=camera->grab().toImage();
        QTest::mousePress(elevation,Qt::LeftButton,{},start);
        QTest::mouseMove(elevation,start+QPoint(20,-80));
        const double raised=height->value();
        EXPECT_GT(raised,40.);
        EXPECT_NE(camera->grab().toImage(),previous);
        QTest::mouseMove(elevation,start+QPoint(-18,-32));
        const double lowered=height->value();
        EXPECT_GT(lowered,0.);
        EXPECT_LT(lowered,raised);
        QTest::mouseRelease(elevation,Qt::LeftButton,{},start+QPoint(-18,-32));
        EXPECT_EQ(height->value(),lowered);
        EXPECT_EQ(previewPixels(top,handleColor),planHandles);
        EXPECT_EQ(draft.document().originalBytes(),before);
        const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty() && shapeName=="山体")
            EXPECT_TRUE(window.grab().save(QDir(dir).filePath("ridge-elevation-drag.png")));
        QTest::keyClick(elevation,Qt::Key_Return);
        ASSERT_NE(draft.document().originalBytes(),before);
        const auto scene=BrushScene::build(draft);
        bool foundDraggedHeight=false;
        for (const auto& brush : scene.brushes) for (const auto& face : brush.faces)
            for (const auto& vertex : face.vertices)
                if (std::abs(vertex.z()-lowered)<.02) foundDraggedHeight=true;
        EXPECT_TRUE(foundDraggedHeight);
        EXPECT_TRUE(previewPixels(elevation,handleColor).isEmpty());
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),before);
    }
}

QList<QPoint> terrainHandles(QWidget* view) {
    const auto image=view->grab().toImage().convertToFormat(QImage::Format_RGB32);
    QList<QPoint> dots;
    for (int y=0; y<image.height(); ++y) for (int x=0; x<image.width(); ++x) {
        if (image.pixel(x,y)!=qRgb(194,244,255)) continue;
        const QPoint p(x,y);
        if (std::none_of(dots.begin(),dots.end(),[&](QPoint q){return (q-p).manhattanLength()<12;}))
            dots.append(p+QPoint(0,2));
    }
    return dots;
}

class StrokeExtensionPreview : public testing::Test {
  protected:
    Window window;
    MapEditor* editor{};
    QWidget* top{};
    MapDraft* draft{};
    QByteArray original;
    QPoint at(int x,int y) const { return emptyFramePixel(top,x+32,y); }
    void SetUp() override {
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1440,900);
        window.show();
        QApplication::processEvents();
        editor=static_cast<MapEditor*>(window.centralWidget());
        auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        draft=studio->activeDraft();
        ASSERT_TRUE(draft->addBox({-64,-32,0},{0,32,64},"GRID"));
        original=draft->document().originalBytes();
        studio->refreshDraft();
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
        QApplication::processEvents();
        editor->frame();
        top=editor->findChild<QWidget*>("topView");
        ASSERT_TRUE(top);
        QTest::mouseClick(top,Qt::LeftButton,{},at(-32,-32));
        auto* extend=editor->findChild<QPushButton*>("extendSelectedStroke");
        ASSERT_TRUE(extend && extend->isVisible());
        extend->click();
    }
    void undo() { QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier); }
    void redo() { QTest::keyClick(top,Qt::Key_Y,Qt::ControlModifier); }
    bool hasExtensionWarning() const {
        const auto image=top->grab().toImage().convertToFormat(QImage::Format_RGB32);
        for (int y=0;y<image.height();++y) {
            const auto* row=reinterpret_cast<const QRgb*>(image.constScanLine(y));
            if (std::count(row,row+image.width(),qRgb(78,36,32))>40) return true;
        }
        return false;
    }
    void commit(int pieces) {
        ASSERT_EQ(draft->document().originalBytes(),original);
        QTest::keyClick(top,Qt::Key_Return);
        ASSERT_EQ(draft->document().entities().first().brushes.size(),1+pieces);
        editor->undo(false);
        EXPECT_EQ(draft->document().originalBytes(),original);
    }
};

TEST_F(StrokeExtensionPreview, WrongDirectionExplainsFailureUntilCorrected) {
    dragPreview(top,at(0,0),at(-40,0));
    EXPECT_TRUE(hasExtensionWarning());
    EXPECT_TRUE(strokeHint(window,"第一段没有向外"));
    if (const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !dir.isEmpty())
        EXPECT_TRUE(top->grab().save(QDir(dir).filePath("stroke-direction.png")));
    // Another tool hint can replace the text while the invalid stroke is still present.
    for (auto* label : window.findChildren<QLabel*>())
        if (label->text().contains("第一段没有向外")) label->setText("...");
    QTest::keyClick(top,Qt::Key_Return);
    EXPECT_TRUE(strokeHint(window,"第一段没有向外"));
    QTest::mouseClick(top,Qt::RightButton,{},at(-40,0));
    EXPECT_TRUE(hasExtensionWarning());
    EXPECT_EQ(draft->document().originalBytes(),original);
    dragPreview(top,at(-40,0),at(92,0));
    EXPECT_FALSE(hasExtensionWarning());
    EXPECT_FALSE(strokeHint(window,"第一段没有向外"));
    commit(1);
}

TEST_F(StrokeExtensionPreview, ShortStrokeAndMissedEdgeGiveDifferentAdvice) {
    QTest::mouseClick(top,Qt::LeftButton,{},at(0,0));
    EXPECT_TRUE(strokeHint(window,"笔画太短"));
    EXPECT_TRUE(hasExtensionWarning());
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_FALSE(hasExtensionWarning());
    dragPreview(top,at(44,0),at(92,0));
    EXPECT_TRUE(strokeHint(window,"竖直外侧端面"));
    EXPECT_TRUE(hasExtensionWarning());
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_FALSE(hasExtensionWarning());
    EXPECT_EQ(draft->document().originalBytes(),original);
}

TEST_F(StrokeExtensionPreview, ClosedPathExplainsWhyConfirmationIsBlocked) {
    QTest::mousePress(top,Qt::LeftButton,{},at(0,0));
    QTest::mouseMove(top,at(64,0));
    QTest::mouseMove(top,at(64,40));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(0,0));
    QTest::mouseClick(top,Qt::RightButton,{},at(64,40));
    EXPECT_TRUE(strokeHint(window,"续建需要开放路径"));
    EXPECT_TRUE(hasExtensionWarning());
    EXPECT_EQ(draft->document().originalBytes(),original);
}

TEST_F(StrokeExtensionPreview, ChangedDraftCannotCommitOldPreview) {
    dragPreview(top,at(0,0),at(92,0));
    ASSERT_TRUE(strokeHint(window,"续建预览"));
    ASSERT_TRUE(draft->addBox({-192,-32,0},{-128,32,64},"GRID"));
    const auto updated=draft->document().originalBytes();
    QTest::keyClick(top,Qt::Key_Return);
    EXPECT_TRUE(strokeHint(window,"草稿已改变，请重新选择固体"));
    EXPECT_TRUE(hasExtensionWarning());
    EXPECT_EQ(draft->document().originalBytes(),updated);
}

TEST_F(StrokeExtensionPreview, ShortSidewaysSlipOnPressStillJoinsTheCap) {
    QTest::mousePress(top,Qt::LeftButton,{},at(0,0));
    QTest::mouseMove(top,at(0,0)+QPoint(0,7));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(92,0));
    EXPECT_EQ(terrainHandles(top).size(),2);
    commit(1);
}

TEST_F(StrokeExtensionPreview, DeliberateSidewaysSegmentIsNotRemovedAndEscapeCancels) {
    QTest::mousePress(top,Qt::LeftButton,{},at(0,0));
    QTest::mouseMove(top,at(0,0)+QPoint(0,20));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(92,0));
    ASSERT_EQ(terrainHandles(top).size(),3);
    QTest::keyClick(top,Qt::Key_Return);
    EXPECT_EQ(draft->document().originalBytes(),original);
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_TRUE(terrainHandles(top).isEmpty());
    EXPECT_EQ(draft->document().originalBytes(),original);
}

TEST_F(StrokeExtensionPreview, TwoPointsAreEnoughAndDeleteCannotRemoveTheSource) {
    dragPreview(top,at(0,0),at(92,0));
    QTest::mouseClick(top,Qt::LeftButton,{},at(92,0));
    QTest::keyClick(top,Qt::Key_Delete);
    undo();
    commit(1);
}

TEST_F(StrokeExtensionPreview, InvalidBendCanBeUndoneAndRedoneWithoutLosingTheStroke) {
    QTest::mousePress(top,Qt::LeftButton,{},at(0,0));
    QTest::mouseMove(top,at(52,0));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(100,32));
    ASSERT_EQ(terrainHandles(top).size(),3);
    QTest::mousePress(top,Qt::LeftButton,{},at(52,0));
    for (int x : {40,20,-16}) QTest::mouseMove(top,at(x,0));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(-16,0));
    QTest::keyClick(top,Qt::Key_Return);
    ASSERT_EQ(draft->document().originalBytes(),original);
    undo();
    ASSERT_FALSE(terrainHandles(top).isEmpty());
    redo();
    QTest::keyClick(top,Qt::Key_Return);
    EXPECT_EQ(draft->document().originalBytes(),original);
    undo();
    commit(2);
}

TEST_F(StrokeExtensionPreview, LastValidDragSampleCannotBeCommittedAfterInvalidRelease) {
    dragPreview(top,at(0,0),at(88,0));
    QTest::mousePress(top,Qt::LeftButton,{},at(88,0));
    QTest::mouseMove(top,at(72,0));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(-12,0));
    QTest::keyClick(top,Qt::Key_Return);
    ASSERT_EQ(draft->document().originalBytes(),original);
    undo();
    commit(1);
}

TEST_F(StrokeExtensionPreview, DragUsesReleasePositionAndEscapeDropsTheWholePreview) {
    dragPreview(top,at(0,0),at(88,0));
    QTest::mousePress(top,Qt::LeftButton,{},at(88,0));
    QTest::mouseMove(top,at(72,0));
    QTest::keyClick(top,Qt::Key_Escape);
    QTest::mouseRelease(top,Qt::LeftButton,{},at(72,0));
    QTest::keyClick(top,Qt::Key_Return);
    EXPECT_TRUE(terrainHandles(top).isEmpty());
    ASSERT_EQ(draft->document().originalBytes(),original);
    dragPreview(top,at(0,0),at(88,0));
    QTest::mousePress(top,Qt::LeftButton,{},at(88,0));
    QTest::mouseMove(top,at(-12,0));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(104,0));
    QTest::keyClick(top,Qt::Key_Return);
    const auto built=BrushScene::build(*draft);
    ASSERT_EQ(built.brushes.size(),2);
    EXPECT_NEAR(built.brushes.last().high.x(),104,1);
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),original);
}

TEST_F(StrokeExtensionPreview, InsertDragDeleteAndBranchOnlyEditThePreview) {
    dragPreview(top,at(0,0),at(100,0));
    QTest::mouseClick(top,Qt::LeftButton,{},at(50,0));
    QTest::mouseDClick(top,Qt::LeftButton,{},at(50,0));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(50,0));
    ASSERT_EQ(terrainHandles(top).size(),2); // Two end handles plus the selected midpoint.
    dragPreview(top,at(50,0),at(50,24));
    QTest::keyClick(top,Qt::Key_Delete);
    ASSERT_EQ(draft->document().originalBytes(),original);
    EXPECT_EQ(terrainHandles(top).size(),2);
    undo();
    dragPreview(top,at(50,24),at(50,-20));
    redo();
    if (const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS"); !dir.isEmpty())
        EXPECT_TRUE(top->grab().save(QDir(dir).filePath("extension-bend.png")));
    QTest::keyClick(top,Qt::Key_Return);
    const auto scene = BrushScene::build(*draft);
    ASSERT_EQ(scene.brushes.size(),3);
    EXPECT_LT(scene.brushes.last().low.y(),-40);
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),original);
}

TEST(MapEditor, FreehandDoubleClickInsertsAndRaisesAPeakOnOpenAndClosingSegments) {
    for (bool closed : {false,true}) {
        SCOPED_TRACE(closed);
        Window window;
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1440,900);
        window.show();
        QApplication::processEvents();
        auto* editor=static_cast<MapEditor*>(window.centralWidget());
        auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        const auto before=draft.document().originalBytes();
        auto* top=editor->findChild<QWidget*>("topView");
        auto* side=editor->findChild<QWidget*>("frontView");
        auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
        auto* height=editor->findChild<QDoubleSpinBox*>("freehandPointHeight");
        shape->setCurrentText("自由画线");
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
        editor->findChild<QDoubleSpinBox*>("freehandWidth")->setValue(24);
        editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(40);
        QApplication::processEvents();
        editor->frame();
        auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
        QTest::mousePress(top,Qt::LeftButton,{},at(-88,-32));
        if (closed) {
            QTest::mouseMove(top,at(-88,48));
            QTest::mouseMove(top,at(88,48));
            QTest::mouseMove(top,at(88,-32));
        }
        QTest::mouseRelease(top,Qt::LeftButton,{},closed ? at(-88,-32) : at(88,-32));
        shape->setCurrentText(closed ? "岩壁" : "山体");
        QApplication::processEvents();

        auto blueHandles=[&] { return terrainHandles(top); };
        const auto original=blueHandles();
        ASSERT_EQ(original.size(),closed ? 4 : 2);
        const QPoint left=original[original.size()-2], right=original.last();
        ASSERT_LT(left.x(),right.x());
        const QPoint middle=(left+right)/2;
        auto doubleClick=[&](QPoint p) {
            QTest::mouseClick(top,Qt::LeftButton,{},p);
            QTest::mouseDClick(top,Qt::LeftButton,{},p);
            QTest::mouseRelease(top,Qt::LeftButton,{},p);
        };
        doubleClick(middle+QPoint(0,30));
        EXPECT_EQ(blueHandles().size(),original.size());
        if (closed) {
            QTest::mouseClick(top,Qt::LeftButton,{},left);
            height->setValue(32);
            QTest::mouseClick(top,Qt::LeftButton,{},right);
            height->setValue(64);
        }
        doubleClick(middle);
        ASSERT_TRUE(height->isEnabled());
        EXPECT_NEAR(height->value(),closed ? 48. : 0.,1.);
        EXPECT_EQ(blueHandles().size(),original.size()); // The inserted handle is yellow.
        doubleClick(middle);
        EXPECT_EQ(blueHandles().size(),original.size());

        // Locate the solid yellow selection disc among the thin yellow elevation edges.
        const auto image=side->grab().toImage().convertToFormat(QImage::Format_RGB32);
        QPoint selected;
        for (int y=4; y<image.height()-4 && selected.isNull(); ++y) for (int x=4; x<image.width()-4; ++x) {
            auto yellow=[&](int dx,int dy){return image.pixel(x+dx,y+dy)==qRgb(255,211,107);};
            if (yellow(0,0) && yellow(-3,-3) && yellow(3,-3) && yellow(-3,3) && yellow(3,3)) {
                selected=QPoint(x,y);
                break;
            }
        }
        ASSERT_FALSE(selected.isNull());
        dragPreview(side,selected,selected-QPoint(0,88));
        const double peak=height->value();
        ASSERT_GT(peak,64.);
        QTest::mouseClick(top,Qt::LeftButton,{},left);
        EXPECT_EQ(height->value(),closed ? 32. : 0.);
        QTest::mouseClick(top,Qt::LeftButton,{},right);
        EXPECT_EQ(height->value(),closed ? 64. : 0.);
        QTest::mouseClick(top,Qt::LeftButton,{},middle);
        EXPECT_EQ(height->value(),peak);
        EXPECT_EQ(draft.document().originalBytes(),before);
        const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty() && !closed)
            EXPECT_TRUE(window.grab().save(QDir(dir).filePath("inserted-ridge-peak.png")));
        QTest::keyClick(side,Qt::Key_Return);
        const auto scene=BrushScene::build(draft);
        double highest=0;
        for (const auto& brush : scene.brushes) highest=std::max(highest,double(brush.high[2]));
        EXPECT_NEAR(highest,peak,.02);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),before);
    }
}

TEST(MapEditor, FreehandDeleteReconnectsPeakNeighboursAndKeepsTheirHeights) {
    // The wide rectangle would leave a triangle with an invalid inner bend after deletion.
    for (auto [closed,halfWidth] : {std::pair{false,48},std::pair{true,48},std::pair{true,88}}) {
        SCOPED_TRACE(closed);
        SCOPED_TRACE(halfWidth);
        Window window;
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1440,900);
        window.show();
        QApplication::processEvents();
        auto* editor=static_cast<MapEditor*>(window.centralWidget());
        auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        const auto before=draft.document().originalBytes();
        auto* top=editor->findChild<QWidget*>("topView");
        auto* side=editor->findChild<QWidget*>("frontView");
        auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
        auto* height=editor->findChild<QDoubleSpinBox*>("freehandPointHeight");
        shape->setCurrentText("自由画线");
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
        editor->findChild<QDoubleSpinBox*>("freehandWidth")->setValue(12);
        editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(40);
        QApplication::processEvents();
        editor->frame();
        auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
        QTest::mousePress(top,Qt::LeftButton,{},at(-halfWidth,-32));
        QTest::mouseMove(top,at(-halfWidth,48));
        QTest::mouseMove(top,at(halfWidth,48));
        QTest::mouseMove(top,at(halfWidth,-32));
        QTest::mouseRelease(top,Qt::LeftButton,{},closed ? at(-halfWidth,-32) : at(halfWidth,-32));
        shape->setCurrentText(closed ? "岩壁" : "山体");
        QApplication::processEvents();
        QTest::keyClick(top,Qt::Key_Delete);
        const auto dots=terrainHandles(top);
        ASSERT_EQ(dots.size(),4);
        // Pixel scan order is top-left, top-right, bottom-left, bottom-right.
        const QPoint peak=closed ? dots[2] : dots[0];
        const QPoint a=closed ? dots[0] : dots[2], b=closed ? dots[3] : dots[1];
        for (auto [p,h] : {std::pair{peak,84},std::pair{a,32},std::pair{b,64}}) {
            QTest::mouseClick(top,Qt::LeftButton,{},p);
            height->setValue(h);
        }
        // Keep the 84-unit peak inside the elevation view before picking its topmost handle.
        const auto zoomAnchor = side->rect().center();
        QWheelEvent zoomOut(zoomAnchor, side->mapToGlobal(zoomAnchor), {}, {0,-240}, {}, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(side, &zoomOut);
        const auto sideDots=terrainHandles(side);
        ASSERT_FALSE(sideDots.isEmpty());
        QTest::mouseClick(side,Qt::LeftButton,{},sideDots.first());
        ASSERT_EQ(height->value(),84);
        QTest::keyClick(side,Qt::Key_Delete);
        if (halfWidth==88) {
            EXPECT_TRUE(height->isEnabled());
            EXPECT_EQ(height->value(),84);
            EXPECT_EQ(terrainHandles(top).size(),3); // Three blue handles plus the selected peak.
            QTest::keyClick(side,Qt::Key_Escape);
            EXPECT_EQ(draft.document().originalBytes(),before);
            continue;
        }
        ASSERT_FALSE(height->isEnabled());
        ASSERT_EQ(terrainHandles(top).size(),3);
        EXPECT_EQ(draft.document().originalBytes(),before);

        if (closed) {
            QTest::keyClick(side,Qt::Key_Z,Qt::ControlModifier);
            ASSERT_EQ(height->value(),84.);
            QTest::keyClick(side,Qt::Key_Y,Qt::ControlModifier);
            ASSERT_FALSE(height->isEnabled());
        }
        // Splitting the new diagonal halfway must interpolate the two surviving heights.
        const auto middle=(a+b)/2;
        QTest::mouseDClick(top,Qt::LeftButton,{},middle);
        QTest::mouseRelease(top,Qt::LeftButton,{},middle);
        ASSERT_TRUE(height->isEnabled());
        EXPECT_NEAR(height->value(),48,1);
        QTest::keyClick(top,Qt::Key_Delete);
        ASSERT_EQ(terrainHandles(top).size(),3);
        if (!closed) {
            QTest::mouseClick(top,Qt::LeftButton,{},dots[3]);
            QTest::keyClick(top,Qt::Key_Delete);
            ASSERT_EQ(terrainHandles(top).size(),2);
        }
        QTest::mouseClick(top,Qt::LeftButton,{},a);
        EXPECT_EQ(height->value(),32);
        QTest::mouseClick(top,Qt::LeftButton,{},b);
        EXPECT_EQ(height->value(),64);
        QTest::keyClick(top,Qt::Key_Delete); // A line needs two points and a loop needs three.
        EXPECT_TRUE(height->isEnabled());
        EXPECT_EQ(height->value(),64);
        EXPECT_EQ(draft.document().originalBytes(),before);
        QTest::keyClick(top,Qt::Key_Return);
        const auto scene=BrushScene::build(draft);
        ASSERT_FALSE(scene.brushes.isEmpty());
        double highest=0;
        for (const auto& brush : scene.brushes) highest=std::max(highest,double(brush.high[2]));
        EXPECT_NEAR(highest,64,.02);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),before);
    }
}

TEST(MapEditor, FreehandPerspectiveDragLeavesDraftEmpty) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    editor->findChild<QComboBox*>("brushPrimitive")->setCurrentText("自由画线");
    QApplication::processEvents();
    editor->frame();
    const auto original=draft.document().originalBytes();
    auto* camera=editor->findChild<QWidget*>("cameraView");
    const auto center=camera->rect().center();
    QTest::mousePress(camera,Qt::LeftButton,{},center-QPoint(45,0));
    QTest::mouseMove(camera,center+QPoint(0,15));
    QTest::mouseRelease(camera,Qt::LeftButton,{},center+QPoint(45,0));
    EXPECT_TRUE(terrainHandles(editor->findChild<QWidget*>("topView")).isEmpty());
    QTest::keyClick(camera,Qt::Key_Return);
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, FreehandPreviewUndoRestoresDeletedPeakAndGroupsDrags) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before=draft.document().originalBytes();
    auto* top=editor->findChild<QWidget*>("topView");
    auto* side=editor->findChild<QWidget*>("frontView");
    auto* camera=editor->findChild<QWidget*>("cameraView");
    auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
    auto* height=editor->findChild<QDoubleSpinBox*>("freehandPointHeight");
    auto* width=editor->findChild<QDoubleSpinBox*>("freehandWidth");
    shape->setCurrentText("自由画线");
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
    width->setValue(24);
    editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(40);
    QApplication::processEvents();
    editor->frame();
    auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
    QTest::mousePress(top,Qt::LeftButton,{},at(-88,-28));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(88,-28));
    shape->setCurrentText("山体");
    QApplication::processEvents();
    const auto ends=terrainHandles(top);
    ASSERT_EQ(ends.size(),2);
    const auto middle=(ends[0]+ends[1])/2;
    auto undo=[&] {QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);};
    auto redo=[&] {QTest::keyClick(top,Qt::Key_Y,Qt::ControlModifier);};
    auto mesh=[&] {return camera->grab().toImage();};
    undo(); // Exhausted preview history leaves the preview in place.
    ASSERT_EQ(terrainHandles(top),ends);
    QTest::mouseDClick(top,Qt::LeftButton,{},middle);
    QTest::mouseRelease(top,Qt::LeftButton,{},middle);
    ASSERT_TRUE(height->isEnabled());
    EXPECT_EQ(height->value(),0.);
    const auto automatic=mesh();
    QTest::keyClick(top,Qt::Key_Delete);
    ASSERT_FALSE(height->isEnabled());
    undo();
    ASSERT_TRUE(height->isEnabled());
    EXPECT_EQ(height->value(),0.);
    EXPECT_EQ(mesh(),automatic);
    height->setValue(72);
    const auto beforeMove=mesh();
    QTest::mousePress(top,Qt::LeftButton,{},middle);
    for (int i : {1,2,3,4}) QTest::mouseMove(top,middle+QPoint(i*5,-i*7));
    QTest::mouseRelease(top,Qt::LeftButton,{},middle+QPoint(20,-28));
    const auto moved=mesh();
    ASSERT_NE(moved,beforeMove);
    QTest::mouseClick(top,Qt::LeftButton,{},ends[0]);
    const auto sidePoints=terrainHandles(side);
    ASSERT_FALSE(sidePoints.isEmpty());
    const auto summit=sidePoints.first();
    QTest::mousePress(side,Qt::LeftButton,{},summit);
    ASSERT_EQ(height->value(),72.);
    for (int i : {1,2,3}) QTest::mouseMove(side,summit+QPoint(0,-i*8));
    QTest::mouseRelease(side,Qt::LeftButton,{},summit-QPoint(0,24));
    const double raised=height->value();
    ASSERT_GT(raised,72.);
    const auto beforeDelete=mesh();
    QTest::keyClick(side,Qt::Key_Delete);
    ASSERT_FALSE(height->isEnabled());
    const auto afterDelete=mesh();
    QTest::keyClick(side,Qt::Key_Z,Qt::ControlModifier);
    ASSERT_TRUE(height->isEnabled());
    EXPECT_EQ(height->value(),raised);
    EXPECT_EQ(mesh(),beforeDelete);
    redo();
    EXPECT_FALSE(height->isEnabled());
    EXPECT_EQ(mesh(),afterDelete);
    undo();
    undo();
    EXPECT_EQ(height->value(),72.);
    EXPECT_EQ(mesh(),moved);
    undo();
    EXPECT_EQ(mesh(),beforeMove);
    undo();
    EXPECT_EQ(height->value(),0.);
    undo();
    EXPECT_EQ(terrainHandles(top),ends);
    EXPECT_FALSE(height->isEnabled());
    redo();
    ASSERT_TRUE(height->isEnabled());
    height->setValue(88);
    redo(); // A new edit discarded the former redo branch.
    EXPECT_EQ(height->value(),88.);
    const auto mountain=mesh();
    editor->findChild<QPushButton*>("rerollShape")->click();
    undo();
    EXPECT_EQ(mesh(),mountain);
    shape->setCurrentText("岩壁");
    width->setValue(32);
    undo();
    EXPECT_EQ(width->value(),24.);
    EXPECT_EQ(shape->currentText(),"岩壁");
    undo();
    EXPECT_EQ(shape->currentText(),"山体");
    EXPECT_EQ(mesh(),mountain);
    EXPECT_EQ(draft.document().originalBytes(),before);
    QTest::keyClick(top,Qt::Key_Return);
    const auto committed=draft.document().originalBytes();
    ASSERT_NE(committed,before);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
    shape->setCurrentText("自由画线");
    QApplication::processEvents();
    editor->frame();
    QTest::mousePress(top,Qt::LeftButton,{},at(-64,8));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(64,8));
    shape->setCurrentText("岩壁");
    undo();
    redo();
    EXPECT_EQ(terrainHandles(top).size(),2);
    EXPECT_EQ(draft.document().originalBytes(),before);
    QTest::keyClick(top,Qt::Key_Escape);
    editor->undo(true);
    EXPECT_EQ(draft.document().originalBytes(),committed);
}

TEST(MapEditor, FreehandRidgeDoubleClickReopensOriginalControlsAfterGenerationAndReload) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    QTemporaryDir dir;
    QFile source(dir.filePath("source.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    source.write(emptyMap());
    source.close();
    ASSERT_TRUE(studio->openMap(source.fileName()));
    auto& draft=*studio->activeDraft();
    auto* top=editor->findChild<QWidget*>("topView");
    auto* camera=editor->findChild<QWidget*>("cameraView");
    auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
    auto* height=editor->findChild<QDoubleSpinBox*>("freehandPointHeight");
    auto* width=editor->findChild<QDoubleSpinBox*>("freehandWidth");
    shape->setCurrentText("自由画线");
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
    width->setValue(36);
    QApplication::processEvents();
    editor->frame();
    auto at=[&](int x,int y){return emptyFramePixel(top,x,y);};
    QTest::mousePress(top,Qt::LeftButton,{},at(-88,-20));
    QTest::mouseMove(top,at(0,16));
    QTest::mouseRelease(top,Qt::LeftButton,{},at(88,-20));
    shape->setCurrentText("山体");
    QApplication::processEvents();
    auto dots=terrainHandles(top);
    ASSERT_EQ(dots.size(),3);
    QTest::mouseClick(top,Qt::LeftButton,{},dots.first());
    height->setValue(80);
    const auto offset=dots.first()-top->rect().center();
    QTest::keyClick(top,Qt::Key_Return);
    const auto before=draft.document().originalBytes();
    const auto revision=draft.revision();
    ASSERT_TRUE(before.contains("GAMS-RIDGE-V1"));
    auto twice=[](QWidget* view,QPoint p) {
        QTest::mouseClick(view,Qt::LeftButton,{},p);
        QTest::mouseDClick(view,Qt::LeftButton,{},p);
        QTest::mouseRelease(view,Qt::LeftButton,{},p);
        QApplication::processEvents();
    };
    twice(top,top->rect().center()+offset);
    dots=terrainHandles(top);
    ASSERT_EQ(dots.size(),3);
    QTest::mouseClick(top,Qt::LeftButton,{},dots.first());
    ASSERT_EQ(height->value(),80.);
    height->setValue(112);
    EXPECT_EQ(draft.document().originalBytes(),before);
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_EQ(draft.revision(),revision);
    EXPECT_EQ(draft.document().originalBytes(),before);
    auto path=dir.filePath("saved-ridge.map");
    const auto save=PendingMapCopy::prepare(draft,draft.revision(),path);
    ASSERT_TRUE(save);
    ASSERT_TRUE(save.value()->publish(draft));
    ASSERT_TRUE(studio->openMap(path));
    editor->frame();
    auto& loaded=*studio->activeDraft();
    twice(camera,camera->rect().center());
    dots=terrainHandles(top);
    ASSERT_EQ(dots.size(),3);
    QTest::mouseClick(top,Qt::LeftButton,{},dots.first());
    ASSERT_EQ(height->value(),80.);
    EXPECT_EQ(width->value(),36.);
    height->setValue(104);
    QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
    EXPECT_EQ(height->value(),80.);
    height->setValue(112);
    const auto dirOut=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dirOut.isEmpty()) EXPECT_TRUE(window.grab().save(QDir(dirOut).filePath("reopened-ridge.png")));
    QTest::keyClick(top,Qt::Key_Return);
    StoredRidge updated;
    ASSERT_TRUE(loaded.readRidge(loaded.entityIdAt(0),1,updated));
    EXPECT_EQ(updated.stroke.pointHeights[1],112.);
    EXPECT_EQ(loaded.document().entities()[0].brushes.size(),updated.count);
    editor->undo(false);
    EXPECT_EQ(loaded.document().originalBytes(),before);
}

TEST(MapEditor, FreehandPathCanSwitchBetweenMountainAndCliffBeforeCommit) {
    Window window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto original=draft.document().originalBytes();
    auto* top=editor->findChild<QWidget*>("topView");
    auto* camera=editor->findChild<QWidget*>("cameraView");
    auto* shape=editor->findChild<QComboBox*>("brushPrimitive");
    auto* width=editor->findChild<QDoubleSpinBox*>("freehandWidth");
    auto* depth=editor->findChild<QDoubleSpinBox*>("primitiveThickness");
    auto* detail=editor->findChild<QSpinBox*>("primitiveSides");
    for (bool commit : {false,true}) {
        shape->setCurrentText("自由画线");
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("4");
        width->setValue(48);
        depth->setValue(44);
        QApplication::processEvents();
        editor->frame();
        auto at=[&](int x,int y){ return emptyFramePixel(top,x,y); };
        QTest::mousePress(top,Qt::LeftButton,{},at(-88,-24));
        QTest::mouseMove(top,at(-36,20));
        QTest::mouseMove(top,at(24,28));
        QTest::mouseRelease(top,Qt::LeftButton,{},at(88,-12));
        shape->setCurrentText("山体");
        detail->setValue(12);
        QApplication::processEvents();
        EXPECT_TRUE(width->isVisible());
        // The wrapping status label can resize the pane; compare the same camera-centred region.
        auto terrainImage=[&] {
            const auto image=camera->grab().toImage();
            return image.copy(image.width()/2-200,image.height()/2-120,400,240);
        };
        const auto mountain=terrainImage();
        auto capture=[&](const char* name) {
            const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
            if (!dir.isEmpty()) EXPECT_TRUE(camera->grab().save(QDir(dir).filePath(name)));
        };
        if (commit) capture("path-mountain.png");
        shape->setCurrentText("岩壁");
        QApplication::processEvents();
        EXPECT_NE(terrainImage(),mountain);
        if (commit) capture("path-cliff.png");
        shape->setCurrentText("山体");
        QApplication::processEvents();
        EXPECT_EQ(terrainImage(),mountain);
        shape->setCurrentText("岩壁");
        EXPECT_EQ(draft.document().originalBytes(),original);
        if (commit) {
            QTest::keyClick(top,Qt::Key_Return);
            ASSERT_TRUE(draft.document().originalBytes().contains("freehand-cliff"));
            EXPECT_GT(BrushScene::build(draft).brushes.size(),24);
            editor->undo(false);
        } else QTest::keyClick(top,Qt::Key_Escape);
        EXPECT_FALSE(width->isVisible());
        EXPECT_EQ(draft.document().originalBytes(),original);
    }
}
TEST(MapEditor, FreehandShowsPenAndSolidInAllViewsBeforeRelease) {
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    for (bool dragSelection : {true,false}) {
        SCOPED_TRACE(dragSelection);
        prefs.setValue("editor/render/dragSelection",dragSelection);
        Window window;
        window.setAttribute(Qt::WA_DontShowOnScreen);
        window.resize(1440,900);
        window.show();
        QApplication::processEvents();
        auto* editor=static_cast<MapEditor*>(window.centralWidget());
        auto& draft=*static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
        const auto original=draft.document().originalBytes();
        auto* top=editor->findChild<QWidget*>("topView");
        auto* camera=editor->findChild<QWidget*>("cameraView");
        auto* front=editor->findChild<QWidget*>("frontView");
        auto* side=editor->findChild<QWidget*>("sideView");
        editor->findChild<QComboBox*>("brushPrimitive")->setCurrentText("自由画线");
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
        editor->findChild<QDoubleSpinBox*>("freehandWidth")->setValue(32);
        editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(48);
        QApplication::processEvents(); // Let the freehand controls settle the viewport layout before framing.
        editor->frame();
        auto at=[&](int x,int y) {return emptyFramePixel(top,x,y);};
        const QPoint start=at(-64,-32), end=at(48,-32);
        constexpr QRgb ink=qRgb(88,231,255);
        QTest::mousePress(top,Qt::LeftButton,{},start);
        EXPECT_FALSE(previewPixels(top,ink).isEmpty());
        QTest::mouseMove(top,start+QPoint(4,0));
        EXPECT_GT(previewPixels(top,ink).size(),10);
        QTest::mouseMove(top,end);
        ASSERT_TRUE(QTest::qWaitFor([&]{return previewPixels(camera).size()>30;}));
        for (auto* view : {top,front,side,camera}) EXPECT_GT(previewPixels(view).size(),20);
        // A centreline alone cannot reach either side of the 32-unit-wide wall.
        const auto outline=previewPixels(top);
        auto nearOutline=[&](QPoint p) {
            for (int dy=-2;dy<=2;++dy) for (int dx=-2;dx<=2;++dx)
                if (outline.contains((p.y()+dy)*top->width()+p.x()+dx)) return true;
            return false;
        };
        EXPECT_TRUE(nearOutline(at(0,-48)));
        EXPECT_TRUE(nearOutline(at(0,-16)));
        const auto straight=previewPixels(camera);
        QTest::mouseMove(top,at(48,32));
        ASSERT_TRUE(QTest::qWaitFor([&]{return previewPixels(camera)!=straight;}));
        const auto corner=previewPixels(camera);
        QTest::mouseMove(top,at(-64,32));
        ASSERT_TRUE(QTest::qWaitFor([&]{return previewPixels(camera)!=corner;}));
        const auto open=previewPixels(camera);
        const auto closePoint=at(-64,-32);
        QTest::mouseMove(top,closePoint);
        // The closed solid already agrees with the subsequent release frame.
        ASSERT_TRUE(QTest::qWaitFor([&]{return previewPixels(camera)!=open && !previewPixels(camera).isEmpty();}));
        QApplication::processEvents();
        const auto closed=previewPixels(camera);
        if (dragSelection && !qEnvironmentVariableIsEmpty("GAMS_LAYOUT_SCREENSHOTS"))
            EXPECT_TRUE(window.grab().save(QDir(qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS")).filePath("freehand-held.png")));
        EXPECT_EQ(draft.document().originalBytes(),original);
        QTest::mouseRelease(top,Qt::LeftButton,{},closePoint);
        EXPECT_EQ(previewPixels(camera),closed);
        EXPECT_TRUE(previewPixels(top,ink).isEmpty());
        auto* mode = editor->findChild<QComboBox*>("freehandMode");
        auto* seams = editor->findChild<QCheckBox*>("freehandSeams");
        auto* smooth = editor->findChild<QSpinBox*>("freehandSmoothing");
        ASSERT_TRUE(mode && seams && smooth);
        EXPECT_FALSE(seams->isChecked());
        const auto cleanRing = camera->grab().toImage();
        if (dragSelection && !qEnvironmentVariableIsEmpty("GAMS_LAYOUT_SCREENSHOTS"))
            EXPECT_TRUE(window.grab().save(QDir(qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS")).filePath("freehand-editable-ring.png")));
        seams->setChecked(true);
        EXPECT_NE(camera->grab().toImage(),cleanRing);
        seams->setChecked(false);
        EXPECT_EQ(camera->grab().toImage(),cleanRing);
        mode->setCurrentText("填满轮廓");
        EXPECT_NE(previewPixels(camera),closed);
        mode->setCurrentText("沿线成墙");
        EXPECT_EQ(previewPixels(camera),closed);
        QTest::mousePress(top,Qt::LeftButton,{},end);
        QTest::mouseMove(top,at(96,-16));
        QTest::mouseRelease(top,Qt::LeftButton,{},at(96,-16));
        const auto edited = previewPixels(camera);
        EXPECT_NE(edited,closed);
        EXPECT_TRUE(mode->isEnabled());
        smooth->setValue(100);
        EXPECT_NE(previewPixels(camera),edited);
        smooth->setValue(0);
        EXPECT_EQ(previewPixels(camera),edited);
        EXPECT_EQ(draft.document().originalBytes(),original);
        QTest::mouseClick(camera,Qt::RightButton);
        const auto editedScene = BrushScene::build(draft);
        ASSERT_FALSE(editedScene.brushes.isEmpty());
        EXPECT_TRUE(std::any_of(editedScene.brushes.begin(),editedScene.brushes.end(),
                                [](const auto& brush){ return brush.high.x() >= 96; }));
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),original);
        editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
        QTest::keyClick(top,Qt::Key_Escape);
        QTest::mousePress(top,Qt::LeftButton,{},start);
        QTest::mouseMove(top,at(48,32));
        ASSERT_TRUE(QTest::qWaitFor([&]{return !previewPixels(camera).isEmpty();}));
        const auto firstLeg=previewPixels(camera);
        QTest::mouseMove(top,at(-64,32));
        QTest::mouseMove(top,end); // Crossing the first leg must still produce a solid preview.
        ASSERT_TRUE(QTest::qWaitFor([&]{
            const auto crossed=previewPixels(camera);
            return !crossed.isEmpty() && crossed!=firstLeg;
        }));
        EXPECT_GT(previewPixels(top,ink).size(),30);
        QTest::mouseMove(top,end+QPoint(4,0)); // Cancel with another refresh queued.
        QTest::keyClick(top,Qt::Key_Escape);
        QTest::mouseRelease(top,Qt::LeftButton,{},end);
        QTest::qWait(35);
        EXPECT_TRUE(previewPixels(top,ink).isEmpty());
        EXPECT_TRUE(previewPixels(camera).isEmpty());
        EXPECT_EQ(draft.document().originalBytes(),original);
    }
}
TEST(MapEditor, SphereSegmentsProduceOneEditableBrushAtEverySetting) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    qsizetype previousFaces = 0;
    for (int segments = 3; segments <= 32; ++segments) {
        SCOPED_TRACE(segments);
        auto result = draft.addPrimitive(BrushPrimitive::Sphere, {-64,-48,-32}, {64,48,32},
                                         segments % 3, segments, "GRID");
        ASSERT_TRUE(result) << result.error().message.toStdString();
        auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(),1);
        const auto& brush = scene.brushes.first();
        const auto recognized = BrushReshape::identifyPrimitive(draft,scene,{{brush.entity,brush.index}},false);
        ASSERT_TRUE(recognized);
        EXPECT_EQ(recognized->segments,segments);
        EXPECT_EQ(recognized->axis,segments % 3);
        EXPECT_GT(brush.faces.size(),previousFaces);
        previousFaces = brush.faces.size();
        EXPECT_LE(brush.faces.size(),128);
        EXPECT_LT((brush.low-QVector3D(-64,-48,-32)).length(),.02f);
        EXPECT_LT((brush.high-QVector3D(64,48,32)).length(),.02f);
        ASSERT_TRUE(draft.undo());
    }
}
TEST(MapEditor, SelectedSpherePreviewsInFourViewsAndOnlyEnterReplacesIt) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Sphere,{-64,-48,-32},{64,48,32},2,8,"STONE"));
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->frame();
    auto* xy = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* sides = editor->findChild<QSpinBox*>("selectedPrimitiveSegments");
    QTest::mouseClick(xy,Qt::LeftButton,{},xy->rect().center());
    ASSERT_TRUE(sides && sides->isVisible() && sides->isEnabled());
    ASSERT_EQ(sides->value(),8);
    const auto original = draft.document().originalBytes();
    const auto revision = draft.revision();
    const QList<QWidget*> views{xy,camera,editor->findChild<QWidget*>("frontView"),editor->findChild<QWidget*>("sideView")};
    sides->setValue(12);
    const auto coarse = previewPixels(camera);
    sides->setValue(24);
    EXPECT_NE(coarse,previewPixels(camera));
    for (auto* view : views) EXPECT_GT(previewPixels(view).size(),20);
    EXPECT_EQ(draft.document().originalBytes(),original);
    QTest::keyClick(sides,Qt::Key_Escape);
    for (auto* view : views) EXPECT_TRUE(previewPixels(view).isEmpty());
    EXPECT_EQ(sides->value(),8);
    EXPECT_EQ(draft.revision(),revision);
    sides->setValue(16);
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_EQ(sides->value(),8);
    sides->setValue(24);
    QTest::keyClick(sides,Qt::Key_Return);
    QTest::keyClick(camera,Qt::Key_Return);
    EXPECT_EQ(draft.revision(),revision+1);
    ASSERT_TRUE(sides->isVisible());
    EXPECT_EQ(sides->value(),24);
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),1);
    EXPECT_EQ(scene.brushes.first().faces.size(),96);
    EXPECT_LT((scene.brushes.first().low-QVector3D(-64,-48,-32)).length(),.02f);
    EXPECT_LT((scene.brushes.first().high-QVector3D(64,48,32)).length(),.02f);
    for (const auto& face : scene.brushes.first().faces) EXPECT_EQ(face.texture,"STONE");
    for (auto* view : views) EXPECT_TRUE(previewPixels(view).isEmpty());
    sides->setValue(12);
    QTest::mouseClick(xy,Qt::LeftButton,{},xy->rect().center());
    QTest::keyClick(xy,Qt::Key_Enter);
    EXPECT_EQ(draft.revision(),revision+2);
    editor->undo(false);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}
TEST(MapEditor, ResegmentReopenedTransformedSpherePreservesOwnerGroupAndOtherBrush) {
    MapDraft seed(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(seed.addBox({0,0,0},{32,32,32},"PLAIN"));
    ASSERT_TRUE(seed.addPrimitive(BrushPrimitive::Sphere,{-32,-48,-64},{32,48,64},1,11,"BRICK"));
    auto binding = gams::fixtures::bindBrush(seed, 0,1,"func_wall");
    ASSERT_TRUE(binding);
    const auto owner = binding.value().first;
    const auto group = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(seed,BrushScene::build(seed),{{0,0},{owner,0}},group));
    ComponentTransform transform;
    transform.degrees = {0,0,30};
    transform.offset = {64,24,-16};
    transform.lockScale = transform.lockMove = false;
    ASSERT_TRUE(BrushSelection::transformComponents(seed,BrushScene::build(seed),{{owner,0}},transform));
    MapDraft reopened(MapDocument::parse(seed.document().originalBytes()).value());
    const auto original = reopened.document().originalBytes();
    auto scene = BrushScene::build(reopened);
    ASSERT_EQ(scene.brushes.size(),2);
    EXPECT_FALSE(BrushReshape::identifyPrimitive(reopened,scene,{{scene.brushes.first().entity,0}},false));
    auto& old = scene.brushes.last();
    auto sphere = BrushReshape::identifyPrimitive(reopened,scene,{{old.entity,old.index}},false);
    ASSERT_TRUE(sphere);
    EXPECT_EQ(sphere->segments,11);
    auto preview = BrushReshape::resegmentPrimitive(reopened,scene,*sphere,16);
    ASSERT_TRUE(preview);
    EXPECT_EQ(reopened.document().originalBytes(),original);
    ASSERT_TRUE(preview.value().commit(reopened));
    EXPECT_FALSE(preview.value().commit(reopened));
    auto after = BrushScene::build(reopened);
    ASSERT_EQ(after.brushes.size(),2);
    const auto& box = reopened.document().entities().first().brushes.first();
    EXPECT_EQ(reopened.document().view(box.span),seed.document().view(seed.document().entities().first().brushes.first().span));
    EXPECT_EQ(after.brushes.last().entity,old.entity);
    EXPECT_EQ(after.brushes.last().group,group);
    auto changed = BrushReshape::identifyPrimitive(reopened,after,{{old.entity,old.index}},false);
    ASSERT_TRUE(changed);
    EXPECT_EQ(changed->segments,16);
    ASSERT_TRUE(reopened.undo());
    EXPECT_EQ(reopened.document().originalBytes(),original);
}
TEST(MapEditor, SelectedPrimitiveSegmentsPreviewCancelApplyAndUndoInFourViews) {
    for (auto shape :
         {BrushPrimitive::Cylinder, BrushPrimitive::Cone, BrushPrimitive::Rock, BrushPrimitive::Arch}) {
        SCOPED_TRACE(primitiveTag(shape));
        Window window;
        window.show();
        QApplication::processEvents();
        auto* editor = static_cast<MapEditor*>(window.centralWidget());
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        auto& draft = *studio->activeDraft();
        ASSERT_TRUE(draft.addPrimitive(shape, {-64, -48, -32}, {64, 48, 32}, 2, 8, "STONE"));
        studio->refreshDraft();
        editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
        editor->frame();
        auto* top = editor->findChild<QWidget*>("topView");
        auto* camera = editor->findChild<QWidget*>("cameraView");
        const QList<QWidget*> views{top, camera, editor->findChild<QWidget*>("frontView"),
                                    editor->findChild<QWidget*>("sideView")};
        QTest::mouseClick(top, Qt::LeftButton, {},
                          emptyFramePixel(top, 0, shape == BrushPrimitive::Arch ? 32 : 0));
        auto* input = editor->findChild<QSpinBox*>("selectedPrimitiveSegments");
        ASSERT_TRUE(input && input->isVisible() && input->isEnabled());
        ASSERT_EQ(input->value(), 8);
        const auto original = draft.document().originalBytes();
        const auto revision = draft.revision();
        input->setValue(12);
        for (auto* view : views)
            EXPECT_GT(previewPixels(view).size(), 20);
        const auto topWire = previewPixels(top), cameraWire = previewPixels(camera);
        input->setValue(5);
        EXPECT_NE(topWire, previewPixels(top));
        EXPECT_NE(cameraWire, previewPixels(camera));
        QTest::keyClick(input, Qt::Key_Escape);
        EXPECT_EQ(input->value(), 8);
        EXPECT_EQ(draft.revision(), revision);
        EXPECT_EQ(draft.document().originalBytes(), original);
        for (auto* view : views)
            EXPECT_TRUE(previewPixels(view).isEmpty());
        for (int next : {5, 12}) {
            input->setValue(next);
            ASSERT_GT(previewPixels(camera).size(), 20);
            QTest::keyClick(next == 5 ? camera : static_cast<QWidget*>(input), Qt::Key_Return);
            auto scene = BrushScene::build(draft);
            ASSERT_EQ(scene.brushes.size(), shape == BrushPrimitive::Arch ? next : 1);
            auto recognized = BrushReshape::identifyPrimitive(draft, scene, {{0, 0}}, false);
            ASSERT_TRUE(recognized);
            EXPECT_EQ(recognized->shape, shape);
            EXPECT_EQ(recognized->segments, next);
            EXPECT_TRUE(input->isVisible());
            EXPECT_EQ(input->value(), next);
            for (auto* view : views)
                EXPECT_TRUE(previewPixels(view).isEmpty());
        }
        EXPECT_EQ(draft.revision(), revision + 2);
        editor->undo(false);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(), original);
    }
}
TEST(MapEditor, ResegmentReopenedUntaggedPrimitivesPreservesNeighbours) {
    for (auto shape :
         {BrushPrimitive::Cylinder, BrushPrimitive::Cone, BrushPrimitive::Rock, BrushPrimitive::Arch}) {
        SCOPED_TRACE(primitiveTag(shape));
        for (int axis : {0, 1, 2}) {
            SCOPED_TRACE(axis);
            MapDraft seed(MapDocument::parse(emptyMap()).value());
            ASSERT_TRUE(seed.addBox({100, 0, 0}, {116, 16, 16}, "LEFT"));
            ASSERT_TRUE(seed.addPrimitive(shape, {-64, -48, -32}, {64, 48, 32}, axis, 8, "STONE"));
            ASSERT_TRUE(seed.addBox({140, 0, 0}, {156, 16, 16}, "RIGHT"));
            auto bytes = seed.document().originalBytes();
            bytes.replace(QByteArray("// GAMS-PRIMITIVE ") + primitiveTag(shape) + '\n', "");
            MapDraft draft(MapDocument::parse(bytes).value());
            auto scene = BrushScene::build(draft);
            const int pick = shape == BrushPrimitive::Arch ? 4 : 1;
            auto params = BrushReshape::identifyPrimitive(draft, scene, {{0, pick}}, false);
            ASSERT_TRUE(params);
            EXPECT_EQ(params->shape, shape);
            EXPECT_EQ(params->segments, 8);
            EXPECT_EQ(params->axis, axis);
            EXPECT_FALSE(BrushReshape::identifyPrimitive(draft, scene, {{0, 0}, {0, pick}}, false));
            auto plan = BrushReshape::resegmentPrimitive(draft, scene, *params, 11);
            ASSERT_TRUE(plan);
            ASSERT_TRUE(plan.value().commit(draft));
            EXPECT_FALSE(plan.value().commit(draft));
            const auto& brushes = draft.document().entities().first().brushes;
            ASSERT_EQ(brushes.size(), shape == BrushPrimitive::Arch ? 13 : 3);
            EXPECT_EQ(draft.document().view(brushes.first().span),
                      seed.document().view(seed.document().entities().first().brushes.first().span));
            EXPECT_EQ(draft.document().view(brushes.last().span),
                      seed.document().view(seed.document().entities().first().brushes.last().span));
            const auto changed = BrushReshape::identifyPrimitive(draft, BrushScene::build(draft),
                                                                 plan.value().resultSelection(), false);
            ASSERT_TRUE(changed);
            EXPECT_EQ(changed->segments, 11);
            ASSERT_TRUE(draft.undo());
            EXPECT_EQ(draft.document().originalBytes(), bytes);
        }
    }
}
TEST(MapEditor, SelectedPrimitiveSegmentsRecognizeRangeAndRoundedGeometry) {
    for (auto shape :
         {BrushPrimitive::Cylinder, BrushPrimitive::Cone, BrushPrimitive::Rock, BrushPrimitive::Arch}) {
        SCOPED_TRACE(primitiveTag(shape));
        for (int segments = 3; segments <= 32; ++segments) {
            SCOPED_TRACE(segments);
            MapDraft draft(MapDocument::parse(emptyMap()).value());
            ASSERT_TRUE(draft.addPrimitive(shape, {-512, -512, -512}, {512, 512, 512}, segments % 3, segments,
                                           "GRID", true));
            auto scene = BrushScene::build(draft);
            auto original = BrushReshape::identifyPrimitive(draft, scene, {{0, 0}}, true);
            ASSERT_TRUE(original);
            EXPECT_EQ(original->segments, segments);
            EXPECT_EQ(original->shape, shape);
            EXPECT_TRUE(original->integerPoints);
        }
    }
}
TEST(MapEditor, SelectedPrimitiveSegmentsRecognizeOldCylinderCapPlanes) {
    const QByteArray bytes = R"MAP({
"classname" "worldspawn"
{
( 0 0 0 ) ( 1 0 0 ) ( 0 1 0 ) FLOOR 0 0 0 1 1
( 0 0 32 ) ( 0 1 32 ) ( 1 0 32 ) CEILING 0 0 0 1 1
( 64 0 0 ) ( 64 0 32 ) ( 0 48 0 ) SIDE 0 0 0 1 1
( 0 48 0 ) ( 0 48 32 ) ( -64 0 0 ) SIDE 0 0 0 1 1
( -64 0 0 ) ( -64 0 32 ) ( 0 -48 0 ) SIDE 0 0 0 1 1
( 0 -48 0 ) ( 0 -48 32 ) ( 64 0 0 ) SIDE 0 0 0 1 1
}
})MAP";
    MapDraft draft(MapDocument::parse(bytes).value());
    const auto scene = BrushScene::build(draft);
    auto params = BrushReshape::identifyPrimitive(draft, scene, {{0,0}}, true);
    ASSERT_TRUE(params);
    EXPECT_EQ(params->shape, BrushPrimitive::Cylinder);
    EXPECT_EQ(params->segments, 4);
    auto plan = BrushReshape::resegmentPrimitive(draft, scene, *params, 12);
    ASSERT_TRUE(plan);
    ASSERT_TRUE(plan.value().commit(draft));
    const auto changed = BrushScene::build(draft);
    ASSERT_EQ(changed.brushes.size(), 1);
    ASSERT_EQ(changed.brushes.first().faces.size(), 14);
    EXPECT_EQ(changed.brushes.first().faces[0].texture, "FLOOR");
    EXPECT_EQ(changed.brushes.first().faces[1].texture, "CEILING");
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), bytes);
}
TEST(MapEditor, SelectedPrimitiveSegmentsKeepMirroredArchTogether) {
    MapDraft draft(MapDocument::parse(emptyMap()).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Arch, {-64, -48, -32}, {64, 48, 32}, 2, 7, "BRICK"));
    BrushKeys arch;
    for (int i = 0; i < 7; ++i)
        arch.insert({0, i});
    ASSERT_TRUE(BrushSelection::mirror(draft, BrushScene::build(draft), arch, 1, false));
    ComponentTransform transform;
    transform.degrees = {35, 0, 0};
    transform.lockScale = transform.lockMove = false;
    ASSERT_TRUE(BrushSelection::transformComponents(draft, BrushScene::build(draft), arch, transform));
    auto scene = BrushScene::build(draft);
    auto picked = BrushReshape::identifyPrimitive(draft, scene, {{0, 4}}, false);
    ASSERT_TRUE(picked);
    EXPECT_EQ(picked->count, 7);
    auto plan = BrushReshape::resegmentPrimitive(draft, scene, *picked, 13);
    ASSERT_TRUE(plan);
    ASSERT_TRUE(plan.value().commit(draft));
    auto result =
        BrushReshape::identifyPrimitive(draft, BrushScene::build(draft), plan.value().resultSelection(), false);
    ASSERT_TRUE(result);
    EXPECT_EQ(result->count, 13);
}
TEST(MapEditor, DraggingPointEntitiesShowsDestinationInFourViewsUntilReleaseOrEscape) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    ASSERT_TRUE(QFile::copy(fixtures + "mdl/workshop_fan.mdl", temp.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(fixtures + "spr/beacon.spr", temp.filePath("beacon.spr")));
    for (const QByteArray classname : {"info_target", "cycler", "env_sprite"}) {
        SCOPED_TRACE(classname.constData());
        const auto path = temp.filePath(classname + ".map");
        QFile map(path);
        ASSERT_TRUE(map.open(QIODevice::WriteOnly));
        QByteArray fields;
        if (classname == "cycler") fields = "\"model\" \"fan.mdl\"\n\"angles\" \"0 30 0\"\n";
        if (classname == "env_sprite") fields = "\"model\" \"beacon.spr\"\n\"scale\" \"2\"\n";
        map.write(emptyMap() + "{\n\"classname\" \"" + classname + "\"\n\"origin\" \"0 0 7\"\n" + fields + "}\n");
        map.close();

        Window window;
        window.show();
        QApplication::processEvents();
        auto* editor = static_cast<MapEditor*>(window.centralWidget());
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(studio->openMap(path));
        auto& draft = *studio->activeDraft();
        const auto id = draft.entityIdAt(1);
        editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
        editor->frame();
        auto* top = editor->findChild<QWidget*>("topView");
        const auto from = emptyFramePixel(top,0,0);
        const auto first = emptyFramePixel(top,16,0);
        const auto end = emptyFramePixel(top,34,17);
        const auto original = draft.document().originalBytes();
        const auto revision = draft.revision();
        for (bool cancel : {true,false}) {
            QTest::mousePress(top,Qt::LeftButton,{},from);
            QTest::mouseMove(top,first);
            const auto initialWire = previewPixels(top);
            ASSERT_FALSE(initialWire.isEmpty());
            QTest::mouseMove(top,end);
            const auto movedWire = previewPixels(top);
            EXPECT_NE(initialWire,movedWire);
            if (classname != "info_target") {
                int left = top->width(), right = 0;
                for (int pixel : movedWire) {
                    left = std::min(left, pixel % top->width());
                    right = std::max(right, pixel % top->width());
                }
                EXPECT_GT(right-left,10);
            }
            for (auto name : {"topView","frontView","sideView","cameraView"})
                EXPECT_FALSE(previewPixels(editor->findChild<QWidget*>(name)).isEmpty()) << name;
            EXPECT_EQ(draft.revision(),revision);
            EXPECT_EQ(draft.firstValue(id,"origin"),"0 0 7");
            if (cancel) QTest::keyClick(top,Qt::Key_Escape);
            QTest::mouseRelease(top,Qt::LeftButton,{},end);
            for (auto name : {"topView","frontView","sideView","cameraView"})
                EXPECT_TRUE(previewPixels(editor->findChild<QWidget*>(name)).isEmpty()) << name;
            if (cancel) EXPECT_EQ(draft.revision(),revision);
        }
        EXPECT_EQ(draft.firstValue(id,"origin"),"32 16 7");
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),original);
    }
}
TEST(MapEditor, PerspectiveDragsVisibleModelAndSpritePixelsWithSharedDestinationWire) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    ASSERT_TRUE(QFile::copy(fixtures + "mdl/workshop_fan.mdl", dir.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(fixtures + "spr/beacon.spr", dir.filePath("beacon.spr")));
    for (const QByteArray asset : {"fan.mdl", "beacon.spr"}) {
        SCOPED_TRACE(asset.constData());
        const auto path = dir.filePath(asset + ".map");
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        const QByteArray classname = asset.endsWith(".mdl") ? "cycler" : "env_sprite";
        file.write(emptyMap() + "{\n\"classname\" \"" + classname + "\"\n\"model\" \"" + asset +
                   "\"\n\"origin\" \"1 3 7\"\n\"framerate\" \"0\"\n}\n");
        file.close();
        Window window;
        window.resize(1240,800);
        window.show();
        auto* editor = static_cast<MapEditor*>(window.centralWidget());
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(studio->openMap(path));
        QApplication::processEvents();
        auto& draft = *studio->activeDraft();
        const int id = draft.entityIdAt(1);
        const auto original = draft.document().originalBytes();
        auto* camera = editor->findChild<QWidget*>("cameraView");
        editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
        auto* autoSelect = window.findChild<QAction*>("barAuto3d");
        auto* snapAction = window.findChild<QAction*>("barSnap");
        const bool previousAuto = autoSelect->isChecked(), previousSnap = snapAction->isChecked();
        const auto restore = qScopeGuard([&] {
            autoSelect->setChecked(previousAuto);
            snapAction->setChecked(previousSnap);
        });
        autoSelect->setChecked(true);
        for (const auto [snap, wire] : {std::pair{false,false},{true,false},{true,true}}) {
            SCOPED_TRACE(snap);
            SCOPED_TRACE(wire);
            snapAction->setChecked(snap);
            if (wire) {
                auto* modes = camera->findChild<QComboBox*>("viewportModePicker");
                modes->setCurrentIndex(modes->findData(4));
                modes->activated(modes->currentIndex());
            }
            editor->findChild<QComboBox*>("editorGrid")->setCurrentText("8");
            editor->frame();
            editor->locateEntity(id,true);
            const auto withHandles = camera->grab().toImage();
            editor->locateEntity(-1,false);
            editor->setEntityHidden(id,true);
            const auto background = camera->grab().toImage();
            editor->setEntityHidden(id,false);
            const auto plain = camera->grab().toImage();
            QPoint hit(-1,-1);
            const QSet<QRgb> handleColors{qRgb(239,97,97), qRgb(97,206,120), qRgb(98,168,255),
                                          qRgb(230,120,113), qRgb(128,204,142), qRgb(128,173,240), qRgb(104,222,220)};
            auto clearOfHandles = [&](QPoint point) {
                const auto box = QRect(point-QPoint(8,8),QSize(17,17)).intersected(withHandles.rect());
                for (int y = box.top(); y <= box.bottom(); ++y)
                    for (int x = box.left(); x <= box.right(); ++x)
                        if (handleColors.contains(withHandles.pixel(x,y))) return false;
                return true;
            };
            // A body drag starts on the asset, clear of the selected entity's handles.
            for (int y = camera->rect().center().y()+5; y < camera->height()-6 && hit.x() < 0; ++y)
                for (int x = 6; x < camera->width()-75; ++x) {
                    if (QLineF(QPoint(x,y),camera->rect().center()).length() < 18) continue;
                    if (background.pixel(x,y) != plain.pixel(x,y) &&
                        (wire || background.pixel(x+1,y+1) != plain.pixel(x+1,y+1)) && clearOfHandles({x,y})) {
                        hit = {x,y};
                        break;
                    }
                }
            ASSERT_GE(hit.x(),0);
            const auto end = hit + QPoint(68,-29);
            const auto revision = draft.revision();
            QTest::mouseClick(camera,Qt::LeftButton,{},hit);
            ASSERT_EQ(editor->selectedEntity(),id);
            ASSERT_EQ(draft.revision(),revision);
            for (bool cancel : {true,false}) {
                QTest::mousePress(camera,Qt::LeftButton,{},hit);
                QTest::mouseMove(camera,hit+QPoint(1,0));
                EXPECT_TRUE(previewPixels(camera).isEmpty());
                QTest::mouseMove(camera,hit+QPoint(32,0));
                const auto first = previewPixels(camera);
                EXPECT_FALSE(first.isEmpty());
                QTest::mouseMove(camera,end);
                EXPECT_NE(previewPixels(camera),first);
                for (auto name : {"cameraView","topView","frontView","sideView"})
                    EXPECT_FALSE(previewPixels(editor->findChild<QWidget*>(name)).isEmpty()) << name;
                EXPECT_EQ(editor->selectedEntity(),id);
                EXPECT_EQ(draft.revision(),revision);
                if (cancel) QTest::keyClick(camera,Qt::Key_Escape);
                QTest::mouseRelease(camera,Qt::LeftButton,{},end);
                EXPECT_TRUE(previewPixels(camera).isEmpty());
                if (cancel) EXPECT_EQ(draft.revision(),revision);
            }
            ASSERT_EQ(draft.revision(),revision+1);
            const auto moved = BrushScene::build(draft).points.first().position;
            EXPECT_GT(moved.z(),7);
            if (snap) {
                for (int axis = 0; axis < 3; ++axis) EXPECT_EQ(std::remainder(moved[axis],8.f),0);
            } else {
                editor->locateEntity(-1,false);
                camera->grab();
                QTest::mouseClick(camera,Qt::LeftButton,{},end);
                EXPECT_EQ(editor->selectedEntity(),id);
            }
            editor->undo(false);
            EXPECT_EQ(draft.document().originalBytes(),original);
        }
    }
}
TEST(MapEditor, SelectedModelAndSpriteArrowsMoveOnlyTheirWorldAxis) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    ASSERT_TRUE(QFile::copy(fixtures + "mdl/workshop_fan.mdl",dir.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(fixtures + "spr/beacon.spr",dir.filePath("beacon.spr")));
    QFile file(dir.filePath("axes.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(emptyMap() +
        "{\n\"classname\" \"cycler\"\n\"model\" \"fan.mdl\"\n\"angles\" \"25 70 15\"\n\"origin\" \"1.00020 3.1250000 7.3750001\"\n}\n"
        "{\n\"classname\" \"env_sprite\"\n\"model\" \"beacon.spr\"\n\"origin\" \"321.12500 3.1250000 7.3750001\"\n}\n");
    file.close();
    Window window;
    window.resize(1240,800);
    window.show();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(file.fileName()));
    QApplication::processEvents();
    auto& draft = *studio->activeDraft();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("8");
    auto* snap = window.findChild<QAction*>("barSnap");
    const bool savedSnap = snap->isChecked();
    const auto restore = qScopeGuard([&] { snap->setChecked(savedSnap); });
    const QRgb colors[] = {qRgb(239,97,97),qRgb(97,206,120),qRgb(98,168,255)};
    const auto original = draft.document().originalBytes();
    editor->frame();
    for (int row : {1,2}) {
        const auto id = draft.entityIdAt(row);
        const auto before = draft.firstValue(id,"origin").split(' ');
        snap->setChecked(row == 1);
        for (int axis = 0; axis < 3; ++axis) {
            SCOPED_TRACE(row);
            SCOPED_TRACE(axis);
            editor->locateEntity(id,true);
            const auto image = camera->grab().toImage();
            const QPoint center = camera->rect().center();
            auto arrowPixel = [&]() {
                for (int y = center.y()-46; y <= center.y()+46; ++y)
                    for (int x = center.x()-46; x <= center.x()+46; ++x) {
                        const auto radius = QLineF(center,QPoint(x,y)).length();
                        if (radius > 39 && radius < 45 && image.pixel(QPoint(x,y)*image.devicePixelRatio()) == colors[axis]) return QPoint(x,y);
                    }
                return QPoint(-1,-1);
            };
            const QPoint hit = arrowPixel();
            ASSERT_GE(hit.x(),0);
            const auto along = hit - center;
            const QPoint end = hit + (row == 1 ? along : -along) + QPoint(-along.y(),along.x())/2;
            const auto revision = draft.revision();
            for (bool cancel : {true,false}) {
                QTest::mousePress(camera,Qt::LeftButton,{},hit);
                QTest::mouseMove(camera,end);
                for (const auto pane : {"cameraView","topView","frontView","sideView"})
                    EXPECT_FALSE(previewPixels(editor->findChild<QWidget*>(pane)).isEmpty()) << pane;
                EXPECT_EQ(draft.revision(),revision);
                EXPECT_EQ(draft.firstValue(id,"origin").split(' '),before);
                if (cancel) QTest::keyClick(camera,Qt::Key_Escape);
                QTest::mouseRelease(camera,Qt::LeftButton,{},end);
                EXPECT_TRUE(previewPixels(camera).isEmpty());
                if (cancel) EXPECT_EQ(draft.revision(),revision);
            }
            ASSERT_EQ(draft.revision(),revision+1);
            const auto after = draft.firstValue(id,"origin").split(' ');
            EXPECT_EQ(editor->selectedEntity(),id);
            ASSERT_EQ(after.size(),3);
            for (int other = 0; other < 3; ++other)
                if (other != axis) EXPECT_EQ(after[other],before[other]);
            if (row == 1) {
                EXPECT_GT(after[axis].toDouble(),before[axis].toDouble());
                EXPECT_EQ(std::remainder(after[axis].toDouble(),8.),0.);
            } else EXPECT_LT(after[axis].toDouble(),before[axis].toDouble());
            editor->undo(false);
            EXPECT_EQ(draft.document().originalBytes(),original);
        }
    }
}
TEST(MapEditor, CyclerRotationRingsPreviewAndCommitAboutEachWorldAxis) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),dir.filePath("fan.mdl")));
    QFile map(dir.filePath("rings.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    map.write(emptyMap() +
        "{\n\"classname\" \"cycler\"\n\"model\" \"fan.mdl\"\n\"origin\" \"21 9 30\"\n\"angles\" \"25 70 15\"\n\"scale\" \"1.25\"\n}\n"
        "{\n\"classname\" \"cycler\"\n\"model\" \"fan.mdl\"\n\"origin\" \"400 9 30\"\n\"angle\" \"32\"\n}\n"
        "{\n\"classname\" \"cycler\"\n\"model\" \"fan.mdl\"\n\"origin\" \"810 9 30\"\n}\n");
    map.close();
    Window window;
    window.resize(1240,800);
    window.show();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(map.fileName()));
    QApplication::processEvents();
    auto& draft = *studio->activeDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    auto* camera = editor->findChild<QWidget*>("cameraView");
    editor->frame();
    EditorCamera view;
    view.yaw = 45; view.pitch = -25;
    const auto right = view.right(), up = QVector3D::crossProduct(right,view.forward());
    const QPointF center(camera->width()*.5,camera->height()*.5);
    const auto original = draft.document().originalBytes();
    QSettings settings(dir.filePath("rings.ini"),QSettings::IniFormat);
    settings.setValue("editor/grid/rotationStep",15);
    const QRgb colors[] = {qRgb(230,120,113),qRgb(128,204,142),qRgb(128,173,240)};
    for (int row : {1,2,3}) {
        const auto id = draft.entityIdAt(row);
        MapModels models;
        models.invertPitch = row == 1;
        settings.setValue("editor/grid/fixedRotation",row != 3);
        settings.setValue("editor/models/invertPitch",models.invertPitch);
        editor->restoreConfiguration(settings);
        for (int axis = 0; axis < 3; ++axis) {
            SCOPED_TRACE(row);
            SCOPED_TRACE(axis);
            models.refresh(draft,BrushScene::build(draft).points);
            ASSERT_TRUE(models.get(id));
            const auto initial = models.get(id)->transform;
            const auto pivot = initial.map(QVector3D{});
            editor->locateEntity(id,true);
            camera->setFocus();
            const auto unarmed = camera->grab().toImage();
            QTest::keyClick(camera,Qt::Key_R);
            const auto shown = camera->grab().toImage();
            QVector3D normal;
            normal[axis] = 1;
            const auto tangent = QVector3D::crossProduct(view.forward(),normal).normalized();
            auto onRing = [&](int degrees) {
                QMatrix4x4 rotation;
                rotation.rotate(degrees,normal);
                const auto v = rotation.mapVector(tangent);
                return (center + QPointF(QVector3D::dotProduct(right,v),-QVector3D::dotProduct(up,v))*(68+8*axis)).toPoint();
            };
            int startAngle = 0;
            for (; startAngle < 360; ++startAngle) {
                const auto pixel = onRing(startAngle);
                if (QLineF(pixel,center).length() > 66 && shown.pixel(pixel) == colors[axis]) break;
            }
            ASSERT_LT(startAngle,360);
            const int sign = row == 2 ? -1 : 1;
            const auto from = onRing(startAngle), mid = onRing(startAngle+sign*16);
            const auto to = onRing(startAngle+sign*(row == 3 ? 38 : 32));
            EXPECT_NE(unarmed.pixel(from), colors[axis]);
            const auto rev = draft.revision();
            QTest::mouseClick(camera,Qt::LeftButton,{},from);
            QTest::mousePress(camera,Qt::LeftButton,{},from);
            QTest::mouseMove(camera,from+QPoint(1,0));
            QTest::mouseRelease(camera,Qt::LeftButton,{},from+QPoint(1,0));
            ASSERT_EQ(draft.revision(),rev);
            for (bool cancel : {true,false}) {
                if (!cancel) QTest::keyClick(camera,Qt::Key_R);
                QTest::mousePress(camera,Qt::LeftButton,{},from);
                QTest::mouseMove(camera,mid);
                const auto first = previewPixels(camera);
                EXPECT_FALSE(first.isEmpty());
                QTest::mouseMove(camera,to);
                EXPECT_NE(first,previewPixels(camera));
                for (const auto pane : {"cameraView","topView","frontView","sideView"})
                    EXPECT_FALSE(previewPixels(editor->findChild<QWidget*>(pane)).isEmpty()) << pane;
                EXPECT_EQ(draft.revision(),rev);
                if (cancel) QTest::keyClick(camera,Qt::Key_Escape);
                QTest::mouseRelease(camera,Qt::LeftButton,{},to);
                EXPECT_TRUE(previewPixels(camera).isEmpty());
                if (cancel) EXPECT_EQ(draft.document().originalBytes(),original);
            }
            ASSERT_EQ(draft.revision(),rev+1);
            EXPECT_EQ(editor->selectedEntity(),id);
            models.refresh(draft,BrushScene::build(draft).points);
            const auto& actual = models.get(id)->transform;
            EXPECT_EQ(actual.map(QVector3D{}),pivot);
            QMatrix4x4 expected;
            expected.rotate(sign*(row == 3 ? 38 : 30),normal);
            if (row == 2 && axis == 2) EXPECT_TRUE(draft.firstValue(id,"angles").isEmpty());
            for (int i = 0; i < 3; ++i) {
                QVector3D basis;
                basis[i] = 1;
                // The unsnapped gesture lands on integer screen pixels.
                EXPECT_LT((actual.mapVector(basis)-expected.mapVector(initial.mapVector(basis))).length(),
                          row == 3 ? .045f : .0001f);
            }
            editor->undo(false);
            EXPECT_EQ(draft.document().originalBytes(),original);
        }
    }
}
TEST(MapEditor, PerspectiveKeyboardRotationUsesGroupCenterAndUndo) {
    Window window;
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-48,-16,-8},{-16,16,8},"LEFT"));
    ASSERT_TRUE(draft.addBox({16,-16,-8},{48,16,8},"RIGHT"));
    ASSERT_TRUE(BrushSelection::setGroup(draft,BrushScene::build(draft),{{0,0},{0,1}},QUuid::createUuid()));
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::mouseClick(top,Qt::LeftButton,{},emptyFramePixel(top,-32,0));
    camera->setFocus();
    const auto original = draft.document().originalBytes();
    const auto rev = draft.revision();
    for (const auto end : {Qt::Key_Escape,Qt::Key_Return}) {
        QTest::keyClicks(camera,"rz-90");
        EXPECT_EQ(draft.revision(),rev);
        QTest::keyClick(camera,end);
        if (end == Qt::Key_Escape) EXPECT_EQ(draft.document().originalBytes(),original);
    }
    ASSERT_EQ(draft.revision(),rev+1);
    const auto solids = BrushScene::build(draft).brushes;
    EXPECT_EQ(solids[0].low,QVector3D(-16,16,-8));
    EXPECT_EQ(solids[1].high,QVector3D(16,-16,8));
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, AimSpotlightAtSurfacePreservesPositionAndUndoesOnce) {
    Window window;
    window.resize(1240,800);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-512,-512,-16},{512,512,0},"FLOOR"));
    auto light = draft.createPoint(draft.revision(),{{"classname","light_spot"},{"origin","0 0 40"},{"pitch","34"}});
    ASSERT_TRUE(light);
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->frame();
    editor->locateEntity(light.value(),true);
    auto* camera = editor->findChild<QWidget*>("cameraView");
    camera->setFocus();
    const auto before = draft.document().originalBytes();
    const auto rev = draft.revision();
    QTest::keyClicks(camera,"rt");
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_EQ(draft.revision(),rev);
    QContextMenuEvent context(QContextMenuEvent::Keyboard,camera->rect().center(),
                              camera->mapToGlobal(camera->rect().center()));
    QApplication::sendEvent(camera,&context);
    auto* menu = editor->findChild<QMenu*>("selectionContextMenu");
    ASSERT_TRUE(menu);
    const auto actions = menu->actions();
    const auto aim = std::find_if(actions.begin(),actions.end(),[](QAction* action) {
        return action->text() == "朝向此点…";
    });
    ASSERT_NE(aim,actions.end());
    bool triggered = false;
    QObject::connect(*aim,&QAction::triggered,camera,[&] { triggered = true; });
    QApplication::processEvents();
    ASSERT_TRUE(menu->isVisible());
    menu->setActiveAction(*aim);
    QTest::keyClick(menu,Qt::Key_Return);
    ASSERT_TRUE(triggered);
    QApplication::processEvents();
    ASSERT_EQ(camera->cursor().shape(),Qt::CrossCursor);
    QTest::mouseClick(camera,Qt::LeftButton,{},camera->rect().center());
    ASSERT_EQ(draft.revision(),rev+1);
    EXPECT_NEAR(draft.firstValue(light.value(),"pitch").toDouble(),-25,2);
    const auto angles = parseMapVector(draft.firstValue(light.value(),"angles").toLatin1());
    ASSERT_TRUE(angles);
    EXPECT_NEAR(angles.value()[1],45,2);
    EXPECT_EQ(draft.firstValue(light.value(),"origin"),"0 0 40");
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(MapEditor, RotateLegacyYawByTypedFractionAndPreserveLinkedSpotlight) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    const auto point = draft.createPoint(draft.revision(),{{"classname","info_player_start"},{"angle","30"},{"origin","8 0 16"}});
    const auto light = draft.createPoint(draft.revision(),{{"classname","light_spot"},{"origin","0 0 48"},{"target","marker"}});
    ASSERT_TRUE(point && light);
    studio->refreshDraft();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->locateEntity(point.value(),true);
    camera->setFocus();
    const auto before = draft.document().originalBytes();
    QTest::keyClicks(camera,"rz-22.5");
    QTest::keyClick(camera,Qt::Key_Return);
    EXPECT_DOUBLE_EQ(draft.firstValue(point.value(),"angle").toDouble(),7.5);
    EXPECT_TRUE(draft.firstValue(point.value(),"angles").isEmpty());
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
    editor->locateEntity(light.value(),true);
    QTest::keyClicks(camera,"rz45");
    QTest::keyClick(camera,Qt::Key_Return);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(MapEditor, ScaleHandleOptionDefaultsOffAndIsIndependentOfMoveAxes) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"),dir.filePath("beacon.spr")));
    QFile map(dir.filePath("toggle.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    map.write(emptyMap()+"{\n\"classname\" \"env_sprite\"\n\"origin\" \"0 0 16\"\n\"model\" \"beacon.spr\"\n\"scale\" \"1.25\"\n}\n");
    map.close();
    Window window;
    window.resize(1480,920);
    window.show();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* camera=editor->findChild<QWidget*>("cameraView");
    auto* options=window.findChild<QAction*>("configureStudio");
    ASSERT_TRUE(studio && camera && options && studio->openMap(map.fileName()));
    QApplication::processEvents();
    auto& draft=*studio->activeDraft();
    const auto original=draft.document().originalBytes();
    const auto screenshots=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    const QString key="editor/render/scaleHandle";
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    bool scale=false, axes=true;
    auto configure=[&](bool showScale,bool showAxes,bool save) {
        bool opened=false;
        QTimer::singleShot(0,&window,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto guard=qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* tabs=dialog->findChild<QTabWidget*>("configurationTabs");
            ASSERT_TRUE(tabs);
            tabs->setCurrentIndex(2);
            auto* toggle=tabs->currentWidget()->findChild<QCheckBox*>(key);
            auto* move=tabs->currentWidget()->findChild<QCheckBox*>("editor/render/moveAxes");
            ASSERT_TRUE(toggle && move);
            EXPECT_EQ(toggle->isChecked(),scale);
            EXPECT_EQ(move->isChecked(),axes);
            if (!save && !screenshots.isEmpty()) EXPECT_TRUE(dialog->grab().save(screenshots+"/options.png"));
            toggle->setChecked(showScale);
            move->setChecked(showAxes);
            opened=true;
            if (save) dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            else dialog->reject();
        });
        options->trigger();
        ASSERT_TRUE(opened);
        if (save) { scale=showScale; axes=showAxes; }
        EXPECT_EQ(prefs.value(key,false).toBool(),scale);
    };
    auto verify=[&](QString imageName) {
        editor->locateEntity(1,true);
        EXPECT_EQ(!previewPixels(camera,qRgb(104,222,220)).isEmpty(),scale);
        EXPECT_EQ(!previewPixels(camera,qRgb(239,97,97)).isEmpty(),axes);
        if (!screenshots.isEmpty() && !imageName.isEmpty())
            EXPECT_TRUE(camera->grab().save(screenshots+"/"+imageName+".png"));
    };
    editor->frame();
    verify("default");
    configure(true,false,false);
    verify({});
    configure(true,false,true);
    verify("scale-only");
    const QPoint hit=QPointF(camera->width()*.5+72,camera->height()*.5+72).toPoint();
    const auto enabled=camera->grab().toImage();
    ASSERT_EQ(enabled.pixel(hit*enabled.devicePixelRatio()),qRgb(104,222,220));
    QTest::keyClick(camera,Qt::Key_G);
    EXPECT_TRUE(previewPixels(camera,qRgb(104,222,220)).isEmpty());
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_FALSE(previewPixels(camera,qRgb(104,222,220)).isEmpty());
    configure(false,true,true);
    verify({});
    // Clicking the former square must not leave an invisible scaling hotspot.
    QTest::mousePress(camera,Qt::LeftButton,{},hit);
    QTest::mouseMove(camera,hit+QPoint(24,24));
    QTest::mouseRelease(camera,Qt::LeftButton,{},hit+QPoint(24,24));
    EXPECT_EQ(draft.document().originalBytes(),original);
}

TEST(MapEditor, UniformScaleHandlePreviewsBothAssetsAndWritesOneScaleOnRelease) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    ASSERT_TRUE(QFile::copy(fixtures+"mdl/workshop_fan.mdl",dir.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(fixtures+"spr/beacon.spr",dir.filePath("beacon.spr")));
    QFile map(dir.filePath("scale.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    map.write(emptyMap() +
        "{\n\"classname\" \"cycler\"\n\"origin\" \"2 3 7\"\n\"angles\" \"25 70 15\"\n\"model\" \"fan.mdl\"\n}\n"
        "{\n\"classname\" \"env_sprite\"\n\"origin\" \"320 3 7\"\n\"model\" \"beacon.spr\"\n\"scale\" \"1.25\"\n}\n");
    map.close();
    Window window;
    window.resize(1240,800);
    window.show();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(map.fileName()));
    QApplication::processEvents();
    auto& draft = *studio->activeDraft();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* top = editor->findChild<QWidget*>("topView");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->frame();
    const auto original = draft.document().originalBytes();
    QSettings scalePrefs(dir.filePath("handles.ini"),QSettings::IniFormat);
    for (int row : {1,2}) {
        SCOPED_TRACE(row);
        const int id = draft.entityIdAt(row);
        const auto origin = draft.firstValue(id,"origin"), angles = draft.firstValue(id,"angles");
        scalePrefs.remove("editor/render/scaleHandle");
        editor->restoreConfiguration(scalePrefs);
        editor->locateEntity(id,true);
        EXPECT_TRUE(previewPixels(camera,qRgb(104,222,220)).isEmpty());
        scalePrefs.setValue("editor/render/scaleHandle",true);
        editor->restoreConfiguration(scalePrefs);
        editor->locateEntity(id,true);
        const QPointF center(camera->width()*.5,camera->height()*.5);
        const auto image = camera->grab().toImage();
        QRect handlePixels;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixel(x,y) == qRgb(104,222,220)) handlePixels |= QRect(x,y,1,1);
        ASSERT_FALSE(handlePixels.isEmpty());
        // The square is the outer end of the short diagonal stem.
        const auto direction = QPointF(handlePixels.center())/image.devicePixelRatio()-center;
        const QPoint hit = (center+QPointF(direction.x()>0 ? 72 : -72,direction.y()>0 ? 72 : -72)).toPoint();
        ASSERT_EQ(image.pixel(hit*image.devicePixelRatio()),qRgb(104,222,220));
        const QPoint half(qRound((hit.x()-center.x())*.5),qRound((hit.y()-center.y())*.5));
        auto wireBounds = [&](QWidget* view) {
            QRect bounds;
            const int stride=qRound(view->width()*view->devicePixelRatioF());
            for (int pixel : previewPixels(view)) bounds |= QRect(pixel%stride,pixel/stride,1,1);
            return bounds;
        };
        const auto rev = draft.revision();
        QTest::mouseClick(camera,Qt::LeftButton,{},hit);
        EXPECT_EQ(draft.revision(),rev);
        const QPoint end = row == 1 ? hit+half : hit-half;
        for (bool cancel : {true,false}) {
            QTest::mousePress(camera,Qt::LeftButton,{},hit);
            QTest::mouseMove(camera,hit-half);
            const auto small = wireBounds(top);
            ASSERT_FALSE(small.isEmpty());
            QTest::mouseMove(camera,hit+half);
            const auto large = wireBounds(top);
            EXPECT_NEAR(large.width(),small.width()*3,7);
            EXPECT_NEAR(large.height(),small.height()*3,7);
            for (const auto pane : {"cameraView","topView","frontView","sideView"})
                EXPECT_FALSE(previewPixels(editor->findChild<QWidget*>(pane)).isEmpty()) << pane;
            QTest::mouseMove(camera,end);
            EXPECT_EQ(draft.revision(),rev);
            EXPECT_EQ(draft.document().originalBytes(),original);
            if (cancel) QTest::keyClick(camera,Qt::Key_Escape);
            QTest::mouseRelease(camera,Qt::LeftButton,{},end);
            EXPECT_TRUE(previewPixels(camera).isEmpty());
            if (cancel) EXPECT_EQ(draft.revision(),rev);
        }
        ASSERT_EQ(draft.revision(),rev+1);
        EXPECT_EQ(draft.firstValue(id,"scale"),row == 1 ? "1.5" : "0.625");
        EXPECT_EQ(draft.firstValue(id,"origin"),origin);
        EXPECT_EQ(draft.firstValue(id,"angles"),angles);
        EXPECT_EQ(editor->selectedEntity(),id);
        MapModels reloaded;
        reloaded.refresh(draft,BrushScene::build(draft).points);
        if (row == 1) {
            ASSERT_TRUE(reloaded.get(id));
            EXPECT_FLOAT_EQ(reloaded.get(id)->scale,1.5f);
        } else {
            ASSERT_TRUE(reloaded.sprite(id));
            EXPECT_FLOAT_EQ(reloaded.sprite(id)->scale,.625f);
        }
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),original);
    }
}
TEST(MapEditor, SphereSegmentsAndSelectionDragsUpdateBothWiresWhileHeld) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto& draft = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* xy = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
    auto* sides = editor->findChild<QSpinBox*>("primitiveSides");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    shape->setCurrentIndex(int(BrushPrimitive::Sphere));
    ASSERT_TRUE(sides->isEnabled());
    sides->setValue(6);
    editor->frame();
    auto at = [&](int x,int y) { return emptyFramePixel(xy,x,y); };
    auto start = at(-32,-32), end = at(32,32);
    QTest::mousePress(xy,Qt::LeftButton,{},start);
    QTest::mouseMove(xy,end);
    const auto coarse2D = previewPixels(xy), coarse3D = previewPixels(camera);
    ASSERT_GT(coarse2D.size(),20);
    ASSERT_GT(coarse3D.size(),20);
    QTest::mouseRelease(xy,Qt::LeftButton,{},end);
    sides->setValue(24);
    const auto fine2D = previewPixels(xy), fine3D = previewPixels(camera);
    EXPECT_NE(fine2D,coarse2D);
    EXPECT_NE(fine3D,coarse3D);
    const auto original = draft.document().originalBytes();
    EXPECT_TRUE(BrushScene::build(draft).brushes.isEmpty());
    QTest::keyClick(sides,Qt::Key_Return);
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),1);
    EXPECT_GT(scene.brushes.first().faces.size(),64);
    const auto beforeMove = draft.document().originalBytes();
    tool->setCurrentIndex(0);
    auto checkHeldDrag = [&](QPoint from, QPoint to, QRgb cameraColor) {
        QTest::mousePress(xy,Qt::LeftButton,{},from);
        QTest::mouseMove(xy,to);
        EXPECT_GT(previewPixels(camera,cameraColor).size(),20);
        EXPECT_GT(previewPixels(xy).size(),20);
        EXPECT_EQ(draft.document().originalBytes(),beforeMove);
    };
    const QPoint grip(5,-5);
    checkHeldDrag(end+grip,at(48,48)+grip,stretchWireColor);
    QTest::keyClick(xy,Qt::Key_Escape);
    QTest::mouseRelease(xy,Qt::LeftButton,{},at(48,48)+grip);
    EXPECT_TRUE(previewPixels(camera,stretchWireColor).isEmpty());
    checkHeldDrag(at(0,0),at(32,16),qRgb(255,211,107));
    QTest::mouseRelease(xy,Qt::LeftButton,{},at(32,16));
    EXPECT_TRUE(previewPixels(camera).isEmpty());
    auto moved = BrushScene::build(draft);
    ASSERT_EQ(moved.brushes.size(),1);
    EXPECT_LT((moved.brushes.first().low - scene.brushes.first().low - QVector3D(32,16,0)).length(),.02f);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),beforeMove);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}
TEST(MapEditor, PerspectiveWireFollowsDragGripsAndAllShapeSettingsUntilEnter) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto& draft = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* xy = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
    auto* sides = editor->findChild<QSpinBox*>("primitiveSides");
    auto* depth = editor->findChild<QDoubleSpinBox*>("primitiveThickness");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    editor->frame();
    auto wirePixels = [&] { return previewPixels(camera); };
    const auto original = draft.document().originalBytes();
    auto start = emptyFramePixel(xy,-32,-32), end = emptyFramePixel(xy,32,32);
    QTest::mousePress(xy, Qt::LeftButton, {}, start);
    QTest::mouseMove(xy,end);
    const auto drawing = wirePixels();
    EXPECT_GT(drawing.size(),20);
    QTest::mouseRelease(xy, Qt::LeftButton, {}, end);
    EXPECT_EQ(wirePixels(),drawing);
    QTest::keyClick(xy,Qt::Key_Escape);
    EXPECT_TRUE(wirePixels().isEmpty());
    dragPreview(xy,start,end);
    dragPreview(xy,emptyFramePixel(xy,0,0),emptyFramePixel(xy,16,0));
    const auto moved = wirePixels();
    EXPECT_NE(moved,drawing);
    const QPoint grip(5,-5);
    dragPreview(xy,emptyFramePixel(xy,48,32)+grip,emptyFramePixel(xy,64,48)+grip);
    auto previous = wirePixels();
    EXPECT_NE(previous,moved);
    ASSERT_EQ(shape->count(),12);
    // Freehand uses its own pointer stroke instead of the shared rectangle.
    for (int i = 1; i < shape->findText("自由画线"); ++i) {
        shape->setCurrentIndex(i);
        const auto current = wirePixels();
        EXPECT_GT(current.size(),20);
        EXPECT_NE(current,previous);
        previous = current;
    }
    shape->setCurrentIndex(int(BrushPrimitive::Arch));
    previous = wirePixels();
    sides->setValue(6);
    EXPECT_NE(wirePixels(),previous);
    previous = wirePixels();
    depth->setValue(32);
    EXPECT_NE(wirePixels(),previous);
    EXPECT_EQ(draft.document().originalBytes(),original);
    QTest::keyClick(camera,Qt::Key_Return);
    EXPECT_EQ(BrushScene::build(draft).brushes.size(),6);
    EXPECT_TRUE(wirePixels().isEmpty());
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}
void hoverAt(QWidget* pane, QPoint at, Qt::KeyboardModifiers modifiers = {}) {
    // Deliver the idle move before checking the cursor. Native cursor warps can arrive later.
    const auto global = pane->mapToGlobal(at);
    QMouseEvent move(QEvent::MouseMove, QPointF(at), QPointF(global), Qt::NoButton, {}, modifiers);
    QApplication::sendEvent(pane, &move);
}
TEST(MapEditor, PointLinkPreviewFollowsHoverAcrossViewsWithoutEditing) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-112,-48,-16},{-80,16,0},"ROAD"));
    ASSERT_TRUE(draft.addBox({-80,-48,-16},{-48,16,0},"ROAD"));
    ASSERT_TRUE(draft.addBox({48,-16,16},{112,48,32},"CLIFF"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* link = editor->findChild<QPushButton*>("pointLinkButton");
    auto* help = editor->findChild<QLabel*>("pointLinkHelp");
    ASSERT_TRUE(top && camera && link && help);
    auto at = [&](int x,int y){ return emptyFramePixel(top,x,y); };
    auto hover = [&](QPoint pos) {
        QMouseEvent move(QEvent::MouseMove,QPointF(pos),QPointF(top->mapToGlobal(pos)),
                         Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(top,&move);
    };
    auto sample = [&](const QImage& im,int x,int y) {
        return im.pixelColor(at(x,y)*im.devicePixelRatio());
    };
    const auto original = draft.document().originalBytes();
    const auto revision = draft.revision();
    QTest::mouseClick(top,Qt::LeftButton,{},at(-96,-16));
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(-64,-16));
    ASSERT_EQ(link->text(),"顶点对齐移动");
    link->click();
    QApplication::processEvents();
    ASSERT_TRUE(help->isVisible() && help->text().contains("1/2"));
    EXPECT_EQ(sample(top->grab().toImage(),-48,16),QColor("#47baff"));
    QTest::mouseClick(top,Qt::LeftButton,{},at(48,48));
    EXPECT_TRUE(help->text().contains("没选到起点"));
    QTest::mouseClick(top,Qt::LeftButton,{},at(-48,16));
    EXPECT_TRUE(help->text().contains("2/2"));
    QTest::mouseClick(top,Qt::LeftButton,{},at(-80,16));
    EXPECT_TRUE(help->text().contains("没选到目标"));
    const auto before = top->grab().toImage();
    EXPECT_EQ(sample(before,48,48),QColor("#54ef9a"));
    const auto cameraBefore = camera->grab().toImage();
    hover(at(48,48));
    EXPECT_TRUE(help->text().contains("96 32 32"));
    const auto preview = top->grab().toImage();
    for (int x : {-7,27}) {
        const auto pixel = sample(preview,x,19);
        EXPECT_GT(pixel.green(),sample(before,x,19).green());
        EXPECT_NE(pixel,QColor("#54ef9a"));
    }
    EXPECT_NE(camera->grab().toImage(),cameraBefore);
    if (const auto out = qEnvironmentVariable("GAMS_ALIGN_SHOTS"); !out.isEmpty())
        EXPECT_TRUE(w.grab().save(out+"/preview.png"));
    hover(at(48,-16));
    EXPECT_TRUE(help->text().contains("96 -32 32"));
    EXPECT_EQ(sample(top->grab().toImage(),-7,19),sample(before,-7,19));
    hover(at(0,0));
    EXPECT_FALSE(help->text().contains("位移"));
    EXPECT_EQ(sample(top->grab().toImage(),27,19),sample(before,27,19));
    hover(at(48,48));
    EXPECT_EQ(draft.revision(),revision);
    EXPECT_EQ(draft.document().originalBytes(),original);
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_FALSE(help->isVisible() || link->isChecked());
    EXPECT_EQ(draft.revision(),revision);
    link->click();
    QTest::mouseClick(top,Qt::LeftButton,{},at(-48,16));
    hover(at(48,48));
    QTest::mouseClick(top,Qt::LeftButton,{},at(48,48));
    EXPECT_EQ(draft.revision(),revision+1);
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),3);
    EXPECT_EQ(scene.brushes[0].low,QVector3D(-16,-16,16));
    EXPECT_EQ(scene.brushes[1].high,QVector3D(48,48,32));
    EXPECT_EQ(scene.brushes[2].low,QVector3D(48,-16,16));
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}
TEST(MapEditor, PointLinkExplainsMissingAndCoincidentTargets) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-64,-32,0},{0,32,32},"LEFT"));
    ASSERT_TRUE(draft.addBox({0,-32,0},{64,32,32},"RIGHT"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* link = editor->findChild<QPushButton*>("pointLinkButton");
    auto* help = editor->findChild<QLabel*>("pointLinkHelp");
    ASSERT_TRUE(top && link && help);
    const auto revision = draft.revision();
    QTest::mouseClick(top,Qt::LeftButton,{},emptyFramePixel(top,-32,0));
    QContextMenuEvent context(QContextMenuEvent::Keyboard,top->rect().center(),top->mapToGlobal(top->rect().center()));
    QApplication::sendEvent(top,&context);
    auto* menu = editor->findChild<QMenu*>("selectionContextMenu");
    ASSERT_TRUE(menu);
    const auto actions = menu->actions();
    const auto align = std::find_if(actions.begin(),actions.end(),[&](auto* a){ return a->text()==link->text(); });
    ASSERT_NE(align,actions.end());
    menu->setActiveAction(*align);
    QTest::keyClick(menu,Qt::Key_Return);
    ASSERT_TRUE(link->isChecked());
    const auto corner = emptyFramePixel(top,0,32);
    QTest::mouseClick(top,Qt::LeftButton,{},corner);
    QTest::mouseClick(top,Qt::LeftButton,{},corner);
    EXPECT_TRUE(help->text().contains("已经对齐"));
    ASSERT_TRUE(link->isChecked());
    QTest::mouseClick(top,Qt::RightButton,{},corner);
    ASSERT_FALSE(link->isChecked());
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,emptyFramePixel(top,32,0));
    link->click();
    QTest::mouseClick(top,Qt::LeftButton,{},corner);
    EXPECT_TRUE(help->text().contains("没有可用的目标"));
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_EQ(draft.revision(),revision);
}
TEST(MapEditor, PointLinkMovesAllSelectedBrushesToAnOutsideVertexInOneUndo) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-96,-32,-16},{-64,0,0},"ROAD"));
    ASSERT_TRUE(draft.addBox({-64,-32,-16},{-32,0,0},"ROAD"));
    ASSERT_TRUE(draft.addBox({35,8,11},{96,32,32},"CLIFF"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* link = editor->findChild<QPushButton*>("pointLinkButton");
    ASSERT_TRUE(top && camera && link);
    auto at = [&](int x,int y){return emptyFramePixel(top,x,y);};
    QTest::mouseClick(top,Qt::LeftButton,{},at(-80,-16));
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(-48,-16));
    ASSERT_TRUE(link->isVisible());
    const auto original = draft.document().originalBytes();
    for (bool useCamera : {false,true}) {
        link->click();
        QTest::mouseClick(top,Qt::LeftButton,{},at(35,8)); // Target is ineligible for the first click.
        QTest::mouseClick(top,Qt::LeftButton,{},at(-32,0));
        QTest::mouseClick(top,Qt::LeftButton,{},at(-96,0)); // Other selected brush moves with the source.
        ASSERT_TRUE(link->isChecked());
        QTest::keyClick(top,Qt::Key_Escape);
        EXPECT_FALSE(link->isChecked());
        EXPECT_EQ(draft.document().originalBytes(),original);
        const auto revision = draft.revision();
        link->click();
        if (useCamera) {
            EditorCamera view;
            view.pitch = -25;
            view.yaw = 45;
            const QVector3D center(0,0,8);
            view.eye = center - view.forward()*std::max(240.f,QVector3D(192,64,48).length()*1.35f);
            const QVector3D vertex(-32,0,0);
            const auto point = projectSegment(vertex,vertex,view,camera->size());
            ASSERT_TRUE(point);
            QTest::mouseClick(camera,Qt::LeftButton,{},point->p1().toPoint());
        } else QTest::mouseClick(top,Qt::LeftButton,{},at(-32,0));
        EXPECT_EQ(draft.revision(),revision);
        QTest::mouseClick(top,Qt::LeftButton,{},at(35,8));
        ASSERT_FALSE(link->isChecked());
        ASSERT_EQ(draft.revision(),revision+1);
        const auto moved = BrushScene::build(draft);
        ASSERT_EQ(moved.brushes.size(),3);
        EXPECT_EQ(moved.brushes[0].low,QVector3D(-29,-24,16));
        EXPECT_EQ(moved.brushes[1].high,QVector3D(35,8,32));
        EXPECT_EQ(moved.brushes[2].low,QVector3D(35,8,11));
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),original);
        if (!useCamera) {
            QTest::mouseClick(top,Qt::LeftButton,{},at(-80,-16));
            QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(-48,-16));
        }
    }
}
TEST(MapEditor, PointLinkMovesAnEntireFacetedCliffByItsCrest) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Cliff,{-96,-32,-16},{-32,32,32},2,6,"STONE",true,false,1.,37));
    ASSERT_TRUE(draft.addBox({35,8,11},{96,32,32},"ROAD"));
    studio->refreshDraft();
    editor->frame();
    const auto original = draft.document().originalBytes();
    const auto initial = BrushScene::build(draft);
    ASSERT_GT(initial.brushes.size(),3);
    QVector3D low = initial.brushes.first().low, high = low, crest = low;
    for (const auto& b : initial.brushes) {
        for (int axis=0; axis<3; ++axis) {
            low[axis] = std::min(low[axis],b.low[axis]);
            high[axis] = std::max(high[axis],b.high[axis]);
        }
        if (b.index == initial.brushes.last().index) continue;
        for (const auto v : brushCorners(b)) if (v.z() > crest.z()) crest = v;
    }
    auto* top = editor->findChild<QWidget*>("topView");
    const auto center = (low+high)*.5f;
    auto at = [&](float x,float y){return emptyFramePixel(top,qRound(x-center.x()),qRound(y-center.y()));};
    dragPreview(top,at(-110,-44),at(-20,44));
    auto* link = editor->findChild<QPushButton*>("pointLinkButton");
    ASSERT_TRUE(link->isVisible());
    const auto target = initial.brushes.last().high;
    link->click();
    QTest::mouseClick(top,Qt::LeftButton,{},at(crest.x(),crest.y()));
    QTest::mouseClick(top,Qt::LeftButton,{},at(target.x(),target.y()));
    ASSERT_FALSE(link->isChecked());
    const auto moved = BrushScene::build(draft);
    ASSERT_EQ(moved.brushes.size(), initial.brushes.size());
    for (const auto& before : initial.brushes) {
        const auto& after = moved.brushes.at(before.index);
        const auto delta = before.index == initial.brushes.last().index ? QVector3D{} : target-crest;
        EXPECT_LT((after.low-before.low-delta).length(),.01f);
        EXPECT_LT((after.high-before.high-delta).length(),.01f);
    }
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),original);
}
TEST(MapEditor, GridCornerDragRoundsToOneDegreeInEachPlane) {
    struct Plane { const char* view; int h, v; double angle; };
    for (const auto plane : {Plane{"topView",0,1,1.2}, Plane{"frontView",0,2,-1.3},
                             Plane{"sideView",1,2,59.8}}) {
        SCOPED_TRACE(plane.view);
        Window w;
        w.resize(1440,900);
        w.show();
        QApplication::processEvents();
        auto* editor = static_cast<MapEditor*>(w.centralWidget());
        auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
        auto& draft = *studio->activeDraft();
        ASSERT_TRUE(draft.addBox({-48,-32,-16},{48,32,16},"GRID"));
        studio->refreshDraft();
        QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","test-grid-angle");
        prefs.setValue("editor/grid/fixedRotation",true);
        prefs.setValue("editor/grid/rotationStep",15);
        editor->restoreConfiguration(prefs);
        editor->frame();
        auto* pane = editor->findChild<QWidget*>(plane.view);
        ASSERT_TRUE(pane);
        const auto original = draft.document().originalBytes();
        const auto rev = draft.revision();
        const auto before = brushCorners(BrushScene::build(draft).brushes.first());
        const QVector3D half(48,32,16);
        const QPointF center(pane->width()*.5,pane->height()*.5);
        const auto corner = emptyFramePixel(pane,int(half[plane.h]),int(half[plane.v])) + QPoint(5,-5);
        for (int i=0; i<2; ++i) QTest::mouseClick(pane,Qt::LeftButton,{},center.toPoint());
        auto drag = [&](double degrees) {
            QTest::mousePress(pane,Qt::LeftButton,{},corner);
            QLineF ray(center,corner);
            ray.setAngle(ray.angle()+degrees);
            const auto pos = ray.p2();
            QMouseEvent move(QEvent::MouseMove,pos,pane->mapToGlobal(pos),Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(pane,&move);
            EXPECT_EQ(draft.revision(),rev);
            const auto folder = qEnvironmentVariable("GAMS_GRID_DEGREE_SHOTS");
            if (!folder.isEmpty() && degrees==plane.angle)
                EXPECT_TRUE(pane->grab().save(folder+"/"+plane.view+"-drag.png"));
            QMouseEvent release(QEvent::MouseButtonRelease,pos,pane->mapToGlobal(pos),Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(pane,&release);
        };
        drag(.4);
        ASSERT_EQ(draft.revision(),rev);
        drag(plane.angle);
        ASSERT_EQ(draft.revision(),rev+1);
        const auto after = brushCorners(BrushScene::build(draft).brushes.first());
        const double radians = qDegreesToRadians(std::round(plane.angle));
        for (auto p : before) {
            const auto h = p[plane.h], v = p[plane.v];
            p[plane.h] = float(h*std::cos(radians)-v*std::sin(radians));
            p[plane.v] = float(h*std::sin(radians)+v*std::cos(radians));
            EXPECT_TRUE(std::any_of(after.cbegin(),after.cend(),[&](auto q){return (p-q).length()<.01f;}));
        }
        const auto folder = qEnvironmentVariable("GAMS_GRID_DEGREE_SHOTS");
        if (!folder.isEmpty()) EXPECT_TRUE(pane->grab().save(folder+"/"+plane.view+"-result.png"));
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),original);
    }
}
TEST(MapEditor, RepeatedGridClicksCycleHandlesAndTransformInEachPlane) {
    struct Plane { const char* view; int h, v; };
    for (const auto plane : {Plane{"topView",0,1}, Plane{"frontView",0,2}, Plane{"sideView",1,2}}) {
        SCOPED_TRACE(plane.view);
        Window w;
        w.resize(1440,900);
        w.show();
        QApplication::processEvents();
        auto* editor = static_cast<MapEditor*>(w.centralWidget());
        auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
        auto& d = *studio->activeDraft();
        ASSERT_TRUE(d.addBox({-48,-32,-16},{48,32,16},"GRID"));
        studio->refreshDraft();
        QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","test-handle-cycle");
        prefs.setValue("editor/grid/fixedRotation",true);
        prefs.setValue("editor/grid/rotationStep",15);
        editor->restoreConfiguration(prefs);
        editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
        editor->frame();
        auto* pane = editor->findChild<QWidget*>(plane.view);
        auto* top = editor->findChild<QWidget*>("topView");
        auto* camera = editor->findChild<QWidget*>("cameraView");
        const QVector3D half(48,32,16);
        const int h = int(half[plane.h]), v = int(half[plane.v]);
        const auto center = emptyFramePixel(pane,0,0);
        const auto corner = emptyFramePixel(pane,h,v) + QPoint(5,-5);
        auto click = [&](QWidget* view) { QTest::mouseClick(view,Qt::LeftButton,{},emptyFramePixel(view,0,0)); };
        click(top);
        hoverAt(pane,corner);
        EXPECT_EQ(pane->cursor().shape(),Qt::SizeBDiagCursor);
        const auto original = d.document().originalBytes();
        const auto rev = d.revision();
        click(top);
        hoverAt(pane,corner);
        const auto turnCursor = pane->cursor();
        ASSERT_EQ(turnCursor.shape(), Qt::BitmapCursor);
        ASSERT_FALSE(turnCursor.pixmap().isNull());
        // Use an actual quarter turn so the following shear handles remain axis-aligned.
        QLineF ray(QPointF(pane->width()*.5,pane->height()*.5),corner);
        ray.setAngle(ray.angle()+90.);
        const auto quarterTurn = ray.p2().toPoint();
        const auto cameraBefore = camera->grab().toImage();
        QTest::mousePress(pane,Qt::LeftButton,{},corner);
        QTest::mouseMove(pane,quarterTurn);
        EXPECT_EQ(pane->cursor(), turnCursor);
        EXPECT_NE(cameraBefore,camera->grab().toImage());
        EXPECT_EQ(d.revision(),rev);
        QTest::mouseRelease(pane,Qt::LeftButton,{},quarterTurn);
        ASSERT_EQ(d.revision(),rev+1);
        const auto rotated = BrushScene::build(d).brushes.first();
        EXPECT_NEAR(rotated.high[plane.h],v,.001f);
        EXPECT_NEAR(rotated.high[plane.v],h,.001f);
        const auto afterTurn = d.document().originalBytes();
        click(pane);
        const auto upper = emptyFramePixel(pane,0,h) + QPoint(0,-5);
        const auto shift = emptyFramePixel(pane,16,0)-center;
        hoverAt(pane, emptyFramePixel(pane,v,0) + QPoint(5,0));
        const auto verticalShear = pane->cursor();
        ASSERT_EQ(verticalShear.shape(), Qt::BitmapCursor);
        hoverAt(pane,upper);
        const auto horizontalShear = pane->cursor();
        ASSERT_EQ(horizontalShear.shape(), Qt::BitmapCursor);
        EXPECT_NE(horizontalShear.pixmap().toImage(), verticalShear.pixmap().toImage());
        EXPECT_NE(horizontalShear.pixmap().toImage(), turnCursor.pixmap().toImage());
        QTest::mousePress(pane,Qt::LeftButton,{},upper);
        QTest::mouseMove(pane,upper+shift);
        EXPECT_EQ(pane->cursor(), horizontalShear);
        QTest::keyClick(pane,Qt::Key_Escape);
        QTest::mouseRelease(pane,Qt::LeftButton,{},upper+shift);
        ASSERT_EQ(d.document().originalBytes(),afterTurn);
        QTest::mousePress(pane,Qt::LeftButton,{},upper);
        QTest::mouseRelease(pane,Qt::LeftButton,{},upper+shift);
        ASSERT_EQ(d.revision(),rev+2);
        const auto corners = brushCorners(BrushScene::build(d).brushes.first());
        for (auto p : brushCorners(rotated)) {
            if (p[plane.v] > 0) p[plane.h] += 16;
            EXPECT_TRUE(std::any_of(corners.begin(),corners.end(),[&](auto q){ return (p-q).length()<.01f; }));
        }
        click(pane);
        const auto right = emptyFramePixel(pane,v+16,0) + QPoint(5,0);
        hoverAt(pane,right);
        EXPECT_EQ(pane->cursor().shape(),Qt::SizeHorCursor);
        EXPECT_EQ(d.revision(),rev+2);
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(),afterTurn);
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(),original);
        click(pane);
        auto* clockwise = w.findChild<QAction*>("turnBrushRight");
        auto* counter = w.findChild<QAction*>("turnBrushLeft");
        ASSERT_TRUE(clockwise && counter && clockwise->isEnabled() && counter->isEnabled());
        EXPECT_TRUE(clockwise->text().contains("90°"));
        clockwise->trigger();
        const auto quarter = BrushScene::build(d).brushes.first();
        EXPECT_NEAR(quarter.high[plane.h],v,.001f);
        EXPECT_NEAR(quarter.high[plane.v],h,.001f);
        counter->trigger();
        const auto restored = BrushScene::build(d).brushes.first();
        EXPECT_NEAR(restored.high[plane.h],h,.001f);
        EXPECT_NEAR(restored.high[plane.v],v,.001f);
    }
}
TEST(MapEditor, ShiftDragClonesSelectedGroupOnceAndCanBeCancelled) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48,-16,-16},{-16,16,16},"LEFT"));
    ASSERT_TRUE(d.addBox({16,-16,-16},{48,16,16},"RIGHT"));
    const auto group = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(d,BrushScene::build(d),{{0,0},{0,1}},group));
    studio->refreshDraft();
    editor->frame();
    auto* pane = editor->findChild<QWidget*>("topView");
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    const auto start = emptyFramePixel(pane,-32,0);
    const auto drop = emptyFramePixel(pane,-32,48);
    // Switch to rotation handles before dragging the group.
    QTest::mouseClick(pane,Qt::LeftButton,{},start);
    QTest::mouseClick(pane,Qt::LeftButton,{},start);
    const auto before = d.document().originalBytes();
    const auto revision = d.revision();
    QTest::mousePress(pane,Qt::LeftButton,Qt::ShiftModifier,start);
    QTest::mouseMove(pane,drop);
    QTest::keyClick(pane,Qt::Key_Escape);
    QTest::mouseRelease(pane,Qt::LeftButton,Qt::ShiftModifier,drop);
    EXPECT_EQ(d.revision(),revision);
    QTest::mousePress(pane,Qt::LeftButton,Qt::ShiftModifier,start);
    QTest::mouseMove(pane,drop);
    QTest::mouseRelease(pane,Qt::LeftButton,Qt::ShiftModifier,start);
    EXPECT_EQ(d.revision(),revision);
    QTest::mousePress(pane,Qt::LeftButton,Qt::ShiftModifier,start);
    QTest::mouseRelease(pane,Qt::LeftButton,Qt::ShiftModifier,drop);
    ASSERT_EQ(d.revision(),revision+1);
    const auto solids = BrushScene::build(d).brushes;
    ASSERT_EQ(solids.size(),4);
    EXPECT_FALSE(solids[2].group.isNull());
    EXPECT_NE(solids[2].group,group);
    for (int i=0; i<2; ++i) {
        EXPECT_EQ(solids[i].group,group);
        EXPECT_EQ(solids[i+2].group,solids[2].group);
        EXPECT_EQ(solids[i].low.y(),-16);
        EXPECT_EQ(solids[i+2].low,solids[i].low+QVector3D(0,48,0));
        EXPECT_EQ(solids[i+2].high,solids[i].high+QVector3D(0,48,0));
    }
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}
TEST(MapEditor, GroupSharesShearHandlesAndNewSelectionStartsAtScale) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48,-32,-16},{0,32,16},"FIRST"));
    ASSERT_TRUE(d.addBox({0,-32,-16},{48,32,16},"SECOND"));
    ASSERT_TRUE(BrushSelection::setGroup(d,BrushScene::build(d),{{0,0},{0,1}},QUuid::createUuid()));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto at = [&](int x,int y) { return emptyFramePixel(top,x,y); };
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    for (int i=0; i<3; ++i) QTest::mouseClick(top,Qt::LeftButton,{},at(-24,0));
    const auto before = d.document().originalBytes();
    const auto revision = d.revision();
    const auto right = at(48,0)+QPoint(5,0);
    hoverAt(top,right);
    ASSERT_EQ(top->cursor().shape(),Qt::BitmapCursor);
    dragPreview(top,right,right + at(0,32)-at(0,0));
    ASSERT_EQ(d.revision(),revision+1);
    const auto result = BrushScene::build(d);
    EXPECT_NEAR(result.brushes[0].high.y(),48,.001f);
    EXPECT_NEAR(result.brushes[1].low.y(),-16,.001f);
    EXPECT_NEAR(result.brushes[1].high.y(),64,.001f);
    editor->undo(false);
    ASSERT_EQ(d.document().originalBytes(),before);
    QTest::mouseClick(top,Qt::LeftButton,{},at(-24,0));
    hoverAt(top,right);
    EXPECT_EQ(top->cursor().shape(),Qt::SizeHorCursor);
}
TEST(MapEditor, SelectedSolidCursorFollowsGripDirectionAndStaysLockedDuringStretch) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-32,-32,-32}, {32,32,32}, "GRID"));
    studio->refreshDraft();
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    tool->setCurrentIndex(0);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    const auto before = draft.document().originalBytes();
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    auto handle = [](QWidget* pane, int right, int down) {
        return emptyFramePixel(pane, 32 * right, -32 * down) + QPoint(5 * right, 5 * down);
    };
    for (auto paneName : {"topView", "frontView", "sideView"}) {
        auto* pane = editor->findChild<QWidget*>(paneName);
        ASSERT_TRUE(pane);
        for (int down : {-1, 0, 1}) {
            for (int right : {-1, 0, 1}) {
                hoverAt(pane, handle(pane, right, down));
                const auto expected = !right && !down ? Qt::SizeAllCursor :
                    !right ? Qt::SizeVerCursor : !down ? Qt::SizeHorCursor :
                    right == down ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
                EXPECT_EQ(pane->cursor().shape(), expected) << paneName << " " << right << "," << down;
            }
        }
        hoverAt(pane, handle(pane, 1, 0) + QPoint(12,0));
        EXPECT_EQ(pane->cursor().shape(), Qt::ArrowCursor);
    }
    const auto right = handle(top, 1, 0);
    const auto outside = handle(top, 1, -1) + QPoint(32, -12);
    QTest::mousePress(top, Qt::LeftButton, {}, right);
    QTest::mouseMove(top, outside);
    EXPECT_EQ(top->cursor().shape(), Qt::SizeHorCursor);
    EXPECT_EQ(draft.document().originalBytes(), before);
    QTest::keyClick(top, Qt::Key_Escape);
    QTest::mouseRelease(top, Qt::LeftButton, {}, outside);
    EXPECT_EQ(top->cursor().shape(), Qt::ArrowCursor);
    EXPECT_EQ(draft.document().originalBytes(), before);
    hoverAt(top, right, Qt::ControlModifier);
    EXPECT_EQ(top->cursor().shape(), Qt::ArrowCursor);
    hoverAt(top, right);
    EXPECT_EQ(top->cursor().shape(), Qt::SizeHorCursor);
    QTest::keyPress(top, Qt::Key_Space);
    EXPECT_EQ(top->cursor().shape(), Qt::OpenHandCursor);
    QTest::keyRelease(top, Qt::Key_Space);
    QTest::mousePress(top, Qt::LeftButton, {}, right);
    QTest::mouseMove(top, outside);
    QTest::mouseRelease(top, Qt::LeftButton, {}, outside);
    EXPECT_EQ(top->cursor().shape(), Qt::ArrowCursor);
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 1);
    EXPECT_GT(scene.brushes.first().high.x(), 32);
    EXPECT_EQ(scene.brushes.first().high.y(), 32);
    EXPECT_EQ(scene.brushes.first().low, QVector3D(-32,-32,-32));
    tool->setCurrentIndex(5);
    hoverAt(top, right + QPoint(1,0));
    EXPECT_EQ(top->cursor().shape(), Qt::ArrowCursor);
}
TEST(MapEditor, StretchShowsTargetWireOverOriginalSolidUntilReleaseOrCancel) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge, {-32,-32,-32}, {32,32,32}, 2, 4, "GAMS_RELAY"));
    studio->refreshDraft();
    editor->setWads({QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad")});
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    editor->frame();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* top = editor->findChild<QWidget*>("topView");
    auto* lock = window.findChild<QAction*>("barScaleLock");
    ASSERT_TRUE(camera && top && lock);
    const bool priorLock = lock->isChecked();
    const auto restore = qScopeGuard([&] { if (lock->isChecked() != priorLock) lock->trigger(); });
    const auto bytes = draft.document().originalBytes();
    const auto from = emptyFramePixel(top, -32, 0) - QPoint(5,0);
    for (bool locked : {true, false}) {
        SCOPED_TRACE(locked);
        if (lock->isChecked() != locked) lock->trigger();
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
        const auto revision = draft.revision();
        const auto original = camera->grab().toImage();
        const auto to = emptyFramePixel(top, locked ? -64 : -16, 0) - QPoint(5,0);
        QTest::mousePress(top, Qt::LeftButton, {}, from);
        const auto initialWire = previewPixels(camera,stretchWireColor);
        ASSERT_GT(initialWire.size(),20);
        QTest::mouseMove(top, to);
        const auto held = camera->grab().toImage();
        const auto targetWire = previewPixels(camera,stretchWireColor);
        EXPECT_GT(targetWire.size(),20);
        EXPECT_NE(initialWire,targetWire);
        EXPECT_EQ(draft.document().originalBytes(), bytes);
        EXPECT_EQ(draft.revision(), revision);
        QTest::keyClick(top, Qt::Key_Escape);
        QTest::mouseRelease(top, Qt::LeftButton, {}, to);
        EXPECT_EQ(camera->grab().toImage(), original);
        EXPECT_EQ(draft.revision(), revision);
        dragPreview(top, from, to);
        ASSERT_EQ(draft.revision(), revision + 1);
        const auto committed = camera->grab().toImage();
        EXPECT_TRUE(previewPixels(camera,stretchWireColor).isEmpty());
        int changed = 0, mismatched = 0;
        for (int y = 0; y < held.height(); ++y) {
            for (int x = 0; x < held.width(); ++x) {
                const auto pixel = held.pixel(x,y);
                if (pixel == stretchWireColor) continue;
                changed += committed.pixel(x,y) != original.pixel(x,y);
                mismatched += pixel != original.pixel(x,y);
            }
        }
        EXPECT_GT(changed, 100);
        EXPECT_EQ(mismatched, 0);
        QTest::mousePress(top, Qt::LeftButton, {}, to);
        EXPECT_EQ(previewPixels(camera,stretchWireColor),targetWire);
        QTest::mouseRelease(top, Qt::LeftButton, {}, to);
        EXPECT_EQ(draft.revision(), revision + 1);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(), bytes);
    }
}
TEST(MapEditor, StretchSnapsTheGrabbedEdgeToWorldGridAndKeepsOppositeEdgeFixed) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({0,-512,0}, {513,587,576}, "GRID"));
    studio->refreshDraft();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("256");
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* snap = window.findChild<QAction*>("barSnap");
    ASSERT_TRUE(top && snap);
    const bool originalSnap = snap->isChecked();
    const auto restore = qScopeGuard([&] { if (snap->isChecked() != originalSnap) snap->trigger(); });
    if (!snap->isChecked()) snap->trigger();
    const float scale = .82f * std::min(top->width()/513.f, top->height()/1099.f);
    auto xy = [&](double x, double y) {
        return QPoint(qRound(top->width()*.5 + (x-256.5)*scale),
                      qRound(top->height()*.5 - (y-37.5)*scale));
    };
    const auto bytes = draft.document().originalBytes();
    const auto right = xy(513,37.5) + QPoint(5,0);
    const auto corner = xy(0,587) + QPoint(-5,-5);
    auto check = [&](QPoint from, QPoint to, QVector3D low, QVector3D high) {
        if (editor->selectedEntity() < 0)
            QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
        const auto revision = draft.revision();
        QTest::mousePress(top, Qt::LeftButton, {}, from);
        QTest::mouseMove(top, to);
        EXPECT_EQ(draft.revision(), revision);
        QTest::mouseRelease(top, Qt::LeftButton, {}, to);
        ASSERT_EQ(draft.revision(), revision + 1);
        const auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(), 1);
        EXPECT_LT((scene.brushes.first().low - low).length(), .001f);
        EXPECT_LT((scene.brushes.first().high - high).length(), .001f);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(), bytes);
    };
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    QTest::mouseClick(top, Qt::LeftButton, {}, right);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
    check(right, xy(750,37.5) + QPoint(5,0), {0,-512,0}, {768,587,576});
    check(right, xy(-50,37.5) + QPoint(5,0), {0,-512,0}, {256,587,576});
    check(corner, xy(-220,480) + QPoint(-5,-5), {-256,-512,0}, {513,512,576});
    check(corner, xy(750,587) + QPoint(-5,-5), {512,-512,0}, {513,587,576});
    snap->trigger();
    check(right, right + QPoint(11,0), {0,-512,0}, {513.f + 11.f/scale,587,576});
}
TEST(MapEditor, ResizeDashedPrimitiveAcrossViewsBeforeConfirming) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto& draft = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* side = editor->findChild<QWidget*>("sideView");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    editor->frame();
    const auto bytes = draft.document().originalBytes();
    const auto revision = draft.revision();
    auto draw = [&] { dragPreview(top, emptyFramePixel(top, 32, 16), emptyFramePixel(top, -32, -16)); };
    draw();
    QTest::keyClick(top, Qt::Key_Escape);
    QTest::keyClick(top, Qt::Key_Return);
    EXPECT_EQ(draft.revision(), revision);
    draw();
    const QPoint corner(5, -5);
    hoverAt(top, emptyFramePixel(top, 32, 16) + corner);
    EXPECT_EQ(top->cursor().shape(), Qt::SizeBDiagCursor);
    dragPreview(top, emptyFramePixel(top, 32, 16) + corner, emptyFramePixel(top, 48, 32) + corner);
    const QPoint bottom(0, 5);
    dragPreview(side, emptyFramePixel(side, 8, 0) + bottom, emptyFramePixel(side, 8, -16) + bottom);
    EXPECT_EQ(editor->findChild<QDoubleSpinBox*>("primitiveThickness")->value(), 80);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
    EXPECT_EQ(draft.revision(), revision);
    const QPoint start = side->rect().center();
    const QPoint end = start + QPoint(QApplication::startDragDistance() + 2, 0);
    QTest::mousePress(side, Qt::RightButton, {}, start);
    QTest::mouseMove(side, end);
    QTest::mouseMove(side, start);
    QTest::mouseRelease(side, Qt::RightButton, {}, start);
    EXPECT_EQ(draft.revision(), revision);
    QTest::mouseClick(side, Qt::RightButton, {}, start);
    ASSERT_EQ(draft.revision(), revision + 1);
    QTest::keyClick(side, Qt::Key_Enter);
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 1);
    EXPECT_EQ(scene.brushes.first().low, QVector3D(-32, -16, -16));
    EXPECT_EQ(scene.brushes.first().high, QVector3D(48, 32, 64));
    EXPECT_EQ(draft.revision(), revision + 1);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
}
TEST(MapEditor, DrawFromStartupMoveUndoPlaceAndPreviewWithoutCompiler) {
    Window window;
    window.show();
    QApplication::processEvents();
    ASSERT_EQ(window.centralWidget()->objectName(), "mapEditor");
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = editor->findChild<QWidget*>("topView");
    auto* tools = editor->findChild<QComboBox*>("editorTool");
    ASSERT_TRUE(top && tools && top->isVisible());
    tools->setCurrentIndex(1);
    const auto c = top->rect().center();
    QTest::mousePress(top, Qt::LeftButton, {}, c - QPoint(42, 30));
    QTest::mouseRelease(top, Qt::LeftButton, {}, c + QPoint(42, 30));
    QTest::keyClick(top, Qt::Key_Return);
    ASSERT_EQ(BrushScene::build(*studio->activeDraft()).brushes.size(), 1);
    tools->setCurrentIndex(0);
    QTest::mousePress(top, Qt::LeftButton, {}, c);
    QTest::mouseRelease(top, Qt::LeftButton, {}, c + QPoint(35, 0));
    EXPECT_EQ(studio->draft()->revision(), 2);
    editor->undo(false);
    EXPECT_TRUE(studio->draft()->canRedo());
    tools->setCurrentIndex(2);
    QTest::mouseClick(top, Qt::LeftButton, {}, c + QPoint(60, 40));
    EXPECT_EQ(studio->draft()->document().entities().size(), 2);
    editor->erase();
    EXPECT_EQ(studio->draft()->document().entities().size(), 1);
    editor->undo(false);
    editor->preview();
    EXPECT_FALSE(top->isVisible());
    EXPECT_FALSE(window.busy());
    editor->stopPreview();
    EXPECT_TRUE(top->isVisible());
    EXPECT_FALSE(window.findChild<QDockWidget*>("editorAiDock"));
}
TEST(MapEditor, NewProjectCreatesAnEditableSourceAndPreservesExistingFiles) {
    QTemporaryDir root;
    Window w;
    Project p;
    p.root = root.path();
    ASSERT_TRUE(w.createProject(p));
    auto opened = Project::open(root.filePath("project.gams"));
    ASSERT_TRUE(opened);
    EXPECT_EQ(QFileInfo(opened.value().map).fileName(), "untitled.map");
    ASSERT_EQ(w.centralWidget()->objectName(), "mapEditor");
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->activeDraft());
    ASSERT_EQ(studio->activeDraft()->sourcePath(), opened.value().map);
    EXPECT_FALSE(w.createProject(p));
    ASSERT_TRUE(QFileInfo::exists(opened.value().map));
}
TEST(MapEditor, F9WithSplitModelsAndInvalidResources) {
    const auto tools = qEnvironmentVariable("GAMS_RESOURCE_QA_TOOLS", qEnvironmentVariable("GAMS_RUN_MAP_VHLT"));
    if (tools.isEmpty()) GTEST_SKIP() << "Requires a local compiler";
    const auto family = familyNames.indexOf(qEnvironmentVariable("GAMS_RESOURCE_QA_FAMILY", "VHLT"));
    ASSERT_GE(family, 0);
    const auto evidence = qEnvironmentVariable("GAMS_ASSET_FAILURE_QA");
    QTemporaryDir output(QDir(evidence.isEmpty() ? QDir::tempPath() : evidence).filePath("asset-check-XXXXXX"));
    ASSERT_TRUE(output.isValid());
    if (!evidence.isEmpty()) output.setAutoRemove(false);
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    auto read = [](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    const auto fan = read(fixtures + "mdl/workshop_fan.mdl");
    const auto room = read(fixtures + "room/room.map");
    ASSERT_GT(fan.size(), 244);
    ASSERT_TRUE(room.contains("grid.wad"));
    auto body = fan, skins = fan;
    for (int offset : {180, 184, 188, 192, 196, 200}) qToLittleEndian<qint32>(0, body.data() + offset);
    for (int offset : {140, 164, 204}) qToLittleEndian<qint32>(0, skins.data() + offset);
    const auto sprite = read(fixtures + "spr/beacon.spr");
    const auto grid = read(fixtures + "room/grid.wad");
    ASSERT_FALSE(sprite.isEmpty());
    ASSERT_FALSE(grid.isEmpty());
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap previous;
    for (const auto& key : prefs.allKeys()) previous.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Window w;
    w.show();
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(family));
    w.findChild<QLineEdit*>("toolDir")->setText(tools);
    ModelBrowser models;
    SpriteBrowser sprites;
    WadBrowser wads;
    for (const QString scenario : {"pair", "missing_T", "bad_T", "bad_main", "T_as_main", "bad_spr", "missing_wav",
                                   "bad_wav", "unused_bad_files", "extra_declared_bad_wad", "used_bad_wad", "valid_again"}) {
        SCOPED_TRACE(scenario.toStdString());
        QDir dir(output.filePath(scenario));
        ASSERT_TRUE(dir.mkpath("models"));
        ASSERT_TRUE(dir.mkpath("sprites"));
        ASSERT_TRUE(dir.mkpath("sound/ambience"));
        Project p{dir.path(), dir.filePath("room.map"), {}, {}, {dir.filePath("grid.wad")}};
        auto map = room;
        const QByteArray actor = scenario == "T_as_main" ? "models/actorT.mdl" : "models/actor.mdl";
        const QByteArray invalid = "not a GoldSrc resource";
        map += "{\n\"classname\" \"cycler\"\n\"origin\" \"0 0 16\"\n\"model\" \"" + actor + "\"\n}\n"
               "{\n\"classname\" \"env_sprite\"\n\"origin\" \"32 0 48\"\n\"model\" \"sprites/glow.spr\"\n}\n"
               "{\n\"classname\" \"ambient_generic\"\n\"origin\" \"0 0 48\"\n\"message\" \"ambience/fan.wav\"\n}\n";
        if (scenario != "missing_wav")
            ASSERT_TRUE(writeFile(dir.filePath("sound/ambience/fan.wav"), scenario == "bad_wav" ? invalid :
                QByteArray::fromHex("524946462600000057415645666d74201000000001000100401f0000401f00000100080064617461020000008080")));
        ASSERT_TRUE(writeFile(dir.filePath("models/actor.mdl"), scenario == "bad_main" ? invalid : body));
        if (scenario != "missing_T")
            ASSERT_TRUE(writeFile(dir.filePath("models/actorT.mdl"), scenario == "bad_T" ? invalid : skins));
        ASSERT_TRUE(writeFile(dir.filePath("sprites/glow.spr"), scenario == "bad_spr" ? invalid : sprite));
        ASSERT_TRUE(writeFile(p.wads.first(), scenario == "used_bad_wad" ? invalid : grid));
        if (scenario == "unused_bad_files" || scenario == "extra_declared_bad_wad") {
            ASSERT_TRUE(writeFile(dir.filePath("unused.wad"), invalid));
            ASSERT_TRUE(writeFile(dir.filePath("sprites/unused.spr"), invalid));
            if (scenario == "extra_declared_bad_wad") {
                p.wads << dir.filePath("unused.wad");
                map.replace("grid.wad", "grid.wad;unused.wad");
            }
        }
        ASSERT_TRUE(writeFile(p.map, map));
        ASSERT_TRUE(w.createProject(p));
        auto index = assets::scan(p);
        ASSERT_TRUE(index);
        ASSERT_TRUE(writeFile(dir.filePath("resources.json"), QJsonDocument(index.value().json()).toJson()));
        const auto modelPath = dir.filePath(QString::fromLatin1(actor));
        const auto model = mdl::open(modelPath);
        EXPECT_EQ(models.openModel(modelPath), scenario != "bad_main" && scenario != "bad_T");
        EXPECT_EQ(sprites.openSprite(dir.filePath("sprites/glow.spr")), scenario != "bad_spr");
        EXPECT_EQ(wads.openWads(p.wads), scenario != "used_bad_wad" && scenario != "extra_declared_bad_wad");
        auto referenceStatus = [&](const QString& stage, const QString& name) {
            for (const auto& ref : index.value().references)
                if (ref.stage == stage && ref.name == name) return ref.status;
            return QString();
        };
        EXPECT_EQ(referenceStatus("MAP", "sprites/glow.spr"), scenario == "bad_spr" ? "Invalid" : "Resolved");
        if (scenario == "missing_T") EXPECT_EQ(referenceStatus("MDL", "models/actorT.mdl"), "Missing");
        if (scenario == "missing_T" || scenario == "T_as_main")
            EXPECT_EQ(referenceStatus("MAP", QString::fromLatin1(actor)), "Invalid");
        if (scenario == "bad_main" || scenario == "bad_T") {
            EXPECT_FALSE(model);
            EXPECT_EQ(referenceStatus("MAP", QString::fromLatin1(actor)), "Invalid");
        } else {
            ASSERT_TRUE(model);
            EXPECT_EQ(model.value().parts.isEmpty(), scenario == "T_as_main");
            EXPECT_EQ(model.value().textures.size(), scenario == "missing_T" ? 0 : 3);
        }
        confirmEditorBuild(w);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
        const auto status = w.findChild<QLabel*>("buildStatus")->text();
        auto* history = w.findChild<QListWidget*>("history");
        ASSERT_EQ(history->count(), 1);
        const QDir build(history->item(0)->data(Qt::UserRole).toString());
        auto manifest = QJsonDocument::fromJson(read(build.filePath("manifest.json"))).object();
        EXPECT_EQ(manifest["status"].toString(), status == "编译成功" ? "succeeded" : "failed");
        EXPECT_EQ(manifest["family"].toString(), familyNames.at(family));
        const QMap<QString, QByteArray> rejected{{"missing_T", "actorT.mdl"}, {"bad_T", "actorT.mdl"},
            {"bad_main", "actor.mdl"}, {"T_as_main", "actorT.mdl"}, {"bad_spr", "glow.spr"},
            {"used_bad_wad", "grid.wad"}, {"extra_declared_bad_wad", "unused.wad"}, {"missing_wav", "sound/ambience/fan.wav"},
            {"bad_wav", "sound/ambience/fan.wav"}};
        if (rejected.contains(scenario)) {
            EXPECT_EQ(status, "编译失败");
            EXPECT_FALSE(QFileInfo::exists(build.filePath("level.bsp")));
            const auto log = read(build.filePath("build.log"));
            EXPECT_TRUE(log.contains("build.resources"));
            EXPECT_TRUE(log.contains(rejected.value(scenario)));
            EXPECT_TRUE(manifest["stages"].toArray().isEmpty());
        } else {
            EXPECT_EQ(status, "编译成功") << read(build.filePath("build.log")).right(2500).toStdString();
        }
        if (status == "编译成功") {
            EXPECT_EQ(manifest["stages"].toArray().size(), 4);
            const auto delivery = manifest["texture_delivery"].toString();
            EXPECT_TRUE(delivery == "embedded" || delivery == "package");
            const auto bsp = readBsp(build.filePath("level.bsp"));
            ASSERT_TRUE(bsp);
            QStringList references;
            for (const auto& entity : bsp.value().entityRecords)
                for (const auto& field : entity.fields)
                    if (field.key == "model") references << field.value;
            EXPECT_TRUE(references.contains(QString::fromLatin1(actor)));
            EXPECT_TRUE(references.contains("sprites/glow.spr"));
            for (const auto* name : {"models/actor.mdl", "models/actorT.mdl", "sprites/glow.spr", "sound/ambience/fan.wav"})
                EXPECT_EQ(read(build.filePath("package/" + QString(name))), read(dir.filePath(name)));
        }
        EXPECT_EQ(read(p.map), map);
    }
}
TEST(MapEditor, ImportsPngJpegAndBmpIntoAnUntitledDraft) {
    QTemporaryDir tmp;
    Window w;
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    for (const QString format : {QStringLiteral("PNG"), QStringLiteral("JPEG"), QStringLiteral("BMP")}) {
        QImage pixels(32, 16, QImage::Format_ARGB32);
        pixels.fill(qRgb(24, 80, 110));
        if (format == "PNG") pixels.setPixel(0, 0, qRgba(0, 0, 0, 0));
        const auto path = tmp.filePath("sample." + format.toLower());
        ASSERT_TRUE(pixels.save(path, format.toLatin1().constData()));
        const auto saved = gams::testImport::importTexture(w, path, format);
        ASSERT_TRUE(saved) << saved.error().message.toStdString();
        EXPECT_TRUE(editor->hasMaterial(format == "PNG" ? "{PNG" : format));
        EXPECT_TRUE(studio->draft()->firstValue(0, "wad").contains(QFileInfo(saved.value()).fileName()));
    }
}
TEST(MapEditor, ImportsImageAndEmbedsUsedTexturesThroughF9) {
    const auto tools = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    if (tools.isEmpty()) GTEST_SKIP() << "Requires local VHLT";
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("image-room-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (const auto name : {"room.map", "grid.wad", "room.rad"})
        ASSERT_TRUE(QFile::copy(fixture + name, tmp.filePath(name)));
    Project p{tmp.path(), tmp.filePath("room.map"), tmp.filePath("room.rad"), tmp.filePath("room.bsp"), {tmp.filePath("grid.wad")}};
    QImage tiles(64, 32, QImage::Format_RGB32);
    for (int y = 0; y < tiles.height(); ++y)
        for (int x = 0; x < tiles.width(); ++x)
            tiles.setPixel(x, y, (x/8+y/8)%2 ? qRgb(37, 130, 183) : qRgb(230, 195, 72));
    const auto png = tmp.filePath("tile.png");
    ASSERT_TRUE(tiles.save(png));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap saved;
    for (const auto& key : prefs.allKeys()) saved.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(p));
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto imported = gams::testImport::importTexture(w, png, "GAMS_TILE");
    ASSERT_TRUE(imported) << imported.error().message.toStdString();
    ASSERT_TRUE(QFileInfo::exists(imported.value()));
    EXPECT_FALSE(gams::testImport::importTexture(w, png, "GAMS_TILE"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    ASSERT_TRUE(draft->paintFace(0, 0, 5, "GAMS_TILE"));
    studio->refreshDraft();
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::VHLT));
    w.findChild<QLineEdit*>("toolDir")->setText(tools);
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功")
        << w.findChild<QPlainTextEdit*>("console")->toPlainText().right(4000).toStdString();
    const auto* history = w.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    QDir build(history->item(0)->data(Qt::UserRole).toString());
    const auto bsp = readBsp(build.filePath("level.bsp"));
    ASSERT_TRUE(bsp);
    bool found = false;
    for (const auto& texture : bsp.value().textures) {
        EXPECT_TRUE(texture.embedded);
        if (texture.name == "GAMS_TILE") {
            found = true;
            EXPECT_EQ(texture.width, 64u);
            EXPECT_EQ(texture.height, 32u);
        }
    }
    EXPECT_TRUE(found);
    ASSERT_TRUE(writeFile(p.map, draft->document().originalBytes()));
    ASSERT_TRUE(QFile::copy(build.filePath("level.bsp"), p.bsp));
    Window reopened;
    ASSERT_TRUE(reopened.openProject(tmp.filePath("project.gams")));
    reopened.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::VHLT));
    reopened.findChild<QLineEdit*>("toolDir")->setText(tools);
    reopened.findChild<QPushButton*>("build")->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return !reopened.busy(); }, 60000));
    ASSERT_EQ(reopened.findChild<QLabel*>("buildStatus")->text(), "编译成功")
        << reopened.findChild<QPlainTextEdit*>("console")->toPlainText().right(4000).toStdString();
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) {
        tmp.setAutoRemove(false);
        qInfo() << "Image texture room:" << tmp.path();
    }
}
TEST(MapEditor, CounterStrikeHostageProfileCompilesWithLocalVhlt) {
    const QString tools = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    const QString fgd = qEnvironmentVariable("GAMS_CS_FGD");
    if (tools.isEmpty() || fgd.isEmpty()) GTEST_SKIP() << "Requires local VHLT and Counter-Strike FGD";
    const QStringList classes{"info_player_start", "info_player_deathmatch", "hostage_entity", "func_hostage_rescue"};
    const auto catalog = FgdCatalog::read(fgd);
    ASSERT_TRUE(catalog);
    for (const auto& name : classes) ASSERT_TRUE(catalog.value().classes().contains(name)) << name.toStdString();

    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("cs-rescue-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    const auto room = MapDocument::read(fixture + "room.map");
    ASSERT_TRUE(room);
    MapDraft draft(room.value());
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "info_player_deathmatch"}, {"origin", "-80 80 40"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "hostage_entity"}, {"origin", "80 64 8"}}));
    MapDraft volume(room.value());
    ASSERT_TRUE(volume.addBox({-112, -112, 1}, {-48, -48, 80}, "GRID"));
    const auto brush = volume.document().entities().first().brushes.last().span;
    QByteArray source = draft.document().originalBytes() + "\n{\n\"classname\" \"func_hostage_rescue\"\n";
    source.append(volume.document().view(brush));
    source += "\n}\n";
    Project project{tmp.path(), tmp.filePath("cs_gams_rescue.map"), tmp.filePath("room.rad"),
                    tmp.filePath("cs_gams_rescue.bsp"), {tmp.filePath("grid.wad")}};
    ASSERT_TRUE(writeFile(project.map, source));
    ASSERT_TRUE(QFile::copy(fixture + "grid.wad", project.wads.first()));
    ASSERT_TRUE(QFile::copy(fixture + "room.rad", project.rad));

    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap previous;
    for (const auto& key : prefs.allKeys()) previous.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    prefs.setValue("editor/build/stageArguments", QVariantMap{{"CSG", "-nowadtextures"}});
    const QString profile = "Counter-Strike";
    prefs.setValue("editor/game/profile", "Half-Life");
    prefs.setValue("editor/game/profiles", QVariantMap{{profile, QVariantMap{
        {"family", "VHLT"}, {"tools", tools}, {"fgds", QStringList{fgd}}, {"enabled", true}}}});
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(project));
    QTimer::singleShot(0, &w, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* profiles = dialog->findChild<QComboBox*>("gameProfiles");
        ASSERT_TRUE(profiles);
        profiles->setCurrentText(profile);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    w.findChild<QAction*>("configureStudio")->trigger();
    ASSERT_EQ(prefs.value("editor/game/profile").toString(), profile);
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_EQ(studio->gameFgdPaths(), QStringList{fgd});
    ASSERT_EQ(w.findChild<QComboBox*>("family")->currentIndex(), int(Family::VHLT));
    ASSERT_EQ(w.findChild<QLineEdit*>("toolDir")->text(), tools);
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功")
        << w.findChild<QPlainTextEdit*>("console")->toPlainText().right(3000).toStdString();
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    const QDir build(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(build.filePath("manifest.json"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
    const auto stages = QJsonDocument::fromJson(manifest.readAll()).object()["stages"].toArray();
    ASSERT_EQ(stages.size(), 4);
    for (int i = 0; i < stages.size(); ++i) {
        EXPECT_EQ(stages[i].toObject()["stage"].toString(), stageNames[i]);
        EXPECT_EQ(stages[i].toObject()["family"].toString(), "VHLT");
    }
    const auto result = readBsp(build.filePath("level.bsp"));
    ASSERT_TRUE(result);
    const auto& bsp = result.value();
    EXPECT_EQ(bsp.version, 30);
    EXPECT_GT(bsp.lumps[4].length, 0);
    EXPECT_GT(bsp.litFaces, 0);
    EXPECT_TRUE(std::any_of(bsp.textures.begin(), bsp.textures.end(),
        [](const Texture& texture) { return texture.name == "GRID" && texture.embedded; }));
    for (const auto& name : classes) {
        EXPECT_EQ(std::count_if(bsp.entityRecords.begin(), bsp.entityRecords.end(),
            [&](const BspEntity& entity) { return entity.classname == name; }), 1) << name.toStdString();
    }
    EXPECT_EQ(bsp.lumps[14].count, 2);
    ASSERT_TRUE(QFile::copy(build.filePath("level.bsp"), project.bsp));
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) {
        tmp.setAutoRemove(false);
        qInfo() << "Counter-Strike rescue project:" << tmp.path();
    }
}
TEST(MapEditor, F9BuildsExactEditedRoomThroughSelectedBackends) {
    const QString root = qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath());
    QTemporaryDir tmp(QDir(root).filePath("editor-room-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (const auto& name : {"room.map", "grid.wad", "room.rad"})
        ASSERT_TRUE(QFile::copy(fixture + name, tmp.filePath(name)));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad"),
                            tmp.filePath("workshop.wad")));
    Project project{tmp.path(),
                    tmp.filePath("room.map"),
                    tmp.filePath("room.rad"),
                    {},
                    {tmp.filePath("grid.wad"), tmp.filePath("workshop.wad")}};
    auto before = hashFile(project.map);
    ASSERT_TRUE(before);
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(project));
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    const auto& worldPairs = draft.document().entities().first().pairs;
    for (int i = 0; i < worldPairs.size(); ++i) {
        if (draft.display(worldPairs[i].key) != "wad")
            continue;
        ASSERT_TRUE(draft.apply(draft.revision(),
                                {{PairAction::Set, 0, draft.pairId(0, i), "wad", "grid.wad;workshop.wad"}}));
        break;
    }
    // Rebuild the entire room shell from one solid; the fixture contributes only its entities and assets.
    int originalWalls = int(draft.document().entities().first().brushes.size());
    for (int i=originalWalls-1;i>=0;--i) ASSERT_TRUE(draft.removeBrush(0,i));
    ASSERT_TRUE(draft.addBox({-144,-144,-16},{144,144,144},"GRID"));
    auto shell=BrushReshape::hollow(draft,BrushScene::build(draft).brushes.first(),16);
    ASSERT_TRUE(shell);
    ASSERT_TRUE(shell.value().commit(draft));
    ASSERT_EQ(draft.document().entities().first().brushes.size(),6);
    ASSERT_TRUE(draft.addBox({-88,-4,0},{88,4,96},"GRID"));
    ASSERT_TRUE(draft.addBox({-24,-12,0},{24,12,72},"GRID"));
    auto door = BrushReshape::carve(draft, BrushScene::build(draft), {0,7});
    ASSERT_TRUE(door);
    ASSERT_EQ(door.value(),1);
    EXPECT_FALSE(BrushScene::build(draft).blocksCamera({0,0,36}));
    ASSERT_TRUE(draft.addBox({16, 32, 0}, {96, 80, 32}, "GRID"));
    const auto box = BrushScene::build(draft).brushes.last();
    auto cut = BrushReshape::cut(draft, box, {16, 0, 0}, {96, 0, 32}, {0, -64, 0}, ClipSide::Arrow);
    ASSERT_TRUE(cut);
    ASSERT_TRUE(cut.value().commit(draft));
    auto drag = BrushReshape::drag(draft, BrushScene::build(draft).brushes.last(), {{96, 80, 32}}, {0, 0, 16});
    ASSERT_TRUE(drag);
    ASSERT_TRUE(drag.value().commit(draft));
    auto stamp = BrushStamp::capture(draft, BrushScene::build(draft).brushes.last());
    ASSERT_TRUE(stamp);
    auto copy = stamp.value().place(draft, 0, {0, -112, 0});
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy.value().commit(draft));
    auto turn = BrushStamp::turn(draft, BrushScene::build(draft).brushes.last(), 0, 1, true);
    ASSERT_TRUE(turn);
    ASSERT_TRUE(turn.value().commit(draft));
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Cylinder,{-96,40,0},{-48,88,48},2,8,"GRID"));
    auto pillar=BrushScene::build(draft).brushes.last();
    auto pillarOwner = gams::fixtures::bindBrush(draft, pillar.entity, pillar.index, "func_wall");
    ASSERT_TRUE(pillarOwner);
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge,{-112,-96,0},{-48,-64,32},2,4,"GRID"));
    studio->refreshDraft();
    editor->frame();
    QApplication::processEvents();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(editor->selectedEntity(), studio->activeDraft()->entityIdAt(0));
    QApplication::processEvents();
    bool picked = false;
    QTimer::singleShot(0, &w, [&] {
        auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dlg);
        auto release = qScopeGuard([&] {
            if (dlg->isVisible())
                dlg->reject();
        });
        auto* search = dlg->findChild<QLineEdit*>("materialSearch");
        ASSERT_TRUE(search);
        search->setText("GAMS_RELAY");
        auto* list = dlg->findChild<QListView*>("materialTiles");
        ASSERT_TRUE(list && list->currentIndex().data().toString() == "GAMS_RELAY");
        dlg->findChild<QPushButton*>("applyBrushMaterial")->click();
        picked = true;
    });
    editor->findChild<QPushButton*>("browseMaterial")->click();
    ASSERT_TRUE(picked);
    ASSERT_TRUE(draft.document().originalBytes().contains("GAMS_RELAY"));
    const QString shot = qEnvironmentVariable("GAMS_EDITOR_SCREENSHOT");
    if (!shot.isEmpty())
        EXPECT_TRUE(w.grab().save(shot));
    BrushKeys structures{pillarOwner.value(), {0, int(draft.document().entities().first().brushes.size()) - 1}};
    ASSERT_TRUE(BrushSelection::align(draft, BrushScene::build(draft), structures, 2, BrushAlignment::Maximum));
    ASSERT_TRUE(BrushSelection::setGroup(draft, BrushScene::build(draft), structures, QUuid::createUuid()));
    ASSERT_TRUE(BrushSelection::mirror(draft, BrushScene::build(draft), structures, 0));
    ASSERT_TRUE(BrushSelection::transformComponents(draft, BrushScene::build(draft), structures,
                                                    {{4, -4, 6}, {0, 0, 12}, {0.75f, 0.875f, 1.125f}}));
    auto clipboard = BrushClipboard::capture(draft, structures);
    ASSERT_TRUE(clipboard);
    auto series = clipboard.value().pasteSeries(draft, {2,{32,0,32},{0,0,15}});
    ASSERT_TRUE(series) << series.error().message.toStdString();
    ASSERT_EQ(draft.document().originalBytes().count("GAMS-GROUP"), 6);
    const int panel = int(draft.document().entities().first().brushes.size());
    ASSERT_TRUE(draft.addBox({-24,-2,0},{-1,2,72},"GRID"));
    ASSERT_TRUE(draft.addBox({1,-2,0},{24,2,72},"GRID"));
    auto boundDoor = draft.convertBrushes({{0,panel},{0,panel+1}}, "func_door");
    ASSERT_TRUE(boundDoor);
    const int doorId = boundDoor.value().cbegin()->first;
    ASSERT_EQ(draft.document().entities()[draft.rowOfEntity(doorId)].brushes.size(),2);
    ASSERT_TRUE(draft.addBox({-52,8,40},{-44,12,48},"GRID"));
    const int switchBrush = int(draft.document().entities().first().brushes.size()) - 1;
    auto button = gams::fixtures::bindBrush(draft, 0, switchBrush, "func_button");
    ASSERT_TRUE(button);
    auto doorName = DoorConnection{button.value().first, doorId}.apply(draft, draft.revision());
    ASSERT_TRUE(doorName);
    ASSERT_FALSE(doorName.value().isEmpty());
    studio->refreshDraft();
    const auto main = qEnvironmentVariable("GAMS_EDITOR_VHLT");
    const auto light = qEnvironmentVariable("GAMS_EDITOR_SDLIGHT");
    const bool real = !main.isEmpty() && !light.isEmpty();
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(real ? Family::VHLT : Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(real ? main : QString(MOCK_DIR));
    w.findChild<QComboBox*>("RADFamily")->setCurrentIndex(1 + int(real ? Family::SDHLT : Family::Mock));
    w.findChild<QLineEdit*>("RADDirectory")->setText(real ? light : QString(MOCK_DIR));
    confirmEditorBuild(w);
    ASSERT_TRUE(w.busy());
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功")
        << w.findChild<QPlainTextEdit*>("console")->toPlainText().right(3000).toStdString();
    QDir builds(tmp.filePath("build_qa"));
    const auto dirs = builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    ASSERT_EQ(dirs.size(), 1);
    QDir build(builds.filePath(dirs.first()));
    EXPECT_EQ(hashFile(build.filePath("snapshot/level.map")).value(), studio->draft()->document().sha256());
    EXPECT_EQ(hashFile(project.map).value(), before.value());
    QFile f(build.filePath("manifest.json"));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    auto stages = QJsonDocument::fromJson(f.readAll()).object()["stages"].toArray();
    ASSERT_EQ(stages.size(), 4);
    EXPECT_EQ(stages[0].toObject()["family"].toString(), familyNames[int(real ? Family::VHLT : Family::Mock)]);
    EXPECT_EQ(stages[3].toObject()["family"].toString(), familyNames[int(real ? Family::SDHLT : Family::Mock)]);
    EXPECT_TRUE(QFileInfo::exists(build.filePath("level.bsp")));
    if (real) {
        auto bsp=readBsp(build.filePath("level.bsp"));
        ASSERT_TRUE(bsp);
        const auto doorRows = bsp.value().targetDefinitions.value(doorName.value());
        ASSERT_EQ(doorRows.size(), 1);
        const auto& doorEntity = bsp.value().entityRecords.at(doorRows.first());
        EXPECT_EQ(doorEntity.classname, "func_door");
        EXPECT_EQ(std::count_if(bsp.value().entityRecords.cbegin(), bsp.value().entityRecords.cend(),
            [&](const BspEntity& e) {
                return e.classname == "func_button" && std::any_of(e.fields.begin(), e.fields.end(),
                    [&](const EntityField& f) { return f.key == "target" && f.value == doorName.value(); });
            }), 1);
        EXPECT_EQ(std::count_if(doorEntity.fields.begin(), doorEntity.fields.end(), [](const auto& field) {
            return field.key == "model" && field.value.startsWith('*');
        }), 1);
        EXPECT_TRUE(std::any_of(bsp.value().textures.begin(),bsp.value().textures.end(),
                                [](const auto& t){return t.name.compare("GAMS_RELAY",Qt::CaseInsensitive)==0;}));
    }
    w.findChild<QComboBox*>("RADFamily")->setCurrentIndex(0);
    if (real && !qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) {
        tmp.setAutoRemove(false);
        qInfo() << "Verified editor build" << build.path();
    }
}
TEST(CompileOptions, HistoryRestoresOnlyRepresentableQualitySettings) {
    QJsonObject options{{"full_vis", false}, {"fast_vis", true}, {"extra_rad", true}};
    QJsonObject manifest{{"planned_stages", QJsonArray{"CSG", "BSP", "VIS", "RAD"}},
                         {"options", options}, {"editor_profile", "夜景"}};
    for (const bool vis : {false, true}) {
        for (const bool rad : {false, true}) {
            QJsonArray plan{"CSG", "BSP"};
            if (vis) plan.append("VIS");
            if (rad) plan.append("RAD");
            manifest["planned_stages"] = plan;
            auto restored = RecordedBuildQuality::fromManifest(manifest);
            ASSERT_TRUE(restored);
            EXPECT_EQ(restored->vis, vis ? "fast" : "off");
            EXPECT_EQ(restored->rad, rad ? "extra" : "off");
            EXPECT_EQ(restored->profile, "夜景");
        }
    }
    for (const QJsonArray& plan : {QJsonArray{"RAD"}, QJsonArray{"CSG", "VIS", "BSP"},
                                    QJsonArray{"CSG", "BSP", "VIS", "VIS"}}) {
        manifest["planned_stages"] = plan;
        EXPECT_FALSE(RecordedBuildQuality::fromManifest(manifest));
    }
    manifest["planned_stages"] = QJsonArray{"CSG", "BSP", "VIS", "RAD"};
    options["full_vis"] = true;
    manifest["options"] = options;
    EXPECT_FALSE(RecordedBuildQuality::fromManifest(manifest));
    options.remove("fast_vis");
    manifest["options"] = options;
    EXPECT_FALSE(RecordedBuildQuality::fromManifest(manifest));
    manifest.remove("planned_stages");
    manifest.remove("editor_profile");
    manifest["status"] = "succeeded";
    QJsonArray rows;
    for (const auto& stageName : {"CSG", "BSP", "VIS", "RAD"})
        rows.append(QJsonObject{{"stage", stageName}, {"completed", true}});
    manifest["stages"] = rows;
    auto legacy = RecordedBuildQuality::fromManifest(manifest);
    ASSERT_TRUE(legacy);
    EXPECT_EQ(legacy->vis, "full");
    EXPECT_EQ(legacy->profile, "自定义");
    options["extra_rad"] = "true";
    manifest["options"] = options;
    EXPECT_FALSE(RecordedBuildQuality::fromManifest(manifest));
    options["extra_rad"] = true;
    manifest["options"] = options;
    manifest["status"] = "failed";
    EXPECT_FALSE(RecordedBuildQuality::fromManifest(manifest));
}
TEST(MapEditor, FileRunBuildsVisibleSnapshotAndLeavesDraftIntact) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap previous;
    for (const auto& key : prefs.allKeys()) previous.insert(key, prefs.value(key));
    auto restore = qScopeGuard([&] {
        prefs.clear(); // Test main redirects settings to a private temporary directory.
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    QTemporaryDir tmp;
    Project project;
    project.root = tmp.path();
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    project.map = tmp.filePath("room.map");
    project.wads = {tmp.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(fixture + "room.map", project.map));
    ASSERT_TRUE(QFile::copy(fixture + "grid.wad", project.wads.first()));
    const auto diskHash = hashFile(project.map).value();
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(project));
    const auto tools = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    const auto family = tools.isEmpty() ? Family::Mock : Family::VHLT;
    const auto backend = adapterFor(family);
    const auto directory = tools.isEmpty() ? QString(MOCK_DIR) : tools;
    const auto bspProgram = backend->resolveProgram(Stage::BSP, directory);
    ASSERT_FALSE(bspProgram.isEmpty());
    prefs.setValue("editor/compiler/programs", QVariantMap{{"BSP", bspProgram}});
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(family));
    w.findChild<QLineEdit*>("toolDir")->setText(directory);
    for (const auto* id : {"VISFamily", "RADFamily"}) w.findChild<QComboBox*>(id)->setCurrentIndex(0);
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    for (int row = 0; row < draft->document().entities().size(); ++row) {
        const auto id = draft->entityIdAt(row);
        if (draft->firstValue(id, "classname") == "light") editor->setEntityHidden(id, true);
    }
    auto* run = w.findChild<QAction*>("compileEditorDraft");
    ASSERT_TRUE(w.menuBar()->actions().first()->menu()->actions().contains(run));
    QTimer::singleShot(0, &w, [] {
        auto* d = QApplication::activeModalWidget();
        ASSERT_TRUE(d);
        d->findChild<QLineEdit*>("expectedOutputBSP")->setText("level.bsp");
        d->findChild<QCheckBox*>("compileVisibleOnly")->setChecked(true);
        for (const auto* id : {"editorCsgMode_normal", "editorBspMode_normal", "editorVisMode_off", "editorRadMode_off"})
            d->findChild<QRadioButton*>(id)->click();
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    run->trigger();
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 30000));
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    QDir output(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(output.filePath("manifest.json"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
    const auto record = QJsonDocument::fromJson(manifest.readAll()).object();
    EXPECT_EQ(record["status"], "succeeded");
    const auto rows = record["stages"].toArray();
    ASSERT_EQ(rows.size(), 2);
    EXPECT_EQ(rows[1].toObject()["program"], bspProgram);
    EXPECT_EQ(rows[1].toObject()["output_found"], true);
    const auto revision = record["map_revision"].toObject();
    EXPECT_TRUE(revision["visible_only"].toBool());
    EXPECT_EQ(revision["unfiltered_map_sha256"], draft->document().sha256());
    auto frozen = MapDocument::read(output.filePath("snapshot/level.map"));
    ASSERT_TRUE(frozen);
    EXPECT_FALSE(frozen.value().originalBytes().contains("\"light\""));
    EXPECT_TRUE(frozen.value().originalBytes().contains("\"info_player_start\""));
    EXPECT_TRUE(draft->document().originalBytes().contains("\"light\""));
    EXPECT_EQ(hashFile(project.map).value(), diskHash);
    const auto oldBsp = hashFile(output.filePath("level.bsp"));
    ASSERT_TRUE(oldBsp);
    ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname", "info_target"}, {"origin", "16 0 32"},
                                                       {"targetname", "run_map_marker"}}));
    studio->refreshDraft();
    QTimer::singleShot(0, &w, [&] {
        auto* d = QApplication::activeModalWidget();
        ASSERT_TRUE(d);
        d->findChild<QRadioButton*>("editorCsgMode_entities")->click();
        d->findChild<QLineEdit*>("compileSeedDirectory")->setText(output.path());
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    run->trigger();
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 30000));
    ASSERT_EQ(history->count(), 2);
    for (int i = 0; i < history->count(); ++i) {
        QDir other(history->item(i)->data(Qt::UserRole).toString());
        if (other == output) continue;
        QFile log(other.filePath("build.log"));
        ASSERT_TRUE(log.open(QIODevice::ReadOnly));
        auto updated = readBsp(other.filePath("level.bsp"));
        ASSERT_TRUE(updated) << log.readAll().toStdString();
        EXPECT_TRUE(updated.value().targetDefinitions.contains("run_map_marker")) << log.readAll().toStdString();
    }
    EXPECT_EQ(hashFile(output.filePath("level.bsp")).value(), oldBsp.value());
    EXPECT_EQ(hashFile(project.map).value(), diskHash);
}
TEST(MapEditor, F9IgnoresLegacyConverterSettings) {
    QTemporaryDir tmp;
    Project project;
    project.root = tmp.path();
    project.map = tmp.filePath("room.map");
    project.wads = {tmp.filePath("grid.wad")};
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    const auto room = MapDocument::read(fixtures + "room.map");
    ASSERT_TRUE(room);
    const auto& world = room.value().entities().first();
    auto input = room.value().originalBytes();
    input.insert(world.brushes.last().span.end, "\n" + room.value().view(world.brushes.first().span).toByteArray());
    ASSERT_TRUE(writeFile(project.map, input));
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", project.wads.first()));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap previous;
    for (const auto& key : prefs.allKeys()) previous.insert(key, prefs.value(key));
    auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    prefs.setValue("editor/build/useMap2Prop", true);
    prefs.setValue("editor/build/embedTextures", false);
    Window window;
    ASSERT_TRUE(window.createProject(project));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    EditorMaterials materials;
    ASSERT_TRUE(materials.load(project.wads).isEmpty());
    auto files = convertBrushesToMdl(draft, BrushScene::build(draft),
        {{draft.entityIdAt(0), int(world.brushes.size())}}, project.root, "fan", false,
        [&](const QString& key) { return materials.originalImage(key); });
    ASSERT_TRUE(files) << qPrintable(files.error().message);
    studio->refreshDraft();
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    window.findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = QApplication::activeModalWidget();
        ASSERT_TRUE(dialog);
        EXPECT_TRUE(dialog->findChild<QLabel*>("editorBuildPlan")->text().startsWith("CSG"));
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    window.findChild<QAction*>("compileEditorDraft")->trigger();
    ASSERT_TRUE(QTest::qWaitFor([&] { return !window.busy(); }, 60000));
    auto* history = window.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    QDir output(history->item(0)->data(Qt::UserRole).toString());
    QFile manifest(output.filePath("manifest.json")), log(output.filePath("build.log"));
    ASSERT_TRUE(manifest.open(QIODevice::ReadOnly) && log.open(QIODevice::ReadOnly));
    const auto result = QJsonDocument::fromJson(manifest.readAll()).object();
    ASSERT_EQ(result["status"], "succeeded") << log.readAll().toStdString();
    EXPECT_EQ(result["stages"].toArray().size(), 4);
    EXPECT_EQ(result["input_kind"], "draft");
    EXPECT_FALSE(result.contains("map2prop"));
    EXPECT_TRUE(result["package_files"].toObject().contains("models/gams/fan.mdl"));
    EXPECT_TRUE(mdl::open(output.filePath("package/models/gams/fan.mdl")));
    EXPECT_TRUE(QFileInfo::exists(output.filePath("package.zip")));
    EXPECT_EQ(MapDocument::read(project.map).value().originalBytes(), input);
}
TEST(CompileOptions, ProfilesIgnoreLegacyToolSetting) {
    QTemporaryDir dir;
    QSettings prefs(dir.filePath("map2prop.ini"), QSettings::IniFormat);
    for (const bool enabled : {false, true}) {
        prefs.setValue("editor/build/useMap2Prop", enabled);
        CompileOptions dialog(prefs, "normal", "normal", nullptr);
        dialog.findChild<QComboBox*>("compileProfiles")->setCurrentIndex(1);
        EXPECT_TRUE(dialog.findChild<QLabel*>("editorBuildPlan")->text().startsWith("CSG"));
        dialog.accept();
        EXPECT_EQ(prefs.value("editor/build/useMap2Prop").toBool(), enabled);
    }
}
TEST(CompileOptions, NormalAndExpertShareTheActualRunPlan) {
    QTemporaryDir root;
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::StartBuild);
    dialog.show();
    auto* summary = dialog.findChild<QLabel*>("editorBuildPlan");
    auto* ok = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    auto radio = [&](const char* name) { return dialog.findChild<QRadioButton*>(name); };
    radio("editorCsgMode_entities")->click();
    EXPECT_TRUE(radio("editorBspMode_off")->isChecked());
    EXPECT_FALSE(ok->isEnabled());
    dialog.findChild<QLineEdit*>("compileSeedDirectory")->setText(root.path());
    EXPECT_TRUE(ok->isEnabled());
    radio("editorCsgMode_normal")->click();
    radio("editorBspMode_normal")->click();
    radio("editorVisMode_fast")->click();
    auto* toggle = dialog.findChild<QPushButton*>("compileModeSwitch");
    const auto evidence = qEnvironmentVariable("GAMS_RUN_MAP_SCREENSHOTS");
    auto capture = [&](const QString& file) {
        if (evidence.isEmpty()) return;
        QApplication::processEvents();
        dialog.adjustSize();
        EXPECT_TRUE(dialog.grab().save(QDir(evidence).filePath(file)));
    };
    capture("run-normal.png");
    toggle->click();
    auto* list = dialog.findChild<QListWidget*>("compileCommands");
    list->setCurrentRow(2);
    EXPECT_TRUE(dialog.findChild<QComboBox*>("editorVisMode")->isVisible());
    dialog.findChild<QPushButton*>("compileCommandDown")->click();
    EXPECT_EQ(summary->text(), "CSG → BSP → RAD → VIS");
    capture("run-expert.png");
    list->item(3)->setCheckState(Qt::Unchecked);
    toggle->click();
    EXPECT_TRUE(radio("editorVisMode_off")->isChecked());
    EXPECT_EQ(summary->text(), "CSG → BSP → RAD");
    toggle->click();
    dialog.findChild<QLineEdit*>("compileProfileName")->setText("后置可见性");
    dialog.findChild<QPushButton*>("addCompileProfile")->click();
    auto* profiles = dialog.findChild<QComboBox*>("compileProfiles");
    profiles->setCurrentText("标准编译");
    EXPECT_EQ(summary->text(), "CSG → BSP → VIS → RAD");
    profiles->setCurrentText("后置可见性");
    EXPECT_EQ(list->item(3)->data(Qt::UserRole).toInt(), 2);
    EXPECT_EQ(summary->text(), "CSG → BSP → RAD");
    dialog.reject();
    EXPECT_EQ(prefs.allKeys(), QStringList{"editor/build/expertView"});
    EXPECT_TRUE(prefs.value("editor/build/expertView").toBool());
}
TEST(CompileOptions, ExpertCommandRowsEditInsertRemoveAndRestore) {
    QTemporaryDir dir;
    QSettings prefs(dir.filePath("commands.ini"), QSettings::IniFormat);
    prefs.setValue("editor/build/expertView", true);
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {}, {},
                          [] { return QMap<Stage, Family>{{Stage::CSG, Family::SDHLT}}; });
    dialog.show();
    auto* list = dialog.findChild<QListWidget*>("compileCommands");
    auto* field = dialog.findChild<QLineEdit*>("stageArgumentsCSG");
    auto* variables = dialog.findChild<QPushButton*>("compileParameterMenu")->menu();
    auto* remove = dialog.findChild<QPushButton*>("compileCommandDelete");
    auto* create = dialog.findChild<QPushButton*>("compileCommandNew")->menu();
    EXPECT_EQ(create->actions().size(), 4);
    field->setText("-wadinclude \"old room\"");
    field->setSelection(field->text().indexOf("old"), 3);
    for (auto* action : variables->actions())
        if (action->data() == "$file") action->trigger();
    EXPECT_EQ(field->text(), "-wadinclude \"$file room\"");
    variables->actions().first()->trigger();
    variables->actions().first()->trigger();
    auto* parameters = dialog.findChild<QListWidget*>("compilerParameterList");
    ASSERT_TRUE(parameters && parameters->isVisible());
    parameters->findItems("-verbose", Qt::MatchExactly).first()->setCheckState(Qt::Checked);
    EXPECT_EQ(field->text(), "-wadinclude \"$file room\" -verbose " + stageMapOperand);
    EXPECT_EQ(list->item(0)->text(), "$csg_exe " + field->text());
    const auto evidence = qEnvironmentVariable("GAMS_RUN_MAP_SCREENSHOTS");
    if (!evidence.isEmpty()) {
        QApplication::processEvents();
        dialog.adjustSize();
        EXPECT_TRUE(dialog.grab().save(QDir(evidence).filePath("command-parameters.png")));
    }
    list->setCurrentRow(2);
    QTimer::singleShot(0, &dialog, [&] {
        auto* copies = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(copies);
        const auto close = qScopeGuard([&] { copies->reject(); });
        auto* rows = copies->findChild<QTableWidget*>("copyFileRows");
        ASSERT_TRUE(rows);
        copies->findChild<QPushButton*>("addFileCopy")->click();
        ASSERT_EQ(rows->rowCount(), 1);
        EXPECT_EQ(rows->item(0, 0)->text(), "$file.bsp");
    });
    dialog.findChild<QPushButton*>("editStageFileCopies")->click();
    remove->click();
    EXPECT_TRUE(list->item(2)->isHidden());
    EXPECT_EQ(dialog.visMode(), "off");
    auto* insertVis = create->actions().at(2);
    ASSERT_TRUE(insertVis->isEnabled());
    insertVis->trigger();
    EXPECT_EQ(dialog.visMode(), "normal");
    EXPECT_FALSE(list->item(2)->isHidden());
    EXPECT_EQ(list->currentRow(), 2);
    dialog.findChild<QPushButton*>("compileCommandDown")->click();
    EXPECT_TRUE(list->currentItem()->text().startsWith("$vis_exe "));
    EXPECT_TRUE(dialog.findChild<QComboBox*>("editorVisMode")->isVisible());
    remove->click();
    dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
    CompileOptions reopened(prefs, "off", "normal", nullptr);
    auto* saved = reopened.findChild<QListWidget*>("compileCommands");
    EXPECT_TRUE(saved->item(3)->isHidden());
    EXPECT_EQ(saved->item(0)->text(), list->item(0)->text());
    auto* del = reopened.findChild<QPushButton*>("compileCommandDelete");
    for (int i = 0; i < 3; ++i) del->click();
    EXPECT_EQ(saved->currentRow(), -1);
    EXPECT_FALSE(del->isEnabled());
    EXPECT_FALSE(reopened.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->isEnabled());
    reopened.reject();
    EXPECT_EQ(prefs.value("editor/build/removedCommands").toStringList(), QStringList{"VIS"});
}
TEST(CompileOptions, ExpertChecksShowHelpAndRoundTripCommandText) {
    auto* hints = QApplication::styleHints();
    const auto restore = qScopeGuard([&] { hints->unsetColorScheme(); });
    hints->setColorScheme(Qt::ColorScheme::Dark);
    QTemporaryDir root;
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    prefs.setValue("editor/build/expertView", true);
    auto available = [] {
        return QMap<Stage, Family>{{Stage::CSG, Family::UnifiedHLTools}, {Stage::VIS, Family::SDHLT},
                                   {Stage::RAD, Family::UnifiedHLTools}};
    };
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::StartBuild, {}, {}, [] {}, available);
    QComboBox output;
    output.addItem("检查构建（QA）");
    QSpinBox threads, timeout;
    threads.setSpecialValueText("编译器默认值");
    timeout.setMaximum(3600);
    timeout.setSuffix(" 秒");
    timeout.setValue(600);
    dialog.addBuildLimits(output, threads, timeout);
    dialog.show();
    QApplication::processEvents();
    auto* commands = dialog.findChild<QListWidget*>("compileCommands");
    auto* list = dialog.findChild<QListWidget*>("compilerParameterList");
    auto* help = dialog.findChild<QLabel*>("compilerParameterDescription");
    auto* field = dialog.findChild<QLineEdit*>("stageArgumentsCSG");
    auto* decimal = dialog.findChild<QDoubleSpinBox*>("compilerParameterDecimal");
    auto* apply = dialog.findChild<QPushButton*>("compilerParameterAdd");
    ASSERT_TRUE(list && list->isVisible() && commands && help && field && decimal && apply);
    EXPECT_FALSE(dialog.findChild<QLineEdit*>("compileProgram"));
    EXPECT_FALSE(dialog.findChild<QLineEdit*>("compileProfileName")->isVisible());
    EXPECT_FALSE(apply->isVisible());
    EXPECT_FALSE(dialog.findChild<QLabel*>("editorBuildPlan")->isVisible());
    auto find = [&](const QString& name) { return list->findItems(name, Qt::MatchExactly).value(0); };
    auto* clip = find("-noclip");
    auto* threshold = find("-brushunion");
    ASSERT_TRUE(clip && threshold);
    auto click = [&](QListWidgetItem* item, bool check) {
        list->scrollToItem(item);
        QApplication::processEvents();
        const auto rect = list->visualItemRect(item);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, rect.topLeft() + QPoint(check ? 8 : 36, rect.height() / 2));
    };
    click(clip, false);
    EXPECT_TRUE(help->text().contains("碰撞外壳"));
    EXPECT_TRUE(field->text().isEmpty());
    click(clip, true);
    EXPECT_EQ(field->text(), "-noclip");
    click(threshold, true);
    EXPECT_FALSE(apply->isVisible());
    EXPECT_TRUE(help->text().contains("重叠笔刷"));
    EXPECT_EQ(field->text(), "-noclip -brushunion 0.1");
    decimal->selectAll();
    QTest::keyClicks(decimal, "0.25");
    EXPECT_EQ(field->text(), "-noclip -brushunion 0.25");
    EXPECT_TRUE(commands->currentItem()->text().contains(field->text()));
    auto checkLayout = [&] {
        QApplication::processEvents();
        auto top = [&](QWidget* w) { return w->mapTo(&dialog, QPoint()).y(); };
        EXPECT_LE(top(commands) + commands->height(), top(list));
        EXPECT_LE(top(list) + list->height(), top(field));
        EXPECT_LE(top(decimal) + decimal->height(), top(field));
        EXPECT_TRUE(commands->viewport()->rect().contains(commands->visualItemRect(commands->item(3)).center()));
        EXPECT_GT(list->visualItemRect(list->item(1)).left(), list->visualItemRect(list->item(0)).left());
        EXPECT_LT(dialog.height(), 590);
    };
    checkLayout();
    RecordProperty("width", dialog.width());
    RecordProperty("height", dialog.height());
    const auto evidence = qEnvironmentVariable("GAMS_RUN_MAP_SCREENSHOTS");
    if (!evidence.isEmpty()) {
        QApplication::processEvents();
        EXPECT_TRUE(dialog.grab().save(QDir(evidence).filePath("expert-checks.png")));
    }
    const QString custom = "-label \"room -noclip $file\"  -wadinclude \"a b.wad\"";
    field->setText(custom + " -BRUSHUNION 0.75 " + stageMapOperand);
    EXPECT_EQ(clip->checkState(), Qt::Unchecked);
    EXPECT_DOUBLE_EQ(decimal->value(), 0.75);
    decimal->setValue(0.3);
    EXPECT_EQ(field->text(), custom + " -brushunion 0.3 " + stageMapOperand);
    click(threshold, true);
    EXPECT_EQ(field->text(), custom + " " + stageMapOperand);
    decimal->setValue(0.5);
    EXPECT_EQ(field->text(), custom + " " + stageMapOperand);
    EXPECT_EQ(apply->text(), "添加参数");
    EXPECT_FALSE(apply->isVisible());
    click(clip, true);
    EXPECT_EQ(field->text(), custom + " -noclip " + stageMapOperand);
    click(clip, true);
    EXPECT_EQ(field->text(), custom + " " + stageMapOperand);
    commands->setCurrentRow(2);
    ASSERT_TRUE(find("-fast") && find("-full"));
    find("-fast")->setCheckState(Qt::Checked);
    EXPECT_EQ(dialog.visMode(), "fast");
    find("-full")->setCheckState(Qt::Checked);
    EXPECT_EQ(find("-fast")->checkState(), Qt::Unchecked);
    EXPECT_EQ(dialog.visMode(), "full");
    find("-full")->setCheckState(Qt::Unchecked);
    EXPECT_EQ(dialog.visMode(), "normal");
    EXPECT_TRUE(dialog.findChild<QLineEdit*>("stageArgumentsVIS")->text().isEmpty());
    commands->setCurrentRow(3);
    ASSERT_TRUE(find("-lights") && find("-drawsample"));
    auto* last = list->item(list->count() - 1);
    click(last, false);
    EXPECT_EQ(list->currentItem(), last);
    EXPECT_TRUE(list->viewport()->rect().contains(list->visualItemRect(last).center()));
    click(find("-gpu"), true);
    EXPECT_TRUE(help->text().contains("Vulkan"));
    EXPECT_EQ(dialog.findChild<QLineEdit*>("stageArgumentsRAD")->text(), "-gpu");
    QApplication::processEvents();
    EXPECT_LE(commands->mapTo(&dialog, commands->rect().bottomLeft()).y(), list->mapTo(&dialog, QPoint()).y());
    EXPECT_GE(help->height(), help->heightForWidth(help->width()));
    if (!evidence.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(evidence).filePath("expert-rad.png")));
    EXPECT_FALSE(find("-lights")->flags().testFlag(Qt::ItemIsUserCheckable));
    list->setCurrentItem(find("-lights"));
    EXPECT_TRUE(help->text().contains("RAD"));
    auto* rad = dialog.findChild<QLineEdit*>("stageArgumentsRAD");
    rad->setText("-gpu -drawsample -32 0 1.5 16 -bounce 4");
    find("-drawsample")->setCheckState(Qt::Unchecked);
    EXPECT_EQ(rad->text(), "-gpu -bounce 4");
    dialog.findChild<QComboBox*>("compileProfiles")->setCurrentText("标准编译");
    EXPECT_EQ(find("-gpu")->checkState(), Qt::Unchecked);
    EXPECT_TRUE(rad->text().isEmpty());
    dialog.reject();
    EXPECT_FALSE(prefs.contains("editor/build/stageArguments"));
}

TEST(CompileOptions, ExpertChecksApplyEditsWithoutResettingInputOrOtherStages) {
    QTemporaryDir root;
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    prefs.setValue("editor/build/expertView", true);
    const QString original = "-cliptype precise -hullfile \"room one.hul\" -threads 2";
    prefs.setValue("editor/build/stageArguments", QVariantMap{{"CSG", original}, {"RAD", "-aocolor 1 2 3 -bounce 7"}});
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {}, {}, [] {
        return QMap<Stage, Family>{{Stage::CSG, Family::SDHLT}, {Stage::RAD, Family::SDHLT}};
    });
    dialog.show();
    auto* list = dialog.findChild<QListWidget*>("compilerParameterList");
    auto* commands = dialog.findChild<QListWidget*>("compileCommands");
    auto* csg = dialog.findChild<QLineEdit*>("stageArgumentsCSG");
    auto* rad = dialog.findChild<QLineEdit*>("stageArgumentsRAD");
    auto* value = dialog.findChild<QSpinBox*>("compilerParameterValue");
    auto* choices = dialog.findChild<QComboBox*>("compilerParameterChoices");
    auto* operand = dialog.findChild<QLineEdit*>("compilerParameterOperand");
    auto* color = dialog.findChild<QLineEdit*>("compilerParameterColor");
    ASSERT_TRUE(list && commands && csg && rad && value && choices && operand && color);
    auto select = [&](const QString& flag) {
        auto* item = list->findItems(flag, Qt::MatchExactly).value(0);
        ASSERT_TRUE(item);
        list->setCurrentItem(item);
    };
    select("-threads");
    select("-cliptype");
    EXPECT_EQ(choices->currentText(), "precise");
    EXPECT_EQ(csg->text(), original);
    choices->setCurrentText("legacy");
    EXPECT_EQ(csg->text(), "-cliptype legacy -hullfile \"room one.hul\" -threads 2");
    select("-threads");
    value->selectAll();
    QTest::keyClicks(value, "16");
    EXPECT_TRUE(csg->text().endsWith("-threads 16"));
    value->stepDown();
    EXPECT_TRUE(csg->text().endsWith("-threads 15"));
    select("-hullfile");
    const auto before = csg->text();
    operand->setText("\"missing");
    EXPECT_EQ(csg->text(), before);
    operand->setText("room.hul");
    operand->setCursorPosition(4);
    QTest::keyClicks(operand, " two");
    EXPECT_EQ(operand->cursorPosition(), 8);
    EXPECT_EQ(csg->text(), "-cliptype legacy -hullfile \"room two.hul\" -threads 15");
    EXPECT_TRUE(commands->currentItem()->text().contains(csg->text()));
    commands->setCurrentRow(3);
    select("-bounce");
    EXPECT_EQ(value->value(), 7);
    value->setValue(0);
    select("-aocolor");
    color->setText("16 32");
    EXPECT_EQ(rad->text(), "-aocolor 1 2 3 -bounce 0");
    QTest::keyClicks(color, " 48");
    EXPECT_EQ(rad->text(), "-aocolor 16 32 48 -bounce 0");
    select("-drawsample");
    operand->setText("-32 0 1 16");
    EXPECT_EQ(rad->text(), "-aocolor 16 32 48 -bounce 0");
    list->currentItem()->setCheckState(Qt::Checked);
    operand->setText("0 0 0");
    EXPECT_TRUE(rad->text().endsWith("-drawsample -32 0 1 16"));
    operand->setText("0 0 -1 64");
    EXPECT_TRUE(rad->text().endsWith("-drawsample 0 0 -1 64"));
    commands->setCurrentRow(0);
    select("-threads");
    EXPECT_EQ(value->value(), 15);
    EXPECT_EQ(prefs.value("editor/build/stageArguments").toMap().value("CSG"), original);
    dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
    const auto saved = prefs.value("editor/build/stageArguments").toMap();
    EXPECT_EQ(saved.value("CSG"), "-cliptype legacy -hullfile \"room two.hul\" -threads 15");
    EXPECT_EQ(saved.value("RAD"), "-aocolor 16 32 48 -bounce 0 -drawsample 0 0 -1 64");
}

TEST(CompileOptions, ExpertChecksGuardInvalidAndRepeatedArguments) {
    QTemporaryDir root;
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    prefs.setValue("editor/build/expertView", true);
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {}, {},
                          [] { return QMap<Stage, Family>{{Stage::CSG, Family::SDHLT}}; });
    dialog.show();
    auto* list = dialog.findChild<QListWidget*>("compilerParameterList");
    auto* field = dialog.findChild<QLineEdit*>("stageArgumentsCSG");
    auto* help = dialog.findChild<QLabel*>("compilerParameterDescription");
    auto* wad = list->findItems("-wadinclude", Qt::MatchExactly).value(0);
    ASSERT_TRUE(wad && field && help);
    wad->setCheckState(Qt::Checked);
    EXPECT_EQ(wad->checkState(), Qt::Unchecked);
    EXPECT_TRUE(help->text().contains("填写参数值"));
    EXPECT_TRUE(field->text().isEmpty());
    dialog.findChild<QLineEdit*>("compilerParameterOperand")->setText("a b.wad");
    wad->setCheckState(Qt::Checked);
    EXPECT_EQ(field->text(), "-wadinclude \"a b.wad\"");
    dialog.findChild<QLineEdit*>("compilerParameterOperand")->setText("other.wad");
    EXPECT_EQ(field->text(), "-wadinclude \"a b.wad\"");
    EXPECT_TRUE(dialog.findChild<QPushButton*>("compilerParameterAdd")->isVisible());
    dialog.findChild<QPushButton*>("compilerParameterAdd")->click();
    wad->setCheckState(Qt::Unchecked);
    EXPECT_EQ(wad->checkState(), Qt::Checked);
    EXPECT_TRUE(help->text().contains("多处"));
    EXPECT_EQ(field->text(), "-wadinclude \"a b.wad\" -wadinclude other.wad");
    field->setText("-label \"bad");
    list->findItems("-verbose", Qt::MatchExactly).first()->setCheckState(Qt::Checked);
    EXPECT_EQ(field->text(), "-label \"bad");
    EXPECT_TRUE(help->text().contains("双引号"));
}

TEST(CompileOptions, HltoolsPickerExplainsAndSavesStageArguments) {
    QTemporaryDir root;
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    prefs.setValue("editor/build/stageArguments", QVariantMap{{"RAD", "-label \"my room\""}});
    auto available = [] {
        return QMap<Stage, Family>{{Stage::CSG, Family::UnifiedHLTools}, {Stage::BSP, Family::UnifiedHLTools},
                                  {Stage::VIS, Family::UnifiedHLTools}, {Stage::RAD, Family::UnifiedHLTools}};
    };
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {}, {}, available);
    dialog.show();
    auto* stage = dialog.findChild<QComboBox*>("compilerParameterStage");
    auto* option = dialog.findChild<QComboBox*>("compilerParameterOption");
    auto* help = dialog.findChild<QLabel*>("compilerParameterDescription");
    auto* add = dialog.findChild<QPushButton*>("compilerParameterAdd");
    auto* value = dialog.findChild<QSpinBox*>("compilerParameterValue");
    auto* rad = dialog.findChild<QLineEdit*>("stageArgumentsRAD");
    EXPECT_TRUE(stage->isVisible());
    EXPECT_EQ(stage->count(), 4);
    EXPECT_LT(option->findText("-gpu"), 0);
    stage->setCurrentText("RAD");
    option->setCurrentText("-gpu");
    EXPECT_TRUE(help->text().contains("Vulkan"));
    EXPECT_FALSE(value->isVisible());
    add->click();
    add->click();
    EXPECT_EQ(rad->text(), "-label \"my room\" -gpu");
    option->setCurrentText("-bounce");
    EXPECT_TRUE(help->text().contains("反弹"));
    ASSERT_TRUE(value->isVisible());
    value->setValue(3);
    add->click();
    stage->setCurrentText("VIS");
    option->setCurrentText("-threads");
    value->setValue(4);
    add->click();
    dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
    const auto saved = prefs.value("editor/build/stageArguments").toMap();
    EXPECT_EQ(saved.value("VIS"), "-threads 4");
    ASSERT_EQ(saved.size(), 2);
    auto args = parseStageArguments(saved.value("RAD").toString());
    ASSERT_TRUE(args);
    UnifiedHLToolsAdapter cli;
    auto cmd = cli.buildCommand({Stage::RAD, "hltools", {}, {}, {}, {}}, {}, false, args.value());
    ASSERT_TRUE(cmd);
    EXPECT_EQ(cmd.value().args, (QStringList{"rad", "-label", "my room", "-gpu", "-bounce", "3", "level"}));
}

TEST(CompileOptions, HltoolsPickerTracksBackendChangesAndExpertStageOrder) {
    QTemporaryDir root;
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    QMap<Stage, Family> available;
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::StartBuild, {}, {},
                          [&] { available = {{Stage::RAD, Family::UnifiedHLTools}}; }, [&] { return available; });
    dialog.show();
    auto* option = dialog.findChild<QComboBox*>("compilerParameterOption");
    EXPECT_FALSE(option->isVisible());
    dialog.findChild<QPushButton*>("runMapConfigureTools")->click();
    EXPECT_TRUE(option->isVisible());
    EXPECT_EQ(dialog.findChild<QComboBox*>("compilerParameterStage")->count(), 1);
    dialog.findChild<QPushButton*>("compileModeSwitch")->click();
    EXPECT_FALSE(option->isVisible());
    EXPECT_TRUE(dialog.findChild<QLineEdit*>("stageArgumentsCSG")->isVisible());
    auto* list = dialog.findChild<QListWidget*>("compileCommands");
    list->setCurrentRow(3);
    dialog.findChild<QPushButton*>("compileCommandUp")->click();
    auto* checks = dialog.findChild<QListWidget*>("compilerParameterList");
    ASSERT_TRUE(checks && checks->isVisible());
    EXPECT_EQ(list->currentRow(), 2);
    checks->findItems("-gpu", Qt::MatchExactly).first()->setCheckState(Qt::Checked);
    EXPECT_EQ(dialog.findChild<QLineEdit*>("stageArgumentsRAD")->text(), "-gpu");
    list->setCurrentRow(3);
    EXPECT_FALSE(checks->isVisible());
    EXPECT_FALSE(option->isVisible());
    dialog.reject();
    EXPECT_FALSE(prefs.contains("editor/build/stageArguments"));
}

TEST(CompileOptions, DetectsMixedStageParametersFromTheConfiguredPrograms) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const auto mock = QDir(MOCK_DIR).filePath(MockAdapter{}.candidates(Stage::CSG).first());
    auto install = [&](const QString& name, const QByteArray& help) {
        ASSERT_TRUE(QFile::copy(mock, root.filePath(name + ".exe")));
        ASSERT_TRUE(writeFile(root.filePath((name == "hltools" ? QString("rad") : name) + ".mock-help"), help));
    };
    install("sdhlcsg", "sdHLCSG v1.2.0\nusage: mapfile\n  -brushunion # : warning\n  -onlyents : entities\n");
    install("hlbsp", "hlbsp v3.4 VL34\n  -low | -high : priority\n  -maxnodesize # : size\n"
                     "  -nonulltex: preserve\n  mapfile : mapfile\n");
    install("hlvis", "hlvis v3.4 Final\nusage: hlvis [-threads #] [-full] [-fast] bspfile\n");
    install("hltools", "usage\n  hltools rad [options] <map>\n  -gpu    lighting\n"
                       "     reports -obsolete in prose\n  -bounce <n>    passes\n  -newflag    extra diagnostics\n"
                       "  -ambient <r g b>    ambient light\n  -jitter <n>    different argument count\n");
    ASSERT_TRUE(writeFile(root.filePath("reject-full.mock"), "1"));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("family", int(Family::SDHLT));
    prefs.setValue("toolDir", root.path());
    prefs.setValue("editor/compiler/BSP/family", 1 + int(Family::VHLT));
    prefs.setValue("editor/compiler/BSP/directory", root.path());
    prefs.setValue("editor/compiler/VIS/family", 1 + int(Family::ZHLT));
    prefs.setValue("editor/compiler/VIS/directory", root.filePath("missing"));
    prefs.setValue("editor/compiler/programs", QVariantMap{{"VIS", root.filePath("hlvis.exe")}});
    prefs.setValue("editor/compiler/RAD/family", 1 + int(Family::UnifiedHLTools));
    prefs.setValue("editor/compiler/RAD/directory", root.path());
    Window window;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        auto* stages = dialog->findChild<QComboBox*>("compilerParameterStage");
        auto* options = dialog->findChild<QComboBox*>("compilerParameterOption");
        auto* status = dialog->findChild<QLabel*>("compilerParameterStatus");
        auto* add = dialog->findChild<QPushButton*>("compilerParameterAdd");
        auto* value = dialog->findChild<QSpinBox*>("compilerParameterValue");
        ASSERT_TRUE(stages && options && status && add && value);
        ASSERT_EQ(stages->count(), 4);
        auto ready = [&](int index) {
            stages->setCurrentIndex(index);
            return QTest::qWaitFor([&] { return status->text() != "检测中…"; }, 15000);
        };
        ASSERT_TRUE(ready(0));
        ASSERT_EQ(status->text(), "v1.2.0") << status->toolTip().toStdString();
        EXPECT_EQ(options->count(), 2);
        EXPECT_LT(options->findText("-worldextent"), 0);
        options->setCurrentText("-brushunion");
        EXPECT_TRUE(dialog->findChild<QDoubleSpinBox*>("compilerParameterDecimal")->isVisible());
        ASSERT_TRUE(ready(1));
        ASSERT_EQ(status->text(), "v3.4 VL34") << status->toolTip().toStdString();
        EXPECT_EQ(options->count(), 4);
        EXPECT_GE(options->findText("-low"), 0);
        EXPECT_GE(options->findText("-high"), 0);
        options->setCurrentText("-maxnodesize");
        ASSERT_TRUE(value->isVisible());
        value->setValue(512);
        add->click();
        EXPECT_EQ(dialog->findChild<QLineEdit*>("stageArgumentsBSP")->text(), "-maxnodesize 512");
        ASSERT_TRUE(ready(2));
        ASSERT_EQ(status->text(), "v3.4") << status->toolTip().toStdString();
        EXPECT_TRUE(status->toolTip().contains("Final"));
        EXPECT_GE(options->findText("-threads"), 0);
        EXPECT_LT(options->findText("-full"), 0);
        options->setCurrentText("-fast");
        add->click();
        EXPECT_TRUE(dialog->findChild<QRadioButton*>("editorVisMode_fast")->isChecked());
        ASSERT_TRUE(ready(3));
        ASSERT_EQ(status->text(), "v1.0.0") << status->toolTip().toStdString();
        EXPECT_EQ(options->count(), 5);
        options->setCurrentText("-ambient");
        EXPECT_TRUE(add->isEnabled());
        options->setCurrentText("-jitter");
        EXPECT_FALSE(add->isEnabled());
        EXPECT_LT(options->findText("-obsolete"), 0);
        EXPECT_LT(options->findText("-aorays"), 0);
        options->setCurrentText("-newflag");
        EXPECT_TRUE(dialog->findChild<QLabel*>("compilerParameterDescription")->text().contains("extra diagnostics"));
        add->click();
        dialog->findChild<QPushButton*>("compileModeSwitch")->click();
        auto* commands = dialog->findChild<QListWidget*>("compileCommands");
        auto* list = dialog->findChild<QListWidget*>("compilerParameterList");
        commands->setCurrentRow(3);
        ASSERT_EQ(list->count(), 5);
        auto* gpu = list->findItems("-gpu", Qt::MatchExactly).value(0);
        ASSERT_TRUE(gpu);
        gpu->setCheckState(Qt::Checked);
        EXPECT_EQ(dialog->findChild<QLineEdit*>("stageArgumentsRAD")->text(), "-newflag -gpu");
        dialog->findChild<QPushButton*>("compileCommandUp")->click();
        EXPECT_EQ(commands->currentRow(), 2);
        EXPECT_EQ(status->text(), "v1.0.0");
        commands->setCurrentRow(1);
        auto* size = list->findItems("-maxnodesize", Qt::MatchExactly).value(0);
        ASSERT_TRUE(size);
        list->setCurrentItem(size);
        EXPECT_EQ(value->value(), 512);
        EXPECT_EQ(size->checkState(), Qt::Checked);
        value->setValue(640);
        EXPECT_EQ(dialog->findChild<QLineEdit*>("stageArgumentsBSP")->text(), "-maxnodesize 640");
        const auto evidence = qEnvironmentVariable("GAMS_RUN_MAP_SCREENSHOTS");
        if (!evidence.isEmpty()) {
            QApplication::processEvents();
            EXPECT_TRUE(dialog->grab().save(QDir(evidence).filePath("mixed-tools.png")));
        }
    });
    window.findChild<QAction*>("editorBuildOptions")->trigger();
    EXPECT_FALSE(prefs.contains("editor/build/stageArguments"));
}

TEST(CompileOptions, DetectsReplacementAndPreservesManualInputOnFailure) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const auto mock = QDir(MOCK_DIR).filePath(MockAdapter{}.candidates(Stage::CSG).first());
    ASSERT_TRUE(QFile::copy(mock, root.filePath("hlcsg.exe")));
    const auto transcript = root.filePath("hlcsg.mock-help");
    ASSERT_TRUE(writeFile(transcript, "hlcsg v3.4 VL34\nusage: mapfile\n  -noclip : test\n"));
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    prefs.setValue("editor/build/expertView", true);
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {}, [] {}, [&] {
        return ParameterSources(Family::VHLT, ToolArchitecture::Auto, root.path(), {}, {});
    });
    dialog.show();
    auto* list = dialog.findChild<QListWidget*>("compilerParameterList");
    auto* field = dialog.findChild<QLineEdit*>("stageArgumentsCSG");
    auto* settings = dialog.findChild<QPushButton*>("runMapConfigureTools");
    auto* status = dialog.findChild<QLabel*>("compilerParameterStatus");
    ASSERT_TRUE(list && field && settings && status);
    field->setText("-noclip -custom \"room 1\"");
    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text() == "v3.4 VL34"; }, 15000));
    ASSERT_EQ(list->count(), 1);
    EXPECT_EQ(list->item(0)->checkState(), Qt::Checked);
    ASSERT_TRUE(writeFile(transcript, "hlcsg v3.5 VL35\nusage: mapfile\n  [-customnum #] [-verbose]\n"
                                     "  -verbose : test\n  -noclip <type> : changed syntax\n"));
    settings->click();
    settings->click();
    EXPECT_EQ(list->count(), 0);
    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text() == "v3.5 VL35"; }, 15000));
    ASSERT_EQ(list->count(), 3);
    EXPECT_EQ(list->item(2)->text(), "-verbose");
    EXPECT_FALSE(list->item(1)->flags().testFlag(Qt::ItemIsUserCheckable));
    EXPECT_EQ(field->text(), "-noclip -custom \"room 1\"");
    auto* operand = dialog.findChild<QLineEdit*>("compilerParameterOperand");
    ASSERT_TRUE(operand && operand->isVisible());
    operand->setText("3");
    list->item(0)->setCheckState(Qt::Checked);
    operand->setText("4.5");
    EXPECT_EQ(field->text(), "-noclip -custom \"room 1\" -customnum 4.5");
    list->item(0)->setCheckState(Qt::Unchecked);
    ASSERT_TRUE(writeFile(transcript, "hlcsg v3.4 Final\nusage: mapfile\n -threads # : mismatched family\n"));
    settings->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text() == "手动输入"; }, 15000));
    EXPECT_EQ(list->count(), 0);
    EXPECT_TRUE(field->isVisible() && field->isEnabled());
    EXPECT_EQ(field->text(), "-noclip -custom \"room 1\"");
    field->setText("-verbose");
    EXPECT_TRUE(dialog.findChild<QListWidget*>("compileCommands")->currentItem()->text().contains("-verbose"));
}

TEST(CompileOptions, DetectsWhetherTheInstalledVisImplementsDistance) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const auto mock = QDir(MOCK_DIR).filePath(MockAdapter{}.candidates(Stage::CSG).first());
    ASSERT_TRUE(QFile::copy(mock, root.filePath("hltools.exe")));
    const auto transcript = root.filePath("vis.mock-help");
    const QByteArray usage = "usage\n  hltools vis [options] <map>\n  -maxdistance <n>    ";
    ASSERT_TRUE(writeFile(transcript, usage + "recognized but unavailable (explicit error)\n"));
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {}, [] {}, [&] {
        return ParameterSources(Family::Mock, ToolArchitecture::Auto, {},
                                {{Stage::VIS, {Family::UnifiedHLTools, root.path()}}}, {});
    });
    dialog.show();
    auto* options = dialog.findChild<QComboBox*>("compilerParameterOption");
    auto* add = dialog.findChild<QPushButton*>("compilerParameterAdd");
    auto* value = dialog.findChild<QSpinBox*>("compilerParameterValue");
    auto* settings = dialog.findChild<QPushButton*>("runMapConfigureTools");
    ASSERT_TRUE(options && add && value && settings);
    ASSERT_TRUE(QTest::qWaitFor([&] { return options->currentText() == "-maxdistance"; }, 15000));
    EXPECT_FALSE(add->isEnabled());
    EXPECT_FALSE(value->isVisible());
    ASSERT_TRUE(writeFile(transcript, usage + "limit visibility distance\n"));
    settings->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return value->isVisible(); }, 15000));
    value->setValue(1024);
    add->click();
    EXPECT_EQ(dialog.findChild<QLineEdit*>("stageArgumentsVIS")->text(), "-maxdistance 1024");
}

TEST(CompileOptions, WindowUsesEffectiveStageFamilyForHltoolsPicker) {
    Window window;
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::UnifiedHLTools));
    window.findChild<QComboBox*>("VISFamily")->setCurrentIndex(1 + int(Family::ValveSDK));
    QTimer::singleShot(0, &window, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        auto* stages = dialog->findChild<QComboBox*>("compilerParameterStage");
        ASSERT_TRUE(stages);
        EXPECT_TRUE(stages->isVisible());
        EXPECT_EQ(stages->count(), 3);
        EXPECT_LT(stages->findText("VIS"), 0);
    });
    window.findChild<QAction*>("editorBuildOptions")->trigger();
}

TEST(CompileOptions, SdhltPickerUsesEffectiveBackendAndSavesNumericAndColorArguments) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/build/stageArguments", QVariantMap{{"RAD", "-bounce 3"}});
    Window window;
    window.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::SDHLT));
    window.findChild<QComboBox*>("VISFamily")->setCurrentIndex(1 + int(Family::UnifiedHLTools));
    QTimer::singleShot(0, &window, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* stage = dialog->findChild<QComboBox*>("compilerParameterStage");
        auto* option = dialog->findChild<QComboBox*>("compilerParameterOption");
        auto* integer = dialog->findChild<QSpinBox*>("compilerParameterValue");
        auto* decimal = dialog->findChild<QDoubleSpinBox*>("compilerParameterDecimal");
        auto* color = dialog->findChild<QLineEdit*>("compilerParameterColor");
        auto* add = dialog->findChild<QPushButton*>("compilerParameterAdd");
        auto* rad = dialog->findChild<QLineEdit*>("stageArgumentsRAD");
        ASSERT_TRUE(stage && option && integer && decimal && color && add && rad);
        EXPECT_EQ(stage->count(), 4);
        EXPECT_EQ(option->accessibleName(), "SDHLT 参数");
        option->setCurrentText("-worldextent");
        ASSERT_TRUE(integer->isVisible());
        integer->setValue(131072);
        add->click();
        auto* operand = dialog->findChild<QLineEdit*>("compilerParameterOperand");
        auto* choices = dialog->findChild<QComboBox*>("compilerParameterChoices");
        ASSERT_TRUE(operand && choices);
        option->setCurrentText("-cliptype");
        ASSERT_TRUE(choices->isVisible());
        choices->setCurrentText("precise");
        add->click();
        option->setCurrentText("-wadinclude");
        ASSERT_TRUE(operand->isVisible());
        operand->setText("a wad.wad");
        add->click();
        operand->setText("other.wad");
        add->click();
        stage->setCurrentText("BSP");
        option->setCurrentText("-nohull3");
        add->click();
        stage->setCurrentText("VIS");
        EXPECT_EQ(option->accessibleName(), "HLTools 参数");
        EXPECT_GE(option->findText("-nofull"), 0);
        EXPECT_LT(option->findText("-full"), 0);
        option->setCurrentText("-maxdistance");
        EXPECT_FALSE(add->isEnabled());
        option->setCurrentText("-fast");
        add->click();
        EXPECT_TRUE(dialog->findChild<QRadioButton*>("editorVisMode_fast")->isChecked());
        stage->setCurrentText("RAD");
        EXPECT_LT(option->findText("-gpu"), 0);
        option->setCurrentText("-ao");
        add->click();
        option->setCurrentText("-aogain");
        ASSERT_TRUE(decimal->isVisible());
        decimal->setValue(1.25);
        add->click();
        option->setCurrentText("-aocolor");
        ASSERT_TRUE(color->isVisible());
        color->setText("16 32");
        add->click();
        EXPECT_EQ(rad->text(), "-bounce 3 -ao -aogain 1.25");
        color->setText("16 32 48");
        add->click();
        add->click();
        option->setCurrentText("-drawsample");
        operand->setText("-32 0 1.5 16");
        add->click();
        option->setCurrentText("-fast");
        add->click();
        option->setCurrentText("-lights");
        EXPECT_FALSE(add->isEnabled());
        dialog->findChild<QPushButton*>("compileModeSwitch")->click();
        auto* commands = dialog->findChild<QListWidget*>("compileCommands");
        commands->setCurrentRow(3);
        EXPECT_TRUE(rad->isVisible());
        auto* checks = dialog->findChild<QListWidget*>("compilerParameterList");
        ASSERT_TRUE(checks && checks->isVisible());
        EXPECT_FALSE(checks->findItems("-aomode", Qt::MatchExactly).isEmpty());
        EXPECT_EQ(checks->findItems("-ao", Qt::MatchExactly).first()->checkState(), Qt::Checked);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
    });
    auto* configure = window.findChild<QAction*>("editorBuildOptions");
    ASSERT_TRUE(configure);
    configure->trigger();
    const auto saved = prefs.value("editor/build/stageArguments").toMap();
    EXPECT_EQ(saved.value("CSG"), "-worldextent 131072 -cliptype precise -wadinclude \"a wad.wad\" -wadinclude other.wad");
    EXPECT_EQ(saved.value("BSP"), "-nohull3");
    EXPECT_FALSE(saved.contains("VIS"));
    const auto args = parseStageArguments(saved.value("RAD").toString(), Stage::RAD);
    ASSERT_TRUE(args);
    const auto command = SDHLTAdapter{}.buildCommand({Stage::RAD, "sdHLRAD.exe"}, {}, false, args.value());
    ASSERT_TRUE(command);
    EXPECT_EQ(command.value().args,
              (QStringList{"-bounce", "3", "-ao", "-aogain", "1.25", "-aocolor", "16", "32", "48",
                           "-drawsample", "-32", "0", "1.5", "16", "-fast", "level"}));
}

TEST(CompileOptions, FullParameterListsKeepStageAndFamilyFlagsSeparate) {
    QTemporaryDir root;
    QSettings prefs(root.filePath("run.ini"), QSettings::IniFormat);
    auto family = Family::SDHLT;
    CompileOptions dialog(prefs, "normal", "normal", nullptr, {}, CompileAction::SaveOptions, {}, {},
                          [&] { family = Family::UnifiedHLTools; }, [&] {
        return QMap<Stage, Family>{{Stage::CSG, family}, {Stage::BSP, family}, {Stage::VIS, family}, {Stage::RAD, family}};
    });
    dialog.show();
    auto* stage = dialog.findChild<QComboBox*>("compilerParameterStage");
    auto* option = dialog.findChild<QComboBox*>("compilerParameterOption");
    ASSERT_TRUE(stage && option);
    const QStringList shared{"-hullfile", "-noclipnodemerge", "-nofixprt", "-ambient"};
    const QStringList sdhlt{"-nonullifytrigger", "-nohull3", "-full", "-aolevel"};
    const QStringList hltools{"-nullifytrigger", "-allleaks", "-nofull", "-aorays"};
    auto check = [&](const QStringList& present, const QStringList& absent) {
        for (int i = 0; i < stageNames.size(); ++i) {
            stage->setCurrentText(stageNames[i]);
            QSet<QString> flags;
            for (int n = 0; n < option->count(); ++n) flags.insert(option->itemText(n));
            EXPECT_EQ(flags.size(), option->count());
            EXPECT_TRUE(flags.contains("-threads"));
            EXPECT_TRUE(flags.contains(shared[i]));
            EXPECT_TRUE(flags.contains(present[i]));
            EXPECT_FALSE(flags.contains(absent[i]));
        }
        EXPECT_GT(option->count(), 65);
    };
    check(sdhlt, hltools);
    dialog.findChild<QPushButton*>("runMapConfigureTools")->click();
    check(hltools, sdhlt);
}

TEST(CompileOptions, StageOutputChecksFollowCommandsProfilesAndCancel) {
    QTemporaryDir dir;
    QSettings prefs(dir.filePath("checks.ini"), QSettings::IniFormat);
    CompileOptions dialog(prefs, "normal", "normal", nullptr);
    dialog.show();
    dialog.findChild<QPushButton*>("compileModeSwitch")->click();
    auto* stages = dialog.findChild<QListWidget*>("compileCommands");
    auto* bsp = dialog.findChild<QLineEdit*>("expectedOutputBSP");
    auto* light = dialog.findChild<QLineEdit*>("expectedOutputRAD");
    auto* check = dialog.findChild<QComboBox*>("outputCheckModeRAD");
    ASSERT_TRUE(check);
    EXPECT_EQ(check->currentText(), "文件存在");
    auto* extra = dialog.findChild<QLineEdit*>("stageArgumentsRAD");
    auto* save = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save);
    stages->setCurrentRow(1);
    EXPECT_TRUE(bsp->isVisible());
    bsp->setText("../invalid");
    EXPECT_FALSE(save->isEnabled());
    EXPECT_TRUE(dialog.findChild<QLabel*>("editorBuildPlan")->isVisible());
    bsp->setText("level.prt");
    stages->setCurrentRow(3);
    EXPECT_TRUE(check->isVisible());
    check->setCurrentText("本阶段新建或更新");
    extra->setText("-bounce \"3");
    EXPECT_FALSE(save->isEnabled());
    extra->setText("-bounce 3");
    EXPECT_TRUE(save->isEnabled());
    auto* menu = dialog.findChild<QPushButton*>("compileOutputFiles")->menu();
    ASSERT_TRUE(menu);
    for (auto* action : menu->actions())
        if (action->text() == "$file.bsp") action->trigger();
    EXPECT_EQ(light->text(), "$file.bsp");
    dialog.findChild<QPushButton*>("compileCommandUp")->click();
    EXPECT_TRUE(light->isVisible());
    auto* saveAs = dialog.findChild<QPushButton*>("saveCompileProfileAs");
    auto* name = dialog.findChild<QLineEdit*>("compileProfileName");
    ASSERT_TRUE(saveAs && name && saveAs->isVisible());
    saveAs->click();
    EXPECT_TRUE(name->isVisible());
    name->setText("不保存");
    saveAs->click();
    EXPECT_TRUE(name->isHidden());
    EXPECT_TRUE(name->text().isEmpty());
    saveAs->click();
    name->setText("检查输出");
    QTest::keyClick(name, Qt::Key_Return);
    EXPECT_TRUE(dialog.isVisible());
    EXPECT_TRUE(name->isHidden());
    auto* profiles = dialog.findChild<QComboBox*>("compileProfiles");
    EXPECT_EQ(profiles->currentText(), "检查输出");
    EXPECT_LT(profiles->findText("不保存"), 0);
    profiles->setCurrentText("标准编译");
    EXPECT_TRUE(light->text().isEmpty());
    EXPECT_EQ(check->currentText(), "文件存在");
    EXPECT_TRUE(extra->text().isEmpty());
    profiles->setCurrentText("检查输出");
    EXPECT_EQ(check->currentText(), "本阶段新建或更新");
    EXPECT_EQ(bsp->text(), "level.prt");
    EXPECT_EQ(light->text(), "$file.bsp");
    EXPECT_EQ(extra->text(), "-bounce 3");
    save->click();
    CompileOptions reopened(prefs, "normal", "normal", nullptr);
    auto* after = reopened.findChild<QLineEdit*>("expectedOutputRAD");
    auto* reopenedMode = reopened.findChild<QComboBox*>("outputCheckModeRAD");
    EXPECT_EQ(reopenedMode->currentText(), "本阶段新建或更新");
    reopenedMode->setCurrentText("文件存在");
    EXPECT_EQ(after->text(), "$file.bsp");
    after->clear();
    reopened.findChild<QLineEdit*>("stageArgumentsRAD")->clear();
    reopened.reject();
    EXPECT_EQ(prefs.value("editor/build/expectedOutputs").toMap().value("RAD").toString(), "$file.bsp");
    EXPECT_EQ(prefs.value("editor/build/requireUpdatedOutputs").toStringList(), QStringList{"RAD"});
    EXPECT_EQ(prefs.value("editor/build/stageArguments").toMap().value("RAD").toString(), "-bounce 3");
}
TEST(CompileOptions, CopyCommandsFollowStageProfileAndBothCancelButtons) {
    QTemporaryDir temp;
    QSettings prefs(temp.filePath("copies.ini"), QSettings::IniFormat);
    auto edit = [](CompileOptions& options, auto inspect, bool accept) {
        QTimer::singleShot(0, &options, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* rows = dialog->findChild<QTableWidget*>("copyFileRows");
            ASSERT_TRUE(rows);
            inspect(*dialog, *rows);
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
        });
        options.findChild<QPushButton*>("editStageFileCopies")->click();
    };
    CompileOptions options(prefs, "normal", "normal", nullptr);
    options.show();
    options.findChild<QPushButton*>("compileModeSwitch")->click();
    options.findChild<QListWidget*>("compileCommands")->setCurrentRow(3);
    edit(options, [](QDialog& dialog, QTableWidget& rows) {
        auto* add = dialog.findChild<QPushButton*>("addFileCopy");
        add->click();
        rows.item(0, 1)->setText("lit.bsp");
        add->click();
        rows.item(1, 1)->setText("LIT.BSP");
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        ASSERT_TRUE(dialog.isVisible());
        rows.item(1, 0)->setCheckState(Qt::Unchecked);
        dialog.findChild<QPushButton*>("moveFileCopyUp")->click();
        EXPECT_EQ(rows.item(1, 1)->text(), "lit.bsp");
    }, true);
    options.findChild<QPushButton*>("compileCommandUp")->click();
    auto* copies = options.findChild<QPushButton*>("editStageFileCopies");
    EXPECT_TRUE(copies->text().contains("2 条"));
    options.findChild<QLineEdit*>("compileProfileName")->setText("光照副本");
    options.findChild<QPushButton*>("addCompileProfile")->click();
    auto* profiles = options.findChild<QComboBox*>("compileProfiles");
    profiles->setCurrentText("标准编译");
    EXPECT_FALSE(copies->text().contains("2 条"));
    profiles->setCurrentText("光照副本");
    auto* stages = options.findChild<QListWidget*>("compileCommands");
    stages->setCurrentRow(2);
    edit(options, [](QDialog& dialog, QTableWidget& rows) {
        ASSERT_EQ(rows.rowCount(), 2);
        EXPECT_EQ(rows.item(0, 0)->checkState(), Qt::Unchecked);
        dialog.findChild<QPushButton*>("removeFileCopy")->click();
    }, false);
    EXPECT_TRUE(copies->text().contains("2 条"));
    options.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
    const auto saved = prefs.value("editor/build/fileCopies").toMap();
    ASSERT_EQ(saved.value("RAD").toList().size(), 2);
    CompileOptions reopened(prefs, "normal", "normal", nullptr);
    reopened.findChild<QListWidget*>("compileCommands")->setCurrentRow(2);
    edit(reopened, [](QDialog& dialog, QTableWidget&) { dialog.findChild<QPushButton*>("removeFileCopy")->click(); }, true);
    reopened.reject();
    EXPECT_EQ(prefs.value("editor/build/fileCopies").toMap(), saved);
}
TEST(CompileOptions, EditProfilesKeepsLegacyBehaviorAndDiscardsCancelledChanges) {
    QTemporaryDir temp;
    QSettings prefs(temp.filePath("profiles.ini"), QSettings::IniFormat);
    prefs.setValue("editor/build/qualityProfiles", QVariantMap{{"旧方案", QStringList{"full", "extra"}}});
    CompileOptions options(prefs, "normal", "normal", nullptr);
    options.show();
    options.findChild<QPushButton*>("compileModeSwitch")->click();
    auto* profiles = options.findChild<QComboBox*>("compileProfiles");
    auto* extra = options.findChild<QLineEdit*>("stageArgumentsCSG");
    extra->setText("-verbose");
    auto manage = [&](auto operate, QDialogButtonBox::StandardButton response) {
        QTimer::singleShot(0, &options, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>("profileList");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            operate(*dialog, *list, *buttons);
            buttons->button(response)->click();
        });
        options.findChild<QPushButton*>("editCompileProfiles")->click();
    };
    manage([](QDialog& d, QListWidget& list, QDialogButtonBox& buttons) {
        list.setCurrentRow(1);
        EXPECT_FALSE(d.findChild<QPushButton*>("replaceProfile")->isEnabled());
        EXPECT_FALSE(d.findChild<QPushButton*>("deleteProfile")->isEnabled());
        d.findChild<QPushButton*>("duplicateProfile")->click();
        auto* name = d.findChild<QLineEdit*>("profileEditName");
        for (const QString& invalid : QStringList{" ", "旧方案", "标准编译"}) {
            name->setText(invalid);
            EXPECT_FALSE(buttons.button(QDialogButtonBox::Ok)->isEnabled());
        }
        name->setText("  结构/副本  ");
    }, QDialogButtonBox::Ok);
    EXPECT_EQ(profiles->currentText(), "结构/副本");
    EXPECT_EQ(options.visMode(), "off");
    EXPECT_TRUE(extra->text().isEmpty());
    extra->setText("-verbose");
    manage([](QDialog& d, QListWidget& list, QDialogButtonBox&) {
        list.setCurrentItem(list.findItems("旧方案", Qt::MatchExactly).value(0));
        d.findChild<QPushButton*>("duplicateProfile")->click();
        d.findChild<QLineEdit*>("profileEditName")->setText("旧方案副本");
    }, QDialogButtonBox::Ok);
    EXPECT_EQ(options.radMode(), "extra");
    EXPECT_EQ(extra->text(), "-verbose");
    manage([](QDialog& d, QListWidget&, QDialogButtonBox&) {
        d.findChild<QPushButton*>("deleteProfile")->click();
    }, QDialogButtonBox::Cancel);
    EXPECT_EQ(profiles->currentText(), "旧方案副本");
    manage([](QDialog& d, QListWidget&, QDialogButtonBox&) {
        d.findChild<QLineEdit*>("profileEditName")->setText("改名");
    }, QDialogButtonBox::Ok);
    EXPECT_EQ(profiles->currentText(), "改名");
    EXPECT_EQ(profiles->findText("旧方案副本"), -1);
    options.reject();
    EXPECT_EQ(prefs.value("editor/build/qualityProfiles").toMap().keys(), QStringList{"旧方案"});
}
TEST(CompileOptions, BuiltInAndUserQualityProfiles) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    QSettings settings(temp.filePath("profiles.ini"), QSettings::IniFormat);
    const QString title = "夜景/终稿";
    {
        CompileOptions dialog(settings, "full", "extra", nullptr);
        auto* profiles = dialog.findChild<QComboBox*>("compileProfiles");
        auto* name = dialog.findChild<QLineEdit*>("compileProfileName");
        auto* add = dialog.findChild<QPushButton*>("addCompileProfile");
        auto* remove = dialog.findChild<QPushButton*>("removeCompileProfile");
        name->setText("   ");
        EXPECT_FALSE(add->isEnabled());
        name->setText("标准编译");
        EXPECT_FALSE(add->isEnabled());
        name->setText("  " + title + "  ");
        add->click();
        EXPECT_EQ(profiles->currentText(), title);
        name->setText(title);
        EXPECT_FALSE(add->isEnabled());
        profiles->setCurrentText("标准编译");
        EXPECT_FALSE(remove->isEnabled());
        EXPECT_EQ(dialog.visMode(), "normal");
        EXPECT_EQ(dialog.radMode(), "normal");
        profiles->setCurrentText(title);
        EXPECT_EQ(dialog.visMode(), "full");
        EXPECT_EQ(dialog.radMode(), "extra");
        dialog.accept();
    }
    settings.sync();
    QSettings reopened(settings.fileName(), QSettings::IniFormat);
    EXPECT_EQ(CompileOptions::selectedProfileName(reopened, "full", "extra"), title);
    EXPECT_TRUE(CompileOptions::selectedProfileName(reopened, "fast", "extra").isEmpty());
    for (const QString& historicalName : {title, QString("已移除的方案")}) {
        CompileOptions fromHistory(reopened, "fast", "extra", nullptr, historicalName);
        EXPECT_EQ(fromHistory.findChild<QComboBox*>("compileProfiles")->currentText(), "自定义");
        EXPECT_EQ(fromHistory.visMode(), "fast");
        EXPECT_EQ(fromHistory.radMode(), "extra");
        fromHistory.reject();
    }
    CompileOptions dialog(reopened, "full", "extra", nullptr);
    auto* profiles = dialog.findChild<QComboBox*>("compileProfiles");
    EXPECT_EQ(profiles->currentText(), title);
    dialog.findChild<QPushButton*>("removeCompileProfile")->click();
    EXPECT_EQ(profiles->findText(title), -1);
    EXPECT_EQ(dialog.visMode(), "full");
    EXPECT_EQ(dialog.radMode(), "extra");
    dialog.accept();
    CompileOptions afterDelete(reopened, "full", "extra", nullptr);
    EXPECT_EQ(afterDelete.findChild<QComboBox*>("compileProfiles")->findText(title), -1);
}
TEST(MapEditor, F9PlaytestLoadsThisBuildWithConfiguredClient) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("playtest-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (const auto& name : {"room.map", "grid.wad", "room.rad"})
        ASSERT_TRUE(QFile::copy(fixture + name, tmp.filePath(name)));
    const auto client = tmp.filePath("test game/playtest-client.exe");
    ASSERT_TRUE(QDir(tmp.path()).mkpath("test game/mod folder/maps"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(MOCK_DIR "/gams_mock_csg.exe"), client));
    const auto existing = tmp.filePath("test game/mod folder/maps/level.bsp");
    ASSERT_TRUE(QFile::copy(tmp.filePath("room.map"), existing));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject({tmp.path(), tmp.filePath("room.map"), tmp.filePath("room.rad"), {}, {tmp.filePath("grid.wad")}}));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    QTimer::singleShot(0, &w, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        auto* test = dialog->findChild<QCheckBox*>("playtestAfterBuild");
        EXPECT_FALSE(test->isChecked());
        test->setChecked(true);
        dialog->findChild<QCheckBox*>("embedMapTextures")->setChecked(false);
        QTimer::singleShot(0, dialog, [&] {
            auto* config = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            auto* exe = config->findChild<QLineEdit*>("profile_gameExe");
            ASSERT_TRUE(exe && exe->isVisible());
            exe->setText(client);
            config->findChild<QLineEdit*>("profile_modDir")->setText("mod folder");
            config->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    w.findChild<QAction*>("compileEditorDraft")->trigger();
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    const auto messages = w.findChild<QPlainTextEdit*>("console")->toPlainText();
    ASSERT_TRUE(messages.contains("已请求游戏加载地图")) << messages.toStdString();
    const QString loaded = tmp.filePath("test game/loaded-map.bsp");
    const QDir builds(tmp.filePath("build_qa"));
    const auto runs = builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    ASSERT_EQ(runs.size(), 1);
    auto compiled = hashFile(builds.filePath(runs.first() + "/level.bsp"));
    ASSERT_TRUE(compiled);
    EXPECT_TRUE(QTest::qWaitFor([&] {
        auto hash = hashFile(loaded);
        return hash && hash.value() == compiled.value();
    }, 8000));
    EXPECT_EQ(hashFile(existing).value(), hashFile(tmp.filePath("room.map")).value());
    EXPECT_TRUE(prefs.value("editor/build/playtest").toBool());
}

TEST(MapEditor, FailedF9BuildNeverLaunchesPlaytestEvenWhenBspExists) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("playtest-failure-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (const auto& name : {"room.map", "grid.wad"})
        ASSERT_TRUE(QFile::copy(fixture + name, tmp.filePath(name)));
    QFile map(tmp.filePath("room.map"));
    ASSERT_TRUE(map.open(QIODevice::Append));
    ASSERT_GT(map.write("\n// fail-rad\n"), 0);
    map.close();
    const auto client = tmp.filePath("game/playtest-client.exe");
    ASSERT_TRUE(QDir(tmp.path()).mkpath("game/mod/maps"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(MOCK_DIR "/gams_mock_csg.exe"), client));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/resources", QVariantMap{{"gameExe", client}, {"modDir", "mod"}});
    prefs.setValue("editor/build/playtest", true);
    Window w;
    ASSERT_TRUE(w.createProject({tmp.path(), map.fileName(), {}, {}, {tmp.filePath("grid.wad")}}));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(MOCK_DIR);
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    const auto log = w.findChild<QPlainTextEdit*>("console")->toPlainText();
    ASSERT_TRUE(log.contains("RAD stderr | Error: synthetic stage failure")) << log.toStdString();
    EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译失败");
    ASSERT_TRUE(prefs.value("editor/build/playtest").toBool());
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 1);
    const QDir output(history->item(0)->data(Qt::UserRole).toString());
    EXPECT_TRUE(output.exists("level.bsp"));
    EXPECT_FALSE(output.exists("package.zip"));
    EXPECT_FALSE(log.contains("已请求游戏加载地图"));
    EXPECT_FALSE(log.contains("游戏测试启动失败"));
    EXPECT_TRUE(QDir(tmp.filePath("game/mod/maps")).entryList(QDir::Files).isEmpty());
    EXPECT_FALSE(QFileInfo::exists(tmp.filePath("game/loaded-map.bsp")));
}

TEST(MapEditor, F9LeakShowsHoleCoordinatesInIssuesAndOpensLocator) {
    const auto native = qEnvironmentVariable("GAMS_TEST_UNIFIED_HLTOOLS_DIR");
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("f9-leak-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    QFile room(fixture + "room.map");
    ASSERT_TRUE(room.open(QIODevice::ReadOnly));
    auto map = room.readAll().replace("\r\n", "\n");
    const auto roof = map.indexOf("{\n( -144 -144 128 ");
    ASSERT_GE(roof, 0);
    map.remove(roof, map.indexOf("}\n", roof) + 2 - roof);
    if (native.isEmpty()) map += "// leak-bsp\n";
    ASSERT_TRUE(writeFile(tmp.filePath("room.map"), map));
    ASSERT_TRUE(QFile::copy(fixture + "grid.wad", tmp.filePath("grid.wad")));
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject({tmp.path(), tmp.filePath("room.map"), {}, {}, {tmp.filePath("grid.wad")}}));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(native.isEmpty() ? Family::Mock : Family::UnifiedHLTools));
    w.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译失败");
    auto* issues = w.findChild<QListWidget*>("issues");
    const auto rows = issues->findItems("洞口坐标", Qt::MatchContains);
    ASSERT_EQ(rows.size(), 1) << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
    EXPECT_TRUE(rows.first()->text().contains(native.isEmpty() ? "(0, -2.5, 128)" : "(0, 0, 128)"));
    issues->itemActivated(rows.first());
    auto* locator = w.findChild<QDockWidget*>("problemLocator");
    ASSERT_TRUE(locator);
    EXPECT_FALSE(locator->isHidden());
}

TEST(MapEditor, F9BentLeakCentersLocatorOnOpeningWithOrWithoutBsp) {
    const auto native = qEnvironmentVariable("GAMS_TEST_UNIFIED_HLTOOLS_DIR");
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (bool missingResource : {true, false}) {
        if (!missingResource && native.isEmpty()) continue;
        SCOPED_TRACE(missingResource ? "preflight" : "real BSP pointfile");
        QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("f9-bent-XXXXXX"));
        ASSERT_TRUE(tmp.isValid());
        QFile source(fixture + "bent-leak.map");
        ASSERT_TRUE(source.open(QIODevice::ReadOnly));
        auto map = source.readAll();
        if (missingResource) map += "{\n\"classname\" \"env_sprite\"\n\"model\" \"sprites/missing.spr\"\n}\n";
        ASSERT_TRUE(writeFile(tmp.filePath("room.map"), map));
        ASSERT_TRUE(QFile::copy(fixture + "grid.wad", tmp.filePath("grid.wad")));
        Window w;
        w.show();
        ASSERT_TRUE(w.createProject({tmp.path(), tmp.filePath("room.map"), {}, {}, {tmp.filePath("grid.wad")}}));
        w.findChild<QComboBox*>("family")->setCurrentIndex(int(native.isEmpty() ? Family::Mock : Family::UnifiedHLTools));
        w.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
        confirmEditorBuild(w);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
        auto* issues = w.findChild<QListWidget*>("issues");
        const auto rows = issues->findItems("洞口坐标", Qt::MatchContains);
        ASSERT_EQ(rows.size(), 1) << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
        if (!missingResource) EXPECT_TRUE(rows.first()->text().contains("(532, -16, 72)"));
        issues->itemActivated(rows.first());
        auto* dock = w.findChild<QDockWidget*>("problemLocator");
        ASSERT_TRUE(dock && !dock->isHidden());
        auto* candidates = dock->findChild<QComboBox*>("problemCandidates");
        ASSERT_TRUE(candidates && candidates->count());
        const auto marker = candidates->itemData(0, Qt::UserRole + 1);
        ASSERT_TRUE(marker.isValid());
        EXPECT_EQ(marker.value<QVector3D>(), QVector3D(400, 64, missingResource ? 60 : 56));
    }
}

void verifySlopedSlitF9(const QString& native, bool missingResource, bool chained = false) {
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("f9-slit-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    QFile source(fixture + (chained ? "chained-slits.map" : "sloped-slit.map"));
    ASSERT_TRUE(source.open(QIODevice::ReadOnly));
    auto map = source.readAll();
    if (missingResource) map += "{\n\"classname\" \"env_sprite\"\n\"model\" \"sprites/missing.spr\"\n}\n";
    ASSERT_TRUE(writeFile(tmp.filePath("room.map"), map));
    ASSERT_TRUE(QFile::copy(fixture + "grid.wad", tmp.filePath("grid.wad")));
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject({tmp.path(), tmp.filePath("room.map"), {}, {}, {tmp.filePath("grid.wad")}}));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(native.isEmpty() ? Family::Mock : Family::UnifiedHLTools));
    w.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    auto* issues = w.findChild<QListWidget*>("issues");
    const auto rows = issues->findItems("洞口坐标", Qt::MatchContains);
    ASSERT_EQ(rows.size(), 1) << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
    EXPECT_TRUE(rows.first()->text().contains(missingResource ? "估算" : "点文件"));
    w.findChild<QAction*>("showBuildIssues")->trigger();
    issues->scrollToItem(rows.first());
    QApplication::processEvents();
    const QPoint rowCenter = issues->visualItemRect(rows.first()).center();
    ASSERT_TRUE(issues->isVisible());
    ASSERT_EQ(issues->itemAt(rowCenter), rows.first());
    QTest::mouseClick(issues->viewport(), Qt::LeftButton, Qt::NoModifier, rowCenter);
    QTest::mouseDClick(issues->viewport(), Qt::LeftButton, Qt::NoModifier, rowCenter);
    auto* dock = w.findChild<QDockWidget*>("problemLocator");
    ASSERT_TRUE(dock && !dock->isHidden());
    auto* candidates = dock->findChild<QComboBox*>("problemCandidates");
    ASSERT_TRUE(candidates && candidates->count());
    const auto marker = candidates->itemData(0, Qt::UserRole + 1).value<QVector3D>();
    EXPECT_NEAR(marker.x(), 400, 0.001);
    EXPECT_GT(marker.y(), 48);
    EXPECT_LT(marker.y(), 80);
    // At the exterior face the two slopes are z = y - 8 and z = y - 6.
    EXPECT_GT(marker.z(), marker.y() - 8);
    EXPECT_LT(marker.z(), marker.y() - 6);

    testing::Test::RecordProperty("locator_xyz", QString("%1 %2 %3").arg(marker.x()).arg(marker.y()).arg(marker.z()).toStdString());
    const QByteArray upper = chained ? "( 368 48 42 ) ( 370 48 41 ) ( 368 50 44 )"
                                     : "( 384 48 34 ) ( 386 48 35 ) ( 384 50 36 )";
    const QByteArray closed = chained ? "( 368 48 40 ) ( 370 48 39 ) ( 368 50 42 )"
                                      : "( 384 48 32 ) ( 386 48 33 ) ( 384 50 34 )";
    auto& draft = *static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto& brushes = draft.document().entities().first().brushes;
    bool repaired = false;
    for (int i=0; i<brushes.size(); ++i) {
        auto brush = draft.document().view(brushes[i].span).toByteArray();
        if (!brush.contains(upper)) continue;
        brush.replace(upper, closed);
        ASSERT_TRUE(draft.repairBrushSource(draft.entityIdAt(0), i, brush));
        repaired = true;
        break;
    }
    ASSERT_TRUE(repaired);
    ASSERT_EQ(map.count(upper), 1);
    ASSERT_EQ(draft.document().originalBytes(), map.replace(upper, closed));
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), missingResource ? "编译失败" : "编译成功");
    EXPECT_TRUE(issues->findItems("漏图", Qt::MatchContains).isEmpty());
    EXPECT_TRUE(issues->findItems("地图泄漏", Qt::MatchContains).isEmpty());
    if (missingResource) EXPECT_FALSE(issues->findItems("sprites/missing.spr", Qt::MatchContains).isEmpty());
}

TEST(MapEditor, F9SlopedSlitPreflightLocatesOpeningAndClearsItAfterRepair) {
    verifySlopedSlitF9({}, true);
}

TEST(MapEditor, F9SlopedSlitPointfileLocatesOpeningAndRecompilesAfterRepair) {
    const auto native = qEnvironmentVariable("GAMS_TEST_UNIFIED_HLTOOLS_DIR");
    if (native.isEmpty()) GTEST_SKIP() << "Requires local HLTools";
    verifySlopedSlitF9(native, false);
}

TEST(MapEditor, F9ChainedSlitsPreflightDoubleClickAndMiddleSeal) {
    verifySlopedSlitF9({}, true, true);
}

TEST(MapEditor, F9ChainedSlitsBspDoubleClickAndMiddleSeal) {
    const auto native = qEnvironmentVariable("GAMS_TEST_UNIFIED_HLTOOLS_DIR");
    if (native.isEmpty()) GTEST_SKIP() << "Requires local HLTools";
    verifySlopedSlitF9(native, false, true);
}

void openFaceTestRoom(Window& w, const QTemporaryDir& tmp, const QString& name, const QString& wadName = "grid.wad") {
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    const auto native = qEnvironmentVariable("GAMS_TEST_UNIFIED_HLTOOLS_DIR");
    ASSERT_TRUE(tmp.isValid());
    ASSERT_TRUE(QFile::copy(fixtures + name + ".map", tmp.filePath("room.map")));
    ASSERT_TRUE(QFile::copy(fixtures + wadName, tmp.filePath(wadName)));
    w.show();
    ASSERT_TRUE(w.createProject({tmp.path(), tmp.filePath("room.map"), {}, {}, {tmp.filePath(wadName)}}));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(native.isEmpty() ? Family::Mock : Family::UnifiedHLTools));
    w.findChild<QLineEdit*>("toolDir")->setText(native.isEmpty() ? QString(MOCK_DIR) : native);
}

void inspectFaceIssue(Window& w, QListWidgetItem* item, int brushIndex, const QList<int>& sides,
                      const char* evidenceKey, const std::function<void(QTextCursor)>& repair = {}) {
    auto* issues = w.findChild<QListWidget*>("issues");
    w.findChild<QAction*>("showBuildIssues")->trigger();
    issues->scrollToItem(item);
    QApplication::processEvents();
    const auto center = issues->visualItemRect(item).center();
    ASSERT_EQ(issues->itemAt(center), item);
    QTest::mouseClick(issues->viewport(), Qt::LeftButton, Qt::NoModifier, center);
    QTest::mouseDClick(issues->viewport(), Qt::LeftButton, Qt::NoModifier, center);
    auto* dock = w.findChild<QDockWidget*>("problemLocator");
    ASSERT_TRUE(dock && dock->isVisible());
    auto* details = dock->findChild<QLabel*>("problemBrushDetails");
    ASSERT_TRUE(details);
    const auto& draft = *static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto& doc = draft.document();
    const auto brush = doc.entities().first().brushes[brushIndex];
    EXPECT_TRUE(details->text().contains(QString("Entity 0, Brush %1").arg(brushIndex)));
    for (const int side : sides) {
        ASSERT_LT(side, brush.faces.size());
        const auto line = 1 + QByteArrayView(doc.originalBytes()).first(brush.faces[side].span.begin).count('\n');
        const auto label = sides.size() == 1 ? QString("出错面 %1 · MAP 第 %2 行") : QString("冲突面 %1 · MAP 第 %2 行");
        EXPECT_TRUE(details->text().contains(label.arg(side).arg(line)));
    }
    testing::Test::RecordProperty(evidenceKey, details->text().toStdString());
    QTimer::singleShot(0, &w, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* source = dialog->findChild<QPlainTextEdit*>("problemBrushSource");
        ASSERT_TRUE(source);
        auto marks = source->extraSelections();
        ASSERT_EQ(marks.size(), sides.size());
        for (qsizetype i = 0; i < sides.size(); ++i)
            EXPECT_EQ(marks[i].cursor.selectedText(), draft.display(brush.faces[sides[i]].span));
        if (repair) repair(marks.last().cursor);
        dialog->findChild<QDialogButtonBox*>()->button(repair ? QDialogButtonBox::Save : QDialogButtonBox::Cancel)->click();
    });
    dock->findChild<QPushButton*>("editLocatedBrush")->click();
}

void verifyFaceErrorF9(const QString& name, const QString& kind, int brushIndex, const QList<int>& sides,
                       const QString& expectedDetail, const std::function<void(QTextCursor)>& repair) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("f9-face-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, name));
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译失败");
    auto* issues = w.findChild<QListWidget*>("issues");
    const auto rows = issues->findItems(kind, Qt::MatchContains);
    ASSERT_EQ(rows.size(), 1) << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
    EXPECT_TRUE(rows.first()->text().contains(expectedDetail));
    ASSERT_NO_FATAL_FAILURE(inspectFaceIssue(w, rows.first(), brushIndex, sides, "locator", repair));
    const auto& draft = *static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    QFile repaired(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(repaired.open(QIODevice::ReadOnly));
    ASSERT_EQ(draft.document().originalBytes().replace("\r\n", "\n"), repaired.readAll().replace("\r\n", "\n"));
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    EXPECT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功");
    EXPECT_TRUE(issues->findItems(kind, Qt::MatchContains).isEmpty());
}

void removeMarkedFace(QTextCursor cursor) {
    cursor.movePosition(QTextCursor::StartOfBlock);
    ASSERT_TRUE(cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor));
    cursor.removeSelectedText();
}

TEST(MapEditor, F9ReportsNamedEmptySolidOnItsClassnameLineAndCompilesAfterAddingBrush) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                          .filePath("empty-solid-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "empty-solid-entity"));
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) tmp.setAutoRemove(false);
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    ASSERT_EQ(studio->catalog().classes().value("func_door").kind, "solidclass");
    auto* issues = w.findChild<QListWidget*>("issues");
    auto* history = w.findChild<QListWidget*>("history");
    auto compile = [&](bool expectFailure) {
        w.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
        acceptNextEditorBuildDialog(w);
        QTest::keyClick(&w, Qt::Key_F9);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
        ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), expectFailure ? "编译失败" : "编译成功")
            << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
        ASSERT_GT(history->count(), 0);
        const QDir output(history->item(0)->data(Qt::UserRole).toString());
        QFile manifest(output.filePath("manifest.json"));
        ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
        const auto stages = QJsonDocument::fromJson(manifest.readAll()).object()["stages"].toArray();
        const auto errors = issues->findItems("没有笔刷", Qt::MatchContains);
        if (expectFailure) {
            ASSERT_TRUE(stages.isEmpty());
            ASSERT_EQ(errors.size(), 1);
            const auto message = errors.first()->text();
            EXPECT_TRUE(message.contains("func_door") && message.contains("west_gate") && message.contains("MAP 第 65 行"));
            RecordProperty("preflight", message.toStdString());
        } else {
            EXPECT_TRUE(errors.isEmpty());
            ASSERT_EQ(stages.size(), 4);
            for (const auto& stage : stages) EXPECT_EQ(stage.toObject()["exit_code"].toInt(-1), 0);
        }
    };
    ASSERT_NO_FATAL_FAILURE(compile(true));
    // Repair only the in-memory door. F9 must use the draft even though the MAP on disk is still faulty.
    MapDraft geometry(draft->document());
    ASSERT_TRUE(geometry.addBox({56, -16, 0}, {72, 16, 64}, "GRID"));
    const auto brush = geometry.document().entities().first().brushes.last().span;
    const int door = draft->entityIdAt(3);
    ASSERT_TRUE(draft->appendGeneratedBrushes(draft->documentId(), draft->revision(), door,
                                              geometry.document().view(brush).toByteArray(), 1));
    ASSERT_NO_FATAL_FAILURE(compile(false));
    RecordProperty("sample_project", tmp.filePath("project.gams").toStdString());
}

void compileWithF9AndExpectSuccess(Window& w) {
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    acceptNextEditorBuildDialog(w);
    QTest::keyClick(&w, Qt::Key_F9);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功")
        << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
}

TEST(MapEditor, F9WorldOriginWarningClearsAndDoorKeepsItsCompiledPivot) {
    if (qEnvironmentVariableIsEmpty("GAMS_TEST_UNIFIED_HLTOOLS_DIR"))
        GTEST_SKIP() << "Requires local HLTools to compile the door pivot into the BSP.";
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("world-origin-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "world-origin-brush", "world-origin.wad"));
    auto* issues = w.findChild<QListWidget*>("issues");
    auto* history = w.findChild<QListWidget*>("history");
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    acceptNextEditorBuildDialog(w);
    QTest::keyClick(&w, Qt::Key_F9);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy() && history->count() == 1; }, 60000));
    const auto hits = issues->findItems("误放在世界中的 ORIGIN", Qt::MatchContains);
    ASSERT_EQ(hits.size(), 1);
    const auto warning = hits.first()->text();
    EXPECT_TRUE(warning.contains("worldspawn 的笔刷 6") && warning.contains("MAP 第 54 行"));
    RecordProperty("warning", warning.toStdString());
    const auto before = history->item(0)->data(Qt::UserRole).toString();
    RecordProperty("before", before.toStdString());
    QFile log(QDir(before).filePath("build.log"));
    ASSERT_TRUE(log.open(QIODevice::ReadOnly));
    const auto lines = QString::fromUtf8(log.readAll());
    const auto position = lines.indexOf("误放在世界中的 ORIGIN");
    ASSERT_GE(position, 0);
    EXPECT_GT(lines.indexOf("\nCSG "), position);

    auto* draft = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    ASSERT_TRUE(draft);
    ASSERT_TRUE(draft->repairBrushSource(draft->entityIdAt(0), 6, {}));
    ASSERT_NO_FATAL_FAILURE(compileWithF9AndExpectSuccess(w));
    ASSERT_EQ(history->count(), 2);
    EXPECT_TRUE(issues->findItems("误放在世界中的 ORIGIN", Qt::MatchContains).isEmpty());
    const auto after = history->item(0)->data(Qt::UserRole).toString();
    RecordProperty("after", after.toStdString());
    const auto bsp = readBsp(QDir(after).filePath("level.bsp"));
    ASSERT_TRUE(bsp);
    const auto doors = bsp.value().targetDefinitions.value("hinged_door");
    ASSERT_EQ(doors.size(), 1);
    const auto& door = bsp.value().entityRecords.at(doors.front());
    EXPECT_EQ(door.classname, "func_door_rotating");
    QString origin, model;
    for (const auto& field : door.fields) {
        if (field.key == "origin") origin = field.value;
        if (field.key == "model") model = field.value;
    }
    EXPECT_EQ(model, "*1");
    EXPECT_EQ(origin.simplified(), "40 -28 44");
    RecordProperty("door_origin", origin.toStdString());
    if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) tmp.setAutoRemove(false);
}

TEST(MapEditor, F9WarnsOnlyForTheOpenBrushAndClearsAfterRestoringItsLid) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("open-brush-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "open-brush"));
    auto* issues = w.findChild<QListWidget*>("issues");
    auto* history = w.findChild<QListWidget*>("history");
    w.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
    acceptNextEditorBuildDialog(w);
    QTest::keyClick(&w, Qt::Key_F9);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy() && history->count() == 1; }, 60000));
    const auto hits = issues->findItems("几何上未封闭", Qt::MatchContains);
    ASSERT_EQ(hits.size(), 1);
    const auto message = hits.first()->text();
    EXPECT_TRUE(message.contains("func_wall（targetname=brush_check）") && message.contains("笔刷 1"));
    EXPECT_TRUE(message.contains("MAP 第 74 行"));
    RecordProperty("warning", message.toStdString());
    const auto before = history->item(0)->data(Qt::UserRole).toString();
    RecordProperty("before", before.toStdString());
    QFile log(QDir(before).filePath("build.log"));
    ASSERT_TRUE(log.open(QIODevice::ReadOnly));
    const auto lines = QString::fromUtf8(log.readAll());
    const auto warning = lines.indexOf("几何上未封闭");
    ASSERT_GE(warning, 0);
    EXPECT_GT(lines.indexOf("\nCSG "), warning);
    auto* draft = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    ASSERT_TRUE(draft);
    const auto& doc = draft->document();
    auto fixed = doc.view(doc.entities().at(3).brushes.at(1).span).toByteArray();
    const auto close = fixed.lastIndexOf('}');
    ASSERT_GT(close, 0);
    fixed.insert(close, "( 0 24 32 ) ( 0 40 32 ) ( 16 24 32 ) GRID [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n");
    ASSERT_TRUE(draft->repairBrushSource(draft->entityIdAt(3), 1, fixed));
    ASSERT_NO_FATAL_FAILURE(compileWithF9AndExpectSuccess(w));
    ASSERT_EQ(history->count(), 2);
    EXPECT_TRUE(issues->findItems("几何上未封闭", Qt::MatchContains).isEmpty());
    RecordProperty("after", history->item(0)->data(Qt::UserRole).toString().toStdString());
    if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) tmp.setAutoRemove(false);
}

TEST(MapEditor, F9SmallBrushWarningUsesActualVolumeAndContinuesThroughRad) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("microbrush-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "small-brush-volumes"));
    auto* history = w.findChild<QListWidget*>("history");
    auto* issues = w.findChild<QListWidget*>("issues");
    ASSERT_TRUE(history && issues);
    for (const double threshold : {8., 1.}) {
        w.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
        const int before = history->count();
        QTimer::singleShot(0, &w, [threshold] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* volume = dialog->findChild<QDoubleSpinBox*>("smallBrushVolume");
            ASSERT_TRUE(volume);
            EXPECT_EQ(volume->value(), 8.);
            volume->setValue(threshold);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::keyClick(&w, Qt::Key_F9);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy() && history->count() > before; }, 60000));
        ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功")
            << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
        const auto hits = issues->findItems("小笔刷体积", Qt::MatchContains);
        if (threshold == 8.) {
            ASSERT_EQ(hits.size(), 2);
            EXPECT_TRUE(hits[0]->text().contains("体积 1 立方单位") && hits[0]->text().contains("MAP 第 54 行"));
            EXPECT_TRUE(hits[1]->text().contains("体积 4 立方单位") && hits[1]->text().contains("MAP 第 72 行"));
        } else {
            EXPECT_TRUE(hits.isEmpty());
        }
        ASSERT_GT(history->count(), 0);
        const QDir dir(history->item(0)->data(Qt::UserRole).toString());
        QFile manifest(dir.filePath("manifest.json"));
        ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
        const auto record = QJsonDocument::fromJson(manifest.readAll()).object();
        EXPECT_EQ(record["options"]["small_brush_volume"].toDouble(-1), threshold);
        const auto stages = record["stages"].toArray();
        ASSERT_EQ(stages.size(), 4);
        for (const auto stage : stages) EXPECT_EQ(stage.toObject()["exit_code"].toInt(-1), 0);
        if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) {
            tmp.setAutoRemove(false);
            RecordProperty(threshold == 8. ? "threshold_8" : "threshold_1", dir.path().toStdString());
        }
    }
}

TEST(MapEditor, F9ReportsOnlyTheMisspelledTargetAndAcceptsTheCorrectedDraft) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                          .filePath("entity-targets-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "entity-targets"));
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    const auto field = studio->catalog().field("trigger_relay", "target");
    ASSERT_TRUE(field);
    ASSERT_EQ(field->type, "target_destination");
    auto* issues = w.findChild<QListWidget*>("issues");
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_NO_FATAL_FAILURE(compileWithF9AndExpectSuccess(w));
    const auto warnings = issues->findItems("找不到实体目标", Qt::MatchContains);
    ASSERT_EQ(warnings.size(), 1);
    const auto message = warnings.first()->text();
    EXPECT_TRUE(message.contains("trigger_relay（targetname=hall_switch）"));
    EXPECT_TRUE(message.contains("字段 target") && message.contains("west_gtae") && message.contains("MAP 第 66 行"));
    ASSERT_GT(history->count(), 0);
    RecordProperty("preflight", message.toStdString());
    RecordProperty("before", history->item(0)->data(Qt::UserRole).toString().toStdString());
    const int sender = draft->entityIdAt(3);
    ASSERT_TRUE(draft->apply(draft->revision(), {{PairAction::Set, sender, draft->pairId(sender, 2),
                                                  "target", "west_gate"}}));
    ASSERT_NO_FATAL_FAILURE(compileWithF9AndExpectSuccess(w));
    EXPECT_TRUE(issues->findItems("找不到实体目标", Qt::MatchContains).isEmpty());
    ASSERT_EQ(history->count(), 2);
    RecordProperty("after", history->item(0)->data(Qt::UserRole).toString().toStdString());
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) {
        tmp.setAutoRemove(false);
        RecordProperty("sample_project", tmp.filePath("project.gams").toStdString());
    }
}

TEST(MapEditor, F9WarnsOnSpeeedAndCompilesDoorSpeedAndManagerOutputs) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                          .filePath("entity-fields-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "entity-fields"));
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->catalog().field("func_door", "speed"));
    ASSERT_TRUE(studio->catalog().classes().contains("multi_manager"));
    auto* issues = w.findChild<QListWidget*>("issues");
    auto* history = w.findChild<QListWidget*>("history");
    ASSERT_NO_FATAL_FAILURE(compileWithF9AndExpectSuccess(w));
    const auto warnings = issues->findItems("未在当前游戏的 FGD 中声明", Qt::MatchContains);
    ASSERT_EQ(warnings.size(), 1);
    const auto message = warnings.first()->text();
    EXPECT_TRUE(message.contains("WARNING") && message.contains("func_door（targetname=west_gate）"));
    EXPECT_TRUE(message.contains("speeed") && message.contains("MAP 第 66 行"));
    ASSERT_EQ(history->count(), 1);
    RecordProperty("preflight", message.toStdString());
    RecordProperty("before", history->item(0)->data(Qt::UserRole).toString().toStdString());
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    const int door = draft->entityIdAt(3);
    ASSERT_TRUE(draft->apply(draft->revision(), {{PairAction::Set, door, draft->pairId(door, 2), "speed", "100"}}));
    ASSERT_NO_FATAL_FAILURE(compileWithF9AndExpectSuccess(w));
    EXPECT_TRUE(issues->findItems("未在当前游戏的 FGD 中声明", Qt::MatchContains).isEmpty());
    ASSERT_EQ(history->count(), 2);
    RecordProperty("after", history->item(0)->data(Qt::UserRole).toString().toStdString());
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) {
        tmp.setAutoRemove(false);
        RecordProperty("sample_project", tmp.filePath("project.gams").toStdString());
    }
}

TEST(MapEditor, BspReportClearsSolidSpawnWarningAfterMovingSpawnAndRecompilingRoom) {
    if (qEnvironmentVariableIsEmpty("GAMS_TEST_UNIFIED_HLTOOLS_DIR"))
        GTEST_SKIP() << "Requires the local HLTools compiler for geometry-dependent BSP output.";
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath()))
                          .filePath("solid-spawn-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "spawn-in-solid"));
    auto* history = w.findChild<QListWidget*>("history");
    auto* body = w.findChild<QTextBrowser*>("qaReportBody");
    ASSERT_TRUE(history && body);
    auto verifyBuild = [&](bool inWall) {
        ASSERT_NO_FATAL_FAILURE(compileWithF9AndExpectSuccess(w));
        ASSERT_EQ(history->count(), inWall ? 1 : 2);
        const QDir dir(history->item(0)->data(Qt::UserRole).toString());
        QFile json(dir.filePath("qa.json"));
        ASSERT_TRUE(json.open(QIODevice::ReadOnly));
        const auto items = QJsonDocument::fromJson(json.readAll())["items"].toArray();
        QStringList hits;
        for (const auto& value : items) {
            const auto item = value.toObject();
            if (item["rule_id"].toString() != "bsp.spawn_in_solid") continue;
            EXPECT_EQ(item["severity"].toString(), "WARNING");
            hits << item["description"].toString();
        }
        EXPECT_EQ(hits.size(), inWall ? 1 : 0);
        w.inspect(dir.filePath("level.bsp"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
        const auto reportText = body->toPlainText();
        EXPECT_EQ(reportText.count("CONTENTS_SOLID = -2"), inWall ? 1 : 0);
        if (inWall) {
            ASSERT_EQ(hits.size(), 1);
            EXPECT_TRUE(hits.first().contains("info_player_deathmatch") && hits.first().contains("(80 0 48)"));
            EXPECT_TRUE(hits.first().contains("实心叶区") && reportText.contains(hits.first()));
            RecordProperty("warning", hits.first().toStdString());
        }
        RecordProperty(inWall ? "before" : "after", dir.filePath("qa.html").toStdString());
    };
    ASSERT_NO_FATAL_FAILURE(verifyBuild(true));
    auto* draft = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    ASSERT_TRUE(draft);
    const int spawn = draft->entityIdAt(3);
    ASSERT_EQ(draft->firstValue(spawn, "origin"), "80 0 48");
    ASSERT_TRUE(draft->apply(draft->revision(), {{PairAction::Set, spawn, draft->pairId(spawn, 1),
                                                  "origin", "-64 0 48"}}));
    ASSERT_NO_FATAL_FAILURE(verifyBuild(false));
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) tmp.setAutoRemove(false);
}

TEST(MapEditor, F9AssistantGuidesDuplicateFacesThroughMockRebuild) {
    QTemporaryDir tmp;
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w,tmp,"duplicate-plane"));
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::Mock));
    w.findChild<QLineEdit*>("toolDir")->setText(QString(MOCK_DIR));
    confirmEditorBuild(w);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 30000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(),"编译失败");
    w.findChild<QAction*>("openQuestions")->trigger();
    auto* dock = w.findChild<QDockWidget*>("assistantQuestions");
    ASSERT_TRUE(dock && dock->isVisible());
    dock->findChild<QTabBar*>("mapSections")->setCurrentIndex(1);
    dock->findChild<QPushButton*>("mapLastBuild")->click();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page->toPlainText().contains("重复面")) << page->toPlainText().toStdString();
    page->anchorClicked(QUrl(page->document()->find("教我修复").charFormat().anchorHref()));
    auto* next = dock->findChild<QPushButton*>("fixNext");
    dock->findChild<QPushButton*>("fixLocate")->click();
    ASSERT_EQ(next->text(),uiText("修改固体…"));
    ASSERT_TRUE(next->isEnabled());
    QTimer::singleShot(60,&w,[&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* source = dialog->findChild<QPlainTextEdit*>("problemBrushSource");
        ASSERT_TRUE(source);
        const auto marks = source->extraSelections();
        ASSERT_EQ(marks.size(),2);
        removeMarkedFace(marks.last().cursor);
        QTest::qWait(200);
        auto* save = dialog->findChild<QWidget*>("fixSaveHighlight");
        ASSERT_TRUE(save && save->isVisible());
        QTest::mouseClick(save->parentWidget(),Qt::LeftButton);
    });
    next->click();
    ASSERT_EQ(next->text(),uiText("查看编译设置…")) << page->toPlainText().toStdString();
    ASSERT_TRUE(next->isEnabled());
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    acceptNextEditorBuildDialog(w);
    next->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 30000));
    ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(),"编译成功");
    EXPECT_TRUE(page->toPlainText().contains("本项检查通过")) << page->toPlainText().toStdString();
    ASSERT_EQ(next->text(),uiText("复查"));
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("编译成功"));
    EXPECT_FALSE(page->toPlainText().contains("重复面"));
    EXPECT_TRUE(page->toPlainText().contains("map.player_spawn"));
}

TEST(MapEditor, F9DuplicatePlaneDoubleClickMarksBothSourceFacesAndRepairClearsError) {
    verifyFaceErrorF9("duplicate-plane", "重复面", 1, {4, 6}, "面 4 与面 6", removeMarkedFace);
}

TEST(MapEditor, F9OppositePlaneDoubleClickMarksBothSourceFacesAndRepairClearsError) {
    verifyFaceErrorF9("opposite-plane", "反向重合面", 3, {1, 6}, "面 1 与面 6", removeMarkedFace);
}

TEST(MapEditor, F9InvalidTextureAxisDoubleClickMarksFaceAndRepairClearsError) {
    verifyFaceErrorF9("invalid-texture-axis", "无效贴图轴", 2, {1}, "V 轴在面上没有方向", [](QTextCursor cursor) {
        auto line = cursor.selectedText();
        ASSERT_EQ(line.count("[ 1 0 0 0 ]"), 1);
        cursor.insertText(line.replace("[ 1 0 0 0 ]", "[ 0 0 -1 0 ]"));
    });
}

TEST(MapEditor, F9TwoTextureAxisErrorsLocateIndependentlyAndClearOneAtATime) {
    QTemporaryDir tmp(QDir(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath())).filePath("two-axes-XXXXXX"));
    Window w;
    ASSERT_NO_FATAL_FAILURE(openFaceTestRoom(w, tmp, "two-invalid-texture-axes"));
    if (!qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT")) tmp.setAutoRemove(false);
    const auto& draft = *static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto bytes = [&] { return draft.document().originalBytes().replace("\r\n", "\n"); };
    auto expected = bytes();
    auto* issues = w.findChild<QListWidget*>("issues");
    auto* history = w.findChild<QListWidget*>("history");
    auto compile = [&](int count, const char* step) {
        w.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&w));
        acceptNextEditorBuildDialog(w);
        QTest::keyClick(&w, Qt::Key_F9);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
        ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), count ? "编译失败" : "编译成功")
            << w.findChild<QPlainTextEdit*>("console")->toPlainText().toStdString();
        const auto rows = issues->findItems("无效贴图轴", Qt::MatchContains);
        ASSERT_EQ(rows.size(), count);
        ASSERT_GT(history->count(), 0);
        const QDir output(history->item(0)->data(Qt::UserRole).toString());
        QFile manifest(output.filePath("manifest.json"));
        ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
        const auto record = QJsonDocument::fromJson(manifest.readAll()).object();
        ASSERT_EQ(record["status"].toString(), count ? "failed" : "succeeded");
        QStringList stages, evidence;
        for (auto* row : rows) evidence << row->text();
        for (const auto& entry : record["stages"].toArray()) {
            const auto stage = entry.toObject();
            if (!stage.contains("elapsed_ms")) continue;
            EXPECT_EQ(stage["exit_code"].toInt(-1), 0);
            stages << stage["stage"].toString();
        }
        const QStringList complete{"CSG", "BSP", "VIS", "RAD"};
        EXPECT_EQ(stages, count ? QStringList{} : complete);
        evidence << stages;
        testing::Test::RecordProperty(step, evidence.join('\n').toStdString());
    };
    const QString zero = "U 轴在面上没有方向", collinear = "U、V 轴在面上落在同一条直线上";
    ASSERT_NO_FATAL_FAILURE(compile(2, "both_errors"));
    auto slope = issues->findItems(collinear, Qt::MatchContains);
    auto wall = issues->findItems(zero, Qt::MatchContains);
    ASSERT_EQ(slope.size(), 1);
    ASSERT_EQ(wall.size(), 1);
    ASSERT_NE(wall.first(), slope.first());
    ASSERT_NO_FATAL_FAILURE(inspectFaceIssue(w, slope.first(), 1, {4}, "initial_slope"));
    ASSERT_EQ(bytes(), expected);
    ASSERT_NO_FATAL_FAILURE(inspectFaceIssue(w, wall.first(), 2, {1}, "initial_wall", [](QTextCursor cursor) {
        auto line = cursor.selectedText();
        ASSERT_EQ(line.count("[ 0 0 0 0 ]"), 1);
        cursor.insertText(line.replace("[ 0 0 0 0 ]", "[ 0 1 0 0 ]"));
    }));
    ASSERT_EQ(expected.count("[ 0 0 0 0 ]"), 1);
    expected.replace("[ 0 0 0 0 ]", "[ 0 1 0 0 ]");
    ASSERT_EQ(bytes(), expected);

    ASSERT_NO_FATAL_FAILURE(compile(1, "wall_repaired"));
    EXPECT_TRUE(issues->findItems(zero, Qt::MatchContains).isEmpty());
    slope = issues->findItems(collinear, Qt::MatchContains);
    ASSERT_EQ(slope.size(), 1);
    ASSERT_NO_FATAL_FAILURE(inspectFaceIssue(w, slope.first(), 1, {4}, "remaining_slope", [](QTextCursor cursor) {
        auto line = cursor.selectedText();
        ASSERT_EQ(line.count("[ -1 1 16 0 ]"), 1);
        cursor.insertText(line.replace("[ -1 1 16 0 ]", "[ 1 0 0 0 ]"));
    }));
    ASSERT_EQ(expected.count("[ -1 1 16 0 ]"), 1);
    expected.replace("[ -1 1 16 0 ]", "[ 1 0 0 0 ]");
    ASSERT_EQ(bytes(), expected);
    ASSERT_NO_FATAL_FAILURE(compile(0, "both_repaired"));
}

TEST(MapEditor, PlaytestResolvesChineseResourcesToPlayableMod) {
    QTemporaryDir tmp;
    QDir root(tmp.path());
    const auto exe = root.filePath("client.exe");
    ASSERT_TRUE(QFile::copy(QStringLiteral(MOCK_DIR "/gams_mock_csg.exe"), exe));
    ASSERT_TRUE(root.mkdir("cstrike"));
    QFile gameInfo(root.filePath("cstrike/liblist.gam"));
    ASSERT_TRUE(gameInfo.open(QIODevice::WriteOnly));
    gameInfo.close();
    for (const auto* name : {"cstrike_schinese", "cstrike_tchinese"}) {
        ASSERT_TRUE(root.mkdir(name));
        QVariantMap resources{{"gameExe", exe}, {"modDir", name}};
        auto selected = GamePlaytest::configured(resources);
        ASSERT_TRUE(selected);
        EXPECT_EQ(selected.value().modDirectory, root.filePath("cstrike"));
        ASSERT_TRUE(gameInfo.copy(root.filePath(QString(name) + "/liblist.gam")));
        selected = GamePlaytest::configured(resources);
        ASSERT_TRUE(selected);
        EXPECT_EQ(selected.value().modDirectory, root.filePath(name));
    }
}

TEST(MapEditor, PlaytestKeepsExistingAssetsAndRollsBackOnConflict) {
    QTemporaryDir tmp;
    QDir dir(tmp.path());
    ASSERT_TRUE(dir.mkpath("build/package/maps"));
    ASSERT_TRUE(dir.mkpath("mod/maps"));
    auto write = [&](const QString& path, const QByteArray& data) {
        QFile file(dir.filePath(path));
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    ASSERT_TRUE(write("build/package/maps/level.bsp", "new test map"));
    ASSERT_TRUE(write("mod/test.wad", "existing wad"));
    auto mapHash = hashFile(dir.filePath("build/package/maps/level.bsp"));
    ASSERT_TRUE(mapHash);
    BuildResult result{dir.filePath("build"), "succeeded", {},
                       {{"maps/level.bsp", mapHash.value()}, {"test.wad", QString(64, 'a')}}};
    GamePlaytest target{dir.filePath("absent.exe"), dir.filePath("mod")};
    auto failed = target.start(result);
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code, "playtest.conflict");
    QFile existing(dir.filePath("mod/test.wad"));
    ASSERT_TRUE(existing.open(QIODevice::ReadOnly));
    EXPECT_EQ(existing.readAll(), "existing wad");
    EXPECT_TRUE(QDir(dir.filePath("mod/maps")).entryList(QDir::Files).isEmpty());
    result.packageFiles.remove("test.wad");
    for (const auto* status : {"failed", "cancelled", "timed_out"}) {
        result.status = status;
        EXPECT_FALSE(target.start(result));
        EXPECT_TRUE(QDir(dir.filePath("mod/maps")).entryList(QDir::Files).isEmpty());
    }
    result.status = "succeeded";
    auto missingExe = target.start(result);
    ASSERT_FALSE(missingExe);
    EXPECT_EQ(missingExe.error().code, "playtest.start");
    EXPECT_TRUE(QDir(dir.filePath("mod/maps")).entryList(QDir::Files).isEmpty());
}

TEST(CompileOptions, CompatibleCarveHullPreservesExpertArgumentsAndProfile) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QSettings prefs(tmp.filePath("hulls.ini"), QSettings::IniFormat);
    CompileOptions dialog(prefs, "full", "normal", nullptr);
    auto* compatible = dialog.findChild<QCheckBox*>("compatibleCarveHull");
    auto* args = dialog.findChild<QLineEdit*>("stageArgumentsCSG");
    auto* csg = dialog.findChild<QComboBox*>("editorCsgMode");
    ASSERT_TRUE(compatible && args && csg);
    EXPECT_FALSE(compatible->isChecked());
    args->setText("-cliptype precise");
    EXPECT_FALSE(compatible->isEnabled());
    args->setText("-noclip");
    EXPECT_FALSE(compatible->isEnabled());
    args->setText("-verbose");
    csg->setCurrentIndex(csg->findData("entities"));
    EXPECT_FALSE(compatible->isEnabled());
    csg->setCurrentIndex(csg->findData("normal"));
    ASSERT_TRUE(compatible->isEnabled());
    compatible->click();
    EXPECT_EQ(args->text(), "-cliptype smallest -verbose");
    compatible->click();
    EXPECT_EQ(args->text(), "-verbose");
    compatible->click();
    dialog.accept();
    CompileOptions again(prefs, "full", "normal", nullptr);
    EXPECT_TRUE(again.findChild<QCheckBox*>("compatibleCarveHull")->isChecked());
}

TEST(CompileOptions, CarveSeamRepairIsOptInAndRequiresBsp) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QSettings prefs(tmp.filePath("seams.ini"), QSettings::IniFormat);
    CompileOptions dialog(prefs, "full", "normal", nullptr);
    auto* option = dialog.findChild<QCheckBox*>("repairCarvedSurfaces");
    ASSERT_NE(option, nullptr);
    EXPECT_FALSE(option->isChecked());
    option->setChecked(true);
    auto* bsp = dialog.findChild<QComboBox*>("editorBspMode");
    ASSERT_NE(bsp, nullptr);
    bsp->setCurrentIndex(bsp->findData("off"));
    EXPECT_FALSE(option->isEnabled());
    bsp->setCurrentIndex(bsp->findData("normal"));
    EXPECT_TRUE(option->isEnabled());
    dialog.accept();
    CompileOptions again(prefs, "full", "normal", nullptr);
    EXPECT_TRUE(again.findChild<QCheckBox*>("repairCarvedSurfaces")->isChecked());
}

TEST(CompileOptions, PlaytestRequiresBspAndCancelPreservesPreference) {
    QTemporaryDir tmp;
    QSettings prefs(tmp.filePath("test.ini"), QSettings::IniFormat);
    CompileOptions dialog(prefs, "off", "off", nullptr);
    auto* test = dialog.findChild<QCheckBox*>("playtestAfterBuild");
    EXPECT_FALSE(test->isChecked());
    test->setChecked(true);
    auto* bsp = dialog.findChild<QComboBox*>("editorBspMode");
    bsp->setCurrentIndex(bsp->findData("off"));
    EXPECT_FALSE(test->isEnabled());
    bsp->setCurrentIndex(bsp->findData("normal"));
    EXPECT_TRUE(test->isEnabled());
    dialog.reject();
    EXPECT_FALSE(prefs.value("editor/build/playtest").toBool());
}

TEST(MapEditor, CompileOptionsPersistCancelAndDriveF9) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap saved;
    for (const auto& key : {"visQuality", "extraRad", "editor/build/includeVis", "editor/build/includeRad",
                            "editor/build/qualityProfiles", "editor/build/qualityProfile"})
        saved.insert(key, prefs.value(key));
    auto restore = qScopeGuard([&] {
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) {
            if (it.value().isValid()) prefs.setValue(it.key(), it.value());
            else prefs.remove(it.key());
        }
    });

    const QString root = qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QDir::tempPath());
    QTemporaryDir tmp(QDir(root).filePath("compile-options-XXXXXX"));
    ASSERT_TRUE(tmp.isValid());
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (const auto& name : {"room.map", "grid.wad", "room.rad"})
        ASSERT_TRUE(QFile::copy(fixture + name, tmp.filePath(name)));
    Project project{tmp.path(), tmp.filePath("room.map"), tmp.filePath("room.rad"), {}, {tmp.filePath("grid.wad")}};
    const auto original = hashFile(project.map).value();
    const auto vTools = qEnvironmentVariable("GAMS_EDITOR_VHLT");
    const auto sTools = qEnvironmentVariable("GAMS_EDITOR_SDLIGHT");
    const bool native = !vTools.isEmpty() && !sTools.isEmpty();
    if (native && !qEnvironmentVariableIsEmpty("GAMS_EDITOR_QA_ROOT"))
        tmp.setAutoRemove(false);
    QDir builds(tmp.filePath("build_qa"));
    for (const bool geometryOnly : {true, false}) {
        Window w;
        w.show();
        if (geometryOnly)
            ASSERT_TRUE(w.createProject(project));
        else
            ASSERT_TRUE(w.openProject(tmp.filePath("project.gams")));
        w.findChild<QComboBox*>("family")->setCurrentIndex(int(native ? Family::VHLT : Family::Mock));
        w.findChild<QLineEdit*>("toolDir")->setText(native ? vTools : QString(MOCK_DIR));
        w.findChild<QComboBox*>("RADFamily")->setCurrentIndex(1 + int(native ? Family::SDHLT : Family::Mock));
        w.findChild<QLineEdit*>("RADDirectory")->setText(native ? sTools : QString(MOCK_DIR));
        auto* options = w.findChild<QAction*>("editorBuildOptions");
        ASSERT_TRUE(options);
        auto change = [&](QAction* action, QDialogButtonBox::StandardButton response) {
            const bool cancel = response == QDialogButtonBox::Cancel;
            bool visited = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(dialog);
                visited = true;
                auto* vis = dialog->findChild<QComboBox*>("editorVisMode");
                auto* rad = dialog->findChild<QComboBox*>("editorRadMode");
                auto* profiles = dialog->findChild<QComboBox*>("compileProfiles");
                if (!geometryOnly || cancel) {
                    EXPECT_EQ(vis->currentData().toString(), "off");
                    EXPECT_EQ(rad->currentData().toString(), "off");
                }
                const QString customName = "测试/快速加光照";
                if (geometryOnly && !cancel) {
                    profiles->setCurrentText("快速检查");
                    EXPECT_EQ(vis->currentData().toString(), "fast");
                    EXPECT_EQ(rad->currentData().toString(), "normal");
                    rad->setCurrentIndex(rad->findData("extra"));
                    EXPECT_EQ(profiles->currentText(), "自定义");
                    dialog->findChild<QLineEdit*>("compileProfileName")->setText(customName);
                    dialog->findChild<QPushButton*>("addCompileProfile")->click();
                    EXPECT_EQ(profiles->currentText(), customName);
                    profiles->setCurrentText("只看结构");
                } else {
                    EXPECT_EQ(profiles->currentText(), "只看结构");
                    profiles->setCurrentText(customName);
                    EXPECT_EQ(vis->currentData().toString(), "fast");
                    EXPECT_EQ(rad->currentData().toString(), "extra");
                    if (cancel)
                        dialog->findChild<QPushButton*>("removeCompileProfile")->click();
                }
                EXPECT_EQ(dialog->findChild<QLabel*>("editorBuildPlan")->text(), geometryOnly && !cancel
                              ? QString("CSG → BSP") : QString("CSG → BSP → VIS → RAD"));
                dialog->findChild<QDialogButtonBox*>()->button(response)->click();
            });
            action->trigger();
            EXPECT_TRUE(visited);
        };
        const auto prior = builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        auto* run = w.findChild<QAction*>("compileEditorDraft");
        ASSERT_TRUE(run);
        if (geometryOnly) {
            change(options, QDialogButtonBox::Save);
            change(options, QDialogButtonBox::Cancel);
            change(run, QDialogButtonBox::Cancel);
            EXPECT_FALSE(w.busy());
            EXPECT_EQ(builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot), prior);
            EXPECT_EQ(prefs.value("editor/build/qualityProfile").toString(), "只看结构");
            confirmEditorBuild(w);
        } else {
            change(run, QDialogButtonBox::Ok);
        }
        ASSERT_TRUE(w.busy());
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
        ASSERT_EQ(w.findChild<QLabel*>("buildStatus")->text(), "编译成功")
            << w.findChild<QPlainTextEdit*>("console")->toPlainText().right(3000).toStdString();
        auto added = builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& old : prior) added.removeAll(old);
        ASSERT_EQ(added.size(), 1);
        QDir output(builds.filePath(added.first()));
        QFile file(output.filePath("manifest.json"));
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        const auto m = QJsonDocument::fromJson(file.readAll()).object();
        const auto stages = m["stages"].toArray();
        ASSERT_EQ(stages.size(), geometryOnly ? 2 : 4);
        const QString profileName = geometryOnly ? "只看结构" : "测试/快速加光照";
        EXPECT_EQ(m["editor_profile"].toString(), profileName);
        auto* history = w.findChild<QListWidget*>("history");
        auto* table = w.findChild<QTableWidget*>("buildProvenance");
        const auto items = history->findItems(profileName, Qt::MatchContains);
        ASSERT_EQ(items.size(), 1);
        history->setCurrentItem(items.first());
        auto value = [&](const QString& label) -> QString {
            for (int i = 0; i < table->rowCount(); ++i)
                if (table->item(i, 0)->text() == label)
                    return table->item(i, 1)->text();
            return {};
        };
        EXPECT_EQ(value("F9 编译方案"), profileName);
        EXPECT_FALSE(value("构建总用时").isEmpty());
        EXPECT_FALSE(value("CSG 用时").isEmpty());
        EXPECT_EQ(value("RAD 用时").isEmpty(), geometryOnly);
        if (!geometryOnly) {
            const auto other = history->findItems("只看结构", Qt::MatchContains);
            ASSERT_EQ(other.size(), 1);
            other.first()->setSelected(true);
            ASSERT_EQ(table->columnCount(), 3);
            const auto rows = table->findItems("RAD 用时", Qt::MatchExactly);
            ASSERT_EQ(rows.size(), 1);
            const auto* left = table->item(rows.first()->row(), 1);
            const auto* right = table->item(rows.first()->row(), 2);
            EXPECT_NE(left->text() == "—", right->text() == "—");
            EXPECT_TRUE(left->font().bold() && right->font().bold());
            auto* reuse = w.findChild<QPushButton*>("reuseBuildQuality");
            ASSERT_TRUE(reuse);
            EXPECT_FALSE(reuse->isEnabled());
            history->setCurrentItem(other.first(), QItemSelectionModel::ClearAndSelect);
            ASSERT_TRUE(reuse->isEnabled());
            for (bool save : {false, true}) {
                bool visited = false;
                QTimer::singleShot(0, &w, [&] {
                    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    ASSERT_TRUE(dialog);
                    visited = true;
                    EXPECT_EQ(dialog->findChild<QComboBox*>("compileProfiles")->currentText(), "只看结构");
                    EXPECT_EQ(dialog->findChild<QComboBox*>("editorVisMode")->currentData().toString(), "off");
                    EXPECT_EQ(dialog->findChild<QComboBox*>("editorRadMode")->currentData().toString(), "off");
                    if (save) dialog->accept();
                    else dialog->reject();
                });
                reuse->click();
                ASSERT_TRUE(visited);
                EXPECT_EQ(prefs.value("editor/build/qualityProfile").toString(), save ? QString("只看结构") : profileName);
                EXPECT_EQ(prefs.value("editor/build/includeVis").toBool(), !save);
                EXPECT_EQ(prefs.value("editor/build/includeRad").toBool(), !save);
                EXPECT_EQ(builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 2);
            }
            const auto previousBuilds = builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            confirmEditorBuild(w);
            ASSERT_TRUE(QTest::qWaitFor([&] { return !w.busy(); }, 60000));
            auto nextBuilds = builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const auto& old : previousBuilds) nextBuilds.removeAll(old);
            ASSERT_EQ(nextBuilds.size(), 1);
            const QDir next(builds.filePath(nextBuilds.first()));
            QFile nextManifest(next.filePath("manifest.json"));
            ASSERT_TRUE(nextManifest.open(QIODevice::ReadOnly));
            const auto restored = QJsonDocument::fromJson(nextManifest.readAll()).object();
            EXPECT_EQ(restored["status"].toString(), "succeeded");
            EXPECT_EQ(restored["editor_profile"].toString(), "只看结构");
            EXPECT_EQ(restored["planned_stages"].toArray(), (QJsonArray{"CSG", "BSP"}));
            EXPECT_EQ(restored["stages"].toArray().size(), 2);
            EXPECT_EQ(restored["input_kind"].toString(), "draft");
            EXPECT_EQ(restored["snapshot_id"], m["snapshot_id"]);
            EXPECT_TRUE(readBsp(next.filePath("level.bsp")));
        }
        if (!geometryOnly) {
            EXPECT_TRUE(stages[2].toObject()["argv"].toArray().contains("-fast"));
            EXPECT_TRUE(stages[3].toObject()["argv"].toArray().contains("-extra"));
        }
        EXPECT_EQ(m["input_kind"].toString(), "draft");
        EXPECT_EQ(hashFile(project.map).value(), original);
        EXPECT_TRUE(QFileInfo::exists(output.filePath("level.bsp")));
    }
}
} // namespace
} // namespace gams
