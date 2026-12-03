#include "tests/fixtures/synthetic.h"
#include "apps/desktop/asset_manager.h"
#include "apps/desktop/sprite_browser.h"
#include "apps/desktop/window.h"
#include <QApplication>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFile>
#include <QInputDialog>
#include <QMimeData>
#include <QSlider>
#include <QTableView>
#include <QTest>
#include <gtest/gtest.h>
using namespace gams;
namespace {
QString fixture(QString path) { return QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/") + path; }
template <class T> T* tab(QTabWidget* tabs) {
    for (int i = 0; i < tabs->count(); ++i)
        if (auto* w = dynamic_cast<T*>(tabs->widget(i)))
            return w;
    return nullptr;
}
bool select(QTableView* table, QString name) {
    auto* m = table->model();
    for (int i = 0; i < m->rowCount(); ++i) {
        auto ix = m->index(i, 0);
        if (ix.data().toString() == name) {
            table->setCurrentIndex(ix);
            return true;
        }
    }
    return false;
}
void dialogChoice(bool accept, int action = 0) {
    QTimer::singleShot(0, [=] {
        auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(d);
        auto* choices = d->findChild<QComboBox*>("assetAction");
        if (action >= choices->count()) {
            ADD_FAILURE() << "Selected point missing";
            d->reject();
            return;
        }
        choices->setCurrentIndex(action);
        if (!action)
            d->findChild<QComboBox*>("assetClass")->setEditText("env_sprite");
        d->findChild<QLineEdit*>("assetOrigin")->setText(action ? "20 30 40" : "10 20 30");
        d->findChild<QDialogButtonBox*>()
            ->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)
            ->click();
    });
}
TEST(AssetBrowser, PlacesWavAndAttachesWadFromAnAddedDirectory) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto root = tmp.filePath("library");
    ASSERT_TRUE(QDir().mkpath(root + "/sound/ambience"));
    ASSERT_TRUE(QDir().mkpath(tmp.filePath("project")));
    Project p;
    p.root = tmp.filePath("project");
    p.map = p.root + "/test.map";
    ASSERT_TRUE(writeFile(p.map, "{\n\"classname\" \"worldspawn\"\n}\n"));
    ASSERT_TRUE(writeFile(root + "/sound/ambience/fan.wav", fixture::pcmWave()));
    ASSERT_TRUE(writeFile(root + "/broken.spr", "not a sprite"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad"), root + "/grid.wad"));
    Window win;
    win.show();
    ASSERT_TRUE(win.createProject(p));
    auto* tabs = qobject_cast<QTabWidget*>(win.centralWidget());
    auto* assets = tab<AssetManager>(tabs);
    auto* studio = tab<EntityStudio>(tabs);
    auto* action = win.findChild<QAction*>("openMapResources");
    ASSERT_TRUE(action);
    action->trigger();
    auto* table = assets->findChild<QTableView*>("assetTable");
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->setTextValue(root);
        dialog->accept();
    });
    assets->findChild<QPushButton*>("editAssetRoots")->click();
    EXPECT_EQ(AssetManager::configuredRoots(p), QStringList{root});
    ASSERT_TRUE(QTest::qWaitFor([&] { return select(table, "grid.wad"); }, 10000));
    auto* place = assets->findChild<QPushButton*>("assetPlace");
    ASSERT_TRUE(select(table, "broken.spr"));
    const auto before = studio->draft()->document().sha256();
    place->click();
    EXPECT_TRUE(assets->findChild<QLabel*>("assetStatus")->text().contains("broken.spr"));
    EXPECT_EQ(studio->draft()->document().sha256(), before);
    ASSERT_TRUE(select(table, "grid.wad"));
    ASSERT_TRUE(place->isEnabled());
    place->click();
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    EXPECT_TRUE(draft->firstValue(0, "wad").endsWith("grid.wad"));
    action->trigger();
    ASSERT_TRUE(QTest::qWaitFor([&] { return select(table, "sound/ambience/fan.wav"); }, 10000));
    QTimer::singleShot(0, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        EXPECT_EQ(dialog->findChild<QComboBox*>("assetClass")->currentText(), "ambient_generic");
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    place->click();
    ASSERT_EQ(draft->document().entities().size(), 2);
    const auto id = draft->entityIdAt(1);
    EXPECT_EQ(draft->firstValue(id, "classname"), "ambient_generic");
    EXPECT_EQ(draft->firstValue(id, "message"), "ambience/fan.wav");
    EXPECT_EQ(draft->firstValue(id, "health"), "10");
}
TEST(AssetBrowser, OpenIndexedEntriesPlaceAndUndo) {
    Window win;
    win.resize(1280, 800);
    win.show();
    ASSERT_TRUE(win.openProject(fixture("project.gams")));
    auto* tabs = qobject_cast<QTabWidget*>(win.centralWidget());
    ASSERT_TRUE(tabs);
    auto* assets = tab<AssetManager>(tabs);
    auto* sprite = tab<SpriteBrowser>(tabs);
    auto* studio = tab<EntityStudio>(tabs);
    ASSERT_TRUE(assets && sprite && studio);
    tabs->setCurrentWidget(assets);
    auto* state = assets->findChild<QLabel*>("assetStatus");
    auto* table = assets->findChild<QTableView*>("assetTable");
    ASSERT_TRUE(QTest::qWaitFor([&] { return state->text().contains("处引用"); }, 10000));
    auto* filter = assets->findChild<QLineEdit*>("assetFilter");
    ASSERT_TRUE(filter);
    const int unfilteredCount = table->model()->rowCount();
    filter->setText("已找到");
    const int resolvedCount = table->model()->rowCount();
    EXPECT_GT(resolvedCount, 0);
    EXPECT_LT(resolvedCount, unfilteredCount);
    filter->setText("Resolved");
    EXPECT_EQ(table->model()->rowCount(), resolvedCount);
    filter->clear();
    ASSERT_TRUE(select(table, "GAMS_RELAY"));
    auto* candidates = assets->findChild<QComboBox*>("assetCandidates");
    ASSERT_EQ(candidates->count(), 2);
    candidates->setCurrentIndex(1);
    auto folder = qEnvironmentVariable("GAMS_P43_IMAGES");
    if (!folder.isEmpty())
        ASSERT_TRUE(win.grab().save(folder + "/asset-manager.png"));
    auto* open = assets->findChild<QPushButton*>("assetOpen");
    open->click();
    EXPECT_EQ(tabs->tabText(tabs->currentIndex()), "WAD 浏览器");
    EXPECT_TRUE(tabs->currentWidget()->findChild<QLabel*>("wadDetails")->text().contains("alternate.wad"));
    tabs->setCurrentWidget(assets);
    ASSERT_TRUE(select(table, "beacon.spr"));
    open->click();
    EXPECT_EQ(tabs->currentWidget(), sprite);
    auto* slider = sprite->findChild<QSlider*>("sprFrame");
    ASSERT_EQ(slider->maximum(), 3);
    auto* canvas = sprite->findChild<QWidget*>("sprCanvas");
    auto first = canvas->grab().toImage();
    slider->setValue(2);
    EXPECT_NE(first, canvas->grab().toImage());
    EXPECT_TRUE(sprite->findChild<QLabel*>("sprFrameInfo")->text().contains("48 × 48"));
    if (!folder.isEmpty())
        ASSERT_TRUE(win.grab().save(folder + "/sprite-browser.png"));
    auto* play = sprite->findChild<QPushButton*>("sprPlay");
    play->click();
    EXPECT_TRUE(QTest::qWaitFor([&] { return slider->value() != 2; }, 1500));
    play->click();
    EXPECT_FALSE(sprite->openSprite(fixture("beacon.spr"), QString(64, '0')));
    auto baseline = MapDocument::read(fixture("beacon.map"));
    ASSERT_TRUE(baseline);
    tabs->setCurrentWidget(assets);
    ASSERT_TRUE(select(table, "beacon.spr"));
    auto* place = assets->findChild<QPushButton*>("assetPlace");
    ASSERT_TRUE(place->isEnabled());
    std::unique_ptr<QMimeData> drag(table->model()->mimeData({table->currentIndex()}));
    QDragEnterEvent enter(QPoint(8, 8), Qt::CopyAction, drag.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(place, &enter);
    ASSERT_TRUE(enter.isAccepted());
    dialogChoice(true);
    QDropEvent drop(QPointF(8, 8), Qt::CopyAction, drag.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(place, &drop);
    EXPECT_TRUE(drop.isAccepted());
    ASSERT_EQ(tabs->currentWidget(), studio);
    ASSERT_TRUE(studio->draft());
    auto& draft = *studio->draft();
    EXPECT_EQ(draft.document().entities().size(), baseline.value().entities().size() + 1);
    auto hash = draft.document().sha256();
    auto id = draft.entityIdAt(int(draft.document().entities().size() - 1));
    EXPECT_EQ(draft.firstValue(id, "origin"), "10 20 30");
    EXPECT_EQ(draft.firstValue(id, "model"), "beacon.spr");
    dialogChoice(false, 1);
    studio->placeAsset("sdk_signal.spr");
    EXPECT_EQ(hash, draft.document().sha256());
    dialogChoice(true, 1);
    studio->placeAsset("sdk_signal.spr");
    EXPECT_EQ(draft.firstValue(id, "origin"), "20 30 40");
    EXPECT_EQ(draft.firstValue(id, "model"), "sdk_signal.spr");
    auto* undo = studio->findChild<QPushButton*>("mapUndo");
    undo->click();
    EXPECT_EQ(draft.document().sha256(), hash);
    undo->click();
    EXPECT_EQ(draft.document().sha256(), baseline.value().sha256());
    EXPECT_EQ(MapDocument::read(fixture("beacon.map")).value().sha256(), baseline.value().sha256());
}
} // namespace
