#pragma once
#include "shape_library.h"
#include <functional>

class QWidget;
namespace gams {
std::optional<BrushClipboard> chooseLibraryShape(QWidget*, const ShapeLibrary&,
                                                 const std::function<Result<bool>(QString, QString)>& saveSelection);
} // namespace gams
