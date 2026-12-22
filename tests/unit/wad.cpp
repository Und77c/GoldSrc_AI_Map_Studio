#include "core/bsp_core/scene.h"
#include "core/wad_core/archive.h"
#include "tests/fixtures/preview.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QtEndian>
#include <gtest/gtest.h>

namespace {
using gams::wad::Archive;
QString sample(QString name) { return QStringLiteral(GAMS_FIXTURE_DIR "/wad/") + name; }
QByteArray read(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
bool write(const QString& path, const QByteArray& b) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(b) == b.size();
}
int number(const QByteArray& b, int at) { return qFromLittleEndian<qint32>(b.constData() + at); }
void put(QByteArray& b, int at, int value) { qToLittleEndian<qint32>(value, b.data() + at); }
TEST(Wad, ImagePackPreservesEntriesAndRejectsDuplicatesAndCorruption) {
    using namespace gams::wad;
    QImage image(32,16,QImage::Format_ARGB32);
    image.fill(Qt::cyan);
    const auto water = fromImage(image,"!SEA");
    image.setPixel(1,1,0);
    const auto mask = fromImage(image,"{WIRE");
    ASSERT_TRUE(water && mask);
    EXPECT_FALSE(ImagePack::verified(water.value()));
    ImagePack pack;
    ASSERT_TRUE(pack.append(water.value()));
    ASSERT_TRUE(pack.append(mask.value()));
    EXPECT_FALSE(pack.append(water.value()));
    EXPECT_TRUE(pack.append(water.value(),{},true));
    image.fill(Qt::red);
    EXPECT_FALSE(pack.append(fromImage(image,"!SEA").value(),{},true));
    auto bytes = pack.finish();
    EXPECT_TRUE(ImagePack::verified(bytes));
    const auto entries = directory(bytes);
    ASSERT_TRUE(entries);
    ASSERT_EQ(entries.value().size(),2);
    int index = 0;
    for (const auto& original : {water.value(),mask.value()}) {
        const auto before = directory(original).value().first();
        const auto& after = entries.value()[index++];
        EXPECT_EQ(bytes.mid(after.offset,after.size),original.mid(before.offset,before.size));
    }
    EXPECT_FALSE(ImagePack::verified(bytes.left(28)));
    bytes[entries.value().first().offset+54] ^= 1;
    EXPECT_FALSE(ImagePack::verified(bytes));
}
TEST(Wad, ImageImportRoundTripsMaskedPixelsAndAllMips) {
    EXPECT_EQ(gams::wad::imageTextureSize({1080,1080}),QSize(512,512));
    EXPECT_EQ(gams::wad::imageTextureSize({1,8192}),QSize(16,512));
    EXPECT_EQ(gams::wad::imageTextureSize({31,17}),QSize(32,32));
    EXPECT_FALSE(gams::wad::validImageTextureName("{123456789012345"));
    QImage image(17, 31, QImage::Format_ARGB32);
    image.fill(qRgb(20, 75, 125));
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < 8; ++x) image.setPixel(x, y, qRgba(30, 50, 70, 0));
    EXPECT_FALSE(gams::wad::fromImage(image, "../bad"));
    EXPECT_FALSE(gams::wad::fromImage(image, "A123456789012345"));
    const auto data = gams::wad::fromImage(image, "{PANEL");
    ASSERT_TRUE(data);
    QTemporaryDir tmp;
    const auto path = tmp.filePath("panel.wad");
    ASSERT_TRUE(write(path, data.value()));
    auto archive = Archive::open(path);
    ASSERT_TRUE(archive);
    ASSERT_EQ(archive.value().entries().size(), 1);
    EXPECT_EQ(archive.value().entries().first().name, "{PANEL");
    const auto& entry = archive.value().entries().first();
    const auto raw = QByteArrayView(data.value()).sliced(entry.offset, entry.diskSize);
    EXPECT_FALSE(gams::wad::decodeMip(raw.first(entry.mip.paletteOffset + 767)));
    EXPECT_FALSE(gams::wad::decodeMip(raw, -1));
    EXPECT_FALSE(gams::wad::decodeMip(raw, 4));
    for (int mip = 0; mip < 4; ++mip) {
        auto pixels = archive.value().image(0, mip);
        ASSERT_TRUE(pixels);
        const auto embedded = gams::wad::decodeMip(raw, mip);
        ASSERT_TRUE(embedded);
        EXPECT_EQ(embedded.value(), pixels.value());
        EXPECT_EQ(pixels.value().size(), QSize(32 >> mip, 32 >> mip));
        EXPECT_EQ(qAlpha(pixels.value().pixel(0, 0)), 0);
        EXPECT_EQ(pixels.value().pixel(pixels.value().width()-1, 0), qRgb(20, 75, 125));
    }
}
TEST(Wad, MaskedPreviewUsesBinaryAlphaEvenWhenReducingColors) {
    QImage image(32, 32, QImage::Format_ARGB32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x)
            image.setPixel(x, y, qRgba(x * 8, y * 8, 255, x < 6 ? 127 : 128));
    gams::wad::ImageTextureReport report;
    const auto data = gams::wad::fromImage(image, "{GRATE", {}, &report);
    ASSERT_TRUE(data);
    ASSERT_TRUE(report.reduced);
    EXPECT_EQ(report.preview.pixelIndex(5, 0), 255);
    EXPECT_EQ(qAlpha(report.preview.pixel(5, 0)), 0);
    EXPECT_NE(report.preview.pixelIndex(6, 0), 255);
    EXPECT_EQ(qAlpha(report.preview.pixel(6, 0)), 255);
    QTemporaryDir tmp;
    ASSERT_TRUE(write(tmp.filePath("grate.wad"), data.value()));
    const auto archive = Archive::open(tmp.filePath("grate.wad"));
    ASSERT_TRUE(archive);
    const auto decoded = archive.value().image(0, 0);
    ASSERT_TRUE(decoded);
    EXPECT_EQ(report.preview.convertToFormat(QImage::Format_ARGB32), decoded.value().convertToFormat(QImage::Format_ARGB32));
}
TEST(Wad, WaterReservesFogEntriesAcrossAllMips) {
    EXPECT_TRUE(gams::wad::validImageTextureName("!12345678901234"));
    for (const auto* name : {"!", "!123456789012345", "!!SEA", "{!SEA", "!{SEA", "SEA!"})
        EXPECT_FALSE(gams::wad::validImageTextureName(name));
    QTemporaryDir tmp;
    for (const int colors : {8, 256}) {
        QImage image(32, 32, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                image.setPixel(x, y, qRgb((x + y * 32) % colors, 32, 132));
        gams::wad::ImageTextureReport report;
        const auto data = gams::wad::fromImage(image, "!LAKE", {qRgb(10, 20, 30), 77}, &report);
        ASSERT_TRUE(data);
        EXPECT_EQ(report.reduced, colors == 256);
        const auto path = tmp.filePath("lake.wad");
        ASSERT_TRUE(write(path, data.value()));
        const auto archive = Archive::open(path);
        ASSERT_TRUE(archive);
        const auto& entry = archive.value().entries().first();
        ASSERT_EQ(entry.name, "!LAKE");
        EXPECT_EQ(data.value().mid(entry.offset + entry.mip.paletteOffset + 9, 6), QByteArray::fromHex("0a141e4d0000"));
        for (int level = 0; level < 4; ++level) {
            const auto count = (32 >> level) * (32 >> level);
            const auto pixels = data.value().mid(entry.offset + entry.mip.offsets[level], count);
            EXPECT_FALSE(pixels.contains(char(3)) || pixels.contains(char(4)));
        }
        const auto decoded = archive.value().image(0, 0);
        ASSERT_TRUE(decoded);
        EXPECT_EQ(decoded.value().convertToFormat(QImage::Format_ARGB32), report.preview.convertToFormat(QImage::Format_ARGB32));
        if (colors == 8) EXPECT_EQ(decoded.value().convertToFormat(QImage::Format_RGB32), image);
    }
}
TEST(Wad, PackedWadUsesBoundedRootEntry) {
    QTemporaryDir temp;
    const auto bytes = read(sample("workshop.wad"));
    ASSERT_FALSE(bytes.isEmpty());
    QByteArray pak(12, 0), entry(64, 0);
    pak.replace(0,4,"PACK");
    entry.replace(0,9,"brick.wad");
    put(entry,56,12);
    put(entry,60,int(bytes.size()));
    put(pak,4,12 + int(bytes.size()));
    put(pak,8,64);
    pak += bytes + entry;
    const auto path = temp.filePath("pak0.pak");
    ASSERT_TRUE(write(path,pak));
    auto loaded = gams::wad::readPackedWad(path,"BRICK.WAD");
    ASSERT_TRUE(loaded);
    EXPECT_EQ(loaded.value(),bytes);
    EXPECT_FALSE(gams::wad::readPackedWad(path,"../brick.wad"));
    // Still within the file, but the last byte now belongs to the PAK directory.
    put(pak,pak.size()-4,int(bytes.size())+1);
    ASSERT_TRUE(write(path,pak));
    EXPECT_FALSE(gams::wad::readPackedWad(path,"brick.wad"));
    put(pak,pak.size()-4,0x7fffffff);
    ASSERT_TRUE(write(path,pak));
    EXPECT_FALSE(gams::wad::readPackedWad(path,"brick.wad"));
}
TEST(Wad, SnapshotDigestIncludesTrailingBytesAcrossBlockBoundaries) {
    QTemporaryDir dir;
    const auto path = dir.filePath("snapshot.wad");
    auto bytes = read(sample("workshop.wad"));
    for (const int padding : {1, 63, 64, 1024 * 1024}) {
        bytes.append(QByteArray(padding, '\xff'));
        ASSERT_TRUE(write(path, bytes));
        auto archive = Archive::open(path);
        ASSERT_TRUE(archive);
        EXPECT_EQ(archive.value().sha256(), QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    }
}
TEST(Wad, StoredLevelsHashesAndPalette) {
    auto path = sample("workshop.wad");
    auto bytes = read(path);
    auto r = Archive::open(path);
    ASSERT_TRUE(r) << r.error().message.toStdString();
    auto& a = r.value();
    ASSERT_EQ(a.entries().size(), 4);
    auto& e = a.entries()[0];
    ASSERT_TRUE(e.previewable());
    EXPECT_EQ(e.name, "GAMS_RELAY");
    EXPECT_EQ(a.sha256(), QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    EXPECT_EQ(a.entryHash(0),
              QCryptographicHash::hash(bytes.mid(e.offset, e.diskSize), QCryptographicHash::Sha256).toHex());
    std::array<QRgb, 4> colors{qRgb(64, 79, 87), qRgb(135, 153, 156), qRgb(69, 117, 114), qRgb(93, 188, 170)};
    for (int i = 0; i < 4; ++i) {
        auto image = a.image(0, i);
        ASSERT_TRUE(image);
        const auto& im = image.value();
        EXPECT_EQ(im.size(), QSize(128 >> i, 96 >> i));
        EXPECT_EQ(im.pixelIndex(0, 0), 15 + 16 * i);
        EXPECT_EQ(im.pixel(0, 0), colors[i]);
        EXPECT_EQ(im.format(), QImage::Format_Indexed8);
        EXPECT_EQ(im.colorCount(), 256);
    }
    EXPECT_FALSE(a.image(-1, 0));
    EXPECT_FALSE(a.image(0, 4));
    EXPECT_FALSE(a.image(4, 0));
    EXPECT_EQ(a.image(1, 0).value().pixel(8, 8), qRgba(0, 0, 255, 0));
    EXPECT_EQ(a.image(1, 0, false).value().pixel(8, 8), qRgb(0, 0, 255));
    EXPECT_EQ(qAlpha(a.image(0, 0).value().color(255)), 255);
    EXPECT_EQ(bytes, read(path));
    EXPECT_FALSE(Archive::open(path, 1));
}
TEST(Wad, ValveQlumpyRoundTrip) {
    auto r = Archive::open(sample("sdk_tile.wad"));
    ASSERT_TRUE(r);
    ASSERT_EQ(r.value().entries().size(), 1);
    EXPECT_EQ(r.value().entries()[0].name, "SDK_TILE");
    for (int i = 0; i < 4; ++i) {
        auto img = r.value().image(0, i);
        ASSERT_TRUE(img);
        const auto& im = img.value();
        EXPECT_EQ(im.size(), QSize(16 >> i, 16 >> i));
        EXPECT_EQ(im.pixelIndex(0, 0), 23);
        EXPECT_EQ(im.pixel(0, 0), qRgb(86, 97, 99));
        EXPECT_EQ(im.pixelIndex(im.width() - 1, im.height() - 1), 91);
    }
}
TEST(Wad, DirectoryAndUnsupportedRecords) {
    auto b = read(sample("alternate.wad"));
    auto dir = gams::wad::directory(b);
    ASSERT_TRUE(dir);
    ASSERT_EQ(dir.value().size(), 2);
    EXPECT_TRUE(dir.value()[0].previewable());
    EXPECT_TRUE(dir.value()[1].problem.contains("0x42"));
    auto broken = b;
    broken.replace(0, 4, "WAD2");
    EXPECT_FALSE(gams::wad::directory(broken));
    EXPECT_FALSE(gams::wad::directory(b.left(11)));
    EXPECT_FALSE(gams::wad::directory(b.chopped(1)));
    for (int bad : {-1, 65537, 0x7fffffff}) {
        broken = b;
        put(broken, 4, bad);
        EXPECT_FALSE(gams::wad::directory(broken));
    }
    int table = number(b, 8);
    for (auto [at, value] :
         QList<QPair<int, int>>{{table, -4}, {table, table + 1}, {table + 4, 0x7fffffff}, {table + 8, 7}}) {
        broken = b;
        put(broken, at, value);
        auto d = gams::wad::directory(broken);
        ASSERT_TRUE(d);
        EXPECT_FALSE(d.value().first().previewable());
        EXPECT_EQ(d.value().last().name, "NOTES");
    }
    broken = b;
    broken[table + 13] = 1;
    auto d = gams::wad::directory(broken);
    ASSERT_TRUE(d);
    EXPECT_TRUE(d.value().first().problem.contains("Compressed"));
}
TEST(Wad, BadMipIsIsolatedAndBoundedByItsOwnEntry) {
    auto b = read(sample("workshop.wad"));
    int table = number(b, 8), p = number(b, table);
    auto rejected = [&](QByteArray data) {
        auto d = gams::wad::directory(data);
        ASSERT_TRUE(d);
        EXPECT_FALSE(d.value()[0].previewable());
        EXPECT_TRUE(d.value()[1].previewable());
    };
    for (auto [at, value] : QList<QPair<int, int>>{
             {p + 16, -1}, {p + 20, 16384}, {p + 24, 39}, {p + 28, 40}, {p + 36, -1}, {table + 4, 45}}) {
        auto data = b;
        put(data, at, value);
        if (at == table + 4)
            put(data, table + 8, value);
        rejected(data);
    }
    auto mismatch = b;
    mismatch[p] = 'X';
    rejected(mismatch);
    int pal = p + number(b, p + 36) + 16 * 12;
    auto badPal = b;
    qToLittleEndian<quint16>(255, badPal.data() + pal);
    rejected(badPal);
    auto shortPal = b;
    put(shortPal, table + 4, pal + 2 + 767 - p);
    put(shortPal, table + 8, pal + 2 + 767 - p);
    rejected(shortPal);
    auto same = b;
    same.replace(number(b, table + 32), 16, b.mid(p, 16));
    same.replace(table + 48, 16, b.mid(p, 16));
    auto duplicates = gams::wad::directory(same);
    ASSERT_TRUE(duplicates);
    EXPECT_EQ(duplicates.value()[0].name, duplicates.value()[1].name);
    EXPECT_TRUE(duplicates.value()[1].previewable());
}
TEST(Wad, BspStillResolvesFirstArchiveInConfiguredOrder) {
    QTemporaryDir tmp;
    auto bytes = read(sample("sdk_tile.wad"));
    int table = number(bytes, 8), p = number(bytes, table);
    QByteArray name(16, 0);
    name.replace(0, 4, "GRID");
    bytes.replace(p, 16, name);
    bytes.replace(table + 16, 16, name);
    auto first = tmp.filePath("first.wad"), second = tmp.filePath("second.wad");
    ASSERT_TRUE(write(first, bytes));
    bytes[p + number(bytes, p + 24)] = char(93);
    ASSERT_TRUE(write(second, bytes));
    auto bsp = fixture::bsp();
    for (bool reverse : {false, true}) {
        auto s = gams::importScene(bsp, reverse ? QStringList{second, first} : QStringList{first, second});
        ASSERT_TRUE(s) << s.error().message.toStdString();
        auto t = s.value()["textures"].toArray().first().toObject();
        auto pixels = QByteArray::fromBase64(t["indices"].toString().toLatin1());
        ASSERT_FALSE(pixels.isEmpty());
        EXPECT_EQ(quint8(pixels[0]), reverse ? 93 : 23);
    }
}
} // namespace
