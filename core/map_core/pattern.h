#pragma once
#include "primitive_profile.h"
#include <QPainterPath>
#include <QImage>

namespace gams {
// Image coordinates run right and down. The editor anchor is the centre of the ink bounds.
struct PatternDesign {
    QPainterPath path;
    PrimitivePoint anchor{};
    int axis = 2;
    double height = 128, depth = 16, wallWidth = 0;
    bool integerPoints = false;
};
QPainterPath bitmapPattern(const QImage& image, int resolution);
Result<QList<PrimitiveSolid>> patternGeometry(const PatternDesign&);
} // namespace gams
