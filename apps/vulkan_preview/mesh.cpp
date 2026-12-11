#include "mesh.h"
#include "core/bsp_core/visibility.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/draft.h"
#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace gams::vulkan {
namespace {
constexpr size_t maxVertices = 3'000'000;

bool appendFace(Mesh& mesh, const QList<QVector3D>& polygon, const QVector3D& baseColor) {
    if (polygon.size() < 3 || std::any_of(polygon.cbegin(), polygon.cend(), [](const QVector3D& v) {
            return !std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z());
        }))
        return true;

    const QVector3D anchor = polygon.first();
    const QVector3D light = QVector3D(-0.45f, -0.55f, 1.f).normalized();
    bool added = false;
    for (qsizetype i = 1; i + 1 < polygon.size(); ++i) {
        const QVector3D normal = QVector3D::normal(anchor, polygon[i], polygon[i + 1]);
        if (normal.isNull() || !std::isfinite(normal.lengthSquared()))
            continue;
        if (mesh.vertices.size() + 3 > maxVertices)
            return false;

        // Two-sided shading avoids relying on MAP and BSP having the same winding.
        const float shade = 0.50f + 0.43f * std::abs(QVector3D::dotProduct(normal, light));
        const QVector3D color = baseColor * shade;
        for (const auto& point : {anchor, polygon[i], polygon[i + 1]}) {
            if (mesh.vertices.empty())
                mesh.low = mesh.high = point;
            for (int axis = 0; axis < 3; ++axis) {
                mesh.low[axis] = std::min(mesh.low[axis], point[axis]);
                mesh.high[axis] = std::max(mesh.high[axis], point[axis]);
            }
            mesh.vertices.push_back({{point.x(), point.y(), point.z()}, {color.x(), color.y(), color.z()}});
        }
        added = true;
    }
    mesh.faces += added;
    return true;
}

QVector3D mapColor(QByteArrayView texture) {
    constexpr QVector3D palette[] = {{0.45f, 0.73f, 0.77f}, {0.78f, 0.62f, 0.38f}, {0.43f, 0.68f, 0.57f},
                                     {0.67f, 0.63f, 0.79f}, {0.57f, 0.72f, 0.89f}};
    return palette[qHash(texture.toByteArray().toUpper(), 0) % std::size(palette)];
}

Error tooLarge(const QString& path) {
    return {"vulkan.mesh.limit", "几何超过 100 万三角形的测试版上限。", path};
}

Result<MeshPtr> checkedMesh(std::shared_ptr<Mesh> mesh, const QString& path) {
    if (mesh->vertices.empty())
        return Error{"vulkan.mesh.empty", "没有可绘制的面。", path};
    if (!std::isfinite((mesh->high - mesh->low).length()))
        return Error{"vulkan.mesh.bounds", "几何坐标超出相机范围。", path};
    return MeshPtr(std::move(mesh));
}

Result<MeshPtr> fromMap(const MapDocument& map, const QString& path) {
    auto mesh = std::make_shared<Mesh>();
    QList<BrushPolygon> polygons;
    QVector3D low, high;
    for (const auto& entity : map.entities()) {
        for (const auto& brush : entity.brushes) {
            if (!meshBrushPlanes(brush, polygons, low, high)) {
                ++mesh->skippedBrushes;
                continue;
            }
            for (qsizetype i = 0; i < polygons.size(); ++i)
                if (!appendFace(*mesh, polygons[i].vertices, mapColor(map.view(brush.faces[i].texture))))
                    return tooLarge(path);
        }
    }
    return checkedMesh(std::move(mesh), path);
}
} // namespace

Result<MeshPtr> loadMesh(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "map") {
        const auto source = MapDocument::read(path);
        return source ? fromMap(source.value(), path) : Result<MeshPtr>(source.error());
    }
    if (suffix == "bsp") {
        const auto bytes = readBspBytes(path);
        if (!bytes)
            return bytes.error();
        const auto world = BspWorld::load(bytes.value());
        if (!world)
            return world.error();
        auto mesh = std::make_shared<Mesh>();
        for (const auto& face : world.value().polygons)
            if (!appendFace(*mesh, face, {0.56f, 0.73f, 0.84f}))
                return tooLarge(path);
        return checkedMesh(std::move(mesh), path);
    }
    return Error{"vulkan.mesh.format", "请选择 GoldSrc MAP 或 BSP v30 文件。", path};
}

Result<MeshPtr> demoMesh() {
    const auto source = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n");
    if (!source)
        return source.error();
    MapDraft demo(source.value());
    struct Box {
        std::array<double, 3> low, high;
        const char* texture;
    };
    const Box boxes[] = {
        {{-256, -160, -24}, {256, 160, 0}, "FLOOR"},
        {{-240, -72, 0}, {-152, 72, 32}, "STEP"},
        {{-116, -42, 0}, {-52, 42, 64}, "STEP"},
        {{-8, -32, 0}, {48, 32, 96}, "STEP"},
        {{96, -42, 0}, {232, 42, 128}, "LANDING"},
        {{136, -112, 0}, {160, -88, 152}, "POST"},
        {{136, 88, 0}, {160, 112, 152}, "POST"},
        {{136, -112, 152}, {160, 112, 176}, "POST"},
        {{-192, 116, 0}, {-80, 144, 72}, "WALL"},
        {{-54, 116, 0}, {104, 144, 72}, "WALL"},
    };
    for (const auto& box : boxes) {
        const auto result = demo.addBox(box.low, box.high, box.texture);
        if (!result)
            return result.error();
    }
    return fromMap(demo.document(), {});
}
} // namespace gams::vulkan
