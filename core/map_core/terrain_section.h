#pragma once
#include "primitive_profile.h"
#include <QByteArray>

namespace gams {
struct PassageAdjustment {
    int offset{}, widthPercent{100}, rise{};
    bool operator==(const PassageAdjustment&) const = default;
};
// Five interior cross-sections. Both portal profiles are immutable.
using PassageProfile = std::array<PassageAdjustment, 5>;
struct CurvedRoad {
    int radius{256}, width{128}, thickness{32}, segments{12};
    int turn{90}, incline{};
    int straightLength{}; // Zero uses a circular baseline.
    PassageProfile points{};
};
struct RoadStation {
    std::array<PrimitivePoint,5> top;
    int control{}; // 1..5 for user controls, 0 for interpolated stations or endpoints.
};
Result<QList<RoadStation>> roadStations(const CurvedRoad&);
Result<QList<PrimitiveSolid>> curvedRoadGeometry(const CurvedRoad&);
Result<QByteArray> curvedRoadMap(const CurvedRoad&);
struct RiverAdjustment {
    int offset{}, widthPercent{100}, depthPercent{100};
    bool operator==(const RiverAdjustment&) const = default;
};
struct RiverProfile {
    bool natural{true};
    std::array<RiverAdjustment,5> points{};
};
struct RiverStation {
    std::array<PrimitivePoint,7> top;
    int control{};
};
Result<QList<RiverStation>> riverStations(bool bend, int length, int width, int height,
                                         const RiverProfile& profile = {});
Result<QList<PrimitiveSolid>> riverBedGeometry(bool bend, int length, int width, int height,
                                              const RiverProfile& profile = {});
Result<QByteArray> riverBedMap(bool bend, int length, int width, int height, const RiverProfile& profile = {});
enum class TerrainSection { Tunnel, Cave, RiverBend, StraightRiver };
struct PassageStation {
    int y, left, right, floor;
};
using PassagePlan = std::array<PassageStation, 7>;
PassagePlan passagePlan(TerrainSection section, const PassageProfile& profile);
Result<QList<PrimitiveSolid>> terrainSectionGeometry(TerrainSection section, const PassageProfile& profile);
Result<QByteArray> terrainSectionMap(TerrainSection section, const PassageProfile& profile);
Result<QList<PrimitiveSolid>> terrainSectionGeometry(TerrainSection section);
Result<QByteArray> terrainSectionMap(TerrainSection section);
} // namespace gams
