#include "tests/fixtures/brush_operations.h"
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
#include <QStyleOptionSpinBox>
#include <QTabBar>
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
        auto bound = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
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
TEST(SpecialPaste, PreviewMatchesCommittedSeriesWithoutWritingTheDraft) {
    MapDraft draft(MapDocument::parse(world(true)).value());
    ASSERT_TRUE(draft.addBox({-32,-16,0},{32,16,8},"GRID"));
    auto clip = BrushClipboard::capture(draft,{{0,0}});
    ASSERT_TRUE(clip);
    const auto bytes = draft.document().originalBytes();
    const auto revision = draft.revision();
    PasteSeries options{16,{16,0,0},{5,0,0}};
    const auto preview = clip.value().previewSeries(options);
    EXPECT_EQ(draft.revision(),revision);
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    ASSERT_FALSE(preview.boundsOnly);
    ASSERT_EQ(preview.sourceEdges.size(),12);
    ASSERT_EQ(preview.edges.size(),16*12);
    ASSERT_TRUE(clip.value().pasteSeries(draft,options));
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),17);
    for (int i=0; i<16; ++i) {
        const auto corners = brushCorners(scene.brushes.at(i+1));
        for (const auto& [a,b] : preview.edges.sliced(i*12,12))
            for (auto p : {a,b})
                EXPECT_TRUE(std::any_of(corners.cbegin(),corners.cend(),[&](auto v) { return (p-v).length()<.01f; }));
    }
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    const auto& doc = draft.document();
    const auto raw = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    auto large = BrushClipboard::read(world(true).chopped(2) + (raw+"\n").repeated(8) + "}\n");
    ASSERT_TRUE(large);
    options.copies = PasteSeries::maxCopies;
    const auto simplified = large.value().previewSeries(options);
    EXPECT_TRUE(simplified.boundsOnly);
    EXPECT_EQ(simplified.edges.size(),12*options.copies);
}

TEST(SpecialPaste, PointPreviewShiftsOriginsAndRotatesFacingOnly) {
    auto clip = BrushClipboard::fromPoint("{\"classname\" \"info_target\" \"origin\" \"32 4 8\" \"angle\" \"90\"}");
    ASSERT_TRUE(clip);
    PasteSeries options{2,{0,24,0},{0,0,90}};
    const auto preview = clip.value().previewSeries(options);
    ASSERT_EQ(preview.points.size(),2);
    ASSERT_EQ(preview.edges.size(),2);
    EXPECT_EQ(preview.points[0],QVector3D(32,28,8));
    EXPECT_EQ(preview.points[1],QVector3D(32,52,8));
    EXPECT_EQ(preview.edges[0].second,QVector3D(16,28,8));
    EXPECT_EQ(preview.edges[1].second,QVector3D(32,36,8));
    options.rotatePointAngles = false;
    EXPECT_EQ(clip.value().previewSeries(options).edges[0].second,QVector3D(32,44,8));
}

TEST(SpecialPaste, NativeVulkanPreviewClearsOnEscape) {
    if (QApplication::platformName() != "windows") GTEST_SKIP() << "Requires a native Vulkan surface";
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("appearance/theme","dark");
    prefs.setValue("editor/paste/pasteOffsetY",-4.6);
    prefs.setValue("editor/paste/pasteRotationX",10.4);
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",true);
    prefs.setValue("extensions/viewRenderer","vulkan");
    Window w;
    w.resize(1240,800);
    w.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&w));
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* view = w.findChild<QWidget*>("cameraView");
    auto* action = w.findChild<QAction*>("specialPaste");
    ASSERT_TRUE(editor && studio && view && action);
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-8,-16,-16},{8,16,16},"GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    editor->setPerspectivePose({-128,0,0},0,0,73);
    QTest::qWait(150);
    ASSERT_TRUE(view->property("vulkanPresented").toBool());
    const auto bytes = draft.document().originalBytes();
    const auto revision = draft.revision();
    auto clip = BrushClipboard::capture(draft,{{0,0}});
    ASSERT_TRUE(clip);
    // Supply a private fragment instead of replacing the user's Windows clipboard.
    QMimeData mime;
    mime.setData("application/x-gams-brush-selection",clip.value().bytes());
    const auto output = qEnvironmentVariable("GAMS_SPECIAL_PASTE_SCREENSHOT");
    auto yellow = [&](const QString& name) {
        // Read only this viewport, even if a different application covers the test window.
        const auto image = view->grab().toImage();
        EXPECT_FALSE(image.isNull());
        EXPECT_TRUE(image.save(output+name));
        int pixels = 0;
        for (int y=0;y<image.height();++y)
            for (int x=0;x<image.width();++x)
                if (image.pixelColor(x,y) == QColor("#ffcc65")) ++pixels;
        return pixels;
    };
    bool visited = false;
    QTimer::singleShot(0,&w,[&] {
        auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dlg);
        const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
        visited = true;
        const auto side = w.mapToGlobal(QPoint(w.width()-dlg->width()-20,60));
        dlg->move(side);
        auto* count = dlg->findChild<QSpinBox*>("pasteCopies");
        auto* x = dlg->findChild<QDoubleSpinBox*>("pasteOffsetX");
        auto* y = dlg->findChild<QDoubleSpinBox*>("pasteOffsetY");
        auto* angle = dlg->findChild<QDoubleSpinBox*>("pasteRotationX");
        ASSERT_TRUE(count && x && y && angle);
        EXPECT_EQ(y->value(),-4.6);
        EXPECT_EQ(angle->value(),10.4);
        y->stepUp();
        EXPECT_DOUBLE_EQ(y->value(),-3.6);
        y->stepDown();
        EXPECT_DOUBLE_EQ(y->value(),-4.6);
        y->setValue(0);
        count->setValue(16);
        x->setValue(16);
        angle->setValue(5);
        QTest::qWait(100);
        if (!output.isEmpty()) EXPECT_TRUE(dlg->grab().save(output));
        QStyleOptionSpinBox spin;
        spin.initFrom(x);
        const auto clickArrow = [&](QStyle::SubControl arrow) {
            const auto button = x->style()->subControlRect(QStyle::CC_SpinBox, &spin, arrow, x);
            ASSERT_FALSE(button.isEmpty());
            QTest::mouseClick(x, Qt::LeftButton, {}, button.center());
        };
        clickArrow(QStyle::SC_SpinBoxUp);
        EXPECT_DOUBLE_EQ(x->value(),17.0);
        if (!output.isEmpty()) EXPECT_TRUE(dlg->grab().save(output+".up.png"));
        clickArrow(QStyle::SC_SpinBoxDown);
        EXPECT_DOUBLE_EQ(x->value(),16.0);
        count->setValue(3);
        y->setValue(32);
        QTest::qWait(160);
        EXPECT_TRUE(view->property("vulkanPresented").toBool());
        if (!output.isEmpty()) EXPECT_GT(yellow(".camera.png"),20);
        EXPECT_EQ(draft.revision(),revision);
        QTest::keyClick(dlg,Qt::Key_Escape);
    });
    action->setEnabled(true);
    editor->specialPaste(&mime);
    ASSERT_TRUE(visited);
    EXPECT_DOUBLE_EQ(prefs.value("editor/paste/pasteOffsetY").toDouble(),-4.6);
    EXPECT_DOUBLE_EQ(prefs.value("editor/paste/pasteRotationX").toDouble(),10.4);
    QTest::qWait(150);
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    EXPECT_TRUE(view->property("vulkanPresented").toBool());
    if (!output.isEmpty()) EXPECT_EQ(yellow(".cancel.png"),0);
}

TEST(SpecialPaste, ContextMenuDialogCancelRetryAndUndo) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses isolated clipboard";
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* grid = editor->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(grid);
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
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
    const auto overlayPixels = [&] {
        const auto image = top->grab().toImage();
        int n = 0;
        for (int y=0; y<image.height(); ++y)
            for (int x=0; x<image.width(); ++x)
                if (image.pixelColor(x,y)==QColor("#ffcc65")) ++n;
        return n;
    };
    const auto baseline = overlayPixels();
    for (bool cancel : {true, false}) {
        grid->setCurrentText(cancel ? "16" : "64");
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
            auto* pane = dlg->findChild<QWidget*>("specialPastePreview");
            auto* tabs = dlg->findChild<QTabBar*>("pasteProjection");
            auto* buttons = dlg->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(qty && x && z && buttons && pane && tabs);
            visited = true;
            EXPECT_EQ(qty->value(), 1);
            EXPECT_EQ(z->value(), 0);
            EXPECT_EQ(x->value(), grid->currentText().toDouble());
            for (auto axis : {"X","Y","Z"}) {
                auto* offset = dlg->findChild<QDoubleSpinBox*>("pasteOffset"+QString::fromLatin1(axis));
                auto* angle = dlg->findChild<QDoubleSpinBox*>("pasteRotation"+QString::fromLatin1(axis));
                ASSERT_TRUE(offset && angle);
                EXPECT_EQ(offset->decimals(),1);
                EXPECT_EQ(angle->decimals(),1);
                EXPECT_EQ(offset->singleStep(),1);
                EXPECT_EQ(angle->singleStep(),1);
                const auto original = offset->value();
                offset->setValue(16.24);
                EXPECT_DOUBLE_EQ(offset->value(),16.2);
                QTest::keyClick(offset, Qt::Key_Up);
                EXPECT_DOUBLE_EQ(offset->value(),17.2);
                QTest::keyClick(offset, Qt::Key_Down);
                EXPECT_DOUBLE_EQ(offset->value(),16.2);
                offset->setValue(original);
            }
            const auto initialView = pane->grab().toImage();
            qty->setValue(3);
            EXPECT_NE(pane->grab().toImage(),initialView);
            x->setValue(12000);
            z->setValue(22.5);
            EXPECT_EQ(z->value(),22.5);
            if (cancel) {
                x->setValue(64);
                const auto currentView = pane->grab().toImage();
                tabs->setCurrentIndex(1);
                EXPECT_NE(pane->grab().toImage(),currentView);
                const auto xy = pane->grab().toImage();
                tabs->setCurrentIndex(2);
                EXPECT_NE(pane->grab().toImage(),xy);
                tabs->setCurrentIndex(3);
                EXPECT_NE(pane->grab().toImage(),xy);
                tabs->setCurrentIndex(0);
                EXPECT_GT(overlayPixels(),baseline);
                EXPECT_EQ(d.revision(),rev);
                EXPECT_EQ(d.document().originalBytes(),initial);
                if (auto shot = qEnvironmentVariable("GAMS_SPECIAL_PASTE_SCREENSHOT"); !shot.isEmpty()) {
                    EXPECT_TRUE(dlg->grab().save(shot));
                    EXPECT_TRUE(top->grab().save(shot+".grid.png"));
                    qty->setValue(16);
                    x->setValue(16);
                    z->setValue(0);
                    dlg->findChild<QDoubleSpinBox*>("pasteRotationX")->setValue(5);
                    EXPECT_TRUE(dlg->grab().save(shot+".16.png"));
                }
                const auto beforeDrag = pane->grab().toImage();
                const auto center = pane->rect().center();
                QTest::mousePress(pane,Qt::LeftButton,{},center);
                QTest::mouseMove(pane,center+QPoint(50,24));
                QTest::mouseRelease(pane,Qt::LeftButton,{},center+QPoint(50,24));
                EXPECT_NE(pane->grab().toImage(),beforeDrag);
                buttons->button(QDialogButtonBox::Cancel)->click();
                return;
            }
            buttons->button(QDialogButtonBox::Ok)->click();
            EXPECT_TRUE(dlg->isVisible());
            EXPECT_EQ(d.revision(), rev);
            EXPECT_TRUE(dlg->findChild<QLabel*>("specialPasteError")->isVisible());
            x->setValue(64);
            EXPECT_FALSE(dlg->findChild<QLabel*>("specialPasteError")->isVisible());
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        menu->setActiveAction(action);
        QTest::keyClick(menu, Qt::Key_Return);
        ASSERT_TRUE(visited);
        EXPECT_EQ(overlayPixels(),baseline);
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
        QTest::keyClick(dlg, Qt::Key_Escape);
    });
    action->trigger();
    EXPECT_EQ(overlayPixels(),baseline);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), initial);
}
} // namespace
} // namespace gams
