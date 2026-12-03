#include "services/ai/broker.h"
#include <QJsonDocument>
#include <gtest/gtest.h>

using namespace gams;
namespace {
FgdCatalog schema() {
    return FgdCatalog::parse(R"(@PointClass = node [
        count(integer) mode(choices) = [1 : "One" 2 : "Two"]
        target(target_destination) targetname(target_source) model(sprite)
        spawnflags(flags) = [1 : "Enabled" : 0]
    ])")
        .value();
}
QString error(const QJsonObject& reply) { return reply.value("error").toObject().value("code").toString(); }
QJsonObject op(const MapDraft& draft, int id, int row, QString value) {
    const auto& pair = draft.document().entities()[draft.rowOfEntity(id)].pairs[row];
    return {{"op", "SetValue"},
            {"entityId", id},
            {"pairId", QString::number(draft.pairId(id, row))},
            {"expected", draft.display(pair.value)},
            {"value", value}};
}
QJsonObject propose(ai::Broker& broker, const MapDraft& draft, QJsonArray ops, QString requestId = "proposal") {
    return broker.dispatch(broker.envelope(
        requestId, "map.propose",
        {{"baseRevision", QString::number(draft.revision())}, {"reason", "synthetic test"}, {"ops", ops}}));
}
QJsonObject find(const QJsonArray& list, QString key, QString value) {
    for (const auto& entry : list)
        if (entry.toObject().value(key) == value)
            return entry.toObject();
    return {};
}
assets::Index indexFor(const MapDraft& draft, QString status = "Conflict") {
    assets::Index index;
    index.mapHash = draft.document().sha256();
    index.mapPath = "C:/private/source.map";
    index.roots = {"C:/private/assets"};
    index.files = {{"C:/private/a.spr", "SECRET_FILENAME", "SPR", QString(64, 'a'), {}, 123},
                   {"C:/private/b.spr", "SECRET_FILENAME_2", "SPR", QString(64, 'b'), {}, 456}};
    index.references = {{"MAP",
                         "SPR",
                         "glow.spr",
                         status,
                         {"private entity context"},
                         {{0, -1, QString(64, 'a'), {}}, {1, -1, QString(64, 'b'), {}}}}};
    return index;
}
} // namespace
TEST(Inspector, ReferencesScopeMultiplicityDynamicAndMissing) {
    MapDraft draft(MapDocument::parse(R"(
      {"classname" "node" "target" "dest" "killtarget" "missing" "master" "!activator"}
      {"classname" "node" "targetname" "dest"}
      {"classname" "private_class" "targetname" "dest" "secret" "NEVER_EXPORT"}
    )")
                       .value());
    auto limited = inspector::inspect(draft, {0, 1});
    ASSERT_TRUE(limited);
    auto target = find(limited.value().references, "key", "target");
    EXPECT_EQ(target.value("status"), "OutsideSelection");
    ASSERT_EQ(target.value("matches").toArray().size(), 1);
    EXPECT_EQ(target.value("matches").toArray()[0].toObject().value("entityId"), 1);
    EXPECT_EQ(find(limited.value().references, "key", "master").value("status"), "Dynamic");
    EXPECT_EQ(find(limited.value().references, "key", "killtarget").value("status"), "Missing");
    EXPECT_EQ(find(limited.value().references, "key", "targetname").value("direction"), "incoming");
    const auto encoded = QJsonDocument(limited.value().json()).toJson();
    EXPECT_FALSE(encoded.contains("NEVER_EXPORT"));
    EXPECT_FALSE(encoded.contains("private_class"));
    auto all = inspector::inspect(draft, {0, 1, 2});
    ASSERT_TRUE(all);
    EXPECT_EQ(find(all.value().references, "key", "target").value("status"), "Multiple");
    EXPECT_FALSE(find(all.value().findings, "rule", "reference.multiple").isEmpty());
}
TEST(Inspector, TypedRulesEvidenceIdentityAndRevisions) {
    MapDraft draft(MapDocument::parse(
                       R"({"classname" "node" "origin" "nan 0 1" "count" "fast" "mode" "9" "spawnflags" "8"})")
                       .value());
    inspector::Inputs inputs{schema(), {}};
    auto first = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(first);
    EXPECT_EQ(first.value().findings.size(), 4);
    EXPECT_EQ(find(first.value().findings, "rule", "field.origin").value("severity"), "ERROR");
    EXPECT_EQ(first.value().constraints.value(0).size(), 4);
    auto again = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(again);
    EXPECT_EQ(first.value().json(), again.value().json());
    ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 2), "count", "2"}}));
    auto newer = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(newer);
    EXPECT_EQ(newer.value().findings.size(), 3);
    EXPECT_NE(first.value().findings[0].toObject().value("findingId"),
              newer.value().findings[0].toObject().value("findingId"));
    EXPECT_EQ(newer.value().inputHash, draft.document().sha256());
    EXPECT_EQ(newer.value().revision, "1");
}
TEST(Inspector, AssetEvidenceIsSanitizedFrozenAndVersionBound) {
    MapDraft draft(MapDocument::parse(R"({"classname" "node" "model" "glow.spr"})").value());
    inspector::Inputs inputs{schema(), indexFor(draft)};
    auto snapshot = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(snapshot);
    EXPECT_EQ(snapshot.value().assetState, "Snapshot");
    EXPECT_EQ(snapshot.value().resources[0].toObject().value("status"), "Conflict");
    EXPECT_EQ(snapshot.value().resources[0].toObject().value("candidates").toArray().size(), 2);
    const auto encoded = QJsonDocument(snapshot.value().json()).toJson();
    for (const auto& secret : {"C:/", "SECRET_FILENAME", "private entity"})
        EXPECT_FALSE(encoded.contains(secret));
    inputs.assets->mapHash = QString(64, '0');
    auto stale = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(stale);
    EXPECT_EQ(stale.value().resources[0].toObject().value("status"), "Stale");
    inputs.assets = indexFor(draft);
    inputs.assets->buildId = "old-build";
    EXPECT_EQ(inspector::inspect(draft, {0}, inputs).value().assetState, "Historical");
    inputs.assets.reset();
    EXPECT_EQ(inspector::inspect(draft, {0}, inputs).value().resources[0].toObject().value("status"),
              "Unavailable");
    inputs.assets = indexFor(draft, "Missing");
    inputs.assets->references[0].candidates.clear();
    EXPECT_EQ(inspector::inspect(draft, {0}, inputs).value().resources[0].toObject().value("status"),
              "Missing");
}
TEST(Inspector, CandidateNewAssetNameIsNotLookedUpBeyondSelection) {
    MapDraft draft(MapDocument::parse(R"({"classname" "node" "model" "glow.spr"})").value());
    auto index = indexFor(draft);
    index.references.append({"MAP", "SPR", "unselected.spr", "Resolved", {}, {{0, -1, QString(64, 'a'), {}}}});
    auto candidate = draft.preview(0, {{PairAction::Set, 0, draft.pairId(0, 1), "model", "unselected.spr"}});
    ASSERT_TRUE(candidate);
    auto result = inspector::inspect(draft, {0}, {schema(), index}, &candidate.value());
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value().resources[0].toObject().value("status"), "Unindexed");
    EXPECT_TRUE(result.value().resources[0].toObject().value("candidates").toArray().isEmpty());
    EXPECT_EQ(result.value().inputHash, candidate.value().sha256());
    EXPECT_EQ(result.value().assetSnapshotHash, draft.document().sha256());
}
TEST(Inspector, EvidenceFingerprintChangesWithSchemaAndAssetSnapshot) {
    MapDraft draft(
        MapDocument::parse("{\"classname\" \"node\" \"count\" \"bad\" \"model\" \"glow.spr\"}").value());
    inspector::Inputs inputs{schema(), indexFor(draft)};
    auto first = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(first);
    inputs.assets->files[0].hash = QString(64, 'c');
    inputs.assets->references[0].candidates[0].hash = QString(64, 'c');
    auto changed = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(changed);
    EXPECT_NE(first.value().assetFingerprint, changed.value().assetFingerprint);
    EXPECT_NE(first.value().findings[0].toObject().value("findingId"),
              changed.value().findings[0].toObject().value("findingId"));
    inputs.catalog = FgdCatalog::parse("@PointClass = node [count(float) model(sprite)]").value();
    auto schemaChanged = inspector::inspect(draft, {0}, inputs);
    ASSERT_TRUE(schemaChanged);
    EXPECT_NE(changed.value().schemaHash, schemaChanged.value().schemaHash);
    EXPECT_NE(changed.value().findings[0].toObject().value("findingId"),
              schemaChanged.value().findings[0].toObject().value("findingId"));
}
TEST(Inspector, BudgetsTruncatedMatchesAndInvalidPathsAreExplicit) {
    QByteArray bytes = "{\"target\" \"dest\"}{";
    for (int i = 0; i < 40; ++i)
        bytes += "\"targetname\" \"dest\" ";
    bytes += '}';
    MapDraft draft(MapDocument::parse(bytes).value());
    auto result = inspector::inspect(draft, {0, 1});
    ASSERT_TRUE(result);
    auto edge = find(result.value().references, "key", "target");
    EXPECT_TRUE(edge.value("truncated").toBool());
    EXPECT_EQ(edge.value("matches").toArray().size(), 32);
    EXPECT_FALSE(inspector::inspect(draft, {}));
    EXPECT_FALSE(inspector::inspect(draft, {0, 0}));
    bytes = "{";
    for (int i = 0; i < 129; ++i)
        bytes += "\"k\" \"v\" ";
    bytes += '}';
    MapDraft large(MapDocument::parse(bytes).value());
    EXPECT_EQ(inspector::inspect(large, {0}).error().code, "LIMIT_EXCEEDED");
    MapDraft invalid(MapDocument::parse("{\"model\" \"../private.spr\"}").value());
    EXPECT_EQ(inspector::inspect(invalid, {0}).value().resources[0].toObject().value("status"), "Invalid");
}
TEST(InspectorTools, ReadMethodsPaginateAndDenyScopeExpansion) {
    MapDraft draft(
        MapDocument::parse(
            R"({"classname" "node" "target" "missing" "origin" "1 2 3" "model" "glow.spr"}{"secret" "PRIVATE"})")
            .value());
    ai::Broker broker(draft, {0}, 120000, {schema(), indexFor(draft)});
    ASSERT_TRUE(broker.valid());
    auto query = broker.envelope("qa", "qa.list", {{"cursor", 0}, {"limit", 1}});
    auto qa = broker.dispatch(query);
    ASSERT_TRUE(qa.contains("result"));
    EXPECT_TRUE(qa.value("result").toObject().value("truncated").toBool());
    EXPECT_EQ(qa.value("result").toObject().value("items").toArray().size(), 1);
    EXPECT_EQ(broker.dispatch(query), qa);
    EXPECT_TRUE(broker
                    .dispatch(broker.envelope(
                        "refs", "entity.references",
                        {{"entityId", 0}, {"direction", "outgoing"}, {"cursor", 0}, {"limit", 16}}))
                    .contains("result"));
    auto resource = broker.dispatch(
        broker.envelope("asset", "asset.lookup", {{"name", "GLOW.SPR"}, {"cursor", 0}, {"limit", 16}}));
    ASSERT_TRUE(resource.contains("result"));
    EXPECT_EQ(resource.value("result").toObject().value("items").toArray()[0].toObject().value("status"),
              "Conflict");
    EXPECT_EQ(error(broker.dispatch(broker.envelope("outside", "asset.lookup",
                                                    {{"name", "other.spr"}, {"cursor", 0}, {"limit", 16}}))),
              "PERMISSION_DENIED");
    EXPECT_EQ(error(broker.dispatch(broker.envelope(
                  "path", "asset.lookup", {{"name", "C:/private/a.spr"}, {"cursor", 0}, {"limit", 16}}))),
              "INVALID_PARAMS");
    EXPECT_EQ(error(broker.dispatch(
                  broker.envelope("refs-outside", "entity.references",
                                  {{"entityId", 1}, {"direction", "both"}, {"cursor", 0}, {"limit", 16}}))),
              "PERMISSION_DENIED");
    EXPECT_EQ(error(broker.dispatch(broker.envelope("bad-page", "qa.list", {{"cursor", 0.5}, {"limit", 16}}))),
              "INVALID_PARAMS");
    EXPECT_FALSE(broker.context()[0].toObject().value("constraints").toArray().isEmpty());
    broker.revoke();
    EXPECT_EQ(error(broker.dispatch(query)), "PERMISSION_DENIED");
}
TEST(InspectorTools, NewTypedErrorsRejectAtomicallyAndFixesRemainPossible) {
    MapDraft draft(
        MapDocument::parse(R"({"classname" "node" "origin" "1 2 3" "count" "7" "mode" "1"})").value());
    ai::Broker broker(draft, {0}, 120000, {schema(), {}});
    const auto hash = draft.document().sha256();
    EXPECT_EQ(error(propose(broker, draft, {op(draft, 0, 1, "1 2 11"), op(draft, 0, 2, "fast")}, "integer")),
              "SEMANTIC_REJECTED");
    EXPECT_EQ(error(propose(broker, draft, {op(draft, 0, 3, "9")}, "choice")), "SEMANTIC_REJECTED");
    EXPECT_EQ(error(propose(broker, draft, {op(draft, 0, 1, "nan 0 0")}, "origin")), "SEMANTIC_REJECTED");
    EXPECT_EQ(draft.document().sha256(), hash);
    EXPECT_EQ(draft.revision(), 0);
    ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 2), "count", "bad"}}));
    ai::Broker repair(draft, {0}, 120000, {schema(), {}});
    auto proposed = propose(repair, draft, {op(draft, 0, 2, "8")}).value("result").toObject();
    ASSERT_FALSE(proposed.isEmpty());
    EXPECT_FALSE(proposed.value("semantic").toObject().value("acknowledgementRequired").toBool());
    EXPECT_TRUE(
        repair.commitReviewed(proposed.value("proposalId").toString(), proposed.value("diffDigest").toString())
            .contains("result"));
}
TEST(InspectorTools, BrokenReferenceRequiresAcknowledgementAndUndo) {
    MapDraft draft(MapDocument::parse(R"({"target" "dest"}{"targetname" "dest"})").value());
    ai::Broker broker(draft, {0, 1});
    const auto before = draft.document().originalBytes();
    auto view = propose(broker, draft, {op(draft, 1, 0, "renamed")}).value("result").toObject();
    ASSERT_FALSE(view.isEmpty());
    const auto semantic = view.value("semantic").toObject();
    EXPECT_TRUE(semantic.value("acknowledgementRequired").toBool());
    EXPECT_FALSE(find(semantic.value("after").toArray(), "rule", "reference.missing").isEmpty());
    EXPECT_FALSE(semantic.value("referenceChanges").toArray().isEmpty());
    const auto id = view.value("proposalId").toString(), digest = view.value("diffDigest").toString();
    EXPECT_EQ(error(broker.commitReviewed(id, digest)), "WARNING_ACKNOWLEDGEMENT_REQUIRED");
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_TRUE(broker.commitReviewed(id, digest, true).contains("result"));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), before);
}
TEST(InspectorTools, UnselectedIncomingReferencesProduceRedactedImpactWarning) {
    MapDraft draft(
        MapDocument::parse(R"({"targetname" "dest"}{"target" "dest" "secret" "NEVER_EXPORT"})").value());
    ai::Broker broker(draft, {0});
    auto view = propose(broker, draft, {op(draft, 0, 0, "")}).value("result").toObject();
    ASSERT_FALSE(view.isEmpty());
    EXPECT_FALSE(
        find(view.value("semantic").toObject().value("after").toArray(), "rule", "reference.outside_impact")
            .isEmpty());
    EXPECT_FALSE(QJsonDocument(view).toJson().contains("NEVER_EXPORT"));
    EXPECT_TRUE(view.value("semantic").toObject().value("acknowledgementRequired").toBool());
}
TEST(InspectorTools, FrozenInputsAndStaleQueriesCannotBeReinterpreted) {
    MapDraft draft(MapDocument::parse(R"({"classname" "node" "origin" "0 0 0" "model" "glow.spr"})").value());
    inspector::Inputs inputs{schema(), indexFor(draft, "Missing")};
    inputs.assets->references[0].candidates.clear();
    ai::Broker broker(draft, {0}, 120000, inputs);
    inputs.assets->references[0].status = "Resolved";
    auto request =
        broker.envelope("snapshot", "asset.lookup", {{"name", "glow.spr"}, {"cursor", 0}, {"limit", 16}});
    EXPECT_EQ(broker.dispatch(request).value("result").toObject().value("items").toArray()[0].toObject().value(
                  "status"),
              "Missing");
    ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "0 0 8"}}));
    EXPECT_EQ(error(broker.dispatch(request)), "REVISION_CONFLICT");
}
