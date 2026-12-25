#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/assistant_questions.h"
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/window.h"
#include <QFile>
#include <QAction>
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QTextBrowser>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
class AssistantFollowUp : public ::testing::Test {
  protected:
    MapDraft draft{MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "light"
"origin" "16 0 80"
"_light" "255 200 120 0"
}
{
"classname" "light"
"origin" "128 0 128"
"_light" "255 255 255 200"
}
)").value()};
    int first = draft.entityIdAt(1), second = draft.entityIdAt(2);
    QuestionContext context{&draft,nullptr,first};
    AssistantQuestions dock{nullptr, [this] { return context; }};
    QTextBrowser* page = dock.findChild<QTextBrowser*>("questionHistory");
    QString ask(const QString& q) {
        dock.ask(q);
        return page->toPlainText().section("AI 助手",-1);
    }
    void contains(const QString& q, const QString& expected) {
        const auto actual = ask(q);
        EXPECT_TRUE(actual.contains(expected)) << q.toStdString() << " -> " << actual.toStdString();
    }
    void change(int id, const QString& value) {
        ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set,id,draft.pairId(id,1),"origin",value}}));
        dock.sync();
    }
};

TEST_F(AssistantFollowUp, ConversationChoiceAndComparisonKeepTheSelection) {
    dock.resize(380,660);
    dock.show();
    contains("origin","16 0 80");
    context.selected = second;
    const auto prompt = ask("它现在是多少呀？");
    EXPECT_TRUE(prompt.contains("请指明") && prompt.contains("#1") && prompt.contains("#2"));
    EXPECT_FALSE(prompt.contains("16 0 80") || prompt.contains("128 0 128"));
    auto* old = dock.findChild<QPushButton*>("referenceOld");
    auto* current = dock.findChild<QPushButton*>("referenceCurrent");
    auto* compare = dock.findChild<QPushButton*>("referenceCompare");
    ASSERT_TRUE(old && current && compare);
    ASSERT_TRUE(old->isVisible());
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty()) EXPECT_TRUE(dock.grab().save(out + "/m20-choice.png"));
    compare->click();
    EXPECT_TRUE(page->toPlainText().contains("16 0 80") && page->toPlainText().contains("128 0 128"));
    old->click();
    const auto oldOnly = page->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(oldOnly.contains("16 0 80") && !oldOnly.contains("128 0 128"));
    EXPECT_FALSE(old->isVisible());
    contains("那亮度呢","255 200 120 0");
    const auto pair = ask("对比一下");
    EXPECT_TRUE(pair.contains("255 200 120 0") && pair.contains("255 255 255 200"));
    ASSERT_TRUE(current->isVisible());
    current->click();
    contains("那位置呢","128 0 128");
    EXPECT_EQ(context.selected,second);
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantFollowUp, ConversationRechecksBothAndRejectsStaleActions) {
    dock.show();
    contains("origin","16 0 80");
    context.selected = second;
    contains("那亮度呢","请指明");
    contains("看刚才的","255 200 120 0");
    contains("刚才那盏灯的位置呢","16 0 80");
    contains("对比一下","128 0 128");
    auto* compare = dock.findChild<QPushButton*>("referenceCompare");
    ASSERT_TRUE(compare);
    change(first,"8 32 96");
    EXPECT_FALSE(compare->isVisible());
    compare->click();
    EXPECT_FALSE(page->toPlainText().contains("8 32 96"));
    contains("对比一下","8 32 96");
    ASSERT_TRUE(draft.undo());
    contains("对比一下","16 0 80");
    ASSERT_TRUE(draft.removePoint(first));
    contains("对比一下","已删除");
    EXPECT_FALSE(page->toPlainText().contains("128 0 128"));
    EXPECT_FALSE(compare->isVisible());
}

TEST_F(AssistantFollowUp, ConversationLimitsAndNegation) {
    for (const auto& q : {"不要对比一下","别看刚才的","不用看选中的","不是问它的坐标","暂时别看它的坐标了"}) {
        context.selected = first;
        contains("origin","16 0 80");
        context.selected = second;
        const auto answer = ask(q);
        EXPECT_FALSE(answer.contains("16 0 80") || answer.contains("128 0 128"));
    }
    context.selected = first;
    contains("origin","16 0 80");
    context.selected = second;
    context.multiple = true;
    context.selection = {first,second};
    contains("对比一下","请指明");
    context.multiple = false;
    context.selection.clear();
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set,second,draft.pairId(second,0),"classname","info_target"}}));
    contains("对比一下","请指明");
    context.paused = true;
    contains("对比一下","已暂停");
    context.paused = false;
    dock.leaveDocument();
    contains("看刚才的","请指明");
}

TEST_F(AssistantFollowUp, ConversationQuestionsNeverStartATask) {
    int calls = 0;
    dock.startGoal = [&](MappingGoal) { ++calls; };
    dock.startCourse = [&](LessonCourse) { ++calls; };
    dock.controlCourse = [&](LessonControl) { ++calls; };
    contains("我想看看这盏灯的亮度","255 200 120 0");
    contains("那位置呢","16 0 80");
    context.selected = second;
    contains("它现在是多少呀","请指明");
    contains("看选中的","128 0 128");
    EXPECT_EQ(calls,0);
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantFollowUp, ConversationShowsRawValuesWithoutInferringDefaults) {
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append,first,0,"targetname","0"},
                                              {PairAction::Append,second,0,"targetname",""}}));
    contains("targetname","targetname = 0");
    context.selected = second;
    const auto pair = ask("对比一下");
    EXPECT_TRUE(pair.contains("targetname = 0") && pair.contains("空字符串"));
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Remove,second,draft.pairId(second,3),"targetname",{}}}));
    contains("对比一下","草稿未填写");
    EXPECT_EQ(draft.revision(),2);
    EXPECT_EQ(context.selected,second);
}

TEST_F(AssistantFollowUp, ConversationCorpus) {
    QFile f(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/assistant_m20.tsv"));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    QJsonArray misses;
    QSet<QString> seen;
    const auto bytes = draft.document().originalBytes();
    while (!f.atEnd()) {
        const auto row = QString::fromUtf8(f.readLine()).trimmed();
        ASSERT_TRUE(!row.isEmpty() && !seen.contains(row));
        seen.insert(row);
        const auto kind = row.section('\t',0,0), q = row.section('\t',1);
        context = {&draft,nullptr,first};
        dock.leaveDocument();
        QStringList expected, forbidden;
        if (kind == "inspection") {
            dock.ask("检查所选");
            expected << "亮度为零";
        } else if (kind == "build") {
            context.compilerIssues = [] { return QStringList{"OLD_RESULT"}; };
            dock.ask("上次编译怎么样");
            context.compilerIssues = [] { return QStringList{"LATEST_RESULT"}; };
            dock.refreshBuildAnswers();
            expected << "LATEST_RESULT";
            forbidden << "OLD_RESULT";
        } else if (kind == "lesson") {
            context.course = int(LessonCourse::Room);
            context.chatProgress = 1;
            context.lesson = "FIRST_STEP";
            dock.ask("下一步");
            context.chatProgress = 2;
            context.lesson = "NEW_STEP";
            expected << "NEW_STEP";
            forbidden << "FIRST_STEP";
        } else {
            dock.ask("origin");
            if (kind != "field" && kind != "brightness") context.selected = second;
            if (kind == "clarify") expected << "请指明" << "#1" << "#2";
            if (kind == "brightness") expected << "255 200 120 0";
            if (kind == "pair" || kind == "old" || kind == "field") expected << "16 0 80";
            else forbidden << "16 0 80";
            if (kind == "pair" || kind == "current") expected << "128 0 128";
            else forbidden << "128 0 128";
        }
        ASSERT_FALSE(expected.isEmpty());
        const auto id = context.selected;
        const auto actual = ask(q);
        bool ok = true;
        for (const auto& word : expected) if (!actual.contains(word)) ok = false;
        for (const auto& word : forbidden) if (actual.contains(word)) ok = false;
        if (!ok) misses.append(QJsonObject{{"kind",kind},{"q",q},{"answer",actual.left(120)}});
        EXPECT_EQ(context.selected,id);
        EXPECT_EQ(draft.document().originalBytes(),bytes);
        EXPECT_FALSE(draft.canUndo());
    }
    ASSERT_EQ(seen.size(),54);
    const auto out = qEnvironmentVariable("GAMS_ASSISTANT_QA");
    if (!out.isEmpty()) {
        QFile result(out + "/m20.json");
        ASSERT_TRUE(result.open(QIODevice::WriteOnly | QIODevice::Truncate));
        result.write(QJsonDocument(QJsonObject{{"total",int(seen.size())},{"misses",misses}}).toJson());
    }
    EXPECT_TRUE(misses.isEmpty()) << QJsonDocument(misses).toJson().toStdString();
}

TEST_F(AssistantFollowUp, ReReadsFieldAfterChangesUndoAndRedo) {
    contains("origin","16 0 80");
    contains("现在的值是多少？","草稿版本未变");
    change(first,"32 1 96");
    EXPECT_FALSE(page->toPlainText().contains("16 0 80"));
    contains("我改好了，再看看","32 1 96");
    contains("那从哪来的","origin");
    ASSERT_TRUE(draft.undo());
    contains("撤销了，再查一下","16 0 80");
    ASSERT_TRUE(draft.redo());
    contains("刚才那个现在是多少","32 1 96");
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Remove,first,draft.pairId(first,1),"origin",{}}}));
    contains("现在呢","草稿未填写");
}

TEST_F(AssistantFollowUp, ExplicitOldObjectAndCurrentSelectionStaySeparate) {
    contains("origin","16 0 80");
    context.selected = second;
    dock.sync();
    EXPECT_FALSE(page->toPlainText().contains("16 0 80"));
    contains("现在呢","请指明");
    contains("刚才那个现在的值是多少","16 0 80");
    EXPECT_EQ(context.selected,second);
    contains("那现在是多少","16 0 80");
    contains("这个实体的坐标","128 0 128");
    contains("刚才那个呢","128 0 128");
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantFollowUp, MissingObjectDoesNotFallBackToAnotherLight) {
    contains("_light","255 200 120 0");
    ASSERT_TRUE(draft.removePoint(first));
    context.selected = second;
    contains("刚才那个呢","已删除");
    EXPECT_FALSE(page->toPlainText().contains("255 255 255 200"));
    ASSERT_TRUE(draft.undo());
    contains("刚才那个呢","255 200 120 0");
}

TEST_F(AssistantFollowUp, ClearCloseAndOtherDocumentsForgetTheTarget) {
    MapDraft other(draft.document());
    for (int action = 0; action < 5; ++action) {
        context.draft = &draft;
        dock.show();
        contains("origin","16 0 80");
        if (action == 0) dock.findChild<QPushButton*>("clearQuestions")->click();
        if (action == 1) context.draft = &other;
        if (action == 2) dock.leaveDocument();
        if (action == 3) dock.close();
        if (action == 4) {
            context.walking = true;
            contains("再查一次","退出漫游");
            context.walking = false;
        }
        contains("刚才那个呢","请指明");
        EXPECT_FALSE(page->toPlainText().contains("16 0 80"));
    }
}

TEST_F(AssistantFollowUp, RechecksSelectionAndNeverInfersSuccessFromWords) {
    contains("_light","255 200 120 0");
    contains("刚才那个为什么还不行","亮度为零");
    contains("检查所选","亮度为零");
    contains("我改好了，接下来呢","亮度为零");
    contains("刚才那个为什么还不行","亮度为零");
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set,first,draft.pairId(first,2),"_light","255 200 120 150"}}));
    contains("再检查一次","Inspector");
    EXPECT_FALSE(page->toPlainText().contains("亮度为零"));
    EXPECT_FALSE(page->toPlainText().contains("已完成"));
    EXPECT_EQ(draft.revision(),1);
}

TEST_F(AssistantFollowUp, DoesNotFollowAnOldClassOrUnboundedHistory) {
    contains("origin","16 0 80");
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set,first,draft.pairId(first,0),"classname","info_target"}}));
    contains("刚才那个呢","类型已改变");
    ASSERT_TRUE(draft.undo());
    contains("origin","16 0 80");
    for (int i = 0; i < 9; ++i) change(second, QString::number(i) + " 0 128");
    contains("刚才那个呢","请指明");
}

TEST_F(AssistantFollowUp, BuildFollowUpUsesLatestResultAndRevision) {
    BuildEvidence record;
    BuildRequest request;
    request.draft = BuildMapRevision::capture(draft);
    record.begin(request);
    record.finish("old_report","failed",{});
    context.compilerIssues = [&] { return record.summary(&draft); };
    contains("上次编译怎么样","old_report");
    request.includeRad = false;
    record.begin(request);
    dock.refreshBuildAnswers();
    contains("现在呢","正在编译");
    EXPECT_FALSE(page->toPlainText().contains("old_report"));
    record.finish("fresh_report","succeeded",{});
    dock.refreshBuildAnswers();
    contains("刚才那个通过了吗","局部编译");
    change(first,"48 0 80");
    contains("我改完了","旧编译记录");
    EXPECT_FALSE(record.pending());
}

TEST_F(AssistantFollowUp, RechecksOriginalButtonWithoutChangingSelection) {
    ASSERT_TRUE(draft.addBox({0,0,0},{16,8,64},"DOOR"));
    auto door = gams::fixtures::bindBrush(draft, 0,0,"func_door");
    ASSERT_TRUE(door);
    ASSERT_TRUE(draft.addBox({32,0,0},{48,16,16},"BUTTON"));
    auto button = gams::fixtures::bindBrush(draft, 0,0,"func_button");
    ASSERT_TRUE(button);
    const int a = button.value().first, b = door.value().first;
    context.selected = a;
    contains("门为什么打不开","未填写");
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append,a,0,"target","gate"},
                                              {PairAction::Append,b,0,"targetname","gate"}}));
    context.selected = b;
    contains("刚才那个为什么还不行","按 F5");
    EXPECT_EQ(context.selected,b);
    ASSERT_TRUE(draft.undo());
    contains("刚才那个再检查一下","未填写");
}

TEST_F(AssistantFollowUp, PauseCourseChangeAndMultiSelectionRequireFreshEvidence) {
    context.course = int(LessonCourse::FirstMap);
    context.chatProgress = 1;
    context.lesson = "STEP_A";
    contains("origin","16 0 80");
    context.paused = true;
    contains("刚才那个呢","已暂停");
    context.paused = false;
    contains("刚才那个呢","请指明");
    contains("origin","16 0 80");
    context.course = int(LessonCourse::Door);
    context.lesson = "STEP_B";
    contains("刚才那个呢","请指明");
    contains("我改好了，接下来呢","STEP_B");
    context.multiple = true;
    context.selection = {first,second};
    dock.ask("检查所选");
    contains("刚才那个呢","请指明");
}
TEST_F(AssistantFollowUp, QuickRecheckUsesSameEvidenceAsTyping) {
    contains("检查所选","亮度为零");
    context.selected = second;
    dock.sync();
    auto* action = dock.findChild<QAction*>("questionRecheck");
    ASSERT_TRUE(action);
    action->trigger();
    EXPECT_TRUE(page->toPlainText().contains("亮度为零"));
    EXPECT_EQ(context.selected,second);
    EXPECT_FALSE(draft.canUndo());
}

TEST_F(AssistantFollowUp, ChineseDialogues) {
    QFile f(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/assistant_m13.tsv"));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    QJsonArray misses;
    QSet<QString> seen;
    const auto bytes = draft.document().originalBytes();
    while (!f.atEnd()) {
        const auto row = QString::fromUtf8(f.readLine()).trimmed();
        ASSERT_TRUE(!row.isEmpty() && !seen.contains(row));
        seen.insert(row);
        const auto kind = row.section('\t',0,0), question = row.section('\t',1);
        context = {&draft,nullptr,first};
        dock.leaveDocument();
        QString expected;
        if (kind == "field" || kind == "old" || kind == "clarify") {
            dock.ask("origin");
            if (kind != "field") context.selected = second;
            expected = kind == "clarify" ? "请指明" : "16 0 80";
        } else if (kind == "build") {
            context.compilerIssues = [] { return QStringList{"OLD_RESULT"}; };
            dock.ask("上次编译怎么样");
            context.compilerIssues = [] { return QStringList{"LATEST_RESULT"}; };
            dock.refreshBuildAnswers();
            expected = "LATEST_RESULT";
        } else if (kind == "inspection") {
            dock.ask("检查所选");
            expected = "亮度为零";
        } else {
            ASSERT_EQ(kind,"lesson");
            context.lesson = "FIRST_STEP";
            context.course = int(LessonCourse::Room);
            context.chatProgress = 1;
            dock.ask("下一步");
            context.chatProgress = 2;
            context.lesson = "NEW_STEP";
            expected = "NEW_STEP";
        }
        const auto actual = ask(question);
        if (!actual.contains(expected) || actual.contains("OLD_RESULT") || actual.contains("FIRST_STEP"))
            misses.append(QJsonObject{{"kind",kind},{"q",question},{"expected",expected},{"answer",actual.left(120)}});
        EXPECT_EQ(draft.document().originalBytes(),bytes);
        EXPECT_FALSE(draft.canUndo());
    }
    ASSERT_EQ(seen.size(),72);
    const auto out = qEnvironmentVariable("GAMS_ASSISTANT_QA");
    if (!out.isEmpty()) {
        QFile result(out + "/m13.json");
        ASSERT_TRUE(result.open(QIODevice::WriteOnly | QIODevice::Truncate));
        result.write(QJsonDocument(QJsonObject{{"total",int(seen.size())},{"misses",misses}}).toJson());
    }
    EXPECT_TRUE(misses.isEmpty()) << QJsonDocument(misses).toJson().toStdString();
}
} // namespace
} // namespace gams
