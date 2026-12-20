#pragma once
#include "catalog.h"

namespace gams {
// The caller checks that both declarations belong to the same resource.
bool reconcileBundledField(const FgdClass& owner, FgdField& current, const FgdField& incoming);
} // namespace gams
