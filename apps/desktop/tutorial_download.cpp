#include "tutorial_download.h"
#include "services/tutorials/package.h"
#include <QDialog>
#include <QFile>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <algorithm>
#include <memory>

namespace gams {
QString downloadTutorialPackage(QWidget* parent, const QString& installRoot, const QJsonObject& labels,
                                const QJsonObject& release) {
    const auto label = [&](const char* key) { return labels[key].toString(); };
    const auto sha = release["sha256"].toString().toLatin1();
    const auto size = release["bytes"].toInteger();
    QDialog dialog(parent);
    dialog.setObjectName("tutorialDownloadDialog");
    dialog.setWindowTitle(label("download"));
    dialog.setMinimumWidth(510);
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    const auto defaultUrl = release["url"].toString();
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(label("downloadSource")));
    auto* url = new QLineEdit(prefs.value("tutorials/mirror/" + QString::fromLatin1(sha), defaultUrl).toString());
    url->setObjectName("tutorialDownloadUrl");
    layout->addWidget(url);
    auto* status = new QLabel(label("packageSize").arg(QString::number(size / 1000000.0, 'f', 1)));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* progress = new QProgressBar;
    progress->setRange(0,100);
    progress->setValue(0);
    layout->addWidget(progress);
    auto* buttons = new QHBoxLayout;
    auto* start = new QPushButton(label("downloadInstall"));
    start->setObjectName("tutorialDownloadStart");
    auto* close = new QPushButton(label("downloadCancel"));
    buttons->addStretch();
    buttons->addWidget(start);
    buttons->addWidget(close);
    layout->addLayout(buttons);
    QString installed;
    QNetworkAccessManager network;
    const auto cancelled = std::make_shared<std::atomic_bool>(false);
    QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(&dialog, &QDialog::rejected, &dialog, [cancelled] { *cancelled = true; });
    const auto error = [&](const QString& message) {
        status->setText(label("downloadFailed").arg(message));
        progress->setRange(0,100);
        progress->setValue(0);
        start->setEnabled(true);
        url->setEnabled(true);
    };
    QObject::connect(start, &QPushButton::clicked, &dialog, [&] {
        const QUrl address(url->text().trimmed(), QUrl::StrictMode);
        if (!address.isValid() || address.host().isEmpty() || !address.userInfo().isEmpty() ||
            (address.scheme() != "https" && address.scheme() != "http") ||
            !QRegularExpression("^[0-9a-f]{64}$").match(QString::fromLatin1(sha)).hasMatch() ||
            size < 1 || size > 1024LL*1024*1024) {
            error(label("downloadInvalid"));
            return;
        }
        auto temp = std::make_shared<QTemporaryDir>();
        auto output = std::make_shared<QFile>(temp->filePath("tutorial.zip"));
        if (!temp->isValid() || !output->open(QIODevice::WriteOnly)) { error(output->errorString()); return; }
        url->setEnabled(false);
        start->setEnabled(false);
        status->setText(label("downloading"));
        QNetworkRequest request(address);
        // Some proxies buffer this large archive before delivering the first byte.
        request.setTransferTimeout(180000);
        auto* reply = network.get(request);
        reply->setReadBufferSize(1024*1024);
        QObject::connect(&dialog, &QDialog::rejected, reply, &QNetworkReply::abort);
        auto drain = [reply, output, size] {
            const auto bytes = reply->readAll();
            if (output->size() + bytes.size() > size || output->write(bytes) != bytes.size()) reply->abort();
        };
        QObject::connect(reply, &QIODevice::readyRead, &dialog, drain);
        QObject::connect(reply, &QNetworkReply::downloadProgress, &dialog, [progress,size](qint64 received,qint64) {
            progress->setValue(int(std::clamp<qint64>(received * 100 / size, 0, 100)));
        });
        QObject::connect(reply, &QNetworkReply::finished, &dialog, [&,reply,temp,output,drain] {
            // Windows cannot remove a temporary directory while its archive is still open.
            const auto closeOutput = qScopeGuard([&] { output->close(); });
            reply->deleteLater();
            if (cancelled->load()) return;
            if (reply->error() != QNetworkReply::NoError) { error(reply->errorString()); return; }
            drain();
            if (output->size() != size || !output->flush()) { error(label("downloadSizeMismatch")); return; }
            output->close();
            status->setText(label("downloadVerifying"));
            progress->setRange(0,0);
            auto* watcher = new QFutureWatcher<tutorials::InstalledPackage>(&dialog);
            QObject::connect(watcher, &QFutureWatcherBase::finished, &dialog, [&, watcher] {
                const auto result = watcher->result();
                watcher->deleteLater();
                if (cancelled->load()) return;
                if (result.manifest.isEmpty()) { error(result.error); return; }
                installed = result.manifest;
                prefs.setValue("tutorials/mirror/" + QString::fromLatin1(sha), url->text().trimmed());
                dialog.accept();
            });
            watcher->setFuture(QtConcurrent::run([temp,installRoot,sha,cancelled] {
                return tutorials::installPackage(temp->filePath("tutorial.zip"),installRoot,sha,*cancelled);
            }));
        });
    });
    if (dialog.exec() != QDialog::Accepted) *cancelled = true;
    return installed;
}
} // namespace gams
