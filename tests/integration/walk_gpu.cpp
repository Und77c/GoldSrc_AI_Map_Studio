#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/brush_backend.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/map_models.h"
#include "apps/desktop/missing_texture.h"
#include "apps/desktop/walk_lighting.h"
#include "apps/desktop/walk_entities.h"
#include "apps/desktop/walk_coverage.h"
#include "core/wad_core/archive.h"
#include "apps/desktop/hardware_profile.h"
#include <QSettings>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QFile>
#include <QTextStream>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QGuiApplication>
#include <QElapsedTimer>
#include <gtest/gtest.h>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#undef far
#undef small
#endif
namespace gams {
namespace {
std::shared_ptr<mdl::Model> cacheTestTriangle() {
    auto mesh = std::make_shared<mdl::Model>();
    mesh->bones.append(mdl::Bone{});
    mesh->bones[0].parent = -1;
    mesh->boneOrder = {0};
    mdl::PartModel part;
    part.vertices = {{-4,-4,0},{4,-4,0},{0,4,0}};
    part.bones = {0,0,0};
    mdl::Triangle tri{};
    tri.corners = {{{0,0,0},{1,0,0},{2,0,0}}};
    part.triangles.append(tri);
    mesh->parts.append({"body",{part}});
    return mesh;
}

hardware::Report sampleHardware() {
    using namespace hardware;
    return {{"Synthetic",8192*MiB,6000*MiB,10000*MiB,true},"CPU",16384*MiB,12,120,1,1.4,100,12};
}

TEST(HardwareProfile, MeasuredCostAndHardwareBoundThePreset) {
    using namespace hardware;
    auto r=sampleHardware();
    EXPECT_TRUE(r.valid());
    EXPECT_EQ(recommend(r),sizeof(void*)==8 ? Quality : Balanced);
    r.device.discrete=false;
    EXPECT_EQ(recommend(r),Balanced);
    r.ram=6000*MiB;
    EXPECT_EQ(recommend(r),Performance);
    r=sampleHardware();
    r.p95Ms=18;
    EXPECT_EQ(recommend(r),Performance);
    r.frames=0;
    EXPECT_FALSE(r.valid());
    EXPECT_EQ(recommend(r),Balanced);
}

TEST(HardwareProfile, FirstStartOnlyAndNoChangesOnFailure) {
    using namespace hardware;
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QSettings s(tmp.filePath("new.ini"),QSettings::IniFormat);
    s.setFallbacksEnabled(false);
    EXPECT_TRUE(firstRun(s));
    QSettings fast(tmp.filePath("fast.ini"),QSettings::IniFormat);
    fast.setFallbacksEnabled(false);
    ASSERT_TRUE(initialize(fast,sampleHardware()));
    EXPECT_EQ(fast.value("editor/render/initialRecommendation").toInt(),int(recommend(sampleHardware())));
    EXPECT_EQ(fast.value("editor/render/preset").toInt(),2);
    EXPECT_FALSE(fast.value("editor/render/antialias").toBool());
    EXPECT_EQ(fast.value("editor/render/farClip",-1).toInt(),0);
    EXPECT_FALSE(initialize(s,{}));
    EXPECT_TRUE(s.allKeys().isEmpty());
    auto r=sampleHardware();
    r.threads=2;
    ASSERT_TRUE(initialize(s,r));
    EXPECT_EQ(s.value("editor/render/farClip").toInt(),8192);
    EXPECT_EQ(s.value("editor/render/preset").toInt(),1);
    EXPECT_TRUE(s.value("editor/render/spatialCulling").toBool());
    s.setValue("editor/render/filter",true);
    EXPECT_FALSE(firstRun(s));
    EXPECT_FALSE(initialize(s,sampleHardware()));
    EXPECT_TRUE(s.value("editor/render/filter").toBool());
    s.clear();
    s.setValue("editor/render/fps",90);
    EXPECT_FALSE(initialize(s,r));
    EXPECT_EQ(s.allKeys().size(),1);
}

TEST(HardwareProfile, PressureShrinksFastAndRecoversWithMargin) {
    using namespace hardware;
    auto d=sampleHardware().device;
    if constexpr (sizeof(void*) == 8) {
        EXPECT_GE(cacheCap(d,-1),512*MiB);
    } else {
        EXPECT_EQ(cacheCap(d,-1),256*MiB);
    }
    d.available=180*MiB;
    EXPECT_EQ(cacheCap(d,2048*MiB),64*MiB);
    d.available=280*MiB;
    EXPECT_EQ(cacheCap(d,64*MiB),64*MiB);
    d.available=700*MiB;
    EXPECT_EQ(cacheCap(d,64*MiB),128*MiB);
    d.hostAvailable=400*MiB;
    EXPECT_EQ(cacheCap(d,128*MiB),64*MiB);
    EXPECT_LE(cacheCap({},-1),256*MiB);
}

TEST(HardwareProfile, SyntheticVulkanProbe) {
    auto r=hardware::measure(QGuiApplication::primaryScreen());
    ASSERT_TRUE(r.valid());
    EXPECT_FALSE(r.cpu.isEmpty());
    EXPECT_GT(r.device.local,0);
    EXPECT_GT(r.threads,0);
    EXPECT_GT(r.hz,0);
    EXPECT_GE(r.p95Ms,r.medianMs);
    qInfo().noquote() << hardware::summary(r);
}

#ifdef GAMS_VULKAN_FAULT_TESTS
TEST(HardwareProfile, PressuredTextureCacheReleasesColdTiles) {
    const auto old=qgetenv("GAMS_QA_FREE_HEAP_MIB");
    const auto restore=qScopeGuard([&] {
        if (old.isNull()) qunsetenv("GAMS_QA_FREE_HEAP_MIB");
        else qputenv("GAMS_QA_FREE_HEAP_MIB",old);
    });
    QList<QImage> tiles;
    for (int i=0;i<7;++i) {
        QImage tile(2048,2048,QImage::Format_RGBA8888);
        tile.fill(QColor(10+i,64,192));
        tiles.append(tile);
    }
    const QList<WalkViewVertex> tri{{{-4,-4,2}},{{4,-4,2}},{{0,4,2}}};
    const QSize size(64,64);
    QImage expected;
    for (int round=0;round<3;++round) for (int step=0;step<2;++step) {
        const bool pressure=(step+round)%2;
        qputenv("GAMS_QA_FREE_HEAP_MIB",pressure ? "192" : "4096");
        WalkGpu gpu;
        gpu.profile(true,false); // Same 128 MiB base limit for both runs.
        QImage image(size,QImage::Format_RGB32);
        QList<float> depth(64*64);
        auto draw=[&](int first,int end) {
            if (!gpu.begin(size,.5f,false,false)) return false;
            for (int i=first;i<end;++i)
                gpu.face(tri,{0,0,i},&tiles.at(i),0,1,nullptr,false);
            return gpu.resolve(image,depth);
        };
        ASSERT_TRUE(draw(0,7));
        const auto full=gpu.stats().textureCache;
        ASSERT_GT(full,64ll<<20);
        ASSERT_TRUE(draw(6,7));
        if (expected.isNull()) expected=image.copy();
        EXPECT_EQ(image,expected);
        EXPECT_EQ(image.pixelColor(32,32),QColor(16,64,192));
        // All seven tiles were active on the preceding frame. The cache can
        // evict any of them and reload the visible one. Allow one begin()
        // after the working set has narrowed, then require the full limit.
        ASSERT_TRUE(draw(6,7));
        EXPECT_EQ(image,expected);
        EXPECT_EQ(gpu.stats().textureBytes,0);
        auto remaining=gpu.stats().textureCache;
        if (pressure) EXPECT_LE(remaining,64ll<<20);
        else EXPECT_EQ(remaining,full);
        QElapsedTimer timer;
        timer.start();
        for (int i=0;i<30;++i) {
            ASSERT_TRUE(draw(6,7));
            EXPECT_EQ(gpu.stats().textureBytes,0);
            EXPECT_EQ(image,expected);
        }
        const double hot=timer.nsecsElapsed()/3.e7;
        timer.restart();
        // Return to the entire set. Hash iteration order is not an eviction contract.
        ASSERT_TRUE(draw(0,7));
        const auto revisit=timer.nsecsElapsed()/1.e6;
        EXPECT_EQ(image.pixelColor(32,32),QColor(10,64,192));
        EXPECT_EQ(gpu.stats().textureBytes,full-remaining);
        qInfo("cacheQA pressure=%d full=%lld retained=%lld hot_ms=%.4f revisit_ms=%.4f bytes=%lld",
              int(pressure),full,remaining,hot,revisit,gpu.stats().textureBytes);
    }
}
#endif

#ifdef GAMS_VULKAN_FAULT_TESTS
static void checkWallPressure(bool bsp) {
    const auto old=qgetenv("GAMS_QA_FREE_HEAP_MIB");
    const auto restore=qScopeGuard([&] {
        if (old.isNull()) qunsetenv("GAMS_QA_FREE_HEAP_MIB");
        else qputenv("GAMS_QA_FREE_HEAP_MIB",old);
    });
    qputenv("GAMS_QA_FREE_HEAP_MIB","192");
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    QHash<QString,QImage> textures;
    for (int i=0;i<7;++i) {
        const auto name=QString("WALL%1").arg(i);
        const double x=i ? -64.*i : 64.;
        ASSERT_TRUE(draft.addBox({x,-16,-16},{x+16,16,16},name));
        QImage image(2048,2048,QImage::Format_ARGB32);
        image.fill(QColor(10+i*24,80,145));
        textures.insert(name,image);
    }
    const auto scene=BrushScene::build(draft);
    EditorCamera camera{{},0,0};
    camera.profile=camera.cacheStaticBrushes=true;
    camera.largeCache=false;
    const QSize size(160,120);
    WalkGpu gpu,reference;
    gpu.setBspMarkers(bsp);
    reference.setBspMarkers(bsp);
    auto draw=[&](WalkGpu& target) {
        return renderMapGpu(target,scene,camera,size,textures,-1,-1,{},{},
                            bsp ? RenderStyle::Shaded : RenderStyle::Textured,false);
    };
    QFile file(qEnvironmentVariable("GAMS_LOW_CSV"));
    const bool measure=!file.fileName().isEmpty();
    if (measure) ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream out(&file);
    if (measure) out<<"frame,ns,texture,cache,geometry,rebuilds,heap\n";
    qint64 uploads=0,peak=0;
    int builds=0;
    for (int i=0;i<(measure ? 36 : 4);++i) {
        camera.yaw=(i%7-3)*.75f;
        QElapsedTimer timer;
        timer.start();
        const auto image=draw(gpu);
        const auto ns=timer.nsecsElapsed();
        ASSERT_FALSE(image.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        const auto stats=gpu.stats();
        peak=std::max(peak,stats.textureCache);
        if (i) { uploads+=stats.textureBytes; builds+=stats.rebuilds; }
        if (measure) out<<i<<','<<ns<<','<<stats.textureBytes<<','<<stats.textureCache
                        <<','<<stats.geometryBytes<<','<<stats.rebuilds<<','<<stats.heapUsage<<'\n';
        if (i<7) {
            camera.cacheStaticBrushes=false;
            EXPECT_EQ(image,draw(reference));
            camera.cacheStaticBrushes=true;
        }
        ASSERT_EQ(image.pixelColor(80,60),bsp ? QColor(7,60,108) : QColor(10,80,145));
    }
    EXPECT_LE(peak,64ll<<20);
    EXPECT_EQ(uploads,0);
    EXPECT_EQ(builds,0);
    // A turn must restore the correct material, even when the new view
    // alone exceeds the cache. Returning to the small view must settle.
    for (float yaw : {180.f,0.f,0.f,0.f}) {
        camera.yaw=yaw;
        const auto image=draw(gpu);
        camera.cacheStaticBrushes=false;
        EXPECT_EQ(image,draw(reference));
        camera.cacheStaticBrushes=true;
    }
    EXPECT_LE(gpu.stats().textureCache,64ll<<20);
    // Unused WAD entries and aliases of the same pixels must not disable
    // residency. Keep the constrained device and all original source images.
    const auto shared=textures.value("WALL0");
    for (int i=1;i<7;++i) {
        const auto key=QString("WALL%1").arg(i);
        textures.insert("UNUSED"+key,textures.value(key));
        textures.insert(key,shared);
    }
    ASSERT_FALSE(draw(gpu).isNull());
    ASSERT_GT(gpu.staticBufferBytes(),0);
    ASSERT_FALSE(draw(gpu).isNull());
    EXPECT_EQ(gpu.stats().textureBytes,0);
    EXPECT_EQ(gpu.stats().rebuilds,0);
}
TEST(HardwareProfile, StreamOversizedWallSetUnderPressure) { checkWallPressure(false); }
TEST(HardwareProfile, StreamOversizedBspUnderPressure) { checkWallPressure(true); }
#endif

TEST(VulkanLifetime, ReclaimQuietStreamAfterLargeView) {
    WalkGpu gpu(BrushApi::Vulkan);
    gpu.profile(true,false);
    const QSize size(64,64);
    QImage image(size,QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> tri{{{-1,-1,8}},{{1,-1,8}},{{0,1,8}}};
    auto draw=[&](int count) {
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        for (int i=0;i<count;++i) gpu.face(tri,{0,0,i},nullptr,qRgb(40,90,150),1,nullptr,false);
        ASSERT_TRUE(gpu.resolve(image,depth));
    };
    draw(60000);
    const auto peak=gpu.stats().bufferBytes;
    ASSERT_GE(peak,8ll<<20);
    draw(1);
    const auto smallImage=image.copy();
    for (int i=0;i<60;++i) draw(1);
    EXPECT_EQ(gpu.stats().bufferBytes,peak);
    auto sample=[&] {
#ifdef Q_OS_WIN
        PROCESS_MEMORY_COUNTERS_EX usage{};
        ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
        qInfo("stream private=%llu heap=%lld buffer=%lld",quint64(usage.PrivateUsage),gpu.stats().heapUsage,gpu.stats().bufferBytes);
#endif
    };
    sample();
    for (int i=0;i<240;++i) draw(1);
    sample();
    EXPECT_EQ(image,smallImage);
    EXPECT_LT(gpu.stats().bufferBytes,1ll<<20);
    draw(60000);
    EXPECT_GE(gpu.stats().bufferBytes,8ll<<20);
    draw(1);
    EXPECT_EQ(image,smallImage);
}


TEST(VulkanModelCache, EvictingColdTexturesKeepsStaticWorldResident) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-8,-8},{48,8,8},"WALL"));
    const auto boxes=BrushScene::build(draft);
    BrushScene scene;
    for (int i=0;i<4096;++i) {
        auto box=boxes.brushes.first();
        box.index=i;
        scene.brushes.append(box);
    }
    const QSize size(64,64);
    WalkGpu gpu(BrushApi::Vulkan);
    gpu.profile(true,false);
    QImage output(size,QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> wall{{{-4,-4,20}},{{4,-4,20}},{{0,4,20}}};
    ASSERT_TRUE(gpu.begin(size,.5f,false,false));
    for (int i=0;i<8;++i) {
        QImage tile(2048,2048,QImage::Format_ARGB32);
        tile.fill(Qt::red);
        gpu.face(wall,{0,0,i},&tile,0,1,nullptr,false);
    }
    ASSERT_TRUE(gpu.resolve(output,depth));
    QImage green(2048,2048,QImage::Format_ARGB32);
    green.fill(Qt::green);
    const QHash<QString,QImage> textures{{"WALL",green}};
    EditorCamera camera{{0,0,0},0,0};
    camera.profile=camera.cacheStaticBrushes=true;
    camera.largeCache=false;
    auto draw=[&] {
        return renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    const auto first=draw();
    ASSERT_FALSE(first.isNull());
    ASSERT_GT(gpu.staticBufferBytes(),0);
    ASSERT_GT(gpu.stats().textureCache,128ll<<20);
    QElapsedTimer clock;
    clock.start();
    const auto second=draw();
    const auto elapsed=clock.nsecsElapsed();
    const auto stats=gpu.stats();
    std::cout << "pressure rebuilds=" << stats.rebuilds << " geometry=" << stats.geometryBytes
              << " textures=" << stats.textureBytes << " cache=" << stats.textureCache
              << " elapsed_ns=" << elapsed << std::endl;
    EXPECT_EQ(first,second);
    EXPECT_EQ(second.pixelColor(32,32),QColor(Qt::green));
    EXPECT_LE(stats.textureCache,128ll<<20);
    EXPECT_EQ(stats.rebuilds,0);
    EXPECT_EQ(stats.geometryBytes,0);
    EXPECT_EQ(stats.textureBytes,0);
}

TEST(VulkanModelCache, PressureRetainsRecentlyVisitedTexturesAcrossTurns) {
    WalkGpu gpu(BrushApi::Vulkan);
    gpu.profile(true,false);
    const QSize size(64,64);
    QImage output(size,QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> triangle{{{-4,-4,20}},{{4,-4,20}},{{0,4,20}}};
    QList<QImage> images;
    for (int i=0;i<9;++i) {
        QImage tile(2048,2048,QImage::Format_ARGB32);
        tile.fill(i==0 ? Qt::red : Qt::green);
        images.append(tile);
    }
    auto draw=[&](int begin,int end) {
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        for (int i=begin;i<end;++i) gpu.face(triangle,{0,0,i},&images.at(i),0,1,nullptr,false);
        ASSERT_TRUE(gpu.resolve(output,depth));
    };
    draw(0,1);
    draw(1,8);
    draw(8,9);
    const auto uploads=gpu.textureStats().uploads;
    draw(1,9);
    EXPECT_EQ(gpu.stats().textureCache,128ll<<20);
    EXPECT_EQ(gpu.textureStats().uploads,uploads);
    EXPECT_EQ(output.pixelColor(32,32),QColor(Qt::green));
    draw(0,1);
    EXPECT_EQ(gpu.textureStats().uploads,uploads+1);
    EXPECT_EQ(output.pixelColor(32,32),QColor(Qt::red));
}

TEST(VulkanModelCache, EvictingColdWallDoesNotRebuildVisibleModel) {
    auto mesh = cacheTestTriangle();
    mesh->skins = {{0}};
    QImage solid(2,2,QImage::Format_RGB32);
    solid.fill(Qt::red);
    mesh->textures = {{"red",0,solid}};
    MapModel model;
    model.mesh = mesh;
    model.transform.translate(0,0,8);
    WalkGpu gpu;
    gpu.profile(true,false);
    const QSize size(64,64);
    QImage output(size,QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> wall{{{-4,-4,20}},{{4,-4,20}},{{0,4,20}}};
    QList<QImage> tiles;
    for (int i=0;i<8;++i) {
        QImage tile(2048,2048,QImage::Format_ARGB32);
        tile.fill(Qt::blue);
        tiles.append(tile);
    }
    auto draw = [&](int start,int end,bool actor) {
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        for (int i=start;i<end;++i) gpu.face(wall,{0,0,i},&tiles.at(i),0,1,nullptr,false);
        if (actor) ASSERT_TRUE(gpu.model(model,{}, {},RenderStyle::Textured,7,false));
        ASSERT_TRUE(gpu.resolve(output,depth));
    };
    draw(0,1,false);
    draw(1,8,true);
    EXPECT_GT(gpu.stats().modelBytes,0);
    EXPECT_GT(gpu.stats().textureCache,128ll<<20);
    const auto expected = output.copy();
    draw(1,8,true);
    EXPECT_EQ(output,expected);
    EXPECT_EQ(gpu.stats().modelBytes,0);
    EXPECT_EQ(gpu.stats().textureBytes,0);
    draw(0,8,false);
    draw(0,8,false);
    EXPECT_EQ(gpu.stats().textureCache,128ll<<20);
    draw(1,8,true);
    EXPECT_EQ(output,expected);
    EXPECT_GT(gpu.stats().modelBytes,0);
}

TEST(VulkanModelCache, BudgetReservesSpaceAndHonorsUnknownHeaps) {
    EXPECT_EQ(colorCacheBudget(-1),256ll<<20);
    EXPECT_EQ(colorCacheBudget(1ll<<30),256ll<<20);
    EXPECT_EQ(colorCacheBudget(4ll<<30),sizeof(void*)==8 ? 1ll<<30 : 256ll<<20);
    EXPECT_EQ(colorCacheBudget(12ll<<30),sizeof(void*)==8 ? 2ll<<30 : 256ll<<20);
}

TEST(VulkanModelCache, ProgressiveOpaqueTexturesPreserveCutoutsPickingAndFinalPixels) {
    auto mesh = cacheTestTriangle();
    mesh->skins = {{0},{1},{2}};
    QImage solid(2,2,QImage::Format_Indexed8);
    solid.setColorTable({qRgb(20,150,70)});
    solid.fill(0);
    auto blue = solid.copy();
    blue.setColor(0,qRgb(30,120,210));
    auto hole = solid.copy();
    hole.setColor(0,qRgba(240,80,20,0));
    mesh->textures = {{"first",0,solid},{"second",0,blue},{"hole",64,hole}};
    MapModel model;
    model.mesh = mesh;
    WalkGpu gpu;
    EditorCamera camera;
    camera.largeCache = true;
    gpu.profile(true,true);
    const QSize size(64,64);
    QImage image(size,QImage::Format_RGB32), ids(size,QImage::Format_ARGB32);
    QList<float> depth(64*64);
    auto draw = [&](bool progressive) {
        if (progressive) gpu.limitModelUploads(16);
        ASSERT_TRUE(gpu.begin(size,.5f,false,true));
        for (int i=0;i<4;++i) {
            model.skin = std::max(0,i-1);
            model.transform.setToIdentity();
            model.transform.translate(0,0,i==0 ? -8 : 14-i*3);
            ASSERT_TRUE(gpu.model(model,camera,{},RenderStyle::Textured,i,false));
        }
        ASSERT_TRUE(gpu.resolve(image,depth,&ids));
        EXPECT_EQ(ids.pixel(32,32),3u);
        EXPECT_NEAR(depth[32*64+32],1./8,1.e-6);
    };
    draw(false);
    const auto expected = image.copy();
    EXPECT_EQ(image.pixelColor(32,32),QColor(30,120,210));
    const auto stats = gpu.stats();
    gpu.discardDocument();
    if (sizeof(void*)<8 || stats.heapBudget-stats.heapUsage < (4ll<<30)) GTEST_SKIP() << "Needs heap budget";
    draw(true);
    ASSERT_TRUE(gpu.modelUploadsPending());
    EXPECT_NE(image,expected);
    draw(true);
    EXPECT_FALSE(gpu.modelUploadsPending());
    EXPECT_EQ(image,expected);
    draw(true);
    EXPECT_EQ(gpu.stats().textureBytes,0);
    EXPECT_EQ(image,expected);
    gpu.discardDocument();
    draw(true);
    EXPECT_TRUE(gpu.modelUploadsPending());
    gpu.discardDocument();
    EXPECT_FALSE(gpu.modelUploadsPending());
    draw(false);
    EXPECT_EQ(image,expected);
}

TEST(VulkanModelCache, RejectColdPoseBeforeUploadingAndKeepVisibleInstance) {
    const auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"cycler\"\n\"origin\" \"0 0 0\"\n\"model\" \"workshop_fan.mdl\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value(),QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/test.map"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft,scene.points);
    ASSERT_TRUE(models.get(draft.entityIdAt(1)));
    EditorCamera camera;
    camera.models = &models;
    camera.yaw = camera.pitch = 0;
    camera.profile = camera.largeCache = true;
    WalkGpu gpu, reference;
    auto draw = [&](WalkGpu& target) {
        return renderMapGpu(target,scene,camera,{128,96},{},-1,-1,{},{},RenderStyle::Textured,false);
    };
    camera.eye = {160,0,0};
    ASSERT_FALSE(draw(gpu).isNull());
    EXPECT_EQ(gpu.stats().visibleModels,0);
    EXPECT_EQ(gpu.stats().textureCache,0);
    EXPECT_EQ(gpu.stats().modelBytes,0);
    camera.eye = {-100,0,16};
    const auto visible = draw(gpu);
    EXPECT_EQ(gpu.stats().visibleModels,1);
    EXPECT_GT(gpu.stats().textureCache,0);
    camera.spatialCulling = false;
    EXPECT_EQ(visible,draw(reference));
    camera.spatialCulling = true;
    EXPECT_EQ(draw(gpu),visible);
    EXPECT_EQ(gpu.stats().textureBytes,0);
}

TEST(VulkanModelCache, AnimatedRowsEnterAfterHiddenInstances) {
    BrushScene scene;
    scene.points.append(ScenePoint{1,{0,0,0},"cycler"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int,const char* key) -> QString {
            return std::strcmp(key,"model") ? "" : "workshop_fan.mdl";
        });
    ASSERT_TRUE(models.get(1));
    auto actor=*models.get(1);
    // Combine 16 copies into one animated mesh with distinct bind positions.
    auto mesh=std::make_shared<mdl::Model>(*actor.mesh);
    for (int part=1;part<16;++part) {
        auto extra=actor.mesh->parts;
        for (auto& body : extra)
            for (auto& sub : body.models)
                for (auto& p : sub.vertices) p+=QVector3D((part%4)*40.f,0,(part/4)*48.f);
        mesh->parts+=extra;
    }
    actor.mesh=mesh;
    qInfo("animated mesh triangles=%lld",actor.triangleCount());
    QFile file(qEnvironmentVariable("GAMS_HIDDEN_MODELS_CSV"));
    const bool measure=!file.fileName().isEmpty();
    if (measure) ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream out(&file);
    if (measure) out<<"step,submit_ns,total_ns,visible,bytes,color,ids\n";
    EditorCamera camera;
    camera.largeCache=camera.batchTextures=camera.spatialCulling=true;
    WalkGpu gpu;
    gpu.profile(true,true);
    const QSize size(480,270);
    QImage image(size,QImage::Format_RGB32),ids(size,QImage::Format_ARGB32);
    QList<float> depth;
    QElapsedTimer timer;
    const int count=measure ? 8192 : 128;
    for (int step=-4;step<(measure ? 144 : 8);++step) {
        const bool hidden=step%2==0;
        camera.modelSeconds=(step+5)/60.;
        timer.start();
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        for (int i=0;i<count;++i) {
            actor.skin=i%2;
            actor.transform.setToIdentity();
            actor.transform.translate((i%8-4)*80.f,(i/8%4-2)*60.f,
                                      hidden || i<count-32 ? -600.f : 600.f);
            actor.transform.scale(.25f);
            if (!gpu.model(actor,camera,{},RenderStyle::Textured,i,false)) FAIL();
        }
        const auto submit=timer.nsecsElapsed();
        ASSERT_TRUE(gpu.resolve(image,depth,&ids));
        const auto ns=timer.nsecsElapsed();
        ASSERT_TRUE(gpu.isVulkan());
        const auto stats=gpu.stats();
        EXPECT_EQ(stats.models,count);
        ASSERT_EQ(stats.visibleModels,hidden ? 0 : 32);
        if (hidden) EXPECT_EQ(stats.modelBytes,0);
        if (step<0 || !measure) continue;
        auto digest=[](const QImage& frame) {
            return QCryptographicHash::hash(QByteArrayView{reinterpret_cast<const char*>(frame.constBits()),
                frame.sizeInBytes()},QCryptographicHash::Sha256).toHex();
        };
        out<<step<<','<<submit<<','<<ns<<','<<stats.visibleModels<<','<<stats.modelBytes
           <<','<<digest(image)<<','<<digest(ids)<<'\n';
    }
}

TEST(VulkanModelCache, RetiresOversizedActorBufferAfterQuietPeriod) {
    WalkGpu gpu;
    gpu.profile(true,true);
    const QSize size(64,64);
    QImage image(size,QImage::Format_RGB32);
    QList<float> depth;
    MapModel small;
    small.mesh=cacheTestTriangle();
    small.transform.translate(0,0,8);
    auto draw=[&](const MapModel& actor) {
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        ASSERT_TRUE(gpu.model(actor,{}, {},RenderStyle::Flat,7,false));
        ASSERT_TRUE(gpu.resolve(image,depth));
    };
    auto burst=[&] {
        auto mesh=cacheTestTriangle();
        auto& tris=mesh->parts[0].models[0].triangles;
        const auto triangle=tris.first();
        tris.fill(triangle,60000);
        auto large=small;
        large.mesh=mesh;
        large.transform.scale(.01f);
        draw(large);
    };
    burst();
    ASSERT_TRUE(gpu.isVulkan());
    const auto peak=gpu.stats().bufferBytes;
    ASSERT_GE(peak,8ll<<20);
    draw(small);
    const auto reference=image.copy();
    for (int i=0;i<60;++i) draw(small);
    EXPECT_EQ(gpu.stats().bufferBytes,peak);
    auto sample=[&] {
#ifdef Q_OS_WIN
        PROCESS_MEMORY_COUNTERS_EX usage{};
        ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
        qInfo("actor private=%llu heap=%lld",quint64(usage.PrivateUsage),gpu.stats().heapUsage);
#endif
    };
    sample();
    for (int i=0;i<240;++i) draw(small);
    sample();
    const auto quiet=gpu.stats().bufferBytes;
    qInfo("actor buffer peak=%lld quiet=%lld heap=%lld",peak,quiet,gpu.stats().heapUsage);
    EXPECT_LT(quiet,1ll<<20);
    EXPECT_EQ(image,reference);
    EXPECT_EQ(gpu.stats().modelBytes,0);
    burst();
    EXPECT_GE(gpu.stats().bufferBytes,8ll<<20);
    draw(small);
    EXPECT_EQ(image,reference);
}

TEST(VulkanModelCache, LargeWorkingSetStaysResidentWithDeviceHeadroom) {
    WalkGpu gpu;
    gpu.profile(true,true);
    const QSize size(64,64);
    QImage output(size,QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> tri{{{-4,-4,2}},{{4,-4,2}},{{0,4,2}}};
    QList<QImage> images;
    auto draw = [&] {
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        for (int i=0;i<images.size();++i)
            gpu.face(tri,{0,0,i},&images.at(i),0,1,nullptr,false);
        ASSERT_TRUE(gpu.resolve(output,depth));
    };
    draw();
    const auto s = gpu.stats();
    if (sizeof(void*)<8 || s.heapBudget-s.heapUsage < (4ll<<30)) GTEST_SKIP() << "Needs 4 GiB free";
    for (int i=0;i<17;++i) {
        QImage tile(2048,2048,QImage::Format_RGBA8888);
        tile.fill(i ? Qt::green : Qt::red);
        images.append(tile);
    }
    draw();
    ASSERT_GT(gpu.stats().textureCache,256ll<<20);
    const auto expected = output.copy();
    draw();
    EXPECT_EQ(gpu.stats().textureBytes,0);
    EXPECT_EQ(output,expected);
    gpu.discardDocument();
    EXPECT_EQ(gpu.stats().textureCache,0);
}

TEST(VulkanModelCache, LocalShadedRoute) {
    const auto path = qEnvironmentVariable("GAMS_MODEL_MAP");
    const auto output = qEnvironmentVariable("GAMS_MODEL_CSV");
    if (path.isEmpty() || output.isEmpty()) GTEST_SKIP() << "Opt-in read-only MAP benchmark";
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::NewOnly | QIODevice::WriteOnly));
    QTextStream csv(&file);
    csv << "index,ms,texture_bytes,uploads,cache,geometry,model_bytes,draws,visible,models,gpu_ms,heap,hash,passes,first_ms,max_upload\n";
    const bool progressive = qEnvironmentVariableIntValue("GAMS_MODEL_PROGRESSIVE")!=0;
    QElapsedTimer clock;
    clock.start();
    auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),path);
    auto fgd = FgdCatalog::read(QStringLiteral(GAMS_SOURCE_DIR "/resources/fgd/Counter-Strike/counter-strike.zh-CN.fgd"));
    ASSERT_TRUE(fgd);
    const auto scene = BrushScene::build(draft,&fgd.value());
    MapModels models;
    models.roots = qEnvironmentVariable("GAMS_MODEL_ROOTS").split(';',Qt::SkipEmptyParts);
    models.refresh(draft,scene.points,fgd.value());
    QHash<QString,QImage> textures;
    for (const auto& brush : scene.brushes)
        for (const auto& face : brush.faces) textures.insert(face.texture.toUpper(),missingMapTexture());
    for (const auto& name : qEnvironmentVariable("GAMS_MODEL_WADS").split(';',Qt::SkipEmptyParts)) {
        auto archive = wad::Archive::open(name);
        ASSERT_TRUE(archive);
        int index = -1;
        for (const auto& entry : archive.value().entries()) {
            ++index;
            auto it = textures.find(entry.name.toUpper());
            if (it==textures.end() || it->cacheKey()!=missingMapTexture().cacheKey()) continue;
            auto image = archive.value().image(index,0);
            if (image) *it = image.value();
        }
    }
    std::cout << "asset preparation ms=" << clock.elapsed() << " brushes=" << scene.brushes.size()
              << " points=" << scene.points.size() << " missing models=" << models.loadReport().unresolved << '\n';
    WalkGpu gpu;
    EditorCamera camera;
    camera.models = &models;
    camera.modelDistance = 0;
    camera.largeCache = camera.profile = camera.filter = camera.cacheStaticBrushes = true;
    camera.transparentToolTextures = camera.entityOpacity = true;
    const QSize size(671,368);
    for (int i=-4; i<24; ++i) {
        const int j = std::max(0,i);
        camera.eye = j<12 ? QVector3D(-2672,2024,-8016) : QVector3D(-7200,4200,-2500);
        camera.yaw = j<12 ? j*15.f : -65.f+(j-12)*6.f;
        camera.pitch = j<12 ? 5.f+j*3 : -25.f+(j-12)*4;
        QImage frame;
        qint64 ns = 0, firstNs = 0, totalBytes = 0, peakBytes = 0;
        int passes = 0, uploads = 0;
        do {
            ASSERT_LT(passes,33);
            if (progressive) gpu.limitModelUploads(32<<20);
            clock.start();
            frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Shaded,true);
            ns += clock.nsecsElapsed();
            if (++passes==1) firstNs = ns;
            ASSERT_FALSE(frame.isNull());
            const auto pass = gpu.stats();
            totalBytes += pass.textureBytes;
            peakBytes = std::max(peakBytes,pass.textureBytes);
            uploads += pass.textureUploads;
        } while (gpu.modelUploadsPending());
        const auto s = gpu.stats();
        if (i==-4) {
            std::cout << gpu.device().toStdString() << " budget=" << s.heapBudget << std::endl;
            ASSERT_TRUE(gpu.device().contains("Vulkan"));
            ASSERT_EQ(s.size,size);
            ASSERT_GT(s.models,0);
        }
        const auto hash = QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(frame.constBits()),
            frame.sizeInBytes()),QCryptographicHash::Sha256).toHex();
        csv << i << ',' << ns/1.e6 << ',' << totalBytes << ',' << uploads << ',' << s.textureCache
            << ',' << s.geometryBytes << ',' << s.modelBytes << ',' << s.draws << ',' << s.visibleModels << ','
            << s.models << ',' << s.gpuMs << ',' << s.heapUsage << ',' << hash << ',' << passes << ','
            << firstNs/1.e6 << ',' << peakBytes << '\n';
        csv.flush();
    }
}
void checkDistantChecker(BrushApi api) {
    WalkGpu gpu(api);
    const QSize size(64, 64);
    QImage image(size, QImage::Format_RGB32), tile(size, QImage::Format_RGBA8888);
    for (int y = 0; y < size.height(); ++y)
        for (int x = 0; x < size.width(); ++x)
            tile.setPixelColor(x, y, (x + y) % 2 ? Qt::white : Qt::black);
    QList<float> depth(64 * 64);
    auto draw = [&](bool filter, double scale, double shift, double top = 0.) {
        if (!gpu.begin(size, .5f, filter, true)) return false;
        const double end = 64 * scale;
        const QList<WalkViewVertex> quad{{{-32,32,32}, {shift,top}}, {{32,32,32}, {end+shift,top}},
                                          {{32,-32,32}, {end+shift,end+top}}, {{-32,-32,32}, {shift,end+top}}};
        gpu.face(quad, {0,0,0}, &tile, 0, 1, nullptr, false);
        return gpu.resolve(image, depth);
    };
    ASSERT_TRUE(draw(true, 4, 0));
    const auto uploads = gpu.textureStats().uploads;
    const int first = qRed(image.pixel(32,32));
    ASSERT_TRUE(draw(true, 4, 1));
    const int second = qRed(image.pixel(32,32));
    EXPECT_NEAR(first, 127.5, 1);
    EXPECT_NEAR(second, 127.5, 1);
    EXPECT_EQ(gpu.textureStats().uploads, uploads);
    ASSERT_TRUE(draw(true, .25, -.125, -.125));
    EXPECT_EQ(image.pixel(32,32), qRgb(0,0,0));
    EXPECT_EQ(image.pixel(36,32), qRgb(255,255,255));
    ASSERT_TRUE(draw(false, 4, 0));
    EXPECT_EQ(image.pixel(32,32), qRgb(0,0,0));
    ASSERT_TRUE(draw(false, 4, 1));
    EXPECT_EQ(image.pixel(32,32), qRgb(255,255,255));
    tile.setPixelColor(2, 2, Qt::transparent);
    ASSERT_TRUE(draw(true, 4, 0));
    EXPECT_EQ(image.pixel(32,32), qRgb(28,34,41));
    EXPECT_EQ(depth[32*64+32], 0);
}

TEST(VulkanFiltering, DistantCheckerStaysStableWithoutBlurringCloseTexelsOrFillingHoles) {
    checkDistantChecker(BrushApi::Vulkan);
}

TEST(VulkanPreview, WalkFansShareVerticesAcrossTrianglesAndResetBetweenFrames) {
    WalkGpu gpu(BrushApi::Vulkan);
    const QSize size(96,96);
    QImage tile(2,2,QImage::Format_ARGB32);
    tile.fill(Qt::green);
    const QList<WalkViewVertex> cap{{{-36,0,48}},{{-18,30,48}},{{18,30,48}},
                                    {{36,0,48}},{{18,-30,48}},{{-18,-30,48}}};
    const QList<WalkViewVertex> quad{{{-12,12,32}},{{12,12,32}},{{12,-12,32}},{{-12,-12,32}}};
    const QList<WalkViewVertex> tri{{{-4,4,24}},{{4,4,24}},{{0,-4,24}}};
    QImage reference;
    QList<float> referenceDepth;
    for (bool queued : {false,true,true,false}) {
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        auto& workers = gpu.walkBatch().workers;
        workers.resize(1);
        auto reserve = [&](const QList<WalkViewVertex>& face, bool last) {
            if (!queued) return;
            workers[0].faces = {{0,size_t(face.size())}};
            gpu.reserveWalkVertices(last);
        };
        reserve(cap,false);
        gpu.face(cap,{},nullptr,qRgb(255,0,0),1,nullptr,false);
        reserve(quad,false);
        gpu.face(quad,{},&tile,0,1,nullptr,false);
        reserve(tri,true);
        gpu.face(tri,{},nullptr,qRgb(0,0,255),1,nullptr,false);
        QImage image(size,QImage::Format_RGB32);
        QList<float> depth(size.width()*size.height());
        ASSERT_TRUE(gpu.resolve(image,depth));
        ASSERT_EQ(image.pixelColor(48,48),QColor(Qt::blue));
        ASSERT_EQ(image.pixelColor(60,48),QColor(Qt::green));
        ASSERT_EQ(image.pixelColor(74,48),QColor(Qt::red));
        if (reference.isNull()) {
            reference = image;
            referenceDepth = depth;
        }
        EXPECT_EQ(image,reference);
        EXPECT_EQ(depth,referenceDepth);
        const auto stats = gpu.stats();
        EXPECT_EQ(stats.triangles,7);
        EXPECT_EQ(stats.lines,0);
        EXPECT_EQ(stats.draws,3);
        EXPECT_EQ(stats.geometryBytes,queued ? 13*sizeof(BrushGpuVertex)+21*sizeof(quint32)
                                             : 21*sizeof(BrushGpuVertex));
    }
}

TEST(VulkanPreview, WalkIndicesAlternateWithResidentWireAndSkipTriangleOnlyFrames) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-8,-8},{48,8,8},"GRID"));
    const auto scene = BrushScene::build(draft);
    WalkGpu gpu(BrushApi::Vulkan);
    const QSize size(96,96);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = true;
    auto wire = [&] {
        return renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Wireframe,true);
    };
    const auto reference = wire();
    ASSERT_FALSE(reference.isNull());
    ASSERT_GT(gpu.stats().lines,0);
    const QList<WalkViewVertex> quad{{{-20,20,32}},{{20,20,32}},{{20,-20,32}},{{-20,-20,32}}};
    for (int count : {4,3,4}) {
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        auto& workers = gpu.walkBatch().workers;
        workers.resize(1);
        workers[0].faces = {{0,size_t(count)}};
        gpu.reserveWalkVertices(true);
        gpu.face(quad.first(count),{},nullptr,qRgb(255,0,0),1,nullptr,false);
        QImage image(size,QImage::Format_RGB32);
        QList<float> depth;
        ASSERT_TRUE(gpu.resolve(image,depth));
        EXPECT_EQ(gpu.stats().geometryBytes,count*sizeof(BrushGpuVertex)+(count==4 ? 6*sizeof(quint32) : 0));
        EXPECT_EQ(gpu.stats().triangles,count-2);
        EXPECT_EQ(wire(),reference);
        EXPECT_EQ(wire(),reference);
        EXPECT_EQ(gpu.stats().geometryBytes,0);
    }
}

TEST(VulkanPreview, WireAndTexturedWorldSurviveSwitchesButNotEditsOrDiscard) {
    if (sizeof(void*)<8 || QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-12,-12},{48,12,12},"GRID"));
    ASSERT_TRUE(draft.addBox({32,-6,-4},{48,20,16},"GRID"));
    auto scene = BrushScene::build(draft);
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QHash<QString,QImage> textures{{"GRID",tile}};
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.largeCache = camera.profile = true;
    WalkGpu gpu(BrushApi::Vulkan);
    auto draw = [&](RenderStyle style, int selection=-1) {
        return renderMapGpu(gpu,scene,camera,{128,96},textures,0,selection,{},{},style,true);
    };
    constexpr auto wire = RenderStyle::Wireframe, textured = RenderStyle::Textured;
    const auto lines = draw(wire);
    ASSERT_FALSE(lines.isNull());
    ASSERT_GT(gpu.stats().geometryBytes,0);
    const auto blue = draw(textured);
    ASSERT_FALSE(blue.isNull());
    ASSERT_NE(lines,blue);
    ASSERT_GT(gpu.stats().geometryBytes,0);
    if (gpu.stats().heapBudget>=0 && gpu.stats().heapBudget-gpu.stats().heapUsage<(512ll<<20)) GTEST_SKIP();
    for (int i=0;i<6;++i) {
        EXPECT_NE(draw(wire,0),lines);
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        EXPECT_EQ(draw(wire),lines);
        EXPECT_NE(draw(textured,0),blue);
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        EXPECT_EQ(draw(textured),blue);
    }
    EXPECT_EQ(draw(wire),lines);
    EXPECT_NE(draw(RenderStyle::Flat),blue);
    EXPECT_EQ(draw(textured),blue);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    const auto smooth = draw(RenderStyle::SmoothingGroups);
    ASSERT_FALSE(smooth.isNull());
    EXPECT_NE(smooth,blue);
    EXPECT_EQ(draw(textured),blue);
    EXPECT_EQ(draw(RenderStyle::SmoothingGroups),smooth);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    const auto flat = draw(RenderStyle::Flat);
    EXPECT_NE(flat,smooth);
    EXPECT_EQ(draw(RenderStyle::SmoothingGroups),smooth);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    EXPECT_EQ(draw(RenderStyle::Flat),flat);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    EXPECT_EQ(draw(wire),lines);
    textures["GRID"].fill(Qt::green);
    const auto green = draw(textured);
    EXPECT_NE(green,blue);
    EXPECT_GT(gpu.stats().geometryBytes,0);
    EXPECT_EQ(draw(wire),lines);
    scene.brushes.removeFirst();
    const auto single = draw(textured);
    EXPECT_NE(single,green);
    EXPECT_NE(draw(wire),lines);
    EXPECT_GT(gpu.stats().geometryBytes,0);
    EXPECT_EQ(draw(textured),single);
    gpu.discardDocument();
    EXPECT_EQ(gpu.staticBufferBytes(),0);
    EXPECT_EQ(draw(textured),single);
    EXPECT_GT(gpu.stats().geometryBytes,0);
    EXPECT_NE(draw(wire),lines);
    EXPECT_GT(gpu.stats().geometryBytes,0);
    camera.largeCache = false;
    EXPECT_EQ(draw(textured),single);
    EXPECT_NE(draw(wire),lines);
    EXPECT_GT(gpu.stats().geometryBytes,0);
}

TEST(VulkanPreview, DenseWorldMatchesOrdinaryMaterialsAndPicking) {
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({32,-18,-12},{48,0,12},"GRID"));
    ASSERT_TRUE(draft.addBox({32,0,-12},{48,18,12},"{MASK"));
    ASSERT_TRUE(draft.addBox({64,-45,-32},{69,45,32},"MISSING"));
    auto scene = BrushScene::build(draft);
    scene.points = {{31, {52,10,0}, "info_target"}};
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = camera.cacheStaticBrushes = true;
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QHash<QString,QImage> textures{{"GRID",tile}};
    for (int i=0;i<8;++i) tile.setPixelColor(i,i,Qt::transparent);
    textures.insert("{MASK",tile);
    QImage ids;
    camera.pointIds = &ids;
    for (auto style : {RenderStyle::Textured, RenderStyle::Shaded}) {
        WalkGpu fast(BrushApi::Vulkan), reference(BrushApi::Vulkan);
        for (int revision=0;revision<2;++revision) {
            textures["GRID"].fill(revision ? Qt::red : Qt::green);
            camera.cacheDenseWorld = false;
            const auto expected = renderMapGpu(reference,scene,camera,{128,96},textures,-1,-1,{},{},style,false);
            ASSERT_FALSE(expected.isNull());
            ASSERT_FALSE(ids.isNull());
            const auto expectedIds = ids;
            camera.cacheDenseWorld = true;
            EXPECT_EQ(renderMapGpu(fast,scene,camera,{128,96},textures,-1,-1,{},{},style,false),expected);
            EXPECT_EQ(ids,expectedIds);
        }
    }
}

TEST(VulkanPreview, MixedSelectionFastUploadMatchesOrdinaryStylesAndEdits) {
    if (sizeof(void*)<8 || QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn" "zhlt_texturestep" "8"})").value());
    ASSERT_TRUE(draft.addBox({32,-18,-12},{48,0,12},"GRID"));
    ASSERT_TRUE(draft.addBox({32,0,-12},{48,18,12},"GRID"));
    auto scene = BrushScene::build(draft);
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = camera.cacheStaticBrushes = true;
    camera.animationFrame = 2;
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    const QHash<QString,QImage> textures{{"GRID",tile}};
    const BrushKeys single{{0,0}};
    BrushKeys mixed=single;
    for (int i=1;i<=2048;++i) mixed.insert({i,-1});
    WalkGpu fast(BrushApi::Vulkan), reference(BrushApi::Vulkan);
    FaceSmoothingGroups cached;
    for (int revision=0;revision<2;++revision) {
        if (revision) scene.brushes.removeLast();
        for (auto style : {RenderStyle::Wireframe,RenderStyle::Textured,RenderStyle::LightmapGrid,
                           RenderStyle::Flat,RenderStyle::SmoothingGroups,RenderStyle::Textured,RenderStyle::Wireframe}) {
            camera.smoothingGroups = nullptr;
            const auto expected = renderMapGpu(reference,scene,camera,{128,96},textures,-1,-1,single,{},style,true);
            ASSERT_FALSE(expected.isNull());
            camera.smoothingGroups = &cached;
            EXPECT_EQ(renderMapGpu(fast,scene,camera,{128,96},textures,-1,-1,mixed,{},style,true),expected)
                << revision << " style " << int(style);
        }
    }
}

TEST(VulkanPreview, LocalWireEditPatchesOnlyChangedVerticesAndRefitsCulling) {
    if (sizeof(void*)<8 || QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({-80,-8,-8},{-64,8,8},"GRID"));
    ASSERT_TRUE(draft.addBox({48,-9,-12},{64,12,12},"GRID"));
    auto scene = BrushScene::build(draft);
    auto visible = scene.brushes.takeLast();
    for (int i=1;i<512;++i) {
        auto copy = scene.brushes.at(0);
        copy.index = i;
        scene.brushes.append(copy);
    }
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = camera.profile = camera.cacheStaticBrushes = camera.spatialCulling = true;
    WalkGpu gpu(BrushApi::Vulkan);
    auto draw = [&](WalkGpu& target) {
        return renderMapGpu(target,scene,camera,{128,96},{},0,233,{},{},RenderStyle::Wireframe,true);
    };
    const auto empty = draw(gpu);
    ASSERT_FALSE(empty.isNull());
    if (gpu.stats().heapBudget>=0 && gpu.stats().heapBudget-gpu.stats().heapUsage<(512ll<<20)) GTEST_SKIP();
    const auto old = scene.brushes.at(233);
    visible.index = 233;
    scene.brushes[233] = visible;
    WalkGpu reference(BrushApi::Vulkan);
    const auto expected = draw(reference);
    EXPECT_NE(expected,empty);
    EXPECT_EQ(draw(gpu),expected);
    EXPECT_EQ(gpu.stats().geometryBytes,8*sizeof(BrushGpuVertex));
    EXPECT_EQ(gpu.stats().rebuilds,0);
    EXPECT_EQ(draw(gpu),expected);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    scene.brushes[233] = old;
    EXPECT_EQ(draw(gpu),empty);
    EXPECT_EQ(gpu.stats().geometryBytes,8*sizeof(BrushGpuVertex));
    scene.brushes[233] = visible;
    scene.brushes[233].faces.removeLast();
    EXPECT_EQ(draw(gpu),draw(reference));
    EXPECT_GT(gpu.stats().geometryBytes,8*sizeof(BrushGpuVertex));
    // New faces can introduce edges that do not fit in the original index range.
    camera.spatialCulling = false; // Compare exact line counts without conservative chunk expansion.
    auto edited = visible;
    auto triangle = edited.faces.first();
    triangle.vertices = {{48,-9,-12},{48,12,12},{42,0,4}};
    edited.faces.append(triangle);
    for (const auto& shape : {edited,visible,edited,old,visible}) {
        scene.brushes[233] = shape;
        WalkGpu fresh(BrushApi::Vulkan);
        const auto full = draw(fresh);
        EXPECT_EQ(draw(gpu),full);
        EXPECT_EQ(gpu.stats().lines,fresh.stats().lines);
        EXPECT_LT(gpu.stats().geometryBytes,4096);
        EXPECT_EQ(gpu.stats().rebuilds,0);
        EXPECT_EQ(draw(gpu),full);
        EXPECT_EQ(gpu.stats().geometryBytes,0);
    }
    for (int i : {1,509}) {
        auto b = edited;
        b.index = i;
        scene.brushes[i] = b;
    }
    WalkGpu fresh(BrushApi::Vulkan);
    EXPECT_EQ(draw(gpu),draw(fresh));
    EXPECT_EQ(gpu.stats().lines,fresh.stats().lines);
    EXPECT_LT(gpu.stats().geometryBytes,4096);
    EXPECT_EQ(gpu.stats().rebuilds,0);
}

TEST(VulkanPreview, LargeIndexedWireReusesLinesAndInvalidatesOnEdit) {
    if (sizeof(void*)<8) GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-8,-8},{48,8,8},"GRID"));
    ASSERT_TRUE(draft.addBox({-48,-8,-8},{-32,8,8},"GRID"));
    auto scene = BrushScene::build(draft);
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = camera.profile = true;
    auto draw = [&](int selection) {
        return renderMapGpu(gpu,scene,camera,{96,96},{},0,selection,{},{},RenderStyle::Wireframe,true);
    };
    const auto plain = draw(-1);
    const auto selected = draw(0);
    ASSERT_FALSE(plain.isNull());
    ASSERT_NE(plain,selected);
    // Repeated faces must keep exactly the same eight vertices and twelve edges.
    auto& faces = scene.brushes.first().faces;
    const auto original = faces;
    for (int i=1;i<20;++i) faces.append(original);
    auto behind = scene.brushes.last();
    // Triangle fans would exceed 128 MiB even though the lines need < 36 MiB.
    for (int i=2;i<63000;++i) {
        behind.index = i;
        scene.brushes.append(behind);
    }
    ASSERT_EQ(draw(-1),plain);
    EXPECT_EQ(gpu.stats().geometryBytes,63000ll*(8*sizeof(BrushGpuVertex)+24*sizeof(quint32)));
    EXPECT_EQ(draw(0),selected);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    EXPECT_EQ(gpu.stats().rebuilds,0);
    scene.brushes.removeFirst();
    EXPECT_NE(draw(0),selected);
    EXPECT_GT(gpu.stats().geometryBytes,0);
}

TEST(VulkanPreview, DenseSelectionAbove128MiBReusesGeometryAcrossTurns) {
    if (sizeof(void*)<8 || QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({64,-8,-8},{72,8,8},"GRID"));
    ASSERT_TRUE(draft.addBox({-72,-8,-8},{-64,8,8},"GRID"));
    auto scene = BrushScene::build(draft);
    const auto behind = scene.brushes.last();
    BrushKeys keys{{0,0},{0,1}};
    for (int i=2;i<64000;++i) {
        auto b = behind;
        b.index = i;
        scene.brushes.append(b);
        keys.insert({0,i});
    }
    ASSERT_GT(scene.brushes.size()*36*sizeof(BrushGpuVertex),128u<<20);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.largeCache = camera.spatialCulling = true;
    WalkGpu gpu(BrushApi::Vulkan);
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{96,96},{},-1,-1,keys,{},RenderStyle::Shaded,true);
    };
    const auto first = draw();
    ASSERT_FALSE(first.isNull());
    camera.yaw = 5;
    EXPECT_NE(first,draw());
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    camera.yaw = 0;
    EXPECT_EQ(first,draw());
    keys.remove({0,0});
    EXPECT_NE(first,draw());
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    gpu.discardDocument();
    EXPECT_EQ(gpu.staticBufferBytes(),0);
}

TEST(VulkanPreview, LargeWorldReservationRequiresKnownDeviceAndHostHeadroom) {
    constexpr qint64 mib = 1ll<<20;
    EXPECT_FALSE(fitsLargeWorld(300*mib,-1,4096*mib));
    EXPECT_FALSE(fitsLargeWorld(300*mib,4096*mib,0));
    EXPECT_FALSE(fitsLargeWorld(640*mib,2304*mib-1,4096*mib));
    EXPECT_FALSE(fitsLargeWorld(640*mib,4096*mib,2944*mib-1));
    EXPECT_FALSE(fitsLargeWorld(640*mib+1,4096*mib,4096*mib));
    EXPECT_TRUE(fitsLargeWorld(640*mib,2304*mib,2944*mib));
}

TEST(VulkanPreview, LargeBudgetKeepsWorldAbove256MiBResident) {
    if (sizeof(void*)<8 || QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({64,-8,-8},{72,8,8},"GRID"));
    ASSERT_TRUE(draft.addBox({-72,-8,-8},{-64,8,8},"GRID"));
    auto scene = BrushScene::build(draft);
    auto behind = scene.brushes.last();
    EditorCamera camera{{0,0,0},0,0};
    camera.profile = camera.cacheStaticBrushes = camera.largeCache = camera.spatialCulling = camera.cacheDenseWorld = true;
    WalkGpu gpu(BrushApi::Vulkan);
    QImage tile(16,16,QImage::Format_ARGB32);
    for (int y=0;y<16;++y)
        for (int x=0;x<16;++x) tile.setPixel(x,y,qRgb(13*x,15*y,93));
    QHash<QString,QImage> textures{{"GRID",tile}};
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{96,96},textures,-1,-1,{},{},RenderStyle::Shaded,true);
    };
    const auto reference = draw();
    ASSERT_FALSE(reference.isNull());
    const auto stats = gpu.stats();
    if (stats.heapBudget-stats.heapUsage < (3ll<<30)) GTEST_SKIP();
    gpu.discardDocument();
    // Each box has 12 triangles. Stay above 256 MiB even with compact vertices.
    constexpr int boxCount = (260ll << 20) / (36 * sizeof(CompactWorldVertex)) + 1;
    for (int i=2;i<boxCount;++i) {
        behind.index = i;
        scene.brushes.append(behind);
    }
    EXPECT_EQ(reference,draw());
    EXPECT_GT(gpu.staticBufferBytes(),256ll<<20);
    EXPECT_EQ(gpu.stats().geometryBytes,gpu.staticBufferBytes());
    camera.yaw = 5;
    EXPECT_NE(reference,draw());
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    camera.yaw = 0;
    const auto front=scene.brushes.first();
    scene.brushes[0]=behind;
    scene.brushes[0].index=front.index;
    EXPECT_NE(reference,draw());
    scene.brushes[0]=front;
    EXPECT_EQ(reference,draw());
    gpu.discardDocument();
    EXPECT_EQ(gpu.staticBufferBytes(),0);
}

TEST(VulkanPreview, DenseShadedWorldReusesGeometryDuringFastMotion) {
    if (sizeof(void*)<8 || QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({64,-8,-8},{72,8,8},"GRID"));
    ASSERT_TRUE(draft.addBox({-72,-8,-8},{-64,8,8},"GRID"));
    auto scene = BrushScene::build(draft);
    auto behind = scene.brushes.last();
    for (int i=2;i<96000;++i) {
        behind.index = i;
        scene.brushes.append(behind);
    }
    ASSERT_GT(scene.brushes.size()*36*sizeof(BrushGpuVertex),192u<<20);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.largeCache = camera.spatialCulling = camera.cacheDenseWorld = true;
    WalkGpu gpu(BrushApi::Vulkan);
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{96,96},{},-1,-1,{},{},RenderStyle::Shaded,true);
    };
    const auto first = draw();
    ASSERT_FALSE(first.isNull());
    camera.eye.setX(32);
    camera.yaw = 5;
    EXPECT_NE(first,draw());
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    camera.eye.setX(0);
    camera.yaw = 0;
    EXPECT_EQ(first,draw());
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    gpu.discardDocument();
    EXPECT_EQ(gpu.staticBufferBytes(),0);
}

TEST(VulkanPreview, LargeStreamSelectionMatchesSerialPixelsAcrossChunks) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-8,-8},{48,8,8},"GRID"));
    auto scene = BrushScene::build(draft);
    auto box = scene.brushes.first();
    BrushKeys keys;
    for (int i=1;i<=34000;++i) {
        box.index = i;
        scene.brushes.append(box);
        if (i%2) keys.insert({0,i});
    }
    QImage tile(4,4,QImage::Format_RGBA8888);
    tile.fill(qRgb(89,180,150));
    const QHash<QString,QImage> textures{{"GRID",tile}};
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    SurfacePreview empty;
    auto draw = [&](bool serial) {
        camera.surfacePreview = serial ? &empty : nullptr;
        return renderMapGpu(gpu,scene,camera,{96,96},textures,-1,-1,keys,{},RenderStyle::Shaded,true);
    };
    for (bool selected : {false,true}) {
        if (selected) keys.insert({0,0});
        const auto reference = draw(true);
        ASSERT_FALSE(reference.isNull());
        EXPECT_EQ(draw(false),reference);
    }
}

TEST(VulkanPreview, PickingReadbackPreservesBlackAndBackgroundThroughLastPixel) {
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({48,-8,-8},{52,8,8},"BLACK"));
    auto scene = BrushScene::build(draft);
    scene.points = {{31,{64,32,0},"info_target"}};
    EditorCamera camera{{0,0,0},0,0};
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::black);
    QHash<QString,QImage> textures{{"BLACK",tile}};
    WalkGpu gpu(BrushApi::Vulkan);
    for (int width : {160,161,162,163}) {
        const QSize size(width,101);
        QImage ids;
        camera.pointIds = nullptr;
        const auto expected = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false);
        ASSERT_FALSE(expected.isNull());
        camera.pointIds = &ids;
        const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false);
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(frame,expected);
        EXPECT_EQ(frame.pixel(width/2,50),qRgb(0,0,0));
        EXPECT_NE(frame.pixel(width-1,100),qRgb(0,0,0));
        ASSERT_EQ(ids.size(),size);
        EXPECT_EQ(ids.pixel(width-1,100),0u);
        bool found = false;
        for (int x=0;x<width;++x) found |= ids.pixel(x,50)==32u;
        EXPECT_TRUE(found);
    }
}

TEST(VulkanPreview, LegacyMarkerPicksMatchFullPlaneAtEdgesAndBehindWalls) {
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "light" "origin" "80 24 8"}
        {"classname" "light" "origin" "80 -24 8"})").value());
    ASSERT_TRUE(draft.addBox({48,-36,-24},{52,-4,24},"GRID"));
    const auto scene=BrushScene::build(draft);
    ASSERT_EQ(scene.points.size(),2);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes=camera.largeCache=camera.batchTextures=true;
    const QSize size(83,61);
    QImage ids;
    camera.pointIds=&ids;
    for (const auto style : {RenderStyle::LegacyLighting,RenderStyle::RayLighting,RenderStyle::Textured}) {
        camera.spatialCulling=false;
        ASSERT_FALSE(renderMap(scene,camera,size,{},-1,-1,0,{},{},style).isNull());
        camera.spatialCulling=true;
        int visible=0;
        for (int y=0;y<size.height();++y) for (int x=0;x<size.width();++x) {
            const int expected=int(ids.pixel(x,y))-1;
            if (expected>=0) {
                ++visible;
                EXPECT_EQ(expected,draft.entityIdAt(1));
            }
            ASSERT_EQ(pickMapPoint(scene,camera,size,{x,y},{},0,style),expected) << x << "," << y;
        }
        EXPECT_GT(visible,0);
    }
}

TEST(VulkanPreview, ResidentLightingTracksLampMaterialsAndSelection) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({80,-64,-60},{92,0,60},"WALL"));
    ASSERT_TRUE(draft.addBox({80,0,-60},{92,64,60},"ROCK"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"targetname","lamp"},
        {"origin","16 24 18"},{"_light","255 170 100 500"}}));
    auto scene=BrushScene::build(draft);
    WalkLighting lighting(draft,scene,{},WalkLighting::Shadows::DirectLight);
    scene.points.clear();
    EditorCamera camera{{0,0,0},0,0};
    camera.lighting=&lighting;
    camera.largeCache=camera.batchTextures=camera.profile=true;
    WalkGpu cached, streamed;
    QImage tile(8,8,QImage::Format_RGBA8888);
    tile.fill(qRgb(200,160,88));
    QHash<QString,QImage> textures{{"WALL",tile}};
    tile.fill(qRgb(33,148,220));
    textures.insert("ROCK",tile);
    auto draw=[&](bool reuse,int brush=-1) {
        camera.cacheStaticBrushes=reuse;
        return renderMapGpu(reuse ? cached : streamed,scene,camera,{160,96},textures,0,brush,
                            {},{},RenderStyle::LegacyLighting,true).convertToFormat(QImage::Format_RGB32);
    };
    auto compare=[&](const QImage& actual, const QImage& reference) {
        ASSERT_FALSE(actual.isNull());
        ASSERT_EQ(actual.size(),reference.size());
        int worst=0;
        for (int y=0;y<actual.height();++y)
            for (int x=0;x<actual.width()*4;++x)
                worst=std::max(worst,std::abs(actual.constScanLine(y)[x]-reference.constScanLine(y)[x]));
        EXPECT_LE(worst,1);
    };
    const auto initial=draw(true);
    compare(initial,draw(false));
    // prepareLitBrushes streams on x86 even when the camera requests a large cache.
    constexpr bool resident = sizeof(void*) == 8;
    if constexpr (resident) {
        ASSERT_GT(cached.staticBufferBytes(),0);
        EXPECT_EQ(cached.stats().draws,1);
    } else {
        ASSERT_EQ(cached.staticBufferBytes(),0);
        EXPECT_GT(cached.stats().draws,0);
    }
    auto checkGeometry = [&] {
        if constexpr (resident) {
            EXPECT_EQ(cached.stats().geometryBytes,0);
        } else {
            EXPECT_GT(cached.stats().geometryBytes,0);
            EXPECT_EQ(cached.staticBufferBytes(),0);
        }
    };
    camera.eye.setY(5);
    compare(draw(true),draw(false));
    checkGeometry();
    if constexpr (resident) {
        EXPECT_EQ(cached.stats().textureBytes,0);
    } else {
        EXPECT_GT(cached.stats().textureBytes,0);
        EXPECT_EQ(cached.stats().textureBytes,streamed.stats().textureBytes);
    }
    compare(draw(true,1),draw(false,1));
    checkGeometry();
    camera.eye.setY(0);
    ASSERT_TRUE(lighting.toggle("lamp"));
    const auto dark=draw(true);
    EXPECT_NE(initial,dark);
    checkGeometry();
    EXPECT_GT(cached.stats().textureBytes,0);
    compare(dark,draw(false));
    textures["ROCK"].fill(Qt::magenta);
    compare(draw(true),draw(false));
    auto relit=BrushScene::build(draft);
    WalkLighting replacement(draft,relit,{},WalkLighting::Shadows::DirectLight);
    camera.lighting=&replacement;
    compare(draw(true),draw(false));
    cached.discardDocument();
    compare(draw(true),draw(false));
}

TEST(VulkanPreview, SlicedLightingRechecksBudgetSceneAndLampBeforeUpload) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-32,-32,-8},{32,32,0},"FLOOR"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","0 0 48"},
        {"targetname","lamp"},{"_light","255 170 100 500"}}));
    const auto scene=BrushScene::build(draft);
    WalkLighting direct(draft,scene,{},WalkLighting::Shadows::DirectLight);
    WalkLighting sliced(draft,scene,{},WalkLighting::Shadows::DirectLight);
    WalkLightmap original,prepared,denied;
    std::vector<WalkLighting::AtlasTile> tiles;
    ASSERT_TRUE(direct.bakePreview(scene,original,tiles));
    const auto budget=original.colors.size();
    ASSERT_GT(budget,0);
    auto finish=[&](const BrushScene& world) {
        int steps=0;
        while (sliced.advancePreview(world,4<<20)) ASSERT_LT(++steps,256);
    };
    ASSERT_NO_FATAL_FAILURE(finish(scene));
    ASSERT_TRUE(sliced.bakePreview(scene,prepared,tiles,budget));
    EXPECT_TRUE(prepared.colors==original.colors);
    EXPECT_FALSE(sliced.bakePreview(scene,denied,tiles,budget-1));
    EXPECT_TRUE(denied.colors.isEmpty());
    ASSERT_NO_FATAL_FAILURE(finish(scene));
    ASSERT_TRUE(sliced.toggle("lamp"));
    ASSERT_TRUE(sliced.bakePreview(scene,prepared,tiles));
    EXPECT_FALSE(prepared.colors==original.colors);
    ASSERT_NO_FATAL_FAILURE(finish(scene));
    ASSERT_TRUE(draft.addBox({64,64,0},{128,128,24},"WALL"));
    const auto replacement=BrushScene::build(draft);
    ASSERT_TRUE(sliced.bakePreview(replacement,prepared,tiles));
    EXPECT_EQ(tiles.size(),12u);
}

TEST(VulkanPreview, RejectsOverBudgetAtlasBeforeAllocatingPixels) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-32,-32,-8},{32,32,0},"FLOOR"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","0 0 48"}}));
    auto scene=BrushScene::build(draft);
    WalkLighting light(draft,scene,{},WalkLighting::Shadows::DirectLight);
    WalkLightmap fit, denied;
    std::vector<WalkLighting::AtlasTile> tiles;
    ASSERT_TRUE(light.bakePreview(scene,fit,tiles));
    ASSERT_GT(fit.colors.size(),0);
    EXPECT_FALSE(light.bakePreview(scene,denied,tiles,fit.colors.size()-1));
    EXPECT_TRUE(denied.colors.isEmpty());
    EXPECT_TRUE(light.bakePreview(scene,denied,tiles,fit.colors.size()));
    EXPECT_EQ(denied.colors.size(),fit.colors.size());
}

TEST(VulkanPreview, DensePointLightsMatchIndividualFacesWithAndWithoutShadows) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-264,-212,-16},{280,240,0},"FLOOR"));
    for (int i=0;i<12;++i) {
        const double x=-226+38*i;
        ASSERT_TRUE(draft.addBox({x,-56,0},{x+25,64,117},"WALL"));
    }
    for (int i=0;i<144;++i)
        ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},
            {"origin",QString("%1 %2 %3").arg((i%12)*48-264).arg((i/12)*40-212).arg(i%3 ? 176 : 64)},
            {"_light","84 137 239 32"}}));
    const auto world=BrushScene::build(draft);
    WalkGpu gpu;
    for (auto mode : {WalkLighting::Shadows::DirectLight,WalkLighting::Shadows::HardwareOnly}) {
        const auto device=mode==WalkLighting::Shadows::HardwareOnly ? gpu.rayDevice() : nullptr;
        if (mode==WalkLighting::Shadows::HardwareOnly && !device) continue;
        WalkLighting batched(draft,world,{},mode,device);
        WalkLighting individual(draft,world,{},mode,device);
        std::vector<WalkLighting::SurfaceRequest> requests;
        for (const auto& solid : world.brushes) {
            for (int face=0;face<solid.faces.size();++face) {
                const auto normal=solid.faces.at(face).inward;
                int axis=0;
                for (int j=1;j<3;++j)
                    if (std::abs(normal[j])>std::abs(normal[axis])) axis=j;
                requests.push_back({&solid,face,axis,{}});
            }
        }
        batched.sampleSurfaces(requests,true,false);
        ASSERT_FALSE(batched.hardwareFailed());
        // Repeat on a cold atlas. Every tile must preserve light addition order.
        if (device) {
            WalkLighting cold(draft,world,{},mode,device);
            auto again=requests;
            for (auto& request : again) request.result={};
            cold.sampleSurfaces(again,true,false);
            ASSERT_FALSE(cold.hardwareFailed());
            for (size_t i=0;i<again.size();++i)
                ASSERT_EQ(again[i].result.colors,requests[i].result.colors);
        }
        for (const auto& request : requests) {
            const auto* ref=individual.surface(*request.brush,request.faceIndex,request.axis);
            ASSERT_NE(ref,nullptr);
            ASSERT_FALSE(ref->colors.isEmpty());
            ASSERT_TRUE(request.result.colors==ref->colors) << request.brush->index << " face " << request.faceIndex;
        }
    }
}

TEST(VulkanPreview, DynamicAtlasReusesVisibilityAcrossLampChanges) {
    QFile file(qEnvironmentVariable("GAMS_DYNAMIC_ATLAS_CSV"));
    const bool measure=!file.fileName().isEmpty();
    if (measure) ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream out(&file);
    if (measure) out<<"ray,step,ns,texels,hash\n";
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-512,-512,-16},{512,512,0},"FLOOR"));
    for (int i=0;i<36;++i) {
        const double x=144*(i%6)-380,y=144*(i/6)-380;
        ASSERT_TRUE(draft.addBox({x,y,0},{x+40,y+40,128},"WALL"));
    }
    for (int i=0;i<16;++i)
        ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},
            {"origin",QString("%1 %2 192").arg(i%4*240-360).arg(i/4*240-360)},
            {"targetname",i%2 ? "lamp" : "fixed"},{"_light","255 170 100 500"}}));
    const auto scene=BrushScene::build(draft);
    WalkGpu gpu;
    for (bool ray : {false,true}) {
        const auto device=ray ? gpu.rayDevice() : nullptr;
        if (ray && !device) continue;
        const auto mode=ray ? WalkLighting::Shadows::HardwareOnly : WalkLighting::Shadows::DirectLight;
        WalkLighting lighting(draft,scene,{},mode,device);
        if (ray) ASSERT_TRUE(lighting.hardwareShadows());
        std::array<QByteArray,2> expected;
        for (int step=0;step<(measure ? 41 : 4);++step) {
            if (step) ASSERT_TRUE(lighting.toggle("lamp"));
            WalkLightmap atlas;
            std::vector<WalkLighting::AtlasTile> tiles;
            QElapsedTimer timer;
            timer.start();
            ASSERT_TRUE(lighting.bakePreview(scene,atlas,tiles));
            const auto ns=timer.nsecsElapsed();
            ASSERT_FALSE(lighting.hardwareFailed());
            const auto hash=QCryptographicHash::hash(QByteArrayView(
                reinterpret_cast<const char*>(atlas.colors.constData()),atlas.colors.size()*sizeof(QVector3D)),
                QCryptographicHash::Sha256).toHex();
            if (step<2) expected[step]=hash;
            else ASSERT_EQ(hash,expected[step%2]);
            if (measure) out<<int(ray)<<','<<step<<','<<ns<<','<<atlas.colors.size()<<','<<hash<<'\n';
        }
        EXPECT_NE(expected[0],expected[1]);
        bool retained=false;
        const auto& floor=scene.brushes.first();
        for (int i=0;i<floor.faces.size();++i)
            retained |= lighting.cachedLightmap(floor,i)!=nullptr;
        EXPECT_TRUE(retained);
    }
}

TEST(VulkanPreview, FlickerAtlasMatchesColdBakeAndRejectsEditedFace) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-96,-96,-8},{96,96,0},"FLOOR"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"pattern","mazf"},
        {"origin","0 0 40"},{"_light","255 170 100 500"}}));
    const auto scene=BrushScene::build(draft);
    WalkLighting live(draft,scene,{},WalkLighting::Shadows::DirectLight);
    WalkLightmap atlas;
    std::vector<WalkLighting::AtlasTile> tiles;
    for (int step : {0,1,2,3,4,9,11}) {
        WalkLighting cold(draft,scene,{},WalkLighting::Shadows::DirectLight);
        const auto seconds=(step+.1)/10.;
        live.advance(seconds);
        cold.advance(seconds);
        WalkLightmap ref;
        ASSERT_TRUE(live.bakePreview(scene,atlas,tiles));
        ASSERT_TRUE(cold.bakePreview(scene,ref,tiles));
        EXPECT_TRUE(atlas.colors==ref.colors);
    }
    const auto& floor=scene.brushes.first();
    int hits=0;
    for (int i=0;i<floor.faces.size();++i) {
        if (!live.cachedLightmap(floor,i)) continue;
        ++hits;
        auto edited=floor;
        edited.faces[i].vertices[1]+=QVector3D(16,0,0);
        EXPECT_EQ(live.cachedLightmap(edited,i),nullptr);
        edited=floor;
        edited.faces[i].texture="STONE";
        EXPECT_EQ(live.cachedLightmap(edited,i),nullptr);
        EXPECT_NE(live.cachedLightmap(floor,i),nullptr);
    }
    EXPECT_GT(hits,0);
}

TEST(VulkanPreview, PointDispatchPreservesRoundingAcrossReadbackBoundary) {
    WalkGpu gpu;
    auto device=gpu.rayDevice();
    if (!device) GTEST_SKIP() << "No Vulkan ray queries";
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-128,-128,-8},{128,128,0},"FLOOR"));
    auto shadow=VulkanShadows::create(BrushScene::build(draft).brushes,device);
    ASSERT_TRUE(shadow);
    using Point=VulkanShadows::Point;
    std::vector<Point> lights, samples;
    for (int i=0;i<129;++i)
        lights.push_back({{float(i%17)*1.125f,float(i%7)*-3.5f,20.f+i*.25f},0,{.13f,.37f,.8f}});
    for (int i=0;i<2051;++i)
        samples.push_back({{float(i%81)-30.375f,float(i/81)*.875f,1.f},0,{0,0,1}});
    samples[2048].position=lights.front().position;
    std::vector<QVector3D> colors(samples.size());
    ASSERT_FALSE(shadow->shade(lights,samples,{}));
    ASSERT_TRUE(shadow->shade(lights,samples,colors));
    for (size_t i=0;i<samples.size();++i) {
        QVector3D sum(.18f,.18f,.18f);
        for (auto lamp : lights) {
            const auto d=lamp.position-samples[i].position;
            const auto gain=d.normalized().z()*(1.f/(1.f+d.lengthSquared()/16384.f));
            if (gain>=.0001f) sum+=lamp.value*gain;
        }
        ASSERT_EQ(colors[i],sum) << i;
    }
}

TEST(VulkanPreview, RepeatStaticPointBake) {
    if (!qEnvironmentVariableIsSet("GAMS_REPEAT_BAKE")) GTEST_SKIP();
    WalkGpu gpu;
    auto device=gpu.rayDevice();
    ASSERT_TRUE(device);
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    for (int i=0;i<32;++i)
        ASSERT_TRUE(draft.addBox({double(i*132),-128,-8},{double(i*132+128),128,0},"FLOOR"));
    for (int i=0;i<256;++i)
        ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},
            {"origin",QString("%1 %2 160").arg(i*16).arg(i%2 ? -64 : 64)},{"_light","80 140 220 150"}}));
    const auto scene=BrushScene::build(draft);
    WalkLighting light(draft,scene,{},WalkLighting::Shadows::HardwareOnly,device);
    std::vector<WalkLighting::SurfaceRequest> requests;
    for (const auto& b : scene.brushes)
        for (int f=0;f<b.faces.size();++f)
            if (b.faces[f].inward.z()<-.99f) requests.push_back({&b,f,2,{}});
    ASSERT_EQ(requests.size(),32);
    const auto original=requests;
    auto patch=scene.brushes.first();
    for (auto& v : patch.faces[requests.front().faceIndex].vertices) v.setX(v.x()+19);
    for (int i=0;i<30;++i) {
        requests=original;
        if (i%2) requests.front().brush=&patch;
        QElapsedTimer t;
        t.start();
        light.sampleSurfaces(requests,true,false);
        const auto ns=t.nsecsElapsed();
        ASSERT_FALSE(light.hardwareFailed());
        QByteArray data;
        for (const auto& r : requests) {
            ASSERT_FALSE(r.result.colors.isEmpty());
            for (auto color : r.result.colors)
                data.append(reinterpret_cast<const char*>(&color),sizeof(color));
        }
        qInfo("bake %d %lld %s",i,ns,QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex().constData());
    }
}

TEST(VulkanPreview, RepeatedShadowBatchesAndAtlasTiming) {
    WalkGpu gpu;
    const auto device=gpu.rayDevice();
    if (!device) GTEST_SKIP() << "No Vulkan ray queries";
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-128,-128,-8},{128,128,0},"FLOOR"));
    ASSERT_TRUE(draft.addBox({-8,-8,0},{8,8,64},"PILLAR"));
    for (int x : {-72,-40,40,72})
        ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},
            {"origin",QString("%1 24 96").arg(x)},{"_light","255 170 100 500"}}));
    auto scene=BrushScene::build(draft);
    auto shadow=VulkanShadows::create(scene.brushes,device);
    ASSERT_TRUE(shadow);
    const auto path=qEnvironmentVariable("GAMS_SHADOW_CSV");
    const bool measure=!path.isEmpty();
    QFile file(path);
    if (measure) ASSERT_TRUE(file.open(QIODevice::NewOnly|QIODevice::WriteOnly));
    auto record=[&](const char* name,int lap,qint64 ns,QByteArrayView data) {
        if (!measure) return;
        file.write(QByteArray(name)+','+QByteArray::number(lap)+','+QByteArray::number(ns)+','+
            QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex()+'\n');
    };
    QElapsedTimer clock;
    std::vector<ShadowRay> rays;
    for (int i=-1;i<(measure ? 96 : 6);++i) {
        const auto count=measure || i%2 ? VulkanShadows::batchCapacity : size_t(i+1);
        rays.resize(count);
        for (size_t j=0;j<count;++j)
            rays[j]={{(j+i)%2 ? 200.f : 30.f,4,80},128,{0,0,-1}};
        clock.start();
        for (size_t j=0;j<count;j+=3) rays[j].hit=ShadowRay::anyBlocker;
        ASSERT_TRUE(shadow->trace(rays));
        const auto elapsed=clock.nsecsElapsed();
        for (size_t j=0;j<count;++j) ASSERT_EQ(rays[j].hit<0,bool((j+i)%2));
        record("rays",i,elapsed,QByteArrayView(reinterpret_cast<const char*>(rays.data()),rays.size()*sizeof(ShadowRay)));
    }
    std::array<ShadowRay,1> hit{{{{30,4,80},128,{0,0,-1}}}};
    std::array<ShadowRay,2> miss{{{{200,4,80},128,{0,0,-1}},{{200,4,80},128,{0,0,-1}}}};
    ASSERT_TRUE(shadow->enqueue(hit));
    ASSERT_TRUE(shadow->enqueue(miss));
    EXPECT_FALSE(shadow->enqueue(hit));
    EXPECT_FALSE(shadow->collect(miss));
    ASSERT_TRUE(shadow->collect(hit));
    EXPECT_GE(hit[0].hit,0);
    ASSERT_TRUE(shadow->collect(miss));
    EXPECT_LT(miss[1].hit,0);
    EXPECT_FALSE(shadow->collect(hit));
    if (!measure) return;
    // Many independent tiles with identical geometry isolate query and atlas preparation.
    const auto floor=scene.brushes.first();
    for (int i=0;i<1024;++i) {
        auto tile=floor;
        tile.index=i+2;
        scene.brushes.append(tile);
    }
    WalkLighting light(draft,scene,{},WalkLighting::Shadows::HardwareOnly,device);
    ASSERT_TRUE(light.hardwareShadows());
    for (int lap=-1;lap<8;++lap) {
        WalkLightmap atlas;
        std::vector<WalkLighting::AtlasTile> tiles;
        clock.start();
        ASSERT_TRUE(light.bakePreview(scene,atlas,tiles));
        auto elapsed=clock.nsecsElapsed();
        ASSERT_TRUE(light.hardwareShadows());
        // Padding at the end of an atlas row has no defined value.
        QByteArray pixels;
        for (const auto& tile:tiles)
            pixels.append(reinterpret_cast<const char*>(&atlas.colors[tile.y*atlas.width+tile.x]),sizeof(QVector3D));
        record("atlas",lap,elapsed,pixels);
    }
}

TEST(VulkanPreview, ResidentLightingRayShadowMatchesStreamedOccluder) {
    WalkGpu gpu, reference;
    const auto device=gpu.rayDevice();
    if (!device) GTEST_SKIP() << "Viewport has no Vulkan ray-query device";
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({96,-100,-80},{100,100,80},"WALL"));
    ASSERT_TRUE(draft.addBox({55,-12,-16},{65,12,16},"BLOCK"));
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","light"},{"origin","10 44 4"},
                                                          {"_light","255 196 145 240"}}));
    auto scene=BrushScene::build(draft);
    WalkLighting rays(draft,scene,{},WalkLighting::Shadows::HardwareOnly,device);
    WalkLighting check(draft,scene,{},WalkLighting::Shadows::HardwareOnly,device);
    WalkLighting direct(draft,scene,{},WalkLighting::Shadows::DirectLight);
    ASSERT_TRUE(rays.hardwareShadows() && check.hardwareShadows());
    scene.points.clear();
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache=camera.profile=true;
    const QHash<QString,QImage> textures;
    auto draw=[&](WalkGpu& renderer,WalkLighting& light,bool cache) {
        camera.cacheStaticBrushes=cache;
        camera.lighting=&light;
        const auto style=&light==&direct ? RenderStyle::LegacyLighting : RenderStyle::RayLighting;
        return renderMapGpu(renderer,scene,camera,{192,120},textures,-1,-1,{},{},style,false)
            .convertToFormat(QImage::Format_RGB32);
    };
    const auto lit=draw(gpu,direct,true);
    ASSERT_FALSE(lit.isNull());
    for (int frame=0;frame<3;++frame) {
        camera.eye.setY(float(frame*3));
        const auto actual=draw(gpu,rays,true);
        const auto expected=draw(reference,check,false);
        ASSERT_FALSE(actual.isNull());
        ASSERT_EQ(expected.size(),actual.size());
        if (!frame) EXPECT_NE(lit,actual);
        else {
            EXPECT_EQ(gpu.stats().geometryBytes,0);
            EXPECT_EQ(gpu.stats().textureBytes,0);
        }
        int worst=0;
        for (int y=0;y<actual.height();++y)
            for (int x=0;x<actual.width()*4;++x)
                worst=std::max(worst,std::abs(actual.constScanLine(y)[x]-expected.constScanLine(y)[x]));
        EXPECT_LE(worst,1);
        EXPECT_TRUE(rays.hardwareShadows() && check.hardwareShadows());
    }
    if (sizeof(void*)<8 || !gpu.staticBufferBytes()) return;
    camera.eye.setY(0);
    const auto both=gpu.stats().textureCache;
    for (int cycle=0;cycle<3;++cycle) {
        EXPECT_EQ(draw(gpu,direct,true),lit);
        EXPECT_EQ(gpu.stats().textureBytes,0);
        EXPECT_EQ(gpu.stats().textureCache,both);
        const auto shadowed=draw(gpu,rays,true);
        EXPECT_NE(shadowed,lit);
        EXPECT_EQ(gpu.stats().textureBytes,0);
        EXPECT_EQ(gpu.stats().textureCache,both);
    }
    // A replacement preview must invalidate only its own lighting slot.
    ASSERT_TRUE(check.hardwareShadows());
    const auto previousRayFrame=draw(gpu,rays,true);
    EXPECT_EQ(draw(gpu,check,true),previousRayFrame);
    EXPECT_GT(gpu.stats().textureBytes,0);
    EXPECT_EQ(draw(gpu,direct,true),lit);
    EXPECT_EQ(gpu.stats().textureBytes,0);
    gpu.discardDocument();
    EXPECT_EQ(gpu.stats().textureCache,0);
    EXPECT_EQ(draw(gpu,direct,true),lit);
    EXPECT_GT(gpu.stats().textureBytes,0);
}

TEST(VulkanPreview, WalkShadingReusesTexturedWorldAndMatchesStreamedPixels) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({90,-60,-60}, {110,60,60}, "WALL"));
    ASSERT_TRUE(draft.addBox({32,-8,-8}, {48,8,8}, "ROCK"));
    const auto scene = BrushScene::build(draft);
    QImage tile(8,8,QImage::Format_RGBA8888);
    tile.fill(qRgb(95,176,205));
    const QHash<QString,QImage> textures{{"ROCK",tile}};
    WalkGpu cached(BrushApi::Vulkan), streamed(BrushApi::Vulkan);
    auto draw = [&](WalkGpu& gpu, RenderStyle style, bool reuse) {
        EditorCamera camera{{0,0,0},0,0};
        camera.largeCache = camera.profile = true;
        camera.cacheStaticBrushes = reuse;
        return renderMapGpu(gpu,scene,camera,{128,128},textures,-1,-1,{},{},style,false);
    };
    const auto base = draw(cached,RenderStyle::Textured,true);
    ASSERT_FALSE(base.isNull());
    ASSERT_GT(cached.staticBufferBytes(),0);
    for (auto style : {RenderStyle::Shaded,RenderStyle::Textured}) {
        const auto frame = draw(cached,style,true);
        EXPECT_EQ(cached.stats().rebuilds,0);
        EXPECT_EQ(cached.stats().geometryBytes,0);
        EXPECT_EQ(frame,draw(streamed,style,false));
        EXPECT_EQ(frame==base,style==RenderStyle::Textured);
    }
    EXPECT_NE(draw(cached,RenderStyle::Flat,true),base);
    EXPECT_EQ(cached.stats().rebuilds,1);
}
void checkVulkanAppend(int wallCount, bool streamedTail) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({80,-60,-60}, {96,60,60}, "WALL"));
    ASSERT_TRUE(draft.addBox({32,-8,-8}, {48,8,8}, "ROCK"));
    auto scene = BrushScene::build(draft);
    auto rock = scene.brushes.takeLast();
    auto wall = scene.brushes.takeFirst();
    for (int i=0;i<wallCount;++i) {
        wall.index = i;
        scene.brushes.append(wall);
    }
    WalkGpu cached(BrushApi::Vulkan), cold(BrushApi::Vulkan);
    QImage material(8,8,QImage::Format_RGBA8888);
    material.fill(Qt::green);
    QHash<QString,QImage> textures{{"ROCK",material}};
    auto draw = [&](WalkGpu& gpu, int selection, float yaw=0.f) {
        EditorCamera camera{{0,0,0},yaw,0};
        camera.largeCache = camera.profile = camera.cacheStaticBrushes = true;
        return renderMapGpu(gpu,scene,camera,{64,64},textures,0,selection,{},{},RenderStyle::Textured,true);
    };
    const auto base = draw(cached,-1);
    ASSERT_FALSE(base.isNull());
    if (streamedTail && cached.staticBufferBytes() < (63ll<<20)) GTEST_SKIP() << "Needs a large Vulkan heap";
    const auto originalBytes = cached.staticBufferBytes();
    rock.index = int(scene.brushes.size());
    scene.brushes.append(rock);
    textures.detach();
    const auto selected = draw(cached,rock.index);
    EXPECT_EQ(cached.stats().rebuilds,0);
    if (!streamedTail) {
        EXPECT_EQ(cached.stats().geometryBytes,36*sizeof(BrushGpuVertex));
        EXPECT_EQ(cached.staticBufferBytes(),originalBytes+36*sizeof(BrushGpuVertex));
    }
    EXPECT_NE(selected,base);
    EXPECT_EQ(selected,draw(cold,rock.index));
    EXPECT_NE(selected,draw(cached,-1));
    EXPECT_EQ(draw(cached,-1,180),draw(cold,-1,180));
    textures["ROCK"].fill(Qt::blue);
    EXPECT_EQ(draw(cached,-1),draw(cold,-1));
    EXPECT_EQ(cached.stats().rebuilds,1);
    scene.brushes.removeLast();
    EXPECT_EQ(draw(cached,-1),base);
    EXPECT_EQ(cached.stats().rebuilds,1);
}
TEST(VulkanPreview, AppendingToLargeWorldPreservesSelectionAndCulling) {
    checkVulkanAppend(31100,true); // Cross the 64 MiB resident prefix.
}
TEST(VulkanPreview, AppendingToResidentWorldOnlyUploadsNewFaces) {
    checkVulkanAppend(2400,false);
}
TEST(VulkanPreview, TransientBrushMatchesFullSceneAndLeavesNoCachedGeometry) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({90,-60,-60}, {110,60,60}, "WALL"));
    ASSERT_TRUE(draft.addBox({32,-8,-8}, {48,8,8}, "ROCK"));
    auto scene = BrushScene::build(draft);
    auto rock = scene.brushes.takeLast();
    rock.entity = -2;
    rock.index = 0;
    auto full = scene;
    full.brushes.append(rock);
    QImage tile(8,8,QImage::Format_RGBA8888);
    tile.fill(Qt::green);
    const QHash<QString,QImage> textures{{"ROCK",tile}};
    auto draw = [&](WalkGpu& gpu, const BrushScene& world, const SceneBrush* preview = nullptr) {
        EditorCamera camera{{0,0,0},0,0};
        camera.largeCache = camera.cacheStaticBrushes = camera.profile = true;
        camera.previewBrush = preview;
        return renderMapGpu(gpu,world,camera,{128,128},textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    WalkGpu gpu(BrushApi::Vulkan), reference(BrushApi::Vulkan);
    const auto base = draw(gpu,scene);
    ASSERT_FALSE(base.isNull());
    const auto visible = draw(gpu,scene,&rock);
    EXPECT_EQ(gpu.stats().rebuilds,0);
    EXPECT_NE(visible,base);
    EXPECT_EQ(visible,draw(reference,full));
    EXPECT_EQ(base,draw(gpu,scene));
    ASSERT_TRUE(draft.addBox({128,-8,-8}, {144,8,8}, "ROCK"));
    auto hidden = BrushScene::build(draft).brushes.constLast();
    hidden.entity = -2;
    EXPECT_EQ(base,draw(gpu,scene,&hidden));
    WalkGpu cold(BrushApi::Vulkan);
    EXPECT_EQ(visible,draw(cold,scene,&rock));
    EXPECT_EQ(base,draw(cold,scene));
}
TEST(VulkanWalls, MoreThanEightTexturesKeepOrderAndSurviveReuseAndFilteringChanges) {
    const auto doc = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(doc);
    const auto scene = BrushScene::build(MapDraft(doc.value()));
    const EditorCamera camera{{0,0,0}, 0, 0};
    QHash<QString, QImage> textures;
    for (int i = 0; i < 10; ++i) {
        QImage tex(4, 4, QImage::Format_RGBA8888);
        tex.fill(qRgb(20*i, 255-20*i, 80));
        textures.insert(QString::number(i), tex);
    }
    WalkGpu gpu;
    QImage image(200, 40, QImage::Format_RGB32);
    QList<float> depth;
    for (int frame = 0; frame < 4; ++frame) {
        ASSERT_TRUE(gpu.begin(image.size(), .5f, frame >= 2, false));
        const auto pass = gpu.prepareStaticBrushes(scene, camera, textures, RenderStyle::Textured, 0);
        ASSERT_EQ(pass, frame % 2 ? WalkGpu::BrushPass::Reuse : WalkGpu::BrushPass::Upload);
        if (pass == WalkGpu::BrushPass::Upload) {
            for (int i = 0; i <= 10; ++i) {
                // The last strip overlaps the first at equal depth. The first must win.
                const float y = 100.f - (i % 10) * 20.f;
                const auto& tex = textures.constFind(QString::number(i == 10 ? 5 : i)).value();
                gpu.face({{{100,y,20}}, {{100,y-20,20}}, {{100,y-20,-20}}, {{100,y,-20}}},
                         {0,0,i}, &tex, 0, 1, nullptr, false);
            }
        }
        ASSERT_TRUE(gpu.resolve(image, depth));
        for (int i = 0; i < 10; ++i)
            EXPECT_EQ(image.pixel(i*20+10, 20), textures.value(QString::number(i)).pixel(0,0)) << i;
    }
}
TEST(VulkanReadback, OverlayFrameOwnsReadbackWithoutWritingThroughOldImage) {
    const QSize size(129, 85);
    QList<QRgb> previous(size.width() * size.height(), qRgb(1,2,3));
    QImage frame(reinterpret_cast<uchar*>(previous.data()), size.width(), size.height(), QImage::Format_RGB32);
    QList<float> depth(previous.size());
    {
        WalkGpu gpu(BrushApi::Vulkan);
        ASSERT_TRUE(gpu.begin(size, .5f, false, false));
        gpu.face({{{-2,-2,8}}, {{2,-2,8}}, {{0,2,8}}}, {0,0,0}, nullptr, qRgb(0,0,0), 1, nullptr, false);
        ASSERT_TRUE(gpu.resolve(frame, depth));
        EXPECT_EQ(previous.first(), qRgb(1,2,3));
        EXPECT_EQ(previous[42*129+64], qRgb(1,2,3));
    }
    EXPECT_EQ(frame.pixel(64,42), qRgb(0,0,0));
    EXPECT_EQ(frame.pixel(128,84), qRgb(28,34,41));
    EXPECT_FLOAT_EQ(depth[42*129+64], 1.f/8);
    EXPECT_EQ(depth.last(), 0);
    auto overlay = frame;
    overlay.setPixel(64,42, qRgb(1,2,3));
    EXPECT_EQ(frame.pixel(64,42), qRgb(0,0,0));
}

void checkOverlayDepth(BrushApi api) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    auto scene = BrushScene::build(MapDraft(map.value()));
    scene.points.clear();
    WalkGpu gpu(api);
    MapModels models;
    EditorCamera camera{{0,0,60}, 0, 0};
    camera.cacheStaticBrushes = true;
    camera.models = &models;
    QImage ids;
    const QSize size(211, 133);
    const auto plane = size.width() * size.height() * 4;
    auto draw = [&] {
        return renderMapGpu(gpu, scene, camera, size, {}, -1, -1, {}, {}, RenderStyle::Flat, false);
    };
    const auto room = draw();
    ASSERT_FALSE(room.isNull());
    EXPECT_EQ(gpu.lastReadbackBytes(), plane);
    camera.pointIds = &ids;
    scene.points.append({7, {60,0,60}, "info_target"});
    const auto visible = draw();
    ASSERT_FALSE(visible.isNull());
    EXPECT_NE(visible, room);
    EXPECT_EQ(ids.pixel(105,66), 8u);
    EXPECT_EQ(gpu.lastReadbackBytes(), 2 * plane);
    ASSERT_EQ(gpu.overlayDepth().size(), size.width() * size.height());
    const auto* storage = gpu.overlayDepth().constData();
    scene.points.first().position.setX(200);
    EXPECT_EQ(draw(), room);
    EXPECT_EQ(gpu.overlayDepth().constData(), storage);
    EXPECT_EQ(ids.pixel(105,66), 0u);
    scene.points.first().position.setX(-60);
    ids.fill(0xffffffffu);
    EXPECT_EQ(draw(), room);
    EXPECT_EQ(ids.pixel(105,66), 0u);
    EXPECT_EQ(gpu.lastReadbackBytes(), plane);
    EXPECT_EQ(gpu.overlayDepth().capacity(), 0);
    camera.targetLinks = {{{160,20,60},{160,-20,60}}};
    EXPECT_EQ(draw(), room);
    EXPECT_EQ(gpu.lastReadbackBytes(), 2 * plane);
    camera.targetLinks.clear();
    scene.points.clear();
    camera.farClip = 1;
    const auto empty = draw();
    ASSERT_FALSE(empty.isNull());
    EXPECT_EQ(empty.pixel(105,66), qRgb(28,34,41));
    EXPECT_EQ(gpu.lastReadbackBytes(), plane);
    camera.farClip = 0;
    EXPECT_EQ(draw(), room);
}

TEST(VulkanReadback, OpaqueFramesSkipUnusedPlanesAndRestoreThemForOverlays) {
    checkOverlayDepth(BrushApi::Vulkan);
}
TEST(VulkanFiltering, CountOnlyGeneratedLevelsAndReleaseBeforeFirstDraw) {
    auto backend = makeVulkanBrushBackend();
    ASSERT_TRUE(backend->begin({32,32}, .5f, true, true, 0, false));
    const auto initial = backend->textureStats();
    QImage tile(12, 6, QImage::Format_RGBA8888);
    tile.fill(Qt::red);
    const auto solid = backend->colorTexture(tile);
    ASSERT_NE(solid, 0u);
    EXPECT_EQ(backend->mipBytes(solid), 0);
    tile.setPixelColor(11,5, Qt::blue);
    const auto opaque = backend->colorTexture(tile);
    ASSERT_NE(opaque, 0u);
    EXPECT_EQ(backend->mipBytes(opaque), 4 * (6*3 + 3*1 + 1*1));
    tile.setPixelColor(11,5, Qt::transparent);
    const auto masked = backend->colorTexture(tile);
    ASSERT_NE(masked, 0u);
    EXPECT_EQ(backend->mipBytes(masked), 0);
    for (auto id : {opaque, solid, masked}) backend->releaseTexture(id);
    EXPECT_EQ(backend->textureStats().live, initial.live);
    EXPECT_EQ(backend->textureStats().pending, initial.pending);
}

TEST(VulkanReadback, RetainedFrameSurvivesResizeRendererDestructionAndEditsToCopy) {
    QImage snapshot;
    const QSize size(127, 83);
    {
        WalkGpu gpu(BrushApi::Vulkan);
        MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(draft.addBox({64,-16,-16}, {72,16,16}, "BLACK"));
        const auto scene = BrushScene::build(draft);
        const EditorCamera camera{{0,0,0}, 0, 0};
        QImage black(2, 2, QImage::Format_ARGB32);
        black.fill(Qt::black);
        snapshot = renderMapGpu(gpu, scene, camera, size, {{"BLACK",black}}, -1,-1, {},{}, RenderStyle::Textured, false);
        ASSERT_FALSE(snapshot.isNull());
        // The light preview uses the medium-sized colour transfer path.
        const QSize medium(1004,647);
        const auto held=renderMapGpu(gpu,scene,camera,medium,{{"BLACK",black}},-1,-1,{},{},RenderStyle::Textured,false);
        ASSERT_EQ(held.size(),medium);
        const auto expected=held.copy();
        for (const auto next : {medium,medium,QSize(64,64), size, QSize(320,180)}) {
            const auto frame = renderMapGpu(gpu, {}, camera, next, {}, -1,-1, {},{}, RenderStyle::Flat, false);
            ASSERT_EQ(frame.size(), next);
            EXPECT_EQ(frame.pixel(0,0), qRgb(28,34,41));
            EXPECT_EQ(held,expected);
        }
    }
    auto copy = snapshot;
    copy.fill(Qt::red);
    EXPECT_EQ(snapshot.format(), QImage::Format_RGB32);
    EXPECT_EQ(snapshot.pixel(63,41), qRgb(0,0,0));
    EXPECT_EQ(snapshot.pixel(0,0), qRgb(28,34,41));
}

void fixedRoomTiming(BrushApi api) {
    const auto map = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(map);
    auto scene = BrushScene::build(MapDraft(map.value()));
    scene.points.clear();
    WalkGpu gpu(api);
    MapModels models;
    EditorCamera camera{{0,0,60}, 0, 0};
    camera.models = &models;
    const QSize size(1280,720);
    QImage ids;
    for (int mode = 0; mode < 3; ++mode) {
        camera.cacheStaticBrushes = mode != 0;
        camera.pointIds = mode ? &ids : nullptr;
        if (mode == 2) scene.points.append({7,{60,0,60},"info_target"});
        QElapsedTimer timer;
        QList<qint64> times;
        QImage image;
        for (int i = -30; i < 240; ++i) {
            timer.start();
            image = renderMapGpu(gpu, scene, camera, size, {}, -1, -1, {}, {}, RenderStyle::Flat, false);
            const auto ns = timer.nsecsElapsed();
            ASSERT_FALSE(image.isNull());
            if (i >= 0) times.append(ns);
        }
        std::sort(times.begin(), times.end());
        const auto hash = QCryptographicHash::hash(
            QByteArrayView(reinterpret_cast<const char*>(image.constBits()), image.sizeInBytes()), QCryptographicHash::Sha256);
        std::cout << gpu.device().toStdString() << " mode=" << mode << " bytes=" << gpu.lastReadbackBytes()
                  << " median_us=" << (times[119]+times[120])/2000. << " p95_us=" << times[227]/1000.
                  << " sha256=" << hash.toHex().constData() << std::endl;
        if (mode) EXPECT_EQ(ids.pixel(640,360), mode == 2 ? 8u : 0u);
    }
}

TEST(VulkanReadback, DISABLED_FixedRoomTiming) { fixedRoomTiming(BrushApi::Vulkan); }
TEST(VulkanLifetime, StationaryBrushSelectionPreservesStaticPassUntilSceneChanges) {
    const auto doc = MapDocument::read(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"));
    ASSERT_TRUE(doc);
    auto scene = BrushScene::build(MapDraft(doc.value()));
    scene.points.clear();
    ASSERT_FALSE(scene.brushes.isEmpty());
    const auto first = scene.brushes.constFirst().index;
    WalkGpu gpu(BrushApi::Vulkan), streamed(BrushApi::Vulkan);
    EditorCamera camera{{1,2,55}, 0,-3};
    const QSize size(209,131);
    QHash<QString,QImage> textures;
    auto draw = [&](WalkGpu& renderer, bool picked) {
        camera.cacheStaticBrushes = &renderer == &gpu;
        return renderMapGpu(renderer,scene,camera,size,textures,picked ? 0 : -1,picked ? first : -1,
                            picked ? BrushKeys{{0,first}} : BrushKeys{}, {},RenderStyle::Flat,true);
    };
    const auto original = draw(gpu,false);
    ASSERT_FALSE(original.isNull());
    const auto bytes = gpu.staticBufferBytes();
    ASSERT_GT(bytes,0);
    for (int n = 0; n < 4; ++n) {
        EXPECT_EQ(draw(gpu,true),draw(streamed,true));
        EXPECT_EQ(gpu.staticBufferBytes(),bytes);
        ASSERT_TRUE(gpu.begin(size,camera.focalRatio,false,true));
        EXPECT_EQ(gpu.prepareStaticBrushes(scene,camera,textures,RenderStyle::Flat,0), WalkGpu::BrushPass::Reuse);
        QImage image(size,QImage::Format_RGB32);
        QList<float> depth;
        ASSERT_TRUE(gpu.resolve(image,depth));
        EXPECT_EQ(draw(gpu,false),original);
    }
    draw(gpu,true);
    scene.brushes.removeLast();
    ASSERT_TRUE(gpu.begin(size,camera.focalRatio,false,true));
    EXPECT_NE(gpu.prepareStaticBrushes(scene,camera,textures,RenderStyle::Flat,0), WalkGpu::BrushPass::Reuse);
}

TEST(VulkanLifetime, TurningReusesStreamCapacityWithoutUploadingSpareVertices) {
    auto backend = makeVulkanBrushBackend();
    const QSize size(64,64);
    QImage image(size,QImage::Format_RGB32);
    QList<float> depth(size.width()*size.height());
    std::vector<BrushGpuVertex> vertices(9900);
    vertices[0] = {-4,-4,2,0,0,0,0,1,1,1};
    vertices[1] = {4,-4,2,0,0,0,0,1,1,1};
    vertices[2] = {0,4,2,0,0,0,0,1,1,1};
    ASSERT_TRUE(backend->begin(size,.5f,false,false,0,false));
    QImage red(2,2,QImage::Format_RGBA8888);
    red.fill(Qt::red);
    const auto id = backend->colorTexture(red);
    ASSERT_NE(id,0u);
    const BrushGpuBatch batches[] = {{id,0,0,3}};
    qint64 capacity = 0;
    for (int count : {9900,9996,9900}) {
        vertices.resize(count);
        ASSERT_TRUE(backend->begin(size,.5f,false,false,0,false));
        ASSERT_TRUE(backend->render(vertices,batches,WalkGpu::BrushPass::Stream,{},0,image,depth,nullptr));
        EXPECT_EQ(image.pixelColor(32,32),QColor(Qt::red));
        const auto stats = backend->stats();
        EXPECT_EQ(stats.geometryBytes,count*sizeof(BrushGpuVertex));
        if (!capacity) capacity = stats.bufferBytes;
        EXPECT_EQ(stats.bufferBytes,capacity);
        EXPECT_LE(stats.bufferBytes,stats.geometryBytes+1024*1024);
    }
    backend->releaseTexture(id);
}

TEST(VulkanLifetime, DropPendingTexturesAndUploadEachSurvivingTextureOnce) {
    auto backend = makeVulkanBrushBackend();
    const QSize size(64, 64);
    ASSERT_TRUE(backend->begin(size, .5f, false, false, 0, false));
    std::cout << backend->deviceName().toStdString() << std::endl;
    const auto initial = backend->textureStats();
    QImage rgba(2, 2, QImage::Format_RGBA8888);
    rgba.fill(Qt::red);
    const auto first = backend->colorTexture(rgba);
    for (int i = 0; i < 256; ++i) {
        const auto id = backend->colorTexture(rgba);
        ASSERT_NE(id, 0u);
        backend->releaseTexture(id);
    }
    EXPECT_EQ(backend->textureStats().pending, initial.pending + 1);
    EXPECT_EQ(backend->textureStats().live, initial.live + 1);
    const auto middle = backend->colorTexture(rgba);
    const auto tail = backend->colorTexture(rgba);
    ASSERT_TRUE(middle && tail);
    backend->releaseTexture(middle);
    backend->releaseTexture(tail); // The moved entry must now point at the vacated slot.
    EXPECT_EQ(backend->textureStats().pending, initial.pending + 1);
    const BrushGpuVertex vertices[] = {{-4,-4,2,0,0,0,0,1,1,1}, {4,-4,2,0,0,0,0,1,1,1}, {0,4,2,0,0,0,0,1,1,1}};
    QImage image(size, QImage::Format_RGB32);
    QList<float> depth(size.width() * size.height());
    for (int i = 0; i < 64; ++i) {
        const auto color = i % 2 ? Qt::green : Qt::red;
        rgba.fill(color);
        const auto discarded = backend->colorTexture(rgba);
        const auto id = i ? backend->colorTexture(rgba) : first;
        backend->releaseTexture(discarded);
        const BrushGpuBatch batches[] = {{id, 0, 0, 3}};
        for (int repeat = 0; repeat < 2; ++repeat) {
            ASSERT_TRUE(backend->begin(size, .5f, false, false, 0, false));
            ASSERT_TRUE(backend->render(vertices, batches, WalkGpu::BrushPass::Stream, {}, 0, image, depth, nullptr));
            ASSERT_EQ(image.pixelColor(32, 32), QColor(color));
            ASSERT_EQ(backend->textureStats().uploads, initial.pending + i + 1);
            ASSERT_EQ(backend->textureStats().pending, 0u);
        }
        backend->releaseTexture(id);
        ASSERT_EQ(backend->textureStats().live, initial.live);
    }
}

TEST(VulkanLifetime, LargeNativeUploadsKeepColoursAndMipLevelsAfterSourceRelease) {
    auto backend = makeVulkanBrushBackend();
    const QSize size(64, 64);
    QImage image(size, QImage::Format_RGB32);
    QList<float> depth(size.width() * size.height());
    for (bool filter : {true, false, true}) {
        ASSERT_TRUE(backend->begin(size,.5f,filter,false,0,false));
        const auto initial = backend->textureStats();
        std::vector<unsigned> ids;
        std::vector<BrushGpuVertex> vertices;
        std::vector<BrushGpuBatch> batches;
        for (int i = 0; i < 64; ++i) {
            QImage pixel(256, 128, QImage::Format_ARGB32);
            pixel.fill(qRgb(11+i, 99, 177-i));
            // Variation triggers filtering, without changing the centre texels.
            pixel.setPixel(0,0,qRgb(1,2,3));
            const auto id = backend->colorTexture(pixel);
            ASSERT_NE(id,0u);
            EXPECT_EQ(backend->mipBytes(id)>0,filter);
            ids.push_back(id);
            pixel.fill(Qt::black);
            const float left = (i%8)*.5f-2, top = (i/8)*.5f-2;
            batches.push_back({id,0,int(vertices.size()),6});
            // Alternate full-resolution sampling with a 256x128 texture
            // minified into an 8x8 tile, exercising the generated levels.
            for (int corner : {0,1,3,0,3,2}) {
                const float x = float(corner&1), y = float(corner>>1);
                vertices.push_back({left+x*.5f,top+y*.5f,2,i%2 ? x : .5f,i%2 ? y : .5f,0,0,1,1,1});
            }
        }
        for (int repeat=0; repeat<2; ++repeat) {
            if (repeat) ASSERT_TRUE(backend->begin(size,.5f,filter,false,0,false));
            ASSERT_TRUE(backend->render(vertices,batches,WalkGpu::BrushPass::Stream,{},0,image,depth,nullptr));
            EXPECT_EQ(backend->textureStats().pending,0u);
            EXPECT_EQ(backend->textureStats().uploads,initial.uploads+initial.pending+ids.size());
            for (int i=0; i<64; ++i)
                EXPECT_EQ(image.pixelColor(4+i%8*8,60-i/8*8),QColor(11+i,99,177-i));
        }
        for (auto id : ids) backend->releaseTexture(id);
        EXPECT_EQ(backend->textureStats().live,initial.live);
    }
}

TEST(VulkanLifetime, LightChangesReuseStorageOnlyForMatchingDimensions) {
    auto backend = makeVulkanBrushBackend();
    const QSize size(64,64);
    ASSERT_TRUE(backend->begin(size, .5f, false, false, 0, false));
    const auto initial = backend->textureStats();
    WalkLightmap light{0, 0, 1, 1, 2, 1, {{1,0,0}, {1,0,0}}};
    const auto id = backend->lightTexture(light);
    ASSERT_NE(id, 0u);
    const BrushGpuVertex triangle[] = {{-4,-4,2,0,0,0,0,1,1,1}, {4,-4,2,0,0,0,0,1,1,1}, {0,4,2,0,0,0,0,1,1,1}};
    const BrushGpuBatch batch[] = {{0,id,0,3}};
    QImage image(size, QImage::Format_RGB32);
    QList<float> depth;
    for (int i = 0; i < 3; ++i) {
        ASSERT_TRUE(backend->begin(size, .5f, false, false, 0, false));
        light.colors.fill(i % 2 ? QVector3D(1,0,0) : QVector3D(0,1,0));
        ASSERT_TRUE(backend->updateLightTexture(id, light));
        EXPECT_EQ(backend->textureStats().pending, (i ? 0 : initial.pending) + 1);
        ASSERT_TRUE(backend->render(triangle, batch, WalkGpu::BrushPass::Stream, {}, 0, image, depth, nullptr));
        EXPECT_EQ(image.pixelColor(32,32), QColor(i % 2 ? Qt::red : Qt::green));
        EXPECT_EQ(backend->textureStats().uploads, initial.pending + i + 1);
    }
    std::swap(light.width, light.height);
    EXPECT_FALSE(backend->updateLightTexture(id, light));
    std::swap(light.width, light.height);
    ASSERT_TRUE(backend->updateLightTexture(id, light));
    backend->releaseTexture(id);
    EXPECT_EQ(backend->textureStats().pending, 0u);
    EXPECT_FALSE(backend->updateLightTexture(id, light));
}

TEST(VulkanLifetime, WalkLightArraysKeepLayersIndependentAcrossTurnsAndDiscard) {
    WalkGpu gpu, reference;
    QList<float> depth;
    const QSize size(96,64);
    WalkQueue queue;
    queue.lightmaps.resize(96);
    queue.faces.resize(96);
    for (int i=0; i<96; ++i) {
        queue.faces[i].key = {0,i,0};
        auto& m = queue.lightmaps[i].result;
        m = {0,0,1,1,2,2,{{1,0,0},{0,1,0},{0,0,1},{i/96.f,1,1}}};
    }
    for (int step=0; step<6; ++step) {
        SCOPED_TRACE(step);
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        ASSERT_TRUE(reference.begin(size,.5f,false,false));
        if (step==2) queue.lightmaps[35].result.colors.fill({0,1,0});
        if (step==3) queue.lightmaps[38].result = {0,0,1,1,3,1,{{1,0,0},{1,0,1},{0,1,1}}};
        gpu.groupLightmaps(queue,0,queue.faces.size());
        if (!step) {
            EXPECT_LE(gpu.textureStats().live,3u);
            EXPECT_EQ(gpu.textureStats().pending,97u);
            gpu.discardDocument();
            EXPECT_EQ(gpu.textureStats().live,1u);
            EXPECT_EQ(gpu.stats().textureCache,0);
            continue;
        }
        for (int n=0; n<96; ++n) {
            const int i = step%2 ? n : 95-n;
            const float x = float(i%12*8-48), y = float(32-i/12*8);
            const QList<WalkViewVertex> quad{{{x,y,48},{},{0,0}},{{x+8,y,48},{},{1,0}},
                {{x+8,y-8,48},{},{1,1}},{{x,y-8,48},{},{0,1}}};
            for (auto* target : {&gpu,&reference})
                target->face(quad,queue.faces[i].key,nullptr,qRgb(255,255,255),1,
                             &queue.lightmaps[i].result,i%7==0);
        }
        const auto uploads = gpu.textureStats().uploads;
        QImage image, expected;
        ASSERT_TRUE(gpu.resolve(image,depth));
        ASSERT_TRUE(reference.resolve(expected,depth));
        EXPECT_EQ(image,expected);
        // All 96 original layers stay allocated while their siblings are
        // resident. The new size has a separate three-texel allocation.
        EXPECT_EQ(gpu.stats().textureCache,(96*4+(step>=3 ? 3 : 0))*16);
        if (step==1) EXPECT_LE(gpu.textureStats().live,3u);
        if (step==2 || step==3) EXPECT_EQ(gpu.textureStats().uploads,uploads+1);
        if (step>=4) EXPECT_EQ(gpu.textureStats().uploads,uploads);
    }
    gpu.discardDocument();
    EXPECT_EQ(gpu.textureStats().live,1u);
    EXPECT_EQ(gpu.stats().textureCache,0);
}

TEST(VulkanLifetime, BulkRelightingKeepsEveryTileAcrossPartialUpdatesAndResize) {
    WalkGpu gpu;
    QList<float> depth;
    std::array<WalkLightmap,96> lights;
    for (int step=0; step<5; ++step) {
        SCOPED_TRACE(step);
        QImage image;
        const int scale = step<3 ? 1 : 2;
        const QSize size(96*scale,64*scale);
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        ASSERT_TRUE(gpu.isVulkan());
        for (int i=0; i<96; ++i) {
            auto& light = lights[i];
            if (step!=2 || i%3) {
                const int width = 2+i%5;
                light = {0,0,1,1,width,2,QVector<QVector3D>(2*width)};
                QVector3D color;
                color[(step+i)%3] = 1;
                light.colors.fill(color);
            }
            const float x = float(i%12*8-48), y = float(32-i/12*8);
            const QList<WalkViewVertex> tile{{{x,y,48}},{{x+8,y,48}},{{x+8,y-8,48}},{{x,y-8,48}}};
            gpu.face(tile,{0,i,0},nullptr,qRgb(255,255,255),1,&light,false);
        }
        ASSERT_TRUE(gpu.resolve(image,depth));
        for (int i=0; i<96; ++i) {
            const QColor colors[]{Qt::red,Qt::green,Qt::blue};
            const int change = step==2 && i%3==0 ? 1 : step;
            EXPECT_EQ(image.pixelColor((i%12*8+4)*scale,(i/12*8+4)*scale),colors[(change+i)%3]);
        }
    }
}

TEST(VulkanLifetime, DiscardDocumentReleasesPendingAndRenderedTextures) {
    WalkGpu gpu;
    const QSize size(64,64);
    QImage output(size,QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> triangle{{{-4,-4,2}}, {{4,-4,2}}, {{0,4,2}}};
    for (int i = 0; i < 10; ++i) {
        QImage pixels(64,64,QImage::Format_RGBA8888);
        const QColor color(i%2 ? Qt::red : Qt::green);
        pixels.fill(color);
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        gpu.face(triangle,{0,0,0},&pixels,0,1,nullptr,false);
        if (i != 0) {
            ASSERT_TRUE(gpu.resolve(output,depth));
            EXPECT_EQ(output.pixelColor(32,32),color);
        }
        gpu.discardDocument();
        EXPECT_EQ(gpu.textureStats().live,1u);
        EXPECT_EQ(gpu.textureStats().pending,i == 0 ? 1u : 0u);
        EXPECT_EQ(gpu.stats().textureCache,0);
        EXPECT_EQ(gpu.staticBufferBytes(),0);
    }
}
TEST(VulkanLifetime, DiscardManyMaterialsKeepsOnlyFallbackAndAllowsNextScene) {
    WalkGpu gpu(BrushApi::Vulkan);
    const QSize size(64,64);
    QImage output(size,QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> triangle{{{-4,-4,2}}, {{4,-4,2}}, {{0,4,2}}};
    const int count = qEnvironmentVariableIsSet("GAMS_STRESS_DISCARD") ? 2048 : 64;
    for (int scene = 0; scene < 3; ++scene) {
        const QColor color(scene % 2 ? Qt::green : Qt::red);
        ASSERT_TRUE(gpu.begin(size,.5f,false,false));
        QList<QImage> images;
        images.reserve(count);
        for (int i = 0; i < count; ++i) {
            images.append(QImage(16,16,QImage::Format_RGBA8888));
            images.last().fill(color);
            gpu.face(triangle, {0,0,i}, &images.last(), 0, 1, nullptr, false);
        }
        ASSERT_TRUE(gpu.resolve(output,depth));
        ASSERT_TRUE(gpu.isVulkan());
        EXPECT_EQ(output.pixelColor(32,32),color);
        EXPECT_GE(gpu.textureStats().live, size_t(count));
        QElapsedTimer timer;
        timer.start();
        gpu.discardDocument();
        qInfo("discard_us=%lld textures=%d", qlonglong(timer.nsecsElapsed()/1000), count);
        EXPECT_EQ(gpu.textureStats().live,1u);
        EXPECT_EQ(gpu.textureStats().pending,0u);
    }
}
TEST(VulkanLifetime, PressureEvictsUnusedTexturesBeforeReuploadingVisibleOnes) {
    WalkGpu gpu(BrushApi::Vulkan);
    const QSize size(64, 64);
    QImage output(size, QImage::Format_RGB32);
    QList<float> depth;
    const QList<WalkViewVertex> triangle{{{-4,-4,2}}, {{4,-4,2}}, {{0,4,2}}};
    QList<QImage> images;
    for (int i = 0; i < 9; ++i) {
        QImage image(2048, 2048, QImage::Format_RGBA8888);
        image.fill(i == 0 ? Qt::red : Qt::green);
        images.append(image);
    }
    auto draw = [&](int first, int end) {
        ASSERT_TRUE(gpu.begin(size, .5f, false, false));
        for (int i = first; i < end; ++i)
            gpu.face(triangle, {0,0,i}, &images.at(i), 0, 1, nullptr, false);
        ASSERT_TRUE(gpu.resolve(output, depth));
        EXPECT_EQ(gpu.textureStats().pending, 0u);
    };
    draw(0, 1);
    EXPECT_EQ(output.pixelColor(32,32), QColor(Qt::red));
    draw(1, 9);
    const auto full = gpu.textureStats();
    ASSERT_EQ(full.live, 10u); // Nine 16 MiB images and the white fallback.
    draw(1, 9);
    EXPECT_EQ(output.pixelColor(32,32), QColor(Qt::green));
    EXPECT_EQ(gpu.textureStats().uploads, full.uploads);
    EXPECT_EQ(gpu.textureStats().live, 9u);
    draw(0, 9);
    const auto crowded = gpu.textureStats();
    draw(0, 9);
    EXPECT_EQ(gpu.textureStats().uploads, crowded.uploads + 1);
    EXPECT_EQ(gpu.textureStats().live, full.live);

    // Changing filtering invalidates all bindings. A cold lightmap alone can put
    // the next frame over budget, and should go before any visible color texture.
    ASSERT_TRUE(gpu.begin(size, .5f, true, false));
    ASSERT_EQ(gpu.textureStats().live, 1u);
    WalkLightmap light{0, 0, 1, 1, 1, 1, {{1, 1, 1}}};
    gpu.face(triangle, {0,0,0}, nullptr, qRgb(255,255,255), 1, &light, false);
    ASSERT_TRUE(gpu.resolve(output, depth));
    for (int repeat = 0; repeat < 2; ++repeat) {
        ASSERT_TRUE(gpu.begin(size, .5f, true, false));
        for (int i = 1; i < 9; ++i)
            gpu.face(triangle, {0,0,i}, &images.at(i), 0, 1, nullptr, false);
        ASSERT_TRUE(gpu.resolve(output, depth));
        EXPECT_EQ(gpu.textureStats().uploads, crowded.uploads + 10);
        EXPECT_EQ(gpu.textureStats().live, repeat ? 9u : 10u);
    }
}

class BrushRendererTest : public ::testing::TestWithParam<BrushApi> {};
const char* brushRendererName(const ::testing::TestParamInfo<BrushApi>& p) {
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
    if (p.param == BrushApi::Direct3D11) return "Direct3D11";
#else
    Q_UNUSED(p);
#endif
    return "Vulkan";
}
INSTANTIATE_TEST_SUITE_P(Hardware, BrushRendererTest, ::testing::ValuesIn(rendererCandidates(ViewRenderer::Automatic)),
                         brushRendererName);

TEST(PointPicking, SinglePixelMatchesFullIdImageIncludingOccludedAndBackgroundPixels) {
    BrushScene scene;
    scene.points = {{12, {80,0,0}, "light"}, {42, {120,0,0}, "light"}};
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    const QSize size(200, 100);
    QImage ids;
    camera.pointIds = &ids;
    renderMap(scene, camera, size, {}, -1, -1);
    ASSERT_EQ(ids.pixel(100,50), 13u);
    for (auto at : {QPoint(100,50), QPoint(101,51), QPoint(0,0), QPoint(198,99)})
        EXPECT_EQ(pickMapPoint(scene, camera, size, at, {}, 0, RenderStyle::Shaded), int(ids.pixel(at)) - 1);
}

TEST_P(BrushRendererTest, DiagnosticStylesUseLightmapSpacingAndSharedEdgeGroups) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"zhlt_texturestep\" \"8\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({64,-48,-32}, {80,0,32}, "WALL"));
    ASSERT_TRUE(draft.addBox({64,0,-32}, {80,48,32}, "WALL"));
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(), 2);
    ASSERT_EQ(scene.brushes[0].lightmapStep, 8);
    FaceSmoothingGroups groups;
    groups.update(scene.brushes);
    auto normalFace = [&](int brush, QVector3D normal) {
        const auto& faces = scene.brushes[brush].faces;
        return int(std::find_if(faces.begin(), faces.end(), [&](const auto& f) {return f.inward == normal;}) - faces.begin());
    };
    const auto a = normalFace(0, {1,0,0}), b = normalFace(1, {1,0,0}), c = normalFace(0, {0,0,1});
    ASSERT_LT(a, 6); ASSERT_LT(b, 6); ASSERT_LT(c, 6);
    EXPECT_EQ(groups.group({0,0,a}), groups.group({0,1,b}));
    EXPECT_NE(groups.group({0,0,a}), groups.group({0,0,c}));
    WalkGpu gpu(GetParam());
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.focalRatio = .5f;
    camera.cacheStaticBrushes = true;
    camera.smoothingGroups = &groups;
    const QSize size(128,96);
    auto draw = [&](RenderStyle style) {
        return renderMapGpu(gpu, scene, camera, size, {}, -1, -1, {}, {}, style, false);
    };
    const auto grid = draw(RenderStyle::LightmapGrid);
    ASSERT_FALSE(grid.isNull());
    const auto smooth = draw(RenderStyle::SmoothingGroups);
    ASSERT_FALSE(smooth.isNull());
    EXPECT_EQ(smooth.pixel(50,44), smooth.pixel(80,44));
    EXPECT_NE(grid, smooth);
    EXPECT_EQ(draw(RenderStyle::LightmapGrid), grid);
    int marked = 0;
    for (int x = 30; x < 94; ++x) {
        const auto rgb = grid.pixel(x,44);
        if (rgb == qRgb(245,58,44) || rgb == qRgb(77,238,68)) ++marked;
    }
    EXPECT_GE(marked, 8);
    for (auto& solid : scene.brushes) solid.lightmapStep = 16;
    const auto wider = draw(RenderStyle::LightmapGrid);
    EXPECT_NE(wider, grid);
    for (auto& solid : scene.brushes)
        for (auto& face : solid.faces) {
            face.u *= 2;
            face.v *= 2;
        }
    EXPECT_EQ(draw(RenderStyle::LightmapGrid), grid);
}

TEST(VulkanPreview, WireLinksMatchOcclusionAndReuseGeometry) {
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({60,-12,-15},{64,12,15},"WALL"));
    auto scene = BrushScene::build(draft);
    scene.points.append({7,{80,32,0},"info_target"});
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{},0,0};
    camera.focalRatio = .5f;
    camera.profile = camera.largeCache = true;
    const QSize size(240,160);
    QHash<QString,QImage> textures;
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Wireframe,false);
    };
    const auto plain = draw();
    ASSERT_FALSE(plain.isNull());
    for (auto kind : {TargetLine::Overview,TargetLine::Incoming,TargetLine::Outgoing}) {
        camera.targetLinks = {{{180,120,0},{120,-80,0},kind},
                              {{120,16,-100},{120,-16,100},kind},
                              {{30,22,12},{120,-80,-30},kind}};
        for (int i=0;i<2;++i) {
            const auto actual = draw();
            ASSERT_FALSE(actual.isNull());
            EXPECT_EQ(gpu.stats().geometryBytes,0);
            EXPECT_GT(gpu.stats().lines,0);
            EXPECT_EQ(actual.pixel(120,80),plain.pixel(120,80));
            const auto expected = renderMap(scene,camera,size,textures,-1,-1,0,{},{},RenderStyle::Wireframe);
            const auto color = camera.targetLinks.first().color();
            for (int y=0;y<size.height();++y) for (int x=0;x<size.width();++x)
                ASSERT_EQ(actual.pixel(x,y)==color,expected.pixel(x,y)==color) << x << "," << y;
            std::swap(camera.targetLinks.first().from,camera.targetLinks.first().to);
        }
    }
    camera.targetLinks = {{{120,12,0},{120,-12,0}}};
    EXPECT_EQ(draw(),plain);
    QImage mask(4,4,QImage::Format_ARGB32);
    mask.fill(Qt::transparent);
    textures.insert("WALL",mask);
    const auto through = draw();
    ASSERT_FALSE(through.isNull());
    EXPECT_EQ(through.pixel(120,80),qRgb(0,255,0));
    camera.farClip = 90;
    EXPECT_EQ(draw(),plain);
    // Only the final worker has a wall in front of the links.
    camera.farClip = 0;
    textures.clear();
    camera.targetLinks = {{{120,80,0},{120,-80,0}},{{120,0,75},{120,0,-75}}};
    const auto crossed = draw();
    ASSERT_FALSE(crossed.isNull());
    EXPECT_EQ(crossed.pixel(120,80),plain.pixel(120,80));
    auto wall = scene.brushes.takeLast();
    auto behind = wall;
    behind.low.setX(-64);
    behind.high.setX(-60);
    for (auto& face : behind.faces) for (auto& p : face.vertices) p.setX(p.x()-124);
    for (int i=1;i<=2048;++i) {
        behind.index = i;
        scene.brushes.append(behind);
    }
    scene.brushes.append(wall);
    EXPECT_EQ(draw(),crossed);
    EXPECT_EQ(draw(),crossed);
    EXPECT_FALSE(gpu.wireDepth().depths.empty());
    EXPECT_EQ(draw(),crossed);
    camera.yaw = 10;
    const auto rotated = draw();
    EXPECT_TRUE(gpu.wireDepth().depths.empty());
    EXPECT_EQ(draw(),rotated);
    EXPECT_EQ(draw(),rotated);
    camera.yaw = 0;
    scene.brushes.removeLast();
    const auto clear = draw();
    EXPECT_NE(clear,crossed);
    EXPECT_EQ(draw(),clear);
    EXPECT_EQ(draw(),clear);
    textures.insert("WALL",mask);
    EXPECT_EQ(draw(),clear);
    EXPECT_TRUE(gpu.wireDepth().depths.empty());
    gpu.discardDocument();
    EXPECT_TRUE(gpu.wireDepth().source.isEmpty());
}

TEST(VulkanPreview, StaticWireOcclusionKeepsVisibleLinksAcrossFrames) {
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({60,-6,-5},{64,6,5},"WALL"));
    auto scene = BrushScene::build(draft);
    const bool time = qEnvironmentVariableIsSet("GAMS_LINK_COMPARE");
    const auto solid = scene.brushes.first();
    for (int i=1;i<(time ? 17452 : 1024);++i) {
        auto copy = solid;
        copy.index = i;
        const QVector3D delta(5*(i%97),float((i%73-36)*8),float((i%23-11)*8));
        copy.low += delta;
        copy.high += delta;
        for (auto& face : copy.faces) {
            for (auto& p : face.vertices) p += delta;
            face.distance += QVector3D::dotProduct(face.inward,delta);
        }
        scene.brushes.append(copy);
    }
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{},0,0};
    camera.largeCache = camera.profile = true;
    camera.focalRatio = .5f;
    for (int i=0;i<64;++i)
        camera.targetLinks.append({{300,-200,float(2*i-64)},{300,200,float(64-2*i)}});
    const QHash<QString,QImage> images;
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{671,368},images,-1,-1,{},{},RenderStyle::Wireframe,false);
    };
    const auto expected = draw();
    ASSERT_FALSE(expected.isNull());
    EXPECT_EQ(draw(),expected);
    ASSERT_FALSE(gpu.wireDepth().depths.isEmpty());
    EXPECT_EQ(draw(),expected);
    if (time) for (int i=0;i<16;++i) {
        gpu.wireDepth() = {};
        QElapsedTimer clock;
        clock.start();
        const auto cold = draw();
        const auto coldUs = clock.nsecsElapsed()/1000;
        EXPECT_EQ(cold,expected);
        EXPECT_EQ(draw(),expected);
        clock.restart();
        const auto cached = draw();
        const auto hotUs = clock.nsecsElapsed()/1000;
        EXPECT_EQ(cached,expected);
        qInfo("occlusion_us=%lld cached_us=%lld",coldUs,hotUs);
    }
}

TEST(VulkanPreview, AnimatedWireLinkDepthKeepsStaticWalls) {
    if (QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({60,-6,-5},{64,6,5},"WALL"));
    auto scene = BrushScene::build(draft);
    const bool stress = qEnvironmentVariableIsSet("GAMS_LINK_COMPARE");
    auto copy = scene.brushes.first();
    for (int i=1;i<(stress ? 26178 : 512);++i) {
        auto wall = copy;
        wall.index = i;
        const QVector3D offset(i%47*6,(i%41-20)*12,(i%31-15)*11);
        wall.low += offset;
        wall.high += offset;
        for (auto& face : wall.faces) {
            face.distance += QVector3D::dotProduct(face.inward,offset);
            for (auto& v : face.vertices) v += offset;
        }
        scene.brushes.append(wall);
    }
    auto& effect = scene.brushes.first();
    effect.renderMode = 2;
    effect.renderAmount = 90;
    effect.renderEffect = 9;
    EditorCamera camera{{},0,0};
    camera.entityOpacity = camera.profile = camera.largeCache = true;
    camera.focalRatio = .5f;
    for (int i=0;i<555;++i)
        camera.targetLinks.append({{300,-200,float(i%181-90)},{300,200,float(90-i%181)}});
    const QHash<QString,QImage> images;
    WalkGpu gpu(BrushApi::Vulkan),reference(BrushApi::Vulkan);
    auto draw = [&](WalkGpu& target) {
        return renderMapGpu(target,scene,camera,{671,368},images,-1,-1,{},{},RenderStyle::Wireframe,false);
    };
    for (int i=0;i<(stress ? 14 : 5);++i) {
        camera.animationFrame = i;
        reference.wireDepth() = {};
        const auto expected = draw(reference);
        ASSERT_FALSE(expected.isNull());
        QElapsedTimer timer;
        timer.start();
        auto actual = draw(gpu);
        auto us = timer.nsecsElapsed()/1000;
        EXPECT_EQ(actual,expected);
        if (stress) qInfo("animated_wire_us=%lld",us);
    }
    EXPECT_FALSE(gpu.wireDepth().depths.isEmpty());
    camera.yaw += 15;
    EXPECT_EQ(draw(gpu),draw(reference));
    EXPECT_TRUE(gpu.wireDepth().depths.isEmpty());
}

TEST_P(BrushRendererTest, TargetLinksOnlyColorPixelsInFrontOfGeometry) {
    auto document = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(document);
    MapDraft draft(document.value());
    ASSERT_TRUE(draft.addBox({60,-28,-15}, {64,28,15}, "WALL"));
    const auto scene = BrushScene::build(draft);
    WalkGpu gpu(GetParam());
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.focalRatio = .5f;
    camera.cacheStaticBrushes = true;
    const QSize size(240,160);
    const auto green = qRgb(0,255,0);
    for (auto style : {RenderStyle::Textured, RenderStyle::RayLighting, RenderStyle::Wireframe}) {
        SCOPED_TRACE(int(style));
        auto frame = [&] {
            if (style == RenderStyle::Wireframe) return renderMap(scene,camera,size,{},-1,-1,0,{}, {},style);
            return renderMapGpu(gpu,scene,camera,size,{},-1,-1,{}, {},style,false);
        };
        camera.targetLinks.clear();
        const auto without = frame();
        ASSERT_FALSE(without.isNull());
        camera.targetLinks = {{{120,80,0}, {120,-80,0}}};
        const auto behind = frame();
        ASSERT_FALSE(behind.isNull());
        EXPECT_EQ(behind.pixel(50,80),green);
        EXPECT_EQ(behind.pixel(190,80),green);
        EXPECT_EQ(behind.pixel(120,80),without.pixel(120,80));
        // Both endpoints are behind the wall and project inside its silhouette.
        camera.targetLinks = {{{120,12,0}, {120,-12,0}}};
        EXPECT_EQ(frame(),without);
        // A slanted link crosses through the wall within its projected outline.
        camera.targetLinks = {{{30,20,0}, {120,-80,0}}};
        const auto crossing = frame();
        EXPECT_EQ(crossing.pixel(130,80),green);
        EXPECT_EQ(crossing.pixel(160,80),without.pixel(160,80));
        camera.farClip = 90;
        camera.targetLinks = {{{120,80,0}, {120,-80,0}}};
        EXPECT_EQ(frame(),without);
        camera.farClip = 0;
    }
}

TEST_P(BrushRendererTest, SelectedTargetArrowKeepsDirectionAndRespectsDepth) {
    auto document = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(document);
    MapDraft draft(document.value());
    ASSERT_TRUE(draft.addBox({60,-12,-15},{64,12,15},"WALL"));
    const auto scene = BrushScene::build(draft);
    WalkGpu gpu(GetParam());
    EditorCamera camera{{0,0,0},0,0};
    camera.focalRatio = .5f;
    auto frame = [&] {
        return renderMapGpu(gpu,scene,camera,{240,160},{},-1,-1,{}, {},RenderStyle::Textured,false);
    };
    const auto plain = frame();
    ASSERT_FALSE(plain.isNull());
    for (const auto kind : {TargetLine::Incoming,TargetLine::Outgoing}) {
        // The source is farther away. Depth clipping sorts the endpoints.
        TargetLine link{{180,120,0},{120,-80,0},kind};
        camera.targetLinks = {link};
        const auto image = frame();
        ASSERT_FALSE(image.isNull());
        EXPECT_EQ(image.pixel(120,80),plain.pixel(120,80));
        EXPECT_EQ(image.pixel(50,80),link.color());
        EXPECT_EQ(image.pixel(169,76),link.color());
        EXPECT_EQ(image.pixel(71,76),plain.pixel(71,76));
        std::swap(link.from,link.to);
        camera.targetLinks = {link};
        const auto reversed = frame();
        EXPECT_EQ(reversed.pixel(71,76),link.color());
        EXPECT_EQ(reversed.pixel(169,76),plain.pixel(169,76));
    }
    const TargetLine both{{180,120,0},{120,-80,0},TargetLine::Both};
    camera.targetLinks = {both};
    const auto mutual = frame();
    EXPECT_EQ(mutual.pixel(120,80),plain.pixel(120,80));
    EXPECT_EQ(mutual.pixel(71,76),both.color());
    EXPECT_EQ(mutual.pixel(169,76),both.color());
}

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
TEST_P(BrushRendererTest, VisibleStudioTrianglesSurviveClippedOriginAndPoseChanges) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"cycler\"\n\"origin\" \"0 0 0\"\n\"model\" \"workshop_fan.mdl\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value(), QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/test.map"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft, scene.points);
    ASSERT_TRUE(models.get(draft.entityIdAt(1)));
    EditorCamera camera;
    camera.models = &models;
    camera.eye = {-12,0,16};
    camera.yaw = 0;
    camera.pitch = 56;
    ASSERT_LT(QVector3D::dotProduct(-camera.eye, camera.forward()), 0);
    const QSize size(144,112);
    WalkGpu gpu(GetParam());
    auto draw = [&] {
        return renderMapGpu(gpu, scene, camera, size, {}, -1, -1, {}, {}, RenderStyle::Textured, false);
    };
    const auto still = draw();
    ASSERT_FALSE(still.isNull());
    if (gpu.isVulkan()) {
        camera.modelSeconds = .25;
        camera.largeCache = true;
        const auto posed = draw();
        const auto triangles = gpu.stats().triangles;
        for (int i=0;i<12;++i) scene.points.append(scene.points.first());
        EXPECT_EQ(draw(),posed);
        EXPECT_EQ(gpu.stats().modelDraws,1);
        EXPECT_EQ(gpu.stats().triangles,13*triangles);
        scene.points.resize(1);
        camera.modelSeconds = 0;
    }
    auto empty = still;
    empty.fill(qRgb(28,34,41));
    EXPECT_NE(still, empty);
    EXPECT_NE(renderMap(scene, camera, size, {}, -1, -1), empty);
    EXPECT_EQ(draw(), still);
    camera.modelSeconds = .25;
    EXPECT_NE(draw(), still);
    if (gpu.isVulkan()) {
        camera.spatialCulling = true;
        const auto posed = draw();
        EXPECT_EQ(gpu.stats().visibleModels,1);
        camera.eye.setX(10000);
        EXPECT_EQ(draw(),empty);
        EXPECT_EQ(gpu.stats().visibleModels,0);
        camera.eye.setX(-12);
        EXPECT_EQ(draw(),posed);
    }
    camera.modelSeconds = 0;
    EXPECT_EQ(draw(), still);
    camera.farClip = 1;
    EXPECT_EQ(draw(), empty);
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
        if (gpu.isVulkan()) {
            const auto reference = image;
            const auto referenceIds = ids;
            ASSERT_TRUE(gpu.begin(size, .5f, false, true));
            gpu.model(front, camera, {}, RenderStyle::Textured, 0x123456, true);
            gpu.model(rear, camera, {}, RenderStyle::Textured, 22, false);
            QList<float> noDepth;
            ASSERT_TRUE(gpu.resolve(image, noDepth, &ids));
            EXPECT_EQ(gpu.lastReadbackBytes(), 2 * image.sizeInBytes());
            EXPECT_EQ(image, reference);
            EXPECT_EQ(ids, referenceIds);
        }
    }
}
TEST_P(BrushRendererTest, GrowingInstanceCountKeepsBrushLightingAndPerInstanceIds) {
    WalkGpu gpu(GetParam());
    const QSize size(256, 144);
    QImage image(size, QImage::Format_RGB32), ids(size, QImage::Format_ARGB32);
    QList<float> depth(size.width() * size.height());
    EditorCamera camera;
    camera.eye = {};
    WalkLightmap light{0, 0, 1, 1, 2, 2, QVector<QVector3D>(4, QVector3D(.5f, 1, .5f))};
    const QList<WalkViewVertex> wall{{{-450,-300,400}, {}, {}}, {{450,-300,400}, {}, {}},
                                     {{450,300,400}, {}, {}}, {{-450,300,400}, {}, {}}};
    auto pixel = [](int i) { return QPoint(8 + 16 * (i % 16), 8 + 16 * (i / 16)); };
    // Cross two 64-block page boundaries, shrink the live set, then reuse all pages.
    for (int count : {62, 63, 126, 127, 7, 131}) {
        SCOPED_TRACE(count);
        if (!gpu.begin(size, .5f, count == 7, false)) {
            if (count == 62) GTEST_SKIP() << "Requested hardware backend unavailable";
            FAIL() << "Lost renderer";
        }
        gpu.face(wall, {0,0,0}, nullptr, qRgb(200,120,60), 1, &light, false);
        for (int i = 0; i < count; ++i) {
            const auto at = pixel(i);
            const QVector3D position(2.f * (at.x() - 128), 2.f * (72 - at.y()), 256);
            gpu.marker({1000 + i, position, "light"}, camera, {}, false);
        }
        ASSERT_TRUE(gpu.resolve(image, depth, &ids));
        for (int i = 0; i < count; ++i)
            ASSERT_EQ(ids.pixel(pixel(i)), quint32(1001 + i)) << i;
        EXPECT_EQ(ids.pixel(pixel(count)), 0u);
        EXPECT_EQ(image.pixelColor(pixel(count)), QColor(100,120,30));
    }
}
TEST_P(BrushRendererTest, RayScenesShareTheViewportDeviceAndOutliveItsRenderer) {
    auto renderer = std::make_unique<WalkGpu>(GetParam());
    auto device = renderer->rayDevice();
    if (!device) GTEST_SKIP() << "Viewport has no Vulkan ray-query device";
    ASSERT_TRUE(renderer->begin({80,60}, .5f, false, true));
    ASSERT_EQ(device, renderer->rayDevice());

    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-32,-32,-8}, {32,32,0}, "FLOOR"));
    auto geometry = BrushScene::build(draft);
    auto floor = VulkanShadows::create(geometry.brushes, device);
    ASSERT_TRUE(floor);
    for (auto& face : geometry.brushes.front().faces) face.texture = "SKY";
    auto sky = VulkanShadows::create(geometry.brushes, device);
    ASSERT_TRUE(sky);
    renderer.reset();
    device.reset();
    auto trace = [](VulkanShadows& scene, bool expectsSky) {
        ShadowRay rays[]{{{3,7,48}, 96, {0,0,-1}}, {{90,7,48}, 96, {0,0,-1}}};
        ASSERT_TRUE(scene.trace(rays));
        ASSERT_GE(rays[0].hit, 0);
        EXPECT_EQ(scene.sky(rays[0].hit), expectsSky);
        EXPECT_EQ(rays[1].hit, -1);
    };
    trace(*floor, false);
    std::vector<ShadowRay> rays(VulkanShadows::batchCapacity, {{3,7,48}, 96, {0,0,-1}});
    ASSERT_TRUE(floor->trace(rays));
    EXPECT_GE(rays.back().hit, 0);
    rays.emplace_back();
    EXPECT_FALSE(floor->trace(rays));
    floor.reset();
    trace(*sky, true);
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
                if (hardware && gpu.isVulkan() && transparent)
                    EXPECT_EQ(gpu.lastReadbackBytes(), frame.sizeInBytes());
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
TEST(VulkanWalkTools, HiddenWallStillBlocksTheWalkerAndCoplanarMaterialsSurvive) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-48,-64},{40,48,64},"CLIP"));
    ASSERT_TRUE(draft.addBox({64,-96,-96},{72,96,96},"WALL"));
    auto scene = BrushScene::build(draft);
    WalkEntities simulation(draft,scene);
    ASSERT_TRUE(simulation.scene().blocksCamera({36,0,0}));
    QImage red(8,8,QImage::Format_ARGB32), green(8,8,QImage::Format_ARGB32);
    red.fill(Qt::red);
    green.fill(Qt::green);
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    const auto check = [&](const BrushScene& world, const QString& name, bool hidden) {
        SCOPED_TRACE(name.toStdString());
        const QHash<QString,QImage> textures{{name.toUpper(),red},{"WALL",green}};
        for (bool cache : {false,true}) {
            camera.cacheStaticBrushes = cache;
            for (int mask : {0,walkHiddenGroups,walkHiddenGroups,0}) {
                const auto frame = renderMapGpu(gpu,world,camera,{96,64},textures,-1,-1,{},{},RenderStyle::Textured,false,mask);
                ASSERT_TRUE(gpu.isVulkan());
                ASSERT_FALSE(frame.isNull());
                EXPECT_EQ(frame.pixel(48,32),mask && hidden ? qRgb(0,255,0) : qRgb(255,0,0));
            }
        }
    };
    check(simulation.scene(),"CLIP",true);
    // Only one face is a tool. The rest of the brush stays visible.
    scene.brushes[0].displayGroups = 0;
    for (auto& face : scene.brushes[0].faces) face.texture = "WALL";
    const auto checkFace = [&](const QString& name, bool hidden) {
        for (auto& face : scene.brushes[0].faces)
            if (face.inward.x()>.99f) face.texture = name;
        check(scene,name,hidden);
    };
    for (const auto* name : {"AAATRIGGER","bevel","CLIP","HINT","oRiGiN","SKIP","NULL","NODRAW","SOLIDHINT",
                             "PLAYERCLIP","MONSTERCLIP","TRIGGER","CLIPBEVEL","CLIPBEVELBRUSH","CLIPHULL1",
                             "CLIPHULL2","CLIPHULL3","BEVELBRUSH","NOCLIP","NULLNOCLIP","BLACK_HIDDEN",
                             "BOUNDINGBOX","CONTENTEMPTY","CONTENTWATER"})
        checkFace(name,true);
    for (const auto* name : {"CLIPBOARD","ORIGIN2","SKY","!WATER"}) checkFace(name,false);
    // A hidden face must not cut the visible wall out of the coplanar cache.
    scene.brushes[0] = scene.brushes[1];
    scene.brushes[0].index = 0;
    for (auto& face : scene.brushes[0].faces)
        if (face.inward.x()>.99f) face.texture = "ORIGIN";
    check(scene,"ORIGIN",true);
}

TEST(VulkanToolTransparency, OnlySixExactNamesBlendAndVisibilityGroupsRemainIndependent) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-24,-24},{36,24,24},"FRONT"));
    ASSERT_TRUE(draft.addBox({64,-56,-56},{68,56,56},"WALL"));
    auto scene = BrushScene::build(draft);
    QImage red(8,8,QImage::Format_ARGB32), green(8,8,QImage::Format_ARGB32);
    red.fill(Qt::red);
    green.fill(Qt::green);
    const QSize size(96,64);
    const QPoint pixel(49,30);
    const auto style = RenderStyle::Textured;
    EditorCamera camera{{0,0,0},0,0};
    WalkGpu gpu(BrushApi::Vulkan);
    struct Case { const char* name; bool blend; int group; };
    const Case cases[] = {
        {"AAATRIGGER",true,TriggerGroup}, {"bevel",true,0}, {"CLIP",true,ClipGroup},
        {"HINT",true,HintGroup}, {"oRiGiN",true,0}, {"SKIP",true,HintGroup},
        {"NULL",false,NoDrawGroup}, {"NODRAW",false,NoDrawGroup}, {"SOLIDHINT",false,NoDrawGroup},
        {"PLAYERCLIP",false,ClipGroup}, {"MONSTERCLIP",false,ClipGroup}, {"TRIGGER",false,TriggerGroup},
        {"BEVELBRUSH",false,0}, {"CLIPBEVEL",false,0}, {"ORIGIN2",false,0}, {"FRONT",false,0}
    };
    for (const auto& test : cases) {
        SCOPED_TRACE(test.name);
        for (auto& face : scene.brushes[0].faces)
            if (face.inward.x()>.99f) face.texture = test.name;
        const QHash<QString,QImage> textures{{QString(test.name).toUpper(),red},{"WALL",green}};
        for (bool cache : {false,true}) {
            camera.cacheStaticBrushes = cache;
            for (bool enabled : {false,true,true,false}) {
                camera.transparentToolTextures = enabled;
                const auto expected = enabled && test.blend ? qRgb(128,127,0) : qRgb(255,0,0);
                const auto reference = renderMap(scene,camera,size,textures,-1,-1,0,{},{},style,false);
                const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},style,false);
                ASSERT_TRUE(gpu.isVulkan());
                ASSERT_FALSE(frame.isNull());
                EXPECT_EQ(reference.pixel(pixel),expected);
                EXPECT_EQ(frame.pixel(pixel),expected);
            }
        }
        camera.transparentToolTextures = true;
        const auto hit = pickMapSurface(scene,camera,size,pixel,textures,0,style);
        ASSERT_TRUE(hit);
        EXPECT_EQ(hit->brush,scene.brushes[0].index);
        const int hidden = test.group ? test.group : NoDrawGroup | HintGroup | ClipGroup | TriggerGroup;
        const auto filtered = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},style,false,hidden);
        ASSERT_FALSE(filtered.isNull());
        EXPECT_EQ(filtered.pixel(pixel),test.group ? qRgb(0,255,0) : test.blend ? qRgb(128,127,0) : qRgb(255,0,0));
    }
}
TEST(VulkanToolTransparency, AppendedBevelAndMovedOriginMatchColdFrames) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({80,-60,-60},{96,60,60},"WALL"));
    ASSERT_TRUE(draft.addBox({32,-8,-8},{48,8,8},"BEVEL"));
    ASSERT_TRUE(draft.addBox({32,-8,-8},{48,8,8},"ORIGIN"));
    ASSERT_TRUE(draft.addBox({32,4,-8},{48,20,8},"ORIGIN"));
    auto scene = BrushScene::build(draft);
    const auto wall = scene.brushes.takeFirst();
    const auto edits = std::exchange(scene.brushes,{});
    for (int i=0; i<2400; ++i) {
        scene.brushes.append(wall);
        scene.brushes.last().index = i;
    }
    QImage red(8,8,QImage::Format_ARGB32), green(8,8,QImage::Format_ARGB32);
    red.fill(Qt::red);
    green.fill(Qt::green);
    const QHash<QString,QImage> textures{{"BEVEL",red},{"ORIGIN",red},{"WALL",green}};
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = camera.cacheStaticBrushes = camera.transparentToolTextures = true;
    WalkGpu gpu(BrushApi::Vulkan);
    auto draw = [&](WalkGpu& renderer) {
        return renderMapGpu(renderer,scene,camera,{96,64},textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    const auto base = draw(gpu);
    ASSERT_FALSE(base.isNull());
    for (auto tool : edits) {
        tool.index = 2400;
        if (scene.brushes.size()==tool.index) scene.brushes.append(tool);
        else scene.brushes.last() = tool;
        WalkGpu cold(BrushApi::Vulkan);
        const auto expected = draw(cold);
        ASSERT_FALSE(expected.isNull());
        EXPECT_NE(expected,base);
        EXPECT_EQ(draw(gpu),expected);
        EXPECT_EQ(draw(gpu),expected);
    }
}
TEST(VulkanToolTransparency, CachedToolFacesFollowViewHiddenGroupsAndSceneEdits) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-22,-20},{36,22,20},"clip"));
    ASSERT_TRUE(draft.addBox({74,-60,-60},{78,60,60},"WALL"));
    auto scene = BrushScene::build(draft);
    QHash<QString,QImage> textures;
    for (const auto& name : {"CLIP","WALL","NULL"}) {
        QImage tile(8,8,QImage::Format_ARGB32);
        tile.fill(name[0]=='C' ? Qt::red : name[0]=='W' ? Qt::green : Qt::blue);
        textures.insert(name,tile);
    }
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.transparentToolTextures = true;
    WalkGpu gpu;
    auto draw = [&](int hidden) {
        return renderMapGpu(gpu,scene,camera,{192,108},textures,-1,-1,{},{},RenderStyle::Textured,false,hidden);
    };
    for (int mask : {0,int(ClipGroup),0,int(NoDrawGroup)}) {
        camera.eye = {0,0,0};
        auto first = draw(mask);
        ASSERT_FALSE(first.isNull());
        EXPECT_EQ(draw(mask),first);
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        camera.eye = {0,20,0};
        auto moved = draw(mask);
        gpu.discardDocument();
        EXPECT_EQ(draw(mask),moved);
        if (mask==ClipGroup)
            for (auto& face : scene.brushes[0].faces) face.texture = "null";
    }
}

TEST(VulkanToolTransparency, KeepsBackgroundHolesDepthAndPointIdsWhenSwitchingViews) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-48,-48}, {34,48,48}, "CLIP"));
    auto scene = BrushScene::build(draft);
    scene.points = {{31, {52,0,0}, "info_target"}};
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::red);
    QHash<QString,QImage> textures{{"CLIP",tile}};
    EditorCamera camera{{0,0,0}, 0, 0};
    camera.transparentToolTextures = camera.cacheStaticBrushes = true;
    QImage ids;
    camera.pointIds = &ids;
    WalkGpu gpu(BrushApi::Vulkan);
    for (bool filter : {false, true}) {
        camera.filter = filter;
        for (auto size : {QSize(211,133), QSize(320,180), QSize(211,133)}) {
            const QPoint at(size.width()/2, size.height()/2);
            // At x=14 the near face of the 16-unit marker fills the viewport.
            // Also check x=23, still in front of CLIP but with clear corners.
            for (int mode : {0,1,4,2,3,0}) {
                scene.points[0].position.setX(mode == 1 ? 14 : mode == 4 ? 23 : 52);
                textures["CLIP"].fill(mode == 2 ? Qt::transparent : Qt::red);
                const int hidden = mode == 3 ? ClipGroup : 0;
                const auto cpu = renderMap(scene,camera,size,textures,-1,-1,hidden,{},{},RenderStyle::Textured,false);
                const auto expectedId = ids.pixel(at);
                const auto expectedCorner = ids.pixel(3,5);
                EXPECT_EQ(expectedCorner, mode == 1 ? 32u : 0u);
                const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false,hidden);
                ASSERT_FALSE(frame.isNull());
                EXPECT_EQ(frame.pixel(at), cpu.pixel(at));
                EXPECT_EQ(frame.pixel(3,5), cpu.pixel(3,5));
                EXPECT_EQ(ids.pixel(at), expectedId);
                EXPECT_EQ(ids.pixel(at), mode ? 32u : 0u);
                EXPECT_EQ(ids.pixel(3,5), expectedCorner);
                if (mode == 1) {
                    EXPECT_EQ(ids.pixel(3,5), 32u);
                } else {
                    EXPECT_EQ(ids.pixel(3,5), 0u);
                }
                if (!mode) EXPECT_TRUE(gpu.overlayDepth().isEmpty());
            }
        }
    }
}

TEST(VulkanToolTransparency, DisjointFacesWithMixedOpacityKeepPointOrderAndSelection) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({48,-36,-12}, {50,-8,12}, "HINT"));
    ASSERT_TRUE(draft.addBox({48,8,-12}, {50,36,12}, "CLIP"));
    ASSERT_TRUE(draft.addBox({72,-90,-64}, {74,90,64}, "WALL"));
    auto scene = BrushScene::build(draft);
    scene.brushes[0].renderMode = 2;
    scene.brushes[0].renderAmount = 90;
    QImage tile(8,8,QImage::Format_ARGB32);
    QHash<QString,QImage> textures;
    for (const auto& name : {"CLIP","HINT","WALL"}) {
        tile.fill(name[0] == 'C' ? Qt::red : name[0] == 'H' ? Qt::blue : Qt::green);
        textures.insert(name,tile);
    }
    EditorCamera camera{{0,0,0},0,0};
    camera.transparentToolTextures = camera.cacheStaticBrushes = camera.entityOpacity = true;
    const QSize size(320,180);
    QImage ids;
    camera.pointIds = &ids;
    WalkGpu gpu(BrushApi::Vulkan);
    for (int alpha : {255,90,255}) {
        for (int x : {24,60}) {
            scene.points = {{31, {float(x), x * .375f, 0}, "info_target", 2, alpha}};
            const auto reference = renderMap(scene,camera,size,textures,31,-1,0,{},{},RenderStyle::Textured,true);
            const auto refIds = ids;
            const auto frame = renderMapGpu(gpu,scene,camera,size,textures,31,-1,{},{},RenderStyle::Textured,true);
            ASSERT_FALSE(frame.isNull());
            for (QPoint at : {QPoint(78,90), QPoint(160,90), QPoint(241,90), QPoint(54,80), QPoint(102,90)}) {
                EXPECT_EQ(frame.pixel(at),reference.pixel(at));
                EXPECT_EQ(ids.pixel(at),refIds.pixel(at));
            }
            if (alpha == 255) EXPECT_TRUE(gpu.overlayDepth().isEmpty());
        }
    }
}

TEST(VulkanToolTransparency, SpriteBetweenLayersKeepsItsHolesAndMovingItOffscreenRestoresColorOnly) {
    auto map = MapDocument::parse("{\"classname\" \"worldspawn\"}\n"
                                  "{\"classname\" \"env_sprite\" \"origin\" \"100 0 0\" \"model\" \"beacon.spr\"}");
    ASSERT_TRUE(map);
    MapDraft draft(map.value(), QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/check.map"));
    ASSERT_TRUE(draft.addBox({140,-180,-150},{142,180,150},"CLIP"));
    ASSERT_TRUE(draft.addBox({60,-90,-80},{62,90,80},"HINT"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft,scene.points);
    ASSERT_EQ(scene.points.size(),1);
    ASSERT_TRUE(models.sprite(scene.points.front().entity));
    QImage ids, tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QHash<QString,QImage> textures{{"CLIP",tile}};
    tile.fill(Qt::red);
    textures.insert("HINT",tile);
    EditorCamera camera{{0,0,0},0,0};
    camera.transparentToolTextures = camera.cacheStaticBrushes = true;
    camera.models = &models;
    camera.pointIds = &ids;
    WalkGpu gpu(BrushApi::Vulkan);
    const QSize size(320,240);
    for (int y : {0,500,0}) {
        scene.points[0].position.setY(y);
        for (int hidden : {0,int(HintGroup)}) {
            const auto cpu = renderMap(scene,camera,size,textures,-1,-1,hidden,{},{},RenderStyle::Textured,false);
            const auto expectedIds = ids;
            const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false,hidden);
            ASSERT_FALSE(frame.isNull());
            EXPECT_EQ(frame,cpu);
            EXPECT_EQ(ids,expectedIds);
            EXPECT_EQ(gpu.lastReadbackBytes(), (y ? 1 : 2) * frame.sizeInBytes());
            if (!y) {
                EXPECT_TRUE(gpu.overlayDepth().isEmpty());
                EXPECT_EQ(gpu.stats().overlayDraws,hidden ? 2 : 3);
            }
        }
    }
}

TEST(VulkanToolTransparency, CoplanarToolsKeepSourceOrderAcrossYaw) {
    const auto doc = MapDocument::parse("{\"classname\" \"worldspawn\"}");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,-70,-48},{34,54,48},"HINT"));
    ASSERT_TRUE(draft.addBox({32,-54,-48},{34,70,48},"AAATRIGGER"));
    const auto scene = BrushScene::build(draft);
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::red);
    QHash<QString,QImage> textures{{"HINT",tile}};
    tile.fill(Qt::blue);
    textures.insert("AAATRIGGER",tile);
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    camera.transparentToolTextures = true;
    const QSize size(160,120);
    for (bool cache : {false,true}) {
        camera.cacheStaticBrushes = cache;
        for (int yaw : {0,6,-6,3,-3,0}) {
            camera.yaw = yaw;
            auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false);
            ASSERT_FALSE(frame.isNull());
            const auto hit = pickMapSurface(scene,camera,size,{80,60},textures,0,RenderStyle::Textured);
            ASSERT_TRUE(hit);
            EXPECT_EQ(hit->brush,scene.brushes.front().index);
            for (int x : {36,80,124}) {
                const auto center = frame.pixel(x,60);
                EXPECT_GT(qRed(center),qBlue(center)) << yaw << " cache=" << cache;
            }
        }
    }
}

TEST(VulkanToolTransparency, CoplanarTrimKeepsEdgesHolesAndHiddenGroups) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({64,-12,-12},{68,12,12},"HINT"));
    ASSERT_TRUE(draft.addBox({64,-60,-48},{68,60,48},"CLIP"));
    const auto scene = BrushScene::build(draft);
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::red);
    QHash<QString,QImage> textures{{"HINT",tile}};
    tile.fill(Qt::blue);
    textures.insert("CLIP",tile);
    EditorCamera camera{{0,0,0},0,0};
    camera.transparentToolTextures = camera.cacheStaticBrushes = true;
    WalkGpu gpu(BrushApi::Vulkan);
    for (bool hole : {false,true,false}) {
        textures["HINT"].fill(hole ? Qt::transparent : Qt::red);
        for (int hidden : {0,int(HintGroup)}) {
            const auto frame = renderMapGpu(gpu,scene,camera,{160,120},textures,-1,-1,{},{},RenderStyle::Textured,false,hidden);
            ASSERT_FALSE(frame.isNull());
            const auto center = frame.pixel(80,60);
            EXPECT_EQ(qBlue(center)>qRed(center),hole || hidden);
            for (auto p : {QPoint(30,60),QPoint(130,60),QPoint(80,20),QPoint(80,100)})
                EXPECT_GT(qBlue(frame.pixel(p)),qRed(frame.pixel(p)));
        }
    }
}

// Generate the opt-in fixture with tools/performance/texture_overlap.py.
TEST(VulkanToolTransparency, DISABLED_LargeOverlapRoute) {
    const auto path = qEnvironmentVariable("GAMS_OVERLAP_MAP");
    const auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),path);
    const auto original = BrushScene::build(draft);
    ASSERT_EQ(original.brushes.size(),4363);
    ASSERT_EQ(original.points.size(),175);
    MapModels models;
    models.refresh(draft,original.points);
    ASSERT_TRUE(models.sprite(original.points.front().entity));
    const auto wad = wad::Archive::open(QFileInfo(path).absolutePath()+"/overlap.wad");
    ASSERT_TRUE(wad);
    QHash<QString,QImage> textures;
    for (int i=0; i<wad.value().entries().size(); ++i) {
        const auto tile = wad.value().image(i,0);
        ASSERT_TRUE(tile);
        textures.insert(wad.value().entries()[i].name,tile.value());
    }
    ASSERT_EQ(textures.size(),8);
    const QSize size(1342,736);
    const auto style = RenderStyle::Shaded;
    for (const QString mode : {"single","offscreen","links","mixed"}) {
        auto scene = original;
        if (mode == "single") {
            for (int i=2; i<=12; ++i) {
                auto& brush = scene.brushes[i];
                const QVector3D delta(0,1600,0);
                brush.low += delta;
                brush.high += delta;
                for (auto& face : brush.faces) {
                    face.distance += QVector3D::dotProduct(face.inward,delta);
                    for (auto& vertex : face.vertices) vertex += delta;
                }
            }
        }
        if (mode == "offscreen") scene.points[0].position.setY(1800);
        QImage ids;
        EditorCamera camera{{0,0,0},0,0};
        camera.filter = camera.entityOpacity = camera.transparentToolTextures = true;
        camera.models = &models;
        camera.pointIds = mode == "links" ? nullptr : &ids;
        camera.targetLinks = {{{550,80,40},{550,-80,40}}};
        WalkGpu gpu(BrushApi::Vulkan);
        for (int i=-6; i<48; ++i) {
            const int step = (i+24)%24;
            camera.yaw = step<12 ? step-6 : 18-step;
            camera.eye.setY(camera.yaw*2);
            QElapsedTimer timer;
            timer.start();
            const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},style,false);
            const auto ns = timer.nsecsElapsed();
            ASSERT_FALSE(frame.isNull());
            ASSERT_TRUE(gpu.isVulkan());
            const auto stats = gpu.stats();
            if (i == -1) qInfo() << stats.device;
            if (i < 0) continue;
            timer.restart();
            const auto hit = pickMapSurface(scene,camera,size,{671,368},textures,0,style);
            const auto pickNs = timer.nsecsElapsed();
            ASSERT_TRUE(hit);
            qInfo().noquote() << "route" << mode << i << ns << pickNs << stats.overlayDraws
                              << gpu.lastReadbackBytes() << frame.pixelColor(671,368).name();
        }
    }
}

TEST(VulkanCoplanar, DISABLED_LargeSolidRoute) {
    const auto path = qEnvironmentVariable("GAMS_SOLID_OVERLAP_MAP");
    const auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    const auto original = BrushScene::build(MapDraft(doc.value(),path));
    ASSERT_EQ(original.brushes.size(),12096);
    const auto wad = wad::Archive::open(QFileInfo(path).absolutePath()+"/overlap.wad");
    ASSERT_TRUE(wad);
    QHash<QString,QImage> textures;
    for (int i=0; i<wad.value().entries().size(); ++i) {
        const auto tile = wad.value().image(i,0);
        ASSERT_TRUE(tile);
        textures.insert(wad.value().entries()[i].name,tile.value());
    }
    const QSize size(1342,736);
    const auto style = RenderStyle::Shaded;
    for (const QString mode : {"single","wall","slope","stream"}) {
        auto scene = original;
        if (mode=="single") scene.brushes.remove(49,47);
        EditorCamera camera{{0,0,0},0,0};
        camera.filter = camera.largeCache = camera.cacheDenseWorld = true;
        camera.cacheStaticBrushes = mode!="stream";
        WalkGpu gpu(BrushApi::Vulkan);
        int flashes = 0, wrongPicks = 0;
        for (int i=-6; i<48; ++i) {
            const int step = (i+24)%24;
            camera.yaw = step<12 ? step-6 : 18-step;
            camera.pitch = camera.yaw*.5f;
            camera.eye.setY((mode=="wall" ? 0 : 1152)+camera.yaw*2);
            QElapsedTimer timer;
            timer.start();
            const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},style,false);
            const auto ns = timer.nsecsElapsed();
            ASSERT_FALSE(frame.isNull());
            ASSERT_TRUE(gpu.isVulkan());
            if (i==-6) qInfo().noquote() << "cold" << mode << ns << gpu.stats().device;
            if (i<0) continue;
            timer.restart();
            const auto hit = pickMapSurface(scene,camera,size,{671,368},textures,0,style);
            const auto pickNs = timer.nsecsElapsed();
            ASSERT_TRUE(hit);
            // The first rectangle covers all probes. PANEL is blue-grey, BRICK red.
            int red = 0;
            for (int y=248;y<=488;y+=30)
                for (int x=431;x<=911;x+=60) {
                    const auto color = frame.pixel(x,y);
                    red += qRed(color)>qBlue(color);
                }
            flashes += red;
            wrongPicks += hit->brush!=(mode=="wall" ? 0 : 48);
            qInfo().noquote() << "solid" << mode << i << ns << pickNs << red << hit->brush
                              << gpu.stats().triangles << gpu.stats().geometryBytes;
        }
        EXPECT_EQ(flashes,0) << mode.toStdString();
        EXPECT_EQ(wrongPicks,0) << mode.toStdString();
    }
}

TEST(VulkanCoplanar, StablePartialOverlapAfterTurnsHidingAndEdits) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({64,-72,-48},{66,8,48},"PANEL"));
    ASSERT_TRUE(draft.addBox({64,-24,-48},{68,72,48},"BRICK"));
    auto scene = BrushScene::build(draft);
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QHash<QString,QImage> textures{{"PANEL",tile}};
    tile.fill(Qt::red);
    textures.insert("BRICK",tile);
    EditorCamera camera{{0,0,0},0,0};
    WalkGpu gpu(BrushApi::Vulkan);
    const QSize size(160,120);
    auto draw = [&](int hidden=0) {
        return renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false,hidden);
    };
    for (bool cache : {false,true}) {
        camera.cacheStaticBrushes = camera.largeCache = cache;
        for (int yaw : {-5,0,5,3,-3}) {
            camera.yaw = yaw;
            const auto frame = draw();
            ASSERT_FALSE(frame.isNull());
            EXPECT_EQ(frame.pixel(80,60),qRgb(0,0,255));
            const auto hit = pickMapSurface(scene,camera,size,{80,60},textures,0,RenderStyle::Textured);
            ASSERT_TRUE(hit);
            EXPECT_EQ(hit->brush,0);
        }
    }
    camera.yaw = 0;
    const auto frame = draw();
    EXPECT_NE(frame.pixel(14,60),frame.pixel(146,60));
    textures["PANEL"].fill(Qt::transparent);
    EXPECT_EQ(draw().pixel(80,60),qRgb(255,0,0));
    textures["PANEL"].fill(Qt::blue);
    scene.brushes[0].displayGroups = HintGroup;
    EXPECT_EQ(draw(HintGroup).pixel(80,60),qRgb(255,0,0));
    EXPECT_EQ(draw().pixel(80,60),qRgb(0,0,255));
    scene.brushes.removeFirst();
    EXPECT_EQ(draw().pixel(80,60),qRgb(255,0,0));
}

TEST(VulkanCoplanar, SlopedFacesPreserveExposedTextureAndRealDepthGaps) {
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    QHash<QString,QImage> textures{{"PANEL",tile},{"HINT",tile}};
    tile.fill(Qt::red);
    textures.insert("BRICK",tile);
    textures.insert("CLIP",tile);
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.largeCache = camera.transparentToolTextures = true;
    const QSize size(160,120);
    for (bool tools : {false,true}) {
        MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(draft.addBox({64,-64,-32},{68,16,32},tools ? "HINT" : "PANEL"));
        ASSERT_TRUE(draft.addBox({64,-24,-36},{66,64,36},tools ? "CLIP" : "BRICK"));
        const auto original = BrushScene::build(draft);
        for (float gap : {0.f,-.125f,0.f}) {
            auto scene = original;
            for (auto& b : scene.brushes) {
                const auto dx = b.index ? gap : 0.f;
                b.low.setX(b.low.x()+b.low.z()*.5f+dx);
                b.high.setX(b.high.x()+b.high.z()*.5f+dx);
                for (auto& f : b.faces) {
                    for (auto& p : f.vertices) p.setX(p.x()+p.z()*.5f+dx);
                    f.inward.setZ(f.inward.z()-f.inward.x()*.5f);
                    f.inward.normalize();
                    f.distance = QVector3D::dotProduct(f.inward,f.vertices.first());
                }
                b.axisAlignedBox = false;
            }
            for (int yaw : {-6,0,6}) {
                camera.yaw = yaw;
                auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false);
                ASSERT_FALSE(frame.isNull());
                const auto color = frame.pixel(80,60);
                EXPECT_EQ(qRed(color)>qBlue(color),gap<0);
                const auto hit = pickMapSurface(scene,camera,size,{80,60},textures,0,RenderStyle::Textured);
                ASSERT_TRUE(hit);
                EXPECT_EQ(hit->brush,gap<0 ? 1 : 0);
                const auto left = frame.pixel(14,60), right = frame.pixel(146,60);
                EXPECT_NE(qRed(left)>qBlue(left),qRed(right)>qBlue(right));
            }
        }
    }
}

TEST(VulkanFaceSelection, MaskUsesWorldTrianglesAndKeepsDepthTestedGuides) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({128,-256,-256},{144,256,256},"PANEL"));
    auto scene = BrushScene::build(draft);
    QImage tile(16,16,QImage::Format_ARGB32);
    tile.fill(qRgb(30,120,210));
    const QHash<QString,QImage> textures{{"PANEL",tile}};
    const QSize size(320,240);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.largeCache = true;
    WalkGpu gpu(BrushApi::Vulkan);
    QList<FaceKey> faces;
    for (int i=0; i<6; ++i) faces.append({0,0,i});
    auto draw = [&](bool mask) {
        return renderMapGpu(gpu,scene,camera,size,textures,0,0,{{0,0}},{},RenderStyle::Textured,true,0,&faces,mask);
    };
    for (bool mask : {true,false,true}) {
        const auto frame = draw(mask);
        ASSERT_FALSE(frame.isNull());
        EXPECT_GE(gpu.stats().triangles,2);
        EXPECT_EQ(frame.pixel(40,50),mask ? qRgb(105,80,140) : tile.pixel(0,0));
        int yellow = 0, cyan = 0;
        for (int y=80; y<160; ++y)
            for (int x=120; x<200; ++x) {
                yellow += frame.pixel(x,y)==qRgb(255,211,60);
                cyan += frame.pixel(x,y)==qRgb(58,235,255);
            }
        EXPECT_GT(yellow,10);
        EXPECT_GT(cyan,10);
    }
    ASSERT_TRUE(draft.addBox({64,-128,-128},{72,128,128},"PANEL"));
    scene = BrushScene::build(draft);
    auto reference = draw(true);
    faces.clear();
    EXPECT_EQ(draw(false),reference);
}

TEST(VulkanFaceSelection, DenseOccludedGuidesMatchVisibleFaceAtPartialTileEdges) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({80,-22,-18},{84,22,18},"PANEL"));
    ASSERT_TRUE(draft.addBox({128,-21,-20},{132,21,20},"PANEL"));
    auto scene = BrushScene::build(draft);
    const auto box = scene.brushes.last();
    for (int i=2; i<300; ++i) {
        scene.brushes.append(box);
        scene.brushes.last().index = i;
    }
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(qRgb(60,90,120));
    const QHash<QString,QImage> textures{{"PANEL",tile}};
    EditorCamera camera{{0,0,0},0,0};
    camera.uvGrid = true;
    WalkGpu gpu(BrushApi::Vulkan);
    QList<FaceKey> faces;
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{323,237},textures,0,0,{}, {},RenderStyle::Shaded,true,0,&faces,true);
    };
    for (int yaw : {-20,0,25}) {
        camera.yaw = yaw;
        faces.clear();
        for (int f=5; f>=0; --f) faces.append({0,0,f});
        const auto expected = draw();
        ASSERT_FALSE(expected.isNull());
        for (int i=299; i>0; --i)
            for (int f=0; f<6; ++f) faces.append({0,i,f});
        const auto original = faces;
        EXPECT_EQ(draw(),expected);
        EXPECT_EQ(faces,original);
    }
}

TEST(VulkanFaceSelection, SelectedToolsStayOnVulkanWithMaskedHolesAndPointIds) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({64,-120,-120},{68,120,120},"HINT"));
    ASSERT_TRUE(draft.addBox({128,-256,-256},{144,256,256},"PANEL"));
    auto scene = BrushScene::build(draft);
    scene.points = {{13,{90,0,0},"info_target"}};
    QImage tile(8,8,QImage::Format_ARGB32), ids;
    tile.fill(Qt::blue);
    QHash<QString,QImage> textures{{"PANEL",tile}};
    tile.fill(Qt::green);
    textures.insert("HINT",tile);
    EditorCamera camera{{0,0,0},0,0};
    camera.transparentToolTextures = true;
    camera.pointIds = &ids;
    WalkGpu gpu(BrushApi::Vulkan);
    QList<FaceKey> faces;
    for (int i=0; i<6; ++i) faces.append({0,0,i});
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{320,240},textures,0,0,{{0,0}},{},RenderStyle::Textured,true,0,&faces,true);
    };
    const auto masked = draw();
    ASSERT_FALSE(masked.isNull());
    EXPECT_GT(gpu.stats().overlayDraws,0);
    EXPECT_EQ(masked.pixel(50,40),qRgb(42,85,127));
    EXPECT_EQ(ids.pixel(160,120),0u);
    textures["HINT"].fill(Qt::transparent);
    const auto holes = draw();
    EXPECT_EQ(holes.pixel(50,40),qRgb(0,0,255));
    EXPECT_EQ(ids.pixel(160,120),14u);
    faces.clear();
    EXPECT_EQ(draw(),holes);
}

TEST(VulkanFaceSelection, WirePaintKeepsEdgesMaskAndGuidesOnVulkan) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({128,-48,-48},{144,48,48},"PANEL"));
    const auto scene = BrushScene::build(draft);
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = true;
    WalkGpu gpu(BrushApi::Vulkan);
    QList<FaceKey> faces;
    auto draw = [&](bool mask) {
        return renderMapGpu(gpu,scene,camera,{320,240},{},0,0,{{0,0}},{},RenderStyle::Wireframe,true,0,&faces,mask);
    };
    ASSERT_TRUE(supportsGpuWire(scene,camera,{},&faces));
    const auto plain = draw(true);
    ASSERT_FALSE(plain.isNull());
    EXPECT_TRUE(gpu.isVulkan());
    for (int i=0; i<6; ++i)
        if (scene.brushes.first().faces[i].inward.x()>.99f) faces.append({0,0,i});
    ASSERT_EQ(faces.size(),1);
    const auto red = draw(true);
    ASSERT_FALSE(red.isNull());
    EXPECT_GT(gpu.stats().lines,0);
    EXPECT_GT(gpu.stats().overlayDraws,0);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    const auto hidden = draw(false);
    ASSERT_FALSE(hidden.isNull());
    EXPECT_GT(qRed(red.pixel(140,100)),qRed(hidden.pixel(140,100))+50);
    EXPECT_EQ(plain.pixel(140,100),hidden.pixel(140,100));
    for (const auto& image : {red,hidden}) {
        int yellow=0,cyan=0;
        for (int y=80;y<160;++y) for (int x=120;x<200;++x) {
            yellow += image.pixel(x,y)==qRgb(255,211,60);
            cyan += image.pixel(x,y)==qRgb(58,235,255);
        }
        EXPECT_GT(yellow,5);
        EXPECT_GT(cyan,5);
    }
    camera.targetLinks = {{{180,-32,0},{180,32,0}}};
    EXPECT_EQ(draw(true),red);
    faces.clear();
    EXPECT_EQ(draw(true),plain);
    EXPECT_FALSE(supportsGpuWire(scene,camera,{1,0,0},&faces));
}

TEST(VulkanFaceSelection, WireSurfacePreviewReusesEdgesAndRestoresGuides) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({128,-48,-48},{144,48,48},"PANEL"));
    const auto scene = BrushScene::build(draft);
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = true;
    WalkGpu gpu(BrushApi::Vulkan);
    QList<FaceKey> faces;
    for (int i=0;i<6;++i)
        if (scene.brushes.first().faces[i].inward.x()>.99f) faces.append({0,0,i});
    ASSERT_EQ(faces.size(),1);
    const int f = faces.first()[2];
    QHash<QString,QImage> materials;
    auto draw = [&](const BrushScene& source, int hidden = 0) {
        return renderMapGpu(gpu,source,camera,{320,240},materials,0,0,{{0,0}},{},RenderStyle::Wireframe,true,hidden,&faces,true);
    };
    const auto original = draw(scene);
    ASSERT_FALSE(original.isNull());
    SurfacePreview preview;
    auto& face = preview[faces.first()] = scene.brushes.first().faces[f];
    face.texture = "HINT";
    std::swap(face.u,face.v);
    camera.surfacePreview = &preview;
    ASSERT_TRUE(supportsGpuWire(scene,camera,{},&faces));
    const auto live = draw(scene);
    ASSERT_FALSE(live.isNull());
    EXPECT_NE(live,original);
    EXPECT_GT(gpu.stats().lines,0);
    EXPECT_GT(gpu.stats().overlayDraws,0);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    materials.insert("HINT",QImage(4,4,QImage::Format_ARGB32));
    materials["HINT"].fill(Qt::green);
    EXPECT_EQ(draw(scene),live);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    materials = {};
    camera.surfacePreview = nullptr;
    EXPECT_EQ(draw(scene),original);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    auto applied = scene;
    applied.brushes.first().faces[f] = face;
    EXPECT_EQ(draw(applied),live);
    const auto filtered = draw(applied,HintGroup);
    camera.surfacePreview = &preview;
    EXPECT_EQ(draw(scene,HintGroup),filtered);
    for (int i=0;i<6;++i) {
        auto& surface = preview[{0,0,i}] = scene.brushes.first().faces[i];
        surface.texture = "HINT";
        applied.brushes.first().faces[i] = surface;
    }
    const auto hidden = draw(scene,HintGroup);
    SurfacePreview uniform;
    uniform.texture = "HINT";
    for (int i=0;i<6;++i) uniform.selection.append({0,0,i});
    camera.surfacePreview = &uniform;
    EXPECT_EQ(draw(scene,HintGroup),hidden);
    camera.surfacePreview = nullptr;
    EXPECT_EQ(hidden,draw(applied,HintGroup));
    EXPECT_NE(hidden,draw(scene,HintGroup));
}

TEST(VulkanFaceSelection, DensePaintRebindsDifferentSizedTextureAndInvalidatesGuides) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({128,-48,-48},{132,48,48},"WALL"));
    BrushScene scene;
    auto box = BrushScene::build(draft).brushes.first();
    QList<FaceKey> keys;
    for (int i=0;i<350;++i) {
        if (i==1) {
            const QVector3D delta(0,800,0);
            box.low+=delta;
            box.high+=delta;
            for (auto& face : box.faces) {
                for (auto& p : face.vertices) p+=delta;
                face.distance+=QVector3D::dotProduct(face.inward,delta);
            }
        }
        box.index=i;
        scene.brushes.append(box);
        for (int j=0;j<6;++j) keys.append({0,i,j});
    }
    QImage wall(8,8,QImage::Format_RGB32), brick(32,16,QImage::Format_RGB32);
    wall.fill(Qt::blue);
    brick.fill(Qt::green);
    for (int y=0;y<8;++y) for (int x=0;x<12;++x) brick.setPixel(x,y,qRgb(255,150,60));
    QHash<QString,QImage> textures{{"WALL",wall},{"BRICK",brick}};
    SurfacePreview preview;
    preview.selection = keys;
    preview.texture = "BRICK";
    for (auto style : {RenderStyle::Flat,RenderStyle::Textured,RenderStyle::Shaded}) {
        EditorCamera camera{{0,0,0},0,0};
        camera.largeCache = true;
        WalkGpu gpu, reference;
        const auto draw = [&](WalkGpu& renderer,bool cached,bool mask) {
            camera.cacheStaticBrushes = cached;
            return renderMapGpu(renderer,scene,camera,{320,200},textures,-1,-1,{},{},style,true,0,&keys,mask);
        };
        const auto first = draw(gpu,true,true);
        ASSERT_FALSE(first.isNull());
        EXPECT_EQ(first,draw(reference,false,true));
        EXPECT_GT(gpu.stats().geometryBytes,0);
        EXPECT_GT(gpu.stats().modelBytes,0);
        EXPECT_EQ(gpu.stats().readbackBytes,320*200*4);
        camera.surfacePreview=&preview;
        const auto next = draw(gpu,true,false);
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        EXPECT_EQ(gpu.stats().readbackBytes,320*200*4);
        EXPECT_EQ(next,draw(reference,false,false));
        EXPECT_NE(next,first);
        const auto original = scene.brushes;
        for (auto& solid : scene.brushes)
            for (auto& face : solid.faces) face.texture = "BRICK";
        camera.surfacePreview=nullptr;
        EXPECT_EQ(draw(gpu,true,false),next);
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        EXPECT_EQ(gpu.stats().readbackBytes,320*200*4);
        scene.brushes = original;
        camera.surfacePreview=&preview;
        camera.yaw=3;
        ASSERT_FALSE(draw(gpu,true,true).isNull());
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        EXPECT_EQ(gpu.stats().readbackBytes,320*200*4);
        EXPECT_GT(gpu.stats().modelBytes,0);
        const auto moved = draw(gpu,true,true);
        EXPECT_EQ(gpu.stats().modelBytes,0);
        EXPECT_EQ(moved,draw(reference,false,true));
        if (style!=RenderStyle::Flat) {
            QImage holes(32,16,QImage::Format_ARGB32);
            holes.fill(Qt::transparent);
            for (int y=0;y<8;++y) for (int x=0;x<16;++x) holes.setPixel(x,y,qRgb(60,170,60));
            textures["BRICK"] = holes;
            EXPECT_EQ(draw(gpu,true,true),draw(reference,false,true));
            EXPECT_EQ(gpu.stats().modelBytes,0);
            textures["BRICK"] = brick;
        }
        camera.yaw=0;
        camera.surfacePreview=nullptr;
        EXPECT_EQ(draw(gpu,true,true),first);
        for (float angle : {0.f, .25f, -2.f}) {
            camera.eye = {-1840,0,0};
            camera.yaw = angle;
            EXPECT_EQ(draw(gpu,true,true),draw(reference,false,true));
            EXPECT_EQ(gpu.stats().readbackBytes,320*200*4);
        }
        camera.eye = {};
        camera.yaw=0;
        keys.removeLast();
        EXPECT_EQ(draw(gpu,true,true),draw(reference,false,true));
        keys = preview.selection;
    }
}

TEST(VulkanFaceSelection, WireDenseMaskStaysResidentThroughCameraAndMaterialChanges) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({128,-4,-4},{132,4,4},"WALL"));
    const auto box = BrushScene::build(draft).brushes.first();
    BrushScene scene;
    QList<FaceKey> keys;
    const int n = qEnvironmentVariableIsSet("GAMS_WIRE_BENCH") ? 13089 : 512;
    for (int i=0;i<n;++i) {
        auto b = box;
        b.index = i;
        const QVector3D offset(0,10*(i%128-64),10*(i/128-n/256));
        b.low += offset;
        b.high += offset;
        for (int j=0;j<6;++j) {
            auto& face = b.faces[j];
            for (auto& p : face.vertices) p += offset;
            face.distance += QVector3D::dotProduct(face.inward,offset);
            keys.append({0,i,j});
        }
        scene.brushes.append(std::move(b));
    }
    EditorCamera camera{{-float(n>512 ? 1024 : 0),0,0},0,0};
    camera.largeCache = true;
    WalkGpu gpu(BrushApi::Vulkan);
    auto draw = [&](bool mask = true, int hidden = 0) {
        return renderMapGpu(gpu,scene,camera,{658,372},{},-1,-1,{},{},RenderStyle::Wireframe,true,hidden,&keys,mask);
    };
    const auto reference = draw(true,HintGroup);
    ASSERT_FALSE(reference.isNull());
    const auto first = draw();
    ASSERT_FALSE(first.isNull());
    EXPECT_EQ(first,reference);
    EXPECT_GT(gpu.stats().overlayDraws,0);
    const auto cold = gpu.stats();
    // Dense selections use a resident mask on x64 and streamed overlays on x86.
    auto checkOverlay = [&] {
        if constexpr (sizeof(void*) == 8) {
            EXPECT_EQ(gpu.stats().modelBytes,0);
        } else {
            EXPECT_GT(gpu.stats().modelBytes,0);
        }
    };
    QList<double> frames;
    for (int i=0;i<(n>512 ? 42 : 3);++i) {
        camera.yaw = float(i%9-4)*.5f;
        QElapsedTimer clock;
        clock.start();
        const auto frame = draw();
        frames.append(clock.nsecsElapsed()/1.e6);
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        checkOverlay();
        EXPECT_EQ(gpu.stats().overlayDraws,1);
    }
    if (n>512) {
        std::sort(frames.begin(),frames.end());
        qInfo("WIRE_BENCH n=%d frames=%d cold=%lld warm=%lld median=%.3f p95=%.3f",n,int(frames.size()),
              qlonglong(cold.geometryBytes+cold.modelBytes),qlonglong(gpu.stats().modelBytes+gpu.stats().geometryBytes),
              (frames[20]+frames[21])*.5,frames[39]);
    }
    camera.yaw = 0;
    SurfacePreview preview;
    preview[keys.first()] = scene.brushes.first().faces.first();
    preview[keys.first()].texture = "BRICK";
    camera.surfacePreview = &preview;
    EXPECT_EQ(draw(),first);
    checkOverlay();
    camera.surfacePreview = nullptr;
    for (auto& b : scene.brushes)
        for (auto& face : b.faces) face.texture = "PANEL";
    EXPECT_EQ(draw(),first);
    if constexpr (sizeof(void*) == 8) {
        EXPECT_EQ(gpu.stats().geometryBytes,0);
    } else {
        EXPECT_GT(gpu.stats().geometryBytes,0);
    }
    checkOverlay();
    EXPECT_NE(draw(false),first);
    EXPECT_EQ(draw(),first);
    keys.remove(6*(128*(n/256)+60),6*8);
    const auto partial = draw();
    EXPECT_NE(partial,first);
    EXPECT_EQ(partial,draw(true,HintGroup));
    gpu.discardDocument();
    EXPECT_EQ(draw(),partial);
}

TEST(VulkanFaceSelection, DenseFlatLayersKeepDepthAndPicking) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({64,-40,-40},{66,40,40},"HINT"));
    auto scene = BrushScene::build(draft);
    scene.points = {{13,{90,0,0},"info_target"},{14,{90,62,0},"info_target"}};
    EditorCamera camera{{0,0,0},0,0};
    camera.transparentToolTextures = true;
    QImage ids;
    camera.pointIds = &ids;
    WalkGpu gpu(BrushApi::Vulkan);
    QList<FaceKey> faces;
    for (int f=0;f<6;++f) faces.append({0,0,f});
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{320,240},{},0,0,{}, {},RenderStyle::Flat,true,0,&faces,true);
    };
    const auto reference = draw();
    ASSERT_FALSE(reference.isNull());
    const auto expectedIds = ids;
    const auto expectedDepth = gpu.overlayDepth();
    ASSERT_FALSE(expectedDepth.isEmpty());
    EXPECT_EQ(expectedIds.pixel(10,120),15u);
    const auto box = scene.brushes.first();
    for (int i=1;i<320;++i) {
        auto b = box;
        b.index = i;
        scene.brushes.append(b);
    }
    const auto dense = draw();
    ASSERT_FALSE(dense.isNull());
    EXPECT_LT(gpu.stats().overlayDraws,10);
    EXPECT_EQ(ids,expectedIds);
    EXPECT_EQ(ids.pixel(160,120),0u);
    EXPECT_EQ(gpu.overlayDepth(),expectedDepth);
    for (auto p : {QPoint(120,80),QPoint(173,143),QPoint(12,12)}) {
        const auto a = reference.pixelColor(p), b = dense.pixelColor(p);
        EXPECT_NEAR(a.red(),b.red(),1);
        EXPECT_NEAR(a.green(),b.green(),1);
        EXPECT_NEAR(a.blue(),b.blue(),1);
    }
    // Identical coplanar faces exercise both sides of the parallel guide
    // threshold. Depth ties keep the first face, and all guides coincide.
    for (int i=320;i<1100;++i) {
        auto b = box;
        b.index = i;
        scene.brushes.append(b);
    }
    for (int i=1;i<1100;++i)
        for (int f=0;f<6;++f) faces.append({0,i,f});
    EXPECT_EQ(draw(),dense);
    EXPECT_EQ(ids,expectedIds);
    faces.resize(6);
    scene.brushes.resize(1);
    EXPECT_EQ(draw(),reference);
}

TEST(VulkanFaceSelection, DISABLED_DensePaintRoute) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({512,-7,-7},{522,7,7},"HINT"));
    auto scene = BrushScene::build(draft);
    const auto box = scene.brushes.takeFirst();
    QList<FaceKey> faces;
    BrushKeys keys;
    for (int i=0;i<13089;++i) {
        auto b = box;
        b.index = i;
        const QVector3D offset(20*(i/3200),16*(i%80-40),16*((i/80)%40-20));
        b.low += offset;
        b.high += offset;
        for (auto& face : b.faces) {
            face.distance += QVector3D::dotProduct(face.inward,offset);
            for (auto& v : face.vertices) v += offset;
            if (i%3==1) face.texture = "PANEL";
        }
        keys.insert({0,i});
        for (int f=0;f<b.faces.size();++f) faces.append({0,i,f});
        scene.brushes.append(b);
    }
    const QSize size(671,368);
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = camera.cacheStaticBrushes = camera.transparentToolTextures = true;
    camera.spatialCulling = true;
    WalkGpu gpu(BrushApi::Vulkan);
    QImage ids;
    for (auto style : {RenderStyle::Wireframe,RenderStyle::Flat}) {
        const bool wire = style==RenderStyle::Wireframe;
        camera.pointIds = wire ? nullptr : &ids;
        const bool hardware = !wire || supportsGpuWire(scene,camera,{},&faces);
        for (int i=-3;i<20;++i) {
            camera.yaw = (i+10)%10-5;
            camera.pitch = (i+5)%5-2;
            QElapsedTimer timer;
            timer.start();
            const auto frame = hardware
                ? renderMapGpu(gpu,scene,camera,size,{},0,0,keys,{},style,true,0,&faces,true)
                : renderMap(scene,camera,size,{},0,0,0,keys,{},style,true,&faces,true);
            const auto ns = timer.nsecsElapsed();
            ASSERT_FALSE(frame.isNull());
            if (hardware) ASSERT_TRUE(gpu.isVulkan());
            if (i==-3) qInfo().noquote() << "device" << (wire?"wire":"flat") << (hardware?gpu.stats().device:QString("CPU"));
            if (i<0) continue;
            timer.restart();
            const auto hit = pickMapSurface(scene,camera,size,{335,184},{},0,style);
            const auto pick = timer.nsecsElapsed();
            qInfo().noquote() << "paint" << (wire?"wire":"flat") << i << ns << pick
                              << (hardware?gpu.stats().overlayDraws:0) << (hardware?gpu.stats().lines:0)
                              << (hit?hit->brush:-1);
        }
    }
}

TEST(VulkanFaceSelection, DISABLED_ToolSwitchRoute) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({256,-5398,-5398},{416,5398,5398},"PANEL"));
    ASSERT_TRUE(draft.addBox({190,-180,45},{192,180,128},"HINT"));
    ASSERT_TRUE(draft.addBox({512,-12,-12},{536,12,12},"PANEL"));
    auto scene = BrushScene::build(draft);
    const auto box = scene.brushes.takeLast();
    for (int i=0; i<4369; ++i) {
        auto b = box;
        b.index = i+2;
        const QVector3D offset(32*(i/1024),32*(i%32-16),32*((i/32)%32-16));
        b.low += offset;
        b.high += offset;
        for (auto& face : b.faces) {
            face.distance += QVector3D::dotProduct(face.inward,offset);
            for (auto& v : face.vertices) v += offset;
        }
        scene.brushes.append(b);
    }
    for (int i=0; i<209; ++i)
        scene.points.append({i+1,{160,float(i%19-9)*18,float(i/19+1)*16},"info_target"});
    QImage tile(512,256,QImage::Format_ARGB32), ids;
    tile.fill(Qt::white);
    QHash<QString,QImage> textures{{"PANEL",tile}};
    tile.fill(Qt::blue);
    textures.insert("HINT",tile);
    const QSize size(1342,736);
    EditorCamera camera{{0,0,0},0,0};
    camera.filter = camera.transparentToolTextures = camera.entityOpacity = true;
    camera.pointIds = &ids;
    camera.targetLinks = {{{160,-32,64},{160,32,64}}};
    WalkGpu gpu(BrushApi::Vulkan);
    BrushKeys solids;
    QList<FaceKey> all, one;
    for (const auto& b : std::as_const(scene.brushes)) {
        solids.insert({0,b.index});
        for (int i=0; i<b.faces.size(); ++i) {
            all.append({0,b.index,i});
            if (!b.index && b.faces[i].inward.x()>.99f) one.append({0,b.index,i});
        }
    }
    ASSERT_EQ(one.size(),1);
    for (const QString mode : {"object","empty","single","hidden","marquee"}) {
        const QList<FaceKey> none;
        const auto* faces = mode=="object" ? nullptr : mode=="empty" ? &none : mode=="marquee" ? &all : &one;
        const auto keys = mode=="marquee" || mode=="object" ? solids : BrushKeys{{0,0}};
        for (int i=-4; i<24; ++i) {
            camera.yaw = 2*((i+12)%12-6);
            camera.pitch = (i+6)%5-2;
            QElapsedTimer timer;
            timer.start();
            const auto frame = renderMapGpu(gpu,scene,camera,size,textures,0,0,keys,{},RenderStyle::Shaded,
                                            true,0,faces,mode!="hidden");
            const auto ns = timer.nsecsElapsed();
            ASSERT_FALSE(frame.isNull());
            ASSERT_TRUE(gpu.isVulkan());
            if (i==-4) qInfo().noquote() << "device" << mode << gpu.stats().device;
            if (i<0) continue;
            timer.restart();
            const auto hit = pickMapSurface(scene,camera,size,{671,368},textures,0,RenderStyle::Shaded);
            const auto pick = timer.nsecsElapsed();
            ASSERT_TRUE(hit);
            EXPECT_EQ(hit->brush,0);
            const auto c = frame.pixel(500,540);
            EXPECT_EQ(qRed(c)>qBlue(c),mode!="empty" && mode!="hidden");
            qInfo().noquote() << "tool" << mode << i << ns << pick << gpu.stats().overlayDraws
                              << gpu.stats().triangles << qRed(c) << qBlue(c);
        }
    }
}

TEST(VulkanMixedOverlap, DISABLED_FastTurnsWithEntities) {
    const auto path = qEnvironmentVariable("GAMS_MIXED_OVERLAP_MAP");
    const auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),path);
    const auto original = BrushScene::build(draft);
    ASSERT_EQ(original.brushes.size(),12026);
    ASSERT_EQ(original.points.size(),4096);
    MapModels models;
    models.refresh(draft,original.points);
    ASSERT_EQ(models.spriteCount(),1024);
    ASSERT_EQ(std::count_if(original.points.cbegin(),original.points.cend(),
             [](const auto& point) { return point.renderMode==2 && point.renderAmount==144; }),1024);
    const auto wad = wad::Archive::open(QFileInfo(path).absolutePath()+"/overlap.wad");
    ASSERT_TRUE(wad);
    QHash<QString,QImage> textures;
    for (int i=0; i<wad.value().entries().size(); ++i) {
        const auto tile = wad.value().image(i,0);
        ASSERT_TRUE(tile);
        textures.insert(wad.value().entries()[i].name,tile.value());
    }
    const QSize size(1342,736);
    const auto style = RenderStyle::Shaded;
    for (const QString mode : {"empty","color","wall","slope"}) {
        auto scene = original;
        if (mode=="empty") scene.points.clear();
        const bool slope = mode!="wall";
        const int lane = slope ? 1800 : 0;
        EditorCamera camera{{0,0,0},0,0};
        camera.filter = camera.largeCache = camera.cacheDenseWorld = camera.cacheStaticBrushes = true;
        camera.transparentToolTextures = camera.entityOpacity = true;
        QImage ids;
        if (!scene.points.isEmpty()) {
            camera.models = &models;
            camera.targetLinks = {{{225,float(lane-90),88},{225,float(lane+90),88}}};
            if (mode!="color") camera.pointIds = &ids;
        }
        WalkGpu gpu(BrushApi::Vulkan);
        int flashes = 0, wrongPicks = 0;
        for (int i=-6; i<48; ++i) {
            const int step = (i+12)%12;
            camera.yaw = 6*(step<6 ? step-3 : 9-step);
            camera.pitch = 2*((i+6)%7-3);
            camera.eye = {float(4*((i+6)%7-3)),lane+camera.yaw*.5f,0};
            camera.spriteSeconds = (i+6)/30.;
            QElapsedTimer timer;
            timer.start();
            const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},style,false);
            const auto ns = timer.nsecsElapsed();
            ASSERT_FALSE(frame.isNull());
            ASSERT_TRUE(gpu.isVulkan());
            if (i==-6) qInfo().noquote() << "cold" << mode << ns << gpu.stats().device;
            if (i<0) continue;
            timer.restart();
            const auto hit = pickMapSurface(scene,camera,size,{671,368},textures,0,style);
            const auto pickNs = timer.nsecsElapsed();
            ASSERT_TRUE(hit);
            // Only PANEL and the coincident AAATRIGGER cover the central patch.
            int red = 0;
            for (int y=328;y<=408;y+=10)
                for (int x=591;x<=751;x+=20) {
                    const auto pixel = frame.pixel(x,y);
                    red += qRed(pixel)>qBlue(pixel);
                }
            flashes += red;
            wrongPicks += hit->brush!=(slope ? 13 : 1);
            qInfo().noquote() << "mixed" << mode << i << ns << pickNs << red << hit->brush
                              << gpu.stats().overlayDraws << gpu.lastReadbackBytes();
        }
        EXPECT_EQ(flashes,0) << mode.toStdString();
        EXPECT_EQ(wrongPicks,0) << mode.toStdString();
    }
}

TEST(VulkanMixedOverlap, OpaqueWinsDepthTieInEitherOrderAndExposedToolStillBlends) {
    for (bool reverse : {false,true}) {
        MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
        ASSERT_TRUE(draft.addBox({64,-48,-50},{68,64,50},"AAATRIGGER"));
        ASSERT_TRUE(draft.addBox({64,-64,-48},{66,12,48},"PANEL"));
        auto scene = BrushScene::build(draft);
        if (reverse) scene.brushes.swapItemsAt(0,1);
        QImage tile(8,8,QImage::Format_ARGB32);
        tile.fill(Qt::red);
        QHash<QString,QImage> textures{{"AAATRIGGER",tile}};
        tile.fill(Qt::blue);
        textures.insert("PANEL",tile);
        EditorCamera camera{{0,0,0},0,0};
        camera.transparentToolTextures = true;
        WalkGpu gpu(BrushApi::Vulkan);
        const QSize size(160,120);
        for (bool cache : {false,true}) {
            camera.cacheStaticBrushes = cache;
            for (int yaw : {-8,5,-4,9,0}) {
                camera.yaw = yaw;
                const auto frame = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},RenderStyle::Textured,false);
                ASSERT_FALSE(frame.isNull());
                EXPECT_EQ(frame.pixel(80,60),qRgb(0,0,255));
                const auto hit = pickMapSurface(scene,camera,size,{80,60},textures,0,RenderStyle::Textured);
                ASSERT_TRUE(hit);
                EXPECT_EQ(hit->brush,1);
                const auto wing = std::max(qRed(frame.pixel(14,60)),qRed(frame.pixel(146,60)));
                EXPECT_GT(wing,100);
                EXPECT_LT(wing,200);
            }
        }
    }
}

TEST(VulkanMixedOverlap, TransparentMarkersKeepIdsAndSelectionWithoutCpuDepth) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({80,-90,-70},{82,90,70},"HINT"));
    ASSERT_TRUE(draft.addBox({128,-140,-120},{130,140,120},"WALL"));
    auto scene = BrushScene::build(draft);
    scene.points = {{0x123456,{44,0,0},"info_target",2,144},
                    {65,{100,20,0},"info_target",2,100}};
    QImage ids, tile(4,4,QImage::Format_ARGB32);
    tile.fill(Qt::green);
    QHash<QString,QImage> textures{{"HINT",tile}};
    tile.fill(Qt::blue);
    textures.insert("WALL",tile);
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.transparentToolTextures = camera.entityOpacity = true;
    camera.pointIds = &ids;
    const QSize size(320,180);
    for (int selected : {-1,0x123456}) {
        const auto reference = renderMap(scene,camera,size,textures,selected,-1,0,{},{},RenderStyle::Textured,true);
        const auto expectedIds = ids;
        const auto frame = renderMapGpu(gpu,scene,camera,size,textures,selected,-1,{},{},RenderStyle::Textured,true);
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(frame,reference);
        EXPECT_EQ(ids,expectedIds);
        EXPECT_EQ(ids.pixel(160,90),0x123457u);
        EXPECT_TRUE(gpu.overlayDepth().isEmpty());
        EXPECT_GE(gpu.stats().overlayDraws,3);
    }
}

TEST(VulkanMixedOverlap, OpaqueMarkerRunsKeepPerEntityIdsAcrossSelection) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({180,-192,-128},{182,192,128},"HINT"));
    auto scene = BrushScene::build(draft);
    for (int i=-2; i<=2; ++i)
        scene.points.append(ScenePoint{0x123456+i,{120,float(i*23),0},"info_target"});
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes = camera.transparentToolTextures = camera.largeCache = true;
    QImage ids;
    camera.pointIds = &ids;
    WalkGpu gpu(BrushApi::Vulkan);
    for (int selected : {-1,0x123456,-1}) {
        const auto frame = renderMapGpu(gpu,scene,camera,{320,180},{},selected,-1,{},{},RenderStyle::Textured,true);
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(gpu.stats().modelDraws,selected<0 ? 1 : 3);
        EXPECT_EQ(ids.pixel(160,90),0x123457u);
        QSet<QRgb> hits;
        for (int x=0; x<320; ++x) hits.insert(ids.pixel(x,90));
        for (unsigned id=0x123455; id<=0x123459; ++id) EXPECT_TRUE(hits.contains(id));
    }
}

TEST(SoftwareOverlay, WrappedMaskedToolTextureMatchesGenericSampler) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    ASSERT_TRUE(draft.addBox({30,-56,-48}, {32,56,48}, "HINT"));
    ASSERT_TRUE(draft.addBox({64,-96,-80}, {72,96,80}, "WALL"));
    const auto scene = BrushScene::build(draft);
    QImage tile(8, 8, QImage::Format_ARGB32);
    for (int y = 0; y < tile.height(); ++y)
        for (int x = 0; x < tile.width(); ++x)
            tile.setPixel(x, y, qRgba(24 * x, 24 * y, 125, ((x + y) % 3) ? 255 : 0));
    EditorCamera camera{{2.3f, -4.7f, 1.1f}, 13.f, 7.f};
    camera.transparentToolTextures = true;
    auto render = [&](const QImage& overlay) {
        return renderMap(scene, camera, {579, 321}, {{"HINT", overlay}}, -1, -1, 0,
                         {}, {}, RenderStyle::Textured, false);
    };
    const auto reference = render(tile.convertToFormat(QImage::Format_RGBA8888));
    ASSERT_FALSE(reference.isNull());
    EXPECT_EQ(render(tile), reference);
}
TEST(SoftwareOverlay, LayeredToolFacesAndEntityIdsMatchAcrossScanlineBands) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    for (int n = 0; n < 24; ++n) {
        const float x = 22.f + n * 3;
        ASSERT_TRUE(draft.addBox({x, -20.f - n, -28}, {x + 1, 20.f + n, 29},
                                 n % 2 ? "HINT" : "CLIP"));
    }
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"},{"origin","8 8 6"},{"_light","255 150 60 220"}}));
    auto scene = BrushScene::build(draft);
    WalkLighting lighting(draft, scene, {}, WalkLighting::Shadows::DirectLight);
    scene.points = {{31, {51, 1, 0}, "info_target"}, {72, {17, 14, 0}, "info_target"}};
    QImage tile(8, 8, QImage::Format_ARGB32);
    tile.fill(Qt::red);
    QHash<QString, QImage> textures{{"HINT", tile}};
    tile.fill(Qt::blue);
    textures.insert("CLIP", tile);
    EditorCamera camera{{0, 0, 0}, 8.f, 3.f};
    camera.transparentToolTextures = true;
    QImage ids;
    camera.pointIds = &ids;
    const QList<FaceKey> noFaces;
    const QSize size(579, 321);
    for (const auto style : {RenderStyle::Textured, RenderStyle::LegacyLighting}) {
        camera.lighting = style == RenderStyle::LegacyLighting ? &lighting : nullptr;
        const auto reference = renderMap(scene, camera, size, textures, -1, -1, 0, {}, {}, style, false, &noFaces);
        const auto expectedIds = ids;
        ASSERT_FALSE(reference.isNull());
        EXPECT_EQ(renderMap(scene, camera, size, textures, -1, -1, 0, {}, {}, style, false), reference);
        EXPECT_EQ(ids, expectedIds);
    }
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
TEST_P(BrushRendererTest, DisplayedPointIdsFollowGlassOcclusionAndResize) {
    auto map = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(map);
    MapDraft draft(map.value());
    ASSERT_TRUE(draft.addBox({32,-12,-12}, {36,12,12}, "GLASS"));
    auto scene = BrushScene::build(draft);
    scene.brushes.first().renderMode = 2;
    scene.brushes.first().renderAmount = 96;
    scene.points.append({17, {64,0,0}, "info_target"});
    WalkGpu gpu(GetParam());
    EditorCamera camera{{0,0,0}, 0, 0};
    QImage ids;
    camera.pointIds = &ids;
    camera.entityOpacity = true;
    camera.cacheStaticBrushes = true;
    for (bool behind : {true, false, true}) {
        scene.points.first().position.setX(behind ? 64.f : 18.f);
        const QSize size = behind ? QSize(128,80) : QSize(96,64);
        const auto image = renderMapGpu(gpu, scene, camera, size, {}, -1,-1, {},{}, RenderStyle::Textured, true);
        if (image.isNull()) GTEST_SKIP() << "Requested hardware backend unavailable";
        ASSERT_EQ(ids.size(), size);
        const QPoint center(size.width()/2, size.height()/2);
        EXPECT_EQ(ids.pixel(center), behind ? 0u : 18u);
        for (auto pixel : {center, QPoint(0,0)})
            EXPECT_EQ(int(ids.pixel(pixel))-1, pickMapPoint(scene, camera, size, pixel, {}, 0, RenderStyle::Textured));
    }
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
