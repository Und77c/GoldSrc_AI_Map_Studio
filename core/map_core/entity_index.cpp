#include "entity_index.h"
#include "core/bsp_core/bsp.h"

namespace gams {
EntityIndex::Role EntityIndex::role(const QString& key, const QString& value, const FgdField* field) {
    if (value.isEmpty())
        return None;
    const auto type = field && !field->ambiguous ? field->type : QString();
    if (key == "targetname" || type == "target_source")
        return Definition;
    if (EntityField{key, value}.isReference() || type == "target_destination")
        return Reference;
    return None;
}
EntityIndex::EntityIndex(const MapDraft& draft, const FgdCatalog& catalog) {
    const auto& records = draft.document().entities();
    entities.reserve(records.size());
    for (int id = 0; id < records.size(); ++id) {
        const auto classname = draft.firstValue(draft.entityIdAt(id), "classname");
        const auto cls = catalog.classes().constFind(classname.toLower());
        QString kind;
        if (classname == "worldspawn")
            kind = "World";
        else if (!records[id].brushes.isEmpty() ||
                 (cls != catalog.classes().cend() && cls->kind == "solidclass"))
            kind = "Solid";
        else if (classname.isEmpty())
            kind = "Unknown";
        else
            kind = "Point";
        QStringList names;
        for (int row = 0; row < records[id].pairs.size(); ++row) {
            const auto& pair = records[id].pairs[row];
            const auto key = draft.display(pair.key), value = draft.display(pair.value);
            auto relation = role(key, value, catalog.field(classname, key));
            if (key == "targetname")
                names << value;
            if (relation == Definition)
                definitions[value].append({id, row});
            if (relation == Reference && !value.startsWith('!'))
                references[value].append({id, row});
        }
        entities.append({classname, names.join(" | "), kind});
    }
}
} // namespace gams
