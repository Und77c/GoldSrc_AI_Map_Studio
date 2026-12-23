#pragma once
#include "brush_clipboard.h"
#include "core/map_core/entity_index.h"

class QWidget;
namespace gams {
inline constexpr auto mapChainMime = "application/x-gams-map-entity-chain";
struct GraphCopy {
    struct Field {
        MapSpan span;
        QByteArray name;
        bool definition;
    };
    QByteArray bytes;
    QList<Field> fields;
    QVector3D center, offset;
    int entities{}, brushes{};
};
Result<GraphCopy> captureGraphCopy(const MapDraft&, const FgdCatalog&, const QSet<int>& ids);
Result<BrushClipboard> prepareGraphCopy(const GraphCopy&, const MapDraft&, const FgdCatalog&);
Result<BrushClipboard> prepareMapChain(const QByteArray&, const MapDraft&, const FgdCatalog&);
std::optional<QVector3D> askGraphPlacement(QWidget& parent, const GraphCopy&);
} // namespace gams
