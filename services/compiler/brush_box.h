#pragma once
#include "core/map_core/document.h"
#include <QVector3D>
#include <cmath>

namespace gams::detail {
// Most rooms consist of axis-aligned blocks. Verify all six inward planes before
// taking the fast path, since the three MAP plane points need not be brush corners.
inline bool boxBounds(const MapBrush& brush, QVector3D& low, QVector3D& high,
                      std::array<int, 6>* normalAxes = nullptr) {
    if (brush.region != MapRegion::Known || brush.faces.size() != 6)
        return false;
    int mask = 0;
    for (int side = 0; side < 6; ++side) {
        const auto& p = brush.faces[side].points;
        int i = 0;
        while (i < 3 && (p[0][i] != p[1][i] || p[0][i] != p[2][i]))
            ++i;
        if (i == 3 || std::abs(p[0][i]) > 65535)
            return false;
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        const auto n = (p[1][j] - p[0][j]) * (p[2][k] - p[0][k]) - (p[1][k] - p[0][k]) * (p[2][j] - p[0][j]);
        if (!std::isfinite(n) || n == 0)
            return false;
        if (normalAxes) (*normalAxes)[side] = i;
        (n > 0 ? low : high)[i] = float(p[0][i]);
        mask |= 1 << (i + (n > 0 ? 0 : 3));
    }
    return mask == 63 && low.x() < high.x() && low.y() < high.y() && low.z() < high.z();
}
} // namespace gams::detail
