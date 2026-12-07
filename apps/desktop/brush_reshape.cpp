#include "ui_language.h"
#include "brush_reshape.h"
#include "selection_curve.h"
#include "road_seam.h"
#include "brush_selection.h"
#include "core/map_core/source.h"
#include "core/map_core/primitive_profile.h"
#include <QMap>
#include <algorithm>
#include <cmath>
#include <limits>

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
QByteArray projectedFaceLine(const MapDocument& doc, const MapFace& face, const Plane& plane) {
    if (face.projection != MapProjection::Valve220)
        return faceLine(doc, face, plane);
    const auto normal = plane.normal();
    const auto axes = textureVectors(face, normal);
    auto vector = [](const auto& axis) { return QVector3D(float(axis[0]), float(axis[1]), float(axis[2])); };
    if (hasStableTextureAxes(normal, vector(axes[0]), vector(axes[1])))
        return faceLine(doc, face, plane);
    const auto basis = classicTextureBasis(normal);
    auto number = [](double value) { return QByteArray::number(value, 'g', 15); };
    auto result = faceMaterial(doc, face, plane);
    for (int i = 0; i < 2; ++i)
        result += " [ " + number(basis[i].x()) + " " + number(basis[i].y()) + " " +
                  number(basis[i].z()) + " " + number(face.shift[i]) + " ]";
    return result + " " + number(face.rotation) + " " + number(face.scale[0]) + " " + number(face.scale[1]);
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
                        const MapFace* material = nullptr) {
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

// nullopt means no volume intersection; an empty replacement means complete containment.
Result<std::optional<QByteArray>> subtractBrush(const MapDraft& draft, const SceneBrush& target,
                                                const SceneBrush& cutter) {
    const auto& doc = draft.document();
    const auto& original = sourceBrush(draft, target);
    const auto& tool = sourceBrush(draft, cutter);
    Fragment rest{doc, original, target};
    QList<QByteArray> outside;
    qsizetype total = 0;
    for (int i = 0; i < cutter.faces.size(); ++i) {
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
                             parallelFace(doc, tool.faces[i], {}, reversed, &material), 0);
        };
        auto piece = half(true);
        if (!target.group.isNull())
            piece.remove(1, piece.indexOf('\n'));
        total += piece.size() + 1;
        if (total > maxMapBytes)
            return invalid(uiText("雕刻结果超出 MAP 大小限制。"));
        outside.append(std::move(piece));
        if (!rest.load(half(false)))
            return invalid(uiText("刀具产生了无法闭合的切面，请调整位置或尺寸。"));
    }
    for (const auto& piece : outside)
        if (!rest.load(piece))
            return invalid(uiText("雕刻后有墙块无法闭合，请调整刀具。"));
    return std::optional<QByteArray>{outside.join('\n')};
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
                                           const QList<QByteArray>& pieces, bool append) {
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
    for (const auto& brush : doc.value().entities().first().brushes) {
        SceneBrush mesh{out.entity_, out.index_ + int(out.pieces_.size())};
        if (!SceneBrush::mesh(doc.value(), brush, mesh, draft.firstValue(entity, "classname")))
            return invalid(uiText("结果无法形成闭合的凸固体。"));
        out.pieces_ << std::move(mesh);
    }
    return out;
}
Result<bool> BrushReshape::commit(MapDraft& draft) const {
    if (draft.documentId() != document_ || draft.revision() != revision_)
        return invalid(uiText("草稿已改变，请重新操作。"));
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
Result<int> BrushReshape::carve(MapDraft& d, const BrushScene& scene, QPair<int, int> key, int hiddenGroups) {
    const auto cutter = std::find_if(scene.brushes.cbegin(), scene.brushes.cend(), [&](const SceneBrush& b) {
        return b.entity == key.first && b.index == key.second;
    });
    if (cutter == scene.brushes.cend() || !current(d, *cutter) || (cutter->displayGroups & hiddenGroups))
        return invalid(uiText("请选择一个可编辑的固体作为刀具。"));

    BrushSelection::Replacements changes;
    QHash<int, int> removedBrushes;
    int hits = 0;
    qsizetype outputSize = 0;
    for (const auto& b : scene.brushes) {
        if (&b == &*cutter || (b.displayGroups & hiddenGroups))
            continue;
        bool overlaps = true;
        for (int axis = 0; axis < 3; ++axis)
            overlaps &= std::min(b.high[axis], cutter->high[axis]) - std::max(b.low[axis], cutter->low[axis]) >
                        tolerance;
        if (!overlaps)
            continue;
        if (!current(d, b))
            return invalid(uiText("草稿已改变，请重新选择刀具。"));
        auto difference = subtractBrush(d, b, *cutter);
        if (!difference)
            return difference.error();
        if (!difference.value())
            continue;
        const auto& bytes = *difference.value();
        outputSize += bytes.size();
        if (outputSize > maxMapBytes)
            return invalid(uiText("雕刻结果超出 MAP 大小限制。"));
        const auto span = sourceBrush(d, b).span;
        changes.insert(span.begin, {span, bytes});
        if (bytes.isEmpty())
            ++removedBrushes[b.entity];
        ++hits;
    }
    if (!hits)
        return 0;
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
    auto result = BrushSelection::commit(d, changes, "carve_brushes", removedOwners);
    if (!result)
        return result.error();
    return hits;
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
    return stageSelection(draft, scene, keys, [&](const SceneBrush& b) -> Result<std::optional<BrushReshape>> {
        QList<QVector3D> local;
        for (auto corner : brushCorners(b))
            if (contains(handles, corner)) local.append(corner);
        if (local.isEmpty()) return std::optional<BrushReshape>{};
        auto shape = drag(draft, b, local, delta,strict,weld,lockUv,mergeCoplanar);
        if (!shape) return shape.error();
        return std::optional{shape.value()};
    });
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
    QList<QByteArray> walls;
    // Peel the floor first. It spans the footprint and becomes the selected piece for F5.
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
    return prepare(draft, solid.entity, solid.index, walls);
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
    return prepare(draft, solid.entity, solid.index, {bytes.value()});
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
