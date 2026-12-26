#pragma once
#include "brush_scene.h"
#include "target_links.h"
#include <QHash>
#include <QImage>
#include <QPolygonF>
#include <QLineF>
#include <array>
#include <stop_token>
namespace gams {
// Rendering uses uppercase texture keys. Display groups control hiding separately.
inline constexpr std::array<QStringView,6> transparentToolTextureNames{
    u"AAATRIGGER", u"BEVEL", u"CLIP", u"HINT", u"ORIGIN", u"SKIP"
};
inline bool isTransparentToolTexture(QStringView upperName) {
    for (auto name : transparentToolTextureNames)
        if (upperName == name) return true;
    return false;
}
// This extra bit is only passed to the renderer during F5. It is never
// persisted with the four editor display groups.
inline constexpr int walkToolGroup = 1 << 4;
inline constexpr int walkHiddenGroups = NoDrawGroup | HintGroup | ClipGroup | TriggerGroup | walkToolGroup;
inline bool hiddenMapTexture(int groups, const QString& upperName) {
    if (!groups) return false;
    if (groups & textureDisplayGroup(upperName)) return true;
    if (!(groups & walkToolGroup)) return false;
    // Match complete tool names so ordinary materials such as CLIPBOARD
    // remain visible. SKY and visible water surfaces still use their own pass.
    const QStringView name(upperName);
    return name == u"BEVEL" || name == u"ORIGIN" || name == u"BEVELBRUSH" ||
           name == u"CLIPBEVEL" || name == u"CLIPBEVELBRUSH" || name == u"CLIPHULL1" ||
           name == u"CLIPHULL2" || name == u"CLIPHULL3" || name == u"NOCLIP" ||
           name == u"NULLNOCLIP" || name == u"BOUNDINGBOX" || name == u"BLACK_HIDDEN" ||
           name == u"CONTENTEMPTY" || name == u"CONTENTWATER";
}
inline constexpr float pointCubeHalfSize = 8.f;
inline constexpr QRgb pointMarkerLight = qRgb(204, 138, 255);
inline constexpr QRgb pointMarkerDark = qRgb(132, 68, 185);
inline constexpr std::array<QRgb, 3> pointMarkerColors{pointMarkerDark, qRgb(168, 96, 218), pointMarkerLight};
inline constexpr std::array<QRgb, 3> teleportMarkerColors{qRgb(22, 134, 48), qRgb(38, 184, 66), qRgb(75, 233, 103)};
inline constexpr QRgb entityDirectionColor = qRgb(183, 255, 149);
enum class RenderStyle { Shaded, Textured, Flat, Wireframe, LightmapGrid, SmoothingGroups, LegacyLighting, RayLighting };
class MapModels;
class BrushPickIndex;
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
    bool largeCache{}, spatialCulling{true}, batchTextures{true}, profile{};
    const MapModels* models{};
    const EditorSky* sky{};
    WalkLighting* lighting{};
    FaceSmoothingGroups* smoothingGroups{};
    int modelDistance{500};
    double modelSeconds{}, skySeconds{}, spriteSeconds{};
    QImage* pointIds{}; // Per-pixel 3D picking, zero for background/brushes, entity ID + 1 otherwise.
    const SurfacePreview* surfacePreview{};
    QList<TargetLine> targetLinks;
    // One opaque world-space primitive, valid only for the current GPU draw.
    const SceneBrush* previewBrush{};
    bool cacheDenseWorld{}; // Preload large MAP geometry before the first marquee.
    bool patchOnly{}; // Live group move: reuse compatible resident geometry or stream this frame.
    QVector3D forward() const;
    QVector3D right() const;
};
std::array<QVector3D, 9> teleportArrowTriangles(const ScenePoint& point, const EditorCamera& camera);
QPolygonF projectPolygon(const QList<QVector3D>& vertices, const EditorCamera& camera, QSize size);
std::optional<QLineF> projectSegment(QVector3D a, QVector3D b, const EditorCamera& camera, QSize size);
struct MapSurfaceHit {
    QVector3D position, normal;
    int entity = -1, brush = -1;
    QString texture;
    QVector3D placementOrigin(QVector3D low, QVector3D high) const;
};
std::optional<MapSurfaceHit> pickMapSurface(const BrushScene& scene, EditorCamera camera, QSize viewport,
                                        QPoint pixel, const QHash<QString, QImage>& textures,
                                        int hiddenGroups, RenderStyle style, const BrushPickIndex* index = nullptr);
int pickMapPoint(const BrushScene&, EditorCamera, QSize viewport, QPoint pixel, const QHash<QString, QImage>&,
                 int hiddenGroups, RenderStyle, const BrushKeys& moved = {}, QVector3D offset = {},
                 const BrushPickIndex* index = nullptr);
int animatedRenderAmount(int base, int effect, int animationFrame);
bool supportsGpuWire(const BrushScene&, const EditorCamera&, QVector3D delta, const QList<FaceKey>* faces);
QImage renderMapGpu(WalkGpu& gpu, const BrushScene& scene, const EditorCamera& camera, QSize size,
                        const QHash<QString, QImage>& textures, int entity, int brush, const BrushKeys& selection,
                        QVector3D delta, RenderStyle style, bool highlight, int hiddenGroups = 0, const QList<FaceKey>* faces = nullptr, bool faceMask = false);
QImage renderShapeThumbnail(const BrushScene& scene, const EditorCamera& camera, QSize size, std::stop_token stop);
QImage renderMap(const BrushScene& scene, const EditorCamera& camera, QSize size,
                 const QHash<QString, QImage>& textures, int entity, int brush, int hiddenGroups = 0,
                 const BrushKeys& selection = {}, QVector3D selectionDelta = {}, RenderStyle style = RenderStyle::Shaded,
                 bool highlightSelection = true, const QList<FaceKey>* selectedFaces = nullptr, bool showFaceMask = true);
} // namespace gams
