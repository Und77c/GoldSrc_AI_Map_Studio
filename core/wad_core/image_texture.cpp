#include "archive.h"
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>

namespace gams::wad {
QSize imageTextureSize(QSize size) {
    if (size.isEmpty()) return {};
    if (size.width() > 512 || size.height() > 512)
        size.scale(512, 512, Qt::KeepAspectRatio);
    auto dimension = [](int n) { return std::clamp((n + 15) / 16 * 16, 16, 512); };
    return {dimension(size.width()), dimension(size.height())};
}
bool validImageTextureName(const QString& name) {
    static const QRegularExpression valid(R"(\A[!{]?[A-Za-z0-9_+-]{1,15}\z)");
    return name.size() <= 15 && valid.match(name).hasMatch();
}
Result<QByteArray> fromImage(const QImage& image, const QString& name, WaterFog fog, ImageTextureReport* report) {
    if (!validImageTextureName(name) || image.isNull())
        return Error{"wad.image", "纹理名限 1–15 位，可用英文字母、数字、下划线和加减号，开头可加 ! 或 {。", name};
    const auto size = imageTextureSize(image.size());
    std::array<QImage, 4> levels;
    const bool masked = name.startsWith('{');
    const bool water = name.startsWith('!');
    levels[0] = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .convertToFormat(masked ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    QHash<QRgb, int> exact;
    QList<QRgb> palette;
    const int capacity = water ? 254 : masked ? 255 : 256;
    for (int n = 0; n < 4; ++n) {
        if (n)
            levels[n] = levels[n - 1]
                            .scaled(size.width() >> n, size.height() >> n, Qt::IgnoreAspectRatio,
                                    Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_ARGB32);
        const auto& mip = levels[n];
        for (int y = 0; y < mip.height() && palette.size() <= capacity; ++y) {
            const auto* pixels = reinterpret_cast<const QRgb*>(mip.constScanLine(y));
            for (int x = 0; x < mip.width() && palette.size() <= capacity; ++x) {
                auto p = pixels[x];
                if (masked && qAlpha(p) < 128)
                    continue;
                p = qRgb(qRed(p), qGreen(p), qBlue(p));
                if (!exact.contains(p)) {
                    exact.insert(p, int(palette.size()));
                    palette.append(p);
                }
            }
        }
    }
    const bool cube = palette.size() > capacity;
    if (cube) {
        palette.clear();
        for (int r = 0; r < 6; ++r)
            for (int g = 0; g < 6; ++g)
                for (int b = 0; b < 6; ++b)
                    palette.append(qRgb(r * 51, g * 51, b * 51));
        for (int i = 0; i < 32; ++i)
            palette.append(qRgb(i * 255 / 31, i * 255 / 31, i * 255 / 31));
    }
    // Quantize in a contiguous palette. Reserve the two fog slots only when writing indices.
    auto index = [&](QRgb p) {
        if (masked && qAlpha(p) < 128)
            return 255;
        int r = qRed(p), g = qGreen(p), b = qBlue(p);
        if (!cube)
            return exact.value(qRgb(r, g, b));
        const int color = ((r + 25) / 51 * 6 + (g + 25) / 51) * 6 + (b + 25) / 51;
        const int grey = 216 + qRound((r + g + b) * 31. / 765.);
        auto error = [&](QRgb q) {
            int dr = r - qRed(q), dg = g - qGreen(q), db = b - qBlue(q);
            return dr * dr + dg * dg + db * db;
        };
        return error(palette[grey]) < error(palette[color]) ? grey : color;
    };
    auto outputPalette = palette;
    outputPalette.resize(capacity);
    if (water) {
        outputPalette.insert(3, fog.color);
        outputPalette.insert(4, qRgb(fog.density, 0, 0));
    } else if (masked) {
        outputPalette.append(qRgb(0, 0, 255));
    }
    QByteArray data(12 + 40, '\0');
    auto word = [&](int at, quint32 v) { qToLittleEndian(v, data.data() + at); };
    data.replace(0, 4, "WAD3");
    word(4, 1);
    const QByteArray label = name.toLatin1().leftJustified(16, '\0');
    data.replace(12, 16, label);
    word(28, size.width());
    word(32, size.height());
    for (int n = 0; n < 4; ++n) {
        word(36 + 4 * n, quint32(data.size() - 12));
        const auto& mip = levels[n];
        for (int y = 0; y < mip.height(); ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(mip.constScanLine(y));
            for (int x = 0; x < mip.width(); ++x) {
                const int i = index(row[x]);
                data.append(char(water && i >= 3 ? i + 2 : i));
            }
        }
    }
    data.append('\0');
    data.append('\1');
    for (auto p : outputPalette) {
        data.append(char(qRed(p)));
        data.append(char(qGreen(p)));
        data.append(char(qBlue(p)));
    }
    while (data.size() % 4)
        data.append('\0');
    const int table = int(data.size());
    data.append(QByteArray(32, '\0'));
    word(8, table);
    word(table, 12);
    word(table + 4, table - 12);
    word(table + 8, table - 12);
    data[table + 12] = 0x43;
    data.replace(table + 16, 16, label);
    if (report) {
        report->reduced = cube;
        // WAD dimensions are multiples of 16, so mip 0 rows already have Qt's alignment.
        QImage preview(reinterpret_cast<const uchar*>(data.constData() + 12 + 40),
                       size.width(), size.height(), size.width(), QImage::Format_Indexed8);
        if (masked) outputPalette[255] = qRgba(0, 0, 255, 0);
        report->preview = preview.copy();
        report->preview.setColorTable(outputPalette);
    }
    return data;
}
} // namespace gams::wad
