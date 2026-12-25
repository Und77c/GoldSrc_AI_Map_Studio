#include "tests/fixtures/brush_operations.h"
#include "core/map_core/entity_link.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QMenu>
#include <QInputDialog>
#include <QTimer>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(EntityLink, GeneratesUnusedNameAndRestoresBothFieldsWithOneUndo) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({0, 0, 0}, {16, 8, 64}, "DOOR"));
    auto door = gams::fixtures::bindBrush(d, 0, 0, "func_door");
    ASSERT_TRUE(door);
    auto button = d.createPoint(
        d.revision(), {{"classname", "trigger_relay"}, {"origin", "-48 0 8"}, {"target", "old_target"}});
    ASSERT_TRUE(button);
    ASSERT_TRUE(d.createPoint(
        d.revision(),
        {{"classname", "info_target"}, {"origin", "4 0 0"}, {"targetname", "DOOR_1"}, {"target", "door_2"}}));
    ASSERT_TRUE(
        d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "8 0 0"}, {"door_3#1", "0"}}));
    const DoorConnection link{button.value(), door.value().first};
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, link.door, 0, "targetname", ""}}));
    const auto nameId = d.pairId(link.door, 1), targetId = d.pairId(link.source, 2);
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    const auto proposed = link.plan(d, rev);
    ASSERT_TRUE(proposed);
    EXPECT_EQ(proposed.value().name, "door_4");
    ASSERT_EQ(proposed.value().changes.size(), 2);
    EXPECT_EQ(proposed.value().changes.at(0).pairId, nameId);
    EXPECT_EQ(proposed.value().changes.at(1).pairId, targetId);
    EXPECT_EQ(d.document().originalBytes(), before);
    EXPECT_EQ(d.revision(), rev);
    auto made = link.apply(d, rev);
    ASSERT_TRUE(made) << made.error().message.toStdString();
    EXPECT_EQ(made.value(), "door_4");
    EXPECT_EQ(d.firstValue(link.door, "targetname"), made.value());
    EXPECT_EQ(d.firstValue(link.source, "target"), made.value());
    EXPECT_EQ(nameId, d.pairId(link.door, 1));
    EXPECT_EQ(targetId, d.pairId(link.source, 2));
    EXPECT_EQ(d.revision(), rev + 1);
    EXPECT_FALSE(link.plan(d, rev));
    const auto unchanged = link.plan(d, d.revision());
    ASSERT_TRUE(unchanged);
    EXPECT_TRUE(unchanged.value().changes.isEmpty());
    EXPECT_FALSE(link.apply(d, rev));
    ASSERT_TRUE(link.apply(d, d.revision()));
    EXPECT_EQ(d.revision(), rev + 1);
    const auto after = d.document().originalBytes();
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
    ASSERT_TRUE(d.redo());
    EXPECT_EQ(d.document().originalBytes(), after);
}

TEST(EntityLink, ReusesNamedDoorAndRejectsAmbiguousOrIncompatibleLinks) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({0, 0, 0}, {16, 16, 32}, "BUTTON"));
    auto from = gams::fixtures::bindBrush(d, 0, 0, "func_button");
    ASSERT_TRUE(from);
    ASSERT_TRUE(d.addBox({32, 0, 0}, {64, 16, 64}, "DOOR"));
    auto to = gams::fixtures::bindBrush(d, 0, 0, "func_door");
    ASSERT_TRUE(to);
    DoorConnection link{from.value().first, to.value().first};
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, link.door, 0, "targetname", "MainDoor"}}));
    auto before = d.document().originalBytes();
    ASSERT_TRUE(link.apply(d, d.revision()));
    EXPECT_EQ(d.firstValue(link.source, "target"), "MainDoor");
    EXPECT_EQ(d.document().entities()[d.rowOfEntity(link.door)].pairs.size(), 2);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
    auto another = d.createPoint(
        d.revision(), {{"classname", "info_target"}, {"targetname", "MainDoor"}, {"origin", "0 0 64"}});
    ASSERT_TRUE(another);
    auto rev = d.revision();
    before = d.document().originalBytes();
    EXPECT_FALSE(link.apply(d, rev));
    EXPECT_FALSE((DoorConnection{link.door, link.source}.apply(d, rev)));
    EXPECT_FALSE((DoorConnection{another.value(), link.door}.apply(d, rev)));
    EXPECT_EQ(d.revision(), rev);
    EXPECT_EQ(d.document().originalBytes(), before);
    ASSERT_TRUE(d.undo());
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, link.source, 0, "target", "A"},
                                       {PairAction::Append, link.source, 0, "target", "B"}}));
    rev = d.revision();
    EXPECT_FALSE(link.apply(d, rev));
    EXPECT_EQ(d.revision(), rev);
}

void checkFourViewLink(const QString& doorClass, const QString& controller = "trigger_relay") {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64, -16, 0}, {-32, 16, 32}, "BTN"));
    auto from = gams::fixtures::bindBrush(d, 0, 0, "trigger_multiple");
    ASSERT_TRUE(from);
    ASSERT_TRUE(d.addBox({32, -16, 0}, {64, 16, 32}, "DOOR"));
    auto to = gams::fixtures::bindBrush(d, 0, 0, doorClass);
    ASSERT_TRUE(to);
    auto pointControl = d.createPoint(d.revision(), {{"classname", controller}, {"origin", "0 0 16"}});
    ASSERT_TRUE(pointControl);
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* action = w.findChild<QAction*>("connectEntities");
    ASSERT_TRUE(top && action);
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto click = [&](int x, Qt::KeyboardModifiers mods = {}) {
        QTest::mouseClick(top, Qt::LeftButton, mods, top->rect().center() + QPoint(qRound(x * scale), 0));
    };
    const auto before = d.document().originalBytes();
    click(48);
    click(-48, Qt::ControlModifier);
    EXPECT_FALSE(action->isEnabled());
    for (bool point : {false, true}) {
        w.activateWindow();
        top->setFocus();
        QApplication::processEvents();
        click(0);
        click(point ? 0 : -48);
        EXPECT_FALSE(action->isEnabled());
        click(48, point ? Qt::NoModifier : Qt::ControlModifier);
        ASSERT_TRUE(action->isEnabled());
        const auto rev = d.revision();
        if (point) {
            QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
        } else {
            QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu && menu->actions().contains(action));
            menu->setActiveAction(action);
            QTest::keyClick(menu, Qt::Key_Return);
        }
        EXPECT_EQ(d.revision(), rev + 1);
        const auto name = d.firstValue(to.value().first, "targetname");
        EXPECT_FALSE(name.isEmpty());
        EXPECT_EQ(d.firstValue(point ? pointControl.value() : from.value().first, "target"), name);
        click(0);
        EXPECT_FALSE(action->isEnabled());
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(), before);
        EXPECT_FALSE(action->isEnabled());
    }

    click(-48);
    click(0, doorClass == "func_door" ? Qt::ControlModifier : Qt::NoModifier);
    ASSERT_TRUE(action->isEnabled());
    QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu && menu->actions().contains(action));
    menu->setActiveAction(action);
    QTest::keyClick(menu, Qt::Key_Return);
    const QString generated = controller == "trigger_counter" ? "counter_1" : "relay_1";
    ASSERT_EQ(d.firstValue(pointControl.value(), "targetname"), generated);
    ASSERT_EQ(d.firstValue(from.value().first, "target"), generated);
    const auto firstLink = d.document().originalBytes();
    // The point remains selected after connecting the first leg.
    click(48);
    ASSERT_TRUE(action->isEnabled());
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    ASSERT_EQ(d.firstValue(pointControl.value(), "target"), "door_1");
    ASSERT_EQ(d.firstValue(to.value().first, "targetname"), "door_1");
    if (controller == "trigger_counter") {
        const auto wired = d.document().originalBytes();
        click(0);
        QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
        menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        ASSERT_TRUE(menu);
        auto* edit = menu->findChild<QAction*>("counterCountAction");
        ASSERT_TRUE(edit);
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            EXPECT_EQ(dialog->intValue(), 2);
            dialog->setIntValue(3);
            dialog->accept();
        });
        menu->setActiveAction(edit);
        QTest::keyClick(menu, Qt::Key_Return);
        EXPECT_EQ(d.firstValue(pointControl.value(), "count"), "3");
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(), wired);
    }
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), firstLink);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), before);
}
TEST(EntityLink, FourViewPickOrderContextMenuKeyboardAndUndo) {
    checkFourViewLink("func_door");
}
TEST(EntityLink, FourViewConnectsRotatingDoorAndUndoesBothFields) {
    checkFourViewLink("func_door_rotating");
}
TEST(EntityLink, CounterLinksAndEditsCountFromContextMenuWithUndo) {
    checkFourViewLink("func_door", "trigger_counter");
}

TEST(EntityLink, AutoSetsEntryDelayAndConnectsToDoorWithoutAnInput) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    auto point = d.createPoint(d.revision(), {{"classname", "trigger_auto"}, {"origin", "-64 0 16"}});
    ASSERT_TRUE(point);
    ASSERT_TRUE(d.addBox({32, -16, 0}, {64, 16, 32}, "DOOR"));
    auto door = gams::fixtures::bindBrush(d, 0, 0, "func_door_rotating");
    ASSERT_TRUE(door);
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto click = [&](int x) {
        w.activateWindow();
        top->setFocus();
        QApplication::processEvents();
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center() + QPoint(qRound(x * scale), 0));
    };
    const auto original = d.document().originalBytes();
    click(-64);
    QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu);
    auto* edit = menu->findChild<QAction*>("autoDelayAction");
    ASSERT_TRUE(edit);
    QTimer::singleShot(0, &w, [] {
        auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        EXPECT_EQ(dialog->textValue(), "0");
        dialog->setTextValue("2");
        dialog->accept();
    });
    menu->setActiveAction(edit);
    QTest::keyClick(menu, Qt::Key_Return);
    ASSERT_EQ(d.firstValue(point.value(), "delay"), "2");
    const auto timed = d.document().originalBytes();
    click(48);
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    const auto name = d.firstValue(door.value().first, "targetname");
    ASSERT_FALSE(name.isEmpty());
    EXPECT_EQ(d.firstValue(point.value(), "target"), name);
    EXPECT_EQ(d.firstValue(point.value(), "delay"), "2");
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), timed);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), original);
}

TEST(EntityLink, AutoDelayPreservesExistingFieldRejectsInvalidAndStaleChanges) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    auto point = d.createPoint(d.revision(), {{"classname", "trigger_auto"}, {"delay", "0.50"}});
    ASSERT_TRUE(point);
    const int id = point.value();
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    const auto field = d.pairId(id, 1);
    for (const auto* invalid : {"", "-1", "later", "NaN", "inf"})
        EXPECT_FALSE(setTriggerAutoDelay(d, rev, id, invalid));
    EXPECT_TRUE(setTriggerAutoDelay(d, rev, id, "0.5"));
    EXPECT_EQ(d.revision(), rev);
    ASSERT_TRUE(setTriggerAutoDelay(d, rev, id, "1.25"));
    EXPECT_EQ(d.pairId(id, 1), field);
    EXPECT_FALSE(setTriggerAutoDelay(d, rev, id, "3"));
    EXPECT_EQ(d.firstValue(id, "delay"), "1.25");
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}

TEST(EntityLink, CounterCountPreservesFieldAndRejectsStaleOrInvalidEdits) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    auto counter = d.createPoint(d.revision(), {{"classname", "trigger_counter"}, {"count", "0"}});
    ASSERT_TRUE(counter);
    const int id = counter.value();
    const auto old = d.document().originalBytes();
    const auto version = d.revision();
    const int field = d.pairId(id, 1);
    EXPECT_EQ(triggerCounterCount(d.firstValue(id, "count")), 2);
    EXPECT_FALSE(setTriggerCounterCount(d, version, id, 0));
    ASSERT_TRUE(setTriggerCounterCount(d, version, id, 4));
    EXPECT_EQ(d.firstValue(id, "count"), "4");
    EXPECT_EQ(d.pairId(id, 1), field);
    EXPECT_FALSE(setTriggerCounterCount(d, version, id, 5));
    ASSERT_TRUE(setTriggerCounterCount(d, d.revision(), id, 4));
    EXPECT_EQ(d.revision(), version + 1);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), old);
}

TEST(EntityLink, MultisourceConnectsTwoButtonsAndOneDoorInFourViews) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    bool canPlace = false;
    for (auto* box : editor->findChildren<QComboBox*>())
        canPlace |= box->findText("multisource") >= 0;
    ASSERT_TRUE(canPlace);
    auto gate = d.createPoint(d.revision(), {{"classname", "multisource"}, {"origin", "32 0 16"}});
    ASSERT_TRUE(gate);
    QList<int> ids;
    for (int pos : {-96, -32, 96}) {
        ASSERT_TRUE(d.addBox({double(pos - 8), -8, 0}, {double(pos + 8), 8, 32}, "BRUSH"));
        auto solid = gams::fixtures::bindBrush(d, 0, 0, pos < 0 ? "func_button" : "func_door_rotating");
        ASSERT_TRUE(solid);
        ids.append(solid.value().first);
    }
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* action = w.findChild<QAction*>("connectEntities");
    ASSERT_TRUE(top && action);
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto click = [&](int pos) {
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center() + QPoint(qRound(pos * scale), 0));
    };
    const auto original = d.document().originalBytes();
    click(-96);
    click(32);
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    const auto name = d.firstValue(gate.value(), "targetname");
    ASSERT_FALSE(name.isEmpty());
    EXPECT_EQ(d.firstValue(ids[0], "target"), name);
    const auto firstLink = d.document().originalBytes();
    click(-32);
    click(32);
    QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu && menu->actions().contains(action) && action->isEnabled());
    menu->setActiveAction(action);
    QTest::keyClick(menu, Qt::Key_Return);
    EXPECT_EQ(d.firstValue(ids[0], "target"), name);
    EXPECT_EQ(d.firstValue(ids[1], "target"), name);
    const auto both = d.document().originalBytes();
    w.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    click(96);
    ASSERT_TRUE(action->isEnabled());
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    const auto doorName = d.firstValue(ids[2], "targetname");
    ASSERT_FALSE(doorName.isEmpty());
    EXPECT_EQ(d.firstValue(gate.value(), "target"), doorName);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), both);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), firstLink);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), original);
}

void checkManagerLinks(const QString& sourceClass, const QString& secondClass = "func_door_rotating") {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    auto manager = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "-32 0 16"}});
    ASSERT_TRUE(manager);
    QList<int> ids;
    int x = -96;
    for (const auto& type : {"func_button", "func_door", "func_door_rotating"}) {
        if (sourceClass != "func_button" && x == -96) {
            auto point = d.createPoint(d.revision(), {{"classname", sourceClass}, {"origin", "-104 0 16"},
                                                      {"delay", "2"}});
            ASSERT_TRUE(point);
            ids.append(point.value());
        } else if (secondClass != "func_door_rotating" && x == 96) {
            QList<QPair<QString, QString>> fields{{"classname", secondClass}, {"origin", "96 0 16"}};
            if (secondClass == "trigger_relay")
                fields.append({{"delay", "1"}, {"target", "rotating_door"}});
            else if (secondClass == "multisource")
                fields.emplaceBack("target", "rotating_door");
            else
                fields.append({{"near_door", "0"}, {"far_door", "1"}});
            auto point = d.createPoint(d.revision(), fields);
            ASSERT_TRUE(point);
            ids.append(point.value());
        } else {
            ASSERT_TRUE(d.addBox({double(x - 8), -8, 0}, {double(x + 8), 8, 32}, "BRUSH"));
            auto added = gams::fixtures::bindBrush(d, 0, 0, type);
            ASSERT_TRUE(added);
            ids.append(added.value().first);
        }
        x = x < 0 ? 32 : 96;
    }
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto click = [&](int pos) {
        w.activateWindow();
        top->setFocus();
        QApplication::processEvents();
        const int frameCenterX = secondClass == "func_door_rotating" ? 0 : (-104 + 96) / 2;
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center() + QPoint(qRound((pos - frameCenterX) * scale), 0));
    };
    const auto original = d.document().originalBytes();
    click(sourceClass == "func_button" ? -96 : -104);
    click(-32);
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    ASSERT_EQ(d.firstValue(ids[0], "target"), "manager_1");
    if (sourceClass != "func_button")
        EXPECT_EQ(d.firstValue(ids[0], "delay"), "2");
    auto connectOutput = [&](int pos, QString expected, QString value) {
        click(pos);
        QObject timerContext;
        bool shown = false;
        QTimer::singleShot(0, &timerContext, [&shown, expected, value] {
            auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            shown = true;
            EXPECT_EQ(dialog->textValue(), expected);
            if (value.isEmpty()) {
                dialog->reject();
            } else {
                dialog->setTextValue(value);
                dialog->accept();
            }
        });
        QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
        EXPECT_TRUE(shown);
    };
    connectOutput(32, "0", "0.25");
    ASSERT_EQ(d.firstValue(manager.value(), "door_1"), "0.25");
    const auto firstOnly = d.document().originalBytes();
    connectOutput(96, "0", {});
    EXPECT_EQ(d.document().originalBytes(), firstOnly);
    click(-32);
    connectOutput(96, "0", "1.5");
    QString secondName = "door_2";
    if (secondClass == "trigger_relay")
        secondName = "relay_1";
    if (secondClass == "multi_manager")
        secondName = "manager_2";
    if (secondClass == "multisource")
        secondName = "multisource_1";
    ASSERT_EQ(d.firstValue(ids[2], "targetname"), secondName);
    ASSERT_EQ(d.firstValue(manager.value(), secondName), "1.5");
    if (secondClass == "trigger_relay") {
        EXPECT_EQ(d.firstValue(ids[2], "delay"), "1");
        EXPECT_EQ(d.firstValue(ids[2], "target"), "rotating_door");
    } else if (secondClass == "multi_manager") {
        EXPECT_EQ(d.firstValue(ids[2], "near_door"), "0");
        EXPECT_EQ(d.firstValue(ids[2], "far_door"), "1");
        EXPECT_EQ(managerOutputs(d, ids[2]).size(), 2);
    } else if (secondClass == "multisource") {
        EXPECT_EQ(d.firstValue(ids[2], "target"), "rotating_door");
    }
    connectOutput(32, "0.25", "0.75");
    EXPECT_EQ(d.firstValue(manager.value(), "door_1"), "0.75");
    EXPECT_EQ(d.firstValue(manager.value(), secondName), "1.5");
    EXPECT_EQ(managerOutputs(d, manager.value()).size(), 2);
    editor->undo(false);
    EXPECT_EQ(d.firstValue(manager.value(), "door_1"), "0.25");
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), firstOnly);
    editor->undo(false);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), original);
}
TEST(EntityLink, ManagerEditsIndividualDoorDelaysThroughCtrlK) {
    checkManagerLinks("func_button");
}
TEST(EntityLink, AutoConnectsToManagerThenEachDoorWithIndependentUndo) {
    checkManagerLinks("trigger_auto");
}
TEST(EntityLink, ManagerConnectsToRelayThroughCtrlKAndPreservesRelaySettings) {
    checkManagerLinks("trigger_auto", "trigger_relay");
}
TEST(EntityLink, DirectManagerLinkThroughCtrlKPreservesOutputsAndUndoesInOneStep) {
    checkManagerLinks("trigger_auto", "multi_manager");
}
TEST(EntityLink, ManagerMultisourceLinkThroughCtrlKPreservesDoorAndUndoesInOneStep) {
    checkManagerLinks("trigger_auto", "multisource");
}
TEST(EntityLink, RelayConnectsToManagerThroughCtrlKWithIndependentUndo) {
    checkManagerLinks("trigger_relay");
}

TEST(EntityLink, ManagerPreservesMetadataAndChecksOutputLimitAtomically) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    auto manager = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "1 2 3"}});
    ASSERT_TRUE(manager);
    ASSERT_TRUE(d.addBox({0, 0, 0}, {8, 16, 64}, "DOOR"));
    auto first = gams::fixtures::bindBrush(d, 0, 0, "func_door");
    ASSERT_TRUE(first);
    DoorConnection link{manager.value(), first.value().first};
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, link.door, 0, "targetname", "origin"}}));
    ASSERT_TRUE(link.apply(d, d.revision(), QStringLiteral("2.5")));
    EXPECT_EQ(d.firstValue(link.source, "origin"), "1 2 3");
    EXPECT_EQ(d.firstValue(link.source, "origin#1"), "2.5");
    QList<PairEdit> other;
    for (int i = 1; i < maxManagerOutputs; ++i)
        other.append({PairAction::Append, link.source, 0, QString("another_%1").arg(i), "0"});
    ASSERT_TRUE(d.apply(d.revision(), other));
    ASSERT_TRUE(link.apply(d, d.revision(), QStringLiteral("0")));
    ASSERT_TRUE(d.addBox({32, 0, 0}, {40, 16, 64}, "NEW"));
    auto second = gams::fixtures::bindBrush(d, 0, 0, "func_door_rotating");
    ASSERT_TRUE(second);
    const auto before = d.document().originalBytes();
    auto rev = d.revision();
    EXPECT_FALSE((DoorConnection{link.source, second.value().first}.apply(d, rev, QStringLiteral("1"))));
    EXPECT_FALSE(link.apply(d, rev, QStringLiteral("-1")));
    EXPECT_FALSE(link.apply(d, rev, QStringLiteral("nan")));
    EXPECT_EQ(d.document().originalBytes(), before);
    EXPECT_EQ(d.revision(), rev);
}
} // namespace
} // namespace gams
