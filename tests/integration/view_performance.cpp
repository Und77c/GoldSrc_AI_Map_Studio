#include "apps/desktop/brush_selection.h"
#include "apps/desktop/brush_backend.h"
#include "apps/desktop/brush_pick_index.h"
#include "apps/desktop/opening_index.h"
#include "apps/desktop/coplanar_faces.h"
#include "apps/desktop/view_bvh.h"
#include "apps/desktop/view_pacing.h"
#include "apps/desktop/map_memory.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/editor_materials.h"
#include <QDir>
#include <QCryptographicHash>
#include <cstring>
#include <QtMath>
#include <QtEndian>
#include "apps/desktop/walk_gpu.h"
#include <gtest/gtest.h>
#include <QGuiApplication>
#include <QScreen>
#include <QScopeGuard>
#include <QWindow>
#include <QThread>
#include <QElapsedTimer>
#include <random>
#include <QTest>
#include <QWheelEvent>
#include <QApplication>
#include "apps/desktop/bsp_view.h"
#include <QFileInfo>
#include <QTemporaryDir>
#include "apps/desktop/map_models.h"
#include "apps/desktop/model_pick.h"

namespace gams {
TEST(ViewPerformance, MipmapDecisionIgnoresPaddingAndDetectsLastTransparentTexel) {
    EXPECT_FALSE(needsMipmaps({}));
    for (auto format : {QImage::Format_ARGB32, QImage::Format_RGBA8888}) {
        for (int width : {1, 3, 4, 7, 16, 17, 255, 256}) {
            const int stride = (width+3)*4;
            QByteArray storage(stride*3, '\0');
            QImage image(reinterpret_cast<uchar*>(storage.data()),width,3,stride,format);
            image.fill(QColor(11,22,33));
            EXPECT_FALSE(needsMipmaps(image));
            image.setPixelColor(width-1,2,QColor(12,22,33));
            EXPECT_TRUE(needsMipmaps(image));
            for (auto point : {QPoint(0,0), QPoint(width/2,1), QPoint(width-1,2)}) {
                const auto old = image.pixelColor(point);
                image.setPixelColor(point,QColor(1,2,3,254));
                EXPECT_FALSE(needsMipmaps(image));
                image.setPixelColor(point,old);
            }
        }
    }
}

TEST(ViewPerformance, LargeOpaqueMipmapScan) {
    const bool trace = qEnvironmentVariableIsSet("GAMS_LOAD_TRACE");
    QImage image(4096, trace ? 2758 : 8, QImage::Format_ARGB32);
    image.fill(qRgb(51,29,11));
    image.setPixel(image.width()-1,image.height()-1,qRgb(51,29,12));
    for (int i=0; i<(trace ? 12 : 1); ++i) {
        QElapsedTimer clock;
        clock.start();
        ASSERT_TRUE(needsMipmaps(image));
        if (trace) qInfo("mip_scan_us=%lld",clock.nsecsElapsed()/1000);
    }
}

TEST(ViewPerformance, ParallelVolumeTreeKeepsOrderAndRefitsAcrossPartitions) {
    constexpr int count=65539;
    auto bounds=[](int i) {
        const QVector3D point(i%127,i%233,i%19);
        return ViewBounds{point,point+QVector3D(2,2,2)};
    };
    ViewBvh serial,parallel;
    QThreadPool pool;
    pool.setMaxThreadCount(4);
    serial.build(count,bounds);
    parallel.build(count,bounds,&pool);
    for (int i : {0,1,16384,32768,count-1}) {
        const ViewBounds moved{{-8,-8,-8},{0,0,0}};
        serial.refit(i,moved);
        parallel.refit(i,moved);
    }
    for (int size : {1,32,256}) {
        const ViewBounds box{{-4,-4,-4},{float(size),float(size),float(size)}};
        auto query=[&](const ViewBvh& tree) {
            std::vector<int> result;
            tree.query([&](const auto& b){return b.intersects(box);},[&](int id){result.push_back(id);});
            return result;
        };
        EXPECT_EQ(query(serial),query(parallel));
    }
}

TEST(ViewPerformance, RoamingFrustumMatchesAllLeavesAcrossParallelSplits) {
    std::vector<ViewBounds> boxes;
    for (int i=0;i<65539;++i) {
        const QVector3D p((i%256-128)*64.f,(i/256-128)*64.f,(i%37-18)*8.f);
        boxes.push_back({p,p+QVector3D(32,64,24)});
    }
    QThreadPool pool;
    pool.setMaxThreadCount(3);
    ViewBvh tree;
    tree.build(int(boxes.size()),[&](int i){return boxes[i];},&pool);
    for (int step=0;step<24;++step) {
        const int moved=step*256;
        boxes[moved]={{-100,-100,-100},{100,100,100}};
        tree.refit(moved,boxes[moved]);
        QMatrix4x4 view;
        view.rotate(15.f*step,0,1,0);
        view.translate(-32.f*step,0,step%4==0 ? 24000.f : 0.f);
        const ViewFrustum f(view,1,-1.5f,step%3==1 ? 1024.f : 0.f);
        std::vector<int> actual,reference;
        tree.query(f,[&](int i){actual.push_back(i);});
        tree.query([&](const ViewBounds& b){return f(b);},[&](int i){reference.push_back(i);});
        ASSERT_EQ(actual,reference) << step;
        std::sort(actual.begin(),actual.end());
        reference.clear();
        for (int i=0;i<int(boxes.size());++i) if (f(boxes[i])) reference.push_back(i);
        ASSERT_EQ(actual,reference) << step;
    }
}

TEST(ViewPerformance, VolumeRayAndFrustumMatchBruteForceAfterRefit) {
    std::mt19937 rng(123456);
    std::uniform_real_distribution<float> pos(-32000,32000);
    std::vector<ViewBounds> boxes;
    for (int i=0; i<1500; ++i) {
        QVector3D point(pos(rng),pos(rng),pos(rng));
        boxes.push_back({point, point + QVector3D(1024,1024,2048)});
    }
    boxes.push_back({{-50000,-50000,-50000},{50000,50000,50000}});
    ViewBvh tree;
    tree.build(int(boxes.size()), [&](int i) { return boxes[i]; });
    auto compare = [&](auto test) {
        std::vector<int> expected, actual;
        for (int i=0; i<int(boxes.size()); ++i)
            if (test(boxes[i])) expected.push_back(i);
        tree.query(test,[&](int id) { actual.push_back(id); });
        std::sort(actual.begin(), actual.end());
        EXPECT_EQ(expected, actual);
    };
    for (int i=0; i<90; ++i) {
        boxes[i] = {{-1,-1,-1},{1,1,2}};
        tree.refit(i,boxes[i]);
        const auto direction = QVector3D(pos(rng),pos(rng),pos(rng)).normalized();
        compare([&](ViewBounds b) { return b.ray({},direction,50000); });
        compare([&](ViewBounds b) { return b.intersects(boxes[i]); });
        QMatrix4x4 view;
        view.rotate(i*4.f,1,1,0);
        compare(ViewFrustum(view,1,-1.5f,i%2 ? 4096 : 0));
    }
    const ViewFrustum finite({},1,-1,512);
    EXPECT_TRUE(finite({{-1,-1,-5},{1,1,2}}));
    EXPECT_TRUE(finite({{512,0,512},{513,1,514}}));
    EXPECT_FALSE(finite({{0,0,513},{1,1,515}}));
    EXPECT_FALSE(finite({{-5,-5,-12},{5,5,-1}}));
    EXPECT_FALSE(finite({{32,0,12},{36,1,14}}));
    EXPECT_TRUE(ViewFrustum({},1,-1,0)({{0,0,32000},{1,1,32001}}));
}
TEST(ViewPerformance, VulkanModelFrustumMatchesSixPlanesAtClipEdges) {
    std::mt19937 rng(123456);
    std::uniform_real_distribution<float> pos(-400,400);
    for (int i=0; i<160; ++i) {
        QMatrix4x4 m;
        if (i>1) {
            m.translate(pos(rng),pos(rng),pos(rng));
            m.rotate(i*4.f,1,1,0);
            m.scale(i%3 ? .025f : -2.f,1,3);
        }
        const auto farZ = i%2 ? 512.f : 0.f;
        const ViewFrustum reference(m,1,-1.5f,farZ);
        auto check = [&](const ViewBounds& b) {
            EXPECT_EQ(ViewFrustum::intersectsModel(m,1,-1.5f,farZ,b),reference(b));
        };
        for (float z : {.7499f,.75f,1.f,512.25f,512.251f}) {
            check({{0,0,z},{0,0,z}});
            check({{z+.25f,0,z},{z+1,1,z}});
        }
        for (int j=0;j<512;++j) {
            QVector3D lo(pos(rng),pos(rng),pos(rng));
            check({lo,lo+QVector3D(16,64,32)});
        }
    }
}
TEST(ViewPerformance, Round11TurbineMatrix) {
    const auto root = qEnvironmentVariable("GAMS_TURBINE");
    if (root.isEmpty()) GTEST_SKIP() << "Opt-in synthetic MAP matrix";
    const auto dir = QDir(root);
    EditorMaterials materials;
    materials.setCacheOptions(128,false,true);
    ASSERT_TRUE(materials.load({dir.filePath("lagoon.wad")}).isEmpty());
    const QSize size(1920,1080);
    WalkGpu vk;
    const auto output = qEnvironmentVariable("GAMS_TURBINE_IMAGES");
    for (auto name : {"Reef","Surge","Shelf","Drop","Abyss","Abyss_static","Abyss_mdl","Abyss_spr","Abyss_empty","Overflow"}) {
        SCOPED_TRACE(name);
        const auto path = dir.filePath(QString(name)+".map");
        if (QString(name) == "Overflow") {
            // Thirty-two copies of this historical grid exceed the dense face budget.
            const auto single = MapDocument::read(path);
            ASSERT_TRUE(single);
            const auto doc = MapDocument::parse(single.value().originalBytes().repeated(32));
            ASSERT_FALSE(doc);
            EXPECT_EQ(doc.error().code,"map.budget");
            std::cout << "Overflow map.budget" << std::endl;
            continue;
        }
        const auto doc = MapDocument::read(path);
        ASSERT_TRUE(doc);
        MapDraft draft(doc.value(),path);
        const auto scene = BrushScene::build(draft);
        MapModels models;
        models.roots = QStringList{dir.absolutePath()};
        models.refresh(draft,scene.points);
        EditorCamera camera;
        camera.eye = {-16,0,64};
        camera.yaw = camera.pitch = 0;
        camera.focalRatio = .5f/std::tan(qDegreesToRadians(36.5f));
        camera.farClip = 32768;
        camera.models = &models;
        camera.modelDistance = 0;
        camera.filter = camera.largeCache = camera.cacheStaticBrushes = camera.profile = true;
        camera.entityOpacity = camera.transparentToolTextures = true;
        QHash<QString,int> used;
        for (const auto& brush : scene.brushes)
            for (const auto& face : brush.faces) ++used[face.texture.toUpper()];
        materials.updateUsed(used);
        EXPECT_TRUE(materials.unavailableUsedTextures().isEmpty());
        const auto& textures = materials.renderImages();
        ASSERT_FALSE(textures.isEmpty());
        vk.discardDocument();
        for (auto style : {RenderStyle::Textured,RenderStyle::Wireframe,RenderStyle::Flat,RenderStyle::Shaded}) {
            auto draw = [&] {
                return renderMapGpu(vk,scene,camera,size,textures,-1,-1,{},{},style,false);
            };
            camera.modelSeconds = camera.spriteSeconds = QString(name)=="Abyss_static" ? 0 : .375;
            auto first = draw();
            ASSERT_FALSE(first.isNull());
            auto second = draw();
            EXPECT_EQ(first,second);
            const auto stats = vk.stats();
            if (style == RenderStyle::Wireframe) EXPECT_GT(stats.lines,0);
            else EXPECT_GT(stats.triangles,0);
            EXPECT_EQ(stats.geometryBytes,0);
            if (QString(name)=="Abyss") EXPECT_GT(stats.visibleModels,0);
            std::cout << "matrix," << name << ",vk," << int(style)
                      << "," << stats.draws << "," << stats.triangles << "," << stats.lines << "," << stats.geometryBytes
                      << "," << stats.modelBytes << "," << stats.textureBytes << "," << stats.readbackBytes
                      << "," << stats.visibleModels << std::endl;
            if (QString(name)=="Abyss" && !output.isEmpty()) {
                const auto label = QString("vk-%1").arg(int(style));
                ASSERT_TRUE(first.save(QDir(output).filePath(label+".png")));
                camera.spatialCulling = camera.batchTextures = false;
                const auto reference = draw();
                ASSERT_TRUE(reference.save(QDir(output).filePath(label+"-reference.png")));
                EXPECT_EQ(reference,first);
                camera.spatialCulling = camera.batchTextures = true;
                camera.modelSeconds = camera.spriteSeconds = .625;
                const auto later = draw();
                EXPECT_NE(first,later);
                if (qEnvironmentVariableIsSet("GAMS_QA_VULKAN_ONLY")) {
                    ASSERT_TRUE(later.save(QDir(output).filePath(label+"-625.png")));
                    camera.modelSeconds = camera.spriteSeconds = 0;
                    const auto still = draw();
                    ASSERT_TRUE(still.save(QDir(output).filePath(label+"-still.png")));
                    camera.spatialCulling = camera.batchTextures = false;
                    const auto stillReference = draw();
                    ASSERT_TRUE(stillReference.save(QDir(output).filePath(label+"-still-reference.png")));
                    EXPECT_EQ(still,stillReference);
                    camera.modelSeconds = camera.spriteSeconds = .625;
                    const auto laterReference = draw();
                    ASSERT_TRUE(laterReference.save(QDir(output).filePath(label+"-625-reference.png")));
                    EXPECT_EQ(later,laterReference);
                    camera.spatialCulling = camera.batchTextures = true;
                    if (style != RenderStyle::Wireframe) {
                        QWindow host;
                        const bool desktop = qEnvironmentVariableIsSet("GAMS_QA_DIRECT_PIXELS");
                        if (desktop) {
                            host.setFlags(Qt::Window | Qt::FramelessWindowHint);
                            host.setGeometry(QRect(QPoint(),size));
                            host.show();
                            host.requestActivate();
                            ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
                            ASSERT_TRUE(QTest::qWaitForWindowActive(&host));
                            ASSERT_EQ(host.devicePixelRatio(),1.);
                        }
                        vk.setDisplayBlending(true);
                        for (auto t : {0.,.375,.625}) {
                            camera.modelSeconds = camera.spriteSeconds = t;
                            const auto interactive = draw();
                            EXPECT_EQ(vk.lastReadbackBytes(),size.width()*size.height()*4);
                            ASSERT_TRUE(interactive.save(QDir(output).filePath(
                                label+"-qt-"+QString::number(qRound(t*1000))+".png")));
                            if (desktop) {
                                vk.configurePresentation(&host,QRect(QPoint(),size));
                                draw();
                                ASSERT_TRUE(vk.presented());
                                // Give the driver's launch notification time to fade.
                                if (style==RenderStyle::Textured && !t) {
                                    for (int i=0;i<100;++i) {
                                        QTest::qWait(100);
                                        draw();
                                        ASSERT_TRUE(vk.presented());
                                    }
                                } else QTest::qWait(100);
                                ASSERT_TRUE(host.isActive());
                                const auto screen = host.screen()->grabWindow(0,0,0,size.width(),size.height())
                                    .toImage().convertToFormat(QImage::Format_RGB32);
                                ASSERT_EQ(screen.size(),size);
                                ASSERT_TRUE(screen.save(QDir(output).filePath(
                                    label+"-direct-"+QString::number(qRound(t*1000))+".png")));
                                vk.configurePresentation(nullptr);
                                // The system performance overlay can cover the top rows.
                                EXPECT_EQ(screen.copy(0,48,1920,1032),interactive.copy(0,48,1920,1032));
                            }
                        }
                        vk.setDisplayBlending(false);
                        EXPECT_EQ(laterReference,draw());
                    }
                }
            }
        }
    }
}
TEST(ViewPerformance, Round11SceneSwitchSoak) {
    const int seconds = qEnvironmentVariableIntValue("GAMS_SOAK_SECONDS");
    if (seconds < 1) GTEST_SKIP() << "Opt-in renderer lifetime test";
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    EditorCamera camera;
    camera.eye = {};
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = camera.spatialCulling = camera.profile = true;
    WalkGpu vk;
    QElapsedTimer elapsed;
    elapsed.start();
    int frames = 0, changes = 0;
    BrushScene scene;
    QHash<QString,QImage> textures;
    do {
        MapDraft draft(doc.value());
        ASSERT_TRUE(draft.addBox({32,-12,-12},{48,12,float(12+changes%5)},"A"));
        scene = BrushScene::build(draft);
        QImage tile(128,128,QImage::Format_RGBA8888);
        tile.fill(QColor::fromHsv(changes%360,220,190));
        textures.insert("A",tile);
        vk.discardDocument();
        for (auto style : {RenderStyle::Wireframe,RenderStyle::Flat,RenderStyle::Textured,RenderStyle::Shaded}) {
            const QSize size = changes%2 ? QSize(192,128) : QSize(256,192);
            auto draw = [&] { return renderMapGpu(vk,scene,camera,size,textures,-1,-1,{},{},style,false); };
            const auto first = draw();
            ASSERT_FALSE(first.isNull());
            ASSERT_EQ(first,draw());
            if (style == RenderStyle::Wireframe) ASSERT_EQ(vk.stats().lines,12);
            else ASSERT_NE(first.pixel(size.width()/2,size.height()/2),qRgb(28,34,41));
            frames += 2;
        }
        ++changes;
        std::cout << "elapsed_ms=" << elapsed.elapsed() << " scenes=" << changes << " frames=" << frames
                  << " heap=" << vk.stats().heapUsage << " textures=" << vk.stats().textures << std::endl;
        if (seconds >= 60) QThread::msleep(2000);
    } while (elapsed.elapsed() < seconds*1000ll || changes < 50);
}
TEST(ViewPerformance, Round11StaticBudgetKeepsResidentChunks) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP();
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,-12,-12},{36,12,12},"A"));
    const auto box = BrushScene::build(draft).brushes.first();
    EditorCamera camera;
    camera.cacheStaticBrushes = camera.largeCache = camera.spatialCulling = true;
    camera.eye = {};
    camera.yaw = camera.pitch = 0;
    WalkGpu gpu;
    BrushScene scene;
    for (int count : {25000,33000}) {
        scene.brushes = QList<SceneBrush>(count,box);
        auto draw = [&] {
            return renderMapGpu(gpu,scene,camera,{32,32},{},-1,-1,{},{},RenderStyle::Textured,false);
        };
        const auto first = draw();
        ASSERT_FALSE(first.isNull());
        EXPECT_GT(gpu.staticBufferBytes(),48ll<<20);
        EXPECT_LE(gpu.staticBufferBytes(),64ll<<20);
        EXPECT_EQ(first,draw());
        if (count==25000) EXPECT_EQ(gpu.stats().geometryBytes,0);
        else EXPECT_LT(gpu.stats().geometryBytes,6ll<<20);
        camera.yaw = 180;
        EXPECT_NE(first,draw());
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        camera.yaw = 0;
    }
}

TEST(ViewPerformance, Round11LocalUploadMatchesColdBuild) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,-12,-12},{48,12,12},"A"));
    auto scene = BrushScene::build(draft);
    auto box = scene.brushes.first();
    for (int i=1;i<1100;++i) { box.index = i; scene.brushes.append(box); }
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = true;
    auto draw = [&](WalkGpu& gpu) {
        return renderMapGpu(gpu,scene,camera,{128,128},{},-1,-1,{},{},RenderStyle::Flat,false);
    };
    WalkGpu gpu,cold;
    const auto before = draw(gpu);
    ASSERT_FALSE(before.isNull());
    for (auto& face : scene.brushes.last().faces)
        for (auto& p : face.vertices) p.setX(p.x()-16);
    const auto updated = draw(gpu);
    EXPECT_NE(before,updated);
    EXPECT_EQ(updated,draw(cold));
    EXPECT_GT(gpu.stats().geometryBytes,0);
    EXPECT_LT(gpu.stats().geometryBytes,512*1024);
}
TEST(ViewPerformance, LowMemoryPointAndSurfaceSampling) {
    QFile file(qEnvironmentVariable("GAMS_SAMPLE_CSV"));
    const bool measure=!file.fileName().isEmpty();
    if (measure) ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream out(&file);
    if (measure) out<<"step,x,y,point_ns,surface_ns,id,brush,depth\n";
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({96,-64,-48},{112,64,48},"WALL"));
    ASSERT_TRUE(draft.addBox({-256,-16,-16},{-240,16,16},"BACK"));
    auto scene=BrushScene::build(draft);
    const auto back=scene.brushes.last();
    for (int i=2;i<(measure ? 105880 : 2048);++i) {
        auto copy=back;
        copy.index=i;
        scene.brushes.append(copy);
    }
    scene.points.append(ScenePoint{37,{64,0,0},"light"});
    QImage tile(16,16,QImage::Format_ARGB32);
    tile.fill(Qt::green);
    const QHash<QString,QImage> textures{{"WALL",tile}};
    const QSize size(640,360);
    EditorCamera camera{{},0,0};
    camera.largeCache=false;
    BrushPickIndex tree;
    QElapsedTimer clock;
    clock.start();
    tree.prepare(scene.brushes);
    qInfo("sample index build_ns=%lld",clock.nsecsElapsed());
    ASSERT_TRUE(tree.canSample(scene.brushes));
    constexpr auto style=RenderStyle::Textured;
    int points=0,faces=0;
    for (int i=-4;i<(measure ? 96 : 12);++i) {
        const QPoint pixel(320+(i%3 ? (i*97)%600-300 : 0),180+(i%3 ? (i*53)%320-160 : 0));
        camera.farClip=i%7==1 ? 72.f : 0.f;
        clock.start();
        const auto id=pickMapPoint(scene,camera,size,pixel,textures,0,style,{},{},&tree);
        const auto pointNs=clock.nsecsElapsed();
        clock.restart();
        const auto hit=pickMapSurface(scene,camera,size,pixel,textures,0,style,&tree);
        const auto surfaceNs=clock.nsecsElapsed();
        if (i<0) continue;
        if (id==37) ++points;
        if (hit) ++faces;
        if (measure) out<<i<<','<<pixel.x()<<','<<pixel.y()<<','<<pointNs<<','<<surfaceNs<<','
                        <<id<<','<<(hit ? hit->brush : -1)<<','<<(hit ? hit->position.x() : 0)<<'\n';
        auto serial=camera;
        serial.spatialCulling=false;
        EXPECT_EQ(id,pickMapPoint(scene,serial,size,pixel,textures,0,style));
        const auto ref=pickMapSurface(scene,serial,size,pixel,textures,0,style);
        ASSERT_EQ(bool(hit),bool(ref));
        if (hit) {
            EXPECT_EQ(hit->position,ref->position);
            EXPECT_EQ(hit->normal,ref->normal);
            EXPECT_EQ(hit->entity,ref->entity);
            EXPECT_EQ(hit->brush,ref->brush);
            EXPECT_EQ(hit->texture,ref->texture);
        }
    }
    EXPECT_GT(points,0);
    EXPECT_GT(faces,0);
    // A detached scene must not use the old tree's row numbers.
    camera.farClip=0;
    scene.brushes.swapItemsAt(0,1);
    ASSERT_FALSE(tree.canSample(scene.brushes));
    auto changed=pickMapSurface(scene,camera,size,{320,180},textures,0,style,&tree);
    ASSERT_TRUE(changed);
    EXPECT_EQ(changed->brush,0);
    EXPECT_EQ(changed->position.x(),96.f);
}

TEST(ViewPerformance, PointSamplingMatchesFullFrameAcrossAnimationAndOcclusion) {
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),dir.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"),dir.filePath("signal.spr")));
    const auto doc = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "cycler" "origin" "150 20 0" "model" "fan.mdl"}
        {"classname" "env_sprite" "origin" "120 -20 0" "model" "signal.spr" "framerate" "5"}
        {"classname" "light" "origin" "100 0 0"}
        {"classname" "light" "origin" "140 0 0"})");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),dir.filePath("pick.map"));
    ASSERT_TRUE(draft.addBox({50,-4,-4},{56,4,4},"{MASK"));
    auto scene = BrushScene::build(draft);
    scene.brushes.first().displayGroups = ClipGroup;
    MapModels models;
    models.refresh(draft,scene.points);
    ASSERT_TRUE(models.get(draft.entityIdAt(1)));
    ASSERT_TRUE(models.sprite(draft.entityIdAt(2)));
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.largeCache = camera.entityOpacity = camera.masked = true;
    camera.models = &models;
    QImage ids, tile(8,8,QImage::Format_ARGB32);
    camera.pointIds = &ids;
    const QSize size(224,144);
    BrushPickIndex index;
    for (int phase=0;phase<4;++phase) {
        camera.modelSeconds = camera.spriteSeconds = .3*phase;
        auto model = *models.get(draft.entityIdAt(1));
        const auto box = model.localPoseBounds(camera.modelSeconds);
        model.transform.setToIdentity();
        model.faces(camera.modelSeconds,[&](const auto& points,const auto&,const QImage*) {
            for (const auto& p : points)
                for (int axis=0;axis<3;++axis)
                    ASSERT_TRUE(p[axis] >= box.min[axis] && p[axis] <= box.max[axis]);
        });
        tile.fill(phase==1 ? Qt::transparent : Qt::blue);
        const QHash<QString,QImage> textures{{"{MASK",tile}};
        const int hidden = phase==2 ? ClipGroup : 0;
        scene.brushes.first().renderMode = phase==3 ? 2 : 0;
        scene.brushes.first().renderAmount = 110;
        EXPECT_FALSE(index.canSample(scene.brushes));
        index.prepare(scene.brushes);
        ASSERT_TRUE(index.canSample(scene.brushes));
        camera.spatialCulling = false;
        ASSERT_FALSE(renderMap(scene,camera,size,textures,-1,-1,hidden,{},{},RenderStyle::Textured).isNull());
        camera.spatialCulling = true;
        auto check = [&](QPoint at) {
            EXPECT_EQ(pickMapPoint(scene,camera,size,at,textures,hidden,RenderStyle::Textured),
                      int(ids.pixel(at))-1) << phase << " at " << at.x() << "," << at.y();
            EXPECT_EQ(pickMapPoint(scene,camera,size,at,textures,hidden,RenderStyle::Textured,{},{},&index),
                      int(ids.pixel(at))-1) << phase << " at " << at.x() << "," << at.y();
        };
        check({112,72});
        for (int y=0;y<size.height();y+=9)
            for (int x=0;x<size.width();x+=7) check({x,y});
        if (phase==0) EXPECT_EQ(ids.pixel(112,72),0u);
        if (phase==1 || phase==2) EXPECT_EQ(int(ids.pixel(112,72))-1,draft.entityIdAt(3));
    }
    scene.brushes.first().low = scene.brushes.constFirst().high;
    index.prepare(scene.brushes);
    EXPECT_FALSE(index.canSample(scene.brushes));
}

TEST(ViewPerformance, PointSamplingMatchesVulkanFixtureWithCulling) {
    const auto root = qEnvironmentVariable("GAMS_TURBINE");
    if (root.isEmpty() || !QFile::exists(QDir(root).filePath("Pick.map"))) GTEST_SKIP();
    const auto path = QDir(root).filePath("Pick.map");
    const auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),path);
    const auto scene = BrushScene::build(draft);
    MapModels models;
    models.roots = QStringList{root};
    models.refresh(draft,scene.points);
    EditorMaterials materials;
    materials.setCacheOptions(128,false,true);
    ASSERT_TRUE(materials.load({QDir(root).filePath("lagoon.wad")}).isEmpty());
    QHash<QString,int> used;
    for (const auto& b : scene.brushes)
        for (const auto& face : b.faces) ++used[face.texture.toUpper()];
    materials.updateUsed(used);
    EditorCamera camera;
    camera.eye = {-16,0,64};
    camera.yaw = camera.pitch = 0;
    camera.focalRatio = .5f/std::tan(qDegreesToRadians(36.5f));
    camera.farClip = 32768;
    camera.modelDistance = 0;
    camera.models = &models;
    camera.filter = camera.largeCache = camera.entityOpacity = camera.transparentToolTextures = true;
    const QSize pixels(1920,1080);
    const auto& textures = materials.renderImages();
    QList<qint64> measurements;
    for (double t : {0.,.375,.625}) {
        camera.modelSeconds = camera.spriteSeconds = t;
        for (QPoint p : {QPoint(738,501),QPoint(1182,501),QPoint(960,690),QPoint(460,560),
                         QPoint(1280,350),QPoint(1080,820),QPoint(0,0),QPoint(1919,1079)}) {
            camera.spatialCulling = false;
            const auto expected = pickMapPoint(scene,camera,pixels,p,textures,0,RenderStyle::Textured);
            camera.spatialCulling = true;
            QElapsedTimer clock;
            clock.start();
            const auto actual = pickMapPoint(scene,camera,pixels,p,textures,0,RenderStyle::Textured);
            measurements.append(clock.nsecsElapsed());
            EXPECT_EQ(actual,expected) << p.x() << "," << p.y() << " t=" << t;
        }
    }
    std::sort(measurements.begin(),measurements.end());
    std::cout << "point sample median ms " << measurements[11]/1.e6 << std::endl;
    if (qEnvironmentVariableIsSet("GAMS_LOCAL_EDIT_QA"))
        EXPECT_LE(measurements[11],5000000);
}

TEST(ViewPerformance, VulkanLocalBrushEditUpdatesOnlyChangedVertices) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,-6,-6},{48,6,6},"A"));
    ASSERT_TRUE(draft.addBox({32,100,-6},{48,112,6},"A"));
    const auto boxes = BrushScene::build(draft);
    BrushScene scene;
    auto box = boxes.brushes.last();
    const int count = qEnvironmentVariableIsSet("GAMS_LOCAL_EDIT_QA") ? 25000 : 1400;
    for (int i=0;i<count;++i) {
        box.index = i;
        scene.brushes.append(box);
    }
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = camera.profile = true;
    WalkGpu gpu;
    auto draw = [&](WalkGpu& renderer) {
        return renderMapGpu(renderer,scene,camera,{128,128},{},-1,-1,{},{},RenderStyle::Flat,false);
    };
    const auto empty = draw(gpu);
    ASSERT_FALSE(empty.isNull());
    if (gpu.staticBufferBytes() < 36ll*count*sizeof(BrushGpuVertex)) GTEST_SKIP() << "Small heap";
    // Moving one brush must update the visibility tree even when its old
    // chunk was entirely outside the frustum.
    const int index = count/2;
    for (int i=0;i<6;++i) {
        auto moved = boxes.brushes.at(i%2);
        moved.index = index;
        scene.brushes[index] = moved;
        QElapsedTimer timer;
        timer.start();
        const auto frame = draw(gpu);
        const auto elapsed = timer.nsecsElapsed();
        const auto stats = gpu.stats();
        std::cout << "local," << count << "," << i << "," << elapsed/1.e6 << ","
                  << stats.geometryBytes << "," << stats.rebuilds << std::endl;
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(frame==empty,bool(i%2));
        EXPECT_EQ(stats.rebuilds,0);
        EXPECT_EQ(stats.geometryBytes,36ll*sizeof(BrushGpuVertex));
        EXPECT_EQ(frame,draw(gpu));
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        if (i<2) {
            WalkGpu cold;
            EXPECT_EQ(frame,draw(cold));
        }
    }
    scene.brushes[index].faces.removeLast();
    const auto changed = draw(gpu);
    EXPECT_EQ(gpu.stats().rebuilds,1);
    WalkGpu reference;
    EXPECT_EQ(changed,draw(reference));
}

TEST(ViewPerformance, OpeningIndexMatchesFullScanWithHiddenAndTiedBoxes) {
    QList<SceneBrush> brushes;
    for (int i=0;i<13119;++i) {
        SceneBrush b{};
        b.low={float(i%41-20),float(i%53-26),float(i%100+1)};
        b.high=b.low+QVector3D(4,3,2);
        b.displayGroups=i%5 ? 0 : 1;
        brushes.append(b);
    }
    OpeningIndex index(brushes);
    for (const auto eye : {QVector3D(),QVector3D(30,20,-5),QVector3D(-20,1,87)}) {
        QMatrix4x4 m;
        m.translate(-eye);
        ViewFrustum view(m,1,1,64);
        std::vector<std::pair<float,int>> reference;
        for (int i=0;i<brushes.size();++i) {
            const auto& b=brushes.at(i);
            if (b.displayGroups || !view({b.low,b.high})) continue;
            float dist=0;
            for (int k=0;k<3;++k) {
                const float gap=std::max({0.f,b.low[k]-eye[k],eye[k]-b.high[k]});
                dist+=gap*gap;
            }
            reference.emplace_back(dist,i);
        }
        std::sort(reference.begin(),reference.end());
        if (reference.size()>2048) reference.resize(2048);
        std::sort(reference.begin(),reference.end(),[](auto a,auto b){return a.second<b.second;});
        EXPECT_EQ(index.nearest(brushes,eye,view,1),reference);
    }
}

TEST(ViewPerformance, VulkanCompactWorldMatchesOrdinaryVerticesAndLocalPatch) {
    if (!qEnvironmentVariableIsSet("GAMS_COMPACT_QA")) GTEST_SKIP();
    auto doc=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,100,-8},{48,112,8},"GRID"));
    ASSERT_TRUE(draft.addBox({32,-15,-8},{48,-3,8},"GRID"));
    ASSERT_TRUE(draft.addBox({32,3,-8},{48,15,8},"MISSING"));
    ASSERT_TRUE(draft.addBox({32,-11,-8},{48,1,8},"GRID"));
    const auto boxes=BrushScene::build(draft);
    QImage tile(16,16,QImage::Format_ARGB32);
    tile.fill(Qt::green);
    const QHash<QString,QImage> textures{{"GRID",tile}};
    EditorCamera camera;
    camera.yaw=camera.pitch=0;
    camera.cacheStaticBrushes=camera.largeCache=camera.cacheDenseWorld=camera.profile=true;
    camera.batchTextures=true;
    constexpr int count=160000,first=80003;
    BrushScene scene;
    scene.brushes.reserve(count);
    for (int i=0;i<count;++i) {
        auto box=boxes.brushes.at(i==first ? 1 : i==first+1 ? 2 : 0);
        box.index=i;
        scene.brushes.append(box);
    }
    auto draw=[&](WalkGpu& gpu,const BrushScene& world,QSize pixels) {
        return renderMapGpu(gpu,world,camera,pixels,textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    auto reference=[&](QSize pixels) {
        BrushScene visible;
        visible.brushes={scene.brushes.at(first),scene.brushes.at(first+1)};
        WalkGpu cold;
        return draw(cold,visible,pixels);
    };
    WalkGpu gpu;
    const QSize pixels(160,128);
    const auto initial=draw(gpu,scene,pixels);
    ASSERT_FALSE(initial.isNull());
    ASSERT_EQ(gpu.stats().geometryBytes,36ll*count*sizeof(CompactWorldVertex));
    EXPECT_EQ(gpu.staticBufferBytes(),gpu.stats().geometryBytes);
    EXPECT_EQ(initial,reference(pixels));
    EXPECT_LE(sizeof(CompactWorldVertex),40u);
    camera.gridStep=8;
    camera.uvGrid=true;
    EXPECT_EQ(draw(gpu,scene,pixels),reference(pixels));
    camera.gridStep=0;
    camera.uvGrid=false;
    scene.brushes[first]=boxes.brushes.at(3);
    scene.brushes[first].index=first;
    const auto moved=draw(gpu,scene,pixels);
    EXPECT_EQ(gpu.stats().rebuilds,0);
    EXPECT_EQ(gpu.stats().geometryBytes,36ll*sizeof(CompactWorldVertex));
    EXPECT_NE(moved,initial);
    EXPECT_EQ(moved,reference(pixels));
    camera.gridStep=8;
    camera.uvGrid=true;
    EXPECT_EQ(draw(gpu,scene,pixels),reference(pixels));
    camera.gridStep=0;
    camera.uvGrid=false;
    EXPECT_EQ(draw(gpu,scene,{180,120}),reference({180,120}));
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    WalkGpu ordinary;
    EXPECT_EQ(draw(gpu,boxes,pixels),draw(ordinary,boxes,pixels));
    EXPECT_EQ(gpu.staticBufferBytes(),36ll*4*sizeof(BrushGpuVertex));
}

TEST(ViewPerformance, VulkanGroupPatchKeepsSelectionAndNeighbours) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    for (int i=0;i<4;++i) {
        const double y = i<2 ? 100 : -8;
        const double z = i%2 ? 1 : -7;
        ASSERT_TRUE(draft.addBox({32,y,z},{48,y+12,z+6},i%2 ? "B" : "A"));
    }
    const auto boxes = BrushScene::build(draft);
    QHash<QString,QImage> textures;
    for (const auto& name : {QString("A"),QString("B")}) {
        QImage tile(16,16,QImage::Format_ARGB32);
        tile.fill(name=="A" ? Qt::red : Qt::green);
        textures.insert(name,tile);
    }
    BrushScene scene;
    for (int i=0;i<4100;++i) {
        auto solid = boxes.brushes.at(i%2);
        solid.index = i;
        scene.brushes.append(solid);
    }
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = camera.profile = true;
    constexpr int first = 1022;
    BrushKeys selection{{0,first},{0,first+1}};
    auto draw = [&](WalkGpu& gpu) {
        return renderMapGpu(gpu,scene,camera,{160,128},textures,-1,-1,selection,{},RenderStyle::Textured,true);
    };
    WalkGpu gpu;
    const auto empty = draw(gpu);
    ASSERT_FALSE(empty.isNull());
    if (!gpu.staticBufferBytes()) GTEST_SKIP() << "No static cache";
    const auto saved = scene.brushes;
    for (int i=0;i<2;++i) {
        scene.brushes[first+i] = boxes.brushes.at(2+i);
        scene.brushes[first+i].index = first+i;
    }
    const auto moved = draw(gpu);
    const auto stats = gpu.stats();
    std::cout << "group bytes=" << stats.geometryBytes << " rebuilds=" << stats.rebuilds << std::endl;
    EXPECT_EQ(stats.rebuilds,0);
    EXPECT_EQ(stats.geometryBytes,72ll*sizeof(BrushGpuVertex));
    EXPECT_NE(moved,empty);
    WalkGpu cold;
    EXPECT_EQ(moved,draw(cold));
    EXPECT_EQ(moved,draw(gpu));
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    scene.brushes = saved;
    EXPECT_EQ(empty,draw(gpu));
    EXPECT_EQ(gpu.stats().rebuilds,0);
    EXPECT_EQ(gpu.stats().geometryBytes,72ll*sizeof(BrushGpuVertex));
    scene.brushes[first].faces.detach();
    scene.brushes[first+1].faces.removeLast();
    const auto reshaped = draw(gpu);
    EXPECT_EQ(gpu.stats().rebuilds,1);
    WalkGpu reference;
    EXPECT_EQ(reshaped,draw(reference));
    // The editor must not rebuild the full static world on every tick
    // when a grab crosses a gap or the last brush changes its material.
    for (bool gap : {true,false}) {
        scene.brushes = saved;
        camera.cacheStaticBrushes = true;
        camera.patchOnly = false;
        EXPECT_EQ(empty,draw(gpu));
        ASSERT_GT(gpu.staticBufferBytes(),0);
        scene.brushes[first] = boxes.brushes.at(2);
        scene.brushes[first].index = first;
        const int other = first+(gap ? 3 : 1);
        scene.brushes[other] = boxes.brushes.at(3);
        scene.brushes[other].index = other;
        if (!gap) scene.brushes[other].faces.first().texture = "A";
        camera.cacheStaticBrushes = false;
        camera.patchOnly = true;
        const auto streamed = draw(gpu);
        ASSERT_FALSE(streamed.isNull());
        EXPECT_EQ(gpu.staticBufferBytes(),0);
        camera.patchOnly = false;
        EXPECT_EQ(streamed,draw(reference));
        camera.cacheStaticBrushes = true;
        EXPECT_EQ(streamed,draw(gpu));
    }
}

TEST(ViewPerformance, VulkanGroupPreviewStreamsBeyondPatchLimit) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,90,-6},{48,102,6},"A"));
    ASSERT_TRUE(draft.addBox({32,-6,-6},{48,6,6},"A"));
    const auto boxes = BrushScene::build(draft);
    BrushScene scene;
    for (int i=0;i<2048;++i) {
        auto b = boxes.brushes.first();
        b.index = i;
        scene.brushes.append(b);
    }
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.largeCache = camera.cacheStaticBrushes = camera.profile = true;
    BrushKeys selection;
    auto draw = [&](WalkGpu& gpu) {
        return renderMapGpu(gpu,scene,camera,{128,128},{},-1,-1,selection,{},RenderStyle::Flat,true);
    };
    WalkGpu gpu;
    const auto empty = draw(gpu);
    ASSERT_FALSE(empty.isNull());
    if (!gpu.staticBufferBytes()) GTEST_SKIP() << "No static cache";
    const auto saved = scene.brushes;
    for (int count : {512,513}) {
        camera.cacheStaticBrushes = false;
        camera.patchOnly = true;
        for (int i=0;i<count;++i) {
            scene.brushes[i] = boxes.brushes.last();
            scene.brushes[i].index = i;
            selection.insert({0,i});
        }
        const auto frame = draw(gpu);
        ASSERT_FALSE(frame.isNull());
        EXPECT_NE(frame,empty);
        EXPECT_EQ(gpu.staticBufferBytes()>0,count==512);
        if (count==512) EXPECT_EQ(gpu.stats().geometryBytes,512ll*36*sizeof(BrushGpuVertex));
        camera.patchOnly = false;
        WalkGpu reference;
        EXPECT_EQ(frame,draw(reference));
        scene.brushes = saved;
        selection.clear();
        camera.cacheStaticBrushes = true;
        EXPECT_EQ(empty,draw(gpu));
    }
}

TEST(ViewPerformance, VulkanPatchKeepsTextureSlotsAndInvalidatesBothPagesOnUndo) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,100,-6},{48,112,6},"A"));
    ASSERT_TRUE(draft.addBox({32,100,-6},{48,112,6},"B"));
    ASSERT_TRUE(draft.addBox({32,-6,-6},{48,6,6},"B"));
    const auto boxes = BrushScene::build(draft);
    QHash<QString,QImage> textures;
    for (const auto& name : {QString("A"),QString("B")}) {
        QImage tile(16,16,QImage::Format_ARGB32);
        tile.fill(name=="A" ? Qt::red : Qt::green);
        textures.insert(name,tile);
    }
    constexpr int index = (256*1024)/(36*sizeof(BrushGpuVertex));
    BrushScene scene;
    for (int i=0;i<8200;++i) {
        auto solid = boxes.brushes.at(i%2);
        solid.index = i;
        scene.brushes.append(solid);
    }
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = camera.profile = true;
    camera.spatialCulling = camera.batchTextures = true;
    WalkGpu gpu;
    auto draw = [&](WalkGpu& renderer, bool selected=false) {
        return renderMapGpu(renderer,scene,camera,{128,128},textures,0,selected ? index : -1,
                            {},{},RenderStyle::Textured,selected);
    };
    const auto empty = draw(gpu);
    ASSERT_FALSE(empty.isNull());
    if (gpu.staticBufferBytes() <= (16ll<<20)) GTEST_SKIP() << "No large cache";
    const auto saved = scene.brushes;
    scene.brushes[index] = boxes.brushes.at(2);
    scene.brushes[index].index = index;
    const auto selected = draw(gpu,true);
    EXPECT_EQ(gpu.stats().rebuilds,0);
    EXPECT_EQ(gpu.stats().geometryBytes,36ll*sizeof(BrushGpuVertex));
    WalkGpu cold;
    EXPECT_EQ(selected,draw(cold,true));
    const auto green = draw(gpu);
    EXPECT_NE(selected,green);
    EXPECT_NE(empty,green);
    EXPECT_EQ(green,draw(cold));
    // A second dirty brush forces a full layout check. The original page
    // digests must not suppress the two uploads that restore the old mesh.
    scene.brushes = saved;
    scene.brushes[index+2].faces.detach();
    EXPECT_EQ(empty,draw(gpu));
    EXPECT_EQ(gpu.stats().rebuilds,1);
    EXPECT_EQ(gpu.stats().geometryBytes,2*256*1024);
    EXPECT_EQ(empty,draw(gpu));
    EXPECT_EQ(gpu.stats().geometryBytes,0);
}

TEST(ViewPerformance, SimulatedSmallHeapAndFailedWorldReservations) {
    constexpr size_t stride = 3*sizeof(BrushGpuVertex);
    const auto capacity = [&](int mib) { return int((size_t(mib)<<20)/stride)*3; };
    for (int mib : {0,16,32,64}) {
        std::vector<size_t> attempts;
        auto reserve = [&](size_t bytes) {
            attempts.push_back(bytes);
            EXPECT_EQ(bytes%stride,0u);
            return bytes <= size_t(mib)<<20;
        };
        EXPECT_EQ(reserveWorldPrefix(capacity(128),true,reserve),mib ? capacity(mib) : -1);
        EXPECT_EQ(attempts.size(),mib==64 ? 1u : mib==32 ? 2u : 3u);
        attempts.clear();
        EXPECT_EQ(reserveWorldPrefix(capacity(128),false,reserve),mib ? capacity(16) : -1);
        EXPECT_EQ(attempts.size(),1u);
    }
}

TEST(ViewPerformance, VulkanBudgetBoundariesAndVisibleTail) {
    if (!qEnvironmentVariableIsSet("GAMS_BOUNDARY_QA")) GTEST_SKIP() << "Opt-in in-memory scenes";
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,100,-6},{48,112,6},"A"));
    ASSERT_TRUE(draft.addBox({32,-6,-6},{48,6,6},"A"));
    const auto boxes = BrushScene::build(draft);
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = camera.profile = true;
    WalkGpu gpu;
    for (auto mib : {16,48,64,96,128,192,256}) for (int plus : {0,1}) {
        gpu.discardDocument();
        const int count = int((mib*1024ll*1024)/(36*sizeof(BrushGpuVertex)))+plus;
        BrushScene scene;
        scene.brushes = QList<SceneBrush>(count,boxes.brushes.first());
        scene.brushes.last() = boxes.brushes.last();
        auto draw = [&] {
            return renderMapGpu(gpu,scene,camera,{64,64},{},-1,-1,{},{},RenderStyle::Textured,false);
        };
        const auto visible = draw();
        ASSERT_FALSE(visible.isNull());
        ASSERT_EQ(visible,draw());
        const auto stats = gpu.stats();
        std::cout << "boundary," << mib << "," << plus << "," << count << "," << gpu.staticBufferBytes()
                  << "," << stats.geometryBytes << "," << stats.modelBytes << "," << stats.heapUsage << std::endl;
        EXPECT_LE(gpu.staticBufferBytes(),64ll<<20);
        if (mib>128 || (mib==128 && plus)) EXPECT_EQ(gpu.staticBufferBytes(),0);
        camera.yaw = 180;
        EXPECT_NE(visible,draw());
        camera.yaw = 0;
        EXPECT_EQ(visible,draw());
    }
}

TEST(ViewPerformance, VulkanSelectionCoalescesAdjacentBrushesAndPreservesGaps) {
    if (QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    BrushKeys all;
    for (int i=0;i<12;++i) {
        const double y = i*4.-24;
        ASSERT_TRUE(draft.addBox({64,y,-8},{70,y+3,8},"A"));
        all.insert({0,i});
    }
    const auto scene = BrushScene::build(draft);
    EditorCamera camera;
    camera.eye = {};
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = true;
    WalkGpu gpu;
    for (auto style : {RenderStyle::Wireframe,RenderStyle::Shaded}) {
        auto draw = [&](const BrushKeys& keys) {
            return renderMapGpu(gpu,scene,camera,{256,128},{},-1,-1,keys,{},style,true);
        };
        const auto plain = draw({});
        ASSERT_FALSE(plain.isNull());
        const auto draws = gpu.stats().draws;
        const auto full = draw(all);
        EXPECT_NE(plain,full);
        EXPECT_EQ(gpu.stats().draws,draws);
        EXPECT_EQ(full,draw(all));
        EXPECT_EQ(gpu.stats().geometryBytes,0);
        auto partial = all;
        partial.remove({0,6});
        const auto gap = draw(partial);
        EXPECT_NE(gap,full);
        EXPECT_NE(gap,plain);
        EXPECT_LE(gpu.stats().draws,draws+2);
        EXPECT_EQ(full,draw(all));
        EXPECT_EQ(plain,draw({}));
    }
}

TEST(ViewPerformance, VulkanStreamedSelectionPreservesAnimatedAndTransparentBrushOrder) {
    if (QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({64,-22,-10},{72,-10,10},"+0PANEL"));
    ASSERT_TRUE(draft.addBox({64,-7,-10},{72,7,10},"CLIP"));
    ASSERT_TRUE(draft.addBox({64,10,-10},{72,22,10},"PANEL"));
    ASSERT_TRUE(draft.addBox({88,-32,-15},{96,32,15},"PANEL"));
    ASSERT_TRUE(draft.addBox({-128,-8,0},{-112,8,8},"PANEL"));
    auto scene = BrushScene::build(draft);
    scene.brushes[2].renderMode = 2;
    scene.brushes[2].renderAmount = 160;
    scene.brushes[2].renderEffect = 1;
    const auto behind = scene.brushes.last();
    BrushKeys visible{{0,0},{0,1},{0,2}}, dense = visible;
    for (int i=1;i<=2048;++i) {
        auto copy = behind;
        copy.entity = i;
        scene.brushes.append(copy);
        dense.insert({i,copy.index});
    }
    QHash<QString,QImage> textures;
    for (auto name : {"PANEL","+0PANEL","+1PANEL","CLIP"}) {
        QImage tile(16,16,QImage::Format_RGB32);
        tile.fill(name[0]=='+' ? (name[1]=='0' ? Qt::blue : Qt::green) : Qt::white);
        textures.insert(name,tile);
    }
    WalkGpu gpu;
    EditorCamera camera;
    camera.eye = {};
    camera.pitch = camera.yaw = 0;
    camera.transparentToolTextures = camera.entityOpacity = true;
    camera.cacheStaticBrushes = false;
    auto draw = [&](const BrushKeys& selection) {
        return renderMapGpu(gpu,scene,camera,{256,144},textures,-1,-1,selection,{},RenderStyle::Textured,true);
    };
    camera.animationFrame = 0;
    const auto first = draw(visible);
    ASSERT_FALSE(first.isNull());
    EXPECT_EQ(first,draw(dense));
    camera.animationFrame = 1;
    EXPECT_NE(first,draw(dense));
    camera.yaw = 7;
    const auto turned = draw(visible);
    EXPECT_EQ(turned,draw(dense));
    dense.remove({0,1});
    visible.remove({0,1});
    EXPECT_NE(turned,draw(dense));
    EXPECT_EQ(draw(visible),draw(dense));
    // A live G selection on a large map uses the parallel stream. A drop
    // uploads the same scene. Neither may bake a permanent selection tint.
    const auto expected = draw(visible);
    for (int i=0;i<2048;++i) {
        auto copy = behind;
        copy.entity = i+3000;
        scene.brushes.append(copy);
    }
    EXPECT_EQ(expected,draw(visible));
    camera.cacheStaticBrushes = camera.largeCache = true;
    EXPECT_EQ(expected,draw(visible));
    const auto clear = draw({});
    EXPECT_NE(expected,clear);
    EXPECT_EQ(expected,draw(visible));
}

TEST(ViewPerformance, Round11IndexedWireVulkan) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP();
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,-12,-12},{48,12,12},"A"));
    auto scene = BrushScene::build(draft);
    EditorCamera camera;
    camera.eye = {};
    camera.yaw = camera.pitch = 0;
    camera.cacheStaticBrushes = camera.largeCache = camera.spatialCulling = true;
    WalkGpu gpu;
    auto draw = [&](int selected=-1) {
        return renderMapGpu(gpu,scene,camera,{128,128},{},0,selected,{},{},RenderStyle::Wireframe,true);
    };
    camera.farClip = 0;
    const auto first = draw();
    ASSERT_FALSE(first.isNull());
    EXPECT_EQ(gpu.stats().lines,12);
    EXPECT_EQ(first.pixel(64,64),qRgb(28,34,41));
    EXPECT_EQ(first,draw());
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    const auto selected = draw(0);
    EXPECT_NE(first,selected);
    int edgePixels = 0;
    for (int y=0; y<first.height(); ++y)
        for (int x=0; x<first.width(); ++x) {
            const auto pixel = first.pixel(x,y);
            if (pixel == qRgb(28,34,41)) {
                EXPECT_EQ(selected.pixel(x,y),pixel);
                continue;
            }
            ++edgePixels;
            EXPECT_EQ(pixel,qRgb(164,197,212));
            EXPECT_EQ(selected.pixel(x,y),qRgb(255,69,69));
        }
    EXPECT_GT(edgePixels,0);
    EXPECT_EQ(gpu.lastReadbackBytes(),128*128*4);
    // Compare against the original multi-attachment pass. The high-level
    // wire renderer always clears its depth request, so resolve it explicitly.
    for (int brush : {0,-1}) {
        ASSERT_TRUE(gpu.begin({128,128},camera.focalRatio,camera.filter,camera.masked));
        ASSERT_EQ(gpu.prepareStaticBrushes(scene,camera,{},RenderStyle::Wireframe,0),WalkGpu::BrushPass::Reuse);
        gpu.stationaryHighlight({},0,brush);
        QImage reference;
        QList<float> depth(128*128,Qt::Uninitialized);
        ASSERT_TRUE(gpu.resolve(reference,depth));
        EXPECT_EQ(gpu.lastReadbackBytes(),128*128*8);
        EXPECT_EQ(reference,brush==0 ? selected : first);
    }
    EXPECT_EQ(first,draw());
    EXPECT_EQ(gpu.lastReadbackBytes(),128*128*4);
    camera.farClip = 20;
    EXPECT_NE(first,draw());
    camera.farClip = 0;
    EXPECT_EQ(first,draw());
}

TEST(ViewPerformance, LargeStaticCacheAndOrderMatchUnculledAcrossSwitches) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP();
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,-12,-12},{36,12,12},"A"));
    const auto original = BrushScene::build(draft).brushes.first();
    BrushScene scene;
    for (int i=0;i<8250;++i) {
        auto box = original;
        const QVector3D delta(0,float(i%100)*40,float(i/100)*40);
        box.low += delta;
        box.high += delta;
        box.index = i;
        for (auto& f : box.faces) {
            if (i%2) f.texture = "B";
            f.distance += QVector3D::dotProduct(delta,f.inward);
            for (auto& p : f.vertices) p += delta;
        }
        scene.brushes.append(box);
    }
    QHash<QString,QImage> textures;
    for (const auto& name : {"A","B"}) {
        QImage tile(8,8,QImage::Format_RGBA8888);
        tile.fill(*name == 'A' ? Qt::green : Qt::red);
        textures.insert(name,tile);
    }
    EditorCamera camera;
    camera.cacheStaticBrushes = camera.largeCache = true;
    camera.yaw = camera.pitch = 0;
    WalkGpu gpu;
    auto draw = [&](bool optimized) {
        camera.spatialCulling = camera.batchTextures = optimized;
        return renderMapGpu(gpu,scene,camera,{240,160},textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    auto expected = draw(false);
    ASSERT_FALSE(expected.isNull());
    EXPECT_GT(gpu.staticBufferBytes(),16*1024*1024);
    EXPECT_EQ(expected,draw(true));
    EXPECT_EQ(expected,draw(true));
    EXPECT_GT(gpu.stats().culled,0);
    const auto selected = renderMapGpu(gpu,scene,camera,{240,160},textures,0,0,{{0,0},{0,101}},{},
                                        RenderStyle::Textured,true);
    EXPECT_NE(selected,expected);
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    EXPECT_EQ(expected,draw(true));
    EXPECT_EQ(gpu.stats().geometryBytes,0);
    EXPECT_EQ(gpu.stats().textureUploads,0);
    for (int i=0;i<20;++i) {
        camera.eye = {0,40.f*i,80.f*i};
        camera.yaw = (i%4)*12.f;
        camera.farClip = i%2 ? 512 : 0;
        const auto reference = draw(false);
        EXPECT_EQ(reference,draw(true));
        EXPECT_EQ(reference,draw(true));
        EXPECT_EQ(gpu.stats().geometryBytes,0);
    }
}
TEST(ViewPerformance, ClosePointUsesGpuAndKeepsSelectionAndIds) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{23, {12,0,0}, "light"});
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    const QSize size(320,180);
    QImage ids(size,QImage::Format_ARGB32);
    camera.pointIds = &ids;
    WalkGpu gpu;
    auto render = [&](bool fast) {
        camera.largeCache = fast;
        return renderMapGpu(gpu,scene,camera,size,{},23,-1,{},{},RenderStyle::Textured,true);
    };
    const auto slow = render(false);
    ASSERT_FALSE(slow.isNull());
    const auto reference = ids.copy();
    const auto fast = render(true);
    ASSERT_EQ(fast.size(),size);
    EXPECT_GT(gpu.stats().modelDraws,0);
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*8);
    EXPECT_EQ(ids,reference);
    EXPECT_EQ(ids.pixel(160,90),24u);
    for (QPoint p : {QPoint(160,90),QPoint(10,90),QPoint(100,35)})
        EXPECT_EQ(fast.pixel(p),slow.pixel(p));
}
TEST(ViewPerformance, PointEntitiesKeepOriginalSpriteWithoutGeneratedFallbacks) {
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"),dir.filePath("real.spr")));
    const auto doc = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "env_sprite" "origin" "100 0 0" "model" "real.spr"}
        {"classname" "env_sprite" "origin" "100 0 0" "model" "missing.spr"}
        {"classname" "light" "origin" "100 0 0"}
        {"classname" "trigger_relay" "origin" "100 0 0"})");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),dir.filePath("original.map"));
    const auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft,scene.points);
    ASSERT_EQ(models.spriteCount(),1);
    const auto* real = models.sprite(draft.entityIdAt(1));
    ASSERT_TRUE(real);
    EXPECT_FALSE(real->editorIcon);
    EXPECT_TRUE(real->asset->source.endsWith("real.spr"));
    for (int i : {2,3,4}) EXPECT_FALSE(models.sprite(draft.entityIdAt(i)));
}

TEST(ViewPerformance, VulkanSpriteMatchesCpuAtHolesAndAcrossAnimation) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    QTemporaryDir root;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"), root.filePath("signal.spr")));
    auto doc = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "env_sprite" "origin" "100 0 0" "model" "signal.spr" "framerate" "5"})");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(), root.filePath("sprite.map"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft,scene.points);
    ASSERT_TRUE(models.sprite(draft.entityIdAt(1)));
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.models = &models;
    camera.largeCache = camera.entityOpacity = camera.transparentToolTextures = true;
    WalkGpu gpu;
    const QSize size(320,240);
    size_t uploaded = 0;
    for (int mode : {0,5}) {
        scene.points.first().renderMode = mode;
        scene.points.first().renderAmount = 128;
        for (double t : {0.,.3,0.}) {
            camera.spriteSeconds = t;
            auto cpu = renderMap(scene,camera,size,{},-1,-1);
            auto frame = renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Shaded,false);
            EXPECT_EQ(frame,cpu);
            EXPECT_EQ(gpu.lastReadbackBytes(), size.width()*size.height()*4);
            if (mode == 0 && t == .3) uploaded = gpu.textureStats().uploads;
            if (uploaded) EXPECT_EQ(gpu.textureStats().uploads,uploaded);
            const auto id = scene.points.first().entity;
            const auto selected = renderMapGpu(gpu,scene,camera,size,{},id,-1,{},{},RenderStyle::Shaded,true);
            EXPECT_NE(selected,cpu);
            EXPECT_EQ(selected,renderMap(scene,camera,size,{},id,-1));
            EXPECT_EQ(gpu.lastReadbackBytes(), selected.sizeInBytes());
            EXPECT_EQ(gpu.stats().overlayDraws,1);
        }
    }
}
TEST(ViewPerformance, VulkanBatchedSpriteIdsPreserveAllBytesAndHoles) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    auto asset = std::make_shared<spr::Sprite>();
    asset->format = 3;
    for (int i=0; i<256; ++i) asset->palette.append(qRgb(i,80,170));
    asset->frames.append({{}, {2,1},0,0,-1,0});
    asset->frames.append({{}, {2,1},2,1,-1,0});
    asset->bytes = QByteArray::fromHex("010102ff");
    MapSprite sprite;
    sprite.asset = asset;
    WalkGpu gpu(BrushApi::Vulkan);
    ASSERT_TRUE(gpu.begin({64,64},.5f,false,true));
    ASSERT_TRUE(gpu.spriteOverlay(sprite,0,{0,0,64,64},10,255,false,true,false,0x01234567));
    ASSERT_TRUE(gpu.spriteOverlay(sprite,1,{0,0,64,64},5,255,false,true,true,0x0789abcd));
    QImage image(64,64,QImage::Format_RGB32), ids(64,64,QImage::Format_ARGB32);
    QList<float> depth;
    ASSERT_TRUE(gpu.resolve(image,depth,&ids));
    EXPECT_EQ(ids.pixel(16,32),0x0789abcdu);
    EXPECT_EQ(ids.pixel(48,32),0x01234567u);
}

TEST(ViewPerformance, VulkanSpriteStreamKeepsIdsAcrossMarkerPrefixAndThreshold) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    auto asset = std::make_shared<spr::Sprite>();
    asset->format = 3;
    asset->palette.fill(qRgb(40,80,170),256);
    asset->frames.append({{}, {1,1},0,0,-1,0});
    asset->bytes = QByteArray(1,char(0));
    MapSprite sprite;
    sprite.asset = asset;
    WalkGpu gpu;
    const QSize size(256,128);
    for (int count : {2047,2048,2047,2048}) {
        ASSERT_TRUE(gpu.begin(size,.5f,false,true));
        ASSERT_TRUE(gpu.isVulkan());
        gpu.marker(ScenePoint{7,{0,0,100},"light"},EditorCamera{},QMatrix4x4{},false);
        for (int i=0; i<count; ++i)
            ASSERT_TRUE(gpu.spriteOverlay(sprite,0,{4.*(i%64),4.*(i/64),4,4},10,255,false,true,false,0x12340000u+i));
        QImage image(size,QImage::Format_RGB32), ids(size,QImage::Format_ARGB32);
        QList<float> depth;
        ASSERT_TRUE(gpu.resolve(image,depth,&ids));
        for (int i=0; i<2048; ++i)
            ASSERT_EQ(ids.pixel(4*(i%64)+1,4*(i/64)+1),i<count ? 0x12340000u+i : 0u) << i;
        if (count==2048) gpu.discardDocument();
    }
}

TEST(ViewPerformance, VulkanSpriteAtlasPreservesEdgesAndBlendOrder) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    auto asset = std::make_shared<spr::Sprite>();
    asset->format = 3;
    for (int i=0; i<256; ++i) asset->palette.append(qRgb(i,80,170));
    for (int i=0; i<32; ++i) {
        const QSize size(128-i,96+i);
        asset->frames.append({{},size,asset->bytes.size(),i,-1,0});
        asset->bytes.append(size.width()*size.height(),char(i+50));
        asset->bytes.back() = char(-1);
    }
    MapSprite sprite;
    sprite.asset = asset;
    WalkGpu gpu, reference;
    QImage actualIds, expectedIds;
    auto render = [&](WalkGpu& target,bool batch,QImage& ids) {
        QImage image(128,96,QImage::Format_RGB32);
        ids = QImage(image.size(),QImage::Format_ARGB32);
        QList<float> depth;
        target.profile(true,true);
        EXPECT_TRUE(target.begin(image.size(),.5f,true,true));
        for (int i=0; i<32; ++i)
            EXPECT_TRUE(target.spriteOverlay(sprite,i,{i*4.-.3,i*.6,12.2,26.5},100-i,160,i%3==1,
                                             batch,i%4==0,0x12340000u+i,batch));
        EXPECT_TRUE(target.resolve(image,depth,&ids));
        return image;
    };
    for (int pass=0; pass<2; ++pass) {
        EXPECT_EQ(render(gpu,true,actualIds),render(reference,false,expectedIds));
        EXPECT_EQ(actualIds,expectedIds);
        EXPECT_LE(gpu.textureStats().live,2u);
        if (pass) EXPECT_EQ(gpu.stats().textureUploads,0);
    }
    asset.reset();
    sprite.asset.reset();
    ASSERT_TRUE(gpu.begin({128,96},.5f,true,true));
    EXPECT_LE(gpu.textureStats().live,1u);
    EXPECT_EQ(gpu.stats().textureCache,0);
}

TEST(ViewPerformance, VulkanSpriteAtlasReusesCellsAcrossFullPages) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    auto asset = std::make_shared<spr::Sprite>();
    for (int i=0; i<256; ++i) asset->palette.append(qRgb(i,15,30));
    for (int i=0; i<2049; ++i) {
        asset->frames.append({{}, {64,64},asset->bytes.size(),i,-1,0});
        asset->bytes.append(4096,char(1+i%100));
    }
    MapSprite sprite;
    sprite.asset = asset;
    WalkGpu gpu;
    gpu.profile(true,true);
    gpu.setDisplayBlending(true);
    QImage image(32,32,QImage::Format_RGB32);
    QList<float> depth;
    for (int page=0; page<8; ++page) {
        ASSERT_TRUE(gpu.begin(image.size(),.5f,false,true));
        for (int i=0; i<256; ++i)
            ASSERT_TRUE(gpu.spriteOverlay(sprite,page*256+i,{2.*(i%16),2.*(i/16),2,2},10,255,false,true,false,0,true));
        ASSERT_TRUE(gpu.resolve(image,depth));
        for (int i=0; i<256; ++i)
            EXPECT_EQ(image.pixel(2*(i%16),2*(i/16)),qRgb(1+(page*256+i)%100,15,30));
    }
    const auto pages = gpu.textureStats().live;
    ASSERT_TRUE(gpu.begin(image.size(),.5f,false,true));
    ASSERT_TRUE(gpu.spriteOverlay(sprite,2047,{0,0,16,16},10,255,false,true,false,0,true));
    ASSERT_TRUE(gpu.spriteOverlay(sprite,2048,{16,0,16,16},10,255,false,true,false,0,true));
    ASSERT_TRUE(gpu.resolve(image,depth));
    EXPECT_EQ(image.pixel(8,8),qRgb(48,15,30));
    EXPECT_EQ(image.pixel(24,8),qRgb(49,15,30));
    EXPECT_EQ(gpu.textureStats().live,pages);
    EXPECT_EQ(gpu.stats().textureUploads,1);
    gpu.discardDocument();
    EXPECT_LE(gpu.textureStats().live,1u);
}

TEST(ViewPerformance, VulkanMovingAtlasPagesMatchStandaloneFramesInBothOrders) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    auto asset = std::make_shared<spr::Sprite>();
    asset->format = 3;
    for (int i=0; i<256; ++i) asset->palette.append(qRgb(i,20,90));
    for (int i=0; i<519; ++i) {
        const int width = i==518 ? 3 : 64;
        asset->frames.append({{}, {width,64},asset->bytes.size(),i,-1,0});
        asset->bytes.append(64*width,char(1+i%240));
    }
    MapSprite sprite;
    sprite.asset = asset;
    WalkGpu gpu, reference;
    QImage ids, expectedIds;
    auto draw = [&](WalkGpu& renderer,bool batch,bool reverse,bool picking,QImage& target) {
        renderer.profile(true,true);
        renderer.setDisplayBlending(true);
        QImage image(64,64,QImage::Format_RGB32);
        target = QImage(image.size(),QImage::Format_ARGB32);
        QList<float> depth;
        EXPECT_TRUE(renderer.begin(image.size(),.5f,false,true));
        for (int i=0; i<519; ++i) {
            const int frame = reverse ? 518-i : i;
            EXPECT_TRUE(renderer.spriteOverlay(sprite,frame,{2.*(i%32),2.*(i/32),3,3},50-i*.01f,
                165,i%7==0,batch,i%9==0,0x10203000u+frame,batch));
        }
        EXPECT_TRUE(renderer.resolve(image,depth,picking ? &target : nullptr));
        return image;
    };
    for (bool picking : {false,true}) for (bool reverse : {false,true}) {
        EXPECT_EQ(draw(gpu,true,reverse,picking,ids),draw(reference,false,reverse,picking,expectedIds));
        if (picking) EXPECT_EQ(ids,expectedIds);
        if (reverse) EXPECT_EQ(gpu.stats().textureUploads,0);
    }
}

TEST(ViewPerformance, VulkanSpriteCacheCyclesBeyondDecodedBudget) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    auto asset = std::make_shared<spr::Sprite>();
    for (int i=0; i<256; ++i) asset->palette.append(qRgb(i,80,170));
    for (int i=0; i<20; ++i) {
        asset->frames.append({{}, {1024,1024},asset->bytes.size(),i,-1,0});
        asset->bytes.append(1024*1024,char(i+1));
    }
    MapSprite sprite;
    sprite.asset = asset;
    WalkGpu gpu;
    gpu.setDisplayBlending(true);
    for (int i=0; i<43; ++i) {
        SCOPED_TRACE(i);
        ASSERT_TRUE(gpu.begin({64,64},.5f,false,true));
        const int frame = i%20;
        ASSERT_TRUE(gpu.spriteOverlay(sprite,frame,{0,0,64,64},10,255,false,true,false));
        ASSERT_TRUE(gpu.spriteOverlay(sprite,0,{0,0,8,8},5,255,false,true,false));
        QImage image(64,64,QImage::Format_RGB32);
        QList<float> depth;
        ASSERT_TRUE(gpu.resolve(image,depth));
        EXPECT_EQ(image.pixel(32,32),qRgb(frame+1,80,170));
        EXPECT_EQ(image.pixel(4,4),qRgb(1,80,170));
        EXPECT_EQ(gpu.stats().modelBytes,2*sizeof(BrushGpuVertex));
        EXPECT_LE(gpu.textureStats().live,17u);
    }
    gpu.discardDocument();
    EXPECT_LE(gpu.textureStats().live,1u);
}

TEST(ViewPerformance, VulkanSpriteCachePinsQueuedFramesAndDropsExpiredOwners) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    WalkGpu gpu;
    gpu.setDisplayBlending(true);
    auto asset = std::make_shared<spr::Sprite>();
    for (int i=0; i<256; ++i) asset->palette.append(qRgb(i,15,30));
    for (int i=0; i<5; ++i) {
        asset->frames.append({{}, {2048,2048},asset->bytes.size(),i,-1,0});
        asset->bytes.append(2048*2048,char(80+i));
    }
    QImage image(80,16,QImage::Format_RGB32);
    QList<float> depth;
    for (int frame=0; frame<2; ++frame) {
        ASSERT_TRUE(gpu.begin(image.size(),.5f,false,true));
        for (int i=0; i<5; ++i) {
            // Four RGBA textures fill the normal 64 MiB sprite allowance.
            // Frame five can replace a previous submission but never a queued quad.
            EXPECT_EQ(gpu.spriteOverlay(MapSprite{asset},(i+frame)%5,{16.*i,0,16,16},10,255,false,true,false),i<4);
        }
        ASSERT_TRUE(gpu.resolve(image,depth));
        EXPECT_EQ(gpu.textureStats().pending,0u);
        EXPECT_EQ(gpu.textureStats().live,5u);
        for (int i=0; i<4; ++i)
            EXPECT_EQ(image.pixel(16*i+8,8),qRgb(80+i+frame,15,30));
    }
    asset.reset();
    ASSERT_TRUE(gpu.begin(image.size(),.5f,false,true));
    ASSERT_TRUE(gpu.resolve(image,depth));
    EXPECT_EQ(gpu.textureStats().live,1u);
    EXPECT_EQ(gpu.stats().textureCache,0);
}

TEST(ViewPerformance, SpriteTimelinesShareOnlyMatchingRatesAndRefreshSparseIds) {
    QTemporaryDir root;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"),
                           root.filePath("signal.spr")));
    MapModels models;
    QList<ScenePoint> points;
    for (const int id : {0,1,2,1000000000}) points.append(ScenePoint{id,{128,0,0},"env_sprite"});
    auto refresh = [&] {
        models.refreshBsp(root.filePath("synthetic.bsp"),points,{},[](int id,const char* key) -> QString {
            if (!std::strcmp(key,"model")) return "signal.spr";
            if (!std::strcmp(key,"framerate")) return id == 2 ? "5" : "10";
            return {};
        });
    };
    refresh();
    for (const auto& p : points) ASSERT_TRUE(models.sprite(p.entity));
    ASSERT_FALSE(models.sprite(0)->frameEnds.isEmpty());
    EXPECT_TRUE(models.sprite(0)->frameEnds.isSharedWith(models.sprite(1000000000)->frameEnds));
    EXPECT_NE(models.sprite(1)->frameAt(.15),models.sprite(2)->frameAt(.15));
    points.removeFirst();
    points.removeLast();
    refresh();
    EXPECT_FALSE(models.sprite(0));
    EXPECT_FALSE(models.sprite(1000000000));
    ASSERT_TRUE(models.sprite(2));
    EXPECT_EQ(models.sprite(2)->frameAt(.15),0);
}

TEST(ViewPerformance, VulkanParallelSpriteLayersPreserveEqualDepthSelectionAndClipping) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    for (int j=0;j<2048;++j) {
        const float x = 128 + 32*(j/512);
        const float y = j%4==0 ? 0 : (j%4==1 ? x*.72f : (j%4==2 ? -x*.72f : 3*x));
        scene.points.append(ScenePoint{j+1,{x,y,0},"env_sprite",j%5 ? 2 : 5,j%7 ? 130 : 0});
    }
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/synthetic.bsp"),
        scene.points,{},[](int id,const char* k) -> QString {
            if (!std::strcmp(k,"model")) return "beacon.spr";
            if (!std::strcmp(k,"framerate")) return id%3 ? "7" : "11";
            return {};
        });
    ASSERT_EQ(models.spriteCount(),2048);
    EditorCamera camera;
    camera.models = &models;
    camera.largeCache = camera.entityOpacity = true;
    camera.pitch = camera.yaw = 0;
    camera.spriteSeconds = .14;
    WalkGpu gpu;
    gpu.setDisplayBlending(true);
    auto draw = [&](bool batch) {
        camera.batchTextures = batch;
        return renderMapGpu(gpu,scene,camera,{128,96},{},509,-1,{},{},RenderStyle::Textured,true);
    };
    for (const float yaw : {0.f,12.f}) {
        camera.yaw = yaw;
        const auto serial = draw(false);
        ASSERT_FALSE(serial.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        EXPECT_EQ(draw(true),serial);
        EXPECT_EQ(gpu.stats().readbackBytes,128*96*4);
    }
}

TEST(ViewPerformance, VulkanShuffledSpriteDepthsMatchSerialBlendingAndPixelPicks) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    for (int j=0; j<8192; ++j) {
        // Repeated depths, alternating blend modes and differently timed copies of one SPR.
        const float x = 128.f + (j*73%257)*.753f;
        scene.points.append(ScenePoint{j+1,{x,(j%41-20)*4.f,(j%31-15)*4.f},
                                       "env_sprite",j%3 ? 2 : 5,80+j%150});
    }
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/synthetic.bsp"),
        scene.points,{},[](int id,const char* key) -> QString {
            if (!std::strcmp(key,"model")) return "beacon.spr";
            if (!std::strcmp(key,"framerate")) return id%2 ? "5" : "10";
            if (!std::strcmp(key,"scale")) return id%3 ? "0.22" : "0.35";
            return {};
        });
    ASSERT_EQ(models.spriteTimelines(),2);
    EditorCamera camera;
    camera.models = &models;
    camera.largeCache = camera.entityOpacity = true;
    camera.pitch = camera.yaw = 0;
    const QSize size(160,120);
    WalkGpu gpu;
    gpu.setDisplayBlending(true);
    auto draw = [&](bool batch) {
        camera.batchTextures = batch;
        return renderMapGpu(gpu,scene,camera,size,{},509,-1,{},{},RenderStyle::Textured,true);
    };
    for (double seconds : {.15,.25}) {
        camera.spriteSeconds = seconds;
        const auto serial = draw(false);
        ASSERT_TRUE(gpu.isVulkan());
        ASSERT_EQ(serial.size(),size);
        EXPECT_EQ(draw(true),serial);
        QImage ids;
        auto reference = camera;
        reference.pointIds = &ids;
        renderMap(scene,reference,size,{},-1,-1,0,{},{},RenderStyle::Textured,false);
        ASSERT_EQ(ids.size(),size);
        int hits = 0;
        for (const QPoint pixel : {QPoint(80,60),QPoint(64,54),QPoint(94,72),QPoint(0,0)}) {
            const int expected = int(ids.pixel(pixel))-1;
            hits += expected>=0;
            EXPECT_EQ(pickMapPoint(scene,camera,size,pixel,{},0,RenderStyle::Textured),expected);
        }
        EXPECT_GT(hits,0);
        camera.yaw = 9;
    }
}

TEST(ViewPerformance, DensePointSampleKeepsModelHitsAndDistantMarkers) {
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),dir.filePath("fan.mdl")));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"),dir.filePath("signal.spr")));
    BrushScene scene;
    for (int i=0;i<8193;++i)
        scene.points.append(ScenePoint{i+1,{-100,0,0},"env_sprite"});
    scene.points.last() = ScenePoint{8193,{160,0,-36},"cycler"};
    MapModels models;
    models.refreshBsp(dir.filePath("synthetic.bsp"),scene.points,{},[](int id,const char* key) -> QString {
        if (std::strcmp(key,"model")) return {};
        return id==8193 ? "fan.mdl" : "signal.spr";
    });
    ASSERT_EQ(models.spriteCount(),8192);
    ASSERT_TRUE(models.get(8193));
    EditorCamera camera{{},0,0};
    camera.models = &models;
    camera.largeCache = camera.transparentToolTextures = true;
    camera.modelSeconds = .25;
    const QSize size(320,240);
    for (int distance : {0,64}) {
        camera.modelDistance = distance;
        auto serial = camera;
        serial.spatialCulling = false;
        int hits = 0;
        for (int y=76;y<=180;y+=4) {
            const QPoint at(160,y);
            const int expected = pickMapPoint(scene,serial,size,at,{},0,RenderStyle::Textured);
            hits += expected==8193;
            EXPECT_EQ(pickMapPoint(scene,camera,size,at,{},0,RenderStyle::Textured),expected);
            const auto a = pickMapSurface(scene,serial,size,at,{},0,RenderStyle::Textured);
            const auto b = pickMapSurface(scene,camera,size,at,{},0,RenderStyle::Textured);
            ASSERT_EQ(bool(a),bool(b));
            if (a) EXPECT_EQ(a->position,b->position);
        }
        EXPECT_GT(hits,0);
    }
}

TEST(ViewPerformance, WirePickRejectsDistantFansBeforeTestingTriangles) {
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        {ScenePoint{1,{240,40,28},"cycler"}},{},[](int,const char* k) -> QString {
            return std::strcmp(k,"model") ? "" : "workshop_fan.mdl";
        });
    ASSERT_TRUE(models.get(1));
    auto fan = *models.get(1);
    const QVector3D eye(-16,0,64), ray(1,40.f/256,0);
    constexpr float tolerance = .0012f;
    ModelPickRay pick(eye,ray,0,tolerance);
    int candidates = 0;
    float nearest = 32768;
    for (int i=0; i<256; ++i) {
        fan.transform.setToIdentity();
        fan.transform.translate(240,40+80*((i+1)%256),28);
        if (!pick.intersects(fan,nearest)) continue;
        ++candidates;
        nearest = fan.hitDistance(eye,ray,nearest,0,tolerance);
    }
    EXPECT_LT(nearest,32768);
    EXPECT_EQ(candidates,1);
}

TEST(ViewPerformance, WirePickKeepsGrazingEdgesAndMatchesAnimatedTriangles) {
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        {ScenePoint{1,{1000,0,-36},"cycler"}},{},[](int,const char* k) -> QString {
            return std::strcmp(k,"model") ? "" : "workshop_fan.mdl";
        });
    ASSERT_TRUE(models.get(1));
    auto fan = *models.get(1);
    // A parallel ray one unit outside the wheel still touches its rendered line.
    const QVector3D eye(0,27,0), forward(1,0,0);
    constexpr float tolerance = .0015f;
    ASSERT_EQ(fan.hitDistance(eye,forward,2000,0),2000);
    ASSERT_LT(fan.hitDistance(eye,forward,2000,0,tolerance),2000);
    ModelPickRay edge(eye,forward,0,tolerance);
    EXPECT_TRUE(edge.intersects(fan,2000));
    EXPECT_FALSE(edge.intersects(fan,500));
    for (double time : {0.,.125,.37}) {
        for (int y=-12; y<=12; ++y) {
            const QVector3D ray(1,y*.015f,.03f);
            ModelPickRay pick({},ray,time,tolerance);
            for (int i=0; i<6; ++i) {
                fan.transform.setToIdentity();
                fan.transform.translate(260+110*i,20*i-50,-20);
                fan.transform.rotate(43*i,0,0,1);
                fan.transform.rotate(-9*i,0,1,0);
                fan.transform.scale(.5f+.18f*i);
                const float limit = y%2 ? 400.f : 32768.f;
                const auto reference = fan.hitDistance({},ray,limit,time,tolerance);
                const auto actual = pick.intersects(fan,limit) ? fan.hitDistance({},ray,limit,time,tolerance) : limit;
                EXPECT_EQ(actual,reference) << time << " " << i << " " << y;
            }
        }
    }
}

TEST(ViewPerformance, WireBoxKeepsDistinctCornersAfterAnEdit) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({96,-24,-24},{120,24,24},"BOX"));
    auto scene = BrushScene::build(draft);
    auto& box = scene.brushes.first();
    // Two new positions share a lookup slot with an existing corner. The
    // first eight vertices and the overflow edges must both deduplicate.
    auto face = box.faces.first();
    face.vertices = {{96,-24,-24},{96,0,0},{96,8,-12}};
    box.faces.append(face);
    std::reverse(face.vertices.begin(),face.vertices.end());
    box.faces.append(face);
    box.axisAlignedBox = true;
    EditorCamera camera{{},0,0};
    camera.profile = camera.largeCache = true;
    WalkGpu gpu;
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{320,160},{},-1,-1,{},{},RenderStyle::Wireframe,true);
    };
    const auto result = draw();
    ASSERT_FALSE(result.isNull());
    EXPECT_EQ(gpu.stats().lines,15);
    EXPECT_EQ(gpu.stats().geometryBytes,10*sizeof(BrushGpuVertex)+30*sizeof(quint32));
    // Repeated faces force the independent large-brush hash table.
    const auto faces = scene.brushes.first().faces;
    scene.brushes.first().faces.append(faces);
    EXPECT_EQ(result,draw());
    EXPECT_EQ(gpu.stats().lines,15);
}

TEST(ViewPerformance, WireBlinkSkipsOnlyInvisibleRangesWithoutUploadingTheWorld) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    for (int i=-2;i<=2;++i)
        ASSERT_TRUE(draft.addBox({96,float(i*18-6),-8},{108,float(i*18+6),8},"BOX"));
    auto scene = BrushScene::build(draft);
    for (int i : {0,2,3,4}) {
        auto& box = scene.brushes[i];
        box.renderMode = 2;
        box.renderEffect = 9;
    }
    EditorCamera camera{{},0,0};
    camera.profile = camera.entityOpacity = camera.largeCache = true;
    camera.targetLinks = {{{140,70,0},{140,-70,0}}};
    WalkGpu gpu, reference;
    const BrushKeys selection{{0,0},{0,1},{0,2},{0,4}};
    auto draw = [&](WalkGpu& device,const BrushScene& input) {
        return renderMapGpu(device,input,camera,{320,160},{},-1,-1,selection,{},RenderStyle::Wireframe,true);
    };
    for (int time : {10,0,10,16,10,0}) {
        camera.animationFrame = time;
        const auto result = draw(gpu,scene);
        ASSERT_FALSE(result.isNull());
        auto visible = scene;
        for (auto& box : visible.brushes) {
            if (box.renderEffect && time==10) box.renderAmount = 0;
            box.renderEffect = 0;
        }
        EXPECT_EQ(result,draw(reference,visible));
        EXPECT_EQ(gpu.stats().lines,time==10 ? 12 : 60);
        if (time==0 || time==16) EXPECT_EQ(gpu.stats().geometryBytes,0);
    }
    gpu.discardDocument();
    ASSERT_FALSE(draw(gpu,scene).isNull());
    EXPECT_GT(gpu.stats().geometryBytes,0);
}

TEST(ViewPerformance, VulkanWireAnimatedCrowdWithLinksAndSelection) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    const int count = qEnvironmentVariableIntValue("GAMS_WIRE_CROWD");
    const bool measure = count==4363 || count==17452;
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({0,0,0},{12,12,12},"BOX"));
    const auto original = BrushScene::build(draft).brushes.first();
    BrushScene scene;
    BrushKeys selection;
    for (int i=0;i<(measure ? count : 8);++i) {
        auto box = original;
        const QVector3D delta(144+float(i%66)*16,float((i/66)%66-33)*16,float(i/4356)*48-96);
        box.low += delta;
        box.high += delta;
        box.index = i;
        for (auto& face : box.faces) {
            face.distance += QVector3D::dotProduct(delta,face.inward);
            for (auto& p : face.vertices) p += delta;
        }
        if (!i) {
            box.renderMode = 2;
            box.renderAmount = 180;
            box.renderEffect = 1; // Pulses without ever becoming invisible.
        }
        scene.brushes.append(box);
        selection.insert({0,i});
    }
    QTemporaryDir dir;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"),dir.filePath("signal.spr")));
    const int poses = measure ? 60 : 2;
    for (int i=0;i<poses;++i)
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                                dir.filePath(QString("fan%1.mdl").arg(i))));
    scene.points.append({1,{135,56,20},"light"});
    scene.points.append({2,{110,-36,8},"env_sprite"});
    for (int i=0;i<(measure ? 70 : 4);++i)
        scene.points.append({3+i,{240+float(i/10)*60,float(i%10-5)*58,-32},"cycler"});
    if (measure) while (scene.points.size()<175)
        scene.points.append({int(scene.points.size()+1),{480,float(scene.points.size()-120)*5,88},"light"});
    MapModels models;
    models.refreshBsp(dir.filePath("synthetic.bsp"),scene.points,{},[&](int id,const char* k) -> QString {
        if (std::strcmp(k,"model") || id==1 || id>72) return {};
        return id==2 ? "signal.spr" : QString("fan%1.mdl").arg((id-3)%poses);
    });
    ASSERT_TRUE(models.sprite(2) && models.get(3) && models.get(4));
    EditorCamera camera{{},0,0};
    camera.modelDistance = 0;
    camera.models = &models;
    camera.profile = camera.largeCache = camera.entityOpacity = true;
    WalkGpu gpu, reference;
    auto draw = [&](WalkGpu& target,bool batch) {
        camera.batchTextures = batch;
        return renderMapGpu(target,scene,camera,{671,368},{},4,-1,selection,{},RenderStyle::Wireframe,true);
    };
    for (int phase=0;phase<2;++phase) {
        if (phase) camera.targetLinks = {{{700,300,26},{700,-320,-62}},{{600,-90,60},{500,100,-32},TargetLine::Outgoing}};
        qint64 firstBytes = 0;
        for (int i=-3;i<(measure ? 32 : 5);++i) {
            camera.yaw = float((i+3)%11-5);
            camera.modelSeconds = .04*(i+4);
            camera.animationFrame = (i+4)/2;
            QElapsedTimer timer;
            timer.start();
            const auto result = draw(gpu,true);
            const auto ns = timer.nsecsElapsed();
            ASSERT_FALSE(result.isNull());
            ASSERT_TRUE(gpu.isVulkan());
            const auto s = gpu.stats();
            if (i==-3) firstBytes=s.modelBytes;
            if (!measure) {
                EXPECT_EQ(result,draw(reference,false));
                if (i>=0) {
                    EXPECT_EQ(s.geometryBytes,0);
                    if (!phase) EXPECT_LT(s.modelBytes,firstBytes);
                }
            } else if (i>=0) {
                const auto hash = QCryptographicHash::hash(
                    QByteArrayView(reinterpret_cast<const char*>(result.constBits()),result.sizeInBytes()),
                    QCryptographicHash::Sha256).toHex();
                qInfo("crowd %d %d %lld %lld %lld %d %d %s",phase,i,ns,s.geometryBytes,s.modelBytes,
                      s.lines,s.visibleModels,hash.constData());
            }
        }
    }
}

TEST(ViewPerformance, VulkanWireReusesStoppedPoseAcrossTurnsAndStyleChanges) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{1,{140,0,-32},"cycler"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int,const char* k) -> QString {
            return std::strcmp(k,"model") ? "" : "workshop_fan.mdl";
        });
    ASSERT_TRUE(models.get(1));
    EditorCamera camera;
    camera.pitch = camera.yaw = 0;
    camera.models = &models;
    camera.profile = camera.largeCache = true;
    WalkGpu gpu;
    auto draw = [&](WalkGpu& target,RenderStyle style) {
        return renderMapGpu(target,scene,camera,{480,320},{},-1,-1,{},{},style,true);
    };
    for (auto style : {RenderStyle::Wireframe, RenderStyle::Textured, RenderStyle::Wireframe}) {
        for (double time : {0.,0.,.25,0.}) {
            camera.modelSeconds = time;
            camera.yaw += 1;
            WalkGpu reference;
            const auto frame = draw(gpu,style);
            ASSERT_FALSE(frame.isNull());
            ASSERT_TRUE(gpu.isVulkan());
            EXPECT_EQ(frame,draw(reference,style));
            if (style==RenderStyle::Wireframe && !time && camera.yaw>1)
                EXPECT_EQ(gpu.stats().modelBytes,0);
        }
    }
}

TEST(ViewPerformance, VulkanShadedTurnKeepsResidentPoseWhenMarkerEntersView) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{1,{140,0,-32},"cycler"});
    scene.points.append(ScenePoint{2,{120,160,0},"light"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int id,const char* k) -> QString {
            return id==1 && !std::strcmp(k,"model") ? "workshop_fan.mdl" : "";
        });
    ASSERT_TRUE(models.get(1));
    EditorCamera camera{{0,0,0},0,0};
    camera.models = &models;
    camera.profile = camera.largeCache = true;
    WalkGpu gpu, reference;
    auto draw = [&](WalkGpu& target) {
        return renderMapGpu(target,scene,camera,{480,320},{},-1,-1,{},{},RenderStyle::Shaded,true);
    };
    ASSERT_FALSE(draw(gpu).isNull());
    ASSERT_TRUE(gpu.isVulkan());
    const auto initial = gpu.stats().modelBytes;
    ASSERT_GT(initial,0);
    camera.yaw = 32;
    const auto frame = draw(gpu);
    ASSERT_FALSE(frame.isNull());
    EXPECT_EQ(frame,draw(reference));
    EXPECT_GT(gpu.stats().modelBytes,0);
    EXPECT_LT(gpu.stats().modelBytes,initial);
}

TEST(ViewPerformance, VulkanAnimatedInstancesShareCornersAndKeepIds) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    for (int i=0; i<6; ++i)
        scene.points.append(ScenePoint{i+1,{180,float(i*40-100),-32},"cycler"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int id,const char* k) -> QString {
            if (!std::strcmp(k,"model")) return "workshop_fan.mdl";
            if (!std::strcmp(k,"skin")) return QString::number(id>3);
            return {};
        });
    ASSERT_TRUE(models.get(1));
    EditorCamera camera{{},0,0};
    camera.models = &models;
    camera.largeCache = camera.profile = true;
    QImage ids, expected;
    WalkGpu gpu, reference;
    auto draw = [&](WalkGpu& renderer, bool batch) {
        camera.batchTextures = batch;
        camera.pointIds = batch ? &ids : &expected;
        return renderMapGpu(renderer,scene,camera,{640,360},{},5,-1,{},{},RenderStyle::Textured,true);
    };
    for (double t : {.125,.25,.25,.625,.125}) {
        camera.modelSeconds = t;
        const auto image = draw(gpu,true);
        ASSERT_TRUE(gpu.isVulkan());
        ASSERT_FALSE(image.isNull());
        EXPECT_EQ(image,draw(reference,false));
        EXPECT_EQ(ids,expected);
        EXPECT_EQ(gpu.stats().triangles,reference.stats().triangles);
        EXPECT_EQ(gpu.stats().visibleModels,6);
        EXPECT_LT(gpu.stats().modelBytes,reference.stats().modelBytes);
        camera.yaw += 1;
    }
    gpu.discardDocument();
    EXPECT_EQ(draw(gpu,true),draw(reference,false));
    EXPECT_EQ(ids,expected);
}

TEST(ViewPerformance, VulkanAnimatedModelLookupSurvivesSparseRefresh) {
    MapModels models;
    QList<ScenePoint> points;
    for (int id : {0,1000000000,-7,2})
        points.append(ScenePoint{id,{200,0,0},"cycler"});
    auto refresh = [&] {
        models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
            points,{},[](int id,const char* key) -> QString {
                if (!std::strcmp(key,"model")) return "workshop_fan.mdl";
                if (!std::strcmp(key,"skin")) return QString::number(id==2);
                return {};
            });
    };
    refresh();
    for (const auto& point : std::as_const(points)) ASSERT_TRUE(models.get(point.entity));
    points.remove(0,3);
    refresh();
    for (int id : {0,1000000000,-7}) EXPECT_FALSE(models.get(id));
    ASSERT_TRUE(models.get(2));
    EXPECT_EQ(models.get(2)->skin,1);
}

TEST(ViewPerformance, VulkanLargeStreamFrames) {
    const int mode=qEnvironmentVariableIntValue("GAMS_STREAM_QA");
    if (!mode || QGuiApplication::platformName()!="windows") GTEST_SKIP();
    auto doc=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({-128,-12,-8},{-112,12,8},"A"));
    ASSERT_TRUE(draft.addBox({80,-64,-48},{84,64,48},"WALL"));
    ASSERT_TRUE(draft.addBox({256,-3,-3},{261,3,3},"A"));
    const auto boxes=BrushScene::build(draft).brushes;
    ASSERT_EQ(boxes.size(),3);
    if (mode==15 && sizeof(void*)<8) GTEST_SKIP();
    const int count=(mode==14 || mode==15) ? 1000000 : 320000;
    BrushScene scene;
    scene.brushes=QList<SceneBrush>(count,boxes.first());
    for (int i=0;i<count;++i) scene.brushes[i].index=i;
    auto place=[&](int i,int box,QVector3D delta) {
        auto& b=scene.brushes[i];
        b=boxes.at(box);
        b.index=i;
        b.low+=delta;
        b.high+=delta;
        for (auto& face : b.faces) {
            face.distance+=QVector3D::dotProduct(face.inward,delta);
            for (auto& p : face.vertices) p+=delta;
        }
    };
    if (mode==11 || mode==21) place(0,1,{});
    const int n=mode==14 ? 64 : 16384;
    // Mode 14 isolates hierarchy traversal. Mode 15 also allocates every
    // plane and corner of a million distinct, non-overlapping boxes.
    if (mode==15)
        for (int i=0;i<count-n;++i)
            place(i,0,{-512.f-(i/10000)*20,float(i%100-50)*28,float(i/100%100-50)*20});
    for (int i=0;i<n;++i)
        place(count-i-1,2,{float((i/1024)*10),float((i%32)*8-124),float((i/32%32)*8-124)});
    if (mode==16 || mode==24) {
        // Both banks fit in the window together but never share a view.
        for (int i=0;i<n;++i)
            place(i,2,{float(i%32)*8-380,300.f+float(i/1024)*10,float(i/32%32)*8-124});
    }
    if (mode==21) {
        // Each leaf straddles the wall. One visible box must not hide its neighbours.
        for (int i=0;i<256;++i)
            place(count-i*64-1,2,{-192,float(i%16)*8-60,float(i/16)*8-60});
    }
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes=camera.largeCache=camera.cacheDenseWorld=camera.profile=true;
    QImage checker(8,8,QImage::Format_ARGB32);
    checker.fill(Qt::green);
    checker.setPixelColor(0,0,Qt::red);
    QHash<QString,QImage> textures{{"A",checker}};
    auto draw=[&](bool cull) {
        camera.spatialCulling=cull;
        return renderMapGpu(gpu,scene,camera,{384,240},textures,-1,-1,{},{},RenderStyle::Textured,true);
    };
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    const int frames=mode==24 ? 360 : 60;
    for (int i=-3;i<frames;++i) {
        camera.yaw=float(i%15-7);
        if (mode==16 || mode==24) {
            camera.yaw=(i>=0 && (i/3)%2 ? 90.f : 0.f)+float(i%3-1);
            camera.eye={float(i%5-2)*2,float(i%7-3),1};
        }
        if (mode==20) camera.yaw=float(i%9-4)*.125f;
        QElapsedTimer timer;
        timer.start();
        const auto image=draw(true);
        const auto ns=timer.nsecsElapsed();
        ASSERT_TRUE(gpu.isVulkan());
        ASSERT_FALSE(image.isNull());
        const auto stats=gpu.stats();
        qInfo("stream %d %lld %lld %d %d %.4f",i,ns,stats.geometryBytes,stats.draws,stats.triangles,stats.gpuMs);
        if (mode==24) qInfo("resident %d %lld %lld %d",i,stats.bufferBytes,stats.textureCache,stats.textures);
        if (i==0 || i==7 || i==14 || (mode>=16 && (i==4 || i==frames-1))) {
            ASSERT_FALSE(gpu.streamGroups(scene).empty());
            EXPECT_EQ(image,draw(false));
            if (!dir.isEmpty()) ASSERT_TRUE(image.save(dir+QString("/frame%1.png").arg(i)));
        }
    }
    if (mode==10 || mode==15 || mode>=16) {
        BrushPickIndex index;
        index.prepare(scene.brushes);
        int hits=0;
        for (int j=0;j<36;++j) {
            camera.eye={};
            camera.yaw=float(j%9-4);
            QElapsedTimer timer;
            timer.start();
            const auto picked=pickMapSurface(scene,camera,{384,240},{191,j%3 ? 115 : 119},textures,0,
                                             RenderStyle::Textured,&index);
            const auto ns=timer.nsecsElapsed();
            if (mode>=16) {
                // draw(false) leaves the control view unculled. Time both
                // paths explicitly and check the whole hit, including misses.
                auto indexed=camera;
                indexed.spatialCulling=true;
                timer.restart();
                const auto fast=pickMapSurface(scene,indexed,{384,240},{191,j%3 ? 115 : 119},textures,0,
                                               RenderStyle::Textured,&index);
                qInfo("indexedPick %d %lld",j,timer.nsecsElapsed());
                ASSERT_EQ(bool(picked),bool(fast));
                if (fast) {
                    EXPECT_EQ(fast->brush,picked->brush);
                    EXPECT_EQ(fast->entity,picked->entity);
                    EXPECT_EQ(fast->normal,picked->normal);
                    EXPECT_EQ(fast->position,picked->position);
                    EXPECT_EQ(fast->texture,picked->texture);
                }
            }
            if (picked) ++hits;
            qInfo("streamPick %d %lld %d %d",j,ns,picked ? picked->entity : -1,picked ? picked->brush : -1);
        }
        EXPECT_GT(hits,0);
        if (mode!=21) EXPECT_LT(hits,36);
    }
    if (mode==24) {
        camera.eye={};
        camera.yaw=0;
        const auto expected=draw(true);
        for (int i=0;i<8;++i) {
            const auto leaves=gpu.streamGroups(scene).size();
            const auto parents=gpu.streamBlocks().size();
            QElapsedTimer timer;
            timer.start();
            gpu.discardDocument();
            qInfo("retire %d %lld %lld %lld %lld",i,timer.nsecsElapsed(),qint64(leaves),
                  qint64(parents),qint64(gpu.streamBlocks().size()));
            EXPECT_TRUE(gpu.streamBlocks().empty());
            ASSERT_EQ(expected,draw(true));
            ASSERT_EQ(expected,draw(true));
        }
    }
    if (mode==10) {
        // Verify consecutive warm frames as well as fallback after changing
        // the clipping plane, texture identity, filter and scene revision.
        auto compare=[&](const QString& name) {
            QImage warm;
            for (int i=0;i<4;++i) warm=draw(true);
            ASSERT_FALSE(warm.isNull());
            EXPECT_EQ(warm,draw(false)) << name.toStdString();
            if (!dir.isEmpty()) EXPECT_TRUE(warm.save(dir+"/"+name+".png"));
        };
        camera.eye={21.125f,-3.75f,5.5f};
        camera.pitch=8;
        camera.yaw=-13;
        compare("moving");
        camera.farClip=288;
        compare("far");
        camera.farClip=0;
        camera.eye={254.75f,15.f,0};
        compare("near");
        camera.eye={};
        camera.pitch=camera.yaw=0;
        camera.filter=true;
        compare("filter");
        checker.fill(Qt::blue);
        textures["A"]=checker;
        compare("replaced");
        place(count-1,1,{});
        compare("wall");
        place(count-1,1,{0,120,0});
        compare("edited");
        // A second bank is outside the first view. A turn must draw it on
        // the first frame, even while the old window is still resident.
        if (qEnvironmentVariableIsSet("GAMS_STREAM_WINDOW_QA")) {
            for (int i=0;i<10;++i) {
                QImage tile(8,8,QImage::Format_ARGB32);
                tile.fill(QColor::fromHsv(i*35,200,245));
                textures.insert(QString::number(i),tile);
            }
            for (int i=0;i<4096;++i) {
                place(i,2,{float(i%32)*8-380,300.f+float(i/1024)*10,float(i/32%32)*8-124});
                for (auto& face : scene.brushes[i].faces) face.texture=QString::number(i%10);
            }
            auto checkTurn=[&](float yaw,QVector3D eye) {
                camera.yaw=yaw;
                camera.eye=eye;
                const auto first=draw(true);
                const auto second=draw(true);
                const auto warm=draw(true);
                const auto control=draw(false);
                ASSERT_FALSE(control.isNull());
                EXPECT_EQ(first,control);
                EXPECT_EQ(second,control);
                EXPECT_EQ(warm,control);
            };
            checkTurn(0,{});
            checkTurn(90,{});
            checkTurn(90,{76,0,48});
            checkTurn(0,{0,-80,64});
            gpu.discardDocument();
            checkTurn(0,{});
        }
    }
    if (mode==11) {
        camera.yaw=0;
        const auto wall=draw(true);
        auto mask=checker;
        mask.fill(Qt::transparent);
        textures.insert("WALL",mask);
        const auto hole=draw(true);
        EXPECT_NE(hole,wall);
        EXPECT_EQ(hole,draw(false));
        textures.remove("WALL");
        place(0,1,{0,78,0});
        const auto gap=draw(true);
        EXPECT_NE(wall,gap);
        EXPECT_EQ(gap,draw(false));
        if (!dir.isEmpty()) EXPECT_TRUE(gap.save(dir+"/gap.png"));
    }
}

TEST(ViewPerformance, VulkanStreamGroupCullingMatchesSerialAfterEdits) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    auto doc=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    // Shared rear boxes exceed the 640 MiB static cap without allocating that mesh.
    ASSERT_TRUE(draft.addBox({-128,-12,-8},{-112,12,8},"A"));
    ASSERT_TRUE(draft.addBox({96,-16,-8},{128,16,8},"A"));
    const auto boxes=BrushScene::build(draft).brushes;
    ASSERT_EQ(boxes.size(),2);
    BrushScene scene;
    scene.brushes=QList<SceneBrush>(311297,boxes.first());
    scene.brushes.last()=boxes.last();
    for (int i=0;i<scene.brushes.size();++i) scene.brushes[i].index=i;
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    camera.cacheStaticBrushes=camera.largeCache=camera.cacheDenseWorld=true;
    auto draw = [&](bool cull) {
        camera.spatialCulling=cull;
        return renderMapGpu(gpu,scene,camera,{128,80},{},-1,-1,{},{},RenderStyle::Textured,true);
    };
    const auto first=draw(true);
    ASSERT_TRUE(gpu.isVulkan());
    ASSERT_FALSE(first.isNull());
    EXPECT_EQ(gpu.streamGroups(scene).size(),4865);
    ASSERT_EQ(gpu.streamBlocks().size(),77);
    EXPECT_EQ(gpu.streamBlocks().back().end,4865);
    EXPECT_EQ(first,draw(false));
    scene.brushes.last()=boxes.first();
    EXPECT_TRUE(gpu.streamGroups(scene).empty());
    EXPECT_NE(first,draw(true));
    scene.brushes[63]=boxes.last();
    EXPECT_EQ(first,draw(true));
    camera.yaw=25;
    const auto turned=draw(true);
    EXPECT_EQ(turned,draw(false));
    scene.brushes[63].entity=1;
    EXPECT_FALSE(draw(true).isNull());
    EXPECT_TRUE(gpu.streamGroups(scene).empty());
}

TEST(ViewPerformance, VulkanBspReturnToLeaf) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    auto doc=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    for (int i=0;i<2048;++i) {
        const QVector3D lo(128+32*(i%32),32*(i/32)-1024,0);
        ASSERT_TRUE(draft.addBox({lo.x(),lo.y(),0},{lo.x()+16,lo.y()+16,32},"A"));
    }
    BspSource source;
    const auto boxes=BrushScene::build(draft).brushes;
    ASSERT_EQ(boxes.size(),2048);
    auto world=boxes.first();
    world.faces.clear();
    for (const auto& b : boxes) world.faces.append(b.faces);
    world.high=boxes.last().high;
    world.axisAlignedBox=false;
    source.scene.brushes.append(world);
    source.scene.points={{1,{0,256,48},"info_target"},{2,{0,-256,48},"info_target"}};
    auto& v=source.visibility;
    v.root=0;
    v.nodes=QByteArray(24,0);
    v.planes=QByteArray(20,0);
    qToLittleEndian<qint16>(-2,v.nodes.data()+4);
    qToLittleEndian<qint16>(-3,v.nodes.data()+6);
    qToLittleEndian<quint32>(0x3f800000u,v.planes.data()+4); // Y normal
    auto& p=v.world;
    p.visLeaves=2;
    p.faceCount=int(world.faces.size());
    p.compressed=QByteArray::fromHex("0102");
    p.leaves=QByteArray(84,0);
    p.marks=QByteArray(2*p.faceCount,0);
    for (int i=0;i<p.faceCount;++i) qToLittleEndian<quint16>(i,p.marks.data()+2*i);
    const int split=p.faceCount/2-6;
    for (int i=0;i<2;++i) {
        char* leaf=p.leaves.data()+28*(i+1);
        qToLittleEndian<int>(i,leaf+4);
        qToLittleEndian<quint16>(i ? 0 : split,leaf+20);
        qToLittleEndian<quint16>(i ? split : p.faceCount-split,leaf+22);
    }
    BspView view(source,nullptr);
    view.resize(640,360);
    view.setPvs(true);
    view.setLabelsVisible(false);
    view.setTextured(true);
    QImage reference[2];
    const bool trace=qEnvironmentVariableIsSet("GAMS_VIEW_TRACE");
    bool roomy=false;
    for (int i=0;i<34;++i) {
        const int side=i%2;
        ASSERT_TRUE(view.locate(1+side));
        const auto frame=view.grab().toImage();
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(view.pvsRejected(),side ? p.faceCount-split : split);
        if (i<2) reference[side]=frame;
        else EXPECT_EQ(reference[side],frame);
        if (trace) {
            ASSERT_TRUE(view.property("bspGeometryBytes").isValid());
            const auto bytes=view.property("bspGeometryBytes").toLongLong();
            std::cout << "leaf " << i << " bytes=" << bytes << " ms="
                      << view.property("bspRenderMs").toDouble() << std::endl;
            if (i<2) {
                EXPECT_GT(bytes,0);
                roomy=view.property("bspLargeHeap").toBool();
            } else if (roomy && sizeof(void*)==8) EXPECT_EQ(bytes,0);
        }
    }
    EXPECT_NE(reference[0],reference[1]);
    view.setPvs(false);
    EXPECT_FALSE(view.grab().isNull());
    EXPECT_EQ(view.pvsRejected(),-1);
    view.setPvs(true);
    EXPECT_EQ(view.grab().toImage(),reference[1]);
    BspTextures replacement;
    QImage tile(16,16,QImage::Format_ARGB32);
    tile.fill(Qt::red);
    replacement.images.insert("A",tile);
    view.setMaterials(replacement);
    const auto changed=view.grab().toImage();
    EXPECT_NE(changed,reference[1]);
    if (trace) EXPECT_GT(view.property("bspGeometryBytes").toLongLong(),0);
    ASSERT_TRUE(view.locate(1));
    EXPECT_NE(view.grab().toImage(),reference[0]);
    view.setMaterials({});
    EXPECT_EQ(view.grab().toImage(),reference[0]);
    p.compressed=QByteArray::fromHex("0000");
    BspView invalid(source,nullptr);
    invalid.setPvs(true);
    ASSERT_TRUE(invalid.locate(1));
    EXPECT_FALSE(invalid.grab().isNull());
    EXPECT_EQ(invalid.pvsRejected(),-1);

    // Three disjoint VIS rows exercise a loop beyond a two-leaf portal.
    source.scene.points.append({3,{0,0,48},"info_target"});
    v.nodes.resize(48,0);
    v.planes.resize(40,0);
    qToLittleEndian<qint16>(1,v.nodes.data()+6);
    qToLittleEndian<int>(1,v.nodes.data()+24);
    qToLittleEndian<qint16>(-4,v.nodes.data()+28);
    qToLittleEndian<qint16>(-3,v.nodes.data()+30);
    qToLittleEndian<quint32>(0x43000000u,v.planes.data()+12); // +128
    qToLittleEndian<quint32>(0x3f800000u,v.planes.data()+24);
    qToLittleEndian<quint32>(0xc3000000u,v.planes.data()+32); // -128
    p.visLeaves=3;
    p.compressed=QByteArray::fromHex("010204");
    p.leaves.resize(112,0);
    const int cuts[]={0,3900,8000,p.faceCount};
    for (int i=0;i<3;++i) {
        char* leaf=p.leaves.data()+28*(i+1);
        qToLittleEndian<int>(i,leaf+4);
        qToLittleEndian<quint16>(cuts[i],leaf+20);
        qToLittleEndian<quint16>(cuts[i+1]-cuts[i],leaf+22);
    }
    BspView loop(source,nullptr);
    loop.resize(640,360);
    loop.setLabelsVisible(false);
    loop.setPvs(true);
    QImage saved[3];
    for (int i=0;i<(trace ? 93 : 9);++i) {
        const int side=i%3;
        ASSERT_TRUE(loop.locate(1+side));
        QElapsedTimer timer;
        timer.start();
        const auto frame=loop.grab().toImage();
        const auto ns=timer.nsecsElapsed();
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(loop.pvsRejected(),p.faceCount-(cuts[side+1]-cuts[side]));
        if (i<3) saved[side]=frame;
        else EXPECT_EQ(frame,saved[side]);
        if (i>=3 && trace && roomy && sizeof(void*)==8)
            EXPECT_EQ(loop.property("bspGeometryBytes").toLongLong(),0);
        if (trace) std::cout<<"cycle "<<i<<" ns="<<ns<<" bytes="
            <<loop.property("bspGeometryBytes").toLongLong()<<" vis="<<loop.property("bspVisNs").toLongLong()<<std::endl;
    }
    if (trace) EXPECT_EQ(loop.property("bspVisBuilds").toInt(),3);
    loop.setMaterials(replacement);
    for (int side=0;side<3;++side) {
        ASSERT_TRUE(loop.locate(1+side));
        const auto image=loop.grab().toImage();
        ASSERT_FALSE(image.isNull());
        if (trace) EXPECT_GT(loop.property("bspGeometryBytes").toLongLong(),0);
    }
    loop.setMaterials({});
    for (int side=0;side<3;++side) {
        ASSERT_TRUE(loop.locate(1+side));
        EXPECT_EQ(loop.grab().toImage(),saved[side]);
    }
}

TEST(ViewPerformance, VulkanColdAndResize) {
    if (!qEnvironmentVariableIsSet("GAMS_COLD_QA")) GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({128,-48,-64},{144,48,64},"WALL"));
    auto scene=BrushScene::build(draft);
    EditorCamera camera{{0,0,0},0,0};
    camera.profile=true;
    const auto path=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    for (int run=0;run<3;++run) {
        WalkGpu gpu(BrushApi::Vulkan);
        for (int i=0;i<20;++i) {
            const QSize size(640+(i%2)*128,360+(i%2)*72);
            QElapsedTimer t;
            t.start();
            const auto image=renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Textured,true);
            qInfo("cold %d %d %lld",run,i,t.nsecsElapsed());
            ASSERT_TRUE(gpu.isVulkan());
            ASSERT_EQ(image.size(),size);
            if (i<2 && !path.isEmpty()) ASSERT_TRUE(image.save(path+QString("/size%1-%2.png").arg(run).arg(i)));
        }
    }
}

TEST(ViewPerformance, VulkanBspHiddenLabels) {
    if (!qEnvironmentVariableIsSet("GAMS_LABEL_QA")) GTEST_SKIP();
    BspSource source;
    QJsonArray records;
    records.append(QJsonObject{});
    for (int i=1;i<=8192;++i) {
        records.append(QJsonObject{{"classname","info_target"}});
        source.scene.points.append(ScenePoint{i,{float(i%64)*32,float(i/64)*30,0},"info_target"});
        source.scene.entityLabels[i]=QString::number(i);
    }
    source.graph.insert("records",records);
    BspView view(source,nullptr);
    view.setLabelsVisible(false);
    view.setTargetLinksVisible(false);
    view.resize(800,480);
    view.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&view));
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    for (int i=-4;i<60;++i) {
        QElapsedTimer t;
        t.start();
        view.repaint();
        qInfo("labels %d %lld",i,t.nsecsElapsed());
        ASSERT_TRUE(view.property("vulkanFrame").toBool());
    }
    const auto back=view.grab().toImage();
    ASSERT_TRUE(view.locate(4096));
    view.setLabelsVisible(true);
    const auto front=view.grab().toImage();
    ASSERT_NE(front,back);
    if (!dir.isEmpty()) {
        ASSERT_TRUE(back.save(dir+"/overview.png"));
        ASSERT_TRUE(front.save(dir+"/selected.png"));
    }
}

TEST(ViewPerformance, BspTriggerBehindCamera) {
    if (!qEnvironmentVariableIsSet("GAMS_BSP_DIRECT_QA") || QGuiApplication::platformName()!="windows")
        GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-32,-32,-32},{32,32,32},"WALL"));
    ASSERT_TRUE(draft.addBox({-2064,-2064,960},{-2016,-2016,1024},"TRIGGER"));
    BspSource source;
    source.scene=BrushScene::build(draft);
    source.scene.brushes[0].entity=1;
    source.scene.brushes[1].entity=2;
    source.scene.brushes[1].displayGroups=TriggerGroup;
    source.graph.insert("records",QJsonArray{QJsonObject{},QJsonObject{},QJsonObject{{"classname","trigger_once"}}});
    BspView view(source,nullptr);
    view.resize(1280,720);
    view.setTriggersVisible(true);
    view.setLabelsVisible(false);
    ASSERT_TRUE(view.locate(1));
    view.select(0);
    view.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&view));
    for (int i=0;i<65;++i) {
        QElapsedTimer t;
        t.start();
        view.repaint();
        const auto ns=t.nsecsElapsed();
        ASSERT_TRUE(view.property("vulkanFrame").toBool());
        if (i>=5) {
            EXPECT_TRUE(view.property("vulkanPresented").toBool());
            EXPECT_EQ(view.property("bspReadBytes").toLongLong(),0);
        }
        qInfo("trigger %d %lld %lld %d",i,ns,view.property("bspReadBytes").toLongLong(),
              view.property("vulkanPresented").toBool());
    }
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    const auto back=view.grab().toImage();
    ASSERT_FALSE(back.isNull());
    view.setTriggersVisible(false);
    EXPECT_EQ(back,view.grab().toImage());
    view.setTriggersVisible(true);
    view.setLabelsVisible(true);
    ASSERT_TRUE(view.locate(2));
    const auto front=view.grab().toImage();
    EXPECT_NE(front,back);
    EXPECT_FALSE(view.property("vulkanPresented").toBool());
    if (!dir.isEmpty()) {
        ASSERT_TRUE(back.save(dir+"/behind.png"));
        ASSERT_TRUE(front.save(dir+"/front.png"));
    }
}

TEST(ViewPerformance, BspPlainWindowAndCapture) {
    if (QGuiApplication::platformName()!="windows" || !qEnvironmentVariableIsSet("GAMS_BSP_DIRECT_QA"))
        GTEST_SKIP();
    const auto oldTrace=qgetenv("GAMS_VIEW_TRACE");
    const auto restore=qScopeGuard([&] {
        if (oldTrace.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",oldTrace);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({-64,-64,-64},{64,64,64},"WALL"));
    BspSource source;
    source.scene=BrushScene::build(draft);
    BspView view(source,nullptr);
    view.setLabelsVisible(false);
    view.setTriggersVisible(false);
    view.resize(1280,720);
    view.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&view));
    for (int i=0;i<100;++i) {
        QElapsedTimer timer;
        timer.start();
        view.repaint();
        const auto ns=timer.nsecsElapsed();
        ASSERT_TRUE(view.property("vulkanFrame").toBool());
        std::cout<<"plain "<<i<<" ns="<<ns<<" bytes="<<view.property("bspReadBytes").toLongLong()<<std::endl;
    }
    EXPECT_TRUE(view.property("vulkanPresented").toBool());
    EXPECT_EQ(view.property("bspReadBytes").toLongLong(),0);
    const auto frame=view.grab().toImage();
    EXPECT_FALSE(frame.isNull());
    EXPECT_FALSE(view.property("vulkanPresented").toBool());
    EXPECT_EQ(view.property("bspReadBytes").toLongLong(),1280*720*4);
    view.repaint();
    EXPECT_TRUE(view.property("vulkanPresented").toBool());
    EXPECT_EQ(view.grab().toImage(),frame);
    view.resize(960,540);
    QWidget report(&view);
    report.setGeometry(8,8,200,112);
    report.show();
    view.repaint();
    ASSERT_TRUE(view.property("vulkanPresented").toBool());
    auto* surface=view.windowHandle()->findChild<QWindow*>("mapVulkanPresent");
    ASSERT_NE(surface,nullptr);
    EXPECT_EQ(surface->size(),view.size());
    EXPECT_FALSE(surface->mask().intersects(report.geometry()));
    EXPECT_TRUE(surface->mask().contains(view.rect().center()));
    view.hide();
    EXPECT_FALSE(view.property("vulkanPresented").toBool());
}

// Deliberately isolate submission, culling and readback from parsing, the
// desktop refresh rate and fill-rate changes caused by growing the scene.
TEST(ViewPerformance, VulkanDenseThroughput) {
    QFile file(qEnvironmentVariable("GAMS_DENSE_CSV"));
    if (file.fileName().isEmpty() || QGuiApplication::platformName()!="windows" || sizeof(void*)<8) GTEST_SKIP();
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "count,width,step,ns,gpu_ms,record_ms,finish_ms,visibility_ms,geometry,heap,hash\n";
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({-512,-12,0},{-480,12,64},"A"));
    for (int i=0;i<1024;++i) {
        const QVector3D lo(256+96*(i/32),96*(i%32)-1536,0);
        ASSERT_TRUE(draft.addBox({lo.x(),lo.y(),0},{lo.x()+48,lo.y()+48,128},"A"));
    }
    const auto boxes = BrushScene::build(draft).brushes;
    ASSERT_EQ(boxes.size(),1025);
    for (int n : {100000,300000,500000,1000000}) {
        BrushScene scene;
        // Shared rear boxes have distinct brush IDs and never enter the frustum.
        scene.brushes = QList<SceneBrush>(n-1024,boxes.first());
        scene.brushes.append(boxes.sliced(1));
        for (int i=0;i<n;++i) scene.brushes[i].index=i;
        WalkGpu gpu(BrushApi::Vulkan);
        EditorCamera camera{{0,0,64},0,0};
        camera.cacheStaticBrushes=camera.cacheDenseWorld=camera.largeCache=true;
        camera.profile=camera.batchTextures=camera.spatialCulling=true;
        for (int width : {1920,2560,3840}) {
            for (int i=-3;i<48;++i) {
                camera.yaw=.35f*i-8;
                QElapsedTimer timer;
                timer.start();
                const auto image=renderMapGpu(gpu,scene,camera,{width,width*9/16},{},-1,-1,{},{},RenderStyle::Textured,true);
                const auto ns=timer.nsecsElapsed();
                ASSERT_TRUE(gpu.isVulkan());
                ASSERT_FALSE(image.isNull());
                const auto stats=gpu.stats();
                csv << n << ',' << width << ',' << i << ',' << ns << ',' << stats.gpuMs << ',' << stats.recordMs
                    << ',' << stats.finishMs << ',' << stats.visibilityMs << ',' << stats.geometryBytes << ','
                    << stats.heapUsage << ',';
                if (i>=0 && i%16==0)
                    csv << QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                              image.sizeInBytes()),QCryptographicHash::Sha256).toHex();
                csv << '\n';
            }
            csv.flush();
        }
    }
}

TEST(ViewPerformance, VulkanRepeatedModelRows) {
    QFile file(qEnvironmentVariable("GAMS_MODEL_ROWS_CSV"));
    if (file.fileName().isEmpty() || QGuiApplication::platformName()!="windows") GTEST_SKIP();
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "count,animated,step,ns,visible,draws,bytes,hash\n";
    QTemporaryDir tmp;
    for (int i=0;i<10;++i)
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                                tmp.filePath(QString("fan%1.mdl").arg(i))));
    for (int n : {100,500,1000,2000,4000}) {
        BrushScene scene;
        for (int i=0;i<n;++i)
            scene.points.append(ScenePoint{i+1,{900.f+82*(i%70/2),(i%2 ? 1.f : -1.f)*(115+48*(i/70)),52},"cycler"});
        MapModels models;
        models.refreshBsp(tmp.filePath("synthetic.bsp"),scene.points,{},[](int id,const char* key) -> QString {
            return !std::strcmp(key,"model") ? QString("fan%1.mdl").arg((id-1)%10) : QString{};
        });
        ASSERT_TRUE(models.get(n));
        ASSERT_GT(models.get(n)->mesh->sequences.first().frames,1);
        for (bool animated : {false,true}) {
            WalkGpu gpu(BrushApi::Vulkan);
            EditorCamera camera{{0,0,64},0,0};
            camera.models=&models;
            camera.modelDistance=0;
            camera.largeCache=camera.profile=camera.batchTextures=camera.spatialCulling=true;
            for (int i=-4;i<48;++i) {
                camera.yaw=i*.35f-8;
                camera.modelSeconds=animated ? (i+5)/60. : 0.;
                QElapsedTimer timer;
                timer.start();
                const auto image=renderMapGpu(gpu,scene,camera,{1320,746},{},-1,-1,{},{},RenderStyle::Textured,true);
                const auto ns=timer.nsecsElapsed();
                ASSERT_TRUE(gpu.isVulkan());
                ASSERT_FALSE(image.isNull());
                const auto stats=gpu.stats();
                ASSERT_EQ(stats.models,n);
                ASSERT_GT(stats.visibleModels,0);
                if (i<0) continue;
                csv << n << ',' << int(animated) << ',' << i << ',' << ns << ',' << stats.visibleModels
                    << ',' << stats.modelDraws << ',' << stats.modelBytes << ',';
                if (i%8==0)
                    csv << QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                              image.sizeInBytes()),QCryptographicHash::Sha256).toHex();
                csv << '\n';
            }
        }
    }
}

TEST(ViewPerformance, VulkanOppositeRowsKeepAnimatedIdsAndBatchAcrossGaps) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    BrushScene scene;
    for (int i=0;i<240;++i)
        scene.points.append(ScenePoint{i+1,{1200.f+90*(i%40/2),(i%2 ? 1.f : -1.f)*(140+90*(i/40)),0},"cycler"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int id,const char* key) -> QString {
            if (!std::strcmp(key,"model")) return "workshop_fan.mdl";
            if (!std::strcmp(key,"skin")) return QString::number(id%2);
            return {};
        });
    ASSERT_TRUE(models.get(1));
    EditorCamera camera{{0,0,32},0,0};
    camera.models=&models;
    camera.modelDistance=0;
    camera.largeCache=camera.profile=true;
    WalkGpu gpu,reference;
    QImage ids,expected;
    auto draw=[&](WalkGpu& renderer,bool batch) {
        camera.batchTextures=batch;
        camera.pointIds=batch ? &ids : &expected;
        return renderMapGpu(renderer,scene,camera,{800,480},{},2,-1,{},{},RenderStyle::Textured,true);
    };
    for (double t : {.125,.25,.625}) {
        camera.modelSeconds=t;
        const auto actual=draw(gpu,true);
        ASSERT_FALSE(actual.isNull());
        EXPECT_EQ(actual,draw(reference,false));
        EXPECT_EQ(ids,expected);
        ASSERT_EQ(gpu.stats().visibleModels,240);
        EXPECT_LE(gpu.stats().modelDraws,4);
    }
}

TEST(ViewPerformance, VulkanAnimatedGridBatchesAcrossSkinsButPreservesTies) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    for (int i=0; i<512; ++i) {
        const int cell = i == 510 ? 1 : i;
        scene.points.append(ScenePoint{i+1,{2450,(cell%32-15.5f)*80,(cell/32-7.5f)*80-32},"cycler"});
    }
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int id,const char* k) -> QString {
            if (!std::strcmp(k,"model")) return "workshop_fan.mdl";
            if (!std::strcmp(k,"skin")) return QString::number(id%2);
            return {};
        });
    ASSERT_TRUE(models.get(1));
    EditorCamera camera{{},0,0};
    camera.models = &models;
    camera.modelDistance = 0;
    camera.largeCache = camera.profile = true;
    QImage ids, expected;
    WalkGpu gpu, reference;
    auto draw = [&](WalkGpu& renderer, bool batch) {
        camera.batchTextures = batch;
        camera.pointIds = batch ? &ids : &expected;
        return renderMapGpu(renderer,scene,camera,{960,540},{},5,-1,{},{},RenderStyle::Textured,true);
    };
    for (double t : {.125,.25,.625}) {
        camera.modelSeconds = t;
        const auto image = draw(gpu,true);
        ASSERT_TRUE(gpu.isVulkan());
        ASSERT_FALSE(image.isNull());
        EXPECT_EQ(image,draw(reference,false));
        EXPECT_EQ(ids,expected);
        EXPECT_EQ(gpu.stats().visibleModels,512);
        EXPECT_EQ(gpu.stats().triangles,reference.stats().triangles);
        EXPECT_LE(gpu.stats().modelDraws,8);
        camera.yaw += 1;
    }
}

TEST(ViewPerformance, VulkanColorReadbackSurvivesResizePickingAndRendererDestruction) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{1,{140,0,-32},"cycler"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int,const char* k) -> QString {
            return std::strcmp(k,"model") ? "" : "workshop_fan.mdl";
        });
    ASSERT_TRUE(models.get(1));
    EditorCamera camera{{},0,0};
    camera.models = &models;
    camera.largeCache = camera.batchTextures = true;
    QImage kept, snapshot, ids;
    {
        WalkGpu gpu;
        auto draw = [&](QSize size) {
            return renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Textured,true);
        };
        for (auto size : {QSize(1537,811),QSize(480,320),QSize(1920,1080)}) {
            camera.yaw = 0;
            auto first = draw(size);
            ASSERT_TRUE(gpu.isVulkan());
            ASSERT_EQ(first.size(),size);
            EXPECT_EQ(gpu.stats().readbackBytes,4LL*size.width()*size.height());
            if (kept.isNull()) {
                kept = first;
                snapshot = first.copy();
            }
            camera.yaw = 6;
            const auto moved = draw(size);
            ASSERT_NE(first,moved);
            camera.pointIds = &ids;
            EXPECT_EQ(moved,draw(size));
            EXPECT_EQ(ids.size(),size);
            camera.pointIds = nullptr;
            camera.yaw = 0;
            EXPECT_EQ(first,draw(size));
            EXPECT_EQ(kept,snapshot);
        }
    }
    EXPECT_EQ(kept,snapshot);
}

TEST(ViewPerformance, VulkanAnimatedPoseUpdatesOnlyChangedBones) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{1,{140,0,-32},"cycler"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int,const char* k) -> QString {
            return std::strcmp(k,"model") ? "" : "workshop_fan.mdl";
        });
    ASSERT_TRUE(models.get(1));
    EditorCamera camera;
    camera.pitch = camera.yaw = 0;
    camera.models = &models;
    camera.largeCache = camera.profile = true;
    WalkGpu gpu, reference;
    auto render = [&](WalkGpu& target,bool batch) {
        camera.batchTextures = batch;
        return renderMapGpu(target,scene,camera,{480,320},{},-1,-1,{},{},RenderStyle::Textured,true);
    };
    qint64 initial = 0;
    QImage first;
    for (double seconds : {.1,.25,.25,0.,.7,.1}) {
        camera.modelSeconds = seconds;
        const auto frame = render(gpu,true);
        ASSERT_TRUE(gpu.isVulkan());
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(frame,render(reference,false));
        if (!initial) {
            initial = gpu.stats().modelBytes;
            ASSERT_GT(initial,0);
            first = frame;
        } else {
            EXPECT_LT(gpu.stats().modelBytes,initial);
            if (seconds == .25) {
                EXPECT_NE(first,frame);
                // The test fan rotates only its blades and central hub.
                EXPECT_LT(gpu.stats().modelBytes,384*qsizetype(sizeof(BrushGpuVertex)));
            }
            if (seconds == .1) EXPECT_EQ(first,frame);
        }
    }
    // Hidden animated instances must catch up to the current pose on return.
    camera.yaw=180;
    camera.modelSeconds=.4;
    ASSERT_FALSE(render(gpu,true).isNull());
    EXPECT_EQ(gpu.stats().visibleModels,0);
    EXPECT_EQ(gpu.stats().modelBytes,0);
    camera.yaw=0;
    camera.modelSeconds=.55;
    EXPECT_EQ(render(gpu,true),render(reference,false));
    EXPECT_EQ(gpu.stats().visibleModels,1);
}

TEST(ViewPerformance, VulkanAnimatedPoseStaysResidentAfterLeadingMarkers) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{1,{110,0,0},"light"});
    scene.points.append(ScenePoint{2,{140,0,-32},"cycler"});
    scene.points.append(ScenePoint{3,{140,35,0},"light"});
    scene.points.append(ScenePoint{4,{140,45,-32},"cycler"});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/synthetic.bsp"),
        scene.points,{},[](int id,const char* key) -> QString {
            if (id%2) return {};
            if (!std::strcmp(key,"model")) return "workshop_fan.mdl";
            if (!std::strcmp(key,"skin")) return QString::number(id/2-1);
            return {};
        });
    ASSERT_TRUE(models.get(2));
    ASSERT_TRUE(models.get(4));
    EditorCamera camera{{},0,0};
    camera.models = &models;
    camera.profile = camera.largeCache = true;
    WalkGpu gpu, reference;
    QImage ids, expected;
    auto draw = [&](WalkGpu& target,bool batch,bool pick = false) {
        camera.batchTextures = batch;
        camera.pointIds = pick ? (batch ? &ids : &expected) : nullptr;
        return renderMapGpu(target,scene,camera,{480,320},{},1,-1,{},{},RenderStyle::Textured,true);
    };
    qint64 cold = 0;
    for (double t : {.1,.1,.25,.5,.1}) {
        camera.modelSeconds = t;
        camera.yaw = t==.25 ? 12 : 0;
        const auto image = draw(gpu,true);
        ASSERT_FALSE(image.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        EXPECT_EQ(image,draw(reference,false));
        if (!cold) {
            cold = gpu.stats().modelBytes;
            ASSERT_GT(cold,0);
        } else EXPECT_LT(gpu.stats().modelBytes,cold);
    }
    EXPECT_EQ(draw(gpu,true,true),draw(reference,false,true));
    EXPECT_EQ(ids,expected);
    EXPECT_EQ(ids.pixel(240,160),2u);
}

TEST(ViewPerformance, VulkanParallelOverlapPreservesCutsAcrossWorkerBoundaries) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({32,-16,-8},{48,0,8},"A"));
    ASSERT_TRUE(draft.addBox({32,-8,-8},{48,8,8},"B"));
    ASSERT_TRUE(draft.addBox({128,64,0},{144,80,16},"A"));
    const auto boxes = BrushScene::build(draft);
    ASSERT_EQ(boxes.brushes.size(),3);
    BrushScene scene;
    scene.brushes.fill(boxes.brushes.at(2),4096);
    // The cover trims the first panel. Its two identical neighbours fall
    // in the next worker's range and must inherit that same partial cut.
    scene.brushes[2046] = boxes.brushes.at(0);
    for (int i=2047;i<=2049;++i) scene.brushes[i] = boxes.brushes.at(1);
    for (int i=0;i<scene.brushes.size();++i) scene.brushes[i].index = i;
    QImage tile(8,8,QImage::Format_ARGB32);
    tile.fill(Qt::red);
    QHash<QString,QImage> textures{{"A",tile},{"B",tile}};
    EditorCamera camera;
    QThreadPool pool;
    pool.setMaxThreadCount(2);
    CoplanarFaces parallel;
    for (bool hole : {false,true,false}) {
        textures["A"].setPixel(0,0,hole ? 0 : qRgb(255,0,0));
        const auto serial = CoplanarFaces{}.visible(scene,camera,textures,0);
        const auto actual = parallel.visible(scene,camera,textures,0,&pool);
        EXPECT_EQ(actual.brushes.at(2047).faces.isSharedWith(scene.brushes.at(2047).faces),hole);
        for (int i=2046;i<=2049;++i) {
            const auto& faces = actual.brushes.at(i).faces;
            const auto& expected = serial.brushes.at(i).faces;
            ASSERT_EQ(faces.size(),expected.size());
            for (int j=0;j<faces.size();++j) {
                EXPECT_EQ(faces.at(j).texture,expected.at(j).texture);
                EXPECT_EQ(faces.at(j).vertices,expected.at(j).vertices);
            }
            if (i>2047) EXPECT_TRUE(faces.isSharedWith(actual.brushes.at(2047).faces));
        }
        EXPECT_TRUE(actual.brushes.isSharedWith(parallel.visible(scene,camera,textures,0,&pool).brushes));
    }
}

// Synthetic fixture only. Drive the train and lift here so no game process
// or game-specific entity simulation is needed to reproduce the workload.
static void checkMovingCuts(int padding, QThreadPool* pool) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    for (double y : {-80,-72,0,8,80,88})
        ASSERT_TRUE(draft.addBox({32,y,-8},{48,y+16,8},"A"));
    auto scene = BrushScene::build(draft);
    const auto original = scene.brushes;
    auto spare = original[0];
    for (int i=0;i<padding;++i) scene.brushes.append(spare);
    QImage tile(16,16,QImage::Format_ARGB32);
    tile.fill(Qt::red);
    const QHash<QString,QImage> textures{{"A",tile}};
    EditorCamera camera;
    camera.transparentToolTextures = true;
    CoplanarFaces live;
    auto draw = [&] { return live.visible(scene,camera,textures,0,pool); };
    const auto stable = draw().brushes.at(5).faces;
    ASSERT_FALSE(stable.isSharedWith(original[5].faces));
    for (int y : {32,0,80,8,8,0}) {
        auto& mover = scene.brushes[2];
        mover = original.at(2);
        const QVector3D delta(0,y,0);
        mover.low += delta;
        mover.high += delta;
        for (auto& face : mover.faces) {
            for (auto& p : face.vertices) p += delta;
            face.distance += QVector3D::dotProduct(face.inward,delta);
        }
        const auto now = draw();
        if (y==32) EXPECT_TRUE(now.brushes.at(5).faces.isSharedWith(stable));
        const auto cold = CoplanarFaces{}.visible(scene,camera,textures,0);
        for (int i=0;i<6;++i) {
            const auto& a = now.brushes[i].faces;
            const auto& b = cold.brushes[i].faces;
            ASSERT_EQ(a.size(),b.size());
            for (int j=0;j<a.size();++j) EXPECT_EQ(a[j].vertices,b[j].vertices);
        }
    }
}

TEST(ViewPerformance, GrabbedGroupKeepsSameCutsAsColdProjection) {
    MapDraft draft(MapDocument::parse("{\"classname\" \"worldspawn\"}").value());
    ASSERT_TRUE(draft.addBox({0,0,0},{16,16,16},"A"));
    const auto box = BrushScene::build(draft).brushes.first();
    auto at = [&](int i, float x) {
        auto b = box;
        b.index = i;
        const QVector3D delta(x,i*24.f,0);
        b.low+=delta;
        b.high+=delta;
        for (auto& face : b.faces) {
            face.distance+=QVector3D::dotProduct(face.inward,delta);
            for (auto& p : face.vertices) p+=delta;
        }
        return b;
    };
    BrushScene scene;
    for (int i=0;i<4096;++i) scene.brushes.append(at(i,0));
    QImage texture(4,4,QImage::Format_RGB32);
    texture.fill(Qt::red);
    const QHash<QString,QImage> textures{{"A",texture}};
    QThreadPool pool;
    pool.setMaxThreadCount(4);
    CoplanarFaces live;
    EditorCamera camera;
    live.visible(scene,camera,textures,0,&pool);
    for (float offset : {8.f,32.f,4.f}) {
        for (int i=1;i<4096;i+=16) {
            auto b=at(i-1,offset);
            b.index=i;
            scene.brushes[i]=b;
        }
        const auto updated=live.visible(scene,camera,textures,0,&pool);
        const auto cold=CoplanarFaces{}.visible(scene,camera,textures,0);
        for (int i=0;i<4096;++i) {
            const auto& actual=updated.brushes.at(i).faces;
            const auto& expected=cold.brushes.at(i).faces;
            ASSERT_EQ(actual.size(),expected.size());
            for(int j=0;j<actual.size();++j) ASSERT_EQ(actual.at(j).vertices,expected.at(j).vertices);
        }
    }
}

TEST(ViewPerformance, VulkanMovingSolidsRetainDistantOverlapCuts) {
    checkMovingCuts(1100,nullptr);
}

TEST(ViewPerformance, VulkanMovingSolidsInGroupedLeavesMatchSingleLeaves) {
    QThreadPool pool;
    pool.setMaxThreadCount(4);
    checkMovingCuts(8197,&pool);
}

TEST(ViewPerformance, VulkanMovingBrushesKeepUnchangedTerrain) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({48,-20,-20},{60,20,20},"A"));
    ASSERT_TRUE(draft.addBox({28,-8,-8},{36,8,8},"+0BELT"));
    auto scene = BrushScene::build(draft);
    auto train = scene.brushes.takeLast();
    train.entity = 1;
    for (int i=1;i<1200;++i) {
        auto box = scene.brushes.first();
        box.index = i;
        if (i%2) for (auto& f : box.faces) f.texture = "B";
        scene.brushes.append(box);
    }
    scene.brushes.append(train);
    QHash<QString,QImage> textures;
    int n = 0;
    for (auto key : {"A","B","+0BELT","+1BELT"}) {
        QImage image(16,16,QImage::Format_ARGB32);
        image.fill(QColor::fromHsv(65*n++,220,240));
        textures.insert(key,image);
    }
    WalkGpu gpu, reference;
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.animationFrame = 0;
    camera.largeCache = true;
    auto draw = [&](WalkGpu& renderer, bool batch) {
        camera.batchTextures = batch;
        return renderMapGpu(renderer,scene,camera,{160,100},textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    const auto start = draw(gpu,true);
    ASSERT_FALSE(start.isNull());
    ASSERT_TRUE(gpu.isVulkan());
    ASSERT_EQ(start,draw(reference,false));
    camera.animationFrame = 1;
    camera.yaw = 3;
    const QVector3D offset(0,6,0);
    auto& moved = scene.brushes.last();
    moved.low += offset;
    moved.high += offset;
    for (auto& f : moved.faces) {
        for (auto& p : f.vertices) p += offset;
        f.distance += QVector3D::dotProduct(f.inward,offset);
    }
    const auto next = draw(gpu,true);
    ASSERT_NE(start,next);
    ASSERT_EQ(next,draw(reference,false));
    EXPECT_EQ(gpu.stats().triangles,reference.stats().triangles);
    EXPECT_LT(gpu.stats().geometryBytes,reference.stats().geometryBytes/4);
    EXPECT_LT(gpu.stats().draws,reference.stats().draws/4);
    for (auto& f : scene.brushes.first().faces) f.texture = "B";
    EXPECT_EQ(draw(gpu,true),draw(reference,false));
    textures["B"].fill(Qt::green);
    EXPECT_EQ(draw(gpu,true),draw(reference,false));
    camera.filter = true;
    camera.animationFrame = -1;
    EXPECT_EQ(draw(gpu,true),draw(reference,false));
    camera.farClip = 52;
    EXPECT_EQ(draw(gpu,true),draw(reference,false));
    camera.farClip = 0;
    camera.cacheStaticBrushes = true;
    camera.animationFrame = 0;
    EXPECT_EQ(draw(gpu,true),draw(reference,false));
    gpu.discardDocument();
    EXPECT_EQ(draw(gpu,true),draw(reference,false));
}

TEST(ViewPerformance, VulkanParallelTerrainPreservesSpriteAndToolDepthTies) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({200,-80,-70},{208,80,70},"A"));
    ASSERT_TRUE(draft.addBox({128,-30,-28},{134,30,28},"B"));
    auto scene = BrushScene::build(draft);
    auto panel = scene.brushes.takeLast();
    panel.entity = 5000;
    panel.renderMode = 2;
    panel.renderAmount = 110;
    for (int i=1;i<1024;++i) {
        auto box = scene.brushes.constFirst();
        box.index = i;
        scene.brushes.append(box);
    }
    scene.brushes.append(panel);
    for (int i=0;i<2048;++i)
        scene.points.append(ScenePoint{i+1,{128,float(i%54-27),float(i/54-18)},"env_sprite",2,130});
    MapModels models;
    models.refreshBsp(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/synthetic.bsp"),
        scene.points,{},[](int,const char* key) -> QString {
            return std::strcmp(key,"model") ? "" : "beacon.spr";
        });
    ASSERT_EQ(models.spriteCount(),2048);
    QImage tile(16,16,QImage::Format_ARGB32);
    tile.fill(Qt::green);
    QHash<QString,QImage> textures{{"A",tile}};
    tile.fill(Qt::red);
    textures.insert("B",tile);
    EditorCamera camera{{},0,0};
    camera.animationFrame = 0;
    camera.models = &models;
    camera.transparentToolTextures = camera.largeCache = camera.entityOpacity = true;
    WalkGpu gpu, reference;
    gpu.setDisplayBlending(true);
    reference.setDisplayBlending(true);
    auto draw = [&](WalkGpu& renderer,bool batch) {
        camera.batchTextures = batch;
        return renderMapGpu(renderer,scene,camera,{256,144},textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    for (float yaw : {0.f,9.f,-9.f,0.f}) {
        camera.yaw = yaw;
        camera.spriteSeconds += .15;
        const auto image = draw(gpu,true);
        ASSERT_FALSE(image.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        EXPECT_EQ(image,draw(reference,false));
        EXPECT_EQ(gpu.stats().triangles,reference.stats().triangles);
    }
}

TEST(ViewPerformance, VulkanAnimatedWorldRoute) {
    const auto path = qEnvironmentVariable("GAMS_ANIMATED_WORLD");
    if (path.isEmpty()) GTEST_SKIP() << "Opt-in moving MAP fixture";
    const QDir dir = QFileInfo(path).absoluteDir();
    const auto output = qEnvironmentVariable("GAMS_ANIMATED_OUTPUT");
    ASSERT_FALSE(output.isEmpty());
    const QDir out(output);
    ASSERT_TRUE(out.exists() && out.isEmpty()) << "Use a new, empty capture directory";
    const auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),path);
    auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.omitted,0);
    MapModels models;
    models.roots = QStringList{dir.absolutePath()};
    models.refresh(draft,scene.points);
    ASSERT_TRUE(models.animatedSprites);
    int modelCount = 0;
    for (const auto& p : std::as_const(scene.points))
        if (models.get(p.entity)) ++modelCount;
    ASSERT_GE(modelCount,2048);
    ASSERT_EQ(models.spriteCount(),modelCount);
    EditorMaterials materials;
    materials.setCacheOptions(128,false,true);
    ASSERT_TRUE(materials.load({dir.filePath("lagoon.wad"),dir.filePath("motion.wad")}).isEmpty());
    QHash<QString,int> used;
    QList<int> train, lift;
    const bool fleet = QFileInfo(path).fileName().startsWith("fleet");
    std::array<QList<int>,15> trains, lifts;
    int signs = 0, fronts = 0, backs = 0;
    int water = -1;
    for (int i=0; i<scene.brushes.size(); ++i) {
        const auto& brush = scene.brushes.at(i);
        for (const auto& face : brush.faces) ++used[face.texture.toUpper()];
        if (!brush.entity) continue;
        const auto name = draft.firstValue(brush.entity,"targetname");
        if (name=="qa_rail") train << i;
        if (name=="qa_lift") lift << i;
        if (name=="qa_pool") water = i;
        if (name.startsWith("qa_sign")) ++signs;
        if (name.startsWith("qa_flash")) ++fronts;
        if (name.startsWith("qa_back")) ++backs;
        if (name.startsWith("qa_rail_") || name.startsWith("qa_lift_")) {
            const int slot = name.mid(8).toInt()-1;
            ASSERT_GE(slot,0);
            ASSERT_LT(slot,15);
            (name.startsWith("qa_rail_") ? trains : lifts)[slot] << i;
        }
    }
    ASSERT_EQ(signs,fleet ? 16 : 1);
    ASSERT_EQ(fronts,signs);
    ASSERT_EQ(backs,signs);
    if (fleet) for (int j=0;j<15;++j) {
        ASSERT_EQ(trains[j].size(),6);
        ASSERT_EQ(lifts[j].size(),1);
    }
    ASSERT_FALSE(train.isEmpty());
    ASSERT_FALSE(lift.isEmpty());
    ASSERT_GE(water,0);
    for (int i=0; i<10; ++i) {
        ++used[QString("!WAVE%1").arg(i)];
        ++used[QString("+%1BELT").arg(i)];
    }
    materials.updateUsed(used);
    ASSERT_TRUE(materials.unavailableUsedTextures().isEmpty());
    const auto& textures = materials.renderImages();
    const auto originals = scene.brushes;
    auto move = [&](const QList<int>& indices,QVector3D delta) {
        for (int i : indices) {
            auto& brush = scene.brushes[i];
            brush = originals.at(i);
            brush.low += delta;
            brush.high += delta;
            for (auto& face : brush.faces) {
                for (auto& p : face.vertices) p += delta;
                face.distance += QVector3D::dotProduct(face.inward,delta);
                face.shift -= QPointF(QVector3D::dotProduct(face.u,delta),QVector3D::dotProduct(face.v,delta));
            }
        }
    };
    EditorCamera camera;
    camera.models = &models;
    camera.modelDistance = 0;
    camera.farClip = 32768;
    camera.focalRatio = .5f/std::tan(qDegreesToRadians(36.5f));
    camera.filter = camera.largeCache = camera.entityOpacity = camera.profile = true;
    camera.transparentToolTextures = true;
    // Leave whole-scene caching off for live geometry and animated materials.
    WalkGpu gpu;
    gpu.setDisplayBlending(true);
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{1920,1080},textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    camera.eye = {-16,0,64};
    camera.yaw = camera.pitch = 0;
    camera.animationFrame = 0;
    const auto base = draw();
    ASSERT_TRUE(gpu.isVulkan());
    ASSERT_FALSE(base.isNull());
    qInfo() << gpu.device() << scene.brushes.size() << "brushes" << modelCount << "MDLs and sprites";
    ASSERT_TRUE(base.save(out.filePath("start.png")));
    // Isolate each effect at the same eye and animation time.
    move(train,{0,96,0});
    EXPECT_NE(draw(),base);
    move(train,{});
    move(lift,{0,0,48});
    EXPECT_NE(draw(),base);
    move(lift,{});
    if (fleet) {
        for (const auto& group : trains) move(group,{0,20,0});
        EXPECT_NE(draw(),base);
        for (const auto& group : trains) move(group,{});
        for (const auto& group : lifts) move(group,{0,0,20});
        EXPECT_NE(draw(),base);
        for (const auto& group : lifts) move(group,{});
    }
    for (auto& face : scene.brushes[water].faces) face.texture = "!WAVE4";
    EXPECT_NE(draw(),base);
    scene.brushes[water] = originals.at(water);
    camera.animationFrame = 1;
    EXPECT_NE(draw(),base);
    camera.animationFrame = 10; // Same belt phase, opposite panel opacity.
    EXPECT_NE(draw(),base);
    camera.animationFrame = 0;
    EXPECT_EQ(draw(),base);
    QFile csv(out.filePath("frames.csv"));
    ASSERT_TRUE(csv.open(QIODevice::NewOnly | QIODevice::WriteOnly));
    QTextStream stream(&csv);
    const int cycles = std::max(1,qEnvironmentVariableIntValue("GAMS_ANIMATED_CYCLES"));
    ASSERT_LE(cycles,10000);
    stream << "step,ns,visible,triangles,model_bytes,world_bytes,read_bytes,draws,hash";
    if (cycles>1) stream << ",record_us,finish_us,texture_uploads,texture_cache,models,overlays";
    stream << '\n';
    for (int i=0; i<180*cycles; ++i) {
        QElapsedTimer clock;
        clock.start();
        // Repeat exactly the same camera path while animation time keeps advancing.
        const float t = qDegreesToRadians(float((i%180)*2));
        camera.eye = {-16+40*std::sin(t),32*std::sin(2*t),64+8*std::sin(t)};
        camera.yaw = 12*std::sin(t);
        camera.pitch = 4*std::sin(2*t);
        camera.modelSeconds = camera.spriteSeconds = i/30.;
        camera.animationFrame = i/3;
        move(train,{0,96*(1-std::cos(t)),0});
        move(lift,{0,0,24*(1-std::cos(2*t))});
        if (fleet) for (int j=0;j<15;++j) {
            const float phase = qDegreesToRadians(24.f*j);
            move(trains[j],{0,10*(1-std::cos(t+phase)),0});
            move(lifts[j],{0,0,10*(1-std::cos(2*t+phase))});
        }
        for (auto& face : scene.brushes[water].faces)
            face.texture = QString("!WAVE%1").arg(camera.animationFrame%10);
        const auto image = draw();
        const auto ns = clock.nsecsElapsed();
        ASSERT_FALSE(image.isNull());
        ASSERT_TRUE(gpu.isVulkan());
        const auto stats = gpu.stats();
        ASSERT_GT(stats.visibleModels,0);
        stream << i << ',' << ns << ',' << stats.visibleModels << ',' << stats.triangles << ','
               << stats.modelBytes << ',' << stats.geometryBytes << ',' << stats.readbackBytes << ','
               << stats.draws << ',' << qHashBits(image.constBits(),image.sizeInBytes(),0);
        if (cycles>1) stream << ',' << qRound64(stats.recordMs*1000) << ',' << qRound64(stats.finishMs*1000)
                             << ',' << stats.textureUploads << ',' << stats.textureCache
                             << ',' << stats.modelDraws << ',' << stats.overlayDraws;
        stream << '\n';
        if (i<180 && i%45==0) ASSERT_TRUE(image.save(out.filePath(QString("step%1.png").arg(i))));
        if (i%180==179) stream.flush();
    }
}

TEST(ViewPerformance, VulkanAnimatedEndurance) {
    const QDir root(qEnvironmentVariable("GAMS_ENDURANCE_ASSETS"));
    const int seconds = qEnvironmentVariableIntValue("GAMS_ENDURANCE_SECONDS");
    const int cycles = qEnvironmentVariableIntValue("GAMS_ENDURANCE_CYCLES");
    if (seconds<=0 && cycles<=0) GTEST_SKIP() << "Opt-in synthetic animated endurance run";
    ASSERT_EQ(QGuiApplication::platformName(),"windows");
    constexpr int fans = 8192, sprites = 32768, period = 192;
    BrushScene scene;
    for (int i=0; i<fans+sprites; ++i) {
        const bool sprite = i>=fans;
        const int j = sprite ? i-fans : i;
        const float x = (sprite ? 1380 : 1480) + 55*(j/8192);
        const float y = (j%128-63.5f)*14;
        const float z = ((j/128)%64-31.5f)*15;
        scene.points.append(ScenePoint{i+1,{x,y,z},sprite ? "env_sprite" : "cycler",
                                       sprite ? (j%3 ? 2 : 5) : 0, sprite ? 75+j%181 : 255});
    }
    MapModels models;
    models.refreshBsp(root.filePath("synthetic.bsp"),scene.points,{},[&](int id,const char* key) -> QString {
        const bool sprite = id>fans;
        const int j = id-1-(sprite ? fans : 0);
        if (!std::strcmp(key,"model")) return sprite ? QString("s%1.spr").arg(j%48)
                                                      : QString("m%1.mdl").arg(j%24);
        if (!std::strcmp(key,"scale")) return sprite ? "0.18" : "0.24";
        if (!std::strcmp(key,"framerate")) return QString::number(12+j%24);
        if (!std::strcmp(key,"angle")) return QString::number(j%91);
        if (!std::strcmp(key,"skin")) return QString::number((j/24)%2);
        return {};
    });
    for (int i=1; i<=fans; ++i) ASSERT_TRUE(models.get(i));
    for (int i=fans+1; i<=fans+sprites; ++i) ASSERT_TRUE(models.sprite(i));
    ASSERT_TRUE(models.animatedSprites);
    EditorCamera camera;
    camera.models = &models;
    camera.modelDistance = 0;
    camera.largeCache = camera.entityOpacity = camera.profile = true;
    const QSize size(1920,1080);
    QWindow host;
    const bool direct = qEnvironmentVariableIsSet("GAMS_ENDURANCE_DIRECT");
    const auto measure = qEnvironmentVariable("GAMS_ENDURANCE_MEASURE");
    const bool framesOnly = measure == "frames";
    const bool picksOnly = measure == "picks";
    ASSERT_TRUE(measure.isEmpty() || framesOnly || picksOnly);
    const bool compare = measure.isEmpty() && !direct && qEnvironmentVariableIsSet("GAMS_ENDURANCE_COMPARE");
    const bool exact = measure.isEmpty() && !direct && cycles>0 && qEnvironmentVariableIsSet("GAMS_ENDURANCE_EXACT");
    WalkGpu unbatched;
    unbatched.setDisplayBlending(true);
    if (direct) {
        host.setFlags(Qt::Window | Qt::FramelessWindowHint);
        host.resize(size);
        host.show();
        ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
        ASSERT_EQ(host.size()*host.devicePixelRatio(),size);
    }
    WalkGpu gpu;
    gpu.setDisplayBlending(true);
    if (direct) gpu.configurePresentation(&host,QRect(QPoint(),host.size()));
    QElapsedTimer timer;
    timer.start();
    qint64 prev = 0;
    int fallbacks = 0;
    QImage reference;
    for (int n=0; cycles>0 ? n<qint64(cycles)*period : timer.elapsed()<qint64(seconds)*1000; ++n) {
        const int step = n%period;
        if (direct) QCoreApplication::processEvents();
        camera.modelSeconds = camera.spriteSeconds = (step+1)/48.;
        camera.pitch = 0;
        camera.yaw = step<64 ? 0 : 21*std::sin((step-64)*M_PI/64);
        camera.eye = {float(100*std::sin(step*M_PI/96)),float(36*std::sin(step*M_PI/32)),0};
        const auto start = timer.nsecsElapsed();
        const auto image = renderMapGpu(gpu,scene,camera,size,{},fans+24577,-1,{},{},RenderStyle::Textured,true);
        const auto end = timer.nsecsElapsed();
        ASSERT_TRUE(gpu.isVulkan());
        const auto stats = gpu.stats();
        if (!n) qInfo() << "endurance" << gpu.device() << stats.size << stats.triangles;
        if (direct) ASSERT_TRUE(gpu.presented());
        else ASSERT_EQ(image.size(),size);
        if (stats.readbackBytes != (direct ? 0 : 4*size.width()*size.height())) ++fallbacks;
        if (measure.isEmpty() && !direct && !step) {
            if (n) EXPECT_EQ(image,reference);
            else reference = image;
        }
        qint64 pickNs = -1;
        int hit = -2;
        // Keep the timed soak free of artificial pauses from CPU hit tests
        // and full-frame hashing. Fixed-length runs collect those separately.
        if (!framesOnly && cycles>0 && !(step%12)) {
            const auto before = timer.nsecsElapsed();
            hit = pickMapPoint(scene,camera,size,{960+step%23,540},{},0,RenderStyle::Textured);
            pickNs = timer.nsecsElapsed()-before;
        }
        if (measure.isEmpty() && cycles>0 && !direct && !(step%32))
            qInfo("image,%d,%s",n,QCryptographicHash::hash(
                QByteArrayView(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes()),
                QCryptographicHash::Sha256).toHex().constData());
        if (exact && n<period) {
            auto original = camera;
            original.batchTextures = false;
            const auto check = renderMapGpu(unbatched,scene,original,size,{},fans+24577,-1,{},{},RenderStyle::Textured,true);
            ASSERT_TRUE(unbatched.isVulkan());
            ASSERT_EQ(unbatched.stats().triangles,stats.triangles);
            ASSERT_EQ(unbatched.stats().visibleModels,stats.visibleModels);
            ASSERT_EQ(check,image) << "Animation step " << n;
        }
        if (compare && n<period && !(step%32)) {
            // Requesting IDs forces software sprite blending over the same MDL depth.
            QImage ids;
            camera.pointIds = &ids;
            const auto cpu = renderMapGpu(gpu,scene,camera,size,{},fans+24577,-1,{},{},RenderStyle::Textured,true);
            camera.pointIds = nullptr;
            ASSERT_EQ(cpu.size(),size);
            ASSERT_EQ(ids.size(),size);
            EXPECT_EQ(pickMapPoint(scene,camera,size,{960,540},{},0,RenderStyle::Textured),
                      int(ids.pixel(960,540))-1);
            qint64 total = 0;
            int peak = 0, above = 0;
            for (int y=0; y<size.height(); ++y) {
                const auto* a = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                const auto* b = reinterpret_cast<const QRgb*>(cpu.constScanLine(y));
                for (int x=0; x<size.width(); ++x) {
                    const int r = std::abs(qRed(a[x])-qRed(b[x]));
                    const int g = std::abs(qGreen(a[x])-qGreen(b[x]));
                    const int blue = std::abs(qBlue(a[x])-qBlue(b[x]));
                    const int largest = std::max({r,g,blue});
                    total += r+g+blue;
                    peak = std::max(peak,largest);
                    above += largest > 5;
                }
            }
            const auto mean = double(total)/(3*size.width()*size.height());
            qInfo("color,%d,%.6f,%d,%d",step,mean,peak,above);
            EXPECT_LT(mean,2.);
        }
        qInfo("frame,%d,%lld,%lld,%lld,%lld,%d,%lld,%lld,%lld,%d,%d,%d,%d,%d,%d,%.4f,%.4f,%.4f",
              n,end,end-start,n ? end-prev : 0,pickNs,hit,stats.heapUsage,stats.textureCache,
              stats.readbackBytes,stats.textures,stats.textureUploads,stats.visibleModels,stats.modelDraws,
              stats.overlayDraws,stats.triangles,stats.recordMs,stats.finishMs,stats.gpuMs);
        prev = end;
    }
    EXPECT_EQ(fallbacks,0);
}

TEST(ViewPerformance, VulkanAnimatedCrowd) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    const bool stress = qEnvironmentVariableIsSet("GAMS_ANIMATED_STRESS");
    const bool selectSprite = stress && qEnvironmentVariableIsSet("GAMS_ANIMATED_SELECTION");
    QTemporaryDir root;
    for (int i=0; i<12; ++i) {
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"),
                                root.filePath(QString("s%1.spr").arg(i))));
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                                root.filePath(QString("m%1.mdl").arg(i))));
    }
    struct Case { const char* name; int fans, sprites, variants, run; };
    const QList<Case> scenarios = selectSprite ? QList<Case>{{"selected",1024,8192,8,2}} : stress ? QList<Case>{
        {"sprites",0,16384,8,1}, {"models",4096,0,8,1}, {"pairs",4096,0,8,2},
        {"mixed",4096,12288,12,1}, {"shared",4096,8192,1,1}
    } : QList<Case>{{"pairs",32,64,8,2},{"overflow",24,72,12,1}};
    for (const auto& config : scenarios) {
        SCOPED_TRACE(config.name);
        BrushScene scene;
        for (int i=0; i<config.fans+config.sprites; ++i) {
            const bool sprite = i >= config.fans;
            const int j = sprite ? i-config.fans : i;
            const int columns = stress ? 80 : 8;
            const int rows = stress ? 46 : 5;
            const float x = 1280 + 64*(j/(columns*rows)) - (sprite ? 160 : 0);
            const float y = (j%columns-(columns-1)*.5f)*(stress ? 20 : 180);
            const float z = ((j/columns)%rows-(rows-1)*.5f)*(stress ? 18 : 145);
            scene.points.append(ScenePoint{i+1,{x,y,z},sprite ? "env_sprite" : "cycler",
                                           sprite ? (j%3 ? 2 : 5) : 0, sprite ? 80+j%175 : 255});
        }
        MapModels models;
        models.refreshBsp(root.filePath("crowd.bsp"),scene.points,{},[&](int id,const char* key) -> QString {
            const bool sprite = id>config.fans;
            const int j = id-1-(sprite ? config.fans : 0);
            if (!std::strcmp(key,"model")) return sprite ? QString("s%1.spr").arg(j%config.variants)
                : QString("m%1.mdl").arg(j/config.run%config.variants);
            if (!std::strcmp(key,"scale")) return stress ? (sprite ? "0.48" : "0.32") : "2.4";
            if (!std::strcmp(key,"framerate")) return QString::number(4+j%config.variants);
            if (!std::strcmp(key,"angle")) return QString::number(j%47);
            return {};
        });
        if (config.sprites) ASSERT_TRUE(models.animatedSprites);
        if (config.fans) {
            ASSERT_TRUE(models.get(1));
            ASSERT_GT(models.get(1)->mesh->sequences.first().frames,1);
        }
        EditorCamera camera;
        camera.models = &models;
        camera.yaw = camera.pitch = 0;
        camera.modelDistance = 0;
        camera.largeCache = camera.entityOpacity = camera.profile = true;
        const QSize size = stress ? QSize(1920,1080) : QSize(640,360);
        QWindow host;
        WalkGpu gpu;
        gpu.setDisplayBlending(true);
        // First sprite in the farthest row, drawn before the other two planes.
        const int selected = selectSprite ? config.fans+2*80*46+1 : (config.fans ? 3 : -1);
        const auto draw = [&] {
            return renderMapGpu(gpu,scene,camera,size,{},selected,-1,{},{},RenderStyle::Textured,true);
        };
        QImage first;
        for (int i=0; i<(stress ? 120 : 4); ++i) {
            camera.modelSeconds = camera.spriteSeconds = stress ? (i+1)/60. : 1./60 + i*.13;
            camera.eye.setY(12*std::sin(i*.1));
            QElapsedTimer clock;
            clock.start();
            const auto image = draw();
            const auto ns = clock.nsecsElapsed();
            ASSERT_FALSE(image.isNull());
            ASSERT_TRUE(gpu.isVulkan());
            const auto stats = gpu.stats();
            ASSERT_EQ(stats.visibleModels,config.fans);
            ASSERT_EQ(stats.readbackBytes,4*size.width()*size.height());
            if (!i) {
                first = image;
                if (stress) qInfo() << config.name << gpu.device() << stats.triangles;
            }
            if (!stress) {
                EXPECT_LE(stats.overlayDraws,(config.sprites+7)/8);
                EXPECT_LE(stats.pipelines,3);
                camera.batchTextures = false;
                EXPECT_EQ(draw(),image);
                camera.batchTextures = true;
                gpu.setDisplayBlending(false);
                const auto exact = draw();
                camera.batchTextures = false;
                EXPECT_EQ(draw(),exact);
                camera.batchTextures = true;
                gpu.setDisplayBlending(true);
                continue;
            }
            if (i%30 == 0)
                qInfo("crowd_hash %s %d %s",config.name,i,QCryptographicHash::hash(
                    QByteArrayView(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes()),
                    QCryptographicHash::Sha256).toHex().constData());
            if (i >= 20) {
                clock.restart();
                const int hit = pickMapPoint(scene,camera,size,{size.width()/2+i%13,size.height()/2},
                                             {},0,RenderStyle::Textured);
                const auto pickNs = clock.nsecsElapsed();
                qInfo("crowd %s %d %lld %lld %d %d %d %d %d %.4f %.4f %.4f",config.name,i,ns,pickNs,
                      hit,stats.modelDraws,stats.overlayDraws,stats.pipelines,stats.textureUploads,
                      stats.recordMs,stats.finishMs,stats.gpuMs);
            }
        }
        camera.modelSeconds = camera.spriteSeconds = 1./60;
        camera.eye = {};
        EXPECT_EQ(draw(),first);
        if (selectSprite) {
            // Requesting an ID image forces the original software sprite compositor.
            QImage ids;
            camera.pointIds = &ids;
            const auto reference = draw();
            ASSERT_EQ(reference.size(),size);
            int peak = 0;
            qint64 error = 0;
            for (int y=0; y<size.height(); ++y) {
                for (int x=0; x<size.width(); ++x) {
                    const auto a = first.pixel(x,y), b = reference.pixel(x,y);
                    for (auto delta : {qRed(a)-qRed(b),qGreen(a)-qGreen(b),qBlue(a)-qBlue(b)}) {
                        peak = std::max(peak,std::abs(delta));
                        error += std::abs(delta);
                    }
                }
            }
            const double mean = double(error)/(3*size.width()*size.height());
            qInfo("crowd_color mean=%.6f peak=%d",mean,peak);
            EXPECT_LT(mean,1.);
            EXPECT_LE(peak,5);
            camera.pointIds = nullptr;
        }
        if (stress && qEnvironmentVariableIsSet("GAMS_ANIMATED_DIRECT")) {
            host.resize(960,540);
            host.show();
            ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
            gpu.configurePresentation(&host,QRect(QPoint(),host.size()));
            const auto pixels = host.size()*host.devicePixelRatio();
            for (int i=0; i<32; ++i) {
                QCoreApplication::processEvents();
                camera.modelSeconds = camera.spriteSeconds = (i+1)/60.;
                camera.eye.setY(12*std::sin(i*.1));
                renderMapGpu(gpu,scene,camera,pixels,{},selected,-1,{},{},RenderStyle::Textured,true);
                ASSERT_TRUE(gpu.presented());
                EXPECT_EQ(gpu.lastReadbackBytes(),0);
                EXPECT_EQ(gpu.stats().visibleModels,config.fans);
            }
            gpu.configurePresentation(nullptr);
            camera.modelSeconds = camera.spriteSeconds = 1./60;
            camera.eye = {};
            EXPECT_EQ(draw(),first);
        }
    }
}
TEST(ViewPerformance, Round11DisjointSpritesKeepOrderAndShareOverlayDraw) {
    QTemporaryDir root;
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/spr/beacon.spr"), root.filePath("signal.spr")));
    auto doc = MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "env_sprite" "origin" "200 80 0" "model" "signal.spr" "framerate" "5"}
        {"classname" "env_sprite" "origin" "200 -80 0" "model" "signal.spr" "framerate" "5"})");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),root.filePath("sprite.map"));
    auto scene = BrushScene::build(draft);
    MapModels models;
    models.refresh(draft,scene.points);
    ASSERT_TRUE(models.sprite(draft.entityIdAt(1)));
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.models = &models;
    camera.largeCache = camera.entityOpacity = camera.transparentToolTextures = true;
    WalkGpu gpu;
    const QSize size(640,360);
    for (auto t : {0.,.3,0.}) {
        camera.spriteSeconds = t;
        const auto frame = renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Shaded,false);
        EXPECT_EQ(frame,renderMap(scene,camera,size,{},-1,-1));
        EXPECT_EQ(gpu.stats().overlayDraws,1);
    }
}
TEST(ViewPerformance, VulkanInteractiveColorReadbackBatchesOverlappingMarkers) {
    BrushScene scene;
    for (int i=0;i<32;++i)
        scene.points.append(ScenePoint{23+i,{140.f-2*i,0,0},"env_sprite",5,105+i});
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.largeCache = camera.entityOpacity = camera.transparentToolTextures = camera.profile = true;
    WalkGpu gpu;
    const QSize size(320,180);
    auto draw = [&] { return renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Textured,false); };
    const auto reference = draw();
    ASSERT_FALSE(reference.isNull());
    const auto bindings = gpu.stats().pipelines;
    ASSERT_GT(bindings,20);
    gpu.setDisplayBlending(true);
    const auto blended = draw();
    ASSERT_FALSE(blended.isNull());
    EXPECT_FALSE(gpu.presented());
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*4);
    EXPECT_LT(gpu.stats().pipelines,5);
    EXPECT_EQ(gpu.stats().overlayDraws,1);
    const auto center = size.width()/2;
    for (int x=0;x<size.width();++x) {
        const auto a=reference.pixelColor(x,size.height()/2), b=blended.pixelColor(x,size.height()/2);
        EXPECT_NEAR(a.red(),b.red(),3);
        EXPECT_NEAR(a.green(),b.green(),3);
        EXPECT_NEAR(a.blue(),b.blue(),3);
    }
    QImage ids;
    camera.pointIds = &ids;
    ASSERT_FALSE(draw().isNull());
    EXPECT_EQ(ids.pixel(center,size.height()/2),55u);
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*8);
    camera.pointIds = nullptr;
    gpu.setDisplayBlending(false);
    EXPECT_EQ(reference,draw());
}

TEST(ViewPerformance, TranslucentMarkerStaysInOrderedGpuLayersUntilPicking) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{23,{120,0,0},"env_sprite",5,100});
    scene.points.append(ScenePoint{44,{70,0,0},"cycler_sprite",5,200});
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.largeCache = camera.entityOpacity = camera.transparentToolTextures = true;
    WalkGpu gpu;
    const QSize size(320,180);
    auto draw = [&] { return renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Textured,false); };
    const auto blended = draw();
    ASSERT_FALSE(blended.isNull());
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*4);
    QImage ids;
    camera.pointIds = &ids;
    auto picked = draw();
    ASSERT_FALSE(picked.isNull());
    EXPECT_EQ(ids.pixel(160,90),45u);
    EXPECT_EQ(blended.pixel(160,90),picked.pixel(160,90));
    EXPECT_NE(blended.pixel(160,90),pointMarkerColors[0]);
    // No opaque model ID plane exists here. The CPU writes the marker ID.
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*8);
}
TEST(ViewPerformance, VulkanStaticMaterialReplacementRetiresStaleImages) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP();
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({32,-12,-12},{36,12,12},"A"));
    const auto scene = BrushScene::build(draft);
    EditorCamera camera;
    camera.cacheStaticBrushes = camera.largeCache = true;
    camera.yaw = camera.pitch = 0;
    WalkGpu gpu;
    QHash<QString,QImage> images;
    auto draw = [&] {
        return renderMapGpu(gpu,scene,camera,{96,64},images,-1,-1,{},{},RenderStyle::Textured,false);
    };
    for (int i = 0; i < 8; ++i) {
        QImage pixels(128,128,QImage::Format_ARGB32);
        const QColor color(i%2 ? Qt::green : Qt::red);
        pixels.fill(color);
        images.insert("A",pixels);
        auto frame = draw();
        ASSERT_FALSE(frame.isNull());
        ASSERT_GT(gpu.staticBufferBytes(),0);
        EXPECT_EQ(frame.pixelColor(48,32),color);
        EXPECT_EQ(gpu.textureStats().live,2u); // current image and white fallback
        auto uploads = gpu.textureStats().uploads;
        images.insert("unused",QImage());
        EXPECT_EQ(draw(),frame);
        EXPECT_EQ(gpu.textureStats().uploads,uploads);
        images.remove("unused");
    }
}
TEST(ViewPerformance, VulkanAllocatesReadbackOnlyWhenNeeded) {
    WalkGpu gpu(BrushApi::Vulkan);
    const QSize size(80,64);
    QImage output;
    QList<float> depth;
    ASSERT_TRUE(gpu.begin(size,.5f,false,false));
    ASSERT_TRUE(gpu.resolve(output,depth));
    EXPECT_EQ(output.size(),size);
    EXPECT_EQ(gpu.lastReadbackBytes(),80*64*4);
    QImage invalid(12,13,QImage::Format_RGB32);
    ASSERT_TRUE(gpu.begin(size,.5f,false,false));
    EXPECT_FALSE(gpu.resolve(invalid,depth));
}
TEST(ViewPerformance, SceneSharesEqualNamesAndPreservesCase) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({0,0,0},{12,12,12},"STONE"));
    ASSERT_TRUE(draft.addBox({32,0,0},{44,12,12},"stone"));
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),2);
    const auto& upper = scene.brushes[0].faces;
    const auto& lower = scene.brushes[1].faces;
    ASSERT_EQ(upper.size(),6);
    ASSERT_EQ(lower.size(),6);
    EXPECT_EQ(upper[0].texture,QStringLiteral("STONE"));
    EXPECT_EQ(lower[0].texture,QStringLiteral("stone"));
    for (const auto& face : upper)
        EXPECT_TRUE(face.texture.isSharedWith(upper[0].texture));
}
TEST(ViewPerformance, MapPixelsMatchPaletteAndSurviveMapReplacement) {
    for (const auto size : {QSize(7,3),QSize(129,129),QSize(256,32)}) {
        QImage src(size,QImage::Format_Indexed8);
        for (int i=0; i<256; ++i) src.setColor(i,qRgba(i,255-i,i/2,i==255 ? 0 : 255));
        for (int y=0; y<size.height(); ++y)
            for (int x=0; x<size.width(); ++x) src.scanLine(y)[x] = uchar(x+y);
        const auto reference = src.convertToFormat(QImage::Format_ARGB32);
        auto pixels = mapMemory::renderPixels(src);
        src = {};
        QImage retained = pixels;
        pixels.fill(Qt::blue);
        pixels = {};
        EXPECT_EQ(retained,reference);
    }
    EXPECT_TRUE(mapMemory::renderPixels({}).isNull());
}
TEST(ViewPerformance, ReplacementCoalescesWithoutPostponingClosingWindows) {
    using mapMemory::Release;
    const auto first = mapMemory::reclaimDelay(Release::Replace,-1);
    EXPECT_GT(first,500);
    EXPECT_EQ(mapMemory::reclaimDelay(Release::Replace,600),first);
    EXPECT_LT(mapMemory::reclaimDelay(Release::Close,600),100);
    EXPECT_EQ(mapMemory::reclaimDelay(Release::Replace,20),20);
}
TEST(ViewPerformance, HeapReclamationSkipsSmallGapsAndInvalidCounters) {
    constexpr quint64 mib = 1024 * 1024;
    EXPECT_FALSE(mapMemory::worthReclaiming(32*mib,64*mib));
    EXPECT_FALSE(mapMemory::worthReclaiming(128*mib,128*mib));
    EXPECT_FALSE(mapMemory::worthReclaiming(128*mib,65*mib));
    EXPECT_TRUE(mapMemory::worthReclaiming(128*mib,64*mib));
}
TEST(ViewPerformance, PerspectiveFlightFollowsRefreshAndRenderingLimits) {
    EXPECT_DOUBLE_EQ(ViewPacing::flightInterval(0,0),1000./60);
    EXPECT_DOUBLE_EQ(ViewPacing::flightInterval(119.88,0),1000./119.88);
    EXPECT_DOUBLE_EQ(ViewPacing::flightInterval(360,0),1000./240);
    EXPECT_DOUBLE_EQ(ViewPacing::flightInterval(144,60),17.);
    EXPECT_DOUBLE_EQ(ViewPacing::flightInterval(144,30),34.);
    EXPECT_LT(ViewPacing::flightInterval(144,5),100.);
}

TEST(ViewPerformance, PerspectiveFlightDistanceIsIndependentOfFrameTiming) {
    for (double step : {4., 1000./119.88, 16., 34., 97.}) {
        double distance = 0;
        for (double t=0;t<1000;t+=step)
            distance += ViewPacing::flightDistance(t,std::min(step,1000.-t),1000,500);
        EXPECT_NEAR(distance,750.,1.e-8);
    }
    EXPECT_DOUBLE_EQ(ViewPacing::flightDistance(0,8.5,1000,0),8.5);
    EXPECT_DOUBLE_EQ(ViewPacing::flightDistance(0,8.5,0,500),0.);
}

TEST(ViewPerformance, AnimatedViewportHonoursLimitsWithoutThrottlingVulkanCrowds) {
    EXPECT_LE(ViewPacing::animationInterval(true,true,true,0),16);
    EXPECT_LE(ViewPacing::animationInterval(true,false,true,0),16);
    EXPECT_GE(ViewPacing::animationInterval(true,true,true,30),34);
    EXPECT_GE(ViewPacing::animationInterval(true,false,true,5),200);
    EXPECT_EQ(ViewPacing::animationInterval(true,true,false,0),33);
    EXPECT_EQ(ViewPacing::animationInterval(true,false,false,0),100);
    EXPECT_EQ(ViewPacing::animationInterval(false,true,true,0),33);
    EXPECT_EQ(ViewPacing::animationInterval(false,false,true,0),100);
}

TEST(ViewPerformance, MotionPacingLeavesSinglesAndSlowFramesAlone) {
    ViewPacing pacing;
    pacing.rendered(1.8);
    EXPECT_EQ(pacing.delay(250,8.33,3.5),0);
    EXPECT_EQ(pacing.delay(8.3,8.33,6),0);
    EXPECT_EQ(pacing.delay(8.4,8.33,3.5),3);
    EXPECT_EQ(pacing.delay(8.4,8.33,4.5),3);
    EXPECT_EQ(pacing.delay(8.3,8.33,6),0);
    EXPECT_EQ(pacing.delay(8.3,8.33,4.5),0);
    EXPECT_EQ(pacing.delay(8.3,8.33,.2),0);
    EXPECT_EQ(pacing.delay(2.,8.33,3.5),0);
    EXPECT_EQ(pacing.delay(8.3,0,0),0);
    pacing.reset();
    EXPECT_EQ(pacing.delay(8.3,8.33,3.5),0);
    pacing.rendered(7);
    EXPECT_EQ(pacing.delay(8.3,8.33,3.5),0);
}
TEST(ViewPerformance, MotionPacingDoesNotAlternateOnTimerJitter) {
    ViewPacing pacing;
    pacing.rendered(1.8);
    EXPECT_EQ(pacing.delay(8.33,8.33,4.9),0);
    for (int i = 0; i < 12; ++i) {
        EXPECT_EQ(pacing.delay(9.43,8.33,4.1),0);
        EXPECT_EQ(pacing.delay(7.23,8.33,5.2),0);
    }
    // Genuine phase drift should still move us beyond the compositor deadline.
    for (int i = 0; i < 12; ++i) pacing.delay(8.33,8.33,3.3);
    EXPECT_GT(pacing.delay(8.33,8.33,3.3),0);
    for (int i = 0; i < 12; ++i) pacing.delay(8.33,8.33,5.3);
    EXPECT_EQ(pacing.delay(8.33,8.33,5.3),0);
}
TEST(ViewPerformance, MotionPacingRejectsTransientCostSpikesAtTheBoundary) {
    ViewPacing pacing;
    pacing.rendered(1.65);
    // A sustained 120 Hz sweep with one expensive UI callback must not
    // change presentation phase on every eighth input.
    for (int i = 0; i < 80; ++i) {
        pacing.rendered(i % 8 == 7 ? 6.7 : 1.65);
        EXPECT_EQ(pacing.delay(8.333,8.334,4.62),0);
    }
    EXPECT_EQ(pacing.delay(250,8.334,3.1),0);
    for (int i = 0; i < 3; ++i) pacing.rendered(7.);
    EXPECT_EQ(pacing.delay(8.333,8.334,3.1),0);
}
TEST(ViewPerformance, FasterFrameDoesNotSwitchDeadlinesDuringOneGesture) {
    ViewPacing pacing;
    pacing.rendered(1.9);
    ASSERT_GT(pacing.delay(8.33,8.33,3.5),0);
    // A cheaper batch changes the CPU measurement, while the compositor
    // deadline still falls inside the input jitter band.
    for (int i = 0; i < 80; ++i) {
        pacing.rendered(i % 16 < 8 ? 1.1 : 1.9);
        EXPECT_GT(pacing.delay(8.33,8.33,4.1),0);
    }
    EXPECT_EQ(pacing.delay(8.33,8.33,6.1),0);
    EXPECT_EQ(pacing.delay(250,8.33,3.5),0);
}
TEST(ViewPerformance, PacingKeepsTheLateSideThroughSubMillisecondDrift) {
    ViewPacing pacing;
    pacing.rendered(1.3);
    ASSERT_GT(pacing.delay(8.33,8.33,3.4),0); // Establish the late side.
    for (int i = 0; i < 48; ++i)
        EXPECT_GT(pacing.delay(8.33,8.33,4.75),0);
    EXPECT_EQ(pacing.delay(8.33,8.33,4.3),4);
    EXPECT_EQ(pacing.delay(8.33,8.33,6.3),0);
    EXPECT_EQ(pacing.delay(250,8.33,3.5),0);
}
TEST(ViewPerformance, SustainedRefreshDriftEventuallyRecoversTheEarlierFrame) {
    ViewPacing pacing;
    pacing.rendered(1.35);
    ASSERT_GT(pacing.delay(8.33,8.33,3.5),0);
    // Replay a 120 Hz gesture slipping about 0.15 ms per second against
    // the desktop. After persistent headroom we can stop deferring.
    for (int i = 0; i < 800; ++i)
        pacing.delay(8.33,8.33,3.5 + .00125*i + (i%2 ? .35 : -.35));
    EXPECT_EQ(pacing.delay(8.33,8.33,4.5),0);
    EXPECT_GT(pacing.delay(8.33,8.33,2.9),0);
}
TEST(ViewPerformance, PacingDoesNotSwitchRefreshForOneDelayedInput) {
    ViewPacing pacing;
    pacing.rendered(1.45);
    // A late input followed by its short neighbour still spans two refreshes.
    // Changing the target on both steps would repeat one picture and skip another.
    for (int i = 0; i < 8; ++i) EXPECT_EQ(pacing.delay(8.33,8.33,4.95),0);
    EXPECT_EQ(pacing.delay(9.98,8.33,3.30),0);
    EXPECT_EQ(pacing.delay(6.68,8.33,4.95),0);
    for (int i = 0; i < 12; ++i) pacing.delay(8.33,8.33,3.30);
    EXPECT_GT(pacing.delay(8.33,8.33,3.30),0);
    EXPECT_GT(pacing.delay(6.68,8.33,4.95),0);
    EXPECT_GT(pacing.delay(9.98,8.33,3.30),0);
    EXPECT_EQ(pacing.delay(100,8.33,3.30),0);
}
TEST(ViewPerformance, VulkanNearDeadlineFlushesOnlyTheEarlyPartialPaint) {
    // Consecutive events from the third extra Abyss trace. The low-priority
    // paint arrived up to 1.3 ms after the event when only 3.2 ms remained.
    ViewPacing pacing;
    pacing.rendered(1.7364);
    EXPECT_FALSE(pacing.desktopSchedule(0.,8.3345,3.5123).flushPartial);
    EXPECT_FALSE(pacing.desktopSchedule(1515.433,8.3345,3.5123).flushPartial);
    for (int i=0;i<12;++i) {
        auto safe = pacing.desktopSchedule(7.723,8.3345,3.9197);
        EXPECT_EQ(safe.ticks,0);
        auto tight = pacing.desktopSchedule(9.049,8.3345,3.2035);
        EXPECT_EQ(tight.ticks,0);
        EXPECT_TRUE(tight.flushPartial);
    }
    EXPECT_FALSE(pacing.desktopSchedule(8.33,8.3345,6.5).flushPartial);
    EXPECT_FALSE(pacing.desktopSchedule(8.33,8.3345,1.5).flushPartial);
    EXPECT_FALSE(pacing.desktopSchedule(1.,8.3345,3.2).flushPartial);
    EXPECT_FALSE(pacing.desktopSchedule(8.33,0,3.2).flushPartial);
    pacing.reset();
    pacing.rendered(7.);
    EXPECT_FALSE(pacing.desktopSchedule(8.33,8.3345,3.2).flushPartial);
}
TEST(ViewPerformance, DesktopKeepsEarlyStartWhenBothStepsHaveTime) {
    ViewPacing pacing;
    pacing.rendered(1.85);
    EXPECT_EQ(pacing.desktopDelay(250,8.334,3.90),0);
    pacing.rendered(1.89);
    EXPECT_EQ(pacing.desktopDelay(8.32,8.334,3.91),0);
    for (int i=0; i<12; ++i)
        EXPECT_EQ(pacing.desktopDelay(8.334,8.334,3.7),0);
    // Too little room even for the first frame. Reacquire the late side.
    EXPECT_EQ(pacing.desktopDelay(250,8.334,1.4),0);
    EXPECT_GT(pacing.desktopDelay(8.334,8.334,3.7),0);
    pacing.reset();
    pacing.rendered(1.85);
    EXPECT_GT(pacing.desktopDelay(8.334,8.334,3.7),0);
}
TEST(ViewPerformance, DesktopTimerKeepsTargetAcrossRecordingCostChanges) {
    ViewPacing pacing;
    for (double cost : {1.7,1.9,1.7}) {
        for (int i=0; i<10; ++i) {
            pacing.rendered(cost);
            EXPECT_EQ(pacing.desktopDelay(8.33,8.33,3.8),5);
        }
    }
    EXPECT_EQ(pacing.desktopDelay(8.33,8.33,6.1),0);
    EXPECT_EQ(pacing.desktopDelay(250,8.33,3.8),0);
    EXPECT_EQ(pacing.desktopDelay(8.33,0,3.8),0);
}
TEST(ViewPerformance, FastDesktopFramesStayLateAcrossTheLastTimerTick) {
    ViewPacing pacing;
    pacing.rendered(1.15);
    // A late gesture drifts across the one-millisecond edge. Alternating
    // immediate and delayed renders can display two inputs on one refresh.
    for (int i=0; i<8; ++i) {
        EXPECT_GT(pacing.desktopDelay(8.03,8.33,1.15),0);
        EXPECT_GT(pacing.desktopDelay(8.63,8.33,.85),0);
    }
    EXPECT_EQ(pacing.desktopDelay(250,8.33,.85),0);
    EXPECT_EQ(pacing.desktopDelay(2,8.33,.85),0);
    EXPECT_EQ(pacing.desktopDelay(8.33,0,.85),0);
    EXPECT_EQ(pacing.desktopDelay(8.33,8.33,6.5),0);
}
TEST(ViewPerformance, FastLateFramesDoNotRoundAwayTheLastTimerTick) {
    ViewPacing pacing;
    pacing.rendered(1.2);
    // With less than one tick of extra CPU work, dropping the fractional
    // part can leave a frame ready just before the current deadline.
    EXPECT_EQ(pacing.delay(8.33,8.33,3.55),4);
    EXPECT_EQ(pacing.delay(8.33,8.33,3.05),4);
    EXPECT_EQ(pacing.delay(8.33,8.33,6.1),0);
    EXPECT_EQ(pacing.delay(250.,8.33,3.55),0);
}
TEST(ViewPerformance, DirectTranslucentMarkersShareOneDrawAndKeepPicking) {
    if (QGuiApplication::platformName() != "windows") GTEST_SKIP();
    QWindow host;
    host.resize(320,180);
    host.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&host));
    const auto size = host.size() * host.devicePixelRatio();
    BrushScene scene;
    scene.points.append(ScenePoint{23,{120,0,0},"env_sprite",5,100});
    scene.points.append(ScenePoint{44,{70,0,0},"cycler_sprite",5,200});
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.largeCache = camera.entityOpacity = camera.transparentToolTextures = true;
    WalkGpu gpu;
    auto draw = [&] { return renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Textured,false); };
    const auto reference = draw();
    ASSERT_FALSE(reference.isNull());
    ASSERT_GT(gpu.stats().overlayDraws,1);
    gpu.configurePresentation(&host,QRect(QPoint(),host.size()));
    draw();
    ASSERT_TRUE(gpu.presented());
    EXPECT_EQ(gpu.lastReadbackBytes(),0);
    EXPECT_EQ(gpu.stats().overlayDraws,1);
    QImage ids;
    camera.pointIds = &ids;
    const auto picked = draw();
    EXPECT_FALSE(gpu.presented());
    const QPoint center(size.width()/2,size.height()/2);
    EXPECT_EQ(ids.pixel(center),45u);
    EXPECT_EQ(picked.pixel(center),reference.pixel(center));
    camera.pointIds = nullptr;
    draw();
    EXPECT_TRUE(gpu.presented());
    EXPECT_EQ(gpu.stats().overlayDraws,1);
}
TEST(ViewPerformance, AdjacentMarkersShareDrawsOnlyWithoutPickingAndWithMatchingTint) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP();
    BrushScene scene;
    for (int i = -2; i <= 2; ++i)
        scene.points.append(ScenePoint{23+i,{120, float(i*23), 0},"light"});
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.largeCache = true;
    WalkGpu gpu;
    const QSize size(320,180);
    auto draw = [&](int selected) {
        return renderMapGpu(gpu,scene,camera,size,{},selected,-1,{},{},RenderStyle::Textured,true);
    };
    for (int selected : {-1,23,-1}) {
        camera.pointIds = nullptr;
        const auto frame = draw(selected);
        ASSERT_FALSE(frame.isNull());
        EXPECT_EQ(gpu.stats().modelDraws, selected < 0 ? 1 : 3);
        QImage ids;
        camera.pointIds = &ids;
        EXPECT_EQ(draw(selected),frame);
        EXPECT_EQ(gpu.stats().modelDraws,5);
        ASSERT_EQ(ids.size(),size);
        EXPECT_EQ(ids.pixel(160,90),24u);
        QSet<QRgb> hits;
        for (int x=0; x<size.width(); ++x) hits.insert(ids.pixel(x,90));
        for (unsigned id=22; id<=26; ++id) EXPECT_TRUE(hits.contains(id));
    }
}

TEST(ViewPerformance, SmallOpaqueMarkerAvoidsDepthReadback) {
    if (QGuiApplication::platformName() == "offscreen") GTEST_SKIP();
    BrushScene scene;
    scene.points.append(ScenePoint{42,{120,0,0},"light"});
    EditorCamera camera;
    camera.yaw = camera.pitch = 0;
    camera.largeCache = true;
    WalkGpu gpu;
    const QSize size(320,180);
    auto draw = [&] { return renderMapGpu(gpu,scene,camera,size,{},-1,-1,{},{},RenderStyle::Textured,false); };
    const auto first = draw();
    ASSERT_FALSE(first.isNull());
    EXPECT_EQ(first.pixel(160,90),pointMarkerColors[0]);
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*4);
    QImage ids;
    camera.pointIds = &ids;
    EXPECT_EQ(draw(),first);
    EXPECT_EQ(ids.pixel(160,90),43u);
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*8);
    gpu.requireOverlayDepth(true);
    EXPECT_EQ(draw(),first);
    EXPECT_EQ(gpu.lastReadbackBytes(),size.width()*size.height()*12);
}
TEST(ViewPerformance, LargeWorldCacheSharesGeometryAndTracksSourceIndices) {
    auto empty=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(empty);
    MapDraft seed(empty.value());
    ASSERT_TRUE(seed.addBox({-8,-16,0},{16,64,12},"GRID"));
    const auto& doc=seed.document();
    auto block=doc.view(doc.entities().first().brushes.first().span).toByteArray()+"\n";
    const QByteArray header="{\n\"classname\" \"worldspawn\"\n";
    const auto tail="}\n{\n\"classname\" \"trigger_once\"\n"+block+"}\n";
    auto source=MapDocument::parse(header+block.repeated(2048)+tail);
    ASSERT_TRUE(source);
    MapDraft draft(source.value());
    BrushMeshCache cache;
    const auto original=BrushScene::build(draft,nullptr,&cache);
    ASSERT_EQ(original.brushes.size(),2049);
    EXPECT_LE(cache.entries.size(),1);
    const auto copy=cache;
    auto changed=MapDocument::parse(header+block.repeated(1024)+QByteArray(block).replace("GRID","CLIP")+
                                    block.repeated(1023)+tail);
    ASSERT_TRUE(changed);
    MapDraft edit(changed.value());
    const auto scene=BrushScene::build(edit,nullptr,&cache);
    ASSERT_EQ(scene.brushes.size(),2049);
    EXPECT_EQ(cache.reused,2048);
    EXPECT_EQ(scene.brushes.at(1024).displayGroups,ClipGroup);
    EXPECT_EQ(scene.brushes.last().displayGroups,TriggerGroup);
    EXPECT_TRUE(scene.brushes.at(1025).faces.isSharedWith(original.brushes.at(1025).faces));
    auto sparse=MapDocument::parse(header+block.repeated(100)+"{\n}\n"+block.repeated(1947)+tail);
    ASSERT_TRUE(sparse);
    const auto reduced=BrushScene::build(MapDraft(sparse.value()),nullptr,&cache);
    EXPECT_EQ(reduced.omitted,1);
    ASSERT_EQ(reduced.brushes.size(),2048);
    EXPECT_EQ(reduced.brushes.at(100).index,101);
    const auto restored=BrushScene::build(draft,nullptr,&cache);
    EXPECT_EQ(cache.reused,2048);
    EXPECT_EQ(restored.brushes.at(100).index,100);
    auto snapshot=copy;
    BrushScene::build(draft,nullptr,&snapshot);
    EXPECT_EQ(snapshot.reused,2049);
}
TEST(ViewPerformance, IncrementalEditsMatchColdBuild) {
    auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    ASSERT_TRUE(draft.addBox({0,0,0},{12,12,12},"A"));
    ASSERT_TRUE(draft.addBox({32,0,0},{44,12,12},"B"));
    BrushMeshCache cache;
    auto check = [&](int reused) {
        const auto scene = BrushScene::build(draft,nullptr,&cache);
        const auto full = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(),full.brushes.size());
        EXPECT_EQ(cache.reused,reused);
        for (qsizetype i=0; i<full.brushes.size(); ++i) {
            const auto& actual = scene.brushes[i];
            const auto& expected = full.brushes[i];
            EXPECT_EQ(actual.sourceDigest,expected.sourceDigest);
            EXPECT_EQ(actual.low,expected.low);
            EXPECT_EQ(actual.high,expected.high);
            EXPECT_EQ(actual.displayGroups,expected.displayGroups);
            EXPECT_EQ(actual.group,expected.group);
            ASSERT_EQ(actual.faces.size(),expected.faces.size());
            for (qsizetype j=0;j<actual.faces.size();++j) {
                EXPECT_EQ(actual.faces[j].vertices,expected.faces[j].vertices);
                EXPECT_EQ(actual.faces[j].texture,expected.faces[j].texture);
                EXPECT_EQ(actual.faces[j].shift,expected.faces[j].shift);
            }
        }
    };
    check(0);
    check(2);
    ASSERT_TRUE(BrushSelection::transform(draft, BrushScene::build(draft), {{0, 1}}, {8,0,0}, 0, 1, 0, false));
    check(1);
    ASSERT_TRUE(draft.paintBrush(0,0,"CLIP"));
    check(1);
    ASSERT_TRUE(draft.undo());
    check(1);
    ASSERT_TRUE(draft.redo());
    check(1);
    ASSERT_TRUE(draft.removeBrush(0,0));
    check(0);
    ASSERT_TRUE(draft.undo());
    check(0);
}
TEST(ViewPerformance, EditTiming) {
    const auto path = qEnvironmentVariable("GAMS_EDIT_BENCH");
    if (path.isEmpty()) GTEST_SKIP();
    const auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value());
    auto changed = BrushSelection::transform(draft, BrushScene::build(draft), {{0, 0}}, {0,0,8}, 0, 1, 0, false);
    ASSERT_TRUE(changed);
    BrushMeshCache cache;
    std::vector<double> full, incremental;
    for (int i=0; i<25; ++i) {
        if (i%2) { ASSERT_TRUE(draft.redo()); }
        else { ASSERT_TRUE(draft.undo()); }
        auto measure = [&](bool useCache) {
            QElapsedTimer clock;
            clock.start();
            auto built = BrushScene::build(draft,nullptr,useCache ? &cache : nullptr);
            const auto dt = clock.nsecsElapsed()/1.e6;
            ASSERT_FALSE(built.brushes.isEmpty());
            if (i) (useCache ? incremental : full).push_back(dt);
        };
        measure(i%4<2);
        measure(i%4>=2);
    }
    std::sort(full.begin(),full.end());
    std::sort(incremental.begin(),incremental.end());
    std::cout << "edit meshes reused " << cache.reused << " n=24 full p50/p95 "
              << (full[11]+full[12])/2 << "/" << full[22] << " cached p50/p95 "
              << (incremental[11]+incremental[12])/2 << "/" << incremental[22] << std::endl;
}
TEST(ViewPerformance, BspRoute) {
    const auto path = qEnvironmentVariable("GAMS_PERF_BSP");
    if (path.isEmpty()) GTEST_SKIP();
    QElapsedTimer timer;
    timer.start();
    auto result = BspSource::read(path);
    ASSERT_TRUE(result);
    const auto& source = result.value();
    std::cout << "BSP bytes " << QFileInfo(path).size() << " load_ms " << timer.elapsed()
              << " brushes " << source.scene.brushes.size() << " points " << source.scene.points.size()
              << " textures " << source.textures.sizes.size() << " faces " << source.visibility.world.faceCount
              << " leaves " << source.visibility.world.visLeaves << std::endl;
    BspView view(source,nullptr);
    view.resize(896,504);
    view.show();
    view.setFreeFlight(true);
    QTest::qWait(300);
    ASSERT_TRUE(view.property("vulkanFrame").toBool());
    const auto center = view.rect().center();
    const auto label = qEnvironmentVariable("GAMS_PERF_BSP_OUT");
    if (!label.isEmpty()) {
        for (bool enabled : {false,true}) {
            view.setPvs(enabled);
            ASSERT_TRUE(view.grab().save(label+(enabled ? "-on.png" : "-off.png")));
            std::cout << "PVS rejected " << view.pvsRejected() << std::endl;
        }
    }
    for (bool on : {false,true,false}) {
        view.setPvs(on);
        for (int i=0;i<30;++i) view.repaint();
        ASSERT_TRUE(view.property("vulkanFrame").toBool());
        std::vector<double> times;
        QTest::mousePress(&view,Qt::RightButton,{},center);
        for (int i=1;i<=240;++i) {
            const auto at = center+QPoint((30-std::abs(i%60-30))*3,0);
            QMouseEvent move(QEvent::MouseMove,at,view.mapToGlobal(at),Qt::NoButton,Qt::RightButton,{});
            timer.start();
            QApplication::sendEvent(&view,&move);
            view.repaint();
            times.push_back(timer.nsecsElapsed()/1.e6);
        }
        QTest::mouseRelease(&view,Qt::RightButton,{},center);
        std::sort(times.begin(),times.end());
        std::cout << "PVS requested " << on << " p50 " << times[119] << " p95 " << times[227]
                  << " p99 " << times[237] << std::endl;
    }
}
} // namespace gams
