#pragma once
#include "brush_reshape.h"
#include "brush_rotation.h"

namespace gams {
// A self-contained MAP brush. It owns its source bytes after the author's document closes.
class BrushStamp {
  public:
    static Result<BrushStamp> read(const QByteArray& brushBytes);
    static Result<BrushStamp> capture(const MapDraft&, const SceneBrush&);
    QByteArray bytes() const;
    QVector3D center() const { return (mesh_.low + mesh_.high) * 0.5f; }
    Result<BrushReshape> place(const MapDraft&, int owner, QVector3D displacement) const;
    static Result<BrushReshape> turn(const MapDraft&, const SceneBrush&, int horizontal, int vertical,
                                     bool clockwise);

  private:
    friend class BrushSelection;
    friend class BrushClipboard;
    Result<QByteArray> placedBytes(const MapDraft&, int owner, QVector3D delta, QUuid newGroup,
                                   const BrushRotation& rotation = {},
                                   std::optional<QVector3D> pivot = {}) const;
    static Result<BrushStamp> fromParsed(const MapDocument& doc, const MapBrush& brush);
    MapDocument doc_;
    MapBrush brush_;
    SceneBrush mesh_;
    BrushStamp(const MapDocument& doc, const MapBrush& brush, SceneBrush mesh)
        : doc_(doc), brush_(brush), mesh_(std::move(mesh)) {}
    Result<QByteArray> transform(QVector3D displacement, const BrushLinearTransform&,
                                 std::optional<MapProjection> projection, std::optional<QVector3D> pivot = {},
                                 bool fitClassic = false,bool lockMove=true,bool lockScale=true) const;
};
} // namespace gams
