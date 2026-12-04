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
} // namespace gams
