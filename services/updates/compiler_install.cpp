#include "compiler_install.h"
#include <QtCore/private/qzipreader_p.h>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>

namespace gams::updates {
namespace {
bool safePath(const QString& name) {
    static const QRegularExpression component(R"(^[A-Za-z0-9_()+. -]+$)");
    static const QRegularExpression device(R"(^(con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\.|$))",
                                           QRegularExpression::CaseInsensitiveOption);
    if (name.size() > 220) return false;
    for (const auto& part : name.split('/'))
        if (!component.match(part).hasMatch() || part.endsWith('.') || part.endsWith(' ') ||
            device.match(part).hasMatch()) return false;
    return true;
}
Error failure(const QString& reason) { return {"compiler.install", reason, {}}; }
}

QString compilerInstallRoot(const QString& applicationDirectory) {
    return QDir(applicationDirectory).filePath("compiler-toolsets");
}

bool hasInstalledCompiler(const CompilerAdapter& adapter, const QString& root, const QString& directory) {
    const auto canonicalRoot = QFileInfo(root).canonicalFilePath();
    const auto canonicalDirectory = QFileInfo(directory).canonicalFilePath();
    if (canonicalRoot.isEmpty() || canonicalDirectory.isEmpty()) return false;
    const auto relative = QDir(canonicalRoot).relativeFilePath(canonicalDirectory);
    if (relative == "." || relative == ".." || relative.startsWith("../") || QDir::isAbsolutePath(relative))
        return false;
    for (int i = 0; i < stageNames.size(); ++i)
        if (adapter.resolveProgram(Stage(i), canonicalDirectory).isEmpty()) return false;
    return true;
}

Result<PreparedToolset> installCompilerArchive(QByteArray bytes, const Release& release, const QString& root,
                                       const std::shared_ptr<CompilerAdapter>& adapter) {
    if (bytes.size() != release.bytes || bytes.size() > 64 * 1024 * 1024 ||
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != release.sha256)
        return failure("ZIP size / SHA-256");
    if (root.isEmpty() || !QDir().mkpath(root)) return failure("Installation directory");
    auto staging = std::make_shared<QTemporaryDir>(QDir(root).filePath("toolset-XXXXXX"));
    if (!staging->isValid()) return failure(staging->errorString());
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QZipReader reader(&buffer);
    const auto entries = reader.fileInfoList();
    if (reader.status() != QZipReader::NoError || entries.isEmpty() || entries.size() > 4096)
        return failure("ZIP directory");
    qint64 total = 0;
    QStringList directories;
    QSet<QString> written;
    const auto candidates = adapter->candidates(Stage::CSG);
    for (const auto& entry : entries) {
        if (adapter->isCancelled()) return failure("Cancelled");
        auto name = entry.filePath;
        if (entry.isDir && name.endsWith('/')) name.chop(1);
        if (!safePath(name) || entry.isSymLink || (!entry.isDir && !entry.isFile) ||
            written.contains(name.toCaseFolded())) return failure("ZIP entry: " + name);
        written.insert(name.toCaseFolded());
        if (entry.isDir) continue;
        if (entry.size < 0 || entry.size > 64 * 1024 * 1024 || (total += entry.size) > 256 * 1024 * 1024)
            return failure("ZIP size limit");
        const QFileInfo target(staging->filePath(name));
        QFile file(target.filePath());
        if (!QDir().mkpath(target.absolutePath()) || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
            return failure(file.errorString());
        const auto data = reader.fileData(name);
        if (reader.status() != QZipReader::NoError || data.size() != entry.size ||
            file.write(data) != data.size() || !file.flush()) return failure("ZIP data: " + name);
        if (candidates.contains(target.fileName(), Qt::CaseInsensitive))
            directories << target.absolutePath();
    }
    // SDHLT ships Win32 and Win64 side by side, with shared resources one directory above.
    directories.removeDuplicates();
    std::stable_sort(directories.begin(), directories.end(), [&](const QString& a, const QString& b) {
        return QFileInfo::exists(QDir(a).filePath(candidates.first())) &&
               !QFileInfo::exists(QDir(b).filePath(candidates.first()));
    });
    if (directories.isEmpty()) return failure("Missing " + candidates.join(" / "));
    QTemporaryDir scratch;
    if (!scratch.isValid()) return failure(scratch.errorString());
    const auto directory = directories.first();
    for (int i = 0; i < stageNames.size(); ++i) {
        const auto probe = adapter->detect(Stage(i), directory, scratch.path());
        if (!probe) return failure(stageNames[i] + " · " + probe.error().message);
        QString version = release.version;
        if (version.startsWith('v', Qt::CaseInsensitive)) version.remove(0, 1);
        const QRegularExpression exact("(?<![0-9.])" + QRegularExpression::escape(version) + "(?![0-9.])");
        if (!exact.match(probe.value().version).hasMatch()) return failure("Version: " + probe.value().version);
    }
    if (adapter->isCancelled()) return failure("Cancelled");
    return PreparedToolset{directory, staging};
}

Result<PreparedToolset> downloadCompiler(const Release& release, const QString& root,
                                 const std::shared_ptr<CompilerAdapter>& adapter) {
    if (release.packageUrl.scheme() != "https" || release.bytes <= 0 || release.bytes > 64 * 1024 * 1024)
        return failure("Invalid release asset");
    QNetworkAccessManager network;
    QNetworkRequest request(release.packageUrl);
    request.setTransferTimeout(30000);
    request.setMaximumRedirectsAllowed(5);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto* reply = network.get(request);
    reply->setReadBufferSize(256 * 1024);
    QEventLoop loop;
    QByteArray bytes;
    auto drain = [&] {
        if (reply->bytesAvailable() > release.bytes - bytes.size()) { reply->abort(); return; }
        bytes += reply->readAll();
    };
    QObject::connect(reply, &QIODevice::readyRead, &loop, drain);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer cancel;
    QObject::connect(&cancel, &QTimer::timeout, &loop, [&] { if (adapter->isCancelled()) reply->abort(); });
    cancel.start(100);
    if (!reply->isFinished()) loop.exec();
    if (reply->error() != QNetworkReply::NoError) return failure(reply->errorString());
    if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return failure("HTTP status");
    drain();
    return installCompilerArchive(std::move(bytes), release, root, adapter);
}
}
