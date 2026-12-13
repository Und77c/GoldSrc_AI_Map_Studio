#pragma once
#include "core/map_core/document.h"
#include <array>

namespace gams {
using CarveRidge = std::array<std::array<double, 3>, 2>;
// Compare the oriented boundaries. A pivot is identified by two original MAP points.
bool sameCarveBoundary(const QByteArray& before, const QByteArray& after, const CarveRidge* ridge = nullptr);
bool sameSplitUnion(const MapBrush& a, const MapBrush& b, const MapBrush& x, const MapBrush& y);
// Only replacements of previously carved, ungrouped world brushes are eligible.
bool mergeCarvedPieces(MapReplacements& changes, const QList<qsizetype>& offsets);
}
