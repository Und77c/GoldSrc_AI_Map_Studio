#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/entity_graph_copy.h"
#include "apps/desktop/entity_graph_layout.h"
#include "apps/desktop/entity_graph_save.h"
#include "apps/desktop/window.h"
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QKeyEvent>
#include <QMenu>
#include <QListWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QSlider>
#include <QInputDialog>
#include <QRadioButton>
#include <QScopeGuard>
#include <QSpinBox>
#include <QTest>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(EntityGraphCreateCore, AtomicFailureAndHistoryPreserveStableIds) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    PointFields manager{{"classname", "multi_manager"}, {"origin", "16 0 0"}};
    for (int i = 0; i < maxManagerOutputs; ++i) manager.append({"lamp" + QString::number(i), "0"});
    const auto id = draft.createPoint(draft.revision(), manager);
    ASSERT_TRUE(id);
    ASSERT_TRUE(draft.addBox({0,0,0}, {16,16,32}, "GRID"));
    const auto before = draft.document().originalBytes();
    const auto rev = draft.revision();
    int commits = 0;
    draft.setHistorySink([&](quint64, const DraftSnapshot&, const DraftSnapshot&) { ++commits; });
    EXPECT_FALSE(draft.createGraphEntity(rev - 1, "light", "0 0 0", {}));
    EXPECT_FALSE(draft.createGraphEntity(rev, "light", "nan 0 0", {}));
    EXPECT_FALSE(draft.createGraphEntity(rev, "func_button", "0 0 0", {}));
    EXPECT_FALSE(draft.createGraphEntity(rev, "light", "0 0 0", {}, id.value()));
    // The output limit is checked after staging the new receiver.
    EXPECT_FALSE(draft.createGraphEntity(rev, "func_door", {}, {{0,0}}, id.value()));
    EXPECT_FALSE(draft.createGraphEntity(rev, "trigger_relay", "1 2 3", {}, id.value()));
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_EQ(commits, 0);
    auto button = draft.createGraphEntity(rev, "func_button", {}, {{0,0}});
    ASSERT_TRUE(button);
    EXPECT_EQ(button.value(), id.value() + 1);
    EXPECT_FALSE(draft.createGraphEntity(draft.revision(), "func_door", {}, {{button.value(),0}}));
    auto counter = draft.createGraphEntity(draft.revision(), "trigger_counter", "1 2 3", {}, button.value());
    ASSERT_TRUE(counter);
    EXPECT_EQ(commits, 2);
    EXPECT_EQ(draft.firstValue(counter.value(), "count"), QString::number(defaultCounterCount));
    EXPECT_EQ(draft.firstValue(button.value(), "target"), draft.firstValue(counter.value(), "targetname"));
    EXPECT_FALSE(draft.createGraphEntity(draft.revision(), "multi_manager", "0 0 0", {}, button.value()));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.rowOfEntity(counter.value()), -1);
    EXPECT_TRUE(draft.firstValue(button.value(), "target").isEmpty());
    const auto relay = draft.createGraphEntity(draft.revision(), "trigger_relay", "2 3 4", {}, button.value());
    ASSERT_TRUE(relay);
    EXPECT_GT(relay.value(), counter.value());
    EXPECT_EQ(draft.firstValue(relay.value(), "delay"), "0");
    EXPECT_FALSE(draft.canRedo());
}

void capture(QWidget& window, const QString& name) {
    const auto path = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!path.isEmpty()) EXPECT_TRUE(window.grab().save(QDir(path).filePath(name + ".png")));
}
using Inspect = std::function<void(QDialog&)>;
void inspectNext(QWidget& parent, const QString& name, Inspect inspect) {
    QTimer::singleShot(0, &parent, [name, inspect] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        ASSERT_EQ(dialog->objectName(), name);
        inspect(*dialog);
    });
}

class EntityGraphCreate : public ::testing::Test {
  protected:
    Window window;
    MapEditor* editor{};
    EntityStudio* studio{};
    MapDraft* draft{};
    void SetUp() override {
        window.show();
        ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
        QApplication::processEvents();
        editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
        studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(editor && studio);
        draft = studio->activeDraft();
        ASSERT_TRUE(draft);
    }
    void graph(int id, Inspect inspect) {
        studio->refreshDraft();
        editor->locateEntity(id, false);
        bool visited = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            visited = true;
            inspect(*dialog);
        });
        window.findChild<QAction*>("entityGraph")->trigger();
        EXPECT_TRUE(visited);
    }
    void drag(QDialog& dialog, Inspect inspect) {
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(center);
        inspectNext(dialog, "graphCreateDialog", inspect);
        const auto end = center->mapFromParent(QPoint(80, 82));
        QTest::mousePress(center, Qt::LeftButton, {}, QPoint(center->width() - 10, center->height()/2));
        QMouseEvent move(QEvent::MouseMove, end, center->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(center, &move);
        QTest::mouseRelease(center, Qt::LeftButton, {}, end);
    }
};
TEST_F(EntityGraphCreate, BlankMenuFindsBilingualPointAndSupportsUndoRedo) {
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    graph(draft->entityIdAt(2), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(board && center);
        QTimer::singleShot(0, &dialog, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu);
            const auto close = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
            menu->setActiveAction(menu->actions().first());
            inspectNext(dialog, "graphCreateDialog", [](QDialog& picker) {
                auto* classes = picker.findChild<QListWidget*>("graphClasses");
                auto* query = picker.findChild<QLineEdit*>("graphClassSearch");
                auto* origin = picker.findChild<QLineEdit*>("graphOrigin");
                auto* ok = picker.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                ASSERT_TRUE(classes && query && origin && ok);
                for (const auto& term : {"不可见点光源", "Invisible lightsource", "LIGHT"}) {
                    query->setText(term);
                    ASSERT_TRUE(classes->currentItem());
                    EXPECT_EQ(classes->currentItem()->data(Qt::UserRole).toString(), "light");
                }
                origin->setText("nan 0 1");
                EXPECT_FALSE(ok->isEnabled());
                origin->setText("-10.25  20 32");
                ASSERT_TRUE(ok->isEnabled());
                ok->click();
            });
            QTest::keyClick(menu, Qt::Key_Return);
        });
        QContextMenuEvent context(QContextMenuEvent::Mouse, {80,82}, board->mapToGlobal(QPoint(80,82)));
        QApplication::sendEvent(board, &context);
        ASSERT_EQ(draft->revision(), revision + 1);
        const auto id = draft->entityIdAt(3);
        EXPECT_EQ(draft->firstValue(id, "origin"), "-10.25 20 32");
        EXPECT_TRUE(center->text().contains("-10.25 20 32"));
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        dialog.findChild<QPushButton*>("graphRedo")->click();
        EXPECT_EQ(draft->entityIdAt(3), id);
        EXPECT_TRUE(center->text().contains("-10.25 20 32"));
        dialog.findChild<QPushButton*>("graphLocate")->click();
    });
    EXPECT_EQ(editor->selectedEntity(), draft->entityIdAt(3));
}

TEST_F(EntityGraphCreate, DragFromButtonCreatesOnlyCompatibleManagerAndOpensProperties) {
    const auto index = int(draft->document().entities().first().brushes.size());
    ASSERT_TRUE(draft->addBox({0,0,0}, {16,16,16}, "GRID"));
    const auto button = gams::fixtures::bindBrush(*draft, 0, index, "func_button");
    ASSERT_TRUE(button);
    const int from = button.value().first;
    const auto revision = draft->revision();
    const auto before = draft->document().originalBytes();
    graph(from, [&](QDialog& dialog) {
        drag(dialog, [](QDialog& picker) {
            auto* classes = picker.findChild<QListWidget*>("graphClasses");
            auto* query = picker.findChild<QLineEdit*>("graphClassSearch");
            auto* origin = picker.findChild<QLineEdit*>("graphOrigin");
            ASSERT_TRUE(classes && query && origin);
            query->setText("light");
            EXPECT_FALSE(classes->currentItem());
            query->setText("定时触发器");
            ASSERT_TRUE(classes->currentItem());
            EXPECT_EQ(classes->currentItem()->data(Qt::UserRole).toString(), "multi_manager");
            origin->setText("8 24 48");
            capture(picker, "new-manager");
            picker.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        ASSERT_EQ(draft->revision(), revision + 1);
        const int manager = draft->entityIdAt(draft->rowOfEntity(from) + 1);
        const auto name = draft->firstValue(manager, "targetname");
        EXPECT_TRUE(name.startsWith("manager_"));
        EXPECT_EQ(draft->firstValue(from, "target"), name);
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(center && center->text().contains("multi_manager"));
        capture(dialog, "manager-connected");
        inspectNext(dialog, "objectProperties", [](QDialog& properties) {
            auto* table = properties.findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            auto items = table->findItems("origin", Qt::MatchExactly);
            ASSERT_FALSE(items.isEmpty());
            table->item(items.first()->row(),1)->setText("8 24 64");
            properties.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::mouseDClick(center, Qt::LeftButton);
        EXPECT_EQ(draft->firstValue(manager, "origin"), "8 24 64");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        undo->click();
        EXPECT_EQ(draft->firstValue(manager, "origin"), "8 24 48");
        undo->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        EXPECT_TRUE(center->text().contains("func_button"));
        dialog.findChild<QPushButton*>("graphRedo")->click();
        EXPECT_EQ(draft->firstValue(manager, "targetname"), name);
        EXPECT_EQ(draft->firstValue(from, "target"), name);
    });
}
TEST_F(EntityGraphCreate, DragToDoorRequiresWorldBrushAndRestoresOriginalGeometry) {
    auto relay = draft->createPoint(draft->revision(), {{"classname","trigger_relay"},{"origin","0 0 48"}});
    ASSERT_TRUE(relay);
    const int count = int(draft->document().entities().first().brushes.size());
    ASSERT_TRUE(draft->addBox({32,0,0}, {64,16,64}, "GRID"));
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    graph(relay.value(), [&](QDialog& dialog) {
        drag(dialog, [&](QDialog& picker) {
            auto* query = picker.findChild<QLineEdit*>("graphClassSearch");
            auto* brushes = picker.findChild<QListWidget*>("graphWorldBrushes");
            auto* ok = picker.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            ASSERT_TRUE(query && brushes && ok);
            query->setText("func_door");
            ASSERT_TRUE(brushes->isVisible());
            EXPECT_FALSE(ok->isEnabled());
            for (int i = 0; i < brushes->count(); ++i)
                if (brushes->item(i)->data(Qt::UserRole).toInt() == count) brushes->setCurrentRow(i);
            ASSERT_TRUE(ok->isEnabled());
            capture(picker, "new-door");
            ok->click();
        });
        ASSERT_EQ(draft->revision(), version + 1);
        const int door = draft->entityIdAt(draft->rowOfEntity(relay.value())+1);
        EXPECT_EQ(draft->firstValue(door, "classname"), "func_door");
        EXPECT_EQ(draft->document().entities().last().brushes.size(), 1);
        EXPECT_EQ(draft->document().entities().first().brushes.size(), count);
        EXPECT_EQ(draft->firstValue(relay.value(), "target"), draft->firstValue(door, "targetname"));
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        dialog.findChild<QPushButton*>("graphRedo")->click();
        EXPECT_EQ(draft->firstValue(door, "classname"), "func_door");
    });
}
TEST_F(EntityGraphCreate, CancelAndExternalRevisionCannotCreateFromStalePicker) {
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    graph(draft->entityIdAt(2), [&](QDialog& dialog) {
        auto* create = dialog.findChild<QPushButton*>("graphCreate");
        ASSERT_TRUE(create);
        inspectNext(dialog, "graphCreateDialog", [](QDialog& picker) { picker.reject(); });
        create->click();
        EXPECT_EQ(draft->revision(), version);
        EXPECT_EQ(draft->document().originalBytes(), before);
        inspectNext(dialog, "graphCreateDialog", [&](QDialog& picker) {
            picker.findChild<QLineEdit*>("graphClassSearch")->setText("light");
            ASSERT_TRUE(draft->createPoint(version, {{"classname","info_target"},{"origin","32 32 64"}}));
            picker.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        create->click();
        EXPECT_FALSE(dialog.isVisible());
        EXPECT_EQ(draft->revision(), version + 1);
        EXPECT_EQ(draft->document().entities().size(), 4);
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(3), "classname"), "info_target");
    });
}

using EntityGraphDelete = EntityGraphCreate;

TEST(EntityGraphDeleteCore, FailedCleanupOrMissingWorldCannotPublishPartialDeletion) {
    MapDraft map(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    const auto ids = map.createPoints(map.revision(), {
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","door"}},
        {{"classname","info_target"},{"origin","1 2 3"},{"targetname","door"}}
    });
    ASSERT_TRUE(ids);
    const auto from = ids.value().first(), to = ids.value().last();
    const auto before = map.document().originalBytes();
    const auto version = map.revision();
    const PairEdit cleanup{PairAction::Remove, from, map.pairId(from, 2), {}, {}};
    int commits = 0;
    map.setHistorySink([&](quint64, const DraftSnapshot&, const DraftSnapshot&) { ++commits; });
    EXPECT_FALSE(map.removeGraphEntities(version, {0}, false, {}));
    EXPECT_FALSE(map.removeGraphEntities(version, {0}, true, {}));
    EXPECT_FALSE(map.removeGraphEntities(version - 1, {to}, false, {cleanup}));
    EXPECT_FALSE(map.removeGraphEntities(version, {to}, false, {cleanup, cleanup}));
    EXPECT_EQ(commits, 0);
    EXPECT_EQ(map.document().originalBytes(), before);
    ASSERT_TRUE(map.removeGraphEntities(version, {to}, false, {cleanup}));
    EXPECT_EQ(commits, 1);
    EXPECT_EQ(map.rowOfEntity(to), -1);
    EXPECT_TRUE(map.firstValue(from, "target").isEmpty());
    ASSERT_TRUE(map.undo());
    EXPECT_EQ(map.document().originalBytes(), before);
    EXPECT_EQ(map.pairId(from, 2), cleanup.pairId);
    ASSERT_TRUE(map.addBox({0,0,0}, {32,16,32}, "GRID"));
    const auto solid = gams::fixtures::bindBrush(map, 0, 0, "func_door");
    ASSERT_TRUE(solid);
    ASSERT_TRUE(map.apply(map.revision(), {{PairAction::Set, 0, map.pairId(0,0), "classname", "no_world"}}));
    const auto broken = map.document().originalBytes();
    const auto rev = map.revision();
    EXPECT_FALSE(map.removeGraphEntities(rev, {solid.value().first}, true, {cleanup}));
    EXPECT_EQ(map.document().originalBytes(), broken);
    EXPECT_EQ(map.revision(), rev);
}

void deleteMenu(QDialog& graph, QAbstractButton* card, Inspect inspect) {
    QTimer::singleShot(0, &graph, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        ASSERT_TRUE(menu);
        const auto close = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
        auto* erase = menu->findChild<QAction*>("graphDeleteEntity");
        ASSERT_TRUE(erase);
        if (!inspect) {
            EXPECT_FALSE(erase->isEnabled());
            return;
        }
        ASSERT_TRUE(erase->isEnabled());
        menu->setActiveAction(erase);
        inspectNext(graph, "graphDeleteDialog", inspect);
        QTest::keyClick(menu, Qt::Key_Return);
    });
    QContextMenuEvent context(QContextMenuEvent::Mouse, {40,25}, card->mapToGlobal(QPoint(40,25)));
    QApplication::sendEvent(card, &context);
}

TEST_F(EntityGraphDelete, MenuCleansOnlyLostReferencesAndRestoresMiddleRow) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_relay"},{"origin","0 0 8"},{"targetname","relay"},{"target","lamp"},{"master","relay"}},
        {{"classname","trigger_auto"},{"origin","0 0 16"},{"target","relay"},{"delay","3"},{"killtarget","!activator"}},
        {{"classname","multi_manager"},{"origin","0 0 24"},{"relay","0"},{"relay#1","1.5"},{"lamp","2"}},
        {{"classname","light"},{"origin","0 0 32"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    const auto& nodes = ids.value();
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    graph(nodes[1], [&](QDialog& dialog) {
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        auto* search = dialog.findChild<QLineEdit*>("graphSearch");
        ASSERT_TRUE(center && out && search);
        inspectNext(dialog, "", [](QDialog& picker) {
            picker.findChild<QLineEdit*>("graphPickSearch")->setText("multi_manager");
            picker.accept();
        });
        dialog.findChild<QPushButton*>("graphAdd")->click();
        auto* pin = dialog.findChild<QAbstractButton*>("graphPin");
        ASSERT_TRUE(pin && pin->isVisible() && pin->text().contains("multi_manager"));
        search->setText("lamp");
        QTest::keyClick(search, Qt::Key_Return);
        search->setText("trigger_auto");
        QTest::keyClick(search, Qt::Key_Return);
        ASSERT_TRUE(out->isVisible() && out->text().contains("relay"));
        deleteMenu(dialog, out, [](QDialog& confirm) {
            auto* list = confirm.findChild<QListWidget*>("graphDeleteNeighbours");
            ASSERT_TRUE(list);
            EXPECT_EQ(list->count(), 3);
            EXPECT_TRUE(confirm.findChild<QLabel*>("graphDeleteImpact")->text().contains("5"));
            capture(confirm, "delete-relay");
            confirm.findChild<QPushButton*>("graphConfirmDelete")->click();
        });
        EXPECT_EQ(draft->revision(), version + 1);
        EXPECT_EQ(draft->rowOfEntity(nodes[0]), -1);
        EXPECT_TRUE(draft->firstValue(nodes[1], "target").isEmpty());
        EXPECT_EQ(draft->firstValue(nodes[1], "delay"), "3");
        EXPECT_EQ(draft->firstValue(nodes[1], "killtarget"), "!activator");
        EXPECT_EQ(managerOutputs(*draft, nodes[2]).size(), 1);
        EXPECT_EQ(draft->firstValue(nodes[2], "lamp"), "2");
        EXPECT_TRUE(center->text().contains("trigger_auto"));
        EXPECT_TRUE(pin->isVisible() && pin->text().contains("multi_manager"));
        dialog.findChild<QPushButton*>("graphBack")->click();
        EXPECT_TRUE(center->text().contains("lamp"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return dialog.isActiveWindow(); }));
        QTest::keyClick(center, Qt::Key_Z, Qt::ControlModifier);
        ASSERT_TRUE(QTest::qWaitFor([&] { return draft->revision() == version + 2; }));
        EXPECT_EQ(draft->document().originalBytes(), before);
        EXPECT_TRUE(center->text().contains("trigger_relay"));
        QTest::keyClick(center, Qt::Key_Y, Qt::ControlModifier);
        ASSERT_TRUE(QTest::qWaitFor([&] { return draft->revision() == version + 3; }));
        EXPECT_EQ(draft->rowOfEntity(nodes[0]), -1);
        EXPECT_TRUE(center->text().contains("lamp"));
    });
}

TEST_F(EntityGraphDelete, DeleteKeyProtectsSearchWorldAndSharedTargets) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","0 0 16"},{"target","bank"}},
        {{"classname","light"},{"origin","0 0 24"},{"targetname","bank"}},
        {{"classname","light"},{"origin","0 0 32"},{"targetname","bank"}}
    });
    ASSERT_TRUE(ids);
    const auto& nodes = ids.value();
    const auto before = draft->document().originalBytes();
    graph(nodes[0], [&](QDialog& dialog) {
        auto* search = dialog.findChild<QLineEdit*>("graphSearch");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        ASSERT_TRUE(search && center && out);
        search->setText("xyz");
        search->setCursorPosition(0);
        QTest::keyClick(search, Qt::Key_Delete);
        EXPECT_EQ(search->text(), "yz");
        search->clear();
        out->setFocus();
        inspectNext(dialog, "graphDeleteDialog", [](QDialog& confirm) {
            capture(confirm, "delete-shared");
            QTest::keyClick(&confirm, Qt::Key_Return);
        });
        QTest::keyClick(out, Qt::Key_Delete);
        EXPECT_EQ(draft->document().originalBytes(), before);
        out->setFocus();
        inspectNext(dialog, "graphDeleteDialog", [](QDialog& confirm) {
            confirm.findChild<QPushButton*>("graphConfirmDelete")->click();
        });
        QTest::keyClick(out, Qt::Key_Delete);
        EXPECT_EQ(draft->rowOfEntity(nodes[1]), -1);
        EXPECT_EQ(draft->firstValue(nodes[0], "target"), "bank");
        EXPECT_TRUE(out->text().contains("#" + QString::number(nodes[2])));
        search->setText("worldspawn");
        QTest::keyClick(search, Qt::Key_Return);
        ASSERT_TRUE(center->text().contains("worldspawn"));
        deleteMenu(dialog, center, {});
        center->setFocus();
        QTest::keyClick(center, Qt::Key_Delete);
        EXPECT_TRUE(dialog.findChild<QLabel*>("graphStatus")->text().contains(uiText("不能删除世界实体。")));
        EXPECT_EQ(draft->rowOfEntity(0), 0);
    });
}

TEST_F(EntityGraphDelete, DoorDefaultsToKeepingAllBrushesOrExplicitlyDeletesThem) {
    const int initial = int(draft->document().entities().first().brushes.size());
    ASSERT_TRUE(draft->addBox({0,0,0}, {16,16,32}, "GRID"));
    ASSERT_TRUE(draft->addBox({16,0,0}, {32,16,32}, "GRID"));
    const auto relay = draft->createPoint(draft->revision(), {{"classname","trigger_relay"},{"origin","0 0 16"}});
    ASSERT_TRUE(relay);
    const auto door = draft->createGraphEntity(draft->revision(), "func_door", {},
                                                {{0,initial}, {0,initial+1}}, relay.value());
    ASSERT_TRUE(door);
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    QList<QByteArray> brushes;
    for (const auto& brush : draft->document().entities().last().brushes)
        brushes << draft->document().view(brush.span).toByteArray();
    ASSERT_EQ(brushes.size(), 2);
    graph(door.value(), [&](QDialog& dialog) {
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(center && center->text().contains("func_door"));
        for (bool keep : {true, false}) {
            deleteMenu(dialog, center, [keep](QDialog& confirm) {
                auto* retain = confirm.findChild<QRadioButton*>("graphKeepBrushes");
                auto* erase = confirm.findChild<QRadioButton*>("graphDeleteBrushes");
                ASSERT_TRUE(retain && erase);
                EXPECT_TRUE(retain->isChecked());
                if (!keep) erase->click();
                capture(confirm, keep ? "delete-door" : "delete-all");
                confirm.findChild<QPushButton*>("graphConfirmDelete")->click();
            });
            EXPECT_EQ(draft->revision(), version + (keep ? 1 : 3));
            EXPECT_EQ(draft->rowOfEntity(door.value()), -1);
            EXPECT_TRUE(draft->firstValue(relay.value(), "target").isEmpty());
            const auto& world = draft->document().entities().first();
            ASSERT_EQ(world.brushes.size(), initial + (keep ? 2 : 0));
            if (keep)
                for (int i = 0; i < brushes.size(); ++i)
                    EXPECT_EQ(draft->document().view(world.brushes[initial+i].span).toByteArray(), brushes[i]);
            dialog.findChild<QPushButton*>("graphUndo")->click();
            ASSERT_EQ(draft->document().originalBytes(), before);
            ASSERT_TRUE(center->text().contains("func_door"));
        }
        dialog.findChild<QPushButton*>("graphRedo")->click();
        EXPECT_EQ(draft->rowOfEntity(door.value()), -1);
        EXPECT_EQ(draft->document().entities().first().brushes.size(), initial);
    });
}

TEST_F(EntityGraphDelete, RevisionChangeWhileConfirmingProtectsOriginalEntity) {
    const auto id = draft->entityIdAt(2);
    const auto rev = draft->revision();
    graph(id, [&](QDialog& dialog) {
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        deleteMenu(dialog, center, [&](QDialog& confirm) {
            ASSERT_TRUE(draft->createPoint(rev, {{"classname","light"},{"origin","16 16 16"}}));
            confirm.findChild<QPushButton*>("graphConfirmDelete")->click();
        });
        EXPECT_FALSE(dialog.isVisible());
        EXPECT_EQ(draft->revision(), rev + 1);
        EXPECT_EQ(draft->entityIdAt(2), id);
    });
}
using EntityGraphCopy = EntityGraphCreate;

TEST(EntityGraphCopyCore, CustomReferencesSharedNamesAndSnapshots) {
    const auto fgd = FgdCatalog::parse("@PointClass = graph_probe [\n"
        "  receiver(target_destination) : \"Receiver\"\n  alias(target_source) : \"Alias\"\n]\n");
    ASSERT_TRUE(fgd);
    MapDraft map(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    auto ids = map.createPoints(map.revision(), {
        {{"classname","graph_probe"},{"origin","1 2 3"},{"receiver","lamp"},{"alias","relay"},
         {"master","relay"},{"killtarget","lamp"},{"message","lamp"},{"target","outside"},{"globalstate","outside"}},
        {{"classname","graph_probe"},{"alias","lamp"}},
        {{"classname","light"},{"origin","5 6 7"},{"targetname","lamp"}},
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","lamp_copy1"}}
    });
    ASSERT_TRUE(ids);
    const auto& catalog = fgd.value();
    EXPECT_FALSE(captureGraphCopy(map, catalog, {0,1}));
    EXPECT_FALSE(captureGraphCopy(map, catalog, {333}));
    const auto copy = captureGraphCopy(map, catalog, {1,2,3});
    ASSERT_TRUE(copy);
    ASSERT_TRUE(map.removeEntity(1));
    const auto before = map.document().originalBytes();
    const auto prepared = prepareGraphCopy(copy.value(), map, catalog);
    ASSERT_TRUE(prepared);
    EXPECT_FALSE(prepared.value().pasteSeries(map, {1, {65535,0,0}}));
    EXPECT_EQ(map.document().originalBytes(), before);
    ASSERT_TRUE(prepared.value().pasteSeries(map, {1, {10,0,0}}));
    const auto first = map.entityIdAt(4);
    EXPECT_EQ(map.firstValue(first, "receiver"), "lamp_copy2");
    EXPECT_EQ(map.firstValue(first, "alias"), "relay_copy1");
    EXPECT_EQ(map.firstValue(first, "master"), "relay_copy1");
    EXPECT_EQ(map.firstValue(first, "killtarget"), "lamp_copy2");
    EXPECT_EQ(map.firstValue(first, "message"), "lamp");
    EXPECT_EQ(map.firstValue(first, "target"), "outside");
    EXPECT_EQ(map.firstValue(first, "globalstate"), "outside");
    EXPECT_EQ(map.firstValue(map.entityIdAt(5), "alias"), "lamp_copy2");
    EXPECT_EQ(map.firstValue(map.entityIdAt(5), "origin"), "10 0 0");
    EXPECT_EQ(map.firstValue(map.entityIdAt(6), "targetname"), "lamp_copy2");
    ASSERT_TRUE(map.undo());
    EXPECT_EQ(map.document().originalBytes(), before);
}

TEST_F(EntityGraphCopy, BoardAndCardsReserveOnlyGraphCopyShortcuts) {
    graph(draft->entityIdAt(2), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* card = dialog.findChild<QWidget*>("graphCenter");
        ASSERT_TRUE(board && card);
        // The viewport can still own Qt's shortcuts on the first turn of dialog.exec().
        auto claimed = [](QWidget* target, Qt::Key key, Qt::KeyboardModifiers modifiers) {
            QKeyEvent event(QEvent::ShortcutOverride, key, modifiers);
            QApplication::sendEvent(target, &event);
            return event.isAccepted();
        };
        for (auto* target : {board, card}) {
            for (auto key : {Qt::Key_C, Qt::Key_V, Qt::Key_D}) {
                EXPECT_TRUE(claimed(target, key, Qt::ControlModifier)) << target->objectName().toStdString() << int(key);
                EXPECT_FALSE(claimed(target, key, Qt::NoModifier));
                EXPECT_FALSE(claimed(target, key, Qt::ControlModifier | Qt::ShiftModifier));
            }
            EXPECT_FALSE(claimed(target, Qt::Key_Z, Qt::ControlModifier));
        }
    });
}

TEST_F(EntityGraphCopy, CtrlClickCopiesButtonTimerAndWholeDoorInOneStep) {
    const int base = int(draft->document().entities().first().brushes.size());
    ASSERT_TRUE(draft->addBox({0,0,0}, {16,16,16}, "GRID"));
    auto button = draft->createGraphEntity(draft->revision(), "func_button", {}, {{0,base}});
    ASSERT_TRUE(button);
    auto manager = draft->createGraphEntity(draft->revision(), "multi_manager", "32 8 8", {}, button.value());
    ASSERT_TRUE(manager);
    ASSERT_TRUE(draft->addBox({48,0,0}, {64,16,32}, "GRID"));
    ASSERT_TRUE(draft->addBox({64,0,0}, {80,16,32}, "GRID"));
    auto door = draft->createGraphEntity(draft->revision(), "func_door", {}, {{0,base},{0,base+1}}, manager.value());
    ASSERT_TRUE(door);
    const auto name = draft->firstValue(door.value(), "targetname");
    const auto timer = draft->firstValue(manager.value(), "targetname");
    ASSERT_TRUE(draft->apply(draft->revision(), {
        {PairAction::Append, manager.value(), 0, name + "#1", "1.5"},
        {PairAction::Append, manager.value(), 0, "outside", "2"},
        {PairAction::Append, manager.value(), 0, "!activator", "3"},
        {PairAction::Append, button.value(), 0, "wait", "-1"}}));
    ASSERT_TRUE(draft->createPoint(draft->revision(),
        {{"classname","info_target"},{"origin","4 4 4"},{"targetname", timer + "_copy1"}}));
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    const int first = int(draft->document().entities().size());
    graph(manager.value(), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* in = dialog.findChild<QAbstractButton*>("graphIn");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        ASSERT_TRUE(board && in && center && out && in->isVisible() && out->isVisible());
        for (auto* card : {in, center, out}) QTest::mouseClick(card, Qt::LeftButton, Qt::ControlModifier);
        auto* status = dialog.findChild<QLabel*>("graphStatus");
        ASSERT_TRUE(status && status->text().contains("3"));
        capture(dialog, "copy-selection");
        QTest::keyClick(board, Qt::Key_C, Qt::ControlModifier);
        EXPECT_EQ(status->text(), uiText("已复制 %1 个实体。按 Ctrl+V 指定粘贴位置。").arg(3));
        EXPECT_EQ(draft->revision(), version);
        inspectNext(dialog, "graphPasteDialog", [](QDialog& paste) {
            auto* field = paste.findChild<QLineEdit*>("graphPastePosition");
            auto* ok = paste.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            ASSERT_TRUE(field && ok);
            field->setText("nan 8 16");
            EXPECT_FALSE(ok->isEnabled());
            field->setText("240 8 16");
            ASSERT_TRUE(ok->isEnabled());
            capture(paste, "copy-placement");
            ok->click();
        });
        QTest::keyClick(board, Qt::Key_V, Qt::ControlModifier);
        ASSERT_EQ(draft->revision(), version + 1);
        ASSERT_EQ(draft->document().entities().size(), first + 3);
        const auto b = draft->entityIdAt(first), m = draft->entityIdAt(first+1), d = draft->entityIdAt(first+2);
        EXPECT_EQ(draft->firstValue(b, "wait"), "-1");
        EXPECT_EQ(draft->firstValue(b, "target"), timer + "_copy2");
        EXPECT_EQ(draft->firstValue(m, "targetname"), timer + "_copy2");
        EXPECT_EQ(draft->firstValue(m, "origin"), "232 8 8");
        EXPECT_EQ(draft->firstValue(d, "targetname"), name + "_copy1");
        EXPECT_EQ(draft->firstValue(m, name + "_copy1"), "0");
        EXPECT_EQ(draft->firstValue(m, name + "_copy1#1"), "1.5");
        EXPECT_EQ(draft->firstValue(m, "outside"), "2");
        EXPECT_EQ(draft->firstValue(m, "!activator"), "3");
        EXPECT_EQ(draft->firstValue(button.value(), "target"), timer);
        EXPECT_EQ(draft->firstValue(manager.value(), name + "#1"), "1.5");
        const auto& entities = draft->document().entities();
        ASSERT_EQ(entities.at(first+2).brushes.size(), 2);
        const auto& original = entities.at(draft->rowOfEntity(door.value())).brushes;
        for (int i = 0; i < 2; ++i) {
            const auto& moved = entities.at(first+2).brushes[i].faces.first();
            EXPECT_EQ(moved.points[0][0], original[i].faces.first().points[0][0] + 200);
            EXPECT_EQ(draft->document().view(moved.texture).toByteArray(), "GRID");
        }
        out->click();
        EXPECT_TRUE(center->text().contains(timer + "_copy2"));
        capture(dialog, "copy-result");
        const auto after = draft->document().originalBytes();
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        dialog.findChild<QPushButton*>("graphRedo")->click();
        EXPECT_EQ(draft->document().originalBytes(), after);
        EXPECT_EQ(draft->entityIdAt(first + 2), d);
        QTest::keyClick(board, Qt::Key_D, Qt::ControlModifier);
        ASSERT_EQ(draft->document().entities().size(), first + 6);
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(first+3), "target"), timer + "_copy3");
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(first+4), name + "_copy2#1"), "1.5");
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(first+4), "origin"), "328 8 8");
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(first+5), "targetname"), name + "_copy2");
        QTest::mouseClick(board, Qt::LeftButton, {}, {80,82});
        EXPECT_FALSE(status->text().contains(uiText("已选 %1 个实体。Ctrl+C 复制，Ctrl+D 创建副本，单击空白处取消选择。").arg(3)));
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_EQ(draft->document().originalBytes(), after);
    });
}

void copyMenu(QDialog& graph, QWidget& widget, const QString& action, Inspect inspect = {},
              const QString& dialogName = "graphPasteDialog") {
    QTimer::singleShot(0, &graph, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        ASSERT_TRUE(menu);
        const auto close = qScopeGuard([&] { if (menu->isVisible()) menu->close(); });
        auto* item = menu->findChild<QAction*>(action);
        ASSERT_TRUE(item && item->isEnabled());
        menu->setActiveAction(item);
        if (inspect) inspectNext(graph, dialogName, inspect);
        QTest::keyClick(menu, Qt::Key_Return);
    });
    const QPoint pos = widget.objectName() == "graphBoard" ? QPoint(80,82) : QPoint(40,25);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, widget.mapToGlobal(pos));
    QApplication::sendEvent(&widget, &event);
}

TEST_F(EntityGraphCopy, ContextMenuAndQuickDuplicateKeepIndependentClipboard) {
    const auto point = draft->createPoint(draft->revision(), {
        {"classname","light"},{"origin","1.25 2 3"},{"targetname","desk"},{"_light","200 100 50 90"}});
    ASSERT_TRUE(point);
    const auto version = draft->revision();
    graph(point.value(), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(board && center);
        copyMenu(dialog, *center, "graphCopy");
        EXPECT_EQ(draft->revision(), version);
        QTest::keyClick(board, Qt::Key_D, Qt::ControlModifier);
        ASSERT_EQ(draft->revision(), version + 1);
        EXPECT_TRUE(center->text().contains("desk_copy1"));
        EXPECT_TRUE(center->text().contains("17.25 2 3"));
        copyMenu(dialog, *center, "graphDuplicate");
        EXPECT_EQ(draft->revision(), version + 2);
        EXPECT_TRUE(center->text().contains("desk_copy2"));
        EXPECT_TRUE(center->text().contains("33.25 2 3"));
        copyMenu(dialog, *board, "graphPaste", [](QDialog& paste) { paste.reject(); });
        EXPECT_EQ(draft->revision(), version + 2);
    });
    graph(point.value(), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        copyMenu(dialog, *board, "graphPaste", [](QDialog& paste) {
            EXPECT_EQ(paste.findChild<QLineEdit*>("graphPastePosition")->text(), "17.25 2 3");
            paste.findChild<QLineEdit*>("graphPastePosition")->setText("-20.5 0 64");
            paste.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        ASSERT_EQ(draft->revision(), version + 3);
        const int id = draft->entityIdAt(int(draft->document().entities().size()) - 1);
        EXPECT_EQ(draft->firstValue(id, "targetname"), "desk_copy3");
        EXPECT_EQ(draft->firstValue(id, "origin"), "-20.5 0 64");
        EXPECT_EQ(draft->firstValue(id, "_light"), "200 100 50 90");
    });
}

TEST_F(EntityGraphCopy, WorldAndExternalRevisionCannotPaste) {
    const auto version = draft->revision();
    graph(draft->entityIdAt(2), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* search = dialog.findChild<QLineEdit*>("graphSearch");
        auto* status = dialog.findChild<QLabel*>("graphStatus");
        ASSERT_TRUE(board && search && status);
        QTest::keyClick(board, Qt::Key_V, Qt::ControlModifier);
        EXPECT_EQ(status->text(), uiText("请先在关联图中复制实体。"));
        QTest::keyClick(board, Qt::Key_C, Qt::ControlModifier);
        EXPECT_EQ(status->text(), uiText("已复制 %1 个实体。按 Ctrl+V 指定粘贴位置。").arg(1));
        search->setText("worldspawn");
        QTest::keyClick(search, Qt::Key_Return);
        QTest::keyClick(board, Qt::Key_D, Qt::ControlModifier);
        EXPECT_EQ(draft->revision(), version);
        inspectNext(dialog, "graphPasteDialog", [&](QDialog& paste) {
            ASSERT_TRUE(draft->createPoint(version, {{"classname","light"},{"origin","1 2 3"}}));
            paste.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::keyClick(board, Qt::Key_V, Qt::ControlModifier);
        EXPECT_FALSE(dialog.isVisible());
        EXPECT_EQ(draft->revision(), version + 1);
    });
}
using EntityGraphLayout = EntityGraphCreate;

void slide(QWidget* widget, QPoint delta, Qt::MouseButton button = Qt::LeftButton, bool cancel = false) {
    const QPoint start = widget->rect().center();
    const QPoint end = widget->mapToGlobal(start) + delta;
    QTest::mousePress(widget, button, {}, start);
    QMouseEvent move(QEvent::MouseMove, widget->mapFromGlobal(end), end, Qt::NoButton, button, {});
    QApplication::sendEvent(widget, &move);
    if (cancel) QTest::keyClick(widget, Qt::Key_Escape);
    QTest::mouseRelease(widget, button, {}, widget->mapFromGlobal(end));
}

void scrollAt(QWidget* widget, QPoint pos, int steps) {
    QWheelEvent wheel(pos, widget->mapToGlobal(pos), QPoint(), QPoint(0, steps*120),
                      Qt::NoButton, {}, Qt::NoScrollPhase, false);
    QApplication::sendEvent(widget, &wheel);
}

using EntityGraphTools = EntityGraphCreate;

TEST_F(EntityGraphTools, InspectorFindsHiddenSourcesAndSeparatesConditionsFromSignals) {
    const auto ids = draft->createPoints(draft->revision(),{
        {{"classname","trigger_relay"},{"origin","0 0 0"},{"target","bad_gate"},{"delay","-2"}},
        {{"classname","trigger_auto"},{"origin","10 0 0"},{"target","!activator"}},
        {{"classname","trigger_relay"},{"origin","20 0 0"},{"targetname","loop"},{"target","loop"}},
        {{"classname","trigger_relay"},{"origin","30 0 0"},{"master","lock"},{"target","lamp"}},
        {{"classname","multisource"},{"origin","40 0 0"},{"targetname","lock"}},
        {{"classname","light"},{"origin","50 0 0"},{"targetname","lamp"}},
        {{"classname","light"},{"origin","60 0 0"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    const auto revision = draft->revision();
    graph(ids.value().at(3),[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphInspect")->click();
        auto* panel = dialog.findChild<QTabWidget*>("graphTools");
        auto* issues = dialog.findChild<QListWidget*>("graphIssues");
        auto* linked = dialog.findChild<QCheckBox*>("graphLinkedOnly");
        ASSERT_TRUE(panel && issues && linked && panel->isVisible() && linked->isChecked());
        for (const QString text : {"bad_gate","无效延迟","动态目标","可能循环","同名"})
            EXPECT_FALSE(issues->findItems(text,Qt::MatchContains).isEmpty()) << text.toStdString();
        capture(dialog,"graph-check");
        panel->setCurrentIndex(1);
        dialog.findChild<QPushButton*>("graphStep")->click();
        auto* log = dialog.findChild<QListWidget*>("graphEvents");
        ASSERT_EQ(log->count(),1);
        EXPECT_TRUE(log->item(0)->text().contains("条件未知"));
        panel->setCurrentIndex(0);
        const auto bad = issues->findItems("bad_gate",Qt::MatchContains);
        ASSERT_EQ(bad.size(),1);
        issues->itemClicked(bad.first());
        EXPECT_FALSE(linked->isChecked());
        EXPECT_TRUE(dialog.findChild<QComboBox*>("graphMatches")->currentText().startsWith("#"+QString::number(ids.value().first())));
        issues->setCurrentItem(bad.first());
        dialog.findChild<QPushButton*>("graphIgnore")->click();
        EXPECT_TRUE(bad.first()->isHidden());
        dialog.findChild<QPushButton*>("graphCheck")->click();
        EXPECT_FALSE(issues->findItems("bad_gate",Qt::MatchContains).first()->isHidden());
    });
    EXPECT_EQ(draft->revision(),revision);
}

TEST_F(EntityGraphTools, PreviewOrdersRepeatedOutputsStopsEachLoopAndFollowsPaths) {
    const auto ids = draft->createPoints(draft->revision(),{
        {{"classname","multi_manager"},{"origin","0 0 0"},{"lamp","3"},{"lamp#1","1"},{"again","0.25"}},
        {{"classname","trigger_relay"},{"origin","10 0 0"},{"targetname","again"},{"target","again"},{"delay","0.25"}},
        {{"classname","light"},{"origin","20 0 0"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    const auto revision = draft->revision();
    graph(ids.value().first(),[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphInspect")->click();
        auto* panel = dialog.findChild<QTabWidget*>("graphTools");
        panel->setCurrentIndex(1);
        auto* step = dialog.findChild<QPushButton*>("graphStep");
        auto* log = dialog.findChild<QListWidget*>("graphEvents");
        step->click();
        ASSERT_EQ(log->count(),5);
        EXPECT_TRUE(log->item(2)->text().contains("回路"));
        EXPECT_TRUE(log->item(3)->text().startsWith("1.000"));
        EXPECT_TRUE(log->item(4)->text().startsWith("3.000"));
        step->click();
        EXPECT_EQ(log->currentRow(),1);
        capture(dialog,"graph-preview");
        dialog.findChild<QPushButton*>("graphReplay")->click();
        auto* play = dialog.findChild<QPushButton*>("graphPlay");
        EXPECT_EQ(play->text(),"暂停");
        play->click();
        EXPECT_EQ(play->text(),"播放");
        EXPECT_EQ(log->currentRow(),0);
        dialog.findChild<QComboBox*>("graphSpeed")->setCurrentIndex(3);
        play->click();
        EXPECT_TRUE(QTest::qWaitFor([&]{ return log->currentRow()==4; },2000));
        EXPECT_EQ(play->text(),"播放");
        dialog.findChild<QSlider*>("graphTimeline")->setValue(1);
        EXPECT_EQ(log->currentRow(),1);
        panel->setCurrentIndex(2);
        auto* direction = dialog.findChild<QComboBox*>("graphDirection");
        auto* end = dialog.findChild<QComboBox*>("graphEnd");
        direction->setCurrentIndex(3);
        end->setCurrentIndex(end->count()-1);
        int highlighted{};
        for (auto* card : dialog.findChildren<QAbstractButton*>("graphNode"))
            if (card->isVisible() && card->accessibleDescription()=="间接关联") ++highlighted;
        EXPECT_EQ(highlighted,1);
        auto* tree = dialog.findChild<QTreeWidget*>("graphEntityList");
        ASSERT_TRUE(tree && tree->isVisible());
        const auto list = tree->findItems("*light*lamp",Qt::MatchWildcard|Qt::MatchRecursive);
        ASSERT_EQ(list.size(),1);
        capture(dialog,"graph-route");
        tree->itemClicked(list.first(),0);
        EXPECT_TRUE(dialog.findChild<QComboBox*>("graphMatches")->currentText().contains("lamp"));
        direction->setCurrentIndex(1);
        direction->setCurrentIndex(2);
        panel->setCurrentIndex(1);
        EXPECT_EQ(log->count(),0);
    });
    EXPECT_EQ(draft->revision(),revision);
}

TEST_F(EntityGraphTools, FoldLockNavigateAndUndoAreLayoutOnly) {
    const auto ids = draft->createPoints(draft->revision(),{
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","a"}},
        {{"classname","trigger_relay"},{"origin","10 0 0"},{"targetname","a"},{"target","b"}},
        {{"classname","light"},{"origin","20 0 0"},{"targetname","b"}}
    });
    ASSERT_TRUE(ids);
    const auto revision = draft->revision();
    graph(ids.value().first(),[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphInspect")->click();
        auto* panel = dialog.findChild<QTabWidget*>("graphTools");
        panel->setCurrentIndex(3);
        dialog.findChild<QCheckBox*>("graphNavigator")->click();
        auto* mini = dialog.findChild<QLabel*>("graphMiniMap");
        ASSERT_TRUE(mini && mini->isVisible());
        auto count = [&] {
            int n{};
            for (auto* card : dialog.findChildren<QAbstractButton*>("graphNode")) n += card->isVisible();
            return n;
        };
        EXPECT_EQ(count(),3);
        for (auto* card : dialog.findChildren<QAbstractButton*>("graphNode"))
            if (card->isVisible() && !card->text().startsWith("b"))
                QTest::mouseClick(card,Qt::LeftButton,Qt::ControlModifier);
        dialog.findChild<QPushButton*>("graphLock")->click();
        dialog.findChild<QLineEdit*>("graphGroupName")->setText("启动");
        dialog.findChild<QLineEdit*>("graphNote")->setText("开灯");
        dialog.findChild<QPushButton*>("graphGroup")->click();
        dialog.findChild<QPushButton*>("graphFold")->click();
        EXPECT_EQ(count(),1);
        capture(dialog,"graph-organize");
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_EQ(count(),3);
        dialog.findChild<QPushButton*>("graphRedo")->click();
        EXPECT_EQ(count(),1);
        QTest::mouseClick(mini,Qt::LeftButton,{},mini->rect().center());
    });
    EXPECT_EQ(draft->revision(),revision);
    graph(ids.value().first(),[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphInspect")->click();
        auto* panel = dialog.findChild<QTabWidget*>("graphTools");
        panel->setCurrentIndex(3);
        auto* groups = dialog.findChild<QComboBox*>("graphGroups");
        ASSERT_EQ(groups->count(),2);
        groups->setCurrentIndex(1);
        EXPECT_TRUE(groups->currentText().contains("启动"));
        EXPECT_EQ(dialog.findChild<QLineEdit*>("graphNote")->text(),"开灯");
    });
}

TEST_F(EntityGraphTools, OverlappingOutputsAskWhichPairBeforeChangingDelay) {
    const auto ids = draft->createPoints(draft->revision(),{
        {{"classname","multi_manager"},{"origin","0 0 0"},{"lamp","0"},{"lamp#1","3"}},
        {{"classname","light"},{"origin","20 0 0"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    graph(ids.value().first(),[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphOverview")->click();
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        QPoint point;
        int n{};
        for (auto* card : board->findChildren<QAbstractButton*>("graphNode"))
            if (card->isVisible()) { point += card->geometry().center(); ++n; }
        ASSERT_EQ(n,2);
        bool seen{};
        QTimer::singleShot(0,&dialog,[&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            seen = true;
            QAction* second{};
            for (auto* action : menu->actions()) if (action->text().contains("lamp#1")) second = action;
            EXPECT_TRUE(second);
            if (!second) { menu->close(); return; }
            menu->setActiveAction(second);
            QTimer::singleShot(0,&dialog,[] {
                auto* box = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(box);
                box->setTextValue("6");
                box->accept();
            });
            QTest::keyClick(menu,Qt::Key_Return);
        });
        QTest::mouseDClick(board,Qt::LeftButton,{},point/2);
        QApplication::processEvents();
        EXPECT_TRUE(seen);
        EXPECT_EQ(draft->firstValue(ids.value().first(),"lamp"),"0");
        EXPECT_EQ(draft->firstValue(ids.value().first(),"lamp#1"),"6");
    });
}

TEST_F(EntityGraphTools, KillAndDynamicReferencesDoNotTriggerAndEventBudgetIsBounded) {
    const auto ids = draft->createPoints(draft->revision(),{
        {{"classname","trigger_relay"},{"origin","0 0 0"},{"target","!activator"},{"killtarget","bank"}},
        {{"classname","light"},{"origin","20 0 0"},{"targetname","bank"}},
        {{"classname","multi_manager"},{"origin","30 0 0"},{"a","0"},{"a#1","0"}}
    });
    ASSERT_TRUE(ids);
    for (int i=0; i<12; ++i) {
        const auto next = QString(QChar('b'+i));
        ASSERT_TRUE(draft->createPoint(draft->revision(),{{"classname","multi_manager"},{"origin","8 0 0"},
            {"targetname",QString(QChar('a'+i))},{next,"0"},{next+"#1","0"}}));
    }
    graph(ids.value().first(),[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphInspect")->click();
        dialog.findChild<QTabWidget*>("graphTools")->setCurrentIndex(1);
        auto* log = dialog.findChild<QListWidget*>("graphEvents");
        auto* step = dialog.findChild<QPushButton*>("graphStep");
        step->click();
        ASSERT_EQ(log->count(),3);
        EXPECT_EQ(log->findItems("动态目标",Qt::MatchContains).size(),1);
        EXPECT_EQ(log->findItems("不模拟删除",Qt::MatchContains).size(),1);
        auto* matches = dialog.findChild<QComboBox*>("graphMatches");
        const int start = matches->findText("#"+QString::number(ids.value().last())+" ",Qt::MatchStartsWith);
        ASSERT_GE(start,0);
        matches->setCurrentIndex(start);
        matches->activated(start);
        EXPECT_EQ(log->count(),0);
        step->click();
        ASSERT_EQ(log->count(),2049);
        EXPECT_TRUE(log->item(2048)->text().contains("截断"));
    });
}

using EntityGraphHighlight = EntityGraphCreate;

TEST_F(EntityGraphHighlight, OpeningFromWorldStartsWithResolvedEntitiesOnly) {
    const auto ids = draft->createPoints(draft->revision(),{
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","gate"}},
        {{"classname","light"},{"origin","10 0 0"},{"targetname","gate"}}
    });
    ASSERT_TRUE(ids);
    graph(draft->entityIdAt(0),[&](QDialog& dialog) {
        auto* only = dialog.findChild<QCheckBox*>("graphLinkedOnly");
        ASSERT_TRUE(only && only->isVisible() && only->isChecked());
        EXPECT_EQ(dialog.findChild<QComboBox*>("graphMatches")->count(),2);
        EXPECT_FALSE(dialog.findChild<QPushButton*>("graphAdd")->isVisible());
    });
}

TEST_F(EntityGraphHighlight, OverviewFitsOnlyResolvedLinksAndFiltersSelectionAndSearch) {
    const auto ids = draft->createPoints(draft->revision(),{
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","gate"}},
        {{"classname","trigger_relay"},{"origin","10 0 0"},{"targetname","gate"},{"target","bank"}},
        {{"classname","light"},{"origin","20 0 0"},{"targetname","bank"}},
        {{"classname","light"},{"origin","30 0 0"},{"targetname","bank"}},
        {{"classname","trigger_relay"},{"origin","40 0 0"},{"target","missing"}},
        {{"classname","trigger_relay"},{"origin","50 0 0"},{"target","!activator"}},
        {{"classname","info_target"},{"origin","60 0 0"},{"targetname","unused"}}
    });
    ASSERT_TRUE(ids);
    const auto before = draft->document().originalBytes();
    graph(ids.value().back(),[&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* matches = dialog.findChild<QComboBox*>("graphMatches");
        auto* only = dialog.findChild<QCheckBox*>("graphLinkedOnly");
        auto* search = dialog.findChild<QLineEdit*>("graphSearch");
        ASSERT_TRUE(board && matches && only && search);
        dialog.findChild<QPushButton*>("graphOverview")->click();
        EXPECT_TRUE(only->isVisible() && only->isChecked());
        EXPECT_EQ(matches->count(),4);
        EXPECT_FALSE(matches->currentText().contains("unused"));
        EXPECT_EQ(dialog.findChild<QLabel*>("graphZoom")->text(),"100%");
        int shown=0;
        for (auto* card : board->findChildren<QAbstractButton*>("graphNode")) {
            if (!card->isVisible()) continue;
            ++shown;
            EXPECT_TRUE(board->rect().contains(card->geometry()));
        }
        EXPECT_EQ(shown,4);
        capture(dialog,"linked-only");
        search->setText("unused");
        EXPECT_EQ(matches->count(),0);
        search->setText("bank");
        ASSERT_EQ(matches->count(),2);
        QTest::keyClick(search,Qt::Key_Return);
        EXPECT_TRUE(matches->currentText().contains("bank"));
        QTest::mousePress(board,Qt::LeftButton,{},QPoint(4,50));
        QTest::mouseRelease(board,Qt::LeftButton,{},board->rect().bottomRight()-QPoint(3,3));
        EXPECT_TRUE(dialog.findChild<QLabel*>("graphStatus")->text().contains("4"));
        only->click();
        EXPECT_EQ(matches->count(),draft->document().entities().size());
        only->click();
        EXPECT_EQ(matches->count(),4);
    });
    EXPECT_EQ(before,draft->document().originalBytes());
}

TEST_F(EntityGraphHighlight, SharedJunctionOnlyHighlightsOppositeBankAndRetainsSelection) {
    int first = -1;
    for (int i=0;i<17;++i) {
        const auto ids = draft->createPoints(draft->revision(),{
            {{"classname","trigger_auto"},{"origin",QString("%1 0 0").arg(i)},{"target","bank"}},
            {{"classname","light"},{"origin",QString("%1 0 16").arg(i)},{"targetname","bank"}}
        });
        ASSERT_TRUE(ids);
        if (i==0) first = ids.value().first();
    }
    graph(first,[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphOverview")->click();
        const auto cards = dialog.findChildren<QAbstractButton*>("graphNode");
        QList<QAbstractButton*> senders, targets;
        for (auto* card : cards) {
            if (!card->isVisible()) continue;
            if (card->text().contains("trigger_auto")) senders.append(card);
            if (card->text().contains("bank")) targets.append(card);
        }
        ASSERT_EQ(senders.size(),17);
        ASSERT_EQ(targets.size(),17);
        auto* save = dialog.findChild<QPushButton*>("graphSaveKit");
        QTest::mouseClick(senders.last(),Qt::LeftButton,Qt::ControlModifier);
        ASSERT_TRUE(save->isEnabled());
        QTest::mouseClick(senders.first(),Qt::LeftButton);
        for (auto* target : targets) EXPECT_EQ(target->accessibleDescription(),uiText("下游"));
        EXPECT_TRUE(senders.last()->accessibleDescription().isEmpty());
        QTest::mouseClick(targets.first(),Qt::LeftButton);
        for (auto* sender : senders) EXPECT_EQ(sender->accessibleDescription(),uiText("上游"));
        EXPECT_TRUE(targets.last()->accessibleDescription().isEmpty());
        EXPECT_TRUE(save->isEnabled());
        QTest::mouseClick(senders.last(),Qt::LeftButton,Qt::ControlModifier);
        EXPECT_FALSE(save->isEnabled());
    });
}

TEST_F(EntityGraphHighlight, SimplifiedWiresHideUnrelatedPathsFromPaintingAndPicking) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","a"}},
        {{"classname","trigger_auto"},{"origin","16 0 0"},{"target","b"}},
        {{"classname","light"},{"origin","32 0 0"},{"targetname","a"}},
        {{"classname","light"},{"origin","48 0 0"},{"targetname","b"}}
    });
    ASSERT_TRUE(ids);
    graph(ids.value().first(),[&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("graphOverview")->click();
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* simplify = dialog.findChild<QCheckBox*>("graphSimplify");
        ASSERT_TRUE(board && simplify && simplify->isChecked());
        QMap<int,QRect> boxes;
        for (auto* card : board->findChildren<QAbstractButton*>("graphNode")) {
            if (!card->isVisible()) continue;
            const int id = card->text().section('\n',2).section(' ',0,0).mid(1).toInt();
            boxes[id] = card->geometry();
            if (id == ids.value().first()) QTest::mouseClick(card,Qt::LeftButton);
        }
        const auto a = boxes.value(ids.value().at(1)), b = boxes.value(ids.value().last());
        ASSERT_LT(a.right(),b.left());
        const QPoint point((a.right()+b.left())/2,(a.center().y()+b.center().y())/2);
        auto cursor = [&] {
            QMouseEvent event(QEvent::MouseMove,point,board->mapToGlobal(point),Qt::NoButton,{}, {});
            QApplication::sendEvent(board,&event);
            return board->cursor().shape();
        };
        const auto simple = board->grab().toImage();
        EXPECT_NE(cursor(),Qt::PointingHandCursor);
        simplify->click();
        EXPECT_NE(board->grab().toImage(),simple);
        EXPECT_EQ(cursor(),Qt::PointingHandCursor);
        simplify->click();
        EXPECT_NE(cursor(),Qt::PointingHandCursor);
        EXPECT_EQ(board->grab().toImage(),simple);
    });
}

TEST_F(EntityGraphHighlight, DirectLinksSharedNamesChainAndClearDoNotSelectOrEdit) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","timer"}},
        {{"classname","multi_manager"},{"origin","16 0 0"},{"targetname","timer"},
            {"lamp","0.5"},{"lamp#1","1.5"},{"cycle","2"}},
        {{"classname","light"},{"origin","32 0 0"},{"targetname","lamp"}},
        {{"classname","light"},{"origin","48 0 0"},{"targetname","lamp"}},
        {{"classname","trigger_relay"},{"origin","64 0 0"},{"targetname","cycle"},{"target","timer"}},
        {{"classname","trigger_auto"},{"origin","80 0 0"},{"target","lamp"}},
        {{"classname","light"},{"origin","96 0 0"},{"targetname","spare"}}
    });
    ASSERT_TRUE(ids);
    const auto bytes = draft->document().originalBytes();
    const auto revision = draft->revision();
    graph(ids.value().at(1),[&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* all = dialog.findChild<QPushButton*>("graphOverview");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* chain = dialog.findChild<QCheckBox*>("graphTraceChain");
        auto* save = dialog.findChild<QPushButton*>("graphSaveKit");
        ASSERT_TRUE(board && all && center && chain && save);
        QTest::mouseClick(center,Qt::LeftButton);
        EXPECT_EQ(center->accessibleDescription(),uiText("当前实体"));
        all->click();
        ASSERT_TRUE(chain->isVisible());
        dialog.findChild<QCheckBox*>("graphLinkedOnly")->click(); // Also inspect the unrelated spare.
        auto node = [&](int index) -> QAbstractButton* {
            const auto key = "#" + QString::number(ids.value().at(index)) + " ";
            for (auto* card : board->findChildren<QAbstractButton*>("graphNode"))
                if (card->isVisible() && card->text().section('\n',2).startsWith(key)) return card;
            return nullptr;
        };
        for (int i=0; i<ids.value().size(); ++i) ASSERT_TRUE(node(i)) << i;
        QTest::mouseClick(node(1),Qt::LeftButton);
        EXPECT_EQ(node(1)->accessibleDescription(),uiText("当前实体"));
        EXPECT_EQ(node(0)->accessibleDescription(),uiText("上游"));
        EXPECT_EQ(node(2)->accessibleDescription(),uiText("下游"));
        EXPECT_EQ(node(3)->accessibleDescription(),uiText("下游"));
        EXPECT_EQ(node(4)->accessibleDescription(),uiText("双向"));
        // The second source targets the lamps directly. It must not pull them
        // into the same column as the manager that also drives them.
        EXPECT_LT(node(0)->x(),node(1)->x());
        EXPECT_LT(node(1)->x(),node(2)->x());
        EXPECT_TRUE(node(5)->accessibleDescription().isEmpty());
        EXPECT_TRUE(node(6)->accessibleDescription().isEmpty());
        EXPECT_FALSE(save->isEnabled());
        capture(dialog,"trace-direct");
        // Count actual wire pixels on the canvas, excluding cards and legend.
        auto ink = [&](const QColor& color) {
            const auto image = board->grab().toImage();
            const auto scale = image.devicePixelRatio();
            int pixels = 0;
            for (int y=qRound(46*scale); y<image.height(); ++y)
                for (int x=0; x<image.width(); ++x)
                    if (image.pixelColor(x,y)==color && !board->childAt(int(x/scale),int(y/scale))) ++pixels;
            return pixels;
        };
        EXPECT_GT(ink(QColor("#63cbff")),10);
        EXPECT_GT(ink(QColor("#ffbf60")),10);
        EXPECT_EQ(ink(QColor("#bdabff")),0);
        chain->click();
        EXPECT_EQ(node(5)->accessibleDescription(),uiText("间接关联"));
        EXPECT_TRUE(node(6)->accessibleDescription().isEmpty());
        EXPECT_GT(ink(QColor("#bdabff")),10);
        capture(dialog,"trace-chain");
        chain->click();
        QTest::mouseClick(node(2),Qt::LeftButton);
        EXPECT_EQ(node(1)->accessibleDescription(),uiText("上游"));
        EXPECT_EQ(node(5)->accessibleDescription(),uiText("上游"));
        EXPECT_TRUE(node(3)->accessibleDescription().isEmpty());
        EXPECT_FALSE(save->isEnabled());
        QTest::mouseClick(board,Qt::LeftButton,{},QPoint(4,50));
        EXPECT_TRUE(node(2)->accessibleDescription().isEmpty());
        EXPECT_TRUE(node(1)->accessibleDescription().isEmpty());
        QTest::mouseClick(node(6),Qt::LeftButton);
        EXPECT_EQ(node(6)->accessibleDescription(),uiText("当前实体"));
        QTest::keyClick(board,Qt::Key_Escape);
        EXPECT_TRUE(node(6)->accessibleDescription().isEmpty());
        EXPECT_FALSE(dialog.findChild<QPushButton*>("graphUndo")->isEnabled());
    });
    EXPECT_EQ(draft->revision(),revision);
    EXPECT_EQ(draft->document().originalBytes(),bytes);
}

TEST_F(EntityGraphLayout, DragMultiselectSnapUndoCancelAndReopenWithoutMapChanges) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","8 8 8"},{"target","timer"}},
        {{"classname","multi_manager"},{"targetname","timer"},{"origin","32 8 8"},{"lamp","1.5"}},
        {{"classname","light"},{"origin","64 8 8"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    const int focus = ids.value().at(1);
    QPoint saved;
    graph(focus, [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* in = dialog.findChild<QAbstractButton*>("graphIn");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        auto* redo = dialog.findChild<QPushButton*>("graphRedo");
        auto* snap = dialog.findChild<QCheckBox*>("graphSnap");
        ASSERT_TRUE(board && center && in && out && undo && redo && snap);
        const auto original = center->pos(), inStart = in->pos(), outStart = out->pos();
        slide(center, {28,-74});
        EXPECT_EQ(center->pos(), original + QPoint(28,-74));
        ASSERT_TRUE(undo->isEnabled());
        undo->click();
        EXPECT_EQ(center->pos(), original);
        redo->click();
        EXPECT_EQ(center->pos(), original + QPoint(28,-74));
        slide(out, {-16,80}, Qt::LeftButton, true);
        EXPECT_EQ(out->pos(), outStart);
        ASSERT_TRUE(dialog.isVisible());
        QTest::mouseClick(center, Qt::LeftButton, Qt::ControlModifier);
        QTest::mouseClick(in, Qt::LeftButton, Qt::ControlModifier);
        snap->setChecked(true);
        const QPoint distance = center->pos() - in->pos();
        slide(center, {24,-48});
        EXPECT_EQ(center->pos()-in->pos(), distance);
        EXPECT_NE(in->pos(), inStart);
        EXPECT_EQ(out->pos(), outStart);
        const auto gridPos = center->geometry().center() - QPointF(board->width()*.5,(board->height()+45)*.5).toPoint();
        EXPECT_EQ(gridPos.x() % 20, 0);
        EXPECT_EQ(gridPos.y() % 20, 0);
        saved = center->pos();
        capture(dialog, "layout-drag");
        dialog.findChild<QPushButton*>("graphArrange")->click();
        EXPECT_EQ(center->pos(), original);
        EXPECT_EQ(in->pos(), inStart);
        undo->click();
        EXPECT_EQ(center->pos(), saved);
        EXPECT_EQ(draft->revision(), revision);
    });
    graph(focus, [&](QDialog& dialog) {
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(center);
        EXPECT_EQ(center->pos(), saved);
        EXPECT_TRUE(dialog.findChild<QCheckBox*>("graphSnap")->isChecked());
        EXPECT_FALSE(dialog.findChild<QPushButton*>("graphUndo")->isEnabled());
    });
    EXPECT_EQ(draft->revision(), revision);
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST_F(EntityGraphLayout, ZoomAroundPointerPanFitAndEditInChronologicalOrder) {
    const auto point = draft->createPoint(draft->revision(), {{"classname","light"},{"origin","1 2 3"}});
    ASSERT_TRUE(point);
    const auto revision = draft->revision();
    const auto before = draft->document().originalBytes();
    graph(point.value(), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        auto* redo = dialog.findChild<QPushButton*>("graphRedo");
        auto* zoom = dialog.findChild<QLabel*>("graphZoom");
        ASSERT_TRUE(board && center && undo && redo && zoom);
        const auto original = center->geometry();
        scrollAt(center,center->rect().center(),1);
        EXPECT_EQ(zoom->text(), "115%");
        EXPECT_GT(center->width(), original.width());
        EXPECT_LE((original.center()-center->geometry().center()).manhattanLength(), 2);
        const auto start = center->pos();
        slide(board, {70,40}, Qt::MiddleButton);
        EXPECT_EQ(center->pos(), start+QPoint(70,40));
        dialog.findChild<QPushButton*>("graphFit")->click();
        EXPECT_EQ(zoom->text(), "100%");
        const auto home = center->pos();
        slide(center, {60,70});
        const auto moved = center->pos();
        EXPECT_EQ(moved, home+QPoint(60,70));
        QTest::keyClick(board, Qt::Key_D, Qt::ControlModifier);
        ASSERT_EQ(draft->revision(), revision+1);
        slide(center, {-25,44});
        undo->click();
        EXPECT_EQ(draft->revision(), revision+1);
        undo->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        EXPECT_EQ(center->pos(), moved);
        undo->click();
        EXPECT_EQ(center->pos(), home);
        redo->click();
        EXPECT_EQ(center->pos(), moved);
        redo->click();
        EXPECT_EQ(draft->revision(), revision+3);
        const auto second = center->pos();
        redo->click();
        EXPECT_EQ(center->pos(), second+QPoint(-25,44));
        undo->click();
        slide(center, {30,51});
        EXPECT_FALSE(redo->isEnabled());
    });
}

TEST_F(EntityGraphLayout, OverviewShowsAllBeyondOnePageAndRestoresPositions) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","0 0 0"},{"target","relay"}},
        {{"classname","trigger_relay"},{"origin","16 0 0"},{"targetname","relay"},{"target","bank"}},
        {{"classname","light"},{"origin","0 0 16"},{"targetname","bank"}},
        {{"classname","light"},{"origin","0 0 24"},{"targetname","bank"}},
        {{"classname","light"},{"origin","0 0 32"},{"targetname","bank"}},
        {{"classname","light"},{"origin","0 0 40"},{"targetname","bank"}},
        {{"classname","light"},{"origin","0 0 48"},{"targetname","bank"}},
        {{"classname","light"},{"origin","0 0 56"},{"targetname","bank"}}
    });
    ASSERT_TRUE(ids);
    const int id = ids.value().at(1);
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    QPoint saved;
    auto get = [&](QDialog& dialog) -> QAbstractButton* {
        for (auto* node : dialog.findChildren<QAbstractButton*>("graphNode"))
            if (node->isVisible() && node->text().contains("trigger_relay")) return node;
        return nullptr;
    };
    graph(id, [&](QDialog& dialog) {
        auto* overview = dialog.findChild<QPushButton*>("graphOverview");
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        ASSERT_TRUE(board && overview);
        overview->click();
        ASSERT_TRUE(overview->isChecked());
        EXPECT_EQ(dialog.findChild<QComboBox*>("graphMatches")->count(),8);
        dialog.findChild<QCheckBox*>("graphLinkedOnly")->click();
        int count = 0;
        for (auto* card : dialog.findChildren<QAbstractButton*>("graphNode")) {
            if (!card->isVisible()) continue;
            EXPECT_TRUE(board->rect().adjusted(0,45,0,0).contains(card->geometry()));
            ++count;
        }
        EXPECT_EQ(count, draft->document().entities().size());
        auto* node = get(dialog);
        ASSERT_TRUE(node);
        const auto start = node->pos();
        slide(node,{12,20});
        EXPECT_EQ(node->pos(), start+QPoint(12,20));
        saved = node->pos();
        capture(dialog, "layout-overview");
        const auto cursor = node->geometry().center();
        scrollAt(board, cursor, -14);
        EXPECT_FALSE(get(dialog));
        QTest::mouseClick(board, Qt::LeftButton, {}, cursor);
        ASSERT_TRUE(get(dialog));
        EXPECT_EQ(dialog.findChild<QLabel*>("graphZoom")->text(), "100%");
        dialog.findChild<QPushButton*>("graphFit")->click();
        ASSERT_TRUE(get(dialog));
        saved = get(dialog)->pos();
    });
    graph(id, [&](QDialog& dialog) {
        auto* overview = dialog.findChild<QPushButton*>("graphOverview");
        ASSERT_TRUE(overview->isChecked());
        dialog.findChild<QCheckBox*>("graphLinkedOnly")->click();
        ASSERT_TRUE(get(dialog));
        EXPECT_EQ(get(dialog)->pos(), saved);
        overview->click();
        EXPECT_TRUE(dialog.findChild<QAbstractButton*>("graphCenter")->isVisible());
    });
    EXPECT_EQ(draft->document().originalBytes(), before);
    EXPECT_EQ(draft->revision(), version);
}

TEST_F(EntityGraphLayout, MovedPinCanStillConnectAtZoomAndUndoSeparately) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_relay"},{"origin","16 0 0"}},
        {{"classname","multi_manager"},{"origin","32 0 0"}}
    });
    ASSERT_TRUE(ids);
    const int sender = ids.value().first(), receiver = ids.value().last();
    const auto before = draft->document().originalBytes();
    graph(sender, [&](QDialog& dialog) {
        inspectNext(dialog, "", [](QDialog& picker) {
            picker.findChild<QLineEdit*>("graphPickSearch")->setText("multi_manager");
            picker.accept();
        });
        dialog.findChild<QPushButton*>("graphAdd")->click();
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* pin = dialog.findChild<QAbstractButton*>("graphPin");
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        ASSERT_TRUE(pin && center && board && pin->isVisible());
        slide(pin, {310,-110});
        scrollAt(board, board->rect().center(), -2);
        const auto pinned = pin->pos();
        slide(pin, {18,24}, Qt::MiddleButton);
        EXPECT_EQ(pin->pos(), pinned + QPoint(18,24));
        const auto start = QPoint(center->width()-8, center->height()/2);
        const auto end = center->mapFromGlobal(pin->mapToGlobal(QPoint(7,pin->height()/2)));
        QTest::mousePress(center, Qt::LeftButton, {}, start);
        QMouseEvent move(QEvent::MouseMove, end, center->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(center, &move);
        QTest::mouseRelease(center, Qt::LeftButton, {}, end);
        ASSERT_FALSE(draft->firstValue(receiver,"targetname").isEmpty());
        EXPECT_EQ(draft->firstValue(sender,"target"), draft->firstValue(receiver,"targetname"));
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        undo->click();
        ASSERT_TRUE(pin->isVisible());
        EXPECT_EQ(pin->pos(), pinned + QPoint(18,24));
        EXPECT_EQ(draft->document().originalBytes(), before);
        const auto version = draft->revision();
        undo->click();
        EXPECT_EQ(draft->revision(), version);
        EXPECT_NE(pin->pos(), pinned + QPoint(18,24));
    });
}

TEST(EntityGraphLayoutCore, ReopenedMapRemapsStableIdsAndRejectsDifferentContents) {
    using namespace graph_layout;
    MapDraft map(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(map.createPoint(map.revision(), {{"classname","light"},{"origin","4 8 16"}}));
    ASSERT_TRUE(map.removeEntity(1));
    Preferences p;
    p.focus = 2;
    p.pins = {3};
    p.layout.positions["i/2/3/1"] = QPointF(15.5, -9.25);
    p.layout.positions["a/3"] = QPointF(80,40);
    p.layout.groups.append({"控制","测试",{2,3},2,true});
    p.layout.locked.insert(3);
    const auto bytes = encode(p, map);
    MapDraft reopened(MapDocument::parse(map.document().originalBytes()).value());
    const auto recovered = decode(bytes, reopened);
    EXPECT_EQ(recovered.focus, 1);
    ASSERT_EQ(recovered.layout.groups.size(),1);
    EXPECT_EQ(recovered.layout.groups.first().ids,(QList<int>{1,2}));
    EXPECT_TRUE(recovered.layout.groups.first().folded);
    EXPECT_EQ(recovered.layout.locked,QSet<int>{2});
    EXPECT_EQ(recovered.pins, QList<int>{2});
    EXPECT_EQ(recovered.layout.positions.value("i/1/2/1"), QPointF(15.5,-9.25));
    EXPECT_EQ(recovered.layout.positions.value("a/2"), QPointF(80,40));
    ASSERT_TRUE(reopened.removeEntity(2));
    EXPECT_TRUE(decode(bytes,reopened).layout.positions.isEmpty());
    EXPECT_TRUE(decode("{broken",reopened).layout.positions.isEmpty());
}

using EntityGraphSelect = EntityGraphCreate;

void selectArea(QWidget* board, QPoint start, QPoint end, Qt::KeyboardModifiers modifiers = {},
                std::function<void()> preview = {}) {
    QTest::mousePress(board, Qt::LeftButton, modifiers, start);
    for (auto point : {end + QPoint(1,1), end}) {
        QMouseEvent move(QEvent::MouseMove, point, board->mapToGlobal(point), Qt::NoButton, Qt::LeftButton, modifiers);
        QApplication::sendEvent(board, &move);
    }
    if (preview) preview();
    QTest::mouseRelease(board, Qt::LeftButton, modifiers, end);
}

TEST_F(EntityGraphSelect, PartialOverlapModifiersCancelGroupMoveAndPaste) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","8 8 8"},{"target","timer"}},
        {{"classname","multi_manager"},{"targetname","timer"},{"origin","32 8 8"},
         {"lamp","1.5"},{"lamp#1","3"},{"missing","4"}},
        {{"classname","light"},{"origin","64 8 8"},{"targetname","lamp"}}
    });
    ASSERT_TRUE(ids);
    const auto initial = draft->document().entities().size();
    const auto bytes = draft->document().originalBytes();
    graph(ids.value()[1], [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* status = dialog.findChild<QLabel*>("graphStatus");
        auto* in = dialog.findChild<QAbstractButton*>("graphIn");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        ASSERT_TRUE(board && status && in && center && out);
        const QPoint start(5,55), end(board->width()-6, board->height()-6);
        selectArea(board, start, center->pos() + QPoint(3,3));
        EXPECT_TRUE(status->text().contains("2"));
        selectArea(board, end, {out->x(),55}, Qt::ShiftModifier);
        EXPECT_TRUE(status->text().contains("3"));
        selectArea(board, end, {out->x(),55}, Qt::ControlModifier, [&] {
            EXPECT_TRUE(status->text().contains("2"));
        });
        EXPECT_TRUE(status->text().contains("2"));
        selectArea(board, start, end, {}, [&] {
            EXPECT_TRUE(status->text().contains("3"));
            EXPECT_TRUE(status->text().contains("Esc"));
            QTest::keyClick(board, Qt::Key_Escape);
        });
        EXPECT_TRUE(dialog.isVisible());
        EXPECT_TRUE(status->text().contains("2"));
        const auto a = in->pos(), b = center->pos(), c = out->pos();
        slide(center, {0,23});
        EXPECT_EQ(in->pos(), a + QPoint(0,23));
        EXPECT_EQ(center->pos(), b + QPoint(0,23));
        EXPECT_EQ(out->pos(), c);
        QTest::mouseClick(board, Qt::LeftButton, {}, start);
        EXPECT_FALSE(status->text().contains("2"));
        scrollAt(board, board->rect().center(), -2);
        slide(board, {18,-15}, Qt::MiddleButton);
        selectArea(board, center->pos()-QPoint(16,16), center->pos()+QPoint(4,4));
        EXPECT_TRUE(status->text().contains("1"));
        selectArea(board, start, end - QPoint(30,40), {}, [&] {
            EXPECT_TRUE(status->text().contains("3"));
            capture(dialog,"select-drag");
        });
        QTest::keyClick(board, Qt::Key_C, Qt::ControlModifier);
        EXPECT_EQ(draft->document().originalBytes(), bytes);
        inspectNext(dialog, "graphPasteDialog", [](QDialog& paste) {
            paste.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::keyClick(board, Qt::Key_V, Qt::ControlModifier);
        EXPECT_EQ(draft->document().entities().size(), initial + 3);
    });
}

TEST_F(EntityGraphSelect, BatchDeleteCleansLastOwnerAndRestoresNonAdjacentSelection) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","multi_manager"},{"origin","0 0 8"},{"bank","0"},{"bank#1","1.5"},{"other","3"}},
        {{"classname","light"},{"origin","0 0 16"},{"targetname","bank"}},
        {{"classname","trigger_auto"},{"origin","0 0 24"},{"target","bank"}},
        {{"classname","light"},{"origin","0 0 32"},{"targetname","bank"}},
        {{"classname","light"},{"origin","0 0 40"},{"targetname","other"}}
    });
    ASSERT_TRUE(ids);
    const auto& nodes = ids.value();
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    graph(nodes[2], [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        ASSERT_TRUE(board && out);
        selectArea(board, {out->x()-4,55}, {board->width()-3,board->height()-3});
        deleteMenu(dialog, out, [](QDialog& confirm) {
            auto* list = confirm.findChild<QListWidget*>("graphDeleteSelection");
            ASSERT_TRUE(list);
            EXPECT_EQ(list->count(), 2);
            EXPECT_EQ(confirm.findChild<QListWidget*>("graphDeleteNeighbours")->count(), 2);
            EXPECT_TRUE(confirm.findChild<QLabel*>("graphDeleteImpact")->text().contains("6"));
            QTest::keyClick(&confirm, Qt::Key_Escape);
        });
        EXPECT_EQ(draft->revision(), version);
        inspectNext(dialog, "graphDeleteDialog", [](QDialog& confirm) {
            confirm.findChild<QPushButton*>("graphConfirmDelete")->click();
        });
        QTest::keyClick(board, Qt::Key_Delete);
        ASSERT_EQ(draft->revision(), version + 1);
        EXPECT_EQ(draft->rowOfEntity(nodes[1]), -1);
        EXPECT_EQ(draft->rowOfEntity(nodes[3]), -1);
        EXPECT_TRUE(draft->firstValue(nodes[2], "target").isEmpty());
        EXPECT_EQ(managerOutputs(*draft, nodes[0]).size(), 1);
        EXPECT_EQ(draft->firstValue(nodes[0], "other"), "3");
        const auto after = draft->document().originalBytes();
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
        inspectNext(dialog, "graphDeleteDialog", [&](QDialog& confirm) {
            auto* list = confirm.findChild<QListWidget*>("graphDeleteSelection");
            ASSERT_TRUE(list && list->count()==2);
            EXPECT_TRUE(list->item(0)->text().startsWith("#" + QString::number(nodes[1]) + " "));
            EXPECT_TRUE(list->item(1)->text().startsWith("#" + QString::number(nodes[3]) + " "));
        });
        QTest::keyClick(board, Qt::Key_Delete);
        dialog.findChild<QPushButton*>("graphRedo")->click();
        EXPECT_EQ(draft->document().originalBytes(), after);
    });
}

TEST_F(EntityGraphSelect, MixedSelectionKeepsBrushesByDefaultAndSharedReferences) {
    const auto n = int(draft->document().entities().first().brushes.size());
    ASSERT_TRUE(draft->addBox({0,0,0},{16,16,16},"GRID"));
    const auto relay = draft->createPoint(draft->revision(),
        {{"classname","trigger_relay"},{"origin","0 0 16"},{"targetname","group"}});
    ASSERT_TRUE(relay);
    const auto door = draft->createGraphEntity(draft->revision(), "func_door", {}, {{0,n}}, relay.value());
    ASSERT_TRUE(door);
    const auto more = draft->createPoints(draft->revision(), {
        {{"classname","light"},{"origin","32 0 16"},{"targetname","group"}},
        {{"classname","trigger_auto"},{"origin","8 0 16"},{"target","group"}}
    });
    ASSERT_TRUE(more);
    const auto before = draft->document().originalBytes();
    graph(relay.value(), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(board && center);
        selectArea(board, {center->x()-8,55}, {board->width()-3,board->height()-3});
        inspectNext(dialog, "graphDeleteDialog", [](QDialog& confirm) {
            auto* retain = confirm.findChild<QRadioButton*>("graphKeepBrushes");
            ASSERT_TRUE(retain && retain->isChecked());
            EXPECT_TRUE(confirm.findChild<QLabel*>("graphDeleteImpact")->text().contains("2"));
            capture(confirm,"select-delete");
            confirm.findChild<QPushButton*>("graphConfirmDelete")->click();
        });
        QTest::keyClick(board, Qt::Key_Delete);
        EXPECT_EQ(draft->rowOfEntity(relay.value()), -1);
        EXPECT_EQ(draft->rowOfEntity(door.value()), -1);
        EXPECT_EQ(draft->document().entities().first().brushes.size(), n+1);
        EXPECT_EQ(draft->firstValue(more.value()[1],"target"), "group");
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_EQ(draft->document().originalBytes(), before);
    });
}

TEST_F(EntityGraphSelect, OverviewSelectsMiniaturesAndSkipsWorld) {
    const auto count = draft->document().entities().size()-1;
    const auto revision = draft->revision();
    graph(draft->entityIdAt(2), [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* all = dialog.findChild<QPushButton*>("graphOverview");
        ASSERT_TRUE(board && all);
        all->click();
        EXPECT_EQ(dialog.findChild<QComboBox*>("graphMatches")->count(),0);
        EXPECT_FALSE(dialog.findChild<QPushButton*>("graphLocate")->isEnabled());
        capture(dialog,"linked-empty");
        dialog.findChild<QCheckBox*>("graphLinkedOnly")->click();
        scrollAt(board, board->rect().center(), -16);
        slide(board, {-17,12}, Qt::MiddleButton);
        selectArea(board, {board->width()-2,board->height()-2}, {2,50});
        bool confirmed = false;
        inspectNext(dialog, "graphDeleteDialog", [&](QDialog& confirm) {
            confirmed = true;
            auto* list = confirm.findChild<QListWidget*>("graphDeleteSelection");
            ASSERT_TRUE(list);
            EXPECT_EQ(list->count(), count);
            for (int i=0; i<list->count(); ++i)
                EXPECT_FALSE(list->item(i)->text().contains("worldspawn"));
        });
        QTest::keyClick(board, Qt::Key_Delete);
        EXPECT_TRUE(confirmed);
        EXPECT_EQ(draft->revision(), revision);
    });
}

TEST(EntityGraphSelectCore, InvalidMemberOrFieldLeavesBatchUntouched) {
    MapDraft map(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(map.addBox({0,0,0},{16,16,16},"GRID"));
    auto door = map.createGraphEntity(map.revision(), "func_door", {}, {{0,0}});
    auto point = map.createPoint(map.revision(), {{"classname","light"},{"origin","0 0 8"}});
    ASSERT_TRUE(point && door);
    const QSet<int> ids{point.value(),door.value()};
    const auto before = map.document().originalBytes();
    const auto version = map.revision();
    EXPECT_FALSE(map.removeGraphEntities(version-1, ids, true, {}));
    EXPECT_FALSE(map.removeGraphEntities(version, {}, true, {}));
    EXPECT_FALSE(map.removeGraphEntities(version, ids | QSet<int>{0}, false, {}));
    EXPECT_FALSE(map.removeGraphEntities(version, ids | QSet<int>{999}, true, {}));
    EXPECT_FALSE(map.removeGraphEntities(version, ids, true, {{PairAction::Remove,0,999,{},{}}}));
    EXPECT_EQ(map.document().originalBytes(), before);
    EXPECT_EQ(map.revision(), version);
    ASSERT_TRUE(map.removeGraphEntities(version, ids, false, {}));
    EXPECT_EQ(map.document().entities().size(),1);
    EXPECT_TRUE(map.document().entities().first().brushes.isEmpty());
    ASSERT_TRUE(map.undo());
    EXPECT_EQ(map.document().originalBytes(), before);
}

class MapEntityChain : public ::testing::Test {
  protected:
    QTemporaryDir dir;
    EntityStudio studio;
    MapEditor editor{studio, nullptr, dir.path()};
    QMenu edit;
    MapDraft* draft{};
    int timer{}, door{};
    QWidget* top{};
    void SetUp() override {
        ASSERT_TRUE(dir.isValid());
        QFile file(dir.filePath("chain.map"));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
        file.close();
        editor.addBrushActions(&edit);
        studio.documentChanged = [&] { editor.refresh(); };
        ASSERT_TRUE(studio.openMap(file.fileName()));
        draft = studio.activeDraft();
        ASSERT_TRUE(draft);
        auto points = draft->createPoints(draft->revision(), {
            {{"classname","trigger_relay"},{"origin","-128 0 0"},{"target","clock"}},
            {{"classname","multi_manager"},{"origin","0 0 0"},{"targetname","clock"},{"gate","0"},{"gate#1","2.5"}},
            {{"classname","light"},{"origin","0 256 0"}}
        });
        ASSERT_TRUE(points);
        timer = points.value()[1];
        ASSERT_TRUE(draft->addBox({128,0,0},{144,32,64},"GRID"));
        ASSERT_TRUE(draft->addBox({144,0,0},{160,32,64},"GRID"));
        auto made = draft->createGraphEntity(draft->revision(),"func_door",{},{{0,0},{0,1}});
        ASSERT_TRUE(made);
        door = made.value();
        ASSERT_TRUE(draft->apply(draft->revision(),{{PairAction::Append,door,0,"targetname","gate"}}));
        ASSERT_TRUE(draft->addBox({256,0,0},{288,32,64},"GRID"));
        studio.refreshDraft();
        editor.resize(1160,760);
        editor.show();
        QApplication::processEvents();
        top = editor.findChild<QWidget*>("topView");
        ASSERT_TRUE(top);
        editor.findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    }
    QMenu* context(QWidget* pane, int id) {
        editor.locateEntity(id,true);
        pane->setFocus();
        QApplication::processEvents();
        QTest::mouseClick(pane,Qt::RightButton,{},pane->rect().center());
        return qobject_cast<QMenu*>(QApplication::activePopupWidget());
    }
};

TEST_F(MapEntityChain, RightClickDoorSavesWholeChainWithoutGraphAndSkipsWorld) {
    const auto before = draft->document().originalBytes();
    auto* world = context(top,draft->entityIdAt(0));
    ASSERT_TRUE(world);
    EXPECT_FALSE(world->findChild<QAction*>("mapCopyChain"));
    EXPECT_FALSE(world->findChild<QAction*>("mapSaveKit"));
    world->close();
    auto* view = editor.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    auto* menu = context(view,door);
    ASSERT_TRUE(menu);
    auto* save = menu->findChild<QAction*>("mapSaveKit");
    ASSERT_TRUE(save && menu->findChild<QAction*>("mapCopyChain"));
    menu->setActiveAction(save);
    capture(*menu,"map-chain");
    inspectNext(editor,"graphSaveKitDialog",[&](QDialog& dialog) {
        EXPECT_FALSE(editor.findChild<QWidget*>("graphBoard"));
        auto* scope = dialog.findChild<QComboBox*>("graphKitScope");
        auto* members = dialog.findChild<QListWidget*>("graphKitMembers");
        ASSERT_TRUE(scope && members);
        ASSERT_EQ(scope->count(),3);
        for (int i=0; i<3; ++i) {
            scope->setCurrentIndex(i);
            int included = 0;
            for (int row=0; row<members->count(); ++row)
                if (members->item(row)->flags().testFlag(Qt::ItemIsEnabled)) ++included;
            EXPECT_EQ(included,i+1);
        }
        dialog.findChild<QLineEdit*>("graphKitName")->setText("Gate");
        capture(dialog,"save-chain");
        if (QGuiApplication::platformName() != "offscreen") {
            auto* preview = dialog.findChild<QWidget*>("kitPreview");
            ASSERT_TRUE(preview);
            EXPECT_EQ(preview->property("renderer").toString(),"Vulkan");
        }
        dialog.findChild<QPushButton*>("graphKitConfirm")->click();
    });
    QTest::keyClick(menu,Qt::Key_Return);
    const auto stored = editor.entityLibrary().storedShape("Gate");
    ASSERT_TRUE(stored);
    const auto doc = MapDocument::parse(stored.value().bytes);
    ASSERT_TRUE(doc);
    ASSERT_EQ(doc.value().entities().size(),4);
    EXPECT_TRUE(doc.value().entities().first().brushes.isEmpty());
    EXPECT_EQ(doc.value().entities().last().brushes.size(),2);
    EXPECT_TRUE(stored.value().bytes.contains("gate#1"));
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(MapEntityChain, RightClickPointCopiesBothDirectionsAndPastesIndependentChains) {
    if (QGuiApplication::platformName() != "offscreen") GTEST_SKIP() << "Uses the isolated clipboard";
    const auto before = draft->document().originalBytes();
    auto* menu = context(top,timer);
    ASSERT_TRUE(menu);
    auto* copy = menu->findChild<QAction*>("mapCopyChain");
    ASSERT_TRUE(copy);
    menu->setActiveAction(copy);
    QTest::keyClick(menu,Qt::Key_Return);
    const auto bytes = QApplication::clipboard()->mimeData()->data(mapChainMime);
    ASSERT_TRUE(bytes.contains("gate#1") && bytes.contains("trigger_relay") && bytes.contains("func_door"));
    EXPECT_FALSE(bytes.contains("light"));
    EXPECT_EQ(draft->document().originalBytes(),before);
    ASSERT_FALSE(editor.findChild<QWidget*>("graphBoard"));
    for (int n=1; n<=2; ++n) {
        SCOPED_TRACE(n);
        const int row = int(draft->document().entities().size());
        editor.activateWindow();
        QApplication::processEvents();
        top->setFocus();
        auto* paste = edit.findChild<QAction*>("pasteBrush");
        ASSERT_TRUE(paste && paste->isEnabled());
        ASSERT_TRUE(top->hasFocus());
        QTest::keyClick(top,Qt::Key_V,Qt::ControlModifier);
        ASSERT_FALSE(paste->isEnabled());
        auto pos = top->rect().center()+QPoint(32*n,32);
        QTest::mouseMove(top,pos);
        QTest::mouseClick(top,Qt::LeftButton,{},pos);
        ASSERT_EQ(draft->document().entities().size(),row+3);
        const auto suffix = QString("_copy%1").arg(n);
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(row),"target"),"clock"+suffix);
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(row+1),"targetname"),"clock"+suffix);
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(row+1),"gate"+suffix+"#1"),"2.5");
        EXPECT_EQ(draft->firstValue(draft->entityIdAt(row+2),"targetname"),"gate"+suffix);
        EXPECT_EQ(draft->document().entities().last().brushes.size(),2);
    }
    // A placed assembly remains selected, including its two points and both brushes.
    QTest::mouseClick(top,Qt::RightButton,{},top->rect().center());
    auto* group = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(group);
    auto* save = group->findChild<QAction*>("mapSaveKit");
    ASSERT_TRUE(save);
    group->setActiveAction(save);
    inspectNext(editor,"graphSaveKitDialog",[](QDialog& dialog) {
        EXPECT_EQ(dialog.findChild<QListWidget*>("graphKitMembers")->count(),3);
        EXPECT_EQ(dialog.findChild<QComboBox*>("graphKitScope")->count(),1);
        dialog.reject();
    });
    QTest::keyClick(group,Qt::Key_Return);
    EXPECT_EQ(QApplication::clipboard()->mimeData()->data(mapChainMime),bytes);
    editor.undo(false);
    editor.undo(false);
    EXPECT_EQ(draft->document().originalBytes(),before);
    inspectNext(editor,"specialPasteDialog",[](QDialog& dialog) {
        EXPECT_EQ(dialog.findChild<QSpinBox*>("pasteCopies")->maximum(),1);
        dialog.findChild<QDoubleSpinBox*>("pasteOffsetX")->setValue(512);
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    edit.findChild<QAction*>("specialPaste")->trigger();
    EXPECT_EQ(draft->document().entities().size(),8);
    EXPECT_EQ(draft->firstValue(draft->entityIdAt(6),"gate_copy1#1"),"2.5");
    editor.undo(false);
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(MapEntityChain, StaleMenuCannotReplaceClipboardOrSave) {
    if (QGuiApplication::platformName() != "offscreen") GTEST_SKIP() << "Uses the isolated clipboard";
    QApplication::clipboard()->setText("untouched");
    auto* menu = context(top,timer);
    ASSERT_TRUE(menu);
    auto* copy = menu->findChild<QAction*>("mapCopyChain");
    auto* save = menu->findChild<QAction*>("mapSaveKit");
    ASSERT_TRUE(copy && save);
    ASSERT_TRUE(draft->addBox({384,0,0},{400,32,64},"GRID"));
    copy->trigger();
    EXPECT_EQ(QApplication::clipboard()->text(),"untouched");
    inspectNext(editor,"graphSaveKitDialog",[](QDialog&) { FAIL() << "Stale chain"; });
    save->trigger();
    menu->close();
    EXPECT_FALSE(prepareMapChain("not a map",*draft,studio.catalog()));
    EXPECT_FALSE(prepareMapChain(draft->document().originalBytes(),*draft,studio.catalog()));
}

using EntityGraphSave = EntityGraphCreate;

TEST_F(EntityGraphSave, MarqueeScopeIncludesBothDirectionsCyclesAndShortcutCancel) {
    const auto ids = draft->createPoints(draft->revision(), {
        {{"classname","trigger_auto"},{"origin","8 8 8"},{"target","clock"}},
        {{"classname","multi_manager"},{"targetname","clock"},{"origin","32 8 8"},
         {"relay","1.5"},{"relay#1","3"},{"missing","4"}},
        {{"classname","trigger_relay"},{"origin","64 8 8"},{"targetname","relay"},{"target","door"}},
        {{"classname","trigger_relay"},{"origin","96 8 8"},{"targetname","door"},{"target","relay"}},
        {{"classname","light"},{"origin","128 8 8"},{"targetname","unused"}}
    });
    ASSERT_TRUE(ids);
    const auto before = draft->document().originalBytes();
    const auto revision = draft->revision();
    graph(ids.value()[1], [&](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* save = dialog.findChild<QPushButton*>("graphSaveKit");
        ASSERT_TRUE(board && center && save && !save->isEnabled());
        selectArea(board,{4,55},center->geometry().center());
        ASSERT_TRUE(save->isEnabled());
        bool opened = false;
        copyMenu(dialog,*center,"graphSaveKitAction",[&](QDialog& picker) {
            opened = true;
            auto* scope = picker.findChild<QComboBox*>("graphKitScope");
            auto* members = picker.findChild<QListWidget*>("graphKitMembers");
            auto* ok = picker.findChild<QPushButton*>("graphKitConfirm");
            auto* name = picker.findChild<QLineEdit*>("graphKitName");
            auto* usage = picker.findChild<QLineEdit*>("graphKitDescription");
            ASSERT_TRUE(scope && members && name && usage && ok);
            EXPECT_FALSE(ok->isEnabled());
            EXPECT_EQ(scope->count(),3);
            EXPECT_TRUE(scope->itemText(0).contains("2"));
            EXPECT_TRUE(scope->itemText(1).contains("3"));
            EXPECT_TRUE(scope->itemText(2).contains("4"));
            ASSERT_EQ(members->count(),3);
            EXPECT_FALSE(members->item(2)->flags() & Qt::ItemIsEnabled);
            name->setText("定时开门");
            usage->setText("自动触发后，分两次启动中继。");
            EXPECT_TRUE(ok->isEnabled());
            capture(picker,"save-scope");
            scope->setCurrentIndex(2);
            EXPECT_EQ(members->count(),4);
            EXPECT_FALSE(members->findItems("unused",Qt::MatchContains).size());
            picker.reject();
        },"graphSaveKitDialog");
        ASSERT_TRUE(opened && save->isEnabled());
        ASSERT_TRUE(QTest::qWaitFor([&] { return dialog.isActiveWindow(); }));
        board->setFocus();
        bool shortcut = false;
        QTimer::singleShot(240,&dialog,[&] {
            auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!modal || modal==&dialog) return;
            shortcut = modal->objectName()=="graphSaveKitDialog";
            modal->reject();
        });
        QTest::keyClick(board,Qt::Key_S,Qt::ControlModifier|Qt::ShiftModifier);
        EXPECT_TRUE(QTest::qWaitFor([&] { return shortcut; },1000));
        QTest::mouseClick(board,Qt::LeftButton,{},QPoint(4,55));
        EXPECT_FALSE(save->isEnabled());
        copyMenu(dialog,*center,"graphSaveKitAction",[](QDialog& picker) {
            auto* scope = picker.findChild<QComboBox*>("graphKitScope");
            ASSERT_TRUE(scope);
            EXPECT_TRUE(scope->itemText(0).contains("1"));
            EXPECT_TRUE(scope->itemText(1).contains("3"));
        },"graphSaveKitDialog");
    });
    EXPECT_EQ(draft->revision(),revision);
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST(EntityGraphSaveCore, MixedSnapshotMetadataPlacementAndNameConflicts) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    ShapeLibrary library(QDir(tmp.path()));
    const QByteArray empty = "{\n\"classname\" \"worldspawn\"\n}\n";
    MapDraft source(MapDocument::parse(empty).value());
    ASSERT_TRUE(source.addBox({0,0,0},{16,16,32},"GRID"));
    ASSERT_TRUE(source.addBox({16,0,0},{32,16,32},"GRID"));
    auto points = source.createPoints(source.revision(),{
        {{"classname","light"},{"origin","4 8 8"}},
        {{"classname","multi_manager"},{"origin","8 8 8"},{"gate","0.5"},{"gate#1","2.5"},{"outside","1"}},
        {{"classname","light"},{"origin","64 8 8"}}
    });
    ASSERT_TRUE(points);
    const auto door = source.createGraphEntity(source.revision(),"func_door",{},{{0,0},{0,1}});
    ASSERT_TRUE(door);
    const int m = points.value()[1], d = door.value();
    ASSERT_TRUE(source.apply(source.revision(),{{PairAction::Append,d,0,"targetname","gate"}}));
    const auto before = source.document().originalBytes();
    GraphKitSelection selection;
    selection.ids = selection.connected = {m,d};
    selection.view.focus = m;
    selection.view.pins = {d,points.value()[0]};
    selection.view.layout.overview = true;
    selection.view.layout.groups.append({"机关","门",{m,d,points.value()[0]},1,true});
    selection.view.layout.locked = {d,points.value()[0]};
    selection.view.layout.positions["a/"+QString::number(m)] = {-200,50};
    selection.view.layout.positions["a/"+QString::number(points.value()[0])] = {250,-90};
    selection.view.layout.positions[QString("o/%1/%2/2").arg(m).arg(d)] = {200,15};
    QWidget parent;
    inspectNext(parent,"graphSaveKitDialog",[](QDialog& picker) {
        picker.findChild<QLineEdit*>("graphKitName")->setText("Gate");
        picker.findChild<QLineEdit*>("graphKitDescription")->setText("两段延迟");
        picker.findChild<QPushButton*>("graphKitConfirm")->click();
    });
    EXPECT_EQ(saveGraphKit(parent,library,source,{},selection,[]{return true;}),"Gate");
    EXPECT_EQ(source.document().originalBytes(),before);
    const auto stored = library.storedShape("Gate");
    ASSERT_TRUE(stored);
    const auto& meta = stored.value().kitMetadata;
    EXPECT_EQ(kitDescription(meta),"两段延迟");
    EXPECT_FALSE(stored.value().bytes.contains("GAMS-KIT"));
    EXPECT_EQ(stored.value().bytes.count("\"classname\""),3);
    const auto prefs = kitGraphLayout(meta,{10,13});
    EXPECT_EQ(prefs.focus,10);
    ASSERT_EQ(prefs.layout.groups.size(),1);
    EXPECT_EQ(prefs.layout.groups.first().ids,(QList<int>{10,13}));
    EXPECT_EQ(prefs.layout.locked,QSet<int>{13});
    EXPECT_EQ(prefs.pins,QList<int>{13});
    EXPECT_EQ(prefs.layout.positions.size(),2);
    EXPECT_EQ(prefs.layout.positions.value("o/10/13/2"),QPointF(200,15));
    EXPECT_TRUE(kitGraphLayout(meta,{1}).layout.positions.isEmpty());
    EXPECT_TRUE(kitGraphLayout("bad",{1,2}).layout.positions.isEmpty());
    MapDraft dest(MapDocument::parse(empty).value());
    ASSERT_TRUE(dest.createPoints(dest.revision(),{
        {{"classname","light"},{"origin","0 0 0"},{"targetname","kz_gate"}},
        {{"classname","multi_manager"},{"origin","0 0 8"},{"kz_2_gate#1","0"}}
    }));
    auto kit = prepareKit(dest.document(),{EntityKit::Saved,"kz"},stored.value().bytes);
    ASSERT_TRUE(kit);
    EXPECT_EQ(kit.value().prefix,"kz_3");
    const auto baseline = dest.document().originalBytes();
    const auto placed = kit.value().clip.pasteSeries(dest,{1,{32,16,0}});
    ASSERT_TRUE(placed);
    const int timer = dest.entityIdAt(3), gate = dest.entityIdAt(4);
    EXPECT_EQ(dest.firstValue(timer,"origin"),"40 24 8");
    EXPECT_EQ(dest.firstValue(timer,"kz_3_gate"),"0.5");
    EXPECT_EQ(dest.firstValue(timer,"kz_3_gate#1"),"2.5");
    EXPECT_EQ(dest.firstValue(timer,"outside"),"1");
    EXPECT_EQ(dest.firstValue(gate,"targetname"),"kz_3_gate");
    EXPECT_EQ(dest.document().entities().at(4).brushes.size(),2);
    QSettings settings(tmp.filePath("test.ini"),QSettings::IniFormat);
    graph_layout::Preferences existing;
    existing.layout.positions["a/1"] = {5,6};
    const auto key = graph_layout::key(dest);
    settings.setValue(key,graph_layout::encode(existing,dest));
    applyKitLayout(settings,dest,meta,placed.value());
    const auto restored = graph_layout::decode(settings.value(key).toByteArray(),dest);
    ASSERT_EQ(restored.layout.groups.size(),1);
    EXPECT_EQ(restored.layout.groups.first().ids,(QList<int>{timer,gate}));
    EXPECT_TRUE(restored.layout.groups.first().folded);
    EXPECT_EQ(restored.layout.locked,QSet<int>{gate});
    EXPECT_EQ(restored.layout.positions.value("a/1"),QPointF(5,6));
    EXPECT_EQ(restored.layout.positions.value("a/3"),QPointF(-200,50));
    EXPECT_EQ(restored.layout.positions.value("o/3/4/2"),QPointF(200,15));
    ASSERT_TRUE(dest.undo());
    EXPECT_EQ(dest.document().originalBytes(),baseline);
}

TEST(EntityGraphSaveCore, DuplicateAndStaleSaveLeaveLibraryUntouched) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    ShapeLibrary library(QDir(tmp.path()));
    const auto source = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"light\"\n\"origin\" \"4 8 12\"\n}\n");
    ASSERT_TRUE(source);
    MapDraft draft(source.value());
    const auto original = BrushClipboard::readAssembly(source.value().originalBytes());
    ASSERT_TRUE(original && library.saveFragment("existing",original.value()));
    GraphKitSelection selection;
    selection.ids = selection.connected = {1};
    QWidget parent;
    bool current = true;
    inspectNext(parent,"graphSaveKitDialog",[&](QDialog& picker) {
        auto* name = picker.findChild<QLineEdit*>("graphKitName");
        auto* error = picker.findChild<QLabel*>("graphKitError");
        auto* ok = picker.findChild<QPushButton*>("graphKitConfirm");
        name->setText("existing");
        ok->click();
        EXPECT_TRUE(picker.isVisible() && !error->text().isEmpty());
        name->setText("invalid/name");
        ok->click();
        EXPECT_TRUE(picker.isVisible() && !error->text().isEmpty());
        name->setText("new");
        current = false;
        ok->click();
        EXPECT_FALSE(ok->isEnabled());
        EXPECT_TRUE(picker.isVisible() && !error->text().isEmpty());
    });
    EXPECT_TRUE(saveGraphKit(parent,library,draft,{},selection,[&]{return current;}).isEmpty());
    EXPECT_EQ(library.savedNames(),QStringList{"existing"});
    EXPECT_EQ(library.readEntry("existing").value(),original.value().bytes());
    EXPECT_TRUE(library.storedShape("existing").value().kitMetadata.isEmpty());
}
} // namespace
} // namespace gams
