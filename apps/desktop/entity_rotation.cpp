#include "entity_rotation.h"
#include "core/fgd/catalog.h"
#include <cmath>

namespace gams {
EntityRotation EntityRotation::read(const MapDraft& draft, int id, const FgdCatalog& catalog, bool invertModelPitch) {
    const auto type = draft.firstValue(id, "classname");
    EntityRotation result;
    result.light = type == "light_spot" || type == "light_environment";
    result.invertPitch = result.light || invertModelPitch;
    auto angles = draft.firstValue(id, "angles");
    auto angle = draft.firstValue(id, "angle");
    if (angles.isEmpty() && angle.isEmpty() && !result.light) {
        if (const auto* field = catalog.field(type, "angles")) angles = field->defaultValue.value_or(QString{});
        if (const auto* field = catalog.field(type, "angle")) angle = field->defaultValue.value_or(QString{});
    }
    const auto parsed = parseMapVector(angles.toLatin1());
    auto values = parsed ? parsed.value() : BrushRotation::Vec{0, angle.toDouble(), 0};
    if (result.light) {
        bool ok;
        const auto pitch = draft.firstValue(id, "pitch").toDouble(&ok);
        if (ok) values[0] = pitch;
    }
    result.xyz = {float(values[2]), float(result.invertPitch ? -values[0] : values[0]), float(values[1])};
    if ((!parsed || result.light) && (values[1] == -1 || values[1] == -2))
        result.xyz = {0, values[1] == -1 ? -90.f : 90.f, 0};
    return result;
}

Result<bool> EntityRotation::write(MapDraft& draft, int id, BrushRotation::Vec angles) const {
    if (invertPitch) angles[0] = -angles[0];
    // -1 and -2 have special meanings in legacy angle fields and directional lights.
    if (angles[1] < 0) angles[1] += 360.;
    const auto& fields = draft.document().entities()[draft.rowOfEntity(id)].pairs;
    QHash<QString, PairId> ids;
    for (int i = 0; i < fields.size(); ++i) {
        const auto key = draft.display(fields[i].key);
        if (!ids.contains(key)) ids.insert(key, draft.pairId(id, i));
    }
    QList<PairEdit> edits;
    auto set = [&](QString key, QString value) {
        const auto pair = ids.value(key);
        edits.append({pair ? PairAction::Set : PairAction::Append, id, pair, key, value});
    };
    if (ids.contains("angle") && !ids.contains("angles") &&
        std::abs(angles[0]) < 1e-8 && std::abs(angles[2]) < 1e-8) {
        set("angle", QString::number(angles[1], 'g', 9));
    } else {
        set("angles", QString::fromLatin1(mapVectorBytes(angles)));
        if (ids.contains("angle")) edits.append({PairAction::Remove, id, ids.value("angle"), {}, {}});
    }
    if (light) set("pitch", QString::number(angles[0], 'g', 9));
    return draft.apply(draft.revision(), edits);
}
}
