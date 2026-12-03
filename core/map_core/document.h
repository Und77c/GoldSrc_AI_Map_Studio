#pragma once
#include "core/project/result.h"
#include <QByteArray>
#include <QList>
#include <QMap>
#include <array>

namespace gams {
// Half-open byte offsets into one immutable MAP snapshot (including BOM and trivia).
struct MapSpan {
    qsizetype begin{}, end{};
};
using MapReplacements = QMap<qsizetype, QPair<MapSpan, QByteArray>>;
Result<QByteArray> rewriteMapSpans(QByteArrayView source, qsizetype base, const MapReplacements& changes);
enum class MapRegion { Known, Opaque, Damaged };
struct MapDiagnostic {
    MapRegion region;
    MapSpan span;
    QString code;
};
struct MapPair {
    MapSpan span, key, value; // key and value exclude their surrounding quotes.
};
enum class MapProjection { Classic, Valve220 };
struct MapFace {
    MapSpan span, texture;
    std::array<std::array<double, 3>, 3> points{};
    MapProjection projection{};
    std::array<std::array<double, 3>, 2> axes{}; // Valve 220 only.
    std::array<double, 2> shift{}, scale{};
    double rotation{};
};
struct MapBrush {
    MapSpan span;
    MapRegion region = MapRegion::Known;
    QList<MapFace> faces;
};
struct MapEntity {
    MapSpan span;
    MapRegion region = MapRegion::Known;
    QList<MapPair> pairs;
    QList<MapBrush> brushes;
};

class MapDocument {
  public:
    static Result<MapDocument> parse(QByteArrayView bytes);
    static Result<MapDocument> read(const QString& path);
    QByteArray originalBytes() const { return bytes_; }
    QByteArrayView view(MapSpan span) const;
    const QString& sha256() const { return sha256_; }
    const QList<MapEntity>& entities() const { return entities_; }
    const QList<MapDiagnostic>& diagnostics() const { return diagnostics_; }
    MapRegion region() const { return region_; }

  private:
    MapDocument() = default;
    static Result<MapDocument> parseOwned(QByteArray bytes);
    friend class MapParser;
    QByteArray bytes_;
    QString sha256_;
    QList<MapEntity> entities_;
    QList<MapDiagnostic> diagnostics_;
    MapRegion region_ = MapRegion::Known;
};
} // namespace gams
