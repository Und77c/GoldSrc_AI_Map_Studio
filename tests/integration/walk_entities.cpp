#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/walk_entities.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/walk_coverage.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QProcess>
#include <QElapsedTimer>
#include <QFile>
#include <QtMath>
#include <QKeyEvent>
#include <QLabel>
#include <QTest>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

namespace gams {
namespace {
void room(MapDraft& d, const QString& activator, int& door, int& source, bool rotating = false) {
    if (activator == "trigger_auto") {
        // Some MAPs list the startup trigger before its door.
        auto point = d.createPoint(d.revision(), {{"classname", activator}, {"origin", "96 96 48"}});
        ASSERT_TRUE(point);
        source = point.value();
    }
    ASSERT_TRUE(d.addBox({-160, -120, -16}, {160, 160, 0}, "FLOOR"));
    ASSERT_TRUE(d.addBox({-4, -40, 0}, {4, 0, 88}, "PANEL_A"));
    ASSERT_TRUE(d.addBox({-4, 0, 0}, {4, 40, 88}, "PANEL_B"));
    BrushKeys members{{0, 1}, {0, 2}};
    if (rotating) {
        ASSERT_TRUE(d.addBox({-2, 38, 40}, {2, 42, 48}, "ORIGIN"));
        members.insert({0, 3});
    }
    auto bound = d.convertBrushes(members, rotating ? "func_door_rotating" : "func_door");
    ASSERT_TRUE(bound);
    door = bound.value().cbegin()->first;
    if (activator != "trigger_auto") {
        if (activator == "func_button")
            ASSERT_TRUE(d.addBox({-48, 22, 32}, {-40, 28, 48}, "SWITCH"));
        else
            ASSERT_TRUE(d.addBox({-52, -24, 0}, {-44, 24, 72}, "AAATRIGGER"));
        auto control = gams::fixtures::bindBrush(d, 0, 1, activator);
        ASSERT_TRUE(control);
        source = control.value().first;
    }
    auto link = DoorConnection{source, door}.apply(d, d.revision());
    ASSERT_TRUE(link);
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname", "info_player_start"}, {"origin", "-96 0 36.02"}}));
}
// Loaded MAPs can contain brush classes outside the editor's quick-bind list.
Result<int> addWalkZone(MapDraft& draft, const QString& classname) {
    const auto owner = gams::fixtures::bindBrush(draft, 0,1,"trigger_once");
    if (!owner) return owner.error();
    const int id = owner.value().first;
    const auto changed = draft.apply(draft.revision(),{{PairAction::Set,id,draft.pairId(id,0),"classname",classname}});
    if (!changed) return changed.error();
    return id;
}
TEST(WalkEntities, PlainWorldSharesEditorBrushesWithoutChangingCollision) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-96,-96,-16},{96,96,0},"FLOOR"));
    ASSERT_TRUE(d.addBox({32,-96,0},{40,96,96},"CLIPBOARD"));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","0 0 36"}}));
    const auto editor = BrushScene::build(d);
    WalkEntities world(d,editor);
    ASSERT_TRUE(world.canCacheWorld());
    EXPECT_TRUE(world.scene().brushes.isSharedWith(editor.brushes));
    QVector3D pos{0,0,37}, velocity;
    for (int i=0;i<100;++i) world.advance(pos,velocity,{1,0,0},false,.01f);
    EXPECT_NEAR(pos.x(),16,.1);
    EXPECT_TRUE(world.scene().brushes.isSharedWith(editor.brushes));
    for (const auto* name : {"cLiP","NOCLIP","NULLNOCLIP","!water","CONTENTWATER","SKIP","MONSTERCLIP"}) {
        SCOPED_TRACE(name);
        auto mixed = editor;
        mixed.brushes[1].faces[3].texture = name;
        WalkEntities special(d,mixed);
        EXPECT_FALSE(special.scene().brushes.isSharedWith(mixed.brushes));
        EXPECT_FALSE(mixed.brushes.at(1).walkThrough);
        EXPECT_EQ(special.scene().brushes.at(1).walkThrough,
                  QStringList({"NOCLIP","NULLNOCLIP","!water","CONTENTWATER"}).contains(name));
    }
}
TEST(WalkEntities, ReenteringStaticWorldUsesCurrentCollisionAndToolFaces) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-96,-96,-16},{96,96,0},"FLOOR"));
    ASSERT_TRUE(draft.addBox({32,-96,0},{34,96,96},"WALL"));
    auto scene = BrushScene::build(draft);
    const auto floor = scene.brushes.constFirst();
    for (int i=0;i<128;++i) scene.brushes.append(floor);
    WalkEntities::WorldCache cache;
    ASSERT_TRUE(cache.prepare(scene.brushes));
    auto cross = [&](bool solid) {
        WalkEntities world(draft,scene,{},WalkGame::CounterStrike,&cache);
        EXPECT_EQ(world.scene().brushes.isSharedWith(scene.brushes),solid);
        QVector3D pos{0,0,37}, speed;
        for (int i=0;i<25;++i) world.advance(pos,speed,{1,0,0},false,.01f);
        if (solid) EXPECT_NEAR(pos.x(),16,.1);
        else EXPECT_GT(pos.x(),35);
    };
    cross(true);
    cross(true);
    scene.brushes[1].faces[0].texture = "NOCLIP";
    cross(false);
    EXPECT_FALSE(cache.prepare(scene.brushes));
    scene.brushes[1].faces[0].texture = "WALL";
    cross(true);
}
TEST(WalkEntities, WalkThroughHelpersAndBuyZoneToTriggerDoorButNotThroughClip) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    int door, source;
    ASSERT_NO_FATAL_FAILURE(room(d,"trigger_once",door,source));
    ASSERT_TRUE(d.addBox({-110,-48,0},{-58,48,96},"AAATRIGGER"));
    ASSERT_TRUE(addWalkZone(d,"func_buyzone"));
    ASSERT_TRUE(d.addBox({-76,-40,0},{-74,40,96},"HINT"));
    ASSERT_TRUE(d.addBox({-68,-40,0},{-66,40,96},"aAaTrIgGeR"));
    ASSERT_TRUE(d.addBox({72,-100,0},{80,100,96},"CLIP"));
    const auto editor = BrushScene::build(d);
    ASSERT_TRUE(editor.blocksCamera({-96,0,37}));
    WalkEntities world(d,editor);
    EXPECT_FALSE(world.scene().blocksCamera({-96,0,37}));
    EXPECT_TRUE(world.scene().blocksCamera({0,0,37}));
    QVector3D pos{-96,0,37}, velocity;
    for (int i=0;i<250;++i) world.advance(pos,velocity,{1,0,0},false,.01f);
    EXPECT_NEAR(pos.x(),56,.1);
    EXPECT_TRUE(editor.blocksCamera({0,0,37}));
}

TEST(WalkEntities, WalkTeleportUsesFeetFacingAndCannotLoopOrLandInsideSolid) {
    for (bool blocked : {false,true}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"FLOOR"));
        for (int x : {0,128}) {
            ASSERT_TRUE(d.addBox({double(x)-8,-48,0},{double(x)+8,48,88},"AAATRIGGER"));
            const auto trigger = addWalkZone(d,"trigger_teleport");
            ASSERT_TRUE(trigger);
            ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,trigger.value(),0,"target",x ? "start" : "end"}}));
        }
        ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_teleport_destination"},{"targetname","end"},
            {"origin","128 0 0"},{"angles","-10 90 0"}}));
        ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_teleport_destination"},{"targetname","start"},
            {"origin","0 0 0"}}));
        if (blocked) ASSERT_TRUE(d.addBox({124,-8,0},{132,8,96},"CLIP"));
        const auto editor = BrushScene::build(d);
        WalkEntities world(d,editor);
        EXPECT_EQ(editor.points.size(),2);
        EXPECT_TRUE(world.scene().points.isEmpty());
        QVector3D pos{-25,0,37}, velocity{250,0,0};
        world.advance(pos,velocity,{1,0,0},false,.01f);
        if (blocked) {
            EXPECT_FALSE(world.lastTeleport());
            EXPECT_LT(pos.x(),0);
            continue;
        }
        ASSERT_TRUE(world.lastTeleport());
        EXPECT_EQ(world.lastTeleport()->yaw,90);
        EXPECT_EQ(world.lastTeleport()->pitch,10);
        EXPECT_TRUE(velocity.isNull());
        EXPECT_EQ(pos,QVector3D(128,0,37));
        for (int i=0;i<30;++i) world.advance(pos,velocity,{},false,.01f);
        EXPECT_EQ(pos.x(),128);
        for (int i=0;i<25;++i) world.advance(pos,velocity,{1,0,0},false,.01f);
        EXPECT_GT(pos.x(),152);
        for (int i=0;i<50 && !world.lastTeleport();++i) world.advance(pos,velocity,{-1,0,0},false,.01f);
        ASSERT_TRUE(world.lastTeleport());
        EXPECT_EQ(pos.x(),0);
    }
}

TEST(WalkEntities, WalkPushMovesWithoutInputAndRespectsWallsAndFlags) {
    for (int flags : {0,1,2}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"FLOOR"));
        ASSERT_TRUE(d.addBox({-64,-48,0},{96,48,100},"AAATRIGGER"));
        const auto trigger = addWalkZone(d,"trigger_push");
        ASSERT_TRUE(trigger);
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,trigger.value(),0,"speed","200"},
            {PairAction::Append,trigger.value(),0,"angles","0 0 0"},
            {PairAction::Append,trigger.value(),0,"spawnflags",QString::number(flags)}}));
        ASSERT_TRUE(d.addBox({80,-128,0},{88,128,128},"PLAYERCLIP"));
        WalkEntities world(d,BrushScene::build(d));
        QVector3D pos{0,0,37}, velocity;
        for (int i=0;i<10;++i) world.advance(pos,velocity,{},false,.01f);
        if (!flags) EXPECT_NEAR(pos.x(),20,.02);
        if (flags==1) EXPECT_GT(pos.x(),0);
        for (int i=0;i<100;++i) world.advance(pos,velocity,{},false,.01f);
        if (!flags) EXPECT_NEAR(pos.x(),64,.1);
        if (flags==1) EXPECT_LT(pos.x(),50);
        if (flags==2) EXPECT_EQ(pos.x(),0);
    }
}

TEST(WalkEntities, F5WalkIntoTeleportContinuesForwardInDestinationDirection) {
    Window window;
    window.show();
    window.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(studio && camera);
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-192,-128,-16},{256,320,0},"FLOOR"));
    ASSERT_TRUE(d.addBox({-8,-64,0},{8,64,100},"AAATRIGGER"));
    const auto trigger = addWalkZone(d,"trigger_teleport");
    ASSERT_TRUE(trigger);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,trigger.value(),0,"target","landing"}}));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","-96 0 37"}}));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_teleport_destination"},{"targetname","landing"},
        {"origin","128 0 0"},{"angle","90"}}));
    studio->refreshDraft();
    editor->setPerspectivePose({-96,0,54},0,0,85);
    const auto bytes = d.document().originalBytes();
    const auto revision = d.revision();
    camera->setFocus();
    QTest::keyClick(camera,Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    QTest::keyPress(camera,Qt::Key_W);
    const auto turned = QTest::qWaitFor([&] {
        const auto pos = editor->walkingPosition();
        return pos && std::abs(pos->x()-128)<2 && pos->y()>32;
    },2500);
    QTest::keyRelease(camera,Qt::Key_W);
    EXPECT_TRUE(turned);
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    EXPECT_EQ(d.revision(),revision);
    EXPECT_EQ(d.document().originalBytes(),bytes);
}

TEST(WalkEntities, F5DemoPushesToTeleportThenWalkingOpensGateAndStopsAtClip) {
    Window window;
    window.resize(1280,800);
    window.show();
    window.activateWindow();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/walk-trigger.gams")));
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    const auto saveView = [&](const QString& phase) {
        const auto path = qEnvironmentVariable("GAMS_TRIGGER_SHOTS");
        if (!path.isEmpty()) EXPECT_TRUE(camera->grab().save(path+"/"+phase+".png"));
    };
    QString renderer;
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    auto reset = qScopeGuard([&] { editor->reportWalkRenderer = {}; });
    camera->setFocus();
    QTest::keyClick(camera,Qt::Key_F5);
    const auto at = [&](float y) {
        const auto pos = editor->walkingPosition();
        return pos && std::abs(pos->x()-128)<2 && std::abs(pos->y()-y)<2;
    };
    ASSERT_TRUE(QTest::qWaitFor([&] { return at(0); },2500));
    QTest::qWait(100);
    saveView("gate");
    EXPECT_TRUE(renderer.contains("F5") && renderer.contains("Vulkan")) << renderer.toStdString();
    QTest::keyPress(camera,Qt::Key_W);
    EXPECT_TRUE(QTest::qWaitFor([&] { return at(272); },3500));
    QTest::qWait(150);
    QTest::keyRelease(camera,Qt::Key_W);
    EXPECT_TRUE(at(272));
    saveView("clip");
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
}

TEST(WalkEntities, LadderClimbsHoldsDescendsAndJumpsOffWithoutHittingDecoration) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
    ASSERT_TRUE(d.addBox({0,-40,0},{8,40,128},"AAATRIGGER"));
    ASSERT_TRUE(addWalkZone(d,"func_ladder"));
    ASSERT_TRUE(d.addBox({0,-40,0},{6,40,128},"GRID"));
    ASSERT_TRUE(addWalkZone(d,"func_illusionary"));
    ASSERT_TRUE(d.addBox({8,-128,0},{256,128,128},"BRICK"));
    const auto editor = BrushScene::build(d);
    WalkEntities sim(d,editor);
    ASSERT_EQ(sim.scene().brushes.size(),3);
    EXPECT_TRUE(editor.blocksCamera({-10,0,48}));
    EXPECT_FALSE(sim.scene().blocksCamera({-10,0,48}));
    QVector3D pos{-64,0,37}, vel;
    const auto run = [&](int ticks, float x) {
        for (int i=0;i<ticks;++i) sim.advance(pos,vel,{x,0,0},false,.01f);
    };
    run(48,1);
    ASSERT_TRUE(sim.climbing());
    EXPECT_GT(pos.z(),64);
    const auto midway = pos;
    run(30,0);
    EXPECT_EQ(pos,midway);
    run(10,-1);
    EXPECT_NEAR(pos.z(),midway.z()-20,.1);
    run(90,1);
    EXPECT_GT(pos.x(),32);
    EXPECT_NEAR(pos.z(),164,.1);
    EXPECT_FALSE(sim.climbing());
    run(140,-1);
    EXPECT_NEAR(pos.z(),36,.1);
    EXPECT_LT(pos.x(),-20);
    pos = {-10,0,72};
    vel = {};
    run(1,1);
    ASSERT_TRUE(sim.climbing());
    sim.advance(pos,vel,{1,0,0},true,.01f);
    EXPECT_FALSE(sim.climbing());
    EXPECT_LT(vel.x(),-100);
    EXPECT_GT(vel.z(),0);
    run(5,1);
    EXPECT_FALSE(sim.climbing());
}

TEST(WalkEntities, LadderFlushWithSolidAcceptsContactAndMixedNoClipRemainsVisible) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
    ASSERT_TRUE(d.addBox({0,-32,0},{8,32,128},"AAATRIGGER"));
    ASSERT_TRUE(addWalkZone(d,"func_ladder"));
    ASSERT_TRUE(d.addBox({0,-128,0},{256,128,128},"GRID"));
    ASSERT_TRUE(d.addBox({-66,-48,0},{-64,48,96},"PANEL"));
    ASSERT_TRUE(d.paintFace(0,2,0,"NOCLIP"));
    const auto scene = BrushScene::build(d);
    WalkEntities sim(d,scene);
    ASSERT_EQ(sim.scene().brushes.size(),3);
    EXPECT_TRUE(scene.blocksCamera({-65,0,37}));
    EXPECT_FALSE(sim.scene().blocksCamera({-65,0,37}));
    QVector3D pos{-112,0,37}, vel;
    for (int i=0;i<155;++i) sim.advance(pos,vel,{1,0,0},false,.01f);
    EXPECT_GT(pos.x(),32);
    EXPECT_NEAR(pos.z(),164,.1);
}

TEST(WalkEntities, LadderRespectsLowCeilingsAndSidewaysExit) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
    ASSERT_TRUE(d.addBox({-32,0,0},{32,8,144},"AAATRIGGER"));
    ASSERT_TRUE(addWalkZone(d,"func_ladder"));
    ASSERT_TRUE(d.addBox({-256,-128,120},{256,128,136},"CLIP"));
    WalkEntities sim(d,BrushScene::build(d));
    QVector3D pos{0,-10,37}, vel;
    for (int i=0;i<80;++i) sim.advance(pos,vel,{0,1,0},false,.01f);
    EXPECT_TRUE(sim.climbing());
    EXPECT_NEAR(pos.z(),84,.1);
    for (int i=0;i<70;++i) sim.advance(pos,vel,{1,0,0},false,.01f);
    EXPECT_FALSE(sim.climbing());
    EXPECT_GT(pos.x(),48);
    EXPECT_NEAR(pos.z(),36,.1);
}

TEST(WalkEntities, LadderRouteSwitchPrefersFacingAndTogglesNamedPushWithoutUsingThroughWalls) {
    for (bool wall : {false,true}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
        ASSERT_TRUE(d.addBox({-60,-64,0},{64,64,80},"AAATRIGGER"));
        const auto push = addWalkZone(d,"trigger_push");
        ASSERT_TRUE(push);
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,push.value(),0,"spawnflags","2"},
            {PairAction::Append,push.value(),0,"targetname","fan"},{PairAction::Append,push.value(),0,"speed","100"}}));
        for (double x : {-32.,48.}) {
            ASSERT_TRUE(d.addBox({x,-8,40},{x+4,8,64},"PANEL"));
            const auto button = addWalkZone(d,"func_button");
            ASSERT_TRUE(button);
            ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,button.value(),0,"target",x>0?"fan":"none"}}));
        }
        if (wall) ASSERT_TRUE(d.addBox({24,-64,0},{32,64,80},"GRID"));
        WalkEntities sim(d,BrushScene::build(d));
        QVector3D pos{0,0,37}, vel;
        sim.advance(pos,vel,{},false,.01f);
        EXPECT_EQ(pos.x(),0);
        EXPECT_EQ(sim.use({0,0,52},nullptr,{1,0,0}),!wall);
        for (int i=0;i<5;++i) sim.advance(pos,vel,{},false,.01f);
        EXPECT_NEAR(pos.x(),wall ? 0 : 5,.1);
    }
}

TEST(WalkEntities, F5LadderRouteTeleportsClimbsAndRequiresUseToOpenGate) {
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    const QString lookKey = "editor/navigation/walkMouseLook";
    const auto oldLook = prefs.value(lookKey);
    const auto restoreLook = qScopeGuard([&] {
        if (oldLook.isValid()) prefs.setValue(lookKey,oldLook);
        else prefs.remove(lookKey);
    });
    prefs.setValue(lookKey,false);
    Window window;
    window.resize(1280,800);
    window.show();
    window.activateWindow();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/walk-ladder.gams")));
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && camera);
    const auto bytes = studio->activeDraft()->document().originalBytes();
    const auto saveView = [&](const QString& phase) {
        QTest::qWait(100);
        const auto path = qEnvironmentVariable("GAMS_LADDER_SHOTS");
        if (!path.isEmpty()) EXPECT_TRUE(camera->grab().save(path+"/"+phase+".png"));
    };
    QString renderer;
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    const auto reset = qScopeGuard([&] { editor->reportWalkRenderer = {}; });
    camera->setFocus();
    QTest::keyClick(camera,Qt::Key_F5);
    const auto at = [&](float y, float z) {
        const auto pos = editor->walkingPosition();
        return pos && std::abs(pos->x()-128)<2 && std::abs(pos->y()-y)<2 && std::abs(pos->z()-z)<2;
    };
    ASSERT_TRUE(QTest::qWaitFor([&] { return at(0,36); },2500));
    saveView("ladder");
    EXPECT_TRUE(renderer.contains("F5") && renderer.contains("Vulkan")) << renderer.toStdString();
    QTest::keyPress(camera,Qt::Key_W);
    const bool reached = QTest::qWaitFor([&] { return at(256,164); },3500);
    QTest::keyRelease(camera,Qt::Key_W);
    ASSERT_TRUE(reached);
    saveView("button");
    EXPECT_TRUE(at(256,164));
    QTest::keyClick(camera,Qt::Key_E);
    QTest::qWait(450);
    saveView("gate-open");
    QTest::keyPress(camera,Qt::Key_W);
    EXPECT_TRUE(QTest::qWaitFor([&] { return at(416,164); },2500));
    QTest::keyRelease(camera,Qt::Key_W);
    saveView("finish");
    EXPECT_TRUE(at(416,164));
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    EXPECT_EQ(studio->activeDraft()->document().originalBytes(),bytes);
}

TEST(WalkEntities, WaterDepthDivingPitchBuoyancyAndClip) {
    for (const auto& material : {"!POOL","CONTENTWATER","GRID"}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
        ASSERT_TRUE(d.addBox({-128,-128,0},{128,128,160},material));
        if (QString(material)=="GRID") ASSERT_TRUE(addWalkZone(d,"func_water"));
        ASSERT_TRUE(d.addBox({88,-128,0},{89,128,256},"CLIP"));
        const auto original = BrushScene::build(d);
        WalkEntities sim(d,original);
        QVector3D pos{0,0,181}, vel;
        sim.advance(pos,vel,{},false,.01f);
        EXPECT_EQ(sim.waterLevel(),1);
        pos.setZ(155);
        sim.advance(pos,vel,{},false,.01f);
        EXPECT_EQ(sim.waterLevel(),2);
        for (int i=0; i<45; ++i) sim.advance(pos,vel,{},false,.01f,false,250,10,true);
        EXPECT_EQ(sim.waterLevel(),3);
        EXPECT_LT(pos.z(),110);
        EXPECT_FALSE(sim.walker().hull.crouched);
        const auto low = pos.z();
        for (int i=0; i<20; ++i) sim.advance(pos,vel,{1,0,1},false,.01f);
        EXPECT_GT(pos.z(),low+8);
        for (int i=0; i<60; ++i) sim.advance(pos,vel,{1,0,0},false,.01f);
        EXPECT_NEAR(pos.x(),72,.1);
        for (int i=0; i<60; ++i) sim.advance(pos,vel,{},true,.01f);
        EXPECT_EQ(sim.waterLevel(),2);
        EXPECT_NEAR(vel.z(),0,.1f);
        EXPECT_GT(pos.z(),140);
        EXPECT_FALSE(sim.lastJump());
        EXPECT_FALSE(sim.scene().blocksCamera(pos));
    }
}

TEST(WalkEntities, WaterAirDamageAndSurfaceRecoveryAreSessionLocal) {
    for (int skin : {-1,-3,-4,-5}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
        ASSERT_TRUE(d.addBox({-128,-128,0},{128,128,160},"GRID"));
        auto zone = addWalkZone(d,"func_illusionary");
        ASSERT_TRUE(zone);
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,zone.value(),0,"skin",QString::number(skin)}}));
        WalkEntities sim(d,BrushScene::build(d),{},WalkGame::HalfLife);
        QVector3D pos{0,0,36.03f}, vel;
        sim.advance(pos,vel,{},false,.01f);
        EXPECT_EQ(sim.swimming(),skin!=-1);
        EXPECT_EQ(sim.health(),skin==-5 ? 70 : skin==-4 ? 88 : 100);
        if (skin!=-3) continue;
        for (int i=0; i<1220; ++i) sim.advance(pos,vel,{},false,.01f);
        EXPECT_EQ(sim.airSeconds(),0);
        EXPECT_LT(sim.health(),100);
        pos.setX(200);
        for (int i=0; i<220; ++i) sim.advance(pos,vel,{},false,.01f);
        EXPECT_EQ(sim.airSeconds(),12);
        EXPECT_EQ(sim.health(),100);
        EXPECT_EQ(sim.waterLevel(),0);
    }
}

TEST(WalkEntities, WaterJumpClearsOnlyLowUnobstructedBank) {
    for (int height : {160,220,0}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
        ASSERT_TRUE(d.addBox({-128,-128,0},{64,128,152},"!POOL"));
        ASSERT_TRUE(d.addBox({64,-128,0},{256,128,double(height ? height : 160)},"GRID"));
        if (!height) ASSERT_TRUE(d.addBox({-128,-128,202},{256,128,220},"CLIP"));
        WalkEntities sim(d,BrushScene::build(d));
        QVector3D pos{0,0,40}, vel;
        for (int i=0; i<190; ++i) sim.advance(pos,vel,{1,0,0},true,.01f);
        if (height==160) {
            EXPECT_GT(pos.x(),64);
            EXPECT_NEAR(pos.z(),196,.1);
            EXPECT_EQ(sim.waterLevel(),0);
            for (int i=0; i<30; ++i) sim.advance(pos,vel,{1,0,0},false,.01f);
            EXPECT_GT(pos.x(),100);
        } else EXPECT_NEAR(pos.x(),48,.1);
        EXPECT_FALSE(sim.scene().blocksCamera(pos));
    }
}

TEST(WalkEntities, WaterRouteSwitchDelaysTogglesDamageAndHonorsCooldown) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
    ASSERT_TRUE(d.addBox({-32,-48,0},{32,48,100},"AAATRIGGER"));
    const auto hurt = addWalkZone(d,"trigger_hurt");
    ASSERT_TRUE(hurt);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,hurt.value(),0,"targetname","burn"},
        {PairAction::Append,hurt.value(),0,"dmg","20"},{PairAction::Append,hurt.value(),0,"spawnflags","2"}}));
    ASSERT_TRUE(d.addBox({42,-24,38},{48,24,62},"GRID"));
    const auto button = addWalkZone(d,"func_button");
    ASSERT_TRUE(button);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,button.value(),0,"target","burn"},
        {PairAction::Append,button.value(),0,"delay","0.1"},{PairAction::Append,button.value(),0,"wait","0.5"}}));
    ASSERT_TRUE(d.addBox({-140,-48,0},{-100,48,100},"AAATRIGGER"));
    auto heal = addWalkZone(d,"trigger_hurt");
    ASSERT_TRUE(heal);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,heal.value(),0,"dmg","-30"}}));
    WalkEntities sim(d,BrushScene::build(d));
    QVector3D pos{0,0,37}, vel;
    auto ticks = [&](int n){for (int i=0; i<n; ++i) sim.advance(pos,vel,{},false,.01f);};
    ASSERT_TRUE(sim.use({0,0,50}));
    ticks(8);
    EXPECT_EQ(sim.health(),100);
    EXPECT_FALSE(sim.use({0,0,50}));
    ticks(6);
    EXPECT_EQ(sim.health(),90);
    ticks(50);
    EXPECT_EQ(sim.health(),80);
    ASSERT_TRUE(sim.use({0,0,50}));
    ticks(65);
    EXPECT_EQ(sim.health(),80);
    pos.setX(-120);
    ticks(1);
    EXPECT_EQ(sim.health(),95);
    ticks(60);
    EXPECT_EQ(sim.health(),100);
    sim.resetWalker(false);
    EXPECT_EQ(sim.health(),100);
}

TEST(WalkEntities, WaterRouteDoorContactUseToggleAndConveyor) {
    for (int flags : {0,288}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
        ASSERT_TRUE(d.addBox({48,-64,0},{56,64,120},"GRID"));
        const auto door = addWalkZone(d,"func_door");
        ASSERT_TRUE(door);
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,door.value(),0,"angle","-1"},
            {PairAction::Append,door.value(),0,"speed","300"},{PairAction::Append,door.value(),0,"target","belt"},
            {PairAction::Append,door.value(),0,"wait","0.25"},{PairAction::Append,door.value(),0,"spawnflags",QString::number(flags)}}));
        ASSERT_TRUE(d.addBox({64,-128,0},{256,128,8},"GRID"));
        auto belt = addWalkZone(d,"func_conveyor");
        ASSERT_TRUE(belt);
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,belt.value(),0,"targetname","belt"},
            {PairAction::Append,belt.value(),0,"angle","180"},{PairAction::Append,belt.value(),0,"speed","100"}}));
        WalkEntities sim(d,BrushScene::build(d));
        QVector3D pos{31.97f,0,36.03f}, vel;
        auto ticks = [&](int n){for (int i=0;i<n;++i) sim.advance(pos,vel,{},false,.01f);};
        ticks(45);
        // The door probe spans 32 units. Its feet must clear the adjacent 8-unit belt.
        EXPECT_EQ(sim.scene().blocksCamera({50,0,46}),flags!=0);
        if (flags) {
            ASSERT_TRUE(sim.use({32,0,56}));
            ticks(130);
            EXPECT_FALSE(sim.scene().blocksCamera({50,0,46}));
        }
        pos = {100,0,44.03f};
        ticks(18);
        EXPECT_NEAR(pos.x(),118,.1);
        if (flags) ASSERT_TRUE(sim.use({32,0,120}));
        ticks(66);
        EXPECT_TRUE(sim.scene().blocksCamera({50,0,46}));
    }
}

TEST(WalkEntities, WaterRouteGravityPersistsUntilNextVolumeOrRespawn) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
    ASSERT_TRUE(d.addBox({-32,-48,0},{32,48,300},"AAATRIGGER"));
    const auto zone = addWalkZone(d,"trigger_gravity");
    ASSERT_TRUE(zone);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,zone.value(),0,"gravity","0.25"}}));
    WalkEntities sim(d,BrushScene::build(d));
    QVector3D pos{0,0,210}, vel;
    sim.advance(pos,vel,{},false,.05f);
    EXPECT_NEAR(vel.z(),-10,.01);
    pos.setX(110);
    sim.advance(pos,vel,{},false,.05f);
    EXPECT_NEAR(vel.z(),-20,.01);
    sim.resetWalker(false);
    sim.advance(pos,vel,{},false,.05f);
    EXPECT_NEAR(vel.z(),-60,.01);
}

TEST(WalkEntities, WaterRouteRepeatTriggerTimesRelayChainAndWaitsToRestoreWall) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
    ASSERT_TRUE(d.addBox({-32,-48,0},{32,48,100},"AAATRIGGER"));
    auto zone = addWalkZone(d,"trigger_multiple");
    ASSERT_TRUE(zone);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,zone.value(),0,"target","first"},
        {PairAction::Append,zone.value(),0,"wait","0.5"},{PairAction::Append,zone.value(),0,"delay","0.1"}}));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","trigger_relay"},{"targetname","first"},
        {"origin","0 0 80"},{"target","second"},{"delay","0.1"}}));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","trigger_relay"},{"targetname","second"},
        {"origin","0 0 64"},{"target","wall"},{"triggerstate","2"}}));
    ASSERT_TRUE(d.addBox({96,-128,0},{104,128,128},"GRID"));
    auto wall = addWalkZone(d,"func_wall_toggle");
    ASSERT_TRUE(wall);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,wall.value(),0,"targetname","wall"}}));
    const auto editor = BrushScene::build(d);
    WalkEntities sim(d,editor);
    QVector3D pos{0,0,37}, vel;
    const QVector3D check{100,0,37};
    auto ticks = [&](int n){for (int i=0;i<n;++i) sim.advance(pos,vel,{},false,.01f);};
    ticks(18);
    EXPECT_TRUE(sim.scene().blocksCamera(check));
    ticks(5);
    EXPECT_FALSE(sim.scene().blocksCamera(check));
    EXPECT_TRUE(sim.scene().brushes.constLast().displayGroups & walkHiddenGroups);
    ticks(33);
    pos = check;
    ticks(22);
    EXPECT_FALSE(sim.scene().blocksCamera(check));
    pos.setX(160);
    ticks(2);
    EXPECT_TRUE(sim.scene().blocksCamera(check));
    EXPECT_FALSE(sim.scene().brushes.constLast().displayGroups & walkHiddenGroups);
    EXPECT_TRUE(editor.blocksCamera(check));
}

TEST(WalkEntities, WaterRouteTouchButtonEnablesHurtOnceAndRespawnRestoresHealth) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-256,-128,-16},{256,128,0},"GRID"));
    ASSERT_TRUE(d.addBox({-32,-48,0},{32,48,100},"AAATRIGGER"));
    auto hurt = addWalkZone(d,"trigger_hurt");
    ASSERT_TRUE(hurt);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,hurt.value(),0,"targetname","burn"},
        {PairAction::Append,hurt.value(),0,"spawnflags","2"},{PairAction::Append,hurt.value(),0,"dmg","200"}}));
    ASSERT_TRUE(d.addBox({16,-32,0},{24,32,96},"GRID"));
    auto key = addWalkZone(d,"func_button");
    ASSERT_TRUE(key);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,key.value(),0,"target","burn"},
        {PairAction::Append,key.value(),0,"spawnflags","256"},{PairAction::Append,key.value(),0,"wait","-1"}}));
    WalkEntities sim(d,BrushScene::build(d));
    QVector3D pos{-.03f,0,37}, vel;
    sim.advance(pos,vel,{},false,.01f);
    EXPECT_EQ(sim.health(),0);
    sim.resetWalker(false);
    EXPECT_EQ(sim.health(),100);
    EXPECT_FALSE(sim.use({0,0,48}));
}

TEST(WalkEntities, F5WaterDiveSurfaceClimbUseDoorAndRideBelt) {
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    const QString backend = "editor/render/backend";
    const auto oldBackend = prefs.value(backend);
    const auto restoreBackend = qScopeGuard([&] {
        if (oldBackend.isValid()) prefs.setValue(backend,oldBackend);
        else prefs.remove(backend);
    });
    prefs.setValue(backend,"opengl");
    const QString lookKey = "editor/navigation/walkMouseLook";
    const auto oldLook = prefs.value(lookKey);
    const auto restoreLook = qScopeGuard([&] {
        if (oldLook.isValid()) prefs.setValue(lookKey,oldLook);
        else prefs.remove(lookKey);
    });
    prefs.setValue(lookKey,false);
    Window window;
    window.resize(1280,800);
    window.show();
    window.activateWindow();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/walk-water.gams")));
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && camera);
    const auto bytes = studio->activeDraft()->document().originalBytes();
    const auto saveView = [&](const QString& phase) {
        QTest::qWait(100);
        const auto path = qEnvironmentVariable("GAMS_WATER_SHOTS");
        if (!path.isEmpty()) EXPECT_TRUE(camera->grab().save(path+"/"+phase+".png"));
    };
    QString renderer;
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    const auto reset = qScopeGuard([&] { editor->reportWalkRenderer = {}; });
    camera->setFocus();
    QTest::keyClick(camera,Qt::Key_F5);
    auto* hud = camera->findChild<QLabel*>("walkSpeedReadout");
    ASSERT_TRUE(hud);
    const auto at = [&](float x, float z) {
        const auto pos = editor->walkingPosition();
        return pos && std::abs(pos->x()-x)<2 && std::abs(pos->z()-z)<2;
    };
    QTest::keyPress(camera,Qt::Key_Control);
    const bool submerged = QTest::qWaitFor([&]{return at(0,36);},3000);
    QTest::keyRelease(camera,Qt::Key_Control);
    ASSERT_TRUE(submerged);
    saveView("dive");
    EXPECT_TRUE(renderer.contains("F5") && renderer.contains("Vulkan")) << renderer.toStdString();
    EXPECT_TRUE(hud->text().contains("90") || hud->text().contains("80")) << hud->text().toStdString();
    QTest::keyPress(camera,Qt::Key_W);
    QTest::keyPress(camera,Qt::Key_Space);
    const bool ashore = QTest::qWaitFor([&]{return at(448,196);},5000);
    QTest::keyRelease(camera,Qt::Key_Space);
    QTest::keyRelease(camera,Qt::Key_W);
    saveView("bank");
    ASSERT_TRUE(ashore);
    EXPECT_FALSE(hud->text().contains("HP"));
    QTest::keyClick(camera,Qt::Key_E);
    QTest::qWait(950);
    saveView("door");
    QTest::keyPress(camera,Qt::Key_W);
    EXPECT_TRUE(QTest::qWaitFor([&]{
        const auto pos = editor->walkingPosition();
        return pos && pos->x()>492;
    },1600));
    QTest::keyRelease(camera,Qt::Key_W);
    EXPECT_TRUE(QTest::qWaitFor([&]{return at(624,196);},2200));
    saveView("finish");
    QTest::keyClick(camera,Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    EXPECT_EQ(studio->activeDraft()->document().originalBytes(),bytes);
}

TEST(WalkEntities, SmallStuckOffsetsRestoreWallSlideWithoutCrossingThinWalls) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-256,-256,-16},{256,256,0},"FLOOR"));
    ASSERT_TRUE(draft.addBox({16,-256,0},{17,256,128},"WALL"));
    const auto scene = BrushScene::build(draft);
    for (const auto game : {WalkGame::CounterStrike,WalkGame::HalfLife}) {
        for (bool crouched : {false,true}) {
            WalkEntities sim(draft,scene,{},game);
            sim.resetWalker(crouched);
            const auto height = sim.walker().hull.halfHeight();
            QVector3D pos{.0625f,0,height-.0625f}, vel{0,100,0};
            ASSERT_TRUE(scene.blocksCamera(pos,sim.walker().hull));
            sim.advance(pos,vel,{0,1,0},false,.01f,false,250,10,crouched);
            EXPECT_FALSE(scene.blocksCamera(pos,sim.walker().hull));
            EXPECT_TRUE(sim.walker().grounded);
            EXPECT_LE(pos.x(),0);
            EXPECT_GE(pos.x(),-.125f);
            EXPECT_GT(pos.y(),.5f);
            EXPECT_NEAR(pos.z(),height,.125f);
        }
    }
    WalkerState player;
    QVector3D pos{4,0,36.03125f}, vel{2000,0,0};
    movePlayer({scene}, player,pos,vel,{1,0,0},false,.01f);
    EXPECT_EQ(pos,QVector3D(4,0,36.03125f));
    EXPECT_TRUE(vel.isNull());
}

TEST(WalkEntities, VelocityLimitPrecedesGroundFrictionAndInvalidAxesDoNotPoisonMotion) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-256,-256,-16},{256,256,0},"FLOOR"));
    const auto scene = BrushScene::build(draft);
    for (auto game : {WalkGame::CounterStrike,WalkGame::HalfLife}) {
        WalkerState state{game};
        QVector3D pos{0,0,36.03125f}, vel{3000,0,0};
        movePlayer({scene}, state,pos,vel,{},false,.01f);
        EXPECT_NEAR(vel.x(),1920.f,.001f);
        EXPECT_NEAR(pos.x(),19.2f,.001f);
        vel = {float(qQNaN()),100,0};
        movePlayer({scene}, state,pos,vel,{},false,.01f);
        EXPECT_FLOAT_EQ(vel.x(),0.f);
        EXPECT_NEAR(vel.y(),96.f,.001f);
        EXPECT_NEAR(pos.y(),.96f,.001f);
    }
}

TEST(WalkEntities, SurfaceSwimUsesWaterDragAndClimbsALowBankWithoutJumpKey) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-128,-128,-16},{256,128,0},"FLOOR"));
    ASSERT_TRUE(draft.addBox({-128,-128,0},{64,128,152},"!POOL"));
    ASSERT_TRUE(draft.addBox({64,-128,0},{512,128,160},"BANK"));
    for (auto game : {WalkGame::CounterStrike,WalkGame::HalfLife}) {
        WalkEntities sim(draft,BrushScene::build(draft),{},game);
        QVector3D pos{0,0,80}, vel{100,0,0};
        sim.advance(pos,vel,{0,1,0},false,.01f,false,250);
        EXPECT_NEAR(vel.x(),96.f,.001f);
        EXPECT_NEAR(vel.y(),20.f,.001f);
        pos = {44,0,148};
        vel = {};
        sim.advance(pos,vel,{1,0,0},false,.01f);
        EXPECT_GT(vel.z(),200);
        for (int i=0;i<100;++i) sim.advance(pos,vel,{1,0,0},false,.01f);
        EXPECT_GT(pos.x(),64);
        EXPECT_NEAR(pos.z(),196,.1);
        EXPECT_FALSE(sim.scene().blocksCamera(pos));
    }
}

TEST(WalkEntities, BankExitChecksFacingMomentumAndOverheadClearance) {
    for (int scenario=0;scenario<5;++scenario) {
        SCOPED_TRACE(scenario);
        MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(draft.addBox({-128,-128,0},{64,128,152},"!POOL"));
        ASSERT_TRUE(draft.addBox({64,-128,0},{256,128,160},"BANK"));
        if (scenario==3) ASSERT_TRUE(draft.addBox({32,-128,222},{256,128,223},"CLIP"));
        WalkEntities sim(draft,BrushScene::build(draft));
        QVector3D pos{44,0,148}, vel;
        if (scenario==1) vel.setX(-100);
        if (scenario==2) vel.setZ(-181);
        const QVector3D facing = scenario==0 ? QVector3D(0,1,0) : QVector3D(1,0,0);
        sim.advance(pos,vel,{1,0,0},true,.01f,false,250,10,false,facing);
        if (scenario==4) {
            EXPECT_FLOAT_EQ(vel.z(),225);
            sim.advance(pos,vel,{},false,.01f,false,250,10,false,{0,1,0});
            EXPECT_FLOAT_EQ(vel.x(),50);
            EXPECT_FLOAT_EQ(vel.y(),0);
            sim.resetWalker(false);
            pos = {0,0,100};
            vel = {};
            sim.advance(pos,vel,{},false,.01f);
            EXPECT_FLOAT_EQ(vel.x(),0);
            EXPECT_LT(vel.z(),0);
        } else EXPECT_LE(vel.z(),100);
        EXPECT_FALSE(sim.scene().blocksCamera(pos));
    }
}

TEST(WalkEntities, ReplaysCs16DllDryMovementAt100Hz) {
    QFile csv(QStringLiteral(GAMS_SOURCE_DIR "/tests/reference/cs-pm-100hz.csv"));
    ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
    csv.readLine();
    for (int scenario = 0; scenario < 10; ++scenario) {
        SCOPED_TRACE(scenario);
        MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(draft.addBox({-2048,-2048,-64}, {2048,2048,0}, "FLOOR"));
        if (scenario == 4)
            ASSERT_TRUE(draft.addBox({128,-2048,0}, {192,2048,256}, "WALL"));
        if (scenario == 6)
            ASSERT_TRUE(draft.addBox({80,-2048,0}, {2048,2048,16}, "STEP"));
        auto scene = BrushScene::build(draft);
        if (scenario == 7) {
            // Face z = x/2 - 8 gives a 32-wide hull the reference centre plane z = x/2 + 36.
            SceneBrush ramp{0, 1};
            ramp.low = {-2048,-2048,-2048};
            ramp.high = {2048,2048,1024};
            const auto inward = QVector3D(.5f, 0, -1).normalized();
            ramp.faces.append(BrushSurface{inward, -8 * inward.z()});
            scene.brushes.append(ramp);
        }
        WalkerState state;
        QVector3D pos{0,0,36.03125f}, vel{scenario == 9 ? 500.f : 0.f,0,0};
        float maxPos = 0, maxVel = 0, maxEye = 0, maxStamina = 0;
        int mismatchedFlags = 0;
        for (int tick = 1; tick <= 190; ++tick) {
            const auto row = csv.readLine().trimmed().split(',');
            ASSERT_EQ(row.size(), 18);
            ASSERT_EQ(row[0].toInt(), scenario);
            ASSERT_EQ(row[1].toInt(), tick);
            const auto yaw = qDegreesToRadians(row[5].toFloat());
            const QVector3D forward{std::cos(yaw),std::sin(yaw),0}, right{forward.y(),-forward.x(),0};
            movePlayer({scene}, state, pos, vel, forward * row[3].toFloat() + right * row[4].toFloat(),
                                row[6].toInt(), .01f, false, 250, row[2].toInt(), row[7].toInt());
            auto vectorAt = [&](int i) { return QVector3D(row[i].toFloat(),row[i+1].toFloat(),row[i+2].toFloat()); };
            maxPos = std::max(maxPos, (pos - vectorAt(8)).length());
            maxVel = std::max(maxVel, (vel - vectorAt(11)).length());
            maxEye = std::max(maxEye, std::abs(state.viewOffset - row[17].toFloat()));
            maxStamina = std::max(maxStamina, std::abs(state.staminaMs - row[16].toFloat()));
            mismatchedFlags += state.grounded != bool(row[14].toInt()) || state.hull.crouched != bool(row[15].toInt());
        }
        RecordProperty("maxPositionError" + std::to_string(scenario), std::to_string(maxPos));
        RecordProperty("maxVelocityError" + std::to_string(scenario), std::to_string(maxVel));
        EXPECT_LT(maxPos, .01f);
        EXPECT_LT(maxVel, .01f);
        EXPECT_LT(maxEye, .001f);
        EXPECT_LT(maxStamina, .001f);
        EXPECT_EQ(mismatchedFlags, 0);
    }
    EXPECT_TRUE(csv.atEnd());
}
TEST(WalkEntities, HalfLifeScalesClientInputBeforeSpeedCapAndPreservesViewOnReset) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-512,-512,-32}, {512,512,0}, "FLOOR"));
    WalkEntities walk(draft, BrushScene::build(draft), {}, WalkGame::HalfLife);
    EXPECT_FLOAT_EQ(walk.walker().viewOffset, 28.f);
    auto speed = [&](QVector3D input, bool slow) {
        walk.resetWalker(false);
        QVector3D pos{0,0,36.03125f}, velocity;
        for (int i = 0; i < 60; ++i) walk.advance(pos, velocity, input, false, .01f, slow);
        return velocity.length();
    };
    EXPECT_NEAR(speed({1,0,0}, false), 320.f, .01f);
    EXPECT_NEAR(speed({1,0,0}, true), 120.f, .01f);
    EXPECT_NEAR(speed({1,1,0}, true), std::sqrt(2.f) * 120, .01f);
    walk.resetWalker(true);
    EXPECT_FLOAT_EQ(walk.walker().viewOffset, 12.f);
    walk.resetWalker(false);
    EXPECT_FLOAT_EQ(walk.walker().viewOffset, 28.f);
    QVector3D pos{0,0,36.03125f}, velocity;
    auto duck = [&] { walk.advance(pos, velocity, {1,0,0}, false, .01f, false, 320, 10, true); };
    for (int i = 0; i < 21; ++i) duck();
    EXPECT_NEAR(walk.walker().viewOffset, 11.f, .01f);
    EXPECT_NEAR(velocity.x(), 320.f, .01f);
    for (int i = 0; i < 60; ++i) duck();
    EXPECT_TRUE(walk.walker().hull.crouched);
    EXPECT_NEAR(walk.walker().viewOffset, 12.f, .01f);
    EXPECT_NEAR(velocity.x(), 320.f * .333f, .01f);
}
TEST(WalkEntities, HalfLifeRepeatsFullJumpsAndOnlyLimitsExcessiveTakeoffSpeed) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-1024,-128,-32}, {1024,128,0}, "FLOOR"));
    const auto floor = BrushScene::build(draft);
    WalkerState state{WalkGame::HalfLife};
    QVector3D pos{0,0,36.03125f}, velocity{500,0,0};
    movePlayer({floor}, state, pos, velocity, {}, true, .01f);
    const float jump = velocity.z();
    EXPECT_GT(jump, 250.f);
    EXPECT_FLOAT_EQ(velocity.x(), 500.f);
    EXPECT_FLOAT_EQ(state.staminaMs, 0.f);
    for (int i = 0; i < 100 && !state.grounded; ++i)
        movePlayer({floor}, state, pos, velocity, {}, false, .01f);
    ASSERT_TRUE(state.grounded);
    velocity.setX(600);
    movePlayer({floor}, state, pos, velocity, {}, true, .01f);
    EXPECT_FLOAT_EQ(velocity.z(), jump);
    EXPECT_NEAR(velocity.x(), 320.f * 1.7f * .65f, .02f);
}
TEST(WalkEntities, CounterStrafeStopsSoonerThanReleasingTheKey) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({-256,-64,-32}, {512,64,0}, "FLOOR"));
    const auto floor = BrushScene::build(d);
    WalkerState brake, coast;
    QVector3D a{0,0,36.03125f}, b = a, va{250,0,0}, vb = va;
    for (int i = 0; i < 8; ++i) {
        movePlayer({floor}, brake, a, va, {-1,0,0}, false, .01f);
        movePlayer({floor}, coast, b, vb, {}, false, .01f);
        if (i == 0) {
            EXPECT_FLOAT_EQ(va.x(), 215);
            EXPECT_FLOAT_EQ(vb.x(), 240);
        }
    }
    EXPECT_LT(va.x(), 20);
    EXPECT_GT(vb.x(), 175);
    EXPECT_LT(a.x(), b.x());
}
TEST(WalkEntities, WalksOverEighteenUnitStepButStopsAtNineteen) {
    for (int height : {18, 19}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(d.addBox({-256,-64,-32}, {512,64,0}, "FLOOR"));
        ASSERT_TRUE(d.addBox({48,-64,0}, {256,64,double(height)}, "STEP"));
        const auto scene = BrushScene::build(d);
        WalkerState player;
        QVector3D pos{0,0,36.03125f}, vel;
        for (int i = 0; i < 65; ++i)
            movePlayer({scene}, player, pos, vel, {1,0,0}, false, .01f);
        if (height == 18) {
            EXPECT_GT(pos.x(), 100);
            EXPECT_NEAR(pos.z(), 54, .04);
        } else {
            EXPECT_NEAR(pos.x(), 32 - .03125, .001);
            EXPECT_NEAR(pos.z(), 36, .04);
        }
    }
}
TEST(WalkEntities, EarlyDuckReleaseRaisesOriginOnlyWhenThereIsHeadroom) {
    for (bool ceiling : {false, true}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(d.addBox({-128,-64,-32}, {128,64,0}, "FLOOR"));
        if (ceiling) ASSERT_TRUE(d.addBox({-64,-64,80}, {64,64,96}, "CEILING"));
        WalkEntities walk(d, BrushScene::build(d));
        QVector3D pos{0,0,36.03125f}, vel;
        walk.advance(pos, vel, {}, false, .01f, false, 250, 10, true);
        walk.advance(pos, vel, {}, false, .01f);
        EXPECT_EQ(walk.walker().grounded, ceiling);
        EXPECT_NEAR(pos.z(), ceiling ? 36.03125f : 53.99125f, .001f);
        EXPECT_FALSE(walk.walker().hull.crouched);
    }
}
TEST(WalkEntities, AirborneHullStopsAtThinWallAndSlidesAlongIt) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({4,-100,-64}, {5,100,160}, "WALL"));
    const auto scene = BrushScene::build(d);
    WalkerState player;
    QVector3D pos{-17,0,64}, vel{2000,150,0};
    movePlayer({scene}, player, pos, vel, {}, false, .01f);
    EXPECT_NEAR(pos.x(), 4 - 16 - .03125f, .001f);
    EXPECT_NEAR(pos.y(), 1.5f, .001f);
    EXPECT_FLOAT_EQ(vel.x(), 0);
    EXPECT_FLOAT_EQ(vel.y(), 150);
    EXPECT_FALSE(scene.blocksCamera(pos));
}
TEST(WalkEntities, FullStepAcrossThinWallsMatchesNearestIndividualContact) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int x : {80, -66, 41, -39})
        ASSERT_TRUE(draft.addBox({float(x),-32,-64}, {float(x+1),32,160}, "WALL"));
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 4);
    for (float direction : {-1.f, 1.f}) {
        // 100 units in one tick. Test every box analytically, including both behind the start.
        float distance = 100;
        for (const auto& box : scene.brushes) {
            const float entry = (direction > 0 ? box.low.x() : -box.high.x()) - 16;
            if (entry >= 0) distance = std::min(distance, entry);
        }
        WalkerState player;
        QVector3D pos{0,0,64}, velocity{direction * 2000,100,0};
        movePlayer({scene}, player, pos, velocity, {}, false, .05f);
        EXPECT_NEAR(pos.x(), direction * (distance - 1.f/32), .001f);
        EXPECT_NEAR(pos.y(), 5.f, .001f);
        EXPECT_FLOAT_EQ(velocity.x(), 0.f);
    }
}

TEST(WalkEntities, LargeSessionMatchesLinearSweepsAcrossThinWallsAndStanceChanges) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-256,-256,-16},{256,256,0},"FLOOR"));
    for (int x : {80,-66,41,-39})
        ASSERT_TRUE(draft.addBox({float(x),-32,0},{float(x+1),32,160},"WALL"));
    // Bounds alone have no playable faces and get filtered as helpers.
    ASSERT_TRUE(draft.addBox({-512,512,0},{-511,544,128},"WALL"));
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),6);
    const auto firstFar = scene.brushes.constLast();
    ASSERT_TRUE(firstFar.axisAlignedBox);
    for (int i=1; i<1024; ++i) {
        auto far = firstFar;
        far.index += i;
        const QVector3D offset{float(i),0,0};
        far.low += offset;
        far.high += offset;
        for (auto& face : far.faces) {
            face.distance += QVector3D::dotProduct(face.inward,offset);
            for (auto& vertex : face.vertices) vertex += offset;
        }
        scene.brushes.append(std::move(far));
    }
    for (float sign : {-1.f,1.f}) {
        WalkEntities world(draft,scene);
        ASSERT_EQ(world.scene().brushes.size(),scene.brushes.size());
        for (float x : {-66.f,-15.f,0.f,25.f,25.01f,80.f,511.f})
            for (float y : {0.f,512.f})
                for (float z : {35.f,36.f,120.f}) {
                    const QVector3D p{x,y,z};
                    EXPECT_EQ(world.blocksSpawn(p),scene.blocksCamera(p));
                }
        EXPECT_FLOAT_EQ(world.initialFallLimit(37),-4112);
        EXPECT_FLOAT_EQ(world.initialFallLimit(-1024),-5120);
        WalkerState state;
        QVector3D pos{0,0,64}, velocity{2000*sign,100,0};
        auto expected = pos, speed = velocity;
        for (int tick=0; tick<180; ++tick) {
            SCOPED_TRACE(tick);
            const QVector3D wish{(tick/30)%2 ? sign : -sign,0,0};
            const bool jump = tick==100, duck = tick>=32 && tick<90;
            const float dt = tick ? .01f : .05f;
            movePlayer({scene}, state,expected,speed,wish,jump,dt,false,250,10,duck);
            world.advance(pos,velocity,wish,jump,dt,false,250,10,duck);
            EXPECT_EQ(pos,expected);
            EXPECT_EQ(velocity,speed);
            EXPECT_EQ(world.walker().grounded,state.grounded);
            EXPECT_EQ(world.walker().hull.crouched,state.hull.crouched);
            if (!tick) EXPECT_NEAR(pos.x(),sign*((sign>0 ? 25 : 22)-1.f/32),.001f);
        }
    }
}

TEST(WalkEntities, RotatedDoorBlocksWalkerBeyondItsOriginalCollisionGroup) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    int door = -1, button = -1;
    ASSERT_NO_FATAL_FAILURE(room(draft,"func_button",door,button,true));
    ASSERT_TRUE(draft.apply(draft.revision(),{{PairAction::Append,door,0,"speed","90"}}));
    auto scene = BrushScene::build(draft);
    // End the world on a group boundary. No world or button bounds cover
    // the far end of the rotated door in the following group.
    for (int i=1; i<128; ++i) {
        SceneBrush far{0,i};
        far.low = {float(-1024-i),512,0};
        far.high = far.low+QVector3D(1,32,128);
        scene.brushes.append(far);
    }
    WalkEntities world(draft,scene);
    QVector3D eye{-50,0,36.02f}, velocity;
    ASSERT_TRUE(world.use(eye));
    for (int i=0; i<20; ++i) world.advance(eye,velocity,{},false,.05f);
    ASSERT_TRUE(world.scene().blocksCamera({65,40,36}));
    eye = {65,0,55};
    velocity = {0,1600,0};
    world.advance(eye,velocity,{},false,.05f);
    EXPECT_NEAR(eye.y(),20.f-1.f/32,.001f);
    EXPECT_EQ(velocity.y(),0);
}

TEST(WalkEntities, DistantBrushesPreserveTheLocalWalkingRoute) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-256,-256,-16}, {256,256,0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({64,-256,0}, {65,256,128}, "WALL"));
    const auto local = BrushScene::build(draft);
    auto large = local;
    for (int i = 0; i < 4096; ++i) {
        auto box = local.brushes.last();
        const QVector3D offset{float(1024 + (i % 64) * 64), float((i / 64) * 64), 0};
        box.low += offset;
        box.high += offset;
        for (auto& face : box.faces) {
            face.distance += QVector3D::dotProduct(face.inward, offset);
            for (auto& vertex : face.vertices) vertex += offset;
        }
        large.brushes.append(std::move(box));
    }
    auto run = [&](const BrushScene& scene) {
        WalkerState walker;
        QVector3D pos{0,0,36.03125f}, velocity;
        QList<QVector3D> positions;
        for (int tick = 0; tick < 1200; ++tick) {
            const bool forward = (tick / 32) % 2 == 0;
            movePlayer({scene}, walker, pos, velocity, {forward ? 1.f : -1.f,0,0},
                                tick % 96 == 0, .01f);
            positions.append(pos);
        }
        return positions;
    };
    const auto expected = run(local);
    QElapsedTimer clock;
    clock.start();
    const auto actual = run(large);
    RecordProperty("movement_ms", std::to_string(clock.nsecsElapsed() / 1.e6));
    EXPECT_EQ(actual, expected);
}
TEST(WalkEntities, CrouchFitsUnderCeilingAndStandsAfterClearingIt) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-160, -64, -16}, {240, 64, 0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({0, -64, 40}, {64, 64, 80}, "CEILING"));
    WalkEntities walk(draft, BrushScene::build(draft));
    QVector3D eye{-40, 0, 36.015f}, velocity;
    auto step = [&](bool crouch, bool move) {
        walk.advance(eye, velocity, {move ? 1.f : 0.f, 0, 0}, false, .01f, false, 240, 10, crouch);
    };
    for (int i = 0; i < 30; ++i) step(false, true);
    ASSERT_LE(eye.x(), -16);
    for (int i = 0; i < 40; ++i) step(true, false);
    EXPECT_FALSE(walk.walker().hull.crouched);
    step(true, false);
    EXPECT_NEAR(eye.z(), 18.015f, .001f);
    for (int i = 0; i < 50; ++i) step(true, true);
    ASSERT_GT(eye.x(), 0);
    EXPECT_NEAR(velocity.x(), 240 * .333f, .001f);
    step(false, false);
    EXPECT_NEAR(eye.z(), 18.015f, .001f);
    for (int i = 0; i < 105; ++i) step(false, true);
    EXPECT_GT(eye.x(), 76);
    EXPECT_NEAR(eye.z(), 36.015f, .001f);
    EXPECT_FLOAT_EQ(velocity.x(), 240);
}
TEST(WalkEntities, CrouchingDuringJumpTucksFeetWithoutAddingMomentum) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-256, -64, -16}, {256, 64, 0}, "FLOOR"));
    const auto scene = BrushScene::build(draft);
    WalkEntities standing(draft, scene), ducking(draft, scene);
    QVector3D a{0, 0, 36.015f}, b = a, va, vb;
    for (int tick = 0; tick < 15; ++tick) {
        standing.advance(a, va, {1, 0, 0}, tick == 2, .01f);
        ducking.advance(b, vb, {1, 0, 0}, tick == 2, .01f, false, 250, 10, tick >= 4 && tick < 12);
        EXPECT_EQ(va, vb);
        EXPECT_FLOAT_EQ(a.x(), b.x());
        EXPECT_EQ(ducking.walker().hull.crouched, tick >= 4 && tick < 12);
        EXPECT_NEAR(a.z(), b.z(), .001f);
        if (ducking.walker().hull.crouched)
            EXPECT_NEAR((b.z() - ducking.walker().hull.halfHeight()) -
                        (a.z() - standing.walker().hull.halfHeight()), 18, .001f);
    }
}
TEST(WalkEntities, CrouchedWalkerPassesUnderRaisedTriggerUntilStanding) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, button = -1;
    ASSERT_NO_FATAL_FAILURE(room(draft, "func_button", door, button));
    ASSERT_TRUE(draft.addBox({-80, -8, 40}, {-64, 8, 52}, "AAATRIGGER"));
    const auto trigger = gams::fixtures::bindBrush(draft, 0, 1, "trigger_once");
    ASSERT_TRUE(trigger);
    ASSERT_TRUE((DoorConnection{trigger.value().first, door}.apply(draft, draft.revision())));
    WalkEntities walk(draft, BrushScene::build(draft));
    EXPECT_FALSE(walk.canCacheWorld());
    QVector3D eye{-120, 0, 36.015f}, velocity;
    for (int i = 0; i < 41; ++i)
        walk.advance(eye, velocity, {}, false, .01f, false, 240, 10, true);
    for (int i = 0; i < 65; ++i)
        walk.advance(eye, velocity, {1, 0, 0}, false, .01f, false, 240, 10, true);
    EXPECT_GT(eye.x(), -80);
    EXPECT_LT(eye.x(), -64);
    EXPECT_TRUE(walk.scene().blocksCamera({0, 0, 36}));
    // Stay directly below the trigger long enough for an accidental activation to open the door.
    for (int i = 0; i < 100; ++i)
        walk.advance(eye, velocity, {}, false, .01f, false, 240, 10, true);
    EXPECT_TRUE(walk.scene().blocksCamera({0, 0, 36}));
    for (int i = 0; i < 100; ++i)
        walk.advance(eye, velocity, {}, false, .01f);
    EXPECT_FALSE(walk.scene().blocksCamera({0, 0, 36}));
}
TEST(WalkEntities, JumpReadingsMeasureFromTakeoffToFirstGroundContact) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-512, -512, -16}, {512, 512, 0}, "FLOOR"));
    WalkEntities walk(draft, BrushScene::build(draft));
    QVector3D eye{40, -75, 64}, velocity;
    auto tick = [&](QVector3D input, bool jump = false) {
        walk.advance(eye, velocity, input, jump, .01f);
    };
    tick({}, true); // Spawned above the floor.
    for (int i = 0; i < 100; ++i) tick({});
    EXPECT_FALSE(walk.lastJump());
    for (int i = 0; i < 20; ++i) tick({1, 0, 0});
    const QPointF start = eye.toPointF();
    tick({0, 1, 0}, true);
    ASSERT_TRUE(walk.lastJump());
    EXPECT_FLOAT_EQ(walk.lastJump()->takeoffSpeed, 250);
    EXPECT_GT(velocity.lengthSquared() - velocity.z() * velocity.z(), 250.f * 250.f);
    EXPECT_EQ(walk.lastJump()->origin, start);
    EXPECT_FALSE(walk.lastJump()->landed);
    EXPECT_NEAR(walk.lastJump()->distance, std::hypot(2.5, .25), .0001);
    // Reverse sideways in midair. Repeated jump input cannot replace the takeoff reading.
    for (int i = 0; i < 20; ++i) {
        tick({0, -1, 0}, true);
        const auto offset = eye.toPointF() - start;
        EXPECT_NEAR(walk.lastJump()->distance, std::hypot(offset.x(), offset.y()), .0001);
        EXPECT_FLOAT_EQ(walk.lastJump()->takeoffSpeed, 250);
    }
    for (int i = 0; i < 100 && !walk.lastJump()->landed; ++i) tick({});
    ASSERT_TRUE(walk.lastJump()->landed);
    const auto distance = walk.lastJump()->distance;
    EXPECT_GT(distance, 100);
    for (int i = 0; i < 10; ++i) tick({1, 0, 0});
    EXPECT_DOUBLE_EQ(walk.lastJump()->distance, distance);
    for (int i = 0; i < 100; ++i) tick({});
    tick({}, true);
    EXPECT_FALSE(walk.lastJump()->landed);
    EXPECT_FLOAT_EQ(walk.lastJump()->takeoffSpeed, 0);
    EXPECT_DOUBLE_EQ(walk.lastJump()->distance, 0);
}
TEST(WalkEntities, JumpDistanceFreezesOnTheGroundProbeBeforeFurtherGroundMovement) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-256, -64, -16}, {256, 64, 0}, "FLOOR"));
    WalkEntities walk(draft, BrushScene::build(draft));
    QVector3D eye{0, 0, 36.015f}, velocity;
    for (int i = 0; i < 20; ++i) walk.advance(eye, velocity, {1, 0, 0}, false, .01f);
    const float startX = eye.x();
    for (int tick = 1; tick <= 73; ++tick)
        walk.advance(eye, velocity, {1, 0, 0}, tick == 1, .01f);
    ASSERT_TRUE(walk.lastJump());
    ASSERT_TRUE(walk.lastJump()->landed);
    // At 100 Hz the 2-unit ground probe catches this flat jump on tick 67.
    EXPECT_NEAR(walk.lastJump()->distance, 67 * 2.5, .001);
    EXPECT_GT(eye.x() - startX, walk.lastJump()->distance);
}
TEST(WalkEntities, AirAccelerationChangesJumpSteeringAndPreservesTakeoffMomentum) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-512, -512, -16}, {512, 512, 0}, "FLOOR"));
    const auto scene = BrushScene::build(draft);
    for (int aa : {10, 100}) {
        SCOPED_TRACE(aa);
        WalkEntities walk(draft, scene);
        QVector3D eye{0, 0, 36.015f}, velocity;
        auto step = [&](QVector3D direction, bool jump = false) {
            walk.advance(eye, velocity, direction, jump, .01f, false, 250, aa);
        };
        for (int i = 0; i < 20; ++i) step({1, 0, 0});
        EXPECT_FLOAT_EQ(velocity.x(), 250);
        step({0, 1, 0}, true);
        EXPECT_FLOAT_EQ(velocity.x(), 250);
        EXPECT_FLOAT_EQ(velocity.y(), aa == 10 ? 25 : 30);
        EXPECT_NEAR(eye.y(), aa == 10 ? .25f : .30f, .0001f);
        EXPECT_NEAR(velocity.z(), 260.328157f, .0001f);
        step({0, 1, 0});
        EXPECT_FLOAT_EQ(velocity.y(), 30);
        step({});
        EXPECT_FLOAT_EQ(velocity.x(), 250);
        EXPECT_FLOAT_EQ(velocity.y(), 30);
        step({-1, 0, 0});
        EXPECT_FLOAT_EQ(velocity.x(), aa == 10 ? 225 : 0);
        for (int i = 0; i < 100; ++i) step({});
        EXPECT_NEAR(eye.z(), 36, .1f);
        EXPECT_TRUE(velocity.isNull());
    }
}
TEST(WalkEntities, ButtonTogglesNamedFlickerAndRestartRestoresInitiallyDark) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-96, -96, -16}, {96, 96, 0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({32, 0, 32}, {40, 12, 48}, "BUTTON"));
    auto button = gams::fixtures::bindBrush(draft, 0, 1, "func_button");
    ASSERT_TRUE(button);
    ASSERT_TRUE(
        draft.apply(draft.revision(), {{PairAction::Append, button.value().first, 0, "target", "lamp"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light"},
                                                     {"origin", "0 0 64"},
                                                     {"_light", "255 0 0 255"},
                                                     {"targetname", "lamp"},
                                                     {"spawnflags", "1"},
                                                     {"pattern", "ma"}}));
    const auto scene = BrushScene::build(draft);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.begin(), floor.faces.end(),
                                  [](const BrushSurface& f) { return f.inward.z() < -.99f; });
    ASSERT_NE(top, floor.faces.end());
    const int index = int(top - floor.faces.begin());
    WalkEntities walk(draft, scene);
    auto sample = [&] { return walk.lighting().surface(floor, index, 2)->sample(0, 0); };
    const auto dark = sample();
    QVector3D eye{0, 0, 36};
    ASSERT_TRUE(walk.use(eye));
    EXPECT_GT(sample().x(), dark.x() + .4f);
    EXPECT_FLOAT_EQ(sample().y(), dark.y());
    QVector3D velocity;
    for (int i = 0; i < 3; ++i)
        walk.advance(eye, velocity, {}, false, .04f);
    EXPECT_EQ(sample(), dark);
    for (int i = 0; i < 3; ++i)
        walk.advance(eye, velocity, {}, false, .04f);
    EXPECT_GT(sample().x(), dark.x() + .4f);
    ASSERT_TRUE(walk.use(eye));
    EXPECT_EQ(sample(), dark);
    walk = WalkEntities(draft, scene);
    EXPECT_EQ(sample(), dark);
}

TEST(WalkEntities, RelayAtriumServiceButtonRunsTimedLampAndGateSequence) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const QDir output(qEnvironmentVariable("GAMS_ENTITY_SCRIPT_QA_DIR", temporary.path()));
    ASSERT_EQ(QProcess::execute(QStringLiteral(GAMS_PYTHON_EXECUTABLE), {"-I",
        QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/ai/relay_atrium.py"),
        output.absolutePath(), "--entity-script"}), 0);
    const auto path = output.filePath("relay_atrium_scripted.map");
    const auto document = MapDocument::read(path);
    ASSERT_TRUE(document);
    MapDraft draft(document.value(), path);
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.omitted, 0);
    ASSERT_EQ(scene.brushes.size(), 93);
    ASSERT_EQ(draft.document().entities().size(), 18);
    const auto button = std::find_if(scene.brushes.cbegin(), scene.brushes.cend(), [&](const auto& b) {
        return draft.firstValue(b.entity, "classname") == "func_button";
    });
    ASSERT_NE(button, scene.brushes.cend());
    const auto outside = std::find_if(button->faces.cbegin(), button->faces.cend(), [](const auto& f) {
        return f.inward.x() < -.99f;
    });
    ASSERT_NE(outside, button->faces.cend());
    const int face = int(outside - button->faces.cbegin());

    WalkEntities walk(draft, scene);
    const auto& solids = walk.scene().brushes;
    const auto gate = std::find_if(solids.cbegin(), solids.cend(), [&](const auto& b) {
        return draft.firstValue(b.entity, "targetname") == "service_gate";
    });
    ASSERT_NE(gate, solids.cend());
    const int gateIndex = int(gate - solids.cbegin());
    auto gateHeight = [&] { return walk.scene().brushes.at(gateIndex).low.z(); };
    ASSERT_TRUE(walk.lighting().surface(*button, face, 0));
    auto buttonColor = [&] { return walk.lighting().surface(*button, face, 0)->sample(-632, 56); };
    const auto unlit = buttonColor();
    const QVector3D doorway{256, -512, 36};
    QVector3D player{308, -632, 36}, velocity;
    auto advanceTicks = [&](int ticks) {
        for (int tick = 0; tick < ticks; ++tick)
            walk.advance(player, velocity, {}, false, 1.f / 32);
    };
    EXPECT_FALSE(walk.use({0, 0, 36})); // Out of reach at spawn.
    advanceTicks(96);
    EXPECT_EQ(buttonColor(), unlit);
    EXPECT_FLOAT_EQ(gateHeight(), 0);
    for (int cycle = 0; cycle < 2; ++cycle) {
        SCOPED_TRACE(cycle);
        ASSERT_TRUE(walk.scene().blocksCamera(doorway));
        ASSERT_TRUE(walk.use(player));
        const auto lit = buttonColor();
        EXPECT_GT(lit.y(), unlit.y() + .1f);
        EXPECT_FLOAT_EQ(lit.x(), unlit.x());
        EXPECT_FLOAT_EQ(lit.z(), unlit.z());
        advanceTicks(32);
        EXPECT_FLOAT_EQ(gateHeight(), 0);
        EXPECT_EQ(buttonColor(), lit);
        advanceTicks(16);
        EXPECT_FLOAT_EQ(gateHeight(), 48);
        RecordProperty("gateZAt1500ms", qRound(gateHeight()));
        advanceTicks(15);
        EXPECT_EQ(buttonColor(), lit);
        advanceTicks(1);
        EXPECT_EQ(buttonColor(), unlit);
        EXPECT_FLOAT_EQ(gateHeight(), 96);
        RecordProperty("gateZAt2000ms", qRound(gateHeight()));
        EXPECT_FALSE(walk.scene().blocksCamera(doorway));
        advanceTicks(16);
        EXPECT_FLOAT_EQ(gateHeight(), 136);
        advanceTicks(160);
        EXPECT_FLOAT_EQ(gateHeight(), 0);
        EXPECT_TRUE(walk.scene().blocksCamera(doorway));
    }
    EXPECT_EQ(draft.revision(), 0u);
    const auto reopened = MapDocument::read(path);
    ASSERT_TRUE(reopened);
    EXPECT_EQ(reopened.value().sha256(), document.value().sha256());
}

TEST(WalkEntities, WalkCoverageLargeCapsOnlyQueryTheirCompleteBounds) {
    WalkCoverage mask({401,257},100,40000);
    QList<WalkViewVertex> cap;
    for (int i=0;i<126;++i) {
        const float angle = qDegreesToRadians(i*360.f/126);
        cap.append(WalkViewVertex{{40*std::cos(angle),40*std::sin(angle),200}});
    }
    const auto bounds = mask.add(cap,nullptr,false,0);
    ASSERT_FALSE(bounds.rejected);
    QList<WalkViewVertex> behind{{{-4,-4,300}},{{4,-4,300}},{{4,4,300}},{{-4,4,300}}};
    EXPECT_FALSE(mask.add(behind,nullptr,false,0).rejected);
    QList<WalkViewVertex> wall{{{-25,-25,100}},{{25,-25,100}},{{25,25,100}},{{-25,25,100}}};
    mask.add(wall,nullptr,false,0);
    EXPECT_TRUE(mask.hiddenFace(bounds,cap));
    EXPECT_TRUE(mask.add(cap,nullptr,false,0).rejected);
    cap.last().view.setX(60);
    EXPECT_FALSE(mask.add(cap,nullptr,false,0).rejected);
}

TEST(WalkEntities, WalkCoverageRejectsHiddenSlopesWithoutClosingExposedTips) {
    for (QSize size : {QSize(401,257),QSize(1921,1081)}) {
        WalkCoverage mask(size,100,40000);
        // A triangle's top right bounding-box corner is in the open.
        QList<WalkViewVertex> front{{{-64,-64,100}},{{64,-64,100}},{{-64,64,100}}};
        mask.add(front,nullptr,false,0);
        QList<WalkViewVertex> rear{{{-96,-96,200}},{{64,-96,200}},{{-96,64,200}}};
        EXPECT_TRUE(mask.add(rear,nullptr,false,0).rejected);
        rear.last().view.setY(112);
        EXPECT_FALSE(mask.add(rear,nullptr,false,0).rejected);
    }
}

TEST(WalkEntities, WalkCoverageKeepsDepthTiesAndThinOpeningsInBothOrientations) {
    for (QSize size : {QSize(401,257),QSize(257,401),QSize(1921,1081)}) {
        auto rect = [](float left,float right,float z,float halfHeight=40.f) {
            const float k = z/100;
            return QList<WalkViewVertex>{{{left*k,-halfHeight*k,z}},{{right*k,-halfHeight*k,z}},
                                         {{right*k,halfHeight*k,z}},{{left*k,halfHeight*k,z}}};
        };
        // Leave just the center pixel column uncovered.
        WalkCoverage gap(size,100,6000);
        gap.add(rect(-64,-.5f,100),nullptr,false,0);
        gap.add(rect(.5f,64,100),nullptr,false,0);
        EXPECT_FALSE(gap.add(rect(-20,20,200,24),nullptr,false,0).rejected);
        WalkCoverage solid(size,100,6000);
        solid.add(rect(-64,64,100),nullptr,false,0);
        // Touching the occluder's silhouette must remain conservative.
        EXPECT_FALSE(solid.add(rect(-24,24,200),nullptr,false,0).rejected);
        EXPECT_FALSE(solid.add(rect(-24,24,100.1f,24),nullptr,false,0).rejected);
        EXPECT_TRUE(solid.add(rect(-24,24,200,24),nullptr,false,0).rejected);
        EXPECT_FALSE(solid.add(rect(-24,24,90,24),nullptr,false,0).rejected);
        EXPECT_TRUE(solid.hiddenBrush({0,0,200},{10,10,10},{1,0,0},{0,1,0},{0,0,1}));
        EXPECT_FALSE(solid.hiddenBrush({0,100,200},{10,10,10},{1,0,0},{0,1,0},{0,0,1}));
    }
}

TEST(WalkEntities, WalkCoverageUsesLocalDepthAlongAnAngledWall) {
    for (QSize size : {QSize(401,257),QSize(1921,1081)}) {
        for (float side : {-1.f,1.f}) {
            WalkCoverage mask(size,100,40000);
            // The projected ends are at -60 and +60. Reciprocal depth
            // varies linearly, so the wall crosses the center at 160.
            QList<WalkViewVertex> wall{{{-60*side,-80,100}},{{240*side,-80,400}},
                                       {{240*side,80,400}},{{-60*side,80,100}}};
            mask.add(wall,nullptr,false,0);
            auto hidden = [&](float x,float z) {
                const float s = z/100;
                QList<WalkViewVertex> patch{{{(x-6)*s*side,-6*s,z}},{{(x+6)*s*side,-6*s,z}},
                                            {{(x+6)*s*side,6*s,z}},{{(x-6)*s*side,6*s,z}}};
                WalkCoverage probe = mask;
                return probe.add(patch,nullptr,false,0).rejected;
            };
            EXPECT_TRUE(hidden(0,200));
            EXPECT_FALSE(hidden(0,160));
            EXPECT_FALSE(hidden(40,200));
            EXPECT_TRUE(hidden(40,320));
        }
    }
}

TEST(WalkEntities, WalkCoverageSlicesCoverOddSizesWithoutFillingBorderPixels) {
    // An odd-sized mask has a remainder both across tasks and within SIMD spans.
    const QSize size(101,83);
    for (int width=7; width<=17; ++width) {
        WalkCoverage wall(size,100,40000), merged(size,100,40000);
        auto panel = [](float low,float high,float z) {
            const float k = z/100;
            return QList<WalkViewVertex>{{{-48.5f*k,low*k,z}},{{48.5f*k,low*k,z}},
                                         {{48.5f*k,high*k,z}},{{-48.5f*k,high*k,z}}};
        };
        wall.add(panel(-.5f,width-.5f,100),nullptr,false,0);
        for (int part=5; part>=0; --part) merged.merge(wall,part,6);
        auto hidden = [&](float low,float high) {
            auto copy = merged;
            return copy.add(panel(low,high,200),nullptr,false,0).rejected;
        };
        EXPECT_TRUE(hidden(0,width-1));
        EXPECT_FALSE(hidden(-1,width-1));
        EXPECT_FALSE(hidden(0,width));
    }
}

TEST(WalkEntities, WalkCoverageRechecksAnOpeningAfterMergingAnotherMask) {
    const QSize size(401,257);
    WalkCoverage rear(size,100,12000), front(size,100,12000);
    auto wall = [](float low,float high,float z) {
        const float k = z/100;
        return QList<WalkViewVertex>{{{-40*k,low*k,z}},{{40*k,low*k,z}},
                                     {{40*k,high*k,z}},{{-40*k,high*k,z}}};
    };
    // Five covered cells at the start of each 8-cell vector, then a gap.
    rear.add(wall(15.5f,30,100),nullptr,false,0);
    auto face = wall(-20,20,200);
    for (auto& p : face) p.view.setX(p.view.x()*.5f);
    const auto box = rear.add(face,nullptr,false,0);
    ASSERT_FALSE(box.rejected);
    ASSERT_GE(box.openCell,0);
    EXPECT_EQ(box.openCell%size.height(),box.left+5);
    EXPECT_FALSE(rear.hiddenFace(box,face));
    front.add(wall(0,16,100),nullptr,false,0);
    rear.merge(front);
    EXPECT_FALSE(rear.hiddenFace(box,face));
    front.add(wall(-30,1,100),nullptr,false,0);
    rear.merge(front);
    EXPECT_TRUE(rear.hiddenFace(box,face));
}

TEST(WalkEntities, WalkAmbientShortcutMatchesFullTilesAcrossLightCutoff) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int x : {64,12750,12800,14000})
        ASSERT_TRUE(draft.addBox({double(x),-40,-24},{x+24.,40,24},"WALL"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"},{"origin","0 0 0"}}));
    const auto scene = BrushScene::build(draft);
    WalkLighting fast(draft,scene,{},WalkLighting::Shadows::DirectLight);
    WalkLighting full(draft,scene,{},WalkLighting::Shadows::DirectLight);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (const auto& brush : scene.brushes)
        for (int i=0;i<brush.faces.size();++i)
            if (std::abs(brush.faces[i].inward.x())>.99f) requests.push_back({&brush,i,0,{}});
    ASSERT_EQ(requests.size(),8u);
    fast.sampleSurfaces(requests,true);
    int bypassed = 0, lit = 0;
    for (const auto& r : requests) {
        const auto* reference = full.surface(*r.brush,r.faceIndex,r.axis);
        ASSERT_TRUE(reference);
        EXPECT_EQ(r.result.colors,reference->colors);
        EXPECT_EQ(r.result.ambientOnly,reference->ambientOnly);
        lit += !reference->ambientOnly;
        if (!fast.cachedLightmap(*r.brush,r.faceIndex)) {
            EXPECT_TRUE(reference->ambientOnly);
            ++bypassed;
        }
    }
    EXPECT_GE(lit,2);
    EXPECT_GE(bypassed,5);
}

TEST(WalkEntities, WalkShadowedFacesDoNotEvictAnIlluminatedTileDuringTurns) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({128,-640,-640},{144,640,640},"FRONT"));
    ASSERT_TRUE(d.addBox({512,-600,-600},{528,600,600},"BACK"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 0"}}));
    const auto scene = BrushScene::build(d);
    const auto& front = scene.brushes.first();
    const auto& back = scene.brushes.last();
    int index = 0;
    while (index<front.faces.size() && front.faces[index].inward.x()<.99f) ++index;
    ASSERT_LT(index,front.faces.size());
    ASSERT_GT(back.faces[index].inward.x(),.99f);
    WalkLighting lights(d,scene,{});
    const auto* lit = lights.surface(front,index,0);
    ASSERT_TRUE(lit && !lit->ambientOnly);
    const auto samples = lit->colors;
    // The same fully shadowed grid under distinct brush keys would cost
    // over 32 MiB as full tiles. Keep the actual occluders fixed.
    std::vector<SceneBrush> copies(1280,back);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (auto& brush : copies) {
        brush.index = 1 + int(requests.size());
        requests.push_back({&brush,index,0,{}});
    }
    for (int pass=0; pass<2; ++pass) {
        lights.sampleSurfaces(requests,true);
        for (const auto& r : requests) {
            ASSERT_TRUE(r.result.ambientOnly);
            ASSERT_EQ(r.result.colors.size(),48*48);
        }
        const auto* again = lights.cachedLightmap(front,index);
        ASSERT_TRUE(again);
        EXPECT_TRUE(samples.isSharedWith(again->colors));
    }
}

TEST(WalkEntities, WalkAmbientReuseChecksGeometryAndPreservesSwitchedOffLightLayers) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({128,-48,-48},{144,48,48},"SCREEN"));
    ASSERT_TRUE(d.addBox({256,-16,-16},{272,16,16},"BACK"));
    ASSERT_TRUE(d.addBox({256,160,-16},{272,192,16},"SIDE"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 0"},
                                             {"targetname","lamp"},{"spawnflags","1"}}));
    const auto scene = BrushScene::build(d);
    const auto& back = scene.brushes[1];
    int index = 0;
    while (index<back.faces.size() && back.faces[index].inward.x()<.99f) ++index;
    ASSERT_LT(index,back.faces.size());
    auto side = scene.brushes[2];
    side.index = back.index;
    WalkLighting lights(d,scene,{});
    WalkLighting::SurfaceRequest request{&back,index,0,{}};
    auto compare = [&](const SceneBrush& brush, bool enabled, bool dark) {
        request.brush = &brush;
        lights.sampleSurfaces({&request,1},true);
        WalkLighting reference(d,scene,{});
        if (enabled) ASSERT_TRUE(reference.toggle("lamp"));
        const auto* full = reference.surface(brush,index,0);
        ASSERT_TRUE(full);
        EXPECT_EQ(request.result.colors,full->colors);
        EXPECT_EQ(request.result.u0,full->u0);
        EXPECT_EQ(request.result.ambientOnly,dark);
    };
    compare(back,false,true);
    EXPECT_FALSE(lights.cachedLightmap(back,index));
    compare(side,false,true);
    EXPECT_TRUE(lights.cachedLightmap(side,index));
    ASSERT_TRUE(lights.toggle("lamp"));
    compare(side,true,false);
    compare(back,true,true);
    compare(side,true,false);
}

TEST(WalkEntities, WalkBatchSharesUnlitSamplesWithoutChangingLitFaces) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int x : {0,96,192})
        ASSERT_TRUE(draft.addBox({double(x),-24,-16},{x+48.,24,0},"BRICK"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"},{"origin","24 0 -80"}}));
    const auto scene = BrushScene::build(draft);
    WalkLighting batch(draft,scene,{},WalkLighting::Shadows::DirectLight);
    WalkLighting single(draft,scene,{},WalkLighting::Shadows::DirectLight);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (const auto& brush : scene.brushes) {
        for (int i=0; i<brush.faces.size(); ++i) {
            const float z = brush.faces[i].inward.z();
            if (z<-.99f || (z>.99f && brush.index==1)) requests.push_back({&brush,i,2,{}});
        }
    }
    ASSERT_EQ(requests.size(),4);
    batch.sampleSurfaces(requests);
    for (const auto& r : requests) {
        const auto* reference = single.surface(*r.brush,r.faceIndex,2);
        ASSERT_TRUE(reference);
        EXPECT_EQ(r.result.colors,reference->colors);
    }
    const auto& first = requests.front().result;
    ASSERT_TRUE(first.ambientOnly);
    EXPECT_TRUE(first.colors.isSharedWith(requests.back().result.colors));
    EXPECT_EQ(std::count_if(requests.begin(),requests.end(),
        [](const auto& r) { return !r.result.ambientOnly; }),1);
}

TEST(WalkEntities, VulkanLateSlopedOccluderSkipsOnlyFullyCoveredFaces) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({200,-112,-96},{204,96,96},"BACK"));
    ASSERT_TRUE(d.addBox({100,-64,-64},{104,64,64},"FRONT"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","32 0 16"}}));
    auto scene = BrushScene::build(d);
    // Keep just the two facing triangles. Their boxes overlap open sky.
    for (auto& b : scene.brushes)
        b.faces.removeIf([](const auto& f) { return f.inward.x()<.99f; });
    auto& back = scene.brushes.first();
    ASSERT_EQ(back.faces.size(),1);
    ASSERT_EQ(scene.brushes.last().faces.size(),1);
    scene.brushes.last().faces[0].vertices = {{100,64,-64},{100,-64,-64},{100,64,64}};
    WalkGpu gpu;
    EditorCamera camera{{0,0,0},0,0};
    for (bool exposed : {false,true,false}) {
        back.faces[0].vertices = {{200,96,-96},{200,-64,-96},{200,96,64}};
        if (exposed) back.faces[0].vertices.last().setY(32);
        WalkLighting lights(d,scene,{},WalkLighting::Shadows::DirectLight);
        camera.lighting = &lights;
        camera.spatialCulling = true;
        const auto image = renderMapGpu(gpu,scene,camera,{401,257},{},-1,-1,{},{},RenderStyle::Shaded,false);
        ASSERT_FALSE(image.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        EXPECT_EQ(gpu.stats().triangles,exposed ? 2 : 1);
        EXPECT_EQ(lights.cachedLightmap(back,0)!=nullptr,exposed);
        camera.spatialCulling = false;
        EXPECT_EQ(image,renderMapGpu(gpu,scene,camera,{401,257},{},-1,-1,{},{},RenderStyle::Shaded,false));
    }
}

TEST(WalkEntities, VulkanAngledWallSkipsOnlyLightmapsBehindItsNearerPart) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({200,-12,-12},{204,12,12},"BACK"));
    ASSERT_TRUE(d.addBox({200,-92,-12},{204,-68,12},"VISIBLE"));
    ASSERT_TRUE(d.addBox({100,-240,-80},{400,60,80},"WALL"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","32 0 16"}}));
    auto scene = BrushScene::build(d);
    for (auto& brush : scene.brushes) {
        brush.faces.removeIf([](const auto& face) { return face.inward.x()<.99f; });
        ASSERT_EQ(brush.faces.size(),1);
    }
    auto& wall = scene.brushes.last().faces.first();
    wall.vertices = {{100,60,-80},{400,-240,-80},{400,-240,80},{100,60,80}};
    wall.inward = QVector3D(1,1,0).normalized();
    wall.distance = QVector3D::dotProduct(wall.inward,wall.vertices.first());
    WalkGpu gpu;
    EditorCamera camera{{0,0,0},0,0};
    WalkLighting lights(d,scene,{},WalkLighting::Shadows::DirectLight);
    camera.lighting = &lights;
    auto render = [&](bool cull) {
        camera.spatialCulling = cull;
        return renderMapGpu(gpu,scene,camera,{401,257},{},-1,-1,{},{},RenderStyle::Shaded,false);
    };
    const auto image = render(true);
    ASSERT_FALSE(image.isNull());
    ASSERT_TRUE(gpu.isVulkan());
    EXPECT_EQ(gpu.stats().triangles,4);
    EXPECT_FALSE(lights.cachedLightmap(scene.brushes[0],0));
    EXPECT_TRUE(lights.cachedLightmap(scene.brushes[1],0));
    EXPECT_EQ(image,render(false));
}

TEST(WalkEntities, VulkanWalkFullLaneStillUsesLateOccluderAndKeepsTail) {
    if (QGuiApplication::platformName()!="windows" || QThread::idealThreadCount()<4) GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({160,-16,-16},{164,16,16},"BACK"));
    ASSERT_TRUE(d.addBox({64,-24,-24},{68,24,24},"FRONT"));
    ASSERT_TRUE(d.addBox({64,32,-4},{68,40,4},"TIP"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","32 0 16"}}));
    auto scene = BrushScene::build(d);
    const auto tip = scene.brushes.takeLast();
    const auto front = scene.brushes.takeLast();
    auto back = scene.brushes.takeLast();
    scene.brushes = {tip,front};
    WalkGpu gpu;
    EditorCamera camera{{0,0,0},0,0};
    auto draw = [&] {
        WalkLighting lights(d,scene,{},WalkLighting::Shadows::DirectLight);
        camera.lighting = &lights;
        return renderMapGpu(gpu,scene,camera,{160,96},{},-1,-1,{},{},RenderStyle::Shaded,false,ClipGroup);
    };
    const auto reference = draw();
    ASSERT_FALSE(reference.isNull());
    const auto triangles = gpu.stats().triangles;
    scene.brushes.clear();
    const auto it = std::find_if(back.faces.cbegin(),back.faces.cend(),
                                 [](const auto& face){ return face.inward.x()>.99f; });
    ASSERT_NE(it,back.faces.cend());
    const auto wall = *it;
    back.faces.fill(wall,100);
    for (int i=0;i<700;++i) {
        back.index = i+3;
        scene.brushes.append(back);
    }
    // The first lane fills mid-brush. A visible tip follows the full queue,
    // while only the last lane can prove that all the repeated walls are hidden.
    scene.brushes.append(tip);
    back.displayGroups = ClipGroup;
    while (scene.brushes.size()<11999) scene.brushes.append(back);
    scene.brushes.append(front);
    ASSERT_EQ(draw(),reference);
    EXPECT_EQ(gpu.stats().triangles,triangles);
    EXPECT_GE(gpu.walkBatch().workers.size(),2u);
}

TEST(WalkEntities, VulkanWalkMergesWorkerMasksAndPreservesDepthTies) {
    if (QGuiApplication::platformName()!="windows" || QThread::idealThreadCount()<4) GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({160,-16,-16},{164,16,16},"BACK"));
    ASSERT_TRUE(d.addBox({64,-24,-24},{68,24,24},"FRONT"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","32 0 16"}}));
    auto scene = BrushScene::build(d);
    const auto front = scene.brushes.takeLast();
    auto filler = front;
    filler.displayGroups = ClipGroup;
    // Place the rear wall and the occluder in different worker ranges.
    while (scene.brushes.size()<11999) {
        filler.index = int(scene.brushes.size())+1;
        scene.brushes.append(filler);
    }
    scene.brushes.append(front);
    WalkGpu gpu;
    EditorCamera camera{{0,0,0},0,0};
    camera.entityOpacity = true;
    QHash<QString,QImage> textures;
    for (auto key : {"BACK","FRONT"}) {
        auto& tile = textures[key];
        tile = QImage(8,8,QImage::Format_ARGB32);
        tile.fill(key==QStringLiteral("BACK") ? Qt::blue : Qt::red);
    }
    auto compare = [&](int triangles) {
        WalkLighting lights(d,scene,{},WalkLighting::Shadows::DirectLight);
        camera.lighting = &lights;
        auto render = [&](bool cull) {
            camera.spatialCulling = cull;
            return renderMapGpu(gpu,scene,camera,{401,257},textures,-1,-1,{},{},
                                RenderStyle::Shaded,false,ClipGroup);
        };
        const auto image = render(true);
        ASSERT_FALSE(image.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        ASSERT_GE(gpu.walkBatch().workers.size(),2u);
        EXPECT_EQ(gpu.stats().triangles,triangles);
        for (const auto& worker : gpu.walkBatch().workers) {
            EXPECT_TRUE(worker.faces.empty());
            EXPECT_TRUE(worker.vertices.empty());
            EXPECT_TRUE(worker.lightmaps.empty());
        }
        EXPECT_EQ(image,render(false));
    };
    compare(2);
    textures["FRONT"].setPixel(4,4,qRgba(0,0,0,0));
    compare(4);
    textures["FRONT"].fill(Qt::red);
    compare(2);
    scene.brushes.last().renderMode = 2;
    scene.brushes.last().renderAmount = 128;
    compare(2);
    auto tied = front;
    tied.index = 0;
    for (auto& face : tied.faces) face.texture = "BACK";
    scene.brushes.first() = tied;
    scene.brushes.last() = front;
    compare(4);
    scene.brushes.swapItemsAt(0,scene.brushes.size()-1);
    compare(4);
    gpu.discardDocument();
    EXPECT_TRUE(gpu.walkBatch().workers.empty());
}

TEST(WalkEntities, VulkanWalkRechecksPreviousOccludersAfterMotionAndSceneChanges) {
    if (QGuiApplication::platformName()!="windows" || QThread::idealThreadCount()<4) GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({160,-16,-16},{164,16,16},"BACK"));
    ASSERT_TRUE(d.addBox({40,-1,-1},{44,1,1},"SMALL"));
    ASSERT_TRUE(d.addBox({64,-24,-24},{68,24,24},"FRONT"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","32 0 16"}}));
    auto scene = BrushScene::build(d);
    const auto wall = scene.brushes.takeLast();
    auto filler = scene.brushes.last();
    // Equal-depth foreground faces keep the dense path active without
    // qualifying as large occluders. The last worker owns the wall.
    while (scene.brushes.size()<12000) {
        filler.index = int(scene.brushes.size())+1;
        if (scene.brushes.size()>2048) filler.displayGroups = ClipGroup;
        scene.brushes.append(filler);
    }
    scene.brushes.append(wall);
    WalkGpu gpu;
    EditorCamera camera{{0,0,0},0,0};
    camera.entityOpacity = true;
    QHash<QString,QImage> textures;
    textures["FRONT"] = QImage(8,8,QImage::Format_ARGB32);
    textures["FRONT"].fill(Qt::red);
    auto check = [&](bool backVisible,QSize size=QSize(401,257)) {
        WalkLighting lights(d,scene,{},WalkLighting::Shadows::DirectLight);
        camera.lighting = &lights;
        auto render = [&](bool cull) {
            camera.spatialCulling = cull;
            return renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Shaded,false,ClipGroup);
        };
        const auto image = render(true);
        ASSERT_FALSE(image.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        const auto& back = scene.brushes.first();
        bool sampled = false;
        for (int i=0; i<back.faces.size(); ++i) sampled |= lights.cachedLightmap(back,i)!=nullptr;
        EXPECT_EQ(sampled,backVisible);
        EXPECT_EQ(image,render(false));
    };
    check(false);
    ASSERT_EQ(gpu.walkBatch().occluders.size(),1u);
    EXPECT_EQ(gpu.walkBatch().occluders.front(),12000);
    check(false,{517,311});
    textures["FRONT"].setPixel(4,4,qRgba(0,0,0,0));
    check(true);
    textures["FRONT"].fill(Qt::red);
    check(false);
    scene.brushes.last().renderMode = 2;
    scene.brushes.last().renderAmount = 128;
    check(true);
    scene.brushes.last() = wall;
    check(false);
    auto& moved = scene.brushes.last();
    const QVector3D delta(0,256,0);
    moved.low += delta;
    moved.high += delta;
    for (auto& face : moved.faces) {
        face.distance += QVector3D::dotProduct(face.inward,delta);
        for (auto& v : face.vertices) v += delta;
    }
    check(true);
    scene.brushes.last() = wall;
    check(false);
    scene.brushes.removeLast();
    check(true);
    gpu.discardDocument();
    EXPECT_TRUE(gpu.walkBatch().occluders.empty());
}

TEST(WalkEntities, VulkanLateOccluderHidesFacesAcrossLightingBatches) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({160,-16,-16},{164,16,16},"BACK"));
    ASSERT_TRUE(d.addBox({64,-24,-24},{68,24,24},"FRONT"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","120 0 16"}}));
    auto scene = BrushScene::build(d);
    const auto front = scene.brushes.takeLast();
    const auto back = scene.brushes.first();
    for (int i=0; i<8192; ++i) {
        auto extra = back;
        extra.index = i+2;
        scene.brushes.append(extra);
    }
    scene.brushes.append(front);
    WalkGpu gpu;
    WalkLighting lighting(d,scene,{},WalkLighting::Shadows::DirectLight);
    EditorCamera camera{{0,0,0},0,0};
    camera.spatialCulling = true;
    camera.lighting = &lighting;
    const auto image = renderMapGpu(gpu,scene,camera,{200,128},{},-1,-1,{},{},RenderStyle::Shaded,false);
    ASSERT_FALSE(image.isNull());
    ASSERT_TRUE(gpu.isVulkan());
    EXPECT_EQ(gpu.stats().triangles,2);
    for (int i=0; i<back.faces.size(); ++i)
        EXPECT_FALSE(lighting.cachedLightmap(back,i));
}

TEST(WalkEntities, FixedTurnRetainsSmallStaticLightmapsAcrossAFullSweep) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({0,0,-16},{168,168,0},"FLOOR"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","64 64 128"}}));
    auto scene = BrushScene::build(d);
    WalkLighting lighting(d,scene,{},WalkLighting::Shadows::DirectLight);
    auto brush = scene.brushes.first();
    int top = 0;
    while (top<brush.faces.size() && brush.faces[top].inward.z()>-.99f) ++top;
    ASSERT_LT(top,brush.faces.size());
    // 17,000 distinct keys, each with an 8x8 static tile. Keep the first
    // shared sample array alive just as the GPU cache does between turns.
    const auto* first = lighting.surface(brush,top,2);
    ASSERT_TRUE(first);
    const auto samples = first->colors;
    ASSERT_EQ(samples.size(),64);
    for (int i=1; i<17000; ++i) {
        brush.index = i;
        ASSERT_TRUE(lighting.surface(brush,top,2));
    }
    const auto* again = lighting.cachedLightmap(scene.brushes.first(),top);
    ASSERT_TRUE(again);
    EXPECT_TRUE(samples.isSharedWith(again->colors));
}

TEST(WalkEntities, VulkanTurnSharesAmbientTilesAndKeepsSwitchableFacesIndependent) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0; i<16; ++i)
        ASSERT_TRUE(d.addBox({256,i*16.-128,-32},{272,i*16.-112,32},"WALL"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","144 0 0"},
                                             {"targetname","lamp"},{"spawnflags","1"}}));
    const auto scene = BrushScene::build(d);
    WalkLighting lighting(d,scene,{});
    WalkGpu gpu;
    EditorCamera camera{{0,0,0},0,0};
    camera.lighting = &lighting;
    camera.largeCache = camera.profile = camera.spatialCulling = true;
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{480,320},{},-1,-1,{},{},RenderStyle::Shaded,false);
    };
    const auto dark = draw();
    ASSERT_TRUE(gpu.isVulkan());
    ASSERT_FALSE(dark.isNull());
    ASSERT_TRUE(gpu.walkBatch().coverage);
    const auto capacity = gpu.walkBatch().vertices.capacity();
    EXPECT_GT(capacity,0u);
    EXPECT_TRUE(gpu.walkBatch().vertices.empty());
    EXPECT_TRUE(gpu.walkBatch().faces.empty());
    EXPECT_TRUE(gpu.walkBatch().lightmaps.empty());
    EXPECT_LE(gpu.stats().textureUploads,3);
    ASSERT_TRUE(lighting.toggle("lamp"));
    const auto lit = draw();
    EXPECT_NE(lit,dark);
    EXPECT_GT(gpu.stats().textureUploads,3);
    ASSERT_TRUE(lighting.toggle("lamp"));
    EXPECT_EQ(draw(),dark);
    EXPECT_EQ(gpu.stats().textureUploads,0);
    EXPECT_EQ(gpu.walkBatch().vertices.capacity(),capacity);
    gpu.discardDocument();
    EXPECT_FALSE(gpu.walkBatch().coverage);
    EXPECT_EQ(gpu.walkBatch().vertices.capacity(),0u);
    EXPECT_EQ(draw(),dark);
    EXPECT_LE(gpu.stats().textureUploads,3);
    ASSERT_TRUE(lighting.toggle("lamp"));
    EXPECT_EQ(draw(),lit);
}

static void checkLightingThroughOpenings(RenderStyle style, WalkLighting::Shadows shadows) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    // Insert the far wall first so document order cannot serve as visibility order.
    ASSERT_TRUE(d.addBox({160,-32,-32},{164,32,32},"BACK"));
    ASSERT_TRUE(d.addBox({64,-24,-24},{68,24,24},"FRONT"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","120 0 16"}}));
    auto scene = BrushScene::build(d);
    const auto& back = scene.brushes.first();
    const auto it = std::find_if(back.faces.cbegin(),back.faces.cend(),
        [](const auto& face){ return face.inward.x()>.99f; });
    ASSERT_NE(it,back.faces.cend());
    const int index = int(it-back.faces.cbegin());
    WalkLighting lighting(d,scene,{},shadows), reference(d,scene,{},shadows);
    WalkGpu gpu, full;
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::red);
    QHash<QString,QImage> textures{{"FRONT",tile}};
    EditorCamera camera{{0,0,0},0,0};
    camera.masked = true;
    auto compare = [&] {
        auto draw = [&](WalkGpu& renderer,WalkLighting& lights,bool cull) {
            camera.lighting = &lights;
            camera.spatialCulling = cull;
            return renderMapGpu(renderer,scene,camera,{401,257},textures,-1,-1,{},{},style,false);
        };
        const auto image = draw(gpu,lighting,true);
        EXPECT_FALSE(image.isNull());
        EXPECT_EQ(image,draw(full,reference,false));
        return image;
    };
    const auto covered = compare();
    ASSERT_TRUE(reference.cachedLightmap(back,index));
    EXPECT_FALSE(lighting.cachedLightmap(back,index));
    tile.setPixel(4,4,qRgba(0,0,0,0));
    textures["FRONT"] = tile;
    EXPECT_NE(covered,compare());
    EXPECT_TRUE(lighting.cachedLightmap(back,index));
    tile.fill(Qt::transparent);
    textures["FRONT"] = tile;
    EXPECT_NE(covered,compare());
    EXPECT_TRUE(lighting.cachedLightmap(back,index));
    tile.fill(Qt::red);
    textures["FRONT"] = tile;
    EXPECT_EQ(covered,compare());
    for (float yaw : {24.f,42.f,66.f,89.f,0.f}) {
        camera.yaw = yaw;
        compare();
    }
    camera.farClip = 65;
    compare();
    camera.farClip = 0;
    for (float y : {12.f,24.f,40.f,70.f}) {
        camera.eye.setY(y);
        camera.yaw = -y*.35f;
        compare();
    }
    camera.eye = {63.25f,-34,0};
    for (float yaw : {26.f,48.f,78.f,90.f,102.f}) {
        camera.yaw = yaw;
        compare();
    }
    // Front-to-back order also exercises rejection before building the back faces.
    scene.brushes.swapItemsAt(0,1);
    camera.eye = {};
    camera.yaw = 0;
    EXPECT_EQ(covered,compare());
    tile.setPixel(4,4,qRgba(0,0,0,0));
    textures["FRONT"] = tile;
    EXPECT_NE(covered,compare());
    for (float yaw : {-32.f,-9.f,12.f,30.f}) {
        camera.yaw = yaw;
        camera.pitch = yaw*.5f;
        compare();
    }
}

TEST(WalkEntities, VulkanWalkSkipsHiddenLightmapsAndRestoresThemThroughOpenings) {
    checkLightingThroughOpenings(RenderStyle::Shaded,WalkLighting::Shadows::Software);
}

TEST(WalkEntities, VulkanPreviewLightArraysMatchIndividualTiles) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    for (int i=-5;i<=5;++i) for (int j=-3;j<=3;++j)
        ASSERT_TRUE(draft.addBox({160.,i*24.,j*24.},{168.,i*24.+16,j*24.+16},"WALL"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"},{"origin","100 40 24"}}));
    const auto scene = BrushScene::build(draft);
    for (bool ray : {false,true}) {
        WalkLighting lit(draft,scene,{},ray ? WalkLighting::Shadows::Hardware : WalkLighting::Shadows::DirectLight);
        WalkGpu grouped(BrushApi::Vulkan),separate(BrushApi::Vulkan);
        EditorCamera camera{{},0,0};
        camera.lighting = &lit;
        camera.focalRatio = .5f;
        camera.profile = true;
        auto draw = [&](WalkGpu& gpu,bool cull) {
            camera.spatialCulling = cull;
            return renderMapGpu(gpu,scene,camera,{512,320},{},0,33,{},{},
                ray ? RenderStyle::RayLighting : RenderStyle::LegacyLighting,true);
        };
        const auto full = draw(separate,false);
        ASSERT_FALSE(full.isNull());
        EXPECT_EQ(draw(grouped,true),full);
        EXPECT_EQ(draw(grouped,true),full);
        camera.yaw = 12;
        EXPECT_EQ(draw(grouped,true),draw(separate,false));
    }
}

TEST(WalkEntities, VulkanLightingPreviewsSkipOnlyFullyHiddenLightmaps) {
    checkLightingThroughOpenings(RenderStyle::LegacyLighting,WalkLighting::Shadows::DirectLight);
    checkLightingThroughOpenings(RenderStyle::RayLighting,WalkLighting::Shadows::Hardware);
}

TEST(WalkEntities, WalkAheadCachesStaticBrushEntitiesSeparatelyAndExcludesDoors) {
    QByteArray source = "{\n\"classname\" \"worldspawn\"\n}\n";
    MapDraft boxes(MapDocument::parse(source).value());
    // All entities have brush index zero. Their lightmaps must not alias.
    for (int i=0; const auto* name : {"func_detail","func_group","func_wall","func_illusionary","func_door"}) {
        ASSERT_TRUE(boxes.addBox({i*128.,-64,-16},{i*128.+128,64,0},"FLOOR"));
        const auto& doc = boxes.document();
        source += QByteArray("{\n\"classname\" \"")+name+"\"\n";
        source.append(doc.view(doc.entities().first().brushes.last().span));
        source += "\n}\n";
        ++i;
    }
    const auto parsed = MapDocument::parse(source);
    ASSERT_TRUE(parsed);
    MapDraft d(parsed.value());
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","48 0 64"}}));
    const auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(),5);
    WalkLighting lights(d,scene,{}), reference(d,scene,{});
    std::vector<WalkLighting::SurfaceRequest> candidates;
    for (const auto& brush : scene.brushes) {
        const auto top = std::find_if(brush.faces.cbegin(),brush.faces.cend(),
            [](const auto& f){ return f.inward.z()<-.99f; });
        ASSERT_NE(top,brush.faces.cend());
        candidates.push_back({&brush,int(top-brush.faces.cbegin()),2,{}});
    }
    // The floor lies well outside the current view
    // but inside the forward half of the scene and within the far clip.
    EditorCamera camera{{-1024,-8192,64},0,0};
    camera.farClip = 16384;
    lights.advance(.2);
    lights.prepareAhead({},scene,camera);
    QElapsedTimer timer;
    timer.start();
    auto ready = [&](const auto& r) { return lights.cachedLightmap(*r.brush,r.faceIndex); };
    while (timer.elapsed()<2000 && !std::all_of(candidates.begin(),candidates.end()-1,ready)) {
        QTest::qWait(1);
        lights.prepareAhead({},scene,camera);
    }
    EXPECT_FALSE(ready(candidates.back()));
    candidates.pop_back();
    for (const auto& r : candidates) {
        ASSERT_TRUE(ready(r));
        EXPECT_EQ(ready(r)->colors,reference.surface(*r.brush,r.faceIndex,r.axis)->colors);
    }
}

TEST(WalkEntities, VulkanTurnReusesPreparedLightmapsAndRefreshesSwitches) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    for (int i=0; i<12; ++i)
        ASSERT_TRUE(d.addBox({128,i*32.-192,-32},{144,i*32.-160,32},"WALL"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","32 0 0"},
                                             {"targetname","switch"},{"_light","255 0 0 255"}}));
    const auto scene = BrushScene::build(d);
    WalkLighting ahead(d,scene,{}), reference(d,scene,{});
    EditorCamera camera{{0,0,0},0,0};
    camera.profile = camera.largeCache = true;
    camera.lighting = &ahead;
    WalkGpu gpu, baseline;
    ahead.advance(.2);
    ahead.prepareAhead({},scene,camera);
    QElapsedTimer timer;
    timer.start();
    auto warm = [&] {
        for (const auto& b : scene.brushes)
            for (int i=0; i<b.faces.size(); ++i)
                if (b.faces[i].inward.x()>.99f && !ahead.cachedLightmap(b,i)) return false;
        return true;
    };
    while (!warm() && timer.elapsed()<3000) {
        QTest::qWait(1);
        ahead.prepareAhead({},scene,camera);
    }
    ASSERT_TRUE(warm());
    auto draw = [&](WalkGpu& renderer,WalkLighting& lights) {
        camera.lighting = &lights;
        return renderMapGpu(renderer,scene,camera,{320,200},{},-1,-1,{},{},RenderStyle::Shaded,false);
    };
    camera.yaw = 180;
    ASSERT_FALSE(draw(gpu,ahead).isNull());
    ASSERT_TRUE(gpu.isVulkan());
    const auto uploaded = gpu.stats().textureUploads;
    EXPECT_LE(uploaded,34);
    camera.yaw = 0;
    const auto lit = draw(gpu,ahead);
    ASSERT_FALSE(lit.isNull());
    EXPECT_EQ(lit,draw(baseline,reference));
    if (uploaded>=12) EXPECT_EQ(gpu.stats().textureUploads,0);
    ASSERT_TRUE(ahead.toggle("switch"));
    ASSERT_TRUE(reference.toggle("switch"));
    const auto dark = draw(gpu,ahead);
    EXPECT_NE(dark,lit);
    EXPECT_EQ(dark,draw(baseline,reference));
}

TEST(WalkEntities, WalkAheadLightingUsesCurrentSwitchesAndOwnsPendingFaces) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    for (int i=0; i<12; ++i)
        ASSERT_TRUE(d.addBox({i*128.,-64,-16},{i*128.+128,64,0},"FLOOR"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","64 0 64"},
                                             {"targetname","switch"},{"_light","255 0 0 255"}}));
    const auto scene = BrushScene::build(d);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.cbegin(),floor.faces.cend(),
        [](const auto& face) { return face.inward.z()<-.99f; });
    ASSERT_NE(top,floor.faces.cend());
    const int index = int(top-floor.faces.cbegin());
    WalkLighting warmed(d,scene,{}), reference(d,scene,{});
    EditorCamera camera{{64,0,32},0,0};
    warmed.advance(.2);
    {
        auto temporary = floor;
        WalkLighting::SurfaceRequest request{&temporary,index,2,{}};
        warmed.prepareAhead({&request,1},scene,camera);
    }
    ASSERT_TRUE(warmed.toggle("switch"));
    ASSERT_TRUE(reference.toggle("switch"));
    QElapsedTimer timer;
    timer.start();
    while (!warmed.cachedLightmap(floor,index) && timer.elapsed()<3000) {
        QTest::qWait(1);
        warmed.prepareAhead({},scene,camera);
    }
    const auto* ready = warmed.cachedLightmap(floor,index);
    ASSERT_TRUE(ready);
    const auto dark = ready->colors;
    EXPECT_EQ(dark,reference.surface(floor,index,2)->colors);
    ASSERT_TRUE(warmed.toggle("switch"));
    ASSERT_TRUE(reference.toggle("switch"));
    EXPECT_NE(dark,warmed.surface(floor,index,2)->colors);
    EXPECT_EQ(warmed.surface(floor,index,2)->colors,reference.surface(floor,index,2)->colors);
    // Closing F5 does not wait for, or lend any scene data to, the next job.
    WalkLighting::SurfaceRequest pending{&scene.brushes.last(),index,2,{}};
    warmed.prepareAhead({&pending,1},scene,camera);
}

TEST(WalkEntities, TileShadowsMatchIndividualRaysAcrossAnOccluderEdge) {
    for (double edge : {220.,100.,96.}) {
        MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(d.addBox({0,0,-16},{192,192,0},"FLOOR"));
        ASSERT_TRUE(d.addBox({-20,-20,64},{edge,220,80},"WALL"));
        ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","96 96 144"}}));
        const auto scene = BrushScene::build(d);
        WalkLighting whole(d,scene,{}), exact(d,scene,{});
        auto floor = scene.brushes.first();
        int top = 0;
        while (top<floor.faces.size() && floor.faces[top].inward.z()>-.99f) ++top;
        ASSERT_LT(top,floor.faces.size());
        const auto* map = whole.surface(floor,top,2);
        ASSERT_TRUE(map);
        ASSERT_EQ(map->colors.size(),81);
        EXPECT_EQ(map->colors.first(),QVector3D(.18f,.18f,.18f));
        EXPECT_EQ(map->colors.first()==map->colors.last(),edge==220.);
        // The same sample coordinates in 2x2 tiles always use individual
        // rays. Keep the original scene (including the blocker) intact.
        for (int y=0; y<8; ++y) for (int x=0; x<8; ++x) {
            const float u = x*24.f, v = y*24.f;
            floor.index = 100+y*8+x;
            floor.faces[top].vertices = {{u,v,0},{u+24,v,0},{u+24,v+24,0},{u,v+24,0}};
            const auto* piece = exact.surface(floor,top,2);
            ASSERT_TRUE(piece);
            ASSERT_EQ(piece->colors.size(),4);
            for (int i=0; i<4; ++i)
                EXPECT_EQ(piece->colors[i],map->colors[(y+i/2)*9+x+i%2]);
        }
    }
}

static void checkFirstTurnShadows(int count, bool switched=true) {
    MapDraft d(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(d.addBox({-240,-240,-16},{240,240,0},"FLOOR"));
    ASSERT_TRUE(d.addBox({-600,-320,64},{-12,320,80},"WALL"));
    ASSERT_TRUE(d.addBox({12,-320,64},{600,320,80},"WALL"));
    for (int i=0; i<count; ++i)
        ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","light"},
            {"origin",QString("%1 0 160").arg((i%8)*12-42)},{"targetname",switched ? "lamps" : ""}}));
    const auto small = BrushScene::build(d);
    auto large = small;
    // Distant solids enable the BVH. The reference checks all three brushes.
    for (int i=0; i<16; ++i) {
        auto b = small.brushes.last();
        b.index = 3+i;
        const QVector3D offset(4096+i*64,0,0);
        b.low += offset;
        b.high += offset;
        for (auto& f : b.faces) {
            f.distance += QVector3D::dotProduct(f.inward,offset);
            for (auto& v : f.vertices) v += offset;
        }
        large.brushes.append(std::move(b));
    }
    std::vector<SceneBrush> floors(96,small.brushes.first());
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (int i=0; i<int(floors.size()); ++i) {
        auto& floor = floors[i];
        floor.index = 100+i;
        const float x = (i%3-1)*720.f;
        for (int j=0; j<floor.faces.size(); ++j) {
            auto& face = floor.faces[j];
            if (face.inward.z()>-.99f) continue;
            for (auto& v : face.vertices) v += QVector3D(x,float(i-48),0);
            requests.push_back({&floor,j,2,{}});
        }
    }
    ASSERT_EQ(requests.size(),floors.size());
    for (bool reverse : {false,true}) {
        if (reverse) std::reverse(requests.begin(),requests.end());
        WalkLighting batch(d,large,{}), reference(d,small,{});
        for (int pass=0; pass<2; ++pass) {
            batch.sampleSurfaces(requests);
            for (const auto& r : requests) {
                const auto* expected = reference.surface(*r.brush,r.faceIndex,r.axis);
                ASSERT_TRUE(expected);
                ASSERT_EQ(r.result.colors,expected->colors);
            }
            EXPECT_EQ(requests[1].result.ambientOnly,pass==1);
            EXPECT_TRUE(requests[0].result.ambientOnly);
            if (!switched) break;
            ASSERT_TRUE(batch.toggle("lamps"));
            ASSERT_TRUE(reference.toggle("lamps"));
        }
    }
}

TEST(WalkEntities, FirstTurnShadowBatchesMatchIndividualFacesAcrossOpenings) {
    checkFirstTurnShadows(8);
}

TEST(WalkEntities, DenseFirstTurnShadowHintsMatchIndividualFacesAcrossOpenings) {
    checkFirstTurnShadows(136);
    checkFirstTurnShadows(137,false);
}

TEST(WalkEntities, BatchedShadowsMatchIndividualFacesAfterLightChanges) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    for (int i=0; i<32; ++i)
        ASSERT_TRUE(d.addBox({i*64.,-128,-16},{i*64.+64,128,0},"FLOOR"));
    ASSERT_TRUE(d.addBox({0,-128,256},{2048,128,272},"SKY"));
    ASSERT_TRUE(d.addBox({896,-100,48},{1152,100,64},"WALL"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light_environment"},{"pitch","-90"},
                                             {"origin","1024 0 192"},{"_light","255 0 0 255"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"targetname","lamp"},
                                             {"origin","1024 0 128"},{"_light","0 255 0 255"}}));
    const auto scene = BrushScene::build(d);
    WalkLighting single(d,scene,{}), batch(d,scene,{});
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (const auto& b : scene.brushes)
        for (int i=0; i<b.faces.size(); ++i)
            if (b.faces[i].inward.z()<-.99f) requests.push_back({&b,i,2,{}});
    ASSERT_GE(requests.size(),32);
    for (int i=0; i<3; ++i) {
        batch.sampleSurfaces(requests);
        for (const auto& r : requests) {
            const auto* map = single.surface(*r.brush,r.faceIndex,r.axis);
            ASSERT_TRUE(map);
            EXPECT_EQ(map->colors,r.result.colors);
        }
        ASSERT_TRUE(single.toggle("lamp"));
        ASSERT_TRUE(batch.toggle("lamp"));
    }
}

TEST(WalkEntities, DirectPreviewBatchKeepsGrazingLightAtTheAttenuationCutoff) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0; i<8; ++i) {
        const double x = 1152+i*144;
        ASSERT_TRUE(draft.addBox({x,-72,-16},{x+144,72,0},"FLOOR"));
    }
    // 392 samples x 48 lights also exercises the parallel direct-light path.
    for (int i=0; i<48; ++i)
        ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","0 0 36"},
            {"_light","255 0 0 180"}}));
    const auto scene = BrushScene::build(draft);
    WalkLighting lighting(draft,scene,{},WalkLighting::Shadows::DirectLight);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (const auto& brush : scene.brushes)
        for (int i=0; i<brush.faces.size(); ++i)
            if (brush.faces[i].inward.z()<-.99f) requests.push_back({&brush,i,2,{}});
    ASSERT_EQ(requests.size(),8);
    lighting.sampleSurfaces(requests);
    // The floors do not block each other. The walk path has a BVH and
    // must retain exactly the same grazing samples as direct lighting.
    auto walkRequests = requests;
    WalkLighting walk(draft,scene,{});
    walk.sampleSurfaces(walkRequests);
    for (size_t i=0; i<requests.size(); ++i)
        EXPECT_EQ(walkRequests[i].result.colors,requests[i].result.colors);
    bool mixed = false;
    for (const auto& request : requests) {
        const auto& map = request.result;
        ASSERT_EQ(map.colors.size(),49);
        int lit = 0;
        for (int y=0; y<map.height; ++y)
            for (int x=0; x<map.width; ++x) {
                const QVector3D toLight(-map.u0-x/map.us,-map.v0-y/map.vs,35.5f);
                const float weight = toLight.normalized().z() * (1.f/(1.f+toLight.lengthSquared()/16384.f));
                float expected = .18f;
                if (weight >= .0001f) {
                    ++lit;
                    for (int i=0; i<48; ++i) expected += weight;
                }
                EXPECT_FLOAT_EQ(map.colors[y*map.width+x].x(),expected);
            }
        mixed |= lit>0 && lit<map.colors.size();
    }
    EXPECT_TRUE(mixed);
    EXPECT_TRUE(requests.back().result.ambientOnly);
}

TEST(WalkEntities, SplitWallAccumulatesUnobstructedLightsInSourceOrder) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({-600,-600,-16},{600,600,0},"FLOOR"));
    for (int i=0; i<12; ++i)
        ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},
            {"origin",QString("%1 0 96").arg(i*80-440)},{"_light","230 30 180 255"}}));
    const auto scene = BrushScene::build(d);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.cbegin(),floor.faces.cend(),
        [](const auto& face) { return face.inward.z()<-.99f; });
    ASSERT_NE(top,floor.faces.cend());
    const auto index = int(top-floor.faces.cbegin());
    WalkLighting parallel(d,scene,{}), serial(d,scene,{},WalkLighting::Shadows::DirectLight);
    const auto* expected = serial.surface(floor,index,2);
    ASSERT_TRUE(expected);
    ASSERT_GT(expected->colors.size(),1024);
    EXPECT_FALSE(parallel.cachedLightmap(floor,index));
    const auto* result = parallel.surface(floor,index,2);
    ASSERT_TRUE(result);
    EXPECT_EQ(expected->colors,result->colors);
    EXPECT_EQ(parallel.cachedLightmap(floor,index),result);
}

TEST(WalkEntities, LargeShadowSceneMatchesSmallSceneAndPreservesSkyTies) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({-96,-48,-16}, {96,48,0}, "FLOOR"));
    ASSERT_TRUE(d.addBox({-120,-72,80}, {120,72,96}, "SKY"));
    ASSERT_TRUE(d.addBox({-120,-72,80}, {120,72,96}, "WALL"));
    ASSERT_TRUE(d.addBox({0,-72,32}, {120,72,48}, "WALL"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light_environment"}, {"origin","-64 0 64"}, {"pitch","-90"},
                                             {"_light","255 0 0 255"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"}, {"origin","64 0 70"},
                                             {"_light","0 255 0 255"}}));
    auto small = BrushScene::build(d);
    auto sample = [&](const BrushScene& scene) {
        WalkLighting lighting(d, scene, {});
        const auto& floor = scene.brushes.first();
        for (int i = 0; i < floor.faces.size(); ++i)
            if (floor.faces[i].inward.z() < -.99f)
                return *lighting.surface(floor, i, 2);
        return WalkLightmap{};
    };
    for (bool skyFirst : {true, false}) {
        if (!skyFirst) small.brushes.swapItemsAt(1, 2);
        const auto reference = sample(small);
        ASSERT_FALSE(reference.colors.isEmpty());
        EXPECT_EQ(reference.sample(-64,0).x() > .5f, skyFirst);
        EXPECT_LT(reference.sample(64,0).y(), .25f);
        auto large = small;
        for (int i = 0; i < 1024; ++i) {
            auto b = small.brushes.last();
            const QVector3D offset(512 + (i % 32)*128, (i / 32)*128, 0);
            b.index = 4 + i;
            b.low += offset;
            b.high += offset;
            for (auto& f : b.faces) {
                f.distance += QVector3D::dotProduct(f.inward, offset);
                for (auto& v : f.vertices) v += offset;
            }
            large.brushes.append(std::move(b));
        }
        EXPECT_EQ(sample(large).colors, reference.colors);

        // A cluster with a single center has no usable spatial split.
        // Equal-distance faces in different leaves still use document order.
        auto coincident = small;
        for (int i=0; i<96; ++i) {
            auto copy = small.brushes[1+i%2];
            copy.index = 4+i;
            coincident.brushes.append(std::move(copy));
        }
        EXPECT_EQ(sample(coincident).colors, reference.colors);
    }
}

TEST(WalkEntities, SkylightRequiresSkyAndRadPanelLightsNearbySurfaces) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-128, -64, -16}, {128, 64, 0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-128, -64, 96}, {0, 64, 112}, "SKY"));
    ASSERT_TRUE(draft.addBox({0, -64, 96}, {128, 64, 112}, "PANEL"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light_environment"},
                                                     {"origin", "-64 0 64"},
                                                     {"pitch", "-90"},
                                                     {"_light", "255 0 0 255"}}));
    const auto scene = BrushScene::build(draft);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.begin(), floor.faces.end(),
                                  [](const BrushSurface& f) { return f.inward.z() < -.99f; });
    ASSERT_NE(top, floor.faces.end());
    const int index = int(top - floor.faces.begin());
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto rad = dir.filePath("test.rad");
    ASSERT_TRUE(writeFile(rad, "panel 0 0 255 400 // blue light\n"));
    WalkLighting light(draft, scene, rad);
    const auto* map = light.surface(floor, index, 2);
    ASSERT_TRUE(map);
    // Dominant Z projects world X and Y, in that order.
    EXPECT_GT(map->sample(-64, 0).x(), map->sample(64, 0).x() + .5f);
    WalkLighting traced(draft, scene, rad, WalkLighting::Shadows::Hardware);
    const auto* skyMap = traced.surface(floor, index, 2);
    ASSERT_TRUE(skyMap);
    for (int x : {-64, 64}) EXPECT_EQ(skyMap->sample(x, 0), map->sample(x, 0));
    WalkLighting noRad(draft, scene, {});
    EXPECT_GT(map->sample(64, 0).z(), noRad.surface(floor, index, 2)->sample(64, 0).z() + .3f);
    EXPECT_TRUE(traced.matchesEmissionFile(rad));
    ASSERT_TRUE(writeFile(rad, "panel 255 0 0 400\n"));
    EXPECT_FALSE(traced.matchesEmissionFile(rad));
}
TEST(WalkEntities, LiveEmitterRecolorsBothItsFaceAndNearbyFloorWithCachedLightmaps) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-64,-64,-16}, {64,64,0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-32,-32,48}, {32,32,56}, "PANEL"));
    const auto scene = BrushScene::build(draft);
    const auto& floor = scene.brushes.first();
    const auto& lamp = scene.brushes.last();
    auto face = [](const SceneBrush& b, float sign) {
        for (int i = 0; i < b.faces.size(); ++i)
            if (b.faces[i].inward.z()*sign > .99f) return i;
        return -1;
    };
    const int top = face(floor, -1), bottom = face(lamp, 1);
    ASSERT_GE(top, 0);
    ASSERT_GE(bottom, 0);
    QHash<QString,QVector3D> values{{"PANEL", {1,0,0}}};
    WalkLighting light(draft, scene, {}, WalkLighting::Shadows::DirectLight, {}, &values);
    const auto* receiver = light.surface(floor, top, 2);
    const auto* source = light.surface(lamp, bottom, 2);
    ASSERT_TRUE(receiver && source);
    const auto red = receiver->sample(0,0);
    EXPECT_GT(red.x(), red.z()+.1f);
    for (float power : {0.f, 1.f, 2.f}) {
        values["PANEL"] = {0, 0, power};
        ASSERT_TRUE(light.updatePreviewEmission(values));
        EXPECT_EQ(receiver, light.surface(floor, top, 2));
        EXPECT_EQ(source, light.surface(lamp, bottom, 2));
        const auto blue = receiver->sample(0,0);
        EXPECT_NEAR(blue.z()-blue.x(), (red.x()-red.z())*power, .001f);
        EXPECT_NEAR(source->sample(0,0).z(), .18f+power, .001f);
    }
}

TEST(WalkEntities, EditingDistantEmitterKeepsUnchangedLightmapStorageAndCatchesUpHiddenFaces) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0; i<2; ++i) {
        const double x = i*4096;
        ASSERT_TRUE(draft.addBox({x-72,-72,-16},{x+72,72,0},"FLOOR"));
        ASSERT_TRUE(draft.addBox({x-24,-24,96},{x+24,24,104},i ? "BLUE" : "RED"));
    }
    const auto scene = BrushScene::build(draft);
    QHash<QString,QVector3D> values{{"RED",{1,0,0}},{"BLUE",{0,0,1}}};
    const QHash<QString,QImage> materials;
    WalkLighting lights(draft,scene,{},WalkLighting::Shadows::DirectLight,{},&values,&materials);
    auto floor = [&](int index) {
        const auto& brush = scene.brushes[index];
        for (int i=0; i<brush.faces.size(); ++i)
            if (brush.faces[i].inward.z()<-.99f) return lights.surface(brush,i,2)->colors;
        return QVector<QVector3D>{};
    };
    const auto red = floor(0), blue = floor(2);
    ASSERT_FALSE(red.isEmpty());
    ASSERT_FALSE(blue.isEmpty());
    values["RED"] = {2,0,0};
    ASSERT_TRUE(lights.updatePreviewEmission(values));
    EXPECT_EQ(floor(2).constData(),blue.constData());
    values["BLUE"] = {};
    ASSERT_TRUE(lights.updatePreviewEmission(values));
    const auto bright = floor(0);
    EXPECT_GT(bright.first().x(),red.first().x());
    EXPECT_LT(floor(2).first().z(),blue.first().z());
    values.remove("BLUE");
    ASSERT_TRUE(lights.updatePreviewEmission(values));
    EXPECT_EQ(floor(0).constData(),bright.constData());
}

TEST(WalkEntities, DensePanelPreviewMatchesIndividualRaysWithAndWithoutCeilingBlocker) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0; i<4; ++i)
        ASSERT_TRUE(draft.addBox({i*144.,-72,-8},{i*144.+144,72,0},"FLOOR"));
    for (int i=0; i<32; ++i)
        ASSERT_TRUE(draft.addBox({i*16.,-12,128},{i*16.+12,12,136},"PANEL"));
    const QHash<QString,QImage> materials;
    QHash<QString,QVector3D> values{{"PANEL",{1,.5f,.25f}}};
    float clear = 0;
    for (bool blocked : {false,true}) {
        if (blocked) ASSERT_TRUE(draft.addBox({-24,-100,56},{600,100,60},"COVER"));
        auto scene = BrushScene::build(draft);
        for (auto& brush : scene.brushes)
            for (auto& face : brush.faces)
                if (face.texture=="PANEL" && face.inward.z()<.99f) face.texture = "SIDE";
        std::vector<WalkLighting::SurfaceRequest> requests;
        for (const auto& brush : std::as_const(scene.brushes))
            for (int i=0; i<brush.faces.size(); ++i)
                if (brush.faces[i].texture=="FLOOR" && brush.faces[i].inward.z()<-.99f)
                    requests.push_back({&brush,i,2,{}});
        ASSERT_EQ(requests.size(),4);
        WalkLighting reference(draft,scene,{},WalkLighting::Shadows::Software,{},&values,&materials);
        for (auto mode : {WalkLighting::Shadows::DirectLight,WalkLighting::Shadows::Hardware}) {
            WalkLighting lights(draft,scene,{},mode,{},&values,&materials);
            lights.sampleSurfaces(requests);
            for (const auto& request : requests) {
                const auto* expected = reference.surface(*request.brush,request.faceIndex,2);
                ASSERT_TRUE(expected);
                ASSERT_EQ(expected->colors,request.result.colors);
            }
            const auto red = requests[0].result.sample(72,0).x();
            if (!blocked) clear = red;
            else EXPECT_LT(red,clear);
        }
    }
}

TEST(WalkEntities, DenseBounceMatchesIndividualRaysAcrossGapsAndPartialBlockers) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-256,-256,-8},{256,256,0},"FLOOR"));
    for (int i=0; i<40; ++i) {
        const double x = (i%8-4)*64., y = (i/8-2)*64.;
        ASSERT_TRUE(draft.addBox({x,y,96},{x+48,y+48,104},i%2 ? "RED" : "BLUE"));
    }
    ASSERT_TRUE(draft.addBox({1250,-16,96},{1282,16,104},"RED"));
    const QHash<QString,QImage> materials;
    QHash<QString,QVector3D> values{{"RED",{1,0,0}},{"BLUE",{0,0,1}}};
    for (int stage : {0,1,2}) {
        if (stage==1) ASSERT_TRUE(draft.addBox({-32,-48,48},{48,48,52},"SHELF"));
        if (stage==2) {
            // More than twelve distinct height ranges must keep the full BVH.
            for (int i=0; i<13; ++i)
                ASSERT_TRUE(draft.addBox({80+i*8.,-16,0},{88+i*8.,16,4.+i*6},"STEP"));
        }
        auto scene = BrushScene::build(draft);
        for (auto& brush : scene.brushes)
            for (auto& face : brush.faces)
                if (face.inward.z()<.99f && (face.texture=="RED" || face.texture=="BLUE"))
                    face.texture = "SIDE";
        WalkLighting reference(draft,scene,{},WalkLighting::Shadows::Software,{},&values,&materials);
        WalkLighting preview(draft,scene,{},WalkLighting::Shadows::DirectLight,{},&values,&materials);
        const auto& brush = scene.brushes.at(21);
        const auto face = std::find_if(brush.faces.cbegin(),brush.faces.cend(),
            [](const auto& f){return f.inward.z()>.99f;});
        ASSERT_NE(face,brush.faces.cend());
        const int index = int(face-brush.faces.cbegin());
        float previous = 0;
        for (int count : {1,2,4,8}) {
            reference.setPreviewBounces(count);
            preview.setPreviewBounces(count);
            const auto* expected = reference.surface(brush,index,2);
            const auto* actual = preview.surface(brush,index,2);
            ASSERT_TRUE(expected && actual);
            ASSERT_EQ(actual->colors,expected->colors) << stage << " " << count;
            const float red = actual->colors.first().x();
            EXPECT_GE(red,previous);
            if (count==8) EXPECT_GT(red,previous);
            previous = red;
        }
    }
}

TEST(WalkEntities, DenseAtriumMatchesIndividualRaysAtFloorSeamsAndColumnEdges) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (double z : {0.,192.})
        for (int i=0; i<32; ++i) {
            const double x = (i/4-4)*96., y = (i%4-2)*96.;
            if (!z || y!=0) ASSERT_TRUE(draft.addBox({x,y,z-8},{x+96,y+96,z},"FLOOR"));
            ASSERT_TRUE(draft.addBox({x+24,y+24,z+128},{x+72,y+72,z+136},z ? "RED" : "BLUE"));
        }
    ASSERT_TRUE(draft.addBox({-8,-192,0},{8,0,312},"WALL"));
    ASSERT_TRUE(draft.addBox({88,0,0},{104,16,312},"COLUMN"));
    auto scene = BrushScene::build(draft);
    for (auto& brush : scene.brushes)
        for (auto& face : brush.faces)
            if (face.inward.z()<.99f && (face.texture=="RED" || face.texture=="BLUE"))
                face.texture = "SIDE";
    const QHash<QString,QImage> materials;
    QHash<QString,QVector3D> values{{"RED",{1,0,0}},{"BLUE",{0,0,1}}};
    WalkLighting reference(draft,scene,{},WalkLighting::Shadows::Software,{},&values,&materials);
    WalkLighting preview(draft,scene,{},WalkLighting::Shadows::DirectLight,{},&values,&materials);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (const auto& brush : std::as_const(scene.brushes)) {
        if (brush.low.x() < -96 || brush.low.x() > 96 || brush.low.y() < -96 || brush.low.y() > 0) continue;
        for (int i=0; i<brush.faces.size(); ++i) {
            const auto& face = brush.faces[i];
            if (face.texture=="FLOOR" && std::abs(face.inward.z())>.99f)
                requests.push_back({&brush,i,2,{}});
            if (face.texture=="COLUMN" && face.inward.x()>.99f)
                requests.push_back({&brush,i,0,{}});
        }
    }
    ASSERT_GT(requests.size(),12);
    for (int count : {0,8}) {
        preview.setPreviewBounces(count);
        reference.setPreviewBounces(count);
        preview.sampleSurfaces(requests);
        for (const auto& r : requests) {
            const auto* expected = reference.surface(*r.brush,r.faceIndex,r.axis);
            ASSERT_TRUE(expected);
            ASSERT_EQ(expected->colors,r.result.colors) << r.brush->index << " " << r.faceIndex << " " << count;
        }
    }
}

TEST(WalkEntities, DenseShadowPipelineMatchesSingleTilesBehindColumns) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0; i<80; ++i) {
        const double x = (i/8-5)*96., y = (i%8-4)*96.;
        ASSERT_TRUE(draft.addBox({x,y,-8},{x+96,y+96,0},"FLOOR"));
        if (i%2) ASSERT_TRUE(draft.addBox({x+24,y+24,160},{x+72,y+72,168},"LAMP"));
    }
    ASSERT_TRUE(draft.addBox({-16,-128,0},{16,128,176},"COLUMN"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","-128 64 112"}}));
    auto scene = BrushScene::build(draft);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (auto& brush : scene.brushes)
        for (int i=0; i<brush.faces.size(); ++i) {
            auto& face = brush.faces[i];
            if (face.texture=="LAMP" && face.inward.z()<.99f) face.texture = "SIDE";
            if (face.texture=="FLOOR" && face.inward.z()<-.99f)
                requests.push_back({&brush,i,2,{}});
        }
    ASSERT_EQ(requests.size(),80);
    const QHash<QString,QImage> materials;
    QHash<QString,QVector3D> values{{"LAMP",{.4f,.2f,.1f}}};
    WalkLighting single(draft,scene,{},WalkLighting::Shadows::Hardware,{},&values,&materials);
    WalkLighting batch(draft,scene,{},WalkLighting::Shadows::Hardware,{},&values,&materials);
    single.setPreviewBounces(2);
    batch.setPreviewBounces(2);
    batch.sampleSurfaces(requests);
    for (const auto& request : requests) {
        const auto* expected = single.surface(*request.brush,request.faceIndex,2);
        ASSERT_TRUE(expected);
        ASSERT_EQ(expected->colors,request.result.colors) << request.brush->index;
    }
    RecordProperty("hardwareRayQuery",single.hardwareShadows() && batch.hardwareShadows() ? "true" : "false");
}

TEST(WalkEntities, DensePreviewPreparesEdgesWithCurrentTintAndBounceCount) {
    if (QThread::idealThreadCount()<4) GTEST_SKIP() << "Background preview needs four threads";
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0; i<32; ++i) {
        const double x = i*48.;
        ASSERT_TRUE(draft.addBox({x,-48,-8},{x+48,48,0},"FLOOR"));
        ASSERT_TRUE(draft.addBox({x+4,-20,128},{x+44,20,136},"RED"));
    }
    auto scene = BrushScene::build(draft);
    for (auto& brush : scene.brushes)
        for (auto& face : brush.faces)
            if (face.texture=="RED" && face.inward.z()<.99f) face.texture = "SIDE";
    const QHash<QString,QImage> materials;
    QHash<QString,QVector3D> values{{"RED",{1,0,0}}};
    WalkLighting preview(draft,scene,{},WalkLighting::Shadows::DirectLight,{},&values,&materials);
    EditorCamera camera;
    camera.eye = {-128,0,64};
    camera.yaw = camera.pitch = 0;
    const auto& panel = scene.brushes.at(17);
    const auto face = std::find_if(panel.faces.cbegin(),panel.faces.cend(),
        [](const auto& f){ return f.texture=="RED"; });
    ASSERT_NE(face,panel.faces.cend());
    const int index = int(face-panel.faces.cbegin());
    const WalkLighting::SurfaceRequest visible{&scene.brushes.at(1),index,2,{}};
    for (int count : {2,8}) {
        preview.setPreviewBounces(count);
        ASSERT_EQ(preview.cachedLightmap(panel,index),nullptr);
        preview.preparePreviewEdges({&visible,1},scene,camera);
        values["RED"] = count==2 ? QVector3D(0,0,1) : QVector3D(1,0,0);
        ASSERT_TRUE(preview.updatePreviewEmission(values));
        QElapsedTimer timer;
        timer.start();
        while (!preview.cachedLightmap(panel,index) && timer.elapsed()<5000) {
            QTest::qWait(5);
            preview.preparePreviewEdges({&visible,1},scene,camera);
        }
        const auto* tile = preview.cachedLightmap(panel,index);
        ASSERT_TRUE(tile);
        EXPECT_FALSE(preview.cachedLightmap(*visible.brush,index));
        WalkLighting reference(draft,scene,{},WalkLighting::Shadows::Software,{},&values,&materials);
        reference.setPreviewBounces(count);
        const auto* expected = reference.surface(panel,index,2);
        ASSERT_TRUE(expected);
        EXPECT_EQ(tile->colors,expected->colors);
    }
    preview.setPreviewBounces(1);
    EXPECT_FALSE(preview.cachedLightmap(panel,index));
}

TEST(WalkEntities, TextureBounceReachesShelfUndersideThroughColoredFloor) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-128,-128,-16}, {128,128,0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-32,-32,128}, {32,32,144}, "PANEL"));
    ASSERT_TRUE(draft.addBox({16,-16,64}, {48,16,72}, "SHELF"));
    auto scene = BrushScene::build(draft);
    const auto shelf = scene.brushes[2];
    int bottom = 0;
    while (bottom < shelf.faces.size() && shelf.faces[bottom].inward.z() < .99f) ++bottom;
    ASSERT_LT(bottom, shelf.faces.size());
    QHash<QString,QVector3D> lights{{"PANEL", {2,0,0}}};
    QImage floor(8,8,QImage::Format_RGB32);
    floor.fill(Qt::white);
    QImage black(8,8,QImage::Format_RGB32);
    black.fill(Qt::black);
    QHash<QString,QImage> materials{{"FLOOR",floor},{"SHELF",black},{"BLOCK",black}};
    auto center = [&](WalkLighting& lighting) {
        return lighting.surface(shelf,bottom,2)->sample(32,0);
    };
    WalkLighting direct(draft,scene,{},WalkLighting::Shadows::Software,{},&lights);
    const auto dark = center(direct);
    WalkLighting preview(draft,scene,{},WalkLighting::Shadows::DirectLight,{},&lights,&materials);
    const auto red = center(preview) - dark;
    EXPECT_GT(red.x(), .02f);
    EXPECT_NEAR(red.z(), 0.f, .0001f);
    RecordProperty("redIndirectAboveDirect", red.x());
    lights["PANEL"] = {0,0,1};
    ASSERT_TRUE(preview.updatePreviewEmission(lights));
    const auto blue = center(preview) - dark;
    EXPECT_NEAR(blue.z(), red.x() / 2, .0001f);
    EXPECT_NEAR(blue.x(), 0.f, .0001f);
    materials["FLOOR"].fill(Qt::red);
    WalkLighting tinted(draft,scene,{},WalkLighting::Shadows::Software,{},&lights,&materials);
    EXPECT_EQ(center(tinted), dark);
    materials["FLOOR"] = floor;
    for (int height : {32, 96}) {
        MapDraft blocked(draft.document());
        ASSERT_TRUE(blocked.addBox({-512,-512,float(height)}, {512,512,float(height+8)}, "BLOCK"));
        const auto divided = BrushScene::build(blocked);
        WalkLighting occluded(blocked,divided,{},WalkLighting::Shadows::DirectLight,{},&lights,&materials);
        EXPECT_EQ(center(occluded), dark) << height;
    }
    lights["PANEL"] = {};
    ASSERT_TRUE(preview.updatePreviewEmission(lights));
    EXPECT_EQ(center(preview), dark);

    // Same enclosed geometry, grey shelf and dark walls as the native SDHLT comparison.
    ASSERT_TRUE(draft.addBox({-144,-144,144}, {144,144,160}, "WALL"));
    ASSERT_TRUE(draft.addBox({-144,-144,-16}, {-128,144,144}, "WALL"));
    ASSERT_TRUE(draft.addBox({128,-144,-16}, {144,144,144}, "WALL"));
    ASSERT_TRUE(draft.addBox({-128,-144,-16}, {128,-128,144}, "WALL"));
    ASSERT_TRUE(draft.addBox({-128,128,-16}, {128,144,144}, "WALL"));
    const auto sealed = BrushScene::build(draft);
    materials["SHELF"].fill(QColor(180,180,180));
    materials.insert("PANEL", floor);
    materials.insert("WALL", black);
    materials["WALL"].fill(QColor(8,8,8));
    WalkGpu gpu(BrushApi::Vulkan);
    WalkLighting enclosed(draft,sealed,{},WalkLighting::Shadows::DirectLight,{},&lights,&materials);
    EditorCamera camera;
    camera.eye = {32,0,32};
    camera.pitch = 90;
    camera.yaw = 0;
    camera.lighting = &enclosed;
    auto draw = [&] {
        return renderMapGpu(gpu,sealed,camera,{96,96},materials,-1,-1,{},{},RenderStyle::LegacyLighting,false);
    };
    const auto unlit = draw();
    ASSERT_FALSE(unlit.isNull());
    const auto base = unlit.pixelColor(48,48);
    for (const bool redLamp : {true,false}) {
        lights["PANEL"] = redLamp ? QVector3D(2,0,0) : QVector3D(0,0,2);
        ASSERT_TRUE(enclosed.updatePreviewEmission(lights));
        const auto frame = draw();
        ASSERT_FALSE(frame.isNull());
        const auto lit = frame.pixelColor(48,48);
        EXPECT_GT(redLamp ? lit.red()-base.red() : lit.blue()-base.blue(), 5);
        EXPECT_EQ(lit.green(), base.green());
        RecordProperty(redLamp ? "shelfPixelRed" : "shelfPixelBlue", lit.name().toStdString());
    }
}

TEST(WalkEntities, PreviewBounceCountLightsShelfOnlyAfterSecondReflection) {
    auto doc = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/bounce-shelf.map"));
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    const auto scene = BrushScene::build(draft);
    QHash<QString,QImage> materials;
    for (const auto& name : QStringList{"FLOOR","SHELF","PANEL","WALL"}) {
        QImage image(32,32,QImage::Format_RGB32);
        const int gray = name == "SHELF" ? 180 : name == "WALL" ? 0 : 255;
        image.fill(QColor(gray,gray,gray));
        materials.insert(name,image);
    }
    QHash<QString,QVector3D> lights{{"PANEL",{20,0,0}}};
    WalkGpu gpu(BrushApi::Vulkan);
    WalkLighting preview(draft,scene,{},WalkLighting::Shadows::DirectLight,{},&lights,&materials);
    EditorCamera camera;
    camera.eye = {32,0,32};
    camera.pitch = 90;
    camera.yaw = 0;
    camera.lighting = &preview;
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{96,96},materials,-1,-1,{},{},RenderStyle::LegacyLighting,false);
    };
    QColor direct, previous;
    for (int count : {0,1,2,4,8}) {
        preview.setPreviewBounces(count);
        const auto frame = draw();
        ASSERT_FALSE(frame.isNull());
        const QColor pixel = frame.pixelColor(48,48);
        RecordProperty("shelfPixel" + std::to_string(count), pixel.name().toStdString());
        if (count == 0) direct = pixel;
        if (count == 1) EXPECT_EQ(pixel, direct);
        if (count == 2) EXPECT_GT(pixel.red(), direct.red()+2);
        if (count > 2) EXPECT_GE(pixel.red(), previous.red());
        EXPECT_EQ(pixel.blue(), direct.blue());
        previous = pixel;
    }
    lights["PANEL"] = {0,0,20};
    ASSERT_TRUE(preview.updatePreviewEmission(lights));
    const auto blue = draw().pixelColor(48,48);
    EXPECT_EQ(blue.red(), direct.red());
    EXPECT_EQ(blue.blue(), previous.red());
    preview.setPreviewBounces(1);
    EXPECT_EQ(draw().pixelColor(48,48), direct);

    // In a light-coloured enclosure, later bounces should still contribute, even
    // when their difference is too small to resolve in an 8-bit viewport pixel.
    materials["WALL"].fill(Qt::white);
    WalkLighting brightRoom(draft,scene,{},WalkLighting::Shadows::DirectLight,{},&lights,&materials);
    const auto& shelf = scene.brushes[2];
    const auto underside = std::find_if(shelf.faces.cbegin(), shelf.faces.cend(),
        [](const auto& face) { return face.inward.z() > .99f; });
    ASSERT_NE(underside, shelf.faces.cend());
    float previousLight = 0;
    for (int count = 1; count <= WalkLighting::maxPreviewBounces; ++count) {
        brightRoom.setPreviewBounces(count);
        const auto* tile = brightRoom.surface(shelf, int(underside - shelf.faces.cbegin()), 2);
        ASSERT_TRUE(tile);
        const auto value = tile->sample(32,0).z();
        EXPECT_GT(value, previousLight) << count;
        previousLight = value;
    }
}

TEST(WalkEntities, HardwareOnlyPreviewNeverSubstitutesSoftwareOrAnotherDevice) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-32,-32,-8}, {32,32,0}, "FLOOR"));
    WalkLighting empty(draft, BrushScene::build(draft), {}, WalkLighting::Shadows::HardwareOnly);
    EXPECT_FALSE(empty.hardwareFailed());
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light"}, {"origin", "0 0 64"}}));
    const auto scene = BrushScene::build(draft);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.begin(), floor.faces.end(), [](const auto& f) {return f.inward.z() < -.99f;});
    ASSERT_NE(top, floor.faces.end());
    const int face = int(top - floor.faces.begin());
    WalkLighting missing(draft, scene, {}, WalkLighting::Shadows::HardwareOnly);
    EXPECT_TRUE(missing.hardwareFailed());
    EXPECT_FALSE(missing.hardwareShadows());
    EXPECT_EQ(missing.surface(floor, face, 2), nullptr);
    WalkGpu viewport;
    if (auto device = viewport.rayDevice()) {
        WalkLighting ready(draft, scene, {}, WalkLighting::Shadows::HardwareOnly, device);
        ASSERT_TRUE(ready.hardwareShadows());
        EXPECT_NE(ready.surface(floor, face, 2), nullptr);
        EXPECT_FALSE(ready.hardwareFailed());
    }
}
TEST(WalkEntities, EditorLightingSeparatesDirectLightFromVulkanRayShadows) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-128,-64,-16}, {128,64,0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-96,-64,48}, {-32,64,64}, "BLOCK"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light"}, {"origin", "-64 0 100"},
                                                     {"_light", "255 0 0 255"}}));
    const auto scene = BrushScene::build(draft);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.begin(), floor.faces.end(), [](const auto& f) {return f.inward.z() < -.99f;});
    ASSERT_NE(top, floor.faces.end());
    const int face = int(top - floor.faces.begin());
    WalkLighting direct(draft, scene, {}, WalkLighting::Shadows::DirectLight);
    WalkLighting reference(draft, scene, {});
    WalkLighting rays(draft, scene, {}, WalkLighting::Shadows::Hardware);
    const auto* bright = direct.surface(floor, face, 2);
    const auto* expected = reference.surface(floor, face, 2);
    const auto* traced = rays.surface(floor, face, 2);
    ASSERT_TRUE(bright && expected && traced);
    EXPECT_GT(bright->sample(-64,0).x(), expected->sample(-64,0).x() + .5f);
    EXPECT_EQ(traced->sample(-64,0), expected->sample(-64,0));
    EXPECT_EQ(traced->sample(96,0), expected->sample(96,0));
    EXPECT_GT(traced->sample(96,0).x(), traced->sample(-64,0).x());
    RecordProperty("hardwareRayQuery", rays.hardwareShadows() ? "true" : "false");
}
TEST(WalkEntities, BatchedShadowsPreserveSkyAndSwitchableLightAcrossFullTiles) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-600,-600,-16}, {600,600,0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-620,-620,320}, {0,620,336}, "SKY"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light_environment"},
        {"origin", "0 0 256"}, {"pitch", "-90"}, {"_light", "255 0 0 255"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light_spot"}, {"origin", "0 0 128"},
        {"pitch", "-90"}, {"targetname", "green"}, {"_light", "0 255 0 255"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light"}, {"origin", "200 0 96"},
        {"_light", "0 0 255 255"}}));
    const auto scene = BrushScene::build(draft);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.begin(), floor.faces.end(), [](const auto& f) { return f.inward.z() < -.99f; });
    ASSERT_NE(top, floor.faces.end());
    const int face = int(top - floor.faces.begin());
    WalkLighting cpu(draft, scene, {});
    WalkLighting gpu(draft, scene, {}, WalkLighting::Shadows::Hardware);
    for (bool enabled : {true, false}) {
        if (!enabled) {
            ASSERT_TRUE(cpu.toggle("green"));
            ASSERT_TRUE(gpu.toggle("green"));
        }
        const auto* expected = cpu.surface(floor, face, 2);
        const auto* actual = gpu.surface(floor, face, 2);
        ASSERT_TRUE(expected && actual);
        ASSERT_EQ(actual->colors.size(), 48 * 48);
        EXPECT_EQ(actual->colors, expected->colors);
        EXPECT_GT(actual->sample(-100, 0).x(), actual->sample(100, 0).x() + .5f);
        EXPECT_EQ(actual->sample(0, 0).y() > .5f, enabled);
    }
    RecordProperty("hardwareRayQuery", gpu.hardwareShadows() ? "true" : "false");
}

TEST(WalkEntities, RayPreviewDrainsExactlyTwoFullBatchesBeforePublishing) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    // Four 32 x 32 tiles, with every sample in range of all four lights.
    for (int i=0; i<4; ++i) {
        const double x = (i%2)*768-768, y = (i/2)*768-768;
        ASSERT_TRUE(draft.addBox({x,y,-16},{x+744,y+744,0},"FLOOR"));
        ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},
            {"origin",QString("%1 0 256").arg(64*i)},{"_light","255 192 64 250"}}));
    }
    const auto scene = BrushScene::build(draft);
    WalkLighting rays(draft,scene,{},WalkLighting::Shadows::Hardware);
    WalkLighting direct(draft,scene,{},WalkLighting::Shadows::DirectLight);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (const auto& brush : scene.brushes)
        for (int i=0; i<brush.faces.size(); ++i)
            if (brush.faces[i].inward.z()<-.99f) requests.push_back({&brush,i,2,{}});
    ASSERT_EQ(requests.size()*1024*4,2*VulkanShadows::batchCapacity);
    rays.sampleSurfaces(requests);
    for (const auto& request : requests) {
        const auto* expected = direct.surface(*request.brush,request.faceIndex,2);
        ASSERT_TRUE(expected);
        ASSERT_EQ(request.result.colors.size(),1024);
        EXPECT_EQ(request.result.colors,expected->colors);
    }
    RecordProperty("hardwareRayQuery",rays.hardwareShadows() ? "true" : "false");
}

TEST(WalkEntities, CrossFaceShadowBatchMatchesIndividualSurfacesAndKeepsSnapshots) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    for (int x : {-144, 0, 144})
        ASSERT_TRUE(draft.addBox({float(x-60),-48,-16}, {float(x+60),48,0}, "FLOOR"));
    ASSERT_TRUE(draft.addBox({-210,-80,32}, {-70,80,48}, "BLOCK"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"}, {"origin","-120 0 120"},
                                                     {"_light","255 0 0 300"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"}, {"origin","130 0 88"},
                                                     {"targetname","green"}, {"_light","0 255 0 255"}}));
    const auto scene = BrushScene::build(draft);
    WalkLighting cpu(draft, scene, {});
    WalkLighting gpu(draft, scene, {}, WalkLighting::Shadows::Hardware);
    std::array<WalkLighting::SurfaceRequest,4> requests{};
    for (int i = 0; i < 3; ++i) {
        const auto& floor = scene.brushes[i];
        const auto top = std::find_if(floor.faces.begin(), floor.faces.end(),
                                      [](const auto& f) { return f.inward.z() < -.99f; });
        ASSERT_NE(top, floor.faces.end());
        requests[i == 0 ? 0 : i + 1] = {&floor, int(top - floor.faces.begin()), 2, {}};
    }
    // The last tile is already cached. A sky polygon occupies the empty slot.
    ASSERT_TRUE(gpu.surface(*requests.back().brush, requests.back().faceIndex, 2));
    WalkLightmap firstFrame;
    for (bool on : {true,false}) {
        if (!on) {
            ASSERT_TRUE(cpu.toggle("green"));
            ASSERT_TRUE(gpu.toggle("green"));
        }
        gpu.sampleSurfaces(requests);
        EXPECT_TRUE(requests[1].result.colors.isEmpty());
        for (const auto& request : requests) {
            if (!request.brush) continue;
            const auto* expected = cpu.surface(*request.brush, request.faceIndex, 2);
            ASSERT_TRUE(expected);
            EXPECT_EQ(request.result.colors, expected->colors);
        }
        if (on) firstFrame = requests.back().result;
    }
    EXPECT_GT(firstFrame.sample(144,0).y(), requests.back().result.sample(144,0).y() + .5f);
    RecordProperty("hardwareRayQuery", gpu.hardwareShadows() ? "true" : "false");
}

TEST(WalkEntities, TargetedSpotHasAFalloffOutsideItsCone) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-160, -120, -16}, {160, 120, 0}, "FLOOR"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),
                                  {{"classname", "info_target"}, {"targetname", "aim"}, {"origin", "32 0 0"}}));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname", "light_spot"},
                                                     {"origin", "32 0 96"},
                                                     {"_light", "0 255 0 300"},
                                                     {"target", "aim"},
                                                     {"_cone", "15"},
                                                     {"_cone2", "25"}}));
    const auto scene = BrushScene::build(draft);
    const auto& floor = scene.brushes.first();
    const auto top = std::find_if(floor.faces.begin(), floor.faces.end(),
                                  [](const BrushSurface& f) { return f.inward.z() < -.99f; });
    ASSERT_NE(top, floor.faces.end());
    WalkLighting lights(draft, scene, {});
    const auto* tile = lights.surface(floor, int(top - floor.faces.begin()), 2);
    ASSERT_TRUE(tile);
    const auto center = tile->sample(32, 0), outside = tile->sample(112, 0);
    EXPECT_GT(center.y(), outside.y() + .5f);
    EXPECT_FLOAT_EQ(center.x(), outside.x());
}

TEST(WalkEntities, ButtonMovesBothPanelsAndTheirCollisionWithoutEditing) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int id = -1, button = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", id, button));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, id, 0, "speed", "80"},
                                       {PairAction::Append, id, 0, "wait", "-1"},
                                       {PairAction::Append, id, 0, "lip", "8"},
                                       {PairAction::Append, id, 0, "angle", "90"}}));
    const auto bytes = d.document().originalBytes();
    const auto revision = d.revision();
    const auto base = BrushScene::build(d);
    WalkEntities world(d, base);
    QVector3D eye{-50, 0, 36.02f};
    QVector3D velocity;
    EditorCamera camera;
    camera.eye = eye;
    camera.yaw = camera.pitch = 0;
    const auto closed = renderMap(world.scene(), camera, {160, 100}, {}, -1, -1);
    EXPECT_FALSE(world.use({-150, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
    ASSERT_TRUE(world.use(eye));
    ASSERT_TRUE(world.advance(eye, velocity, {}, false, 0.05f));
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
    for (int i = 0; i < base.brushes.size(); ++i) {
        if (base.brushes[i].entity != id)
            continue;
        EXPECT_NEAR(world.scene().brushes[i].low.y() - base.brushes[i].low.y(), 4, 0.001);
    }
    for (int i = 0; i < 120; ++i)
        world.advance(eye, velocity, {}, false, 0.05f);
    EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({0, 72, 36}));
    for (int i = 0; i < base.brushes.size(); ++i) {
        if (base.brushes[i].entity != id)
            continue;
        const auto& old = base.brushes[i];
        const auto& now = world.scene().brushes[i];
        EXPECT_NEAR(now.low.y() - old.low.y(), 72, 0.001);
        for (int f = 0; f < old.faces.size(); ++f) {
            const auto& a = old.faces[f];
            const auto& b = now.faces[f];
            const auto p = a.vertices.first(), q = b.vertices.first();
            EXPECT_NEAR(QVector3D::dotProduct(q, b.u) + b.shift.x(),
                        QVector3D::dotProduct(p, a.u) + a.shift.x(), 0.001);
            EXPECT_NEAR(b.distance, QVector3D::dotProduct(b.inward, q), 0.001);
        }
    }
    EXPECT_NE(closed, renderMap(world.scene(), camera, {160, 100}, {}, -1, -1));
    for (int i = 0; i < 20; ++i)
        world.advance(eye, velocity, {1, 0, 0}, false, 0.04f);
    EXPECT_GT(eye.x(), 16);
    EXPECT_EQ(d.revision(), revision);
    EXPECT_EQ(d.document().originalBytes(), bytes);
    EXPECT_TRUE(WalkEntities(d, base).scene().blocksCamera({0, 0, 36}));
    WalkEntities touching(d, base);
    eye = {-20.03125f, 0, 36.015f};
    velocity = {};
    ASSERT_TRUE(touching.use(eye));
    for (int i = 0; i < 100; ++i)
        touching.advance(eye, velocity, {1, 0, 0}, false, .01f);
    EXPECT_GT(eye.x(), 24);
}
TEST(WalkEntities, LiftReopensWhenClosingOnWalkerThenClosesAfterPassage) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, button = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, button));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "angle", "-1"},
                                       {PairAction::Append, door, 0, "speed", "200"},
                                       {PairAction::Append, door, 0, "wait", "0.2"}}));
    WalkEntities world(d, BrushScene::build(d));
    QVector3D eye{-50, 0, 36.02f};
    QVector3D velocity;
    auto tick = [&] { world.advance(eye, velocity, {}, false, 0.025f); };
    ASSERT_TRUE(world.use(eye));
    for (int i = 0; i < 20; ++i)
        tick();
    eye.setX(0);
    float lowest = 88;
    bool reversed = false;
    for (int i = 0; i < 50; ++i) {
        tick();
        EXPECT_FALSE(world.scene().blocksCamera(eye));
        for (const auto& panel : world.scene().brushes) {
            if (panel.entity != door)
                continue;
            lowest = std::min(lowest, panel.low.z());
            reversed |= panel.low.z() > lowest + 1;
        }
    }
    EXPECT_LT(lowest, 88);
    EXPECT_TRUE(reversed);
    eye.setX(60);
    for (int i = 0; i < 55; ++i)
        tick();
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
}
TEST(WalkEntities, WallShieldsButtonAndUnlinkedButtonDoesNotOpenDoor) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, button = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, button));
    ASSERT_TRUE(d.addBox({-80, 10, 0}, {-30, 14, 96}, "BRICK"));
    WalkEntities world(d, BrushScene::build(d));
    EXPECT_FALSE(world.use({-46, 0, 36}));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set, button, d.pairId(button, 1), "target", "other"}}));
    WalkEntities unlinked(d, BrushScene::build(d));
    EXPECT_FALSE(unlinked.use({-46, 19, 36}));
    EXPECT_TRUE(unlinked.scene().blocksCamera({0, 0, 36}));
}
TEST(WalkEntities, EnteringTriggerOpensDoorAndOnlyMultipleCanFireAgain) {
    for (QString type : {QString("trigger_once"), QString("trigger_multiple")}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, zone = -1;
        ASSERT_NO_FATAL_FAILURE(room(d, type, door, zone));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "wait", "0.2"},
                                           {PairAction::Append, door, 0, "speed", "320"}}));
        WalkEntities world(d, BrushScene::build(d));
        EXPECT_FALSE(world.scene().blocksCamera({-48, 0, 36}));
        QVector3D eye{-96, 0, 36.02f};
        QVector3D velocity;
        auto ticks = [&](int n, QVector3D dir = {}) {
            for (int i = 0; i < n; ++i)
                world.advance(eye, velocity, dir, false, 0.025f);
        };
        ticks(8);
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        ticks(6, {1, 0, 0});
        ticks(12);
        EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
        ticks(50);
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        ticks(12, {-1, 0, 0});
        ticks(16, {1, 0, 0});
        ticks(12);
        EXPECT_EQ(world.scene().blocksCamera({0, 0, 36}), type == "trigger_once");
    }
}
TEST(WalkEntities, RotatingPanelsUseOriginBrushForMeshTexturesAndCollision) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, button = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, button, true));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "speed", "90"},
                                       {PairAction::Append, door, 0, "origin", "100 200 300"}}));
    const auto base = BrushScene::build(d);
    WalkEntities world(d, base);
    ASSERT_EQ(world.scene().brushes.size(), base.brushes.size() - 1);
    const auto closed = world.scene();
    QVector3D eye{-50, 0, 36.02f};
    QVector3D velocity;
    ASSERT_TRUE(world.use(eye));
    for (int i = 0; i < 10; ++i)
        world.advance(eye, velocity, {}, false, 0.05f);
    EXPECT_TRUE(world.scene().blocksCamera({46, -6, 36}));
    EXPECT_FALSE(world.scene().blocksCamera({0, -30, 36}));
    for (int i = 0; i < 10; ++i)
        world.advance(eye, velocity, {}, false, 0.05f);
    EXPECT_TRUE(world.scene().blocksCamera({65, 40, 36}));
    EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
    for (int i = 0; i < closed.brushes.size(); ++i) {
        if (closed.brushes[i].entity != door)
            continue;
        for (int j = 0; j < closed.brushes[i].faces.size(); ++j) {
            const auto& a = closed.brushes[i].faces[j];
            const auto& b = world.scene().brushes[i].faces[j];
            for (int k = 0; k < a.vertices.size(); ++k) {
                const auto p = a.vertices[k], q = b.vertices[k];
                EXPECT_LT((q - QVector3D(40 - p.y(), 40 + p.x(), p.z())).length(), 0.002);
                EXPECT_NEAR(QVector3D::dotProduct(q, b.inward), b.distance, 0.002);
                EXPECT_NEAR(QVector3D::dotProduct(q, b.u) + b.shift.x(),
                            QVector3D::dotProduct(p, a.u) + a.shift.x(), 0.002);
                EXPECT_NEAR(QVector3D::dotProduct(q, b.v) + b.shift.y(),
                            QVector3D::dotProduct(p, a.v) + a.shift.y(), 0.002);
            }
        }
    }
}

TEST(WalkEntities, FastRotatingDoorCannotSweepThroughWalkerBetweenFrames) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, source, true));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "distance", "180"},
                                       {PairAction::Append, door, 0, "speed", "3600"},
                                       {PairAction::Append, door, 0, "wait", "0.05"}}));
    WalkEntities world(d, BrushScene::build(d));
    ASSERT_TRUE(world.use({-50, 0, 36}));
    QVector3D eye{60, 38, 36.02f};
    QVector3D velocity;
    auto tick = [&] { world.advance(eye, velocity, {}, false, 0.05f); };
    tick();
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
    eye.setX(-80);
    tick();
    EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({0, 95, 36}));
    eye.setX(60);
    tick();
    EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
    eye.setX(-80);
    tick();
    tick();
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
}

TEST(WalkEntities, ExplicitHingeHorizontalAxesAndReverseDirection) {
    for (int flags : {64, 128, 66, 130}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        ASSERT_TRUE(d.addBox({-4, 0, 0}, {4, 40, 60}, "PANEL"));
        auto bound = gams::fixtures::bindBrush(d, 0, 0, "func_door_rotating");
        ASSERT_TRUE(bound);
        const int door = bound.value().first;
        ASSERT_TRUE(d.addBox({-50, -2, 32}, {-48, 2, 38}, "SWITCH"));
        auto button = gams::fixtures::bindBrush(d, 0, 0, "func_button");
        ASSERT_TRUE(button);
        ASSERT_TRUE((DoorConnection{button.value().first, door}.apply(d, d.revision())));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "origin", "0 0 60"},
                                           {PairAction::Append, door, 0, "spawnflags", QString::number(flags)},
                                           {PairAction::Append, door, 0, "speed", "1800"}}));
        WalkEntities world(d, BrushScene::build(d));
        ASSERT_TRUE(world.use({-70, 0, 36}));
        QVector3D eye{-140, -140, 36};
        QVector3D velocity;
        world.advance(eye, velocity, {}, false, 0.05f);
        const auto& panel = world.scene().brushes.first();
        ASSERT_EQ(panel.entity, door);
        const auto center = (panel.low + panel.high) * 0.5f;
        const int sign = flags & 2 ? -1 : 1;
        const QVector3D expected =
            flags & 64 ? QVector3D(0, sign * 30, 60 + sign * 20) : QVector3D(-sign * 30, 20, 60);
        EXPECT_LT((center - expected).length(), 0.002);
    }
}

void insertRelay(MapDraft& d, int source, int door, const QString& delay, bool once = false,
                 std::optional<QString> managerDelay = {}) {
    auto relay = d.createPoint(d.revision(), {{"classname", "trigger_relay"}, {"origin", "96 96 36"},
                                              {"delay", delay}, {"spawnflags", once ? "1" : "0"}});
    ASSERT_TRUE(relay);
    ASSERT_TRUE((DoorConnection{source, relay.value()}.apply(d, d.revision(), managerDelay)));
    ASSERT_TRUE((DoorConnection{relay.value(), door}.apply(d, d.revision())));
}

TEST(WalkEntities, RelayStartsMotionOnlyAfterItsFractionalDelay) {
    for (QString delay : {"0.125", "0.14", "0"}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, button = -1;
        ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, button));
        ASSERT_NO_FATAL_FAILURE(insertRelay(d, button, door, delay));
        const auto scene = BrushScene::build(d);
        WalkEntities world(d, scene);
        QVector3D eye{-50, 0, 36.02f};
        QVector3D velocity;
        ASSERT_TRUE(world.use(eye));
        for (int frame = 1; frame <= 5; ++frame) {
            world.advance(eye, velocity, {}, false, 0.03125f);
            const float travel = std::max(0.f, frame * 0.03125f - delay.toFloat()) * 100;
            for (int i = 0; i < scene.brushes.size(); ++i)
                if (scene.brushes[i].entity == door)
                    EXPECT_NEAR(world.scene().brushes[i].low.y() - scene.brushes[i].low.y(), travel, 0.001);
        }
    }
}

TEST(WalkEntities, RelayQueuesEachPressAndResetsWithThePreview) {
    for (bool once : {false, true}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, button = -1;
        ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, button));
        ASSERT_NO_FATAL_FAILURE(insertRelay(d, button, door, "0.5", once));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "speed", "3200"},
                                           {PairAction::Append, door, 0, "wait", "0.08"}}));
        const auto scene = BrushScene::build(d);
        WalkEntities world(d, scene);
        QVector3D eye{-50, 0, 36.02f};
        QVector3D velocity;
        auto frames = [&](int count) {
            for (int i = 0; i < count; ++i)
                world.advance(eye, velocity, {}, false, 0.03125f);
        };
        ASSERT_TRUE(world.use(eye));
        frames(8);
        EXPECT_EQ(world.use(eye), !once);
        frames(8);
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        frames(2);
        EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
        frames(5);
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        frames(3);
        EXPECT_EQ(world.scene().blocksCamera({0, 0, 36}), once);

        world = WalkEntities(d, scene);
        ASSERT_TRUE(world.use(eye));
        frames(4);
        world = WalkEntities(d, scene);
        frames(18);
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        EXPECT_TRUE(world.use(eye));
    }
}

void addRotatingDoor(MapDraft& d, int x, int& leaf) {
    ASSERT_TRUE(d.addBox({double(x - 4), -40, 0}, {double(x + 4), 40, 88}, "LEAF"));
    auto rotating = gams::fixtures::bindBrush(d, 0, 1, "func_door_rotating");
    ASSERT_TRUE(rotating);
    leaf = rotating.value().first;
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, leaf, 0, "origin", QString("%1 40 44").arg(x)}}));
}
void connectTwoDoors(MapDraft& d, int source, int slidingDoor,
                     QString slidingDelay = "0.25", QString rotatingDelay = "1.5",
                     std::optional<QString> relayDelay = {}) {
    int leaf = -1;
    ASSERT_NO_FATAL_FAILURE(addRotatingDoor(d, 64, leaf));
    auto manager = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "80 80 36"}});
    ASSERT_TRUE(manager);
    ASSERT_TRUE((DoorConnection{source, manager.value()}.apply(d, d.revision())));
    // Deliberately connect the later output first: its delay is measured from activation.
    if (relayDelay) {
        ASSERT_NO_FATAL_FAILURE(insertRelay(d, manager.value(), leaf, *relayDelay, false, rotatingDelay));
    } else {
        ASSERT_TRUE((DoorConnection{manager.value(), leaf}.apply(d, d.revision(), rotatingDelay)));
    }
    ASSERT_TRUE((DoorConnection{manager.value(), slidingDoor}.apply(d, d.revision(), slidingDelay)));
}

TEST(WalkEntities, ManagerSchedulesSlidingAndRotatingDoorsFromOneActivation) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, source));
    ASSERT_NO_FATAL_FAILURE(connectTwoDoors(d, source, door));
    // Reparse exactly the MAP bytes that would be saved, without compiling a BSP.
    MapDraft saved(MapDocument::parse(d.document().originalBytes()).value());
    const auto scene = BrushScene::build(saved);
    WalkEntities world(saved, scene);
    QVector3D eye{-50, 0, 36.02f};
    QVector3D velocity;
    auto ticks = [&](int count) {
        for (int i = 0; i < count; ++i)
            world.advance(eye, velocity, {}, false, 0.03125f);
    };
    ASSERT_TRUE(world.use(eye));
    ticks(8);
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
    ticks(30);
    EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({64, 0, 36}));
    EXPECT_FALSE(world.use(eye)); // An ordinary manager finishes its schedule before accepting another use.
    ticks(10);
    auto leaf = [&](const BrushScene& s) -> const SceneBrush& { return s.brushes.last(); };
    EXPECT_EQ(leaf(world.scene()).high, leaf(scene).high);
    ticks(1);
    EXPECT_GT(leaf(world.scene()).high.x(), leaf(scene).high.x());
    ticks(30);
    EXPECT_FALSE(world.scene().blocksCamera({64, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({104, 40, 36}));
    EXPECT_TRUE(world.use(eye));
    world = WalkEntities(saved, scene);
    ticks(84);
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({64, 0, 36}));
}

TEST(WalkEntities, ThreadedManagerAcceptsAnotherUseAndFiresEqualDelaysTogether) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, source));
    ASSERT_NO_FATAL_FAILURE(connectTwoDoors(d, source, door));
    int manager = -1;
    for (int row = 0; row < d.document().entities().size(); ++row) {
        int id = d.entityIdAt(row);
        if (d.firstValue(id, "classname") == "multi_manager")
            manager = id;
    }
    ASSERT_GE(manager, 0);
    const auto outputs = managerOutputs(d, manager);
    ASSERT_EQ(outputs.size(), 2);
    const auto& leaf = outputs.first();
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set, manager, d.pairId(manager, leaf.row), leaf.key + "#1", "0.25"},
                                       {PairAction::Append, manager, 0, "spawnflags", "1"}}));
    const auto scene = BrushScene::build(d);
    WalkEntities world(d, scene);
    QVector3D eye{-50, 0, 36.02f};
    QVector3D velocity;
    auto tick = [&] { world.advance(eye, velocity, {}, false, 0.03125f); };
    ASSERT_TRUE(world.use(eye));
    tick();
    ASSERT_TRUE(world.use(eye));
    for (int i = 1; i < 8; ++i)
        tick();
    auto unchanged = [&](int id) {
        for (int i = 0; i < scene.brushes.size(); ++i)
            if (scene.brushes[i].entity == id && scene.brushes[i].high != world.scene().brushes[i].high)
                return false;
        return true;
    };
    const int rotatingDoor = scene.brushes.last().entity;
    EXPECT_TRUE(unchanged(door));
    EXPECT_TRUE(unchanged(rotatingDoor));
    tick();
    EXPECT_FALSE(unchanged(door));
    EXPECT_FALSE(unchanged(rotatingDoor));
}

void connectTwoButtons(MapDraft& d, int nearDoorButton, int door) {
    auto gate = d.createPoint(d.revision(), {{"classname", "multisource"}, {"origin", "96 96 36"}});
    ASSERT_TRUE(gate);
    ASSERT_TRUE(d.addBox({-100, 20, 24}, {-92, 28, 40}, "BUTTON_BASE"));
    ASSERT_TRUE(d.addBox({-100, 20, 40}, {-92, 28, 48}, "BUTTON_TOP"));
    auto spawnButton = d.convertBrushes({{0, 1}, {0, 2}}, "func_button");
    ASSERT_TRUE(spawnButton);
    ASSERT_TRUE((DoorConnection{gate.value(), door}.apply(d, d.revision())));
    ASSERT_TRUE((DoorConnection{nearDoorButton, gate.value()}.apply(d, d.revision())));
    ASSERT_TRUE((DoorConnection{spawnButton.value().cbegin()->first, gate.value()}.apply(d, d.revision())));
}

TEST(WalkEntities, MultisourceTracksEachButtonIndependentlyAndResetsOnF5) {
    const QVector3D spawn{-96, 0, 36.02f}, nearDoor{-24, 0, 36.02f};
    for (bool rotating : {false, true}) {
        MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, button = -1;
        ASSERT_NO_FATAL_FAILURE(room(draft, "func_button", door, button, rotating));
        ASSERT_NO_FATAL_FAILURE(connectTwoButtons(draft, button, door));
        MapDraft saved(MapDocument::parse(draft.document().originalBytes()).value());
        const auto scene = BrushScene::build(saved);
        WalkEntities world(saved, scene);
        auto settle = [&] {
            auto eye = spawn;
            QVector3D velocity;
            for (int i = 0; i < 40; ++i)
                world.advance(eye, velocity, {}, false, 0.03125f);
        };
        QString progress;
        const auto first = rotating ? spawn : nearDoor;
        const auto second = rotating ? nearDoor : spawn;
        ASSERT_TRUE(world.use(first, &progress));
        EXPECT_TRUE(progress.contains("1/2"));
        settle();
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        ASSERT_TRUE(world.use(first, &progress));
        EXPECT_TRUE(progress.contains("0/2"));
        ASSERT_TRUE(world.use(second, &progress));
        EXPECT_TRUE(progress.contains("1/2"));
        settle();
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        ASSERT_TRUE(world.use(first, &progress));
        EXPECT_TRUE(progress.contains("2/2"));
        settle();
        EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
        world = WalkEntities(saved, scene);
        ASSERT_TRUE(world.use(second, &progress));
        EXPECT_TRUE(progress.contains("1/2"));
        settle();
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
    }
}

void insertCounter(MapDraft& d, int source, int door, int threshold) {
    auto counter = d.createPoint(d.revision(), {{"classname", "trigger_counter"}, {"origin", "80 80 36"}});
    ASSERT_TRUE(counter);
    ASSERT_TRUE(setTriggerCounterCount(d, d.revision(), counter.value(), threshold));
    ASSERT_TRUE((DoorConnection{source, counter.value()}.apply(d, d.revision())));
    ASSERT_TRUE((DoorConnection{counter.value(), door}.apply(d, d.revision())));
}

TEST(WalkEntities, CounterOpensOnNthSignalOnceAndResetsOnNewSession) {
    for (int required : {1, 2, 3, 5}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, source = -1;
        ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, source));
        ASSERT_NO_FATAL_FAILURE(insertCounter(d, source, door, required));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "wait", "0.25"},
                                           {PairAction::Append, door, 0, "speed", "500"}}));
        MapDraft saved(MapDocument::parse(d.document().originalBytes()).value());
        const auto scene = BrushScene::build(saved);
        WalkEntities world(saved, scene);
        QVector3D eye{-50, 0, 36.02f};
        auto tick = [&](int frames) {
            QVector3D velocity;
            for (int i = 0; i < frames; ++i)
                world.advance(eye, velocity, {}, false, 0.025f);
        };
        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 1; i <= required; ++i) {
                QString feedback;
                ASSERT_TRUE(world.use(eye, &feedback));
                EXPECT_TRUE(feedback.contains(QString("%1/%2").arg(i).arg(required)));
                tick(8);
                EXPECT_EQ(world.scene().blocksCamera({0, 0, 36}), i < required);
            }
            tick(30);
            EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
            for (int i = 0; i < required; ++i)
                EXPECT_FALSE(world.use(eye));
            tick(8);
            EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
            world = WalkEntities(saved, scene);
        }
    }
}

TEST(WalkEntities, CounterCountsZoneEntriesRatherThanFrames) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "trigger_multiple", door, source));
    ASSERT_NO_FATAL_FAILURE(insertCounter(d, source, door, 3));
    WalkEntities world(d, BrushScene::build(d));
    QVector3D velocity;
    for (int visit = 1; visit <= 3; ++visit) {
        QVector3D eye{-48, 0, 36.02f};
        for (int frame = 0; frame < 40; ++frame)
            world.advance(eye, velocity, {}, false, 0.025f);
        EXPECT_EQ(world.scene().blocksCamera({0, 0, 36}), visit < 3);
        eye.setX(-100);
        world.advance(eye, velocity, {}, false, 0.025f);
    }
}

TEST(WalkEntities, AutoTimesDoorFromEntryOncePerSession) {
    for (bool rotating : {false, true}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, source = -1;
        ASSERT_NO_FATAL_FAILURE(room(d, "trigger_auto", door, source, rotating));
        ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, "2"));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "wait", "1"}}));
        MapDraft saved(MapDocument::parse(d.document().originalBytes()).value());
        const auto closed = BrushScene::build(saved);
        WalkEntities world(saved, closed);
        const auto atRest = world.scene();
        auto eye = QVector3D(-96, 0, 36.02f);
        QVector3D velocity;
        auto frames = [&](int count) {
            for (int i = 0; i < count; ++i)
                world.advance(eye, velocity, {}, false, 0.03125f);
        };
        auto doorMoved = [&] {
            for (int i = 0; i < atRest.brushes.size(); ++i)
                if (world.scene().brushes[i].high != atRest.brushes[i].high)
                    return true;
            return false;
        };
        frames(48);
        EXPECT_FALSE(doorMoved());
        world = WalkEntities(saved, closed);
        frames(64);
        EXPECT_FALSE(doorMoved());
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        frames(1);
        EXPECT_TRUE(doorMoved());
        frames(31);
        EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
        frames(200);
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        EXPECT_FALSE(doorMoved());
    }
}

TEST(WalkEntities, AutoSupportsMissingAndFractionalDelay) {
    for (QString delay : {"", "0.14"}) {
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, source = -1;
        ASSERT_NO_FATAL_FAILURE(room(d, "trigger_auto", door, source));
        if (!delay.isEmpty())
            ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, delay));
        const auto scene = BrushScene::build(d);
        WalkEntities world(d, scene);
        QVector3D eye{-96, 0, 36.02f};
        QVector3D velocity;
        for (int frame = 1; frame <= 6; ++frame) {
            world.advance(eye, velocity, {}, false, 0.03125f);
            const float travel = 100 * std::max(0.f, frame * 0.03125f - delay.toFloat());
            for (int i = 0; i < scene.brushes.size(); ++i)
                if (scene.brushes[i].entity == door)
                    EXPECT_NEAR(world.scene().brushes[i].high.y() - scene.brushes[i].high.y(), travel, 0.001);
        }
    }
}

void checkAutoManagerTiming(QString outputDelay, std::optional<QString> relayDelay = {}) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int slide = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "trigger_auto", slide, source));
    ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, "2"));
    ASSERT_NO_FATAL_FAILURE(connectTwoDoors(d, source, slide, "0", outputDelay, relayDelay));
    MapDraft saved(MapDocument::parse(d.document().originalBytes()).value());
    const auto scene = BrushScene::build(saved);
    WalkEntities world(saved, scene);
    const auto rest = world.scene();
    auto eye = QVector3D(-96, 0, 36.02f);
    QVector3D velocity;
    auto ticks = [&](int n) {
        for (int i = 0; i < n; ++i)
            world.advance(eye, velocity, {}, false, 0.03125f);
    };
    // Leave while the second door is still waiting, then start a fresh session.
    ticks(80);
    world = WalkEntities(saved, scene);
    ticks(64);
    for (int i = 0; i < rest.brushes.size(); ++i)
        EXPECT_EQ(world.scene().brushes[i].high, rest.brushes[i].high);
    EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({64, 0, 36}));
    ticks(1);
    for (int i = 0; i < rest.brushes.size(); ++i)
        if (rest.brushes[i].entity == slide)
            EXPECT_NEAR(world.scene().brushes[i].high.y() - rest.brushes[i].high.y(), 3.125, 0.001);
    ticks(31);
    EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
    EXPECT_TRUE(world.scene().blocksCamera({64, 0, 36}));
    EXPECT_EQ(world.scene().brushes.last().high, rest.brushes.last().high);
    ticks(1);
    EXPECT_GT(world.scene().brushes.last().high.x(), rest.brushes.last().high.x());
    ticks(32);
    EXPECT_FALSE(world.scene().blocksCamera({64, 0, 36}));
}
TEST(WalkEntities, AutoManagerStartsOutputDelaysAtDeliveryAndResetsOnReentry) {
    checkAutoManagerTiming("1");
}
TEST(WalkEntities, AutoManagerTriggersRelayAtOutputTimeAndResetsPendingDoorOnReentry) {
    checkAutoManagerTiming("0", "1");
    checkAutoManagerTiming("0.25", "0.75");
}

TEST(WalkEntities, AutoManagerCanDeliverBothStagesWithinOneFrame) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int slide = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "trigger_auto", slide, source));
    ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, "0.015625"));
    ASSERT_NO_FATAL_FAILURE(connectTwoDoors(d, source, slide, "0.0078125", "0"));
    const auto scene = BrushScene::build(d);
    WalkEntities world(d, scene);
    auto eye = QVector3D(-96, 0, 36.02f);
    QVector3D velocity;
    world.advance(eye, velocity, {}, false, 0.03125f);
    for (int i = 0; i < scene.brushes.size(); ++i)
        if (scene.brushes[i].entity == slide)
            EXPECT_NEAR(world.scene().brushes[i].high.y() - scene.brushes[i].high.y(), 0.78125, 0.001);
    EXPECT_GT(world.scene().brushes.last().high.x(), scene.brushes.last().high.x());
}

enum class ManagerLink { ViaRelay, Direct };
void connectThreeDoors(MapDraft& d, int source, int slidingDoor, ManagerLink link) {
    auto first = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "80 80 36"}});
    auto second = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "128 80 36"}});
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    int nearDoor = -1, farDoor = -1;
    ASSERT_NO_FATAL_FAILURE(addRotatingDoor(d, 64, nearDoor));
    ASSERT_NO_FATAL_FAILURE(addRotatingDoor(d, 128, farDoor));
    ASSERT_TRUE((DoorConnection{source, first.value()}.apply(d, d.revision())));
    ASSERT_TRUE((DoorConnection{first.value(), slidingDoor}.apply(d, d.revision(), "0")));
    ASSERT_TRUE((DoorConnection{second.value(), farDoor}.apply(d, d.revision(), "1")));
    ASSERT_TRUE((DoorConnection{second.value(), nearDoor}.apply(d, d.revision(), "0")));
    if (link == ManagerLink::Direct) {
        ASSERT_TRUE((DoorConnection{first.value(), second.value()}.apply(d, d.revision(), "1")));
    } else {
        ASSERT_NO_FATAL_FAILURE(insertRelay(d, first.value(), second.value(), "1"));
    }
}
void checkThreeDoorTiming(ManagerLink link) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int slide = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "trigger_auto", slide, source));
    ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, "2"));
    ASSERT_NO_FATAL_FAILURE(connectThreeDoors(d, source, slide, link));
    MapDraft saved(MapDocument::parse(d.document().originalBytes()).value());
    const auto rest = BrushScene::build(saved);
    WalkEntities world(saved, rest);
    QVector3D eye{-96, 0, 36.02f};
    QVector3D velocity;
    auto ticks = [&](int n) {
        for (int i = 0; i < n; ++i)
            world.advance(eye, velocity, {}, false, 0.03125f);
    };
    ticks(112); // Exit while the second manager still has a pending output.
    world = WalkEntities(saved, rest);
    ticks(64);
    for (int x : {0, 64, 128}) {
        SCOPED_TRACE(x);
        const auto& closed = world.scene().brushes;
        bool found = false;
        for (int i = 0; i < rest.brushes.size(); ++i) {
            if (rest.brushes[i].high.x() == x + 4) {
                EXPECT_EQ(closed[i].high, rest.brushes[i].high);
                found = true;
            }
        }
        ASSERT_TRUE(found);
        EXPECT_TRUE(world.scene().blocksCamera({float(x), 0, 36}));
        ticks(1);
        for (int i = 0; i < rest.brushes.size(); ++i)
            if (rest.brushes[i].high.x() == x + 4)
                EXPECT_NE(world.scene().brushes[i].high, rest.brushes[i].high);
        ticks(31);
        EXPECT_FALSE(world.scene().blocksCamera({float(x), 0, 36}));
    }
}
TEST(WalkEntities, RelayStartsSecondManagerAtDeliveryAndResetsOnReentry) {
    checkThreeDoorTiming(ManagerLink::ViaRelay);
}
TEST(WalkEntities, DirectManagerLinkStartsAtDeliveryAndResetsOnReentry) {
    checkThreeDoorTiming(ManagerLink::Direct);
}
void checkImmediateManagerLoop(ManagerLink link) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, button = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "func_button", door, button));
    auto manager = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "96 80 36"}});
    ASSERT_TRUE(manager);
    ASSERT_TRUE((DoorConnection{button, manager.value()}.apply(d, d.revision())));
    int outputManager = manager.value();
    if (link == ManagerLink::Direct) {
        auto second = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "128 80 36"}});
        ASSERT_TRUE(second);
        ASSERT_TRUE((DoorConnection{manager.value(), second.value()}.apply(d, d.revision(), "0")));
        ASSERT_TRUE((DoorConnection{second.value(), manager.value()}.apply(d, d.revision(), "0")));
        outputManager = second.value();
    } else {
        ASSERT_NO_FATAL_FAILURE(insertRelay(d, manager.value(), manager.value(), "0"));
    }
    ASSERT_TRUE((DoorConnection{outputManager, door}.apply(d, d.revision(), "0")));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "wait", "0.25"}}));
    WalkEntities world(d, BrushScene::build(d));
    QVector3D eye{-50, 0, 36.02f};
    QVector3D velocity;
    for (int press = 0; press < 2; ++press) {
        EXPECT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        ASSERT_TRUE(world.use(eye));
        for (int step = 0; step < 32; ++step)
            world.advance(eye, velocity, {}, false, 0.03125f);
        EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
        for (int step = 0; step < 64; ++step)
            world.advance(eye, velocity, {}, false, 0.03125f);
    }
}
TEST(WalkEntities, ImmediateRelayManagerLoopLeavesOtherOutputsAndLaterUsesActive) {
    checkImmediateManagerLoop(ManagerLink::ViaRelay);
}
TEST(WalkEntities, ImmediateDirectManagerLinkLoopLeavesDoorAndIndependentActivationsWorking) {
    checkImmediateManagerLoop(ManagerLink::Direct);
}

void connectManagersToMultisource(MapDraft& d, int source, int door, bool repeatFirst = false) {
    auto first = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "64 96 36"}});
    auto second = d.createPoint(d.revision(), {{"classname", "multi_manager"}, {"origin", "96 96 36"}});
    auto gate = d.createPoint(d.revision(), {{"classname", "multisource"}, {"origin", "128 96 36"}});
    ASSERT_TRUE(first);
    ASSERT_TRUE(second);
    ASSERT_TRUE(gate);
    ASSERT_TRUE((DoorConnection{source, first.value()}.apply(d, d.revision())));
    ASSERT_TRUE((DoorConnection{first.value(), second.value()}.apply(d, d.revision(), "0")));
    ASSERT_TRUE((DoorConnection{first.value(), gate.value()}.apply(d, d.revision(), "0")));
    ASSERT_TRUE((DoorConnection{second.value(), gate.value()}.apply(d, d.revision(), "1")));
    ASSERT_TRUE((DoorConnection{gate.value(), door}.apply(d, d.revision())));
    if (repeatFirst) {
        const QString name = d.firstValue(gate.value(), "targetname");
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, first.value(), 0, name + "#1", "0.5"},
                                          {PairAction::Append, first.value(), 0, name + "#2", "1.5"}}));
    }
}
TEST(WalkEntities, ManagerMultisourceTracksEachSenderAcrossDelayedOutputsAndReentry) {
    for (bool repeatFirst : {false, true}) {
        SCOPED_TRACE(repeatFirst);
        MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
        int door = -1, source = -1;
        ASSERT_NO_FATAL_FAILURE(room(d, "trigger_auto", door, source, true));
        ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, "2"));
        ASSERT_NO_FATAL_FAILURE(connectManagersToMultisource(d, source, door, repeatFirst));
        MapDraft saved(MapDocument::parse(d.document().originalBytes()).value());
        const auto scene = BrushScene::build(saved);
        WalkEntities world(saved, scene);
        const auto closed = world.scene().brushes.last().high;
        QVector3D eye{-96, 0, 36.02f};
        QVector3D velocity;
        auto tick = [&] { world.advance(eye, velocity, {}, false, 0.03125f); };
        for (int i = 0; i < 72; ++i)
            tick();
        world = WalkEntities(saved, scene); // Leave with A on and B still pending.
        // Optional repeated outputs switch A off at 2.5 and back on at 3.5.
        const int openingTick = repeatFirst ? 112 : 96;
        for (int i = 0; i < openingTick; ++i) {
            tick();
            ASSERT_EQ(world.scene().brushes.last().high, closed);
            ASSERT_TRUE(world.scene().blocksCamera({0, 0, 36}));
        }
        tick();
        EXPECT_NE(world.scene().brushes.last().high, closed);
        for (int i = 0; i < 32; ++i)
            tick();
        EXPECT_FALSE(world.scene().blocksCamera({0, 0, 36}));
        EXPECT_TRUE(world.scene().blocksCamera({65, 40, 36}));
    }
}

TEST(WalkEntities, HeldForwardAtTwoInputRotatingDoorPassesFromEitherSide) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    int door = -1, source = -1;
    ASSERT_NO_FATAL_FAILURE(room(d, "trigger_auto", door, source, true));
    ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, "2"));
    ASSERT_NO_FATAL_FAILURE(connectManagersToMultisource(d, source, door));
    for (const int flags : {0, 2, 16}) {
        SCOPED_TRACE(flags);
        if (flags)
            ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "spawnflags", QString::number(flags)}}));
        for (const int forward : {1, -1}) {
            SCOPED_TRACE(forward);
            WalkEntities world(d, BrushScene::build(d));
            QVector3D eye{-96.f * forward, 0, 36.02f};
            const QVector3D direction{float(forward), 0, 0};
            const auto closed = world.scene().brushes.last().high;
            QVector3D velocity;
            for (int tick = 1; tick <= 144; ++tick) {
                world.advance(eye, velocity, direction, false, 1.f / 32);
                ASSERT_FALSE(world.scene().blocksCamera(eye));
                if (tick >= 64 && tick <= 96) {
                    EXPECT_NEAR(eye.x() * forward, -20, 1);
                    EXPECT_EQ(world.scene().brushes.last().high, closed);
                }
            }
            if (flags == 16 && forward == -1)
                EXPECT_NEAR(eye.x() * forward, -20, 1); // Standing in a one-way leaf's path.
            else
                EXPECT_GT(eye.x() * forward, 24);
        }
        if (flags)
            ASSERT_TRUE(d.undo());
    }
}

enum class Controller { Direct, Relay, Manager, Multisource, Counter, Auto, AutoManager, AutoManagerRelay, TwoManagers,
                        ManagerMultisource };
void f5Walkthrough(bool rotating, Controller controller = Controller::Direct, ManagerLink link = ManagerLink::ViaRelay) {
    // Keep the scripted heading independent of the desktop cursor. Mouse turning has its own UI test.
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.setValue("editor/navigation/walkMouseLook", false);
    const bool autoManager = controller == Controller::AutoManager || controller == Controller::AutoManagerRelay ||
                             controller == Controller::TwoManagers;
    const bool automatic = controller == Controller::Auto || autoManager || controller == Controller::ManagerMultisource;
    for (bool use : {true, false}) {
        if ((controller == Controller::Multisource || controller == Controller::Counter || automatic) && !use)
            continue;
        Window w;
        w.show();
        w.activateWindow();
        QApplication::processEvents();
        auto* editor = static_cast<MapEditor*>(w.centralWidget());
        auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
        auto& d = *studio->activeDraft();
        int door = -1, source = -1;
        const auto activator = automatic ? "trigger_auto" : use ? "func_button" : "trigger_once";
        ASSERT_NO_FATAL_FAILURE(room(d, activator, door, source, rotating));
        if (automatic)
            ASSERT_TRUE(setTriggerAutoDelay(d, d.revision(), source, "2"));
        if (controller == Controller::AutoManager)
            ASSERT_NO_FATAL_FAILURE(connectTwoDoors(d, source, door, "0", "1"));
        if (controller == Controller::AutoManagerRelay)
            ASSERT_NO_FATAL_FAILURE(connectTwoDoors(d, source, door, "0", "0", "1"));
        if (controller == Controller::TwoManagers)
            ASSERT_NO_FATAL_FAILURE(connectThreeDoors(d, source, door, link));
        if (controller == Controller::Relay)
            ASSERT_NO_FATAL_FAILURE(insertRelay(d, source, door, "0.5"));
        if (controller == Controller::Manager)
            ASSERT_NO_FATAL_FAILURE(connectTwoDoors(d, source, door));
        if (controller == Controller::Multisource)
            ASSERT_NO_FATAL_FAILURE(connectTwoButtons(d, source, door));
        if (controller == Controller::ManagerMultisource) {
            ASSERT_NO_FATAL_FAILURE(connectManagersToMultisource(d, source, door));
            // The resting leaf's configured swing points toward this entrance.
            ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, door, 0, "spawnflags", "2"}}));
        }
        if (controller == Controller::Counter)
            ASSERT_NO_FATAL_FAILURE(insertCounter(d, source, door, 3));
        studio->refreshDraft();
        editor->frame();
        const auto before = d.document().originalBytes();
        auto rev = d.revision();
        auto* top = editor->findChild<QWidget*>("topView");
        auto* camera = editor->findChild<QWidget*>("cameraView");
        const bool straightAhead = controller == Controller::ManagerMultisource;
        if (straightAhead) {
            const auto from = camera->rect().center();
            const auto to = from + QPoint(129, 0); // Turn 45 degrees toward the door.
            QTest::mousePress(camera, Qt::RightButton, {}, from);
            QTest::mouseMove(camera, to);
            QTest::mouseRelease(camera, Qt::RightButton, {}, to);
        }
        QElapsedTimer sinceF5;
        sinceF5.start();
        QTest::keyClick(top, Qt::Key_F5);
        ASSERT_TRUE(editor->walkingPosition());
        if (controller == Controller::Multisource)
            QTest::keyClick(camera, Qt::Key_E); // First button beside the spawn point.
        // The head-on case holds W alone. Other rooms use W + D at the default 45 degree heading.
        QTest::keyPress(camera, Qt::Key_W);
        if (!straightAhead)
            QTest::keyPress(camera, Qt::Key_D);
        if (use) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->x() > -22; }, 3000));
            QTest::qWait(150);
            EXPECT_LT(editor->walkingPosition()->x(), -14);
            if (straightAhead) {
                const auto remaining = 2200 - sinceF5.elapsed();
                if (remaining > 0)
                    QTest::qWait(int(remaining));
                EXPECT_NEAR(editor->walkingPosition()->x(), -20, 1);
            }
            if (controller == Controller::Counter) {
                for (int i = 0; i < 2; ++i) {
                    QTest::keyClick(camera, Qt::Key_E);
                    QKeyEvent repeat(QEvent::KeyPress, Qt::Key_E, Qt::NoModifier, "e", true);
                    QApplication::sendEvent(camera, &repeat);
                    QTest::qWait(650);
                    EXPECT_LT(editor->walkingPosition()->x(), -14);
                }
            }
            if (!automatic)
                QTest::keyClick(camera, Qt::Key_E);
        }
        ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->x() > 24; }, 3500))
            << "Walker X = " << editor->walkingPosition()->x();
        if (controller == Controller::Manager || autoManager) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->x() > 42; }, 1500));
            QTest::qWait(100);
            EXPECT_LT(editor->walkingPosition()->x(), 50);
            ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->x() > 88; }, 3500));
        }
        if (controller == Controller::TwoManagers)
            ASSERT_TRUE(QTest::qWaitFor([&] { return editor->walkingPosition()->x() > 148; }, 3500));
        QTest::keyRelease(camera, Qt::Key_W);
        if (!straightAhead)
            QTest::keyRelease(camera, Qt::Key_D);
        QTest::keyClick(camera, Qt::Key_Escape);
        EXPECT_FALSE(editor->walkingPosition());
        EXPECT_EQ(d.revision(), rev);
        EXPECT_EQ(d.document().originalBytes(), before);
        EXPECT_FALSE(w.busy());
    }
}
TEST(WalkEntities, F5OpensWithEOrTouchAndWalksThroughWithoutBuild) { f5Walkthrough(false); }
TEST(WalkEntities, F5RotatingDoorOpensWithEOrTouchAndWalksThroughWithoutBuild) { f5Walkthrough(true); }
TEST(WalkEntities, F5RelayOpensBothDoorsFromButtonOrTriggerWithoutBuild) {
    f5Walkthrough(false, Controller::Relay);
    f5Walkthrough(true, Controller::Relay);
}
TEST(WalkEntities, F5ManagerOpensTwoDoorsInSequenceFromButtonOrTrigger) {
    f5Walkthrough(false, Controller::Manager);
}
TEST(WalkEntities, F5RequiresBothButtonsBeforeWalkingThroughEitherDoorType) {
    f5Walkthrough(false, Controller::Multisource);
    f5Walkthrough(true, Controller::Multisource);
}
TEST(WalkEntities, F5CounterNeedsThreeEPressesBeforePassingEitherDoorType) {
    f5Walkthrough(false, Controller::Counter);
    f5Walkthrough(true, Controller::Counter);
}
TEST(WalkEntities, F5AutoOpensSlidingAndRotatingDoorsWithoutButtonOrBuild) {
    f5Walkthrough(false, Controller::Auto);
    f5Walkthrough(true, Controller::Auto);
}
TEST(WalkEntities, F5AutoManagerWalksPastTwoDoorsWithoutButtonOrBuild) {
    f5Walkthrough(false, Controller::AutoManager);
}
TEST(WalkEntities, F5AutoManagerRelayWalksPastTwoDoorsWithoutButtonOrBuild) {
    f5Walkthrough(false, Controller::AutoManagerRelay);
}
TEST(WalkEntities, F5RelayStartsSecondManagerAndWalkerPassesThreeDoorsWithoutUse) {
    f5Walkthrough(false, Controller::TwoManagers);
}
TEST(WalkEntities, F5DirectManagerLinkOpensThreeDoorsWithoutUse) {
    f5Walkthrough(false, Controller::TwoManagers, ManagerLink::Direct);
}
TEST(WalkEntities, F5ManagerMultisourceOpensRotatingDoorWithoutUse) {
    f5Walkthrough(true, Controller::ManagerMultisource);
}
} // namespace
} // namespace gams
