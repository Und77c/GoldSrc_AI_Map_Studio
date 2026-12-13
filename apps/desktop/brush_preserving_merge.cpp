#include "brush_reshape.h"
#include "brush_selection.h"
#include "carve_merge.h"
#include "core/map_core/brush_group.h"
#include "core/map_core/carve_stamp.h"
#include "core/map_core/brush_mesh.h"
#include "ui_language.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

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

std::optional<Solid> join(const MapDocument& doc, const Solid& a, const Solid& b, bool adjacentOnly = false) {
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

    if (adjacentOnly && cutA < 0)
        return {};
    Solid result = a;
    if (cutA >= 0) {
        const auto& p = a.planes[cutA];
        const auto& q = b.planes[cutB];
        // At least one of these two opposite half-spaces must contain every
        // point. Restoring that constraint places the point in its original
        // brush. This also proves coverage for overlapping ends of a wall.
        if (q.n != Vec{-p.n[0], -p.n[1], -p.n[2]} || p.d > -q.d || (adjacentOnly && p.d != -q.d))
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
QByteArray serializeSolid(const MapDocument& doc, const Solid& s) {
    QByteArray bytes = "{" + brushGroupComment(s.group) + '\n';
    for (const auto& face : s.brush.faces)
        bytes += doc.view(face.span).toByteArray() + '\n';
    return bytes + '}';
}
} // namespace

// Volume alone cannot detect a missing wedge balanced by a protrusion.
// On the line formed by each pair of source planes, record where oriented
// edges start and end. Internal partitions cancel in opposite directions.
// Identify endpoints by their third supporting plane, not rounded vertices.
bool sameCarveBoundary(const QByteArray& before, const QByteArray& after, const CarveRidge* ridge) {
    if (ridge && ridge->front() == ridge->back())
        return false;
    auto parsed = MapDocument::parse("{\n" + before + "\n}\n{\n" + after + "\n}");
    if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 2)
        return false;
    std::map<decltype(MapFace::points), int> ids;
    std::map<Vec, int> vertices;
    std::map<std::array<int, 3>, int> events;
    struct Side {
        Vec n;
        double d;
        int id;
        const MapFace* face;
        bool onRidge;
    };
    int sign = 1;
    for (const auto& entity : parsed.value().entities()) {
        if (entity.brushes.isEmpty())
            return false;
        for (const auto& brush : entity.brushes) {
            if (brush.faces.size() < 4 || brush.faces.size() > 32)
                return false;
            QList<Side> sides;
            for (const auto& face : brush.faces) {
                auto points = face.points;
                std::sort(points.begin(), points.end());
                const auto id = ids.try_emplace(points, int(ids.size()) + 1).first->second;
                Vec u, v;
                for (int k = 0; k < 3; ++k) {
                    u[k] = face.points[1][k] - face.points[0][k];
                    v[k] = face.points[2][k] - face.points[0][k];
                }
                auto n = cross(u, v);
                const double len = std::sqrt(dot(n, n));
                if (!(len > 0) || !std::isfinite(len))
                    return false;
                for (double& x : n)
                    x /= len;
                const bool onRidge = ridge && std::all_of(ridge->begin(), ridge->end(), [&](const auto& p) {
                    return std::find(points.begin(), points.end(), p) != points.end();
                });
                sides.append({n, dot(n, face.points.front()), id, &face, onRidge});
            }
            for (const auto& a : std::as_const(sides))
                for (const auto& b : std::as_const(sides)) {
                    if (a.id >= b.id)
                        continue;
                    const Vec axis = cross(a.n, b.n);
                    const double length2 = dot(axis, axis);
                    if (length2 == 0)
                        continue;
                    if (length2 < 1e-20)
                        return false;
                    Vec moment;
                    for (int k = 0; k < 3; ++k)
                        moment[k] = a.n[k] * b.d - b.n[k] * a.d;
                    auto origin = cross(axis, moment);
                    for (auto& x : origin)
                        x /= length2;
                    double low = -std::numeric_limits<double>::infinity(), high = -low;
                    const Side *start = nullptr, *end = nullptr;
                    for (const auto& h : std::as_const(sides)) {
                        if (h.id == a.id || h.id == b.id)
                            continue;
                        const double slope = dot(h.n, axis);
                        const double offset = h.d - dot(h.n, origin);
                        if (std::abs(slope) < 1e-14) {
                            if (offset > 0) {
                                low = high;
                                break;
                            }
                            continue;
                        }
                        const double t = offset / slope;
                        if (slope > 0 && t > low) {
                            low = t;
                            start = &h;
                        } else if (slope < 0 && t < high) {
                            high = t;
                            end = &h;
                        }
                    }
                    if (low >= high)
                        continue;
                    if (!start || !end)
                        return false;
                    // Several planes can meet at a cutter vertex. A common
                    // source point is an exact identity even if a different
                    // face supplies the limiting bound after reordering.
                    auto endpoint = [&](const Side& h) {
                        auto uses = [](const Side& side, const Vec& point) {
                            const auto& pts = side.face->points;
                            return std::find(pts.begin(), pts.end(), point) != pts.end();
                        };
                        for (const auto& p : a.face->points)
                            if (uses(b, p) && uses(h, p))
                                return vertices.try_emplace(p, -int(vertices.size()) - 1).first->second;
                        // Two hinge planes with a transverse plane always
                        // meet at the same point, whichever divider was used.
                        return h.onRidge && (a.onRidge != b.onRidge) ? 0 : h.id;
                    };
                    auto record = [&](int one, int two, int delta) {
                        events[{one, two, endpoint(*start)}] += delta;
                        events[{one, two, endpoint(*end)}] -= delta;
                    };
                    if (a.onRidge && b.onRidge) {
                        // The cross product already orients the edge.
                        record(a.id, 0, sign);
                        record(b.id, 0, -sign);
                    } else {
                        record(a.id, b.id, sign);
                    }
                }
        }
        sign = -sign;
    }
    return !events.empty() && std::all_of(events.begin(), events.end(), [](const auto& e) { return e.second == 0; });
}

// For a pair of convex solids separated by P, a third solid X lies inside
// their union iff each half of X satisfies all bounds on its side of P.
// This also handles a new internal plane that meets two old ones on a line.
bool sameSplitUnion(const MapBrush& a, const MapBrush& b, const MapBrush& x, const MapBrush& y) {
    using Planes = QList<HalfSpace>;
    auto bounds = [](const MapBrush& brush) {
        Planes planes;
        if (brush.faces.size() > 12)
            return planes;
        for (const auto& face : brush.faces) {
            for (const auto& p : face.points)
                for (double v : p)
                    if (std::abs(v) > 8192 || v != std::trunc(v))
                        return Planes{};
            auto plane = sourcePlane(face);
            if (!plane)
                return Planes{};
            planes.append(*plane);
        }
        return planes;
    };
    const auto A = bounds(a), B = bounds(b), X = bounds(x), Y = bounds(y);
    if (A.isEmpty() || B.isEmpty() || X.isEmpty() || Y.isEmpty())
        return false;
    auto proves = [](const Planes& planes, const HalfSpace& h) {
        for (int i = 0; i < planes.size(); ++i) {
            if (planes[i].n == h.n && planes[i].d >= h.d)
                return true;
            for (int j = 0; j < i; ++j)
                for (int k = 0; k < j; ++k)
                    if (imply(planes[i], planes[j], planes[k], h))
                        return true;
        }
        return false;
    };
    auto covers = [&](const Planes& left, const Planes& right, const Planes& u, const Planes& v) {
        for (const auto& p : left)
            for (const auto& q : right) {
                if (p.n != Vec{-q.n[0], -q.n[1], -q.n[2]} || p.d != -q.d)
                    continue;
                for (const auto* piece : {&u, &v}) {
                    auto check = [&](const Planes& side, const HalfSpace& cut, const HalfSpace& opposite) {
                        if (proves(*piece, opposite))
                            return true;
                        auto half = *piece;
                        half.append(cut);
                        return std::all_of(side.cbegin(), side.cend(), [&](const auto& h) { return proves(half, h); });
                    };
                    if (!check(left, p, q) || !check(right, q, p))
                        return false;
                }
                return true;
            }
        return false;
    };
    return covers(A, B, X, Y) && covers(X, Y, A, B);
}

bool mergeCarvedPieces(MapReplacements& changes, const QList<qsizetype>& offsets) {
    if (offsets.size() < 2 || offsets.size() > 128)
        return false;
    // Parse the pending pieces together so plane and material spans have one owner.
    // Keep the original replacement slots to avoid moving other brushes or comments.
    QByteArray bytes = "{\n";
    QList<qsizetype> starts;
    for (auto offset : offsets) {
        starts << bytes.size();
        bytes += changes[offset].second + '\n';
    }
    const auto parsed = MapDocument::parse(bytes + '}');
    if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1)
        return false;
    const auto& doc = parsed.value();
    const auto& brushes = doc.entities().first().brushes;
    if (brushes.size() > 256)
        return false;
    QList<Solid> pieces;
    constexpr QByteArrayView blockHeader("{\n// GAMS-PRIMITIVE block\n");
    const bool block = QByteArrayView(bytes).sliced(2).startsWith(blockHeader);
    int slot = 0;
    for (const auto& brush : brushes) {
        while (slot + 1 < starts.size() && brush.span.begin >= starts[slot + 1])
            ++slot;
        const auto raw = doc.view(brush.span).toByteArray();
        if (verifiedStamp(raw).isEmpty() || raw.startsWith(blockHeader) != block ||
            raw.count("//") != 1 + int(block) || raw.contains("/*"))
            return false;
        Solid s{brush, {}, {}, {}, {}, {}, slot};
        QList<BrushPolygon> faces;
        if (!meshBrushPlanes(brush, faces, s.low, s.high))
            return false;
        for (const auto& f : faces)
            s.corners.append(f.vertices);
        for (const auto& f : brush.faces) {
            auto plane = sourcePlane(f);
            if (!plane)
                return false;
            s.planes.append(*plane);
        }
        pieces.append(std::move(s));
    }
    bool changed = false;
    for (int i = 0; i < pieces.size(); ++i) {
        if (pieces[i].planes.isEmpty())
            continue;
        for (int j = 0; j < pieces.size(); ++j) {
            if (pieces[i].index == pieces[j].index)
                continue;
            auto merged = join(doc, pieces[j], pieces[i], true);
            if (!merged)
                continue;
            pieces[j] = std::move(*merged);
            pieces[i].planes.clear();
            changed = true;
            break;
        }
    }
    if (!changed)
        return false;
    QList<QList<QByteArray>> output(offsets.size());
    for (const auto& s : std::as_const(pieces)) {
        if (s.planes.isEmpty())
            continue;
        auto part = s.changed ? serializeSolid(doc, s) : doc.view(s.brush.span).toByteArray();
        if (s.changed) {
            if (block)
                part.insert(2, blockHeader.sliced(2));
            part.insert(part.size() - 1, carveStamp(part));
        }
        output[s.index].append(part);
    }
    for (int i = 0; i < offsets.size(); ++i)
        changes[offsets[i]].second = output[i].join('\n');
    return true;
}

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
            const auto span = s.brush.span;
            changes.insert(span.begin, {span, serializeSolid(doc, s)});
        }
    }
    auto committed = BrushSelection::commit(draft, changes, "merge_preserving_shape");
    if (!committed)
        return committed.error();
    return survivors;
}
} // namespace gams
