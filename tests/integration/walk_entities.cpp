#include "apps/desktop/walk_entities.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QProcess>
#include <QElapsedTimer>
#include <QFile>
#include <QtMath>
#include <QKeyEvent>
#include <QTest>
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
        auto control = d.convertBrush(0, 1, activator);
        ASSERT_TRUE(control);
        source = control.value().first;
    }
    auto link = DoorConnection{source, door}.apply(d, d.revision());
    ASSERT_TRUE(link);
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname", "info_player_start"}, {"origin", "-96 0 36.02"}}));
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
            scene.advanceWalker(state, pos, vel, forward * row[3].toFloat() + right * row[4].toFloat(),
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
    floor.advanceWalker(state, pos, velocity, {}, true, .01f);
    const float jump = velocity.z();
    EXPECT_GT(jump, 250.f);
    EXPECT_FLOAT_EQ(velocity.x(), 500.f);
    EXPECT_FLOAT_EQ(state.staminaMs, 0.f);
    for (int i = 0; i < 100 && !state.grounded; ++i)
        floor.advanceWalker(state, pos, velocity, {}, false, .01f);
    ASSERT_TRUE(state.grounded);
    velocity.setX(600);
    floor.advanceWalker(state, pos, velocity, {}, true, .01f);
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
        floor.advanceWalker(brake, a, va, {-1,0,0}, false, .01f);
        floor.advanceWalker(coast, b, vb, {}, false, .01f);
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
            scene.advanceWalker(player, pos, vel, {1,0,0}, false, .01f);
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
    scene.advanceWalker(player, pos, vel, {}, false, .01f);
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
        scene.advanceWalker(player, pos, velocity, {}, false, .05f);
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
    auto scene = BrushScene::build(draft);
    for (int i=0; i<1024; ++i) {
        SceneBrush far{0,i+5};
        far.low = {float(i-512),512,0};
        far.high = far.low + QVector3D(1,32,128);
        scene.brushes.append(far);
    }
    for (float sign : {-1.f,1.f}) {
        WalkEntities world(draft,scene);
        ASSERT_EQ(world.scene().brushes.size(),scene.brushes.size());
        WalkerState state;
        QVector3D pos{0,0,64}, velocity{2000*sign,100,0};
        auto expected = pos, speed = velocity;
        for (int tick=0; tick<180; ++tick) {
            SCOPED_TRACE(tick);
            const QVector3D wish{(tick/30)%2 ? sign : -sign,0,0};
            const bool jump = tick==100, duck = tick>=32 && tick<90;
            const float dt = tick ? .01f : .05f;
            scene.advanceWalker(state,expected,speed,wish,jump,dt,false,250,10,duck);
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
            scene.advanceWalker(walker, pos, velocity, {forward ? 1.f : -1.f,0,0},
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
    const auto trigger = draft.convertBrush(0, 1, "trigger_once");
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
    auto button = draft.convertBrush(0, 1, "func_button");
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
        auto bound = d.convertBrush(0, 0, "func_door_rotating");
        ASSERT_TRUE(bound);
        const int door = bound.value().first;
        ASSERT_TRUE(d.addBox({-50, -2, 32}, {-48, 2, 38}, "SWITCH"));
        auto button = d.convertBrush(0, 0, "func_button");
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
    auto rotating = d.convertBrush(0, 1, "func_door_rotating");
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
