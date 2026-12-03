#pragma once
#include "primitive_profile.h"
#include <QPointF>
#include <QUuid>

namespace gams {
enum class StrokeTerrain { None, Mountain, Cliff };
struct FreehandStroke {
    QList<QPointF> points;
    int axis = 2;
    double base = 0, depth = 64, width = 16;
    double tolerance = 1, grid = 0;
    bool closed = false, integerPoints = false;
    bool fillClosed = true;
    double smoothing = 0; // Fraction of corner rounding, from 0 to 1.
    StrokeTerrain terrain = StrokeTerrain::None;
    int terrainSegments = 8;
    quint32 seed = 0;
    QList<double> pointHeights; // Crest above the base per editable control. Empty or zero means automatic.
    bool pointsAreControls = false; // The editor has finished sampling and simplifying the stroke.
    bool operator==(const FreehandStroke&) const = default;
};
struct StoredRidge {
    FreehandStroke stroke;
    QString texture;
    bool valve220{}, faceAxes{};
    double textureScale = 1.;
    int owner = -1, first = -1, count = 0;
    QUuid document;
    quint64 revision{};
};
QList<QPointF> freehandControlPoints(const FreehandStroke&);
// For editable terrain, optionally return the actual crest vertex for each control in stroke order.
Result<QList<PrimitiveSolid>> freehandGeometry(const FreehandStroke&, QList<PrimitivePoint>* crestHandles = nullptr);
} // namespace gams
