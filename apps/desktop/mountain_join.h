#pragma once
#include "selection_curve.h"

namespace gams {
class MapEditor;
struct MountainJoin {
    QByteArray practiceMap;
    SelectionCurve preview;
    int horizontal{}, vertical{}, count{};
    bool example{};
};
bool isMountainPair(const MapDraft&, const BrushScene&, const BrushKeys& selected);
Result<MountainJoin> planMountainJoin(const MapDraft&, const BrushScene&, const BrushKeys& selected);

class MountainDemo {
  public:
    static Result<MountainJoin> prepare(MapEditor&);
    static void start(MapEditor&, const MountainJoin&);
  private:
    static void framePractice(MapEditor&);
};
} // namespace gams
