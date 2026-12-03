#include "apps/desktop/entity_studio.h"
#include "apps/desktop/point_plan_view.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>
using namespace gams;
namespace {
const QByteArray bytes = "// original\n{\"classname\" \"worldspawn\"}\n";
void configure(QWidget* dialog) {
    dialog->findChild<QPushButton*>("pointPlanAdd")->click();
    auto* rows = dialog->findChild<QTableWidget*>("pointPlanRows");
    rows->item(0, 0)->setText("start");
    rows->item(0, 4)->setText("finish");
    rows->item(1, 0)->setText("finish");
    rows->item(1, 2)->setText("128 0 32");
    qobject_cast<QComboBox*>(rows->cellWidget(1, 1))->setCurrentText("info_teleport_destination");
}
} // namespace
TEST(PointPlanDesktop, PreviewCancelOrApplyIsAtomicAndAppliedCloseReturnsAccepted) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(bytes).value());
        PointPlanDialog dialog(draft);
        dialog.show();
        configure(&dialog);
        auto* apply = dialog.findChild<QPushButton*>("pointPlanApply");
        auto* ack = dialog.findChild<QCheckBox*>("pointPlanAcknowledge");
        EXPECT_FALSE(apply->isEnabled());
        dialog.findChild<QPushButton*>("pointPlanPreview")->click();
        EXPECT_EQ(dialog.findChild<QTableWidget*>("pointPlanDiff")->rowCount(), 7);
        EXPECT_EQ(draft.revision(), 0);
        EXPECT_FALSE(apply->isEnabled());
        ack->setChecked(true);
        ASSERT_TRUE(apply->isEnabled());
        if (mode == 0) {
            dialog.reject();
            EXPECT_EQ(draft.document().originalBytes(), bytes);
            continue;
        }
        const auto review = qEnvironmentVariable("GAMS_P58_REVIEW_IMAGE");
        if (mode == 1 && !review.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(review));
        }
        if (mode == 2)
            ASSERT_TRUE(draft.createPoint(0, {{"classname", "info_target"}}));
        apply->click();
        if (mode == 2) {
            EXPECT_TRUE(dialog.findChild<QLabel*>("pointPlanStatus")->text().contains("REVISION_CONFLICT"));
            EXPECT_EQ(draft.document().entities().size(), 2);
            continue;
        }
        EXPECT_EQ(draft.revision(), 1);
        EXPECT_EQ(dialog.createdEntities.size(), 2);
        EXPECT_FALSE(apply->isEnabled());
        const auto post = dialog.property("postCheck").toJsonObject();
        EXPECT_EQ(post.value("inputHash"), draft.document().sha256());
        const auto image = qEnvironmentVariable("GAMS_P58_POST_IMAGE");
        if (!image.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(image));
        }
        dialog.findChild<QPushButton*>("pointPlanClose")->click();
        EXPECT_EQ(dialog.result(), QDialog::Accepted);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), bytes);
    }
}
TEST(PointPlanDesktop, InvalidLinksCanBeCorrectedBeforeImmutableReviewAndRowsAreBounded) {
    MapDraft draft(MapDocument::parse(bytes).value());
    PointPlanDialog dialog(draft);
    dialog.show();
    configure(&dialog);
    auto* rows = dialog.findChild<QTableWidget*>("pointPlanRows");
    rows->item(0, 4)->setText("missing");
    dialog.findChild<QPushButton*>("pointPlanPreview")->click();
    EXPECT_EQ(draft.revision(), 0);
    EXPECT_TRUE(dialog.findChild<QLabel*>("pointPlanStatus")->text().contains("INVALID_LINK"));
    EXPECT_TRUE(rows->isEnabled());
    rows->item(0, 4)->setText("finish");
    dialog.findChild<QPushButton*>("pointPlanPreview")->click();
    EXPECT_FALSE(rows->isEnabled());
    EXPECT_FALSE(dialog.findChild<QLineEdit*>("pointPlanPrefix")->isEnabled());
    EXPECT_FALSE(dialog.findChild<QPushButton*>("pointPlanAdd")->isEnabled());
    dialog.reject();
    PointPlanDialog bounds(draft);
    for (int i = 0; i < 12; ++i)
        bounds.findChild<QPushButton*>("pointPlanAdd")->click();
    EXPECT_EQ(bounds.findChild<QTableWidget*>("pointPlanRows")->rowCount(), 8);
    for (int i = 0; i < 12; ++i)
        bounds.findChild<QPushButton*>("pointPlanRemove")->click();
    EXPECT_EQ(bounds.findChild<QTableWidget*>("pointPlanRows")->rowCount(), 1);
}
TEST(PointPlanDesktop, EditorCreatesSelectsAndUndoesGroupWithoutChangingSourceMap) {
    QTemporaryDir dir;
    const auto path = dir.filePath("source.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes);
    file.close();
    const auto hash = hashFile(path).value();
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll, watchdog;
    int stage = 0;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* dialog = QApplication::activeModalWidget();
        if (!dialog || dialog->objectName() != "pointPlanDialog")
            return;
        if (stage == 0) {
            stage = 1;
            configure(dialog);
            dialog->findChild<QPushButton*>("pointPlanPreview")->click();
            dialog->findChild<QCheckBox*>("pointPlanAcknowledge")->setChecked(true);
            dialog->findChild<QPushButton*>("pointPlanApply")->click();
        } else if (stage == 1) {
            stage = 2;
            EXPECT_TRUE(dialog->property("postCheck").isValid());
            dialog->findChild<QPushButton*>("pointPlanClose")->click();
        }
    });
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapPointPlan")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_EQ(stage, 2);
    EXPECT_EQ(studio.draft()->document().entities().size(), 3);
    EXPECT_EQ(studio.draft()->firstValue(1, "target"), "gams_group_finish");
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    EXPECT_GT(pairs->rowCount(), 0);
    studio.findChild<QPushButton*>("mapUndo")->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), bytes);
    studio.findChild<QPushButton*>("mapRedo")->click();
    EXPECT_EQ(studio.draft()->document().entities().size(), 3);
    EXPECT_EQ(hashFile(path).value(), hash);
}
