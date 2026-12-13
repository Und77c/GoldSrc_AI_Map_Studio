#pragma once
#include "core/project/result.h"
#include <QDir>

namespace gams::detail {
// Publish a completed private staging directory within the same workspace.
Result<bool> publishSnapshotDirectory(const QDir& workspace, const QString& stagedName);
}
