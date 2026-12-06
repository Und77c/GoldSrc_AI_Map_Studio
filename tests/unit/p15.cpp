#include "core/bsp_core/bsp.h"
#include "core/bsp_core/scene.h"
#include "services/compiler/adapter.h"
#include "services/qa/qa.h"
#include "tests/fixtures/synthetic.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <algorithm>
#include <gtest/gtest.h>
using namespace gams;
namespace {
QByteArray replaceEntities(QByteArray text) {
    auto b = fixture::bsp();
    text.append('\0');
    fixture::put(b, 4, int(b.size()));
    fixture::put(b, 8, int(text.size()));
    return b + text;
}
} // namespace
TEST(P15, VersionAndStageIdentity) {
    for (int i = 0; i < 4; ++i) {
        const auto stage = Stage(i);
        auto name = QString("hl") + stageNames[i].toLower();
        ZHLTAdapter z;
        VHLTAdapter v;
        SDHLTAdapter sd;
        for (auto suffix : {" 3.4 SSE 2 V2.0 (Oct 31 2009)", " v2.5.3 rel Custom Build 1.7 (Dec 9 2002)"})
            EXPECT_TRUE(z.getVersion(stage, name + suffix));
        EXPECT_FALSE(z.getVersion(stage, name + " v3.4 VL34"));
        EXPECT_TRUE(v.getVersion(stage, name + " v3.4 VL34"));
        EXPECT_TRUE(sd.getVersion(stage, "sd" + name + " v1.2.0 64-bit"));
        EXPECT_FALSE(sd.getVersion(Stage((i + 1) % 4), "sd" + name + " v1.2.0"));
    }
    ValveSDKAdapter sdk;
    UnifiedHLToolsAdapter unified;
    EXPECT_TRUE(sdk.getVersion(Stage::VIS, "vis.exe v1.3 (Dec 30 1998)"));
    EXPECT_FALSE(unified.getVersion(Stage::VIS, "vis.exe v1.3"));
}
TEST(P15, UnifiedCliStagePrefixesAndVersion) {
    QTemporaryDir bin, work;
    MockAdapter mock;
    UnifiedHLToolsAdapter cli;
    ASSERT_TRUE(QFile::copy(QDir(MOCK_DIR).filePath(mock.candidates(Stage::CSG)[0]),
                            bin.filePath(cli.candidates(Stage::CSG)[0])));
    for (int i = 0; i < 4; ++i) {
        auto p = cli.detect(Stage(i), bin.path(), work.path());
        ASSERT_TRUE(p) << (p ? "" : p.error().message.toStdString());
        auto cmd = cli.buildCommand(p.value(), {1, true, true}, true);
        ASSERT_TRUE(cmd);
        EXPECT_EQ(cmd.value().args.first(), stageNames[i].toLower());
        EXPECT_EQ(cmd.value().args.last(), i == 0 ? "level.map" : "level");
        EXPECT_TRUE(cli.verifyInvocation(Stage(i), cmd.value(), work.path()));
    }
}
TEST(P15, ValveVis13RejectsAdvertisedLevelAndPreservesDefaultCommand) {
    QTemporaryDir bin, work;
    MockAdapter mock;
    ValveSDKAdapter sdk;
    ASSERT_TRUE(QFile::copy(QDir(MOCK_DIR).filePath(mock.candidates(Stage::VIS)[0]),
                            bin.filePath(sdk.candidates(Stage::VIS)[0])));
    QStringList locations{bin.path()};
    if (!qEnvironmentVariable("GAMS_TEST_HLTOOLS_DIR").isEmpty())
        locations << qEnvironmentVariable("GAMS_TEST_HLTOOLS_DIR");
    for (const auto& dir : locations) {
        auto p = sdk.detect(Stage::VIS, dir, work.path());
        ASSERT_TRUE(p);
        EXPECT_TRUE(p.value().rejected.contains("-level"));
        EXPECT_FALSE(p.value().flags.contains("-level"));
        EXPECT_FALSE(sdk.buildCommand(p.value(), {1, true, false}, false));
        auto cmd = sdk.buildCommand(p.value(), {1, false, false}, false);
        ASSERT_TRUE(cmd);
        EXPECT_EQ(cmd.value().args, QStringList({"-threads", "1", "level"}));
    }
}
TEST(P15, RejectActualThreadValueBeforeBuild) {
    QTemporaryDir dir;
    MockAdapter a;
    auto p = a.detect(Stage::VIS, MOCK_DIR, dir.path());
    ASSERT_TRUE(p);
    ASSERT_TRUE(writeFile(dir.filePath("reject-two"), ""));
    auto c = a.buildCommand(p.value(), {2, true, false}, false);
    ASSERT_TRUE(c);
    EXPECT_FALSE(a.verifyInvocation(Stage::VIS, c.value(), dir.path()));
}
TEST(P15, InlineModelAndForwardEntityReferences) {
    auto invalid = inspectBsp(replaceEntities("{\"model\" \"*4\"}"));
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code, "bsp.entity_model");
    auto valid = inspectBsp(replaceEntities("{\"classname\" \"worldspawn\"}{\"target\" "
                                            "\"door\"}{\"targetname\" \"door\" \"killtarget\" \"gone\"}"));
    ASSERT_TRUE(valid);
    ASSERT_EQ(valid.value().unresolvedTargets.size(), 1);
    auto report = evaluate(valid);
    EXPECT_FALSE(report.failed());
    EXPECT_EQ(valid.value().unresolvedTargets[0].entity, 2);
    EXPECT_EQ(valid.value().unresolvedTargets[0].name, "gone");
}
TEST(P15, ClipnodeCycleAndLegalSharedLeaf) {
    auto b = fixture::bsp();
    const auto offset = fixture::offset(b, 9);
    fixture::put(b, offset + 4, qint16(0));
    auto bad = inspectBsp(b);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, "bsp.clipnode_cycle");
    fixture::put(b, offset + 4, qint16(-2));
    EXPECT_TRUE(inspectBsp(b));
}
TEST(P15, RejectLightSpanStyleGapsAndNonfiniteProjection) {
    auto base = fixture::bsp();
    const auto face = fixture::offset(base, 7);
    auto b = base;
    fixture::put(b, face + 16, 3);
    auto bad = inspectBsp(b);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, "bsp.light_span");
    b = base;
    b[face + 14] = 1;
    bad = inspectBsp(b);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, "bsp.light_styles");
    b = base;
    fixture::put(b, fixture::offset(b, 3), 0x7fc00000u);
    bad = inspectBsp(b);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, "bsp.light_extent");
    b = base;
    b[face + 13] = 1;
    bad = inspectBsp(b);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().code, "bsp.light_span");
}
TEST(Bsp, GeometryOnlyPlaceholdersHaveNoVisibilityOrLightSamples) {
    auto b = fixture::bsp();
    fixture::put(b, 8 + 8 * 4, 0);
    fixture::put(b, 8 + 8 * 8, 0);
    const auto leaf = fixture::offset(b, 10), face = fixture::offset(b, 7);
    fixture::put(b, leaf + 4, 0);
    fixture::put(b, face + 12, 0);
    const auto parsed = inspectBsp(b);
    ASSERT_TRUE(parsed);
    EXPECT_EQ(parsed.value().litFaces, 0);
    auto scene = importScene(b);
    ASSERT_TRUE(scene);
    EXPECT_TRUE(scene.value()["atlases"].toArray().isEmpty());
    ASSERT_EQ(scene.value()["face_styles"].toArray().size(), 1);
    EXPECT_TRUE(scene.value()["face_styles"].toArray().first().toArray().isEmpty());
    fixture::put(b, leaf + 4, 1);
    EXPECT_FALSE(inspectBsp(b));
    fixture::put(b, leaf + 4, 0);
    fixture::put(b, face + 16, 1);
    EXPECT_FALSE(inspectBsp(b));
    fixture::put(b, face + 16, 0);
    b[face + 12] = 1;
    EXPECT_FALSE(inspectBsp(b));
}
TEST(P15, EmptyLightSpanValidatesCursorWithoutReadingSamples) {
    auto b = fixture::bsp();
    const auto face = fixture::offset(b, 7);
    b.replace(face + 12, 4, QByteArray::fromHex("ffffffff"));
    for (int offset : {0, 6, 12}) {
        fixture::put(b, face + 16, offset);
        const auto parsed = inspectBsp(b);
        ASSERT_TRUE(parsed);
        EXPECT_EQ(parsed.value().facesWithEmptyLightSpan, 1);
        EXPECT_EQ(parsed.value().litFaces, 0);
        EXPECT_EQ(parsed.value().faceLightSamples, 0);
    }
    fixture::put(b, face + 16, 13);
    EXPECT_FALSE(inspectBsp(b));
    fixture::put(b, face + 16, 12);
    b[face + 12] = 0;
    EXPECT_FALSE(inspectBsp(b)); // An active style at EOF still requires RGB samples.
}
TEST(P15, FaceTexinfoAndCrossLumpAddress) {
    auto b = fixture::bsp();
    auto f = fixture::offset(b, 7);
    fixture::put(b, f + 10, qint16(-1));
    auto r = inspectBsp(b);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, "bsp.reference");
    b = fixture::bsp();
    fixture::put(b, 8 + 8 * 8, INT32_MAX);
    r = inspectBsp(b);
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, "bsp.bounds");
    b = fixture::bsp();
    fixture::put(b, fixture::offset(b, 2) + 4, -1);
    r = inspectBsp(b);
    ASSERT_TRUE(r);
    EXPECT_EQ(r.value().missingTextureFaces, 1);
    const auto report = evaluate(r);
    EXPECT_FALSE(report.failed());
    EXPECT_TRUE(std::any_of(report.items.cbegin(), report.items.cend(),
                            [](const auto& item) { return item.rule_id == "bsp.face_texture"; }));
}
TEST(P15, RealSdkBspTextureAndLightingStatistics) {
    auto read = readBsp(QStringLiteral(GAMS_FIXTURE_DIR) + "/compiled/room.bsp");
    ASSERT_TRUE(read);
    auto r = evaluate(read);
    ASSERT_FALSE(r.failed());
    auto t = r.stats["texture_summary"].toObject();
    EXPECT_EQ(t["external"].toInt(), 1);
    EXPECT_EQ(t["dimensions"].toObject()["16x16"].toInt(), 1);
    EXPECT_GT(r.stats["lightmap_summary"].toObject()["lit_faces"].toInt(), 0);
    EXPECT_GT(read.value().faceLuxels, 0);
    EXPECT_GT(read.value().largestLightmapAxis, 0);
    EXPECT_FALSE(r.stats["texture_risk_estimate"].toObject()["runtime_measured"].toBool(true));
}
