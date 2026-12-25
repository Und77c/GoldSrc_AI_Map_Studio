#include "editor_sky.h"
#include <QDateTime>
#include "core/assets/sky_face.h"
#include <QFileInfo>
#include <algorithm>
#include <cmath>

namespace gams {
void EditorSky::load(const QStringList& roots, const QString& name, const QString& faceDirectory) {
    const auto located = assets::locateSky(name, roots, faceDirectory);
    if (!located || !located.value().missing.isEmpty()) {
        faces = {};
        signature.clear();
        return;
    }
    const auto& paths = located.value().paths;
    QStringList stamp;
    for (const auto& path : paths) {
        const QFileInfo file(path);
        stamp << file.canonicalFilePath() << QString::number(file.size())
              << QString::number(file.lastModified().toMSecsSinceEpoch());
    }
    if (signature == stamp)
        return;
    std::array<QImage, 6> loaded;
    for (int i = 0; i < 6; ++i) {
        loaded[i] = assets::readSkyFace(paths[i]);
        if (loaded[i].isNull()) {
            faces = {};
            signature.clear();
            return;
        }
    }
    signature = stamp;
    faces = std::move(loaded);
}
QRgb EditorSky::sample(QVector3D ray) const {
    const float x = ray.x(), y = ray.y(), z = ray.z();
    const float m = std::max({std::abs(x), std::abs(y), std::abs(z)});
    if (!available() || m == 0)
        return qRgb(98, 148, 190);
    int side;
    float s, t;
    if (std::abs(x) == m) {
        side = x > 0 ? 0 : 1;
        s = x > 0 ? -y : y;
        t = z;
    } else if (std::abs(y) == m) {
        side = y > 0 ? 2 : 3;
        s = y > 0 ? x : -x;
        t = z;
    } else {
        side = z > 0 ? 4 : 5;
        s = -y;
        t = z > 0 ? -x : x;
    }
    const auto& img = faces[side];
    return img.pixel(qBound(0, int((1 + s / m) * .5f * img.width()), img.width() - 1),
                     qBound(0, int((1 - t / m) * .5f * img.height()), img.height() - 1));
}
} // namespace gams
