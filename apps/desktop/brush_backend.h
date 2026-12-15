#pragma once
#include "brush_gpu_data.h"
#include "walk_gpu.h"
#include <memory>
#include <span>

class QVulkanInstance;
struct QRhiVulkanNativeHandles;
namespace gams {
// Offscreen renderers return the same top-down color, reciprocal depth and entity IDs
// used by the editor's sky, transparency and selection compositing.
class BrushBackend {
  public:
    virtual ~BrushBackend() = default;
    virtual std::shared_ptr<VulkanRayDevice> rayDevice() { return {}; }
    virtual bool begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid) = 0;
    virtual bool setProceduralSky(QSize, float, float) { return false; }
    virtual void setWorld(const QMatrix4x4& view, float farClip) = 0;
    virtual unsigned colorTexture(const QImage& rgba) = 0;
    virtual qsizetype mipBytes(unsigned) const { return 0; }
    virtual unsigned lightTexture(const WalkLightmap&) = 0;
    virtual void releaseTexture(unsigned id) = 0;
    virtual BrushTextureStats textureStats() const { return {}; }
    virtual bool render(std::span<const BrushGpuVertex>, std::span<const BrushGpuBatch>, WalkGpu::BrushPass,
                        const ModelGpuFrame&, float modelFarClip, QImage&, QList<float>& depth,
                        QImage* pointIds) = 0;
    virtual QString deviceName() const = 0;
    virtual qsizetype lastReadbackBytes() const { return 0; }
    virtual bool updateLightTexture(unsigned, const WalkLightmap&) { return false; }
};
std::unique_ptr<BrushBackend> makeVulkanBrushBackend();
std::shared_ptr<VulkanRayDevice> createViewportRayDevice(const std::shared_ptr<QVulkanInstance>& instance,
                                                         QRhiVulkanNativeHandles& handles);
} // namespace gams
