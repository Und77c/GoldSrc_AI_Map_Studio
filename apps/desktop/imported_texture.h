#pragma once
#include "core/project/result.h"

namespace gams {
class MapDraft;
namespace importedTexture {
bool matches(const QString& path, const QByteArray& digest);
Result<bool> detach(MapDraft& draft, const QString& mapPath, const QString& path, const QString& name);
} // namespace importedTexture
} // namespace gams
