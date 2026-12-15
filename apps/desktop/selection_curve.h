#pragma once
#include "brush_scene.h"
#include <functional>

namespace gams {
enum class CurveRoute { Direct, SBend, Arc };
struct SelectionCurve {
    QByteArray brushes;
    QList<QPair<QVector3D, QVector3D>> edges;
    int swing{}; // Actual amplitude in map units for an S-bend.
};
Result<SelectionCurve> makeSelectionCurve(const MapDraft&, const SceneBrush& first, const SceneBrush* second,
                                          int radius, int segments, bool right,
                                          CurveRoute route = CurveRoute::Arc, int swing = 24);
struct StrokeSectorMaterials {
    QString fallbackTexture;
    bool terrain{};
    QList<QList<qsizetype>> solidHintFaces;
};
Result<QByteArray> curveSector(const SceneBrush&, const MapDocument&, const MapBrush&, const QList<QVector3D>& vertices,
                               QVector3D sourceCenter, QVector3D sectionCenter, float cosine, float sine,
                               StrokeSectorMaterials* strokeMaterials = nullptr);
Result<MapDocument> appendCurveBrushes(const MapDocument&, const QByteArray& brushes);

struct StrokeExtension {
    QByteArray bytes;
    QList<QList<QVector3D>> faces;
    QList<int> batchCounts;
    int owner{}, count{};
    QUuid document;
    quint64 revision{};
};
Result<StrokeExtension> extendAlongStroke(const MapDraft&, const BrushScene&, const BrushKeys&,
                                          const QList<QPointF>& path, double pickDistance,
                                          bool allowSolidHint = false, const QString& activeTexture = {},
                                          const std::function<bool()>& cancelled = {});
}
