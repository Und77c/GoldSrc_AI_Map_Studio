#pragma once
#include "brush_scene.h"
#include <memory>
#include <span>

namespace gams {
struct VulkanRayDevice;
struct ShadowRay {
    QVector3D origin;
    float distance;
    QVector3D direction;
    int hit{-1}; // Triangle index returned by the device, or -1 for open space.
};
class VulkanShadows {
  public:
    static constexpr size_t batchCapacity = 8192; // 256 KiB of rays per dispatch.
    static std::unique_ptr<VulkanShadows> create(const QList<SceneBrush>& occluders,
                                                 std::shared_ptr<VulkanRayDevice> device = {});
    virtual ~VulkanShadows() = default;
    // Two independent batches may be pending. Collect in submission order.
    virtual bool enqueue(std::span<const ShadowRay> rays) = 0;
    virtual bool collect(std::span<ShadowRay> rays) = 0;
    virtual bool trace(std::span<ShadowRay> rays) = 0;
    virtual bool sky(int triangle) const = 0;
};
}
