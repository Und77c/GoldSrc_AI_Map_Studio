#pragma once
#include "brush_clipboard.h"
#include "core/map_core/terrain_section.h"

namespace gams {
enum class TerrainKind { Auto, Object, Mountain, Cliff, Road, Ramp, River, Tunnel, Cave };
QString terrainKindName(TerrainKind kind);
QByteArray terrainKindId(TerrainKind kind);
TerrainKind terrainKindFromId(QByteArrayView id);
TerrainKind detectTerrain(const BrushClipboard& clip);

// Values are relative to the immutable saved fragment, never to a previous preview.
struct CustomTerrain {
    TerrainKind kind{TerrainKind::Object};
    int axis{}, length{100}, width{100}, height{100}, incline{};
    PassageProfile points{};
    RiverProfile river{};
    std::array<PrimitivePoint,7> sections{}; // left edge, right edge, surface height
    double span{}, relief{};
    bool columns{}, flatSurface{}, scaleVertical{};
    double surfaceHeight(double z, double widthFactor, double depthFactor, double lift,
                         double bankWeight = 1.) const;
};
CustomTerrain describeTerrain(const BrushClipboard& clip, TerrainKind kind, int axis = -1);
Result<BrushClipboard> reshapeTerrain(const BrushClipboard&,const CustomTerrain&,std::stop_token stop = {});
} // namespace gams
