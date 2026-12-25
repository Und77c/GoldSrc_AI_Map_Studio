#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/viewport_layout.h"
#include "apps/desktop/walk_entities.h"
#include <QAction>
#include <QMdiSubWindow>
#include <QProgressBar>
#include <QScopeGuard>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(DoorLesson, ChainSavedConnectionReadsBothEndsAgainAndRejectsDuplicateKeys) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({0,0,0}, {16,8,64}, "GATE"));
    const auto gate = gams::fixtures::bindBrush(d, 0,0,"func_door");
    ASSERT_TRUE(gate);
    ASSERT_TRUE(d.addBox({32,0,0}, {48,16,16}, "BTN"));
    const auto button = gams::fixtures::bindBrush(d, 0,0,"func_button");
    ASSERT_TRUE(button);
    const int a = button.value().first, b = gate.value().first;
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,a,0,"target","gate"},
                                      {PairAction::Append,b,0,"targetname","gate"}}));
    QWidget owner;
    DoorLesson panel(&owner, [] {}, {});
    DoorLessonInput pair;
    pair.link = DoorConnection{a,b};
    pair.selecting = pair.canLink = true;
    panel.present(d,pair);
    panel.saveStage(0,d);
    EXPECT_EQ(panel.reviewStages(d,1).total,0);
    const auto& pairs = d.document().entities().at(d.rowOfEntity(a)).pairs;
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,a,d.pairId(a,int(pairs.size())-1),"target","elsewhere"}}));
    const auto r = d.revision();
    const auto& changed = panel.reviewStages(d,1);
    ASSERT_EQ(changed.total,1);
    const auto item = changed.steps.first().items.first();
    EXPECT_TRUE(item.contains("target = elsewhere") && item.contains("targetname = gate")) << item.toStdString();
    EXPECT_EQ(d.revision(),r);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,b,0,"targetname","gate2"}}));
    EXPECT_TRUE(panel.reviewStages(d,1).steps.first().items.value(0).contains("重复字段 targetname"));
    ASSERT_TRUE(d.undo());
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(panel.reviewStages(d,1).first,-1);
    panel.clearStages();
    EXPECT_EQ(panel.reviewStages(d,1).first,0);
}

TEST(DoorLesson, RepeatedPairsNeedDistinctSelectionsAndCurrentPendingConnection) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,0}, {16,8,64}, "GATE"));
    const auto gate = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(gate);
    ASSERT_TRUE(draft.addBox({32,0,0}, {48,16,16}, "BTN"));
    const auto button = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
    ASSERT_TRUE(button);
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, {});
    DoorLessonInput reversed;
    reversed.selecting = reversed.mixed = true;
    reversed.frame.first = gate.value().first;
    reversed.frame.second = button.value().first;
    reversed.brushes = 2;
    const auto bytes = draft.document().originalBytes();
    lesson.present(draft, {});
    for (int i = 0; i < 20; ++i) lesson.present(draft, reversed);
    EXPECT_FALSE(lesson.currentHint().contains("多次"));
    lesson.present(draft, {});
    lesson.present(draft, reversed);
    EXPECT_TRUE(lesson.currentHint().contains("多次先选了门 #"));
    EXPECT_TRUE(lesson.coachingAdvice(false).isEmpty());
    lesson.present(draft, {});
    lesson.present(draft, reversed);
    EXPECT_TRUE(lesson.coachingAdvice(false).contains("按住 Ctrl"));
    lesson.setPaused(true);
    EXPECT_TRUE(lesson.coachingAdvice(false).isEmpty());
    lesson.setPaused(false);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
    lesson.setPaused(true);
    lesson.setPaused(false);
    lesson.present(draft, reversed);
    EXPECT_FALSE(lesson.currentHint().contains("多次"));
    DoorLessonInput right;
    right.link = DoorConnection{button.value().first, gate.value().first};
    right.selecting = right.canLink = true;
    lesson.present(draft, right);
    lesson.finish(draft, guidance::Action::Link, draft.revision(), "map.connect");
    lesson.present(draft, right);
    EXPECT_TRUE(lesson.currentHint().contains("连接未成功"));
    EXPECT_TRUE(lesson.currentHint().contains("targetname"));
    for (int i=0; i<2; ++i) {
        lesson.finish(draft, guidance::Action::Link, draft.revision(), "map.connect");
        lesson.present(draft, right);
    }
    EXPECT_TRUE(lesson.coachingAdvice(false).contains("保留已有目标"));
    ASSERT_TRUE(right.link->apply(draft, draft.revision()));
    lesson.present(draft, reversed);
    EXPECT_EQ(lesson.completedSteps(), 4);
    EXPECT_TRUE(lesson.coachingAdvice(false).isEmpty());
    EXPECT_FALSE(lesson.currentHint().contains("未成功"));
    EXPECT_FALSE(lesson.currentHint().contains("先选了门"));
}

TEST(DoorLesson, AdaptiveCreationNeedsFailureNotPreviewCancellation) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, {});
    lesson.selectCourse(LessonCourse::Block);
    DoorLessonInput input;
    input.drawing = input.block = true;
    for (int i=0; i<4; ++i) {
        input.preview = true;
        lesson.present(draft, input);
        input.preview = false;
        lesson.present(draft, input);
        EXPECT_TRUE(lesson.coachingAdvice(false).isEmpty());
        EXPECT_EQ(lesson.difficulty(),guidance::Skill::None);
    }
    input.preview = true;
    lesson.present(draft, input);
    for (int i=0; i<3; ++i) {
        lesson.finish(draft, guidance::Action::Create, draft.revision(), "brush.edit");
        lesson.present(draft, input);
        EXPECT_EQ(lesson.coachingAdvice(false).isEmpty(),i<2);
        EXPECT_EQ(lesson.difficulty(),i<2 ? guidance::Skill::None : guidance::Skill::Block);
    }
    input.walking = true;
    lesson.present(draft, input);
    EXPECT_TRUE(lesson.coachingAdvice(true).isEmpty());
    input.walking = false;
    lesson.present(draft, input);
    EXPECT_TRUE(lesson.coachingAdvice(false).isEmpty());
}

TEST(DoorLesson, FailedCreationAndPreviewRetriesDoNotSurviveCourseChanges) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, {});
    lesson.selectCourse(LessonCourse::Block);
    DoorLessonInput input;
    input.drawing = input.block = true;
    for (int i = 0; i < 2; ++i) {
        input.preview = true;
        lesson.present(draft, input);
        input.preview = false;
        lesson.present(draft, input);
        EXPECT_EQ(lesson.currentHint().contains("多次取消"), i == 1);
    }
    input.preview = true;
    lesson.present(draft, input);
    for (int i = 0; i < 2; ++i) {
        lesson.finish(draft, guidance::Action::Create, draft.revision(), "brush.edit");
        lesson.present(draft, input);
        EXPECT_EQ(lesson.currentHint().contains("绘制厚度"), i == 1);
    }
    lesson.selectCourse(LessonCourse::Room);
    lesson.present(draft, input);
    EXPECT_FALSE(lesson.currentHint().contains("未成功"));
    EXPECT_FALSE(draft.canUndo());
}

TEST(DoorLesson, DistinguishesReversedSelectionFromMarqueeAndIgnoresStaleResults) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,0}, {16,8,64}, "DOOR"));
    const auto door = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(door);
    ASSERT_TRUE(draft.addBox({32,0,0}, {48,16,16}, "BUTTON"));
    const auto button = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
    ASSERT_TRUE(button);
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, {});
    const auto bytes = draft.document().originalBytes();
    DoorLessonInput input;
    input.mixed = input.selecting = true;
    input.brushes = 2;
    lesson.present(draft, input);
    EXPECT_FALSE(lesson.currentHint().contains("先选了门"));
    input.frame.first = door.value().first;
    input.frame.second = button.value().first;
    lesson.present(draft, input);
    EXPECT_TRUE(lesson.currentHint().contains("先选了门"));
    EXPECT_EQ(lesson.completedSteps(), 2);
    lesson.finish(draft, guidance::Action::Link, draft.revision(), "map.connect");
    lesson.present(draft, input);
    EXPECT_TRUE(lesson.currentHint().contains("未成功"));
    const auto count = lesson.session().events().size();
    lesson.setPaused(true);
    input.frame.view = 3;
    lesson.present(draft, input);
    EXPECT_EQ(lesson.session().events().size(), count);
    lesson.setPaused(false);
    lesson.present(draft, input);
    EXPECT_FALSE(lesson.currentHint().contains("未成功"));
    MapDraft different(draft.document());
    lesson.present(different, {});
    lesson.finish(draft, guidance::Action::Link, draft.revision(), "map.connect");
    EXPECT_EQ(lesson.session().events().size(), 1);
    EXPECT_EQ(lesson.completedSteps(), 0);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
}

TEST(DoorLesson, NewPracticeMapFollowsRealPickingBindingLinkUndoAndRedo) {
    MapWorkspace workspace;
    workspace.resize(1200, 780);
    workspace.show();
    workspace.activateWindow();
    QApplication::processEvents();
    auto* original = workspace.activeDocument();
    auto* originalStudio = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(originalStudio && originalStudio->activeDraft());
    auto* before = originalStudio->activeDraft();
    ASSERT_TRUE(before->addBox({0,0,0}, {32,32,32}, "GRID"));
    originalStudio->refreshDraft();
    const auto bytes = before->document().originalBytes();
    const auto revision = before->revision();
    original->findChild<QAction*>("openEntityGuide")->trigger();
    auto* launch = original->findChild<QPushButton*>("guideDoorLesson");
    ASSERT_TRUE(launch);
    launch->click();
    auto* practice = original->findChild<QPushButton*>("lessonPractice");
    ASSERT_TRUE(practice && practice->isVisible());
    practice->click();
    QApplication::processEvents();
    auto* page = workspace.activeDocument();
    ASSERT_NE(page, original);
    EXPECT_FALSE(practice->isVisible());
    auto* editor = static_cast<MapEditor*>(page->centralWidget());
    auto* studio = static_cast<EntityStudio*>(page->findChild<QWidget*>("mapStudio"));
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    auto* combo = page->findChild<QComboBox*>("editorBrushClass");
    auto* bind = page->findChild<QAction*>("bindBrushSelection");
    auto* link = page->findChild<QAction*>("connectEntities");
    auto* guide = page->findChild<QDialog*>("doorLesson");
    auto* cue = page->findChild<QLabel*>("lessonTask");
    auto* progress = page->findChild<QProgressBar*>("lessonProgress");
    ASSERT_TRUE(studio && top && combo && bind && link && guide && cue && progress);
    ASSERT_TRUE(guide->isVisible() && !guide->isModal() && top->isVisible());
    const auto& activity = static_cast<DoorLesson*>(guide)->session();
    ASSERT_FALSE(activity.events().isEmpty());
    auto& draft = *studio->activeDraft();
    ASSERT_EQ(draft.document().entities().size(), 1);
    ASSERT_EQ(draft.document().entities().first().brushes.size(), 2);
    EXPECT_TRUE(editor->hasMaterial("CAUTION_STRIP"));
    EXPECT_TRUE(editor->hasMaterial("GAMS_RELAY"));
    EXPECT_EQ(progress->value(), 0);
    editor->frame();
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto click = [&](int x, Qt::KeyboardModifiers mods = {}) {
        top->setFocus();
        QTest::mouseClick(top, Qt::LeftButton, mods, top->rect().center() + QPoint(qRound(x * scale), 0));
    };
    click(-64);
    click(48, Qt::ControlModifier);
    EXPECT_TRUE(cue->text().contains("Ctrl+Q"));
    page->findChild<QAction*>("clearMapSelection")->trigger();
    click(48);
    ASSERT_EQ(workspace.activeDocument(), page);
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) ASSERT_TRUE(workspace.grab().save(output + "/door-editor.png"));
    ASSERT_TRUE(bind->isEnabled()) << cue->text().toStdString() << " selected=" << editor->selectedEntity()
                                  << " size=" << top->width() << "," << top->height() << " scale=" << scale;
    combo->setCurrentText("func_door");
    EXPECT_TRUE(cue->text().contains("Ctrl+T"));
    EXPECT_EQ(progress->value(), 0);
    workspace.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    QTest::keyClick(top, Qt::Key_T, Qt::ControlModifier);
    const int door = editor->selectedEntity();
    EXPECT_EQ(progress->value(), 1);
    EXPECT_TRUE(cue->text().contains("按钮"));
    click(-64);
    combo->setCurrentText("func_button");
    ASSERT_TRUE(bind->isEnabled());
    bind->trigger();
    const int button = editor->selectedEntity();
    ASSERT_EQ(progress->value(), 2);
    EXPECT_EQ(activity.events().last().action, guidance::Action::Bind);
    EXPECT_EQ(activity.events().last().subject, button);
    click(48);
    click(-64, Qt::ControlModifier);
    EXPECT_FALSE(link->isEnabled());
    EXPECT_TRUE(cue->text().contains("Ctrl+Q"));
    EXPECT_TRUE(guide->findChild<QLabel*>("lessonReason")->text().contains("先选了门"));
    page->findChild<QAction*>("clearMapSelection")->trigger();
    EXPECT_TRUE(cue->text().contains("先单击按钮"));
    click(-64);
    EXPECT_TRUE(cue->text().contains("按住 Ctrl"));
    click(48, Qt::ControlModifier);
    ASSERT_TRUE(link->isEnabled());
    EXPECT_EQ(progress->value(), 3);
    EXPECT_TRUE(cue->text().contains("Ctrl+K"));
    if (!output.isEmpty()) ASSERT_TRUE(guide->grab().save(output + "/door-next.png"));
    const auto preLink = draft.document().originalBytes();
    workspace.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    ASSERT_EQ(progress->value(), 4);
    EXPECT_EQ(activity.events().last().action, guidance::Action::Link);
    EXPECT_EQ(activity.events().last().result, guidance::Outcome::Applied);
    EXPECT_EQ(activity.events().last().subject, button);
    EXPECT_EQ(activity.events().last().peer, door);
    EXPECT_TRUE(cue->text().contains("还需验证"));
    const QString name = draft.firstValue(door, "targetname");
    EXPECT_FALSE(name.isEmpty());
    EXPECT_EQ(draft.firstValue(button, "target"), name);
    QApplication::processEvents();
    auto* reason = guide->findChild<QLabel*>("lessonReason");
    EXPECT_TRUE(reason->text().contains("target = " + name));
    EXPECT_TRUE(reason->text().contains("targetname = " + name));
    EXPECT_GE(reason->height(), reason->heightForWidth(reason->width()));
    if (!output.isEmpty()) ASSERT_TRUE(guide->grab().save(output + "/door-linked.png"));
    page->findChild<QAction*>("clearMapSelection")->trigger();
    EXPECT_EQ(progress->value(), 4);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), preLink);
    EXPECT_EQ(progress->value(), 2);
    EXPECT_TRUE(reason->text().contains("撤销"));
    editor->undo(false);
    EXPECT_EQ(progress->value(), 1);
    editor->undo(true);
    EXPECT_EQ(progress->value(), 2);
    editor->undo(true);
    EXPECT_EQ(progress->value(), 4);
    workspace.activate(original);
    EXPECT_FALSE(guide->isVisible());
    EXPECT_TRUE(activity.events().isEmpty());
    EXPECT_EQ(before->revision(), revision);
    EXPECT_EQ(before->document().originalBytes(), bytes);
}

TEST(DoorLesson, RejectsAmbiguityAndWarnsBeforeReplacingAnExistingOutput) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 8, 64}, "DOOR"));
    auto door = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(door);
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "BUTTON"));
    auto button = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
    ASSERT_TRUE(button);
    const int a = button.value().first, b = door.value().first;
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, a, 0, "target", "old"},
                                              {PairAction::Append, b, 0, "targetname", "gate"}}));
    DoorLessonInput selection;
    selection.selecting = true;
    selection.canLink = true;
    selection.mixed = true;
    selection.link = DoorConnection{a,b};
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, {});
    auto* cue = lesson.findChild<QLabel*>("lessonTask");
    auto* detail = lesson.findChild<QLabel*>("lessonReason");
    auto* progress = lesson.findChild<QProgressBar*>("lessonProgress");
    ASSERT_TRUE(cue && detail && progress);
    const auto rev = draft.revision();
    lesson.present(draft, selection);
    EXPECT_EQ(progress->value(), 3);
    EXPECT_TRUE(detail->text().contains("old"));
    EXPECT_EQ(draft.revision(), rev);
    ASSERT_TRUE(draft.apply(rev, {{PairAction::Set, a, draft.pairId(a, 1), "target", "gate"}}));
    lesson.present(draft, selection);
    EXPECT_EQ(progress->value(), 4);
    for (const auto& edit : QList<PairEdit>{{PairAction::Append,a,0,"target","gate"},
                                            {PairAction::Append,b,0,"targetname","gate"}}) {
        ASSERT_TRUE(draft.apply(draft.revision(), {edit}));
        lesson.present(draft, selection);
        EXPECT_TRUE(cue->text().contains("重复字段"));
        EXPECT_NE(progress->value(), 4);
        ASSERT_TRUE(draft.undo());
    }
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","info_target"}, {"origin","0 0 0"}, {"targetname","gate"}}));
    lesson.present(draft, selection);
    EXPECT_TRUE(cue->text().contains("多个实体"));
    EXPECT_NE(progress->value(), 4);
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set,a,draft.pairId(a,1),"target"," "},
                                               {PairAction::Set,b,draft.pairId(b,1),"targetname"," "}}));
    lesson.present(draft, selection);
    EXPECT_NE(progress->value(), 4);
    selection.link.reset();
    selection.mixed = false;
    MapDraft another(draft.document());
    lesson.present(another, selection);
    EXPECT_EQ(progress->value(), 0);
}

TEST(DoorLesson, DrawingPreviewCancelAndPauseDoNotChangeTheDraft) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = window.findChild<QWidget*>("topView");
    auto* tool = window.findChild<QComboBox*>("editorTool");
    auto* start = window.findChild<QAction*>("openDoorLesson");
    ASSERT_TRUE(studio && top && tool && start);
    auto* draft = studio->activeDraft();
    const auto before = draft->document().originalBytes();
    start->trigger();
    auto* task = window.findChild<QLabel*>("lessonTask");
    auto* pause = window.findChild<QPushButton*>("lessonPause");
    ASSERT_TRUE(task && pause);
    pause->click();
    tool->setCurrentIndex(1);
    EXPECT_TRUE(task->text().contains("暂停"));
    pause->click();
    EXPECT_TRUE(task->text().contains("拖出"));
    const QPoint p = top->rect().center();
    QTest::mousePress(top, Qt::LeftButton, {}, p);
    QTest::mouseMove(top, p + QPoint(50,50));
    QTest::mouseRelease(top, Qt::LeftButton, {}, p + QPoint(50,50));
    EXPECT_TRUE(task->text().contains("Enter"));
    QTest::keyClick(top, Qt::Key_Escape);
    EXPECT_TRUE(task->text().contains("拖出"));
    EXPECT_TRUE(window.findChild<QLabel*>("lessonReason")->text().contains("已取消预览"));
    window.findChild<QPushButton*>("lessonClose")->click();
    EXPECT_FALSE(task->isVisible());
    EXPECT_EQ(draft->document().originalBytes(), before);
}

TEST(DoorLesson, LocalizedCuesRefreshWithoutEditingOrRebinding) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, [] {});
    const auto old = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(old, owner); });
    DoorLessonInput selection;
    selection.selecting = true;
    lesson.show();
    QSet<QString> prompts;
    for (const QString lang : {"zh-CN", "en", "ru", "ja", "ko"}) {
        switchUiLanguage(lang, owner);
        lesson.present(draft, selection);
        QApplication::processEvents();
        auto* task = lesson.findChild<QLabel*>("lessonTask");
        auto* why = lesson.findChild<QLabel*>("lessonReason");
        prompts.insert(task->text());
        EXPECT_TRUE(why->text().contains("Shift+B"));
        EXPECT_GE(why->height(), why->heightForWidth(why->width()));
    }
    EXPECT_EQ(prompts.size(), 5);
    EXPECT_FALSE(draft.dirty());
}
TEST(DoorLesson, BasicCoursesRequireActualCreationAndHandleHistory) {
    Window window;
    window.show();
    window.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* top = editor->findChild<QWidget*>("topView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    auto* shape = editor->findChild<QComboBox*>("brushPrimitive");
    auto* type = editor->findChild<QComboBox*>("editorBrushClass");
    auto* point = editor->findChild<QComboBox*>("editorPointClass");
    ASSERT_TRUE(studio && top && tool && shape && type && point);
    auto& draft = *studio->activeDraft();
    editor->showDoorLesson();
    auto* course = editor->findChild<QComboBox*>("lessonCourse");
    auto* task = editor->findChild<QLabel*>("lessonTask");
    auto* progress = editor->findChild<QProgressBar*>("lessonProgress");
    auto* help = editor->findChild<QPushButton*>("lessonHelp");
    auto* tip = editor->findChild<QLabel*>("lessonHelpText");
    ASSERT_TRUE(course && task && progress && help && tip);
    const auto before = draft.revision();
    course->setCurrentIndex(int(LessonCourse::Block));
    EXPECT_TRUE(task->text().contains("Shift+B"));
    tool->setCurrentIndex(1);
    shape->setCurrentIndex(1);
    EXPECT_EQ(progress->value(), 1);
    shape->setCurrentIndex(0);
    EXPECT_EQ(progress->value(), 2);
    const QPoint p = top->rect().center();
    QTest::mousePress(top, Qt::LeftButton, {}, p);
    QTest::mouseMove(top, p + QPoint(64,64));
    QTest::mouseRelease(top, Qt::LeftButton, {}, p + QPoint(64,64));
    ASSERT_EQ(progress->value(), 3);
    EXPECT_EQ(draft.revision(), before);
    QTest::keyClick(top, Qt::Key_Return);
    ASSERT_EQ(progress->value(), 4) << task->text().toStdString();
    ASSERT_TRUE(draft.addBox({512,512,0}, {544,544,32}, "GRID"));
    studio->refreshDraft();
    EXPECT_EQ(progress->value(), 4);
    editor->undo(false);
    EXPECT_EQ(progress->value(), 4);
    editor->undo(false);
    EXPECT_LT(progress->value(), 4);
    editor->undo(true);
    EXPECT_EQ(progress->value(), 4);
    tool->setCurrentIndex(0);
    editor->locateEntity(draft.entityIdAt(0), false);
    auto* next = editor->findChild<QPushButton*>("lessonNext");
    ASSERT_TRUE(next && next->isVisible());
    next->click();
    EXPECT_EQ(course->currentIndex(), int(LessonCourse::Bind));
    type->setCurrentText("func_door");
    EXPECT_EQ(progress->value(), 3);
    const auto revision = draft.revision();
    help->click();
    EXPECT_TRUE(tip->isVisible() && tip->text().contains("为实体"));
    help->click();
    EXPECT_EQ(draft.revision(), revision);
    editor->findChild<QPushButton*>("brushToEntity")->click();
    ASSERT_EQ(progress->value(), 4);
    next->click();
    EXPECT_EQ(course->currentIndex(), int(LessonCourse::Door));
    EXPECT_EQ(progress->value(), 1);
    course->setCurrentIndex(int(LessonCourse::Bind));
    editor->undo(false);
    EXPECT_LT(progress->value(), 4);
    editor->undo(true);
    EXPECT_EQ(progress->value(), 4);
    course->setCurrentIndex(int(LessonCourse::Light));
    EXPECT_TRUE(task->text().contains("Shift+E"));
    tool->setCurrentIndex(2);
    point->setCurrentText("light");
    ASSERT_EQ(progress->value(), 3);
    QTest::mouseClick(top, Qt::LeftButton, {}, p - QPoint(34, 42));
    ASSERT_EQ(progress->value(), 4);
    EXPECT_EQ(draft.firstValue(editor->selectedEntity(), "classname"), "light");
    EXPECT_TRUE(editor->findChild<QLabel*>("lessonReason")->text().contains("origin ="));
    editor->undo(false);
    EXPECT_LT(progress->value(), 4);
    editor->undo(true);
    EXPECT_EQ(progress->value(), 4);
}

TEST(DoorLesson, F5RoomUsesConfiguredKeyAndSeparatesReportsFromMovement) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/navigation/walkMouseLook", false);
    prefs.setValue("editor/navigation/walkKeys", QVariantMap{{"use", int(Qt::Key_F)}});
    MapWorkspace workspace;
    workspace.resize(1200, 780);
    workspace.show();
    workspace.activateWindow();
    QApplication::processEvents();
    auto* original = workspace.activeDocument();
    original->findChild<QAction*>("openDoorLesson")->trigger();
    auto* room = original->findChild<QPushButton*>("lessonRoom");
    ASSERT_TRUE(room && room->isVisible());
    room->click();
    QApplication::processEvents();
    auto* page = workspace.activeDocument();
    ASSERT_NE(page, original);
    auto* editor = static_cast<MapEditor*>(page->centralWidget());
    auto* studio = static_cast<EntityStudio*>(page->findChild<QWidget*>("mapStudio"));
    auto* dialog = page->findChild<QDialog*>("doorLesson");
    auto* task = page->findChild<QLabel*>("lessonTask");
    auto* reason = page->findChild<QLabel*>("lessonReason");
    auto* progress = page->findChild<QProgressBar*>("lessonProgress");
    auto* moved = page->findChild<QPushButton*>("lessonMoved");
    auto* still = page->findChild<QPushButton*>("lessonStill");
    auto* map = editor->viewportLayout()->mapWindow();
    auto* camera = map->findChild<QWidget*>("cameraView");
    auto* top = map->findChild<QWidget*>("topView");
    ASSERT_TRUE(studio && dialog && task && progress && moved && still && camera && top);
    auto& draft = *studio->activeDraft();
    ASSERT_EQ(draft.document().entities().size(), 4);
    EXPECT_TRUE(task->text().contains("条纹"));
    const int button = draft.entityIdAt(1), door = draft.entityIdAt(2);
    editor->frame();
    const auto center = top->rect().center();
    const auto scale = std::clamp(0.82f * std::min(top->width() / 352.f, top->height() / 320.f), 0.01f, 2.f);
    QTest::mouseClick(top, Qt::LeftButton, {}, center + QPoint(qRound(-76*scale), qRound(2*scale)));
    ASSERT_EQ(editor->selectedEntity(), button);
    EXPECT_TRUE(task->text().contains("Ctrl"));
    QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, center);
    ASSERT_EQ(progress->value(), 3) << task->text().toStdString();
    top->setFocus();
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    EXPECT_EQ(draft.firstValue(button, "target"), draft.firstValue(door, "targetname"));
    ASSERT_EQ(progress->value(), 4);
    const auto bytes = draft.document().originalBytes();
    const auto revision = draft.revision();
    WalkEntities simulation(draft, BrushScene::build(draft));
    ASSERT_EQ(simulation.scene().points.size(), 1);
    auto position = simulation.scene().points.first().position;
    ASSERT_FALSE(simulation.scene().blocksCamera(position));
    ASSERT_TRUE(simulation.scene().blocksCamera({0,0,37}));
    ASSERT_TRUE(simulation.use(position + QVector3D(0,0,simulation.walker().viewOffset)));
    QVector3D velocity;
    for (int frame = 0; frame < 24; ++frame) simulation.advance(position, velocity, {}, false, 0.05f);
    EXPECT_FALSE(simulation.scene().blocksCamera({0,0,37}));
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    for (bool sawMotion : {false, true}) {
        workspace.activateWindow();
        top->setFocus();
        QApplication::processEvents();
        QTest::keyClick(top, Qt::Key_F5);
        ASSERT_TRUE(editor->walkingPosition());
        EXPECT_EQ(progress->value(), 4);
        EXPECT_TRUE(task->text().contains(" F")) << task->text().toStdString();
        EXPECT_FALSE(moved->isVisible());
        if (sawMotion) QTest::keyClick(camera, Qt::Key_F);
        QTest::qWait(250);
        if (!output.isEmpty() && !sawMotion) {
            ASSERT_TRUE(dialog->grab().save(output + "/walk-guide.png"));
            ASSERT_TRUE(camera->grab().save(output + "/walk-room.png"));
        }
        if (!output.isEmpty() && sawMotion) {
            QTest::qWait(780);
            ASSERT_TRUE(camera->grab().save(output + "/walk-open.png"));
        }
        QTest::keyClick(camera, Qt::Key_F5);
        ASSERT_FALSE(editor->walkingPosition());
        ASSERT_TRUE(moved->isVisible() && still->isVisible());
        if (!output.isEmpty()) ASSERT_TRUE(dialog->grab().save(output + "/walk-check.png"));
        (sawMotion ? moved : still)->click();
        EXPECT_FALSE(moved->isVisible());
        if (sawMotion) EXPECT_TRUE(task->text().contains("你已确认"));
        else EXPECT_TRUE(reason->text().contains("speed = 80"));
    }
    EXPECT_EQ(draft.document().originalBytes(), bytes);
    EXPECT_EQ(draft.revision(), revision);
    editor->undo(false);
    EXPECT_FALSE(task->text().contains("你已确认"));
    editor->undo(true);
    EXPECT_TRUE(task->text().contains("还需验证"));
}
} // namespace
} // namespace gams
