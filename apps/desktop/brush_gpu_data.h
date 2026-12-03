#pragma once
namespace gams {
struct BrushGpuVertex {
    float x, y, z, u, v, s, t, r, g, b, tint, planeX, planeY, texelU, texelV;
};
struct BrushGpuBatch {
    unsigned diffuse, light;
    int first, count;
};
}
