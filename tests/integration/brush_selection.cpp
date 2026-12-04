#include "apps/desktop/brush_selection.h"
#include <QGroupBox>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include "apps/desktop/editor_render.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QMenu>
#include <QQuaternion>
#include <QScopeGuard>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(BrushSelection, SharedPivotAcrossOwnersPreservesTextureAndCommitsOnlyOnce) {
    for (bool valve : {false, true}) {
        auto raw = valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                         : "{\n\"classname\" \"worldspawn\"\n}\n";
        MapDraft d(MapDocument::parse(raw).value());
        ASSERT_TRUE(d.addBox({-48, -16, 0}, {-16, 16, 16}, "A"));
        ASSERT_TRUE(d.addBox({32, 8, 16}, {80, 32, 64}, "B"));
        auto owner = d.convertBrush(0, 1, "func_wall");
        ASSERT_TRUE(owner);
        const BrushKeys both{{0, 0}, owner.value()};
        auto group = QUuid::createUuid();
        auto original = d.document().originalBytes();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), both, group));
        const auto grouped = d.document().originalBytes();
        MapDraft reopened(MapDocument::parse(grouped).value());
        for (const auto& b : BrushScene::build(reopened).brushes)
            EXPECT_EQ(b.group, group);
        auto scene = BrushScene::build(d);
        const QVector3D pivot(16, 8, 32);
        for (auto [h, v] : {QPair{0, 1}, QPair{0, 2}, QPair{1, 2}}) {
            auto rev = d.revision();
            ASSERT_TRUE(BrushSelection::transform(d, scene, both, {}, h, v, -1));
            EXPECT_EQ(d.revision(), rev + 1);
            auto rotated = BrushScene::build(d);
            ASSERT_EQ(rotated.brushes.size(), 2);
            for (int i = 0; i < 2; ++i) {
                const auto& a = scene.brushes[i];
                const auto& b = rotated.brushes[i];
                EXPECT_EQ(a.entity, b.entity);
                EXPECT_EQ(b.group, group);
                for (int f = 0; f < a.faces.size(); ++f)
                    for (auto p : a.faces[f].vertices) {
                        auto q = p;
                        q[h] = pivot[h] + p[v] - pivot[v];
                        q[v] = pivot[v] - p[h] + pivot[h];
                        EXPECT_TRUE(b.faces[f].vertices.contains(q));
                        EXPECT_NEAR(QVector3D::dotProduct(a.faces[f].u, p) + a.faces[f].shift.x(),
                                    QVector3D::dotProduct(b.faces[f].u, q) + b.faces[f].shift.x(), 0.001);
                    }
            }
            EXPECT_FALSE(BrushSelection::transform(d, scene, both, {16, 0, 0}, h, v, 0));
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), grouped);
        }
        // Only the second brush exceeds the bound. The first must not move either.
        const auto rev = d.revision();
        EXPECT_FALSE(BrushSelection::transform(d, scene, both, {32720, 0, 0}, 0, 1, 0));
        EXPECT_EQ(d.revision(), rev);
        EXPECT_EQ(d.document().originalBytes(), grouped);
        ASSERT_TRUE(BrushSelection::setGroup(d, scene, both, {}));
        EXPECT_EQ(d.document().originalBytes(), original);
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), grouped);
        ASSERT_TRUE(d.redo());
        EXPECT_EQ(d.document().originalBytes(), original);
    }
}
TEST(BrushSelection, AlignsNineAnchorsWithGroupsAsRigidObjects) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({-31, -22, -11}, {-23, -14, -3}, "A"));
    ASSERT_TRUE(d.addBox({-10, -8, 1}, {0, 2, 10}, "B"));
    ASSERT_TRUE(d.addBox({23, 42, 61}, {64, 80, 100}, "C"));
    ASSERT_TRUE(d.addBox({130, 130, 130}, {150, 150, 150}, "UNSELECTED"));
    auto owner = d.convertBrush(0, 1, "func_wall");
    ASSERT_TRUE(owner);
    const BrushKeys group{{0, 0}, owner.value()};
    const auto tag = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), group, tag));
    BrushKeys selection = group;
    selection.insert({0, 1});
    const auto baseline = d.document().originalBytes();
    const auto source = BrushScene::build(d);
    const QVector3D groupLo(-31, -22, -11), groupHi(0, 2, 10), soloLo(23, 42, 61), soloHi(64, 80, 100);
    for (int axis = 0; axis < 3; ++axis) {
        for (auto anchor : {BrushAlignment::Minimum, BrushAlignment::Center, BrushAlignment::Maximum}) {
            SCOPED_TRACE(axis);
            const auto rev = d.revision();
            ASSERT_TRUE(BrushSelection::align(d, source, selection, axis, anchor));
            EXPECT_EQ(d.revision(), rev + 1);
            auto after = BrushScene::build(d);
            ASSERT_EQ(after.brushes.size(), source.brushes.size());
            for (int i = 0; i < after.brushes.size(); ++i) {
                const auto& a = source.brushes[i];
                const auto& b = after.brushes[i];
                const bool grouped = group.contains({a.entity, a.index});
                const auto low = grouped ? groupLo : soloLo;
                const auto high = grouped ? groupHi : soloHi;
                float offset = 0;
                if (selection.contains({a.entity, a.index})) {
                    if (anchor == BrushAlignment::Minimum)
                        offset = groupLo[axis] - low[axis];
                    if (anchor == BrushAlignment::Maximum)
                        offset = soloHi[axis] - high[axis];
                    if (anchor == BrushAlignment::Center)
                        offset = (groupLo[axis] + soloHi[axis] - low[axis] - high[axis]) * 0.5f;
                }
                QVector3D delta;
                delta[axis] = offset;
                EXPECT_EQ(b.low, a.low + delta);
                EXPECT_EQ(b.high, a.high + delta);
                EXPECT_EQ(b.entity, a.entity);
                EXPECT_EQ(b.group, a.group);
            }
            const auto bytes = d.document().originalBytes();
            ASSERT_TRUE(BrushSelection::align(d, after, selection, axis, anchor));
            EXPECT_EQ(d.revision(), rev + 1);
            EXPECT_FALSE(BrushSelection::align(d, source, selection, axis, anchor));
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), baseline);
            ASSERT_TRUE(d.redo());
            EXPECT_EQ(d.document().originalBytes(), bytes);
            ASSERT_TRUE(d.undo());
        }
    }
}
TEST(BrushSelection, MirrorsWedgeAndEntityAtCommonCenterWithTextureLockAndSingleUndo) {
    for (bool valve : {false, true}) {
        MapDraft d(MapDocument::parse(valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                                            : "{\n\"classname\" \"worldspawn\"\n}\n")
                       .value());
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge, {-40, -23, -16}, {-8, -7, 0}, 2, 4, "SLOPE"));
        ASSERT_TRUE(d.addBox({5, 10, 17}, {31, 38, 51}, "TRIM"));
        ASSERT_TRUE(d.addBox({150, 60, 10}, {170, 80, 30}, "UNSELECTED"));
        auto owner = d.convertBrush(0, 1, "func_wall");
        ASSERT_TRUE(owner);
        const BrushKeys keys{{0, 0}, owner.value()};
        const auto tag = QUuid::createUuid();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), keys, tag));
        const auto source = BrushScene::build(d);
        const auto baseline = d.document().originalBytes();
        const QVector3D twicePivot(-9, 15, 35);
        for (int axis = 0; axis < 3; ++axis) {
            SCOPED_TRACE(axis);
            const auto rev = d.revision();
            ASSERT_TRUE(BrushSelection::mirror(d, source, keys, axis));
            EXPECT_EQ(d.revision(), rev + 1);
            auto result = BrushScene::build(d);
            ASSERT_EQ(result.brushes.size(), 3);
            for (int i = 0; i < result.brushes.size(); ++i) {
                const auto& a = source.brushes[i];
                const auto& b = result.brushes[i];
                const bool moved = keys.contains({a.entity, a.index});
                EXPECT_EQ(b.entity, a.entity);
                EXPECT_EQ(b.group, a.group);
                ASSERT_EQ(b.faces.size(), a.faces.size());
                for (int f = 0; f < a.faces.size(); ++f) {
                    const auto& oldFace = a.faces[f];
                    const auto& newFace = b.faces[f];
                    auto inward = oldFace.inward;
                    if (moved)
                        inward[axis] *= -1;
                    EXPECT_LT((inward - newFace.inward).length(), 1e-5f);
                    for (auto p : oldFace.vertices) {
                        auto q = p;
                        if (moved)
                            q[axis] = twicePivot[axis] - p[axis];
                        EXPECT_TRUE(std::any_of(newFace.vertices.begin(), newFace.vertices.end(),
                                                [&](auto v) { return (v - q).length() < 0.001f; }));
                        EXPECT_NEAR(QVector3D::dotProduct(oldFace.u, p) + oldFace.shift.x(),
                                    QVector3D::dotProduct(newFace.u, q) + newFace.shift.x(), 0.001);
                        EXPECT_NEAR(QVector3D::dotProduct(oldFace.v, p) + oldFace.shift.y(),
                                    QVector3D::dotProduct(newFace.v, q) + newFace.shift.y(), 0.001);
                    }
                }
            }
            const auto mirrored = d.document().originalBytes();
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), baseline);
            ASSERT_TRUE(d.redo());
            EXPECT_EQ(d.document().originalBytes(), mirrored);
            ASSERT_TRUE(d.undo());
        }
    }
}
TEST(ComponentTransform, GroupUsesCommonCenterForSignedScaleEulerRotationAndOffset) {
    for (bool valve : {false, true}) {
        auto raw = valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                         : "{\n\"classname\" \"worldspawn\"\n}\n";
        MapDraft d(MapDocument::parse(raw).value());
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge, {-45, -16, 0}, {-13, 8, 28}, 2, 4, "RAMP"));
        ASSERT_TRUE(d.addBox({15, -8, 6}, {55, 32, 44}, "WALL"));
        ASSERT_TRUE(d.addBox({100, 100, 100}, {132, 132, 132}, "UNSELECTED"));
        auto owner = d.convertBrush(0, 1, "func_wall");
        ASSERT_TRUE(owner);
        BrushKeys selected{{0, 0}, owner.value()};
        auto tag = QUuid::createUuid();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), selected, tag));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, owner.value().first, 0, "origin", "18 8 24"}}));
        auto source = BrushScene::build(d);
        auto before = d.document().originalBytes();
        const auto pivot = QVector3D(5, 8, 22);
        for (auto angles : {QVector3D(0, 0, 90), QVector3D(18, -24.5f, 36)}) {
            const auto rev = d.revision();
            ComponentTransform opts{{9.5, -2, 7}, angles, {-1.5, 0.5, 2}};
            auto rotation = QQuaternion::fromAxisAndAngle(0, 0, 1, angles.z()) *
                            QQuaternion::fromAxisAndAngle(0, 1, 0, angles.y()) *
                            QQuaternion::fromAxisAndAngle(1, 0, 0, angles.x());
            auto move = [&](QVector3D p) {
                return pivot + opts.offset + rotation.rotatedVector((p - pivot) * opts.scale);
            };
            auto result = BrushSelection::transformComponents(d, source, selected, opts);
            ASSERT_TRUE(result) << result.error().message.toStdString();
            EXPECT_EQ(d.revision(), rev + 1);
            auto edited = BrushScene::build(d);
            ASSERT_EQ(edited.brushes.size(), source.brushes.size());
            auto origin = d.firstValue(owner.value().first, "origin").split(' ');
            ASSERT_EQ(origin.size(), 3);
            EXPECT_LT(
                (QVector3D(origin[0].toFloat(), origin[1].toFloat(), origin[2].toFloat()) - move({18, 8, 24}))
                    .length(),
                0.001);
            for (int i = 0; i < edited.brushes.size(); ++i) {
                const auto& old = source.brushes[i];
                const auto& brush = edited.brushes[i];
                const bool transformed = selected.contains({old.entity, old.index});
                EXPECT_EQ(brush.group, old.group);
                EXPECT_EQ(brush.entity, old.entity);
                ASSERT_EQ(brush.faces.size(), old.faces.size());
                for (int f = 0; f < brush.faces.size(); ++f) {
                    const auto& a = old.faces[f];
                    const auto& b = brush.faces[f];
                    for (auto p : a.vertices) {
                        auto q = transformed ? move(p) : p;
                        EXPECT_TRUE(std::any_of(b.vertices.begin(), b.vertices.end(),
                                                [&](auto v) { return (v - q).length() < 0.003f; }));
                        if (valve || angles.x() == 0 || !transformed) {
                            EXPECT_NEAR(QVector3D::dotProduct(b.u, q) + b.shift.x(),
                                        QVector3D::dotProduct(a.u, p) + a.shift.x(), 0.003);
                            EXPECT_NEAR(QVector3D::dotProduct(b.v, q) + b.shift.y(),
                                        QVector3D::dotProduct(a.v, p) + a.shift.y(), 0.003);
                        }
                    }
                }
            }
            auto after = d.document().originalBytes();
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(before, d.document().originalBytes());
            ASSERT_TRUE(d.redo());
            EXPECT_EQ(after, d.document().originalBytes());
            ASSERT_TRUE(d.undo());
        }
    }
}
TEST(ComponentTransform, ShearKeepsOppositeEdgeAndValveTextureCoordinatesAndMovesEntityPivot) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n").value());
    ASSERT_TRUE(d.addBox({0,0,0},{32,64,16},"GRID"));
    ASSERT_TRUE(d.addBox({32,0,0},{64,64,16},"GRID"));
    auto door = d.convertBrushes({{0,0},{0,1}},"func_door");
    ASSERT_TRUE(door);
    const int id = door.value().cbegin()->first;
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,id,0,"origin","32 32 8"}}));
    const auto original = d.document().originalBytes();
    const auto scene = BrushScene::build(d);
    ComponentTransform transform;
    transform.pivot = QVector3D{};
    transform.shear = {0,1,.5};
    ASSERT_TRUE(BrushSelection::transformComponents(d,scene,door.value(),transform));
    const auto moved = BrushScene::build(d);
    ASSERT_EQ(moved.brushes.size(),2);
    EXPECT_EQ(d.firstValue(id,"origin"),"48 32 8");
    for (int i=0; i<2; ++i) {
        const auto& old = scene.brushes[i];
        const auto& next = moved.brushes[i];
        for (int f=0; f<old.faces.size(); ++f) {
            const auto& a = old.faces[f];
            const auto& b = next.faces[f];
            for (const auto p : a.vertices) {
                const auto q = p + QVector3D(.5f*p.y(),0,0);
                EXPECT_TRUE(std::any_of(b.vertices.begin(),b.vertices.end(),[&](auto v){return (q-v).length()<.01f;}));
                EXPECT_NEAR(QVector3D::dotProduct(p,a.u)+a.shift.x(),QVector3D::dotProduct(q,b.u)+b.shift.x(),.001);
                EXPECT_NEAR(QVector3D::dotProduct(p,a.v)+a.shift.y(),QVector3D::dotProduct(q,b.v)+b.shift.y(),.001);
            }
        }
    }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(),original);
}
TEST(ComponentTransform, UnchangedAndRejectedOperationsPreserveWholeSelectionAndHistory) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({0, 0, 0}, {16, 16, 16}, "FIRST"));
    ASSERT_TRUE(d.addBox({160, 0, 0}, {192, 16, 16}, "LAST"));
    const auto source = BrushScene::build(d);
    const BrushKeys keys{{0, 0}, {0, 1}};
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    ASSERT_TRUE(BrushSelection::transformComponents(d, source, keys, {}));
    // Only the second member exceeds the world limit.
    EXPECT_FALSE(BrushSelection::transformComponents(d, source, keys, {{32600, 0, 0}, {}, {1, 1, 1}}));
    EXPECT_FALSE(BrushSelection::transformComponents(d, source, keys, {{}, {}, {1, 0, 1}}));
    EXPECT_FALSE(BrushSelection::transformComponents(d, source, keys, {{}, {float(qQNaN()), 0, 0}, {1, 1, 1}}));
    EXPECT_EQ(d.document().originalBytes(), before);
    EXPECT_EQ(d.revision(), rev);
    ASSERT_TRUE(BrushSelection::transformComponents(d, source, keys, {{-4, 7, 12}, {}, {0.5f, 1, 1}}));
    auto moved = BrushScene::build(d);
    ASSERT_EQ(moved.brushes.size(), 2);
    EXPECT_EQ(moved.brushes[0].low, QVector3D(44, 7, 12));
    EXPECT_EQ(moved.brushes[1].high, QVector3D(140, 23, 28));
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}
TEST(ComponentTransform, ContextMenuAndCtrlMEditGroupAsOneUndoStep) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-32, -16, 0}, {8, 16, 16}, "FIRST"));
    ASSERT_TRUE(d.addBox({16, -16, 0}, {32, 16, 16}, "LAST"));
    auto tag = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), {{0, 0}, {0, 1}}, tag));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* action = w.findChild<QAction*>("transformComponents");
    ASSERT_TRUE(top && action);
    EXPECT_FALSE(action->isEnabled());
    const auto scale = std::clamp(.82f * std::min(top->width()/256.f, top->height()/128.f), .01f, 2.f);
    const QPoint firstCenter(qRound(top->width()*.5 - 12*scale), qRound(top->height()*.5));
    QTest::mouseClick(top, Qt::LeftButton, {}, firstCenter);
    ASSERT_TRUE(action->isEnabled());
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    for (bool cancel : {true, false}) {
        QMenu* menu = nullptr;
        if (cancel) {
            QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
            menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu && menu->actions().contains(action));
        }
        bool visited = false;
        QTimer modalTimer;
        QObject::connect(&modalTimer, &QTimer::timeout, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            modalTimer.stop();
            auto close = qScopeGuard([&] {
                if (dialog->isVisible())
                    dialog->reject();
            });
            auto* offset = dialog->findChild<QDoubleSpinBox*>("componentOffsetY");
            auto* angle = dialog->findChild<QDoubleSpinBox*>("componentAngleZ");
            auto* scale = dialog->findChild<QDoubleSpinBox*>("componentScaleX");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(offset && angle && scale && buttons);
            visited = true;
            EXPECT_EQ(scale->value(), 1);
            offset->setValue(24);
            angle->setValue(90);
            if (cancel) {
                buttons->button(QDialogButtonBox::Cancel)->click();
                return;
            }
            scale->setValue(0);
            buttons->button(QDialogButtonBox::Ok)->click();
            EXPECT_EQ(d.revision(), rev);
            EXPECT_TRUE(dialog->isVisible());
            scale->setValue(2);
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        modalTimer.start(1);
        if (menu) {
            menu->setActiveAction(action);
            QTest::keyClick(menu, Qt::Key_Return);
        } else {
            w.activateWindow();
            top->setFocus();
            QApplication::processEvents();
            QTest::keyClick(top, Qt::Key_M, Qt::ControlModifier);
        }
        ASSERT_TRUE(visited);
        if (cancel)
            EXPECT_EQ(d.document().originalBytes(), before);
    }
    EXPECT_EQ(d.revision(), rev + 1);
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 2);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(-16, -40, 0));
    EXPECT_EQ(scene.brushes[1].high, QVector3D(16, 88, 16));
    EXPECT_EQ(scene.brushes[1].group, tag);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), before);
}
TEST(BrushSelection, ArrowKeysMoveSelectedBrushesOneCurrentGridStepInEachView) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-47,-13,-11},{-15,19,21},"LEFT"));
    ASSERT_TRUE(d.addBox({17,-13,-11},{49,19,21},"RIGHT"));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","solid-arrow-keys");
    prefs.setValue("editor/grid/nudge",false); // Also covers configurations saved by older versions.
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* grid = editor->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(top && grid);
    const auto scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    auto center = [&](int relativeX) {
        return QPoint(qRound(top->width()*.5+relativeX*scale),qRound(top->height()*.5));
    };
    grid->setCurrentText("8");
    auto revision = d.revision();
    QTest::keyClick(top,Qt::Key_Right);
    EXPECT_EQ(d.revision(),revision);
    QTest::mouseClick(top,Qt::LeftButton,{},center(-32));
    QTest::keyClick(top,Qt::Key_Right);
    ASSERT_EQ(d.revision(),++revision);
    const auto afterSingle = BrushScene::build(d).brushes;
    EXPECT_EQ(afterSingle[0].low,QVector3D(-39,-13,-11));
    EXPECT_EQ(afterSingle[1].low,QVector3D(17,-13,-11));
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,center(32));

    struct Plane { const char* name; int horizontal, vertical; };
    QVector3D offset;
    QByteArray beforeLastKey;
    for (const auto plane : {Plane{"topView",0,1}, Plane{"frontView",0,2}, Plane{"sideView",1,2}}) {
        SCOPED_TRACE(plane.name);
        auto* pane = editor->findChild<QWidget*>(plane.name);
        ASSERT_TRUE(pane);
        pane->setFocus();
        for (auto key : {Qt::Key_Up,Qt::Key_Right,Qt::Key_Down,Qt::Key_Left}) {
            const bool positive = key == Qt::Key_Up || key == Qt::Key_Right;
            const int step = positive ? 16 : 4;
            grid->setCurrentText(QString::number(step));
            beforeLastKey = d.document().originalBytes();
            QTest::keyClick(pane,key);
            ASSERT_EQ(d.revision(),++revision);
            offset[(key == Qt::Key_Up || key == Qt::Key_Down) ? plane.vertical : plane.horizontal]
                += positive ? step : -step;
            const auto moved = BrushScene::build(d).brushes;
            ASSERT_EQ(moved.size(),afterSingle.size());
            for (int i=0; i<moved.size(); ++i) {
                EXPECT_EQ(moved[i].low,afterSingle[i].low+offset);
                EXPECT_EQ(moved[i].high,afterSingle[i].high+offset);
            }
        }
    }
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),beforeLastKey);
}
TEST(BrushSelection, AppliedViewOptionsControlGridDragMarqueeAndVertexNudge) {
    Window w;
    w.resize(1240, 800);
    w.show();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({3,5,0},{67,69,64},"GRID"));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","selection-preferences-test");
    prefs.setValue("editor/grid/nudge",true);
    prefs.setValue("editor/grid/autoConfirm",false);
    prefs.setValue("editor/render/dragSelection",false);
    prefs.setValue("editor/grid/size","16");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto scale = std::clamp(.82f * std::min(top->width()/256.f, top->height()/128.f), .01f, 2.f);
    auto xy = [&](int x, int y) {
        return QPoint(qRound(top->width()*.5 + (x-35)*scale),qRound(top->height()*.5 - (y-37)*scale));
    };
    const auto unselected = camera->grab().toImage();
    QTest::mouseClick(top,Qt::LeftButton,{},xy(35,37));
    ASSERT_NE(camera->grab().toImage(),unselected);
    QTest::mousePress(top,Qt::LeftButton,{},xy(-24,92));
    QTest::mouseRelease(top,Qt::LeftButton,{},xy(85,-18));
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_EQ(editor->selectedEntity(),0);
    QTest::mousePress(top,Qt::LeftButton,{},xy(35,37));
    QTest::mouseMove(top,xy(51,37));
    const auto dragging = camera->grab().toImage();
    ASSERT_EQ(dragging.size(),unselected.size());
    int wirePixels = 0;
    for (int y = 0; y < dragging.height(); ++y)
        for (int x = 0; x < dragging.width(); ++x)
            if (dragging.pixel(x,y) != unselected.pixel(x,y)) {
                ASSERT_EQ(dragging.pixel(x,y),qRgb(255,211,107));
                ++wirePixels;
            }
    EXPECT_GT(wirePixels,20);
    QTest::mouseRelease(top,Qt::LeftButton,{},xy(51,37));
    auto solid = BrushScene::build(d).brushes.first();
    EXPECT_EQ(solid.low,QVector3D(16,0,0));
    EXPECT_EQ(solid.high,QVector3D(80,64,64));
    QTest::keyClick(top,Qt::Key_V,Qt::ShiftModifier);
    QTest::mouseClick(top,Qt::LeftButton,Qt::ShiftModifier,xy(80,64));
    const auto before = d.revision();
    QTest::keyClick(top,Qt::Key_Right);
    QTest::keyClick(top,Qt::Key_Right);
    EXPECT_EQ(d.revision(),before+2);
    solid = BrushScene::build(d).brushes.first();
    EXPECT_EQ(solid.low,QVector3D(16,0,0));
    EXPECT_EQ(solid.high,QVector3D(112,64,64));
}
TEST(BrushSelection, MarqueeClipsSlopedOutlineWithoutSelectingItsEmptyBoundingCorner) {
    Window w;
    w.resize(1240, 800);
    w.show();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-64,-64,0}, {64,64,32}, 2, 8, "ROCK"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(.82f * std::min(top->width()/256.f, top->height()/128.f), .01f, 2.f);
    auto at = [&](int x, int y) {
        return QPoint(qRound(top->width()*.5 + x*scale), qRound(top->height()*.5 - y*scale));
    };
    auto sweep = [&](int end) {
        QTest::mousePress(top, Qt::LeftButton, {}, at(74,74));
        QTest::mouseMove(top, at(end,end));
        QTest::mouseRelease(top, Qt::LeftButton, {}, at(end,end));
    };
    sweep(59);
    EXPECT_EQ(editor->selectedEntity(), -1);
    sweep(38);
    EXPECT_EQ(editor->selectedEntity(), 0);
}
TEST(BrushSelection, MarqueeToTextureApplicationSelectsAndEditsEveryFace) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64, -16, 0}, {-32, 16, 32}, "LEFT"));
    ASSERT_TRUE(d.addBox({32, -16, 0}, {64, 16, 32}, "RIGHT"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto pos = [&](int x, int y) {
        return QPoint(qRound(top->width() * 0.5 + x * scale), qRound(top->height() * 0.5 - y * scale));
    };
    // A narrow strip crosses each solid without including a corner or its centre.
    auto* centerOnly = w.findChild<QAction*>("barCenterOnly");
    auto* group = w.findChild<QAction*>("groupBrushes");
    ASSERT_TRUE(centerOnly && group);
    QSettings previousProfile(QSettings::IniFormat, QSettings::UserScope, "GAMS", "legacy-marquee-test");
    previousProfile.setValue("editor/grid/centerOnly", true);
    editor->restoreConfiguration(previousProfile);
    ASSERT_FALSE(centerOnly->isChecked());
    for (bool centers : {false, true, false}) {
        if (centerOnly->isChecked() != centers) centerOnly->trigger();
        // Start in empty space, touch both outlines, and miss both centres.
        const QPoint from = centers ? pos(-80,12) : pos(80,12);
        const QPoint to = centers ? pos(80,5) : pos(-80,12);
        QTest::mousePress(top, Qt::LeftButton, {}, from);
        QTest::mouseMove(top, to);
        QTest::mouseRelease(top, Qt::LeftButton, {}, to);
        EXPECT_EQ(group->isEnabled(), !centers);
    }
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    auto* tools = editor->findChild<QComboBox*>("editorTool");
    tools->setCurrentText("纹理应用模式");
    auto* panel = editor->findChild<QGroupBox*>("faceMappingPanel");
    ASSERT_TRUE(panel && panel->isVisible());
    EXPECT_TRUE(panel->title().contains("12 个面"));
    EXPECT_EQ(d.revision(),rev);
    panel->findChild<QDoubleSpinBox*>("faceMapping0")->setValue(31);
    panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
    EXPECT_EQ(d.revision(),rev+1);
    for (const auto& brush : d.document().entities()[0].brushes)
        for (const auto& face : brush.faces) EXPECT_EQ(face.shift[0],31);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}
TEST(BrushSelection, GridMarqueeToggleMenuGroupDragRotateAndUngroup) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64, -16, 0}, {-32, 16, 32}, "LEFT"));
    ASSERT_TRUE(d.addBox({32, -16, 0}, {64, 16, 32}, "RIGHT"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto pos = [&](int x, int y) {
        return QPoint(qRound(top->width() * 0.5 + x * scale), qRound(top->height() * 0.5 - y * scale));
    };
    auto click = [&](int x, int y, Qt::KeyboardModifiers mods = {}) {
        QTest::mouseClick(top, Qt::LeftButton, mods, pos(x, y));
    };
    auto drag = [&](QPoint a, QPoint b) {
        QTest::mousePress(top, Qt::LeftButton, {}, a);
        QTest::mouseMove(top, b);
        QTest::mouseRelease(top, Qt::LeftButton, {}, b);
    };
    auto* group = w.findChild<QAction*>("groupBrushes");
    auto* ungroup = w.findChild<QAction*>("ungroupBrushes");
    ASSERT_TRUE(group && ungroup);
    auto* camera = editor->findChild<QWidget*>("cameraView");
    EditorCamera pose;
    pose.yaw = 45;
    pose.pitch = -25;
    pose.eye = QVector3D(0, 0, 16) - pose.forward() * 240;
    auto cameraClick = [&](float x, Qt::KeyboardModifiers mods) {
        const auto ray = QVector3D(x, 0, 16) - pose.eye;
        const auto k = camera->width() * 0.68f / QVector3D::dotProduct(ray, pose.forward());
        QPointF pixel(camera->width() * 0.5 + QVector3D::dotProduct(ray, pose.right()) * k,
                      camera->height() * 0.5 -
                          QVector3D::dotProduct(ray, QVector3D::crossProduct(pose.right(), pose.forward())) *
                              k);
        QTest::mouseClick(camera, Qt::LeftButton, mods, pixel.toPoint());
    };
    cameraClick(-48, {});
    cameraClick(48, Qt::ControlModifier);
    ASSERT_TRUE(group->isEnabled());
    click(0, 48);
    click(-48, 0);
    EXPECT_FALSE(group->isEnabled());
    click(48, 0, Qt::ControlModifier);
    EXPECT_TRUE(group->isEnabled());
    click(-48, 0, Qt::ControlModifier);
    EXPECT_FALSE(group->isEnabled());
    drag(pos(-80, 32), pos(80, -32));
    ASSERT_TRUE(group->isEnabled());
    const auto beforeStretch = d.document().originalBytes();
    auto hover = [&](QPoint pixel) {
        QMouseEvent move(QEvent::MouseMove, QPointF(pixel), QPointF(top->mapToGlobal(pixel)),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(top, &move);
    };
    click(-48, 0);
    ASSERT_TRUE(group->isEnabled());
    const QPoint corner = pos(64, 16) + QPoint(5, -5);
    hover(pos(48, 0));
    EXPECT_EQ(top->cursor().shape(), Qt::SizeAllCursor);
    hover(pos(0, 0));
    EXPECT_EQ(top->cursor().shape(), Qt::ArrowCursor);
    hover(corner);
    ASSERT_EQ(top->cursor().shape(), Qt::BitmapCursor);
    ASSERT_FALSE(top->cursor().pixmap().isNull());
    drag(corner, QPoint(top->width(), top->height()) - corner);
    const auto rotated = BrushScene::build(d);
    ASSERT_EQ(rotated.brushes.size(), 2);
    EXPECT_NEAR(rotated.brushes[0].low.x(), 32, .01);
    EXPECT_NEAR(rotated.brushes[1].low.x(), -64, .01);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), beforeStretch);
    drag(pos(-80, 32), pos(80, -32));
    const QPoint grip = pos(64, 0) + QPoint(5, 0);
    click(48, 0);
    click(-48, 0);
    hover(grip);
    ASSERT_EQ(top->cursor().shape(), Qt::BitmapCursor);
    click(48, 0);
    hover(grip);
    ASSERT_EQ(top->cursor().shape(), Qt::SizeHorCursor);
    drag(grip, grip + QPoint(qRound(64 * scale), 0));
    const auto stretched = BrushScene::build(d);
    ASSERT_EQ(stretched.brushes.size(), 2);
    EXPECT_EQ(stretched.brushes[0].low.x(), -64);
    EXPECT_EQ(stretched.brushes[0].high.x(), -16);
    EXPECT_EQ(stretched.brushes[1].low.x(), 80);
    EXPECT_EQ(stretched.brushes[1].high.x(), 128);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), beforeStretch);
    drag(pos(-80, 32), pos(80, -32));
    QTest::mouseClick(top, Qt::RightButton, {}, pos(0, 0));
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu && menu->actions().contains(group));
    auto findAction = [](QMenu* parent, const QString& name) -> QAction* {
        for (auto* action : parent->actions())
            if (action->text() == name)
                return action;
        return nullptr;
    };
    auto* align = findAction(menu, "对齐对象");
    ASSERT_TRUE(align && align->isEnabled() && align->menu());
    auto* x = findAction(align->menu(), "X 轴");
    ASSERT_TRUE(x && x->menu());
    auto* minimum = findAction(x->menu(), "最小边");
    ASSERT_TRUE(minimum);
    const auto beforeAlign = d.document().originalBytes();
    minimum->trigger();
    menu->close();
    EXPECT_EQ(BrushScene::build(d).brushes[1].low.x(), -64);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), beforeAlign);
    w.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    drag(pos(-80, 32), pos(80, -32));
    QTest::mouseClick(top, Qt::RightButton, {}, pos(0, 0));
    menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu && menu->actions().contains(group));
    menu->setActiveAction(group);
    QTest::keyClick(menu, Qt::Key_Return);
    auto scene = BrushScene::build(d);
    auto tag = scene.brushes.first().group;
    ASSERT_FALSE(tag.isNull());
    EXPECT_EQ(scene.brushes.last().group, tag);
    EXPECT_FALSE(group->isEnabled());
    ASSERT_TRUE(ungroup->isEnabled());
    click(0, 48);
    EXPECT_FALSE(ungroup->isEnabled());
    click(-48, 0);
    ASSERT_TRUE(ungroup->isEnabled());
    if (auto path = qEnvironmentVariable("GAMS_GROUP_SCREENSHOT"); !path.isEmpty())
        EXPECT_TRUE(editor->grab().save(path));
    const auto before = d.document().originalBytes();
    QTest::mouseClick(top, Qt::RightButton, {}, pos(-48, 0));
    menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu);
    align = findAction(menu, "对齐对象");
    EXPECT_TRUE(align && !align->isEnabled());
    auto* flip = findAction(menu, "翻转对象");
    ASSERT_TRUE(flip && flip->isEnabled() && flip->menu());
    x = findAction(flip->menu(), "X 轴");
    ASSERT_TRUE(x);
    x->trigger();
    menu->close();
    EXPECT_EQ(BrushScene::build(d).brushes[0].low.x(), 32);
    editor->undo(false);
    ASSERT_EQ(d.document().originalBytes(), before);
    w.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    click(-48, 0);
    const auto rev = d.revision();
    drag(pos(-48, 0), pos(-32, 32));
    ASSERT_EQ(d.revision(), rev + 1);
    scene = BrushScene::build(d);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(-48, 16, 0));
    EXPECT_EQ(scene.brushes[1].low, QVector3D(48, 16, 0));
    QTest::keyClick(top, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
    scene = BrushScene::build(d);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(0, 64, 0));
    EXPECT_EQ(scene.brushes[1].low, QVector3D(0, -32, 0));
    editor->undo(false);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), before);
    click(48, 0);
    QTest::keyClick(top, Qt::Key_U, Qt::ControlModifier);
    EXPECT_TRUE(BrushScene::build(d).brushes.first().group.isNull());
    click(0, 48);
    click(-48, 0);
    drag(pos(-48, 0), pos(-32, 0));
    EXPECT_EQ(BrushScene::build(d).brushes[1].low, QVector3D(32, -16, 0));
}
} // namespace
} // namespace gams
