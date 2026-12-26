#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/assistant_questions.h"
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/user_preferences.h"
#include "apps/desktop/viewport_layout.h"
#include "services/tutorials/reading.h"
#include "services/compiler/map_diagnostics.h"
#include <QMdiSubWindow>
#include "apps/desktop/window.h"
#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QRadioButton>
#include <QTableWidget>
#include <QTimer>
#include <QElapsedTimer>
#include <algorithm>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QLabel>
#include <QScopeGuard>
#include <QScrollBar>
#include <QProgressBar>
#include <QLineEdit>
#include <QPushButton>
#ifdef GAMS_GEMINI_ASSISTANT
#include "apps/desktop/gemini_settings.h"
#include <QTabWidget>
#endif
#if defined(GAMS_LOCAL_TUTOR_MODEL) || defined(GAMS_GEMINI_ASSISTANT)
#include "apps/desktop/tutor_model.h"
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QNetworkReply>
#endif
#include <QTextBrowser>
#include <QTest>
#include <QTabBar>
#include <gtest/gtest.h>

namespace gams {
namespace {
class LearningDock {
    AssistantQuestions dock;
  public:
    explicit LearningDock(QuestionContext& c) : dock(nullptr, [&c] { return c; }) {
        dock.startCourse = [](LessonCourse) { FAIL() << "memory must not start a course"; };
        dock.controlCourse = [](LessonControl) { FAIL() << "memory must not change a course"; };
        dock.setApiState(AssistantQuestions::ApiState::Enabled);
        dock.findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
        dock.resize(440,730);
        dock.show();
    }
    void ask(const QString& q) { dock.ask(q); }
    void sync() { dock.sync(); }
    QPixmap grab() { return dock.grab(); }
    template<class T> T findChild(const char* id) { return dock.findChild<T>(id); }
    QString reply(const QString& q) {
        ask(q);
        return findChild<QTextBrowser*>("questionHistory")->toPlainText().section("AI 助手", -1);
    }
    QPushButton* option(const char* name) { return findChild<QPushButton*>(name); }
};
constexpr auto memoryKey = "assistant/learning/v1";
} // namespace

TEST(AssistantQuestions, M29CoachFollowsModePauseAndDocumentWithoutStartingActions) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d};
    c.course = int(LessonCourse::Block);
    c.chatProgress = 1;
    c.progressMaximum = 4;
    c.lesson = "STEP_29\nBASE_29";
    c.readAdvice = [](bool) { return "DETAIL_29"; };
    LearningDock dock(c);
    auto* step = dock.findChild<QLabel*>("coachStep");
    auto* mute = dock.findChild<QAction*>("questionCoachOff");
    auto* resume = dock.findChild<QAction*>("questionCoachOn");
    ASSERT_TRUE(step && mute && resume);
    EXPECT_FALSE(step->isVisible());
    c.difficulty = guidance::Skill::Block;
    dock.sync();
    ASSERT_TRUE(step->isVisible());
    EXPECT_TRUE(step->text().contains("方块"));
    dock.ask("简短提示");
    EXPECT_FALSE(step->isVisible());
    dock.ask("自动指导");
    EXPECT_TRUE(step->isVisible());
    mute->trigger();
    EXPECT_FALSE(step->isVisible());
    EXPECT_TRUE(dock.reply("查看进度").contains("BASE_29") ||
                dock.findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("BASE_29"));
    c.difficulty = guidance::Skill::Texture;
    dock.sync();
    EXPECT_FALSE(step->isVisible());
    resume->trigger();
    EXPECT_TRUE(step->isVisible() && step->text().contains("纹理"));
    c.walking = true;
    dock.sync();
    EXPECT_FALSE(step->isVisible());
    c.walking = false;
    c.repairStage = 0;
    dock.sync();
    EXPECT_FALSE(step->isVisible());
    c.repairStage = -1;
    dock.sync();
    ASSERT_TRUE(step->isVisible());
    c.difficulty = guidance::Skill::Bind;
    dock.option("coachShow")->click();
    EXPECT_TRUE(step->text().contains("绑定"));
    dock.ask("暂停主动提示");
    c.draft = &other;
    c.difficulty = guidance::Skill::Door;
    dock.sync();
    EXPECT_TRUE(step->isVisible() && step->text().contains("按钮"));
    c.chatProgress = -1;
    dock.sync();
    EXPECT_FALSE(step->isVisible());
    EXPECT_FALSE(d.canUndo() || other.canUndo());
}

TEST(AssistantQuestions, M28OptInSurvivesReopenWithoutSavingMapOrConversation) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"message\" \"PRIVATE_MAP_28\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    c.course = int(LessonCourse::Block);
    c.lesson = "PRIVATE_LESSON_28";
    c.progressMaximum = 4;
    c.chatProgress = 1;
    auto prefs = userPreferences::store();
    {
        LearningDock dock(c);
        auto* menu = dock.findChild<QAction*>("questionMemory");
        ASSERT_TRUE(menu);
        menu->trigger();
        auto* enable = dock.option("memoryEnable");
        ASSERT_TRUE(enable && enable->isVisible());
        dock.ask("开始自测");
        dock.ask("判断为对");
        dock.ask("请不要开启学习记忆");
        EXPECT_FALSE(prefs.contains(memoryKey));
        menu->trigger();
        enable->click();
        ASSERT_TRUE(prefs.contains(memoryKey));
        EXPECT_TRUE(dock.reply("学习记忆").contains("自测答对 0"));
        c.difficulty = guidance::Skill::Spawn;
        dock.ask("开始自测");
        EXPECT_TRUE(dock.reply("判断为对").contains("再想一想"));
        c.difficulty = guidance::Skill::None;
        c.stageReady = true;
        c.chatProgress = 4;
        dock.sync();
        dock.ask("PRIVATE_QUESTION_28");
        dock.option("clearQuestions")->click();
        auto bytes = prefs.value(memoryKey).toByteArray();
        EXPECT_FALSE(bytes.contains("PRIVATE") || bytes.contains(d.documentId().toString().toUtf8()));
        EXPECT_LE(bytes.size(), 64);
        RecordProperty("memory_bytes", int(bytes.size()));
    }
    QuestionContext idle;
    LearningDock reopened(idle);
    const auto facts = reopened.reply("我上次学到哪了？");
    EXPECT_TRUE(facts.contains("最近练习") && facts.contains("画第一个方块")) << facts.toStdString();
    EXPECT_TRUE(facts.contains("实操曾通过") && facts.contains("待复习 1") && facts.contains("出生点"));
    EXPECT_FALSE(facts.contains("PRIVATE"));
    QApplication::processEvents();
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty()) ASSERT_TRUE(reopened.grab().save(out + "/memory.png"));
    auto* retry = reopened.option("memoryRetry");
    ASSERT_TRUE(retry && retry->isVisible());
    retry->click();
    ASSERT_TRUE(reopened.option("reviewFalse")->isVisible());
    reopened.option("reviewFalse")->click();
    EXPECT_TRUE(reopened.reply("学习记忆").contains("自测答对 1，待复习 0"));
    EXPECT_TRUE(reopened.reply("复习错题").contains("没有待复习的错题"));
    EXPECT_FALSE(d.canUndo());
}

TEST(AssistantQuestions, M28HistoryGuidesReviewWithoutGrantingCourseProgress) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d};
    c.course = int(LessonCourse::Block);
    c.chatProgress = 0;
    c.progressMaximum = 4;
    c.lesson = "BLOCK";
    LearningDock dock(c);
    dock.ask("开启学习记忆");
    dock.ask("开始自测");
    dock.ask("错");
    c.draft = &other;
    c.course = int(LessonCourse::Bind);
    c.lesson = "BIND";
    const auto summary = dock.reply("练习总结");
    EXPECT_TRUE(summary.contains("已答对 0，待复习 0") && summary.contains("0/4"));
    EXPECT_TRUE(summary.contains("建议复习") && summary.contains("画第一个方块"));
    EXPECT_TRUE(dock.reply("开始自测").contains("画方块时"));
    dock.ask("对");
    EXPECT_TRUE(dock.reply("开始自测").contains("选好 func_door"));
    dock.ask("错");
    const auto saved = dock.reply("学习记忆");
    EXPECT_TRUE(saved.contains("自测答对 2，待复习 0"));
    EXPECT_FALSE(saved.contains("实操曾通过"));
    EXPECT_TRUE(dock.reply("推荐下一课").contains("先完成当前步骤"));
    EXPECT_EQ(c.chatProgress, 0);
    EXPECT_FALSE(d.canUndo() || other.canUndo());
}

TEST(AssistantQuestions, M28ClearRequiresConfirmationAndInvalidatesOldQuiz) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    c.chatProgress = 0;
    c.course = int(LessonCourse::Room);
    LearningDock dock(c);
    dock.ask("开启学习记忆");
    auto prefs = userPreferences::store();
    prefs.setValue("unrelated/keep", 28);
    dock.ask("开始自测");
    dock.ask("帮我看看");
    EXPECT_FALSE(dock.option("reviewTrue")->isVisible());
    dock.ask("对");
    EXPECT_TRUE(dock.reply("学习记忆").contains("待复习 0"));
    dock.ask("开始自测");
    dock.ask("对");
    auto saved = prefs.value(memoryKey).toByteArray();
    ASSERT_FALSE(saved.isEmpty());
    dock.ask("不要清除学习记忆");
    dock.ask("确认清除");
    EXPECT_EQ(prefs.value(memoryKey).toByteArray(), saved);
    dock.ask("清除学习记忆");
    auto* confirm = dock.option("memoryConfirm");
    auto* keep = dock.option("memoryKeep");
    ASSERT_TRUE(confirm && keep && confirm->isVisible());
    keep->click();
    EXPECT_EQ(prefs.value(memoryKey).toByteArray(), saved);
    dock.ask("清除学习记忆");
    dock.ask("练习总结");
    EXPECT_FALSE(confirm->isVisible());
    dock.ask("确认清除");
    EXPECT_EQ(prefs.value(memoryKey).toByteArray(), saved);
    dock.ask("地图概况");
    dock.ask("清除学习记忆");
    confirm->click();
    EXPECT_FALSE(prefs.contains(memoryKey));
    EXPECT_EQ(prefs.value("unrelated/keep").toInt(), 28);
    EXPECT_TRUE(dock.reply("学习记忆").contains("学习记忆未开启"));
    EXPECT_FALSE(dock.findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("待复习 1"));
    EXPECT_TRUE(dock.findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("实体 1 · 固体 0 · 面 0"));
    dock.ask("开始自测");
    dock.ask("错");
    EXPECT_FALSE(prefs.contains(memoryKey));
}

TEST(AssistantQuestions, M28InvalidDataAndIndependentWindowsCannotRestoreClearedMemory) {
    auto prefs = userPreferences::store();
    prefs.setValue(memoryKey, QByteArray("UNKNOWN_28"));
    QuestionContext idle;
    LearningDock first(idle);
    auto text = first.reply("学习记忆");
    EXPECT_TRUE(text.contains("学习记录无法读取") && !text.contains("UNKNOWN_28"));
    first.ask("开启学习记忆");
    EXPECT_EQ(prefs.value(memoryKey).toByteArray(), "UNKNOWN_28");
    first.ask("清除学习记忆");
    first.ask("确认清除");
    EXPECT_FALSE(prefs.contains(memoryKey));
    first.ask("开启学习记忆");
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    c.course = int(LessonCourse::Door);
    c.chatProgress = c.progressMaximum = 4;
    c.stageReady = false;
    LearningDock second(c);
    auto status = first.reply("学习记忆");
    EXPECT_TRUE(status.contains("F5") && !status.contains("实操曾通过"));
    c.stageReady = true;
    second.sync();
    EXPECT_TRUE(first.reply("学习记忆").contains("实操曾通过"));
    second.ask("开始自测");
    first.ask("清除学习记忆");
    first.ask("确认清除");
    second.ask("对");
    EXPECT_FALSE(prefs.contains(memoryKey));
    EXPECT_TRUE(second.reply("学习记忆").contains("学习记忆未开启"));
}

TEST(AssistantQuestions, M28PauseWalkAndUndoNeverCountAsANewPass) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    c.chatProgress = 0;
    c.progressMaximum = 4;
    c.course = int(LessonCourse::Block);
    LearningDock dock(c);
    dock.ask("开启学习记忆");
    auto prefs = userPreferences::store();
    const auto initial = prefs.value(memoryKey).toByteArray();
    ASSERT_FALSE(initial.isEmpty());
    c.paused = c.stageReady = true;
    c.difficulty = guidance::Skill::Motion;
    dock.sync();
    c.paused = false;
    c.walking = true;
    dock.sync();
    EXPECT_EQ(initial, prefs.value(memoryKey).toByteArray());
    c.walking = c.stageReady = false;
    c.difficulty = guidance::Skill::None;
    ASSERT_TRUE(d.addBox({0,0,0},{64,64,64},"GRID"));
    dock.ask("开始自测");
    ASSERT_TRUE(d.undo());
    dock.ask("对");
    EXPECT_EQ(initial, prefs.value(memoryKey).toByteArray());
    EXPECT_TRUE(d.canRedo());
    EXPECT_FALSE(dock.reply("学习记忆").contains("实操曾通过"));
}

TEST(AssistantQuestions, M27ClarifiesScopeAndObjectWithoutChangingSelection) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_relay"
"targetname" "relay"
"delay" "-1"
"target" "lost_27"
}
{
"classname" "trigger_auto"
"target" "relay"
}
{
"classname" "trigger_auto"
"target" "separate_27"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d, nullptr, 1};
    AssistantQuestions dock(nullptr,[&]{return c;});
    dock.resize(440,730);
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    auto latest = [&] { return page->toPlainText().section("本机检查", -1).section("参考说明", 0, 0); };
    dock.ask("能不能帮我瞅瞅？");
    auto* selected = dock.findChild<QPushButton*>("scopeEntity");
    auto* all = dock.findChild<QPushButton*>("scopeMap");
    auto* log = dock.findChild<QPushButton*>("scopeBuild");
    ASSERT_TRUE(selected && all && log);
    ASSERT_TRUE(selected->isVisible() && all->isVisible() && log->isVisible());
    selected->click();
    EXPECT_FALSE(selected->isVisible());
    EXPECT_TRUE(latest().contains("delay = -1"));
    dock.ask("那下游呢？");
    EXPECT_TRUE(latest().contains("下游 · 它触发谁") && latest().contains("lost_27"));
    c.selected = 2;
    dock.ask("那上游呢");
    auto* old = dock.findChild<QPushButton*>("referenceOld");
    auto* current = dock.findChild<QPushButton*>("referenceCurrent");
    auto* compare = dock.findChild<QPushButton*>("referenceCompare");
    ASSERT_TRUE(old && current && compare);
    ASSERT_TRUE(old->isVisible() && current->isVisible() && !compare->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("trigger_relay #1") && page->toPlainText().contains("trigger_auto #2"));
    EXPECT_FALSE(page->toPlainText().contains("lost_27"));
    QApplication::processEvents();
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty()) ASSERT_TRUE(dock.grab().save(out + "/dialogue.png"));
    old->click();
    EXPECT_TRUE(latest().contains("上游 · 谁触发它") && latest().contains("target = relay"));
    EXPECT_FALSE(old->isVisible());
    EXPECT_EQ(c.selected, 2);
    dock.ask("看选中这个的下游");
    EXPECT_TRUE(latest().trimmed().startsWith("trigger_auto #2") && latest().contains("target = relay")
                && latest().contains("lost_27")) << latest().toStdString();
    c.selected = 3;
    dock.ask("那下游呢");
    ASSERT_TRUE(current->isVisible());
    current->click();
    EXPECT_TRUE(latest().contains("target = separate_27") && !latest().contains("lost_27"));
    c.selected = 1;
    dock.ask("那下游呢");
    ASSERT_TRUE(current->isVisible());
    current->click();
    EXPECT_TRUE(latest().contains("lost_27"));
    c.draft = &other;
    dock.ask("刚才那个的下游呢");
    EXPECT_FALSE(page->toPlainText().contains("lost_27"));
    EXPECT_FALSE(d.canUndo());
}

TEST(AssistantQuestions, M27ExplainsOneRankedIssueOnlyWhileListIsCurrent) {
    auto parsed = MapDocument::parse(R"({
"classname" "trigger_relay"
"delay" "-1"
"target" "lost_27"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d, nullptr, 0};
    AssistantQuestions dock(nullptr,[&]{return c;});
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    auto latest = [&] { return page->toPlainText().section("本机检查", -1).section("参考说明", 0, 0); };
    dock.ask("这玩意儿哪里坏了");
    EXPECT_TRUE(latest().contains("delay = -1") && latest().contains("lost_27"));
    dock.ask("第一条怎么修？");
    EXPECT_TRUE(latest().contains("delay = -1") && !latest().contains("lost_27"));
    dock.ask("第二项呢");
    EXPECT_TRUE(latest().contains("lost_27") && !latest().contains("delay = -1"));
    dock.ask("第三条呢");
    EXPECT_TRUE(page->toPlainText().contains("没有这一项"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,0,d.pairId(0,1),"delay","0"}}));
    dock.ask("第一条怎么修");
    EXPECT_FALSE(page->toPlainText().contains("lost_27"));
    EXPECT_TRUE(page->toPlainText().contains("重新排查"));
    dock.ask("复查刚才的问题");
    EXPECT_TRUE(latest().contains("lost_27") && !latest().contains("delay = -1"));
}

TEST(AssistantQuestions, M27ConversationalChineseRoutes) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "func_button"
"target" "caseSensitive_27"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d, nullptr, 1};
    AssistantQuestions dock(nullptr,[&]{return c;});
    dock.startCourse = [](LessonCourse) { FAIL() << "unexpected course"; };
    dock.controlCourse = [](LessonControl) { FAIL() << "unexpected lesson action"; };
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    int samples = 0;
    auto check = [&](const QString& expected, const QStringList& questions, const QString& absent = {}) {
        for (const auto& q : questions) {
            SCOPED_TRACE(q.toStdString());
            dock.leaveDocument();
            dock.ask(q);
            const auto text = page->toPlainText().section("AI 助手", -1);
            EXPECT_TRUE(text.contains(expected)) << text.toStdString();
            if (!absent.isEmpty()) EXPECT_FALSE(text.contains(absent));
            ++samples;
        }
    };
    check("排查整图故障", {"帮我瞅瞅这张图有啥毛病", "全图体检", "整图查错", "这图哪里不对劲",
        "麻烦帮我看看地图有啥问题呀？", "整张图咋了", "帮忙检查一下全图", "给整张地图做个体检"});
    check("实体 2 · 固体 0 · 面 0", {"帮我数数这图里有啥", "地图概况", "图里都有啥", "这图里有啥呀",
        "看看整图概况", "这张地图里有什么", "能不能帮我数数全图有多少实体", "地图里都有些什么"});
    check("优先检查", {"这玩意儿哪里坏了", "这个按扭咋了", "选中这个哪里不对劲", "查查选中的",
        "这东西有啥毛病", "别查整图，只查选中的", "帮我给这个实体做个体检", "它有什么问题"}, "排查整图故障");
    check("下游 · 它触发谁", {"这个按扭连到哪儿了", "这个按钮控制谁", "它连着谁", "下由呢",
        "不是上游，我问下游", "瞅瞅下游吧", "那它的下游呢", "它的信号发给谁"}, "上游 · 谁触发它");
    check("上游 · 谁触发它", {"谁在控制这个按钮", "那上游呢", "那上由呢？", "谁连着它",
        "不是下游，我说的是上游", "它听谁的", "信号从哪来", "看一下上游啊"}, "下游 · 它触发谁");
    check("上游 · 谁触发它", {"理一下触法链", "帮我捋捋触发链", "这东西的触发链呢", "看看上下游",
        "捋一下触发关系", "它的上下游", "帮忙理理这条触发链", "查查触发连"});
    check("F9 · 编译诊断", {"刚才编译咋样了", "上次编译咋了", "刚才编绎过了吗", "刚刚 F9 成了吗",
        "上回编译成功没", "刚才编译有啥问题", "看一下上次编译", "刚刚编译怎么样"});
    check("你想检查哪一项", {"帮我看看", "能不能帮我瞅瞅？", "哪里不太对", "咋回事",
        "帮忙查一下", "出啥问题了", "帮我检查一下吧", "麻烦你看看"});
    check("未执行检查", {"先别查上游", "暂时不要看下游", "别查整图", "不用检查选中的",
        "不要看上次编译", "先别分析触发链", "不用查全图", "不要给整图做个体检"}, "caseSensitive_27");
    EXPECT_FALSE(d.canUndo());
    EXPECT_EQ(samples, 72);
    RecordProperty("dialogue_cases", samples);
}

TEST(AssistantQuestions, M27ScopeRepliesRespectSelectionAndChangingBuildEvidence) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" \"trigger_auto\"\n\"target\" \"lost_27\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    BuildEvidence record;
    c.buildEvidence = &record;
    BuildRequest request;
    request.draft = BuildMapRevision::capture(d);
    Report report;
    report.items << Finding{"compiler.leak","ERROR","BUILD_27","build.log:27",{}};
    record.begin(request);
    record.finish("trial","failed",report);
    AssistantQuestions dock(nullptr,[&]{return c;});
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* all = dock.findChild<QPushButton*>("scopeMap");
    auto* log = dock.findChild<QPushButton*>("scopeBuild");
    ASSERT_TRUE(page && all && log);
    auto latest = [&] { return page->toPlainText().section("AI 助手", -1); };
    dock.ask("帮我看看");
    dock.ask("就看这一个");
    EXPECT_TRUE(latest().contains("请单选") && !latest().contains("BUILD_27"));
    c.multiple = true;
    dock.ask("这玩意儿哪里坏了");
    EXPECT_TRUE(latest().contains("请单选") && !latest().contains("lost_27"));
    dock.ask("帮我看看");
    all->click();
    EXPECT_TRUE(latest().contains("BUILD_27") && latest().contains("lost_27"));
    dock.ask("第2条怎么改");
    EXPECT_TRUE(latest().contains("lost_27") && !latest().contains("BUILD_27"));
    record.begin(request);
    dock.refreshBuildAnswers();
    dock.ask("第一项呢");
    EXPECT_TRUE(latest().contains("重新排查") && !page->toPlainText().contains("BUILD_27"));
    dock.ask("咋回事");
    log->click();
    EXPECT_TRUE(latest().contains("正在编译"));
    dock.ask("不要看上次编译");
    EXPECT_FALSE(latest().contains("正在编译"));
    dock.ask("检查整张地图");
    EXPECT_TRUE(latest().contains("实体 2 · 固体 0 · 面 0"));
    dock.ask("这张图有什么问题？");
    EXPECT_TRUE(latest().contains("实体 2 · 固体 0 · 面 0"));
    c.walking = true;
    dock.ask("全图体检");
    EXPECT_TRUE(latest().contains("退出漫游") && !latest().contains("lost_27"));
    EXPECT_FALSE(d.canUndo());
}

TEST(AssistantEvidence, M26RanksControlFieldsBeforeUnresolvedAndSharedTargets) {
    auto parsed = MapDocument::parse(R"({
"classname" "trigger_auto"
"target" "timer"
}
{
"classname" "multi_manager"
"targetname" "timer"
"gate" "2"
"lamp" "-1"
"typo" "0"
}
{
"classname" "light"
"targetname" "lamp"
}
{
"classname" "light"
"targetname" "gate"
}
{
"classname" "light"
"targetname" "gate"
}
{
"classname" "trigger_relay"
"target" "UNRELATED_ROW"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d, nullptr, 0};
    const auto a = answerQuestion("帮我排查一下故障", c);
    EXPECT_TRUE(a.facts.contains("优先检查") && a.facts.contains("multi_manager #1")) << a.facts.toStdString();
    const auto time = a.facts.indexOf("lamp = -1"), missing = a.facts.indexOf("typo"), shared = a.facts.indexOf("同名");
    EXPECT_TRUE(time >= 0 && time < missing && missing < shared);
    EXPECT_TRUE(a.guidance.contains("非负秒数") && a.guidance.contains("复查"));
    EXPECT_FALSE(a.facts.contains("UNRELATED_ROW"));
    EXPECT_FALSE(a.search || a.buildAnswer || !a.references.isEmpty());
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        AssistantQuestions dock(nullptr, [&] { return c; });
        dock.resize(450, 730);
        dock.show();
        dock.ask("排查故障");
        QApplication::processEvents();
        ASSERT_TRUE(dock.grab().save(output + "/diagnosis.png"));
    }
    EXPECT_EQ(d.document().originalBytes(), parsed.value().originalBytes());
    EXPECT_FALSE(d.canUndo());
}

TEST(AssistantEvidence, M26MissingTargetOffersOnlyUniqueSpellingAndKeepsGateIndependent) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_relay"
"target" " Gate "
"master" "missing_lock"
}
{
"classname" "info_target"
"targetname" "gate"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d, nullptr, 1};
    const auto a = answerQuestion("应该先查哪里？", c);
    EXPECT_TRUE(a.facts.contains("master = missing_lock") && a.facts.contains("target =  Gate "));
    EXPECT_TRUE(a.facts.contains("拼写候选") && a.facts.contains("info_target #2") && a.facts.contains("gate"));
    EXPECT_TRUE(a.guidance.contains("解锁"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"}, {"origin","0 0 0"}, {"targetname","GATE"}}));
    EXPECT_FALSE(answerQuestion("排查故障", c).facts.contains("拼写候选"));
    EXPECT_FALSE(answerQuestion("不要排查故障", c).facts.contains("优先检查"));
}

TEST(AssistantEvidence, M26CurrentBuildErrorWinsGloballyButNeverLeaksAcrossScopeOrRevision) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" \"trigger_auto\"\n\"target\" \"lost\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d};
    BuildEvidence record;
    c.buildEvidence = &record;
    BuildRequest request;
    request.draft = BuildMapRevision::capture(d);
    Report report;
    report.items << Finding{"compiler.leak","ERROR","PRIVATE_LEAK","build.log:25",{}};
    record.begin(request);
    record.finish("trial","failed",report);
    auto check = [&] { return answerQuestion("排查故障", c); };
    auto current = check();
    EXPECT_TRUE(current.buildAnswer && current.facts.contains("build.log:25") && current.facts.contains("lost"));
    EXPECT_LT(current.facts.indexOf("PRIVATE_LEAK"), current.facts.indexOf("lost"));
    ASSERT_EQ(current.issueEntities.size(), 1);
    EXPECT_EQ(current.issueEntities.first(), qMakePair(2, d.entityIdAt(1)));
    EXPECT_TRUE(current.guidance.contains("点文件") && current.source.contains("F9"));
    EXPECT_FALSE(current.references.join("").contains("PRIVATE_LEAK"));
    c.selected = 1;
    EXPECT_FALSE(check().facts.contains("PRIVATE_LEAK"));
    EXPECT_TRUE(answerQuestion("排查整图故障", c).facts.contains("PRIVATE_LEAK"));
    c.selected = -1;
    c.draft = &other;
    EXPECT_FALSE(check().facts.contains("PRIVATE_LEAK"));
    c.draft = &d;
    ASSERT_TRUE(d.addBox({0,0,0}, {64,64,64}, "WALL"));
    EXPECT_FALSE(check().facts.contains("PRIVATE_LEAK"));
    EXPECT_TRUE(check().facts.contains("旧编译记录"));
    request.draft = BuildMapRevision::capture(d);
    for (const auto* status : {"cancelled", "timed_out", "failed"}) {
        if (QString(status) == "failed") request.map2Curve.emplace();
        record.begin(request);
        EXPECT_FALSE(check().facts.contains("PRIVATE_LEAK"));
        record.finish("trial",status,report);
        EXPECT_FALSE(check().facts.contains("PRIVATE_LEAK"));
    }
}

TEST(AssistantEvidence, M26SpawnEstimateIsScopedAndDoesNotPretendToBeGameplay) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 0"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","512 0 0"}}));
    ASSERT_TRUE(d.addBox({-48,-48,-48}, {48,48,48}, "WALL"));
    const auto a = answerQuestion("排查故障", {&d, nullptr, 1});
    EXPECT_TRUE(a.facts.contains("估算") && a.facts.contains("worldspawn #0") && a.facts.contains("info_player_start #1"));
    ASSERT_EQ(a.issueEntities.size(), 1);
    EXPECT_EQ(a.issueEntities.first(), qMakePair(1, d.entityIdAt(1)));
    EXPECT_TRUE(a.guidance.contains("站立"));
    const auto other = answerQuestion("排查故障", {&d, nullptr, 2});
    EXPECT_FALSE(other.facts.contains("受阻"));
    EXPECT_TRUE(other.facts.contains("未发现") && other.guidance.contains("运行"));
    EXPECT_FALSE(answerQuestion("排查故障", {&d, nullptr, 0}).facts.contains("受阻"));
}

TEST(AssistantEvidence, M26AdmitsUnknownsAndBoundsCycles) {
    const auto parsed = MapDocument::parse(R"({
"classname" "trigger_relay"
"targetname" "a"
"target" "b"
}
{
"classname" "trigger_relay"
"targetname" "b"
"target" "a"
}
{
"classname" "trigger_auto"
"target" "!activator"
}
{
"classname" "trigger_counter"
"count" "0"
}
{
"classname" "trigger_relay"
"target" "first"
"target" "second"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    auto check = [&](int id) { return answerQuestion("排查故障", {&d,nullptr,id}); };
    const auto loop = check(0);
    EXPECT_TRUE(loop.facts.contains("回路") && loop.facts.contains("待验证"));
    EXPECT_EQ(loop.facts.count("回路"), 1);
    EXPECT_TRUE(check(2).facts.contains("动态目标") && !check(2).facts.contains("未找到对应"));
    EXPECT_FALSE(check(3).facts.contains("计数无效"));
    EXPECT_TRUE(check(4).facts.contains("重复字段 target") && !check(4).facts.contains("second"));
    EXPECT_TRUE(answerQuestion("排查故障", {&d,nullptr,0,true}).guidance.contains("单选"));
    EXPECT_TRUE(answerQuestion("排查故障", {}).guidance.contains("没有可检查"));
    QuestionContext walking{&d};
    walking.walking = true;
    EXPECT_TRUE(answerQuestion("排查故障", walking).guidance.contains("漫游"));
}

TEST(AssistantQuestions, M26RecheckKeepsOriginalSubjectAndAdvancesAfterManualRepair) {
    auto parsed = MapDocument::parse(R"({
"classname" "trigger_relay"
"delay" "-1"
"target" "old_gate"
}
{
"classname" "trigger_auto"
"target" "UNRELATED_26"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d, nullptr, 0};
    AssistantQuestions dock(nullptr,[&]{return c;});
    dock.startCourse = [](LessonCourse) { FAIL() << "unexpected course"; };
    dock.controlCourse = [](LessonControl) { FAIL() << "unexpected lesson action"; };
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* check = dock.findChild<QAction*>("questionDiagnose");
    auto* retry = dock.findChild<QAction*>("questionRecheck");
    ASSERT_TRUE(page && check && retry);
    check->trigger();
    EXPECT_TRUE(page->toPlainText().contains("delay = -1"));
    // The advice also quotes the action label. Read the last evidence block.
    auto latest = [&] { return page->toPlainText().section("本机检查", -1).section("参考说明", 0, 0); };
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,0,d.pairId(0,1),"delay","0"}}));
    c.selected = 1;
    retry->trigger();
    EXPECT_TRUE(latest().contains("old_gate") && !latest().contains("UNRELATED_26"));
    EXPECT_FALSE(latest().contains("delay = -1"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_target"},{"origin","0 0 0"},{"targetname","old_gate"}}));
    retry->trigger();
    EXPECT_TRUE(latest().contains("未发现"));
    ASSERT_TRUE(d.undo());
    retry->trigger();
    EXPECT_TRUE(latest().contains("old_gate") && d.canRedo());
    c.draft = &other;
    retry->trigger();
    EXPECT_FALSE(page->toPlainText().contains("old_gate"));
}

TEST(AssistantQuestions, M26GlobalRecheckDoesNotNarrowToNewSelection) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_counter"
"count" "-2"
"target" "lamp"
}
{
"classname" "info_target"
"targetname" "x"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    AssistantQuestions dock(nullptr,[&]{return c;});
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    dock.ask("排查故障");
    EXPECT_TRUE(page->toPlainText().contains("计数无效"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,1,d.pairId(1,1),"count","0"}}));
    c.selected = 2;
    dock.ask("复查刚才的问题");
    const auto text = page->toPlainText().section("本机检查", -1).section("参考说明", 0, 0);
    EXPECT_TRUE(text.contains("target = lamp") && !text.contains("计数无效"));
    EXPECT_EQ(c.selected, 2);
}

TEST(AssistantEvidence, M26LargeScopeStaysBoundedAndDoesNotHideSkippedGeometry) {
    const QByteArray raw = "{\n\"classname\" \"worldspawn\"\n}\n";
    const QByteArray spawn = "{\n\"classname\" \"info_player_start\"\n\"origin\" \"0 0 0\"\n}\n";
    const QByteArray relay = "{\n\"classname\" \"trigger_relay\"\n\"target\" \"missing\"\n}\n";
    auto parsed = MapDocument::parse(raw + spawn.repeated(33) + relay.repeated(966));
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    auto a = answerQuestion("排查故障", c);
    ASSERT_TRUE(a.facts.contains("未核对站立空间") && a.facts.contains("另有 963 条未展开")) << a.facts.toStdString();
    EXPECT_EQ(a.facts.count("target = missing"), 3);
    EXPECT_LT(a.facts.size(), 1000);
    if (!qEnvironmentVariableIsEmpty("GAMS_ASSISTANT_QA")) {
        QList<qint64> samples;
        for (int i = 0; i < 100; ++i) {
            QElapsedTimer timer;
            timer.start();
            auto result = answerQuestion("排查故障", c);
            samples << timer.nsecsElapsed();
            ASSERT_EQ(result.facts, a.facts);
        }
        std::sort(samples.begin(), samples.end());
        RecordProperty("diagnosis_1000_median_ns", (samples[49] + samples[50]) / 2);
        RecordProperty("diagnosis_1000_p95_ns", samples[94]);
    }
    auto bad = MapDocument::parse(raw + "{\n\"classname\" \"bad\"\n");
    ASSERT_TRUE(bad);
    MapDraft damaged(bad.value());
    EXPECT_TRUE(answerQuestion("排查故障", {&damaged}).facts.contains("未解析"));
}

TEST(AssistantEvidence, M25DirectionalTraceSortsOutputsAndKeepsRawKeys) {
    const auto parsed = MapDocument::parse(R"({
"classname" "func_button"
"target" "start"
}
{
"classname" "trigger_relay"
"targetname" "start"
"delay" "0.25"
"target" "seq"
}
{
"classname" "multi_manager"
"targetname" "seq"
"gate#1" "2.50"
"lamp" "0"
"gate#2" "5"
"missing" "-1"
}
{
"classname" "func_door"
"targetname" "gate"
}
{
"classname" "light"
"targetname" "lamp"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d, nullptr, 2};
    const auto before = answerQuestion("谁触发了它？", c);
    EXPECT_TRUE(before.facts.contains("trigger_relay #1") && before.facts.contains("func_button #0"));
    EXPECT_TRUE(before.facts.contains("delay = 0.25"));
    EXPECT_FALSE(before.facts.contains("func_door"));
    const auto after = answerQuestion("它会触发什么？", c);
    EXPECT_FALSE(after.facts.contains("func_button"));
    EXPECT_TRUE(after.facts.contains("lamp = 0") && after.facts.contains("gate#1 = 2.50") &&
                after.facts.indexOf("lamp = 0") < after.facts.indexOf("gate#1 = 2.50"));
    EXPECT_TRUE(after.facts.contains("gate#2 = 5") && after.facts.contains("func_door #3"));
    EXPECT_TRUE(after.facts.contains("未找到") && after.facts.contains("延迟无效"));
    EXPECT_FALSE(after.search || after.buildAnswer || after.chooseDoor);
    EXPECT_TRUE(after.references.isEmpty());
    EXPECT_EQ(d.document().originalBytes(), parsed.value().originalBytes());
    EXPECT_FALSE(d.canUndo());
}

TEST(AssistantEvidence, M25MasterIsSeparateAndCountsDistinctSenders) {
    auto map = MapDocument::parse(R"({
"classname" "func_button"
"target" "lock"
}
{
"classname" "multi_manager"
"lock" "0"
"lock#2" "1"
}
{
"classname" "multisource"
"targetname" "lock"
}
{
"classname" "func_door"
"targetname" "gate"
"master" "lock"
}
{
"classname" "trigger_counter"
"target" "gate"
"count" "0"
}
{
"classname" "trigger_teleport"
"target" "gate"
}
)");
    ASSERT_TRUE(map);
    MapDraft d(map.value());
    const auto answer = answerQuestion("分析触发链", {&d, nullptr, 3});
    EXPECT_TRUE(answer.facts.contains("trigger_counter #4") && answer.facts.contains("count = 0"));
    EXPECT_TRUE(answer.facts.contains("按 2 次"));
    EXPECT_FALSE(answer.facts.contains("trigger_teleport"));
    const auto section = answer.facts.indexOf("解锁条件");
    ASSERT_GE(section, 0) << answer.facts.toStdString();
    EXPECT_FALSE(answer.facts.left(section).contains("multisource"));
    const auto gate = answer.facts.mid(section);
    EXPECT_TRUE(gate.contains("master = lock") && gate.contains("multisource #2"));
    EXPECT_TRUE(gate.contains("输入来源 2") && gate.contains("func_button #0") && gate.contains("multi_manager #1"));
    EXPECT_TRUE(answer.guidance.contains("解锁"));
    EXPECT_FALSE(answerQuestion("它会触发什么", {&d, nullptr, 2}).facts.contains("func_door"));
}

TEST(AssistantEvidence, M25DistinguishesCyclesFromConvergenceAndStopsAtSharedNames) {
    auto parsed = MapDocument::parse(R"({
"classname" "multi_manager"
"targetname" "root"
"left" "0"
"right" "1"
"shared" "2"
"!activator" "3"
}
{
"classname" "trigger_relay"
"targetname" "left"
"target" "end"
}
{
"classname" "trigger_relay"
"targetname" "right"
"target" "end"
}
{
"classname" "trigger_relay"
"targetname" "end"
}
{
"classname" "trigger_relay"
"targetname" "shared"
"target" "hidden_branch"
}
{
"classname" "light"
"targetname" "shared"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    auto check = [&] { return answerQuestion("它会触发什么", {&d, nullptr, 0}); };
    auto report = check();
    EXPECT_EQ(report.facts.count("target = end"), 2);
    EXPECT_FALSE(report.facts.contains("回路") || report.facts.contains("hidden_branch"));
    EXPECT_TRUE(report.facts.contains("同名 2 项") && report.facts.contains("动态目标"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, 3, 0, "target", "root"}}));
    report = check();
    EXPECT_EQ(report.facts.count("回路"), 1);
    EXPECT_TRUE(report.facts.contains("target = root") && report.facts.size() < 1500);
    ASSERT_TRUE(d.undo());
    EXPECT_FALSE(check().facts.contains("回路"));
    EXPECT_TRUE(d.canRedo());
}

TEST(AssistantEvidence, M25RequiresOneObjectAndHonoursIncompleteOrOversizedChains) {
    QByteArray raw;
    for (int i = 0; i < 40; ++i)
        raw += "{\n\"classname\" \"trigger_relay\"\n\"targetname\" \"r" + QByteArray::number(i) +
               "\"\n\"target\" \"r" + QByteArray::number(i+1) + "\"\n}\n";
    auto map = MapDocument::parse(raw);
    ASSERT_TRUE(map);
    MapDraft d(map.value());
    const auto a = answerQuestion("帮我分析一下触发链", {&d, nullptr, 0});
    EXPECT_TRUE(a.facts.contains("已截断") && a.facts.contains("trigger_relay #1"));
    EXPECT_FALSE(a.facts.contains("r40") || a.facts.contains("回路"));
    for (auto state : {QuestionContext{&d}, QuestionContext{&d, nullptr, 1, true}}) {
        EXPECT_TRUE(answerQuestion("分析触发链", state).guidance.contains("单选"));
    }
    EXPECT_TRUE(answerQuestion("分析触发链", {}).guidance.contains("没有可检查"));
    EXPECT_FALSE(answerQuestion("不要分析触发链", {&d, nullptr, 0}).facts.contains("trigger_relay #1"));
    auto bad = MapDocument::parse(raw + "{\n\"classname\" \"bad\"\n");
    ASSERT_TRUE(bad);
    MapDraft damaged(bad.value());
    EXPECT_TRUE(answerQuestion("分析触发链", {&damaged, nullptr, 0}).facts.contains("未解析"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, 0, 0, "target", "second"}}));
    const auto ambiguous = answerQuestion("分析触发链", {&d, nullptr, 0});
    EXPECT_TRUE(ambiguous.facts.contains("重复字段"));
    EXPECT_FALSE(ambiguous.facts.contains("trigger_relay #1"));
}

TEST(AssistantQuestions, M25QuickActionAndRecheckKeepDirectionAndOriginalObject) {
    auto parsed = MapDocument::parse(R"({
"classname" "trigger_auto"
"target" "relay"
}
{
"classname" "trigger_relay"
"targetname" "relay"
"target" "lost_25"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d, nullptr, 1};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.startCourse = [](LessonCourse) { FAIL() << "Unexpected lesson"; };
    dock.controlCourse = [](LessonControl) { FAIL() << "Unexpected lesson command"; };
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* check = dock.findChild<QAction*>("questionTriggerChain");
    auto* retry = dock.findChild<QAction*>("questionRecheck");
    ASSERT_TRUE(page && check && retry);
    check->trigger();
    EXPECT_TRUE(page->toPlainText().contains("trigger_auto #0") && page->toPlainText().contains("lost_25"));
    dock.ask("它会触发什么");
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"}, {"origin","0 0 0"}, {"targetname","lost_25"}}));
    c.selected = 0;
    retry->trigger();
    auto latest = [&] { return page->toPlainText().section(retry->text(), -1); };
    EXPECT_TRUE(latest().contains("light #2") && !latest().contains("trigger_auto #0")) << latest().toStdString();
    ASSERT_TRUE(d.undo());
    retry->trigger();
    EXPECT_TRUE(latest().contains("未找到"));
    EXPECT_TRUE(d.canRedo());
    c.draft = &other;
    retry->trigger();
    EXPECT_FALSE(page->toPlainText().contains("lost_25"));
}

TEST(AssistantEvidence, M25KeepsManagerLimitAndStaticQueriesDistinctFromTutorials) {
    QByteArray raw = "{\n\"classname\" \"multi_manager\"\n";
    for (int i = 0; i < 17; ++i)
        raw += "\"output_" + QByteArray::number(i) + "\" \"" + QByteArray::number(16-i) + "\"\n";
    auto parsed = MapDocument::parse(raw + "}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d, nullptr, 0};
    const auto a = answerQuestion("分析触发链", c);
    EXPECT_TRUE(a.facts.contains("仅检查前 16 项") && a.facts.contains("output_15 = 1"));
    EXPECT_FALSE(a.facts.contains("output_16"));
    EXPECT_TRUE(a.facts.contains("已截断"));
    EXPECT_FALSE(answerQuestion("触发链是什么？", c).facts.contains("output_15"));
    c.walking = true;
    EXPECT_TRUE(answerQuestion("谁触发了它", c).guidance.contains("漫游"));
}

TEST(AssistantQuestions, M25MeasuresBoundedStaticTrace) {
    const QByteArray timer = R"({
"classname" "multi_manager"
"targetname" "seq"
"gate#1" "2"
"lamp" "0"
}
{
"classname" "func_button"
"target" "seq"
}
{
"classname" "light"
"targetname" "lamp"
}
{
"classname" "func_door"
"targetname" "gate"
"master" "both"
}
{
"classname" "multisource"
"targetname" "both"
}
{
"classname" "func_button"
"target" "both"
}
{
"classname" "func_button"
"target" "both"
}
)";
    auto parsed = MapDocument::parse(timer + QByteArray("{\n\"classname\" \"trigger_relay\"\n\"target\" \"spare\"\n}\n").repeated(993));
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d, nullptr, 0};
    const auto first = answerQuestion("分析触发链", c);
    ASSERT_TRUE(first.facts.contains("func_button #1") && first.facts.contains("func_door #3"));
    ASSERT_TRUE(first.facts.contains("输入来源 2"));
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        AssistantQuestions dock(nullptr, [&] { return c; });
        dock.resize(440, 780);
        dock.show();
        dock.ask("分析触发链");
        QApplication::processEvents();
        EXPECT_TRUE(dock.grab().save(output + "/trigger-chain.png"));
    }
    if (!qEnvironmentVariableIsEmpty("GAMS_ASSISTANT_QA")) {
        QList<qint64> samples;
        for (int i = 0; i < 100; ++i) {
            QElapsedTimer clock;
            clock.start();
            auto answer = answerQuestion("分析触发链", c);
            samples << clock.nsecsElapsed();
            ASSERT_EQ(answer.facts, first.facts);
        }
        std::sort(samples.begin(), samples.end());
        RecordProperty("chain_1000_median_ns", (samples[49] + samples[50]) / 2);
        RecordProperty("chain_1000_p95_ns", samples[94]);
    }
    EXPECT_FALSE(d.canUndo());
}

TEST(AssistantEvidence, M24OverviewCountsAndSeparatesUnresolvedSharedAndDynamicNames) {
    auto map = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "light"
"targetname" "gate"
}
{
"classname" "info_target"
"targetname" "gate"
}
{
"classname" "trigger_relay"
"target" "Gate"
}
{
"classname" "trigger_auto"
"target" "gate"
}
{
"classname" "trigger_once"
"target" "!activator"
}
)");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    QuestionContext c{&draft, nullptr, 1, true};
    c.compilerIssues = []() -> QStringList { ADD_FAILURE(); return {}; };
    const auto a = answerQuestion("帮我检查一下整张地图？", c);
    EXPECT_TRUE(a.facts.contains("实体 6") && a.facts.contains("灯光 1")) << a.facts.toStdString();
    EXPECT_TRUE(a.facts.contains("trigger_relay #3") && a.facts.contains("Gate") && a.facts.contains("未找到"));
    EXPECT_TRUE(a.facts.contains("同名") && a.facts.contains("light #1") && a.facts.contains("info_target #2"));
    EXPECT_TRUE(a.facts.contains("动态目标 1"));
    EXPECT_FALSE(a.search || a.buildAnswer || a.chooseDoor);
    EXPECT_TRUE(a.references.isEmpty());
    EXPECT_FALSE(draft.canUndo());
    EXPECT_EQ(draft.document().originalBytes(), map.value().originalBytes());
    EXPECT_FALSE(answerQuestion("不要检查整张地图", c).facts.contains("实体 6"));
    EXPECT_FALSE(answerQuestion("检查所选", c).facts.contains("实体 6"));
}

TEST(AssistantEvidence, M24ChecksSpawnWithStableIdsAndDoesNotClaimGameplay) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"}, {"origin","0 0 0"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"}, {"origin","0 0 0"}}));
    ASSERT_TRUE(d.removePoint(1));
    ASSERT_TRUE(d.addBox({-64,-64,-64}, {64,64,64}, "WALL"));
    const auto a = answerQuestion("这张图有什么问题？", {&d});
    EXPECT_TRUE(a.facts.contains("info_player_start #2") && a.facts.contains("受阻") &&
                a.facts.contains("worldspawn #0")) << a.facts.toStdString();
    EXPECT_TRUE(a.source.contains("r" + QString::number(d.revision())));
    ASSERT_TRUE(d.undo());
    EXPECT_FALSE(answerQuestion("检查整张地图", {&d}).facts.contains("受阻"));
    EXPECT_TRUE(d.canRedo());
}

TEST(AssistantEvidence, M24DoorTracesRelayManagerAndMasterSeparately) {
    auto map = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "func_button"
"target" "start"
}
{
"classname" "trigger_relay"
"targetname" "start"
"target" "timer"
}
{
"classname" "multi_manager"
"targetname" "timer"
"gate#1" "2"
"lost" "3"
}
{
"classname" "func_door"
"targetname" "gate"
"master" "lock"
"speed" "0"
}
{
"classname" "multisource"
"targetname" "lock"
}
)");
    ASSERT_TRUE(map);
    MapDraft d(map.value());
    const auto a = answerQuestion("门为什么打不开？", {&d, nullptr, 4});
    EXPECT_TRUE(a.facts.contains("trigger_relay #2") && a.facts.contains("multi_manager #3") &&
                a.facts.contains("func_button #1") && a.facts.contains("gate#1")) << a.facts.toStdString();
    EXPECT_TRUE(a.facts.contains("master") && a.facts.contains("multisource #5"));
    EXPECT_TRUE(a.guidance.contains("解锁") && a.facts.contains("speed = 0"));
    EXPECT_FALSE(a.references.join("").contains("gate#1"));
    const auto report = answerQuestion("检查整张地图", {&d});
    EXPECT_TRUE(report.facts.contains("multi_manager #3 · lost = 3"));
    EXPECT_TRUE(a.facts.contains("gate#1 = 2"));
    const auto button = answerQuestion("门为什么打不开？", {&d, nullptr, 1});
    EXPECT_TRUE(button.facts.contains("func_door #4") && button.facts.contains("gate#1"));
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        QuestionContext context{&d};
        AssistantQuestions dock(nullptr, [&] { return context; });
        dock.resize(420, 720);
        dock.show();
        dock.ask("检查整张地图");
        QApplication::processEvents();
        EXPECT_TRUE(dock.grab().save(output + "/map-overview.png"));
    }
}

TEST(AssistantQuestions, M24RecheckUsesCurrentRevisionAndForgetsOtherWindows) {
    auto map = MapDocument::parse("{\n\"classname\" \"trigger_relay\"\n\"target\" \"missing_24\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft d(map.value()), other(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    QuestionContext c{&d};
    AssistantQuestions dock(nullptr, [&] { return c; });
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* check = dock.findChild<QAction*>("questionMapOverview");
    auto* retry = dock.findChild<QAction*>("questionRecheck");
    ASSERT_TRUE(page && check && retry);
    check->trigger();
    EXPECT_TRUE(page->toPlainText().contains("missing_24"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_target"}, {"origin","0 0 0"}, {"targetname","missing_24"}}));
    c.selected = 1;
    retry->trigger();
    auto latest = [&] { return page->toPlainText().section(retry->text(), -1); };
    EXPECT_TRUE(latest().contains("实体 2")) << latest().toStdString();
    EXPECT_FALSE(latest().contains("未找到"));
    ASSERT_TRUE(d.undo());
    c.selected = -1;
    retry->trigger();
    EXPECT_TRUE(latest().contains("missing_24"));
    EXPECT_TRUE(d.canRedo());
    c.draft = &other;
    retry->trigger();
    EXPECT_FALSE(page->toPlainText().contains("missing_24"));
    EXPECT_FALSE(latest().contains("实体 1"));
}

TEST(AssistantEvidence, M24AmbiguousFieldsAndIncompleteMaps) {
    const QByteArray relay = "{\n\"classname\" \"trigger_relay\"\n\"target\" \"a\"\n\"targetname\" \"b\"\n}\n";
    auto parsed = MapDocument::parse(relay + R"({
"classname" "trigger_relay"
"target" "b"
"targetname" "a"
}
{
"classname" "func_door"
"targetname" "b"
}
{
"classname" "trigger_relay"
"target" "left"
"target" "right"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    const auto answer = answerQuestion("地图概况", {&d});
    EXPECT_TRUE(answer.facts.contains("重复字段 target"));
    EXPECT_FALSE(answer.facts.contains("left") || answer.facts.contains("right"));
    const auto door = answerQuestion("门为什么打不开", {&d, nullptr, 2});
    EXPECT_TRUE(door.facts.contains("同名 2 项"));
    EXPECT_FALSE(door.facts.contains("target = a"));
    EXPECT_TRUE(answerQuestion("检查整张地图", {}).guidance.contains("没有可检查"));
    QuestionContext walking{&d};
    walking.walking = true;
    EXPECT_TRUE(answerQuestion("全图检查", walking).guidance.contains("漫游"));
    auto incomplete = MapDocument::parse(relay + "{\n\"classname\" \"bad\"\n");
    ASSERT_TRUE(incomplete);
    MapDraft damaged(incomplete.value());
    EXPECT_TRUE(answerQuestion("地图体检", {&damaged}).facts.contains("未解析"));
    auto large = MapDocument::parse(relay.repeated(10001));
    ASSERT_TRUE(large);
    MapDraft outside(large.value());
    EXPECT_TRUE(answerQuestion("检查整张地图", {&outside}).facts.contains("超出"));
}

TEST(AssistantEvidence, M24LimitsDetailAndReportsSkippedGeometry) {
    auto map = MapDocument::parse(QByteArray("{\n\"classname\" \"info_player_start\"\n\"origin\" \"0 0 0\"\n}\n").repeated(33) +
                                 QByteArray("{\n\"classname\" \"trigger_auto\"\n\"target\" \"gone\"\n}\n").repeated(500));
    ASSERT_TRUE(map);
    MapDraft d(map.value());
    const auto a = answerQuestion("检查整张地图", {&d});
    EXPECT_TRUE(a.facts.contains("未核对站立空间"));
    EXPECT_TRUE(a.facts.contains("无匹配 500"));
    EXPECT_TRUE(a.facts.contains("另有 497 条未展开"));
    EXPECT_EQ(a.facts.count("gone"), 3);
    EXPECT_LT(a.facts.size(), 1000);
    if (!qEnvironmentVariableIsEmpty("GAMS_ASSISTANT_QA")) {
        QList<qint64> samples;
        for (int i = 0; i < 100; ++i) {
            QElapsedTimer clock;
            clock.start();
            const auto result = answerQuestion("检查整张地图", {&d});
            samples << clock.nsecsElapsed();
            ASSERT_EQ(result.facts, a.facts);
        }
        std::sort(samples.begin(), samples.end());
        RecordProperty("overview_533_median_ns", (samples[49] + samples[50]) / 2);
        RecordProperty("overview_533_p95_ns", samples[94]);
    }
}

TEST(AssistantEvidence, M23SpecificQuestionsDoNotInventCurrentFaults) {
    auto map = MapDocument::parse("{\n\"classname\" \"func_button\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft d(map.value());
    QuestionContext c{&d, nullptr, d.entityIdAt(0)};
    c.compilerIssues = [] { return QStringList{"UNRELATED_BUILD"}; };
    const QList<QPair<QString,QString>> examples{
        {"ZHLT 编译报错 Mixed face contents 怎么处理", "SKY"},
        {"Bad Surface Extents 是什么意思", "缩放"},
        {"出现 MAX_MAP_CLIPNODES 怎么办", "碰撞"},
        {"LEAK in hull 0 的坐标就是洞口吗", "点文件"},
        {"Too many light styles on a face 怎么办", "样式"},
        {"Plane with no normal 怎么修", "共线"},
        {"Brush with coplanar faces 怎么办", "共面"},
        {"两个按钮都按下才能开门怎么做", "multisource"},
        {"按钮先开灯再延时开门怎么做", "multi_manager"},
        {"走廊拐角掉帧怎么放 HINT", "SKIP"},
        {"如何做能看穿的铁丝网", "{FENCE"},
        {"灯光全黑怎么排查", "RAD"}
    };
    for (const auto& [query, expected] : examples) {
        SCOPED_TRACE(query.toStdString());
        const auto answer = answerQuestion(query, c);
        EXPECT_TRUE(answer.facts.isEmpty());
        EXPECT_TRUE(answer.guidance.contains(expected)) << answer.guidance.toStdString();
        EXPECT_TRUE(answer.source.contains("https://") && answer.source.contains("SHA-256"));
        EXPECT_FALSE(answer.search || answer.buildAnswer);
    }
    EXPECT_EQ(answerQuestion("上一次编译报什么错？", c).facts, "UNRELATED_BUILD");
    EXPECT_EQ(answerQuestion("按钮为什么不能开门", c).topic, TutorialAnswer::Topic::Door);
    EXPECT_EQ(d.document().originalBytes(), map.value().originalBytes());
}

TEST(AssistantQuestions, M23BrowseEveryGuideWithoutStartingOrChangingLesson) {
    QuestionContext c;
    c.lesson = "KEEP_LESSON";
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.startCourse = [](LessonCourse) { FAIL() << "Reading started a course"; };
    dock.controlCourse = [](LessonControl) { FAIL() << "Reading changed the lesson"; };
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    const auto guides = tutorials::catalog()["articles"].toArray();
    ASSERT_GE(guides.size(), 33);
    for (const auto& value : guides) {
        const auto guide = value.toObject();
        const auto id = guide["id"].toString();
        auto* action = dock.findChild<QAction*>("questionGuide_" + id);
        ASSERT_TRUE(action) << id.toStdString();
        action->trigger();
        const auto response = page->toPlainText().section(action->text(), -1);
        EXPECT_TRUE(response.contains(guide["url"].toString())) << id.toStdString();
        EXPECT_TRUE(response.contains(guide["text"].toObject()[uiLanguage()].toArray().last().toString()));
        EXPECT_FALSE(response.contains("KEEP_LESSON"));
    }
}

TEST(AssistantEvidence, M23BuildPrioritizesActualErrorsAndDeduplicatesGuidance) {
    auto map = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    BuildRequest request;
    request.draft = BuildMapRevision::capture(draft);
    BuildEvidence record;
    record.begin(request);
    Report report;
    report.items << Finding{"compiler.rad_style_overflow","WARNING","RAD 报告光照样式溢出。","build.log:90",{}}
                 << Finding{"map.invalid_texture_axes","ERROR","无效贴图轴，墙面 1。","build.log:12",{}}
                 << Finding{"map.invalid_texture_axes","ERROR","无效贴图轴，斜顶 3。","build.log:34",{}}
                 << Finding{"compiler.leak","WARNING","hidden","build.log:97",{}};
    record.finish("build-1","failed",report);
    QuestionContext c{&draft};
    c.buildEvidence = &record;
    const auto a = answerQuestion("上次 F9 有什么警告", c);
    EXPECT_TRUE(a.buildAnswer);
    EXPECT_TRUE(a.facts.contains("build.log:34") && !a.facts.contains("hidden"));
    EXPECT_EQ(a.guidance.count("U、V"), 1);
    EXPECT_TRUE(a.facts.contains("[2] ERROR") && a.facts.contains("[3] WARNING"));
    EXPECT_TRUE(a.guidance.startsWith("[1] [2] ") && a.guidance.contains("[3] 同一面"));
    EXPECT_TRUE(a.source.contains("§72") && a.source.contains("§134"));
    EXPECT_FALSE(a.references.join("").contains("斜顶 3"));
    EXPECT_FALSE(a.guidance.contains("点文件"));
    EXPECT_EQ(draft.document().originalBytes(), map.value().originalBytes());
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.resize(410, 790);
    dock.show();
    dock.findChild<QAction*>("questionBuild")->trigger();
    QApplication::processEvents();
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty()) ASSERT_TRUE(dock.grab().save(out + "/m23-diagnosis.png"));
}

TEST(AssistantEvidence, M23SuppressionAndWarningsAreBoundToTheBuild) {
    auto map = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft draft(map.value()), other(map.value());
    BuildRequest request;
    request.draft = BuildMapRevision::capture(draft);
    BuildEvidence record;
    QuestionContext c{&draft};
    c.buildEvidence = &record;
    const auto query = [&] { return answerQuestion("上次编译有什么警告", c); };
    Report report;
    report.items << Finding{"map.possible_leak","WARNING","estimated","build.log:9",{}};
    for (const auto* status : {"cancelled", "timed_out","succeeded"}) {
        record.begin(request);
        EXPECT_TRUE(record.problems(draft).isEmpty());
        record.finish("id", status, report);
        EXPECT_EQ(query().guidance.contains("估算"), QString(status) == "succeeded");
    }
    EXPECT_TRUE(query().facts.contains("成功") && query().facts.contains("警告"));
    EXPECT_FALSE(query().guidance.contains("外壳缺口"));
    EXPECT_TRUE(record.problems(other).isEmpty());
    request.map2Curve.emplace();
    record.begin(request);
    record.finish("derived", "failed", report);
    EXPECT_TRUE(query().facts.contains("派生输入") && !query().guidance.contains("估算"));
    request.map2Curve.reset();
    record.begin(request);
    report.items = {Finding{"compiler.output","ERROR","Error: Mixed face contents","build.log:2",{}}};
    record.finish("current", "failed", report);
    EXPECT_TRUE(query().guidance.contains("SKY"));
    ASSERT_TRUE(draft.addBox({0,0,0},{16,16,16},"TEST"));
    EXPECT_TRUE(query().facts.contains("旧编译记录") && !query().guidance.contains("SKY"));
}

TEST(AssistantEvidence, M23FgdPreflightUsesRuleInsteadOfEntityName) {
    auto map = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "func_door"
"targetname" "Error: Mixed face contents"
}
)");
    auto fgd = FgdCatalog::parse(R"(@SolidClass = func_door [ targetname(string) : "Name" ])");
    ASSERT_TRUE(map && fgd);
    MapDraft draft(map.value());
    BuildRequest request;
    request.draft = BuildMapRevision::capture(draft);
    BuildEvidence record;
    record.begin(request);
    Report report;
    report.items = checkMapInput(map.value(), false, fgd.value());
    record.finish("preflight", "failed", report);
    QuestionContext c{&draft};
    c.buildEvidence = &record;
    auto answer = answerQuestion("上一次编译报什么错？", c);
    EXPECT_TRUE(answer.facts.contains("Mixed face contents"));
    EXPECT_TRUE(answer.guidance.contains("所属笔刷"));
    EXPECT_FALSE(answer.guidance.contains("SKY"));
    EXPECT_FALSE(answer.references.join("").contains("Mixed face contents"));
    EXPECT_TRUE(answer.source.contains("Creating_Entities.htm"));
}

TEST(AssistantEvidence, FieldSourceAndFollowUp) {
    auto map = MapDocument::parse(R"({
"classname" "func_door"
"speed" "0"
"wait" ""
"custom" "<b>private</b>"
})");
    auto fgd = FgdCatalog::parse(R"(@BaseClass = Motion [ speed(integer) : "Speed" : 100 ]
    @SolidClass base(Motion) = func_door [ wait(integer) : "Wait" : 5
    lip(integer) : "Lip" : 8 ])");
    ASSERT_TRUE(map && fgd);
    MapDraft d(map.value());
    QuestionContext c{&d, &fgd.value(), d.entityIdAt(0)};
    EXPECT_TRUE(answerQuestion("lip 从哪里来", c).facts.contains("草稿未填写"));
    EXPECT_TRUE(answerQuestion("wait", c).facts.contains("空字符串"));
    EXPECT_TRUE(answerQuestion("这个字段从哪里来？", c).guidance.contains("字段名"));
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.resize(360, 680);
    dock.show();
    dock.ask("speed");
    dock.findChild<QAction*>("questionField")->trigger();
    const auto text = dock.findChild<QTextBrowser*>("questionHistory")->toPlainText().section("这个字段从哪里来？", -1);
    EXPECT_TRUE(text.contains("speed = 0") && text.contains("100")) << text.toStdString();
    EXPECT_TRUE(text.contains("Motion.speed", Qt::CaseInsensitive));
    EXPECT_TRUE(text.contains("不会覆盖") && text.contains("直接来自草稿"));
    QApplication::processEvents();
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty()) ASSERT_TRUE(dock.grab().save(out + "/m4-field.png"));
    c.catalog = nullptr;
    const auto raw = answerQuestion("custom", c);
    EXPECT_TRUE(raw.facts.contains("<b>private</b>") && raw.guidance.contains("没有此字段"));
    EXPECT_FALSE(raw.references.join("").contains("private"));
    EXPECT_EQ(d.document().originalBytes(), map.value().originalBytes());
}

TEST(AssistantEvidence, BuildChecksDocumentRevisionHashAndDerivedInput) {
    auto map = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft d(map.value()), other(map.value());
    BuildEvidence record;
    BuildRequest req;
    req.draft = BuildMapRevision::capture(d);
    record.begin(req);
    EXPECT_TRUE(record.summary(&d).join("").contains("正在编译"));
    Report report;
    for (int i = 0; i < 5; ++i)
        report.items << Finding{"compiler.output", "WARNING", "warn", "build.log:1", {}};
    report.items << Finding{"compiler.leak", "ERROR", "<b>private</b> leak", "build.log:42", "Check pointfile"};
    record.finish("C:/private-directory/build-123", "failed", report);
    record.finish("foreign", "succeeded", {});
    EXPECT_TRUE(record.summary(&other).isEmpty());
    EXPECT_TRUE(record.summary(nullptr).isEmpty());
    QuestionContext c{&d};
    c.compilerIssues = [&] { return record.summary(&d); };
    const auto a = answerQuestion("上一次编译报什么错？", c);
    EXPECT_TRUE(a.facts.contains("当前草稿") && a.facts.contains("build-123"));
    EXPECT_TRUE(a.facts.contains("编译失败") && a.facts.contains("build.log:42"));
    EXPECT_EQ(a.facts.count("warn"), 2);
    EXPECT_TRUE(a.facts.contains("Check pointfile"));
    c.lesson = "step";
    EXPECT_TRUE(answerQuestion("F9 编译失败，下一步怎么办", c).facts.contains("build.log:42"));
    EXPECT_FALSE(a.facts.contains("private-directory"));
    EXPECT_FALSE(a.references.join("").contains("private"));
    EXPECT_TRUE(a.source.contains("compiler.md") && a.source.contains("http"));
    EXPECT_TRUE(a.guidance.contains("Alt+F3"));
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.show();
    dock.findChild<QAction*>("questionBuild")->trigger();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    EXPECT_TRUE(page->toPlainText().contains("<b>private</b>"));
    dock.refreshBuildAnswers();
    EXPECT_FALSE(page->toPlainText().contains("private"));
    ASSERT_TRUE(d.addBox({0,0,0}, {16,16,16}, "BOX"));
    EXPECT_TRUE(record.summary(&d).join("").contains("旧编译记录"));
    req.draft->revision = d.revision();
    record.begin(req);
    record.finish("old", "failed", report);
    EXPECT_TRUE(record.summary(&d).join("").contains("旧编译记录"));
    req.draft = BuildMapRevision::capture(d);
    req.draft->unfilteredMapHash = d.document().sha256();
    record.begin(req);
    record.finish("subset", "succeeded", {});
    EXPECT_TRUE(record.summary(&d).join("").contains("派生输入"));
    EXPECT_FALSE(record.summary(&d).join("").contains("private"));
    req.draft = BuildMapRevision::capture(d);
    req.map2Curve.emplace();
    record.begin(req);
    record.finish("transformed", "cancelled", {});
    EXPECT_TRUE(record.summary(&d).join("").contains("派生输入"));
}

TEST(AssistantEvidence, IndexStatusAndMultiSelection) {
    auto map = MapDocument::parse(R"({
"classname" "env_sprite"
"model" "sprites/demo.spr"
}
{
"classname" "info_target"
"targetname" "gate"
}
{
"classname" "light"
})");
    ASSERT_TRUE(map);
    MapDraft d(map.value());
    QuestionContext c{&d, nullptr, d.entityIdAt(0)};
    std::optional<assets::Index> index;
    int reads = 0;
    c.assetEvidence = [&] { ++reads; return index; };
    auto check = [&] { return answerQuestion("检查资源", c); };
    EXPECT_TRUE(check().facts.contains("Unavailable"));
    index.emplace();
    EXPECT_TRUE(check().facts.contains("Stale"));
    index->mapHash = d.document().sha256();
    EXPECT_TRUE(check().facts.contains("Unindexed"));
    index->references.append({"MAP","Sprite","sprites/demo.spr","Missing"});
    EXPECT_TRUE(check().facts.contains("没有找到"));
    index->buildId = "old";
    EXPECT_TRUE(check().facts.contains("Historical"));
    index->buildId.clear();
    c.walking = true;
    EXPECT_TRUE(check().guidance.contains("漫游"));
    c.walking = false;
    c.multiple = true;
    c.selection = {d.entityIdAt(0), d.entityIdAt(1)};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.resize(360, 680);
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    dock.findChild<QAction*>("questionExplain")->trigger();
    EXPECT_TRUE(page->toPlainText().contains("env_sprite") && page->toPlainText().contains("info_target"));
    EXPECT_EQ(reads, 5);
    dock.findChild<QAction*>("questionInspect")->trigger();
    EXPECT_TRUE(page->toPlainText().contains("Inspector") && page->toPlainText().contains("sprites/demo.spr"));
    QApplication::processEvents();
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty()) ASSERT_TRUE(dock.grab().save(out + "/m4-check.png"));
    c.selection = {d.entityIdAt(2), d.entityIdAt(1)};
    dock.sync();
    EXPECT_FALSE(page->toPlainText().contains("sprites/demo.spr"));
    EXPECT_EQ(reads, 6);
    EXPECT_EQ(d.document().originalBytes(), map.value().originalBytes());
}

TEST(AssistantEvidence, BasicOperationsInEverydayChinese) {
    const struct { const char *question, *expected; } cases[] = {
        {"请问怎么新建一张地图？", "Ctrl+N"}, {"怎么打开地图", "Ctrl+O"},
        {"地图怎么保存啊", "Ctrl+S"}, {"怎么导出 MAP 副本", "F4"},
        {"我想切换中文", "F2"}, {"手册在哪里", "F1"},
        {"画错了怎么撤销", "Ctrl+Z"}, {"撤销了怎么恢复", "Ctrl+Y"},
        {"复制的快捷键是什么？", "Ctrl+C"}, {"如何快速复制一份", "Ctrl+D"},
        {"怎么粘贴", "Ctrl+V"}, {"怎么多选物体", "Ctrl"}, {"如何取消选择", "Ctrl+Q"},
        {"咋移动方块", "拖"}, {"怎么改大小", "白点"}, {"旋转90度怎么弄", "Ctrl+R"},
        {"怎么组合", "Ctrl+G"}, {"如何取消组合", "Ctrl+U"}, {"删除按哪个键", "Del"},
        {"怎么画一个方块", "Shift+B"}, {"怎么做空心房间", "Ctrl+H"},
        {"怎么切开方块", "Shift+X"}, {"顶点工具在哪儿", "Shift+V"},
        {"怎么画一条路径", "Shift+P"}, {"自由画线怎么用", "Enter"},
        {"怎么放出生点", "info_player_start"}, {"怎么放一盏灯", "light"},
        {"怎么打开实体属性", "Alt+Enter"}, {"如何分离实体", "Ctrl+W"},
        {"怎么把固体绑到实体", "Ctrl+T"}, {"怎么连接实体", "Ctrl+K"},
        {"怎么把网格调小", "["}, {"如何放大一个视图", "Shift+Z"},
        {"找不到地图了", "显示全图"}, {"四视图怎么恢复", "Ctrl+4"},
        {"如何隐藏选中的物体", "H"}, {"隐藏的东西怎么显示出来", "U"},
        {"如何测距", "Ctrl+Shift+D"}, {"怎么居中选中对象", "Ctrl+E"},
        {"怎么贴图", "Shift+A"}, {"如何导入WAD", "载入 WAD"},
        {"纹理浏览器在哪", "Shift+T"}, {"怎么吸取纹理", "左键"},
        {"怎么贴贴花", "Shift+D"}, {"如何导入图片", "添加图片"},
        {"怎么换天空盒", "skyname"}, {"模型浏览器在哪", "资源浏览器"},
        {"如何进入漫游", "F5"}, {"F5怎么退出", "Esc"}, {"F5怎么飞", "V"},
        {"漫游怎么存点", "K"}, {"怎么编译地图", "开始编译"},
        {"怎么查看编译消息", "Alt+F3"}, {"怎么停止编译", "Break"},
        {"ctrl + alt + l 是干嘛的", "纹理锁定"}, {"Shift+F9 有什么用", "编译选项"}
    };
    for (const auto& [question, expected] : cases) {
        SCOPED_TRACE(question);
        const auto a = answerQuestion(question, {});
        EXPECT_TRUE(!a.search && !a.source.isEmpty() && a.guidance.contains(expected))
            << a.guidance.toStdString();
    }
}

TEST(AssistantQuestions, BasicDemoCanGoBackAndDoesNotRunCommands) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    const auto revision = draft.revision();
    QuestionContext c{&draft};
    LearningDock dock(c);
    EXPECT_TRUE(dock.reply("怎么复制物体").contains("Ctrl+C"));
    EXPECT_TRUE(dock.reply("演示一下").contains("1/3"));
    EXPECT_TRUE(dock.reply("下一步").contains("2/3"));
    EXPECT_TRUE(dock.reply("上一步").contains("1/3"));
    EXPECT_TRUE(dock.reply("全部步骤").contains("Ctrl+V"));
    EXPECT_TRUE(dock.reply("演示一下怎么编译地图").contains("1/"));
    EXPECT_TRUE(dock.reply("怎么撤销").contains("Ctrl+Z"));
    EXPECT_FALSE(dock.reply("下一步").contains("开始编译"));
    EXPECT_FALSE(dock.reply("不要演示删除").contains("Del"));
    EXPECT_TRUE(dock.reply("方块怎么画？").contains("Shift+B"));
    EXPECT_TRUE(dock.reply("地图怎么编译？").contains("开始编译"));
    EXPECT_TRUE(dock.reply("纹理怎么旋转？").contains("表面特性"));
    EXPECT_TRUE(dock.reply("复制能演示一下吗").contains("1/3"));
    EXPECT_TRUE(dock.reply("上次编译失败了吗").contains("无法判断"));
    c.chatProgress = 1;
    c.lesson = "原来的跟练步骤";
    dock.sync();
    EXPECT_TRUE(dock.reply("演示多选").contains("1/3"));
    EXPECT_TRUE(dock.reply("下一步").contains("2/3"));
    EXPECT_TRUE(dock.reply("全部步骤").contains("Ctrl+Q"));
    EXPECT_TRUE(dock.reply("下一步").contains(c.lesson));
    EXPECT_EQ(draft.revision(), revision);
}

TEST(AssistantEvidence, BundledManualAndTutorialFallback) {
    const auto distance = answerQuestion("怎么测量两个对象的距离？", {});
    EXPECT_TRUE(distance.source.contains("objects.md") && distance.guidance.contains("Ctrl+Shift+D"));
    EXPECT_TRUE(answerQuestion("怎么批量替换纹理", {}).source.contains("materials.md"));
    EXPECT_TRUE(answerQuestion("手册 选择天空盒", {}).guidance.contains("skyname"));
    EXPECT_TRUE(answerQuestion("如何制作天空盒", {}).search);
    EXPECT_TRUE(answerQuestion("手册 zzzzzzz", {}).search);
}

TEST(AssistantQuestions, DistinguishesRawFieldsFromDefaultsAndFollowsSubject) {
    const auto parsed = MapDocument::parse(R"({
"classname" "func_door"
"speed" "0"
"targetname" "<b>hall</b>"
"origin" "1.125 0 -3.25"
"note" ""
"note" "extra"
})");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    auto fgd = FgdCatalog::parse(R"(@BaseClass = Target [ target(string) : "Target" ]
    @SolidClass base(Target) = func_door : "Door" [
        speed(integer) : "Speed" : 100
        wait(integer) : "Wait" : 7
    ])");
    ASSERT_TRUE(fgd);
    QuestionContext c{&draft, &fgd.value(), draft.entityIdAt(0)};
    auto a = answerQuestion("这个实体是什么？", c);
    EXPECT_TRUE(a.facts.contains("没有绑定"));
    EXPECT_TRUE(a.guidance.contains("Ctrl+T") && a.source.contains("TWHL"));
    a = answerQuestion("speed 呢", c, a.subject);
    EXPECT_TRUE(a.facts.contains("speed = 0"));
    EXPECT_TRUE(a.guidance.contains("100"));
    a = answerQuestion("target 是什么意思？", c, a.subject);
    EXPECT_EQ(a.subject, "func_door");
    EXPECT_TRUE(a.guidance.contains("对方的 targetname"));
    EXPECT_TRUE(answerQuestion("wait", c).facts.contains("草稿未填写"));
    EXPECT_TRUE(answerQuestion("note", c).facts.contains("空字符串"));
    EXPECT_TRUE(answerQuestion("note", c).facts.contains("extra"));
    EXPECT_TRUE(answerQuestion("origin", c).facts.contains("1.125 0 -3.25"));
    a = answerQuestion("light 怎么用", c);
    EXPECT_TRUE(a.facts.isEmpty());
    EXPECT_TRUE(answerQuestion("怎么弄", c, a.subject).guidance.contains("点光源"));
    c.multiple = true;
    EXPECT_TRUE(answerQuestion("这个实体是什么？", c).guidance.contains("单选"));
    EXPECT_TRUE(answerQuestion("targetname", c).facts.isEmpty());
    EXPECT_EQ(draft.document().originalBytes(), parsed.value().originalBytes());
}

TEST(AssistantQuestions, ChecksOnlyDirectUnambiguousDoorLinks) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 8, 64}, "DOOR"));
    auto door = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(door);
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "BUTTON"));
    auto button = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
    ASSERT_TRUE(button);
    const int a = button.value().first, b = door.value().first;
    QuestionContext c{&draft, nullptr, a};
    auto check = [&] { return answerQuestion("门为什么打不开？", c); };
    EXPECT_TRUE(check().facts.contains("草稿未填写"));
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append,a,0,"target","Gate"},
                                              {PairAction::Append,b,0,"targetname","gate"}}));
    EXPECT_TRUE(check().facts.contains("未找到完整"));
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set,a,draft.pairId(a,1),"target","gate"}}));
    EXPECT_TRUE(check().facts.contains("F5"));
    c.selected = b;
    EXPECT_TRUE(check().facts.contains("F5"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","info_target"}, {"origin","0 0 0"}, {"targetname","gate"}}));
    EXPECT_TRUE(check().facts.contains("同名"));
    EXPECT_FALSE(check().references.join("").contains("gate"));
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append,b,0,"targetname","gate"}}));
    EXPECT_TRUE(check().facts.contains("重复字段"));
    EXPECT_FALSE(check().facts.contains("F5"));
    EXPECT_FALSE(check().guidance.contains("Ctrl+K"));
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        AssistantQuestions dialog(nullptr, [&] { return c; });
        dialog.show();
        dialog.ask("门为什么打不开？");
        QApplication::processEvents();
        ASSERT_TRUE(dialog.grab().save(output + "/questions.png"));
    }
}

TEST(AssistantQuestions, FollowsManualLessonAndBuildEvidenceWithoutTreatingLogsAsInstructions) {
    QuestionContext c;
    const auto key = answerQuestion("F5 怎么用？", c);
    EXPECT_TRUE(key.source.contains("shortcuts.md"));
    EXPECT_TRUE(key.guidance.contains("WASD"));
    EXPECT_TRUE(answerQuestion("上一次编译报什么错", c).facts.contains("无法判断"));
    c.compilerIssues = [] { return QStringList{"ERROR  <b>private</b>  build.log:8"}; };
    auto issue = answerQuestion("上次编译报错", c);
    EXPECT_TRUE(issue.facts.contains("private") && !issue.references.join("").contains("private"));
    c.lesson = "目前跟练 · 创建方块";
    EXPECT_EQ(answerQuestion("下一步怎么做？", c).facts, c.lesson);
    EXPECT_EQ(answerQuestion("为什么", c).facts, c.lesson);
    c.multiple = true;
    c.linkHint = "已选两项 · Ctrl+K";
    EXPECT_EQ(answerQuestion("为什么不能连接", c).facts, c.linkHint);
    c.lessonArticle = "door";
    EXPECT_FALSE(answerQuestion("下一步怎么做？", c).references.isEmpty());
    ASSERT_TRUE(answerQuestion("target 和 targetname 有什么区别？", c).guidance.contains("自己的名字"));
}

TEST(MapAssistant, EditorRepairWaitsForSelectionAndCorrectSavedValueAndTracksUndo) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    auto* w = host.activeDocument();
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto* dock = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    ASSERT_TRUE(studio && studio->activeDraft() && dock);
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","trigger_auto"},{"origin","0 0 0"},{"delay","-2"}}));
    const int id = d.entityIdAt(int(d.document().entities().size())-1);
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","trigger_auto"},{"origin","128 0 0"},{"delay","1"}}));
    const int other = d.entityIdAt(int(d.document().entities().size())-1);
    studio->refreshDraft();
    QApplication::processEvents();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    auto* next = dock->findChild<QPushButton*>("fixNext");
    auto* locate = dock->findChild<QPushButton*>("fixLocate");
    ASSERT_TRUE(page && next && locate);
    dock->findChild<QPushButton*>("mapDiagnosis")->click();
    page->anchorClicked(QUrl(page->document()->find("教我修复").charFormat().anchorHref()));
    ASSERT_TRUE(locate->isVisible());
    ASSERT_FALSE(next->isEnabled());
    EXPECT_TRUE(locate->findChild<QWidget*>("lessonHighlight"));
    editor->locateEntity(other, false);
    dock->sync();
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("1 / 3"));
    locate->click();
    EXPECT_EQ(editor->selectedEntity(), id);
    ASSERT_TRUE(next->isEnabled());
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    EXPECT_TRUE(next->findChild<QWidget*>("lessonHighlight"));
    if (const auto dir = qEnvironmentVariable("GAMS_GUIDE_CAPTURE"); !dir.isEmpty())
        EXPECT_TRUE(dock->grab().save(dir + "/fix-open.png"));
    const auto before = d.revision();
    auto edit = [&](QString input, bool accept, bool valid) {
        bool opened = false;
        QObject lifetime;
        QTimer::singleShot(30, &lifetime, [&] {
            auto* dialog = w->findChild<QDialog*>("objectProperties");
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* table = dialog->findChild<QTableWidget*>("mapFields");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(table && buttons);
            opened = true;
            auto* field = table->findChild<QWidget*>("fixFieldHighlight");
            ASSERT_TRUE(field && field->isVisible());
            EXPECT_TRUE(field->testAttribute(Qt::WA_TransparentForMouseEvents));
            const int row = table->currentRow();
            ASSERT_GE(row, 0);
            EXPECT_EQ(table->item(row,0)->text(), "delay");
            EXPECT_TRUE(field->geometry().contains(table->visualItemRect(table->item(row,1)).center()));
            auto* ok = buttons->button(QDialogButtonBox::Ok);
            auto* confirm = ok->findChild<QWidget*>("fixConfirmHighlight");
            ASSERT_TRUE(confirm);
            EXPECT_FALSE(confirm->isVisible());
            table->editItem(table->item(row,1));
            auto* line = qobject_cast<QLineEdit*>(QApplication::focusWidget());
            ASSERT_TRUE(line);
            line->selectAll();
            QTest::keyClicks(line, input);
            QTest::qWait(180);
            EXPECT_EQ(confirm->isVisible(), valid);
            if (!valid) EXPECT_TRUE(dialog->findChild<QLabel*>("fixPropertyTip")->text().contains("延迟无效"));
            const auto dir = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
            if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(dir + (valid ? "/fix-confirm.png" : "/fix-field.png")));
            QTest::mouseClick(buttons->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel),
                              Qt::LeftButton);
        });
        next->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return opened; }));
        EXPECT_TRUE(opened);
    };
    edit("0.5",false,true);
    EXPECT_EQ(d.revision(),before);
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    edit("-4",true,false);
    EXPECT_EQ(d.firstValue(id,"delay"),"-4");
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    EXPECT_FALSE(next->isEnabled());
    EXPECT_TRUE(locate->findChild<QWidget*>("lessonHighlight"));
    locate->click();
    edit("0.5",true,true);
    EXPECT_EQ(d.firstValue(id,"delay"),"0.5");
    EXPECT_TRUE(page->toPlainText().contains("3 / 3"));
    EXPECT_EQ(next->text(),uiText("复查"));
    if (const auto dir = qEnvironmentVariable("GAMS_GUIDE_CAPTURE"); !dir.isEmpty())
        EXPECT_TRUE(dock->grab().save(dir + "/fix-verified.png"));
    ASSERT_TRUE(d.undo());
    studio->refreshDraft();
    dock->sync();
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    ASSERT_TRUE(d.redo());
    studio->refreshDraft();
    dock->sync();
    ASSERT_EQ(next->text(),uiText("复查"));
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("本项检查通过"));
    EXPECT_FALSE(dock->findChild<QWidget*>("lessonHighlight"));
}

TEST(MapAssistant, EditorRepairRequiresUniqueTargetAndDoesNotApproveUnrelatedEdits) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    auto* w = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto* dock = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    ASSERT_TRUE(studio && studio->activeDraft() && dock);
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","trigger_relay"},{"origin","0 0 0"},{"target","lost"}}));
    const int id = d.entityIdAt(int(d.document().entities().size())-1);
    for (auto name : {"shared","shared","gate"})
        ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_target"},{"origin","128 0 0"},{"targetname",name}}));
    studio->refreshDraft();
    QApplication::processEvents();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    auto* next = dock->findChild<QPushButton*>("fixNext");
    auto* locate = dock->findChild<QPushButton*>("fixLocate");
    dock->findChild<QPushButton*>("mapDiagnosis")->click();
    page->anchorClicked(QUrl(page->document()->find("教我修复").charFormat().anchorHref()));
    ASSERT_TRUE(locate->isVisible());
    locate->click();
    ASSERT_EQ(next->text(), uiText("对象属性…"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,id,d.pairId(id,1),"origin","40 0 0"}}));
    studio->refreshDraft();
    dock->sync();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    locate->click();
    bool tested = false;
    QObject lifetime;
    QTimer::singleShot(30, &lifetime, [&] {
        auto* dialog = w->findChild<QDialog*>("objectProperties");
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* table = dialog->findChild<QTableWidget*>("mapFields");
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        auto* tip = dialog->findChild<QLabel*>("fixPropertyTip");
        ASSERT_TRUE(tip && buttons && table);
        auto* ok = buttons->button(QDialogButtonBox::Ok);
        auto* mark = ok->findChild<QWidget*>("fixConfirmHighlight");
        ASSERT_TRUE(mark && table);
        ASSERT_GE(table->currentRow(),0);
        ASSERT_EQ(table->item(table->currentRow(),0)->text(),"target");
        const auto value = table->currentItem();
        for (const auto& name : {"shared", "Gate", "!activator", "gate", "lost", "gate"}) {
            value->setText(name);
            QTest::qWait(130);
            EXPECT_EQ(mark->isVisible(), QString(name) == "gate") << name;
            if (QString(name) == "shared") EXPECT_TRUE(tip->text().contains("目标重名"));
            if (QString(name) == "Gate") EXPECT_TRUE(tip->text().contains("没有找到同名"));
            if (QString(name) == "!activator") EXPECT_TRUE(tip->text().contains("运行时确认"));
        }
        tested = true;
        ok->click();
    });
    next->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return tested; }));
    ASSERT_TRUE(tested);
    EXPECT_EQ(d.firstValue(id,"target"),"gate");
    EXPECT_TRUE(page->toPlainText().contains("3 / 3"));
    EXPECT_TRUE(page->toPlainText().contains("仅核对静态名称"));
    dock->findChild<QPushButton*>("fixReturn")->click();
    EXPECT_FALSE(next->isVisible());
}

TEST(MapAssistant, EditorRepairAddsMissingOriginBeforeEstimatingClearance) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    auto* w = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto* dock = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    ASSERT_TRUE(studio && studio->activeDraft() && dock);
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"}}));
    const int id = d.entityIdAt(int(d.document().entities().size())-1);
    studio->refreshDraft();
    QApplication::processEvents();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    auto* next = dock->findChild<QPushButton*>("fixNext");
    dock->findChild<QPushButton*>("mapDiagnosis")->click();
    page->anchorClicked(QUrl(page->document()->find("教我修复").charFormat().anchorHref()));
    dock->findChild<QPushButton*>("fixLocate")->click();
    ASSERT_EQ(next->text(),uiText("对象属性…"));
    QObject lifetime;
    QTimer::singleShot(50, &lifetime, [&] {
        auto* dialog = w->findChild<QDialog*>("objectProperties");
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* input = dialog->findChild<QWidget*>("fixSchemaHighlight");
        auto* insert = dialog->findChild<QWidget*>("fixAddHighlight");
        auto* field = dialog->findChild<QWidget*>("fixFieldHighlight");
        auto* ok = dialog->findChild<QWidget*>("fixConfirmHighlight");
        ASSERT_TRUE(input && insert && field && ok);
        ASSERT_TRUE(input->isVisible());
        auto* schema = qobject_cast<QComboBox*>(input->parentWidget());
        ASSERT_TRUE(schema);
        schema->setEditText("angles");
        QTest::qWait(20);
        EXPECT_FALSE(insert->isVisible());
        schema->setEditText("origin");
        QTest::qWait(20);
        ASSERT_TRUE(insert->isVisible());
        QTest::mouseClick(insert->parentWidget(), Qt::LeftButton);
        QTest::qWait(30);
        ASSERT_TRUE(field->isVisible());
        auto* line = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        ASSERT_TRUE(line);
        QTest::keyClicks(line, "32 48");
        QTest::qWait(150);
        EXPECT_FALSE(ok->isVisible());
        QTest::keyClicks(line, " 64");
        QTest::qWait(150);
        ASSERT_TRUE(ok->isVisible());
        QTest::mouseClick(ok->parentWidget(), Qt::LeftButton);
    });
    next->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return d.firstValue(id, "origin") == "32 48 64"; }));
    EXPECT_EQ(d.firstValue(id,"origin"),"32 48 64");
    EXPECT_TRUE(page->toPlainText().contains("3 / 3"));
    EXPECT_TRUE(page->toPlainText().contains("站立空间估算"));
}

TEST(MapAssistant, EditorRepairHighlightsPointToolAndWaitsForActualSpawn) {
    MapWorkspace host;
    host.show();
    auto* w = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto* dock = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    ASSERT_TRUE(studio && studio->activeDraft() && dock);
    auto& d = *studio->activeDraft();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    auto* next = dock->findChild<QPushButton*>("fixNext");
    auto* tool = w->findChild<QAction*>("pointTool");
    auto* box = w->findChild<QComboBox*>("editorPointClass");
    ASSERT_TRUE(page && next && tool && box);
    dock->findChild<QPushButton*>("mapOverview")->click();
    page->anchorClicked(QUrl(page->document()->find("教我修复").charFormat().anchorHref()));
    ASSERT_TRUE(next->isVisible());
    EXPECT_FALSE(next->isEnabled());
    EXPECT_TRUE(w->findChild<QWidget*>("lessonHighlight"));
    dock->hide();
    EXPECT_FALSE(w->findChild<QWidget*>("lessonHighlight"));
    dock->show();
    EXPECT_TRUE(w->findChild<QWidget*>("lessonHighlight"));
    tool->trigger();
    box->setCurrentText("light");
    EXPECT_TRUE(box->findChild<QWidget*>("lessonHighlight"));
    EXPECT_TRUE(page->toPlainText().contains("1 / 3"));
    box->setCurrentText("info_player_start");
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    EXPECT_FALSE(box->findChild<QWidget*>("lessonHighlight"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 0"}}));
    studio->refreshDraft();
    dock->sync();
    EXPECT_FALSE(next->isEnabled());
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 48"}}));
    studio->refreshDraft();
    dock->sync();
    EXPECT_TRUE(page->toPlainText().contains("3 / 3"));
    EXPECT_TRUE(next->isEnabled());
    EXPECT_TRUE(next->findChild<QWidget*>("lessonHighlight"));
}

TEST(MapAssistant, RepairWalkKeepsOneIssueThroughSelectionAndEditsAndRechecksLiveData) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_auto"
"delay" "-1"
"target" "other_problem"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    QuestionContext c{&draft};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.locateIssueEntity = [&](int id) { c.selected = id; dock.sync(); };
    dock.resize(320, 620);
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    dock.findChild<QPushButton*>("mapDiagnosis")->click();
    auto start = [&] {
        const auto link = page->document()->find("教我修复").charFormat().anchorHref();
        if (link.isEmpty()) return false;
        page->anchorClicked(QUrl(link));
        return true;
    };
    ASSERT_TRUE(start());
    auto* next = dock.findChild<QPushButton*>("fixNext");
    auto* back = dock.findChild<QPushButton*>("fixBack");
    auto* locate = dock.findChild<QPushButton*>("fixLocate");
    ASSERT_TRUE(next && back && locate && locate->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("1 / 3"));
    EXPECT_EQ(c.selected, -1);
    locate->click();
    EXPECT_EQ(c.selected, 1);
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("delay"));
    EXPECT_TRUE(page->toPlainText().contains("0.5"));
    const auto capture = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!capture.isEmpty()) ASSERT_TRUE(dock.grab().save(capture + "/repair-delay.png"));
    back->click();
    EXPECT_TRUE(page->toPlainText().contains("1 / 3"));
    next->click();
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("3 / 3"));
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("仍需修改"));
    EXPECT_EQ(draft.revision(), 0);
    ASSERT_TRUE(start());
    next->click();
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set,1,draft.pairId(1,1),"delay","0.5"}}));
    dock.sync();
    ASSERT_TRUE(next->isVisible());
    EXPECT_FALSE(page->toPlainText().contains("delay = -1"));
    next->click();
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("本项检查通过"));
    EXPECT_TRUE(page->toPlainText().contains("other_problem"));
    EXPECT_FALSE(next->isVisible());
    EXPECT_EQ(c.selected, 1);
    EXPECT_EQ(draft.revision(), 1);
    ASSERT_TRUE(draft.undo());
    dock.sync();
    dock.findChild<QPushButton*>("mapRecheck")->click();
    EXPECT_TRUE(page->toPlainText().contains("delay = -1"));
    EXPECT_TRUE(draft.canRedo());
}

TEST(MapAssistant, RepairWalkChecksTheOriginalLinkEvenWhenHiddenByHigherPriorityIssues) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_relay"
"target" "gate"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    QuestionContext c{&draft};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* next = dock.findChild<QPushButton*>("fixNext");
    ASSERT_TRUE(page && next);
    const auto begin = [&] {
        dock.findChild<QPushButton*>("mapDiagnosis")->click();
        page->anchorClicked(QUrl(page->document()->find("教我修复").charFormat().anchorHref()));
        return next->isVisible();
    };
    ASSERT_TRUE(begin());
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("targetname"));
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","trigger_counter"},{"count","-2"}}));
    next->click();
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("仍需修改"));
    EXPECT_TRUE(page->toPlainText().contains("未展开"));
    for (int i = 0; i < 3; ++i) ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(begin());
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","info_target"},{"targetname","gate"}}));
    for (int i = 0; i < 3; ++i) next->click();
    EXPECT_TRUE(page->toPlainText().contains("本项检查通过"));
    EXPECT_TRUE(page->toPlainText().contains("静态名称"));
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(begin());
    for (int i = 0; i < 2; ++i)
        ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","info_target"},{"targetname","gate"}}));
    for (int i = 0; i < 3; ++i) next->click();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    EXPECT_TRUE(page->toPlainText().contains("同名"));
}

TEST(MapAssistant, RepairWalkStopsOnDeletedEntityDocumentChangeOrWalkAndRejectsOldLinks) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_counter"
"count" "-2"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value()), other(parsed.value());
    QuestionContext c{&draft, nullptr, 1};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* next = dock.findChild<QPushButton*>("fixNext");
    ASSERT_TRUE(page && next);
    const auto begin = [&] {
        dock.findChild<QPushButton*>("mapFaults")->click();
        const QUrl link(page->document()->find("教我修复").charFormat().anchorHref());
        page->anchorClicked(link);
        EXPECT_TRUE(next->isVisible());
        return link;
    };
    const auto link = begin();
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("正整数"));
    dock.findChild<QPushButton*>("fixReturn")->click();
    page->anchorClicked(link);
    EXPECT_FALSE(next->isVisible());
    begin();
    ASSERT_TRUE(draft.removeEntity(1));
    c.selected = -1;
    next->click();
    EXPECT_FALSE(next->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("已删除"));
    ASSERT_TRUE(draft.undo());
    c.selected = 1;
    dock.sync();
    begin();
    c.draft = &other;
    dock.sync();
    EXPECT_FALSE(next->isVisible());
    begin();
    c.walking = true;
    dock.sync();
    EXPECT_FALSE(next->isVisible());
    EXPECT_EQ(other.revision(), 0);
}

TEST(MapAssistant, RepairWalkFromMapOverviewAndSelectedCheckInFiveLanguages) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" \"trigger_relay\"\n\"target\" \"lost\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    QuestionContext c{&draft};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.resize(320,600);
    dock.show();
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language, dock); });
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* next = dock.findChild<QPushButton*>("fixNext");
    ASSERT_TRUE(page && next);
    for (const auto* code : {"en","ru","ja","ko","zh-CN"}) {
        SCOPED_TRACE(code);
        switchUiLanguage(code, dock);
        c.selected = -1;
        dock.sync();
        dock.findChild<QPushButton*>("mapOverview")->click();
        const auto start = [&] {
            page->anchorClicked(QUrl(page->document()->find(uiText("教我修复")).charFormat().anchorHref()));
            return next->isVisible();
        };
        ASSERT_TRUE(start());
        EXPECT_TRUE(page->toPlainText().contains("info_player_start"));
        for (int i = 0; i < 3; ++i) next->click();
        EXPECT_TRUE(page->toPlainText().contains(uiText("仍需修改")));
        c.selected = 1;
        dock.sync();
        dock.findChild<QPushButton*>("mapInspect")->click();
        ASSERT_TRUE(start());
        next->click();
        QApplication::processEvents();
        EXPECT_TRUE(page->toPlainText().contains("targetname"));
        EXPECT_EQ(next->text(), uiText("下一步"));
        EXPECT_LE(next->sizeHint().width(), next->width());
        next->click();
        EXPECT_EQ(next->text(), uiText("复查"));
        next->click();
        EXPECT_TRUE(page->toPlainText().contains("lost"));
    }
    EXPECT_EQ(draft.revision(), 0);
}

class StructureRepair : public testing::Test {
  protected:
    MapWorkspace host;
    Window* window = host.activeDocument();
    MapEditor* editor = static_cast<MapEditor*>(window->centralWidget());
    EntityStudio* studio = static_cast<EntityStudio*>(window->findChild<QWidget*>("mapStudio"));
    AssistantQuestions* dock = static_cast<AssistantQuestions*>(window->findChild<QDockWidget*>("assistantQuestions"));
    MapDraft& draft = *studio->activeDraft();
    QTextBrowser* page = dock->findChild<QTextBrowser*>("questionHistory");
    QPushButton* locate = dock->findChild<QPushButton*>("fixLocate");
    QPushButton* next = dock->findChild<QPushButton*>("fixNext");
    BuildEvidence record;
    int owner{};
    QByteArray original, broken;

    void SetUp() override {
        host.resize(1440,900);
        host.show();
        editor->lessonBuild = &record;
        owner = draft.entityIdAt(0);
        ASSERT_TRUE(draft.addBox({0,0,0},{64,64,64},"GRID"));
        ASSERT_TRUE(draft.addBox({128,0,0},{192,64,64},"GRID"));
        const auto& doc = draft.document();
        const auto& solid = doc.entities()[0].brushes[0];
        original = doc.view(solid.span).toByteArray();
        broken = original.left(original.size()-1) + "\n" + doc.view(solid.faces[0].span).toByteArray() + "\n}";
        ASSERT_TRUE(draft.repairBrushSource(owner,0,broken));
        refresh();
    }
    void TearDown() override { editor->lessonBuild = nullptr; }
    void refresh() {
        studio->refreshDraft();
        QApplication::processEvents();
        dock->sync();
    }
    void begin(const char* button, int index = 0) {
        dock->findChild<QPushButton*>(button)->click();
        QTextCursor cursor;
        for (int i = 0; i <= index; ++i) cursor = page->document()->find("教我修复", cursor);
        ASSERT_FALSE(cursor.isNull()) << page->toPlainText().toStdString();
        page->anchorClicked(QUrl(cursor.charFormat().anchorHref()));
        ASSERT_TRUE(locate->isVisible());
        ASSERT_FALSE(next->isEnabled());
        EXPECT_TRUE(locate->findChild<QWidget*>("lessonHighlight"));
    }
    void build(const QString& status, const Report& report = {}, bool full = true) {
        BuildRequest request;
        request.draft = BuildMapRevision::capture(draft);
        request.includeRad = full;
        record.begin(request);
        editor->refreshBuildAnswers();
        EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
        record.finish("test",status,report);
        editor->refreshBuildAnswers();
    }
};

TEST_F(StructureRepair, DuplicateFacesHighlightAndWaitForTheActualSavedBrush) {
    ASSERT_TRUE(editor->locateProblem({qMakePair(0,0),{}}));
    dock->sync();
    ASSERT_NO_FATAL_FAILURE(begin("mapBrushCheck"));
    locate->click();
    ASSERT_TRUE(next->isEnabled());
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    EXPECT_TRUE(window->findChild<QLabel*>("problemBrushDetails")->text().contains("冲突面 6"));
    const auto edit = [&](bool save) {
        bool shown = false;
        QObject lifetime;
        QTimer::singleShot(60, &lifetime, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* source = dialog->findChild<QPlainTextEdit*>("problemBrushSource");
            ASSERT_TRUE(source);
            shown = true;
            EXPECT_EQ(source->extraSelections().size(),2);
            auto* mark = dialog->findChild<QWidget*>("fixSaveHighlight");
            ASSERT_TRUE(mark);
            const auto dir = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
            if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(dir + "/fix-brush.png"));
            source->selectAll();
            source->insertPlainText("{\n}");
            QTest::qWait(220);
            EXPECT_FALSE(mark->isVisible());
            source->selectAll();
            source->insertPlainText(QString::fromUtf8(original));
            QTest::qWait(220);
            ASSERT_TRUE(mark->isVisible());
            if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(dir + "/fix-brush-save.png"));
            if (save) QTest::mouseClick(mark->parentWidget(), Qt::LeftButton);
        });
        next->click();
        ASSERT_TRUE(shown);
    };
    const auto rev = draft.revision();
    ASSERT_NO_FATAL_FAILURE(edit(false));
    EXPECT_EQ(draft.revision(),rev);
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    ASSERT_NO_FATAL_FAILURE(edit(true));
    EXPECT_TRUE(page->toPlainText().contains("本项检查通过"));
    EXPECT_EQ(next->text(),uiText("复查"));
    ASSERT_TRUE(draft.undo());
    refresh();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    ASSERT_TRUE(draft.redo());
    refresh();
    ASSERT_EQ(next->text(),uiText("复查"));
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("发现 0 项问题"));
}

TEST_F(StructureRepair, DeletingBadBrushCannotPassByRenumberingItsNeighbour) {
    ASSERT_TRUE(editor->locateProblem({qMakePair(0,0),{}}));
    dock->sync();
    ASSERT_NO_FATAL_FAILURE(begin("mapBrushCheck"));
    locate->click();
    ASSERT_TRUE(draft.repairBrushSource(owner,0,{}));
    refresh();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    EXPECT_FALSE(next->isEnabled());
    EXPECT_FALSE(locate->isEnabled());
}

TEST_F(StructureRepair, SmallSolidHighlightsSizeAndVerifiesActualVolume) {
    ASSERT_TRUE(draft.addBox({0,128,0},{1,129,1},"SMALL"));
    refresh();
    ASSERT_TRUE(editor->locateProblem({qMakePair(0,2),{}}));
    dock->sync();
    ASSERT_NO_FATAL_FAILURE(begin("mapBrushCheck"));
    locate->click();
    ASSERT_TRUE(next->isEnabled());
    bool opened = false;
    QObject lifetime;
    QTimer::singleShot(80, &lifetime, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* mark = dialog->findChild<QWidget*>("fixSizeHighlight");
        ASSERT_TRUE(mark && mark->isVisible());
        auto* size = qobject_cast<QDoubleSpinBox*>(mark->parentWidget());
        ASSERT_TRUE(size);
        opened = true;
        const auto dir = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(dir + "/fix-size.png"));
        size->setValue(4);
        EXPECT_TRUE(qobject_cast<QDoubleSpinBox*>(mark->parentWidget()));
        size->setValue(16);
        ASSERT_TRUE(qobject_cast<QPushButton*>(mark->parentWidget()));
        QTest::mouseClick(mark->parentWidget(),Qt::LeftButton);
    });
    next->click();
    ASSERT_TRUE(opened);
    EXPECT_TRUE(checkBrushInput(draft.document().entities()[0].brushes[2],0,2).isEmpty());
    EXPECT_TRUE(page->toPlainText().contains("本项检查通过"));
}

TEST_F(StructureRepair, BuildNeedsFreshFullEvidenceAfterLocalRepair) {
    Report errors;
    errors.items << Finding{"compiler.output","ERROR","Error: unknown","build.log:1",{}}
                 << Finding{"map.duplicate_plane","ERROR","重复面 [entity 0, brush 0, sides 0 and 6]","build.log:2",{}};
    build("failed",errors);
    ASSERT_NO_FATAL_FAILURE(begin("mapLastBuild",1));
    locate->click();
    auto* details = window->findChild<QLabel*>("problemBrushDetails");
    ASSERT_TRUE(details && details->text().contains("冲突面 6"));
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    ASSERT_TRUE(draft.repairBrushSource(owner,0,original));
    refresh();
    ASSERT_EQ(next->text(),uiText("查看编译设置…"));
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    build("cancelled");
    build("failed",errors);
    build("succeeded",{},false);
    EXPECT_TRUE(page->toPlainText().contains("2 / 3"));
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    build("succeeded");
    EXPECT_TRUE(page->toPlainText().contains("3 / 3"));
    EXPECT_TRUE(page->toPlainText().contains("本项检查通过"));
    ASSERT_TRUE(draft.undo());
    refresh();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
}

TEST_F(StructureRepair, LeakCoordinatesAreAnInvestigationPointNotASelectedBrush) {
    Report errors;
    errors.items << Finding{"compiler.leak","ERROR","LEAK (128, 24, 16)","build.log:8",{}};
    build("failed",errors);
    ASSERT_NO_FATAL_FAILURE(begin("mapDiagnosis"));
    EXPECT_EQ(locate->text(),uiText("定位坐标"));
    locate->click();
    auto* details = window->findChild<QLabel*>("problemBrushDetails");
    ASSERT_TRUE(details && details->text().contains("128"));
    EXPECT_FALSE(window->findChild<QPushButton*>("editLocatedBrush")->isEnabled());
    EXPECT_TRUE(page->toPlainText().contains("点文件"));
    EXPECT_EQ(next->text(),uiText("查看编译设置…"));
    const auto dir = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!dir.isEmpty()) EXPECT_TRUE(dock->grab().save(dir + "/fix-leak.png"));
    build("timed_out");
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    BuildRequest request;
    request.draft = BuildMapRevision::capture(draft);
    request.options.onlyEntities = true;
    record.begin(request);
    record.finish("entities","succeeded",{});
    editor->refreshBuildAnswers();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    request.options.onlyEntities = false;
    request.map2Curve.emplace();
    record.begin(request);
    record.finish("derived","succeeded",{});
    editor->refreshBuildAnswers();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
}

TEST_F(StructureRepair, UnknownBuildProblemSelectsTheLogLineAndWaitsForNewRun) {
    Report errors;
    errors.items << Finding{"compiler.output","ERROR","Error: no stage output","build.log:2","Entity 0, Brush 1"};
    build("failed",errors);
    auto* messages = window->findChild<QDockWidget*>("editorMessages");
    ASSERT_TRUE(messages);
    auto* log = qobject_cast<QPlainTextEdit*>(messages->widget());
    ASSERT_TRUE(log);
    log->setPlainText("stage start\nError: no stage output\nend");
    messages->hide();
    ASSERT_NO_FATAL_FAILURE(begin("mapLastBuild"));
    EXPECT_EQ(locate->text(),uiText("查看编译日志"));
    locate->click();
    EXPECT_TRUE(messages->isVisible());
    EXPECT_EQ(log->textCursor().selectedText(),"Error: no stage output");
    EXPECT_EQ(next->text(),uiText("查看编译设置…"));
    bool opened = false;
    QObject lifetime;
    QTimer::singleShot(100,&lifetime,[&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { dialog->reject(); });
        auto* mark = dialog->findChild<QWidget*>("fixBuildHighlight");
        ASSERT_TRUE(mark);
        opened = true;
        auto* visible = dialog->findChild<QCheckBox*>("compileVisibleOnly");
        ASSERT_TRUE(visible);
        visible->setChecked(true);
        for (const auto* name : {"editorCsgMode_normal","editorBspMode_normal","editorVisMode_off","editorRadMode_normal"}) {
            auto* choice = dialog->findChild<QRadioButton*>(name);
            ASSERT_TRUE(choice);
            choice->click();
        }
        QTest::qWait(40);
        auto* vis = dialog->findChild<QRadioButton*>("editorVisMode_normal");
        ASSERT_TRUE(vis && vis->isVisible());
        EXPECT_EQ(mark->parentWidget(),vis);
        const auto dir = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
        if (!dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(dir + "/fix-build.png"));
        vis->click();
        QTest::qWait(40);
        EXPECT_EQ(mark->parentWidget(),visible);
        visible->setChecked(false);
        QTest::qWait(40);
        EXPECT_EQ(mark->parentWidget(),dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok));
    });
    next->click();
    EXPECT_TRUE(opened);
    editor->refreshBuildAnswers();
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    Report warnings;
    for (int i = 0; i < 3; ++i)
        warnings.items << Finding{"map.player_spawn","WARNING","Missing spawn","build.log:1",{}};
    warnings.items << Finding{"compiler.output","WARNING","Warning: no stage output","build.log:2",{}};
    build("succeeded",warnings);
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    build("succeeded");
    ASSERT_EQ(next->text(),uiText("复查"));
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("编译成功"));
    EXPECT_FALSE(page->toPlainText().contains("no stage output"));
}

TEST(MapAssistant, RepairWalkForBrushAndBuildOnlyRefreshesAvailableEvidence) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    ASSERT_TRUE(draft.addBox({0,0,0},{1,1,1},"SMALL"));
    const auto before = draft.revision();
    QuestionContext c{&draft, nullptr, 0};
    c.brushes = {{0,0}};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.show();
    auto* next = dock.findChild<QPushButton*>("fixNext");
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page && next);
    const auto start = [&] {
        page->anchorClicked(QUrl(page->document()->find("教我修复").charFormat().anchorHref()));
        return next->isVisible();
    };
    dock.findChild<QPushButton*>("mapBrushCheck")->click();
    ASSERT_TRUE(start());
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("尺寸"));
    next->click();
    c.brushes.clear();
    c.selected = -1;
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("重新选择固体"));
    BuildEvidence record;
    c.buildEvidence = &record;
    BuildRequest request;
    request.draft = BuildMapRevision::capture(draft);
    Report report;
    report.items << Finding{"compiler.leak","ERROR","LEAK","build.log:25",{}};
    record.begin(request);
    record.finish("trial","failed",report);
    dock.findChild<QPushButton*>("mapLastBuild")->click();
    ASSERT_TRUE(start());
    EXPECT_TRUE(page->toPlainText().contains("Alt+F3"));
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("点文件"));
    next->click();
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("build.log:25"));
    EXPECT_FALSE(page->toPlainText().contains("本项检查通过"));
    ASSERT_TRUE(start());
    dock.refreshBuildAnswers();
    EXPECT_FALSE(next->isVisible());
    report.items = {Finding{"compiler.output","ERROR","Unclassified diagnostic","build.log:40",{}}};
    record.begin(request);
    record.finish("second","failed",report);
    dock.findChild<QPushButton*>("mapLastBuild")->click();
    ASSERT_TRUE(start());
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("编译阶段"));
    EXPECT_FALSE(page->toPlainText().contains("点文件"));
    EXPECT_EQ(draft.revision(), before);
}

TEST(MapAssistant, OfflineRecheckKeepsTheOriginalSubjectThroughEditAndUndo) {
    auto parsed = MapDocument::parse(R"({
"classname" "trigger_relay"
"delay" "-1"
"target" "old_gate"
}
{
"classname" "trigger_auto"
"target" "unrelated"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d, nullptr, 0};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* retry = dock.findChild<QAction*>("questionRecheck");
    ASSERT_TRUE(page && retry);
    dock.findChild<QPushButton*>("mapFaults")->click();
    ASSERT_TRUE(page->toPlainText().contains("delay = -1"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,0,d.pairId(0,1),"delay","0"}}));
    c.selected = 1;
    retry->trigger();
    EXPECT_TRUE(page->toPlainText().contains("old_gate"));
    EXPECT_FALSE(page->toPlainText().contains("unrelated"));
    EXPECT_FALSE(page->toPlainText().contains("delay = -1"));
    auto* direct = dock.findChild<QPushButton*>("mapRecheck");
    ASSERT_TRUE(direct && direct->isVisible());
    EXPECT_TRUE(direct->text().contains("#0"));
    ASSERT_TRUE(d.undo());
    dock.sync();
    direct->click();
    EXPECT_TRUE(page->toPlainText().contains("delay = -1"));
    EXPECT_EQ(c.selected, 1);
    EXPECT_TRUE(d.canRedo());
    c.draft = &other;
    dock.sync();
    EXPECT_FALSE(direct->isVisible());
    EXPECT_FALSE(page->toPlainText().contains("old_gate"));
}

TEST(MapAssistant, OfflineMapReportLocatesTheRankedEntityAndRechecksTheWholeMap) {
    MapWorkspace workspace;
    workspace.resize(1440, 900);
    workspace.show();
    auto* w = workspace.activeDocument();
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto* page = w->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(studio && studio->activeDraft() && page);
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","trigger_relay"},{"origin","64 0 0"},{"target","missing"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","trigger_auto"},{"origin","128 0 0"},{"delay","-3"}}));
    const int id = d.entityIdAt(int(d.document().entities().size()) - 1);
    studio->refreshDraft();
    QApplication::processEvents();
    const auto before = d.revision();
    const auto bytes = d.document().originalBytes();
    w->findChild<QTabBar*>("mapSections")->setCurrentIndex(1);
    w->findChild<QPushButton*>("mapDiagnosis")->click();
    ASSERT_TRUE(page->toPlainText().contains("delay = -3"));
    QApplication::processEvents();
    const auto capture = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!capture.isEmpty())
        ASSERT_TRUE(w->findChild<QDockWidget*>("assistantQuestions")->grab().save(capture + "/offline-report.png"));
    const auto link = page->document()->find(uiText("定位实体"));
    ASSERT_FALSE(link.charFormat().anchorHref().isEmpty());
    QTest::mouseClick(page->viewport(), Qt::LeftButton, {}, page->cursorRect(link).center());
    EXPECT_EQ(editor->selectedEntity(), id);
    auto* direct = w->findChild<QPushButton*>("mapRecheck");
    ASSERT_TRUE(direct && direct->isVisible());
    EXPECT_TRUE(direct->text().contains(uiText("整张地图")));
    direct->click();
    EXPECT_TRUE(page->toPlainText().contains("missing"));
    auto guide = page->document()->find("教我修复");
    ASSERT_FALSE(guide.charFormat().anchorHref().isEmpty());
    const auto url = guide.charFormat().anchorHref();
    guide.setPosition(guide.selectionStart() + 2);
    const auto middle = page->cursorRect(guide).center();
    ASSERT_EQ(page->anchorAt(middle), url);
    QTest::mouseClick(page->viewport(), Qt::LeftButton, {}, middle);
    auto* next = w->findChild<QPushButton*>("fixNext");
    ASSERT_TRUE(next && next->isVisible());
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("0.5"));
    if (!capture.isEmpty())
        ASSERT_TRUE(w->findChild<QDockWidget*>("assistantQuestions")->grab().save(capture + "/repair-panel.png"));
    w->findChild<QPushButton*>("fixReturn")->click();
    EXPECT_EQ(editor->selectedEntity(), id);
    EXPECT_EQ(d.revision(), before);
    EXPECT_EQ(d.document().originalBytes(), bytes);
    w->findChild<QPushButton*>("clearQuestions")->click();
    EXPECT_FALSE(direct->isVisible());
}

TEST(MapAssistant, LocationLinksExpireWithTheReportAndNeverTrustMapText) {
    auto parsed = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_relay"
"target" "<a href='issue:1/1'>#77</a>"
}
)");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value()), other(parsed.value());
    QuestionContext c{&d};
    AssistantQuestions dock(nullptr, [&] { return c; });
    QList<int> located;
    dock.locateIssueEntity = [&](int id) { located.append(id); };
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* report = dock.findChild<QPushButton*>("mapDiagnosis");
    ASSERT_TRUE(page && report);
    report->click();
    const auto link = [&] { return QUrl(page->document()->find(uiText("定位实体")).charFormat().anchorHref()); };
    auto old = link();
    ASSERT_FALSE(old.isEmpty());
    EXPECT_TRUE(page->document()->find("#77").charFormat().anchorHref().isEmpty());
    page->anchorClicked(QUrl("issue:99999/1"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,1,d.pairId(1,1),"target","new_name"}}));
    page->anchorClicked(old); // The view has not refreshed yet.
    report->click();
    page->anchorClicked(old);
    EXPECT_TRUE(located.isEmpty());
    old = link();
    ASSERT_FALSE(old.isEmpty());
    page->anchorClicked(old);
    EXPECT_EQ(located, QList<int>{1});
    c.draft = &other;
    page->anchorClicked(old);
    report->click();
    old = link();
    c.walking = true;
    page->anchorClicked(old);
    EXPECT_EQ(located.size(), 1);
    EXPECT_FALSE(dock.findChild<QPushButton*>("mapRecheck")->isVisible());
}

TEST(MapAssistant, LocalizedRecheckUsesCurrentDataAndFitsTheDock) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    QuestionContext c{&d};
    int reads = 0;
    c.compilerIssues = [&] { return QStringList{"F9_TEST_" + QString::number(++reads)}; };
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.resize(320,600);
    dock.show();
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language, dock); });
    auto* direct = dock.findChild<QPushButton*>("mapRecheck");
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(direct && page);
    for (const auto* code : {"en", "ru", "ja", "ko", "zh-CN"}) {
        SCOPED_TRACE(code);
        switchUiLanguage(code, dock);
        dock.sync();
        dock.findChild<QPushButton*>("mapLastBuild")->click();
        const int before = reads;
        ASSERT_TRUE(direct->isVisible());
        EXPECT_TRUE(direct->text().contains(uiText("上次编译")));
        direct->click();
        EXPECT_EQ(reads, before + 1);
        EXPECT_TRUE(page->toPlainText().contains("F9_TEST_" + QString::number(reads)));
        dock.findChild<QPushButton*>("mapOverview")->click();
        QApplication::processEvents();
        EXPECT_TRUE(direct->text().contains(uiText("整张地图")));
        EXPECT_LE(direct->sizeHint().width(), direct->width());
    }
}

TEST(MapAssistant, SelectionActionOffersMountainPracticeFor256Brushes) {
    MapWorkspace host;
    host.resize(1420,870);
    host.show();
    host.activateWindow();
    auto* source = host.activeDocument();
    auto* editor = static_cast<MapEditor*>(source->centralWidget());
    auto* studio = static_cast<EntityStudio*>(source->findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Mountain,{-320,0,0},{-64,96,80},2,16,"BRICK_OXIDE",false,false,1.,37));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Mountain,{0,-320,0},{96,-64,80},2,16,"BRICK_OXIDE",false,false,1.,73));
    studio->refreshDraft();
    editor->showQuestions();
    QTest::qWait(200);
    editor->frame();
    auto* dock = source->findChild<QDockWidget*>("assistantQuestions");
    auto* action = dock->findChild<QPushButton*>("mapSelectionAction");
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    ASSERT_TRUE(action && top && !action->isVisible());
    ASSERT_EQ(editor->brushScene().brushes.size(),256);
    const auto before = d.document().originalBytes();
    const auto revision = d.revision();
    const auto bounds = top->rect().adjusted(8,8,-8,-8);
    QTest::mousePress(top,Qt::LeftButton,{},bounds.topLeft());
    QTest::mouseMove(top,bounds.bottomRight());
    QTest::mouseRelease(top,Qt::LeftButton,{},bounds.bottomRight());
    QTest::qWait(150);
    ASSERT_TRUE(action->isVisible());
    EXPECT_TRUE(action->text().contains("连接这两座山"));
    EXPECT_TRUE(action->text().contains("练习副本"));
    EXPECT_FALSE(dock->findChild<QPushButton*>("questionOptions")->isChecked());
    const auto capture = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!capture.isEmpty()) ASSERT_TRUE(dock->grab().save(capture + "/mountain-action.png"));
    QTest::mouseClick(action,Qt::LeftButton);
    ASSERT_NE(host.activeDocument(),source);
    QTest::qWait(150);
    EXPECT_TRUE(host.activeDocument()->findChild<QPushButton*>("pauseMountainDemo"));
    EXPECT_EQ(d.revision(),revision);
    EXPECT_EQ(d.document().originalBytes(),before);
}

TEST(MapAssistant, SelectionActionSwitchesBetweenExtensionBendAndEntityLink) {
    Window w;
    w.resize(1440,900);
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48,-40,0},{48,-24,16},"GRID"));
    ASSERT_TRUE(d.addBox({-48,24,0},{48,40,16},"GRID"));
    studio->refreshDraft();
    editor->showQuestions();
    QTest::qWait(150);
    auto* top = editor->findChild<QWidget*>("topView");
    auto* action = w.findChild<QPushButton*>("mapSelectionAction");
    auto* tabs = w.findChild<QTabBar*>("mapSections");
    ASSERT_TRUE(top && action && tabs);
    const auto pick = [&](int y, Qt::KeyboardModifiers mods) {
        editor->frame();
        const double scale = std::min(2.,.82*std::min(top->width()/256.,top->height()/128.));
        QTest::mouseClick(top,Qt::LeftButton,mods,{top->width()/2,qRound(top->height()*.5-y*scale)});
        QTest::qWait(100);
    };
    const auto before = d.revision();
    pick(-32,{});
    ASSERT_TRUE(action->isVisible());
    EXPECT_EQ(action->text(),"沿笔画续建");
    tabs->setCurrentIndex(1);
    EXPECT_FALSE(action->isVisible());
    pick(32,Qt::ControlModifier);
    ASSERT_TRUE(action->isVisible());
    ASSERT_EQ(action->text(),"弯道连接");
    action->click();
    ASSERT_TRUE(editor->pendingCurveBrushes());
    EXPECT_FALSE(editor->pendingCurveBrushes().value().isEmpty());
    EXPECT_EQ(d.revision(),before);
    QTest::keyClick(top, Qt::Key_Escape);
    ASSERT_TRUE(editor->pendingCurveBrushes().value().isEmpty());
    editor->locateEntity(-1,false);
    auto from = gams::fixtures::bindBrush(d, 0,0,"func_button");
    auto to = gams::fixtures::bindBrush(d, 0,0,"func_door");
    ASSERT_TRUE(from && to);
    studio->refreshDraft();
    const auto bytes = d.document().originalBytes();
    pick(-32,{});
    ASSERT_TRUE(action->isVisible());
    EXPECT_EQ(action->text(),"实体属性…");
    int opened = -1;
    editor->properties = [&] { opened = editor->selectedEntity(); };
    action->click();
    EXPECT_EQ(opened,from.value().first);
    pick(32,Qt::ControlModifier);
    ASSERT_TRUE(action->isVisible());
    ASSERT_TRUE(action->text().contains("连接实体"));
    EXPECT_EQ(d.document().originalBytes(),bytes);
    action->click();
    const auto name = d.firstValue(to.value().first,"targetname");
    EXPECT_FALSE(name.isEmpty());
    EXPECT_EQ(d.firstValue(from.value().first,"target"),name);
    EXPECT_FALSE(action->isVisible());
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),bytes);
}

TEST(MapAssistant, SelectionActionRejectsStaleClicksAndHidesWhenBusy) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,0},{64,16,8},"GRID"));
    ASSERT_TRUE(draft.addBox({100,0,0},{132,16,8},"GRID"));
    const auto scene = BrushScene::build(draft);
    QuestionContext state{&draft};
    state.selected = draft.entityIdAt(0);
    state.selectionScene = &scene;
    state.brushes = {{state.selected,0}};
    AssistantQuestions dock(nullptr,[&] { return state; });
    int runs = 0;
    dock.runSelectionAction = [&](auto) { ++runs; };
    dock.show();
    auto* action = dock.findChild<QPushButton*>("mapSelectionAction");
    ASSERT_TRUE(action && action->isVisible());
    state.brushes = {{state.selected,1}};
    action->click();
    EXPECT_EQ(runs,0);
    action->click();
    EXPECT_EQ(runs,1);
    state.selectionScene = nullptr;
    dock.sync();
    EXPECT_FALSE(action->isVisible());
    state.selectionScene = &scene;
    dock.sync();
    EXPECT_TRUE(action->isVisible());
    state.walking = true;
    dock.sync();
    EXPECT_FALSE(action->isVisible());
}

TEST(MapAssistant, LocalBrushSelectionSwitchesWithinWorldAndClearsOldFindings) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    ASSERT_TRUE(draft.addBox({0,0,0},{64,16,8},"BRICK_ONE"));
    ASSERT_TRUE(draft.addBox({100,0,0},{132,16,8},"STONE_TWO"));
    const auto before = draft.revision();
    QuestionContext c{&draft};
    AssistantQuestions dock(nullptr, [&] { return c; });
    dock.resize(320,600);
    dock.show();
    auto* sections = dock.findChild<QTabBar*>("mapSections");
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    auto* check = dock.findChild<QPushButton*>("mapBrushCheck");
    ASSERT_TRUE(sections && page && check);
    EXPECT_EQ(sections->currentIndex(), 1);
    EXPECT_FALSE(sections->isTabEnabled(0));
    dock.findChild<QPushButton*>("mapOverview")->click();
    EXPECT_TRUE(page->toPlainText().contains("检查整张地图"));
    dock.findChild<QPushButton*>("mapLastBuild")->click();
    EXPECT_TRUE(page->toPlainText().contains("无法判断"));
    EXPECT_FALSE(page->toPlainText().contains("检查整张地图"));
    c.selected = draft.entityIdAt(0);
    c.brushes = {{c.selected,0}};
    dock.sync();
    EXPECT_EQ(sections->currentIndex(),0);
    EXPECT_TRUE(check->isVisible());
    EXPECT_FALSE(dock.findChild<QPushButton*>("mapTrace")->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("64 × 16 × 8"));
    EXPECT_TRUE(page->toPlainText().contains("BRICK_ONE"));
    const auto capture = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!capture.isEmpty()) ASSERT_TRUE(dock.grab().save(capture + "/map-brush.png"));
    dock.findChild<QPushButton*>("mapConvex")->click();
    EXPECT_TRUE(page->toPlainText().contains("TWHL"));
    check->click();
    EXPECT_TRUE(page->toPlainText().contains("已检查 1 / 1"));
    c.brushes = {{c.selected,1}};
    dock.sync();
    EXPECT_TRUE(page->toPlainText().contains("STONE_TWO"));
    EXPECT_FALSE(page->toPlainText().contains("已检查"));
    c.brushes.insert({c.selected,0});
    dock.sync();
    check->click();
    EXPECT_TRUE(page->toPlainText().contains("已检查 2 / 2"));
    sections->setCurrentIndex(2);
    EXPECT_TRUE(dock.findChild<QPushButton*>("mapCourses")->menu());
    EXPECT_TRUE(dock.findChild<QPushButton*>("mapGuides")->menu());
    c.brushes.clear();
    c.selected = -1;
    dock.sync();
    EXPECT_EQ(sections->currentIndex(),1);
    EXPECT_FALSE(check->isVisible());
    EXPECT_FALSE(page->toPlainText().contains("STONE_TWO"));
    EXPECT_EQ(draft.revision(),before);
}

TEST(MapAssistant, ApiStateControlsTabsAndNeverSendsOnHandoff) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"func_button\"\n\"target\" \"missing_door\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    QuestionContext c{&draft,nullptr,draft.entityIdAt(0)};
    AssistantQuestions dock(nullptr,[&] { return c; });
    dock.show();
    auto* tabs = dock.findChild<QTabBar*>("assistantTabs");
    auto* field = dock.findChild<QLineEdit*>("questionInput");
    auto* output = dock.findChild<QTextBrowser*>("questionHistory");
    auto* handoff = dock.findChild<QPushButton*>("mapToAi");
    auto* trace = dock.findChild<QPushButton*>("mapTrace");
    ASSERT_TRUE(tabs && field && output && handoff && trace);
    ASSERT_TRUE(trace->isVisible());
    auto* related = dock.findChild<QPushButton*>("mapRelated");
    ASSERT_TRUE(related && related->isVisible());
    EXPECT_EQ(related->text(),dock.findChild<QAction*>("questionGuide_door")->text());
    related->click();
    EXPECT_TRUE(output->toPlainText().contains("TWHL"));
    trace->click();
    EXPECT_TRUE(output->toPlainText().contains("missing_door"));
    EXPECT_FALSE(tabs->isVisible() || field->isVisible() || handoff->isVisible());
    dock.setApiState(AssistantQuestions::ApiState::Enabled);
    ASSERT_TRUE(tabs->isVisible() && handoff->isVisible());
    handoff->click();
    EXPECT_EQ(tabs->currentIndex(),1);
    EXPECT_TRUE(field->isVisible() && field->text().isEmpty());
    EXPECT_TRUE(output->toPlainText().contains("missing_door"));
    field->setText("private draft");
    dock.setApiState(AssistantQuestions::ApiState::Unavailable);
    EXPECT_TRUE(dock.findChild<QLabel*>("apiNotice")->text().contains("连接失败"));
    tabs->setCurrentIndex(0);
    EXPECT_TRUE(trace->isVisible());
    EXPECT_FALSE(field->isVisible() || handoff->isVisible());
    dock.setApiState(AssistantQuestions::ApiState::Disabled);
    EXPECT_TRUE(field->text().isEmpty());
    EXPECT_FALSE(tabs->isVisible());
    EXPECT_EQ(draft.revision(),0);
}

TEST(AssistantQuestions, RightSideStartsOfflineAndReopensWithEnabledChat) {
    MapWorkspace workspace;
    workspace.resize(1440, 900);
    workspace.show();
    auto* window = workspace.activeDocument();
    ASSERT_TRUE(window);
    auto* dock = window->findChild<QDockWidget*>("assistantQuestions");
    auto* panel = window->findChild<QDockWidget*>("mapPropertiesDock");
    auto* field = window->findChild<QLineEdit*>("questionInput");
    auto* page = window->findChild<QTextBrowser*>("questionHistory");
    auto* send = window->findChild<QPushButton*>("askQuestion");
    ASSERT_TRUE(dock && panel && field && page && send);
    QApplication::processEvents();
    EXPECT_EQ(window->dockWidgetArea(dock), Qt::RightDockWidgetArea);
    EXPECT_FALSE(dock->isFloating() || dock->isWindow());
    ASSERT_TRUE(dock->isVisible() && panel->isVisible());
    EXPECT_FALSE(field->isVisible() || send->isVisible());
    EXPECT_EQ(dock->windowTitle(),uiText("地图助手"));
    const auto capture = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!capture.isEmpty()) ASSERT_TRUE(workspace.grab().save(capture + "/map-assistant.png"));
    static_cast<AssistantQuestions*>(dock)->setApiState(AssistantQuestions::ApiState::Enabled);
    dock->findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    window->centralWidget()->setFocus();
    ASSERT_TRUE(field->isVisible());
    EXPECT_GE(dock->x(), window->centralWidget()->geometry().right());
    EXPECT_TRUE(page->toPlainText().contains(uiText("AI 助手")));
    EXPECT_FALSE(field->hasFocus());
    QTest::mouseClick(field, Qt::LeftButton);
    QTest::keyClicks(field, "func_door");
    ASSERT_EQ(field->text(), "func_door");
    send->click();
    ASSERT_TRUE(page->toPlainText().contains("TWHL"));
    field->setText("怎么用？");
    QTest::keyClick(field, Qt::Key_Return);
    QApplication::processEvents();
    const auto chat = page->toPlainText();
    EXPECT_TRUE(field->text().isEmpty());
    EXPECT_EQ(chat.count(uiText("AI 助手")), 2);
    EXPECT_GT(chat.indexOf("怎么用？"), chat.indexOf("func_door"));
    EXPECT_GT(page->verticalScrollBar()->value(), 0);
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) ASSERT_TRUE(workspace.grab().save(output + "/ai-right.png"));
    workspace.resize(1110, 730);
    QApplication::processEvents();
    EXPECT_EQ(page->horizontalScrollBar()->maximum(), 0);
    EXPECT_GT(field->width(), 100);
    EXPECT_GT(window->centralWidget()->width(), 600);
    EXPECT_TRUE(send->isVisibleTo(window));
    if (!output.isEmpty()) ASSERT_TRUE(workspace.grab().save(output + "/ai-compact.png"));
    dock->close();
    EXPECT_FALSE(dock->isVisible());
    window->findChild<QAction*>("openQuestions")->trigger();
    EXPECT_TRUE(dock->isVisible());
    EXPECT_EQ(window->findChildren<QDockWidget*>("assistantQuestions").size(), 1);
    EXPECT_EQ(window->dockWidgetArea(dock), Qt::RightDockWidgetArea);
    EXPECT_EQ(window->window()->focusWidget(), field);
}

TEST(AssistantQuestions, LearningAndChecksShareTheAssistantDock) {
    MapWorkspace workspace;
    workspace.resize(1440, 900);
    workspace.show();
    auto* window = workspace.activeDocument();
    QApplication::processEvents();
    window->findChild<QAction*>("openQuestions")->trigger();
    auto* dock = window->findChild<QDockWidget*>("assistantQuestions");
    ASSERT_TRUE(dock && dock->isVisible());
    auto* tabs = dock->findChild<QTabBar*>("mapSections");
    ASSERT_TRUE(tabs);
    tabs->setCurrentIndex(1);
    auto* check = dock->findChild<QPushButton*>("mapIssues");
    ASSERT_TRUE(check && check->isVisible());
    check->click();
    auto* back = dock->findChild<QPushButton*>("tutorAsk");
    ASSERT_TRUE(back && back->isVisible());
    EXPECT_FALSE(tabs->isVisible());
    back->click();
    ASSERT_TRUE(tabs->isVisible());
    tabs->setCurrentIndex(2);
    auto* lesson = dock->findChild<QPushButton*>("mapLesson");
    EXPECT_FALSE(dock->findChild<QPushButton*>("questionsLesson"));
    EXPECT_FALSE(dock->findChild<QPushButton*>("questionsCheck"));
    EXPECT_FALSE(dock->findChild<QPushButton*>("questionBeginner")->isVisible());
    auto* beginner = dock->findChild<QPushButton*>("mapBeginner");
    ASSERT_TRUE(lesson && lesson->isVisible() && beginner && beginner->isVisible() && beginner->isEnabled());
    lesson->click();
    auto* practice = window->findChild<QDialog*>("doorLesson");
    ASSERT_TRUE(practice && practice->isVisible());
    practice->close();
}

TEST(AssistantQuestions, SelectedPracticeButtonIntroducesItselfAndAcceptsFollowups) {
    MapWorkspace workspace;
    workspace.resize(1440, 900);
    workspace.show();
    auto* original = workspace.activeDocument();
    original->findChild<QAction*>("openDoorLesson")->trigger();
    original->findChild<QPushButton*>("lessonRoom")->click();
    QApplication::processEvents();
    auto* window = workspace.activeDocument();
    ASSERT_NE(window, original);
    window->findChild<QDialog*>("doorLesson")->close();
    auto* editor = static_cast<MapEditor*>(window->centralWidget());
    auto* studio = static_cast<EntityStudio*>(window->findChild<QWidget*>("mapStudio"));
    auto* field = window->findChild<QLineEdit*>("questionInput");
    auto* page = window->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(studio && studio->activeDraft() && field && page && page->isVisible());
    const auto& draft = *studio->activeDraft();
    const auto before = draft.revision();
    editor->viewportLayout()->mapWindow()->showMaximized();
    QApplication::processEvents();
    editor->frame();
    editor->locateEntity(draft.entityIdAt(1), false);
    QApplication::processEvents();
    EXPECT_TRUE(page->toPlainText().contains("你选中了 func_button"));
    EXPECT_TRUE(page->toPlainText().contains("按下后给目标发送信号"));
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) ASSERT_TRUE(workspace.grab().save(output + "/ai-selection.png"));
    ASSERT_TRUE(window->findChild<QPushButton*>("mapTrace")->isVisible());
    auto* dock = static_cast<AssistantQuestions*>(window->findChild<QDockWidget*>("assistantQuestions"));
    dock->setApiState(AssistantQuestions::ApiState::Enabled);
    dock->findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    field->setText("这个按钮怎么用？");
    QTest::keyClick(field, Qt::Key_Return);
    field->setText("target 是什么意思？");
    QTest::keyClick(field, Qt::Key_Return);
    QApplication::processEvents();
    EXPECT_TRUE(page->toPlainText().contains("这个按钮怎么用？"));
    EXPECT_TRUE(page->toPlainText().contains("target 是什么意思？"));
    EXPECT_TRUE(page->toPlainText().contains("对方的 targetname"));
    EXPECT_TRUE(page->toPlainText().contains("草稿未填写"));
    if (!output.isEmpty()) ASSERT_TRUE(workspace.grab().save(output + "/ai-button.png"));
    const auto chat = page->toPlainText();
    window->findChild<QAction*>("openEntityGuide")->trigger();
    EXPECT_EQ(page->toPlainText(), chat);
    EXPECT_EQ(draft.revision(), before);
}

TEST(AssistantQuestions, InlineCoursesFollowChatWithoutOpeningTheLessonWindow) {
    Window window;
    window.resize(1110, 730);
    window.show();
    auto* field = window.findChild<QLineEdit*>("questionInput");
    auto* page = window.findChild<QTextBrowser*>("questionHistory");
    auto* progress = window.findChild<QProgressBar*>("questionProgress");
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(field && page && progress && studio && studio->activeDraft());
    const auto before = studio->activeDraft()->revision();
    auto ask = [&](QString text) {
        field->setText(text);
        QTest::keyClick(field, Qt::Key_Return);
    };
    ask("门为什么打不开？");
    EXPECT_FALSE(progress->isVisible());
    ask("教我用按钮开门");
    auto* dialog = window.findChild<QDialog*>("doorLesson");
    ASSERT_TRUE(dialog && !dialog->isVisible());
    EXPECT_TRUE(progress->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("教我用按钮开门"));
    EXPECT_TRUE(page->toPlainText().contains("按钮控制滑动门"));
    ask("我卡住了");
    EXPECT_TRUE(page->toPlainText().contains("中心叉"));
    ask("暂停");
    EXPECT_TRUE(page->toPlainText().contains("已暂停跟练"));
    window.findChild<QPushButton*>("questionPause")->click();
    EXPECT_FALSE(page->toPlainText().contains("已暂停跟练"));
    ask("教我画个方块");
    EXPECT_TRUE(page->toPlainText().contains("Shift+B"));
    window.findChild<QAction*>("questionCourse2")->trigger();
    EXPECT_TRUE(page->toPlainText().contains("将固体绑定为滑动门"));
    ask("我想学放灯");
    EXPECT_TRUE(page->toPlainText().contains("放置点光源"));
    window.findChild<QPushButton*>("clearQuestions")->click();
    EXPECT_TRUE(progress->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("放置点光源"));
    ask("结束跟练");
    EXPECT_FALSE(progress->isVisible());
    EXPECT_TRUE(page->toPlainText().contains("跟练已结束"));
    ask("Teach me to open a door with a button");
    EXPECT_TRUE(progress->isVisible());
    EXPECT_FALSE(dialog->isVisible());
    window.findChild<QDockWidget*>("assistantQuestions")->close();
    window.findChild<QAction*>("openQuestions")->trigger();
    EXPECT_FALSE(progress->isVisible());
    EXPECT_EQ(studio->activeDraft()->revision(), before);
}

TEST(AssistantQuestions, InlinePracticeChecksSelectionsUndoAndManualFeedback) {
    MapWorkspace workspace;
    workspace.resize(1440, 900);
    workspace.show();
    workspace.activateWindow();
    QApplication::processEvents();
    auto* original = workspace.activeDocument();
    auto* practice = original->findChild<QAction*>("questionPractice");
    ASSERT_TRUE(practice && practice->isVisible());
    practice->trigger();
    QApplication::processEvents();
    auto* window = workspace.activeDocument();
    ASSERT_NE(original, window);
    auto* editor = static_cast<MapEditor*>(window->centralWidget());
    auto* studio = static_cast<EntityStudio*>(window->findChild<QWidget*>("mapStudio"));
    auto* page = window->findChild<QTextBrowser*>("questionHistory");
    auto* progress = window->findChild<QProgressBar*>("questionProgress");
    auto* dialog = window->findChild<QDialog*>("doorLesson");
    auto* map = editor->viewportLayout()->mapWindow();
    auto* top = map->findChild<QWidget*>("topView");
    auto* camera = map->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(studio && studio->activeDraft() && page && progress && dialog && top && camera);
    map->showMaximized();
    QApplication::processEvents();
    ASSERT_FALSE(dialog->isVisible());
    ASSERT_TRUE(progress->isVisible() && page->toPlainText().contains("条纹"));
    auto& draft = *studio->activeDraft();
    const auto revision = draft.revision();
    editor->frame();
    const auto center = top->rect().center();
    const auto scale = std::clamp(0.82f * std::min(top->width() / 352.f, top->height() / 320.f), 0.01f, 2.f);
    auto* lesson = static_cast<DoorLesson*>(dialog);
    window->findChild<QPushButton*>("questionStuck")->click();
    EXPECT_EQ(lesson->highlightedEntity(top), draft.entityIdAt(1));
    const auto capture = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    if (!capture.isEmpty()) ASSERT_TRUE(workspace.grab().save(capture + "/m3-button.png"));
    QTest::mouseClick(top, Qt::LeftButton, {}, center + QPoint(qRound(-76*scale), qRound(2*scale)));
    EXPECT_EQ(lesson->highlightedEntity(top), draft.entityIdAt(2));
    if (!capture.isEmpty()) ASSERT_TRUE(workspace.grab().save(capture + "/m3-door.png"));
    EXPECT_EQ(progress->value(), 1);
    EXPECT_TRUE(page->toPlainText().contains("按住 Ctrl"));
    QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, center);
    ASSERT_EQ(progress->value(), 3);
    ASSERT_TRUE(page->toPlainText().contains("Ctrl+K"));
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    window->findChild<QPushButton*>("questionStuck")->click();
    EXPECT_TRUE(page->toPlainText().contains("Ctrl+K"));
    EXPECT_FALSE(page->toPlainText().contains("Ctrl+Q"));
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    if (!output.isEmpty()) ASSERT_TRUE(workspace.grab().save(output + "/ai-lesson.png"));
    ASSERT_EQ(draft.revision(), revision);
    workspace.activateWindow();
    auto* field = window->findChild<QLineEdit*>("questionInput");
    ASSERT_TRUE(field);
    auto* chatDock = static_cast<AssistantQuestions*>(window->findChild<QDockWidget*>("assistantQuestions"));
    chatDock->setApiState(AssistantQuestions::ApiState::Enabled);
    chatDock->findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    field->setText("先保留这个问题");
    field->setFocus();
    QApplication::processEvents();
    QTest::keyClick(field, Qt::Key_Escape);
    EXPECT_EQ(workspace.focusWidget(), top);
    EXPECT_EQ(field->text(), "先保留这个问题");
    EXPECT_EQ(progress->value(), 3);
    QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
    ASSERT_EQ(progress->value(), 4);
    EXPECT_TRUE(page->toPlainText().contains("连接已确认"));
    EXPECT_TRUE(window->findChild<QPushButton*>("walkPreviewButton")->findChild<QWidget*>("lessonHighlight"));
    EXPECT_EQ(draft.revision(), revision + 1);
    editor->undo(false);
    EXPECT_EQ(progress->value(), 2);
    EXPECT_FALSE(page->toPlainText().contains("连接已确认"));
    editor->undo(true);
    ASSERT_EQ(progress->value(), 4);
    const auto linked = draft.revision();
    auto* still = window->findChild<QPushButton*>("questionStill");
    ASSERT_TRUE(still && !still->isVisible());
    top->setFocus();
    QTest::keyClick(top, Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    EXPECT_FALSE(window->findChild<QWidget*>("lessonHighlight"));
    QTest::keyClick(camera, Qt::Key_F5);
    ASSERT_FALSE(editor->walkingPosition());
    ASSERT_TRUE(still->isVisible());
    still->click();
    EXPECT_TRUE(page->toPlainText().contains("你反馈门没有移动"));
    EXPECT_FALSE(dialog->isVisible());
    window->findChild<QPushButton*>("questionEnd")->click();
    EXPECT_FALSE(progress->isVisible());
    EXPECT_EQ(draft.revision(), linked);
}

TEST(AssistantQuestions, EditorSelectionGuardAndLessonEntryRemainReadOnly) {
    Window window;
    window.show();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    auto light = draft.createPoint(draft.revision(), {{"classname","light"}, {"origin","64 0 64"}});
    auto sound = draft.createPoint(draft.revision(), {{"classname","ambient_generic"}, {"origin","0 0 16"}});
    ASSERT_TRUE(light && sound);
    studio->refreshDraft();
    const auto before = draft.revision();
    editor->locateEntity(light.value(), false);
    auto* menu = window.findChild<QAction*>("openQuestions");
    ASSERT_TRUE(menu);
    menu->trigger();
    auto* dialog = window.findChild<QDockWidget*>("assistantQuestions");
    auto* input = window.findChild<QLineEdit*>("questionInput");
    auto* page = window.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(dialog && input && page && dialog->isVisible() && !dialog->isModal());
    auto ask = [&](QString text) {
        input->setText(text);
        QTest::keyClick(input, Qt::Key_Return);
    };
    ask("这个实体是什么？");
    EXPECT_TRUE(page->toPlainText().contains("点光源"));
    ask("origin");
    EXPECT_TRUE(page->toPlainText().contains("64 0 64"));
    editor->locateEntity(sound.value(), false);
    EXPECT_FALSE(page->toPlainText().contains("64 0 64"));
    ask("<b>这个实体是什么？</b>");
    EXPECT_TRUE(page->toPlainText().contains("<b>") && page->toPlainText().contains("环境音"));
    dialog->findChild<QPushButton*>("clearQuestions")->click();
    EXPECT_FALSE(page->toPlainText().contains("环境音"));
    dialog->findChild<QTabBar*>("mapSections")->setCurrentIndex(2);
    dialog->findChild<QPushButton*>("mapLesson")->click();
    auto* pause = window.findChild<QPushButton*>("lessonPause");
    ASSERT_TRUE(pause);
    pause->click();
    EXPECT_TRUE(page->toPlainText().contains("已暂停跟练"));
    pause->click();
    EXPECT_FALSE(page->toPlainText().contains("已暂停跟练"));
    window.findChild<QPushButton*>("lessonQuestions")->click();
    EXPECT_TRUE(page->toPlainText().contains(window.findChild<QLabel*>("lessonTask")->text()));
    window.findChild<QDialog*>("doorLesson")->close();
    EXPECT_FALSE(page->toPlainText().contains("下一步怎么做"));
    ask("下一步怎么做？");
    dialog->close();
    EXPECT_FALSE(page->toPlainText().contains("下一步怎么做"));
    EXPECT_EQ(draft.revision(), before);
}

TEST(AssistantQuestions, TutorialSearchAndClearedRequestsDoNotResurrectOldAnswers) {
    AssistantQuestions dialog(nullptr, [] { return QuestionContext{}; });
    dialog.show();
    auto* page = dialog.findChild<QTextBrowser*>("questionHistory");
    dialog.ask("HINT 与 VIS");
    dialog.findChild<QPushButton*>("clearQuestions")->click();
    dialog.ask("如何制作天空盒");
    ASSERT_TRUE(QTest::qWaitFor([&] { return !page->toPlainText().contains("正在查找"); }, 15000));
    EXPECT_FALSE(page->toPlainText().contains("HINT 与 VIS"));
    EXPECT_TRUE(page->toPlainText().contains("http")) << page->toPlainText().toStdString();
    dialog.ask("zzzzqqqqxyz");
    ASSERT_TRUE(QTest::qWaitFor([&] { return page->toPlainText().contains("没有找到可靠依据"); }));
}

#if defined(GAMS_LOCAL_TUTOR_MODEL) || defined(GAMS_GEMINI_ASSISTANT)
namespace {
class FakeReply final : public QNetworkReply {
  public:
    explicit FakeReply(QObject* parent) : QNetworkReply(parent) { open(QIODevice::ReadOnly); }
    void abort() override {
        setError(OperationCanceledError, "aborted");
        setFinished(true);
        emit finished();
    }
    void offline() {
        setError(ConnectionRefusedError, "offline");
        setFinished(true);
        emit finished();
    }
    void deliver(QByteArray text, int status = 200) {
        bytes = std::move(text);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, status);
        setFinished(true);
        emit readyRead();
        if (error() == NoError) emit finished();
    }
    qint64 bytesAvailable() const override { return bytes.size() + QNetworkReply::bytesAvailable(); }
    qint64 readData(char* data, qint64 size) override {
        const auto n = std::min<qint64>(bytes.size(), size);
        if (n == 0) return -1;
        memcpy(data, bytes.constData(), size_t(n));
        bytes.remove(0, n);
        return n;
    }
    QByteArray bytes;
};
class FakeNetwork final : public QNetworkAccessManager {
  public:
    QNetworkRequest request;
    QByteArray payload;
    FakeReply* latest{};
    int posts{};
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& req, QIODevice* out) override {
        EXPECT_EQ(op, PostOperation);
        request = req;
        payload = out->readAll();
        ++posts;
        latest = new FakeReply(this);
        return latest;
    }
};
QByteArray chat(const QString& content) {
    QJsonObject message{{"role","assistant"},{"content",content}};
    QJsonObject choice{{"finish_reason","stop"},{"message",message}};
    return QJsonDocument(QJsonObject{{"choices",QJsonArray{choice}}}).toJson();
}
} // namespace

#ifdef GAMS_GEMINI_ASSISTANT
namespace {
QByteArray googleAnswer(const FakeNetwork& network, const QString& explanation) {
    const auto messages = QJsonDocument::fromJson(network.payload).object()["messages"].toArray();
    const auto data = QJsonDocument::fromJson(messages.last().toObject()["content"].toString().toUtf8()).object();
    return chat(QString::fromUtf8(QJsonDocument(QJsonObject{{"requestId",data["requestId"]},
        {"intent","explain"},{"lessonId",""},{"explanation",explanation},{"evidenceIds",QJsonArray{1}}}).toJson()));
}
constexpr auto sampleKey = "not-a-real-credential-1234567";
}
TEST(GeminiSettings, KeyAndEndpointMustMatchAndSecretCannotBeEchoedInPayload) {
    FakeNetwork network;
    TutorModel model(nullptr,&network);
    TutorRequest req{11434,TutorRequest::geminiModel(),"target?",{"The name of the target."}};
    int rejected = 0;
    auto reject = [&](const TutorReply& result) { ++rejected; EXPECT_TRUE(result.explanation.isEmpty()); };
    model.send(req,reject,sampleKey);
    req.gemini = true;
    model.send(req,reject);
    req.question = QString("test ") + sampleKey;
    model.send(req,reject,sampleKey);
    req.question = "AQ." + QString(50,'a');
    model.send(req,reject,sampleKey);
    req.question = "target?";
    req.model = "unapproved";
    model.send(req,reject,sampleKey);
    EXPECT_EQ(rejected,5);
    EXPECT_EQ(network.posts,0);
}
TEST(GeminiSettings, F2OpensOfflineAndDoesNotSaveUnverifiedKey) {
    Window window;
    window.show();
    auto* action = window.findChild<QAction*>("configureStudio");
    ASSERT_TRUE(action);
    bool visited = false;
    QTimer::singleShot(0,&window,[&] {
        auto* d = window.findChild<QDialog*>("studioConfiguration");
        ASSERT_TRUE(d);
        auto close = qScopeGuard([d] { d->reject(); });
        auto* pages = d->findChild<QTabWidget*>("configurationTabs");
        ASSERT_TRUE(pages);
        pages->setCurrentIndex(pages->count()-1);
        EXPECT_EQ(pages->tabText(pages->currentIndex()),uiText("AI 接口"));
        auto* input = d->findChild<QLineEdit*>("geminiKey");
        auto* enabled = d->findChild<QCheckBox*>("geminiEnabled");
        auto* check = d->findChild<QPushButton*>("testGemini");
        ASSERT_TRUE(input && check && enabled && enabled->isVisible());
        EXPECT_FALSE(input->isEnabled() || enabled->isChecked() || check->isEnabled());
        EXPECT_EQ(input->echoMode(),QLineEdit::Password);
        enabled->click();
        input->setText(sampleKey);
        EXPECT_TRUE(check->isEnabled());
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
        EXPECT_FALSE(GeminiSession::current().enabled());
        EXPECT_FALSE(window.findChild<QTabBar*>("assistantTabs")->isVisible());
        auto folder = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
        if (!folder.isEmpty()) EXPECT_TRUE(d->grab().save(folder+"/gemini-config.png"));
        visited = true;
    });
    action->trigger();
    EXPECT_TRUE(visited);
    auto preferences = userPreferences::store();
    for (const auto& k : preferences.allKeys()) EXPECT_FALSE(preferences.value(k).toString().contains(sampleKey));
}

TEST(GeminiSettings, RejectedChangedAndCancelledCredentialsNeverEnableChat) {
    FakeNetwork network;
    {
        GeminiSettings form(&network);
        auto* enabled = form.findChild<QCheckBox*>("geminiEnabled");
        auto* input = form.findChild<QLineEdit*>("geminiKey");
        auto* test = form.findChild<QPushButton*>("testGemini");
        auto* status = form.findChild<QLabel*>("geminiStatus");
        enabled->click();
        input->setText("short");
        test->click();
        EXPECT_EQ(network.posts,0);
        input->setText(sampleKey);
        test->click();
        EXPECT_FALSE(form.ready());
        EXPECT_EQ(network.posts,1);
        network.latest->deliver("not ok",403);
        EXPECT_TRUE(status->text().contains("权限"));
        form.apply();
        EXPECT_FALSE(GeminiSession::current().enabled());
        test->click();
        network.latest->deliver({},429);
        EXPECT_TRUE(status->text().contains("配额"));
        test->click();
        auto* old = network.latest;
        input->setText(QString(sampleKey)+"-changed");
        old->deliver(googleAnswer(network,"late"));
        EXPECT_FALSE(form.ready());
        test->click();
        network.latest->deliver(googleAnswer(network,"ok"));
        EXPECT_TRUE(form.ready());
        input->setText(sampleKey);
        EXPECT_FALSE(form.ready());
        test->click();
        network.latest->deliver(googleAnswer(network,"ok"));
        EXPECT_TRUE(form.ready());
    }
    EXPECT_FALSE(GeminiSession::current().enabled());
}

TEST(GeminiSettings, VerifiedSessionRequiresConsentAndDisablesAcrossWindows) {
    FakeNetwork network;
    GeminiSettings form(&network);
    auto* enabled = form.findChild<QCheckBox*>("geminiEnabled");
    auto* input = form.findChild<QLineEdit*>("geminiKey");
    auto cleanup = qScopeGuard([&] { enabled->setChecked(false); form.apply(); });
    auto parsed = MapDocument::parse("{\n\"classname\" \"func_button\"\n\"target\" \"PRIVATE_DOOR\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    AssistantQuestions dock(nullptr,[&]{return QuestionContext{&draft,nullptr,draft.entityIdAt(0)};},&network);
    dock.resize(400,700);
    dock.show();
    auto* tabs = dock.findChild<QTabBar*>("assistantTabs");
    EXPECT_FALSE(tabs->isVisible());
    enabled->click();
    input->setText(sampleKey);
    form.findChild<QPushButton*>("testGemini")->click();
    ASSERT_EQ(network.posts,1);
    EXPECT_EQ(network.request.url().toString(),"https://generativelanguage.googleapis.com/v1beta/openai/chat/completions");
    EXPECT_EQ(network.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),int(QNetworkRequest::ManualRedirectPolicy));
    EXPECT_EQ(network.request.rawHeader("Authorization"),"Bearer "+QByteArray(sampleKey));
    EXPECT_FALSE(network.payload.contains(sampleKey) || network.payload.contains("PRIVATE_DOOR"));
    network.latest->deliver(googleAnswer(network,"ok"));
    ASSERT_TRUE(form.ready());
    EXPECT_FALSE(tabs->isVisible());
    form.apply();
    ASSERT_TRUE(tabs->isVisible());
    EXPECT_TRUE(input->text().isEmpty());
    EXPECT_EQ(tabs->currentIndex(),0);
    AssistantQuestions second(nullptr,[]{return QuestionContext{};},&network);
    second.show();
    ASSERT_TRUE(second.findChild<QTabBar*>("assistantTabs")->isVisible());
    tabs->setCurrentIndex(1);
    dock.ask("按钮的 target 是什么意思？");
    auto* more = dock.findChild<QPushButton*>("explainQuestion");
    ASSERT_TRUE(more && more->isVisible());
    auto review = [&](bool approve) {
        QTimer::singleShot(0,&dock,[&,approve] {
            auto* d = dock.findChild<QDialog*>("tutorPreview");
            ASSERT_TRUE(d);
            const auto body = d->findChild<QPlainTextEdit*>("tutorPayload")->toPlainText();
            EXPECT_FALSE(body.contains("PRIVATE_DOOR") || body.contains(sampleKey));
            EXPECT_TRUE(body.contains(TutorRequest::geminiModel()));
            EXPECT_TRUE(d->findChild<QLineEdit*>("tutorModelName")->isHidden());
            auto* submit = d->findChild<QPushButton*>("tutorApprove");
            EXPECT_TRUE(submit && submit->isEnabled());
            if (approve && submit && submit->isEnabled()) submit->click();
            else d->reject();
        });
        more->click();
    };
    review(false);
    EXPECT_EQ(network.posts,1);
    review(true);
    ASSERT_EQ(network.posts,2);
    EXPECT_EQ(network.request.url().host(),"generativelanguage.googleapis.com");
    EXPECT_FALSE(network.payload.contains(sampleKey) || network.payload.contains("PRIVATE_DOOR"));
    network.latest->deliver(googleAnswer(network,"GOOGLE_OK"));
    EXPECT_TRUE(dock.findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("GOOGLE_OK"));
    {
        GeminiSettings reopened(&network);
        EXPECT_TRUE(reopened.findChild<QCheckBox*>("geminiEnabled")->isChecked());
        EXPECT_TRUE(reopened.findChild<QLineEdit*>("geminiKey")->text().isEmpty());
        EXPECT_TRUE(reopened.ready());
        reopened.apply();
        EXPECT_TRUE(tabs->isVisible());
    }
    review(true);
    auto* late = network.latest;
    enabled->click();
    form.apply();
    late->deliver(googleAnswer(network,"TOO_LATE"));
    EXPECT_FALSE(tabs->isVisible());
    EXPECT_FALSE(second.findChild<QTabBar*>("assistantTabs")->isVisible());
    EXPECT_FALSE(dock.findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("TOO_LATE"));
    EXPECT_EQ(network.posts,3);
    EXPECT_EQ(draft.revision(),0);
}
#endif
#endif
#ifdef GAMS_LOCAL_TUTOR_MODEL
TEST(AssistantModel, LocalSetupHandoffPreviewAndDisableAreExplicit) {
    auto doc = MapDocument::parse("{\n\"classname\" \"func_button\"\n\"target\" \"SECRET_OBJECT\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    FakeNetwork transport;
    AssistantQuestions dock(nullptr,[&] { return QuestionContext{&draft,nullptr,draft.entityIdAt(0)}; },&transport);
    dock.show();
    auto* tabs = dock.findChild<QTabBar*>("assistantTabs");
    auto* config = dock.findChild<QPushButton*>("configureLocalTutor");
    auto* options = dock.findChild<QPushButton*>("questionOptions");
    ASSERT_TRUE(tabs && config && options);
    EXPECT_FALSE(tabs->isVisible());
    options->click();
    ASSERT_TRUE(config->isVisible());
    QTimer::singleShot(0,&dock,[&] {
        auto* input = dock.findChild<QInputDialog*>();
        ASSERT_TRUE(input);
        input->setTextValue("mock-model");
        input->accept();
    });
    config->click();
    ASSERT_TRUE(tabs->isVisible());
    EXPECT_EQ(tabs->currentIndex(),1);
    tabs->setCurrentIndex(0);
    dock.findChild<QPushButton*>("mapTrace")->click();
    dock.findChild<QPushButton*>("mapToAi")->click();
    auto* more = dock.findChild<QPushButton*>("explainQuestion");
    ASSERT_TRUE(more && more->isVisible());
    bool reviewed = false;
    QTimer::singleShot(0,&dock,[&] {
        auto* preview = dock.findChild<QDialog*>("tutorPreview");
        ASSERT_TRUE(preview);
        const auto text = preview->findChild<QPlainTextEdit*>("tutorPayload")->toPlainText();
        EXPECT_TRUE(text.contains("mock-model"));
        EXPECT_FALSE(text.contains("SECRET_OBJECT"));
        reviewed = true;
        preview->reject();
    });
    more->click();
    EXPECT_TRUE(reviewed);
    options->click();
    config->click();
    EXPECT_FALSE(tabs->isVisible());
    EXPECT_TRUE(dock.findChild<QPushButton*>("mapTrace")->isVisible());
    EXPECT_EQ(transport.posts,0);
}
TEST(AssistantQuestions, FakeModelChecksDestinationEvidenceCancellationAndBadReplies) {
    FakeNetwork transport;
    TutorModel model(nullptr, &transport);
    const TutorRequest request{11434, "example", "target?", {"target points to targetname"}};
    EXPECT_EQ(transport.posts, 0);
    QString answer;
    int calls = 0;
    auto done = [&](TutorReply r) { answer = r.explanation; ++calls; };
    const auto valid = chat(QString(R"({"requestId":"%1","intent":"explain","lessonId":"","explanation":"有依据","evidenceIds":[1]})").arg(request.requestId));
    model.send(request, done);
    EXPECT_EQ(transport.request.url().toString(), "http://127.0.0.1:11434/v1/chat/completions");
    EXPECT_EQ(transport.payload, request.body());
    EXPECT_EQ(transport.request.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(),
              QNetworkRequest::ManualRedirectPolicy);
    EXPECT_EQ(transport.proxy().type(), QNetworkProxy::NoProxy);
    transport.latest->deliver(valid);
    EXPECT_EQ(answer, "有依据  [1]");
    model.send(request, done);
    auto* old = transport.latest;
    model.cancel();
    old->deliver(valid);
    EXPECT_EQ(calls, 1);
    for (const auto& bad : QList<QByteArray>{"not json", QByteArray(34000, 'x'),
            chat(R"({"explanation":"假引用","evidenceIds":[2]})"),
            chat(R"({"explanation":"额外操作","evidenceIds":[1],"action":"edit"})")}) {
        answer = "pending";
        model.send(request, done);
        transport.latest->deliver(bad);
        EXPECT_TRUE(answer.isEmpty());
        EXPECT_FALSE(model.busy());
    }
    model.send(request, done);
    transport.latest->deliver(valid, 302);
    EXPECT_TRUE(answer.isEmpty());
    EXPECT_EQ(transport.posts, 7);
    model.send(request, done);
    auto* deadline = transport.latest->findChild<QTimer*>(QString(), Qt::FindDirectChildrenOnly);
    ASSERT_TRUE(deadline && deadline->isActive());
    EXPECT_EQ(deadline->interval(), 45000);
    deadline->start(1);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !model.busy(); }));
    EXPECT_TRUE(answer.isEmpty());
    EXPECT_EQ(calls, 7);
}

TEST(AssistantModel, AllowsOneReviewedRequestThenDiscardsChangedContextAndLateReplies) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"func_door\"\n\"targetname\" \"SECRET_ENTITY\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    QuestionContext state{&draft, nullptr, draft.entityIdAt(0)};
    state.lesson = "SECRET_HINT";
    state.chatProgress = 2;
    state.course = int(LessonCourse::Door);
    FakeNetwork transport;
    AssistantQuestions dock(nullptr, [&] { return state; }, &transport);
    dock.show();
    dock.setApiState(AssistantQuestions::ApiState::Enabled);
    dock.findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    auto* more = dock.findChild<QPushButton*>("explainQuestion");
    auto* cancel = dock.findChild<QPushButton*>("cancelExplanation");
    auto* history = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(more && cancel && history);
    const auto ask = [&] { dock.ask("targetname"); };
    QByteArray shown;
    auto preview = [&](bool approve, bool stale = false) {
        QTimer::singleShot(0, &dock, [&, approve, stale] {
            auto* p = dock.findChild<QDialog*>("tutorPreview");
            ASSERT_TRUE(p);
            auto* model = p->findChild<QLineEdit*>("tutorModelName");
            auto* question = p->findChild<QLineEdit*>("tutorQuestion");
            auto* send = p->findChild<QPushButton*>("tutorApprove");
            auto* step = p->findChild<QCheckBox*>("tutorShareStep");
            auto* payload = p->findChild<QPlainTextEdit*>("tutorPayload");
            if (!model || !question || !send || !step || !payload) {
                p->reject();
                FAIL() << "incomplete preview";
            }
            model->setText("test-model");
            EXPECT_FALSE(step->isChecked());
            EXPECT_FALSE(payload->toPlainText().contains("SECRET"));
            EXPECT_FALSE(payload->toPlainText().contains("2/4"));
            question->setText("api_key=SECRET");
            EXPECT_FALSE(send->isEnabled());
            question->setText("targetname?");
            step->setChecked(true);
            shown = payload->toPlainText().toUtf8();
            EXPECT_TRUE(shown.contains("2/4"));
            EXPECT_FALSE(shown.contains("SECRET"));
            if (stale) state.chatProgress = 3;
            if (approve && send->isEnabled()) send->click();
            else p->reject();
        });
        more->click();
    };
    ask();
    preview(false);
    preview(true, true);
    EXPECT_EQ(transport.posts, 0);
    state.chatProgress = 2;
    ask();
    preview(true);
    ASSERT_EQ(transport.posts, 1);
    EXPECT_EQ(shown, transport.payload);
    EXPECT_TRUE(cancel->isVisible());
    const auto replyFor = [&] {
        auto messages = QJsonDocument::fromJson(transport.payload).object()["messages"].toArray();
        auto payload = QJsonDocument::fromJson(messages.last().toObject()["content"].toString().toUtf8()).object();
        return chat(QString::fromUtf8(QJsonDocument(QJsonObject{{"requestId", payload["requestId"]},
            {"intent","explain"},{"lessonId",""},{"explanation","REVIEWED"},{"evidenceIds",QJsonArray{1}}}).toJson()));
    };
    const auto old = replyFor();
    cancel->click();
    transport.latest->deliver(old);
    EXPECT_FALSE(history->toPlainText().contains("REVIEWED"));
    preview(true);
    transport.latest->deliver(old);
    EXPECT_FALSE(history->toPlainText().contains("REVIEWED"));
    EXPECT_TRUE(history->toPlainText().contains("SECRET_ENTITY"));
    preview(true);
    state.course = int(LessonCourse::Block);
    transport.latest->deliver(replyFor());
    EXPECT_FALSE(history->toPlainText().contains("REVIEWED"));
    state.course = int(LessonCourse::Door);
    ask();
    preview(true);
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, state.selected, 0, "speed", "100"}}));
    transport.latest->deliver(replyFor());
    EXPECT_FALSE(history->toPlainText().contains("REVIEWED"));
    ask();
    preview(true);
    transport.latest->deliver(replyFor());
    EXPECT_TRUE(history->toPlainText().contains("REVIEWED"));
    EXPECT_EQ(transport.posts, 5);
    EXPECT_EQ(state.chatProgress, 2);
}

TEST(AssistantModel, AValidatedSuggestionDoesNotSelectACourseOrChangeTheDraft) {
    auto map = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    FakeNetwork net;
    AssistantQuestions dock(nullptr, [&] { return QuestionContext{&draft}; }, &net);
    dock.setApiState(AssistantQuestions::ApiState::Enabled);
    dock.findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    int started = 0;
    dock.startCourse = [&](LessonCourse) { ++started; };
    dock.controlCourse = [](LessonControl) { FAIL(); };
    dock.show();
    dock.ask("帮我做个门");
    QTimer::singleShot(0, &dock, [&] {
        auto* p = dock.findChild<QDialog*>("tutorPreview");
        ASSERT_TRUE(p);
        p->findChild<QLineEdit*>("tutorModelName")->setText("example");
        auto* send = p->findChild<QPushButton*>("tutorApprove");
        if (send && send->isEnabled()) send->click();
        else p->reject();
    });
    dock.findChild<QPushButton*>("explainQuestion")->click();
    ASSERT_EQ(net.posts, 1);
    auto messages = QJsonDocument::fromJson(net.payload).object()["messages"].toArray();
    auto data = QJsonDocument::fromJson(messages.last().toObject()["content"].toString().toUtf8()).object();
    const auto choices = data["evidence"].toArray();
    ASSERT_EQ(choices.size(), 2);
    const auto first = choices.at(0).toObject();
    QJsonObject suggestion{{"requestId",data["requestId"]},{"intent","suggest"},
        {"lessonId",first["lessonId"]},{"explanation","SUGGESTION"},{"evidenceIds",QJsonArray{1}}};
    net.latest->deliver(chat(QString::fromUtf8(QJsonDocument(suggestion).toJson())));
    const auto text = dock.findChild<QTextBrowser*>("questionHistory")->toPlainText();
    EXPECT_TRUE(text.contains("SUGGESTION") && text.contains(first["text"].toString()));
    EXPECT_EQ(started, 0);
    EXPECT_EQ(draft.document().originalBytes(), map.value().originalBytes());
    dock.findChild<QPushButton*>("pickBind")->click();
    EXPECT_EQ(started, 1);
    EXPECT_EQ(net.posts, 1);
}

TEST(AssistantModel, RefusalOfflineStatusAndForgedCommandsNeverTurnIntoAnswers) {
    TutorRequest req{11434, "demo", "怎么做门", {"按钮开门", "只做门板"}};
    req.courses = {"door", "bind"};
    QJsonObject valid{{"requestId",req.requestId},{"intent","suggest"},{"lessonId","bind"},
                      {"explanation","先学做门板。"},{"evidenceIds",QJsonArray{2}}};
    const auto encoded = [](const QJsonObject& o) { return chat(QString::fromUtf8(QJsonDocument(o).toJson())); };
    EXPECT_EQ(validateTutorReply(encoded(valid), req).course, "bind");
    for (const auto& text : QStringList{"<a href='test'>", "打开 C:/private/test", "http://localhost",
                                       "Ctrl+K", "点击 (120, 200)", "任务已完成", "cmd /c start", "{}", ""}) {
        auto rejected = valid;
        rejected["explanation"] = text;
        EXPECT_TRUE(validateTutorReply(encoded(rejected), req).explanation.isEmpty()) << text.toStdString();
    }
    auto rejected = valid;
    rejected["lessonId"] = "foreign";
    EXPECT_TRUE(validateTutorReply(encoded(rejected), req).explanation.isEmpty());
    rejected["lessonId"] = "door";
    EXPECT_TRUE(validateTutorReply(encoded(rejected), req).explanation.isEmpty());
    rejected = valid;
    rejected["evidenceIds"] = QJsonArray{2,2};
    EXPECT_TRUE(validateTutorReply(encoded(rejected), req).explanation.isEmpty());
    rejected = valid;
    rejected["command"] = "edit";
    EXPECT_TRUE(validateTutorReply(encoded(rejected), req).explanation.isEmpty());
    rejected = valid;
    rejected["intent"] = "clarify";
    rejected["lessonId"] = "";
    EXPECT_FALSE(validateTutorReply(encoded(rejected), req).explanation.isEmpty());
    FakeNetwork network;
    TutorModel model(nullptr, &network);
    int completed = 0;
    const auto fail = [&](const TutorReply& r) { EXPECT_TRUE(r.explanation.isEmpty()); ++completed; };
    model.send(req, fail);
    network.latest->offline();
    model.send(req, fail);
    network.latest->deliver(encoded(valid), 403);
    model.send(req, fail);
    auto outer = QJsonDocument::fromJson(encoded(valid)).object();
    auto choice = outer["choices"].toArray().first().toObject();
    auto message = choice["message"].toObject();
    message["refusal"] = "no";
    choice["message"] = message;
    outer["choices"] = QJsonArray{choice};
    network.latest->deliver(QJsonDocument(outer).toJson());
    req.question = "C:\\Users\\name\\secret";
    model.send(req, fail);
    req.question = "hello";
    req.port = 80;
    model.send(req, fail);
    EXPECT_EQ(network.posts, 3);
    EXPECT_EQ(completed, 5);
}

#endif

TEST(AssistantQuestions, PreviewExcludesDraftAndOtherTurnsAndCanBeDismissed) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"func_button\"\n\"target\" \"SECRET_MAP_VALUE\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    AssistantQuestions dialog(nullptr, [&] { return QuestionContext{&d, nullptr, d.entityIdAt(0)}; });
    dialog.show();
    dialog.setApiState(AssistantQuestions::ApiState::Enabled);
    dialog.findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    dialog.ask("SECRET_OTHER_QUESTION 这个实体是什么？");
    dialog.ask("target");
    auto* history = dialog.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history->toPlainText().contains("SECRET_MAP_VALUE"));
    QString preview;
    QTimer::singleShot(0, &dialog, [&] {
        auto* child = dialog.findChild<QDialog*>("tutorPreview");
        if (!child) return;
        preview = child->findChild<QPlainTextEdit*>("tutorPayload")->toPlainText();
#ifndef GAMS_LOCAL_TUTOR_MODEL
        EXPECT_FALSE(child->findChild<QPushButton*>("tutorApprove"));
        const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
        if (!out.isEmpty()) EXPECT_TRUE(child->grab().save(out + "/m5-preview.png"));
#endif
        child->reject();
    });
    dialog.findChild<QPushButton*>("explainQuestion")->click();
    EXPECT_TRUE(preview.contains("target"));
    EXPECT_FALSE(preview.contains("SECRET"));
    EXPECT_TRUE(history->toPlainText().contains("SECRET_MAP_VALUE"));
}

TEST(AssistantQuestions, LocalChoiceAndRephrasingKeepTheCourseUnderUserControl) {
    auto doc = MapDocument::parse("{\n\"classname\" \"func_door\"\n\"speed\" \"0\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    QuestionContext c{&draft, nullptr, draft.entityIdAt(0)};
    AssistantQuestions dialog(nullptr, [&] { return c; });
    int started = 0;
    dialog.startCourse = [&](LessonCourse course) {
        ++started;
        EXPECT_EQ(course, LessonCourse::Bind);
        c.course = int(course);
        c.lesson = "STEP";
        c.lessonHelp = "HINT";
        c.chatProgress = 1;
    };
    dialog.controlCourse = [](LessonControl) { FAIL() << "a question changed the course"; };
    dialog.resize(380, 640);
    dialog.show();
    auto* history = dialog.findChild<QTextBrowser*>("questionHistory");
    dialog.ask("speed");
    dialog.ask("换个说法");
    EXPECT_TRUE(history->toPlainText().section("换个说法", -1).contains("门的移动速度"));
    EXPECT_TRUE(history->toPlainText().section("换个说法", -1).contains("时间减半"));
    dialog.ask("帮我做个门");
    auto* choose = dialog.findChild<QPushButton*>("pickBind");
    ASSERT_TRUE(choose && choose->isVisible());
    EXPECT_EQ(started, 0);
    QApplication::processEvents();
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty()) EXPECT_TRUE(dialog.grab().save(out + "/m5-choose.png"));
    choose->click();
    EXPECT_EQ(started, 1);
    EXPECT_FALSE(choose->isVisible());
    dialog.ask("接下来怎么做");
    EXPECT_TRUE(history->toPlainText().section("接下来怎么做", -1).contains("STEP"));
    dialog.ask("说简单点");
    EXPECT_TRUE(history->toPlainText().section("说简单点", -1).contains("HINT"));
    EXPECT_EQ(c.chatProgress, 1);
    EXPECT_EQ(started, 1);
    EXPECT_EQ(doc.value().originalBytes(), draft.document().originalBytes());
}

TEST(AssistantQuestions, LocalizedExamplesResolveInAllFiveLanguages) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"light\"\n\"origin\" \"0 0 64\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    QuestionContext c{&draft, nullptr, draft.entityIdAt(0)};
    c.lesson = "STEP_OK";
    AssistantQuestions dialog(nullptr, [&] { return c; });
    int chosen = -1;
    dialog.startCourse = [&](LessonCourse course) {
        chosen = int(course);
        c.chatProgress = 1;
    };
    dialog.controlCourse = [&](LessonControl action) { c.paused = action == LessonControl::Pause; };
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language, dialog); });
    for (const auto* code : {"en", "ru", "ja", "ko", "zh-CN"}) {
        SCOPED_TRACE(code);
        switchUiLanguage(code, dialog);
        dialog.sync();
        EXPECT_EQ(answerQuestion(uiText("这个实体是什么？"), c).subject, "light");
        auto* sky = dialog.findChild<QAction*>("questionGuide_sky");
        ASSERT_TRUE(sky);
        sky->trigger();
        const auto guide = dialog.findChild<QTextBrowser*>("questionHistory")->toPlainText();
        EXPECT_TRUE(guide.contains("gold_texture_p8.htm")) << guide.toStdString();
        for (const auto& value : tutorials::catalog()["articles"].toArray()) {
            const auto article = value.toObject();
            const auto action = dialog.findChild<QAction*>("questionGuide_" + article["id"].toString());
            ASSERT_TRUE(action);
            EXPECT_EQ(action->text(), article["text"].toObject()[code].toArray().first().toString());
        }
        EXPECT_EQ(answerQuestion(uiText("解释选择"), c).subject, "light");
        c.compilerIssues = [] { return QStringList{"F9 · r0"}; };
        EXPECT_TRUE(answerQuestion(uiText("上一次编译报什么错？"), c).guidance.contains("Alt+F3"));
        EXPECT_TRUE(answerQuestion(uiText("检查所选"), c).source.contains("Inspector"));
        auto* overview = dialog.findChild<QAction*>("questionMapOverview");
        ASSERT_TRUE(overview);
        EXPECT_EQ(overview->text(), uiText("检查整张地图"));
        EXPECT_EQ(answerQuestion(overview->text(), c).topic, TutorialAnswer::Topic::Map);
        auto* chain = dialog.findChild<QAction*>("questionTriggerChain");
        ASSERT_TRUE(chain);
        EXPECT_EQ(chain->text(), uiText("分析触发链"));
        EXPECT_EQ(answerQuestion(chain->text(), c).topic, TutorialAnswer::Topic::Chain);
        EXPECT_EQ(answerQuestion(uiText("谁触发了它"), c).topic, TutorialAnswer::Topic::Inputs);
        EXPECT_EQ(answerQuestion(uiText("它会触发什么"), c).topic, TutorialAnswer::Topic::Outputs);
        auto* diagnose = dialog.findChild<QAction*>("questionDiagnose");
        ASSERT_TRUE(diagnose);
        EXPECT_EQ(diagnose->text(), uiText("排查故障"));
        EXPECT_EQ(answerQuestion(diagnose->text(), c).topic, TutorialAnswer::Topic::Faults);
        EXPECT_EQ(answerQuestion(uiText("排查整图故障"), c).topic, TutorialAnswer::Topic::MapFaults);
        auto* memory = dialog.findChild<QAction*>("questionMemory");
        ASSERT_TRUE(memory);
        EXPECT_EQ(memory->text(), uiText("学习记忆"));
        memory->trigger();
        EXPECT_TRUE(dialog.findChild<QTextBrowser*>("questionHistory")->toPlainText().contains(uiText("学习记忆未开启。")));
        EXPECT_EQ(dialog.findChild<QPushButton*>("memoryEnable")->text(), uiText("开启学习记忆"));
        for (auto [id, title] : {std::pair{"scopeEntity", "选中实体"}, {"scopeMap", "整张地图"}, {"scopeBuild", "上次编译"}}) {
            auto* option = dialog.findChild<QPushButton*>(id);
            ASSERT_TRUE(option);
            EXPECT_EQ(option->text(), uiText(title));
        }
        EXPECT_FALSE(answerQuestion(uiText("这个字段从哪里来？"), c).guidance.isEmpty());
        EXPECT_EQ(answerQuestion(uiText("门为什么打不开？"), c).subject, "func_door");
        EXPECT_EQ(answerQuestion(uiText("下一步怎么做？"), c).facts, c.lesson);
        EXPECT_TRUE(dialog.windowTitle().contains(uiText("地图助手")));
        for (int index = 0; index < lessonList().size(); ++index) {
            chosen = -1;
            dialog.findChild<QAction*>("questionCourse" + QString::number(index))->trigger();
            EXPECT_EQ(chosen, index);
        }
        c.readAdvice = [](bool detailed) { return detailed ? QStringLiteral("DETAIL_OK") : QString(); };
        auto* history = dialog.findChild<QTextBrowser*>("questionHistory");
        ASSERT_TRUE(history);
        for (const auto* name : {"questionDetailed", "questionBrief", "questionAuto"}) {
            auto* action = dialog.findChild<QAction*>(name);
            ASSERT_TRUE(action);
            action->trigger();
            EXPECT_EQ(history->toPlainText().contains("DETAIL_OK"), action->objectName() == "questionDetailed");
        }
        auto* pause = dialog.findChild<QPushButton*>("questionPause");
        pause->click();
        EXPECT_TRUE(c.paused);
        pause->click();
        EXPECT_FALSE(c.paused);
    }
}

TEST(AssistantQuestions, CoachCorrectsSoloDoorWithoutClearingAValidButton) {
    MapWorkspace host;
    host.resize(1440, 900);
    host.show();
    host.activateWindow();
    QApplication::processEvents();
    auto* otherClear = host.activeDocument()->findChild<QAction*>("clearMapSelection");
    ASSERT_TRUE(otherClear);
    const auto otherKey = otherClear->shortcut();
    host.activeDocument()->findChild<QAction*>("questionPractice")->trigger();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto* lesson = static_cast<DoorLesson*>(w->findChild<QDialog*>("doorLesson"));
    auto* map = editor->viewportLayout()->mapWindow();
    auto* top = map->findChild<QWidget*>("topView");
    auto* clear = w->findChild<QAction*>("clearMapSelection");
    ASSERT_TRUE(lesson && top && clear && studio && studio->activeDraft());
    map->showMaximized();
    QApplication::processEvents();
    editor->frame();
    auto& draft = *studio->activeDraft();
    const auto initial = draft.document().originalBytes();
    const auto door = top->rect().center();
    const auto scale = std::clamp(.82f * std::min(top->width()/352.f, top->height()/320.f), .01f, 2.f);
    const auto button = door + QPoint(qRound(-76*scale), qRound(2*scale));
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    top->setFocus();
    QTest::mouseClick(top, Qt::LeftButton, {}, door);
    EXPECT_EQ(lesson->highlightedEntity(top), draft.entityIdAt(1));
    EXPECT_TRUE(lesson->currentHint().contains("只选中了门板"));
    EXPECT_FALSE(lesson->currentHint().contains("先选了门"));
    EXPECT_TRUE(top->hasFocus());
    lesson->setPaused(true);
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    lesson->setPaused(false);
    QTest::mouseClick(top, Qt::LeftButton, {}, button);
    EXPECT_EQ(lesson->highlightedEntity(top), draft.entityIdAt(2));
    EXPECT_TRUE(lesson->helpText().contains("按住 Ctrl"));
    EXPECT_FALSE(lesson->helpText().contains("Ctrl+Q"));
    QTest::mouseClick(top, Qt::LeftButton, {}, door);
    EXPECT_EQ(editor->selectedEntity(), draft.entityIdAt(2));
    EXPECT_TRUE(lesson->currentHint().contains("只选中了门板")) << lesson->currentHint().toStdString();
    EXPECT_TRUE(lesson->currentHint().contains("已记住"));
    EXPECT_TRUE(lesson->currentHint().contains("Ctrl+K"));
    EXPECT_TRUE(lesson->helpText().contains("Ctrl+K"));
    EXPECT_EQ(lesson->completedSteps(), 3);
    EXPECT_TRUE(w->findChild<QAction*>("connectEntities")->isEnabled());
    EXPECT_EQ(lesson->highlightedEntity(top), draft.entityIdAt(1));
    QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, button);
    EXPECT_TRUE(lesson->currentHint().contains("先选了门"));
    clear->setShortcut(QKeySequence("Ctrl+Alt+Q"));
    QApplication::processEvents();
    EXPECT_TRUE(top->actions().contains(clear));
    EXPECT_TRUE(lesson->currentHint().contains("Ctrl+Alt+Q")) << lesson->currentHint().toStdString();
    EXPECT_EQ(otherClear->shortcut(), otherKey);
    EXPECT_FALSE(lesson->currentHint().contains("Ctrl+Q"));
    EXPECT_TRUE(lesson->helpText().contains("Ctrl+Alt+Q"));
    clear->trigger();
    QTest::mouseClick(top, Qt::LeftButton, {}, door);
    EXPECT_FALSE(lesson->currentHint().contains("已记住"));
    EXPECT_FALSE(lesson->currentHint().contains("Ctrl+K"));
    EXPECT_EQ(lesson->highlightedEntity(top), draft.entityIdAt(1));
    EXPECT_FALSE(lesson->currentHint().contains("多次先选"));
    QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, button);
    EXPECT_TRUE(lesson->currentHint().contains("多次先选了门 #")) << lesson->currentHint().toStdString();
    EXPECT_TRUE(lesson->currentHint().contains("Ctrl+Alt+Q"));
    EXPECT_TRUE(top->hasFocus());
    clear->trigger();
    QTest::mouseClick(top, Qt::LeftButton, {}, button);
    QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, door);
    EXPECT_EQ(lesson->completedSteps(), 3);
    EXPECT_TRUE(lesson->currentHint().contains("Ctrl+K"));
    EXPECT_FALSE(lesson->currentHint().contains("多次先选"));
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    EXPECT_EQ(draft.document().originalBytes(), initial);
    EXPECT_FALSE(draft.canUndo());
}

TEST(AssistantQuestions, IndirectRequestsRespectNegationAndCurrentLesson) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    QuestionContext c{&draft};
    c.lesson = "STEP";
    c.chatProgress = 1;
    c.lessonHelp = "HINT";
    AssistantQuestions dialog(nullptr, [&] { return c; });
    int started = 0;
    dialog.startCourse = [&](LessonCourse kind) {
        EXPECT_EQ(kind, LessonCourse::Block);
        ++started;
    };
    dialog.controlCourse = [](LessonControl) { FAIL() << "unexpected course action"; };
    for (const auto* q : {"教我做门，不要按钮", "教我做门板，不是方块", "别教我画方块",
                         "我不想做门，能教我吗", "教我取消方块跟练", "方块画错了，怎么撤销"}) {
        dialog.ask(q);
        EXPECT_EQ(started, 0) << q;
    }
    dialog.ask("画个盒子，能不能教教我？");
    EXPECT_EQ(started, 1);
    EXPECT_TRUE(answerQuestion("方才的编译有结果吗", c).buildAnswer);
    const auto next = answerQuestion("接着我该点哪儿？", c);
    EXPECT_EQ(next.facts, "STEP");
    EXPECT_EQ(next.guidance, "HINT");
    c.paused = true;
    EXPECT_TRUE(answerQuestion("接着我该点哪儿？", c).guidance.isEmpty());
    EXPECT_FALSE(answerQuestion("明天上海会下雨吗", c).search);
    EXPECT_TRUE(answerQuestion("地图里如何做下雨效果", c).search);
}

TEST(AssistantQuestions, SwitchingMapClearsQuestionsFromGuide) {
    MapWorkspace workspace;
    workspace.show();
    auto* first = workspace.activeDocument();
    ASSERT_TRUE(first);
    first->findChild<QAction*>("openEntityGuide")->trigger();
    first->findChild<QLineEdit*>("guideSearch")->setText("func_door");
    first->findChild<QPushButton*>("guideQuestions")->click();
    auto* dialog = first->findChild<QDockWidget*>("assistantQuestions");
    auto* history = first->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(dialog && history && dialog->isVisible());
    EXPECT_TRUE(history->toPlainText().contains("TWHL"));
    auto other = workspace.open([](Window&) { return Result<bool>(true); });
    ASSERT_TRUE(other);
    QApplication::processEvents();
    EXPECT_FALSE(dialog->isVisible());
    EXPECT_FALSE(history->toPlainText().contains("TWHL"));
}
} // namespace gams
