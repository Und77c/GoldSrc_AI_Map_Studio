#pragma once
#include "core/project/result.h"
#include <QVariantMap>
#include <functional>

namespace gams {
struct BuildResult;
Result<QString> copyCustomSky(const BuildResult& build, const QString& modDirectory,
                              const std::function<bool()>& cancelled = {});
struct GamePlaytest {
    QString executable, modDirectory;
    static Result<GamePlaytest> configured(const QVariantMap& resources);
    Result<QString> start(const BuildResult& build, const std::function<bool()>& cancelled = {}) const;
};
}
