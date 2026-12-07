#pragma once
#include "primitive_profile.h"

namespace gams {
// Each longitudinal span contains four bands of two triangular prisms.
bool terrainStripJoined(const QList<PrimitiveSolid>& solids, qsizetype spans, bool closed);
}
