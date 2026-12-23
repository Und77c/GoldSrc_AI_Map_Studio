#pragma once
#include "core/map_core/entity_index.h"
#include "core/map_core/entity_link.h"

namespace gams {
// The browser and graph must resolve the same raw BSP names, including timed outputs.
struct BspTarget {
    QString definition, reference;
    bool timed{};
};

inline BspTarget bspTarget(const QString& type, const QString& key, const QString& value,
                           const FgdCatalog* catalog) {
    const auto lower = key.toLower();
    const auto role = EntityIndex::role(lower, value, catalog ? catalog->field(type, key) : nullptr);
    if (role == EntityIndex::Definition) return {value, {}};
    BspTarget result;
    if (role == EntityIndex::Reference || lower == "lasertarget" ||
        lower == "lightningstart" || lower == "lightningend")
        result.reference = value;
    else if (type == "multi_manager") {
        result.reference = managerOutputTarget(key);
        result.timed = true;
    }
    if (result.reference.startsWith('!') || result.reference.contains('*') || result.reference.contains('?'))
        result.reference.clear();
    return result;
}
} // namespace gams
