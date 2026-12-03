#pragma once
#include <QDir>
#include <QFileInfo>
#include <QVariantMap>

namespace gams {
// Relative game paths are relative to the configured executable's directory.
inline QString gamePath(const QVariantMap& resources, const QString& key) {
    const auto value = QDir::fromNativeSeparators(resources.value(key).toString().trimmed());
    if (value.isEmpty())
        return {};
    if (QDir::isAbsolutePath(value))
        return QDir::cleanPath(value);
    const QFileInfo executable(resources.value("gameExe").toString());
    return executable.isAbsolute() ? QDir::cleanPath(executable.dir().filePath(value)) : QString{};
}
inline QStringList gameSearchRoots(const QVariantMap& resources, QStringList roots,
                                   const QString& projectRoot) {
    for (const auto* key : {"modDir", "baseDir"}) {
        const QFileInfo info(gamePath(resources, key));
        if (!info.isDir())
            continue;
        if (roots.isEmpty() && !projectRoot.isEmpty())
            roots << projectRoot;
        const auto path = info.canonicalFilePath();
        if (!roots.contains(path, Qt::CaseInsensitive))
            roots << path;
    }
    return roots;
}
} // namespace gams
