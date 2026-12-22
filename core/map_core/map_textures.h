#pragma once
#include "draft.h"
#include <QTemporaryFile>
namespace gams {
struct TextureExport {
    MapDocument map;
    QString path;
    QByteArray wad;
    QByteArray previous;
};
Result<TextureExport> prepareTextureExport(const MapDraft& draft, const QString& destination,
                                           const QString& requestedName = {}, bool allowMerge = false,
                                           bool saveCurrent = false);
Result<bool> writeTextureExport(QTemporaryFile& file, const QString& path, const QByteArray& wad);
} // namespace gams
