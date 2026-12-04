#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <gtest/gtest.h>

TEST(MapMcp, ReadOnlyStdioWorkflow) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath(QString::fromUtf8("小地图.map"));
    const QByteArray source = "{\n\"classname\" \"worldspawn\"\n\"wad\" \"missing.wad\"\n}\n";
    QFile map(path);
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(source), source.size());
    map.close();
    QProcess server;
    server.start(QString::fromUtf8(GAMS_MCP_EXE), {});
    ASSERT_TRUE(server.waitForStarted());
    auto request = [&](int id, const QString& method, QJsonObject params = {}) {
        QJsonObject msg{{"jsonrpc","2.0"},{"method",method},{"params",params}};
        if (id >= 0) msg["id"] = id;
        server.write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
    };
    auto invoke = [&](int id, const QString& name, QJsonObject args) {
        request(id,"tools/call",{{"name",name},{"arguments",args}});
    };
    request(0,"initialize",{{"protocolVersion","2025-06-18"},{"clientInfo",QJsonObject{{"name","qa"},{"version","1"}}},{"capabilities",QJsonObject{}}});
    request(-1,"notifications/initialized");
    request(1,"tools/list");
    invoke(2,"inspect_map",{{"path",path}});
    invoke(3,"benchmark_preview",{{"path",path}});
    invoke(4,"inspect_map",{{"path",dir.filePath("absent.rmf")}});
    invoke(5,"read_tutorials",{{"question","R_Speeds 世界几何性能"}});
    invoke(6,"inspect_map",{{"path",18}});
    request(7,"ping");
    server.closeWriteChannel();
    ASSERT_TRUE(server.waitForFinished(60000));
    ASSERT_EQ(server.exitCode(),0) << server.readAllStandardError().constData();
    auto lines = server.readAllStandardOutput().trimmed().split('\n');
    ASSERT_EQ(lines.size(),8);
    auto msg = [&](int i) { return QJsonDocument::fromJson(lines.at(i)).object(); };
    auto data = [&](int i) {
        auto blocks = msg(i)["result"].toObject()["content"].toArray();
        return blocks.isEmpty() ? QJsonObject{} : QJsonDocument::fromJson(blocks.first().toObject()["text"].toString().toUtf8()).object();
    };
    for (int i=0; i<8; ++i) EXPECT_EQ(msg(i)["id"].toInt(-1), i);
    EXPECT_EQ(msg(0)["result"].toObject()["protocolVersion"].toString(), "2025-06-18");
    EXPECT_EQ(msg(1)["result"].toObject()["tools"].toArray().size(),3);
    EXPECT_EQ(data(2)["entities"].toInt(),1);
    EXPECT_EQ(data(2)["missing_wads"].toArray(),QJsonArray{"missing.wad"});
    EXPECT_EQ(data(3)["benchmark"].toObject()["views"].toArray().size(),8);
    EXPECT_TRUE(msg(4)["result"].toObject()["isError"].toBool());
    const auto readings = data(5)["readings"].toArray();
    ASSERT_FALSE(readings.isEmpty());
    EXPECT_FALSE(readings.first().toObject()["text"].toString().isEmpty());
    EXPECT_EQ(msg(6)["error"].toObject()["code"].toInt(),-32602);
    EXPECT_TRUE(msg(7)["result"].isObject());
    ASSERT_TRUE(map.open(QIODevice::ReadOnly));
    EXPECT_EQ(map.readAll(),source);
}
