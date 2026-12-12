#include "project.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryFile>
#include <QUuid>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#endif
namespace gams {
namespace fs = std::filesystem;
namespace {
bool linked(const QString& p) {
#ifdef _WIN32
    const auto flags = GetFileAttributesW(reinterpret_cast<LPCWSTR>(p.utf16()));
    return flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return QFileInfo(p).isSymLink();
#endif
}
bool inside(QString candidate, QString base) {
    candidate = QDir::cleanPath(QDir::fromNativeSeparators(candidate));
    base = QDir::cleanPath(QDir::fromNativeSeparators(base));
    return !candidate.compare(base, Qt::CaseInsensitive) ||
           candidate.startsWith(base + "/", Qt::CaseInsensitive);
}
} // namespace
bool gameTree(const QString& p) {
    if (inside(p, "F:/175pt/cs16"))
        return true;
    QDir d(p);
    do {
        for (auto name : {"hl.exe", "hlds.exe", "hlds_run", "liblist.gam", "gameinfo.txt", "hl_linux", "hl.sh"})
            if (QFileInfo::exists(d.filePath(name)))
                return true;
    } while (d.cdUp());
    return false;
}
Result<Project> Project::open(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 1024 * 1024)
        return Error{"project.read", "Unreadable or oversized project", path};
    const auto obj = QJsonDocument::fromJson(f.readAll()).object();
    if (obj["schema_version"] != 1 || !obj["map"].isString() || !obj["wads"].isArray() ||
        !obj["rad"].isString() || !obj["bsp"].isString())
        return Error{"project.schema", "Invalid project.gams fields", path};
    Project p;
    p.root = QFileInfo(f).canonicalPath();
    auto resolve = [&](QString s) {
        return s.isEmpty() ? QString() : QDir::cleanPath(QDir(p.root).absoluteFilePath(s));
    };
    p.map = resolve(obj["map"].toString());
    p.rad = resolve(obj["rad"].toString());
    p.bsp = resolve(obj["bsp"].toString());
    if(obj.contains("asset_roots") && !obj["asset_roots"].isArray())
        return Error{"project.schema","Expected ordered asset_roots array",path};
    for(auto root:obj["asset_roots"].toArray()){
        if(!root.isString() || root.toString().trimmed().isEmpty())
            return Error{"project.schema","Invalid asset search root",path};
        p.assetRoots<<resolve(root.toString());
    }
    for (auto v : obj["wads"].toArray()) {
        if (!v.isString() || v.toString().isEmpty())
            return Error{"project.schema", "Invalid WAD path", path};
        p.wads << resolve(v.toString());
    }
    return p;
}
QString Project::textureLightPath() const {
    if (!rad.isEmpty()) return rad;
    if (map.isEmpty()) return root.isEmpty() ? QString{} : QDir(root).filePath("project.rad");
    const QFileInfo file(map);
    return file.dir().filePath(file.completeBaseName() + ".rad");
}
Result<bool> Project::create() const {
    QDir d(root);
    if (root.trimmed().isEmpty() || !d.exists() || gameTree(d.canonicalPath()))
        return Error{"project.root", "Choose an existing project directory outside game trees", root};
    auto rel = [&](QString p) { return p.isEmpty() ? QString() : d.relativeFilePath(p); };
    QJsonArray w;
    for (auto& s : wads)
        w.append(rel(s));
    QJsonObject obj{
        {"schema_version", 1}, {"map", rel(map)}, {"wads", w}, {"rad", rel(rad)}, {"bsp", rel(bsp)}};
    if(!assetRoots.isEmpty()){QJsonArray roots;for(const auto& dir:assetRoots)roots.append(rel(dir));obj["asset_roots"]=roots;}
    const auto bytes = QJsonDocument(obj).toJson();
    const QString target = d.filePath("project.gams");
    QTemporaryFile f(d.filePath("project-XXXXXX.tmp"));
    if (!f.open() || f.write(bytes) != bytes.size() || !f.flush())
        return Error{"project.create", f.errorString(), target};
    f.close();
    if (!f.rename(target))
        return Error{"project.create", f.errorString(), target};
    f.setAutoRemove(false);
    return true;
}
Result<QString> newWorkspace(const Project& p, bool release) {
    const QString root = QFileInfo(p.root).canonicalFilePath();
    const auto group = QDir(root).filePath(release ? "build_release" : "build_qa");
    const Error bad{"build.path", "Unsafe output path, source directory or game installation", group};
    if (root.isEmpty() || !QFileInfo(root).isDir() || gameTree(root) || linked(group))
        return bad;
    for (const auto& s : QStringList{p.map, p.bsp, p.rad} + p.wads) {
        if (s.isEmpty())
            continue;
        const auto info = QFileInfo(s);
        if (inside(info.absoluteFilePath(), group) ||
            (!info.canonicalFilePath().isEmpty() && inside(info.canonicalFilePath(), group)))
            return bad;
    }
    if (!QDir().mkpath(group) || linked(group) || QFileInfo(group).canonicalPath() != root || gameTree(group))
        return bad;
    auto dest = QDir(group).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
    std::error_code ec;
    if (!fs::create_directory(QFileInfo(dest).filesystemAbsoluteFilePath(), ec))
        return Error{"build.mkdir", QString::fromStdString(ec.message()), dest};
    return dest;
}
} // namespace gams
