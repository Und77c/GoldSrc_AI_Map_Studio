#pragma once
#include "brush_scene.h"

namespace gams {
// Display-only cross sections. Only extendAlongStroke produces a committable MAP edit.
struct StrokeDragMesh {
    QList<QList<QVector3D>> faces;
    QList<QPair<QVector3D,QVector3D>> edges;
    int sections{}, reusedSections{}; // Full workload before any display-only thinning, and cache hits.
};
// One previous sample only. Height depends on distance along the entire path.
struct StrokeDragCache {
    struct Section {
        QVector3D center, across;
        float distance{};
        QList<QList<QVector3D>> fronts;
    };
    QUuid document;
    quint64 revision{};
    BrushKeys keys;
    QVector3D origin, normal;
    QList<Section> sections;
};
Result<StrokeDragMesh> previewStrokeDrag(const MapDraft&, const BrushScene&, const BrushKeys&,
                                         const QList<QPointF>& path, double pickDistance,
                                         StrokeDragCache* cache = nullptr, int activePoint = -1);
} // namespace gams
