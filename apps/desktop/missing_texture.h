#pragma once
#include <QPainter>

namespace gams {
inline const QImage& missingMapTexture() {
    static const QImage tile = [] {
        QImage image(32, 32, QImage::Format_ARGB32);
        image.fill(Qt::black);
        QPainter painter(&image);
        painter.fillRect(0, 0, 16, 16, Qt::magenta);
        painter.fillRect(16, 16, 16, 16, Qt::magenta);
        painter.end();
        return image;
    }();
    return tile;
}
} // namespace gams
