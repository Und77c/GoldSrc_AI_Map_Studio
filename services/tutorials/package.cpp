#include "package.h"
#include <QtCore/private/qzipreader_p.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>

namespace gams::tutorials {
InstalledPackage installPackage(const QString& zipPath, const QString& root, const QByteArray& expectedSha256,
                                const std::atomic_bool& cancelled) {
    const auto fail = [](const QString& why) { return InstalledPackage{{},why}; };
    QFile archive(zipPath);
    if (!archive.open(QIODevice::ReadOnly)) return fail(archive.errorString());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!archive.atEnd()) {
        if (cancelled) return fail("cancelled");
        const auto bytes = archive.read(1024*1024);
        if (bytes.isEmpty()) return fail(archive.errorString());
        hash.addData(bytes);
    }
    if (hash.result().toHex() != expectedSha256) return fail("SHA-256");
    if (!archive.seek(0) || !QDir().mkpath(root)) return fail("storage");
    QZipReader zip(&archive);
    const auto entries = zip.fileInfoList();
    if (zip.status() != QZipReader::NoError || entries.isEmpty() || entries.size() > 16384) return fail("ZIP");
    QTemporaryDir staging(QDir(root).filePath("staging-XXXXXX"));
    if (!staging.isValid()) return fail("storage");
    QDir dir(staging.path());
    if (!dir.mkdir("images") || !dir.mkdir("translations")) return fail("storage");
    static const QRegularExpression image("^images/[0-9a-f]{64}$");
    static const QRegularExpression translation("^translations/(zh-CN|ja|ko|ru)\\.json$");
    QSet<QString> written, needed;
    qint64 total = 0;
    const QString edition = QDir(root).filePath(QString::fromLatin1(expectedSha256));
    bool reusable = QDir(edition).exists();
    for (const auto& e : entries) {
        if (cancelled) return fail("cancelled");
        const auto name = e.filePath;
        if (e.isDir && (name == "images" || name == "translations")) continue;
        const bool isImage = image.match(name).hasMatch();
        if (!e.isFile || e.isSymLink || written.contains(name) ||
            (!isImage && name != "tutorial-pages.json" && !translation.match(name).hasMatch()) ||
            e.size <= 0 || e.size > 32*1024*1024 || (total += e.size) > 1024LL*1024*1024)
            return fail("ZIP entry");
        const auto bytes = zip.fileData(name);
        if (bytes.size() != e.size || zip.status() != QZipReader::NoError) return fail("ZIP data");
        if (isImage) {
            if (QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex() != name.mid(7).toLatin1())
                return fail("image SHA-256");
        } else {
            const auto obj = QJsonDocument::fromJson(bytes).object();
            if (name == "tutorial-pages.json") {
                if (obj["version"].toInt() != 1 || obj["pages"].toObject().isEmpty() || !obj["images"].isObject())
                    return fail("tutorial-pages.json");
                for (const auto v : obj["images"].toObject()) {
                    const auto digest = v.toString();
                    if (!digest.isEmpty()) needed.insert("images/" + digest);
                }
            } else if (obj["articles"].toObject().isEmpty() || !obj["sources"].isObject() ||
                       name != "translations/" + obj["language"].toString() + ".json") {
                return fail("translations");
            }
        }
        if (reusable) {
            QFile previous(QDir(edition).filePath(name));
            reusable = previous.open(QIODevice::ReadOnly) && previous.size() == e.size && previous.readAll() == bytes;
        }
        QFile output(dir.filePath(name));
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.flush())
            return fail(output.errorString());
        written.insert(name);
    }
    if (!written.contains("tutorial-pages.json") || !written.contains(needed)) return fail("incomplete ZIP");
    if (cancelled) return fail("cancelled");
    QString installed = edition;
    if (!reusable && !QDir().rename(staging.path(), edition)) {
        // A pre-existing damaged edition or a concurrent install must never displace an active reader.
        installed = staging.path() + "-ready";
        if (!QDir().rename(staging.path(),installed)) return fail("storage");
    }
    if (!reusable) staging.setAutoRemove(false);
    return {QDir(installed).filePath("tutorial-pages.json"),{}};
}
} // namespace gams::tutorials
