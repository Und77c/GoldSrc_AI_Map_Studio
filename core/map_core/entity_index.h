#pragma once
#include "core/fgd/catalog.h"
#include "draft.h"

namespace gams {
struct EntitySummary {
    QString classname, targetname, kind;
};
struct FieldLocation {
    int entity, row;
};
class EntityIndex {
  public:
    EntityIndex() = default;
    EntityIndex(const MapDraft& draft, const FgdCatalog& catalog);
    QList<EntitySummary> entities;
    QHash<QString, QList<FieldLocation>> definitions, references;
    enum Role { None, Definition, Reference };
    static Role role(const QString& key, const QString& value, const FgdField* field);
};
} // namespace gams
