#include "mdl_faces.h"
#include <QSet>
#include <QVarLengthArray>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <vector>

namespace gams {
namespace {
bool skipSurface(const QString& name, MdlFaceOptions options) {
    if (name == "NULL" || name == "NODRAW")
        return options.skipNull;
    return textureDisplayGroup(name) || name == "ORIGIN" || name == "BOUNDINGBOX" || name == "SKY" ||
           name == "BEVEL" || name == "NULLNOCLIP";
}

bool opaque(const MdlBrush& brush) {
    if (brush.faces.size() < 4 || brush.faces.size() > 128)
        return false;
    for (int k = 0; k < 3; ++k)
        if (!(brush.low[k] < brush.high[k]))
            return false;
    for (const auto& f : brush.faces) {
        const auto key = f.texture.toUpper();
        if (key.isEmpty() || skipSurface(key, {}) || QStringLiteral("{!@*+-").contains(key.front()) ||
            key.startsWith("SKY") || key.startsWith("ENV_SKY") || key.startsWith("CONTENT") ||
            key.startsWith("TRANSLUCENT") || key.startsWith("CLIP") || key.startsWith("BEVEL") ||
            key == "NOCLIP" || key == "DONTCHOP" || key == "SPLITFACE")
            return false;
    }
    return true;
}

// An AABB alone is not proof of solidity. Require six distinct planes and all
// four corners on each plane. No epsilon: even a very small seam may show.
bool axisAlignedBox(const MdlBrush& brush) {
    if (brush.faces.size() != 6)
        return false;
    unsigned sides = 0;
    for (const auto& f : brush.faces) {
        if (f.vertices.size() != 4)
            return false;
        int axis = 0;
        while (axis < 3 && f.inward[axis] == 0)
            ++axis;
        if (axis == 3 || std::abs(f.inward[axis]) != 1 || f.inward[(axis + 1) % 3] != 0 ||
            f.inward[(axis + 2) % 3] != 0)
            return false;
        const bool upper = f.inward[axis] < 0;
        const auto plane = upper ? brush.high[axis] : brush.low[axis];
        if (f.distance != f.inward[axis] * plane)
            return false;
        sides |= 1u << (2 * axis + int(upper));
        unsigned corners = 0;
        for (auto v : f.vertices) {
            if (v[axis] != plane)
                return false;
            unsigned mask = 0;
            for (int j = 1; j <= 2; ++j) {
                int k = (axis + j) % 3;
                if (v[k] == brush.high[k])
                    mask |= 1u << (j - 1);
                else if (v[k] != brush.low[k])
                    return false;
            }
            corners |= 1u << mask;
        }
        if (corners != 15)
            return false;
    }
    return sides == 63;
}

// Use integer determinants only when the mesh is exactly representable on
// a common binary grid. Never round a vertex onto another plane. With each
// difference below 2^20, a 3x3 determinant fits in a signed 64-bit integer.
using Point = std::array<qint64, 3>;
constexpr qint64 spanLimit = 1 << 20;

Point difference(Point a, Point b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point cross(Point a, Point b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
qint64 dot(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

struct Boundary {
    Point normal, anchor;
};
struct Hull {
    int scale = 1;
    std::vector<Boundary> planes;

    bool exactPoint(QVector3D v, Point& p) const {
        for (int k = 0; k < 3; ++k) {
            const double value = double(v[k]) * scale;
            if (!(std::abs(v[k]) <= 65535) || value != std::trunc(value))
                return false;
            p[k] = qint64(value);
        }
        return true;
    }

    bool build(const MdlBrush& brush) {
        double extent = 0;
        for (int k = 0; k < 3; ++k)
            extent = std::max(extent, double(brush.high[k]) - brush.low[k]);
        while (scale < 65536 && extent * (scale * 2) < spanLimit)
            scale *= 2;
        if (extent * scale >= spanLimit)
            return false;

        std::set<std::pair<Point, Point>> edges;
        std::set<Point> vertices;
        for (const auto& face : brush.faces) {
            if (face.vertices.size() < 3 || face.vertices.size() > 128)
                return false;
            std::vector<Point> ring(face.vertices.size());
            for (size_t i = 0; i < ring.size(); ++i) {
                const auto v = face.vertices[i];
                if (!exactPoint(v, ring[i]))
                    return false;
                for (int k = 0; k < 3; ++k)
                    if (v[k] < brush.low[k] || v[k] > brush.high[k])
                        return false;
                vertices.insert(ring[i]);
            }
            const auto n = cross(difference(ring[1], ring[0]), difference(ring[2], ring[0]));
            int axis = 0;
            for (int k : {1, 2})
                if (std::abs(n[k]) > std::abs(n[axis]))
                    axis = k;
            if (!(double(n[axis]) * face.inward[axis] > 0))
                return false;
            // Every edge must support the entire planar convex polygon.
            for (size_t i = 0; i < ring.size(); ++i) {
                const auto a = ring[i], b = ring[(i + 1) % ring.size()];
                if (!edges.emplace(a, b).second)
                    return false;
                for (auto p : ring) {
                    if (p == a || p == b)
                        continue;
                    const auto side = cross(difference(b, a), difference(p, a))[axis];
                    if (!side || (side < 0) != (n[axis] < 0))
                        return false;
                }
                if (dot(n, difference(a, ring[0])) != 0)
                    return false;
            }
            const auto divisor = std::gcd(std::gcd(n[0], n[1]), n[2]);
            planes.push_back({{n[0] / divisor, n[1] / divisor, n[2] / divisor}, ring[0]});
        }
        // Reject open, non-manifold, flat or concave meshes.
        if (edges.size() / 2 + 2 != vertices.size() + planes.size())
            return false;
        for (const auto& [a, b] : edges)
            if (!edges.contains({b, a}))
                return false;
        for (const auto& plane : planes) {
            bool volume = false;
            for (auto p : vertices) {
                const auto side = dot(plane.normal, difference(p, plane.anchor));
                if (side < 0)
                    return false;
                volume |= side > 0;
            }
            if (!volume)
                return false;
        }
        return true;
    }
};

bool sameBoundary(const BrushSurface& a, const BrushSurface& b) {
    if (a.vertices.size() != b.vertices.size())
        return false;
    const auto start = b.vertices.indexOf(a.vertices.first());
    if (start < 0)
        return false;
    const auto count = a.vertices.size();
    for (qsizetype i = 0; i < count; ++i)
        if (a.vertices[i] != b.vertices[(start + count - i) % count])
            return false;
    return true;
}

// A convex polygon lies inside a convex blocker if all its corners do.
// Require strict containment, or one opposing contact plane. If the outline
// touches another boundary too, only accept identical reversed polygons.
bool covered(const BrushSurface& face, const MdlBrush& blocker, const Hull& hull, bool world, int& budget) {
    // Count rejected candidates too, including brushes sharing only an edge.
    budget -= int(face.vertices.size());
    if (budget < 0)
        return false;
    QVarLengthArray<Point, 8> corners(face.vertices.size());
    for (qsizetype i = 0; i < corners.size(); ++i) {
        const auto v = face.vertices[i];
        for (int k = 0; k < 3; ++k)
            if (v[k] < blocker.low[k] || v[k] > blocker.high[k])
                return false;
        if (!hull.exactPoint(v, corners[i]))
            return false;
    }
    int contact = -1;
    bool touchesEdge = false;
    for (int i = 0; i < int(hull.planes.size()); ++i) {
        const auto& plane = hull.planes[i];
        int on = 0;
        budget -= int(corners.size());
        if (budget < 0)
            return false;
        for (auto p : corners) {
            const auto side = dot(plane.normal, difference(p, plane.anchor));
            if (side < 0)
                return false;
            on += side == 0;
        }
        if (on == int(corners.size())) {
            const auto& other = blocker.faces[i];
            if (contact >= 0 || face.inward != -other.inward || face.distance != -other.distance)
                return false;
            contact = i;
        } else if (on) {
            touchesEdge = true;
        }
    }
    if (contact < 0)
        return !world && !touchesEdge;
    return !touchesEdge || sameBoundary(face, blocker.faces[contact]);
}

struct Rect {
    float left, bottom, right, top;
    bool operator==(const Rect&) const = default;
};
void subtract(Rect src, Rect cover, QList<Rect>& out) {
    const float l = std::max(src.left, cover.left), r = std::min(src.right, cover.right);
    const float b = std::max(src.bottom, cover.bottom), t = std::min(src.top, cover.top);
    if (l >= r || b >= t) {
        out.append(src);
        return;
    }
    if (src.left < l)
        out.append({src.left, src.bottom, l, src.top});
    if (src.right > r)
        out.append({r, src.bottom, src.right, src.top});
    if (src.bottom < b)
        out.append({l, src.bottom, r, b});
    if (src.top > t)
        out.append({l, t, r, src.top});
}

// Keep the original winding and world-space projection. If cutting would
// introduce fractional Studio UVs or extra triangles, keep the complete face.
bool trim(BrushSurface& face, const MdlBrush& box, const QList<const MdlBrush*>& neighbors) {
    int axis = 0;
    while (face.inward[axis] == 0)
        ++axis; // validated by axisAlignedBox
    const int x = (axis + 1) % 3, y = (axis + 2) % 3;
    auto rect = [&](const MdlBrush& b) { return Rect{b.low[x], b.low[y], b.high[x], b.high[y]}; };
    const Rect original = rect(box);
    QList<Rect> visible{original};
    for (const auto* other : neighbors) {
        const float plane = face.vertices.first()[axis];
        if (face.inward[axis] < 0 ? !(other->low[axis] <= plane && plane < other->high[axis])
                                  : !(other->low[axis] < plane && plane <= other->high[axis]))
            continue;
        QList<Rect> next;
        for (auto piece : std::as_const(visible))
            subtract(piece, rect(*other), next);
        if (next.isEmpty())
            return false;
        if (next.size() > 16)
            return true;
        visible.swap(next);
    }
    if (visible.size() != 1 || visible.first() == original)
        return true;
    const auto& clip = visible.first();
    auto integralUv = [&](QVector3D v) {
        const auto s = QVector3D::dotProduct(v, face.u) + face.shift.x();
        const auto t = QVector3D::dotProduct(v, face.v) + face.shift.y();
        return std::round(s) == s && std::round(t) == t;
    };
    auto vertices = face.vertices;
    for (auto& v : vertices) {
        if (!integralUv(v))
            return true;
        v[x] = v[x] == original.left ? clip.left : clip.right;
        v[y] = v[y] == original.bottom ? clip.bottom : clip.top;
        if (!integralUv(v))
            return true;
    }
    face.vertices.swap(vertices);
    return true;
}

struct Candidate {
    const MdlBrush* brush;
    int index; // world brushes are blockers only
    bool box;
    std::optional<Hull> hull; // Built once, only for pairs involving a non-box.
    bool valid = false;

    bool certify() {
        if (!hull)
            valid = hull.emplace().build(*brush);
        return valid;
    }
};

// All coordinates are exact multiples of 1 / hull.scale. Reduce the edge
// parameter before multiplying, so even long edges cannot overflow. Reject a
// crossing between grid points instead of rounding it into a visible region.
bool crossing(Point a, Point b, qint64 da, qint64 db, Point& hit) {
    const qint64 divisor = std::gcd(da, db);
    const qint64 weight = std::abs(da) / divisor;
    const qint64 denominator = weight + std::abs(db) / divisor;
    for (int k = 0; k < 3; ++k) {
        const auto delta = b[k] - a[k];
        if (delta % denominator)
            return false;
        hit[k] = a[k] + (delta / denominator) * weight;
    }
    return true;
}

using Ring = std::vector<Point>;
using Pieces = QList<BrushSurface>;
constexpr int maxPieces = 32;

bool exportableCorner(const BrushSurface& face, QVector3D v, QVector3D origin) {
    // Studio stores local float vertices and integer texture coordinates.
    const auto local = v - origin;
    for (int k = 0; k < 3; ++k)
        if (double(local[k]) != double(v[k]) - origin[k])
            return false;
    const auto s = QVector3D::dotProduct(v, face.u) + face.shift.x();
    const auto t = QVector3D::dotProduct(v, face.v) + face.shift.y();
    return std::isfinite(s) && std::isfinite(t) && std::round(s) == s && std::round(t) == t;
}

// Peel off the part outside each half-space. Only the remainder inside ALL
// half-spaces is hidden. No result is committed when any calculation fails.
bool subtractConvex(const BrushSurface& face, const Candidate& blocker, QVector3D origin, Pieces& result,
                    int& budget) {
    const auto& hull = *blocker.hull;
    budget -= int(face.vertices.size());
    if (budget < 0)
        return false;
    Ring inside(face.vertices.size());
    for (qsizetype i = 0; i < face.vertices.size(); ++i)
        if (!hull.exactPoint(face.vertices[i], inside[i]))
            return false;

    bool contact = false;
    std::vector<Ring> exposed;
    for (size_t i = 0; i < hull.planes.size(); ++i) {
        const auto& plane = hull.planes[i];
        budget -= int(inside.size());
        if (budget < 0)
            return false;
        // Unlike the full containment test, vertices here may be beyond
        // the blocker's bounds. Leave room for adding two magnitudes.
        const auto& n = plane.normal;
        const auto limit =
            (std::numeric_limits<qint64>::max() / 2) / (std::abs(n[0]) + std::abs(n[1]) + std::abs(n[2]));
        QVarLengthArray<qint64, 8> side;
        bool positive = false, negative = false;
        for (auto p : inside) {
            const auto delta = difference(p, plane.anchor);
            for (auto d : delta)
                if (std::abs(d) > limit)
                    return false;
            const auto distance = dot(n, delta);
            positive |= distance > 0;
            negative |= distance < 0;
            side.append(distance);
        }
        if (!positive && !negative) {
            const auto& other = blocker.brush->faces[i];
            if (contact || face.inward != -other.inward || face.distance != -other.distance)
                return false;
            contact = true;
            continue;
        }
        if (!positive)
            return false; // no common area, including edge or point contact
        if (!negative)
            continue;
        if (exposed.size() >= maxPieces)
            return false;
        Ring next;
        auto& outside = exposed.emplace_back();
        size_t prev = inside.size() - 1;
        for (size_t j = 0; j < inside.size(); ++j) {
            const auto a = side[prev], b = side[j];
            if ((a < 0 && b > 0) || (a > 0 && b < 0)) {
                Point hit;
                if (!crossing(inside[prev], inside[j], a, b, hit))
                    return false;
                next.push_back(hit);
                outside.push_back(hit);
            }
            if (b >= 0)
                next.push_back(inside[j]);
            if (b <= 0)
                outside.push_back(inside[j]);
            prev = j;
        }
        if (next.size() < 3 || outside.size() < 3)
            return false;
        inside.swap(next);
    }
    if (blocker.index < 0 && !contact)
        return false;
    if (exposed.empty())
        return true; // whole face
    for (auto v : face.vertices)
        if (!exportableCorner(face, v, origin))
            return false;
    for (const auto& ring : exposed) {
        auto& piece = result.emplaceBack(face);
        piece.vertices.clear();
        for (auto p : ring) {
            QVector3D v;
            for (int k = 0; k < 3; ++k)
                v[k] = float(double(p[k]) / hull.scale);
            Point roundTrip;
            if (!hull.exactPoint(v, roundTrip) || roundTrip != p || !exportableCorner(face, v, origin))
                return false;
            piece.vertices.append(v);
        }
        const auto& v = piece.vertices;
        for (int j = 2; j < v.size(); ++j)
            if (!(QVector3D::dotProduct(QVector3D::normal(v[0], v[j - 1], v[j]), face.inward) > 0))
                return false;
    }
    return true;
}

Pieces splitFace(const BrushSurface& face, const QList<const Candidate*>& blockers, QVector3D origin,
                 int& budget) {
    Pieces pieces{face};
    for (const auto* blocker : blockers) {
        if (pieces.isEmpty() || budget <= 0)
            break;
        Pieces next;
        for (const auto& piece : std::as_const(pieces)) {
            Pieces exposed;
            if (subtractConvex(piece, *blocker, origin, exposed, budget))
                next.append(std::move(exposed));
            else
                next.append(piece);
            if (next.size() > maxPieces)
                return pieces;
        }
        pieces.swap(next);
    }
    return pieces;
}

struct Visibility {
    QList<const MdlBrush*> boxes;
    QSet<int> hidden;
    QList<const Candidate*> cutters;
};
using Neighbors = std::vector<Visibility>;
Neighbors findNeighbors(const QList<MdlBrush>& brushes, MdlFaceOptions options, const QList<MdlBrush>& world,
                        std::vector<Candidate>& candidates) {
    Neighbors neighbors(brushes.size());
    if ((!options.internal || brushes.size() == 1) && !options.world)
        return neighbors;
    for (int i = 0; i < brushes.size(); ++i)
        if (opaque(brushes[i]))
            candidates.push_back({&brushes[i], i, axisAlignedBox(brushes[i])});
    if (candidates.empty())
        return neighbors;
    if (options.world) {
        // In separate-model mode most world geometry is far from each model.
        // Reject it before checking materials, corners or sorting candidates.
        QVector3D low = candidates.front().brush->low, high = candidates.front().brush->high;
        for (const auto& box : candidates) {
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], box.brush->low[k]);
                high[k] = std::max(high[k], box.brush->high[k]);
            }
        }
        for (const auto& b : world) {
            if (b.low.x() > high.x() || b.high.x() < low.x() || b.low.y() > high.y() || b.high.y() < low.y() ||
                b.low.z() > high.z() || b.high.z() < low.z())
                continue;
            if (opaque(b))
                candidates.push_back({&b, -1, axisAlignedBox(b)});
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const auto& a, const auto& b) { return a.brush->low.x() < b.brush->low.x(); });
    // Bound work for dense or degenerate selections. Missing a candidate
    // merely keeps geometry. Never assume coverage from a sample.
    int budget = 2000000;
    int planeBudget = 8000000; // vertex checks, shared by all non-box pairs
    auto hideCovered = [&](const Candidate& source, const Candidate& blocker) {
        if (source.index < 0)
            return;
        if (options.splitPartial)
            neighbors[source.index].cutters.append(&blocker);
        auto& hidden = neighbors[source.index].hidden;
        const auto& faces = source.brush->faces;
        for (int f = 0; f < faces.size() && planeBudget > 0; ++f) {
            if (!hidden.contains(f) &&
                covered(faces[f], *blocker.brush, *blocker.hull, blocker.index < 0, planeBudget))
                hidden.insert(f);
        }
    };
    for (auto i = candidates.begin(); i != candidates.end(); ++i) {
        const auto& a = *i->brush;
        for (auto j = i + 1; j != candidates.end() && j->brush->low.x() <= a.high.x(); ++j) {
            if (--budget < 0)
                return neighbors;
            if (i->index < 0 && j->index < 0)
                continue;
            const auto& b = *j->brush;
            const bool external = i->index < 0 || j->index < 0;
            if (!external && !options.internal)
                continue;
            if (a.low.y() > b.high.y() || b.low.y() > a.high.y() || a.low.z() > b.high.z() ||
                b.low.z() > a.high.z())
                continue;
            if (!i->box || !j->box) {
                if (planeBudget > 0 && i->certify() && j->certify()) {
                    hideCovered(*i, *j);
                    hideCovered(*j, *i);
                }
                continue;
            }
            if (external && a.high.x() != b.low.x() && b.high.x() != a.low.x() && a.high.y() != b.low.y() &&
                b.high.y() != a.low.y() && a.high.z() != b.low.z() && b.high.z() != a.low.z())
                continue;
            if (i->index >= 0)
                neighbors[i->index].boxes.append(&b);
            if (j->index >= 0)
                neighbors[j->index].boxes.append(&a);
        }
    }
    return neighbors;
}
} // namespace

MdlGeometry prepareMdlFaces(QList<MdlBrush> brushes, MdlFaceOptions options, const QList<MdlBrush>& world) {
    MdlGeometry result;
    // The sorted candidate storage owns the certified hulls referenced by cutters.
    std::vector<Candidate> candidates;
    const auto neighbors = findNeighbors(brushes, options, world, candidates);
    int cutBudget = 8000000;
    QVector3D origin;
    if (options.splitPartial && !brushes.isEmpty()) {
        QVector3D low = brushes.at(0).low, high = brushes.at(0).high;
        for (const auto& brush : std::as_const(brushes))
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], brush.low[k]);
                high[k] = std::max(high[k], brush.high[k]);
            }
        origin = (low + high) * .5f;
    }
    result.brushes.reserve(brushes.size());
    for (int i = 0; i < brushes.size(); ++i) {
        const auto& b = brushes.at(i);
        auto& out = result.brushes.emplaceBack(MdlBrush{b.low, b.high, {}});
        bool exportable = false;
        for (int f = 0; f < b.faces.size(); ++f) {
            auto face = b.faces[f];
            if (skipSurface(face.texture.toUpper(), options))
                continue;
            exportable = true;
            const int triangles = int(face.vertices.size()) - 2;
            result.before += triangles;
            if (neighbors[i].hidden.contains(f) ||
                (!neighbors[i].boxes.isEmpty() && !trim(face, b, neighbors[i].boxes)))
                continue;
            if (!neighbors[i].cutters.isEmpty() && cutBudget > 0) {
                auto pieces = splitFace(face, neighbors[i].cutters, origin, cutBudget);
                for (const auto& piece : std::as_const(pieces))
                    result.after += int(piece.vertices.size()) - 2;
                out.faces.append(std::move(pieces));
            } else {
                result.after += triangles;
                out.faces.append(std::move(face));
            }
        }
        result.missingSurface |= !exportable;
    }
    // A fully buried constituent is valid, an empty MDL is not.
    if (!result.after && result.before > 0 && (options.internal || options.world))
        return prepareMdlFaces(std::move(brushes), {false, false, options.skipNull});
    return result;
}
} // namespace gams
