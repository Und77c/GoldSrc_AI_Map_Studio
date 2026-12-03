#include "apps/desktop/entity_studio.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QFile>
#include <QFileDialog>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <gtest/gtest.h>

using namespace gams;
namespace {
bool put(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QDialog* modal() { return qobject_cast<QDialog*>(QApplication::activeModalWidget()); }
} // namespace
TEST(CopyDesktop, ReviewUndoRedoAndSaveThroughFileChooser) {
    QTemporaryDir dir;
    auto source = dir.filePath("original.map"), target = dir.filePath("result.map");
    const QByteArray input = "{\"k\" \"first\" \"k\" /*keep*/ \"second\"}";
    ASSERT_TRUE(put(source, input));
    EntityStudio studio;
    studio.show();
    ASSERT_TRUE(studio.openMap(source));
    auto* table = studio.findChild<QTableWidget*>("mapPairs");
    auto* value = studio.findChild<QLineEdit*>("mapEditValue");
    auto* set = studio.findChild<QPushButton*>("mapSet");
    auto* undo = studio.findChild<QPushButton*>("mapUndo");
    auto* redo = studio.findChild<QPushButton*>("mapRedo");
    auto* review = studio.findChild<QPushButton*>("mapDiff");
    auto* save = studio.findChild<QPushButton*>("mapSaveCopy");
    ASSERT_TRUE(table && value && set && undo && redo && review && save);
    EXPECT_FALSE(undo->isEnabled());
    EXPECT_FALSE(redo->isEnabled());
    table->setCurrentCell(1, 1);
    value->setText("changed");
    set->click();
    ASSERT_TRUE(undo->isEnabled());
    undo->click();
    EXPECT_EQ(table->item(1, 1)->text(), "second");
    redo->click();
    EXPECT_EQ(table->item(1, 1)->text(), "changed");
    bool sawDiff = false;
    QTimer::singleShot(0, &studio, [&] {
        auto* dlg = modal();
        if (!dlg)
            return;
        if (auto* fields = dlg->findChild<QTableView*>("mapChangeTable")) {
            auto* m = fields->model();
            sawDiff = m->rowCount() == 1 &&
                      m->index(0, 2).data().toULongLong() == studio.draft()->pairId(0, 1) &&
                      m->index(0, 3).data().toString().contains("second") &&
                      m->index(0, 4).data().toString().contains("changed");
        }
        dlg->reject();
    });
    review->click();
    EXPECT_TRUE(sawDiff);
    EXPECT_FALSE(QFileInfo::exists(target));
    const bool old = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    bool picked = false, confirmed = false;
    QTimer::singleShot(0, &studio, [&] {
        auto* chooser = qobject_cast<QFileDialog*>(modal());
        if (!chooser) {
            if (modal())
                modal()->reject();
            return;
        }
        picked = true;
        chooser->selectFile(target);
        QTimer::singleShot(0, &studio, [&] {
            if (auto* dlg = modal()) {
                if (auto* button = dlg->findChild<QPushButton*>("confirmMapCopy")) {
                    confirmed = true;
                    button->click();
                } else
                    dlg->reject();
            }
        });
        QMetaObject::invokeMethod(chooser, "accept", Qt::DirectConnection);
    });
    save->click();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, old);
    ASSERT_TRUE(picked && confirmed);
    EXPECT_FALSE(studio.draft()->dirty());
    EXPECT_TRUE(studio.allowDiscard());
    EXPECT_EQ(studio.draft()->savedRevision(), 3);
    EXPECT_EQ(readMapBytes(source).value(), input);
    auto expected = input;
    expected.replace("\"second\"", "\"changed\"");
    ASSERT_TRUE(QFileInfo::exists(target));
    EXPECT_EQ(readMapBytes(target).value(), expected);
    undo->click();
    EXPECT_TRUE(studio.draft()->dirty());
    redo->click();
    EXPECT_FALSE(studio.draft()->dirty());
}
TEST(CopyDesktop, ExternalChangeRequiresReviewAndCancelKeepsTheDraft) {
    QTemporaryDir dir;
    const auto source = dir.filePath("external.map"), target = dir.filePath("fork.map");
    ASSERT_TRUE(put(source, "{\"key\" \"old\"}"));
    EntityStudio studio;
    studio.show();
    ASSERT_TRUE(studio.openMap(source));
    auto* value = studio.findChild<QLineEdit*>("mapEditValue");
    auto* set = studio.findChild<QPushButton*>("mapSet");
    ASSERT_TRUE(value && set);
    value->setText("draft");
    set->click();
    ASSERT_TRUE(put(source, "{} // external v2"));
    bool warning = false;
    QTimer::singleShot(0, &studio, [&] {
        if (auto* dlg = modal()) {
            auto* note = dlg->findChild<QLabel*>("mapSourceConflict");
            warning = note && note->text().contains("草稿与磁盘文件的字节差异");
            dlg->reject();
        }
    });
    EXPECT_FALSE(studio.reviewMapCopy(target));
    EXPECT_TRUE(warning);
    EXPECT_FALSE(QFileInfo::exists(target));
    EXPECT_TRUE(studio.draft()->dirty());
    QTimer::singleShot(0, &studio, [&] {
        if (auto* dlg = modal()) {
            EXPECT_TRUE(put(source, "{} // external v3"));
            dlg->accept();
        }
    });
    EXPECT_FALSE(studio.reviewMapCopy(target));
    EXPECT_FALSE(QFileInfo::exists(target));
    EXPECT_TRUE(studio.draft()->canUndo());
    QTimer::singleShot(0, &studio, [] {
        if (auto* dlg = modal())
            dlg->accept();
    });
    ASSERT_TRUE(studio.reviewMapCopy(target));
    EXPECT_EQ(readMapBytes(target).value(), "{\"key\" \"draft\"}");
    EXPECT_EQ(readMapBytes(source).value(), "{} // external v3");
}
