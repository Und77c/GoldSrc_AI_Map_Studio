#include "apps/desktop/entity_studio.h"
#include "apps/desktop/explanation_view.h"
#include "core/map_core/source.h"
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
const QByteArray explainSample = "// HIDDEN_COMMENT\n{\"classname\" \"info_target\" \"origin\" \"10 20 30\" "
                                 "\"origin\" \"bad\" \"target\" \"missing\" \"private\" \"PRIVATE_FIELD\"}";
const QByteArray batchSample = "// BATCH_COMMENT\n{\"classname\" \"info_target\" \"origin\" \"bad-a\" "
                               "\"origin\" \"bad-b\" \"private\" \"BATCH_SECRET\"}";
QStringList batchFindingIds(MapDraft& draft) {
    QStringList result;
    const auto evidence = inspector::inspect(draft, {0});
    for (const auto& finding : evidence.value().findings)
        result.append(finding.toObject().value("findingId").toString());
    return result;
}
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

TEST(ExplanationDesktop, OfflineGuideAndEmptySelectionNeverClaimFullValidation) {
    for (int mode = 0; mode < 3; ++mode) {
        auto mapBytes =
            mode == 1 ? QByteArray("{\"classname\" \"info_target\" \"origin\" \"1 2 3\"}") : explainSample;
        if (mode == 2) {
            mapBytes.chop(1);
            for (int i = 0; i < 10; ++i)
                mapBytes += "\"private" + QByteArray::number(i) + "\" \"" + QByteArray(4096, 'x') + "\"\n";
            mapBytes += '}';
        }
        MapDraft draft(MapDocument::parse(mapBytes).value());
        const auto report = inspector::inspect(draft, {0}, {});
        ASSERT_TRUE(report);
        ExplanationDialog dialog(draft, {0}, report.value());
        dialog.show();
        EXPECT_FALSE(dialog.findChild<QPushButton*>("explainGenerate"));
        const auto guide = dialog.findChild<QPlainTextEdit*>("explainGuide")->toPlainText();
        EXPECT_FALSE(guide.isEmpty());
        if (mode != 1) {
            EXPECT_TRUE(guide.contains("位置需要三个有效数字"));
            if (mode == 2) {
                EXPECT_TRUE(dialog.findChild<QLabel*>("explainStatus")->text().contains("定位字段"));
                ai::Broker bounded(draft, {0});
                EXPECT_FALSE(bounded.valid());
            }
            const auto png = qEnvironmentVariable("GAMS_P54_GUIDE_IMAGE");
            if (mode == 0 && !png.isEmpty()) {
                QTest::qWait(30);
                EXPECT_TRUE(dialog.grab().save(png));
            }
            dialog.findChild<QPushButton*>("explainLocate")->click();
            EXPECT_EQ(dialog.result(), QDialog::Accepted);
            EXPECT_EQ(dialog.selectedPair, draft.pairId(0, 2));
        } else
            EXPECT_TRUE(dialog.findChild<QLabel*>("explainStatus")->text().contains("不代表"));
        EXPECT_EQ(draft.document().originalBytes(), mapBytes);
    }
}

TEST(ExplanationDesktop, InspectorEntryLocatesExactDuplicateFieldWithoutChangingSource) {
    QTemporaryDir dir;
    const auto path = dir.filePath("inspection.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(explainSample);
    file.close();
    const auto hash = hashFile(path).value();
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll;
    bool entered = false, navigated = false;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* active = QApplication::activeModalWidget();
        if (!active)
            return;
        if (active->objectName() == "inspectorDialog" && !entered) {
            entered = true;
            // Queue the nested dialog so the timer remains free to inspect it.
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("inspectorExplain")->click(); });
        } else if (active->objectName() == "explanationDialog") {
            navigated = true;
            active->findChild<QPushButton*>("explainLocate")->click();
        }
    });
    QTimer watchdog;
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* active = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            active->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapInspector")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_TRUE(entered && navigated);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    EXPECT_EQ(pairs->currentRow(), 2);
    EXPECT_EQ(hashFile(path).value(), hash);
    EXPECT_EQ(studio.draft()->document().originalBytes(), explainSample);
}

TEST(RepairDesktop, ManualRetryReviewWarningsCancelStaleCommitAndUndo) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(explainSample).value());
        RepairDialog dialog(draft, {0}, target(draft));
        dialog.show();
        auto* value = dialog.findChild<QLineEdit*>("repairValue");
        auto* generate = dialog.findChild<QPushButton*>("repairGenerate");
        auto* apply = dialog.findChild<QPushButton*>("repairApply");
        auto* status = dialog.findChild<QLabel*>("repairStatus");
        if (mode == 3) {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "4 5 6"}}));
            value->setText("1 2 3");
            generate->click();
            EXPECT_TRUE(status->text().contains("REVISION_CONFLICT"));
            EXPECT_FALSE(generate->isEnabled());
            EXPECT_FALSE(apply->isEnabled());
            EXPECT_EQ(draft.revision(), 1);
            continue;
        }
        generate->click();
        EXPECT_TRUE(status->text().contains("NO_CHANGE"));
        EXPECT_TRUE(generate->isEnabled());
        value->setText("still bad");
        generate->click();
        EXPECT_TRUE(status->text().contains("SEMANTIC_REJECTED"));
        EXPECT_TRUE(generate->isEnabled());
        value->setText("1 2 3");
        generate->click();
        auto* diff = dialog.findChild<QTableWidget*>("repairDiff");
        ASSERT_EQ(diff->rowCount(), 1);
        EXPECT_EQ(diff->item(0, 1)->text(), "bad");
        EXPECT_EQ(diff->item(0, 2)->text(), "1 2 3");
        EXPECT_EQ(draft.document().originalBytes(), explainSample);
        EXPECT_FALSE(apply->isEnabled());
        auto* acknowledgement = dialog.findChild<QCheckBox*>("repairAcknowledge");
        ASSERT_TRUE(acknowledgement->isVisible());
        acknowledgement->setChecked(true);
        EXPECT_TRUE(apply->isEnabled());
        const auto png = qEnvironmentVariable("GAMS_P55_REPAIR_IMAGE");
        if (mode == 0 && !png.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(png));
        }
        if (mode == 0) {
            apply->click();
            EXPECT_EQ(dialog.result(), QDialog::Accepted);
            EXPECT_EQ(draft.revision(), 1);
            ASSERT_TRUE(draft.undo());
            EXPECT_EQ(draft.document().originalBytes(), explainSample);
        } else if (mode == 1) {
            dialog.reject();
            EXPECT_EQ(draft.document().originalBytes(), explainSample);
        } else {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "4 5 6"}}));
            apply->click();
            EXPECT_NE(dialog.result(), QDialog::Accepted);
            EXPECT_TRUE(status->text().contains("REVISION_CONFLICT"));
        }
    }
}

TEST(RepairDesktop, InspectorExplanationRepairReturnsToUpdatedStudioAndUndoRestoresSource) {
    QTemporaryDir dir;
    const auto path = dir.filePath("repair.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(explainSample);
    file.close();
    const auto sourceHash = hashFile(path).value();
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll, watchdog;
    bool openedExplanation = false, openedRepair = false, reviewed = false;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* active = QApplication::activeModalWidget();
        if (!active)
            return;
        if (active->objectName() == "inspectorDialog" && !openedExplanation) {
            openedExplanation = true;
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("inspectorExplain")->click(); });
        } else if (active->objectName() == "explanationDialog" && !openedRepair) {
            openedRepair = true;
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("explainRepair")->click(); });
        } else if (active->objectName() == "repairDialog" && !reviewed) {
            reviewed = true;
            active->findChild<QLineEdit*>("repairValue")->setText("1 2 3");
            active->findChild<QPushButton*>("repairGenerate")->click();
            EXPECT_EQ(studio.draft()->revision(), 0);
            active->findChild<QCheckBox*>("repairAcknowledge")->setChecked(true);
            active->findChild<QPushButton*>("repairApply")->click();
        }
    });
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapInspector")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_TRUE(openedExplanation && openedRepair && reviewed);
    ASSERT_EQ(studio.draft()->revision(), 1);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    EXPECT_EQ(pairs->item(2, 1)->text(), "1 2 3");
    const auto after = inspector::inspect(*studio.draft(), {0}).value();
    for (const auto& finding : after.findings)
        EXPECT_NE(finding.toObject().value("rule"), "field.origin");
    auto* undo = studio.findChild<QPushButton*>("mapUndo");
    ASSERT_TRUE(undo->isEnabled());
    undo->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), explainSample);
    EXPECT_EQ(hashFile(path).value(), sourceHash);
    EXPECT_EQ(pairs->item(2, 1)->text(), "bad");
}

TEST(BatchRepairDesktop, ManualBatchCancelAtomicReviewPostCheckCloseAndUndo) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(batchSample).value());
        RepairDialog dialog(draft, {0}, batchFindingIds(draft));
        dialog.show();
        auto* first = dialog.findChild<QLineEdit*>("repairBatchValue0");
        auto* second = dialog.findChild<QLineEdit*>("repairBatchValue1");
        auto* generate = dialog.findChild<QPushButton*>("repairGenerate");
        auto* apply = dialog.findChild<QPushButton*>("repairApply");
        ASSERT_TRUE(first && second);
        first->setText("1 2 3");
        generate->click();
        EXPECT_TRUE(dialog.findChild<QLabel*>("repairStatus")->text().contains("REPAIR_NOT_RESOLVED"));
        EXPECT_EQ(draft.document().originalBytes(), batchSample);
        EXPECT_FALSE(apply->isEnabled());
        second->setText("4 5 6");
        generate->click();
        ASSERT_TRUE(apply->isEnabled());
        EXPECT_EQ(dialog.findChild<QTableWidget*>("repairDiff")->rowCount(), 2);
        const auto before = qEnvironmentVariable("GAMS_P56_REVIEW_IMAGE");
        if (mode == 1 && !before.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(before));
        }
        if (mode == 0) {
            dialog.reject();
            EXPECT_EQ(draft.document().originalBytes(), batchSample);
            continue;
        }
        if (mode == 2)
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "9 9 9"}}));
        apply->click();
        if (mode == 2) {
            EXPECT_TRUE(dialog.findChild<QLabel*>("repairStatus")->text().contains("REVISION_CONFLICT"));
            EXPECT_FALSE(dialog.property("postCheck").isValid());
            continue;
        }
        EXPECT_EQ(draft.revision(), 1);
        EXPECT_FALSE(apply->isEnabled());
        const auto post = dialog.property("postCheck").toJsonObject();
        EXPECT_EQ(post.value("inputHash"), draft.document().sha256());
        ASSERT_TRUE(dialog.findChild<QLabel*>("repairPostSummary"));
        EXPECT_TRUE(dialog.findChild<QLabel*>("repairPostSummary")->text().contains("0 条目标规则仍报告"));
        const auto after = qEnvironmentVariable("GAMS_P56_POST_IMAGE");
        if (!after.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(after));
        }
        dialog.findChild<QPushButton*>("repairClose")->click();
        EXPECT_EQ(dialog.result(), QDialog::Accepted);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), batchSample);
    }
}

TEST(BatchRepairDesktop, MultipleDiagnosticsOnSameFieldProduceOneEditorAndOneOperation) {
    MapDraft draft(
        MapDocument::parse(
            "{\"classname\" \"node\" \"target\" \"bad\"}{\"classname\" \"node\" \"targetname\" \"7\"}")
            .value());
    inspector::Inputs inputs{FgdCatalog::parse("@PointClass = node [target(integer)]").value(), {}};
    const auto evidence = inspector::inspect(draft, {0, 1}, inputs).value();
    QStringList ids;
    for (const auto& finding : evidence.findings)
        ids.append(finding.toObject().value("findingId").toString());
    ASSERT_EQ(ids.size(), 2);
    RepairDialog dialog(draft, {0, 1}, ids, nullptr, inputs);
    dialog.show();
    ASSERT_EQ(dialog.findChild<QTableWidget*>("repairValues")->rowCount(), 1);
    dialog.findChild<QLineEdit*>("repairBatchValue0")->setText("7");
    dialog.findChild<QPushButton*>("repairGenerate")->click();
    EXPECT_EQ(dialog.findChild<QTableWidget*>("repairDiff")->rowCount(), 1);
    EXPECT_EQ(draft.revision(), 0);
}

TEST(BatchRepairDesktop, InspectorMultiSelectionAppliesRechecksReturnsAndUndoesWholeBatch) {
    QTemporaryDir dir;
    const auto path = dir.filePath("batch.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(batchSample);
    file.close();
    const auto hash = hashFile(path).value();
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll, watchdog;
    int stage = 0;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* active = QApplication::activeModalWidget();
        if (!active)
            return;
        if (stage == 0 && active->objectName() == "inspectorDialog") {
            stage = 1;
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("inspectorExplain")->click(); });
        } else if (stage == 1 && active->objectName() == "explanationDialog") {
            auto* table = active->findChild<QTableWidget*>("explainFindings");
            auto* batch = active->findChild<QPushButton*>("explainBatchRepair");
            EXPECT_FALSE(batch->isEnabled());
            table->selectAll();
            EXPECT_TRUE(batch->isEnabled());
            stage = 2;
            QTimer::singleShot(0, active, [batch] { batch->click(); });
        } else if (stage == 2 && active->objectName() == "repairDialog") {
            stage = 3;
            active->findChild<QLineEdit*>("repairBatchValue0")->setText("1 2 3");
            active->findChild<QLineEdit*>("repairBatchValue1")->setText("4 5 6");
            active->findChild<QPushButton*>("repairGenerate")->click();
            EXPECT_EQ(studio.draft()->revision(), 0);
            active->findChild<QPushButton*>("repairApply")->click();
        } else if (stage == 3 && active->objectName() == "repairDialog") {
            EXPECT_EQ(studio.draft()->revision(), 1);
            EXPECT_TRUE(active->property("postCheck").isValid());
            stage = 4;
            active->findChild<QPushButton*>("repairClose")->click();
        }
    });
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            d->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapInspector")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_EQ(stage, 4);
    EXPECT_EQ(studio.draft()->revision(), 1);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    EXPECT_EQ(pairs->item(1, 1)->text(), "1 2 3");
    EXPECT_EQ(pairs->item(2, 1)->text(), "4 5 6");
    auto verifyHistory = [&](int count, const QString& relation) {
        bool seen = false;
        QTimer::singleShot(0, &studio, [&] {
            auto* history = dynamic_cast<RepairHistoryDialog*>(QApplication::activeModalWidget());
            EXPECT_TRUE(history);
            if (!history)
                return;
            seen = true;
            EXPECT_EQ(history->findChild<QTableWidget*>("repairHistoryRows")->rowCount(), count);
            if (count) {
                EXPECT_TRUE(history->findChild<QPlainTextEdit*>("repairHistoryPreview")
                                ->toPlainText()
                                .contains(relation));
                EXPECT_TRUE(history->exportSelected(dir.filePath(relation + ".json")));
            }
            history->reject();
        });
        studio.findChild<QPushButton*>("mapRepairHistory")->click();
        EXPECT_TRUE(seen);
    };
    verifyHistory(1, "ExactRevision");
    studio.findChild<QPushButton*>("mapUndo")->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), batchSample);
    verifyHistory(1, "DifferentContent");
    EXPECT_TRUE(studio.openMap(path));
    verifyHistory(0, {});
    EXPECT_EQ(hashFile(path).value(), hash);
}
