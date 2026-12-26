#include "apps/desktop/door_preview.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/game_fgd_profiles.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QCheckBox>
#include <QComboBox>
#include <QTabWidget>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

namespace gams {
namespace {
const QByteArray world = "{\n\"classname\" \"worldspawn\"\n}\n";
QByteArray panel(std::array<double,3> lo, std::array<double,3> hi, QString texture="PANEL") {
    MapDraft draft(MapDocument::parse(world).value());
    if (!draft.addBox(lo,hi,texture)) return {};
    const auto& doc = draft.document();
    return doc.view(doc.entities().first().brushes.first().span).toByteArray()+"\n";
}
QByteArray sliding(const QByteArray& fields={}, float x=0) {
    return "{\n\"classname\" \"func_door\"\n"+fields+panel({x-40,-6,0},{x+40,6,96})+"}\n";
}
const DoorPreviews::View top{{640,480},nullptr,0,1,{},1};

TEST(DoorPreview, CompoundLipStartOpenAndHiddenMembers) {
    const auto boxes = panel({-40,-6,0},{0,6,96})+panel({0,-6,0},{40,6,96});
    MapDraft d(MapDocument::parse(world+"{\n\"classname\" \"func_door\"\n\"lip\" \"8\"\n"
        "\"spawnflags\" \"1\"\n"+boxes+"}\n").value());
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(),2);
    DoorPreviews preview;
    preview.rebuild(d,scene);
    auto frame = preview.project(top,{{1,1}},0);
    ASSERT_EQ(frame.selected.path.size(),1);
    EXPECT_EQ(frame.selected.path.first(),QLineF(392,240,320,240));
    EXPECT_EQ(frame.selected.end.size(),24);
    EXPECT_TRUE(frame.nearby.path.isEmpty());
    scene.brushes.first().displayGroups = 4;
    preview.rebuild(d,scene);
    EXPECT_TRUE(preview.project(top,{},4).empty());
    scene.brushes.removeLast();
    preview.rebuild(d,scene);
    EXPECT_TRUE(preview.project(top,{},0).empty());
}

TEST(DoorPreview, NearbyBothViewsFarOffscreenBehindAndZeroTravel) {
    MapDraft d(MapDocument::parse(world+sliding()+sliding("\"angle\" \"180\"\n",140)+
        sliding({},2000)+sliding("\"lip\" \"80\"\n",-120)).value());
    DoorPreviews preview;
    preview.rebuild(d,BrushScene::build(d));
    const auto two = preview.project(top,{{1,0}},0);
    ASSERT_EQ(two.nearby.path.size(),1);
    ASSERT_EQ(two.selected.path.size(),1);
    EXPECT_LT(two.nearby.path.first().dx(),0);
    EXPECT_GT(two.selected.path.first().dx(),0);
    auto far = top;
    far.scale = .1f;
    EXPECT_TRUE(preview.project(far,{{1,0}},0).empty());
    far.scale = 1;
    far.center = {900,0,0};
    EXPECT_TRUE(preview.project(far,{},0).empty());
    EditorCamera camera;
    camera.eye = {0,-420,48};
    camera.yaw = 90;
    camera.pitch = 0;
    auto view = top;
    view.camera = &camera;
    EXPECT_EQ(preview.project(view,{},0).nearby.path.size(),2);
    camera.farClip = 200;
    EXPECT_TRUE(preview.project(view,{},0).empty());
    camera.farClip = 0;
    camera.eye.setY(220);
    EXPECT_TRUE(preview.project(view,{},0).empty());
    camera.eye.setY(-1300);
    EXPECT_TRUE(preview.project(view,{{1,0}},0).empty());
}

TEST(DoorPreview, CameraFacingSlideKeepsItsDirectionAfterDepthClipping) {
    MapDraft d(MapDocument::parse(world+sliding("\"angle\" \"315\"\n")).value());
    DoorPreviews preview;
    preview.rebuild(d,BrushScene::build(d));
    EditorCamera camera;
    camera.eye = {0,-240,48};
    camera.yaw = 90;
    camera.pitch = 0;
    auto view = top;
    view.camera = &camera;
    const auto frame = preview.project(view,{},0);
    ASSERT_EQ(frame.nearby.path.size(),1);
    EXPECT_GT(frame.nearby.path.first().dx(),0);
    ASSERT_EQ(frame.nearby.arrows.size(),1);
    EXPECT_GT(frame.nearby.arrows.first().first().x(),320.);
}

TEST(DoorPreview, LiftShowsDirectionInEachProjection) {
    for (bool up : {false,true}) {
        MapDraft d(MapDocument::parse(world+sliding(up ? "\"angles\" \"0 -1 0\"\n" : "\"angle\" \"-2\"\n")).value());
        DoorPreviews preview;
        preview.rebuild(d,BrushScene::build(d));
        const auto plan = preview.project(top,{},0);
        ASSERT_EQ(plan.nearby.axial.size(),1);
        EXPECT_EQ(plan.nearby.axial.first().second,up);
        for (int h : {0,1}) {
            auto view = top;
            view.horizontal = h;
            view.vertical = 2;
            const auto elevation = preview.project(view,{},0);
            ASSERT_EQ(elevation.nearby.path.size(),1);
            EXPECT_EQ(elevation.nearby.path.first().dy(),up ? -96 : 96);
        }
    }
}

TEST(DoorPreview, OriginHingeTwoWayAndReversedOneWay) {
    for (bool both : {false,true}) {
        const auto flags = both ? "0" : "18";
        MapDraft d(MapDocument::parse(world+"{\n\"classname\" \"func_door_rotating\"\n\"spawnflags\" \""+
            flags+"\"\n\"origin\" \"500 500 0\"\n\"distance\" \"90\"\n"+
            panel({0,-6,0},{80,6,96})+panel({-2,-2,46},{2,2,50},"ORIGIN")+"}\n").value());
        DoorPreviews preview;
        preview.rebuild(d,BrushScene::build(d));
        const auto frame = preview.project(top,{{1,0}},0);
        EXPECT_EQ(frame.selected.start.size(),12);
        EXPECT_EQ(frame.selected.end.size(),both ? 24 : 12);
        ASSERT_EQ(frame.selected.arrows.size(),both ? 2 : 1);
        ASSERT_FALSE(frame.selected.path.isEmpty());
        const auto end = frame.selected.path.last().p2();
        EXPECT_NEAR(end.x(),320,.01);
        EXPECT_NEAR(end.y(),320,.01);
        EXPECT_NEAR(frame.selected.path.first().p1().x(),400,.01);
    }
}

TEST(DoorPreview, MultipleDoorsInFrameAndAcrossZoomLevels) {
    const auto bytes = world+sliding("\"angle\" \"0\"\n\"lip\" \"8\"\n",0)+
        sliding("\"angle\" \"180\"\n",-114)+
        "{\n\"classname\" \"func_door_rotating\"\n\"distance\" \"90\"\n"+
        panel({142,-6,0},{222,6,96})+panel({140,-2,46},{144,2,50},"ORIGIN")+"}\n";
    MapDraft draft(MapDocument::parse(bytes).value());
    DoorPreviews preview;
    preview.rebuild(draft,BrushScene::build(draft));
    EditorCamera camera;
    camera.eye = {0,-440,180};
    camera.yaw = 90;
    camera.pitch = -17;
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    for (bool perspective : {false,true}) {
        DoorPreviews::View view{{780,300},perspective ? &camera : nullptr,0,1,{},1.35f};
        const auto frame = preview.project(view,{{1,0}},0);
        ASSERT_EQ(frame.selected.arrows.size(),1);
        ASSERT_EQ(frame.nearby.arrows.size(),3);
        const auto cleared = preview.project(view,{},0);
        EXPECT_EQ(cleared.nearby.arrows.size(),4);
        EXPECT_TRUE(cleared.selected.arrows.isEmpty());
        if (!dir.isEmpty()) {
            QImage sample(view.size,QImage::Format_RGB32);
            sample.fill(QColor("#1c2127"));
            QPainter painter(&sample);
            frame.draw(painter);
            painter.end();
            EXPECT_TRUE(sample.save(dir+(perspective ? "/near-3d.png" : "/near-2d.png")));
        }
        if (perspective) camera.eye.setY(-2000);
        else view.scale = .05f;
        EXPECT_TRUE(preview.project(view,{{1,0}},0).empty());
    }
}

TEST(DoorPreview, DenseViewsPreferSelectionThenNearestWithStableLimit) {
    auto bytes = world;
    for (int i=0;i<40;++i) bytes += sliding({},float(390-10*i));
    MapDraft draft(MapDocument::parse(bytes).value());
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),40);
    DoorPreviews preview;
    preview.rebuild(draft,scene);
    EditorCamera camera;
    camera.eye = {0,-600,48};
    camera.yaw = 90;
    camera.pitch = 0;
    camera.focalRatio = .5f;
    const EditorCamera* poses[] = {nullptr,&camera};
    for (const auto* pose : poses) {
        DoorPreviews::View view{{1200,480},pose,0,1,{},1};
        const auto ordinary = preview.project(view,{},0);
        ASSERT_EQ(ordinary.nearby.path.size(),32);
        for (const auto& line : ordinary.nearby.path)
            EXPECT_LT(line.x1(),915.);
        const auto picked = preview.project(view,{{1,0}},0);
        ASSERT_EQ(picked.selected.path.size(),1);
        EXPECT_NEAR(picked.selected.path.first().x1(),990.,.01);
        EXPECT_EQ(picked.selected.start.size(),12);
        EXPECT_EQ(picked.selected.end.size(),12);
        EXPECT_EQ(picked.nearby.path.size(),31);
        EXPECT_EQ(preview.project(view,{},0).nearby.path,ordinary.nearby.path);
        if (pose) camera.eye.setX(390);
        else view.center.setX(390);
        const auto shifted = preview.project(view,{},0);
        ASSERT_EQ(shifted.nearby.path.size(),32);
        for (const auto& line : shifted.nearby.path)
            EXPECT_GT(line.x1(),285.);
    }
}

TEST(DoorPreview, StackedPathsCountOnceAndKeepSelectedStyleAndOppositeMotion) {
    auto bytes = world;
    for (int i=0;i<48;++i) {
        const float y = float(20*i);
        bytes += "{\n\"classname\" \"func_door\"\n"+panel({-40,y,0},{40,y+8,96})+"}\n";
    }
    bytes += sliding("\"angle\" \"180\"\n")+sliding({},160);
    MapDraft draft(MapDocument::parse(bytes).value());
    DoorPreviews preview;
    preview.rebuild(draft,BrushScene::build(draft));
    DoorPreviews::View xz{{640,480},nullptr,0,2,{0,0,48},1};
    const auto plain = preview.project(xz,{},0);
    EXPECT_EQ(plain.nearby.path.size(),3);
    const auto picked = preview.project(xz,{{48,0}},0);
    ASSERT_EQ(picked.selected.path.size(),1);
    EXPECT_EQ(picked.selected.path.first(),QLineF(320,240,400,240));
    EXPECT_EQ(picked.nearby.start.size(),24);
    ASSERT_EQ(picked.nearby.path.size(),2);
    EXPECT_TRUE(picked.nearby.path.contains(QLineF(320,240,240,240)));
    EXPECT_TRUE(picked.nearby.path.contains(QLineF(480,240,560,240)));
    EXPECT_GT(preview.project(top,{},0).nearby.path.size(),3);
}

TEST(DoorPreview, StackedHingesAndAxialTravelPreserveDistinctPaths) {
    auto bytes = world;
    for (int i=0;i<3;++i) {
        const float z = float(128*i);
        bytes += "{\n\"classname\" \"func_door_rotating\"\n\"spawnflags\" \"16\"\n\"origin\" \"0 0 "+
                 QByteArray::number(z)+"\"\n\"distance\" \""+(i==2?"45":"90")+"\"\n"+
                 panel({0,-6,z},{80,6,z+96})+"}\n";
    }
    bytes += sliding("\"angle\" \"-1\"\n",-120)+sliding("\"angle\" \"-2\"\n",-120);
    MapDraft draft(MapDocument::parse(bytes).value());
    DoorPreviews preview;
    preview.rebuild(draft,BrushScene::build(draft));
    const auto frame = preview.project(top,{{2,0}},0);
    EXPECT_EQ(frame.selected.arrows.size(),1);
    EXPECT_EQ(frame.nearby.arrows.size(),1);
    EXPECT_EQ(frame.nearby.axial.size(),2);
}

TEST(DoorPreview, InPlaneAxisDependsOnRelativeDepthAndFiltersBeforeMerging) {
    auto bytes = world;
    for (int i=0;i<3;++i) {
        const float z = float(128*i);
        bytes += "{\n\"classname\" \"func_door_rotating\"\n\"spawnflags\" \"64\"\n\"origin\" \"0 0 "+
                 QByteArray::number(z+(i==2 ? 12 : 0))+"\"\n"+panel({0,-6,z},{80,6,z+96})+"}\n";
    }
    MapDraft draft(MapDocument::parse(bytes).value());
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),3);
    scene.brushes.first().displayGroups = 4;
    DoorPreviews preview;
    preview.rebuild(draft,scene);
    const auto frame = preview.project(top,{{1,0}},4);
    EXPECT_TRUE(frame.selected.start.isEmpty());
    EXPECT_EQ(frame.nearby.start.size(),24);
    EXPECT_EQ(frame.nearby.end.size(),24);
    EXPECT_EQ(preview.project(top,{},0).nearby.start.size(),24);
}

TEST(DoorPreview, ReusesOnlyStationaryNeighborsAndInvalidatesEachView) {
    MapDraft d(MapDocument::parse(world+sliding()+sliding({},125)).value());
    auto scene = BrushScene::build(d);
    scene.brushes.last().displayGroups = 4;
    DoorPreviews preview;
    preview.rebuild(d,scene);
    DoorFields fields;
    fields.lip = "12";
    ASSERT_TRUE(preview.preview(1,&fields));
    const auto first = preview.project(top,{{1,0}},0);
    ASSERT_EQ(first.nearby.path.size(),1);
    EditorCamera cam;
    cam.eye={0,-300,48};
    cam.yaw=90;
    cam.pitch=0;
    const DoorPreviews::View perspective{{640,480},&cam,0,1,{},1};
    const auto other = preview.project(perspective,{},0);
    ASSERT_EQ(other.nearby.path.size(),1);
    fields.angles = "0 180 0";
    ASSERT_TRUE(preview.preview(1,&fields));
    const auto next = preview.project(top,{{1,0}},0);
    EXPECT_TRUE(first.nearby.path.isSharedWith(next.nearby.path));
    EXPECT_NE(first.selected.path,next.selected.path);
    EXPECT_TRUE(other.nearby.path.isSharedWith(preview.project(perspective,{},0).nearby.path));
    cam.yaw=270;
    EXPECT_TRUE(preview.project(perspective,{},0).empty());
    EXPECT_TRUE(preview.project(top,{},4).nearby.path.isEmpty());
    auto moved = top;
    moved.center.setX(100);
    EXPECT_NE(preview.project(moved,{},0).nearby.path,first.nearby.path);
    moved.scale=.1f;
    EXPECT_TRUE(preview.project(moved,{},0).empty());
    auto multi = preview.project(top,{{1,0},{2,0}},0);
    EXPECT_EQ(multi.selected.path.size(),2);
    EXPECT_TRUE(multi.nearby.path.isEmpty());
    EXPECT_TRUE(preview.preview(1,nullptr));
    EXPECT_EQ(preview.project(top,{},0).nearby.path.size(),2);
}

TEST(DoorPreview, CachedNeighborsRefillTheBudgetOnOverlapAndZeroTravel) {
    auto bytes = world+sliding("\"lip\" \"4\"\n")+sliding();
    for (int i=1; i<36; ++i) bytes+=sliding({},float(i*8));
    MapDraft d(MapDocument::parse(bytes).value());
    DoorPreviews preview;
    preview.rebuild(d,BrushScene::build(d));
    DoorFields fields;
    for (const int lip : {8,0,80,0,10}) {
        fields.lip=QString::number(lip);
        ASSERT_TRUE(preview.preview(1,&fields));
        const auto frame=preview.project(top,{{1,0}},0);
        EXPECT_EQ(frame.nearby.path.size(),lip==80 ? 32 : 31);
        EXPECT_EQ(frame.selected.path.size(),lip==80 ? 0 : 1);
        EXPECT_EQ(frame.nearby.path.contains(QLineF(320,240,400,240)),lip!=0);
        EXPECT_EQ(frame.nearby.path.contains(QLineF(568,240,648,240)),lip==0 || lip==80);
    }
}

TEST(DoorPreview, RepaintedCacheMatchesFreshLinesAtBothPixelRatios) {
    MapDraft d(MapDocument::parse(world+sliding()+
        "{\n\"classname\" \"func_door_rotating\"\n\"origin\" \"112 0 48\"\n"+
        panel({112,-6,0},{192,6,96})+"}\n").value());
    DoorPreviews preview;
    preview.rebuild(d,BrushScene::build(d));
    DoorFields fields;
    auto raster = [&](const DoorPreviews::Frame& frame, double scale) {
        QImage image(top.size*scale,QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(scale);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        frame.draw(painter);
        painter.end();
        return image;
    };
    for (int lip : {8,-100,12,80}) {
        fields.lip=QString::number(lip);
        ASSERT_TRUE(preview.preview(1,&fields));
        const auto frame=preview.project(top,{{1,0}},0);
        ASSERT_EQ(frame.nearby.arrows.size(),2);
        DoorPreviews::Frame direct;
        direct.nearby=frame.nearby;
        direct.selected=frame.selected;
        for (double ratio : {1.,1.5}) {
            const auto reference=raster(direct,ratio);
            EXPECT_TRUE(raster(frame,ratio)==reference);
            EXPECT_TRUE(raster(frame,ratio)==reference);
        }
    }
}

TEST(DoorPreview, TemporaryTravelCanRevealAndRestoreAStationaryDoor) {
    MapDraft d(MapDocument::parse(world+sliding("\"lip\" \"80\"\n")+sliding({},140)).value());
    DoorPreviews preview;
    preview.rebuild(d,BrushScene::build(d));
    DoorFields edit;
    edit.lip = "-100";
    EXPECT_TRUE(preview.preview(1,&edit));
    EXPECT_FALSE(preview.preview(1,&edit));
    auto frame = preview.project(top,{},0);
    ASSERT_EQ(frame.selected.path.size(),1);
    EXPECT_EQ(frame.selected.path.first(),QLineF(320,240,500,240));
    ASSERT_EQ(frame.nearby.path.size(),1);
    EXPECT_EQ(frame.nearby.path.first().dx(),80);
    edit.flags = 1;
    EXPECT_TRUE(preview.preview(1,&edit));
    frame = preview.project(top,{},0);
    ASSERT_EQ(frame.selected.path.size(),1);
    EXPECT_EQ(frame.selected.path.first().dx(),-180);
    EXPECT_TRUE(preview.preview(1,nullptr));
    EXPECT_TRUE(preview.project(top,{{1,0}},0).selected.path.isEmpty());
    EXPECT_EQ(d.firstValue(1,"lip"),"80");
}

TEST(DoorPreview, RotationPreviewReusesHingeAndResetsWhenSceneChanges) {
    MapDraft d(MapDocument::parse(world+"{\n\"classname\" \"func_door_rotating\"\n"+
        panel({0,-6,0},{80,6,96})+panel({-2,-2,46},{2,2,50},"ORIGIN")+"}\n").value());
    DoorPreviews preview;
    preview.rebuild(d,BrushScene::build(d));
    DoorFields edit;
    edit.distance = "180";
    edit.flags = 16;
    edit.origin = "500 500 0";
    EXPECT_TRUE(preview.preview(1,&edit));
    const auto frame = preview.project(top,{},0);
    ASSERT_EQ(frame.selected.arrows.size(),1);
    ASSERT_FALSE(frame.selected.path.isEmpty());
    EXPECT_NEAR(frame.selected.path.last().p2().x(),240,.01);
    preview.rebuild(d,BrushScene::build(d));
    EXPECT_EQ(preview.project(top,{},0).nearby.arrows.size(),2);
}

TEST(DoorPreview, LiveTypingChangesGridAndCameraBeforeCommitAndCancelsCleanly) {
    QTemporaryDir temp;
    QFile source(temp.filePath("live.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    const auto bytes = "{\n\"classname\" \"worldspawn\"\n"+panel({-300,210,-260},{300,222,356})+
        "}\n"+sliding("\"angles\" \"0 0 0\"\n\"lip\" \"8\"\n");
    ASSERT_EQ(source.write(bytes),bytes.size());
    source.close();
    Window window;
    window.resize(1500,940);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && editor && editor->properties);
    ASSERT_TRUE(studio->importFgds({csFgdChinese}));
    ASSERT_TRUE(studio->openMap(source.fileName()));
    editor->frame();
    editor->setPerspectivePose({0,-550,48},90,0,90);
    editor->locateEntity(1,false);
    QTest::qWait(120);
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* grid = editor->findChild<QWidget*>("frontView");
    ASSERT_TRUE(camera && grid);
    struct PaintCounter final : QObject {
        int frames{};
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type()==QEvent::Paint) ++frames;
            return false;
        }
    } cameraPaint, gridPaint;
    camera->installEventFilter(&cameraPaint);
    grid->installEventFilter(&gridPaint);
    auto endpoint = [](QWidget* view) {
        const auto image = view->grab().toImage();
        QRect box;
        for (int y=0; y<image.height(); ++y)
            for (int x=0; x<image.width(); ++x)
                if (image.pixelColor(x,y)==QColor(255,183,60)) box |= QRect(x,y,1,1);
        return box;
    };
    const auto initialCamera = endpoint(camera), initialGrid = endpoint(grid);
    ASSERT_FALSE(initialCamera.isEmpty());
    ASSERT_FALSE(initialGrid.isEmpty());
    const auto revision = studio->activeDraft()->revision();
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    for (bool apply : {false,true}) {
        bool opened = false;
        QTimer::singleShot(0,&window,[&] {
            auto* dialog = editor->findChild<QDialog*>("objectProperties");
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* table = dialog->findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            opened = true;
            auto edit = [&](const QString& key) -> QLineEdit* {
                for (int i=0; i<table->rowCount(); ++i) {
                    if (table->item(i,0)->text()!=key) continue;
                    auto* value = table->item(i,1);
                    table->scrollToItem(value,QAbstractItemView::PositionAtCenter);
                    const auto point = table->visualItemRect(value).center();
                    QTest::mouseClick(table->viewport(),Qt::LeftButton,{},point);
                    QTest::mouseDClick(table->viewport(),Qt::LeftButton,{},point);
                    QTest::qWait(30);
                    for (auto* line : table->findChildren<QLineEdit*>()) {
                        if (!line->isVisible()) continue;
                        line->selectAll();
                        return line;
                    }
                }
                return nullptr;
            };
            auto* lip = edit("lip");
            ASSERT_TRUE(lip);
            QTest::keyClicks(lip,"-");
            QTest::qWait(55);
            EXPECT_EQ(endpoint(camera),initialCamera);
            cameraPaint.frames = gridPaint.frames = 0;
            QTest::keyClicks(lip,"100");
            EXPECT_TRUE(QTest::qWaitFor([&] { return cameraPaint.frames && gridPaint.frames; },500));
            EXPECT_EQ(table->currentItem()->text(),"8");
            EXPECT_GT(endpoint(camera).right(),initialCamera.right()+10);
            EXPECT_GT(endpoint(grid).right(),initialGrid.right()+10);
            if (!apply && !dir.isEmpty()) EXPECT_TRUE(editor->grab().save(dir+"/lip.png"));
            table->setFocus();
            QTest::qWait(40);
            ASSERT_TRUE(dialog->isVisible());
            ASSERT_EQ(table->currentItem()->text(),"-100");
            const auto extended = endpoint(grid);
            auto* angles = edit("angles");
            ASSERT_TRUE(angles);
            QTest::keyClicks(angles,"90 0");
            QTest::qWait(55);
            EXPECT_EQ(endpoint(grid),extended);
            cameraPaint.frames = gridPaint.frames = 0;
            QTest::keyClicks(angles," 0");
            EXPECT_TRUE(QTest::qWaitFor([&] { return cameraPaint.frames && gridPaint.frames; },500));
            EXPECT_EQ(table->currentItem()->text(),"0 0 0");
            EXPECT_GT(endpoint(camera).bottom(),initialCamera.bottom()+10);
            EXPECT_GT(endpoint(grid).bottom(),initialGrid.bottom()+10);
            if (!apply && !dir.isEmpty()) EXPECT_TRUE(editor->grab().save(dir+"/down.png"));
            EXPECT_EQ(studio->activeDraft()->revision(),revision);
            EXPECT_FALSE(studio->activeDraft()->canUndo());
            if (!apply) {
                QTest::keyClick(angles,Qt::Key_Escape);
                QTest::qWait(55);
                EXPECT_EQ(endpoint(grid),extended);
                auto* yaw = dialog->findChild<QDoubleSpinBox*>("objectYaw");
                ASSERT_TRUE(yaw);
                yaw->setValue(180);
                QTest::qWait(55);
                EXPECT_LT(endpoint(grid).left(),initialGrid.left()-10);
            }
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(buttons);
            QTest::mouseClick(buttons->button(apply ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel),Qt::LeftButton);
        });
        editor->properties();
        QApplication::processEvents();
        ASSERT_TRUE(opened);
        QTest::qWait(60);
        if (apply) {
            EXPECT_EQ(studio->activeDraft()->firstValue(1,"angles"),"90 0 0");
            EXPECT_EQ(studio->activeDraft()->firstValue(1,"lip"),"-100");
            // A document rebuild clears selection. Compare the same highlighted style.
            editor->locateEntity(1,false);
            EXPECT_GT(endpoint(camera).bottom(),initialCamera.bottom()+10);
            editor->undo(false);
            editor->locateEntity(1,false);
            QTest::qWait(60);
        } else EXPECT_EQ(studio->activeDraft()->revision(),revision);
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),bytes);
        EXPECT_FALSE(studio->activeDraft()->canUndo());
        EXPECT_EQ(endpoint(camera),initialCamera);
        EXPECT_EQ(endpoint(grid),initialGrid);
    }
}

TEST(DoorPreview, EditorShowsOnlySelectedDoorsIncludingDuringLiveChanges) {
    MapDraft draft(MapDocument::parse(world+sliding()+sliding({},120)+sliding({},240)).value());
    DoorPreviews preview;
    preview.rebuild(draft,BrushScene::build(draft));
    auto view = top;
    view.selectedOnly = true;
    EXPECT_TRUE(preview.project(view,{},0).empty());
    EXPECT_TRUE(preview.project(view,{{0,0}},0).empty());
    const auto one = preview.project(view,{{1,0}},0);
    EXPECT_TRUE(one.nearby.path.isEmpty());
    ASSERT_EQ(one.selected.path.size(),1);
    EXPECT_EQ(one.selected.path.first(),QLineF(320,240,400,240));
    DoorFields fields;
    fields.lip = "-100";
    EXPECT_TRUE(preview.preview(1,&fields));
    const auto two = preview.project(view,{{1,0},{2,0}},0);
    ASSERT_EQ(two.selected.path.size(),2);
    EXPECT_TRUE(two.selected.path.contains(QLineF(320,240,500,240)));
    EXPECT_TRUE(two.nearby.path.isEmpty());
    EXPECT_TRUE(preview.project(view,{},0).empty());
    const auto changed = preview.project(view,{{2,0}},0);
    ASSERT_EQ(changed.selected.path.size(),1);
    EXPECT_EQ(changed.selected.path.first(),QLineF(440,240,520,240));
}

// Find a colored arrowhead in logical pixels so the same drag works on HiDPI.
QPoint moveAxisHit(QWidget* view, int axis) {
    const QRgb colors[]{qRgb(239,97,97),qRgb(97,206,120),qRgb(98,168,255)};
    const auto image = view->grab().toImage();
    const auto ratio = image.devicePixelRatio();
    const auto center = view->rect().center();
    for (int y=-45; y<=45; ++y)
        for (int x=-45; x<=45; ++x) {
            if (x*x+y*y<40*40 || x*x+y*y>44*44) continue;
            const auto at = center+QPoint(x,y);
            if (image.pixel(at*ratio)==colors[axis]) return at;
        }
    return {-1,-1};
}

static void grabWheel(QWidget* view,int ticks) {
    const QPointF center=view->rect().center();
    QWheelEvent wheel(center,view->mapToGlobal(center),{},QPoint(0,120*ticks),
                      Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(view,&wheel);
}

TEST(Grab3D, DoorHidesAxesPreviewsDistanceAndCommitsOnce) {
    // Only the wheel should change this test's pose. Keep desktop mouse
    // motion out of the fixed camera while the preview is being painted.
    QSettings(QSettings::IniFormat,QSettings::UserScope,"GAMS","CompilerStudio")
        .setValue("editor/navigation/mouse",false);
    QTemporaryDir tmp;
    QFile source(tmp.filePath("grab.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    const auto bytes = world+"{\n\"classname\" \"func_door\"\n\"targetname\" \"lift\"\n"+
        panel({-40,-6,0},{0,6,96})+panel({0,-6,0},{40,6,96})+"}\n";
    ASSERT_EQ(source.write(bytes),bytes.size());
    source.close();
    Window w;
    w.resize(1480,920);
    w.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->openMap(source.fileName()));
    auto& draft=*studio->activeDraft();
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    editor->frame();
    editor->locateEntity(1,true);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    editor->setPerspectivePose({0,-320,48},90,0,90);
    view->setFocus();
    QTest::qWait(80);
    ASSERT_EQ(editor->selectedBrushes().size(),2);
    ASSERT_GE(moveAxisHit(view,0).x(),0);
    const auto rev=draft.revision();
    QTest::keyClick(view,Qt::Key_G);
    for(int axis=0;axis<3;++axis) ASSERT_LT(moveAxisHit(view,axis).x(),0);
    grabWheel(view,3);
    grabWheel(view,-1);
    QTest::qWait(50);
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) EXPECT_TRUE(editor->grab().save(dir+"/grab.png"));
    QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center());
    ASSERT_EQ(draft.revision(),rev+1);
    ASSERT_EQ(editor->selectedBrushes().size(),2);
    const auto& brushes=editor->brushScene().brushes;
    EXPECT_EQ(brushes[0].low,QVector3D(-40,-38,0));
    EXPECT_EQ(brushes[1].low,QVector3D(0,-38,0));
    EXPECT_EQ(draft.firstValue(1,"targetname"),"lift");
    EXPECT_GE(moveAxisHit(view,0).x(),0);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),bytes);
}

TEST(Grab3D, PointOriginEditKeepsBrushGrabAndAxisDragCurrent) {
    QSettings(QSettings::IniFormat,QSettings::UserScope,"GAMS","CompilerStudio")
        .setValue("editor/navigation/mouse",false);
    QTemporaryDir tmp;
    QFile source(tmp.filePath("point-then-brush.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    const auto bytes = "{\n\"classname\" \"worldspawn\"\n"+panel({-288,-16,16},{-224,16,80})+"}\n"+
        "{\n\"classname\" \"light\"\n\"origin\" \"256 0 48\"\n}\n"+sliding();
    ASSERT_EQ(source.write(bytes),bytes.size());
    source.close();
    Window window;
    window.resize(1480,920);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->openMap(source.fileName()));
    auto* view=editor->findChild<QWidget*>("cameraView");
    auto* plan=editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(view && plan);
    editor->frame();
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    auto& draft=*studio->activeDraft();
    for (bool grab : {true,false}) {
        SCOPED_TRACE(grab);
        const auto rev=draft.revision();
        const auto original=editor->brushScene();
        editor->locateEntity(1,false);
        editor->setPerspectivePose({256,-240,48},90,0,90);
        if (grab) {
            view->setFocus();
            QTest::keyClick(view,Qt::Key_G);
            grabWheel(view,2);
            QTest::keyClick(view,Qt::Key_Return);
        } else {
            plan->setFocus();
            QTest::keyClick(plan,Qt::Key_Right);
        }
        ASSERT_EQ(draft.revision(),rev+1);
        const auto pointOnly=draft.document().originalBytes();
        const auto origin=draft.firstValue(1,"origin");
        ASSERT_NE(origin,"256 0 48");
        const auto& current=editor->brushScene().brushes;
        ASSERT_EQ(current.size(),2);
        for (int i=0;i<2;++i) {
            EXPECT_EQ(current[i].sourceDigest,draft.document().sha256());
            EXPECT_TRUE(current[i].faces.isSharedWith(original.brushes[i].faces));
        }
        editor->locateEntity(2,false);
        editor->setPerspectivePose({0,-240,48},90,0,90);
        view->setFocus();
        QTest::qWait(40);
        if (grab) {
            QTest::keyClick(view,Qt::Key_G);
            grabWheel(view,2);
            QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center());
        } else {
            const auto hit=moveAxisHit(view,0);
            ASSERT_GE(hit.x(),0);
            const auto end=hit+(hit-view->rect().center());
            QTest::mousePress(view,Qt::LeftButton,{},hit);
            QTest::mouseMove(view,end);
            QTest::mouseRelease(view,Qt::LeftButton,{},end);
        }
        EXPECT_EQ(draft.revision(),rev+2);
        const auto rebuilt=BrushScene::build(draft);
        ASSERT_EQ(rebuilt.brushes.size(),2);
        const auto delta=rebuilt.brushes.last().low-original.brushes.last().low;
        if (grab) EXPECT_EQ(delta,QVector3D(0,-32,0));
        else EXPECT_GT(delta.x(),0);
        EXPECT_EQ(rebuilt.brushes.last().low,editor->brushScene().brushes.last().low);
        EXPECT_EQ(draft.firstValue(1,"origin"),origin);
        if (draft.revision()==rev+2) editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),pointOnly);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),bytes);
    }
}

TEST(Grab3D, PointFollowsCameraAndEscapeOrFocusLossDiscards) {
    Window w;
    w.resize(1480,920);
    w.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_player_start"},{"origin","0 0 16.125000"}}));
    studio->refreshDraft();
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    editor->frame();
    editor->locateEntity(1,true);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    editor->setPerspectivePose({0,-256,16.125f},90,0,90);
    view->setFocus();
    const auto before=draft.document().originalBytes();
    const auto rev=draft.revision();
    for(int cancel=0;cancel<3;++cancel) {
        QTest::keyClick(view,Qt::Key_G);
        grabWheel(view,-2);
        if (cancel==0) QTest::keyClick(view,Qt::Key_Escape);
        if (cancel==1) QTest::mouseClick(view,Qt::RightButton);
        if (cancel==2) {
            QFocusEvent out(QEvent::FocusOut);
            QApplication::sendEvent(view,&out);
        }
        EXPECT_EQ(draft.revision(),rev);
        ASSERT_EQ(editor->selectedEntity(),1);
        EXPECT_GE(moveAxisHit(view,0).x(),0);
    }
    QTest::keyClick(view,Qt::Key_G);
    editor->setPerspectivePose({32,-256,16.125f},0,0,90);
    grabWheel(view,-2);
    EXPECT_EQ(draft.document().originalBytes(),before);
    QTest::keyClick(view,Qt::Key_Return);
    ASSERT_EQ(draft.revision(),rev+1);
    EXPECT_EQ(draft.firstValue(1,"origin"),"320 -256 16.125000");
    EXPECT_EQ(editor->selectedEntity(),1);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(Grab3D, UnsnappedCenteredPointStaysPutAndChangingSelectionCancels) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_target"},{"origin","0 0 16.125000"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_target"},{"origin","32 0 16"}}));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","grab-free");
    prefs.setValue("editor/selection/snap",false);
    prefs.setValue("editor/grid/size","16");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    editor->locateEntity(1,false);
    editor->setPerspectivePose({0,-256,16.125f},90,0,90);
    view->setFocus();
    const auto before=draft.document().originalBytes();
    const auto rev=draft.revision();
    QTest::keyClick(view,Qt::Key_G);
    QTest::keyClick(view,Qt::Key_G);
    ASSERT_EQ(draft.revision(),rev);
    QTest::keyClick(view,Qt::Key_G);
    grabWheel(view,2);
    editor->locateEntity(2,false);
    EXPECT_EQ(draft.document().originalBytes(),before);
    EXPECT_NE(QWidget::mouseGrabber(),view);
    editor->locateEntity(1,false);
    QTest::keyClick(view,Qt::Key_G);
    grabWheel(view,1);
    QTest::keyClick(view,Qt::Key_Enter);
    EXPECT_EQ(draft.firstValue(1,"origin"),"0 -16 16.125000");
    EXPECT_EQ(draft.firstValue(2,"origin"),"32 0 16");
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(Grab3D, MouseTurnFlightRepeatAndRotationSwitch) {
    Window w;
    w.resize(1480,920);
    w.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-16,-16,-16},{16,16,16},"GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    auto start = [&] {
        editor->locateEntity(0,false);
        editor->setPerspectivePose({0,-256,0},90,0,90);
        view->setFocus();
        QTest::keyClick(view,Qt::Key_G);
    };
    const auto before=draft.document().originalBytes();
    start();
    const QPointF center=view->rect().center();
    auto look = [&](QPointF pos) {
        QMouseEvent move(QEvent::MouseMove,pos,view->mapToGlobal(pos),Qt::NoButton,Qt::NoButton,{});
        QApplication::sendEvent(view,&move);
    };
    look(center);
    editor->setPerspectivePose({0,-256,0},90,0,90);
    look(center+QPointF(90,-40));
    QKeyEvent repeat(QEvent::KeyPress,Qt::Key_G,Qt::NoModifier,"g",true);
    QApplication::sendEvent(view,&repeat);
    EXPECT_EQ(draft.document().originalBytes(),before);
    QTest::keyClick(view,Qt::Key_G);
    const auto low=editor->brushScene().brushes.first().low;
    EXPECT_GT(low.x(),-16);
    EXPECT_GT(low.z(),-16);
    editor->undo(false);
    ASSERT_EQ(draft.document().originalBytes(),before);
    for (auto key : {Qt::Key_W,Qt::Key_A,Qt::Key_S,Qt::Key_D}) {
        SCOPED_TRACE(int(key));
        start();
        QTest::keyPress(view,key);
        QTest::qWait(160);
        QTest::keyRelease(view,key);
        EXPECT_EQ(draft.document().originalBytes(),before);
        QTest::keyClick(view,Qt::Key_G);
        const auto offset=editor->brushScene().brushes.first().low+QVector3D(16,16,16);
        const bool horizontal=key==Qt::Key_A || key==Qt::Key_D;
        EXPECT_GT(offset[horizontal ? 0 : 1]*(key==Qt::Key_A || key==Qt::Key_S ? -1 : 1),0);
        EXPECT_EQ(offset[horizontal ? 1 : 0],0);
        EXPECT_EQ(offset.z(),0);
        editor->undo(false);
        ASSERT_EQ(draft.document().originalBytes(),before);
    }
    start();
    grabWheel(view,1);
    QTest::keyClick(view,Qt::Key_R);
    EXPECT_LT(moveAxisHit(view,0).x(),0);
    QTest::keyClick(view,Qt::Key_Escape);
    EXPECT_GE(moveAxisHit(view,0).x(),0);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(Grab3D, PointGroupAndMixedSelectionKeepSpacingWithAxesDisabled) {
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-24,-16,0},{24,16,32},"GRID"));
    for (auto x : {-61,61})
        ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_target"},{"origin",QString("%1 0 16").arg(x)}}));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","grab-axes-disabled");
    prefs.setValue("editor/render/moveAxes",false);
    prefs.setValue("editor/grid/size","16");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top=editor->findChild<QWidget*>("topView");
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(top && view);
    const auto scale=std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    auto at=[&](int x) { return QPoint(qRound(top->width()*.5+x*scale),qRound(top->height()*.5)); };
    const auto before=draft.document().originalBytes();
    for (bool mixed : {false,true}) {
        SCOPED_TRACE(mixed);
        QTest::mouseClick(top,Qt::LeftButton,{},at(-61));
        QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(61));
        if (mixed) QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(0));
        ASSERT_EQ(editor->selectedBrushes().size(),mixed ? 1 : 0);
        editor->setPerspectivePose({0,-256,16},90,0,90);
        view->setFocus();
        const auto rev=draft.revision();
        QTest::keyClick(view,Qt::Key_G);
        grabWheel(view,-2);
        EXPECT_EQ(draft.document().originalBytes(),before);
        QTest::keyClick(view,Qt::Key_G);
        ASSERT_EQ(draft.revision(),rev+1);
        EXPECT_EQ(draft.firstValue(1,"origin"),"-61 32 16");
        EXPECT_EQ(draft.firstValue(2,"origin"),"61 32 16");
        EXPECT_EQ(editor->brushScene().brushes.first().low.y(),mixed ? 16 : -16);
        editor->undo(false);
        ASSERT_EQ(draft.document().originalBytes(),before);
    }
}

TEST(Grab3D, RenderedObjectsMatchDropWithoutOldImageOrBox) {
    QTemporaryDir tmp;
    const QString fixtures=QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    ASSERT_TRUE(QFile::copy(fixtures+"mdl/workshop_fan.mdl",tmp.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(fixtures+"spr/beacon.spr",tmp.filePath("beacon.spr")));
    // Use a stationary brush class here. A door adds its path overlay on drop.
    auto wall=sliding({});
    wall.replace("func_door","func_wall");
    const auto bytes=world+wall+
        "{\n\"classname\" \"env_sprite\"\n\"origin\" \"512 0 48\"\n\"model\" \"beacon.spr\"\n\"scale\" \"4\"\n}\n"
        "{\n\"classname\" \"cycler\"\n\"origin\" \"1024 0 48\"\n\"model\" \"fan.mdl\"\n\"scale\" \"2\"\n}\n";
    QFile source(tmp.filePath("live.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    ASSERT_EQ(source.write(bytes),bytes.size());
    source.close();
    Window w;
    w.resize(1480,920);
    w.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(source.fileName()));
    auto& draft=*studio->activeDraft();
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    QSettings prefs(tmp.filePath("view.ini"),QSettings::IniFormat);
    prefs.setValue("editor/render/moveAxes",false);
    prefs.setValue("editor/grid/size",16);
    prefs.setValue("editor/grid/entityNames",false);
    editor->restoreConfiguration(prefs);
    editor->frame();
    const auto out=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    auto capture=[&] {
        QTest::qWait(60);
        return view->grab().toImage().convertToFormat(QImage::Format_RGB32);
    };
    for (int id : {1,2,3}) {
        SCOPED_TRACE(id);
        editor->locateEntity(id,false);
        view->setFocus();
        const QVector3D eye((id-1)*512,-192,48);
        const auto end=eye+QVector3D(96,0,0);
        editor->setPerspectivePose(end,90,0,90);
        const auto old=capture();
        editor->setPerspectivePose(eye,90,0,90);
        QTest::keyClick(view,Qt::Key_G);
        editor->setPerspectivePose(end,90,0,90);
        const auto held=capture();
        EXPECT_EQ(draft.document().originalBytes(),bytes);
        QTest::keyClick(view,Qt::Key_G);
        const auto placed=capture();
        ASSERT_EQ(old.size(),held.size());
        ASSERT_EQ(placed.size(),held.size());
        if (!out.isEmpty()) {
            EXPECT_TRUE(held.save(out+QString("/held%1.png").arg(id)));
            EXPECT_TRUE(placed.save(out+QString("/placed%1.png").arg(id)));
        }
        int changed=0, matching=0;
        const int margin=qRound(9*held.devicePixelRatio());
        for (int y=0; y<held.height()-5*margin; ++y)
            for (int x=0; x<held.width(); ++x) {
                if (std::abs(x-held.width()/2)<margin && std::abs(y-held.height()/2)<margin) continue;
                if (old.pixel(x,y)==placed.pixel(x,y)) continue;
                ++changed;
                if (held.pixel(x,y)==placed.pixel(x,y)) ++matching;
            }
        EXPECT_GT(changed,50);
        EXPECT_GE(matching,changed*.95);
        editor->undo(false);
        ASSERT_EQ(draft.document().originalBytes(),bytes);
    }
}

TEST(MoveAxes, PointThenLargeAxisDragReusesGridAndCommitsOrCancelsOnce) {
    const auto previous=qgetenv("GAMS_VIEW_TRACE");
    const auto reset=qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    QTemporaryDir tmp;
    QFile map(tmp.filePath("axis.map"));
    QByteArray bytes="{\n\"classname\" \"worldspawn\"\n";
    for (int i=0;i<1024;++i) {
        const double x=(i%32-16)*16, y=(i/32)*16+128;
        bytes+=panel({x,y,-48},{x+12,y+12,-32});
    }
    bytes+="}\n{\n\"classname\" \"light\"\n\"origin\" \"256 0 48\"\n}\n"+sliding();
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(bytes),bytes.size());
    map.close();
    Window window;
    window.resize(1480,920);
    window.show();
    QApplication::processEvents();
    auto* e=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(e && studio && studio->openMap(map.fileName()));
    auto* view=e->findChild<QWidget*>("cameraView");
    auto* grid=e->findChild<QWidget*>("topView");
    ASSERT_TRUE(view && grid);
    e->frame();
    e->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    auto& draft=*studio->activeDraft();
    e->locateEntity(1,false);
    grid->setFocus();
    QTest::qWait(100);
    auto builds=[&]{return grid->property("gridWireBuilds").toInt();};
    const int initial=builds();
    ASSERT_GT(initial,0);
    const auto before=e->brushScene();
    for (int i=0;i<2;++i) {
        QTest::keyClick(grid,Qt::Key_Right);
        QApplication::processEvents();
        EXPECT_EQ(builds(),initial);
        EXPECT_EQ(e->brushScene().brushes.last().sourceDigest,draft.document().sha256());
    }
    EXPECT_EQ(draft.firstValue(1,"origin"),"288 0 48");
    EXPECT_NE(before.brushes.last().sourceDigest,draft.document().sha256());
    const auto pointOnly=draft.document().originalBytes();
    const auto rev=draft.revision();
    for (bool cancel : {true,false}) {
        e->locateEntity(2,false);
        e->setPerspectivePose({0,-320,48},90,0,90);
        view->setFocus();
        QTest::qWait(50);
        const auto hit=moveAxisHit(view,0);
        ASSERT_GE(hit.x(),0);
        const auto end=hit+(hit-view->rect().center());
        QTest::mousePress(view,Qt::LeftButton,{},hit);
        const auto draws=grid->property("gridSceneDraws").toInt();
        QTest::mouseMove(view,end);
        const auto preview=grid->grab().toImage();
        EXPECT_EQ(grid->property("gridSceneDraws").toInt(),draws);
        QTest::mouseRelease(view,Qt::LeftButton,{},end);
        ASSERT_TRUE(e->hasPendingEdit());
        EXPECT_EQ(draft.revision(),rev);
        if (cancel) QTest::keyClick(view,Qt::Key_Escape);
        else EXPECT_EQ(grid->grab().toImage(),preview);
        ASSERT_TRUE(QTest::qWaitFor([&]{return !e->hasPendingEdit();},5000));
        if (cancel) {
            EXPECT_EQ(draft.revision(),rev);
            EXPECT_TRUE(draft.document().originalBytes()==pointOnly);
        }
    }
    ASSERT_EQ(draft.revision(),rev+1);
    const auto rebuilt=BrushScene::build(draft);
    const auto delta=rebuilt.brushes.last().low-before.brushes.last().low;
    EXPECT_GT(delta.x(),0);
    EXPECT_EQ(delta.y(),0);
    EXPECT_EQ(delta.z(),0);
    EXPECT_EQ(e->brushScene().brushes.last().low,rebuilt.brushes.last().low);
    EXPECT_EQ(draft.firstValue(1,"origin"),"288 0 48");
    e->undo(false);
    EXPECT_TRUE(draft.document().originalBytes()==pointOnly);
    e->undo(false);
    e->undo(false);
    EXPECT_TRUE(draft.document().originalBytes()==bytes);
}

TEST(Grab3D, LargeMapCachesMovingStrokesAndPublishesOneUndoableDrop) {
    const auto previous=qgetenv("GAMS_VIEW_TRACE");
    const auto reset=qScopeGuard([&] {
        if (previous.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",previous);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    QTemporaryDir tmp;
    QByteArray bytes="{\n\"classname\" \"worldspawn\"\n";
    for (int i=0;i<1024;++i) {
        const double x=(i%32-16)*16, y=(i/32)*16+128;
        bytes+=panel({x,y,-48},{x+12,y+12,-32});
    }
    bytes+="}\n{\n\"classname\" \"func_wall\"\n";
    for (int i=0;i<128;++i) {
        const double x=(i%16-8)*8, y=(i/16-4)*8;
        bytes+=panel({x,y,0},{x+8,y+8,16});
    }
    bytes+="}\n";
    QFile map(tmp.filePath("group.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(bytes),bytes.size());
    map.close();
    Window window;
    window.resize(1480,920);
    window.show();
    QApplication::processEvents();
    auto* e=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(map.fileName()));
    e->frame();
    auto* view=e->findChild<QWidget*>("cameraView");
    auto* grid=e->findChild<QWidget*>("topView");
    ASSERT_TRUE(view && grid);
    e->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    auto begin=[&]{
        e->locateEntity(1,false);
        e->setPerspectivePose({0,-320,8},90,0,90);
        view->setFocus();
        QTest::keyClick(view,Qt::Key_G);
    };
    const auto revision=studio->activeDraft()->revision();
    begin();
    ASSERT_EQ(e->selectedBrushes().size(),128);
    const auto original=grid->grab().toImage();
    auto builds=[&]{return grid->property("grabStrokeBuilds").toInt();};
    const auto initial=builds();
    ASSERT_GT(initial,0);
    grabWheel(view,-1);
    EXPECT_NE(original,grid->grab().toImage());
    EXPECT_EQ(builds(),initial);
    grabWheel(view,-64);
    EXPECT_NE(original,grid->grab().toImage());
    EXPECT_GT(builds(),initial);
    grabWheel(view,65);
    EXPECT_EQ(original,grid->grab().toImage());
    grabWheel(view,-2);
    QTest::keyClick(view,Qt::Key_G);
    ASSERT_TRUE(e->hasPendingEdit());
    QTest::keyClick(view,Qt::Key_Escape);
    ASSERT_TRUE(QTest::qWaitFor([&]{return !e->hasPendingEdit();},5000));
    EXPECT_TRUE(studio->activeDraft()->document().originalBytes()==bytes);
    EXPECT_EQ(studio->activeDraft()->revision(),revision);
    begin();
    grabWheel(view,-2);
    const auto held=grid->grab().toImage();
    QTest::keyClick(view,Qt::Key_Return);
    ASSERT_TRUE(e->hasPendingEdit());
    EXPECT_EQ(held,grid->grab().toImage());
    ASSERT_TRUE(QTest::qWaitFor([&]{return !e->hasPendingEdit();},5000));
    ASSERT_EQ(studio->activeDraft()->revision(),revision+1);
    EXPECT_EQ(e->selectedBrushes().size(),128);
    EXPECT_FLOAT_EQ(e->brushScene().brushes.at(1024).low.y(),0.f);
    EXPECT_FLOAT_EQ(e->brushScene().brushes.first().low.y(),128.f);
    e->undo(false);
    EXPECT_TRUE(studio->activeDraft()->document().originalBytes()==bytes);
}

TEST(Grab3D, RegrabBeforePublicationUsesCommittedPivotAndKeepsUndoSteps) {
    QSettings(QSettings::IniFormat,QSettings::UserScope,"GAMS","CompilerStudio")
        .setValue("editor/navigation/mouse",false);
    QTemporaryDir tmp;
    QByteArray bytes="{\n\"classname\" \"worldspawn\"\n";
    const auto tile=panel({128,128,0},{144,144,16});
    bytes+=tile.repeated(1024);
    bytes+="}\n{\n\"classname\" \"func_wall\"\n"+panel({-8,-8,0},{8,8,16})+"}\n";
    QFile map(tmp.filePath("rapid.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(bytes),bytes.size());
    map.close();
    Window window;
    window.resize(1480,920);
    window.show();
    QApplication::processEvents();
    auto* e=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(map.fileName()));
    e->frame();
    auto* view=e->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    e->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    e->locateEntity(1,false);
    view->setFocus();
    QApplication::processEvents();
    e->setPerspectivePose({0,-320,8},90,0,90);
    ASSERT_FLOAT_EQ(e->brushScene().brushes.last().low.y(),-8.f);
    const auto revision=studio->activeDraft()->revision();
    auto drop=[&] {
        QTest::keyClick(view,Qt::Key_G);
        grabWheel(view,-1);
        QTest::keyClick(view,Qt::Key_Return);
    };
    drop();
    ASSERT_TRUE(e->hasPendingEdit());
    drop();
    ASSERT_TRUE(QTest::qWaitFor([&]{return !e->hasPendingEdit();},5000));
    ASSERT_EQ(studio->activeDraft()->revision(),revision+2);
    EXPECT_FLOAT_EQ(e->brushScene().brushes.last().low.y(),24.f);
    drop();
    ASSERT_TRUE(e->hasPendingEdit());
    QTest::keyClick(view,Qt::Key_G);
    grabWheel(view,-2);
    QTest::keyClick(view,Qt::Key_Escape);
    ASSERT_TRUE(QTest::qWaitFor([&]{return !e->hasPendingEdit();},5000));
    EXPECT_EQ(studio->activeDraft()->revision(),revision+3);
    EXPECT_FLOAT_EQ(e->brushScene().brushes.last().low.y(),40.f);
    // Queue multiple complete commands and cancel only the unfinished tail.
    // No event loop turn between releases, even on a fast test machine.
    for (int i=0;i<6;++i) drop();
    ASSERT_TRUE(e->hasPendingEdit());
    QTest::keyClick(view,Qt::Key_G);
    grabWheel(view,-3);
    QTest::keyClick(view,Qt::Key_Escape);
    ASSERT_TRUE(QTest::qWaitFor([&]{return !e->hasPendingEdit();},5000));
    ASSERT_EQ(studio->activeDraft()->revision(),revision+9);
    for (int i=6;i>0;--i) {
        EXPECT_FLOAT_EQ(e->brushScene().brushes.last().low.y(),40.f+16*i);
        e->undo(false);
    }
    EXPECT_FLOAT_EQ(e->brushScene().brushes.last().low.y(),40.f);
    e->undo(false);
    EXPECT_FLOAT_EQ(e->brushScene().brushes.last().low.y(),24.f);
    e->undo(false);
    EXPECT_FLOAT_EQ(e->brushScene().brushes.last().low.y(),8.f);
    e->undo(false);
    EXPECT_TRUE(studio->activeDraft()->document().originalBytes()==bytes);
}

TEST(Grab3D, MeasureGroupTranslation) {
    if (!qEnvironmentVariableIsSet("GAMS_GROUP_TIMINGS")) GTEST_SKIP();
    QSettings(QSettings::IniFormat,QSettings::UserScope,"GAMS","CompilerStudio")
        .setValue("editor/navigation/mouse",false);
    QTemporaryDir tmp;
    QByteArray bytes="{\n\"classname\" \"worldspawn\"\n";
    for (int i=0;i<8192;++i) {
        const double x=(i%128-64)*24, y=(i/128)*32+240;
        bytes+=panel({x,y,-48},{x+16,y+16,double(i%7)*8});
    }
    bytes+="}\n{\n\"classname\" \"func_wall\"\n";
    for (int i=0;i<256;++i) {
        const double x=(i%16-8)*8, z=(i/16-8)*8;
        bytes+=panel({x,-8,z},{x+6,8,z+6});
    }
    bytes+="}\n";
    QFile map(tmp.filePath("group.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(bytes),bytes.size());
    map.close();
    QString renderer;
    Window w;
    w.resize(1480,920);
    auto* e=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    e->reportWalkRenderer=[&](const QString& name){renderer=name;};
    w.show();
    QApplication::processEvents();
    ASSERT_TRUE(studio->openMap(map.fileName()));
    e->frame();
    auto* view=e->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    auto* modes=view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    e->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    auto flush=[] {
        QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
        QApplication::processEvents();
    };
    const auto out=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    QFile csv(out+"/group.csv");
    ASSERT_TRUE(csv.open(QIODevice::WriteOnly));
    csv.write("round,step,phase,ms,direct\n");
    struct PaintClock final : QObject {
        QElapsedTimer elapsed;
        QList<qint64> starts;
        bool eventFilter(QObject*,QEvent* event) override {
            if (event->type()==QEvent::Paint) starts.append(elapsed.nsecsElapsed());
            return false;
        }
    } paints;
    paints.elapsed.start();
    view->installEventFilter(&paints);
    QElapsedTimer clock;
    for (int round=-1;round<6;++round) {
        auto record=[&](const char* phase,int step,double ms) {
            if (round>=0) csv.write(QByteArray::number(round)+","+QByteArray::number(step)+","+phase+","+
                QByteArray::number(ms,'f',5)+","+QByteArray::number(int(view->property("vulkanPresented").toBool()))+"\n");
        };
        view->setFocus();
        QTest::keyClick(view,Qt::Key_Escape);
        e->setPerspectivePose({3,-321,3},90,0,90);
        QTest::qWait(60);
        ASSERT_TRUE(e->selectedBrushes().empty());
        clock.start();
        QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center());
        record("pick",0,clock.nsecsElapsed()/1.e6);
        ASSERT_FALSE(e->selectedBrushes().empty());
        e->locateEntity(1,false);
        e->setPerspectivePose({-1,-321,-1},90,0,90);
        view->setFocus();
        QTest::qWait(60);
        ASSERT_EQ(e->selectedBrushes().size(),256);
        ASSERT_EQ(view->property("viewMode").toInt(),6);
        clock.start();
        QTest::keyClick(view,Qt::Key_G);
        flush();
        record("start",0,clock.nsecsElapsed()/1.e6);
        paints.starts.clear();
        for (int step=0;step<24;++step) {
            clock.start();
            grabWheel(view,step%8<4 ? -1 : 1);
            flush();
            record("move",step,clock.nsecsElapsed()/1.e6);
        }
        ASSERT_GE(paints.starts.size(),24);
        for (int i=1;i<paints.starts.size();++i)
            record("interval",i,(paints.starts.at(i)-paints.starts.at(i-1))/1.e6);
        grabWheel(view,-2);
        flush();
        if (!round) {
            ASSERT_TRUE(view->grab().save(out+"/held.png"));
            if (qEnvironmentVariableIsSet("GAMS_GROUP_GRIDS")) for (const auto name : {"topView","frontView","sideView"}) {
                auto* grid=e->findChild<QWidget*>(name);
                ASSERT_TRUE(grid);
                ASSERT_TRUE(grid->grab().save(out+"/"+name+".png"));
            }
        }
        const auto rev=studio->activeDraft()->revision();
        QTimer pulse;
        pulse.setTimerType(Qt::PreciseTimer);
        qint64 last=0,stall=0;
        auto sample=[&] {
            const auto now=clock.nsecsElapsed();
            stall=std::max(stall,now-last);
            last=now;
        };
        QObject::connect(&pulse,&QTimer::timeout,&pulse,sample);
        clock.start();
        pulse.start(1);
        QTest::keyClick(view,Qt::Key_Return);
        while (e->hasPendingEdit() && clock.elapsed()<5000) {
            QApplication::processEvents();
            QTest::qSleep(1);
        }
        flush();
        sample();
        pulse.stop();
        record("drop",0,last/1.e6);
        record("stall",0,stall/1.e6);
        ASSERT_EQ(studio->activeDraft()->revision(),rev+1);
        for (int i=8192;i<8448;++i) ASSERT_EQ(e->brushScene().brushes.at(i).low.y(),24.f);
        if (!round) ASSERT_TRUE(view->grab().save(out+"/dropped.png"));
        e->undo(false);
        flush();
        ASSERT_TRUE(studio->activeDraft()->document().originalBytes()==bytes);
    }
    ASSERT_TRUE(renderer.contains("Vulkan")) << renderer.toStdString();
    RecordProperty("renderer",renderer.toStdString());
    RecordProperty("width",view->width());
    RecordProperty("height",view->height());
}

TEST(Grab3D, StressLiveMovement) {
    if (!qEnvironmentVariableIsSet("GAMS_GRAB_STRESS")) GTEST_SKIP();
    const auto out=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    ASSERT_FALSE(out.isEmpty());
    QTemporaryDir tmp;
    const QString fixtures=QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    ASSERT_TRUE(QFile::copy(fixtures+"mdl/workshop_fan.mdl",tmp.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(fixtures+"spr/beacon.spr",tmp.filePath("beacon.spr")));
    QByteArray bytes="{\n\"classname\" \"worldspawn\"\n";
    for (int i=0;i<4096;++i) {
        const double x=(i%64-32)*48, y=(i/64)*48+384;
        bytes+=panel({x,y,-64},{x+24,y+24,double(i%7)*8});
    }
    bytes+="}\n"+sliding({})+"{\n\"classname\" \"func_door\"\n";
    for (int i=0;i<128;++i) {
        const double x=(i%16-8)*8, z=(i/16)*12;
        bytes+=panel({x,90,z},{x+8,102,z+12});
    }
    bytes+="}\n{\n\"classname\" \"env_sprite\"\n\"origin\" \"-128 0 48\"\n\"model\" \"beacon.spr\"\n\"scale\" \"3\"\n}\n"
           "{\n\"classname\" \"cycler\"\n\"origin\" \"128 0 48\"\n\"model\" \"fan.mdl\"\n}\n";
    for (int i=0;i<256;++i)
        bytes+="{\n\"classname\" \"info_target\"\n\"origin\" \""+QByteArray::number((i%16-8)*96)+" "+
            QByteArray::number(512+(i/16)*128)+" 128\"\n}\n";
    QFile map(tmp.filePath("stress.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(bytes),bytes.size());
    map.close();
    Window w;
    w.resize(1480,920);
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    QString renderer;
    editor->reportWalkRenderer=[&](const QString& name) { renderer=name; };
    w.show();
    QApplication::processEvents();
    ASSERT_TRUE(studio->openMap(map.fileName()));
    auto& d=*studio->activeDraft();
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    editor->frame();
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    ASSERT_EQ(editor->brushScene().brushes.size(),4225);
    ASSERT_EQ(editor->brushScene().points.size(),258);
    QFile csv(out+"/samples.csv");
    ASSERT_TRUE(csv.open(QIODevice::WriteOnly));
    csv.write("entity,step,input_ms,update_ms,direct\n");
    const QVector3D centers[]={{},{0,0,48},{0,96,48},{-128,0,48},{128,0,48}};
    const auto start=d.revision();
    for (int id : {1,2,3,4}) {
        SCOPED_TRACE(id);
        editor->locateEntity(id,false);
        const auto eye=centers[id]-QVector3D(0,320,0);
        editor->setPerspectivePose(eye,90,0,90);
        view->setFocus();
        QTest::qWait(100);
        QTest::keyClick(view,Qt::Key_G);
        QElapsedTimer timer;
        for (int i=-16;i<120;++i) {
            const int phase=(i+16)%16;
            timer.start();
            editor->setPerspectivePose(eye+QVector3D(phase*2,0,0),90+(phase-8)*.7f,0,90);
            grabWheel(view,phase<8 ? 1 : -1);
            const auto input=timer.nsecsElapsed();
            QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
            QApplication::processEvents();
            const auto elapsed=timer.nsecsElapsed();
            if (i>=0) csv.write(QByteArray::number(id)+","+QByteArray::number(i)+","+
                QByteArray::number(input/1.e6,'f',5)+","+QByteArray::number(elapsed/1.e6,'f',5)+","+
                QByteArray::number(int(view->property("vulkanPresented").toBool()))+"\n");
            ASSERT_EQ(d.revision(),start);
        }
        ASSERT_TRUE(renderer.contains("Vulkan")) << renderer.toStdString();
        if (id==1) RecordProperty("renderer",renderer.toStdString());
        ASSERT_TRUE(view->grab().save(out+QString("/live%1.png").arg(id)));
        QTest::keyClick(view,Qt::Key_Escape);
        EXPECT_TRUE(d.document().originalBytes()==bytes);
    }
    // Scenarios 5 and 6 use the same scene for continuous sprite and model scaling.
    QSettings prefs(tmp.filePath("scale.ini"),QSettings::IniFormat);
    for (int id : {3,4}) {
        for (int toggle=0;toggle<10;++toggle) {
            prefs.setValue("editor/render/scaleHandle",bool(toggle%2));
            editor->restoreConfiguration(prefs);
            editor->locateEntity(id,false);
            editor->setPerspectivePose(centers[id]-QVector3D(0,320,0),90,0,90);
            const auto frame=view->grab().toImage();
            const QPoint hit=QPointF(view->width()*.5+72,view->height()*.5+72).toPoint();
            EXPECT_EQ(frame.pixel(hit*frame.devicePixelRatio())==qRgb(104,222,220),bool(toggle%2));
        }
        view->setFocus();
        const QPoint hit=QPointF(view->width()*.5+72,view->height()*.5+72).toPoint();
        QTest::mousePress(view,Qt::LeftButton,{},hit);
        QElapsedTimer timer;
        for (int i=-16;i<120;++i) {
            const int amount=(i+16)%16*4-30;
            const QPointF pos=hit+QPoint(amount,amount);
            QMouseEvent move(QEvent::MouseMove,pos,view->mapToGlobal(pos),Qt::NoButton,Qt::LeftButton,{});
            timer.start();
            QApplication::sendEvent(view,&move);
            const auto input=timer.nsecsElapsed();
            QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
            QApplication::processEvents();
            const auto elapsed=timer.nsecsElapsed();
            if (i>=0) csv.write(QByteArray::number(id+2)+","+QByteArray::number(i)+","+
                QByteArray::number(input/1.e6,'f',5)+","+QByteArray::number(elapsed/1.e6,'f',5)+","+
                QByteArray::number(int(view->property("vulkanPresented").toBool()))+"\n");
            ASSERT_EQ(d.revision(),start);
        }
        QTest::keyClick(view,Qt::Key_Escape);
        QTest::mouseRelease(view,Qt::LeftButton,{},hit);
        EXPECT_TRUE(d.document().originalBytes()==bytes);
    }
    csv.close();
    editor->reportWalkRenderer={};
}

TEST(MoveAxes, OnlyOnSelectionRespects3DOptionAndYieldsToRotation) {
    Window window;
    window.resize(1480,920);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && editor);
    auto& draft=*studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-32,-32,-32},{32,32,32},"GRID"));
    studio->refreshDraft();
    editor->frame();
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    auto visible = [&](bool expected) {
        QTest::qWait(40);
        for (int axis=0; axis<3; ++axis)
            EXPECT_EQ(moveAxisHit(view,axis).x()>=0,expected) << axis;
    };
    visible(false);
    QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center());
    ASSERT_TRUE(editor->selectedBrushes().contains({0,0}));
    visible(true);
    if (!dir.isEmpty()) EXPECT_TRUE(view->grab().save(dir+"/move.png"));
    QTest::keyClick(view,Qt::Key_R);
    visible(false);
    if (!dir.isEmpty()) EXPECT_TRUE(view->grab().save(dir+"/rotate.png"));
    QTest::keyClick(view,Qt::Key_Escape);
    visible(true);
    auto* options=window.findChild<QAction*>("configureStudio");
    ASSERT_TRUE(options);
    for (bool enable : {false,true}) {
        bool opened=false;
        QTimer::singleShot(0,&window,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto guard=qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* tabs=dialog->findChild<QTabWidget*>("configurationTabs");
            ASSERT_TRUE(tabs);
            tabs->setCurrentIndex(2);
            auto* toggle=tabs->currentWidget()->findChild<QCheckBox*>("editor/render/moveAxes");
            ASSERT_TRUE(toggle);
            EXPECT_EQ(toggle->isChecked(),!enable);
            QTest::qWait(30);
            if (!enable && !dir.isEmpty()) EXPECT_TRUE(dialog->grab().save(dir+"/option.png"));
            toggle->setChecked(enable);
            opened=true;
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        options->trigger();
        ASSERT_TRUE(opened);
        QSettings settings(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
        EXPECT_EQ(settings.value("editor/render/moveAxes").toBool(),enable);
        editor->locateEntity(0,false);
        visible(enable);
    }
    QTest::mouseClick(view,Qt::LeftButton,{},QPoint(view->width()-30,view->height()-30));
    EXPECT_TRUE(editor->selectedBrushes().isEmpty());
    visible(false);
}

TEST(MoveAxes, CompoundDoorMovesAsOneSelectionAndClearsAllGuides) {
    QTemporaryDir tmp;
    QFile source(tmp.filePath("pair.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    const auto bytes = world+"{\n\"classname\" \"func_door\"\n\"angles\" \"90 0 0\"\n"+
        panel({-40,-6,0},{0,6,96})+panel({0,-6,0},{40,6,96})+"}\n"+sliding({},145);
    ASSERT_EQ(source.write(bytes),bytes.size());
    source.close();
    Window w;
    w.resize(1480,920);
    w.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(w.centralWidget());
    auto* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && editor && studio->openMap(source.fileName()));
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    editor->frame();
    editor->locateEntity(1,true);
    editor->setPerspectivePose({0,-320,48},90,0,90);
    ASSERT_EQ(editor->selectedBrushes().size(),2);
    QTest::qWait(90);
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) EXPECT_TRUE(editor->grab().save(dir+"/selected.png"));
    const QPoint hit=moveAxisHit(view,0);
    ASSERT_GE(hit.x(),0);
    const auto end=hit+QPoint(48,0);
    const auto before=editor->brushScene().brushes;
    QTest::mousePress(view,Qt::LeftButton,{},hit);
    QTest::mouseMove(view,end);
    QTest::mouseRelease(view,Qt::LeftButton,{},end);
    const auto& after=editor->brushScene().brushes;
    ASSERT_EQ(after.size(),3);
    const auto offset=after[0].low-before[0].low;
    EXPECT_GT(offset.x(),0);
    EXPECT_EQ(after[1].low-before[1].low,offset);
    EXPECT_EQ(after[2].low,before[2].low);
    editor->undo(false);
    EXPECT_EQ(studio->activeDraft()->document().originalBytes(),bytes);
    QTest::mouseClick(view,Qt::LeftButton,{},QPoint(15,view->height()-20));
    QTest::qWait(60);
    EXPECT_TRUE(editor->selectedBrushes().isEmpty());
    EXPECT_LT(moveAxisHit(view,0).x(),0);
    if (!dir.isEmpty()) EXPECT_TRUE(editor->grab().save(dir+"/cleared.png"));
}

TEST(MoveAxes, PointSolidAndBrushEntityDragOnOneAxisAndUndo) {
    QTemporaryDir tmp;
    QFile file(tmp.filePath("move.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    const auto bytes = "{\n\"classname\" \"worldspawn\"\n"+panel({-288,-16,16},{-224,16,80})+"}\n"+
        sliding()+"{\n\"classname\" \"light\"\n\"origin\" \"256.000 0.000 48.000\"\n}\n";
    ASSERT_EQ(file.write(bytes),bytes.size());
    file.close();
    Window window;
    window.resize(1480,920);
    window.show();
    QApplication::processEvents();
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && editor && studio->openMap(file.fileName()));
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(0);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("8");
    window.findChild<QAction*>("barSnap")->setChecked(true);
    editor->frame();
    auto& d=*studio->activeDraft();
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    for (int id : {0,1,2}) {
        for (int axis=0;axis<3;++axis) {
            SCOPED_TRACE(id);
            SCOPED_TRACE(axis);
            const float x=(id-1)*256.f;
            editor->setPerspectivePose({x,-240,48},90,0,90);
            if (id==0) QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center());
            else editor->locateEntity(id,false);
            QTest::qWait(40);
            if (id!=2) ASSERT_TRUE(editor->selectedBrushes().contains({id,0}));
            const auto hit=moveAxisHit(view,axis);
            ASSERT_GE(hit.x(),0);
            const auto delta=hit-view->rect().center();
            const auto end=hit+(id==2 ? -delta : delta)+QPoint(-delta.y(),delta.x())/3;
            const auto revision=d.revision();
            const auto start=BrushScene::build(d);
            QTest::mouseClick(view,Qt::LeftButton,{},hit);
            EXPECT_EQ(d.revision(),revision);
            EXPECT_GE(moveAxisHit(view,axis).x(),0);
            if (axis==0 && !dir.isEmpty()) EXPECT_TRUE(view->grab().save(dir+QString("/axes-%1.png").arg(id)));
            for (bool cancel : {true,false}) {
                QTest::mousePress(view,Qt::LeftButton,{},hit);
                QTest::mouseMove(view,end);
                EXPECT_EQ(d.revision(),revision);
                if (cancel) QTest::keyClick(view,Qt::Key_Escape);
                QTest::mouseRelease(view,Qt::LeftButton,{},end);
                if (cancel) EXPECT_EQ(d.revision(),revision);
            }
            ASSERT_EQ(d.revision(),revision+1);
            auto position = [&](const BrushScene& scene) {
                return id==2 ? scene.points.first().position : scene.brushes.at(id).low;
            };
            const auto moved=position(BrushScene::build(d))-position(start);
            EXPECT_GT(moved[axis]*(id==2 ? -1 : 1),0);
            EXPECT_EQ(moved[(axis+1)%3],0);
            EXPECT_EQ(moved[(axis+2)%3],0);
            if (id==2) {
                const auto origin=d.firstValue(2,"origin").split(' ');
                const auto old=QString("256.000 0.000 48.000").split(' ');
                for (int i=0;i<3;++i) if (i!=axis) EXPECT_EQ(origin.at(i),old.at(i));
            }
            editor->undo(false);
            EXPECT_EQ(d.document().originalBytes(),bytes);
        }
    }
}

TEST(DoorPreview, CameraClickHighlightsAllFourPanesWithoutEditing) {
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("editor/render/backend","opengl");
    QTemporaryDir temp;
    QFile source(temp.filePath("door.map"));
    ASSERT_TRUE(source.open(QIODevice::WriteOnly));
    const auto bytes = world+sliding("\"angle\" \"0\"\n\"lip\" \"8\"\n");
    ASSERT_EQ(source.write(bytes),bytes.size());
    source.close();
    EntityStudio studio;
    QString renderer;
    MapEditor editor(studio);
    editor.reportWalkRenderer = [&](const QString& name) { renderer = name; };
    QMenu edit;
    editor.addBrushActions(&edit);
    studio.documentChanged = [&] { editor.refresh(); };
    editor.restoreConfiguration(prefs);
    editor.resize(1280,860);
    editor.show();
    ASSERT_TRUE(studio.openMap(source.fileName()));
    QApplication::processEvents();
    editor.frame();
    editor.setPerspectivePose({0,-240,48},90,0,90);
    QTest::qWait(120);
    auto* camera = editor.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    RecordProperty("renderer",renderer.toStdString());
    RecordProperty("nearbyDirect",int(camera->property("vulkanPresented").toBool()));
    if (QApplication::platformName()=="windows") EXPECT_TRUE(renderer.contains("Vulkan")) << renderer.toStdString();
    const auto revision = studio.activeDraft()->revision();
    QTest::mouseClick(camera,Qt::LeftButton,{},camera->rect().center());
    QTest::qWait(100);
    ASSERT_TRUE(editor.selectedBrushes().contains({1,0}));
    RecordProperty("selectedDirect",int(camera->property("vulkanPresented").toBool()));
    const auto dir = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!dir.isEmpty()) EXPECT_TRUE(editor.grab().save(dir+"/door.png"));
    auto amberPixels = [](QWidget* pane) {
        const auto image = pane->grab().toImage();
        int amber = 0;
        for (int y=0; y<image.height(); ++y)
            for (int x=0; x<image.width(); ++x)
                amber += image.pixelColor(x,y)==QColor(255,183,60);
        return amber;
    };
    for (const auto name : {"cameraView","topView","frontView","sideView"}) {
        auto* pane = editor.findChild<QWidget*>(name);
        ASSERT_TRUE(pane);
        EXPECT_GT(amberPixels(pane),4) << name;
    }
    editor.setPerspectivePose({0,-1300,48},90,0,90);
    QTest::qWait(60);
    EXPECT_EQ(amberPixels(camera),0);
    EXPECT_GT(amberPixels(editor.findChild<QWidget*>("topView")),4);
    EXPECT_EQ(studio.activeDraft()->revision(),revision);
    EXPECT_FALSE(studio.activeDraft()->canUndo());
    editor.setEntityHidden(1,true);
    EXPECT_TRUE(editor.isEntityHidden(1));
    EXPECT_EQ(amberPixels(editor.findChild<QWidget*>("topView")),0);
}
} // namespace
} // namespace gams
