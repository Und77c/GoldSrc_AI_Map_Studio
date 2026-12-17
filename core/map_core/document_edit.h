#pragma once
#include "document.h"

namespace gams {
// Insert a newline-delimited brush block before the owner's closing brace.
// MapDraft checks the resulting brush count before publishing the snapshot.
Result<MapDocument> appendMapBrushes(const MapDocument& source, int row, const QByteArray& block);
} // namespace gams
