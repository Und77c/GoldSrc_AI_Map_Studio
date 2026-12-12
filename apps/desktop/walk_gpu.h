#pragma once
#include "brush_scene.h"
#include "view_renderer.h"
#include <QImage>
#include <memory>

#ifdef GAMS_VIEWPORT_LAB
class QOpenGLContext;
#endif

namespace gams {
struct BrushTextureStats {
    size_t live{}, pending{}, uploads{};
};
struct WalkLightmap;
struct VulkanRayDevice;
struct MapModel;
struct EditorCamera;
enum class RenderStyle;
struct WalkViewVertex {
    QVector3D view;
    QPointF uv, plane;
};

// Opaque brushes and models share depth. The editor composites translucent surfaces afterwards.
class WalkGpu {
  public:
    explicit WalkGpu(BrushApi api = BrushApi::Vulkan);
#ifdef GAMS_VIEWPORT_LAB
    WalkGpu(BrushApi api, QOpenGLContext* windowContext);
#endif
    ~WalkGpu();
    std::shared_ptr<VulkanRayDevice> rayDevice();
    bool begin(QSize size, float focalRatio, bool filter, bool masked, int gridStep = 0, bool uvGrid = false);
    enum class BrushPass { Stream, Upload, Reuse };
    BrushPass prepareStaticBrushes(const BrushScene&, const EditorCamera&, const QHash<QString, QImage>&,
                                   RenderStyle, int hiddenGroups);
    qsizetype staticBufferBytes() const;
    const QList<qsizetype>& compositedBrushes() const;
    void face(const QList<WalkViewVertex>& polygon, FaceKey key, const QImage* texture, QRgb flat, float shade,
              const WalkLightmap* lighting, bool selected, bool sky = false);
    bool configureSky(const EditorCamera&, QSize pixels);
    void model(const MapModel&, const EditorCamera&, const QMatrix4x4& view, RenderStyle, int entity, bool selected);
    // On Vulkan an empty depth list skips CPU depth readback. The returned image may own new storage.
    bool resolve(QImage& image, QList<float>& depth, QImage* pointIds = nullptr, bool keepOnGpu = false);
#ifdef GAMS_VIEWPORT_LAB
    void present(unsigned framebuffer, QSize windowPixels);
    std::optional<int> pointAt(QPoint pixel);
#endif
    void marker(const ScenePoint&, const EditorCamera&, const QMatrix4x4& view, bool selected);
    bool hasWindowTarget() const;
    bool isVulkan() const;
    BrushTextureStats textureStats() const;
    qsizetype lastReadbackBytes() const;
    QString device() const;

  private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace gams
