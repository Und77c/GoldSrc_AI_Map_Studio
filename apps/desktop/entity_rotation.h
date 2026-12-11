#pragma once
#include "brush_rotation.h"
#include "core/map_core/draft.h"

namespace gams {
class FgdCatalog;

// XYZ is the editor's world-axis convention. MAP stores pitch, yaw, roll.
struct EntityRotation {
    QVector3D xyz;
    bool light{}, invertPitch{};
    static EntityRotation read(const MapDraft&, int entity, const FgdCatalog&, bool invertModelPitch);
    Result<bool> write(MapDraft&, int entity, BrushRotation::Vec angles) const;
};
}
