#pragma once
#include "brush_scene.h"
#include "brush_rotation.h"
#include <QMap>

namespace gams {
struct ComponentTransform {
    QVector3D offset, degrees;
    QVector3D scale{1, 1, 1};
    bool lockMove{true},lockScale{true};
    std::optional<QVector3D> pivot;
    QString texture;
    BrushShear shear;
    BrushLinearTransform linear() const { return {BrushRotation::xyz(degrees), scale, shear}; }
};
enum class BrushAlignment { Minimum, Center, Maximum };
class BrushSelection {
  public:
    static Result<bool> erase(MapDraft&, const BrushScene&, const BrushKeys&);
    static Result<bool> replaceWithModels(MapDraft&, const BrushScene&, const BrushKeys&,
                                          const QByteArray& models, int count);
    static Result<bool> setGroup(MapDraft&, const BrushScene&, const BrushKeys&, QUuid group);
    static Result<bool> transformComponents(MapDraft&, const BrushScene&, const BrushKeys&,
                                            const ComponentTransform&);
    static Result<bool> transformComponents(MapDraft&, const BrushScene&, const BrushKeys&,
                                            const ComponentTransform&, BrushScene* prepared, const QSet<int>& points = {});
    static Result<bool> align(MapDraft&, const BrushScene&, const BrushKeys&, int axis, BrushAlignment,bool lock=true);
    static Result<bool> mirror(MapDraft&, const BrushScene&, const BrushKeys&, int axis,bool lock=true);
    static Result<bool> transform(MapDraft&, const BrushScene&, const BrushKeys&, QVector3D delta,
                                  int horizontal, int vertical, int quarterTurns,bool lock=true,
                                  BrushScene* prepared=nullptr, const QSet<int>& points = {});
    // A false value requests the general path for unsupported formats or selections.
    static Result<bool> translateWorld(MapDraft&, const MapDocument& source, const BrushKeys* selection,
                                       QVector3D delta, bool append, bool lock,
                                       const BrushScene* previous=nullptr, BrushScene* prepared=nullptr);

  private:
    static Result<bool> transformWorld(MapDraft&, const MapDocument&, const BrushKeys*, QVector3D,
                                       bool, bool, const BrushScene*, BrushScene*, QVector3D, QVector3D,
                                       const MapReplacements& following = {});
    friend class BrushClipboard;
    friend struct EditorLayers;
    friend class EditorPaths;
    friend class BrushReshape;
    using Replacements = MapReplacements;
    static Result<bool> stageTransform(const MapDraft&, const SceneBrush&, QVector3D delta,
                                       const BrushLinearTransform&, QVector3D pivot, Replacements&,
                                       bool fitClassic = false,bool lockMove=true,bool lockScale=true,const QString& texture={},
                                       QHash<qsizetype,MapDocument>* checked=nullptr);
    static Result<bool> commitValidated(MapDraft&, const Replacements&, QString reason,
                                        const QSet<int>& removedOwners, int appendedOwners,
                                        const QHash<qsizetype,MapDocument>& checked);
    static Result<bool> commit(MapDraft&, const Replacements&, QString reason,
                               const QSet<int>& removedOwners = {}, int appendedOwners = 0);
};
} // namespace gams
