#pragma once
#include "preview.h"

namespace fixture {
inline QByteArray faceGeometryBsp(bool repaired) {
    auto bytes = bspWithEntities("{\"classname\" \"worldspawn\"}\n{\"classname\" \"info_player_start\" \"origin\" \"0 0 -8\"}");
    QByteArray names(16, 0);
    put(names, 0, 3);
    const auto header = bytes.mid(offset(bytes, 2) + 8, 40);
    const auto info = bytes.mid(offset(bytes, 6), 40);
    auto infos = info.repeated(3);
    auto faces = bytes.mid(offset(bytes, 7), 20).repeated(3);
    QByteArray vertices(9 * 12, 0), edges(10 * 4, 0), surfedges(9 * 4, 0);
    const std::array<QByteArray, 3> textures{"GRID", "STRIPE", "PANEL"};
    for (int face = 0; face < 3; ++face) {
        auto texture = header;
        texture.replace(0, 16, textures[face].leftJustified(16, '\0'));
        put(names, 4 + 4 * face, int(names.size()));
        names += texture;
        put(infos, 40 * face + 32, face);
        put(faces, 20 * face + 4, 3 * face);
        put(faces, 20 * face + 10, qint16(face));
        if (face != 0) put(faces, 20 * face + 16, -1);
        for (int i = 0; i < 3; ++i) {
            const int vertex = 3 * face + i, next = 3 * face + (i + 1) % 3;
            std::array<float, 3> p{float(32 * face), 0, 0};
            if (i == 1) p[0] += 16;
            if (i == 2) p[1] = 16;
            if (!repaired && vertex == 5) p = {56, 0, 0}; // On the line through vertices 3 and 4.
            if (!repaired && vertex == 8) p[2] = 4;
            for (int axis = 0; axis < 3; ++axis)
                put(vertices, 12 * vertex + 4 * axis, std::bit_cast<quint32>(p[axis]));
            const int edge = vertex + 1;
            put(edges, 4 * edge, quint16(i == 2 ? next : vertex));
            put(edges, 4 * edge + 2, quint16(i == 2 ? vertex : next));
            put(surfedges, 4 * vertex, i == 2 ? -edge : edge);
        }
    }
    replaceLump(bytes, 2, names);
    replaceLump(bytes, 3, vertices);
    replaceLump(bytes, 6, infos);
    replaceLump(bytes, 7, faces);
    replaceLump(bytes, 12, edges);
    replaceLump(bytes, 13, surfedges);
    put(bytes, offset(bytes, 14) + 60, 3);
    return bytes;
}
} // namespace fixture
