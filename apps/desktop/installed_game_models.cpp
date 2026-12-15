#include "installed_game_models.h"
#include "game_resources.h"
#include <QFile>
#include <QRegularExpression>
#include <QSettings>

namespace gams {
namespace {
struct Game {
    const char* profile;
    const char* appId;
    const char* mod;
};
constexpr Game games[] = {
    {"Counter-Strike", "10", "cstrike"}, {"Half-Life", "70", "valve"},
    {"Sven Co-op 4.8", "225840", "svencoop"}, {"Opposing Force", "50", "gearbox"},
    {"Blue Shift", "130", "bshift"}, {"Day of Defeat", "30", "dod"},
    {"Team Fortress Classic", "20", "tfc"}, {"Deathmatch Classic", "40", "dmc"},
    {"Ricochet", "60", "ricochet"}, {"Counter-Strike Condition Zero Deleted Scenes", "80", "czeror"}
};

QString readMetadata(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 2 * 1024 * 1024) return {};
    return QString::fromUtf8(file.readAll());
}

QStringList steamLibraries(const QString& steamRoot) {
    QStringList libraries{steamRoot};
    // Steam's current library entries contain a "path" field. Older files use numbered pairs.
    const auto metadata = readMetadata(QDir(steamRoot).filePath("steamapps/libraryfolders.vdf"));
    static const QRegularExpression entry(R"vdf("(?:path|\d+)"\s*"([^"]+)")vdf",
                                          QRegularExpression::CaseInsensitiveOption);
    auto matches = entry.globalMatch(metadata);
    while (matches.hasNext()) {
        auto path = matches.next().captured(1).replace("\\\\", "\\");
        path = QDir::fromNativeSeparators(path);
        if (QDir::isAbsolutePath(path) && !libraries.contains(path, Qt::CaseInsensitive))
            libraries << path;
    }
    return libraries;
}
}

QString gameModFolder(const QString& profile) {
    for (const auto& game : games)
        if (profile.compare(game.profile, Qt::CaseInsensitive) == 0) return game.mod;
    return {};
}

QString localSteamRoot() {
    if (qEnvironmentVariableIsSet("GAMS_STEAM_ROOT")) return qEnvironmentVariable("GAMS_STEAM_ROOT");
#ifdef Q_OS_WIN
    QSettings user("HKEY_CURRENT_USER\\Software\\Valve\\Steam", QSettings::NativeFormat);
    const auto root = user.value("SteamPath").toString();
    if (QFileInfo(root).isDir()) return root;
    QSettings machine("HKEY_LOCAL_MACHINE\\SOFTWARE\\Valve\\Steam", QSettings::Registry32Format);
    return machine.value("InstallPath").toString();
#else
    return QDir::home().filePath(".steam/steam");
#endif
}

QStringList installedModelRoots(const QString& profile, const QStringList& fgds,
                                const QVariantMap& resources, const QString& steamRoot) {
    QString gameName = profile;
    for (const auto& path : fgds) {
        if (!path.startsWith(":/fgd/")) continue;
        gameName = QFileInfo(path).dir().dirName();
        break;
    }
    QStringList roots;
    auto add = [&](const QString& path) {
        if (path.isEmpty()) return;
        const QDir rootDir(path);
        if (!QFileInfo(rootDir.filePath("models")).isDir() && !QFileInfo(rootDir.filePath("sprites")).isDir())
            return;
        const auto root = QFileInfo(path).canonicalFilePath();
        if (!root.isEmpty() && !roots.contains(root, Qt::CaseInsensitive)) roots << root;
    };
    const auto mod = gamePath(resources, "modDir");
    const auto base = gamePath(resources, "baseDir");
    add(mod);
    add(base);
    for (const auto& game : games) {
        if (gameName.compare(game.profile, Qt::CaseInsensitive) != 0) continue;
        auto addInstallation = [&](const QDir& install) {
            add(install.filePath(game.mod));
            if (QLatin1StringView(game.mod) != u"svencoop") add(install.filePath("valve"));
        };
        // Localized mod directories often provide only part of the game's models.
        if (!mod.isEmpty()) addInstallation(QFileInfo(mod).dir());
        if (!base.isEmpty()) {
            addInstallation(QDir(base));
            if (QFileInfo(base).fileName().compare("valve", Qt::CaseInsensitive) == 0)
                addInstallation(QFileInfo(base).dir());
        }
        const auto exe = resources.value("gameExe").toString();
        if (QFileInfo(exe).isAbsolute()) addInstallation(QFileInfo(exe).dir());
        if (!QFileInfo(steamRoot).isDir()) break;
        static const QRegularExpression installField(R"vdf("installdir"\s*"([^"/\\:]+)")vdf",
                                                      QRegularExpression::CaseInsensitiveOption);
        for (const auto& library : steamLibraries(steamRoot)) {
            const QDir apps(QDir(library).filePath("steamapps"));
            const auto manifest = readMetadata(apps.filePath(QString("appmanifest_%1.acf").arg(game.appId)));
            const auto folder = installField.match(manifest).captured(1);
            if (folder.isEmpty() || folder == "." || folder == "..") continue;
            addInstallation(QDir(apps.filePath("common/" + folder)));
        }
        break;
    }
    return roots;
}
}
