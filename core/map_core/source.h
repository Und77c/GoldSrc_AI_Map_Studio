#pragma once
#include "core/project/result.h"
#include <QDateTime>
#include <QStringList>
#include <optional>
namespace gams {
struct WadField {
    qsizetype start{}, length{};
    QStringList refs;
};
struct MapSourceInfo {
    QString path, sha256, encoding;
    qint64 size{};
    QDateTime modified;
    std::optional<WadField> wad;
};
qsizetype sourceLineBreaks(QByteArrayView text);
Result<QString> hashFile(const QString& path);
inline constexpr qint64 maxMapBytes = 128LL * 1024 * 1024;
inline constexpr qsizetype maxMapNodes = 262144;
Result<QByteArray> readMapBytes(const QString& path);
Result<MapSourceInfo> mapInfo(const QString& path);
// A successful empty optional means there is no worldspawn wad key.
Result<std::optional<WadField>> worldWads(const QByteArray& data);
} // namespace gams
