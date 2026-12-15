#pragma once
#include "brush_scene.h"
#include "road_seam.h"
#include "core/map_core/primitive_profile.h"
#include <QMatrix4x4>

namespace gams {
struct CarveOutput;
struct CarveRepair;
enum class ShellDirection { Inward, Outward };
enum class ClipSide { Arrow, Opposite, Both };

struct PrimitiveParameters {
    int segments{}, axis{2};
    QVector3D low, high;
    bool integerPoints{};
    QMatrix4x4 toWorld;
    BrushPrimitive shape{BrushPrimitive::Sphere};
    int owner{-1}, first{}, count{1};
    quint32 seed{};
    RockProfile rockProfile{RockProfile::Cut};
};

// A preview contains the exact serialized brushes that will be committed with one undo step.
class BrushReshape {
  public:
    static Result<QPair<int,int>> merge(MapDraft&, const BrushScene&, const BrushKeys&);
    static Result<BrushKeys> mergePreservingShape(MapDraft&, const BrushScene&, const BrushKeys&);
    static Result<BrushReshape> fitCliffToRoad(const MapDraft&, const BrushScene&, const BrushKeys& road,
                                               const BrushKeys& cliff, bool lockTexture = true);
    static Result<BrushReshape> flattenBase(const MapDraft&, const BrushScene&, const BrushKeys&, bool lockUv = false);
    static Result<QList<DockProfile>> dockCandidates(const MapDraft&, const BrushScene&, const BrushKeys& moving,
                                                     const BrushKeys& fixed, int hiddenGroups = 0);
    static Result<BrushReshape> dockVertexRow(const MapDraft&, const BrushScene&, const BrushKeys& moving, const BrushKeys& fixed,
                                              int hiddenGroups = 0, bool lockUv = false,
                                              std::optional<qsizetype> candidate = {}, bool solidHint = false);
    // Returns the number of affected targets. A successful carve also consumes its cutter.
    static Result<int> carve(MapDraft&, const BrushScene&, QPair<int, int> cutter, int hiddenGroups = 0,
                             int* riskyPieces = nullptr, int* simplifiedPieces = nullptr,
                             QList<CarveOutput>* output = nullptr);
    static std::optional<CarveRepair> repairCarveShape(const MapDraft&, const BrushScene&, const SceneBrush&,
                                                        const CarveOutput&);
    static Result<BrushReshape> cut(const MapDraft&, const SceneBrush&, QVector3D start, QVector3D end,
                                    QVector3D extrusion, ClipSide side);
    static Result<BrushReshape> hollow(const MapDraft&, const SceneBrush&, int thickness,
                                       ShellDirection direction = ShellDirection::Inward);
    static std::optional<PrimitiveParameters> identifyPrimitive(const MapDraft&, const BrushScene&, const BrushKeys&, bool preferIntegers);
    static Result<BrushReshape> resegmentPrimitive(const MapDraft&, const BrushScene&, const PrimitiveParameters&, int segments);
    static Result<BrushReshape> drag(const MapDraft&, const SceneBrush&, const QList<QVector3D>& handles,
                                     QVector3D delta,bool strict=true,bool weld=true,bool lockUv=false,bool mergeCoplanar=true);
    static Result<BrushReshape> cutSelection(const MapDraft&, const BrushScene&, const BrushKeys&,
                                             QVector3D start, QVector3D end, QVector3D extrusion, ClipSide);
    static Result<BrushReshape> dragSelection(const MapDraft&, const BrushScene&, const BrushKeys&,
                                              const QList<QVector3D>& handles, QVector3D delta,bool strict=true,bool weld=true,bool lockUv=false,bool mergeCoplanar=true);
    const std::optional<BrushScene>& selectionPreview() const { return preview_; }
    const BrushKeys& resultSelection() const { return selected_; }
    Result<bool> commit(MapDraft&) const;
    const QList<SceneBrush>& pieces() const { return pieces_; }

  private:
    friend class BrushStamp;
    // nullopt retains the source, a plan with zero pieces removes it.
    using ReshapeOne = std::function<Result<std::optional<BrushReshape>>(const SceneBrush&)>;
    static Result<BrushReshape> stageSelection(const MapDraft&, const BrushScene&, const BrushKeys&, const ReshapeOne&);
    MapReplacements replacements_;
    QSet<int> removedOwners_;
    std::optional<BrushScene> preview_;
    BrushKeys selected_;
    bool append_{};
    static Result<BrushReshape> prepare(const MapDraft&, int entity, int index, const QList<QByteArray>& pieces,
                                        bool append = false);
    QUuid document_;
    quint64 revision_{};
    int entity_{}, index_{};
    QByteArray bytes_;
    QList<SceneBrush> pieces_;
};
QList<QVector3D> brushCorners(const SceneBrush&);
bool isGeneratedTerrainBrush(QByteArrayView);
Result<MapDocument> terrainLayersForCompile(const MapDocument&);
} // namespace gams
