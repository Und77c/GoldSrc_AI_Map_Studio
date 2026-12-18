#include "ui_language.h"
#include "core/map_core/brush_group.h"
#include "brush_stamp.h"
#include "core/map_core/source.h"
#include <cmath>
#include <numbers>

namespace gams {
namespace {
using Vec = std::array<double, 3>;
Error invalid(QString why) { return {"brush.stamp", std::move(why), "MAP"}; }
Vec vector(QVector3D v) { return {v.x(), v.y(), v.z()}; }
double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
QByteArray number(double x) {
    // Grid-aligned planes, axes and offsets dominate a large translation.
    // In this range 'g',17 also prints exact integers without an exponent.
    if (std::abs(x) <= 1.e15 && x == std::trunc(x))
        return QByteArray::number(qint64(x));
    return QByteArray::number(x, 'g', 17);
}
QByteArray xyz(const Vec& v) { return number(v[0]) + ' ' + number(v[1]) + ' ' + number(v[2]); }
MapProjection destinationFormat(const MapDraft& d, int target, MapProjection fallback) {
    auto existing = [&](const MapEntity& e) -> std::optional<MapProjection> {
        for (const auto& brush : e.brushes)
            if (!brush.faces.isEmpty())
                return brush.faces.first().projection;
        return {};
    };
    if (auto f = existing(d.document().entities()[d.rowOfEntity(target)]))
        return *f;
    for (int row = 0; row < d.document().entities().size(); ++row) {
        int id = d.entityIdAt(row);
        if (d.firstValue(id, "classname") != "worldspawn")
            continue;
        if (auto f = existing(d.document().entities()[row]))
            return *f;
        return d.firstValue(id, "mapversion") == "220" ? MapProjection::Valve220 : MapProjection::Classic;
    }
    return fallback;
}
} // namespace
Result<BrushStamp> BrushStamp::read(const QByteArray& raw) {
    if (raw.isEmpty() || raw.size() > maxMapBytes - 4)
        return invalid(uiText("剪贴板固体数据无效。"));
    auto parsed = MapDocument::parse("{\n" + raw + "\n}");
    if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1)
        return invalid(uiText("剪贴板中的 MAP 固体无法读取。"));
    const auto& entity = parsed.value().entities().first();
    if (!entity.pairs.isEmpty() || entity.brushes.size() != 1 ||
        parsed.value().view(entity.brushes.first().span) != raw)
        return invalid(uiText("请复制一个完整的固体。"));
    return fromParsed(parsed.value(), entity.brushes.first());
}
Result<BrushStamp> BrushStamp::fromParsed(const MapDocument& doc, const MapBrush& brush) {
    SceneBrush mesh{};
    if (!SceneBrush::mesh(doc, brush, mesh))
        return invalid(uiText("固体没有闭合。"));
    return BrushStamp(doc, brush, std::move(mesh));
}
Result<BrushStamp> BrushStamp::capture(const MapDraft& d, const SceneBrush& b) {
    const int row = d.rowOfEntity(b.entity);
    if (row < 0 || b.sourceDigest != d.document().sha256() || b.index < 0 ||
        b.index >= d.document().entities()[row].brushes.size())
        return invalid(uiText("请重新选择固体。"));
    return read(d.document().view(d.document().entities()[row].brushes[b.index].span).toByteArray());
}
QByteArray BrushStamp::bytes() const {
    return doc_.view(brush_.span).toByteArray();
}
Result<QByteArray> BrushStamp::transform(QVector3D displacement, const BrushLinearTransform& linear,
                                         std::optional<MapProjection> projection,
                                         std::optional<QVector3D> around, bool fitClassic,bool lockMove,bool lockScale) const {
    const Vec pivot = vector(around.value_or(center())), rotated = linear.vector(pivot);
    Vec offset = vector(displacement);
    for (int axis = 0; axis < 3; ++axis)
        offset[axis] += pivot[axis] - rotated[axis];
    const BrushLinearTransform textureTransform{lockMove ? linear.rotation : BrushRotation{},
                                                 lockScale ? linear.scale : QVector3D(1,1,1),
                                                 lockScale ? linear.shear : BrushShear{}};
    const auto texturePivot=textureTransform.vector(pivot);
    auto textureOffset=vector(lockMove ? displacement : QVector3D{});
    for(int i=0;i<3;++i) textureOffset[i]+=pivot[i]-texturePivot[i];
    if (linear.isIdentity()) {
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(offset[axis]) || mesh_.low[axis] + offset[axis] < -32768.01 ||
                mesh_.high[axis] + offset[axis] > 32768.01)
                return invalid(uiText("结果超出地图编辑范围。"));
    } else {
        for (auto corner : brushCorners(mesh_)) {
            auto q = linear.vector(vector(corner));
            for (int axis = 0; axis < 3; ++axis)
                if (!std::isfinite(q[axis] + offset[axis]) || std::abs(q[axis] + offset[axis]) > 32768.01)
                    return invalid(uiText("结果超出地图编辑范围。"));
        }
    }
    const auto& brush = brush_;
    auto output = bytes();
    for (int i = int(brush.faces.size()) - 1; i >= 0; --i) {
        const auto& face = brush.faces[i];
        const auto& surface = mesh_.faces[i];
        const auto format = projection.value_or(face.projection);
        QByteArray line;
        Vec first{};
        std::array<QVector3D, 3> written;
        for (int j = 0; j < 3; ++j) {
            // A mirror reverses the vertex order. Keep the MAP plane facing into the brush.
            const int source = linear.reversesWinding() && j > 0 ? 3 - j : j;
            auto p = linear.vector(face.points[source]);
            for (int axis = 0; axis < 3; ++axis)
                p[axis] += offset[axis];
            written[j] = QVector3D(p[0], p[1], p[2]);
            if (j == 0)
                first = p;
            line += "( " + xyz(p) + " ) ";
        }
        auto token = face.texture;
        if (doc_.view({token.begin - 1, token.begin}) == "\"") {
            --token.begin;
            ++token.end;
        }
        if((!lockMove || !lockScale) && textureTransform.isIdentity() && textureOffset==Vec{} && format==face.projection) {
            line+=doc_.view({token.begin,face.span.end}).toByteArray();
            output.replace(face.span.begin-brush.span.begin,face.span.end-face.span.begin,line);
            continue;
        }
        line += doc_.view(token).toByteArray();
        Vec normal = linear.normal(vector(surface.inward));
        // Classic MAP chooses its texture basis from the plane as read back. At 45 degrees
        // rounding the written points can decide which of two equally large axes wins.
        const auto basis = classicTextureBasis(QVector3D::normal(written[0], written[1], written[2]));
        auto uv = textureVectors(face, surface.inward);
        for (auto& axis : uv)
            axis = textureTransform.normal(axis);
        auto scales = face.scale;
        auto shifts = face.shift;
        for (int k = 0; k < 2; ++k)
            shifts[k] -= dot(uv[k], textureOffset);
        double angle = face.rotation;
        if (format == MapProjection::Valve220) {
            for (int k = 0; k < 2; ++k) {
                Vec axis{};
                if (face.projection == MapProjection::Valve220)
                    axis = textureTransform.normal(face.axes[k]);
                else
                    for (int j = 0; j < 3; ++j)
                        axis[j] = uv[k][j] * (scales[k] == 0 ? 1 : scales[k]);
                if (textureTransform.scale != QVector3D(1, 1, 1) || textureTransform.shear.factor != 0) {
                    const double length = std::hypot(axis[0], axis[1], axis[2]);
                    if (length == 0)
                        return invalid(uiText("纹理轴长度为零，无法缩放。"));
                    for (auto& component : axis)
                        component /= length;
                    scales[k] = (scales[k] == 0 ? 1 : scales[k]) / length;
                }
                line += " [ " + xyz(axis) + ' ' + number(shifts[k]) + " ]";
            }
        } else {
            if (!linear.isIdentity() || face.projection != format ||
                basis != classicTextureBasis(surface.inward)) {
                // On the face, adding a multiple of its normal changes only a constant UV offset.
                // Express each rotated axis in the two axes allowed by classic MAP.
                const auto u = vector(basis[0]), w = vector(basis[1]);
                const auto missing = vector(QVector3D::crossProduct(basis[0], basis[1]));
                for (int k = 0; k < 2; ++k) {
                    const double coeff = dot(uv[k], missing) / dot(normal, missing);
                    for (int j = 0; j < 3; ++j)
                        uv[k][j] -= coeff * normal[j];
                    shifts[k] += coeff * dot(normal, first);
                }
                const double a = dot(uv[0], u), b = dot(uv[0], w), c = dot(uv[1], u), e = dot(uv[1], w);
                double len = std::hypot(a, b), lenV = std::hypot(c, e);
                const bool shear = std::abs(a * c + b * e) > 1e-5 * len * lenV;
                if (len < 1e-12 || lenV < 1e-12 || (shear && !fitClassic))
                    return invalid(
                        uiText("经典 MAP 无法保留该面的倾斜纹理坐标。请使用 Valve 220 地图或其他旋转方向。"));
                if (scales[0] < 0)
                    len = -len;
                const double theta = std::atan2(-b / len, a / len);
                angle = theta * 180 / std::numbers::pi;
                const double sv = c * std::sin(theta) + e * std::cos(theta);
                if (std::abs(sv) < 1e-12)
                    return invalid(uiText("纹理轴退化，无法保存为经典 MAP。"));
                scales = {1 / len, 1 / sv};
                if (shear) {
                    // Classic MAP shares one angle between U and V. Anchor the fitted V at the first point.
                    shifts[1] +=
                        (c - sv * std::sin(theta)) * dot(u, first) + (e - sv * std::cos(theta)) * dot(w, first);
                }
            }
            line += ' ' + number(shifts[0]) + ' ' + number(shifts[1]);
        }
        line += ' ' + number(angle) + ' ' + number(scales[0]) + ' ' + number(scales[1]);
        output.replace(face.span.begin - brush.span.begin, face.span.end - face.span.begin, line);
    }
    return output;
}
Result<QByteArray> BrushStamp::placedBytes(const MapDraft& d, int owner, QVector3D displacement, QUuid newGroup,
                                           const BrushRotation& rotation,
                                           std::optional<QVector3D> pivot) const {
    if (!d.editable(owner))
        return invalid(uiText("目标实体不可编辑。"));
    auto raw = transform(displacement, {rotation},
                         destinationFormat(d, owner, brush_.faces.first().projection), pivot,
                         !rotation.isIdentity());
    if (!raw)
        return raw.error();
    return withBrushGroup(raw.value(), newGroup);
}
Result<BrushReshape> BrushStamp::place(const MapDraft& d, int owner, QVector3D displacement) const {
    if (!d.acceptsFragmentEncoding(doc_.view(brush_.span)))
        return invalid(uiText("选区含有无效的 UTF-8 字节，无法粘贴到当前地图。"));
    auto bytes = placedBytes(d, owner, displacement, {});
    if (!bytes)
        return bytes.error();
    const auto& e = d.document().entities()[d.rowOfEntity(owner)];
    return BrushReshape::prepare(d, owner, int(e.brushes.size()), {bytes.value()}, true);
}
Result<BrushReshape> BrushStamp::turn(const MapDraft& d, const SceneBrush& b, int h, int v, bool clockwise) {
    if (h < 0 || h > 2 || v < 0 || v > 2 || h == v)
        return invalid(uiText("旋转平面无效。"));
    auto stamp = capture(d, b);
    if (!stamp)
        return stamp.error();
    auto raw = stamp.value().transform({}, {BrushRotation::plane(h, v, clockwise ? -90 : 90)},
                                       stamp.value().brush_.faces.first().projection);
    if (!raw)
        return raw.error();
    return BrushReshape::prepare(d, b.entity, b.index, {raw.value()});
}
} // namespace gams
