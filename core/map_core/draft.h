#pragma once
#include "document.h"
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QUuid>
#include <functional>
#include <memory>
#include <optional>

class QTemporaryDir;
namespace gams {
// Entity and pair IDs survive history navigation. Abandoned IDs are never reallocated.
using PairId = quint64;
using BrushKeys = QSet<QPair<int, int>>; // Stable owner ID and brush index in the current revision.
using PointFields = QList<QPair<QString, QString>>;
struct FreehandStroke;
struct StoredRidge;
struct PatternDesign;
class PointStamp {
  public:
    static Result<PointStamp> read(const QByteArray& raw);
    const QByteArray& bytes() const { return raw_; }
    const std::array<double, 3>& origin() const { return origin_; }

  private:
    friend class MapDraft;
    QByteArray raw_;
    MapSpan originSpan_;
    std::array<double, 3> origin_{};
    qsizetype pairCount_{};
    PointStamp() = default;
};
using FaceKey = std::array<int, 3>; // Entity ID, brush index, face index in a single revision.
using FaceAxes = std::array<std::array<double, 3>, 2>;
FaceAxes rotatedTextureAxes(const FaceAxes& axes, double degrees);
struct FaceMapping {
    std::array<double, 2> shift, scale;
    std::optional<double> rotation;
    std::optional<FaceAxes> axes;
};
struct SurfaceEdit {
    FaceKey key;
    QString texture;
    std::optional<FaceMapping> mapping;
};
bool validBrushTexture(const QString& name);
enum class BrushPrimitive { Block, Wedge, Cylinder, Cone, Sphere, Rock, Arch, House, ArchedBridge, Cliff, Mountain };
struct LayoutPiece {
    BrushPrimitive shape;
    std::array<double, 3> low, high;
    int depthAxis{2}, sides{12};
};
enum class PairAction { Set, Append, Remove };
struct PairEdit {
    PairAction action;
    int entityId;
    PairId pairId;
    QString key, value;
};
struct DraftSnapshot {
    MapDocument document;
    QList<QList<PairId>> ids;
    QList<int> entityIds;
};
struct FieldChange {
    int entityId, entityRow;
    PairId pairId;
    int originalRow, currentRow; // -1 denotes an added or removed field.
    int originalEntityRow{-1};
};
class MapDraft {
  public:
    explicit MapDraft(MapDocument source, QString sourcePath = {});
    MapDraft& operator=(const MapDraft&) = delete;
    std::shared_ptr<MapDraft> forkForBrushEdit() const;
    Result<bool> commitBrushEdit(quint64 expectedRevision, MapDraft& prepared);
    const MapDocument& document() const { return current_.document; }
    const MapDocument& original() const { return original_; }
    quint64 revision() const { return revision_; }
    const QString& revisionReason() const { return revisionReason_; }
    const QString& sourcePath() const { return sourcePath_; }
    const QUuid& documentId() const { return documentId_; }
    bool dirty() const { return document().sha256() != savedHash_; }
    const QString& lastCopy() const { return lastCopy_; }
    Result<QString> stageTextureWad(const QString& name, const QByteArray& contents);
    bool ownsTemporaryWad(const QString& path) const;
    quint64 savedRevision() const { return savedRevision_; }
    bool canUndo() const { return !undo_.isEmpty(); }
    bool canRedo() const { return !redo_.isEmpty(); }
    void setUndoLimit(int levels);
    Result<bool> addBox(const std::array<double, 3>& low, const std::array<double, 3>& high,
                        const QString& texture);
    Result<bool> addPrimitive(BrushPrimitive shape, const std::array<double, 3>& low,
                              const std::array<double, 3>& high, int depthAxis, int sides,
                              const QString& texture);
    Result<bool> addPrimitive(BrushPrimitive shape, const std::array<double, 3>& low,
                              const std::array<double, 3>& high, int depthAxis, int sides,
                              const QString& texture, bool integerPoints,bool faceAxes=false, double textureScale=1., quint32 seed=0);
    Result<bool> addFreehand(const FreehandStroke&, const QString& texture, bool faceAxes=false, double textureScale=1.);
    Result<bool> appendStrokeExtension(const QUuid& document, quint64 revision, int owner,
                                       const QByteArray& brushes, int count) {
        return appendGeneratedBrushes(document, revision, owner, brushes, count);
    }
    Result<bool> appendGeneratedBrushes(const QUuid& document, quint64 revision, int owner,
                                        const QByteArray& brushes, int count);
    bool readRidge(int owner, int brush, StoredRidge& ridge) const;
    Result<bool> replaceRidge(const StoredRidge& original, const FreehandStroke& stroke);
    Result<bool> addPattern(const PatternDesign&, const QString& texture, bool faceAxes=false, double textureScale=1.);
    Result<bool> addLayout(const QList<LayoutPiece>& parts, const QString& texture,
                           const QList<PointFields>& points = {});
    Result<bool> paintBrush(int entity, int brush, const QString& texture);
    Result<bool> paintFace(int entity, int brush, int face, const QString& texture,
                           std::optional<FaceMapping> mapping = {});
    Result<bool> paintFaces(quint64 expectedRevision, const QList<SurfaceEdit>& edits);
    Result<bool> paintFacesWithWadField(quint64 expectedRevision, const QList<SurfaceEdit>& edits, const PairEdit& wad);
    Result<int> replaceTexture(quint64 expectedRevision, const QString& from, const QString& to);
    Result<BrushKeys> convertBrushes(const BrushKeys& selected, const QString& destinationClass);
    Result<std::pair<int, int>> convertBrush(int entity, int brush, const QString& destinationClass);
    Result<bool> moveBrush(int entityId, int index, const std::array<double, 3>& delta);
    Result<bool> transformBrush(int entityId, int index, const std::array<double, 3>& anchor,
                                const std::array<double, 3>& scale, const std::array<double, 3>& delta,
                                const QString& newTexture = {});
    Result<bool> removeBrush(int entityId, int index);
    Result<bool> repairBrushSource(int entityId, int index, const QByteArray& replacement);
    bool undo();
    bool redo();
    QList<FieldChange> changes() const;
    bool editable(int entity) const;
    bool acceptsFragmentEncoding(QByteArrayView bytes) const { return !utf8_ || bytes.isValidUtf8(); }
    int entityIdAt(int row) const { return current_.entityIds.value(row, -1); }
    int rowOfEntity(int id) const;
    Result<bool> removePoint(int id);
    Result<bool> removeEntity(int id);
    // Remove the receiver and its now-orphaned incoming fields in one history step.
    Result<bool> removeGraphEntity(quint64 expected, int id, bool keepBrushes, const QList<PairEdit>& references);
    Result<bool> removeGraphEntities(quint64 expected, const QSet<int>& ids, bool keepBrushes,
                                     const QList<PairEdit>& references);
    Result<int> pastePoint(const PointStamp& stamp, const std::array<double, 3>& origin);
    PairId pairId(int entity, int row) const {
        const int index = rowOfEntity(entity);
        return index < 0 ? 0 : current_.ids.at(index).value(row, 0);
    }
    QString display(MapSpan span) const;
    QString firstValue(int entity, const QString& key) const;
    Result<bool> apply(quint64 expectedRevision, const QList<PairEdit>& edits);
    // Validate the exact transaction on a disposable copy, preserving stable IDs.
    Result<MapDocument> preview(quint64 expectedRevision, const QList<PairEdit>& edits) const;
    Result<int> createPoint(quint64 expectedRevision, const QList<QPair<QString, QString>>& explicitFields);
    // Append a point or bind world brushes, optionally wiring the new receiver in the same history step.
    Result<int> createGraphEntity(quint64 expectedRevision, const QString& type, const QString& origin,
                                  const BrushKeys& brushes, std::optional<int> sender = {});
    // Bounded append-only batch. Preview preserves allocated IDs but never publishes to this draft.
    Result<std::shared_ptr<const MapDraft>> previewPoints(quint64 expectedRevision,
                                                        const QList<PointFields>& points) const;
    Result<QList<int>> createPoints(quint64 expectedRevision, const QList<PointFields>& points);
    // Notifications include commits and history navigation.
    using HistorySink = std::function<void(quint64, const DraftSnapshot&, const DraftSnapshot&)>;
    void setHistorySink(HistorySink sink) { history_ = std::move(sink); }

  private:
    MapDraft(const MapDraft&) = default;
    friend class PendingMapCopy;
    friend class BrushReshape;
    friend class BrushSelection;
    friend class BrushClipboard;
    bool step(QList<DraftSnapshot>& from, QList<DraftSnapshot>& to);
    Result<QByteArray> encode(const QString& text) const;
    int originalEntityRow(int id) const;
    Result<bool> patchBrush(int id, int index, const QByteArray& replacement, int extraBrushes = 0, int replaceCount = 1);
    void publish(DraftSnapshot next, PairId nextId, QString reason = {});
    MapDocument original_;
    DraftSnapshot current_;
    QList<QList<PairId>> originalIds_;
    QList<int> originalEntityIds_;
    QList<DraftSnapshot> undo_, redo_;
    int undoLimit_{64};
    const QUuid documentId_ = QUuid::createUuid();
    QString sourcePath_, openedCanonical_, savedHash_, lastCopy_;
    quint64 savedRevision_{};
    PairId nextId_{1};
    int nextEntityId_{};
    quint64 revision_{};
    QString revisionReason_{"open"};
    bool utf8_{}, rootLocked_{};
    HistorySink history_;
    // Snapshots used for background saves keep all undoable texture versions alive.
    std::shared_ptr<QTemporaryDir> textureScratch_;
};
} // namespace gams
