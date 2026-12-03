#include "apps/desktop/brush_clipboard.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QMenu>
#include <QMimeData>
#include <QQuaternion>
#include <QScopeGuard>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
QByteArray world(bool valve) {
    return valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                 : "{\n\"classname\" \"worldspawn\"\n}\n";
}
TEST(SpecialPaste, DeferredCutIsAtomicAndHonorsMissingAngles) {
    MapDraft d(MapDocument::parse(world(true)).value());
    auto id = d.createPoint(0, {{"classname","info_target"},{"origin","0 0 0"}});
    ASSERT_TRUE(id);
    auto point = BrushClipboard::fromPoint("{\"classname\" \"info_target\" \"origin\" \"0 0 0\"}");
    ASSERT_TRUE(point);
    const auto bytes = d.document().originalBytes();
    const auto rev = d.revision();
    PasteSeries options{0,{16,0,0},{0,0,30}};
    EXPECT_FALSE(point.value().pasteCut(d,options,{},id.value()));
    EXPECT_EQ(d.revision(),rev);
    EXPECT_EQ(d.document().originalBytes(),bytes);
    options.copies = 1;
    options.preserveMissingAngles = true;
    auto moved = point.value().pasteCut(d, options, {}, id.value());
    ASSERT_TRUE(moved);
    EXPECT_EQ(d.revision(), rev + 1);
    EXPECT_EQ(d.document().entities().size(), 2);
    EXPECT_EQ(d.firstValue(moved.value().lastPoint,"origin"),"16 0 0");
    EXPECT_TRUE(d.firstValue(moved.value().lastPoint,"angles").isEmpty());
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), bytes);
}
TEST(SpecialPaste, CutKeepsOriginalNameAndRelinksAdditionalCopies) {
    MapDraft d(MapDocument::parse(world(true)).value());
    auto id = d.createPoint(0, {{"classname","info_target"},{"targetname","door"},{"origin","0 0 0"}});
    ASSERT_TRUE(id);
    auto relay = d.createPoint(d.revision(), {{"classname","trigger_relay"},{"target","door"}});
    ASSERT_TRUE(relay);
    auto clip = BrushClipboard::fromPoint("{\"classname\" \"info_target\" \"targetname\" \"door\" \"origin\" \"0 0 0\"}");
    ASSERT_TRUE(clip);
    PasteSeries options{2,{16,0,0},{}};
    options.relinkClones = true;
    ASSERT_TRUE(clip.value().pasteCut(d,options,{},id.value()));
    EXPECT_EQ(d.firstValue(d.entityIdAt(2),"targetname"),d.firstValue(relay.value(),"target"));
    EXPECT_EQ(d.firstValue(d.entityIdAt(3),"targetname"),"door_copy1");
}
TEST(SpecialPaste, CompoundStepsPreserveGroupPivotOwnerAndSingleHistoryEntry) {
    for (bool valve : {false, true}) {
        MapDraft d(MapDocument::parse(world(valve)).value());
        ASSERT_TRUE(d.addBox({-64, 0, 0}, {-32, 16, 32}, "LEFT"));
        ASSERT_TRUE(d.addBox({16, 0, 0}, {64, 16, 32}, "RIGHT"));
        auto bound = d.convertBrush(0, 1, "func_wall");
        ASSERT_TRUE(bound);
        BrushKeys original{{0, 0}, bound.value()};
        auto tag = QUuid::createUuid();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), original, tag));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, bound.value().first, 0, "origin", "48 8 16"}}));
        auto scene = BrushScene::build(d);
        auto clip = BrushClipboard::capture(d, original);
        ASSERT_TRUE(clip);
        auto raw = d.document().originalBytes();
        auto revision = d.revision();
        PasteSeries settings{3, {-16, 32.5, 24}, {-12.5, 20, 35}};
        auto pasted = clip.value().pasteSeries(d, settings);
        ASSERT_TRUE(pasted) << pasted.error().message.toStdString();
        EXPECT_EQ(pasted.value().brushes.size(), 6);
        EXPECT_EQ(d.revision(), revision + 1);
        auto edited = BrushScene::build(d);
        QSet<QUuid> groups{tag};
        auto step = QQuaternion::fromAxisAndAngle(0, 0, 1, 35) * QQuaternion::fromAxisAndAngle(0, 1, 0, 20) *
                    QQuaternion::fromAxisAndAngle(1, 0, 0, -12.5f);
        QQuaternion rotation;
        const QVector3D center(0, 8, 16);
        for (int k = 1; k <= 3; ++k) {
            rotation = step * rotation;
            const auto owner = d.entityIdAt(1 + k);
            QUuid group;
            const auto moved = [&](QVector3D p) {
                return center + rotation.rotatedVector(p - center) + k * settings.offset;
            };
            for (const auto& b : edited.brushes) {
                if (!((b.entity == 0 && b.index == k) || b.entity == owner))
                    continue;
                ASSERT_TRUE(pasted.value().brushes.contains({b.entity, b.index}));
                ASSERT_FALSE(b.group.isNull());
                if (group.isNull())
                    group = b.group;
                EXPECT_EQ(b.group, group);
                const auto& before = scene.brushes[b.entity == 0 ? 0 : 1];
                for (int f = 0; f < before.faces.size(); ++f) {
                    const auto& src = before.faces[f];
                    const auto& dst = b.faces[f];
                    for (auto p : src.vertices) {
                        const auto q = moved(p);
                        EXPECT_TRUE(std::any_of(dst.vertices.begin(), dst.vertices.end(),
                                                [&](auto v) { return (v - q).length() < 0.03; }));
                        if (valve) {
                            EXPECT_NEAR(QVector3D::dotProduct(q, dst.u) + dst.shift.x(),
                                        QVector3D::dotProduct(p, src.u) + src.shift.x(), 0.002);
                            EXPECT_NEAR(QVector3D::dotProduct(q, dst.v) + dst.shift.y(),
                                        QVector3D::dotProduct(p, src.v) + src.shift.y(), 0.002);
                        }
                    }
                }
            }
            EXPECT_FALSE(groups.contains(group));
            groups.insert(group);
            auto fields = d.firstValue(owner, "origin").split(' ');
            ASSERT_EQ(fields.size(), 3);
            EXPECT_LT(
                (QVector3D(fields[0].toFloat(), fields[1].toFloat(), fields[2].toFloat()) - moved({48, 8, 16}))
                    .length(),
                0.002);
        }
        auto after = d.document().originalBytes();
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), raw);
        ASSERT_TRUE(d.redo());
        EXPECT_EQ(d.document().originalBytes(), after);
        revision = d.revision();
        auto invalid = clip.value().pasteSeries(d, {3, {12000, 0, 0}, {}});
        ASSERT_FALSE(invalid);
        EXPECT_TRUE(invalid.error().message.contains("3"));
        EXPECT_EQ(d.document().originalBytes(), after);
        EXPECT_EQ(d.revision(), revision);
    }
}
TEST(SpecialPaste, ClassicDiagonalBoxKeepsFaceUVAtWorldOffset) {
    MapDraft d(MapDocument::parse(world(false)).value());
    ASSERT_TRUE(d.addBox({92, -40, 8}, {124, -24, 40}, "GRID"));
    auto src = BrushScene::build(d).brushes.first();
    auto clip = BrushClipboard::capture(d, {{0, 0}});
    ASSERT_TRUE(clip);
    auto result = clip.value().pasteSeries(d, {4, {-32, 64, 8}, {0, 0, 45}});
    ASSERT_TRUE(result);
    auto scene = BrushScene::build(d);
    auto pivot = (src.low + src.high) / 2;
    for (int copy = 1; copy <= 4; ++copy) {
        auto turn = QQuaternion::fromAxisAndAngle(0, 0, 1, 45 * copy);
        for (int f = 0; f < src.faces.size(); ++f) {
            auto& a = src.faces[f];
            auto& b = scene.brushes[copy].faces[f];
            for (auto p : a.vertices) {
                auto q = pivot + turn.rotatedVector(p - pivot) + QVector3D(-32, 64, 8) * copy;
                EXPECT_NEAR(QVector3D::dotProduct(q, b.u) + b.shift.x(),
                            QVector3D::dotProduct(p, a.u) + a.shift.x(), 0.005);
                EXPECT_NEAR(QVector3D::dotProduct(q, b.v) + b.shift.y(),
                            QVector3D::dotProduct(p, a.v) + a.shift.y(), 0.005);
            }
        }
    }
}
TEST(SpecialPaste, PointCopiesRotateFacingAndRestoreOriginalBytes) {
    MapDraft d(MapDocument::parse(world(true)).value());
    auto clip = BrushClipboard::fromPoint(
        "{\n\"classname\" \"info_target\"\n\"origin\" \"10 20 30\"\n\"angle\" \"45\" // keep\n}");
    ASSERT_TRUE(clip);
    auto result = clip.value().pasteSeries(d, {3, {0, 0, -8}, {0, 0, 15}});
    ASSERT_TRUE(result);
    for (int i = 1; i <= 3; ++i) {
        auto id = d.entityIdAt(i);
        EXPECT_EQ(d.firstValue(id, "origin"), QString("10 20 %1").arg(30 - i * 8));
        EXPECT_NEAR(d.firstValue(id, "angle").toDouble(), 45 + 15 * i, 1e-7);
    }
    EXPECT_EQ(d.document().originalBytes().count("// keep"), 3);
    EXPECT_EQ(result.value().lastPoint, d.entityIdAt(3));
    EXPECT_EQ(d.revision(), 1);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), world(true));
}
TEST(SpecialPaste, ContextMenuDialogCancelRetryAndUndo) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses isolated clipboard";
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* editor = static_cast<MapEditor*>(tabs->currentWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-16, -8, 0}, {16, 8, 16}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    QTest::keyClick(top, Qt::Key_C, Qt::ControlModifier);
    ASSERT_TRUE(QApplication::clipboard()->mimeData()->hasFormat("application/x-gams-map-brush"));
    const auto initial = d.document().originalBytes();
    auto rev = d.revision();
    auto* action = w.findChild<QAction*>("specialPaste");
    ASSERT_TRUE(action && action->isEnabled());
    for (bool cancel : {true, false}) {
        bool visited = false;
        QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        ASSERT_TRUE(menu && menu->actions().contains(action));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dlg);
            const auto close = qScopeGuard([&] {
                if (dlg->isVisible())
                    dlg->reject();
            });
            auto* qty = dlg->findChild<QSpinBox*>("pasteCopies");
            auto* x = dlg->findChild<QDoubleSpinBox*>("pasteOffsetX");
            auto* z = dlg->findChild<QDoubleSpinBox*>("pasteRotationZ");
            auto* buttons = dlg->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(qty && x && z && buttons);
            visited = true;
            EXPECT_EQ(qty->value(), 1);
            EXPECT_EQ(z->value(), 0);
            qty->setValue(3);
            x->setValue(12000);
            z->setValue(22.5);
            if (cancel) {
                x->setValue(64);
                if (auto shot = qEnvironmentVariable("GAMS_SPECIAL_PASTE_SCREENSHOT"); !shot.isEmpty())
                    EXPECT_TRUE(dlg->grab().save(shot));
                buttons->button(QDialogButtonBox::Cancel)->click();
                return;
            }
            buttons->button(QDialogButtonBox::Ok)->click();
            EXPECT_TRUE(dlg->isVisible());
            EXPECT_EQ(d.revision(), rev);
            EXPECT_TRUE(dlg->findChild<QLabel*>("specialPasteError")->isVisible());
            x->setValue(64);
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        menu->setActiveAction(action);
        QTest::keyClick(menu, Qt::Key_Return);
        ASSERT_TRUE(visited);
        if (cancel)
            EXPECT_EQ(d.document().originalBytes(), initial);
    }
    EXPECT_EQ(d.revision(), rev + 1);
    EXPECT_EQ(BrushScene::build(d).brushes.size(), 4);
    QTimer::singleShot(0, &w, [&] {
        auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dlg);
        EXPECT_EQ(dlg->findChild<QSpinBox*>("pasteCopies")->value(), 3);
        EXPECT_EQ(dlg->findChild<QDoubleSpinBox*>("pasteOffsetX")->value(), 64);
        EXPECT_EQ(dlg->findChild<QDoubleSpinBox*>("pasteRotationZ")->value(), 22.5);
        dlg->reject();
    });
    action->trigger();
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), initial);
}
} // namespace
} // namespace gams
