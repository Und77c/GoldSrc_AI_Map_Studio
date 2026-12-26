#include "game_fgd_profiles.h"
#include "services/compiler/bundled.h"
#include <QDir>

namespace gams {
namespace {
const QString retiredName = QStringLiteral("Sven Co-op 4.8");
const QString retiredFile = QStringLiteral(":/fgd/Sven Co-op 4.8/sven-coop4.8.fgd");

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

CompilerResources compilerResources(Family family, const QString& directory, ToolArchitecture architecture,
                                    const QString& sharedDirectory) {
    CompilerResources resources;
    const auto specified = directory.trimmed();
    if (specified.isEmpty() && architecture == ToolArchitecture::Auto) architecture = bundledToolArchitecture();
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
    if (family == Family::UnifiedHLTools)
        resources.fgds << ":/fgd-locales/hltools.fgd";
    else
        add(resources.fgds, {base + ".fgd"});
    if (usesSdhltToolWad(family)) {
        const auto wad = findSdhltToolWad(resolved, program, sharedDirectory);
        if (!wad.isEmpty()) resources.wads << wad;
    } else
        add(resources.wads, {base + ".wad"});
    return resources;
}

CompilerResources configuredResources(const QSettings& settings, Family main, const QString& directory) {
    const auto path = settings.value("editor/compiler/programs").toMap().value("CSG").toString().trimmed();
    if (!path.isEmpty()) {
        const int id = settings.value("editor/compiler/CSG/family").toInt() - 1;
        const auto fallback = id >= 0 && id < familyNames.size() ? Family(id) : main;
        const QFileInfo file(path);
        return compilerResources(programFamily(Stage::CSG, file.fileName(), fallback), file.absolutePath());
    }
    return compilerResources(main, directory, ToolArchitecture(settings.value("editor/compiler/architecture").toInt()));
}

QMap<QString, QString> compilerCaptions(const QStringList& games, const QStringList& compilers) {
    QMap<QString, QString> result;
    if (!games.contains(csFgdChinese)) return result;
    for (const auto& path : compilers) {
        const QFileInfo file(path);
        const auto name = file.fileName().toLower();
        if (name == "zhlt.fgd" || name == "sdhlt.fgd" || name == "hltools.fgd")
            result.insert(path, ":/fgd-locales/" + file.completeBaseName().toLower() + ".zh-CN.fgd");
    }
    return result;
}

QStringList bundledGameFgds(const QString& profile) {
    return bundledProfiles().value(profile);
}

QVariantMap gameProfiles(const QSettings& settings) {
    auto profiles = settings.value("editor/game/profiles").toMap();
    // A previously selected preset can have compiler and UI settings as well
    // as the built-in path. Keep profiles that point to actual local files.
    for (const auto& name : profiles.keys()) {
        auto saved = profiles.value(name).toMap();
        bool retired = false;
        for (const auto* key : {"fgd", "fgds"}) {
            auto paths = saved.value(key).toStringList();
            if (!paths.removeAll(retiredFile)) continue;
            saved.insert(key, paths);
            retired = true;
        }
        if (!retired) continue;
        if (name == retiredName && saved.value("fgds").toStringList().isEmpty() &&
            saved.value("fgd").toStringList().isEmpty())
            profiles.remove(name);
        else
            profiles.insert(name, saved);
    }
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

Family automaticCompiler(ToolArchitecture system, const QString& applicationDirectory) {
    if (system == ToolArchitecture::Auto) system = bundledToolArchitecture(applicationDirectory);
    if (system == ToolArchitecture::X86) return Family::SDHLT;
    if (bundledCompilerDirectory(Family::UnifiedHLTools, system, applicationDirectory).isEmpty() &&
        !bundledCompilerDirectory(Family::SDHLT, system, applicationDirectory).isEmpty())
        return Family::SDHLT;
    return Family::UnifiedHLTools;
}

Family configuredCompiler(const QSettings& settings, const QString& profile, const QVariantMap& saved) {
    if (!settings.contains("family")) return profileCompilerFamily(profile, saved);
    const auto selected = Family(qBound(0, settings.value("family").toInt(), int(familyNames.size() - 1)));
    if ((selected != Family::SDHLT && selected != Family::UnifiedHLTools) ||
        !settings.value("editor/compiler/automatic", true).toBool() ||
        !settings.value("toolDir").toString().trimmed().isEmpty() ||
        settings.value("editor/compiler/architecture").toInt() ||
        !settings.value("editor/compiler/programs").toMap().isEmpty()) return selected;
    for (const auto& name : stageNames)
        if (settings.value("editor/compiler/" + name + "/family").toInt()) return selected;
    return automaticCompiler();
}

Family profileCompilerFamily(const QString& profile, const QVariantMap& saved) {
    if (saved.value("automatic").toBool()) return automaticCompiler();
    const auto key = saved.value("family").toString();
    if (key == "合成测试编译器") return Family::Mock;
    if (key == "HLTools（统一命令行）") return Family::UnifiedHLTools;
    const int index = familyNames.indexOf(key);
    if (index >= 0) return Family(index);
    // Older non-CS profiles sometimes saved just a tool path, implicitly ZHLT.
    if (profile != "Counter-Strike" && (!saved.value("tools").toString().trimmed().isEmpty() ||
                                        !saved.value("programs").toMap().isEmpty())) return Family::ZHLT;
    return automaticCompiler();
}

QString activeGameProfile(const QSettings& settings) {
    const auto name = settings.value("editor/game/profile", "Counter-Strike").toString();
    if (name != retiredName || gameProfiles(settings).contains(name)) return name;
    const auto paths = settings.value("editor/game/fgds", settings.value("editor/game/fgd")).toStringList();
    for (const auto& path : paths)
        if (path != retiredFile) return name;
    return "Counter-Strike";
}

QStringList activeGameFgds(const QSettings& settings) {
    const auto name = activeGameProfile(settings);
    for (const auto* key : {"editor/game/fgds", "editor/game/fgd"}) {
        if (!settings.contains(key)) continue;
        auto paths = settings.value(key).toStringList();
        if (!paths.removeAll(retiredFile) || !paths.isEmpty() ||
            settings.value("editor/game/profile").toString() == name) return paths;
        break;
    }
    const auto profile = gameProfiles(settings).value(name).toMap();
    if (profile.isEmpty() && name == "Counter-Strike" &&
        settings.value("editor/game/profile").toString() == retiredName) return {csFgdOriginal};
    return profile.value("fgds", profile.value("fgd")).toStringList();
}
}
