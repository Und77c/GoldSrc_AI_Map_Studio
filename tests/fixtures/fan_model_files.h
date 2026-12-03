#pragma once
#include "synthetic.h"
#include <QMap>
#include <QString>

namespace fixture {
// Split the synthetic workshop fan into a main model, texture model and sequence group.
inline QMap<QString, QByteArray> fanModelFiles(const QByteArray& original) {
    auto main = original, texture = original;
    for (int at : {180, 184, 188, 192, 196, 200}) fixture::put(main, at, 0);
    for (int at : {140, 164, 204}) fixture::put(texture, at, 0);
    // Move one fan animation into its conventional numbered sequence-group file.
    auto integer = [&](int at) { return qFromLittleEndian<qint32>(original.constData() + at); };
    const auto seq = integer(168), groups = int(main.size());
    main.append(original.mid(integer(176), 104));
    main.append(QByteArray(104, 0));
    fixture::put(main, 172, 2);
    fixture::put(main, 176, groups);
    fixture::put(main, seq + 156, 1);
    fixture::put(main, seq + 124, 76);
    fixture::put(main, 72, int(main.size()));
    QByteArray group(76, 0);
    group.replace(0, 4, "IDSQ");
    fixture::put(group, 4, 10);
    group.append(original.mid(integer(seq + 124), 44));
    fixture::put(group, 72, int(group.size()));
    return {{"models/props/fan.mdl", main}, {"models/props/fanT.mdl", texture}, {"models/props/fan01.mdl", group}};
}
} // namespace fixture
