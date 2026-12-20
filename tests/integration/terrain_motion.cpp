#include "apps/desktop/brush_gpu_data.h"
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
#include <QLabel>
#include <QPlainTextEdit>
#include <QSettings>
#include <QScreen>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cmath>
#include <numbers>
#include <gtest/gtest.h>

namespace gams {
namespace {
// Keep a clear lane down the middle so every run starts with the same 100 Hz walk.
void makeTerrain(const QString& path, int editColumns = 0, bool pillars = false, bool playerStart = false) {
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
        // 23 columns on either side of the road, ten rows per side.
        // 460 * 230 irregular brushes + 80 pavement slabs.
        MapDraft road(empty.value());
        for (int i=-40;i<40;++i)
            ASSERT_TRUE(road.addBox({288.*i,-192,-48},{288.*(i+1),192,0},"GRID"));
        const auto& slabs = road.document().entities().first().brushes;
        bytes += road.document().view({slabs.first().span.begin,slabs.last().span.end});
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
