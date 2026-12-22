#include "tests/fixtures/fan_model_files.h"
#include "core/map_core/source.h"
#include "services/compiler/build.h"
#include "services/compiler/snapshot_publish.h"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <thread>
#endif
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using namespace gams;
namespace {
QByteArray contents(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
QJsonObject manifest(const BuildResult& build) {
    return QJsonDocument::fromJson(contents(build.directory + "/manifest.json")).object();
}
class SnapshotBuild : public testing::Test {
  protected:
    QTemporaryDir root;
    BuildRequest req;
    std::optional<MapDraft> draft;
    const QByteArray original =
        "// synthetic fixture\r{\"classname\" \"worldspawn\" \"wad\" /* keep */ \"C:\\old\\brick.wad;\"}\r\n"
        "{\"classname\" \"info_target\" \"targetname\" \"old\"}\n";
    void SetUp() override {
        req.project.root = root.path();
        req.project.map = root.filePath("base.map");
        req.project.wads = {root.filePath("brick.wad")};
        req.project.rad = root.filePath("lights.rad");
        req.toolDirectory = MOCK_DIR;
        ASSERT_TRUE(writeFile(req.project.map, original));
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_FIXTURE_DIR "/room/grid.wad"), req.project.wads.first()));
        ASSERT_TRUE(writeFile(req.project.rad, "light"));
        auto map = MapDocument::read(req.project.map);
        ASSERT_TRUE(map);
        draft.emplace(map.value(), req.project.map);
    }
    BuildResult run(LogSink sink = {}) {
        MockAdapter adapter;
        return build(req, adapter, sink);
    }
    void advance(const QString& value) {
        ASSERT_TRUE(
            draft->apply(draft->revision(), {{PairAction::Set, 1, draft->pairId(1, 1), "targetname", value}}));
    }
};
} // namespace
#ifdef Q_OS_WIN
TEST_F(SnapshotBuild, SnapshotPublicationWaitsForTransientFileLock) {
    const QDir workspace(root.path());
    ASSERT_TRUE(workspace.mkdir("staged"));
    ASSERT_TRUE(writeFile(root.filePath("staged/snapshot.json"), "complete"));
    const auto path = QDir::toNativeSeparators(root.filePath("staged/snapshot.json")).toStdWString();
    const auto lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(lock, INVALID_HANDLE_VALUE);
    std::jthread release([lock] {
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        CloseHandle(lock);
    });
    const auto published = gams::detail::publishSnapshotDirectory(workspace, "staged");
    ASSERT_TRUE(published) << published.error().message.toStdString();
    EXPECT_EQ(contents(root.filePath("snapshot/snapshot.json")), "complete");
    EXPECT_FALSE(workspace.exists("staged"));
}
#endif
TEST_F(SnapshotBuild, SnapshotPublicationNeverReplacesAnExistingSnapshot) {
    const QDir workspace(root.path());
    ASSERT_TRUE(workspace.mkdir("staged"));
    ASSERT_TRUE(workspace.mkdir("snapshot"));
    ASSERT_TRUE(writeFile(root.filePath("snapshot/snapshot.json"), "previous"));
    EXPECT_FALSE(gams::detail::publishSnapshotDirectory(workspace, "staged"));
    EXPECT_EQ(contents(root.filePath("snapshot/snapshot.json")), "previous");
    EXPECT_TRUE(workspace.exists("staged"));
}

TEST_F(SnapshotBuild, PreviewIsBoundedButVerifiesMapPastTheVisiblePrefix) {
    const auto input = original + "//" + QByteArray(1024 * 1024, 'a') + "\n";
    ASSERT_TRUE(writeFile(req.project.map, input));
    QTemporaryDir temp(root.filePath("preview-XXXXXX"));
    const QDir dir(temp.path());
    QList<Error> problems;
    const auto capture = freezeInputs(req.project, {}, dir, {}, problems);
    ASSERT_TRUE(capture);
    const auto& id = capture.value().snapshot.id;
    QByteArray preview;
    ASSERT_TRUE(verifySnapshot(dir, id, &preview));
    EXPECT_EQ(preview.size(), 1024 * 1024);
    EXPECT_TRUE(preview == input.first(preview.size()));
    QFile file(dir.filePath("snapshot/level.map"));
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_TRUE(file.seek(file.size() - 2));
    ASSERT_EQ(file.write("z"), 1);
    file.close();
    preview.clear();
    EXPECT_FALSE(verifySnapshot(dir, id, &preview));
    EXPECT_TRUE(preview.isEmpty());
}
TEST_F(SnapshotBuild, LargeWadSnapshotAndWorkingCopyRejectChangedBytes) {
    QFile wad(req.project.wads.first());
    ASSERT_TRUE(wad.open(QIODevice::ReadWrite));
    const auto size = qEnvironmentVariableIsSet("GAMS_STRESS_WAD") ? 64 * 1024 * 1024 : 128 * 1024;
    ASSERT_TRUE(wad.resize(size));
    wad.close();
    QTemporaryDir workspace(root.filePath("copy-XXXXXX"));
    QDir dir(workspace.path());
    QList<Error> problems;
    QElapsedTimer timer;
    timer.start();
    const auto frozen = freezeInputs(req.project, {}, dir, {}, problems);
    const auto capture = timer.nsecsElapsed();
    ASSERT_TRUE(frozen);
    ASSERT_TRUE(problems.isEmpty());
    const auto& snapshot = frozen.value().snapshot;
    ASSERT_TRUE(materializeSnapshot(snapshot, dir));
    qInfo("wad_%d_capture_us=%lld stage_us=%lld", size, qlonglong(capture/1000),
          qlonglong((timer.nsecsElapsed()-capture)/1000));
    EXPECT_EQ(hashFile(wad.fileName()).value(), hashFile(dir.filePath("brick.wad")).value());
    QFile changed(dir.filePath("snapshot/brick.wad"));
    ASSERT_TRUE(changed.open(QIODevice::ReadWrite));
    ASSERT_TRUE(changed.seek(size - 1));
    ASSERT_EQ(changed.write("x"), 1);
    changed.close();
    EXPECT_FALSE(verifySnapshot(dir, snapshot.id));
}
TEST_F(SnapshotBuild, BuildingRevisionDoesNotFollowFurtherDraftEdits) {
    advance("checkpoint_a");
    req.draft = BuildMapRevision::capture(*draft);
    const auto bytes = draft->document().originalBytes();
    bool changed = false;
    auto a = run([&](const QString& line) {
        if (!changed && line.startsWith("CSG ")) {
            changed = true;
            advance("checkpoint_b");
        }
    });
    ASSERT_EQ(a.status, "succeeded") << QJsonDocument(a.report.json()).toJson().toStdString()
                                     << contents(a.directory + "/build.log").toStdString();
    ASSERT_TRUE(changed);
    auto ma = manifest(a);
    EXPECT_EQ(ma["map_revision"].toObject()["revision"], "1");
    EXPECT_EQ(ma["map_revision"].toObject()["parent_revision"], "0");
    EXPECT_EQ(ma["map_revision"].toObject()["reason"], "edit_fields");
    EXPECT_EQ(contents(a.directory + "/snapshot/level.map"), bytes);
    EXPECT_NE(contents(a.directory + "/level.map"), bytes);
    EXPECT_EQ(hashFile(a.directory + "/level.map").value(), ma["staged_map_sha256"].toString());
    req.draft = BuildMapRevision::capture(*draft);
    auto b = run();
    ASSERT_EQ(b.status, "succeeded");
    auto mb = manifest(b);
    EXPECT_NE(ma["build_id"], mb["build_id"]);
    EXPECT_NE(ma["snapshot_id"], mb["snapshot_id"]);
    EXPECT_EQ(mb["map_revision"].toObject()["revision"], "2");
    EXPECT_EQ(mb["map_revision"].toObject()["document_id"], ma["map_revision"].toObject()["document_id"]);
    EXPECT_EQ(contents(b.directory + "/snapshot/level.map"), draft->document().originalBytes());
    EXPECT_EQ(contents(a.directory + "/snapshot/level.map"), bytes);
    EXPECT_EQ(contents(req.project.map), original);
    for (const auto& m : {ma, mb}) {
        EXPECT_EQ(m["stages"].toArray().size(), 4);
        EXPECT_EQ(m["stages"].toArray().first().toObject()["program_sha256"].toString().size(), 64);
        EXPECT_EQ(m["artifacts"].toObject()["level.bsp"].toString().size(), 64);
    }
    RecordProperty("first_snapshot", ma["snapshot_id"].toString().toStdString());
    RecordProperty("second_snapshot", mb["snapshot_id"].toString().toStdString());
    const auto evidence = qEnvironmentVariable("GAMS_P24_EVIDENCE");
    if (!evidence.isEmpty()) {
        for (const auto& result : {a, b}) {
            const auto path =
                QDir(evidence).filePath(manifest(result)["map_revision"].toObject()["revision"].toString());
            ASSERT_TRUE(QDir().mkpath(path + "/snapshot"));
            for (const auto name :
                 {"manifest.json", "snapshot/snapshot.json", "snapshot/level.map", "snapshot/brick.wad",
                  "snapshot/input.rad", "build.log", "qa.json", "level.map", "level.bsp"})
                ASSERT_TRUE(QFile::copy(result.directory + "/" + name, path + "/" + name));
        }
    }
}
TEST_F(SnapshotBuild, DiskDraftAndReplayKeepTheirOwnMapAndWadOffsets) {
    const auto room = contents(QStringLiteral(GAMS_FIXTURE_DIR "/room/room.map"));
    const auto begin = room.indexOf("{", 1);
    const auto end = room.indexOf('}', begin);
    ASSERT_GT(begin, 0);
    ASSERT_GT(end, begin);
    const bool benchmark = qEnvironmentVariableIsSet("GAMS_SNAPSHOT_BENCH");
    const auto brush = room.mid(begin, end - begin + 1) + "\n";
    const auto disk = QByteArray("\xef\xbb\xbf// synthetic\n{\n\"classname\" \"worldspawn\"\n") +
                      brush.repeated(benchmark ? 12000 : 1) +
                      "/* } */ \"wad\" \"C:\\old\\brick.wad;\"\n}\n";
    const auto edited = QByteArray(disk).replace("// synthetic", "// longer draft header");
    ASSERT_TRUE(writeFile(req.project.map, disk));
    const auto parsed = MapDocument::parse(edited);
    ASSERT_TRUE(parsed);
    ASSERT_EQ(parsed.value().region(), MapRegion::Known);
    draft.emplace(parsed.value(), req.project.map);
    req.single = Stage::CSG;
    for (int i = 0; i < (benchmark ? 10 : 1); ++i) {
        req.snapshotBuild.clear();
        req.draft.reset();
        QString archive;
        for (const auto mode : {"disk", "draft", "replay"}) {
            if (QByteArrayView(mode) == "draft") req.draft = BuildMapRevision::capture(*draft);
            if (QByteArrayView(mode) == "replay") {
                req.draft.reset();
                req.snapshotBuild = archive;
            }
            QElapsedTimer timer;
            timer.start();
            const auto result = run();
            const auto elapsed = timer.nsecsElapsed();
            ASSERT_EQ(result.status, "succeeded") << contents(result.directory + "/build.log").toStdString();
            if (req.draft) archive = result.directory;
            const auto& expected = QByteArrayView(mode) == "disk" ? disk : edited;
            EXPECT_EQ(contents(result.directory + "/snapshot/level.map"), expected);
            EXPECT_EQ(contents(result.directory + "/level.map"),
                      QByteArray(expected).replace("C:\\old\\brick.wad;", "brick.wad"));
            if (benchmark)
                RecordProperty(QString("%1_%2_ns").arg(mode).arg(i).toStdString(), std::to_string(elapsed));
        }
    }
    EXPECT_EQ(contents(req.project.map), disk);
    EXPECT_EQ(draft->document().originalBytes(), edited);
}

TEST_F(SnapshotBuild, ResourcesAndOptionsHaveSeparateIdentitiesAndVerifiedReplay) {
    req.draft = BuildMapRevision::capture(*draft);
    auto first = run();
    ASSERT_EQ(first.status, "succeeded");
    ASSERT_TRUE(writeFile(req.project.wads.first(), contents(QStringLiteral(GAMS_FIXTURE_DIR "/wad/sdk_tile.wad"))));
    auto second = run();
    ASSERT_EQ(second.status, "succeeded");
    EXPECT_NE(manifest(first)["snapshot_id"], manifest(second)["snapshot_id"]);
    EXPECT_EQ(manifest(first)["map_revision"], manifest(second)["map_revision"]);
    req.options.fullVis = true;
    auto third = run();
    ASSERT_EQ(third.status, "succeeded");
    EXPECT_EQ(manifest(second)["snapshot_id"], manifest(third)["snapshot_id"]);
    EXPECT_NE(manifest(second)["options"], manifest(third)["options"]);
    EXPECT_NE(manifest(second)["stages"].toArray()[2].toObject()["argv"],
              manifest(third)["stages"].toArray()[2].toObject()["argv"]);
    ASSERT_TRUE(QFile::remove(req.project.map));
    ASSERT_TRUE(QFile::remove(req.project.rad));
    ASSERT_TRUE(QFile::remove(req.project.wads.first()));
    req.draft.reset();
    req.project.rad.clear();
    req.snapshotBuild = first.directory;
    auto replay = run();
    ASSERT_EQ(replay.status, "succeeded") << contents(replay.directory + "/build.log").toStdString();
    auto m = manifest(replay);
    EXPECT_EQ(m["snapshot_id"], manifest(first)["snapshot_id"]);
    EXPECT_EQ(m["replayed_build_id"], manifest(first)["build_id"]);
    EXPECT_EQ(contents(replay.directory + "/brick.wad"), contents(QStringLiteral(GAMS_FIXTURE_DIR "/room/grid.wad")));
    EXPECT_TRUE(m["stages"].toArray().last().toObject()["argv"].toArray().contains("-lights"));
    ASSERT_TRUE(writeFile(first.directory + "/snapshot/input.rad", "other"));
    auto corrupt = run();
    EXPECT_EQ(corrupt.status, "failed");
    EXPECT_TRUE(manifest(corrupt)["stages"].toArray().isEmpty());
    EXPECT_FALSE(QFileInfo::exists(corrupt.directory + "/level.map"));
}
TEST_F(SnapshotBuild, RelightUsesCurrentSidecarWithConfiguredFileTakingPrecedence) {
    const auto sidecar = root.filePath("base.rad");
    ASSERT_TRUE(writeFile(sidecar, "GRID 240 100 50 600\n"));
    req.includeVis = req.includeRad = false;
    const auto seed = run();
    ASSERT_EQ(seed.status, "succeeded");
    EXPECT_EQ(contents(seed.directory + "/snapshot/input.rad"), contents(req.project.rad));
    req.project.rad.clear();
    req.single = Stage::RAD;
    req.seedDirectory = seed.directory;
    const auto relit = run();
    ASSERT_EQ(relit.status, "succeeded") << contents(relit.directory + "/build.log").toStdString();
    EXPECT_EQ(contents(relit.directory + "/snapshot/input.rad"), contents(sidecar));
    EXPECT_EQ(contents(seed.directory + "/snapshot/input.rad"), "light");
    const auto args = manifest(relit)["stages"].toArray().last().toObject()["argv"].toArray();
    EXPECT_TRUE(args.contains("-lights") && args.contains("input.rad"));
    ASSERT_TRUE(writeFile(req.project.map, original + "// other map revision\n"));
    EXPECT_EQ(run().status, "failed");
}
TEST_F(SnapshotBuild, FrozenBounceCountOverridesProfileOnlyForRadAndReplays) {
    req.stageArguments[Stage::RAD] = "-verbose -BOUNCE 3 -bounce 2";
    ASSERT_TRUE(writeFile(req.project.rad, "// GAMS_RAD_BOUNCES 0\r\nGRID 100\r\n"));
    const auto first = run();
    ASSERT_EQ(first.status, "succeeded") << contents(first.directory + "/build.log").toStdString();
    const auto record = manifest(first);
    const auto stages = record["stages"].toArray();
    ASSERT_EQ(stages.size(), 4);
    for (int i = 0; i < 3; ++i)
        EXPECT_FALSE(stages[i].toObject()["argv"].toArray().contains("-bounce"));
    const auto args = stages.last().toObject()["argv"].toVariant().toStringList();
    EXPECT_EQ(args.filter("-bounce", Qt::CaseInsensitive).size(), 1);
    EXPECT_TRUE(args.contains("-verbose"));
    EXPECT_EQ(args.value(args.indexOf("-bounce") + 1), "0");
    ASSERT_TRUE(writeFile(req.project.rad, "// GAMS_RAD_BOUNCES 4\nGRID 100\n"));
    req.snapshotBuild = first.directory;
    req.expectedSnapshotId = record["snapshot_id"].toString();
    req.expectedStages = stages;
    const auto replay = run();
    ASSERT_EQ(replay.status, "succeeded") << contents(replay.directory + "/build.log").toStdString();
    EXPECT_EQ(manifest(replay)["stages"].toArray().last().toObject()["argv"], stages.last().toObject()["argv"]);
}
TEST_F(SnapshotBuild, ExactReplayRejectsInputOrCommandDriftBeforeRunningStages) {
    req.stageArguments[Stage::RAD] = "-fast";
    const auto original = run();
    ASSERT_EQ(original.status, "succeeded");
    const auto record = manifest(original);
    EXPECT_EQ(record["stages"].toArray().last().toObject()["extra_arguments"].toArray(), QJsonArray{"-fast"});
    req.snapshotBuild = original.directory;
    req.expectedSnapshotId = "another snapshot";
    req.expectedStages = record["stages"].toArray();
    const auto wrongInputs = run();
    EXPECT_EQ(wrongInputs.status, "failed");
    EXPECT_TRUE(contents(wrongInputs.directory + "/build.log").contains("build.snapshot"));
    EXPECT_FALSE(QFileInfo::exists(wrongInputs.directory + "/CSG.stdout.log"));

    req.expectedSnapshotId = record["snapshot_id"].toString();
    req.stageArguments[Stage::RAD] = "-verbose";
    const auto wrongCommand = run();
    EXPECT_EQ(wrongCommand.status, "failed");
    EXPECT_TRUE(contents(wrongCommand.directory + "/build.log").contains("build.replay_command"));
    EXPECT_FALSE(QFileInfo::exists(wrongCommand.directory + "/CSG.stdout.log"));
}
TEST_F(SnapshotBuild, RuntimeAssetsAffectIdentityEvenForCsgWithoutPackaging) {
    const auto sound = root.filePath("sound/test.wav");
    ASSERT_TRUE(QDir().mkpath(QFileInfo(sound).absolutePath()));
    ASSERT_TRUE(writeFile(req.project.map, original + "{\n\"classname\" \"ambient_generic\"\n\"message\" \"test.wav\"\n}\n"));
    req.single = Stage::CSG;
    ASSERT_FALSE(req.embedTextures);
    ASSERT_TRUE(writeFile(sound, fixture::pcmWave(1)));
    const auto first = run();
    ASSERT_EQ(first.status, "succeeded");
    ASSERT_TRUE(writeFile(sound, fixture::pcmWave(2)));
    const auto second = run();
    ASSERT_EQ(second.status, "succeeded");
    EXPECT_EQ(manifest(first)["inputs"], manifest(second)["inputs"]);
    EXPECT_NE(manifest(first)["snapshot_id"], manifest(second)["snapshot_id"]);
    EXPECT_EQ(contents(first.directory + "/snapshot/resources/sound/test.wav"), fixture::pcmWave(1));
    EXPECT_EQ(contents(second.directory + "/snapshot/resources/sound/test.wav"), fixture::pcmWave(2));
    EXPECT_FALSE(QFileInfo::exists(second.directory + "/package"));
}
TEST_F(SnapshotBuild, ResumedStagesKeepKnownSoundsAfterRemovingTheFgd) {
    const auto wav = root.filePath("sound/alarm.wav");
    ASSERT_TRUE(QDir().mkpath(root.filePath("sound")));
    ASSERT_TRUE(writeFile(wav, fixture::pcmWave(1)));
    ASSERT_TRUE(writeFile(root.filePath("sound/unused.wav"), fixture::pcmWave(3)));
    ASSERT_TRUE(writeFile(req.project.map, original +
        "{\n\"classname\" \"alarm\"\n\"cue\" \"*alarm.wav\"\n\"targetname\" \"unused.wav\"\n}\n"));
    // A full build without the FGD models an existing snapshot that never identified the cue.
    const auto incomplete = run();
    ASSERT_EQ(incomplete.status, "succeeded");
    const auto fgd = FgdCatalog::parse("@PointClass = alarm [ cue(sound) : \"Alarm\" ]");
    ASSERT_TRUE(fgd);
    req.fgd = fgd.value();
    req.includeVis = req.includeRad = false;
    const auto bsp = run();
    ASSERT_EQ(bsp.status, "succeeded");
    req.fgd = {};
    req.single = Stage::VIS;
    req.seedDirectory = bsp.directory;
    req.embedTextures = true;

    // A live resume follows the current search roots and still checks the required WAV.
    ASSERT_TRUE(QFile::remove(wav));
    const auto missing = run();
    EXPECT_EQ(missing.status, "failed");
    EXPECT_TRUE(contents(missing.directory + "/build.log").contains("sound/alarm.wav"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/VIS.stdout.log"));
    ASSERT_TRUE(writeFile(wav, "invalid wave"));
    const auto invalid = run();
    EXPECT_EQ(invalid.status, "failed");
    EXPECT_TRUE(contents(invalid.directory + "/qa.json").contains("asset.invalid"));
    EXPECT_FALSE(QFileInfo::exists(invalid.directory + "/package"));

    const auto updated = fixture::pcmWave(2);
    ASSERT_TRUE(writeFile(wav, updated));
    const auto vis = run();
    ASSERT_EQ(vis.status, "succeeded") << contents(vis.directory + "/build.log").toStdString();
    req.single = Stage::RAD;
    req.seedDirectory = vis.directory;
    const auto rad = run();
    ASSERT_EQ(rad.status, "succeeded") << contents(rad.directory + "/build.log").toStdString();
    ASSERT_TRUE(QFile::remove(wav));
    req.snapshotBuild = rad.directory;
    req.expectedSnapshotId = manifest(rad)["snapshot_id"].toString();
    req.expectedStages = manifest(rad)["stages"].toArray();
    const auto replay = run();
    ASSERT_EQ(replay.status, "succeeded") << contents(replay.directory + "/build.log").toStdString();
    for (const auto& job : {vis, rad, replay}) {
        EXPECT_EQ(contents(job.directory + "/snapshot/resources/sound/alarm.wav"), updated);
        EXPECT_EQ(contents(job.directory + "/package/sound/alarm.wav"), updated);
        EXPECT_FALSE(QFileInfo::exists(job.directory + "/package/sound/unused.wav"));
    }

    req.snapshotBuild = incomplete.directory;
    req.expectedSnapshotId = manifest(incomplete)["snapshot_id"].toString();
    req.expectedStages = {};
    const auto archivedMissing = run();
    EXPECT_EQ(archivedMissing.status, "failed");
    EXPECT_TRUE(contents(archivedMissing.directory + "/build.log").contains("sound/alarm.wav"));
    EXPECT_FALSE(QFileInfo::exists(archivedMissing.directory + "/RAD.stdout.log"));
}
TEST_F(SnapshotBuild, ResumeRediscoversModelCompanionsFromCurrentPrimaryWithoutFgd) {
    const QDir fixtures(QStringLiteral(GAMS_FIXTURE_DIR));
    const auto embedded = contents(fixtures.filePath("mdl/workshop_fan.mdl"));
    const QString model = "models/props/fan.mdl", sprite = "sprites/glow.spr";
    auto files = fixture::fanModelFiles(embedded);
    files[sprite] = contents(fixtures.filePath("spr/beacon.spr"));
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        ASSERT_TRUE(QDir().mkpath(QFileInfo(root.filePath(it.key())).absolutePath()));
        ASSERT_TRUE(writeFile(root.filePath(it.key()), it.value()));
    }
    ASSERT_TRUE(writeFile(req.project.map, original + R"(
{
"classname" "display"
"visual" "models/props/fan.mdl"
"glow" "sprites/glow.spr"
"targetname" "models/props/fan01.mdl"
}
)"));
    const auto fgd = FgdCatalog::parse(R"(@PointClass = display [
visual(studio) : "Fan"
glow(sprite) : "Glow"
])");
    ASSERT_TRUE(fgd);
    req.fgd = fgd.value();
    req.includeVis = req.includeRad = false;
    const auto bsp = run();
    ASSERT_EQ(bsp.status, "succeeded") << contents(bsp.directory + "/build.log").toStdString();
    req.seedDirectory = bsp.directory;
    req.single = Stage::VIS;
    req.fgd = {};
    req.embedTextures = true;

    // An older format-2 seed has the same bytes but no explicit companion markers.
    const auto path = bsp.directory + "/snapshot/snapshot.json";
    auto legacy = QJsonDocument::fromJson(contents(path)).object();
    QJsonArray reversed;
    for (const auto value : legacy["resources"].toArray()) {
        auto item = value.toObject();
        const auto name = item["game_path"].toString();
        if (name.endsWith(".mdl")) {
            ASSERT_TRUE(item["model_companion"].isBool());
            EXPECT_EQ(item["model_companion"].toBool(), name != model);
        }
        item.remove("model_companion");
        reversed.prepend(item);
    }
    legacy["resources"] = reversed;
    legacy.remove("snapshot_id");
    const auto id = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(legacy).toJson(QJsonDocument::Compact),
                                                                 QCryptographicHash::Sha256).toHex());
    legacy["snapshot_id"] = id;
    auto record = manifest(bsp);
    record["snapshot_id"] = id;
    ASSERT_TRUE(writeFile(path, QJsonDocument(legacy).toJson()));
    ASSERT_TRUE(writeFile(bsp.directory + "/manifest.json", QJsonDocument(record).toJson()));
    const auto vis = run();
    ASSERT_EQ(vis.status, "succeeded") << contents(vis.directory + "/build.log").toStdString();
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        EXPECT_EQ(contents(vis.directory + "/package/" + it.key()), it.value());

    req.seedDirectory = vis.directory;
    req.single = Stage::RAD;
    ASSERT_TRUE(QFile::remove(root.filePath("models/props/fan01.mdl")));
    ASSERT_TRUE(writeFile(root.filePath(sprite), "bad sprite"));
    const auto missing = run();
    EXPECT_EQ(missing.status, "failed");
    EXPECT_TRUE(contents(missing.directory + "/qa.json").contains("fan01.mdl"));
    EXPECT_TRUE(contents(missing.directory + "/qa.json").contains("glow.spr"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/RAD.stdout.log"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/package"));

    ASSERT_TRUE(writeFile(root.filePath(sprite), files.value(sprite)));
    ASSERT_TRUE(writeFile(root.filePath(model), embedded));
    const auto changed = run();
    ASSERT_EQ(changed.status, "succeeded") << contents(changed.directory + "/build.log").toStdString();
    EXPECT_EQ(contents(changed.directory + "/package/" + model), embedded);
    EXPECT_EQ(contents(changed.directory + "/package/" + sprite), files.value(sprite));
    EXPECT_FALSE(QFileInfo::exists(changed.directory + "/package/models/props/fanT.mdl"));
    EXPECT_FALSE(QFileInfo::exists(changed.directory + "/package/models/props/fan01.mdl"));
}
TEST_F(SnapshotBuild, LegacyExactReplayUpgradesOnlyVerifiedPackageFiles) {
    ASSERT_TRUE(QDir().mkpath(root.filePath("sound")));
    const auto sound = root.filePath("sound/test.wav");
    ASSERT_TRUE(writeFile(sound, fixture::pcmWave(3)));
    ASSERT_TRUE(writeFile(req.project.map, original + "{\n\"classname\" \"ambient_generic\"\n\"message\" \"test.wav\"\n}\n"));
    req.embedTextures = true;
    const auto first = run();
    ASSERT_EQ(first.status, "succeeded");
    // Model the previous format: only the package has a copy of the sound.
    const auto path = first.directory + "/snapshot/snapshot.json";
    auto old = QJsonDocument::fromJson(contents(path)).object();
    old.remove("resources");
    old.remove("snapshot_id");
    old["schema"] = 1;
    const auto id = QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(old).toJson(QJsonDocument::Compact),
                                                               QCryptographicHash::Sha256).toHex());
    old["snapshot_id"] = id;
    ASSERT_TRUE(writeFile(path, QJsonDocument(old).toJson()));
    auto record = manifest(first);
    record["snapshot_id"] = id;
    ASSERT_TRUE(writeFile(first.directory + "/manifest.json", QJsonDocument(record).toJson()));
    ASSERT_TRUE(QFile::remove(first.directory + "/snapshot/resources/sound/test.wav"));
    ASSERT_TRUE(writeFile(sound, "current sound"));
    req.expectedSnapshotId = id;
    req.snapshotBuild = first.directory;
    const auto replay = run();
    ASSERT_EQ(replay.status, "succeeded") << contents(replay.directory + "/build.log").toStdString();
    EXPECT_NE(manifest(replay)["snapshot_id"], id);
    EXPECT_EQ(manifest(replay)["package_files"], record["package_files"]);
    EXPECT_EQ(contents(replay.directory + "/snapshot/resources/sound/test.wav"), fixture::pcmWave(3));
    auto incomplete = record;
    auto listed = incomplete["package_files"].toObject();
    listed.remove("sound/test.wav");
    incomplete["package_files"] = listed;
    ASSERT_TRUE(writeFile(first.directory + "/manifest.json", QJsonDocument(incomplete).toJson()));
    const auto missing = run();
    EXPECT_EQ(missing.status, "failed");
    EXPECT_TRUE(contents(missing.directory + "/build.log").contains("sound/test.wav"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/CSG.stdout.log"));
    EXPECT_FALSE(QFileInfo::exists(missing.directory + "/package"));
    ASSERT_TRUE(writeFile(first.directory + "/manifest.json", QJsonDocument(record).toJson()));
    ASSERT_TRUE(writeFile(first.directory + "/package/sound/test.wav", "modified sound"));
    const auto corrupt = run();
    EXPECT_EQ(corrupt.status, "failed");
    EXPECT_FALSE(QFileInfo::exists(corrupt.directory + "/CSG.stdout.log"));
    EXPECT_FALSE(QFileInfo::exists(corrupt.directory + "/snapshot"));
    // A legacy archive can faithfully record bytes which were never a valid WAV.
    auto package = record["package_files"].toObject();
    package["sound/test.wav"] = hashFile(first.directory + "/package/sound/test.wav").value();
    record["package_files"] = package;
    ASSERT_TRUE(writeFile(first.directory + "/manifest.json", QJsonDocument(record).toJson()));
    const auto invalid = run();
    EXPECT_EQ(invalid.status, "failed");
    EXPECT_TRUE(contents(invalid.directory + "/build.log").contains("asset.wav"));
    EXPECT_FALSE(QFileInfo::exists(invalid.directory + "/CSG.stdout.log"));
}
TEST_F(SnapshotBuild, HistoryCannotUseAnUnarchivedHullEvenWhenLiveFileExists) {
    const auto first = run();
    ASSERT_EQ(first.status, "succeeded");
    ASSERT_TRUE(writeFile(root.filePath("old.hull"), "32 32 72\n64 64 64\n32 32 36\n"));
    // Older histories recorded the external argument without saving its file.
    req.stageArguments[Stage::CSG] = "-hullfile old.hull";
    req.snapshotBuild = first.directory;
    req.expectedSnapshotId = manifest(first)["snapshot_id"].toString();
    const auto result = run();
    EXPECT_EQ(result.status, "failed");
    EXPECT_TRUE(contents(result.directory + "/build.log").contains("old.hull"));
    EXPECT_FALSE(QFileInfo::exists(result.directory + "/CSG.stdout.log"));
}
TEST_F(SnapshotBuild, SeedMustMatchSnapshotAndPrerequisiteSettings) {
    req.draft = BuildMapRevision::capture(*draft);
    req.single = Stage::CSG;
    auto seed = run();
    ASSERT_EQ(seed.status, "succeeded");
    req.seedDirectory = seed.directory;
    req.single = Stage::BSP;
    req.options.threads = 2;
    EXPECT_EQ(run().status, "failed");
    req.options.threads = 0;
    auto valid = run();
    ASSERT_EQ(valid.status, "succeeded");
    EXPECT_EQ(manifest(valid)["prerequisites"].toArray().size(), 1);
    advance("changed");
    req.draft = BuildMapRevision::capture(*draft);
    EXPECT_EQ(run().status, "failed");
}
TEST_F(SnapshotBuild, ResourceFailureLeavesNoPartialSnapshotOrCompilerOutput) {
    req.draft = BuildMapRevision::capture(*draft);
    ASSERT_TRUE(QFile::remove(req.project.rad));
    auto bad = run();
    ASSERT_EQ(bad.status, "failed");
    EXPECT_EQ(manifest(bad)["map_revision"], req.draft->identity());
    EXPECT_FALSE(QFileInfo::exists(bad.directory + "/snapshot"));
    EXPECT_FALSE(QFileInfo::exists(bad.directory + "/level.bsp"));
    EXPECT_TRUE(QDir(bad.directory).entryList({".capture-*"}, QDir::Dirs | QDir::Hidden).isEmpty());
    EXPECT_TRUE(manifest(bad)["stages"].toArray().isEmpty());
}
TEST_F(SnapshotBuild, InvalidDraftProjectBindingAndLegacySeed) {
    const auto path = root.filePath("another.map");
    ASSERT_TRUE(writeFile(path, original));
    MapDraft other(MapDocument::read(path).value(), path);
    req.draft = BuildMapRevision::capture(other);
    EXPECT_EQ(run().status, "failed");
    req.draft.reset();
    req.single = Stage::CSG;
    auto old = run();
    ASSERT_EQ(old.status, "succeeded");
    auto m = manifest(old);
    m.remove("snapshot_id");
    m.remove("map_revision");
    m.remove("input_kind");
    ASSERT_TRUE(writeFile(old.directory + "/manifest.json", QJsonDocument(m).toJson()));
    req.single = Stage::BSP;
    req.seedDirectory = old.directory;
    auto bsp = run();
    ASSERT_EQ(bsp.status, "succeeded");
    req.seedDirectory = bsp.directory;
    req.single = Stage::VIS;
    auto vis = run();
    ASSERT_EQ(vis.status, "succeeded");
    EXPECT_TRUE(manifest(vis)["legacy_prerequisites"].toBool());
}

TEST_F(SnapshotBuild, FailedAndCancelledDraftJobsRetainFrozenInputs) {
    for (const bool cancel : {false, true}) {
        advance(cancel ? "// wait-csg" : "// fail-csg");
        req.draft = BuildMapRevision::capture(*draft);
        MockAdapter adapter;
        auto result = build(req, adapter, [&](const QString& line) {
            if (cancel && line.contains("Starting csg"))
                adapter.cancel();
        });
        ASSERT_EQ(result.status, cancel ? "cancelled" : "failed");
        const auto m = manifest(result);
        EXPECT_EQ(m["map_revision"], req.draft->identity());
        EXPECT_TRUE(verifySnapshot(QDir(result.directory), m["snapshot_id"].toString()));
        EXPECT_FALSE(m["artifacts"].toObject().contains("level.bsp"));
        EXPECT_EQ(contents(req.project.map), original);
    }
}
