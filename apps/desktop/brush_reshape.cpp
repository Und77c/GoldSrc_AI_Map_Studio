#include "ui_language.h"
#include "brush_reshape.h"
#include "brush_batch.h"
#include "vertex_lookup.h"
#include "carve_review.h"
#include "selection_curve.h"
#include "road_seam.h"
#include "brush_selection.h"
#include "carve_merge.h"
#include "core/map_core/source.h"
#include "core/map_core/document_edit.h"
#include "core/map_core/primitive_profile.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/carve_stamp.h"
#include "services/compiler/map_diagnostics.h"
#include <QMap>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <memory>
#include <vector>

namespace gams {
namespace {
constexpr float tolerance = 0.008f;
bool near(QVector3D a, QVector3D b) { return (a - b).lengthSquared() <= tolerance * tolerance; }
Error invalid(QString why) { return {"brush.shape", std::move(why), "MAP"}; }
float dot(QVector3D a, QVector3D b) { return QVector3D::dotProduct(a, b); }
QVector3D cross(QVector3D a, QVector3D b) { return QVector3D::crossProduct(a, b); }
bool contains(const QList<QVector3D>& points, QVector3D p) {
    return std::any_of(points.begin(), points.end(), [&](auto q) { return near(q, p); });
}
QByteArray point(QVector3D p) {
    auto number = [](float v) { return QByteArray::number(v, 'g', std::numeric_limits<float>::max_digits10); };
    return "( " + number(p.x()) + " " + number(p.y()) + " " + number(p.z()) + " )";
}
struct Plane {
    QVector3D a, b, c;
    QVector3D normal() const { return cross(b - a, c - a).normalized(); }
};
bool current(const MapDraft& d, const SceneBrush& b) {
    const int row = d.rowOfEntity(b.entity);
    return d.editable(b.entity) && b.sourceDigest == d.document().sha256() && row >= 0 && b.index >= 0 &&
           b.index < d.document().entities()[row].brushes.size() &&
           b.faces.size() == d.document().entities()[row].brushes[b.index].faces.size();
}
const MapBrush& sourceBrush(const MapDraft& d, const SceneBrush& b) {
    return d.document().entities().at(d.rowOfEntity(b.entity)).brushes.at(b.index);
}
QByteArray faceLine(const MapDocument& doc, const MapFace& donor, const Plane& p) {
    const auto original = doc.view(donor.span).toByteArray();
    auto pos = original.indexOf(')');
    pos = original.indexOf(')', pos + 1);
    pos = original.indexOf(')', pos + 1);
    return point(p.a) + " " + point(p.b) + " " + point(p.c) + original.mid(pos + 1);
}
QByteArray faceMaterial(const MapDocument& doc, const MapFace& face, const Plane& plane) {
    auto token = face.texture;
    if (doc.view({token.begin - 1, token.begin}) == "\"") {
        --token.begin;
        ++token.end;
    }
    return point(plane.a) + " " + point(plane.b) + " " + point(plane.c) + " " + doc.view(token).toByteArray();
}
bool hasStableTextureAxes(QVector3D normal, QVector3D u, QVector3D v) {
    // Leave room for BSP plane rounding. Near-collinear projections can pass
    // the source check and still collapse when RAD reconstructs the face.
    return std::abs(dot(normal, cross(u.normalized(), v.normalized()))) >= .02f;
}
bool hasStableProjection(const MapFace& face, QVector3D normal) {
    if (face.projection != MapProjection::Valve220)
        return true;
    const auto axes = textureVectors(face, normal);
    auto vector = [](const auto& axis) { return QVector3D(float(axis[0]), float(axis[1]), float(axis[2])); };
    return hasStableTextureAxes(normal, vector(axes[0]), vector(axes[1]));
}
QByteArray projectedAxes(const MapFace& face, QVector3D normal) {
    const auto basis = classicTextureBasis(normal);
    auto number = [](double value) { return QByteArray::number(value, 'g', 15); };
    QByteArray result;
    for (int i = 0; i < 2; ++i)
        result += " [ " + number(basis[i].x()) + " " + number(basis[i].y()) + " " +
                  number(basis[i].z()) + " " + number(face.shift[i]) + " ]";
    return result + " " + number(face.rotation) + " " + number(face.scale[0]) + " " + number(face.scale[1]);
}
QByteArray projectedFaceLine(const MapDocument& doc, const MapFace& face, const Plane& plane) {
    const auto normal = plane.normal();
    if (hasStableProjection(face, normal))
        return faceLine(doc, face, plane);
    return faceMaterial(doc, face, plane) + projectedAxes(face, normal);
}
// Solve two planar texture gradients from the original UVs at three moved corners.
Result<QByteArray> lockedFace(const MapDocument& doc, const MapFace& face, const BrushSurface& surface,
                              const Plane& plane, const std::array<QVector3D, 3>& old,
                              float minimumAxisRatio = 0) {
    const auto a = plane.b - plane.a, b = plane.c - plane.a, n = plane.normal();
    const float det = dot(a, cross(b, n));
    if (std::abs(det) < 1e-7f)
        return invalid(uiText("此面无法锁定 UV。"));
    const auto basis = classicTextureBasis(n);
    auto line = faceMaterial(doc, face, plane);
    std::array<double, 2> shifts{}, scales{}, h{}, v{};
    std::array<QVector3D, 2> mappedAxes;
    auto number = [](double value) { return QByteArray::number(value, 'g', 13); };
    for (int k = 0; k < 2; ++k) {
        const auto grad = k ? surface.v : surface.u;
        auto vec = (cross(b, n) * dot(grad, old[1] - old[0]) + cross(n, a) * dot(grad, old[2] - old[0])) / det;
        shifts[k] = (k ? surface.shift.y() : surface.shift.x()) + dot(grad, old[0]) - dot(vec, plane.a);
        if (face.projection == MapProjection::Valve220) {
            const auto length = vec.length();
            if (length < std::max(1e-8f, grad.length() * minimumAxisRatio))
                return invalid(uiText("移动会压扁纹理。"));
            vec /= length;
            mappedAxes[k] = vec;
            scales[k] = 1. / length;
            line += " [ " + number(vec.x()) + " " + number(vec.y()) + " " + number(vec.z()) + " " +
                    number(shifts[k]) + " ]";
        } else {
            const auto omitted = cross(basis[0], basis[1]);
            const float offset = dot(vec, omitted) / dot(n, omitted);
            vec -= offset * n;
            shifts[k] += offset * dot(n, plane.a);
            h[k] = dot(vec, basis[0]);
            v[k] = dot(vec, basis[1]);
        }
    }
    if (face.projection == MapProjection::Valve220 && !hasStableTextureAxes(n, mappedAxes[0], mappedAxes[1]))
        return invalid(uiText("移动会压扁纹理。"));
    double rotation = face.rotation;
    if (face.projection == MapProjection::Classic) {
        const double len = std::hypot(h[0], v[0]), angle = std::atan2(-v[0], h[0]);
        const auto sv = std::sin(angle) * h[1] + std::cos(angle) * v[1];
        if (len < 1e-8 || std::abs(sv) < 1e-8 ||
            std::abs(std::cos(angle) * h[1] - std::sin(angle) * v[1]) > 1e-5 * (1 + std::abs(sv)))
            return invalid(uiText("经典 MAP 无法表示此 UV 剪切，请调整顶点或关闭 UV 锁定。"));
        rotation = angle * 180. / 3.141592653589793;
        scales = {1. / len, 1. / sv};
        line += " " + number(shifts[0]) + " " + number(shifts[1]);
    }
    return QByteArray(line + " " + number(rotation) + " " + number(scales[0]) + " " + number(scales[1]));
}
// The paired cap planes share the same translated points, even when the source plane is oblique.
QByteArray parallelFace(const MapDocument& doc, const MapFace& face, QVector3D offset, bool reversed = false,
                        const MapFace* material = nullptr, QVector3D normal = {}) {
    if (offset.isNull() && !reversed && !material)
        return doc.view(face.span).toByteArray();
    QByteArray line;
    for (int j : {0, reversed ? 2 : 1, reversed ? 1 : 2}) {
        line += "(";
        for (int k = 0; k < 3; ++k)
            line += " " + QByteArray::number(face.points[j][k] + double(offset[k]), 'g', 17);
        line += " ) ";
    }
    const auto& donor = material ? *material : face;
    auto start = donor.texture.begin;
    if (doc.view({start - 1, start}) == "\"")
        --start;
    if (material && !hasStableProjection(donor, normal)) {
        const auto end = donor.texture.end + (start != donor.texture.begin);
        return line + doc.view({start, end}).toByteArray() + projectedAxes(donor, normal);
    }
    return line + doc.view({start, donor.span.end}).toByteArray();
}
// Replace only parsed face spans. Keep brush comments and unmodified face records verbatim.
QByteArray rewrite(const MapDocument& doc, const MapBrush& source, const QList<QList<QByteArray>>& lines) {
    auto bytes = doc.view(source.span).toByteArray();
    for (int i = int(source.faces.size()) - 1; i >= 0; --i) {
        auto span = source.faces[i].span;
        QByteArray replacement;
        for (const auto& line : lines[i]) {
            if (!replacement.isEmpty())
                replacement += '\n';
            replacement += line;
        }
        bytes.replace(span.begin - source.span.begin, span.end - span.begin, replacement);
    }
    return bytes;
}
// Keep the portion of each existing face in the positive half-space and close it with the cut face.
QByteArray halfBrush(const MapDocument& doc, const MapBrush& source, const SceneBrush& mesh, QVector3D normal,
                     QVector3D origin, const QByteArray& cap, int capSlot) {
    QList<QList<QByteArray>> lines(source.faces.size());
    for (int i = 0; i < mesh.faces.size(); ++i) {
        const auto& vertices = mesh.faces[i].vertices;
        if (std::any_of(vertices.begin(), vertices.end(),
                        [&](auto p) { return dot(normal, p - origin) > tolerance; }))
            lines[i] << doc.view(source.faces[i].span).toByteArray();
    }
    lines[capSlot] << cap;
    return rewrite(doc, source, lines);
}
// A working convex brush after clipping; its face spans always refer to its own document.
struct Fragment {
    MapDocument doc;
    MapBrush brush;
    SceneBrush mesh;
    bool load(const QByteArray& bytes) {
        auto parsed = MapDocument::parse("{\n" + bytes + "\n}");
        if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1 ||
            parsed.value().entities().first().brushes.size() != 1)
            return false;
        doc = parsed.value();
        brush = doc.entities().first().brushes.first();
        mesh = SceneBrush{};
        return SceneBrush::mesh(doc, brush, mesh);
    }
};

// Leave the upper longitudinal half in rest, and return the lower half in left.
bool splitAtStation(Fragment& rest, Fragment& left, QVector3D axis, double station) {
    const auto& mesh = rest.mesh;
    auto center = (mesh.low + mesh.high) * .5f;
    center += axis * float(station - dot(center, axis));
    const QVector3D across(-axis.y(), axis.x(), 0);
    const Plane cut{center, center + across * 64, center + QVector3D(0, 0, 64)};
    int donor = 0;
    for (int i = 1; i < mesh.faces.size(); ++i)
        if (std::abs(dot(mesh.faces[i].inward, axis)) > std::abs(dot(mesh.faces[donor].inward, axis)))
            donor = i;
    auto half = [&](bool right) {
        return halfBrush(rest.doc, rest.brush, mesh, right ? axis : -axis, center,
                         faceLine(rest.doc, rest.brush.faces[donor], right ? cut : Plane{cut.a, cut.c, cut.b}),
                         donor);
    };
    const auto low = half(false), high = half(true);
    return left.load(low) && rest.load(high);
}

// Only facets with a patch inside the wall should split it. Apply all
// other planes last to retain the separating-plane and containment checks.
float contactArea(const SceneBrush& target, const BrushSurface& face) {
    auto polygon = face.vertices;
    for (const auto& wall : target.faces) {
        auto a = polygon.last();
        auto distance = [&](QVector3D p) { return dot(wall.inward, p - wall.vertices.front()); };
        float da = distance(a);
        QList<QVector3D> next;
        for (auto b : std::as_const(polygon)) {
            const float db = distance(b);
            if ((da > 0) != (db > 0))
                next << a + (b - a) * (da / (da - db));
            if (db > 0)
                next << b;
            a = b;
            da = db;
        }
        if (next.size() < 3)
            return 0;
        polygon = std::move(next);
    }
    QVector3D sum;
    for (int i = 2; i < polygon.size(); ++i)
        sum += cross(polygon[i - 1] - polygon[0], polygon[i] - polygon[0]);
    return sum.length() * .5f;
}

// BSP can discard one of two almost coplanar triangles even when CSG emitted
// both. Prefer moving one shared corner onto the plane of the other three.
// If that would be too far, try a plane parallel to the shared edge through
// the opposite corners. Both endpoints then move inward. Limit normal
// depth to 1/8 unit even on an oblique edge with up to 1/4 unit travel.
constexpr float maxCornerMove = .125f;
constexpr float maxEdgeMove = .25f;
bool flattenFold(MapBrush& tool, const SceneBrush& mesh, int i, int j, bool balanced) {
    const auto& face = tool.faces.at(i);
    const auto& other = tool.faces.at(j);
    const auto inward = mesh.faces.at(i).inward;
    using Point = std::array<double, 3>;
    std::array<Point, 2> shared{};
    Point a{}, b{};
    int sharedCount = 0;
    for (const auto& p : face.points) {
        if (std::find(other.points.begin(), other.points.end(), p) == other.points.end())
            a = p;
        else if (sharedCount < 2)
            shared[sharedCount++] = p;
        else
            return false;
    }
    if (sharedCount != 2)
        return false;
    for (const auto& p : other.points)
        if (p != shared[0] && p != shared[1])
            b = p;
    auto vec = [](const Point& p) { return QVector3D(p[0], p[1], p[2]); };
    // A MAP plane's defining points need not be actual brush corners.
    for (int index : {i, j})
        for (const auto& p : tool.faces.at(index).points)
            if (std::none_of(
                    mesh.faces[index].vertices.cbegin(), mesh.faces[index].vertices.cend(),
                    [&](auto v) { return (v - vec(p)).lengthSquared() < maxCornerMove * maxCornerMove; }))
                return false;
    if (balanced) {
        auto n = cross(vec(b) - vec(a), vec(shared[0]) - vec(shared[1])).normalized();
        if (dot(n, inward) < 0)
            n = -n;
        for (const auto& corner : shared) {
            const auto p = vec(corner);
            const auto depth = dot(n, vec(a) - p);
            if (depth <= 0 || depth >= maxCornerMove)
                return false;
            double best = maxEdgeMove;
            Point to{};
            for (const auto& side : mesh.faces)
                for (auto v : side.vertices) {
                    const auto diff = v - p;
                    const auto d = dot(n, diff);
                    if (d < depth)
                        continue;
                    const auto move = diff * (depth / d);
                    if (move.length() >= best)
                        continue;
                    best = move.length();
                    for (int k = 0; k < 3; ++k)
                        to[k] = corner[k] + move[k];
                }
            if (best >= maxEdgeMove)
                return false;
            for (auto& side : tool.faces)
                for (auto& v : side.points)
                    if (v == corner)
                        v = to;
        }
        return true;
    }
    double best = maxCornerMove;
    Point from{}, to{};
    for (int k : {0, 1}) {
        auto p = vec(shared[k]);
        auto n = QVector3D::normal(vec(a), vec(b), vec(shared[1 - k]));
        if (dot(n, inward) < 0)
            n = -n;
        const auto depth = dot(n, vec(a) - p);
        if (depth <= 0 || depth > maxCornerMove)
            continue;
        for (const auto& side : mesh.faces) {
            for (auto corner : side.vertices) {
                const auto dir = (corner - p).normalized();
                const auto approach = dot(n, dir);
                if (approach <= 0)
                    continue;
                const double distance = double(depth) / approach;
                if (distance >= best || distance > (corner - p).length())
                    continue;
                best = distance;
                from = shared[k];
                for (int axis = 0; axis < 3; ++axis)
                    to[axis] = from[axis] + distance * dir[axis];
            }
        }
    }
    if (best >= maxCornerMove)
        return false;
    for (auto& side : tool.faces)
        for (auto& p : side.points)
            if (p == from)
                p = to;
    return true;
}

// A flattened vertex can land on an edge rather than another vertex.
// Check against the original hull so successive folds cannot drift.
bool safeCutter(const QList<BrushSurface>& original, const SceneBrush& rebuilt, float budget,
                bool allowInterior = false) {
    for (const auto& face : rebuilt.faces)
        for (auto p : face.vertices)
            for (const auto& old : original)
                if (dot(old.inward, p - old.vertices.front()) < -.0001f)
                    return false;
    for (const auto& old : original)
        for (auto v : old.vertices) {
            bool retained = false;
            for (const auto& face : rebuilt.faces) {
                for (int k = 0; k < face.vertices.size(); ++k) {
                    const auto a = face.vertices[k];
                    const auto edge = face.vertices[(k + 1) % face.vertices.size()] - a;
                    const auto t =
                        std::clamp(dot(v - a, edge) / std::max(edge.lengthSquared(), 1.e-10f), 0.f, 1.f);
                    if ((v - a - t * edge).lengthSquared() <= budget * budget) {
                        retained = true;
                        break;
                    }
                }
                if (retained)
                    break;
            }
            if (!retained && allowInterior) {
                // A corner can project into the interior of the joined polygon.
                // Check the orthogonal projection against every half-space.
                for (const auto& face : rebuilt.faces) {
                    const float distance = dot(face.inward, face.vertices.first() - v);
                    if (distance < 0 || distance > budget)
                        continue;
                    const auto projection = v + distance * face.inward;
                    if (std::all_of(rebuilt.faces.cbegin(), rebuilt.faces.cend(), [&](const auto& side) {
                            return dot(side.inward, projection - side.vertices.first()) >= -.0001f;
                        })) {
                        retained = true;
                        break;
                    }
                }
            }
            if (!retained)
                return false;
        }
    return true;
}

// The three MAP points can lie outside the actual polygon. Build a chord
// from the clipped faces instead, leaving all other support planes fixed.
bool chordFold(MapBrush& tool, const BrushSurface& a, const BrushSurface& b, int i, int j) {
    int shared = 0;
    for (auto p : a.vertices)
        shared += contains(b.vertices, p);
    if (shared < 2)
        return false;
    auto reach = [](const BrushSurface& side, const BrushSurface& other) {
        float distance = 0;
        for (auto p : side.vertices)
            distance = std::max(distance, dot(other.inward, p - other.vertices.first()));
        return distance;
    };
    const auto da = reach(a, b), db = reach(b, a);
    if (da <= 0 || db <= 0)
        return false;
    const auto normal = (da * a.inward + db * b.inward).normalized();
    const auto origin = a.vertices.first();
    float depth = 0;
    for (const auto* side : {&a, &b})
        for (auto p : side->vertices)
            depth = std::max(depth, dot(normal, p - origin));
    for (const auto* side : {&a, &b})
        for (auto p : side->vertices)
            if (depth - dot(normal, p - origin) > maxCornerMove)
                return false;
    const auto center = origin + normal * depth;
    const auto axis = std::abs(normal.z()) < .8f ? QVector3D(0, 0, 1) : QVector3D(0, 1, 0);
    const auto u = cross(normal, axis).normalized() * 64;
    auto& points = tool.faces[i].points;
    int k = 0;
    for (auto p : {center, center + u, center + cross(normal, u)}) {
        if (std::max({std::abs(p.x()), std::abs(p.y()), std::abs(p.z())}) > 32768)
            return false;
        points[k++] = {p.x(), p.y(), p.z()};
    }
    tool.faces.removeAt(j);
    return true;
}

void stabilizeCutter(const MapDocument& doc, MapBrush& tool, SceneBrush& mesh, bool spansBrushes) {
    const auto original = mesh.faces;
    for (int i = 0; i < mesh.faces.size(); ++i) {
        for (int j = i + 1; j < mesh.faces.size(); ++j) {
            const auto& a = mesh.faces.at(i);
            const auto& b = mesh.faces.at(j);
            // Limit this correction to normals differing by at most 1 in 100.
            if ((a.inward - b.inward).lengthSquared() > .01f * .01f)
                continue;
            auto candidate = tool;
            float budget = maxCornerMove;
            if (!flattenFold(candidate, mesh, i, j, false)) {
                candidate = tool;
                if (!flattenFold(candidate, mesh, i, j, true))
                    continue;
                budget = maxEdgeMove;
            }
            candidate.faces.removeAt(j);
            SceneBrush rebuilt;
            if (!SceneBrush::mesh(doc, candidate, rebuilt) || !safeCutter(original, rebuilt, budget))
                continue;
            tool = std::move(candidate);
            mesh = std::move(rebuilt);
            break;
        }
    }
    // A merge may expose another shallow fold earlier in the list.
    // Always compare against the input hull, including on the second pass.
    for (int pass = 0; pass < 2; ++pass) {
        const auto count = mesh.faces.size();
        for (int i = 0; i < mesh.faces.size(); ++i) {
            for (int j = i + 1; j < mesh.faces.size(); ++j) {
                const auto& a = mesh.faces.at(i);
                const auto& b = mesh.faces.at(j);
                if ((a.inward - b.inward).lengthSquared() > .01f * .01f)
                    continue;
                auto candidate = tool;
                SceneBrush rebuilt;
                if (!chordFold(candidate, a, b, i, j) || !SceneBrush::mesh(doc, candidate, rebuilt) ||
                    !safeCutter(original, rebuilt, maxEdgeMove, spansBrushes))
                    continue;
                tool = std::move(candidate);
                mesh = std::move(rebuilt);
                break;
            }
        }
        if (count == mesh.faces.size())
            break;
    }
}

// Favor fragments with enough depth for CSG to distinguish their planes.
struct CarveQuality {
    QList<int> cuts, smallCuts, narrowCuts;
    double totalVolume = 0;
    int micro = 0;
    int reported = 0;
    int shortEdges = 0;
    int smallFaces = 0;
    int brittle = 0;
    int warnings = 0;
    int trimmed = 0;
    bool thin = false;
    bool tinyFace = false;
    int pieces = 0;
    // Nearest vertex outside a face's own plane. A long edge alone
    // doesn't rule out a near miss between a vertex and a cutting plane.
    float clearance = 1;
    float smallestArea = 1;
    float shortest = 1;
    float worst = 1;
    float penalty = 0;
    bool measure(const SceneBrush& piece, const MapBrush& brush, bool clean) {
        ++pieces;
        QList<int> small;
        const auto metrics = measureCarve(piece,clean ? &small : nullptr);
        const auto depth = metrics.depth, maxArea = metrics.maxArea, minArea = metrics.minArea;
        clearance = std::min(clearance,metrics.clearance);
        shortest = std::min(shortest,metrics.shortest);
        shortEdges += metrics.shortEdges;
        // Heuristics from synthetic CSG failures, not compiler limits. A single
        // tiny bevel on an otherwise substantial solid need not be rejected.
        const auto volume = convexBrushVolume(brush);
        totalVolume += volume.value_or(std::numeric_limits<double>::infinity());
        const bool undersized = volume && defaultSmallBrushVolume - *volume >
            64 * std::numeric_limits<double>::epsilon() * defaultSmallBrushVolume;
        micro += undersized;
        smallFaces += minArea < .25f;
        smallestArea = std::min(smallestArea, minArea);
        thin |= depth < .5f;
        tinyFace |= minArea < .02f;
        const bool risk = metrics.sliver();
        warnings += risk;
        reported += risk || undersized;
        brittle += depth < .3f && minArea < .1f;
        const float size = std::min({1.f, depth, maxArea * .1f});
        worst = std::min(worst, size);
        penalty += (1 - size) + .2f * (1 - std::min(1.f, minArea * 2));
        // On repeated cuts CSG can lose both sides of a near-zero slice,
        // or drop just enough tiny faces to leave a formerly bounded hull open.
        // Keep authored walls, axis-aligned slabs and substantial pieces intact.
        if (!clean || depth >= .25f || (depth >= .04f && small.isEmpty()))
            return false;
        if (std::all_of(piece.faces.cbegin(), piece.faces.cend(), [](const BrushSurface& face) {
                const auto n = face.inward;
                return std::max({std::abs(n.x()), std::abs(n.y()), std::abs(n.z())}) >= .999999f;
            }))
            return false;
        if (!volume || !(*volume > 0 && *volume < 32))
            return false;
        if (depth >= .04f) {
            auto retained = brush;
            for (int i : std::as_const(small))
                retained.faces.removeAt(i);
            if (retained.faces.size() >= 4 && !hasUnboundedBrushInterior(retained))
                return false;
        }
        warnings -= risk;
        reported -= risk || undersized;
        return true;
    }
    // These bounds steer retries only. They never authorize deletion.
    bool improvesRecess(const CarveQuality& previous) const {
        if (previous.thin && worst > previous.worst)
            return true;
        if (shortest < .125f || pieces > previous.pieces)
            return false;
        if (worst < previous.worst && !(shortest >= 1 && previous.penalty > 0))
            return false;
        return previous.penalty > 0 || pieces < previous.pieces || shortest >= 1;
    }
    bool improvesSweep(const CarveQuality& initial, const CarveQuality& best, bool smallCap) const {
        if (trimmed || brittle > best.brittle || warnings > best.warnings || worst < .25f ||
            worst * shortest <= best.worst * best.shortest)
            return false;
        // A single tiny cap can outweigh an otherwise healthy subdivision.
        if (smallCap && worst >= .3f && smallestArea >= .1f && shortest >= .5f)
            return true;
        return worst >= initial.worst && penalty < initial.penalty * .75f && (shortest >= .1f || worst >= 1);
    }
    // Both incident faces count a short edge. Prefer avoiding whole small
    // brushes, then tiny faces, and use edge count to break close ties.
    int risk() const { return 16 * micro + 8 * smallFaces + shortEdges; }
    float score() const { return worst - penalty * .01f - 10 * brittle - 100 * trimmed; }
};

// nullopt means no volume intersection; an empty replacement means complete containment.
Result<std::optional<QByteArray>> cutInOrder(const MapDraft& draft, const SceneBrush& target,
                                             const SceneBrush& cutter, const MapBrush& tool,
                                             const QList<int>& order, CarveQuality& quality) {
    const auto& doc = draft.document();
    const auto& original = sourceBrush(draft, target);
    Fragment rest{doc, original, target};
    QList<QByteArray> outside;
    qsizetype total = 0;
    for (int i : order) {
        const auto& plane = cutter.faces[i];
        const auto& coords = tool.faces[i].points[0];
        const QVector3D origin(coords[0], coords[1], coords[2]);
        bool positive = false, negative = false;
        for (const auto& face : rest.mesh.faces) {
            for (auto vertex : face.vertices) {
                const auto dist = dot(plane.inward, vertex - origin);
                positive |= dist > tolerance;
                negative |= dist < -tolerance;
            }
        }
        if (!positive)
            return std::optional<QByteArray>{};
        if (!negative)
            continue;
        // Each exterior slice is final. Only the inside continues to the next cutter plane.
        const auto donor = std::max_element(
            target.faces.cbegin(), target.faces.cend(), [&](const BrushSurface& a, const BrushSurface& b) {
                return std::abs(dot(a.inward, plane.inward)) < std::abs(dot(b.inward, plane.inward));
            });
        const auto& material = original.faces[donor - target.faces.cbegin()];
        auto half = [&](bool reversed) {
            return halfBrush(rest.doc, rest.brush, rest.mesh, reversed ? -plane.inward : plane.inward, origin,
                             parallelFace(doc, tool.faces[i], {}, reversed, &material, plane.inward), 0);
        };
        auto piece = half(true);
        if (!target.group.isNull())
            piece.remove(1, piece.indexOf('\n'));
        total += piece.size() + 1;
        if (total > maxMapBytes)
            return invalid(uiText("雕刻结果超出 MAP 大小限制。"));
        outside.append(std::move(piece));
        quality.cuts.append(i);
        if (!rest.load(half(false)))
            return invalid(uiText("刀具产生了无法闭合的切面，请调整位置或尺寸。"));
    }
    const bool world = target.entity == 0 && draft.firstValue(target.entity, "classname") == "worldspawn";
    const auto stamp = verifiedStamp(doc.view(original.span).toByteArray());
    const bool clean = world && !stamp.isEmpty() && tool.faces.size() > 6;
    const bool mark = !stamp.isEmpty() || outside.size() > 1;
    for (int i = int(outside.size()) - 1; i >= 0; --i) {
        auto& piece = outside[i];
        if (!rest.load(piece))
            return invalid(uiText("雕刻后有墙块无法闭合，请调整刀具。"));
        const int before = quality.micro, edges = quality.shortEdges;
        if (quality.measure(rest.mesh, rest.brush, clean)) {
            outside.removeAt(i);
            ++quality.trimmed;
            continue;
        }
        if (quality.micro != before)
            quality.smallCuts.append(quality.cuts[i]);
        else if (edges < quality.shortEdges)
            quality.narrowCuts.append(quality.cuts[i]);
        if (!stamp.isEmpty() && piece.endsWith(stamp + '}'))
            piece.remove(piece.size() - 1 - stamp.size(), stamp.size());
        if (mark)
            piece.insert(piece.size() - 1, carveStamp(piece));
    }
    return std::optional<QByteArray>{outside.join('\n')};
}

Result<std::optional<QByteArray>> subtractBrush(const MapDraft& draft, const SceneBrush& target,
                                                const SceneBrush& cutter, const MapBrush& tool,
                                                CarveQuality& quality) {
    // Preserve the original subdivision for a simple block or ramp with a
    // recess through just one face. Reordering healthy bevels can create
    // additional T-junctions. A tiny facet on a slope can lose the entire
    // side at BSP time even if the fragment itself has substantial depth.
    int exposed = 0;
    if (target.faces.size() <= 6) {
        for (const auto& wall : target.faces) {
            if (contactArea(cutter, wall) > .00001f && ++exposed > 1)
                break;
        }
    }
    const bool blockRecess = exposed == 1 && target.faces.size() == 6;
    QList<int> order, deferred;
    QList<float> areas;
    auto contacts = [&] {
        for (int i = 0; i < cutter.faces.size(); ++i) {
            areas << contactArea(target, cutter.faces[i]);
            (areas.last() > .00001f ? order : deferred).append(i);
        }
    };
    // A short edge can disappear even on a thick slice. Try the contacting
    // planes in reverse, retaining the other planes as containment checks.
    auto retryRecess = [&](Result<std::optional<QByteArray>>& result) {
        if (!blockRecess || !result || !result.value() || result.value()->isEmpty() || quality.shortest >= 1)
            return;
        if (!verifiedStamp(draft.document().view(sourceBrush(draft, target).span).toByteArray()).isEmpty())
            return;
        if (areas.isEmpty())
            contacts();
        if (order.size() < 2)
            return;
        auto reverse = order;
        std::reverse(reverse.begin(), reverse.end());
        CarveQuality other;
        auto alternative = cutInOrder(draft, target, cutter, tool, reverse + deferred, other);
        if (!alternative || !alternative.value() || alternative.value()->isEmpty() || other.trimmed)
            return;
        if (other.thin || other.worst < .25f) {
            const bool smallCap = quality.thin && quality.smallestArea < .1f && quality.penalty < 1;
            if (!smallCap && (quality.worst >= .35f || quality.penalty < 1))
                return;
            // Both directions create slivers. Try a bounded set of sweeps
            // across the contact patch. Require a larger depth/edge product
            // without introducing any new brittle or discarded pieces.
            const auto initial = quality;
            const auto middle = (target.low + target.high) * .5f;
            auto sweep = [&](auto rank) {
                auto indices = reverse;
                std::stable_sort(indices.begin(), indices.end(), [&](int i, int j) {
                    return rank(cutter.faces.at(i)) < rank(cutter.faces.at(j));
                });
                CarveQuality q;
                auto probe = cutInOrder(draft, target, cutter, tool, indices + deferred, q);
                if (probe && probe.value() && !probe.value()->isEmpty() &&
                    q.improvesSweep(initial, quality, smallCap)) {
                    quality = q;
                    result = std::move(probe);
                }
            };
            sweep([&](const BrushSurface& f) { return dot(f.inward, middle - f.vertices.first()); });
            for (int axis = 0; axis < 3; ++axis)
                for (int direction : {-1, 1})
                    sweep([&](const BrushSurface& f) { return direction * f.vertices.first()[axis]; });
            return;
        }
        // Prioritize depth when a slice is too thin. On solid cuts avoid
        // adding seams or exchanging a sound layout for a shallower one.
        if (other.improvesRecess(quality)) {
            quality = other;
            result = std::move(alternative);
        }
    };
    if (exposed == 1) {
        QList<int> original;
        for (int i = 0; i < cutter.faces.size(); ++i)
            original << i;
        auto result = cutInOrder(draft, target, cutter, tool, original, quality);
        const bool stable = blockRecess ? !quality.thin : !quality.tinyFace && quality.worst >= .3f;
        if (result && (!result.value() || stable)) {
            retryRecess(result);
            return result;
        }
        quality = {};
    }
    contacts();
    const auto center = (target.low + target.high) * .5f;
    const auto depth = [&](int i) {
        const auto& face = cutter.faces[i];
        return dot(face.inward, center - face.vertices.front());
    };
    if (target.faces.size() > 6)
        std::stable_sort(order.begin(), order.end(), [&](int i, int j) { return depth(i) > depth(j); });
    auto best = cutInOrder(draft, target, cutter, tool, order + deferred, quality);
    retryRecess(best);
    if (order.size() < 2 || (best && (!best.value() || (best.value()->isEmpty() && !quality.trimmed) ||
                                      (blockRecess && !quality.warnings))))
        return best;
    auto retry = [&](const QList<int>& candidate) {
        CarveQuality q;
        auto alternative = cutInOrder(draft, target, cutter, tool, candidate + deferred, q);
        if (alternative && alternative.value() && !alternative.value()->isEmpty() &&
            (!best || q.score() > quality.score())) {
            best = std::move(alternative);
            quality = q;
        }
    };
    if (best && quality.score() >= 1)
        return best;
    // Bound the retries. Every attempt starts from the same source brush,
    // includes all cutter planes and must rebuild every retained piece.
    const auto initial = order;
    std::stable_sort(order.begin(), order.end(), [&](int i, int j) { return areas[i] < areas[j]; });
    retry(order);
    if (!best || quality.score() < .5f) {
        std::reverse(order.begin(), order.end());
        retry(order);
    }
    if (!best || quality.score() < .5f) {
        order = initial;
        std::reverse(order.begin(), order.end());
        retry(order);
    }
    if ((!best || quality.score() < .5f) && target.faces.size() <= 6) {
        std::stable_sort(order.begin(), order.end(), [&](int i, int j) { return depth(i) > depth(j); });
        retry(order);
        std::reverse(order.begin(), order.end());
        retry(order);
    }
    return best;
}

// Repartition from the same source planes. Changing their order can give a
// sliver enough depth without moving any of the authored cutting surfaces.
void improveCut(const MapDraft& draft, const SceneBrush& target, const SceneBrush& cutter,
                const MapBrush& tool, bool previous, CarveQuality& quality, QByteArray& best) {
    const double reference = quality.totalVolume;

    QList<int> active, deferred;
    QList<float> areas;
    for (int i = 0; i < cutter.faces.size(); ++i) {
        areas << contactArea(target, cutter.faces[i]);
        (areas.last() > .00001f ? active : deferred).append(i);
    }
    if (active.size() < 2 || active.size() > 36)
        return;
    const auto center = (target.low + target.high) * .5f;
    QList<QList<int>> tried;
    const auto retry = [&](const QList<int>& order) {
        if (!quality.risk() || tried.contains(order))
            return;
        tried.append(order);
        CarveQuality q;
        auto candidate = cutInOrder(draft, target, cutter, tool, order + deferred, q);
        if (candidate && candidate.value() && !candidate.value()->isEmpty() && !q.trimmed &&
            std::abs(q.totalVolume - reference) <= 1e-8 * std::max(1., reference) &&
            q.warnings <= quality.warnings && q.brittle <= quality.brittle && q.micro <= quality.micro &&
            (previous || q.smallFaces < quality.smallFaces) &&
            (q.micro < quality.micro || q.shortEdges <= quality.shortEdges) &&
            q.pieces <= quality.pieces && q.risk() < quality.risk()) {
            best = *candidate.value();
            quality = q;
        }
    };
    auto sweep = [&](auto rank) {
        auto order = active;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rank(a) < rank(b); });
        retry(order);
        std::reverse(order.begin(), order.end());
        retry(order);
    };
    sweep([&](int i) { return areas[i]; });
    sweep([&](int i) {
        const auto& face = cutter.faces[i];
        return dot(face.inward, center - face.vertices.first());
    });
    for (int axis = 0; axis < 3 && quality.risk(); ++axis)
        sweep([&](int i) { return cutter.faces[i].inward[axis]; });
}
// A small end cap is often just the result of clipping its neighbours first.
// Keep every original plane, including those that previously missed the remainder.
void improveSmallCuts(const MapDraft& draft, const SceneBrush& target, const SceneBrush& cutter,
                      const MapBrush& tool, bool includeShortEdges, CarveQuality& quality, QByteArray& best) {
    const bool edgeOnly = !quality.micro;
    if (quality.trimmed || quality.pieces < 2 || quality.pieces > 36 || !std::isfinite(quality.totalVolume))
        return;
    // Do not move seams just for an edge on an already thin wall, or
    // for volume alone on a busy cut with ample depth and edge length.
    if (edgeOnly && (!includeShortEdges || quality.smallFaces || quality.worst < 1))
        return;
    if (quality.pieces > 16 && quality.worst >= 1 && quality.shortest >= 1 && !quality.smallFaces)
        return;
    const double reference = quality.totalVolume;
    int attempts = 0;
    const int limit = std::min(300 / quality.pieces, 24);
    QList<QList<int>> seen;
    while (quality.risk() && attempts < limit) {
        const auto initial = quality;
        auto tryOrder = [&](QList<int> trial) {
            if (attempts >= limit || seen.contains(trial) || trial == initial.cuts)
                return false;
            seen << trial;
            for (int j = 0; j < cutter.faces.size(); ++j)
                if (!initial.cuts.contains(j))
                    trial << j;
            ++attempts;
            CarveQuality q;
            auto candidate = cutInOrder(draft, target, cutter, tool, trial, q);
            if (!candidate || !candidate.value() || candidate.value()->isEmpty() || q.trimmed ||
                !std::isfinite(q.totalVolume) || std::abs(q.totalVolume - reference) > 5e-13 * std::max(1., reference) ||
                (edgeOnly && q.risk()) || q.pieces > quality.pieces || q.warnings > quality.warnings ||
                q.brittle > quality.brittle || q.reported > quality.reported ||
                q.micro > quality.micro || q.smallFaces > quality.smallFaces || q.shortEdges > quality.shortEdges ||
                (q.micro == quality.micro && q.shortEdges >= quality.shortEdges) ||
                !sameCarveBoundary(best, *candidate.value()))
                return false;
            best = *candidate.value();
            quality = q;
            return true;
        };
        auto cuts = initial.smallCuts;
        if (includeShortEdges)
            cuts += initial.narrowCuts;
        for (int i : cuts) {
            if (attempts >= limit || !quality.risk())
                break;
            const int pos = int(initial.cuts.indexOf(i));
            QList<int> positions{pos - 1, pos - 2, 0, pos / 2, int(initial.cuts.size()) - 1};
            for (int k = pos - 3; k > 0; --k)
                positions.append(k);
            // Share the retry budget between problem planes on complex cuts.
            const bool localOnly = initial.pieces > 16 && initial.micro > 1;
            for (int index : positions) {
                if (index < 0 || index == pos || (localOnly && std::abs(pos - index) > 2))
                    continue;
                auto trial = initial.cuts;
                trial.move(pos, index);
                if (tryOrder(trial))
                    break;
                trial = initial.cuts;
                trial.swapItemsAt(pos, index);
                if (tryOrder(trial))
                    break;
            }
        }
        if (quality.risk() == initial.risk())
            break;
    }
}

QByteArray restamp(const Fragment& f, QByteArray bytes) {
    const auto stamp = verifiedStamp(f.doc.view(f.brush.span).toByteArray());
    if (stamp.isEmpty() || !bytes.endsWith(stamp + '}'))
        return {};
    bytes.remove(bytes.size() - stamp.size() - 1, stamp.size());
    bytes.insert(bytes.size() - 1, carveStamp(bytes));
    return bytes;
}

bool matchesVolume(const CarveQuality& before, const CarveQuality& after) {
    return std::isfinite(before.totalVolume) && std::isfinite(after.totalVolume) &&
           std::abs(before.totalVolume - after.totalVolume) <= 5e-13 * std::max(1., before.totalVolume);
}

enum class ClearanceCheck { None, Full, Local, Bevel };
constexpr float closePlane = .04f;

bool separated(const CarveQuality& before, const CarveQuality& after, ClearanceCheck check) {
    if (check == ClearanceCheck::Full || check == ClearanceCheck::Bevel) {
        const float minimum = check == ClearanceCheck::Bevel ? .15f : .1f;
        return !after.risk() && after.worst >= .5f && after.clearance >= minimum;
    }
    // Two intersecting recesses may already have very short edges. Allow
    // up to two extra short edges (each counted twice) if clearance improves.
    return after.micro <= before.micro && after.reported <= before.reported &&
           after.smallFaces <= before.smallFaces && after.shortEdges <= before.shortEdges + 4 &&
           after.shortest >= .1f && after.worst >= std::min(before.worst, .25f) &&
           after.clearance >= .06f && after.clearance > before.clearance;
}

// Transfer the positive half of b to a. A replacement cap is needed only
// when rotating the divider. Otherwise an existing side of a closes it.
bool moveDivider(Fragment& a, Fragment& b, int i, int j, QVector3D normal, QVector3D origin,
                 const QByteArray& front, const QByteArray& back, const CarveQuality& score,
                 const CarveRidge* ridge = nullptr, ClearanceCheck check = ClearanceCheck::None) {
    QList<QList<QByteArray>> lines(a.brush.faces.size());
    for (int k = 0; k < a.brush.faces.size(); ++k)
        if (k != i)
            lines[k].append(a.doc.view(a.brush.faces[k].span).toByteArray());
    if (!front.isEmpty())
        lines[i].append(front);
    bool inside = false, outside = false;
    for (int k = 0; k < b.mesh.faces.size(); ++k) {
        if (k == j)
            continue;
        bool keep = false;
        for (auto p : b.mesh.faces[k].vertices) {
            const auto dist = dot(normal, p - origin);
            keep |= dist > tolerance;
            outside |= dist < -tolerance;
        }
        if (!keep)
            continue;
        inside = true;
        const auto& face = b.brush.faces[k];
        const auto raw = b.doc.view(face.span).toByteArray();
        const auto it = std::find_if(a.brush.faces.cbegin(), a.brush.faces.cend(),
                                     [&](const auto& f) { return f.points == face.points; });
        if (it == a.brush.faces.cend())
            lines[i].append(raw);
        else if (a.doc.view(it->span) != raw)
            return false;
    }
    if (!inside || !outside)
        return false;
    auto grown = restamp(a, rewrite(a.doc, a.brush, lines));
    auto rest = restamp(b, halfBrush(b.doc, b.brush, b.mesh, -normal, origin, back, j));
    Fragment x = a, y = b;
    if (!x.load(grown) || !y.load(rest))
        return false;
    CarveQuality next;
    next.measure(x.mesh, x.brush, false);
    next.measure(y.mesh, y.brush, false);
    if (!matchesVolume(score, next))
        return false;
    if (check != ClearanceCheck::None) {
        if (!separated(score, next, check))
            return false;
    } else {
        if (next.micro || next.reported || next.smallFaces || next.shortest < .4f)
            return false;
        if (ridge && (next.shortEdges > score.shortEdges || (!score.micro && (next.risk() || next.worst < .5f))))
            return false;
        if (front.isEmpty() && (next.shortest <= score.shortest || next.shortEdges > score.shortEdges ||
                                next.worst < std::max(.5f, score.worst)))
            return false;
    }
    if (ridge || front.isEmpty()) {
        const auto before = a.doc.view(a.brush.span).toByteArray() + '\n' + b.doc.view(b.brush.span).toByteArray();
        if (!sameCarveBoundary(before, grown + '\n' + rest, ridge))
            return false;
    } else if (!sameSplitUnion(a.brush, b.brush, x.brush, y.brush)) {
        return false;
    }
    a = std::move(x);
    b = std::move(y);
    return true;
}

enum class CapPass { Standard, FirstCut, Cone, Rock, Clearance };

// Extend a side into the neighbour without introducing a new plane.
bool exchangeDivider(Fragment& a, Fragment& b, int i, int j, const CarveQuality& score, CapPass pass,
                     ClearanceCheck check = ClearanceCheck::None) {
    if (check == ClearanceCheck::None && score.shortest >= .5f)
        return false;
    if (pass == CapPass::Standard && (a.brush.faces.size() != 5 || score.smallestArea < .125f || score.worst < .25f))
        return false;
    for (int k = 0; k < a.brush.faces.size(); ++k) {
        if (k == i)
            continue;
        const auto& q = a.mesh.faces[k];
        auto cap = parallelFace(a.doc, a.brush.faces[k], {}, true);
        if (moveDivider(a, b, i, j, q.inward, q.vertices.front(), {}, cap, score, nullptr, check))
            return true;
    }
    return false;
}

// Two adjacent sides of an extruded opening share an axis and a point.
// Swing only the internal divider about that line, retaining both outer sides.
bool swingDivider(Fragment& a, Fragment& b, int i, int j, const CarveQuality& score) {
    const auto& p = a.mesh.faces[i];
    for (int k = 0; k < a.mesh.faces.size(); ++k) {
        const auto& q = a.mesh.faces[k];
        if (k == i)
            continue;
        int axis = -1;
        for (int d = 0; d < 3; ++d)
            if (p.inward[d] == 0 && q.inward[d] == 0)
                axis = d;
        if (axis < 0)
            continue;
        const auto& pp = a.brush.faces[i].points;
        const auto& qp = a.brush.faces[k].points;
        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
        auto origin = std::find_if(pp.begin(), pp.end(), [&](const auto& o) {
            return std::any_of(qp.begin(), qp.end(), [&](const auto& t) { return o[u] == t[u] && o[v] == t[v]; });
        });
        if (origin == pp.end())
            continue;
        // Sample a few directions between the original normals. Only the
        // third point of the new, internal face is chosen on an integer grid.
        for (float t : {1.f, .5f, .25f, 2.f, .125f}) {
            auto n = (p.inward + q.inward * t).normalized();
            if (n.isNull())
                continue;
            auto divider = a.brush.faces[i];
            auto& points = divider.points;
            points.fill(*origin);
            points[1][axis] += 1;
            points[2][u] += std::round(n[v] * 128);
            points[2][v] -= std::round(n[u] * 128);
            n[u] = float(points[0][v] - points[2][v]);
            n[v] = float(points[2][u] - points[0][u]);
            n.normalize();
            const QVector3D o((*origin)[0], (*origin)[1], (*origin)[2]);
            if (std::none_of(b.mesh.faces.cbegin(), b.mesh.faces.cend(), [&](const auto& f) {
                    return std::any_of(f.vertices.cbegin(), f.vertices.cend(), [&](auto x) {
                        return dot(n, x - o) > .25f;
                    });
                }))
                continue;
            auto cap = parallelFace(a.doc, divider, {}, false, &a.brush.faces[i], n);
            auto back = parallelFace(b.doc, divider, {}, true, &b.brush.faces[j], -n);
            if (moveDivider(a, b, i, j, n, o, cap, back, score))
                return true;
        }
    }
    return false;
}

// The two source points shared by the divider and a cutter facet
// determine the entire hinge, even on a fractional, oblique slope.
bool tiltDivider(Fragment& a, Fragment& b, int i, int j, const CarveQuality& score,
                 ClearanceCheck check = ClearanceCheck::None) {
    const auto& p = a.brush.faces[i];
    for (int k = 0; k < a.brush.faces.size(); ++k) {
        if (k == i)
            continue;
        const auto& q = a.brush.faces[k].points;
        CarveRidge ridge{};
        int count = 0;
        for (const auto& point : p.points)
            if (std::find(q.begin(), q.end(), point) != q.end() && count < 2)
                ridge[count++] = point;
        if (count != 2)
            continue;
        auto vec = [](const auto& v) { return QVector3D(v[0], v[1], v[2]); };
        const auto origin = vec(ridge[0]);
        const auto axis = (vec(ridge[1]) - origin).normalized();
        if (axis.isNull())
            continue;
        // On a thin remnant try a smaller turn before the bisector.
        std::array weights{1.f, .5f, .75f, .25f, 2.f, .125f, .625f, .6875f, .8125f, .5625f,
                           .875f, .9375f, .96875f};
        if (check == ClearanceCheck::Local)
            std::swap(weights[0], weights[2]);
        // For a new seam inside one original brush, refine toward the bisector.
        const int attempts = check == ClearanceCheck::Full ? int(weights.size()) : 10;
        for (int attempt = 0; attempt < attempts; ++attempt) {
            const auto weight = weights[attempt];
            auto n = (a.mesh.faces[i].inward + weight * a.mesh.faces[k].inward).normalized();
            const auto across = cross(n, axis).normalized();
            n = cross(axis, across).normalized();
            if (n.isNull())
                continue;
            auto divider = p;
            divider.points[0] = ridge[0];
            divider.points[1] = ridge[1];
            for (int d = 0; d < 3; ++d)
                divider.points[2][d] = ridge[0][d] + 128. * across[d];
            const auto cap = parallelFace(a.doc, divider, {}, false, &p, n);
            const auto back = parallelFace(b.doc, divider, {}, true, &b.brush.faces[j], -n);
            if (moveDivider(a, b, i, j, n, origin, cap, back, score, &ridge, check))
                return true;
        }
    }
    return false;
}

// With a tetrahedral tip, all three remaining faces may be exact
// continuations of the neighbour's texture-mapped sides.
// On rock cuts the combined brush can also need sides from both pieces.
bool removeDivider(const Fragment& small, Fragment& neighbour, int i, int j, const CarveQuality& before, CapPass pass) {
    QList<QList<QByteArray>> lines(neighbour.brush.faces.size());
    for (int k = 0; k < neighbour.brush.faces.size(); ++k)
        if (k != j)
            lines[k].append(neighbour.doc.view(neighbour.brush.faces[k].span).toByteArray());
    for (int k = 0; k < small.brush.faces.size(); ++k) {
        if (k == i)
            continue;
        const auto& face = small.brush.faces[k];
        const auto raw = small.doc.view(face.span);
        const auto& sides = neighbour.brush.faces;
        const auto it = std::find_if(sides.cbegin(), sides.cend(), [&](const auto& side) {
            return side.points == face.points;
        });
        if (it == sides.cend()) {
            if (pass != CapPass::Rock)
                return false;
            lines[j].append(raw.toByteArray());
        } else if (neighbour.doc.view(it->span) != raw) {
            return false;
        }
    }
    auto data = restamp(neighbour, rewrite(neighbour.doc, neighbour.brush, lines));
    const auto left = small.doc.view(small.brush.span).toByteArray();
    const auto right = neighbour.doc.view(neighbour.brush.span).toByteArray();
    Fragment combined = neighbour;
    if (!combined.load(data))
        return false;
    CarveQuality after;
    after.shortest = 2; // The standard tetrahedral pass requires extra clearance.
    after.measure(combined.mesh, combined.brush, false);
    if (after.reported || after.risk() ||
        (pass != CapPass::Rock && (after.shortest < 2 || after.smallestArea < 1)) ||
        !matchesVolume(before, after) ||
        !sameCarveBoundary(left + '\n' + right, data))
        return false;
    neighbour = std::move(combined);
    return true;
}

constexpr float veryShortEdge = .125f;

bool tryRidge(Fragment& a, Fragment& b, int i, int j, const CarveQuality& score, CapPass pass) {
    // Heuristics for choosing candidates, independent of warning thresholds.
    // A repeated cut with no short edges needs more face area for a safe split.
    if (score.micro) {
        const bool bevel = score.shortEdges ? score.smallFaces > 0 : score.smallestArea < .5f;
        if (pass == CapPass::Cone && !score.thin && (bevel || score.shortest >= .75f))
            return false;
    } else if (score.shortest >= veryShortEdge || (score.smallFaces && score.smallestArea >= .01f)) {
        return false;
    }
    return tiltDivider(a, b, i, j, score) || tiltDivider(b, a, j, i, score);
}

// Try the simplest change first. Each operation checks the rebuilt solids,
// total volume and oriented outer boundary before modifying either fragment.
bool improveRockPair(Fragment& a, Fragment& b, int i, int j, const CarveQuality& score, bool sameSource,
                     bool& removed) {
    for (int axis = 0; axis < 3; ++axis)
        if (a.mesh.high[axis] + tolerance < b.mesh.low[axis] || b.mesh.high[axis] + tolerance < a.mesh.low[axis])
            return false;

    // The following bounds limit retries on complex bevels. They never
    // permit rounding an outer plane or deleting an undersized solid.
    const auto smaller = std::min(a.brush.faces.size(), b.brush.faces.size());
    const auto larger = std::max(a.brush.faces.size(), b.brush.faces.size());
    const bool cap = smaller == 4 || (score.shortest < veryShortEdge && score.smallFaces);
    const bool merge = score.micro ? cap && (!score.shortEdges || score.thin)
                                   : score.shortest < .1f || score.smallFaces || score.thin;
    if (merge && removeDivider(a, b, i, j, score, CapPass::Rock)) {
        removed = true;
        return true;
    }
    const bool shortSeam = score.smallFaces ? smaller <= 6 && score.shortest < .1f
                                            : score.shortest < veryShortEdge;
    if (shortSeam && !score.micro && !score.thin && !score.tinyFace &&
        (tiltDivider(a, b, i, j, score) || tiltDivider(b, a, j, i, score)))
        return true;

    const bool thinTip = score.micro && smaller == 4 && score.thin && score.smallestArea >= .125f;
    const bool bevel = !score.micro && !score.thin && score.smallestArea < .1f && smaller <= 5 && larger <= 6 &&
                       (score.tinyFace || score.shortest >= .25f);
    // On broad faces only move a seam created inside this source brush.
    // Leave low-sided caps intact for any subsequent clipping operations.
    const bool broad = sameSource && smaller >= 6 && !score.micro && score.worst >= 1 && score.smallestArea >= 1 &&
                       score.shortest >= veryShortEdge && score.shortest < .25f;
    if (!thinTip && !bevel && !broad)
        return false;
    return exchangeDivider(a, b, i, j, score, CapPass::Rock) || exchangeDivider(b, a, j, i, score, CapPass::Rock);
}

// Empirical retry bounds for repeated rock cuts. A small bevel needs
// additional clearance even when its edges exceed the modelling tolerance.
bool needsClearance(const CarveQuality& q) {
    if (q.clearance < closePlane)
        return q.micro || (!q.thin && (!q.tinyFace || q.shortest >= veryShortEdge));
    if (!q.micro)
        return q.clearance < .1f && q.shortEdges;
    return q.clearance < 2 * closePlane && q.micro && !q.tinyFace && q.smallestArea < .1f &&
           q.shortest < veryShortEdge;
}

bool separatePlanes(Fragment& a, Fragment& b, int i, int j, const CarveQuality& score, bool sameSource,
                    const CarveQuality& one) {
    const float clearance = one.clearance;
    // With more clearance only revisit a thin bevel from this same cut.
    // Require both rebuilt pieces to clear all the short-edge checks.
    const bool bevel = clearance >= closePlane && !one.micro;
    if (bevel && (!sameSource || score.micro || !score.thin || score.smallestArea < .1f ||
                  score.clearance < clearance))
        return false;
    const bool full = sameSource && clearance < closePlane;
    const auto check = bevel ? ClearanceCheck::Bevel : (full ? ClearanceCheck::Full : ClearanceCheck::Local);
    if (score.micro > 1 || (score.tinyFace && (!full || score.shortest < veryShortEdge)))
        return false;
    if (!score.micro && !score.tinyFace && score.smallestArea < .1f &&
        (score.shortest < .1f || score.shortEdges > 2))
        return false;
    // Don't trade a compact tetrahedron or an existing short seam for
    // a different cut across two independently clipped solids.
    if ((check == ClearanceCheck::Local && score.shortEdges && !score.smallFaces) ||
        (b.brush.faces.size() == 4 && clearance < 2 * tolerance))
        return false;
    if (!score.micro && (exchangeDivider(a, b, i, j, score, CapPass::Clearance, check) ||
                         exchangeDivider(b, a, j, i, score, CapPass::Clearance, check)))
        return true;
    if (!score.micro && !score.thin && score.shortEdges)
        return false;
    return tiltDivider(a, b, i, j, score, check) || tiltDivider(b, a, j, i, score, check);
}

// Clip broad spans before thin bevels. Only permute complete MAP lines
// on verified rock fragments, leaving the plane and material together.
bool orderRockFaces(Fragment& part) {
    const auto& sides = part.mesh.faces;
    if (sides.size() < 5 || sides.size() > 8)
        return false;
    QList<int> order;
    QList<float> widths;
    int closest = -1;
    float clearance = 1;
    for (int i = 0; i < sides.size(); ++i) {
        const auto& side = sides[i];
        float width = 0;
        for (int j = 0; j < sides.size(); ++j) {
            if (i == j)
                continue;
            const auto& other = sides[j];
            for (auto v : other.vertices) {
                const auto d = dot(side.inward, v - side.vertices.first());
                width = std::max(width, d);
                if (d > .001f && d < clearance) {
                    clearance = d;
                    closest = i;
                }
            }
        }
        order.append(i);
        widths.append(width);
    }
    if (clearance < closePlane || clearance >= .1f || (closest != sides.size() - 1 && closest != 0))
        return false;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return widths[a] > widths[b]; });
    // Look for two consecutive narrow sides and a separate end plane
    // passing close to a vertex. Do not reorder an already thin solid.
    const int first = order.last(), second = order.at(order.size() - 2);
    if (first == closest || second == closest || std::abs(first - second) != 1 ||
        widths[first] < .5f || widths[second] > 1.25f * widths[first])
        return false;
    QList<QList<QByteArray>> lines;
    for (int i : order)
        lines.append(QList<QByteArray>{part.doc.view(part.brush.faces[i].span).toByteArray()});
    const auto data = restamp(part, rewrite(part.doc, part.brush, lines));
    Fragment sorted = part;
    if (data == part.doc.view(part.brush.span) || !sorted.load(data))
        return false;
    part = std::move(sorted);
    return true;
}

int repartitionCaps(MapReplacements& changes, const QList<qsizetype>& offsets, CapPass pass = CapPass::Standard) {
    if (offsets.isEmpty() || offsets.size() > 128)
        return 0;
    struct Part {
        Fragment f;
        qsizetype slot;
        bool block;
        bool changed = false;
        bool removed = false;
    };
    QList<Part> parts;
    for (auto offset : offsets) {
        auto parsed = MapDocument::parse("{\n" + changes[offset].second + "\n}");
        if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1)
            return 0;
        const auto& doc = parsed.value();
        for (const auto& brush : doc.entities().first().brushes) {
            const auto raw = doc.view(brush.span).toByteArray();
            const bool block = raw.startsWith("{\n// GAMS-PRIMITIVE block\n");
            const bool wedge = pass == CapPass::FirstCut && raw.startsWith("{\n// GAMS-PRIMITIVE wedge\n");
            if (parts.size() >= 256 || verifiedStamp(raw).isEmpty() || raw.contains("/*") ||
                raw.count("//") != 1 + int(block || wedge))
                return 0;
            Part p{{doc, brush, {}}, offset, block};
            if (!SceneBrush::mesh(doc, brush, p.f.mesh))
                return 0;
            parts.append(std::move(p));
        }
    }
    int saved = 0;
    bool changed = false;
    for (auto& small : parts) {
        auto& a = small.f;
        // The boundary checks reject larger pairs. Skip those before
        // looking for opposing planes in every other fragment.
        if (small.changed || a.brush.faces.size() > 12)
            continue;
        CarveQuality one;
        one.measure(a.mesh, a.brush, false);
        if (pass == CapPass::Clearance) {
            if (!needsClearance(one))
                continue;
        } else if (pass == CapPass::Rock) {
            if (!one.risk())
                continue;
        } else if (!one.micro && (pass == CapPass::Standard || one.shortest >= veryShortEdge)) {
            continue;
        }
        for (auto& other : parts) {
            if (&other == &small || small.changed || other.changed || small.block != other.block)
                continue;
            auto& b = other.f;
            if (b.brush.faces.size() > 32)
                continue;
            for (int i = 0; i < a.brush.faces.size() && !small.changed; ++i) {
                auto points = a.brush.faces[i].points;
                std::swap(points[1], points[2]);
                for (int j = 0; j < b.brush.faces.size(); ++j) {
                    if (b.brush.faces[j].points != points)
                        continue;
                    auto score = one;
                    score.measure(b.mesh, b.brush, false);
                    if (!std::isfinite(score.totalVolume) || (pass == CapPass::Standard && !score.reported))
                        continue;
                    if (pass == CapPass::Clearance) {
                        if (!separatePlanes(a, b, i, j, score, small.slot == other.slot, one))
                            break;
                        // A safer partition can still contain an undersized solid.
                        CarveQuality remaining;
                        remaining.measure(a.mesh, a.brush, false);
                        remaining.measure(b.mesh, b.brush, false);
                        saved -= remaining.reported;
                    } else if (pass == CapPass::Rock) {
                        if (!improveRockPair(a, b, i, j, score, small.slot == other.slot, small.removed))
                            break;
                    } else if (pass != CapPass::Standard) {
                        if (!tryRidge(a, b, i, j, score, pass))
                            break;
                    } else if (a.brush.faces.size() == 4 && b.brush.faces.size() >= 6 && score.smallestArea >= .5f &&
                        removeDivider(a, b, i, j, score, pass)) {
                        small.removed = true;
                    } else if (!exchangeDivider(a, b, i, j, score, pass) &&
                               !(score.shortest >= 1 && swingDivider(a, b, i, j, score))) {
                        break;
                    }
                    saved += score.reported;
                    changed = small.changed = other.changed = true;
                    break;
                }
            }
        }
    }
    if (pass == CapPass::Clearance) {
        for (auto& part : parts)
            if (!part.changed && orderRockFaces(part.f))
                changed = true;
    }
    if (changed) {
        for (auto offset : offsets) {
            QList<QByteArray> out;
            for (const auto& p : std::as_const(parts))
                if (p.slot == offset && !p.removed)
                    out.append(p.f.doc.view(p.f.brush.span).toByteArray());
            changes[offset].second = out.join('\n');
        }
    }
    return saved;
}

// Revisit the two planes at a short edge, including the one that clipped
// the sliver off its neighbour. Swapping those need not move the sliver itself.
void improveJoints(const MapDraft& d, const SceneBrush& target, const SceneBrush& cutter, const MapBrush& tool,
                   bool previous, CarveQuality& quality, QByteArray& bytes, bool rock = false) {
    const auto initial = quality;
    // Small splits can check all pairs of cuts. For larger splits keep
    // exchanges at a short edge local so they do not cross distant seams.
    const bool compact = initial.pieces <= 4;
    const bool close = rock && previous && initial.clearance < closePlane &&
                       initial.shortest >= (compact ? veryShortEdge : .25f) &&
                       !initial.smallFaces && target.entity == 0 && target.group.isNull();
    if (previous && ((!close && initial.smallestArea >= .1f) || !initial.shortEdges || initial.worst < 1))
        return;
    if (initial.pieces < 2 || initial.pieces >= 20 || initial.trimmed || initial.thin || initial.micro ||
        initial.shortest <= tolerance || !std::isfinite(initial.totalVolume))
        return;
    auto order = initial.cuts;
    for (int i = 0; i < cutter.faces.size(); ++i)
        if (!order.contains(i))
            order << i;
    int tries = 0;
    auto test = [&](const QList<int>& indices) {
        ++tries;
        CarveQuality q;
        auto r = cutInOrder(d, target, cutter, tool, indices, q);
        if (!r || !r.value() || r.value()->isEmpty() || q.trimmed || !matchesVolume(initial, q) ||
            (previous && (q.risk() || q.worst < 1)) || (close && q.clearance < .1f) ||
            q.pieces > initial.pieces || q.reported > initial.reported || q.brittle > initial.brittle ||
            q.warnings > initial.warnings || q.micro > initial.micro || q.smallFaces > initial.smallFaces ||
            q.shortEdges > initial.shortEdges || q.shortest <= initial.shortest || q.worst < .5f ||
            (initial.smallFaces && q.worst < 1 && q.worst <= initial.worst + .0001f) ||
            (q.risk() && q.shortest < .3f) || q.risk() >= quality.risk() || !sameCarveBoundary(bytes, *r.value()))
            return;
        quality = q;
        bytes = *r.value();
    };
    for (int offset = 1; offset < initial.pieces && quality.risk() && (!close || compact || offset == 1); ++offset)
        for (int i = initial.pieces - 1; i >= offset && quality.risk(); --i) {
            if (tries >= 24)
                return;
            auto trial = order;
            trial.swapItemsAt(i, i - offset);
            test(trial);
        }
}
struct Triangle {
    int a, b, c;
    QVector3D inward;
};
struct Hull {
    QList<QVector3D> points;
    QList<Triangle> triangles;
    QVector3D inside;

    void addTriangle(int a, int b, int c) {
        auto n = cross(points[b] - points[a], points[c] - points[a]).normalized();
        if (n.isNull())
            return;
        if (dot(n, inside - points[a]) < 0) {
            std::swap(b, c);
            n = -n;
        }
        triangles << Triangle{a, b, c, n};
    }
    bool build() {
        if (points.size() < 4)
            return false;
        auto farthest = [&](auto distance) {
            int best = 0;
            for (int i = 1; i < points.size(); ++i)
                if (distance(i) > distance(best))
                    best = i;
            return best;
        };
        const int a = 0, b = farthest([&](int i) { return (points[i] - points[a]).lengthSquared(); });
        auto axis = (points[b] - points[a]).normalized();
        const int c = farthest([&](int i) { return cross(axis, points[i] - points[a]).lengthSquared(); });
        auto n = cross(axis, points[c] - points[a]).normalized();
        const int d = farthest([&](int i) { return std::abs(dot(n, points[i] - points[a])); });
        if (std::abs(dot(n, points[d] - points[a])) <= tolerance)
            return false;
        inside = (points[a] + points[b] + points[c] + points[d]) * 0.25f;
        addTriangle(a, b, c);
        addTriangle(a, c, d);
        addTriangle(a, d, b);
        addTriangle(b, d, c);
        for (int i = 0; i < points.size(); ++i) {
            if (i == a || i == b || i == c || i == d)
                continue;
            QMap<QPair<int, int>, int> edges;
            // A new exterior point removes visible triangles; the exposed rim forms its fan.
            for (int j = int(triangles.size()) - 1; j >= 0; --j) {
                const auto t = triangles[j];
                if (dot(t.inward, points[i] - points[t.a]) >= -tolerance)
                    continue;
                triangles.removeAt(j);
                for (auto pair : {qMakePair(t.a, t.b), qMakePair(t.b, t.c), qMakePair(t.c, t.a)}) {
                    if (pair.first > pair.second)
                        std::swap(pair.first, pair.second);
                    ++edges[pair];
                }
            }
            for (auto it = edges.cbegin(); it != edges.cend(); ++it)
                if (it.value() == 1)
                    addTriangle(it.key().first, it.key().second, i);
        }
        return !triangles.isEmpty();
    }
    QList<Plane> planes() const {
        QList<Plane> result;
        for (auto t : triangles) {
            Plane plane{points[t.a], points[t.b], points[t.c]};
            auto same = [&](const Plane& prior) {
                auto n = prior.normal();
                return dot(n, t.inward) > 0.99999f && std::abs(dot(n, plane.a - prior.a)) <= tolerance &&
                       std::abs(dot(n, plane.b - prior.a)) <= tolerance &&
                       std::abs(dot(n, plane.c - prior.a)) <= tolerance;
            };
            if (!std::any_of(result.begin(), result.end(), same))
                result << plane;
        }
        return result;
    }
};

QList<QList<Plane>> splitFoldedTerrain(const QList<Plane>& planes) {
    if (planes.size() != 7) return {planes};
    constexpr float planeTolerance = .001f;
    QList<Plane> roof, base, walls;
    for (const auto& plane : planes) {
        const auto z = plane.normal().z();
        if (z < -planeTolerance) roof.append(plane);
        else if (std::abs(z) <= .00001f) walls.append(plane);
        else if (z > .99999f) base.append(plane);
    }
    if (roof.size() != 2 || base.size() != 1 || walls.size() != 4) return {planes};

    // Carry the original face planes into the two prisms. The vertical cut follows the fold.
    // This keeps the envelope and the station seam independent of the compiler's hull expansion.
    QList<QVector3D> fold;
    QVector3D outer;
    const auto first = roof[0], second = roof[1];
    const auto otherNormal = second.normal();
    for (const auto p : {first.a,first.b,first.c}) {
        if (std::abs(dot(otherNormal,p-second.a)) <= planeTolerance) fold.append(p);
        else outer = p;
    }
    if (fold.size() != 2) return {planes};
    Plane cut{fold[0],fold[1],fold[0]+QVector3D(0,0,64)};
    if (dot(cut.normal(),outer-cut.a) < 0) std::swap(cut.b,cut.c);
    if (dot(cut.normal(),outer-cut.a) <= planeTolerance) return {planes};

    QList<QList<Plane>> pieces;
    for (const auto& top : roof) {
        const auto normal = cut.normal();
        auto side = [&](QVector3D p) { return dot(normal,p-cut.a); };
        const auto topSides = {side(top.a),side(top.b),side(top.c)};
        if (*std::min_element(topSides.begin(),topSides.end()) < -planeTolerance ||
            *std::max_element(topSides.begin(),topSides.end()) <= planeTolerance) return {planes};
        QList<Plane> piece;
        for (const auto& plane : planes) {
            if (plane.normal().z() > .99999f || (plane.a == top.a && plane.b == top.b && plane.c == top.c) ||
                (std::abs(plane.normal().z()) <= .00001f &&
                 std::max({side(plane.a),side(plane.b),side(plane.c)}) > planeTolerance))
                piece.append(plane);
        }
        if (piece.size() != 4) return {planes};
        piece.append(cut);
        pieces.append(std::move(piece));
        std::swap(cut.b,cut.c);
    }
    return pieces;
}
} // namespace
Result<QByteArray> curveSector(const SceneBrush& source, const MapDocument& doc, const MapBrush& brush,
                               const QList<QVector3D>& vertices, QVector3D sourceCenter, QVector3D sectionCenter,
                               float cosine, float sine, StrokeSectorMaterials* strokeMaterials) {
    Hull hull;
    hull.points = vertices;
    if (!hull.build()) return invalid(uiText("弯道截面重叠，请调整半径或固体位置。"));
    const auto planes = hull.planes();
    if (planes.size() < 4 || planes.size() > 128) return invalid(uiText("弯道无法形成闭合笔刷。"));
    auto unrotate = [&](QVector3D v) {
        return QVector3D(cosine*v.x() + sine*v.y(), -sine*v.x() + cosine*v.y(), v.z());
    };
    const bool terrain = strokeMaterials && strokeMaterials->terrain;
    const auto pieces = terrain ? splitFoldedTerrain(planes) : QList<QList<Plane>>{planes};
    QByteArray bytes;
    for (const auto& piece : pieces) {
        if (strokeMaterials) strokeMaterials->solidHintFaces.emplaceBack();
        bytes += terrain ? "{\n// GAMS-EXTENDED-TERRAIN\n" : "{\n";
        for (qsizetype side = 0; side < piece.size(); ++side) {
            const auto& plane = piece[side];
            const auto n = unrotate(plane.normal());
            auto donor = std::max_element(source.faces.cbegin(), source.faces.cend(), [&](const auto& a, const auto& b) {
                return dot(a.inward, n) < dot(b.inward, n);
            });
            const bool replacesSolidHint = strokeMaterials && donor->texture.compare("SOLIDHINT", Qt::CaseInsensitive) == 0;
            if (replacesSolidHint) {
                strokeMaterials->solidHintFaces.last().append(side);
                donor = source.faces.cend();
                for (auto f = source.faces.cbegin(); f != source.faces.cend(); ++f) {
                    if (isVisibleSolidTexture(f->texture) &&
                        (donor == source.faces.cend() || dot(f->inward, n) > dot(donor->inward, n)))
                        donor = f;
                }
                if (donor == source.faces.cend()) {
                    if (strokeMaterials->fallbackTexture.isEmpty())
                        return invalid(uiText("请先为续建的外露面选择普通纹理。"));
                    bytes += point(plane.a) + " " + point(plane.b) + " " + point(plane.c) + " " +
                             strokeMaterials->fallbackTexture.toLatin1();
                    if (brush.faces.first().projection == MapProjection::Valve220) {
                        for (const auto& axis : classicTextureBasis(plane.normal()))
                            bytes += " [ " + QByteArray::number(axis.x()) + " " + QByteArray::number(axis.y()) + " " +
                                     QByteArray::number(axis.z()) + " 0 ]";
                    } else {
                        bytes += " 0 0";
                    }
                    bytes += " 0 1 1\n";
                    continue;
                }
            }
            const auto& face = brush.faces[donor - source.faces.cbegin()];
            std::array<QVector3D,3> anchors{plane.a, plane.b, plane.c};
            for (auto& v : anchors) v = sourceCenter + unrotate(v - sectionCenter);
            // A replacement donor can be almost perpendicular. After normalization its axis looks valid,
            // even though the resulting scale is too large for the compiler to use.
            const auto locked = lockedFace(doc, face, *donor, plane, anchors, replacesSolidHint ? .02f : 0.f);
            bytes += (locked ? locked.value() : projectedFaceLine(doc, face, plane)) + '\n';
        }
        bytes += "}\n";
    }
    return bytes;
}
QList<QVector3D> brushCorners(const SceneBrush& brush) {
    QList<QVector3D> corners;
    for (const auto& face : brush.faces)
        for (auto p : face.vertices)
            if (!contains(corners, p))
                corners << p;
    return corners;
}
bool isGeneratedTerrainBrush(QByteArrayView bytes) {
    return bytes.contains("// GAMS-PRIMITIVE mountain") || bytes.contains("// GAMS-PRIMITIVE freehand-mountain") ||
           bytes.contains("// GAMS-PRIMITIVE cliff") || bytes.contains("// GAMS-PRIMITIVE freehand-cliff") ||
           bytes.contains("// GAMS-EXTENDED-TERRAIN");
}

Result<MapDocument> terrainLayersForCompile(const MapDocument& doc) {
    constexpr float baseThickness = 4;
    MapReplacements edits;
    QByteArray detail;
    for (const auto& world : doc.entities()) {
        if (world.region != MapRegion::Known ||
            std::none_of(world.pairs.cbegin(),world.pairs.cend(),[&](const auto& pair) {
                return doc.view(pair.key).compare("classname",Qt::CaseInsensitive) == 0 &&
                       doc.view(pair.value).compare("worldspawn",Qt::CaseInsensitive) == 0;
            })) continue;
        for (const auto& source : world.brushes) {
            if (!isGeneratedTerrainBrush(doc.view(source.span))) continue;
            SceneBrush mesh{};
            if (!SceneBrush::mesh(doc,source,mesh) || !isOpaqueJointBrush(mesh)) continue;
            const QVector3D up(0,0,1);
            const auto bottom = std::find_if(mesh.faces.cbegin(),mesh.faces.cend(),[&](const auto& face) {
                return (face.inward-up).lengthSquared() < 1e-10f;
            });
            const auto material = std::find_if(mesh.faces.cbegin(),mesh.faces.cend(),[](const auto& face) {
                return isVisibleSolidTexture(face.texture);
            });
            if (bottom == mesh.faces.cend() || material == mesh.faces.cend()) continue;
            const float z = bottom->distance + baseThickness;
            if (mesh.high.z() <= z + tolerance) continue;

            const QVector3D origin(mesh.low.x(),mesh.low.y(),z);
            const Plane cut{origin,origin+QVector3D(64,0,0),origin+QVector3D(0,64,0)};
            const auto& donor = source.faces[material-mesh.faces.cbegin()];
            const int last = int(source.faces.size())-1;
            auto lower = halfBrush(doc,source,mesh,-up,origin,projectedFaceLine(doc,donor,{cut.a,cut.c,cut.b}),last);
            auto upper = halfBrush(doc,source,mesh,up,origin,projectedFaceLine(doc,donor,cut),last);
            Fragment part{doc,source,mesh};
            if (!part.load(lower) || !part.load(upper)) continue;
            edits.insert(source.span.begin,{source.span,std::move(lower)});
            detail += upper + '\n';
        }
    }
    if (detail.isEmpty()) return doc;
    const auto rewritten = rewriteMapSpans(doc.originalBytes(),0,edits);
    if (!rewritten) return rewritten.error();
    return MapDocument::parse(rewritten.value() +
        "\n{\n\"classname\" \"func_detail\"\n\"zhlt_detaillevel\" \"1\"\n\"zhlt_clipnodedetaillevel\" \"1\"\n" + detail + "}\n");
}
namespace {
PrimitivePoint coordinates(QVector3D p) { return {p.x(), p.y(), p.z()}; }
QVector3D vectorOf(const PrimitivePoint& p) { return QVector3D(p[0], p[1], p[2]); }

bool matchesPrimitive(const MapBrush& brush, const PrimitiveSolid& model, const QMatrix4x4& transform = {}) {
    if (model.size() != brush.faces.size())
        return false;
    const bool mirror = transform.determinant() < 0;
    for (int i = 0; i < model.size(); ++i)
        for (int j = 0; j < 3; ++j) {
            const auto expected = transform.map(vectorOf(model[i][mirror && j ? 3 - j : j]));
            if (!near(expected, vectorOf(brush.faces[i].points[j])))
                return false;
        }
    return true;
}

// Plane triples written by the editor keep their order through moves, scales and rotations.
// Four well-separated matching vertices recover the local drawing frame of a transformed primitive.
std::optional<QMatrix4x4> primitiveFrame(const MapBrush& brush, const PrimitiveSolid& model, bool mirrored) {
    QList<QVector3D> local, world;
    for (int i = 0; i < model.size(); ++i)
        for (int j = 0; j < 3; ++j) {
            local.append(vectorOf(model[i][j]));
            world.append(vectorOf(brush.faces[i].points[mirrored && j ? 3 - j : j]));
        }
    auto largest = [&](auto score) {
        return int(
            std::max_element(local.begin(), local.end(), [&](auto a, auto b) { return score(a) < score(b); }) -
            local.begin());
    };
    const auto origin = local.first();
    const int x = largest([&](auto p) { return (p - origin).lengthSquared(); });
    const auto edge = local[x] - origin;
    const int y = largest([&](auto p) { return cross(edge, p - origin).lengthSquared(); });
    const auto normal = cross(edge, local[y] - origin);
    const int z = largest([&](auto p) { return std::abs(dot(normal, p - origin)); });
    auto frame = [&](const QList<QVector3D>& pts) {
        QMatrix4x4 m;
        for (int i = 0; int index : {x, y, z})
            m.setColumn(i++, QVector4D(pts[index] - pts[0], 0));
        m.setColumn(3, QVector4D(pts[0], 1));
        return m;
    };
    const auto transform = frame(world) * frame(local).inverted();
    if (matchesPrimitive(brush, model, transform))
        return transform;
    return {};
}

// The first sphere tool wrote a 32-triangle subdivided octahedron.
bool legacySphere(const MapBrush& brush, QVector3D low, QVector3D high) {
    if (brush.faces.size() != 32)
        return false;
    QList<QVector3D> vertices;
    const auto span = high - low;
    for (const auto& face : brush.faces)
        for (const auto& raw : face.points) {
            const auto p = 2 * (vectorOf(raw) - low) / span - QVector3D(1, 1, 1);
            if (std::abs(p.lengthSquared() - 1) > .0001f)
                return false;
            for (int axis = 0; axis < 3; ++axis) {
                const float v = std::abs(p[axis]);
                if (std::min({v, std::abs(v - 1), std::abs(v - std::sqrt(.5f))}) > .0001f)
                    return false;
            }
            if (!contains(vertices, p))
                vertices.append(p);
        }
    return vertices.size() == 18;
}
QByteArray sourceTag(const MapDocument& doc, const MapBrush& brush, QByteArrayView marker = "\n// GAMS-PRIMITIVE ") {
    if (brush.faces.isEmpty())
        return {};
    const auto prefix = doc.view({brush.span.begin, brush.faces.first().span.begin});
    const auto pos = prefix.indexOf(marker);
    if (pos < 0)
        return {};
    const auto tail = prefix.sliced(pos + marker.size());
    return tail.toByteArray().simplified().split(' ').first();
}

// Each arch segment is a prism. Its second and fourth side faces touch its
// neighbours. Recover the fourth corner from the three consecutive MAP vertices.
bool archSeam(const MapBrush& left, const MapBrush& right) {
    if (left.faces.size() != 6 || right.faces.size() != 6)
        return false;
    auto corners = [](const MapFace& f, bool mirrored) {
        const auto a = vectorOf(f.points[0]), b = vectorOf(f.points[1]), c = vectorOf(f.points[2]);
        return QList<QVector3D>{a, b, c, mirrored ? a + b - c : a + c - b};
    };
    for (bool mirrored : {false, true}) {
        const auto a = corners(left.faces[3], mirrored), b = corners(right.faces[5], mirrored);
        if (std::all_of(a.begin(), a.end(), [&](auto v) { return contains(b, v); }))
            return true;
    }
    return false;
}

std::optional<PrimitiveParameters> fitPrimitive(const QList<MapBrush>& brushes, int first, int count,
                                                BrushPrimitive shape, int segments, bool preferIntegers,
                                                bool affine = true, quint32 seed = 0,
                                                RockProfile rockProfile = RockProfile::LegacyPointed) {
    if (segments < 3 || segments > 32)
        return {};
    MapBrush source;
    for (int i = 0; i < count; ++i)
        source.faces += brushes[first + i].faces;
    QVector3D low(32768, 32768, 32768), high(-32768, -32768, -32768);
    for (const auto& face : source.faces)
        for (const auto& p : face.points)
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], float(p[k]));
                high[k] = std::max(high[k], float(p[k]));
            }
    auto model = [&](QVector3D lo, QVector3D hi, int axis, bool integer) {
        PrimitiveSolid faces;
        const auto mesh = primitiveGeometry(shape, coordinates(lo), coordinates(hi), axis, segments, integer, seed, rockProfile);
        if (!mesh || mesh.value().size() != count)
            return faces;
        for (int i = 0; i < count; ++i) {
            if (mesh.value()[i].size() != brushes[first + i].faces.size())
                return PrimitiveSolid{};
            faces += mesh.value()[i];
        }
        return faces;
    };
    for (bool integer : {preferIntegers, !preferIntegers})
        for (int axis : {2, 1, 0}) {
            const auto faces = model(low, high, axis, integer);
            if (matchesPrimitive(source, faces))
                return PrimitiveParameters{segments, axis, low, high, integer, {}, shape};
        }
    // Early cylinders used unit triangles for the two cap planes. Their side
    // planes still contain every vertex of both rings.
    if (shape == BrushPrimitive::Cylinder && count == 1) {
        QVector3D lo(32768, 32768, 32768), hi(-32768, -32768, -32768);
        for (int i = 2; i < source.faces.size(); ++i)
            for (const auto& p : source.faces[i].points)
                for (int k = 0; k < 3; ++k) {
                    lo[k] = std::min(lo[k], float(p[k]));
                    hi[k] = std::max(hi[k], float(p[k]));
                }
        for (bool integer : {preferIntegers, !preferIntegers})
            for (int axis : {2, 1, 0}) {
                const auto faces = model(lo, hi, axis, integer);
                if (faces.isEmpty())
                    continue;
                bool match = true;
                for (int i = 0; match && i < faces.size(); ++i) {
                    const auto& f = faces[i];
                    const Plane expected{vectorOf(f[0]), vectorOf(f[1]), vectorOf(f[2])};
                    const auto& points = source.faces[i].points;
                    const Plane actual{vectorOf(points[0]), vectorOf(points[1]), vectorOf(points[2])};
                    match = (expected.normal() - actual.normal()).length() < 0.0001f &&
                            std::abs(dot(expected.normal(), actual.a - expected.a)) < tolerance;
                }
                if (match)
                    return PrimitiveParameters{segments, axis, lo, hi, integer, {}, shape};
            }
    }
    if (shape == BrushPrimitive::Sphere && legacySphere(source, low, high))
        return PrimitiveParameters{8, 2, low, high, false, {}, shape};
    if (affine)
        for (int axis : {2, 1, 0}) {
            const auto faces = model({}, QVector3D(1, 1, 1), axis, false);
            if (faces.isEmpty())
                continue;
            for (bool mirror : {false, true})
                if (auto frame = primitiveFrame(source, faces, mirror))
                    return PrimitiveParameters{segments, axis, {}, QVector3D(1, 1, 1), false, *frame, shape};
        }
    return {};
}
} // namespace

std::optional<PrimitiveParameters> BrushReshape::identifyPrimitive(const MapDraft& draft,
                                                                   const BrushScene& scene,
                                                                   const BrushKeys& keys, bool preferIntegers) {
    if (keys.isEmpty() || keys.size() > 32)
        return {};
    const auto [owner, index] = *keys.cbegin();
    const int row = draft.rowOfEntity(owner);
    if (!draft.editable(owner) || row < 0)
        return {};
    const auto& brushes = draft.document().entities()[row].brushes;
    if (index < 0 || index >= brushes.size() || brushes[index].faces.isEmpty())
        return {};
    const auto tag = sourceTag(draft.document(), brushes[index]);
    const bool cutRock = tag == "rock-cut";
    const bool boulder = tag.startsWith("boulder-");
    const auto rockProfile = boulder ? RockProfile::Boulder : cutRock ? RockProfile::Cut : RockProfile::LegacyPointed;
    auto accepts = [&](BrushPrimitive shape) {
        return tag.isEmpty() || tag == primitiveTag(shape) || ((cutRock || boulder) && shape == BrushPrimitive::Rock);
    };
    auto identify = [&](int first, int count, BrushPrimitive shape,
                        int segments) -> std::optional<PrimitiveParameters> {
        if (keys.size() > 1 && keys.size() != count)
            return {};
        for (const auto& key : keys)
            if (key.first != owner || key.second < first || key.second >= first + count)
                return {};
        int found = 0;
        for (const auto& b : scene.brushes)
            if (b.entity == owner && b.index >= first && b.index < first + count && current(draft, b))
                ++found;
        if (found != count)
            return {};
        const auto seed = shape == BrushPrimitive::Rock ?
            sourceTag(draft.document(), brushes[index], "\n// GAMS-VARIATION ").toUInt() : 0;
        auto params = fitPrimitive(brushes, first, count, shape, segments, preferIntegers, true, seed, rockProfile);
        if (params) {
            params->seed = seed;
            params->rockProfile = rockProfile;
            params->owner = owner;
            params->first = first;
            params->count = count;
        }
        return params;
    };
    if (boulder) return identify(index,1,BrushPrimitive::Rock,tag.sliced(8).toInt());
    const int faces = int(brushes[index].faces.size());
    if (faces == 6 && accepts(BrushPrimitive::Arch)) {
        int first = index, last = index;
        while (first > 0 && index - first < 32 && archSeam(brushes[first - 1], brushes[first]))
            --first;
        while (last + 1 < brushes.size() && last - first < 32 && archSeam(brushes[last], brushes[last + 1]))
            ++last;
        const int count = last - first + 1;
        if (count >= 3 && count <= 32)
            if (auto arch = identify(first, count, BrushPrimitive::Arch, count))
                return arch;
    }
    if (keys.size() != 1)
        return {};
    if (tag.isEmpty() && faces == 5 &&
        fitPrimitive(brushes, index, 1, BrushPrimitive::Wedge, 3, preferIntegers, false))
        return {};
    for (auto shape :
         {BrushPrimitive::Cylinder, BrushPrimitive::Cone, BrushPrimitive::Rock, BrushPrimitive::Sphere}) {
        if (!accepts(shape))
            continue;
        int segments = 3;
        for (; segments <= 32; ++segments) {
            int expected = shape == BrushPrimitive::Cylinder ? segments + 2
                           : shape == BrushPrimitive::Cone   ? segments + 1
                                                             : 2 * segments;
            if (shape == BrushPrimitive::Sphere && segments >= 6)
                expected += 4 * (segments / 2);
            if (cutRock && shape == BrushPrimitive::Rock)
                expected = segments + 2 + (segments >= 4) + (segments >= 5);
            if (expected == faces)
                break;
        }
        if (segments <= 32)
            if (auto params = identify(index, 1, shape, segments))
                return params;
    }
    return {};
}

Result<BrushReshape> BrushReshape::resegmentPrimitive(const MapDraft& draft, const BrushScene& scene,
                                                      const PrimitiveParameters& params, int segments) {
    QList<const SceneBrush*> sources;
    for (const auto& b : scene.brushes)
        if (b.entity == params.owner && b.index >= params.first && b.index < params.first + params.count) {
            if (!current(draft, b))
                return invalid(uiText("草稿已改变，请重新选择固体。"));
            sources.append(&b);
        }
    if (sources.isEmpty() || sources.size() != params.count)
        return invalid(uiText("请重新选择完整的固体。"));
    std::sort(sources.begin(), sources.end(), [](auto a, auto b) { return a->index < b->index; });
    const auto mesh = primitiveGeometry(params.shape, coordinates(params.low), coordinates(params.high),
                                        params.axis, segments, params.integerPoints, params.seed, params.rockProfile);
    if (!mesh)
        return mesh.error();
    QList<QByteArray> pieces;
    for (int i = 0; i < mesh.value().size(); ++i) {
        const auto& solid = *sources[(2 * i + 1) * sources.size() / (2 * mesh.value().size())];
        const auto& brush = sourceBrush(draft, solid);
        const auto& doc = draft.document();
        auto bytes = doc.view({brush.span.begin, brush.faces.first().span.begin}).toByteArray();
        if (params.rockProfile == RockProfile::Boulder && params.shape == BrushPrimitive::Rock)
            bytes.replace("// GAMS-PRIMITIVE " + sourceTag(doc,brush), "// GAMS-PRIMITIVE boulder-" + QByteArray::number(segments));
        if (sourceTag(doc, brush).isEmpty())
            bytes += QByteArray("\n// GAMS-PRIMITIVE ") + primitiveTag(params.shape) + '\n';
        for (const auto& face : mesh.value()[i]) {
            Plane plane{params.toWorld.map(vectorOf(face[0])), params.toWorld.map(vectorOf(face[1])),
                        params.toWorld.map(vectorOf(face[2]))};
            if (params.toWorld.determinant() < 0)
                std::swap(plane.b, plane.c);
            const auto normal = plane.normal();
            const auto donor =
                std::max_element(solid.faces.begin(), solid.faces.end(), [&](const auto& a, const auto& b) {
                    return dot(a.inward, normal) < dot(b.inward, normal);
                });
            for (const auto p : {plane.a, plane.b, plane.c})
                for (int k = 0; k < 3; ++k)
                    if (!std::isfinite(p[k]) || std::abs(p[k]) > 32768)
                        return invalid(uiText("固体超出地图坐标范围。"));
            bytes += faceLine(doc, brush.faces[donor - solid.faces.begin()], plane) + '\n';
        }
        bytes += doc.view({brush.faces.last().span.end, brush.span.end});
        pieces.append(std::move(bytes));
    }
    auto prepared = prepare(draft, params.owner, params.first, pieces);
    if (!prepared)
        return prepared.error();
    auto plan = prepared.value();
    for (int i = 0; i < pieces.size(); ++i)
        plan.selected_.insert({params.owner, params.first + i});
    if (params.count > 1) {
        for (int i = 0; i < sources.size(); ++i) {
            const auto span = sourceBrush(draft, *sources[i]).span;
            auto replacement = pieces.value(i);
            if (i == sources.size() - 1)
                for (int extra = i + 1; extra < pieces.size(); ++extra)
                    replacement += '\n' + pieces[extra];
            plan.replacements_.insert(span.begin, {span, std::move(replacement)});
        }
    }
    return plan;
}
Result<BrushReshape> BrushReshape::prepare(const MapDraft& draft, int entity, int index,
                                           const QList<QByteArray>& pieces, bool append, bool retainBrush) {
    return preparePieces(draft, entity, index, pieces, nullptr, append, retainBrush);
}
Result<BrushReshape> BrushReshape::preparePieces(const MapDraft& draft, int entity, int index,
                                                const QList<QByteArray>& pieces, const HollowBoundary* shell,
                                                bool append, bool retainBrush) {
    BrushReshape out;
    out.append_ = append;
    out.entity_ = entity;
    out.index_ = index;
    out.document_ = draft.documentId();
    out.revision_ = draft.revision();
    for (const auto& piece : pieces) {
        if (!out.bytes_.isEmpty())
            out.bytes_ += '\n';
        out.bytes_ += piece;
    }
    auto doc = MapDocument::parse("{\n" + out.bytes_ + "\n}");
    if (!doc || doc.value().region() != MapRegion::Known || doc.value().entities().size() != 1 ||
        doc.value().entities().first().brushes.size() != pieces.size())
        return invalid(uiText("固体无法存为 MAP。"));
    const auto& parsed = doc.value().entities().first().brushes;
    if (shell) {
        switch (shell->check(parsed)) {
        case HollowIssue::InvalidSolid:
            return invalid(uiText("固体有重复面或无法闭合，请修正形状。"));
        case HollowIssue::Opening:
            return invalid(uiText("墙体有破洞，请调整墙厚或形状。"));
        case HollowIssue::Overlap:
            return invalid(uiText("墙体发生重叠，请调整墙厚或形状。"));
        case HollowIssue::Outside:
            return invalid(uiText("墙体超出外轮廓，请调整墙厚或形状。"));
        case HollowIssue::None:
            break;
        }
    }
    for (const auto& brush : parsed) {
        SceneBrush mesh{out.entity_, out.index_ + int(out.pieces_.size())};
        if (!SceneBrush::mesh(doc.value(), brush, mesh, draft.firstValue(entity, "classname")))
            return invalid(uiText("结果无法形成闭合的凸固体。"));
        out.pieces_ << std::move(mesh);
    }
    if (retainBrush && pieces.size()==1)
        out.checked_.insert(sourceBrush(draft,out.pieces_.first()).span.begin,doc.value());
    return out;
}
Result<bool> BrushReshape::commit(MapDraft& draft) const {
    if (draft.documentId() != document_ || draft.revision() != revision_)
        return invalid(uiText("草稿已改变，请重新操作。"));
    if (!checked_.isEmpty() && !replacements_.isEmpty()) {
        // MAP order can differ from scene order. Relocate every validated
        // fragment before the enclosing parser checks boundaries and bytes.
        QHash<qsizetype,MapDocument> relocated;
        relocated.reserve(checked_.size());
        qsizetype shift = 0;
        for (const auto& [span,bytes] : replacements_) {
            const auto doc = checked_.constFind(span.begin);
            if (doc!=checked_.cend()) relocated.insert(span.begin+shift,doc.value());
            shift += bytes.size()-(span.end-span.begin);
        }
        return BrushSelection::commitValidated(draft,replacements_,"reshape_selection",removedOwners_,0,relocated);
    }
    if (!replacements_.isEmpty()) return BrushSelection::commit(draft, replacements_, "reshape_selection", removedOwners_);
    return draft.patchBrush(entity_, append_ ? -1 : index_, bytes_, int(pieces_.size()) - 1);
}
Result<QPair<int, int>> BrushReshape::merge(MapDraft& draft, const BrushScene& scene, const BrushKeys& keys) {
    if (keys.size() < 2)
        return invalid(uiText("请多选同一实体内的固体。"));
    QList<const SceneBrush*> selected;
    Hull hull;
    for (const auto& b : scene.brushes) {
        if (!keys.contains({b.entity, b.index}))
            continue;
        if (!current(draft, b) || (!selected.isEmpty() && b.entity != selected.first()->entity))
            return invalid(uiText("只能合并同一实体内的有效固体。"));
        selected.append(&b);
        for (auto v : brushCorners(b))
            if (!contains(hull.points, v))
                hull.points.append(v);
        if (hull.points.size() > 4096)
            return invalid(uiText("合并点数超过上限。"));
    }
    if (selected.size() != keys.size() || !hull.build())
        return invalid(uiText("选区无法组成凸固体。"));
    const auto& first = *selected.first();
    const auto facets = hull.planes();
    if (facets.size() < 4 || facets.size() > 128)
        return invalid(uiText("合并后的面数超过 MAP 限制。"));
    QByteArray bytes = "{";
    if (!first.group.isNull() &&
        std::all_of(selected.cbegin(), selected.cend(), [&](auto* b) { return b->group == first.group; }))
        bytes += " // GAMS-GROUP " + first.group.toString(QUuid::WithoutBraces).toLatin1();
    for (const auto& plane : facets) {
        const MapFace* donor = nullptr;
        float best = -std::numeric_limits<float>::infinity();
        for (const auto* b : selected)
            for (int i = 0; i < b->faces.size(); ++i) {
                const auto& face = b->faces[i];
                float score = dot(face.inward, plane.normal());
                if (score > .99999f && std::abs(dot(plane.a, face.inward) - face.distance) < tolerance)
                    score += 2;
                if (score > best) {
                    best = score;
                    donor = &sourceBrush(draft, *b).faces[i];
                }
            }
        bytes += '\n' + faceLine(draft.document(), *donor, plane);
    }
    bytes += "\n}";
    auto validated = prepare(draft, first.entity, first.index, {bytes});
    if (!validated)
        return validated.error();
    MapReplacements changes;
    for (const auto* b : selected) {
        auto span = sourceBrush(draft, *b).span;
        changes.insert(span.begin, {span, b == &first ? bytes : QByteArray{}});
    }
    auto result = BrushSelection::commit(draft, changes, "merge_brushes");
    if (!result)
        return result.error();
    return qMakePair(first.entity, first.index);
}
Result<int> BrushReshape::carve(MapDraft& d, const BrushScene& scene, QPair<int, int> key, int hiddenGroups,
                                int* riskyPieces, int* simplifiedPieces, QList<CarveOutput>* output) {
    if (output) output->clear();
    if (riskyPieces)
        *riskyPieces = 0;
    if (simplifiedPieces)
        *simplifiedPieces = 0;
    int warnings = 0, simplified = 0;
    const auto cutter = std::find_if(scene.brushes.cbegin(), scene.brushes.cend(), [&](const SceneBrush& b) {
        return b.entity == key.first && b.index == key.second;
    });
    if (cutter == scene.brushes.cend() || !current(d, *cutter) || (cutter->displayGroups & hiddenGroups))
        return invalid(uiText("请选择一个可编辑的固体作为刀具。"));

    BrushSelection::Replacements changes;
    auto tool = sourceBrush(d, *cutter);
    auto cuttingMesh = *cutter;
    const auto overlaps = [&](const SceneBrush& b) {
        if (&b == &*cutter || (b.displayGroups & hiddenGroups))
            return false;
        for (int axis = 0; axis < 3; ++axis)
            if (std::min(b.high[axis], cutter->high[axis]) - std::max(b.low[axis], cutter->low[axis]) <= tolerance)
                return false;
        return true;
    };
    // Across a joint the same crease is clipped independently on both sides.
    // Use a common plane on the entire tool, before processing either wall.
    int candidates = 0;
    for (const auto& b : scene.brushes)
        if (overlaps(b) && ++candidates == 2)
            break;
    if (!candidates)
        return 0;
    // Scene vertices are floats. Do not rank additional partitions by a
    // rounded version of a high-precision cutter or snap it to a coarser grid.
    const bool exactInput = std::all_of(tool.faces.cbegin(), tool.faces.cend(), [](const MapFace& f) {
        for (const auto& point : f.points)
            for (double coord : point)
                if (double(float(coord)) != coord)
                    return false;
        return true;
    });
    stabilizeCutter(d.document(), tool, cuttingMesh, candidates > 1);
    const auto cutterTag = sourceTag(d.document(), tool);
    const bool rock = cutterTag.startsWith("boulder-");
    QList<qsizetype> mergeOffsets;
    bool mergeNeeded = false;
    MapReplacements alternatives;
    bool fewerPieces = false;
    int warningDelta = 0, mergeWarnings = 0;
    QHash<int, int> removedBrushes;
    int hits = 0;
    qsizetype outputSize = 0;
    for (const auto& b : scene.brushes) {
        if (!overlaps(b))
            continue;
        if (!current(d, b))
            return invalid(uiText("草稿已改变，请重新选择刀具。"));
        CarveQuality quality;
        const auto span = sourceBrush(d, b).span;
        const bool previous = !verifiedStamp(d.document().view(span).toByteArray()).isEmpty();
        auto difference = subtractBrush(d, b, cuttingMesh, tool, quality);
        if (!difference)
            return difference.error();
        if (!difference.value())
            continue;
        auto bytes = *difference.value();
        if (exactInput && !bytes.isEmpty() && quality.risk() && !quality.trimmed && std::isfinite(quality.totalVolume) &&
            (previous || (candidates > 1 && quality.smallFaces))) {
            if (previous) {
                improveCut(d, b, cuttingMesh, tool, true, quality, bytes);
            } else {
                auto q = quality;
                auto alternative = bytes;
                improveCut(d, b, cuttingMesh, tool, false, q, alternative);
                if (q.risk() < quality.risk()) {
                    warningDelta += q.reported - quality.reported;
                    fewerPieces |= q.pieces < quality.pieces;
                    alternatives.insert(span.begin, {span, alternative});
                }
            }
        }
        // In a chain of fractional free-form cuts a different split can
        // change which slivers the next operation cleans. Keep that layout.
        // Straight extrusions can still be repartitioned across a groove.
        auto canRepartition = [&] {
            if (previous)
                return std::all_of(b.faces.cbegin(), b.faces.cend(), [](const BrushSurface& face) {
                    const auto& n = face.inward;
                    return n.x() == 0 || n.y() == 0 || n.z() == 0;
                });
            return candidates > 1 || b.faces.size() != 6 ||
                   std::count_if(b.faces.cbegin(), b.faces.cend(), [&](const auto& f) {
                       return contactArea(cuttingMesh, f) > .00001f;
                   }) > 1;
        };
        if (quality.risk() && canRepartition()) {
            const bool pending = alternatives.contains(span.begin);
            if (!pending)
                improveSmallCuts(d, b, cuttingMesh, tool, !previous, quality, bytes);
            if (!previous && quality.risk() && (!pending || quality.pieces <= 8))
                improveJoints(d, b, cuttingMesh, tool, false, quality, bytes);
        }
        // The separate joint pass on marked solids accepts only a fully
        // resolved subdivision, including all original clipping planes.
        if (previous && quality.risk())
            improveJoints(d, b, cuttingMesh, tool, true, quality, bytes, rock);
        warnings += quality.reported;
        simplified += quality.trimmed;
        outputSize += bytes.size();
        if (outputSize > maxMapBytes)
            return invalid(uiText("雕刻结果超出 MAP 大小限制。"));
        changes.insert(span.begin, {span, bytes});
        if (b.entity == 0 && b.group.isNull() && !bytes.isEmpty() && d.firstValue(0, "classname") == "worldspawn") {
            if (previous) {
                mergeWarnings += quality.reported;
                mergeOffsets.append(span.begin);
                mergeNeeded |= quality.risk() > 0;
            } else if ((quality.micro || quality.shortest < veryShortEdge) && !quality.trimmed &&
                       !alternatives.contains(span.begin) && (candidates > 1 || b.faces.size() != 6)) {
                // The first cut may only transfer material within this source solid.
                warnings -= repartitionCaps(changes, {span.begin}, CapPass::FirstCut);
            }
        }
        if (bytes.isEmpty())
            ++removedBrushes[b.entity];
        ++hits;
    }
    if (!hits)
        return 0;
    // Keep existing seams across uncut neighbours unless the combined
    // replacement removes at least one redundant subdivision.
    if (fewerPieces) {
        changes.insert(alternatives);
        warnings += warningDelta;
    }
    if (exactInput && mergeNeeded && mergeCarvedPieces(changes, mergeOffsets)) {
        // Recheck what will actually be written and count only surviving risks.
        QByteArray pending = "{\n";
        for (auto offset : std::as_const(mergeOffsets))
            pending += changes[offset].second + '\n';
        const auto parsed = MapDocument::parse(pending + '}');
        if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1)
            return invalid(uiText("雕刻后有墙块无法闭合，请调整刀具。"));
        CarveQuality final;
        for (const auto& brush : parsed.value().entities().first().brushes) {
            SceneBrush mesh;
            if (!SceneBrush::mesh(parsed.value(), brush, mesh))
                return invalid(uiText("雕刻后有墙块无法闭合，请调整刀具。"));
            final.measure(mesh, brush, false);
        }
        warnings += final.reported - mergeWarnings;
    }
    // Only previously stamped, ungrouped world brushes affected by this
    // operation are eligible. Never borrow material from untouched neighbours.
    if (warnings)
        warnings -= repartitionCaps(changes, mergeOffsets);
    if (mergeNeeded) {
        if (cutterTag == "cone")
            warnings -= repartitionCaps(changes, mergeOffsets, CapPass::Cone);
        else if (rock) {
            warnings -= repartitionCaps(changes, mergeOffsets, CapPass::Rock);
            warnings -= repartitionCaps(changes, mergeOffsets, CapPass::Clearance);
        }
    }
    outputSize = 0;
    for (const auto& change : std::as_const(changes)) {
        outputSize += change.second.size();
        if (outputSize > maxMapBytes)
            return invalid(uiText("雕刻结果超出 MAP 大小限制。"));
    }
    const auto toolSpan = sourceBrush(d, *cutter).span;
    changes.insert(toolSpan.begin, {toolSpan, {}});
    ++removedBrushes[cutter->entity];
    QSet<int> removedOwners;
    for (auto it = removedBrushes.cbegin(); it != removedBrushes.cend(); ++it) {
        const auto& owner = d.document().entities()[d.rowOfEntity(it.key())];
        if (owner.brushes.size() != it.value() ||
            d.firstValue(it.key(), "classname").compare("worldspawn", Qt::CaseInsensitive) == 0)
            continue;
        if (owner.region != MapRegion::Known)
            return invalid(uiText("无法安全移除未完整解析的固体实体。"));
        for (const auto& brush : owner.brushes)
            changes.remove(brush.span.begin);
        changes.insert(owner.span.begin, {owner.span, {}});
        removedOwners.insert(it.key());
    }
    // Track replacements after all repartition and owner removal passes. A
    // cutter before the wall changes both byte offsets and brush indices.
    QList<CarveOutput> ranges;
    if (output) {
        QList<decltype(MapFace::points)> caps;
        for (const auto& face : tool.faces) {
            auto points = face.points;
            std::swap(points[1],points[2]);
            caps.append(points);
        }
        QHash<qsizetype,const SceneBrush*> sources;
        for (const auto& b : scene.brushes) {
            if (!overlaps(b)) continue;
            sources.insert(sourceBrush(d,b).span.begin,&b);
        }
        qsizetype delta = 0;
        for (const auto& [span,bytes] : std::as_const(changes)) {
            const auto* b = sources.value(span.begin);
            if (b && !bytes.isEmpty()) {
                const auto start = span.begin + delta;
                CarveOutput range{start,start+bytes.size(),b->low,b->high,b->axisAlignedBox && b->group.isNull()};
                if (b->group.isNull()) {
                    range.caps = caps;
                    for (const auto& face : b->faces) range.limits.append({face.inward,face.distance});
                }
                ranges.append(std::move(range));
            }
            delta += bytes.size() - (span.end-span.begin);
        }
    }
    auto result = BrushSelection::commit(d, changes, "carve_brushes", removedOwners);
    if (!result)
        return result.error();
    if (output) *output = std::move(ranges);
    if (riskyPieces)
        *riskyPieces = warnings;
    if (simplifiedPieces)
        *simplifiedPieces = simplified;
    return hits;
}
// Repair from the serialized fragments, never from estimated bounding boxes.
// All edits are staged on a fork. Every source keeps its owner and index.
std::optional<CarveRepair> BrushReshape::repairCarveShape(const MapDraft& d, const BrushScene& scene,
                                                         const SceneBrush& selected, const CarveOutput& source) {
    if (scene.omitted || !current(d,selected) || !selected.group.isNull() || source.limits.isEmpty() ||
        selected.index<source.first || selected.index>source.last || selected.faces.size()>32) return {};
    const auto& doc = d.document();
    const auto& original = sourceBrush(d,selected);
    const auto valid = [](const Fragment& part) {
        return measureCarve(part.mesh).warning().isEmpty() && checkBrushInput(part.brush,0,0).isEmpty();
    };
    const auto stage = [&](const Fragment& a, const Fragment* b, const SceneBrush* neighbor,
                           const QString& description) -> std::optional<CarveRepair> {
        auto prepared = d.forkForBrushEdit();
        MapReplacements changes;
        QList<SceneBrush> pieces;
        const auto add = [&](const SceneBrush& old,const Fragment& part) {
            const auto span = sourceBrush(d,old).span;
            changes.insert(span.begin,{span,part.doc.view(part.brush.span).toByteArray()});
        };
        add(selected,a);
        if (neighbor) add(*neighbor,*b);
        auto committed = BrushSelection::commit(*prepared,changes,"repair_carve");
        if (!committed || !committed.value()) return {};
        const int row = prepared->rowOfEntity(selected.entity);
        const auto& updated = prepared->document().entities()[row].brushes;
        if (updated.size()!=doc.entities()[row].brushes.size()) return {};
        for (auto* old : {&selected,neighbor}) {
            if (!old) continue;
            SceneBrush mesh{old->entity,old->index};
            const auto& brush = updated[old->index];
            if (!SceneBrush::mesh(prepared->document(),brush,mesh) || !measureCarve(mesh).warning().isEmpty() ||
                !checkBrushInput(brush,row,old->index).isEmpty()) return {};
            pieces.append(std::move(mesh));
        }
        auto note = description;
        const auto before = measureCarve(selected);
        const auto after = measureCarve(pieces.first());
        if (before.shortest<.5f)
            note += QString("\n最短边 %1 → %2 单位。").arg(before.shortest,0,'g',4).arg(after.shortest,0,'g',4);
        else if (before.minArea<.25f)
            note += QString("\n最小面面积 %1 → %2 平方单位。").arg(before.minArea,0,'g',4).arg(after.minArea,0,'g',4);
        return CarveRepair{std::move(prepared),std::move(pieces),note};
    };

    // First vary just the shared plane. moveDivider proves equal combined
    // volume and equal oriented boundary or split union before accepting.
    const auto bytes = doc.view(original.span).toByteArray();
    const bool stamped = !verifiedStamp(bytes).isEmpty();
    if (stamped && source.first!=source.last) {
        int budget = 8;
        for (const auto& other : scene.brushes) {
            if (other.entity!=selected.entity || other.index==selected.index || other.index<source.first ||
                other.index>source.last || !other.group.isNull() || other.faces.size()>32 || !current(d,other)) continue;
            const auto& adjacent = sourceBrush(d,other);
            if (verifiedStamp(doc.view(adjacent.span).toByteArray()).isEmpty()) continue;
            for (int i=0;i<original.faces.size() && budget>0;++i) {
                auto opposite = original.faces[i].points;
                std::swap(opposite[1],opposite[2]);
                for (int j=0;j<adjacent.faces.size();++j) {
                    if (adjacent.faces[j].points!=opposite) continue;
                    --budget;
                    const Fragment left{doc,original,selected}, right{doc,adjacent,other};
                    CarveQuality score;
                    score.measure(selected,original,false);
                    score.measure(other,adjacent,false);
                    for (int mode=0;mode<6;++mode) {
                        auto a=left, b=right;
                        const bool reverse = mode%2;
                        auto& x = reverse ? b : a;
                        auto& y = reverse ? a : b;
                        const int u = reverse ? j : i, v = reverse ? i : j;
                        bool ok;
                        if (mode<2) ok=exchangeDivider(x,y,u,v,score,CapPass::FirstCut);
                        else if (mode<4) ok=tiltDivider(x,y,u,v,score,ClearanceCheck::Full);
                        else ok=swingDivider(x,y,u,v,score);
                        if (!ok || !valid(a) || !valid(b)) continue;
                        return stage(a,&b,&other,QString("青色虚线显示固体 %1 和 %2 的新分界。切口外形与总体积保持不变。可一次撤销。")
                                     .arg(selected.index).arg(other.index));
                    }
                    break;
                }
            }
            if (!budget) break;
        }
    }
    // Preserve the existing rectangular-slab path. Never move internal
    // dividers independently or alter any of the original wall planes.
    if (source.caps.isEmpty() || (source.box && selected.axisAlignedBox)) return {};
    const auto before = convexBrushVolume(original);
    if (!before) return {};
    const auto oldCorners = brushCorners(selected);
    for (float step : {.125f,.25f,.5f,.75f,1.f}) {
        for (int i=0;i<original.faces.size();++i) {
            const auto& cap=original.faces[i];
            if (!source.caps.contains(cap.points)) continue;
            const auto& plane = selected.faces[i];
            const auto offset = -plane.inward*step;
            QByteArray raw=bytes;
            raw.replace(cap.span.begin-original.span.begin,cap.span.end-cap.span.begin,parallelFace(doc,cap,offset));
            if (stamped) raw=restamp({doc,original,selected},std::move(raw));
            Fragment candidate{doc,original,selected};
            if (!candidate.load(raw) || candidate.mesh.faces.size()!=selected.faces.size() || !valid(candidate)) continue;
            const auto vol=convexBrushVolume(candidate.brush);
            if (!vol || *vol<=*before) continue;
            // A small plane translation can send a shallow intersection a
            // long way. Bound actual corner travel and check every original
            // half-space, including slopes which a box test would miss.
            QVector3D lo=plane.vertices.first(), hi=lo;
            const auto include = [&](QVector3D p) {
                for (int k=0;k<3;++k) {
                    lo[k]=std::min(lo[k],p[k]);
                    hi[k]=std::max(hi[k],p[k]);
                }
            };
            for (auto p : plane.vertices) include(p);
            const auto corners = brushCorners(candidate.mesh);
            if (corners.size()!=oldCorners.size() || !std::all_of(corners.cbegin(),corners.cend(),[&](auto p){
                for (const auto& wall : source.limits)
                    if (dot(wall.inward,p)<wall.distance-.001f) return false;
                if (dot(plane.inward,p)<=plane.distance+.001f) include(p);
                return std::any_of(oldCorners.cbegin(),oldCorners.cend(),[&](auto q){return (p-q).length()<=2.f;});
            })) continue;
            const auto touches = [&](QVector3D low,QVector3D high) {
                for (int k=0;k<3;++k) if (low[k]>hi[k]+.001f || high[k]<lo[k]-.001f) return false;
                return true;
            };
            if (std::any_of(scene.brushes.cbegin(),scene.brushes.cend(),[&](const auto& b) {
                    return (b.entity!=selected.entity || b.index!=selected.index) && touches(b.low,b.high);
                }) || std::any_of(scene.points.cbegin(),scene.points.cend(),[&](const auto& p){
                    return touches(p.position,p.position);
                })) continue;
            return stage(candidate,nullptr,nullptr,
                         QString("青色虚线显示修复轮廓。新切面 %1 向切口内平移 %2 单位，切口会变窄。应用后可按 Ctrl+Z 撤销。")
                         .arg(i).arg(step));
        }
    }
    return {};
}
Result<BrushReshape> BrushReshape::cut(const MapDraft& draft, const SceneBrush& solid, QVector3D start,
                                       QVector3D end, QVector3D extrusion, ClipSide side) {
    if (!current(draft, solid))
        return invalid(uiText("请选择当前草稿中的固体。"));
    const Plane cut{start, end, start + extrusion};
    const auto normal = cut.normal();
    if (normal.isNull())
        return invalid(uiText("请拖出一条裁切线。"));
    auto corners = brushCorners(solid);
    auto distance = [&](QVector3D p) { return dot(normal, p - start); };
    bool positive = false, negative = false;
    for (auto p : corners) {
        positive |= distance(p) > tolerance;
        negative |= distance(p) < -tolerance;
    }
    if (!positive || !negative)
        return invalid(uiText("裁切线需要穿过固体内部。"));
    const auto& source = sourceBrush(draft, solid);
    QList<QByteArray> pieces;
    int donor = 0;
    for (int i = 1; i < solid.faces.size(); ++i)
        if (std::abs(dot(solid.faces[i].inward, normal)) > std::abs(dot(solid.faces[donor].inward, normal)))
            donor = i;
    for (int sign : {1, -1}) {
        if ((sign == 1 && side == ClipSide::Opposite) || (sign == -1 && side == ClipSide::Arrow))
            continue;
        const auto cap =
            faceLine(draft.document(), source.faces[donor], sign == 1 ? cut : Plane{cut.a, cut.c, cut.b});
        pieces << halfBrush(draft.document(), source, solid, normal * sign, start, cap, donor);
    }
    return prepare(draft, solid.entity, solid.index, pieces);
}
Result<BrushReshape> BrushReshape::stageSelection(const MapDraft& draft, const BrushScene& scene,
                                                  const BrushKeys& keys, const ReshapeOne& reshape) {
    BrushReshape plan;
    plan.document_ = draft.documentId();
    plan.revision_ = draft.revision();
    plan.preview_ = scene;
    auto& preview = plan.preview_->brushes;
    preview.clear();
    QHash<int, int> offset;
    int found = 0;
    qsizetype bytes = 0;
    for (const auto& brush : scene.brushes) {
        const int owner = brush.entity;
        const int index = brush.index + offset.value(owner);
        const bool selected = keys.contains({owner, brush.index});
        if (selected) {
            ++found;
            if (!current(draft, brush)) return invalid(uiText("固体已改变，请重新选择。"));
            auto next = reshape(brush);
            if (!next) return next.error();
            if (next.value()) {
                const auto& edit = *next.value();
                const auto span = sourceBrush(draft, brush).span;
                bytes += edit.bytes_.size();
                if (bytes > maxMapBytes) return invalid(uiText("几何结果超出 MAP 大小限制。"));
                plan.replacements_.insert(span.begin, {span, edit.bytes_});
                if (!edit.checked_.isEmpty()) plan.checked_.insert(edit.checked_);
                for (int i = 0; i < edit.pieces_.size(); ++i) {
                    preview.append(edit.pieces_[i]);
                    preview.last().index = index + i;
                    plan.selected_.insert({owner, index + i});
                }
                offset[owner] += int(edit.pieces_.size()) - 1;
                continue;
            }
            plan.selected_.insert({owner, index});
        }
        preview.append(brush);
        preview.last().index = index;
    }
    if (!found || found != keys.size() || plan.replacements_.isEmpty())
        return invalid(uiText("选区内没有可应用的几何改动。"));
    for (auto it = offset.cbegin(); it != offset.cend(); ++it) {
        const auto& owner = draft.document().entities()[draft.rowOfEntity(it.key())];
        if (owner.brushes.size() + it.value() != 0 || draft.firstValue(it.key(), "classname") == "worldspawn") continue;
        if (owner.region != MapRegion::Known) return invalid(uiText("无法完整读取固体实体。"));
        for (const auto& b : owner.brushes) plan.replacements_.remove(b.span.begin);
        plan.replacements_.insert(owner.span.begin, {owner.span, {}});
        plan.removedOwners_.insert(it.key());
    }
    // For local edits reusing the untouched source is cheaper.
    if (plan.checked_.size()*2<scene.brushes.size()) plan.checked_.clear();
    return plan;
}
Result<BrushReshape> BrushReshape::fitCliffToRoad(const MapDraft& draft, const BrushScene& scene,
                                                  const BrushKeys& road, const BrushKeys& cliff,
                                                  bool lockTexture) {
    QList<const SceneBrush*> roads, cliffs;
    for (const auto& b : scene.brushes) {
        const auto key = qMakePair(b.entity, b.index);
        if (road.contains(key)) {
            if (cliff.contains(key) || !current(draft, b))
                return invalid(uiText("请分别选择道路和岩壁。"));
            roads.append(&b);
        } else if (cliff.contains(key))
            cliffs.append(&b);
    }
    if (roads.size() != road.size() || cliffs.size() != cliff.size())
        return invalid(uiText("固体已改变，请重新选择。"));
    const auto seam = roadSeamProfile(roads, cliffs);
    if (!seam)
        return seam.error();
    const auto& [axis, stops] = seam.value();
    if (std::all_of(stops.cbegin(), stops.cend(), [](const auto& s) { return s.offset.length() < .002f; }))
        return invalid(uiText("岩壁脚已与路边贴合。"));
    int count = 0;
    return stageSelection(draft, scene, cliff, [&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        double low = std::numeric_limits<double>::infinity(), high = -low;
        auto coordinate = [&](QVector3D p) { return double(p.x()) * axis.x() + double(p.y()) * axis.y(); };
        for (auto p : brushCorners(b)) {
            low = std::min(low, coordinate(p));
            high = std::max(high, coordinate(p));
        }
        Fragment rest{draft.document(), sourceBrush(draft, b), b};
        QList<QByteArray> pieces;
        auto stop = std::upper_bound(stops.cbegin() + 1, stops.cend() - 1, low + .002,
                                     [](double t, const SeamStation& s) { return t < s.distance; });
        for (; stop != stops.cend(); ++stop) {
            if (++count > 8192)
                return invalid(uiText("本次接缝分块过多，请分段操作。"));
            const auto& end = *stop;
            const auto& start = *(stop - 1);
            const auto slope = (end.offset - start.offset) / float(end.distance - start.distance);
            auto moved = [&](QVector3D p) {
                return p + start.offset + float(coordinate(p) - start.distance) * slope;
            };
            Fragment piece = rest;
            const bool split = stop + 1 != stops.cend() && end.distance < high - .002;
            if (split && !splitAtStation(rest, piece, axis, end.distance))
                return invalid(uiText("接缝切面太薄，无法生成闭合固体。"));
            QList<QList<QByteArray>> lines(piece.mesh.faces.size());
            for (int i = 0; i < piece.mesh.faces.size(); ++i) {
                const auto& face = piece.mesh.faces[i];
                const auto& vs = face.vertices;
                if (vs.size() < 3)
                    return invalid(uiText("结果无法形成闭合的凸固体。"));
                for (auto v : vs) {
                    const auto p = moved(v);
                    for (int k = 0; k < 3; ++k)
                        if (!std::isfinite(p[k]) || std::abs(p[k]) > 32768)
                            return invalid(uiText("顶点超出编辑范围。"));
                }
                int best = 1;
                float area = 0;
                for (int j = 1; j + 1 < vs.size(); ++j) {
                    const float a = cross(vs[j] - vs[0], vs[j + 1] - vs[0]).lengthSquared();
                    if (a > area) {
                        best = j;
                        area = a;
                    }
                }
                Plane plane{vs[0], vs[best], vs[best + 1]};
                if (dot(plane.normal(), face.inward) < 0)
                    std::swap(plane.b, plane.c);
                const Plane transformed{moved(plane.a), moved(plane.b), moved(plane.c)};
                const auto& donor = piece.brush.faces[i];
                auto line = faceLine(piece.doc, donor, transformed);
                if (lockTexture) {
                    const auto locked =
                        lockedFace(piece.doc, donor, face, transformed, {plane.a, plane.b, plane.c});
                    if (locked)
                        line = locked.value();
                }
                lines[i].append(std::move(line));
            }
            // Keep author comments and groups. The procedural recipe no longer describes this geometry.
            auto records = rewrite(piece.doc, piece.brush, lines).split('\n');
            records.removeIf([](const QByteArray& record) {
                const auto line = record.trimmed();
                return line.startsWith("// GAMS-RIDGE-") || line.startsWith("// GAMS-PRIMITIVE ") ||
                       line.startsWith("// GAMS-VARIATION ") || line == "// GAMS-EXTENDED-TERRAIN" ||
                       line == "// GAMS-SEAM-CLIFF";
            });
            auto bytes = records.join('\n');
            bytes.insert(b.group.isNull() ? 1 : bytes.indexOf('\n') + 1, "\n// GAMS-SEAM-CLIFF\n");
            pieces.append(std::move(bytes));
            if (!split)
                break;
        }
        auto plan = prepare(draft, b.entity, b.index, pieces);
        if (!plan)
            return plan.error();
        return std::optional{std::move(plan.value())};
    });
}
Result<BrushReshape> BrushReshape::cutSelection(const MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                                QVector3D start, QVector3D end, QVector3D extrusion, ClipSide side) {
    const auto normal = Plane{start, end, start + extrusion}.normal();
    if (normal.isNull()) return invalid(uiText("请拖出一条裁切线。"));
    bool intersects = false;
    auto plan = stageSelection(draft, scene, keys, [&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        bool positive = false, negative = false;
        for (auto corner : brushCorners(b)) {
            const auto distance = dot(normal, corner - start);
            positive |= distance > tolerance;
            negative |= distance < -tolerance;
        }
        if (positive && negative) {
            intersects = true;
            auto split = cut(draft, b, start, end, extrusion, side);
            if (!split) return split.error();
            return std::optional{split.value()};
        }
        if ((side == ClipSide::Arrow && !positive) || (side == ClipSide::Opposite && !negative))
            return std::optional{BrushReshape{}};
        return std::optional<BrushReshape>{};
    });
    if (!intersects) return invalid(uiText("裁切线需要穿过至少一个选中固体。"));
    return plan;
}
Result<BrushReshape> BrushReshape::dragSelection(const MapDraft& draft, const BrushScene& scene,
                                                 const BrushKeys& keys, const QList<QVector3D>& handles,
                                                 QVector3D delta,bool strict,bool weld,bool lockUv,bool mergeCoplanar) {
    const VertexLookup selected(handles);
    // A local drag in a large selection rarely touches most of its brushes.
    // Use the original positions, including the tolerance of the exact test.
    QVector3D low = handles.value(0), high = low;
    for (auto point : handles)
        for (int axis=0;axis<3;++axis) {
            low[axis] = std::min(low[axis],point[axis]);
            high[axis] = std::max(high[axis],point[axis]);
        }
    const auto reshape = [&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        for (int axis=0;axis<3;++axis)
            if (b.high[axis]+tolerance<low[axis] || b.low[axis]-tolerance>high[axis])
                return std::optional<BrushReshape>{};
        QList<QVector3D> local;
        for (auto corner : brushCorners(b))
            if (selected.contains(corner,near)) local.append(corner);
        if (local.isEmpty()) return std::optional<BrushReshape>{};
        auto shape = drag(draft, b, local, delta,strict,weld,lockUv,mergeCoplanar);
        if (!shape) return shape.error();
        return std::optional{shape.value()};
    };
    if (keys.size()<512 || handles.size()<512)
        return stageSelection(draft,scene,keys,reshape);
    // Validate independently, then join in the same scene order as a small
    // drag. No slice publishes a change or mutates the original scene.
    std::vector<std::unique_ptr<BrushReshape>> edits(scene.brushes.size());
    auto ready = prepareBrushBatch(scene.brushes.size(),[&](qsizetype begin,qsizetype end,int) -> Result<bool> {
        for (auto i=begin;i<end;++i) {
            const auto& b = scene.brushes[i];
            if (!keys.contains({b.entity,b.index})) continue;
            if (!current(draft,b)) return invalid(uiText("固体已改变，请重新选择。"));
            auto next = reshape(b);
            if (!next) return next.error();
            if (next.value()) edits[i] = std::make_unique<BrushReshape>(*next.value());
        }
        return true;
    });
    if (!ready) return ready.error();
    return stageSelection(draft,scene,keys,[&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        auto& edit = edits[&b-scene.brushes.constData()];
        if (!edit) return std::optional<BrushReshape>{};
        return std::optional{std::move(*edit)};
    });
}
namespace {
// A horizontal slice of the possible player centres. Keep points and line
// segments too: a room exactly as wide as the standing hull is a valid fit.
using Footprint = QList<QPointF>;
constexpr double fitEpsilon = 0.0001;
Footprint clipFootprint(const Footprint& polygon, double x, double y, double limit) {
    if (polygon.isEmpty()) return {};
    auto distance = [&](QPointF p) { return x*p.x()+y*p.y()-limit; };
    Footprint out;
    auto a = polygon.last();
    auto da = distance(a);
    for (auto b : polygon) {
        const auto db = distance(b);
        if ((da < 0) != (db < 0)) out.append(a+(b-a)*(da/(da-db)));
        if (db >= 0) out.append(b);
        a = b;
        da = db;
    }
    return out;
}
double hullReach(QVector3D n) {
    const auto size = WalkerHull{}.extents();
    return std::abs(n.x())*size.x()+std::abs(n.y())*size.y()+std::abs(n.z())*size.z();
}
} // namespace

bool fitsStandingHull(const SceneBrush& solid, int inset) {
    const auto margin = WalkerHull{}.extents()+QVector3D(inset,inset,inset);
    const auto lo = solid.low+margin, hi = solid.high-margin;
    for (int i = 0; i < 3; ++i)
        if (lo[i] > hi[i]+fitEpsilon) return false;
    if (solid.axisAlignedBox) return true;
    Footprint xy{{lo.x(),lo.y()},{hi.x(),lo.y()},{hi.x(),hi.y()},{lo.x(),hi.y()}};
    struct Limit { double x,y,z,d; };
    QList<Limit> lower, upper;
    for (const auto& face : solid.faces) {
        const auto n = face.inward;
        const double d = face.distance + hullReach(n) + inset - fitEpsilon;
        if (n.z() == 0) xy = clipFootprint(xy,n.x(),n.y(),d);
        else (n.z() > 0 ? lower : upper).append({n.x(),n.y(),n.z(),d});
    }
    // Eliminate Z: at a feasible XY every lower bound on Z must be at
    // most every upper bound. This also finds spaces far from the centre.
    for (const auto& a : lower) for (const auto& b : upper) {
        xy = clipFootprint(xy,a.z*b.x-b.z*a.x,a.z*b.y-b.z*a.y,a.z*b.d-b.z*a.d);
        if (xy.isEmpty()) return false;
    }
    return !xy.isEmpty() && !lower.isEmpty() && !upper.isEmpty();
}

namespace {
// For a fixed standing height, the forbidden centres around one wall form
// a convex polygon. Remove it from each candidate area, keeping both sides
// of narrow seams available. Use the same bevels as the F5 collision test.
void excludeWall(QList<Footprint>& areas, const SceneBrush& wall, double z) {
    const auto h = WalkerHull{}.extents();
    const auto lo = wall.low-h, hi = wall.high+h;
    if (z <= lo.z()+fitEpsilon || z >= hi.z()-fitEpsilon) return;
    QList<Footprint> open;
    for (const auto& area : std::as_const(areas)) {
        const auto start = open.size();
        auto inside = area;
        auto cut = [&](double x,double y,double d) {
            if (inside.isEmpty()) return;
            d += fitEpsilon;
            if (std::none_of(inside.cbegin(),inside.cend(),[&](auto p){ return x*p.x()+y*p.y() > d; })) {
                inside.clear();
                return;
            }
            auto outside = clipFootprint(inside,-x,-y,-d);
            if (!outside.isEmpty()) open.append(std::move(outside));
            inside = clipFootprint(inside,x,y,d);
        };
        cut(1,0,lo.x());
        cut(-1,0,-hi.x());
        cut(0,1,lo.y());
        cut(0,-1,-hi.y());
        auto plane = [&](const auto& f) {
            const auto n = f.inward;
            cut(n.x(),n.y(),f.distance-hullReach(n)-n.z()*z);
        };
        for (const auto& face : wall.faces) plane(face);
        for (const auto& bevel : wall.bevels) plane(bevel);
        if (inside.isEmpty()) {
            // This wall misses the candidate. Avoid subdividing it unnecessarily.
            open.resize(start);
            open.append(area);
        }
    }
    areas = std::move(open);
}
} // namespace

bool fitsTerrainHull(const BrushScene& scene, const TerrainShell& patch, const BrushReshape& shell, int thickness) {
    if (!shell.selectionPreview()) return false;
    QList<const SceneBrush*> walls;
    for (const auto& wall : shell.selectionPreview()->brushes)
        if (shell.resultSelection().contains({wall.entity,wall.index})) walls.append(&wall);
    const auto h = WalkerHull{}.extents();
    for (const auto& column : scene.brushes) {
        if (!patch.columns.contains({column.entity,column.index})) continue;
        const double z = double(column.low.z())+thickness+h.z();
        if (column.high.z() < z+h.z()+thickness-fitEpsilon) continue;
        Footprint xy;
        for (const auto& f : column.faces)
            if (f.inward.z() > .99999f)
                for (auto p : f.vertices) xy.append({p.x(),p.y()});
        // Only the centre must lie in this column. The hull can straddle
        // several columns, so test the generated walls, not the original sides.
        for (const auto& f : column.faces)
            if (f.inward.z() < 0)
                xy = clipFootprint(xy,f.inward.x(),f.inward.y(),
                                   f.distance-f.inward.z()*(z+h.z()+thickness)-fitEpsilon);
        if (xy.isEmpty()) continue;
        QList<Footprint> areas{xy};
        for (const auto* wall : std::as_const(walls)) {
            if (wall->high.x()+h.x() < column.low.x() || wall->low.x()-h.x() > column.high.x() ||
                wall->high.y()+h.y() < column.low.y() || wall->low.y()-h.y() > column.high.y()) continue;
            excludeWall(areas,*wall,z);
            if (areas.isEmpty()) break;
        }
        if (!areas.isEmpty()) return true;
    }
    return false;
}

// A terrain patch is a height field. Only full matching vertical sides connect
// columns. Touching a corner, a floor or an unrelated wall must not expand a hit.
TerrainShell connectedTerrain(const MapDraft& draft, const BrushScene& scene, const BrushKeys& picked, int hidden) {
    if (picked.isEmpty() || picked.size() > TerrainShell::maxColumns) return {};
    const auto start = *std::min_element(picked.cbegin(),picked.cend());
    const auto first = std::find_if(scene.brushes.begin(),scene.brushes.end(),[&](const auto& b) {
        return b.entity == start.first && b.index == start.second;
    });
    if (first == scene.brushes.end() || !current(draft,*first)) return {};
    const auto& doc = draft.document();
    const auto tag = sourceTag(doc,sourceBrush(draft,*first));
    if (tag != "mountain" && tag != "cliff" && tag != "freehand-mountain" && tag != "freehand-cliff") return {};
    QList<const SceneBrush*> candidates;
    for (const auto& b : scene.brushes) {
        if (b.entity != start.first || b.group != first->group || b.faces.size() != 5 ||
            !current(draft,b) || sourceTag(doc,sourceBrush(draft,b)) != tag) continue;
        candidates.append(&b);
    }
    TerrainShell patch;
    patch.sourceDigest = doc.sha256();
    QList<const SceneBrush*> queue{&*first};
    patch.columns.insert(start);
    while (!queue.empty()) {
        const auto& b = *queue.takeLast();
        if (b.faces.size() != 5 || (b.displayGroups & hidden) || patch.columns.size() > TerrainShell::maxColumns)
            return {};
        int sides = 0;
        for (int i = 0; i < b.faces.size(); ++i) {
            const auto& side = b.faces[i];
            if (std::abs(side.inward.z()) > 1e-5f) continue;
            ++sides;
            const SceneBrush* neighbor = nullptr;
            for (const auto* other : candidates) {
                if (other == &b || other->low.x() > b.high.x()+tolerance || other->high.x() < b.low.x()-tolerance ||
                    other->low.y() > b.high.y()+tolerance || other->high.y() < b.low.y()-tolerance) continue;
                for (const auto& back : other->faces) {
                    if ((side.inward+back.inward).length() > .0001f ||
                        !std::all_of(side.vertices.begin(),side.vertices.end(),[&](auto p){return contains(back.vertices,p);}) ||
                        !std::all_of(back.vertices.begin(),back.vertices.end(),[&](auto p){return contains(side.vertices,p);}))
                        continue;
                    if (neighbor) return {};
                    neighbor = other;
                }
            }
            if (!neighbor) {
                patch.perimeter.append({b.entity,b.index,i});
                continue;
            }
            const auto key = qMakePair(neighbor->entity,neighbor->index);
            if (!patch.columns.contains(key)) {
                patch.columns.insert(key);
                queue.append(neighbor);
            }
        }
        if (sides != 3) return {};
    }
    if (patch.columns.size() < 2 || (picked.size() > 1 && patch.columns != picked)) return {};
    std::sort(patch.perimeter.begin(),patch.perimeter.end());
    return patch;
}

Result<BrushReshape> BrushReshape::hollowTerrain(const MapDraft& draft, const BrushScene& scene,
                                                  const TerrainShell& patch, int thickness) {
    if (thickness < 1 || thickness > 4096)
        return invalid(uiText("墙厚须在 1 到 4096 个地图单位之间。"));
    const auto unsupported = invalid(uiText("请选择一片完整相连、底面平坦的山体或岩壁。"));
    if (patch.columns.size() < 2 || patch.perimeter.isEmpty()) return unsupported;
    if (patch.sourceDigest != draft.document().sha256()) return invalid(uiText("草稿已改变，请重新操作。"));
    QHash<int,const SceneBrush*> columns;
    for (const auto& b : scene.brushes)
        if (patch.columns.contains({b.entity,b.index}) && current(draft,b)) columns.insert(b.index,&b);
    if (columns.size() != patch.columns.size()) return unsupported;
    const auto* first = columns.value(patch.perimeter.first()[1]);
    if (!first) return unsupported;
    QMap<int,MapBrush> sources;
    for (const auto* b : std::as_const(columns))
        sources.insert(b->index,sourceBrush(draft,*b));
    QList<QPair<int,int>> perimeter;
    for (const auto& key : patch.perimeter) perimeter.append({key[1],key[2]});
    if (!validHollowTerrain(sources,std::move(perimeter)))
        return invalid(uiText("地形块重叠或接缝不完整，请修正地形。"));
    const float base = first->low.z();
    struct Cut { QVector3D normal, origin; const MapFace* donor; };
    QList<Cut> rim;
    QList<QPair<QVector3D,QVector3D>> outline;
    for (const auto& [owner,index,face] : patch.perimeter) {
        const auto* b = columns.value(index);
        if (!b || b->entity != owner || face < 0 || face >= b->faces.size()) return unsupported;
        const auto& side = b->faces[face];
        const auto n = side.inward;
        QList<QVector3D> ends;
        for (auto v : side.vertices)
            if (std::abs(v.z()-base) < tolerance && !contains(ends,v)) ends.append(v);
        if (ends.size() != 2) return unsupported;
        const auto p = ends.first();
        outline.append({p,ends.last()});
        if (std::any_of(rim.cbegin(),rim.cend(),[&](const Cut& c) {
            return (c.normal-n).length() < 1e-5f && std::abs(dot(n,p-c.origin)) < tolerance;
        })) continue;
        rim.append({n,p,&sourceBrush(draft,*b).faces[face]});
    }
    const bool convex = std::all_of(rim.cbegin(),rim.cend(),[&](const Cut& c) {
        return std::all_of(outline.cbegin(),outline.cend(),[&](const auto& edge) {
            return dot(c.normal,edge.first-c.origin) >= -tolerance &&
                   dot(c.normal,edge.second-c.origin) >= -tolerance;
        });
    });
    // A supporting plane extended past a bend can cut through a distant hill.
    // For a concave outline interpolate distance to the finite rim segments
    // over each floor triangle. Adjacent triangles agree along their common edge.
    auto clearance = [&](QVector3D p) {
        float squared = std::numeric_limits<float>::max();
        for (const auto& [a,b] : std::as_const(outline)) {
            const auto edge = b-a;
            const float s = std::clamp(dot(p-a,edge)/edge.lengthSquared(),0.f,1.f);
            squared = std::min(squared,(p-a-s*edge).lengthSquared());
        }
        return std::sqrt(squared);
    };
    // Inset the footprint once for the entire mountain, including triangles
    // which meet the outside at just a corner. Never inset an internal seam.
    bool excavated = false;
    auto result = stageSelection(draft,scene,patch.columns,[&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        const auto& doc = draft.document();
        const auto& original = sourceBrush(draft,b);
        int bottom = -1, roof = -1;
        for (int i = 0; i < b.faces.size(); ++i) {
            const auto& f = b.faces[i];
            if (std::abs(f.inward.z()) < 1e-5f) continue;
            if (f.inward.z() < 0) roof = i;
            else if ((f.inward-QVector3D(0,0,1)).length() <= 1e-5f && std::abs(f.distance-base) <= tolerance)
                bottom = i;
        }
        if (bottom < 0 || roof < 0 || b.faces[bottom].vertices.size() != 3) return unsupported;
        QList<Cut> cuts;
        for (int i : {bottom,roof})
            cuts.append({b.faces[i].inward,b.faces[i].vertices.first(),&original.faces[i]});
        const auto& floor = b.faces[bottom].vertices;
        bool solidToe = false;
        if (convex) {
            for (const auto& edge : std::as_const(rim)) {
                float minimum = std::numeric_limits<float>::max();
                for (auto p : floor) minimum = std::min(minimum,dot(edge.normal,p-edge.origin));
                if (minimum < -tolerance) return unsupported;
                if (minimum < thickness-tolerance) cuts.append(edge);
            }
        } else {
            const float d0 = clearance(floor[0]), d1 = clearance(floor[1]), d2 = clearance(floor[2]);
            solidToe = std::max({d0,d1,d2}) <= thickness+tolerance;
            if (!solidToe && std::min({d0,d1,d2}) < thickness-tolerance) {
                const auto u = floor[1]-floor[0], v = floor[2]-floor[0];
                const QVector3D z(0,0,1);
                const auto gradient = ((d1-d0)*cross(v,z)+(d2-d0)*cross(z,u))/dot(cross(u,v),z);
                if (!std::isfinite(gradient.lengthSquared()) || gradient.isNull()) return unsupported;
                cuts.append({gradient.normalized(),floor[0]+gradient*((thickness-d0)/gradient.lengthSquared()),nullptr});
            }
        }
        // Keep perimeter strips full-height. Cutting the floor and roof first
        // can leave tiny wedges where a shallow slope meets an outside wall.
        std::rotate(cuts.begin(),cuts.begin()+2,cuts.end());
        Fragment rest{doc,original,b};
        QList<QByteArray> walls;
        for (const auto& cut : std::as_const(cuts)) {
            if (solidToe) break;
            const auto n = cut.normal;
            // Translate roofs vertically so adjoining slopes share the exact same inner edge.
            const auto shift = !cut.donor ? QVector3D{} :
                n.z() < 0 ? QVector3D(0,0,-thickness) : n*float(thickness);
            const auto origin = cut.origin + shift;
            bool inside = false, outside = false;
            for (const auto& f : std::as_const(rest.mesh.faces)) for (auto p : f.vertices) {
                const auto d = dot(n,p-origin);
                inside |= d > tolerance;
                outside |= d < -tolerance;
            }
            // A low toe may have no cavity. Retain all its material without any intermediate cuts.
            if (!inside) {
                solidToe = true;
                break;
            }
            if (!outside) continue;
            const auto half = [&](bool wall) {
                const auto up = QVector3D(0,0,128);
                // Both halves must serialize the same three points. Mirroring an
                // offset around a float origin can leave a sliver on a curved rim.
                Plane plane{origin,origin+cross(up,n),origin+up};
                if (wall) std::swap(plane.b,plane.c);
                const auto cap = cut.donor ? parallelFace(doc,*cut.donor,shift,wall) :
                    projectedFaceLine(doc,original.faces[roof],plane);
                return halfBrush(rest.doc,rest.brush,rest.mesh,wall ? -n : n,origin,cap,0);
            };
            walls.append(half(true));
            if (!rest.load(half(false))) return invalid(uiText("内腔尺寸过小或面无法闭合。请调整墙厚。"));
        }
        if (solidToe) walls = {doc.view(original.span).toByteArray()};
        else excavated = true;
        for (auto& wall : walls) {
            auto lines = wall.split('\n');
            lines.removeIf([](const QByteArray& line) {
                const auto tag = line.trimmed();
                return tag.startsWith("// GAMS-PRIMITIVE ") || tag.startsWith("// GAMS-VARIATION ") ||
                       tag.startsWith("// GAMS-RIDGE-");
            });
            wall = lines.join('\n');
        }
        HollowBoundary shell{original, solidToe ? nullptr : &rest.brush, {}};
        for (int i = 0; i < b.faces.size(); ++i)
            if (i != bottom && i != roof && !patch.perimeter.contains({b.entity,b.index,i}))
                shell.sharedFaces.append(i);
        auto edit = preparePieces(draft,b.entity,b.index,walls,&shell);
        if (!edit) return edit.error();
        return std::optional{std::move(edit.value())};
    });
    if (!result) return result.error();
    if (!excavated) return invalid(uiText("墙太厚，内部没有剩余空间。请减小墙厚。"));
    return result;
}
Result<BrushReshape> BrushReshape::hollow(const MapDraft& draft, const SceneBrush& solid, int thickness,
                                          ShellDirection direction) {
    if (!current(draft, solid))
        return invalid(uiText("请选择当前草稿中的固体。"));
    if (thickness < 1 || thickness > 4096)
        return invalid(uiText("墙厚须在 1 到 4096 个地图单位之间。"));
    const auto& original = sourceBrush(draft, solid);
    Fragment fragment{draft.document(), original, solid};
    const auto& remainder = fragment.mesh;
    const bool outward = direction == ShellDirection::Outward;
    if (outward) {
        QList<QList<QByteArray>> lines(original.faces.size());
        for (int i = 0; i < original.faces.size(); ++i)
            lines[i] << parallelFace(draft.document(), original.faces[i],
                                     -float(thickness) * solid.faces[i].inward);
        if (!fragment.load(rewrite(draft.document(), original, lines)))
            return invalid(uiText("向外加壳超出范围或无法闭合。"));
        for (int axis = 0; axis < 3; ++axis)
            if (remainder.low[axis] < -32768.01f || remainder.high[axis] > 32768.01f)
                return invalid(uiText("墙体超出地图坐标范围。请减小墙厚。"));
    }
    const auto envelope = fragment.brush;
    QList<QByteArray> walls;
    // Keep the floor first so F5 can use it while the entire shell is selected.
    QList<int> order;
    for (int i = 0; i < solid.faces.size(); ++i)
        order << i;
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return solid.faces[a].inward.z() > solid.faces[b].inward.z(); });
    for (int i : order) {
        const auto& surface = solid.faces[i];
        const auto shift = outward ? QVector3D{} : surface.inward * float(thickness);
        const auto origin = surface.vertices.first() + shift;
        bool wall = false, inside = false;
        for (const auto& face : remainder.faces) {
            for (auto p : face.vertices) {
                float d = dot(surface.inward, p - origin);
                inside |= d > tolerance;
                wall |= d < -tolerance;
            }
        }
        if (!inside)
            return invalid(uiText("墙太厚，内部没有剩余空间。请减小墙厚。"));
        if (!wall)
            continue;
        const auto& donor = original.faces[i];
        const auto outerCap = parallelFace(draft.document(), donor, shift, true);
        const auto innerCap = parallelFace(draft.document(), donor, shift);
        const int slot = int(remainder.faces.size()) - 1;
        walls << halfBrush(fragment.doc, fragment.brush, remainder, -surface.inward, origin, outerCap, slot);
        auto inner = halfBrush(fragment.doc, fragment.brush, remainder, surface.inward, origin, innerCap, slot);
        if (!fragment.load(inner))
            return invalid(uiText("内腔尺寸过小或面无法闭合。请调整墙厚。"));
    }
    if (walls.isEmpty())
        return invalid(uiText("未生成有效的墙体。"));
    const HollowBoundary shell{envelope, &fragment.brush, {}};
    return preparePieces(draft, solid.entity, solid.index, walls, &shell);
}
namespace {
Result<QByteArray> reshapeCorners(const MapDocument& doc, const MapBrush& source, const SceneBrush& solid,
                                  const QList<QVector3D>& corners, const std::function<QVector3D(QVector3D)>& moved,
                                  bool strict, bool weld, bool lockUv, bool mergeCoplanar) {
    Hull hull;
    for (auto p : corners) {
        auto q = moved(p);
        for (int i = 0; i < 3; ++i)
            if (!std::isfinite(q[i]) || std::abs(q[i]) > 32768)
                return invalid(uiText("顶点超出编辑范围。"));
        if (!contains(hull.points, q)) hull.points << q;
        else if(!weld) return invalid(uiText("顶点将重合。启用自动焊接或缩短移动距离。"));
    }
    if (!hull.build())
        return invalid(uiText("拖动会把固体压成平面或线。"));
    const auto facets = hull.planes();
    if (facets.size() < 4 || facets.size() > 128)
        return invalid(uiText("结果面数超出范围。"));
    for (auto p : hull.points) {
        bool boundary = false;
        for (const auto& plane : facets) {
            const float d = dot(plane.normal(), p - plane.a);
            if (d < -2 * tolerance)
                return invalid(uiText("拖动无法形成有效的凸固体。"));
            boundary |= std::abs(d) <= tolerance;
        }
        if (strict && !boundary)
            return invalid(uiText("顶点会陷入固体内部，请缩短拖动距离。"));
    }
    QList<QList<QByteArray>> lines(source.faces.size());
    for (const auto& plane : facets) {
        const auto n = plane.normal();
        if(!mergeCoplanar) {
            int originalPlanes=0;
            for(const auto& face:solid.faces) {
                if(!std::all_of(face.vertices.cbegin(),face.vertices.cend(),[&](auto v) {
                    return std::abs(dot(n,moved(v)-plane.a))<=tolerance;
                })) continue;
                float area=0;
                for(int i=1;i+1<face.vertices.size();++i)
                    area+=cross(moved(face.vertices[i])-moved(face.vertices[0]),
                                moved(face.vertices[i+1])-moved(face.vertices[0])).length();
                if(area>tolerance && ++originalPlanes>1)
                    return invalid(uiText("此次移动会合并两个共面表面，请启用自动合并共面。"));
            }
        }
        int donor = 0;
        float best = -1000;
        bool unchanged = false;
        for (int i = 0; i < solid.faces.size(); ++i) {
            const auto& face = solid.faces[i];
            const float alignment = dot(face.inward, n);
            if (alignment > 0.99999f && std::abs(dot(face.inward, plane.a) - face.distance) <= tolerance &&
                std::abs(dot(face.inward, plane.b) - face.distance) <= tolerance &&
                std::abs(dot(face.inward, plane.c) - face.distance) <= tolerance) {
                donor = i;
                unchanged = true;
                break;
            }
            int matches = 0;
            for (auto v : face.vertices)
                matches += std::abs(dot(n, moved(v) - plane.a)) <= tolerance;
            const float score = 3.f * matches + alignment;
            if (score > best) {
                best = score;
                donor = i;
            }
        }
        const auto& face = source.faces[donor];
        if(lockUv) {
            std::array<QVector3D,3> old{plane.a,plane.b,plane.c};
            bool changed=false;
            for (auto& pos : old) {
                for (auto corner : corners) {
                    const auto dest = moved(corner);
                    if (dest != corner && near(dest,pos)) { pos = corner; changed = true; break; }
                }
            }
            if(changed) {
                auto mapped=lockedFace(doc,face,solid.faces[donor],plane,old);
                if(!mapped) return mapped.error();
                lines[donor]<<mapped.value();
                continue;
            }
        }
        lines[donor] << (unchanged ? doc.view(face.span).toByteArray()
                                   : projectedFaceLine(doc, face, plane));
    }
    return rewrite(doc, source, lines);
}
} // namespace
Result<bool> BrushReshape::commitVertexTranslation(MapDraft& draft, const BrushScene& scene, const BrushKeys& moving,
                                                   QVector3D delta, bool strict, bool weld, bool lockUv,
                                                   bool mergeCoplanar, BrushScene& prepared,
                                                   const std::atomic_bool* cancelled) {
    const auto obsolete = [cancelled] { return cancelled && cancelled->load(std::memory_order_relaxed); };
    if (obsolete()) return false;
    const auto& doc = draft.document();
    if (moving.size()<512 || delta.isNull() || scene.omitted || doc.region()!=MapRegion::Known ||
        doc.entities().isEmpty()) return false;
    const auto& world = doc.entities().first();
    const auto count = world.brushes.size();
    const auto owner = draft.entityIdAt(0);
    // Only the unfiltered, ordered world prefix can be replaced by blocks.
    // Avoid scanning an entire large world for a small local selection.
    if (moving.size()>count || moving.size()*8<count || scene.brushes.size()<count ||
        draft.firstValue(owner,"classname")!="worldspawn" || !draft.editable(owner) ||
        (!world.pairs.isEmpty() && world.pairs.last().span.end>world.brushes.first().span.begin)) return false;
    QByteArray mask(count,'\0');
    for (const auto& key : moving) {
        if (key.first!=owner || key.second<0 || key.second>=count) return false;
        mask[key.second]=1;
    }
    for (qsizetype i=0;i<count;++i) {
        const auto& b = scene.brushes.at(i);
        if (b.entity!=owner || b.index!=i || !current(draft,b)) return false;
    }
    // Generate exactly the same faces as drag(). Parse each contiguous
    // run once and keep its verified meshes for the first committed frame.
    QList<SceneBrush> output(count);
    auto* meshes = output.data();
    std::array<std::optional<MapDocument>,8> blocks;
    const auto ready = prepareBrushBatch(count,[&](qsizetype begin,qsizetype end,int slice) -> Result<bool> {
        QByteArray bytes("{");
        bytes.reserve(world.brushes[end-1].span.end-world.brushes[begin].span.begin+2);
        for (auto i=begin;i<end;++i) {
            if ((i&15)==0 && obsolete()) return false;
            const auto& brush = world.brushes.at(i);
            if (i) bytes.append(doc.view({world.brushes.at(i-1).span.end,brush.span.begin}));
            if (!mask.at(i)) {
                bytes.append(doc.view(brush.span));
                continue;
            }
            const auto& solid = scene.brushes.at(i);
            const auto text = reshapeCorners(doc,brush,solid,brushCorners(solid),
                [delta](QVector3D p) { return p+delta; },strict,weld,lockUv,mergeCoplanar);
            if (!text) return text.error();
            bytes.append(text.value());
            if (bytes.size()>=maxMapBytes) return invalid(uiText("几何结果超出 MAP 大小限制。"));
        }
        if (obsolete()) return false;
        const auto part = MapDocument::parse(bytes.append('}'));
        if (!part || part.value().region()!=MapRegion::Known || part.value().entities().size()!=1 ||
            part.value().entities().first().brushes.size()!=end-begin)
            return invalid(uiText("固体无法存为 MAP。"));
        SurfaceNames names;
        for (auto i=begin;i<end;++i) {
            if ((i&15)==0 && obsolete()) return false;
            const auto& old = scene.brushes.at(i);
            auto& next = meshes[i];
            if (!mask.at(i)) {
                next = old;
                continue;
            }
            next.entity = owner;
            next.index = int(i);
            next.renderMode = old.renderMode;
            next.renderAmount = old.renderAmount;
            next.renderEffect = old.renderEffect;
            next.lightmapStep = old.lightmapStep;
            const auto& brush = part.value().entities().first().brushes.at(i-begin);
            if (!meshSolid(part.value(),brush,next,{},&names))
                return invalid(uiText("结果无法形成闭合的凸固体。"));
        }
        blocks[slice] = part.value();
        return true;
    });
    if (obsolete()) return false;
    if (!ready) return ready.error();
    QList<MapDocument> parts;
    for (auto& block : blocks)
        if (block) parts.append(std::move(*block));
    const auto joined = joinMapBrushes(doc,std::move(parts),false);
    if (obsolete()) return false;
    if (!joined) return joined.error();
    auto next = draft.current_;
    next.document = joined.value();
    draft.publish(std::move(next),draft.nextId_,"reshape_selection");
    for (auto& b : output) b.sourceDigest = draft.document().sha256();
    prepared = buildWithWorld(draft,std::move(output));
    return true;
}

Result<BrushReshape> BrushReshape::drag(const MapDraft& draft, const SceneBrush& solid,
                                        const QList<QVector3D>& handles, QVector3D delta,bool strict,bool weld,bool lockUv,bool mergeCoplanar) {
    if (!current(draft, solid))
        return invalid(uiText("请选择当前草稿中的固体。"));
    if (handles.isEmpty() || delta.isNull())
        return invalid(uiText("请拖动顶点到另一个网格位置。"));
    auto corners = brushCorners(solid);
    for (auto h : handles)
        if (!contains(corners, h))
            return invalid(uiText("顶点已改变，请重新选择。"));
    const auto bytes = reshapeCorners(draft.document(), sourceBrush(draft,solid), solid, corners,
        [&](QVector3D p) { return contains(handles,p) ? p+delta : p; }, strict, weld, lockUv, mergeCoplanar);
    if (!bytes) return bytes.error();
    return prepare(draft, solid.entity, solid.index, {bytes.value()},false,true);
}
Result<BrushReshape> BrushReshape::flattenBase(const MapDraft& draft, const BrushScene& scene,
                                               const BrushKeys& keys, bool lockUv) {
    float ground = std::numeric_limits<float>::infinity();
    for (const auto& b : scene.brushes)
        if (keys.contains({b.entity, b.index})) ground = std::min(ground, b.low.z());
    return stageSelection(draft, scene, keys, [&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        QList<QVector3D> bottom;
        for (const auto& f : b.faces) {
            if (f.inward.z() <= 1e-5f) continue;
            for (const auto p : f.vertices)
                if (p.z() > ground + tolerance && !contains(bottom, p)) bottom.append(p);
        }
        if (bottom.isEmpty()) return std::optional<BrushReshape>{};
        for (const auto& f : b.faces) {
            if (f.inward.z() >= -1e-5f) continue;
            for (const auto p : f.vertices)
                if (contains(bottom, p)) return invalid(uiText("顶面和底面共用待移动的顶点，无法只拉平底面。"));
        }
        const auto moved = [&](QVector3D p) {
            if (contains(bottom, p)) p.setZ(ground);
            return p;
        };
        const auto bytes = reshapeCorners(draft.document(), sourceBrush(draft, b), b, brushCorners(b),
                                          moved, true, false, lockUv, true);
        if (!bytes) return bytes.error();
        auto plan = prepare(draft, b.entity, b.index, {bytes.value()});
        if (!plan) return plan.error();
        return std::optional{std::move(plan.value())};
    });
}
Result<QList<DockProfile>> BrushReshape::dockCandidates(const MapDraft& draft, const BrushScene& scene,
                                                       const BrushKeys& keys, const BrushKeys& fixed,
                                                       int hiddenGroups) {
    if (keys.isEmpty() || fixed.isEmpty() || keys.intersects(fixed))
        return invalid(uiText("先选要变形的组合，再按住 Ctrl 加选固定的组合。"));
    QList<const SceneBrush*> selected, targets;
    QSet<QUuid> movingGroups, fixedGroups;
    for (const auto& b : scene.brushes) {
        const auto key = qMakePair(b.entity, b.index);
        const bool moving = keys.contains(key);
        if (!moving && !fixed.contains(key))
            continue;
        if (!current(draft, b) || (b.displayGroups & hiddenGroups))
            return invalid(uiText("固体已改变，请重新选择。"));
        (moving ? selected : targets).append(&b);
        if (!b.group.isNull())
            (moving ? movingGroups : fixedGroups).insert(b.group);
    }
    if (selected.size() != keys.size() || targets.size() != fixed.size())
        return invalid(uiText("固体已改变，请重新选择。"));
    if (movingGroups.intersects(fixedGroups))
        return invalid(uiText("先选要变形的组合，再按住 Ctrl 加选固定的组合。"));
    return vertexDockProfiles(selected, targets);
}

namespace {
bool hasSlopedTop(const SceneBrush& brush) {
    return std::any_of(brush.faces.cbegin(), brush.faces.cend(), [](const auto& face) {
        return face.inward.z() < -.001f && face.inward.z() > -.99999f;
    });
}
QByteArray markBuriedDockFaces(QByteArray bytes, const SceneBrush& moving,
                               const QList<const SceneBrush*>& fixed, const QList<QVector3D>& movedCorners) {
    const auto parsed = MapDocument::parse("{\n" + bytes + "\n}");
    if (!parsed || parsed.value().entities().size() != 1 ||
        parsed.value().entities().first().brushes.size() != 1)
        return bytes;
    const auto& original = parsed.value().entities().first().brushes.first();
    SceneBrush piece{moving.entity, moving.index};
    if (!SceneBrush::mesh(parsed.value(), original, piece) || !isOpaqueJointBrush(piece))
        return bytes;
    const bool slope = hasSlopedTop(piece);
    for (qsizetype side = piece.faces.size(); side-- > 0;) {
        const auto& face = piece.faces[side];
        if (face.texture.compare("SOLIDHINT", Qt::CaseInsensitive) == 0 ||
            std::none_of(face.vertices.cbegin(), face.vertices.cend(),
                         [&](auto p) { return contains(movedCorners, p); }))
            continue;
        const bool buried = std::any_of(fixed.cbegin(), fixed.cend(), [&](const SceneBrush* target) {
            return target->entity == piece.entity && (slope || hasSlopedTop(*target)) && jointCoversFace(face, *target);
        });
        if (buried) {
            const auto texture = original.faces[side].texture;
            bytes.replace(texture.begin - 2, texture.end - texture.begin, "SOLIDHINT");
        }
    }
    return bytes;
}
} // namespace

Result<BrushReshape> BrushReshape::dockVertexRow(const MapDraft& draft, const BrushScene& scene,
                                                const BrushKeys& keys, const BrushKeys& fixed,
                                                int hiddenGroups, bool lockUv, std::optional<qsizetype> candidate,
                                                bool solidHint) {
    const auto profiles = dockCandidates(draft, scene, keys, fixed, hiddenGroups);
    if (!profiles)
        return profiles.error();
    if ((!candidate && profiles.value().size() != 1) ||
        (candidate && (*candidate < 0 || *candidate >= profiles.value().size())))
        return invalid(uiText("请选择要对接的候选边。"));
    const auto& row = profiles.value()[candidate.value_or(0)];
    auto moved = [&](QVector3D p) { return row.destination(p); };
    QList<const SceneBrush*> solidTargets;
    if (solidHint)
        for (const auto& target : scene.brushes)
            if (fixed.contains({target.entity, target.index}) &&
                draft.firstValue(target.entity, "classname").compare("worldspawn", Qt::CaseInsensitive) == 0 &&
                isOpaqueJointBrush(target))
                solidTargets.append(&target);
    int pieceCount = 0;
    return stageSelection(draft, scene, keys, [&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        const auto corners = brushCorners(b);
        double first = std::numeric_limits<double>::infinity(), last = -first;
        bool touches = false;
        for (auto p : corners) {
            const double u = dot(p, row.along);
            first = std::min(first, u);
            last = std::max(last, u);
            touches |= !near(p, moved(p));
        }
        QList<double> cuts;
        for (const auto& station : row.stations) {
            if (station.distance <= first + tolerance || station.distance >= last - tolerance)
                continue;
            auto inside = [&](QVector3D p) {
                return std::all_of(b.faces.cbegin(), b.faces.cend(),
                                   [&](const auto& f) { return dot(p, f.inward) >= f.distance - tolerance; });
            };
            if (touches || inside(station.top) || inside(station.bottom))
                cuts.append(station.distance);
        }
        if (!touches && cuts.isEmpty())
            return std::optional<BrushReshape>{};
        pieceCount += int(cuts.size()) + 1;
        if (pieceCount > 8192)
            return invalid(uiText("本次接缝分块过多，请分段操作。"));
        Fragment rest{draft.document(), sourceBrush(draft, b), b};
        QList<QByteArray> pieces;
        bool changed = false;
        for (qsizetype i = 0; i <= cuts.size(); ++i) {
            Fragment piece = rest;
            if (i < cuts.size() && !splitAtStation(rest, piece, row.along, cuts[i]))
                return invalid(uiText("接缝切面太薄，无法生成闭合固体。"));
            const auto vertices = brushCorners(piece.mesh);
            if (std::none_of(vertices.cbegin(), vertices.cend(), [&](auto p) { return !near(p, moved(p)); })) {
                pieces.append(piece.doc.view(piece.brush.span).toByteArray());
                continue;
            }
            const auto bytes =
                reshapeCorners(piece.doc, piece.brush, piece.mesh, vertices, moved, true, false, lockUv, true);
            if (!bytes)
                return bytes.error();
            changed = true;
            QList<QVector3D> movedCorners;
            if (!solidTargets.isEmpty())
                for (auto vertex : vertices)
                    if (!near(vertex, moved(vertex))) movedCorners.append(moved(vertex));
            pieces.append(movedCorners.isEmpty() ? bytes.value()
                                                 : markBuriedDockFaces(bytes.value(), b, solidTargets, movedCorners));
        }
        if (!changed)
            return std::optional<BrushReshape>{};
        auto plan = prepare(draft, b.entity, b.index, pieces);
        if (!plan)
            return plan.error();
        return std::optional{std::move(plan.value())};
    });
}
} // namespace gams
