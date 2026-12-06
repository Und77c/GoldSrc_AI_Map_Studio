#pragma once
#include "preview.h"

namespace fixture {
inline QByteArray lightStyleFacesBsp() {
    auto bytes = bsp();
    auto faces = bytes.mid(offset(bytes, 7), 20).repeated(3);
    faces.replace(20 + 12, 4, QByteArray::fromHex("000c03ff"));
    faces.replace(40 + 12, 4, QByteArray::fromHex("0020073f"));
    // Each style owns a 2 x 2 RGB grid (12 bytes).
    put(faces, 20 + 16, 12);
    put(faces, 40 + 16, 48);
    replaceLump(bytes, 7, faces);
    replaceLump(bytes, 8, QByteArray(96, char(100)));
    put(bytes, offset(bytes, 14) + 60, 3);
    return bytes;
}
} // namespace fixture
