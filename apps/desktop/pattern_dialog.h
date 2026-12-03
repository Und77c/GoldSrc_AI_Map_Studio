#pragma once
#include "core/map_core/pattern.h"
#include <optional>

class QWidget;
namespace gams {
std::optional<PatternDesign> choosePattern(QWidget* parent, PatternDesign placement);
}
