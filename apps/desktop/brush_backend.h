#pragma once
#include "brush_gpu_data.h"
#include "walk_gpu.h"
#include <memory>
#include <algorithm>
#include <span>

class QVulkanInstance;
struct QRhiVulkanNativeHandles;
namespace gams {
inline constexpr int spriteCell = 128, spriteColumns = 16;
inline constexpr int spritePage = spriteColumns*spriteCell;
// The streamed tail starts at a triangle boundary. The allocator is supplied
// by the backend so a failed reservation can also be exercised without OOM.
template<class Reserve>
int reserveWorldPrefix(size_t vertices, bool large, Reserve reserve) {
    constexpr size_t minimum = 16u << 20;
    for (auto budget = large ? 4*minimum : minimum; budget >= minimum; budget /= 2) {
        const auto count = budget / (3*sizeof(BrushGpuVertex)) * 3;
        if (reserve(std::min(count,vertices)*sizeof(BrushGpuVertex))) return int(count);
    }
    return -1;
}
// Averaging alpha across a cutout can close a hole and change depth and picking.
// A solid swatch gains nothing from a mip chain.
inline bool needsMipmaps(const QImage& rgba) {
    if (rgba.isNull()) return false;
    const auto first = *reinterpret_cast<const quint32*>(rgba.constBits());
    if (rgba.constBits()[3] != 255) return false;
    // Byte 3 is alpha in both supported upload layouts. OR-reduce
    // differences without a per-pixel branch so opaque rows vectorize.
    constexpr quint32 alpha = Q_BYTE_ORDER == Q_LITTLE_ENDIAN ? 0xff000000u : 0xffu;
    const int width = rgba.width();
    quint32 changes = 0;
    for (int y = 0; y < rgba.height(); ++y) {
        const auto* row = reinterpret_cast<const quint32*>(rgba.constScanLine(y));
        quint32 diff = 0;
        for (int x = 0; x < width; ++x)
            diff |= row[x] ^ first;
        if (diff & alpha) return false;
        changes |= diff;
    }
    return changes != 0;
}

// Offscreen renderers return the same top-down color, reciprocal depth and entity IDs
// used by the editor's sky, transparency and selection compositing.
class BrushBackend {
  public:
    static constexpr size_t retainedWireLimit = 96u << 20;
    virtual ~BrushBackend() = default;
    virtual std::shared_ptr<VulkanRayDevice> rayDevice() { return {}; }
    virtual void configurePresentation(QWindow*, const QRect&, const QRegion&, const QImage&) {}
    virtual bool compactPresentation() { return false; }
    virtual bool presented() const { return false; }
    virtual bool largeHeap() const { return false; }
    virtual bool reserveWorld(size_t) { return true; }
    virtual void discardGeometry() {}
    virtual void profile(bool) {}
    virtual ViewFrameStats stats() const { return {}; }
    virtual bool begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid) = 0;
    virtual bool setProceduralSky(QSize, float, float) { return false; }
    virtual void setWorld(const QMatrix4x4& view, float farClip) = 0;
    virtual unsigned colorTexture(const QImage& rgba) = 0;
    virtual qsizetype mipBytes(unsigned) const { return 0; }
    virtual unsigned lightTexture(const WalkLightmap&) = 0;
    virtual unsigned lightArray(std::span<const WalkLightmap* const>) { return 0; }
    virtual bool updateLightLayer(unsigned, int, const WalkLightmap&) { return false; }
    virtual void releaseTexture(unsigned id) = 0;
    virtual BrushTextureStats textureStats() const { return {}; }
    virtual bool render(std::span<const BrushGpuVertex>, std::span<const BrushGpuBatch>, WalkGpu::BrushPass,
                        const ModelGpuFrame&, float modelFarClip, QImage&, QList<float>& depth,
                        QImage* pointIds) = 0;
    virtual QString deviceName() const = 0;
    virtual qsizetype lastReadbackBytes() const { return 0; }
    virtual bool updateLightTexture(unsigned, const WalkLightmap&) { return false; }
    virtual unsigned uploadSpriteCell(unsigned, int, const QImage&) { return 0; }
    // Swap only the two static MAP layouts, never the streamed actor buffers.
    virtual bool exchangeWorld(bool /*outgoingWire*/) { return false; }
    virtual void dropOtherWorld() {}
};
std::unique_ptr<BrushBackend> makeVulkanBrushBackend();
std::shared_ptr<VulkanRayDevice> createViewportRayDevice(const std::shared_ptr<QVulkanInstance>& instance,
                                                         QRhiVulkanNativeHandles& handles);
} // namespace gams
