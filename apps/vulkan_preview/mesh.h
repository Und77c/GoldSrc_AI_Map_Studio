#pragma once
#include "core/project/result.h"
#include <QVector3D>
#include <memory>
#include <vector>

namespace gams::vulkan {
struct Vertex {
    float position[3];
    float color[3];
};

struct Mesh {
    std::vector<Vertex> vertices;
    QVector3D low, high;
    int faces{}, skippedBrushes{};
};

using MeshPtr = std::shared_ptr<const Mesh>;
Result<MeshPtr> demoMesh();
Result<MeshPtr> loadMesh(const QString& path);
} // namespace gams::vulkan
