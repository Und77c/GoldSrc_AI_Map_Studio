#pragma once
#include "core/map_core/document.h"
#include "core/fgd/catalog.h"
#include "services/qa/qa.h"

namespace gams {
inline constexpr double defaultSmallBrushVolume = 8.0;
// Local preflight for one selected solid. Indices match the MAP source order.
QList<Finding> checkBrushInput(const MapBrush&, int entity, int brushIndex);
QList<Finding> checkMapInput(const MapDocument& map, bool checkOpening, const FgdCatalog& fgd = {},
                             double smallBrushVolume = defaultSmallBrushVolume,
                             QHash<QString, QByteArray>* smallCarves = nullptr);
}
