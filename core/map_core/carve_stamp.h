#pragma once
#include <QCryptographicHash>

namespace gams {
// An intact stamp identifies the output of a previous carve. Hash the
// complete brush, excluding only our own trailing comment, so an edit to
// geometry or material disables automatic cleanup on the next cut.
inline constexpr char carveTag[] = "\n// GAMS-CARVED ";
inline QByteArray carveStamp(const QByteArray& bytes) {
    return carveTag + QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() + '\n';
}

inline QByteArray verifiedStamp(const QByteArray& source) {
    constexpr qsizetype stampSize = sizeof(carveTag) - 1 + 64 + 1; // SHA-256 hex and newline
    const auto start = source.size() - stampSize - 1;              // Before the closing brace
    if (start <= 0 || !QByteArrayView(source).sliced(start).startsWith(carveTag))
        return {};
    const auto stamp = carveStamp(source.first(start) + '}');
    return source.mid(start, stampSize) == stamp ? stamp : QByteArray{};
}

} // namespace gams
