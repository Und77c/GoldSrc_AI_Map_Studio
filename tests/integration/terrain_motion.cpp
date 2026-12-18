#include "apps/desktop/editor_render.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/walk_entities.h"
#include "apps/desktop/walk_gpu.h"
#include "apps/desktop/walk_lighting.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QComboBox>
#include <QCryptographicHash>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cmath>
#include <numbers>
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
    QList<qint64> moving;
    MapEditor* editor{};
    std::optional<QVector3D> previous;
    int repeated{};
    double distance{};
    bool eventFilter(QObject*, QEvent* event) override {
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
    QCoreApplication::sendPostedEvents(nullptr,QEvent::UpdateRequest);
    sample("enter",0);
    ASSERT_TRUE(editor->walkingPosition());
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
        for (int i=0; i<64; ++i)
            bytes += "{\n\"classname\" \"light\"\n\"origin\" \"" + QByteArray::number(128+896*(i/8)) +
                     " " + QByteArray::number(-3136+896*(i%8)) + " 260\"\n\"_light\" \"255 192 128 320\"\n}\n";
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
    prefs.setValue("editor/render/directPresent",false);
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
    ASSERT_EQ(editor->brushScene().points.size(),emitters ? panelCount/2 : 64);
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
        timer.start();
        mode->activated(mode->findData(style));
        if (emitters) {
            ASSERT_EQ(editor->beginTextureLightPreview(),view);
            editor->previewTextureLights(emission,bounces);
        }
        view->repaint();
        csv << style << ",enter,0," << timer.nsecsElapsed()/1.e6 << ",\n";
        ASSERT_EQ(view->property("viewMode").toInt(),style);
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
