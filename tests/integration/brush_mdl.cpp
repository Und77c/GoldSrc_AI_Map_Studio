#include "apps/desktop/brush_selection.h"
#include "apps/desktop/brush_mdl.h"
#include "apps/desktop/editor_materials.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "core/map_core/source.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QTest>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>

namespace gams {
namespace {
const auto header = QByteArray("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n");
const auto gridWad = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad");
QImage pixels(int size = 16) {
    QImage image(size, size, QImage::Format_Indexed8);
    for (int i = 0; i < 256; ++i)
        image.setColor(i, qRgb(i, 255 - i, i));
    image.fill(15);
    return image;
}
QImage grid(const QString&) {
    static const auto image = pixels();
    return image;
}
TEST(BrushMdl, ContactRemovesOnlySharedFacesAndKeepsNarrowGaps) {
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({16, 0, 0}, {32, 16, 16}, "GRID"));
    auto scene = BrushScene::build(draft);
    auto& a = scene.brushes[0];
    auto& b = scene.brushes[1];
    auto encode = [&] { return makeBrushMdl({&a, &b}, "joined.mdl", grid); };
    const auto joined = encode();
    ASSERT_TRUE(joined);
    EXPECT_EQ(joined.value().triangles, 20);
    QTemporaryDir dir;
    ASSERT_TRUE(writeFile(dir.filePath("joined.mdl"), joined.value().bytes));
    const auto read = mdl::open(dir.filePath("joined.mdl"));
    ASSERT_TRUE(read);
    const auto& mesh = read.value().parts.first().models.first();
    double area = 0;
    for (const auto& tri : mesh.triangles) {
        auto p = [&](int k) { return mesh.vertices[tri.corners[k].vertex]; };
        EXPECT_FALSE(p(0).x() == 0 && p(1).x() == 0 && p(2).x() == 0);
        area += QVector3D::crossProduct(p(1) - p(0), p(2) - p(0)).length() / 2;
    }
    EXPECT_EQ(area, 10 * 16 * 16);
    for (const auto* texture : {"{MASK", "!WATER", "SKY", "NULL", "CLIP"}) {
        SCOPED_TRACE(texture);
        b.faces[0].texture = texture;
        const auto protectedPair = encode();
        ASSERT_TRUE(protectedPair);
        EXPECT_EQ(protectedPair.value().triangles, QString("{!").contains(texture[0]) ? 24 : 22);
    }
    b.faces[0].texture = "GRID";
    const float gap = .00025f;
    b.low[0] += gap;
    b.high[0] += gap;
    for (auto& f : b.faces) {
        f.distance += f.inward.x() * gap;
        for (auto& v : f.vertices) v[0] += gap;
    }
    const auto separated = encode();
    ASSERT_TRUE(separated);
    EXPECT_EQ(separated.value().triangles, 24);
}

TEST(BrushMdl, PartialContactKeepsExposedStripAndItsWorldUvs) {
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({16, 0, 0}, {32, 8, 16}, "GRID"));
    const auto scene = BrushScene::build(draft);
    const auto& a = scene.brushes[0];
    const auto& b = scene.brushes[1];
    const auto model = makeBrushMdl({&a, &b}, "step.mdl", grid);
    ASSERT_TRUE(model);
    EXPECT_EQ(model.value().triangles, 22);
    QTemporaryDir dir;
    ASSERT_TRUE(writeFile(dir.filePath("step.mdl"), model.value().bytes));
    const auto read = mdl::open(dir.filePath("step.mdl"));
    ASSERT_TRUE(read);
    const auto& mesh = read.value().parts.first().models.first();
    int strip = 0;
    for (const auto& tri : mesh.triangles) {
        auto p = [&](int k) { return mesh.vertices[tri.corners[k].vertex] + model.value().origin; };
        if (p(0).x() != 16 || p(1).x() != 16 || p(2).x() != 16) continue;
        ++strip;
        EXPECT_LT(QVector3D::normal(p(0), p(1), p(2)).x(), -.99f);
        for (int i = 0; i < 3; ++i) {
            EXPECT_GE(p(i).y(), 8);
            for (const auto& f : a.faces) {
                if (f.inward.x() != -1) continue;
                EXPECT_EQ(tri.corners[i].s, std::round(QVector3D::dotProduct(p(i), f.u) + f.shift.x()));
                EXPECT_EQ(tri.corners[i].t, std::round(QVector3D::dotProduct(p(i), f.v) + f.shift.y()));
            }
        }
    }
    EXPECT_EQ(strip, 2);

    // The new edge at y=8 has fractional UVs at this scale. Keep the original quad.
    MdlBrush scaled{a.low, a.high, a.faces};
    for (auto& f : scaled.faces) f.u = {0, .0625f, 0};
    const auto safe = prepareMdlFaces({scaled, {b.low, b.high, b.faces}}, {});
    ASSERT_EQ(safe.brushes.first().faces.size(), a.faces.size());
    for (int i = 0; i < a.faces.size(); ++i)
        EXPECT_EQ(safe.brushes.first().faces[i].vertices, a.faces[i].vertices);
}

TEST(BrushMdl, ConservativeBoxCoverageAndToolOptions) {
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({2, 2, 2}, {8, 8, 8}, "GRID"));
    ASSERT_TRUE(draft.addBox({16, 0, 0}, {32, 8, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({16, 8, 0}, {32, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({16, 16, 0}, {32, 32, 16}, "GRID"));
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge, {16, 0, 0}, {32, 16, 16}, 0, 4, "GRID"));
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 6);
    const auto& b = scene.brushes;
    auto count = [&](QList<const SceneBrush*> list, MdlFaceOptions options = {}) {
        const auto model = makeBrushMdl(list, "test.mdl", grid, options);
        EXPECT_TRUE(model);
        return model ? model.value().triangles : -1;
    };
    EXPECT_EQ(count({&b[0], &b[1]}), 12);
    EXPECT_EQ(count({&b[1], &b[0]}, {false}), 24);
    EXPECT_EQ(count({&b[0], &b[2], &b[3]}), 26);
    EXPECT_EQ(count({&b[0], &b[4]}), 24);
    EXPECT_EQ(count({&b[0], &b[5]}), 20);
    EXPECT_EQ(count({&b[0], &b[0]}), 24);
    auto nullBox = b[0];
    nullBox.faces[0].texture = "nuLL";
    nullBox.faces[1].texture = "NODRAW";
    EXPECT_EQ(count({&nullBox}), 8);
    EXPECT_EQ(count({&nullBox}, {true, false, false}), 12);
    for (auto& f : nullBox.faces) f.texture = "NULL";
    EXPECT_FALSE(makeBrushMdl({&nullBox, &b[1]}, "tools.mdl", grid));
}

// Two halves of a cube on opposite sides of y=z. The split is oblique,
// so the two bounds coincide and cannot tell us which faces are exposed.
QByteArray wedgePair(bool inset = false) {
    auto solid = [inset](bool upper) {
        QByteArray brush = "{\n";
        auto plane = [&](const char* points) {
            QByteArray coords(points);
            if (upper && inset) coords.replace("16", "12").replace("0", "4");
            brush += coords + " GRID [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
        };
        plane("( 0 0 0 ) ( 0 16 0 ) ( 0 16 16 )");
        plane("( 16 0 0 ) ( 16 16 16 ) ( 16 16 0 )");
        if (upper) {
            plane("( 0 0 16 ) ( 0 16 16 ) ( 16 0 16 )");
            plane("( 0 0 0 ) ( 0 0 16 ) ( 16 0 0 )");
            plane("( 0 16 16 ) ( 16 0 0 ) ( 16 16 16 )");
        } else {
            plane("( 0 0 0 ) ( 16 0 0 ) ( 16 16 0 )");
            plane("( 0 16 0 ) ( 16 16 0 ) ( 16 16 16 )");
            plane("( 0 16 16 ) ( 16 16 16 ) ( 16 0 0 )");
        }
        return brush + "}\n";
    };
    return solid(false) + solid(true);
}

TEST(BrushMdl, SlopedContactOnlyRemovesTwoInteriorQuads) {
    MapDraft draft(MapDocument::parse(header + wedgePair() + "}\n").value());
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 2);
    const auto& a = scene.brushes[0];
    const auto& b = scene.brushes[1];
    const MdlBrush first{a.low, a.high, a.faces}, second{b.low, b.high, b.faces};
    const auto cut = prepareMdlFaces({first, second}, {});
    EXPECT_EQ(cut.before, 16);
    EXPECT_EQ(cut.after, 12);
    EXPECT_EQ(prepareMdlFaces({second, first}, {}).after, 12);
    EXPECT_EQ(prepareMdlFaces({first, second}, {false}).after, 16);
    EXPECT_EQ(prepareMdlFaces({first}, {}, {second}).after, 8);
    EXPECT_EQ(prepareMdlFaces({first}, {false, true}, {second}).after, 6);
    for (const auto& brush : cut.brushes) {
        EXPECT_EQ(brush.faces.size(), 4);
        for (const auto& f : brush.faces)
            EXPECT_TRUE(f.inward.y() == 0 || f.inward.z() == 0);
    }
    // A smaller fully covered slope can disappear. The larger face must stay intact.
    auto inset = second;
    const QVector3D offset(4, 4, 4);
    inset.low = inset.low / 2 + offset;
    inset.high = inset.high / 2 + offset;
    for (auto& f : inset.faces) {
        f.distance = f.distance / 2 + QVector3D::dotProduct(offset, f.inward);
        for (auto& v : f.vertices) v = v / 2 + offset;
    }
    const auto unequal = prepareMdlFaces({first, inset}, {});
    EXPECT_EQ(unequal.after, 14);
    ASSERT_EQ(unequal.brushes.first().faces.size(), first.faces.size());
    for (int i = 0; i < first.faces.size(); ++i)
        EXPECT_EQ(unequal.brushes.first().faces[i].vertices, first.faces[i].vertices);
    EXPECT_EQ(prepareMdlFaces({first, first}, {}).after, 16);
    auto changed = second;
    changed.faces.first().texture = "{MASK";
    EXPECT_EQ(prepareMdlFaces({first, changed}, {}).after, 16);
    changed = second;
    changed.faces.removeFirst();
    EXPECT_EQ(prepareMdlFaces({first, changed}, {}).after, 15);
    changed = second;
    changed.faces.first().vertices.first()[0] += .0001f;
    EXPECT_EQ(prepareMdlFaces({first, changed}, {}).after, 16);
    // One exact grid step and one off-grid seam. Both must remain open.
    for (auto delta : {QVector3D(0, 0, .00025f), QVector3D(0, 0, 1.f / 4096),
                       QVector3D(1, 0, 0), QVector3D(16, 0, 0)}) {
        changed = second;
        changed.low += delta;
        changed.high += delta;
        for (auto& f : changed.faces) {
            f.distance += QVector3D::dotProduct(delta, f.inward);
            for (auto& p : f.vertices) p += delta;
        }
        EXPECT_EQ(prepareMdlFaces({first, changed}, {}).after, 16);
    }
}

MdlBrush scaledSolid(MdlBrush b, float scale, QVector3D offset) {
    b.low = b.low * scale + offset;
    b.high = b.high * scale + offset;
    for (auto& f : b.faces) {
        f.distance = f.distance * scale + QVector3D::dotProduct(offset, f.inward);
        for (auto& p : f.vertices) p = p * scale + offset;
    }
    return b;
}

// Check every projected unit cell, not just the number of polygons. The
// synthetic contact rectangles use integer coordinates on y=z.
void checkSlope(const MdlBrush& brush, const std::function<bool(float, float)>& exposed) {
    std::array<int, 256> hits{};
    float area = 0;
    for (const auto& f : brush.faces) {
        if (f.inward.y() == 0 || f.inward.z() == 0) continue;
        for (auto p : f.vertices) ASSERT_EQ(p.y(), p.z());
        for (int i = 2; i < f.vertices.size(); ++i) {
            const auto a = f.vertices.first();
            auto n = QVector3D::crossProduct(f.vertices[i - 1] - a, f.vertices[i] - a);
            ASSERT_GT(QVector3D::dotProduct(n, f.inward), 0);
            area += std::abs(n.z()) / 2;
        }
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                const QVector3D p(x + .5f, y + .5f, y + .5f);
                auto a = f.vertices.last();
                bool inside = true;
                for (auto b : f.vertices) {
                    inside &= QVector3D::dotProduct(QVector3D::crossProduct(b - a, p - a), f.inward) >= 0;
                    a = b;
                }
                hits[16 * y + x] += inside;
            }
        }
    }
    int expected = 0;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const bool visible = exposed(x + .5f, y + .5f);
            expected += visible;
            ASSERT_EQ(hits[16 * y + x], int(visible)) << x << ", " << y;
        }
    EXPECT_EQ(area, expected);
}

TEST(BrushMdl, SplitSlopeCenterHoleMultipleBlockersAndWorld) {
    MapDraft draft(MapDocument::parse(header + wedgePair() + "}\n").value());
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 2);
    const auto& a = scene.brushes[0];
    const auto& b = scene.brushes[1];
    MdlBrush first{a.low, a.high, a.faces}, second{b.low, b.high, b.faces};
    const auto center = scaledSolid(second, .5f, {4, 4, 4});
    const auto corner = scaledSolid(second, .25f, {0, 0, 0});
    auto hole = [](float x, float y) { return x < 4 || x > 12 || y < 4 || y > 12; };
    auto all = [](float, float) { return true; };
    MdlFaceOptions split{true, false, true, true};
    const auto cut = prepareMdlFaces({first, center}, split);
    EXPECT_EQ(cut.before, 16);
    EXPECT_EQ(cut.after, 20);
    checkSlope(cut.brushes.first(), hole);
    checkSlope(prepareMdlFaces({first, center}, {}).brushes.first(), all);
    checkSlope(prepareMdlFaces({first, center, corner}, split).brushes.first(),
               [&](float x, float y) { return hole(x, y) && (x > 4 || y > 4); });
    checkSlope(prepareMdlFaces({first}, split, {center}).brushes.first(), all);
    split.world = true;
    split.internal = false;
    checkSlope(prepareMdlFaces({first}, split, {center}).brushes.first(), hole);
    checkSlope(prepareMdlFaces({first, center}, split).brushes.first(), all);
}

TEST(BrushMdl, SplitSlopeKeepsSeamsMasksFractionalUvsAndEdgeOnlyContacts) {
    MapDraft draft(MapDocument::parse(header + wedgePair() + "}\n").value());
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 2);
    const auto& a = scene.brushes[0];
    const auto& b = scene.brushes[1];
    MdlBrush first{a.low, a.high, a.faces}, second{b.low, b.high, b.faces};
    const MdlFaceOptions split{true, false, true, true};
    const auto shifted = scaledSolid(second, 1, {8, 0, 0});
    checkSlope(prepareMdlFaces({first, shifted}, split).brushes.first(),
               [](float x, float) { return x < 8; });
    auto keep = [&](const MdlBrush& other) {
        const auto out = prepareMdlFaces({first, other}, split);
        ASSERT_EQ(out.brushes.first().faces.size(), first.faces.size());
        for (int i = 0; i < first.faces.size(); ++i)
            EXPECT_EQ(out.brushes.first().faces[i].vertices, first.faces[i].vertices);
    };
    keep(scaledSolid(shifted, 1, {0, 0, 1.f / 4096}));
    keep(scaledSolid(shifted, 1, {0, 0, .00025f}));
    keep(scaledSolid(second, 1, {16, 0, 0}));
    keep(first);
    auto masked = shifted;
    masked.faces[0].texture = "{MASK";
    keep(masked);
    for (auto& f : first.faces) f.u = {1.f / 16, 0, 0};
    keep(shifted);
}

TEST(BrushMdl, SlopedShellRoundTripsAtBothTimings) {
    QTemporaryDir dir;
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("room.map");
    req.project.wads = {dir.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
    const auto room = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(room);
    const auto& world = room.value().entities().first();
    const int start = int(world.brushes.size());
    auto bytes = room.value().originalBytes();
    bytes.insert(world.brushes.last().span.end, "\n" + wedgePair());
    ASSERT_TRUE(writeFile(req.project.map, bytes));
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    const BrushKeys keys{{0, start}, {0, start + 1}};
    const auto tools = qEnvironmentVariable("GAMS_MDL_TEST_SDHLT");
    req.toolDirectory = tools.isEmpty() ? QString(MOCK_DIR) : tools;
    auto backend = adapterFor(tools.isEmpty() ? Family::Mock : Family::SDHLT);
    backend->architecture = ToolArchitecture::X64;
    req.options.threads = 2;
    req.embedTextures = false;
    EditorMaterials materials;
    ASSERT_TRUE(materials.load(req.project.wads).isEmpty());
    auto loader = [&](const QString& name) { return materials.originalImage(name); };
    QString digest;
    for (auto timing : {MdlTiming::OnBuild, MdlTiming::Now}) {
        ASSERT_TRUE(convertBrushesToMdl(draft, BrushScene::build(draft), keys, dir.path(), "slopes",
                                        false, loader, timing));
        req.draft = BuildMapRevision::capture(draft);
        const auto result = build(req, *backend);
        ASSERT_EQ(result.status, "succeeded");
        const auto path = result.directory + "/package/models/gams/slopes.mdl";
        const auto model = mdl::open(path);
        ASSERT_TRUE(model);
        const auto& mesh = model.value().parts.first().models.first();
        ASSERT_EQ(mesh.triangles.size(), 12);
        // Measure each outside plane separately, including the two triangular end caps.
        std::array<float, 6> area{};
        for (const auto& tri : mesh.triangles) {
            auto p = [&](int i) { return mesh.vertices[tri.corners[i].vertex]; };
            const auto n = QVector3D::crossProduct(p(1) - p(0), p(2) - p(0));
            bool outside = false;
            for (int k = 0; k < 3; ++k) {
                if (std::abs(p(0)[k]) != 8 || p(1)[k] != p(0)[k] || p(2)[k] != p(0)[k]) continue;
                EXPECT_LT(n[k] * p(0)[k], 0);
                area[2 * k + (p(0)[k] > 0)] += n.length() / 2;
                outside = true;
            }
            EXPECT_TRUE(outside);
            for (int k = 0; k < 3; ++k) {
                EXPECT_EQ(tri.corners[k].s, p(k).x() + 8);
                EXPECT_EQ(tri.corners[k].t, -p(k).y() - 8);
            }
        }
        for (float value : area) EXPECT_EQ(value, 256);
        const auto hash = hashFile(path);
        ASSERT_TRUE(hash);
        if (digest.isEmpty()) digest = hash.value();
        EXPECT_EQ(hash.value(), digest);
        std::cout << "slopes triangles 12 SHA-256 " << digest.toStdString() << std::endl;
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), bytes);
    }
    EXPECT_EQ(MapDocument::read(req.project.map).value().originalBytes(), bytes);
}

TEST(BrushMdl, SplitSlopeChecksEveryCellAcrossOffsetsAndPenetratingBlocks) {
    MapDraft draft(MapDocument::parse(header + wedgePair() + "}\n").value());
    ASSERT_TRUE(draft.addBox({4, 4, 2}, {12, 12, 14}, "GRID"));
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 3);
    QList<MdlBrush> brushes;
    for (const auto& b : scene.brushes) brushes.append({b.low, b.high, b.faces});
    const auto& slope = brushes.first();
    const MdlFaceOptions split{true, false, true, true};
    // Intersections within a single model can remove the area inside the
    // block. A world brush is only allowed to trim an exact contact.
    const auto embedded = prepareMdlFaces({slope, brushes[2]}, split);
    checkSlope(embedded.brushes.first(), [](float x, float y) {
        return x < 4 || x > 12 || y < 4 || y > 12;
    });
    const auto world = prepareMdlFaces({slope}, {false, true, true, true}, {brushes[2]});
    checkSlope(world.brushes.first(), [](float, float) { return true; });
    // A clip outline may meet an edge, a corner, or lie entirely inside.
    for (int x = -8; x <= 16; x += 3) {
        for (int y = -8; y <= 16; y += 3) {
            SCOPED_TRACE(::testing::Message() << "offset " << x << ", " << y);
            const auto other = scaledSolid(brushes[1], .5f, QVector3D(float(x), float(y), float(y)));
            const auto out = prepareMdlFaces({other, slope}, split);
            checkSlope(out.brushes.last(), [&](float u, float v) {
                return u < x || u > x + 8 || v < y || v > y + 8;
            });
        }
    }
}

TEST(BrushMdl, SplitTriangleOnBoxLeavesTheVisibleHalf) {
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge, {16, 0, 0}, {32, 16, 16}, 0, 4, "GRID"));
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 2);
    QList<MdlBrush> solids;
    for (const auto& b : scene.brushes) solids.append({b.low, b.high, b.faces});
    const auto cut = prepareMdlFaces(solids, {true, false, true, true});
    EXPECT_EQ(cut.before, 20);
    EXPECT_EQ(cut.after, 18);
    int contact = 0;
    for (const auto& b : cut.brushes)
        for (const auto& f : b.faces) {
            const auto& v = f.vertices;
            if (!std::all_of(v.cbegin(), v.cend(), [](auto p) { return p.x() == 16; })) continue;
            ++contact;
            ASSERT_EQ(v.size(), 3);
            EXPECT_EQ(f.inward.x(), -1);
            for (auto p : v) EXPECT_GE(p.z(), p.y());
            EXPECT_EQ(QVector3D::crossProduct(v[1]-v[0], v[2]-v[0]).x(), -256);
        }
    EXPECT_EQ(contact, 1);
}

TEST(BrushMdl, SplitSlopeRoundTripBothTimingsKeepsTheFrameAndUvs) {
    QTemporaryDir dir;
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("room.map");
    req.project.wads = {dir.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
    const auto room = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(room);
    const auto& world = room.value().entities().first();
    const int start = int(world.brushes.size());
    auto bytes = room.value().originalBytes();
    bytes.insert(world.brushes.last().span.end, "\n" + wedgePair(true));
    ASSERT_TRUE(writeFile(req.project.map, bytes));
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    const BrushKeys keys{{0, start}, {0, start + 1}};
    const auto tools = qEnvironmentVariable("GAMS_MDL_TEST_SDHLT");
    req.toolDirectory = tools.isEmpty() ? QString(MOCK_DIR) : tools;
    auto backend = adapterFor(tools.isEmpty() ? Family::Mock : Family::SDHLT);
    backend->architecture = ToolArchitecture::X64;
    req.options.threads = 2;
    req.embedTextures = false;
    EditorMaterials materials;
    ASSERT_TRUE(materials.load(req.project.wads).isEmpty());
    auto loader = [&](const QString& name) { return materials.originalImage(name); };
    QString digest;
    for (auto timing : {MdlTiming::OnBuild, MdlTiming::Now}) {
        ASSERT_TRUE(convertBrushesToMdl(draft, BrushScene::build(draft), keys, dir.path(), "frame",
                                        false, loader, timing, {true, false, true, true}));
        if (timing == MdlTiming::OnBuild)
            EXPECT_TRUE(draft.document().originalBytes().contains("\"mdl_split\" \"1\""));
        req.draft = BuildMapRevision::capture(draft);
        const auto result = build(req, *backend);
        ASSERT_EQ(result.status, "succeeded");
        const auto path = result.directory + "/package/models/gams/frame.mdl";
        const auto model = mdl::open(path);
        ASSERT_TRUE(model);
        const auto& mesh = model.value().parts.first().models.first();
        ASSERT_EQ(mesh.triangles.size(), 20);
        int sloped = 0;
        float projected = 0;
        for (const auto& tri : mesh.triangles) {
            auto p = [&](int i) { return mesh.vertices[tri.corners[i].vertex] + QVector3D(8, 8, 8); };
            for (int k = 0; k < 3; ++k) {
                EXPECT_EQ(tri.corners[k].s, p(k).x());
                EXPECT_EQ(tri.corners[k].t, -p(k).y());
            }
            auto onSlope = [&](int k) { return p(k).y() == p(k).z(); };
            if (!onSlope(0) || !onSlope(1) || !onSlope(2)) continue;
            ++sloped;
            const auto n = QVector3D::crossProduct(p(1) - p(0), p(2) - p(0));
            EXPECT_LT(n.z(), 0);
            projected -= n.z() / 2;
            auto outside = [&](int axis, bool high) {
                for (int k = 0; k < 3; ++k)
                    if (high ? p(k)[axis] < 12 : p(k)[axis] > 4) return false;
                return true;
            };
            EXPECT_TRUE(outside(0, false) || outside(0, true) || outside(1, false) || outside(1, true));
        }
        EXPECT_EQ(sloped, 8);
        EXPECT_EQ(projected, 192);
        const auto hash = hashFile(path);
        ASSERT_TRUE(hash);
        if (digest.isEmpty()) digest = hash.value();
        EXPECT_EQ(hash.value(), digest);
        std::cout << "frame triangles 20 projected area " << projected << " SHA-256 "
                  << digest.toStdString() << std::endl;
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), bytes);
    }
    EXPECT_EQ(MapDocument::read(req.project.map).value().originalBytes(), bytes);
}

TEST(BrushMdl, IrregularPentagonalCapsAndBuriedWedge) {
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({8, 0, 0}, {24, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({8, 0, 16}, {24, 16, 32}, "GRID"));
    // Cut one corner of both blocks on x=y.
    auto map = draft.document().originalBytes();
    for (int i : {1, 0}) {
        const auto& brush = draft.document().entities()[0].brushes[i];
        map.insert(brush.span.begin + 1,
                   "\n( 0 0 0 ) ( 16 16 0 ) ( 0 0 16 ) GRID [ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1\n");
    }
    MapDraft cut(MapDocument::parse(map).value());
    ASSERT_TRUE(cut.addPrimitive(BrushPrimitive::Wedge, {12, 2, 2}, {16, 6, 6}, 0, 4, "GRID"));
    const auto scene = BrushScene::build(cut);
    ASSERT_EQ(scene.brushes.size(), 3);
    QList<MdlBrush> solids;
    for (const auto& b : scene.brushes) solids.append({b.low, b.high, b.faces});
    const auto out = prepareMdlFaces(solids, {});
    EXPECT_EQ(out.before, 40);
    EXPECT_EQ(out.after, 26);
    EXPECT_TRUE(out.brushes.last().faces.isEmpty());
    for (int i : {0, 1}) {
        EXPECT_EQ(out.brushes[i].faces.size(), 6);
        for (const auto& f : out.brushes[i].faces)
            EXPECT_FALSE(std::all_of(f.vertices.cbegin(), f.vertices.cend(), [](auto p) { return p.z() == 16; }));
    }
}

TEST(BrushMdl, SplitIrregularPentagonLeavesOnlyUncoveredArea) {
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({8, 0, 0}, {24, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({16, 0, 16}, {24, 16, 32}, "GRID"));
    auto map = draft.document().originalBytes();
    const auto& brush = draft.document().entities()[0].brushes[0];
    map.insert(brush.span.begin + 1,
               "\n( 0 0 0 ) ( 16 16 0 ) ( 0 0 16 ) GRID [ 1 0 0 0 ] [ 0 0 -1 0 ] 0 1 1\n");
    MapDraft shaped(MapDocument::parse(map).value());
    const auto scene = BrushScene::build(shaped);
    ASSERT_EQ(scene.brushes.size(), 2);
    QList<MdlBrush> solids;
    for (const auto& b : scene.brushes) solids.append({b.low, b.high, b.faces});
    const auto cut = prepareMdlFaces(solids, {true, false, true, true});
    EXPECT_EQ(cut.before, 28);
    EXPECT_EQ(cut.after, 25);
    float area = 0;
    for (const auto& b : cut.brushes)
        for (const auto& f : b.faces) {
            const auto& v = f.vertices;
            if (!std::all_of(v.cbegin(), v.cend(), [](auto p) { return p.z() == 16; })) continue;
            EXPECT_EQ(f.inward.z(), -1);
            for (auto p : v) {
                EXPECT_LE(p.x(), 16);
                EXPECT_GE(p.x(), p.y());
            }
            for (int i = 2; i < v.size(); ++i)
                area -= QVector3D::crossProduct(v[i-1] - v.first(), v[i] - v.first()).z() / 2;
        }
    EXPECT_EQ(area, 96);
}

TEST(BrushMdl, EveryExposedGridCellSurvivesOverlapsInAllSixDirections) {
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    // Integer boxes make a unit-cell check exhaustive, even for gaps one unit wide.
    for (int i = 0; i < 24; ++i) {
        const double x = (i * 3) % 11, y = (i * 7) % 13, z = (i * 5) % 9;
        ASSERT_TRUE(draft.addBox({x, y, z}, {x + 4, y + 6, z + 5}, "GRID"));
    }
    const auto scene = BrushScene::build(draft);
    QList<MdlBrush> source;
    for (const auto& b : scene.brushes) source.append({b.low, b.high, b.faces});
    ASSERT_EQ(source.size(), 24);
    const auto output = prepareMdlFaces(source, {});
    ASSERT_LT(output.after, output.before);
    // A cell can disappear only if the point just outside it lies in solid material.
    int checked = 0;
    for (int i = 0; i < source.size(); ++i) {
        const auto& b = source[i];
        for (const auto& face : b.faces) {
            const int axis = face.inward.x() ? 0 : face.inward.y() ? 1 : 2;
            const int x = (axis + 1) % 3, y = (axis + 2) % 3;
            for (float u = b.low[x] + .5f; u < b.high[x]; ++u) {
                for (float v = b.low[y] + .5f; v < b.high[y]; ++v) {
                    QVector3D p = face.vertices.first() - face.inward * .5f;
                    p[x] = u;
                    p[y] = v;
                    const bool blocked = std::any_of(source.cbegin(), source.cend(), [&](const auto& other) {
                        for (int k = 0; k < 3; ++k)
                            if (p[k] < other.low[k] || p[k] > other.high[k]) return false;
                        return true;
                    });
                    if (blocked) continue;
                    ++checked;
                    const auto& kept = output.brushes[i].faces;
                    ASSERT_TRUE(std::any_of(kept.cbegin(), kept.cend(), [&](const auto& f) {
                        if (f.inward != face.inward || f.distance != face.distance) return false;
                        auto a = f.vertices[0], c = f.vertices[2];
                        return std::min(a[x], c[x]) < u && u < std::max(a[x], c[x]) &&
                               std::min(a[y], c[y]) < v && v < std::max(a[y], c[y]);
                    })) << "brush " << i << " axis " << axis << " cell " << u << ", " << v;
                }
            }
        }
    }
    EXPECT_GT(checked, 0);
    std::cout << "exposed face cells checked " << checked << std::endl;
}

TEST(BrushMdl, BothTimingsRespectContactOptionsSplitAndUpdatedWorld) {
    for (int mode = 0; mode < 5; ++mode) {
        SCOPED_TRACE(mode);
        QTemporaryDir dir;
        BuildRequest req;
        req.project.root = dir.path();
        req.project.map = dir.filePath("room.map");
        req.project.wads = {dir.filePath("grid.wad")};
        req.toolDirectory = MOCK_DIR;
        ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
        ASSERT_TRUE(writeFile(req.project.map, header + "\"wad\" \"grid.wad\"\n}\n"));
        MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
        ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
        ASSERT_TRUE(draft.addBox({16, 0, 0}, {32, 16, 16}, "GRID"));
        ASSERT_TRUE(draft.addBox({0, 0, -16}, {32, 16, 0}, "GRID"));
        const auto original = draft.document().originalBytes();
        const BrushKeys keys{{0, 0}, {0, 1}};
        const bool split = mode >= 3;
        const MdlFaceOptions options{mode != 1, mode == 2 || mode == 4, true};
        const int expected[] = {20, 24, 16, 12, 10};
        const auto scene = BrushScene::build(draft);
        ASSERT_TRUE(convertBrushesToMdl(draft, scene, keys, dir.path(), "step", split, {},
                                        MdlTiming::OnBuild, options));
        const auto marked = draft.document().originalBytes();
        ASSERT_TRUE(writeFile(req.project.map, marked));
        MockAdapter mock;
        req.single = Stage::CSG;
        const auto delayed = build(req, mock);
        ASSERT_EQ(delayed.status, "succeeded");
        EXPECT_EQ(MapDocument::read(req.project.map).value().originalBytes(), marked);
        if (mode == 2) {
            // The floor has moved away since the marker was saved.
            ASSERT_TRUE(BrushSelection::transform(draft, BrushScene::build(draft), {{0, 0}}, {0, 0, -1}, 0, 1, 0, false));
            req.draft = BuildMapRevision::capture(draft);
            const auto moved = build(req, mock);
            ASSERT_EQ(moved.status, "succeeded");
            const auto model = mdl::open(moved.directory + "/models/gams/step.mdl");
            ASSERT_TRUE(model);
            EXPECT_EQ(model.value().parts.first().models.first().triangles.size(), 20);
            ASSERT_TRUE(draft.undo());
        }
        if (mode == 0) {
            auto legacy = marked;
            ASSERT_TRUE(legacy.contains("\"mdl_faces\" \"5\""));
            legacy.replace("\"mdl_faces\" \"5\"", "");
            ASSERT_TRUE(writeFile(req.project.map, legacy));
            const auto old = build(req, mock);
            ASSERT_EQ(old.status, "succeeded");
            const auto model = mdl::open(old.directory + "/models/gams/step.mdl");
            ASSERT_TRUE(model);
            EXPECT_EQ(model.value().parts.first().models.first().triangles.size(), 24);
            auto invalid = marked;
            invalid.replace("\"mdl_faces\" \"5\"", "\"mdl_faces\" \"8\"");
            ASSERT_TRUE(writeFile(req.project.map, invalid));
            EXPECT_EQ(build(req, mock).status, "failed");
            for (const auto* bad : {"\"mdl_split\" \"2\"", "\"mdl_split\" \"1\"\n\"mdl_split\" \"0\""}) {
                invalid = marked;
                invalid.replace("\"mdl_faces\" \"5\"", bad);
                ASSERT_TRUE(writeFile(req.project.map, invalid));
                EXPECT_EQ(build(req, mock).status, "failed");
            }
        }
        ASSERT_TRUE(draft.undo());
        ASSERT_EQ(draft.document().originalBytes(), original);
        EditorMaterials materials;
        ASSERT_TRUE(materials.load(req.project.wads).isEmpty());
        auto loader = [&](const QString& name) { return materials.originalImage(name); };
        const auto now = convertBrushesToMdl(draft, scene, keys, dir.path(), "step", split, loader,
                                              MdlTiming::Now, options);
        ASSERT_TRUE(now);
        ASSERT_EQ(now.value().size(), split ? 2 : 1);
        for (const auto& file : now.value()) {
            const auto model = mdl::open(file);
            ASSERT_TRUE(model);
            EXPECT_EQ(model.value().parts.first().models.first().triangles.size(), expected[mode]);
            const auto other = delayed.directory + "/models/gams/" + QFileInfo(file).fileName();
            ASSERT_TRUE(hashFile(other));
            EXPECT_EQ(hashFile(other).value(), hashFile(file).value());
        }
    }
}

TEST(BrushMdl, TouchingModelsReachBspPackageWithTheSameOptimizedMesh) {
    QTemporaryDir dir;
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("room.map");
    req.project.wads = {dir.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"), req.project.map));
    const auto tools = qEnvironmentVariable("GAMS_MDL_TEST_SDHLT");
    req.toolDirectory = tools.isEmpty() ? QString(MOCK_DIR) : tools;
    auto backend = adapterFor(tools.isEmpty() ? Family::Mock : Family::SDHLT);
    backend->architecture = ToolArchitecture::X64;
    req.options.threads = 2;
    req.embedTextures = false;
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    const int start = int(draft.document().entities().first().brushes.size());
    ASSERT_TRUE(draft.addBox({32, 32, 0}, {48, 48, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({48, 32, 0}, {64, 48, 16}, "GRID"));
    const BrushKeys keys{{0, start}, {0, start + 1}};
    const auto original = draft.document().originalBytes();
    EditorMaterials materials;
    ASSERT_TRUE(materials.load(req.project.wads).isEmpty());
    auto loader = [&](const QString& name) { return materials.originalImage(name); };
    const QString relative = "models/gams/bench.mdl";
    QString digest;
    for (auto timing : {MdlTiming::OnBuild, MdlTiming::Now}) {
        ASSERT_TRUE(convertBrushesToMdl(draft, BrushScene::build(draft), keys, dir.path(), "bench",
                                        false, loader, timing, {true, true, true}));
        req.draft = BuildMapRevision::capture(draft);
        const auto out = build(req, *backend);
        ASSERT_EQ(out.status, "succeeded");
        ASSERT_TRUE(out.packageFiles.contains(relative));
        const auto file = out.directory + "/package/" + relative;
        const auto model = mdl::open(file);
        ASSERT_TRUE(model);
        EXPECT_EQ(model.value().parts.first().models.first().triangles.size(), 16);
        if (!tools.isEmpty()) {
            const auto bsp = readBsp(out.directory + "/package/maps/level.bsp");
            ASSERT_TRUE(bsp);
            bool found = false;
            for (const auto& e : bsp.value().entityRecords)
                for (const auto& field : e.fields)
                    found |= field.key == "model" && field.value == relative;
            EXPECT_TRUE(found);
        }
        const auto hash = hashFile(file);
        ASSERT_TRUE(hash);
        if (digest.isEmpty()) digest = hash.value();
        EXPECT_EQ(hash.value(), digest);
        std::cout << "bench triangles 16 SHA-256 " << digest.toStdString() << std::endl;
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), original);
    }
}

TEST(BrushMdl, LargeSurfaceAndTiledUvLimits) {
    QTemporaryDir dir;
    for (int width : {8192, 32768, 65535, 65536}) {
        SCOPED_TRACE(width);
        MapDraft draft(MapDocument::parse(header + "}\n").value());
        const double x = -std::ceil(width / 2.);
        ASSERT_TRUE(draft.addBox({x, -32, 0}, {x + width, 32, 32}, "GRID"));
        auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(), 1);
        const auto path = QString::number(width) + ".mdl";
        auto result = makeBrushMdl({&scene.brushes.first()}, path, grid);
        if (width == 65536) {
            ASSERT_FALSE(result);
            EXPECT_TRUE(result.error().message.contains("16"));
            for (auto& f : scene.brushes.first().faces) {
                f.u *= .5f;
                f.v *= .5f;
            }
            result = makeBrushMdl({&scene.brushes.first()}, path, grid);
        }
        ASSERT_TRUE(result) << qPrintable(result.error().message);
        ASSERT_TRUE(writeFile(dir.filePath(path), result.value().bytes));
        const auto model = mdl::open(dir.filePath(path));
        ASSERT_TRUE(model);
        EXPECT_FLOAT_EQ(model.value().bounds.max.x() - model.value().bounds.min.x(), float(width));
        EXPECT_EQ(model.value().parts.first().models.first().triangles.size(), 12);
        std::cout << "width " << width << " scale " << (width == 65536 ? 2 : 1) << " bytes "
                  << result.value().bytes.size() << std::endl;
    }
}
TEST(BrushMdl, MeshPartsAndWholeFileBoundary) {
    QTemporaryDir dir;
    if (qEnvironmentVariableIsSet("GAMS_MDL_KEEP_QA")) {
        dir.setAutoRemove(false);
        std::cout << "Large model " << qPrintable(dir.filePath("large.mdl")) << std::endl;
    }
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    const auto original = BrushScene::build(draft).brushes.first();
    QList<SceneBrush> boxes;
    boxes.reserve(8193);
    QList<const SceneBrush*> selected;
    for (int i = 0; i < 8193; ++i) {
        auto b = original;
        const QVector3D delta((i % 128) * 32.f, (i / 128) * 32.f, 0);
        b.low += delta;
        b.high += delta;
        for (auto& face : b.faces)
            for (auto& v : face.vertices)
                v += delta;
        boxes.append(b);
        selected.append(&boxes.last());
        const int count = i + 1;
        if (count != 256 && count != 257 && count != 8192 && count != 8193)
            continue;
        const auto result = makeBrushMdl(selected, "large.mdl", grid);
        if (count == 8193) {
            ASSERT_FALSE(result);
            EXPECT_TRUE(result.error().message.contains("32"));
            continue;
        }
        ASSERT_TRUE(result) << qPrintable(result.error().message);
        const auto& out = result.value();
        EXPECT_EQ(out.parts, (count + 255) / 256);
        ASSERT_TRUE(writeFile(dir.filePath("large.mdl"), out.bytes));
        const auto model = mdl::open(dir.filePath("large.mdl"));
        ASSERT_TRUE(model) << qPrintable(model.error().message);
        int vertices = 0, triangles = 0;
        for (const auto& part : model.value().parts) {
            ASSERT_EQ(part.models.size(), 1);
            const auto& sub = part.models.first();
            EXPECT_LE(sub.vertices.size(), 2048);
            vertices += int(sub.vertices.size());
            triangles += int(sub.triangles.size());
        }
        EXPECT_EQ(vertices, 8 * count);
        EXPECT_EQ(triangles, 12 * count);
        std::cout << "boxes " << count << " parts " << out.parts << " vertices " << vertices << " triangles "
                  << triangles << " bytes " << out.bytes.size() << std::endl;
    }
}
TEST(BrushMdl, WedgeRetainsWorldUvsAndFacingAcrossTwoMaterials) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge, {64, 16, 0}, {96, 32, 48}, 0, 4, "GRID"));
    ASSERT_TRUE(draft.paintFace(0, 0, 0, "WOOD"));
    const auto scene = BrushScene::build(draft);
    const auto& brush = scene.brushes.first();
    auto result = makeBrushMdl({&brush}, "wedge.mdl", grid);
    ASSERT_TRUE(result);
    const auto path = dir.filePath("wedge.mdl");
    ASSERT_TRUE(writeFile(path, result.value().bytes));
    const auto model = mdl::open(path);
    ASSERT_TRUE(model);
    ASSERT_EQ(model.value().textures.size(), 2);
    const auto& part = model.value().parts.first().models.first();
    ASSERT_EQ(part.triangles.size(), 8);
    for (const auto& tri : part.triangles) {
        QVector3D p[3];
        for (int k = 0; k < 3; ++k)
            p[k] = part.vertices[tri.corners[k].vertex] + result.value().origin;
        const auto n = QVector3D::normal(p[0], p[1], p[2]);
        const auto found = std::find_if(brush.faces.cbegin(), brush.faces.cend(), [&](const auto& f) {
            return QVector3D::dotProduct(n, f.inward) > .999f &&
                   std::abs(QVector3D::dotProduct(p[0], f.inward) - f.distance) < .01f;
        });
        ASSERT_NE(found, brush.faces.cend());
        EXPECT_EQ(model.value().textures[tri.skinRef].name, found->texture + ".bmp");
        for (int k = 0; k < 3; ++k) {
            EXPECT_EQ(tri.corners[k].s, std::round(QVector3D::dotProduct(p[k], found->u) + found->shift.x()));
            EXPECT_EQ(tri.corners[k].t, std::round(QVector3D::dotProduct(p[k], found->v) + found->shift.y()));
        }
    }
}
TEST(BrushMdl, IndexedTexturesAndLimits) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    auto b = BrushScene::build(draft).brushes.first();
    const auto face = b.faces.first();
    b.faces.clear();
    for (int i = 0; i < 100; ++i) {
        b.faces.append(face);
        b.faces.last().texture = QString("T%1").arg(i);
    }
    b.faces.last().texture = "{MASK";
    const auto result = makeBrushMdl({&b}, "many.mdl", grid);
    ASSERT_TRUE(result);
    const auto path = dir.filePath("many.mdl");
    ASSERT_TRUE(writeFile(path, result.value().bytes));
    const auto model = mdl::open(path);
    ASSERT_TRUE(model);
    ASSERT_EQ(model.value().textures.size(), 100);
    EXPECT_EQ(model.value().textures.first().image, grid("T0"));
    EXPECT_EQ(qAlpha(model.value().textures.last().image.color(255)), 0);
    b.faces.append(face);
    EXPECT_FALSE(makeBrushMdl({&b}, "many.mdl", grid));
    b.faces.resize(16);
    auto big = [image = pixels(1024)](const QString&) { return image; };
    const auto full = makeBrushMdl({&b}, "big.mdl", big);
    ASSERT_TRUE(full);
    ASSERT_TRUE(writeFile(dir.filePath("big.mdl"), full.value().bytes));
    ASSERT_TRUE(mdl::open(dir.filePath("big.mdl")));
    std::cout << "16 x 1024x1024 bytes " << full.value().bytes.size() << std::endl;
    b.faces.append(face);
    EXPECT_FALSE(makeBrushMdl({&b}, "big.mdl", big));
}
TEST(BrushMdl, SameMapCombinedAndSeparateUndoAndBspDelivery) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    if (qEnvironmentVariableIsSet("GAMS_MDL_KEEP_QA")) {
        dir.setAutoRemove(false);
        std::cout << "QA output " << qPrintable(dir.path()) << std::endl;
    }
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("source.map");
    req.project.wads = {dir.filePath("grid.wad")};
    const auto tools = qEnvironmentVariable("GAMS_MDL_TEST_SDHLT");
    req.toolDirectory = tools.isEmpty() ? QString(MOCK_DIR) : tools;
    req.options.threads = 2;
    ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"), req.project.map));
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    const auto existing = int(draft.document().entities().first().brushes.size());
    const auto firstModel = int(draft.document().entities().size());
    BrushKeys keys;
    const int count = qBound(128, qEnvironmentVariableIntValue("GAMS_MDL_COUNT"), 1024);
    QList<LayoutPiece> pieces;
    for (int i = 0; i < count; ++i) {
        const double x = (i % 16) * 15 - 120;
        const double z = (i / 128) * 12 + 16;
        pieces.append(
            {BrushPrimitive::Block, {x, (i / 16 % 8) * 15. - 60, z}, {x + 8, (i / 16 % 8) * 15. - 52, z + 8}});
        if (pieces.size() == 32 || i + 1 == count) {
            ASSERT_TRUE(draft.addLayout(pieces, "GRID"));
            pieces.clear();
        }
        keys.insert({draft.entityIdAt(0), existing + i});
    }
    const auto before = draft.document().originalBytes();
    const auto scene = BrushScene::build(draft);
    EditorMaterials materials;
    ASSERT_TRUE(materials.load(req.project.wads).isEmpty());
    materials.setBrightness(150);
    auto loader = [&](const QString& name) { return materials.originalImage(name); };
    for (const bool separate : {false, true}) {
        auto backend = adapterFor(tools.isEmpty() ? Family::Mock : Family::SDHLT);
        backend->architecture = ToolArchitecture::X64;
        req.embedTextures = false;
        const auto marked = convertBrushesToMdl(draft, scene, keys, dir.path(), "parts", separate, {},
                                               MdlTiming::OnBuild);
        ASSERT_TRUE(marked) << qPrintable(marked.error().message);
        const auto editable = draft.document().originalBytes();
        EXPECT_EQ(BrushScene::build(draft).brushes.size(), scene.brushes.size());
        req.draft = BuildMapRevision::capture(draft);
        const auto delayed = build(req, *backend);
        QFile delayedLog(delayed.directory + "/build.log");
        ASSERT_TRUE(delayedLog.open(QIODevice::ReadOnly));
        ASSERT_EQ(delayed.status, "succeeded") << delayedLog.readAll().toStdString();
        EXPECT_EQ(MapDocument::read(delayed.directory + "/snapshot/level.map").value().originalBytes(), editable);
        EXPECT_EQ(draft.document().originalBytes(), editable);
        EXPECT_FALSE(QFileInfo::exists(dir.filePath("models/gams/" + marked.value().first())));
        ASSERT_TRUE(draft.undo());
        ASSERT_EQ(draft.document().originalBytes(), before);
        const auto files = convertBrushesToMdl(draft, scene, keys, dir.path(), "parts", separate, loader);
        ASSERT_TRUE(files) << qPrintable(files.error().message);
        const int n = separate ? count : 1;
        ASSERT_EQ(files.value().size(), n);
        EXPECT_EQ(draft.document().entities().first().brushes.size(), existing);
        if (count == 128)
            EXPECT_EQ(draft.firstValue(draft.entityIdAt(firstModel), "origin"),
                      separate ? "-116 -56 20" : "-3.5 -3.5 20");
        MapModels preview;
        preview.refresh(draft, BrushScene::build(draft).points);
        const auto report = preview.loadReport();
        EXPECT_EQ(report.unresolved, 0);
        EXPECT_EQ(report.triangles, count * 12);
        EXPECT_EQ(report.rows.size(), n);
        req.draft = BuildMapRevision::capture(draft);
        const auto output = build(req, *backend);
        QFile log(output.directory + "/build.log");
        ASSERT_TRUE(log.open(QIODevice::ReadOnly));
        ASSERT_EQ(output.status, "succeeded") << log.readAll().toStdString();
        if (!tools.isEmpty()) {
            for (const auto* result : {&output, &delayed}) {
                auto bsp = readBsp(result->directory + "/package/maps/level.bsp");
                ASSERT_TRUE(bsp);
                QSet<QString> refs;
                for (const auto& entity : bsp.value().entityRecords)
                    for (const auto& field : entity.fields)
                        if (field.key == "model" && field.value.startsWith("models/gams/"))
                            refs.insert(field.value);
                EXPECT_EQ(refs.size(), n);
                for (const auto& ref : refs)
                    EXPECT_TRUE(result->packageFiles.contains(ref));
                std::cout << "SDHLT BSP has " << refs.size() << " unique generated MDL paths" << std::endl;
            }
        }
        for (const auto& file : files.value()) {
            const auto target = QDir(dir.path()).relativeFilePath(file);
            ASSERT_TRUE(output.packageFiles.contains(target));
            const auto delivered = QDir(output.directory).filePath("package/" + target);
            ASSERT_TRUE(mdl::open(delivered));
            ASSERT_EQ(hashFile(delivered).value(), hashFile(file).value());
            const auto other = hashFile(delayed.directory + "/package/" + target);
            ASSERT_TRUE(other);
            EXPECT_EQ(other.value(), hashFile(file).value());
        }
        EXPECT_FALSE(output.packageFiles.contains("models/gams/parts.mdl") && separate);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), before);
        ASSERT_TRUE(draft.redo());
        ASSERT_TRUE(draft.undo());
        EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "parts", separate, loader));
        EXPECT_EQ(draft.document().originalBytes(), before);
    }
}
TEST(BrushMdl, DeferredSurvivesUndoSaveAndStagedBuildWithImmediateModels) {
    QTemporaryDir dir;
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("test.map");
    req.project.wads = {dir.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
    req.toolDirectory = MOCK_DIR;
    ASSERT_TRUE(writeFile(req.project.map, header + "\"wad\" \"grid.wad\"\n}\n"));
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "GRID"));
    const auto original = draft.document().originalBytes();
    ASSERT_TRUE(convertBrushesToMdl(draft, BrushScene::build(draft), {{0,0}}, dir.path(), "late", false,
                                    {}, MdlTiming::OnBuild));
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("models")));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), original);
    ASSERT_TRUE(draft.redo());
    const int marker = draft.entityIdAt(1);
    ASSERT_EQ(draft.firstValue(marker, "classname"), "gams_mdl");
    ASSERT_TRUE(BrushSelection::transform(draft, BrushScene::build(draft), {{marker, 0}}, {64, 0, 0}, 0, 1, 0, false));
    auto scene = BrushScene::build(draft);
    EXPECT_FALSE(convertBrushesToMdl(draft, scene, {{0,0}}, dir.path(), "LATE", false, grid));
    ASSERT_TRUE(convertBrushesToMdl(draft, scene, {{0,0}}, dir.path(), "early", false, grid));
    const auto saved = draft.document().originalBytes();
    ASSERT_TRUE(writeFile(req.project.map, saved));
    MockAdapter mock;
    req.single = Stage::CSG;
    const auto csg = build(req, mock);
    ASSERT_EQ(csg.status, "succeeded");
    EXPECT_FALSE(QFileInfo::exists(csg.directory + "/package"));
    EXPECT_TRUE(mdl::open(csg.directory + "/models/gams/late.mdl"));
    const auto staged = MapDocument::read(csg.directory + "/level.map");
    ASSERT_TRUE(staged);
    EXPECT_FALSE(staged.value().originalBytes().contains("gams_mdl"));
    EXPECT_TRUE(staged.value().originalBytes().contains("\"origin\" \"72 8 8\""));
    req.single = Stage::BSP;
    req.seedDirectory = csg.directory;
    const auto bsp = build(req, mock);
    ASSERT_EQ(bsp.status, "succeeded");
    EXPECT_TRUE(mdl::open(bsp.directory + "/package/models/gams/early.mdl"));
    EXPECT_TRUE(mdl::open(bsp.directory + "/package/models/gams/late.mdl"));
    EXPECT_EQ(MapDocument::read(req.project.map).value().originalBytes(), saved);

    // Reopen and convert a pending group now under its original name.
    MapDraft reopened(MapDocument::read(req.project.map).value(), req.project.map);
    ASSERT_TRUE(convertBrushesToMdl(reopened, BrushScene::build(reopened), {{reopened.entityIdAt(1), 0}},
                                    dir.path(), "late", false, grid));
    EXPECT_FALSE(reopened.document().originalBytes().contains("gams_mdl"));
    ASSERT_TRUE(writeFile(req.project.map, reopened.document().originalBytes()));

    // The earlier build must still use its marked source and frozen WAD.
    QFile manifestFile(csg.directory + "/manifest.json");
    ASSERT_TRUE(manifestFile.open(QIODevice::ReadOnly));
    const auto manifest = QJsonDocument::fromJson(manifestFile.readAll()).object();
    EXPECT_EQ(manifest["deferred_models"].toInt(), 1);
    req.single = Stage::CSG;
    req.seedDirectory.clear();
    req.snapshotBuild = csg.directory;
    req.expectedSnapshotId = manifest["snapshot_id"].toString();
    req.expectedStages = manifest["stages"].toArray();
    const auto replay = build(req, mock);
    ASSERT_EQ(replay.status, "succeeded");
    EXPECT_EQ(hashFile(replay.directory + "/models/gams/late.mdl").value(),
              hashFile(csg.directory + "/models/gams/late.mdl").value());
}
TEST(BrushMdl, DeferredRejectsInvalidNamesAndMissingTexturesAsOneBatch) {
    QTemporaryDir dir;
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("test.map");
    req.project.wads = {dir.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
    req.toolDirectory = MOCK_DIR;
    MapDraft draft(MapDocument::parse(header + "\"wad\" \"grid.wad\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,0},{16,16,16},"GRID"));
    ASSERT_TRUE(draft.addBox({32,0,0},{48,16,16},"MISSING"));
    ASSERT_TRUE(convertBrushesToMdl(draft, BrushScene::build(draft), {{0,0},{0,1}}, dir.path(), "parts",
                                    true, {}, MdlTiming::OnBuild));
    MockAdapter mock;
    for (const auto* name : {"../escape", "PARTS_001", "parts_002"}) {
        auto saved = draft.document().originalBytes();
        saved.replace("parts_002", name);
        ASSERT_TRUE(writeFile(req.project.map, saved));
        const auto failed = build(req, mock);
        EXPECT_EQ(failed.status, "failed");
        EXPECT_FALSE(QFileInfo::exists(failed.directory + "/package"));
        EXPECT_FALSE(QFileInfo::exists(failed.directory + "/models"));
        EXPECT_EQ(MapDocument::read(req.project.map).value().originalBytes(), saved);
        QFile log(failed.directory + "/build.log");
        ASSERT_TRUE(log.open(QIODevice::ReadOnly));
        EXPECT_TRUE(log.readAll().contains(name == QByteArray("parts_002") ? "MISSING" : "MDL"));
    }
}
TEST(BrushMdl, CsgOnlyAndFailedBspDoNotPublishModels) {
    QTemporaryDir dir;
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("draft.map");
    req.project.assetRoots = {dir.filePath("elsewhere")};
    req.toolDirectory = MOCK_DIR;
    ASSERT_TRUE(writeFile(req.project.map, header + "}\n"));
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    ASSERT_TRUE(draft.addBox({0,0,0},{16,16,16},"GRID"));
    auto files = convertBrushesToMdl(draft, BrushScene::build(draft), {{0,0}}, dir.path(), "sample", false, grid);
    ASSERT_TRUE(files);
    req.draft = BuildMapRevision::capture(draft);
    req.single = Stage::CSG;
    MockAdapter mock;
    const auto csg = build(req, mock);
    ASSERT_EQ(csg.status, "succeeded");
    EXPECT_FALSE(QFileInfo::exists(csg.directory + "/package"));
    req.single = Stage::BSP;
    req.seedDirectory = csg.directory;
    req.programs[Stage::BSP] = dir.filePath("missing.exe");
    const auto failed = build(req, mock);
    EXPECT_EQ(failed.status, "failed");
    EXPECT_FALSE(QFileInfo::exists(failed.directory + "/package"));
    EXPECT_TRUE(mdl::open(files.value().first()));
    req.programs.clear();
    const auto bsp = build(req, mock);
    ASSERT_EQ(bsp.status, "succeeded");
    EXPECT_TRUE(mdl::open(bsp.directory + "/package/models/gams/sample.mdl"));
}
TEST(BrushMdl, RejectsMissingMaterialUnsafeNameAndStaleSelectionWithoutPartialWrites) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "MISSING"));
    const auto scene = BrushScene::build(draft);
    const BrushKeys keys{{0, 0}, {0, 1}};
    const auto rev = draft.revision();
    EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "../outside", true, grid));
    EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "valid", true,
                                     [](const QString& key) { return key == "GRID" ? grid(key) : QImage{}; }));
    EXPECT_EQ(draft.revision(), rev);
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("models/gams/valid_001.mdl")));
    ASSERT_TRUE(draft.paintBrush(0, 1, "GRID"));
    EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "valid", true, grid));
}
TEST(BrushMdl, RightClickConvertsInProjectWithoutTouchingSource) {
    QTemporaryDir dir;
    Project project;
    project.root = dir.path();
    project.map = dir.filePath("test.map");
    project.wads = {dir.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(gridWad, project.wads.first()));
    const auto original = header + "\"wad\" \"grid.wad\"\n}\n";
    ASSERT_TRUE(writeFile(project.map, original));
    Window window;
    window.show();
    ASSERT_TRUE(window.createProject(project));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor->hasMaterial("GRID"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-48, -48, 0}, {48, 48, 96}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    QApplication::processEvents();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto convertFromMenu = [&](bool delayed) {
        QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
        auto* menu = editor->findChild<QMenu*>("selectionContextMenu");
        ASSERT_TRUE(menu);
        auto* convert = menu->findChild<QAction*>("convertBrushesToMdl");
        ASSERT_TRUE(convert && convert->isEnabled());
        menu->hide();
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto close = qScopeGuard([&] {
                if (dialog->isVisible())
                    dialog->reject();
            });
            ASSERT_EQ(dialog->objectName(), "brushMdlDialog");
            auto* now = dialog->findChild<QRadioButton*>("brushMdlNow");
            auto* later = dialog->findChild<QRadioButton*>("brushMdlOnBuild");
            ASSERT_TRUE(now && later && now->isChecked() && !later->isChecked());
            auto* inside = dialog->findChild<QCheckBox*>("brushMdlInternal");
            auto* world = dialog->findChild<QCheckBox*>("brushMdlWorld");
            ASSERT_TRUE(inside);
            auto* partial = dialog->findChild<QCheckBox*>("brushMdlPartial");
            ASSERT_TRUE(partial && partial->isChecked() && partial->isEnabled());
            inside->click();
            EXPECT_FALSE(partial->isEnabled());
            inside->click();
            EXPECT_TRUE(partial->isEnabled());
            auto* skip = dialog->findChild<QCheckBox*>("brushMdlSkipNull");
            auto* show = dialog->findChild<QCheckBox*>("brushMdlShowStats");
            auto* stats = dialog->findChild<QLabel*>("brushMdlStats");
            ASSERT_TRUE(inside && world && skip && show && stats);
            EXPECT_TRUE(inside->isChecked() && !world->isChecked() && skip->isChecked());
            EXPECT_TRUE(show->isChecked() && stats->text().contains("12 → 12"));
            show->click();
            EXPECT_TRUE(stats->isHidden());
            show->click();
            EXPECT_TRUE(stats->isVisible());
            if (delayed) later->click();
            EXPECT_EQ(now->isChecked(), !delayed);
            dialog->findChild<QLineEdit*>("brushMdlName")->setText("lamp");
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            EXPECT_EQ(dialog->result(), QDialog::Accepted);
        });
        convert->trigger();
    };
    ASSERT_NO_FATAL_FAILURE(convertFromMenu(true));
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1), "mdl_name"), "lamp");
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("models/gams/lamp.mdl")));
    EXPECT_EQ(editor->brushScene().brushes.size(), 1);
    editor->undo(false);
    QApplication::processEvents();
    ASSERT_NO_FATAL_FAILURE(convertFromMenu(false));
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1), "model"), "models/gams/lamp.mdl");
    ASSERT_TRUE(mdl::open(dir.filePath("models/gams/lamp.mdl")));
    QApplication::processEvents();
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(editor->selectedEntity(), draft.entityIdAt(1));
    editor->undo(false);
    EXPECT_EQ(editor->brushScene().brushes.size(), 1);
    EXPECT_TRUE(QFileInfo::exists(dir.filePath("models/gams/lamp.mdl")));
    EXPECT_EQ(MapDocument::read(project.map).value().originalBytes(), original);
}
} // namespace
} // namespace gams
