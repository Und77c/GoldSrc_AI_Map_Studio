#pragma once
#include "vulkan_shadows.h"
#include "core/project/rad_bounces.h"
#include <QCache>
#include <QFuture>
#include <QImage>
#include <QSet>
#include <array>
#include <bitset>
#include <deque>
#include <functional>
#include <vector>

namespace gams {
struct EditorCamera;
// Sampled in the two world axes perpendicular to the dominant face-normal axis.
struct WalkLightmap {
    float u0{}, v0{}, us{}, vs{};
    int width{}, height{};
    QVector<QVector3D> colors;
    bool ambientOnly{};
    QVector3D sample(float u, float v) const;
};

class WalkLighting {
  public:
    // HardwareOnly requires the viewport's own device. Hardware may open a standalone device.
    enum class Shadows { Software, DirectLight, Hardware, HardwareOnly };
    WalkLighting(const MapDraft&, const BrushScene&, const QString& radPath, Shadows mode = Shadows::Software,
                 std::shared_ptr<VulkanRayDevice> device = {},
                 const QHash<QString, QVector3D>* liveEmission = nullptr,
                 const QHash<QString, QImage>* bounceMaterials = nullptr);
    bool updatePreviewEmission(const QHash<QString, QVector3D>& values);
    static constexpr int maxPreviewBounces = maxTextureLightBounces;
    void setPreviewBounces(int count);
    void attachPreviewDevice(std::shared_ptr<VulkanRayDevice> device) {
        if (shadowMode==Shadows::HardwareOnly && device && !hardware && !sources.isEmpty())
            hardware = VulkanShadows::create(occluders,std::move(device));
    }
    bool hardwareShadows() const { return bool(hardware); }
    bool hardwareFailed() const {
        return shadowMode == Shadows::HardwareOnly && !hardware && !background &&
               !sources.isEmpty() && !occluders.isEmpty();
    }
    bool hasSurfaceLighting() const { return !sources.isEmpty() || !emission.isEmpty(); }
    bool matchesEmissionFile(const QString& path) const;
    bool hasTarget(const QString& name) const;
    bool toggle(const QString& name);
    bool advance(double seconds);
    quint64 revision() const { return generation; }
    // Independent of the address of the editor's replaceable lighting job.
    quint64 previewId() const { return previewSerial; }
    void setPreviewBudget(qsizetype brushes, bool large);
    struct AtlasTile {
        float u0, v0, us, vs;
        int x, y;
    };
    // True requests another event-loop turn. Only complete atlases may be uploaded.
    bool advancePreview(const BrushScene&, qsizetype maxTexels);
    bool bakePreview(const BrushScene&, WalkLightmap& atlas, std::vector<AtlasTile>& tiles, qsizetype maxTexels = 2048 * 4096);
    const WalkLightmap* cachedLightmap(const SceneBrush&, int faceIndex);
    const WalkLightmap* surface(const SceneBrush&, int faceIndex, int axis);
    struct SurfaceRequest {
        const SceneBrush* brush{};
        int faceIndex{}, axis{};
        WalkLightmap result; // Shared samples stay valid if a later face evicts this tile.
    };
    void sampleSurfaces(std::span<SurfaceRequest> requests, bool shareAmbient = false, bool retain = true);
    const WalkLightmap* takePrepared(FaceKey& key);
    void prepareAhead(std::span<const SurfaceRequest> candidates, const BrushScene&, const EditorCamera&);
    void preparePreviewEdges(std::span<const SurfaceRequest> visible, const BrushScene&, const EditorCamera&);

  private:
    enum class Kind { Point, Spot, Sun, Panel };
    struct Source {
        Kind kind{Kind::Point};
        QVector3D origin, rgb, direction;
        float inner{}, outer{}, area{};
        int channel{};
    };
    struct Channel {
        QString name;
        QByteArray pattern;
        bool enabled{};
        float gain{};
        QVector3D tint{1, 1, 1};
        quint64 changedAt{};
    };
    struct Layer {
        int channel{};
        QVector<QVector3D> samples;
    };
    struct Surface {
        int axis{-1};
        WalkLightmap map;
        QList<Layer> layers;
        QVector3D normal;
        QList<QVector3D> vertices;
        QString texture;
        float distance{};
        quint64 generation{};
        qsizetype costBytes() const {
            // Static tiles share the steady layer with the resolved image.
            // Include an allowance for cache nodes and allocation headers.
            const auto arrays = layers.size() + (layers.size()>1);
            return sizeof(Surface) + 128 + layers.size()*sizeof(Layer) +
                   vertices.size()*sizeof(QVector3D) + texture.size()*sizeof(QChar) +
                   arrays*(32 + map.colors.size()*sizeof(QVector3D));
        }
    };
    struct Background {};
    WalkLighting(const WalkLighting&, Background);
    QSet<int> staticEntities;
    bool background{};
    std::array<QFuture<std::shared_ptr<WalkLighting>>,2> ahead;
    QFuture<std::shared_ptr<WalkLighting>> previewTask;
    bool previewStarted{};
    std::array<qsizetype,2> nextBrush{};
    std::deque<FaceKey> prepared;
    Shadows shadowMode;
    struct PreviewBake {
        QList<SceneBrush> brushes;
        quint64 revision{};
        WalkLightmap atlas;
        std::vector<AtlasTile> tiles;
        qsizetype brush{};
        int face{};
        size_t next{};
    };
    std::unique_ptr<PreviewBake> baking;
    bool fillPreview(const BrushScene&, WalkLightmap&, std::vector<AtlasTile>&, qsizetype, PreviewBake*);
    std::unique_ptr<VulkanShadows> hardware;
    QList<Source> sources;
    QList<SceneBrush> occluders;
    struct BoundsNode {
        QVector3D low, high;
        int begin{}, end{}, left{-1}, right{-1}, splitAxis{-1};
    };
    QList<BoundsNode> bounds;
    QList<int> occluderOrder;
    // Repeated floors, ceiling panels and walls often occupy very few
    // distinct height ranges. Each range has its own horizontal grid.
    struct HeightBand {
        QVector3D low, high;
        float scale{};
        int width{}, height{};
        QList<QList<int>> cells;
    };
    QList<HeightBand> bands;
    void indexHeightBands();
    QList<int> panels;
    // All panel origins lie strictly inside this empty interval on one axis.
    struct PanelGap {
        int axis{-1};
        float low{}, high{};
    };
    PanelGap panelGap;
    void findPanelGap();
    int bounceCount{1};
    QHash<QString, QVector3D> reflectance;
    int indexOccluders(int begin, int end);
    void sampleBounce(const SceneBrush&, QVector3D normal, const QList<QVector3D>& positions,
                      const std::function<void(int, qsizetype, QVector3D)>& add) const;
    QList<Channel> channels;
    QMultiHash<QString, int> targets;
    QCache<QPair<QPair<int, int>, int>, Surface> cache{32*1024*1024};
    // A bit only certifies that no light channel reached this sample grid.
    // Keep the shared geometry to reject a reused brush index after a change.
    struct AmbientBrush {
        QList<BrushSurface> faces;
        std::array<std::bitset<128>,3> unlit;
    };
    std::vector<AmbientBrush> ambientBrushes;
    bool knownAmbient(const SceneBrush&, int face, int axis) const;
    void rememberAmbient(const SceneBrush&, int face, int axis);
    QHash<QString, QVector3D> emission;
    QHash<QString, int> emissionChannels;
    qint64 tick{};
    quint64 generation{1}, previewSerial{};
    int channel(const QString&, const QByteArray&, bool);
    bool updateGains();
    QVector3D contribution(const Source&, QVector3D position, QVector3D normal, ShadowRay& ray) const;
    const BrushSurface* firstHit(QVector3D from, QVector3D direction, float distance, float* hitDistance = nullptr,
                                 int* blocker = nullptr, int alternate = -1) const;
    Surface* cachedSurface(const SceneBrush&, int faceIndex);
    const WalkLightmap& resolve(Surface&);
};
} // namespace gams
