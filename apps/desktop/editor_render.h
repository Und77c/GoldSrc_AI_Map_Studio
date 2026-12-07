#pragma once
#include "brush_scene.h"
#include <QHash>
#include <QImage>
#include <QPolygonF>
#include <QLineF>
#include <stop_token>
namespace gams {
inline constexpr float pointCubeHalfSize = 5.f;
inline constexpr QRgb pointMarkerLight = qRgb(204, 138, 255);
inline constexpr QRgb pointMarkerDark = qRgb(132, 68, 185);
enum class RenderStyle { Shaded, Textured, Flat, Wireframe };
class MapModels;
class EditorSky;
class WalkLighting;
class WalkGpu;
struct EditorCamera {
    QVector3D eye;
    float yaw{45}, pitch{-20};
    float focalRatio{0.68f};
    float farClip{0};
    bool filter{}, masked{true};
    int animationFrame{-1}, gridStep{};
    bool uvGrid{}, dynamicSky{}, entityOpacity{}, cacheStaticBrushes{};
    bool transparentToolTextures{};
    const MapModels* models{};
    const EditorSky* sky{};
    WalkLighting* lighting{};
    int modelDistance{500};
    double modelSeconds{}, skySeconds{}, spriteSeconds{};
    QImage* pointIds{}; // Per-pixel 3D picking, zero for background/brushes, entity ID + 1 otherwise.
    const SurfacePreview* surfacePreview{};
    QVector3D forward() const;
    QVector3D right() const;
};
QPolygonF projectPolygon(const QList<QVector3D>& vertices, const EditorCamera& camera, QSize size);
std::optional<QLineF> projectSegment(QVector3D a, QVector3D b, const EditorCamera& camera, QSize size);
struct MapSurfaceHit {
    QVector3D position, normal;
    int entity = -1, brush = -1;
    QVector3D placementOrigin(QVector3D low, QVector3D high) const;
};
std::optional<MapSurfaceHit> pickMapSurface(const BrushScene& scene, EditorCamera camera, QSize viewport,
                                        QPoint pixel, const QHash<QString, QImage>& textures,
                                        int hiddenGroups, RenderStyle style);
QImage renderMapGpu(WalkGpu& gpu, const BrushScene& scene, const EditorCamera& camera, QSize size,
                        const QHash<QString, QImage>& textures, int entity, int brush, const BrushKeys& selection,
                        QVector3D delta, RenderStyle style, bool highlight, int hiddenGroups = 0, const QList<FaceKey>* faces = nullptr, bool faceMask = false);
QImage renderShapeThumbnail(const BrushScene& scene, const EditorCamera& camera, QSize size, std::stop_token stop);
QImage renderMap(const BrushScene& scene, const EditorCamera& camera, QSize size,
                 const QHash<QString, QImage>& textures, int entity, int brush, int hiddenGroups = 0,
                 const BrushKeys& selection = {}, QVector3D selectionDelta = {}, RenderStyle style = RenderStyle::Shaded,
                 bool highlightSelection = true, const QList<FaceKey>* selectedFaces = nullptr, bool showFaceMask = true);
} // namespace gams
