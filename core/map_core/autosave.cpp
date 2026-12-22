#include "autosave.h"
#include "map_textures.h"
#include "core/wad_core/archive.h"
#include "core/project/project.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QLockFile>
#include <QRegularExpression>
#include <QTemporaryFile>

namespace gams {
Result<QString> saveRecoveryMap(const MapDraft& draft, const QString& directory, int keep, QString documentKey) {
    auto parent = QFileInfo(directory).canonicalFilePath();
    if (directory.isEmpty() || parent.isEmpty() || !QFileInfo(parent).isDir() || gameTree(parent) || keep < 0)
        return Error{"autosave.directory", "请选择可写的非游戏目录。", directory};
    QString source = QFileInfo(draft.sourcePath()).absoluteFilePath();
#ifdef Q_OS_WIN
    source = source.toCaseFolded();
#endif
    if (documentKey.isEmpty()) documentKey = source;
    const auto id = QString::fromLatin1(QCryptographicHash::hash(documentKey.toUtf8(), QCryptographicHash::Sha256).toHex());
    for (const auto& name : {QStringLiteral(".gams-autosaves"), id}) {
        QDir dir(parent);
        if (!dir.exists(name) && !dir.mkdir(name) && !dir.exists(name))
            return Error{"autosave.directory", "无法创建自动保存目录。", parent};
        const QFileInfo child(dir.filePath(name));
        if (child.isSymLink() || child.isJunction() || !child.isDir() || child.canonicalPath() != parent ||
            QDir::cleanPath(child.canonicalFilePath()) != QDir::cleanPath(child.absoluteFilePath()))
            return Error{"autosave.directory", "自动保存目录已变更。", child.absoluteFilePath()};
        parent = child.canonicalFilePath();
    }
    QDir dir(parent);
    QLockFile lock(dir.filePath("autosave.lock"));
    if (!lock.tryLock()) return Error{"autosave.busy", "其他窗口正在保存这张地图。", parent};
    static const QRegularExpression generated(R"(^\d{8}-\d{6}-\d{3}-[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}\.map$)");
    auto names = dir.entryList({"*.map"}, QDir::Files | QDir::NoSymLinks, QDir::Name).filter(generated);
    const QString format = "yyyyMMdd-HHmmss-zzz";
    auto timestamp = QDateTime::currentDateTimeUtc();
    if (!names.isEmpty()) {
        const auto lastText = names.last().left(19);
        if (timestamp.toString(format) <= lastText) {
            auto last = QDateTime::fromString(lastText + "+0000", format + "tt");
            if (last.isValid()) timestamp = last.toUTC().addMSecs(1);
        }
    }
    const QString name = timestamp.toString(format) + "-" +
                         QUuid::createUuid().toString(QUuid::WithoutBraces) + ".map";
    const auto path = dir.filePath(name);
    const auto output = prepareTextureExport(draft,path);
    if (!output) return output.error();
    QTemporaryFile tmp(dir.filePath("pending-XXXXXX"));
    const auto bytes = output.value().map.originalBytes();
    if (!tmp.open() || tmp.write(bytes) != bytes.size() || !tmp.flush())
        return Error{"autosave.write", tmp.errorString(), parent};
    QTemporaryFile images;
    const auto written = writeTextureExport(images,output.value().path,output.value().wad);
    if (!written) return written.error();
    tmp.close();
    if (!tmp.rename(path)) return Error{"autosave.publish", tmp.errorString(), path};
    tmp.setAutoRemove(false);
    images.setAutoRemove(false);
    if (keep > 0) {
        while (names.size() >= keep) {
            auto oldest = names.takeFirst();
            const auto bundle = QFileInfo(oldest).completeBaseName()+".wad";
            const QFileInfo file(dir.filePath(bundle));
            bool pruneBundle = false;
            if (file.isFile() && !file.isSymLink()) {
                const auto map = MapDocument::read(dir.filePath(oldest));
                if (map && !map.value().entities().isEmpty() &&
                    MapDraft(map.value()).firstValue(0,"wad").split(';').contains(bundle)) {
                    const auto archive = wad::Archive::open(file.absoluteFilePath());
                    pruneBundle = archive && archive.value().isImagePack();
                }
            }
            if (!dir.remove(oldest)) return Error{"autosave.prune", "新副本已保存，无法清理旧副本。", dir.filePath(oldest)};
            if (pruneBundle && !dir.remove(bundle))
                return Error{"autosave.prune","新副本已保存，无法清理旧纹理包。",file.absoluteFilePath()};
        }
    }
    return path;
}
}
