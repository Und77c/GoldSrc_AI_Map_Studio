#include "game_fgd_profiles.h"
#include <QDir>
#include <QCoreApplication>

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

QString sharedCompilerResourceDirectory() {
    return QDir(QCoreApplication::applicationDirPath()).filePath("compiler-toolsets/shared");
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
    QList<QDir> roots;
    if (!directory.trimmed().isEmpty() && QDir(directory.trimmed()).exists()) {
        const auto adapter = adapterFor(family);
        adapter->architecture = architecture;
        const auto program = adapter->resolveProgram(Stage::CSG, directory);
        QDir package(program.isEmpty() ? directory.trimmed() : QFileInfo(program).absolutePath());
        roots << package;
        const QStringList archFolders{"win32", "win64", "x86", "x64"};
        if (archFolders.contains(package.dirName(), Qt::CaseInsensitive) && package.cdUp()) roots << package;
        const QStringList binFolders{"tools", "bin"};
        if (binFolders.contains(package.dirName(), Qt::CaseInsensitive) && package.cdUp()) roots << package;
        for (const auto& sub : binFolders) roots << QDir(package.filePath(sub));
    }
    if (!sharedDirectory.isEmpty()) roots << QDir(sharedDirectory);
    auto add = [&](QStringList& files, const QString& name) {
        for (const auto& root : roots) {
            const auto matches = root.entryInfoList({name}, QDir::Files | QDir::Readable);
            if (!matches.isEmpty()) {
                files << matches.first().canonicalFilePath();
                return;
            }
        }
    };
    const QString base = family == Family::SDHLT ? QStringLiteral("sdhlt") : QStringLiteral("zhlt");
    add(resources.fgds, base + ".fgd");
    add(resources.wads, base + ".wad");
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
