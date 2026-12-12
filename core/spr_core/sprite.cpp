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
            throw QString("SPR 数据在偏移 %1 处截断，需要 %2 字节，只剩 %3 字节。").arg(pos).arg(n).arg(data.size() - pos);
        auto p = pos;
        pos += n;
        return p;
    }
    int integer() { return qFromLittleEndian<qint32>(data.data() + take(4)); }
    float number() {
        float f = std::bit_cast<float>(qint32(integer()));
        if (!std::isfinite(f))
            throw QString("SPR 参数不是有限数值（偏移 %1）。").arg(pos - 4);
        return f;
    }
};
constexpr int limit = 64 * 1024 * 1024;
enum class ReadMode { Strict, Preview };
Result<Sprite> parseBytes(QByteArray bytes, QString source, ReadMode mode) {
    try {
        Reader r{bytes};
        if (bytes.size() > limit)
            throw QString("SPR 文件超过 64 MiB 上限。");
        if (bytes.size() < 8)
            throw QString("SPR 文件头已截断，只有 %1 字节。").arg(bytes.size());
        if (bytes.startsWith("IDST"))
            throw QString("文件头为 IDST，内容是 MDL 模型，不能作为 SPR 精灵使用。");
        if (!bytes.startsWith("IDSP"))
            throw QString("无法识别 SPR 文件头，预期 IDSP，实际为 %1（十六进制）。")
                .arg(QString::fromLatin1(bytes.left(4).toHex(' ')));
        r.take(4);
        int version = r.integer();
        if (version != 2)
            throw QString("不支持 SPR 版本 %1，仅支持 GoldSrc IDSP v2。").arg(version);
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
            s.sync > 1 || s.radius < 0)
            throw QString("SPR 文件头的朝向、颜色模式、同步方式或半径无效。");
        if (w <= 0 || h <= 0 || w > 8192 || h > 8192 || count < 1 || count > 8192)
            throw QString("SPR 尺寸 %1 × %2 或帧槽数量 %3 超出 1–8192 的范围。").arg(w).arg(h).arg(count);
        int colors = qFromLittleEndian<quint16>(bytes.constData() + r.take(2));
        if (colors < 1 || colors > 256 || (s.format == 2 && colors != 256))
            throw QString("SPR 调色板颜色数 %1 无效，索引透明模式需要 256 色。").arg(colors);
        auto palette = r.take(colors * 3);
        for (int i = 0; i < colors; ++i) {
            auto p = reinterpret_cast<const uchar*>(bytes.constData() + palette + i * 3);
            s.palette << qRgb(p[0], p[1], p[2]);
        }
        s.groups = count;
        for (int g = 0; g < count; ++g) {
            int kind = r.integer();
            if (kind != 0 && kind != 1)
                throw QString("SPR 第 %1 个帧槽的类型 %2 无效。").arg(g + 1).arg(kind);
            int n = kind ? r.integer() : 1;
            if (n <= 0 || n > 16384 - s.frames.size())
                throw QString("SPR 第 %1 个帧槽的帧数无效或总帧数超过 16384。").arg(g + 1);
            QList<double> durations;
            double previous = 0;
            if (kind)
                for (int j = 0; j < n; ++j) {
                    double end = r.number();
                    if (end <= previous)
                        throw QString("SPR 第 %1 个帧槽的结束时间必须为正且逐帧递增。").arg(g + 1);
                    durations << end - previous;
                    previous = end;
                }
            for (int j = 0; j < n; ++j) {
                int x = r.integer(), y = r.integer(), fw = r.integer(), fh = r.integer();
                if (fw <= 0 || fh <= 0 || fw > w || fh > h || std::abs(qint64(x)) > 65536 ||
                    std::abs(qint64(y)) > 65536)
                    throw QString("SPR 第 %1 帧的尺寸或原点越界。").arg(s.frames.size() + 1);
                auto offset = r.take(qsizetype(fw) * fh);
                if (colors < 256)
                    for (qsizetype p = offset; p < r.pos; ++p)
                        if (quint8(bytes[p]) >= colors)
                            throw QString("SPR 第 %1 帧的像素索引超出调色板。").arg(s.frames.size() + 1);
                s.frames.append({{x, y}, {fw, fh}, offset, g, kind ? j : -1, kind ? durations[j] : 0.0});
                s.extent |= QRect(x, -y, fw, fh);
            }
        }
        s.trailingBytes = bytes.size() - r.pos;
        if (s.trailingBytes && mode == ReadMode::Strict)
            throw QString("SPR 最后一帧之后还有 %1 字节，未通过严格检查。").arg(s.trailingBytes);
        s.sha256 = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
        s.bytes = std::move(bytes);
        return s;
    } catch (const QString& message) {
        return Error{"sprite.invalid", message, source};
    }
}
Result<Sprite> readFile(const QString& path, ReadMode mode) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return Error{"sprite.open", f.errorString(), path};
    auto n = f.size();
    if (n < 0)
        return Error{"sprite.read", "无法读取 SPR 文件大小。", path};
    if (n > limit)
        return Error{"sprite.size", "SPR 文件超过 64 MiB 上限。", path};
    auto bytes = f.read(n + 1);
    if (bytes.size() != n || f.size() != n)
        return Error{"sprite.read", "读取 SPR 时文件发生变化或读取不完整。", path};
    return parseBytes(std::move(bytes), path, mode);
}
} // namespace
Result<Sprite> parse(QByteArray bytes, QString source) {
    return parseBytes(std::move(bytes), std::move(source), ReadMode::Strict);
}
Result<Sprite> open(const QString& path) { return readFile(path, ReadMode::Strict); }
Result<Sprite> openForPreview(const QString& path) { return readFile(path, ReadMode::Preview); }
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
