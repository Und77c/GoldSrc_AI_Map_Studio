#pragma once
#include <QList>
#include <array>
#include "core/project/result.h"

namespace gams {
enum class BrushPrimitive;
enum class RockProfile { Boulder, Cut, LegacyPointed };
const char* primitiveTag(BrushPrimitive shape);
struct TerrainSectionProfile {
    double ridgeOffset;
    std::array<double,5> heights;
};
std::array<double,6> terrainPhases(quint32 seed);
TerrainSectionProfile terrainSectionProfile(bool cliff, double u, const std::array<double,6>& phase, bool closed);
using PrimitivePoint = std::array<double, 3>;
using PrimitiveFace = QList<PrimitivePoint>;
using PrimitiveSolid = QList<PrimitiveFace>;
// Ordered, inward-facing polygons. An arch consists of adjacent convex solids.
Result<QList<PrimitiveSolid>> primitiveGeometry(BrushPrimitive shape, PrimitivePoint low, PrimitivePoint high,
                                                int drawAxis, int sides, bool integerPoints, quint32 seed = 0,
                                                RockProfile rockProfile = RockProfile::Boulder);
} // namespace gams
