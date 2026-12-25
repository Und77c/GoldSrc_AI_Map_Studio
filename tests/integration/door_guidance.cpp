#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/viewport_layout.h"
#include <QAction>
#include <QMdiSubWindow>
#include <QProgressBar>
#include <QScopeGuard>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
class DoorGuidance : public ::testing::Test {
  protected:
    MapDraft draft{MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value()};
    QWidget host;
    DoorLessonInput input;
    DoorLesson lesson{&host, [this] { refresh(); }, {}};
    QComboBox* buttons = lesson.findChild<QComboBox*>("lessonButtonChoice");
    QComboBox* doors = lesson.findChild<QComboBox*>("lessonDoorChoice");
    QLabel* task = lesson.findChild<QLabel*>("lessonTask");
    QLabel* plan = lesson.findChild<QLabel*>("lessonPlan");
    QProgressBar* progress = lesson.findChild<QProgressBar*>("lessonProgress");
    int source{}, destination{}, other{};
    void refresh() { lesson.present(draft, input); }
    void SetUp() override {
        ASSERT_TRUE(buttons && doors && task && plan && progress);
        for (int* id : {&source, &destination, &other}) {
            ASSERT_TRUE(draft.addBox({0,0,0}, {16,16,32}, "GRID"));
            auto converted = gams::fixtures::bindBrush(draft, 0, 0, id == &source ? "func_button" : "func_door");
            ASSERT_TRUE(converted);
            *id = converted.value().first;
        }
        input.selecting = true;
        lesson.show();
        lesson.guideConnection(draft, source, -1);
        refresh();
    }
};

TEST_F(DoorGuidance, ExplicitPairNeverFollowsAnUnrelatedSelection) {
    EXPECT_EQ(buttons->currentData().toInt(), source);
    EXPECT_EQ(doors->currentData().toInt(), -1);
    EXPECT_TRUE(plan->text().isEmpty());
    doors->setCurrentIndex(doors->findData(destination));
    EXPECT_TRUE(plan->text().contains("door_1"));
    input.link = DoorConnection{source, other};
    input.canLink = input.mixed = true;
    refresh();
    EXPECT_EQ(doors->currentData().toInt(), destination);
    EXPECT_TRUE(task->text().contains("Ctrl+Q"));
    EXPECT_EQ(progress->value(), 2);
    input.link = DoorConnection{source, destination};
    refresh();
    EXPECT_EQ(progress->value(), 3);
    EXPECT_TRUE(task->text().contains("Ctrl+K"));
    EXPECT_TRUE(draft.firstValue(source, "target").isEmpty());
}

TEST_F(DoorGuidance, PreviewRetainsRawFieldsAndRecomputesAfterHistory) {
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, source, 0, "target", "<b>old</b>"},
                                              {PairAction::Append, destination, 0, "targetname", ""},
                                              {PairAction::Append, other, 0, "targetname", "DOOR_1"}}));
    const auto rev = draft.revision();
    const auto before = draft.document().originalBytes();
    refresh();
    doors->setCurrentIndex(doors->findData(destination));
    EXPECT_EQ(plan->textFormat(), Qt::PlainText);
    EXPECT_TRUE(plan->text().contains("空字符串") && plan->text().contains("<b>old</b>"));
    EXPECT_TRUE(plan->text().contains("覆盖") && plan->text().contains("door_2"));
    EXPECT_EQ(draft.revision(), rev);
    EXPECT_EQ(draft.document().originalBytes(), before);
    const DoorConnection link{source, destination};
    const auto result = link.apply(draft, rev);
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value(), "door_2");
    refresh();
    EXPECT_EQ(progress->value(), 4);
    EXPECT_TRUE(plan->text().contains("无需再次连接"));
    ASSERT_TRUE(draft.undo());
    refresh();
    EXPECT_TRUE(plan->text().contains("door_2") && plan->text().contains("覆盖"));
    EXPECT_LT(progress->value(), 4);
    ASSERT_TRUE(draft.redo());
    refresh();
    EXPECT_EQ(progress->value(), 4);
}

TEST_F(DoorGuidance, RejectsDuplicateFieldsSharedAndDynamicNames) {
    doors->setCurrentIndex(doors->findData(destination));
    input.link = DoorConnection{source, destination};
    input.canLink = true;
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, destination, 0, "targetname", "gate"},
                                              {PairAction::Append, other, 0, "targetname", "gate"}}));
    refresh();
    EXPECT_TRUE(task->text().contains("多个实体"));
    EXPECT_TRUE(plan->text().isEmpty());
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, source, 0, "target", "a"},
                                              {PairAction::Append, source, 0, "target", "b"}}));
    refresh();
    EXPECT_TRUE(task->text().contains("重复字段"));
    EXPECT_TRUE(plan->text().isEmpty());
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, source, 0, "target", "!runtime"},
                                              {PairAction::Append, destination, 0, "targetname", "!runtime"}}));
    refresh();
    EXPECT_TRUE(task->text().contains("动态目标"));
    EXPECT_TRUE(plan->text().isEmpty());
    EXPECT_LT(progress->value(), 3);
}

TEST_F(DoorGuidance, PauseAndWalkingSuspendNavigationAndSwitchingMapForgetsPair) {
    int located = -1;
    lesson.locate = [&](const QUuid& doc, quint64 version, int id) {
        EXPECT_EQ(doc, draft.documentId());
        EXPECT_EQ(version, draft.revision());
        located = id;
    };
    doors->setCurrentIndex(doors->findData(destination));
    auto* jump = lesson.findChild<QPushButton*>("lessonLocateButton");
    auto* pause = lesson.findChild<QPushButton*>("lessonPause");
    auto* pin = lesson.findChild<QPushButton*>("lessonPinPair");
    ASSERT_TRUE(jump && pause && pin);
    jump->click();
    EXPECT_EQ(located, source);
    located = -1;
    pause->click();
    EXPECT_FALSE(plan->isVisible());
    jump->click();
    EXPECT_EQ(located, -1);
    pause->click();
    input.walking = true;
    refresh();
    EXPECT_FALSE(jump->isEnabled());
    EXPECT_FALSE(plan->isVisible());
    input.walking = false;
    refresh();
    EXPECT_TRUE(plan->isVisible());
    MapDraft otherMap(draft.document());
    lesson.present(otherMap, input);
    EXPECT_FALSE(pin->isChecked());
    EXPECT_FALSE(plan->isVisible());
    EXPECT_EQ(progress->value(), 0);
}

TEST_F(DoorGuidance, UndoOfBindingDoesNotSilentlyChooseAnotherDoor) {
    doors->setCurrentIndex(doors->findData(other));
    ASSERT_TRUE(draft.undo());
    refresh();
    EXPECT_EQ(doors->currentData().toInt(), -1);
    EXPECT_TRUE(plan->text().isEmpty());
    EXPECT_LT(progress->value(), 2);
    ASSERT_TRUE(draft.redo());
    refresh();
    EXPECT_EQ(doors->currentData().toInt(), other);
    EXPECT_TRUE(plan->text().contains("door_1"));
}

TEST_F(DoorGuidance, LocalizesPreviewAndKeepsIds) {
    const auto original = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(original, lesson); });
    doors->setCurrentIndex(doors->findData(destination));
    for (const auto* lang : {"en", "ru", "ja", "ko", "zh-CN"}) {
        SCOPED_TRACE(lang);
        switchUiLanguage(lang, lesson);
        refresh();
        EXPECT_EQ(buttons->currentData().toInt(), source);
        EXPECT_EQ(doors->currentData().toInt(), destination);
        EXPECT_TRUE(plan->text().contains(uiText("连接预览 · 尚未修改")));
        EXPECT_TRUE(plan->text().contains("door_1"));
    }
}

TEST(DoorGuidanceFlow, InspectorAndChatRequireExplicitChoiceForSimilarName) {
    Window window;
    window.resize(1350, 820);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({0,0,0}, {32,16,64}, "DOOR"));
    auto a = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(a);
    ASSERT_TRUE(draft.addBox({64,0,0}, {80,16,16}, "SWITCH"));
    auto b = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
    ASSERT_TRUE(b);
    const int door = a.value().first, button = b.value().first;
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, button, 0, "target", "Gate"},
                                              {PairAction::Append, door, 0, "targetname", "gate"}}));
    studio->refreshDraft();
    const auto rev = draft.revision();
    const auto before = draft.document().originalBytes();
    editor->showTutorPanel();
    window.findChild<QPushButton*>("tutorDoors")->click();
    auto* coach = window.findChild<QPushButton*>("tutorCoach");
    ASSERT_TRUE(coach && coach->isVisible());
    coach->click();
    QApplication::processEvents();
    auto* buttons = window.findChild<QComboBox*>("lessonButtonChoice");
    auto* doors = window.findChild<QComboBox*>("lessonDoorChoice");
    auto* preview = window.findChild<QLabel*>("lessonPlan");
    auto* lesson = window.findChild<QDialog*>("doorLesson");
    ASSERT_TRUE(buttons && doors && preview && lesson && lesson->isVisible());
    EXPECT_EQ(buttons->currentData().toInt(), button);
    EXPECT_EQ(doors->currentData().toInt(), -1);
    doors->setCurrentIndex(doors->findData(door));
    EXPECT_TRUE(preview->text().contains("Gate") && preview->text().contains("gate"));
    EXPECT_TRUE(preview->text().contains("覆盖"));
    window.findChild<QPushButton*>("lessonLocateButton")->click();
    EXPECT_EQ(editor->selectedEntity(), button);
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        QApplication::processEvents();
        ASSERT_TRUE(lesson->grab().save(output + "/door-guidance.png"));
    }
    lesson->close();
    editor->showQuestions();
    auto* input = window.findChild<QLineEdit*>("questionInput");
    auto* ask = window.findChild<QPushButton*>("questionsCoach");
    ASSERT_TRUE(input && ask);
    input->setText("门为什么打不开？");
    QTest::keyClick(input, Qt::Key_Return);
    ASSERT_TRUE(ask->isVisible());
    ask->click();
    EXPECT_TRUE(lesson->isVisible());
    EXPECT_EQ(buttons->currentData().toInt(), button);
    EXPECT_EQ(doors->currentData().toInt(), -1);
    EXPECT_EQ(draft.revision(), rev);
    EXPECT_EQ(draft.document().originalBytes(), before);
}

TEST(DoorGuidanceFlow, PracticeUsesRealShortcutAndRemembersOnlyVerifiedPeer) {
    MapWorkspace workspace;
    workspace.resize(1280, 810);
    workspace.show();
    workspace.activateWindow();
    QApplication::processEvents();
    auto* original = workspace.activeDocument();
    original->findChild<QAction*>("openDoorLesson")->trigger();
    original->findChild<QPushButton*>("lessonRoom")->click();
    QApplication::processEvents();
    auto* page = workspace.activeDocument();
    ASSERT_NE(page, original);
    auto* editor = static_cast<MapEditor*>(page->centralWidget());
    auto* studio = static_cast<EntityStudio*>(page->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    const auto rev = draft.revision();
    const int button = draft.entityIdAt(1), door = draft.entityIdAt(2);
    editor->showTutorPanel();
    auto* scan = page->findChild<QPushButton*>("tutorDoors");
    auto* coach = page->findChild<QPushButton*>("tutorCoach");
    auto* buttons = page->findChild<QComboBox*>("lessonButtonChoice");
    auto* doors = page->findChild<QComboBox*>("lessonDoorChoice");
    auto* progress = page->findChild<QProgressBar*>("lessonProgress");
    auto* plan = page->findChild<QLabel*>("lessonPlan");
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    ASSERT_TRUE(scan && coach && buttons && doors && progress && plan && top);
    scan->click();
    coach->click();
    ASSERT_EQ(buttons->currentData().toInt(), button);
    doors->setCurrentIndex(doors->findData(door));
    ASSERT_TRUE(plan->text().contains("door_1"));
    EXPECT_EQ(draft.revision(), rev);
    QApplication::processEvents();
    editor->frame();
    const auto center = top->rect().center();
    const auto scale = std::clamp(0.82f * std::min(top->width() / 352.f, top->height() / 320.f), 0.01f, 2.f);
    QTest::mouseClick(top, Qt::LeftButton, {}, center + QPoint(qRound(-76*scale), qRound(2*scale)));
    ASSERT_EQ(editor->selectedEntity(), button);
    QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, center);
    ASSERT_EQ(progress->value(), 3);
    workspace.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    ASSERT_EQ(draft.firstValue(button, "target"), "door_1");
    ASSERT_EQ(draft.firstValue(door, "targetname"), "door_1");
    EXPECT_EQ(progress->value(), 4);
    EXPECT_EQ(draft.revision(), rev + 1);
    editor->undo(false);
    // Undo clears the ordered selection. The two pinned identities survive, but Ctrl+K is unavailable.
    EXPECT_EQ(progress->value(), 2);
    EXPECT_EQ(buttons->currentData().toInt(), button);
    EXPECT_EQ(doors->currentData().toInt(), door);
    EXPECT_FALSE(page->findChild<QAction*>("connectEntities")->isEnabled());
    EXPECT_TRUE(draft.firstValue(button, "target").isEmpty());
    EXPECT_TRUE(draft.firstValue(door, "targetname").isEmpty());
    EXPECT_TRUE(plan->text().contains("door_1"));
    editor->undo(true);
    EXPECT_EQ(progress->value(), 4);
    page->findChild<QDialog*>("doorLesson")->close();
    scan->click();
    coach->click();
    EXPECT_EQ(buttons->currentData().toInt(), button);
    EXPECT_EQ(doors->currentData().toInt(), door);
    EXPECT_EQ(progress->value(), 4);
}
} // namespace
} // namespace gams
