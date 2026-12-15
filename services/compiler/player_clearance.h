#pragma once
#include "core/map_core/document.h"
#include <QVector3D>
#include <optional>

namespace gams {
enum class ClearanceState { Clear, Blocked, InvalidOrigin, MissingTarget, DuplicateTarget, RelativeTarget };
struct PlayerSite {
    int entity = -1;
    QString classname, target;
    bool teleport = false;
    ClearanceState state = ClearanceState::Clear;
    QVector3D origin;
    int blocker = -1, brush = -1;
    QString obstacle;
    QVector3D standingCenter() const { return origin + QVector3D(0, 0, teleport ? 37 : 1); }
};
struct PlayerClearance {
    QList<PlayerSite> sites;
    int skippedBrushes{};
    std::optional<QVector3D> suggestedSpawn;
};
PlayerClearance checkPlayerClearance(const MapDocument& map);
PlayerClearance probePlayerClearance(const MapDocument& map, const QList<QVector3D>& candidates);
} // namespace gams
