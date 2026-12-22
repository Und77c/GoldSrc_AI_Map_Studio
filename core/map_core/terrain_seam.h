#pragma once
#include "primitive_profile.h"

namespace gams {
// Each band contains two triangular prisms. Roads use four bands and riverbeds use six.
bool terrainStripJoined(const QList<PrimitiveSolid>& solids, qsizetype spans, bool closed, int bands = 4);
}
