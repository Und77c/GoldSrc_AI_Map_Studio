#pragma once
#include "brush_scene.h"
#include "view_renderer.h"
#include <QImage>
#include <QRegion>
#include <memory>
#include <span>

class QWindow;
namespace gams {
struct ViewFrameStats {
    QString device;
    QSize size;
    qint64 geometryBytes{}, modelBytes{}, textureBytes{}, readbackBytes{}, bufferBytes{};
    int draws{}, triangles{}, lines{}, textureUploads{}, chunks{}, culled{}, modelDraws{}, overlayDraws{};
    int pipelines{}, models{}, visibleModels{}, textures{}, rebuilds{}, worldTriangles{}, pvsRejected{-1};
    qint64 textureCache{}, heapUsage{-1}, heapBudget{-1};
    int distance{}, modelDistance{};
    double gpuMs{-1}, recordMs{}, finishMs{}, visibilityMs{}, renderMs{}, pickMs{-1};
};
struct BrushTextureStats {
    size_t live{}, pending{}, uploads{};
};
struct WalkLightmap;
struct WalkBatch;
struct WalkQueue;
class WalkLighting;
struct VulkanRayDevice;
struct MapModel;
struct MapSprite;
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
    ~WalkGpu();
    // Call between frames when the owning editor replaces its document.
    void discardDocument();
    std::shared_ptr<VulkanRayDevice> rayDevice();
    bool begin(QSize size, float focalRatio, bool filter, bool masked, int gridStep = 0, bool uvGrid = false);
    enum class BrushPass { Stream, Upload, Reuse, StreamSelection };
    BrushPass prepareStaticBrushes(const BrushScene&, const EditorCamera&, const QHash<QString, QImage>&,
                                   RenderStyle, int hiddenGroups, int selectedBspEntity = -1,
                                   bool denseSelection = false);
    void wireBrush(const SceneBrush&, int hiddenGroups);
    void wireSprite(QRectF bounds, float z, bool selected);
    void stationaryHighlight(const BrushKeys& selection, int entity, int brush);
    qsizetype staticBufferBytes() const;
    std::span<const SceneBrush> changedWorldBrushes() const;
    const QList<qsizetype>& compositedBrushes() const;
    struct ToolFace { QVector3D inward, center; float distance; int index; };
    std::span<const ToolFace> toolFaces(qsizetype brush) const;
    void preloadLightmaps(WalkLighting&);
    void reserveWalkVertices(bool last);
    void groupLightmaps(const WalkQueue&, size_t first, size_t count);
    WalkBatch& walkBatch();
    void face(const QList<WalkViewVertex>& polygon, FaceKey key, const QImage* texture, QRgb flat, float shade,
              const WalkLightmap* lighting, bool selected, bool sky = false,
              QRect blendBounds = {}, int alpha = 255, bool transientWorld = false) {
        faceSpan({polygon.constData(),size_t(polygon.size())},key,texture,flat,shade,lighting,selected,sky,
                 blendBounds,alpha,transientWorld);
    }
    void faceSpan(std::span<const WalkViewVertex> polygon, FaceKey key, const QImage* texture, QRgb flat, float shade,
                  const WalkLightmap* lighting, bool selected, bool sky,
                  QRect blendBounds = {}, int alpha = 255, bool transientWorld = false);
    bool configureSky(const EditorCamera&, QSize pixels);
    void model(const MapModel&, const EditorCamera&, const QMatrix4x4& view, RenderStyle, int entity, bool selected);
    // Vulkan skips depth readback for an empty list. The image may own new storage.
    bool resolve(QImage& image, QList<float>& depth, QImage* pointIds = nullptr,
                 const BrushScene* stationarySelection = nullptr);
    void setBspMarkers(bool enabled);
    bool bspMarkers() const;
    void requireOverlayDepth(bool enabled);
    bool requiresOverlayDepth() const;
    bool spriteOverlay(const MapSprite&, int frame, const QRectF& bounds, float z, int alpha, bool additive,
                       bool batchTextures, bool selected);
    void marker(const ScenePoint&, const EditorCamera&, const QMatrix4x4& view, bool selected);
    void configurePresentation(QWindow* parent, const QRect& area = {}, const QRegion& mask = {});
    void configurePresentation(QWindow* parent, const QRect& area, const QRegion& mask, const QImage& guides);
    void setDisplayBlending(bool enabled);
    bool presented() const;
    bool isVulkan() const;
    // Scratch for software overlays, overwritten by resolve on every mixed frame.
    QList<float>& overlayDepth();
    BrushTextureStats textureStats() const;
    qsizetype lastReadbackBytes() const;
    QString device() const;
    ViewFrameStats stats() const;
    void profile(bool enabled, bool largeCache);

  private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace gams
