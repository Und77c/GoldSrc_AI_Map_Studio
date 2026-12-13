#include "ui_language.h"
#include "surface_mapping.h"
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace {
using Pair = std::array<double, 2>;
struct Extent {
    Pair low, high;
    Extent() {
        low.fill(std::numeric_limits<double>::infinity());
        high.fill(-std::numeric_limits<double>::infinity());
    }
    void include(int axis, double value) {
        low[axis] = std::min(low[axis], value);
        high[axis] = std::max(high[axis], value);
    }
};
Error invalid(QString message) { return {"texture.mapping", std::move(message), "MAP"}; }
} // namespace
SurfaceEdit EditableSurface::edit() const {
    FaceMapping mapping{face.shift, face.scale, face.rotation};
    if (face.projection == MapProjection::Valve220) mapping.axes = face.axes;
    return {key, texture, mapping};
}
void rotateTexture(EditableSurface& s, double angle) {
    if (s.face.projection == MapProjection::Valve220 && angle != s.face.rotation)
        s.face.axes = rotatedTextureAxes(s.face.axes, angle - s.face.rotation);
    s.face.rotation = angle;
}
Result<FaceMapping> projectTextureMapping(FaceMapping mapping, MapProjection format,
                                          const BrushSurface& target, QVector3D anchor) {
    if (!mapping.axes || format == MapProjection::Valve220) return mapping;
    // Classic MAP has one in-plane angle. Keep the U direction and both UVs at the anchor.
    const auto basis = classicTextureBasis(target.inward);
    const auto omitted = QVector3D::crossProduct(basis[0], basis[1]);
    std::array<QVector3D, 2> gradient;
    Pair h{}, v{};
    for (int k = 0; k < 2; ++k) {
        const auto& axis = (*mapping.axes)[k];
        gradient[k] = QVector3D(axis[0], axis[1], axis[2]) / float(mapping.scale[k]);
        const auto planar = gradient[k] - target.inward * (QVector3D::dotProduct(gradient[k], omitted) /
                                                          QVector3D::dotProduct(target.inward, omitted));
        h[k] = QVector3D::dotProduct(planar, basis[0]);
        v[k] = QVector3D::dotProduct(planar, basis[1]);
    }
    const double densityU = std::hypot(h[0], v[0]);
    const double angle = std::atan2(-v[0], h[0]);
    const double densityV = std::sin(angle) * h[1] + std::cos(angle) * v[1];
    if (densityU < 1e-9 || std::abs(densityV) < 1e-9)
        return invalid(uiText("此纹理轴在目标面上重合，经典 MAP 无法保存。"));
    MapFace classic{};
    classic.projection = MapProjection::Classic;
    classic.rotation = qRadiansToDegrees(angle);
    classic.scale = {1. / densityU, 1. / densityV};
    const auto axes = textureVectors(classic, target.inward);
    for (int k = 0; k < 2; ++k) {
        const auto& a = axes[k];
        mapping.shift[k] += QVector3D::dotProduct(anchor, gradient[k] - QVector3D(a[0], a[1], a[2]));
    }
    mapping.rotation = classic.rotation;
    mapping.scale = classic.scale;
    mapping.axes.reset();
    return mapping;
}
Result<bool> orientTexture(EditableSurface& s, bool alongFace) {
    const auto n = s.surface.inward;
    const auto world = classicTextureBasis(n);
    auto axes = world;
    if (alongFace) {
        axes[0] = (world[0] - n * QVector3D::dotProduct(world[0], n)).normalized();
        axes[1] = QVector3D::crossProduct(n, axes[0]).normalized();
        if (QVector3D::dotProduct(axes[1], world[1]) < 0) axes[1] = -axes[1];
    }
    if (s.face.projection == MapProjection::Valve220) {
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < 3; ++i) s.face.axes[k][i] = axes[k][i];
        s.face.rotation = 0;
        return true;
    }
    // On the face, n.p = distance. Eliminate the absent classic coordinate using that identity.
    const auto omitted = QVector3D::crossProduct(world[0], world[1]);
    Pair a{}, b{}, normalPart{}, length{};
    for (int k = 0; k < 2; ++k) {
        normalPart[k] = QVector3D::dotProduct(axes[k], omitted) / QVector3D::dotProduct(n, omitted);
        const auto planar = axes[k] - n * float(normalPart[k]);
        a[k] = QVector3D::dotProduct(planar, world[0]);
        b[k] = QVector3D::dotProduct(planar, world[1]);
        length[k] = std::hypot(a[k], b[k]);
    }
    if (std::abs(a[0]*a[1] + b[0]*b[1]) > 1e-5 * length[0]*length[1])
        return invalid(uiText("经典 MAP 的单一角度无法表示此斜面的投影。请尝试按世界轴对齐。"));
    const auto oldUv = textureVectors(s.face, n);
    const auto anchor = s.surface.vertices.first();
    s.face.rotation = qRadiansToDegrees(std::atan2(-b[0], a[0]));
    for (int k = 0; k < 2; ++k) {
        if (!alongFace) continue;
        const QVector3D old{float(oldUv[k][0]), float(oldUv[k][1]), float(oldUv[k][2])};
        const auto density = (old - n * QVector3D::dotProduct(old, n)).length();
        if (density < 1e-12) return invalid(uiText("无法在此面上计算纹理方向。"));
        const auto apparentScale = std::copysign(1.0 / density, s.face.scale[k]);
        s.face.scale[k] = apparentScale / length[k];
        const auto newAxis = (axes[k] - n * float(normalPart[k])) / float(apparentScale);
        s.face.shift[k] += QVector3D::dotProduct(old - newAxis, anchor);
    }
    return true;
}
Result<bool> justifyTextures(QList<EditableSurface>& faces, TextureJustify op, bool together) {
    auto staged = faces;
    if (together && !staged.isEmpty()) {
        // Give parallel faces a common origin and basis before measuring their combined footprint.
        const auto reference = staged.constFirst().face;
        const auto normal = staged.constFirst().surface.inward;
        for (auto& s : staged) {
            if (s.face.projection != reference.projection ||
                QVector3D::dotProduct(s.surface.inward, normal) < 0.99999f) continue;
            s.face.rotation = reference.rotation;
            s.face.axes = reference.axes;
            s.face.scale = reference.scale;
            s.face.shift = reference.shift;
        }
    }
    QList<Extent> extents;
    Extent combined;
    for (const auto& s : staged) {
        if (s.size.isEmpty()) return invalid(uiText("请先载入含此纹理的 WAD，才能按图像尺寸对齐。"));
        if (!s.face.scale[0] || !s.face.scale[1]) return invalid(uiText("纹理比例不能为零。"));
        Extent bounds;
        auto uv = textureVectors(s.face, s.surface.inward);
        for (const auto& p : s.surface.vertices)
            for (int k = 0; k < 2; ++k) {
                double value = s.face.shift[k];
                for (int i = 0; i < 3; ++i) value += p[i] * uv[k][i];
                value /= k == 0 ? s.size.width() : s.size.height();
                bounds.include(k, value);
                combined.include(k, value);
            }
        if (op == TextureJustify::Fit && (bounds.high[0]-bounds.low[0] < 1e-10 ||
                                           bounds.high[1]-bounds.low[1] < 1e-10))
            return invalid(uiText("该投影没有足够的宽度或高度，请先选择对齐方向。"));
        extents.append(bounds);
    }
    for (int i = 0; i < staged.size(); ++i) {
        auto& s = staged[i];
        const auto& bound = together ? combined : extents[i];
        for (int k = 0; k < 2; ++k) {
            const auto lo = bound.low[k], hi = bound.high[k];
            const int pixels = k == 0 ? s.size.width() : s.size.height();
            if (op == TextureJustify::Fit) {
                s.face.scale[k] *= hi - lo;
                s.face.shift[k] = (s.face.shift[k] - lo * pixels) / (hi - lo);
            } else if (op == TextureJustify::Center)
                s.face.shift[k] += (0.5 - (lo + hi) / 2) * pixels;
            else if (op == (k == 0 ? TextureJustify::Left : TextureJustify::Top))
                s.face.shift[k] -= lo * pixels;
            else if (op == (k == 0 ? TextureJustify::Right : TextureJustify::Bottom))
                s.face.shift[k] += (1 - hi) * pixels;
        }
    }
    faces = std::move(staged);
    return true;
}
} // namespace gams
