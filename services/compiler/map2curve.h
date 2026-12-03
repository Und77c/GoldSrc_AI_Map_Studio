#pragma once
#include "build.h"

namespace gams {
Result<QJsonObject> prepareMap2Curve(const Map2CurveOptions&, const QDir& build, const QDir& sourceDirectory,
                                     const QJsonObject& previous, bool archived, CompilerAdapter&);
}
