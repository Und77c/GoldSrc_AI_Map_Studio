#pragma once
#include "core/map_core/draft.h"
#include "core/map_core/brush_mesh.h"
#include <QHash>
#include <QPointF>
#include <QSet>
#include <QVector3D>
#include <map>
#include <optional>

namespace gams {
class FgdCatalog;
struct SurfacePreview {
    // A single material on a sorted marquee doesn't need a copy of every
    // polygon. Mapping edits still carry the full surface for each face.
    std::map<FaceKey, BrushSurface> overrides;
    QList<FaceKey> selection;
    QString texture;
    bool empty() const { return overrides.empty() && selection.isEmpty(); }
    void clear() { overrides.clear(); selection.clear(); texture.clear(); }
    BrushSurface& operator[](FaceKey key) { return overrides[key]; }
};
struct WalkerHull {
    bool crouched{};
    float halfHeight() const { return crouched ? 18.f : 36.f; }
    QVector3D extents() const { return {16, 16, halfHeight()}; }
};
enum class WalkGame { CounterStrike, HalfLife };
struct WalkerState {
    WalkGame game{WalkGame::CounterStrike};
    float standingViewOffset() const { return game == WalkGame::HalfLife ? 28.f : 17.f; }
    static constexpr float crouchViewOffset = 12.f;
    WalkerHull hull;
    bool jumpHeld{}, duckHeld{}, duckTransition{}, grounded{};
    float staminaMs{}, duckMs{}, viewOffset{standingViewOffset()};
};
struct BrushPlane {
    QVector3D inward;
    float distance;
};
struct SceneBrush {
    void rebuildBevels();
    bool overlapsWalker(QVector3D origin, WalkerHull hull = {}) const;
    static bool mesh(const MapDocument&, const MapBrush&, SceneBrush&, const QString& classname = {});
    int entity, index;
    QList<BrushSurface> faces;
    QVector3D low, high;
    QString sourceDigest;
    int displayGroups{};
    QUuid group;
    int renderMode{}, renderAmount{255}, renderEffect{};
    bool hasAnimatedOpacity() const { return renderMode && renderEffect >= 1 && renderEffect <= 13; }
    QList<BrushPlane> bevels;
    bool axisAlignedBox{};
    int lightmapStep{16};
    bool walkThrough{}; // F5 keeps visible, non-solid brush entities in the render scene.
};
// MAP faces have no authored smoothing IDs. Group edge-connected faces for the diagnostic view.
class FaceSmoothingGroups {
  public:
    void update(const QList<SceneBrush>& brushes);
    int group(FaceKey face) const { return groups.at(face); }
  private:
    QList<SceneBrush> source;
    std::map<FaceKey, int> groups;
};
bool isOpaqueJointBrush(const SceneBrush&);
bool isVisibleSolidTexture(const QString&);
bool jointCoversFace(const BrushSurface&, const SceneBrush&);
struct ScenePoint {
    bool isTeleportDestination() const {
        return classname.compare("info_teleport_destination", Qt::CaseInsensitive) == 0;
    }
    int entity;
    QVector3D position;
    QString classname;
    int renderMode{}, renderAmount{255}, renderEffect{};
    QVector3D forward;
};
QVector3D entityFacing(const MapDraft& draft, int entity, const FgdCatalog& catalog, bool solid);
struct WalkerStep {
    std::optional<float> takeoffSpeed;
    std::optional<QPointF> groundContact;
};
// One revision of immutable geometry. Never cache filtered or preview meshes.
struct BrushMeshCache {
    struct Entry {
        SceneBrush brush;
        MapSpan source;
        bool trigger;
    };
    QByteArray bytes;
    QHash<QPair<int,int>,Entry> entries;
    // A complete large scene is already in owner/index order. Share it
    // instead of copying each SceneBrush into a separate hash table.
    struct Owner { qsizetype first, count; bool trigger; };
    QHash<int,Owner> owners;
    QList<SceneBrush> geometry;
    QList<MapSpan> spans;
    struct View { const SceneBrush& brush; MapSpan source; bool trigger; };
    std::optional<View> lookup(int entity,int index) const;
    int reused{};
};
struct BrushScene {
    QList<SceneBrush> brushes;
    QList<ScenePoint> points;
    int omitted{};
    QHash<int, QString> entityLabels;
    static BrushScene build(const MapDraft& draft, const FgdCatalog* catalog = nullptr);
    static BrushScene build(const MapDraft& draft, const FgdCatalog* catalog, BrushMeshCache* cache);
    void refreshTeleportDirections(const MapDraft& draft, const FgdCatalog& catalog);
    bool blocksCamera(QVector3D origin, WalkerHull hull = {}) const;
    std::optional<float> standingOrigin(const SceneBrush&, QVector3D position, WalkerHull hull = {}) const;
    static constexpr int defaultWalkSpeed = 250;
    static constexpr int halfLifeWalkSpeed = 320;
    static constexpr int defaultAirAcceleration = 10;
};
} // namespace gams
