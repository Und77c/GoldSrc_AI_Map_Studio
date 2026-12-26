#include <gtest/gtest.h>
#include "apps/desktop/window.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/viewport_layout.h"
#include <QMdiSubWindow>
#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QKeySequenceEdit>
#include <QPushButton>
#include <QLineEdit>
#include <QTableWidget>
#include <QTabWidget>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

namespace gams {
namespace {
void configure(Window& window, const std::function<void(QDialog&)>& inspect) {
    auto* action = window.findChild<QAction*>("configureShortcuts");
    ASSERT_TRUE(action);
    bool visited = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        visited = true;
        auto* tabs = dialog->findChild<QTabWidget*>("configurationTabs");
        ASSERT_TRUE(tabs && tabs->tabText(tabs->currentIndex()) == "快捷键");
        inspect(*dialog);
    });
    action->trigger();
    EXPECT_TRUE(visited);
}

TEST(EditorShortcuts, RemapCenterFrom2DAndRememberAcrossMaps) {
    Window second;
    Window window;
    window.resize(1200, 800);
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft->addBox({400, 0, 0}, {464, 64, 64}, "GRID"));
    studio->refreshDraft();
    editor->locateEntity(draft->entityIdAt(0), false);
    const auto before = draft->document().originalBytes();
    auto* center = window.findChild<QAction*>("centerSelection3D");
    ASSERT_TRUE(center && center->shortcut() == QKeySequence("Ctrl+3"));
    configure(window, [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("shortcutTable");
        auto* input = dialog.findChild<QKeySequenceEdit*>("shortcutInput");
        ASSERT_TRUE(input && table && table->rowCount() >= 35);
        RecordProperty("commands", table->rowCount());
        QSet<QString> ids;
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto id = table->item(row, 0)->data(Qt::UserRole).toString();
            EXPECT_FALSE(ids.contains(id)) << id.toStdString();
            ids.insert(id);
        }
        for (auto id : {"selectTool", "cameraTool", "saveEditorMap", "selectionProperties", "toggle_mapFilterDock"})
            EXPECT_TRUE(ids.contains(id)) << id;
        EXPECT_EQ(table->item(0, 0)->data(Qt::UserRole).toString(), "centerSelection3D");
        EXPECT_EQ(input->keySequence(), QKeySequence("Ctrl+3"));
        input->setFocus();
        QTest::keyClick(input, Qt::Key_F);
        ASSERT_TRUE(QTest::qWaitFor([&] { return input->keySequence() == QKeySequence("F"); }));
        EXPECT_EQ(center->shortcut(), QKeySequence("Ctrl+3"));
        auto* buttons = dialog.findChild<QDialogButtonBox*>();
        buttons->button(QDialogButtonBox::Apply)->click();
        EXPECT_EQ(center->shortcut(), QKeySequence("F"));
        EXPECT_EQ(second.findChild<QAction*>("centerSelection3D")->shortcut(), QKeySequence("F"));
        const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog.grab().save(QDir(dir).filePath("shortcuts.png")));
        input->setKeySequence(QKeySequence("Ctrl+Alt+J"));
        buttons->button(QDialogButtonBox::Cancel)->click();
    });
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    window.activateWindow();
    top->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return window.isActiveWindow(); }));
    editor->setPerspectivePose({1000, 1000, 200}, 0, 0, 90);
    const auto old = camera->grab().toImage();
    QSignalSpy fired(center, &QAction::triggered);
    QTest::keyClick(top, Qt::Key_3, Qt::ControlModifier);
    EXPECT_EQ(fired.size(), 0);
    QTest::keyClick(top, Qt::Key_F);
    EXPECT_EQ(fired.size(), 1);
    EXPECT_NE(old, camera->grab().toImage());
    EXPECT_EQ(draft->document().originalBytes(), before);
    Window reopened;
    EXPECT_EQ(reopened.findChild<QAction*>("centerSelection3D")->shortcut(), QKeySequence("F"));
}

TEST(EditorShortcuts, WorkspaceUsesReassignedKeyInEachDocument) {
    MapWorkspace host;
    host.resize(1240, 820);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    auto* first = host.activeDocument();
    ASSERT_TRUE(first);
    auto second = host.open([](Window&) -> Result<bool> { return true; });
    ASSERT_TRUE(second);
    configure(*second.value(), [&](QDialog& dialog) {
        auto* input = dialog.findChild<QKeySequenceEdit*>("shortcutInput");
        ASSERT_TRUE(input);
        input->setFocus();
        QTest::keyClick(input, Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        EXPECT_EQ(input->keySequence(), QKeySequence("Ctrl+Alt+J"));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    for (auto* doc : {first, second.value()}) {
        host.activate(doc);
        host.activateWindow();
        auto* target = doc->findChild<QAction*>("centerSelection3D");
        auto* editor = static_cast<MapEditor*>(doc->findChild<QWidget*>("mapEditor"));
        auto* view = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
        ASSERT_TRUE(target && view);
        ASSERT_EQ(target->shortcut(), QKeySequence("Ctrl+Alt+J"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return host.isActiveWindow() && host.activeDocument() == doc && view->isVisible(); }));
        view->setFocus();
        ASSERT_TRUE(QTest::qWaitFor([&] { return view->hasFocus(); }, 2000));
        QSignalSpy fired(target, &QAction::triggered);
        QTest::keyClick(view, Qt::Key_J, Qt::ControlModifier | Qt::AltModifier);
        EXPECT_EQ(fired.size(), 1);
    }
}

TEST(EditorShortcuts, RejectConflictsAndRestoreClearedBinding) {
    Window window;
    auto* center = window.findChild<QAction*>("centerSelection3D");
    configure(window, [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("shortcutTable");
        auto* input = dialog.findChild<QKeySequenceEdit*>("shortcutInput");
        auto* status = dialog.findChild<QLabel*>("shortcutStatus");
        auto* buttons = dialog.findChild<QDialogButtonBox*>();
        ASSERT_TRUE(table && input && status && buttons);
        for (const auto* key : {"Ctrl+E", "Ctrl+S", "Ctrl+1", "Ctrl+Shift+3", "F5", "G", "Shift+B"}) {
            input->setKeySequence(QKeySequence(key));
            EXPECT_TRUE(status->text().contains("冲突")) << key;
            buttons->button(QDialogButtonBox::Apply)->click();
            EXPECT_EQ(center->shortcut(), QKeySequence("Ctrl+3"));
        }
        dialog.findChild<QPushButton*>("resetShortcut")->click();
        EXPECT_EQ(input->keySequence(), QKeySequence("Ctrl+3"));
        auto* search = dialog.findChild<QLineEdit*>("shortcutSearch");
        search->setText("Ctrl+E");
        ASSERT_EQ(table->currentRow(), 1);
        dialog.findChild<QPushButton*>("clearShortcut")->click();
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    auto* center2d = window.findChild<QAction*>("centerSelection2D");
    EXPECT_TRUE(center2d->shortcut().isEmpty());
    Window reopened;
    EXPECT_TRUE(reopened.findChild<QAction*>("centerSelection2D")->shortcut().isEmpty());
    configure(reopened, [&](QDialog& dialog) {
        dialog.findChild<QPushButton*>("resetAllShortcuts")->click();
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(center2d->shortcut(), QKeySequence("Ctrl+E"));
}

TEST(EditorShortcuts, ReassignReleasedKeyWithoutChangingViewportScope) {
    Window window;
    auto* block = window.findChild<QAction*>("blockTool");
    auto* center = window.findChild<QAction*>("centerSelection3D");
    ASSERT_TRUE(block && center);
    configure(window, [&](QDialog& dialog) {
        auto* table = dialog.findChild<QTableWidget*>("shortcutTable");
        auto* input = dialog.findChild<QKeySequenceEdit*>("shortcutInput");
        auto* search = dialog.findChild<QLineEdit*>("shortcutSearch");
        ASSERT_TRUE(table && input && search);
        search->setText("no-such-binding");
        EXPECT_FALSE(input->isEnabled());
        search->setText("Shift+B");
        ASSERT_GE(table->currentRow(), 0);
        EXPECT_EQ(table->item(table->currentRow(), 0)->data(Qt::UserRole).toString(), "blockTool");
        input->setKeySequence(QKeySequence("Ctrl+Alt+B"));
        search->setText("三维视图居中");
        ASSERT_EQ(table->currentRow(), 0);
        input->setKeySequence(QKeySequence("Shift+B"));
        dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    EXPECT_EQ(block->shortcutContext(), Qt::WidgetShortcut);
    EXPECT_EQ(block->shortcut(), QKeySequence("Ctrl+Alt+B"));
    EXPECT_TRUE(block->toolTip().contains("Ctrl+Alt+B"));
    EXPECT_EQ(center->shortcut(), QKeySequence("Shift+B"));
}
}
}
