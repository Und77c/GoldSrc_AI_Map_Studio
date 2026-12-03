#include "services/ai/repair.h"
#include "services/ai/explanation.h"
#include <gtest/gtest.h>

using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray sample =
    "// unchanged\n{\"classname\" \"info_target\" \"origin\" \"10 20 30\" \"origin\" \"bad\"}";
QJsonObject context(Broker& broker, const QString& rule = {}) {
    for (const auto& value : broker.sharedEvidence().value("findings").toArray()) {
        const auto finding = value.toObject();
        if (rule.isEmpty() || finding.value("rule") == rule)
            return explanationContext(broker.sharedEvidence(), broker.context(),
                                      {finding.value("findingId").toString()})
                .value();
    }
    return {};
}
QJsonObject answer(const QJsonObject& ctx, const QString& value) {
    return {{"findingId", ctx.value("findings").toArray()[0].toObject().value("findingId")},
            {"evidenceHash", ctx.value("evidenceHash")},
            {"value", value},
            {"reason", "Synthetic repair"}};
}
QString code(const QJsonObject& response) {
    return response.value("error").toObject().value("code").toString();
}
} // namespace
TEST(Repair, ManualProposalBindsOriginalFindingPreservesDuplicateFieldsAndUndoesExactly) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    const auto ctx = context(broker);
    const auto result = proposeRepair(broker, ctx, answer(ctx, "1 2 3"));
    ASSERT_TRUE(result.contains("result")) << code(result).toStdString();
    const auto view = result.value("result").toObject();
    EXPECT_EQ(view.value("evidenceKind"), "manual_repair_proposal");
    EXPECT_EQ(view.value("repairTarget").toObject().value("finding"), ctx.value("findings").toArray()[0]);
    EXPECT_EQ(view.value("repairTarget").toObject().value("evidenceHash"), ctx.value("evidenceHash"));
    ASSERT_EQ(view.value("diff").toArray().size(), 1);
    EXPECT_EQ(view.value("diff").toArray()[0].toObject().value("pairId"), QString::number(draft.pairId(0, 2)));
    EXPECT_EQ(draft.document().originalBytes(), sample);
    const auto id = view.value("proposalId").toString();
    EXPECT_EQ(code(broker.commitReviewed(id, "forged")), "PRECONDITION_FAILED");
    ASSERT_TRUE(broker.commitReviewed(id, view.value("diffDigest").toString()).contains("result"));
    EXPECT_EQ(draft.firstValue(0, "origin"), "10 20 30");
    EXPECT_TRUE(draft.document().originalBytes().contains("\"origin\" \"1 2 3\""));
    EXPECT_EQ(draft.revision(), 1);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), sample);
}
TEST(Repair, BoundTargetCannotBeBypassedWithAnotherFieldBatchOrNewTarget) {
    MapDraft draft(MapDocument::parse(sample + "{\"origin\" \"bad\"}").value());
    Broker broker(draft, {0, 1});
    const auto ctx = context(broker);
    const auto finding = ctx.value("findings").toArray()[0].toObject();
    ASSERT_TRUE(
        broker.bindRepairTarget(finding.value("findingId").toString(), ctx.value("evidenceHash").toString()));
    const auto findings = broker.sharedEvidence().value("findings").toArray();
    const auto second = explanationContext(broker.sharedEvidence(), broker.context(),
                                           {findings[1].toObject().value("findingId").toString()})
                            .value();
    EXPECT_FALSE(broker.bindRepairTarget(findings[1].toObject().value("findingId").toString(),
                                         second.value("evidenceHash").toString()));
    for (int mode = 0; mode < 3; ++mode) {
        QJsonObject op{
            {"op", "SetValue"},
            {"entityId", mode == 1 ? 1 : 0},
            {"pairId", QString::number(mode == 1 ? draft.pairId(1, 0) : draft.pairId(0, mode == 0 ? 1 : 2))},
            {"expected", mode == 0 ? "10 20 30" : "bad"},
            {"value", "1 2 3"}};
        QJsonArray ops{op};
        if (mode == 2)
            ops.append(op);
        const auto result = broker.dispatch(broker.envelope(
            QString::number(mode), "map.propose", {{"baseRevision", "0"}, {"reason", "bypass"}, {"ops", ops}}));
        EXPECT_EQ(code(result), "REPAIR_SCOPE_VIOLATION");
    }
    EXPECT_EQ(draft.revision(), 0);
}
TEST(Repair, NoOpInvalidValuesAndUnresolvedRuleDoNotProduceSuccessfulRepairs) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    const auto ctx = context(broker);
    EXPECT_EQ(code(proposeRepair(broker, ctx, answer(ctx, "bad"))), "NO_CHANGE");
    EXPECT_EQ(code(proposeRepair(broker, ctx, answer(ctx, "still invalid"))), "SEMANTIC_REJECTED");
    EXPECT_TRUE(proposeRepair(broker, ctx, answer(ctx, "1 2 3")).contains("result"));
    MapDraft references(MapDocument::parse("{\"target\" \"missing\"}{\"targetname\" \"actual\"}").value());
    Broker referenceBroker(references, {0, 1});
    const auto ref = context(referenceBroker);
    EXPECT_EQ(code(proposeRepair(referenceBroker, ref, answer(ref, "another_missing"))), "REPAIR_NOT_RESOLVED");
    EXPECT_TRUE(proposeRepair(referenceBroker, ref, answer(ref, "actual")).contains("result"));
    EXPECT_EQ(references.firstValue(0, "target"), "missing");
}
TEST(Repair, UnverifiedAssetCannotBeDeclaredResolvedByChangingItsUnknownName) {
    MapDraft draft(MapDocument::parse("{\"model\" \"missing.spr\"}").value());
    Broker broker(draft, {0});
    const auto ctx = context(broker);
    EXPECT_EQ(code(proposeRepair(broker, ctx, answer(ctx, "another.spr"))), "REPAIR_NOT_RESOLVED");
    EXPECT_EQ(draft.firstValue(0, "model"), "missing.spr");
}
TEST(Repair, ForgedIdentityContextAndUnexpectedOutputPropertiesReject) {
    for (int mode = 0; mode < 7; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        auto ctx = context(broker);
        auto response = answer(ctx, "1 2 3");
        if (mode == 0)
            response["findingId"] = "forged";
        if (mode == 1)
            response["evidenceHash"] = "forged";
        if (mode == 2)
            response["ops"] = QJsonArray{};
        if (mode == 3)
            response["value"] = QString(4097, 'x');
        if (mode == 4)
            response["reason"] = "  ";
        if (mode == 5)
            ctx["revision"] = "123";
        if (mode == 6) {
            auto field = ctx.value("fields").toArray()[0].toObject();
            field["pairId"] = "1";
            ctx["fields"] = QJsonArray{field};
        }
        EXPECT_TRUE(proposeRepair(broker, ctx, response).contains("error")) << mode;
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(Repair, RemainingWarningsRequireSeparateAcknowledgementAndStaleCommitFails) {
    for (int mode = 0; mode < 2; ++mode) {
        auto input = sample;
        input.chop(1);
        input += "\"target\" \"missing\"}";
        MapDraft draft(MapDocument::parse(input).value());
        Broker broker(draft, {0});
        const auto ctx = context(broker, "field.origin");
        const auto response = proposeRepair(broker, ctx, answer(ctx, "1 2 3"));
        ASSERT_TRUE(response.contains("result"));
        const auto view = response.value("result").toObject();
        const auto id = view.value("proposalId").toString(), digest = view.value("diffDigest").toString();
        EXPECT_EQ(code(broker.commitReviewed(id, digest)), "WARNING_ACKNOWLEDGEMENT_REQUIRED");
        if (mode == 0) {
            ASSERT_TRUE(broker.commitReviewed(id, digest, true).contains("result"));
            ASSERT_TRUE(draft.undo());
            EXPECT_EQ(draft.document().originalBytes(), input);
        } else {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "4 5 6"}}));
            EXPECT_EQ(code(broker.commitReviewed(id, digest, true)), "REVISION_CONFLICT");
            EXPECT_EQ(draft.firstValue(0, "origin"), "4 5 6");
        }
    }
}
TEST(Repair, StaleOrRevokedSessionCannotBuildANewRepairProposal) {
    for (int mode = 0; mode < 2; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        const auto ctx = context(broker);
        if (mode == 0)
            broker.revoke();
        else
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "4 5 6"}}));
        EXPECT_EQ(code(proposeRepair(broker, ctx, answer(ctx, "1 2 3"))),
                  mode == 0 ? "PERMISSION_DENIED" : "REVISION_CONFLICT");
    }
}
