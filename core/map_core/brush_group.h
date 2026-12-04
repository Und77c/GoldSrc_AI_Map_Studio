#pragma once
#include <QByteArray>
#include <QUuid>
#include <algorithm>

namespace gams {
inline QUuid brushGroup(QByteArrayView bytes) {
    constexpr QByteArrayView prefix("{ // GAMS-GROUP ");
    if (!bytes.startsWith(prefix)) return {};
    const auto end = bytes.first(std::min<qsizetype>(bytes.size(), prefix.size() + 38)).indexOf('\n');
    if (end < prefix.size()) return {};
    const auto id = bytes.sliced(prefix.size(), end - prefix.size()).trimmed();
    return id.size() == 36 ? QUuid::fromString(QString::fromLatin1(id)) : QUuid{};
}
inline QByteArray brushGroupComment(QUuid id) {
    return id.isNull() ? QByteArray{} : " // GAMS-GROUP " + id.toByteArray(QUuid::WithoutBraces) + '\n';
}
inline QByteArray withBrushGroup(QByteArray bytes, QUuid group) {
    const auto previous = brushGroup(bytes);
    if (previous == group) return bytes;
    if (!previous.isNull()) bytes.remove(1, bytes.indexOf('\n'));
    bytes.insert(1, brushGroupComment(group));
    return bytes;
}
}
