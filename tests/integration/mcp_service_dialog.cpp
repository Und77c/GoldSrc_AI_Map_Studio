#include "apps/desktop/window.h"
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QJsonDocument>
#include <QMenu>
#include <QMenuBar>
#include <QNetworkProxy>
#include <QJsonArray>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPushButton>
#include <QSpinBox>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>
#include "apps/desktop/ui_language.h"
#include <QDesktopServices>
#include <QSignalSpy>
#include <QScopeGuard>
#include <algorithm>
#include <gtest/gtest.h>

TEST(McpExtension, ExtensionsMenuOpensAndResumesWorkingService) {
    gams::Window editor;
    auto* action = editor.findChild<QAction*>("openMcpService");
    ASSERT_TRUE(action);
    EXPECT_FALSE(editor.findChild<QWidget*>("editorAiDock"));
    EXPECT_FALSE(editor.findChild<QWidget*>("assistantTutorials"));
    EXPECT_FALSE(editor.findChild<QWidget*>("mapAiProposal"));
    EXPECT_FALSE(QFile::exists(":/tutorials/catalog.json"));
    bool inMenu = false;
    for (auto* menu : editor.menuBar()->findChildren<QMenu*>()) inMenu |= menu->actions().contains(action);
    ASSERT_TRUE(inMenu);
    action->trigger();
    auto* dialog = editor.findChild<QDialog*>("mcpServiceDialog");
    ASSERT_TRUE(dialog && dialog->isVisible());
    auto* start = dialog->findChild<QPushButton*>("mcpStart");
    auto* stop = dialog->findChild<QPushButton*>("mcpStop");
    auto* address = dialog->findChild<QLineEdit*>("mcpEndpoint");
    auto* port = dialog->findChild<QSpinBox*>("mcpPort");
    auto* stdio = dialog->findChild<QPushButton*>("mcpStdio");
    ASSERT_TRUE(start && stop && port && address && stdio && stdio->isEnabled());
    auto* clipboard = QApplication::clipboard();
    auto savedText = clipboard->text();
    stdio->click();
    auto config = QJsonDocument::fromJson(clipboard->text().toUtf8()).object();
    clipboard->setText(savedText);
    auto command = config["mcpServers"].toObject()["gams-map-studio"].toObject()["command"].toString();
    ASSERT_TRUE(QFileInfo(command).isAbsolute() && QFileInfo(command).isFile());
    QTcpServer reserved;
    ASSERT_TRUE(reserved.listen(QHostAddress::LocalHost, 0));
    port->setValue(reserved.serverPort());
    start->click();
    ASSERT_TRUE(QTest::qWaitFor([&]{ return start->isEnabled(); }, 15000));
    ASSERT_TRUE(address->text().isEmpty());
    reserved.close();
    start->click();
    ASSERT_TRUE(QTest::qWaitFor([&]{ return stop->isEnabled(); }, 15000));
    const QUrl url(address->text());
    dialog->close();
    action->trigger();
    EXPECT_TRUE(dialog->isVisible() && dialog->findChild<QLineEdit*>("mcpEndpoint")->text() == url.toString());
    QNetworkAccessManager net;
    net.setProxy(QNetworkProxy::NoProxy);
    auto post = [&](QJsonObject body, const QByteArray& origin = {}) {
        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        req.setRawHeader("Accept","application/json, text/event-stream");
        if (!origin.isEmpty()) req.setRawHeader("Origin", origin);
        QNetworkReply* reply = net.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
        EXPECT_TRUE(QTest::qWaitFor([&]{return reply->isFinished();}, 15000));
        return reply;
    };
    QJsonObject msg{{"jsonrpc","2.0"},{"id",1},{"method","initialize"},
        {"params",QJsonObject{{"protocolVersion","2025-11-25"},{"capabilities",QJsonObject{}},
                              {"clientInfo",QJsonObject{{"name","qa"},{"version","1"}}}}}};
    ASSERT_EQ(post(msg,"https://unrelated.invalid")->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),403);
    ASSERT_EQ(QJsonDocument::fromJson(post(msg)->readAll()).object()["result"].toObject()["protocolVersion"],"2025-11-25");
    ASSERT_EQ(post({{"jsonrpc","2.0"},{"method","notifications/initialized"}})->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),202);
    msg["method"] = "tools/list";
    ASSERT_EQ(QJsonDocument::fromJson(post(msg)->readAll()).object()["result"].toObject()["tools"].toArray().size(),3);
    QTemporaryDir temp;
    QFile map(temp.filePath("sample.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    map.write("{\n\"classname\" \"worldspawn\"\n}\n");
    map.close();
    msg["method"] = "tools/call";
    msg["params"] = QJsonObject{{"name","inspect_map"},{"arguments",QJsonObject{{"path",map.fileName()}}}};
    const auto result = QJsonDocument::fromJson(post(msg)->readAll()).object()["result"].toObject();
    ASSERT_FALSE(result["isError"].toBool(true));
    const auto json = result["content"].toArray().first().toObject()["text"].toString().toUtf8();
    EXPECT_EQ(QJsonDocument::fromJson(json).object()["entities"].toInt(),1);
    stop->click();
    ASSERT_TRUE(QTest::qWaitFor([&]{return start->isEnabled();},15000));
    EXPECT_TRUE(address->text().isEmpty());
    EXPECT_TRUE(reserved.listen(QHostAddress::LocalHost, quint16(port->value())));
}

TEST(EditorHelp, MappingWebsitesOpenInDefaultBrowser) {
    gams::Window editor;
    auto* manual = editor.findChild<QAction*>("openReferenceManual");
    ASSERT_TRUE(manual);
    auto* help = qobject_cast<QMenu*>(manual->parent());
    ASSERT_TRUE(help);
    QTextBrowser receiver;
    QSignalSpy opened(&receiver, &QTextBrowser::anchorClicked);
    QDesktopServices::setUrlHandler("https", &receiver, "anchorClicked");
    const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
    for (const auto& [name, address] : {std::pair{"The303", "https://www.the303.org/"},
                                       std::pair{"TWHL", "https://twhl.info/"}}) {
        const auto actions = help->actions();
        const auto action = std::find_if(actions.begin(), actions.end(), [name](QAction* item) {
            return item->text() == name;
        });
        ASSERT_NE(action, actions.end());
        (*action)->trigger();
        ASSERT_EQ(opened.size(), 1);
        EXPECT_EQ(opened.takeFirst().first().toUrl(), QUrl(address));
    }
}

TEST(EditorHelp, FeedbackOpensCategorizedIssueOrEmailDraft) {
    gams::Window editor;
    auto* manual = editor.findChild<QAction*>("openReferenceManual");
    ASSERT_TRUE(manual);
    auto* help = qobject_cast<QMenu*>(manual->parent());
    ASSERT_TRUE(help);
    auto* feedback = help->findChild<QAction*>("openFeedback");
    ASSERT_TRUE(feedback && help->actions().contains(feedback));

    QTextBrowser receiver;
    QSignalSpy opened(&receiver, &QTextBrowser::anchorClicked);
    QDesktopServices::setUrlHandler("https", &receiver, "anchorClicked");
    QDesktopServices::setUrlHandler("mailto", &receiver, "anchorClicked");
    const auto restore = qScopeGuard([] {
        QDesktopServices::unsetUrlHandler("https");
        QDesktopServices::unsetUrlHandler("mailto");
    });
    const QList<QPair<QString, QString>> templates{
        {gams::uiText("编译器问题"), gams::uiText("在哪个编译阶段报错？（CSG / BSP / VIS / RAD）\n\n请粘贴该阶段的报错日志：\n")},
        {gams::uiText("功能问题"), gams::uiText("复现步骤：\n1. \n2. \n\n预期结果：\n\n实际结果：\n")},
        {gams::uiText("功能提议"), gams::uiText("希望增加什么功能？\n\n你会在什么情况下使用它？\n")},
        {gams::uiText("其他"), gams::uiText("请描述你想反馈的事情：\n")}
    };
    for (const auto& [category, body] : templates) {
        for (const bool email : {false, true}) {
            feedback->trigger();
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto* combo = dialog->findChild<QComboBox*>("feedbackCategory");
            auto* button = dialog->findChild<QPushButton*>(email ? "feedbackEmail" : "feedbackGitHub");
            ASSERT_TRUE(combo && button);
            ASSERT_EQ(combo->count(), templates.size());
            combo->setCurrentText(category);
            ASSERT_EQ(combo->currentText(), category);
            ASSERT_TRUE(opened.isEmpty());
            button->click();
            ASSERT_EQ(opened.size(), 1);
            const auto url = opened.takeFirst().first().toUrl();
            EXPECT_EQ(url.adjusted(QUrl::RemoveQuery), email ? QUrl("mailto:q529545453@gmail.com")
                : QUrl("https://github.com/Und77c/GoldSrc_AI_Map_Studio/issues/new"));
            const QUrlQuery query(QUrl::fromEncoded(url.toEncoded()));
            EXPECT_EQ(query.queryItemValue(email ? "subject" : "title", QUrl::FullyDecoded),
                      QStringLiteral("[%1]").arg(category));
            const auto expectedBody = email ? QString(body).replace(u'\n', QStringLiteral("\r\n")) : body;
            EXPECT_EQ(query.queryItemValue("body", QUrl::FullyDecoded), expectedBody);
            EXPECT_FALSE(dialog->isVisible());
        }
    }
}
