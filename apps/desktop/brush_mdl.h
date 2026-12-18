#pragma once
#include "brush_scene.h"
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
Result<BrushMdl> makeBrushMdl(const QList<const SceneBrush*>& brushes, const QString& filename,
                              const MdlTextureLoader& load);
Result<QStringList> convertBrushesToMdl(MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                        const QString& root, const QString& stem, bool separate,
                                        const MdlTextureLoader& load);
} // namespace gams
