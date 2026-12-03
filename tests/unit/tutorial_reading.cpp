#include "services/tutorials/reading.h"
#include "services/ai/local_run.h"
#include <QJsonDocument>
#include <algorithm>
#include <gtest/gtest.h>

namespace {
using namespace gams;
using namespace gams::ai;
QJsonObject payload(const LocalRequest& req) {
    const auto messages = QJsonDocument::fromJson(req.body).object()["messages"].toArray();
    return QJsonDocument::fromJson(messages.last().toObject()["content"].toString().toUtf8()).object();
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

TEST(TutorialReading, ProposalAndCreationRequestsContainReadingsBeforeAnyTransport) {
    const auto map = MapDocument::parse("{\"classname\" \"worldspawn\"}\n{\"classname\" \"func_button\" "
                                        "\"target\" \"hall_door\"}\n{\"classname\" \"info_target\" \"secret\" \"OTHER_PRIVATE\"}");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    Broker broker(draft, {1});
    LocalConfig cfg{"http://127.0.0.1:8080/v1/chat/completions", "test-model", "优化按钮和门的触发关系"};
    const auto edit = prepareLocalRequest(broker, cfg);
    ASSERT_TRUE(edit.problem.isEmpty()) << edit.problem.toStdString();
    auto refs = payload(edit)["tutorialReferences"].toArray();
    ASSERT_FALSE(refs.isEmpty());
    EXPECT_FALSE(edit.body.contains("OTHER_PRIVATE"));
    EXPECT_EQ(edit.body, prepareLocalRequest(broker,cfg).body);
    cfg.task = LocalTask::CreatePoints;
    cfg.instruction = "为房间创建环境音 ambient_generic";
    PointPlan plan(draft);
    const auto creation = prepareLocalPointRequest(plan,cfg,"zone");
    ASSERT_TRUE(creation.problem.isEmpty()) << creation.problem.toStdString();
    const auto input = payload(creation);
    ASSERT_FALSE(input["tutorialReferences"].toArray().isEmpty());
    EXPECT_TRUE(creation.body.contains("ambient_generic"));
    EXPECT_FALSE(creation.body.contains("OTHER_PRIVATE"));
    EXPECT_FALSE(creation.body.contains("hall_door"));
    EXPECT_TRUE(input["context"].toObject().contains("contextHash"));
    EXPECT_EQ(draft.revision(),0);
}
} // namespace
