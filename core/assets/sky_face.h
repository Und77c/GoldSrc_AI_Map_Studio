#pragma once
#include "core/project/result.h"
#include <QImage>
#include <QStringList>
#include <array>

namespace gams::assets {
QImage readSkyFace(const QString& path);
inline constexpr std::array skySides{"rt", "lf", "bk", "ft", "up", "dn"};
struct SkyPaths {
    QStringList paths, missing;
};
Result<SkyPaths> locateSky(const QString& name, const QStringList& roots, const QString& faceDirectory = {});
struct SkyBox {
    QStringList paths, missing, invalid;
    std::array<QImage, skySides.size()> previews;
    bool complete() const {
        return paths.size() == qsizetype(skySides.size()) && missing.isEmpty() && invalid.isEmpty();
    }
};
QString skyNameFromFile(const QString& fileName);
QStringList skyNames(const QStringList& roots, const QString& faceDirectory = {});
Result<SkyBox> inspectSky(const QString& name, const QStringList& roots, bool preview = false,
                          const QString& faceDirectory = {});
} // namespace gams::assets
