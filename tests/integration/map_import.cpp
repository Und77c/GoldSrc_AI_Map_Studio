#include "apps/desktop/brush_scene.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/map_import.h"
#include "apps/desktop/user_preferences.h"
#include "apps/desktop/window.h"
#include "core/map_core/map_copy.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QFileDialog>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPushButton>
#include <QTabBar>
#include <QToolButton>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QMessageBox>
#include <QScopeGuard>
#include <QtEndian>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

using namespace gams;
namespace {
QString fixture(const QString& name) { return QString(GAMS_SOURCE_DIR) + "/tests/fixtures/" + name; }
bool writeInput(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
} // namespace

namespace {
bool dropUrls(QWidget& target, const QList<QUrl>& urls, Qt::DropActions actions = Qt::CopyAction | Qt::MoveAction) {
    QMimeData mime;
    mime.setUrls(urls);
    const auto center = target.rect().center();
    QDragEnterEvent enter(center,actions,&mime,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&target,&enter);
    if (!enter.isAccepted()) return false;
    EXPECT_EQ(enter.dropAction(),Qt::CopyAction);
    QDropEvent drop(center,actions,&mime,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&target,&drop);
    EXPECT_EQ(drop.dropAction(),Qt::CopyAction);
    return drop.isAccepted();
}
}

TEST(MapLaunch, ChooseNewCreatesOnlyOneMapAndDelaysGuide) {
    const auto oldIcon = QApplication::windowIcon();
    QApplication::setWindowIcon(QIcon(QStringLiteral(GAMS_SOURCE_DIR "/resources/icons/gams.png")));
    const auto restore = qScopeGuard([&] { QApplication::setWindowIcon(oldIcon); });
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(940,620);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    EXPECT_TRUE(host.documents().isEmpty());
    EXPECT_FALSE(host.activeDocument());
    EXPECT_FALSE(host.findChild<QWidget*>("beginnerWelcome"));
    auto* load = host.findChild<QPushButton*>("startLoad");
    auto* create = host.findChild<QPushButton*>("startNew");
    ASSERT_TRUE(load && create && load->isVisible() && create->isVisible());
    EXPECT_EQ(load->text(),"加载地图");
    EXPECT_EQ(create->text(),"新建地图");
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(host.grab().save(shots+"/welcome.png"));
    QTest::mouseClick(create,Qt::LeftButton);
    QApplication::processEvents();
    ASSERT_EQ(host.documents().size(),1);
    auto* page = host.activeDocument();
    ASSERT_TRUE(page);
    auto* studio = static_cast<EntityStudio*>(page->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->draft());
    EXPECT_FALSE(studio->draft()->dirty());
    EXPECT_EQ(studio->draft()->document().entities().size(),1);
    EXPECT_TRUE(recentMaps().isEmpty());
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    EXPECT_FALSE(host.findChild<QWidget*>("mapStartPage"));
    EXPECT_TRUE(userPreferences::store().value("assistant/beginnerGuideShown").toBool());
    EXPECT_TRUE(page->findChild<QWidget*>("cameraView")->isVisible());
}

TEST(MapLaunch, CancelPickerStaysOnStartAndLoadOpensWithoutBlankTab) {
    const auto previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,previous); });
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    const auto path = fixture("room/room.map");
    for (bool accept : {false,true}) {
        auto* load = host.findChild<QPushButton*>("startLoad");
        ASSERT_TRUE(load && load->isVisible());
        bool visited = false;
        QTimer::singleShot(0,&host,[&] {
            auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(picker);
            visited = true;
            if (accept) {
                picker->selectFile(path);
                static_cast<QDialog*>(picker)->accept();
            }
            if (picker->isVisible()) picker->reject();
        });
        if (accept) QTest::mouseClick(load,Qt::LeftButton);
        else QTest::keyClick(&host,Qt::Key_O,Qt::ControlModifier);
        ASSERT_TRUE(visited);
        EXPECT_EQ(host.documents().size(),accept ? 1 : 0);
    }
    ASSERT_TRUE(host.activeDocument());
    EXPECT_TRUE(host.windowTitle().contains("room.map"));
    EXPECT_EQ(host.findChild<QTabBar*>("mapDocumentTabs")->count(),1);
    ASSERT_EQ(recentMaps().size(),1);
    EXPECT_EQ(QFileInfo(recentMaps().first().path),QFileInfo(path));
}

TEST(MapLaunch, NewShortcutAndCloseBeforeChoosing) {
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    EXPECT_TRUE(host.close());
    EXPECT_TRUE(host.documents().isEmpty());
    MapWorkspace again(MapWorkspace::Start::Choose);
    again.show();
    again.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&again));
    QTest::keyClick(&again,Qt::Key_N,Qt::ControlModifier);
    ASSERT_EQ(again.documents().size(),1);
    ASSERT_TRUE(again.activeDocument());
    EXPECT_TRUE(again.close());
}

TEST(MapLaunch, DropsOpenLocalMapsOnlyAndReuseDirtyTabs) {
    QTemporaryDir dir;
    const auto first = dir.filePath("中文 房间.MAP");
    const auto second = dir.filePath("second.map");
    const auto ignored = dir.filePath("skip.txt");
    const auto folder = dir.filePath("folder.map");
    ASSERT_TRUE(QDir().mkdir(folder));
    ASSERT_TRUE(QFile::copy(fixture("room/room.map"),first));
    ASSERT_TRUE(QFile::copy(fixture("room/grid.wad"),dir.filePath("grid.wad")));
    ASSERT_TRUE(QFile::copy(first,second));
    ASSERT_TRUE(QFile::copy(first,ignored));
    const auto before = hashFile(first).value();
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(1200,800);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    const auto a = QUrl::fromLocalFile(first), b = QUrl::fromLocalFile(second);
    const auto text = QUrl::fromLocalFile(ignored);
    const QUrl web("https://example.invalid/remote.map");
    EXPECT_FALSE(dropUrls(host,{web,text,QUrl::fromLocalFile(folder),QUrl::fromLocalFile(dir.filePath("missing.map"))}));
    EXPECT_FALSE(dropUrls(host,{a},Qt::MoveAction));
    ASSERT_TRUE(host.documents().isEmpty());
    auto* start = host.findChild<QWidget*>("mapStartPage");
    ASSERT_TRUE(start);
    ASSERT_TRUE(dropUrls(*start,{web,text,a,a}));
    ASSERT_TRUE(QTest::qWaitFor([&] { return host.documents().size()==1; }));
    auto* original = host.activeDocument();
    ASSERT_TRUE(original);
    auto* studio = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    EXPECT_EQ(QFileInfo(studio->openedPath()),QFileInfo(first));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-16,-16,-16},{16,16,16},"GRID"));
    studio->refreshDraft();
    const auto id = draft.documentId();
    const auto rev = draft.revision();
    auto* view = original->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view && view->isVisible());
    ASSERT_TRUE(dropUrls(*view,{a,b,text,b}));
    ASSERT_TRUE(QTest::qWaitFor([&] { return host.documents().size()==2; }));
    EXPECT_NE(host.activeDocument(),original);
    auto* next = static_cast<EntityStudio*>(host.activeDocument()->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(next);
    EXPECT_EQ(QFileInfo(next->openedPath()),QFileInfo(second));
    EXPECT_TRUE(host.windowTitle().contains("second.map")) << host.windowTitle().toStdString();
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(tabs && tabs->isVisible());
    EXPECT_EQ(tabs->count(),2);
    EXPECT_EQ(tabs->tabText(tabs->currentIndex()),"second.map");
    ASSERT_TRUE(dropUrls(*tabs,{a}));
    ASSERT_TRUE(QTest::qWaitFor([&] { return host.activeDocument()==original; }));
    ASSERT_EQ(host.documents().size(),2);
    EXPECT_EQ(studio->activeDraft()->documentId(),id);
    EXPECT_EQ(studio->activeDraft()->revision(),rev);
    EXPECT_TRUE(studio->activeDraft()->dirty());
    EXPECT_EQ(hashFile(first).value(),before);
    const auto recent = recentMaps();
    ASSERT_EQ(recent.size(),2);
    EXPECT_EQ(recent.at(0).path,first);
    EXPECT_EQ(recent.at(1).path,second);
    EXPECT_EQ(QFileInfo(mapOpenDirectory({})),QFileInfo(dir.path()));
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(host.grab().save(shots+"/dropped.png"));
}

TEST(MapLaunch, BrokenDropCanRetryAndFileArgumentsSkipBlankMap) {
    QTemporaryDir dir;
    const auto broken = dir.filePath("broken.map");
    ASSERT_TRUE(QFile::copy(fixture("room/room.map"),broken));
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    QTimer dismiss;
    bool warned = false;
    QObject::connect(&dismiss,&QTimer::timeout,[&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            warned |= box->text().contains("broken.map");
            box->accept();
        }
    });
    dismiss.start(10);
    ASSERT_TRUE(dropUrls(host,{QUrl::fromLocalFile(broken)}));
    // The file can disappear after Windows delivers the drop. Malformed
    // syntax alone is recoverable in the MAP reader and still opens a tab.
    ASSERT_TRUE(QFile::rename(broken,dir.filePath("moved.map")));
    ASSERT_TRUE(QTest::qWaitFor([&] { return warned; }));
    ASSERT_TRUE(host.documents().isEmpty());
    EXPECT_TRUE(recentMaps().isEmpty());
    EXPECT_TRUE(host.findChild<QWidget*>("mapStartPage")->isVisible());
    const auto path = fixture("room/room.map");
    host.openStartupMaps({"--ignored",path,path});
    ASSERT_EQ(host.documents().size(),1);
    EXPECT_TRUE(host.windowTitle().contains("room.map"));
    host.requestClose(host.activeDocument());
    ASSERT_TRUE(host.documents().isEmpty());
    ASSERT_TRUE(dropUrls(host,{QUrl::fromLocalFile(path)}));
    EXPECT_TRUE(QTest::qWaitFor([&] { return host.documents().size()==1; }));
}

TEST(MapLaunch, ClosingLastTabRefreshesRecentRowsAndAllowsImmediateReopen) {
    QTemporaryDir dir;
    const auto first = dir.filePath("训练场.map");
    const auto second = dir.filePath("港口.map");
    ASSERT_TRUE(QFile::copy(fixture("room/room.map"),first));
    ASSERT_TRUE(QFile::copy(first,second));
    const auto icon = QApplication::windowIcon();
    QApplication::setWindowIcon(QIcon(QStringLiteral(GAMS_SOURCE_DIR "/resources/icons/gams.png")));
    const auto restore = qScopeGuard([&] { QApplication::setWindowIcon(icon); });
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(940,620);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    auto* list = host.findChild<QToolButton*>("mapDocumentList");
    ASSERT_TRUE(tabs && list);
    host.openStartupMaps({first,second});
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    ASSERT_EQ(tabs->count(),2);
    tabs->tabCloseRequested(1);
    ASSERT_EQ(tabs->count(),1);
    ASSERT_TRUE(host.activeDocument());
    EXPECT_TRUE(tabs->isVisible());
    EXPECT_FALSE(host.findChild<QWidget*>("mapStartPage"));
    tabs->tabCloseRequested(0);
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
    auto* start = host.findChild<QWidget*>("mapStartPage");
    ASSERT_TRUE(start && start->isVisible());
    EXPECT_TRUE(host.documents().isEmpty());
    EXPECT_FALSE(tabs->isVisible() || list->isVisible());
    auto rows = start->findChildren<QPushButton*>("recentMapOpen");
    ASSERT_EQ(rows.size(),2);
    EXPECT_EQ(rows[0]->toolTip(),QDir::toNativeSeparators(second));
    EXPECT_EQ(rows[1]->toolTip(),QDir::toNativeSeparators(first));
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(host.grab().save(shots+"/returned.png"));
    QTest::mouseClick(rows[1],Qt::LeftButton);
    ASSERT_EQ(tabs->count(),1);
    EXPECT_TRUE(tabs->isVisible() && list->isVisible());
    EXPECT_EQ(tabs->tabData(0).toString(),first);
    host.requestClose(host.activeDocument());
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    ASSERT_EQ(host.findChildren<QWidget*>("mapStartPage").size(),1);
    rows = host.findChildren<QPushButton*>("recentMapOpen");
    ASSERT_EQ(rows.size(),2);
    EXPECT_EQ(rows[0]->toolTip(),QDir::toNativeSeparators(first));
    EXPECT_EQ(rows[1]->toolTip(),QDir::toNativeSeparators(second));
    host.showMaximized();
    QApplication::processEvents();
    EXPECT_FALSE(tabs->isVisible() || list->isVisible());
    EXPECT_TRUE(host.close());
}

TEST(MapLaunch, CancelClosingLastDirtyMapKeepsTheDraftUntilDiscard) {
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    QTest::mouseClick(host.findChild<QPushButton*>("startNew"),Qt::LeftButton);
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    auto* page = host.activeDocument();
    ASSERT_TRUE(page);
    auto* studio = static_cast<EntityStudio*>(page->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    ASSERT_TRUE(studio->activeDraft()->addBox({0,0,0},{64,64,64},"GRID"));
    studio->refreshDraft();
    for (const auto choice : {QMessageBox::Cancel,QMessageBox::Discard}) {
        bool asked = false;
        QTimer::singleShot(0,&host,[&] {
            auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_TRUE(prompt);
            asked = true;
            prompt->button(choice)->click();
        });
        host.requestClose(page);
        ASSERT_TRUE(asked);
        if (choice==QMessageBox::Cancel) {
            ASSERT_EQ(host.activeDocument(),page);
            EXPECT_TRUE(studio->activeDraft()->dirty());
            EXPECT_FALSE(host.findChild<QWidget*>("mapStartPage"));
        }
    }
    ASSERT_TRUE(host.documents().isEmpty());
    auto* empty = host.findChild<QLabel*>("recentEmpty");
    EXPECT_TRUE(empty && empty->isVisible());
    EXPECT_TRUE(recentMaps().isEmpty());
}

// Changing settings directories forces Qt to read the saved list from disk.
static bool reloadProfile(const QString& profile) {
    if (!QDir().mkpath(profile+"/GAMS")) return false;
    userPreferences::store().sync();
    const auto settings = QFileInfo(userPreferences::store().fileName());
    if (!QFile::copy(settings.absoluteFilePath(),profile+"/GAMS/"+settings.fileName())) return false;
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile);
    return true;
}

TEST(RecentMaps, RestartShowsDifferentFoldersAndOneClickOpensTheChosenMap) {
    QTemporaryDir dir;
    const auto icon = QApplication::windowIcon();
    QApplication::setWindowIcon(QIcon(QStringLiteral(GAMS_SOURCE_DIR "/resources/icons/gams.png")));
    const auto restore = qScopeGuard([&] { QApplication::setWindowIcon(icon); });
    const auto north = dir.filePath("北区/训练场.MAP");
    const auto south = dir.filePath("南区/训练场.MAP");
    for (const auto& file : {north,south}) {
        ASSERT_TRUE(QDir().mkpath(QFileInfo(file).absolutePath()));
        ASSERT_TRUE(QFile::copy(fixture("room/room.map"),file));
    }
    {
        MapWorkspace host(MapWorkspace::Start::Choose);
        host.show();
        host.openStartupMaps({north,south});
        ASSERT_EQ(host.documents().size(),2);
    }
    ASSERT_TRUE(reloadProfile(dir.filePath("restart")));
    MapWorkspace next(MapWorkspace::Start::Choose);
    next.resize(940,620);
    next.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&next));
    const auto rows = next.findChildren<QPushButton*>("recentMapOpen");
    ASSERT_EQ(rows.size(),2);
    EXPECT_TRUE(rows[0]->isVisible() && rows[1]->isVisible());
    EXPECT_EQ(rows[0]->toolTip(),QDir::toNativeSeparators(south));
    EXPECT_EQ(rows[1]->toolTip(),QDir::toNativeSeparators(north));
    QTest::mouseClick(rows[1],Qt::LeftButton);
    ASSERT_EQ(next.documents().size(),1);
    auto* studio = static_cast<EntityStudio*>(next.activeDocument()->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->draft());
    EXPECT_EQ(studio->openedPath(),north);
    EXPECT_FALSE(studio->draft()->dirty());
    ASSERT_EQ(recentMaps().size(),2);
    EXPECT_EQ(recentMaps().first().path,north);
}

TEST(RecentMaps, MissingFileKeepsWelcomeAndRemovingHistoryNeverDeletesFiles) {
    QTemporaryDir dir;
    const auto valid = dir.filePath("room.map");
    const auto moved = dir.filePath("old.map");
    ASSERT_TRUE(QFile::copy(fixture("room/room.map"),valid));
    ASSERT_TRUE(QFile::copy(valid,moved));
    const auto hash = hashFile(valid).value();
    rememberOpenedMap(valid);
    rememberOpenedMap(moved);
    ASSERT_TRUE(QFile::rename(moved,dir.filePath("new.map")));
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    const auto files = host.findChildren<QPushButton*>("recentMapOpen");
    const auto remove = host.findChildren<QToolButton*>("recentMapRemove");
    ASSERT_EQ(files.size(),2);
    ASSERT_EQ(remove.size(),2);
    QTest::mouseClick(files.first(),Qt::LeftButton);
    auto* error = host.findChild<QLabel*>("recentError");
    ASSERT_TRUE(error && error->isVisible());
    EXPECT_TRUE(error->text().contains("old.map"));
    EXPECT_TRUE(host.documents().isEmpty());
    EXPECT_EQ(recentMaps().size(),2);
    QTest::mouseClick(remove.first(),Qt::LeftButton);
    EXPECT_FALSE(error->isVisible());
    ASSERT_TRUE(reloadProfile(dir.filePath("one")));
    ASSERT_EQ(recentMaps().size(),1);
    EXPECT_EQ(recentMaps().first().path,valid);
    QTest::mouseClick(remove.last(),Qt::LeftButton);
    EXPECT_TRUE(host.findChild<QLabel*>("recentEmpty")->isVisible());
    ASSERT_TRUE(reloadProfile(dir.filePath("empty")));
    EXPECT_TRUE(recentMaps().isEmpty());
    EXPECT_EQ(hashFile(valid).value(),hash);
    EXPECT_EQ(hashFile(dir.filePath("new.map")).value(),hash);
    MapWorkspace again(MapWorkspace::Start::Choose);
    EXPECT_TRUE(again.findChildren<QPushButton*>("recentMapOpen").isEmpty());
}

TEST(RecentMaps, TenMostRecentFilesScrollWithoutDuplicatesAndRetainImportChoice) {
    const auto icon = QApplication::windowIcon();
    QApplication::setWindowIcon(QIcon(QStringLiteral(GAMS_SOURCE_DIR "/resources/icons/gams.png")));
    const auto restore = qScopeGuard([&] { QApplication::setWindowIcon(icon); });
    const auto root = QDir::rootPath()+"GAMS/maps/";
    const QStringList files{"old.map","older.map","arena.map","canyon.map","tunnel.map","test.map",
        "workshop/warehouse.rmf","港口/harbor.bsp","比赛地图/训练场.map","练习地图/训练场.map",
        "Quake II/base.map","KZ/kz_stone.map"};
    for (const auto& file : files)
        rememberOpenedMap(root+file,file.startsWith("Quake") ? "Quake II MAP (*.map)" : "");
    rememberOpenedMap(root+files.last());
    const auto items = recentMaps();
    ASSERT_EQ(items.size(),10);
    EXPECT_EQ(items.front().path,root+files.last());
    EXPECT_EQ(items.last().path,root+"arena.map");
    EXPECT_EQ(items[1].filter,"Quake II MAP (*.map)");
    MapWorkspace host(MapWorkspace::Start::Choose);
    host.resize(940,620);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    auto* list = host.findChild<QScrollArea*>("recentMaps");
    ASSERT_TRUE(list && list->isVisible());
    EXPECT_EQ(list->findChildren<QPushButton*>("recentMapOpen").size(),10);
    EXPECT_GT(list->verticalScrollBar()->maximum(),0);
    const auto shots = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!shots.isEmpty()) EXPECT_TRUE(host.grab().save(shots+"/recent.png"));
    list->verticalScrollBar()->setValue(list->verticalScrollBar()->maximum());
    EXPECT_FALSE(list->findChildren<QPushButton*>("recentMapOpen").last()->visibleRegion().isEmpty());
}

TEST(RecentMaps, BspAndImportedMapReopenFromTheOriginalSource) {
    const auto bsp = fixture("compiled/room.bsp");
    const auto source = fixture("map_import/room122.jmf");
    rememberOpenedMap(bsp);
    {
        MapWorkspace host(MapWorkspace::Start::Choose);
        host.show();
        auto* file = host.findChild<QPushButton*>("recentMapOpen");
        ASSERT_TRUE(file);
        QTest::mouseClick(file,Qt::LeftButton);
        EXPECT_TRUE(host.activeBsp());
        EXPECT_TRUE(host.documents().isEmpty());
    }
    rememberOpenedMap(source);
    MapWorkspace next(MapWorkspace::Start::Choose);
    next.show();
    auto* first = next.findChild<QPushButton*>("recentMapOpen");
    ASSERT_TRUE(first);
    QTest::mouseClick(first,Qt::LeftButton);
    ASSERT_EQ(next.documents().size(),1);
    auto* studio = static_cast<EntityStudio*>(next.activeDocument()->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->isImported());
    EXPECT_NE(studio->draft()->sourcePath(),source);
    EXPECT_EQ(QFileInfo(recentMaps().first().path),QFileInfo(source));
}

TEST(MapImport, EditorProjectsPreserveBrushesEntitiesAndMapping) {
    EntityStudio studio;
    for (const auto& name : {"room121.jmf", "room122.jmf", "room.rmf", "room.vmf"}) {
        SCOPED_TRACE(name);
        const auto path = fixture("map_import/" + QString(name));
        const auto originalHash = hashFile(path).value();
        ASSERT_TRUE(studio.openMap(path)) << studio.openError().toStdString();
        EXPECT_TRUE(studio.isImported());
        const auto& draft = *studio.draft();
        EXPECT_NE(path, draft.sourcePath());
        const auto& entities = draft.document().entities();
        ASSERT_EQ(3, entities.size());
        const auto scene = BrushScene::build(draft);
        EXPECT_EQ(6, scene.brushes.size());
        EXPECT_EQ(0, scene.omitted);
        ASSERT_EQ(2, scene.points.size());
        EXPECT_EQ(QVector3D(0, 0, 48), scene.points.first().position);
        ASSERT_EQ(6, entities[0].brushes.size());
        for (const auto& brush : entities[0].brushes)
            ASSERT_EQ(6, brush.faces.size());
        const auto& face = entities[0].brushes.first().faces.first();
        EXPECT_EQ(MapProjection::Valve220, face.projection);
        EXPECT_DOUBLE_EQ(1, face.axes[0][1]);
        EXPECT_EQ("GRID", draft.document().view(face.texture).toByteArray());
        EXPECT_EQ(originalHash, hashFile(path).value());
    }
}

TEST(MapImport, SidecarWadAndNestedResourcesLoadWithoutChangingTheDraft) {
    QTemporaryDir dir;
    ASSERT_TRUE(QDir(dir.path()).mkpath("demo/models"));
    ASSERT_TRUE(QFile::copy(fixture("mdl/workshop_fan.mdl"), dir.filePath("demo/models/fan.mdl")));
    auto bytes = readMapBytes(fixture("wad/workshop.wad")).value();
    const int table = qFromLittleEndian<qint32>(bytes.constData() + 8);
    // Invalidate one texture while leaving a second one readable.
    ASSERT_EQ(quint8(bytes[table + 12]), 0x43);
    bytes[table + 13] = 1;
    const QString damaged = QString::fromLatin1(bytes.constData() + table + 16);
    const auto wad = dir.filePath("art.wad");
    ASSERT_TRUE(writeInput(wad, bytes));
    const auto path = dir.filePath("demo.ent");
    ASSERT_TRUE(writeInput(path, "{\"classname\" \"worldspawn\"}\n"
                                 "{\"classname\" \"cycler_sprite\" \"model\" \"models/fan.mdl\"}\n"
                                 "{\"classname\" \"ambient_generic\" \"message\" \"ambience/missing.wav\"}\n"));
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* messages = window.findChild<QDockWidget*>("editorMessages")->findChild<QPlainTextEdit*>();
    ASSERT_TRUE(studio && editor && messages);
    ASSERT_TRUE(studio->openMap(path));
    EXPECT_FALSE(studio->draft()->dirty());
    EXPECT_TRUE(editor->hasMaterial("BRICK_OXIDE") || editor->hasMaterial("GAMS_RELAY"));
    EXPECT_FALSE(editor->hasMaterial(damaged));
    ASSERT_TRUE(QTest::qWaitFor([&] { return messages->toPlainText().contains("ambience/missing.wav"); }));
    EXPECT_TRUE(messages->toPlainText().contains("art.wad · " + damaged));
    EXPECT_FALSE(messages->toPlainText().contains("models/fan.mdl"));
    EXPECT_EQ(readMapBytes(wad).value(), bytes);
    const auto next = dir.filePath("other.map");
    ASSERT_TRUE(writeInput(next, "{\"classname\" \"worldspawn\"}\n"));
    ASSERT_TRUE(studio->openMap(next));
    EXPECT_FALSE(editor->hasMaterial("BRICK_OXIDE"));
    EXPECT_FALSE(editor->hasMaterial("GAMS_RELAY"));
    const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QTimer::singleShot(0, [&] {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            dialog->setDirectory(dir.path());
            static_cast<QDialog*>(dialog)->accept();
        }
    });
    window.findChild<QAction*>("loadMapResourceDirectory")->trigger();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
    EXPECT_TRUE(editor->hasMaterial("BRICK_OXIDE"));
    EXPECT_FALSE(studio->draft()->dirty());
}

TEST(MapImport, ImportedProjectSavesAndReopensAsIndependentMap) {
    EntityStudio studio;
    QTemporaryDir dir;
    const auto source = fixture("map_import/room122.jmf");
    const auto sourceHash = hashFile(source).value();
    ASSERT_TRUE(studio.openMap(source));
    auto& draft = *studio.activeDraft();
    const auto temporary = draft.sourcePath();
    ASSERT_TRUE(
        draft.createPoint(draft.revision(), {{"classname", "info_target"}, {"targetname", "exported"}}));
    const auto destination = dir.filePath("export.map");
    auto copy = PendingMapCopy::prepare(draft, draft.revision(), destination);
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy.value()->publish(draft));
    ASSERT_TRUE(studio.openMap(destination));
    EXPECT_FALSE(studio.isImported());
    EXPECT_FALSE(QFileInfo::exists(temporary));
    EXPECT_EQ(4, studio.draft()->document().entities().size());
    EXPECT_EQ(sourceHash, hashFile(source).value());
}

TEST(MapImport, NativeAndQuakeDialectsShareTheMapExtension) {
    QTemporaryDir dir;
    const auto path = dir.filePath("same.map");
    auto input = readMapBytes(fixture("room/room.map")).value();
    EXPECT_LT(input.capacity(), 64 * 1024); // This small fixture must not reserve the 128 MiB file limit.
    EntityStudio studio;
    for (int dialect = 0; dialect < 4; ++dialect) {
        auto lines = input.split('\n');
        for (auto& line : lines) {
            if (!line.startsWith('('))
                continue;
            if (dialect == 1 || dialect == 2)
                line = line.first(line.indexOf("GRID")) + "GRID 8 16 0 1 1";
            if (dialect >= 2)
                line = line.trimmed() + " 1 2 3";
        }
        ASSERT_TRUE(writeInput(path, lines.join('\n')));
        ASSERT_TRUE(studio.openMap(path)) << studio.openError().toStdString();
        EXPECT_EQ(dialect >= 2, studio.isImported());
        const auto& world = studio.draft()->document().entities().first();
        ASSERT_EQ(6, world.brushes.size());
        ASSERT_EQ(6, world.brushes.first().faces.size());
        if (dialect == 1 || dialect == 2)
            EXPECT_DOUBLE_EQ(8, world.brushes.first().faces.first().shift[0]);
    }
}

TEST(MapImport, QuakeThreeMatrixAndCurvedPatch) {
    QTemporaryDir dir;
    const auto path = dir.filePath("geometry.map");
    QByteArray bytes = "{\n\"classname\" \"worldspawn\"\n{\nbrushDef\n{\n";
    const auto source = readMapBytes(fixture("room/room.map")).value();
    int sides = 0;
    for (auto line : source.split('\n')) {
        if (line.startsWith('(')) {
            bytes += line.first(line.indexOf("GRID")) + "( ( 0.5 0 0.25 ) ( 0 0.5 0.5 ) ) STONE 0 0 0\n";
            if (++sides == 6)
                break;
        }
    }
    bytes += "}\n}\n{\npatchDef2\n{\nCURVE\n( 3 3 0 0 0 )\n(\n";
    for (int x = 0; x < 3; ++x) {
        bytes += "(";
        for (int y = 0; y < 3; ++y)
            bytes += QString("( %1 %2 %3 %4 %5 )")
                         .arg(x * 32)
                         .arg(y * 32)
                         .arg(x == 1 ? 16 : 0)
                         .arg(x * 0.5)
                         .arg(y * 0.5)
                         .toLatin1();
        bytes += ")\n";
    }
    bytes += ")\n}\n}\n}\n";
    ASSERT_TRUE(writeInput(path, bytes));
    auto doc = readEditorMap(path, {});
    ASSERT_TRUE(doc) << doc.error().message.toStdString();
    ASSERT_TRUE(doc.value().imported);
    const auto& brushes = doc.value().document.entities().first().brushes;
    ASSERT_EQ(33, brushes.size());
    EXPECT_EQ(6, brushes.first().faces.size());
    EXPECT_DOUBLE_EQ(32, brushes.first().faces.first().shift[0]);
    for (int i = 1; i < brushes.size(); ++i) {
        EXPECT_EQ(5, brushes[i].faces.size());
        SceneBrush mesh;
        ASSERT_TRUE(SceneBrush::mesh(doc.value().document, brushes[i], mesh));
    }
}

TEST(MapImport, EntityOnlyAndFailedImportKeepOriginalDraft) {
    QTemporaryDir dir;
    EntityStudio studio;
    const auto ent = dir.filePath("entities.ent");
    auto lump = QByteArray("{\"classname\" \"worldspawn\"}\n{\"classname\" \"light\" \"origin\" \"1 2 3\"}\n");
    lump.append('\0');
    ASSERT_TRUE(writeInput(ent, lump));
    ASSERT_TRUE(studio.openMap(ent));
    EXPECT_EQ("1 2 3", studio.draft()->firstValue(studio.draft()->entityIdAt(1), "origin"));
    EXPECT_TRUE(studio.draft()->document().entities().first().brushes.isEmpty());
    const auto id = studio.draft()->documentId();
    for (auto suffix : {"jmf", "rmf", "vmf", "ent"}) {
        const auto bad = dir.filePath("invalid." + QString(suffix));
        ASSERT_TRUE(writeInput(bad, "invalid"));
        EXPECT_FALSE(studio.openMap(bad));
        EXPECT_FALSE(studio.openError().isEmpty());
        EXPECT_EQ(studio.draft()->documentId(), id);
    }
    const auto path = dir.filePath("terrain.vmf");
    ASSERT_TRUE(writeInput(path, "world\n{\nsolid\n{\nside\n{\ndispinfo\n{\n}\n}\n}\n}\n"));
    EXPECT_FALSE(studio.openMap(path));
    EXPECT_TRUE(studio.openError().contains("位移"));
    EXPECT_EQ(lump, readMapBytes(ent).value());
}

TEST(MapImport, FileOpenActionDefaultsToAllAndLoadsProject) {
    Window window;
    auto* action = window.findChild<QAction*>("openEditorMap");
    ASSERT_TRUE(action);
    const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto path = fixture("map_import/room122.jmf");
    bool sawPicker = false;
    QTimer::singleShot(0, [&] {
        auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dlg)
            return;
        sawPicker = true;
        EXPECT_EQ(mapOpenFilters().split(";;"), dlg->nameFilters());
        EXPECT_EQ(dlg->nameFilters().first(), dlg->selectedNameFilter());
        dlg->selectFile(path);
        static_cast<QDialog*>(dlg)->accept();
    });
    action->trigger();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
    EXPECT_TRUE(sawPicker);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->draft());
    EXPECT_TRUE(studio->isImported());
    EXPECT_EQ(3, studio->draft()->document().entities().size());
}

TEST(MapImport, OpenDialogRemembersSuccessfulSourceFolderAcrossWindows) {
    QTemporaryDir root;
    QDir folders(root.path());
    ASSERT_TRUE(folders.mkdir("configured"));
    ASSERT_TRUE(folders.mkdir("sources"));
    const auto configured = folders.filePath("configured");
    const auto sources = folders.filePath("sources");
    const auto good = folders.filePath("sources/room.ent");
    const auto bad = folders.filePath("configured/broken.ent");
    ASSERT_TRUE(writeInput(good, "{\"classname\" \"worldspawn\"}\n"));
    ASSERT_TRUE(writeInput(bad, "invalid"));
    userPreferences::store().setValue("editor/game/resources", QVariantMap{{"mapDir", configured}});

    const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
    auto pick = [&](Window& window, const QString& expected, const QString& path = {}) {
        bool shown = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            shown = true;
            EXPECT_EQ(QFileInfo(expected), QFileInfo(dialog->directory().absolutePath()));
            if (path.isEmpty()) {
                dialog->setDirectory(configured);
                dialog->reject();
            } else {
                dialog->selectFile(path);
                static_cast<QDialog*>(dialog)->accept();
            }
        });
        window.findChild<QAction*>("openEditorMap")->trigger();
        EXPECT_TRUE(shown);
    };
    {
        Window window;
        pick(window, configured, good);
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(studio->isImported());
        EXPECT_NE(QFileInfo(studio->draft()->sourcePath()).absolutePath(), sources);
    }
    // Load a copy of the saved profile to exercise a fresh settings cache.
    const auto profile = folders.filePath("next-profile");
    ASSERT_TRUE(folders.mkpath("next-profile/GAMS"));
    const auto savedFile = QFileInfo(userPreferences::store().fileName());
    ASSERT_TRUE(QFile::copy(savedFile.absoluteFilePath(), QDir(profile).filePath("GAMS/" + savedFile.fileName())));
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile);
    Window next;
    pick(next, sources);
    QTimer dismissWarning;
    bool failed = false;
    QObject::connect(&dismissWarning, &QTimer::timeout, [&] {
        if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            failed = true;
            warning->accept();
        }
    });
    dismissWarning.start(10);
    pick(next, sources, bad);
    dismissWarning.stop();
    EXPECT_TRUE(failed);
    pick(next, sources);
    ASSERT_TRUE(folders.rename("sources", "moved"));
    pick(next, configured);
}
