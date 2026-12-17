#pragma once
#include "vulkan_shadows.h"
#include "core/project/rad_bounces.h"
#include <QCache>
#include <QImage>
#include <functional>

namespace gams {
// Sampled in the two world axes perpendicular to the dominant face-normal axis.
struct WalkLightmap {
    float u0{}, v0{}, us{}, vs{};
    int width{}, height{};
    QVector<QVector3D> colors;
    QVector3D sample(float u, float v) const;
};

class WalkLighting {
  public:
    enum class Shadows { Software, DirectLight, Hardware };
    WalkLighting(const MapDraft&, const BrushScene&, const QString& radPath, Shadows mode = Shadows::Software,
                 std::shared_ptr<VulkanRayDevice> device = {},
                 const QHash<QString, QVector3D>* liveEmission = nullptr,
                 const QHash<QString, QImage>* bounceMaterials = nullptr);
    bool updatePreviewEmission(const QHash<QString, QVector3D>& values);
    static constexpr int maxPreviewBounces = maxTextureLightBounces;
    void setPreviewBounces(int count);
    bool hardwareShadows() const { return bool(hardware); }
    bool hasSurfaceLighting() const { return !sources.isEmpty() || !emission.isEmpty(); }
    bool matchesEmissionFile(const QString& path) const;
    bool hasTarget(const QString& name) const;
    bool toggle(const QString& name);
    bool advance(double seconds);
    quint64 revision() const { return generation; }
    const WalkLightmap* surface(const SceneBrush&, int faceIndex, int axis);
    struct SurfaceRequest {
        const SceneBrush* brush{};
        int faceIndex{}, axis{};
        WalkLightmap result; // Shared samples stay valid if a later face evicts this tile.
    };
    void sampleSurfaces(std::span<SurfaceRequest> requests);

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
    };
    struct Layer {
        int channel{};
        QVector<QVector3D> samples;
    };
    struct Surface {
        WalkLightmap map;
        QList<Layer> layers;
        QVector3D anchor, normal;
        quint64 generation{};
    };
    Shadows shadowMode;
    std::unique_ptr<VulkanShadows> hardware;
    QList<Source> sources;
    QList<SceneBrush> occluders;
    struct BoundsNode {
        QVector3D low, high;
        int begin{}, end{}, left{-1}, right{-1};
    };
    QList<BoundsNode> bounds;
    QList<int> occluderOrder;
    QList<int> panels;
    int bounceCount{1};
    QHash<QString, QVector3D> reflectance;
    int indexOccluders(int begin, int end);
    void sampleBounce(const SceneBrush&, QVector3D normal, const QList<QVector3D>& positions,
                      const std::function<void(int, qsizetype, QVector3D)>& add) const;
    QList<Channel> channels;
    QMultiHash<QString, int> targets;
    QCache<QPair<QPair<int, int>, int>, Surface> cache{32768}; // KiB
    QHash<QString, QVector3D> emission;
    QHash<QString, int> emissionChannels;
    qint64 tick{};
    quint64 generation{1};
    int channel(const QString&, const QByteArray&, bool);
    bool updateGains();
    QVector3D contribution(const Source&, QVector3D position, QVector3D normal, ShadowRay& ray) const;
    const BrushSurface* firstHit(QVector3D from, QVector3D direction, float distance, float* hitDistance = nullptr,
                                 bool anyHit = false) const;
    Surface* cachedSurface(const SceneBrush&, int faceIndex);
    const WalkLightmap& resolve(Surface&);
};
} // namespace gams
