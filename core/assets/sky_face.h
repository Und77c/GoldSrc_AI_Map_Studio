#pragma once
#include "core/project/result.h"
#include <QImage>
#include <QStringList>
#include <array>

namespace gams::assets {
QImage readSkyFace(const QString& path);
inline constexpr std::array skySides{"rt", "lf", "bk", "ft", "up", "dn"};
struct SkyBox {
    QStringList paths, missing, invalid;
    std::array<QImage, skySides.size()> previews;
    bool complete() const {
        return paths.size() == qsizetype(skySides.size()) && missing.isEmpty() && invalid.isEmpty();
    }
};
QStringList skyNames(const QStringList& roots);
Result<SkyBox> inspectSky(const QString& name, const QStringList& roots, bool preview = false);
} // namespace gams::assets
