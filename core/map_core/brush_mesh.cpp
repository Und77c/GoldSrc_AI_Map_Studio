#include "brush_mesh.h"
#include <QtMath>
#include <QVarLengthArray>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

namespace gams {
void BrushSurface::setTextureMapping(const MapFace& face) {
    const auto uv = textureVectors(face, inward);
    for (int i = 0; i < 3; ++i) {
        u[i] = float(uv[0][i]);
        v[i] = float(uv[1][i]);
    }
    shift = {face.shift[0], face.shift[1]};
}
int textureDisplayGroup(const QString& name) {
    // These comparisons also run on every visible transparent face.
    const QStringView key(name);
    if (key == u"NODRAW" || key == u"NULL" || key == u"SOLIDHINT") return NoDrawGroup;
    if (key == u"HINT" || key == u"SKIP") return HintGroup;
    if (key == u"CLIP" || key == u"PLAYERCLIP" || key == u"MONSTERCLIP") return ClipGroup;
    if (key == u"AAATRIGGER" || key == u"TRIGGER") return TriggerGroup;
    return 0;
}

namespace {
// Clip one face against the inward half-space of every other MAP plane.
using MeshPoint = std::array<double, 3>;
// Most faces have four vertices. Reuse two small buffers across all cuts,
// with automatic growth for complex faces.
using Polygon = QVarLengthArray<MeshPoint, 12>;
template<class Plane>
void clip(const Polygon& polygon, const Plane& plane, double epsilon, Polygon& out) {
    out.clear();
    auto distance = [&](const MeshPoint& p) {
        return plane.inward[0] * p[0] + plane.inward[1] * p[1] + plane.inward[2] * p[2] - plane.distance;
    };
    if (polygon.isEmpty())
        return;
    auto a = polygon.last();
    double da = distance(a);
    for (auto b : polygon) {
        double db = distance(b);
        if ((da < -epsilon) != (db < -epsilon)) {
            const double t = std::clamp(da / (da - db), 0., 1.);
            MeshPoint p{};
            for (int i = 0; i < 3; ++i)
                p[i] = a[i] + (b[i] - a[i]) * t;
            out.append(p);
        }
        if (db >= -epsilon)
            out.append(b);
        a = b;
        da = db;
    }
}
template<class Plane>
Polygon faceVertices(const Plane& face, const QList<Plane>& planes, double radius, double epsilon) {
    const auto n = face.inward;
    const double x = n[0], y = n[1], z = n[2], n2 = x * x + y * y + z * z;
    MeshPoint u = std::abs(z) < 0.8 ? MeshPoint{y, -x, 0} : MeshPoint{0, z, -y};
    const auto factor = radius / std::hypot(u[0], u[1], u[2]);
    for (auto& component : u) component *= factor;
    const MeshPoint v{y * u[2] - z * u[1], z * u[0] - x * u[2], x * u[1] - y * u[0]};
    Polygon vertices, scratch;
    for (auto signs : {std::pair{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}) {
        MeshPoint p{};
        for (int i = 0; i < 3; ++i)
            p[i] = n[i] * double(face.distance) / n2 + signs.first * u[i] + signs.second * v[i];
        vertices.append(p);
    }
    auto* current = &vertices;
    auto* next = &scratch;
    for (const auto& other : planes) {
        if (&other == &face) continue;
        clip(*current, other, epsilon, *next);
        std::swap(current,next);
        if (current->isEmpty()) break;
    }
    return std::move(*current);
}
MeshPoint difference(const MeshPoint& a, const MeshPoint& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
MeshPoint cross(const MeshPoint& a, const MeshPoint& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
} // namespace
std::array<QVector3D, 2> classicTextureBasis(QVector3D n) {
    if (std::abs(n.z()) >= std::max(std::abs(n.x()), std::abs(n.y())))
        return {QVector3D(1, 0, 0), QVector3D(0, -1, 0)};
    return {std::abs(n.x()) > std::abs(n.y()) ? QVector3D(0, 1, 0) : QVector3D(1, 0, 0), QVector3D(0, 0, -1)};
}
std::array<std::array<double, 3>, 2> textureVectors(const MapFace& face, QVector3D normal) {
    auto axes = face.axes;
    if (face.projection == MapProjection::Classic) {
        const auto basis = classicTextureBasis(normal);
        const auto radians = qDegreesToRadians(face.rotation);
        const double sine = std::sin(radians), cosine = std::cos(radians);
        for (int i = 0; i < 3; ++i) {
            axes[0][i] = cosine * basis[0][i] - sine * basis[1][i];
            axes[1][i] = sine * basis[0][i] + cosine * basis[1][i];
        }
    }
    for (int k = 0; k < 2; ++k)
        for (auto& component : axes[k])
            component /= face.scale[k] == 0 ? 1 : face.scale[k];
    return axes;
}
bool meshBspCell(QList<BrushPolygon>& planes, QVector3D& low, QVector3D& high) {
    if (planes.size() < 4 || planes.size() > 64) return false;
    for (const auto& plane : std::as_const(planes))
        if (!std::isfinite(plane.distance) || !std::isfinite(plane.inward.lengthSquared()) ||
            std::abs(plane.inward.lengthSquared() - 1.f) > .00001f) return false;
    QList<BrushPolygon> faces;
    low = QVector3D(65536, 65536, 65536);
    high = -low;
    for (const auto& plane : std::as_const(planes)) {
        BrushPolygon face{plane.inward, plane.distance, {}};
        const auto vertices = faceVertices(plane, planes, 131072., .00001);
        for (const auto& p : vertices) {
            QVector3D vertex;
            for (int i = 0; i < 3; ++i) {
                if (!std::isfinite(p[i]) || std::abs(p[i]) > 32768.0005) return false;
                // Snap BSP roundoff close to integer grid corners.
                const auto grid = std::round(p[i]);
                vertex[i] = float(std::abs(p[i] - grid) < .0005 ? grid : p[i]);
            }
            if (face.vertices.isEmpty() || (face.vertices.last() - vertex).lengthSquared() > 1e-8f)
                face.vertices.append(vertex);
        }
        if (face.vertices.size() > 1 &&
            (face.vertices.first() - face.vertices.last()).lengthSquared() < 1e-8f)
            face.vertices.removeLast();
        if (face.vertices.size() < 3) continue;
        for (const auto& p : face.vertices)
            for (int i = 0; i < 3; ++i) {
                low[i] = std::min(low[i], p[i]);
                high[i] = std::max(high[i], p[i]);
            }
        faces.append(std::move(face));
    }
    if (faces.size() < 4) return false;
    planes = std::move(faces);
    return true;
}

// For an integer box the face winding and first vertex depend only on
// the order of the six clipping planes. Learn that order on a unit box.
// Keep one pattern per worker, never vertices from the previous document.
static bool meshGridBox(QList<BrushPolygon>& faces,QVector3D& low,QVector3D& high) {
    unsigned mask=0,order=0;
    QVector3D lo,hi;
    for (const auto& f : std::as_const(faces)) {
        if (std::trunc(f.distance)!=f.distance) return false;
        int side=-1;
        for (int axis=0;axis<3;++axis) {
            const auto n=f.inward[axis];
            if (!n) continue;
            if (side!=-1 || std::abs(n)!=1.f) return false;
            side=2*axis+(n<0);
            if (n>0) lo[axis]=f.distance;
            else hi[axis]=-f.distance;
        }
        if (side<0) return false;
        mask|=1u<<side;
        order=(order<<3)|unsigned(side);
    }
    if (mask!=63 || lo.x()>=hi.x() || lo.y()>=hi.y() || lo.z()>=hi.z()) return false;
    struct Pattern { unsigned order{}; int corner[6][4]{}; };
    thread_local Pattern pattern;
    if (order!=pattern.order) {
        auto unit=faces;
        for (auto& face : unit) face.distance=-1.f;
        for (int i=0;i<6;++i) {
            const auto points=faceVertices(unit.at(i),unit,4.,.00001);
            if (points.size()!=4) return false;
            for (int j=0;j<4;++j) {
                const auto& p=points[j];
                pattern.corner[i][j]=(p[0]>0) | ((p[1]>0)<<1) | ((p[2]>0)<<2);
            }
        }
        pattern.order=order;
    }
    low=lo;
    high=hi;
    for (int i=0;i<6;++i) {
        auto& vertices=faces[i].vertices;
        vertices.reserve(4);
        for (auto bits : pattern.corner[i])
            vertices.append(QVector3D(bits&1 ? hi.x() : lo.x(),bits&2 ? hi.y() : lo.y(),bits&4 ? hi.z() : lo.z()));
    }
    return true;
}

bool meshBrushPlanes(const MapBrush& brush, QList<BrushPolygon>& faces, QVector3D& low, QVector3D& high) {
    if (brush.region != MapRegion::Known || brush.faces.size() < 4 || brush.faces.size() > 128)
        return false;
    faces.clear();
    faces.reserve(brush.faces.size());
    double radius = 131072.;
    for (const auto& face : brush.faces) {
        for (const auto& p : face.points)
            for (double coordinate : p)
                radius = std::max(radius, 4 * std::abs(coordinate));
        auto vertex = [&](int i) {
            const auto& p = face.points[i];
            return QVector3D(float(p[0]), float(p[1]), float(p[2]));
        };
        auto normal = QVector3D::normal(vertex(0),vertex(1),vertex(2));
        if (normal.isNull() || !std::isfinite(normal.lengthSquared()))
            return false;
        const float distance = QVector3D::dotProduct(normal, vertex(0));
        if (!std::isfinite(distance)) return false;
        faces.append({normal, distance, {}});
    }
    if (faces.size()==6 && radius==131072. && meshGridBox(faces,low,high)) return true;
    constexpr auto limit = std::numeric_limits<float>::max();
    low = QVector3D(limit, limit, limit);
    high = -low;
    bool checkedClosure = false;
    for (auto& face : faces) {
        auto vertices = faceVertices(face, faces, radius, 0.00001);
        // An artificial edge of the starting square is at least radius from the
        // origin. Plane points need not be corners, so retry a closed brush.
        while (std::any_of(vertices.begin(), vertices.end(), [radius](const MeshPoint& p) {
            return std::max({std::abs(p[0]), std::abs(p[1]), std::abs(p[2])}) >= radius * .5;
        })) {
            if (radius > limit || (!checkedClosure && hasUnboundedBrushInterior(brush))) return false;
            checkedClosure = true;
            radius *= 2;
            vertices = faceVertices(face, faces, radius, 0.00001);
        }
        if (vertices.size() < 3)
            return false;
        face.vertices.reserve(vertices.size());
        for (const auto& p : vertices)
            for (int i = 0; i < 3; ++i) {
                if (!std::isfinite(p[i]) || std::abs(p[i]) > limit)
                    return false;
                low[i] = std::min(low[i], float(p[i]));
                high[i] = std::max(high[i], float(p[i]));
            }
        for (const auto& p : vertices) {
            QVector3D vtx{float(p[0]), float(p[1]), float(p[2])};
            if (face.vertices.isEmpty() || (vtx - face.vertices.last()).lengthSquared() > 1e-9f)
                face.vertices.append(vtx);
        }
        if (face.vertices.size() > 1 && (face.vertices.first() - face.vertices.last()).lengthSquared() < 1e-9f)
            face.vertices.removeLast();
        if (face.vertices.size() < 3)
            return false;
    }
    return true;
}

namespace {
struct BrushPlane {
    MeshPoint inward;
    double distance;
};

enum class PlaneScale { UnitLength, PowerOfTwo };

QList<BrushPlane> localBrushPlanes(const MapBrush& brush, PlaneScale scale, double* extent = nullptr) {
    QList<BrushPlane> planes;
    if (brush.region != MapRegion::Known || brush.faces.isEmpty()) return planes;
    const auto origin = brush.faces.front().points[0];
    for (const auto& face : brush.faces) {
        const auto& p = face.points;
        auto n = cross(difference(p[1], p[0]), difference(p[2], p[0]));
        const double length = std::hypot(n[0], n[1], n[2]);
        if (!(length > 0) || !std::isfinite(length)) return {};
        if (scale == PlaneScale::UnitLength) {
            for (double& v : n) v /= length;
        } else {
            // Preserve the ratios of MAP plane coefficients during elimination.
            const int exponent = std::ilogb(std::max({std::abs(n[0]), std::abs(n[1]), std::abs(n[2])}));
            for (double& v : n) v = std::scalbn(v, -exponent);
        }
        const auto local = difference(p[0], origin);
        const double distance = std::inner_product(n.begin(), n.end(), local.begin(), 0.0);
        if (!std::isfinite(distance)) return {};
        planes.append({n, distance});
        if (extent)
            for (double v : local) *extent = std::max(*extent, std::abs(v));
    }
    return planes;
}

// For t tending to positive infinity, compare (slope*t + offset) / denominator.
// With equal slopes the offsets decide whether a strip has positive width.
struct LinearBound { double slope, offset, denominator; };
bool belowAtInfinity(const LinearBound& a, const LinearBound& b) {
    const double left = a.slope * b.denominator, right = b.slope * a.denominator;
    if (left != right) return left < right;
    return a.offset * b.denominator < b.offset * a.denominator;
}

bool openAlongAxis(const QList<BrushPlane>& planes, int axis, double sign) {
    const int x = (axis + 1) % 3, y = (axis + 2) % 3;
    std::optional<LinearBound> lower, upper;
    // Each projected constraint is a*y + b*t > c, where t = sign * position[axis].
    auto constrain = [&](double a, double b, double c) {
        b *= sign;
        if (a == 0) return b > 0 || (b == 0 && c < 0);
        if (a > 0) {
            const LinearBound bound{-b, c, a};
            if (!lower || belowAtInfinity(*lower, bound)) lower = bound;
        } else {
            const LinearBound bound{b, -c, -a};
            if (!upper || belowAtInfinity(bound, *upper)) upper = bound;
        }
        return !lower || !upper || belowAtInfinity(*lower, *upper);
    };
    // Eliminate x: every lower bound on x must be strictly below every upper
    // bound. If there is only one kind, x can always be chosen to satisfy it.
    for (const auto& p : planes) {
        const double px = p.inward[x];
        if (px == 0 && !constrain(p.inward[y], p.inward[axis], p.distance)) return false;
        if (px <= 0) continue;
        for (const auto& q : planes) {
            const double weight = -q.inward[x];
            if (weight <= 0) continue;
            if (!constrain(weight * p.inward[y] + px * q.inward[y],
                           weight * p.inward[axis] + px * q.inward[axis],
                           weight * p.distance + px * q.distance)) return false;
        }
    }
    return true;
}
} // namespace

bool hasUnboundedBrushInterior(const MapBrush& brush) {
    const auto planes = localBrushPlanes(brush, PlaneScale::PowerOfTwo);
    if (planes.isEmpty()) return false;
    for (int axis = 0; axis < 3; ++axis)
        if (openAlongAxis(planes, axis, 1) || openAlongAxis(planes, axis, -1)) return true;
    return false;
}

namespace {
struct ConvexCell {
    QList<BrushPlane> planes;
    QList<MeshPoint> vertices;
};

struct LocalMesh {
    QList<BrushPlane> planes;
    QList<Polygon> faces;
};

std::optional<double> measureBrush(const MapBrush& brush, ConvexCell* cell, LocalMesh* mesh = nullptr) {
    if (brush.faces.size() < 4) return {};
    double extent = 1;
    const auto planes = localBrushPlanes(brush, PlaneScale::UnitLength, &extent);
    if (planes.isEmpty()) return {};
    // Plane definition points need not be corners. Expand until no seed edge can contribute.
    const double maxRadius = std::max(524288., 4 * extent);
    for (double radius = std::min(4 * extent, maxRadius); ; radius = std::min(2 * radius, maxRadius)) {
        if (cell) cell->vertices.clear();
        if (mesh) mesh->faces.clear();
        std::optional<MeshPoint> corner;
        double sixVolume = 0;
        bool clippedBySeed = false;
        for (const auto& plane : std::as_const(planes)) {
            auto polygon = faceVertices(plane, planes, radius, 0.);
            if (polygon.size() < 3) {
                clippedBySeed = true;
                break;
            }
            for (const auto& p : polygon) {
                // A point on a seed edge is at least radius away from the local origin.
                if (std::hypot(p[0], p[1], p[2]) >= radius * 0.99) clippedBySeed = true;
            }
            if (clippedBySeed) break;
            if (cell) {
                const auto& origin = brush.faces.front().points[0];
                for (const auto& p : polygon)
                    cell->vertices.append(MeshPoint{p[0]+origin[0], p[1]+origin[1], p[2]+origin[2]});
            }
            if (!corner) corner = polygon.first();
            const auto a = difference(polygon.first(), *corner);
            for (qsizetype j = 1; j + 1 < polygon.size(); ++j) {
                const auto area = cross(difference(polygon[j], polygon.first()),
                                        difference(polygon[j + 1], polygon.first()));
                sixVolume += std::inner_product(a.begin(), a.end(), area.begin(), 0.0);
            }
            if (mesh) mesh->faces.append(std::move(polygon));
        }
        if (!clippedBySeed) {
            if (mesh) mesh->planes = planes;
            if (cell) {
                const auto& origin = brush.faces.front().points[0];
                cell->planes = planes;
                for (auto& plane : cell->planes)
                    plane.distance += std::inner_product(origin.begin(), origin.end(), plane.inward.begin(), 0.);
            }
            const double volume = std::abs(sixVolume) / 6;
            if (volume > 0 && std::isfinite(volume)) return volume;
            return {};
        }
        if (radius == maxRadius) return {};
    }
}

constexpr double shellEpsilon = 1e-6;
double clearance(const BrushPlane& plane, const MeshPoint& p) {
    return std::inner_product(p.begin(), p.end(), plane.inward.begin(), 0.) - plane.distance;
}

std::optional<double> shellCell(const MapBrush& brush, ConvexCell& cell) {
    const auto volume = measureBrush(brush, &cell);
    if (!volume) return {};
    // A repeated face contributes twice to the volume integral.
    for (int i = 0; i < cell.planes.size(); ++i) {
        const auto& a = cell.planes[i];
        for (int j = 0; j < i; ++j) {
            const auto& b = cell.planes[j];
            const auto delta = difference(a.inward, b.inward);
            if (std::abs(a.distance-b.distance) <= shellEpsilon &&
                std::hypot(delta[0], delta[1], delta[2]) < 1e-10) return {};
        }
    }
    return volume;
}

// Each earlier wall must have a cut plane separating it from every later
// cell. Touching the plane is legal, crossing into the wall is not.
bool separated(const ConvexCell& wall, const ConvexCell& later) {
    return std::any_of(wall.planes.cbegin(), wall.planes.cend(), [&](const auto& plane) {
        return std::all_of(later.vertices.cbegin(), later.vertices.cend(), [&](const auto& p) {
            return clearance(plane, p) <= shellEpsilon;
        });
    });
}

bool matchesSide(const ConvexCell& a, const BrushPlane& side, const ConvexCell& b) {
    for (const auto& p : a.vertices) {
        if (std::abs(clearance(side,p)) > shellEpsilon) continue;
        if (std::none_of(b.vertices.cbegin(), b.vertices.cend(), [&](const auto& q) {
            const auto d = difference(p,q);
            return std::hypot(d[0],d[1],d[2]) <= shellEpsilon;
        })) return false;
    }
    return true;
}
} // namespace

std::optional<double> convexBrushVolume(const MapBrush& brush) {
    return measureBrush(brush, nullptr);
}

namespace {
// Compare original MAP planes in the subject's local coordinates. The float
// display mesh can round both sides of a narrow opening to the same point.
constexpr double contactEpsilon = 1e-8;
bool coveredByNeighbors(const Polygon& face, const BrushPlane& side,
                        const QList<QList<BrushPlane>>& neighbors) {
    QList<Polygon> remaining{face};
    // Bound actual clipping work, not the number of tiles on a wall.
    int budget = 2'000'000;
    for (const auto& planes : neighbors) {
        auto back = std::find_if(planes.cbegin(), planes.cend(), [&](const BrushPlane& p) {
            for (int k=0; k<3; ++k)
                if (std::abs(p.inward[k]+side.inward[k]) > 1e-10) return false;
            return std::all_of(face.begin(), face.end(), [&](const MeshPoint& v) {
                return std::abs(clearance(p,v)) <= contactEpsilon;
            });
        });
        if (back == planes.cend()) continue;

        // Peel off the part outside each half-space. These strips are
        // disjoint, so overlapping tiles cannot hide a hole elsewhere.
        QList<Polygon> next;
        for (auto inside : std::as_const(remaining)) {
            for (const auto& plane : planes) {
                if (&plane == &*back) continue;
                budget -= int(inside.size());
                if (budget < 0) return false;
                if (std::all_of(inside.cbegin(), inside.cend(), [&](const MeshPoint& p) {
                    return clearance(plane,p) >= -contactEpsilon;
                })) continue;
                if (next.size() >= 4096) return false;
                if (std::none_of(inside.cbegin(), inside.cend(), [&](const MeshPoint& p) {
                    return clearance(plane,p) > contactEpsilon;
                })) {
                    next.append(std::move(inside));
                    break;
                }
                BrushPlane reverse = plane;
                for (double& v : reverse.inward) v = -v;
                reverse.distance = -reverse.distance;
                Polygon outside, keep;
                clip(inside, reverse, 0., outside);
                clip(inside, plane, 0., keep);
                if (outside.size()<3 || keep.size()<3) return false;
                next.append(std::move(outside));
                inside = std::move(keep);
            }
        }
        if (next.isEmpty()) return true;
        remaining = std::move(next);
    }
    return false;
}
} // namespace

QList<int> fullyCoveredBrushFaces(const MapBrush& brush, QList<const MapBrush*> neighbors) {
    neighbors.removeIf([&](const MapBrush* other) {
        return !other || other == &brush || other->faces.size()<4 || other->region!=MapRegion::Known;
    });
    if (neighbors.isEmpty()) return {};
    LocalMesh mesh;
    if (!measureBrush(brush, nullptr, &mesh)) return {};
    const auto origin = brush.faces.front().points[0];
    // Process nearby tiles together so shuffled strips do not split the
    // wall into hundreds of isolated patches. The key only affects order.
    std::sort(neighbors.begin(), neighbors.end(), [](const MapBrush* a, const MapBrush* b) {
        return a->faces.front().points[0] < b->faces.front().points[0];
    });
    QList<QList<BrushPlane>> candidates;
    for (const auto* other : std::as_const(neighbors)) {
        auto planes = localBrushPlanes(*other, PlaneScale::UnitLength);
        if (planes.isEmpty()) continue;
        const auto offset = difference(other->faces.front().points[0], origin);
        for (auto& plane : planes)
            plane.distance += std::inner_product(offset.begin(), offset.end(), plane.inward.begin(), 0.);
        candidates.append(std::move(planes));
    }
    QList<int> covered;
    for (int i=0; i<mesh.faces.size(); ++i)
        if (coveredByNeighbors(mesh.faces[i], mesh.planes[i], candidates)) covered.append(i);
    return covered;
}

bool validHollowTerrain(const QMap<int,MapBrush>& columns, QList<QPair<int,int>> perimeter) {
    struct Column {
        int id;
        ConvexCell cell;
        double minX, maxX, minY, maxY;
        QList<int> exposed;
    };
    QList<Column> checked;
    for (auto it = columns.cbegin(); it != columns.cend(); ++it) {
        Column next{it.key(), {}, INFINITY, -INFINITY, INFINITY, -INFINITY, {}};
        if (!shellCell(it.value(),next.cell)) return false;
        for (const auto& p : std::as_const(next.cell.vertices)) {
            next.minX = std::min(next.minX,p[0]);
            next.maxX = std::max(next.maxX,p[0]);
            next.minY = std::min(next.minY,p[1]);
            next.maxY = std::max(next.maxY,p[1]);
        }
        for (int i = 0; i < next.cell.planes.size(); ++i)
            if (std::abs(next.cell.planes[i].inward[2]) < 1e-5) next.exposed.append(i);
        if (next.exposed.size() != 3) return false;
        for (auto& prev : checked) {
            if (prev.maxX < next.minX-shellEpsilon || next.maxX < prev.minX-shellEpsilon ||
                prev.maxY < next.minY-shellEpsilon || next.maxY < prev.minY-shellEpsilon) continue;
            if (!separated(prev.cell,next.cell) && !separated(next.cell,prev.cell)) return false;
            for (int a : std::as_const(prev.exposed)) {
                const auto& side = prev.cell.planes[a];
                if (!matchesSide(prev.cell,side,next.cell)) continue;
                for (int b : std::as_const(next.exposed)) {
                    const auto& back = next.cell.planes[b];
                    if (std::abs(side.distance+back.distance) > shellEpsilon ||
                        std::inner_product(side.inward.begin(),side.inward.end(),back.inward.begin(),0.) > -1+1e-10 ||
                        !matchesSide(next.cell,back,prev.cell)) continue;
                    prev.exposed.removeOne(a);
                    next.exposed.removeOne(b);
                    break;
                }
                break;
            }
        }
        checked.append(std::move(next));
    }
    for (const auto& column : std::as_const(checked))
        for (int face : column.exposed)
            if (!perimeter.removeOne({column.id,face})) return false;
    return perimeter.isEmpty();
}

HollowIssue HollowBoundary::check(const QList<MapBrush>& walls) const {
    ConvexCell envelope;
    const auto volume = shellCell(outer, envelope);
    if (!volume) return HollowIssue::InvalidSolid;
    QList<ConvexCell> checked;
    double filled = 0;
    for (qsizetype k = 0; k < walls.size() + (cavity ? 1 : 0); ++k) {
        const bool inner = k == walls.size();
        ConvexCell cell;
        const auto part = shellCell(inner ? *cavity : walls[k], cell);
        if (!part) return HollowIssue::InvalidSolid;
        for (int i = 0; i < envelope.planes.size(); ++i) {
            const bool exposed = inner && !sharedFaces.contains(i);
            for (const auto& p : std::as_const(cell.vertices)) {
                const double d = clearance(envelope.planes[i], p);
                if (d < -shellEpsilon) return HollowIssue::Outside;
                if (exposed && d <= shellEpsilon) return HollowIssue::Opening;
            }
        }
        for (const auto& wall : std::as_const(checked))
            if (!separated(wall, cell)) return HollowIssue::Overlap;
        filled += *part;
        checked.append(std::move(cell));
    }
    // Containment and separation prevent a protrusion or overlap from
    // cancelling a missing piece in this final conservation check.
    if (std::abs(filled-*volume) > std::max(1e-7, *volume * 1e-10))
        return filled < *volume ? HollowIssue::Opening : HollowIssue::Overlap;
    return HollowIssue::None;
}
}
