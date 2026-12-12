#include "tests/fixtures/synthetic.h"
#include "apps/desktop/asset_manager.h"
#include "apps/desktop/resource_file_dialog.h"
#include "apps/desktop/sprite_browser.h"
#include "apps/desktop/window.h"
#include <QApplication>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QScopeGuard>
#include <QCryptographicHash>
#include <QInputDialog>
#include <QMimeData>
#include <QSlider>
#include <QTableView>
#include <QTest>
#include <gtest/gtest.h>
using namespace gams;
namespace {
QString fixture(QString path) { return QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/") + path; }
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
TEST(AssetBrowser, SpriteViewerDistinguishesModelTailAndDamage) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QFile src(fixture("beacon.spr"));
    ASSERT_TRUE(src.open(QIODevice::ReadOnly));
    const auto clean = src.readAll();
    const auto padded = clean + QByteArray(54, '\x1a');
    const auto hash = [](const QByteArray& bytes) {
        return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    };
    const auto tail = tmp.filePath("tail.spr"), model = tmp.filePath("fan.spr"), bad = tmp.filePath("bad.spr");
    ASSERT_TRUE(writeFile(tail, padded));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"), model));
    ASSERT_TRUE(writeFile(bad, clean.chopped(1)));
    SpriteBrowser browser;
    browser.show();
    EXPECT_FALSE(browser.openSprite(tail, hash(clean)));
    ASSERT_TRUE(browser.openSprite(tail, hash(padded)));
    auto* status = browser.findChild<QLabel*>("sprStatus");
    ASSERT_TRUE(status);
    EXPECT_TRUE(status->text().contains("54"));
    auto* play = browser.findChild<QPushButton*>("sprPlay");
    ASSERT_TRUE(play && play->isEnabled());
    play->click();
    EXPECT_FALSE(browser.openSprite(model, hash(padded)));
    ASSERT_TRUE(browser.openSprite(model));
    EXPECT_FALSE(play->isEnabled());
    EXPECT_TRUE(status->text().contains("MDL"));
    auto* view = browser.findChild<QWidget*>("mdlViewport");
    ASSERT_TRUE(view && view->isVisible());
    EXPECT_FALSE(browser.openSprite(bad));
    EXPECT_TRUE(status->text().contains("截断"));
    EXPECT_TRUE(view->isVisible());
    ASSERT_TRUE(browser.openSprite(fixture("beacon.spr")));
    EXPECT_TRUE(status->text().isEmpty());
    EXPECT_FALSE(browser.findChild<QWidget*>("mdlViewport"));
    EXPECT_TRUE(browser.findChild<QWidget*>("sprCanvas")->isVisible());
    EXPECT_TRUE(play->isEnabled());
}
TEST(AssetBrowser, SpritePickerShowsActualFormatAndWarnings) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                            tmp.filePath("model.spr")));
    QFile src(fixture("beacon.spr"));
    ASSERT_TRUE(src.open(QIODevice::ReadOnly));
    ASSERT_TRUE(writeFile(tmp.filePath("tail.spr"), src.readAll() + "\n\n"));
    ASSERT_TRUE(writeFile(tmp.filePath("broken.spr"), QByteArray::fromHex("494453540a000000")));
    QWidget parent;
    QTimer::singleShot(0, &parent, [&] {
        auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { dialog->reject(); });
        auto warning = [&](const QString& text) {
            auto* label = dialog->findChild<QLabel*>("resourcePreviewWarning");
            return label && label->isVisible() && label->text().contains(text);
        };
        ASSERT_TRUE(QTest::qWaitFor([&] { return warning("MDL"); }, 2000));
        EXPECT_TRUE(dialog->findChild<QWidget*>("mdlViewport"));
        dialog->currentChanged(tmp.filePath("tail.spr"));
        ASSERT_TRUE(QTest::qWaitFor([&] { return warning("2"); }, 2000));
        EXPECT_TRUE(dialog->findChild<QWidget*>("sprCanvas"));
        EXPECT_FALSE(dialog->findChild<QWidget*>("mdlViewport"));
        dialog->currentChanged(tmp.filePath("broken.spr"));
        auto* error = dialog->findChild<QLabel*>("resourcePreviewMessage");
        ASSERT_TRUE(error);
        ASSERT_TRUE(QTest::qWaitFor([&] { return error->isVisible() && error->text().contains("MDL"); }, 2000));
        EXPECT_FALSE(warning("2"));
        EXPECT_FALSE(dialog->findChild<QWidget*>("sprCanvas"));
    });
    EXPECT_TRUE(chooseVisualResource(&parent, tmp.filePath("model.spr"), "SPR (*.spr)").isEmpty());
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
    auto* assets = dynamic_cast<AssetManager*>(win.findChild<QWidget*>("assetManager"));
    auto* studio = dynamic_cast<EntityStudio*>(win.findChild<QWidget*>("mapStudio"));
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
    auto* listen = assets->findChild<QPushButton*>("assetOpen");
    ASSERT_TRUE(listen && listen->isEnabled());
    listen->click();
    auto* browser = win.findChild<QWidget*>("soundBrowser");
    ASSERT_TRUE(browser && browser->isVisible());
    EXPECT_EQ(browser->findChild<QLabel*>("soundTitle")->text(), "fan.wav");
    browser->window()->close();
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
    auto* assets = dynamic_cast<AssetManager*>(win.findChild<QWidget*>("assetManager"));
    auto* sprite = dynamic_cast<SpriteBrowser*>(win.findChild<QWidget*>("spriteBrowser"));
    auto* studio = dynamic_cast<EntityStudio*>(win.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(assets && sprite && studio);
    win.findChild<QAction*>("open_assetManager")->trigger();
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
        ASSERT_TRUE(assets->window()->grab().save(folder + "/asset-manager.png"));
    auto* open = assets->findChild<QPushButton*>("assetOpen");
    open->click();
    EXPECT_TRUE(win.findChild<QWidget*>("wadBrowser")->isVisible());
    EXPECT_TRUE(win.findChild<QLabel*>("wadDetails")->text().contains("alternate.wad"));
    win.findChild<QAction*>("open_assetManager")->trigger();
    ASSERT_TRUE(select(table, "beacon.spr"));
    open->click();
    EXPECT_TRUE(sprite->isVisible());
    auto* slider = sprite->findChild<QSlider*>("sprFrame");
    ASSERT_EQ(slider->maximum(), 3);
    auto* canvas = sprite->findChild<QWidget*>("sprCanvas");
    auto first = canvas->grab().toImage();
    slider->setValue(2);
    EXPECT_NE(first, canvas->grab().toImage());
    EXPECT_TRUE(sprite->findChild<QLabel*>("sprFrameInfo")->text().contains("48 × 48"));
    if (!folder.isEmpty())
        ASSERT_TRUE(sprite->window()->grab().save(folder + "/sprite-browser.png"));
    auto* play = sprite->findChild<QPushButton*>("sprPlay");
    play->click();
    EXPECT_TRUE(QTest::qWaitFor([&] { return slider->value() != 2; }, 1500));
    play->click();
    EXPECT_FALSE(sprite->openSprite(fixture("beacon.spr"), QString(64, '0')));
    auto baseline = MapDocument::read(fixture("beacon.map"));
    ASSERT_TRUE(baseline);
    win.findChild<QAction*>("open_assetManager")->trigger();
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
    ASSERT_TRUE(studio->isVisible());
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
