#include "tests/fixtures/synthetic.h"
#include "services/compiler/build.h"
#include "services/compiler/history.h"
#include "core/map_core/source.h"
#include "core/map_core/brush_mesh.h"
#include "tests/fixtures/fan_model_files.h"
#include <QtCore/private/qzipreader_p.h>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <numbers>
#include <cmath>
#include <gtest/gtest.h>
using namespace gams;
namespace {
struct CompilerBuild : testing::Test {
    QTemporaryDir root;
    BuildRequest req;
    MockAdapter adapter;
    QByteArray data = "{\n\"classname\" \"worldspawn\"\n\"wad\" \"C:\\original\\brick.wad;\"\n}\n";
    void SetUp() override {
        req.project.root = root.path();
        req.project.map = root.filePath("source.map");
        req.project.rad = root.filePath("lights.rad");
        req.project.wads << root.filePath("brick.wad");
        ASSERT_TRUE(writeFile(req.project.map, data));
        ASSERT_TRUE(writeFile(req.project.rad, "light"));
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_FIXTURE_DIR "/room/grid.wad"), req.project.wads.first()));
        req.toolDirectory = MOCK_DIR;
    }
    QByteArray read(QString path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return f.readAll();
    }
    bool has(const BuildResult& r, QString code) {
        for (auto& f : r.report.items)
            if (f.rule_id == code)
                return true;
        return false;
    }
    void verifyZip(const QString& directory, const QJsonObject& manifest) {
        ASSERT_EQ(manifest["package_archive"].toString(), "package.zip");
        const auto files = manifest["package_files"].toObject();
        ASSERT_TRUE(files.contains("maps/level.bsp"));
        QZipReader zip(directory + "/package.zip");
        const auto entries = zip.fileInfoList();
        ASSERT_EQ(entries.size(), files.size());
        QSet<QString> seen;
        for (const auto& entry : entries) {
            ASSERT_TRUE(entry.isFile && files.contains(entry.filePath));
            EXPECT_FALSE(seen.contains(entry.filePath));
            seen.insert(entry.filePath);
            EXPECT_EQ(zip.fileData(entry.filePath), read(directory + "/package/" + entry.filePath))
                << entry.filePath.toStdString();
        }
        EXPECT_EQ(zip.status(), QZipReader::NoError);
    }
};
} // namespace
TEST_F(CompilerBuild, Map2CurveBuildsClosedSegmentsInPrivateCopyAndReplaysArchivedTemplate) {
    const auto path = root.filePath("曲线 template.map");
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_FIXTURE_DIR "/room/curve-template.map"), path));
    const auto original = read(path);
    req.map2Curve = Map2CurveOptions{path, 48, 6};
    req.single = Stage::CSG;
    auto first = build(req, adapter);
    ASSERT_EQ(first.status, "succeeded") << read(first.directory + "/build.log").toStdString();
    const auto staged = MapDocument::read(first.directory + "/level.map");
    ASSERT_TRUE(staged);
    const auto& brushes = staged.value().entities().first().brushes;
    ASSERT_EQ(brushes.size(), 6);
    QList<QVector3D> previousEnd;
    for (const auto& brush : brushes) {
        QList<BrushPolygon> mesh;
        QVector3D low, high;
        ASSERT_TRUE(meshBrushPlanes(brush, mesh, low, high));
        EXPECT_NEAR(low.z(), 0, .001);
        EXPECT_NEAR(high.z(), 16, .001);
        for (const auto& face : brush.faces)
            EXPECT_EQ(staged.value().view(face.texture).toByteArray(), "GRID");
        for (const auto point : previousEnd)
            EXPECT_TRUE(std::any_of(mesh[0].vertices.cbegin(), mesh[0].vertices.cend(),
                                    [&](QVector3D v) { return (v - point).length() < .001f; }));
        previousEnd = mesh[1].vertices;
    }
    for (auto vertex : previousEnd) {
        EXPECT_NEAR(vertex.y(), 0, .001);
        EXPECT_TRUE(std::abs(vertex.x() + 16) < .001 || std::abs(vertex.x()) < .001);
    }
    EXPECT_EQ(read(req.project.map), data);
    EXPECT_EQ(read(path), original);
    EXPECT_EQ(read(first.directory + "/snapshot/level.map"), data);
    req.seedDirectory = first.directory;
    req.single = Stage::BSP;
    ASSERT_EQ(build(req, adapter).status, "succeeded");
    req.map2Curve->turnRight = true;
    EXPECT_TRUE(has(build(req, adapter), "build.map2curve"));
    req.map2Curve->turnRight = false;
    req.map2Curve->angle = 45.;
    EXPECT_TRUE(has(build(req, adapter), "build.map2curve"));
    // Simulate a pre-angle manifest and verify that its stored geometry still replays.
    auto record = QJsonDocument::fromJson(read(first.directory + "/manifest.json")).object();
    auto options = record["options"].toObject();
    auto curve = options["map2curve"].toObject();
    EXPECT_EQ(curve.take("angle").toDouble(), 90.);
    EXPECT_EQ(curve.take("turn_right"), QJsonValue(false));
    options["map2curve"] = curve;
    record["options"] = options;
    ASSERT_TRUE(writeFile(first.directory + "/manifest.json", QJsonDocument(record).toJson()));
    auto restored = readHistoricalBuild(record);
    ASSERT_TRUE(restored && restored.value().request.map2Curve);
    EXPECT_EQ(restored.value().request.map2Curve->angle, 90.);
    req = restored.value().request;
    req.project.root = root.path();
    req.project.map = root.filePath("source.map");
    req.snapshotBuild = first.directory;
    req.expectedSnapshotId = record["snapshot_id"].toString();
    req.expectedStages = record["stages"].toArray();
    ASSERT_TRUE(QFile::remove(path)); // The exact rerun must use its own archived template.
    const auto replay = build(req, adapter);
    ASSERT_EQ(replay.status, "succeeded") << read(replay.directory + "/build.log").toStdString();
    EXPECT_EQ(read(replay.directory + "/level.map"), staged.value().originalBytes());
    ASSERT_TRUE(writeFile(first.directory + "/map2curve-template.map", data));
    EXPECT_TRUE(has(build(req, adapter), "build.map2curve"));
}

TEST_F(CompilerBuild, Map2CurveUsesRequestedSweepIncludingCustomAndClosedRing) {
    req.single = Stage::CSG;
    const auto path = QStringLiteral(GAMS_FIXTURE_DIR "/room/curve-template.map");
    for (bool turnRight : {false, true}) {
        for (double angle : {45., 90., 180., 67.25, 270., 360.}) {
            SCOPED_TRACE(angle);
            SCOPED_TRACE(turnRight);
            req.map2Curve = Map2CurveOptions{path, 48, 8, angle, turnRight};
            const auto result = build(req, adapter);
            ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
            const auto saved = QJsonDocument::fromJson(read(result.directory + "/manifest.json")).object();
            const auto restored = readHistoricalBuild(saved);
            ASSERT_TRUE(restored && restored.value().request.map2Curve);
            EXPECT_EQ(restored.value().request.map2Curve->angle, angle);
            EXPECT_EQ(restored.value().request.map2Curve->turnRight, turnRight);
            const auto doc = MapDocument::read(result.directory + "/level.map");
            ASSERT_TRUE(doc);
            const auto& brushes = doc.value().entities().first().brushes;
            ASSERT_EQ(brushes.size(), 8);
            for (int segment = 0; segment < brushes.size(); ++segment) {
                QList<BrushPolygon> mesh;
                QVector3D low, high;
                ASSERT_TRUE(meshBrushPlanes(brushes[segment], mesh, low, high));
                // Check the four vertices at both ends of every sector against the ideal radii.
                for (int end : {0, 1}) {
                    const double radians = angle * (segment + end) / 8 * std::numbers::pi / 180;
                    for (int radius : {48, 64}) {
                        for (int z : {0, 16}) {
                            const QVector3D corner(float(-64 + radius * std::sin(radians)),
                                                   float(turnRight ? -112 + radius * std::cos(radians) : -radius * std::cos(radians)), float(z));
                            EXPECT_TRUE(std::any_of(mesh[end].vertices.cbegin(), mesh[end].vertices.cend(),
                                                    [&](QVector3D v) { return (corner - v).length() < .002f; }));
                        }
                    }
                }
            }
        }
    }
    for (const auto& invalid : {Map2CurveOptions{path, 48, 1, 180.}, Map2CurveOptions{path, 48, 2, 360.},
                                Map2CurveOptions{path, 48, 8, 0.}, Map2CurveOptions{path, 48, 8, 361.}}) {
        req.map2Curve = invalid;
        const auto result = build(req, adapter);
        EXPECT_TRUE(has(result, "build.map2curve"));
        EXPECT_FALSE(QFileInfo::exists(result.directory + "/level.p0"));
    }
}

TEST_F(CompilerBuild, Map2CurveBendsCompositeProfileBeforeMap2Prop) {
    const auto path = root.filePath("profile.map");
    MapDraft profile(MapDocument::parse(data).value());
    ASSERT_TRUE(profile.addBox({-64, 0, 0}, {-32, 16, 8}, "GRID"));
    ASSERT_TRUE(profile.addPrimitive(BrushPrimitive::Wedge, {-64, 0, 8}, {-32, 16, 24}, 0, 4, "SLOPE"));
    ASSERT_TRUE(writeFile(path, profile.document().originalBytes()));
    auto input = data + "{\n\"classname\" \"func_map2prop\"\n\"outname\" \"fan\"\n" +
                 profile.document().view(profile.document().entities().first().brushes.first().span).toByteArray() + "\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, input));
    req.map2Curve = Map2CurveOptions{path, 64, 3};
    req.useMap2Prop = true;
    req.map2PropProgram = req.studioMdlProgram = adapter.resolveProgram(Stage::CSG, MOCK_DIR);
    const auto result = build(req, adapter);
    ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
    const auto manifest = QJsonDocument::fromJson(read(result.directory + "/manifest.json")).object();
    EXPECT_EQ(manifest["map2curve"].toObject()["map_sha256"], manifest["map2prop"].toObject()["input_sha256"]);
    EXPECT_TRUE(manifest["package_files"].toObject().contains("models/map2prop/fan.mdl"));
    const auto map = MapDocument::read(result.directory + "/level.map");
    ASSERT_TRUE(map);
    const auto& brushes = map.value().entities().first().brushes;
    ASSERT_EQ(brushes.size(), 6);
    for (int i = 0; i < brushes.size(); ++i) {
        QList<BrushPolygon> mesh;
        QVector3D low, high;
        ASSERT_TRUE(meshBrushPlanes(brushes[i], mesh, low, high));
        EXPECT_NEAR(high.z(), i % 2 ? 24 : 8, .001);
    }
    EXPECT_EQ(read(req.project.map), input);
}

TEST_F(CompilerBuild, BadCurveStopsBeforeCsgAndDisabledBuildUsesOriginal) {
    req.single = Stage::CSG;
    const auto path = root.filePath("template.map");
    req.map2Curve = Map2CurveOptions{path, 64, 4};
    auto invalid = [&] {
        const auto result = build(req, adapter);
        EXPECT_TRUE(has(result, "build.map2curve"));
        EXPECT_FALSE(QFileInfo::exists(result.directory + "/level.p0"));
        EXPECT_EQ(read(req.project.map), data);
    };
    invalid();
    ASSERT_TRUE(writeFile(path, data));
    invalid();
    req.map2Curve->segments = 0;
    invalid();
    req.map2Curve.reset();
    const auto plain = build(req, adapter);
    EXPECT_EQ(plain.status, "succeeded");
    EXPECT_FALSE(QFileInfo::exists(plain.directory + "/map2curve-template.map"));
    EXPECT_TRUE(MapDocument::read(plain.directory + "/level.map").value().entities().first().brushes.isEmpty());
}

TEST_F(CompilerBuild, Map2PropConvertsBeforeCsgAndPackagesModelFamily) {
    const auto room = MapDocument::read(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    ASSERT_TRUE(room);
    const auto brush = room.value().entities().first().brushes.first().span;
    auto input = room.value().originalBytes();
    input.replace("grid.wad", "brick.wad");
    input += "{\n\"classname\" \"env_sprite\"\n\"model\" \"models/map2prop/fan.mdl\"\n\"origin\" \"0 0 32\"\n}\n";
    input += "{\n\"classname\" \"func_map2prop\"\n\"outname\" \"fan\"\n" + room.value().view(brush).toByteArray() + "\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, input));
    req.useMap2Prop = true;
    const auto mock = adapter.resolveProgram(Stage::CSG, MOCK_DIR);
    req.map2PropProgram = qEnvironmentVariable("GAMS_TEST_MAP2PROP", mock);
    req.studioMdlProgram = qEnvironmentVariable("GAMS_TEST_STUDIOMDL", mock);
    req.single = Stage::CSG;
    const auto native = qEnvironmentVariable("GAMS_TEST_MAP2PROP_ZHLT");
    auto backend = adapterFor(native.isEmpty() ? Family::Mock : Family::ZHLT);
    if (!native.isEmpty()) req.toolDirectory = native;
    const auto csg = build(req, *backend);
    ASSERT_EQ(csg.status, "succeeded") << read(csg.directory + "/build.log").toStdString();
    EXPECT_EQ(read(req.project.map), input);
    EXPECT_TRUE(read(csg.directory + "/level.map").contains("models/map2prop/fan.mdl"));
    EXPECT_FALSE(read(csg.directory + "/level.map").contains("func_map2prop"));
    req.seedDirectory = csg.directory;
    req.single = Stage::BSP;
    const auto bsp = build(req, *backend);
    ASSERT_EQ(bsp.status, "succeeded") << read(bsp.directory + "/build.log").toStdString();
    const auto manifest = QJsonDocument::fromJson(read(bsp.directory + "/manifest.json")).object();
    verifyZip(bsp.directory, manifest);
    const auto files = manifest["package_files"].toObject();
    EXPECT_TRUE(files.contains("models/map2prop/fan.mdl"));
    if (!qEnvironmentVariableIsSet("GAMS_TEST_MAP2PROP")) {
        EXPECT_TRUE(files.contains("models/map2prop/fanT.mdl"));
        EXPECT_TRUE(files.contains("models/map2prop/fan01.mdl"));
    }
    const auto restored = readHistoricalBuild(manifest);
    ASSERT_TRUE(restored);
    EXPECT_TRUE(restored.value().request.useMap2Prop);
    req.snapshotBuild = bsp.directory;
    req.expectedSnapshotId = manifest["snapshot_id"].toString();
    req.expectedStages = manifest["stages"].toArray();
    const auto replay = build(req, *backend);
    ASSERT_EQ(replay.status, "succeeded") << read(replay.directory + "/build.log").toStdString();
    EXPECT_EQ(read(replay.directory + "/package/models/map2prop/fan.mdl"), read(bsp.directory + "/package/models/map2prop/fan.mdl"));
    ASSERT_TRUE(writeFile(bsp.directory + "/map2prop/models/map2prop/fan.mdl", "changed"));
    const auto corrupt = build(req, *backend);
    EXPECT_EQ(corrupt.status, "failed");
    EXPECT_TRUE(has(corrupt, "build.map2prop"));
    EXPECT_FALSE(QFileInfo::exists(corrupt.directory + "/package.zip"));
}
TEST_F(CompilerBuild, Map2PropNeedsToolsOnlyForMarkedMapsAndStopsBeforeCsgOnFailure) {
    req.useMap2Prop = true;
    req.single = Stage::CSG;
    EXPECT_EQ(build(req, adapter).status, "succeeded");
    ASSERT_TRUE(writeFile(req.project.map, data + "{\n\"classname\" \"func_map2prop\"\n}\n"));
    const auto missing = build(req, adapter);
    EXPECT_EQ(missing.status, "failed");
    EXPECT_TRUE(has(missing, "build.map2prop"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/level.p0"));
    req.useMap2Prop = false;
    EXPECT_EQ(build(req, adapter).status, "succeeded");
    // Forward references to generated models get a final preflight against the converted MAP.
    req.useMap2Prop = true;
    req.map2PropProgram = req.studioMdlProgram = adapter.resolveProgram(Stage::CSG, MOCK_DIR);
    ASSERT_TRUE(writeFile(req.project.map, data + "{\n\"classname\" \"env_sprite\"\n"
        "\"model\" \"models/map2prop/missing.mdl\"\n}\n{\n\"classname\" \"func_map2prop\"\n}\n"));
    const auto incomplete = build(req, adapter);
    EXPECT_TRUE(has(incomplete, "asset.missing"));
    EXPECT_FALSE(QFileInfo::exists(incomplete.directory + "/level.p0"));
}
TEST_F(CompilerBuild, HistoryRestoresRelightFromNewAndPreviousManifests) {
    req.options.threads = 3;
    req.stageArguments[Stage::CSG] = "-label \"seed hull\"";
    req.stageArguments[Stage::BSP] = "-threads 4";
    const auto seed = build(req, adapter);
    ASSERT_EQ(seed.status, "succeeded");
    const auto csg = adapter.resolveProgram(Stage::CSG, MOCK_DIR);
    const auto relocated = root.filePath(QFileInfo(csg).fileName());
    ASSERT_TRUE(QFile::copy(csg, relocated));
    req.programs[Stage::CSG] = relocated;
    req.seedDirectory = seed.directory;
    req.single = Stage::RAD;
    req.stageArguments[Stage::RAD] = "-label \"room light\"";
    req.expectedOutputs[Stage::RAD] = "$file.bsp";
    req.fileCopies[Stage::RAD] = {{"$file.bsp", "relit room.bsp"}, {"missing", "disabled", false}};
    const auto first = build(req, adapter);
    ASSERT_EQ(first.status, "succeeded");
    auto manifest = QJsonDocument::fromJson(read(first.directory + "/manifest.json")).object();
    const auto baseline = read(first.directory + "/RAD.stdout.log");
    ASSERT_TRUE(baseline.contains("Invocation: "));
    for (bool legacy : {false, true}) {
        if (legacy) {
            manifest.remove("restore_settings");
            auto prerequisites = manifest["prerequisites"].toArray();
            for (int i = 0; i < prerequisites.size(); ++i) {
                auto row = prerequisites[i].toObject();
                row.remove("verified_program");
                prerequisites[i] = row;
            }
            manifest["prerequisites"] = prerequisites;
        }
        const auto restored = readHistoricalBuild(manifest);
        ASSERT_TRUE(restored) << restored.error().message.toStdString();
        auto replay = restored.value().request;
        EXPECT_EQ(replay.programs.value(Stage::CSG), legacy ? csg : QFileInfo(relocated).canonicalFilePath());
        EXPECT_EQ(restored.value().toolHashes.size(), 3);
        EXPECT_FALSE(replay.includeBsp);
        EXPECT_FALSE(replay.includeCsg);
        EXPECT_FALSE(replay.includeVis);
        EXPECT_TRUE(replay.includeRad);
        EXPECT_EQ(replay.fileCopies[Stage::RAD].size(), legacy ? 1 : 2);
        EXPECT_EQ(replay.seedDirectory, seed.directory);
        replay.project = req.project;
        const auto result = build(replay, adapter);
        ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
        EXPECT_EQ(read(result.directory + "/RAD.stdout.log"), baseline);
        EXPECT_EQ(read(result.directory + "/exports/RAD/relit room.bsp"), read(first.directory + "/exports/RAD/relit room.bsp"));
    }
    manifest["planned_stages"] = QJsonArray{"RAD", "RAD"};
    EXPECT_FALSE(readHistoricalBuild(manifest));
}
TEST_F(CompilerBuild, ResourceErrorsUseDraftAndOrderedRootsBeforeAnyStage) {
    const auto first = root.filePath("first"), second = root.filePath("second");
    for (const auto& dir : {first, second}) ASSERT_TRUE(QDir().mkpath(dir + "/sprites"));
    const auto name = QStringLiteral("/sprites/glow.spr");
    ASSERT_TRUE(writeFile(first + name, "invalid"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_FIXTURE_DIR "/spr/beacon.spr"), second + name));
    auto doc = MapDocument::parse(data +
        "{\n\"classname\" \"env_laser\"\n\"texture\" \"sprites/glow.spr\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(), req.project.map);
    req.draft = BuildMapRevision::capture(draft);
    req.project.assetRoots = {first, second};
    const auto bad = build(req, adapter);
    EXPECT_TRUE(has(bad, "asset.invalid"));
    EXPECT_TRUE(has(bad, "build.resources"));
    EXPECT_FALSE(QFileInfo::exists(bad.directory + "/CSG.stdout.log"));
    const auto recorded = readHistoricalBuild(QJsonDocument::fromJson(read(bad.directory + "/manifest.json")).object());
    ASSERT_TRUE(recorded);
    EXPECT_EQ(recorded.value().request.toolDirectory, req.toolDirectory);
    EXPECT_TRUE(recorded.value().toolHashes.isEmpty());
    req.project.assetRoots = {second, first};
    EXPECT_EQ(build(req, adapter).status, "succeeded");
}
TEST_F(CompilerBuild, PreflightAndPackageReferencedGameFiles) {
    const QString fixtures = QStringLiteral(GAMS_FIXTURE_DIR "/");
    const QDir game(root.filePath("game"));
    for (const auto* dir : {"models/props", "sprites/effects", "sound/ambience"}) ASSERT_TRUE(game.mkpath(dir));
    const auto room = read(fixtures + "room/room.map") + R"(
{
"classname" "ambient_generic"
"origin" "0 0 64"
"message" "ambience/fan.wav"
}
{
"classname" "ambient_generic"
"origin" "0 0 80"
"message" "sound/ambience/fan.wav"
}
{
"classname" "cycler"
"origin" "16 0 16"
"model" "models/props/fan.mdl"
"targetname" "unrelated.wav"
}
{
"classname" "env_sprite"
"origin" "32 0 48"
"model" "sprites/effects/glow.spr"
}
)";
    ASSERT_TRUE(writeFile(req.project.map, room));
    req.project.wads = {fixtures + "room/grid.wad"};
    req.project.rad = fixtures + "room/room.rad";
    req.project.assetRoots = {game.path()};
    const auto original = read(fixtures + "mdl/workshop_fan.mdl");
    ASSERT_GT(original.size(), 244);
    const QString wav = "sound/ambience/fan.wav";
    const auto pcm = QByteArray::fromHex("524946462600000057415645666d74201000000001000100401f0000401f00000100080064617461020000008080");
    auto files = fixture::fanModelFiles(original);
    files["sprites/effects/glow.spr"] = read(fixtures + "spr/beacon.spr");
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        ASSERT_TRUE(writeFile(game.filePath(it.key()), it.value()));
    ASSERT_TRUE(writeFile(game.filePath("sound/ambience/unused.wav"), pcm));
    const auto local = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    auto backend = adapterFor(local.isEmpty() ? Family::Mock : Family::VHLT);
    if (!local.isEmpty()) req.toolDirectory = local;
    const auto missing = build(req, *backend);
    ASSERT_TRUE(has(missing, "asset.missing"));
    const auto log = read(missing.directory + "/build.log");
    EXPECT_TRUE(log.contains("ambient_generic).message") && log.contains(wav.toUtf8()));
    EXPECT_TRUE(read(missing.directory + "/qa.json").contains(wav.toUtf8()));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/CSG.stdout.log"));
    RecordProperty("missing_wav_qa", (missing.directory + "/qa.json").toStdString());

    ASSERT_TRUE(writeFile(game.filePath(wav), pcm));
    files[wav] = pcm;
    req.embedTextures = true;
    auto verifyPackage = [&](const BuildResult& result, bool needsWad) {
        ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
        const auto manifest = QJsonDocument::fromJson(read(result.directory + "/manifest.json")).object();
        const auto packaged = manifest["package_files"].toObject();
        verifyZip(result.directory, manifest);
        const QDir dir(result.directory + "/package");
        EXPECT_EQ(packaged.size(), files.size() + 1 + needsWad);
        for (auto it = files.cbegin(); it != files.cend(); ++it) {
            EXPECT_EQ(read(dir.filePath(it.key())), it.value()) << it.key().toStdString();
            EXPECT_EQ(packaged[it.key()], hashFile(game.filePath(it.key())).value());
        }
        EXPECT_EQ(read(dir.filePath("maps/level.bsp")), read(result.directory + "/level.bsp"));
        EXPECT_EQ(QFileInfo::exists(dir.filePath("grid.wad")), needsWad);
        EXPECT_FALSE(QFileInfo::exists(dir.filePath("sound/ambience/unused.wav")));
        if (needsWad) EXPECT_EQ(read(dir.filePath("grid.wad")), read(req.project.wads.first()));
        RecordProperty(needsWad ? "external_wad_package" : "game_package", dir.path().toStdString());
    };
    verifyPackage(build(req, *backend), local.isEmpty()); // The mock fixture has an external GRID slot.
    if (!local.isEmpty()) {
        req.embedTextures = false;
        req.single = Stage::CSG;
        const auto csg = build(req, *backend);
        ASSERT_EQ(csg.status, "succeeded");
        req.seedDirectory = csg.directory;
        req.single = Stage::BSP;
        req.embedTextures = true;
        verifyPackage(build(req, *backend), true);
    }
    if (qEnvironmentVariableIsSet("GAMS_KEEP_PACKAGE_FIXTURE")) root.setAutoRemove(false);
}
TEST_F(CompilerBuild, PackagesCompleteSkyAndReplaysItFromTheArchive) {
    const QDir fixture(QStringLiteral(GAMS_FIXTURE_DIR "/room"));
    req.project.map = root.filePath("sky-room.map");
    req.project.wads = {fixture.filePath("grid.wad")};
    req.project.rad = fixture.filePath("room.rad");
    auto room = read(fixture.filePath("room.map"));
    room.replace("\"mapversion\"", "\"skyname\" \"testsky\"\n\"mapversion\"");
    // Give the synthetic ceiling its own SKY material.
    const auto ceiling = room.indexOf("( -144 -144 128 )");
    ASSERT_GE(ceiling, 0);
    const auto end = room.indexOf('}', ceiling);
    ASSERT_GT(end, ceiling);
    room.replace(ceiling, end - ceiling, room.mid(ceiling, end - ceiling).replace(" GRID ", " SKY "));
    auto skyWad = read(fixture.filePath("grid.wad"));
    skyWad.replace(QByteArray("GRID\0", 5), QByteArray("SKY\0\0", 5));
    ASSERT_TRUE(writeFile(root.filePath("sky.wad"), skyWad));
    req.project.wads.append(root.filePath("sky.wad"));
    room.replace("grid.wad", "grid.wad;sky.wad");
    room += "\n{\n\"classname\" \"ambient_generic\"\n\"origin\" \"0 0 48\"\n\"message\" \"tone.wav\"\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, room));
    const auto hull = root.filePath("collision settings.hull");
    const QByteArray dimensions = "32 32 72\n64 64 64\n32 32 36\n";
    ASSERT_TRUE(writeFile(hull, dimensions));
    req.stageArguments[Stage::CSG] = "-hullfile \"collision settings.hull\"";
    req.options.threads = 1;
    QDir game(root.filePath("mod")), fallback(root.filePath("base"));
    ASSERT_TRUE(game.mkpath("gfx/env"));
    ASSERT_TRUE(fallback.mkpath("gfx/env"));
    ASSERT_TRUE(game.mkpath("sound"));
    ASSERT_TRUE(writeFile(game.filePath("sound/tone.wav"), fixture::pcmWave()));
    req.project.assetRoots = {game.path(), fallback.path()};
    req.embedTextures = true;
    const auto local = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    auto backend = adapterFor(local.isEmpty() ? Family::Mock : Family::VHLT);
    if (!local.isEmpty()) req.toolDirectory = local;
    const auto tga = QByteArray::fromHex("000002000000000000000000010001001800ffffff");
    const QString prefix = "gfx/env/testsky";
    const QStringList faces{"rt", "lf", "bk", "ft", "up", "dn"};
    auto facePixels = [&](const QString& face) {
        auto bytes = tga;
        bytes[18] = char(32 + faces.indexOf(face));
        return bytes;
    };
    for (const auto& face : faces)
        if (face != "dn") ASSERT_TRUE(writeFile(fallback.filePath(prefix + face + ".tga"), facePixels(face)));
    ASSERT_TRUE(writeFile(game.filePath(prefix + "rt.tga"), "partial set"));
    const auto missing = build(req, *backend);
    ASSERT_TRUE(has(missing, "asset.missing"));
    EXPECT_TRUE(read(missing.directory + "/build.log").contains("gfx/env/testskydn.tga"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/CSG.stdout.log"));
    const auto lastFace = fallback.filePath(prefix + "dn.tga");
    auto truncatedRle = tga.first(18);
    truncatedRle[2] = 10;
    truncatedRle.append(char(-128));
    for (const auto& invalid : {QByteArray("plain text"), truncatedRle}) {
        ASSERT_TRUE(writeFile(lastFace, invalid));
        const auto failed = build(req, *backend);
        EXPECT_EQ(failed.status, "failed");
        EXPECT_TRUE(read(failed.directory + "/build.log").contains("testskydn.tga"));
        EXPECT_FALSE(QFileInfo::exists(failed.directory + "/CSG.stdout.log"));
        EXPECT_FALSE(QFileInfo::exists(failed.directory + "/package"));
    }
    ASSERT_TRUE(writeFile(lastFace, facePixels("dn")));
    const auto full = build(req, *backend);
    ASSERT_EQ(full.status, "succeeded") << read(full.directory + "/build.log").toStdString();
    EXPECT_EQ(read(full.directory + "/snapshot/input.hull"), dimensions);
    ASSERT_TRUE(writeFile(hull, "56 56 72\n64 64 64\n32 32 36\n"));
    auto resume = req;
    resume.single = Stage::RAD;
    resume.seedDirectory = full.directory;
    const auto stale = build(resume, *backend);
    EXPECT_TRUE(has(stale, "build.seed"));
    EXPECT_FALSE(QFileInfo::exists(stale.directory + "/RAD.stdout.log"));
    if (!local.isEmpty()) {
        const auto fresh = build(req, *backend);
        ASSERT_EQ(fresh.status, "succeeded") << read(fresh.directory + "/build.log").toStdString();
        EXPECT_NE(read(fresh.directory + "/level.bsp"), read(full.directory + "/level.bsp"));
    }
    ASSERT_TRUE(QFile::remove(hull));
    ASSERT_TRUE(QFile::remove(game.filePath("sound/tone.wav")));
    for (const auto& face : faces) {
        const auto name = prefix + face + ".tga";
        EXPECT_EQ(read(full.directory + "/snapshot/resources/" + name), facePixels(face));
        EXPECT_EQ(read(full.directory + "/package/" + name), facePixels(face));
        ASSERT_TRUE(QFile::remove(fallback.filePath(name)));
    }
    const auto before = QJsonDocument::fromJson(read(full.directory + "/manifest.json")).object();
    const auto history = readHistoricalBuild(before);
    ASSERT_TRUE(history);
    auto restored = history.value().request;
    restored.project.root = root.path();
    restored.snapshotBuild = full.directory;
    restored.expectedSnapshotId = before["snapshot_id"].toString();
    restored.expectedStages = before["stages"].toArray();
    const auto replay = build(restored, *backend);
    ASSERT_EQ(replay.status, "succeeded") << read(replay.directory + "/build.log").toStdString();
    const auto after = QJsonDocument::fromJson(read(replay.directory + "/manifest.json")).object();
    EXPECT_EQ(after["snapshot_id"], before["snapshot_id"]);
    verifyZip(replay.directory, after);
    EXPECT_EQ(after["package_files"], before["package_files"]);
    EXPECT_EQ(read(full.directory + "/level.bsp"), read(replay.directory + "/level.bsp"));
    const auto package = before["package_files"].toObject();
    ASSERT_TRUE(package.contains("maps/level.bsp"));
    ASSERT_TRUE(package.contains("sound/tone.wav"));
    for (auto it = package.begin(); it != package.end(); ++it) {
        for (const auto& dir : {full.directory, replay.directory}) {
            const auto actual = hashFile(dir + "/package/" + it.key());
            ASSERT_TRUE(actual) << it.key().toStdString();
            EXPECT_EQ(actual.value(), it.value().toString()) << it.key().toStdString();
        }
    }
    if (qEnvironmentVariableIsSet("GAMS_KEEP_PACKAGE_FIXTURE")) {
        root.setAutoRemove(false);
        RecordProperty("build_directory", full.directory.toStdString());
        RecordProperty("replayed_directory", replay.directory.toStdString());
    }
}
TEST_F(CompilerBuild, RejectsInvalidWaveBeforeStartingOrPackaging) {
    ASSERT_TRUE(QDir().mkpath(root.filePath("sound")));
    ASSERT_TRUE(writeFile(req.project.map, data + "{\n\"classname\" \"ambient_generic\"\n\"message\" \"tone.wav\"\n}\n"));
    req.embedTextures = true;
    const auto wav = root.filePath("sound/tone.wav");
    const auto valid = fixture::pcmWave();
    auto wrongSize = valid, missingSamples = valid, invalidFormat = valid;
    fixture::put(wrongSize, 40, quint32(4000));
    missingSamples.replace(36, 4, "JUNK");
    fixture::put(invalidFormat, 22, quint16(0));
    for (const auto& bytes : {QByteArray("plain text"), valid.first(16), wrongSize, missingSamples, invalidFormat}) {
        ASSERT_TRUE(writeFile(wav, bytes));
        const auto failed = build(req, adapter);
        EXPECT_TRUE(has(failed, "asset.invalid"));
        EXPECT_TRUE(read(failed.directory + "/build.log").contains("sound/tone.wav"));
        EXPECT_FALSE(QFileInfo::exists(failed.directory + "/CSG.stdout.log"));
        EXPECT_FALSE(QFileInfo::exists(failed.directory + "/package"));
    }
    auto withMetadata = valid;
    withMetadata.insert(36, QByteArray::fromHex("4a554e4b010000007800")); // odd-length JUNK with padding
    fixture::put(withMetadata, 4, quint32(withMetadata.size() - 8));
    ASSERT_TRUE(writeFile(wav, withMetadata));
    const auto built = build(req, adapter);
    ASSERT_EQ(built.status, "succeeded") << read(built.directory + "/build.log").toStdString();
    EXPECT_EQ(read(built.directory + "/package/sound/tone.wav"), withMetadata);
}
TEST_F(CompilerBuild, ZipRequiresEnabledPackagingAndBspOutput) {
    ASSERT_TRUE(writeFile(req.project.map, "{\n\"classname\" \"worldspawn\"\n}\n"));
    req.project.wads.clear();
    const auto disabled = build(req, adapter);
    ASSERT_EQ(disabled.status, "succeeded");
    EXPECT_FALSE(QFileInfo::exists(disabled.directory + "/package.zip"));
    req.embedTextures = true;
    req.single = Stage::CSG;
    const auto csg = build(req, adapter);
    ASSERT_EQ(csg.status, "succeeded");
    EXPECT_FALSE(QFileInfo::exists(csg.directory + "/package.zip"));
    req.single = Stage::BSP;
    req.seedDirectory = csg.directory;
    const auto bsp = build(req, adapter);
    ASSERT_EQ(bsp.status, "succeeded") << read(bsp.directory + "/build.log").toStdString();
    const auto manifest = QJsonDocument::fromJson(read(bsp.directory + "/manifest.json")).object();
    EXPECT_EQ(manifest["package_files"].toObject().keys(), QStringList{"maps/level.bsp"});
    verifyZip(bsp.directory, manifest);
}
TEST_F(CompilerBuild, RejectsChangedPackageResourceWithoutPublishingPartialBundle) {
    req.embedTextures = true;
    const auto sound = root.filePath("sound/chime.wav");
    ASSERT_TRUE(QDir().mkpath(root.filePath("sound")));
    ASSERT_TRUE(writeFile(sound, fixture::pcmWave(1)));
    auto fgd = FgdCatalog::parse("@PointClass = chime [ clip(sound) : \"Sound\" ]");
    ASSERT_TRUE(fgd);
    req.fgd = fgd.value();
    ASSERT_TRUE(writeFile(req.project.map, data + "{\n\"classname\" \"chime\"\n\"clip\" \"chime.wav\"\n}\n"));
    bool changed = false;
    const auto result = build(req, adapter, [&](const QString& line) {
        if (!changed && line.startsWith("CSG ")) changed = bool(writeFile(sound, fixture::pcmWave(2)));
    });
    ASSERT_TRUE(changed);
    EXPECT_TRUE(has(result, "build.package"));
    EXPECT_FALSE(QFileInfo::exists(result.directory + "/package"));
    EXPECT_TRUE(QDir(result.directory).entryList({"package-*"}, QDir::Dirs).isEmpty());
}
TEST_F(CompilerBuild, PackagesExternalTexturesWhenResumingAfterCSG) {
    const auto tools = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    if (tools.isEmpty()) GTEST_SKIP() << "Requires local VHLT";
    const QString fixture = QStringLiteral(GAMS_FIXTURE_DIR "/room/");
    req.project.map = fixture + "room.map";
    req.project.wads = {fixture + "grid.wad"};
    req.project.rad = fixture + "room.rad";
    req.toolDirectory = tools;
    req.single = Stage::CSG;
    auto vhlt = adapterFor(Family::VHLT);
    auto first = build(req, *vhlt);
    ASSERT_EQ(first.status, "succeeded") << read(first.directory + "/build.log").toStdString();
    req.embedTextures = true;
    req.single = Stage::BSP;
    req.seedDirectory = first.directory;
    auto second = build(req, *vhlt);
    ASSERT_EQ(second.status, "succeeded") << read(second.directory + "/build.log").toStdString();
    auto manifest = QJsonDocument::fromJson(read(second.directory + "/manifest.json")).object();
    EXPECT_EQ(manifest["texture_delivery"], "package");
    const auto packagedMap = read(second.directory + "/package/maps/level.bsp");
    EXPECT_FALSE(packagedMap.isEmpty());
    EXPECT_EQ(packagedMap, read(second.directory + "/level.bsp"));
    EXPECT_EQ(read(second.directory + "/package/grid.wad"), read(req.project.wads.first()));
}
TEST_F(CompilerBuild, DuplicateWadTexturesFollowMapOrderOnResume) {
    const auto tools = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    if (tools.isEmpty()) GTEST_SKIP() << "Requires local VHLT";
    const QDir fixtures(QStringLiteral(GAMS_FIXTURE_DIR));
    auto room = read(fixtures.filePath("room/room.map"));
    room.replace("grid.wad", "first.wad;second.wad");
    ASSERT_TRUE(writeFile(req.project.map, room));
    const auto first = root.filePath("first.wad"), second = root.filePath("second.wad");
    ASSERT_TRUE(QFile::copy(fixtures.filePath("room/grid.wad"), first));
    // Another synthetic texture has the same name but different dimensions.
    auto other = read(fixtures.filePath("wad/workshop.wad"));
    other.replace(QByteArray("GAMS_RELAY\0", 11), QByteArray("GRID\0\0\0\0\0\0\0", 11));
    ASSERT_TRUE(writeFile(second, other));
    req.project.rad = fixtures.filePath("room/room.rad");
    req.project.wads = {second, first};
    req.toolDirectory = tools;
    req.single = Stage::CSG;
    VHLTAdapter backend;
    const auto csg = build(req, backend);
    ASSERT_EQ(csg.status, "succeeded") << read(csg.directory + "/build.log").toStdString();
    req.seedDirectory = csg.directory;
    req.single = Stage::BSP;
    req.embedTextures = true;
    const auto bsp = build(req, backend);
    ASSERT_EQ(bsp.status, "succeeded") << read(bsp.directory + "/build.log").toStdString();
    EXPECT_EQ(read(bsp.directory + "/package/first.wad"), read(first));
    const auto parsed = readBsp(bsp.directory + "/level.bsp");
    ASSERT_TRUE(parsed);
    ASSERT_FALSE(parsed.value().textures.isEmpty());
    EXPECT_EQ(parsed.value().textures.first().width, 16u);
}
TEST_F(CompilerBuild, ExplicitProgramsDriveBuildAndResumedPrerequisiteChecks) {
    req.toolDirectory.clear();
    for (int i = 0; i < 4; ++i)
        req.programs[Stage(i)] = adapter.resolveProgram(Stage(i), MOCK_DIR);
    req.single = Stage::CSG;
    auto csg = build(req, adapter);
    ASSERT_EQ(csg.status, "succeeded");
    req.seedDirectory = csg.directory;
    req.single = Stage::BSP;
    auto bsp = build(req, adapter);
    ASSERT_EQ(bsp.status, "succeeded") << read(bsp.directory + "/build.log").toStdString();
    auto m = QJsonDocument::fromJson(read(bsp.directory + "/manifest.json")).object();
    EXPECT_EQ(m["stages"].toArray().first().toObject()["program"], req.programs[Stage::BSP]);
    req.toolDirectory = MOCK_DIR;
    req.programs[Stage::BSP] = root.filePath("missing.exe");
    EXPECT_TRUE(has(build(req, adapter), "compiler.missing"));
    req.programs.remove(Stage::BSP);
    EXPECT_EQ(build(req, adapter).status, "succeeded");
}
TEST_F(CompilerBuild, FileChecksRunBetweenStagesAndStopOnMissingOutput) {
    req.expectedOutputs = {{Stage::CSG, "level.p0"}, {Stage::BSP, "level.bsp"}, {Stage::VIS, "absent.lit"}};
    const auto r = build(req, adapter);
    ASSERT_TRUE(has(r, "build.expected_output"));
    auto rows = QJsonDocument::fromJson(read(r.directory + "/manifest.json")).object()["stages"].toArray();
    ASSERT_EQ(rows.size(), 4);
    EXPECT_EQ(rows[0].toObject()["output_found"], true);
    EXPECT_EQ(rows[1].toObject()["output_found"], true);
    EXPECT_EQ(rows[2].toObject()["output_found"], false);
    EXPECT_EQ(rows[2].toObject()["completed"], false);
    EXPECT_FALSE(QFileInfo::exists(r.directory + "/RAD.stdout.log"));
    req.includeVis = false;
    EXPECT_EQ(build(req, adapter).status, "succeeded");
    req.expectedOutputs[Stage::BSP] = "../level.bsp";
    EXPECT_TRUE(has(build(req, adapter), "build.output_path"));
}
TEST_F(CompilerBuild, OutputChecksDistinguishCreatedChangedAndInheritedFiles) {
    auto stageRow = [&](const BuildResult& result, Stage stage) {
        const auto records = QJsonDocument::fromJson(read(result.directory + "/manifest.json")).object();
        for (const auto row : records.value("stages").toArray())
            if (row.toObject().value("stage") == stageNames[int(stage)]) return row.toObject();
        return QJsonObject{};
    };
    req.includeVis = req.includeRad = false;
    req.expectedOutputs[Stage::BSP] = "$file.prt";
    req.requireUpdatedOutputs.insert(Stage::BSP);
    const auto seed = build(req, adapter);
    ASSERT_EQ(seed.status, "succeeded");
    EXPECT_EQ(stageRow(seed, Stage::BSP)["output_check_result"], "created");

    req.seedDirectory = seed.directory;
    req.includeCsg = req.includeBsp = false;
    req.includeVis = req.includeRad = true;
    req.lightFirst = true;
    req.expectedOutputs[Stage::RAD] = "$bspdir/$file.prt";
    const auto exists = build(req, adapter);
    ASSERT_EQ(exists.status, "succeeded");
    EXPECT_EQ(stageRow(exists, Stage::RAD)["output_check_result"], "exists");

    req.requireUpdatedOutputs.insert(Stage::RAD);
    req.fileCopies[Stage::RAD] = {{"level.prt", "copied.prt"}};
    for (bool fromSeed : {true, false}) {
        req.includeCsg = req.includeBsp = !fromSeed;
        const auto stale = build(req, adapter);
        ASSERT_EQ(stale.status, "failed");
        EXPECT_TRUE(has(stale, "build.output_unchanged"));
        const auto rad = stageRow(stale, Stage::RAD);
        EXPECT_EQ(rad["output_found"], true);
        EXPECT_EQ(rad["output_check_result"], "unchanged");
        const auto hash = hashFile(seed.directory + "/level.prt").value();
        EXPECT_EQ(rad["output_before_sha256"], hash);
        EXPECT_EQ(rad["output_after_sha256"], hash);
        EXPECT_FALSE(QFileInfo::exists(stale.directory + "/exports/RAD/copied.prt"));
        EXPECT_FALSE(QFileInfo::exists(stale.directory + "/VIS.stdout.log"));
    }
    req.single = Stage::RAD;
    req.expectedOutputs[Stage::RAD] = "missing.lit";
    const auto missing = build(req, adapter);
    EXPECT_TRUE(has(missing, "build.expected_output"));
    EXPECT_EQ(stageRow(missing, Stage::RAD)["output_check_result"], "missing");

    req.single = Stage::CSG;
    req.options.onlyEntities = true;
    req.expectedOutputs[Stage::CSG] = "$file.bsp";
    req.requireUpdatedOutputs.insert(Stage::CSG);
    const auto originalBsp = hashFile(seed.directory + "/level.bsp").value();
    ASSERT_TRUE(writeFile(req.project.map, data + "{\n\"classname\" \"info_target\"\n}\n"));
    const auto changed = build(req, adapter);
    ASSERT_EQ(changed.status, "succeeded");
    const auto csg = stageRow(changed, Stage::CSG);
    EXPECT_EQ(csg["output_check_result"], "updated");
    EXPECT_EQ(csg["output_before_sha256"], originalBsp);
    EXPECT_EQ(csg["output_after_sha256"], hashFile(changed.directory + "/level.bsp").value());
    EXPECT_EQ(hashFile(seed.directory + "/level.bsp").value(), originalBsp);
}
TEST_F(CompilerBuild, StageCopiesPreserveFilesAndStopAtTheFirstMissingSource) {
    req.fileCopies[Stage::CSG] = {{"$bspdir/$file.p0", "hull.p0"}, {"absent", "disabled", false}};
    req.fileCopies[Stage::BSP] = {{"$file.bsp", "before lighting.bsp"}, {"missing.prt", "missing-copy.prt"},
                                  {"$file.prt", "later.prt"}};
    req.fileCopies[Stage::VIS] = {{"$file.bsp", "visible.bsp"}};
    auto failed = build(req, adapter);
    ASSERT_TRUE(has(failed, "build.copy_file"));
    const QDir out(failed.directory);
    EXPECT_EQ(read(out.filePath("exports/CSG/hull.p0")), "mesh");
    EXPECT_EQ(read(out.filePath("exports/BSP/before lighting.bsp")), read(out.filePath("level.bsp")));
    EXPECT_FALSE(QFileInfo::exists(out.filePath("exports/CSG/disabled")));
    EXPECT_FALSE(QFileInfo::exists(out.filePath("exports/BSP/later.prt")));
    EXPECT_FALSE(QFileInfo::exists(out.filePath("VIS.stdout.log")));
    auto rows = QJsonDocument::fromJson(read(out.filePath("manifest.json"))).object()["stages"].toArray();
    ASSERT_EQ(rows.size(), 4);
    const auto copies = rows[1].toObject()["file_copies"].toArray();
    ASSERT_EQ(copies.size(), 3);
    EXPECT_EQ(copies[0].toObject()["copied"], true);
    EXPECT_EQ(copies[1].toObject()["copied"], false);
    EXPECT_FALSE(copies[2].toObject().contains("copied"));
    req.fileCopies[Stage::BSP].removeAt(1);
    req.includeVis = false;
    auto ok = build(req, adapter);
    ASSERT_EQ(ok.status, "succeeded") << read(ok.directory + "/build.log").toStdString();
    EXPECT_EQ(read(ok.directory + "/exports/BSP/later.prt"), "portal");
    EXPECT_FALSE(QFileInfo::exists(ok.directory + "/exports/VIS"));
    EXPECT_EQ(read(req.project.map), data);
}
TEST_F(CompilerBuild, InvalidCopyNamesAndCollisionsRejectBeforeCompilation) {
    for (const QString& name : QStringList{"../escape", "C:/map.bsp", "dir/map.bsp", "nul.txt", "file:stream", ".."})
        EXPECT_FALSE(fileCopyError({{"$file.bsp", name}}).isEmpty()) << name.toStdString();
    EXPECT_FALSE(fileCopyError({{"$bspdir/../outside", "map.bsp"}}).isEmpty());
    req.fileCopies[Stage::BSP] = {{"level.bsp", "$file.bsp"}, {"level.prt", "LEVEL.BSP"}};
    auto invalid = build(req, adapter);
    EXPECT_TRUE(has(invalid, "build.copy_file"));
    EXPECT_FALSE(QFileInfo::exists(invalid.directory + "/CSG.stdout.log"));
}
TEST_F(CompilerBuild, ExpertArgumentsAreVerifiedRecordedAndMatchedOnResume) {
    req.single = Stage::CSG;
    req.stageArguments[Stage::CSG] = "-verbose -label \"two words\"";
    req.expectedOutputs[Stage::CSG] = "$bspdir/$file.p0";
    auto csg = build(req, adapter);
    ASSERT_EQ(csg.status, "succeeded") << read(csg.directory + "/build.log").toStdString();
    auto manifest = QJsonDocument::fromJson(read(csg.directory + "/manifest.json")).object();
    EXPECT_EQ(manifest["expected_outputs"].toObject()["CSG"], "level.p0");
    EXPECT_EQ(manifest["stages"].toArray().first().toObject()["argv"].toArray(),
              (QJsonArray{"-verbose", "-label", "two words", "level"}));
    EXPECT_TRUE(read(csg.directory + "/CSG.stdout.log").contains("Label: two words"));
    req.seedDirectory = csg.directory;
    req.single = Stage::BSP;
    req.stageArguments[Stage::CSG] = " -verbose   -label \"two words\" ";
    req.expectedOutputs[Stage::BSP] = "$file.$ext";
    EXPECT_EQ(build(req, adapter).status, "succeeded");
    EXPECT_FALSE(validStageOutputPath("$bspdir/../$file.bsp"));
    EXPECT_FALSE(validStageOutputPath("$bspdir/"));
    req.stageArguments[Stage::CSG] = "-verbose";
    EXPECT_TRUE(has(build(req, adapter), "build.seed"));
    req.single = Stage::CSG;
    req.stageArguments[Stage::CSG] = "-unsupported-test-option";
    auto rejected = build(req, adapter);
    EXPECT_TRUE(has(rejected, "compiler.option"));
    EXPECT_FALSE(QFileInfo::exists(rejected.directory + "/CSG.stdout.log"));
    EXPECT_EQ(read(req.project.map), data);
}
TEST_F(CompilerBuild, FullPipelineAndProvenance) {
    req.options = {2, true, true};
    auto r = build(req, adapter);
    ASSERT_EQ(r.status, "succeeded") << read(r.directory + "/build.log").toStdString();
    QDir d(r.directory);
    auto m = QJsonDocument::fromJson(read(d.filePath("manifest.json"))).object();
    ASSERT_EQ(m["stages"].toArray().size(), 4);
    qint64 stageTotal = 0;
    for (const auto stage : m["stages"].toArray()) {
        const auto record = stage.toObject();
        const auto ms = record["elapsed_ms"].toInteger(-1);
        ASSERT_GE(ms, 0);
        stageTotal += ms;
        EXPECT_TRUE(read(d.filePath("build.log")).contains(
            QString("%1 用时 %2 ms").arg(record["stage"].toString()).arg(ms).toUtf8()));
    }
    EXPECT_GE(m["elapsed_ms"].toInteger(-1), stageTotal);
    EXPECT_FALSE(m.contains("editor_profile"));
    EXPECT_EQ(m["inputs"].toArray().size(), 3);
    EXPECT_EQ(m["inputs_after"].toArray().size(), 3);
    EXPECT_EQ(m["working_directory"], d.path());
    EXPECT_EQ(read(req.project.map), data);
    EXPECT_NE(read(d.filePath("level.map")), data);
    EXPECT_TRUE(read(d.filePath("level.map")).contains("\"brick.wad\""));
    EXPECT_FALSE(QFileInfo::exists(root.filePath("level.bsp")));
    EXPECT_TRUE(readBsp(d.filePath("level.bsp")));
    EXPECT_TRUE(QFileInfo::exists(d.filePath("qa.html")));
    EXPECT_TRUE(QFileInfo::exists(d.filePath("qa.json")));
    const auto evidence = qEnvironmentVariable("GAMS_TEST_EVIDENCE_DIR");
    if (!evidence.isEmpty()) {
        QDir out(evidence);
        ASSERT_TRUE(out.exists());
        for (auto name : {"build.log", "manifest.json", "qa.json", "qa.html", "level.bsp", "level.map"})
            ASSERT_TRUE(QFile::copy(d.filePath(name), out.filePath(name)));
    }
}
TEST_F(CompilerBuild, SelectedStagesProbeOnlyRequestedBackendsAndRecordActualArguments) {
    for (bool vis : {false, true}) {
        for (bool rad : {false, true}) {
            req.includeVis = vis;
            req.includeRad = rad;
            req.options = {0, false, rad, vis};
            req.stageBackends[Stage::VIS] = StageBackend{Family::Mock, vis ? QString(MOCK_DIR) : QString()};
            req.stageBackends[Stage::RAD] = StageBackend{Family::Mock, rad ? QString(MOCK_DIR) : QString()};
            const auto r = build(req, adapter);
            ASSERT_EQ(r.status, "succeeded") << read(r.directory + "/build.log").toStdString();
            const auto m = QJsonDocument::fromJson(read(r.directory + "/manifest.json")).object();
            QStringList expected{"CSG", "BSP"};
            if (vis) expected << "VIS";
            if (rad) expected << "RAD";
            EXPECT_EQ(m["planned_stages"].toArray(), QJsonArray::fromStringList(expected));
            const auto stages = m["stages"].toArray();
            ASSERT_EQ(stages.size(), expected.size());
            for (int i = 0; i < stages.size(); ++i) {
                const auto row = stages[i].toObject();
                EXPECT_EQ(row["stage"].toString(), expected[i]);
                EXPECT_TRUE(row["completed"].toBool());
                EXPECT_EQ(row["argv"].toArray().contains("-fast"), expected[i] == "VIS");
                EXPECT_EQ(row["argv"].toArray().contains("-extra"), expected[i] == "RAD");
            }
            EXPECT_TRUE(readBsp(r.directory + "/level.bsp"));
            if (vis && !rad) {
                BuildRequest next = req;
                next.single = Stage::RAD;
                next.stageBackends.remove(Stage::RAD);
                next.seedDirectory = r.directory;
                next.options.fastVis = false;
                EXPECT_EQ(build(next, adapter).status, "succeeded");
                next.options.fastVis = true;
                EXPECT_EQ(build(next, adapter).status, "succeeded");
            }
        }
    }
}
TEST_F(CompilerBuild, EachStageUsesItsOwnToolDirectoryAndRestoresItFromHistory) {
    for (int i = 0; i < stageNames.size(); ++i) {
        SCOPED_TRACE(stageNames[i].toStdString());
        const auto stage = Stage(i);
        const auto directory = root.filePath(stageNames[i]);
        ASSERT_TRUE(QDir().mkpath(directory));
        const auto source = adapter.resolveProgram(stage, MOCK_DIR);
        const auto copy = QDir(directory).filePath(QFileInfo(source).fileName());
        ASSERT_TRUE(QFile::copy(source, copy));
        req.stageBackends.clear();
        req.stageBackends.insert(stage, {Family::Mock, directory});
        const auto result = build(req, adapter);
        ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
        const auto manifest = QJsonDocument::fromJson(read(result.directory + "/manifest.json")).object();
        const auto rows = manifest["stages"].toArray();
        ASSERT_EQ(rows.size(), stageNames.size());
        for (int j = 0; j < stageNames.size(); ++j)
            EXPECT_EQ(QFileInfo(rows[j].toObject()["program"].toString()).canonicalFilePath(),
                      adapter.resolveProgram(Stage(j), j == i ? directory : QString(MOCK_DIR)));
        const auto history = readHistoricalBuild(manifest);
        ASSERT_TRUE(history);
        const auto& backends = history.value().request.stageBackends;
        ASSERT_EQ(backends.size(), 1);
        EXPECT_EQ(backends.value(stage).directory, directory);
    }
}
TEST(CompilerFixture, CounterStrikeSingleStageVhltOnSdhltRoom) {
    const auto mainDirectory = qEnvironmentVariable("GAMS_EDITOR_SDLIGHT");
    const auto alternateDirectory = qEnvironmentVariable("GAMS_EDITOR_VHLT");
    if (mainDirectory.isEmpty() || alternateDirectory.isEmpty()) GTEST_SKIP() << "Requires local SDHLT and VHLT";
    const auto room = Project::open(QStringLiteral(GAMS_FIXTURE_DIR "/room/project.gams"));
    ASSERT_TRUE(room);
    QTemporaryDir workspace;
    ASSERT_TRUE(workspace.isValid());
    BuildRequest req;
    req.project = room.value();
    req.project.root = workspace.path();
    req.toolDirectory = mainDirectory;
    req.options.threads = 1;
    req.embedTextures = true;
    SDHLTAdapter main;
    // Baseline first, then replace one stage at a time on the same synthetic room.
    for (int alternate = -1; alternate < stageNames.size(); ++alternate) {
        req.stageBackends.clear();
        if (alternate >= 0) req.stageBackends.insert(Stage(alternate), {Family::VHLT, alternateDirectory});
        const auto result = build(req, main);
        QFile log(result.directory + "/build.log");
        ASSERT_TRUE(log.open(QIODevice::ReadOnly));
        ASSERT_EQ(result.status, "succeeded") << "Alternate stage " << alternate << ": " << log.readAll().toStdString();
        ASSERT_TRUE(readBsp(result.directory + "/level.bsp"));
        QFile manifest(result.directory + "/manifest.json");
        ASSERT_TRUE(manifest.open(QIODevice::ReadOnly));
        const auto object = QJsonDocument::fromJson(manifest.readAll()).object();
        const auto rows = object["stages"].toArray();
        ASSERT_EQ(rows.size(), stageNames.size());
        for (int i = 0; i < stageNames.size(); ++i)
            EXPECT_EQ(rows[i].toObject()["family"], i == alternate ? "VHLT" : "SDHLT");
        const auto restored = readHistoricalBuild(object);
        ASSERT_TRUE(restored);
        EXPECT_EQ(restored.value().request.stageBackends.size(), alternate >= 0 ? 1 : 0);
    }
}
TEST_F(CompilerBuild, JackStagePlansReuseOnlyMatchingInputs) {
    req.includeBsp = req.includeVis = req.includeRad = false;
    auto csg = build(req, adapter);
    ASSERT_EQ(csg.status, "succeeded");
    EXPECT_FALSE(QFileInfo::exists(csg.directory + "/level.bsp"));
    req.includeCsg = false;
    EXPECT_TRUE(has(build(req, adapter), "build.plan"));
    req.includeBsp = req.includeVis = req.includeRad = true;
    EXPECT_TRUE(has(build(req, adapter), "build.seed"));
    req.seedDirectory = csg.directory;
    req.lightFirst = true;
    auto rest = build(req, adapter);
    ASSERT_EQ(rest.status, "succeeded") << read(rest.directory + "/build.log").toStdString();
    auto manifest = QJsonDocument::fromJson(read(rest.directory + "/manifest.json")).object();
    EXPECT_EQ(manifest["planned_stages"].toArray(), (QJsonArray{"BSP", "RAD", "VIS"}));
    req.seedDirectory = rest.directory;
    req.includeBsp = req.includeVis = false;
    EXPECT_EQ(build(req, adapter).status, "succeeded");
}
TEST_F(CompilerBuild, RoomCanResumeBspAndReuseItForPostprocessing) {
    const QDir fixture(QStringLiteral(GAMS_FIXTURE_DIR "/room"));
    req.project.map = root.filePath("room.map");
    req.project.rad.clear();
    req.project.wads = {root.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(fixture.filePath("room.map"), req.project.map));
    ASSERT_TRUE(QFile::copy(fixture.filePath("grid.wad"), req.project.wads.first()));
    const auto local = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    auto tool = adapterFor(local.isEmpty() ? Family::Mock : Family::VHLT);
    if (!local.isEmpty()) req.toolDirectory = local;
    req.includeBsp = req.includeVis = req.includeRad = false;
    auto geometry = build(req, *tool);
    ASSERT_EQ(geometry.status, "succeeded") << read(geometry.directory + "/build.log").toStdString();
    req.seedDirectory = geometry.directory;
    req.includeCsg = false;
    req.includeBsp = true;
    auto bsp = build(req, *tool);
    ASSERT_EQ(bsp.status, "succeeded") << read(bsp.directory + "/build.log").toStdString();
    req.includeCsg = req.includeVis = true;
    req.includeBsp = false;
    req.seedDirectory = bsp.directory;
    auto post = build(req, *tool);
    ASSERT_EQ(post.status, "succeeded") << read(post.directory + "/build.log").toStdString();
    ASSERT_TRUE(readBsp(post.directory + "/level.bsp"));
}
TEST_F(CompilerBuild, EntitiesOnlyReusesGeometryAndRejectsChangedBrushOwners) {
    auto initial = build(req, adapter);
    ASSERT_EQ(initial.status, "succeeded");
    req.seedDirectory = initial.directory;
    req.options.onlyEntities = true;
    EXPECT_TRUE(has(build(req, adapter), "build.plan"));
    req.includeBsp = req.includeVis = req.includeRad = false;
    auto modified = data + "{\n\"classname\" \"light\"\n\"origin\" \"0 0 16\"\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, modified));
    auto run = build(req, adapter);
    ASSERT_EQ(run.status, "succeeded") << read(run.directory + "/build.log").toStdString();
    auto m = QJsonDocument::fromJson(read(run.directory + "/manifest.json")).object();
    auto cmd = m["stages"].toArray().first().toObject();
    EXPECT_EQ(m["planned_stages"].toArray(), QJsonArray{"CSG"});
    EXPECT_TRUE(cmd["argv"].toArray().contains("-onlyents"));
    EXPECT_EQ(read(req.project.map), modified);
    ASSERT_TRUE(writeFile(req.project.map, modified.replace("\"classname\" \"worldspawn\"", "\"classname\" \"worldspawn\"\n\"message\" \"changed\"")));
    EXPECT_TRUE(has(build(req, adapter), "build.seed"));
}
TEST_F(CompilerBuild, IsolatedSingleStages) {
    for (int i = 0; i < 4; ++i) {
        req.single = Stage(i);
        auto r = build(req, adapter);
        ASSERT_EQ(r.status, "succeeded") << read(r.directory + "/build.log").toStdString();
        req.seedDirectory = r.directory;
    }
}
TEST_F(CompilerBuild, RelightRejectsIncompleteChangedOrDamagedSeedFromEitherEntry) {
    req.includeBsp = req.includeVis = req.includeRad = false;
    const auto csg = build(req, adapter);
    ASSERT_EQ(csg.status, "succeeded");
    req.includeBsp = true;
    const auto bsp = build(req, adapter);
    ASSERT_EQ(bsp.status, "succeeded");
    req.includeCsg = req.includeBsp = false;
    req.includeRad = true;
    auto expectRejected = [&] {
        for (bool single : {false, true}) {
            auto attempt = req;
            if (single) attempt.single = Stage::RAD;
            const auto result = build(attempt, adapter);
            EXPECT_EQ(result.status, "failed");
            EXPECT_TRUE(has(result, "build.seed"));
            EXPECT_FALSE(QFileInfo::exists(result.directory + "/RAD.stdout.log"));
        }
    };
    req.seedDirectory = csg.directory;
    expectRejected();
    req.seedDirectory = bsp.directory;
    req.stageArguments[Stage::BSP] = "-verbose";
    expectRejected();
    req.stageArguments.clear();
    ASSERT_TRUE(writeFile(req.project.map, data + "// changed input"));
    expectRejected();
    ASSERT_TRUE(writeFile(req.project.map, data));
    ASSERT_TRUE(writeFile(bsp.directory + "/level.bsp", "damaged seed"));
    expectRejected();
}
TEST_F(CompilerBuild, RelightCanReuseLegacyVisOnlyRecordAndItsSuccessor) {
    const auto baseline = build(req, adapter);
    ASSERT_EQ(baseline.status, "succeeded");
    const auto path = baseline.directory + "/manifest.json";
    auto record = QJsonDocument::fromJson(read(path)).object();
    record.remove("snapshot_id");
    record.remove("map_revision");
    record.remove("prerequisites");
    record["stages"] = QJsonArray{record["stages"].toArray().at(int(Stage::VIS))};
    ASSERT_TRUE(writeFile(path, QJsonDocument(record).toJson()));
    req.seedDirectory = baseline.directory;
    req.includeCsg = req.includeBsp = req.includeVis = false;
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    req.draft = BuildMapRevision::capture(draft);
    const auto fromDraft = build(req, adapter);
    ASSERT_EQ(fromDraft.status, "succeeded");
    req.draft.reset();
    req.single = Stage::RAD;
    EXPECT_EQ(build(req, adapter).status, "succeeded");
    req.seedDirectory = fromDraft.directory;
    EXPECT_EQ(build(req, adapter).status, "succeeded");
}
TEST_F(CompilerBuild, BspRequiresRecordedAndAvailableCsgIntermediateBeforeLaunch) {
    req.single = Stage::CSG;
    req.stageArguments[Stage::CSG] = "-label \"previous error: cleared\"";
    const auto csg = build(req, adapter);
    ASSERT_EQ(csg.status, "succeeded") << read(csg.directory + "/build.log").toStdString();
    req.seedDirectory = csg.directory;
    req.single = Stage::BSP;
    const auto input = csg.directory + "/level.p0", record = csg.directory + "/manifest.json";
    const auto manifest = QJsonDocument::fromJson(read(record)).object();
    auto withoutHull = manifest;
    auto artifacts = manifest["artifacts"].toObject();
    artifacts.remove("level.p0");
    withoutHull["artifacts"] = artifacts;
    ASSERT_TRUE(writeFile(record, QJsonDocument(withoutHull).toJson()));
    for (bool recorded : {false, true}) {
        if (recorded) {
            ASSERT_TRUE(writeFile(record, QJsonDocument(manifest).toJson()));
            ASSERT_TRUE(QFile::remove(input));
        }
        const auto result = build(req, adapter);
        EXPECT_TRUE(has(result, "build.seed"));
        EXPECT_TRUE(read(result.directory + "/build.log").contains("level.p0"));
        EXPECT_FALSE(QFileInfo::exists(result.directory + "/BSP.stdout.log"));
    }
}
TEST_F(CompilerBuild, OnlyVisRequiresRecordedPortals) {
    req.includeRad = req.includeVis = false;
    const auto bsp = build(req, adapter);
    ASSERT_EQ(bsp.status, "succeeded");
    req.seedDirectory = bsp.directory;
    const auto record = bsp.directory + "/manifest.json";
    const auto recorded = read(record);
    auto manifest = QJsonDocument::fromJson(recorded).object();
    auto artifacts = manifest["artifacts"].toObject();
    ASSERT_TRUE(artifacts.contains("level.prt"));
    artifacts.remove("level.prt");
    manifest["artifacts"] = artifacts;
    ASSERT_TRUE(writeFile(record, QJsonDocument(manifest).toJson()));
    req.single = Stage::VIS;
    const auto vis = build(req, adapter);
    EXPECT_EQ(vis.status, "failed");
    EXPECT_TRUE(read(vis.directory + "/build.log").contains("level.prt"));
    EXPECT_FALSE(QFileInfo::exists(vis.directory + "/VIS.stdout.log"));
    ASSERT_TRUE(writeFile(record, recorded));
    ASSERT_TRUE(QFile::remove(bsp.directory + "/level.prt"));
    const auto missing = build(req, adapter);
    EXPECT_EQ(missing.status, "failed");
    EXPECT_TRUE(read(missing.directory + "/build.log").contains("level.prt"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/VIS.stdout.log"));
    req.single = Stage::RAD;
    EXPECT_EQ(build(req, adapter).status, "succeeded");
}
TEST_F(CompilerBuild, SeedTampering) {
    req.single = Stage::CSG;
    auto start = build(req, adapter);
    ASSERT_EQ(start.status, "succeeded");
    req.seedDirectory = start.directory;
    req.single = Stage::BSP;
    ASSERT_TRUE(writeFile(req.seedDirectory + "/level.p0", "changed"));
    auto r = build(req, adapter);
    EXPECT_TRUE(has(r, "build.seed"));
}
TEST_F(CompilerBuild, Timeout) {
    ASSERT_TRUE(writeFile(req.project.map, data + "// wait-csg"));
    req.timeoutMs = 250;
    auto r = build(req, adapter);
    EXPECT_EQ(r.status, "timed_out");
    EXPECT_TRUE(has(r, "process.timeout"));
    const auto manifest = QJsonDocument::fromJson(read(r.directory + "/manifest.json")).object();
    const auto stages = manifest["stages"].toArray();
    ASSERT_EQ(stages.size(), 4);
    EXPECT_GE(stages.first().toObject()["elapsed_ms"].toInteger(-1), req.timeoutMs);
    for (int i = 1; i < stages.size(); ++i)
        EXPECT_FALSE(stages[i].toObject().contains("elapsed_ms"));
}
TEST_F(CompilerBuild, CancelRunningProcess) {
    ASSERT_TRUE(writeFile(req.project.map, data + "// wait-csg"));
    auto r = build(req, adapter, [&](QString msg) {
        if (msg.contains("Starting csg"))
            adapter.cancel();
    });
    EXPECT_EQ(r.status, "cancelled");
    EXPECT_TRUE(has(r, "process.cancel"));
    const auto stages = QJsonDocument::fromJson(read(r.directory + "/manifest.json")).object()["stages"].toArray();
    ASSERT_EQ(stages.size(), 4);
    EXPECT_GE(stages.first().toObject()["elapsed_ms"].toInteger(-1), 0);
    EXPECT_FALSE(stages[1].toObject().contains("elapsed_ms"));
}
TEST_F(CompilerBuild, ChangeOriginalDuringBuild) {
    req.embedTextures = true;
    data += "{\n\"classname\" \"ambient_generic\"\n\"message\" \"beep.wav\"\n}\n";
    ASSERT_TRUE(QDir().mkpath(root.filePath("sound")));
    ASSERT_TRUE(writeFile(root.filePath("sound/beep.wav"), fixture::pcmWave()));
    ASSERT_TRUE(writeFile(req.project.map, data));
    bool changed = false;
    auto r = build(req, adapter, [&](QString msg) {
        if (!changed && msg.startsWith("CSG ")) {
            changed = true;
            writeFile(req.project.map, data + "// edit");
        }
    });
    EXPECT_TRUE(changed);
    EXPECT_EQ(r.status, "failed");
    EXPECT_TRUE(has(r, "build.hash"));
    EXPECT_FALSE(QFileInfo::exists(r.directory + "/package"));
    EXPECT_FALSE(QFileInfo::exists(r.directory + "/package.zip"));
    EXPECT_TRUE(QDir(r.directory).entryList({"package-*.tmp"}, QDir::Files).isEmpty());
    EXPECT_TRUE(QDir(r.directory).entryList({"package-*"}, QDir::Dirs).isEmpty());
    EXPECT_FALSE(QJsonDocument::fromJson(read(r.directory + "/manifest.json")).object().contains("package_files"));
}
TEST_F(CompilerBuild, CrashNonzeroAndDiagnostics) {
    for (auto mode : {"crash", "fail", "diagnostic"}) {
        ASSERT_TRUE(writeFile(req.project.map, data + "// " + mode + "-csg"));
        auto r = build(req, adapter);
        ASSERT_EQ(r.status, "failed");
        const auto stages = QJsonDocument::fromJson(read(r.directory + "/manifest.json")).object()["stages"].toArray();
        ASSERT_EQ(stages.size(), 4);
        EXPECT_GE(stages.first().toObject()["elapsed_ms"].toInteger(-1), 0);
        EXPECT_FALSE(stages.first().toObject()["completed"].toBool());
        EXPECT_FALSE(stages[1].toObject().contains("elapsed_ms"));
        if (QString(mode) == "crash")
            EXPECT_TRUE(has(r, "process.crash"));
        else {
            EXPECT_TRUE(has(r, "compiler.output"));
            EXPECT_TRUE(read(r.directory + "/build.log").contains("stderr"));
        }
    }
}
TEST_F(CompilerBuild, MissingCompilerAndUnresolvedWad) {
    req.toolDirectory.clear();
    EXPECT_TRUE(has(build(req, adapter), "compiler.missing"));
    req.project.wads.clear();
    EXPECT_TRUE(has(build(req, adapter), "build.wad"));
}

TEST_F(CompilerBuild, P15LateCrashAndCancelKeepIndependentEvidence) {
    QStringList workspaces;
    for (const bool cancel : {false, true}) {
        ASSERT_TRUE(writeFile(req.project.map, data + (cancel ? "// wait-rad" : "// crash-vis")));
        const auto sources = QStringList{req.project.map, req.project.rad} + req.project.wads;
        QStringList before;
        for (const auto& s : sources)
            before << hashFile(s).value();
        MockAdapter fresh;
        auto result = build(req, fresh, [&](const QString& msg) {
            if (cancel && msg.contains("Starting rad"))
                fresh.cancel();
        });
        ASSERT_EQ(result.status, cancel ? "cancelled" : "failed");
        EXPECT_TRUE(has(result, cancel ? "process.cancel" : "process.crash"));
        EXPECT_TRUE(QFileInfo::exists(result.directory + "/level.bsp")); // A prior BSP must not imply success.
        const auto m = QJsonDocument::fromJson(read(result.directory + "/manifest.json")).object();
        EXPECT_EQ(m["status"].toString(), result.status);
        EXPECT_EQ(m["inputs_after"].toArray().size(), sources.size());
        for (int i = 0; i < sources.size(); ++i)
            EXPECT_EQ(hashFile(sources[i]).value(), before[i]);
        EXPECT_TRUE(result.directory.startsWith(root.path() + "/build_qa/"));
        workspaces << result.directory;
        EXPECT_FALSE(QFileInfo::exists(root.filePath("level.bsp")));
    }
    EXPECT_NE(workspaces[0], workspaces[1]);
    EXPECT_TRUE(QFileInfo::exists(workspaces[0] + "/manifest.json"));
}

TEST(CompilerFixture, SealedRoomEndToEnd) {
    const auto example = Project::open(QStringLiteral(GAMS_FIXTURE_DIR) + "/room/project.gams");
    ASSERT_TRUE(example);
    QTemporaryDir tmp;
    BuildRequest req;
    req.project = example.value();
    req.project.root = tmp.path();
    const auto evidence = qEnvironmentVariable("GAMS_TEST_ROOM_OUTPUT");
    if (!evidence.isEmpty())
        req.project.root = evidence;
    req.toolDirectory = qEnvironmentVariable("GAMS_TEST_HLTOOLS_DIR");
    const auto family = req.toolDirectory.isEmpty() ? Family::Mock : Family::HLTools;
    if (family == Family::Mock)
        req.toolDirectory = MOCK_DIR;
    req.options = {1, family == Family::Mock, false};
    req.timeoutMs = 30000;
    auto adapter = adapterFor(family);
    auto result = build(req, *adapter);
    std::cout << "Sealed room / " << familyNames[int(family)].toStdString() << " / "
              << result.directory.toStdString() << "\n";
    QFile log(result.directory + "/build.log");
    ASSERT_TRUE(log.open(QIODevice::ReadOnly));
    ASSERT_EQ(result.status, "succeeded") << log.readAll().toStdString();
    ASSERT_TRUE(readBsp(result.directory + "/level.bsp"));
}
