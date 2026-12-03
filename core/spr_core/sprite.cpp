#include "sprite.h"
#include <QCryptographicHash>
#include <QFile>
#include <QtEndian>
#include <bit>
#include <cmath>
#include <cstring>
namespace gams::spr {
namespace {
struct Reader {
    QByteArrayView data;
    qsizetype pos{};
    qsizetype take(qsizetype n) {
        if (n < 0 || n > data.size() - pos)
            throw QString("Truncated sprite at byte %1").arg(pos);
        auto p = pos;
        pos += n;
        return p;
    }
    int integer() { return qFromLittleEndian<qint32>(data.data() + take(4)); }
    float number() {
        float f = std::bit_cast<float>(qint32(integer()));
        if (!std::isfinite(f))
            throw QString("Non-finite sprite parameter");
        return f;
    }
};
constexpr int limit = 64 * 1024 * 1024;
} // namespace
Result<Sprite> parse(QByteArray bytes, QString source) {
    try {
        Reader r{bytes};
        if (bytes.size() > limit || bytes.size() < 8 || bytes.first(4) != "IDSP")
            throw QString("Expected a GoldSrc IDSP file within 64 MiB");
        r.take(4);
        int version = r.integer();
        if (version != 2)
            throw QString("Unsupported sprite version %1").arg(version);
        Sprite s;
        s.source = source;
        s.orientation = r.integer();
        s.format = r.integer();
        s.radius = r.number();
        int w = r.integer(), h = r.integer(), count = r.integer();
        s.maximum = {w, h};
        s.beam = r.number();
        s.sync = r.integer();
        if (s.orientation < 0 || s.orientation > 4 || s.format < 0 || s.format > 3 || s.sync < 0 ||
            s.sync > 1 || s.radius < 0 || w <= 0 || h <= 0 || w > 8192 || h > 8192 || count < 1 || count > 8192)
            throw QString("Invalid sprite header fields");
        int colors = qFromLittleEndian<quint16>(bytes.constData() + r.take(2));
        if (colors < 1 || colors > 256 || (s.format == 2 && colors != 256))
            throw QString("Invalid sprite palette length");
        auto palette = r.take(colors * 3);
        for (int i = 0; i < colors; ++i) {
            auto p = reinterpret_cast<const uchar*>(bytes.constData() + palette + i * 3);
            s.palette << qRgb(p[0], p[1], p[2]);
        }
        s.groups = count;
        for (int g = 0; g < count; ++g) {
            int kind = r.integer();
            if (kind != 0 && kind != 1)
                throw QString("Unknown frame group type");
            int n = kind ? r.integer() : 1;
            if (n <= 0 || n > 16384 - s.frames.size())
                throw QString("Invalid group frame count");
            QList<double> durations;
            double previous = 0;
            if (kind)
                for (int j = 0; j < n; ++j) {
                    double end = r.number();
                    if (end <= previous)
                        throw QString("Group intervals must increase");
                    durations << end - previous;
                    previous = end;
                }
            for (int j = 0; j < n; ++j) {
                int x = r.integer(), y = r.integer(), fw = r.integer(), fh = r.integer();
                if (fw <= 0 || fh <= 0 || fw > w || fh > h || std::abs(qint64(x)) > 65536 ||
                    std::abs(qint64(y)) > 65536)
                    throw QString("Invalid frame bounds");
                auto offset = r.take(qsizetype(fw) * fh);
                if (colors < 256)
                    for (qsizetype p = offset; p < r.pos; ++p)
                        if (quint8(bytes[p]) >= colors)
                            throw QString("Pixel exceeds palette");
                s.frames.append({{x, y}, {fw, fh}, offset, g, kind ? j : -1, kind ? durations[j] : 0.0});
                s.extent |= QRect(x, -y, fw, fh);
            }
        }
        if (r.pos != bytes.size())
            throw QString("Unexpected trailing sprite data");
        s.sha256 = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        s.bytes = std::move(bytes);
        return s;
    } catch (const QString& message) {
        return Error{"sprite.invalid", message, source};
    }
}
Result<Sprite> open(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return Error{"sprite.open", f.errorString(), path};
    auto n = f.size();
    if (n < 0 || n > limit)
        return Error{"sprite.size", "Sprite exceeds 64 MiB", path};
    auto bytes = f.read(n + 1);
    if (bytes.size() != n || f.size() != n)
        return Error{"sprite.read", "File changed or read failed", path};
    return parse(std::move(bytes), path);
}
QImage Sprite::image(int index, bool raw) const {
    if (index < 0 || index >= frames.size())
        return {};
    const auto& f = frames[index];
    QImage im(f.size, QImage::Format_Indexed8);
    if (im.isNull())
        return {};
    auto colors = palette;
    if (!raw && format == 3 && colors.size() == 256)
        colors[255] &= 0xffffff;
    if (!raw && format == 2) {
        auto color = colors[255] & 0xffffff;
        for (int i = 0; i < 256; ++i)
            colors[i] = color | (quint32(i) << 24);
    }
    im.setColorTable(colors);
    for (int y = 0; y < f.size.height(); ++y)
        std::memcpy(im.scanLine(y), bytes.constData() + f.offset + qsizetype(y) * f.size.width(),
                    f.size.width());
    return im;
}
} // namespace gams::spr
