#include "bsp_assets.h"
#include "bsp_transfer.h"
#include "game_fgd_profiles.h"
#include "game_resources.h"
#include "installed_game_models.h"
#include "user_preferences.h"

namespace gams {
BspProfile BspProfile::configured() {
    const auto settings = userPreferences::store();
    BspProfile profile;
    profile.game = settings.value("editor/game/profile", "Counter-Strike").toString();
    profile.fgds = activeGameFgds(settings);
    profile.resources = settings.value("editor/game/resources").toMap();
    profile.invertPitch = settings.value("editor/models/invertPitch").toBool();
    const auto game = settings.value("editor/game/profiles").toMap().value(profile.game).toMap();
    const auto family =
        Family(qBound(0, settings.value("family", int(profileCompilerFamily(profile.game, game))).toInt(),
                      int(familyNames.size() - 1)));
    const auto tools =
        compilerResources(family, settings.value("toolDir").toString(),
                          ToolArchitecture(settings.value("editor/compiler/architecture").toInt()));
    profile.compilerFgds = tools.fgds;
    profile.wads = tools.wads;
    const auto prop = configuredMap2PropDefinition(settings);
    if (!prop.isEmpty())
        profile.compilerFgds << prop;
    return profile;
}

std::shared_ptr<BspAssets> BspAssets::load(BspProfile profile, const QString& path, const QJsonArray& records,
                                           const QList<ScenePoint>& points) {
    auto result = std::make_shared<BspAssets>();
    if (profile.catalog) {
        result->catalog = *profile.catalog;
        result->paths = profile.fgds;
    } else {
        auto definitions = FgdCatalog::readFiles(profile.fgds);
        if (definitions) {
            result->catalog = definitions.value();
            result->paths = profile.fgds;
        } else
            result->errors << definitions.error().message;
    }
    for (const auto& companion : profile.compilerFgds) {
        if (result->paths.contains(companion, Qt::CaseInsensitive))
            continue;
        auto files = result->paths + QStringList{companion};
        auto merged = FgdCatalog::readFiles(files);
        if (merged) {
            result->catalog = merged.value();
            result->paths = files;
        } else
            result->errors << merged.error().message;
    }
    auto& models = result->models;
    QDir folder = QFileInfo(path).absoluteDir();
    if (folder.dirName().compare("maps", Qt::CaseInsensitive) == 0 && folder.cdUp())
        profile.roots.prepend(folder.absolutePath());
    models.roots = gameSearchRoots(profile.resources, profile.roots, {});
    models.installedRoots =
        installedModelRoots(profile.game, result->paths, profile.resources, localSteamRoot());
    models.invertPitch = profile.invertPitch;
    models.preloadFgdAssets(result->paths);
    QHash<int, QHash<QString, QString>> fields;
    for (const auto& point : points) {
        auto& values = fields[point.entity];
        const auto pairs = records.at(point.entity).toObject().value("pairs").toArray();
        for (const auto& item : pairs) {
            const auto pair = item.toArray();
            const auto key = pair.at(0).toString().toLower();
            if (!values.contains(key))
                values.insert(key, bspDisplayField(pair.at(1).toString()));
        }
    }
    models.refreshBsp(path, points, result->catalog, [&](int id, const char* key) {
        return fields.constFind(id).value().value(QLatin1String(key));
    });
    result->animated = models.animatedSprites;
    for (const auto& point : points) {
        if (auto* model = models.get(point.entity)) {
            ++result->mdlCount;
            const auto& sequences = model->mesh->sequences;
            if (model->sequence >= 0 && model->sequence < sequences.size() &&
                sequences[model->sequence].frames > 1)
                result->animated = true;
        } else if (models.sprite(point.entity))
            ++result->spriteCount;
    }
    return result;
}
} // namespace gams
