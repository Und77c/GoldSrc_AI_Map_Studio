#include "apps/desktop/wad_browser.h"
#include "apps/desktop/window.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QtEndian>
#include <gtest/gtest.h>

namespace {
QString sample(QString name) { return QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/") + name; }
TEST(WadBrowser, MainWindowFiltersConflictsAndInspectsStoredPixels) {
    gams::Window w;
    w.resize(1260, 770);
    w.show();
    auto* tabs = qobject_cast<QTabWidget*>(w.centralWidget());
    ASSERT_TRUE(tabs);
    gams::WadBrowser* browser = nullptr;
    for (int i = 0; i < tabs->count(); ++i)
        if (tabs->tabText(i) == "WAD 浏览器") {
            tabs->setCurrentIndex(i);
            browser = dynamic_cast<gams::WadBrowser*>(tabs->widget(i));
            break;
        }
    ASSERT_TRUE(browser);
    ASSERT_TRUE(browser->openWads({sample("workshop.wad"), sample("alternate.wad"), sample("sdk_tile.wad")}));
    QApplication::processEvents();
    auto* table = browser->findChild<QTableView*>("wadEntries");
    auto* text = browser->findChild<QLabel*>("wadSample");
    auto* canvas = browser->findChild<QWidget*>("wadCanvas");
    auto* palette = browser->findChild<QWidget*>("wadPalette");
    auto* mip = browser->findChild<QComboBox*>("wadMip");
    auto* filter = browser->findChild<QLineEdit*>("wadFilter");
    ASSERT_TRUE(table && text && canvas && palette && mip && filter);
    auto* model = table->model();
    EXPECT_EQ(model->rowCount(), 7);
    auto png = qEnvironmentVariable("GAMS_WAD_QA_IMAGE");
    if (!png.isEmpty())
        ASSERT_TRUE(w.grab().save(png));
    auto image = canvas->grab().toImage();
    ASSERT_FALSE(image.isNull());
    EXPECT_EQ(image.pixelColor(0, 0), QColor(64, 79, 87));
    mip->setCurrentIndex(3);
    EXPECT_TRUE(text->text().contains("索引 63"));
    EXPECT_EQ(canvas->grab().toImage().pixelColor(0, 0), QColor(93, 188, 170));
    QTest::mouseClick(palette, Qt::LeftButton, Qt::NoModifier, QPoint(2, palette->height() * 7 / 8 + 2));
    EXPECT_TRUE(text->text().contains("索引 224"));
    filter->setText("ReLaY");
    EXPECT_EQ(model->rowCount(), 2);
    EXPECT_EQ(model->index(0, 3).data().toString(), "1 / 2");
    table->setCurrentIndex(model->index(1, 0));
    EXPECT_EQ(model->index(1, 3).data().toString(), "2 / 2");
    EXPECT_TRUE(browser->findChild<QLabel*>("wadDetails")->text().contains("alternate.wad"));
    filter->setText("VENT");
    mip->setCurrentIndex(0);
    auto* zoom = browser->findChild<QComboBox*>("wadZoom");
    zoom->setCurrentIndex(1);
    EXPECT_EQ(canvas->size(), QSize(64, 64));
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, {8, 8});
    EXPECT_TRUE(text->text().contains("(8, 8) · 索引 255"));
    EXPECT_TRUE(text->text().contains("透明度 0"));
    browser->findChild<QCheckBox*>("wadMask")->setChecked(false);
    QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, {8, 8});
    EXPECT_TRUE(text->text().contains("透明度 255"));
    filter->setText("NOTES");
    EXPECT_FALSE(mip->isEnabled());
    EXPECT_TRUE(canvas->isHidden());
    EXPECT_TRUE(browser->findChild<QLabel*>("wadDetails")->text().contains("0x42"));
    filter->setText("no matches");
    EXPECT_EQ(model->rowCount(), 0);
    EXPECT_TRUE(text->text().isEmpty());
}
TEST(WadBrowser, ReloadReflectsChangedBytesAndFailedSetIsAtomic) {
    QTemporaryDir tmp;
    QString file = tmp.filePath("mutable.wad");
    ASSERT_TRUE(QFile::copy(sample("workshop.wad"), file));
    gams::WadBrowser b;
    ASSERT_TRUE(b.openWads({file}));
    auto* reload = b.findChild<QPushButton*>("wadReload");
    auto* sampleText = b.findChild<QLabel*>("wadSample");
    auto* info = b.findChild<QLabel*>("wadDetails");
    auto digest = info->toolTip();
    QFile f(file);
    ASSERT_TRUE(f.open(QIODevice::ReadWrite));
    auto bytes = f.readAll();
    int table = qFromLittleEndian<qint32>(bytes.constData() + 8);
    int entry = qFromLittleEndian<qint32>(bytes.constData() + table);
    int pos = entry + qFromLittleEndian<qint32>(bytes.constData() + entry + 24);
    ASSERT_TRUE(f.seek(pos));
    ASSERT_EQ(f.write("\x30", 1), 1);
    f.close();
    EXPECT_TRUE(sampleText->text().contains("索引 15"));
    reload->click();
    EXPECT_NE(info->toolTip(), digest);
    EXPECT_TRUE(sampleText->text().contains("索引 48"));
    ASSERT_FALSE(b.openWads({sample("alternate.wad"), tmp.filePath("missing.wad")}));
    EXPECT_TRUE(sampleText->text().contains("索引 48"));
    EXPECT_TRUE(b.findChild<QLabel*>("wadNotice")->text().contains("missing.wad"));
    bytes[pos] = 48;
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    EXPECT_EQ(f.readAll(), bytes);
}
TEST(WadBrowser, ProjectExplorerOpensTheSelectedWad) {
    QTemporaryDir tmp;
    gams::Project project;
    project.root = tmp.path();
    project.map = tmp.filePath("example.map");
    QFile map(project.map);
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    map.write("{\n\"classname\" \"worldspawn\"\n}\n");
    map.close();
    auto local = tmp.filePath("palette.wad");
    ASSERT_TRUE(QFile::copy(sample("sdk_tile.wad"), local));
    project.wads = {local};
    gams::Window w;
    ASSERT_TRUE(w.createProject(project));
    ASSERT_TRUE(w.openProject(tmp.filePath("project.gams")));
    auto* tabs = qobject_cast<QTabWidget*>(w.centralWidget());
    ASSERT_TRUE(tabs);
    auto* tree = qobject_cast<QTreeWidget*>(tabs->widget(0));
    ASSERT_TRUE(tree);
    auto rows = tree->findItems("WAD", Qt::MatchExactly);
    ASSERT_EQ(rows.size(), 1);
    tree->itemDoubleClicked(rows.first(), 0);
    EXPECT_EQ(tabs->tabText(tabs->currentIndex()), "WAD 浏览器");
    EXPECT_EQ(tabs->currentWidget()->findChild<QLabel*>("wadTitle")->text(), "SDK_TILE");
}
} // namespace
