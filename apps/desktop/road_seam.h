#pragma once
#include "brush_scene.h"

namespace gams {
struct SeamStation {
    double distance;
    QVector3D offset;
};
struct RoadSeam {
    QVector3D along;
    QList<SeamStation> stations;
};
// The offset is affine between stations. A vertical section of the cliff is moved as one unit.
Result<RoadSeam> roadSeamProfile(const QList<const SceneBrush*>& road, const QList<const SceneBrush*>& cliff);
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
