#pragma once
#include "core/mdl_core/model.h"
#include "core/spr_core/sprite.h"
#include <variant>

namespace gams {
using VisualPreview = std::variant<mdl::Model, spr::Sprite, Error>;
VisualPreview loadVisualPreview(const QString& path);
QString visualPreviewWarning(const VisualPreview& preview, const QString& path);
} // namespace gams
