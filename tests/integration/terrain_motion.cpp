#include "apps/desktop/editor_render.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/walk_entities.h"
#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/window.h"
#include <QComboBox>
#include <QCryptographicHash>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cmath>
#include <gtest/gtest.h>

namespace gams {
namespace {
// Keep a clear lane down the middle so every run starts with the same 100 Hz walk.
void makeTerrain(const QString& path) {
    using P = BrushPrimitive;
    const auto empty = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    ASSERT_TRUE(empty);
    MapDraft ground(empty.value());
    ASSERT_TRUE(ground.addBox({-6400,-6400,-64},{6400,6400,0},"GRID"));
    auto bytes = ground.document().originalBytes();
    bytes.truncate(bytes.lastIndexOf('}'));
    for (int i=0; i<156; ++i) {
        MapDraft tile(empty.value());
        const double x = -6144+(i/2%12)*1024, y = i%2 ? 192+(i/24)*852 : -1024-(i/24)*852;
        ASSERT_TRUE(tile.addPrimitive(i%3 ? P::Mountain : P::Cliff,
            {x,y+240,0},{x+1000,y+816,430+i%5*78.},2,24,"GRID",false,false,1.,100+i));
        ASSERT_TRUE(tile.addPrimitive(P::ArchedBridge,{x,y,0},{x+990,y+90,190},2,32,"GRID"));
        for (int j=0; j<6; ++j)
            ASSERT_TRUE(tile.addPrimitive(P::Rock,{x+j*160,y+96,0},{x+j*160+152,y+232,128.+32*(j%3)},
                                          2,16,"GRID",false,false,1.,i*7+j+1));
        const auto& brushes = tile.document().entities().first().brushes;
        ASSERT_EQ(brushes.size(),230);
        bytes += tile.document().view({brushes.first().span.begin,brushes.last().span.end});
        bytes += '\n';
    }
    bytes += "}\n{\n\"classname\" \"info_player_start\"\n\"origin\" \"-5920 0 37\"\n}\n";
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::NewOnly|QIODevice::WriteOnly));
    ASSERT_EQ(file.write(bytes),bytes.size());
}

struct MotionProbe : QObject {
    QElapsedTimer clock;
    QList<qint64> starts;
    MapEditor* editor{};
    std::optional<QVector3D> previous;
    int repeated{};
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type()==QEvent::Paint) {
            starts.append(clock.nsecsElapsed());
            if (editor) {
                const auto pos = editor->walkingPosition();
                if (starts.size()>1 && pos && pos==previous) ++repeated;
                previous = pos;
            }
        }
        return false;
    }
};

TEST(ViewPerformance, TerrainMotion) {
    const auto output = qEnvironmentVariable("GAMS_TERRAIN_CSV");
    if (output.isEmpty()) GTEST_SKIP() << "Opt-in synthetic 35,881-brush Windows viewport";
    QFile file(output);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    QTextStream csv(&file);
    csv << "phase,index,ms,gpu_ms,visibility_ms,lines,hash\n";
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto path = tmp.filePath("terrain.map");
    ASSERT_NO_FATAL_FAILURE(makeTerrain(path));
    const auto doc = MapDocument::read(path);
    ASSERT_TRUE(doc);
    MapDraft draft(doc.value(),path);
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("extensions/viewRenderer","vulkan");
    prefs.setValue("editor/render/nativePixels",true);
    prefs.setValue("editor/render/directPresent",qEnvironmentVariableIntValue("GAMS_BENCH_DIRECT")!=0);
    prefs.setValue("editor/render/limitFps",false);
    prefs.setValue("editor/render/animateTextures",false);
    prefs.setValue("editor/render/farClip",32768);
    prefs.setValue("editor/navigation/walkMouseLook",false);
    Window window;
    window.resize(1600,940);
    window.show();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    ASSERT_TRUE(QTest::qWaitForWindowExposed(&window));
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    ASSERT_TRUE(studio && editor && studio->openMap(path));
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    const auto& scene = editor->brushScene();
    ASSERT_EQ(scene.brushes.size(),35881);
    ASSERT_EQ(scene.omitted,0);
    QElapsedTimer timer;
    auto sample = [&](const char* phase,int i) {
        const double ms = timer.nsecsElapsed()/1.e6;
        csv << phase << ',' << i << ',' << ms << ",,,,\n";
    };
    {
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
    {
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
    }
    auto* mode = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(mode);
    mode->activated(mode->findData(4));
    editor->setPerspectivePose({-9700,0,3900},0,-22,85);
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
        EXPECT_GT(probe.starts.size(),100);
        if (probe.editor)
            std::cout << name << " paints=" << probe.starts.size() << " repeated=" << probe.repeated << std::endl;
        for (int i=1; i<probe.starts.size(); ++i)
            csv << name << ',' << i << ',' << (probe.starts[i]-probe.starts[i-1])/1.e6 << ",,,,\n";
        probe.starts.clear();
    };
    QTimer turn;
    turn.setTimerType(Qt::PreciseTimer);
    int n = 0;
    const auto center = view->rect().center();
    QTest::mousePress(view,Qt::RightButton,{},center);
    QObject::connect(&turn,&QTimer::timeout,view,[&] {
        const auto at = center+QPoint(3*(40-std::abs(n++%80-40)),0);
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
    editor->setPerspectivePose({-5920,0,64},0,0,85);
    QTest::qWait(200);
    view->setFocus();
    timer.start();
    QTest::keyClick(view,Qt::Key_F5);
    QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
    sample("enter",0);
    ASSERT_TRUE(editor->walkingPosition());
    QTest::qWait(250);
    checkDevice("F5 绘制方式 · ");
    for (bool flight : {false,true}) {
        if (flight) QTest::keyClick(view,Qt::Key_V);
        const auto start = editor->walkingPosition();
        ASSERT_TRUE(start);
        probe.starts.clear();
        probe.editor = editor;
        probe.repeated = 0;
        QTest::keyPress(view,Qt::Key_W);
        run();
        QTest::keyRelease(view,Qt::Key_W);
        ASSERT_TRUE(editor->walkingPosition());
        EXPECT_GT(editor->walkingPosition()->x()-start->x(),800);
        intervals(flight ? "flight" : "walk");
        QTest::qWait(100);
    }
    QTest::keyClick(view,Qt::Key_F5);
    EXPECT_FALSE(editor->walkingPosition());
}
} // namespace
} // namespace gams
