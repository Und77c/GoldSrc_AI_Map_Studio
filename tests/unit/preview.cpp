#include "tests/fixtures/preview.h"
#include "core/bsp_core/scene.h"
#include "core/bsp_core/bsp.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <gtest/gtest.h>
namespace {
QByteArray raw(const QJsonValue& value) { return QByteArray::fromBase64(value.toString().toLatin1()); }
float component(const QByteArray& bytes, int i) {
    return std::bit_cast<float>(qFromLittleEndian<quint32>(bytes.constData() + 4 * i));
}
} // namespace
TEST(PreviewImport, SmallInputUsesFileSizedBufferAndInspectorReadsSameBytes) {
    QTemporaryDir dir;
    QFile file(dir.filePath("small.bsp"));
    const auto source = fixture::previewBsp();
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(source), source.size());
    file.close();
    const auto preview = gams::readPreviewInput(file.fileName());
    ASSERT_TRUE(preview);
    EXPECT_EQ(preview.value(), source);
    EXPECT_LT(preview.value().capacity(), 4 * source.size());
    const auto inspected = gams::readBsp(file.fileName());
    ASSERT_TRUE(inspected);
    EXPECT_EQ(inspected.value().sha256.toLatin1(), QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex());
}
TEST(PreviewImport, SignedEdgesClockwiseBasisUvAndStyleZeroAtlas) {
    const auto bytes = fixture::previewBsp();
    auto result = gams::importScene(bytes);
    ASSERT_TRUE(result) << result.error().message.toStdString();
    const auto scene = result.value();
    auto surface = scene["surfaces"].toArray().first().toObject();
    auto pos = raw(surface["positions"]), uv = raw(surface["uv"]), uv2 = raw(surface["uv2"]);
    ASSERT_EQ(pos.size(), 36);
    EXPECT_EQ(component(pos, 5), -16);
    EXPECT_EQ(component(pos, 6), -16);
    EXPECT_EQ(raw(surface["indices"]).toHex(), "000000000200000001000000");
    EXPECT_EQ(component(uv, 2), 1);
    EXPECT_EQ(component(uv, 5), 1);
    EXPECT_FLOAT_EQ(component(uv2, 0), 0.5f / 512);
    EXPECT_FLOAT_EQ(component(uv2, 5), 1.5f / 512);
    auto atlas = raw(scene["atlases"].toArray().first());
    EXPECT_EQ(quint8(atlas[0]), 20);
    EXPECT_EQ(quint8(atlas[512 * 3]), 80);
    EXPECT_EQ(scene["face_styles"].toArray().first().toArray(), QJsonArray({7, 0}));
    auto t = scene["textures"].toArray().first().toObject();
    EXPECT_EQ(quint8(raw(t["indices"])[47]), 47);
    EXPECT_EQ(quint8(raw(t["palette"])[47 * 3 + 1]), 208);
    EXPECT_EQ(scene["entities"].toArray().at(1).toObject()["position"].toArray(), QJsonArray({-3, 5, -2}));
    EXPECT_EQ(scene["entities"].toArray().at(1).toObject()["name"], "marker");
    EXPECT_EQ(scene["source_sha256"].toString().toLatin1(),
              QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
TEST(PreviewImport, PlaneSideAndInlineTranslation) {
    auto bytes = fixture::previewBsp();
    auto model = bytes.mid(fixture::offset(bytes, 14), 64);
    auto world = model;
    fixture::put(world, 60, 0);
    fixture::replaceLump(bytes, 14, world + model);
    fixture::replaceLump(
        bytes, 0, QByteArray("{\"classname\" \"func_wall\" \"model\" \"*1\" \"origin\" \"8 10 12\"}") + '\0');
    fixture::put(bytes, fixture::offset(bytes, 7) + 2, quint16(1));
    auto result = gams::importScene(bytes);
    ASSERT_TRUE(result);
    auto surface = result.value()["surfaces"].toArray().first().toObject();
    EXPECT_EQ(raw(surface["indices"]).toHex(), "000000000100000002000000");
    auto pos = raw(surface["positions"]);
    EXPECT_EQ(component(pos, 0), -10);
    EXPECT_EQ(component(pos, 1), 12);
    EXPECT_EQ(component(pos, 2), -8);
}
TEST(PreviewImport, KzStaticWallsHavePerEntityOriginsAndExcludeTriggers) {
    auto bytes=fixture::previewBsp();
    auto model=bytes.mid(fixture::offset(bytes,14),64);
    fixture::replaceLump(bytes,14,model+model);
    fixture::replaceLump(bytes,0,QByteArray(R"({"classname" "func_wall" "model" "*1" "origin" "1 2 3"}
{"classname" "func_wall" "model" "*1" "origin" "4 5 6"}
{"classname" "trigger_teleport" "model" "*1"}
{"classname" "func_wall" "model" "*1" "angles" "0 90 0"}
{"classname" "func_wall" "model" "*1" "origin" "broken"})")+'\0');
    auto scene=gams::importScene(bytes);
    ASSERT_TRUE(scene);
    auto records=scene.value()["entities"].toArray();
    ASSERT_EQ(records.size(),5);
    EXPECT_TRUE(records[0].toObject()["static_wall"].toBool());
    EXPECT_TRUE(records[1].toObject()["static_wall"].toBool());
    EXPECT_EQ(records[1].toObject()["instance_origin"].toArray(),QJsonArray({-5,6,-4}));
    for(int i=2;i<5;++i) EXPECT_FALSE(records[i].toObject()["static_wall"].toBool());
}
TEST(PreviewImport, RejectsInvalidOffsetsIndicesAndNonFiniteUnlitGeometry) {
    auto bytes = fixture::previewBsp();
    fixture::put(bytes, 4 + 12 * 8, -4);
    EXPECT_FALSE(gams::importScene(bytes));
    bytes = fixture::previewBsp();
    fixture::put(bytes, fixture::offset(bytes, 13), 123456);
    EXPECT_FALSE(gams::importScene(bytes));
    bytes = fixture::previewBsp();
    fixture::put(bytes, fixture::offset(bytes, 7) + 16, -1);
    fixture::put(bytes, fixture::offset(bytes, 3), quint32(0x7fc00000));
    EXPECT_FALSE(gams::importScene(bytes));
    bytes=fixture::previewBsp();
    fixture::put(bytes,fixture::offset(bytes,5)+4,qint16(0));
    auto cycle=gams::importScene(bytes);
    ASSERT_FALSE(cycle);
    EXPECT_EQ(cycle.error().code,"bsp.node_cycle");
}
TEST(PreviewImport, ExplicitWadPaletteAndInvalidEntryLength) {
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
    auto external = fixture::bsp();
    auto result = gams::importScene(external, {f.fileName()});
    ASSERT_TRUE(result);
    auto texture = result.value()["textures"].toArray().first().toObject();
    EXPECT_EQ(quint8(raw(texture["indices"])[71]), 71);
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    EXPECT_EQ(f.readAll(), wad);
    f.close();
    fixture::put(wad, int(wad.size()) - 32 + 4, int(mip.size()) + 9000);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(f.write(wad), wad.size());
    f.close();
    EXPECT_FALSE(gams::importScene(external, {f.fileName()}));
}
