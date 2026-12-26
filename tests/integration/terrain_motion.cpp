#include "apps/desktop/brush_gpu_data.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/point_link_preview.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/walk_entities.h"
#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/walk_lighting.h"
#include "apps/desktop/walk_input.h"
#include "apps/desktop/vulkan_defaults.h"
#include "apps/desktop/viewport_activity.h"
#include "apps/desktop/window.h"
#ifdef GAMS_QA_TRACE
#include "apps/desktop/qa_trace.h"
#endif
#include <QAction>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QScreen>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWindow>
#include <cmath>
#include <numbers>
#include <gtest/gtest.h>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <psapi.h>
#undef far
#endif

namespace gams {
namespace {
// Keep a clear lane down the middle so every run starts with the same 100 Hz walk.
void makeTerrain(const QString& path, int editColumns = 0, bool pillars = false, bool playerStart = false,
                 bool alignment = false, int extraRows = 0) {
    using P = BrushPrimitive;
    const auto empty = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    ASSERT_TRUE(empty);
    MapDraft ground(empty.value());
    if (!editColumns) ASSERT_TRUE(ground.addBox({-6400,-6400,-64},{6400,6400,0},"GRID"));
    auto bytes = ground.document().originalBytes();
    bytes.truncate(bytes.lastIndexOf('}'));
    if (editColumns) bytes += "\"wad\" \"" GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad\"\n";
    const int columns = editColumns ? editColumns : 12;
    const int tiles = columns==23 ? 460 : columns==4 ? 8 : 156;
    for (int i=0; i<tiles; ++i) {
        MapDraft tile(empty.value());
        const double x = -columns*512+(i/2%columns)*1024, y = i%2 ? 192+(i/(2*columns))*852 : -1024-(i/(2*columns))*852;
        ASSERT_TRUE(tile.addPrimitive(i%3 ? P::Mountain : P::Cliff,
            {x,y+240,0},{x+1000,y+816,430+i%5*78.},2,24,"GRID",false,false,1.,100+i));
        ASSERT_TRUE(tile.addPrimitive(P::ArchedBridge,{x,y,0},{x+990,y+90,190},2,32,"GRID"));
        for (int j=0; j<6; ++j) {
            const bool column = pillars && j>0 && j<5;
            // Two rock seeds produce degenerate faces at the outer coordinates.
            const bool alternate = columns==23 && ((i==1 && j==1) || (i==281 && j==0));
            ASSERT_TRUE(tile.addPrimitive(column ? P::Cylinder : P::Rock,
                                          {x+j*160,y+96,0},{x+j*160+152,y+232,128.+32*(j%3)},
                                          2,column ? 32 : 16,"GRID",false,false,1.,i*7+(alternate ? 6 : j+1)));
        }
        const auto& brushes = tile.document().entities().first().brushes;
        ASSERT_EQ(brushes.size(),230);
        bytes += tile.document().view({brushes.first().span.begin,brushes.last().span.end});
        bytes += '\n';
    }
    if (columns==23) {
        // Add two banks of distinct, non-overlapping columns beyond the
        // terrain. Keep the same road, spawn and camera for both sizes.
        if (extraRows) {
            MapDraft column(empty.value());
            ASSERT_TRUE(column.addBox({30001,30003,0},{30002,30004,30005},"GRID"));
            const auto& doc = column.document();
            const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
            for (int i=0;i<extraRows*2;++i) for (int j=0;j<320;++j) {
                const int x = j*72-11520, y = (i%2 ? 1 : -1)*(8832+22*(i/2));
                auto brush = box;
                bytes += brush.replace("30001",QByteArray::number(x)).replace("30002",QByteArray::number(x+60))
                    .replace("30003",QByteArray::number(y)).replace("30004",QByteArray::number(y+16))
                    .replace("30005",QByteArray::number(96+(i*67+j*47)%1200)) + '\n';
            }
        }
        // 23 columns on either side of the road, ten rows per side.
        // 460 * 230 irregular brushes + 80 pavement slabs.
        MapDraft road(empty.value());
        for (int i=-40;i<40;++i)
            ASSERT_TRUE(road.addBox({288.*i,-192,-48},{288.*(i+1),192,0},"GRID"));
        const auto& slabs = road.document().entities().first().brushes;
        bytes += road.document().view({slabs.first().span.begin,slabs.last().span.end});
        bytes += '\n';
    }
    if (alignment) {
        MapDraft ends(empty.value());
        const double edge = columns*512.;
        ASSERT_TRUE(ends.addBox({edge+512,-1024,0},{edge+1024,0,512},"GRID"));
        ASSERT_TRUE(ends.addBox({edge+2048,-1024,128},{edge+3072,1024,640},"GRID"));
        const auto& boxes = ends.document().entities().first().brushes;
        bytes += ends.document().view({boxes.first().span.begin,boxes.last().span.end});
        bytes += '\n';
    }
    bytes += "}\n";
    if (!editColumns || playerStart) bytes += "{\n\"classname\" \"info_player_start\"\n\"origin\" \"-5920 0 37\"\n}\n";
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::NewOnly|QIODevice::WriteOnly));
    ASSERT_EQ(file.write(bytes),bytes.size());
}

struct MotionProbe : QObject {
    QElapsedTimer clock;
    QList<qint64> starts;
    QList<qint64> moving;
    MapEditor* editor{};
    std::optional<QVector3D> previous;
    int repeated{};
    bool lostFocus{};
    double distance{};
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type()==QEvent::FocusOut) lostFocus = true;
        if (event->type()==QEvent::Paint) {
            starts.append(clock.nsecsElapsed());
            if (editor) {
                const auto pos = editor->walkingPosition();
                if (starts.size()>1 && pos && pos==previous) ++repeated;
                else if (starts.size()>1 && pos && previous) moving.append(starts.last()-starts[starts.size()-2]);
                if (starts.size()>1 && pos && previous) distance += (*pos-*previous).length();
                previous = pos;
            }
        }
        return false;
    }
};

void measureMotion(const QString& output, const QString& path, bool terrain, bool stress=false) {
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "phase,index,ms,gpu_ms,visibility_ms,lines,hash\n";
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT")!=0);
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/animateTextures",false);
    prefs.setValue("editor/render/farClip",stress ? 0 : 32768);
    prefs.setValue("editor/navigation/walkMouseLook",false);
    if (!terrain) {
        prefs.setValue("editor/render/animateModels",false);
        prefs.setValue("editor/render/modelDistance",0);
    }
    Window window;
    window.resize(1600,940);
    window.show();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    QElapsedTimer timer;
    if (stress) timer.start();
    ASSERT_TRUE(studio && editor && studio->openMap(path));
    if (stress) csv << "open,0," << timer.nsecsElapsed()/1.e6 << ",,,,\n";
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    const auto& scene = editor->brushScene();
    auto sample = [&](const char* phase,int i) {
        const double ms = timer.nsecsElapsed()/1.e6;
        csv << phase << ',' << i << ',' << ms << ",,,,\n";
    };
    if (terrain) {
        ASSERT_EQ(scene.brushes.size(),35881);
        ASSERT_EQ(scene.omitted,0);
        const auto doc = MapDocument::read(path);
        ASSERT_TRUE(doc);
        MapDraft draft(doc.value(),path);
        WalkEntities simulation(draft,scene);
        QVector3D pos(-5920,0,37), velocity;
        for (int i=0; i<600; ++i) {
            timer.start();
            simulation.advance(pos,velocity,{1,0,0},false,.01f);
            sample("step",i);
        }
        EXPECT_GT(pos.x(),-4500);
        EXPECT_NEAR(pos.z(),36.03125f,.001f);
    }
    if (terrain) {
        WalkGpu gpu;
        EditorCamera camera;
        camera.profile = camera.largeCache = camera.cacheStaticBrushes = true;
        camera.farClip = 32768;
        for (int i=-24; i<360; ++i) {
            const float t = std::max(0,i)/180.f;
            camera.eye = i<180 ? QVector3D(-9700,0,3900) : QVector3D(-5900+11800*(t-1),0,110);
            camera.pitch = i<180 ? -22 : 8*std::sin(t*12);
            camera.yaw = 24*std::sin(t*12);
            timer.start();
            const auto image = renderMapGpu(gpu,scene,camera,{1920,1080},{},0,i%60==0 ? 0 : -1,
                                            {},{},RenderStyle::Wireframe,true);
            const double ms = timer.nsecsElapsed()/1.e6;
            ASSERT_FALSE(image.isNull());
            if (i<0) continue;
            const auto stats = gpu.stats();
            ASSERT_EQ(stats.geometryBytes,0);
            csv << (i<180 ? "overview" : "route") << ',' << i << ',' << ms << ',' << stats.gpuMs
                << ',' << stats.visibilityMs << ',' << stats.lines << ',';
            if (i%15==0)
                csv << QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                    image.sizeInBytes()),QCryptographicHash::Sha256).toHex();
            csv << '\n';
        }
        ASSERT_TRUE(gpu.device().contains("Vulkan"));
    } else {
        const auto dir = QFileInfo(path).absoluteDir();
        QStringList wads;
        for (const auto& wad : dir.entryList({"*.wad"},QDir::Files)) wads << dir.filePath(wad);
        for (const auto& warning : editor->setWads(wads)) std::cout << warning.toStdString() << '\n';
        editor->setModelRoots({dir.absolutePath()},{});
        std::cout << "brushes=" << scene.brushes.size() << " omitted=" << scene.omitted << std::endl;
        view->setFocus();
        auto* maximize = window.findChild<QAction*>("maximizeView");
        ASSERT_TRUE(maximize);
        maximize->trigger();
        editor->frame();
    }
    auto* mode = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(mode);
    mode->activated(mode->findData(4));
    if (terrain) editor->setPerspectivePose({-9700,0,3900},0,-22,85);
    QTest::qWait(200);
    auto checkDevice = [&](const char* prefix) {
        auto* console = window.findChild<QPlainTextEdit*>("console");
        ASSERT_TRUE(console);
        const auto lines = console->toPlainText().split('\n').filter(uiText(prefix));
        ASSERT_FALSE(lines.isEmpty());
        std::cout << lines.last().toStdString() << " " << view->width() << "x" << view->height() << std::endl;
        EXPECT_TRUE(lines.last().contains("Vulkan"));
        EXPECT_EQ(view->property("vulkanPresented").toBool(),qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT")!=0);
    };
    ASSERT_EQ(view->property("viewMode").toInt(),4);
    checkDevice("3D 绘制方式 · ");
    const int switches = qEnvironmentVariableIntValue("GAMS_TERRAIN_UI_SWITCHES");
    if (terrain && switches>0) {
        ASSERT_LE(switches,1000);
        ASSERT_TRUE(view->property("vulkanPresented").toBool());
        ASSERT_TRUE(qEnvironmentVariableIsSet("GAMS_VIEW_TRACE"));
        for (int i=-1;i<switches;++i) {
            for (int target : {6,4}) {
                const int item = mode->findData(target);
                ASSERT_GE(item,0);
                view->setProperty("geometryUploadBytes",QVariant{});
                timer.start();
                mode->activated(item);
                QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
                sample(target==4 ? "rewire" : "texture",i);
                ASSERT_EQ(view->property("viewMode").toInt(),target);
                ASSERT_TRUE(view->property("vulkanPresented").toBool());
                const auto upload = view->property("geometryUploadBytes");
                ASSERT_TRUE(upload.isValid());
                if (i<0 && target==6) ASSERT_GT(upload.toLongLong(),0);
                else if (qEnvironmentVariableIsSet("GAMS_REQUIRE_MODE_CACHE"))
                    ASSERT_EQ(upload.toLongLong(),0);
                QTest::qWait(1);
            }
        }
    }
    const bool composed = !view->property("vulkanPresented").toBool();
    auto snapshot = [&](const char* phase,int step) {
        QImage image(view->size(),QImage::Format_RGB32);
        image.fill(Qt::black);
        view->render(&image,{}, {},QWidget::DrawWindowBackground);
        csv << phase << ',' << step << ",,,,,"
            << QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                image.sizeInBytes()),QCryptographicHash::Sha256).toHex() << '\n';
    };
    auto turnOffset = [](int step) { return 15*(32-std::abs((step+32)%128-64)); };
    if (stress) {
        ASSERT_TRUE(composed);
        const auto fields = QFileInfo(path).baseName().split('_');
        ASSERT_EQ(fields.size(),3);
        ASSERT_EQ(scene.brushes.size(),fields[1].toInt());
        ASSERT_EQ(scene.omitted,0);
        qint64 faces = 0, nodes = 0;
        for (const auto& brush : scene.brushes) faces += brush.faces.size();
        for (const auto& entity : studio->activeDraft()->document().entities())
            nodes += 1 + entity.pairs.size() + entity.brushes.size();
        ASSERT_EQ(faces,fields[2].toInt());
        if (faces==7190226 || faces==8323572) ASSERT_EQ(faces+nodes,8388608);
        std::cout << "faces=" << faces << " nodes=" << nodes+faces << std::endl;
        const QVector3D eye(0,0,65);
        const bool abbreviated = qEnvironmentVariableIntValue("GAMS_STRESS_SHORT")!=0;
        // Keep exactly the same first turn and sample every third pose on
        // the long-running scenes. Do not reduce geometry or clip distance.
        constexpr int steps = 24;
        auto pose = [&](int i) {
            editor->setPerspectivePose(eye,90+55*std::sin(i*2*std::numbers::pi_v<float>/steps),0,85);
        };
        for (int i=0; i<steps; i+=abbreviated ? 8 : 1) {
            std::cerr << "stress wire=" << i << std::endl;
            timer.start();
            pose(i);
            view->repaint();
            sample("wire",i);
            csv.flush();
        }
        for (int i=0; i<(abbreviated ? 3 : 12); ++i) {
            timer.start();
            QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center()+QPoint(i%2 ? 60 : -60,i%3 ? 24 : -24));
            sample("click",i);
            QTest::keyClick(view,Qt::Key_Escape);
            QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
        }
        csv.flush();
        editor->setPerspectivePose(eye,0,0,85);
        view->repaint();
        view->setFocus();
        std::cerr << "stress enter" << std::endl;
        timer.start();
        editor->preview();
        QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
        sample("enter",0);
        ASSERT_TRUE(editor->walkingPosition());
        checkDevice("F5 绘制方式 · ");
        const auto spawnEye = *editor->walkingPosition()+QVector3D(0,0,28);
        ASSERT_EQ(spawnEye,eye);
        for (int lap=0; lap<2; ++lap) {
            for (int i=0; i<steps; i+=abbreviated ? 3 : 1) {
                std::cerr << "stress lap=" << lap << " step=" << i << std::endl;
                timer.start();
                pose(i);
                view->repaint();
                sample(lap ? "warm" : "cold",i);
                csv.flush();
                if (i==0) {
                    std::cerr << "stress snapshot" << std::endl;
                    snapshot("f5image",lap);
                }
            }
        }
        // The only geometry on the centre ray at -90 degrees is the
        // isolated marker at Y=-56000. Test the effective F5 clipping plane.
        auto centre = [&] {
            editor->setPerspectivePose(eye,-90,0,85);
            view->repaint();
            QImage image(view->size(),QImage::Format_RGB32);
            image.fill(Qt::black);
            view->render(&image);
            return image.copy(view->width()/2-32,view->height()/2-32,64,64);
        };
        std::cerr << "stress marker" << std::endl;
        const auto far = centre();
        QTest::keyClick(view,Qt::Key_BracketLeft,Qt::ControlModifier|Qt::AltModifier);
        ASSERT_EQ(prefs.value("editor/render/farClip").toInt(),32768);
        const auto clipped = centre();
        EXPECT_NE(far,clipped);
        QTest::keyClick(view,Qt::Key_BracketRight,Qt::ControlModifier|Qt::AltModifier);
        ASSERT_EQ(prefs.value("editor/render/farClip").toInt(),0);
        EXPECT_EQ(far,centre());
        EXPECT_EQ(prefs.value("editor/render/modelDistance").toInt(),0);
        std::cout << "farClip=0 modelDistance=0 markerChanged=" << (far!=clipped) << std::endl;
        editor->preview();
        EXPECT_FALSE(editor->walkingPosition());
        return;
    }
    if (!terrain && composed) {
        const auto center = view->rect().center();
        QTest::mousePress(view,Qt::RightButton,{},center);
        for (int i=0; i<256; ++i) {
            const auto at = center+QPoint(turnOffset(i),0);
            QMouseEvent event(QEvent::MouseMove,at,view->mapToGlobal(at),Qt::NoButton,Qt::RightButton,{});
            timer.start();
            QApplication::sendEvent(view,&event);
            view->repaint();
            sample("draw",i);
            if (i%16==0) snapshot("image",i);
        }
        QTest::mouseRelease(view,Qt::RightButton,{},center);
        editor->frame();
        QTest::qWait(200);
    }
    for (int i=0; i<48; ++i) {
        const auto at = view->rect().center()+QPoint(i%2 ? 60 : -60,i%3 ? 24 : -24);
        timer.start();
        QTest::mouseClick(view,Qt::LeftButton,{},at);
        sample("click",i);
        QTest::qWait(20);
    }
    QTest::keyClick(view,Qt::Key_Escape);
    MotionProbe probe;
    probe.clock.start();
    view->installEventFilter(&probe);
    auto intervals = [&](const char* name) {
        if (terrain || QByteArrayView(name)!="walk") EXPECT_GT(probe.starts.size(),100);
        if (!terrain && QByteArrayView(name)=="walk") {
            EXPECT_FALSE(probe.moving.isEmpty());
            for (int i=0; i<probe.moving.size(); ++i)
                csv << "moving," << i << ',' << probe.moving[i]/1.e6 << ",,,,\n";
        }
        if (probe.editor)
            std::cout << name << " paints=" << probe.starts.size() << " repeated=" << probe.repeated
                      << " distance=" << probe.distance << std::endl;
        for (int i=1; i<probe.starts.size(); ++i)
            csv << name << ',' << i << ',' << (probe.starts[i]-probe.starts[i-1])/1.e6 << ",,,,\n";
        probe.starts.clear();
    };
    QTimer turn;
    turn.setTimerType(Qt::PreciseTimer);
    int n = 0;
    auto center = view->rect().center();
    QTest::mousePress(view,Qt::RightButton,{},center);
    QObject::connect(&turn,&QTimer::timeout,view,[&] {
        const int step = n++;
        const auto at = center+QPoint(terrain ? 3*(40-std::abs(step%80-40))
                                             : turnOffset(step),0);
        QMouseEvent event(QEvent::MouseMove,at,view->mapToGlobal(at),Qt::NoButton,Qt::RightButton,{});
        QApplication::sendEvent(view,&event);
    });
    auto run = [] {
        QEventLoop loop;
        QTimer::singleShot(4000,Qt::PreciseTimer,&loop,&QEventLoop::quit);
        loop.exec();
    };
    turn.start(8);
    run();
    turn.stop();
    QTest::mouseRelease(view,Qt::RightButton,{},center);
    intervals("wire");
    mode->activated(mode->findData(6));
    if (terrain) editor->setPerspectivePose({-5920,0,64},0,0,85);
    else editor->frame();
    QTest::qWait(200);
    // Window shortcuts require an active top level even when QTest sends
    // the key directly to the viewport. Keep activation outside the timer.
    if (!window.isActiveWindow()) QApplication::setActiveWindow(&window);
    ASSERT_TRUE(window.isActiveWindow());
    view->setFocus();
    timer.start();
    QTest::keyClick(view,Qt::Key_F5);
    const auto keyNs = timer.nsecsElapsed();
    QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
    sample("enter",0);
    ASSERT_TRUE(editor->walkingPosition());
    if (terrain) {
        csv << "key,0," << keyNs/1.e6 << ",,,,\n";
        if (qEnvironmentVariableIsSet("GAMS_VIEW_TRACE"))
            std::cout << "F5 geometry bytes=" << view->property("geometryUploadBytes").toLongLong() << std::endl;
        if (composed) snapshot("walkimage",0);
    }
    const bool replay = !terrain && composed && qEnvironmentVariableIntValue("GAMS_MOTION_FIXED");
    if (!replay) QTest::qWait(250);
    checkDevice("F5 绘制方式 · ");
    if (replay) {
        // No timer ticks during this replay. Keep the light style and path identical across builds.
        const auto eye = *editor->walkingPosition()+QVector3D(0,0,28);
        std::cout << "eye=" << eye.x() << ',' << eye.y() << ',' << eye.z() << std::endl;
        for (int i=0; i<256; ++i) {
            const int step = i%128;
            timer.start();
            editor->setPerspectivePose(eye+QVector3D(step*2,step*2,0),45-2.8125f*step,0,85);
            view->repaint();
            sample(i<128 ? "cold" : "warm",i);
            if (i%8==0) snapshot("f5image",i);
        }
        QTest::keyClick(view,Qt::Key_F5);
        EXPECT_FALSE(editor->walkingPosition());
        return;
    }
    for (bool flight : {false,true}) {
        if (flight) QTest::keyClick(view,Qt::Key_V);
        const auto start = editor->walkingPosition();
        ASSERT_TRUE(start);
        probe.starts.clear();
        probe.editor = editor;
        probe.repeated = 0;
        probe.distance = 0;
        probe.moving.clear();
        if (!terrain && flight) {
            center = view->rect().center();
            n = 0;
            QTest::mousePress(view,Qt::RightButton,{},center);
            turn.start(8);
        }
        QTest::keyPress(view,Qt::Key_W);
        run();
        QTest::keyRelease(view,Qt::Key_W);
        if (!terrain && flight) {
            turn.stop();
            QTest::mouseRelease(view,Qt::RightButton,{},center);
        }
        ASSERT_TRUE(editor->walkingPosition());
        if (terrain) EXPECT_GT(editor->walkingPosition()->x()-start->x(),800);
        else if (flight) EXPECT_GT(probe.distance,800);
        intervals(flight ? "flight" : "walk");
        QTest::qWait(100);
    }
    QTest::keyClick(view,Qt::Key_F5);
    EXPECT_FALSE(editor->walkingPosition());
}

void measureLighting(const QString& output, bool emitters) {
    const int lightCount = qBound(64,qEnvironmentVariableIntValue("GAMS_LIGHT_COUNT"),1024);
    const bool direct = !emitters && qEnvironmentVariableIntValue("GAMS_LIGHT_DIRECT");
    if (output.isEmpty()) GTEST_SKIP() << "Opt-in synthetic Windows lighting preview";
    int bounces = qEnvironmentVariableIntValue("GAMS_EMITTER_DIRECT") ? 0 : 1;
    if (emitters && qEnvironmentVariableIsSet("GAMS_EMITTER_BOUNCES")) {
        bool ok = false;
        bounces = qEnvironmentVariableIntValue("GAMS_EMITTER_BOUNCES", &ok);
        ASSERT_TRUE(ok && bounces >= 0 && bounces <= WalkLighting::maxPreviewBounces);
    }
    if (emitters) std::cout << "bounces=" << bounces << std::endl;
    const auto layout = emitters ? qEnvironmentVariable("GAMS_EMITTER_LAYOUT","open") : QString("open");
    const bool door = layout=="door", corner = layout=="corner", atrium = layout=="atrium";
    ASSERT_TRUE(layout=="open" || door || corner || atrium);
    const int columns = layout=="open" ? 32 : 24;
    const int panelCount = columns*columns;
    int extraBrushes = 0;
    if (emitters) std::cout << "layout=" << layout.toStdString() << std::endl;
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto path = tmp.filePath("lights.map");
    const auto empty = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    ASSERT_TRUE(empty);
    auto bytes = empty.value().originalBytes();
    bytes.truncate(bytes.lastIndexOf('}'));
    auto box = [&](std::array<double,3> lo, std::array<double,3> hi, QByteArray panel = {}) {
        MapDraft draft(empty.value());
        ASSERT_TRUE(draft.addBox(lo,hi,"GRID"));
        const auto& brush = draft.document().entities().first().brushes.first();
        auto block = draft.document().view(brush.span).toByteArray();
        if (!panel.isEmpty()) {
            for (const auto& face : brush.faces)
                if (std::all_of(face.points.begin(),face.points.end(),[&](auto p){return p[2]==lo[2];}))
                    block.replace(face.texture.begin-brush.span.begin,4,panel);
        }
        bytes += block;
        bytes += '\n';
    };
    QStringList wads{QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad")};
    QHash<QString,QVector3D> emission;
    auto panelName = [](int id) { return QByteArray("L")+QByteArray::number(id).rightJustified(3,'0'); };
    if (emitters) {
        QFile grid(wads.first());
        ASSERT_TRUE(grid.open(QIODevice::ReadOnly));
        const auto original = grid.readAll();
        for (int i=0; i<16; ++i) {
            const auto name = panelName(i);
            const auto key = QString::fromLatin1(name);
            emission.insert(key,{.3f,.15f+i*.01f,.2f});
            QFile wad(tmp.filePath(key+".wad"));
            ASSERT_TRUE(wad.open(QIODevice::NewOnly|QIODevice::WriteOnly));
            ASSERT_EQ(wad.write(QByteArray(original).replace("GRID",name)),original.size());
            wads.append(wad.fileName());
        }
        if (door || corner) {
            box({-192,-768,-16},{576,768,0});
            box({384,-2400,0},{416,door ? -72. : 0.,384});
            extraBrushes = 2;
            if (door) {
                box({384,72,0},{416,2400,384});
                box({384,-72,208},{416,72,384});
                extraBrushes += 2;
            } else {
                for (int i=0; i<12; ++i) {
                    const double x = 960+576*(i/3), y = 192+576*(i%3);
                    box({x-32,y-32,0},{x+32,y+32,320});
                    ++extraBrushes;
                }
            }
        }
        QByteArray points;
        for (int i=0; i<panelCount; ++i) {
            const bool upper = atrium && i>=panelCount/2;
            const int col = i%columns;
            const double x = (i/columns-(upper ? columns/2 : 0))*192 + (door || corner ? 576 : 0);
            const double y = (col-columns/2)*192 + (upper ? (col<columns/2 ? -192 : 192) : 0);
            const double z = upper ? 384 : 0;
            box({x,y,z-16},{x+192,y+192,z});
            box({x+72,y+72,z+240},{x+120,y+120,z+248},panelName(i%16));
            if (!(col%2))
                points += "{\n\"classname\" \"light\"\n\"origin\" \"" + QByteArray::number(int(x)+96) +
                          " " + QByteArray::number(int(y)+192) + " " + QByteArray::number(int(z)+196) +
                          "\"\n\"_light\" \"255 192 128 24\"\n}\n";
        }
        bytes += "}\n" + points;
    } else {
        // Aisles of columns, then a pair of near walls with a doorway between them.
        for (int row=0; row<64; ++row)
            for (int col=-32; col<32; ++col) {
                const double x = 512+row*112, y = col*112;
                box({x,y,0},{x+64,y+64,128.+32*((row+col+32)%4)});
            }
        box({256,-3600,0},{272,-96,320});
        box({256,96,0},{272,3600,320});
        box({-512,-3600,-32},{7800,3600,0});
        bytes += "}\n";
        for (int i=0; i<lightCount; ++i)
            bytes += "{\n\"classname\" \"light\"\n\"origin\" \"" + QByteArray::number(128+896*(i%64/8)+144*(i/64%4)) +
                     " " + QByteArray::number(-3136+896*(i%8)+144*(i/256)) + " 260\"\n\"_light\" \"255 192 128 320\"\n}\n";
    }
    QFile map(path);
    ASSERT_TRUE(map.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    ASSERT_EQ(map.write(bytes),bytes.size());
    map.close();
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "mode,phase,step,ms,hash\n";
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",direct);
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/animateTextures",false);
    prefs.setValue("editor/render/animateModels",false);
    prefs.setValue("editor/render/farClip",32768);
    Window window;
    window.resize(1600,940);
    window.show();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->openMap(path));
    ASSERT_EQ(editor->brushScene().brushes.size(),emitters ? 2*panelCount+extraBrushes : 4099);
    ASSERT_EQ(editor->brushScene().points.size(),emitters ? panelCount/2 : lightCount);
    if (emitters) {
        ASSERT_TRUE(editor->setWads(wads).isEmpty());
        int count = 0;
        for (const auto& brush : editor->brushScene().brushes)
            for (const auto& face : brush.faces)
                if (emission.contains(face.texture)) {
                    ASSERT_GT(face.inward.z(),.99f);
                    ++count;
                }
        ASSERT_EQ(count,panelCount);
    }
    auto* view = editor->findChild<QWidget*>("cameraView");
    auto* maximize = window.findChild<QAction*>("maximizeView");
    auto* console = window.findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(view && maximize && console);
    view->setFocus();
    maximize->trigger();
    auto* mode = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(mode);
    mode->activated(mode->findData(4));
    QTest::qWait(200);
    const int opens = qBound(0,qEnvironmentVariableIntValue("GAMS_LIGHT_REOPEN"),100);
    const int cycles=qBound(0,qEnvironmentVariableIntValue("GAMS_LIGHT_CYCLES"),1000);
    QString paths[2];
    if (!emitters && (opens || cycles>200)) {
        for (int i=0;i<2;++i) {
            paths[i] = tmp.filePath(QString("reopen%1.map").arg(i));
            bytes = "{\n\"classname\" \"worldspawn\"\n";
            box({128,-64,0},{160,64,128});
            if (i) box({224,96,0},{256,160,128});
            bytes += "}\n";
            QFile target(paths[i]);
            ASSERT_TRUE(target.open(QIODevice::NewOnly|QIODevice::WriteOnly));
            ASSERT_EQ(target.write(bytes),bytes.size());
        }
    }
    if (!emitters && opens) {
        // Change the document while a dense ray preview is still preparing.
        // Alternate two tiny files with different brush counts to detect stale publication.
        mode->activated(mode->findData(10));
        view->repaint();
        QTest::qWait(64);
        const auto state=console->toPlainText().split('\n').filter(uiText("3D 绘制方式 · "));
        ASSERT_FALSE(state.isEmpty());
        ASSERT_TRUE(state.last().contains(uiText("正在准备光照")));
        for (int i=0;i<opens;++i) {
            QElapsedTimer clock;
            clock.start();
            ASSERT_TRUE(studio->openMap(paths[i%2]));
            view->repaint();
            const auto ms=clock.nsecsElapsed()/1.e6;
            QTest::qWait(20);
            ASSERT_EQ(editor->brushScene().brushes.size(),1+i%2);
            ASSERT_TRUE(editor->brushScene().points.isEmpty());
            qint64 bytesUsed=-1;
#ifdef Q_OS_WIN
            PROCESS_MEMORY_COUNTERS_EX usage{};
            ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
            bytesUsed=qint64(usage.PrivateUsage);
#endif
            csv << "10,open," << i << ',' << ms << ',' << bytesUsed << '\n';
            std::cout << "open_heap " << i << ' ' << view->property("vulkanHeapBytes").toLongLong() << std::endl;
        }
        return;
    }
    for (int style : {9,10}) {
        QElapsedTimer timer;
        auto pose = [&](float t) {
            if (door) editor->setPerspectivePose({t*1024,0,112},t*8,0,85);
            else if (corner) editor->setPerspectivePose({256+std::max(0.f,t-.5f)*1024,
                std::min(256.f,-384+t*1280),112},40*(1-t),0,85);
            else if (atrium) editor->setPerspectivePose({64+t*1152,0,112+t*384},t*48,18-30*t,85);
            else if (emitters) editor->setPerspectivePose({64+t*960,-24,116},t*60,6*t,85);
            else editor->setPerspectivePose({t*960,-24,80+t*320},t*60,-12*t,85);
        };
        pose(0);
        QTimer pulse;
        qint64 last=0, longest=0;
        int ticks=0;
        auto sample=[&] {
            const auto now=timer.nsecsElapsed();
            longest=std::max(longest,now-last);
            last=now;
            ++ticks;
        };
        QObject::connect(&pulse,&QTimer::timeout,&pulse,sample);
        pulse.setTimerType(Qt::PreciseTimer);
        timer.start();
        if (!emitters) pulse.start(8);
        mode->activated(mode->findData(style));
        if (emitters) {
            ASSERT_EQ(editor->beginTextureLightPreview(),view);
            editor->previewTextureLights(emission,bounces);
        }
        view->repaint();
        csv << style << ",enter,0," << timer.nsecsElapsed()/1.e6 << ",\n";
        ASSERT_EQ(view->property("viewMode").toInt(),style);
        if (!emitters) {
            auto ready=[&] {
                const auto state=console->toPlainText().split('\n').filter(uiText("3D 绘制方式 · "));
                return !state.isEmpty() && !state.last().contains(uiText("正在准备光照")) &&
                       (style!=10 || state.last().contains(uiText("Vulkan 硬件光追")));
            };
            // Exercise input while the atlas is still pending. Keep this
            // separate from the no-input ready and frame-time measurements.
            const int activity=qBound(0,qEnvironmentVariableIntValue("GAMS_LIGHT_ACTIVITY"),2);
            QTimer input;
            int actions=0;
            if (activity && !ready()) {
                input.setTimerType(Qt::PreciseTimer);
                QObject::connect(&input,&QTimer::timeout,&input,[&] {
                    if (ready()) return;
                    const int step=actions++;
                    QElapsedTimer work;
                    work.start();
                    const char* event="turn";
                    if (activity==2 && style==10 && (step==4 || step==8)) {
                        event=step==4 ? "switch" : "walk";
                        if (step==4) {
                            mode->activated(mode->findData(9));
                            view->repaint();
                            mode->activated(mode->findData(10));
                        } else {
                            view->setFocus();
                            QTest::keyClick(view,Qt::Key_F5);
                            const auto entered=work.nsecsElapsed();
                            EXPECT_TRUE(editor->walkingPosition());
                            view->repaint();
                            const auto painted=work.nsecsElapsed();
                            QTest::keyClick(view,Qt::Key_F5);
                            EXPECT_FALSE(editor->walkingPosition());
                            std::cout << "walk_us enter=" << entered/1000 << " paint=" << (painted-entered)/1000
                                      << " exit=" << (work.nsecsElapsed()-painted)/1000 << std::endl;
                        }
                    } else if (step%4==2) {
                        event="pick";
                        QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center()+QPoint(60,24));
                    } else pose((32-std::abs(32-step%64))/32.f);
                    view->repaint();
                    csv << style << ',' << event << ',' << step << ',' << work.nsecsElapsed()/1.e6
                        << ',' << timer.nsecsElapsed()/1.e6 << '\n';
                });
                input.start(16);
            }
            if (!ready()) {
                // Drive the regular event loop. Polling with qWaitFor sleeps
                // between batches and changes the time to a complete atlas.
                QEventLoop loop;
                QObject::connect(console,&QPlainTextEdit::textChanged,&loop,[&] {
                    if (ready()) loop.quit();
                });
                QTimer::singleShot(90000,&loop,&QEventLoop::quit);
                loop.exec();
                ASSERT_TRUE(ready());
            }
            input.stop();
            pulse.stop();
            sample();
            if (activity && lightCount==1024) EXPECT_GT(actions,style==10 ? 8 : 0);
            csv << style << ",ready,0," << last/1.e6 << ",\n";
            csv << style << ",gap," << ticks-1 << ',' << longest/1.e6 << ",\n";
            std::cout << "ready mode=" << style << " elapsed_ms=" << last/1.e6
                      << " gap_ms=" << longest/1.e6 << " ticks=" << ticks-1 << std::endl;
            csv.flush();
        }
        if (!emitters || !qEnvironmentVariableIntValue("GAMS_EMITTER_IMMEDIATE"))
            QTest::qWait(100);
        const auto lines = console->toPlainText().split('\n').filter(uiText("3D 绘制方式 · "));
        ASSERT_FALSE(lines.isEmpty());
        std::cout << style << " " << lines.last().toStdString() << " " << view->width() << "x" << view->height() << std::endl;
        ASSERT_TRUE(lines.last().contains("Vulkan"));
        MotionProbe probe;
        probe.clock.start();
        view->installEventFilter(&probe);
        for (int lap=0; lap<2; ++lap) {
            probe.starts.clear();
            for (int i=0; i<=64; ++i) {
                pose((32-std::abs(32-i))/32.f);
                view->repaint();
            }
            ASSERT_EQ(probe.starts.size(),65);
            for (int i=1; i<=64; ++i)
                csv << style << (lap ? ",repeat," : ",first,") << i-1 << ','
                    << (probe.starts[i]-probe.starts[i-1])/1.e6 << ",\n";
        }
        view->removeEventFilter(&probe);
        if (direct) {
            EXPECT_TRUE(view->property("vulkanPresented").toBool());
            EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),0);
        } else if (style==9 && !emitters && !corner && !door && !atrium &&
            qEnvironmentVariableIsSet("GAMS_VIEW_TRACE") && sizeof(void*)==8) {
            const auto read = view->property("presentationReadBytes").toLongLong();
            EXPECT_GT(read,0);
            EXPECT_LE(read,qint64(view->width())*view->height()*4*view->devicePixelRatioF()*view->devicePixelRatioF());
        }
        std::cout << "lighting mode=" << style << " bytes=" << view->property("presentationReadBytes").toLongLong()
                  << " direct=" << view->property("vulkanPresented").toBool() << std::endl;
        if (emitters) {
            for (int i=0; i<48; ++i) {
                emission["L000"] = QVector3D(.04f,.02f,.01f)*(1+i%24);
                timer.start();
                editor->previewTextureLights(emission,bounces);
                view->repaint();
                csv << style << ",brightness," << i << ',' << timer.nsecsElapsed()/1.e6 << ",\n";
            }
        }
        for (int i=0; i<=8; ++i) {
            pose(i/8.f);
            QImage image(view->size(),QImage::Format_RGB32);
            image.fill(Qt::black);
            view->render(&image,{}, {},QWidget::DrawWindowBackground);
            csv << style << ",image," << i << ",," << QCryptographicHash::hash(
                QByteArrayView(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes()),
                QCryptographicHash::Sha256).toHex() << '\n';
        }
        for (int i=0; i<32; ++i) {
            const auto at = view->rect().center()+QPoint(i%2 ? 60 : -60,i%3 ? 24 : -24);
            timer.start();
            QTest::mouseClick(view,Qt::LeftButton,{},at);
            csv << style << ",click," << i << ',' << timer.nsecsElapsed()/1.e6 << ",\n";
            QTest::qWait(20);
        }
        if (!emitters && style==10 && cycles) {
            for (int i=0;i<cycles;++i) {
                const int desired=i%2 ? 10 : 9;
                timer.start();
                mode->activated(mode->findData(desired));
                view->repaint();
                const auto ms=timer.nsecsElapsed()/1.e6;
                ASSERT_EQ(view->property("viewMode").toInt(),desired);
                const auto state=console->toPlainText().split('\n').filter(uiText("3D 绘制方式 · "));
                ASSERT_FALSE(state.isEmpty());
                EXPECT_FALSE(state.last().contains(uiText("正在准备光照")));
                if (desired==10) EXPECT_TRUE(state.last().contains(uiText("Vulkan 硬件光追")));
                if (i>=4 && qEnvironmentVariableIsSet("GAMS_VERIFY_STEADY")) {
                    ASSERT_TRUE(view->property("vulkanPresented").toBool());
                    ASSERT_TRUE(view->property("actorUploadBytes").isValid());
                    EXPECT_EQ(view->property("actorUploadBytes").toLongLong(),0);
                    EXPECT_EQ(view->property("textureUploadBytes").toLongLong(),0);
                }
                qint64 privateBytes=-1;
#ifdef Q_OS_WIN
                PROCESS_MEMORY_COUNTERS_EX usage{};
                ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
                privateBytes=qint64(usage.PrivateUsage);
#endif
                csv << desired << ",cycle," << i << ',' << ms << ',' << privateBytes << '\n';
                QTest::qWait(10);
            }
            if (cycles>200) {
                // Distinguish transient allocations from memory that remains
                // after draining the UI queue and discarding the document.
                for (int phase=0;phase<2;++phase) {
                    if (phase) {
                        mode->activated(mode->findData(4));
                        ASSERT_TRUE(studio->openMap(paths[0]));
                        ASSERT_EQ(editor->brushScene().brushes.size(),1);
                    }
                    view->repaint();
                    QTest::qWait(3000);
#ifdef Q_OS_WIN
                    PROCESS_MEMORY_COUNTERS_EX usage{};
                    ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
                    std::cout << "settled " << phase << ' ' << usage.PrivateUsage << ' ' << usage.WorkingSetSize
                              << ' ' << view->property("vulkanHeapBytes").toLongLong() << std::endl;
#endif
                }
            }
        }
        if (emitters) editor->endTextureLightPreview();
        QTest::keyClick(view,Qt::Key_Escape);
        QTest::qWait(100);
    }
}

TEST(ViewPerformance, LightingPreviewMotion) {
    measureLighting(qEnvironmentVariable("GAMS_LIGHT_CSV"),false);
}

TEST(ViewPerformance, EmissivePreviewMotion) {
    measureLighting(qEnvironmentVariable("GAMS_EMITTER_CSV"),true);
}

TEST(ViewPerformance, TerrainMotion) {
    const auto output = qEnvironmentVariable("GAMS_TERRAIN_CSV");
    if (output.isEmpty()) GTEST_SKIP() << "Opt-in synthetic 35,881-brush Windows viewport";
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto path = tmp.filePath("terrain.map");
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path));
    measureMotion(output,path,true);
}

// Exercise complete F5 sessions in one process. Keep the paint timestamps
// independent of the HUD, which counts only completed fresh scene frames.
// An open corridor with animated props on both sides and behind the walker.
// Keep the whole fixture in a disposable directory, including the MDLs.
static void makeWalkModels(const QTemporaryDir& tmp, const QString& path, int rows = 1) {
    const auto empty=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    ASSERT_TRUE(empty);
    MapDraft ground(empty.value()), box(empty.value());
    ASSERT_TRUE(ground.addBox({-6400,-6400,-64},{6400,6400,0},"GRID"));
    ASSERT_TRUE(box.addBox({30001,30003,0},{30002,30004,96},"GRID"));
    auto bytes=ground.document().originalBytes();
    bytes.truncate(bytes.lastIndexOf('}'));
    const auto& doc=box.document();
    const auto tile=doc.view(doc.entities().first().brushes.first().span).toByteArray();
    for (int i=0;i<4167;++i) {
        const int x=-6300+i%96*130, y=(i%2 ? 1 : -1)*(384+i/96*110);
        auto b=tile;
        bytes+=b.replace("30001",QByteArray::number(x)).replace("30002",QByteArray::number(x+80))
                .replace("30003",QByteArray::number(y)).replace("30004",QByteArray::number(y+80))+"\n";
    }
    bytes+="}\n{\n\"classname\" \"info_player_start\"\n\"origin\" \"-5920 0 37\"\n}\n";
    for (int i=0;i<70*rows;++i) {
        const auto name=QString("fan%1.mdl").arg(i%10);
        if (i<10) ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),tmp.filePath(name)));
        bytes+=QString("{\n\"classname\" \"cycler\"\n\"model\" \"%1\"\n\"origin\" \"%2 %3 52\"\n}\n")
            .arg(name).arg(-6230+82*(i%70/2)).arg((i%2 ? 1 : -1)*(115+48*(i/70))).toUtf8();
    }
    for (int i=0;i<4;++i)
        bytes+=QString("{\n\"classname\" \"light\"\n\"_light\" \"255 220 180 950\"\n\"origin\" \"%1 0 160\"\n}\n")
            .arg(-5900+640*i).toUtf8();
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    ASSERT_EQ(file.write(bytes),bytes.size());
}

TEST(ViewPerformance, WalkDeadlinesRetainFractionalRefreshAndRespectCaps) {
    for (double hz : {60.,100.,119.88,144.,165.,240.}) {
        WalkCadence clock;
        const auto period=WalkCadence::period(hz,0);
        int frames=0;
        for (int ms=0;ms<10000;++ms)
            if (clock.due(ms,period)) ++frames;
        EXPECT_NEAR(frames,hz*10,1);
        EXPECT_TRUE(clock.due(11000,period));
        EXPECT_FALSE(clock.due(11001,period));
    }
    EXPECT_DOUBLE_EQ(WalkCadence::period(144,60),1000./60.);
    EXPECT_DOUBLE_EQ(WalkCadence::period(360,0),1000./240.);
    EXPECT_NEAR(WalkCadence::blend(4)*WalkCadence::blend(6),WalkCadence::blend(10),1.e-8);
}

TEST(ViewPerformance, WalkRefreshCorrectionIsBoundedAndIgnoresOtherRates) {
    WalkCadence clock;
    ASSERT_TRUE(clock.due(100,8));
    clock.align(100,8,0,0);
    clock.align(100,8,16,3);
    EXPECT_DOUBLE_EQ(clock.deadline,108);
    clock.align(100,8,8,2);
    EXPECT_DOUBLE_EQ(clock.deadline,108.8);
    EXPECT_FALSE(clock.due(107,8));
    EXPECT_TRUE(clock.due(109,8));
    clock.align(109,8,8,5);
    EXPECT_DOUBLE_EQ(clock.deadline,116);
    EXPECT_FALSE(clock.due(109,8));
}

TEST(ViewPerformance, WalkRestorePaintUsesOnlyOneDueStepWithInput) {
    WalkCadence cadence;
    EXPECT_FALSE(cadence.resumeOnPaint(10,10,true,false));
    cadence.resumePending=true;
    EXPECT_FALSE(cadence.resumeOnPaint(9,10,true,false));
    EXPECT_FALSE(cadence.resumeOnPaint(10,10,false,false));
    EXPECT_FALSE(cadence.resumeOnPaint(10,10,true,true));
    EXPECT_TRUE(cadence.resumeOnPaint(10,10,true,false));
    EXPECT_TRUE(cadence.resumeOnPaint(19,10,true,false));
    EXPECT_FALSE(cadence.resumeOnPaint(20,10,true,false));
    EXPECT_TRUE(cadence.due(1012,1000./120));
    EXPECT_FALSE(cadence.resumeOnPaint(12,10,true,false));
    EXPECT_FALSE(cadence.due(1013,1000./120));
}

TEST(ViewPerformance, WalkDefaultsUpgradeCompatibilityOnlyOnce) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    QSettings settings(tmp.filePath("old.ini"),QSettings::IniFormat);
    settings.setValue("editor/render/preset",0);
    settings.setValue("editor/render/directPresent",false);
    settings.setValue("editor/render/modelDistance",0);
    upgradeVulkanDefaults(settings);
    EXPECT_EQ(settings.value("editor/render/preset").toInt(),2);
    for (const auto key : {"extensions/staticBrushCache","editor/render/nativePixels",
                          "editor/render/directPresent","editor/render/spatialCulling",
                          "editor/render/batchTextures","editor/render/largeCache"})
        EXPECT_TRUE(settings.value(key).toBool()) << key;
    EXPECT_FALSE(settings.value("previousWalkProfile/editor/render/directPresent",true).toBool());
    EXPECT_EQ(settings.value("editor/render/modelDistance",-1).toInt(),0);
    settings.setValue("editor/render/preset",0);
    settings.setValue("editor/render/directPresent",false);
    upgradeVulkanDefaults(settings);
    EXPECT_EQ(settings.value("editor/render/preset").toInt(),0);
    EXPECT_FALSE(settings.value("editor/render/directPresent").toBool());
}

TEST(ViewPerformance, ForegroundInputRecoversMissingActivationOnlyWhenVisible) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    QWidget view;
    ViewportActivity activity;
    int transitions=0;
    activity.observe(&view,[&] { ++transitions; });
    view.show();
    view.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&view));
    QEvent lost(QEvent::WindowDeactivate);
    QApplication::sendEvent(&view,&lost);
    ASSERT_TRUE(activity.suspended());
    const auto before=transitions;
    QTest::keyPress(&view,Qt::Key_W);
    EXPECT_FALSE(activity.suspended());
    QTest::keyRelease(&view,Qt::Key_W);
    EXPECT_EQ(transitions,before+1);
    view.hide();
    QTest::keyClick(&view,Qt::Key_W);
    EXPECT_TRUE(activity.suspended());
}

TEST(ViewPerformance, VulkanIdleAndResume) {
    if (QGuiApplication::platformName()!="windows") GTEST_SKIP();
    const bool measure=qEnvironmentVariableIsSet("GAMS_IDLE_BENCH");
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto path=tmp.filePath("idle.map");
    ASSERT_NO_FATAL_FAILURE(makeWalkModels(tmp,path));
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    for (auto key : {"editor/render/nativePixels","editor/render/directPresent",
                     "editor/render/animateModels","editor/render/animateTextures"})
        prefs.setValue(key,true);
    for (auto key : {"editor/render/limitFps","editor/render/powerSaving","editor/navigation/walkMouseLook"})
        prefs.setValue(key,false);
    prefs.setValue("editor/render/backend","opengl");
    prefs.setValue("editor/render/modelDistance",0);
    prefs.sync();
    Window window;
    window.resize(1916,1040);
    window.show();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor=static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->openMap(path));
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    window.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    view->setFocus();
    editor->setPerspectivePose({-5920,0,64},0,0,85);
    struct Probe final : QObject {
        QElapsedTimer clock;
        QList<qint64> paints;
        bool eventFilter(QObject*,QEvent* ev) override {
            if (ev->type()==QEvent::Paint) paints.append(clock.nsecsElapsed()/1000);
            return ev->spontaneous() && (ev->type()==QEvent::MouseMove || ev->type()==QEvent::Wheel);
        }
    } probe;
    probe.clock.start();
    view->installEventFilter(&probe);
    auto run=[](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms,Qt::PreciseTimer,&loop,&QEventLoop::quit);
        loop.exec();
    };
    auto sample=[&](const char* phase,int ms,bool move=false) {
        probe.paints.clear();
        const auto start=QDateTime::currentMSecsSinceEpoch();
        probe.clock.restart();
        if (move) QTest::keyPress(view,Qt::Key_W);
        run(ms);
        if (move) QTest::keyRelease(view,Qt::Key_W);
        qInfo("idle_phase,%s,%lld,%lld,%lld,%lld,%d,%d",phase,start,QDateTime::currentMSecsSinceEpoch(),
              qint64(probe.paints.size()),probe.paints.value(0,-1),view->width(),view->height());
        if (measure) for (auto us : std::as_const(probe.paints)) qInfo("idle_paint,%s,%lld",phase,us);
        return probe.paints.size();
    };
    QWidget other;
    other.resize(180,100);
    auto background=[&](const char* phase) {
        other.show();
        other.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&other));
        ASSERT_FALSE(window.isActiveWindow());
        run(350);
        EXPECT_LE(sample(phase,measure ? 5000 : 650),1);
        other.hide();
        window.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
        view->setFocus();
    };
    run(650);
    EXPECT_GT(sample("map",measure ? 3000 : 450),2);
    if (measure) {
        run(2300);
        EXPECT_LE(sample("map_idle",4000),50);
    }
    ASSERT_NO_FATAL_FAILURE(background("map_bg"));
    EXPECT_GT(sample("map_back",500),2);
    QTest::keyClick(view,Qt::Key_F5);
    ASSERT_TRUE(editor->walkingPosition());
    run(900);
    ASSERT_TRUE(view->property("vulkanPresented").toBool());
    const auto* console=window.findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(console && console->toPlainText().contains("Vulkan"));
    qInfo() << console->toPlainText().split('\n').filter(uiText("F5 绘制方式 · "));
    const auto origin=editor->walkingPosition();
    EXPECT_GT(sample("f5",measure ? 3100 : 600),2);
    run(measure ? 1600 : 4100);
    const auto idle=sample("f5_idle",measure ? 5000 : 1000);
    EXPECT_GT(idle,1);
    EXPECT_LE(idle,measure ? 60 : 14);
    EXPECT_EQ(origin,editor->walkingPosition());
    EXPECT_GT(sample("wake",measure ? 5800 : 700,true),idle);
    EXPECT_NE(origin,editor->walkingPosition());
    run(600);
    const auto stopped=editor->walkingPosition();
    ASSERT_NO_FATAL_FAILURE(background("f5_bg"));
    EXPECT_EQ(stopped,editor->walkingPosition());
    EXPECT_GT(sample("f5_back",700,true),2);
    EXPECT_NE(stopped,editor->walkingPosition());
    run(500);
    auto presentWindow=[&]() -> QWindow* {
        for (auto* child : QGuiApplication::allWindows())
            if (child->parent()==window.windowHandle() && child->objectName()=="mapVulkanPresent")
                return child;
        return nullptr;
    };
    QPointer<QWindow> original=presentWindow();
    ASSERT_TRUE(original);
    const auto fullSize=original->size();
    auto compact=[&] {
        return original && !original->isVisible() && original->width() < fullSize.width()
               && original->height() < fullSize.height();
    };
    window.showMinimized();
    ASSERT_TRUE(QTest::qWaitFor([&]{return window.isMinimized();}));
    run(350);
    EXPECT_EQ(sample("minimized",measure ? 4000 : 600),0);
    if (!measure) {
        ASSERT_TRUE(original);
        EXPECT_EQ(original->size(),fullSize);
    } else EXPECT_TRUE(compact());
    const auto beforeResume=editor->walkingPosition();
    window.showNormal();
    window.activateWindow();
    ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
    view->setFocus();
    EXPECT_EQ(beforeResume,editor->walkingPosition());
    if (!measure) {
        QTest::keyPress(view,Qt::Key_W);
        EXPECT_TRUE(QTest::qWaitFor([&]{return editor->walkingPosition()!=beforeResume;},500));
        QTest::keyRelease(view,Qt::Key_W);
    }
    run(250);
    EXPECT_GT(sample("restored",700,true),2);
    EXPECT_TRUE(view->property("vulkanPresented").toBool());
    ASSERT_TRUE(original);
    EXPECT_EQ(original.data(),presentWindow());
    EXPECT_EQ(original->size(),fullSize);
    if (!measure) {
        run(1400);
        ASSERT_TRUE(original);
        EXPECT_EQ(original->size(),fullSize);
        window.showMinimized();
        ASSERT_TRUE(QTest::qWaitFor([&]{return window.isMinimized() && compact();},4000));
        window.showNormal();
        window.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
        view->setFocus();
        ASSERT_TRUE(QTest::qWaitFor([&]{
            return original && original->isVisible() && original->size()==fullSize &&
                   view->property("vulkanPresented").toBool();
        }));
        EXPECT_GT(sample("cold_restored",500,true),2);
        // Repeated minimizes just beyond two seconds should not continually
        // replace swapchain images, but a sustained one still releases them.
        window.showMinimized();
        ASSERT_TRUE(QTest::qWaitFor([&]{return window.isMinimized();}));
        run(2600);
        ASSERT_TRUE(original);
        EXPECT_EQ(original->size(),fullSize);
        ASSERT_TRUE(QTest::qWaitFor(compact,3500));
        window.showNormal();
        window.activateWindow();
        ASSERT_TRUE(QTest::qWaitForWindowActive(&window));
        view->setFocus();
        ASSERT_TRUE(QTest::qWaitFor([&]{
            return original && original->isVisible() && original->size()==fullSize &&
                   view->property("vulkanPresented").toBool();
        }));
    }
    QTest::keyClick(view,Qt::Key_Escape);
    EXPECT_FALSE(editor->walkingPosition());
    window.hide();
    EXPECT_FALSE(original);
    EXPECT_FALSE(presentWindow());
}

TEST(ViewPerformance, VulkanRepeatedDocumentBudget) {
    QFile file(qEnvironmentVariable("GAMS_VULKAN_BUDGET_CSV"));
    if (file.fileName().isEmpty()) GTEST_SKIP() << "Opt-in Vulkan map change pressure";
    ASSERT_TRUE(file.open(QIODevice::NewOnly|QIODevice::WriteOnly));
    QTextStream out(&file);
    out << "cycle,lit,frame,us,record_ms,finish_ms,gpu_ms,upload,texture,readback,cache,world,heap,private,hash\n";
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"}
        {"classname" "light" "origin" "0 0 0" "_light" "200 240 200 280"})").value());
    ASSERT_TRUE(draft.addBox({48,-32,-32},{64,32,32},"WALL"));
    ASSERT_TRUE(draft.addBox({-96,-8,-8},{-80,8,8},"WALL"));
    auto small = BrushScene::build(draft);
    auto big = small;
    auto behind = big.brushes.last();
    for (int i=2;i<24000;++i) {
        behind.index = i;
        big.brushes.append(behind);
    }
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera{{0,0,0},0,0};
    camera.largeCache = camera.cacheStaticBrushes = camera.spatialCulling = true;
    camera.profile = camera.batchTextures = camera.cacheDenseWorld = true;
    std::array<QImage,2> reference;
    const int cycles=qBound(24,qEnvironmentVariableIntValue("GAMS_DOCUMENT_CYCLES"),200);
    for (int i=0;i<cycles;++i) {
        const int lit=i%2;
        const auto& scene = lit ? small : big;
        WalkLighting lights(draft,small,{},WalkLighting::Shadows::DirectLight);
        camera.lighting = lit ? &lights : nullptr;
        QImage tile(1024,1024,QImage::Format_RGBA8888);
        tile.fill(lit ? Qt::green : Qt::red);
        const QHash<QString,QImage> textures{{"WALL",tile}};
        for (int j=0;j<12;++j) {
            camera.yaw = float(j%4);
            QElapsedTimer timer;
            timer.start();
            const auto image=renderMapGpu(gpu,scene,camera,{1004,647},textures,-1,-1,{},{},
                                          lit ? RenderStyle::LegacyLighting : RenderStyle::Textured,true);
            const auto us=timer.nsecsElapsed()/1000;
            ASSERT_FALSE(image.isNull());
            const auto stats=gpu.stats();
            if (!i && !j) std::cout << gpu.device().toStdString() << std::endl;
            if (i==1 && !j) EXPECT_NE(image,reference[0]);
            if (!j && i<2) reference[lit]=image;
            if (!(j%4)) EXPECT_EQ(image,reference[lit]);
            // prepareLitBrushes streams lit geometry on x86. Unlit worlds
            // and x64 lighting must still reuse the resident buffer.
            if (lit && sizeof(void*) < 8) {
                EXPECT_GT(stats.geometryBytes,0);
                EXPECT_EQ(gpu.staticBufferBytes(),0);
            } else if (j) {
                EXPECT_EQ(stats.geometryBytes,0);
                EXPECT_GT(gpu.staticBufferBytes(),0);
            } else {
                EXPECT_GT(stats.geometryBytes,0);
            }
            if (j) {
                EXPECT_EQ(stats.textureBytes,0);
            } else {
                EXPECT_GT(stats.textureBytes,0);
            }
            qint64 bytes=-1;
#ifdef Q_OS_WIN
            PROCESS_MEMORY_COUNTERS_EX usage{};
            ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
            bytes=qint64(usage.PrivateUsage);
#endif
            out << i << ',' << lit << ',' << j << ',' << us << ',' << stats.recordMs << ','
                << stats.finishMs << ',' << stats.gpuMs << ',' << stats.geometryBytes << ','
                << stats.textureBytes << ',' << stats.readbackBytes << ',' << stats.textureCache << ','
                << gpu.staticBufferBytes() << ',' << stats.heapUsage << ',' << bytes << ','
                << QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                                             image.sizeInBytes()),QCryptographicHash::Sha256).toHex() << '\n';
        }
        gpu.discardDocument();
        EXPECT_EQ(gpu.staticBufferBytes(),0);
        EXPECT_EQ(gpu.stats().textureCache,0);
        out.flush();
    }
}

TEST(ViewPerformance, ProgressiveMapOpen) {
    if (!qEnvironmentVariableIsSet("GAMS_FIRST_VIEW")) GTEST_SKIP();
    const int rows=qBound(0,qEnvironmentVariableIntValue("GAMS_FIRST_ROWS"),300);
    QTemporaryDir tmp;
    const auto path=tmp.filePath("large.map");
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path,23,false,true,false,rows));
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    for (auto key : {"extensions/staticBrushCache","editor/render/largeCache","editor/render/nativePixels",
                     "editor/render/batchTextures","editor/render/spatialCulling","editor/render/directPresent"})
        prefs.setValue(key,true);
    prefs.setValue("editor/render/backend","opengl");
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/farClip",0);
    prefs.setValue("editor/navigation/mouse",false);
    prefs.sync();
    Window window;
    window.resize(1600,940);
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor=static_cast<MapEditor*>(window.centralWidget());
    auto* view=editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view && studio);
    auto* modes=view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(6));
    QTest::qWait(120);
    struct Probe final : QObject {
        QElapsedTimer clock;
        qint64 first{},complete{};
        QList<qint64> paints;
        bool eventFilter(QObject* obj,QEvent* event) override {
            if (event->type()==QEvent::Paint) paints.append(clock.nsecsElapsed());
            if (event->type()==QEvent::DynamicPropertyChange &&
                static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName()=="openingPreview") {
                if (obj->property("openingPreview").toBool()) first=clock.nsecsElapsed();
                else if (first) complete=clock.nsecsElapsed();
            }
            return false;
        }
    } probe;
    QString renderer;
    qint64 rendered=0;
    editor->reportWalkRenderer=[&](const QString& device) {
        if (!rendered && !editor->brushScene().brushes.empty()) rendered=probe.clock.nsecsElapsed();
        renderer=device;
    };
    view->installEventFilter(&probe);
    const auto scans=editor->property("materialUsageScans").toInt();
#ifdef Q_OS_WIN
    auto memory=[](const char* stage) {
        PROCESS_MEMORY_COUNTERS_EX usage{};
        ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
        std::cout << "memory " << stage << " private " << usage.PrivateUsage
                  << " working " << usage.WorkingSetSize << " peak_working " << usage.PeakWorkingSetSize
                  << " peak_commit " << usage.PeakPagefileUsage << std::endl;
    };
    memory("start");
#endif
    probe.clock.start();
    ASSERT_TRUE(studio->openMap(path));
    const auto ready=probe.clock.nsecsElapsed();
    if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
        EXPECT_EQ(editor->property("materialUsageScans").toInt()-scans,1);
    ASSERT_EQ(editor->brushScene().brushes.size(),105880+640*rows);
    ASSERT_EQ(editor->brushScene().omitted,0);
    if (qEnvironmentVariableIsSet("GAMS_FIRST_REPLACE")) {
        view->repaint();
        ASSERT_TRUE(view->property("openingPreview").toBool());
        editor->setPerspectivePose({-5920,0,64},5,-35,85);
        view->repaint();
        ASSERT_TRUE(view->property("openingPreview").toBool());
        if (qEnvironmentVariableIsSet("GAMS_PREVIEW_TURNS")) {
            for (int i=0;i<32;++i) {
                editor->setPerspectivePose({-5920.f+2*i,0,64},float(i*11),-35,85);
                QElapsedTimer timer;
                timer.start();
                view->repaint();
                std::cout<<"preview_turn "<<i<<" ns="<<timer.nsecsElapsed()<<std::endl;
                ASSERT_TRUE(view->property("openingPreview").toBool());
            }
        }
        const auto small=tmp.filePath("replacement.map");
        auto base=MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
        ASSERT_TRUE(base);
        MapDraft draft(base.value());
        ASSERT_TRUE(draft.addBox({-64,-64,-8},{64,64,0},"GRID"));
        QFile file(small);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        const auto bytes=draft.document().originalBytes();
        ASSERT_EQ(file.write(bytes),bytes.size());
        file.close();
        ASSERT_TRUE(studio->openMap(small));
        QTest::qWait(500);
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            EXPECT_EQ(editor->property("materialUsageScans").toInt()-scans,2);
        EXPECT_EQ(editor->brushScene().brushes.size(),1);
        EXPECT_TRUE(bytes==studio->activeDraft()->document().originalBytes());
        EXPECT_FALSE(view->property("openingPreview").toBool());
        EXPECT_FALSE(view->property("openingPlanesReused").toBool());
        EXPECT_TRUE(view->property("vulkanPresented").toBool());
        editor->reportWalkRenderer={};
        return;
    }
    const auto original=studio->activeDraft()->document().originalBytes();
    const auto revision=studio->activeDraft()->revision();
    ASSERT_TRUE(QTest::qWaitFor([&]{return rendered && !view->property("openingPreview").toBool();},10000));
    ASSERT_TRUE(renderer.contains("Vulkan")) << renderer.toStdString();
    ASSERT_TRUE(view->property("vulkanPresented").toBool());
    const auto first=probe.first ? probe.first : rendered;
    const auto complete=probe.complete ? probe.complete : rendered;
    EXPECT_GT(probe.first,ready);
    EXPECT_GT(probe.complete,probe.first);
    EXPECT_TRUE(view->property("openingPlanesReused").toBool());
    std::cout << "open_us " << ready/1000 << " first_us " << (first-ready)/1000
              << " full_us " << (complete-ready)/1000 << " total_first_us " << first/1000
              << " total_full_us " << complete/1000 << " size " << view->width() << 'x' << view->height()
              << " brushes " << editor->brushScene().brushes.size() << std::endl;
    QTest::qWait(100);
#ifdef Q_OS_WIN
    memory("settled");
#endif
    const auto output=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    for (auto name : {"cameraView","topView","frontView","sideView"}) {
        auto* pane=editor->findChild<QWidget*>(name);
        ASSERT_TRUE(pane && pane->isVisible());
        ASSERT_TRUE(pane->grab().save(output+"/"+name+".png"));
    }
    editor->setPerspectivePose({-5920,0,64},0,-35,85);
    QTest::qWait(100);
    probe.paints.clear();
    for (int i=0;i<32;++i) {
        editor->setPerspectivePose({-5920.f+i*2,0,64},i*.25f,-35,85);
        view->repaint();
    }
    ASSERT_GE(probe.paints.size(),32);
    for (int i=1;i<probe.paints.size();++i)
        std::cout << "interval_us " << (probe.paints[i]-probe.paints[i-1])/1000 << std::endl;
    for (int i=0;i<8;++i) {
        QElapsedTimer click;
        click.start();
        QTest::mouseClick(view,Qt::LeftButton,{},view->rect().center());
        const auto us=click.nsecsElapsed()/1000;
        ASSERT_EQ(editor->selectedBrushes().size(),1);
        std::cout << "pick_us " << us << " index " << editor->selectedBrushes().begin()->second << std::endl;
        QTest::keyClick(view,Qt::Key_Escape);
        QApplication::processEvents();
    }
    EXPECT_EQ(studio->activeDraft()->revision(),revision);
    EXPECT_TRUE(original==studio->activeDraft()->document().originalBytes());
    RecordProperty("renderer",renderer.toStdString());
    editor->reportWalkRenderer={};
}

TEST(ViewPerformance, VulkanRoamingRoute) {
    if (!qEnvironmentVariableIsSet("GAMS_ROAM_QA")) GTEST_SKIP();
    QTemporaryDir tmp;
    const auto path=tmp.filePath("route.map");
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path,23,false,true,false,300));
    auto source=MapDocument::read(path);
    ASSERT_TRUE(source);
    const auto scene=BrushScene::build(MapDraft(source.value()));
    ASSERT_EQ(scene.brushes.size(),297880);
    ASSERT_EQ(scene.omitted,0);
    QImage tile(16,16,QImage::Format_ARGB32);
    tile.fill(QColor(145,185,97));
    const QHash<QString,QImage> textures{{"GRID",tile}};
    WalkGpu gpu(BrushApi::Vulkan);
    EditorCamera camera;
    camera.profile=camera.cacheStaticBrushes=camera.largeCache=camera.cacheDenseWorld=true;
    camera.spatialCulling=camera.batchTextures=true;
    camera.focalRatio=.54565f;
    const QSize pixels(500,322);
    auto draw=[&] {
        return renderMapGpu(gpu,scene,camera,pixels,textures,-1,-1,{},{},RenderStyle::Textured,false);
    };
    const auto directory=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    QFile csv(directory+"/route.csv");
    ASSERT_TRUE(csv.open(QIODevice::WriteOnly));
    QTextStream out(&csv);
    out << "step,elapsed_ns,visibility_ns,draws,triangles,chunks,culled,geometry,texture,cache\n";
    constexpr int steps=180;
    int previous=-1,changes=0;
    const int laps=qBound(3,qEnvironmentVariableIntValue("GAMS_ROAM_LAPS"),5000);
    QImage lapEnd;
    for (int i=-12;i<laps*steps;++i) {
        const int j=std::max(i,0)%steps;
        const float angle=j*2.f;
        const float t=angle*std::numbers::pi_v<float>/180.f;
        camera.eye={5800.f*std::sin(t),3800.f*std::sin(2*t),860.f+650.f*std::cos(t)};
        camera.yaw=angle+35;
        camera.pitch=-20.f+14.f*std::cos(2*t);
        camera.farClip=j<60 ? 4096.f : j<120 ? 16384.f : 0.f;
        camera.animationFrame=i+12;
        QElapsedTimer timer;
        timer.start();
        const auto frame=draw();
        const auto ns=timer.nsecsElapsed();
        ASSERT_FALSE(frame.isNull());
        if (i<0) continue;
        const auto stats=gpu.stats();
        ASSERT_GT(stats.chunks,1024);
        ASSERT_EQ(stats.geometryBytes,0);
        ASSERT_EQ(stats.textureBytes,0);
        ASSERT_EQ(stats.rebuilds,0);
        if (previous!=stats.culled) ++changes;
        previous=stats.culled;
        out << i << ',' << ns << ',' << qRound64(stats.visibilityMs*1.e6) << ',' << stats.draws << ','
            << stats.triangles << ',' << stats.chunks << ',' << stats.culled << ',' << stats.geometryBytes
            << ',' << stats.textureBytes << ',' << stats.textureCache << '\n';
        if (laps>3 && i%steps==steps-1) {
#ifdef Q_OS_WIN
            PROCESS_MEMORY_COUNTERS_EX usage{};
            ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
            std::cout << "lap " << i/steps << ' ' << usage.PrivateUsage << ' ' << usage.WorkingSetSize
                      << ' ' << stats.heapUsage << ' ' << stats.textureCache << ' ' << stats.bufferBytes << std::endl;
#endif
            if (i>=steps) EXPECT_EQ(frame,lapEnd);
            else lapEnd=frame.copy();
        }
        if (i<steps && i%15==0) {
            ASSERT_TRUE(frame.save(directory+QString("/pose-%1.png").arg(i)));
            camera.spatialCulling=false;
            EXPECT_EQ(draw(),frame) << i;
            camera.spatialCulling=true;
        }
    }
    EXPECT_GT(changes,steps);
    ASSERT_TRUE(gpu.device().contains("Vulkan"));
    RecordProperty("renderer",gpu.device().toStdString());
}

TEST(ViewPerformance, F5SessionStress) {
    QFile file(qEnvironmentVariable("GAMS_F5_STRESS_CSV"));
    if (file.fileName().isEmpty()) GTEST_SKIP() << "Opt-in F5 session stress";
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "phase,index,us,x,y,z,hud,private_bytes,input_tick,mouse_dx\n";
    const bool large = qEnvironmentVariableIntValue("GAMS_F5_LARGE")!=0;
    const bool profile = qEnvironmentVariableIsSet("GAMS_F5_PRESENT");
    auto stamp = []() -> qint64 {
#ifdef Q_OS_WIN
        LARGE_INTEGER now{}, frequency{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        return (now.QuadPart/frequency.QuadPart)*1000000 +
               (now.QuadPart%frequency.QuadPart)*1000000/frequency.QuadPart;
#else
        return 0;
#endif
    };
    const bool direct = qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT")!=0;
    const int laps = qBound(2,qEnvironmentVariableIntValue("GAMS_F5_LAPS"),500);
    const int duration = qBound(3000,qEnvironmentVariableIntValue("GAMS_F5_MS"),15000);
    const bool high = qEnvironmentVariableIntValue("GAMS_F5_HIGH")!=0;
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto path = tmp.filePath("f5.map");
    const bool models=qEnvironmentVariableIntValue("GAMS_F5_MODELS")!=0;
    const int rows = qBound(1,qEnvironmentVariableIntValue("GAMS_F5_MODEL_ROWS"),29);
    const int extraRows = large && !models ? qBound(0,qEnvironmentVariableIntValue("GAMS_F5_EXTRA_ROWS"),300) : 0;
    if (models) { ASSERT_NO_FATAL_FAILURE(makeWalkModels(tmp,path,rows)); }
    else { ASSERT_NO_FATAL_FAILURE(makeTerrain(path,large ? 23 : 0,false,true,false,extraRows)); }
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("editor/render/directPresent",direct);
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/powerSaving",false);
    prefs.setValue("editor/render/animateTextures",true);
    prefs.setValue("editor/render/animateModels",true);
    prefs.setValue("editor/render/farClip",32768);
    prefs.setValue("editor/navigation/walkMouseLook",false);
    prefs.setValue("editor/navigation/sensitivity",10);
    prefs.setValue("editor/navigation/mouse",true);
    if (models) {
        const bool compat=qEnvironmentVariableIntValue("GAMS_F5_COMPAT")!=0;
        for (auto key : {"extensions/staticBrushCache","editor/render/largeCache",
                         "editor/render/batchTextures","editor/render/spatialCulling"})
            prefs.setValue(key,!compat);
        prefs.setValue("editor/render/modelDistance",0);
        prefs.setValue("editor/render/farClip",0);
        prefs.setValue("editor/render/backend","opengl");
        prefs.setValue("extensions/viewRenderer","opengl");
        prefs.sync();
    }
    Window window;
    window.resize(models ? QSize(1916,1040) : high ? QSize(2560,1440) : QSize(1600,940));
    window.show();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->openMap(path));
    ASSERT_EQ(editor->brushScene().brushes.size(),models ? 4168 : large ? 105880+640*extraRows : 35881);
    ASSERT_EQ(editor->brushScene().omitted,0);
    if (profile) std::cout << "F5 scene ready " << stamp() << " fans=" << (models ? 70*rows : 0) << std::endl;
    const auto original = studio->activeDraft()->document().originalBytes();
    const auto revision = studio->activeDraft()->revision();
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    auto* mode = view->findChild<QComboBox*>("viewportModePicker");
    auto* fps = view->findChild<QLabel*>("walkFpsReadout");
    auto* console = window.findChild<QPlainTextEdit*>("console");
    ASSERT_TRUE(mode && fps && console);
    mode->activated(mode->findData(models ? 0 : 6));
    editor->setPerspectivePose({-5920,0,64},0,0,85);
#ifdef GAMS_QA_TRACE
    QaTrace recorder(view);
    const auto tracePath=qEnvironmentVariable("GAMS_F5_TRACE");
    if (!tracePath.isEmpty()) ASSERT_TRUE(recorder.start(tracePath));
#endif
    QTest::qWait(250);
    if (!window.isActiveWindow()) QApplication::setActiveWindow(&window);
    view->setFocus();
    if (qEnvironmentVariableIsSet("GAMS_PANE_HASH")) {
        for (const auto* name : {"topView","frontView","sideView","cameraView"}) {
            auto* pane=editor->findChild<QWidget*>(name);
            ASSERT_TRUE(pane && pane->isVisible());
            QImage pixels(pane->size(),QImage::Format_RGB32);
            pixels.fill(Qt::black);
            pane->render(&pixels,{}, {},QWidget::DrawWindowBackground);
            std::cout << "pane_hash " << name << ' ' << QCryptographicHash::hash(
                QByteArrayView(reinterpret_cast<const char*>(pixels.constBits()),pixels.sizeInBytes()),
                QCryptographicHash::Sha256).toHex().constData() << std::endl;
        }
    }
    if (profile && large && !models) {
        editor->setPerspectivePose({-5920,0,64},0,-35,85);
        view->repaint();
        QTest::qWait(120);
        const auto at = view->rect().center();
        BrushKeys selected;
        for (int i=0; i<3; ++i) {
            QElapsedTimer click;
            click.start();
            QTest::mouseClick(view,Qt::LeftButton,{},at);
            const auto us = click.nsecsElapsed()/1000;
            ASSERT_EQ(editor->selectedBrushes().size(),1);
            if (!i) selected = editor->selectedBrushes();
            EXPECT_EQ(editor->selectedBrushes(),selected);
            std::cout << "pick " << i << " us=" << us << " brush=" << selected.cbegin()->second << std::endl;
            QTest::keyClick(view,Qt::Key_Escape);
            QTest::qWait(40);
        }
        editor->setPerspectivePose({-5920,0,64},0,0,85);
        QTest::qWait(150);
    }
    struct Probe final : QObject {
        struct Frame { qint64 us; QVector3D pos; int hud, tick, dx; };
        int tick{}, dx{};
        QList<Frame> frames;
        QElapsedTimer clock;
        MapEditor* editor{};
        QLabel* fps{};
        bool eventFilter(QObject*,QEvent* event) override {
            // Only the scripted turn and jump sequence should move the view.
            if (event->spontaneous() && (event->type()==QEvent::Wheel || event->type()==QEvent::MouseMove))
                return true;
            if (event->type()==QEvent::Paint) {
                const auto t = clock.nsecsElapsed()/1000;
                if (auto p=editor->walkingPosition())
                    frames.append({t,*p,fps->text().section(' ',0,0).toInt(),tick,dx});
            }
            return false;
        }
    } probe;
    probe.editor = editor;
    probe.fps = fps;
    probe.frames.reserve(5000);
    auto run = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms,Qt::PreciseTimer,&loop,&QEventLoop::quit);
        loop.exec();
    };
    auto toggle = [&](bool entering,int lap) {
        if (!window.isActiveWindow()) QApplication::setActiveWindow(&window);
        view->setFocus();
        QElapsedTimer clock;
        clock.start();
        QTest::keyClick(view,entering || lap%2 ? Qt::Key_F5 : Qt::Key_Escape);
        const auto keyUs=clock.nsecsElapsed()/1000;
        QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
        const auto us = clock.nsecsElapsed()/1000;
        if (profile) std::cout << "toggle entering=" << entering << " key_us=" << keyUs
                               << " repaint_us=" << us-keyUs << std::endl;
        ASSERT_EQ(bool(editor->walkingPosition()),entering);
        ASSERT_EQ(fps->isVisible(),entering);
        run(70);
        qint64 bytes = -1;
#ifdef Q_OS_WIN
        PROCESS_MEMORY_COUNTERS_EX usage{};
        if (GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage))
            bytes = qint64(usage.PrivateUsage);
#endif
        if (laps>4)
            std::cout << "toggle_heap " << lap << ' ' << int(entering) << ' '
                      << view->property("vulkanHeapBytes").toLongLong() << std::endl;
        csv << (entering ? "enter" : "exit") << ',' << lap << ',' << us << ",,,,," << bytes << ",,\n";
        csv.flush();
        EXPECT_EQ(view->property("vulkanPresented").toBool(),direct);
        EXPECT_EQ(studio->activeDraft()->revision(),revision);
    };
    ASSERT_NO_FATAL_FAILURE(toggle(true,0));
    const auto lines = console->toPlainText().split('\n').filter(uiText("F5 绘制方式 · "));
    ASSERT_FALSE(lines.isEmpty());
    ASSERT_TRUE(lines.last().contains("Vulkan"));
    std::cout << lines.last().toStdString() << " view=" << view->width() << 'x' << view->height()
              << " brushes=" << editor->brushScene().brushes.size() << " direct=" << direct << std::endl;
    const auto initialReports = lines.size();
    run(1100);
    auto phase = [&](const char* name,bool walk,bool turn,bool jump) {
#ifdef GAMS_QA_TRACE
        if (!tracePath.isEmpty()) recorder.action(name,1);
#endif
        const auto center = view->rect().center();
        probe.tick = probe.dx = 0;
        QTimer input;
        input.setTimerType(Qt::PreciseTimer);
        if (walk) QTest::keyPress(view,Qt::Key_W);
        if (turn) QTest::mousePress(view,Qt::RightButton,{},center);
        auto sendInput = [&] {
            const int i = ++probe.tick;
            if (turn) {
                probe.dx = 5*(36-std::abs((i+36)%144-72));
                const auto at = center+QPoint(probe.dx,0);
                QMouseEvent move(QEvent::MouseMove,at,view->mapToGlobal(at),Qt::NoButton,Qt::RightButton,{});
                QApplication::sendEvent(view,&move);
            }
            if (jump) {
                switch (i%150) {
                case 1: QTest::keyPress(view,Qt::Key_Space); break;
                case 6: QTest::keyRelease(view,Qt::Key_Space); break;
                case 16: QTest::keyPress(view,Qt::Key_Control); break;
                case 90: QTest::keyRelease(view,Qt::Key_Control); break;
                }
            }
        };
        QObject::connect(&input,&QTimer::timeout,view,[&] {
            // Slow frames coalesce Qt timeouts. Replay the missing scripted
            // packets in order, without changing input handling in the app.
            const int target = extraRows ? int(qMin<qint64>(duration,probe.clock.elapsed())/8) : probe.tick+1;
            while (probe.tick<target) sendInput();
        });
        probe.frames.clear();
        probe.clock.start();
        view->installEventFilter(&probe);
        if (turn || jump) input.start(8);
        const auto beginUs = profile ? stamp() : 0;
        run(duration);
        if (profile) std::cout << "phase_qpc_us " << name << ' ' << beginUs << ' ' << stamp() << std::endl;
#ifdef GAMS_QA_TRACE
        if (!tracePath.isEmpty()) recorder.action(name,0);
#endif
        input.stop();
        view->removeEventFilter(&probe);
        if (turn) QTest::mouseRelease(view,Qt::RightButton,{},center);
        if (jump) {
            QTest::keyRelease(view,Qt::Key_Space);
            QTest::keyRelease(view,Qt::Key_Control);
        }
        if (walk) QTest::keyRelease(view,Qt::Key_W);
        ASSERT_TRUE(editor->walkingPosition());
        ASSERT_GT(probe.frames.size(),2) << name << " active=" << window.isActiveWindow()
            << " visible=" << view->isVisible() << " minimized=" << window.isMinimized()
            << " focus=" << view->hasFocus() << " presented=" << view->property("vulkanPresented").toBool();
        int index = 0;
        float peak = 0;
        int steadyHud = 0, aboveLimit = 0;
        for (const auto& f : std::as_const(probe.frames)) {
            if (f.us >= 1000000) {
                ++steadyHud;
                if (f.hud > std::clamp(qCeil(view->screen()->refreshRate()),100,240)+4) ++aboveLimit;
            }
            csv << name << ',' << index++ << ',' << f.us << ',' << f.pos.x() << ',' << f.pos.y()
                << ',' << f.pos.z() << ',' << f.hud << ",," << f.tick << ',' << f.dx << '\n';
            peak = qMax(peak,f.pos.z());
        }
        csv.flush();
        std::cout << name << " paints=" << index << " input=" << probe.tick << " maxZ=" << peak << std::endl;
        if (jump) EXPECT_GT(peak,50);
        if (walk) EXPECT_GT((probe.frames.last().pos-probe.frames.first().pos).length(),100);
        if (walk && turn) {
            EXPECT_TRUE(std::any_of(probe.frames.cbegin(),probe.frames.cend(),[&](const auto& frame) {
                return std::abs(frame.pos.y()-probe.frames.first().pos.y()) > 10;
            })) << "Flight must follow the turned camera";
        }
        if (turn) EXPECT_GT(probe.tick,100);
        // The label samples fresh frames in half-second windows. Do not
        // mistake cached Qt expose events for extra simulation frames.
        EXPECT_GT(steadyHud,0) << name;
        EXPECT_EQ(aboveLimit,0) << name;
        EXPECT_EQ(view->property("vulkanPresented").toBool(),direct);
    };
    ASSERT_NO_FATAL_FAILURE(phase("idle",false,false,false));
    ASSERT_NO_FATAL_FAILURE(phase("walk",true,false,false));
    ASSERT_NO_FATAL_FAILURE(phase("jumpDuck",true,false,true));
    ASSERT_NO_FATAL_FAILURE(phase("turn",false,true,false));
    const auto walkingRect = view->geometry();
    QTest::keyClick(view,Qt::Key_V);
    ASSERT_NO_FATAL_FAILURE(phase("flightTurn",true,true,false));
    const int soak = qBound(0,qEnvironmentVariableIntValue("GAMS_F5_SOAK"),240);
    for (int i=0;i<soak;++i) {
        ASSERT_NO_FATAL_FAILURE(phase("rotate",false,true,false));
#ifdef Q_OS_WIN
        PROCESS_MEMORY_COUNTERS_EX usage{};
        ASSERT_TRUE(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage));
        std::cout << "memory " << i << ' ' << usage.PrivateUsage << ' ' << usage.WorkingSetSize
                  << ' ' << view->property("vulkanHeapBytes").toLongLong()
                  << ' ' << view->property("residentTextureBytes").toLongLong() << std::endl;
#endif
    }
    if (profile && models && rows>=6) {
        const auto* warning = window.findChild<QAction*>("modelPreloadWarning");
        ASSERT_TRUE(warning);
        if (warning->isVisible()) {
            const auto labels = editor->findChildren<QLabel*>();
            EXPECT_TRUE(std::any_of(labels.cbegin(),labels.cend(),[&](const QLabel* label) {
                return label->isVisible() && label->text().contains(warning->text());
            }));
            std::cout << "flight viewport " << walkingRect.width() << 'x' << walkingRect.height()
                      << " -> " << view->width() << 'x' << view->height() << std::endl;
        }
    }
    EXPECT_EQ(console->toPlainText().split('\n').filter(uiText("F5 绘制方式 · ")).size(),initialReports);
    ASSERT_NO_FATAL_FAILURE(toggle(false,0));
    for (int i=1;i<laps;++i) {
        ASSERT_NO_FATAL_FAILURE(toggle(true,i));
        ASSERT_NO_FATAL_FAILURE(toggle(false,i));
    }
    EXPECT_EQ(studio->activeDraft()->document().originalBytes(),original);
    // Each transition back from the 3D editor announces F5 once. Verify
    // the backend never changes or emits additional mid-session reports.
    const auto reports=console->toPlainText().split('\n').filter(uiText("F5 绘制方式 · "));
    EXPECT_EQ(reports.size(),initialReports+laps-1);
    for (const auto& line : reports) EXPECT_EQ(line,lines.last());
#ifdef GAMS_QA_TRACE
    if (!tracePath.isEmpty()) recorder.stop();
#endif
}

TEST(ViewPerformance, VulkanTerrainModeSwitch) {
    const auto path = qEnvironmentVariable("GAMS_VULKAN_SWITCH_CSV");
    if (path.isEmpty()) GTEST_SKIP() << "Opt-in Vulkan terrain mode timing";
    const auto scenario = qEnvironmentVariable("GAMS_VK_STRESS");
    const bool stress = !scenario.isEmpty();
    const int laps = stress ? qEnvironmentVariableIntValue("GAMS_VK_LAPS") : 8;
    ASSERT_TRUE(!stress || scenario=="reset" || scenario=="repeat" || scenario=="resize" ||
                scenario=="small" || scenario=="large");
    ASSERT_GE(laps,1);
    ASSERT_LE(laps,1000);
    const int columns = scenario=="large" ? 23 : scenario=="small" ? 4 : 0;
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto map = tmp.filePath("terrain.map");
    ASSERT_NO_FATAL_FAILURE(makeTerrain(map,columns));
    const auto doc = MapDocument::read(map);
    ASSERT_TRUE(doc);
    const auto scene = BrushScene::build(MapDraft(doc.value(),map));
    ASSERT_EQ(scene.brushes.size(),columns==23 ? 105880 : columns==4 ? 1840 : 35881);
    ASSERT_EQ(scene.omitted,0);
    QImage grid(32,32,QImage::Format_ARGB32);
    for (int y=0;y<32;++y)
        for (int x=0;x<32;++x) grid.setPixel(x,y,qRgb(48+x*6,48+y*6,96));
    const QHash<QString,QImage> textures{{"GRID",grid}};
    EditorCamera camera;
    camera.profile = camera.largeCache = camera.cacheStaticBrushes = camera.cacheDenseWorld = true;
    camera.farClip = 32768;
    WalkGpu gpu;
    QFile output(path);
    ASSERT_TRUE(output.open(QIODevice::NewOnly|QIODevice::WriteOnly));
    QTextStream csv(&output);
    csv << "phase,lap,ms,bytes,sha256";
    if (stress) csv << ",width,height,private_bytes,heap_bytes,record_ms,finish_ms,draws,lines,triangles";
    csv << '\n';
    QElapsedTimer timer;
    for (int lap=-1;lap<laps;++lap) {
        if (lap<0 || !stress || scenario=="reset") gpu.discardDocument();
        const auto size = scenario=="resize" && lap%2==0 ? QSize(1920,1080) : QSize(1004,647);
        camera.eye = {-9700,0,3900};
        camera.pitch = -22;
        camera.yaw = 0;
        auto draw = [&](const char* phase, RenderStyle style, bool reuse=false) {
            timer.start();
            const auto image = renderMapGpu(gpu,scene,camera,size,textures,-1,-1,{},{},style,true);
            const auto ms = timer.nsecsElapsed()/1.e6;
            ASSERT_FALSE(image.isNull());
            const auto stats = gpu.stats();
            const auto bytes = stats.geometryBytes;
            const bool firstPair = (lap<0 || !stress || scenario=="reset") &&
                (QByteArrayView(phase)=="wire" || QByteArrayView(phase)=="texture");
            if (firstPair) EXPECT_GT(bytes,0);
            else if (reuse || qEnvironmentVariableIsSet("GAMS_REQUIRE_MODE_CACHE")) EXPECT_EQ(bytes,0);
            else EXPECT_EQ(bytes==0,stats.rebuilds==0);
            csv << phase << ',' << lap << ',' << ms << ',' << bytes << ','
                << QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                    image.sizeInBytes()),QCryptographicHash::Sha256).toHex();
            if (stress) {
                qint64 processBytes = -1;
#ifdef Q_OS_WIN
                PROCESS_MEMORY_COUNTERS_EX usage{};
                if (GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&usage),sizeof usage))
                    processBytes = qint64(usage.PrivateUsage);
#endif
                csv << ',' << size.width() << ',' << size.height() << ',' << processBytes << ',' << stats.heapUsage
                    << ',' << stats.recordMs << ',' << stats.finishMs << ',' << stats.draws << ',' << stats.lines
                    << ',' << stats.triangles;
            }
            csv << '\n';
        };
        ASSERT_NO_FATAL_FAILURE(draw("wire",RenderStyle::Wireframe));
        if (lap<0) {
            std::cout << gpu.device().toStdString() << std::endl;
            ASSERT_TRUE(gpu.device().contains("Vulkan"));
        }
        ASSERT_NO_FATAL_FAILURE(draw("texture",RenderStyle::Textured));
        ASSERT_NO_FATAL_FAILURE(draw("shade",RenderStyle::Shaded,true));
        camera.eye = {-5900,0,110};
        camera.pitch = 0;
        ASSERT_NO_FATAL_FAILURE(draw("move",RenderStyle::Shaded,true));
        ASSERT_NO_FATAL_FAILURE(draw("rewire",RenderStyle::Wireframe));
        ASSERT_NO_FATAL_FAILURE(draw("retexture",RenderStyle::Textured));
        if (stress) csv.flush();
    }
}

TEST(ViewPerformance, PointLinkMaskPreservesGapsAndHonorsHiddenAndTransparentBrushes) {
    QList<SceneBrush> geometry;
    BrushKeys keys;
    for (int i=0;i<256;++i) {
        SceneBrush box{};
        box.entity=0;
        box.index=i;
        const int x=i==253 ? -12 : i==254 ? 10 : i==255 ? 24 : -26;
        box.low={float(x),-3,-3};
        box.high=box.low+QVector3D(6,6,6);
        if (i==253) box.displayGroups=ClipGroup;
        if (i==254) { box.renderMode=2; box.renderAmount=0; }
        if (i!=255) keys.insert({0,i});
        geometry.append(box);
    }
    auto parts=std::make_shared<PointLinkSet>(geometry,keys,ClipGroup);
    ASSERT_EQ(parts->targets.size(),1);
    EXPECT_EQ(parts->targets.first().index,255);
    ASSERT_EQ(parts->selected.size(),254);
    PointLinkProjection view{{96,64},2.,0,1,1.f,{},{0,-48,0},90,0,.5f,0,false,true};
    pointLink::Layer layer{parts,view,pointLink::Kind::Move,{4,0,0}};
    auto image=layer.overview();
    const auto ink=image.pixelColor(29,32);
    EXPECT_GT(ink.alpha(),0);
    EXPECT_LT(ink.alpha(),255);
    EXPECT_EQ(image.pixelColor(65,32),ink);
    for (int x : {23,43,48,79}) EXPECT_EQ(image.pixelColor(x,32).alpha(),0);
    layer.view.perspective=true;
    image=layer.overview();
    EXPECT_EQ(image.pixelColor(29,32),ink);
    EXPECT_EQ(image.pixelColor(65,32).alpha(),0);
    layer.view.opacity=false;
    EXPECT_EQ(layer.overview().pixelColor(65,32),ink);
    layer.view.farClip=16;
    EXPECT_EQ(layer.overview().pixelColor(29,32).alpha(),0);
}

TEST(ViewPerformance, PointLinkDetailFollowsSlopesAndPreservesFillAndGaps) {
    pointLink::Layer layer{};
    for (double scale : {1.,1.5,2.}) {
        layer.view.ratio=scale;
        QImage image(QSize(32,24)*scale,QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPolygonF slope{{3,3},{15,3},{3,15}};
        for (auto& xy : slope) xy/=scale;
        ASSERT_TRUE(layer.smallFace(image,slope));
        auto alpha=[&](int x,int y){ return qAlpha(image.pixel(x,y)); };
        EXPECT_EQ(alpha(6,6),38);
        EXPECT_GT(alpha(8,9),150);
        EXPECT_EQ(alpha(12,12),0);
        // At higher pixel ratios the cap reaches the next physical pixel.
        EXPECT_EQ(alpha(2,16),scale==1. ? 0 : scale==1.5 ? 11 : 107);
        EXPECT_EQ(alpha(2,17),0);
        EXPECT_EQ(alpha(18,4),0);
        std::reverse(slope.begin(),slope.end());
        ASSERT_TRUE(layer.smallFace(image,slope));
        EXPECT_GT(alpha(6,6),38);
        EXPECT_EQ(alpha(12,12),0);
        EXPECT_TRUE(layer.smallFace(image,{{-2,20},{2,20},{2,26}}));
        EXPECT_GT(qAlpha(image.pixel(int(scale),int(21*scale))),0);
        EXPECT_FALSE(layer.smallFace(image,{{0,0},{30,0},{0,23}}));
    }
}

TEST(ViewPerformance, PointLinkDenseUploadMatchesOrdinaryVulkanWithMixedTextures) {
    if (QGuiApplication::platformName()=="offscreen") GTEST_SKIP();
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({64,-25,-9},{72,-9,9},"A"));
    ASSERT_TRUE(draft.addBox({64,-7,-9},{72,7,9},"B"));
    ASSERT_TRUE(draft.addBox({64,9,-9},{72,25,9},"B"));
    ASSERT_TRUE(draft.addBox({-128,-8,0},{-112,8,8},"A"));
    auto scene=BrushScene::build(draft);
    BrushKeys selection{{0,0},{0,2}};
    const auto behind=scene.brushes.last();
    for (int i=4;i<32770;++i) {
        auto copy=behind;
        copy.index=i;
        scene.brushes.append(copy);
        selection.insert({0,i});
    }
    QImage tile(16,16,QImage::Format_RGB32);
    tile.fill(Qt::blue);
    tile.setPixelColor(2,3,Qt::yellow);
    QHash<QString,QImage> textures{{"A",tile}};
    tile.fill(Qt::green);
    textures.insert("B",tile);
    EditorCamera camera;
    camera.pitch=camera.yaw=0;
    camera.cacheStaticBrushes=camera.largeCache=camera.filter=true;
    for (auto style : {RenderStyle::Shaded,RenderStyle::Textured}) {
        // Frame zero forces the general path. Neither material is animated.
        auto draw=[&](int frame,const BrushKeys& keys) {
            WalkGpu gpu;
            camera.animationFrame=frame;
            return renderMapGpu(gpu,scene,camera,{256,144},textures,-1,-1,keys,{},style,true);
        };
        auto image=draw(-1,selection);
        ASSERT_FALSE(image.isNull());
        EXPECT_EQ(image,draw(0,selection));
        EXPECT_NE(image,draw(-1,{}));
    }
}

// Time actual mouse events and all four paints separately from generating/reading the sample.
TEST(ViewPerformance, PointLinkTerrainPreview) {
    const auto out = qEnvironmentVariable("GAMS_ALIGN_PERF");
    if (out.isEmpty()) GTEST_SKIP() << "Opt-in synthetic alignment benchmark";
    const int columns = qEnvironmentVariableIntValue("GAMS_ALIGN_COLUMNS");
    ASSERT_TRUE(columns==4 || columns==12 || columns==23);
    QTemporaryDir temp;
    const auto path = temp.filePath("align.map");
    ASSERT_TRUE(temp.isValid());
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path,columns,false,false,true));
    QString renderer;
    Window w;
    w.resize(1916,1040);
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    editor->reportWalkRenderer = [&](const QString& r){ renderer=r; };
    w.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&w));
    ASSERT_TRUE(studio->openMap(path));
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* link = editor->findChild<QPushButton*>("pointLinkButton");
    auto* help = editor->findChild<QLabel*>("pointLinkHelp");
    ASSERT_TRUE(top && camera && link && help);
    QTest::qWait(200);
    editor->frame();
    QTest::qWait(300);
    ASSERT_TRUE(renderer.contains("Vulkan"));
    const auto& scene = editor->brushScene();
    const auto before = scene.brushes;
    const int count = columns==23 ? 105881 : columns==12 ? 35881 : 1841;
    ASSERT_EQ(before.size(),count+1);
    const auto original = studio->activeDraft()->document().originalBytes();
    const auto rev = studio->activeDraft()->revision();
    auto low = before.first().low, high = before.first().high;
    for (const auto& b : before) for (int i=0;i<3;++i) {
        low[i]=std::min(low[i],b.low[i]);
        high[i]=std::max(high[i],b.high[i]);
    }
    const auto center = (high+low)*.5f, span = high-low;
    // A narrow high-DPI pane may fit the map at less than .01 pixels per unit.
    const auto minimum=std::min(.01f,.9f*std::min(top->width(),top->height())/262144.f);
    const auto scale = std::clamp(.82f*std::min(top->width()/span.x(),top->height()/span.y()),minimum,2.f);
    auto at = [&](float x,float y) {
        return QPoint(qRound(top->width()*.5+(x-center.x())*scale),qRound(top->height()*.5-(y-center.y())*scale));
    };
    const int x=columns*512+1024;
    QTest::mousePress(top,Qt::LeftButton,{},QPoint(4,4));
    QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(at(x+512,0).x(),top->height()-4));
    auto selected = [&] {
        for (auto* label : editor->findChildren<QLabel*>())
            if (label->text().section('\n',0,0).contains(QString::number(count))) return true;
        return false;
    };
    ASSERT_TRUE(QTest::qWaitFor(selected,15000)) << top->width() << "x" << top->height() << " scale " << scale;
    QTest::qWait(400);
    ASSERT_TRUE(link->isVisible());
    qInfo() << "alignment" << count << renderer << top->size() << camera->size() << scale;
    MotionProbe grid, view;
    grid.clock.start();
    view.clock.start();
    top->installEventFilter(&grid);
    camera->installEventFilter(&view);
    QFile csv(out+".csv");
    ASSERT_TRUE(csv.open(QIODevice::WriteOnly));
    csv.write("phase,index,input_us,total_us,grid_paints,camera_paints\n");
    auto timed = [&](QByteArray phase,int index,auto input) {
        const auto g=grid.starts.size(), v=view.starts.size();
        QElapsedTimer clock;
        clock.start();
        input();
        const auto returned=clock.nsecsElapsed()/1000;
        QApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
        const auto total=clock.nsecsElapsed()/1000;
        csv.write(phase+','+QByteArray::number(index)+','+QByteArray::number(returned)+','+QByteArray::number(total)+','+
                  QByteArray::number(grid.starts.size()-g)+','+QByteArray::number(view.starts.size()-v)+'\n');
        csv.flush();
    };
    auto hover = [&](QPoint pos) {
        QMouseEvent event(QEvent::MouseMove,pos,top->mapToGlobal(pos),Qt::NoButton,Qt::NoButton,{});
        QApplication::sendEvent(top,&event);
    };
    const auto originalSize=top->size();
    timed("start",0,[&]{link->click();});
    EXPECT_EQ(top->size(),originalSize);
    const auto source=at(x,0);
    for (int i=0;i<4;++i)
        timed("source",i,[&]{hover(at(x,i%2 ? 0 : -1024));});
    timed("pick",0,[&]{QTest::mouseClick(top,Qt::LeftButton,{},source);});
    ASSERT_TRUE(help->text().contains("2/2")) << help->text().toStdString();
    const QPoint target[] = {at(x+1024,1024),at(x+2048,1024),at(x+1024,-1024),at(x+2048,-1024)};
    const int samples=std::max(4,qEnvironmentVariableIntValue("GAMS_ALIGN_SAMPLES"));
    for (int i=0;i<samples;++i) {
        timed("hover",i,[&]{hover(target[i%4]);});
        ASSERT_TRUE(help->text().contains(QString("%1 %2 128").arg(i%2 ? 2048 : 1024).arg(i%4<2 ? 1024 : -1024)));
        if (i==0) ASSERT_TRUE(w.grab().save(out+".png"));
    }
    for (int i=0;i<8;++i)
        timed("miss",i,[&]{hover(at(scale<.01f ? x-2048 : x+512,i*32));});
    EXPECT_FALSE(help->text().contains("位移"));
    ASSERT_EQ(studio->activeDraft()->revision(),rev);
    ASSERT_EQ(studio->activeDraft()->document().originalBytes(),original);
    timed("return",0,[&]{hover(target[0]);});
    if (qEnvironmentVariableIsSet("GAMS_ALIGN_DETAIL")) {
        ASSERT_TRUE(qEnvironmentVariableIsSet("GAMS_VIEW_TRACE"));
        auto settled=[&] {
            for (auto* name : {"topView","frontView","sideView","cameraView"}) {
                auto* pane=editor->findChild<QWidget*>(name);
                if (!pane || !pane->property("alignmentDetailed").toBool()) return false;
            }
            return true;
        };
        QElapsedTimer detail;
        detail.start();
        ASSERT_TRUE(QTest::qWaitFor(settled,30000));
        qInfo() << "alignment detail-ms" << detail.nsecsElapsed()/1.e6;
        EXPECT_TRUE(w.grab().save(out+"-detail.png"));
        const auto stable=top->grab().toImage();
        timed("replace",0,[&]{hover(target[2]);});
        EXPECT_FALSE(settled());
        QTest::qWait(100);
        timed("replace",1,[&]{hover(target[0]);});
        detail.restart();
        ASSERT_TRUE(QTest::qWaitFor(settled,30000));
        qInfo() << "alignment replace-ms" << detail.nsecsElapsed()/1.e6;
        EXPECT_EQ(stable,top->grab().toImage());
        EXPECT_TRUE(help->text().contains("1024 1024 128"));
        EXPECT_EQ(studio->activeDraft()->revision(),rev);
        for (int i=0;i<12;++i) {
            timed("interactive",i,[&]{hover(target[(i+1)%4]);});
            QTest::qWait(i%3==0 ? 105 : 10);
            ASSERT_TRUE(help->text().contains(QString("%1 %2 128").arg(i%2 ? 1024 : 2048).arg((i+1)%4<2 ? 1024 : -1024)));
        }
        QTest::keyClick(top,Qt::Key_Escape);
        QTest::qWait(120);
        EXPECT_FALSE(link->isChecked());
        ASSERT_EQ(studio->activeDraft()->revision(),rev);
        link->click();
        QTest::mouseClick(top,Qt::LeftButton,{},source);
        hover(target[0]);
        QTest::qWait(100);
        EXPECT_TRUE(help->text().contains("1024 1024 128"));
    }
    if (qEnvironmentVariableIsSet("GAMS_ALIGN_ABANDON")) {
        hover(target[1]);
        QTest::qWait(550);
        QTest::keyClick(top,Qt::Key_Escape);
        EXPECT_FALSE(link->isChecked());
        QTest::qWait(1200);
        ASSERT_EQ(studio->activeDraft()->revision(),rev);
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),original);
        link->click();
        QTest::mouseClick(top,Qt::LeftButton,{},source);
        hover(target[2]);
        QTest::qWait(1800);
        timed("abandon",0,[&]{hover(target[0]);});
        EXPECT_TRUE(help->text().contains("1024 1024 128"));
    }
    const auto hold=qEnvironmentVariableIntValue("GAMS_ALIGN_HOLD_MS");
    if (hold>0) {
        QTest::qWait(hold);
        EXPECT_EQ(studio->activeDraft()->revision(),rev);
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),original);
        EXPECT_FALSE(editor->hasPendingEdit());
    }
    if (qEnvironmentVariableIsSet("GAMS_ALIGN_DIRECT")) {
        // No move event at the destination. The first chance to know the
        // requested translation is the actual press, even on a slow machine.
        QTest::keyClick(top,Qt::Key_Escape);
        link->click();
        QTest::mouseClick(top,Qt::LeftButton,{},source);
        ASSERT_TRUE(help->text().contains("2/2"));
        ASSERT_FALSE(help->text().contains("位移"));
    }
    QElapsedTimer commit, pulse;
    QTimer heartbeat;
    qint64 longest=0;
    auto beat=[&] { longest=std::max(longest,pulse.nsecsElapsed()); pulse.restart(); };
    QObject::connect(&heartbeat,&QTimer::timeout,&heartbeat,beat);
    heartbeat.start(5);
    pulse.start();
    commit.start();
    timed("click",0,[&]{QTest::mouseClick(top,Qt::LeftButton,{},target[0]);});
    ASSERT_FALSE(link->isChecked());
    ASSERT_TRUE(QTest::qWaitFor([&]{return !editor->hasPendingEdit();},60000));
    qInfo() << "alignment commit-ms" << commit.nsecsElapsed()/1.e6;
    ASSERT_EQ(studio->activeDraft()->revision(),rev+1);
    auto framesReady=[&] { return !editor->findChild<QObject*>("alignmentFrames"); };
    if (qEnvironmentVariableIsSet("GAMS_ALIGN_INTERIM")) {
        ASSERT_FALSE(framesReady());
        EXPECT_TRUE(w.grab().save(out+"-interim.png"));
    }
    if (qEnvironmentVariableIsSet("GAMS_ALIGN_UNDO_EARLY")) {
        ASSERT_FALSE(framesReady());
        ASSERT_EQ(scene.brushes.size(),before.size());
        ASSERT_LT((scene.brushes[0].low-before[0].low-QVector3D(1024,1024,128)).length(),.05f);
        ASSERT_EQ(scene.brushes[count].low,before[count].low);
        QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
        ASSERT_TRUE(QTest::qWaitFor(framesReady,60000));
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),original);
        ASSERT_EQ(scene.brushes.size(),before.size());
        for (int i=0;i<=count;++i) {
            ASSERT_EQ(scene.brushes[i].low,before[i].low);
            ASSERT_EQ(scene.brushes[i].high,before[i].high);
        }
        return;
    }
    ASSERT_TRUE(QTest::qWaitFor(framesReady,60000));
    QApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
    beat();
    qInfo() << "alignment paint-ms" << commit.nsecsElapsed()/1.e6 << "pulse-max-ms" << longest/1.e6;
    heartbeat.stop();
    qInfo() << "alignment document" << QCryptographicHash::hash(
        studio->activeDraft()->document().originalBytes(),QCryptographicHash::Sha256).toHex();
    if (qEnvironmentVariableIsSet("GAMS_ALIGN_DETAIL") || qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
        EXPECT_TRUE(w.grab().save(out+"-committed.png"));
    ASSERT_EQ(studio->activeDraft()->revision(),rev+1);
    ASSERT_EQ(scene.brushes.size(),before.size());
    for (int i=0;i<=count;++i) {
        const auto delta = i==count ? QVector3D{} : QVector3D(1024,1024,128);
        ASSERT_LT((scene.brushes[i].low-before[i].low-delta).length(),.05f) << i;
        ASSERT_LT((scene.brushes[i].high-before[i].high-delta).length(),.05f) << i;
    }
    QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
    ASSERT_TRUE(QTest::qWaitFor([&]{
        return studio->activeDraft()->document().originalBytes()==original;
    },60000));
}

// Exercise the actual four panes, including the camera guides in the linked grids.
// The smaller scene covers selections below the bulk-edit threshold.
void exerciseRidge(QString scenario, QString commit) {
    const bool rush = scenario=="rush" || scenario=="rush-partial";
    const bool large = scenario=="large", partial = scenario=="partial" || scenario=="rush-partial";
    QTemporaryDir temp;
    const auto path = temp.filePath("ridge.map");
    ASSERT_TRUE(temp.isValid());
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path,rush ? 23 : large ? 12 : 4));
    const auto keep = qEnvironmentVariable("GAMS_RIDGE_COPY");
    if (!keep.isEmpty()) ASSERT_TRUE(QFile::copy(path,keep));
    QString renderer;
    Window window;
    window.resize(1916,1040);
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    editor->reportWalkRenderer = [&](const QString& r) { renderer = r; };
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    ASSERT_TRUE(studio && studio->openMap(path));
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* grid = editor->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(top && camera && grid);
    grid->setCurrentText("1");
    QTest::qWait(200);
    editor->frame();
    QTest::qWait(200);
    const auto& scene = editor->brushScene();
    ASSERT_EQ(scene.brushes.size(),rush ? 105880 : large ? 35880 : 1840);
    ASSERT_EQ(scene.omitted,0);
    if (commit.isEmpty() || QApplication::platformName()=="windows")
        ASSERT_TRUE(renderer.contains("Vulkan")) << renderer.toStdString();
    const auto revision = studio->activeDraft()->revision();
    auto selected = [=](int index) {
        // The first two adjacent tiles in the bottom row, clear of the road.
        if (!partial) return true;
        if (rush) return index/230==414 || index/230==416;
        return index<460;
    };
    QVector3D low(65536,65536,65536),high = -low, corner = -low;
    for (const auto& b : scene.brushes) for (int a=0;a<3;++a) {
        low[a] = std::min(low[a],b.low[a]);
        high[a] = std::max(high[a],b.high[a]);
        if (selected(b.index)) corner[a] = std::max(corner[a],b.high[a]);
    }
    const auto span = high-low, center = (low+high)*.5f;
    const float scale = std::clamp(.82f*std::min(top->width()/span.x(),top->height()/span.y()),.01f,2.f);
    auto pixel = [&](float x,float y) {
        return QPoint(qRound(top->width()*.5+(x-center.x())*scale),qRound(top->height()*.5-(y-center.y())*scale));
    };
    const auto grip = pixel(corner.x(),(corner.y()+low.y())*.5f)+QPoint(5,0);
    const auto drag = pixel(low.x()+500,rush && partial ? low.y()+450 : 600);
    QElapsedTimer marquee;
    marquee.start();
    if (rush && partial) {
        // Account for the half-pixel stroke in crossing selection.
        const QPointF end(top->width()*.5+(-9740-center.x())*scale-.5,
                          top->height()*.5-(-7858-center.y())*scale+.5);
        QTest::mousePress(top,Qt::LeftButton,{},QPoint(6,top->height()-6));
        QMouseEvent event(QEvent::MouseButtonRelease,end,top->mapToGlobal(end),Qt::LeftButton,Qt::NoButton,{});
        QApplication::sendEvent(top,&event);
    } else {
        QTest::mousePress(top,Qt::LeftButton,{},QPoint(6,6));
        QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(grip.x()-5,top->height()-6));
    }
    if (rush) {
        qInfo() << "ridge-ms marquee-return" << marquee.nsecsElapsed()/1.e6;
        QApplication::processEvents();
        qInfo() << "ridge-ms marquee-events" << marquee.nsecsElapsed()/1.e6;
    }
    if (rush && !partial && commit.isEmpty() && qEnvironmentVariableIsSet("GAMS_VIEW_TRACE")) {
        const auto preview = top->grab().toImage();
        ASSERT_TRUE(QTest::qWaitFor([&] { return top->property("gridFullMarksReady").toBool(); },10000));
        qInfo() << "ridge-ms marquee-detail" << marquee.nsecsElapsed()/1.e6;
        EXPECT_NE(preview,top->grab().toImage());
    }
    if (!(rush && !partial && !commit.isEmpty() && qEnvironmentVariableIsSet("GAMS_RIDGE_EARLY")))
        QTest::qWait(220);
    const auto labels = window.findChildren<QLabel*>();
    const auto expected = QString::number(partial ? 460 : scene.brushes.size());
    ASSERT_TRUE(std::any_of(labels.begin(),labels.end(),[&](const QLabel* label) {
        return label->text().section('\n',0,0).contains(expected);
    }));
    qInfo() << "ridge" << scenario << renderer << top->size() << camera->size() << grip << drag;
    auto move = [](QWidget* pane,QPoint pt,Qt::MouseButton button) {
        QMouseEvent event(QEvent::MouseMove,pt,pane->mapToGlobal(pt),Qt::NoButton,button,{});
        QApplication::sendEvent(pane,&event);
    };
    const auto chain = qEnvironmentVariable("GAMS_RIDGE_CHAIN");
    if (rush && !chain.isEmpty()) {
        const bool serial = qEnvironmentVariableIsSet("GAMS_RIDGE_SERIAL");
        const auto original = studio->activeDraft()->document().originalBytes();
        const auto source = scene.brushes;
        qInfo() << "ridge-chain bytes" << original.size();
        MotionProbe paints;
        paints.clock.start();
        top->installEventFilter(&paints);
        const auto delay = qEnvironmentVariableIntValue("GAMS_RIDGE_DELAY");
        const bool undo = qEnvironmentVariableIsSet("GAMS_RIDGE_UNDO");
        QElapsedTimer total, gap;
        int shift = 0, right = 0;
        total.start();
        for (int i=0;i<chain.size();++i) {
            const bool stretch = chain[i]=='s';
            ASSERT_TRUE(stretch || chain[i]=='m');
            const auto start = stretch ? grip+QPoint(right,0) : drag+QPoint(shift,0);
            const int dx = i%2 ? -13 : 18;
            const auto end = start+QPoint(dx,0);
            if (i && delay>0) QTest::qWait(delay);
            if (i && !serial) ASSERT_TRUE(editor->hasPendingEdit());
            QTest::mousePress(top,Qt::LeftButton,{},start);
            ASSERT_EQ(top->cursor().shape(),stretch ? Qt::SizeHorCursor : Qt::SizeAllCursor);
            if (i) qInfo() << "ridge-chain press" << i << gap.nsecsElapsed()/1.e6;
            const auto before = paints.starts.size();
            move(top,end,Qt::LeftButton);
            QApplication::processEvents();
            ASSERT_TRUE(QTest::qWaitFor([&]{return paints.starts.size()>before;},2000));
            if (i) qInfo() << "ridge-chain preview" << i << gap.nsecsElapsed()/1.e6;
            gap.start();
            QTest::mouseRelease(top,Qt::LeftButton,{},end);
            ASSERT_TRUE(editor->hasPendingEdit());
            if (undo && i+1==chain.size()) {
                QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
            } else {
                if (!stretch) shift += dx;
                right += dx;
            }
            if (serial || i+1==chain.size()) {
                ASSERT_TRUE(QTest::qWaitFor([&]{return !editor->hasPendingEdit();},30000));
                qInfo() << "ridge-chain wait" << i << gap.nsecsElapsed()/1.e6;
            }
        }
        qInfo() << "ridge-chain ready" << chain << serial << total.nsecsElapsed()/1.e6;
        const auto steps = int(chain.size())-int(undo);
        ASSERT_EQ(studio->activeDraft()->revision(),revision+steps);
        ASSERT_EQ(scene.brushes.size(),105880);
        ASSERT_EQ(scene.omitted,0);
        float leftX = high.x(),rightX = low.x();
        for (const auto& b : scene.brushes) {
            if (!selected(b.index)) {
                ASSERT_EQ(b.low,source.at(b.index).low);
                ASSERT_EQ(b.high,source.at(b.index).high);
                continue;
            }
            leftX = std::min(leftX,b.low.x());
            rightX = std::max(rightX,b.high.x());
        }
        EXPECT_NEAR(leftX,low.x()+shift/scale,chain.size());
        EXPECT_NEAR(rightX,corner.x()+right/scale,chain.size());
        for (int i=steps;i>0;--i) {
            const auto hash = studio->activeDraft()->document().sha256();
            qInfo() << "ridge-chain hash" << i << hash;
            QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
            ASSERT_TRUE(QTest::qWaitFor([&]{
                return studio->activeDraft()->document().sha256()!=hash;
            },30000));
        }
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),original);
        return;
    }
    if (!commit.isEmpty()) {
        const auto source = scene.brushes;
        const auto original = studio->activeDraft()->document().originalBytes();
        const auto before = top->grab().toImage();
        const bool moving = commit=="move";
        const auto start = moving ? drag : grip;
        const auto end = start+QPoint(24,0);
        QTest::mousePress(top,Qt::LeftButton,{},start);
        ASSERT_EQ(top->cursor().shape(),moving ? Qt::SizeAllCursor : Qt::SizeHorCursor);
        move(top,end,Qt::LeftButton);
        QApplication::processEvents();
        EXPECT_TRUE(source.isSharedWith(scene.brushes));
        EXPECT_NE(before,top->grab().toImage());
        EXPECT_EQ(revision,studio->activeDraft()->revision());
        QElapsedTimer timer;
        QTimer heartbeat;
        heartbeat.setTimerType(Qt::PreciseTimer);
        qint64 last = 0, worst = 0;
        auto sample = [&] {
            const auto now = timer.nsecsElapsed();
            worst = std::max(worst,now-last);
            last = now;
        };
        QObject::connect(&heartbeat,&QTimer::timeout,sample);
        timer.start();
        if (rush) heartbeat.start(4);
        QTest::mouseRelease(top,Qt::LeftButton,{},end);
        qInfo() << "ridge-ms release" << timer.nsecsElapsed()/1.e6;
        ASSERT_TRUE(editor->hasPendingEdit());
        QTimer turn;
        const bool turnDuringCommit = rush && qEnvironmentVariableIsSet("GAMS_RIDGE_TURN");
        if (turnDuringCommit) {
            turn.setSingleShot(true);
            turn.setTimerType(Qt::PreciseTimer);
            QObject::connect(&turn,&QTimer::timeout,[&] {
                EXPECT_TRUE(editor->hasPendingEdit());
                editor->setPerspectivePose({-2800,-2200,1600},30,-24,85);
                qInfo() << "ridge-ms turn" << timer.nsecsElapsed()/1.e6;
            });
            turn.start(850);
        }
        if (commit=="cancel") QTest::keyClick(top,Qt::Key_Escape);
        ASSERT_TRUE(QTest::qWaitFor([&]{ return !editor->hasPendingEdit(); },30000));
        QApplication::processEvents();
        qInfo() << "ridge-ms committed" << timer.nsecsElapsed()/1.e6;
        EXPECT_FALSE(turn.isActive());
        if (rush) {
            sample();
            qInfo() << "ridge-ms worst-gap" << worst/1.e6;
            QTest::qWait(350);
            sample();
            heartbeat.stop();
            qInfo() << "ridge-ms settled-gap" << worst/1.e6;
            qInfo() << "ridge-map" << studio->activeDraft()->document().sha256();
            for (const auto* name : {"topView","frontView","sideView","cameraView"}) {
                auto* pane = editor->findChild<QWidget*>(name);
                ASSERT_TRUE(pane);
                const auto image = pane->grab().toImage();
                qInfo() << "ridge-final" << name << QCryptographicHash::hash(
                    QByteArrayView(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes()),
                    QCryptographicHash::Sha256).toHex();
            }
        }
        if (commit=="cancel") {
            EXPECT_EQ(revision,studio->activeDraft()->revision());
            EXPECT_EQ(original,studio->activeDraft()->document().originalBytes());
            return;
        }
        ASSERT_EQ(revision+1,studio->activeDraft()->revision());
        ASSERT_EQ(source.size(),scene.brushes.size());
        ASSERT_EQ(scene.omitted,0);
        float maxX = low.x();
        for (qsizetype i=0;i<source.size();++i) {
            const auto& b = scene.brushes[i];
            if (!selected(int(i))) {
                EXPECT_EQ(b.low,source[i].low);
                EXPECT_EQ(b.high,source[i].high);
            } else {
                maxX = std::max(maxX,b.high.x());
                EXPECT_NEAR(b.low.y(),source[i].low.y(),.01);
                if (moving) EXPECT_NEAR(b.low.x()-source[i].low.x(),24/scale,1.);
            }
        }
        EXPECT_NEAR(maxX,corner.x()+24/scale,1.);
        timer.restart();
        QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
        ASSERT_TRUE(QTest::qWaitFor([&]{
            return studio->activeDraft()->document().originalBytes()==original;
        },30000));
        if (rush) qInfo() << "ridge-ms undo" << timer.nsecsElapsed()/1.e6;
        return;
    }
    auto wheel = [](QWidget* pane,int sign) {
        const auto pt = pane->rect().center()+QPoint(20,12);
        QWheelEvent event(pt,pane->mapToGlobal(pt),{},QPoint(0,120*sign),Qt::NoButton,{},Qt::NoScrollPhase,false);
        QApplication::sendEvent(pane,&event);
    };
    auto measure = [&](QWidget* pane,const char* phase,auto input) {
        MotionProbe probe;
        QTest::qWait(200);
        const auto before = pane->grab().toImage();
        pane->installEventFilter(&probe);
        probe.clock.start();
        QList<double> samples;
        for (int i=0;i<32;++i) {
            const auto start = probe.clock.nsecsElapsed();
            const auto paints = probe.starts.size();
            input(i);
            do {
                QApplication::processEvents();
                if (probe.starts.size()!=paints) break;
                QTest::qSleep(1);
            } while (probe.clock.nsecsElapsed()-start<1000000000);
            ASSERT_GT(probe.starts.size(),paints) << phase << i;
            samples.append((probe.clock.nsecsElapsed()-start)/1.e6);
        }
        pane->removeEventFilter(&probe);
        for (auto ms : samples) qInfo() << "ridge-ms" << phase << ms;
        for (int i=1;i<probe.starts.size();++i)
            qInfo() << "ridge-gap" << phase << (probe.starts[i]-probe.starts[i-1])/1.e6;
        const auto after = pane->grab().toImage();
        EXPECT_NE(before,after) << phase;
        if (pane==top) {
            const auto hasColor = [](const QImage& image,QRgb color) {
                for (int y=0;y<image.height();++y)
                    for (int x=0;x<image.width();++x)
                        if (image.pixel(x,y)==color) return true;
                return false;
            };
            // Four net zoom-in steps around an off-centre pointer can put
            // the entire left column outside the pane. Check both directions.
            const int anchor = top->rect().center().x()+20;
            const auto right = anchor+(grip.x()-5-anchor)*std::pow(1.25,4);
            const auto red = qRgb(255,69,69);
            if (partial && QByteArrayView(phase)=="zoom" && right < -6) {
                EXPECT_FALSE(hasColor(after,red));
                for (int i=0;i<4;++i) wheel(top,-1);
                QApplication::processEvents();
                EXPECT_TRUE(hasColor(top->grab().toImage(),red));
            } else EXPECT_TRUE(hasColor(after,red)) << phase;
            if (QByteArrayView(phase)=="drag" || QByteArrayView(phase)=="stretch")
                EXPECT_TRUE(hasColor(after,qRgb(255,211,107))) << phase;
        }
        qInfo() << "ridge-image" << phase << QCryptographicHash::hash(
            QByteArrayView(reinterpret_cast<const char*>(after.constBits()),after.sizeInBytes()),
            QCryptographicHash::Sha256).toHex();
        EXPECT_EQ(studio->activeDraft()->revision(),revision);
    };
    auto* mode = camera->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(mode);
    for (int id : {4,0}) {
        mode->activated(mode->findData(id));
        editor->setPerspectivePose({-2800,-2200,1600},30,-24,85);
        QTest::qWait(200);
        ASSERT_EQ(camera->property("viewMode").toInt(),id);
        const auto start = camera->rect().center();
        QTest::mousePress(camera,Qt::RightButton,{},start);
        measure(camera,id ? "wire" : "shaded",[&](int i) {
            move(camera,start+QPoint(12+i*2,i),Qt::RightButton);
        });
        QTest::mouseRelease(camera,Qt::RightButton,{},start+QPoint(74,31));
    }
    measure(camera,"fly",[&](int) { wheel(camera,1); });
    measure(top,"zoom",[&](int i) { wheel(top,i%16<9 ? 1 : -1); });
    QTest::qWait(220);
    const auto idle = top->grab().toImage();
    editor->refreshLanguageLabels();
    QApplication::processEvents();
    EXPECT_EQ(idle,top->grab().toImage());
    editor->frame();
    QTest::qWait(220);
    QTest::mousePress(top,Qt::MiddleButton,{},drag);
    measure(top,"pan",[&](int i) { move(top,drag+QPoint(i+1,i+1),Qt::MiddleButton); });
    QTest::mouseRelease(top,Qt::MiddleButton,{},drag+QPoint(32,32));
    editor->frame();
    QTest::qWait(220);
    for (auto start : {drag,grip}) {
        QElapsedTimer press;
        press.start();
        QTest::mousePress(top,Qt::LeftButton,{},start);
        qInfo() << "ridge-ms" << (start==drag ? "pick" : "grip") << press.nsecsElapsed()/1.e6;
        ASSERT_EQ(top->cursor().shape(),start==drag ? Qt::SizeAllCursor : Qt::SizeHorCursor);
        measure(top,start==drag ? "drag" : "stretch",[&](int i) {
            move(top,start+QPoint(12+i,0),Qt::LeftButton);
        });
        QTest::mouseRelease(top,Qt::LeftButton,{},start);
        QTest::qWait(200);
        ASSERT_EQ(studio->activeDraft()->revision(),revision);
    }
}

TEST(ViewPerformance, RidgeStretchLeavesOtherBrushesUntouchedAndUndoesOnce) {
    exerciseRidge("partial","stretch");
}

TEST(ViewPerformance, RidgeDragMovesOnlyTheSelectedColumn) {
    exerciseRidge("partial","move");
}

TEST(ViewPerformance, RidgeStretchCancelsBeforePublish) {
    exerciseRidge("full","cancel");
}

TEST(ViewPerformance, RidgeGestures) {
    const auto scenario = qEnvironmentVariable("GAMS_RIDGE");
    if (scenario.isEmpty()) GTEST_SKIP();
    exerciseRidge(scenario,qEnvironmentVariable("GAMS_RIDGE_COMMIT"));
}

TEST(ViewPerformance, PerspectiveKeyboardMotion) {
    const auto output = qEnvironmentVariable("GAMS_WASD_CSV");
    if (output.isEmpty()) GTEST_SKIP() << "Opt-in Vulkan keyboard flight";
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "run,phase,ms\n";
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("flight.map");
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path,4,true));
    QString renderer;
    Window window;
    window.resize(1240,800);
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio);
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    ASSERT_TRUE(studio->openMap(path));
    auto* pane = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(pane);
    window.activateWindow();
    pane->setFocus();
    ASSERT_TRUE(QTest::qWaitFor([&] { return pane->hasFocus(); }));
    const auto reset = [&] {
        editor->setPerspectivePose({-1800,0,140},0,-10,85);
        QTest::qWait(250);
    };
    for (int run=0; run<3; ++run) {
        reset();
        const auto before = pane->grab().toImage();
        ASSERT_FALSE(before.isNull());
        if (!run) {
            std::cout << renderer.toStdString() << ' ' << pane->width() << 'x' << pane->height()
                      << ' ' << pane->screen()->refreshRate() << " Hz "
                      << editor->brushScene().brushes.size() << " brushes" << std::endl;
            ASSERT_TRUE(renderer.contains("Vulkan"));
        }
        MotionProbe probe;
        ASSERT_TRUE(pane->hasFocus()) << "Keyboard flight requires a focused camera";
        pane->installEventFilter(&probe);
        probe.clock.start();
        QTest::keyPress(pane,Qt::Key_W);
        QEventLoop loop;
        QTimer::singleShot(2000,Qt::PreciseTimer,&loop,&QEventLoop::quit);
        loop.exec();
        QTest::keyRelease(pane,Qt::Key_W);
        pane->removeEventFilter(&probe);
        ASSERT_FALSE(probe.lostFocus) << "Keyboard flight interrupted on run " << run;
        ASSERT_GT(probe.starts.size(),2);
        for (qsizetype i=1;i<probe.starts.size();++i)
            csv << run << ",paint," << (probe.starts[i]-probe.starts[i-1])/1.e6 << '\n';
        EXPECT_NE(before,pane->grab().toImage());
        reset();
        EXPECT_EQ(before,pane->grab().toImage());
        if (!run) ASSERT_TRUE(before.save(output+".png"));
    }
    for (int i=0;i<30;++i) {
        QElapsedTimer click;
        click.start();
        QTest::mouseClick(pane,Qt::LeftButton,{},QPoint(pane->width()*(i%2 ? 9 : 1)/10,pane->height()/3));
        csv << i << ",click," << click.nsecsElapsed()/1.e6 << '\n';
        EXPECT_EQ(editor->selectedEntity(),0);
        QApplication::processEvents();
    }
}

TEST(ViewPerformance, ShadedRush105880) {
    const auto output = qEnvironmentVariable("GAMS_RUSH_CSV");
    if (output.isEmpty()) GTEST_SKIP();
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "phase,step,ms,paint_gap_ms,geometry_bytes\n";
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("rush.map");
    const bool playerStart = qEnvironmentVariableIsSet("GAMS_RUSH_START");
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path,23,!qEnvironmentVariableIsSet("GAMS_RUSH_ROCKS"),playerStart));
    const auto keep = qEnvironmentVariable("GAMS_RIDGE_COPY");
    if (!keep.isEmpty()) ASSERT_TRUE(QFile::copy(path,keep));
    QSettings settings(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    settings.setValue("editor/grid/followCamera",qEnvironmentVariableIsSet("GAMS_RUSH_FOLLOW"));
    settings.setValue("editor/navigation/speed",5000);
    settings.setValue("editor/navigation/acceleration",0);
    QString renderer;
    Window window;
    window.resize(1916,1040);
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    window.show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    ASSERT_TRUE(studio && studio->openMap(path));
    auto* pane = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(pane);
    auto* modes = pane->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(0));
    ASSERT_EQ(pane->property("viewMode").toInt(),0);
    const auto& scene = editor->brushScene();
    ASSERT_EQ(scene.brushes.size(),105880);
    ASSERT_EQ(scene.omitted,0);
    ASSERT_EQ(scene.points.size(),playerStart ? 1 : 0);
    qint64 vertices = 0;
    for (const auto& b : scene.brushes)
        for (const auto& face : b.faces) vertices += 3*(face.vertices.size()-2);
    QTest::qWait(300);
    qInfo() << renderer << pane->size() << "vertices" << vertices << "bytes" << vertices*sizeof(BrushGpuVertex)
            << studio->activeDraft()->document().sha256();
    ASSERT_TRUE(renderer.contains("Vulkan"));
    const auto anchor = pane->rect().center();
    auto step = [&] {
        QWheelEvent event(anchor,pane->mapToGlobal(anchor),{},QPoint(0,12*120),Qt::NoButton,{},
                          Qt::NoScrollPhase,false);
        QApplication::sendEvent(pane,&event);
    };
    for (int phase=0;phase<3;++phase) {
        const char* name = phase==0 ? "straight" : phase==1 ? "turn" : "combined";
        editor->setPerspectivePose({phase==1 ? 0.f : -9216.f,0,phase==0 ? 140.f : 420.f},0,0,85);
        QTest::qWait(250);
        const auto before = pane->grab().toImage();
        if (phase==1) QTest::mousePress(pane,Qt::RightButton,{},anchor);
        MotionProbe probe;
        pane->installEventFilter(&probe);
        probe.clock.start();
        QPoint cursor = anchor;
        for (int i=0;i<64;++i) {
            const auto n = probe.starts.size();
            const auto start = probe.clock.nsecsElapsed();
            if (phase==1) {
                cursor = anchor+QPoint((i%24<12 ? i%24+1 : 23-i%24)*24,0);
                QMouseEvent event(QEvent::MouseMove,cursor,pane->mapToGlobal(cursor),Qt::NoButton,Qt::RightButton,{});
                QApplication::sendEvent(pane,&event);
            } else {
                if (phase==2)
                    editor->setPerspectivePose({-9216.f+288*i,0,420},105.f*std::sin(i*.24f),-12,85);
                step();
            }
            do {
                QApplication::processEvents();
                if (probe.starts.size()!=n) break;
                QTest::qSleep(1);
            } while (probe.clock.nsecsElapsed()-start<3000000000LL);
            const auto elapsed = probe.clock.nsecsElapsed()-start;
            ASSERT_GT(probe.starts.size(),n) << name << i;
            csv << name << ',' << i << ',' << elapsed/1.e6 << ',';
            if (n) csv << (probe.starts[n]-probe.starts[n-1])/1.e6;
            csv << ',' << pane->property("geometryUploadBytes").toString() << '\n';
        }
        pane->removeEventFilter(&probe);
        csv.flush();
        if (phase==1) QTest::mouseRelease(pane,Qt::RightButton,{},cursor);
        const auto after = pane->grab().toImage();
        EXPECT_NE(before,after) << name;
        ASSERT_TRUE(after.save(output+"."+name+".png"));
        ASSERT_TRUE(renderer.contains("Vulkan"));
    }
    // Also exercise keyboard flight independently of the wheel loop.
    editor->setPerspectivePose({-9216,0,140},0,0,85);
    window.activateWindow();
    pane->setFocus();
    QTest::qWait(300);
    ASSERT_TRUE(pane->hasFocus());
    const auto beforeFlight = pane->grab().toImage();
    MotionProbe flight;
    pane->installEventFilter(&flight);
    flight.clock.start();
    QTest::keyPress(pane,Qt::Key_W);
    QEventLoop loop;
    QTimer::singleShot(2000,&loop,&QEventLoop::quit);
    loop.exec();
    QTest::keyRelease(pane,Qt::Key_W);
    pane->removeEventFilter(&flight);
    ASSERT_GT(flight.starts.size(),2);
    EXPECT_NE(beforeFlight,pane->grab().toImage());
    for (qsizetype i=1;i<flight.starts.size();++i)
        csv << "flight," << i << ",," << (flight.starts[i]-flight.starts[i-1])/1.e6 << ",\n";
    ASSERT_TRUE(renderer.contains("Vulkan"));
}

TEST(ViewPerformance, MapMotion) {
    const auto output = qEnvironmentVariable("GAMS_MOTION_CSV");
    const auto path = qEnvironmentVariable("GAMS_MOTION_MAP");
    if (output.isEmpty() || path.isEmpty()) GTEST_SKIP() << "Opt-in local MAP copy";
    measureMotion(output,path,false);
}
TEST(ViewPerformance, UnlimitedFaces) {
    const auto name = qEnvironmentVariable("GAMS_STRESS_MAP");
    const auto output = qEnvironmentVariable("GAMS_MOTION_CSV");
    if (name.isEmpty() || output.isEmpty()) GTEST_SKIP() << "Opt-in synthetic face stress";
    ASSERT_EQ(QFileInfo(name).fileName(),name);
    const QDir dir(QStringLiteral(GAMS_SOURCE_DIR "/build_qa/round29/maps"));
    measureMotion(output,dir.filePath(name),false,true);
}

TEST(ViewPerformance, StressMapRejectsOneExtraFace) {
    if (!qEnvironmentVariableIntValue("GAMS_STRESS_BUDGET")) GTEST_SKIP() << "Opt-in synthetic MAP boundary";
    const QDir dir(QStringLiteral(GAMS_SOURCE_DIR "/build_qa/round29/maps"));
    for (const auto* name : {"boxes_1198371_7190226.map","prisms_65028_8323572.map"}) {
        SCOPED_TRACE(name);
        QFile file(dir.filePath(QString::fromLatin1(name)));
        ASSERT_TRUE(file.open(QIODevice::ReadOnly));
        auto bytes = file.readAll();
        ASSERT_EQ(bytes.size(),file.size());
        qsizetype end = 0;
        {
            const auto full = MapDocument::parse(bytes);
            ASSERT_TRUE(full);
            ASSERT_EQ(full.value().region(),MapRegion::Known);
            const auto& world = full.value().entities().constFirst();
            ASSERT_FALSE(world.brushes.isEmpty());
            end = world.brushes.constLast().span.end-1;
        }
        // This checks the parser's face budget before meshing. Only the
        // in-memory copy receives a further syntactically valid plane.
        ASSERT_EQ(bytes.at(end),'}');
        bytes.insert(end,"(0 0 0)(0 1 0)(0 0 1) SLATE 0 0 0 1 1\n");
        auto over = MapDocument::parse(bytes);
        ASSERT_FALSE(over);
        EXPECT_EQ(over.error().code,"map.budget");
    }
}
} // namespace
} // namespace gams
