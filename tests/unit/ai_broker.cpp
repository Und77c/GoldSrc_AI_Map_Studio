#include "services/ai/broker.h"
#include <QJsonDocument>
#include <chrono>
#include <gtest/gtest.h>
#include <thread>

using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray map = "// keep comments\r\n{\"classname\" \"node\" \"origin\" \"1 2 3\" "
                       "\"k\" \"first\" \"k\" \"second\"}\r\n"
                       "{\"classname\" \"secret_class\" \"secret\" \"PRIVATE_TOKEN\"}";
QJsonObject op(const MapDraft& draft, int entity, int row, QString value) {
    const auto& pair = draft.document().entities()[draft.rowOfEntity(entity)].pairs[row];
    return {{"op", "SetValue"},
            {"entityId", entity},
            {"pairId", QString::number(draft.pairId(entity, row))},
            {"expected", draft.display(pair.value)},
            {"value", value}};
}
QJsonObject params(const MapDraft& draft, const QJsonArray& ops) {
    return {{"baseRevision", QString::number(draft.revision())}, {"reason", "test"}, {"ops", ops}};
}
QString error(const QJsonObject& reply) { return reply.value("error").toObject().value("code").toString(); }
QJsonObject propose(Broker& broker, const MapDraft& draft, QJsonArray ops, QString id = "propose") {
    return broker.dispatch(broker.envelope(id, "map.propose", params(draft, ops)));
}
} // namespace
TEST(AiBroker, SelectionIsTheEntireReadScopeAndPaginationIsBounded) {
    MapDraft draft(MapDocument::parse(map).value(), "C:/private/source.map");
    Broker broker(draft, {0});
    ASSERT_TRUE(broker.valid());
    auto get = broker.dispatch(broker.envelope("get", "entity.get", {{"entityId", 0}}));
    EXPECT_EQ(get.value("result").toObject().value("orderedPairs").toArray().size(), 4);
    auto encoded = QJsonDocument(get).toJson();
    EXPECT_FALSE(encoded.contains("PRIVATE_TOKEN"));
    EXPECT_FALSE(encoded.contains("source.map"));
    EXPECT_EQ(error(broker.dispatch(broker.envelope("denied", "entity.get", {{"entityId", 1}}))),
              "PERMISSION_DENIED");
    auto list = broker.dispatch(broker.envelope("list", "entity.list", {{"cursor", 0}, {"limit", 1}}));
    EXPECT_EQ(list.value("result").toObject().value("entities").toArray().size(), 1);
    EXPECT_FALSE(list.value("result").toObject().value("truncated").toBool());
    EXPECT_EQ(
        error(broker.dispatch(broker.envelope("bad-list", "entity.list", {{"cursor", 0.5}, {"limit", 1}}))),
        "INVALID_PARAMS");
    EXPECT_EQ(
        error(broker.dispatch(broker.envelope("wide-list", "entity.list", {{"cursor", 0}, {"limit", 17}}))),
        "INVALID_PARAMS");
    EXPECT_TRUE(broker.dispatch(broker.envelope("describe", "map.describe")).contains("result"));
}
TEST(AiBroker, HostDiffExactDuplicateFieldCommitAndUndo) {
    MapDraft draft(MapDocument::parse(map).value());
    Broker broker(draft, {0});
    const auto response = propose(broker, draft, {op(draft, 0, 3, "updated second")});
    ASSERT_TRUE(response.contains("result")) << QJsonDocument(response).toJson().constData();
    const auto view = response.value("result").toObject();
    const auto diff = view.value("diff").toArray()[0].toObject();
    EXPECT_EQ(diff.value("before"), "second");
    EXPECT_EQ(diff.value("key"), "k");
    EXPECT_EQ(draft.document().originalBytes(), map);
    EXPECT_FALSE(draft.canUndo());
    const auto id = view.value("proposalId").toString(), digest = view.value("diffDigest").toString();
    EXPECT_EQ(error(broker.commitReviewed(id, "forged")), "PRECONDITION_FAILED");
    ASSERT_TRUE(broker.commitReviewed(id, digest).contains("result"));
    EXPECT_EQ(draft.revision(), 1);
    EXPECT_EQ(draft.firstValue(0, "k"), "first");
    EXPECT_EQ(draft.document().sha256(), view.value("afterHash").toString());
    EXPECT_TRUE(broker.commitReviewed(id, digest).contains("error"));
    EXPECT_EQ(draft.revision(), 1);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), map);
}
TEST(AiBroker, AtomicValidationRejectsBadLaterOperationAndDuplicateIdentity) {
    MapDraft draft(MapDocument::parse(map).value());
    Broker broker(draft, {0});
    auto good = op(draft, 0, 1, "1 2 11"), bad = op(draft, 0, 3, "bad\nvalue");
    EXPECT_EQ(error(propose(broker, draft, {good, bad}, "invalid")), "INVALID_OP");
    EXPECT_EQ(error(propose(broker, draft, {good, good}, "duplicate")), "INVALID_OP");
    auto stale = good;
    stale["expected"] = "wrong";
    EXPECT_EQ(error(propose(broker, draft, {stale}, "stale")), "PRECONDITION_FAILED");
    auto cross = op(draft, 1, 1, "new secret");
    EXPECT_EQ(error(propose(broker, draft, {good, cross}, "cross")), "PERMISSION_DENIED");
    auto unknown = good;
    unknown["op"] = "RunShell";
    EXPECT_EQ(error(propose(broker, draft, {unknown}, "unknown")), "INVALID_OP");
    EXPECT_EQ(draft.document().originalBytes(), map);
    EXPECT_EQ(draft.revision(), 0);
}
TEST(AiBroker, CredentialsVersionAndCommitMethodAreChecked) {
    MapDraft draft(MapDocument::parse(map).value());
    Broker broker(draft, {0});
    auto base = broker.envelope("request", "map.describe");
    for (const auto& key : {"capability", "documentId"}) {
        auto request = base;
        request[key] = "forged";
        EXPECT_EQ(error(broker.dispatch(request)), "PERMISSION_DENIED");
    }
    auto request = base;
    request["apiVersion"] = "9";
    EXPECT_EQ(error(broker.dispatch(request)), "INVALID_PARAMS");
    request = base;
    request["revision"] = "1";
    EXPECT_EQ(error(broker.dispatch(request)), "REVISION_CONFLICT");
    for (const auto& method : {"map.commit", "commit", "file.read", "shell.exec", "file.write"})
        EXPECT_EQ(error(broker.dispatch(broker.envelope(method, method))), "PERMISSION_DENIED");
    EXPECT_EQ(draft.document().originalBytes(), map);
}
TEST(AiBroker, RequestReplayIsIdempotentAndPayloadReuseIsRejected) {
    MapDraft draft(MapDocument::parse(map).value());
    Broker broker(draft, {0});
    auto request = broker.envelope("same", "map.propose", params(draft, {op(draft, 0, 1, "1 2 11")}));
    const auto first = broker.dispatch(request);
    ASSERT_TRUE(first.contains("result"));
    EXPECT_EQ(broker.dispatch(request), first);
    request["params"] = params(draft, {op(draft, 0, 1, "1 2 19")});
    EXPECT_EQ(error(broker.dispatch(request)), "REQUEST_ID_REUSED");
    const auto id = first.value("result").toObject().value("proposalId").toString();
    EXPECT_EQ(broker.dispatch(broker.envelope("diff", "map.diff", {{"proposalId", id}})).value("result"),
              first.value("result"));
    EXPECT_TRUE(
        broker.dispatch(broker.envelope("discard", "map.discard", {{"proposalId", id}})).contains("result"));
    EXPECT_EQ(error(broker.proposal(id)), "PROPOSAL_UNAVAILABLE");
    EXPECT_EQ(draft.revision(), 0);
}
TEST(AiBroker, ChangedDraftUndoRevocationAndExpiryInvalidateProposals) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(map).value());
        Broker broker(draft, {0}, mode == 3 ? 100 : 120000);
        const auto result = propose(broker, draft, {op(draft, 0, 1, "1 2 11")}).value("result").toObject();
        ASSERT_FALSE(result.isEmpty());
        QString expected;
        if (mode < 2) {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 3), "k", "manual"}}));
            if (mode == 1)
                ASSERT_TRUE(draft.undo());
            expected = "REVISION_CONFLICT";
        } else if (mode == 2) {
            broker.revoke();
            expected = "PERMISSION_DENIED";
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(110));
            expected = "EXPIRED";
        }
        const auto before = draft.document().sha256();
        EXPECT_EQ(error(broker.commitReviewed(result.value("proposalId").toString(),
                                              result.value("diffDigest").toString())),
                  expected);
        EXPECT_EQ(draft.document().sha256(), before);
    }
}
TEST(AiBroker, PreviewPreservesStableIdsAfterHistoryAndLegacyBytes) {
    QByteArray bytes = map;
    bytes.prepend(QByteArray("// legacy ") + QByteArray::fromHex("e9").front() + '\n');
    MapDraft draft(MapDocument::parse(bytes).value());
    ASSERT_TRUE(draft.apply(0, {{PairAction::Remove, 0, draft.pairId(0, 2), {}, {}}}));
    auto created = draft.createPoint(draft.revision(), {{"classname", "node"}, {"origin", "4 5 6"}});
    ASSERT_TRUE(created);
    const auto before = draft.document().originalBytes();
    Broker broker(draft, {created.value()});
    const auto view =
        propose(broker, draft, {op(draft, created.value(), 1, "4 5 14")}).value("result").toObject();
    ASSERT_FALSE(view.isEmpty());
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_TRUE(broker.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString())
                    .contains("result"));
    EXPECT_EQ(draft.firstValue(created.value(), "origin"), "4 5 14");
    EXPECT_TRUE(draft.document().originalBytes().contains(QByteArray::fromHex("e9").front()));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), before);
    Broker legacy(draft, {created.value()});
    EXPECT_EQ(error(propose(legacy, draft, {op(draft, created.value(), 1, QString::fromUtf8("中文"))})),
              "INVALID_OP");
}
TEST(AiBroker, BoundedRequestsProposalsAndNoOp) {
    MapDraft draft(MapDocument::parse(map).value());
    Broker broker(draft, {0});
    EXPECT_EQ(error(propose(broker, draft, {op(draft, 0, 1, "1 2 3")}, "noop")), "NO_CHANGE");
    QJsonArray many;
    for (int i = 0; i < 65; ++i)
        many.append(op(draft, 0, 1, "1 2 11"));
    EXPECT_EQ(error(propose(broker, draft, many, "many")), "LIMIT_EXCEEDED");
    for (int i = 0; i < 8; ++i)
        ASSERT_TRUE(propose(broker, draft, {op(draft, 0, 1, "1 2 11")}, QString::number(i)).contains("result"));
    EXPECT_EQ(error(propose(broker, draft, {op(draft, 0, 1, "1 2 11")}, "ninth")), "LIMIT_EXCEEDED");
    Broker queries(draft, {0});
    for (int i = 0; i < 64; ++i)
        ASSERT_TRUE(queries.dispatch(queries.envelope(QString::number(i), "map.describe")).contains("result"));
    EXPECT_EQ(error(queries.dispatch(queries.envelope("overflow", "map.describe"))), "LIMIT_EXCEEDED");
    Broker empty(draft, {}), duplicate(draft, {0, 0});
    EXPECT_FALSE(empty.valid());
    EXPECT_FALSE(duplicate.valid());
    EXPECT_EQ(draft.revision(), 0);
}
