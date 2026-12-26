#pragma once
#include "walk_gpu.h"
#include <QMatrix4x4>
#include <QRect>
#include <QVector4D>
#include <vector>
#include <array>
namespace gams {
struct BrushGpuVertex {
    float x, y, z, u, v, s, t, r, g, b, tint, planeX, planeY, texelU, texelV;
};
// Position, UV, shade and texel coordinates remain floats. A grid plane
// is a pair of position components. The opaque palette has just two colors.
struct CompactWorldVertex {
    float x,y,z,u,v,t;
    quint8 slot,axis,textured,padding;
    float texelU,texelV;
    static CompactWorldVertex opaque(const BrushGpuVertex& v,quint8 axis) {
        return {v.x,v.y,v.z,v.u,v.v,v.t,quint8(v.s),axis,quint8(v.r==1.f),0,v.texelU,v.texelV};
    }
    static CompactWorldVertex patch(const BrushGpuVertex& v) {
        // Patches arrive in expanded form. Equal component pairs are interchangeable.
        const quint8 axis=v.planeX==v.y && v.planeY==v.z ? 0 :
                          v.planeX==v.z && v.planeY==v.x ? 1 : 2;
        return opaque(v,axis);
    }
};
static_assert(sizeof(CompactWorldVertex)==36);
struct BrushGpuBatch {
    unsigned diffuse, light;
    int first, count;
    bool sky{};
    std::array<unsigned,7> extra{};
    bool highlighted{};
    bool streamed{}; // World-space vertices in the transient actor buffer.
    bool sprite{};   // first/count address quad instances instead of triangle vertices.
    bool terrain{};  // Indices into the fixed part of a live MAP.
};
struct ModelGpuDraw {
    QMatrix4x4 view;
    QVector4D pickingColor;
    float selectionTint;
    int firstBatch, endBatch;
    bool marker{};
    bool indexedPose{}; // All batches of this pose address actorIndices.
};
// Geometry is shared by all instances with the same model, body, skin and pose in this frame.
struct ModelGpuFrame {
    // Bounded spare space for edits that change the number of wire edges.
    static constexpr int wireSpareVertices = 4096, wireSpareIndices = 16384;
    bool reserveWire{};
    int indexPatchFirst{-1};
    int worldPatchFirst{-1}; // First vertex in an existing Vulkan world buffer.
    bool displayBlending{}; // Interactive color readback may use the same blend pass as direct presentation.
    bool flatFacePaint{}; // Dense tool layers can blend color while replacing ID and depth.
    bool paintMask{};
    int paintDotCount{};
    std::vector<WalkGpu::PaintDot> paintDots;
    QVector4D paintUv{}; // Inverse image dimensions and texel offset for a uniform preview.
    bool wire{};
    bool shadeWorld{}; // Apply the static face shade to Vulkan world draws only.
    bool liveTerrain{};
    QMatrix4x4 terrainView;
    std::vector<CompactWorldVertex> terrainUpload;
    std::vector<quint32> wallIndices, actorIndices;
    bool trimActors{}, trimStream{};
    std::vector<BrushGpuVertex> vertices;
    std::vector<BrushGpuBatch> batches;
    std::vector<ModelGpuDraw> draws;
    // Transient, view-space faces after the resident model prefix, in blend order.
    struct Overlay {
        BrushGpuBatch batch;
        QRect bounds;
        bool batchSprite{};
    };
    std::vector<Overlay> overlays;
    // Keep the requested ID attachment even when all instances fail the broad phase.
    bool hasInstances{};
    size_t uploadedVertices{}; // Resident prefix from the last successful submission.
    size_t uploadedIndices{};  // Shared prefix of wire lines and animated triangles.
    struct Patch { size_t first, end; };
    std::vector<Patch> posePatches; // Changes inside the previously uploaded prefix.
    // Fully selected wire scene. Positions are already in world space.
    // Only the first frame of a new layout supplies the upload.
    std::vector<QVector3D> wireFillUpload;
    int wireFillCount{};
};
}
