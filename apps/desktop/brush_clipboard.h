#pragma once
#include "brush_stamp.h"
#include <cmath>
#include <functional>
#include <stop_token>
#include <future>

namespace gams {
struct PasteSeries {
    static constexpr int maxCopies = 1024;
    int copies{1};
    QVector3D offset, degrees;
    bool rotatePointAngles{true}, preserveMissingAngles{}, relinkClones{};
};
struct PastedSelection {
    BrushKeys brushes;
    int lastPoint{-1};
    QSet<int> points;
};
struct PastePreview {
    using Edge = QPair<QVector3D, QVector3D>;
    QList<Edge> sourceEdges, edges;
    QList<QVector3D> sourcePoints, points;
    bool boundsOnly{};
};
// Portable MAP fragment. Row zero carries world geometry. A selection may also contain points.
class BrushClipboard {
  public:
    // In-process whole-world copy: the extent is known before the moved
    // document is ready. Only a placement worker may consume its snapshot.
    static BrushClipboard movingWorld(std::shared_future<std::shared_ptr<MapDraft>>, BrushKeys,
                                      QVector3D low, QVector3D high);
    bool localWorld() const { return movedWorld.valid(); }
    // A key with index -1 identifies a point in a viewport selection.
    static Result<BrushClipboard> capture(const MapDraft&, const BrushKeys&);
    static Result<BrushClipboard> read(const QByteArray&, std::stop_token stop = {});
    static Result<BrushClipboard> readSelection(const QByteArray&);
    static Result<BrushClipboard> readAssembly(const QByteArray&);
    bool isAssembly() const { return assembly_; }
    // Optional library-only view data. Never part of the MAP payload.
    const QByteArray& kitMetadata() const { return kitMetadata_; }
    void setKitMetadata(QByteArray data) { kitMetadata_ = std::move(data); }
    const QList<QVector3D>& previewPoints() const { return points; }
    static Result<BrushClipboard> fromSingleBrush(const QByteArray&);
    static Result<BrushClipboard> fromPoint(const QByteArray&);
    PastePreview previewSeries(const PasteSeries&) const;
    Result<PastedSelection> pasteSeries(MapDraft&, const PasteSeries&, const BrushScene* previous=nullptr,
                                       BrushScene* prepared=nullptr) const;
    Result<PastedSelection> pasteCut(MapDraft&, const PasteSeries&, const BrushKeys& originals, int originalPoint) const;
    QByteArray bytes() const { return source.originalBytes(); }
    QVector3D center() const { return anchor; }
    // Keep adjoining passage portals aligned even when a bend moves the bounding box.
    void setPlacementCenter(QVector3D center) {
        for (int i = 0; i < 3; ++i) extent[i] += std::abs(anchor[i] - center[i]);
        anchor = center;
    }
    QVector3D halfSize() const { return extent; }
    void appendPreview(BrushScene&) const;
    const BrushKeys& previewKeys() const { return ghosts; }
    bool canVaryTerrain() const;
    using TerrainTriangle = std::array<PrimitivePoint, 3>;
    QList<TerrainTriangle> terrainSurface(std::stop_token stop = {}) const;
    Result<BrushClipboard> moveTerrainPoint(PrimitivePoint point, int delta, std::stop_token stop = {}) const;
    Result<BrushClipboard> levelTerrain() const;
    Result<BrushClipboard> terrainVariation(quint32 seed, std::stop_token stop = {}) const;
    Result<BrushKeys> paste(MapDraft&, QVector3D delta) const;

  private:
    Result<BrushClipboard> rewriteTerrain(const QList<TerrainTriangle>& surface,
                                         const std::function<double(const PrimitivePoint&)>& height,
                                         std::stop_token stop) const;
    enum class Fragment { Brushes, Selection, Assembly };
    static Result<BrushClipboard> readFragment(const QByteArray&, std::stop_token, Fragment);
    Result<PastedSelection> pasteCopies(MapDraft&, const PasteSeries&, bool movingFirst) const;
    Result<bool> appendCopy(const MapDraft&, int world, QVector3D delta, const BrushRotation&, const PasteSeries&,
                            const QHash<QByteArray,QByteArray>& names, QByteArray& worldBrushes, QByteArray& owners) const;
    explicit BrushClipboard(MapDocument doc) : source(std::move(doc)) {}
    std::shared_future<std::shared_ptr<MapDraft>> movedWorld;
    MapDocument source;
    QList<BrushStamp> stamps;
    QList<QVector3D> points;
    bool assembly_{};
    QByteArray kitMetadata_;
    BrushKeys ghosts;
    QVector3D anchor, extent;
};
} // namespace gams
