#pragma once
#include "core/project/result.h"
#include <QByteArray>
#include <QVector3D>
#include <array>

namespace gams {
class BrushRotation {
  public:
    using Vec = std::array<double, 3>;
    static BrushRotation plane(int horizontal, int vertical, double degrees);
    static BrushRotation mirror(int axis);
    bool reversesWinding() const { return reflected; }
    static BrushRotation xyz(QVector3D degrees);
    BrushRotation followedBy(const BrushRotation&) const;
    Vec apply(Vec v) const;
    bool isIdentity() const;
    Vec entityAngles() const; // pitch, yaw, roll

  private:
    bool reflected = false;
    std::array<Vec, 3> columns{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
};
// Shift one coordinate in proportion to another, e.g. x' = x + factor * z.
struct BrushShear {
    int movedAxis{}, alongAxis{1};
    double factor{};
};
// Apply world-axis scale, shear, then rotation.
struct BrushLinearTransform {
    BrushRotation rotation;
    QVector3D scale{1, 1, 1};
    BrushShear shear;
    BrushRotation::Vec vector(BrushRotation::Vec) const;
    BrushRotation::Vec normal(BrushRotation::Vec) const;
    bool isIdentity() const { return scale == QVector3D(1, 1, 1) && shear.factor == 0 && rotation.isIdentity(); }
    bool reversesWinding() const;
};
Result<BrushRotation::Vec> parseMapVector(QByteArrayView);
QByteArray mapVectorBytes(const BrushRotation::Vec&);
Result<QByteArray> movedOrigin(QByteArrayView original, QVector3D delta,
                               const BrushLinearTransform& linear = {}, QVector3D pivot = {});
} // namespace gams
