#pragma once
#include "brush_scene.h"
#include <QSize>

namespace gams {
struct EditableSurface {
    FaceKey key;
    MapFace face;
    BrushSurface surface;
    QString texture;
    QSize size;
    quint64 textureChoiceOrder{};
    SurfaceEdit edit() const;
};
enum class TextureJustify { Fit, Left, Right, Top, Bottom, Center };
void rotateTexture(EditableSurface&, double angle);
Result<FaceMapping> projectTextureMapping(FaceMapping mapping, MapProjection format,
                                          const BrushSurface& target, QVector3D anchor);
Result<bool> orientTexture(EditableSurface&, bool alongFace);
Result<bool> justifyTextures(QList<EditableSurface>&, TextureJustify, bool together);
} // namespace gams
