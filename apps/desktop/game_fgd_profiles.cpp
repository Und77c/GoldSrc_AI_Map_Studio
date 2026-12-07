#include "game_fgd_profiles.h"
#include <QDir>

namespace gams {
namespace {
const QMap<QString, QStringList>& bundledProfiles() {
    static const auto profiles = [] {
        QMap<QString, QStringList> result;
        const QDir collection(":/fgd");
        for (const auto& name : collection.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QDir game(collection.filePath(name));
            for (const auto& file : game.entryList({"*.fgd"}, QDir::Files)) {
                if (!file.endsWith(".zh-CN.fgd"))
                    result[name].append(game.filePath(file));
            }
        }
        return result;
    }();
    return profiles;
}
}

QString map2PropDefinition(const QString& program, const QString& overrideFile) {
    if (!overrideFile.trimmed().isEmpty()) return QDir::fromNativeSeparators(overrideFile.trimmed());
    if (program.trimmed().isEmpty()) return {};
    return QFileInfo(program.trimmed()).dir().absoluteFilePath("map2prop.fgd");
}

QString configuredMap2PropDefinition(const QSettings& settings) {
    if (!settings.value("editor/build/useMap2Prop").toBool()) return {};
    return map2PropDefinition(settings.value("editor/build/map2PropProgram").toString(),
                             settings.value("editor/tools/map2PropFgd").toString());
}

CompilerResources compilerResources(Family family, const QString& directory, ToolArchitecture architecture,
                                    const QString& sharedDirectory) {
    CompilerResources resources;
    const auto specified = directory.trimmed();
    const auto resolved = specified.isEmpty() ? bundledCompilerDirectory(family, architecture) : specified;
    auto adapter = adapterFor(family);
    adapter->architecture = architecture;
    const auto program = resolved.isEmpty() ? QString{} : adapter->resolveProgram(Stage::CSG, resolved);
    const auto roots = compilerResourceDirectories(resolved, program, sharedDirectory);
    auto add = [&](QStringList& files, const QStringList& names) {
        const auto file = findCompilerResource(roots, names);
        if (!file.isEmpty() && !files.contains(file)) files << file;
    };
    const QString base = family == Family::SDHLT ? QStringLiteral("sdhlt") : QStringLiteral("zhlt");
    add(resources.fgds, {base + ".fgd"});
    if (family == Family::UnifiedHLTools) {
        add(resources.wads, {"hltools.wad", "sdhlt.wad", "zhlt.wad"});
        add(resources.wads, {"sdhlt.wad"});
    } else
        add(resources.wads, {base + ".wad"});
    return resources;
}

QStringList bundledGameFgds(const QString& profile) {
    return bundledProfiles().value(profile);
}

QVariantMap gameProfiles(const QSettings& settings) {
    auto profiles = settings.value("editor/game/profiles").toMap();
    // Seed once so that applying a rename or deletion remains effective after restart.
    if (settings.value("editor/game/twhlProfilesAdded").toBool()) return profiles;
    for (const auto& [name, paths] : bundledProfiles().asKeyValueRange()) {
        auto profile = profiles.value(name).toMap();
        if (profile.contains("fgds") || profile.contains("fgd")) continue;
        profile.insert("fgds", paths);
        profiles.insert(name, profile);
    }
    return profiles;
}

Family profileCompilerFamily(const QString& profile, const QVariantMap& saved) {
    const auto key = saved.value("family").toString();
    if (key == "合成测试编译器") return Family::Mock;
    if (key == "HLTools（统一命令行）") return Family::UnifiedHLTools;
    const int index = familyNames.indexOf(key);
    if (index >= 0) return Family(index);
    return profile == "Counter-Strike" ? Family::SDHLT : Family::ZHLT;
}

QStringList activeGameFgds(const QSettings& settings) {
    for (const auto* key : {"editor/game/fgds", "editor/game/fgd"})
        if (settings.contains(key)) return settings.value(key).toStringList();
    const auto name = settings.value("editor/game/profile", "Counter-Strike").toString();
    const auto profile = gameProfiles(settings).value(name).toMap();
    return profile.value("fgds", profile.value("fgd")).toStringList();
}
}
