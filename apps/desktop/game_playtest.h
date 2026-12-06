#pragma once
#include "core/project/result.h"
#include <QVariantMap>
#include <functional>

namespace gams {
struct BuildResult;
struct GamePlaytest {
    QString executable, modDirectory;
    static Result<GamePlaytest> configured(const QVariantMap& resources);
    Result<QString> start(const BuildResult& build, const std::function<bool()>& cancelled = {}) const;
};
}
