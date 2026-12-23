#pragma once
#include "entity_graph_layout.h"
#include "entity_library.h"
#include <QSettings>

namespace gams {
struct GraphKitSelection {
    QSet<int> ids;
    QSet<int> neighbours;
    QSet<int> connected;
    graph_layout::Preferences view;
    QString prefix, description;
};
struct GraphKitSource {
    std::function<QString(int)> label;
    std::function<Result<BrushClipboard>(const QList<int>&)> capture;
    std::function<bool()> stillCurrent;
};
QString saveGraphKit(QWidget& parent, const ShapeLibrary& library, const FgdCatalog& catalog,
                     const GraphKitSelection& selection, const GraphKitSource& source);
QString saveGraphKit(QWidget& parent, const ShapeLibrary& library, const MapDraft& draft,
                     const FgdCatalog& catalog, const GraphKitSelection& selection,
                     const std::function<bool()>& stillCurrent);
QByteArray kitGraphMetadata(const graph_layout::Preferences&, const QList<int>& ids, const QString& description);
graph_layout::Preferences kitGraphLayout(const QByteArray& metadata, const QList<int>& ids);
QString kitDescription(const QByteArray& metadata);
void applyKitLayout(QSettings&, const MapDraft&, const QByteArray&, const PastedSelection&);
}
