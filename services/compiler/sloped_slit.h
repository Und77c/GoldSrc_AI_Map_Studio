#pragma once
#include "core/map_core/brush_mesh.h"
#include <QSet>
#include <functional>
#include <optional>

namespace gams::leak {
using Point = std::array<double, 3>;
struct Box {
    Point low, high;
};
struct Plane {
    Point inward, anchor;
    QList<QVector3D> vertices;
    double signedDistance(const Point& point) const;
};
struct Solid : Box {
    // Empty for an axial box. Otherwise these are the inward bounding planes of the convex solid.
    QList<Plane> planes;
};
std::optional<Point> slitOpening(const QList<Solid>& solids, const std::function<int(const Point&)>& component,
                                 int exterior, const QSet<int>& starts, const QList<Point>& route);
} // namespace gams::leak
