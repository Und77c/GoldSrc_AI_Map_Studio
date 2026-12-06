#include "apps/desktop/window.h"
#include "services/compiler/bsp_capacity.h"
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

namespace gams {
namespace {
constexpr auto classicHeader = "Object names  Objects/Maxobjs  Memory / Maxmem  Fullness\n";

void checkDialog(Window& window, const std::function<void(const QTableWidget&, const QString&)>& check) {
    auto* open = window.findChild<QPushButton*>("viewBspCapacities");
    ASSERT_TRUE(open && open->isEnabled());
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { dialog->reject(); });
        auto* table = dialog->findChild<QTableWidget*>("bspCapacityTable");
        auto* source = dialog->findChild<QLabel*>("capacitySource");
        ASSERT_TRUE(table && source);
        ASSERT_TRUE(QTest::qWaitFor([&] { return source->text() != uiText("正在读取编译日志…"); }));
        check(*table, source->text());
    });
    open->click();
}

TEST(HistoryCapacity, SelectionUsesLastReportedStageAndClearsForLogWithoutChart) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QDir dir(root.path());
    ASSERT_TRUE(dir.mkdir("A") && dir.mkdir("B"));
    const QByteArray log = QByteArray("RAD stdout | ") + classicHeader +
        "RAD stdout | lightdata [variable] 0/200 (0.0%)\n"
        "VIS stderr | " + classicHeader +
        "VIS stderr | edges 3/5000 12/20000 (0.1%)\n"
        "VIS stdout | progress 100%\n"
        "VIS stderr | * worldfaces 4/6500 0/0 (0.1%)\n"
        "VIS stderr | lightdata [variable] 14/200 (7.0%)\n"
        "VIS stderr | texdata [variable] 0/300 (0.0%)\n"
        "VIS stderr | === Total BSP file data space used: 999 bytes ===\n";
    ASSERT_TRUE(writeFile(dir.filePath("A/build.log"), log));
    ASSERT_TRUE(writeFile(dir.filePath("B/build.log"), "RAD stdout | clipnodes 30/32767 240/262136 (0.1%)\n"));
    Window window;
    auto* history = window.findChild<QListWidget*>("history");
    auto* open = window.findChild<QPushButton*>("viewBspCapacities");
    ASSERT_TRUE(history && open);
    auto* a = new QListWidgetItem("A", history);
    a->setData(Qt::UserRole, dir.filePath("A"));
    auto* b = new QListWidgetItem("B", history);
    b->setData(Qt::UserRole, dir.filePath("B"));
    history->clearSelection();
    EXPECT_FALSE(open->isEnabled());
    a->setSelected(true);
    checkDialog(window, [&](const QTableWidget& table, const QString& source) {
        EXPECT_EQ(source, "VIS · build.log");
        ASSERT_EQ(table.rowCount(), 4);
        const QStringList names{"lightdata", "worldfaces", "edges", "texdata"};
        for (int i = 0; i < names.size(); ++i) EXPECT_EQ(table.item(i, 0)->text(), names[i]);
        EXPECT_EQ(table.item(0, 1)->text(), uiText("字节"));
        EXPECT_EQ(table.item(0, 2)->text(), "14");
        EXPECT_EQ(table.item(0, 4)->text(), "186");
        EXPECT_EQ(table.item(1, 1)->text(), uiText("个"));
        EXPECT_EQ(table.item(1, 4)->text(), "6496");
        EXPECT_EQ(table.item(3, 4)->text(), "300");
    });
    b->setSelected(true);
    EXPECT_FALSE(open->isEnabled());
    a->setSelected(false);
    checkDialog(window, [&](const QTableWidget& table, const QString& source) {
        EXPECT_EQ(table.rowCount(), 0);
        EXPECT_EQ(source, uiText("未报告"));
    });
}

TEST(HistoryCapacity, FullStageLogPreservesRoundedBytePrecision) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    ASSERT_TRUE(writeFile(root.filePath("build.log"), "RAD stdout | bsp usage (rows over 15% full; the full chart is in the logfile):\n"
        "RAD stdout | lightdata 1.5 KB / 48.00 MB (0.0%)\n"));
    ASSERT_TRUE(writeFile(root.filePath("level.rad.log"), "bsp usage (full chart):\n"
        "clipnodes 30 / 32,767 (0.1%)\n* lightmap atlas 1 / 64 (1.6%)\n"
        "lightdata 1.5 KB / 48.00 MB (0.0%)\nvisdata 3 bytes / 8.00 MB (0.0%)\n"));
    const auto report = readBuildCapacities(root.path());
    ASSERT_EQ(report.rows.size(), 4);
    EXPECT_EQ(report.log, "level.rad.log");
    EXPECT_EQ(report.rows[0].name, "lightmap atlas");
    EXPECT_EQ(report.rows[1].limit, 32767);
    EXPECT_EQ(report.rows[2].used, 1536);
    EXPECT_TRUE(report.rows[2].approximateUsed);
    EXPECT_TRUE(report.rows[2].approximateLimit);
    EXPECT_EQ(report.rows[3].used, 3);
    EXPECT_FALSE(report.rows[3].approximateUsed);
}

TEST(HistoryCapacity, StageOnlyArchiveFollowsRecordedOrder) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    ASSERT_TRUE(writeFile(root.filePath("manifest.json"), R"({"stages":[{"stage":"RAD"},{"stage":"VIS"}]})"));
    const QByteArray header(classicHeader);
    ASSERT_TRUE(writeFile(root.filePath("RAD.stdout.log"), header + "faces 4/10 80/200 (40%)\n"));
    ASSERT_TRUE(writeFile(root.filePath("VIS.stderr.log"), header + "faces 6/10 120/200 (60%)\n"));
    const auto report = readBuildCapacities(root.path());
    ASSERT_EQ(report.rows.size(), 1);
    EXPECT_EQ(report.log, "VIS.stderr.log");
    EXPECT_EQ(report.rows.front().used, 6);
    ASSERT_TRUE(writeFile(root.filePath("VIS.stderr.log"), "VIS completed\n"));
    EXPECT_EQ(readBuildCapacities(root.path()).stage, "RAD");
}

TEST(HistoryCapacity, CompiledThreeRegionChainMatchesBspLumps) {
    const auto tools = qEnvironmentVariable("GAMS_VIS_TEST_SDHLT");
    if (tools.isEmpty()) GTEST_SKIP() << "Optional local SDHLT synthetic map run";
    QTemporaryDir root(QStringLiteral(GAMS_SOURCE_DIR "/build_qa/gams-history-capacity-XXXXXX"));
    ASSERT_TRUE(root.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    BuildRequest request;
    request.project.root = root.path();
    request.project.map = root.filePath("room.map");
    const auto wad = root.filePath("grid.wad");
    ASSERT_TRUE(QFile::copy(fixtures + "vis-region-chain.map", request.project.map));
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", wad));
    request.project.wads = {wad};
    request.toolDirectory = tools;
    request.options.threads = 2;
    request.options.fullVis = true;
    auto backend = adapterFor(Family::SDHLT);
    backend->architecture = ToolArchitecture::X64;
    auto built = build(request, *backend);
    ASSERT_EQ(built.status, "succeeded") << built.directory.toStdString();
    if (qEnvironmentVariableIsSet("GAMS_KEEP_VIS_SAMPLE")) {
        root.setAutoRemove(false);
        RecordProperty("archive", built.directory.toStdString());
    }
    const auto bsp = readBsp(QDir(built.directory).filePath("level.bsp"));
    ASSERT_TRUE(bsp);
    const auto clipnodes = bsp.value().lumps[9].count, lightBytes = bsp.value().lumps[8].length;
    ASSERT_EQ(clipnodes, 30);
    ASSERT_EQ(lightBytes, 4026);
    Window window;
    ASSERT_TRUE(window.createProject(request.project));
    auto* history = window.findChild<QListWidget*>("history");
    ASSERT_TRUE(history);
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    checkDialog(window, [&](const QTableWidget& table, const QString& source) {
        EXPECT_EQ(source, "RAD · build.log");
        ASSERT_EQ(table.rowCount(), 18);
        QStringList rows, names;
        double previous = 1.0;
        for (int i = 0; i < table.rowCount(); ++i) {
            const auto cell = [&](int j) { return table.item(i, j)->text(); };
            const auto used = cell(2).toLongLong(), limit = cell(3).toLongLong();
            ASSERT_GT(limit, 0);
            EXPECT_EQ(cell(4).toLongLong(), limit - used);
            const double ratio = double(used) / double(limit);
            EXPECT_LE(ratio, previous);
            previous = ratio;
            names << cell(0);
            rows << QString("%1 %2/%3 (%4)").arg(cell(0), cell(2), cell(3), cell(4));
            if (cell(0) == "clipnodes") {
                EXPECT_EQ(cell(1), uiText("个"));
                EXPECT_EQ(used, clipnodes);
                EXPECT_EQ(limit, 32767);
                EXPECT_EQ(cell(4), "32737");
            }
            if (cell(0) == "lightdata") {
                EXPECT_EQ(cell(1), uiText("字节"));
                EXPECT_EQ(used, lightBytes);
                EXPECT_EQ(limit, 50331648);
                EXPECT_EQ(cell(4), "50327622");
            }
        }
        EXPECT_TRUE(names.contains("clipnodes") && names.contains("lightdata"));
        RecordProperty("capacity_rows", rows.join(" | ").toStdString());
    });
}
} // namespace
} // namespace gams
