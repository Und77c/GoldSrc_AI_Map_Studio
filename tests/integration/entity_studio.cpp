#include "apps/desktop/window.h"
#include "apps/desktop/game_fgd_profiles.h"
#include "core/map_core/source.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QInputDialog>
#include <QMessageBox>
#include <QScopeGuard>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

using namespace gams;
namespace {
bool fixtureFile(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}
} // namespace
TEST(StudioDesktop, ProjectEntryDoubleClickReferencesAndAtomicBatch) {
    QTemporaryDir dir;
    Project project;
    project.root = dir.path();
    project.map = dir.filePath("test.map");
    const QByteArray bytes = R"({"classname" "unknown" "k" "first" "k" "second" "target" "end"}
{"classname" "node" "k" "third" "targetname" "end"}
{"classname" "worldspawn"})";
    ASSERT_TRUE(fixtureFile(project.map, bytes));
    const auto hash = hashFile(project.map).value();
    Window window;
    ASSERT_TRUE(window.createProject(project));
    window.show();
    QApplication::processEvents();
    auto* explorer = window.findChild<QTreeWidget*>("projectExplorer");
    ASSERT_TRUE(explorer);
    auto maps = explorer->findItems("MAP", Qt::MatchExactly);
    ASSERT_EQ(maps.size(), 1);
    explorer->itemDoubleClicked(maps.first(), 0);
    ASSERT_TRUE(window.findChild<QWidget*>("mapStudio")->isVisible());
    auto& studio = *static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* tree = studio.findChild<QTreeWidget*>("mapEntityTree");
    auto* table = studio.findChild<QTableWidget*>("mapPairs");
    auto* links = studio.findChild<QListWidget*>("mapLinks");
    auto* val = studio.findChild<QLineEdit*>("mapEditValue");
    auto* key = studio.findChild<QComboBox*>("mapEditKey");
    auto* apply = studio.findChild<QPushButton*>("mapSet");
    auto* add = studio.findChild<QPushButton*>("mapAdd");
    auto* remove = studio.findChild<QPushButton*>("mapRemove");
    ASSERT_TRUE(tree && table && links && val && key && apply && add && remove);
    ASSERT_EQ(tree->topLevelItemCount(), 3);
    EXPECT_EQ(table->item(2, 1)->text(), "second");
    QApplication::processEvents();
    const auto rowRect = tree->visualItemRect(tree->topLevelItem(0));
    const auto visibleRow = rowRect.intersected(tree->viewport()->rect());
    ASSERT_FALSE(visibleRow.isEmpty()) << tree->viewport()->width() << " x " << tree->viewport()->height();
    const auto pos = visibleRow.center();
    ASSERT_EQ(tree->itemAt(pos), tree->topLevelItem(0));
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, pos);
    bool popped = false;
    QTimer::singleShot(0, &studio, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        popped = dialog->windowTitle() == "实体属性" && table->window() == dialog;
        table->setCurrentCell(2, 1);
        val->setText("only second");
        apply->click();
        dialog->accept();
    });
    QTest::mouseDClick(tree->viewport(), Qt::LeftButton, {}, pos);
    QApplication::processEvents();
    ASSERT_TRUE(popped);
    EXPECT_EQ(table->item(1, 1)->text(), "first");
    EXPECT_EQ(table->item(2, 1)->text(), "only second");
    auto targetPos = table->visualItemRect(table->item(3, 0)).center();
    QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, targetPos);
    ASSERT_EQ(tree->selectedItems().size(), 1);
    EXPECT_EQ(tree->selectedItems().first()->text(2), "1");
    EXPECT_EQ(table->currentRow(), 2);
    ASSERT_EQ(links->count(), 1);
    QTest::mouseClick(links->viewport(), Qt::LeftButton, {}, links->visualItemRect(links->item(0)).center());
    EXPECT_EQ(tree->selectedItems().first()->text(2), "0");
    EXPECT_EQ(table->currentRow(), 3);
    tree->topLevelItem(1)->setSelected(true);
    table->setCurrentCell(1, 1);
    EXPECT_EQ(table->item(1, 1)->text(), "（多个值）");
    key->setEditText("batch");
    val->setFocus();
    QTest::keyClicks(val, "shared");
    apply->click();
    EXPECT_EQ(studio.draft()->firstValue(0, "batch"), "shared");
    EXPECT_EQ(studio.draft()->firstValue(1, "batch"), "shared");
    key->setEditText("origin");
    val->setText("10 20 30");
    add->click();
    EXPECT_EQ(studio.draft()->firstValue(1, "origin"), "10 20 30");
    for (int i = 0; i < table->rowCount(); ++i)
        if (table->item(i, 0)->text() == "origin") {
            table->setCurrentCell(i, 0);
            break;
        }
    remove->click();
    EXPECT_FALSE(studio.draft()->document().originalBytes().contains("\"origin\""));
    auto* search = studio.findChild<QLineEdit*>("mapSearch");
    auto* group = studio.findChild<QCheckBox*>("mapGroup");
    auto* kind = studio.findChild<QComboBox*>("mapKind");
    ASSERT_TRUE(search && group && kind);
    search->setText("end");
    ASSERT_EQ(tree->topLevelItemCount(), 1);
    EXPECT_EQ(tree->topLevelItem(0)->text(0), "node");
    search->clear();
    group->setChecked(true);
    kind->setCurrentText("世界实体");
    ASSERT_EQ(kind->currentData().toString(), "World");
    ASSERT_EQ(tree->topLevelItemCount(), 1);
    EXPECT_EQ(tree->topLevelItem(0)->childCount(), 1);
    EXPECT_EQ(hashFile(project.map).value(), hash);
}
TEST(StudioDesktop, FgdVirtualDefaultsTemplateCaptureAndReplacementCancellation) {
    QTemporaryDir dir;
    auto path = dir.filePath("source.map"), schema = dir.filePath("source.fgd");
    const QByteArray bytes = "{\"classname\" \"node\" \"k\" \"one\" \"k\" \"two\"}";
    ASSERT_TRUE(fixtureFile(path, bytes));
    ASSERT_TRUE(fixtureFile(
        schema,
        "@BaseClass = Base [mode(choices) : \"Mode\" : 1 = [1 : \"On\"]]\n@PointClass base(Base) = node []"));
    EntityStudio studio;
    studio.show();
    ASSERT_TRUE(studio.openMap(path));
    ASSERT_TRUE(studio.importFgd(schema));
    ASSERT_TRUE(fixtureFile(schema, "@PointClass = malformed ["));
    EXPECT_FALSE(studio.importFgd(schema));
    auto* key = studio.findChild<QComboBox*>("mapEditKey");
    auto* hint = studio.findChild<QLabel*>("mapFieldHint");
    ASSERT_TRUE(key && hint);
    key->setCurrentText("mode");
    EXPECT_TRUE(hint->text().contains("FGD default: 1"));
    EXPECT_EQ(studio.draft()->revision(), 0);
    EXPECT_EQ(studio.draft()->document().originalBytes(), bytes);
    auto* capture = studio.findChild<QPushButton*>("mapCapture");
    auto* create = studio.findChild<QPushButton*>("mapTemplate");
    ASSERT_TRUE(capture && create);
    QTimer::singleShot(0, &studio, [] {
        if (auto* dlg = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dlg->setTextValue("relay");
            dlg->accept();
        }
    });
    capture->click();
    bool templateFound = false;
    QTimer::singleShot(0, &studio, [&] {
        auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dlg)
            return;
        if (auto* classes = dlg->findChild<QComboBox*>("templateClass")) {
            templateFound = classes->currentData().toString() == "relay";
            auto* source = dlg->findChild<QLabel*>("templateClassSource");
            EXPECT_TRUE(source && source->text().contains("source.fgd"));
            EXPECT_TRUE(source && source->toolTip().contains(QFileInfo(schema).canonicalFilePath()));
            EXPECT_FALSE(classes->currentText().contains(".fgd"));
            EXPECT_TRUE(classes->currentData(Qt::ToolTipRole).toString().isEmpty());
            classes->setCurrentText("info_target");
            EXPECT_TRUE(source && source->isHidden() && source->toolTip().isEmpty());
            classes->setCurrentIndex(classes->findData("relay"));
            EXPECT_TRUE(source && source->text().contains("source.fgd"));
            EXPECT_EQ(classes->currentData().toString(), "relay");
        }
        dlg->accept();
    });
    create->click();
    EXPECT_TRUE(templateFound);
    ASSERT_EQ(studio.draft()->document().entities().size(), 2);
    const auto& clone = studio.draft()->document().entities().last();
    ASSERT_EQ(clone.pairs.size(), 3);
    EXPECT_EQ(studio.draft()->display(clone.pairs[1].value), "one");
    EXPECT_EQ(studio.draft()->display(clone.pairs[2].value), "two");
    EXPECT_FALSE(studio.draft()->document().originalBytes().contains("\"mode\""));
    QTimer::singleShot(0, &studio, [] {
        if (auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::Cancel)->click();
    });
    EXPECT_FALSE(studio.openMap(path));
    EXPECT_EQ(studio.draft()->revision(), 1);
    EXPECT_EQ(hashFile(path).value(), studio.draft()->original().sha256());
}
TEST(StudioDesktop, TemplateClassMenuShowsTenNamesAndSelectedFgd) {
    QTemporaryDir dir;
    const auto path = dir.filePath("template.map");
    const QByteArray input = "{\"classname\" \"worldspawn\"}\n";
    ASSERT_TRUE(fixtureFile(path, input));
    EntityStudio studio;
    studio.show();
    ASSERT_TRUE(studio.openMap(path));
    const auto zhlt = QStringLiteral(GAMS_SOURCE_DIR "/resources/fgd-locales/zhlt.zh-CN.fgd");
    ASSERT_TRUE(studio.importFgds({csFgdChinese}, {zhlt}));
    auto* create = studio.findChild<QPushButton*>("mapTemplate");
    ASSERT_TRUE(create && create->isEnabled());
    const auto shots = qEnvironmentVariable("GAMS_TEMPLATE_SHOTS");
    bool selected = false;
    QTimer::singleShot(0, &studio, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        auto* combo = dialog->findChild<QComboBox*>("templateClass");
        auto* source = dialog->findChild<QLabel*>("templateClassSource");
        auto* preview = dialog->findChild<QLabel*>("templatePreview");
        ASSERT_TRUE(combo && source && preview);
        ASSERT_GT(combo->count(), 10);
        EXPECT_EQ(combo->maxVisibleItems(), 10);
        for (int row = 0; row < combo->count(); ++row) {
            EXPECT_FALSE(combo->itemText(row).contains(".fgd", Qt::CaseInsensitive));
            EXPECT_TRUE(combo->itemData(row, Qt::ToolTipRole).toString().isEmpty());
        }
        combo->setCurrentText("ambient_generic");
        EXPECT_TRUE(source->text().contains("counter-strike.zh-CN.fgd"));
        EXPECT_EQ(preview->text(), "classname = ambient_generic");
        ASSERT_TRUE(QTest::qWaitForWindowExposed(dialog));
        if (!shots.isEmpty())
            EXPECT_TRUE(dialog->grab().save(QDir(shots).filePath("ambient.png")));
        combo->setCurrentText("info_overview_point");
        EXPECT_TRUE(source->text().contains("zhlt.zh-CN.fgd"));
        EXPECT_TRUE(source->toolTip().contains(QFileInfo(zhlt).canonicalFilePath()));
        QTest::mouseClick(combo, Qt::LeftButton, {}, QPoint(combo->width() - 9, combo->height() / 2));
        auto* view = combo->view();
        const auto hide = qScopeGuard([&] { combo->hidePopup(); });
        ASSERT_TRUE(QTest::qWaitForWindowExposed(view->window()));
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        EXPECT_TRUE(view->verticalScrollBar()->isVisible());
        EXPECT_LE(view->viewport()->height(), 10 * view->sizeHintForRow(0) + 2);
        view->scrollToBottom();
        EXPECT_GT(view->verticalScrollBar()->value(), 0);
        const auto row = combo->findText("game_counter_set");
        ASSERT_GE(row, 0);
        const auto index = combo->model()->index(row, 0);
        view->scrollTo(index, QAbstractItemView::PositionAtCenter);
        const auto center = view->visualRect(index).center();
        ASSERT_EQ(view->indexAt(center), index);
        QTest::mouseMove(view->viewport(), center);
        QApplication::processEvents();
        EXPECT_TRUE(source->text().contains("zhlt.zh-CN.fgd"));
        if (!shots.isEmpty())
            EXPECT_TRUE(view->window()->grab().save(QDir(shots).filePath("menu.png")));
        QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, center);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !view->isVisible() && source->isVisible(); }, 1500));
        EXPECT_EQ(combo->currentText(), "game_counter_set");
        EXPECT_EQ(preview->text(), "classname = game_counter_set");
        EXPECT_TRUE(source->text().contains("counter-strike.zh-CN.fgd"));
        EXPECT_TRUE(source->toolTip().contains(csFgdChinese));
        if (!shots.isEmpty())
            EXPECT_TRUE(dialog->grab().save(QDir(shots).filePath("selected.png")));
        selected = true;
        dialog->accept();
    });
    create->click();
    ASSERT_TRUE(selected);
    ASSERT_EQ(studio.draft()->document().entities().size(), 2);
    const auto& created = studio.draft()->document().entities().last();
    ASSERT_EQ(created.pairs.size(), 1);
    EXPECT_EQ(studio.draft()->display(created.pairs[0].key), "classname");
    EXPECT_EQ(studio.draft()->display(created.pairs[0].value), "game_counter_set");
    EXPECT_EQ(studio.draft()->original().originalBytes(), input);
    EXPECT_EQ(hashFile(path).value(), studio.draft()->original().sha256());
}
TEST(StudioDesktop, TenThousandEntriesSearchLastId) {
    QTemporaryDir dir;
    QByteArray bytes;
    for (int i = 0; i < 10000; ++i)
        bytes += "{\"classname\" \"node\" \"targetname\" \"n" + QByteArray::number(i) + "\"}\n";
    auto path = dir.filePath("scale.map");
    ASSERT_TRUE(fixtureFile(path, bytes));
    EntityStudio studio;
    QElapsedTimer timer;
    timer.start();
    ASSERT_TRUE(studio.openMap(path));
    auto* tree = studio.findChild<QTreeWidget*>("mapEntityTree");
    auto* search = studio.findChild<QLineEdit*>("mapSearch");
    ASSERT_TRUE(tree && search);
    ASSERT_EQ(tree->topLevelItemCount(), 10000);
    search->setText("#9999");
    ASSERT_EQ(tree->topLevelItemCount(), 1);
    EXPECT_EQ(tree->topLevelItem(0)->text(1), "n9999");
    RecordProperty("load_filter_ms", int(timer.elapsed()));
}

TEST(StudioDesktop, LongRawValueSurvivesRenameAndMixedValuesCanBeCleared) {
    QTemporaryDir dir;
    const QByteArray payload(40000, 'x');
    const auto path = dir.filePath("long.map");
    ASSERT_TRUE(fixtureFile(path, "{\"custom\" \"" + payload + "\"}\n{\"renamed\" \"short\"}"));
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    auto* key = studio.findChild<QComboBox*>("mapEditKey");
    auto* value = studio.findChild<QLineEdit*>("mapEditValue");
    auto* set = studio.findChild<QPushButton*>("mapSet");
    auto* mixed = studio.findChild<QCheckBox*>("mapReplaceMixed");
    auto* tree = studio.findChild<QTreeWidget*>("mapEntityTree");
    ASSERT_TRUE(key && value && set && tree && mixed);
    EXPECT_EQ(value->text().size(), payload.size());
    key->setEditText("renamed");
    set->click();
    EXPECT_EQ(studio.draft()->firstValue(0, "renamed").toLatin1(), payload);
    tree->topLevelItem(1)->setSelected(true);
    EXPECT_FALSE(mixed->isChecked());
    EXPECT_TRUE(value->text().isEmpty());
    mixed->setChecked(true);
    set->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), "{\"renamed\" \"\"}\n{\"renamed\" \"\"}");
}
