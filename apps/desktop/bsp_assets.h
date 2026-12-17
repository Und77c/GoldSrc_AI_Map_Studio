#pragma once
#include "map_models.h"
#include <QJsonArray>
#include <QVariantMap>

namespace gams {
struct BspProfile {
    QStringList fgds, compilerFgds, roots, wads;
    QVariantMap resources;
    QString game;
    bool invertPitch{};
    std::optional<FgdCatalog> catalog;
    static BspProfile configured();
};

struct BspAssets {
    MapModels models;
    FgdCatalog catalog;
    QStringList paths, errors;
    int mdlCount{}, spriteCount{};
    bool animated{};
    static std::shared_ptr<BspAssets> load(BspProfile profile, const QString& path, const QJsonArray& records,
                                           const QList<ScenePoint>& points);
};
} // namespace gams
