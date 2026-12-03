#include "services/qa/qa.h"
#include "tests/fixtures/synthetic.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <gtest/gtest.h>
using namespace gams;
TEST(Qa, JsonContractAndHtmlEscaping) {
    auto report = evaluate(inspectBsp(fixture::bsp()));
    ASSERT_FALSE(report.failed());
    EXPECT_EQ(report.stats["lumps"].toArray().size(), 15);
    report.items.append({"test", "ERROR", "<script>", "&x", "fix"});
    ASSERT_TRUE(report.failed());
    QTemporaryDir dir;
    ASSERT_TRUE(report.save(dir.path()));
    QFile json(dir.filePath("qa.json")), html(dir.filePath("qa.html"));
    ASSERT_TRUE(json.open(QIODevice::ReadOnly));
    ASSERT_TRUE(html.open(QIODevice::ReadOnly));
    auto items = QJsonDocument::fromJson(json.readAll())["items"].toArray();
    ASSERT_GE(items.size(), 3);
    for (const auto& v : items)
        for (auto k : {"rule_id", "severity", "description", "location", "suggestion"})
            EXPECT_TRUE(v.toObject()[k].isString());
    auto page = html.readAll();
    EXPECT_TRUE(page.contains("&lt;script&gt;"));
    EXPECT_FALSE(page.contains("<script>"));
}
TEST(Qa, InvalidAndEmptyWorld) {
    EXPECT_TRUE(evaluate(inspectBsp({})).failed());
    QByteArray data(124, 0);
    fixture::put(data, 0, 30);
    EXPECT_TRUE(evaluate(inspectBsp(data)).failed());
}
TEST(Qa, ReportLanguagesPreserveFindingEvidence) {
    const auto report = evaluate(inspectBsp(fixture::bsp()));
    for (const auto& [language, heading] : QList<QPair<ReportLanguage, QString>>{
             {ReportLanguage::Russian, "Отчёт о проверке BSP"}, {ReportLanguage::Japanese, "BSP 検査レポート"},
             {ReportLanguage::Korean, "BSP 검사 보고서"}}) {
        const auto page = report.html(true, language);
        EXPECT_TRUE(page.contains(heading));
        EXPECT_TRUE(page.contains("bsp.structure"));
        EXPECT_TRUE(page.contains(report.items.first().description.toHtmlEscaped()));
    }
}
