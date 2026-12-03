#include "repair.h"
#include "explanation.h"
#include <QCryptographicHash>
#include <QJsonDocument>

namespace gams::ai {
Result<QJsonObject> repairBatchContext(const QJsonObject& evidence, const QJsonArray& entities,
                                       const QStringList& findingIds) {
    const auto projection = explanationContext(evidence, entities, findingIds);
    if (!projection)
        return projection.error();
    auto context = projection.value();
    auto fields = context.value("fields").toArray();
    for (int i = 0; i < fields.size(); ++i) {
        auto field = fields[i].toObject();
        field["fieldId"] =
            QString("%1:%2").arg(field.value("entityId").toInt()).arg(field.value("pairId").toString());
        fields[i] = field;
    }
    context["fields"] = fields;
    context["workflow"] = "batch_repair_v1";
    context.remove("evidenceHash");
    context["evidenceHash"] =
        QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(context).toJson(QJsonDocument::Compact),
                                                     QCryptographicHash::Sha256)
                                .toHex());
    return context;
}
QJsonObject proposeRepairBatch(Broker& broker, const QJsonObject& context, const QJsonObject& response) {
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto current = broker.dispatch(broker.envelope(id + "-current", "map.describe"));
    if (current.contains("error"))
        return current;
    if (response.size() != 3 || !response.value("evidenceHash").isString() ||
        response.value("evidenceHash") != context.value("evidenceHash") ||
        !response.value("reason").isString() || response.value("reason").toString().trimmed().isEmpty() ||
        response.value("reason").toString().size() > 512 || !response.value("values").isArray())
        return failure("INVALID_BATCH_REPAIR");
    const auto fields = context.value("fields").toArray(), values = response.value("values").toArray();
    if (fields.isEmpty() || fields.size() > 16 || values.size() != fields.size())
        return failure("BATCH_COVERAGE_MISMATCH");
    QHash<QString, QString> replacements;
    for (const auto& value : values) {
        const auto item = value.toObject();
        const auto fieldId = item.value("fieldId").toString();
        if (item.size() != 2 || !item.value("fieldId").isString() || fieldId.isEmpty() ||
            replacements.contains(fieldId) || !item.value("value").isString() ||
            item.value("value").toString().size() > 4096)
            return failure("INVALID_BATCH_REPAIR");
        replacements.insert(fieldId, item.value("value").toString());
    }
    QJsonArray ops;
    for (const auto& value : fields) {
        const auto field = value.toObject();
        const auto fieldId = field.value("fieldId").toString();
        if (!replacements.contains(fieldId))
            return failure("BATCH_COVERAGE_MISMATCH");
        ops.append(QJsonObject{{"op", "SetValue"},
                               {"entityId", field.value("entityId")},
                               {"pairId", field.value("pairId")},
                               {"expected", field.value("value")},
                               {"value", replacements.take(fieldId)}});
    }
    if (!broker.bindRepairBatch(context))
        return failure("REPAIR_EVIDENCE_MISMATCH");
    return broker.dispatch(broker.envelope(
        id, "map.propose",
        {{"baseRevision", context.value("revision")}, {"reason", response.value("reason")}, {"ops", ops}}));
}
QJsonObject proposeRepair(Broker& broker, const QJsonObject& context, const QJsonObject& response) {
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto current = broker.dispatch(broker.envelope(id + "-current", "map.describe"));
    if (current.contains("error"))
        return current;
    if (response.size() != 4 || !response.value("findingId").isString() ||
        !response.value("evidenceHash").isString() || !response.value("value").isString() ||
        !response.value("reason").isString() || response.value("reason").toString().trimmed().isEmpty() ||
        response.value("reason").toString().size() > 512 || response.value("value").toString().size() > 4096)
        return failure("INVALID_REPAIR");
    const auto findings = context.value("findings").toArray();
    if (findings.size() != 1 || context.value("fields").toArray().size() != 1 ||
        response.value("findingId") != findings[0].toObject().value("findingId") ||
        response.value("evidenceHash") != context.value("evidenceHash"))
        return failure("REPAIR_EVIDENCE_MISMATCH");
    const auto frozen =
        explanationContext(broker.sharedEvidence(), broker.context(), {response.value("findingId").toString()});
    if (!frozen || frozen.value() != context ||
        !broker.bindRepairTarget(response.value("findingId").toString(),
                                 response.value("evidenceHash").toString()))
        return failure("REPAIR_EVIDENCE_MISMATCH");
    const auto field = context.value("fields").toArray()[0].toObject();
    const QJsonObject operation{{"op", "SetValue"},
                                {"entityId", field.value("entityId")},
                                {"pairId", field.value("pairId")},
                                {"expected", field.value("value")},
                                {"value", response.value("value")}};
    return broker.dispatch(broker.envelope(id, "map.propose",
                                           {{"baseRevision", context.value("revision")},
                                            {"reason", response.value("reason")},
                                            {"ops", QJsonArray{operation}}}));
}
} // namespace gams::ai
