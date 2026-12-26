#pragma once
#include "brush_scene.h"
#include "hardware_profile.h"
#include "view_renderer.h"
#include <QImage>
#include <QRegion>
#include <memory>
#include <span>
#include <stop_token>
#include <vector>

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
enum class SelectionTint { None, Object, Face, CubeEdges };
struct WalkViewVertex {
    QVector3D view;
    QPointF uv, plane;
};

class CoplanarFaces;
// Opaque brushes and models share depth. The editor composites translucent surfaces afterwards.
class WalkGpu {
  public:
    explicit WalkGpu(BrushApi api = BrushApi::Vulkan);
    ~WalkGpu();
    // Call between frames when the owning editor replaces its document.
    void discardDocument();
    CoplanarFaces& coplanarFaces();
    // One bounded static occlusion image per renderer. Point entities and
    // animated model poses never contribute to these cached depths.
    struct WireDepth {
        QList<SceneBrush> source;
        QHash<QString,QImage> textures;
        std::vector<quint64> pixels;
        QList<float> depths;
        QSize size;
        QVector3D eye;
        float yaw{}, pitch{}, focal{}, farClip{};
        int hidden{};
        bool masked{}, filter{}, opacity{};
        QList<int> animated;
    };
    WireDepth& wireDepth();
    struct PaintDot { quint32 pixel; float inverseDepth; };
    struct PaintGuides {
        QList<SceneBrush> source;
        QList<SceneBrush> resident;
        QHash<QString,QImage> materials;
        QVector3D eye;
        float yaw{}, pitch{}, focal{}, farClip{};
        QSize size;
        int count{};
    };
    PaintGuides& paintGuides();
    void stagePaintDots(std::vector<PaintDot> dots);
    bool presentingPaint() const;
    void presentPaint(const QImage& guides);
    void densePaint(bool mask, const QImage* replacement);
    std::shared_ptr<VulkanRayDevice> rayDevice();
    bool begin(QSize size, float focalRatio, bool filter, bool masked, int gridStep = 0, bool uvGrid = false);
    enum class BrushPass { Stream, Upload, Reuse, StreamSelection };
    qsizetype previewTexelBudget(const BrushScene&, bool deferredSky, bool tools) const;
    BrushPass prepareLitBrushes(const BrushScene&, const EditorCamera&, const QHash<QString,QImage>&,
                                RenderStyle);
    BrushPass prepareStaticBrushes(const BrushScene&, const EditorCamera&, const QHash<QString, QImage>&,
                                   RenderStyle, int hiddenGroups, int selectedBspEntity = -1,
                                   bool denseSelection = false);
    bool packLargeOpaqueWorld(std::stop_token stop);
    bool prepareLiveTerrain(const BrushScene&, const EditorCamera&, const QHash<QString,QImage>&,
                            bool grouped = false);
    bool submitTerrain(qsizetype index, const SceneBrush&, QVector3D eye);
    void wireBrush(const SceneBrush&, int hiddenGroups);
    void wireMask(std::span<const QVector3D> triangles, int alpha);
    bool prepareWireFill(const BrushScene&, const QList<FaceKey>&, int hiddenGroups);
    void wireSprite(QRectF bounds, float z, bool selected);
    void stationaryHighlight(const BrushKeys& selection, int entity, int brush);
    qsizetype staticBufferBytes() const;
    struct StreamGroup { QVector3D low, high; qsizetype end; };
    std::span<const StreamGroup> streamGroups(const BrushScene& scene);
    // Parent ends index the group array, leaf ends index scene brushes.
    std::span<const StreamGroup> streamBlocks() const;
    std::span<const SceneBrush> changedWorldBrushes() const;
    const QList<qsizetype>& compositedBrushes() const;
    struct ToolFace { QVector3D inward, center; float distance; int index; };
    std::span<const ToolFace> toolFaces(qsizetype brush) const;
    void preloadLightmaps(WalkLighting&);
    void reserveWalkVertices(bool last);
    void beginIndexedStream();
    void noteStreamGroup(qsizetype group);
    void groupLightmaps(const WalkQueue&, size_t first, size_t count);
    WalkBatch& walkBatch();
    void face(const QList<WalkViewVertex>& polygon, FaceKey key, const QImage* texture, QRgb flat, float shade,
              const WalkLightmap* lighting, bool selected, bool sky = false,
              QRect blendBounds = {}, int alpha = 255, bool transientWorld = false) {
        faceSpan({polygon.constData(),size_t(polygon.size())},key,texture,flat,shade,lighting,
                 selected ? SelectionTint::Object : SelectionTint::None,sky,
                 blendBounds,alpha,transientWorld);
    }
    void faceSpan(std::span<const WalkViewVertex> polygon, FaceKey key, const QImage* texture, QRgb flat, float shade,
                  const WalkLightmap* lighting, SelectionTint tint, bool sky,
                  QRect blendBounds = {}, int alpha = 255, bool transientWorld = false);
    bool configureSky(const EditorCamera&, QSize pixels);
    // A resident-only pass can run alongside opaque terrain. Stop before any GPU resource access.
    bool model(const MapModel&, const EditorCamera&, const QMatrix4x4& view, RenderStyle, int entity, bool selected,
               bool residentOnly = false);
    // Vulkan skips depth readback for an empty list. The image may own new storage.
    bool resolve(QImage& image, QList<float>& depth, QImage* pointIds = nullptr,
                 const BrushScene* stationarySelection = nullptr);
    void setBspMarkers(bool enabled);
    bool bspMarkers() const;
    void requireOverlayDepth(bool enabled);
    bool requiresOverlayDepth() const;
    // The projection worker can build resident quads without touching QRhi.
    bool stageSprite(const MapSprite&,int frame,const QRectF&,float z,int alpha,bool additive,bool selected);
    void batchStagedSprites();
    void submitStagedSprites(size_t first,size_t count);
    void prepareSprite(const MapSprite&, int frame);
    bool spriteOverlay(const MapSprite&, int frame, const QRectF& bounds, float z, int alpha, bool additive,
                       bool batchTextures, bool selected, quint32 pickingId = 0, bool atlas = false);
    void marker(const ScenePoint&, const EditorCamera&, const QMatrix4x4& view, bool selected);
    void markerOverlay(std::span<const WalkViewVertex> face, QRgb color, const QRect& bounds,
                       int alpha, quint32 id, bool selected, bool joinCube);
    void configurePresentation(QWindow* parent, const QRect& area = {}, const QRegion& mask = {});
    void configurePresentation(QWindow* parent, const QRect& area, const QRegion& mask, const QImage& guides);
    bool compactPresentation();
    void setDisplayBlending(bool enabled);
    void enableFlatFacePaint();
    bool presented() const;
    bool isVulkan() const;
    // Scratch for software overlays, overwritten by resolve on every mixed frame.
    QList<float>& overlayDepth();
    BrushTextureStats textureStats() const;
    qsizetype lastReadbackBytes() const;
    hardware::Device hardwareDevice() const;
    QString device() const;
    ViewFrameStats stats() const;
    void profile(bool enabled, bool largeCache);
    // Opt in for one interactive frame. Finish pending materials on a repaint.
    void limitModelUploads(qsizetype bytes);
    bool modelUploadsPending() const;

  private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace gams
