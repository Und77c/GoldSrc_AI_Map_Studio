#pragma once
#include "core/project/result.h"
#include <QJsonObject>

namespace gams::mcp {
Result<QJsonObject> analyze(const QString& path, const QString& assetRoot, bool benchmark);
QJsonObject readings(const QString& question);
}
