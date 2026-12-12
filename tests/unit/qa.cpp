#include "services/qa/qa.h"
#include "tests/fixtures/preview.h"
#include "tests/fixtures/leaf_ranking.h"
#include "tests/fixtures/light_styles.h"
#include "tests/fixtures/face_geometry.h"
#include "tests/fixtures/t_junction.h"
#include <cmath>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <gtest/gtest.h>
using namespace gams;
TEST(Qa, TJunctionIsOneWorldFaceAndOneCoordinateUntilTheLongEdgeIsSplit) {
    for (bool split : {false, true}) {
        const auto parsed = inspectBsp(fixture::tJunctionBsp(split));
        ASSERT_TRUE(parsed);
        ASSERT_TRUE(parsed.value().tJunctionSearchComplete);
        const auto& seams = parsed.value().tJunctions;
        ASSERT_EQ(seams.size(), split ? 0 : 1);
        if (!split) {
            EXPECT_EQ(seams.first().faceIndex, 0);
            EXPECT_EQ(seams.first().point, (std::array<double,3>{32,0,0}));
        }
        const auto report = evaluate(parsed);
        EXPECT_FALSE(report.failed());
        EXPECT_EQ(std::count_if(report.items.cbegin(), report.items.cend(), [](const Finding& f) {
            return f.severity == "WARNING";
        }), split ? 0 : 1);
    }
}

TEST(Qa, TJunctionUsesCoplanarWorldFacesAndTheOriginalBspFaceIndex) {
    auto bytes = fixture::tJunctionBsp(false);
    const int model = fixture::offset(bytes, 14);
    // Prepend a face outside the world range. Its long edge must never be reported.
    auto faces = bytes.mid(fixture::offset(bytes, 7), 60);
    fixture::replaceLump(bytes, 7, faces.first(20) + faces);
    fixture::put(bytes, model + 56, 1);
    auto parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    ASSERT_EQ(parsed.value().tJunctions.size(), 1);
    EXPECT_EQ(parsed.value().tJunctions.first().faceIndex, 1);
    fixture::put(bytes, model + 60, 1);
    parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    EXPECT_TRUE(parsed.value().tJunctions.isEmpty());

    // Hinge the two short faces up about the same seam. Their midpoint still
    // touches the long edge, but the faces now lie on z=y rather than z=0.
    bytes = fixture::tJunctionBsp(false);
    auto planes = bytes.mid(fixture::offset(bytes, 1), 20).repeated(2);
    fixture::put(planes, 24, std::bit_cast<quint32>(-1.f));
    fixture::replaceLump(bytes, 1, planes);
    for (int i : {1, 2}) fixture::put(bytes, fixture::offset(bytes, 7) + 20*i, quint16(1));
    for (int i : {6, 7, 10, 11})
        fixture::put(bytes, fixture::offset(bytes, 3) + 12*i + 8, std::bit_cast<quint32>(16.f));
    parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    EXPECT_TRUE(parsed.value().faceGeometryIssues.isEmpty());
    EXPECT_TRUE(parsed.value().tJunctions.isEmpty());
}

TEST(Qa, TJunctionFindsTheMidpointOnAnObliquePlaneWithReversedPlaneNormal) {
    auto bytes = fixture::tJunctionBsp(false);
    auto storeFloat = [](QByteArray& out, int off, float v) { fixture::put(out, off, std::bit_cast<quint32>(v)); };
    for (int i = 0; i < 12; ++i) {
        const int at = fixture::offset(bytes, 3) + 12*i;
        const float x = std::bit_cast<float>(qFromLittleEndian<quint32>(bytes.constData() + at));
        const float y = std::bit_cast<float>(qFromLittleEndian<quint32>(bytes.constData() + at + 4));
        storeFloat(bytes, at, x+y+64);
        storeFloat(bytes, at+4, x-y+5);
        storeFloat(bytes, at+8, x+3*y-20);
    }
    QByteArray planes(40, 0);
    for (int i : {0, 1}) {
        const float scale = i == 0 ? 1.f : -2.f;
        storeFloat(planes, 20*i, 2*scale);
        storeFloat(planes, 20*i+4, -scale);
        storeFloat(planes, 20*i+8, -scale);
        storeFloat(planes, 20*i+12, 143*scale);
    }
    fixture::replaceLump(bytes, 1, planes);
    fixture::put(bytes, fixture::offset(bytes, 7), quint16(1));
    fixture::put(bytes, fixture::offset(bytes, 7) + 2, qint16(1));
    const auto parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    ASSERT_EQ(parsed.value().tJunctions.size(), 1);
    EXPECT_EQ(parsed.value().tJunctions.first().point, (std::array<double,3>{96,37,12}));
}

TEST(Qa, FaceGeometryReportsOnlyTheCollinearAndOffPlaneFaces) {
    for (bool repaired : {false, true}) {
        const auto parsed = inspectBsp(fixture::faceGeometryBsp(repaired));
        ASSERT_TRUE(parsed);
        const auto& faces = parsed.value().faceGeometryIssues;
        ASSERT_EQ(faces.size(), repaired ? 0 : 2);
        if (!repaired) {
            EXPECT_EQ(faces[0].faceIndex, 1);
            EXPECT_EQ(faces[0].texture, "STRIPE");
            EXPECT_TRUE(faces[0].zeroArea);
            EXPECT_EQ(faces[0].maxPlaneDistance, 0.);
            EXPECT_EQ(faces[1].faceIndex, 2);
            EXPECT_EQ(faces[1].texture, "PANEL");
            EXPECT_FALSE(faces[1].zeroArea);
            EXPECT_EQ(faces[1].maxPlaneDistance, 4.);
        }
        const auto report = evaluate(parsed);
        EXPECT_FALSE(report.failed());
        EXPECT_EQ(std::count_if(report.items.cbegin(), report.items.cend(), [](const Finding& f) {
            return f.severity == "WARNING";
        }), repaired ? 0 : 2);
    }
}

TEST(Qa, FaceGeometryUsesPerpendicularDistanceAndRetainsBothReasons) {
    auto bytes = fixture::faceGeometryBsp(false);
    const int plane = fixture::offset(bytes, 1), vertices = fixture::offset(bytes, 3);
    fixture::put(bytes, plane + 8, std::bit_cast<quint32>(2.f));
    fixture::put(bytes, plane + 12, std::bit_cast<quint32>(20.f)); // 2z = 20
    fixture::put(bytes, fixture::offset(bytes, 7) + 20 + 2, qint16(1)); // Reversed plane side.
    for (int i = 0; i < 9; ++i) {
        const float z = (i >= 3 && i < 6) ? 6.f : std::nextafter(10.f, 11.f);
        fixture::put(bytes, vertices + i * 12 + 8, std::bit_cast<quint32>(z));
    }
    const auto parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    const auto& faces = parsed.value().faceGeometryIssues;
    ASSERT_EQ(faces.size(), 1);
    EXPECT_EQ(faces.first().faceIndex, 1);
    EXPECT_TRUE(faces.first().zeroArea);
    EXPECT_EQ(faces.first().maxPlaneDistance, 4.);
    const auto page = evaluate(parsed).html();
    EXPECT_TRUE(page.contains("面积为零") && page.contains("最大距离 4 单位"));
}

TEST(Qa, FaceGeometryChecksAllCornersIncludingBeforeRad) {
    auto bytes = fixture::faceGeometryBsp(false);
    const int faces = fixture::offset(bytes, 7);
    fixture::replaceLump(bytes, 8, {});
    for (int face = 0; face < 3; ++face) {
        fixture::put(bytes, faces + 20 * face + 12, 0);
        fixture::put(bytes, faces + 20 * face + 16, 0);
    }
    // Face 1 starts with three collinear points. Add a fourth corner off that line.
    auto edges = bytes.mid(fixture::offset(bytes, 12), 40);
    fixture::put(edges, 24, quint16(2)); // Reverse edge 6 now ends at vertex 2 (0,16,0).
    QByteArray last(4, 0);
    fixture::put(last, 0, quint16(2));
    fixture::put(last, 2, quint16(3));
    fixture::replaceLump(bytes, 12, edges + last);
    auto surfedges = bytes.mid(fixture::offset(bytes, 13), 36);
    QByteArray extra(4, 0);
    fixture::put(extra, 0, 10);
    surfedges.insert(24, extra);
    fixture::replaceLump(bytes, 13, surfedges);
    fixture::put(bytes, faces + 20 + 8, qint16(4));
    fixture::put(bytes, faces + 40 + 4, 7);
    const auto parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    ASSERT_EQ(parsed.value().faceGeometryIssues.size(), 1);
    EXPECT_EQ(parsed.value().faceGeometryIssues.first().faceIndex, 2);
    EXPECT_EQ(parsed.value().faceGeometryIssues.first().maxPlaneDistance, 4.);
}

TEST(Qa, OnlyFullLightStyleFacesAreListedWithStoredStyleOrder) {
    const auto bytes = fixture::lightStyleFacesBsp();
    const auto report = evaluate(inspectBsp(bytes));
    ASSERT_FALSE(report.failed());
    const auto rows = report.stats["lightmap_summary"]["full_style_faces"].toArray();
    ASSERT_EQ(rows.size(), 1);
    EXPECT_EQ(rows[0].toObject()["face_index"].toInt(-1), 2);
    EXPECT_EQ(rows[0].toObject()["texture"], "GRID");
    EXPECT_EQ(rows[0].toObject()["styles"].toArray(), (QJsonArray{0, 32, 7, 63}));
    const auto page = report.html(false, ReportLanguage::Chinese);
    EXPECT_TRUE(page.contains("<td>2</td><td>GRID</td><td>0, 32, 7, 63</td>"));
    EXPECT_FALSE(page.contains("溢出"));
    auto many = bytes;
    fixture::replaceLump(many, 7, bytes.mid(fixture::offset(bytes, 7) + 40, 20).repeated(12));
    const auto extra = evaluate(inspectBsp(many));
    ASSERT_FALSE(extra.failed());
    EXPECT_EQ(extra.stats["lightmap_summary"]["top_faces"].toArray().size(), 10);
    EXPECT_EQ(extra.stats["lightmap_summary"]["full_style_faces"].toArray().size(), 12);

    auto unlit = bytes;
    fixture::put(unlit, fixture::offset(unlit, 7) + 40 + 16, -1);
    const auto noFull = evaluate(inspectBsp(unlit));
    EXPECT_TRUE(noFull.html(false, ReportLanguage::Chinese).contains("没有面用满四个样式槽"));
}
TEST(Qa, EqualVisibilityRowsAtDifferentOffsetsKeepLeafIdsAndValidateTheLastRow) {
    auto bytes = fixture::threeLeafRankingBsp(true);
    fixture::replaceLump(bytes, 4, QByteArray::fromHex("070703"));
    const auto parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    auto pvs = parsed.value().pvs;
    const auto top = pvs.topLeaves();
    ASSERT_TRUE(top && top->size() == 3);
    for (int i = 0; i < 3; ++i) {
        const auto single = pvs.visibility(i + 1);
        EXPECT_EQ(top->at(i).leaf, i + 1);
        EXPECT_EQ(top->at(i).visibleLeaves, single.visibleLeaves);
        EXPECT_EQ(top->at(i).candidateFaces, single.faces.count(true));
    }
    pvs.compressed.chop(1);
    EXPECT_FALSE(pvs.topLeaves());
}

TEST(Qa, DISABLED_DenseVisibilityTiming) {
    constexpr int n = 2048;
    WorldPvs pvs;
    pvs.visLeaves = pvs.faceCount = n;
    pvs.leaves.resize(28 * (n + 1), 0);
    pvs.marks.resize(2 * n, 0);
    pvs.compressed = QByteArray(n * (n / 8), char(0xff));
    for (int i = 0; i < n; ++i) {
        const int at = 28 * (i + 1);
        fixture::put(pvs.leaves, at, -1);
        fixture::put(pvs.leaves, at + 4, i * (n / 8));
        fixture::put(pvs.leaves, at + 20, quint16(i));
        fixture::put(pvs.leaves, at + 22, quint16(1));
        fixture::put(pvs.marks, 2 * i, quint16(i));
    }
    QElapsedTimer timer;
    for (int i = -2; i < 15; ++i) {
        timer.start();
        const auto top = pvs.topLeaves();
        const auto us = timer.nsecsElapsed() / 1000;
        ASSERT_TRUE(top && top->size() == 10);
        ASSERT_EQ(top->last().leaf, 10);
        ASSERT_EQ(top->last().candidateFaces, n);
        if (i >= 0) printf("pvs_us %lld\n", static_cast<long long>(us));
    }
}

TEST(Qa, WorldLeafRankingCountsDistinctWorldFacesAndRejectsIncompleteVis) {
    const auto valid = fixture::threeLeafRankingBsp(true);
    const auto report = evaluate(inspectBsp(valid));
    ASSERT_FALSE(report.failed());
    auto expected = [](int leaf, int visible, int faces) {
        return QJsonObject{{"leaf_index", leaf}, {"visible_leaves", visible}, {"candidate_world_faces", faces}};
    };
    const QJsonArray ranked{expected(2, 3, 6), expected(3, 2, 5), expected(1, 2, 3)};
    EXPECT_EQ(report.stats["visibility_summary"]["top_leaves"].toArray(), ranked);
    auto partial = valid;
    fixture::put(partial, fixture::offset(partial, 10) + 3 * 28 + 4, -1);
    auto corrupt = valid;
    fixture::replaceLump(corrupt, 4, QByteArray::fromHex("030700"));
    for (const auto& input : {partial, corrupt, fixture::threeLeafRankingBsp(false)}) {
        const auto missing = evaluate(inspectBsp(input));
        ASSERT_FALSE(missing.failed());
        EXPECT_EQ(missing.stats["visibility_summary"]["status"], "unavailable");
        EXPECT_TRUE(missing.stats["visibility_summary"]["top_leaves"].toArray().isEmpty());
        EXPECT_TRUE(missing.html(false, ReportLanguage::Chinese).contains("无法判断"));
    }
    auto legacy = report;
    legacy.stats.remove("visibility_summary");
    EXPECT_FALSE(legacy.html(false, ReportLanguage::Chinese).contains("候选世界面最多"));
}

TEST(Qa, WorldLeafRankingKeepsTenBreaksTiesByLeafAndSkipsSolidOrigins) {
    auto data = fixture::threeLeafRankingBsp(true);
    const auto leaf = data.mid(fixture::offset(data, 10) + 28, 28);
    auto leaves = data.mid(fixture::offset(data, 10), 28) + leaf.repeated(13);
    fixture::put(leaves, 28, -2);              // Exclude solid leaf 1.
    fixture::put(leaves, 12 * 28 + 4, 3);    // Leaf 12 sees leaves 2 and 13.
    fixture::put(leaves, 13 * 28 + 20, quint16(5));
    fixture::put(leaves, 13 * 28 + 22, quint16(3));
    fixture::replaceLump(data, 10, leaves);
    fixture::put(data, fixture::offset(data, 14) + 52, 13);
    // Most leaves share one compressed row with a zero run. High padding bits are ignored.
    fixture::replaceLump(data, 4, QByteArray::fromHex("020001 02f0"));
    auto parsed = inspectBsp(data);
    ASSERT_TRUE(parsed);
    auto top = parsed.value().pvs.topLeaves();
    ASSERT_TRUE(top);
    ASSERT_EQ(top->size(), 10);
    EXPECT_EQ(top->at(0).leaf, 12);
    EXPECT_EQ(top->at(0).candidateFaces, 5);
    EXPECT_EQ(top->at(0).visibleLeaves, 2);
    for (int i = 1; i < 10; ++i) {
        EXPECT_EQ(top->at(i).leaf, i + 1);
        EXPECT_EQ(top->at(i).candidateFaces, 2);
        EXPECT_EQ(top->at(i).visibleLeaves, 1);
    }
}
TEST(Bsp, WorldTextureHistogramUsesModelZeroRangeAndCombinesNamesAcrossSlots) {
    auto bytes = fixture::bsp();
    auto header = bytes.mid(fixture::offset(bytes, 2) + 8, 40);
    auto lower = header;
    lower.replace(0, 4, "grid");
    QByteArray directory(16, 0);
    fixture::put(directory, 0, 3);
    fixture::put(directory, 4, 56);
    fixture::put(directory, 8, -1);
    fixture::put(directory, 12, 16);
    fixture::replaceLump(bytes, 2, directory + lower + header);
    const auto texinfo = bytes.mid(fixture::offset(bytes, 6), 40);
    auto texinfos = texinfo.repeated(3);
    fixture::put(texinfos, 40 + 32, 1);
    fixture::put(texinfos, 80 + 32, 2);
    fixture::replaceLump(bytes, 6, texinfos);
    auto faces = bytes.mid(fixture::offset(bytes, 7), 20).repeated(5);
    fixture::put(faces, 2 * 20 + 10, qint16(1));
    fixture::put(faces, 3 * 20 + 10, qint16(2));
    fixture::replaceLump(bytes, 7, faces);
    auto models = bytes.mid(fixture::offset(bytes, 14), 64).repeated(3);
    fixture::put(models, 56, 1); // World faces 1..3; the other models own faces 0 and 4.
    fixture::put(models, 60, 3);
    fixture::put(models, 128 + 56, 4);
    fixture::replaceLump(bytes, 14, models);
    auto parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    const auto counts = parsed.value().worldFacesByTexture();
    ASSERT_TRUE(counts);
    EXPECT_EQ(counts.value(), (QMap<QString, int>{{"GRID", 2}, {QString{}, 1}}));

    fixture::put(bytes, fixture::offset(bytes, 14) + 60, 0);
    parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    const auto emptyWorld = parsed.value().worldFacesByTexture();
    ASSERT_TRUE(emptyWorld);
    EXPECT_TRUE(emptyWorld.value().isEmpty());
    fixture::replaceLump(bytes, 14, {});
    parsed = inspectBsp(bytes);
    ASSERT_TRUE(parsed);
    EXPECT_FALSE(parsed.value().worldFacesByTexture());
}
TEST(Qa, JsonContractAndHtmlEscaping) {
    auto report = evaluate(inspectBsp(fixture::bsp()));
    ASSERT_FALSE(report.failed());
    EXPECT_EQ(report.stats["lumps"].toArray().size(), 15);
    report.items.append({"test", "ERROR", "<script>", "&x", "fix"});
    ASSERT_TRUE(report.failed());
    QTemporaryDir dir;
    ASSERT_TRUE(report.save(dir.path()));
    QFile json(dir.filePath("qa.json")), html(dir.filePath("qa.html"));
    ASSERT_TRUE(json.open(QIODevice::ReadOnly));
    ASSERT_TRUE(html.open(QIODevice::ReadOnly));
    auto items = QJsonDocument::fromJson(json.readAll())["items"].toArray();
    ASSERT_GE(items.size(), 3);
    for (const auto& v : items)
        for (auto k : {"rule_id", "severity", "description", "location", "suggestion"})
            EXPECT_TRUE(v.toObject()[k].isString());
    auto page = html.readAll();
    EXPECT_TRUE(page.contains("&lt;script&gt;"));
    EXPECT_FALSE(page.contains("<script>"));
}
TEST(Qa, InvalidAndEmptyWorld) {
    EXPECT_TRUE(evaluate(inspectBsp({})).failed());
    QByteArray data(124, 0);
    fixture::put(data, 0, 30);
    EXPECT_TRUE(evaluate(inspectBsp(data)).failed());
}
TEST(Qa, MissingPlayableSpawnIsAWarningInStandaloneBspReports) {
    for (const auto* name : {"info_target", "info_player_spectator", "info_player_start", "info_player_deathmatch",
                             "info_vip_start", "info_ctfspawn", "info_player_axis", "info_player_teamspawn"}) {
        const QByteArray entities = "{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" \"" + QByteArray(name) + "\"\n}\n";
        const auto report = evaluate(inspectBsp(fixture::bspWithEntities(entities)));
        ASSERT_FALSE(report.failed());
        const bool expectWarning = QByteArray(name) == "info_target" || QByteArray(name) == "info_player_spectator";
        const auto warning = std::find_if(report.items.begin(), report.items.end(),
            [](const Finding& f) { return f.rule_id == "map.player_spawn"; });
        EXPECT_EQ(warning != report.items.end(), expectWarning) << name;
        if (warning != report.items.end()) EXPECT_EQ(warning->severity, "WARNING");
    }
}
TEST(Qa, PlayerSpawnWarningsUseWorldPointHullAndActualLeafContentsWithoutVis) {
    auto data = fixture::bspWithEntities(R"(
        {"classname" "worldspawn"}
        {"classname" "info_player_start" "origin" "0 0 1"}
        {"classname" "info_player_coop" "origin" "0 0 1" "origin" "2.5 3 -1"}
        {"classname" "info_player_spectator" "origin" "2.5 3 -1"}
        {"classname" "info_player_start" "origin" "bad 0 -1"}
        {"classname" "info_player_start" "origin" "0 0 nan"}
        {"classname" "info_player_start"}
        {"classname" "info_vip_start" "origin" "1 2 -3"}
        {"classname" "info_target" "origin" "0 0 -4"}
    )");
    // Leaf 0 is water. Only leaf 1 is solid. World root 1 reverses node 0's children.
    auto nodes = data.mid(fixture::offset(data, 5), 24).repeated(2);
    fixture::put(nodes, 4, qint16(-2));
    fixture::put(nodes, 6, qint16(-1));
    fixture::replaceLump(data, 5, nodes);
    fixture::put(data, fixture::offset(data, 14) + 36, 1);
    fixture::put(data, fixture::offset(data, 10), -3);
    fixture::put(data, fixture::offset(data, 10) + 28, -2);
    fixture::replaceLump(data, 4, {});
    const auto parsed = inspectBsp(data);
    ASSERT_TRUE(parsed);
    const auto report = evaluate(parsed);
    EXPECT_FALSE(report.failed());
    QList<Finding> hits;
    for (const auto& item : report.items)
        if (item.rule_id == "bsp.spawn_in_solid") hits << item;
    ASSERT_EQ(hits.size(), 2);
    EXPECT_EQ(hits[0].severity, "WARNING");
    EXPECT_EQ(hits[0].location, "Entities[2].origin");
    EXPECT_TRUE(hits[0].description.contains("info_player_coop"));
    EXPECT_TRUE(hits[0].description.contains("(2.5 3 -1)"));
    EXPECT_TRUE(hits[0].description.contains("实心叶区 1（CONTENTS_SOLID = -2）"));
    EXPECT_EQ(hits[1].location, "Entities[7].origin");
    EXPECT_TRUE(hits[1].description.contains("info_vip_start"));
    EXPECT_TRUE(report.html().contains(hits[0].description));
}

TEST(Qa, ReportLanguagesPreserveFindingEvidence) {
    const auto report = evaluate(inspectBsp(fixture::bsp()));
    for (const auto& [language, heading] : QList<QPair<ReportLanguage, QString>>{
             {ReportLanguage::Russian, "Отчёт о проверке BSP"}, {ReportLanguage::Japanese, "BSP 検査レポート"},
             {ReportLanguage::Korean, "BSP 검사 보고서"}}) {
        const auto page = report.html(true, language);
        EXPECT_TRUE(page.contains(heading));
        EXPECT_TRUE(page.contains("bsp.structure"));
        EXPECT_TRUE(page.contains(report.items.first().description.toHtmlEscaped()));
    }
}

TEST(Qa, RanksLitFacesByRgbSamplesWithStableTiesAndSparseTextureSlots) {
    auto bsp = fixture::bsp();
    // Directory order differs from header order. Slot 1 is external and slot 2 is missing.
    auto grid = bsp.mid(fixture::offset(bsp, 2) + 8, 40);
    auto metal = grid;
    metal.replace(0, 16, QByteArray("METAL<&").leftJustified(16, '\0'));
    QByteArray directory(16, 0);
    fixture::put(directory, 0, 3);
    fixture::put(directory, 4, 56);
    fixture::put(directory, 8, 16);
    fixture::put(directory, 12, -1);
    fixture::replaceLump(bsp, 2, directory + metal + grid);

    const auto normal = bsp.mid(fixture::offset(bsp, 6), 40);
    auto stretched = normal, missing = normal;
    fixture::put(stretched, 0, std::bit_cast<quint32>(3.0f));
    fixture::put(stretched, 32, 1);
    fixture::put(missing, 32, 2);
    fixture::replaceLump(bsp, 6, normal + stretched + missing);

    const auto base = bsp.mid(fixture::offset(bsp, 7), 20);
    QByteArray faces, light;
    auto append = [&](qint16 texinfo, QByteArray styles, int samples, int offset) {
        auto face = base;
        fixture::put(face, 10, texinfo);
        face.replace(12, 4, QByteArray::fromHex(styles));
        fixture::put(face, 16, offset);
        faces += face;
        light += QByteArray(3 * samples, 'x');
    };
    // Each base triangle spans 0..16 on both axes: 2 x 2 samples per style.
    for (int i = 0; i < 10; ++i)
        append(0, "00ffffff", 4, int(light.size()));
    append(2, "000107ff", 12, int(light.size())); // 2 x 2 x 3 styles.
    append(1, "0020ffff", 16, int(light.size())); // Stretched U: 4 x 2 x 2 styles.
    append(1, "00ffffff", 0, -1);
    append(1, "ffffffff", 0, int(light.size()));
    fixture::replaceLump(bsp, 7, faces);
    fixture::replaceLump(bsp, 8, light);
    fixture::put(bsp, fixture::offset(bsp, 14) + 60, 14);
    const auto parsed = inspectBsp(bsp);
    ASSERT_TRUE(parsed);
    const auto report = evaluate(parsed);
    const auto summary = report.stats["lightmap_summary"].toObject();
    EXPECT_EQ(summary["lit_faces"].toInt(), 12);
    EXPECT_EQ(summary["referenced_rgb_samples"].toInteger(), 68);
    EXPECT_EQ(summary["surface_luxels_before_packing"].toInteger(), 52);
    const auto top = summary["top_faces"].toArray();
    ASSERT_EQ(top.size(), 10);
    const int ids[] = {11, 10, 0, 1, 2, 3, 4, 5, 6, 7};
    const int expected[] = {16, 12, 4, 4, 4, 4, 4, 4, 4, 4};
    for (int i = 0; i < 10; ++i) {
        const auto row = top.at(i).toObject();
        EXPECT_EQ(row["face_index"].toInt(-1), ids[i]);
        EXPECT_EQ(row["rgb_samples"].toInteger(-1), expected[i]);
        if (i == 1) EXPECT_TRUE(row["texture"].isNull());
        else EXPECT_EQ(row["texture"].toString(), i == 0 ? "METAL<&" : "GRID");
    }
    const auto html = report.html(false);
    EXPECT_TRUE(html.contains("<td>11</td><td>METAL&lt;&amp;</td><td>16</td>"));
    EXPECT_TRUE(html.contains("<td>10</td><td>—</td><td>12</td>"));
    EXPECT_FALSE(html.contains("top_faces")); // Display the ranking only once.
}

TEST(Qa, LightRankingDistinguishesZeroOneAndUnrecordedFaces) {
    auto bsp = fixture::bsp();
    auto report = evaluate(inspectBsp(bsp));
    ASSERT_EQ(report.stats["lightmap_summary"].toObject()["top_faces"].toArray().size(), 1);
    fixture::put(bsp, fixture::offset(bsp, 7) + 16, -1);
    report = evaluate(inspectBsp(bsp));
    auto summary = report.stats["lightmap_summary"].toObject();
    ASSERT_TRUE(summary["top_faces"].isArray());
    EXPECT_TRUE(summary["top_faces"].toArray().isEmpty());
    EXPECT_TRUE(report.html().contains("No faces with light samples."));
    summary.remove("top_faces"); // Old archives contain summary totals only.
    report.stats["lightmap_summary"] = summary;
    EXPECT_FALSE(report.html().contains("Top 10 faces"));
    EXPECT_FALSE(report.html().contains("No faces with light samples."));
}
