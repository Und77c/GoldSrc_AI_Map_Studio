#pragma once
#include <QMatrix4x4>
#include <QVector4D>
#include <vector>
namespace gams {
struct BrushGpuVertex {
    float x, y, z, u, v, s, t, r, g, b, tint, planeX, planeY, texelU, texelV;
};
struct BrushGpuBatch {
    unsigned diffuse, light;
    int first, count;
    bool sky{};
};
struct ModelGpuDraw {
    QMatrix4x4 view;
    QVector4D pickingColor;
    float selectionTint;
    int firstBatch, endBatch;
};
// Geometry is shared by all instances with the same model, body, skin and pose in this frame.
struct ModelGpuFrame {
    std::vector<BrushGpuVertex> vertices;
    std::vector<BrushGpuBatch> batches;
    std::vector<ModelGpuDraw> draws;
    size_t uploadedVertices{}; // Unchanged prefix from the last successful submission.
};
}
