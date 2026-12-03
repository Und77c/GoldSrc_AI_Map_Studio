#include "apps/desktop/repair_history_view.h"
#include "apps/desktop/repair_view.h"
#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

using namespace gams;
namespace {
const QByteArray input = "{\"origin\" \"bad\" \"private\" \"DO_NOT_EXPORT\"}";
QString target(const MapDraft& draft) {
    const auto evidence = inspector::inspect(draft, {0});
    return evidence.value().findings[0].toObject().value("findingId").toString();
}
QJsonObject complete(MapDraft& draft) {
    RepairDialog repair(draft, {0}, target(draft));
    repair.show();
    repair.findChild<QLineEdit*>("repairValue")->setText("1 2 3");
    repair.findChild<QPushButton*>("repairGenerate")->click();
    repair.findChild<QPushButton*>("repairApply")->click();
    EXPECT_EQ(repair.result(), QDialog::Accepted);
    return repair.property("repairRecord").toJsonObject();
}
} // namespace
TEST(RepairHistoryDesktop, SingleRepairReceiptPreviewExactExportAndChangedDraftRequiresReview) {
    MapDraft draft(MapDocument::parse(input).value());
    const auto record = complete(draft);
    ai::RepairHistory history;
    ASSERT_TRUE(history.append(record));
    RepairHistoryDialog dialog(history, draft);
    dialog.show();
    auto* preview = dialog.findChild<QPlainTextEdit*>("repairHistoryPreview");
    ASSERT_TRUE(preview && preview->isReadOnly());
    auto* fields = dialog.findChild<QTableWidget*>("repairHistoryFields");
    ASSERT_EQ(fields->rowCount(), 1);
    EXPECT_EQ(fields->item(0, 2)->text(), "bad");
    EXPECT_EQ(fields->item(0, 3)->text(), "1 2 3");
    EXPECT_TRUE(dialog.findChild<QLabel*>("repairHistoryResult")->text().contains("当时已应用到 r1"));
    EXPECT_TRUE(preview->toPlainText().contains("ExactRevision"));
    EXPECT_FALSE(preview->toPlainText().contains("DO_NOT_EXPORT"));
    QTemporaryDir dir;
    const auto first = dir.filePath("applied.json");
    ASSERT_TRUE(dialog.exportSelected(first));
    QFile file(first);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), preview->toPlainText().toUtf8());
    ASSERT_TRUE(draft.undo());
    const auto second = dir.filePath("after-undo.json");
    EXPECT_FALSE(dialog.exportSelected(second));
    EXPECT_FALSE(QFile::exists(second));
    EXPECT_TRUE(preview->toPlainText().contains("DifferentContent"));
    EXPECT_TRUE(dialog.findChild<QLabel*>("repairHistoryStatus")->text().contains("重新核对"));
    ASSERT_TRUE(dialog.exportSelected(second));
    EXPECT_EQ(history.records()[0], record);
    ASSERT_TRUE(draft.redo());
    dialog.findChild<QPushButton*>("repairHistoryRefresh")->click();
    EXPECT_TRUE(preview->toPlainText().contains("SameContent"));
    EXPECT_TRUE(dialog.findChild<QLabel*>("repairHistoryStatus")->text().contains("版本已经变化"));
    const auto image = qEnvironmentVariable("GAMS_P57_HISTORY_IMAGE");
    if (!image.isEmpty()) {
        QTest::qWait(30);
        EXPECT_TRUE(dialog.grab().save(image));
    }
}
TEST(RepairHistoryDesktop, FailedAndCancelledRepairsNeverAppearAsApplied) {
    for (int mode = 0; mode < 2; ++mode) {
        MapDraft draft(MapDocument::parse(input).value());
        RepairDialog repair(draft, {0}, target(draft));
        repair.show();
        repair.findChild<QLineEdit*>("repairValue")->setText("1 2 3");
        repair.findChild<QPushButton*>("repairGenerate")->click();
        if (mode) {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 0), "origin", "9 9 9"}}));
            repair.findChild<QPushButton*>("repairApply")->click();
        }
        repair.reject();
        EXPECT_FALSE(repair.property("repairRecord").isValid());
        ai::RepairHistory history;
        EXPECT_FALSE(history.append(repair.property("repairRecord").toJsonObject()));
        RepairHistoryDialog dialog(history, draft);
        EXPECT_EQ(dialog.findChild<QTableWidget*>("repairHistoryRows")->rowCount(), 0);
        EXPECT_FALSE(dialog.findChild<QPushButton*>("repairHistoryExport")->isEnabled());
    }
}
TEST(RepairHistoryDesktop, CancelledFilePickerAndExistingDestinationLeaveFilesAndDraftUntouched) {
    MapDraft draft(MapDocument::parse(input).value());
    ai::RepairHistory history;
    ASSERT_TRUE(history.append(complete(draft)));
    RepairHistoryDialog dialog(history, draft);
    dialog.show();
    QTemporaryDir dir;
    const auto path = dir.filePath("existing.json");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("USER_DATA");
    file.close();
    EXPECT_FALSE(dialog.exportSelected(path));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_EQ(file.readAll(), "USER_DATA");
    file.close();
    const bool old = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    QTimer timer;
    bool cancelled = false;
    QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
        if (auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            cancelled = true;
            picker->reject();
        }
    });
    timer.start(20);
    EXPECT_FALSE(dialog.exportSelected());
    timer.stop();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, old);
    EXPECT_TRUE(cancelled);
    EXPECT_EQ(draft.revision(), 1);
    EXPECT_EQ(QDir(dir.path()).entryList(QDir::Files), QStringList{"existing.json"});
}
