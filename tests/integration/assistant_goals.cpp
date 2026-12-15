#include "apps/desktop/assistant_questions.h"
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/window.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/viewport_layout.h"
#include <QMdiSubWindow>
#include <QScopeGuard>
#include <QAction>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTextBrowser>
#include <QTest>
#include <QTabBar>
#include <gtest/gtest.h>

namespace gams {
namespace {
using Room = FirstMapProgress;

class AssistantGoals : public ::testing::Test {
  protected:
    MapDraft draft{MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value()};
    QuestionContext c{&draft};
    AssistantQuestions dock{nullptr, [this] { return c; }};
    QTextBrowser* page = dock.findChild<QTextBrowser*>("questionHistory");
    QPushButton* start = dock.findChild<QPushButton*>("goalStart");
    QPushButton* dismiss = dock.findChild<QPushButton*>("goalDismiss");
    QList<MappingGoal> started;
    void SetUp() override {
        ASSERT_TRUE(page && start && dismiss);
        dock.startGoal = [&](MappingGoal goal) { started.append(goal); };
        dock.startCourse = [](LessonCourse) { FAIL() << "Unexpected course start"; };
        dock.controlCourse = [](LessonControl) { FAIL() << "Unexpected lesson command"; };
        dock.resize(370, 690);
        dock.show();
    }
};

TEST_F(AssistantGoals, M23AdvancedTutorialDoesNotOfferSimpleButtonCourse) {
    dock.ask("我想让两个按钮都按下才能开门");
    EXPECT_FALSE(start->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("multisource"));
    dock.ask("教我让按钮先开灯再延时开门");
    EXPECT_FALSE(start->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("multi_manager"));
    EXPECT_TRUE(started.isEmpty());
    EXPECT_EQ(draft.revision(), 0);
}

TEST_F(AssistantGoals, PaceUsesCurrentLanguageAndDoesNotLaunchOrGrade) {
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language,dock); });
    c.course = int(LessonCourse::Block);
    c.chatProgress = 1;
    c.progressMaximum = 4;
    c.lesson = "BLOCK";
    auto* timing = dock.findChild<QAction*>("questionPace");
    auto* yes = dock.findChild<QPushButton*>("reviewTrue");
    ASSERT_TRUE(timing && yes);
    dock.ask("我想让按钮控制滑动门");
    ASSERT_TRUE(start->isVisible());
    timing->trigger();
    EXPECT_FALSE(start->isVisible());
    for (auto* code : {"en","ja","ko","ru","zh-CN"}) {
        SCOPED_TRACE(code);
        switchUiLanguage(code,dock);
        dock.sync();
        EXPECT_EQ(timing->text(),uiText("提示节奏"));
        dock.ask("开始自测");
        ASSERT_TRUE(yes->isVisible());
        timing->trigger();
        EXPECT_FALSE(yes->isVisible());
        EXPECT_TRUE(page->toPlainText().contains(uiText("自动调整仅用于房间练习中的出生点、灯的位置和亮度。")));
        yes->click();
        EXPECT_FALSE(page->toPlainText().contains(uiText("答对了")));
    }
    EXPECT_TRUE(started.isEmpty());
    EXPECT_EQ(draft.revision(),0);
    EXPECT_EQ(c.chatProgress,1);
}

TEST_F(AssistantGoals, AuditReviewCommandsRetireOlderTaskOffers) {
    c.course = int(LessonCourse::Room);
    c.chatProgress = 0;
    c.progressMaximum = 4;
    c.lesson = "房间\n画方块";
    for (auto command : {"练习总结","开始自测","推荐下一课"}) {
        dock.ask("我想让按钮控制滑动门");
        ASSERT_TRUE(start->isVisible());
        dock.ask(command);
        EXPECT_FALSE(start->isVisible()) << command;
        start->click();
        dock.ask("开始任务");
        EXPECT_TRUE(started.isEmpty()) << command;
    }
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantGoals, AuditIdenticalReadOnlyTurnsDoNotRewriteOrDisplaceOtherQuestions) {
    dock.setApiState(AssistantQuestions::ApiState::Enabled);
    dock.findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    c.course = int(LessonCourse::Block);
    c.chatProgress = 1;
    c.progressMaximum = 4;
    c.lesson = "方块\n拖矩形";
    dock.ask("查看任务");
    dock.ask("练习总结");
    const auto first = page->toPlainText();
    const auto version = page->document()->revision();
    for (int i=0; i<10; ++i) dock.ask("练习总结");
    EXPECT_EQ(page->document()->revision(),version);
    EXPECT_EQ(page->toPlainText(),first);
    EXPECT_TRUE(page->toPlainText().contains("查看任务"));
    c.chatProgress = 4;
    c.stageReady = true;
    c.nextCourse = "NEXT";
    c.lesson = "方块\nDONE";
    dock.ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("建议下一课 · NEXT"));
    EXPECT_FALSE(page->toPlainText().contains("拖矩形"));
    dock.ask("开始自测");
    dock.ask("错");
    dock.ask("开始自测");
    dock.ask("对");
    dock.ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("已答对 1，待复习 0"));
}

TEST_F(AssistantGoals, AuditDoNotSilentlyReduceUnsupportedOrCompoundRequests) {
    QList<LessonCourse> choices;
    dock.startCourse = [&](LessonCourse id) { choices << id; };
    for (auto text : {"教我用按钮打开旋转门","带我做两扇滑动门","教我做闪烁的灯",
                      "教我做个带电梯的房间","我想放灯和画方块","我想给墙换纹理并加风扇",
                      "我要做门板和画方块","我想按按钮打开门并换天空盒","我想在房间里放灯和造桥"}) {
        dock.ask(text);
        EXPECT_FALSE(start->isVisible()) << text;
        EXPECT_TRUE(choices.isEmpty()) << text;
        choices.clear();
    }
    dock.ask("教我用按钮打开滑动门");
    EXPECT_EQ(choices,QList<LessonCourse>{LessonCourse::Door});
    dock.ask("我想画方块，然后放灯");
    ASSERT_TRUE(start->isVisible());
    start->click();
    ASSERT_EQ(started.size(),1);
    EXPECT_EQ(started.first().following,QList<LessonCourse>{LessonCourse::Light});
}

TEST_F(AssistantGoals, AuditReviewUsesCurrentReadinessAndStepCount) {
    c.course = int(LessonCourse::Door);
    c.chatProgress = c.progressMaximum = 4;
    c.lesson = "DOOR\nF5";
    dock.ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("先完成当前步骤"));
    c.stageReady = true;
    dock.sync();
    EXPECT_FALSE(page->toPlainText().contains("先完成当前步骤"));
    dock.ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("本次练习已完成"));
    c.progressMaximum = 5;
    c.stageReady = false;
    dock.sync();
    EXPECT_EQ(dock.findChild<QProgressBar*>("questionProgress")->maximum(),5);
    EXPECT_FALSE(page->toPlainText().contains("本次练习已完成"));
}

TEST_F(AssistantGoals, InlineHintKeepsHeadingAndReplacesOnlyCurrentEvidence) {
    c.chatProgress = 1;
    c.course = int(LessonCourse::Door);
    c.lesson = "门板\n第一条旧提示";
    dock.sync();
    const auto header = page->toPlainText().section('\n',0,0);
    ASSERT_TRUE(header.contains("地图助手"));
    int rewrites = 0;
    const auto watch = QObject::connect(page->document(), &QTextDocument::contentsChange, page,
        [&](int pos, int removed, int) { if (removed && pos < header.size()) ++rewrites; });
    for (int i=0; i<12; ++i) {
        c.selected = i%2 ? 0 : -1;
        c.lesson = QString("门板\n当前 <b> & #%1\n下一步").arg(i);
        dock.sync();
        EXPECT_TRUE(page->toPlainText().endsWith(c.lesson));
        EXPECT_FALSE(page->toPlainText().contains("旧提示"));
    }
    QObject::disconnect(watch);
    EXPECT_EQ(rewrites,0);
    EXPECT_FALSE(page->document()->isUndoAvailable());
    dock.ask("哪里错了");
    EXPECT_TRUE(page->toPlainText().contains("哪里错了"));
    c.lesson = "门板\n新步骤";
    dock.sync();
    EXPECT_FALSE(page->toPlainText().contains("哪里错了"));
    EXPECT_TRUE(page->toPlainText().endsWith(c.lesson));
}

TEST_F(AssistantGoals, RapidPicksKeepLatestEvidenceAndFlushOnNewConversation) {
    c.course = int(LessonCourse::Door);
    c.chatProgress = 0;
    c.lesson = "门板\n开始";
    dock.sync();
    dock.setFloating(true);
    QWidget editor;
    editor.show();
    editor.activateWindow();
    editor.setFocus();
    QApplication::processEvents();
    for (int i=0; i<7; ++i) {
        c.selected = i%2 ? -1 : 0;
        c.lesson = QString("门板\n当前 #%1").arg(i);
        dock.sync();
        if (!i) EXPECT_TRUE(page->viewport()->updatesEnabled());
        EXPECT_TRUE(page->toPlainText().endsWith(c.lesson));
    }
    EXPECT_TRUE(QTest::qWaitFor([&] { return page->viewport()->updatesEnabled(); }, 500));
    EXPECT_TRUE(page->toPlainText().endsWith("当前 #6"));
    c.selected = -1;
    dock.sync();
    c.selected = 0;
    dock.sync();
    dock.ask("哪里错了");
    EXPECT_TRUE(page->viewport()->updatesEnabled());
    EXPECT_TRUE(page->toPlainText().contains("当前 #6"));
}

TEST_F(AssistantGoals, MultiStageOfferIsExplicitAndRejectsUnknownParts) {
    dock.ask("我想做个有出生点和灯的房间，然后让按钮控制滑动门，最后完整编译");
    ASSERT_TRUE(start->isVisible());
    EXPECT_TRUE(started.isEmpty());
    const auto text = page->toPlainText();
    EXPECT_TRUE(text.contains("1/3") && text.contains("2/3") && text.contains("3/3"));
    EXPECT_TRUE(text.contains("出生点") && text.contains("func_button") && text.contains("F9"));
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    if (!path.isEmpty()) EXPECT_TRUE(dock.grab().save(path + "/m15-plan.png"));
    dismiss->click();
    for (const auto* bad : {"我想画个方块，再做电梯，最后编译", "我想贴图，然后做一盏会变色的灯",
                           "我想放灯，然后别编译", "我要编译，再换纹理", "我想贴图再贴图",
                           "我想先做个房间，然后让按钮控制旋转门"}) {
        dock.ask(bad);
        EXPECT_FALSE(start->isVisible()) << bad;
    }
    EXPECT_TRUE(started.isEmpty());
    dock.ask("我想先建个房间，再做一个方块");
    ASSERT_TRUE(start->isVisible());
    start->click();
    ASSERT_EQ(started.size(),1);
    EXPECT_EQ(started.first().course,LessonCourse::FirstMap);
    EXPECT_EQ(started.first().following,QList<LessonCourse>{LessonCourse::Block});
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantGoals, PreviewExplainsSequenceAndNeverStartsUntilRequested) {
    const auto bytes = draft.document().originalBytes();
    dock.findChild<QAction*>("questionGoals")->trigger();
    EXPECT_TRUE(page->toPlainText().contains("我想让按钮控制滑动门"));
    dock.ask("我想做一个能出生、有灯的房间，不用编译");
    ASSERT_TRUE(start->isVisible() && dismiss->isVisible());
    const auto preview = page->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(preview.contains("1. 搭建空心房间") && preview.contains("2. 在房间内放置出生点") &&
                preview.contains("3. 在房间内放一盏灯")) << preview.toStdString();
    EXPECT_TRUE(preview.contains("TWHL"));
    EXPECT_FALSE(preview.contains("给墙面贴图") || preview.contains("完整编译结果"));
    dock.ask("查看计划");
    EXPECT_EQ(page->toPlainText().count("任务预览"),1);
    EXPECT_TRUE(started.isEmpty());
    QApplication::processEvents();
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(dock.grab().save(path + "/m14-preview.png"));
    start->click();
    ASSERT_EQ(started.size(),1);
    EXPECT_EQ(started.first().course,LessonCourse::FirstMap);
    EXPECT_EQ(started.first().roomSteps,Room::bit(Room::Room)|Room::bit(Room::Spawn)|Room::bit(Room::Lamp));
    EXPECT_FALSE(start->isVisible());
    dock.ask("开始任务");
    EXPECT_EQ(started.size(),1);
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantGoals, DiscardStaleOffersAndNeverReplaceActiveCourseOnCancel) {
    MapDraft other(draft.document());
    c.course = int(LessonCourse::Door);
    c.chatProgress = 2;
    c.lesson = "ACTIVE_DOOR_STEP";
    for (int n = 0; n < 7; ++n) {
        c.draft = &draft;
        c.selected = -1;
        c.walking = c.paused = false;
        dock.ask("我希望做一个带出生点的小屋");
        ASSERT_TRUE(start->isVisible());
        if (n == 0) dismiss->click();
        if (n == 1) c.draft = &other;
        if (n == 2) c.selected = draft.entityIdAt(0);
        if (n == 3) c.walking = true;
        if (n == 4) c.paused = true;
        if (n == 5) dock.findChild<QPushButton*>("clearQuestions")->click();
        if (n == 6) ASSERT_TRUE(draft.addBox({0,0,0},{32,32,32},"GRID"));
        start->click();
        EXPECT_FALSE(start->isVisible());
        dock.ask("开始任务");
        EXPECT_TRUE(started.isEmpty());
        EXPECT_EQ(c.chatProgress,2);
        EXPECT_EQ(c.course,int(LessonCourse::Door));
    }
    dock.ask("查看任务");
    EXPECT_TRUE(page->toPlainText().contains("ACTIVE_DOOR_STEP"));
}

TEST_F(AssistantGoals, PracticePreservesThePlanButNotProgressOrDraft) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    QApplication::processEvents();
    auto* original = host.activeDocument();
    static_cast<MapEditor*>(original->centralWidget())->showQuestions();
    auto* chat = static_cast<AssistantQuestions*>(original->findChild<QDockWidget*>("assistantQuestions"));
    auto* source = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = source->document().originalBytes();
    chat->ask("我要做一个有灯光和出生点的小房间");
    chat->ask("开始任务");
    auto* progress = original->findChild<QProgressBar*>("questionProgress");
    ASSERT_EQ(progress->maximum(),3);
    original->findChild<QAction*>("questionCoursePractice")->trigger();
    QApplication::processEvents();
    auto* fresh = host.activeDocument();
    ASSERT_NE(fresh,original);
    auto* target = static_cast<EntityStudio*>(fresh->findChild<QWidget*>("mapStudio"))->activeDraft();
    EXPECT_NE(source->documentId(),target->documentId());
    EXPECT_EQ(source->document().originalBytes(),before);
    EXPECT_EQ(fresh->findChild<QProgressBar*>("questionProgress")->maximum(),3);
    EXPECT_EQ(fresh->findChild<QProgressBar*>("questionProgress")->value(),0);
    EXPECT_FALSE(target->canUndo());
}

TEST_F(AssistantGoals, StageNeedsDoorObservationBeforeBuildAndEndsOnLastCourse) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    host.activateWindow();
    QApplication::processEvents();
    host.activeDocument()->findChild<QAction*>("questionPractice")->trigger();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* chat = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    auto* lesson = static_cast<DoorLesson*>(w->findChild<QDialog*>("doorLesson"));
    auto* next = w->findChild<QPushButton*>("questionNext");
    auto* map = editor->viewportLayout()->mapWindow();
    auto* top = map->findChild<QWidget*>("topView");
    auto* camera = map->findChild<QWidget*>("cameraView");
    map->showMaximized();
    QApplication::processEvents();
    chat->ask("我想让按钮控制滑动门，然后编译");
    ASSERT_TRUE(chat->findChild<QPushButton*>("goalStart")->isVisible());
    chat->ask("开始任务");
    editor->frame();
    const auto center = top->rect().center();
    const auto scale = std::clamp(.82f * std::min(top->width()/352.f, top->height()/320.f), .01f, 2.f);
    QTest::mouseClick(top,Qt::LeftButton,{},center + QPoint(qRound(-76*scale),qRound(2*scale)));
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,center);
    top->setFocus();
    QTest::keyClick(top,Qt::Key_K,Qt::ControlModifier);
    ASSERT_EQ(lesson->completedSteps(),4);
    auto* d = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = d->revision();
    EXPECT_TRUE(next->isHidden());
    chat->ask("推荐下一课");
    auto* reviewPage = chat->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(reviewPage);
    EXPECT_TRUE(reviewPage->toPlainText().contains("F5"));
    EXPECT_FALSE(reviewPage->toPlainText().contains("建议下一课"));
    for (bool moved : {false,true}) {
        chat->ask("下一阶段");
        ASSERT_EQ(lesson->course(),LessonCourse::Door);
        top->setFocus();
        QTest::keyClick(top,Qt::Key_F5);
        ASSERT_TRUE(editor->walkingPosition());
        EXPECT_TRUE(next->isHidden());
        QTest::keyClick(camera,Qt::Key_F5);
        ASSERT_TRUE(lesson->awaitingFeedback());
        EXPECT_TRUE(next->isHidden());
        chat->ask(moved ? "我看到门动了" : "门没动");
        EXPECT_EQ(next->isVisible(),moved);
        chat->ask("推荐下一课");
        EXPECT_EQ(reviewPage->toPlainText().contains("建议下一课"),moved);
        EXPECT_EQ(lesson->course(),LessonCourse::Door);
    }
    chat->ask("下一阶段");
    EXPECT_EQ(lesson->course(),LessonCourse::Compile);
    EXPECT_TRUE(next->isHidden());
    EXPECT_EQ(d->revision(),before);
    auto* history = chat->findChild<QTextBrowser*>("questionHistory");
    editor->undo(false);
    auto* repair = chat->findChild<QPushButton*>("questionRepair");
    ASSERT_TRUE(repair && repair->isVisible());
    EXPECT_TRUE(history->toPlainText().contains("targetname") && history->toPlainText().contains("func_button"));
    editor->undo(true);
    EXPECT_TRUE(repair->isHidden());
    chat->ask("复查前面步骤");
    EXPECT_TRUE(history->toPlainText().contains("静态") && history->toPlainText().contains("F5"));
    editor->undo(false);
    const auto changed = d->revision();
    chat->ask("回去修正");
    EXPECT_EQ(lesson->course(),LessonCourse::Door);
    EXPECT_EQ(d->revision(),changed);
    editor->undo(true);
    EXPECT_EQ(lesson->completedSteps(),4);
    EXPECT_TRUE(next->isHidden()); // movement needs a new observation
    chat->ask("结束任务");
    chat->ask("下一阶段");
    EXPECT_TRUE(w->findChild<QProgressBar*>("questionProgress")->isHidden());
}

TEST_F(AssistantGoals, DisplayedExamplesWorkAcrossLanguages) {
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language,dock); });
    for (const auto* code : {"en","ja","ko","ru","zh-CN"}) {
        switchUiLanguage(code,dock);
        dock.sync();
        for (const auto* example : {"我想做个有出生点和灯的房间","我想让按钮控制滑动门",
                                    "我想给墙换纹理","我想调亮一盏灯",
                                    "我想做个有出生点和灯的房间，然后让按钮控制滑动门，最后完整编译"}) {
            started.clear();
            dock.ask(uiText("能做哪些任务？"));
            EXPECT_TRUE(page->toPlainText().contains(uiText(example))) << code;
            dock.ask(uiText(example));
            EXPECT_TRUE(start->isVisible()) << code << example;
            dock.ask(uiText("开始任务"));
            EXPECT_EQ(started.size(),1) << code << example;
        }
    }
}

TEST_F(AssistantGoals, PracticeStartsWithFreshRoomAndKeepsRemainingStages) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    QApplication::processEvents();
    auto* source = host.activeDocument();
    static_cast<MapEditor*>(source->centralWidget())->showQuestions();
    auto* chat = static_cast<AssistantQuestions*>(source->findChild<QDockWidget*>("assistantQuestions"));
    chat->ask("我想建个有灯的房间，然后用按钮开门，最后编译");
    chat->ask("开始任务");
    source->findChild<QAction*>("questionCoursePractice")->trigger();
    QApplication::processEvents();
    auto* fresh = host.activeDocument();
    ASSERT_NE(source,fresh);
    auto* progress = fresh->findChild<QProgressBar*>("questionProgress");
    EXPECT_EQ(progress->maximum(),2);
    EXPECT_EQ(progress->value(),0);
    EXPECT_TRUE(progress->format().contains("1/3"));
    auto* other = static_cast<AssistantQuestions*>(fresh->findChild<QDockWidget*>("assistantQuestions"));
    other->ask("查看计划");
    EXPECT_TRUE(other->findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("3/3"));
    other->ask("结束任务");
    EXPECT_FALSE(source->findChild<QProgressBar*>("questionProgress")->isHidden());
}

TEST_F(AssistantGoals, ReviewCardsCoverTenTopicsWithoutChangingCourseProgress) {
    struct Example { LessonCourse course; int progress; const char* phrase; bool yes; };
    using C = LessonCourse;
    const Example topics[] = {
        {C::Room,0,"排除泄漏",false}, {C::Block,0,"虚线预览",true},
        {C::Bind,0,"func_door",false}, {C::Door,2,"先选按钮",true},
        {C::Door,4,"证明门会移动",false}, {C::Texture,1,"左键取样",true},
        {C::Light,1,"origin",true}, {C::Brightness,2,"第四个数",true},
        {C::Compile,0,"之前编译成功",false}, {C::FirstMap,2,"检查站立空间",false}
    };
    Room room;
    room.done[Room::Room] = room.done[Room::Texture] = true;
    for (const auto& sample : topics) {
        SCOPED_TRACE(sample.phrase);
        c.course = int(sample.course);
        c.chatProgress = sample.progress;
        c.progressMaximum = sample.course == C::FirstMap ? 6 : 4;
        c.room = sample.course == C::FirstMap ? &room : nullptr;
        c.lesson = "TASK\nACTION";
        dock.ask("开始自测");
        EXPECT_TRUE(page->toPlainText().contains(sample.phrase)) << page->toPlainText().toStdString();
        dock.ask(sample.yes ? "对" : "错");
        EXPECT_TRUE(page->toPlainText().contains("答对了"));
        EXPECT_EQ(c.chatProgress,sample.progress);
    }
    dock.ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("已答对 10，待复习 0")) << page->toPlainText().toStdString();
    c.room = nullptr;
}

TEST_F(AssistantGoals, ReviewActionsUseTheCurrentLanguageAndDoNotStartTheProposedLesson) {
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language,dock); });
    c.course = int(LessonCourse::Block);
    c.chatProgress = c.progressMaximum = 4;
    c.lesson = "BLOCK\nDONE";
    c.stageReady = true;
    c.nextCourse = "NEXT_LESSON";
    auto* summary = dock.findChild<QAction*>("questionSummary");
    auto* recommend = dock.findChild<QAction*>("questionRecommend");
    auto* quiz = dock.findChild<QAction*>("questionQuiz");
    auto* yes = dock.findChild<QPushButton*>("reviewTrue");
    ASSERT_TRUE(summary && recommend && quiz && yes);
    for (auto* code : {"en","ja","ko","ru","zh-CN"}) {
        SCOPED_TRACE(code);
        switchUiLanguage(code,dock);
        dock.sync();
        EXPECT_EQ(summary->text(),uiText("练习总结"));
        summary->trigger();
        EXPECT_TRUE(page->toPlainText().contains(uiText("尚未发现重复卡点")));
        recommend->trigger();
        EXPECT_TRUE(page->toPlainText().contains(uiText("建议下一课") + " · NEXT_LESSON"));
        quiz->trigger();
        EXPECT_TRUE(page->toPlainText().contains(uiText("判断题")));
        EXPECT_TRUE(yes->isVisible());
        yes->click();
        EXPECT_TRUE(page->toPlainText().contains(uiText("答对了")));
        EXPECT_EQ(c.chatProgress,4);
    }
    EXPECT_TRUE(started.isEmpty());
}

TEST_F(AssistantGoals, ReviewRespectsDocumentWalkingAndPendingMovement) {
    c.course = int(LessonCourse::Door);
    c.chatProgress = c.progressMaximum = 4;
    c.lesson = "DOOR\nF5";
    c.difficulty = guidance::Skill::Door;
    dock.ask("下一课学什么？");
    EXPECT_TRUE(page->toPlainText().contains("先完成当前步骤"));
    EXPECT_FALSE(page->toPlainText().contains("建议下一课"));
    dock.ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("曾经卡住"));
    dock.ask("考考我");
    auto* yes = dock.findChild<QPushButton*>("reviewTrue");
    ASSERT_TRUE(yes && yes->isVisible());
    c.walking = true;
    dock.sync();
    EXPECT_FALSE(yes->isVisible());
    yes->click();
    dock.ask("开始自测");
    EXPECT_FALSE(yes->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("退出漫游"));
    c.walking = false;
    c.difficulty = guidance::Skill::None;
    MapDraft other(draft.document());
    c.draft = &other;
    dock.ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("尚未发现重复卡点"));
    EXPECT_FALSE(page->toPlainText().contains("曾经卡住"));
    c.draft = &draft;
}

TEST_F(AssistantGoals, StageReviewControlsFollowUiLanguage) {
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language,dock); });
    c.course = int(LessonCourse::Compile);
    c.chatProgress = 0;
    c.stageList = "1/2 A\n2/2 B";
    c.lesson = "2/2 B\nHINT";
    c.stageReview = "1/2 A\nCHECK_PREVIOUS";
    c.repairStage = 0;
    int returns = 0;
    dock.controlCourse = [&](LessonControl control) {
        EXPECT_EQ(control,LessonControl::Repair);
        ++returns;
    };
    auto* action = dock.findChild<QAction*>("questionReviewStages");
    auto* back = dock.findChild<QPushButton*>("questionRepair");
    ASSERT_TRUE(action && back);
    for (auto* code : {"en","ja","ko","ru","zh-CN"}) {
        switchUiLanguage(code,dock);
        dock.sync();
        EXPECT_EQ(action->text(),uiText("复查前面步骤"));
        EXPECT_EQ(back->text(),uiText("回去修正"));
        action->trigger();
        EXPECT_TRUE(page->toPlainText().contains("CHECK_PREVIOUS"));
        back->click();
    }
    EXPECT_EQ(returns,5);
}

TEST_F(AssistantGoals, ChainPlanIsReadOnlyAndHonorsTheLanguageAndPause) {
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language,dock); });
    c.course = int(LessonCourse::Compile);
    c.chatProgress = 0;
    c.stageList = "1/2 A\n2/2 B";
    c.lesson = "2/2 B\nBUILD";
    c.stageReview = "1/2 A\nBAD_FIELD";
    c.repairStage = 0;
    int changes = 0;
    dock.controlCourse = [&](LessonControl) { ++changes; };
    auto* plan = dock.findChild<QAction*>("questionRepairPlan");
    ASSERT_TRUE(plan);
    for (auto* code : {"en","ja","ko","ru","zh-CN"}) {
        switchUiLanguage(code,dock);
        dock.sync();
        EXPECT_EQ(plan->text(),uiText("修正顺序"));
        plan->trigger();
        EXPECT_TRUE(page->toPlainText().contains("BAD_FIELD"));
    }
    for (auto* query : {"不要回去修正","为什么要回去修正","我改好了，还有哪几步没过？","先修哪一步"}) {
        dock.ask(query);
        EXPECT_EQ(changes,0);
    }
    c.paused = true;
    plan->trigger();
    EXPECT_TRUE(page->toPlainText().contains("已暂停"));
    EXPECT_FALSE(page->toPlainText().contains("BAD_FIELD"));
    c.paused = false;
    c.walking = true;
    dock.ask("修正顺序");
    EXPECT_TRUE(page->toPlainText().contains("退出漫游"));
    c.walking = false;
    c.stageReview.clear();
    c.repairStage = -1;
    dock.ask("修正顺序");
    EXPECT_TRUE(page->toPlainText().contains("还没有可复查的前序阶段"));
    EXPECT_EQ(changes,0);
    EXPECT_TRUE(started.isEmpty());
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantGoals, StageReviewRequiresExplicitReturnAndRejectsStaleClicks) {
    c.course = int(LessonCourse::Compile);
    c.chatProgress = 0;
    c.stageList = "1/2 A\n2/2 B";
    c.lesson = "2/2 B\nHINT";
    c.stageReview = "1/2 A\nCHECK_PREVIOUS";
    c.repairStage = 0;
    int returns = 0;
    dock.controlCourse = [&](LessonControl control) {
        EXPECT_EQ(control,LessonControl::Repair);
        ++returns;
    };
    dock.sync();
    auto* back = dock.findChild<QPushButton*>("questionRepair");
    ASSERT_TRUE(back && back->isVisible());
    for (auto* q : {"复查前面步骤","复查前面阶段","检查之前的步骤","前面的步骤还对吗？"}) {
        dock.ask(q);
        EXPECT_TRUE(page->toPlainText().contains("CHECK_PREVIOUS"));
    }
    for (auto* q : {"先别回去修正","为什么要回去修正","取消计划"}) dock.ask(q);
    EXPECT_EQ(returns,0);
    ASSERT_TRUE(draft.addBox({0,0,0},{64,64,64},"GRID"));
    back->click(); // this button was rendered for the previous revision
    EXPECT_EQ(returns,0);
    dock.ask("回去修正");
    EXPECT_EQ(returns,1);
    c.repairStage = -1;
    c.stageReview = "OK_NOW";
    dock.sync();
    EXPECT_TRUE(back->isHidden());
    dock.ask("返回出错阶段");
    EXPECT_TRUE(page->toPlainText().contains("OK_NOW"));
    EXPECT_EQ(returns,1);
    c.repairStage = 0;
    c.walking = true;
    dock.sync();
    dock.ask("回去修正");
    EXPECT_TRUE(back->isHidden());
    EXPECT_EQ(returns,1);
}

TEST_F(AssistantGoals, M32PlanConversations) {
    QFile cases(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/assistant_m32.tsv"));
    ASSERT_TRUE(cases.open(QIODevice::ReadOnly));
    const auto bytes = draft.document().originalBytes();
    int total = 0, correct = 0;
    while (!cases.atEnd()) {
        auto turns = QString::fromUtf8(cases.readLine()).trimmed().split('\t');
        ASSERT_GE(turns.size(), 2);
        const auto expected = turns.takeFirst();
        SCOPED_TRACE(turns.join(" / ").toStdString());
        dock.leaveDocument();
        started.clear();
        for (const auto& question : turns) {
            dock.ask(question);
            ASSERT_TRUE(started.isEmpty());
            EXPECT_EQ(draft.document().originalBytes(), bytes);
            EXPECT_FALSE(draft.canUndo());
        }
        const bool offered = start->isVisible();
        EXPECT_EQ(offered, expected != "none");
        dock.ask("开始任务");
        EXPECT_EQ(started.size(), offered ? 1 : 0);
        QString actual = "none";
        if (!started.isEmpty()) {
            const auto goal = started.constFirst();
            actual = lessonInfo(goal.course).id;
            if (goal.roomSteps) {
                EXPECT_EQ(goal.course, LessonCourse::FirstMap);
                EXPECT_TRUE(goal.roomSteps & Room::bit(Room::Room));
                actual = "room";
                const QStringList names{"room","paint","spawn","lamp","brightness","compile"};
                for (int i=1; i<Room::Count; ++i)
                    if (goal.roomSteps & Room::bit(Room::Step(i))) actual += "+" + names.at(i);
            }
            for (const auto stage : goal.following) actual += ">" + lessonInfo(stage).id;
        }
        EXPECT_EQ(actual, expected) << actual.toStdString() << " vs " << expected.toStdString();
        correct += actual == expected;
        ++total;
    }
    EXPECT_EQ(total, 40);
    RecordProperty("plans_correct", correct);
    RecordProperty("plans_total", total);
}

TEST_F(AssistantGoals, M32PreviewIsAtomicAndRecoveryCannotCrossDocuments) {
    dock.setApiState(AssistantQuestions::ApiState::Enabled);
    dock.findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    const auto preview = [&] { return page->toPlainText().section("AI 助手", -1); };
    dock.ask("我想做个有灯的房间，最后编译");
    ASSERT_TRUE(start->isVisible());
    const auto first = preview();
    EXPECT_TRUE(first.contains("撤回刚才的调整"));
    dock.ask("再加个出生点");
    ASSERT_TRUE(start->isVisible());
    EXPECT_TRUE(preview().contains("出生点") && preview().contains("完整编译"));
    dock.ask("撤回刚才的调整");
    EXPECT_EQ(preview(), first);
    dock.ask("再加出生点，然后做电梯");
    EXPECT_FALSE(start->isVisible());
    EXPECT_TRUE(preview().contains("恢复上一版计划"));
    dock.ask("恢复上一版计划");
    EXPECT_EQ(preview(), first);
    ASSERT_TRUE(start->isVisible());
    dock.ask("再加上贴图");
    dock.ask("取消计划");
    dock.ask("恢复上一版计划");
    EXPECT_FALSE(start->isVisible());

    MapDraft other(draft.document());
    dock.ask("我想做个有灯的房间");
    dock.ask("再加个出生点");
    c.draft = &other;
    dock.ask("撤回刚才的调整");
    dock.ask("开始任务");
    EXPECT_TRUE(started.isEmpty());
    EXPECT_FALSE(draft.canUndo() || other.canUndo());
    c.draft = &draft;
}

TEST_F(AssistantGoals, M32NumberedStageChangesUseTheVisibleOrder) {
    using enum LessonCourse;
    const auto original = "我想画一个方块，然后贴图，再放灯，最后完整编译";
    const auto check = [&](const QStringList& edits, QList<LessonCourse> expected) {
        SCOPED_TRACE(edits.join(" / ").toStdString());
        dock.leaveDocument();
        started.clear();
        dock.ask(original);
        for (const auto& edit : edits) dock.ask(edit);
        EXPECT_TRUE(started.isEmpty());
        EXPECT_EQ(start->isVisible(), !expected.isEmpty());
        dock.ask("按计划开始");
        if (expected.isEmpty()) EXPECT_TRUE(started.isEmpty());
        else {
            ASSERT_EQ(started.size(), 1);
            EXPECT_EQ(started.first().course, expected.takeFirst());
            EXPECT_EQ(started.first().following, expected);
        }
    };
    check({"把第三阶段挪到第二阶段前面"}, {Block, Light, Texture, Compile});
    check({"把第 3 阶段放到第 2 阶段之前", "删掉第二阶段"}, {Block, Texture, Compile});
    check({"去掉最后一个阶段", "把第二阶段换成做门板"}, {Block, Bind, Light});
    check({"把贴图换成门板"}, {Block, Bind, Light, Compile});
    check({"把第1阶段放在第三阶段后面"}, {Texture, Light, Block, Compile});
    check({"移除第2阶段", "查看计划", "撤回刚才的调整"}, {Block, Texture, Light, Compile});
    check({"删掉第五阶段"}, {});
    check({"把第四阶段移到第一阶段之前"}, {});
    check({"把第二阶段换成电梯"}, {});
    check({"把第二阶段移到贴图之后"}, {});
    check({"把第三阶段移到第二阶段之前，删除第二阶段"}, {});
    check({"把放灯改成贴图"}, {});
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantGoals, M32ComplexBriefKeepsDependenciesAndRejectsExtraFeatures) {
    dock.ask("请帮我设计一个房间，先放置出生点，再贴图，接着放一盏灯并调整亮度，然后做门板，用按钮打开它，最后按 F9");
    ASSERT_TRUE(start->isVisible());
    dock.ask("去掉第三阶段");
    ASSERT_TRUE(start->isVisible());
    start->click();
    ASSERT_EQ(started.size(), 1);
    EXPECT_EQ(started.first().roomSteps, Room::bit(Room::Room) | Room::bit(Room::Texture) |
              Room::bit(Room::Spawn) | Room::bit(Room::Lamp) | Room::bit(Room::Brightness));
    EXPECT_EQ(started.first().following, (QList<LessonCourse>{LessonCourse::Bind, LessonCourse::Compile}));
    for (const auto* q : {"请帮我设计一个有电梯的房间，再用按钮打开旋转门",
                          "帮我设计一个房间，先放灯，再加个浴缸，然后编译",
                          "我想做个有灯的房间，再放一盏灯，接着做门板",
                          "我想做一个带两个出生点的房间，然后用按钮开门"}) {
        dock.ask(q);
        EXPECT_FALSE(start->isVisible()) << q;
    }
    dock.ask("我想做个有灯的房间，然后用按钮开门");
    dock.ask("删掉第一阶段");
    EXPECT_FALSE(start->isVisible());
    EXPECT_EQ(started.size(), 1);
}

TEST_F(AssistantGoals, M32AChangedPlanDoesNotStartUntilConfirmation) {
    dock.ask("我想做个有出生点的房间，最后编译");
    dock.ask("然后用按钮开门");
    const auto reply = page->toPlainText().section("AI 助手", -1);
    EXPECT_TRUE(reply.contains("1/3") && reply.contains("2/3") && reply.contains("3/3"));
    EXPECT_EQ(reply.count("完整编译结果"), 1);
    EXPECT_TRUE(reply.indexOf("出生点") < reply.indexOf("func_button"));
    EXPECT_TRUE(reply.indexOf("func_button") < reply.indexOf("完整编译结果"));
    EXPECT_TRUE(started.isEmpty());
    start->click();
    ASSERT_EQ(started.size(), 1);
    EXPECT_EQ(started.first().following, (QList<LessonCourse>{LessonCourse::Door, LessonCourse::Compile}));
    dock.ask("恢复上一版计划");
    dock.ask("开始任务");
    EXPECT_EQ(started.size(), 1);
}

TEST_F(AssistantGoals, M32ConversationalEditsAndAdditionalObjects) {
    dock.ask("我想搭一间小屋，然后用按钮开门，最后编译");
    dock.ask("我还想再加一个出生点");
    EXPECT_TRUE(start->isVisible());
    dock.ask("请再添加一盏灯");
    EXPECT_TRUE(start->isVisible());
    dock.ask("那就先不编译了，其他都不变");
    ASSERT_TRUE(start->isVisible());
    start->click();
    ASSERT_EQ(started.size(), 1);
    EXPECT_EQ(started.first().following, QList<LessonCourse>{LessonCourse::Door});
    EXPECT_EQ(started.first().roomSteps, Room::bit(Room::Room) | Room::bit(Room::Spawn) | Room::bit(Room::Lamp));
    for (const auto* q : {"再加一盏灯", "再放一个出生点", "另外加一个点光源"}) {
        dock.ask("我想做个有灯和出生点的房间");
        ASSERT_TRUE(start->isVisible());
        dock.ask(q);
        EXPECT_FALSE(start->isVisible()) << q;
        const auto reply = page->toPlainText().section("AI 助手", -1);
        EXPECT_TRUE(reply.contains(QString(q).contains("出生点") ? "一个出生点" : "一盏灯")) << q;
    }
    dock.ask("我想做个有灯的房间，再放一盏灯");
    EXPECT_FALSE(start->isVisible());
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantGoals, OrderedChinesePlans) {
    QFile f(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/assistant_m15.tsv"));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    QJsonArray misses;
    QSet<QString> seen;
    while (!f.atEnd()) {
        const auto row = QString::fromUtf8(f.readLine()).trimmed();
        const auto expected = row.section('\t',0,0), question = row.section('\t',1);
        ASSERT_FALSE(question.isEmpty() || seen.contains(question));
        seen.insert(question);
        started.clear();
        dock.leaveDocument();
        dock.ask(question);
        ASSERT_TRUE(started.isEmpty());
        QString actual = "none";
        if (start->isVisible()) {
            start->click();
            ASSERT_EQ(started.size(),1);
            const auto& goal = started.constFirst();
            actual = lessonInfo(goal.course).id;
            for (const auto course : goal.following) actual += "+" + lessonInfo(course).id;
            if (goal.course == LessonCourse::FirstMap) {
                EXPECT_TRUE(goal.roomSteps & Room::bit(Room::Room));
                EXPECT_FALSE(goal.roomSteps & Room::bit(Room::Compile));
                if (question.contains("出生")) EXPECT_TRUE(goal.roomSteps & Room::bit(Room::Spawn));
                if (question.contains("灯")) EXPECT_TRUE(goal.roomSteps & Room::bit(Room::Lamp));
                if (question.contains("贴图")) EXPECT_TRUE(goal.roomSteps & Room::bit(Room::Texture));
            }
        }
        if (actual != expected) misses.append(QJsonObject{{"expected",expected},{"q",question},{"actual",actual}});
        EXPECT_FALSE(draft.canUndo());
    }
    ASSERT_EQ(seen.size(),48);
    const auto out = qEnvironmentVariable("GAMS_ASSISTANT_QA");
    if (!out.isEmpty()) {
        QFile results(out + "/m15.json");
        ASSERT_TRUE(results.open(QIODevice::WriteOnly | QIODevice::Truncate));
        results.write(QJsonDocument(QJsonObject{{"total",int(seen.size())},{"misses",misses}}).toJson());
    }
    EXPECT_TRUE(misses.isEmpty()) << QJsonDocument(misses).toJson().toStdString();
}

TEST_F(AssistantGoals, ChineseIntentCases) {
    QFile f(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/assistant_m14.tsv"));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    QJsonArray misses;
    QSet<QString> seen;
    const auto bytes = draft.document().originalBytes();
    while (!f.atEnd()) {
        const auto row = QString::fromUtf8(f.readLine()).trimmed();
        const auto expected = row.section('\t',0,0), question = row.section('\t',1);
        ASSERT_FALSE(question.isEmpty() || seen.contains(question));
        seen.insert(question);
        started.clear();
        dock.leaveDocument();
        dock.ask(question);
        ASSERT_TRUE(started.isEmpty());
        QString actual = "none";
        if (start->isVisible()) {
            dock.ask("按计划开始");
            ASSERT_EQ(started.size(),1);
            const auto goal = started.first();
            actual = lessonInfo(goal.course).id;
            if (goal.roomSteps) {
                actual = "room";
                const QStringList tags{"room","paint","spawn","lamp","brightness","compile"};
                for (int i = 1; i < Room::Count; ++i)
                    if (goal.roomSteps & Room::bit(Room::Step(i))) actual += "+" + tags.at(i);
            }
        } else if (dock.findChild<QPushButton*>("pickDoor")->isVisible()) actual = "choice";
        if (actual != expected) misses.append(QJsonObject{{"expected",expected},{"q",question},{"actual",actual}});
        EXPECT_EQ(draft.document().originalBytes(),bytes);
        EXPECT_FALSE(draft.canUndo());
    }
    ASSERT_EQ(seen.size(),120);
    const auto out = qEnvironmentVariable("GAMS_ASSISTANT_QA");
    if (!out.isEmpty()) {
        QFile results(out + "/m14.json");
        ASSERT_TRUE(results.open(QIODevice::WriteOnly | QIODevice::Truncate));
        results.write(QJsonDocument(QJsonObject{{"total",int(seen.size())},{"misses",misses}}).toJson());
    }
    EXPECT_TRUE(misses.isEmpty()) << QJsonDocument(misses).toJson().toStdString();
}
} // namespace
} // namespace gams
