#pragma once
#include "core/map_core/brush_mesh.h"

namespace gams {
struct MdlBrush {
    QVector3D low, high;
    QList<BrushSurface> faces;
};

struct MdlFaceOptions {
    bool internal = true;
    bool world = false;
    bool skipNull = true;
    bool splitPartial = false; // Stored separately so old markers keep their geometry.
    int flags() const { return int(internal) | (int(world) << 1) | (int(skipNull) << 2); }
    static MdlFaceOptions fromFlags(int bits) { return {bool(bits & 1), bool(bits & 2), bool(bits & 4)}; }
};

struct MdlGeometry {
    QList<MdlBrush> brushes;
    int before{}, after{};
    bool missingSurface{};
};

// No WAD access. The dialog and encoder run the same geometry pass.
MdlGeometry prepareMdlFaces(QList<MdlBrush> brushes, MdlFaceOptions options, const QList<MdlBrush>& world = {});
} // namespace gams
