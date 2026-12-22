#pragma once
#include <QString>
namespace gams {
class PendingMapCopy;
// Call only after a completed publication. Any warning is separate from save success.
QString maintainBackups(const PendingMapCopy& saved);
}
