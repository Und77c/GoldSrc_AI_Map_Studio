#pragma once
#include "build.h"

namespace gams {
struct HistoricalBuild {
    BuildRequest request;
    Family family;
    QMap<Stage, QString> toolHashes;
    bool visibleOnly = false;
};

QJsonObject recordStageSettings(const BuildRequest& request);
Result<HistoricalBuild> readHistoricalBuild(const QJsonObject& manifest);
} // namespace gams
