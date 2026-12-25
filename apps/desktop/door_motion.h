#pragma once
#include "brush_scene.h"

namespace gams {
struct DoorFields {
    QString angles, angle, lip, distance, origin;
    int flags{};
};
// The authored pose and the other endpoint are shared by F5 and the MAP guides.
struct DoorMotion {
    std::optional<QVector3D> hinge;
    QVector3D direction;
    float travel{};
    bool twoWay{};
    int axis{};
    bool operator==(const DoorMotion&) const = default;
};
bool isDoorOrigin(const SceneBrush&);
DoorMotion doorMotion(const DoorFields&, bool rotating, QVector3D low, QVector3D high,
                      std::optional<QVector3D> originBrush);
DoorMotion doorMotion(const MapDraft&, int id, bool rotating, int flags, QVector3D low, QVector3D high,
                      std::optional<QVector3D> originBrush);
} // namespace gams
