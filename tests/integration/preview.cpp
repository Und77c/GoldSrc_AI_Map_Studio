#include "services/ipc/preview.h"
#include "core/bsp_core/scene.h"
#include "tests/fixtures/preview.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QThread>
#include <gtest/gtest.h>
#include <iostream>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace {
bool until(std::function<bool()> condition, int ms = 15000) {
    QElapsedTimer t;
    t.start();
    do {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
        if (condition())
            return true;
        QThread::msleep(10);
    } while (t.elapsed() < ms);
    return false;
}
void save(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    ASSERT_EQ(f.write(bytes), bytes.size());
}
} // namespace
TEST(PreviewIPC, NativeLifecycleReloadLateEventCrashAndReconnect) {
    const auto godot = qEnvironmentVariable("GAMS_GODOT_EXECUTABLE");
    if (!QFileInfo::exists(godot))
        GTEST_SKIP() << "Godot executable not configured";
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    auto path = tmp.filePath("test.bsp");
    auto bytes = fixture::previewBsp();
    save(path, bytes);
    gams::PreviewSession viewer;
    QStringList status;
    QList<QJsonObject> events;
    viewer.status = [&](QString s) { status << s; };
    viewer.observed = [&](QJsonObject e) { events << e; };
    ASSERT_TRUE(viewer.open(path));
    ASSERT_TRUE(viewer.launch(godot, true));
    ASSERT_TRUE(until([&] { return !viewer.activeId().isEmpty(); })) << status.join(" / ").toStdString();
    auto old = viewer.activeId();
    ASSERT_TRUE(viewer.open(path));
    ASSERT_TRUE(viewer.open(path));
    ASSERT_TRUE(until([&] { return viewer.activeId() != old; }));
    viewer.command("show_collision", {{"hull", 1}, {"height", -1}, {"visible", true}});
    viewer.closeScene();
    ASSERT_TRUE(until([&] { return viewer.activeId().isEmpty(); }));
    ASSERT_TRUE(viewer.open(path));
    ASSERT_TRUE(until([&] { return !viewer.activeId().isEmpty(); }));
    auto frozen = viewer.activeId();
#ifdef Q_OS_WIN
    auto owned = OpenProcess(PROCESS_TERMINATE, FALSE, DWORD(viewer.processId()));
    ASSERT_NE(owned, nullptr);
    ASSERT_TRUE(TerminateProcess(owned, 55));
    CloseHandle(owned);
    ASSERT_TRUE(until([&] { return !viewer.processId() && !viewer.connected(); }));
    ASSERT_TRUE(status.join(" ").contains("DISCONNECTED"));
    ASSERT_TRUE(viewer.launch(godot, true));
    ASSERT_TRUE(until([&] { return viewer.activeId() == frozen; })) << status.join(" / ").toStdString();
#endif
    viewer.shutdown();
    ASSERT_TRUE(until([&] { return !viewer.processId(); }));
    ASSERT_EQ(gams::readPreviewInput(path).value(), bytes);
}
TEST(PreviewIPC, SimulateCompiledRoomTwiceAndInspectTrajectory) {
    const QString engine=qEnvironmentVariable("GAMS_GODOT_EXECUTABLE");
    if (!QFileInfo::exists(engine)) GTEST_SKIP();
    const QString path=QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/compiled/room.bsp");
    auto before=gams::readPreviewInput(path);
    ASSERT_TRUE(before);
    QJsonObject ready,trajectory,shell;
    QJsonArray rows;
    QString failure;
    gams::PreviewSession viewer;
    viewer.observed=[&](const QJsonObject& msg) {
        if (msg["event"]=="scene_ready") ready=msg;
        if (msg["event"]=="trajectory_ready") trajectory=msg;
        if (msg["event"]=="collision_ready" || msg["event"]=="collision_failed") shell=msg;
        if (msg["type"]=="error" || msg["event"]=="trajectory_failed") failure=msg["message"].toString();
        if (msg.contains("samples")) rows=msg["samples"].toArray();
    };
    ASSERT_TRUE(viewer.open(path));
    ASSERT_TRUE(viewer.launch(engine,true));
    ASSERT_TRUE(until([&]{return !ready.isEmpty();}));
    for(int hull=0;hull<4;++hull) {
        shell={};
        viewer.command("show_collision",{{"geometry","shell"},{"hull",hull},{"scope",2}});
        ASSERT_TRUE(until([&]{return !shell.isEmpty();}));
        EXPECT_EQ(shell["event"].toString(),"collision_ready") << shell["error"].toString().toStdString();
        EXPECT_GT(shell["polygons"].toInt()+shell["terminal_roots"].toInt(),0);
        if (hull==1) {
            EXPECT_EQ(shell["polygons"].toInt(),6);
            EXPECT_EQ(shell["triangles"].toInt(),12);
        }
    }
    QJsonArray inputs;
    for (int i=0;i<160;++i) inputs.append(QJsonArray{1,0,0,0,i==45,false});
    QJsonObject parameters{{"start",QJsonArray{0,0,48}},{"inputs",inputs},{"air_acceleration",10},
        {"profile_hash",ready["kz_profiles"].toArray().at(0)}};
    QString hash;
    for(int i=0;i<2;++i) {
        trajectory={};
        viewer.command("simulate",parameters);
        ASSERT_TRUE(until([&]{return !trajectory.isEmpty() || !failure.isEmpty();}));
        ASSERT_TRUE(failure.isEmpty())<<failure.toStdString();
        EXPECT_EQ(trajectory["ticks"].toInt(),160);
        EXPECT_TRUE(trajectory["grounded"].toBool());
        EXPECT_GT(trajectory["position"].toArray().at(0).toDouble(),111.0);
        EXPECT_LE(trajectory["position"].toArray().at(0).toDouble(),112.01);
        EXPECT_NEAR(trajectory["position"].toArray().at(2).toDouble(),36,0.1);
        EXPECT_EQ(trajectory["jumps"].toInt(),1);
        QString next=trajectory["trajectory_sha256"].toString();
        EXPECT_EQ(next.size(),64);
        if (i) EXPECT_EQ(next,hash);
        hash=next;
    }
    viewer.command("trajectory_samples",{{"trajectory_id",trajectory["trajectory_id"]},{"first",44},{"count",3}});
    ASSERT_TRUE(until([&]{return !rows.isEmpty() || !failure.isEmpty();}));
    ASSERT_EQ(rows.size(),3);
    EXPECT_EQ(rows[1].toArray()[0].toInt(),46);
    EXPECT_GT(rows[1].toArray()[2].toArray()[2].toDouble(),250);
    auto calibrated=ready["cs_reference_profiles"].toArray();
    ASSERT_EQ(calibrated.size(),2);
    parameters["profile_hash"]=calibrated.at(0);
    trajectory={};
    viewer.command("simulate",parameters);
    ASSERT_TRUE(until([&]{return !trajectory.isEmpty() || !failure.isEmpty();}));
    ASSERT_TRUE(failure.isEmpty())<<failure.toStdString();
    EXPECT_EQ(trajectory["profile_hash"],calibrated.at(0));
    EXPECT_EQ(trajectory["ticks"].toInt(),160);
    EXPECT_NE(trajectory["trajectory_sha256"].toString(),hash);
    viewer.shutdown();
    ASSERT_TRUE(until([&]{return !viewer.processId();}));
    EXPECT_EQ(gams::readPreviewInput(path).value(),before.value());
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    // Explicit read-only QA invocation, excluded from the default synthetic suite.
    auto args = app.arguments();
    if (args.value(1) == "--export-fixture" && args.size() == 3) {
        auto scene = gams::importScene(fixture::previewBsp());
        if (!scene)
            return 1;
        QFile f(args[2]);
        return f.open(QIODevice::WriteOnly | QIODevice::NewOnly) &&
                       f.write(QJsonDocument(scene.value()).toJson(QJsonDocument::Compact)) > 0
                   ? 0
                   : 1;
    }
    if ((args.value(1) == "--verify-copy" || args.value(1) == "--verify-window" ||
         args.value(1) == "--verify-hulls") && args.size() >= 3) {
        gams::PreviewSession viewer;
        QJsonObject ready;
        viewer.status = [](QString s) { std::cout << s.toStdString() << std::endl; };
        viewer.observed = [&](QJsonObject e) {
            if (e["event"] == "scene_ready")
                ready = e;
        };
        auto r = viewer.open(args[2], args.mid(3));
        if (!r) {
            std::cerr << r.error().message.toStdString() << std::endl;
            return 1;
        }
        if (!viewer.launch(qEnvironmentVariable("GAMS_GODOT_EXECUTABLE"), args[1] == "--verify-copy"))
            return 2;
        if (!until([&] { return !ready.isEmpty(); }, 120000))
            return 3;
        std::cout << QJsonDocument(ready).toJson(QJsonDocument::Compact).toStdString() << std::endl;
        if (args[1]=="--verify-hulls") {
            for(int hull=0;hull<4;++hull) {
                QJsonObject result;
                viewer.observed=[&](QJsonObject e) {
                    if(e["event"]=="collision_ready" || e["event"]=="collision_failed") result=e;
                };
                viewer.command("show_collision",{{"geometry","shell"},{"hull",hull},{"scope",2}});
                if (!until([&]{return !result.isEmpty();},120000)) return 6;
                std::cout<<"Hull "<<hull<<" "<<QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString()<<std::endl;
                if (result["event"]=="collision_failed") return 7;
                viewer.observed={};
            }
        }
        for (int mode = 0; mode < 4; ++mode) {
            bool accepted = false;
            viewer.observed = [&](QJsonObject e) {
                if (e["type"] == "response" && e["ok"].toBool())
                    accepted = true;
            };
            viewer.command("set_mode", {{"mode", mode}});
            if (!until([&] { return accepted; }))
                return 5;
            viewer.observed = {};
        }
        viewer.shutdown();
        return until([&] { return !viewer.processId(); }) ? 0 : 4;
    }
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
