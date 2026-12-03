#pragma once
#include <QByteArray>
#include <QtEndian>
#include <array>
namespace fixture {
template <class T> void put(QByteArray& b, int p, T v) { qToLittleEndian<T>(v, b.data() + p); }
inline QByteArray pcmWave(char sample = 0) {
    auto bytes = QByteArray::fromHex("524946462600000057415645666d74201000000001000100401f0000401f00000100080064617461020000008080");
    bytes.back() = sample;
    return bytes;
}
inline QByteArray bsp() {
    std::array<QByteArray, 15> l;
    l[0] = "{\n\"classname\" \"worldspawn\"\n}\n";
    l[0].append('\0');
    l[1].resize(20, 0);
    put(l[1], 8, quint32(0x3f800000));
    l[2].resize(48, 0);
    put(l[2], 0, 1);
    put(l[2], 4, 8);
    l[2].replace(8, 4, "GRID");
    put(l[2], 24, 16);
    put(l[2], 28, 16);
    l[3].resize(36, 0);
    put(l[3], 12, quint32(0x41800000));
    put(l[3], 28, quint32(0x41800000));
    l[4].append(char(1));
    l[5].resize(24, 0);
    put(l[5], 4, qint16(-1));
    put(l[5], 6, qint16(-2));
    put(l[5], 22, quint16(1));
    l[6].resize(40, 0);
    put(l[6], 0, quint32(0x3f800000));
    put(l[6], 20, quint32(0x3f800000));
    l[7].resize(20, 0);
    put(l[7], 8, qint16(3));
    l[7].replace(12, 4, QByteArray::fromHex("00ffffff"));
    l[8].resize(12, char(100));
    l[9].resize(8, 0);
    put(l[9], 4, qint16(-1));
    put(l[9], 6, qint16(-2));
    l[10].resize(56, 0);
    put(l[10], 0, -2);
    put(l[10], 4, -1);
    put(l[10], 28, -1);
    put(l[10], 50, quint16(1));
    l[11].resize(2, 0);
    l[12].resize(16, 0);
    for (int i = 0; i < 3; ++i) {
        put(l[12], 4 + 4 * i, quint16(i));
        put(l[12], 6 + 4 * i, quint16((i + 1) % 3));
    }
    l[13].resize(12, 0);
    for (int i = 0; i < 3; ++i)
        put(l[13], 4 * i, i + 1);
    l[14].resize(64, 0);
    put(l[14], 52, 1);
    put(l[14], 60, 1);
    QByteArray out(124, 0);
    put(out, 0, 30);
    for (int i = 0; i < 15; ++i) {
        while (out.size() % 4)
            out.append('\0');
        put(out, 4 + 8 * i, int(out.size()));
        put(out, 8 + 8 * i, int(l[i].size()));
        out += l[i];
    }
    return out;
}
inline int offset(const QByteArray& b, int id) { return qFromLittleEndian<qint32>(b.data() + 4 + 8 * id); }
inline QByteArray bspWithEntities(QByteArray text) {
    auto bytes = bsp();
    text.append('\0');
    put(bytes, 4, int(bytes.size()));
    put(bytes, 8, int(text.size()));
    return bytes + text;
}
} // namespace fixture
