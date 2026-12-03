#include "services/ai/repair_history.h"
#include "services/ai/explanation.h"
#include "services/ai/repair.h"
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray source = "// PRIVATE_COMMENT\n{\"origin\" \"bad\" \"private\" \"SECRET\"}";
QJsonObject applyRepair(MapDraft& draft, bool local = false) {
    Broker broker(draft, {0});
    if (local)
        broker.bindLocalProvider("http://127.0.0.1:1234/v1/chat/completions", "synthetic-model",
                                 QString(64, 'a'));
    const auto id =
        broker.sharedEvidence().value("findings").toArray()[0].toObject().value("findingId").toString();
    const auto context = explanationContext(broker.sharedEvidence(), broker.context(), {id}).value();
    const auto reply = proposeRepair(broker, context,
                                     {{"findingId", id},
                                      {"evidenceHash", context.value("evidenceHash")},
                                      {"reason", "Synthetic reason"},
                                      {"value", "1 2 3"}});
    const auto view = reply.value("result").toObject();
    return broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString())
        .value("result")
        .toObject()
        .value("repairRecord")
        .toObject();
}
} // namespace
TEST(RepairHistory, SingleCommitRecordsRealRevisionAndMinimalFieldsWithoutCredentials) {
    MapDraft draft(MapDocument::parse(source).value());
    const auto record = applyRepair(draft, true);
    ASSERT_EQ(record.value("outcome"), "Applied");
    EXPECT_EQ(record.value("before").toObject().value("revision"), "0");
    EXPECT_EQ(record.value("after").toObject().value("revision"), "1");
    EXPECT_EQ(record.value("after").toObject().value("inputHash"), draft.document().sha256());
    EXPECT_EQ(record.value("postCheck").toObject().value("status"), "Checked");
    EXPECT_EQ(record.value("targets").toArray()[0].toObject().value("postStatus"), "NotReported");
    EXPECT_EQ(record.value("source").toObject().value("provider").toObject().value("model"), "synthetic-model");
    EXPECT_FALSE(record.value("reasonVerified").toBool());
    const auto bytes = QJsonDocument(record).toJson();
    for (const auto& marker :
         {"SECRET", "PRIVATE_COMMENT", "capability", "messages", "instruction", "sourcePath"})
        EXPECT_FALSE(bytes.contains(marker)) << marker;
}
TEST(RepairHistory, NoReceiptForPreviewFailedCommitOrDiscard) {
    MapDraft draft(MapDocument::parse(source).value());
    Broker broker(draft, {0});
    const auto id =
        broker.sharedEvidence().value("findings").toArray()[0].toObject().value("findingId").toString();
    const auto context = explanationContext(broker.sharedEvidence(), broker.context(), {id}).value();
    const auto reply = proposeRepair(broker, context,
                                     {{"findingId", id},
                                      {"evidenceHash", context.value("evidenceHash")},
                                      {"reason", "test"},
                                      {"value", "1 2 3"}});
    ASSERT_TRUE(reply.contains("result"));
    const auto view = reply.value("result").toObject();
    EXPECT_FALSE(view.contains("repairRecord"));
    EXPECT_TRUE(broker.commitReviewed(view.value("proposalId").toString(), "wrong").contains("error"));
    broker.revoke();
    EXPECT_TRUE(broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString())
                    .contains("error"));
    EXPECT_EQ(draft.revision(), 0);
}
TEST(RepairHistory, ImmutableHistorySurvivesUndoAndDistinguishesSameContentNewRevision) {
    MapDraft draft(MapDocument::parse(source).value());
    const auto record = applyRepair(draft);
    auto relation = [&](const MapDraft& current) {
        const auto result = repairRecordExport(record, current);
        EXPECT_TRUE(result);
        return QJsonDocument::fromJson(result.value()).object().value("relation").toString();
    };
    EXPECT_EQ(relation(draft), "ExactRevision");
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(relation(draft), "DifferentContent");
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(relation(draft), "SameContent");
    MapDraft other(draft.document());
    EXPECT_EQ(relation(other), "DifferentDocument");
    EXPECT_EQ(record.value("after").toObject().value("revision"), "1");
}
TEST(RepairHistory, BoundedSessionRejectsDuplicatesAndCorruptionAndClears) {
    MapDraft draft(MapDocument::parse(source).value());
    RepairHistory history;
    for (int i = 0; i < 35; ++i) {
        const auto record = applyRepair(draft);
        ASSERT_TRUE(history.append(record));
        EXPECT_FALSE(history.append(record));
        auto corrupted = record;
        corrupted["reason"] = "changed after completion";
        EXPECT_FALSE(history.append(corrupted));
        ASSERT_TRUE(draft.undo());
    }
    EXPECT_EQ(history.records().size(), 32);
    EXPECT_EQ(history.dropped(), 3);
    EXPECT_EQ(history.records()[0].value("after").toObject().value("revision"), "7");
    history.clear();
    EXPECT_TRUE(history.records().isEmpty());
    EXPECT_EQ(history.dropped(), 0);
}
TEST(RepairHistory, ExportUsesExactReviewedBytesAndNeverReplacesExistingFile) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(source).value());
    const auto record = applyRepair(draft);
    const auto encoded = repairRecordExport(record, draft);
    ASSERT_TRUE(encoded);
    const auto path = dir.filePath("record.json");
    ASSERT_TRUE(saveRepairRecord(path, encoded.value()));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), encoded.value());
    file.close();
    EXPECT_FALSE(saveRepairRecord(path, encoded.value()));
    EXPECT_FALSE(saveRepairRecord(dir.filePath("map.map"), encoded.value()));
    EXPECT_FALSE(saveRepairRecord("relative.json", encoded.value()));
    EXPECT_FALSE(saveRepairRecord(dir.filePath("missing/record.json"), encoded.value()));
    EXPECT_FALSE(saveRepairRecord(dir.filePath("record.json:stream.json"), encoded.value()));
    EXPECT_FALSE(saveRepairRecord(dir.filePath("bad.json"), "{}"));
    EXPECT_FALSE(saveRepairRecord(dir.filePath("huge.json"), QByteArray(262145, 'x')));
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot),
              QStringList{"record.json"});
    EXPECT_EQ(draft.revision(), 1);
}
TEST(RepairHistory, ChangedRecordFailsExportRatherThanRenewingItsHash) {
    MapDraft draft(MapDocument::parse(source).value());
    auto record = applyRepair(draft);
    record["outcome"] = "NotApplied";
    EXPECT_FALSE(repairRecordExport(record, draft));
    EXPECT_FALSE(repairRecordExport({}, draft));
}
TEST(RepairHistory, BatchReceiptPreservesAcknowledgementAndAllTargets) {
    MapDraft draft(
        MapDocument::parse("{\"origin\" \"bad-a\"}{\"origin\" \"bad-b\" \"target\" \"missing\"}").value());
    Broker broker(draft, {0, 1});
    QStringList ids;
    for (const auto& finding : broker.sharedEvidence().value("findings").toArray())
        if (finding.toObject().value("rule") == "field.origin")
            ids.append(finding.toObject().value("findingId").toString());
    ASSERT_EQ(ids.size(), 2);
    const auto context = repairBatchContext(broker.sharedEvidence(), broker.context(), ids).value();
    QJsonArray values;
    for (const auto& field : context.value("fields").toArray())
        values.append(QJsonObject{{"fieldId", field.toObject().value("fieldId")}, {"value", "1 2 3"}});
    const auto reply = proposeRepairBatch(
        broker, context,
        {{"evidenceHash", context.value("evidenceHash")}, {"reason", "test"}, {"values", values}});
    ASSERT_TRUE(reply.contains("result"));
    const auto view = reply.value("result").toObject();
    EXPECT_TRUE(broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString())
                    .contains("error"));
    const auto result =
        broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString(), true);
    const auto record = result.value("result").toObject().value("repairRecord").toObject();
    EXPECT_EQ(record.value("fields").toArray().size(), 2);
    EXPECT_EQ(record.value("targets").toArray().size(), 2);
    EXPECT_TRUE(record.value("warningsAcknowledged").toBool());
    EXPECT_TRUE(record.value("warningAcknowledgementRequired").toBool());
    EXPECT_EQ(record.value("postCheck").toObject().value("findingCount"), 1);
    EXPECT_FALSE(QJsonDocument(record).toJson().contains("missing"));
}
TEST(RepairHistory, UnavailablePostCheckDoesNotTurnAnAppliedTransactionIntoFailure) {
    const QJsonObject proposal{
        {"documentId", "doc"},
        {"baseRevision", "0"},
        {"beforeHash", "before"},
        {"afterHash", "after"},
        {"diff", QJsonArray{QJsonObject{{"key", "origin"}, {"before", "bad"}, {"after", "1 2 3"}}}}};
    const QJsonObject committed{{"transactionId", "transaction"},
                                {"revision", "1"},
                                {"postCheck", QJsonObject{{"status", "Unavailable"},
                                                          {"revision", "1"},
                                                          {"inputHash", "after"},
                                                          {"errorCode", "CHECK_LIMIT"}}}};
    const auto record = makeRepairRecord(proposal, committed, false);
    EXPECT_EQ(record.value("outcome"), "Applied");
    EXPECT_EQ(record.value("postCheck").toObject().value("status"), "Unavailable");
    EXPECT_FALSE(record.value("postCheck").toObject().contains("targetRulesStillReported"));
    EXPECT_EQ(record.value("postCheck").toObject().value("errorCode"), "CHECK_LIMIT");
}
