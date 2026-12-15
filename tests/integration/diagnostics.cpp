#include "apps/desktop/diagnostics.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSslConfiguration>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QUrlQuery>
#include <gtest/gtest.h>

namespace gams::diagnostics {
TEST(Diagnostics, LocalOnlyAndDomesticRequest) {
    Window window;
    auto* action = window.findChild<QAction*>("openSystemInfo");
    ASSERT_TRUE(action);
    action->trigger();
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    ASSERT_TRUE(dialog);
    auto* preview = dialog->findChild<QPlainTextEdit*>("diagnosticPreview");
    ASSERT_TRUE(preview);
    const auto device = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object()["device"].toObject();
    EXPECT_EQ(device.keys(), QStringList({"cpu", "driver", "gpu", "hz", "os", "ramGiB", "renderer",
                                          "scale", "screen", "threads", "vulkan"}));
    EXPECT_FALSE(dialog->findChild<QNetworkAccessManager*>());
    dialog->reject();
    const auto req = domesticRequest();
    EXPECT_EQ(req.url(), QUrl("https://114.55.10.104/gams/feedback/v1"));
    EXPECT_EQ(req.rawHeader("X-GAMS-Region"), "CN");
    EXPECT_EQ(req.sslConfiguration().caCertificates().size(), 1);
    EXPECT_EQ(req.sslConfiguration().peerVerifyMode(), QSslSocket::VerifyPeer);
    EXPECT_EQ(req.attribute(QNetworkRequest::RedirectPolicyAttribute).toInt(), QNetworkRequest::ManualRedirectPolicy);
}

TEST(Diagnostics, NoAutomaticSubmissionAndGitHubDraftIsExact) {
    QWidget parent;
    QTextBrowser receiver;
    QSignalSpy opened(&receiver, &QTextBrowser::anchorClicked);
    QDesktopServices::setUrlHandler("https", &receiver, "anchorClicked");
    const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
    for (bool crash : {false, true}) {
        showReport(&parent, crash ? QJsonObject{{"exit", "unclean"}, {"previousBuild", "0.1.0 x64"}} : QJsonObject{});
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto* preview = dialog->findChild<QPlainTextEdit*>("diagnosticPreview");
        auto* region = dialog->findChild<QComboBox*>("reportRegion");
        auto* attach = dialog->findChild<QCheckBox*>("attachDevice");
        auto* message = dialog->findChild<QPlainTextEdit*>("reportDescription");
        auto* send = dialog->findChild<QPushButton*>("submitReport");
        auto* direct = dialog->findChild<QCheckBox*>("reportDirect");
        ASSERT_TRUE(preview && region && attach && message && send && direct);
        EXPECT_TRUE(direct->isHidden());
        EXPECT_FALSE(attach->isChecked());
        EXPECT_FALSE(send->isEnabled());
        EXPECT_FALSE(preview->toPlainText().contains("device"));
        EXPECT_EQ(preview->toPlainText().contains("previousBuild"), crash);
        region->setCurrentIndex(1);
        EXPECT_FALSE(direct->isChecked());
        direct->setChecked(true);
        EXPECT_EQ(send->isEnabled(), crash);
        message->setPlainText("C:\\Users\\Someone\\private.map");
        EXPECT_FALSE(send->isEnabled());
        message->setPlainText("Synthetic 90% + & # 中文");
        EXPECT_TRUE(send->isEnabled());
        attach->setChecked(true);
        EXPECT_TRUE(preview->toPlainText().contains("device"));
        attach->setChecked(false);
        EXPECT_FALSE(preview->toPlainText().contains("device"));
        region->setCurrentIndex(2);
        EXPECT_TRUE(direct->isHidden());
        EXPECT_FALSE(direct->isChecked());
        EXPECT_TRUE(opened.isEmpty());
        EXPECT_FALSE(dialog->findChild<QNetworkAccessManager*>());
        const auto body = preview->toPlainText();
        send->click();
        ASSERT_EQ(opened.size(), 1);
        const auto url = opened.takeFirst().first().toUrl();
        EXPECT_EQ(url.adjusted(QUrl::RemoveQuery), QUrl("https://github.com/Und77c/GoldSrc_AI_Map_Studio/issues/new"));
        EXPECT_EQ(QUrlQuery(url).queryItemValue("body", QUrl::FullyDecoded), body);
    }
}

TEST(Diagnostics, RejectsCommonPrivateStrings) {
    for (auto text : {"user@example.org", "a.bsp", "/home/name", "12345678901", "1.2.3.4", "password=secret"})
        EXPECT_FALSE(safeDescription(text));
    EXPECT_FALSE(safeDescription(QString(241, 'a')));
    EXPECT_TRUE(safeDescription("F5 卡顿\n缩放时闪烁"));
}

#ifdef Q_OS_WIN
TEST(Diagnostics, CleanCloseConcurrentInstanceAndOneTimeIncident) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const auto version = QCoreApplication::applicationVersion();
    const auto restore = qScopeGuard([=] { QCoreApplication::setApplicationVersion(version); });
    QCoreApplication::setApplicationVersion("0.1.0-beta.18");
    QFile busy(dir.filePath("run-active.flag"));
    ASSERT_TRUE(busy.open(QIODevice::WriteOnly));
    busy.write("0.1.0-beta.17 x86\n");
    busy.flush();
    {
        Session session(dir.path());
        EXPECT_TRUE(session.previous.isEmpty());
        EXPECT_EQ(QDir(dir.path()).entryList({"*.flag"}, QDir::Files).size(), 2);
    }
    busy.close();
    {
        Session session(dir.path());
        EXPECT_EQ(session.previous.value("exit"), "unclean");
        EXPECT_EQ(session.previous.value("previousBuild"), "0.1.0-beta.17 x86");
    }
    EXPECT_TRUE(QDir(dir.path()).entryList({"*.flag"}, QDir::Files).isEmpty());
    QFile stale(dir.filePath("run-old.flag"));
    ASSERT_TRUE(stale.open(QIODevice::WriteOnly));
    stale.write("0.1.0 x64\n\005\000\000\300", 14);
    stale.close();
    Session session(dir.path());
    EXPECT_EQ(session.previous.value("exit"), "0xc0000005");
}
#endif

TEST(Diagnostics, FeedbackMenuKeepsCategoryAndCancelDoesNotSend) {
    Window window;
    auto* action = window.findChild<QAction*>("openFeedback");
    ASSERT_TRUE(action);
    action->trigger();
    auto* chooser = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    ASSERT_TRUE(chooser);
    auto* category = chooser->findChild<QComboBox*>("feedbackCategory");
    auto* button = chooser->findChild<QPushButton*>("openDiagnosticFeedback");
    ASSERT_TRUE(category && button);
    category->setCurrentIndex(0);
    button->click();
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    ASSERT_TRUE(dialog);
    auto* preview = dialog->findChild<QPlainTextEdit*>("diagnosticPreview");
    ASSERT_TRUE(preview);
    const auto body = QJsonDocument::fromJson(preview->toPlainText().toUtf8()).object();
    EXPECT_EQ(body.value("kind"), "compiler");
    EXPECT_FALSE(body.contains("device"));
    EXPECT_FALSE(dialog->findChild<QNetworkAccessManager*>());
    dialog->reject();
    EXPECT_FALSE(QApplication::activeModalWidget());
}
} // namespace gams::diagnostics
