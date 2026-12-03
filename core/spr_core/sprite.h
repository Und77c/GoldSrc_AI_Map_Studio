#pragma once
#include "core/project/result.h"
#include <QImage>
#include <QPoint>
namespace gams::spr {
struct Frame {
    QPoint origin;
    QSize size;
    qsizetype offset;
    int group, member;
    double seconds;
};
struct Sprite {
    QString source, sha256;
    int orientation{}, format{}, sync{}, groups{};
    float radius{}, beam{};
    QSize maximum;
    QRect extent;
    QList<QRgb> palette;
    QList<Frame> frames;
    QByteArray bytes;
    QImage image(int frame, bool raw = false) const;
};
Result<Sprite> open(const QString& path);
Result<Sprite> parse(QByteArray bytes, QString source = {});
} // namespace gams::spr
