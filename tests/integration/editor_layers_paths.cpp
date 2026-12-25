#include "apps/desktop/brush_selection.h"
#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/editor_layers.h"
#include "apps/desktop/editor_paths.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "core/map_core/map_copy.h"
#include <QApplication>
#include <QMenu>
#include <QTableWidget>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>
#include <gtest/gtest.h>

namespace gams {
namespace {
const QByteArray world = "\xef\xbb\xbf// author\r\n{\r\n\"classname\" \"worldspawn\"\r\n}\r\n";
QByteArray corners(int count, bool loop = false) {
    auto raw = world;
    for (int i = 1; i <= count; ++i) {
        raw += "{\n\"classname\" \"path_corner\"\n\"targetname\" \"n" + QByteArray::number(i)
            + "\"\n\"origin\" \"" + QByteArray::number(i*32) + " 0 0\"\n\"wait\" \"7\"\n";
        if (i < count || loop) raw += "\"target\" \"n" + QByteArray::number(i == count ? 1 : i+1) + "\"\n";
        raw += "}\n";
    }
    return raw;
}
bool writeSource(const QString& path, const QByteArray& raw) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(raw) == raw.size();
}
TEST(EditorPaths, CopiesLongChainPreservingFieldsAndIndependentLinks) {
    auto original = corners(12);
    original += "{ \"classname\" \"info_target\" \"targetname\" \"PATH_1\" }\n";
    MapDraft d(MapDocument::parse(original).value());
    auto copy = EditorPaths(d).edit(PathCommand::Duplicate, 6);
    ASSERT_TRUE(copy) << copy.error().message.toStdString();
    auto chain = EditorPaths(d).chain(copy.value());
    ASSERT_TRUE(chain);
    ASSERT_EQ(chain.value().nodes.size(), 12);
    EXPECT_EQ(d.firstValue(copy.value(),"targetname"), "path_2");
    for (int i = 0; i < 12; ++i) {
        const auto id = chain.value().nodes[i];
        EXPECT_GT(id, 13);
        EXPECT_EQ(d.firstValue(id, "origin"), QString("%1 0 0").arg(16 + 32*(i+1)));
        EXPECT_EQ(d.firstValue(id, "wait"), "7");
    }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), original);
    ASSERT_TRUE(d.redo());
    EXPECT_EQ(EditorPaths(d).chain(6).value().nodes.size(), 12);
}
TEST(EditorPaths, ReverseSplitAndMergeFromInteriorAreAtomic) {
    MapDraft d(MapDocument::parse(corners(5)).value());
    auto start = d.document().originalBytes();
    ASSERT_TRUE(EditorPaths(d).edit(PathCommand::Reverse,3));
    EXPECT_EQ(EditorPaths(d).chain(2).value().nodes, (QList<int>{5,4,3,2,1}));
    ASSERT_TRUE(EditorPaths(d).edit(PathCommand::Split,3));
    EditorPaths split(d);
    EXPECT_EQ(split.mergeHeads(4), QStringList{"n2"});
    EXPECT_FALSE(split.edit(PathCommand::Merge,4,"n5"));
    ASSERT_TRUE(split.edit(PathCommand::Merge,4,"n2"));
    EXPECT_FALSE(split.edit(PathCommand::Reverse,4)); // stale graph
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(EditorPaths(d).chain(4).value().nodes, (QList<int>{5,4,3}));
    ASSERT_TRUE(d.undo());
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(),start);
}
TEST(EditorPaths, HandlesRingsAndRejectsAmbiguousOrDanglingLinksWithoutChanges) {
    MapDraft ring(MapDocument::parse(corners(4,true)).value());
    ASSERT_TRUE(EditorPaths(ring).edit(PathCommand::Reverse,2));
    EXPECT_EQ(ring.firstValue(2,"target"), "n1");
    const auto copy = EditorPaths(ring).edit(PathCommand::Duplicate,2);
    ASSERT_TRUE(copy);
    EXPECT_TRUE(EditorPaths(ring).chain(copy.value()).value().loop);
    ASSERT_TRUE(EditorPaths(ring).edit(PathCommand::Split,2));
    EXPECT_EQ(EditorPaths(ring).chain(2).value().nodes, (QList<int>{1,4,3,2}));
    for (const auto& broken : {corners(4) + "{ \"classname\" \"path_corner\" \"targetname\" \"branch\" \"target\" \"n3\" }",
            corners(4) + "{ \"classname\" \"info_target\" \"targetname\" \"n2\" }",
            QByteArray(corners(4)).replace("\"target\" \"n3\"", "\"target\" \"missing\"")}) {
        MapDraft bad(MapDocument::parse(broken).value());
        EXPECT_FALSE(EditorPaths(bad).edit(PathCommand::Reverse,2));
        EXPECT_EQ(bad.revision(),0);
    }
}
TEST(EditorLayers, MultipleMembershipsSurviveMoveRenumberSaveAndUndo) {
    QTemporaryDir tmp;
    const auto source = tmp.filePath("source.map");
    ASSERT_TRUE(writeSource(source, corners(2)));
    MapDraft d(MapDocument::read(source).value(),source);
    ASSERT_TRUE(d.addBox({0,0,0},{32,32,32},"A"));
    ASSERT_TRUE(d.addBox({64,0,0},{96,32,32},"B"));
    auto old = EditorLayers::read(d), next = old;
    next.groups = {{"一楼",true},{"机关",false}};
    next.memberships = {{{0,1},{"一楼","机关"}}, {{1,-1},{"一楼"}}};
    ASSERT_TRUE(next.save(d,d.revision(),old));
    ASSERT_TRUE(BrushSelection::transform(d, BrushScene::build(d), {{0, 1}}, {16,0,0}, 0, 1, 0, false));
    ASSERT_TRUE(d.removeBrush(0,0));
    auto now = EditorLayers::read(d);
    EXPECT_TRUE(now.hidden(0,0));
    EXPECT_FALSE(now.hidden(1,-1));
    EXPECT_EQ(now.memberships.value({0,0}), (QStringList{"一楼","机关"}));
    const auto dest = tmp.filePath("copy.map");
    auto saved = PendingMapCopy::prepare(d,d.revision(),dest);
    ASSERT_TRUE(saved);
    ASSERT_TRUE(saved.value()->publish(d));
    MapDraft reopened(MapDocument::read(dest).value());
    EXPECT_EQ(EditorLayers::read(reopened).memberships,now.memberships);
    auto clear = now;
    clear.groups.remove("机关");
    clear.memberships[{0,0}].removeAll("机关");
    ASSERT_TRUE(clear.save(d,d.revision(),now));
    EXPECT_FALSE(EditorLayers::read(d).hidden(0,0));
    ASSERT_TRUE(d.undo());
    EXPECT_TRUE(EditorLayers::read(d).hidden(0,0));
    EXPECT_EQ(MapDocument::read(source).value().originalBytes(),corners(2));
}
TEST(EditorLayers, EmbeddedPngAndBmpReopenAndRenderUnderGridInChosenPlane) {
    QTemporaryDir tmp;
    const auto src = tmp.filePath("source.map"), dest = tmp.filePath("copy.map");
    ASSERT_TRUE(writeSource(src,world));
    MapDraft d(MapDocument::read(src).value(),src);
    EditorLayers next;
    QImage image(128,128,QImage::Format_RGB32);
    for (auto [plane,ext,color] : {std::tuple{1, "png", QColor(Qt::red)}, {2,"bmp", QColor(Qt::blue)}}) {
        const auto file = tmp.filePath(QString("plan.") + ext);
        image.fill(color);
        ASSERT_TRUE(image.save(file));
        const auto loaded = GridUnderlay::load(file);
        ASSERT_TRUE(loaded);
        auto u = loaded.value();
        u.anchor = {-128,128};
        u.unitsPerPixel = 2;
        u.brightness = plane == 1 ? 100 : 50;
        next.underlays[plane] = u;
        ASSERT_TRUE(QFile::remove(file));
    }
    ASSERT_TRUE(next.save(d,d.revision(),{}));
    auto saved = PendingMapCopy::prepare(d,d.revision(),dest);
    ASSERT_TRUE(saved);
    ASSERT_TRUE(saved.value()->publish(d));
    EntityStudio studio;
    MapEditor editor(studio);
    QMenu edit;
    editor.addBrushActions(&edit);
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(dest));
    auto layers = EditorLayers::read(*studio.activeDraft());
    ASSERT_EQ(layers.underlays.size(),2);
    EXPECT_EQ(layers.underlays[2].brightness,50);
    EXPECT_EQ(layers.underlays[1].anchor,QPointF(-128,128));
    EXPECT_EQ(layers.underlays[1].unitsPerPixel,2);
    editor.resize(1100,760);
    editor.show();
    QApplication::processEvents();
    auto count = [&](const char* name, bool red) {
        auto* pane = editor.findChild<QWidget*>(name);
        if (!pane) return -1;
        const auto frame = pane->grab().toImage();
        int hits = 0;
        for (int y=0;y<frame.height();++y)
            for (int x=0;x<frame.width();++x) {
                const auto c = frame.pixelColor(x,y);
                hits += red ? c.red()==255 && !c.blue() && !c.green() :
                    c.blue()>125 && c.blue()<170 && c.red()<25 && c.green()<25;
            }
        return hits;
    };
    const auto redPixels = count("topView",true);
    EXPECT_GT(redPixels,100);
    auto* top = editor.findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    const QPoint cursor = top->rect().center();
    QWheelEvent zoom(cursor,top->mapToGlobal(cursor),{},QPoint(0,-240),Qt::NoButton,Qt::NoModifier,
                     Qt::NoScrollPhase,false);
    QApplication::sendEvent(top,&zoom);
    EXPECT_LT(count("topView",true),redPixels);
    EXPECT_GT(count("frontView",false),100);
    EXPECT_EQ(count("sideView",true),0);
    auto* settings = edit.findChild<QAction*>("gridUnderlay2");
    ASSERT_TRUE(settings);
    EXPECT_EQ(settings->text(), uiText("侧视图 (XZ)…"));
    auto* yz = edit.findChild<QAction*>("gridUnderlay3");
    ASSERT_TRUE(yz);
    EXPECT_EQ(yz->text(), uiText("前视图 (YZ)…"));
    for (bool commit : {false,true}) {
        QTimer::singleShot(0,[commit] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto cancel = qScopeGuard([&] { dialog->reject(); });
            for (auto* button : dialog->findChildren<QPushButton*>()) {
                if (button->text() != "移除底图") continue;
                button->click();
                if (commit) { cancel.dismiss(); dialog->accept(); }
                return;
            }
            FAIL() << "Missing remove image button";
        });
        settings->trigger();
        EXPECT_EQ(EditorLayers::read(*studio.activeDraft()).underlays.contains(2),!commit);
    }
    editor.undo(false);
    EXPECT_TRUE(EditorLayers::read(*studio.activeDraft()).underlays.contains(2));
    EXPECT_TRUE(studio.openMap(src));
    EXPECT_EQ(count("topView",true),0);
}
TEST(EditorLayers, GroupedTerrainCanStillBeReopenedAndReshaped) {
    MapDraft d(MapDocument::parse(world).value());
    FreehandStroke stroke;
    stroke.terrain = StrokeTerrain::Mountain;
    stroke.width = 48;
    stroke.points = {{0,0},{96,32},{192,0}};
    ASSERT_TRUE(d.addFreehand(stroke,"ROCK"));
    const auto count = d.document().entities()[0].brushes.size();
    ASSERT_GT(count,1);
    EditorLayers groups;
    groups.groups.insert("山脊",true);
    for (int i=0;i<count;++i) groups.memberships[{0,i}] = {"山脊"};
    ASSERT_TRUE(groups.save(d,d.revision(),{}));
    StoredRidge ridge;
    ASSERT_TRUE(d.readRidge(0,1,ridge));
    stroke.depth += 32;
    ASSERT_TRUE(d.replaceRidge(ridge,stroke));
    const auto restored = EditorLayers::read(d);
    EXPECT_EQ(restored.memberships.size(),d.document().entities()[0].brushes.size());
    EXPECT_TRUE(d.readRidge(0,1,ridge));
}
TEST(EditorLayers, EditMenuAssignsTwoGroupsTogglesVisibilityAndEditsSelectedPath) {
    QTemporaryDir tmp;
    const auto file = tmp.filePath("tools.map");
    ASSERT_TRUE(writeSource(file,corners(3)));
    EntityStudio studio;
    MapEditor editor(studio);
    QMenu edit;
    editor.addBrushActions(&edit);
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(file));
    editor.show();
    QApplication::processEvents();
    editor.locateEntity(2,false);
    QMenu* groups = nullptr;
    for (auto* menu : edit.findChildren<QMenu*>())
        if (menu->title() == "自定义可见组") groups = menu;
    ASSERT_TRUE(groups);
    groups->aboutToShow();
    auto* manage = groups->findChild<QAction*>("manageVisibilityGroups");
    ASSERT_TRUE(manage);
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto cancel = qScopeGuard([&] { dialog->reject(); });
        auto* input = dialog->findChild<QLineEdit*>();
        auto* table = dialog->findChild<QTableWidget*>();
        QPushButton* add = nullptr;
        for (auto* b : dialog->findChildren<QPushButton*>()) if (b->text()=="添加组") add=b;
        ASSERT_TRUE(input && table && add);
        for (auto name : {"一楼","机关"}) { input->setText(name); add->click(); }
        ASSERT_EQ(table->rowCount(),2);
        cancel.dismiss();
        dialog->accept();
    });
    manage->trigger();
    const auto state = EditorLayers::read(*studio.activeDraft());
    EXPECT_EQ(state.memberships.value({2,-1}), (QStringList{"一楼","机关"}));
    groups->aboutToShow();
    QAction* toggle = nullptr;
    for (auto* a : groups->actions()) if (a->text()=="机关") toggle=a;
    ASSERT_TRUE(toggle);
    toggle->trigger();
    auto visible = editor.visibleCompileMap();
    ASSERT_TRUE(visible);
    EXPECT_EQ(visible.value().entities().size(),3);
    toggle->trigger();
    editor.locateEntity(2,false);
    auto* reverse = edit.findChild<QAction*>("reversePath");
    ASSERT_TRUE(reverse && reverse->isEnabled());
    reverse->trigger();
    EXPECT_EQ(studio.activeDraft()->firstValue(3,"target"),"n2");
    EXPECT_TRUE(edit.findChild<QAction*>("gridUnderlay3"));
}
TEST(EditorLayers, NumberedGroupLabelsPreserveStoredNamesAcrossLanguages) {
    QTemporaryDir tmp;
    const auto file = tmp.filePath("localized.map");
    ASSERT_TRUE(writeSource(file, corners(3)));
    EntityStudio studio;
    MapEditor editor(studio);
    QMenu edit;
    editor.addBrushActions(&edit);
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(file));
    editor.locateEntity(2, false);
    QMenu* groups = nullptr;
    for (auto* menu : edit.findChildren<QMenu*>())
        if (menu->title() == uiText("自定义可见组")) groups = menu;
    ASSERT_TRUE(groups);
    const auto previous = uiLanguage();
    auto restore = qScopeGuard([&] { switchUiLanguage(previous, editor); });
    for (const auto& code : QStringList{"en", "ru"}) {
        switchUiLanguage(code, editor);
        groups->aboutToShow();
        const auto label = code == "en" ? QStringLiteral("Group 1") : QStringLiteral("Группа 1");
        auto* slot = groups->actions().first()->menu();
        ASSERT_TRUE(slot && slot->actions().size() >= 2);
        EXPECT_EQ(slot->title(), label);
        if (code == "en") slot->actions().first()->trigger();
        auto* manage = groups->findChild<QAction*>("manageVisibilityGroups");
        ASSERT_TRUE(manage);
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto cancel = qScopeGuard([&] { dialog->reject(); });
            auto* table = dialog->findChild<QTableWidget*>("visibilityGroupTable");
            ASSERT_TRUE(table && table->rowCount() == 1);
            EXPECT_EQ(table->item(0,0)->text(), label);
            cancel.dismiss();
            dialog->accept();
        });
        manage->trigger();
        EXPECT_EQ(EditorLayers::read(*studio.activeDraft()).memberships.value({2,-1}), QStringList{"组 1"});
        slot->actions().at(1)->trigger();
        auto visible = editor.visibleCompileMap();
        ASSERT_TRUE(visible);
        EXPECT_EQ(visible.value().entities().size(), 2);
        groups->aboutToShow();
        groups->actions().at(4)->trigger();
    }
}
TEST(EditorLayers, NumberedGroupsRecallMixedRegionsAppendAndRestoreVisibility) {
    QTemporaryDir tmp;
    const auto file = tmp.filePath("numbered.map");
    MapDraft fixture(MapDocument::parse(world).value());
    for (double x : {-160., 160.}) {
        ASSERT_TRUE(fixture.addBox({x-72,-64,0}, {x+72,64,8}, "GRID"));
        ASSERT_TRUE(fixture.addBox({x-72,52,8}, {x+72,64,80}, "GRID"));
        ASSERT_TRUE(fixture.addBox({x-72,-64,8}, {x-60,52,80}, "GRID"));
        ASSERT_TRUE(fixture.addBox({x+60,16,8}, {x+72,52,80}, "GRID"));
        ASSERT_TRUE(fixture.createPoint(fixture.revision(), {{"classname","light"},{"origin",QString("%1 22 48").arg(x)}}));
        ASSERT_TRUE(fixture.createPoint(fixture.revision(), {{"classname","info_target"},{"origin",QString("%1 -28 24").arg(x+24)}}));
    }
    auto door = gams::fixtures::bindBrush(fixture, 0, 3, "func_door");
    ASSERT_TRUE(door);
    ASSERT_TRUE(writeSource(file, fixture.document().originalBytes()));
    EntityStudio studio;
    MapEditor editor(studio);
    QMenu edit;
    editor.addBrushActions(&edit);
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(file));
    editor.resize(1340, 850);
    editor.show();
    QApplication::processEvents();
    editor.frame();
    auto* top = editor.findChild<QWidget*>("topView");
    auto* camera = editor.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(top && camera);
    auto* modes = camera->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(5)); // Flat colors make the pieces easy to see in the demonstration.
    top->setFocus();
    auto* draft = studio.activeDraft();
    const auto initial = draft->document().originalBytes();
    const auto captureDir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    auto capture = [&](QString name) {
        if (captureDir.isEmpty()) return;
        QApplication::processEvents();
        EXPECT_TRUE(top->grab().save(QDir(captureDir).filePath(name+"-top.png")));
        EXPECT_TRUE(camera->grab().save(QDir(captureDir).filePath(name+"-camera.png")));
    };
    auto dragRoom = [&](int centerX, bool record) {
        const double scale = std::min(2., .82 * std::min(top->width()/464., top->height()/128.));
        auto pixel = [&](int x,int y) { return QPoint(qRound(top->width()*.5+x*scale), qRound(top->height()*.5-y*scale)); };
        const QPoint from = pixel(centerX-82,73), to = pixel(centerX+82,-73);
        QTest::mousePress(top, Qt::LeftButton, {}, from);
        for (int i=1; i<=6; ++i) {
            QTest::mouseMove(top, from + (to-from)*i/6);
            if (record) capture("drag"+QString::number(i));
        }
        QTest::mouseRelease(top, Qt::LeftButton, {}, to);
    };
    auto key = [&](Qt::Key n, bool store = false) {
        QTest::keyClick(top,n,store ? Qt::ControlModifier|Qt::ShiftModifier : Qt::ControlModifier);
        QApplication::processEvents();
    };
    auto countVisible = [&] {
        const auto visible = editor.visibleCompileMap();
        EXPECT_TRUE(visible);
        int brushes = 0, points = 0;
        if (visible) for (const auto& ent : visible.value().entities()) {
            brushes += int(ent.brushes.size());
            points += ent.brushes.isEmpty();
        }
        return qMakePair(brushes,points);
    };
    capture("all");
    dragRoom(-160,true);
    capture("selected");
    key(Qt::Key_1,true);
    const auto first = EditorLayers::read(*draft);
    ASSERT_EQ(first.memberships.size(),6);
    EXPECT_EQ(first.memberships.value({door.value().first,0}), QStringList{"组 1"});
    capture("stored");
    // The first slot works immediately, without a second group or clearing the selection.
    const auto storedRevision = draft->revision();
    EXPECT_EQ(countVisible(),qMakePair(8,4));
    key(Qt::Key_1);
    EXPECT_EQ(countVisible(),qMakePair(4,2));
    capture("focus1");
    key(Qt::Key_0);
    EXPECT_EQ(countVisible(),qMakePair(8,4));
    EXPECT_EQ(draft->revision(),storedRevision);
    capture("exit1");
    key(Qt::Key_Q);
    dragRoom(160,false);
    key(Qt::Key_2,true);
    capture("stored2");
    key(Qt::Key_Q);
    const auto revision = draft->revision();
    key(Qt::Key_1);
    EXPECT_EQ(countVisible(),qMakePair(4,2));
    capture("one");
    key(Qt::Key_2);
    EXPECT_EQ(countVisible(),qMakePair(4,2));
    capture("two");
    key(Qt::Key_0);
    EXPECT_EQ(countVisible(),qMakePair(8,4));
    capture("restored");
    EXPECT_EQ(draft->revision(),revision);
    editor.locateEntity(3,false);
    key(Qt::Key_1,true);
    EXPECT_TRUE(EditorLayers::read(*draft).memberships.value({3,-1}).contains("组 1"));
    key(Qt::Key_1);
    EXPECT_EQ(countVisible(),qMakePair(4,3));
    editor.undo(false);
    EXPECT_EQ(countVisible(),qMakePair(4,2));
    auto created = draft->createPoint(draft->revision(), {{"classname","info_target"},{"origin","-140 0 32"}});
    ASSERT_TRUE(created);
    studio.refreshDraft();
    editor.locateEntity(created.value(),false);
    key(Qt::Key_1,true);
    key(Qt::Key_1);
    EXPECT_EQ(countVisible(),qMakePair(4,3));
    editor.setEntityHidden(1,true);
    key(Qt::Key_2);
    key(Qt::Key_0);
    EXPECT_EQ(countVisible(),qMakePair(8,4));
    MapDraft reopened(MapDocument::parse(draft->document().originalBytes()).value());
    EXPECT_EQ(EditorLayers::read(reopened).memberships, EditorLayers::read(*draft).memberships);
    EXPECT_EQ(MapDocument::read(file).value().originalBytes(),initial);
}
TEST(EditorLayers, AssignedSlotOverridesTheWindowShortcutOnlyInAnEditingViewport) {
    Window window;
    window.resize(1240,800);
    window.show();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* top = editor->findChild<QWidget*>("topView");
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(top && studio);
    window.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    top->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return top->hasFocus(); }));
    auto* equalize = window.findChild<QAction*>("equalizeViews");
    ASSERT_TRUE(equalize);
    int equalized = 0;
    QObject::connect(equalize,&QAction::triggered,[&] { ++equalized; });
    QTest::keyClick(top,Qt::Key_4,Qt::ControlModifier);
    EXPECT_EQ(equalized,1);
    editor->locateEntity(1,false);
    QTest::keyClick(top,Qt::Key_4,Qt::ControlModifier|Qt::ShiftModifier);
    ASSERT_TRUE(EditorLayers::read(*studio->activeDraft()).groups.contains("组 4"));
    const auto rev = studio->activeDraft()->revision();
    QTest::keyClick(top,Qt::Key_4,Qt::ControlModifier);
    EXPECT_EQ(equalized,1);
    ASSERT_TRUE(editor->visibleCompileMap());
    EXPECT_EQ(editor->visibleCompileMap().value().entities().size(),2);
    editor->preview();
    ASSERT_TRUE(editor->walkingPosition());
    editor->stopPreview();
    top->setFocus();
    QTest::keyClick(top,Qt::Key_0,Qt::ControlModifier);
    EXPECT_EQ(editor->visibleCompileMap().value().entities().size(),3);
    EXPECT_EQ(studio->activeDraft()->revision(),rev);
}
} // namespace
} // namespace gams
