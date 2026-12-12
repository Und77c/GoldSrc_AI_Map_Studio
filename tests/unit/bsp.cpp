#include "core/bsp_core/bsp.h"
#include "tests/fixtures/synthetic.h"
#include <gtest/gtest.h>
using namespace gams;
TEST(Bsp, RejectInvalidSplittingPlanesAndUnlitTextureAxes) {
    for (int offset : {0, 4, 8, 12}) {
        auto bytes = fixture::bsp();
        fixture::put(bytes, fixture::offset(bytes, 1) + offset, 0x7fc00000);
        const auto result = inspectBsp(bytes);
        EXPECT_FALSE(result);
        if (!result) {
            EXPECT_EQ(result.error().code, "bsp.plane");
            EXPECT_EQ(result.error().location, "Planes[0]");
        }
    }
    auto bytes = fixture::bsp();
    fixture::put(bytes, fixture::offset(bytes, 1) + 8, 0);
    EXPECT_FALSE(inspectBsp(bytes));
    bytes = fixture::bsp();
    fixture::put(bytes, fixture::offset(bytes, 7) + 16, -1);
    fixture::put(bytes, fixture::offset(bytes, 6) + 28, 0x7f800000);
    const auto result = inspectBsp(bytes);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, "bsp.texinfo");
}
TEST(Bsp, WorldVisibilityCountExcludesReservedLeafZero) {
    auto bytes = fixture::bsp();
    fixture::put(bytes, fixture::offset(bytes, 14) + 52, 2); // Only leaves 0 and 1 exist.
    const auto invalid = inspectBsp(bytes);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().location, "Models[0]");
}
TEST(Bsp, ValidAllLumps) {
    auto r = inspectBsp(fixture::bsp());
    ASSERT_TRUE(r);
    EXPECT_EQ(r.value().entities, 1);
    EXPECT_EQ(r.value().textureSlots, 1);
    EXPECT_EQ(r.value().lumps[3].count, 3);
    EXPECT_EQ(r.value().lumps[7].count, 1);
    for (auto l : r.value().lumps)
        EXPECT_GT(l.length, 0);
}
TEST(Bsp, EmptyAndShortHeader) {
    for (int len : {0, 1, 123})
        EXPECT_EQ(inspectBsp(QByteArray(len, 0)).error().code, "bsp.header");
}
TEST(Bsp, TruncatedLastRecord) { EXPECT_EQ(inspectBsp(fixture::bsp().chopped(1)).error().code, "bsp.bounds"); }
TEST(Bsp, WrongVersion) {
    auto b = fixture::bsp();
    fixture::put(b, 0, 29);
    EXPECT_EQ(inspectBsp(b).error().code, "bsp.version");
}
TEST(Bsp, NegativeFieldsAndOverflow) {
    for (auto [field, value] :
         std::array<std::pair<int, int>, 5>{{{4, -1}, {8, -1}, {4, 2147483647}, {8, 2147483647}, {4, 4}}}) {
        auto b = fixture::bsp();
        fixture::put(b, field, value);
        EXPECT_EQ(inspectBsp(b).error().code, "bsp.bounds");
    }
}
TEST(Bsp, OverlapAndSharedEmptyRanges) {
    auto b = fixture::bsp();
    fixture::put(b, 12, 124);
    EXPECT_EQ(inspectBsp(b).error().code, "bsp.overlap");
    b = QByteArray(124, 0);
    fixture::put(b, 0, 30);
    EXPECT_TRUE(inspectBsp(b));
}
TEST(Bsp, IncompleteRecord) {
    auto b = fixture::bsp();
    fixture::put(b, 16, 19);
    EXPECT_EQ(inspectBsp(b).error().code, "bsp.count");
}
TEST(Bsp, CorruptMipDirectoryAndPixels) {
    for (auto [field, value] :
         std::array<std::pair<int, int>, 4>{{{0, 2147483647}, {4, 47}, {24, -1}, {32, 40}}}) {
        auto b = fixture::bsp();
        fixture::put(b, fixture::offset(b, 2) + field, value);
        EXPECT_EQ(inspectBsp(b).error().code, "bsp.textures");
    }
}
TEST(Bsp, CorruptEntityAndSignedEdge) {
    auto b = fixture::bsp();
    b[124] = 'x';
    EXPECT_EQ(inspectBsp(b).error().code, "bsp.entities");
    b = fixture::bsp();
    fixture::put(b, fixture::offset(b, 13), INT32_MIN);
    EXPECT_EQ(inspectBsp(b).error().code, "bsp.reference");
}

TEST(Bsp, EmbeddedMipChainPaletteAndSharedTextureSlot) {
    auto b = fixture::bsp();
    // Place a new texture lump at EOF, leaving old bytes unreferenced.
    QByteArray tex(12 + 40 + 340 + 2 + 768, 0);
    fixture::put(tex, 0, 2);
    fixture::put(tex, 4, 12);
    fixture::put(tex, 8, 12);
    fixture::put(tex, 28, 16);
    fixture::put(tex, 32, 16);
    for (auto [at, v] : std::array<std::pair<int, int>, 4>{{{36, 40}, {40, 296}, {44, 360}, {48, 376}}})
        fixture::put(tex, at, v);
    fixture::put(tex, 392, quint16(256));
    fixture::put(b, 20, int(b.size()));
    fixture::put(b, 24, int(tex.size()));
    auto ok = inspectBsp(b + tex);
    ASSERT_TRUE(ok);
    EXPECT_EQ(ok.value().textureSlots, 2);
    ASSERT_EQ(ok.value().textures.size(), 1);
    EXPECT_TRUE(ok.value().textures.first().embedded);
    fixture::put(tex, 392, quint16(257));
    EXPECT_EQ(inspectBsp(b + tex).error().code, "bsp.textures");
    fixture::put(tex, 392, quint16(256));
    fixture::put(b, 24, int(tex.size() - 1));
    EXPECT_EQ(inspectBsp(b + tex.chopped(1)).error().code, "bsp.textures");
}
TEST(Bsp, AllReferenceBearingLumps) {
    for (auto [id, field] : std::array<std::pair<int, int>, 9>{
             {{5, 0}, {6, 32}, {7, 0}, {9, 0}, {10, 4}, {11, 0}, {12, 0}, {13, 0}, {14, 36}}}) {
        auto b = fixture::bsp();
        if (id == 7 || id == 11 || id == 12)
            fixture::put(b, fixture::offset(b, id) + field, quint16(200));
        else
            fixture::put(b, fixture::offset(b, id) + field, 100000);
        EXPECT_EQ(inspectBsp(b).error().code, "bsp.reference") << id;
    }
}

TEST(Bsp, CompiledSyntheticSdkRoom) {
    auto r = readBsp(QStringLiteral(GAMS_FIXTURE_DIR) + "/compiled/room.bsp");
    ASSERT_TRUE(r);
    EXPECT_EQ(r.value().entities, 3);
    EXPECT_EQ(r.value().lumps[7].count, 16);
    EXPECT_EQ(r.value().lumps[3].count, 22);
    EXPECT_EQ(r.value().lumps[8].length, 3888);
}
