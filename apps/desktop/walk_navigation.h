#pragma once

#include "brush_scene.h"
#include <array>
#include <optional>

class QWidget;
namespace gams {
// Origins use the same player hull centre as info_player_start. Flight uses
// a virtual standing origin so switching modes keeps the camera in place.
struct WalkPoint {
    QVector3D origin;
    float yaw{}, pitch{};
    bool flying{}, crouched{};
};

struct WalkNavigation {
    enum class Action { Resume, Save, Load, Respawn, ToggleFlight };
    std::array<std::optional<WalkPoint>, 5> points;
    std::optional<WalkPoint> spawn;
    WalkPoint automatic;
    int slot{};
    int flightSpeed{400};
    bool flying{};

    Action menu(QWidget* parent, const BrushScene& scene, WalkPoint current);
    bool available(const BrushScene& scene, const WalkPoint& point) const;
};
} // namespace gams
