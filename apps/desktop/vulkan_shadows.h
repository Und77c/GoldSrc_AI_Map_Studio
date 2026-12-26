#pragma once
#include "brush_scene.h"
#include <memory>
#include <span>

namespace gams {
struct VulkanRayDevice;
struct ShadowRay {
    static constexpr int anyBlocker=-2; // Input only. Sunlight still needs the nearest triangle.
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
    // Steady point lights only. One ordered RGB sum per surface sample.
    struct Point { QVector3D position; float pad0{}; QVector3D value; float pad1{}; };
    virtual bool shade(std::span<const Point> lights, std::span<const Point> samples,
                       std::span<QVector3D> colors) = 0;
    virtual bool sky(int triangle) const = 0;
};
}
