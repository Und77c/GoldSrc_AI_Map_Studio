#pragma once
#include "build.h"

namespace gams {
Result<QJsonObject> prepareMap2Prop(const BuildRequest&, CompilerAdapter&, const QDir& build,
                                    const QStringList& wads, const QString& stagedHash,
                                    const QString& priorBuild, const QJsonObject& priorRecord,
                                    QList<assets::PackageResource>& resources, const LogSink&);
}
