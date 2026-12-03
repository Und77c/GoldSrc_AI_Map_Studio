#include "services/ai/repair.h"
#include <QJsonDocument>
#include <algorithm>
#include <gtest/gtest.h>

using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray sample = "// batch\n{\"origin\" \"bad-a\" \"private\" \"NOT_SHARED\"}"
                          "{\"origin\" \"bad-b\"}{\"targetname\" \"actual\"}";
QStringList ids(Broker& broker) {
    QStringList result;
    for (const auto& finding : broker.sharedEvidence().value("findings").toArray())
        result.append(finding.toObject().value("findingId").toString());
    return result;
}
QJsonObject batch(Broker& broker) {
    return repairBatchContext(broker.sharedEvidence(), broker.context(), ids(broker)).value();
}
QJsonObject response(const QJsonObject& context, QString first = "1 2 3", QString second = "4 5 6") {
    QJsonArray values;
    for (const auto& field : context.value("fields").toArray())
        values.append(QJsonObject{{"fieldId", field.toObject().value("fieldId")},
                                  {"value", values.isEmpty() ? first : second}});
    return {{"evidenceHash", context.value("evidenceHash")}, {"reason", "Synthetic batch"}, {"values", values}};
}
QString code(const QJsonObject& object) { return object.value("error").toObject().value("code").toString(); }
} // namespace
TEST(BatchRepair, AtomicMultiEntityCommitRechecksNewRevisionAndSingleUndoRestoresBytes) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0, 1});
    const auto context = batch(broker);
    ASSERT_EQ(context.value("fields").toArray().size(), 2);
    const auto proposed = proposeRepairBatch(broker, context, response(context));
    ASSERT_TRUE(proposed.contains("result")) << code(proposed).toStdString();
    const auto view = proposed.value("result").toObject();
    EXPECT_EQ(view.value("evidenceKind"), "manual_batch_repair_proposal");
    EXPECT_EQ(view.value("repairBatch").toObject(), context);
    EXPECT_EQ(draft.document().originalBytes(), sample);
    const auto applied =
        broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString());
    ASSERT_TRUE(applied.contains("result"));
    const auto post = applied.value("result").toObject().value("postCheck").toObject();
    EXPECT_EQ(post.value("status"), "Checked");
    EXPECT_EQ(post.value("revision"), "1");
    EXPECT_EQ(post.value("inputHash"), draft.document().sha256());
    EXPECT_EQ(post.value("evidence").toObject().value("revision"), "1");
    for (const auto& target : post.value("targets").toArray())
        EXPECT_EQ(target.toObject().value("postStatus"), "NotReported");
    EXPECT_EQ(draft.firstValue(0, "origin"), "1 2 3");
    EXPECT_EQ(draft.firstValue(1, "origin"), "4 5 6");
    EXPECT_TRUE(broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString())
                    .contains("error"));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), sample);
}
TEST(BatchRepair, OneBadValueOrUnresolvedTargetRejectsTheWholeBatch) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0, 1});
    const auto context = batch(broker);
    EXPECT_EQ(code(proposeRepairBatch(broker, context, response(context, "1 2 3", "invalid"))),
              "SEMANTIC_REJECTED");
    EXPECT_EQ(draft.document().originalBytes(), sample);
    MapDraft refs(
        MapDocument::parse("{\"target\" \"missing-a\" \"master\" \"missing-b\"}{\"targetname\" \"actual\"}")
            .value());
    Broker refBroker(refs, {0, 1});
    const auto ref = batch(refBroker);
    EXPECT_EQ(code(proposeRepairBatch(refBroker, ref, response(ref, "actual", "still-missing"))),
              "REPAIR_NOT_RESOLVED");
    EXPECT_EQ(refs.firstValue(0, "target"), "missing-a");
    EXPECT_TRUE(proposeRepairBatch(refBroker, ref, response(ref, "actual", "actual")).contains("result"));
}
TEST(BatchRepair, DuplicateFindingsOnOneFieldHaveOneReplacementAndBothRulesAreChecked) {
    MapDraft draft(
        MapDocument::parse(
            "{\"classname\" \"node\" \"target\" \"bad\"}{\"classname\" \"node\" \"targetname\" \"7\"}")
            .value());
    const auto fgd = FgdCatalog::parse("@PointClass = node [target(integer)]").value();
    Broker broker(draft, {0, 1}, 120000, {fgd, {}});
    const auto context = batch(broker);
    ASSERT_EQ(context.value("findings").toArray().size(), 2);
    ASSERT_EQ(context.value("fields").toArray().size(), 1);
    EXPECT_EQ(code(proposeRepairBatch(broker, context, response(context, "8"))), "REPAIR_NOT_RESOLVED");
    const auto proposed = proposeRepairBatch(broker, context, response(context, "7"));
    ASSERT_TRUE(proposed.contains("result"));
    EXPECT_EQ(proposed.value("result").toObject().value("diff").toArray().size(), 1);
}
TEST(BatchRepair, ExactCoverageRejectsMissingExtraDuplicateForgedAndOversizedValues) {
    for (int mode = 0; mode < 8; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0, 1});
        auto context = batch(broker);
        auto reply = response(context);
        auto values = reply.value("values").toArray();
        auto first = values[0].toObject();
        if (mode == 0)
            values.removeLast();
        if (mode == 1)
            values.append(values[0]);
        if (mode == 2)
            values[1] = values[0];
        if (mode == 3) {
            first["fieldId"] = "0:9999";
            values[0] = first;
        }
        if (mode == 4) {
            first["value"] = QString(4097, 'x');
            values[0] = first;
        }
        if (mode == 5)
            reply["evidenceHash"] = "forged";
        if (mode == 6)
            reply["ops"] = QJsonArray{};
        if (mode == 7)
            context["revision"] = "9";
        reply["values"] = values;
        EXPECT_TRUE(proposeRepairBatch(broker, context, reply).contains("error")) << mode;
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(BatchRepair, DirectToolCannotOmitRepeatOrEscapeBoundFieldsOrSwitchRepairMode) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0, 1, 2});
    const auto context = batch(broker);
    ASSERT_TRUE(broker.bindRepairBatch(context));
    EXPECT_FALSE(broker.bindRepairTarget(ids(broker)[0], "anything"));
    for (int mode = 0; mode < 3; ++mode) {
        QJsonArray ops;
        for (const auto& value : context.value("fields").toArray()) {
            const auto f = value.toObject();
            ops.append(QJsonObject{{"op", "SetValue"},
                                   {"entityId", f.value("entityId")},
                                   {"pairId", f.value("pairId")},
                                   {"expected", f.value("value")},
                                   {"value", "1 2 3"}});
        }
        if (mode == 0)
            ops.removeLast();
        if (mode == 1)
            ops[1] = ops[0];
        if (mode == 2) {
            auto op = ops[0].toObject();
            op["entityId"] = 2;
            op["pairId"] = QString::number(draft.pairId(2, 0));
            ops[0] = op;
        }
        EXPECT_EQ(code(broker.dispatch(
                      broker.envelope(QString::number(mode), "map.propose",
                                      {{"baseRevision", "0"}, {"reason", "attempt"}, {"ops", ops}}))),
                  "REPAIR_SCOPE_VIOLATION");
    }
    EXPECT_EQ(draft.revision(), 0);
}
TEST(BatchRepair, StableSelectionHashAndBudgetsDoNotShareOtherFields) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0, 1});
    auto selected = ids(broker);
    const auto original = batch(broker);
    std::reverse(selected.begin(), selected.end());
    EXPECT_EQ(repairBatchContext(broker.sharedEvidence(), broker.context(), selected).value(), original);
    EXPECT_FALSE(QJsonDocument(original).toJson().contains("NOT_SHARED"));
    EXPECT_FALSE(repairBatchContext(broker.sharedEvidence(), broker.context(), {}));
    EXPECT_FALSE(repairBatchContext(broker.sharedEvidence(), broker.context(), {selected[0], selected[0]}));
    while (selected.size() < 17)
        selected.append(selected[0]);
    EXPECT_FALSE(repairBatchContext(broker.sharedEvidence(), broker.context(), selected));
}
TEST(BatchRepair, WarningsStaleRevisionAndRevocationPreventUnreviewedCommit) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(sample + "{\"target\" \"missing\"}").value());
        Broker broker(draft, {0, 1, 3});
        auto selected = ids(broker);
        selected.removeLast();
        const auto context = repairBatchContext(broker.sharedEvidence(), broker.context(), selected).value();
        const auto proposed = proposeRepairBatch(broker, context, response(context));
        ASSERT_TRUE(proposed.contains("result"));
        const auto view = proposed.value("result").toObject();
        const auto id = view.value("proposalId").toString(), digest = view.value("diffDigest").toString();
        EXPECT_EQ(code(broker.commitReviewed(id, digest)), "WARNING_ACKNOWLEDGEMENT_REQUIRED");
        if (mode == 0)
            broker.revoke();
        if (mode == 1)
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 0), "origin", "9 9 9"}}));
        if (mode < 2)
            EXPECT_TRUE(broker.commitReviewed(id, digest, true).contains("error"));
        else {
            ASSERT_TRUE(broker.commitReviewed(id, digest, true).contains("result"));
            ASSERT_TRUE(draft.undo());
        }
        EXPECT_EQ(draft.revision(), mode == 0 ? 0 : mode == 1 ? 1 : 2);
    }
}
TEST(BatchRepair, PostCommitRecheckExposesStaleAssetsAndReappearingTargetRules) {
    MapDraft draft(
        MapDocument::parse("{\"model\" \"!dynamic\"}{\"origin\" \"bad\" \"model\" \"glow.spr\"}").value());
    assets::Index index;
    index.mapHash = draft.document().sha256();
    index.files = {{"C:/synthetic/glow.spr", "glow.spr", "SPR", QString(64, 'a'), {}, 123}};
    index.references = {{"MAP", "SPR", "glow.spr", "Resolved", {}, {{0, -1, QString(64, 'a'), {}}}}};
    Broker broker(draft, {0, 1}, 120000, {{}, index});
    const auto context = batch(broker);
    ASSERT_EQ(context.value("findings").toArray().size(), 2);
    const auto proposed = proposeRepairBatch(broker, context, response(context, "glow.spr", "1 2 3"));
    ASSERT_TRUE(proposed.contains("result")) << code(proposed).toStdString();
    const auto view = proposed.value("result").toObject();
    EXPECT_TRUE(view.value("semantic").toObject().value("after").toArray().isEmpty());
    const auto applied =
        broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString());
    ASSERT_TRUE(applied.contains("result"));
    const auto post = applied.value("result").toObject().value("postCheck").toObject();
    EXPECT_EQ(post.value("evidence").toObject().value("assetState"), "Stale");
    EXPECT_EQ(post.value("targets").toArray()[0].toObject().value("postStatus"), "StillReported");
    EXPECT_EQ(post.value("targets").toArray()[1].toObject().value("postStatus"), "NotReported");
    EXPECT_EQ(post.value("inputHash"), draft.document().sha256());
}
