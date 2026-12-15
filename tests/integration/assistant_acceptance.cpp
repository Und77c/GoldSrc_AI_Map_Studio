#include "apps/desktop/assistant_questions.h"
#include <QTabBar>
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/viewport_layout.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QComboBox>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMdiSubWindow>
#include <QProgressBar>
#include <QScopeGuard>
#include <QSet>
#include <QTest>
#include <QTextBrowser>
#include <gtest/gtest.h>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#endif

namespace gams {
namespace {
struct PaintCount : QObject {
    int count{};
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() == QEvent::Paint) ++count;
        return false;
    }
};

void save(const QString& name, const QJsonObject& o) {
    const auto directory = qEnvironmentVariable("GAMS_ASSISTANT_QA");
    if (directory.isEmpty()) return;
    QFile f(directory + "/" + name + ".json");
    ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const auto data = QJsonDocument(o).toJson();
    ASSERT_EQ(f.write(data), data.size());
}

qint64 privateBytes() {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX usage{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage), sizeof usage))
        return qint64(usage.PrivateUsage);
#endif
    return -1;
}

TEST(AssistantAcceptance, SameDraftAndUndoWithOrWithoutCoach) {
    QList<QByteArray> bytes;
    QList<int> selections;
    for (const bool active : {false,true}) {
        MapWorkspace host;
        host.resize(1440,900);
        host.show();
        host.activateWindow();
        QApplication::processEvents();
        auto* original = host.activeDocument();
        original->findChild<QAction*>("questionPractice")->trigger();
        QApplication::processEvents();
        auto* w = host.activeDocument();
        ASSERT_NE(w, original);
        auto* editor = static_cast<MapEditor*>(w->centralWidget());
        auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
        auto* dock = w->findChild<QDockWidget*>("assistantQuestions");
        auto* progress = w->findChild<QProgressBar*>("questionProgress");
        auto* history = w->findChild<QTextBrowser*>("questionHistory");
        ASSERT_TRUE(history);
        auto* map = editor->viewportLayout()->mapWindow();
        auto* top = map->findChild<QWidget*>("topView");
        ASSERT_TRUE(studio && studio->activeDraft() && dock && progress && top);
        if (!active) dock->close();
        map->showMaximized();
        QApplication::processEvents();
        editor->frame();
        auto& d = *studio->activeDraft();
        const auto scale = std::clamp(.82f * std::min(top->width()/352.f,top->height()/320.f),.01f,2.f);
        auto button = top->rect().center() + QPoint(qRound(-76*scale),qRound(2*scale));
        const auto door = top->rect().center();
        const auto checkConnection = [&](bool linked) {
            const auto target = d.firstValue(d.entityIdAt(1), "target");
            const auto name = d.firstValue(d.entityIdAt(2), "targetname");
            EXPECT_EQ(d.firstValue(d.entityIdAt(1), "classname"), "func_button");
            EXPECT_EQ(d.firstValue(d.entityIdAt(2), "classname"), "func_door");
            EXPECT_EQ(!target.trimmed().isEmpty() && target == name, linked);
            if (linked) {
                int owners = 0;
                for (int row = 0; d.entityIdAt(row) >= 0; ++row)
                    if (d.firstValue(d.entityIdAt(row), "targetname") == name) ++owners;
                EXPECT_EQ(owners, 1);
            }
            if (active) {
                const auto message = history->toPlainText();
                EXPECT_EQ(message.contains("连接已确认"), linked) << message.toStdString();
                if (linked) EXPECT_TRUE(message.contains("门是否移动还需验证"));
            }
        };
        int n = 0;
        auto compare = [&] {
            if (!active) {
                bytes << d.document().originalBytes();
                selections << editor->selectedEntity();
            } else {
                EXPECT_EQ(d.document().originalBytes(), bytes.at(n));
                EXPECT_EQ(editor->selectedEntity(), selections.at(n));
            }
            ++n;
        };
        compare();
        top->setFocus();
        const auto originalBrushes = editor->brushScene().brushes;
        QTest::mouseClick(top, Qt::LeftButton, {}, door);
        QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, button);
        EXPECT_TRUE(originalBrushes.isSharedWith(editor->brushScene().brushes));
        ASSERT_FALSE(w->findChild<QAction*>("connectEntities")->isEnabled());
        checkConnection(false);
        compare();
        w->findChild<QAction*>("clearMapSelection")->trigger();
        QTest::mouseClick(top, Qt::LeftButton, {}, button);
        EXPECT_EQ(editor->selectedEntity(), d.entityIdAt(1));
        compare();
        QTest::mouseClick(top, Qt::LeftButton, Qt::ControlModifier, door);
        if (active) EXPECT_EQ(progress->value(),3);
        checkConnection(false);
        compare();
        QTest::keyClick(top, Qt::Key_K, Qt::ControlModifier);
        ASSERT_TRUE(d.canUndo());
        if (active) EXPECT_EQ(progress->value(),4);
        checkConnection(true);
        compare();
        EXPECT_NE(bytes.first(), bytes.last());
        editor->undo(false);
        EXPECT_FALSE(d.canUndo());
        EXPECT_TRUE(d.canRedo());
        EXPECT_EQ(d.document().originalBytes(), bytes.first());
        if (active) EXPECT_LT(progress->value(),4);
        checkConnection(false);
        compare();
        editor->undo(true);
        EXPECT_FALSE(d.canRedo());
        if (active) EXPECT_EQ(progress->value(),4);
        checkConnection(true);
        compare();
    }
}

void checkRouting(const QString& filename, const QString& report) {
    QFile cases(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/") + filename);
    ASSERT_TRUE(cases.open(QIODevice::ReadOnly));
    QFile sample(":/lessons/door-walk.map");
    ASSERT_TRUE(sample.open(QIODevice::ReadOnly));
    const auto doc = MapDocument::parse(sample.readAll());
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    QJsonArray misses;
    int total = 0;
    while (!cases.atEnd()) {
        const auto line = QString::fromUtf8(cases.readLine()).trimmed();
        if (line.isEmpty()) continue;
        const auto expected = line.section('\t',0,0), q = line.section('\t',1);
        QuestionContext c{&draft, nullptr, draft.entityIdAt(expected == "field" ? 2 : 1)};
        if (expected == "step") {
            c.lesson = "CURRENT_STEP";
            c.chatProgress = 1;
            c.course = int(LessonCourse::Door);
        }
        QString actual;
        AssistantQuestions dock(nullptr, [&] { return c; });
        dock.startCourse = [&](LessonCourse kind) { actual = lessonInfo(kind).id; };
        dock.controlCourse = [&](LessonControl) { actual = "control"; };
        dock.ask(q);
        auto* page = dock.findChild<QTextBrowser*>("questionHistory");
        if (actual.isEmpty()) {
            if (dock.findChild<QPushButton*>("pickDoor")->isVisibleTo(dock.widget())) actual = "choice";
            else {
                const auto a = answerQuestion(q,c);
                if (a.guidedSubject >= 0) actual = "link";
                else if (a.buildAnswer) actual = "build";
                else if (!a.field.isEmpty()) actual = "field";
                else if (a.source.startsWith("Inspector")) actual = "check";
                else if (a.facts == "CURRENT_STEP") actual = "step";
                else if (a.guidance.contains("没有找到可靠依据") && page->toPlainText().contains("没有找到可靠依据"))
                    actual = "unknown";
                else if (a.search) {
                    ASSERT_TRUE(QTest::qWaitFor([&] { return !page->toPlainText().contains("正在查找"); }, 10000));
                    actual = page->toPlainText().contains("没有找到可靠依据") ? "unknown" : "tutorial";
                } else actual = "other";
            }
        }
        ++total;
        if (actual != expected) misses.append(QJsonObject{{"n",total},{"expected",expected},{"actual",actual},{"q",q}});
        EXPECT_FALSE(page->toPlainText().contains("连接已确认"));
        EXPECT_EQ(draft.document().originalBytes(),doc.value().originalBytes());
    }
    ASSERT_EQ(total,60);
    save(report, {{"total",total},{"misses",misses}});
    std::cout << "Local routing " << total-misses.size() << "/" << total << std::endl;
    EXPECT_LE(misses.size(),6) << QJsonDocument(misses).toJson().toStdString();
}

TEST(AssistantAcceptance, LocalChineseRouting) {
    checkRouting("assistant_m6.tsv", "routing");
}

TEST(AssistantAcceptance, FreshChineseRouting) {
    checkRouting("assistant_m6_fresh.tsv", "fresh");
}

TEST(AssistantAcceptance, M7ChineseRouting) {
    checkRouting("assistant_m7.tsv", "m7");
}

TEST(AssistantAcceptance, M30DecliningAReportDoesNotReadIt) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    QuestionContext state{&draft};
    int reads = 0;
    state.compilerIssues = [&] { ++reads; return QStringList{"REPORT_30"}; };
    AssistantQuestions dock(nullptr, [&] { return state; });
    auto* history = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history);
    for (auto q : {"先别看上次编译结果", "不用检查刚才的 F9 日志了", "暂时不要查这次编译的报错",
                   "请别给我看上次的编译记录", "先不用看刚刚的编绎结果吧"}) {
        SCOPED_TRACE(q);
        dock.ask(q);
        EXPECT_EQ(reads, 0);
        EXPECT_TRUE(history->toPlainText().section("AI 助手", -1).contains("未执行检查"));
        EXPECT_FALSE(history->toPlainText().contains("REPORT_30"));
    }
    dock.ask("上次编译没通过吗？");
    EXPECT_EQ(reads, 1);
    EXPECT_TRUE(history->toPlainText().section("AI 助手", -1).contains("REPORT_30"));
    EXPECT_FALSE(draft.canUndo());
}

TEST(AssistantAcceptance, M30SignalDirectionAndCorrection) {
    MapDraft draft(MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "trigger_auto"
"target" "Middle_30"
}
{
"classname" "trigger_relay"
"targetname" "Middle_30"
"target" "End_30"
}
{
"classname" "func_door"
"targetname" "End_30"
}
)").value());
    QuestionContext state{&draft, nullptr, draft.entityIdAt(2)};
    AssistantQuestions dock(nullptr, [&] { return state; });
    auto* history = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history);
    const auto check = [&](const QString& q, bool incoming) {
        SCOPED_TRACE(q.toStdString());
        dock.ask(q);
        const auto reply = history->toPlainText().section("AI 助手", -1);
        EXPECT_EQ(reply.contains("上游 · 谁触发它"), incoming) << reply.toStdString();
        EXPECT_EQ(reply.contains("下游 · 它触发谁"), !incoming);
        EXPECT_TRUE(reply.contains(incoming ? "trigger_auto" : "func_door"));
    };
    check("它的信号从哪里来？", true);
    check("不是上游，是下游", false);
    check("那谁给它发信号呢", true);
    check("它把信号发给了谁", false);
    check("我说的不是下游，我想看上游", true);
    check("它的信号是从哪里来的呢？", true);
    check("帮我瞧瞧这个实体的信号从哪来的", true);
    EXPECT_FALSE(draft.canUndo());
}

// Score the visible reply or the dispatched lesson, never a second call to the router.
void checkPanelRouting(const QString& name) {
    QFile cases(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/assistant_") + name + ".tsv");
    ASSERT_TRUE(cases.open(QIODevice::ReadOnly));
    const auto doc = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "func_button"
"target" "Missing_30"
}
)");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    QJsonArray misses;
    QSet<QString> seen;
    int unexpectedReads = 0;
    while (!cases.atEnd()) {
        const auto row = QString::fromUtf8(cases.readLine()).trimmed();
        const auto expected = row.section('\t',0,0), q = row.section('\t',1);
        ASSERT_FALSE(q.isEmpty() || seen.contains(q));
        seen.insert(q);
        QuestionContext state{&draft, nullptr, draft.entityIdAt(1)};
        int reads = 0;
        state.compilerIssues = [&] { ++reads; return QStringList{"REPORT_MARKER"}; };
        if (expected == "step") {
            state.course = int(LessonCourse::Door);
            state.chatProgress = 1;
            state.lesson = "STEP_30";
        }
        AssistantQuestions dock(nullptr, [&] { return state; });
        QString actual;
        dock.startCourse = [&](LessonCourse kind) { actual = lessonInfo(kind).id; };
        dock.startGoal = [&](MappingGoal) { FAIL() << q.toStdString(); };
        dock.controlCourse = [&](LessonControl) { FAIL() << q.toStdString(); };
        auto* history = dock.findChild<QTextBrowser*>("questionHistory");
        ASSERT_TRUE(history);
        if (state.chatProgress >= 0) {
            dock.ask("下一步");
            state.chatProgress = 2;
            state.lesson = "NEW_STEP_30";
        }
        dock.ask(q);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !history->toPlainText().contains("正在查找本机教程"); }, 10000));
        const auto reply = history->toPlainText().section("AI 助手", -1);
        const bool in = reply.contains("上游 · 谁触发它"), out = reply.contains("下游 · 它触发谁");
        if (actual.isEmpty()) {
            if (in || out) actual = in && out ? "chain" : in ? "inputs" : "outputs";
            else if (reply.contains("想先做一扇滑动门")) actual = "choice";
            else if (reply.contains("你想检查哪一项")) actual = "scope";
            else if (reply.contains("排查整图故障")) actual = "mapFaults";
            else if (reply.contains("优先检查")) actual = "faults";
            else if (reply.contains("实体 2 · 固体 0 · 面 0")) actual = "overview";
            else if (reply.contains("F9 · 编译诊断")) actual = "build";
            else if (reply.contains("未执行检查")) actual = "decline";
            else if (reply.contains("NEW_STEP_30")) actual = "step";
            else if (reply.contains("没有找到可靠依据")) actual = "unknown";
        }
        if (actual != expected) misses.append(QJsonObject{{"q",q},{"expected",expected},
                                                         {"actual",actual},{"reply",reply.left(200)}});
        if (expected != "build") unexpectedReads += reads;
        EXPECT_EQ(reads, expected == "build" ? 1 : 0) << q.toStdString();
        EXPECT_EQ(reply.contains("REPORT_MARKER"), expected == "build") << q.toStdString();
        EXPECT_FALSE(reply.contains("连接已确认")) << q.toStdString();
        EXPECT_EQ(draft.document().originalBytes(), doc.value().originalBytes());
        EXPECT_FALSE(draft.canUndo());
    }
    ASSERT_EQ(seen.size(), 60);
    save(name, {{"total",int(seen.size())},{"misses",misses},{"unexpectedReads",unexpectedReads}});
    testing::Test::RecordProperty(name.section('_',0,0).toStdString() + "_correct", int(seen.size()-misses.size()));
    EXPECT_LE(misses.size(), 6) << QJsonDocument(misses).toJson().toStdString();
    EXPECT_TRUE(misses.isEmpty()) << QJsonDocument(misses).toJson().toStdString();
}

TEST(AssistantAcceptance, M30LightPlacementAndScopeBoundaries) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    QuestionContext state{&draft};
    AssistantQuestions dock(nullptr, [&] { return state; });
    QList<LessonCourse> courses;
    dock.startCourse = [&](LessonCourse kind) { courses.append(kind); };
    dock.controlCourse = [](LessonControl) { FAIL(); };
    auto* history = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history);
    for (auto q : {"请带我在走廊里放盏灯", "教我在天花板下装一盏灯", "我想学给走廊装个点光源"}) {
        courses.clear();
        dock.ask(q);
        EXPECT_EQ(courses, QList<LessonCourse>{LessonCourse::Light}) << q;
    }
    courses.clear();
    for (auto q : {"带我建一条走廊再加灯", "教我给走廊加两盏灯", "带我装个闪烁的灯",
                   "不要教我在走廊里加灯", "教我安装灯光开关", "给走廊加灯要注意什么？"}) {
        dock.ask(q);
        EXPECT_TRUE(courses.isEmpty()) << q;
    }
    for (auto q : {"帮我瞧瞧吧", "能不能帮我瞧一下？", "麻烦你看看好吗"}) {
        dock.ask(q);
        EXPECT_TRUE(history->toPlainText().section("AI 助手",-1).contains("你想检查哪一项")) << q;
    }
    EXPECT_FALSE(draft.canUndo());
}

TEST(AssistantAcceptance, M30ChineseRouting) {
    checkPanelRouting("m30");
}

TEST(AssistantAcceptance, M30FreshChineseRouting) {
    checkPanelRouting("m30_fresh");
}

TEST(AssistantAcceptance, M31ChineseRouting) {
    checkPanelRouting("m31");
}

TEST(AssistantAcceptance, M31FreshChineseRouting) {
    checkPanelRouting("m31_fresh");
}

TEST(AssistantAcceptance, M31CorrectionsRequireAnUnambiguousRequest) {
    const auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n"
                                        "{\n\"classname\" \"trigger_auto\"\n\"target\" \"lost_31\"\n}\n"
                                        "{\n\"classname\" \"trigger_relay\"\n\"target\" \"other_31\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    QuestionContext state{&draft, nullptr, draft.entityIdAt(1)};
    int reads = 0;
    state.compilerIssues = [&] { ++reads; return QStringList{"REPORT_31"}; };
    AssistantQuestions dock(nullptr, [&] { return state; });
    dock.startCourse = [](LessonCourse) { FAIL(); };
    dock.startGoal = [](MappingGoal) { FAIL(); };
    dock.controlCourse = [](LessonControl) { FAIL(); };
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    const auto ask = [&](const QString& q) {
        dock.ask(q);
        return page->toPlainText().section("AI 助手", -1);
    };
    EXPECT_TRUE(ask("上次编译没成功吗").contains("REPORT_31"));
    EXPECT_TRUE(ask("上次编译先不用看了").contains("未执行检查"));
    EXPECT_FALSE(ask("再查一次").contains("REPORT_31"));
    for (auto q : {"别看上次编译，只看上次编译结果", "别查上游，查上下游",
                   "不用看上次编译，查那个", "别查全图，查选中的，再看上次编译"}) {
        SCOPED_TRACE(q);
        EXPECT_TRUE(ask(q).contains("你想检查哪一项"));
    }
    EXPECT_TRUE(ask("选中的").contains("lost_31"));
    EXPECT_TRUE(ask("只看上游，不要看上游").contains("你想检查哪一项"));
    EXPECT_TRUE(ask("就查下游吧").contains("lost_31"));
    state.selected = draft.entityIdAt(2);
    EXPECT_TRUE(ask("别看上次编译，只看它的下游").contains("你指的是刚才的对象"));
    EXPECT_TRUE(ask("看刚才的").contains("lost_31"));
    EXPECT_TRUE(ask("别查全图只查选中实体").contains("other_31"));
    state.multiple = true;
    EXPECT_TRUE(ask("别查全图，只看选中的").contains("请单选"));
    state.paused = true;
    EXPECT_TRUE(ask("别查整图，查上次编译").contains("已暂停"));
    state.paused = false;
    state.walking = true;
    EXPECT_TRUE(ask("别查整图，查上次编译").contains("退出漫游"));
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(state.selected, draft.entityIdAt(2));
    EXPECT_EQ(draft.document().originalBytes(), doc.value().originalBytes());
    EXPECT_FALSE(draft.canUndo());
}

TEST(AssistantAcceptance, M31ReportRefusalSurvivesRechecksAndNumberedQuestions) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n"
                                  "{\n\"classname\" \"trigger_auto\"\n\"target\" \"missing_31\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    QuestionContext state{&draft, nullptr, draft.entityIdAt(1)};
    BuildEvidence record;
    BuildRequest request;
    request.draft = BuildMapRevision::capture(draft);
    Report report;
    report.items << Finding{"compiler.leak","ERROR","REPORT_31","build.log:31",{}};
    record.begin(request);
    record.finish("trial","failed",report);
    state.buildEvidence = &record;
    AssistantQuestions dock(nullptr, [&] { return state; });
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    const auto ask = [&](const QString& q) {
        dock.ask(q);
        return page->toPlainText().section("AI 助手", -1);
    };
    EXPECT_TRUE(ask("排查整图故障").contains("REPORT_31"));
    EXPECT_TRUE(ask("先别看编译日志，查一下那个").contains("你想检查哪一项"));
    const auto clarified = ask("就查整张地图吧");
    EXPECT_TRUE(clarified.contains("missing_31"));
    EXPECT_FALSE(clarified.contains("REPORT_31"));
    for (auto q : {"先别看上次编译，只查全图", "第一条呢", "再查一次", "第1项怎么修",
                   "查整图，不用看上次的 F9 结果", "复查刚才的问题"}) {
        SCOPED_TRACE(q);
        const auto reply = ask(q);
        EXPECT_TRUE(reply.contains("missing_31")) << reply.toStdString();
        EXPECT_FALSE(reply.contains("REPORT_31"));
    }
    EXPECT_TRUE(ask("排查整图故障").contains("REPORT_31"));
    EXPECT_EQ(draft.document().originalBytes(), doc.value().originalBytes());
    EXPECT_FALSE(draft.canUndo());
}

TEST(AssistantAcceptance, M12ChineseRouting) {
    QFile cases(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/assistant_m12.tsv"));
    ASSERT_TRUE(cases.open(QIODevice::ReadOnly));
    const auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    QJsonArray misses;
    QSet<QString> seen;
    while (!cases.atEnd()) {
        const auto row = QString::fromUtf8(cases.readLine()).trimmed();
        const auto expected = row.section('\t',0,0), q = row.section('\t',1);
        ASSERT_FALSE(q.isEmpty() || seen.contains(q));
        seen.insert(q);
        QuestionContext c{&draft};
        c.lesson = "CURRENT_STEP";
        c.course = int(LessonCourse::FirstMap);
        c.chatProgress = 2;
        c.compilerIssues = [] { return QStringList{"BUILD_EVIDENCE"}; };
        QString actual;
        AssistantQuestions dock(nullptr, [&] { return c; });
        dock.startCourse = [&](LessonCourse kind) { actual = lessonInfo(kind).id; };
        dock.controlCourse = [&](LessonControl action) {
            actual = action == LessonControl::NextIssue ? "forward" :
                     action == LessonControl::PreviousIssue ? "back" :
                     action == LessonControl::HideHint ? "hide" :
                     action == LessonControl::Hint ? "show" : "unexpected";
        };
        dock.ask(q);
        const auto page = dock.findChild<QTextBrowser*>("questionHistory")->toPlainText();
        if (actual.isEmpty()) {
            if (expected == "negative") actual = "negative"; // No command must be executed.
            else if (page.contains("BUILD_EVIDENCE")) actual = "build";
            else if (page.contains("CURRENT_STEP") && !page.contains("正在查找")) actual = "step";
        }
        const auto target = expected == "correction" || expected == "progress" ? QString("step") : expected;
        if (target != actual) misses.append(QJsonObject{{"expected",target},{"actual",actual},{"q",q}});
        EXPECT_EQ(draft.document().originalBytes(), doc.value().originalBytes());
        EXPECT_FALSE(draft.canUndo());
    }
    ASSERT_GE(seen.size(), 120);
    save("m12", {{"total",int(seen.size())},{"misses",misses}});
    EXPECT_TRUE(misses.isEmpty()) << QJsonDocument(misses).toJson().toStdString();
}

TEST(AssistantAcceptance, CardPaintAndMemory) {
    if (qEnvironmentVariableIsEmpty("GAMS_ASSISTANT_QA")) GTEST_SKIP() << "Opt-in native UI timing";
    Window w;
    w.resize(1440,900);
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* tool = w.findChild<QComboBox*>("editorTool");
    auto* page = w.findChild<QTextBrowser*>("questionHistory");
    auto* progress = w.findChild<QProgressBar*>("questionProgress");
    auto* dock = static_cast<AssistantQuestions*>(w.findChild<QDockWidget*>("assistantQuestions"));
    ASSERT_TRUE(editor && tool && page && progress && dock && page->isVisible());
    PaintCount painted;
    page->viewport()->installEventFilter(&painted);
    QJsonObject result;
    for (auto kind : {LessonCourse::Block, LessonCourse::Bind, LessonCourse::Door}) {
        tool->setCurrentIndex(0);
        w.findChild<QAction*>("questionCourse" + QString::number(int(kind)))->trigger();
        QApplication::processEvents();
        ASSERT_TRUE(progress->isVisible());
        QJsonArray times;
        for (int i = 0; i < 110; ++i) {
            const auto before = page->toPlainText();
            painted.count = 0;
            QElapsedTimer timer;
            timer.start();
            tool->setCurrentIndex(1 - i % 2);
            QCoreApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
            if (!painted.count) QApplication::processEvents();
            auto ns = timer.nsecsElapsed();
            ASSERT_GT(painted.count,0) << i << " " << int(kind);
            ASSERT_NE(page->toPlainText(),before) << int(kind) << " " << before.toStdString();
            EXPECT_LT(progress->value(),4);
            if (i>=10) times.append(ns);
            QApplication::processEvents();
        }
        result.insert(lessonInfo(kind).id,times);
        w.findChild<QPushButton*>("questionEnd")->click();
    }
    dock->setApiState(AssistantQuestions::ApiState::Enabled);
    dock->findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    QJsonArray usage;
    for (int i = 0; i < 11; ++i) {
        for (int j = 0; j < 100; ++j) {
            dock->ask((j%2) ? "target 是什么意思" : "func_door 怎么用");
            QApplication::processEvents();
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        usage.append(privateBytes());
        EXPECT_EQ(page->toPlainText().count("AI 助手"),8);
    }
    result.insert("privateBytes",usage);
    save("feedback", result);
}

TEST(AssistantAcceptance, CoachTurnTiming) {
    if (qEnvironmentVariableIsEmpty("GAMS_ASSISTANT_QA")) GTEST_SKIP() << "Opt-in panel timing";
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    const auto before = draft.revision();
    QuestionContext state{&draft};
    state.course = int(LessonCourse::Door);
    state.chatProgress = 1;
    state.progressMaximum = 4;
    state.lesson = "按钮控制滑动门\n单击要当按钮的小方块。\nfunc_button";
    AssistantQuestions dock(nullptr,[&] { return state; });
    dock.startCourse = [](LessonCourse) { FAIL() << "unexpected course switch"; };
    dock.controlCourse = [](LessonControl) { FAIL() << "unexpected lesson command"; };
    dock.resize(360,720);
    dock.show();
    auto* page = dock.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    dock.sync();
    QApplication::processEvents();
    QJsonArray rounds;
    for (int r=0; r<3; ++r) {
        QJsonObject result;
        for (auto kind : {"selection","repeat","different"}) {
            dock.sync(true);
            const bool pick = QByteArrayView(kind) == "selection";
            const bool repeat = QByteArrayView(kind) == "repeat";
            QJsonArray samples;
            int changes = 0;
            const auto connection = QObject::connect(page->document(), &QTextDocument::contentsChanged,
                                                      page,[&] { ++changes; });
            for (int i=-10; i<100; ++i) {
                if (!i) changes = 0;
                const auto prompt = repeat || i%2 ? QStringLiteral("练习总结") : QStringLiteral("推荐下一课");
                state.selected = pick && i%2 ? 0 : -1;
                state.lesson = pick && i%2 ? "按钮控制滑动门\n在「固体实体类」中选择 func_button。\n按 F6 显示。"
                                          : "按钮控制滑动门\n单击要当按钮的小方块。\nfunc_button";
                QElapsedTimer timer;
                timer.start();
                if (pick) dock.sync();
                else dock.ask(prompt);
                const auto ns = timer.nsecsElapsed();
                if (i >= 0) samples.append(ns);
                QApplication::processEvents();
                ASSERT_TRUE(page->toPlainText().contains(pick ? state.lesson : prompt));
            }
            QObject::disconnect(connection);
            result.insert(kind,samples);
            result.insert(QString(kind)+"Changes",changes);
        }
        rounds.append(result);
    }
    EXPECT_EQ(draft.revision(),before);
    EXPECT_FALSE(draft.canUndo());
    save("coach-turns",{{"rounds",rounds}});
}

TEST(AssistantAcceptance, M30BadgeOnlyPicksLeaveLessonPaintingEnabled) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    QuestionContext state{&draft};
    state.course = int(LessonCourse::Block);
    state.chatProgress = 0;
    state.lesson = "方块\n切换工具";
    QMainWindow host;
    AssistantQuestions dock(&host, [&] { return state; });
    host.addDockWidget(Qt::RightDockWidgetArea, &dock);
    host.show();
    dock.setFloating(true);
    dock.resize(360, 650);
    dock.show();
    host.activateWindow();
    host.setFocus();
    auto* history = dock.findChild<QTextBrowser*>("questionHistory");
    auto* badge = dock.findChild<QLabel*>("questionContext");
    ASSERT_TRUE(history && badge && dock.isFloating());
    QTest::qWait(120);
    PaintCount paints;
    history->viewport()->installEventFilter(&paints);
    int blocked = 0;
    for (int burst = 0; burst < 10; ++burst) {
        for (int pick = 0; pick < 10; ++pick) {
            state.selected = pick % 2 ? -1 : draft.entityIdAt(0);
            dock.sync();
            if (!history->viewport()->updatesEnabled()) ++blocked;
            EXPECT_TRUE(badge->text().contains(pick % 2 ? "未选择" : "worldspawn"));
        }
        QTest::qWait(90);
        EXPECT_TRUE(badge->updatesEnabled());
        EXPECT_TRUE(history->toPlainText().contains(state.lesson));
    }
    RecordProperty("lesson_paints", paints.count);
    EXPECT_EQ(blocked, 0);
    // A later pick in the same burst can still change the instruction.
    state.selected = draft.entityIdAt(0);
    dock.sync();
    state.selected = -1;
    state.lesson = "方块\n新提示";
    dock.sync();
    EXPECT_TRUE(history->toPlainText().contains(state.lesson));
    ASSERT_TRUE(QTest::qWaitFor([&] { return history->viewport()->updatesEnabled() && badge->updatesEnabled(); }));
}

TEST(AssistantAcceptance, VulkanComparison) {
    if (qEnvironmentVariableIsEmpty("GAMS_ASSISTANT_QA")) GTEST_SKIP() << "Opt-in native UI timing";
    const auto grid = qEnvironmentVariable("GAMS_SYNTHETIC_VIEW_BENCHMARK");
    if (grid.isEmpty()) GTEST_SKIP() << "Generate tests/fixtures/viewport_grid.py first";
    QFile file(grid);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    ASSERT_EQ(QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256).toHex(),
              "7ecb9912d23fdb545f95ad9834c8875e9b929f8d63be220437d2fc62e59e82cc");
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/render/animateTextures",false);
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/powerSaving",false);
    Window w;
    w.resize(1440,900);
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* dock = w.findChild<QDockWidget*>("assistantQuestions");
    auto* view = w.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(studio && editor && dock && view);
    QString device;
    editor->reportWalkRenderer = [&](const QString& name) { device = name; };
    const auto cleanup = qScopeGuard([&] { editor->reportWalkRenderer = {}; });
    w.show();
    ASSERT_TRUE(studio->openMap(grid));
    dock->setFloating(true);
    dock->move(w.mapToGlobal(QPoint(w.width()-360,80)));
    view->setFixedSize(480,270);
    editor->frame();
    QTest::qWait(500);
    ASSERT_TRUE(device.contains("Vulkan")) << device.toStdString();
    ASSERT_TRUE(view->isVisible());
    PaintCount counter;
    view->installEventFilter(&counter);
    auto draw = [&] { view->repaint(); QApplication::processEvents(); };
    auto click = [&](int i) {
        QTest::mouseClick(view,Qt::LeftButton,Qt::NoModifier,
                          i%2 ? QPoint(view->width()/8, view->height()/2) : view->rect().center(),0);
    };
    QJsonArray rounds;
    QList<int> expected;
    QImage reference;
    QJsonObject snapshots;
    auto snapshot = [&] {
        QJsonObject images;
        for (auto name : {"cameraView","topView","frontView","sideView"}) {
            auto* pane = w.findChild<QWidget*>(name);
            if (!pane || !pane->isVisible()) continue;
            const auto frame = pane->grab().toImage().convertToFormat(QImage::Format_ARGB32);
            const auto pixels = QByteArrayView(reinterpret_cast<const char*>(frame.constBits()),frame.sizeInBytes());
            images.insert(name,QString::fromLatin1(QCryptographicHash::hash(pixels,QCryptographicHash::Sha256).toHex()));
        }
        return images;
    };
    const auto& draft = *studio->activeDraft();
    const auto before = draft.document().originalBytes();
    for (int round=0;round<6;++round) {
        const bool active = round%2;
        if (active) {
            editor->showQuestions();
            w.findChild<QAction*>("questionCourse0")->trigger();
        } else dock->close();
        QApplication::processEvents();
        ASSERT_EQ(active,dock->isVisible());
        ASSERT_EQ(active,w.findChild<QProgressBar*>("questionProgress")->isVisible());
        w.activateWindow();
        view->setFocus();
        w.findChild<QAction*>("clearMapSelection")->trigger();
        for (int i=0;i<50;++i) draw();
        const auto frame = view->grab().toImage();
        ASSERT_EQ(view->size(), QSize(480,270));
        if (!round) reference = frame;
        ASSERT_EQ(frame,reference);
        QJsonArray intervals, clicks, withView;
        QList<int> ids;
        QElapsedTimer timer;
        counter.count = 0;
        timer.start();
        qint64 last = 0;
        for (int i=0;i<1000;++i) {
            draw();
            const auto now = timer.nsecsElapsed();
            intervals.append(now-last);
            last = now;
        }
        ASSERT_GE(counter.count,1000);
        ASSERT_TRUE(device.contains("Vulkan"));
        const auto held = editor->brushScene().brushes;
        for (int i=-10;i<100;++i) {
            timer.start();
            click(i);
            const auto ns=timer.nsecsElapsed();
            if (i>=0) {
                clicks.append(ns);
                ids << editor->selectedEntity();
            }
            draw();
            if (i>=0) withView.append(timer.nsecsElapsed());
            if (active) {
                auto* badge = w.findChild<QLabel*>("questionContext");
                ASSERT_TRUE(badge);
                EXPECT_TRUE(badge->text().contains(editor->selectedEntity() < 0
                    ? uiText("未选择") : "#" + QString::number(editor->selectedEntity()))) << badge->text().toStdString();
            }
        }
        ASSERT_NE(ids.at(0),ids.at(1));
        EXPECT_TRUE(held.isSharedWith(editor->brushScene().brushes));
        if (!round) expected = ids;
        EXPECT_EQ(expected,ids);
        for (int i=2;i<ids.size();++i) EXPECT_EQ(ids[i],ids[i%2]);
        EXPECT_EQ(draft.document().originalBytes(),before);
        EXPECT_FALSE(draft.canUndo());
        rounds.append(QJsonObject{{"active",active},{"frames",intervals},{"picks",clicks},{"withView",withView},
            {"selected",QJsonArray{ids[0],ids[1]}},{"privateBytes",privateBytes()}});
        std::cout << "Vulkan round " << round+1 << " " << device.toStdString() << std::endl;
    }
    // Capture both states only after all timed rounds, preserving the pick sequence.
    for (const bool active : {true,false}) {
        if (!active) dock->close();
        draw();
        const auto empty = snapshot();
        click(0);
        draw();
        const auto selected = snapshot();
        EXPECT_NE(selected.value("cameraView"), empty.value("cameraView"));
        const QJsonObject pair{{"empty",empty},{"selected",selected}};
        if (active) snapshots = pair;
        else EXPECT_EQ(pair, snapshots);
        click(1);
        draw();
    }
    EXPECT_EQ(draft.document().originalBytes(),before);
    EXPECT_FALSE(draft.canUndo());
    const auto pixels = QByteArrayView(reinterpret_cast<const char*>(reference.constBits()),reference.sizeInBytes());
    save("vulkan",{{"device",device},{"rounds",rounds},{"views",snapshots},{"image",QString::fromLatin1(
        QCryptographicHash::hash(pixels,QCryptographicHash::Sha256).toHex())}});
}
} // namespace
} // namespace gams
