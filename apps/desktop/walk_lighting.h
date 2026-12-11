#pragma once
#include "vulkan_shadows.h"
#include <QCache>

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
    WalkLighting(const MapDraft&, const BrushScene&, const QString& radPath, Shadows mode = Shadows::Software);
    bool hardwareShadows() const { return bool(hardware); }
    bool hasTarget(const QString& name) const;
    bool toggle(const QString& name);
    bool advance(double seconds);
    quint64 revision() const { return generation; }
    const WalkLightmap* surface(const SceneBrush&, int faceIndex, int axis);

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
    QList<Channel> channels;
    QMultiHash<QString, int> targets;
    QCache<QPair<QPair<int, int>, int>, Surface> cache{32768}; // KiB
    QHash<QString, QVector3D> emission;
    qint64 tick{};
    quint64 generation{1};
    int channel(const QString&, const QByteArray&, bool);
    bool updateGains();
    QVector3D contribution(const Source&, QVector3D position, QVector3D normal, ShadowRay& ray) const;
    const BrushSurface* firstHit(QVector3D from, QVector3D direction, float distance) const;
};
} // namespace gams
