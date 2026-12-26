#include "apps/desktop/walk_entities.h"
#include "apps/desktop/brush_stamp.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QClipboard>
#include <QMimeData>
#include <QMenu>
#include <QSignalSpy>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
MapDocument world(bool valve) {
    return MapDocument::parse(valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                                    : "{\n\"classname\" \"worldspawn\"\n}\n")
        .value();
}
QVector3D turned(QVector3D p, QVector3D center, int h, int v) {
    p -= center;
    const auto prior = p[h];
    p[h] = p[v];
    p[v] = -prior;
    return center + p;
}
void sameUV(const BrushSurface& a, const BrushSurface& b, QVector3D p, QVector3D q) {
    EXPECT_NEAR(QVector3D::dotProduct(p, a.u) + a.shift.x(), QVector3D::dotProduct(q, b.u) + b.shift.x(),
                0.001);
    EXPECT_NEAR(QVector3D::dotProduct(p, a.v) + a.shift.y(), QVector3D::dotProduct(q, b.v) + b.shift.y(),
                0.001);
}
TEST(BrushStamp, SlopedBrushQuarterTurnsKeepShapeTextureOwnerAndUndo) {
    for (bool valve : {false, true}) {
        MapDraft seed(world(valve));
        ASSERT_TRUE(seed.addBox({16, 0, 0}, {112, 64, 32}, "GRID"));
        auto box = BrushScene::build(seed).brushes.first();
        auto ramp = BrushReshape::cut(seed, box, {16, 0, 0}, {112, 0, 32}, {0, -64, 0}, ClipSide::Arrow);
        ASSERT_TRUE(ramp);
        ASSERT_TRUE(ramp.value().commit(seed));
        auto original = seed.document().originalBytes().replace(" 0 1 1\n", " 29 0.5 -2\n");
        MapDraft d(MapDocument::parse(original).value());
        for (auto axes : {std::pair{0, 1}, {0, 2}, {1, 2}}) {
            auto before = BrushScene::build(d).brushes.first();
            auto center = (before.low + before.high) / 2;
            auto r = BrushStamp::turn(d, before, axes.first, axes.second, true);
            ASSERT_TRUE(r) << r.error().message.toStdString();
            ASSERT_TRUE(r.value().commit(d));
            EXPECT_FALSE(r.value().commit(d));
            auto after = BrushScene::build(d).brushes.first();
            const auto corners = brushCorners(after);
            ASSERT_EQ(before.faces.size(), after.faces.size());
            for (int i = 0; i < before.faces.size(); ++i) {
                for (auto p : before.faces[i].vertices) {
                    auto q = turned(p, center, axes.first, axes.second);
                    EXPECT_TRUE(std::any_of(corners.begin(), corners.end(),
                                            [&](auto v) { return (v - q).length() < 0.01f; }));
                    sameUV(before.faces[i], after.faces[i], p, q);
                }
            }
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), original);
            ASSERT_TRUE(d.redo());
            ASSERT_TRUE(d.undo());
        }
    }
}
TEST(BrushStamp, WalkUpTheRotatedCopyInItsNewDirection) {
    MapDraft draft(world(true));
    ASSERT_TRUE(draft.addBox({-96, -48, 0}, {96, 48, 64}, "GRID"));
    auto box = BrushScene::build(draft).brushes.first();
    auto cut = BrushReshape::cut(draft, box, {-96, 0, 0}, {96, 0, 64}, {0, -96, 0}, ClipSide::Arrow);
    ASSERT_TRUE(cut);
    ASSERT_TRUE(cut.value().commit(draft));
    auto stamp = BrushStamp::capture(draft, BrushScene::build(draft).brushes.first());
    ASSERT_TRUE(stamp);
    auto copy = stamp.value().place(draft, 0, {0, 192, 0});
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy.value().commit(draft));
    auto turn = BrushStamp::turn(draft, BrushScene::build(draft).brushes.last(), 0, 1, true);
    ASSERT_TRUE(turn);
    ASSERT_TRUE(turn.value().commit(draft));
    const auto scene = BrushScene::build(draft);
    QVector3D eye(0, 264, 0);
    auto start = scene.standingOrigin(scene.brushes.last(), eye);
    ASSERT_TRUE(start);
    eye.setZ(*start + 0.02f);
    WalkerState state;
    QVector3D velocity;
    for (int i = 0; i < 80 && eye.y() > 120; ++i)
        movePlayer({scene}, state, eye, velocity, {0, -1, 0}, false, 0.01f);
    EXPECT_LT(eye.y(), 125);
    EXPECT_GT(eye.z(), *start + 40);
    EXPECT_FALSE(scene.blocksCamera(eye));
}
TEST(BrushStamp, ClipboardRoundTripAcrossFormatsAndRejectedInputs) {
    for (bool valve : {false, true}) {
        MapDraft source(world(valve)), destination(world(!valve));
        ASSERT_TRUE(source.addBox({-16, 32, -8}, {96, 48, 72}, "BRICK"));
        auto solid = BrushScene::build(source).brushes.first();
        auto stamp = BrushStamp::capture(source, solid);
        ASSERT_TRUE(stamp);
        auto retained = BrushStamp::read(stamp.value().bytes());
        ASSERT_TRUE(retained);
        auto delta = QVector3D(64, -80, 48);
        auto placed = retained.value().place(destination, 0, delta);
        ASSERT_TRUE(placed) << placed.error().message.toStdString();
        ASSERT_TRUE(placed.value().commit(destination));
        auto scene = BrushScene::build(destination);
        ASSERT_EQ(scene.brushes.size(), 1);
        auto pasted = scene.brushes.first();
        EXPECT_EQ(pasted.low, solid.low + delta);
        EXPECT_EQ(pasted.high, solid.high + delta);
        for (int i = 0; i < solid.faces.size(); ++i) {
            EXPECT_EQ(destination.document().entities()[0].brushes[0].faces[i].projection,
                      valve ? MapProjection::Classic : MapProjection::Valve220);
            for (auto p : solid.faces[i].vertices)
                sameUV(solid.faces[i], pasted.faces[i], p, p + delta);
        }
        EXPECT_FALSE(retained.value().place(destination, 0, {40000, 0, 0}));
        EXPECT_FALSE(retained.value().place(destination, -1, {}));
        EXPECT_FALSE(BrushStamp::read(stamp.value().bytes() + "\n\"classname\" \"worldspawn\""));
        EXPECT_FALSE(BrushStamp::read(stamp.value().bytes() + stamp.value().bytes()));
        ASSERT_TRUE(destination.undo());
        EXPECT_EQ(destination.document().originalBytes(), world(!valve).originalBytes());
    }
}
TEST(BrushStamp, LinkedBrushStaysInOwnerAndClassicRejectsUnrepresentableShear) {
    MapDraft base(world(true));
    ASSERT_TRUE(base.addBox({0, 0, 0}, {32, 48, 64}, "GRID"));
    auto stamp = BrushStamp::capture(base, BrushScene::build(base).brushes.first()).value();
    auto raw = stamp.bytes().replace("[ 0 -1 0 0 ]", "[ 0.25 -1 0 3 ]");
    auto parsed =
        MapDocument::parse(world(true).originalBytes() +
                           "{\n\"classname\" \"func_wall\"\n\"targetname\" \"wall\"\n" + raw + "\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft target(parsed.value());
    auto sheared = BrushStamp::read(raw);
    ASSERT_TRUE(sheared);
    auto clone = sheared.value().place(target, 1, {32, 0, 0});
    ASSERT_TRUE(clone);
    ASSERT_TRUE(clone.value().commit(target));
    EXPECT_EQ(target.document().entities()[1].brushes.size(), 2);
    EXPECT_EQ(target.firstValue(1, "targetname"), "wall");
    EXPECT_TRUE(target.document().entities()[0].brushes.isEmpty());
    MapDraft classic(world(false));
    EXPECT_FALSE(sheared.value().place(classic, 0, {}));
    EXPECT_EQ(classic.revision(), 0);
}
TEST(SelectionMenu, PointCopyPreservesRawFieldsAndRejectsInvalidGeometry) {
    const QByteArray raw = "{\r\n\"classname\" \"light\" // lamp\r\n\"origin\" \"8 16 24\"\r\n"
                           "\"custom\" \"one\"\r\n\"custom\" \"two\"\r\n}";
    auto stamp = PointStamp::read(raw);
    ASSERT_TRUE(stamp);
    MapDraft d(world(true));
    const auto original = d.document().originalBytes();
    auto id = d.pastePoint(stamp.value(), {16, 32, 48});
    ASSERT_TRUE(id);
    const auto& point = d.document().entities().last();
    auto expected = raw;
    expected.replace("8 16 24", "16 32 48");
    EXPECT_EQ(d.document().view(point.span), expected);
    EXPECT_FALSE(d.pastePoint(stamp.value(), {80000, 0, 0}));
    EXPECT_EQ(d.revision(), 1);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), original);
    ASSERT_TRUE(d.redo());
    EXPECT_EQ(d.firstValue(id.value(), "origin"), "16 32 48");
    EXPECT_FALSE(PointStamp::read(QByteArray(raw).replace("light", "worldspawn")));
    EXPECT_FALSE(PointStamp::read(QByteArray(raw).replace("8 16 24", "nan 0 0")));
    EXPECT_FALSE(PointStamp::read(raw + raw));
}
QMenu* openContext(QWidget* view) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    QTest::mouseClick(view, Qt::RightButton, {}, view->rect().center());
    QApplication::processEvents();
    return qobject_cast<QMenu*>(QApplication::activePopupWidget());
}
QAction* menuItem(QMenu* menu, QString text) {
    for (auto* a : menu->actions())
        if (a->text().startsWith(text))
            return a;
    return nullptr;
}
void clickMenuItem(QMenu* menu, QAction* action) {
    QApplication::processEvents();
    const auto title = action->text().toStdString();
    QSignalSpy fired(action, &QAction::triggered);
    const auto target = menu->actionGeometry(action).center();
    // Move into the popup as a pointer would after releasing the right button.
    for (int step = 1; step <= 10; ++step)
        QTest::mouseMove(menu->windowHandle(), QPoint(5, 5) + (target - QPoint(5, 5)) * step / 10);
    QTest::mouseClick(menu, Qt::LeftButton, {}, target);
    QApplication::processEvents();
    EXPECT_EQ(fired.count(), 1) << title;
}
TEST(SelectionMenu, FourViewsOfferBrushCommandsAndRightDragKeepsCameraControl) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48,-32,0}, {48,32,32}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    auto rev = d.revision();
    auto* menu = openContext(top);
    ASSERT_NE(menu, nullptr);
    if (auto shot = qEnvironmentVariable("GAMS_CONTEXT_MENU_SCREENSHOT"); !shot.isEmpty())
        EXPECT_TRUE(menu->grab().save(shot));
    auto* duplicate = menuItem(menu, "向右复制一格");
    ASSERT_TRUE(duplicate && duplicate->isEnabled());
    clickMenuItem(menu, duplicate);
    ASSERT_EQ(d.revision(), rev + 1);
    ASSERT_EQ(BrushScene::build(d).brushes.size(), 2);
    editor->undo(false);
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    rev = d.revision();
    for (auto name : {"topView", "frontView", "sideView", "cameraView"}) {
        menu = openContext(editor->findChild<QWidget*>(name));
        ASSERT_NE(menu, nullptr) << name;
        ASSERT_NE(menuItem(menu, "旋转固体"), nullptr);
        ASSERT_NE(menuItem(menu, "剪切"), nullptr);
        EXPECT_TRUE(menuItem(menu, "剪切")->isEnabled());
        EXPECT_NE(menuItem(menu, "制作空心房间"), nullptr);
        menu->close();
    }
    const auto here = camera->rect().center();
    QTest::mousePress(camera, Qt::RightButton, {}, here);
    QTest::mouseMove(camera, here + QPoint(48, 10));
    QTest::mouseMove(camera, here);
    QTest::mouseRelease(camera, Qt::RightButton, {}, here);
    QApplication::processEvents();
    EXPECT_EQ(QApplication::activePopupWidget(), nullptr);
    EXPECT_EQ(d.revision(), rev);
    menu = openContext(top);
    ASSERT_TRUE(menu);
    auto* bind = menuItem(menu, "绑定到实体");
    ASSERT_TRUE(bind && bind->menu());
    auto* wall = menuItem(bind->menu(), "func_wall");
    ASSERT_TRUE(wall);
    wall->trigger();
    EXPECT_EQ(d.firstValue(editor->selectedEntity(), "classname"), "func_wall");
    menu = openContext(top);
    ASSERT_TRUE(menu);
    auto* detach = menuItem(menu, "分离实体");
    ASSERT_TRUE(detach);
    EXPECT_FALSE(menuItem(menu, "剪切")->isEnabled());
    detach->trigger();
    EXPECT_EQ(d.firstValue(editor->selectedEntity(), "classname"), "worldspawn");
    editor->preview();
    EXPECT_EQ(openContext(camera), nullptr);
    editor->stopPreview();
}
TEST(BrushOwnership, ContextMenuBindsSelectionAndDetachesItWithOneUndo) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-64, -16, 0}, {-32, 16, 32}, "LEFT"));
    ASSERT_TRUE(draft.addBox({32, -16, 0}, {64, 16, 32}, "RIGHT"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto selectPair = [&] {
        w.activateWindow();
        top->setFocus();
        QApplication::processEvents();
        auto center = top->rect().center();
        QTest::mouseClick(top, Qt::LeftButton, {}, center - QPoint(qRound(48 * scale), 0));
        QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, center + QPoint(qRound(48 * scale), 0));
    };
    const auto before = draft.document().originalBytes();
    for (const QString& type : {QString("func_wall"), QString("func_door")}) {
        selectPair();
        auto* menu = openContext(top);
        ASSERT_TRUE(menu);
        auto* bind = menuItem(menu, "绑定到实体");
        ASSERT_TRUE(bind && bind->menu());
        auto* choice = menuItem(bind->menu(), type);
        ASSERT_TRUE(choice);
        const auto rev = draft.revision();
        choice->trigger();
        ASSERT_EQ(draft.revision(), rev + 1);
        const int owner = editor->selectedEntity();
        EXPECT_EQ(draft.firstValue(owner, "classname"), type);
        ASSERT_EQ(draft.document().entities().size(), 2);
        ASSERT_EQ(draft.document().entities().last().brushes.size(), 2);
        const auto bound = draft.document().originalBytes();
        menu = openContext(top);
        ASSERT_TRUE(menu);
        auto* detach = menuItem(menu, "分离实体");
        ASSERT_TRUE(detach && detach->isEnabled());
        EXPECT_NE(menuItem(menu, "所属实体属性"), nullptr);
        if (type == "func_wall") {
            menu->setActiveAction(detach);
            QTest::keyClick(menu, Qt::Key_Return);
        } else {
            menu->close();
            w.activateWindow();
            top->setFocus();
            QApplication::processEvents();
            QTest::keyClick(top, Qt::Key_W, Qt::ControlModifier);
        }
        EXPECT_EQ(draft.revision(), rev + 2);
        EXPECT_EQ(editor->selectedEntity(), 0);
        ASSERT_EQ(draft.document().entities().size(), 1);
        EXPECT_EQ(draft.document().entities().first().brushes.size(), 2);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(), bound);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(), before);
    }
    selectPair();
    QTest::keyClick(top, Qt::Key_T, Qt::ControlModifier);
    ASSERT_EQ(draft.firstValue(editor->selectedEntity(), "classname"), "func_door");
    ASSERT_EQ(draft.document().entities().last().brushes.size(), 2);
    auto* menu = openContext(top);
    ASSERT_TRUE(menu);
    auto* properties = menuItem(menu, "所属实体属性");
    ASSERT_TRUE(properties);
    bool opened = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto* dialog = editor->findChild<QDialog*>("objectProperties")) {
            opened = dialog->objectName() == "objectProperties";
            EXPECT_EQ(dialog->findChild<QComboBox*>("objectClass")->currentText(), "func_door");
            dialog->reject();
        }
    });
    menu->setActiveAction(properties);
    QTest::keyClick(menu, Qt::Key_Return);
    QApplication::processEvents();
    EXPECT_TRUE(opened);
    EXPECT_EQ(w.centralWidget(), editor);
}
TEST(SelectionMenu, CutAndPastePointFromMenuThenOpenItsProperties) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses the isolated offscreen clipboard";
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    auto id = d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 24"},{"_light","255 200 100 250"}});
    ASSERT_TRUE(id);
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto center = top->rect().center();
    auto* menu = openContext(top);
    ASSERT_TRUE(menu);
    ASSERT_EQ(editor->selectedEntity(), id.value());
    EXPECT_EQ(menuItem(menu, "旋转固体"), nullptr);
    auto* cut = menuItem(menu, "剪切");
    ASSERT_TRUE(cut && cut->isEnabled());
    clickMenuItem(menu, cut);
    ASSERT_EQ(d.rowOfEntity(id.value()), -1) << "popup still open: " << (QApplication::activePopupWidget() != nullptr);
    ASSERT_NE(QApplication::clipboard()->mimeData(), nullptr);
    ASSERT_TRUE(QApplication::clipboard()->mimeData()->hasFormat("application/x-gams-map-point"));
    auto rev = d.revision();
    menu = openContext(top);
    ASSERT_TRUE(menu);
    auto* paste = menuItem(menu, "粘贴");
    ASSERT_TRUE(paste && paste->isEnabled());
    clickMenuItem(menu, paste);
    const auto target = center + QPoint(40, 0);
    QTest::mouseMove(top, target);
    EXPECT_EQ(d.revision(), rev);
    EXPECT_EQ(openContext(top), nullptr);
    QTest::mouseClick(top, Qt::LeftButton, {}, target);
    ASSERT_EQ(d.revision(), rev + 1);
    int placed = editor->selectedEntity();
    EXPECT_EQ(d.firstValue(placed, "_light"), "255 200 100 250");
    auto origin = d.firstValue(placed, "origin").split(' ');
    ASSERT_EQ(origin.size(), 3);
    EXPECT_GT(origin[0].toDouble(), 0);
    EXPECT_EQ(origin[2], "24");
    menu = openContext(top);
    ASSERT_TRUE(menu);
    auto* props = menuItem(menu, "对象属性");
    ASSERT_TRUE(props);
    bool opened = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto* dialog = editor->findChild<QDialog*>("objectProperties")) {
            opened = dialog->objectName() == "objectProperties";
            EXPECT_EQ(dialog->findChild<QComboBox*>("objectClass")->currentText(), "light");
            dialog->reject();
        }
    });
    menu->setActiveAction(props);
    QTest::keyClick(menu, Qt::Key_Return);
    QApplication::processEvents();
    EXPECT_TRUE(opened);
    EXPECT_EQ(w.centralWidget(), editor);
    editor->undo(false);
    EXPECT_EQ(d.rowOfEntity(placed), -1);
    editor->undo(false);
    EXPECT_GE(d.rowOfEntity(id.value()), 0);
}
TEST(BrushStamp, GridCommandsPasteCancelDuplicateRotateAndRespectTextFocus) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses the isolated offscreen clipboard";
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48, -32, 0}, {48, 32, 32}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* front = editor->findChild<QWidget*>("frontView");
    auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    QPoint target(qRound(top->width() / 2. + 64 * scale), qRound(top->height() / 2. + 48 * scale));
    const QSize viewSize = top->size();
    auto viewRects = [&] {
        QList<QRect> rects;
        for (const auto* name : {"cameraView", "topView", "frontView", "sideView"}) {
            auto* pane = editor->findChild<QWidget*>(name);
            if (pane) rects.append(QRect(pane->mapTo(editor, QPoint()), pane->size()));
        }
        return rects;
    };
    const auto originalViews = viewRects();
    ASSERT_EQ(originalViews.size(), 4);
    auto checkViews = [&](const char* step) {
        SCOPED_TRACE(step);
        QApplication::processEvents();
        EXPECT_EQ(viewRects(), originalViews);
    };
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    checkViews("select");
    QTest::keyClick(top, Qt::Key_C, Qt::ControlModifier);
    checkViews("copy");
    ASSERT_TRUE(QApplication::clipboard()->mimeData()->hasFormat("application/x-gams-map-brush"));
    auto before = d.revision();
    QTest::keyClick(top, Qt::Key_V, Qt::ControlModifier);
    QTest::mouseMove(top, target);
    checkViews("preview");
    EXPECT_EQ(d.revision(), before);
    QTest::keyClick(top, Qt::Key_Escape);
    checkViews("cancel");
    EXPECT_EQ(d.revision(), before);
    QTest::keyClick(top, Qt::Key_V, Qt::ControlModifier);
    checkViews("paste again");
    EXPECT_EQ(top->size(), viewSize);
    QTest::mouseClick(top, Qt::LeftButton, {}, target);
    checkViews("place");
    ASSERT_EQ(d.revision(), before + 1);
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 2);
    EXPECT_EQ(scene.brushes[1].low, scene.brushes[0].low + QVector3D(64, -48, 0));
    QTest::keyClick(top, Qt::Key_D, Qt::ControlModifier);
    scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 3);
    EXPECT_EQ(scene.brushes[2].low, scene.brushes[1].low + QVector3D(16, 0, 0));
    front->setFocus();
    QTest::keyClick(front, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
    auto turned = BrushScene::build(d).brushes.last();
    EXPECT_EQ(turned.high - turned.low, QVector3D(32, 64, 96));
    QTest::keyClick(front, Qt::Key_R, Qt::ControlModifier);
    EXPECT_EQ(BrushScene::build(d).brushes.last().low, scene.brushes[2].low);
    auto* text = editor->findChild<QLineEdit*>("activeMaterial");
    ASSERT_TRUE(text && text->isVisible());
    text->setFocus();
    text->selectAll();
    QTest::keyClick(text, Qt::Key_C, Qt::ControlModifier);
    EXPECT_FALSE(QApplication::clipboard()->mimeData()->hasFormat("application/x-gams-map-brush"));
    EXPECT_EQ(QApplication::clipboard()->text(), "GRID");
    EXPECT_EQ(d.revision(), before + 4);
}
} // namespace
} // namespace gams
