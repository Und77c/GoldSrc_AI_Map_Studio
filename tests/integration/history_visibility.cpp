#include "apps/desktop/window.h"
#include "core/map_core/source.h"
#include "tests/fixtures/preview.h"
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

namespace gams {
namespace {
// Each half of z=0 is an air leaf. Both leaves reference face 0, only the far leaf references face 1.
QByteArray twoLeafBsp(bool separated) {
    auto bytes = fixture::bsp();
    const int eye = separated ? 2 : 1, far = 3 - eye;
    fixture::put(bytes, fixture::offset(bytes, 5) + 4, qint16(-1 - far));
    fixture::put(bytes, fixture::offset(bytes, 5) + 6, qint16(-1 - eye));
    QByteArray faces = bytes.mid(fixture::offset(bytes, 7), 20);
    fixture::replaceLump(bytes, 7, faces + faces);
    fixture::put(bytes, fixture::offset(bytes, 14) + 52, 2);
    fixture::put(bytes, fixture::offset(bytes, 14) + 60, 2);
    QByteArray leaves = bytes.mid(fixture::offset(bytes, 10), 56);
    leaves += leaves.mid(28, 28);
    fixture::put(leaves, 28 * far + 20, quint16(0));
    fixture::put(leaves, 28 * far + 22, quint16(2));
    fixture::replaceLump(bytes, 10, leaves);
    fixture::replaceLump(bytes, 11, QByteArray::fromHex("00000100"));
    fixture::replaceLump(bytes, 4, QByteArray(1, separated ? char(1 << (eye - 1)) : char(3)));
    return bytes;
}

bool writeArchive(const QString& directory, const QByteArray& bytes) {
    const QDir path(directory);
    if (!path.mkpath(".") || !writeFile(path.filePath("level.bsp"), bytes))
        return false;
    QJsonObject files{{"level.bsp", hashFile(path.filePath("level.bsp")).value()}};
    return bool(writeFile(path.filePath("manifest.json"), QJsonDocument(QJsonObject{{"artifacts", files}}).toJson()));
}

TEST(HistoryVisibility, SelectedBuildsUseWorldCoordinatesAndRejectUnavailableData) {
    QTemporaryDir root;
    Window window;
    auto* history = window.findChild<QListWidget*>("history");
    auto* open = window.findChild<QPushButton*>("compareHistoryVisibility");
    ASSERT_TRUE(open && history);
    auto archive = [&](const QString& name, const QByteArray& bytes) { return writeArchive(root.filePath(name), bytes); };
    ASSERT_TRUE(archive("A", twoLeafBsp(false)));
    ASSERT_TRUE(archive("B", twoLeafBsp(true)));
    for (const auto& name : {"A", "B"}) {
        auto* item = new QListWidgetItem(name, history);
        item->setData(Qt::UserRole, root.filePath(name));
        item->setSelected(true);
        EXPECT_EQ(open->isEnabled(), history->count() == 2);
    }
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { dialog->reject(); });
        auto* eye = dialog->findChild<QLineEdit*>("visibilityEye");
        auto* target = dialog->findChild<QLineEdit*>("visibilityTarget");
        auto* run = dialog->findChild<QPushButton*>("runVisibilityComparison");
        auto* table = dialog->findChild<QTableWidget*>("visibilityComparison");
        ASSERT_TRUE(eye && target && run && table);
        eye->setText("0 0 -16");
        target->setText("0 0 nan");
        EXPECT_FALSE(run->isEnabled());
        target->setText("0 0 16");
        auto runAndWait = [&] {
            run->click();
            return QTest::qWaitFor([&] { return table->item(2, 2) != nullptr; });
        };
        auto cell = [&](int row, int col) { return table->item(row, col)->text(); };
        ASSERT_TRUE(runAndWait());
        EXPECT_EQ(cell(0, 0), "1");
        EXPECT_EQ(cell(0, 1), "2");
        EXPECT_EQ(cell(1, 0), "2");
        EXPECT_EQ(cell(1, 1), "1");
        EXPECT_EQ(cell(2, 0), "2");
        EXPECT_EQ(cell(2, 1), "1");
        EXPECT_EQ(cell(1, 2), "-1");
        EXPECT_EQ(cell(2, 2), "-1");
        EXPECT_EQ(cell(4, 0), uiText("是"));
        EXPECT_EQ(cell(4, 1), uiText("否"));
        target->clear();
        EXPECT_FALSE(table->item(2, 2));
        ASSERT_TRUE(runAndWait());
        EXPECT_EQ(cell(2, 2), "-1");
        EXPECT_EQ(cell(4, 1), "—");
        ASSERT_TRUE(archive("B", fixture::bsp()));
        target->setText("0 0 16");
        ASSERT_TRUE(runAndWait());
        EXPECT_EQ(cell(2, 1), "1");
        EXPECT_EQ(cell(4, 1), "—");
        EXPECT_NE(cell(5, 1), "—");
        eye->setText("0 0 16");
        ASSERT_TRUE(runAndWait());
        EXPECT_EQ(cell(2, 0), "2");
        EXPECT_EQ(cell(2, 1), "—");
        EXPECT_EQ(cell(2, 2), "—");
        eye->setText("0 0 -16");
        for (const auto& row : {QByteArray(), QByteArray::fromHex("0000")}) {
            auto damaged = twoLeafBsp(true);
            fixture::replaceLump(damaged, 4, row);
            ASSERT_TRUE(archive("B", damaged));
            ASSERT_TRUE(runAndWait());
            EXPECT_EQ(cell(2, 0), "2");
            EXPECT_EQ(cell(2, 1), "—");
            EXPECT_EQ(cell(2, 2), "—");
            EXPECT_NE(cell(5, 1), "—");
        }
        ASSERT_TRUE(writeFile(root.filePath("B/level.bsp"), twoLeafBsp(false)));
        ASSERT_TRUE(runAndWait());
        EXPECT_TRUE(cell(5, 1).contains("SHA-256"));
        ASSERT_TRUE(QFile::remove(root.filePath("B/level.bsp")));
        ASSERT_TRUE(runAndWait());
        EXPECT_EQ(cell(2, 2), "—");
        EXPECT_NE(cell(5, 1), "—");
    });
    open->click();
}

TEST(HistoryVisibility, CompiledSyntheticRoomWithAndWithoutPartition) {
    const auto tools = qEnvironmentVariable("GAMS_VIS_TEST_SDHLT");
    if (tools.isEmpty())
        GTEST_SKIP() << "Optional local SDHLT synthetic map run";
    QTemporaryDir root(QStringLiteral(GAMS_SOURCE_DIR "/build_qa/gams-history-pvs-XXXXXX"));
    ASSERT_TRUE(root.isValid());
    if (qEnvironmentVariableIsSet("GAMS_KEEP_VIS_SAMPLE"))
        root.setAutoRemove(false);
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    BuildRequest request;
    request.project.root = root.path();
    request.project.map = root.filePath("room.map");
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", root.filePath("grid.wad")));
    request.project.wads = {root.filePath("grid.wad")};
    request.toolDirectory = tools;
    request.options.threads = 2;
    request.options.fullVis = true;
    auto original = readMapBytes(fixtures + "room.map");
    ASSERT_TRUE(original);
    auto source =
        MapDocument::parse(original.value() + "\n{\n\"classname\" \"light\"\n\"origin\" \"80 0 80\"\n}\n");
    ASSERT_TRUE(source);
    MapDraft draft(source.value());
    ASSERT_TRUE(draft.addBox({-96, 64, 0}, {-64, 96, 80}, "GRID"));
    ASSERT_TRUE(draft.addBox({64, 64, 0}, {96, 96, 80}, "GRID"));
    auto backend = adapterFor(Family::SDHLT);
    backend->architecture = ToolArchitecture::X64;
    QList<QString> paths;
    for (bool partition : {false, true}) {
        if (partition)
            ASSERT_TRUE(draft.addBox({16, -128, 0}, {32, 128, 128}, "GRID"));
        ASSERT_TRUE(writeFile(request.project.map, draft.document().originalBytes()));
        request.editorProfile = partition ? "Closed partition" : "Open room";
        auto built = build(request, *backend);
        ASSERT_EQ(built.status, "succeeded") << built.directory.toStdString();
        paths << built.directory;
    }
    Window window;
    ASSERT_TRUE(window.createProject(request.project));
    auto* history = window.findChild<QListWidget*>("history");
    ASSERT_EQ(history->count(), 2);
    auto* historyAction = window.findChild<QAction*>("open_buildHistory");
    ASSERT_TRUE(historyAction);
    historyAction->trigger();
    history->selectAll();
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { dialog->reject(); });
        dialog->findChild<QLineEdit*>("visibilityEye")->setText("-80 0 48");
        dialog->findChild<QLineEdit*>("visibilityTarget")->setText("80 0 48");
        dialog->findChild<QPushButton*>("runVisibilityComparison")->click();
        auto* table = dialog->findChild<QTableWidget*>("visibilityComparison");
        ASSERT_TRUE(QTest::qWaitFor([&] { return table->item(2, 2) != nullptr; }));
        const int a = table->horizontalHeaderItem(0)->text().endsWith(QFileInfo(paths[0]).fileName()) ? 0 : 1;
        const int b = 1 - a;
        EXPECT_EQ(table->item(4, a)->text(), uiText("是"));
        EXPECT_EQ(table->item(4, b)->text(), uiText("否"));
        EXPECT_GT(table->item(2, a)->text().toInt(), table->item(2, b)->text().toInt());
        RecordProperty("sample_project", root.filePath("project.gams").toStdString());
        for (int i : {a, b}) {
            const std::string version = i == a ? "open_" : "partition_";
            RecordProperty(version + "eye_leaf", table->item(0, i)->text().toInt());
            RecordProperty(version + "visible_leaves", table->item(1, i)->text().toInt());
            RecordProperty(version + "world_faces", table->item(2, i)->text().toInt());
            RecordProperty(version + "target_leaf", table->item(3, i)->text().toInt());
            RecordProperty(version + "target_in_pvs", table->item(4, i)->text() == uiText("是") ? 1 : 0);
        }
    });
    window.findChild<QPushButton*>("compareHistoryVisibility")->click();
}

TEST(HistoryTextures, AddedRemovedUnchangedAndUnavailableWithoutVis) {
    QTemporaryDir root;
    auto old = fixture::bsp();
    old.replace(fixture::offset(old, 2) + 8, 4, "TILE");
    auto newer = twoLeafBsp(false);
    fixture::replaceLump(newer, 4, {});
    ASSERT_TRUE(writeArchive(root.filePath("A"), old));
    ASSERT_TRUE(writeArchive(root.filePath("B"), newer));
    Window window;
    auto* history = window.findChild<QListWidget*>("history");
    auto* open = window.findChild<QPushButton*>("compareHistoryTextures");
    ASSERT_TRUE(open && history);
    for (const auto& name : {"B", "A"}) {
        const QString id(name);
        auto* item = new QListWidgetItem(id, history);
        item->setData(Qt::UserRole, root.filePath(id));
        item->setData(Qt::UserRole + 1, QDateTime::fromSecsSinceEpoch(id == "B" ? 2 : 1));
        item->setSelected(true);
    }
    auto check = [&](auto verify) {
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* table = dialog->findChild<QTableWidget*>("worldTextureComparison");
            auto* summary = dialog->findChild<QLabel*>("textureComparisonSummary");
            ASSERT_TRUE(table && summary);
            ASSERT_TRUE(QTest::qWaitFor([&] { return summary->text() != uiText("正在读取两版 BSP…"); }));
            verify(*table, summary->text());
        });
        open->click();
    };
    check([](const QTableWidget& table, const QString& summary) {
        EXPECT_EQ(summary, uiText("世界面总数：A %1，B %2，差值 %3。").arg(1).arg(2).arg("+1"));
        ASSERT_EQ(table.rowCount(), 2);
        const QStringList expected{"GRID", "0", "2", "+2", "TILE", "1", "0", "-1"};
        for (int i = 0; i < expected.size(); ++i)
            EXPECT_EQ(table.item(i / 4, i % 4)->text(), expected[i]);
    });
    ASSERT_TRUE(writeArchive(root.filePath("B"), old));
    check([](const QTableWidget& table, const QString& summary) {
        EXPECT_EQ(table.rowCount(), 0);
        EXPECT_TRUE(summary.contains(uiText("各纹理的世界面数均未变化。")));
    });
    ASSERT_TRUE(writeFile(root.filePath("B/level.bsp"), newer));
    check([](const QTableWidget& table, const QString& summary) {
        EXPECT_EQ(table.rowCount(), 0);
        EXPECT_TRUE(summary.contains("SHA-256"));
    });
}

TEST(HistoryTextures, ComparesCompiledSyntheticRoomWithNewTexturedBrushes) {
    const auto tools = qEnvironmentVariable("GAMS_VIS_TEST_SDHLT");
    if (tools.isEmpty())
        GTEST_SKIP() << "Optional local SDHLT synthetic map run";
    QTemporaryDir root(QStringLiteral(GAMS_SOURCE_DIR "/build_qa/gams-history-textures-XXXXXX"));
    ASSERT_TRUE(root.isValid());
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    BuildRequest request;
    request.project.root = root.path();
    request.project.map = root.filePath("room.map");
    const auto wad = root.filePath("workshop.wad");
    ASSERT_TRUE(QFile::copy(fixtures + "wad/workshop.wad", wad));
    request.project.wads = {wad};
    request.toolDirectory = tools;
    request.options.threads = 2;
    auto original = readMapBytes(fixtures + "room/room.map");
    ASSERT_TRUE(original);
    auto source = original.value();
    source.replace("grid.wad", "workshop.wad").replace(" GRID [", " GAMS_RELAY [");
    auto parsed = MapDocument::parse(source);
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    auto backend = adapterFor(Family::SDHLT);
    backend->architecture = ToolArchitecture::X64;
    QStringList paths;
    for (bool added : {false, true}) {
        if (added) {
            ASSERT_TRUE(draft.addBox({-96, 32, 0}, {-64, 64, 64}, "BRICK_OXIDE"));
            ASSERT_TRUE(draft.addBox({64, -64, 0}, {96, -32, 48}, "CAUTION_STRIP"));
        }
        ASSERT_TRUE(writeFile(request.project.map, draft.document().originalBytes()));
        auto built = build(request, *backend);
        ASSERT_EQ(built.status, "succeeded") << built.directory.toStdString();
        paths << built.directory;
    }
    Window window;
    ASSERT_TRUE(window.createProject(request.project));
    auto* history = window.findChild<QListWidget*>("history");
    auto* open = window.findChild<QPushButton*>("compareHistoryTextures");
    ASSERT_TRUE(open && history);
    ASSERT_EQ(history->count(), 2);
    history->clearSelection();
    EXPECT_FALSE(open->isEnabled());
    history->selectAll();
    ASSERT_TRUE(open->isEnabled());
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] { dialog->reject(); });
        auto* table = dialog->findChild<QTableWidget*>("worldTextureComparison");
        auto* summary = dialog->findChild<QLabel*>("textureComparisonSummary");
        ASSERT_TRUE(table && summary);
        ASSERT_TRUE(QTest::qWaitFor([&] { return summary->text() != uiText("正在读取两版 BSP…"); }));
        ASSERT_TRUE(table->horizontalHeaderItem(1)->text().endsWith(QFileInfo(paths[0]).fileName()));
        ASSERT_TRUE(table->horizontalHeaderItem(2)->text().endsWith(QFileInfo(paths[1]).fileName()));
        QMap<QString, int> deltas;
        QStringList rows;
        for (int row = 0; row < table->rowCount(); ++row) {
            const auto name = table->item(row, 0)->text();
            const int a = table->item(row, 1)->text().toInt(), b = table->item(row, 2)->text().toInt();
            const int delta = table->item(row, 3)->text().toInt();
            EXPECT_EQ(delta, b - a);
            if (row) {
                const int previous = table->item(row - 1, 3)->text().toInt();
                EXPECT_GE(previous, delta);
                if (previous == delta) EXPECT_LT(table->item(row - 1, 0)->text(), name);
            }
            deltas.insert(name, delta);
            rows << QString("%1 %2 %3 %4").arg(name).arg(a).arg(b).arg(delta);
        }
        EXPECT_GT(deltas.value("BRICK_OXIDE"), 0);
        EXPECT_GT(deltas.value("CAUTION_STRIP"), 0);
        RecordProperty("texture_rows", rows.join(" | ").toStdString());
        RecordProperty("totals", summary->text().toStdString());
    });
    open->click();
    if (qEnvironmentVariableIsSet("GAMS_KEEP_VIS_SAMPLE")) {
        root.setAutoRemove(false);
        RecordProperty("project", root.filePath("project.gams").toStdString());
        RecordProperty("baseline", paths[0].toStdString());
        RecordProperty("current", paths[1].toStdString());
    }
}
} // namespace
} // namespace gams
