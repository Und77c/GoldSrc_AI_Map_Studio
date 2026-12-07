#include "core/map_core/draft.h"
#include "core/map_core/freehand.h"
#include "core/map_core/terrain_seam.h"
#include <gtest/gtest.h>
#include <set>

using namespace gams;

TEST(TerrainSeam, RejectsShiftedOrMissingPiecesInATurningStrip) {
    FreehandStroke stroke;
    stroke.points = {{-192,0},{-96,64},{0,32},{96,-64},{192,-32}};
    stroke.terrain = StrokeTerrain::Cliff;
    stroke.width = 40;
    stroke.seed = 37;
    stroke.pointHeights = {48,96,64,128,80};
    for (bool snap : {false,true}) {
        stroke.integerPoints = snap;
        const auto geometry = freehandGeometry(stroke);
        ASSERT_TRUE(geometry);
        auto pieces = geometry.value();
        const auto spans = pieces.size()/8;
        ASSERT_TRUE(terrainStripJoined(pieces,spans,false));
        for (auto& face : pieces[9])
            for (auto& p : face) p[0] += 1;
        EXPECT_FALSE(terrainStripJoined(pieces,spans,false));
        pieces = geometry.value();
        pieces.removeAt(9);
        EXPECT_FALSE(terrainStripJoined(pieces,spans,false));
    }
}

TEST(TerrainSeam, ChecksTheClosingSectionOfAnOtherwiseConnectedRing) {
    FreehandStroke stroke;
    stroke.points = {{-192,-128},{192,-128},{192,128},{-192,128}};
    stroke.closed = true;
    stroke.width = 48;
    stroke.terrain = StrokeTerrain::Cliff;
    const auto geometry = freehandGeometry(stroke);
    ASSERT_TRUE(geometry);
    auto pieces = geometry.value();
    const auto spans = pieces.size()/8;
    ASSERT_TRUE(terrainStripJoined(pieces,spans,true));
    std::set<PrimitivePoint> firstSection;
    for (int i=0; i<8; ++i)
        for (const auto& face : pieces[i])
            firstSection.insert(face.begin(),face.end());
    for (auto i=pieces.size()-8; i<pieces.size(); ++i)
        for (auto& face : pieces[i])
            for (auto& p : face)
                if (firstSection.contains(p)) p[0] += .25;
    EXPECT_TRUE(terrainStripJoined(pieces,spans,false));
    EXPECT_FALSE(terrainStripJoined(pieces,spans,true));
}

TEST(TerrainSeam, RejectsCollapsedCrestAtGenerationWithoutCommittingAnyPieces) {
    FreehandStroke stroke;
    stroke.terrain = StrokeTerrain::Cliff;
    stroke.points = {{0,0},{128,16},{256,0}};
    stroke.base = 256;
    stroke.pointHeights = {64,1.e-16,64};
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    EXPECT_FALSE(draft.addFreehand(stroke,"GRID"));
    EXPECT_EQ(draft.revision(),0);
    EXPECT_EQ(draft.document().originalBytes(),doc.value().originalBytes());
    stroke.pointHeights[1] = 32;
    EXPECT_TRUE(draft.addFreehand(stroke,"GRID"));
}
