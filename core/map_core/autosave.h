#pragma once
#include "draft.h"
namespace gams {
// Writes an independent recovery MAP. The caller supplies an existing parent directory.
Result<QString> saveRecoveryMap(const MapDraft& draft, const QString& directory, int keep,
                                QString documentKey = {});
}
