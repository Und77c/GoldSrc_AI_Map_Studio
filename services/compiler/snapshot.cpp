#include "snapshot.h"
#include "snapshot_publish.h"
#include "core/map_core/source.h"
#include "services/qa/qa.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>
#include <future>
#ifdef Q_OS_WIN
#include <QThread>
#include <qt_windows.h>
#endif

namespace gams {
Result<bool> detail::publishSnapshotDirectory(const QDir& workspace, const QString& stagedName) {
    if (!validBuildFileName(stagedName) || stagedName == "." || stagedName == "..")
        return Error{"build.snapshot", "Invalid snapshot staging directory", workspace.path()};
#ifdef Q_OS_WIN
    // An open child file can briefly prevent renaming the directory. Keep
    // the verified staging area intact and never replace a competing snapshot.
    const auto native = [&](const QString& name) {
        auto path = QDir::toNativeSeparators(workspace.absoluteFilePath(name));
        if (path.size() >= MAX_PATH && !path.startsWith("\\\\?\\"))
            path = path.startsWith("\\\\") ? "\\\\?\\UNC\\" + path.mid(2) : "\\\\?\\" + path;
        return path.toStdWString();
    };
    const auto source = native(stagedName), destination = native("snapshot");
    DWORD errorCode = ERROR_SUCCESS;
    for (int delay : {0, 10, 20, 40, 80, 160, 320, 400}) {
        if (delay) QThread::msleep(delay);
        if (MoveFileW(source.c_str(), destination.c_str())) return true;
        errorCode = GetLastError();
        if ((errorCode != ERROR_SHARING_VIOLATION && errorCode != ERROR_LOCK_VIOLATION &&
             errorCode != ERROR_ACCESS_DENIED) || workspace.exists("snapshot"))
            break;
    }
    return Error{"build.snapshot", QString("无法发布输入快照（Windows 错误 %1）。").arg(errorCode), workspace.path()};
#else
    if (!QDir(workspace).rename(stagedName, "snapshot"))
        return Error{"build.snapshot", "Cannot publish complete snapshot", workspace.path()};
    return true;
#endif
}
bool validBuildFileName(const QString& name) {
    static const QRegularExpression invalid(R"re([<>:"/\\|?*\x00-\x1f])re");
    static const QRegularExpression device(R"(^(?:con|conin\$|conout\$|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³]) *(?:\.|$))",
                                           QRegularExpression::CaseInsensitiveOption);
    return !name.isEmpty() && !name.endsWith('.') && !name.endsWith(' ') &&
           !invalid.match(name).hasMatch() && !device.match(name).hasMatch();
}
namespace {
QString digest(const QByteArray& bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
QJsonObject snapshotContents(const BuildSnapshot& snapshot) {
    QJsonObject data{{"schema", snapshot.resources ? 2 : 1}, {"revision", snapshot.identity}, {"files", snapshot.files}};
    if (snapshot.resources) data["resources"] = *snapshot.resources;
    return data;
}
QString snapshotId(const BuildSnapshot& snapshot) {
    return digest(QJsonDocument(snapshotContents(snapshot)).toJson(QJsonDocument::Compact));
}
bool safeWad(const QString& name) {
    static const QRegularExpression unsafe(R"([\\/:*?"<>|;\x00-\x1f])");
    return name.endsWith(".wad", Qt::CaseInsensitive) && !name.contains(unsafe);
}
Error error(const QString& message, const QString& path) { return {"build.snapshot", message, path}; }
bool nameForRole(const QString& role, const QString& name) {
    return (role == "map" && name == "level.map") || (role == "wad" && safeWad(name)) ||
           (role == "rad" && name == "input.rad") || (role == "hull" && name == "input.hull");
}
Result<bool> verifyFile(const QJsonObject& entry, const QDir& directory, QByteArray* preview = nullptr) {
    const auto name = entry["name"].toString();
    if (!nameForRole(entry["role"].toString(), name))
        return error("Invalid snapshot filename or role", name);
    const auto path = directory.filePath(name);
    QFileInfo file(path);
    if (!file.isFile() || file.isSymLink() || file.canonicalPath() != directory.canonicalPath() ||
        file.size() != entry["bytes"].toInteger(-1))
        return error("Missing or changed snapshot file", path);
    if (preview && entry["role"] == "map") {
        // Hash the entire file, retaining only the bytes that the dialog can display.
        QFile input(path);
        if (!input.open(QIODevice::ReadOnly)) return error(input.errorString(), path);
        QCryptographicHash sha(QCryptographicHash::Sha256);
        *preview = input.read(1024 * 1024);
        sha.addData(*preview);
        if (input.error() != QFile::NoError || !sha.addData(&input) || input.error() != QFile::NoError ||
            input.pos() != file.size() || sha.result().toHex() != entry["sha256"].toString().toLatin1())
            return error("Snapshot SHA256 mismatch", path);
        return true;
    }
    auto hash = hashFile(path);
    if (!hash || hash.value() != entry["sha256"].toString())
        return error("Snapshot SHA256 mismatch", path);
    return true;
}
bool runtimeResource(const QString& path) {
    const auto extension = QFileInfo(path).suffix().toLower();
    return extension == "wav" || extension == "mdl" || extension == "spr" ||
           (extension == "tga" && QFileInfo(path).path() == "gfx/env");
}
bool validResourcePath(const QString& path) {
    if (!runtimeResource(path)) return false;
    for (const auto& part : path.split('/'))
        if (!validBuildFileName(part)) return false;
    return true;
}
Result<bool> verifyResource(const QDir& folder, const QJsonObject& entry, const QString& subdir = "resources") {
    const auto name = entry["game_path"].toString();
    if (!validResourcePath(name)) return error("无效的快照资源路径", name);
    auto path = folder.path();
    for (const auto& part : (subdir + "/" + name).split('/')) {
        path = QDir(path).filePath(part);
        const QFileInfo info(path);
        if (info.isSymLink() || info.isJunction()) return error("快照资源路径被重定向", path);
    }
    const QFileInfo file(path);
    if (!file.isFile() || file.size() != entry["bytes"].toInteger(-1))
        return error("快照资源缺失或大小已改变", path);
    const auto hash = hashFile(path);
    if (!hash || hash.value() != entry["sha256"].toString()) return error("快照资源 SHA-256 不符", path);
    return true;
}
Result<bool> copyResource(const QString& source, const QDir& dest, const QJsonObject& entry) {
    const auto name = entry["game_path"].toString();
    if (!validResourcePath(name)) return error("无效的快照资源路径", name);
    const auto target = dest.filePath("resources/" + name);
    if (!dest.mkpath(QFileInfo(target).absolutePath()) || !QFile::copy(source, target))
        return error("无法复制快照资源", name);
    auto verified = verifyResource(dest, entry);
    if (!verified) return verified;
    if (name.endsWith(".wav", Qt::CaseInsensitive) || name.endsWith(".tga", Qt::CaseInsensitive))
        return assets::validatePlacement(target);
    return true;
}
QStringList knownSeedReferences(const BuildSnapshot& snapshot, const SeedResourceReferences* seedInputs) {
    return seedInputs && seedInputs->mapFile == snapshot.files.first().toObject() ? seedInputs->gamePaths : QStringList{};
}
Result<bool> captureResources(BuildSnapshot& snapshot, const QDir& staging, const MapDocument& map,
                              const QStringList& roots, const FgdCatalog& fgd, QList<Error>& problems,
                              const QStringList& priorReferences, const QString& pendingModelDirectory,
                              const QString& skyDirectory = {}) {
    QList<assets::PackageResource> selected;
    problems = assets::checkEntityResources(map, roots, fgd, &selected, priorReferences, pendingModelDirectory, skyDirectory);
    // A failed preflight still retains the MAP, WAD and RAD for inspection.
    if (!problems.isEmpty()) return true;
    snapshot.resources.emplace();
    for (const auto& resource : selected) {
        QJsonObject entry{{"game_path", resource.gamePath}, {"source", resource.source},
                          {"bytes", QFileInfo(resource.source).size()}, {"sha256", resource.sha256}};
        if (resource.gamePath.endsWith(".mdl", Qt::CaseInsensitive))
            entry["model_companion"] = resource.modelCompanion;
        auto copied = copyResource(resource.source, staging, entry);
        if (!copied) return copied.error();
        snapshot.resources->append(entry);
    }
    return true;
}
QStringList resourceRoots(const Project& project, const BuildSnapshot& snapshot) {
    if (!project.assetRoots.isEmpty()) {
        auto roots = project.assetRoots;
        if (QDir(project.root).exists("models/gams") && !roots.contains(project.root)) roots.append(project.root);
        return roots;
    }
    QStringList roots{project.root, QFileInfo(snapshot.files.first().toObject()["source"].toString()).absolutePath()};
    roots.removeDuplicates();
    return roots;
}
Result<CapturedInputs> publishSnapshot(const BuildSnapshot& snapshot, const MapDocument& map,
                                       QTemporaryDir& temp, const QDir& workspace) {
    if (snapshot.identity["map_sha256"] != map.sha256())
        return error("MAP changed during capture", workspace.path());
    if (snapshot.resources && !QDir(temp.path()).mkpath("resources"))
        return error("无法创建快照资源目录", temp.path());
    const auto encoded = QJsonDocument(snapshot.record()).toJson();
    if (encoded.size() > 4 * 1024 * 1024)
        return error("Snapshot manifest exceeds the read limit", workspace.path());
    auto saved = writeFile(QDir(temp.path()).filePath("snapshot.json"), encoded);
    if (!saved)
        return saved.error();
    auto published = detail::publishSnapshotDirectory(workspace, QFileInfo(temp.path()).fileName());
    if (!published) return published.error();
    temp.setAutoRemove(false);
    return CapturedInputs{snapshot, map};
}
} // namespace
BuildMapRevision BuildMapRevision::capture(const MapDraft& draft) {
    return {draft.sourcePath(),        draft.documentId().toString(QUuid::WithoutBraces),
            draft.original().sha256(), draft.revision(),
            draft.document(),          draft.revisionReason()};
}
QJsonObject BuildMapRevision::identity() const {
    QJsonObject result{{"kind", "draft"},
            {"document_id", documentId},
            {"revision", QString::number(revision)},
            {"base_sha256", baseHash},
            {"map_sha256", map.sha256()},
            {"reason", reason},
            {"parent_revision",
             revision ? QJsonValue(QString::number(revision - 1)) : QJsonValue(QJsonValue::Null)}};
    if (!unfilteredMapHash.isEmpty()) {
        result["visible_only"] = true;
        result["unfiltered_map_sha256"] = unfilteredMapHash;
    }
    if (!preTerrainLayerMapHash.isEmpty())
        result["pre_terrain_layer_map_sha256"] = preTerrainLayerMapHash;
    return result;
}
QJsonObject BuildSnapshot::record() const {
    auto data = snapshotContents(*this);
    data["snapshot_id"] = id;
    return data;
}
QList<assets::PackageResource> BuildSnapshot::archivedResources(const QDir& workspace) const {
    QList<assets::PackageResource> result;
    if (!resources) return result;
    for (const auto value : *resources) {
        const auto entry = value.toObject();
        const auto name = entry["game_path"].toString();
        result.append({workspace.filePath("snapshot/resources/" + name), name, entry["sha256"].toString()});
    }
    return result;
}
Result<SeedResourceReferences> BuildSnapshot::seedReferences(const QDir& workspace) const {
    SeedResourceReferences result{files.first().toObject(), {}};
    if (!resources) return result;
    // Older inventories have no roles. Recover the dependency graph from the verified
    // archived models, before looking at any replacement files in the live project.
    QSet<QString> legacyCompanions;
    QMap<QString, Error> legacyErrors;
    for (const auto value : *resources) {
        const auto entry = value.toObject();
        const auto path = entry["game_path"].toString();
        if (path.endsWith(".mdl", Qt::CaseInsensitive) && !entry.contains("model_companion")) {
            if (legacyCompanions.contains(path.toCaseFolded())) continue;
            QStringList companions;
            const auto valid = assets::validatePlacement(workspace.filePath("snapshot/resources/" + path), &companions);
            if (!valid) legacyErrors.insert(path.toCaseFolded(), valid.error());
            for (const auto& name : companions)
                legacyCompanions.insert(QDir::cleanPath(QFileInfo(path).path() + "/" + name).toCaseFolded());
        }
    }
    for (const auto value : *resources) {
        const auto entry = value.toObject();
        const auto path = entry["game_path"].toString();
        if (path.endsWith(".mdl", Qt::CaseInsensitive)) {
            if (entry["model_companion"].toBool(legacyCompanions.contains(path.toCaseFolded()))) continue;
            const auto invalid = legacyErrors.constFind(path.toCaseFolded());
            if (invalid != legacyErrors.cend()) return invalid.value();
        } else if (!path.endsWith(".spr", Qt::CaseInsensitive) &&
                   !(path.startsWith("sound/", Qt::CaseInsensitive) && path.endsWith(".wav", Qt::CaseInsensitive))) {
            continue;
        }
        result.gamePaths.append(path);
    }
    return result;
}
QJsonArray BuildSnapshot::legacyInputs() const {
    QJsonArray result;
    for (const auto& value : files) {
        const auto e = value.toObject();
        result.append(QJsonObject{{"source", e["source"]}, {"staged", e["name"]}, {"sha256", e["sha256"]}});
    }
    return result;
}
static QStringList resolveDiskWads(const Project& project, const QStringList& configured, const QByteArray& bytes) {
    auto wads = project.wads;
    const auto field = worldWads(bytes);
    if (!field || !field.value()) return wads; // stageInputs reports malformed declarations.
    QStringList roots{QFileInfo(project.map).absolutePath()};
    roots.append(project.assetRoots);
    for (const auto& ref : field.value()->refs) {
        const auto relative = QDir::fromNativeSeparators(ref.trimmed());
        const auto name = QFileInfo(relative).fileName();
        auto matches = [&](const QString& path) {
            return QFileInfo(path).fileName().compare(name, Qt::CaseInsensitive) == 0;
        };
        const auto existing = std::find_if(wads.begin(), wads.end(), matches);
        if (existing != wads.end() && QFileInfo(*existing).isFile()) continue;
        QStringList candidates;
        for (const auto& root : roots)
            candidates << QDir(root).absoluteFilePath(relative) << QDir(root).filePath(name);
        for (const auto& path : configured)
            if (matches(path)) candidates << path;
        for (const auto& path : candidates) {
            const QFileInfo candidate(path);
            if (!candidate.isFile()) continue;
            if (existing == wads.end()) wads.append(candidate.canonicalFilePath());
            else *existing = candidate.canonicalFilePath();
            break;
        }
    }
    return wads;
}
Result<CapturedInputs> freezeInputs(const Project& p, const std::optional<BuildMapRevision>& draft,
                                   const QDir& workspace, const FgdCatalog& fgd, QList<Error>& problems,
                                   const QString& hullFile, const SeedResourceReferences* seedInputs,
                                   const QString& pendingModelDirectory, const QString& compilerWad,
                                   const std::optional<QStringList>& diskWadCandidates,
                                   const QMap<QString, QString>& skyDirectories) {
    QTemporaryDir temp(workspace.filePath(".capture-XXXXXX"));
    if (!temp.isValid())
        return error("Cannot create private snapshot directory", workspace.path());
    const QDir staging(temp.path());
    const auto mapPath = QFileInfo(p.map).absoluteFilePath();
    if (draft && QFileInfo(draft->sourcePath) != QFileInfo(mapPath))
        return error("The selected draft belongs to a different project MAP", draft->sourcePath);
    const auto map = draft ? Result<MapDocument>(draft->map) : MapDocument::read(mapPath);
    if (!map)
        return map.error();
    const auto mapBytes = map.value().originalBytes();
    auto wrote = writeFile(staging.filePath("level.map"), mapBytes);
    if (!wrote)
        return wrote.error();
    const auto& mapHash = map.value().sha256();
    const auto diskId = digest(QFileInfo(mapPath).canonicalFilePath().toUtf8() + '\0' + mapHash.toLatin1());
    BuildSnapshot snapshot;
    snapshot.identity = draft ? draft->identity()
                              : QJsonObject{{"kind", "disk"},
                                            {"document_id", diskId},
                                            {"revision", "0"},
                                            {"base_sha256", mapHash},
                                            {"map_sha256", mapHash},
                                            {"reason", "disk_import"},
                                            {"parent_revision", QJsonValue(QJsonValue::Null)}};
    auto fileEntry = [](QString role, QString name, QString path, qint64 size, QString hash) {
        return QJsonObject{{"role", role}, {"name", name}, {"source", path}, {"bytes", size}, {"sha256", hash}};
    };
    snapshot.files.append(fileEntry("map", "level.map", mapPath, mapBytes.size(), mapHash));
    QSet<QString> names;
    auto collect = [&](const QString& path, const QString& name, const QString& role) -> Result<bool> {
        QFileInfo file(path);
        if (!file.isFile())
            return error("Missing declared input", path);
        auto hash = hashFile(path);
        if (!hash)
            return hash.error();
        if (!QFile::copy(path, staging.filePath(name)))
            return error("Cannot freeze input", path);
        snapshot.files.append(fileEntry(role, name, file.absoluteFilePath(), file.size(), hash.value()));
        return true;
    };
    const auto wads = !draft && diskWadCandidates ? resolveDiskWads(p, *diskWadCandidates, mapBytes) : p.wads;
    for (const auto& wad : wads) {
        const auto name = QFileInfo(wad).fileName();
        if (!safeWad(name) || names.contains(name.toCaseFolded()))
            return Error{"build.wad", "Invalid or ambiguous WAD filename", wad};
        names.insert(name.toCaseFolded());
        auto result = collect(wad, name, "wad");
        if (!result)
            return result.error();
    }
    if (!compilerWad.isEmpty()) {
        const auto name = QStringLiteral("sdhlt.wad");
        const auto key = name.toCaseFolded();
        if (!names.contains(key)) {
            const auto result = collect(compilerWad, name, "wad");
            if (!result) return result.error();
        }
        const auto field = worldWads(mapBytes);
        if (field && (!field.value() || std::none_of(field.value()->refs.cbegin(), field.value()->refs.cend(),
                [&](QString ref) {
                    return QFileInfo(ref.trimmed().replace('\\', '/')).fileName().compare(name, Qt::CaseInsensitive) == 0;
                })))
            snapshot.identity["automatic_compiler_wad"] = name;
    }
    if (!hullFile.isEmpty()) {
        auto result = collect(QFileInfo(mapPath).dir().absoluteFilePath(hullFile), "input.hull", "hull");
        if (!result) return result.error();
    }
    const auto radPath = p.textureLightPath();
    if (!p.rad.isEmpty() || QFileInfo(radPath).isFile()) {
        auto result = collect(radPath, "input.rad", "rad");
        if (!result)
            return result.error();
    }
    for (const auto& value : snapshot.files) {
        const auto e = value.toObject();
        // Large WADs need two independent reads after copying. Overlap only
        // this pair, keeping the memory and worker count bounded per build.
        const bool parallel = e["role"] == "wad" && e["bytes"].toInteger() >= 8 * 1024 * 1024;
        std::future<Result<QString>> sourceHash;
        if (parallel)
            sourceHash = std::async(hashFile, e["source"].toString());
        auto ok = verifyFile(e, staging);
        if (!ok)
            return ok.error();
        if (draft && e["role"] == "map")
            continue;
        const auto hash = parallel ? sourceHash.get() : hashFile(e["source"].toString());
        if (!hash || hash.value() != e["sha256"].toString())
            return error("Input changed during capture", e["source"].toString());
    }
    auto captured = captureResources(snapshot, staging, map.value(), resourceRoots(p, snapshot), fgd, problems,
                                     knownSeedReferences(snapshot, seedInputs), pendingModelDirectory,
                                     skyDirectories.value(assets::mapSkyName(map.value()).toLower()));
    if (!captured) return captured.error();
    snapshot.id = snapshotId(snapshot);
    return publishSnapshot(snapshot, map.value(), temp, workspace);
}
Result<BuildSnapshot> verifySnapshot(const QDir& workspace, const QString& expectedId, QByteArray* verifiedMapPreview) {
    QByteArray preview;
    const QDir folder(workspace.filePath("snapshot"));
    const QFileInfo folderInfo(folder.path());
    if (!folder.exists() || folderInfo.isSymLink() || folderInfo.isJunction() ||
        QFileInfo(folder.canonicalPath()).absolutePath() != workspace.canonicalPath())
        return error("Missing or redirected snapshot directory", folder.path());
    QFile file(folder.filePath("snapshot.json"));
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
        return error("Cannot read snapshot manifest", file.fileName());
    auto record = QJsonDocument::fromJson(file.readAll()).object();
    BuildSnapshot snapshot{record["revision"].toObject(), record["files"].toArray(),
                           record["snapshot_id"].toString()};
    const int schema = record["schema"].toInt();
    if (schema == 2 && record["resources"].isArray()) snapshot.resources = record["resources"].toArray();
    else if (schema != 1 || record.contains("resources")) return error("Invalid snapshot schema", folder.path());
    if (snapshot.files.isEmpty() || snapshot.id != expectedId || snapshot.id != snapshotId(snapshot) ||
        snapshot.files.first().toObject()["role"] != "map" ||
        snapshot.identity["map_sha256"] != snapshot.files.first().toObject()["sha256"])
        return error("Snapshot identity or manifest mismatch", folder.path());
    QSet<QString> names;
    for (const auto& value : snapshot.files) {
        const auto e = value.toObject();
        const auto key = e["name"].toString().toCaseFolded();
        if (names.contains(key))
            return error("Duplicate snapshot filename", key);
        names.insert(key);
        auto verified = verifyFile(e, folder, verifiedMapPreview ? &preview : nullptr);
        if (!verified)
            return verified.error();
    }
    QSet<QString> gamePaths;
    if (snapshot.resources) {
        for (const auto value : *snapshot.resources) {
            const auto entry = value.toObject();
            const auto key = entry["game_path"].toString().toCaseFolded();
            if (gamePaths.contains(key)) return error("重复的快照资源路径", key);
            gamePaths.insert(key);
            auto verified = verifyResource(folder, entry);
            if (!verified) return verified.error();
        }
    }
    if (verifiedMapPreview) *verifiedMapPreview = std::move(preview);
    return snapshot;
}
Result<CapturedInputs> reuseSnapshot(const Project& project, const QString& previousBuild,
                                    const QDir& workspace, const QString& expectedId,
                                    const FgdCatalog& fgd, QList<Error>& problems, const SeedResourceReferences* seedInputs,
                                    const QString& pendingModelDirectory) {
    const QDir previous(QFileInfo(previousBuild).canonicalFilePath());
    const auto group = QFileInfo(previous.path()).absolutePath();
    const QDir projectRoot(QFileInfo(project.root).canonicalFilePath());
    if (previousBuild.isEmpty() ||
        (group != projectRoot.filePath("build_qa") && group != projectRoot.filePath("build_release")))
        return error("Select a build from this project", previousBuild);
    QFile manifest(previous.filePath("manifest.json"));
    if (!manifest.open(QIODevice::ReadOnly) || manifest.size() > 4 * 1024 * 1024)
        return error("Cannot read selected build", previousBuild);
    const auto build = QJsonDocument::fromJson(manifest.readAll()).object();
    if (!expectedId.isEmpty() && build["snapshot_id"] != expectedId)
        return error("输入快照与选中的历史记录不符。", previousBuild);
    auto checked = verifySnapshot(previous, build["snapshot_id"].toString());
    if (!checked)
        return checked.error();
    auto snapshot = checked.value();
    const auto priorReferences = knownSeedReferences(snapshot, seedInputs);
    if (build["map_revision"].toObject() != snapshot.identity ||
        build["inputs"].toArray() != snapshot.legacyInputs())
        return error("Build and snapshot provenance disagree", previousBuild);
    QTemporaryDir temp(workspace.filePath(".replay-XXXXXX"));
    if (!temp.isValid())
        return error("Cannot prepare archived inputs", workspace.path());
    const QDir dest(temp.path()), source(previous.filePath("snapshot"));
    for (const auto value : snapshot.files) {
        const auto entry = value.toObject();
        const auto name = entry["name"].toString();
        if (!QFile::copy(source.filePath(name), dest.filePath(name)))
            return error("Cannot copy archived input", name);
        auto ok = verifyFile(entry, dest);
        if (!ok)
            return ok.error();
    }
    const auto map = MapDocument::read(dest.filePath("level.map"));
    if (!map) return map.error();
    if (snapshot.resources) {
        for (const auto value : *snapshot.resources) {
            const auto entry = value.toObject();
            auto copied = copyResource(source.filePath("resources/" + entry["game_path"].toString()), dest, entry);
            if (!copied) return copied.error();
        }
    } else if (!expectedId.isEmpty() && build["package_files"].isObject()) {
        // Older successful packages already contain the selected files, including model companions.
        const auto package = build["package_files"].toObject();
        snapshot.resources.emplace();
        for (auto it = package.begin(); it != package.end(); ++it) {
            if (!runtimeResource(it.key())) continue;
            if (!validResourcePath(it.key())) return error("无效的历史资源路径", it.key());
            const auto path = previous.filePath("package/" + it.key());
            const QJsonObject entry{{"game_path", it.key()}, {"source", path},
                                    {"bytes", QFileInfo(path).size()}, {"sha256", it.value()}};
            auto verified = verifyResource(previous, entry, "package");
            if (!verified) return verified.error();
            auto copied = copyResource(path, dest, entry);
            if (!copied) return copied.error();
            snapshot.resources->append(entry);
        }
    } else {
        const auto roots = expectedId.isEmpty() ? resourceRoots(project, snapshot) : QStringList{};
        auto captured = captureResources(snapshot, dest, map.value(), roots, fgd, problems, priorReferences, pendingModelDirectory);
        if (!captured) return captured.error();
        if (!expectedId.isEmpty() && !problems.isEmpty())
            problems.prepend({"build.snapshot", "旧快照和历史资源包均未保存所需资源。请从工程输入编译以建立完整快照。", previousBuild});
    }
    if (snapshot.resources && problems.isEmpty()) {
        // Check the MAP against the restored files; an intact legacy package can still be incomplete.
        QList<assets::PackageResource> required;
        const FgdCatalog intrinsicFields;
        const auto& fields = checked.value().resources ? intrinsicFields : fgd;
        problems = assets::checkEntityResources(map.value(), {dest.filePath("resources")}, fields, &required, priorReferences,
                                               pendingModelDirectory);
        QSet<QString> archived;
        for (const auto value : *snapshot.resources)
            archived.insert(value.toObject()["game_path"].toString().toCaseFolded());
        for (const auto& resource : required)
            if (!archived.contains(resource.gamePath.toCaseFolded()))
                problems.append({"build.snapshot", "历史资源包缺少 " + resource.gamePath, previousBuild});
    }
    snapshot.id = snapshotId(snapshot);
    return publishSnapshot(snapshot, map.value(), temp, workspace);
}
Result<bool> materializeSnapshot(const BuildSnapshot& expected, const QDir& workspace) {
    auto verified = verifySnapshot(workspace, expected.id);
    if (!verified)
        return verified.error();
    const QDir folder(workspace.filePath("snapshot"));
    for (const auto& value : verified.value().files) {
        const auto e = value.toObject();
        const auto name = e["name"].toString();
        if (!QFile::copy(folder.filePath(name), workspace.filePath(name)))
            return error("Cannot stage frozen input", name);
        auto ok = verifyFile(e, workspace);
        if (!ok)
            return ok.error();
    }
    return true;
}
} // namespace gams
