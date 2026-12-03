#include "apps/desktop/ai_proposal.h"
#include "apps/desktop/assistant_build.h"
#include "apps/desktop/assistant_panel.h"
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QTextBrowser>
#include <QMenu>
#include <QToolButton>
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/explanation_view.h"
#include "apps/desktop/point_plan_view.h"
#include "apps/desktop/repair_history_view.h"
#include "apps/desktop/repair_view.h"
#include "core/map_core/source.h"
#include "services/ai/explanation.h"
#include "services/ai/https_profile.h"
#include "services/ai/repair.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSslKey>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

using namespace gams;
using namespace gams::ai;
namespace {
const QByteArray sample = "// PRIVATE_COMMENT\n{\"classname\" \"info_target\" \"origin\" \"10 20 30\"}\n"
                          "{\"classname\" \"info_target\" \"targetname\" \"UNSELECTED_SECRET\"}";
QByteArray compact(const QJsonObject& obj) { return QJsonDocument(obj).toJson(QJsonDocument::Compact); }
QJsonObject output(const MapDraft& draft, const QString& value = "10 20 38", int entity = 0) {
    return {{"reason", "Synthetic local response"},
            {"ops", QJsonArray{QJsonObject{{"op", "SetValue"},
                                           {"entityId", entity},
                                           {"pairId", QString::number(draft.pairId(0, 1))},
                                           {"expected", "10 20 30"},
                                           {"value", value}}}}};
}
QJsonObject completion(const QJsonObject& obj) {
    return {{"choices",
             QJsonArray{QJsonObject{{"finish_reason", "stop"},
                                    {"message", QJsonObject{{"role", "assistant"},
                                                            {"content", QString::fromUtf8(compact(obj))}}}}}}};
}
void respond(QTcpSocket* socket, const QByteArray& body, int code = 200, const QByteArray& extra = {}) {
    socket->write("HTTP/1.1 " + QByteArray::number(code) +
                  " Test\r\nContent-Type: application/json\r\n"
                  "Content-Length: " +
                  QByteArray::number(body.size()) + "\r\nConnection: close\r\n" + extra + "\r\n" + body);
    socket->disconnectFromHost();
}
class Endpoint {
  public:
    explicit Endpoint(QTcpServer* tls = nullptr) {
        auto* listener = tls ? tls : &server;
        listener->listen(QHostAddress::LocalHost, 0);
        QObject::connect(listener, &QTcpServer::pendingConnectionAvailable, &server, [this, listener] {
            while (listener->hasPendingConnections()) {
                auto* socket = listener->nextPendingConnection();
                last = socket;
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                auto read = [this, socket] {
                    auto data = socket->property("data").toByteArray() + socket->readAll();
                    socket->setProperty("data", data);
                    if (socket->property("handled").toBool())
                        return;
                    const auto split = data.indexOf("\r\n\r\n");
                    if (split < 0)
                        return;
                    qsizetype length = 0;
                    for (const auto& line : data.first(split).split('\n'))
                        if (line.toLower().startsWith("content-length:"))
                            length = line.mid(15).trimmed().toLongLong();
                    if (data.size() - split - 4 < length)
                        return;
                    socket->setProperty("handled", true);
                    ++calls;
                    headers = data.first(split);
                    body = data.mid(split + 4, length);
                    if (handler)
                        handler(socket);
                };
                QObject::connect(socket, &QTcpSocket::readyRead, &server, read);
                if (socket->bytesAvailable())
                    read();
            }
        });
    }
    QString url() const { return QString("http://127.0.0.1:%1/v1/chat/completions").arg(server.serverPort()); }
    LocalConfig config() const { return {url(), "synthetic-model", "Move the selected origin Z by 8."}; }
    QTcpServer server;
    QPointer<QTcpSocket> last;
    QByteArray body, headers;
    int calls{};
    std::function<void(QTcpSocket*)> handler;
};
struct Outcome {
    int calls{};
    bool success{};
    QString result;
    void observe(LocalRun& run) {
        run.finished = [this](bool ok, const QString& text) {
            ++calls;
            success = ok;
            result = text;
        };
    }
    bool wait() {
        return QTest::qWaitFor([this] { return calls != 0; }, 4000);
    }
};
void configure(AiProposalDialog& dialog, const Endpoint& endpoint) {
    dialog.findChild<QComboBox*>("aiProvider")->setCurrentIndex(1);
    dialog.findChild<QLineEdit*>("aiEndpoint")->setText(endpoint.url());
    dialog.findChild<QLineEdit*>("aiModel")->setText("synthetic-model");
    dialog.findChild<QPlainTextEdit*>("aiInstruction")->setPlainText(endpoint.config().instruction);
}
void configureTestTls(QSslServer& server, QSslCertificate& root) {
    QFile fixture(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/ai/loopback-test.pem"));
    ASSERT_TRUE(fixture.open(QIODevice::ReadOnly));
    const auto pem = fixture.readAll();
    const auto chain = QSslCertificate::fromData(pem);
    const auto key = QSslKey(pem, QSsl::Rsa);
    ASSERT_EQ(chain.size(), 2);
    ASSERT_FALSE(key.isNull());
    auto settings = server.sslConfiguration();
    settings.setLocalCertificateChain(chain);
    settings.setPeerVerifyMode(QSslSocket::VerifyNone); // The mock authenticates clients via Bearer.
    settings.setPrivateKey(key);
    server.setSslConfiguration(settings);
    root = chain.last();
}
struct TrustTestRoot {
    QSslConfiguration previous = QSslConfiguration::defaultConfiguration();
    explicit TrustTestRoot(const QSslCertificate& root) {
        auto client = previous;
        client.setCaCertificates({root});
        QSslConfiguration::setDefaultConfiguration(client);
    }
    ~TrustTestRoot() { QSslConfiguration::setDefaultConfiguration(previous); }
};
} // namespace
TEST(ChatGptAccount, BrowserLoginSessionChatLogoutAndCancellation) {
    using Mode = ChatGptRun::Mode;
    for (const auto& scenario : QStringList{"login","bad","signed-out","chat","logout","abort"}) {
        QTemporaryDir home;
        ASSERT_TRUE(home.isValid());
        ChatGptRun run(offlinePython(), {"-I",QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/ai/chatgpt_server.py"),scenario},home.path());
        int calls = 0, opened = 0;
        bool success = false;
        QString status;
        QJsonObject proposal;
        run.openLogin = [&](const QUrl& url) { ++opened; EXPECT_EQ(url.host(), "auth.openai.com"); return true; };
        run.finished = [&](bool ok, const QString& code, QJsonObject reply) {
            ++calls; success = ok; status = code; proposal = reply;
        };
        auto mode = Mode::Chat;
        if (scenario == "login" || scenario == "bad") mode = Mode::Login;
        if (scenario == "logout") mode = Mode::Logout;
        run.start(mode, {QJsonObject{{"content","Map assistant"}},QJsonObject{{"content","synthetic question"}}});
        if (scenario == "abort") QTimer::singleShot(100, &run, [&] { run.cancel(); });
        ASSERT_TRUE(QTest::qWaitFor([&] { return calls > 0; }, 5000));
        EXPECT_EQ(calls, 1);
        EXPECT_EQ(opened, scenario == "login" ? 1 : 0);
        if (scenario == "login") EXPECT_EQ(status,"SIGNED_IN");
        if (scenario == "logout") EXPECT_EQ(status,"SIGNED_OUT");
        if (scenario == "bad") EXPECT_EQ(status,"CHATGPT_BROWSER_FAILED");
        if (scenario == "signed-out") EXPECT_EQ(status,"CHATGPT_LOGIN_REQUIRED");
        if (scenario == "abort") EXPECT_EQ(status,"CANCELLED");
        if (scenario == "chat") EXPECT_EQ(proposal.value("reason").toString(),"Synthetic answer");
        EXPECT_EQ(success, scenario == "login" || scenario == "logout" || scenario == "chat");
    }
}
TEST(ChatGptAccount, ReportsRetryAndDistinguishesNetworkFailureFromAReply) {
    using Progress = ChatGptRun::Progress;
    const auto fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/ai/chatgpt_server.py");
    for (const auto& scenario : QStringList{"retry", "network-failure"}) {
        QTemporaryDir home;
        ChatGptRun run(offlinePython(), {"-I", fixture, scenario}, home.path());
        QList<Progress> stages;
        QString status;
        QJsonObject proposal;
        run.progress = [&](Progress stage, int attempts) {
            stages.append(stage);
            EXPECT_EQ(attempts, stage == Progress::Retrying ? 1 : 0);
        };
        run.finished = [&](bool ok, QString code, QJsonObject result) {
            EXPECT_EQ(ok, scenario == "retry");
            status = code;
            proposal = result;
        };
        run.start(ChatGptRun::Mode::Chat, {QJsonObject{{"content", "Map assistant"}},
                                            QJsonObject{{"content", "synthetic question"}}});
        ASSERT_TRUE(QTest::qWaitFor([&] { return !status.isEmpty(); }, 5000));
        EXPECT_EQ(stages, (QList<Progress>{Progress::StartingSession, Progress::AwaitingModel, Progress::Retrying}));
        EXPECT_EQ(status, scenario == "retry" ? "OK" : "CHATGPT_NETWORK_ERROR");
        EXPECT_EQ(proposal.isEmpty(), scenario == "network-failure");
    }
}
TEST(ChatGptAccount, ListsVisibleModelsAcrossPagesAndSendsChosenSlug) {
    QTemporaryDir home;
    const auto fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/ai/chatgpt_server.py");
    ChatGptRun list(offlinePython(), {"-I",fixture,"models"},home.path());
    QJsonArray models;
    list.finished = [&](bool ok, QString, QJsonObject result) {
        EXPECT_TRUE(ok);
        models = result.value("models").toArray();
    };
    list.start(ChatGptRun::Mode::Models);
    ASSERT_TRUE(QTest::qWaitFor([&]{ return !models.isEmpty(); },5000));
    ASSERT_EQ(models.size(), 2);
    EXPECT_EQ(models[0].toObject().value("displayName").toString(), "Model A");
    const auto slug = models[1].toObject().value("model").toString();
    EXPECT_EQ(slug, "synthetic-b");
    ChatGptRun chat(offlinePython(), {"-I",fixture,"selected"},home.path());
    bool replied = false;
    chat.finished = [&](bool ok, QString, QJsonObject result) { replied = ok && result.value("action") == "explain"; };
    chat.start(ChatGptRun::Mode::Chat, {QJsonObject{{"content","Map assistant"}},QJsonObject{{"content","synthetic question"}}},slug);
    EXPECT_TRUE(QTest::qWaitFor([&]{ return replied; },5000));
}
TEST(AssistantBuild, HttpsRequestPreviewsAppliesOnceAndRejectsChangedSelection) {
    QSslServer server;
    QSslCertificate root;
    ASSERT_NO_FATAL_FAILURE(configureTestTls(server, root));
    TrustTestRoot trust(root);
    Endpoint endpoint(&server);
    MapDraft draft(MapDocument::parse("// PRIVATE_MAP_COMMENT\n{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,0}, {96,64,48}, "GRID"));
    auto brush = BrushScene::build(draft).brushes.first();
    bool selected = true;
    int refreshes = 0;
    AssistantPanel page([] { return QString("synthetic map"); }, [] {}, nullptr);
    page.buildContext = [&] {
        return AssistantBuildContext{&draft, selected ? std::optional(brush) : std::nullopt, "GRID"};
    };
    page.draftChanged = [&] { ++refreshes; };
    QTimer::singleShot(0, &page, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto* choice = dialog->findChild<QComboBox*>("assistantProviderChoice");
        choice->setCurrentIndex(choice->findData("deepseek"));
        auto* url = dialog->findChild<QLineEdit*>("assistantBuildEndpoint");
        EXPECT_EQ(url->text(), "https://api.deepseek.com/chat/completions");
        url->setText(QString("https://localhost:%1/v1/chat/completions").arg(server.serverPort()));
        dialog->findChild<QLineEdit*>("assistantBuildModel")->setText("test-model");
        auto* key = dialog->findChild<QLineEdit*>("assistantBuildKey");
        EXPECT_EQ(key->echoMode(), QLineEdit::Password);
        key->setText("synthetic-key");
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    page.findChild<QPushButton*>("assistantProvider")->click();
    auto* picker = page.findChild<QComboBox*>("assistantModelPicker");
    ASSERT_TRUE(picker);
    QTimer::singleShot(0, &page, [] {
        auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->setTextValue("synthetic-alternate");
        dialog->accept();
    });
    picker->activated(picker->count() - 1);
    EXPECT_EQ(picker->currentData().toString(), "synthetic-alternate");
    auto* input = page.findChild<QPlainTextEdit*>("assistantInput");
    auto* apply = page.findChild<QPushButton*>("assistantBuildApply");
    auto* result = page.findChild<QTextBrowser*>("assistantTranscript");
    auto send = [&](const QString& s) { input->setPlainText(s); QTest::keyClick(input, Qt::Key_Return); };
    const QString question = "Make the selection a ramp rising +X.";
    endpoint.handler = [](QTcpSocket* socket) {
        respond(socket, compact(completion({{"action","ramp"}, {"rise","+X"}, {"reason","Synthetic slope"}})));
    };
    const auto original = draft.document().originalBytes();
    EXPECT_EQ(endpoint.calls, 0);
    send(question);
    ASSERT_TRUE(QTest::qWaitFor([&] { return apply->isEnabled(); }, 4000));
    ASSERT_TRUE(apply->isEnabled()) << result->toPlainText().toStdString();
    EXPECT_TRUE(endpoint.headers.contains("Bearer synthetic-key"));
    EXPECT_FALSE(endpoint.body.contains("synthetic-key") || endpoint.body.contains("PRIVATE_MAP_COMMENT"));
    EXPECT_EQ(QJsonDocument::fromJson(endpoint.body).object().value("model").toString(), "synthetic-alternate");
    EXPECT_TRUE(endpoint.body.contains("tutorialReferences") && endpoint.body.contains("selection"));
    EXPECT_EQ(draft.document().originalBytes(), original);
    selected = false;
    apply->click();
    EXPECT_EQ(draft.document().originalBytes(), original);
    EXPECT_EQ(refreshes, 0);
    selected = true;
    send(question);
    ASSERT_TRUE(QTest::qWaitFor([&] { return apply->isEnabled(); }, 4000));
    apply->click();
    EXPECT_EQ(refreshes, 1);
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_FALSE(BrushScene::build(draft).brushes.first().axisAlignedBox);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), original);
    endpoint.handler = [](QTcpSocket* socket) {
        respond(socket, compact(completion({{"action","explain"}, {"reason","Inspect the sealing walls."}})));
    };
    page.buildContext = [] { return AssistantBuildContext{}; };
    send("How do I find a leak?");
    ASSERT_TRUE(QTest::qWaitFor([&] { return result->toPlainText().contains("Inspect the sealing walls."); }, 4000));
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_TRUE(endpoint.body.contains("Synthetic slope"));
    page.findChild<QToolButton*>("assistantNewChat")->click();
    EXPECT_TRUE(picker->currentData().toString().isEmpty());
    send("What about lights?");
    ASSERT_TRUE(QTest::qWaitFor([&] { return result->toPlainText().contains("Inspect the sealing walls."); }, 4000));
    EXPECT_FALSE(endpoint.body.contains("How do I find a leak?"));
    page.buildContext = [&] { return AssistantBuildContext{&draft, brush, "GRID"}; };
    endpoint.handler = [](QTcpSocket* socket) {
        respond(socket, compact(completion({{"action","create"}, {"shape","house"}, {"reason","Synthetic house"},
                                            {"low", QJsonArray{0,0,48}}, {"high", QJsonArray{384,256,240}}})));
    };
    send(QStringLiteral("生成一个房子"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return apply->isEnabled(); }, 4000));
    EXPECT_TRUE(endpoint.body.contains("arched_bridge") && endpoint.body.contains("shape house"));
    EXPECT_EQ(draft.document().originalBytes(), original);
    apply->click();
    EXPECT_EQ(BrushScene::build(draft).brushes.size(), 9);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), original);
    page.findChild<QCheckBox*>("assistantDirectBuild")->setChecked(true);
    QJsonObject slab{{"shape","block"}, {"axis",2}, {"low",QJsonArray{0,0,48}}, {"high",QJsonArray{256,256,64}}};
    QJsonObject arch{{"shape","arch"}, {"axis",1}, {"low",QJsonArray{128,64,64}}, {"high",QJsonArray{256,80,256}}};
    QJsonObject spawn{{"kind","info_player_start"}, {"origin",QJsonArray{48,48,104}}};
    endpoint.handler = [=](QTcpSocket* socket) {
        respond(socket, compact(completion({{"action","compose"},{"parts",QJsonArray{slab,arch}},
            {"points",QJsonArray{spawn}},{"reason","Synthetic gallery"}})));
    };
    send(QStringLiteral("直接构建一张奇异空间地图"));
    ASSERT_TRUE(QTest::qWaitFor([&] { return draft.document().entities().size() == 2; }, 4000));
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_TRUE(endpoint.body.contains("compose"));
    EXPECT_EQ(BrushScene::build(draft).brushes.size(), 14);
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1),"classname"), "info_player_start");
    const auto built = draft.document().originalBytes();
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), original);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(draft.document().originalBytes(), built);
}
TEST(AssistantBuild, RestoredProviderRepliesToOriginalChatAndCanBeStopped) {
    QSslServer server;
    QSslCertificate root;
    ASSERT_NO_FATAL_FAILURE(configureTestTls(server, root));
    TrustTestRoot trust(root);
    Endpoint endpoint(&server);
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    LocalConfig config{QString("https://localhost:%1/v1/chat/completions").arg(server.serverPort()), "test-model", {}};
    config.service = ModelService::HttpsApi;
    config.apiKey = "fixture-only";
    ASSERT_TRUE(saveHttpsProfile(settings, config));
    settings.setValue("ai/chatProfile", legacyProfileId);
    AssistantPanel panel([] { return QString("no map"); }, [] {}, nullptr);
    auto* input = panel.findChild<QPlainTextEdit*>("assistantInput");
    auto* result = panel.findChild<QTextBrowser*>("assistantTranscript");
    auto* history = panel.findChild<QToolButton*>("assistantHistory")->menu();
    input->setPlainText("First question");
    QTest::keyClick(input, Qt::Key_Return);
    ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 4000));
    panel.findChild<QToolButton*>("assistantNewChat")->click();
    input->setPlainText("Unsent new draft");
    respond(endpoint.last, compact(completion({{"action","explain"},{"reason","Original chat reply"}})));
    ASSERT_TRUE(QTest::qWaitFor([&] { return panel.findChild<QPushButton*>("assistantProvider")->isEnabled(); }, 4000));
    EXPECT_TRUE(result->toPlainText().isEmpty());
    EXPECT_EQ(input->toPlainText(), "Unsent new draft");
    QMetaObject::invokeMethod(history, "aboutToShow", Qt::DirectConnection);
    ASSERT_EQ(history->actions().size(), 2);
    history->actions().last()->trigger();
    EXPECT_TRUE(result->toPlainText().contains("Original chat reply"));
    input->setPlainText("Second question");
    QTest::keyClick(input, Qt::Key_Return);
    ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 2; }, 4000));
    panel.findChild<QPushButton*>("assistantStop")->click();
    EXPECT_TRUE(result->toPlainText().contains("已停止"));
    EXPECT_FALSE(panel.findChild<QPushButton*>("assistantBuildApply")->isEnabled());
}
TEST(AssistantBuild, ValidatesPrimitiveBeforeChangingDraft) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    AssistantBuildContext context{&draft, {}, "GRID"};
    QJsonObject plan{{"action","create"}, {"shape","block"}, {"low",QJsonArray{0,0,0}},
                     {"high",QJsonArray{128,128,32}}, {"reason","Platform"}};
    for (const auto* shape : {"block","wedge","cylinder","arch"}) {
        plan["shape"] = shape;
        auto preview = previewAssistantBuild(context, plan);
        ASSERT_TRUE(preview) << preview.error().message.toStdString();
        EXPECT_TRUE(draft.document().entities().first().brushes.isEmpty());
        ASSERT_TRUE(preview.value().apply(draft));
        EXPECT_FALSE(draft.document().entities().first().brushes.isEmpty());
        ASSERT_TRUE(draft.undo());
    }
    plan["high"] = QJsonArray{-1, 128, 128};
    EXPECT_FALSE(previewAssistantBuild(context, plan));
    plan["high"] = QJsonArray{"64", 128, 128};
    EXPECT_FALSE(previewAssistantBuild(context, plan));
    EXPECT_FALSE(previewAssistantBuild(context, {{"action","ramp"}, {"rise","+X"}, {"reason","test"}}));
    EXPECT_FALSE(previewAssistantBuild(context, {{"action","other"}, {"reason","test"}}));
}
TEST(AssistantBuild, InvalidLayoutOrObstructedSpawnLeavesEveryBrushUntouched) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    AssistantBuildContext context{&draft, {}, "GRID"};
    QJsonObject block{{"shape","block"}, {"axis",2}, {"low",QJsonArray{0,0,0}}, {"high",QJsonArray{96,96,96}}};
    QJsonObject spawn{{"kind","info_player_start"},{"origin",QJsonArray{32,32,32}}};
    QJsonObject plan{{"action","compose"}, {"reason","Test"}, {"parts",QJsonArray{block}}, {"points",QJsonArray{spawn}}};
    EXPECT_FALSE(previewAssistantBuild(context, plan));
    plan["points"] = QJsonArray{};
    auto preview = previewAssistantBuild(context, plan);
    ASSERT_TRUE(preview);
    auto broken = block;
    broken["high"] = QJsonArray{-1,0,0};
    plan["parts"] = QJsonArray{block, broken};
    EXPECT_FALSE(previewAssistantBuild(context, plan));
    QJsonArray many;
    for (int i = 0; i < 49; ++i) many.append(block);
    plan["parts"] = many;
    EXPECT_FALSE(previewAssistantBuild(context, plan));
    EXPECT_EQ(draft.revision(), 0);
    ASSERT_TRUE(preview.value().apply(draft));
    EXPECT_EQ(draft.revision(), 1);
    EXPECT_EQ(BrushScene::build(draft).brushes.size(), 1);
}
TEST(AssistantBuild, StructuresHaveUsableOpeningsAndCommitAsOneEdit) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,-16}, {512,256,0}, "GRID"));
    const auto original = draft.document().originalBytes();
    AssistantBuildContext context{&draft, BrushScene::build(draft).brushes.first(), "GRID"};
    for (const QString shape : {"house", "arched_bridge"}) {
        const bool house = shape == "house";
        QJsonObject plan{{"action","create"}, {"shape",shape}, {"reason","Test"},
                         {"low", QJsonArray{0,0,0}}, {"high", house ? QJsonArray{384,256,192} : QJsonArray{96,512,64}}};
        auto preview = previewAssistantBuild(context, plan);
        ASSERT_TRUE(preview) << preview.error().message.toStdString();
        EXPECT_EQ(draft.document().originalBytes(), original);
        ASSERT_TRUE(preview.value().apply(draft));
        auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(), 1 + (house ? 8 : 12));
        if (house) {
            // A standing hull can pass through the front doorway and into the interior.
            for (const auto& brush : scene.brushes) {
                EXPECT_FALSE(brush.overlapsWalker({192,8,64}));
                EXPECT_FALSE(brush.overlapsWalker({192,128,64}));
            }
            plan["high"] = QJsonArray{96,96,96};
            EXPECT_FALSE(previewAssistantBuild(context, plan));
        } else {
            for (int i = 1; i < scene.brushes.size(); ++i) {
                const auto& brush = scene.brushes[i];
                EXPECT_EQ(brush.faces.size(), 6);
                EXPECT_NEAR(brush.low.x(), 0, .01);
                EXPECT_NEAR(brush.high.x(), 96, .01);
                if (i > 1) EXPECT_NEAR(brush.low.y(), scene.brushes[i-1].high.y(), .01);
            }
            EXPECT_NEAR(scene.brushes[6].high.z(), 64, .01);
            EXPECT_NEAR(scene.brushes.last().low.z(), 0, .01);
        }
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), original);
    }
}
TEST(AssistantBuild, AllFourSlopesPutTheHighEdgeOnTheRequestedSide) {
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({-64,-32,16}, {128,96,80}, "GRID"));
    for (const QString direction : {"+X", "-X", "+Y", "-Y"}) {
        AssistantBuildContext context{&draft, BrushScene::build(draft).brushes.first(), "GRID"};
        const auto plan = previewAssistantBuild(context, {{"action","ramp"}, {"rise",direction}, {"reason","Slope"}});
        ASSERT_TRUE(plan);
        ASSERT_TRUE(plan.value().apply(draft));
        const int axis = direction.endsWith('X') ? 0 : 1;
        const auto expected = direction.startsWith('+') ? context.brush->high[axis] : context.brush->low[axis];
        const auto result = BrushScene::build(draft).brushes.first();
        int upperCorners = 0;
        for (auto vertex : brushCorners(result)) {
            if (qAbs(vertex.z() - 80) > .01f) continue;
            ++upperCorners;
            EXPECT_NEAR(vertex[axis], expected, .01f);
        }
        EXPECT_EQ(upperCorners, 2);
        ASSERT_TRUE(draft.undo());
    }
}
TEST(HttpsProvider, RequiresExplicitHttpsAndBearerKeyAndNeverIncludesKeyInPreview) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    LocalConfig config{"https://example.test/api/v1/chat/completions", "synthetic-model", "Move Z by 8."};
    EXPECT_FALSE(prepareLocalRequest(broker, config).problem.isEmpty());
    config.service = ModelService::HttpsApi;
    EXPECT_EQ(prepareLocalRequest(broker, config).problem, "INVALID_API_KEY");
    config.apiKey = "key\r\nCookie: invalid";
    EXPECT_EQ(prepareLocalRequest(broker, config).problem, "INVALID_API_KEY");
    config.apiKey = "synthetic-only-token";
    const auto preview = prepareLocalRequest(broker, config);
    ASSERT_TRUE(preview.problem.isEmpty());
    EXPECT_FALSE(preview.body.contains(config.apiKey.toUtf8()));
    EXPECT_FALSE(preview.body.contains("UNSELECTED_SECRET"));
    config.task = LocalTask::ExplainFindings;
    EXPECT_FALSE(prepareLocalRequest(broker, config).problem.isEmpty());
    config.task = LocalTask::Proposal;
    for (const auto* address :
         {"http://example.test/v1/chat/completions", "https://user:pass@example.test/v1/chat/completions",
          "https://example.test/v1/chat/completions?key=x", "https://example.test/v1/chat/completions#tag",
          "https://example.test/v1/../chat/completions", "https://example.test:65536/v1/chat/completions",
          "https://example.test/v1/responses"}) {
        config.endpoint = address;
        EXPECT_EQ(prepareLocalRequest(broker, config).problem, "INVALID_HTTPS_ENDPOINT") << address;
    }
}

TEST(HttpsProvider, DesktopClearsConsentAndDoesNotReuseKeyAcrossDestinations) {
    MapDraft draft(MapDocument::parse(sample).value());
    AiProposalDialog dialog(draft, {0});
    dialog.show();
    auto* provider = dialog.findChild<QComboBox*>("aiProvider");
    auto* key = dialog.findChild<QLineEdit*>("aiApiKey");
    auto* url = dialog.findChild<QLineEdit*>("aiApiEndpoint");
    auto* share = dialog.findChild<QCheckBox*>("aiShare");
    auto* generate = dialog.findChild<QPushButton*>("aiGenerate");
    EXPECT_FALSE(key->isVisible());
    provider->setCurrentIndex(2);
    ASSERT_TRUE(key->isVisible());
    EXPECT_EQ(key->echoMode(), QLineEdit::Password);
    url->setText("https://example.test/v1/chat/completions");
    dialog.findChild<QLineEdit*>("aiModel")->setText("synthetic-model");
    dialog.findChild<QPlainTextEdit*>("aiInstruction")->setPlainText("Move Z by 8.");
    EXPECT_FALSE(share->isEnabled());
    key->setText("test-only-key");
    ASSERT_TRUE(share->isEnabled());
    EXPECT_FALSE(generate->isEnabled());
    share->setChecked(true);
    ASSERT_TRUE(generate->isEnabled());
    key->setText("changed-key");
    EXPECT_FALSE(share->isChecked());
    EXPECT_FALSE(generate->isEnabled());
    EXPECT_FALSE(dialog.findChild<QPlainTextEdit*>("aiRequest")->toPlainText().contains(key->text()));
    share->setChecked(true);
    url->setText("https://other.test/v1/chat/completions");
    EXPECT_TRUE(key->text().isEmpty());
    EXPECT_FALSE(generate->isEnabled());
    key->setText("another-key");
    provider->setCurrentIndex(1);
    EXPECT_FALSE(key->isVisible());
    EXPECT_TRUE(key->text().isEmpty());
    EXPECT_FALSE(generate->isEnabled());
    EXPECT_EQ(draft.revision(), 0);
}

TEST(HttpsProvider, LoopbackTlsAuthenticatesAndReturnsOnlyAReviewableProposal) {
    QString serverError;
    QSslServer server;
    QSslCertificate root;
    ASSERT_NO_FATAL_FAILURE(configureTestTls(server, root));
    QObject::connect(
        &server, &QSslServer::errorOccurred, &server,
        [&](QSslSocket* socket, QAbstractSocket::SocketError) { serverError = socket->errorString(); });
    Endpoint endpoint(&server);
    ASSERT_TRUE(server.isListening());
    MapDraft draft(MapDocument::parse(sample).value());
    endpoint.handler = [&](QTcpSocket* socket) { respond(socket, compact(completion(output(draft)))); };
    auto config = endpoint.config();
    config.endpoint = QString("https://localhost:%1/v1/chat/completions").arg(server.serverPort());
    config.service = ModelService::HttpsApi;
    config.apiKey = "test-token";
    {
        Broker broker(draft, {0});
        LocalRun run(broker, config);
        Outcome out;
        out.observe(run);
        run.start(false);
        EXPECT_EQ(out.result, "SHARING_NOT_AUTHORIZED");
        EXPECT_EQ(endpoint.calls, 0);
    }
    {
        Broker broker(draft, {0});
        LocalRun run(broker, config);
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_EQ(out.result, "TLS_HANDSHAKE_FAILED");
        EXPECT_EQ(endpoint.calls, 0);
    }
    TrustTestRoot trust(root);
    Broker broker(draft, {0});
    LocalRun run(broker, config);
    Outcome out;
    out.observe(run);
    run.start(true);
    ASSERT_TRUE(out.wait());
    ASSERT_TRUE(out.success) << out.result.toStdString() << " / " << serverError.toStdString() << " / "
                             << QSslSocket::activeBackend().toStdString();
    EXPECT_EQ(endpoint.calls, 1);
    QByteArray authorization;
    for (const auto& line : endpoint.headers.split('\n'))
        if (line.toLower().startsWith("authorization:"))
            authorization = line.mid(sizeof("Authorization:") - 1).trimmed();
    EXPECT_EQ(authorization, "Bearer test-token");
    EXPECT_EQ(endpoint.body, run.request().body);
    const auto proposal = broker.proposal(out.result).value("result").toObject();
    EXPECT_EQ(proposal.value("evidenceKind"), "https_api_proposal");
    EXPECT_FALSE(compact(proposal).contains("test-token"));
    EXPECT_EQ(draft.revision(), 0);
    ASSERT_TRUE(broker.commitReviewed(out.result, proposal.value("diffDigest").toString()).contains("result"));
    EXPECT_EQ(draft.firstValue(0, "origin"), "10 20 38");
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), sample);
    Endpoint target;
    const QMap<int, QString> errors{{307, "REDIRECT_REJECTED"}, {401, "API_ACCESS_DENIED"},
                                    {403, "API_ACCESS_DENIED"}, {429, "API_RATE_LIMITED"}};
    for (auto it = errors.cbegin(); it != errors.cend(); ++it) {
        endpoint.handler = [&target, code = it.key()](QTcpSocket* socket) {
            respond(socket, "{}", code, "Location: " + target.url().toUtf8() + "\r\n");
        };
        Broker rejected(draft, {0});
        LocalRun denied(rejected, config);
        Outcome failure;
        failure.observe(denied);
        denied.start(true);
        ASSERT_TRUE(failure.wait());
        EXPECT_EQ(failure.result, it.value());
        EXPECT_FALSE(failure.success);
        EXPECT_FALSE(rejected.valid());
        EXPECT_EQ(target.calls, 0);
    }
}

TEST(HttpsProvider, TestConnectionChecksModelWithoutSharingDraftAndAllowsRetry) {
    QSslServer server;
    QSslCertificate root;
    ASSERT_NO_FATAL_FAILURE(configureTestTls(server, root));
    TrustTestRoot trust(root);
    Endpoint endpoint(&server);
    ASSERT_TRUE(server.isListening());
    MapDraft draft(MapDocument::parse(sample).value());
    AiProposalDialog dialog(draft, {0});
    dialog.show();
    auto* button = dialog.findChild<QPushButton*>("aiTestConnection");
    auto* result = dialog.findChild<QLabel*>("aiConnectionResult");
    auto* provider = dialog.findChild<QComboBox*>("aiProvider");
    auto* model = dialog.findChild<QLineEdit*>("aiModel");
    auto* task = dialog.findChild<QPlainTextEdit*>("aiInstruction");
    auto* share = dialog.findChild<QCheckBox*>("aiShare");
    auto* generate = dialog.findChild<QPushButton*>("aiGenerate");
    EXPECT_FALSE(button->isVisible());
    provider->setCurrentIndex(1);
    EXPECT_FALSE(button->isVisible());
    provider->setCurrentIndex(2);
    ASSERT_TRUE(button->isVisible());
    dialog.findChild<QLineEdit*>("aiApiEndpoint")->setText(
        QString("https://localhost:%1/v1/chat/completions").arg(server.serverPort()));
    model->setText("test-model");
    EXPECT_FALSE(button->isEnabled());
    dialog.findChild<QLineEdit*>("aiApiKey")->setText("synthetic-token");
    ASSERT_TRUE(button->isEnabled());
    EXPECT_TRUE(task->toPlainText().isEmpty());
    EXPECT_EQ(endpoint.calls, 0);
    endpoint.handler = [](QTcpSocket* socket) { respond(socket, "{}", 401); };
    button->click();
    EXPECT_FALSE(button->isEnabled());
    ASSERT_TRUE(QTest::qWaitFor([&] { return button->isEnabled(); }, 4000));
    EXPECT_TRUE(result->text().contains("API Key"));
    EXPECT_EQ(endpoint.calls, 1);
    task->setPlainText("PRIVATE_TASK");
    endpoint.handler = [](QTcpSocket* socket) { respond(socket, compact(completion({{"ok", true}}))); };
    button->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return button->isEnabled(); }, 4000));
    EXPECT_TRUE(result->text().contains("连接成功"));
    EXPECT_EQ(endpoint.calls, 2);
    const auto body = QJsonDocument::fromJson(endpoint.body).object();
    EXPECT_EQ(body.value("model"), "test-model");
    EXPECT_EQ(body.value("response_format").toObject().value("type"), "json_object");
    EXPECT_TRUE(endpoint.headers.toLower().contains("authorization: bearer synthetic-token"));
    for (const auto* secret : {"PRIVATE_TASK", "info_target", "PRIVATE_COMMENT", "synthetic-token",
                               "UNSELECTED_SECRET", "selection", "checks"})
        EXPECT_FALSE(endpoint.body.contains(secret)) << secret;
    EXPECT_FALSE(share->isChecked());
    EXPECT_FALSE(generate->isEnabled());
    EXPECT_EQ(draft.revision(), 0);
    model->setText("another-model");
    EXPECT_FALSE(result->text().contains("连接成功"));
    endpoint.handler = [](QTcpSocket* socket) { respond(socket, compact(completion({{"ok", false}}))); };
    button->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return button->isEnabled(); }, 4000));
    EXPECT_TRUE(result->text().contains("未返回预期"));
    endpoint.handler = {};
    button->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 4; }, 4000));
    model->setText("new-model");
    EXPECT_TRUE(button->isEnabled());
    EXPECT_FALSE(result->text().contains("正在等待"));
    endpoint.handler = [&](QTcpSocket* socket) { respond(socket, compact(completion(output(draft)))); };
    share->setChecked(true);
    generate->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return dialog.findChild<QPushButton*>("aiApply")->isEnabled(); }, 4000));
    EXPECT_EQ(endpoint.calls, 5);
    EXPECT_EQ(draft.revision(), 0);
}

TEST(HttpsProvider, TestConnectionTimesOutOnceAndRejectsPlainHttp) {
    QSslServer server;
    QSslCertificate root;
    ASSERT_NO_FATAL_FAILURE(configureTestTls(server, root));
    TrustTestRoot trust(root);
    Endpoint endpoint(&server);
    auto config = endpoint.config();
    config.instruction.clear();
    config.apiKey = "synthetic-token";
    config.service = ModelService::HttpsApi;
    EXPECT_FALSE(prepareConnectionTest(config).problem.isEmpty());
    config.endpoint = QString("https://localhost:%1/v1/chat/completions").arg(server.serverPort());
    LocalRun run(config);
    Outcome out;
    out.observe(run);
    run.start(true, 150);
    ASSERT_TRUE(out.wait());
    EXPECT_FALSE(out.success);
    EXPECT_EQ(out.result, "TIMEOUT");
    run.cancel();
    EXPECT_EQ(out.calls, 1);
}

#ifdef Q_OS_WIN
TEST(HttpsProvider, NamedProfileMetadataAndSecretsRoundTripIndependently) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto path = dir.filePath("profiles.ini");
    const QString idA = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString idB = QUuid::createUuid().toString(QUuid::WithoutBraces);
    LocalConfig config{"https://example.test/v1/chat/completions", "synthetic-model", "PRIVATE_TASK"};
    config.service = ModelService::HttpsApi;
    config.apiKey = "synthetic-only-token-a";
    {
        QSettings prefs(path, QSettings::IniFormat);
        ASSERT_TRUE(saveHttpsProfile(prefs, config, idA, "Studio"));
        EXPECT_FALSE(saveHttpsProfile(prefs, config, idB, " studio "));
        EXPECT_FALSE(saveHttpsProfile(prefs, config, idB, "   "));
        EXPECT_FALSE(clearHttpsProfile(prefs, "../"));
        config.apiKey = "synthetic-only-token-b";
        ASSERT_TRUE(saveHttpsProfile(prefs, config, idB, "个人 / 日常"));
    }
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    for (const auto* value : {"example.test", "synthetic-only-token", "synthetic-model", "PRIVATE_TASK"})
        EXPECT_FALSE(bytes.contains(value));
    file.close();
    QSettings reopened(path, QSettings::IniFormat);
    EXPECT_EQ(httpsProfiles(reopened).size(), 2);
    const auto a = loadHttpsProfile(reopened, idA);
    const auto b = loadHttpsProfile(reopened, idB);
    ASSERT_TRUE(a && b);
    EXPECT_TRUE(a.value().apiKey == "synthetic-only-token-a");
    EXPECT_TRUE(b.value().apiKey == "synthetic-only-token-b");
    EXPECT_TRUE(a.value().instruction.isEmpty() && b.value().instruction.isEmpty());
    ASSERT_TRUE(clearHttpsProfile(reopened, idA));
    EXPECT_TRUE(loadHttpsProfile(reopened, idB));
    EXPECT_FALSE(loadHttpsProfile(reopened, idA));
}

TEST(HttpsProvider, NamedProfilesSwitchCredentialsRememberSelectionAndRemoveOnlyOne) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    ASSERT_TRUE(httpsProfiles(prefs).isEmpty());
    struct Cleanup {
        QSettings& prefs;
        ~Cleanup() {
            for (const auto& item : httpsProfiles(prefs))
                clearHttpsProfile(prefs, item.id);
        }
    } cleanup{prefs};
    QSslServer serverA, serverB;
    QSslCertificate root;
    ASSERT_NO_FATAL_FAILURE(configureTestTls(serverA, root));
    ASSERT_NO_FATAL_FAILURE(configureTestTls(serverB, root));
    TrustTestRoot trust(root);
    Endpoint first(&serverA), second(&serverB);
    const auto url = [](QSslServer& server) {
        return QString("https://localhost:%1/v1/chat/completions").arg(server.serverPort());
    };
    LocalConfig old{url(serverA), "model-a", {}};
    old.service = ModelService::HttpsApi;
    old.apiKey = "synthetic-key-a";
    ASSERT_TRUE(saveHttpsProfile(prefs, old));
    ASSERT_EQ(prefs.value(httpsProfileKey).typeId(), QMetaType::QByteArray);
    first.handler = second.handler = [](QTcpSocket* socket) { respond(socket, compact(completion({{"ok", true}}))); };
    MapDraft draft(MapDocument::parse(sample).value());
    QString secondId;
    {
        AiProposalDialog dialog(draft, {0});
        auto* list = dialog.findChild<QComboBox*>("aiProfiles");
        auto* name = dialog.findChild<QLineEdit*>("aiProfileName");
        auto* address = dialog.findChild<QLineEdit*>("aiApiEndpoint");
        auto* model = dialog.findChild<QLineEdit*>("aiModel");
        auto* key = dialog.findChild<QLineEdit*>("aiApiKey");
        auto* test = dialog.findChild<QPushButton*>("aiTestConnection");
        auto* save = dialog.findChild<QPushButton*>("aiSaveConfig");
        auto* share = dialog.findChild<QCheckBox*>("aiShare");
        ASSERT_EQ(list->currentText(), "默认配置");
        EXPECT_TRUE(key->text() == old.apiKey);
        list->setCurrentIndex(0);
        EXPECT_TRUE(key->text().isEmpty());
        EXPECT_TRUE(model->text().isEmpty());
        name->setText("默认配置");
        address->setText(url(serverB));
        model->setText("model-b");
        key->setText("synthetic-key-b");
        EXPECT_FALSE(save->isEnabled());
        test->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return save->isEnabled(); }, 4000));
        save->click();
        EXPECT_EQ(httpsProfiles(prefs).size(), 1);
        EXPECT_TRUE(dialog.findChild<QLabel*>("aiConnectionResult")->text().contains("同名"));
        name->setText("团队 B / 备用");
        save->click();
        ASSERT_EQ(list->count(), 3);
        ASSERT_EQ(list->currentText(), "团队 B / 备用");
        secondId = list->currentData().toString();
        EXPECT_TRUE(second.headers.toLower().contains("authorization: bearer synthetic-key-b"));
        dialog.findChild<QPlainTextEdit*>("aiInstruction")->setPlainText("synthetic");
        share->setChecked(true);
        list->setCurrentIndex(list->findData(legacyProfileId));
        EXPECT_FALSE(share->isChecked());
        EXPECT_EQ(address->text(), old.endpoint);
        EXPECT_EQ(model->text(), old.model);
        EXPECT_TRUE(key->text() == old.apiKey);
        EXPECT_EQ(first.calls, 0);
        test->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return save->isEnabled(); }, 4000));
        name->setText("工作 A");
        save->click();
        EXPECT_TRUE(first.headers.toLower().contains("authorization: bearer synthetic-key-a"));
        ASSERT_EQ(list->currentText(), "工作 A");
        ASSERT_EQ(list->count(), 3);
        list->setCurrentIndex(list->findData(secondId));
        EXPECT_FALSE(save->isEnabled());
        EXPECT_EQ(address->text(), url(serverB));
        EXPECT_EQ(model->text(), "model-b");
        EXPECT_TRUE(key->text() == "synthetic-key-b");
    }
    AiProposalDialog reopened(draft, {0});
    auto* list = reopened.findChild<QComboBox*>("aiProfiles");
    ASSERT_EQ(list->currentData().toString(), secondId);
    QTimer::singleShot(0, &reopened, [&] {
        auto* question = reopened.findChild<QMessageBox*>();
        ASSERT_NE(question, nullptr);
        EXPECT_TRUE(question->text().contains("团队 B / 备用"));
        for (auto* button : question->buttons()) {
            if (question->buttonRole(button) == QMessageBox::DestructiveRole) {
                button->click();
                return;
            }
        }
        question->reject();
        ADD_FAILURE() << "Missing delete confirmation";
    });
    reopened.findChild<QPushButton*>("aiClearConfig")->click();
    EXPECT_EQ(list->findData(secondId), -1);
    ASSERT_EQ(httpsProfiles(prefs).size(), 1);
    AiProposalDialog afterDelete(draft, {0});
    EXPECT_EQ(afterDelete.findChild<QComboBox*>("aiProfiles")->currentText(), "工作 A");
    EXPECT_TRUE(afterDelete.findChild<QLineEdit*>("aiApiKey")->text() == old.apiKey);
    EXPECT_EQ(first.calls, 1);
    EXPECT_EQ(second.calls, 1);
}

TEST(HttpsProvider, ClearRequiresConfirmationAndNextDialogStartsEmpty) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    ASSERT_FALSE(prefs.contains(httpsProfileKey)); // Test runner uses an isolated temporary settings directory.
    LocalConfig config{"https://example.test/v1/chat/completions", "synthetic-model", {}};
    config.service = ModelService::HttpsApi;
    config.apiKey = "synthetic-clear-test-key";
    ASSERT_TRUE(saveHttpsProfile(prefs, config));
    const auto saved = prefs.value(httpsProfileKey);
    MapDraft draft(MapDocument::parse(sample).value());
    {
        AiProposalDialog dialog(draft, {0});
        dialog.show();
        auto* clear = dialog.findChild<QPushButton*>("aiClearConfig");
        ASSERT_TRUE(clear && clear->isEnabled());
        auto* address = dialog.findChild<QLineEdit*>("aiApiEndpoint");
        auto* model = dialog.findChild<QLineEdit*>("aiModel");
        auto* key = dialog.findChild<QLineEdit*>("aiApiKey");
        auto answer = [&](QMessageBox::ButtonRole role) {
            QTimer::singleShot(0, &dialog, [&, role] {
                auto* question = dialog.findChild<QMessageBox*>();
                ASSERT_NE(question, nullptr);
                EXPECT_EQ(question->buttonRole(question->defaultButton()), QMessageBox::RejectRole);
                for (auto* choice : question->buttons()) {
                    if (question->buttonRole(choice) == role) {
                        choice->click();
                        return;
                    }
                }
                question->reject();
                ADD_FAILURE() << "Missing confirmation choice";
            });
            clear->click();
        };
        answer(QMessageBox::RejectRole);
        EXPECT_EQ(prefs.value(httpsProfileKey), saved);
        EXPECT_EQ(address->text(), config.endpoint);
        EXPECT_EQ(model->text(), config.model);
        EXPECT_TRUE(key->text() == config.apiKey);
        dialog.findChild<QPlainTextEdit*>("aiInstruction")->setPlainText("synthetic task");
        dialog.findChild<QCheckBox*>("aiShare")->setChecked(true);
        answer(QMessageBox::DestructiveRole);
        EXPECT_FALSE(prefs.contains(httpsProfileKey));
        EXPECT_TRUE(address->text().isEmpty());
        EXPECT_TRUE(model->text().isEmpty());
        EXPECT_TRUE(key->text().isEmpty());
        EXPECT_FALSE(clear->isEnabled());
        EXPECT_FALSE(dialog.findChild<QPushButton*>("aiGenerate")->isEnabled());
        EXPECT_FALSE(dialog.findChild<QCheckBox*>("aiShare")->isChecked());
    }
    AiProposalDialog reopened(draft, {0});
    auto* provider = reopened.findChild<QComboBox*>("aiProvider");
    EXPECT_EQ(provider->currentIndex(), 0);
    provider->setCurrentIndex(2);
    EXPECT_TRUE(reopened.findChild<QLineEdit*>("aiApiEndpoint")->text().isEmpty());
    EXPECT_TRUE(reopened.findChild<QLineEdit*>("aiModel")->text().isEmpty());
    EXPECT_TRUE(reopened.findChild<QLineEdit*>("aiApiKey")->text().isEmpty());
    EXPECT_FALSE(reopened.findChild<QPushButton*>("aiClearConfig")->isEnabled());
}

TEST(HttpsProvider, ClearRemovesUnreadableProfileFromDiskAndPreservesOtherSettings) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("profile.ini");
    {
        QSettings prefs(file, QSettings::IniFormat);
        prefs.setValue(httpsProfileKey, QByteArray("invalid encrypted data"));
        prefs.setValue("ai/other", "keep");
        prefs.sync();
        ASSERT_FALSE(loadHttpsProfile(prefs));
        ASSERT_TRUE(clearHttpsProfile(prefs));
        EXPECT_TRUE(clearHttpsProfile(prefs));
    }
    QSettings reopened(file, QSettings::IniFormat);
    EXPECT_FALSE(reopened.contains(httpsProfileKey));
    EXPECT_EQ(reopened.value("ai/other").toString(), "keep");
}

TEST(HttpsProvider, SavedProfilePersistsAsOneProtectedValueAndRejectsCorruption) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto file = dir.filePath("profile.ini");
    LocalConfig config{"https://example.test/v1/chat/completions", "synthetic-model", "PRIVATE_TASK"};
    config.service = ModelService::HttpsApi;
    config.apiKey = "synthetic-only-token" + QString(4076, 'a');
    {
        QSettings prefs(file, QSettings::IniFormat);
        ASSERT_TRUE(saveHttpsProfile(prefs, config));
        EXPECT_EQ(prefs.allKeys().size(), 1);
    }
    QFile disk(file);
    ASSERT_TRUE(disk.open(QIODevice::ReadOnly));
    const auto bytes = disk.readAll();
    EXPECT_FALSE(bytes.isEmpty());
    for (const auto* text : {"synthetic-only-token", "example.test", "synthetic-model", "PRIVATE_TASK"})
        EXPECT_FALSE(bytes.contains(text));
    disk.close();
    QSettings reopened(file, QSettings::IniFormat);
    const auto loaded = loadHttpsProfile(reopened);
    ASSERT_TRUE(loaded);
    EXPECT_EQ(loaded.value().endpoint, config.endpoint);
    EXPECT_EQ(loaded.value().model, config.model);
    EXPECT_TRUE(loaded.value().apiKey == config.apiKey);
    EXPECT_TRUE(loaded.value().instruction.isEmpty());
    auto damaged = reopened.value(httpsProfileKey).toByteArray();
    damaged[damaged.size() / 2] ^= 1;
    reopened.setValue(httpsProfileKey, damaged);
    EXPECT_FALSE(loadHttpsProfile(reopened));
}

TEST(HttpsProvider, SaveRequiresCurrentSuccessfulTestAndReopensWithoutSending) {
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    ASSERT_TRUE(httpsProfiles(prefs).isEmpty()); // The UI test runner uses a temporary settings directory.
    struct Cleanup {
        QSettings& prefs;
        ~Cleanup() {
            for (const auto& entry : httpsProfiles(prefs))
                clearHttpsProfile(prefs, entry.id);
        }
    } cleanup{prefs};
    QSslServer server;
    QSslCertificate root;
    ASSERT_NO_FATAL_FAILURE(configureTestTls(server, root));
    TrustTestRoot trust(root);
    Endpoint endpoint(&server);
    ASSERT_TRUE(server.isListening());
    const QString url = QString("https://localhost:%1/v1/chat/completions").arg(server.serverPort());
    MapDraft draft(MapDocument::parse(sample).value());
    {
        AiProposalDialog dialog(draft, {0});
        dialog.findChild<QComboBox*>("aiProvider")->setCurrentIndex(2);
        auto* save = dialog.findChild<QPushButton*>("aiSaveConfig");
        auto* test = dialog.findChild<QPushButton*>("aiTestConnection");
        auto* model = dialog.findChild<QLineEdit*>("aiModel");
        auto* key = dialog.findChild<QLineEdit*>("aiApiKey");
        auto* address = dialog.findChild<QLineEdit*>("aiApiEndpoint");
        address->setText(url);
        model->setText("first-model");
        key->setText("synthetic-first-key");
        EXPECT_FALSE(save->isEnabled());
        endpoint.handler = [](QTcpSocket* socket) { respond(socket, compact(completion({{"ok", true}}))); };
        test->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return save->isEnabled(); }, 4000));
        EXPECT_TRUE(httpsProfiles(prefs).isEmpty());
        key->setText("synthetic-second-key");
        EXPECT_FALSE(save->isEnabled());
        test->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return save->isEnabled(); }, 4000));
        dialog.findChild<QPlainTextEdit*>("aiInstruction")->setPlainText("PRIVATE_TASK");
        save->click();
        ASSERT_EQ(httpsProfiles(prefs).size(), 1);
        EXPECT_TRUE(dialog.findChild<QPushButton*>("aiClearConfig")->isEnabled());
        model->setText("untested-model");
        EXPECT_FALSE(save->isEnabled());
        endpoint.handler = [](QTcpSocket* socket) { respond(socket, "{}", 401); };
        test->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return test->isEnabled(); }, 4000));
        EXPECT_FALSE(save->isEnabled());
        address->setText(url + "/changed");
        EXPECT_TRUE(key->text().isEmpty());
        dialog.reject();
    }
    {
        AiProposalDialog reopened(draft, {0});
        EXPECT_EQ(reopened.findChild<QComboBox*>("aiProvider")->currentIndex(), 2);
        EXPECT_EQ(reopened.findChild<QLineEdit*>("aiApiEndpoint")->text(), url);
        EXPECT_EQ(reopened.findChild<QLineEdit*>("aiModel")->text(), "first-model");
        auto* key = reopened.findChild<QLineEdit*>("aiApiKey");
        EXPECT_EQ(key->echoMode(), QLineEdit::Password);
        EXPECT_TRUE(key->text() == "synthetic-second-key");
        EXPECT_TRUE(reopened.findChild<QPlainTextEdit*>("aiInstruction")->toPlainText().isEmpty());
        EXPECT_FALSE(reopened.findChild<QCheckBox*>("aiShare")->isChecked());
        EXPECT_FALSE(reopened.findChild<QPushButton*>("aiSaveConfig")->isEnabled());
        QTest::qWait(50);
        EXPECT_EQ(endpoint.calls, 3);
    }
}
#endif

TEST(LocalProvider, OnlyExplicitLiteralLoopbackAddressesAndBoundedInputsAreAccepted) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    Endpoint endpoint;
    ASSERT_TRUE(endpoint.server.isListening());
    auto config = endpoint.config();
    EXPECT_TRUE(prepareLocalRequest(broker, config).problem.isEmpty());
    config.endpoint = "http://[::1]:1234/v1/chat/completions";
    EXPECT_TRUE(prepareLocalRequest(broker, config).problem.isEmpty());
    const QStringList denied{
        "http://localhost:1234/v1/chat/completions",          "http://127.1:1234/v1/chat/completions",
        "http://2130706433:1234/v1/chat/completions",         "http://0.0.0.0:1234/v1/chat/completions",
        "http://192.0.2.1:1234/v1/chat/completions",          "https://127.0.0.1:1234/v1/chat/completions",
        "http://u:p@127.0.0.1:1234/v1/chat/completions",      "http://127.0.0.1:0/v1/chat/completions",
        "http://127.0.0.1:65536/v1/chat/completions",         "http://127.0.0.1:1234/v1/chat/completions?q=x",
        "http://127.0.0.1:1234/v1/chat/completions#x",        "http://127.0.0.1:1234/v1/%63hat/completions",
        "http://[::ffff:127.0.0.1]:1234/v1/chat/completions", "http://127.0.0.1:1234/v1/chat/completions\n"};
    for (const auto& url : denied) {
        config = endpoint.config();
        config.endpoint = url;
        EXPECT_EQ(prepareLocalRequest(broker, config).problem, "INVALID_LOCAL_CONFIG") << url.toStdString();
    }
    for (int mode = 0; mode < 5; ++mode) {
        config = endpoint.config();
        if (mode == 0)
            config.model.clear();
        if (mode == 1)
            config.model = "model\nsecret";
        if (mode == 2)
            config.model = QString(129, 'x');
        if (mode == 3)
            config.instruction = "  ";
        if (mode == 4)
            config.instruction = QString(4097, 'x');
        EXPECT_EQ(prepareLocalRequest(broker, config).problem, "INVALID_LOCAL_CONFIG");
    }
    QTest::qWait(20);
    EXPECT_EQ(endpoint.calls, 0);
}
TEST(LocalProvider, MissingConsentInvalidConfigAndStaleDraftSendNothing) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        auto config = endpoint.config();
        if (mode == 1)
            config.endpoint += "?token=secret";
        LocalRun run(broker, config);
        if (mode == 2)
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "1 2 3"}}));
        if (mode == 3)
            broker.revoke();
        Outcome out;
        out.observe(run);
        run.start(mode != 0);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        const QStringList codes{"SHARING_NOT_AUTHORIZED", "INVALID_LOCAL_CONFIG", "REVISION_CONFLICT",
                                "PERMISSION_DENIED"};
        EXPECT_EQ(out.result, codes[mode]);
        QTest::qWait(20);
        EXPECT_EQ(endpoint.calls, 0);
    }
}
TEST(LocalProvider, ExactPreviewOnlySelectedDataAndProvenanceReachReviewedUndoableProposal) {
    MapDraft draft(MapDocument::parse(sample).value());
    Broker broker(draft, {0});
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) { respond(socket, compact(completion(output(draft)))); };
    LocalRun run(broker, endpoint.config());
    const auto preview = run.request();
    EXPECT_FALSE(preview.body.contains("PRIVATE_COMMENT"));
    EXPECT_FALSE(preview.body.contains("UNSELECTED_SECRET"));
    EXPECT_FALSE(
        preview.body.contains(broker.envelope("x", "map.describe").value("capability").toString().toUtf8()));
    Outcome out;
    out.observe(run);
    run.start(true);
    ASSERT_TRUE(out.wait());
    ASSERT_TRUE(out.success) << out.result.toStdString();
    EXPECT_EQ(endpoint.body, preview.body);
    EXPECT_TRUE(endpoint.headers.startsWith("POST /v1/chat/completions HTTP/1.1"));
    EXPECT_FALSE(endpoint.headers.toLower().contains("authorization:"));
    EXPECT_FALSE(endpoint.headers.toLower().contains("cookie:"));
    EXPECT_EQ(endpoint.calls, 1);
    EXPECT_EQ(draft.document().originalBytes(), sample);
    const auto view = broker.proposal(out.result).value("result").toObject();
    EXPECT_EQ(view.value("evidenceKind"), "local_model_proposal");
    const auto provenance = view.value("provider").toObject();
    EXPECT_EQ(provenance.value("endpoint"), endpoint.url());
    EXPECT_EQ(provenance.value("model"), "synthetic-model");
    EXPECT_EQ(provenance.value("requestHash").toString().toLatin1(),
              QCryptographicHash::hash(preview.body, QCryptographicHash::Sha256).toHex());
    EXPECT_FALSE(broker.bindLocalProvider("changed", "changed", "changed"));
    ASSERT_TRUE(broker.commitReviewed(out.result, view.value("diffDigest").toString()).contains("result"));
    EXPECT_EQ(draft.firstValue(0, "origin"), "10 20 38");
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), sample);
}
TEST(LocalProvider, RedirectsNeverContactAnotherEndpointAndApplicationProxyIsBypassed) {
    Endpoint target, proxy;
    struct RestoreProxy {
        QNetworkProxy old = QNetworkProxy::applicationProxy();
        ~RestoreProxy() { QNetworkProxy::setApplicationProxy(old); }
    } restore;
    QNetworkProxy::setApplicationProxy(
        QNetworkProxy(QNetworkProxy::HttpProxy, "127.0.0.1", proxy.server.serverPort()));
    for (const int code : {301, 302, 307, 308}) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) {
            respond(socket, "{}", code, "Location: " + target.url().toUtf8() + "\r\n");
        };
        LocalRun run(broker, endpoint.config());
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        EXPECT_EQ(out.result, "REDIRECT_REJECTED");
        EXPECT_FALSE(out.success);
        EXPECT_EQ(endpoint.calls, 1);
        EXPECT_EQ(draft.revision(), 0);
    }
    QTest::qWait(20);
    EXPECT_EQ(target.calls, 0);
    EXPECT_EQ(proxy.calls, 0);
}
TEST(LocalProvider, TimeoutCancelAndDestructionAbortWithoutRetryOrLateSuccess) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        auto run = std::make_unique<LocalRun>(broker, endpoint.config());
        Outcome out;
        out.observe(*run);
        run->start(true, mode == 0 ? 180 : 3000);
        ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1000));
        if (mode == 1)
            run->cancel();
        if (mode == 2)
            run.reset();
        else {
            ASSERT_TRUE(out.wait());
            EXPECT_FALSE(out.success);
            EXPECT_EQ(out.result, mode == 0 ? "TIMEOUT" : "CANCELLED");
            run->cancel();
            run->start(true);
            EXPECT_EQ(out.calls, 1);
        }
        ASSERT_TRUE(QTest::qWaitFor(
            [&] {
                return endpoint.last.isNull() || endpoint.last->state() == QAbstractSocket::UnconnectedState;
            },
            1000));
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(endpoint.calls, 1);
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(LocalProvider, HttpAuthenticationDisconnectAndUnavailableAreTerminal) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        const auto config = endpoint.config();
        endpoint.handler = [mode](QTcpSocket* socket) {
            if (mode == 0)
                respond(socket, "private error text", 500);
            if (mode == 1)
                respond(socket, "{}", 401, "WWW-Authenticate: Basic realm=local\r\n");
            if (mode == 2) {
                socket->write(
                    "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 10000\r\n\r\n{}");
                socket->disconnectFromHost();
            }
        };
        if (mode == 3)
            endpoint.server.close();
        LocalRun run(broker, config);
        Outcome out;
        out.observe(run);
        run.start(true, 1000);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(out.result.contains("private"));
        EXPECT_FALSE(broker.valid());
        EXPECT_LE(endpoint.calls, 1);
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(LocalProvider, MalformedTruncatedToolCallingAndUnsupportedResponsesNeverPropose) {
    MapDraft source(MapDocument::parse(sample).value());
    auto good = completion(output(source));
    QList<QByteArray> responses{"not-json", "[]", "{\"choices\":[]}", compact(good) + " trailing"};
    for (int mode = 0; mode < 7; ++mode) {
        auto obj = good;
        auto choice = obj.value("choices").toArray()[0].toObject();
        auto message = choice.value("message").toObject();
        if (mode == 0)
            choice["finish_reason"] = "length";
        if (mode == 1)
            message["tool_calls"] = QJsonArray{};
        if (mode == 2)
            message["content"] = "```json\n{}\n```";
        if (mode == 3)
            message["content"] = "{\"reason\":\"x\",\"ops\":[],\"command\":\"anything\"}";
        if (mode == 4)
            message["refusal"] = "refused";
        if (mode == 5)
            message["role"] = "tool";
        if (mode == 6)
            message["content"] = QJsonArray{};
        choice["message"] = message;
        obj["choices"] = QJsonArray{choice};
        responses.append(compact(obj));
    }
    for (const auto& body : responses) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) { respond(socket, body); };
        LocalRun run(broker, endpoint.config());
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_EQ(out.result, "PROTOCOL_ERROR") << body.toStdString();
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(LocalProvider, OversizedAndCompressedBodiesAreRejectedWithBoundedBuffer) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        endpoint.handler = [mode](QTcpSocket* socket) {
            if (mode == 0)
                respond(socket, QByteArray(70000, 'x'));
            if (mode == 1) {
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\n\r\n" +
                              QByteArray(100000, 'x'));
                socket->disconnectFromHost();
            }
            if (mode == 2)
                respond(socket, "{}", 200, "Content-Encoding: gzip\r\n");
        };
        LocalRun run(broker, endpoint.config());
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_EQ(out.result, mode == 2 ? "ENCODING_UNSUPPORTED" : "LIMIT_EXCEEDED");
        EXPECT_LE(run.receivedBytes(), 65537);
        EXPECT_EQ(draft.revision(), 0);
    }
}
TEST(LocalProvider, HostRejectsOutOfScopeTypedErrorsWrongPreconditionsAndAutomaticCommit) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0});
        auto proposed = output(draft, mode == 1 ? "not coordinates" : "10 20 38", mode == 0 ? 1 : 0);
        auto op = proposed.value("ops").toArray()[0].toObject();
        if (mode == 2)
            op["expected"] = "wrong";
        if (mode == 3)
            op["op"] = "Commit";
        proposed["ops"] = QJsonArray{op};
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) { respond(socket, compact(completion(proposed))); };
        LocalRun run(broker, endpoint.config());
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        const QStringList codes{"PERMISSION_DENIED", "SEMANTIC_REJECTED", "PRECONDITION_FAILED", "INVALID_OP"};
        EXPECT_EQ(out.result, codes[mode]);
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(LocalProvider, DraftChangesRevocationAndExpiryWhileWaitingInvalidateResponse) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Broker broker(draft, {0}, mode == 2 ? 250 : 120000);
        Endpoint endpoint;
        const auto response = compact(completion(output(draft)));
        LocalRun run(broker, endpoint.config());
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1000));
        if (mode == 0)
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "1 2 3"}}));
        if (mode == 1)
            broker.revoke();
        if (mode == 2)
            QTest::qWait(270);
        ASSERT_TRUE(endpoint.last);
        respond(endpoint.last, response);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_EQ(draft.firstValue(0, "origin"), mode == 0 ? "1 2 3" : "10 20 30");
    }
}
TEST(LocalDesktop, DefaultOfflineAndEveryConfigChangeInvalidatesSharing) {
    MapDraft draft(MapDocument::parse(sample).value());
    Endpoint endpoint;
    AiProposalDialog dialog(draft, {0});
    dialog.show();
    auto* provider = dialog.findChild<QComboBox*>("aiProvider");
    EXPECT_EQ(provider->currentIndex(), 0);
    configure(dialog, endpoint);
    auto* share = dialog.findChild<QCheckBox*>("aiShare");
    auto* generate = dialog.findChild<QPushButton*>("aiGenerate");
    EXPECT_FALSE(share->isChecked());
    EXPECT_FALSE(generate->isEnabled());
    for (int mode = 0; mode < 4; ++mode) {
        share->setChecked(true);
        EXPECT_TRUE(generate->isEnabled());
        if (mode == 0)
            dialog.findChild<QLineEdit*>("aiModel")->setText("changed-model");
        if (mode == 1)
            dialog.findChild<QPlainTextEdit*>("aiInstruction")->setPlainText("Change Z by 16.");
        if (mode == 2)
            dialog.findChild<QLineEdit*>("aiEndpoint")->setText("http://[::1]:1234/v1/chat/completions");
        if (mode == 3) {
            provider->setCurrentIndex(0);
            provider->setCurrentIndex(1);
        }
        EXPECT_FALSE(share->isChecked());
        EXPECT_FALSE(generate->isEnabled());
    }
    EXPECT_FALSE(dialog.findChild<QPlainTextEdit*>("aiRequest")->toPlainText().isEmpty());
    QTest::qWait(20);
    EXPECT_EQ(endpoint.calls, 0);
    dialog.reject();
}
TEST(LocalDesktop, ExactRequestPreviewReviewApplyUndoCancelAndStaleCommit) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) { respond(socket, compact(completion(output(draft)))); };
        AiProposalDialog dialog(draft, {0});
        dialog.show();
        configure(dialog, endpoint);
        const auto preview =
            QJsonDocument::fromJson(dialog.findChild<QPlainTextEdit*>("aiRequest")->toPlainText().toUtf8());
        dialog.findChild<QCheckBox*>("aiShare")->setChecked(true);
        dialog.findChild<QPushButton*>("aiGenerate")->click();
        auto* apply = dialog.findChild<QPushButton*>("aiApply");
        ASSERT_TRUE(QTest::qWaitFor([&] { return apply->isEnabled(); }, 4000))
            << dialog.findChild<QLabel*>("aiStatus")->text().toStdString();
        EXPECT_EQ(QJsonDocument::fromJson(endpoint.body), preview);
        EXPECT_FALSE(dialog.findChild<QLineEdit*>("aiEndpoint")->isEnabled());
        EXPECT_EQ(draft.document().originalBytes(), sample);
        const auto image = qEnvironmentVariable("GAMS_P53_IMAGE");
        if (mode == 0 && !image.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(image));
        }
        if (mode == 0) {
            apply->click();
            EXPECT_EQ(dialog.result(), QDialog::Accepted);
            EXPECT_EQ(draft.firstValue(0, "origin"), "10 20 38");
            ASSERT_TRUE(draft.undo());
            EXPECT_EQ(draft.document().originalBytes(), sample);
        } else if (mode == 1) {
            dialog.reject();
            EXPECT_EQ(draft.document().originalBytes(), sample);
        } else {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "1 2 3"}}));
            apply->click();
            EXPECT_NE(dialog.result(), QDialog::Accepted);
            EXPECT_EQ(draft.firstValue(0, "origin"), "1 2 3");
        }
    }
}
TEST(LocalDesktop, WarningNeedsSeparateAcknowledgementAndClosingAbortsPendingRequest) {
    for (int mode = 0; mode < 2; ++mode) {
        const auto input =
            sample + "\n{\"classname\" \"info_target\" \"origin\" \"10 20 30\" \"target\" \"missing\"}";
        MapDraft draft(MapDocument::parse(input).value());
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) {
            if (mode == 1)
                return;
            auto proposed = output(draft, "10 20 38", 2);
            auto op = proposed.value("ops").toArray()[0].toObject();
            op["pairId"] = QString::number(draft.pairId(2, 1));
            proposed["ops"] = QJsonArray{op};
            respond(socket, compact(completion(proposed)));
        };
        AiProposalDialog dialog(draft, {2});
        dialog.show();
        configure(dialog, endpoint);
        dialog.findChild<QCheckBox*>("aiShare")->setChecked(true);
        dialog.findChild<QPushButton*>("aiGenerate")->click();
        ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1000));
        auto* apply = dialog.findChild<QPushButton*>("aiApply");
        if (mode == 0) {
            auto* acknowledge = dialog.findChild<QCheckBox*>("aiAcknowledge");
            ASSERT_TRUE(QTest::qWaitFor([&] { return acknowledge->isVisible(); }, 4000));
            EXPECT_FALSE(apply->isEnabled());
            EXPECT_EQ(draft.revision(), 0);
            acknowledge->setChecked(true);
            EXPECT_TRUE(apply->isEnabled());
            apply->click();
            EXPECT_EQ(draft.firstValue(2, "origin"), "10 20 38");
        } else {
            dialog.reject();
            ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.last.isNull(); }, 1000));
            EXPECT_FALSE(apply->isEnabled());
            EXPECT_EQ(draft.document().originalBytes(), input);
        }
    }
}

namespace {
const QByteArray explainSample = "// HIDDEN_COMMENT\n{\"classname\" \"info_target\" \"origin\" \"10 20 30\" "
                                 "\"origin\" \"bad\" \"target\" \"missing\" \"private\" \"PRIVATE_FIELD\"}";
LocalConfig explainConfig(const Endpoint& endpoint, const Broker& broker) {
    auto config = endpoint.config();
    config.task = LocalTask::ExplainFindings;
    config.instruction = "请解释选中的诊断。";
    config.findingIds = {
        broker.sharedEvidence().value("findings").toArray()[0].toObject().value("findingId").toString()};
    return config;
}
QJsonObject explanationAnswer(const QJsonObject& context) {
    QJsonArray items;
    for (const auto& finding : context.value("findings").toArray())
        items.append(QJsonObject{{"findingId", finding.toObject().value("findingId")},
                                 {"explanation", "<b>模型推测</b>：这个字段需要人工检查。"},
                                 {"nextCheck", "核对原始字段与规则。"}});
    return {{"evidenceHash", context.value("evidenceHash")}, {"items", items}};
}
QJsonObject contextFromRequest(const QByteArray& body) {
    const auto messages = QJsonDocument::fromJson(body).object().value("messages").toArray();
    return QJsonDocument::fromJson(messages[1].toObject().value("content").toString().toUtf8())
        .object()
        .value("evidence")
        .toObject();
}
void configureExplanation(ExplanationDialog& dialog, const Endpoint& endpoint) {
    dialog.findChild<QCheckBox*>("explainLocal")->setChecked(true);
    dialog.findChild<QLineEdit*>("explainEndpoint")->setText(endpoint.url());
    dialog.findChild<QLineEdit*>("explainModel")->setText("synthetic-model");
}
} // namespace
TEST(LocalExplanation, ExactSelectedEvidenceAndAnchoredResponseNeverProduceAnEdit) {
    MapDraft draft(MapDocument::parse(explainSample).value());
    Broker broker(draft, {0});
    const auto originalEvidence = broker.sharedEvidence();
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(explanationAnswer(contextFromRequest(endpoint.body)))));
    };
    LocalRun run(broker, explainConfig(endpoint, broker));
    EXPECT_FALSE(run.request().body.contains("PRIVATE_FIELD"));
    EXPECT_FALSE(run.request().body.contains("HIDDEN_COMMENT"));
    EXPECT_FALSE(run.request().body.contains("reference.missing"));
    EXPECT_FALSE(run.request().body.contains("10 20 30"));
    Outcome out;
    out.observe(run);
    run.start(true);
    ASSERT_TRUE(out.wait());
    ASSERT_TRUE(out.success) << out.result.toStdString();
    EXPECT_EQ(out.result, "EXPLANATION_READY");
    EXPECT_EQ(endpoint.body, run.request().body);
    const auto result = run.explanation();
    EXPECT_EQ(result.value("evidenceKind"), "ai_hypothesis");
    EXPECT_EQ(result.value("provider").toObject().value("endpoint"), endpoint.url());
    const auto note = result.value("items").toArray()[0].toObject();
    EXPECT_EQ(note.value("finding"), originalEvidence.value("findings").toArray()[0]);
    EXPECT_FALSE(result.contains("proposalId"));
    EXPECT_TRUE(broker.proposal(out.result).contains("error"));
    EXPECT_EQ(broker.sharedEvidence(), originalEvidence);
    EXPECT_EQ(draft.document().originalBytes(), explainSample);
    EXPECT_EQ(draft.revision(), 0);
}
TEST(LocalExplanation, ForgedEvidenceOmissionsUnknownCitationsAndProposalPayloadAreRejected) {
    for (int mode = 0; mode < 5; ++mode) {
        MapDraft draft(MapDocument::parse(explainSample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) {
            auto answer = explanationAnswer(contextFromRequest(endpoint.body));
            if (mode == 0)
                answer["evidenceHash"] = "other-snapshot";
            if (mode == 1)
                answer["items"] = QJsonArray{};
            if (mode == 2 || mode == 3) {
                auto item = answer.value("items").toArray()[0].toObject();
                if (mode == 2)
                    item["findingId"] = "invented";
                if (mode == 3)
                    item["severity"] = "PASS";
                answer["items"] = QJsonArray{item};
            }
            if (mode == 4)
                answer = output(draft);
            respond(socket, compact(completion(answer)));
        };
        LocalRun run(broker, explainConfig(endpoint, broker));
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_TRUE(run.explanation().isEmpty());
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(draft.document().originalBytes(), explainSample);
    }
}
TEST(LocalExplanation, ConsentTimeoutCancelAndChangedDraftPreventSuccessfulExplanation) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(explainSample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        LocalRun run(broker, explainConfig(endpoint, broker));
        Outcome out;
        out.observe(run);
        run.start(mode != 0, mode == 1 ? 180 : 3000);
        if (mode > 0) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1000));
            if (mode == 2)
                run.cancel();
            if (mode == 3) {
                ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 2), "origin", "1 2 3"}}));
                respond(endpoint.last,
                        compact(completion(explanationAnswer(contextFromRequest(endpoint.body)))));
            }
        }
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_TRUE(run.explanation().isEmpty());
        const QStringList codes{"SHARING_NOT_AUTHORIZED", "TIMEOUT", "CANCELLED", "REVISION_CONFLICT"};
        EXPECT_EQ(out.result, codes[mode]);
        EXPECT_EQ(endpoint.calls, mode == 0 ? 0 : 1);
        EXPECT_EQ(draft.revision(), mode == 3 ? 1 : 0);
    }
}
TEST(ExplanationDesktop, OfflineGuideAndEmptySelectionNeverClaimFullValidation) {
    for (int mode = 0; mode < 3; ++mode) {
        auto input =
            mode == 1 ? QByteArray("{\"classname\" \"info_target\" \"origin\" \"1 2 3\"}") : explainSample;
        if (mode == 2) {
            input.chop(1);
            for (int i = 0; i < 10; ++i)
                input += "\"private" + QByteArray::number(i) + "\" \"" + QByteArray(4096, 'x') + "\"\n";
            input += '}';
        }
        MapDraft draft(MapDocument::parse(input).value());
        ExplanationDialog dialog(draft, {0});
        dialog.show();
        EXPECT_FALSE(dialog.findChild<QCheckBox*>("explainLocal")->isChecked());
        EXPECT_FALSE(dialog.findChild<QPushButton*>("explainGenerate")->isEnabled());
        EXPECT_TRUE(dialog.findChild<QPushButton*>("explainGenerate")->isHidden());
        const auto guide = dialog.findChild<QPlainTextEdit*>("explainGuide")->toPlainText();
        EXPECT_FALSE(guide.isEmpty());
        if (mode != 1) {
            EXPECT_TRUE(guide.contains("位置需要三个有效数字"));
            if (mode == 2) {
                Broker bounded(draft, {0});
                EXPECT_FALSE(bounded.valid());
                Endpoint endpoint;
                configureExplanation(dialog, endpoint);
                EXPECT_FALSE(dialog.findChild<QCheckBox*>("explainShare")->isEnabled());
            }
            const auto png = qEnvironmentVariable("GAMS_P54_GUIDE_IMAGE");
            if (mode == 0 && !png.isEmpty()) {
                QTest::qWait(30);
                EXPECT_TRUE(dialog.grab().save(png));
            }
            dialog.findChild<QPushButton*>("explainLocate")->click();
            EXPECT_EQ(dialog.result(), QDialog::Accepted);
            EXPECT_EQ(dialog.selectedPair, draft.pairId(0, 2));
        } else
            EXPECT_TRUE(dialog.findChild<QLabel*>("explainStatus")->text().contains("不代表"));
        EXPECT_EQ(draft.document().originalBytes(), input);
    }
}
TEST(ExplanationDesktop, FindingSelectionAndConfigurationChangesInvalidateSharing) {
    MapDraft draft(MapDocument::parse(explainSample).value());
    ExplanationDialog dialog(draft, {0});
    Endpoint endpoint;
    dialog.show();
    configureExplanation(dialog, endpoint);
    auto* share = dialog.findChild<QCheckBox*>("explainShare");
    auto* generate = dialog.findChild<QPushButton*>("explainGenerate");
    auto* findings = dialog.findChild<QTableWidget*>("explainFindings");
    EXPECT_FALSE(generate->isEnabled());
    for (int mode = 0; mode < 4; ++mode) {
        share->setChecked(true);
        EXPECT_TRUE(generate->isEnabled());
        if (mode == 0)
            findings->setCurrentCell(1, 0);
        if (mode == 1)
            dialog.findChild<QLineEdit*>("explainInstruction")->setText("另一问题");
        if (mode == 2)
            dialog.findChild<QLineEdit*>("explainModel")->setText("another-model");
        if (mode == 3)
            dialog.findChild<QLineEdit*>("explainEndpoint")->setText("http://[::1]:1234/v1/chat/completions");
        EXPECT_FALSE(share->isChecked());
        EXPECT_FALSE(generate->isEnabled());
    }
    const auto payload = dialog.findChild<QPlainTextEdit*>("explainRequest")->toPlainText().toUtf8();
    const auto context = contextFromRequest(payload);
    ASSERT_EQ(context.value("findings").toArray().size(), 1);
    EXPECT_EQ(context.value("findings").toArray()[0].toObject().value("rule"), "reference.missing");
    EXPECT_FALSE(payload.contains("PRIVATE_FIELD"));
    EXPECT_FALSE(payload.contains("field.origin"));
    QTest::qWait(20);
    EXPECT_EQ(endpoint.calls, 0);
}
TEST(ExplanationDesktop, UnverifiedPlainTextAndExactPreviewKeepDraftAndOriginalSeverityUnchanged) {
    MapDraft draft(MapDocument::parse(explainSample).value());
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(explanationAnswer(contextFromRequest(endpoint.body)))));
    };
    ExplanationDialog dialog(draft, {0});
    dialog.show();
    configureExplanation(dialog, endpoint);
    auto* table = dialog.findChild<QTableWidget*>("explainFindings");
    const auto severity = table->item(0, 0)->text();
    const auto preview =
        QJsonDocument::fromJson(dialog.findChild<QPlainTextEdit*>("explainRequest")->toPlainText().toUtf8());
    dialog.findChild<QCheckBox*>("explainShare")->setChecked(true);
    dialog.findChild<QPushButton*>("explainGenerate")->click();
    auto* text = dialog.findChild<QPlainTextEdit*>("explainModelText");
    ASSERT_TRUE(QTest::qWaitFor([&] { return text->toPlainText().contains("<b>模型推测</b>"); }, 4000));
    EXPECT_TRUE(text->toPlainText().contains("未验证"));
    EXPECT_EQ(QJsonDocument::fromJson(endpoint.body), preview);
    EXPECT_EQ(table->item(0, 0)->text(), severity);
    EXPECT_EQ(draft.revision(), 0);
    EXPECT_FALSE(dialog.findChild<QPushButton*>("aiApply"));
    const auto png = qEnvironmentVariable("GAMS_P54_MODEL_IMAGE");
    if (!png.isEmpty()) {
        QTest::qWait(30);
        EXPECT_TRUE(dialog.grab().save(png));
    }
    dialog.reject();
    EXPECT_EQ(draft.document().originalBytes(), explainSample);
}
TEST(ExplanationDesktop, FailureKeepsRuleGuideAndChangedDraftCannotBeNavigatedAsCurrent) {
    MapDraft draft(MapDocument::parse(explainSample).value());
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) { respond(socket, "private error", 500); };
    ExplanationDialog dialog(draft, {0});
    dialog.show();
    configureExplanation(dialog, endpoint);
    const auto guide = dialog.findChild<QPlainTextEdit*>("explainGuide")->toPlainText();
    dialog.findChild<QCheckBox*>("explainShare")->setChecked(true);
    dialog.findChild<QPushButton*>("explainGenerate")->click();
    auto* status = dialog.findChild<QLabel*>("explainStatus");
    ASSERT_TRUE(QTest::qWaitFor([&] { return status->text().contains("失败"); }, 4000));
    EXPECT_FALSE(status->text().contains("private error"));
    EXPECT_EQ(dialog.findChild<QPlainTextEdit*>("explainGuide")->toPlainText(), guide);
    ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 2), "origin", "1 2 3"}}));
    dialog.findChild<QPushButton*>("explainLocate")->click();
    EXPECT_NE(dialog.result(), QDialog::Accepted);
    EXPECT_TRUE(status->text().contains("旧快照"));
}
TEST(ExplanationDesktop, InspectorEntryLocatesExactDuplicateFieldWithoutChangingSource) {
    QTemporaryDir dir;
    const auto path = dir.filePath("inspection.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(explainSample);
    file.close();
    const auto hash = hashFile(path).value();
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll;
    bool entered = false, navigated = false;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* active = QApplication::activeModalWidget();
        if (!active)
            return;
        if (active->objectName() == "inspectorDialog" && !entered) {
            entered = true;
            // Queue the nested dialog so the timer remains free to inspect it.
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("inspectorExplain")->click(); });
        } else if (active->objectName() == "explanationDialog") {
            navigated = true;
            active->findChild<QPushButton*>("explainLocate")->click();
        }
    });
    QTimer watchdog;
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* active = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            active->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapInspector")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_TRUE(entered && navigated);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    EXPECT_EQ(pairs->currentRow(), 2);
    EXPECT_EQ(hashFile(path).value(), hash);
    EXPECT_EQ(studio.draft()->document().originalBytes(), explainSample);
}

namespace {
LocalConfig repairConfig(const Endpoint& endpoint, const Broker& broker) {
    auto config = explainConfig(endpoint, broker);
    config.task = LocalTask::RepairFinding;
    config.instruction = "给出候选坐标；不要修改其他字段。";
    return config;
}
QJsonObject repairAnswer(const QJsonObject& context, const QString& value = "1 2 3") {
    return {{"findingId", context.value("findings").toArray()[0].toObject().value("findingId")},
            {"evidenceHash", context.value("evidenceHash")},
            {"value", value},
            {"reason", "Synthetic candidate, gameplay unverified"}};
}
QString firstFinding(MapDraft& draft) {
    return inspector::inspect(draft, {0}).value().findings[0].toObject().value("findingId").toString();
}
} // namespace
TEST(LocalRepair, SelectedFieldPayloadCreatesAnchoredProposalWithoutImplicitCommit) {
    MapDraft draft(MapDocument::parse(explainSample).value());
    Broker broker(draft, {0});
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(repairAnswer(contextFromRequest(endpoint.body)))));
    };
    LocalRun run(broker, repairConfig(endpoint, broker));
    EXPECT_FALSE(run.request().body.contains("PRIVATE_FIELD"));
    EXPECT_FALSE(run.request().body.contains("reference.missing"));
    EXPECT_FALSE(run.request().body.contains("10 20 30"));
    Outcome out;
    out.observe(run);
    run.start(true);
    ASSERT_TRUE(out.wait());
    ASSERT_TRUE(out.success) << out.result.toStdString();
    EXPECT_EQ(endpoint.body, run.request().body);
    const auto view = broker.proposal(out.result).value("result").toObject();
    EXPECT_EQ(view.value("evidenceKind"), "local_model_proposal");
    EXPECT_EQ(view.value("repairTarget").toObject().value("evidenceHash"),
              contextFromRequest(endpoint.body).value("evidenceHash"));
    EXPECT_EQ(view.value("provider").toObject().value("endpoint"), endpoint.url());
    EXPECT_EQ(draft.document().originalBytes(), explainSample);
    EXPECT_TRUE(
        broker.commitReviewed(out.result, view.value("diffDigest").toString(), true).contains("result"));
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), explainSample);
}
TEST(LocalRepair, ForgedEvidenceExtraOperationsAndInvalidCandidateFailWithoutDraftMutation) {
    for (int mode = 0; mode < 5; ++mode) {
        MapDraft draft(MapDocument::parse(explainSample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) {
            auto response = repairAnswer(contextFromRequest(endpoint.body));
            if (mode == 0)
                response["findingId"] = "forged";
            if (mode == 1)
                response["evidenceHash"] = "forged";
            if (mode == 2)
                response["ops"] = QJsonArray{};
            if (mode == 3)
                response["value"] = "still bad";
            if (mode == 4)
                response["value"] = "bad";
            respond(socket, compact(completion(response)));
        };
        LocalRun run(broker, repairConfig(endpoint, broker));
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(draft.document().originalBytes(), explainSample);
    }
}
TEST(LocalRepair, MissingConsentCancellationTimeoutAndDraftChangeNeverApply) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(explainSample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        LocalRun run(broker, repairConfig(endpoint, broker));
        Outcome out;
        out.observe(run);
        run.start(mode != 0, mode == 1 ? 180 : 3000);
        if (mode > 0) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1000));
            if (mode == 2)
                run.cancel();
            if (mode == 3) {
                ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "4 5 6"}}));
                respond(endpoint.last, compact(completion(repairAnswer(contextFromRequest(endpoint.body)))));
            }
        }
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        const QStringList codes{"SHARING_NOT_AUTHORIZED", "TIMEOUT", "CANCELLED", "REVISION_CONFLICT"};
        EXPECT_EQ(out.result, codes[mode]);
        EXPECT_EQ(draft.revision(), mode == 3 ? 1 : 0);
    }
}
TEST(RepairDesktop, ManualRetryReviewWarningsCancelStaleCommitAndUndo) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(explainSample).value());
        RepairDialog dialog(draft, {0}, firstFinding(draft));
        dialog.show();
        auto* value = dialog.findChild<QLineEdit*>("repairValue");
        auto* generate = dialog.findChild<QPushButton*>("repairGenerate");
        auto* apply = dialog.findChild<QPushButton*>("repairApply");
        auto* status = dialog.findChild<QLabel*>("repairStatus");
        if (mode == 3) {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "4 5 6"}}));
            value->setText("1 2 3");
            generate->click();
            EXPECT_TRUE(status->text().contains("REVISION_CONFLICT"));
            EXPECT_FALSE(generate->isEnabled());
            EXPECT_FALSE(apply->isEnabled());
            EXPECT_EQ(draft.revision(), 1);
            continue;
        }
        generate->click();
        EXPECT_TRUE(status->text().contains("NO_CHANGE"));
        EXPECT_TRUE(generate->isEnabled());
        value->setText("still bad");
        generate->click();
        EXPECT_TRUE(status->text().contains("SEMANTIC_REJECTED"));
        EXPECT_TRUE(generate->isEnabled());
        value->setText("1 2 3");
        generate->click();
        auto* diff = dialog.findChild<QTableWidget*>("repairDiff");
        ASSERT_EQ(diff->rowCount(), 1);
        EXPECT_EQ(diff->item(0, 1)->text(), "bad");
        EXPECT_EQ(diff->item(0, 2)->text(), "1 2 3");
        EXPECT_EQ(draft.document().originalBytes(), explainSample);
        EXPECT_FALSE(apply->isEnabled());
        auto* acknowledgement = dialog.findChild<QCheckBox*>("repairAcknowledge");
        ASSERT_TRUE(acknowledgement->isVisible());
        acknowledgement->setChecked(true);
        EXPECT_TRUE(apply->isEnabled());
        const auto png = qEnvironmentVariable("GAMS_P55_REPAIR_IMAGE");
        if (mode == 0 && !png.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(png));
        }
        if (mode == 0) {
            apply->click();
            EXPECT_EQ(dialog.result(), QDialog::Accepted);
            EXPECT_EQ(draft.revision(), 1);
            ASSERT_TRUE(draft.undo());
            EXPECT_EQ(draft.document().originalBytes(), explainSample);
        } else if (mode == 1) {
            dialog.reject();
            EXPECT_EQ(draft.document().originalBytes(), explainSample);
        } else {
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "4 5 6"}}));
            apply->click();
            EXPECT_NE(dialog.result(), QDialog::Accepted);
            EXPECT_TRUE(status->text().contains("REVISION_CONFLICT"));
        }
    }
}
TEST(RepairDesktop, ModelSharingIsSeparateFromRepairApprovalAndPreviewIsExact) {
    MapDraft draft(MapDocument::parse(explainSample).value());
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(repairAnswer(contextFromRequest(endpoint.body)))));
    };
    RepairDialog dialog(draft, {0}, firstFinding(draft));
    dialog.show();
    dialog.findChild<QCheckBox*>("repairLocal")->setChecked(true);
    dialog.findChild<QLineEdit*>("repairEndpoint")->setText(endpoint.url());
    dialog.findChild<QLineEdit*>("repairModel")->setText("synthetic-model");
    auto* share = dialog.findChild<QCheckBox*>("repairShare");
    auto* generate = dialog.findChild<QPushButton*>("repairGenerate");
    EXPECT_FALSE(generate->isEnabled());
    share->setChecked(true);
    EXPECT_TRUE(generate->isEnabled());
    dialog.findChild<QLineEdit*>("repairInstruction")->setText("另一项坐标修复任务");
    EXPECT_FALSE(share->isChecked());
    EXPECT_FALSE(generate->isEnabled());
    EXPECT_EQ(endpoint.calls, 0);
    const auto preview =
        QJsonDocument::fromJson(dialog.findChild<QPlainTextEdit*>("repairRequest")->toPlainText().toUtf8());
    share->setChecked(true);
    generate->click();
    auto* diff = dialog.findChild<QTableWidget*>("repairDiff");
    ASSERT_TRUE(QTest::qWaitFor([&] { return diff->rowCount() == 1; }, 4000));
    EXPECT_EQ(QJsonDocument::fromJson(endpoint.body), preview);
    EXPECT_EQ(draft.revision(), 0);
    auto* apply = dialog.findChild<QPushButton*>("repairApply");
    EXPECT_FALSE(apply->isEnabled());
    dialog.findChild<QCheckBox*>("repairAcknowledge")->setChecked(true);
    apply->click();
    EXPECT_EQ(dialog.result(), QDialog::Accepted);
    EXPECT_EQ(draft.revision(), 1);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), explainSample);
}
TEST(RepairDesktop, InspectorExplanationRepairReturnsToUpdatedStudioAndUndoRestoresSource) {
    QTemporaryDir dir;
    const auto path = dir.filePath("repair.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(explainSample);
    file.close();
    const auto sourceHash = hashFile(path).value();
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll, watchdog;
    bool openedExplanation = false, openedRepair = false, reviewed = false;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* active = QApplication::activeModalWidget();
        if (!active)
            return;
        if (active->objectName() == "inspectorDialog" && !openedExplanation) {
            openedExplanation = true;
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("inspectorExplain")->click(); });
        } else if (active->objectName() == "explanationDialog" && !openedRepair) {
            openedRepair = true;
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("explainRepair")->click(); });
        } else if (active->objectName() == "repairDialog" && !reviewed) {
            reviewed = true;
            active->findChild<QLineEdit*>("repairValue")->setText("1 2 3");
            active->findChild<QPushButton*>("repairGenerate")->click();
            EXPECT_EQ(studio.draft()->revision(), 0);
            active->findChild<QCheckBox*>("repairAcknowledge")->setChecked(true);
            active->findChild<QPushButton*>("repairApply")->click();
        }
    });
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapInspector")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_TRUE(openedExplanation && openedRepair && reviewed);
    ASSERT_EQ(studio.draft()->revision(), 1);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    EXPECT_EQ(pairs->item(2, 1)->text(), "1 2 3");
    const auto after = inspector::inspect(*studio.draft(), {0}).value();
    for (const auto& finding : after.findings)
        EXPECT_NE(finding.toObject().value("rule"), "field.origin");
    auto* undo = studio.findChild<QPushButton*>("mapUndo");
    ASSERT_TRUE(undo->isEnabled());
    undo->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), explainSample);
    EXPECT_EQ(hashFile(path).value(), sourceHash);
    EXPECT_EQ(pairs->item(2, 1)->text(), "bad");
}

namespace {
const QByteArray batchSample = "// BATCH_COMMENT\n{\"classname\" \"info_target\" \"origin\" \"bad-a\" "
                               "\"origin\" \"bad-b\" \"private\" \"BATCH_SECRET\"}";
QStringList batchFindingIds(MapDraft& draft) {
    QStringList result;
    const auto evidence = inspector::inspect(draft, {0});
    for (const auto& finding : evidence.value().findings)
        result.append(finding.toObject().value("findingId").toString());
    return result;
}
LocalConfig batchConfig(const Endpoint& endpoint, MapDraft& draft) {
    auto config = endpoint.config();
    config.task = LocalTask::RepairBatch;
    config.findingIds = batchFindingIds(draft);
    return config;
}
QJsonObject batchAnswer(const QJsonObject& context) {
    QJsonArray values;
    for (const auto& field : context.value("fields").toArray())
        values.append(QJsonObject{{"fieldId", field.toObject().value("fieldId")},
                                  {"value", values.isEmpty() ? "1 2 3" : "4 5 6"}});
    return {{"evidenceHash", context.value("evidenceHash")},
            {"reason", "Synthetic atomic batch"},
            {"values", values}};
}
} // namespace
TEST(LocalBatchRepair, ExactScopedPayloadAndOneReviewedTransactionWithPostCheck) {
    MapDraft draft(MapDocument::parse(batchSample).value());
    Broker broker(draft, {0});
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(batchAnswer(contextFromRequest(endpoint.body)))));
    };
    LocalRun run(broker, batchConfig(endpoint, draft));
    Outcome out;
    out.observe(run);
    run.start(true);
    ASSERT_TRUE(out.wait());
    ASSERT_TRUE(out.success) << out.result.toStdString();
    EXPECT_EQ(run.request().body, endpoint.body);
    EXPECT_FALSE(endpoint.body.contains("BATCH_SECRET"));
    EXPECT_FALSE(endpoint.body.contains("BATCH_COMMENT"));
    EXPECT_EQ(draft.document().originalBytes(), batchSample);
    const auto view = broker.proposal(out.result).value("result").toObject();
    ASSERT_EQ(view.value("diff").toArray().size(), 2);
    EXPECT_EQ(view.value("repairBatch").toObject().value("evidenceHash"),
              contextFromRequest(endpoint.body).value("evidenceHash"));
    const auto commit = broker.commitReviewed(out.result, view.value("diffDigest").toString());
    ASSERT_TRUE(commit.contains("result"));
    EXPECT_EQ(commit.value("result").toObject().value("postCheck").toObject().value("revision"), "1");
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), batchSample);
}
TEST(LocalBatchRepair, InvalidCoverageOrOneBadValueRejectsEntireModelReply) {
    for (int mode = 0; mode < 6; ++mode) {
        MapDraft draft(MapDocument::parse(batchSample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) {
            auto reply = batchAnswer(contextFromRequest(endpoint.body));
            auto values = reply.value("values").toArray();
            if (mode == 0)
                values.removeLast();
            if (mode == 1)
                values[1] = values[0];
            if (mode == 2)
                reply["evidenceHash"] = "forged";
            if (mode == 3)
                reply["ops"] = QJsonArray{};
            if (mode == 4) {
                auto value = values[1].toObject();
                value["value"] = "invalid";
                values[1] = value;
            }
            if (mode == 5) {
                auto value = values[1].toObject();
                value["fieldId"] = "999:999";
                values[1] = value;
            }
            reply["values"] = values;
            respond(socket, compact(completion(reply)));
        };
        LocalRun run(broker, batchConfig(endpoint, draft));
        Outcome out;
        out.observe(run);
        run.start(true);
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_FALSE(broker.valid());
        EXPECT_EQ(draft.document().originalBytes(), batchSample);
    }
}
TEST(LocalBatchRepair, ConsentTimeoutCancelAndVersionChangePreventPartialResults) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(batchSample).value());
        Broker broker(draft, {0});
        Endpoint endpoint;
        LocalRun run(broker, batchConfig(endpoint, draft));
        Outcome out;
        out.observe(run);
        run.start(mode != 0, mode == 1 ? 180 : 3000);
        if (mode > 0) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1000));
            if (mode == 2)
                run.cancel();
            if (mode == 3) {
                ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "9 9 9"}}));
                respond(endpoint.last, compact(completion(batchAnswer(contextFromRequest(endpoint.body)))));
            }
        }
        ASSERT_TRUE(out.wait());
        EXPECT_FALSE(out.success);
        EXPECT_EQ(draft.revision(), mode == 3 ? 1 : 0);
        EXPECT_EQ(endpoint.calls, mode == 0 ? 0 : 1);
    }
}
TEST(BatchRepairDesktop, ManualBatchCancelAtomicReviewPostCheckCloseAndUndo) {
    for (int mode = 0; mode < 3; ++mode) {
        MapDraft draft(MapDocument::parse(batchSample).value());
        RepairDialog dialog(draft, {0}, batchFindingIds(draft));
        dialog.show();
        auto* first = dialog.findChild<QLineEdit*>("repairBatchValue0");
        auto* second = dialog.findChild<QLineEdit*>("repairBatchValue1");
        auto* generate = dialog.findChild<QPushButton*>("repairGenerate");
        auto* apply = dialog.findChild<QPushButton*>("repairApply");
        ASSERT_TRUE(first && second);
        first->setText("1 2 3");
        generate->click();
        EXPECT_TRUE(dialog.findChild<QLabel*>("repairStatus")->text().contains("REPAIR_NOT_RESOLVED"));
        EXPECT_EQ(draft.document().originalBytes(), batchSample);
        EXPECT_FALSE(apply->isEnabled());
        second->setText("4 5 6");
        generate->click();
        ASSERT_TRUE(apply->isEnabled());
        EXPECT_EQ(dialog.findChild<QTableWidget*>("repairDiff")->rowCount(), 2);
        const auto before = qEnvironmentVariable("GAMS_P56_REVIEW_IMAGE");
        if (mode == 1 && !before.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(before));
        }
        if (mode == 0) {
            dialog.reject();
            EXPECT_EQ(draft.document().originalBytes(), batchSample);
            continue;
        }
        if (mode == 2)
            ASSERT_TRUE(draft.apply(0, {{PairAction::Set, 0, draft.pairId(0, 1), "origin", "9 9 9"}}));
        apply->click();
        if (mode == 2) {
            EXPECT_TRUE(dialog.findChild<QLabel*>("repairStatus")->text().contains("REVISION_CONFLICT"));
            EXPECT_FALSE(dialog.property("postCheck").isValid());
            continue;
        }
        EXPECT_EQ(draft.revision(), 1);
        EXPECT_FALSE(apply->isEnabled());
        const auto post = dialog.property("postCheck").toJsonObject();
        EXPECT_EQ(post.value("inputHash"), draft.document().sha256());
        ASSERT_TRUE(dialog.findChild<QLabel*>("repairPostSummary"));
        EXPECT_TRUE(dialog.findChild<QLabel*>("repairPostSummary")->text().contains("0 条目标规则仍报告"));
        const auto after = qEnvironmentVariable("GAMS_P56_POST_IMAGE");
        if (!after.isEmpty()) {
            QTest::qWait(30);
            EXPECT_TRUE(dialog.grab().save(after));
        }
        dialog.findChild<QPushButton*>("repairClose")->click();
        EXPECT_EQ(dialog.result(), QDialog::Accepted);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), batchSample);
    }
}
TEST(BatchRepairDesktop, ModelAuthorizationPreviewAndAppliedWindowCloseAreIndependent) {
    MapDraft draft(MapDocument::parse(batchSample).value());
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(batchAnswer(contextFromRequest(endpoint.body)))));
    };
    RepairDialog dialog(draft, {0}, batchFindingIds(draft));
    dialog.show();
    dialog.findChild<QCheckBox*>("repairLocal")->setChecked(true);
    dialog.findChild<QLineEdit*>("repairEndpoint")->setText(endpoint.url());
    dialog.findChild<QLineEdit*>("repairModel")->setText("synthetic-model");
    auto* share = dialog.findChild<QCheckBox*>("repairShare");
    auto* generate = dialog.findChild<QPushButton*>("repairGenerate");
    EXPECT_FALSE(generate->isEnabled());
    share->setChecked(true);
    dialog.findChild<QLineEdit*>("repairInstruction")->setText("修复两个坐标字段");
    EXPECT_FALSE(share->isChecked());
    EXPECT_FALSE(generate->isEnabled());
    const auto preview =
        QJsonDocument::fromJson(dialog.findChild<QPlainTextEdit*>("repairRequest")->toPlainText().toUtf8());
    share->setChecked(true);
    generate->click();
    auto* apply = dialog.findChild<QPushButton*>("repairApply");
    ASSERT_TRUE(QTest::qWaitFor([&] { return apply->isEnabled(); }, 4000));
    EXPECT_EQ(draft.revision(), 0);
    EXPECT_EQ(QJsonDocument::fromJson(endpoint.body), preview);
    apply->click();
    EXPECT_EQ(draft.revision(), 1);
    dialog.reject();
    EXPECT_EQ(dialog.result(), QDialog::Accepted); // Already applied: close is not a cancellation.
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), batchSample);
}
TEST(BatchRepairDesktop, MultipleDiagnosticsOnSameFieldProduceOneEditorAndOneOperation) {
    MapDraft draft(
        MapDocument::parse(
            "{\"classname\" \"node\" \"target\" \"bad\"}{\"classname\" \"node\" \"targetname\" \"7\"}")
            .value());
    inspector::Inputs inputs{FgdCatalog::parse("@PointClass = node [target(integer)]").value(), {}};
    const auto evidence = inspector::inspect(draft, {0, 1}, inputs).value();
    QStringList ids;
    for (const auto& finding : evidence.findings)
        ids.append(finding.toObject().value("findingId").toString());
    ASSERT_EQ(ids.size(), 2);
    RepairDialog dialog(draft, {0, 1}, ids, nullptr, inputs);
    dialog.show();
    ASSERT_EQ(dialog.findChild<QTableWidget*>("repairValues")->rowCount(), 1);
    dialog.findChild<QLineEdit*>("repairBatchValue0")->setText("7");
    dialog.findChild<QPushButton*>("repairGenerate")->click();
    EXPECT_EQ(dialog.findChild<QTableWidget*>("repairDiff")->rowCount(), 1);
    EXPECT_EQ(draft.revision(), 0);
}
TEST(BatchRepairDesktop, InspectorMultiSelectionAppliesRechecksReturnsAndUndoesWholeBatch) {
    QTemporaryDir dir;
    const auto path = dir.filePath("batch.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(batchSample);
    file.close();
    const auto hash = hashFile(path).value();
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll, watchdog;
    int stage = 0;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* active = QApplication::activeModalWidget();
        if (!active)
            return;
        if (stage == 0 && active->objectName() == "inspectorDialog") {
            stage = 1;
            QTimer::singleShot(0, active,
                               [active] { active->findChild<QPushButton*>("inspectorExplain")->click(); });
        } else if (stage == 1 && active->objectName() == "explanationDialog") {
            auto* table = active->findChild<QTableWidget*>("explainFindings");
            auto* batch = active->findChild<QPushButton*>("explainBatchRepair");
            EXPECT_FALSE(batch->isEnabled());
            table->selectAll();
            EXPECT_TRUE(batch->isEnabled());
            stage = 2;
            QTimer::singleShot(0, active, [batch] { batch->click(); });
        } else if (stage == 2 && active->objectName() == "repairDialog") {
            stage = 3;
            active->findChild<QLineEdit*>("repairBatchValue0")->setText("1 2 3");
            active->findChild<QLineEdit*>("repairBatchValue1")->setText("4 5 6");
            active->findChild<QPushButton*>("repairGenerate")->click();
            EXPECT_EQ(studio.draft()->revision(), 0);
            active->findChild<QPushButton*>("repairApply")->click();
        } else if (stage == 3 && active->objectName() == "repairDialog") {
            EXPECT_EQ(studio.draft()->revision(), 1);
            EXPECT_TRUE(active->property("postCheck").isValid());
            stage = 4;
            active->findChild<QPushButton*>("repairClose")->click();
        }
    });
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            d->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapInspector")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_EQ(stage, 4);
    EXPECT_EQ(studio.draft()->revision(), 1);
    auto* pairs = studio.findChild<QTableWidget*>("mapPairs");
    EXPECT_EQ(pairs->item(1, 1)->text(), "1 2 3");
    EXPECT_EQ(pairs->item(2, 1)->text(), "4 5 6");
    auto verifyHistory = [&](int count, const QString& relation) {
        bool seen = false;
        QTimer::singleShot(0, &studio, [&] {
            auto* history = dynamic_cast<RepairHistoryDialog*>(QApplication::activeModalWidget());
            EXPECT_TRUE(history);
            if (!history)
                return;
            seen = true;
            EXPECT_EQ(history->findChild<QTableWidget*>("repairHistoryRows")->rowCount(), count);
            if (count) {
                EXPECT_TRUE(history->findChild<QPlainTextEdit*>("repairHistoryPreview")
                                ->toPlainText()
                                .contains(relation));
                EXPECT_TRUE(history->exportSelected(dir.filePath(relation + ".json")));
            }
            history->reject();
        });
        studio.findChild<QPushButton*>("mapRepairHistory")->click();
        EXPECT_TRUE(seen);
    };
    verifyHistory(1, "ExactRevision");
    studio.findChild<QPushButton*>("mapUndo")->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), batchSample);
    verifyHistory(1, "DifferentContent");
    EXPECT_TRUE(studio.openMap(path));
    verifyHistory(0, {});
    EXPECT_EQ(hashFile(path).value(), hash);
}

namespace {
LocalConfig pointConfig(const Endpoint& endpoint) {
    return {endpoint.url(), "synthetic-model", "Create two linked markers", LocalTask::CreatePoints, {}};
}
QJsonObject pointOutput(const QByteArray& body) {
    const auto messages = QJsonDocument::fromJson(body).object().value("messages").toArray();
    const auto input =
        QJsonDocument::fromJson(messages[1].toObject().value("content").toString().toUtf8()).object();
    const auto context = input.value("context").toObject();
    QJsonArray entities;
    for (const auto& id : {"start", "finish"}) {
        QJsonArray links;
        if (QString(id) == "start")
            links.append(QJsonObject{{"key", "target"}, {"to", "finish"}});
        entities.append(
            QJsonObject{{"localId", id},
                        {"fields", QJsonArray{QJsonObject{{"key", "classname"}, {"value", "info_target"}},
                                              QJsonObject{{"key", "origin"}, {"value", "1 2 3"}}}},
                        {"links", links}});
    }
    return {{"contextHash", context.value("contextHash")},
            {"reason", "Synthetic model candidate"},
            {"entities", entities}};
}
void configurePoints(PointPlanDialog& dialog, const Endpoint& endpoint) {
    dialog.findChild<QCheckBox*>("pointPlanLocal")->setChecked(true);
    dialog.findChild<QLineEdit*>("pointPlanEndpoint")->setText(endpoint.url());
    dialog.findChild<QLineEdit*>("pointPlanModel")->setText("synthetic-model");
}
} // namespace
TEST(LocalPointPlan, ExactPreviewProvenanceAndHumanCommitWithoutSharingMapValues) {
    MapDraft draft(MapDocument::parse(sample).value());
    PointPlan plan(draft);
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(pointOutput(endpoint.body))));
    };
    LocalRun run(plan, pointConfig(endpoint), "group");
    Outcome outcome;
    outcome.observe(run);
    const auto preview = run.request().body;
    ASSERT_FALSE(preview.isEmpty());
    EXPECT_FALSE(preview.contains("PRIVATE_COMMENT"));
    EXPECT_FALSE(preview.contains("UNSELECTED_SECRET"));
    run.start(true);
    ASSERT_TRUE(outcome.wait());
    ASSERT_TRUE(outcome.success) << outcome.result.toStdString();
    EXPECT_EQ(endpoint.calls, 1);
    EXPECT_EQ(endpoint.body, preview);
    EXPECT_EQ(draft.document().originalBytes(), sample);
    const auto view = run.pointProposal();
    EXPECT_EQ(view.value("evidenceKind"), "local_model_point_plan");
    EXPECT_EQ(view.value("provider").toObject().value("requestHash").toString(),
              QString::fromLatin1(QCryptographicHash::hash(preview, QCryptographicHash::Sha256).toHex()));
    EXPECT_FALSE(plan.commitReviewed(outcome.result, view.value("diffDigest").toString(), false));
    ASSERT_TRUE(plan.commitReviewed(outcome.result, view.value("diffDigest").toString(), true));
    EXPECT_EQ(draft.firstValue(2, "target"), "group_finish");
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), sample);
}
TEST(LocalPointPlan, InvalidModelOutputsAreRevokedAndNeverPartiallyApplied) {
    for (int mode = 0; mode < 7; ++mode) {
        const auto bytes = sample + (mode == 6 ? QByteArray("{\"target\" \"group_finish\"}") : QByteArray{});
        MapDraft draft(MapDocument::parse(bytes).value());
        PointPlan plan(draft);
        Endpoint endpoint;
        endpoint.handler = [&](QTcpSocket* socket) {
            auto reply = pointOutput(endpoint.body);
            if (mode == 0)
                reply["contextHash"] = "forged";
            if (mode == 1)
                reply["prefix"] = "other";
            if (mode == 2)
                reply["ops"] = QJsonArray{};
            if (mode >= 3 && mode <= 5) {
                auto entities = reply.value("entities").toArray();
                auto item = entities[1].toObject();
                auto fields = item.value("fields").toArray();
                if (mode == 3)
                    fields[0] = QJsonObject{{"key", "classname"}, {"value", "func_door"}};
                if (mode == 4)
                    fields[1] = QJsonObject{{"key", "origin"}, {"value", "nan 0 0"}};
                if (mode == 5)
                    fields.append(QJsonObject{{"key", "target"}, {"value", "existing"}});
                item["fields"] = fields;
                entities[1] = item;
                reply["entities"] = entities;
            }
            respond(socket, compact(completion(reply)));
        };
        LocalRun run(plan, pointConfig(endpoint), "group");
        Outcome outcome;
        outcome.observe(run);
        run.start(true);
        ASSERT_TRUE(outcome.wait());
        EXPECT_FALSE(outcome.success) << mode;
        EXPECT_TRUE(run.pointProposal().isEmpty());
        EXPECT_FALSE(plan.modelContext("group"));
        EXPECT_EQ(draft.document().originalBytes(), bytes);
        EXPECT_FALSE(draft.canUndo());
    }
}
TEST(LocalPointPlan, ConsentTimeoutCancellationAndStaleDraftCannotCreateEntities) {
    for (int mode = 0; mode < 5; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        PointPlan plan(draft);
        Endpoint endpoint;
        LocalRun run(plan, pointConfig(endpoint), "group");
        Outcome outcome;
        outcome.observe(run);
        if (mode == 3)
            ASSERT_TRUE(draft.createPoint(0, {{"classname", "info_target"}}));
        run.start(mode != 0, mode == 1 ? 180 : 4000);
        if (mode == 2 || mode == 4) {
            ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1500));
            if (mode == 2)
                run.cancel();
            else {
                ASSERT_TRUE(draft.createPoint(0, {{"classname", "info_target"}}));
                respond(endpoint.last, compact(completion(pointOutput(endpoint.body))));
            }
        }
        ASSERT_TRUE(outcome.wait());
        EXPECT_FALSE(outcome.success) << mode;
        EXPECT_TRUE(run.pointProposal().isEmpty());
        EXPECT_FALSE(plan.modelContext("group"));
        EXPECT_EQ(endpoint.calls, (mode == 0 || mode == 3) ? 0 : 1);
        EXPECT_EQ(draft.document().entities().size(), (mode == 3 || mode == 4) ? 3 : 2);
        run.cancel();
        run.start(true);
        EXPECT_EQ(outcome.calls, 1);
    }
}
TEST(LocalPointPlan, RedirectOversizeServerFailureAndToolRepliesCannotEscapeReview) {
    for (int mode = 0; mode < 4; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        PointPlan plan(draft);
        Endpoint endpoint, other;
        endpoint.handler = [&](QTcpSocket* socket) {
            if (mode == 0)
                respond(socket, "{}", 302, "Location: " + other.url().toUtf8() + "\r\n");
            if (mode == 1)
                respond(socket, QByteArray(65537, 'x'));
            if (mode == 2)
                respond(socket, "{}", 500);
            if (mode == 3) {
                auto reply = completion(pointOutput(endpoint.body));
                auto choices = reply.value("choices").toArray();
                auto choice = choices[0].toObject();
                auto message = choice.value("message").toObject();
                message["tool_calls"] = QJsonArray{};
                choice["message"] = message;
                choices[0] = choice;
                reply["choices"] = choices;
                respond(socket, compact(reply));
            }
        };
        LocalRun run(plan, pointConfig(endpoint), "group");
        Outcome outcome;
        outcome.observe(run);
        run.start(true);
        ASSERT_TRUE(outcome.wait());
        EXPECT_FALSE(outcome.success);
        EXPECT_EQ(other.calls, 0);
        EXPECT_LE(run.receivedBytes(), 65537);
        EXPECT_FALSE(plan.modelContext("group"));
        EXPECT_EQ(draft.document().originalBytes(), sample);
    }
}
TEST(PointModelDesktop, ExplicitSharingExactPreviewImmutableReviewAndUndo) {
    MapDraft draft(MapDocument::parse(sample).value());
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(pointOutput(endpoint.body))));
    };
    PointPlanDialog dialog(draft);
    dialog.show();
    configurePoints(dialog, endpoint);
    auto* share = dialog.findChild<QCheckBox*>("pointPlanShare");
    auto* preview = dialog.findChild<QPushButton*>("pointPlanPreview");
    auto* ack = dialog.findChild<QCheckBox*>("pointPlanAcknowledge");
    auto* apply = dialog.findChild<QPushButton*>("pointPlanApply");
    EXPECT_FALSE(preview->isEnabled());
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_FALSE(dialog.findChild<QTableWidget*>("pointPlanRows")->isVisible());
    for (const auto& field : {"pointPlanPrefix", "pointPlanModel", "pointPlanInstruction"}) {
        share->setChecked(true);
        auto* input = dialog.findChild<QLineEdit*>(field);
        input->setText(input->text() + "x");
        EXPECT_FALSE(share->isChecked());
        EXPECT_FALSE(preview->isEnabled());
    }
    const auto request =
        QJsonDocument::fromJson(dialog.findChild<QPlainTextEdit*>("pointPlanRequest")->toPlainText().toUtf8());
    const auto requestImage = qEnvironmentVariable("GAMS_P59_REQUEST_IMAGE");
    if (!requestImage.isEmpty()) {
        QTest::qWait(30);
        EXPECT_TRUE(dialog.grab().save(requestImage));
    }
    share->setChecked(true);
    preview->click();
    ASSERT_TRUE(QTest::qWaitFor([&] { return ack->isEnabled(); }, 4000));
    EXPECT_EQ(QJsonDocument::fromJson(endpoint.body), request);
    EXPECT_EQ(draft.revision(), 0);
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_FALSE(dialog.findChild<QLineEdit*>("pointPlanPrefix")->isEnabled());
    EXPECT_EQ(dialog.findChild<QTableWidget*>("pointPlanDiff")->rowCount(), 7);
    EXPECT_TRUE(
        dialog.findChild<QPlainTextEdit*>("pointPlanSource")->toPlainText().contains("local_model_point_plan"));
    const auto reviewImage = qEnvironmentVariable("GAMS_P59_REVIEW_IMAGE");
    if (!reviewImage.isEmpty()) {
        QTest::qWait(30);
        EXPECT_TRUE(dialog.grab().save(reviewImage));
    }
    ack->setChecked(true);
    apply->click();
    EXPECT_EQ(draft.document().entities().size(), 4);
    EXPECT_EQ(draft.firstValue(2, "target"), "gams_groupx_finish");
    EXPECT_EQ(dialog.property("postCheck").toJsonObject().value("inputHash"), draft.document().sha256());
    dialog.findChild<QPushButton*>("pointPlanClose")->click();
    EXPECT_EQ(dialog.result(), QDialog::Accepted);
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), sample);
}
TEST(PointModelDesktop, CancelOrFailureLeavesDraftUntouchedAndManualModeStillWorks) {
    for (int mode = 0; mode < 2; ++mode) {
        MapDraft draft(MapDocument::parse(sample).value());
        Endpoint endpoint;
        if (mode == 1)
            endpoint.handler = [&](QTcpSocket* socket) { respond(socket, "{}", 500); };
        {
            PointPlanDialog dialog(draft);
            dialog.show();
            configurePoints(dialog, endpoint);
            dialog.findChild<QCheckBox*>("pointPlanShare")->setChecked(true);
            dialog.findChild<QPushButton*>("pointPlanPreview")->click();
            ASSERT_TRUE(QTest::qWaitFor([&] { return endpoint.calls == 1; }, 1500));
            if (mode == 1)
                ASSERT_TRUE(QTest::qWaitFor(
                    [&] { return dialog.findChild<QLabel*>("pointPlanStatus")->text().contains("HTTP_ERROR"); },
                    2000));
            EXPECT_FALSE(dialog.findChild<QPushButton*>("pointPlanApply")->isEnabled());
            dialog.reject();
        }
        EXPECT_EQ(draft.document().originalBytes(), sample);
        PointPlanDialog manual(draft);
        manual.findChild<QPushButton*>("pointPlanPreview")->click();
        EXPECT_TRUE(manual.findChild<QCheckBox*>("pointPlanAcknowledge")->isEnabled());
        EXPECT_EQ(endpoint.calls, 1);
        EXPECT_EQ(draft.revision(), 0);
    }
}
TEST(PointModelDesktop, EditorAppliesModelGroupSelectsNewEntitiesAndPreservesSource) {
    QTemporaryDir dir;
    const auto path = dir.filePath("source.map");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(sample);
    file.close();
    const auto hash = hashFile(path).value();
    Endpoint endpoint;
    endpoint.handler = [&](QTcpSocket* socket) {
        respond(socket, compact(completion(pointOutput(endpoint.body))));
    };
    EntityStudio studio;
    ASSERT_TRUE(studio.openMap(path));
    studio.show();
    QTimer poll, watchdog;
    int stage = 0;
    QObject::connect(&poll, &QTimer::timeout, &studio, [&] {
        auto* dialog = dynamic_cast<PointPlanDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (stage == 0) {
            stage = 1;
            configurePoints(*dialog, endpoint);
            dialog->findChild<QCheckBox*>("pointPlanShare")->setChecked(true);
            dialog->findChild<QPushButton*>("pointPlanPreview")->click();
        } else if (stage == 1 && dialog->findChild<QCheckBox*>("pointPlanAcknowledge")->isEnabled()) {
            stage = 2;
            dialog->findChild<QCheckBox*>("pointPlanAcknowledge")->setChecked(true);
            dialog->findChild<QPushButton*>("pointPlanApply")->click();
        } else if (stage == 2) {
            stage = 3;
            EXPECT_TRUE(dialog->property("postCheck").isValid());
            dialog->findChild<QPushButton*>("pointPlanClose")->click();
        }
    });
    QObject::connect(&watchdog, &QTimer::timeout, &studio, [] {
        if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            d->reject();
    });
    poll.start(20);
    watchdog.start(5000);
    studio.findChild<QPushButton*>("mapPointPlan")->click();
    poll.stop();
    watchdog.stop();
    ASSERT_EQ(stage, 3);
    EXPECT_EQ(studio.draft()->document().entities().size(), 4);
    EXPECT_GT(studio.findChild<QTableWidget*>("mapPairs")->rowCount(), 0);
    studio.findChild<QPushButton*>("mapUndo")->click();
    EXPECT_EQ(studio.draft()->document().originalBytes(), sample);
    studio.findChild<QPushButton*>("mapRedo")->click();
    EXPECT_EQ(studio.draft()->document().entities().size(), 4);
    EXPECT_EQ(hashFile(path).value(), hash);
}
