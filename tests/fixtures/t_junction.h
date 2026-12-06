#pragma once
#include "preview.h"
#include <QList>

namespace fixture {
inline QByteArray tJunctionBsp(bool splitLongEdge) {
    auto bytes = bspWithEntities("{\"classname\" \"worldspawn\"}\n{\"classname\" \"info_player_start\" \"origin\" \"0 0 -8\"}");
    // Adjacent faces deliberately have separate vertex records at identical positions.
    const std::array<std::array<float, 2>, 12> xy{{
        {0,-16}, {64,-16}, {64,0}, {0,0},
        {0,0}, {32,0}, {32,16}, {0,16},
        {32,0}, {64,0}, {64,16}, {32,16}
    }};
    QByteArray vertices(12 * xy.size(), 0);
    for (int i = 0; i < int(xy.size()); ++i)
        for (int k = 0; k < 2; ++k) put(vertices, 12*i + 4*k, std::bit_cast<quint32>(xy[i][k]));
    std::array<QList<int>, 3> loops{{{0,1,2,3}, {4,5,6,7}, {8,9,10,11}}};
    if (splitLongEdge) loops[0].insert(3, 5);
    auto faces = bytes.mid(offset(bytes, 7), 20).repeated(3);
    QByteArray edges(4, 0), surfedges;
    for (int f = 0; f < 3; ++f) {
        const auto& loop = loops[f];
        put(faces, 20*f + 4, qint32(surfedges.size()/4));
        put(faces, 20*f + 8, qint16(loop.size()));
        put(faces, 20*f + 16, -1);
        for (int i = 0; i < loop.size(); ++i) {
            const int id = int(edges.size()/4);
            const int a = loop[i], b = loop[(i+1)%loop.size()];
            const bool reversed = i % 2 != 0;
            edges.append(4, '\0');
            put(edges, 4*id, quint16(reversed ? b : a));
            put(edges, 4*id + 2, quint16(reversed ? a : b));
            surfedges.append(4, '\0');
            put(surfedges, int(surfedges.size()-4), reversed ? -id : id);
        }
    }
    replaceLump(bytes, 3, vertices);
    replaceLump(bytes, 7, faces);
    replaceLump(bytes, 12, edges);
    replaceLump(bytes, 13, surfedges);
    put(bytes, offset(bytes, 14) + 60, 3);
    return bytes;
}
} // namespace fixture
