#include "services/compiler/player_clearance.h"
#include "core/map_core/draft.h"
#include "services/compiler/map_diagnostics.h"
#include <gtest/gtest.h>
namespace gams {
namespace {
MapDraft emptyWorld() { return MapDraft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value()); }

TEST(SelectedBrush, LocalChecksPreserveSourceIndicesAndRejectBrokenPlanes) {
    auto draft = emptyWorld();
    ASSERT_TRUE(draft.addBox({0,0,0},{64,64,64},"GRID"));
    const auto box = draft.document().entities().first().brushes.first();
    EXPECT_TRUE(checkBrushInput(box,3,7).isEmpty());
    auto broken = box;
    broken.faces.append(box.faces.first());
    const auto duplicate = checkBrushInput(broken,3,7);
    ASSERT_EQ(duplicate.size(),1);
    EXPECT_EQ(duplicate.first().rule_id,"map.duplicate_plane");
    EXPECT_EQ(duplicate.first().location,"entity 3, brush 7, sides 0 and 6");
    broken = box;
    broken.faces.removeLast();
    const auto open = checkBrushInput(broken,3,7);
    ASSERT_EQ(open.size(),1);
    EXPECT_EQ(open.first().rule_id,"map.open_brush");
    broken = box;
    broken.faces[1].points[0]=broken.faces[1].points[1];
    const auto degenerate = checkBrushInput(broken,3,7);
    ASSERT_FALSE(degenerate.isEmpty());
    EXPECT_EQ(degenerate.first().rule_id,"map.degenerate_plane");
    EXPECT_EQ(degenerate.first().location,"entity 3, brush 7, side 1");
    EXPECT_TRUE(checkBrushInput(box,3,7).isEmpty());
}

TEST(PlayerClearance, ProbeUsesRealHullWithoutAddingSites) {
    auto d = emptyWorld();
    ASSERT_TRUE(d.addBox({-24,-24,0}, {24,24,100}, "GRID"));
    const auto report = probePlayerClearance(d.document(), {{0,0,37}, {39,0,37}, {40,0,37}});
    EXPECT_TRUE(report.sites.isEmpty());
    ASSERT_TRUE(report.suggestedSpawn);
    EXPECT_EQ(*report.suggestedSpawn, QVector3D(40,0,37));
    EXPECT_FALSE(probePlayerClearance(d.document(), {{0,0,37}, {65536,0,37}}).suggestedSpawn);
    EXPECT_FALSE(d.document().entities().first().brushes.isEmpty());
}

TEST(PlayerClearance, StandingSpawnUsesWholeHullAndAllowsFlushContact) {
    auto world = emptyWorld();
    ASSERT_TRUE(world.addBox({-256, -128, -16}, {256, 128, 0}, "GRID"));
    ASSERT_TRUE(world.addBox({16, -128, 0}, {32, 128, 128}, "CLIP"));
    ASSERT_TRUE(world.addBox({-256, -128, 72}, {-64, 128, 128}, "GRID"));
    const auto doc = MapDocument::parse(world.document().originalBytes() + R"(
{"classname" "info_player_start" "origin" "0 0 35"}
{"classname" "info_player_deathmatch" "origin" "1 0 35"}
{"classname" "info_player_start" "origin" "24 0 48"}
{"classname" "info_player_deathmatch" "origin" "-128 0 35"}
{"classname" "info_player_start" "origin" "-128 0 36"}
{"classname" "info_player_deathmatch" "origin" "-128 0 34"}
{"classname" "info_player_start" "origin" "nan 0 35"}
)");
    ASSERT_TRUE(doc);
    const auto result = checkPlayerClearance(doc.value());
    ASSERT_EQ(result.sites.size(), 7);
    EXPECT_EQ(result.skippedBrushes, 0);
    EXPECT_EQ(result.sites[0].state, ClearanceState::Clear);
    EXPECT_EQ(result.sites[1].brush, 1);
    EXPECT_EQ(result.sites[2].brush, 1);
    EXPECT_EQ(result.sites[3].state, ClearanceState::Clear);
    EXPECT_EQ(result.sites[4].brush, 2);
    EXPECT_EQ(result.sites[5].brush, 0);
    EXPECT_EQ(result.sites[6].state, ClearanceState::InvalidOrigin);
    int warnings = 0;
    for (const auto& finding : checkMapInput(doc.value(), false)) {
        if (finding.rule_id != "map.spawn_blocked")
            continue;
        EXPECT_EQ(finding.severity, "WARNING");
        EXPECT_TRUE(finding.description.contains("entity 0, brush"));
        ++warnings;
    }
    EXPECT_EQ(warnings, 4);
}

TEST(PlayerClearance, TeleportUsesFeetAndResolvesTargetsAcrossTheWholeMap) {
    auto world = emptyWorld();
    ASSERT_TRUE(world.addBox({-256, -128, -16}, {256, 128, 0}, "GRID"));
    ASSERT_TRUE(world.addBox({-64, -128, 72}, {64, 128, 128}, "GRID"));
    const auto doc = MapDocument::parse(world.document().originalBytes() + R"(
{"classname" "trigger_teleport" "target" "low"}
{"classname" "trigger_teleport" "target" "low"}
{"classname" "info_teleport_destination" "targetname" "low" "origin" "0 0 0"}
{"classname" "info_target" "targetname" "normal" "origin" "100 0 0"}
{"classname" "trigger_teleport" "target" "normal"}
{"classname" "info_teleport_destination" "origin" "100 0 -2"}
{"classname" "trigger_teleport" "target" "missing"}
{"classname" "trigger_teleport" "target" "twins"}
{"classname" "info_teleport_destination" "targetname" "twins" "origin" "0 0 0"}
{"classname" "info_teleport_destination" "targetname" "twins" "origin" "100 0 0"}
{"classname" "trigger_teleport" "target" "npc" "spawnflags" "2"}
{"classname" "info_teleport_destination" "targetname" "npc" "origin" "0 0 0"}
{"classname" "trigger_teleport" "target" "low" "landmark" "offset"}
)");
    ASSERT_TRUE(doc);
    const auto check = checkPlayerClearance(doc.value());
    ASSERT_EQ(check.sites.size(), 6);
    const auto& low = check.sites.front();
    EXPECT_EQ(low.entity, 3);
    EXPECT_EQ(low.target, "low");
    EXPECT_EQ(low.standingCenter(), QVector3D(0, 0, 37));
    EXPECT_EQ(low.brush, 1);
    EXPECT_EQ(check.sites[1].state, ClearanceState::Clear);
    EXPECT_EQ(check.sites[2].brush, 0);
    EXPECT_EQ(check.sites[3].state, ClearanceState::MissingTarget);
    EXPECT_EQ(check.sites[4].state, ClearanceState::DuplicateTarget);
    EXPECT_EQ(check.sites[5].state, ClearanceState::RelativeTarget);
    int blocked = 0, targets = 0;
    for (const auto& f : checkMapInput(doc.value(), false)) {
        if (f.rule_id == "map.teleport_blocked")
            ++blocked;
        if (f.rule_id == "map.teleport_target")
            ++targets;
    }
    EXPECT_EQ(blocked, 2);
    EXPECT_EQ(targets, 2);
}

TEST(PlayerClearance, RejectsFalsePositivesFromTriggersWaterAndNonSolidBrushes) {
    auto world = emptyWorld();
    ASSERT_TRUE(world.addBox({-64, -64, -64}, {64, 64, 128}, "GRID"));
    const QByteArray point = "\n{\"classname\" \"info_player_start\" \"origin\" \"0 0 36\"}\n";
    for (const auto type :
         {"trigger_multiple", "func_illusionary", "func_water", "func_ladder", "func_buyzone", "func_wall"}) {
        auto bytes = world.document().originalBytes();
        bytes.replace("worldspawn", type);
        auto doc = MapDocument::parse(bytes + point);
        ASSERT_TRUE(doc);
        const auto result = checkPlayerClearance(doc.value());
        ASSERT_EQ(result.sites.size(), 1);
        EXPECT_EQ(result.sites[0].state,
                  QByteArray(type) == "func_wall" ? ClearanceState::Blocked : ClearanceState::Clear);
    }
    for (const auto texture : {"HINT", "!WATER", "ORIGIN", "MONSTERCLIP", "SKIP"}) {
        auto bytes = world.document().originalBytes();
        bytes.replace("GRID", texture);
        auto doc = MapDocument::parse(bytes + point);
        ASSERT_TRUE(doc);
        const auto result = checkPlayerClearance(doc.value());
        ASSERT_EQ(result.sites.size(), 1);
        EXPECT_EQ(result.sites[0].state, ClearanceState::Clear);
    }
}

TEST(PlayerClearance, BeveledBrushLeavesRoomAtEmptyBoundingCorners) {
    auto world = emptyWorld();
    ASSERT_TRUE(world.addPrimitive(BrushPrimitive::Cylinder, {-128, -128, 0}, {128, 128, 128}, 2, 8, "GRID"));
    auto doc = MapDocument::parse(world.document().originalBytes() + R"(
{"classname" "info_player_start" "origin" "124 124 48"}
{"classname" "info_player_deathmatch" "origin" "70 70 48"}
)");
    ASSERT_TRUE(doc);
    const auto result = checkPlayerClearance(doc.value());
    ASSERT_EQ(result.sites.size(), 2);
    EXPECT_EQ(result.skippedBrushes, 0);
    EXPECT_EQ(result.sites[0].state, ClearanceState::Clear);
    EXPECT_EQ(result.sites[1].state, ClearanceState::Blocked);
}
} // namespace
} // namespace gams
