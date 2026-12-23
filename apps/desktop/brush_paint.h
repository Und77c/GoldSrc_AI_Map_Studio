#pragma once
#include "brush_scene.h"

namespace gams {
// A paint operation keeps entity/brush indices. Validate geometry against
// the exact source document before sharing any cached polygon.
BrushScene buildAfterPaint(const MapDraft&, const MapDocument& before, BrushMeshCache&);
}
