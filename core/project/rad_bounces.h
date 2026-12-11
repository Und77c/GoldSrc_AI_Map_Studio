#pragma once
#include <QByteArrayView>
#include <optional>

namespace gams {
// A leading RAD comment travels with the frozen lighting definitions and is
// ignored by external RAD readers. Older files have no stored bounce count.
inline constexpr QByteArrayView radBouncePrefix = "// GAMS_RAD_BOUNCES ";
inline constexpr int maxTextureLightBounces = 8;
inline std::optional<int> radBounceHeader(QByteArrayView bytes) {
    if (bytes.startsWith("\xef\xbb\xbf")) bytes = bytes.sliced(3);
    const auto end = bytes.indexOf('\n');
    if (end >= 0) bytes = bytes.first(end);
    if (bytes.size() > 100 || !bytes.startsWith(radBouncePrefix)) return {};
    const auto value = bytes.sliced(radBouncePrefix.size()).trimmed();
    if (value.size() != 1 || value.front() < '0' || value.front() > '0' + maxTextureLightBounces) return {};
    return value.front() - '0';
}
} // namespace gams
