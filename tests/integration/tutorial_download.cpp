#include "apps/desktop/tutorial_download.h"
#include "apps/desktop/tutorial_library.h"
#include "apps/desktop/tutorial_pages.h"
#include "services/tutorials/package.h"
#include "services/tutorials/reading.h"
#include <QtCore/private/qzipwriter_p.h>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <gtest/gtest.h>

namespace {
const QString leak = "https://twhl.info/wiki/page/Tutorial:_How_to_fix_those_leaks";
QByteArray sha(const QByteArray& bytes) { return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex(); }
QByteArray syntheticZip() {
    QByteArray contents;
    QBuffer buffer(&contents);
    buffer.open(QIODevice::WriteOnly);
    QZipWriter zip(&buffer);
    const QString body = "Original world brush";
    QJsonObject page{{"format","markdown"},{"body",body}};
    QJsonObject pack{{"version",1},{"pages",QJsonObject{{leak,page}}},{"images",QJsonObject{}}};
    QJsonObject translation{{"language","zh-CN"},{"sources",QJsonObject{{leak,QString::fromLatin1(sha(body.toUtf8()))}}},
                            {"articles",QJsonObject{{leak,"<p>测试世界固体</p>"}}}};
    zip.addFile("tutorial-pages.json",QJsonDocument(pack).toJson());
    zip.addFile("translations/zh-CN.json",QJsonDocument(translation).toJson());
    zip.close();
    return contents;
}

TEST(TutorialDownload, AtomicInstallCanBeRepeatedAndRejectsDamageOrCancellation) {
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    auto bytes = syntheticZip();
    QFile file(root.filePath("test.zip"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(bytes); file.close();
    std::atomic_bool cancelled{false};
    const auto install = [&](const QByteArray& pin) {
        return gams::tutorials::installPackage(file.fileName(),root.filePath("packs"),pin,cancelled);
    };
    EXPECT_TRUE(install(QByteArray(64,'0')).manifest.isEmpty());
    const auto first = install(sha(bytes));
    ASSERT_FALSE(first.manifest.isEmpty()) << first.error.toStdString();
    EXPECT_EQ(install(sha(bytes)).manifest,first.manifest);
    gams::TutorialPages pages;
    ASSERT_TRUE(pages.open(first.manifest));
    EXPECT_TRUE(pages.translated(leak,"zh-CN"));
    EXPECT_TRUE(pages.body(leak,"zh-CN").contains("测试世界固体"));
    cancelled = true;
    EXPECT_TRUE(install(sha(bytes)).manifest.isEmpty());
    EXPECT_TRUE(QFileInfo::exists(first.manifest));
}

TEST(TutorialDownload, DialogDownloadsFromHttpAndInstallsWithoutUnzippingByHand) {
    QTemporaryDir root;
    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost,0));
    auto bytes = syntheticZip();
    QObject::connect(&server,&QTcpServer::newConnection,&server,[&]{
        auto* socket = server.nextPendingConnection();
        QObject::connect(socket,&QTcpSocket::readyRead,socket,[socket,bytes] {
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
                          QByteArray::number(bytes.size()) + "\r\n\r\n" + bytes);
            socket->disconnectFromHost();
        });
    });
    QJsonObject release{{"url",QString("http://127.0.0.1:%1/tutorial.zip").arg(server.serverPort())},
                        {"bytes",bytes.size()},{"sha256",QString::fromLatin1(sha(bytes))}};
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer,&QTimer::timeout,[]{if (auto* w=qobject_cast<QDialog*>(QApplication::activeModalWidget())) w->reject();});
    timer.start(10000);
    QTimer::singleShot(0,[&]{
        auto* dialog=QApplication::activeModalWidget();
        dialog->findChild<QLineEdit*>("tutorialDownloadUrl")->setText(release["url"].toString());
        dialog->findChild<QPushButton*>("tutorialDownloadStart")->click();
    });
    auto path = gams::downloadTutorialPackage(nullptr,root.path(),
                     gams::tutorials::catalog()["labels"].toObject()["en"].toObject(),release);
    ASSERT_TRUE(QFileInfo::exists(path));
}

TEST(TutorialDownload, CancellingAfterReceivingBytesLeavesPreviousInstallationAlone) {
    QTemporaryDir root;
    const QByteArray bytes = syntheticZip();
    QTcpServer server;
    ASSERT_TRUE(server.listen(QHostAddress::LocalHost,0));
    bool sent = false;
    QDialog* downloading = nullptr;
    QObject::connect(&server,&QTcpServer::newConnection,&server,[&] {
        auto* socket = server.nextPendingConnection();
        QObject::connect(socket,&QTcpSocket::readyRead,socket,[&,socket] {
            socket->readAll();
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(bytes.size())
                          + "\r\n\r\n" + bytes.left(8));
            socket->flush();
            sent = true;
            QTimer::singleShot(50,downloading,&QDialog::reject);
        });
    });
    QJsonObject release{{"url",QString("http://127.0.0.1:%1/partial.zip").arg(server.serverPort())},
                        {"bytes",bytes.size()},{"sha256",QString::fromLatin1(sha(bytes))}};
    QFile prior(root.filePath("previous"));
    ASSERT_TRUE(prior.open(QIODevice::WriteOnly));
    prior.write("keep"); prior.close();
    QTimer::singleShot(0,[&] {
        downloading = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        downloading->findChild<QLineEdit*>("tutorialDownloadUrl")->setText(release["url"].toString());
        QTimer::singleShot(10000,downloading,&QDialog::reject);
        downloading->findChild<QPushButton*>("tutorialDownloadStart")->click();
    });
    EXPECT_TRUE(gams::downloadTutorialPackage(nullptr,root.path(),
                gams::tutorials::catalog()["labels"].toObject()["en"].toObject(),release).isEmpty());
    EXPECT_TRUE(sent);
    EXPECT_EQ(QDir(root.path()).entryList(QDir::AllEntries|QDir::NoDotAndDotDot),QStringList{"previous"});
}

TEST(TutorialDownload, PublishedPackageThroughRealDialogAndOfflineLanguageSwitch) {
    if (!qEnvironmentVariableIsSet("GAMS_VERIFY_TUTORIAL_RELEASE")) GTEST_SKIP();
    QTemporaryDir root;
    gams::TutorialLibrary window(nullptr,root.path());
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto prior = prefs.value("tutorials/language");
    const auto restore = qScopeGuard([&] {
        if (prior.isValid()) prefs.setValue("tutorials/language",prior); else prefs.remove("tutorials/language");
    });
    auto* lang = window.findChild<QComboBox*>("tutorialLanguage");
    auto* reader = window.findChild<QTextBrowser*>("tutorialReader");
    auto* original = window.findChild<QCheckBox*>("tutorialOriginal");
    lang->setCurrentIndex(0);
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline,&QTimer::timeout,[]{if (auto* w=qobject_cast<QDialog*>(QApplication::activeModalWidget())) w->reject();});
    deadline.start(900000);
    QTimer check;
    QObject::connect(&check,&QTimer::timeout,[]{
        if (auto* w=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            for (auto* info : w->findChildren<QLabel*>()) if (info->text().startsWith("下载失败")) {
                ADD_FAILURE() << info->text().toStdString();
                w->reject();
                break;
            }
        }
    });
    check.start(500);
    QTimer::singleShot(0,[]{
        QApplication::activeModalWidget()->findChild<QPushButton*>("tutorialDownloadStart")->click();
    });
    window.findChild<QPushButton*>("tutorialDownload")->click();
    ASSERT_TRUE(original->isEnabled());
    EXPECT_TRUE(reader->toPlainText().contains("沿线前进"));
    EXPECT_TRUE(reader->toPlainText().contains("中文校订全文"));
    original->setChecked(true);
    EXPECT_TRUE(reader->toPlainText().contains("playable map space",Qt::CaseInsensitive));
    original->setChecked(false);
    for (const int i : {2,3,4}) {
        lang->setCurrentIndex(i);
        EXPECT_TRUE(original->isEnabled());
        EXPECT_GT(reader->toPlainText().count(QChar::ObjectReplacementCharacter), 10);
    }
}
} // namespace
