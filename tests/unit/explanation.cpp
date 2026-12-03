#include "services/ai/explanation.h"
#include "services/ai/broker.h"
#include <QJsonDocument>
#include <algorithm>
#include <gtest/gtest.h>

using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray sample = "{\"classname\" \"info_target\" \"origin\" \"bad\" \"target\" \"missing\" "
                          "\"model\" \"unknown.spr\" \"private\" \"NOT_SELECTED_FIELD\"}"
                          "{\"classname\" \"info_target\" \"origin\" \"1 2 3\"}";
QStringList ids(const QJsonObject& evidence) {
    QStringList result;
    for (const auto& value : evidence.value("findings").toArray())
        result.append(value.toObject().value("findingId").toString());
    return result;
}
QJsonObject answer(const QJsonObject& context) {
    QJsonArray items;
    for (const auto& value : context.value("findings").toArray())
        items.append(QJsonObject{{"findingId", value.toObject().value("findingId")},
                                 {"explanation", "模型推测，不代表运行时验证。"},
                                 {"nextCheck", "人工核对字段。"}});
    return {{"evidenceHash", context.value("evidenceHash")}, {"items", items}};
}
} // namespace
TEST(Explanation, RuleGuidePreservesOriginalFindingsAndDoesNotEquateUnknownWithMissing) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    const auto evidence = broker.sharedEvidence();
    const auto before = QJsonDocument(evidence).toJson();
    const auto rows = ruleGuidance(evidence);
    ASSERT_EQ(rows.size(), 3);
    bool unverified = false, missing = false;
    for (int i = 0; i < rows.size(); ++i) {
        const auto row = rows[i].toObject(), finding = row.value("finding").toObject();
        EXPECT_EQ(finding, evidence.value("findings").toArray()[i].toObject());
        EXPECT_EQ(row.value("evidenceKind"), "rule_guidance");
        EXPECT_FALSE(row.value("nextCheck").toString().isEmpty());
        if (finding.value("rule") == "asset.unverified") {
            unverified = true;
            EXPECT_TRUE(row.value("explanation").toString().contains("未验证不等于资源缺失"));
        }
        if (finding.value("rule") == "reference.missing") {
            missing = true;
            EXPECT_TRUE(row.value("explanation").toString().contains("不证明"));
        }
    }
    EXPECT_TRUE(unverified && missing);
    EXPECT_EQ(QJsonDocument(evidence).toJson(), before);
    EXPECT_EQ(draft.document().originalBytes(), sample);
    auto future = evidence;
    auto finding = rows[0].toObject().value("finding").toObject();
    finding["rule"] = "future.rule";
    future["findings"] = QJsonArray{finding};
    EXPECT_TRUE(
        ruleGuidance(future)[0].toObject().value("explanation").toString().contains("没有该规则的专用解释"));
}
TEST(Explanation, ContextIncludesOnlyRequestedDiagnosticsAndExactFieldsInStableOrder) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0, 1});
    const auto evidence = broker.sharedEvidence();
    const auto selected = ids(evidence);
    ASSERT_EQ(selected.size(), 3);
    const auto single = explanationContext(evidence, broker.context(), {selected[0]});
    ASSERT_TRUE(single);
    EXPECT_EQ(single.value().value("findings").toArray().size(), 1);
    EXPECT_EQ(single.value().value("fields").toArray().size(), 1);
    const auto bytes = QJsonDocument(single.value()).toJson();
    EXPECT_FALSE(bytes.contains("NOT_SELECTED_FIELD"));
    EXPECT_FALSE(bytes.contains("unknown.spr"));
    EXPECT_FALSE(bytes.contains("1 2 3"));
    auto reversed = selected;
    std::reverse(reversed.begin(), reversed.end());
    EXPECT_EQ(explanationContext(evidence, broker.context(), selected).value(),
              explanationContext(evidence, broker.context(), reversed).value());
}
TEST(Explanation, SelectionLimitsDuplicatesUnknownIdsAndMissingLocationsReject) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    const auto evidence = broker.sharedEvidence();
    const auto id = ids(evidence)[0];
    QStringList many;
    for (int i = 0; i < 17; ++i)
        many.append(id);
    for (const auto& selection : QList<QStringList>{{}, {id, id}, {"forged"}, many})
        EXPECT_FALSE(explanationContext(evidence, broker.context(), selection));
    EXPECT_FALSE(explanationContext(evidence, {}, {id}));
    EXPECT_EQ(draft.revision(), 0);
}
TEST(Explanation, WrongHashOmissionsDuplicatesForgedCitationsAndWritePropertiesReject) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    const auto context =
        explanationContext(broker.sharedEvidence(), broker.context(), ids(broker.sharedEvidence())).value();
    for (int mode = 0; mode < 11; ++mode) {
        auto output = answer(context);
        auto items = output.value("items").toArray();
        auto item = items[0].toObject();
        if (mode == 0)
            output["evidenceHash"] = "forged";
        if (mode == 1)
            output["ops"] = QJsonArray{};
        if (mode == 2)
            item["severity"] = "OK";
        if (mode == 3)
            item["findingId"] = "outside-selection";
        if (mode == 4)
            item["explanation"] = QString(1025, 'x');
        if (mode == 5)
            item["nextCheck"] = QString(513, 'x');
        if (mode == 6)
            item["explanation"] = "  ";
        if (mode == 7)
            item["explanation"] = QString(QChar(0));
        if (mode == 8)
            item["nextCheck"] = 123;
        items[0] = item;
        if (mode == 9)
            items.removeLast();
        if (mode == 10)
            items[1] = items[0];
        output["items"] = items;
        EXPECT_FALSE(validateExplanation(context, output, {})) << mode;
    }
    EXPECT_EQ(draft.document().originalBytes(), sample);
}
TEST(Explanation, ValidNotesRetainHostSeverityLocationAndAreAlwaysHypotheses) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    const auto context =
        explanationContext(broker.sharedEvidence(), broker.context(), ids(broker.sharedEvidence())).value();
    auto output = answer(context);
    auto items = output.value("items").toArray();
    auto item = items[0].toObject();
    item["explanation"] = "<b>unverified</b>";
    items[0] = item;
    const QJsonValue first = items[0];
    items[0] = items[2];
    items[2] = first;
    output["items"] = items;
    const QJsonObject provider{{"model", "fake"}, {"endpoint", "loopback"}, {"requestHash", "hash"}};
    auto checked = validateExplanation(context, output, provider);
    ASSERT_TRUE(checked);
    EXPECT_EQ(checked.value().value("provider").toObject(), provider);
    EXPECT_EQ(checked.value().value("evidenceKind"), "ai_hypothesis");
    const auto resultItems = checked.value().value("items").toArray();
    for (int i = 0; i < resultItems.size(); ++i) {
        EXPECT_EQ(resultItems[i].toObject().value("finding"), context.value("findings").toArray()[i]);
        EXPECT_EQ(resultItems[i].toObject().value("evidenceKind"), "ai_hypothesis");
    }
    EXPECT_EQ(resultItems[0].toObject().value("explanation"), "<b>unverified</b>");
    EXPECT_FALSE(checked.value().contains("proposalId"));
}
TEST(Explanation, EvidenceHashChangesWithDraftSchemaAndAssetFingerprint) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    const auto evidence = broker.sharedEvidence();
    const auto selected = ids(evidence);
    const auto original = explanationContext(evidence, broker.context(), selected).value();
    for (const auto* key : {"revision", "inputHash", "schemaHash", "assetFingerprint", "assetState"}) {
        auto changed = evidence;
        changed[key] = "changed";
        auto context = explanationContext(changed, broker.context(), selected);
        ASSERT_TRUE(context);
        EXPECT_NE(context.value().value("evidenceHash"), original.value("evidenceHash"));
        EXPECT_FALSE(validateExplanation(context.value(), answer(original), {}));
    }
}
