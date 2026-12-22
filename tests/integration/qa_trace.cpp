#include "apps/desktop/qa_trace.h"
#include "apps/desktop/bsp_view.h"
#include "apps/desktop/window.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/viewport_layout.h"
#include "apps/desktop/entity_studio.h"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTabBar>
#include <QThread>
#include <gtest/gtest.h>

namespace gams {
namespace {
QList<QJsonObject> readRows(const QString& path) {
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::ReadOnly));
    QList<QJsonObject> rows;
    while (!file.atEnd()) {
        const auto row = QJsonDocument::fromJson(file.readLine());
        EXPECT_TRUE(row.isObject());
        rows.append(row.object());
    }
    return rows;
}
TEST(QaTrace, DetailedF3RecordsEditorAndClosesWithSummary) {
    Window window;
    window.resize(1440,900);
    window.show();
    ASSERT_TRUE(window.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams")));
    auto* view = window.findChild<QWidget*>("cameraView");
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* tool = window.findChild<QComboBox*>("editorTool");
    ASSERT_TRUE(view && studio && editor && tool);
    QApplication::processEvents();
    QTest::keyClick(view,Qt::Key_F3);
    auto* panel = view->findChild<QDialog*>("viewProfiler");
    ASSERT_TRUE(panel && panel->isVisible());
    auto* checkbox = panel->findChild<QCheckBox*>("qaDetailedTrace");
    auto* record = panel->findChild<QPushButton*>();
    auto* mark = panel->findChild<QPushButton*>("qaMark");
    ASSERT_TRUE(checkbox && record && mark);
    EXPECT_FALSE(checkbox->isChecked());
    record->click();
    view->repaint();
    record->click();
    EXPECT_FALSE(panel->property("qaTracePath").isValid());
    checkbox->setChecked(true);
    record->click();
    ASSERT_TRUE(record->isChecked() && !checkbox->isEnabled() && mark->isEnabled());
    const auto path = panel->property("qaTracePath").toString();
    qInfo().noquote() << "detail_path" << path;
    ASSERT_TRUE(QFile::exists(path));
    view->repaint();
    QTest::keyClick(view,Qt::Key_Shift);
    auto* top = window.findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    QTest::mouseClick(top,Qt::LeftButton,{},QPoint(40,40));
    QLineEdit password(&window);
    password.setEchoMode(QLineEdit::Password);
    QTest::keyClicks(&password,"wasd-private-789");
    ASSERT_TRUE(studio->activeDraft()->addBox({420,420,16},{440,440,48},"GRID"));
    studio->refreshDraft();
    auto* modes = view->findChild<QComboBox*>("viewportModePicker");
    ASSERT_TRUE(modes);
    modes->activated(modes->findData(4));
    tool->setCurrentIndex(4);
    mark->click();
    for (int i=0;i<6;++i) {
        editor->setPerspectivePose({},float(i),0,73);
        QTest::qWait(25);
        view->repaint();
    }
    modes->activated(modes->findData(6));
    QTest::qWait(75);
    view->repaint();
    tool->setCurrentIndex(0);
    editor->preview();
    ASSERT_TRUE(editor->walkingPosition());
    QTest::qWait(100);
    view->repaint();
    editor->stopPreview();
    QTest::qWait(40);
    EXPECT_FALSE(window.openProject(QDir::temp().filePath("private-missing-test-project.gams")));
    QTest::keyClick(view,Qt::Key_F3);
    EXPECT_FALSE(record->isChecked());
    EXPECT_FALSE(panel->isVisible());
    const auto rows = readRows(path);
    ASSERT_GT(rows.size(),10);
    EXPECT_EQ(rows.first()["schema"],"gams.qa/1");
    EXPECT_EQ(rows.last()["type"],"summary");
    EXPECT_EQ(rows.last()["dropped"].toInt(-1),0);
    bool keyDown=false,keyUp=false,mouse=false,change=false,wire=false,texture=false,marker=false;
    bool walk=false, failedProject=false, error=false;
    int seq=0, frames=0, inputSamples=0;
    for (const auto& row : rows) {
        if (row.contains("seq")) EXPECT_EQ(row["seq"].toInt(),++seq);
        if (row["type"]=="key") {
            const auto k = row["key_id"].toInt();
            EXPECT_TRUE(k==Qt::Key_Shift || k==Qt::Key_F3);
            if (k==Qt::Key_Shift) {
                if (row["down"].toBool()) keyDown=true;
                else keyUp=true;
            }
        }
        if (row["type"]=="marker") marker=true;
        if (row["type"]=="pointer" && row["view"]=="topView") mouse=true;
        if (row["type"]=="revision" && row["revision"].toInt()>0) change=true;
        if (row["type"]=="error" && !row["code"].toString().isEmpty()) error=true;
        if (row["type"]=="operation_end" && row["name"]=="open_project" && row["result"]=="not_opened")
            failedProject=true;
        if (row.contains("input_seq")) {
            EXPECT_LT(row["input_seq"].toInt(),row["seq"].toInt());
            EXPECT_GE(row["input_wait_ms"].toDouble(-1),0);
            EXPECT_GE(row["input_to_paint_ms"].toDouble(-1),row["paint_ms"].toDouble());
            ++inputSamples;
        }
        if (row["type"]!="frame") continue;
        EXPECT_TRUE(row.contains("wire_links_ms") && row.contains("pose_ms") &&
                    row.contains("world_reason") && row.contains("patched_brushes"));
        EXPECT_EQ(row["frame"].toInt(),++frames);
        if (!row.contains("render")) continue;
        const auto render = row["render"].toObject();
        EXPECT_GE(row["paint_ms"].toDouble()+.01,render["render_ms"].toDouble());
        if (row["style"]=="wire" && row["tool"]=="vertex" && render["lines"].toInt()>0 &&
            row["state"]=="vulkan" && row["fps"].toDouble()>0) wire=true;
        if (wire && row["style"]=="textured" && render["lines"].toInt()==0) texture=true;
        if (row["walking"].toBool() && row["state"]=="vulkan") walk=true;
    }
    EXPECT_TRUE(keyDown && keyUp);
    EXPECT_TRUE(mouse);
    EXPECT_TRUE(change);
    EXPECT_TRUE(marker);
    EXPECT_GT(inputSamples,0);
    EXPECT_TRUE(wire);
    EXPECT_TRUE(texture);
    EXPECT_TRUE(walk);
    EXPECT_TRUE(failedProject && error);
    EXPECT_EQ(rows.last()["paint_ms"].toObject()["n"].toInt(),frames);
    EXPECT_FALSE(rows.last()["worst_frames"].toArray().isEmpty());
    QFile raw(path);
    ASSERT_TRUE(raw.open(QIODevice::ReadOnly));
    const auto data = raw.readAll();
    EXPECT_FALSE(data.contains("private") || data.contains("project.gams") || data.contains(GAMS_SOURCE_DIR));
}

TEST(QaTrace, FollowsMapOpenedAfterRecordingAndTracksAllPanes) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    auto panes = [&] {
        auto* editor = static_cast<MapEditor*>(host.activeDocument()->findChild<QWidget*>("mapEditor"));
        return editor->viewportLayout()->allViews();
    };
    auto* first = panes().first();
    QTest::keyClick(first,Qt::Key_F3);
    auto* panel = first->findChild<QDialog*>("viewProfiler");
    ASSERT_TRUE(panel);
    auto* toggle = panel->findChild<QCheckBox*>("qaDetailedTrace");
    auto* record = panel->findChild<QPushButton*>();
    ASSERT_TRUE(toggle && record);
    toggle->setChecked(true);
    record->click();
    const auto path = panel->property("qaTracePath").toString();
    qInfo().noquote() << "switch_path" << path;
    auto page = host.open([](Window& next){
        return next.openProject(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/project.gams"));
    });
    ASSERT_TRUE(page);
    auto views = panes();
    ASSERT_GE(views.size(),4);
    auto* camera = views.first();
    ASSERT_NE(camera,first);
    auto* tabs = host.findChild<QTabBar*>("mapDocumentTabs");
    ASSERT_TRUE(tabs);
    for (int tab : {0,1}) {
        tabs->setCurrentIndex(tab);
        QTest::qWait(90);
        panes().first()->repaint();
    }
    EXPECT_TRUE(panel->isVisible() && record->isChecked());
    camera->setFocus();
    QTest::keyClick(camera,Qt::Key_Shift);
    QTest::mouseClick(views.at(1),Qt::LeftButton,{},QPoint(32,48));
    for (auto* pane : views) pane->repaint();
    host.requestClose(page.value());
    QTest::qWait(100);
    ASSERT_EQ(host.documents().size(),1);
    ASSERT_EQ(first->findChild<QDialog*>("viewProfiler"),panel);
    EXPECT_TRUE(panel->isVisible() && record->isChecked());
    first->repaint();
    QTest::keyClick(first,Qt::Key_F3);
    EXPECT_FALSE(record->isChecked());
    if (record->isChecked()) record->click();
    const auto rows = readRows(path);
    QSet<QString> grid;
    int keys=0,clicks=0;
    bool full=false;
    QSet<int> visits;
    for (const auto& r : rows) {
        if (r["type"]=="frame" && r.contains("render") && !visits.contains(r["visit"].toInt())) {
            visits.insert(r["visit"].toInt());
            EXPECT_TRUE(r["interval_ms"].isNull());
        }
        if (r["type"]=="key" && r["key_id"].toInt()==Qt::Key_Shift) ++keys;
        if (r["type"]=="pointer" && r["view"]=="topView") ++clicks;
        if (r["type"]=="frame" && r["state"]=="vulkan" && r["render"].toObject()["brushes"].toInt()>0 &&
            r["render"].toObject().contains("world_upload")) full=true;
        if (r["type"]=="grid" && r.contains("geometry_ms") && r.contains("grid_ms") &&
            r.contains("selection_ms") && r.contains("handles_ms")) grid.insert(r["view"].toString());
    }
    EXPECT_GE(visits.size(),3);
    EXPECT_TRUE(full);
    EXPECT_EQ(keys,2);
    EXPECT_EQ(clicks,2);
    EXPECT_EQ(grid.size(),3);
    ASSERT_FALSE(rows.empty());
    EXPECT_EQ(rows.last()["type"],"summary");
    EXPECT_GT(rows.last()["grid_ms"].toObject()["n"].toInt(),0);
    EXPECT_EQ(rows.last()["view_paint_ms"].toObject().size(),4);
    EXPECT_EQ(rows.last()["dropped"].toInt(),0);
}

TEST(QaTrace, BlockedUiIsFlushedAndIdleGapsAreNotSlowPaints) {
    QWidget view;
    view.setObjectName("cameraView");
    QTemporaryDir temp;
    QaTrace trace(&view);
    ASSERT_TRUE(trace.start(temp.path()));
    QaTrace other(&view);
    EXPECT_FALSE(other.start(temp.path()));
    {
        QaPaint paint(&view);
        paint.stats.emplace();
        paint.stats->lines = 41;
        paint.linkCount = 555;
        paint.depthReason = "build";
        paint.movingOccluders = 1;
        paint.worldReason = "wire_patch";
        paint.patchReason = "wire_repacked";
        paint.indexBytes = 112;
        paint.changedTopology = 2;
    }
    {
        QaOperation operation(&view,"synthetic_delay");
        QThread::msleep(420);
        QFile live(trace.filePath());
        ASSERT_TRUE(live.open(QIODevice::ReadOnly));
        const auto data = live.readAll();
        EXPECT_TRUE(data.contains("ui_unresponsive"));
        EXPECT_TRUE(data.contains("synthetic_delay"));
        EXPECT_TRUE(data.contains("\"stage\":\"synthetic_delay\""));
    }
    QApplication::processEvents();
    {
        QaPaint paint(&view);
        paint.stats.emplace();
    }
    {
        QaPaint paint(&view);
        QThread::msleep(48);
        paint.handlesMs = 45;
    }
    trace.error("synthetic.failure");
    trace.stop();
    bool gap=false,unblocked=false,handles=false,first=true;
    for (const auto& row : readRows(trace.filePath())) {
        if (row["type"]=="ui_gap") gap=true;
        if (row["type"]=="operation_end" && row["duration_ms"].toDouble()>=400) unblocked=true;
        if (row["type"]=="stop") EXPECT_EQ(row["errors"].toInt(),1);
        if (row["type"]!="frame") continue;
        if (first) {
            EXPECT_EQ(row["wire_depth_reason"].toString(),"build");
            EXPECT_EQ(row["animated_occluders"].toInt(),1);
            EXPECT_EQ(row["patch_reason"].toString(),"wire_repacked");
            EXPECT_EQ(row["index_patch_bytes"].toInt(),112);
            EXPECT_EQ(row["wire_repacked"].toInt(),2);
            EXPECT_TRUE(row["fps"].isNull());
            first=false;
        } else if (row.contains("render")) {
            EXPECT_TRUE(row["long_interval"].toBool());
            EXPECT_FALSE(row["slow"].toBool());
        } else {
            handles = row["largest_stage"]=="vertex_handles" && row["slow"].toBool();
            EXPECT_TRUE(row["fps"].isNull());
        }
    }
    EXPECT_TRUE(gap && unblocked && handles);
}

TEST(QaTrace, BspFlightRecordsOnlyUntilStopped) {
    MapDraft draft(MapDocument::parse(R"({"classname" "worldspawn"})").value());
    ASSERT_TRUE(draft.addBox({32,-12,-12},{48,12,12},"GRID"));
    BspSource source;
    source.scene = BrushScene::build(draft);
    BspView view(source,nullptr);
    view.show();
    QTest::keyClick(&view,Qt::Key_F3);
    auto* panel = view.findChild<QDialog*>("viewProfiler");
    ASSERT_TRUE(panel);
    auto* toggle = panel->findChild<QCheckBox*>("qaDetailedTrace");
    auto* record = panel->findChild<QPushButton*>();
    ASSERT_TRUE(toggle && record);
    toggle->setChecked(true);
    record->click();
    const auto path = panel->property("qaTracePath").toString();
    qInfo().noquote() << "bsp_path" << path;
    view.setFreeFlight(true);
    QTest::keyPress(&view,Qt::Key_W);
    QTest::qWait(160);
    view.repaint();
    QTest::keyRelease(&view,Qt::Key_W);
    record->click();
    const auto rows = readRows(path);
    bool flight=false;
    for (const auto& row : rows)
        if (row["type"]=="frame" && row["style"]=="bsp_shaded" && row["tool"]=="flight" &&
            row["state"]=="vulkan" && row["render"].toObject().contains("pvs_rejected")) flight=true;
    EXPECT_TRUE(flight);
    QTest::keyClick(&view,Qt::Key_W);
    view.repaint();
    EXPECT_EQ(rows,readRows(path));
}
} // namespace
} // namespace gams
