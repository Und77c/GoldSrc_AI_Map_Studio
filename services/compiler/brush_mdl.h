#pragma once
#include "mdl_faces.h"
#include <QImage>
#include <functional>

namespace gams {
struct BrushMdl {
    QByteArray bytes;
    QVector3D origin;
    int parts{}, triangles{}, textures{};
};
// The loader returns original indexed WAD pixels, independent of viewport quality and brightness.
using MdlTextureLoader = std::function<QImage(const QString&)>;
Result<BrushMdl> encodeBrushMdl(const QList<MdlBrush>& brushes, const QString& filename,
                                const MdlTextureLoader& load, QString (*translate)(const char*),
                                MdlFaceOptions options = {}, const QList<MdlBrush>& world = {});
QByteArray staticModelEntity(const QString& filename, QVector3D origin);
} // namespace gams
