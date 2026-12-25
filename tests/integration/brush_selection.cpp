#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/qa_trace.h"
#include "apps/desktop/vertex_lookup.h"
#include "core/map_core/document_edit.h"
#include "core/map_core/map_copy.h"
#include <QTemporaryDir>
#include <QFileDialog>
#include <QToolBar>
#include <QToolButton>
#include <QClipboard>
#include <QMimeData>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QProgressDialog>
#include <QPushButton>
#include <QTimer>
#include <QGroupBox>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include "apps/desktop/editor_render.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QMenu>
#include <QQuaternion>
#include <QScopeGuard>
#include <QScrollBar>
#include <QTest>
#include <QtMath>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(BrushSelection, DenseWorldMatchesSingleTranslationAndKeepsCommentsGroupsAndTail) {
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({-32,-11,2},{16,27,42},"GRID"));
    const auto& doc = seed.document();
    auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    box.replace("GRID","\"GRID\"");
    box.insert(1," // GAMS-GROUP 12345678-1234-1234-1234-123456789abc\n");
    const QByteArray tail = "}\n{\"classname\" \"info_target\" \"origin\" \"1 2 3\"}\n";
    const auto input = header + (box+" // keep\n").repeated(521) + tail;
    for (bool lock : {false,true}) {
        MapDraft small(MapDocument::parse(header+box+"\n}").value());
        MapDraft large(MapDocument::parse(input).value());
        BrushKeys keys;
        for (int i=0;i<521;++i) keys.insert({0,i});
        const QVector3D delta(120.5f,-32,4);
        ASSERT_TRUE(BrushSelection::transform(small,BrushScene::build(small),{{0,0}},delta,0,1,0,lock));
        const auto expected = small.document().view(small.document().entities().first().brushes.first().span);
        ASSERT_TRUE(BrushSelection::transform(large,BrushScene::build(large),keys,delta,0,1,0,lock));
        const auto& moved = large.document();
        EXPECT_EQ(moved.originalBytes().count("// keep"),521);
        for (const auto& b : moved.entities().first().brushes)
            ASSERT_EQ(moved.view(b.span),expected);
        ASSERT_EQ(large.firstValue(1,"origin"),"1 2 3");
        const auto copy = BrushSelection::translateWorld(large,moved,&keys,delta,true,true);
        ASSERT_TRUE(copy && copy.value());
        const auto& edited = large.document();
        auto parsed = MapDocument::parse(edited.originalBytes());
        ASSERT_TRUE(parsed);
        EXPECT_EQ(edited.sha256(),parsed.value().sha256());
        EXPECT_EQ(large.firstValue(1,"origin"),"1 2 3");
        ASSERT_EQ(edited.entities().first().brushes.size(),1042);
        for (int i=0;i<1042;++i) {
            const auto& a = edited.entities().first().brushes[i];
            const auto& b = parsed.value().entities().first().brushes[i];
            ASSERT_EQ(a.span.begin,b.span.begin);
            ASSERT_EQ(a.span.end,b.span.end);
            for (int j=0;j<6;++j) {
                ASSERT_EQ(a.faces[j].span.begin,b.faces[j].span.begin);
                ASSERT_EQ(a.faces[j].texture.begin,b.faces[j].texture.begin);
                ASSERT_EQ(a.faces[j].shift,b.faces[j].shift);
            }
        }
        const auto scene = BrushScene::build(large);
        ASSERT_EQ(scene.brushes.size(),1042);
        EXPECT_FALSE(scene.brushes.last().group.isNull());
        EXPECT_NE(scene.brushes.first().group,scene.brushes.last().group);
        EXPECT_EQ(scene.brushes[521].group,scene.brushes.last().group);
        ASSERT_TRUE(large.undo());
        ASSERT_TRUE(large.undo());
        EXPECT_EQ(large.document().originalBytes(),input);
    }
}

TEST(BrushSelection, PreparedScaleMatchesStampBytesAndUndoWithAndWithoutTextureLock) {
    const QByteArray head = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(head+"}").value());
    ASSERT_TRUE(seed.addBox({-32,-11,2},{16,27,42},"GRID"));
    const auto& doc = seed.document();
    auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    box.replace("GRID","\"GRID\"");
    const auto input = head+(box+" // keep\r\n").repeated(513)+"}\n";
    BrushKeys keys;
    for (int i=0;i<513;++i) keys.insert({0,i});
    for (const bool lock : {false,true}) {
        MapDraft draft(MapDocument::parse(input).value());
        MapDraft reference(MapDocument::parse(input).value());
        const auto scene = BrushScene::build(draft);
        ComponentTransform t;
        t.pivot = QVector3D(-32,4,2);
        t.scale = {1.125f,0.75f,1.3f};
        t.offset = {-3.5f,4,1};
        t.lockScale = t.lockMove = lock;
        BrushScene prepared;
        ASSERT_TRUE(BrushSelection::transformComponents(reference,scene,keys,t));
        ASSERT_TRUE(BrushSelection::transformComponents(draft,scene,keys,t,&prepared));
        ASSERT_EQ(draft.document().originalBytes(),reference.document().originalBytes());
        ASSERT_EQ(draft.revisionReason(),"transform_components");
        ASSERT_EQ(prepared.brushes.size(),513);
        const auto rebuilt = BrushScene::build(reference);
        for (int i : {0,256,512}) {
            const auto& actual = prepared.brushes[i];
            const auto& expected = rebuilt.brushes[i];
            EXPECT_EQ(actual.sourceDigest,expected.sourceDigest);
            EXPECT_EQ(actual.group,expected.group);
            EXPECT_EQ(actual.displayGroups,expected.displayGroups);
            EXPECT_EQ(actual.low,expected.low);
            EXPECT_EQ(actual.high,expected.high);
            ASSERT_EQ(actual.faces.size(),expected.faces.size());
            for (int j=0;j<actual.faces.size();++j) {
                EXPECT_EQ(actual.faces[j].texture,expected.faces[j].texture);
                EXPECT_EQ(actual.faces[j].vertices,expected.faces[j].vertices);
                EXPECT_EQ(actual.faces[j].u,expected.faces[j].u);
                EXPECT_EQ(actual.faces[j].v,expected.faces[j].v);
                EXPECT_EQ(actual.faces[j].shift,expected.faces[j].shift);
            }
        }
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(),input);
        t.scale.setX(2048);
        BrushScene failed;
        EXPECT_FALSE(BrushSelection::transformComponents(draft,scene,keys,t,&failed));
        EXPECT_TRUE(failed.brushes.isEmpty());
        EXPECT_EQ(draft.document().originalBytes(),input);
    }
}

TEST(BrushSelection, PartialWorldMoveAndStretchPrepareOnlyChangedGeometry) {
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({-16,-8,0},{8,24,32},"GRID"));
    ASSERT_TRUE(seed.addBox({48,16,8},{64,48,20},"CLIP"));
    const auto& doc = seed.document();
    auto box = [&](int i) { return doc.view(doc.entities().first().brushes[i].span).toByteArray(); };
    const auto bytes = header+(box(0)+" // keep\r\n"+box(1)+"\n").repeated(521)+"}\n";
    BrushKeys keys;
    // The map is large enough to split even though fewer than 512 are selected.
    for (int i=0;i<1042;++i) if (i%3==0) keys.insert({0,i});
    for (bool lock : {false,true}) {
        MapDraft draft(MapDocument::parse(bytes).value());
        const auto original = BrushScene::build(draft);
        BrushScene moved, stretched;
        ASSERT_TRUE(BrushSelection::transform(draft,original,keys,{16,-8,0},0,1,0,lock,&moved));
        ASSERT_EQ(moved.brushes.size(),1042);
        const auto translated = draft.document().originalBytes();
        MapDraft reference(MapDocument::parse(translated).value());
        ComponentTransform t;
        t.pivot = QVector3D(0,-16,0);
        t.scale = {1.25f,.75f,1};
        t.offset = {-8,0,0};
        t.lockMove = t.lockScale = lock;
        ASSERT_TRUE(BrushSelection::transformComponents(reference,BrushScene::build(reference),keys,t));
        ASSERT_TRUE(BrushSelection::transformComponents(draft,moved,keys,t,&stretched));
        ASSERT_EQ(draft.document().originalBytes(),reference.document().originalBytes());
        const auto rebuilt = BrushScene::build(reference);
        ASSERT_EQ(stretched.brushes.size(),1042);
        ASSERT_EQ(rebuilt.brushes.size(),1042);
        for (int i=0;i<1042;++i) {
            const auto& b = stretched.brushes[i];
            EXPECT_EQ(b.sourceDigest,rebuilt.brushes[i].sourceDigest);
            EXPECT_EQ(b.low,rebuilt.brushes[i].low);
            EXPECT_EQ(b.high,rebuilt.brushes[i].high);
            EXPECT_EQ(b.displayGroups,rebuilt.brushes[i].displayGroups);
            if (!keys.contains({0,i})) {
                EXPECT_TRUE(b.faces.isSharedWith(original.brushes[i].faces));
                EXPECT_EQ(draft.document().view(draft.document().entities().first().brushes[i].span),box(i%2));
            }
        }
        const auto after = draft.document().originalBytes();
        t.scale.setX(512);
        BrushScene failed;
        EXPECT_FALSE(BrushSelection::transformComponents(draft,stretched,keys,t,&failed));
        EXPECT_TRUE(failed.brushes.isEmpty());
        EXPECT_EQ(draft.document().originalBytes(),after);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(),translated);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(),bytes);
    }
}

TEST(BrushSelection, DISABLED_PartialWorldTiming) {
    QFile grid(qEnvironmentVariable("GAMS_BRUSH_GRID"));
    ASSERT_TRUE(grid.open(QIODevice::ReadOnly));
    MapDraft draft(MapDocument::parse(grid.readAll()).value());
    BrushMeshCache cache;
    const auto scene = BrushScene::build(draft,nullptr,&cache);
    ASSERT_EQ(scene.brushes.size(),4096);
    BrushKeys keys;
    for (int i=0;i<4096;i+=2) keys.insert({0,i});
    ComponentTransform t;
    t.pivot = scene.brushes.first().low;
    t.scale = {1.125f,1,1};
    for (int run=-1;run<20;++run) for (bool stretch : {false,true}) {
        auto copy = draft.forkForBrushEdit();
        auto local = cache;
        BrushScene prepared;
        QElapsedTimer timer;
        timer.start();
        auto result = stretch ? BrushSelection::transformComponents(*copy,scene,keys,t,&prepared)
                              : BrushSelection::transform(*copy,scene,keys,{16,8,0},0,1,0,true,&prepared);
        ASSERT_TRUE(result);
        const auto edit = timer.nsecsElapsed();
        if (prepared.brushes.isEmpty()) {
            prepared = BrushScene::build(*copy,nullptr,&local);
        } else {
            // Include the cache indexing done by SelectionRefresh::indexWorld.
            BrushMeshCache next;
            next.bytes = copy->document().originalBytes();
            next.entries.reserve(prepared.brushes.size());
            const auto& brushes = copy->document().entities().first().brushes;
            for (const auto& b : std::as_const(prepared.brushes))
                next.entries.insert({b.entity,b.index},{b,brushes[b.index].span,false});
            local = std::move(next);
        }
        const auto total = timer.nsecsElapsed();
        ASSERT_EQ(prepared.brushes.size(),4096);
        qInfo("partial %s %d %lld %lld %s",stretch ? "stretch" : "move",run,edit,total,
              qPrintable(copy->document().sha256()));
    }
}

TEST(BrushSelection, WholeWorldDeletionPreservesCommentsPropertiesAndUndo) {
    const QByteArray head = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(head+"}").value());
    ASSERT_TRUE(seed.addBox({-32,0,0},{-16,16,16},"A"));
    const auto& doc = seed.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    const QByteArray trivia = " // keep\r\n";
    const auto input = head + (box+trivia).repeated(512) + "}\n";
    MapDraft draft(MapDocument::parse(input).value());
    BrushKeys keys;
    for (int i=0;i<512;++i) keys.insert({0,i});
    auto scene = BrushScene::build(draft);
    ASSERT_TRUE(BrushSelection::erase(draft,scene,keys));
    EXPECT_EQ(draft.document().originalBytes(),head+trivia.repeated(512)+"}\n");
    EXPECT_FALSE(BrushSelection::erase(draft,scene,keys));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),input);
}

TEST(BrushSelection, PreparedWorldMatchesRebuiltGeometryAndRejectsStaleInput) {
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({-32,0,0},{-16,16,16},"BRICK"));
    const auto& doc = seed.document();
    const auto raw = doc.view(doc.entities().first().brushes.first().span).toByteArray()+'\n';
    constexpr int count = 32768;
    MapDraft draft(MapDocument::parse(header+raw.repeated(count)+"}").value());
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),count);
    BrushKeys keys{{0,0},{0,count/2},{0,count-1}};
    BrushScene prepared;
    ASSERT_TRUE(BrushSelection::transform(draft,scene,keys,{16,-4,0},0,1,0,true,&prepared));
    ASSERT_EQ(prepared.brushes.size(),count);
    const auto rebuilt = BrushScene::build(draft);
    ASSERT_EQ(rebuilt.brushes.size(),count);
    for (int i : {0,1,count/2,count-2,count-1}) {
        const auto& actual = prepared.brushes.at(i);
        const auto& expected = rebuilt.brushes.at(i);
        EXPECT_EQ(actual.sourceDigest,expected.sourceDigest);
        EXPECT_EQ(actual.low,expected.low);
        EXPECT_EQ(actual.high,expected.high);
        EXPECT_EQ(actual.index,expected.index);
        EXPECT_EQ(actual.group,expected.group);
        EXPECT_EQ(actual.lightmapStep,expected.lightmapStep);
        ASSERT_EQ(actual.faces.size(),expected.faces.size());
        for (qsizetype j=0;j<actual.faces.size();++j) {
            EXPECT_EQ(actual.faces[j].vertices,expected.faces[j].vertices);
            EXPECT_EQ(actual.faces[j].texture,expected.faces[j].texture);
            EXPECT_EQ(actual.faces[j].shift,expected.faces[j].shift);
            EXPECT_EQ(actual.faces[j].u,expected.faces[j].u);
            EXPECT_EQ(actual.faces[j].v,expected.faces[j].v);
        }
    }
    BrushScene failed;
    EXPECT_FALSE(BrushSelection::transform(draft,prepared,keys,{65536,0,0},0,1,0,true,&failed));
    EXPECT_TRUE(failed.brushes.isEmpty());
    EXPECT_FALSE(BrushSelection::transform(draft,scene,keys,{1,0,0},0,1,0,true,&failed));
    EXPECT_TRUE(failed.brushes.isEmpty());
}

TEST(BrushSelection, ParallelMoveAndPasteRejectLastOutOfRangeMemberAtomically) {
    MapDraft seed(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(seed.addBox({-32,0,0},{-16,16,16},"A"));
    ASSERT_TRUE(seed.addBox({32736,0,0},{32752,16,16},"B"));
    const auto& doc = seed.document();
    auto raw = [&](int i) { return doc.view(doc.entities().first().brushes[i].span).toByteArray()+'\n'; };
    const auto bytes = "{\n\"classname\" \"worldspawn\"\n"+raw(0).repeated(519)+raw(1)+"}";
    MapDraft draft(MapDocument::parse(bytes).value());
    BrushKeys keys;
    for (int i=0;i<520;++i) keys.insert({0,i});
    const auto scene = BrushScene::build(draft);
    ASSERT_EQ(scene.brushes.size(),520);
    ASSERT_FALSE(BrushSelection::transform(draft,scene,keys,{32,0,0},0,1,0));
    ComponentTransform stretch;
    stretch.pivot = QVector3D{};
    stretch.scale = {2,1,1};
    ASSERT_FALSE(BrushSelection::transformComponents(draft,scene,keys,stretch));
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    EXPECT_FALSE(draft.canUndo());
    auto clip = BrushClipboard::capture(draft,keys);
    ASSERT_TRUE(clip);
    EXPECT_EQ(clip.value().halfSize(),QVector3D(16392,8,8));
    EXPECT_FALSE(clip.value().paste(draft,{32,0,0}));
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    EXPECT_FALSE(draft.canUndo());
    auto copy = clip.value().paste(draft,{-32,0,0});
    ASSERT_TRUE(copy);
    EXPECT_EQ(copy.value().size(),520);
    const auto result = BrushScene::build(draft);
    ASSERT_EQ(result.brushes.size(),1040);
    for (int i=0;i<520;++i) {
        EXPECT_TRUE(copy.value().contains({0,i+520}));
        EXPECT_EQ(result.brushes[i+520].low,scene.brushes[i].low-QVector3D(32,0,0));
    }
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(),bytes);
}

// One input per widget paint, including linked views processed in the same
// event loop turn. This does not measure monitor presentation.
static void navigateSelection(MapEditor& editor, QWidget& top) {
    auto* camera = editor.findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    auto* mode = camera->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(mode);
    struct PaintProbe : QObject {
        int paints{};
        bool eventFilter(QObject*, QEvent* event) override {
            if (event->type()==QEvent::Paint) ++paints;
            return false;
        }
    } probe;
    auto measure = [&](QWidget& pane, const char* name, auto input) {
        QTest::qWait(200);
        const auto before = pane.grab().toImage();
        pane.installEventFilter(&probe);
        QList<double> samples;
        for (int i=1;i<=32;++i) {
            QElapsedTimer clock;
            probe.paints = 0;
            clock.start();
            input(i<=16 ? i : 32-i);
            do {
                QApplication::processEvents();
                if (!probe.paints) QTest::qSleep(1);
            } while (!probe.paints && clock.elapsed()<3000);
            samples.append(clock.nsecsElapsed()/1.e6);
            ASSERT_GT(probe.paints,0) << name;
            if (i==16) {
                const auto active = pane.grab().toImage();
                EXPECT_NE(before,active) << name;
                if (&pane==&top) {
                    int marked = 0;
                    for (int y=0;y<active.height();++y)
                        for (int x=0;x<active.width();++x)
                            marked += active.pixel(x,y)==qRgb(255,69,69);
                    EXPECT_GT(marked,100) << name;
                }
            }
        }
        pane.removeEventFilter(&probe);
        for (double ms : samples) qInfo() << "grid-ms" << name << ms;
        QTest::qWait(200);
        const auto after = pane.grab().toImage();
        editor.refreshLanguageLabels();
        QApplication::processEvents();
        EXPECT_EQ(after,pane.grab().toImage()) << name;
        const auto output = qEnvironmentVariable("GAMS_BRUSH_IMAGES");
        if (!output.isEmpty()) ASSERT_TRUE(after.save(QDir(output).filePath(QString(name)+".png")));
        qInfo() << "grid-image" << name << QCryptographicHash::hash(
            QByteArrayView(reinterpret_cast<const char*>(after.constBits()),after.sizeInBytes()),
            QCryptographicHash::Sha256).toHex();
    };
    const auto center = top.rect().center();
    const auto anchor = center+QPoint(24,12);
    int previous = 0;
    measure(top,"zoom",[&](int step) {
        QWheelEvent wheel(anchor,top.mapToGlobal(anchor),{},QPoint(0,120*(step-previous)),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(&top,&wheel);
        previous = step;
    });
    bool pressing = true;
    measure(top,"pan",[&](int step) {
        if (pressing) {
            QTest::mousePress(&top,Qt::MiddleButton,{},center);
            pressing = false;
        }
        const auto pos = center+QPoint(4*step,2*step);
        QMouseEvent move(QEvent::MouseMove,pos,top.mapToGlobal(pos),Qt::NoButton,Qt::MiddleButton,{});
        QApplication::sendEvent(&top,&move);
    });
    QTest::mouseRelease(&top,Qt::MiddleButton,{},center);
    auto pose = [&](int step) { editor.setPerspectivePose({-2300,-1650,1600},25+step,-30,85); };
    for (int id : {4,0}) {
        mode->activated(mode->findData(id));
        pose(0);
        ASSERT_EQ(camera->property("viewMode").toInt(),id);
        measure(*camera,id==4 ? "wire" : "shaded",pose);
    }
    editor.frame();
    top.setFocus();
    QTest::qWait(200);
}

// Opt in with a grid generated by brush_stress.py or selection_terrain.py.
TEST(BrushSelection, StressGridDragNudgeAndDuplicate) {
    const auto path = qEnvironmentVariable("GAMS_BRUSH_GRID");
    if (path.isEmpty()) GTEST_SKIP();
    QString renderer;
    Window w;
    w.resize(1440,900);
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    editor->reportWalkRenderer = [&](const QString& value) { renderer = value; };
    w.show();
    QApplication::processEvents();
    ASSERT_TRUE(studio->openMap(path));
    auto& draft = *studio->activeDraft();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    editor->frame();
    top->setFocus();
    QApplication::processEvents();
    const auto count = draft.document().entities().first().brushes.size();
    ASSERT_EQ(editor->brushScene().brushes.size(),count);
    ASSERT_GT(count,0);
    const auto start = draft.document().originalBytes();
    const auto original = editor->brushScene().brushes.first().low;
    QList<QVector3D> origins;
    for (const auto& brush : editor->brushScene().brushes) origins.append(brush.low);
    const auto revision = draft.revision();
    const bool clipboard = QApplication::platformName()=="offscreen";
    qInfo() << "grid" << count << renderer << top->size();
    if (!clipboard) ASSERT_TRUE(renderer.contains("Vulkan"));
    QElapsedTimer clock;
    auto report = [&](const char* step) {
        qInfo() << "grid-ms" << step << clock.nsecsElapsed()/1.e6;
        clock.restart();
    };
    auto pending = [&] { return w.findChild<QFutureWatcherBase*>("pendingSelectionEdit"); };
    auto finish = [&](const char* step) {
        QApplication::processEvents();
        if (count>=2048 || pending()) {
            qInfo() << "grid-ms" << QByteArray(step).append("Return").constData() << clock.nsecsElapsed()/1.e6;
            EXPECT_TRUE(pending());
            EXPECT_FALSE(QApplication::activeModalWidget());
            QElapsedTimer tick;
            tick.start();
            qint64 longest = 0;
            QTimer pulse;
            pulse.setTimerType(Qt::PreciseTimer);
            const bool trace = qEnvironmentVariableIsSet("GAMS_LOAD_TRACE");
            auto sample = [&] {
                if (trace && tick.elapsed()>=20)
                    qInfo() << "grid-delay-ms" << tick.elapsed() << "at" << clock.elapsed();
                longest = std::max(longest,tick.nsecsElapsed());
                tick.restart();
            };
            QObject::connect(&pulse,&QTimer::timeout,&w,sample);
            pulse.start(10);
            EXPECT_TRUE(QTest::qWaitFor([&] {
                if (pending()) return false;
                for (auto* timer : w.findChildren<QTimer*>("selectionSceneRefresh"))
                    if (timer->isActive()) return false;
                return true;
            },30000));
            QApplication::processEvents();
            sample();
            qInfo() << "grid-ms" << QByteArray(step).append("Gap").constData() << longest/1.e6;
        }
        report(step);
        if (qEnvironmentVariableIsSet("GAMS_BRUSH_PIXELS")) {
            // Compare the first completed images against a full redraw of the
            // same revision and pose. Keep this outside timing measurements.
            QList<QPair<QWidget*,QImage>> frames;
            for (const auto* name : {"cameraView","topView","frontView","sideView"}) {
                auto* pane = editor->findChild<QWidget*>(name);
                ASSERT_TRUE(pane && pane->isVisible());
                frames.append({pane,pane->grab().toImage()});
            }
            editor->refreshLanguageLabels();
            QApplication::processEvents();
            for (const auto& [pane,image] : std::as_const(frames)) {
                EXPECT_FALSE(image.isNull());
                EXPECT_TRUE(image==pane->grab().toImage()) << step << " " << pane->objectName().toStdString();
            }
            clock.restart();
        }
    };
    auto move = [&](QPoint pos, Qt::MouseButtons buttons) {
        QMouseEvent ev(QEvent::MouseMove,pos,top->mapToGlobal(pos),Qt::NoButton,buttons,{});
        QApplication::sendEvent(top,&ev);
        QApplication::processEvents();
    };
    clock.start();
    QTest::mousePress(top,Qt::LeftButton,{},QPoint(6,6));
    QTest::mouseRelease(top,Qt::LeftButton,{},top->rect().bottomRight()-QPoint(6,6));
    QApplication::processEvents();
    report("marquee");
    const bool navigation = qEnvironmentVariableIsSet("GAMS_BRUSH_NAVIGATION");
    if (navigation) {
        auto* grid = editor->findChild<QComboBox*>("editorGrid");
        ASSERT_TRUE(grid);
        grid->setCurrentText("1");
        ASSERT_GE(count,10000);
        ASSERT_EQ(editor->brushScene().omitted,0);
        ASSERT_NO_FATAL_FAILURE(navigateSelection(*editor,*top));
        EXPECT_EQ(draft.revision(),revision);
        clock.restart();
    }
    if (qEnvironmentVariable("GAMS_BRUSH_ACTION")=="pastePrior") {
        ASSERT_TRUE(clipboard);
        QTest::keyClick(top,Qt::Key_C,Qt::ControlModifier);
        QApplication::processEvents();
    }
    const auto center = top->rect().center();
    QTest::mousePress(top,Qt::LeftButton,{},center);
    report("press");
    for (int i=1;i<=12;++i) {
        move(center+QPoint(12+i,0),Qt::LeftButton);
        report("drag");
    }
    EXPECT_EQ(draft.revision(),revision);
    QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(24,0));
    if (count>=2048) EXPECT_EQ(draft.revision(),revision);
    if (qEnvironmentVariableIsSet("GAMS_BRUSH_REPLACE")) {
        ASSERT_TRUE(pending());
        QTemporaryDir other;
        QFile file(other.filePath("empty.map"));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        const QByteArray bytes = "{\n\"classname\" \"worldspawn\"\n}\n";
        ASSERT_EQ(file.write(bytes),bytes.size());
        file.close();
        ASSERT_TRUE(studio->openMap(file.fileName()));
        QApplication::processEvents();
        const auto grid = top->grab().toImage();
        ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        ASSERT_TRUE(studio->activeDraft());
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),bytes);
        EXPECT_TRUE(editor->brushScene().brushes.isEmpty());
        editor->refreshLanguageLabels();
        QApplication::processEvents();
        EXPECT_TRUE(grid==top->grab().toImage());
        return;
    }
    if (qEnvironmentVariableIsSet("GAMS_BRUSH_ACTION")) {
        const auto action = qEnvironmentVariable("GAMS_BRUSH_ACTION");
        ASSERT_TRUE(pending());
        QElapsedTimer total;
        total.start();
        auto elapsed = [&](const char* op) { qInfo() << "grid-ms" << op << total.nsecsElapsed()/1.e6; };
        QApplication::processEvents();
        auto* copy = w.findChild<QAction*>("copyBrush");
        ASSERT_TRUE(copy && copy->isEnabled());
        const bool remove = action.startsWith("delete");
        const bool paste = action.startsWith("paste");
        const bool save = action.endsWith("Save") || action=="save";
        if (paste) {
            ASSERT_TRUE(clipboard); // Never replace the Windows clipboard.
            if (action!="pastePrior") QTest::keyClick(top,Qt::Key_C,Qt::ControlModifier);
            QApplication::processEvents();
            elapsed("copyReady");
            if (action=="pasteSerial") ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            QTest::keyClick(top,Qt::Key_V,Qt::ControlModifier);
            QApplication::processEvents();
            elapsed("pasteReady");
            const auto dest = center+QPoint(48,16);
            move(dest,Qt::NoButton);
            elapsed("previewMoved");
            EXPECT_FALSE(copy->isEnabled());
            if (action!="pasteSerial") EXPECT_TRUE(pending());
            if (action=="pasteCancel") QTest::keyClick(top,Qt::Key_Escape);
            else {
                if (action=="pasteHold") ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
                QTest::mouseClick(top,Qt::LeftButton,{},dest);
            }
            QApplication::processEvents();
            elapsed("placeReturn");
        }
        if (remove) {
            const auto before = top->grab().toImage();
            QTest::keyClick(top,Qt::Key_Delete);
            QApplication::processEvents();
            elapsed("deleteReturn");
            EXPECT_TRUE(pending());
            EXPECT_TRUE(before!=top->grab().toImage()) << "deleted selection must disappear immediately";
        }
        if (action.endsWith("Undo")) {
            if (action=="pasteUndo") QTest::qWait(480);
            ASSERT_TRUE(pending());
            QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
            ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            EXPECT_EQ(draft.revision(),revision+1);
            EXPECT_EQ(editor->brushScene().brushes.size(),count);
            ASSERT_TRUE(draft.undo());
            EXPECT_TRUE(draft.document().originalBytes()==start);
            return;
        }
        QTemporaryDir scratch;
        ASSERT_TRUE(scratch.isValid());
        const auto output = scratch.filePath("moved.map");
        const auto native = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs,native); });
        QTimer choose;
        bool opened = false;
        if (save) {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
            QObject::connect(&choose,&QTimer::timeout,&w,[&] {
                auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                choose.stop();
                opened = true;
                elapsed("saveDialog");
                EXPECT_TRUE(pending()) << "save dialog must open while rebuilding";
                dialog->selectFile(output);
                QMetaObject::invokeMethod(dialog,"accept",Qt::QueuedConnection);
            });
            choose.start(10);
            QTest::keyClick(top,Qt::Key_S,Qt::ControlModifier|Qt::ShiftModifier);
            QApplication::processEvents();
            elapsed("saveReturn");
            ASSERT_TRUE(QTest::qWaitFor([&] { return QFileInfo::exists(output) || (!pending() && !opened); },30000));
            elapsed("saveFile");
            ASSERT_TRUE(opened && QFileInfo::exists(output));
        }
        ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        QApplication::processEvents();
        elapsed("actionDone");
        const bool pasted = paste && action!="pasteCancel";
        ASSERT_EQ(draft.revision(),revision+1+int(remove||pasted));
        if (save) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return draft.savedRevision()==draft.revision(); },5000));
            QFile file(output);
            ASSERT_TRUE(file.open(QIODevice::ReadOnly));
            EXPECT_TRUE(file.readAll()==draft.document().originalBytes());
            EXPECT_FALSE(draft.dirty());
        }
        const auto final = draft.document();
        const auto& brushes = final.entities().first().brushes;
        EXPECT_EQ(editor->brushScene().brushes.size(),brushes.size());
        ASSERT_EQ(brushes.size(),remove ? 0 : pasted ? 2*count : count);
        if (pasted || remove) ASSERT_TRUE(draft.undo());
        const auto& moved = draft.document().entities().first().brushes;
        ASSERT_EQ(moved.size(),count);
        EXPECT_TRUE(draft.document().originalBytes()!=start);
        if (pasted) {
            const auto a = brushes[count].faces.first().points[0];
            const auto b = moved.first().faces.first().points[0];
            EXPECT_GT(a[0],b[0]);
            EXPECT_LT(a[1],b[1]);
            for (qsizetype i=0;i<count;++i) {
                ASSERT_EQ(final.view(brushes[i].span),draft.document().view(moved[i].span));
                for (int axis=0;axis<3;++axis)
                    ASSERT_NEAR(brushes[count+i].faces.first().points[0][axis]-
                                moved[i].faces.first().points[0][axis],a[axis]-b[axis],.001);
            }
        }
        ASSERT_TRUE(draft.undo());
        EXPECT_TRUE(draft.document().originalBytes()==start);
        ASSERT_TRUE(draft.redo());
        if (pasted || remove) ASSERT_TRUE(draft.redo());
        EXPECT_TRUE(draft.document().originalBytes()==final.originalBytes());
        return;
    }
    if (qEnvironmentVariableIsSet("GAMS_BRUSH_HANDOFF")) {
        ASSERT_TRUE(pending());
        const auto option = qEnvironmentVariable("GAMS_BRUSH_HANDOFF");
        QElapsedTimer total;
        total.start();
        QApplication::processEvents();
        const bool serial = option=="serial" || option=="idle";
        if (serial) ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        if (option=="copy") {
            // Use only the isolated Qt platform clipboard in this test.
            ASSERT_TRUE(clipboard);
            clock.restart();
            QTest::keyClick(top,Qt::Key_C,Qt::ControlModifier);
            QApplication::processEvents();
            report("copyCommand");
            const auto* mime = QApplication::clipboard()->mimeData();
            const auto type = "application/x-gams-brush-selection";
            const bool available = mime && mime->hasFormat(type);
            EXPECT_TRUE(available);
            EXPECT_TRUE(pending());
            const auto raw = available ? mime->data(type) : QByteArray{};
            report("copyRead");
            ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            ASSERT_FALSE(raw.isEmpty());
            auto fragment = MapDocument::parse(raw);
            ASSERT_TRUE(fragment);
            ASSERT_EQ(fragment.value().region(),MapRegion::Known);
            const auto& copied = fragment.value().entities().first().brushes;
            const auto& committed = draft.document().entities().first().brushes;
            ASSERT_EQ(copied.size(),count);
            for (qsizetype i=0;i<count;++i)
                ASSERT_EQ(fragment.value().view(copied[i].span),draft.document().view(committed[i].span));
            return;
        }
        auto* tools = editor->findChild<QComboBox*>("editorTool");
        auto* rail = editor->findChild<QToolBar*>("mapToolsBar");
        auto* select = editor->findChild<QAction*>("selectTool");
        ASSERT_TRUE(tools && rail && select && rail->widgetForAction(select));
        const auto selectedImage = option=="idle" ? top->grab().toImage() : QImage{};
        clock.restart();
        QTest::keyClick(top,Qt::Key_B,Qt::ShiftModifier);
        QApplication::processEvents();
        report("blockTool");
        EXPECT_EQ(tools->currentIndex(),1);
        if (option=="idle") {
            const auto switched = top->grab().toImage();
            EXPECT_TRUE(switched!=selectedImage);
            ASSERT_TRUE(QTest::qWaitFor([&] { return top->grab().toImage()!=switched; },10000));
            EXPECT_EQ(draft.revision(),revision+1);
            clock.restart();
        }
        if (option=="box") {
            auto* copy = w.findChild<QAction*>("copyBrush");
            ASSERT_TRUE(copy);
            EXPECT_TRUE(copy->isEnabled());
            const auto a = center+QPoint(14,16);
            const auto b = a+QPoint(32,24);
            QTest::mousePress(top,Qt::LeftButton,{},a);
            move(b,Qt::LeftButton);
            QTest::mouseRelease(top,Qt::LeftButton,{},b);
            QApplication::processEvents();
            report("blockPreview");
            ASSERT_TRUE(pending());
            EXPECT_FALSE(copy->isEnabled());
            ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            QApplication::processEvents();
            EXPECT_EQ(tools->currentIndex(),1);
            EXPECT_FALSE(copy->isEnabled());
            QTest::keyClick(top,Qt::Key_Escape);
            EXPECT_TRUE(copy->isEnabled());
            EXPECT_EQ(draft.revision(),revision+1);
            EXPECT_TRUE(draft.undo());
            EXPECT_TRUE(draft.document().originalBytes()==start);
            return;
        }
        QTest::mouseClick(rail->widgetForAction(select),Qt::LeftButton);
        QApplication::processEvents();
        report("selectTool");
        EXPECT_EQ(tools->currentIndex(),0);
        if (option=="idle") EXPECT_TRUE(top->grab().toImage()==selectedImage);
        top->setFocus();
        const QPoint from(6,6), to(130,80);
        clock.restart();
        QTest::mousePress(top,Qt::LeftButton,{},from);
        move(to,Qt::LeftButton);
        report("boxMove");
        QTest::mouseRelease(top,Qt::LeftButton,{},to);
        QApplication::processEvents();
        report("boxSelect");
        if (!serial) EXPECT_TRUE(pending());
        clock.restart();
        QTest::keyClick(top,Qt::Key_Up);
        QApplication::processEvents();
        report("editSelected");
        qInfo() << "grid-ms handoff" << total.nsecsElapsed()/1.e6;
        ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        QApplication::processEvents();
        qInfo() << "grid-ms handoffAll" << total.nsecsElapsed()/1.e6;
        ASSERT_EQ(draft.revision(),revision+2);
        const auto finalBytes = draft.document().originalBytes();
        const auto finalDoc = draft.document();
        ASSERT_TRUE(draft.undo());
        const auto& moved = draft.document().entities().first().brushes;
        const auto& edited = finalDoc.entities().first().brushes;
        ASSERT_EQ(moved.size(),count);
        ASSERT_EQ(edited.size(),count);
        qsizetype changed = 0;
        for (qsizetype i=0;i<count;++i) {
            const auto& a = moved[i].faces.first().points[0];
            const auto& b = edited[i].faces.first().points[0];
            if (a==b) continue;
            ++changed;
            ASSERT_EQ(b[0],a[0]);
            ASSERT_EQ(b[1],a[1]+1);
            ASSERT_EQ(b[2],a[2]);
        }
        qInfo() << "handoff-edited" << changed;
        EXPECT_GT(changed,0);
        EXPECT_LT(changed,count/3);
        EXPECT_EQ(moved.first().faces.first().points,edited.first().faces.first().points)
            << "bottom left should remain outside the top-left marquee";
        ASSERT_TRUE(draft.undo());
        EXPECT_TRUE(draft.document().originalBytes()==start);
        ASSERT_TRUE(draft.redo());
        ASSERT_TRUE(draft.redo());
        EXPECT_TRUE(draft.document().originalBytes()==finalBytes);
        return;
    }
    if (qEnvironmentVariableIsSet("GAMS_BRUSH_RESUME")) {
        ASSERT_TRUE(navigation);
        ASSERT_TRUE(pending());
        QElapsedTimer elapsed;
        elapsed.start();
        QApplication::processEvents();
        const auto option = qEnvironmentVariable("GAMS_BRUSH_RESUME");
        const bool waitFirst = option=="serial";
        if (waitFirst) ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        const auto released = top->grab().toImage();
        const auto anchor = center+QPoint(24,0);
        const auto end = anchor+QPoint(option=="invalid" ? 4000 : 24,0);
        clock.restart();
        QTest::mousePress(top,Qt::LeftButton,{},anchor);
        move(end,Qt::LeftButton);
        report("resumeDrag");
        qInfo() << "grid-ms resumeVisible" << elapsed.nsecsElapsed()/1.e6;
        const auto dragged = top->grab().toImage();
        EXPECT_TRUE(released!=dragged) << "second drag must move the selection before publishing";
        EXPECT_EQ(draft.revision(),revision+(waitFirst ? 1 : 0));
        if (option=="stream") {
            // Keep sending real motion across the worker completion boundary.
            // Time the event plus its paint separately from the input cadence.
            QElapsedTimer interval;
            interval.start();
            for (int i=1;i<=72;++i) {
                QTest::qWait(12);
                clock.restart();
                move(end+QPoint(i%2 ? 6 : 0,0),Qt::LeftButton);
                report("resumeMotion");
                qInfo() << "grid-ms motionInterval" << interval.nsecsElapsed()/1.e6;
                interval.restart();
                ASSERT_TRUE(pending());
                EXPECT_EQ(draft.revision(),revision);
            }
        }
        if (option=="hold") {
            QTest::qWait(1800);
            EXPECT_TRUE(pending());
            EXPECT_EQ(draft.revision(),revision);
        }
        clock.restart();
        QTest::mouseRelease(top,Qt::LeftButton,{},end);
        QApplication::processEvents();
        report("resumeReturn");
        ASSERT_TRUE(pending());
        if (option=="invalid") {
            ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            ASSERT_EQ(draft.revision(),revision+1);
            EXPECT_GT(editor->brushScene().brushes.first().low.x(),original.x());
            ASSERT_TRUE(draft.undo());
            EXPECT_TRUE(draft.document().originalBytes()==start);
            return;
        }
        if (option=="more" || option=="retarget") {
            for (int i=0;i<2;++i) {
                const auto startPx = end+QPoint(i*24,0);
                QTest::mousePress(top,Qt::LeftButton,{},startPx);
                move(startPx+QPoint(24,0),Qt::LeftButton);
                QTest::mouseRelease(top,Qt::LeftButton,{},startPx+QPoint(24,0));
            }
            EXPECT_EQ(draft.revision(),revision);
        }
        if (option=="retarget") {
            // The fourth drag is in the next batch. Changing selection now
            // must not restrict that drag to the new marquee.
            QTest::mousePress(top,Qt::LeftButton,{},QPoint(6,6));
            move(QPoint(178,80),Qt::LeftButton);
            QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(178,80));
            QTest::keyClick(top,Qt::Key_Up);
            ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            ASSERT_EQ(draft.revision(),revision+5);
            const auto edited = draft.document();
            ASSERT_TRUE(draft.undo());
            const auto fourth = draft.document();
            ASSERT_TRUE(draft.undo());
            const auto& before = draft.document().entities().first().brushes;
            qsizetype selected = 0;
            for (int i=0;i<count;++i) {
                const auto& point = fourth.entities().first().brushes[i].faces.first().points[0];
                ASSERT_GT(point[0],before[i].faces.first().points[0][0]);
                const auto& after = edited.entities().first().brushes[i].faces.first().points[0];
                ASSERT_EQ(point[0],after[0]);
                if (point[1]!=after[1]) {
                    ASSERT_EQ(point[1]+1,after[1]);
                    ++selected;
                }
            }
            EXPECT_GT(selected,0);
            EXPECT_LT(selected,count/3);
            for (int i=0;i<3;++i) ASSERT_TRUE(draft.undo());
            EXPECT_TRUE(draft.document().originalBytes()==start);
            return;
        }
        for (int direction : {1,-1}) {
            const auto before = top->grab().toImage();
            QWheelEvent wheel(anchor,top->mapToGlobal(anchor),{},QPoint(0,direction*120),
                              Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            clock.restart();
            QApplication::sendEvent(top,&wheel);
            QApplication::processEvents();
            report("resumeZoom");
            EXPECT_TRUE(before!=top->grab().toImage());
        }
        ASSERT_TRUE(pending());
        clock.restart();
        QTest::keyClick(top,Qt::Key_Up);
        QApplication::processEvents();
        report("resumeNudge");
        EXPECT_TRUE(pending());
        EXPECT_FALSE(QApplication::activeModalWidget());
        if (option=="cancel") {
            QTest::keyClick(top,Qt::Key_Escape);
            ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            EXPECT_EQ(draft.revision(),revision);
            EXPECT_TRUE(draft.document().originalBytes()==start);
            return;
        }
        if (option=="undo" || option=="inflight") {
            if (option=="inflight") {
                int stages = 0;
                const auto connection = QObject::connect(pending(),&QFutureWatcherBase::finished,&w,[&] { ++stages; });
                ASSERT_TRUE(QTest::qWaitFor([&] { return stages>=2; },30000));
                QObject::disconnect(connection);
                ASSERT_TRUE(pending());
            }
            QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
            ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
            EXPECT_EQ(draft.revision(),revision+2);
            EXPECT_NEAR(editor->brushScene().brushes.first().low.y(),original.y(),.01);
            ASSERT_TRUE(draft.undo());
            ASSERT_TRUE(draft.undo());
            EXPECT_TRUE(draft.document().originalBytes()==start);
            return;
        }
        ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        QApplication::processEvents();
        if (option=="more") {
            ASSERT_EQ(draft.revision(),revision+5);
            const auto final = editor->brushScene().brushes.first().low;
            for (int i=0;i<4;++i) ASSERT_TRUE(draft.undo());
            const auto first = draft.document().entities().first().brushes.first().faces.first().points[0];
            ASSERT_TRUE(draft.undo());
            EXPECT_TRUE(draft.document().originalBytes()==start);
            const auto base = draft.document().entities().first().brushes.first().faces.first().points[0];
            EXPECT_NEAR(final.x()-original.x(),4*(first[0]-base[0]),.01);
            EXPECT_NEAR(final.y()-original.y(),1.,.01);
            return;
        }
        qInfo() << "grid-ms resumeAll" << elapsed.nsecsElapsed()/1.e6;
        ASSERT_EQ(draft.revision(),revision+3);
        const auto settled = top->grab().toImage();
        editor->refreshLanguageLabels();
        QApplication::processEvents();
        EXPECT_TRUE(settled==top->grab().toImage());
        const auto finalBytes = draft.document().originalBytes();
        const auto actual = editor->brushScene().brushes.first().low;
        ASSERT_TRUE(draft.undo());
        auto low = [&] { return draft.document().entities().first().brushes.first().faces.first().points[0]; };
        const auto second = low();
        ASSERT_TRUE(draft.undo());
        const auto first = low();
        ASSERT_TRUE(draft.undo());
        EXPECT_TRUE(draft.document().originalBytes()==start);
        const auto base = low();
        const double dx = first[0]-base[0];
        EXPECT_GT(dx,0.);
        EXPECT_NEAR(second[0]-first[0],dx,.001);
        EXPECT_NEAR(second[1],base[1],.001);
        for (int i=0;i<3;++i) ASSERT_TRUE(draft.redo());
        EXPECT_TRUE(draft.document().originalBytes()==finalBytes);
        const auto final = low();
        const double dy = final[1]-second[1];
        EXPECT_EQ(dy,1.);
        EXPECT_EQ(final[0],second[0]);
        EXPECT_EQ(final[2],base[2]);
        EXPECT_NEAR(actual.x()-original.x(),2*dx,.01);
        EXPECT_NEAR(actual.y()-original.y(),dy,.01);
        auto initial = MapDocument::parse(start);
        ASSERT_TRUE(initial);
        const auto& previous = initial.value().entities().first().brushes;
        const auto& current = draft.document().entities().first().brushes;
        ASSERT_EQ(previous.size(),current.size());
        for (qsizetype i=0;i<count;++i) {
            ASSERT_EQ(previous[i].faces.size(),current[i].faces.size());
            for (qsizetype j=0;j<previous[i].faces.size();++j) {
                auto points = previous[i].faces[j].points;
                for (auto& point : points) {
                    // The first drag snaps a mesh bound to the grid. Subsequent
                    // snapped moves can differ by that sub-unit correction.
                    point[0] += final[0]-base[0];
                    point[1] += final[1]-base[1];
                }
                ASSERT_EQ(points,current[i].faces[j].points) << i << " " << j;
            }
        }
        return;
    }
    int stages = 0;
    const bool lateView = qEnvironmentVariableIsSet("GAMS_BRUSH_LATE_VIEW");
    auto changeView = [&] {
        editor->setPerspectivePose({-4200,-4100,3200},45,-26,80);
        w.resize(1680,1000);
    };
    if (lateView) {
        ASSERT_TRUE(pending());
        // The editor receives finished first and starts rendering the original
        // pose. Change the panes before that frame can be published.
        QObject::connect(pending(),&QFutureWatcherBase::finished,&w,[&] {
            if (++stages==1) changeView();
        });
    } else if (qEnvironmentVariableIsSet("GAMS_BRUSH_REPOSE")) {
        ASSERT_TRUE(pending());
        changeView();
    }
    finish("release");
    if (lateView) EXPECT_EQ(stages,3);
    if (navigation) {
        // Measure the first view change after publishing separately. A fast
        // edit can otherwise hide a deferred upload on the next camera turn.
        clock.restart();
        editor->setPerspectivePose({-2300,-1650,1600},29,-30,85);
        QApplication::processEvents();
        report("firstTurn");
        if (qEnvironmentVariableIsSet("GAMS_BRUSH_PIXELS") && !clipboard) {
            auto* pane = editor->findChild<QWidget*>("cameraView");
            ASSERT_TRUE(pane);
            const auto warm = pane->grab().toImage();
            editor->setViewRenderer(ViewRenderer::Software);
            editor->setViewRenderer(ViewRenderer::Vulkan);
            QApplication::processEvents();
            ASSERT_TRUE(renderer.contains("Vulkan"));
            EXPECT_EQ(warm,pane->grab().toImage());
        }
    }
    ASSERT_EQ(draft.revision(),revision+1);
    const auto moved = editor->brushScene().brushes.first().low;
    EXPECT_GT(moved.x(),original.x());
    if (navigation) {
        // Sloped plane intersections can round differently after translation.
        // Verify the actual MAP coordinates of every face, before any nudges.
        auto initial = MapDocument::parse(start);
        ASSERT_TRUE(initial);
        const auto& old = initial.value().entities().first().brushes;
        const auto& now = draft.document().entities().first().brushes;
        ASSERT_EQ(old.size(),now.size());
        const double dx = now.first().faces.first().points[0][0]-old.first().faces.first().points[0][0];
        const double dy = now.first().faces.first().points[0][1]-old.first().faces.first().points[0][1];
        ASSERT_GT(dx,0);
        ASSERT_NEAR(dy,0,.001);
        for (qsizetype i=0;i<count;++i) {
            ASSERT_EQ(old[i].faces.size(),now[i].faces.size());
            for (qsizetype j=0;j<old[i].faces.size();++j) {
                auto points = old[i].faces[j].points;
                for (auto& point : points) {
                    point[0] += dx;
                    point[1] += dy;
                }
                ASSERT_EQ(points,now[i].faces[j].points) << i << " " << j;
            }
        }
        ASSERT_TRUE(draft.undo());
        EXPECT_TRUE(draft.document().originalBytes()==start);
        return;
    }
    for (qsizetype i=0;i<count;++i)
        ASSERT_EQ(editor->brushScene().brushes[i].low,origins[i]+(moved-original));
    clock.restart();
    QTest::keyClick(top,Qt::Key_Right);
    finish("nudge");
    ASSERT_EQ(draft.revision(),revision+2);
    EXPECT_GT(editor->brushScene().brushes.first().low.x(),moved.x());
    const auto displacement = editor->brushScene().brushes.first().low-original;
    for (qsizetype i=0;i<count;++i)
        ASSERT_EQ(editor->brushScene().brushes[i].low,origins[i]+displacement);
    clock.restart();
    const auto beforeCopy = draft.document().originalBytes();
    if (qEnvironmentVariableIsSet("GAMS_BRUSH_REPEAT")) {
        const auto before = editor->brushScene().brushes.first().low;
        for (int i=0;i<4;++i) QTest::keyClick(top,Qt::Key_Right);
        ASSERT_TRUE(pending());
        ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        EXPECT_EQ(draft.revision(),revision+4);
        EXPECT_EQ(editor->brushScene().brushes.first().low,before+4*(before-moved));
        return;
    }
    if (qEnvironmentVariableIsSet("GAMS_BRUSH_CHAIN")) {
        QTest::keyClick(top,Qt::Key_Right);
        ASSERT_TRUE(pending());
        QTest::keyClick(top,Qt::Key_D,Qt::ControlModifier);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        ASSERT_EQ(draft.revision(),revision+4);
        EXPECT_EQ(editor->brushScene().brushes.size(),2*count);
        return;
    }
    if (qEnvironmentVariableIsSet("GAMS_BRUSH_CANCEL")) {
        w.findChild<QAction*>("duplicateBrush")->trigger();
        ASSERT_TRUE(pending());
        QTest::keyClick(top,Qt::Key_Escape);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },30000));
        EXPECT_EQ(draft.revision(),revision+2);
        EXPECT_TRUE(draft.document().originalBytes()==beforeCopy);
        return;
    }
    const bool shift = qEnvironmentVariableIsSet("GAMS_BRUSH_SHIFT");
    if (shift) {
        QTest::mousePress(top,Qt::LeftButton,Qt::ShiftModifier,center+QPoint(24,0));
        move(center+QPoint(24,24),Qt::LeftButton);
        report("shiftDrag");
        QTest::mouseRelease(top,Qt::LeftButton,Qt::ShiftModifier,center+QPoint(24,24));
    } else if (clipboard) {
        w.findChild<QAction*>("copyBrush")->trigger();
        report("copy");
        w.findChild<QAction*>("pasteBrush")->trigger();
        report("paste");
        for (int i=1;i<=12;++i) {
            move(center+QPoint(-i*2,0),Qt::NoButton);
            report("preview");
        }
        QTest::mouseClick(top,Qt::LeftButton,{},center-QPoint(24,0));
    } else {
        w.findChild<QAction*>("duplicateBrush")->trigger();
    }
    finish(shift ? "shift" : clipboard ? "place" : "duplicate");
    ASSERT_EQ(draft.revision(),revision+3);
    ASSERT_EQ(editor->brushScene().brushes.size(),2*count);
    ASSERT_EQ(draft.document().entities().first().brushes.size(),2*count);
    const auto& brushes = editor->brushScene().brushes;
    const auto offset = brushes[count].low - brushes[0].low;
    EXPECT_FALSE(offset.isNull());
    for (qsizetype i=0;i<count;++i) {
        ASSERT_EQ(brushes[i+count].low,brushes[i].low+offset);
        ASSERT_EQ(brushes[i+count].high,brushes[i].high+offset);
    }
    QTemporaryDir saved;
    ASSERT_TRUE(saved.isValid());
    auto copy = PendingMapCopy::prepare(draft,draft.revision(),saved.filePath("doubled.map"));
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy.value()->publish(draft));
    auto reopened = MapDocument::read(draft.lastCopy());
    ASSERT_TRUE(reopened);
    qInfo() << "saved-bytes" << reopened.value().originalBytes().size();
    EXPECT_EQ(reopened.value().sha256(),draft.document().sha256());
    EXPECT_EQ(reopened.value().entities().first().brushes.size(),2*count);
    ASSERT_TRUE(draft.undo());
    EXPECT_TRUE(draft.document().originalBytes()==beforeCopy);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.document().entities().first().brushes.size(),2*count);
    for (int i=0;i<3;++i) ASSERT_TRUE(draft.undo());
    EXPECT_TRUE(draft.document().originalBytes()==start);
}

TEST(BrushSelection, SharedPivotAcrossOwnersPreservesTextureAndCommitsOnlyOnce) {
    for (bool valve : {false, true}) {
        auto raw = valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                         : "{\n\"classname\" \"worldspawn\"\n}\n";
        MapDraft d(MapDocument::parse(raw).value());
        ASSERT_TRUE(d.addBox({-48, -16, 0}, {-16, 16, 16}, "A"));
        ASSERT_TRUE(d.addBox({32, 8, 16}, {80, 32, 64}, "B"));
        auto owner = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
        ASSERT_TRUE(owner);
        const BrushKeys both{{0, 0}, owner.value()};
        auto group = QUuid::createUuid();
        auto original = d.document().originalBytes();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), both, group));
        const auto grouped = d.document().originalBytes();
        MapDraft reopened(MapDocument::parse(grouped).value());
        for (const auto& b : BrushScene::build(reopened).brushes)
            EXPECT_EQ(b.group, group);
        auto scene = BrushScene::build(d);
        const QVector3D pivot(16, 8, 32);
        for (auto [h, v] : {QPair{0, 1}, QPair{0, 2}, QPair{1, 2}}) {
            auto rev = d.revision();
            ASSERT_TRUE(BrushSelection::transform(d, scene, both, {}, h, v, -1));
            EXPECT_EQ(d.revision(), rev + 1);
            auto rotated = BrushScene::build(d);
            ASSERT_EQ(rotated.brushes.size(), 2);
            for (int i = 0; i < 2; ++i) {
                const auto& a = scene.brushes[i];
                const auto& b = rotated.brushes[i];
                EXPECT_EQ(a.entity, b.entity);
                EXPECT_EQ(b.group, group);
                for (int f = 0; f < a.faces.size(); ++f)
                    for (auto p : a.faces[f].vertices) {
                        auto q = p;
                        q[h] = pivot[h] + p[v] - pivot[v];
                        q[v] = pivot[v] - p[h] + pivot[h];
                        EXPECT_TRUE(b.faces[f].vertices.contains(q));
                        EXPECT_NEAR(QVector3D::dotProduct(a.faces[f].u, p) + a.faces[f].shift.x(),
                                    QVector3D::dotProduct(b.faces[f].u, q) + b.faces[f].shift.x(), 0.001);
                    }
            }
            EXPECT_FALSE(BrushSelection::transform(d, scene, both, {16, 0, 0}, h, v, 0));
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), grouped);
        }
        // Only the second brush exceeds the bound. The first must not move either.
        const auto rev = d.revision();
        EXPECT_FALSE(BrushSelection::transform(d, scene, both, {32720, 0, 0}, 0, 1, 0));
        EXPECT_EQ(d.revision(), rev);
        EXPECT_EQ(d.document().originalBytes(), grouped);
        ASSERT_TRUE(BrushSelection::setGroup(d, scene, both, {}));
        EXPECT_EQ(d.document().originalBytes(), original);
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(), grouped);
        ASSERT_TRUE(d.redo());
        EXPECT_EQ(d.document().originalBytes(), original);
    }
}
TEST(BrushSelection, AlignsNineAnchorsWithGroupsAsRigidObjects) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({-31, -22, -11}, {-23, -14, -3}, "A"));
    ASSERT_TRUE(d.addBox({-10, -8, 1}, {0, 2, 10}, "B"));
    ASSERT_TRUE(d.addBox({23, 42, 61}, {64, 80, 100}, "C"));
    ASSERT_TRUE(d.addBox({130, 130, 130}, {150, 150, 150}, "UNSELECTED"));
    auto owner = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
    ASSERT_TRUE(owner);
    const BrushKeys group{{0, 0}, owner.value()};
    const auto tag = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), group, tag));
    BrushKeys selection = group;
    selection.insert({0, 1});
    const auto baseline = d.document().originalBytes();
    const auto source = BrushScene::build(d);
    const QVector3D groupLo(-31, -22, -11), groupHi(0, 2, 10), soloLo(23, 42, 61), soloHi(64, 80, 100);
    for (int axis = 0; axis < 3; ++axis) {
        for (auto anchor : {BrushAlignment::Minimum, BrushAlignment::Center, BrushAlignment::Maximum}) {
            SCOPED_TRACE(axis);
            const auto rev = d.revision();
            ASSERT_TRUE(BrushSelection::align(d, source, selection, axis, anchor));
            EXPECT_EQ(d.revision(), rev + 1);
            auto after = BrushScene::build(d);
            ASSERT_EQ(after.brushes.size(), source.brushes.size());
            for (int i = 0; i < after.brushes.size(); ++i) {
                const auto& a = source.brushes[i];
                const auto& b = after.brushes[i];
                const bool grouped = group.contains({a.entity, a.index});
                const auto low = grouped ? groupLo : soloLo;
                const auto high = grouped ? groupHi : soloHi;
                float offset = 0;
                if (selection.contains({a.entity, a.index})) {
                    if (anchor == BrushAlignment::Minimum)
                        offset = groupLo[axis] - low[axis];
                    if (anchor == BrushAlignment::Maximum)
                        offset = soloHi[axis] - high[axis];
                    if (anchor == BrushAlignment::Center)
                        offset = (groupLo[axis] + soloHi[axis] - low[axis] - high[axis]) * 0.5f;
                }
                QVector3D delta;
                delta[axis] = offset;
                EXPECT_EQ(b.low, a.low + delta);
                EXPECT_EQ(b.high, a.high + delta);
                EXPECT_EQ(b.entity, a.entity);
                EXPECT_EQ(b.group, a.group);
            }
            const auto bytes = d.document().originalBytes();
            ASSERT_TRUE(BrushSelection::align(d, after, selection, axis, anchor));
            EXPECT_EQ(d.revision(), rev + 1);
            EXPECT_FALSE(BrushSelection::align(d, source, selection, axis, anchor));
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), baseline);
            ASSERT_TRUE(d.redo());
            EXPECT_EQ(d.document().originalBytes(), bytes);
            ASSERT_TRUE(d.undo());
        }
    }
}
TEST(BrushSelection, MirrorsWedgeAndEntityAtCommonCenterWithTextureLockAndSingleUndo) {
    for (bool valve : {false, true}) {
        MapDraft d(MapDocument::parse(valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                                            : "{\n\"classname\" \"worldspawn\"\n}\n")
                       .value());
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge, {-40, -23, -16}, {-8, -7, 0}, 2, 4, "SLOPE"));
        ASSERT_TRUE(d.addBox({5, 10, 17}, {31, 38, 51}, "TRIM"));
        ASSERT_TRUE(d.addBox({150, 60, 10}, {170, 80, 30}, "UNSELECTED"));
        auto owner = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
        ASSERT_TRUE(owner);
        const BrushKeys keys{{0, 0}, owner.value()};
        const auto tag = QUuid::createUuid();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), keys, tag));
        const auto source = BrushScene::build(d);
        const auto baseline = d.document().originalBytes();
        const QVector3D twicePivot(-9, 15, 35);
        for (int axis = 0; axis < 3; ++axis) {
            SCOPED_TRACE(axis);
            const auto rev = d.revision();
            ASSERT_TRUE(BrushSelection::mirror(d, source, keys, axis));
            EXPECT_EQ(d.revision(), rev + 1);
            auto result = BrushScene::build(d);
            ASSERT_EQ(result.brushes.size(), 3);
            for (int i = 0; i < result.brushes.size(); ++i) {
                const auto& a = source.brushes[i];
                const auto& b = result.brushes[i];
                const bool moved = keys.contains({a.entity, a.index});
                EXPECT_EQ(b.entity, a.entity);
                EXPECT_EQ(b.group, a.group);
                ASSERT_EQ(b.faces.size(), a.faces.size());
                for (int f = 0; f < a.faces.size(); ++f) {
                    const auto& oldFace = a.faces[f];
                    const auto& newFace = b.faces[f];
                    auto inward = oldFace.inward;
                    if (moved)
                        inward[axis] *= -1;
                    EXPECT_LT((inward - newFace.inward).length(), 1e-5f);
                    for (auto p : oldFace.vertices) {
                        auto q = p;
                        if (moved)
                            q[axis] = twicePivot[axis] - p[axis];
                        EXPECT_TRUE(std::any_of(newFace.vertices.begin(), newFace.vertices.end(),
                                                [&](auto v) { return (v - q).length() < 0.001f; }));
                        EXPECT_NEAR(QVector3D::dotProduct(oldFace.u, p) + oldFace.shift.x(),
                                    QVector3D::dotProduct(newFace.u, q) + newFace.shift.x(), 0.001);
                        EXPECT_NEAR(QVector3D::dotProduct(oldFace.v, p) + oldFace.shift.y(),
                                    QVector3D::dotProduct(newFace.v, q) + newFace.shift.y(), 0.001);
                    }
                }
            }
            const auto mirrored = d.document().originalBytes();
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(d.document().originalBytes(), baseline);
            ASSERT_TRUE(d.redo());
            EXPECT_EQ(d.document().originalBytes(), mirrored);
            ASSERT_TRUE(d.undo());
        }
    }
}
TEST(ComponentTransform, GroupUsesCommonCenterForSignedScaleEulerRotationAndOffset) {
    for (bool valve : {false, true}) {
        auto raw = valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                         : "{\n\"classname\" \"worldspawn\"\n}\n";
        MapDraft d(MapDocument::parse(raw).value());
        ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge, {-45, -16, 0}, {-13, 8, 28}, 2, 4, "RAMP"));
        ASSERT_TRUE(d.addBox({15, -8, 6}, {55, 32, 44}, "WALL"));
        ASSERT_TRUE(d.addBox({100, 100, 100}, {132, 132, 132}, "UNSELECTED"));
        auto owner = gams::fixtures::bindBrush(d, 0, 1, "func_wall");
        ASSERT_TRUE(owner);
        BrushKeys selected{{0, 0}, owner.value()};
        auto tag = QUuid::createUuid();
        ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), selected, tag));
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Append, owner.value().first, 0, "origin", "18 8 24"}}));
        auto source = BrushScene::build(d);
        auto before = d.document().originalBytes();
        const auto pivot = QVector3D(5, 8, 22);
        for (auto angles : {QVector3D(0, 0, 90), QVector3D(18, -24.5f, 36)}) {
            const auto rev = d.revision();
            ComponentTransform opts{{9.5, -2, 7}, angles, {-1.5, 0.5, 2}};
            auto rotation = QQuaternion::fromAxisAndAngle(0, 0, 1, angles.z()) *
                            QQuaternion::fromAxisAndAngle(0, 1, 0, angles.y()) *
                            QQuaternion::fromAxisAndAngle(1, 0, 0, angles.x());
            auto move = [&](QVector3D p) {
                return pivot + opts.offset + rotation.rotatedVector((p - pivot) * opts.scale);
            };
            auto result = BrushSelection::transformComponents(d, source, selected, opts);
            ASSERT_TRUE(result) << result.error().message.toStdString();
            EXPECT_EQ(d.revision(), rev + 1);
            auto edited = BrushScene::build(d);
            ASSERT_EQ(edited.brushes.size(), source.brushes.size());
            auto origin = d.firstValue(owner.value().first, "origin").split(' ');
            ASSERT_EQ(origin.size(), 3);
            EXPECT_LT(
                (QVector3D(origin[0].toFloat(), origin[1].toFloat(), origin[2].toFloat()) - move({18, 8, 24}))
                    .length(),
                0.001);
            for (int i = 0; i < edited.brushes.size(); ++i) {
                const auto& old = source.brushes[i];
                const auto& brush = edited.brushes[i];
                const bool transformed = selected.contains({old.entity, old.index});
                EXPECT_EQ(brush.group, old.group);
                EXPECT_EQ(brush.entity, old.entity);
                ASSERT_EQ(brush.faces.size(), old.faces.size());
                for (int f = 0; f < brush.faces.size(); ++f) {
                    const auto& a = old.faces[f];
                    const auto& b = brush.faces[f];
                    for (auto p : a.vertices) {
                        auto q = transformed ? move(p) : p;
                        EXPECT_TRUE(std::any_of(b.vertices.begin(), b.vertices.end(),
                                                [&](auto v) { return (v - q).length() < 0.003f; }));
                        if (valve || angles.x() == 0 || !transformed) {
                            EXPECT_NEAR(QVector3D::dotProduct(b.u, q) + b.shift.x(),
                                        QVector3D::dotProduct(a.u, p) + a.shift.x(), 0.003);
                            EXPECT_NEAR(QVector3D::dotProduct(b.v, q) + b.shift.y(),
                                        QVector3D::dotProduct(a.v, p) + a.shift.y(), 0.003);
                        }
                    }
                }
            }
            auto after = d.document().originalBytes();
            ASSERT_TRUE(d.undo());
            EXPECT_EQ(before, d.document().originalBytes());
            ASSERT_TRUE(d.redo());
            EXPECT_EQ(after, d.document().originalBytes());
            ASSERT_TRUE(d.undo());
        }
    }
}
TEST(ComponentTransform, ShearKeepsOppositeEdgeAndValveTextureCoordinatesAndMovesEntityPivot) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n").value());
    ASSERT_TRUE(d.addBox({0,0,0},{32,64,16},"GRID"));
    ASSERT_TRUE(d.addBox({32,0,0},{64,64,16},"GRID"));
    auto door = d.convertBrushes({{0,0},{0,1}},"func_door");
    ASSERT_TRUE(door);
    const int id = door.value().cbegin()->first;
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Append,id,0,"origin","32 32 8"}}));
    const auto original = d.document().originalBytes();
    const auto scene = BrushScene::build(d);
    ComponentTransform transform;
    transform.pivot = QVector3D{};
    transform.shear = {0,1,.5};
    ASSERT_TRUE(BrushSelection::transformComponents(d,scene,door.value(),transform));
    const auto moved = BrushScene::build(d);
    ASSERT_EQ(moved.brushes.size(),2);
    EXPECT_EQ(d.firstValue(id,"origin"),"48 32 8");
    for (int i=0; i<2; ++i) {
        const auto& old = scene.brushes[i];
        const auto& next = moved.brushes[i];
        for (int f=0; f<old.faces.size(); ++f) {
            const auto& a = old.faces[f];
            const auto& b = next.faces[f];
            for (const auto p : a.vertices) {
                const auto q = p + QVector3D(.5f*p.y(),0,0);
                EXPECT_TRUE(std::any_of(b.vertices.begin(),b.vertices.end(),[&](auto v){return (q-v).length()<.01f;}));
                EXPECT_NEAR(QVector3D::dotProduct(p,a.u)+a.shift.x(),QVector3D::dotProduct(q,b.u)+b.shift.x(),.001);
                EXPECT_NEAR(QVector3D::dotProduct(p,a.v)+a.shift.y(),QVector3D::dotProduct(q,b.v)+b.shift.y(),.001);
            }
        }
    }
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(),original);
}
TEST(ComponentTransform, UnchangedAndRejectedOperationsPreserveWholeSelectionAndHistory) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({0, 0, 0}, {16, 16, 16}, "FIRST"));
    ASSERT_TRUE(d.addBox({160, 0, 0}, {192, 16, 16}, "LAST"));
    const auto source = BrushScene::build(d);
    const BrushKeys keys{{0, 0}, {0, 1}};
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    ASSERT_TRUE(BrushSelection::transformComponents(d, source, keys, {}));
    // Only the second member exceeds the world limit.
    EXPECT_FALSE(BrushSelection::transformComponents(d, source, keys, {{32600, 0, 0}, {}, {1, 1, 1}}));
    EXPECT_FALSE(BrushSelection::transformComponents(d, source, keys, {{}, {}, {1, 0, 1}}));
    EXPECT_FALSE(BrushSelection::transformComponents(d, source, keys, {{}, {float(qQNaN()), 0, 0}, {1, 1, 1}}));
    EXPECT_EQ(d.document().originalBytes(), before);
    EXPECT_EQ(d.revision(), rev);
    ASSERT_TRUE(BrushSelection::transformComponents(d, source, keys, {{-4, 7, 12}, {}, {0.5f, 1, 1}}));
    auto moved = BrushScene::build(d);
    ASSERT_EQ(moved.brushes.size(), 2);
    EXPECT_EQ(moved.brushes[0].low, QVector3D(44, 7, 12));
    EXPECT_EQ(moved.brushes[1].high, QVector3D(140, 23, 28));
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), before);
}
TEST(ComponentTransform, ContextMenuAndCtrlMEditGroupAsOneUndoStep) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-32, -16, 0}, {8, 16, 16}, "FIRST"));
    ASSERT_TRUE(d.addBox({16, -16, 0}, {32, 16, 16}, "LAST"));
    auto tag = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), {{0, 0}, {0, 1}}, tag));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* action = w.findChild<QAction*>("transformComponents");
    ASSERT_TRUE(top && action);
    EXPECT_FALSE(action->isEnabled());
    const auto scale = std::clamp(.82f * std::min(top->width()/256.f, top->height()/128.f), .01f, 2.f);
    const QPoint firstCenter(qRound(top->width()*.5 - 12*scale), qRound(top->height()*.5));
    QTest::mouseClick(top, Qt::LeftButton, {}, firstCenter);
    ASSERT_TRUE(action->isEnabled());
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    for (bool cancel : {true, false}) {
        QMenu* menu = nullptr;
        if (cancel) {
            QTest::mouseClick(top, Qt::RightButton, {}, top->rect().center());
            menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            ASSERT_TRUE(menu && menu->actions().contains(action));
        }
        bool visited = false;
        QTimer modalTimer;
        QObject::connect(&modalTimer, &QTimer::timeout, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            modalTimer.stop();
            auto close = qScopeGuard([&] {
                if (dialog->isVisible())
                    dialog->reject();
            });
            auto* offset = dialog->findChild<QDoubleSpinBox*>("componentOffsetY");
            auto* angle = dialog->findChild<QDoubleSpinBox*>("componentAngleZ");
            auto* scale = dialog->findChild<QDoubleSpinBox*>("componentScaleX");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(offset && angle && scale && buttons);
            visited = true;
            EXPECT_EQ(scale->value(), 1);
            offset->setValue(24);
            angle->setValue(90);
            if (cancel) {
                buttons->button(QDialogButtonBox::Cancel)->click();
                return;
            }
            scale->setValue(0);
            buttons->button(QDialogButtonBox::Ok)->click();
            EXPECT_EQ(d.revision(), rev);
            EXPECT_TRUE(dialog->isVisible());
            scale->setValue(2);
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        modalTimer.start(1);
        if (menu) {
            menu->setActiveAction(action);
            QTest::keyClick(menu, Qt::Key_Return);
        } else {
            w.activateWindow();
            top->setFocus();
            QApplication::processEvents();
            QTest::keyClick(top, Qt::Key_M, Qt::ControlModifier);
        }
        ASSERT_TRUE(visited);
        if (cancel)
            EXPECT_EQ(d.document().originalBytes(), before);
    }
    EXPECT_EQ(d.revision(), rev + 1);
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 2);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(-16, -40, 0));
    EXPECT_EQ(scene.brushes[1].high, QVector3D(16, 88, 16));
    EXPECT_EQ(scene.brushes[1].group, tag);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), before);
}
TEST(BrushSelection, ArrowsMoveClickedPointWithoutVertexOption) {
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","-13 5 17.125000"}}));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","point-arrow-keys");
    prefs.setValue("editor/grid/nudge",false);
    prefs.setValue("editor/grid/size","16");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    QTest::mouseClick(top,Qt::LeftButton,{},top->rect().center());
    ASSERT_EQ(editor->selectedEntity(),1);
    ASSERT_EQ(w.focusWidget(),top);
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    QTest::keyClick(w.focusWidget(),Qt::Key_Right);
    ASSERT_EQ(d.revision(),rev+1);
    EXPECT_EQ(d.firstValue(1,"origin"),"0 5 17.125000");
    EXPECT_EQ(editor->selectedEntity(),1);
    EXPECT_EQ(editor->brushScene().points.first().position,QVector3D(0,5,17.125));
    ASSERT_EQ(w.focusWidget(),top);
    QTest::keyClick(w.focusWidget(),Qt::Key_Down);
    EXPECT_EQ(d.firstValue(1,"origin"),"0 0 17.125000");
    auto* front = editor->findChild<QWidget*>("frontView");
    auto* side = editor->findChild<QWidget*>("sideView");
    ASSERT_TRUE(front && side);
    front->setFocus();
    QTest::keyClick(w.focusWidget(),Qt::Key_Up);
    EXPECT_EQ(d.firstValue(1,"origin"),"0 0 32");
    side->setFocus();
    QTest::keyClick(w.focusWidget(),Qt::Key_Left);
    EXPECT_EQ(d.firstValue(1,"origin"),"0 -16 32");
    for (int i=0;i<4;++i) editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}

TEST(BrushSelection, ArrowsMovePointGroupAndMixedSelectionTogether) {
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-24,-16,0},{24,16,32},"GRID"));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","light"},{"origin","-61 0 16"}}));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_target"},{"origin","61 0 16"}}));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    const auto scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    auto at = [&](int x) { return QPoint(qRound(top->width()*.5 + x*scale),qRound(top->height()*.5)); };
    for (bool mixed : {false,true}) {
        SCOPED_TRACE(mixed);
        QTest::mouseClick(top,Qt::LeftButton,{},at(-61));
        ASSERT_EQ(editor->selectedEntity(),1);
        QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(61));
        if (mixed) QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,at(0));
        ASSERT_EQ(editor->selectedBrushes().size(),mixed ? 1 : 0);
        const auto before = d.document().originalBytes();
        const auto rev = d.revision();
        ASSERT_EQ(w.focusWidget(),top);
        QTest::keyClick(w.focusWidget(),Qt::Key_Right);
        ASSERT_EQ(d.revision(),rev+1);
        EXPECT_EQ(d.firstValue(1,"origin"),"-58 0 16");
        EXPECT_EQ(d.firstValue(2,"origin"),"64 0 16");
        EXPECT_EQ(editor->brushScene().brushes.first().high.x(),mixed ? 27 : 24);
        QTest::keyClick(w.focusWidget(),Qt::Key_Right);
        EXPECT_EQ(d.firstValue(1,"origin"),"-42 0 16");
        EXPECT_EQ(d.firstValue(2,"origin"),"80 0 16");
        EXPECT_EQ(editor->brushScene().brushes.first().high.x(),mixed ? 43 : 24);
        editor->undo(false);
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(),before);
    }
}

TEST(BrushSelection, ArrowsSnapCompoundDoorToNextLineInEach2DPlane) {
    const QByteArray world = "{\n\"classname\" \"worldspawn\"\n}\n";
    MapDraft seed(MapDocument::parse(world).value());
    ASSERT_TRUE(seed.addBox({-1480,495,544},{-1464,527,552},"DOOR"));
    ASSERT_TRUE(seed.addBox({-1464,495,544},{-1448,527,552},"DOOR"));
    auto door = seed.document().originalBytes();
    door.replace("\"worldspawn\"","\"func_door\"\n\"targetname\" \"panel\"");
    const auto bytes = world+door;
    QTemporaryDir temp;
    QFile file(temp.filePath("arrows.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(bytes),bytes.size());
    file.close();
    Window window;
    window.resize(1440,900);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->openMap(file.fileName()));
    auto& draft = *studio->activeDraft();
    auto* grid = editor->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(grid);
    editor->frame();
    const auto screenshot = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    auto select = [&] { editor->locateEntity(1,true); };
    auto check = [&](QVector3D low) {
        const auto& brushes = editor->brushScene().brushes;
        ASSERT_EQ(brushes.size(),2);
        EXPECT_EQ(brushes.at(0).low,low);
        EXPECT_EQ(brushes.at(1).low,low+QVector3D(16,0,0));
        EXPECT_EQ(brushes.at(1).high,low+QVector3D(32,32,8));
        EXPECT_EQ(editor->selectedBrushes().size(),2);
        EXPECT_EQ(draft.firstValue(1,"targetname"),"panel");
    };
    const QVector3D initial(-1480,495,544);
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    grid->setCurrentText("16");
    QTest::mouseClick(top,Qt::LeftButton,{},top->rect().center());
    ASSERT_EQ(window.focusWidget(),top);
    ASSERT_FALSE(editor->selectedBrushes().isEmpty());
    const auto clicked = editor->selectedBrushes();
    QTest::keyClick(window.focusWidget(),Qt::Key_Up);
    for (auto key : clicked) {
        ASSERT_EQ(key.first,1);
        EXPECT_EQ(editor->brushScene().brushes.at(key.second).high.y(),528);
    }
    editor->undo(false);
    ASSERT_EQ(draft.document().originalBytes(),bytes);
    select();
    top->setFocus();
    check(initial);
    const auto rev = draft.revision();
    if (!screenshot.isEmpty()) EXPECT_TRUE(top->grab().save(screenshot+"/before.png"));
    QTest::keyClick(top,Qt::Key_Up);
    ASSERT_EQ(draft.revision(),rev+1);
    check({-1480,496,544}); // The top edge goes from 527 to 528.
    QTest::keyClick(top,Qt::Key_Up);
    check({-1480,512,544}); // Already aligned, so advance to 544.
    QTest::keyClick(top,Qt::Key_Down);
    check({-1480,496,544});
    QTest::keyClick(top,Qt::Key_Right);
    check({-1472,496,544});
    if (!screenshot.isEmpty()) EXPECT_TRUE(top->grab().save(screenshot+"/aligned.png"));
    QTest::keyClick(top,Qt::Key_Right);
    check({-1456,496,544});
    grid->setCurrentText("8");
    QTest::keyClick(top,Qt::Key_Left);
    check({-1464,496,544});
    QTest::keyClick(top,Qt::Key_Down);
    check({-1464,488,544});
    for (int i=0; i<7; ++i) editor->undo(false);
    ASSERT_EQ(draft.document().originalBytes(),bytes);

    struct Case { const char* pane; Qt::Key key; QVector3D delta; };
    grid->setCurrentText("16");
    for (const auto& test : {
        Case{"topView",Qt::Key_Left,{-8,0,0}}, Case{"topView",Qt::Key_Down,{0,-15,0}},
        Case{"frontView",Qt::Key_Left,{-8,0,0}}, Case{"frontView",Qt::Key_Up,{0,0,8}},
        Case{"sideView",Qt::Key_Right,{0,1,0}}, Case{"sideView",Qt::Key_Down,{0,0,-16}},
        Case{"sideView",Qt::Key_Up,{0,0,8}}}) {
        SCOPED_TRACE(test.pane);
        auto* pane = editor->findChild<QWidget*>(test.pane);
        ASSERT_TRUE(pane);
        select();
        pane->setFocus();
        const auto before = draft.revision();
        QTest::keyClick(pane,test.key);
        ASSERT_EQ(draft.revision(),before+1);
        check(initial+test.delta);
        editor->undo(false);
        EXPECT_EQ(draft.document().originalBytes(),bytes);
    }
}

TEST(BrushSelection, ArrowsMovePointsWithoutSnapAndRejectOutOfBounds) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_target"},{"origin","65534 5 1"}}));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","point-arrow-no-snap");
    prefs.setValue("editor/selection/snap",false);
    prefs.setValue("editor/grid/size","16");
    editor->restoreConfiguration(prefs);
    editor->locateEntity(1,true);
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    top->setFocus();
    const auto before = draft.document().originalBytes();
    QTest::keyClick(top,Qt::Key_Right);
    EXPECT_EQ(draft.document().originalBytes(),before);
    EXPECT_EQ(editor->selectedEntity(),1);
    QTest::keyClick(top,Qt::Key_Up);
    EXPECT_EQ(draft.firstValue(1,"origin"),"65534 21 1");
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(BrushSelection, ArrowsIgnoreEmptySelectionCameraAndNumbers) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-13,-11,1},{19,21,33},"GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(top && camera);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    const auto before = draft.revision();
    QTest::keyClick(top,Qt::Key_Right);
    EXPECT_EQ(draft.revision(),before);
    editor->locateEntity(0,true);
    ASSERT_EQ(editor->selectedBrushes().size(),1);
    QTest::keyClick(camera,Qt::Key_Right);
    QTest::keyClick(top,Qt::Key_6);
    QTest::keyClick(top,Qt::Key_Up,Qt::ShiftModifier);
    QTest::keyClick(top,Qt::Key_6,Qt::KeypadModifier);
    EXPECT_EQ(draft.revision(),before);
    top->setFocus();
    QTest::keyClick(top,Qt::Key_Right);
    ASSERT_EQ(draft.revision(),before+1);
    EXPECT_EQ(editor->brushScene().brushes.first().low,QVector3D(0,-11,1));
    QKeyEvent repeat(QEvent::KeyPress,Qt::Key_Right,Qt::NoModifier,QString(),true);
    QApplication::sendEvent(top,&repeat);
    EXPECT_EQ(editor->brushScene().brushes.first().low,QVector3D(16,-11,1));
}

TEST(BrushSelection, ArrowRepeatsUsePendingSelectionPosition) {
    Window window;
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-13,-11,1},{19,21,33},"GRID"));
    const auto& doc = draft.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    ASSERT_TRUE(draft.appendGeneratedBrushes(draft.documentId(),draft.revision(),0,(box+'\n').repeated(2047),2047));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    editor->findChild<QComboBox*>("editorGrid")->setCurrentText("16");
    editor->locateEntity(0,true);
    ASSERT_EQ(editor->selectedBrushes().size(),2048);
    top->setFocus();
    auto pending = [&] { return window.findChild<QFutureWatcherBase*>("pendingSelectionEdit"); };
    QTest::keyClick(top,Qt::Key_Right);
    ASSERT_TRUE(pending());
    for (int i=0; i<2; ++i) {
        QKeyEvent repeat(QEvent::KeyPress,Qt::Key_Right,Qt::NoModifier,QString(),true);
        QApplication::sendEvent(top,&repeat);
    }
    ASSERT_TRUE(QTest::qWaitFor([&] { return !pending(); },15000));
    ASSERT_EQ(editor->brushScene().brushes.size(),2048);
    for (const auto& brush : editor->brushScene().brushes)
        ASSERT_EQ(brush.high,QVector3D(64,21,33)); // 19 -> 32 -> 48 -> 64
}

TEST(BrushSelection, ArrowKeysMoveSelectedBrushesOneCurrentGridStepInEachView) {
    Window w;
    w.resize(1440,900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-47,-13,-11},{-15,19,21},"LEFT"));
    ASSERT_TRUE(d.addBox({17,-13,-11},{49,19,21},"RIGHT"));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","solid-arrow-keys");
    prefs.setValue("editor/grid/nudge",false); // Also covers configurations saved by older versions.
    prefs.setValue("editor/selection/snap",false); // With snap off, preserve the original grid offset.
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* grid = editor->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(top && grid);
    const auto scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    auto center = [&](int relativeX) {
        return QPoint(qRound(top->width()*.5+relativeX*scale),qRound(top->height()*.5));
    };
    grid->setCurrentText("8");
    auto revision = d.revision();
    QTest::keyClick(top,Qt::Key_Right);
    EXPECT_EQ(d.revision(),revision);
    QTest::mouseClick(top,Qt::LeftButton,{},center(-32));
    QTest::keyClick(top,Qt::Key_Right);
    ASSERT_EQ(d.revision(),++revision);
    const auto afterSingle = BrushScene::build(d).brushes;
    EXPECT_EQ(afterSingle[0].low,QVector3D(-39,-13,-11));
    EXPECT_EQ(afterSingle[1].low,QVector3D(17,-13,-11));
    QTest::mouseClick(top,Qt::LeftButton,Qt::ControlModifier,center(32));

    struct Plane { const char* name; int horizontal, vertical; };
    QVector3D offset;
    QByteArray beforeLastKey;
    for (const auto plane : {Plane{"topView",0,1}, Plane{"frontView",0,2}, Plane{"sideView",1,2}}) {
        SCOPED_TRACE(plane.name);
        auto* pane = editor->findChild<QWidget*>(plane.name);
        ASSERT_TRUE(pane);
        pane->setFocus();
        for (auto key : {Qt::Key_Up,Qt::Key_Right,Qt::Key_Down,Qt::Key_Left}) {
            const bool positive = key == Qt::Key_Up || key == Qt::Key_Right;
            const int step = positive ? 16 : 4;
            grid->setCurrentText(QString::number(step));
            beforeLastKey = d.document().originalBytes();
            QTest::keyClick(pane,key);
            ASSERT_EQ(d.revision(),++revision);
            offset[(key == Qt::Key_Up || key == Qt::Key_Down) ? plane.vertical : plane.horizontal]
                += positive ? step : -step;
            const auto moved = BrushScene::build(d).brushes;
            ASSERT_EQ(moved.size(),afterSingle.size());
            for (int i=0; i<moved.size(); ++i) {
                EXPECT_EQ(moved[i].low,afterSingle[i].low+offset);
                EXPECT_EQ(moved[i].high,afterSingle[i].high+offset);
            }
        }
    }
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),beforeLastKey);
}
TEST(BrushSelection, MixedMarqueeInvalidPointLeavesWholeSelectionUntouched) {
    MapDraft d(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(d.addBox({-16,-16,0},{16,16,16},"GRID"));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","light"},{"origin","0 0 8"}}));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","light"},{"origin","65534 0 16"}}));
    const auto bytes = d.document().originalBytes();
    const auto revision = d.revision();
    const auto scene = BrushScene::build(d);
    for (int invalid : {2, 0, 999}) {
        EXPECT_FALSE(BrushSelection::transform(d,scene,{{0,0}},{8,0,0},0,1,0,true,nullptr,{1,invalid}));
        ComponentTransform stretch;
        stretch.scale = {2,1,1};
        EXPECT_FALSE(BrushSelection::transformComponents(d,scene,{{0,0}},stretch,nullptr,{1,invalid}));
        EXPECT_EQ(d.revision(),revision);
        EXPECT_EQ(d.document().originalBytes(),bytes);
    }
}
TEST(BrushSelection, MixedBatchMatchesSingleMoveAndRejectsInvalidTail) {
    const QByteArray head = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(head+"}").value());
    ASSERT_TRUE(seed.addBox({-16,-32,0},{16,32,16},"GRID"));
    const auto& doc = seed.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray()+" // keep\n";
    const auto tail = "}\n{\"classname\" \"light\" \"origin\" \"1 2 3.125\"}\n"
                      "{\"classname\" \"func_wall\"\n"+box+"}\n{\"classname\" \"info_target\" \"origin\" \"65534 0 0\"}\n";
    for (bool lock : {true,false}) {
        const auto input = head+box.repeated(513)+tail;
        MapDraft large(MapDocument::parse(input).value()), single(MapDocument::parse(head+box+tail).value());
        const auto scene = BrushScene::build(large);
        const QVector3D delta(128.5f,-32,16);
        BrushKeys keys{{2,0}};
        for (int i=1; i<=512; ++i) keys.insert({0,i});
        const auto revision = large.revision();
        EXPECT_FALSE(BrushSelection::transform(large,scene,keys,delta,0,1,0,lock,nullptr,{1,3}));
        EXPECT_EQ(large.revision(),revision);
        ASSERT_TRUE(BrushSelection::transform(single,BrushScene::build(single),{{0,0},{2,0}},delta,0,1,0,lock,nullptr,{1}));
        ASSERT_TRUE(BrushSelection::transform(large,scene,keys,delta,0,1,0,lock,nullptr,{1}));
        const auto& expected = single.document();
        const auto span = expected.entities().first().brushes.first().span;
        const auto moved = expected.view(span).toByteArray()+" // keep\n";
        ASSERT_TRUE(large.document().originalBytes()==head+box+moved.repeated(511)+expected.originalBytes().mid(span.begin));
        EXPECT_EQ(large.revision(),revision+1);
        ASSERT_TRUE(large.undo());
        EXPECT_TRUE(large.document().originalBytes()==input);
    }
}
TEST(BrushSelection, MixedScaleMatchesGeneralWriterAndKeepsModelSize) {
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({-16,-32,0},{16,32,16},"GRID"));
    const auto& doc = seed.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray()+" // keep\n";
    const auto input = header+box.repeated(513)+"}\n"
        "{\"classname\" \"cycler\" \"model\" \"fan.mdl\" \"scale\" \"1.250\" \"origin\" \"4 2 3.125\"}\n"
        "{\"classname\" \"func_door\" \"origin\" \"12 2 0\"\n"+box+"}\n"
        "{\"classname\" \"light\" \"origin\" \"65534 0 0\"}\n";
    for (bool lock : {true,false}) {
        MapDraft draft(MapDocument::parse(input).value()), reference(MapDocument::parse(input).value());
        const auto scene = BrushScene::build(draft);
        BrushKeys keys{{2,0}};
        for (int i=1;i<=512;++i) keys.insert({0,i});
        ComponentTransform t;
        t.scale = {1.5f,.75f,1};
        t.pivot = QVector3D(-16,-32,0);
        t.offset = {-8,0,0};
        t.lockMove = t.lockScale = lock;
        BrushScene prepared;
        EXPECT_FALSE(BrushSelection::transformComponents(draft,scene,keys,t,&prepared,{1,3}));
        EXPECT_EQ(draft.document().originalBytes(),input);
        ASSERT_TRUE(BrushSelection::transformComponents(reference,scene,keys,t,nullptr,{1}));
        ASSERT_TRUE(BrushSelection::transformComponents(draft,scene,keys,t,&prepared,{1}));
        ASSERT_TRUE(draft.document().originalBytes()==reference.document().originalBytes());
        EXPECT_EQ(draft.firstValue(1,"origin"),"6 -6.5 3.125");
        EXPECT_EQ(draft.firstValue(1,"scale"),"1.250");
        EXPECT_EQ(draft.firstValue(2,"origin"),"18 -6.5 0");
        const auto rebuilt = BrushScene::build(reference);
        ASSERT_EQ(prepared.points.size(),rebuilt.points.size());
        ASSERT_EQ(prepared.brushes.size(),rebuilt.brushes.size());
        EXPECT_EQ(prepared.entityLabels,rebuilt.entityLabels);
        for (int i=0;i<rebuilt.points.size();++i)
            EXPECT_EQ(prepared.points[i].position,rebuilt.points[i].position);
        for (int i=0;i<rebuilt.brushes.size();++i) {
            EXPECT_EQ(prepared.brushes[i].low,rebuilt.brushes[i].low);
            EXPECT_EQ(prepared.brushes[i].high,rebuilt.brushes[i].high);
            EXPECT_EQ(prepared.brushes[i].sourceDigest,rebuilt.brushes[i].sourceDigest);
        }
        EXPECT_TRUE(prepared.brushes.first().faces.isSharedWith(scene.brushes.first().faces));
    }
}
static void checkMixedMarquee(int count, bool stretch = false) {
    Window w;
    w.resize(1320, 860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-48,-32,0},{48,32,32},"GRID"));
    if (count > 1) {
        const auto box = d.document().view(d.document().entities().first().brushes.first().span).toByteArray();
        ASSERT_TRUE(d.appendGeneratedBrushes(d.documentId(),d.revision(),0,(box+'\n').repeated(count-1),count-1));
    }
    for (const QString origin : {"-24 8 16.125","64 -8 24","96 0 0","-96 0 0"})
        ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_target"},{"origin",origin}}));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","mixed-marquee-test");
    prefs.setValue("editor/grid/autoConfirm",count>1);
    prefs.setValue("editor/grid/size","8");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(.82f * std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    auto pos = [&](int x, int y) {
        return QPoint(qRound(top->width()*.5 + x*scale),qRound(top->height()*.5 - y*scale));
    };
    QTest::mousePress(top,Qt::LeftButton,{},pos(-80,48));
    QTest::mouseRelease(top,Qt::LeftButton,{},pos(80,-48));
    if (count==1) QTest::keyClick(top,Qt::Key_Return);
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    if (stretch) {
        const auto handle = pos(48,0)+QPoint(5,0);
        const auto end = pos(96,0)+QPoint(5,0);
        QTest::mousePress(top,Qt::LeftButton,{},handle);
        ASSERT_EQ(top->cursor().shape(),Qt::SizeHorCursor);
        QTest::mouseMove(top,end);
        ASSERT_EQ(d.revision(),rev);
        const auto preview = top->grab().toImage();
        const auto target = pos(-12,8)*preview.devicePixelRatio();
        int marked = 0;
        const int radius = qCeil(7*preview.devicePixelRatio());
        for (int y=-radius;y<=radius;++y) for (int x=-radius;x<=radius;++x)
            marked += preview.pixelColor(target+QPoint(x,y))==QColor("#ffd36b");
        EXPECT_GT(marked,0);
        QTest::mouseRelease(top,Qt::LeftButton,{},end);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !editor->hasPendingEdit(); },10000));
        ASSERT_EQ(d.revision(),rev+1);
        EXPECT_EQ(editor->brushScene().brushes.first().high.x(),96);
        EXPECT_EQ(d.firstValue(1,"origin"),"-12 8 16.125");
        EXPECT_EQ(d.firstValue(2,"origin"),"120 -8 24");
        EXPECT_EQ(d.firstValue(3,"origin"),"96 0 0");
        EXPECT_EQ(d.firstValue(4,"origin"),"-96 0 0");
        const auto scaled = d.document().originalBytes();
        const auto left = pos(-48,0)-QPoint(5,0);
        const auto shrink = pos(24,0)-QPoint(5,0);
        if (count>1) {
            QTest::mousePress(top,Qt::LeftButton,{},left);
            QTest::mouseMove(top,shrink);
            QTest::mouseRelease(top,Qt::LeftButton,{},shrink);
            ASSERT_TRUE(editor->hasPendingEdit());
            QTest::keyClick(top,Qt::Key_Escape);
            ASSERT_TRUE(QTest::qWaitFor([&] { return !editor->hasPendingEdit(); },10000));
            ASSERT_EQ(d.revision(),rev+1);
            EXPECT_EQ(d.document().originalBytes(),scaled);
        }
        QTest::mousePress(top,Qt::LeftButton,{},pos(0,0));
        QTest::mouseMove(top,pos(16,8));
        QTest::mouseRelease(top,Qt::LeftButton,{},pos(16,8));
        ASSERT_TRUE(QTest::qWaitFor([&] { return !editor->hasPendingEdit(); },10000));
        EXPECT_EQ(d.firstValue(1,"origin"),"4 16 16.125");
        EXPECT_EQ(d.firstValue(2,"origin"),"136 0 24");
        const auto moved = d.document().originalBytes();
        const auto step = pos(16,8)-pos(0,0);
        QTest::mousePress(top,Qt::LeftButton,{},left+step);
        QTest::mouseMove(top,shrink+step);
        QTest::mouseRelease(top,Qt::LeftButton,{},shrink+step);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !editor->hasPendingEdit(); },10000));
        EXPECT_EQ(d.firstValue(1,"origin"),"58 16 16.125");
        EXPECT_EQ(d.firstValue(2,"origin"),"124 0 24");
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(),moved);
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(),scaled);
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(),before);
        editor->undo(true);
        EXPECT_EQ(d.document().originalBytes(),scaled);
        return;
    }
    auto drag = [&](QPoint from, QPoint to) {
        QTest::mousePress(top,Qt::LeftButton,{},from);
        QTest::mouseMove(top,to);
        if (d.revision()==rev) {
            EXPECT_EQ(d.document().originalBytes(),before);
            const auto image = top->grab().toImage();
            const auto center = (pos(80,0)*image.devicePixelRatio());
            int marked = 0;
            const int radius = qCeil(7*image.devicePixelRatio());
            for (int j=-radius; j<=radius; ++j)
                for (int i=-radius; i<=radius; ++i)
                    marked += image.pixelColor(center+QPoint(i,j))==QColor("#ffd36b");
            EXPECT_GT(marked,0);
        }
        QTest::mouseRelease(top,Qt::LeftButton,{},to);
        if (count>1) {
            EXPECT_TRUE(w.findChild<QFutureWatcherBase*>("pendingSelectionEdit"));
            EXPECT_TRUE(QTest::qWaitFor([&] { return !w.findChild<QFutureWatcherBase*>("pendingSelectionEdit"); },10000));
        }
    };
    drag(pos(0,0),pos(16,8));
    EXPECT_EQ(d.revision(),rev+1);
    const auto moved = BrushScene::build(d);
    ASSERT_EQ(moved.brushes.size(),count);
    for (const auto& b : moved.brushes) EXPECT_EQ(b.low,QVector3D(-32,-24,0));
    EXPECT_EQ(d.firstValue(1,"origin"),"-8 16 16.125");
    EXPECT_EQ(d.firstValue(2,"origin"),"80 0 24");
    EXPECT_EQ(d.firstValue(3,"origin"),"96 0 0");
    EXPECT_EQ(d.firstValue(4,"origin"),"-96 0 0");
    const auto once = d.document().originalBytes();
    // Start a second drag on a selected point outside the brush.
    drag(pos(80,0),pos(64,-16));
    EXPECT_EQ(BrushScene::build(d).brushes.first().low,QVector3D(-48,-40,0));
    EXPECT_EQ(d.firstValue(1,"origin"),"-24 0 16.125");
    EXPECT_EQ(d.firstValue(2,"origin"),"64 -16 24");
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),once);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
    editor->undo(true);
    EXPECT_EQ(d.document().originalBytes(),once);
}
TEST(BrushSelection, PartialStretchHoldsGripUntilCommitOrCancel) {
    const auto trace = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (trace.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",trace);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64,-16,0},{-32,16,32},"GRID"));
    const auto box = d.document().view(d.document().entities().first().brushes.first().span).toByteArray();
    ASSERT_TRUE(d.appendGeneratedBrushes(d.documentId(),d.revision(),0,(box+'\n').repeated(511),511));
    ASSERT_TRUE(d.addBox({32,-16,0},{64,16,32},"OTHER"));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","partial-stretch-test");
    prefs.setValue("editor/grid/autoConfirm",true);
    prefs.setValue("editor/grid/size","8");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    auto pos = [&](int x,int y) {
        return QPoint(qRound(top->width()*.5+x*scale),qRound(top->height()*.5-y*scale));
    };
    QTest::mousePress(top,Qt::LeftButton,{},pos(-80,32));
    QTest::mouseRelease(top,Qt::LeftButton,{},pos(-16,-32));
    const auto before = d.document().originalBytes();
    const auto from = pos(-32,0)+QPoint(5,0), to = pos(0,0)+QPoint(5,0);
    auto gripVisible = [&](QPoint p) {
        const auto image = top->grab().toImage();
        return image.pixelColor(p*image.devicePixelRatio())==QColor(Qt::white);
    };
    for (bool cancel : {true,false}) {
        ASSERT_TRUE(gripVisible(from));
        QTest::mousePress(top,Qt::LeftButton,{},from);
        QTest::mouseMove(top,to);
        ASSERT_TRUE(gripVisible(to));
        const int builds = top->property("gridBackdropBuilds").toInt();
        ASSERT_GT(builds,0);
        EXPECT_TRUE(gripVisible(to));
        EXPECT_EQ(top->property("gridBackdropBuilds").toInt(),builds);
        QTest::mouseRelease(top,Qt::LeftButton,{},to);
        ASSERT_TRUE(w.findChild<QFutureWatcherBase*>("pendingSelectionEdit"));
        EXPECT_TRUE(gripVisible(to));
        EXPECT_FALSE(gripVisible(from));
        EXPECT_EQ(d.document().originalBytes(),before);
        if (cancel) QTest::keyClick(top,Qt::Key_Escape);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !w.findChild<QFutureWatcherBase*>("pendingSelectionEdit"); },10000));
        if (cancel) EXPECT_EQ(d.document().originalBytes(),before);
    }
    EXPECT_TRUE(gripVisible(to));
    const auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(),513);
    EXPECT_EQ(scene.brushes[511].high.x(),0);
    EXPECT_EQ(scene.brushes.last().low.x(),32);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}

TEST(BrushSelection, PartialWorldAcceptsConsecutiveDragsAndUndoesEachRelease) {
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-64,-16,0},{-32,16,32},"GRID"));
    ASSERT_TRUE(draft.addBox({56,-8,0},{64,8,16},"OTHER"));
    const auto& doc = draft.document();
    auto box = [&](int i) { return doc.view(doc.entities().first().brushes[i].span).toByteArray()+'\n'; };
    ASSERT_TRUE(draft.appendGeneratedBrushes(draft.documentId(),draft.revision(),0,
                box(0).repeated(127)+box(1).repeated(32639),32766));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","partial-chain-test");
    prefs.setValue("editor/grid/autoConfirm",true);
    prefs.setValue("editor/grid/size","8");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    auto pos = [&](int x,int y) {
        return QPoint(qRound(top->width()*.5+x*scale),qRound(top->height()*.5-y*scale));
    };
    QTest::mousePress(top,Qt::LeftButton,{},pos(-80,32));
    QTest::mouseRelease(top,Qt::LeftButton,{},pos(-16,-32));
    const auto original = draft.document().originalBytes();
    const auto revision = draft.revision();
    auto drag = [&](int x, bool stretch) {
        const QPoint grip(stretch ? 5 : 0,0);
        const auto from = pos(x,0)+grip, to = pos(x+16,0)+grip;
        QTest::mousePress(top,Qt::LeftButton,{},from);
        EXPECT_EQ(top->cursor().shape(),stretch ? Qt::SizeHorCursor : Qt::SizeAllCursor);
        QMouseEvent move(QEvent::MouseMove,to,top->mapToGlobal(to),Qt::NoButton,Qt::LeftButton,{});
        QApplication::sendEvent(top,&move);
        QTest::mouseRelease(top,Qt::LeftButton,{},to);
        EXPECT_TRUE(editor->hasPendingEdit());
        EXPECT_EQ(draft.revision(),revision);
    };
    drag(-32,true);
    drag(-24,false); // Inside only after the first stretch.
    drag(0,true);
    drag(-16,false);
    QTest::keyClick(top,Qt::Key_Z,Qt::ControlModifier);
    ASSERT_TRUE(QTest::qWaitFor([&] { return !editor->hasPendingEdit(); },30000));
    ASSERT_EQ(draft.revision(),revision+3);
    for (auto [left,right] : {std::pair{-48,16},std::pair{-48,0},std::pair{-64,-16}}) {
        const auto& scene = editor->brushScene();
        ASSERT_EQ(scene.brushes.size(),32768);
        for (int i : {0,2,128}) {
            // The second stretch has a non-binary scale of 64/48.
            EXPECT_FLOAT_EQ(scene.brushes[i].low.x(),float(left));
            EXPECT_FLOAT_EQ(scene.brushes[i].high.x(),float(right));
        }
        EXPECT_EQ(scene.brushes[1].low.x(),56);
        EXPECT_EQ(scene.brushes.last().high.x(),64);
        editor->undo(false);
    }
    EXPECT_TRUE(draft.document().originalBytes()==original);
}

TEST(BrushSelection, MixedMarqueeMovesPointsAndBrushAsOneUndoStep) {
    checkMixedMarquee(1);
}
TEST(BrushSelection, MixedMarqueeKeepsPointsOnBackgroundMove) {
    checkMixedMarquee(512);
}
TEST(BrushSelection, MixedScaleKeepsPointOriginsAndSelectionTogether) {
    checkMixedMarquee(1,true);
    checkMixedMarquee(512,true);
}
static void checkDenseMixedDrag(bool models, bool stretch = false) {
    const bool large = qEnvironmentVariableIntValue("GAMS_MIXED_DRAG_LARGE") == 1;
    const int world = large ? 32768 : 4096;
    const int points = large ? 8192 : 2048;
    constexpr int walls = 64;
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    // A clear grab area to the left, and two unselected boxes fixing the frame.
    ASSERT_TRUE(seed.addBox({-688,-176,0},{-592,-80,32},"GRID"));
    ASSERT_TRUE(seed.addBox({-1024,-512,0},{-992,-480,32},"GRID"));
    ASSERT_TRUE(seed.addBox({992,480,0},{1024,512,32},"GRID"));
    ASSERT_TRUE(seed.addBox({0,0,0},{8,8,8},"GRID"));
    QByteArray bytes = header;
    const auto& doc = seed.document();
    auto appendBox = [&](int x, int y, int z) {
        const auto block = translateMapBlock(doc,3,4,{float(x),float(y),float(z)},false,false,{},{});
        if (!block) return false;
        bytes.append(block.value().view(block.value().entities().first().brushes.first().span)).append('\n');
        return true;
    };
    for (int i=0; i<3; ++i) bytes.append(doc.view(doc.entities().first().brushes[i].span)).append('\n');
    for (int i=0; i<world-1; ++i) ASSERT_TRUE(appendBox(i%64*16-512,i/64%32*16-256,i/2048*16));
    bytes += "}\n";
    for (int i=0; i<walls; ++i) {
        bytes += "{\n\"classname\" \"func_wall\"\n";
        ASSERT_TRUE(appendBox(i*16-512,320,0));
        bytes += "}\n";
    }
    // Isolate the second grab point on the right. The last point stays outside.
    for (int i=0; i<=points; ++i) {
        const int x = i==points ? 960 : i==0 ? 640 : i%64*16-512;
        const int y = i==points || !i ? 0 : i/64%32*16-256;
        bytes += QString("{\n\"classname\" \"%1\"\n\"targetname\" \"p%2\"\n\"origin\" \"%3 %4 %5.125\"\n}\n")
                     .arg(i%2 ? "light" : "info_target").arg(i).arg(x).arg(y).arg(320+i/2048*16).toUtf8();
    }
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    if (models) {
        ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/mdl/workshop_fan.mdl"),
                                dir.filePath("fan.mdl")));
        for (int i=2;i<=8;i+=2) {
            const auto name = "\"targetname\" \"p"+QByteArray::number(i)+"\"";
            bytes.replace(name,name+"\n\"model\" \"fan.mdl\"\n\"scale\" \"12\"");
        }
    }
    QFile file(dir.filePath("mixed.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(bytes),bytes.size());
    file.close();
    QString renderer;
    Window w;
    w.resize(1440,900);
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    editor->reportWalkRenderer = [&](const QString& value) { renderer = value; };
    w.show();
    QApplication::processEvents();
    ASSERT_TRUE(studio->openMap(file.fileName()));
    auto& draft = *studio->activeDraft();
    QSettings prefs(dir.filePath("grid.ini"),QSettings::IniFormat);
    prefs.setValue("editor/grid/autoConfirm",true);
    prefs.setValue("editor/grid/size","16");
    if (models) {
        auto* names = editor->findChild<QToolButton*>("showEntityNames");
        ASSERT_TRUE(names);
        names->setChecked(false);
        prefs.setValue("editor/grid/models",true);
        prefs.setValue("editor/grid/crosshair",false);
    }
    editor->restoreConfiguration(prefs);
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    editor->frame();
    top->setFocus();
    QApplication::processEvents();
    qInfo() << "mixed-drag" << world << walls << points << renderer << top->size();
    if (QApplication::platformName()=="windows") ASSERT_TRUE(renderer.contains("Vulkan"));
    const auto scale = .82f*std::min(top->width()/2048.f,top->height()/1024.f);
    auto pos = [&](int x,int y) {
        return QPoint(qRound(top->width()*.5+x*scale),qRound(top->height()*.5-y*scale));
    };
    const auto original = editor->brushScene();
    ASSERT_EQ(original.brushes.size(),world+walls+2);
    ASSERT_EQ(original.points.size(),points+1);
    QTest::mousePress(top,Qt::LeftButton,{},pos(-800,400));
    QTest::mouseRelease(top,Qt::LeftButton,{},pos(800,-400));
    QApplication::processEvents();
    const auto layouts = top->property("gridLabelLayouts").toInt();
    auto check = [&](QVector3D delta) {
        const auto& scene = editor->brushScene();
        ASSERT_EQ(scene.brushes.size(),original.brushes.size());
        ASSERT_EQ(scene.points.size(),original.points.size());
        for (int i=0; i<scene.brushes.size(); ++i) {
            const auto& b = original.brushes[i];
            const bool outside = b.entity==0 && (b.index==1 || b.index==2);
            const auto offset = outside ? QVector3D{} : delta;
            ASSERT_EQ(scene.brushes[i].entity,b.entity);
            ASSERT_EQ(scene.brushes[i].index,b.index);
            ASSERT_EQ(scene.brushes[i].low,b.low+offset) << i;
            ASSERT_EQ(scene.brushes[i].high,b.high+offset) << i;
        }
        for (int i=0; i<scene.points.size(); ++i) {
            const auto& p = original.points[i];
            ASSERT_EQ(scene.points[i].entity,p.entity);
            ASSERT_EQ(scene.points[i].classname,p.classname);
            ASSERT_EQ(draft.firstValue(p.entity,"targetname"),QString("p%1").arg(i));
            ASSERT_EQ(scene.points[i].position,p.position+(i==points ? QVector3D{} : delta)) << i;
        }
    };
    auto drag = [&](const char* label, QPoint from, QPoint to, bool cancel = false) {
        const auto revision = draft.revision();
        QElapsedTimer clock;
        clock.start();
        QTest::mousePress(top,Qt::LeftButton,{},from);
        const auto pressed = clock.nsecsElapsed();
        ASSERT_EQ(top->cursor().shape(),stretch ? Qt::SizeHorCursor : Qt::SizeAllCursor);
        qint64 first = 0;
        QList<qint64> intervals;
        // Cross the system drag threshold on the first sample, then keep moving.
        for (int step=7; step<=14; ++step) {
            const QPoint pixel = from+(to-from)*step/14;
            if (step==7) ASSERT_GE((pixel-from).manhattanLength(),QApplication::startDragDistance());
            QMouseEvent move(QEvent::MouseMove,pixel,top->mapToGlobal(pixel),Qt::NoButton,Qt::LeftButton,{});
            const auto start = clock.nsecsElapsed();
            QApplication::sendEvent(top,&move);
            QApplication::processEvents();
            intervals.append(clock.nsecsElapsed()-start);
            if (step==7) first = clock.nsecsElapsed();
            ASSERT_EQ(draft.revision(),revision);
        }
        const auto preview = clock.nsecsElapsed();
        QTest::mouseRelease(top,Qt::LeftButton,{},to);
        const auto released = clock.nsecsElapsed();
        ASSERT_TRUE(editor->hasPendingEdit());
        if (cancel) QTest::keyClick(top,Qt::Key_Escape);
        ASSERT_TRUE(QTest::qWaitFor([&] { return !editor->hasPendingEdit(); },30000));
        const auto finished = clock.nsecsElapsed();
        qInfo() << "mixed-ns" << label << intervals;
        qInfo() << "mixed-ms" << label << "press" << pressed/1.e6 << "firstMove" << (first-pressed)/1.e6
                << "next7" << (preview-first)/1.e6 << "release" << (released-preview)/1.e6
                << "ready" << (finished-preview)/1.e6;
        ASSERT_EQ(draft.revision(),revision+(cancel ? 0 : 1));
    };
    if (stretch) {
        const auto grip = pos(504,36)+QPoint(5,0);
        const auto end = grip+QPoint(qRound(120*scale),0);
        ASSERT_NO_FATAL_FAILURE(drag("stretch",grip,end));
        const float edge = std::round((504+(end.x()-grip.x())/scale)/16)*16;
        const float factor = (edge+688)/1192;
        const auto& scene = editor->brushScene();
        ASSERT_EQ(scene.brushes.size(),original.brushes.size());
        ASSERT_EQ(scene.points.size(),original.points.size());
        for (int i=0;i<scene.brushes.size();++i) {
            const auto& b = original.brushes[i];
            const bool outside = b.entity==0 && (b.index==1 || b.index==2);
            const auto x = [&](float v) { return outside ? v : (v+688)*factor-688; };
            ASSERT_NEAR(scene.brushes[i].low.x(),x(b.low.x()),.001f);
            ASSERT_NEAR(scene.brushes[i].high.x(),x(b.high.x()),.001f);
            ASSERT_EQ(scene.brushes[i].low.y(),b.low.y());
        }
        for (int i=0;i<scene.points.size();++i) {
            const auto p = original.points[i].position;
            ASSERT_NEAR(scene.points[i].position.x(),i==points ? p.x() : (p.x()+688)*factor-688,.001f);
            ASSERT_EQ(scene.points[i].position.y(),p.y());
            ASSERT_EQ(scene.points[i].position.z(),p.z());
            if (models && i>=2 && i<=8 && i%2==0) {
                EXPECT_EQ(draft.firstValue(scene.points[i].entity,"scale"),"12");
                EXPECT_EQ(draft.firstValue(scene.points[i].entity,"model"),"fan.mdl");
            }
        }
        const auto scaled = draft.document().originalBytes();
        editor->undo(false);
        ASSERT_TRUE(draft.document().originalBytes()==bytes);
        editor->undo(true);
        ASSERT_TRUE(draft.document().originalBytes()==scaled);
        return;
    }
    ASSERT_NO_FATAL_FAILURE(drag("solid",pos(-640,-128),pos(-544,-80)));
    ASSERT_NO_FATAL_FAILURE(check({96,48,0}));
    if (models) {
        QApplication::processEvents();
        EXPECT_GT(top->property("preparedModelImages").toInt(),0);
    }
    const auto once = draft.document().originalBytes();
    ASSERT_NO_FATAL_FAILURE(drag("point",pos(736,48),pos(640,96)));
    ASSERT_NO_FATAL_FAILURE(check({0,96,0}));
    if (!models && qEnvironmentVariableIsSet("GAMS_VIEW_TRACE")) {
        // One label per distinct caption, even when another move follows
        // immediately. Four stacked point layers share 2,048 XY positions.
        ASSERT_GT(layouts,0);
        EXPECT_EQ(top->property("gridLabelLayouts").toInt(),layouts);
        EXPECT_EQ(top->property("mixedPreviewMarkers").toInt(),large ? 2049 : 2048);
    }
    const auto twice = draft.document().originalBytes();
    ASSERT_NO_FATAL_FAILURE(drag("cancel",pos(-640,-32),pos(-544,16),true));
    ASSERT_TRUE(draft.document().originalBytes()==twice);
    ASSERT_NO_FATAL_FAILURE(check({0,96,0}));
    editor->undo(false);
    ASSERT_TRUE(draft.document().originalBytes()==once);
    editor->undo(false);
    ASSERT_TRUE(draft.document().originalBytes()==bytes);
    editor->undo(true);
    ASSERT_TRUE(draft.document().originalBytes()==once);
    editor->undo(true);
    ASSERT_TRUE(draft.document().originalBytes()==twice);
}
TEST(BrushSelection, DenseMixedMarqueeDragsFromSolidAndPoint) {
    checkDenseMixedDrag(false);
}
TEST(BrushSelection, DenseMixedMarqueeStretchesFromRightGrip) {
    checkDenseMixedDrag(false,true);
}
TEST(BrushSelection, MixedScaleKeepsModelFields) {
    checkDenseMixedDrag(true,true);
}
TEST(BrushSelection, MixedMovePreparesModelImagesAndPreservesUndo) {
    const auto saved = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (saved.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",saved);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    checkDenseMixedDrag(true);
}
TEST(BrushSelection, GridNavigationOnlyMovesTheActivePane) {
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","local-grid-test");
    prefs.setValue("editor/grid/scrollbars",true);
    editor->restoreConfiguration(prefs);
    editor->frame();
    QList<QWidget*> panes;
    for (const auto* name : {"topView","frontView","sideView"}) {
        auto* pane = editor->findChild<QWidget*>(name);
        ASSERT_TRUE(pane);
        panes.append(pane);
    }
    auto state = [](QWidget* pane) {
        pane->grab();
        QList<int> values;
        for (auto* bar : pane->findChildren<QScrollBar*>(QString(),Qt::FindDirectChildrenOnly))
            values << bar->value() << bar->pageStep();
        return values;
    };
    for (auto* active : panes) {
        SCOPED_TRACE(active->objectName().toStdString());
        QMap<QWidget*,QList<int>> initial;
        for (auto* pane : panes) {
            initial[pane] = state(pane);
            ASSERT_EQ(initial[pane].size(),4);
        }
        const auto anchor = active->rect().center()+QPoint(76,51);
        QWheelEvent wheel(anchor,active->mapToGlobal(anchor),{},QPoint(0,240),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(active,&wheel);
        const auto zoomed = state(active);
        EXPECT_LT(zoomed[1],initial[active][1]);
        EXPECT_NE(zoomed[0],initial[active][0]);
        for (auto* other : panes)
            if (other != active) EXPECT_EQ(state(other),initial[other]);
        QTest::mousePress(active,Qt::MiddleButton,{},anchor);
        QTest::mouseRelease(active,Qt::MiddleButton,{},anchor-QPoint(46,38));
        EXPECT_NE(state(active),zoomed);
        for (auto* bar : active->findChildren<QScrollBar*>(QString(),Qt::FindDirectChildrenOnly))
            bar->setValue(bar->value()+17);
        for (auto* other : panes)
            if (other != active) EXPECT_EQ(state(other),initial[other]);
    }
    editor->frame();
    for (auto* pane : panes) {
        EXPECT_EQ(state(pane)[0],0);
        EXPECT_EQ(state(pane)[2],0);
    }
}

TEST(BrushSelection, LargeBlockCanBeDrawnAndReopenedBeyondTheOldCoordinateRange) {
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto& draft = *static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* top = editor->findChild<QWidget*>("topView");
    editor->findChild<QComboBox*>("editorTool")->setCurrentIndex(1);
    editor->frame();
    const QPointF anchor(top->width()*.5,top->height()*.5);
    editor->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(110810);
    QWheelEvent wheel(anchor,top->mapToGlobal(anchor),{},QPoint(0,-120*60),
                      Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(top,&wheel);
    const auto before = draft.document().originalBytes();
    const auto half = qRound(.34*std::min(top->width(),top->height()));
    const auto a = anchor.toPoint()-QPoint(half,half);
    const auto b = anchor.toPoint()+QPoint(half,half);
    QTest::mousePress(top,Qt::LeftButton,{},a);
    QTest::mouseMove(top,b);
    QTest::mouseRelease(top,Qt::LeftButton,{},b);
    QTest::keyClick(top,Qt::Key_Return);
    const auto parsed = MapDocument::parse(draft.document().originalBytes());
    ASSERT_TRUE(parsed);
    MapDraft reopened(parsed.value());
    const auto scene = BrushScene::build(reopened);
    ASSERT_EQ(scene.brushes.size(),1);
    EXPECT_LT(scene.brushes.first().low.x(),-65535);
    EXPECT_GT(scene.brushes.first().high.y(),65535);
    EXPECT_EQ(scene.brushes.first().high.z()-scene.brushes.first().low.z(),110810);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

TEST(BrushSelection, GridBoundaryFollowsWorkspaceSizeInAllThreePlanes) {
    Window w;
    w.resize(1320,860);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","grid-boundary-test");
    for (int size : {80, 112, 262144}) {
        prefs.setValue("editor/grid/worldSize",size);
        editor->restoreConfiguration(prefs);
        editor->frame();
        for (const auto* name : {"topView","frontView","sideView"}) {
            SCOPED_TRACE(name);
            auto* pane = editor->findChild<QWidget*>(name);
            auto scale = std::clamp(.82f * std::min(pane->width()/256.f,pane->height()/128.f),.01f,2.f);
            if (size==262144) {
                const QPointF anchor(pane->width()*.5,pane->height()*.5);
                QWheelEvent wheel(anchor,pane->mapToGlobal(anchor),{},QPoint(0,-120*60),
                                  Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
                QApplication::sendEvent(pane,&wheel);
                scale = .9f*std::min(pane->width(),pane->height())/size;
            }
            const auto image = pane->grab().toImage();
            for (QPoint dir : {QPoint(1,0),QPoint(-1,0),QPoint(0,1),QPoint(0,-1)}) {
                const auto at = QPointF(pane->width()*.5,pane->height()*.5) + QPointF(dir)*(size*.5*scale);
                const auto pixel = (at * image.devicePixelRatio()).toPoint();
                bool found = false;
                for (int i=-2; i<=2; ++i)
                    found |= image.pixelColor(pixel + dir*i) == QColor("#e5a45c");
                EXPECT_TRUE(found) << size << " at " << pixel.x() << "," << pixel.y();
            }
        }
    }
}
TEST(BrushSelection, VertexLookupPreservesOrderAcrossCellBoundariesAndTolerances) {
    QList<QVector3D> expected;
    VertexLookup lookup;
    auto pick = [](auto a,auto b) { return (a-b).lengthSquared()<.0001f; };
    auto reshape = [](auto a,auto b) { return (a-b).lengthSquared()<=.008f*.008f; };
    for (int i=-70;i<=70;++i) {
        const QVector3D point(i+.499f, -.501f, .501f);
        for (const auto v : {point,point+QVector3D(.002f,.002f,-.002f),point+QVector3D(.1f,0,0)}) {
            lookup.appendUnique(v,pick);
            if (std::none_of(expected.cbegin(),expected.cend(),[&](auto q){return pick(q,v);}))
                expected.append(v);
        }
        EXPECT_TRUE(lookup.contains(point+QVector3D(.009f,0,0),pick));
        EXPECT_FALSE(lookup.contains(point+QVector3D(.009f,0,0),reshape));
        EXPECT_TRUE(lookup.contains(point+QVector3D(.005f,0,0),reshape));
    }
    EXPECT_EQ(std::move(lookup).takePoints(),expected);
}
TEST(BrushSelection, SelectedCornerAndMidpointStayAboveTheOtherBrushAtBothDepths) {
    Window w;
    w.resize(1600,960);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-48,-32,-64},{48,32,-32},"LOW"));
    ASSERT_TRUE(draft.addBox({-48,-32,32},{48,32,64},"HIGH"));
    studio->refreshDraft();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    ASSERT_TRUE(top && tool);
    tool->setCurrentIndex(0);
    QApplication::processEvents();
    editor->frame();
    QTest::mousePress(top,Qt::LeftButton,{},QPoint(4,4));
    QTest::mouseRelease(top,Qt::LeftButton,{},top->rect().bottomRight()-QPoint(4,4));
    tool->setCurrentIndex(4);
    QApplication::processEvents();
    editor->frame();
    const auto scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    const QPoint corner(qRound(top->width()*.5+48*scale),qRound(top->height()*.5+32*scale));
    const QPoint midpoint(qRound(top->width()*.5),corner.y());
    const auto color = [&](QPoint pt) {
        const auto image = top->grab().toImage();
        return image.pixel(pt*image.devicePixelRatio());
    };
    const auto original = draft.document().originalBytes();
    const auto red = qRgb(246,84,82);
    for (const auto pt : {corner,midpoint}) {
        const auto unselected = color(pt);
        ASSERT_NE(unselected,red);
        for (auto modifier : {Qt::AltModifier,Qt::NoModifier,Qt::ShiftModifier}) {
            SCOPED_TRACE(int(modifier));
            QTest::mousePress(top,Qt::LeftButton,modifier,pt);
            EXPECT_EQ(color(pt),red);
            QTest::mouseRelease(top,Qt::LeftButton,modifier,pt);
            EXPECT_EQ(color(pt),red);
            QTest::mouseClick(top,Qt::LeftButton,modifier|Qt::ControlModifier,pt);
            EXPECT_EQ(color(pt),unselected);
        }
    }
    QTest::mouseClick(top,Qt::LeftButton,Qt::AltModifier,corner);
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_NE(color(corner),red);
    EXPECT_EQ(draft.document().originalBytes(),original);
}
// Opt-in full-map stress run. See docs/qa/vertex-stress-1220.md for the
// synthetic 66-column grid. A fresh process is used for each input view.
TEST(BrushSelection, FullMapVertexDragFromGridAndPerspective) {
    const auto grid = qEnvironmentVariable("GAMS_VERTEX_STRESS");
    if (grid.isEmpty()) GTEST_SKIP() << "Requires the synthetic vertex stress grid";
    const bool perspective = qEnvironmentVariable("GAMS_VERTEX_VIEW")=="3D";
    const int side = qEnvironmentVariableIntValue("GAMS_VERTEX_SIDE");
    ASSERT_TRUE(side==0 || side==8 || side==16 || side==32 || side==67);
    QString renderer;
    Window w;
    w.resize(1600,960);
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    editor->reportWalkRenderer = [&](const QString& name) { renderer = name; };
    w.show();
    QApplication::processEvents();
    ASSERT_TRUE(studio->openMap(grid));
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    auto* step = editor->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(top && camera && tool && step);
    auto& draft = *studio->activeDraft();
    const auto bytes = draft.document().originalBytes();
    const auto revision = draft.revision();
    const auto before = editor->brushScene().brushes;
    ASSERT_EQ(before.size(),4363);
    const auto origin = before.first().low;
    ASSERT_EQ(origin,QVector3D(-3328,-2816,0));
    const int expected = side==67 ? int(before.size()) : side ? side*side : 1;
    tool->setCurrentIndex(0);
    step->setCurrentText("64");
    editor->frame();
    QTest::qWait(100);
    QTest::mousePress(top,Qt::LeftButton,{},QPoint(4,4));
    QTest::mouseRelease(top,Qt::LeftButton,{},top->rect().bottomRight()-QPoint(4,4));
    QTest::qWait(100);
    const auto labels = editor->findChildren<QLabel*>();
    ASSERT_TRUE(std::any_of(labels.cbegin(),labels.cend(),[](const auto* label) {
        return label->text().contains("4363");
    }));
    tool->setCurrentIndex(4);
    QApplication::processEvents();
    editor->frame();
    constexpr float distance = 1792;
    editor->setPerspectivePose(origin+QVector3D(0,-distance,distance),90,-45,90);
    QTest::qWait(250);
    ASSERT_TRUE(renderer.contains("Vulkan"));
    ASSERT_EQ(step->currentText(),"64");
    const auto scale = .82*std::min(top->width()/2096.,top->height()/2128.);
    const QPointF first((top->width()-2096*scale)*.5,(top->height()+2128*scale)*.5);
    if (side) {
        const QPoint from(4,top->height()-4);
        const auto to = side==67 ? QPoint(top->width()-4,4)
                                 : (first+QPointF(1,-1)*((side*32-8)*scale)).toPoint();
        QTest::mousePress(top,Qt::LeftButton,{},from);
        QElapsedTimer marquee;
        marquee.start();
        QTest::mouseRelease(top,Qt::LeftButton,{},to);
        QApplication::processEvents();
        qInfo() << "marquee-us" << marquee.nsecsElapsed()/1000;
    }
    auto* pane = perspective ? camera : top;
    const QPointF start = perspective ? QPointF(pane->width()*.5,pane->height()*.5) : first;
    const auto pixels = perspective ? pane->width()*.5/(distance*std::sqrt(2.)) : scale;
    const auto modifiers = perspective ? Qt::NoModifier : Qt::AltModifier;
    auto send = [&](QEvent::Type type,QPointF point) {
        QMouseEvent mouse(type,point,pane->mapToGlobal(point),
                          type==QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type==QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,modifiers);
        QApplication::sendEvent(pane,&mouse);
    };
    struct PaintClock final : QObject {
        QElapsedTimer clock;
        QList<qint64> paints;
        bool eventFilter(QObject*,QEvent* event) override {
            if (event->type()==QEvent::Paint) paints.append(clock.nsecsElapsed()/1000);
            return false;
        }
    } timer;
    qInfo() << "stress" << renderer << "top" << top->size() << "camera" << camera->size()
            << "vertices" << (side ? expected*8 : 1) << "start" << start << "pixels" << pixels;
    if (!side && qEnvironmentVariableIsSet("GAMS_VERTEX_REPICK")) {
        // Dense overlapping markers. Leaving a corner must expose the same
        // neighbours as before the first pick, even after a cancelled drag.
        const auto clean = pane->grab().toImage();
        const auto other = start+QPointF(512*pixels,0);
        const auto region = QRect((start*clean.devicePixelRatio()).toPoint(),QSize(1,1))
                                .adjusted(-10,-10,10,10);
        for (int i=0;i<3;++i) {
            send(QEvent::MouseButtonPress,start);
            send(QEvent::MouseButtonRelease,start);
            EXPECT_EQ(pane->grab().toImage().pixel(region.center()),qRgb(246,84,82));
            send(QEvent::MouseButtonPress,other);
            EXPECT_EQ(pane->grab().toImage().copy(region),clean.copy(region));
            send(QEvent::MouseMove,other-QPointF(64*pixels,0));
            QApplication::processEvents();
            QTest::keyClick(pane,Qt::Key_Escape);
            send(QEvent::MouseButtonRelease,other);
            EXPECT_EQ(pane->grab().toImage().copy(region),clean.copy(region));
            ASSERT_EQ(draft.revision(),revision);
        }
    }
    timer.clock.start();
    send(QEvent::MouseButtonPress,start);
    const auto press = timer.clock.nsecsElapsed()/1000;
    QApplication::processEvents();
    qInfo() << "press-us" << press << timer.clock.nsecsElapsed()/1000;
    struct Sample { qint64 event, total; };
    QList<Sample> samples;
    QPointF stop;
    pane->installEventFilter(&timer);
    timer.clock.restart();
    for (int units : {64,128,192,256,192,128,64,128,192,256,192,128}) {
        stop = start-QPointF(units*pixels,0);
        ASSERT_TRUE(QRectF(pane->rect()).contains(stop));
        const auto begin = timer.clock.nsecsElapsed()/1000;
        send(QEvent::MouseMove,stop);
        const auto handled = timer.clock.nsecsElapsed()/1000;
        QApplication::processEvents();
        samples.append({handled-begin,timer.clock.nsecsElapsed()/1000-begin});
        ASSERT_EQ(draft.revision(),revision);
    }
    pane->removeEventFilter(&timer);
    for (const auto& s : std::as_const(samples)) qInfo() << "move-us" << s.event << s.total;
    for (int i=1;i<timer.paints.size();++i) qInfo() << "paint-gap-us" << timer.paints[i]-timer.paints[i-1];
    EXPECT_GE(timer.paints.size(),samples.size());
    const auto pixel = (stop*pane->devicePixelRatioF()).toPoint();
    // An extra run with no capture measures a drop immediately after
    // painting. The regular comparison still checks the preview centre.
    if (!qEnvironmentVariableIsSet("GAMS_VERTEX_NO_GRAB")) {
        const auto preview = pane->grab().toImage();
        const auto center = preview.pixel(pixel);
        const int radius = qFloor(3*preview.devicePixelRatio());
        const auto area = QRect(pixel,pixel).adjusted(-radius,-radius,radius,radius).intersected(preview.rect());
        int red = 0;
        for (int y=area.top();y<=area.bottom();++y)
            for (int x=area.left();x<=area.right();++x)
                if (preview.pixel(x,y)==qRgb(246,84,82)) ++red;
        qInfo() << "marker" << center << "red-pixels" << red;
        EXPECT_EQ(center,qRgb(246,84,82));
        EXPECT_GT(red,0);
        const auto imagePath = qEnvironmentVariable("GAMS_VERTEX_STRESS_IMAGE");
        if (!imagePath.isEmpty()) EXPECT_TRUE(preview.save(imagePath));
    }
    const int hold = qBound(0,qEnvironmentVariableIntValue("GAMS_VERTEX_HOLD_MS"),1000);
    if (hold) QTest::qWait(hold);
    ASSERT_EQ(draft.revision(),revision);
    timer.clock.restart();
    send(QEvent::MouseButtonRelease,stop);
    const auto release = timer.clock.nsecsElapsed()/1000;
    QApplication::processEvents();
    qInfo() << "release-us" << release << timer.clock.nsecsElapsed()/1000;
    ASSERT_EQ(draft.revision(),revision+1);
    timer.clock.restart();
    const auto firstPaint = pane->grab().toImage();
    qInfo() << "repaint-us" << timer.clock.nsecsElapsed()/1000;
    EXPECT_EQ(firstPaint.pixel(pixel),qRgb(246,84,82));
    const auto dropImage = qEnvironmentVariable("GAMS_VERTEX_DROP_IMAGE");
    if (!dropImage.isEmpty()) EXPECT_TRUE(firstPaint.save(dropImage));
    const auto& after = editor->brushScene().brushes;
    ASSERT_EQ(after.size(),before.size());
    int changed = 0;
    for (int i=0;i<after.size();++i) {
        const bool moving = side ? i%66<side && i/66<side : i==0;
        const auto delta = moving ? QVector3D(-128,0,0) : QVector3D{};
        ASSERT_EQ(after[i].low,before[i].low+delta) << i;
        ASSERT_EQ(after[i].high,before[i].high+(side ? delta : QVector3D{})) << i;
        if (after[i].low!=before[i].low) ++changed;
    }
    EXPECT_EQ(changed,expected);
    qInfo() << "changed" << changed << draft.document().sha256();
    if (side==67) {
        // Start a second whole-map drag from the new revision, outside
        // the timed run. Cancelling must discard only this preview.
        const auto committed = draft.document().originalBytes();
        timer.clock.restart();
        send(QEvent::MouseButtonPress,stop);
        send(QEvent::MouseMove,start);
        QApplication::processEvents();
        qInfo() << "restart-us" << timer.clock.nsecsElapsed()/1000;
        const auto again = pane->grab().toImage();
        EXPECT_EQ(again.pixel((start*again.devicePixelRatio()).toPoint()),qRgb(246,84,82));
        if (hold) QTest::qWait(hold);
        EXPECT_EQ(draft.revision(),revision+1);
        QTest::keyClick(pane,Qt::Key_Escape);
        send(QEvent::MouseButtonRelease,start);
        EXPECT_EQ(draft.revision(),revision+1);
        EXPECT_EQ(draft.document().originalBytes(),committed);
        if (qEnvironmentVariableIsSet("GAMS_VERTEX_RELEASE_JUMP")) {
            // Re-select all corners. The final pointer position arrives
            // only in the release event, after painting another offset.
            const QPoint from(4,top->height()-4);
            QTest::mousePress(top,Qt::LeftButton,{},from);
            QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(top->width()-4,4));
            QApplication::processEvents();
            send(QEvent::MouseButtonPress,stop);
            send(QEvent::MouseMove,start);
            QApplication::processEvents();
            if (hold) QTest::qWait(hold);
            ASSERT_EQ(draft.revision(),revision+1);
            const auto end = start-QPointF(64*pixels,0);
            timer.clock.restart();
            send(QEvent::MouseButtonRelease,end);
            QApplication::processEvents();
            qInfo() << "jump-us" << timer.clock.nsecsElapsed()/1000;
            ASSERT_EQ(draft.revision(),revision+2);
            const auto released = pane->grab().toImage();
            EXPECT_EQ(released.pixel((end*released.devicePixelRatio()).toPoint()),qRgb(246,84,82));
            const auto& moved = editor->brushScene().brushes;
            ASSERT_EQ(moved.size(),before.size());
            for (qsizetype i=0;i<moved.size();++i) {
                ASSERT_EQ(moved[i].low,before[i].low-QVector3D(64,0,0)) << i;
                ASSERT_EQ(moved[i].high,before[i].high-QVector3D(64,0,0)) << i;
            }
            editor->undo(false);
            EXPECT_EQ(draft.document().originalBytes(),committed);
        }
    }
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(),bytes);
}

TEST(BrushSelection, VertexViewsKeepSharedGeometryWhileZoomingAndPicking) {
    const auto grid = qEnvironmentVariable("GAMS_VERTEX_GRID");
    QString renderer;
    Window w;
    w.resize(1600,960);
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    editor->reportWalkRenderer = [&](const QString& value) { renderer = value; };
    w.show();
    QApplication::processEvents();
    if (grid.isEmpty()) {
        ASSERT_TRUE(studio->activeDraft()->addBox({-96,-32,0},{-32,32,64},"GRID"));
        ASSERT_TRUE(studio->activeDraft()->addBox({32,-32,0},{96,32,64},"GRID"));
        studio->refreshDraft();
    } else {
        ASSERT_TRUE(studio->openMap(grid));
    }
    auto* top = editor->findChild<QWidget*>("topView");
    auto* tool = editor->findChild<QComboBox*>("editorTool");
    ASSERT_TRUE(top && tool);
    tool->setCurrentIndex(0);
    editor->frame();
    top->setFocus();
    QTest::qWait(80);
    const auto revision = studio->activeDraft()->revision();
    const auto count = editor->brushScene().brushes.size();
    const bool wallOwner = !grid.isEmpty() && qEnvironmentVariableIsSet("GAMS_VERTEX_OWNER");
    const auto& owners = studio->activeDraft()->document().entities();
    if (wallOwner) {
        ASSERT_EQ(owners.size(),2);
        ASSERT_EQ(count,owners.last().brushes.size());
    } else ASSERT_EQ(count,owners.first().brushes.size());
    const bool focusSingle = !grid.isEmpty() && qEnvironmentVariableIsSet("GAMS_FOCUS_SINGLE") &&
                             qEnvironmentVariableIsSet("GAMS_VERTEX_DRAG");
    if (!focusSingle) {
        QTest::mousePress(top,Qt::LeftButton,{},QPoint(4,4));
        QTest::mouseRelease(top,Qt::LeftButton,{},top->rect().bottomRight()-QPoint(4,4));
        QTest::qWait(80);
    }
    if (!grid.isEmpty() && !focusSingle) {
        const auto labels = editor->findChildren<QLabel*>();
        ASSERT_TRUE(std::any_of(labels.cbegin(),labels.cend(),[&](const auto* label) {
            return label->text().contains(QString::number(count));
        }));
    }
    const auto shared = editor->brushScene().brushes;
    QElapsedTimer clock;
    clock.start();
    tool->setCurrentIndex(4);
    const auto switchUs = clock.nsecsElapsed()/1000;
    QApplication::processEvents();
    qInfo() << "vertex-entry-us" << clock.nsecsElapsed()/1000 << "switch" << switchUs
            << "brushes" << count << renderer << top->size();
    if (QApplication::platformName()=="windows") ASSERT_TRUE(renderer.contains("Vulkan"));
    auto digest = [](const QImage& image) {
        return QCryptographicHash::hash(QByteArrayView(reinterpret_cast<const char*>(image.constBits()),
                                                      image.sizeInBytes()),QCryptographicHash::Sha256).toHex();
    };
    // At high DPI the wrapped tool help can resize the grid. Fit the same
    // geometry to its final dimensions before comparing two stationary frames.
    QApplication::processEvents();
    editor->frame();
    QTest::qWait(250);
    const auto first = top->grab().toImage();
    auto marker = [](const QImage& image, QRgb color) {
        for (int y=0;y<image.height();++y)
            for (int x=0;x<image.width();++x)
                if (image.pixel(x,y)==color) return QPoint(x,y)/image.devicePixelRatio();
        return QPoint();
    };
    auto hit = marker(first,qRgb(255,219,73));
    // At overview scale the white corners can cover every yellow midpoint.
    if (!grid.isEmpty()) {
        const auto low = shared.first().low;
        QVector3D high = low;
        for (const auto& brush : shared)
            for (int axis=0;axis<3;++axis) high[axis]=std::max(high[axis],brush.high[axis]);
        const auto span = high-low;
        const auto scale = .82f*std::min(top->width()/span.x(),top->height()/span.y());
        hit = QPoint(qRound((top->width()-span.x()*scale)*.5), qRound((top->height()+span.y()*scale)*.5));
    }
    ASSERT_FALSE(hit.isNull());
    EXPECT_TRUE(shared.isSharedWith(editor->brushScene().brushes));
    if (!grid.isEmpty() && qEnvironmentVariableIsSet("GAMS_VERTEX_DRAG")) {
        // The 66-column fixture has a vertical edge near the middle. Shift
        // grabs both endpoints. Time real widget events including all panes.
        ASSERT_EQ(count,4363);
        constexpr int index = 33*66+33;
        const auto low = shared.first().low;
        QVector3D high = low;
        for (const auto& brush : shared)
            for (int axis=0;axis<3;++axis) high[axis]=std::max(high[axis],brush.high[axis]);
        const auto span = high-low;
        const auto scale = .82f*std::min(top->width()/span.x(),top->height()/span.y())*std::pow(1.25f,10.f);
        const QPointF middle(top->width()*.5,top->height()*.5);
        QWheelEvent zoom(middle,top->mapToGlobal(middle),{},QPoint(0,1200),
                         Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(top,&zoom);
        auto* step = editor->findChild<QComboBox*>("editorGrid");
        ASSERT_TRUE(step);
        step->setCurrentText("8");
        editor->setPerspectivePose({-3600,-3100,490},37,-18,85);
        QTest::qWait(250);
        const auto bytes = studio->activeDraft()->document().originalBytes();
        const auto corner = shared.at(index).low;
        const auto diff = corner-(low+high)*.5f;
        const auto start = (middle+QPointF(diff.x(),-diff.y())*scale).toPoint();
#ifdef GAMS_QA_TRACE
        auto* traceCamera = editor->findChild<QWidget*>("cameraView");
        ASSERT_TRUE(traceCamera);
        QaTrace dragTrace(traceCamera);
        if (qEnvironmentVariableIsSet("GAMS_MEASURE_DETAILED_TRACE")) {
            ASSERT_TRUE(dragTrace.start(QaTrace::directory()));
            qInfo().noquote() << "drag_path" << dragTrace.filePath();
        }
#endif
#ifdef GAMS_QA_TRACE
        if (qEnvironmentVariableIsSet("GAMS_FOCUS_SINGLE")) {
            ASSERT_TRUE(qEnvironmentVariableIsSet("GAMS_MEASURE_DETAILED_TRACE"));
            tool->setCurrentIndex(0);
            QTest::keyClick(top,Qt::Key_Escape);
            QTest::mouseClick(top,Qt::LeftButton,{},start+QPoint(1,-1));
            tool->setCurrentIndex(4);
            QTest::qWait(200);
            auto* picker = traceCamera->findChild<QComboBox*>("viewportModePicker");
            ASSERT_TRUE(picker);
            for (int i=0;i<12;++i) {
                clock.restart();
                editor->setPerspectivePose({-3600,-3100,490},float(37+i),-18,85);
                for (auto id : {"topView","frontView","sideView"}) editor->findChild<QWidget*>(id)->repaint();
                qInfo() << "single-grid-us" << clock.nsecsElapsed()/1000 << digest(top->grab().toImage());
            }
            for (int mode : {9,10,9,10}) {
                clock.restart();
                picker->activated(picker->findData(mode));
                traceCamera->repaint();
                qInfo() << "light-switch-us" << mode << clock.nsecsElapsed()/1000;
                QTest::qWait(450);
                traceCamera->repaint();
            }
            dragTrace.stop();
            QFile recorded(dragTrace.filePath());
            ASSERT_TRUE(recorded.open(QIODevice::ReadOnly));
            const auto data = recorded.readAll();
            EXPECT_TRUE(data.contains("\"selected\":1,"));
            EXPECT_TRUE(data.contains("light_setup_ms"));
            EXPECT_TRUE(data.contains("grid_reason"));
            EXPECT_TRUE(data.contains("light_state\":\"ready"));
            return;
        }
#endif
        QTest::mousePress(top,Qt::LeftButton,Qt::ShiftModifier,start);
        QApplication::processEvents();
        QPoint stop;
        for (int i=1;i<=12;++i) {
            stop = start-QPoint(qRound(8*i*scale),0);
            QMouseEvent move(QEvent::MouseMove,stop,top->mapToGlobal(stop),Qt::NoButton,
                             Qt::LeftButton,Qt::ShiftModifier);
            clock.restart();
            QApplication::sendEvent(top,&move);
            const auto eventUs = clock.nsecsElapsed()/1000;
            QApplication::processEvents();
            qInfo() << "drag-us" << clock.nsecsElapsed()/1000 << "event" << eventUs << i;
            EXPECT_EQ(studio->activeDraft()->revision(),revision);
            if (i==6 || i==12) {
                const auto preview = top->grab().toImage();
                EXPECT_EQ(preview.pixel(stop*preview.devicePixelRatio()),qRgb(246,84,82));
                qInfo() << "drag-image" << i << digest(preview);
            }
        }
        clock.restart();
        QTest::mouseRelease(top,Qt::LeftButton,Qt::ShiftModifier,stop);
        const auto releaseUs = clock.nsecsElapsed()/1000;
        QApplication::processEvents();
        qInfo() << "commit-us" << clock.nsecsElapsed()/1000 << "event" << releaseUs;
        ASSERT_EQ(studio->activeDraft()->revision(),revision+1);
        ASSERT_EQ(editor->brushScene().brushes.size(),count);
        EXPECT_EQ(editor->brushScene().brushes.at(index).low,corner-QVector3D(96,0,0));
        qInfo() << "drag-result" << studio->activeDraft()->document().sha256() << digest(top->grab().toImage());
        for (const auto& item : editor->brushScene().brushes)
            ASSERT_EQ(item.sourceDigest,studio->activeDraft()->document().sha256());
#ifdef GAMS_QA_TRACE
        if (qEnvironmentVariableIsSet("GAMS_MEASURE_DETAILED_TRACE")) {
            dragTrace.stop();
            QFile recorded(dragTrace.filePath());
            ASSERT_TRUE(recorded.open(QIODevice::ReadOnly));
            const auto data = recorded.readAll();
            EXPECT_TRUE(data.contains("vertex_hit") && data.contains("vertex_reshape"));
            EXPECT_TRUE(data.contains("rewrite_brush_spans") && data.contains("publish_undo_history"));
            EXPECT_TRUE(data.contains(wallOwner ? "local_entities" : "local_world") && data.contains("install_vertex_scene"));
            EXPECT_TRUE(data.contains("changed_brushes") && data.contains("face_count_changes"));
        }
#endif
        // At -96 another column coincides with the dropped edge. Move it
        // again and cancel. Neither the new spot nor its red marker survives.
        const auto committed = studio->activeDraft()->document().originalBytes();
        const auto next = stop+QPoint(0,qRound(24*scale));
        QTest::mousePress(top,Qt::LeftButton,Qt::ShiftModifier,stop);
        QMouseEvent move(QEvent::MouseMove,next,top->mapToGlobal(next),Qt::NoButton,
                         Qt::LeftButton,Qt::ShiftModifier);
        QApplication::sendEvent(top,&move);
        const auto again = top->grab().toImage();
        EXPECT_EQ(again.pixel(next*again.devicePixelRatio()),qRgb(246,84,82));
        EXPECT_NE(again.pixel(stop*again.devicePixelRatio()),qRgb(246,84,82));
        QTest::keyClick(top,Qt::Key_Escape);
        QTest::mouseRelease(top,Qt::LeftButton,Qt::ShiftModifier,next);
        EXPECT_TRUE(marker(top->grab().toImage(),qRgb(246,84,82)).isNull());
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),committed);
        EXPECT_EQ(studio->activeDraft()->revision(),revision+1);
        editor->undo(false);
        EXPECT_EQ(studio->activeDraft()->document().originalBytes(),bytes);
        return;
    }
    const auto center = top->rect().center();
    const int steps = grid.isEmpty() ? 1 : 12;
    for (int i=0;i<2*steps;++i) {
        QWheelEvent wheel(center,top->mapToGlobal(center),{},QPoint(0,i<steps ? 120 : -120),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        clock.restart();
        QApplication::sendEvent(top,&wheel);
        const auto image = top->grab().toImage();
        const auto us = clock.nsecsElapsed()/1000;
        qInfo() << "vertex-zoom-us" << us << i << digest(image);
    }
    editor->frame();
    QTest::qWait(250); // Let the 150 ms navigation detail timer restore the stationary grid.
    const auto restored = top->grab().toImage();
    EXPECT_EQ(first,restored);
    if (!grid.isEmpty()) {
        auto* camera = editor->findChild<QWidget*>("cameraView");
        ASSERT_TRUE(camera);
        for (int i=0;i<12;++i) {
            clock.restart();
            editor->setPerspectivePose({-3600,-3100,490},31+i,-18,85);
            const auto image = camera->grab().toImage();
            const auto us = clock.nsecsElapsed()/1000;
            qInfo() << "vertex-camera-us" << us << i << digest(image);
        }
    }
    const auto beforePick = editor->brushScene().brushes;
    // Even at overview scale the picked corner must be visible at the click.
    for (int i=0;i<(grid.isEmpty() ? 1 : 20);++i) {
        clock.restart();
        QTest::mouseClick(top,Qt::LeftButton,{},hit);
        qInfo() << "vertex-pick-us" << clock.nsecsElapsed()/1000;
    }
    EXPECT_TRUE(beforePick.isSharedWith(editor->brushScene().brushes));
    clock.restart();
    const auto picked = top->grab().toImage();
    qInfo() << "vertex-picked-paint-us" << clock.nsecsElapsed()/1000;
    if (!grid.isEmpty()) EXPECT_EQ(picked.pixel(hit*picked.devicePixelRatio()),qRgb(246,84,82));
    if (auto out=qEnvironmentVariable("GAMS_VERTEX_IMAGES"); !out.isEmpty()) {
        qInfo() << "vertex-hit" << hit << top->size();
        ASSERT_TRUE(first.save(out+"-first.png"));
        ASSERT_TRUE(restored.save(out+"-restored.png"));
        ASSERT_TRUE(picked.save(out+"-picked.png"));
    }
    EXPECT_FALSE(marker(picked,qRgb(246,84,82)).isNull());
    qInfo() << "vertex-images" << digest(first) << digest(picked);
    if (!grid.isEmpty() && top->height()<250) {
        QWheelEvent wheel(hit,top->mapToGlobal(hit),{},QPoint(0,120*9),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(top,&wheel);
        EXPECT_FALSE(marker(top->grab().toImage(),qRgb(246,84,82)).isNull());
        editor->frame();
    }
    // In the two-box fixture the first yellow edge and the top-left
    // quadrant select the same projected points. Include the second box.
    const auto end = grid.isEmpty() ? top->rect().bottomRight()-QPoint(4,4) : center;
    QTest::mousePress(top,Qt::LeftButton,{},QPoint(4,4));
    clock.restart();
    QTest::mouseRelease(top,Qt::LeftButton,{},end);
    const auto releaseUs = clock.nsecsElapsed()/1000;
    const auto region = top->grab().toImage();
    const auto regionUs = clock.nsecsElapsed()/1000;
    EXPECT_FALSE(marker(region,qRgb(246,84,82)).isNull());
    EXPECT_NE(region,picked);
    qInfo() << "vertex-region-us" << regionUs << releaseUs << digest(region);
    EXPECT_EQ(studio->activeDraft()->revision(),revision);
}
TEST(BrushSelection, AppliedViewOptionsControlGridDragMarqueeAndVertexNudge) {
    Window w;
    w.resize(1240, 800);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({3,5,0},{67,69,64},"GRID"));
    studio->refreshDraft();
    QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"GAMS","selection-preferences-test");
    prefs.setValue("editor/grid/nudge",true);
    prefs.setValue("editor/grid/autoConfirm",false);
    prefs.setValue("editor/render/dragSelection",false);
    prefs.setValue("editor/render/moveAxes",false); // Compare only the drag wire against the unselected view.
    prefs.setValue("editor/grid/size","16");
    editor->restoreConfiguration(prefs);
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    auto scale = std::clamp(.82f * std::min(top->width()/256.f, top->height()/128.f), .01f, 2.f);
    auto xy = [&](int x, int y) {
        return QPoint(qRound(top->width()*.5 + (x-35)*scale),qRound(top->height()*.5 - (y-37)*scale));
    };
    // In a small high-DPI pane one grid step may be shorter than Qt's
    // drag threshold. Keep the same world coordinates and zoom in first.
    if ((xy(51,37)-xy(35,37)).manhattanLength()<QApplication::startDragDistance()) {
        const QPointF center(top->width()*.5,top->height()*.5);
        QWheelEvent wheel(center,top->mapToGlobal(center),{},QPoint(0,240),
                          Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
        QApplication::sendEvent(top,&wheel);
        scale *= 1.25f*1.25f;
    }
    ASSERT_GE((xy(51,37)-xy(35,37)).manhattanLength(),QApplication::startDragDistance());
    const auto unselected = camera->grab().toImage();
    QTest::mouseClick(top,Qt::LeftButton,{},xy(35,37));
    ASSERT_NE(camera->grab().toImage(),unselected);
    QTest::mousePress(top,Qt::LeftButton,{},xy(-24,92));
    QTest::mouseRelease(top,Qt::LeftButton,{},xy(85,-18));
    QTest::keyClick(top,Qt::Key_Escape);
    EXPECT_EQ(editor->selectedEntity(),0);
    QTest::mousePress(top,Qt::LeftButton,{},xy(35,37));
    QTest::mouseMove(top,xy(51,37));
    const auto dragging = camera->grab().toImage();
    ASSERT_EQ(dragging.size(),unselected.size());
    int wirePixels = 0;
    for (int y = 0; y < dragging.height(); ++y)
        for (int x = 0; x < dragging.width(); ++x)
            if (dragging.pixel(x,y) != unselected.pixel(x,y)) {
                ASSERT_EQ(dragging.pixel(x,y),qRgb(255,211,107));
                ++wirePixels;
            }
    EXPECT_GT(wirePixels,20);
    QTest::mouseRelease(top,Qt::LeftButton,{},xy(51,37));
    auto solid = BrushScene::build(d).brushes.first();
    EXPECT_EQ(solid.low,QVector3D(16,0,0));
    EXPECT_EQ(solid.high,QVector3D(80,64,64));
    QTest::keyClick(top,Qt::Key_V,Qt::ShiftModifier);
    QTest::mouseClick(top,Qt::LeftButton,Qt::ShiftModifier,xy(80,64));
    const auto before = d.revision();
    QTest::keyClick(top,Qt::Key_Right);
    QTest::keyClick(top,Qt::Key_Right);
    EXPECT_EQ(d.revision(),before+2);
    solid = BrushScene::build(d).brushes.first();
    EXPECT_EQ(solid.low,QVector3D(16,0,0));
    EXPECT_EQ(solid.high,QVector3D(112,64,64));
}
TEST(BrushSelection, MarqueeClipsSlopedOutlineWithoutSelectingItsEmptyBoundingCorner) {
    Window w;
    w.resize(1240, 800);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Cylinder, {-64,-64,0}, {64,64,32}, 2, 8, "ROCK"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(.82f * std::min(top->width()/256.f, top->height()/128.f), .01f, 2.f);
    auto at = [&](int x, int y) {
        return QPoint(qRound(top->width()*.5 + x*scale), qRound(top->height()*.5 - y*scale));
    };
    auto sweep = [&](int end) {
        QTest::mousePress(top, Qt::LeftButton, {}, at(74,74));
        QTest::mouseMove(top, at(end,end));
        QTest::mouseRelease(top, Qt::LeftButton, {}, at(end,end));
    };
    sweep(59);
    EXPECT_EQ(editor->selectedEntity(), -1);
    sweep(38);
    EXPECT_EQ(editor->selectedEntity(), 0);
}
TEST(BrushSelection, StationaryMarqueeReusesDirectionGuidesUntilSelectionChanges) {
    const auto saved = qgetenv("GAMS_VIEW_TRACE");
    const auto restore = qScopeGuard([&] {
        if (saved.isNull()) qunsetenv("GAMS_VIEW_TRACE");
        else qputenv("GAMS_VIEW_TRACE",saved);
    });
    qputenv("GAMS_VIEW_TRACE","1");
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({-32,-32,0},{32,32,32},"GRID"));
    const auto& doc = seed.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    QTemporaryDir dir;
    const auto path = dir.filePath("guides.map");
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("editor/grid/crosshair",true);
    prefs.setValue("editor/bar/links",true);
    ASSERT_TRUE(writeFile(path,header+(box+"\n").repeated(2100)+"}\n"
        "{\"classname\" \"info_target\" \"origin\" \"0 0 0\"}\n"));
    Window w;
    w.resize(1440,900);
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(path));
    editor->frame();
    QApplication::processEvents();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    const auto center = top->rect().center();
    auto select = [&] {
        QTest::mousePress(top,Qt::LeftButton,{},center-QPoint(100,100));
        QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(100,100));
        top->repaint();
    };
    select();
    const auto builds = [&] { return editor->property("directionGuideBuilds").toInt(); };
    EXPECT_GT(builds(),0);
    const int before = builds();
    for (int i=0; i<5; ++i) top->repaint();
    EXPECT_EQ(builds(),before);
    auto* names = editor->findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(names);
    names->setChecked(false);
    QWheelEvent wheel(center,top->mapToGlobal(center),{},QPoint(0,120),Qt::NoButton,
                      Qt::NoModifier,Qt::NoScrollPhase,false);
    QApplication::sendEvent(top,&wheel);
    top->repaint();
    EXPECT_TRUE(top->property("gridFullSelectionPreview").toBool());
    ASSERT_TRUE(QTest::qWaitFor([&] {
        return top->property("gridFullMarksReady").toBool() && !top->property("gridFullSelectionPreview").toBool();
    },3000));
    EXPECT_FALSE(top->property("gridFullSelectionPreview").toBool());
    const auto exact = top->grab().toImage();
    top->repaint();
    EXPECT_EQ(top->grab().toImage(),exact);
    EXPECT_EQ(builds(),before);
    // Crossing the pane edge changes the crosshair, but not the committed
    // brushes behind the moving copy. The original arrows stay there too.
    const auto revision = studio->activeDraft()->revision();
    QTest::mousePress(top,Qt::LeftButton,Qt::ShiftModifier,center);
    top->repaint();
    const auto backdrops = top->property("gridBackdropBuilds").toInt();
    ASSERT_GT(backdrops,0);
    const bool inside = top->underMouse();
    for (int x : {16,32,48}) {
        const auto at = center+QPoint(x,0);
        top->setAttribute(Qt::WA_UnderMouse,!top->underMouse());
        QMouseEvent move(QEvent::MouseMove,at,top->mapToGlobal(at),Qt::NoButton,Qt::LeftButton,Qt::ShiftModifier);
        QApplication::sendEvent(top,&move);
        top->repaint();
    }
    top->setAttribute(Qt::WA_UnderMouse,inside);
    EXPECT_EQ(top->property("gridBackdropBuilds").toInt(),backdrops);
    EXPECT_EQ(builds(),before);
    QTest::mouseRelease(top,Qt::LeftButton,Qt::ShiftModifier,center+QPoint(48,0));
    ASSERT_TRUE(QTest::qWaitFor([&] { return !editor->hasPendingEdit(); },5000));
    EXPECT_EQ(studio->activeDraft()->revision(),revision+1);
    EXPECT_EQ(editor->brushScene().brushes.size(),4200);
    EXPECT_EQ(editor->brushScene().points.size(),1);
    EXPECT_GT(top->property("preparedGridBuilds").toInt(),0);
    top->repaint();
    const int copied = builds();
    EXPECT_GT(copied,before);
    editor->locateEntity(-1,false);
    top->repaint();
    select();
    EXPECT_GT(builds(),copied);
}
TEST(BrushSelection, DenseSolidEntitiesPresentDirectlyUntilFacingGuidesAreNeeded) {
    if (QApplication::platformName()!="windows") GTEST_SKIP();
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({64,-16,-16},{96,16,16},"GRID"));
    const auto& doc = seed.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    QTemporaryDir dir;
    const auto path = dir.filePath("walls.map");
    const auto fgd = dir.filePath("wall.fgd");
    ASSERT_TRUE(writeFile(path,header+"}\n"+("{\n\"classname\" \"func_testwall\"\n"
        "\"angles\" \"0 90 0\"\n"+box+"\n}\n").repeated(128)));
    ASSERT_TRUE(writeFile(fgd,"@SolidClass = func_testwall : \"Wall\" [\n angles(string) : \"Angles\"\n]\n"));
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    for (auto key : {"nativePixels","directPresent","largeCache"})
        prefs.setValue(QString("editor/render/")+key,true);
    for (auto key : {"antialias","powerSaving","limitFps"})
        prefs.setValue(QString("editor/render/")+key,false);
    prefs.setValue("extensions/staticBrushCache",true);
    prefs.setValue("editor/grid/autoConfirm",true);
    Window w;
    w.resize(1440,900);
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(path));
    auto* view = editor->findChild<QWidget*>("cameraView");
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(view && top);
    auto* mode = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(mode);
    mode->activated(mode->findData(6));
    editor->frame();
    QTest::qWait(80);
    auto select = [&] {
        editor->locateEntity(-1,false);
        const auto center = top->rect().center();
        QTest::mousePress(top,Qt::LeftButton,{},center-QPoint(110,110));
        QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(110,110));
        top->repaint();
        editor->setPerspectivePose({},0,0,73);
        view->repaint();
    };
    select();
    EXPECT_TRUE(view->property("vulkanPresented").toBool());
    EXPECT_EQ(view->property("presentationReadBytes").toLongLong(),0);
    ASSERT_TRUE(studio->importFgds({fgd}));
    select();
    EXPECT_FALSE(view->property("vulkanPresented").toBool());
    const auto arrows = [](QWidget* pane) {
        const auto image = pane->grab().toImage().convertToFormat(QImage::Format_RGB32);
        const auto* pixels = reinterpret_cast<const QRgb*>(image.constBits());
        return std::count(pixels,pixels+image.sizeInBytes()/4,entityDirectionColor);
    };
    EXPECT_GT(arrows(view),0);
    const auto markers = arrows(top);
    ASSERT_GT(markers,0);
    editor->setPerspectivePose({0,4,0},-4,0,73);
    EXPECT_EQ(arrows(top),markers);
    editor->locateEntity(-1,false);
    EXPECT_EQ(arrows(top),0);
}

TEST(BrushSelection, DISABLED_FullMapFrameTiming) {
    const auto source = qEnvironmentVariable("GAMS_SELECTION_ROUTE");
    const bool turn = qEnvironmentVariableIsSet("GAMS_SELECTION_TURN");
    if (source.isEmpty()) GTEST_SKIP() << "Opt-in local MAP copied into the temporary project";
    QTemporaryDir dir;
    const auto path = dir.filePath("selection.map");
    ASSERT_TRUE(dir.isValid() && QFile::copy(source,path));
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("editor/render/filter",true);
    prefs.setValue("editor/render/modelDistance",2000);
    const bool direct = turn && qEnvironmentVariableIsSet("GAMS_SELECTION_DIRECT");
    prefs.setValue("editor/render/antialias",!direct);
    prefs.setValue("editor/render/directPresent",direct);
    if (turn) {
        prefs.setValue("editor/render/nativePixels",true);
        prefs.setValue("editor/render/limitFps",false);
    }
    prefs.setValue("editor/bar/transparentToolTextures",true);
    prefs.setValue("editor/bar/opacity",true);
    prefs.setValue("editor/bar/sky",true);
    prefs.setValue("editor/bar/links",true);
    prefs.setValue("editor/grid/entityNames",qEnvironmentVariableIsSet("GAMS_SELECTION_LABELS"));
    prefs.setValue("editor/render/animateTextures",true);
    prefs.setValue("editor/render/animateModels",true);
    prefs.setValue("editor/textures/budgetMiB",128);
    for (const auto* key : {"vertices","scrollbars","crosshair","models","marqueeCenterOnly","hideSmall"})
        prefs.setValue(QString("editor/grid/")+key,true);
    prefs.setValue("extensions/staticBrushCache",qEnvironmentVariableIntValue("GAMS_SELECTION_CACHE") != 0);
    prefs.setValue("editor/grid/autoConfirm",true);
    Window w;
    w.resize(1920,1040);
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(path));
    editor->restoreConfiguration(prefs);
    const auto assets = QFileInfo(source).absoluteDir();
    if (turn) ASSERT_TRUE(studio->importFgds({assets.filePath("door.fgd")}));
    QStringList archives;
    for (const auto& file : assets.entryList({"*.wad"},QDir::Files)) archives << assets.filePath(file);
    editor->setWads(archives);
    editor->setModelRoots({assets.absolutePath()}, {});
    auto* cache = w.findChild<QAction*>("staticBrushCache");
    ASSERT_TRUE(cache);
    ASSERT_EQ(cache->isChecked(),qEnvironmentVariableIntValue("GAMS_SELECTION_CACHE") != 0);
    auto* view = editor->findChild<QWidget*>("cameraView");
    auto* top = editor->findChild<QWidget*>("topView");
    auto* front = editor->findChild<QWidget*>("frontView");
    auto* side = editor->findChild<QWidget*>("sideView");
    ASSERT_TRUE(view && top && front && side);
    view->setFixedSize(671,368);
    auto* mode = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(mode);
    mode->activated(mode->findData(0));
    QTest::qWait(300);
    editor->frame();
    QTest::qWait(400);
    const auto& scene = editor->brushScene();
    const auto count = scene.brushes.size();
    auto* transparency = w.findChild<QAction*>("barToolTransparency");
    ASSERT_TRUE(transparency && transparency->isChecked());
    qInfo() << "route" << count << scene.points.size() << view->property("gpuFrameSize") << mode->currentText()
            << "cache" << cache->isChecked() << "transparency" << transparency->isChecked();
    ASSERT_TRUE(w.findChild<QPlainTextEdit*>("console")->toPlainText().contains("Vulkan"));
    const auto original = studio->activeDraft()->revision();
    if (turn) {
        ASSERT_EQ(count,8192);
        QTest::mousePress(top,Qt::LeftButton,{},QPoint(3,top->height()-4));
        QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(top->width()-4,4));
        QTest::qWait(300);
        ASSERT_EQ(editor->property("directionGuideMembers").toInt(),count);
        const auto route = qEnvironmentVariable("GAMS_SELECTION_TURN");
        const bool linked = route=="linked";
        EditorCamera camera;
        camera.focalRatio = .5f / std::tan(qDegreesToRadians(73.f)*.5f);
        for (int i=-10; i<90; ++i) {
            const float t = qDegreesToRadians(i*4.f);
            camera.eye = {-1400+900*std::sin(t),900*std::cos(t),1600};
            camera.yaw = 26*std::sin(t);
            camera.pitch = -27+8*std::cos(t);
            QElapsedTimer clock;
            clock.start();
            editor->setPerspectivePose(camera.eye,camera.yaw,camera.pitch,73);
            if (linked) {
                const auto at = view->rect().center();
                QWheelEvent wheel(at,view->mapToGlobal(at),{},QPoint(0,120),Qt::NoButton,
                                  Qt::NoModifier,Qt::NoScrollPhase,false);
                QApplication::sendEvent(view,&wheel);
            }
            view->repaint();
            if (linked) for (auto* pane : {top,front,side}) pane->repaint();
            const auto ns = clock.nsecsElapsed();
            if (i<0) continue;
            qInfo() << "turn-ns" << i << ns << view->property("vulkanPresented").toBool()
                    << view->property("presentationReadBytes").toLongLong();
            if (i%5 || linked || route=="continuous") continue;
            clock.restart();
            auto hit = pickMapSurface(scene,camera,view->size(),view->rect().center(),{},0,RenderStyle::Textured);
            qInfo() << "pick-ns" << i << clock.nsecsElapsed() << (hit ? hit->entity : -1);
            const auto image = view->grab().toImage();
            ASSERT_FALSE(image.isNull());
            qInfo() << "turn-image" << i << QCryptographicHash::hash(
                QByteArrayView(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes()),
                QCryptographicHash::Sha256).toHex();
        }
        if (linked) for (auto* pane : {top,front,side}) {
            const auto image = pane->grab().toImage();
            qInfo() << "grid-image" << pane->objectName() << QCryptographicHash::hash(
                QByteArrayView(reinterpret_cast<const char*>(image.constBits()),image.sizeInBytes()),
                QCryptographicHash::Sha256).toHex();
        }
        EXPECT_EQ(original,studio->activeDraft()->revision());
        return;
    }
    if (qEnvironmentVariableIsSet("GAMS_COPY_DRAG_ROUTE")) {
        ASSERT_EQ(count,4363);
        auto* step = editor->findChild<QComboBox*>("editorGrid");
        ASSERT_TRUE(step);
        step->setCurrentText("64");
        QTest::keyClick(view,Qt::Key_F3);
        const auto savedCursor = QCursor::pos();
        const auto restore = qScopeGuard([&] { QCursor::setPos(savedCursor); });
        const auto marquee = [&] {
            editor->locateEntity(-1,false);
            QTest::qWait(80);
            QTest::mousePress(top,Qt::LeftButton,{},QPoint(3,top->height()-4));
            QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(top->width()-4,4));
            QTest::qWait(350);
        };
        const auto center = top->rect().center();
        const auto drag = [&](int round,QPoint start,QPoint delta,bool copy) {
            const auto revision = studio->activeDraft()->revision();
            const auto points = scene.points.size();
            const auto expected = scene.brushes.size()+(copy ? count : 0);
            const auto mods = copy ? Qt::ShiftModifier : Qt::NoModifier;
            QCursor::setPos(top->mapToGlobal(start));
            QTest::qWait(80);
            const auto builds = [&] { return top->property("gridBackdropBuilds").toInt(); };
            QElapsedTimer timer;
            timer.start();
            QTest::mousePress(top,Qt::LeftButton,mods,start);
            QApplication::processEvents();
            qInfo() << "press" << round << timer.nsecsElapsed() << top->underMouse() << step->currentText();
            for (int i=1;i<=16;++i) {
                const auto at = start+delta*i/16;
                const auto before = builds();
                timer.restart();
                QCursor::setPos(top->mapToGlobal(at));
                QMouseEvent move(QEvent::MouseMove,at,top->mapToGlobal(at),Qt::NoButton,Qt::LeftButton,mods);
                QApplication::sendEvent(top,&move);
                const auto dispatch = timer.nsecsElapsed();
                QApplication::processEvents();
                qInfo() << "motion" << round << i << dispatch << timer.nsecsElapsed() << builds()-before
                        << editor->property("directionGuideBuilds").toInt();
            }
            ASSERT_EQ(studio->activeDraft()->revision(),revision);
            timer.restart();
            QTest::mouseRelease(top,Qt::LeftButton,mods,start+delta);
            const auto release = timer.nsecsElapsed();
            qint64 longest = 0;
            do {
                const auto tick = timer.nsecsElapsed();
                QApplication::processEvents();
                longest = std::max(longest,timer.nsecsElapsed()-tick);
                if (!editor->hasPendingEdit()) break;
                QTest::qSleep(1);
            } while (timer.elapsed()<15000);
            const auto commit = timer.nsecsElapsed();
            QApplication::processEvents();
            qInfo() << "commit" << round << release << commit << longest << timer.nsecsElapsed()
                    << scene.brushes.size() << scene.points.size() << top->property("preparedGridBuilds").toInt();
            ASSERT_FALSE(editor->hasPendingEdit());
            ASSERT_EQ(scene.brushes.size(),expected);
            ASSERT_EQ(scene.points.size(),points);
            ASSERT_EQ(studio->activeDraft()->revision(),revision+1);
            QTest::qWait(300);
        };
        marquee();
        ASSERT_NO_FATAL_FAILURE(drag(1,center,{-64,8},true));
        ASSERT_NO_FATAL_FAILURE(drag(2,center+QPoint(-64,8),{128,-16},true));
        marquee();
        ASSERT_NO_FATAL_FAILURE(drag(3,center,{-64,16},false));
        ASSERT_NO_FATAL_FAILURE(drag(4,center+QPoint(-64,16),{64,-16},false));
        return;
    }
    for (bool full : {false,true}) {
        if (full) {
            for (int i=-1;i<8;++i) {
                editor->locateEntity(-1,false);
                QTest::qWait(35);
                QTest::mousePress(top,Qt::LeftButton,{},QPoint(3,top->height()-4));
                QElapsedTimer select;
                select.start();
                QTest::mouseRelease(top,Qt::LeftButton,{},QPoint(top->width()-4,4));
                const auto dispatch = select.nsecsElapsed();
                QApplication::processEvents();
                if (i>=0) qInfo() << "release" << i << dispatch << select.nsecsElapsed();
            }
            QTest::qWait(400);
            bool selected = false;
            for (auto* label : editor->findChildren<QLabel*>()) {
                if (!label->text().contains(QString::number(count))) continue;
                if (label->text().contains("已选")) {
                    selected = true;
                    qInfo() << "selected" << label->text().left(120);
                }
            }
            ASSERT_TRUE(selected);
        }
        for (bool profile : {false,true}) {
            if (profile) QTest::keyClick(view,Qt::Key_F3);
            QTest::qWait(150);
            const auto shared = scene.brushes;
            for (int i=-5; i<32; ++i) {
                QElapsedTimer t;
                t.start();
                editor->setPerspectivePose({-544,192,1348},45+(i%16)*2,-10,90);
                view->repaint();
                const auto paint = t.nsecsElapsed();
                for (auto* grid : {top,front,side}) grid->repaint();
                const auto grids = t.nsecsElapsed();
                QApplication::processEvents();
                const auto total = t.nsecsElapsed();
                EditorCamera camera{{-544,192,1348},float(45+(i%16)*2),-10};
                camera.focalRatio = .5f;
                camera.largeCache = camera.transparentToolTextures = camera.entityOpacity = true;
                const auto hit = pickMapSurface(scene,camera,view->size(),view->rect().center(),{},0,RenderStyle::Shaded);
                const auto pick = t.nsecsElapsed()-total;
                if (i>=0) qInfo() << "turn" << int(full) << int(profile) << i << paint << grids-paint
                                  << total-grids << total << top->property("gridBackdropBuilds").toInt()
                                  << view->property("geometryUploadBytes").toLongLong() << int(shared.isSharedWith(scene.brushes))
                                  << pick << (hit ? hit->brush : -1);
            }
            if (profile) {
                const auto center = view->rect().center();
                QTest::mousePress(view,Qt::RightButton,{},center);
                QElapsedTimer input;
                input.start();
                for (int i=-5;i<48;++i) {
                    const auto at = center + QPoint(16 + 5*std::abs((i+5)%32-16),0);
                    QMouseEvent move(QEvent::MouseMove,at,view->mapToGlobal(at),Qt::NoButton,Qt::RightButton,{});
                    QApplication::sendEvent(view,&move);
                    view->repaint();
                    QApplication::processEvents();
                    if (i>=0) qInfo() << "dragturn" << int(full) << i << input.nsecsElapsed();
                    input.restart();
                }
                QTest::mouseRelease(view,Qt::RightButton,{},center);
                auto* panel = view->findChild<QDialog*>("viewProfiler");
                ASSERT_TRUE(panel && panel->isVisible());
                for (auto* label : panel->findChildren<QLabel*>()) qInfo() << "profile" << label->text().left(500);
                QTest::keyClick(view,Qt::Key_F3);
            }
        }
        if (!full) continue;
        auto anchor = top->rect().center();
        for (int i=0; i<32; ++i) {
            QWheelEvent wheel(anchor,top->mapToGlobal(anchor),{},QPoint(0,i%16<8 ? 120 : -120),
                              Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
            QElapsedTimer t;
            t.start();
            QApplication::sendEvent(top,&wheel);
            top->repaint();
            const auto paint = t.nsecsElapsed();
            QApplication::processEvents();
            qInfo() << "zoom" << i << paint << t.nsecsElapsed();
        }
        QTest::qWait(250);
        QTest::mousePress(top,Qt::MiddleButton,{},anchor);
        for (int i=0; i<32; ++i) {
            const auto at = anchor+QPoint(4*(8-std::abs(i%16-8)),0);
            QMouseEvent move(QEvent::MouseMove,at,top->mapToGlobal(at),Qt::NoButton,Qt::MiddleButton,{});
            QElapsedTimer t;
            t.start();
            QApplication::sendEvent(top,&move);
            top->repaint();
            const auto paint = t.nsecsElapsed();
            QApplication::processEvents();
            qInfo() << "pan" << i << paint << t.nsecsElapsed();
        }
        QTest::mouseRelease(top,Qt::MiddleButton,{},anchor);
        QTest::qWait(250);
    }
    EXPECT_EQ(studio->activeDraft()->revision(),original);
}
TEST(BrushSelection, DISABLED_MarqueeToolPanelTiming) {
    const QByteArray header = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    MapDraft seed(MapDocument::parse(header+"}").value());
    ASSERT_TRUE(seed.addBox({-32,-32,0},{32,32,32},"GRID"));
    const auto& doc = seed.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    QTemporaryDir dir;
    QFile file(dir.filePath("tools.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(header+(box+"\n").repeated(4363)+"}\n");
    file.close();
    Window w;
    w.resize(1440,900);
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(file.fileName()));
    QSettings prefs(dir.filePath("grid.ini"),QSettings::IniFormat);
    prefs.setValue("editor/grid/autoConfirm",true);
    editor->restoreConfiguration(prefs);
    editor->frame();
    QApplication::processEvents();
    auto* top = editor->findChild<QWidget*>("topView");
    auto* tools = editor->findChild<QComboBox*>("editorTool");
    auto* panel = editor->findChild<QGroupBox*>("faceMappingPanel");
    ASSERT_TRUE(top && tools && panel);
    const auto center = top->rect().center();
    const int select = tools->currentIndex();
    const auto revision = studio->activeDraft()->revision();
    // Time the synchronous tool change separately from the queued viewport paints.
    for (int i=-2; i<12; ++i) {
        QTest::mousePress(top,Qt::LeftButton,{},center-QPoint(100,100));
        QTest::mouseRelease(top,Qt::LeftButton,{},center+QPoint(100,100));
        const auto original = editor->brushScene().brushes;
        QElapsedTimer timer;
        timer.start();
        tools->setCurrentText("纹理应用模式");
        const auto ns = timer.nsecsElapsed();
        ASSERT_TRUE(panel->title().contains("26178")) << panel->title().toStdString();
        EXPECT_TRUE(original.isSharedWith(editor->brushScene().brushes));
        timer.restart();
        tools->setCurrentIndex(select);
        const auto back = timer.nsecsElapsed();
        if (i>=0) qInfo() << "panel" << i << ns << back;
    }
    EXPECT_EQ(studio->activeDraft()->revision(),revision);
}

TEST(BrushSelection, BulkMaterialPreviewSupportsUndoRedoAndMappingBeforeApply) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    for (int i=0;i<48;++i) {
        const double x = (i%8-4)*32, y = (i/8-3)*32;
        ASSERT_TRUE(d.addBox({x,y,0},{x+16,y+16,16},"GRID"));
    }
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    QTest::mousePress(top,Qt::LeftButton,{},QPoint(4,4));
    QTest::mouseMove(top,top->rect().bottomRight()-QPoint(4,4));
    QTest::mouseRelease(top,Qt::LeftButton,{},top->rect().bottomRight()-QPoint(4,4));
    ASSERT_EQ(editor->selectedBrushes().size(),48);
    editor->findChild<QComboBox*>("editorTool")->setCurrentText("纹理应用模式");
    const auto before = d.document().originalBytes();
    const auto revision = d.revision();
    auto* panel = editor->findChild<QGroupBox*>("faceMappingPanel");
    auto* name = panel->findChild<QLineEdit*>("faceMaterialName");
    name->setText("BRICK");
    name->setText("PANEL");
    editor->undo(false);
    EXPECT_EQ(name->text(),"GRID");
    EXPECT_EQ(d.revision(),revision);
    editor->undo(true);
    EXPECT_EQ(name->text(),"PANEL");
    EXPECT_EQ(d.revision(),revision);
    panel->findChild<QDoubleSpinBox*>("faceMapping0")->setValue(17);
    panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
    ASSERT_EQ(d.revision(),revision+1);
    for (const auto& b : d.document().entities().first().brushes) for (const auto& f : b.faces) {
        EXPECT_EQ(d.display(f.texture),"PANEL");
        EXPECT_EQ(f.shift[0],17);
    }
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}

TEST(BrushSelection, MarqueeToTextureApplicationSelectsAndEditsEveryFace) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64, -16, 0}, {-32, 16, 32}, "LEFT"));
    ASSERT_TRUE(d.addBox({32, -16, 0}, {64, 16, 32}, "RIGHT"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto pos = [&](int x, int y) {
        return QPoint(qRound(top->width() * 0.5 + x * scale), qRound(top->height() * 0.5 - y * scale));
    };
    // A narrow strip crosses each solid without including a corner or its centre.
    auto* centerOnly = w.findChild<QAction*>("barCenterOnly");
    auto* group = w.findChild<QAction*>("groupBrushes");
    ASSERT_TRUE(centerOnly && group);
    QSettings previousProfile(QSettings::IniFormat, QSettings::UserScope, "GAMS", "legacy-marquee-test");
    previousProfile.setValue("editor/grid/centerOnly", true);
    editor->restoreConfiguration(previousProfile);
    ASSERT_FALSE(centerOnly->isChecked());
    for (bool centers : {false, true, false}) {
        if (centerOnly->isChecked() != centers) centerOnly->trigger();
        // Start in empty space, touch both outlines, and miss both centres.
        const QPoint from = centers ? pos(-80,12) : pos(80,12);
        const QPoint to = centers ? pos(80,5) : pos(-80,12);
        QTest::mousePress(top, Qt::LeftButton, {}, from);
        QTest::mouseMove(top, to);
        QTest::mouseRelease(top, Qt::LeftButton, {}, to);
        EXPECT_EQ(group->isEnabled(), !centers);
    }
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    auto* tools = editor->findChild<QComboBox*>("editorTool");
    tools->setCurrentText("纹理应用模式");
    auto* panel = editor->findChild<QGroupBox*>("faceMappingPanel");
    ASSERT_TRUE(panel && panel->isVisible());
    EXPECT_TRUE(panel->title().contains("12 个面"));
    EXPECT_EQ(d.revision(),rev);
    panel->findChild<QDoubleSpinBox*>("faceMapping0")->setValue(31);
    panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
    EXPECT_EQ(d.revision(),rev+1);
    for (const auto& brush : d.document().entities()[0].brushes)
        for (const auto& face : brush.faces) EXPECT_EQ(face.shift[0],31);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}
static void checkCtrlLeftCorner(Window& w, int frontIndex, int sideIndex, int roofIndex, int clipRoof) {
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(camera);
    EditorCamera pose;
    pose.yaw = 74;
    pose.pitch = -27;
    pose.focalRatio = .5f;
    pose.eye = QVector3D(-2312,-2272,2240)-pose.forward()*5200;
    editor->setPerspectivePose(pose.eye,pose.yaw,pose.pitch,90);
    QTest::qWait(120);
    const auto project = [&](QVector3D p) {
        const auto r = p-pose.eye;
        const auto scale = camera->width()*.5f/QVector3D::dotProduct(r,pose.forward());
        return QPoint(qRound(camera->width()*.5+scale*QVector3D::dotProduct(r,pose.right())),
                      qRound(camera->height()*.5-scale*QVector3D::dotProduct(r,QVector3D::crossProduct(pose.right(),pose.forward()))));
    };
    const auto front = project({-1100,-2272,1440});
    const auto side = project({-2312,-1300,1440});
    const auto roof = project({-1450,-1000,2224});
    const auto has = [&](const QString& expected) {
        for (auto* label : editor->findChildren<QLabel*>())
            if (label->text().contains(expected)) return true;
        return false;
    };
    const auto brush = [](int n) { return QString(", Brush %1").arg(n); };
    const auto toggle = [&](QPoint p, bool earlyRelease = false) {
        ASSERT_TRUE(camera->rect().contains(p));
        QTest::mousePress(camera,Qt::LeftButton,Qt::ControlModifier,p);
        QTest::mouseRelease(camera,Qt::LeftButton,earlyRelease ? Qt::NoModifier : Qt::ControlModifier,p);
        auto* menu = QApplication::activePopupWidget();
        if (menu) menu->close();
        ASSERT_FALSE(menu) << "Ctrl+left click opened a context menu";
    };
    qInfo() << "Ctrl+left" << camera->size() << front << side << roof;
    if (QApplication::platformName()=="windows") {
        const auto console = w.findChild<QPlainTextEdit*>("console")->toPlainText();
        ASSERT_TRUE(console.contains("Vulkan"));
        qInfo() << console.split('\n').filter("Vulkan") << camera->property("gpuFrameSize");
    }
    auto* clip = editor->findChild<QAction*>("displayGroup4");
    ASSERT_TRUE(clip);
    const auto previous = clip->isChecked();
    const auto restore = qScopeGuard([&] { clip->setChecked(previous); });
    clip->setChecked(false);
    QTest::mouseClick(camera,Qt::LeftButton,{},front);
    ASSERT_TRUE(has(brush(frontIndex)));
    ASSERT_NO_FATAL_FAILURE(toggle(side));
    ASSERT_TRUE(has("已选 2 个固体"));
    ASSERT_NO_FATAL_FAILURE(toggle(roof,true));
    ASSERT_TRUE(has("已选 3 个固体"));
    if (editor->brushScene().brushes.size()==6) {
        ASSERT_NO_FATAL_FAILURE(toggle(QPoint(12,camera->height()-12)));
        ASSERT_TRUE(has("已选 3 个固体"));
    }
    ASSERT_NO_FATAL_FAILURE(toggle(front));
    ASSERT_TRUE(has("已选 2 个固体"));
    ASSERT_NO_FATAL_FAILURE(toggle(roof));
    ASSERT_TRUE(has(brush(sideIndex)));
    ASSERT_NO_FATAL_FAILURE(toggle(side));
    ASSERT_EQ(editor->selectedEntity(),-1);
    ASSERT_NO_FATAL_FAILURE(toggle(roof));
    ASSERT_TRUE(has(brush(roofIndex)));
    clip->setChecked(true);
    ASSERT_NO_FATAL_FAILURE(toggle(roof));
    ASSERT_TRUE(has(brush(clipRoof)));
    ASSERT_TRUE(has("2/2"));
    ASSERT_NO_FATAL_FAILURE(toggle(roof));
    ASSERT_TRUE(has(brush(roofIndex)));
    ASSERT_TRUE(has("1/2"));
    ASSERT_NO_FATAL_FAILURE(toggle(side));
    ASSERT_NO_FATAL_FAILURE(toggle(side));
    ASSERT_TRUE(has("已选 2 个固体"));
    ASSERT_TRUE(has("2/2"));
    ASSERT_NO_FATAL_FAILURE(toggle(side));
    ASSERT_TRUE(has("已选 2 个固体"));
    clip->setChecked(false);
    ASSERT_NO_FATAL_FAILURE(toggle(side));
    ASSERT_TRUE(has(brush(roofIndex)));
    // A turn that ends back at the press point must not trigger a click.
    QTest::mousePress(camera,Qt::RightButton,Qt::ControlModifier,roof);
    const auto at = roof+QPoint(QApplication::startDragDistance()+6,0);
    QMouseEvent move(QEvent::MouseMove,at,camera->mapToGlobal(at),Qt::NoButton,Qt::RightButton,Qt::ControlModifier);
    QApplication::sendEvent(camera,&move);
    QTest::mouseRelease(camera,Qt::RightButton,Qt::ControlModifier,roof);
    ASSERT_TRUE(has(brush(roofIndex)));
    EXPECT_FALSE(QApplication::activePopupWidget());
    QTest::mouseClick(camera,Qt::RightButton,{},front);
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu);
    menu->close();
    QTest::mouseClick(camera,Qt::RightButton,Qt::ControlModifier,front);
    menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu);
    menu->close();
}
TEST(BrushSelection, CtrlLeftCyclesCoincidentWallsAndSkipsHiddenClip) {
    Window w;
    w.resize(1500,940);
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    // Thin outer walls, with a coincident CLIP layer behind the same pixels.
    for (const auto& name : {"NULL","CLIP"}) {
        ASSERT_TRUE(d.addBox({-2312,-2272,-2624},{-2304,4160,2240},name));
        ASSERT_TRUE(d.addBox({-2304,-2272,-2624},{3072,-2264,2240},name));
        ASSERT_TRUE(d.addBox({-2304,-2264,2216},{3072,4160,2224},name));
    }
    studio->refreshDraft();
    const auto revision = d.revision();
    ASSERT_NO_FATAL_FAILURE(checkCtrlLeftCorner(w,1,0,2,5));
    EXPECT_EQ(d.revision(),revision);
}
TEST(BrushSelection, DISABLED_CtrlLeftDriftCorner) {
    const auto src = qEnvironmentVariable("GAMS_CTRL_CORNER_MAP");
    if (src.isEmpty()) GTEST_SKIP();
    QTemporaryDir dir;
    const auto path = dir.filePath("corner.map");
    ASSERT_TRUE(dir.isValid() && QFile::copy(src,path));
    Window w;
    w.resize(1920,1040);
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio->openMap(path));
    auto& d = *studio->activeDraft();
    const auto revision = d.revision();
    const auto* editor = static_cast<MapEditor*>(w.centralWidget());
    ASSERT_EQ(editor->brushScene().brushes.size(),4363);
    ASSERT_NO_FATAL_FAILURE(checkCtrlLeftCorner(w,6,5,7,8));
    EXPECT_EQ(d.revision(),revision);
}
TEST(BrushSelection, CtrlLeftCyclesThreeSolidsButNotPartialOrFartherHits) {
    Window w;
    w.resize(1500,940);
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({128,-32,-32},{144,32,32},"FIRST"));
    ASSERT_TRUE(d.addBox({128,-16,-16},{144,16,16},"PARTIAL"));
    ASSERT_TRUE(d.addBox({128,-32,-32},{144,32,32},"SECOND"));
    ASSERT_TRUE(d.addBox({160,-32,-32},{176,32,32},"BEHIND"));
    ASSERT_TRUE(d.addBox({128,-32,-32},{144,32,32},"THIRD"));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Wedge,{128,-32,-32},{144,32,32},2,4,"WEDGE"));
    studio->refreshDraft();
    const auto revision = d.revision();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    editor->setPerspectivePose({},0,0,90);
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    const auto center = view->rect().center();
    const auto has = [&](const QString& expected) {
        for (auto* label : editor->findChildren<QLabel*>())
            if (label->text().contains(expected)) return true;
        return false;
    };
    for (int i=0;i<7;++i) {
        if (i==1) {
            QTest::mouseDClick(view,Qt::LeftButton,Qt::ControlModifier,center);
            QTest::mouseRelease(view,Qt::LeftButton,Qt::ControlModifier,center);
        } else QTest::mouseClick(view,Qt::LeftButton,Qt::ControlModifier,center);
        ASSERT_TRUE(has(QString("Entity 0, Brush %1").arg(2*(i%3)))) << i;
        ASSERT_TRUE(has(QString("%1/3").arg(i%3+1)));
    }
    EXPECT_EQ(d.revision(),revision);
}
TEST(BrushSelection, CtrlLeftCyclesAGroupAsOneLayer) {
    Window w;
    w.show();
    QApplication::processEvents();
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    for (const auto* texture : {"FIRST","SECOND","THIRD"})
        ASSERT_TRUE(d.addBox({128,-32,-32},{144,32,32},texture));
    ASSERT_TRUE(BrushSelection::setGroup(d,BrushScene::build(d),{{0,0},{0,1}},QUuid::createUuid()));
    studio->refreshDraft();
    const auto revision = d.revision();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    editor->setPerspectivePose({},0,0,90);
    auto* view = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(view);
    for (int i=0;i<3;++i) {
        QTest::mouseClick(view,Qt::LeftButton,Qt::ControlModifier,view->rect().center());
        bool found = false;
        for (auto* label : editor->findChildren<QLabel*>()) {
            const auto info = label->text();
            if (info.contains(i==1 ? "2/2" : "1/2") &&
                info.contains(i==1 ? "Entity 0, Brush 2" : "2 个固体")) found = true;
        }
        ASSERT_TRUE(found) << i;
    }
    EXPECT_EQ(d.revision(),revision);
}
TEST(BrushSelection, GridMarqueeToggleMenuGroupDragRotateAndUngroup) {
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64, -16, 0}, {-32, 16, 32}, "LEFT"));
    ASSERT_TRUE(d.addBox({32, -16, 0}, {64, 16, 32}, "RIGHT"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto pos = [&](int x, int y) {
        return QPoint(qRound(top->width() * 0.5 + x * scale), qRound(top->height() * 0.5 - y * scale));
    };
    auto click = [&](int x, int y, Qt::KeyboardModifiers mods = {}) {
        QTest::mouseClick(top, Qt::LeftButton, mods, pos(x, y));
    };
    auto drag = [&](QPoint a, QPoint b) {
        QTest::mousePress(top, Qt::LeftButton, {}, a);
        QTest::mouseMove(top, b);
        QTest::mouseRelease(top, Qt::LeftButton, {}, b);
    };
    auto* group = w.findChild<QAction*>("groupBrushes");
    auto* ungroup = w.findChild<QAction*>("ungroupBrushes");
    ASSERT_TRUE(group && ungroup);
    auto* camera = editor->findChild<QWidget*>("cameraView");
    EditorCamera pose;
    pose.yaw = 45;
    pose.pitch = -25;
    pose.eye = QVector3D(0, 0, 16) - pose.forward() * 240;
    auto cameraClick = [&](float x, Qt::KeyboardModifiers mods) {
        const auto ray = QVector3D(x, 0, 16) - pose.eye;
        const auto k = camera->width() * 0.68f / QVector3D::dotProduct(ray, pose.forward());
        QPointF pixel(camera->width() * 0.5 + QVector3D::dotProduct(ray, pose.right()) * k,
                      camera->height() * 0.5 -
                          QVector3D::dotProduct(ray, QVector3D::crossProduct(pose.right(), pose.forward())) *
                              k);
        QTest::mouseClick(camera, Qt::LeftButton, mods, pixel.toPoint());
    };
    cameraClick(-48, {});
    cameraClick(48, Qt::ControlModifier);
    ASSERT_TRUE(group->isEnabled());
    click(0, 48);
    click(-48, 0);
    EXPECT_FALSE(group->isEnabled());
    click(48, 0, Qt::ControlModifier);
    EXPECT_TRUE(group->isEnabled());
    click(-48, 0, Qt::ControlModifier);
    EXPECT_FALSE(group->isEnabled());
    drag(pos(-80, 32), pos(80, -32));
    ASSERT_TRUE(group->isEnabled());
    const auto beforeStretch = d.document().originalBytes();
    auto hover = [&](QPoint pixel) {
        QMouseEvent move(QEvent::MouseMove, QPointF(pixel), QPointF(top->mapToGlobal(pixel)),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(top, &move);
    };
    click(-48, 0);
    ASSERT_TRUE(group->isEnabled());
    const QPoint corner = pos(64, 16) + QPoint(5, -5);
    hover(pos(48, 0));
    EXPECT_EQ(top->cursor().shape(), Qt::SizeAllCursor);
    hover(pos(0, 0));
    EXPECT_EQ(top->cursor().shape(), Qt::ArrowCursor);
    hover(corner);
    ASSERT_EQ(top->cursor().shape(), Qt::BitmapCursor);
    ASSERT_FALSE(top->cursor().pixmap().isNull());
    drag(corner, QPoint(top->width(), top->height()) - corner);
    const auto rotated = BrushScene::build(d);
    ASSERT_EQ(rotated.brushes.size(), 2);
    EXPECT_NEAR(rotated.brushes[0].low.x(), 32, .01);
    EXPECT_NEAR(rotated.brushes[1].low.x(), -64, .01);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), beforeStretch);
    drag(pos(-80, 32), pos(80, -32));
    const QPoint grip = pos(64, 0) + QPoint(5, 0);
    click(48, 0);
    click(-48, 0);
    hover(grip);
    ASSERT_EQ(top->cursor().shape(), Qt::BitmapCursor);
    click(48, 0);
    hover(grip);
    ASSERT_EQ(top->cursor().shape(), Qt::SizeHorCursor);
    drag(grip, grip + QPoint(qRound(64 * scale), 0));
    const auto stretched = BrushScene::build(d);
    ASSERT_EQ(stretched.brushes.size(), 2);
    EXPECT_EQ(stretched.brushes[0].low.x(), -64);
    EXPECT_EQ(stretched.brushes[0].high.x(), -16);
    EXPECT_EQ(stretched.brushes[1].low.x(), 80);
    EXPECT_EQ(stretched.brushes[1].high.x(), 128);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), beforeStretch);
    drag(pos(-80, 32), pos(80, -32));
    QTest::mouseClick(top, Qt::RightButton, {}, pos(0, 0));
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu && menu->actions().contains(group));
    auto findAction = [](QMenu* parent, const QString& name) -> QAction* {
        for (auto* action : parent->actions())
            if (action->text() == name)
                return action;
        return nullptr;
    };
    auto* align = findAction(menu, "对齐对象");
    ASSERT_TRUE(align && align->isEnabled() && align->menu());
    auto* x = findAction(align->menu(), "X 轴");
    ASSERT_TRUE(x && x->menu());
    auto* minimum = findAction(x->menu(), "最小边");
    ASSERT_TRUE(minimum);
    const auto beforeAlign = d.document().originalBytes();
    minimum->trigger();
    menu->close();
    EXPECT_EQ(BrushScene::build(d).brushes[1].low.x(), -64);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), beforeAlign);
    w.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    drag(pos(-80, 32), pos(80, -32));
    QTest::mouseClick(top, Qt::RightButton, {}, pos(0, 0));
    menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu && menu->actions().contains(group));
    menu->setActiveAction(group);
    QTest::keyClick(menu, Qt::Key_Return);
    auto scene = BrushScene::build(d);
    auto tag = scene.brushes.first().group;
    ASSERT_FALSE(tag.isNull());
    EXPECT_EQ(scene.brushes.last().group, tag);
    EXPECT_FALSE(group->isEnabled());
    ASSERT_TRUE(ungroup->isEnabled());
    click(0, 48);
    EXPECT_FALSE(ungroup->isEnabled());
    click(-48, 0);
    ASSERT_TRUE(ungroup->isEnabled());
    if (auto path = qEnvironmentVariable("GAMS_GROUP_SCREENSHOT"); !path.isEmpty())
        EXPECT_TRUE(editor->grab().save(path));
    const auto before = d.document().originalBytes();
    QTest::mouseClick(top, Qt::RightButton, {}, pos(-48, 0));
    menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_TRUE(menu);
    align = findAction(menu, "对齐对象");
    EXPECT_TRUE(align && !align->isEnabled());
    auto* flip = findAction(menu, "翻转对象");
    ASSERT_TRUE(flip && flip->isEnabled() && flip->menu());
    x = findAction(flip->menu(), "X 轴");
    ASSERT_TRUE(x);
    x->trigger();
    menu->close();
    EXPECT_EQ(BrushScene::build(d).brushes[0].low.x(), 32);
    editor->undo(false);
    ASSERT_EQ(d.document().originalBytes(), before);
    w.activateWindow();
    top->setFocus();
    QApplication::processEvents();
    click(-48, 0);
    const auto rev = d.revision();
    drag(pos(-48, 0), pos(-32, 32));
    ASSERT_EQ(d.revision(), rev + 1);
    scene = BrushScene::build(d);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(-48, 16, 0));
    EXPECT_EQ(scene.brushes[1].low, QVector3D(48, 16, 0));
    QTest::keyClick(top, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
    scene = BrushScene::build(d);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(0, 64, 0));
    EXPECT_EQ(scene.brushes[1].low, QVector3D(0, -32, 0));
    editor->undo(false);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(), before);
    click(48, 0);
    QTest::keyClick(top, Qt::Key_U, Qt::ControlModifier);
    EXPECT_TRUE(BrushScene::build(d).brushes.first().group.isNull());
    click(0, 48);
    click(-48, 0);
    drag(pos(-48, 0), pos(-32, 0));
    EXPECT_EQ(BrushScene::build(d).brushes[1].low, QVector3D(32, -16, 0));
}
} // namespace
} // namespace gams
