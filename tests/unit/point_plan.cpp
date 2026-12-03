#include "services/ai/point_plan.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <gtest/gtest.h>
using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray original = "// retain\r\n{\"classname\" \"worldspawn\" \"private\" \"SECRET\"}\r\n";
PointFields point(QString cls = "info_target") { return {{"classname", cls}, {"origin", "1 2 3"}}; }
QJsonObject entity(QString id, QString cls = "info_target", QString target = {}) {
    QJsonArray fields{QJsonObject{{"key", "classname"}, {"value", cls}},
                      QJsonObject{{"key", "origin"}, {"value", "1 2 3"}}};
    QJsonArray links;
    if (!target.isEmpty())
        links.append(QJsonObject{{"key", "target"}, {"to", target}});
    return {{"localId", id}, {"fields", fields}, {"links", links}};
}
QJsonObject plan() {
    return {
        {"prefix", "group"},
        {"reason", "Synthetic explicit group"},
        {"entities", QJsonArray{entity("a", "info_target", "b"), entity("b", "info_teleport_destination")}}};
}
} // namespace
TEST(PointBatch, PreviewAndCommitUseStableIdsAndOneUndoWithOriginalBytesPreserved) {
    MapDraft draft(MapDocument::parse(original).value());
    int notifications = 0;
    draft.setHistorySink([&](quint64, const DraftSnapshot&, const DraftSnapshot&) { ++notifications; });
    const QList<PointFields> points{point(), point("info_teleport_destination")};
    const auto preview = draft.previewPoints(0, points);
    ASSERT_TRUE(preview);
    EXPECT_EQ(draft.revision(), 0);
    EXPECT_EQ(notifications, 0);
    EXPECT_FALSE(draft.canUndo());
    EXPECT_TRUE(preview.value()->document().originalBytes().startsWith(original));
    EXPECT_EQ(preview.value()->revision(), 1);
    const auto applied = draft.createPoints(0, points);
    ASSERT_TRUE(applied);
    ASSERT_EQ(applied.value().size(), 2);
    EXPECT_EQ(draft.revision(), 1);
    EXPECT_EQ(notifications, 1);
    EXPECT_EQ(draft.document().sha256(), preview.value()->document().sha256());
    EXPECT_EQ(draft.pairId(applied.value()[1], 0), preview.value()->pairId(applied.value()[1], 0));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), original);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.document().sha256(), preview.value()->document().sha256());
    EXPECT_EQ(draft.entityIdAt(2), applied.value()[1]);
}
TEST(PointBatch, InvalidLaterPointRejectsWholeBatchWithoutConsumingIdsOrNotifications) {
    MapDraft draft(MapDocument::parse(original).value());
    auto bad = point();
    bad.append(QPair<QString, QString>{"message", "unsafe\"value"});
    EXPECT_FALSE(draft.createPoints(0, {point(), bad}));
    EXPECT_EQ(draft.document().originalBytes(), original);
    EXPECT_EQ(draft.revision(), 0);
    EXPECT_FALSE(draft.canUndo());
    const auto good = draft.createPoints(0, {point()});
    ASSERT_TRUE(good);
    EXPECT_EQ(good.value()[0], 1);
    EXPECT_EQ(draft.pairId(1, 0), 3);
}
TEST(PointBatch, LimitsDamagedBoundaryAndEncodingFailBeforePublishing) {
    MapDraft draft(MapDocument::parse(original).value());
    EXPECT_FALSE(draft.createPoints(0, {}));
    QList<PointFields> many;
    for (int i = 0; i < 9; ++i)
        many.append(point());
    EXPECT_FALSE(draft.previewPoints(0, many));
    auto fields = point();
    for (int i = 0; i < 31; ++i)
        fields.append({QString::number(i), "x"});
    EXPECT_FALSE(draft.createPoints(0, {fields}));
    auto huge = point();
    huge.append({"message", QString(4097, 'x')});
    EXPECT_FALSE(draft.createPoints(0, {huge}));
    MapDraft damaged(MapDocument::parse("{\"classname\" \"worldspawn\"").value());
    EXPECT_FALSE(damaged.createPoints(0, {point()}));
    MapDraft latin(
        MapDocument::parse(QByteArray("// ") + QByteArray::fromHex("e9") + "\n{\"classname\" \"worldspawn\"}").value());
    auto unicode = point();
    unicode.append({"message", QString::fromUtf8("中文")});
    EXPECT_FALSE(latin.createPoints(0, {point(), unicode}));
    EXPECT_EQ(latin.revision(), 0);
}
TEST(PointBatch, AbandonedIdsAreNotReusedAndStaleBatchCannotCommit) {
    MapDraft draft(MapDocument::parse(original).value());
    const auto first = draft.createPoints(0, {point(), point()});
    ASSERT_TRUE(first);
    ASSERT_TRUE(draft.undo());
    EXPECT_FALSE(draft.createPoints(0, {point()}));
    const auto preview = draft.previewPoints(2, {point()});
    ASSERT_TRUE(preview);
    EXPECT_EQ(preview.value()->entityIdAt(1), 3);
    const auto second = draft.createPoints(2, {point()});
    ASSERT_TRUE(second);
    EXPECT_EQ(second.value()[0], 3);
    EXPECT_GT(draft.pairId(3, 0), 6);
    EXPECT_FALSE(draft.canRedo());
    const auto later = draft.previewPoints(draft.revision(), {point()});
    ASSERT_TRUE(later);
    // Existing fields keep their identity in the disposable draft's own change list too.
    ASSERT_EQ(later.value()->changes().size(), 2);
    for (const auto& change : later.value()->changes())
        EXPECT_EQ(change.entityId, 4);
}
TEST(PointPlan, LocalLinksHostNamesExactReviewAndRealPostCommitCheck) {
    MapDraft draft(MapDocument::parse(original).value());
    PointPlan session(draft);
    const auto proposed = session.propose(plan());
    ASSERT_TRUE(proposed) << proposed.error().message.toStdString();
    const auto view = proposed.value();
    EXPECT_EQ(draft.revision(), 0);
    EXPECT_EQ(view.value("evidenceKind"), "manual_point_plan");
    EXPECT_FALSE(QJsonDocument(view).toJson().contains("SECRET"));
    EXPECT_EQ(view.value("entities").toArray().size(), 2);
    EXPECT_FALSE(session.propose(plan()));
    EXPECT_FALSE(session.commitReviewed(view.value("proposalId").toString(), "wrong", true));
    const auto ack =
        session.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString(), false);
    ASSERT_FALSE(ack);
    EXPECT_EQ(ack.error().code, "WARNING_ACKNOWLEDGEMENT_REQUIRED");
    const auto result =
        session.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString(), true);
    ASSERT_TRUE(result);
    EXPECT_EQ(draft.firstValue(1, "targetname"), "group_a");
    EXPECT_EQ(draft.firstValue(1, "target"), "group_b");
    EXPECT_EQ(draft.firstValue(2, "targetname"), "group_b");
    const auto post = result.value().value("postCheck").toObject();
    EXPECT_EQ(post.value("revision"), "1");
    EXPECT_EQ(post.value("inputHash"), draft.document().sha256());
    EXPECT_EQ(post.value("evidence").toObject().value("documentId"),
              draft.documentId().toString(QUuid::WithoutBraces));
    EXPECT_FALSE(
        session.commitReviewed(view.value("proposalId").toString(), view.value("diffDigest").toString(), true));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), original);
}
TEST(PointPlan, ExistingDefinitionsAndUnresolvedReferencesReserveNamesCaseInsensitively) {
    for (const auto& field : {"targetname", "target", "master", "killtarget"}) {
        const auto bytes = original + "{\"" + field + "\" \"GROUP_B\"}";
        MapDraft draft(MapDocument::parse(bytes).value());
        PointPlan session(draft);
        const auto result = session.propose(plan());
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, "NAME_CONFLICT");
        EXPECT_EQ(draft.document().originalBytes(), bytes);
    }
}
TEST(PointPlan, RejectsUnknownSolidClassesInvalidCoordinatesAndRawReferences) {
    for (int mode = 0; mode < 9; ++mode) {
        MapDraft draft(MapDocument::parse(original).value());
        PointPlan session(draft);
        auto request = plan();
        auto entities = request.value("entities").toArray();
        auto item = entities[0].toObject();
        auto fields = item.value("fields").toArray();
        if (mode == 0)
            fields[0] = QJsonObject{{"key", "classname"}, {"value", "func_door"}};
        if (mode == 1)
            fields[1] = QJsonObject{{"key", "origin"}, {"value", "nan 0 0"}};
        if (mode == 2)
            fields.append(QJsonObject{{"key", "targetname"}, {"value", "injected"}});
        if (mode == 3)
            fields.append(QJsonObject{{"key", "target"}, {"value", ""}});
        if (mode == 4)
            fields.append(QJsonObject{{"key", "origin"}, {"value", "0 0 0"}});
        if (mode == 5)
            fields.append(QJsonObject{{"key", "unsupported"}, {"value", "value"}});
        if (mode == 6)
            item["links"] = QJsonArray{QJsonObject{{"key", "target"}, {"to", "outside"}}};
        if (mode == 7)
            item["brushes"] = QJsonArray{};
        if (mode == 8)
            fields[0] = QJsonObject{{"key", "classname"}, {"value", "worldspawn"}};
        item["fields"] = fields;
        entities[0] = item;
        request["entities"] = entities;
        EXPECT_FALSE(session.propose(request)) << mode;
        EXPECT_EQ(draft.revision(), 0);
    }
}
TEST(PointPlan, FgdTypesAndFrozenAssetEvidenceDoNotImplyResourceOrGameplayValidation) {
    const auto catalog =
        FgdCatalog::parse("@PointClass = marker [ count(integer) model(sprite) ]\n@SolidClass = info_target []")
            .value();
    MapDraft draft(MapDocument::parse(original).value());
    assets::Index index;
    index.mapHash = draft.document().sha256();
    PointPlan session(draft, {catalog, index});
    EXPECT_FALSE(session.pointClasses().contains("info_target"));
    auto item = entity("marker", "marker");
    auto fields = item.value("fields").toArray();
    fields.append(QJsonObject{{"key", "count"}, {"value", "bad"}});
    fields.append(QJsonObject{{"key", "model"}, {"value", "missing.spr"}});
    item["fields"] = fields;
    auto request = plan();
    request["entities"] = QJsonArray{item};
    const auto bad = session.propose(request);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, "SEMANTIC_REJECTED");
    fields[2] = QJsonObject{{"key", "count"}, {"value", "3"}};
    item["fields"] = fields;
    request["entities"] = QJsonArray{item};
    const auto good = session.propose(request);
    ASSERT_TRUE(good);
    EXPECT_EQ(good.value().value("candidateChecks").toObject().value("assetState"), "Stale");
    EXPECT_FALSE(good.value().value("candidateChecks").toObject().value("findings").toArray().isEmpty());
}
TEST(PointPlan, ExpiryRevocationAndConcurrentEditsPreventStaleCreation) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(original).value());
        PointPlan session(draft, {}, mode == 0 ? 0 : 120000);
        if (mode == 0) {
            EXPECT_FALSE(session.propose(plan()));
            continue;
        }
        const auto proposal = session.propose(plan());
        ASSERT_TRUE(proposal);
        if (mode == 1)
            session.revoke();
        else
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "private", "changed"}}));
        const auto view = proposal.value();
        EXPECT_FALSE(session.commitReviewed(view.value("proposalId").toString(),
                                            view.value("diffDigest").toString(), true));
        EXPECT_EQ(draft.document().entities().size(), 1);
    }
}
TEST(PointPlan, ExactPayloadAndEntityBudgetsRejectPartialOrAmbiguousPlans) {
    for (int mode = 0; mode < 7; ++mode) {
        MapDraft draft(MapDocument::parse(original).value());
        PointPlan session(draft);
        auto request = plan();
        auto entities = request.value("entities").toArray();
        if (mode == 0)
            request["prefix"] = "../path";
        if (mode == 1)
            entities = QJsonArray{};
        if (mode == 2)
            entities[1] = entities[0];
        if (mode == 3)
            for (int i = 2; i < 9; ++i)
                entities.append(entity(QString("p%1").arg(i)));
        if (mode == 4)
            request["commit"] = true;
        if (mode == 5)
            request["reason"] = QString(513, 'x');
        if (mode == 6) {
            auto item = entities[1].toObject();
            item["localId"] = "A";
            entities[1] = item;
        }
        request["entities"] = entities;
        EXPECT_FALSE(session.propose(request)) << mode;
        EXPECT_EQ(draft.revision(), 0);
    }
}
