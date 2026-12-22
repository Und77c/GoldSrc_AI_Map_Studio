#include "brush_clipboard.h"
#include "ui_language.h"
#include <QLineF>
#include <cmath>

namespace gams {
namespace {
// A terrain cell has one horizontal floor, three vertical walls and one triangular roof.
int terrainRoof(const SceneBrush& mesh) {
    if (mesh.faces.size() != 5)
        return -1;
    int floorCount = 0, wallCount = 0, roof = -1;
    for (int i = 0; i < mesh.faces.size(); ++i) {
        const auto& face = mesh.faces[i];
        if (face.inward.x() == 0 && face.inward.y() == 0 && face.inward.z() > 0)
            ++floorCount;
        else if (face.inward.z() == 0)
            ++wallCount;
        else if (face.inward.z() < 0 && face.vertices.size() == 3)
            roof = i;
    }
    return floorCount == 1 && wallCount == 3 ? roof : -1;
}
using Triangle = BrushClipboard::TerrainTriangle;
std::optional<Triangle> roofCorners(const MapBrush& brush, const SceneBrush& mesh, int roof) {
    // MAP plane points can lie outside the solid. Intersect its vertical walls in XY,
    // using source doubles so both sides of a shared edge sample the same positions.
    const auto xy = [](const PrimitivePoint& p) { return QPointF(p[0], p[1]); };
    std::array<QLineF, 3> walls;
    int count = 0;
    for (int i = 0; i < mesh.faces.size(); ++i) {
        if (mesh.faces[i].inward.z() != 0)
            continue;
        const auto& p = brush.faces[i].points;
        const QLineF first(xy(p[0]), xy(p[1])), second(xy(p[0]), xy(p[2]));
        walls[count++] = first.length() > second.length() ? first : second;
    }
    const auto& p = brush.faces[roof].points;
    const auto cross = [](QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); };
    const auto u = xy(p[1]) - xy(p[0]), v = xy(p[2]) - xy(p[0]);
    const auto area = cross(u, v);
    if (area == 0)
        return {};
    Triangle corners;
    for (int i = 0; i < 3; ++i) {
        QPointF point;
        if (walls[i].intersects(walls[(i + 1) % 3], &point) == QLineF::NoIntersection)
            return {};
        const auto offset = point - xy(p[0]);
        const double z =
            p[0][2] + (cross(offset, v) * (p[1][2] - p[0][2]) + cross(u, offset) * (p[2][2] - p[0][2])) / area;
        corners[i] = {point.x(), point.y(), z};
    }
    const auto& [a, b, c] = corners;
    if ((b[0] - a[0]) * (c[1] - a[1]) > (b[1] - a[1]) * (c[0] - a[0]))
        std::swap(corners[1], corners[2]);
    return corners;
}
} // namespace

bool BrushClipboard::canVaryTerrain() const {
    if (stamps.isEmpty())
        return false;
    const auto base = stamps.first().mesh_.low.z();
    for (const auto& stamp : stamps)
        if (terrainRoof(stamp.mesh_) < 0 || std::abs(stamp.mesh_.low.z() - base) > .001f)
            return false;
    return true;
}

QList<BrushClipboard::TerrainTriangle> BrushClipboard::terrainSurface(std::stop_token stop) const {
    if (!canVaryTerrain()) return {};
    QList<TerrainTriangle> surface;
    surface.reserve(stamps.size());
    for (const auto& stamp : stamps) {
        if (stop.stop_requested()) return {};
        const auto corners = roofCorners(stamp.brush_, stamp.mesh_, terrainRoof(stamp.mesh_));
        if (!corners) return {};
        surface.append(*corners);
    }
    return surface;
}

Result<BrushClipboard> BrushClipboard::rewriteTerrain(const QList<TerrainTriangle>& surface,
                                                      const std::function<double(const PrimitivePoint&)>& height,
                                                      std::stop_token stop) const {
    if (stop.stop_requested()) return Error{"shape.cancelled", {}, {}};
    if (surface.isEmpty()) return Error{"shape.terrain", uiText("请选择平底三角地形。"), {}};
    MapReplacements changes;
    for (qsizetype i = 0; i < surface.size(); ++i) {
        if (stop.stop_requested()) return Error{"shape.cancelled", {}, {}};
        const auto& stamp = stamps[i];
        auto corners = surface[i];
        bool moved = false;
        for (auto& p : corners) {
            const double z = height(p);
            if (z == p[2]) continue;
            if (z <= stamp.mesh_.low.z() + .001)
                return Error{"shape.floor", uiText("不能压到路底，请减小步长。"), {}};
            p[2] = z;
            moved = true;
        }
        if (!moved) continue;
        const auto& face = stamp.brush_.faces[terrainRoof(stamp.mesh_)];
        auto end = face.texture.begin;
        if (source.view({end - 1, end}) == "\"")
            --end;
        QByteArray plane;
        for (const auto& p : corners)
            plane += "( " + mapVectorBytes(p) + " ) ";
        changes.insert(face.span.begin, {{face.span.begin, end}, plane});
    }
    if (changes.isEmpty()) return *this;
    auto changed = rewriteMapSpans(source.originalBytes(), 0, changes);
    if (!changed) return changed.error();
    return read(changed.value(), stop);
}

Result<BrushClipboard> BrushClipboard::moveTerrainPoint(PrimitivePoint point, int delta, std::stop_token stop) const {
    // Match the shared corner in 3D. Separate layers at the same XY stay independent.
    return rewriteTerrain(terrainSurface(stop), [&](const PrimitivePoint& p) {
        for (int axis = 0; axis < 3; ++axis)
            if (std::abs(p[axis] - point[axis]) > .0001) return p[2];
        return point[2] + delta;
    }, stop);
}

Result<BrushClipboard> BrushClipboard::levelTerrain() const {
    const double top = anchor.z() + extent.z();
    return rewriteTerrain(terrainSurface(), [top](const PrimitivePoint&) { return top; }, {});
}

Result<BrushClipboard> BrushClipboard::terrainVariation(quint32 seed, std::stop_token stop) const {
    if (!canVaryTerrain())
        return Error{"shape.terrain", uiText("请选择平底三角地形。"), {}};
    auto low = stamps.first().mesh_.low, high = stamps.first().mesh_.high;
    for (const auto& stamp : stamps) {
        for (int i = 0; i < 3; ++i) {
            low[i] = std::min(low[i], stamp.mesh_.low[i]);
            high[i] = std::max(high[i], stamp.mesh_.high[i]);
        }
    }
    const auto phase = terrainPhases(seed);
    // All triangles sample the same smooth height field, including at their shared edges.
    const auto relief = [&](const PrimitivePoint& p) {
        const double x = (p[0] - low.x()) / (high.x() - low.x());
        const double y = (p[1] - low.y()) / (high.y() - low.y());
        return (p[2] - low.z()) *
               (1. + .34 * std::sin(8 * x + 3 * y + phase[0]) + .26 * std::cos(3 * x - 10 * y + phase[1]));
    };
    const auto surface = terrainSurface(stop);
    if (stop.stop_requested()) return Error{"shape.cancelled", {}, {}};
    double peak = 0;
    for (const auto& corners : surface)
        for (const auto& p : corners)
            peak = std::max(peak, relief(p));
    if (!(peak > 0))
        return Error{"shape.terrain", uiText("请选择平底三角地形。"), {}};
    return rewriteTerrain(surface, [&](const PrimitivePoint& p) {
        return low.z() + relief(p) * (high.z() - low.z()) / peak;
    }, stop);
}
} // namespace gams
