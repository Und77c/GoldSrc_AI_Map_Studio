#include "tests/fixtures/synthetic.h"
#include "core/assets/index.h"
#include "core/spr_core/sprite.h"
#include "tests/fixtures/preview.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtEndian>
#include <gtest/gtest.h>
using namespace gams;
namespace {
QString fixture(QString path) { return QStringLiteral(GAMS_FIXTURE_DIR "/") + path; }
QByteArray bytes(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}
void integer(QByteArray& b, int pos, int value) { qToLittleEndian<qint32>(value, b.data() + pos); }
bool write(const QString& p, const QByteArray& b) {
    QFile f(p);
    return f.open(QIODevice::WriteOnly) && f.write(b) == b.size();
}
const assets::Reference* ref(const assets::Index& index, QString stage, QString name) {
    for (const auto& r : index.references)
        if (r.stage == stage && r.name.compare(name, Qt::CaseInsensitive) == 0)
            return &r;
    return nullptr;
}
TEST(Sprite, ReadsSdkAndMixedFrameGroups) {
    auto sdk = spr::open(fixture("spr/sdk_signal.spr"));
    ASSERT_TRUE(sdk) << sdk.error().message.toStdString();
    EXPECT_EQ(sdk.value().frames.size(), 2);
    EXPECT_EQ(sdk.value().maximum, QSize(32, 32));
    auto s = spr::open(fixture("spr/beacon.spr"));
    ASSERT_TRUE(s);
    EXPECT_EQ(s.value().groups, 2);
    ASSERT_EQ(s.value().frames.size(), 4);
    EXPECT_EQ(s.value().frames[0].member, -1);
    EXPECT_NEAR(s.value().frames[1].seconds, .08, .00001);
    EXPECT_NEAR(s.value().frames[2].seconds, .12, .00001);
    EXPECT_NEAR(s.value().frames[3].seconds, .20, .00001);
    EXPECT_EQ(s.value().frames[2].origin, QPoint(-24, 24));
    EXPECT_EQ(s.value().extent, QRect(-32, -32, 64, 64));
    EXPECT_TRUE(s.value().image(4).isNull());
    EXPECT_EQ(s.value().sha256.size(), 64);
}
TEST(Sprite, PreviewKeepsWholeFileAndDecodesOnlyDeclaredFrames) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto path = tmp.filePath("tail.spr");
    const auto original = bytes(fixture("spr/beacon.spr"));
    const auto clean = spr::parse(original);
    ASSERT_TRUE(clean);
    for (const auto& tail : {QByteArray("\n\n"), QByteArray(54, 0), QByteArray(74, 'x'), QByteArray(194, '\x9f')}) {
        const auto full = original + tail;
        ASSERT_TRUE(write(path, full));
        auto preview = spr::openForPreview(path);
        ASSERT_TRUE(preview);
        const auto& s = preview.value();
        EXPECT_EQ(s.trailingBytes, tail.size());
        EXPECT_EQ(s.bytes, full);
        EXPECT_EQ(s.sha256, QString::fromLatin1(QCryptographicHash::hash(full, QCryptographicHash::Sha256).toHex()));
        ASSERT_EQ(s.frames.size(), clean.value().frames.size());
        for (int i = 0; i < s.frames.size(); ++i)
            EXPECT_EQ(s.image(i), clean.value().image(i));
        EXPECT_FALSE(spr::open(path));
        EXPECT_FALSE(assets::validatePlacement(path));
        EXPECT_EQ(bytes(path), full);
    }
}
TEST(Sprite, PreviewRejectsTruncationBadBoundsPaletteAndSignature) {
    QTemporaryDir tmp;
    const auto path = tmp.filePath("invalid.spr");
    auto original = bytes(fixture("spr/beacon.spr"));
    ASSERT_GT(original.size(), 5100);
    auto fail = [&](QByteArray data, const QString& reason) {
        ASSERT_TRUE(write(path, data));
        auto result = spr::openForPreview(path);
        ASSERT_FALSE(result);
        EXPECT_TRUE(result.error().message.contains(reason)) << result.error().message.toStdString();
    };
    fail("IDSP", "截断");
    fail("bad file", "文件头");
    fail(original.chopped(1), "截断");
    fail(bytes(fixture("mdl/workshop_fan.mdl")), "MDL");
    auto bad = original + "\n\n";
    integer(bad, 822, 9999);
    fail(bad, "越界");
    bad = original + "\n\n";
    integer(bad, 40, 0);
    fail(bad, "调色板");
    bad = original;
    integer(bad, 4, 1);
    fail(bad, "版本 1");
    QFile huge(path);
    ASSERT_TRUE(huge.open(QIODevice::WriteOnly));
    ASSERT_TRUE(huge.resize(64 * 1024 * 1024 + 1));
    huge.close();
    const auto size = spr::openForPreview(path);
    ASSERT_FALSE(size);
    EXPECT_EQ(size.error().code, "sprite.size");
}
TEST(Sprite, PaletteModesAndTransparency) {
    auto b = bytes(fixture("spr/beacon.spr"));
    ASSERT_GT(b.size(), 900);
    for (int format = 0; format < 4; ++format) {
        integer(b, 12, format);
        auto s = spr::parse(b);
        ASSERT_TRUE(s);
        auto im = s.value().image(0), raw = s.value().image(0, true);
        EXPECT_EQ(im.pixelIndex(0, 0), 255);
        EXPECT_EQ(qAlpha(raw.color(255)), 255);
        EXPECT_EQ(qAlpha(im.color(255)), format == 3 ? 0 : 255);
        EXPECT_EQ(qAlpha(im.color(73)), format == 2 ? 73 : 255);
        EXPECT_EQ(qBlue(im.color(73)), format == 2 ? qBlue(raw.color(255)) : qBlue(raw.color(73)));
    }
}
TEST(Sprite, RejectsTruncatedAndInconsistentRecords) {
    auto b = bytes(fixture("spr/beacon.spr"));
    ASSERT_GT(b.size(), 5100);
    for (int n : {0, 7, 39, 41, 809, 816, 825, 4999, int(b.size() - 1)})
        EXPECT_FALSE(spr::parse(b.first(n)));
    for (auto change : QList<QPair<int, int>>{{4, 1},
                                              {8, 7},
                                              {12, 5},
                                              {16, 0x7fc00000},
                                              {20, -1},
                                              {28, 9000},
                                              {810, 5},
                                              {822, 9999},
                                              {4930, -1},
                                              {4938, 0}}) {
        auto bad = b;
        integer(bad, change.first, change.second);
        EXPECT_FALSE(spr::parse(bad)) << change.first;
    }
}
TEST(AssetIndex, LargeInventoryKeepsPathsAndPrioritizesReferences) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    Project p;
    p.root = tmp.path();
    QFile large(tmp.filePath("huge.wav"));
    ASSERT_TRUE(large.open(QIODevice::WriteOnly));
    ASSERT_TRUE(large.resize(2LL * 1024 * 1024 * 1024 + 1));
    large.close();
    ASSERT_TRUE(QFile::copy(fixture("spr/beacon.spr"), tmp.filePath("beacon.spr")));
    const auto doc = MapDocument::parse("{\n\"classname\" \"env_sprite\"\n\"model\" \"beacon.spr\"\n}\n");
    ASSERT_TRUE(doc);
    auto result = assets::scan(p, doc.value());
    ASSERT_TRUE(result) << result.error().message.toStdString();
    const auto& index = result.value();
    EXPECT_EQ(index.files.size(), 2);
    EXPECT_EQ(index.deferredFiles, 1);
    EXPECT_FALSE(index.inventoryOnly);
    const auto* sprite = ref(index, "MAP", "beacon.spr");
    ASSERT_TRUE(sprite && !sprite->candidates.isEmpty());
    EXPECT_EQ(sprite->status, "Resolved");
    EXPECT_EQ(sprite->candidates.first().hash.size(), 64);
    EXPECT_EQ(index.selectedFiles, 1);
    EXPECT_EQ(index.json()["deferred_files"].toInt(), 1);
    EXPECT_FALSE(assets::scan(p, doc.value(), "frozen"));
    const auto sound = MapDocument::parse("{\n\"classname\" \"ambient_generic\"\n\"message\" \"huge.wav\"\n}\n");
    ASSERT_TRUE(sound);
    auto limited = assets::scan(p, sound.value());
    ASSERT_TRUE(limited);
    EXPECT_TRUE(limited.value().inventoryOnly);
    EXPECT_EQ(limited.value().files.size(), 2);
    EXPECT_TRUE(limited.value().references.isEmpty());
    EXPECT_TRUE(limited.value().mapHash.isEmpty());
}
TEST(AssetIndex, MapWadPriorityLocationsAndBuildBsp) {
    auto p = Project::open(fixture("spr/project.gams"));
    ASSERT_TRUE(p);
    auto project = p.value();
    project.bsp = fixture("compiled/room.bsp");
    auto r = assets::scan(project, {}, "fixture-build");
    ASSERT_TRUE(r);
    auto& idx = r.value();
    auto output = qEnvironmentVariable("GAMS_P43_INDEX");
    if (!output.isEmpty())
        ASSERT_TRUE(write(output, QJsonDocument(idx.json()).toJson()));
    auto tex = ref(idx, "MAP", "GAMS_RELAY");
    ASSERT_TRUE(tex);
    EXPECT_EQ(tex->status, "Conflict");
    ASSERT_EQ(tex->candidates.size(), 2);
    EXPECT_EQ(tex->sites.size(), 6);
    EXPECT_TRUE(tex->sites[0].contains("brush 0"));
    EXPECT_TRUE(idx.files[tex->candidates[0].file].path.endsWith("workshop.wad"));
    EXPECT_EQ(tex->candidates[0].member, 0);
    auto s = ref(idx, "MAP", "beacon.spr");
    ASSERT_TRUE(s);
    EXPECT_EQ(s->status, "Resolved");
    auto missing = ref(idx, "MAP", "missing_glow.spr");
    ASSERT_TRUE(missing);
    EXPECT_EQ(missing->status, "Missing");
    EXPECT_TRUE(std::any_of(idx.references.cbegin(), idx.references.cend(),
                            [](auto& e) { return e.stage == "BSP" && e.sites.join(" ").contains("face 0"); }));
    EXPECT_EQ(idx.mapHash.size(), 64);
    EXPECT_EQ(idx.bspHash.size(), 64);
    EXPECT_EQ(idx.json()["build_id"].toString(), "fixture-build");
    std::reverse(project.wads.begin(), project.wads.end());
    auto reversed = assets::scan(project);
    ASSERT_TRUE(reversed);
    auto alt = ref(reversed.value(), "MAP", "GAMS_RELAY");
    ASSERT_TRUE(alt);
    EXPECT_TRUE(reversed.value().files[alt->candidates[0].file].path.endsWith("alternate.wad"));
}
TEST(AssetIndex, Utf8PathsAndBrokenSoundsMatchCompilerPreflight) {
    QTemporaryDir tmp;
    Project p;
    p.root = tmp.path();
    ASSERT_TRUE(QDir(p.root).mkdir("sound"));
    ASSERT_TRUE(write(tmp.filePath("sound/水声.wav"), fixture::pcmWave()));
    ASSERT_TRUE(QFile::copy(fixture("spr/beacon.spr"), tmp.filePath("信标.spr")));
    ASSERT_TRUE(write(tmp.filePath("sound/broken.wav"), fixture::pcmWave().first(16)));
    const auto doc = MapDocument::parse(QStringLiteral(R"({
"classname" "worldspawn"
}
{
"classname" "env_sprite"
"model" "信标.spr"
}
{
"classname" "ambient_generic"
"message" "水声.wav"
}
{
"classname" "ambient_generic"
"message" "broken.wav"
}
)").toUtf8());
    ASSERT_TRUE(doc);
    const auto problems = assets::checkEntityResources(doc.value(), {p.root}, {});
    ASSERT_EQ(problems.size(), 1);
    EXPECT_EQ(problems.first().code, "asset.invalid");
    const auto scan = assets::scan(p, doc.value());
    ASSERT_TRUE(scan);
    const auto& index = scan.value();
    const auto* broken = ref(index, "MAP", "broken.wav");
    ASSERT_TRUE(broken);
    EXPECT_EQ(broken->status, "Invalid");
    EXPECT_EQ(index.unresolved, 1);
    for (const auto& name : {QStringLiteral("水声.wav"), QStringLiteral("信标.spr")}) {
        const auto* found = ref(index, "MAP", name);
        ASSERT_TRUE(found);
        EXPECT_EQ(found->status, "Resolved");
    }
}
TEST(AssetIndex, LiveMapDefersUnreferencedContentButFrozenScanVerifiesIt) {
    QTemporaryDir tmp;
    Project p;
    p.root = tmp.path();
    const auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    QFile unused(tmp.filePath("unused.wav"));
    ASSERT_TRUE(unused.open(QIODevice::WriteOnly));
    ASSERT_TRUE(unused.resize(64 * 1024 * 1024));
    unused.close();
    QElapsedTimer timer;
    timer.start();
    const auto live = assets::scan(p, doc.value());
    qInfo("live_index_64m_us=%lld", qlonglong(timer.nsecsElapsed()/1000));
    ASSERT_TRUE(live);
    EXPECT_EQ(live.value().deferredFiles, 1);
    ASSERT_EQ(live.value().files.size(), 1);
    EXPECT_TRUE(live.value().files.first().metadataOnly());
    const auto archived = assets::scan(p, doc.value(), "history");
    ASSERT_TRUE(archived);
    EXPECT_EQ(archived.value().deferredFiles, 0);
    EXPECT_EQ(archived.value().files.first().hash.size(), 64);
}
TEST(AssetIndex, FindsAmbientWavInConfiguredSoundDirectory) {
    QTemporaryDir tmp;
    Project project;
    project.root = tmp.path();
    project.assetRoots = {tmp.filePath("library")};
    ASSERT_TRUE(QDir().mkpath(tmp.filePath("library/sound/ambience")));
    ASSERT_TRUE(write(tmp.filePath("library/sound/ambience/room.wav"), fixture::pcmWave()));
    const auto map = MapDocument::parse(R"({
"classname" "worldspawn"
}
{
"classname" "ambient_generic"
"message" "ambience/room.wav"
}
)");
    ASSERT_TRUE(map);
    const auto index = assets::scan(project, map.value());
    ASSERT_TRUE(index);
    const auto* sound = ref(index.value(), "MAP", "ambience/room.wav");
    ASSERT_NE(sound, nullptr);
    EXPECT_EQ(sound->type, "WAV");
    EXPECT_EQ(sound->status, "Resolved");
}
TEST(AssetIndex, RootPrioritySidecarsTraversalAndRescan) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QString a = tmp.filePath("a"), b = tmp.filePath("b");
    ASSERT_TRUE(QDir().mkpath(a));
    ASSERT_TRUE(QDir().mkpath(b));
    ASSERT_TRUE(QFile::copy(fixture("spr/beacon.spr"), a + "/beacon.spr"));
    ASSERT_TRUE(QFile::copy(fixture("spr/sdk_signal.spr"), b + "/beacon.spr"));
    auto model = bytes(fixture("mdl/workshop_fan.mdl"));
    ASSERT_GT(model.size(), 244);
    integer(model, 180, 0);
    ASSERT_TRUE(write(a + "/fan.mdl", model));
    Project p;
    p.root = tmp.path();
    p.assetRoots = {a, b};
    p.map = tmp.filePath("test.map");
    QByteArray map = "{\n\"classname\" \"worldspawn\"\n}\n";
    for (auto name : {"BEACON.spr", "beacon.spr", "fan.mdl", "FAN.mdl", "../outside.spr", "*2", "!dynamic"})
        map += "{\n\"classname\" \"env_sprite\"\n\"model\" \"" + QByteArray(name) + "\"\n}\n";
    ASSERT_TRUE(write(p.map, map));
    auto r = assets::scan(p);
    ASSERT_TRUE(r);
    auto s = ref(r.value(), "MAP", "beacon.spr");
    ASSERT_TRUE(s);
    EXPECT_EQ(s->sites.size(), 2);
    EXPECT_EQ(s->status, "Conflict");
    ASSERT_EQ(s->candidates.size(), 2);
    auto hash = s->candidates[0].hash;
    for (auto pair : QList<QPair<QString, QString>>{
             {"../outside.spr", "Invalid"}, {"*2", "Internal"}, {"!dynamic", "Unknown"}}) {
        auto item = ref(r.value(), "MAP", pair.first);
        ASSERT_TRUE(item);
        EXPECT_EQ(item->status, pair.second);
    }
    auto side = ref(r.value(), "MDL", "fanT.mdl");
    ASSERT_TRUE(side);
    EXPECT_EQ(side->status, "Missing");
    ASSERT_TRUE(ref(r.value(), "MAP", "fan.mdl"));
    EXPECT_EQ(ref(r.value(), "MAP", "fan.mdl")->status, "Invalid");
    EXPECT_EQ(ref(r.value(), "MAP", "fan.mdl")->sites.size(), 2);
    ASSERT_TRUE(QFile::copy(a + "/beacon.spr", a + "/copy.spr"));
    auto more = map + "{\n\"classname\" \"env_sprite\"\n\"model\" \"copy.spr\"\n}\n";
    auto doc = MapDocument::parse(more);
    ASSERT_TRUE(doc);
    auto dup = assets::scan(p, doc.value());
    ASSERT_TRUE(dup);
    EXPECT_EQ(dup.value().selectedFiles, r.value().selectedFiles + 1);
    EXPECT_EQ(dup.value().uniqueContents, r.value().uniqueContents);
    std::reverse(p.assetRoots.begin(), p.assetRoots.end());
    auto other = assets::scan(p);
    ASSERT_TRUE(other);
    EXPECT_NE(ref(other.value(), "MAP", "beacon.spr")->candidates[0].hash, hash);
    ASSERT_TRUE(write(b + "/beacon.spr", "damaged"));
    auto changed = assets::scan(p);
    ASSERT_TRUE(changed);
    EXPECT_EQ(ref(changed.value(), "MAP", "beacon.spr")->status, "Invalid");
    EXPECT_EQ(bytes(p.map), map);
}
TEST(AssetIndex, BspEmbeddedExternalAndUnusedSlot) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    Project p;
    p.root = tmp.path();
    p.bsp = tmp.filePath("slots.bsp");
    auto b = fixture::previewBsp();
    ASSERT_TRUE(write(p.bsp, b));
    auto built = assets::scan(p);
    ASSERT_TRUE(built);
    auto grid = ref(built.value(), "BSP", "GRID");
    ASSERT_TRUE(grid);
    EXPECT_EQ(grid->status, "Embedded");
    EXPECT_TRUE(grid->candidates.isEmpty());
    QByteArray lump(52, 0);
    fixture::put(lump, 0, 2);
    fixture::put(lump, 4, 12);
    fixture::put(lump, 8, -1);
    lump.replace(12, 4, "GRID");
    fixture::put(lump, 28, 16);
    fixture::put(lump, 32, 16);
    fixture::replaceLump(b, 2, lump);
    ASSERT_TRUE(write(p.bsp, b));
    p.wads = {fixture("room/grid.wad")};
    auto external = assets::scan(p);
    ASSERT_TRUE(external);
    grid = ref(external.value(), "BSP", "GRID");
    ASSERT_TRUE(grid);
    EXPECT_EQ(grid->status, "Resolved");
    ASSERT_EQ(grid->candidates.size(), 1);
    auto empty = ref(external.value(), "BSP", "1");
    ASSERT_TRUE(empty);
    EXPECT_EQ(empty->status, "Empty slot");
    EXPECT_TRUE(empty->sites.first().contains("unused"));
    // The snapshot hash changes when only the texture lump changes.
    EXPECT_NE(external.value().bspHash, built.value().bspHash);
}
} // namespace
