#include "tests/fixtures/import_texture.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_import.h"
#include "apps/desktop/window.h"
#include "apps/desktop/backup_retention.h"
#include "apps/desktop/user_preferences.h"
#include "core/wad_core/archive.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QAction>
#include <algorithm>
#include <QFile>
#include <QFileDialog>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QTest>
#include <QScopeGuard>
#include <QMessageBox>
#include <QStatusBar>
#include <gtest/gtest.h>

using namespace gams;
namespace {
bool put(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
QDialog* modal() { return qobject_cast<QDialog*>(QApplication::activeModalWidget()); }
} // namespace
TEST(CopyDesktop, BackupLimitsSeparateMapAndWadAndReuseNumbersInSaveOrder) {
    QTemporaryDir dir;
    auto prefs = userPreferences::store();
    prefs.setValue("editor/backup/mapKeep",2);
    prefs.setValue("editor/backup/wadKeep",1);
    const auto map = dir.filePath("123.map"), wad = dir.filePath("123.wad");
    const auto png = dir.filePath("tile.png");
    QImage image(16,16,QImage::Format_RGB32);
    image.fill(Qt::cyan);
    ASSERT_TRUE(image.save(png));
    wad::ImagePack initial;
    ASSERT_TRUE(initial.append(wad::fromImage(image,"BASE").value()));
    ASSERT_TRUE(put(wad,initial.finish()));
    ASSERT_TRUE(put(map,"{\n\"classname\" \"worldspawn\"\n\"wad\" \"123.wad\"\n}"));
    ASSERT_TRUE(put(map+".source.bak","copy backup"));
    ASSERT_TRUE(put(dir.filePath("another.map.bak"),"unrelated"));
    auto contents = [&](const QString& pattern) {
        QList<QByteArray> result;
        for (const auto& file : QDir(dir.path()).entryList({pattern},QDir::Files)) {
            if (file.endsWith(".source.bak")) continue;
            auto read = readMapBytes(dir.filePath(file));
            if (read) result << read.value();
        }
        std::sort(result.begin(),result.end());
        return result;
    };
    QList<QByteArray> previous;
    for (int i=0;i<5;++i) {
        Window window;
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(studio->openMap(map));
        auto* draft = studio->activeDraft();
        previous << readMapBytes(map).value();
        const auto oldWad = readMapBytes(wad).value();
        ASSERT_TRUE(gams::testImport::importTexture(window, png, "TILE"+QString::number(i)));
        ASSERT_TRUE(draft->addBox({i*80.,0,0},{i*80.+64,64,64},"BASE"));
        auto* save = window.findChild<QAction*>("saveEditorMap");
        ASSERT_TRUE(save);
        save->trigger();
        ASSERT_FALSE(draft->dirty());
        auto expected = previous.sliced(qMax<qsizetype>(0,previous.size()-2));
        std::sort(expected.begin(),expected.end());
        EXPECT_EQ(contents("123.map*.bak"),expected) << i;
        EXPECT_EQ(contents("123.wad*.bak"),QList<QByteArray>{oldWad}) << i;
        EXPECT_EQ(wad::Archive::open(wad).value().entries().size(),i+2);
    }
    EXPECT_EQ(readMapBytes(map+".source.bak").value(),"copy backup");
    EXPECT_EQ(readMapBytes(dir.filePath("another.map.bak")).value(),"unrelated");
}

TEST(CopyDesktop, BackupLimitsPreserveUntrackedAndChangedFilesAndRetryBusyOldest) {
    QTemporaryDir dir;
    auto prefs = userPreferences::store();
    prefs.setValue("editor/backup/mapKeep",0);
    const auto map = dir.filePath("work.map");
    ASSERT_TRUE(put(map,"{\"classname\" \"worldspawn\"}"));
    ASSERT_TRUE(put(map+".bak","manual"));
    MapDraft draft(MapDocument::read(map).value(),map);
    QStringList backups;
    auto update = [&](bool busy=false) {
        ASSERT_TRUE(draft.apply(draft.revision(),{{PairAction::Append,0,0,"message",QString::number(draft.revision())}}));
        auto copy = PendingMapCopy::prepare(draft,draft.revision(),map,{},MapSaveMode::Current);
        ASSERT_TRUE(copy && copy.value()->publish(draft));
        EXPECT_EQ(!maintainBackups(*copy.value()).isEmpty(),busy);
        backups.append(copy.value()->mapBackup());
    };
    for (int i=0;i<6;++i) ASSERT_NO_FATAL_FAILURE(update());
    for (const auto& path : backups) ASSERT_TRUE(QFileInfo::exists(path));
    ASSERT_TRUE(put(backups.first(),"user edited"));
    prefs.setValue("editor/backup/mapKeep",1);
#ifdef Q_OS_WIN
    QFile locked(backups.at(1));
    ASSERT_TRUE(locked.open(QIODevice::ReadWrite));
    ASSERT_NO_FATAL_FAILURE(update(true));
    EXPECT_TRUE(QFileInfo::exists(backups.at(1)));
    EXPECT_TRUE(QFileInfo::exists(backups.last()));
    locked.close();
#endif
    ASSERT_NO_FATAL_FAILURE(update());
    EXPECT_EQ(readMapBytes(map+".bak").value(),"manual");
    EXPECT_EQ(readMapBytes(backups.first()).value(),"user edited");
    for (int i=1;i<backups.size()-1;++i) EXPECT_FALSE(QFileInfo::exists(backups.at(i)));
    EXPECT_TRUE(QFileInfo::exists(backups.last()));
}

TEST(CopyDesktop, FirstSaveBindsPathThenCtrlSBacksUpWithoutPicker) {
    QTemporaryDir dir;
    const auto path = dir.filePath("123.map");
    const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    auto restore = qScopeGuard([&]{ QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,previous); });
    Window window;
    window.show();
    window.activateWindow();
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* view = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(studio && view);
    auto* draft = studio->activeDraft();
    const auto doc = draft->documentId();
    ASSERT_TRUE(draft->addBox({0,0,0},{64,64,64},"GRID"));
    studio->refreshDraft();
    view->setFocus();
    QApplication::processEvents();
    int pickers = 0, warnings = 0;
    QTimer handle;
    QObject::connect(&handle,&QTimer::timeout,&window,[&] {
        if (auto* dialog = qobject_cast<QFileDialog*>(modal())) {
            if (++pickers>1) { dialog->reject(); return; }
            dialog->selectFile(path);
            static_cast<QDialog*>(dialog)->accept();
        } else if (auto* box=qobject_cast<QMessageBox*>(modal())) {
            ++warnings;
            box->accept();
        }
    });
    handle.start(10);
    QTest::keySequence(view,QKeySequence::Save);
    ASSERT_EQ(pickers,1);
    ASSERT_EQ(studio->openedPath(),path);
    ASSERT_EQ(recentMaps().size(),1);
    EXPECT_EQ(recentMaps().first().path,path);
    EXPECT_EQ(draft->sourcePath(),path);
    EXPECT_EQ(draft->documentId(),doc);
    EXPECT_FALSE(draft->dirty());
    EXPECT_FALSE(QFileInfo::exists(path+".bak"));
    const auto first = readMapBytes(path);
    ASSERT_TRUE(first);
    ASSERT_TRUE(draft->addBox({80,0,0},{144,64,64},"GRID"));
    studio->refreshDraft();
    view->setFocus();
    QTest::keySequence(view,QKeySequence::Save);
    EXPECT_EQ(pickers,1);
    ASSERT_EQ(warnings,0);
    ASSERT_TRUE(QFileInfo::exists(path+".bak"));
    EXPECT_EQ(readMapBytes(path+".bak").value(),first.value());
    EXPECT_EQ(readMapBytes(path).value(),draft->document().originalBytes());
    EXPECT_TRUE(window.statusBar()->currentMessage().contains("123.map.bak"));
    EXPECT_FALSE(draft->dirty());
    ASSERT_TRUE(draft->undo());
    studio->refreshDraft();
    EXPECT_TRUE(draft->dirty());
    ASSERT_TRUE(put(path,first.value()+"\n// external change"));
    view->setFocus();
    QTest::keySequence(view,QKeySequence::Save);
    EXPECT_EQ(warnings,1);
    EXPECT_EQ(pickers,1);
    EXPECT_TRUE(draft->dirty());
    EXPECT_EQ(readMapBytes(path).value(),first.value()+"\n// external change");
    EXPECT_FALSE(QFileInfo::exists(path+".1.bak"));
}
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
