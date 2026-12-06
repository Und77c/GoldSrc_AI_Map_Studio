#pragma once
#include "core/map_core/document.h"
#include "services/qa/qa.h"
#include <optional>

class QDir;

namespace gams {
std::optional<Finding> estimateMapLeak(const MapDocument& map, const QList<std::array<double, 3>>& starts);
QString tracedMapOpening(const QDir& build, QString marker);
} // namespace gams
