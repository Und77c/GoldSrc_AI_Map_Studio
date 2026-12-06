#include "services/qa/qa.h"
#include "tests/fixtures/synthetic.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <algorithm>
#include <gtest/gtest.h>

using namespace gams;

TEST(EntityQA, OrderedFieldsUnknownClassAndByteIdentity) {
    auto bytes = fixture::bspWithEntities(R"({"classname" "custom_mod" "k" "one" "k" "two" "empty" ""})");
    auto parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    const auto& b = parsed.value();
    EXPECT_EQ(b.sha256,
              QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
    ASSERT_EQ(b.entityRecords.size(), 1);
    const auto& entity = b.entityRecords.first();
    EXPECT_EQ(entity.classname, "custom_mod");
    ASSERT_EQ(entity.fields.size(), 4);
    EXPECT_EQ(entity.fields[1].key, entity.fields[2].key);
    EXPECT_EQ(entity.fields[1].value, "one");
    EXPECT_EQ(entity.fields[2].value, "two");
    EXPECT_TRUE(entity.fields[3].value.isEmpty());
    bytes.append(' ');
    auto other = inspectBsp(bytes);
    ASSERT_TRUE(other);
    EXPECT_NE(b.sha256, other.value().sha256);
}

TEST(EntityQA, ForwardBackwardFanoutDuplicateDefinitionsAndDynamicNames) {
    auto parsed = inspectBsp(fixture::bspWithEntities(R"(
        {"targetname" "A" "targetname" "A" "target" "B" "master" "none" "killtarget" "!activator"}
        {"targetname" "B" "target" "A"}
        {"targetname" "B" "killtarget" "A" "target" ""}
    )"));
    ASSERT_TRUE(parsed);
    const auto& b = parsed.value();
    EXPECT_EQ(b.targetDefinitions.value("A"), QList<int>({0}));
    EXPECT_EQ(b.targetDefinitions.value("B"), QList<int>({1, 2}));
    ASSERT_EQ(b.unresolvedTargets.size(), 1);
    EXPECT_EQ(b.unresolvedTargets.first().key, "master");
    auto report = evaluate(parsed);
    auto graph = report.stats.value("entity_qa").toObject();
    auto records = graph.value("records").toArray();
    ASSERT_EQ(records.size(), 3);
    auto fields = [&](int i) { return records.at(i).toObject().value("pairs").toArray(); };
    EXPECT_EQ(fields(0).at(2).toArray().at(2).toString(), "multiple");
    EXPECT_EQ(fields(0).at(3).toArray().at(2).toString(), "missing");
    EXPECT_EQ(fields(0).at(4).toArray().at(2).toString(), "dynamic");
    EXPECT_EQ(fields(1).at(1).toArray().at(2).toString(), "resolved");
    EXPECT_EQ(fields(2).at(1).toArray().at(2).toString(), "resolved");
    EXPECT_EQ(fields(2).at(2).toArray().size(), 2);
    const auto target = std::find_if(report.items.cbegin(), report.items.cend(),
                                     [](const auto& item) { return item.rule_id == "bsp.entity_target"; });
    ASSERT_NE(target, report.items.cend());
    EXPECT_EQ(target->location, "Entities[0].master");
    EXPECT_EQ(target->severity, "WARNING");
}

TEST(EntityQA, RejectsMalformedDataAndPreservesFatalCodes) {
    for (auto text : {QByteArray("{\"a\"}"), QByteArray("{\"a\" \"b\""), QByteArray("{}\0{}", 5)}) {
        auto r = inspectBsp(fixture::bspWithEntities(text));
        ASSERT_FALSE(r);
        EXPECT_EQ(r.error().code, "bsp.entities");
    }
    auto noNul = fixture::bspWithEntities("{}");
    noNul.back() = ' ';
    auto badEnd = inspectBsp(noNul);
    ASSERT_FALSE(badEnd);
    EXPECT_EQ(badEnd.error().code, "bsp.entities");
    auto badModel = inspectBsp(fixture::bspWithEntities(R"({"model" "*1"})"));
    ASSERT_FALSE(badModel);
    EXPECT_EQ(badModel.error().code, "bsp.entity_model");
    EXPECT_EQ(evaluate(badModel).items.first().severity, "FATAL");
    auto bytes = fixture::bspWithEntities("{}");
    fixture::put(bytes, 4, INT32_MAX);
    auto bounds = inspectBsp(bytes);
    ASSERT_FALSE(bounds);
    EXPECT_EQ(bounds.error().code, "bsp.bounds");
    EXPECT_FALSE(evaluate(bounds).stats.contains("entity_qa"));
}

TEST(EntityQA, LargeSharedFanoutStaysLinearInReport) {
    constexpr int count = 4096;
    auto parsed =
        inspectBsp(fixture::bspWithEntities(QByteArray(R"({"targetname" "x" "target" "x"})").repeated(count)));
    ASSERT_TRUE(parsed);
    EXPECT_EQ(parsed.value().targetDefinitions.value("x").size(), count);
    auto report = evaluate(parsed);
    const auto graph = report.stats.value("entity_qa").toObject();
    EXPECT_EQ(graph.value("records").toArray().size(), count);
    EXPECT_EQ(graph.value("definitions").toObject().value("x").toArray().size(), count);
    EXPECT_LT(QJsonDocument(graph).toJson(QJsonDocument::Compact).size(), count * 160);
}

TEST(EntityQA, ResourceBudgetsAtAndBeyondBoundaries) {
    using namespace entityBudget;
    const QByteArray field = "\"k\" \"v\" ";
    const auto block = "{" + field.repeated(perEntity) + "}";
    EXPECT_TRUE(inspectBsp(fixture::bspWithEntities(block.repeated(pairs / perEntity))));
    EXPECT_TRUE(inspectBsp(fixture::bspWithEntities(QByteArray("{}").repeated(entities))));
    const auto refs = "{" + QByteArray("\"target\" \"!a\" ").repeated(perEntity) + "}";
    EXPECT_TRUE(inspectBsp(fixture::bspWithEntities(refs.repeated(references / perEntity))));
    const auto token = QByteArray(tokenBytes, 'a');
    EXPECT_TRUE(inspectBsp(fixture::bspWithEntities("{\"k\" \"" + token + "\"}")));
    for (const auto& input : QList<QByteArray>{
             QByteArray(bytes, ' '), QByteArray("{}").repeated(entities + 1),
             "{" + field.repeated(perEntity + 1) + "}", block.repeated(pairs / perEntity) + "{" + field + "}",
             refs.repeated(references / perEntity) + "{\"target\" \"a\"}", "{\"k\" \"" + token + "a\"}"}) {
        auto result = inspectBsp(fixture::bspWithEntities(input));
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, "bsp.entity_budget");
        EXPECT_EQ(evaluate(result).items.first().severity, "FATAL");
    }
}

TEST(EntityQA, ExportJsonAndEscapedHtml) {
    auto bytes = fixture::bspWithEntities(R"(
        {"classname" "worldspawn"}
        {"classname" "<custom>" "targetname" "start" "target" "x" "master" "missing" "killtarget" "!activator"}
        {"classname" "info_target" "targetname" "x" "targetname" "x" "target" "start"}
        {"classname" "info_target" "targetname" "x"}
    )");
    QTemporaryDir dir(QDir::temp().filePath("gams-entity-XXXXXX"));
    ASSERT_TRUE(dir.isValid());
    ASSERT_TRUE(writeFile(dir.filePath("entity-demo.bsp"), bytes));
    auto report = evaluate(readBsp(dir.filePath("entity-demo.bsp")));
    ASSERT_FALSE(report.failed());
    ASSERT_TRUE(report.save(dir.path()));
    QFile json(dir.filePath("qa.json")), html(dir.filePath("qa.html"));
    ASSERT_TRUE(json.open(QIODevice::ReadOnly));
    ASSERT_TRUE(html.open(QIODevice::ReadOnly));
    auto root = QJsonDocument::fromJson(json.readAll()).object();
    EXPECT_EQ(root.value("schema_version").toInt(), 1);
    auto graph = root.value("statistics").toObject().value("entity_qa").toObject();
    auto page = html.readAll();
    EXPECT_TRUE(page.contains(graph.value("bsp_sha256").toString().toLatin1()));
    EXPECT_TRUE(page.contains("&lt;custom&gt;"));
    EXPECT_FALSE(page.contains("<custom>"));
    EXPECT_TRUE(page.contains("href='#entity-1'"));
    EXPECT_TRUE(page.contains("resolved"));
    if (qEnvironmentVariableIsSet("GAMS_KEEP_ENTITY_FIXTURE")) {
        dir.setAutoRemove(false);
        std::cout << "Entity QA sample: " << dir.path().toStdString() << '\n';
    }
}
