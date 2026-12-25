#pragma once
#include "brush_scene.h"

namespace gams {
// A station describes both ends of the exposed side at one longitudinal coordinate.
struct DockStation {
    double distance;
    QVector3D bottom, top, targetBottom, targetTop;
};
struct DockProfile {
    QVector3D along;
    QList<DockStation> stations;
    QVector3D destination(QVector3D vertex) const;
};
inline constexpr float vertexDockReach = 128.f;
Result<QList<DockProfile>> vertexDockProfiles(const QList<const SceneBrush*>& selected,
                                             const QList<const SceneBrush*>& neighbors);
} // namespace gams
