#pragma once
#include "core/map_core/draft.h"

class QWidget;
namespace gams {
class FgdCatalog;
struct BrushScene;
struct GraphCreation {
    QString type, origin;
    BrushKeys brushes;
};
std::optional<GraphCreation> pickGraphEntity(QWidget& parent, const MapDraft& draft, const FgdCatalog& catalog,
                                             const BrushScene& scene, const BrushKeys& selected,
                                             std::optional<int> sender);
} // namespace gams
