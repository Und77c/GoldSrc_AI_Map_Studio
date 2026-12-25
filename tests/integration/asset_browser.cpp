#include "tests/fixtures/synthetic.h"
#include "apps/desktop/asset_manager.h"
#include "apps/desktop/resource_file_dialog.h"
#include "apps/desktop/resource_browser.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/sprite_browser.h"
#include "apps/desktop/window.h"
#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QTreeView>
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
        if (!action) {
            auto* classes = d->findChild<QComboBox*>("assetClass");
            EXPECT_EQ(classes->maxVisibleItems(), 10);
            classes->setEditText("env_sprite");
            EXPECT_TRUE(classes->currentData(Qt::ToolTipRole).toString().isEmpty());
        }
        d->findChild<QLineEdit*>("assetOrigin")->setText(action ? "20 30 40" : "10 20 30");
        d->findChild<QDialogButtonBox*>()
            ->button(accept ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)
            ->click();
    });
}
TEST(ResourceBrowser, IndexedPathExpandsNestedFileInMatchingRootAndLooseFolder) {
    QTemporaryDir temp;
    const auto first = temp.filePath("first");
    const auto second = temp.filePath("second");
    for (const auto& root : {first, second}) {
        ASSERT_TRUE(QDir(root).mkpath("sound/ambience/room"));
        ASSERT_TRUE(writeFile(root + "/sound/ambience/room/fan.wav", fixture::pcmWave()));
    }
    ResourceBrowser browser(nullptr);
    browser.setRoots("Half-Life", {{"modDir", first}, {"baseDir", second}}, {}, {});
    const auto path = second + "/sound/ambience/room/fan.wav";
    ASSERT_TRUE(browser.openFile(path, "WAV", {}));
    browser.show();
    EXPECT_EQ(browser.findChild<QComboBox*>("resourceRoots")->currentData().toString(), second);
    auto check = [&](const QString& wanted) {
        auto* tree = browser.findChild<QTreeView*>("resourceFilesWAV");
        ASSERT_TRUE(tree);
        auto* files = qobject_cast<QFileSystemModel*>(tree->model());
        ASSERT_TRUE(files);
        ASSERT_TRUE(QTest::qWaitFor([&] {
            return files->filePath(tree->currentIndex()) == wanted && !tree->visualRect(tree->currentIndex()).isEmpty();
        }));
        EXPECT_TRUE(tree->selectionModel()->isSelected(tree->currentIndex()));
        EXPECT_EQ(browser.findChild<QLineEdit*>("resourcePathWAV")->text(), QDir::toNativeSeparators(wanted));
    };
    check(path);
    auto* filter = browser.findChild<QLineEdit*>("resourceFilterWAV");
    ASSERT_TRUE(filter);
    filter->setText("unrelated");
    ASSERT_TRUE(browser.openFile(path, "WAV", {}));
    check(path);
    const auto loose = temp.filePath("loose.wav");
    ASSERT_TRUE(writeFile(loose, fixture::pcmWave()));
    ASSERT_TRUE(browser.openFile(loose, "WAV", {}));
    check(loose);
}
TEST(AssetBrowser, PastedWindowsPathSelectsCorrectFileAndRejectsStaleTarget) {
    QTemporaryDir tmp;
    Project project;
    project.root = tmp.path();
    project.map = tmp.filePath("ref.map");
    ASSERT_TRUE(writeFile(project.map, "{\n\"classname\" \"env_sprite\"\n\"model\" \"sprites/fan.spr\"\n}\n"));
    for (const auto& name : {"First", "中文 Library, 2"}) {
        const auto folder = tmp.filePath(name);
        ASSERT_TRUE(QDir(folder).mkpath("sprites"));
        ASSERT_TRUE(QFile::copy(fixture("beacon.spr"), folder + "/sprites/fan.spr"));
        project.assetRoots << folder;
    }
    AssetManager panel;
    panel.resize(960, 680);
    const auto systemReveal = panel.revealFile;
    QString revealed;
    panel.revealFile = [&](const QString& path) { revealed = path; return true; };
    panel.setContext(project);
    panel.show();
    auto* table = panel.findChild<QTableView*>("assetTable");
    auto* mode = panel.findChild<QComboBox*>("assetMode");
    auto* search = panel.findChild<QLineEdit*>("assetFilter");
    auto* reveal = panel.findChild<QPushButton*>("assetReveal");
    auto* copy = panel.findChild<QPushButton*>("assetCopyPath");
    auto* choices = panel.findChild<QComboBox*>("assetCandidates");
    ASSERT_TRUE(table && mode && search && reveal && copy && choices);
    ASSERT_TRUE(QTest::qWaitFor([&]{ return choices->count() == 2; }));
    const auto wanted = QFileInfo(project.assetRoots.last() + "/sprites/fan.spr").canonicalFilePath();
    choices->setCurrentIndex(1);
    reveal->click();
    EXPECT_EQ(revealed, wanted);
    revealed.clear();
    search->setText("\"" + QDir::toNativeSeparators(wanted).toUpper() + "\"");
    EXPECT_EQ(mode->currentIndex(), 1);
    ASSERT_EQ(table->model()->rowCount(), 1);
    EXPECT_EQ(table->currentIndex().siblingAtColumn(4).data().toString(), wanted);
    if (QApplication::platformName() == "offscreen") {
        copy->click();
        EXPECT_EQ(QApplication::clipboard()->text(), QDir::toNativeSeparators(wanted));
    }
    const auto pathCell = table->visualRect(table->currentIndex().siblingAtColumn(4)).center();
    QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, pathCell);
    QTest::mouseDClick(table->viewport(), Qt::LeftButton, {}, pathCell);
    EXPECT_EQ(revealed, wanted);
    revealed.clear();
    const auto shots = qEnvironmentVariable("GAMS_ASSET_PATH_QA");
    if (!shots.isEmpty()) {
        QTest::qWait(100);
        EXPECT_TRUE(panel.grab().save(QDir(shots).filePath("selection.png")));
    }
    reveal->click();
    EXPECT_EQ(revealed, wanted);
    if (qEnvironmentVariableIsSet("GAMS_TEST_EXPLORER_REVEAL")) {
        ASSERT_TRUE(systemReveal(wanted));
        QTest::qWait(4500);
    }
    revealed.clear();
    ASSERT_TRUE(QFile::remove(wanted));
    reveal->click();
    EXPECT_TRUE(revealed.isEmpty());
    EXPECT_TRUE(panel.findChild<QLabel*>("assetStatus")->text().contains("刷新索引"));
    search->setText("not_found.spr");
    EXPECT_FALSE(reveal->isEnabled());
    EXPECT_FALSE(copy->isEnabled());
    mode->setCurrentIndex(0);
    search->setText("sprites\\fan.spr");
    EXPECT_EQ(mode->currentIndex(), 1);
    EXPECT_EQ(table->currentIndex().siblingAtColumn(4).data().toString(),
              QFileInfo(project.assetRoots.first() + "/sprites/fan.spr").canonicalFilePath());
}
TEST(AssetBrowser, OversizedLibraryListsFilesWithoutOpeningUnrelatedGamePaths) {
    QTemporaryDir temp;
    Project project;
    project.root = temp.filePath("library");
    ASSERT_TRUE(QDir().mkpath(project.root));
    QFile large(project.root + "/large.wav");
    ASSERT_TRUE(large.open(QIODevice::WriteOnly));
    ASSERT_TRUE(large.resize(2LL * 1024 * 1024 * 1024 + 1));
    large.close();
    ASSERT_TRUE(QFile::copy(fixture("beacon.spr"), project.root + "/beacon.spr"));
    ASSERT_TRUE(QDir(temp.path()).mkpath("other"));
    ASSERT_TRUE(QFile::copy(fixture("beacon.spr"), temp.filePath("other/unrelated.spr")));
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/resources", QVariantMap{{"modDir", temp.filePath("other")}});
    AssetManager panel;
    panel.resize(960, 680);
    panel.setContext(project);
    panel.show();
    auto* table = panel.findChild<QTableView*>("assetTable");
    ASSERT_TRUE(QTest::qWaitFor([&]{ return select(table, "beacon.spr"); }));
    EXPECT_EQ(table->model()->rowCount(), 2);
    EXPECT_EQ(table->currentIndex().siblingAtColumn(3).data().toString(), "仅路径");
    EXPECT_TRUE(panel.findChild<QLabel*>("assetStatus")->text().contains("2 GiB"));
    EXPECT_FALSE(panel.evidence());
    const auto shots = qEnvironmentVariable("GAMS_ASSET_PATH_QA");
    if (!shots.isEmpty()) {
        QTest::qWait(100);
        EXPECT_TRUE(panel.grab().save(QDir(shots).filePath("large.png")));
    }
    QString opened;
    panel.openFile = [&](const QString& path, const QString&, int, const QString& hash) {
        opened = path;
        EXPECT_TRUE(hash.isEmpty());
        return true;
    };
    panel.findChild<QPushButton*>("assetOpen")->click();
    EXPECT_EQ(opened, QFileInfo(project.root + "/beacon.spr").canonicalFilePath());
}
TEST(ResourceBrowser, GameDirectoryChangesAllTabsWithoutReopening) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto first = tmp.filePath("game A/cstrike");
    const auto second = tmp.filePath("game B/custom");
    for (const auto& root : {first, second}) {
        for (auto folder : {"models", "sprites", "sound/ambience", "gfx/env"})
            ASSERT_TRUE(QDir(root).mkpath(folder));
        const QString name = root == first ? "dawn" : "night";
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                                root + "/models/" + name + ".mdl"));
        ASSERT_TRUE(QFile::copy(fixture("beacon.spr"), root + "/sprites/" + name + ".spr"));
        ASSERT_TRUE(writeFile(root + "/sound/ambience/" + name + ".wav", fixture::pcmWave()));
        const auto tga = QByteArray::fromHex("000002000000000000000000800080001820") + QByteArray(128*128*3, 'x');
        for (auto side : {"rt","lf","bk","ft","up","dn"})
            ASSERT_TRUE(writeFile(root + "/gfx/env/" + name + side + ".tga", tga));
    }
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/game/resources", QVariantMap{{"baseDir",tmp.filePath("game A")}});
    Window win;
    win.show();
    auto* open = win.findChild<QAction*>("open_resourceBrowser");
    ASSERT_TRUE(open);
    open->trigger();
    auto* browser = win.findChild<QWidget*>("resourceBrowser");
    auto* tabs = win.findChild<QTabWidget*>("resourceTabs");
    auto* roots = win.findChild<QComboBox*>("resourceRoots");
    ASSERT_TRUE(browser && tabs && roots);
    ASSERT_EQ(tabs->count(), 7);
    auto* indexPage = win.findChild<QWidget*>("assetManager");
    ASSERT_TRUE(indexPage);
    auto* dialog = browser->window();
    auto check = [&](const QString& root, const QString& name) {
        ASSERT_EQ(tabs->widget(4), indexPage);
        EXPECT_EQ(tabs->widget(5), win.findChild<QWidget*>("projectExplorer"));
        EXPECT_EQ(tabs->widget(6), win.findChild<QWidget*>("wadBrowser"));
        tabs->setCurrentWidget(indexPage);
        EXPECT_FALSE(roots->isVisible());
        ASSERT_EQ(roots->currentData().toString(), root);
        int index = 0;
        for (const auto& [type, folder] : {std::pair{"MDL","models"}, {"SPR","sprites"}, {"WAV","sound"}}) {
            tabs->setCurrentIndex(index++);
            auto* tree = tabs->currentWidget()->findChild<QTreeView*>(QString("resourceFiles") + type);
            ASSERT_TRUE(tree && tree->isVisible());
            auto* files = qobject_cast<QFileSystemModel*>(tree->model());
            ASSERT_TRUE(files);
            const auto path = root + "/" + folder;
            EXPECT_EQ(files->filePath(tree->rootIndex()), path);
            const auto file = path + (index == 3 ? "/ambience/" : "/") + name + "." + QString(type).toLower();
            if (index == 3) tree->expand(files->index(path + "/ambience"));
            ASSERT_TRUE(QTest::qWaitFor([&] { return files->index(file).isValid(); }));
            tree->setCurrentIndex(files->index(file));
            if (index == 1) EXPECT_EQ(browser->findChild<QComboBox*>("mdlSiblings")->currentText(), name + ".mdl");
            if (index == 2) EXPECT_TRUE(browser->findChild<QPushButton*>("sprPlay")->isEnabled());
            if (index == 3) EXPECT_EQ(browser->findChild<QLabel*>("soundTitle")->text(), name + ".wav");
            const auto out = qEnvironmentVariable("GAMS_RESOURCE_SCREENSHOTS");
            if (!out.isEmpty()) ASSERT_TRUE(dialog->grab().save(QDir(out).filePath(QString(type) + ".png")));
        }
        tabs->setCurrentIndex(3);
        auto* names = browser->findChild<QListWidget*>("skyNames");
        ASSERT_TRUE(names && names->count() == 1);
        EXPECT_EQ(names->item(0)->text(), name);
        ASSERT_TRUE(QTest::qWaitFor([&] { return browser->findChild<QLabel*>("skyStatus")->text().contains("6/6"); }));
        EXPECT_FALSE(browser->findChild<QPushButton*>("useSkybox"));
        const auto out = qEnvironmentVariable("GAMS_RESOURCE_SCREENSHOTS");
        if (!out.isEmpty()) ASSERT_TRUE(dialog->grab().save(QDir(out).filePath("sky.png")));
    };
    check(first, "dawn");
    QTimer::singleShot(0, &win, [&] {
        auto* config = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(config);
        const auto close = qScopeGuard([&] { config->reject(); });
        config->findChild<QLineEdit*>("profile_gameExe")->setText(tmp.filePath("game B/hl.exe"));
        config->findChild<QLineEdit*>("profile_modDir")->setText("custom");
        EXPECT_EQ(roots->currentData().toString(), first);
        config->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
        EXPECT_EQ(roots->currentData().toString(), second);
        config->findChild<QLineEdit*>("profile_modDir")->setText(first);
    });
    win.findChild<QAction*>("configureStudio")->trigger();
    ASSERT_TRUE(dialog->isVisible());
    EXPECT_EQ(tabs->currentIndex(), 3);
    EXPECT_TRUE(browser->findChild<QComboBox*>("mdlSiblings")->currentText().isEmpty());
    EXPECT_FALSE(browser->findChild<QPushButton*>("sprPlay")->isEnabled());
    EXPECT_TRUE(browser->findChild<QLabel*>("soundTitle")->toolTip().isEmpty());
    check(second, "night");
    roots->setCurrentIndex(roots->findData(first));
    EXPECT_EQ(browser->findChild<QListWidget*>("skyNames")->item(0)->text(), "dawn");
}

TEST(ResourceBrowser, AppliedGameDirectoryReachesOtherMapWindows) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    ASSERT_TRUE(QDir(tmp.path()).mkpath("models"));
    MapWorkspace host;
    host.show();
    auto* first = host.activeDocument();
    ASSERT_TRUE(first);
    auto* roots = first->findChild<QComboBox*>("resourceRoots");
    ASSERT_TRUE(roots);
    const auto second = host.open([](Window&) -> Result<bool> { return true; });
    ASSERT_TRUE(second);
    QTimer::singleShot(0, &host, [&] {
        auto* config = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(config);
        config->findChild<QLineEdit*>("profile_modDir")->setText(tmp.path());
        config->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    second.value()->findChild<QAction*>("configureStudio")->trigger();
    EXPECT_EQ(roots->currentData().toString(), tmp.path());
    EXPECT_EQ(second.value()->findChild<QComboBox*>("resourceRoots")->currentData().toString(), tmp.path());
}

TEST(ResourceBrowser, MissingFoldersDoNotShowTheOldGame) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    ASSERT_TRUE(QDir(tmp.path()).mkpath("mod/sound"));
    ResourceBrowser browser(nullptr);
    browser.setRoots("Half-Life", {{"modDir", tmp.filePath("mod")}}, {}, {});
    ASSERT_TRUE(browser.findChild<QTreeView*>("resourceFilesWAV"));
    browser.setRoots("Half-Life", {{"modDir", tmp.filePath("missing")}}, {}, {});
    EXPECT_FALSE(browser.findChild<QTreeView*>("resourceFilesWAV"));
    EXPECT_EQ(browser.findChild<QListWidget*>("skyNames")->count(), 0);
    browser.setRoots("Half-Life", {}, {}, {});
    EXPECT_EQ(browser.findChild<QComboBox*>("resourceRoots")->count(), 0);
    EXPECT_TRUE(browser.findChild<QLineEdit*>("resourcePathMDL")->text().isEmpty());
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
TEST(AssetBrowser, ChangingScopeUsesTheDraftOrTheBoundProjectAndKeepsSnapshotsSeparate) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    Project project;
    project.root = tmp.path();
    project.map = tmp.filePath("project.map");
    const auto other = tmp.filePath("other.map");
    const QByteArray world = "{\n\"classname\" \"worldspawn\"\n}\n";
    ASSERT_TRUE(writeFile(project.map, world));
    ASSERT_TRUE(writeFile(other, world));
    Window win;
    ASSERT_TRUE(win.createProject(project));
    auto* studio = dynamic_cast<EntityStudio*>(win.findChild<QWidget*>("mapStudio"));
    auto* assets = dynamic_cast<AssetManager*>(win.findChild<QWidget*>("assetManager"));
    ASSERT_TRUE(studio && assets && studio->openMap(other));
    auto* scope = assets->findChild<QComboBox*>("assetScope");
    ASSERT_TRUE(scope && !scope->isHidden() && scope->isEnabled());
    EXPECT_EQ(assets->placementMap(), other);
    scope->setCurrentIndex(1);
    EXPECT_EQ(assets->placementMap(), project.map);
    scope->setCurrentIndex(0);
    EXPECT_EQ(assets->placementMap(), other);
    assets->setContext(project, "snapshot");
    EXPECT_TRUE(scope->isHidden());
    EXPECT_FALSE(assets->evidence());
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
    auto* scope = assets->findChild<QComboBox*>("assetScope");
    ASSERT_TRUE(scope && scope->isVisible() && scope->isEnabled());
    EXPECT_EQ(scope->currentIndex(), 0);
    scope->setCurrentIndex(1);
    EXPECT_EQ(scope->currentIndex(), 1);
    action->trigger();
    EXPECT_EQ(scope->currentIndex(), 0);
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
    auto showIndex = [&] {
        win.findChild<QAction*>("open_resourceBrowser")->trigger();
        win.findChild<QTabWidget*>("resourceTabs")->setCurrentWidget(assets);
        EXPECT_TRUE(assets->isVisible());
    };
    showIndex();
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
    QString wadPath;
    assets->revealFile = [&](const QString& path) { wadPath = path; return true; };
    assets->findChild<QPushButton*>("assetReveal")->click();
    EXPECT_TRUE(wadPath.endsWith("/alternate.wad"));
    auto folder = qEnvironmentVariable("GAMS_P43_IMAGES");
    if (!folder.isEmpty())
        ASSERT_TRUE(assets->window()->grab().save(folder + "/asset-manager.png"));
    auto* open = assets->findChild<QPushButton*>("assetOpen");
    open->click();
    EXPECT_TRUE(win.findChild<QWidget*>("wadBrowser")->isVisible());
    EXPECT_TRUE(win.findChild<QLabel*>("wadDetails")->text().contains("alternate.wad"));
    showIndex();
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
    showIndex();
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
