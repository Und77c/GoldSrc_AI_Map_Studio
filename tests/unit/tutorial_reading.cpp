#include "services/tutorials/reading.h"
#include "services/tutorials/troubleshooting.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QJsonDocument>
#include <algorithm>
#include <gtest/gtest.h>

namespace {
using namespace gams;
TEST(TutorialReading, LocalizedStepsKeepLiteralErrorsAndFieldNames) {
    QFile file(":/tutorials/catalog.json");
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto articles = QJsonDocument::fromJson(file.readAll()).object().value("articles").toArray();
    const QMap<QString, QStringList> required{
        {"errors", {"LEAK in hull", "Mixed face contents"}},
        {"mask", {"{FENCE", "func_wall", "renderamt", "255"}},
        {"toggle", {"WAD", "+0panel", "+Apanel"}},
        {"sequence", {"multi_manager", "target"}}
    };
    for (auto it = required.cbegin(); it != required.cend(); ++it) {
        SCOPED_TRACE(it.key().toStdString());
        const auto article = std::find_if(articles.cbegin(), articles.cend(), [&](const QJsonValue& row) {
            return row.toObject().value("id").toString() == it.key();
        });
        ASSERT_NE(article, articles.cend());
        const auto text = (*article).toObject().value("text").toObject();
        for (const auto* language : {"zh-CN", "en", "ja", "ko", "ru"}) {
            SCOPED_TRACE(language);
            const auto steps = text.value(language).toArray();
            ASSERT_EQ(steps.size(), 4);
            QString body;
            for (int i = 1; i < steps.size(); ++i) body += steps.at(i).toString() + ' ';
            for (const auto& term : it.value())
                EXPECT_TRUE(body.contains(term)) << term.toStdString();
        }
    }
}

TEST(TutorialReading, ClassifiesOnlyRecognizedRulesOrCompilerHeadings) {
    using namespace tutorials;
    EXPECT_EQ(findingProblem("compiler.leak", "Mixed face contents"), Problem::Leak);
    EXPECT_EQ(findingProblem("map.possible_leak", "ERROR: LEAK in hull 0"), Problem::PossibleLeak);
    EXPECT_EQ(findingProblem("compiler.output", "HLCSG: Error: Entity 0, Brush 12: mixed face contents Texture ROCK_X1 and SKY"), Problem::Mixed);
    EXPECT_EQ(findingProblem("compiler.output", "Warning: === LEAK in hull 1 ==="), Problem::Leak);
    EXPECT_EQ(findingProblem("compiler.output", "Error: Entity 10, Brush 0, Side 4: plane with no normal"), Problem::Degenerate);
    EXPECT_EQ(findingProblem("compiler.output", "Error: MAX_MAP_PLANES"), Problem::Planes);
    EXPECT_EQ(findingProblem("compiler.output", "Warning: file named MAX_MAP_PLANES"), Problem::Unknown);
    EXPECT_EQ(findingProblem("compiler.output", "ERROR: MAX_MAP_PLANES_EXTRA"), Problem::Unknown);
    EXPECT_EQ(findingProblem("unknown", "ERROR: Bad Surface Extents"), Problem::Unknown);
    EXPECT_EQ(findingProblem("map.teleport_blocked", ""), Problem::Blocked);
    EXPECT_EQ(findingProblem("map.teleport_target", ""), Problem::Target);
    EXPECT_EQ(findingProblem("map.opposite_plane", ""), Problem::Coplanar);
}

TEST(TutorialReading, SpecificQuestionsHaveBoundaries) {
    using namespace tutorials;
    EXPECT_EQ(questionProblem("疑似漏图怎么确认"), Problem::PossibleLeak);
    EXPECT_EQ(questionProblem("无效贴图轴怎么修"), Problem::Axes);
    EXPECT_EQ(questionProblem("MAX_MAP_CLIPNODES2"), Problem::Unknown);
    EXPECT_EQ(questionProblem("网上说内存泄漏"), Problem::Unknown);
    EXPECT_TRUE(guideForQuestion("give me a hint please").isEmpty());
    EXPECT_TRUE(guideForQuestion("为什么按钮打不开门").isEmpty());
    EXPECT_TRUE(guideForQuestion("something_hinted").isEmpty());
    EXPECT_EQ(guideForQuestion("HINT 和 SKIP 怎么用"), "hint");
    EXPECT_EQ(guideForQuestion("按钮延迟触发"), "sequence");
    EXPECT_EQ(guideForQuestion("双开关怎么做"), "interlock");
}

TEST(TutorialReading, CompoundDesignReadsBothSitesAndRetainsSpecificEvidence) {
    const auto found = tutorials::study("创建一张有按钮门和铁丝网的地图", "zh-CN");
    QSet<QString> ids;
    for (const auto& r : found) {
        ids.insert(r.id);
        EXPECT_EQ(r.digest.size(), 64);
        EXPECT_GT(r.paragraph, 0);
        EXPECT_FALSE(r.steps.isEmpty());
        EXPECT_FALSE(r.passage.isEmpty());
        EXPECT_LE(r.passage.size(), 1000);
        if (qEnvironmentVariableIsSet("GAMS_EXPECT_PRIMARY_READING")) EXPECT_TRUE(r.fromLocalArticle);
    }
    EXPECT_TRUE(ids.contains("mask"));
    EXPECT_TRUE(ids.contains("door"));
    EXPECT_LE(found.size(), 3);
    EXPECT_TRUE(tutorials::study("unrelated_question_xyz", "zh-CN").isEmpty());
}

TEST(TutorialReading, QuantitiesAloneAreNotMappingTopics) {
    EXPECT_TRUE(tutorials::study("介绍三种家常菜", "zh-CN").isEmpty());
    EXPECT_TRUE(tutorials::study("推荐几种水果", "zh-CN").isEmpty());
    const auto results = tutorials::study("介绍三种按钮门的做法", "zh-CN");
    EXPECT_TRUE(std::any_of(results.cbegin(), results.cend(), [](const auto& r) { return r.id == "door"; }));
}

TEST(TutorialReading, EverydayPlansDoNotRecommendMappingTutorials) {
    for (auto q : {"帮我规划一次海岛旅行", "规划一下明天的旅游行程", "下周的菜单怎么安排", "安排一下晚餐菜单"}) {
        EXPECT_TRUE(tutorials::study(q, "zh-CN").isEmpty()) << q;
        EXPECT_TRUE(tutorials::study(q, "zh-CN", "func_button").isEmpty()) << q;
    }
    for (auto q : {"规划一张海岛旅行主题地图", "模组菜单美术怎么制作", "游戏主菜单怎么改"})
        EXPECT_FALSE(tutorials::study(q, "zh-CN").isEmpty()) << q;
}

TEST(TutorialReading, EmptyMapPlanBeginsWithLayoutAndIncludesCompileVerification) {
    const auto out = tutorials::study("创建一张地图", "zh-CN");
    ASSERT_GE(out.size(), 2);
    EXPECT_EQ(out.first().sourceTitle, "In the Beginning");
    EXPECT_TRUE(std::any_of(out.cbegin(),out.cend(),[](const auto& r){return r.id == "compile";}));
    auto query = tutorials::study("螺旋楼梯怎么做", "ru");
    ASSERT_FALSE(query.isEmpty());
    EXPECT_TRUE(query.first().steps.join(' ').contains("ступен"));
}

TEST(TutorialReading, AdditionalSourcesSupportSpecificQuestionsAndRespectGameScope) {
    const QList<QPair<QString,QString>> cases{
        {"用白盒设计两层仓库", "blockout"}, {"如何观察玩家试玩测试", "playtest"},
        {"ZHLT 编译报错 Mixed face contents", "errors"}, {"大厅掉帧怎么用 r_speeds 检查", "rspeeds"},
        {"点实体和固体实体有什么区别", "entities"}, {"Sven Co-op 制图目录", "svindex"},
        {"Sven Co-op 的触发链如何区分 activator 和 caller", "svtrigger"},
        {"Sven Co-op 怪物导航 info_node_air", "svnodes"}, {"Sven Co-op 旋转门轴", "svdoors"},
        {"Sven Co-op 生存模式 point_checkpoint", "svsurvive"}
    };
    for (const auto& [question, id] : cases) {
        SCOPED_TRACE(question.toStdString());
        const auto readings = tutorials::study(question, "zh-CN");
        const auto match = std::find_if(readings.cbegin(), readings.cend(), [&](const auto& r) { return r.id == id; });
        ASSERT_NE(match, readings.cend());
        EXPECT_EQ(match->steps.size(), 3);
        EXPECT_FALSE(match->passage.isEmpty());
        EXPECT_GT(match->paragraph, 0);
        EXPECT_EQ(match->digest.size(), 64);
        if (qEnvironmentVariableIsSet("GAMS_EXPECT_PRIMARY_READING")) EXPECT_TRUE(match->fromLocalArticle);
    }
    const auto ordinary = tutorials::study("CS 1.6 做一扇旋转门并设置触发链", "zh-CN");
    EXPECT_FALSE(std::any_of(ordinary.cbegin(), ordinary.cend(), [](const auto& r) {return r.site == "Sven Co-op Wiki";}));
}

} // namespace
