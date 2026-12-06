#pragma once
#include "core/bsp_core/visibility.h"
#include "editor_render.h"
#include <optional>

namespace gams::lab {
struct PortalPath {
    QList<int> regions;
    QList<int> portals; // Polygon indices in traversal order.
};
struct Overlay {
    QList<QList<QVector3D>> paths;
    bool closed{};
    int regionCount{};
    QList<QPair<int, int>> portalRegions; // Endpoint IDs in the same file order as paths.
    QList<QList<int>> incidentPortals;
    int neighborAcross(int portal, int region) const;
    std::optional<PortalPath> shortestPortalPath(int start, int end) const;
};
Result<Overlay> parseOverlay(const QByteArray& bytes, bool portal);
struct Candidate {
    FaceKey key; // Point entities use -1 for both brush and face.
    float distance;
};
QList<Candidate> pickStack(const BrushScene&, const EditorCamera&, QSize, QPoint);
using gams::BspWorld;
using gams::Visibility;
} // namespace gams::lab
