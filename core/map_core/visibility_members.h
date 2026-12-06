#pragma once
#include "brush_group.h"
#include "document.h"

namespace gams {
inline constexpr QByteArrayView visibilityMemberPrefix("\n// GAMS-VIS-1 ");
// The membership record follows the optional ordinary brush group. Its full span
// includes its own delimiters, so removing it restores the original source bytes.
inline MapSpan visibilityMemberLine(QByteArrayView raw) {
    const qsizetype at = brushGroup(raw).isNull() ? 1 : raw.indexOf('\n') + 1;
    auto tail = raw.sliced(at);
    const bool crlf = tail.startsWith("\r\n");
    if (crlf) tail = tail.sliced(1);
    if (tail.startsWith(visibilityMemberPrefix)) {
        const auto end = tail.sliced(visibilityMemberPrefix.size()).indexOf('\n');
        if (end >= 0) return {at, at + crlf + visibilityMemberPrefix.size() + end + 1};
    }
    return {at, at};
}
} // namespace gams
