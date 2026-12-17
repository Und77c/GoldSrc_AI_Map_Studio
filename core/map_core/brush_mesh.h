#pragma once
#include "document.h"
#include <QVector3D>
#include <optional>

namespace gams {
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
std::array<QVector3D, 2> classicTextureBasis(QVector3D normal);
std::array<std::array<double,3>,2> textureVectors(const MapFace& face,QVector3D normal);
}
