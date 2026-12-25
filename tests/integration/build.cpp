#include "tests/fixtures/synthetic.h"
#include "core/assets/wave.h"
#include "services/compiler/build.h"
#include "services/compiler/history.h"
#include "services/compiler/map_diagnostics.h"
#include "services/compiler/map_leak.h"
#include "core/map_core/source.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/carve_stamp.h"
#include "tests/fixtures/fan_model_files.h"
#include <QtCore/private/qzipreader_p.h>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QScopeGuard>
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
TEST_F(CompilerBuild, ToolWadIsAutomaticInStagedCopiesAndReplayForSdhltAndHltools) {
    const QString toolWad = root.filePath("sdhlt.wad");
    ASSERT_TRUE(QFile::copy(req.project.wads.first(),toolWad));
    const auto mock = adapter.resolveProgram(Stage::CSG, MOCK_DIR);
    ASSERT_FALSE(mock.isEmpty());
    req.single = Stage::CSG;
    for (const auto family : {Family::SDHLT,Family::UnifiedHLTools}) {
        const auto backend = adapterFor(family);
        const auto program = root.filePath(backend->candidates(Stage::CSG).first());
        ASSERT_TRUE(QFile::copy(mock,program));
        req.toolDirectory = root.path();
        for (const auto& input : {data, QByteArray("{\n\"classname\" \"worldspawn\"\n}\n"),
                                  QByteArray("{\n\"classname\" \"worldspawn\"\n\"wad\" \"sdhlt.wad\"\n}\n")}) {
            SCOPED_TRACE(qPrintable(familyNames[int(family)]));
            SCOPED_TRACE(input.toStdString());
            req.project.wads = input == data ? QStringList{root.filePath("brick.wad")} : QStringList{};
            ASSERT_TRUE(writeFile(req.project.map,input));
            const auto result = build(req,*backend);
            ASSERT_EQ(result.status,"succeeded") << read(result.directory+"/build.log").toStdString();
            const auto staged = read(result.directory+"/level.map");
            const auto field = worldWads(staged);
            ASSERT_TRUE(field && field.value());
            EXPECT_EQ(field.value()->refs.count("sdhlt.wad"),1);
            if (input == data) EXPECT_EQ(field.value()->refs, (QStringList{"brick.wad","sdhlt.wad"}));
            EXPECT_EQ(read(result.directory+"/snapshot/level.map"),input);
            EXPECT_EQ(read(req.project.map),input);
            EXPECT_EQ(read(result.directory+"/sdhlt.wad"),read(toolWad));
            const auto manifest = QJsonDocument::fromJson(read(result.directory+"/manifest.json")).object();
            const auto argv = manifest["stages"].toArray().first().toObject()["argv"].toArray();
            EXPECT_EQ(argv.toVariantList().count(QStringLiteral("-nullifytrigger")),
                      family == Family::UnifiedHLTools ? 1 : 0);
            EXPECT_EQ(manifest["map_revision"].toObject().contains("automatic_compiler_wad"),!input.contains("sdhlt.wad"));
            auto replay = req;
            replay.snapshotBuild = result.directory;
            replay.expectedSnapshotId = manifest["snapshot_id"].toString();
            replay.expectedStages = manifest["stages"].toArray();
            const auto repeated = build(replay,*backend);
            ASSERT_EQ(repeated.status,"succeeded") << read(repeated.directory+"/build.log").toStdString();
            EXPECT_EQ(read(repeated.directory+"/level.map"),staged);
            if (family == Family::UnifiedHLTools && input == data) {
                auto oldStage = replay.expectedStages.first().toObject();
                const QJsonArray oldArgs{"csg", "level.map"};
                oldStage["argv"] = oldArgs;
                replay.expectedStages[0] = oldStage;
                const auto legacy = build(replay, *backend);
                ASSERT_EQ(legacy.status, "succeeded") << read(legacy.directory+"/build.log").toStdString();
                const auto record = QJsonDocument::fromJson(read(legacy.directory+"/manifest.json")).object();
                EXPECT_EQ(record["stages"].toArray().first().toObject()["argv"].toArray(), oldArgs);
            }
        }
    }
    req.toolDirectory = root.path();
    req.programs[Stage::CSG] = mock;
    req.project.wads = {root.filePath("brick.wad")};
    ASSERT_TRUE(writeFile(req.project.map,data));
    const auto plain = build(req,adapter);
    ASSERT_EQ(plain.status,"succeeded");
    EXPECT_FALSE(QFileInfo::exists(plain.directory+"/sdhlt.wad"));
}
TEST_F(CompilerBuild, ToolWadAndTriggerFollowCsgOverrideAndRespectMapWad) {
    const auto mock = adapter.resolveProgram(Stage::CSG, MOCK_DIR);
    ASSERT_TRUE(QDir(root.path()).mkpath("tools"));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_FIXTURE_DIR "/wad/workshop.wad"), root.filePath("tools/sdhlt.wad")));
    const auto mapWad = root.filePath("sdhlt.wad");
    ASSERT_TRUE(QFile::copy(req.project.wads.first(), mapWad));
    req.project.wads = {mapWad};
    req.single = Stage::CSG;
    ASSERT_TRUE(writeFile(req.project.map, "{\n\"classname\" \"worldspawn\"\n\"wad\" \"sdhlt.wad\"\n}\n"));
    for (const auto family : {Family::UnifiedHLTools, Family::SDHLT}) {
        const auto program = adapterFor(family)->candidates(Stage::CSG).first();
        ASSERT_TRUE(QFile::copy(mock, root.filePath("tools/" + program)));
        req.stageBackends[Stage::CSG] = {family, root.filePath("tools")};
        const auto result = build(req, adapter);
        ASSERT_EQ(result.status, "succeeded") << read(result.directory+"/build.log").toStdString();
        EXPECT_EQ(read(result.directory+"/sdhlt.wad"), read(mapWad));
        const auto record = QJsonDocument::fromJson(read(result.directory+"/manifest.json")).object();
        const auto argv = record["stages"].toArray().first().toObject()["argv"].toArray();
        EXPECT_EQ(argv.contains("-nullifytrigger"), family == Family::UnifiedHLTools);
    }
}
TEST_F(CompilerBuild, LargeProgressLogKeepsLastDiagnosticAndLineCount) {
    req.single = Stage::CSG;
    ASSERT_TRUE(writeFile(req.project.map, data + "// many-lines-csg\n"));
    QElapsedTimer timer;
    timer.start();
    auto result = build(req, adapter);
    qInfo("mock_log_30k_ms=%lld", qlonglong(timer.elapsed()));
    ASSERT_EQ(result.status, "succeeded");
    const auto log = read(result.directory + "/build.log");
    EXPECT_EQ(log.count("Working 42%"), 30000);
    const auto lines = log.split('\n');
    bool found = false;
    for (const auto& item : result.report.items) {
        if (!item.description.contains("last diagnostic")) continue;
        found = true;
        const int row = item.location.section(':', 1).toInt();
        EXPECT_TRUE(lines.value(row - 1).contains("Warning: last diagnostic"));
    }
    EXPECT_TRUE(found);
}
TEST_F(CompilerBuild, ProgressCarriageReturnsPreserveRawLogAndDiagnosticLineNumbers) {
    req.single = Stage::CSG;
    ASSERT_TRUE(writeFile(req.project.map, data + "// progress-diagnostic-csg\n"));
    const auto result = build(req, adapter);
    EXPECT_EQ(result.status, "failed");
    EXPECT_EQ(read(result.directory + "/CSG.stderr.log"),
              "Working 42%\rWarning: progress warning\r\nWorking 99%\rError: progress error\ntrailing message");
    const auto log = read(result.directory + "/build.log").split('\n');
    EXPECT_EQ(log.count("CSG stderr | "), 0);
    EXPECT_TRUE(log.contains("CSG stderr | trailing message"));
    int diagnostics = 0;
    for (const auto& finding : result.report.items) {
        if (finding.rule_id != "compiler.output") continue;
        ++diagnostics;
        const int index = finding.location.section(':', -1).toInt() - 1;
        ASSERT_GE(index, 0);
        ASSERT_LT(index, log.size());
        EXPECT_EQ(log[index], "CSG stderr | " + finding.description.toUtf8());
        EXPECT_EQ(finding.severity, finding.description == "Warning: progress warning" ? "WARNING" : "ERROR");
    }
    EXPECT_EQ(diagnostics, 2);
}

TEST_F(CompilerBuild, LeakFindingPointsToHoleInsteadOfEntityOrigin) {
    ASSERT_TRUE(writeFile(req.project.map, data + "// leak-bsp\n"));
    const auto result = build(req, adapter);
    ASSERT_EQ(result.status, "failed");
    const auto lines = read(result.directory + "/build.log").split('\n');
    int leaks = 0;
    for (const auto& finding : result.report.items) {
        if (finding.rule_id != "compiler.leak") continue;
        ++leaks;
        EXPECT_TRUE(finding.description.contains("(0, -2.5, 128)"));
        EXPECT_TRUE(lines.value(finding.location.section(':', -1).toInt() - 1).contains("marked in the pointfile"));
    }
    EXPECT_EQ(leaks, 1);
}

TEST_F(CompilerBuild, SyntheticBrushLimitPreservesSourceAndAllowsRetry) {
    const auto tools = qEnvironmentVariable("GAMS_BRUSH_SDHLT");
    const auto grid = qEnvironmentVariable("GAMS_BRUSH_GRID");
    if (tools.isEmpty() || grid.isEmpty()) GTEST_SKIP();
    const auto input = read(grid);
    ASSERT_FALSE(input.isEmpty());
    ASSERT_TRUE(writeFile(req.project.map,input));
    req.project.wads.clear();
    req.toolDirectory = tools;
    req.options.threads = 4;
    req.single = Stage::CSG;
    SDHLTAdapter backend;
    backend.architecture = ToolArchitecture::X64;
    const auto over = build(req,backend);
    EXPECT_EQ(over.status,"failed");
    EXPECT_TRUE(has(over,"compiler.brush_limit")) << read(over.directory+"/build.log").right(1400).toStdString();
    EXPECT_TRUE(read(req.project.map)==input);
    const auto small = read(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    ASSERT_TRUE(writeFile(req.project.map,small));
    const auto wad = root.filePath("grid.wad");
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_FIXTURE_DIR "/room/grid.wad"),wad));
    req.project.wads = {wad};
    const auto retry = build(req,backend);
    EXPECT_EQ(retry.status,"succeeded") << read(retry.directory+"/build.log").right(1400).toStdString();
    EXPECT_TRUE(read(req.project.map)==small);
}

TEST_F(CompilerBuild, SyntheticRoomSeparatesFullStyleSlotsFromRadOverflowEvidence) {
    const auto tools = qEnvironmentVariable("GAMS_VIS_TEST_SDHLT");
    if (tools.isEmpty()) GTEST_SKIP() << "Optional local SDHLT synthetic room run";
    const QString fixtures = QStringLiteral(GAMS_FIXTURE_DIR "/room/");
    const QDir qa(qEnvironmentVariable("GAMS_EDITOR_QA_ROOT", QStringLiteral(GAMS_FIXTURE_DIR "/../../build_qa")));
    QTemporaryDir project(qa.filePath("rad-styles-XXXXXX"));
    ASSERT_TRUE(project.isValid());
    if (qEnvironmentVariableIsSet("GAMS_EDITOR_QA_ROOT")) project.setAutoRemove(false);
    BuildRequest room;
    room.project.root = project.path();
    room.project.map = project.filePath("room.map");
    const auto wad = project.filePath("grid.wad");
    ASSERT_TRUE(QFile::copy(fixtures + "grid.wad", wad));
    room.project.wads = {wad};
    room.toolDirectory = tools;
    room.options.threads = 2;
    auto backend = adapterFor(Family::SDHLT);
    backend->architecture = ToolArchitecture::X64;
    for (const auto& [styleCount, verbose] : {std::pair{4, true}, std::pair{5, false}, std::pair{5, true}}) {
        auto map = read(fixtures + "room.map");
        for (int id = 0; id < styleCount; ++id)
            map += QString("\n{\n\"classname\" \"light\"\n\"origin\" \"%1 0 80\"\n\"style\" \"%2\"\n"
                           "\"_light\" \"255 255 255 320\"\n}\n").arg(id * 4).arg(id).toUtf8();
        ASSERT_TRUE(writeFile(room.project.map, map));
        room.stageArguments[Stage::RAD] = verbose ? "-dev 3 -verbose" : "";
        const auto result = build(room, *backend);
        ASSERT_EQ(result.status, "succeeded") << result.directory.toStdString();
        const auto rows = result.report.stats["lightmap_summary"]["full_style_faces"].toArray();
        EXPECT_FALSE(rows.isEmpty());
        const auto log = read(result.directory + "/build.log").split('\n');
        const bool overflow = styleCount == 5 && verbose;
        EXPECT_EQ(has(result, "compiler.rad_style_overflow"), overflow);
        for (const auto& finding : result.report.items) {
            if (finding.rule_id != "compiler.rad_style_overflow") continue;
            const auto raw = log.value(finding.location.section(':', -1).toInt() - 1);
            EXPECT_TRUE(raw.startsWith("RAD stdout | ") || raw.startsWith("RAD stderr | "));
            EXPECT_TRUE(raw.contains("too many light styles on a face"));
            EXPECT_TRUE(finding.description.contains(QString::fromLocal8Bit(raw.mid(raw.indexOf(" | ") + 3)).trimmed()));
        }
        const auto json = QJsonDocument::fromJson(read(result.directory + "/qa.json"));
        EXPECT_EQ(json["statistics"]["lightmap_summary"]["full_style_faces"].toArray(), rows);
        EXPECT_EQ(read(result.directory + "/qa.html").contains("compiler.rad_style_overflow"), overflow);
        const auto key = QStringLiteral("styles_%1_%2").arg(styleCount).arg(verbose ? "verbose" : "normal");
        if (!project.autoRemove()) RecordProperty(key.toStdString(), result.directory.toStdString());
    }
}

TEST_F(CompilerBuild, PlayerClearanceWarningsAreNonfatalAndClearAfterMovingSites) {
    auto map = read(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    map.replace("grid.wad", "brick.wad");
    map.replace("\"origin\" \"0 0 48\"", "\"origin\" \"120 0 48\"");
    map += "\n{\n\"classname\" \"info_teleport_destination\"\n\"targetname\" \"high_exit\"\n"
           "\"origin\" \"0 0 56\"\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, map));
    const auto result = build(req, adapter);
    ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
    EXPECT_TRUE(has(result, "map.spawn_blocked"));
    EXPECT_TRUE(has(result, "map.teleport_blocked"));
    EXPECT_TRUE(read(result.directory + "/build.log").contains("high_exit"));
    EXPECT_EQ(read(req.project.map), map);

    map.replace("\"120 0 48\"", "\"0 0 48\"");
    map.replace("\"0 0 56\"", "\"0 0 0\"");
    ASSERT_TRUE(writeFile(req.project.map, map));
    const auto moved = build(req, adapter);
    ASSERT_EQ(moved.status, "succeeded") << read(moved.directory + "/build.log").toStdString();
    EXPECT_FALSE(has(moved, "map.spawn_blocked"));
    EXPECT_FALSE(has(moved, "map.teleport_blocked"));
}

TEST_F(CompilerBuild, ReportsMapAndResourceIssuesTogetherBeforeCompiling) {
    auto map = read(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    map.replace("grid.wad", "brick.wad");
    map.replace("info_player_start", "info_target");
    map.replace("( -144 -144 -16 ) ( -144 -143 -16 ) ( -144 -144 -15 )",
                "( -144 -144 -16 ) ( -144 -143 -16 ) ( -144 -142 -16 )");
    map += "{\n\"classname\" \"env_sprite\"\n\"model\" \"sprites/missing.spr\"\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, map));
    auto result = build(req, adapter);
    EXPECT_EQ(result.status, "failed");
    EXPECT_TRUE(has(result, "map.degenerate_plane"));
    EXPECT_TRUE(has(result, "map.player_spawn"));
    EXPECT_TRUE(has(result, "asset.missing"));
    EXPECT_FALSE(QFileInfo::exists(result.directory + "/CSG.stdout.log"));
}

TEST(MapDiagnostics, SmallCarvesKeepSourceWarningsAndRequireAnIntactStamp) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_FIXTURE_DIR "/room/small-brush-volumes.map"));
    ASSERT_TRUE(map);
    const auto& entity = map.value().entities().front();
    ASSERT_EQ(entity.brushes.size(), 9);
    auto tiny = map.value().view(entity.brushes[6].span).toByteArray();
    auto tagged = tiny;
    tagged.insert(tagged.size() - 1, carveStamp(tiny));
    auto edited = tagged;
    edited.insert(1, " ");
    auto test = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n" + tiny + "\n" + tagged + "\n" + edited + "\n}\n");
    ASSERT_TRUE(test);
    QHash<QString, QByteArray> eligible;
    const auto reports = checkMapInput(test.value(), false, {}, 8., &eligible);
    EXPECT_EQ(std::count_if(reports.cbegin(), reports.cend(), [](const auto& item) {
        return item.rule_id == "map.small_brush" && item.severity == "WARNING";
    }), 3);
    ASSERT_EQ(eligible.size(), 1);
    EXPECT_TRUE(eligible.cbegin().key().endsWith("brush 1"));
    EXPECT_EQ(eligible.cbegin().value(), carveStamp(tiny));
    checkMapInput(test.value(), false, {}, 0., &eligible);
    EXPECT_TRUE(eligible.isEmpty());
}

TEST(MapDiagnostics, BoxPlanesAreNotCornersAndStillRequireValidTextureAxesAndWinding) {
    const auto room = MapDocument::read(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    ASSERT_TRUE(room);
    auto box = room.value().entities().first().brushes.first();
    ASSERT_EQ(box.faces.size(), 6);
    // The floor is 288 x 288 x 16. Its plane points describe unit triangles.
    constexpr double volume = 288. * 288. * 16.;
    ASSERT_EQ(convexBrushVolume(box), volume);
    const auto data = QByteArray("{\n\"classname\" \"worldspawn\"\n") +
                      room.value().view(box.span).toByteArray() + "\n}\n";
    const auto doc = MapDocument::parse(data);
    ASSERT_TRUE(doc);
    for (const auto limit : {0., volume, volume + 1.}) {
        const auto findings = checkMapInput(doc.value(), false, {}, limit);
        EXPECT_EQ(std::count_if(findings.cbegin(), findings.cend(), [](const Finding& f) {
            return f.rule_id == "map.small_brush";
        }), limit > volume ? 1 : 0);
    }
    std::reverse(box.faces.begin(), box.faces.end());
    EXPECT_TRUE(checkBrushInput(box, 2, 9).isEmpty());
    auto broken = box;
    broken.faces[3].axes[1] = broken.faces[3].axes[0];
    const auto invalid = checkBrushInput(broken, 2, 9);
    ASSERT_EQ(invalid.size(), 1);
    EXPECT_EQ(invalid.first().rule_id, "map.invalid_texture_axes");
    EXPECT_EQ(invalid.first().location, "entity 2, brush 9, side 3");
    broken = box;
    broken.faces[5] = broken.faces[0];
    const auto duplicate = checkBrushInput(broken, 2, 9);
    ASSERT_EQ(duplicate.size(), 1);
    EXPECT_EQ(duplicate.first().rule_id, "map.duplicate_plane");
    EXPECT_EQ(duplicate.first().location, "entity 2, brush 9, sides 0 and 5");
    broken = box;
    std::swap(broken.faces[0].points[1], broken.faces[0].points[2]);
    const auto open = checkBrushInput(broken, 2, 9);
    ASSERT_EQ(open.size(), 1);
    EXPECT_EQ(open.first().rule_id, "map.open_brush");
}

TEST(MapDiagnostics, DISABLED_BrushPreflightTiming) {
    const auto room = MapDocument::read(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    ASSERT_TRUE(room);
    const auto& floor = room.value().entities().first().brushes.first();
    for (const int shear : {0, 1}) {
        QByteArray bytes = "{\n\"classname\" \"worldspawn\"\n";
        for (int i = 0; i < 12000; ++i) {
            bytes += "{\n";
            for (const auto& face : floor.faces) {
                for (const auto& p : face.points) {
                    const int x = int(p[0]) + (i % 120 - 60) * 320 + shear * int(p[2]);
                    const int y = int(p[1]) + (i / 120 - 50) * 320;
                    bytes += "( " + QByteArray::number(x) + " " + QByteArray::number(y) + " " +
                             QByteArray::number(int(p[2])) + " ) ";
                }
                bytes += room.value().view({face.texture.begin, face.span.end});
                bytes += '\n';
            }
            bytes += "}\n";
        }
        const auto parsed = MapDocument::parse(bytes + "}\n{\"classname\" \"info_player_start\" \"origin\" \"0 0 128\"}\n");
        ASSERT_TRUE(parsed);
        const auto& doc = parsed.value();
        ASSERT_EQ(doc.region(), MapRegion::Known);
        const auto& brushes = doc.entities().first().brushes;
        ASSERT_EQ(brushes.size(), 12000);
        for (int i = 0; i < 10; ++i) {
            QElapsedTimer timer;
            timer.start();
            const auto reports = checkMapInput(doc, false);
            const auto ns = timer.nsecsElapsed();
            ASSERT_TRUE(reports.isEmpty()) << reports.first().rule_id.toStdString();
            RecordProperty(std::string(shear ? "shear_" : "box_") + std::to_string(i), std::to_string(ns));
        }
    }
}

TEST(MapDiagnostics, SmallBrushUsesClippedVolumeAndStrictThreshold) {
    const auto bytes = readMapBytes(QStringLiteral(GAMS_FIXTURE_DIR "/room/small-brush-volumes.map"));
    ASSERT_TRUE(bytes);
    const auto map = MapDocument::parse(QByteArray(bytes.value()).replace("\r\n", "\n").replace("\n", "\r\n"));
    ASSERT_TRUE(map);
    const auto& brushes = map.value().entities().front().brushes;
    ASSERT_EQ(brushes.size(), 9);
    const std::array<double, 3> expected{1., 8., 4.};
    for (int i = 0; i < 3; ++i) {
        auto brush = brushes[6 + i];
        for (auto& face : brush.faces)
            for (auto& p : face.points) {
                p[0] += 30000.125;
                p[2] -= 12000.25;
            }
        const auto v = convexBrushVolume(brush);
        ASSERT_TRUE(v);
        EXPECT_NEAR(*v, expected[i], 1e-12);
    }
    for (double limit : {0., 1., 4., 8., 8.01}) {
        QList<Finding> hits;
        for (const auto& f : checkMapInput(map.value(), false, {}, limit))
            if (f.rule_id == "map.small_brush") hits << f;
        int row = 0;
        const std::array<int, 3> lines{54, 63, 72};
        for (int i = 0; i < 3; ++i) {
            if (expected[i] >= limit) continue;
            ASSERT_LT(row, hits.size());
            EXPECT_EQ(hits[row].severity, "WARNING");
            EXPECT_EQ(hits[row].location, QString("MAP 第 %1 行 · entity 0, brush %2").arg(lines[i]).arg(i + 6));
            EXPECT_TRUE(hits[row].description.contains(QString("体积 %1 立方单位").arg(expected[i])));
            ++row;
        }
        EXPECT_EQ(hits.size(), row);
    }
    auto open = brushes[6];
    open.faces.removeLast();
    EXPECT_FALSE(convexBrushVolume(open));

    // An integer shear preserves volume. A small shrink really does fall below the boundary.
    for (double scale : {1., 0.9999999}) {
        QByteArray text = "{\n\"classname\" \"func_wall\"\n{\n";
        for (const auto& face : brushes[7].faces) {
            for (const auto& p : face.points)
                text += QString("( %1 %2 %3 ) ").arg((p[0] - 3*p[1])*scale, 0, 'g', 16)
                            .arg(p[1] + p[2]).arg(p[2]).toLatin1();
            text += "GRID 0 0 0 1 1\n";
        }
        const auto sloped = MapDocument::parse(text + "}\n}\n");
        ASSERT_TRUE(sloped);
        const auto reports = checkMapInput(sloped.value(), false, {}, 8);
        EXPECT_EQ(std::count_if(reports.cbegin(), reports.cend(), [](const Finding& f) {
            return f.rule_id == "map.small_brush";
        }), scale == 1. ? 0 : 1);
    }
}

TEST(MapDiagnostics, OriginBrushMatchesWholeTextureNamesOnlyInWorldspawn) {
    const auto fixture = readMapBytes(QStringLiteral(GAMS_FIXTURE_DIR "/room/world-origin-brush.map"));
    ASSERT_TRUE(fixture);
    QByteArray source = QByteArray::fromHex("efbbbf") + fixture.value();
    source.replace("\r\n", "\n").replace("\n", "\r\n").replace(" ORIGIN ", " \"oRiGiN\" ");
    auto check = [](const QByteArray& bytes, bool misplaced) {
        const auto doc = MapDocument::parse(bytes);
        ASSERT_TRUE(doc);
        const auto hits = checkMapInput(doc.value(), false);
        ASSERT_EQ(hits.size(), misplaced ? 1 : 0);
        if (misplaced) {
            EXPECT_EQ(hits.first().rule_id, "map.world_origin_brush");
            EXPECT_EQ(hits.first().severity, "WARNING");
            EXPECT_EQ(hits.first().location, "MAP 第 54 行 · entity 0, brush 6");
            EXPECT_TRUE(hits.first().description.contains("worldspawn 的笔刷 6"));
        }
    };
    check(source, true);
    const auto firstWorldFace = source.indexOf("\"oRiGiN\"");
    ASSERT_GE(firstWorldFace, 0);
    source.replace(firstWorldFace, 8, "\"ORIGIN_TRIM\"");
    check(source, false); // The other five world faces and the entire door pivot still say ORIGIN.
}

TEST(MapDiagnostics, OpenBrushRequiresAnEscapingDirectionAndAnInterior) {
    const auto bytes = readMapBytes(QStringLiteral(GAMS_FIXTURE_DIR "/room/open-brush.map"));
    ASSERT_TRUE(bytes);
    const auto map = MapDocument::parse(QByteArray(bytes.value()).replace("\r\n", "\n").replace("\n", "\r\n"));
    ASSERT_TRUE(map);
    ASSERT_EQ(map.value().region(), MapRegion::Known);
    const auto& brushes = map.value().entities().last().brushes;
    ASSERT_EQ(brushes.size(), 3);
    EXPECT_EQ(brushes[0].faces.size(), 6);
    EXPECT_EQ(brushes[1].faces.size(), 5);
    EXPECT_EQ(brushes[2].faces.size(), 5);
    for (double threshold : {0., 8.}) {
        const auto reports = checkMapInput(map.value(), false, {}, threshold);
        ASSERT_EQ(reports.size(), 1);
        EXPECT_EQ(reports.first().rule_id, "map.open_brush");
        EXPECT_EQ(reports.first().severity, "WARNING");
        EXPECT_EQ(reports.first().location, "MAP 第 74 行 · entity 3, brush 1");
        EXPECT_TRUE(reports.first().description.contains("func_wall（targetname=brush_check）"));
    }
    for (int side = 0; side < 6; ++side) {
        auto open = brushes[0];
        open.faces.removeAt(side);
        EXPECT_TRUE(hasUnboundedBrushInterior(open)) << side;
    }
    // Rotate/shear all three axes, so the only escaping ray of the open tube is oblique.
    for (int i = 0; i < brushes.size(); ++i) {
        auto tilted = brushes[i];
        for (auto& face : tilted.faces)
            for (auto& p : face.points)
                p = {30000 - 6*p[0] - 11*p[1] - 12*p[2], -20000 + p[0] + 13*p[1] + 13*p[2],
                     12*p[1] - 12*p[2]};
        EXPECT_EQ(hasUnboundedBrushInterior(tilted), i == 1);
    }
    // The side planes still admit an upward direction, but the two X constraints cannot meet.
    auto empty = brushes[1];
    for (auto& p : empty.faces[0].points) p[0] += 32;
    EXPECT_FALSE(hasUnboundedBrushInterior(empty));
    for (auto& p : empty.faces[0].points) p[0] -= 16;
    EXPECT_FALSE(hasUnboundedBrushInterior(empty)); // Zero-width slab.

    // A minute tilt closes the brush far away, beyond the finite clipping seed.
    auto capped = brushes[1];
    auto lid = capped.faces[0];
    lid.points = {{{0, 0, 0}, {0, 1, 0}, {1e-15, 0, 1}}};
    capped.faces.append(lid);
    EXPECT_FALSE(hasUnboundedBrushInterior(capped));
}

TEST(MapDiagnostics, PlaneConflictsUseGeometryOrientationAndBrushScope) {
    // On z = x + y - 30000, using different triangles and texture projections.
    const QByteArray plane = "( 30000 0 0 ) ( 30001 0 1 ) ( 30000 1 1 ) GRID 0 0 0 1 1\n";
    const QByteArray duplicate = "( 30100 2 102 ) ( 30104 2 106 ) ( 30104 5 109 ) BRICK 2 8 90 1 2\n";
    const QByteArray opposite = "( 30100 2 102 ) ( 30104 5 109 ) ( 30104 2 106 ) GRID 0 0 0 1 1\n";
    const QByteArray nearby = "( 30000 0 .000001 ) ( 30001 0 1.000001 ) ( 30000 1 1.000001 ) GRID 0 0 0 1 1\n";
    const QByteArray tilted = "( 30000 0 0 ) ( 30001 0 1 ) ( 30000 1 1.00001 ) GRID 0 0 0 1 1\n";
    const QByteArray degenerate = "( 30100 2 102 ) ( 30100 2 102 ) ( 30100 2 102 ) GRID 0 0 0 1 1\n";
    const auto map = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n{\n" + plane + nearby + tilted +
        duplicate + opposite + degenerate + "}\n{\n" + duplicate + "}\n}\n");
    ASSERT_TRUE(map);
    QStringList same, reversed, invalid;
    for (const auto& finding : checkMapInput(map.value(), false)) {
        if (finding.rule_id == "map.duplicate_plane") same << finding.location;
        if (finding.rule_id == "map.opposite_plane") reversed << finding.location;
        if (finding.rule_id == "map.degenerate_plane") invalid << finding.location;
    }
    EXPECT_EQ(same, QStringList{"entity 0, brush 0, sides 0 and 3"});
    EXPECT_EQ(reversed, QStringList{"entity 0, brush 0, sides 0 and 4"});
    EXPECT_EQ(invalid, QStringList{"entity 0, brush 0, side 5"});
}

TEST_F(CompilerBuild, ActiveFgdIdentifiesBrushlessEntitiesAndKeepsOriginalMapLines) {
    const auto solid = FgdCatalog::parse("@SolidClass = worldspawn []\n@SolidClass = custom_gate []\n"
                                         "@BaseClass = shared []\n@PointClass = func_marker []\n");
    const auto point = FgdCatalog::parse("@PointClass = custom_gate []\n");
    ASSERT_TRUE(solid && point);
    QByteArray bytes = QByteArray::fromHex("efbbbf") + "// synthetic\r\n";
    bytes += "{ \"classname\" \"worldspawn\" \"wad\" \"brick.wad\" }\r"
             "{ \"targetname\" \"北门\"\r\n\t\"classname\" \"CUSTOM_GATE\" }\n"
             "// another copy of the same class\r"
             "{ \"classname\" \"custom_gate\" }\n"
             "{ \"classname\" \"shared\" }\n{ \"classname\" \"func_unknown\" }\n"
             "{ \"classname\" \"func_marker\" }\n"
             "{ \"classname\" \"custom_gate\" {\n( 0 0 0 ) ( 1 0 0 ) ( 0 1 0 ) GRID 0 0 0 1 1\n} }\n";
    ASSERT_TRUE(writeFile(req.project.map, bytes));
    req.fgd = solid.value();
    req.single = Stage::CSG;
    const auto result = build(req, adapter);
    EXPECT_EQ(result.status, "failed");
    EXPECT_FALSE(QFileInfo::exists(result.directory + "/CSG.stdout.log"));
    const auto log = read(result.directory + "/build.log").split('\n');
    QStringList hits;
    for (const auto& finding : result.report.items) {
        if (finding.rule_id != "map.empty_solid_entity") continue;
        EXPECT_EQ(finding.severity, "ERROR");
        const auto row = finding.location.section(':', -1).toInt() - 1;
        hits << QString::fromUtf8(log.value(row));
    }
    ASSERT_EQ(hits.size(), 2);
    EXPECT_TRUE(hits[0].contains("MAP 第 4 行") && hits[0].contains("CUSTOM_GATE") && hits[0].contains("北门"));
    EXPECT_TRUE(hits[1].contains("MAP 第 6 行") && hits[1].contains("custom_gate"));
    EXPECT_FALSE(hits[1].contains("targetname"));
    req.fgd = point.value();
    const auto next = build(req, adapter);
    EXPECT_EQ(next.status, "succeeded") << read(next.directory + "/build.log").toStdString();
    EXPECT_FALSE(has(next, "map.empty_solid_entity"));
}

TEST(MapDiagnostics, ActiveFgdResolvesTargetsInSourceOrderAcrossEntities) {
    const auto fgd = FgdCatalog::parse(R"(
        @BaseClass = Outputs [
            route(target_destination)
            recipient(target_name_or_class)
            target(string)
        ]
        @PointClass base(Outputs) = relay []
        @PointClass = receiver [alias(target_source)]
    )");
    ASSERT_TRUE(fgd);
    const auto map = MapDocument::parse(QByteArray::fromHex("efbbbf") +
        "{ \"classname\" \"relay\"\r\n"
        "  \"route\" \"typo\"\r"
        "  \"route\" \"shared\"\n"
        "  \"route\" \"!activator\"\r\n"
        "  \"target\" \"free text\"\n"
        "  \"recipient\" \"receiver\"\n"
        "  \"route\" \"receiver\"\n"
        "  \"route\" \"custom_name\"\n"
        "  \"targetname\" \"按钮\" }\n"
        "{ \"classname\" \"receiver\" \"alias\" \"shared\" }\n"
        "{ \"classname\" \"receiver\" \"alias\" \"shared\" }\n"
        "{ \"classname\" \"mod_entity\" \"targetname\" \"custom_name\" }\n");
    ASSERT_TRUE(map);
    auto missing = [&](const FgdCatalog& catalog) {
        QList<Finding> result;
        for (const auto& f : checkMapInput(map.value(), false, catalog))
            if (f.rule_id == "map.missing_entity_target") result.append(f);
        return result;
    };
    const auto hits = missing(fgd.value());
    ASSERT_EQ(hits.size(), 2);
    EXPECT_EQ(hits[0].severity, "WARNING");
    EXPECT_EQ(hits[0].location, "MAP 第 2 行 · entity 0");
    EXPECT_TRUE(hits[0].description.contains("relay（targetname=按钮）"));
    EXPECT_TRUE(hits[0].description.contains("route") && hits[0].description.contains("typo"));
    EXPECT_EQ(hits[1].location, "MAP 第 7 行 · entity 0");
    EXPECT_TRUE(hits[1].description.contains("route") && hits[1].description.contains("receiver"));

    const auto otherGame = FgdCatalog::parse("@PointClass = relay [route(string) target(target_destination)]");
    ASSERT_TRUE(otherGame);
    const auto otherHits = missing(otherGame.value());
    ASSERT_EQ(otherHits.size(), 1);
    EXPECT_EQ(otherHits[0].location, "MAP 第 5 行 · entity 0");
    EXPECT_TRUE(otherHits[0].description.contains("free text"));
    EXPECT_TRUE(missing({}).isEmpty());
}

TEST(MapDiagnostics, UndeclaredFieldsUseActiveInheritedFgdAndTheOriginalKeyLine) {
    const auto map = MapDocument::parse(QByteArray::fromHex("efbbbf") +
        "{ \"classname\" \"worldspawn\" \"wad\" \"grid.wad\" \"mapversion\" \"220\" }\r\n"
        "{ \"classname\" \"CUSTOM_GATE\"\r"
        "  \"speeed\"\r\n \"\"\n"
        "  \"SPEED\" \"100\" \"targetname\" \"北门\" }\n"
        "{ \"classname\" \"multi_manager\" \"gate#1\" \"2\" }\n"
        "{ \"classname\" \"mod_only\" \"mod_key\" \"on\" }\n"
        "{ \"classname\" \"custom_gate\" \"extra\" \"0\" }\n");
    ASSERT_TRUE(map);
    auto run = [&](const FgdCatalog& catalog) {
        QList<Finding> result;
        for (const auto& f : checkMapInput(map.value(), false, catalog))
            if (f.rule_id == "map.undeclared_entity_field") result << f;
        return result;
    };
    const auto a = FgdCatalog::parse("@SolidClass = worldspawn []\n@BaseClass = mover [speed(integer)]\n"
                                     "@PointClass base(mover) = custom_gate []\n@PointClass = multi_manager []");
    ASSERT_TRUE(a);
    const auto hits = run(a.value());
    ASSERT_EQ(hits.size(), 2);
    EXPECT_EQ(hits[0].severity, "WARNING");
    EXPECT_EQ(hits[0].location, "MAP 第 3 行 · entity 1");
    EXPECT_TRUE(hits[0].description.contains("CUSTOM_GATE（targetname=北门）") && hits[0].description.contains("speeed"));
    EXPECT_EQ(hits[1].location, "MAP 第 8 行 · entity 4");
    EXPECT_TRUE(hits[1].description.contains("custom_gate") && hits[1].description.contains("extra"));
    const auto b = FgdCatalog::parse("@PointClass = custom_gate [speeed(string) extra(integer)]");
    ASSERT_TRUE(b);
    const auto other = run(b.value());
    ASSERT_EQ(other.size(), 1);
    EXPECT_EQ(other[0].location, "MAP 第 5 行 · entity 1");
    EXPECT_TRUE(other[0].description.contains("SPEED"));
    EXPECT_TRUE(run({}).isEmpty());
}

TEST(MapDiagnostics, TextureAxesMustSpanTheFace) {
    // z = x + y, normal (-1,-1,1). Each brush has the same face with one projection under test.
    const QList<QByteArray> projections{
        "[ 0 0 0 0 ] [ 0 1 0 0 ]",       // Zero U.
        "[ 1 0 0 0 ] [ -2 -2 2 0 ]",     // V perpendicular to this sloped face.
        "[ 1 0 0 0 ] [ -2 0 0 0 ]",      // Opposite axes.
        "[ 1 0 0 0 ] [ 0 -1 1 0 ]",      // V = U + normal: same direction on this face.
        "[ 1 0 0 0 ] [ 2 -1 0 0 ]",      // Independent, sheared, mirrored.
        "[ .001 0 0 7 ] [ 0 50 0 -3 ]",  // Different lengths and shifts.
        "[ 1 0 0 0 ] [ 1 .000001 0 0 ]", // Narrow, but still spans the face.
        "4 8",                            // Classic projection with implicit axes.
        "[ -1 -1 1 0 ] [ 0 0 0 0 ]"};    // Both ineffective.
    QByteArray source = "{\n\"classname\" \"worldspawn\"\n";
    for (const auto& projection : projections)
        source += "{\n( 0 0 0 ) ( 1 0 1 ) ( 0 1 1 ) GRID " + projection + " 30 -1 2\n}\n";
    // V = U + 17*(-705,107,-759). Comparing two separately rounded projections can miss this.
    const QByteArray oblique = "{\n( 0 0 0 ) ( 107 705 0 ) ( 0 759 107 ) GRID [ 169 -369 147 0 ] ";
    source += oblique + "[ -11816 1450 -12756 0 ] 0 1 1\n}\n";
    source += oblique + "[ -11816 1450 -12755 0 ] 0 1 1\n}\n";
    const auto map = MapDocument::parse(source + "}\n");
    ASSERT_TRUE(map);
    ASSERT_EQ(map.value().region(), MapRegion::Known);
    QStringList locations;
    for (const auto& finding : checkMapInput(map.value(), false))
        if (finding.rule_id == "map.invalid_texture_axes") {
            EXPECT_EQ(finding.severity, "ERROR");
            locations << finding.location;
        }
    const QStringList expected{"entity 0, brush 0, side 0", "entity 0, brush 1, side 0",
                               "entity 0, brush 2, side 0", "entity 0, brush 3, side 0",
                               "entity 0, brush 8, side 0", "entity 0, brush 9, side 0"};
    EXPECT_EQ(locations, expected);
}

TEST_F(CompilerBuild, EstimatesStraightOpeningOnlyWhenBoxRoomHasAnUnblockedRay) {
    auto map = read(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    map.replace("grid.wad", "brick.wad");
    map += "{\n\"classname\" \"env_sprite\"\n\"model\" \"sprites/missing.spr\"\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, map));
    auto sealed = build(req, adapter);
    ASSERT_TRUE(has(sealed, "asset.missing"));
    EXPECT_FALSE(has(sealed, "map.possible_leak"));
    const auto ceiling = map.indexOf("{\n( -144 -144 128 ");
    ASSERT_GE(ceiling, 0);
    map.remove(ceiling, map.indexOf("}\n", ceiling) + 2 - ceiling);
    ASSERT_TRUE(writeFile(req.project.map, map));
    auto open = build(req, adapter);
    ASSERT_TRUE(has(open, "asset.missing"));
    ASSERT_TRUE(has(open, "map.possible_leak"));
    for (const auto& finding : open.report.items) {
        if (finding.rule_id != "map.possible_leak") continue;
        EXPECT_EQ(finding.severity, "WARNING");
        EXPECT_TRUE(finding.description.contains("+Z"));
        EXPECT_FALSE(finding.description.contains("-Z"));
    }
}

TEST_F(CompilerBuild, FindsBentPassageAndDropsWarningWhenOnlyItsOpeningIsSealed) {
    auto map = read(QStringLiteral(GAMS_FIXTURE_DIR "/room/bent-leak.map"));
    map.replace("grid.wad", "brick.wad");
    map += "{\n\"classname\" \"env_sprite\"\n\"model\" \"sprites/missing.spr\"\n}\n";
    ASSERT_TRUE(writeFile(req.project.map, map));
    const auto open = build(req, adapter);
    ASSERT_TRUE(has(open, "asset.missing"));
    ASSERT_TRUE(has(open, "map.possible_leak"));
    for (const auto& issue : open.report.items)
        if (issue.rule_id == "map.possible_leak") EXPECT_TRUE(issue.description.contains("(400, 64, 60)"));
    EXPECT_FALSE(QFileInfo::exists(open.directory + "/BSP.stdout.log"));

    const QByteArray edge = "( 384 48 0 ) ( 385 48 0 ) ( 384 48 1 )";
    ASSERT_EQ(map.count(edge), 1);
    map.replace(edge, "( 384 80 0 ) ( 385 80 0 ) ( 384 80 1 )");
    ASSERT_TRUE(writeFile(req.project.map, map));
    const auto sealed = build(req, adapter);
    EXPECT_TRUE(has(sealed, "asset.missing"));
    EXPECT_FALSE(has(sealed, "map.possible_leak"));
}

TEST_F(CompilerBuild, RefinesOnlyACorrespondingContinuousPointfileCrossing) {
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_FIXTURE_DIR "/room/bent-leak.map"), root.filePath("level.map")));
    const QString marker = "(532, -16, 72)";
    const QByteArray turns = "36 100 28 - 128 328 64\n128 328 64 - 184 128 64\n184 128 64 - 256 64 64\n";
    const QByteArray crossing = "256 64 64 - 400 64 56\n400 64 56 - 532 -16 72\n";
    const auto lin = root.filePath("level.lin");
    const QDir dir(root.path());
    EXPECT_TRUE(tracedMapOpening(dir, marker).isEmpty());
    ASSERT_TRUE(writeFile(lin, turns + crossing));
    EXPECT_TRUE(tracedMapOpening(dir, marker).isEmpty()); // Stops at the bounds, without entering exterior air.
    ASSERT_TRUE(writeFile(lin, turns + crossing + "532 -16 72 - 664 -28 64\n"));
    EXPECT_EQ(tracedMapOpening(dir, marker), "(400, 64, 56)");
    EXPECT_TRUE(tracedMapOpening(dir, "(1, 2, 3)").isEmpty());
    ASSERT_TRUE(writeFile(lin, turns + "256 64 64 - 400 110 56\n400 110 56 - 532 -16 72\n"));
    EXPECT_TRUE(tracedMapOpening(dir, marker).isEmpty());
    ASSERT_TRUE(writeFile(lin, turns + "100 50 50 - 532 -16 72\n"));
    EXPECT_TRUE(tracedMapOpening(dir, marker).isEmpty());
}

TEST_F(CompilerBuild, ASlopedMouthBlockedAtItsInnerEndIsNotALeak) {
    const auto source = MapDocument::read(QStringLiteral(GAMS_FIXTURE_DIR "/room/sloped-slit.map"));
    ASSERT_TRUE(source);
    MapDraft draft(source.value());
    const QList<std::array<double, 3>> starts{{48, 64, 48}};
    ASSERT_TRUE(estimateMapLeak(draft.document(), starts));
    ASSERT_TRUE(draft.addBox({384, 48, 0}, {386, 80, 128}, "GRID"));
    EXPECT_FALSE(estimateMapLeak(draft.document(), starts));
    ASSERT_TRUE(draft.undo());
    EXPECT_TRUE(estimateMapLeak(draft.document(), starts));
}

TEST_F(CompilerBuild, ChainedSlitsRequirePositiveClearanceAtBothJunctions) {
    const auto source = read(QStringLiteral(GAMS_FIXTURE_DIR "/room/chained-slits.map"));
    const QByteArray lower = "( 368 48 40 ) ( 368 50 42 ) ( 370 48 39 )";
    const QByteArray upper = "( 368 48 42 ) ( 370 48 41 ) ( 368 50 44 )";
    ASSERT_EQ(source.count(lower), 1);
    ASSERT_EQ(source.count(upper), 1);
    const QList<std::array<double, 3>> starts{{48, 64, 48}};
    for (int shift : {0, 1, 2, 3}) {
        SCOPED_TRACE(shift);
        auto map = source;
        map.replace(lower, QString("( 368 48 %1 ) ( 368 50 %2 ) ( 370 48 %3 )")
                          .arg(40+shift).arg(42+shift).arg(39+shift).toLatin1());
        map.replace(upper, QString("( 368 48 %1 ) ( 370 48 %2 ) ( 368 50 %3 )")
                          .arg(42+shift).arg(41+shift).arg(44+shift).toLatin1());
        const auto parsed = MapDocument::parse(map);
        ASSERT_TRUE(parsed);
        const auto leak = estimateMapLeak(parsed.value(), starts);
        ASSERT_EQ(leak.has_value(), shift < 2);
        if (leak) EXPECT_TRUE(leak->description.contains("(400, 64, 57)"));
    }
}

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

TEST_F(CompilerBuild, Map2CurveBendsCompositeProfile) {
    const auto path = root.filePath("profile.map");
    MapDraft profile(MapDocument::parse(data).value());
    ASSERT_TRUE(profile.addBox({-64, 0, 0}, {-32, 16, 8}, "GRID"));
    ASSERT_TRUE(profile.addPrimitive(BrushPrimitive::Wedge, {-64, 0, 8}, {-32, 16, 24}, 0, 4, "SLOPE"));
    ASSERT_TRUE(writeFile(path, profile.document().originalBytes()));
    req.map2Curve = Map2CurveOptions{path, 64, 3};
    const auto result = build(req, adapter);
    ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
    const auto manifest = QJsonDocument::fromJson(read(result.directory + "/manifest.json")).object();
    EXPECT_EQ(manifest["map2curve"].toObject()["map_sha256"], manifest["staged_map_sha256"]);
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
    EXPECT_EQ(read(req.project.map), data);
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

TEST_F(CompilerBuild, RemovedConverterCannotBypassPreflightOrReplayLegacyBuilds) {
    const auto run = build(req, adapter);
    ASSERT_EQ(run.status, "succeeded");
    auto manifest = QJsonDocument::fromJson(read(run.directory + "/manifest.json")).object();
    auto options = manifest["options"].toObject();
    EXPECT_FALSE(options.contains("use_map2prop"));
    options["use_map2prop"] = true;
    manifest["options"] = options;
    EXPECT_FALSE(readHistoricalBuild(manifest));
    ASSERT_TRUE(writeFile(req.project.map, data + "{\n\"classname\" \"env_sprite\"\n"
        "\"model\" \"models/map2prop/missing.mdl\"\n}\n"));
    const auto incomplete = build(req, adapter);
    EXPECT_TRUE(has(incomplete, "asset.missing"));
    EXPECT_FALSE(QFileInfo::exists(incomplete.directory + "/level.p0"));
}
TEST_F(CompilerBuild, HistoryRestoresRelightFromNewAndPreviousManifests) {
    req.options.threads = 3;
    req.smallBrushVolume = 4.5;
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
            auto options = manifest["options"].toObject();
            options.remove("small_brush_volume");
            manifest["options"] = options;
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
        EXPECT_EQ(replay.smallBrushVolume, legacy ? defaultSmallBrushVolume : 4.5);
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
TEST_F(CompilerBuild, PackagesAmbientWaveWithCueIntact) {
    const auto path = root.filePath("sound/ambience/loop.wav");
    ASSERT_TRUE(QDir(root.path()).mkpath("sound/ambience"));
    ASSERT_TRUE(writeFile(root.filePath("source.wav"), fixture::pcmWave()));
    const auto original = assets::Wave::open(root.filePath("source.wav"));
    ASSERT_TRUE(original);
    ASSERT_TRUE(original.value().saveLoopCopy(path, 0));
    ASSERT_TRUE(writeFile(req.project.map, data + R"({
"classname" "ambient_generic"
"origin" "0 0 64"
"message" "ambience/loop.wav"
}
)"));
    req.project.assetRoots = {root.path()};
    req.embedTextures = true;
    const auto result = build(req, adapter);
    ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
    QZipReader archive(result.directory + "/package.zip");
    EXPECT_EQ(archive.fileData("sound/ambience/loop.wav"), read(path));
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
TEST_F(CompilerBuild, CustomSkyFreezesLooseFilesAndReplaysWithoutLocalPaths) {
    const auto source = root.filePath("outside");
    ASSERT_TRUE(QDir().mkpath(source));
    const auto bytes = QByteArray::fromHex("0000020000000000000000000100010018003070ef");
    const QStringList sides{"rt", "lf", "bk", "ft", "up", "dn"};
    for (const auto& side : sides) ASSERT_TRUE(writeFile(source + "/dawn" + side + ".tga", bytes));
    req.skyDirectories.insert("dawn", source);
    req.embedTextures = false;
    const auto unrelated = build(req, adapter);
    ASSERT_EQ(unrelated.status, "succeeded");
    EXPECT_TRUE(unrelated.customSky.isEmpty());
    EXPECT_TRUE(unrelated.packageFiles.isEmpty());
    data.replace("\"worldspawn\"", "\"worldspawn\"\n\"skyname\" \"dawn\"");
    ASSERT_TRUE(writeFile(req.project.map, data));
    const auto first = build(req, adapter);
    ASSERT_EQ(first.status, "succeeded") << read(first.directory + "/build.log").toStdString();
    EXPECT_EQ(first.customSky, "dawn");
    for (const auto& side : sides) {
        EXPECT_EQ(read(first.directory + "/package/gfx/env/dawn" + side + ".tga"), bytes);
        ASSERT_TRUE(QFile::remove(source + "/dawn" + side + ".tga"));
    }
    const auto missing = build(req, adapter);
    EXPECT_TRUE(has(missing, "asset.missing"));
    EXPECT_TRUE(missing.packageFiles.isEmpty());
    const auto manifest = QJsonDocument::fromJson(read(first.directory + "/manifest.json")).object();
    const auto history = readHistoricalBuild(manifest);
    ASSERT_TRUE(history);
    auto replay = history.value().request;
    EXPECT_TRUE(replay.skyDirectories.isEmpty());
    replay.project.root = root.path();
    replay.snapshotBuild = first.directory;
    replay.expectedSnapshotId = manifest["snapshot_id"].toString();
    replay.expectedStages = manifest["stages"].toArray();
    const auto restored = build(replay, adapter);
    ASSERT_EQ(restored.status, "succeeded") << read(restored.directory + "/build.log").toStdString();
    EXPECT_TRUE(restored.customSky.isEmpty());
    EXPECT_EQ(restored.packageFiles, first.packageFiles);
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
TEST_F(CompilerBuild, EachExactProbeRunsOncePerStageAndBuild) {
    const auto old = qgetenv("GAMS_MOCK_TRACE_PROBES");
    const auto restore = qScopeGuard([&] {
        if (old.isNull()) qunsetenv("GAMS_MOCK_TRACE_PROBES");
        else qputenv("GAMS_MOCK_TRACE_PROBES", old);
    });
    qputenv("GAMS_MOCK_TRACE_PROBES", "1");
    req.options.fastVis = true;
    for (int threads : {0, 1, 2}) {
        SCOPED_TRACE(threads);
        req.options.threads = threads;
        const auto result = build(req, adapter);
        ASSERT_EQ(result.status, "succeeded") << read(result.directory + "/build.log").toStdString();
        const auto probes = read(result.directory + "/mock-probes.txt").split('\n');
        for (const auto& stage : stageNames) {
            const auto prefix = stage.toLower().toUtf8() + " ";
            EXPECT_EQ(probes.count(prefix + "gamsprobeabsent"), 1);
            EXPECT_EQ(probes.count(prefix + "-threads 1 gamsprobeabsent"), 1);
            EXPECT_EQ(probes.count(prefix + "-threads 2 gamsprobeabsent"),
                      threads == 2 && (stage == "CSG" || stage == "BSP") ? 1 : 0);
        }
        EXPECT_EQ(probes.count("vis -fast gamsprobeabsent"), 1);
        EXPECT_EQ(probes.count("rad -lights input.rad gamsprobeabsent"), 1);
        if (threads) {
            const auto prefix = "-threads " + QByteArray::number(threads);
            EXPECT_EQ(probes.count("vis " + prefix + " -fast gamsprobeabsent"), 1);
            EXPECT_EQ(probes.count("rad " + prefix + " -lights input.rad gamsprobeabsent"), 1);
        }
    }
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
TEST_F(CompilerBuild, SlowVisHelpAndRadArgumentProbesAllowColdStartup) {
    ASSERT_TRUE(writeFile(root.filePath("slow-probe"), ""));
    const auto vis = adapter.detect(Stage::VIS, req.toolDirectory, root.path());
    EXPECT_TRUE(vis) << vis.error().message.toStdString();
    ASSERT_TRUE(writeFile(root.filePath("slow-rad-args"), ""));
    const auto rad = adapter.verifyInvocation(Stage::RAD,
        {adapter.resolveProgram(Stage::RAD, req.toolDirectory), {"-extra", "level"}}, root.path());
    EXPECT_TRUE(rad) << rad.error().message.toStdString();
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
