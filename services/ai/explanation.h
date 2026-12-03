#pragma once
#include "core/project/result.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

namespace gams::ai {
// Offline wording, not an additional validator or a model conclusion.
QJsonArray ruleGuidance(const QJsonObject& evidence);
// Exact selected findings and their fields only; never expands into other diagnostics.
Result<QJsonObject> explanationContext(const QJsonObject& evidence, const QJsonArray& entities,
                                       const QStringList& findingIds);
// Bind untrusted prose to host evidence. No edit operation is accepted here.
Result<QJsonObject> validateExplanation(const QJsonObject& context, const QJsonObject& output,
                                        const QJsonObject& provider);
} // namespace gams::ai
