#include "tests/fixtures/preview.h"
#include "core/bsp_core/visibility.h"
#include "core/bsp_core/bsp.h"
#include <QCryptographicHash>
#include <QFile>
#include "core/wad_core/archive.h"
#include <QTemporaryDir>
#include <gtest/gtest.h>
TEST(BspInput, SmallInputUsesFileSizedBufferAndInspectorReadsSameBytes) {
    QTemporaryDir dir;
    QFile file(dir.filePath("small.bsp"));
    const auto source = fixture::previewBsp();
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(source), source.size());
    file.close();
    const auto preview = gams::readBspBytes(file.fileName());
    ASSERT_TRUE(preview);
    EXPECT_EQ(preview.value(), source);
    EXPECT_LT(preview.value().capacity(), 4 * source.size());
    const auto inspected = gams::readBsp(file.fileName());
    ASSERT_TRUE(inspected);
    EXPECT_EQ(inspected.value().sha256.toLatin1(), QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex());
}
TEST(BspInput, SignedEdgesEmbeddedPaletteAndLightStyles) {
    const auto bytes = fixture::previewBsp();
    const auto world = gams::BspWorld::load(bytes);
    ASSERT_TRUE(world);
    ASSERT_EQ(world.value().polygons.size(), 1);
    const auto& face = world.value().polygons.first();
    ASSERT_EQ(face.size(), 3);
    EXPECT_EQ(face[1], QVector3D(16, 0, 0));
    EXPECT_EQ(face[2], QVector3D(0, 16, 0));
    const auto parsed = gams::inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    EXPECT_EQ(parsed.value().litFaces, 1);
    EXPECT_EQ(parsed.value().entityRecords.size(), 2);
    EXPECT_EQ(parsed.value().sha256, world.value().sha256);
    const auto tile = gams::wad::decodeMip(QByteArrayView(bytes).sliced(fixture::offset(bytes, 2) + 8, 1150));
    ASSERT_TRUE(tile);
    EXPECT_EQ(tile.value().pixelColor(15, 2), QColor(47, 208, 0));
}
TEST(BspInput, RejectsInvalidOffsetsIndicesAndNonFiniteUnlitGeometry) {
    auto bytes = fixture::previewBsp();
    fixture::put(bytes, 4 + 12 * 8, -4);
    EXPECT_FALSE(gams::BspWorld::load(bytes));
    bytes = fixture::previewBsp();
    fixture::put(bytes, fixture::offset(bytes, 13), 123456);
    EXPECT_FALSE(gams::BspWorld::load(bytes));
    bytes = fixture::previewBsp();
    fixture::put(bytes, fixture::offset(bytes, 7) + 16, -1);
    fixture::put(bytes, fixture::offset(bytes, 3), quint32(0x7fc00000));
    EXPECT_FALSE(gams::BspWorld::load(bytes));
    bytes=fixture::previewBsp();
    fixture::put(bytes,fixture::offset(bytes,5)+4,qint16(0));
    auto cycle=gams::BspWorld::load(bytes);
    ASSERT_FALSE(cycle);
    EXPECT_EQ(cycle.error().code,"bsp.node_cycle");
}
TEST(BspInput, ExplicitWadPaletteAndInvalidEntryLength) {
    auto embedded = fixture::previewBsp();
    int offset = fixture::offset(embedded, 2) + 8;
    auto mip = embedded.mid(offset, 40 + 340 + 770);
    QByteArray wad(12, 0);
    wad.replace(0, 4, "WAD3");
    fixture::put(wad, 4, 1);
    fixture::put(wad, 8, 12 + int(mip.size()));
    QByteArray directory(32, 0);
    fixture::put(directory, 0, 12);
    fixture::put(directory, 4, int(mip.size()));
    fixture::put(directory, 8, int(mip.size()));
    directory[12] = 0x43;
    directory.replace(16, 4, "GRID");
    wad += mip + directory;
    QTemporaryDir tmp;
    QFile f(tmp.filePath("test.wad"));
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(f.write(wad), wad.size());
    f.close();
    const auto archive = gams::wad::Archive::open(f.fileName());
    ASSERT_TRUE(archive);
    const auto tile = archive.value().image(0, 0);
    ASSERT_TRUE(tile);
    EXPECT_EQ(tile.value().pixelColor(7, 4), QColor(71, 184, 0));
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    EXPECT_EQ(f.readAll(), wad);
    f.close();
    fixture::put(wad, int(wad.size()) - 32 + 4, int(mip.size()) + 9000);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(f.write(wad), wad.size());
    f.close();
    const auto bad = gams::wad::Archive::open(f.fileName());
    EXPECT_TRUE(!bad || !bad.value().image(0, 0));
}
