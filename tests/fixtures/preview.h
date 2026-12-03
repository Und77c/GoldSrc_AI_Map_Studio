#pragma once
#include "synthetic.h"
#include <bit>
namespace fixture {
inline void replaceLump(QByteArray& bytes, int id, const QByteArray& data) {
    while (bytes.size() % 4)
        bytes.append('\0');
    put(bytes, 4 + 8 * id, int(bytes.size()));
    put(bytes, 8 + 8 * id, int(data.size()));
    bytes += data;
}
inline QByteArray previewBsp() {
    auto bytes = bspWithEntities("{\"classname\" \"worldspawn\"}\n{\"classname\" \"info_target\" "
                                 "\"targetname\" \"marker\" \"origin\" \"2 3 5\"}");
    QByteArray t(8 + 40 + 340 + 770, 0);
    put(t, 0, 1);
    put(t, 4, 8);
    t.replace(8, 4, "GRID");
    put(t, 24, 16);
    put(t, 28, 16);
    for (int i = 0, off = 40; i < 4; ++i) {
        put(t, 32 + 4 * i, off);
        off += (16 >> i) * (16 >> i);
    }
    for (int i = 0; i < 256; ++i)
        t[48 + i] = char(i);
    put(t, 388, quint16(256));
    for (int i = 0; i < 256; ++i) {
        t[390 + 3 * i] = char(i);
        t[391 + 3 * i] = char(255 - i);
    }
    replaceLump(bytes, 2, t);
    // The reversed stored edge must traverse the identical face loop.
    put(bytes, offset(bytes, 12) + 8, quint16(2));
    put(bytes, offset(bytes, 12) + 10, quint16(1));
    put(bytes, offset(bytes, 13) + 4, -2);
    QByteArray light(24, 0);
    for (int i = 0; i < 12; ++i)
        light[12 + i] = char(20 + 10 * i);
    replaceLump(bytes, 8, light);
    bytes.replace(offset(bytes, 7) + 12, 4, QByteArray::fromHex("0700ffff"));
    for (int i = 0; i < 3; ++i) {
        put(bytes, offset(bytes, 14) + 4 * i, std::bit_cast<quint32>(-2.0f));
        put(bytes, offset(bytes, 14) + 12 + 4 * i, std::bit_cast<quint32>(i == 2 ? 8.0f : 18.0f));
    }
    return bytes;
}
} // namespace fixture
