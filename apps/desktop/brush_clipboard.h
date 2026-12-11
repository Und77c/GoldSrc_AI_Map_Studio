#pragma once
#include "brush_stamp.h"
#include <stop_token>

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
};
// Portable MAP fragment. Row zero carries world geometry, other rows carry brush entities.
class BrushClipboard {
  public:
    static Result<BrushClipboard> capture(const MapDraft&, const BrushKeys&);
    static Result<BrushClipboard> read(const QByteArray&, std::stop_token stop = {});
    static Result<BrushClipboard> fromSingleBrush(const QByteArray&);
    static Result<BrushClipboard> fromPoint(const QByteArray&);
    Result<PastedSelection> pasteSeries(MapDraft&, const PasteSeries&) const;
    Result<PastedSelection> pasteCut(MapDraft&, const PasteSeries&, const BrushKeys& originals, int originalPoint) const;
    QByteArray bytes() const { return source.originalBytes(); }
    QVector3D center() const { return anchor; }
    void appendPreview(BrushScene&) const;
    const BrushKeys& previewKeys() const { return ghosts; }
    bool canVaryTerrain() const;
    Result<BrushClipboard> terrainVariation(quint32 seed, std::stop_token stop = {}) const;
    Result<BrushKeys> paste(MapDraft&, QVector3D delta) const;

  private:
    Result<PastedSelection> pasteCopies(MapDraft&, const PasteSeries&, bool movingFirst) const;
    Result<bool> appendCopy(const MapDraft&, int world, QVector3D delta, const BrushRotation&, const PasteSeries&,
                            const QHash<QByteArray,QByteArray>& names, QByteArray& worldBrushes, QByteArray& owners) const;
    explicit BrushClipboard(MapDocument doc) : source(std::move(doc)) {}
    MapDocument source;
    QList<BrushStamp> stamps;
    BrushKeys ghosts;
    QVector3D anchor;
};
} // namespace gams
