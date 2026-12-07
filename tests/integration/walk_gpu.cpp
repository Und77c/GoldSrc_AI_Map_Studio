#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/map_models.h"
#include "apps/desktop/walk_lighting.h"
#include <gtest/gtest.h>
namespace gams {
namespace {
class BrushRendererTest : public ::testing::TestWithParam<BrushApi> {};
INSTANTIATE_TEST_SUITE_P(Hardware, BrushRendererTest, ::testing::ValuesIn(rendererCandidates(ViewRenderer::Automatic)),
                         [](const ::testing::TestParamInfo<BrushApi>& p) {
    return p.param == BrushApi::OpenGL ? "OpenGL" : "Direct3D11";
});

TEST_P(BrushRendererTest, DepthOrientationMaskAndLightmapMatchAcrossFrames) {
    WalkGpu gpu(GetParam());
    const QSize size(96, 64);
    QImage image(size, QImage::Format_RGB32);
    QList<float> depth(size.width() * size.height());
    QImage texture(2, 2, QImage::Format_ARGB32);
    texture.fill(qRgb(200, 100, 60));
    WalkLightmap light{0, 0, 1, 1, 2, 2, QVector<QVector3D>(4, QVector3D(.5f, 1, .5f))};
    const QList<WalkViewVertex> polygon{{{-8, 0, 8}, {.3, .3}, {}},
                                        {{8, 0, 8}, {.3, .3}, {}},
                                        {{8, 8, 8}, {.3, .3}, {}},
                                        {{-8, 8, 8}, {.3, .3}, {}}};
    for (int frame = 0; frame < 3; ++frame) {
        if (!gpu.begin(size, .5, false, true)) {
            if (frame == 0)
                GTEST_SKIP() << "Requested hardware backend unavailable";
            FAIL() << "Lost renderer";
        }
        if (frame == 1)
            light.colors.fill({1, .5f, 1});
        if (frame == 2)
            texture.fill(qRgba(200, 100, 60, 0));
        gpu.face(polygon, {0, 0, 0}, &texture, 0, 1, &light, false);
        ASSERT_TRUE(gpu.resolve(image, depth));
        EXPECT_NEAR(depth[12 * 96 + 44], frame == 2 ? 0 : 1. / 8, 1e-6);
        EXPECT_EQ(image.pixelColor(44, 12), frame == 2 ? QColor(28, 34, 41)
                                            : frame    ? QColor(200, 50, 60)
                                                       : QColor(100, 100, 30));
        EXPECT_EQ(depth[50 * 96 + 44], 0);
        EXPECT_EQ(image.pixelColor(44, 50), QColor(28, 34, 41));
    }
}
TEST_P(BrushRendererTest, OpaqueModelInstancesShareDepthAndReturnVisibleEntityIds) {
    auto mesh = std::make_shared<mdl::Model>();
    mesh->bones.append(mdl::Bone{});
    mesh->bones[0].parent = -1;
    mesh->boneOrder = {0};
    mdl::PartModel part;
    part.vertices = {{-4,-4,0}, {4,-4,0}, {0,4,0}};
    part.bones = {0,0,0};
    mdl::Triangle tri{};
    tri.corners = {{{0,0,0}, {1,0,0}, {2,0,0}}};
    part.triangles.append(tri);
    mesh->parts.append({"body", {part}});
    mesh->skins = {{0}, {1}};
    QImage solid(1,1,QImage::Format_ARGB32), hole(1,1,QImage::Format_ARGB32);
    solid.fill(qRgb(30,120,210));
    hole.fill(Qt::transparent);
    mesh->textures = {{"opaque",0,solid}, {"hole",0,hole}};

    WalkGpu gpu(GetParam());
    MapModel rear, front;
    rear.mesh = front.mesh = mesh;
    rear.transform.translate(0,0,12);
    front.transform.translate(0,0,8);
    const QSize size(64,64);
    QImage image(size, QImage::Format_RGB32), ids(size, QImage::Format_ARGB32);
    QList<float> depth(64*64);
    EditorCamera camera;
    camera.farClip = 64;
    for (int frame = 0; frame < 3; ++frame) {
        if (!gpu.begin(size, .5f, false, true)) {
            if (!frame) GTEST_SKIP() << "Requested hardware backend unavailable";
            FAIL() << "Lost renderer";
        }
        front.skin = frame == 1 ? 1 : 0;
        camera.farClip = frame == 2 ? 7 : 64;
        gpu.model(front, camera, {}, RenderStyle::Textured, 0x123456, true);
        gpu.model(rear, camera, {}, RenderStyle::Textured, 22, false);
        ASSERT_TRUE(gpu.resolve(image, depth, &ids));
        EXPECT_EQ(ids.pixel(32,32), frame == 0 ? 0x123457u : frame == 1 ? 23u : 0u);
        EXPECT_EQ(image.pixelColor(32,32), frame == 0 ? QColor(180,40,70) :
                                           frame == 1 ? QColor(30,120,210) : QColor(28,34,41));
        EXPECT_NEAR(depth[32*64+32], frame == 0 ? 1./8 : frame == 1 ? 1./12 : 0, 1e-6);
        EXPECT_EQ(ids.pixel(0,0), 0u);
    }
}
TEST_P(BrushRendererTest, RequestsSoftwareForWireframe) {
    WalkGpu gpu(GetParam());
    EditorCamera camera;
    auto draw = [&](RenderStyle style) {
        return renderMapGpu(gpu, {}, camera, {32, 32}, {}, -1, -1, {}, {}, style, false);
    };
    EXPECT_TRUE(draw(RenderStyle::Wireframe).isNull());
}
TEST_P(BrushRendererTest, DynamicSkyKeepsOpaqueWallsOnGpuAndRespectsTheirDepth) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    auto scene = BrushScene::build(MapDraft(map.value()));
    scene.points.clear();
    for (auto& solid : scene.brushes)
        if (solid.low.x() > 0)
            for (auto& face : solid.faces) face.texture = "sky";
    EditorCamera camera{{0, 0, 64}, 0, 0};
    camera.focalRatio = .5f;
    const QSize size(160, 140);
    WalkGpu gpu(GetParam());
    auto draw = [&] {
        return renderMapGpu(gpu, scene, camera, size, {}, -1, -1, {}, {}, RenderStyle::Flat, false);
    };
    const auto plain = draw();
    if (plain.isNull()) GTEST_SKIP() << "Requested hardware backend unavailable";
    for (bool cache : {false, true}) {
        camera.cacheStaticBrushes = cache;
        for (bool sky : {true, true, false}) {
            camera.dynamicSky = sky;
            camera.skySeconds += 2;
            const auto expected = renderMap(scene, camera, size, {}, -1, -1, 0, {}, {}, RenderStyle::Flat, false);
            const auto actual = draw();
            ASSERT_FALSE(actual.isNull());
            EXPECT_EQ(actual.pixel(80, 70), sky ? expected.pixel(80, 70) : plain.pixel(80, 70));
            EXPECT_EQ(actual.pixel(80, 132), plain.pixel(80, 132));
            EXPECT_EQ(actual.pixel(80, 70) != plain.pixel(80, 70), sky);
            if (cache) EXPECT_GT(gpu.staticBufferBytes(), 0);
        }
    }
}
TEST_P(BrushRendererTest, LargeNearClippedSkyStaysBehindOpaqueFloor) {
    BrushScene scene;
    auto addSquare = [&](float offset, float z, QString texture) {
        SceneBrush solid{0, int(scene.brushes.size())};
        const float lo = offset - 8192, hi = offset + 8192;
        solid.low = {lo, lo, z};
        solid.high = {hi, hi, z};
        BrushSurface face;
        face.inward = {0, 0, -1};
        face.distance = -z;
        face.vertices = {{hi,lo,z}, {lo,lo,z}, {lo,hi,z}, {hi,hi,z}};
        face.texture = texture;
        solid.faces.append(face);
        scene.brushes.append(solid);
    };
    addSquare(0, -4628, "FLOOR");
    addSquare(-3, -8192, "SKY");
    EditorCamera camera{{-1000,1700,-3750}, 303.57f, -7.26f};
    camera.dynamicSky = true;
    QImage red(1, 1, QImage::Format_RGB32);
    red.fill(Qt::red);
    const QHash<QString, QImage> textures{{"FLOOR", red}};
    const QSize size(480, 228);
    // Every ray through this rectangle hits the floor before the sky.
    QImage floorPatch(240, 18, QImage::Format_RGB32);
    floorPatch.fill(Qt::red);
    const QRect sample(QPoint(230, 187), floorPatch.size());
    const auto cpu = renderMap(scene, camera, size, textures, -1, -1, 0, {}, {}, RenderStyle::Textured, false);
    EXPECT_EQ(cpu.copy(sample), floorPatch);
    WalkGpu gpu(GetParam());
    const auto hybrid = renderMapGpu(gpu, scene, camera, size, textures, -1, -1, {}, {}, RenderStyle::Textured, false);
    if (hybrid.isNull()) GTEST_SKIP() << "Requested hardware backend unavailable";
    EXPECT_EQ(hybrid.copy(sample), floorPatch);
}
TEST_P(BrushRendererTest, WorldAndUvGridsMatchSoftwareWhileTurning) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    auto scene = BrushScene::build(MapDraft(map.value()));
    scene.points.clear();
    for (auto& solid : scene.brushes)
        for (auto& surface : solid.faces)
            surface.shift += QPointF(5.25, -3.75);
    EditorCamera camera{{3, -7, 57}, 0, -4};
    WalkGpu gpu(GetParam());
    const QSize size(241, 159);
    if (renderMapGpu(gpu, scene, camera, size, {}, -1, -1, {}, {}, RenderStyle::Flat, false).isNull())
        GTEST_SKIP() << "Requested hardware backend unavailable";
    for (float yaw : {3.f, 27.f}) {
        camera.yaw = yaw;
        for (int mode : {1, 2, 3, 0}) {
            SCOPED_TRACE(::testing::Message() << "yaw=" << yaw << ", mode=" << mode);
            camera.gridStep = (mode & 1) ? 32 : 0;
            camera.uvGrid = mode & 2;
            const auto actual = renderMapGpu(gpu, scene, camera, size, {}, -1, -1, {}, {},
                                             RenderStyle::Flat, false);
            ASSERT_FALSE(actual.isNull());
            const auto reference = renderMap(scene, camera, size, {}, -1, -1, 0, {}, {}, RenderStyle::Flat, false);
            for (QRgb gridColor : {qRgb(82, 210, 220), qRgb(245, 58, 44), qRgb(77, 238, 68)}) {
                int expected = 0, differences = 0;
                for (int y = 0; y < size.height(); ++y)
                    for (int x = 0; x < size.width(); ++x) {
                        const bool onLine = reference.pixel(x, y) == gridColor;
                        expected += onLine;
                        differences += onLine != (actual.pixel(x, y) == gridColor);
                    }
                const bool enabled = gridColor == qRgb(82, 210, 220) ? camera.gridStep > 0 : camera.uvGrid;
                if (enabled) EXPECT_GT(expected, 100);
                // Hardware and software coverage can differ at triangle and grid-line boundaries.
                EXPECT_LE(differences, expected / 100 + 2);
            }
        }
    }
}
TEST_P(BrushRendererTest, ToolFacesBlendBackToFrontAndRemainPickable) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    ASSERT_TRUE(draft.addBox({24,-12,-12}, {28,12,12}, "WALL"));
    ASSERT_TRUE(draft.addBox({64,-40,-40}, {68,40,40}, "WALL"));
    ASSERT_TRUE(draft.addBox({40,-24,-24}, {44,24,24}, "AAATRIGGER"));
    auto scene = BrushScene::build(draft);
    for (auto& face : scene.brushes[0].faces)
        if (face.inward.x() > .99f) face.texture = "clip";
    QHash<QString,QImage> textures;
    for (const auto& [name, color] : {std::pair{"CLIP", Qt::red}, {"AAATRIGGER", Qt::blue}, {"WALL", Qt::green}}) {
        QImage tile(2,2,QImage::Format_ARGB32);
        tile.fill(color);
        textures.insert(name, tile);
    }
    EditorCamera camera{{0,0,0}, 0, 0};
    const QSize size(96,64);
    const QPoint pixel(49,30);
    const auto style = RenderStyle::Textured;
    WalkGpu gpu(GetParam());
    for (bool hardware : {false, true}) {
        for (bool cache : {false, true}) {
            camera.cacheStaticBrushes = cache;
            for (bool transparent : {false, true, true, false}) {
                camera.transparentToolTextures = transparent;
                auto frame = hardware ? renderMapGpu(gpu, scene, camera, size, textures, -1,-1, {},{}, style,false)
                                      : renderMap(scene, camera, size, textures, -1,-1, 0, {},{}, style,false);
                if (hardware && frame.isNull() && !cache && !transparent) GTEST_SKIP() << "GPU unavailable";
                ASSERT_FALSE(frame.isNull());
                EXPECT_EQ(frame.pixel(pixel), transparent ? qRgb(128,63,63) : qRgb(255,0,0));
            }
        }
    }
    camera.transparentToolTextures = true;
    const auto hit = pickMapSurface(scene, camera, size, pixel, textures, 0, style);
    ASSERT_TRUE(hit);
    EXPECT_EQ(hit->brush, scene.brushes[0].index);
    auto filtered = renderMap(scene, camera, size, textures, -1,-1, ClipGroup | TriggerGroup, {},{}, style,false);
    EXPECT_EQ(filtered.pixel(pixel), qRgb(0,255,0));
}
TEST_P(BrushRendererTest, StaticBrushBufferTracksViewSceneMaterialsAndEditing) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    auto scene = BrushScene::build(MapDraft(map.value()));
    scene.points = {{7, {55, 0, 55}, "info_target"}};
    const QSize size(209, 131);
    EditorCamera camera{{1, 2, 55}, 0, -3};
    camera.gridStep = 32;
    QImage tex(8, 8, QImage::Format_ARGB32);
    tex.fill(Qt::magenta);
    tex.setPixel(1, 2, qRgba(0, 0, 0, 0));
    QHash<QString, QImage> textures{{"GRID", tex}};
    WalkGpu cached(GetParam()), streamed(GetParam());
    QImage ids;
    camera.pointIds = &ids;
    auto draw = [&](WalkGpu& gpu, bool enable, int brush) {
        camera.cacheStaticBrushes = enable;
        return renderMapGpu(gpu, scene, camera, size, textures, 0, brush, {}, {}, RenderStyle::Textured, true);
    };
    if (draw(streamed, false, -1).isNull()) GTEST_SKIP() << "Requested hardware backend unavailable";
    auto compare = [&](int brush = -1) {
        const auto expected = draw(streamed, false, brush);
        const auto expectedIds = ids;
        const auto actual = draw(cached, true, brush);
        ASSERT_EQ(actual.size(), size);
        EXPECT_EQ(expectedIds, ids);
        int differences = 0;
        for (int y = 0; y < size.height(); ++y)
            for (int x = 0; x < size.width(); ++x)
                differences += actual.pixel(x, y) != expected.pixel(x, y);
        EXPECT_LT(differences, size.width() * size.height() / 100);
    };
    compare();
    EXPECT_GT(cached.staticBufferBytes(), 0);
    ASSERT_TRUE(cached.begin(size, camera.focalRatio, false, true, camera.gridStep));
    EXPECT_EQ(cached.prepareStaticBrushes(scene, camera, textures, RenderStyle::Textured, 0),
              WalkGpu::BrushPass::Reuse);
    QImage readback(size, QImage::Format_RGB32);
    QList<float> depth(size.width() * size.height());
    ASSERT_TRUE(cached.resolve(readback, depth));
    camera.yaw = 39;
    camera.eye = {103, -32, 66};
    camera.farClip = 136;
    compare();
    textures["GRID"].fill(Qt::green);
    compare();
    scene.brushes.removeFirst();
    compare();
    compare(scene.brushes.first().index);
    EXPECT_EQ(cached.staticBufferBytes(), 0);
    compare();
    EXPECT_GT(cached.staticBufferBytes(), 0);
    scene.brushes.first().faces.first().texture = "+0WALL";
    compare();
    EXPECT_EQ(cached.staticBufferBytes(), 0);
    scene.brushes.first().faces.first().texture = "GRID";
    scene.brushes.first().renderMode = 2;
    scene.brushes.first().renderAmount = 90;
    camera.entityOpacity = true;
    compare();
    EXPECT_GT(cached.staticBufferBytes(), 0);
    compare();
    scene.brushes.first().renderAmount = 250;
    scene.brushes.first().renderEffect = 1;
    for (int frame : {0, 8, 24}) {
        camera.animationFrame = frame;
        compare();
        EXPECT_GT(cached.staticBufferBytes(), 0);
    }

    // Eight thousand six-faced boxes exceed the geometry budget even with one shared texture.
    const auto box = scene.brushes.first();
    scene.brushes = QList<SceneBrush>(8000, box);
    camera.entityOpacity = false;
    ASSERT_TRUE(cached.begin(size, camera.focalRatio, false, true));
    EXPECT_EQ(cached.prepareStaticBrushes(scene, camera, textures, RenderStyle::Textured, 0),
              WalkGpu::BrushPass::Stream);
    ASSERT_TRUE(cached.resolve(readback, depth));
}
TEST_P(BrushRendererTest, SoftwareEntitiesUseDepthFromTheOpaqueRoom) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    auto scene = BrushScene::build(MapDraft(map.value()));
    scene.points.clear();
    EditorCamera camera{{0, 0, 60}, 0, 0};
    WalkGpu gpu(GetParam());
    QImage wall(2, 2, QImage::Format_ARGB32);
    wall.fill(Qt::red);
    const QHash<QString, QImage> textures{{"GRID", wall}};
    auto draw = [&] {
        return renderMapGpu(gpu, scene, camera, {180, 120}, textures, -1, -1, {}, {}, RenderStyle::Textured,
                            false);
    };
    const auto room = draw();
    if (room.isNull())
        GTEST_SKIP() << "Requested hardware backend unavailable";
    EXPECT_EQ(room.pixelColor(90, 60), QColor(Qt::red));
    scene.points.append({7, {200, 0, 60}, "info_target"});
    EXPECT_EQ(draw().pixelColor(90, 60), room.pixelColor(90, 60));
    scene.points.last().position.setX(60);
    auto visible = draw().pixelColor(90, 60);
    EXPECT_NE(visible, room.pixelColor(90, 60));
    EXPECT_EQ(visible, renderMap(scene, camera, {180, 120}, textures, -1, -1, 0, {}, {}, RenderStyle::Textured)
                           .pixelColor(90, 60));
    QImage ids;
    camera.pointIds = &ids;
    draw();
    EXPECT_EQ(ids.pixel(90, 60), 8u);
    scene.points.last().position.setX(200);
    draw();
    EXPECT_EQ(ids.pixel(90, 60), 0u);
    QList<FaceKey> faces;
    for (const auto& solid : scene.brushes)
        for (int i = 0; i < solid.faces.size(); ++i)
            faces.append({solid.entity, solid.index, i});
    const auto marked = renderMapGpu(gpu, scene, camera, {180, 120}, textures, -1, -1, {}, {},
                                     RenderStyle::Textured, true, 0, &faces, true);
    EXPECT_EQ(marked, renderMap(scene, camera, {180, 120}, textures, -1, -1, 0, {}, {}, RenderStyle::Textured,
                                true, &faces, true));
}
} // namespace
} // namespace gams
