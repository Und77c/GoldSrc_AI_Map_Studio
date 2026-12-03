#include "ui_language.h"
#include "brush_rotation.h"
#include <QList>
#include <cmath>
#include <numbers>

namespace gams {
namespace {
constexpr double radians = std::numbers::pi / 180.0;
double snap(double value) {
    const auto nearest = std::round(value);
    return std::abs(value - nearest) < 1e-13 ? nearest : value;
}
} // namespace
BrushRotation BrushRotation::plane(int h, int v, double degrees) {
    BrushRotation m;
    const double a = std::remainder(degrees, 360.0) * radians;
    const double cs = snap(std::cos(a)), sn = snap(std::sin(a));
    m.columns[h][h] = m.columns[v][v] = cs;
    m.columns[h][v] = sn;
    m.columns[v][h] = -sn;
    return m;
}
BrushRotation BrushRotation::mirror(int axis) {
    BrushRotation m;
    m.columns[axis][axis] = -1;
    m.reflected = true;
    return m;
}
BrushRotation BrushRotation::xyz(QVector3D degrees) {
    return plane(1, 2, degrees.x()).followedBy(plane(2, 0, degrees.y())).followedBy(plane(0, 1, degrees.z()));
}
BrushRotation::Vec BrushRotation::apply(Vec v) const {
    Vec out{};
    for (int i = 0; i < 3; ++i)
        out[i] = columns[0][i] * v[0] + columns[1][i] * v[1] + columns[2][i] * v[2];
    return out;
}
BrushRotation BrushRotation::followedBy(const BrushRotation& next) const {
    BrushRotation out;
    out.reflected = reflected != next.reflected;
    for (int i = 0; i < 3; ++i) {
        out.columns[i] = next.apply(columns[i]);
        for (auto& n : out.columns[i])
            n = snap(n);
    }
    return out;
}
bool BrushRotation::isIdentity() const { return columns == BrushRotation{}.columns; }
BrushRotation::Vec BrushRotation::entityAngles() const {
    const auto& forward = columns[0];
    const double horizontal = std::hypot(forward[0], forward[1]);
    const double pitch = std::atan2(-forward[2], horizontal);
    const double yaw =
        horizontal > 1e-10 ? std::atan2(forward[1], forward[0]) : std::atan2(-columns[1][0], columns[1][1]);
    const double roll = horizontal > 1e-10 ? std::atan2(columns[1][2], columns[2][2]) : 0.0;
    return {pitch / radians, yaw / radians, roll / radians};
}
BrushRotation::Vec BrushLinearTransform::vector(BrushRotation::Vec v) const {
    for (int axis = 0; axis < 3; ++axis)
        v[axis] *= scale[axis];
    v[shear.movedAxis] += shear.factor * v[shear.alongAxis];
    return rotation.apply(v);
}
BrushRotation::Vec BrushLinearTransform::normal(BrushRotation::Vec v) const {
    for (int axis = 0; axis < 3; ++axis)
        v[axis] /= scale[axis];
    // Plane normals and texture gradients follow the inverse transpose.
    v[shear.alongAxis] -= shear.factor * v[shear.movedAxis];
    return rotation.apply(v);
}
bool BrushLinearTransform::reversesWinding() const {
    bool reversed = rotation.reversesWinding();
    for (int axis = 0; axis < 3; ++axis)
        if (scale[axis] < 0)
            reversed = !reversed;
    return reversed;
}
Result<BrushRotation::Vec> parseMapVector(QByteArrayView original) {
    const auto fields = original.toByteArray().simplified().split(' ');
    if (fields.size() != 3)
        return Error{"brush.transform", uiText("实体坐标或角度需要三个数字。"), "MAP"};
    BrushRotation::Vec result{};
    for (int i = 0; i < 3; ++i) {
        bool ok;
        result[i] = fields[i].toDouble(&ok);
        if (!ok || !std::isfinite(result[i]))
            return Error{"brush.transform", uiText("实体坐标或角度无效。"), "MAP"};
    }
    return result;
}
QByteArray mapVectorBytes(const BrushRotation::Vec& v) {
    return QByteArray::number(v[0], 'g', 17) + ' ' + QByteArray::number(v[1], 'g', 17) + ' ' +
           QByteArray::number(v[2], 'g', 17);
}
Result<QByteArray> movedOrigin(QByteArrayView original, QVector3D delta, const BrushLinearTransform& linear,
                               QVector3D pivot) {
    auto value = parseMapVector(original);
    if (!value)
        return value.error();
    auto v = value.value();
    if (!linear.isIdentity()) {
        for (int i = 0; i < 3; ++i)
            v[i] -= pivot[i];
        v = linear.vector(v);
        for (int i = 0; i < 3; ++i)
            v[i] += pivot[i];
    }
    for (int i = 0; i < 3; ++i) {
        v[i] += delta[i];
        if (!std::isfinite(v[i]) || std::abs(v[i]) > 65535)
            return Error{"brush.transform", uiText("实体 origin 超出坐标范围。"), "MAP"};
    }
    return mapVectorBytes(v);
}
} // namespace gams
