#include "sky_face.h"
#include <QFile>
#include <QtEndian>

namespace gams::assets {
QImage readSkyFace(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() < 18 || f.size() > 20 * 1024 * 1024)
        return {};
    const auto data = f.readAll();
    if (data.size() < 18) return {};
    const auto* p = reinterpret_cast<const uchar*>(data.constData());
    const int kind = p[2], w = qFromLittleEndian<quint16>(p + 12), h = qFromLittleEndian<quint16>(p + 14),
              depth = p[16] / 8;
    if (p[1] || (kind != 2 && kind != 10) || w < 1 || h < 1 || w > 2048 || h > 2048 ||
        (p[16] != 24 && p[16] != 32) || (p[17] & 0xc0))
        return {};
    QImage image(w, h, QImage::Format_RGB32);
    if (image.isNull()) return {};
    int offset = 18 + p[0], written = 0;
    while (written < w * h) {
        int count = 1;
        bool repeat = false;
        if (kind == 10) {
            if (offset >= data.size())
                return {};
            const int packet = p[offset++];
            count = (packet & 127) + 1;
            repeat = (packet & 128) != 0;
        }
        if (count > w * h - written || offset + (repeat ? 1 : count) * depth > data.size())
            return {};
        for (int i = 0; i < count; ++i) {
            const auto* pixel = p + offset + (repeat ? 0 : i * depth);
            const int x = written % w, y = written / w;
            auto* row = reinterpret_cast<QRgb*>(image.scanLine((p[17] & 32) ? y : h - 1 - y));
            row[(p[17] & 16) ? w - 1 - x : x] = qRgb(pixel[2], pixel[1], pixel[0]);
            ++written;
        }
        offset += (repeat ? 1 : count) * depth;
    }
    return image;
}
} // namespace gams::assets
