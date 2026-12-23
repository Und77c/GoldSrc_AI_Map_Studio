#pragma once
#include "brush_scene.h"
#include <QDialog>

namespace gams {
inline int kitModule(const QString& type, bool hasTargets) {
    if (type.contains("button") || type=="trigger_auto" || type=="trigger_multiple" ||
        type=="trigger_once") return 0;
    if (type.startsWith("game_counter") || type=="multi_manager" ||
        type=="trigger_changetarget" || type=="trigger_relay" || hasTargets) return 1;
    return 2;
}
struct KitNode {
    int id;
    QString type, label;
    QStringList names, targets;
};
// Owned by the library dialog. Entity IDs refer only to this temporary draft.
struct KitGraph {
    QString prefix;
    QByteArray metadata;
    std::function<void(const QString&)> saved;
    std::function<QByteArray()> currentMetadata;
    std::unique_ptr<MapDraft> draft;
    BrushScene scene;
    QSet<QString> external;
    std::function<bool(int)> edit;
    std::function<void()> changed;
    std::function<void(const QList<KitNode>&)> summarize;
    std::function<void(int)> highlight, locate;
    std::function<void()> reload;
    std::function<void(int)> focus;
    bool editProperties(QDialog&, int id, const FgdCatalog&, const struct KitPropertyContext&);
    int exec(QDialog& dialog, QWidget& page, const FgdCatalog& catalog, const class ShapeLibrary& library);
};
}
