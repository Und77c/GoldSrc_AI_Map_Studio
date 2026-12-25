#pragma once
#include "core/map_core/draft.h"

namespace gams::fixtures {
// Synthetic test maps often need the ID of the single brush just converted.
inline Result<QPair<int, int>> bindBrush(MapDraft& draft, int owner, int index, const QString& classname) {
    const auto result = draft.convertBrushes({{owner, index}}, classname);
    if (!result) return result.error();
    return *result.value().cbegin();
}
} // namespace gams::fixtures
