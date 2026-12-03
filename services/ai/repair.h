#pragma once
#include "broker.h"

namespace gams::ai {
// Trusted controller entry: response can contain prose/value only, never location or operations.
// Context is the single-finding projection returned by explanationContext.
QJsonObject proposeRepair(Broker& broker, const QJsonObject& context, const QJsonObject& response);
Result<QJsonObject> repairBatchContext(const QJsonObject& evidence, const QJsonArray& entities,
                                       const QStringList& findingIds);
QJsonObject proposeRepairBatch(Broker& broker, const QJsonObject& context, const QJsonObject& response);
} // namespace gams::ai
