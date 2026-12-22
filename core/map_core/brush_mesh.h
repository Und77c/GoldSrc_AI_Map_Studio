#pragma once
#include "document.h"
#include <QVector3D>
#include <QPointF>
#include <optional>

namespace gams {
struct BrushSurface {
    QVector3D inward;
    float distance{};
    QList<QVector3D> vertices;
    QString texture;
    QVector3D u, v;
    QPointF shift;
    void setTextureMapping(const MapFace& face);
};
enum BrushDisplayGroup { NoDrawGroup = 1, HintGroup = 2, ClipGroup = 4, TriggerGroup = 8 };
int textureDisplayGroup(const QString& name);

struct BrushPolygon {
    QVector3D inward;
    float distance;
    QList<QVector3D> vertices;
};
// BSP partitions can include planes which touch only an edge or no longer bound the cell.
bool meshBspCell(QList<BrushPolygon>& planes, QVector3D& low, QVector3D& high);
bool meshBrushPlanes(const MapBrush& brush, QList<BrushPolygon>& faces, QVector3D& low, QVector3D& high);
bool hasUnboundedBrushInterior(const MapBrush& brush);
std::optional<double> convexBrushVolume(const MapBrush& brush);
// Input brushes are closed convex MAP solids. The caller filters selection and ownership.
QList<int> fullyCoveredBrushFaces(const MapBrush& brush, QList<const MapBrush*> neighbors);
enum class HollowIssue { None, InvalidSolid, Opening, Overlap, Outside };
// The walls are successive plane cuts. Only shared terrain faces may touch the cavity.
struct HollowBoundary {
    const MapBrush& outer;
    const MapBrush* cavity; // null for an uncut, solid terrain toe
    QList<int> sharedFaces;
    HollowIssue check(const QList<MapBrush>& walls) const;
};
// Only a fully matched vertical side may be left open between terrain columns.
bool validHollowTerrain(const QMap<int,MapBrush>& columns, QList<QPair<int,int>> perimeter);
std::array<QVector3D, 2> classicTextureBasis(QVector3D normal);
std::array<std::array<double,3>,2> textureVectors(const MapFace& face,QVector3D normal);
}
