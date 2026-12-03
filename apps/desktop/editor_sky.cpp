#include "editor_sky.h"
#include <QDateTime>
#include <QDir>
#include "core/assets/sky_face.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace gams {
void EditorSky::load(const QStringList& roots, const QString& name) {
    static const QRegularExpression safe("^[a-zA-Z0-9_-]{1,64}$");
    QStringList paths, stamp;
    if (safe.match(name).hasMatch())
        for (const auto& root : roots) {
            const auto directory = QFileInfo(root).canonicalFilePath();
            if (directory.isEmpty())
                continue;
            paths.clear();
            stamp.clear();
            for (const auto* suffix : {"rt", "lf", "bk", "ft", "up", "dn"}) {
                const QFileInfo file(QDir(directory).filePath("gfx/env/" + name + suffix + ".tga"));
                const auto path = file.canonicalFilePath();
                const auto relative = QDir(directory).relativeFilePath(path);
                if (path.isEmpty() || !QDir::isRelativePath(relative) || relative.startsWith("../"))
                    break;
                paths << path;
                stamp << path << QString::number(file.size())
                      << QString::number(file.lastModified().toMSecsSinceEpoch());
            }
            if (paths.size() == 6)
                break;
        }
    if (paths.size() != 6) {
        faces = {};
        signature.clear();
        return;
    }
    if (signature == stamp)
        return;
    signature = stamp;
    std::array<QImage, 6> loaded;
    for (int i = 0; i < 6; ++i) {
        loaded[i] = assets::readSkyFace(paths[i]);
        if (loaded[i].isNull()) {
            faces = {};
            return;
        }
    }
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
