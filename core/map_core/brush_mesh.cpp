#include "brush_mesh.h"
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
// Clip one face against the inward half-space of every other MAP plane.
using MeshPoint = std::array<double, 3>;
QList<MeshPoint> clip(const QList<MeshPoint>& polygon, const BrushPolygon& plane) {
    QList<MeshPoint> out;
    auto distance = [&](const MeshPoint& p) {
        return plane.inward.x() * p[0] + plane.inward.y() * p[1] + plane.inward.z() * p[2] - plane.distance;
    };
    if (polygon.isEmpty())
        return out;
    auto a = polygon.last();
    double da = distance(a);
    for (auto b : polygon) {
        double db = distance(b);
        if ((da < -0.00001) != (db < -0.00001)) {
            const double t = std::clamp(da / (da - db), 0., 1.);
            MeshPoint p{};
            for (int i = 0; i < 3; ++i)
                p[i] = a[i] + (b[i] - a[i]) * t;
            out << p;
        }
        if (db >= -0.00001)
            out << b;
        a = b;
        da = db;
    }
    return out;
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
bool meshBrushPlanes(const MapBrush& brush, QList<BrushPolygon>& faces, QVector3D& low, QVector3D& high) {
    if (brush.region != MapRegion::Known || brush.faces.size() < 4 || brush.faces.size() > 128)
        return false;
    faces.clear();
    for (const auto& face : brush.faces) {
        auto vertex = [&](int i) {
            const auto& p = face.points[i];
            return QVector3D(float(p[0]), float(p[1]), float(p[2]));
        };
        auto normal = QVector3D::normal(vertex(0),vertex(1),vertex(2));
        if (normal.isNull() || !std::isfinite(normal.lengthSquared()))
            return false;
        faces.append({normal, QVector3D::dotProduct(normal, vertex(0)), {}});
    }
    low = QVector3D(65536, 65536, 65536);
    high = -low;
    for (auto& face : faces) {
        const auto n = face.inward;
        const double x = n.x(), y = n.y(), z = n.z(), n2 = x * x + y * y + z * z;
        MeshPoint u = std::abs(z) < 0.8 ? MeshPoint{y, -x, 0} : MeshPoint{0, z, -y};
        const auto factor = 131072. / std::hypot(u[0], u[1], u[2]);
        for (auto& component : u)
            component *= factor;
        const MeshPoint v{y * u[2] - z * u[1], z * u[0] - x * u[2], x * u[1] - y * u[0]};
        QList<MeshPoint> vertices;
        for (auto signs : {std::pair{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}) {
            MeshPoint p{};
            for (int i = 0; i < 3; ++i)
                p[i] = n[i] * double(face.distance) / n2 + signs.first * u[i] + signs.second * v[i];
            vertices.append(p);
        }
        for (const auto& other : std::as_const(faces))
            if (&other != &face)
                vertices = clip(vertices, other);
        if (vertices.size() < 3)
            return false;
        for (const auto& p : vertices)
            for (int i = 0; i < 3; ++i) {
                if (!std::isfinite(p[i]) || std::abs(p[i]) > 65535)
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
}
