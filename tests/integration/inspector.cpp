#include <QTemporaryDir>
#include "apps/desktop/asset_manager.h"
#include "apps/desktop/inspector_view.h"
#include "apps/desktop/window.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QFile>
#include <QTest>
#include <gtest/gtest.h>

using namespace gams;
namespace {
bool write(const QString& path, const QByteArray& text) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
}
} // namespace
TEST(InspectorDesktop, LocatesDuplicateFieldWithoutChangingSource) {
    QTemporaryDir dir;
    const auto map = dir.filePath("input.map"), fgd = dir.filePath("input.fgd");
    const QByteArray bytes = "{\"classname\" \"node\" \"count\" \"7\" \"count\" \"bad\" \"target\" \"missing\" "
                             "\"model\" \"missing.spr\"}";
    ASSERT_TRUE(write(map, bytes));
    ASSERT_TRUE(write(fgd, "@PointClass = node [count(integer)]"));
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(map));
    ASSERT_TRUE(studio.importFgd(fgd));
    studio.show();
    const auto hash = hashFile(map).value();
    bool inspected = false;
    QTimer::singleShot(0, &studio, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto* table = dialog->findChild<QTableWidget*>("inspectorFindings");
        if (!table) {
            dialog->reject();
            return;
        }
        const auto png = qEnvironmentVariable("GAMS_P52_IMAGE");
        if (!png.isEmpty()) {
            QTest::qWait(40);
            EXPECT_TRUE(dialog->grab().save(png));
        }
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, 1)->text() == "field.fgd") {
                inspected = true;
                table->cellDoubleClicked(row, 0);
                return;
            }
        }
        dialog->reject();
    });
    studio.findChild<QPushButton*>("mapInspector")->click();
    ASSERT_TRUE(inspected);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    ASSERT_TRUE(pairs);
    EXPECT_EQ(pairs->currentRow(), 2);
    EXPECT_EQ(pairs->item(2, 1)->text(), "bad");
    EXPECT_EQ(studio.draft()->revision(), 0);
    EXPECT_EQ(hashFile(map).value(), hash);
}
TEST(InspectorDesktop, AssetManagerSnapshotFollowsDraftRefreshAndProjectIdentity) {
    const QString root = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/");
    Window window;
    ASSERT_TRUE(window.openProject(root + "project.gams"));
    window.show();
    auto* studio = dynamic_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* assets = dynamic_cast<AssetManager*>(window.findChild<QWidget*>("assetManager"));
    ASSERT_TRUE(studio && assets);
    ASSERT_TRUE(studio->openMap(root + "beacon.map"));
    const auto sourceHash = hashFile(root + "beacon.map").value();
    window.findChild<QAction*>("open_resourceBrowser")->trigger();
    window.findChild<QTabWidget*>("resourceTabs")->setCurrentWidget(assets);
    ASSERT_TRUE(QTest::qWaitFor([&] { return assets->evidence().has_value(); }, 10000));
    ASSERT_TRUE(studio->assetEvidence);
    auto snapshot = studio->assetEvidence();
    ASSERT_TRUE(snapshot);
    auto evidence = inspector::inspect(*studio->draft(), {1, 3}, {studio->catalog(), snapshot});
    ASSERT_TRUE(evidence);
    EXPECT_EQ(evidence.value().resources[0].toObject().value("status"), "Resolved");
    EXPECT_EQ(evidence.value().resources[1].toObject().value("status"), "Missing");
    window.findChild<QAction*>("open_entityManager")->trigger();
    window.findChild<QTabWidget*>("entityManager")->setCurrentIndex(1);
    auto* tree = studio->findChild<QTreeWidget*>("mapEntityTree");
    ASSERT_TRUE(tree);
    tree->clearSelection();
    tree->setCurrentItem(tree->topLevelItem(1));
    auto* pairs = studio->findChild<QTableWidget*>("mapPairs");
    pairs->setCurrentCell(2, 1);
    studio->findChild<QLineEdit*>("mapEditValue")->setText("0 0 56");
    studio->findChild<QPushButton*>("mapSet")->click();
    ASSERT_TRUE(studio->draft()->dirty());
    auto stale = inspector::inspect(*studio->draft(), {1}, {studio->catalog(), studio->assetEvidence()});
    ASSERT_TRUE(stale);
    EXPECT_EQ(stale.value().assetState, "Stale");
    assets->refresh();
    ASSERT_TRUE(QTest::qWaitFor(
        [&] {
            auto s = studio->assetEvidence();
            return s && s->mapHash == studio->draft()->document().sha256();
        },
        10000));
    EXPECT_EQ(inspector::inspect(*studio->draft(), {1}, {studio->catalog(), studio->assetEvidence()})
                  .value()
                  .assetState,
              "Snapshot");
    studio->findChild<QPushButton*>("mapUndo")->click();
    QTemporaryDir dir;
    const auto other = dir.filePath("other.map");
    ASSERT_TRUE(write(other, "{\"origin\" \"0 0 0\"}"));
    ASSERT_TRUE(studio->openMap(other));
    EXPECT_FALSE(studio->assetEvidence());
    EXPECT_EQ(hashFile(root + "beacon.map").value(), sourceHash);
}
