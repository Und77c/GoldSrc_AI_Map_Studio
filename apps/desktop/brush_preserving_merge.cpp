#include "brush_reshape.h"
#include "brush_selection.h"
#include "core/map_core/brush_group.h"
#include "ui_language.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace {
using Vec = std::array<double, 3>;
struct HalfSpace {
    Vec n;
    double d; // n . point >= d
};

double dot(const Vec& a, const Vec& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
Vec cross(const Vec& a, const Vec& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
// Plane identity and inclusion must never snap a thin gap shut. Reject a
// certificate if a product or sum lost precision (FMA residual and FastTwoSum).
double exactDot(const Vec& a, const Vec& b) {
    double sum = 0;
    for (int i = 0; i < 3; ++i) {
        const double term = a[i] * b[i], next = sum + term;
        if (a[i] != 0 && b[i] != 0 && std::abs(term) < 0x1p-969)
            return std::numeric_limits<double>::quiet_NaN(); // Reserve room for a product's low bits.
        const double residual = std::abs(sum) >= std::abs(term) ? (sum - next) + term : (term - next) + sum;
        if (!std::isfinite(next) || residual != 0 || std::fma(a[i], b[i], -term) != 0)
            return std::numeric_limits<double>::quiet_NaN();
        sum = next;
    }
    return sum;
}
std::optional<HalfSpace> sourcePlane(const MapFace& face) {
    const auto& points = face.points;
    Vec u{}, v{};
    for (int k = 0; k < 3; ++k) {
        u[k] = points[1][k] - points[0][k];
        v[k] = points[2][k] - points[0][k];
    }
    auto n = cross(u, v);
    const double largest = std::max({std::abs(n[0]), std::abs(n[1]), std::abs(n[2])});
    if (!(largest > 0))
        return {};
    // Binary floating-point components are dyadic rationals. Reduce to a
    // common primitive direction so different triangles on a 1:3 slope agree.
    auto gcd = [](double a, double b) {
        while (b > 0) {
            const double remainder = std::fmod(a, b);
            a = b;
            b = remainder;
        }
        return a;
    };
    const double divisor = gcd(gcd(std::abs(n[0]), std::abs(n[1])), std::abs(n[2]));
    const int exponent = std::ilogb(largest / divisor);
    for (auto& component : n)
        component = std::scalbn(component / divisor, -exponent);
    const double d = exactDot(n, points[0]);
    if (exactDot(n, points[1]) == d && exactDot(n, points[2]) == d)
        return HalfSpace{n, d};
    return {};
}

struct Solid {
    MapBrush brush;
    QList<HalfSpace> planes;
    QList<QVector3D> corners;
    QVector3D low, high;
    QUuid group;
    int index;
    bool changed{};
};
bool sameMapping(const MapDocument& doc, const MapFace& a, const MapFace& b) {
    return doc.view(a.texture) == doc.view(b.texture) && a.projection == b.projection && a.axes == b.axes &&
           a.shift == b.shift && a.rotation == b.rotation && a.scale == b.scale;
}

// Three inward half-spaces imply another if a nonnegative weighted sum of
// their normals reproduces its normal and gives an equal or tighter bound.
bool imply(const HalfSpace& a, const HalfSpace& b, const HalfSpace& c, const HalfSpace& target) {
    const auto bc = cross(b.n, c.n);
    const double det = dot(a.n, bc);
    if (det == 0)
        return false;
    const double sign = det > 0 ? 1. : -1.;
    const Vec weights{sign * dot(target.n, bc), sign * dot(target.n, cross(c.n, a.n)),
                      sign * dot(target.n, cross(a.n, b.n))};
    if (std::any_of(weights.begin(), weights.end(), [](double w) { return !(w >= 0); }))
        return false;
    const Vec factor{std::abs(det), 0, 0};
    for (int k = 0; k < 3; ++k)
        if (exactDot(weights, {a.n[k], b.n[k], c.n[k]}) != exactDot(factor, {target.n[k], 0, 0}))
            return false;
    return exactDot(weights, {a.d, b.d, c.d}) >= exactDot(factor, {target.d, 0, 0});
}
bool containedIn(const Solid& solid, const HalfSpace& target) {
    for (const auto& p : solid.planes)
        if (p.n == target.n && p.d >= target.d)
            return true;
    // The preview mesh is only a hint for which three planes to try. All
    // acceptance decisions above use the source MAP planes, even at large coordinates.
    auto vertex = [&](QVector3D v) { return Vec{v.x(), v.y(), v.z()}; };
    const auto corner = std::min_element(solid.corners.cbegin(), solid.corners.cend(), [&](auto a, auto b) {
        return dot(target.n, vertex(a)) < dot(target.n, vertex(b));
    });
    const auto point = vertex(*corner);
    QList<HalfSpace> incident;
    for (const auto& p : solid.planes)
        if (std::abs(dot(p.n, point) - p.d) < 0.02)
            incident.append(p);
    for (int i = 0; i < incident.size(); ++i)
        for (int j = i + 1; j < incident.size(); ++j)
            for (int k = j + 1; k < incident.size(); ++k)
                if (imply(incident[i], incident[j], incident[k], target))
                    return true;
    return false;
}

std::optional<Solid> join(const MapDocument& doc, const Solid& a, const Solid& b) {
    if (a.group != b.group || a.planes.isEmpty() || b.planes.isEmpty())
        return {};
    for (int k = 0; k < 3; ++k)
        if (a.high[k] < b.low[k] || b.high[k] < a.low[k])
            return {};
    // Only one plane per input may cut into its neighbour. All other planes
    // must contain BOTH brushes, so keeping them cannot trim the outline.
    auto findCut = [](const Solid& from, const Solid& other) {
        int cut = -1;
        for (int i = 0; i < from.planes.size(); ++i)
            if (!containedIn(other, from.planes[i])) {
                if (cut >= 0)
                    return -2;
                cut = i;
            }
        return cut;
    };
    const int cutA = findCut(a, b);
    if (cutA == -2)
        return {};
    const int cutB = findCut(b, a);
    if (cutB == -2 || (cutA < 0) != (cutB < 0))
        return {};

    Solid result = a;
    if (cutA >= 0) {
        const auto& p = a.planes[cutA];
        const auto& q = b.planes[cutB];
        // At least one of these two opposite half-spaces must contain every
        // point. Restoring that constraint places the point in its original
        // brush. This also proves coverage for overlapping ends of a wall.
        if (q.n != Vec{-p.n[0], -p.n[1], -p.n[2]} || p.d > -q.d)
            return {};
        result.planes.removeAt(cutA);
        result.brush.faces.removeAt(cutA);
    }
    for (int j = 0; j < b.planes.size(); ++j) {
        if (j == cutB)
            continue;
        const auto& p = b.planes[j];
        const auto shared = std::find_if(result.planes.cbegin(), result.planes.cend(), [&](const auto& q) {
            return p.n == q.n && p.d == q.d;
        });
        if (shared == result.planes.cend()) {
            if (cutA < 0)
                return {};
            result.planes.append(p);
            result.brush.faces.append(b.brush.faces[j]);
        } else if (!sameMapping(doc, result.brush.faces[shared - result.planes.cbegin()], b.brush.faces[j])) {
            return {};
        }
    }
    QList<BrushPolygon> polygons;
    if (!meshBrushPlanes(result.brush, polygons, result.low, result.high))
        return {};
    result.corners.clear();
    for (const auto& polygon : polygons)
        result.corners.append(polygon.vertices);
    result.changed = true;
    return result;
}
} // namespace

Result<BrushKeys> BrushReshape::mergePreservingShape(MapDraft& draft, const BrushScene& scene, const BrushKeys& keys) {
    if (keys.size() < 2)
        return Error{"brush.shape", uiText("请多选同一实体内的固体。"), "MAP"};
    const auto& doc = draft.document();
    const int owner = keys.cbegin()->first;
    const int row = draft.rowOfEntity(owner);
    QList<Solid> selected;
    for (const auto& b : scene.brushes) {
        if (!keys.contains({b.entity, b.index}))
            continue;
        if (b.entity != owner || row < 0 || !draft.editable(owner) || b.sourceDigest != doc.sha256() ||
            b.index < 0 || b.index >= doc.entities()[row].brushes.size())
            return Error{"brush.shape", uiText("只能合并同一实体内的有效固体。"), "MAP"};
        Solid s{doc.entities()[row].brushes[b.index], {}, {}, b.low, b.high, b.group, b.index};
        for (const auto& f : s.brush.faces) {
            auto plane = sourcePlane(f);
            if (!plane) {
                s.planes.clear();
                break;
            }
            s.planes.append(*plane);
        }
        for (const auto& face : b.faces)
            s.corners.append(face.vertices);
        selected.append(std::move(s));
    }
    if (selected.size() != keys.size())
        return Error{"brush.shape", uiText("草稿已改变，请重新选择固体。"), "MAP"};
    std::sort(selected.begin(), selected.end(), [](const Solid& a, const Solid& b) { return a.index < b.index; });
    MapReplacements changes;
    QList<int> removed;
    qsizetype previous;
    do {
        previous = selected.size();
        for (int i = 0; i < selected.size(); ++i)
            for (int j = i + 1; j < selected.size();) {
                auto merged = join(doc, selected[i], selected[j]);
                if (!merged) {
                    ++j;
                    continue;
                }
                const auto span = selected[j].brush.span;
                changes.insert(span.begin, {span, {}});
                removed.append(selected[j].index);
                selected[i] = std::move(*merged);
                selected.removeAt(j);
            }
    } while (selected.size() != previous);
    if (changes.isEmpty())
        return keys;

    BrushKeys survivors;
    std::sort(removed.begin(), removed.end());
    for (const auto& s : selected) {
        const int offset = int(std::lower_bound(removed.cbegin(), removed.cend(), s.index) - removed.cbegin());
        survivors.insert({owner, s.index - offset});
        if (s.changed) {
            QByteArray bytes = "{" + brushGroupComment(s.group) + '\n';
            for (const auto& face : s.brush.faces)
                bytes += doc.view(face.span).toByteArray() + '\n';
            const auto span = s.brush.span;
            changes.insert(span.begin, {span, bytes + '}'});
        }
    }
    auto committed = BrushSelection::commit(draft, changes, "merge_preserving_shape");
    if (!committed)
        return committed.error();
    return survivors;
}
} // namespace gams
