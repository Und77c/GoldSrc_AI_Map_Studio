#pragma once
#include "preview.h"

namespace fixture {
inline QByteArray threeLeafRankingBsp(bool withVis) {
    auto data = bsp();
    // Above z=0, the two x planes divide the world into A, B and C.
    auto planes = data.mid(offset(data, 1), 20).repeated(3);
    for (const int p : {1, 2}) {
        put(planes, p * 20, std::bit_cast<quint32>(1.0f));
        put(planes, p * 20 + 8, 0);
        put(planes, p * 20 + 12, std::bit_cast<quint32>(p == 1 ? 0.0f : 64.0f));
    }
    replaceLump(data, 1, planes);
    QByteArray nodes(3 * 24, 0);
    for (int i = 0; i < 3; ++i) {
        put(nodes, i * 24, i);
        put(nodes, i * 24 + 4, qint16(i == 2 ? -4 : i + 1));
        put(nodes, i * 24 + 6, qint16(-1 - i));
    }
    replaceLump(data, 5, nodes);
    replaceLump(data, 7, data.mid(offset(data, 7), 20).repeated(7));
    auto models = data.mid(offset(data, 14), 64).repeated(2);
    put(models, 52, 3);
    put(models, 56, 1);
    put(models, 60, 6); // World faces 1..6. Submodel face 0 is also referenced by leaf B.
    put(models, 64 + 52, 0);
    replaceLump(data, 14, models);
    auto leaves = data.mid(offset(data, 10), 28) + data.mid(offset(data, 10) + 28, 28).repeated(3);
    const std::array<int, 3> starts{0, 2, 5}, counts{2, 3, 3};
    for (int i = 0; i < 3; ++i) {
        const int pos = (i + 1) * 28;
        put(leaves, pos + 4, withVis ? i : -1);
        put(leaves, pos + 20, quint16(starts[i]));
        put(leaves, pos + 22, quint16(counts[i]));
    }
    replaceLump(data, 10, leaves);
    replaceLump(data, 11, QByteArray::fromHex("01000200 020003000000 040005000600"));
    // A sees AB, B sees ABC, C sees BC. A and B share world face 2.
    replaceLump(data, 4, withVis ? QByteArray::fromHex("03 07 06") : QByteArray());
    return data;
}
} // namespace fixture
