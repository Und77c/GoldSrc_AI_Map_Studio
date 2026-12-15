#include "core/wad_core/archive.h"
#include "entity_library.h"
#include "ui_language.h"
#include <QDataStream>
#include <QPainter>
#include <QTemporaryDir>
#include <QtEndian>

namespace gams {
namespace {
const QColor backdrop("#101d26"), lit("#65efd1"), unlit("#1a343c");

QByteArray spriteBytes(const QImage& image) {
    QByteArray bytes("IDSP");
    QDataStream out(&bytes, QIODevice::Append);
    out.setByteOrder(QDataStream::LittleEndian);
    out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    // IDSP v2, parallel to view, opaque indexed color, one centered frame.
    out << qint32(2) << qint32(2) << qint32(0) << 36.f << qint32(image.width()) << qint32(image.height())
        << qint32(1) << 0.f << qint32(0) << quint16(256);
    for (auto color : {backdrop, lit, unlit})
        out << quint8(color.red()) << quint8(color.green()) << quint8(color.blue());
    out.writeRawData(QByteArray(253 * 3, '\0').constData(), 253 * 3);
    out << qint32(0) << qint32(-image.width() / 2) << qint32(image.height() / 2) << qint32(image.width())
        << qint32(image.height());
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const auto rgb = image.pixel(x, y);
            out << quint8(rgb == lit.rgb() ? 1 : rgb == unlit.rgb() ? 2 : 0);
        }
    return bytes;
}
} // namespace

QString digitPattern(bool sprites) { return sprites ? "sprites/gams/#.spr" : "GAMS_#"; }

QImage kitSymbol(int number) {
    if (number < 0 || number > 12)
        return {};
    QImage image(32, number < 10 ? 64 : 32, QImage::Format_RGB32);
    image.fill(backdrop);
    QPainter p(&image);
    p.setPen(Qt::NoPen);
    if (number < 10) {
        constexpr int codes[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
        const QPoint centers[] = {{16, 6}, {27, 19}, {27, 45}, {16, 58}, {5, 45}, {5, 19}, {16, 32}};
        for (int i = 0; i < 7; ++i) {
            p.save();
            p.translate(centers[i]);
            if (i % 3)
                p.rotate(90);
            const int half = i % 3 ? 12 : 10;
            p.setBrush(codes[number] & (1 << i) ? lit : unlit);
            p.drawPolygon(
                QPolygon{{-half, 0}, {3 - half, -3}, {half - 3, -3}, {half, 0}, {half - 3, 3}, {3 - half, 3}});
            p.restore();
        }
    } else if (number == 10) {
        p.setBrush(lit);
        p.drawPolygon(QPolygon{{9, 5}, {26, 16}, {9, 27}});
    } else if (number == 11) {
        p.fillRect(7, 7, 18, 18, QColor("#ff795e"));
    } else {
        p.setPen(QPen(QColor("#ffd07b"), 4));
        p.drawArc(7, 7, 18, 18, 20 * 16, -282 * 16);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ffd07b"));
        p.drawPolygon(QPolygon{{12, 7}, {22, 2}, {22, 12}});
    }
    return image;
}

Result<QString> exportKitAssets(const QDir& parent) {
    const QString folder = "GAMS-KZ";
    if (parent.exists(folder))
        return Error{"kit.exists", uiText("GAMS-KZ 已存在，请选择其他目录。"), parent.absolutePath()};
    QTemporaryDir staging(parent.filePath(".gams-kz-XXXXXX"));
    const Error failed{"kit.write", uiText("无法导出数字资源。"), parent.absolutePath()};
    if (!staging.isValid() || !QDir(staging.path()).mkpath("sprites/gams"))
        return failed;
    auto write = [&](const QString& relative, const QByteArray& bytes) {
        QFile file(staging.filePath(relative));
        return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size() &&
               file.flush();
    };
    QByteArray wadBytes("WAD3");
    wadBytes.append(8, '\0');
    QByteArray directory;
    const QString labels[] = {"GAMS_START", "GAMS_STOP", "GAMS_RESET"};
    for (int n = 0; n < 13; ++n) {
        const auto image = kitSymbol(n);
        const auto name = n < 10 ? digitPattern(false).replace('#', QString::number(n)) : labels[n - 10];
        if (n < 10 && !write(digitPattern(true).replace('#', QString::number(n)), spriteBytes(image)))
            return failed;
        const auto single = wad::fromImage(image, name);
        if (!single)
            return single.error();
        const auto entries = wad::directory(single.value());
        if (!entries || entries.value().size() != 1)
            return failed;
        const auto& entry = entries.value().first();
        auto record = single.value().right(32);
        qToLittleEndian<quint32>(quint32(wadBytes.size()), record.data());
        directory += record;
        wadBytes += single.value().mid(entry.offset, entry.diskSize);
    }
    qToLittleEndian<quint32>(quint32(directory.size() / 32), wadBytes.data() + 4);
    qToLittleEndian<quint32>(quint32(wadBytes.size()), wadBytes.data() + 8);
    wadBytes += directory;
    if (!write("gams_kz.wad", wadBytes) || !QDir().rename(staging.path(), parent.absoluteFilePath(folder)))
        return failed;
    staging.setAutoRemove(false);
    return parent.absoluteFilePath(folder);
}
} // namespace gams
