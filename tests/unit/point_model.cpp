#include "services/ai/local_run.h"
#include <QJsonDocument>
#include <gtest/gtest.h>
using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray source = "// PRIVATE_COMMENT\n{\"classname\" \"worldspawn\" \"message\" \"PRIVATE_VALUE\"}\n";
QJsonObject response(const QJsonObject& context) {
    return {{"contextHash", context.value("contextHash")},
            {"reason", "Synthetic proposal"},
            {"entities", QJsonArray{QJsonObject{
                             {"localId", "a"},
                             {"fields", QJsonArray{QJsonObject{{"key", "classname"}, {"value", "info_target"}},
                                                   QJsonObject{{"key", "origin"}, {"value", "1 2 3"}}}},
                             {"links", QJsonArray{}}}}}};
}
} // namespace
TEST(PointModel, ContextIsDeterministicMinimalAndBoundToHostPrefix) {
    MapDraft draft(MapDocument::parse(source).value());
    const auto catalog = FgdCatalog::parse("@PointClass = marker : \"PRIVATE_LABEL\" [ count(integer) : "
                                           "\"PRIVATE_FIELD_LABEL\" : 123 target(target_destination) ]")
                             .value();
    PointPlan plan(draft, {catalog, {}});
    const auto context = plan.modelContext("group");
    ASSERT_TRUE(context);
    EXPECT_EQ(context.value(), plan.modelContext("group").value());
    EXPECT_NE(context.value().value("contextHash"), plan.modelContext("other").value().value("contextHash"));
    const auto json = QJsonDocument(context.value()).toJson();
    EXPECT_FALSE(json.contains("PRIVATE"));
    EXPECT_FALSE(json.contains("default"));
    EXPECT_TRUE(json.contains("integer"));
    EXPECT_EQ(context.value().value("classes").toArray().size(), 3);
    EXPECT_EQ(context.value().value("maxEntities"), 8);
    EXPECT_FALSE(plan.modelContext("../escape"));
    EXPECT_FALSE(plan.modelContext("group\n"));
    EXPECT_EQ(draft.document().originalBytes(), source);
}
TEST(PointModel, AuthorizedProposalNeedsExactHumanReviewAndCommitsOnce) {
    MapDraft draft(MapDocument::parse(source).value());
    PointPlan plan(draft);
    const auto context = plan.modelContext("group").value();
    EXPECT_FALSE(plan.proposeModel(context, response(context)));
    ASSERT_TRUE(plan.bindModelContext(context, "synthetic", "model", "request-hash"));
    EXPECT_FALSE(plan.bindModelContext(context, "synthetic", "model", "request-hash"));
    auto manual = response(context);
    manual.remove("contextHash");
    manual["prefix"] = "other";
    EXPECT_FALSE(plan.propose(manual));
    const auto result = plan.proposeModel(context, response(context));
    ASSERT_TRUE(result);
    const auto view = result.value();
    EXPECT_EQ(view.value("evidenceKind"), "local_model_point_plan");
    EXPECT_EQ(view.value("provider").toObject().value("requestHash"), "request-hash");
    EXPECT_EQ(view.value("modelContextHash"), context.value("contextHash"));
    EXPECT_EQ(draft.revision(), 0);
    const auto id = view.value("proposalId").toString(), hash = view.value("diffDigest").toString();
    EXPECT_FALSE(plan.commitReviewed(id, hash, false));
    EXPECT_FALSE(plan.commitReviewed(id, "forged", true));
    ASSERT_TRUE(plan.commitReviewed(id, hash, true));
    EXPECT_EQ(draft.firstValue(1, "targetname"), "group_a");
    EXPECT_FALSE(plan.commitReviewed(id, hash, true));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), source);
}
TEST(PointModel, ForgedContextExtraFieldsAndInvalidLaterEntitiesRejectWholeBatch) {
    for (int mode = 0; mode < 6; ++mode) {
        MapDraft draft(MapDocument::parse(source).value());
        PointPlan plan(draft);
        auto context = plan.modelContext("group").value();
        ASSERT_TRUE(plan.bindModelContext(context, "synthetic", "model", "hash"));
        auto reply = response(context);
        if (mode == 0)
            reply["contextHash"] = "forged";
        if (mode == 1)
            reply["prefix"] = "other";
        if (mode == 2)
            reply["commit"] = true;
        if (mode == 3)
            context["prefix"] = "other";
        if (mode == 4)
            reply["entities"] = QJsonArray{};
        if (mode == 5) {
            auto entities = reply.value("entities").toArray();
            auto bad = entities[0].toObject();
            bad["localId"] = "bad";
            auto fields = bad.value("fields").toArray();
            fields[1] = QJsonObject{{"key", "origin"}, {"value", "nan 0 0"}};
            bad["fields"] = fields;
            entities.append(bad);
            reply["entities"] = entities;
        }
        EXPECT_FALSE(plan.proposeModel(context, reply)) << mode;
        EXPECT_EQ(draft.document().originalBytes(), source);
        EXPECT_FALSE(draft.canUndo());
    }
}
TEST(PointModel, ContextBudgetDoesNotRemoveManualCreation) {
    QByteArray fgd;
    for (int i = 0; i < 127; ++i)
        fgd += "@PointClass = marker" + QByteArray::number(i) + " []\n";
    const auto parsed = FgdCatalog::parse(fgd);
    ASSERT_TRUE(parsed);
    MapDraft draft(MapDocument::parse(source).value());
    PointPlan plan(draft, {parsed.value(), {}});
    EXPECT_EQ(plan.pointClasses().size(), 129);
    const auto limited = plan.modelContext("group");
    ASSERT_FALSE(limited);
    EXPECT_EQ(limited.error().code, "LIMIT_EXCEEDED");
    auto manual = response({});
    manual.remove("contextHash");
    manual["prefix"] = "group";
    EXPECT_TRUE(plan.propose(manual));
    EXPECT_EQ(draft.revision(), 0);
}
TEST(PointModel, DraftChangesAndRevocationInvalidateFrozenModelContext) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(source).value());
        PointPlan plan(draft, {}, mode == 2 ? 0 : 120000);
        if (mode == 2) {
            EXPECT_FALSE(plan.modelContext("group"));
            continue;
        }
        const auto context = plan.modelContext("group").value();
        ASSERT_TRUE(plan.bindModelContext(context, "synthetic", "model", "hash"));
        if (mode == 0)
            plan.revoke();
        else
            ASSERT_TRUE(draft.createPoint(0, {{"classname", "info_target"}}));
        EXPECT_FALSE(plan.modelContext("group"));
        EXPECT_FALSE(plan.proposeModel(context, response(context)));
        EXPECT_EQ(draft.document().entities().size(), mode == 0 ? 1 : 2);
    }
}
TEST(PointModel, PureRequestPreviewRequiresDedicatedModeAndLiteralLoopback) {
    MapDraft draft(MapDocument::parse(source).value());
    PointPlan plan(draft);
    Broker broker(draft, {0});
    LocalConfig config{
        "http://127.0.0.1:1234/v1/chat/completions", "model", "Create a marker", LocalTask::CreatePoints, {}};
    const auto request = prepareLocalPointRequest(plan, config, "group");
    EXPECT_TRUE(request.problem.isEmpty());
    EXPECT_FALSE(request.body.contains("PRIVATE"));
    EXPECT_EQ(request.pointContext, plan.modelContext("group").value());
    EXPECT_FALSE(prepareLocalRequest(broker, config).problem.isEmpty());
    config.findingIds = {"arbitrary"};
    EXPECT_FALSE(prepareLocalPointRequest(plan, config, "group").problem.isEmpty());
    config.findingIds.clear();
    config.task = LocalTask::Proposal;
    EXPECT_FALSE(prepareLocalPointRequest(plan, config, "group").problem.isEmpty());
    config.task = LocalTask::CreatePoints;
    config.endpoint = "http://localhost:1234/v1/chat/completions";
    EXPECT_FALSE(prepareLocalPointRequest(plan, config, "group").problem.isEmpty());
    EXPECT_EQ(draft.document().originalBytes(), source);
}
