#include "build.h"
#include "bundled.h"
#include "deferred_mdl.h"
#include "carve_seams.h"
#include "bsp_precision.h"
#include "history.h"
#include "map2curve.h"
#include "map_diagnostics.h"
#include "map_leak.h"
#include "core/assets/index.h"
#include "rad_arguments.h"
#include "core/map_core/source.h"
#include "core/wad_core/archive.h"
#include <QtCore/private/qzipwriter_p.h>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <limits>
namespace gams {
namespace {
struct PreparedPackage {
    std::optional<QTemporaryDir> staging;
    std::optional<QTemporaryFile> archive;
    QJsonObject files;
};
Result<QString> preparePackage(const QDir& dir, const BuildSnapshot& snapshot, const Bsp& bsp,
                               const QList<assets::PackageResource>& resources, bool simulated,
                               const QStringList& mapWads, PreparedPackage& package) {
    if (!simulated && bsp.missingTextureFaces)
        return Error{"build.package", QString("%1 个 BSP 面引用了空纹理槽，请检查 MAP 纹理名和 WAD。").arg(bsp.missingTextureFaces),
                     dir.filePath("level.bsp")};
    QHash<QString, QSize> external;
    for (const auto& texture : bsp.textures)
        if (!texture.embedded)
            external.insert(texture.name.toCaseFolded(), QSize(texture.width, texture.height));
    const bool needsWads = !external.isEmpty();
    const QString textureMode = simulated ? "simulated" : needsWads ? "package" : "embedded";
    QList<assets::PackageResource> files{{dir.filePath("level.bsp"), "maps/level.bsp", bsp.sha256}};
    QHash<QString, QJsonObject> wadFiles;
    for (const auto file : snapshot.files) {
        const auto item = file.toObject();
        if (item["role"] == "wad") wadFiles.insert(item["name"].toString().toCaseFolded(), item);
    }
    QStringList searchOrder;
    if (needsWads) {
        for (const auto& entity : bsp.entityRecords) {
            if (entity.classname != "worldspawn") continue;
            for (const auto& field : entity.fields)
                if (field.key == "wad") searchOrder = field.value.split(';', Qt::SkipEmptyParts);
            break;
        }
        if (searchOrder.isEmpty()) searchOrder = mapWads;
    }
    QSet<QString> included;
    for (const auto& ref : searchOrder) {
        const auto key = ref.trimmed().replace('\\', '/').section('/', -1).toCaseFolded();
        if (included.contains(key)) continue;
        included.insert(key);
        if (!wadFiles.contains(key)) return Error{"build.package", "BSP 引用的 WAD 不在快照中：" + ref, dir.path()};
        const auto item = wadFiles.value(key);
        const auto name = item["name"].toString();
        const auto path = dir.filePath("snapshot/" + name);
        if (!simulated) {
            auto archive = wad::Archive::open(path);
            if (!archive) return archive.error();
            for (const auto& entry : archive.value().entries()) {
                auto found = external.find(entry.name.toCaseFolded());
                if (found == external.end() || !entry.previewable()) continue;
                if (found.value() != QSize(entry.mip.width, entry.mip.height))
                    return Error{"build.package", "WAD 与 BSP 声明的纹理大小不一致：" + entry.name, name};
                external.erase(found);
            }
        }
        files.append({path, name, item["sha256"].toString()});
    }
    if (!simulated && !external.isEmpty())
        return Error{"build.package", "地图缺少外部纹理：" + external.keys().join(", "), dir.path()};
    files.append(resources);
    package.staging.emplace(dir.filePath("package-XXXXXX"));
    if (!package.staging->isValid()) return Error{"build.package", "无法创建地图资源包目录。", dir.path()};
    QDir root(package.staging->path());
    package.archive.emplace(dir.filePath("package-XXXXXX.tmp"));
    auto& archive = *package.archive;
    if (!archive.open()) return Error{"build.package", archive.errorString(), dir.path()};
    // QZipWriter writes classic ZIP headers, without ZIP64 offsets or counts.
    if (files.size() >= std::numeric_limits<quint16>::max())
        return Error{"build.package", "资源数量超过 ZIP 格式上限。", dir.path()};
    QZipWriter zip(&archive);
    zip.setCreationPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    for (const auto& resource : files) {
        for (const auto& part : resource.gamePath.split('/'))
            if (!validBuildFileName(part))
                return Error{"build.package", "无效的游戏资源相对路径：" + resource.gamePath, resource.gamePath};
        const auto target = root.filePath(resource.gamePath);
        if (!root.mkpath(QFileInfo(resource.gamePath).path()) || !QFile::copy(resource.source, target))
            return Error{"build.package", "无法复制游戏资源：" + resource.gamePath, resource.gamePath};
        QFile staged(target);
        if (!staged.open(QIODevice::ReadOnly))
            return Error{"build.package", staged.errorString(), resource.gamePath};
        if (staged.size() >= std::numeric_limits<quint32>::max())
            return Error{"build.package", "文件大小超过 ZIP 格式上限。", resource.gamePath};
        const auto bytes = staged.readAll();
        if (staged.error() != QFile::NoError ||
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != resource.sha256)
            return Error{"build.package", "资源与编译前检查的内容不一致：" + resource.gamePath, resource.gamePath};
        zip.addFile(resource.gamePath, bytes);
        if (zip.status() != QZipWriter::NoError || archive.error() != QFile::NoError)
            return Error{"build.package", "无法写入 ZIP：" + archive.errorString(), resource.gamePath};
        package.files[resource.gamePath] = resource.sha256;
    }
    zip.close();
    if (zip.status() != QZipWriter::NoError || archive.error() != QFile::NoError)
        return Error{"build.package", "无法完成 ZIP：" + archive.errorString(), dir.path()};
    if (archive.size() >= std::numeric_limits<quint32>::max())
        return Error{"build.package", "资源包大小超过 ZIP 格式上限。", dir.path()};
    return textureMode;
}
const StageBackend* overrideFor(const BuildRequest& req, Stage stage) {
    const auto found = req.stageBackends.constFind(stage);
    return found == req.stageBackends.cend() ? nullptr : &found.value();
}
bool artifactName(const QString& n) {
    static const QRegularExpression re(
        R"(^level\.(?:bsp|prt|p[0-3]|b[0-3]|h[0-3]|hsz|pln|wa_|ext|pt[0-3]|lit|inc)$)",
        QRegularExpression::CaseInsensitiveOption);
    return re.match(n).hasMatch();
}
// Only point-entity edits may reuse geometry from a different MAP revision.
bool sameBrushEntities(const QString& before, const QString& after) {
    const auto left = MapDocument::read(before), right = MapDocument::read(after);
    if (!left || !right || left.value().region() != MapRegion::Known || right.value().region() != MapRegion::Known)
        return false;
    auto geometry = [](const MapDocument& doc) {
        QList<QByteArrayView> spans;
        for (const auto& entity : doc.entities()) {
            bool world = false;
            for (const auto& pair : entity.pairs)
                world |= doc.view(pair.key) == "classname" && doc.view(pair.value) == "worldspawn";
            if (world || !entity.brushes.isEmpty())
                spans.append(doc.view(entity.span));
        }
        return spans;
    };
    return geometry(left.value()) == geometry(right.value());
}
struct SeedRecord {
    QJsonObject manifest;
    std::optional<SeedResourceReferences> references;
};
Result<SeedRecord> readSeedRecord(const BuildRequest& req, const CompilerAdapter& adapter) {
    const auto family = familyNames.at(int(adapter.family()));
    const QDir from(req.seedDirectory);
    const QFileInfo info(from.absolutePath());
    const QString parent = QFileInfo(info.canonicalFilePath()).absolutePath();
    const QDir root(QFileInfo(req.project.root).canonicalFilePath());
    const Error bad{"build.seed", "Choose a successful matching build with verified prerequisite artifacts",
                    from.path()};
    if (req.seedDirectory.isEmpty() ||
        (parent != root.filePath("build_qa") && parent != root.filePath("build_release")))
        return bad;
    QFile f(from.filePath("manifest.json"));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024)
        return bad;
    auto obj = QJsonDocument::fromJson(f.readAll()).object();
    if (obj["status"] != "succeeded" ||
        (obj["family"] != family && !(family == "Valve SDK" && obj["family"] == "HLTools")))
        return bad;
    const auto seedSnapshot = obj["snapshot_id"].toString();
    SeedRecord record{obj, std::nullopt};
    if (!seedSnapshot.isEmpty()) {
        const auto previous = verifySnapshot(from, seedSnapshot);
        if (!previous || previous.value().legacyInputs() != obj["inputs"].toArray())
            return bad;
        const auto references = previous.value().seedReferences(from);
        if (!references) return references.error();
        record.references = references.value();
    }
    return record;
}
Result<bool> seed(const BuildRequest& req, const QDir& dest, const BuildSnapshot& snapshot,
                  const CompilerAdapter& adapter, Stage prerequisite, bool relightOnly, bool needsPortals,
                  const SeedRecord& record, QJsonObject& manifest) {
    const auto& obj = record.manifest;
    const QDir from(req.seedDirectory);
    const QFileInfo info(from.absolutePath());
    const Error bad{"build.seed", "Choose a successful matching build with verified prerequisite artifacts",
                    from.path()};
    const bool entityUpdate = req.options.onlyEntities;
    if (entityUpdate && !record.references)
        return bad;
    auto previousInputs = obj["inputs"].toArray(), currentInputs = snapshot.legacyInputs();
    // Verified BSP prerequisites do not depend on RAD's own texture lights.
    if (relightOnly && record.references) {
        for (auto* inputs : {&previousInputs, &currentInputs})
            for (qsizetype i = inputs->size(); i-- > 0;)
                if (inputs->at(i).toObject()["staged"] == "input.rad") inputs->removeAt(i);
    }
    if (!entityUpdate && previousInputs != currentInputs)
        return bad;
    if (record.references) {
        if (entityUpdate) {
            auto oldFiles = previousInputs, newFiles = currentInputs;
            if (oldFiles.isEmpty() || newFiles.isEmpty() ||
                oldFiles.takeAt(0).toObject()["source"] != newFiles.takeAt(0).toObject()["source"] ||
                oldFiles != newFiles || !sameBrushEntities(from.filePath("snapshot/level.map"),
                                                           dest.filePath("snapshot/level.map")))
                return bad;
        }
        QJsonArray chain = obj["prerequisites"].toArray();
        for (auto value : obj["stages"].toArray()) {
            const auto row = value.toObject();
            if (row["completed"] == true && stageNames.indexOf(row["stage"].toString()) <= int(prerequisite))
                chain.append(row);
        }
        QJsonArray needed;
        for (int stage = 0; stage <= int(prerequisite); ++stage) {
            const auto requested = parseStageArguments(req.stageArguments.value(Stage(stage)), Stage(stage));
            if (!requested) return requested.error();
            QJsonObject row;
            for (const auto value : chain)
                if (value.toObject()["stage"] == stageNames[stage])
                    row = value.toObject();
            if (row.isEmpty()) {
                if (requested.value().isEmpty() && obj["legacy_prerequisites"].toBool() &&
                    (snapshot.identity["kind"] == "disk" || relightOnly)) {
                    manifest["legacy_prerequisites"] = true;
                    continue;
                }
                return bad;
            }
            const auto alternate = overrideFor(req, Stage(stage));
            if (row["extra_arguments"].toArray() != QJsonArray::fromStringList(requested.value()))
                return Error{"build.seed", stageNames[stage] + " 附加参数与上次编译不一致，请重新运行该阶段。", from.path()};
            const auto expectedFamily = alternate ? alternate->family : adapter.family();
            const auto recordedFamily = row["family"].toString();
            if (recordedFamily != familyNames[int(expectedFamily)] &&
                !(expectedFamily == Family::ValveSDK && recordedFamily == "HLTools"))
                return bad;
            const auto explicitProgram = req.programs.value(Stage(stage));
            const auto program = alternate
                ? adapterFor(alternate->family)->resolveProgram(Stage(stage), alternate->directory, explicitProgram)
                : adapter.resolveProgram(Stage(stage), req.toolDirectory, explicitProgram);
            const auto hash = hashFile(program);
            if (!hash || row["program_sha256"] != hash.value())
                return bad;
            const auto old = obj["options"].toObject();
            if (!requested.value().contains("-threads") && old["threads"].toInt() != req.options.threads)
                return bad;
            row["verified_program"] = program;
            needed.append(row);
        }
        manifest["prerequisites"] = needed;
    } else if (obj.contains("map_revision") || (!relightOnly && (req.draft || !req.snapshotBuild.isEmpty()))) {
        return bad;
    } else {
        for (int i = 0; i <= int(prerequisite); ++i)
            if (!req.stageArguments.value(Stage(i)).trimmed().isEmpty()) return bad;
        manifest["legacy_prerequisites"] = true;
    }
    manifest["seed_build_id"] = info.fileName();
    const auto previous = stageNames.at(int(prerequisite));
    bool found = false;
    for (auto v : obj["stages"].toArray()) {
        const auto row = v.toObject();
        const auto stage = row["stage"].toString();
        // Old single-stage manifests may only record the postprocessor that consumed the BSP.
        const bool legacyBsp = relightOnly && manifest.value("legacy_prerequisites").toBool() &&
                               (stage == "VIS" || stage == "RAD");
        if (row["completed"] == true && (stage == previous || legacyBsp)) found = true;
    }
    for (const auto& v : obj["prerequisites"].toArray())
        found |= v.toObject()["stage"] == previous && v.toObject()["completed"] == true;
    if (!found)
        return bad;
    const auto artifacts = obj["artifacts"].toObject();
    if (needsPortals && (!artifacts.contains("level.prt") || !QFileInfo(from.filePath("level.prt")).isFile()))
        return Error{"build.seed", "VIS 续编缺少 level.prt，请先运行可生成门户文件的 BSP。", from.path()};
    if (prerequisite == Stage::CSG &&
        (!artifacts.contains("level.p0") || !QFileInfo(from.filePath("level.p0")).isFile()))
        return Error{"build.seed", "BSP 续编缺少 level.p0。请选择保留中间文件的正常 CSG 构建，或重新运行 CSG。", from.path()};
    if (artifacts.isEmpty() || (prerequisite != Stage::CSG && !artifacts.contains("level.bsp")))
        return bad;
    for (auto it = artifacts.begin(); it != artifacts.end(); ++it) {
        if (!artifactName(it.key()))
            return bad;
        // BSP must create its own output even when the seed contains a later BSP.
        if (prerequisite == Stage::CSG && (it.key() == "level.bsp" || it.key() == "level.prt")) {
            // Some CSG tools write a partial BSP which the next BSP stage must read.
            const bool partial = obj["planned_stages"].toArray() == QJsonArray{"CSG"} &&
                                 !obj["options"].toObject()["only_entities"].toBool();
            if (!partial || it.key() == "level.prt") continue;
        }
        if (entityUpdate && it.key() != "level.bsp" && it.key() != "level.prt")
            continue;
        QString src = from.filePath(it.key()), out = dest.filePath(it.key());
        if (relightOnly && it.key() == "level.prt" && !QFileInfo::exists(src)) continue;
        if (QFileInfo(src).canonicalPath() != info.canonicalFilePath() || !QFile::copy(src, out))
            return bad;
        auto hash = hashFile(out);
        if (!hash || hash.value() != it.value().toString())
            return bad;
    }
    return true;
}
Result<bool> stageInputs(const QDir& dir, const BuildSnapshot& snapshot, const MapDocument& source, QJsonObject& manifest,
                         QStringList& rewritten, QList<assets::PackageResource>& resources) {
    auto copy = materializeSnapshot(snapshot, dir);
    if (!copy)
        return copy;
    QSet<QString> names;
    QHash<QString, QString> copied;
    for (const auto value : snapshot.files) {
        const auto entry = value.toObject();
        if (entry["role"] != "wad")
            continue;
        const auto name = entry["name"].toString();
        names.insert(name.toCaseFolded());
        copied.insert(name.toCaseFolded(), name);
    }
    QFile staged(dir.filePath("level.map"));
    // materializeSnapshot verified the copy. Edits detach these bytes from the frozen document.
    auto bytes = source.originalBytes();
    const auto encoding = !bytes.isValidUtf8()               ? "Unknown (non-UTF-8)"
                          : bytes.startsWith("\xef\xbb\xbf") ? "UTF-8 BOM"
                                                             : "UTF-8 compatible";
    QJsonObject mapInfo{{"bytes", bytes.size()}, {"encoding", encoding}};
    if (manifest["input_kind"] == "disk")
        mapInfo["modified_utc"] = QFileInfo(snapshot.files.first().toObject()["source"].toString())
                                      .lastModified()
                                      .toUTC()
                                      .toString(Qt::ISODateWithMs);
    manifest["map_info"] = mapInfo;
    auto field = worldWads(bytes);
    if (!field)
        return field.error();
    if (field.value()) {
        for (const auto& ref : field.value()->refs) {
            QString n = ref.trimmed();
            n.replace('\\', '/');
            n = n.section('/', -1).toCaseFolded();
            if (!copied.contains(n))
                return Error{"build.wad", "Configure this worldspawn WAD before compiling", ref};
            rewritten << copied.value(n);
            names.remove(n);
        }
    }
    const auto automatic = snapshot.identity["automatic_compiler_wad"].toString().toCaseFolded();
    if (!automatic.isEmpty() && names.remove(automatic))
        rewritten << copied.value(automatic);
    if (field.value() || !rewritten.isEmpty()) {
        const auto encoded = rewritten.join(';').toLocal8Bit();
        if (QString::fromLocal8Bit(encoded) != rewritten.join(';'))
            return Error{"build.wad", "WAD names cannot be encoded for the local compiler", "worldspawn.wad"};
        if (field.value()) {
            bytes.replace(field.value()->start, field.value()->length, encoded);
        } else {
            if (source.entities().isEmpty())
                return Error{"map.worldspawn", "Cannot locate worldspawn for compiler WAD", "MAP"};
            bytes.insert(source.entities().first().span.begin + 1, "\n\"wad\" \"" + encoded + "\"\n");
        }
    }
    if (!names.isEmpty())
        return Error{"build.wad", "Configured WAD is absent from worldspawn", *names.begin()};
    const auto models = stageDeferredModels(bytes, dir, rewritten, resources);
    if (!models) return models.error();
    if (models.value()) manifest["deferred_models"] = models.value();
    if (field.value() || !rewritten.isEmpty() || models.value()) {
        // The staged input may have inherited the read-only bit from the original.
        QFile::setPermissions(staged.fileName(),
                              QFile::permissions(staged.fileName()) | QFileDevice::WriteOwner);
        auto write = writeFile(staged.fileName(), bytes);
        if (!write)
            return write.error();
    }
    auto h = hashFile(staged.fileName());
    if (!h)
        return h.error();
    manifest["staged_map_sha256"] = h.value();
    return true;
}
QString stageOutputPath(const QString& pattern) {
    QString name = QDir::fromNativeSeparators(pattern.trimmed());
    // J.A.C.K. variables refer to the staged MAP inside this build's working directory.
    static const QRegularExpression filename(R"(\$file\b)"), extension(R"(\$ext\b)");
    if (name.startsWith("$bspdir/")) name.remove(0, 8);
    return name.replace(filename, "level").replace(extension, "map");
}
QString checkedOutputFile(const QDir& dir, const QString& name) {
    const QFileInfo file(dir.filePath(name));
    const auto path = file.canonicalFilePath();
    const auto relative = QDir(dir.canonicalPath()).relativeFilePath(path);
    if (path.isEmpty() || !file.isFile() || !QDir::isRelativePath(relative) ||
        relative == ".." || relative.startsWith("../")) return {};
    return path;
}
Result<bool> verifyStageOutput(const QDir& dir, const QString& name, const std::optional<QString>& before,
                               QJsonObject& row) {
    const auto stage = row.value("stage").toString();
    const auto path = checkedOutputFile(dir, name);
    row["output_found"] = !path.isEmpty();
    if (path.isEmpty()) {
        row["output_check_result"] = "missing";
        return Error{"build.expected_output", stage + " 完成后未找到指定文件：" + name, name};
    }
    if (!before) {
        row["output_check_result"] = "exists";
        return true;
    }
    const auto after = hashFile(path);
    if (!after) {
        row["output_check_result"] = "unreadable";
        return after.error();
    }
    row["output_after_sha256"] = after.value();
    if (*before == after.value()) {
        row["output_check_result"] = "unchanged";
        return Error{"build.output_unchanged", stage + " 完成后文件内容仍与阶段开始前相同：" + name, name};
    }
    row["output_check_result"] = before->isEmpty() ? "created" : "updated";
    return true;
}
Result<bool> copyStageFile(const QDir& dir, const QString& stage, const QString& source, const QString& name) {
    const QFileInfo input(dir.filePath(source));
    const auto resolved = input.canonicalFilePath();
    const QDir root(dir.canonicalPath());
    const auto relative = root.relativeFilePath(resolved);
    if (resolved.isEmpty() || !input.isFile() || !QDir::isRelativePath(relative) || relative.startsWith("../"))
        return Error{"build.copy_file", "未找到构建目录内的源文件：" + source, source};
    QDir output(root);
    for (const QString& part : QStringList{"exports", stage}) {
        if (!output.exists(part) && !output.mkdir(part))
            return Error{"build.copy_file", "无法创建副本目录", output.filePath(part)};
        const QFileInfo folder(output.filePath(part));
        if (!folder.isDir() ||
            folder.isSymLink() || folder.isJunction() || !output.cd(part))
            return Error{"build.copy_file", "无法创建副本目录", folder.filePath()};
    }
    const QString destination = output.filePath(name);
    if (!QFile::copy(resolved, destination))
        return Error{"build.copy_file", "无法写入副本，请检查目标是否已经存在。", destination};
    return true;
}
} // namespace
QString fileCopyError(const QList<StageFileCopy>& commands) {
    QSet<QString> names;
    for (const auto& command : commands) {
        if (!command.enabled) continue;
        const auto source = stageOutputPath(command.source);
        for (const auto& part : source.split('/'))
            if (!validBuildFileName(part)) return "源文件须填写构建目录内的相对文件名。";
        const auto name = stageOutputPath(command.destination);
        if (QDir::fromNativeSeparators(command.destination).contains('/') || !validBuildFileName(name))
            return "副本名称须填写单个有效文件名。";
        if (names.contains(name.toCaseFolded())) return "同一阶段的副本名称重复：" + name;
        names.insert(name.toCaseFolded());
    }
    return {};
}
bool validStageOutputPath(const QString& path) {
    const auto name = stageOutputPath(path);
    if (!path.trimmed().isEmpty() && name.isEmpty()) return false;
    return name.isEmpty() || (QDir::isRelativePath(name) && !name.contains(':') && !name.endsWith('/') &&
                              QDir::cleanPath(name) != "." && !name.split('/').contains(".."));
}

BuildResult build(const BuildRequest& req, CompilerAdapter& adapter, const LogSink& sink, const LogSink& logOpened) {
    QElapsedTimer buildTimer;
    buildTimer.start();
    BuildResult result;
    result.status = "failed";
    auto fail = [&](const Error& e) {
        result.report.items.append(
            {e.code, "ERROR", e.message, e.location, "Review the build log and configuration."});
    };
    auto workspace = newWorkspace(req.project, req.release);
    if (!workspace) {
        fail(workspace.error());
        return result;
    }
    result.directory = workspace.value();
    QDir dir(result.directory);
    QFile log(dir.filePath("build.log"));
    if (!log.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        fail({"build.log", log.errorString(), log.fileName()});
        return result;
    }
    if (logOpened) logOpened(log.fileName());
    qint64 lines = 0;
    bool logError = false;
    auto line = [&](QString text, bool flush = true) {
        const auto bytes = text.toUtf8() + '\n';
        if (log.write(bytes) != bytes.size() || (flush && !log.flush()))
            logError = true;
        ++lines;
        if (sink)
            sink(text);
    };
    const QString family = familyNames.at(int(adapter.family()));
    QJsonObject manifest{{"schema_version", 1},
                         {"build_id", dir.dirName()},
                         {"working_directory", dir.path()},
                         {"family", family},
                         {"status", "preparing"},
                         {"started_utc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                         {"timeout_ms", req.timeoutMs},
                         {"seed", req.seedDirectory},
                         {"release", req.release}};
    auto persist = [&] { return writeFile(dir.filePath("manifest.json"), QJsonDocument(manifest).toJson()); };
    QList<Stage> plan;
    QStringList plannedNames;
    QJsonObject expectedOutputs, outputCheckModes;
    QList<Stage> order{Stage::CSG, Stage::BSP, Stage::VIS, Stage::RAD};
    if (req.lightFirst) order.swapItemsAt(2, 3);
    for (const Stage s : order) {
        if (req.single && *req.single != s)
            continue;
        if (!req.single && ((s == Stage::CSG && !req.includeCsg) || (s == Stage::BSP && !req.includeBsp)))
            continue;
        if (!req.single && ((s == Stage::VIS && !req.includeVis) || (s == Stage::RAD && !req.includeRad)))
            continue;
        plan << s;
        const auto name = stageNames.at(int(s));
        plannedNames << name;
        const auto output = stageOutputPath(req.expectedOutputs.value(s));
        if (!output.isEmpty()) {
            expectedOutputs[name] = output;
            outputCheckModes[name] = req.requireUpdatedOutputs.contains(s) ? "created_or_updated" : "exists";
        }
    }
    manifest["planned_stages"] = QJsonArray::fromStringList(plannedNames);
    manifest["restore_settings"] = recordStageSettings(req);
    if (!expectedOutputs.isEmpty()) {
        manifest["expected_outputs"] = expectedOutputs;
        manifest["output_check_modes"] = outputCheckModes;
    }
    if (!req.editorProfile.isEmpty())
        manifest["editor_profile"] = req.editorProfile;
    manifest["options"] = QJsonObject{{"threads", req.options.threads},
                                      {"small_brush_volume", req.smallBrushVolume},
                                      {"embed_textures", req.embedTextures},
                                      {"repair_carved_surfaces", req.repairCarvedSurfaces},
                                      {"package_for_playtest", req.packageForPlaytest},
                                      {"full_vis", req.options.fullVis},
                                      {"fast_vis", req.options.fastVis},
                                      {"extra_rad", req.options.extraRad},
                                      {"only_entities", req.options.onlyEntities}};
    if (req.map2Curve) {
        auto options = manifest["options"].toObject();
        options["map2curve"] = req.map2Curve->json();
        manifest["options"] = options;
    }
    manifest["input_kind"] = !req.snapshotBuild.isEmpty() ? "archived snapshot" : req.draft ? "draft" : "disk";
    if (!req.snapshotBuild.isEmpty())
        manifest["replayed_build_id"] = QFileInfo(req.snapshotBuild).fileName();
    if (req.draft)
        manifest["map_revision"] = req.draft->identity();
    std::optional<BuildSnapshot> snapshot;
    QJsonArray stages;
    PreparedPackage package;
    auto run = [&]() -> Result<bool> {
        auto init = persist();
        if (!init)
            return init;
        if (plan.isEmpty() || (req.options.onlyEntities && (!plan.contains(Stage::CSG) || plan.contains(Stage::BSP))))
            return Error{"build.plan", "Choose a stage. Entities-only CSG uses an existing BSP.", "stages"};
        for (const Stage s : plan) {
            const auto error = fileCopyError(req.fileCopies.value(s));
            if (!error.isEmpty()) return Error{"build.copy_file", error, stageNames[int(s)]};
            if (!validStageOutputPath(req.expectedOutputs.value(s)))
                return Error{"build.output_path", "检查文件须位于本次构建目录内。", req.expectedOutputs.value(s)};
        }
        if (req.timeoutMs < 1)
            return Error{"build.timeout", "Timeout must be positive", "settings"};
        if (adapter.isCancelled())
            return Error{"process.cancel", "Cancelled before input capture", dir.path()};
        if (req.draft && !req.snapshotBuild.isEmpty())
            return Error{"build.snapshot", "Choose one MAP input for this build", dir.path()};
        QList<Error> problems;
        const auto csgArgs = parseStageArguments(req.stageArguments.value(Stage::CSG), Stage::CSG);
        if (!csgArgs) return csgArgs.error();
        const auto hullIndex = csgArgs.value().indexOf("-hullfile");
        const QString hullFile = hullIndex < 0 ? QString{} : csgArgs.value().at(hullIndex + 1);
        std::optional<Stage> prerequisite;
        if (req.options.onlyEntities || (!plan.contains(Stage::BSP) &&
                 (plan.contains(Stage::VIS) || plan.contains(Stage::RAD))))
            prerequisite = Stage::BSP;
        else if (!plan.contains(Stage::CSG))
            prerequisite = Stage::CSG;
        const auto seedRecord = prerequisite ? readSeedRecord(req, adapter) : Result<SeedRecord>{SeedRecord{}};
        const auto* previousInputs = seedRecord && seedRecord.value().references ? &*seedRecord.value().references : nullptr;
        QString compilerWad;
        if (req.snapshotBuild.isEmpty()) {
            const auto alternate = overrideFor(req, Stage::CSG);
            const auto selected = alternate ? adapterFor(alternate->family) : nullptr;
            const auto& csg = selected ? *selected : adapter;
            if (usesSdhltToolWad(csg.family())) {
                const auto directory = alternate ? alternate->directory : req.toolDirectory;
                const auto program = csg.resolveProgram(Stage::CSG, directory, req.programs.value(Stage::CSG));
                compilerWad = findSdhltToolWad(directory, program);
            }
        }
        std::optional<MapDocument> inputMap;
        {
            const auto captured = req.snapshotBuild.isEmpty()
                ? freezeInputs(req.project, req.draft, dir, req.fgd, problems, hullFile, previousInputs, {}, compilerWad,
                               req.diskWadCandidates)
                : reuseSnapshot(req.project, req.snapshotBuild, dir, req.expectedSnapshotId, req.fgd, problems, previousInputs);
            if (!captured)
                return captured.error();
            snapshot = captured.value().snapshot;
            inputMap = captured.value().map;
        }
        if (!hullFile.isEmpty()) {
            const auto sourceMap = snapshot->files.first().toObject()["source"].toString();
            const QFileInfo requested(QFileInfo(sourceMap).dir(), hullFile);
            bool matchesHull = false;
            for (const auto file : snapshot->files) {
                const auto entry = file.toObject();
                if (entry["role"] == "hull")
                    matchesHull = QDir::cleanPath(requested.absoluteFilePath()) ==
                                  QDir::cleanPath(entry["source"].toString());
            }
            if (!matchesHull)
                return Error{"build.snapshot", "快照缺少匹配的碰撞配置，请从工程输入重新执行 CSG。", hullFile};
        }
        manifest["map_revision"] = snapshot->identity;
        manifest["snapshot_id"] = snapshot->id;
        manifest["inputs"] = snapshot->legacyInputs();
        auto recorded = persist();
        if (!recorded)
            return recorded;
        if (adapter.isCancelled())
            return Error{"process.cancel", "Cancelled after input capture", dir.path()};
        QStringList mapWads;
        auto resources = snapshot->archivedResources(dir);
        auto copied = stageInputs(dir, *snapshot, *inputMap, manifest, mapWads, resources);
        if (!copied && copied.error().code == "build.mdl") return copied;
        const int converted = manifest.value("deferred_models").toInt();
        if (converted) line(QStringLiteral("已从固体生成 %1 个 MDL。").arg(converted));
        if (copied && snapshot->identity.contains("automatic_compiler_wad"))
            line(QStringLiteral("自动载入工具 WAD：") + snapshot->identity["automatic_compiler_wad"].toString());
        const bool generatedModels = std::any_of(resources.cbegin(), resources.cend(), [](const auto& file) {
            return file.gamePath.startsWith("models/gams/", Qt::CaseInsensitive) &&
                   file.gamePath.endsWith(".mdl", Qt::CaseInsensitive);
        });
        const bool packageOutput = (req.embedTextures || req.packageForPlaytest || generatedModels) &&
                                   (plan != QList<Stage>{Stage::CSG} || req.options.onlyEntities);
        for (const auto value : snapshot->files) {
            const auto file = value.toObject();
            if (file["role"] != "wad") continue;
            const auto name = file["name"].toString();
            const auto valid = assets::validatePlacement(dir.filePath("snapshot/" + name));
            if (!valid) problems.append(Error{"asset.wad", name + " · " + valid.error().message, "worldspawn.wad"});
        }
        // When resource errors prevent BSP from running, trace the air around the MAP brushes.
        const bool checkOpening = !problems.isEmpty() && plan.contains(Stage::BSP) &&
                                  !req.map2Curve && !prerequisite;
        QList<Finding> sourceFindings;
        QHash<QString, QByteArray> smallCarves;
        QHash<int, QByteArray> smallRows;
        auto* trackCarves = req.repairCarvedSurfaces && !req.map2Curve &&
                            req.smallBrushVolume == defaultSmallBrushVolume ? &smallCarves : nullptr;
        if (converted) {
            // Converted brushes were replaced by model entities in the working copy.
            inputMap.reset();
            const auto staged = MapDocument::read(dir.filePath("level.map"));
            if (!staged) return staged.error();
            inputMap = staged.value();
        }
        sourceFindings = checkMapInput(*inputMap, checkOpening, req.fgd, req.smallBrushVolume, trackCarves);
        inputMap.reset();
        bool warnedAboutSpawn = false;
        int invalidMapItems = 0;
        for (auto& finding : sourceFindings) {
            if (finding.severity == "ERROR") ++invalidMapItems;
            if (finding.rule_id == "map.player_spawn") warnedAboutSpawn = true;
            if (finding.rule_id == "map.small_brush" && smallCarves.contains(finding.location))
                smallRows.insert(result.report.items.size(), smallCarves.value(finding.location));
            line(finding.location + " · " + finding.description);
            if (!finding.description.contains(finding.location))
                finding.description += " [" + finding.location + "]";
            finding.location = QString("build.log:%1").arg(lines);
            result.report.items.append(finding);
        }
        for (const auto& problem : problems) {
            line(problem.location + " · " + problem.message);
            fail(problem);
        }
        if (!copied) return copied;
        if (invalidMapItems)
            return Error{"build.preflight", QString("编译前发现 %1 个地图错误、%2 个资源问题。")
                        .arg(invalidMapItems).arg(problems.size()), "MAP"};
        if (!problems.isEmpty())
            return Error{"build.resources", QString("编译前发现 %1 个资源问题，请修正后重新编译。").arg(problems.size()), "MAP"};
        // A normal CSG can overwrite the BSP. Keep the verified BSP and portal file
        // aside when the following post-process stages explicitly reuse the old BSP.
        std::optional<QTemporaryDir> retained;
        if (prerequisite == Stage::BSP && plan.contains(Stage::CSG) && !req.options.onlyEntities) {
            retained.emplace(dir.filePath("reuse-XXXXXX"));
            if (!retained->isValid()) return Error{"build.seed", "Cannot retain previous BSP", dir.path()};
        }
        if (prerequisite) {
            if (!seedRecord) return seedRecord.error();
            if (seedRecord.value().manifest["options"].toObject()["use_map2prop"].toBool())
                return Error{"build.seed", "旧构建使用了已移除的模型转换工具，请重新运行正常 CSG。", req.seedDirectory};
            auto seeded = seed(req, retained ? QDir(retained->path()) : dir, *snapshot, adapter, *prerequisite,
                               plan == QList<Stage>{Stage::RAD}, *prerequisite == Stage::BSP && plan.contains(Stage::VIS),
                               seedRecord.value(), manifest);
            if (!seeded)
                return seeded;
        }
        const bool replay = !req.expectedSnapshotId.isEmpty();
        QJsonObject replayManifest;
        if (replay) {
            QFile file(QDir(req.snapshotBuild).filePath("manifest.json"));
            if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
                return Error{"build.snapshot", "无法读取历史构建清单。", req.snapshotBuild};
            replayManifest = QJsonDocument::fromJson(file.readAll()).object();
            if (replayManifest["options"].toObject()["use_map2prop"].toBool())
                return Error{"build.snapshot", "旧构建使用了已移除的模型转换工具，请重新运行 CSG。", req.snapshotBuild};
            if (replayManifest.isEmpty()) return Error{"build.snapshot", "历史构建清单无效。", req.snapshotBuild};
        }
        const auto curveSettings = manifest["options"].toObject().value("map2curve");
        const auto matchesCurve = [&](const QJsonObject& record) {
            auto saved = record["options"].toObject().value("map2curve");
            if (saved.isObject()) {
                auto legacy = saved.toObject();
                if (!legacy.contains("angle")) legacy["angle"] = 90.;
                if (!legacy.contains("turn_right")) legacy["turn_right"] = false;
                saved = legacy;
            }
            return saved == curveSettings &&
                   (!req.map2Curve || !record["map2curve"].toObject().isEmpty());
        };
        if ((prerequisite && !matchesCurve(seedRecord.value().manifest)) || (replay && !matchesCurve(replayManifest)))
            return Error{"build.map2curve", "弯道设置与历史构建不符，请重新运行正常 CSG。", "Map2Curve"};
        if (req.map2Curve) {
            const auto prior = replay ? replayManifest : prerequisite ? seedRecord.value().manifest : QJsonObject{};
            const bool useArchive = replay || (prerequisite && !QFileInfo::exists(req.map2Curve->templateFile));
            const QDir archive(replay ? req.snapshotBuild : req.seedDirectory);
            const auto generated = prepareMap2Curve(*req.map2Curve, dir, archive, prior["map2curve"].toObject(),
                                                    useArchive, adapter);
            if (!generated) return generated.error();
            if (prerequisite && seedRecord.value().manifest["map2curve"].toObject()["brushes_sha256"] !=
                                generated.value()["brushes_sha256"])
                return Error{"build.map2curve", "续编所用的弯道与前次 CSG 不符。", req.seedDirectory};
            manifest["map2curve"] = generated.value();
            manifest["staged_map_sha256"] = generated.value()["map_sha256"];
            line(QString("Map2Curve · 已在编译副本中生成 %1 个弯道笔刷。").arg(generated.value()["brush_count"].toInt()));
        }
        QList<Command> commands;
        for (const Stage s : plan) {
            const auto alternate = overrideFor(req, s);
            auto selected = alternate ? adapterFor(alternate->family) : nullptr;
            if (selected) selected->shareCancellation(adapter);
            auto& backend = selected ? *selected : adapter;
            auto probe = backend.detect(s, alternate ? alternate->directory : req.toolDirectory, result.directory,
                                        req.programs.value(s));
            if (!probe)
                return probe.error();
            const bool hasRad = snapshot->files.last().toObject()["role"] == "rad";
            const auto arguments = parseStageArguments(req.stageArguments.value(s), s);
            if (!arguments) return arguments.error();
            auto effective = arguments.value();
            if (s == Stage::RAD && hasRad) {
                const auto saved = readRadBounces(dir.filePath("snapshot/input.rad"));
                if (!saved) return Error{"build.snapshot", saved.error().message, saved.error().location};
                if (saved.value()) effective = withSavedRadBounces(effective, *saved.value());
            }
            if (s == Stage::CSG && hullIndex >= 0) effective[hullIndex + 1] = "input.hull";
            const auto family = backend.family();
            const bool nativeEmbed = req.embedTextures && s == Stage::CSG && !req.options.onlyEntities &&
                (family == Family::ZHLT || family == Family::VHLT || family == Family::SDHLT) &&
                !effective.contains("-nowadtextures", Qt::CaseInsensitive);
            if (nativeEmbed) effective << "-nowadtextures";
            auto cmd = backend.buildCommand(probe.value(), req.options, hasRad, effective);
            if (!cmd)
                return cmd.error();
            // A pinned rerun may predate the automatic switch. Keep the old argv only
            // when dropping this one implicit default reproduces it exactly.
            if (!req.snapshotBuild.isEmpty() && commands.size() < req.expectedStages.size() &&
                family == Family::UnifiedHLTools && s == Stage::CSG &&
                !effective.contains("-nullifytrigger", Qt::CaseInsensitive)) {
                auto legacy = cmd.value().args;
                legacy.removeOne("-nullifytrigger");
                if (req.expectedStages.at(commands.size()).toObject()["argv"].toArray() == QJsonArray::fromStringList(legacy))
                    cmd = Command{cmd.value().program, std::move(legacy)};
            }
            // Reuse only this stage's exact argument vector. A different value or
            // combination of supported switches still needs its own sentinel run.
            auto verify = [&](const Command& command) -> Result<bool> {
                if (!backend.isCancelled() && command.program == probe.value().program &&
                    probe.value().verifiedInvocations.contains(command.args))
                    return true;
                return backend.verifyInvocation(s, command, result.directory);
            };
            auto verified = verify(cmd.value());
            if (!verified && nativeEmbed && verified.error().code == "compiler.option") {
                effective.removeLast(); // retry without the automatically added texture switch
                cmd = backend.buildCommand(probe.value(), req.options, hasRad, effective);
                if (!cmd) return cmd.error();
                verified = verify(cmd.value());
            }
            if (!verified && verified.error().code == "compiler.option" && !arguments.value().isEmpty())
                return Error{"compiler.option", stageNames[int(s)] + " 未通过参数检查：" + req.stageArguments.value(s), cmd.value().program};
            if (!verified)
                return verified.error();
            auto programHash = hashFile(cmd.value().program);
            if (!programHash)
                return programHash.error();
            if (programHash.value() != probe.value().programSha256)
                return Error{"build.tool", "Compiler changed during detection.", cmd.value().program};
            if (commands.size() < req.expectedStages.size()) {
                const auto expected = req.expectedStages.at(commands.size()).toObject();
                if (expected["stage"] != stageNames[int(s)] || expected["program"] != cmd.value().program ||
                    expected["program_sha256"] != programHash.value() ||
                    expected["argv"] != QJsonArray::fromStringList(cmd.value().args))
                    return Error{"build.replay_command", stageNames[int(s)] + " 的工具或命令与历史记录不符。",
                                 cmd.value().program};
            }
            commands << cmd.value();
            QJsonArray plannedCopies;
            for (const auto& copy : req.fileCopies.value(s)) {
                if (!copy.enabled) continue;
                const auto path = "exports/" + stageNames[int(s)] + "/" + stageOutputPath(copy.destination);
                plannedCopies.append(QJsonObject{{"source", stageOutputPath(copy.source)}, {"destination", path}});
            }
            stages.append(QJsonObject{{"stage", stageNames.at(int(s))},
                                      {"family", familyNames.at(int(backend.family()))},
                                      {"program", cmd.value().program},
                                      {"program_sha256", programHash.value()},
                                      {"version", probe.value().version},
                                      {"capabilities", QJsonArray::fromStringList(probe.value().flags)},
                                      {"rejected_options", QJsonArray::fromStringList(probe.value().rejected)},
                                      {"argv", QJsonArray::fromStringList(cmd.value().args)},
                                      {"extra_arguments", QJsonArray::fromStringList(arguments.value())},
                                      {"file_copies", plannedCopies},
                                      {"completed", false}});
        }
        manifest["status"] = "running";
        manifest["stages"] = stages;
        auto saved = persist();
        if (!saved)
            return saved;
        for (qsizetype i = 0; i < commands.size(); ++i) {
            auto row = stages.at(i).toObject();
            const QString stage = row["stage"].toString();
            if (retained && i == 1) {
                for (const auto* name : {"level.bsp", "level.prt"}) {
                    const auto input = retained->filePath(name), output = dir.filePath(name);
                    if (!QFileInfo::exists(input)) continue;
                    if ((QFileInfo::exists(output) && !QFile::remove(output)) || !QFile::rename(input, output))
                        return Error{"build.seed", "Cannot restore verified BSP inputs", output};
                }
            }
            if (plan[i] == Stage::VIS && !QFileInfo(dir.filePath("level.prt")).isFile())
                return Error{"build.output", "VIS 缺少 BSP 生成的门户文件 level.prt。", dir.path()};
            const auto currentTool = hashFile(commands[i].program);
            if (!currentTool || currentTool.value() != row["program_sha256"].toString())
                return Error{"build.tool", "Compiler changed since detection.", commands[i].program};
            line(stage + " " + commands[i].program + " " +
                 QString::fromUtf8(QJsonDocument(row["argv"].toArray()).toJson(QJsonDocument::Compact)));
            QFile rawOut(dir.filePath(stage + ".stdout.log")), rawErr(dir.filePath(stage + ".stderr.log"));
            if (!rawOut.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
                !rawErr.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                return Error{"build.log", "Cannot open stage channel logs", stage};
            std::array<QByteArray, 2> pending;
            std::array<bool, 2> endedWithCR{};
            std::array<qsizetype, 2> leakFinding{-1, -1};
            QList<QPair<qsizetype, QString>> markedLeaks;
            const bool freshPointfile = plan[i] == Stage::BSP && !dir.exists("level.lin");
            bool leafConflict = false;
            const auto stageFindings = result.report.items.size();
            auto emitLine = [&](int stream, QByteArray bytes) {
                const QString msg = QString::fromLocal8Bit(bytes);
                if (plan[i] == Stage::BSP && isLeafConflict(msg)) leafConflict = true;
                line(stage + (stream ? " stderr | " : " stdout | ") + msg, false);
                const auto at = QString("build.log:%1").arg(lines);
                auto& leak = leakFinding[stream];
                if (leak >= 0) {
                    static const QRegularExpression hole(
                        R"rx(^\s*hole\s+(\(\s*[+-]?[\d.]+\s*,\s*[+-]?[\d.]+\s*,\s*[+-]?[\d.]+\s*\))\s+marked in the pointfile\s*$)rx",
                        QRegularExpression::CaseInsensitiveOption);
                    const auto match = hole.match(msg);
                    if (match.hasMatch()) {
                        result.report.items[leak].description += "，洞口坐标 " + match.captured(1);
                        result.report.items[leak].location = at;
                        markedLeaks.append({leak, match.captured(1)});
                    }
                    if (!msg.trimmed().startsWith("entity ", Qt::CaseInsensitive)) leak = -1;
                }
                auto f = adapter.parseOutput(msg, at, plan[i]);
                if (f) {
                    if (plan[i] == Stage::BSP && f->rule_id == "compiler.leak") leak = result.report.items.size();
                    result.report.items.append(*f);
                }
            };
            const auto output = expectedOutputs.value(stage).toString();
            std::optional<QString> before;
            if (!output.isEmpty() && req.requireUpdatedOutputs.contains(plan[i])) {
                // Capture after seed restoration, immediately before the compiler runs.
                before.emplace();
                const auto path = checkedOutputFile(dir, output);
                if (!path.isEmpty()) {
                    const auto hash = hashFile(path);
                    if (!hash) {
                        row["output_check_result"] = "unreadable";
                        stages[i] = row;
                        return hash.error();
                    }
                    *before = hash.value();
                    row["output_before_sha256"] = *before;
                }
            }
            QElapsedTimer stageTimer;
            stageTimer.start();
            auto exit = adapter.execute(commands[i], result.directory, req.timeoutMs,
                                        [&](bool err, const QByteArray& chunk) {
                                            QFile& raw = err ? rawErr : rawOut;
                                            if (raw.write(chunk) != chunk.size())
                                                logError = true;
                                            // Keep the channel logs byte-exact. CR progress updates delimit
                                            // diagnostic lines, and CRLF may span two reads on either channel.
                                            QByteArray normalized = chunk;
                                            if (endedWithCR[err] && normalized.startsWith('\n'))
                                                normalized.remove(0, 1);
                                            endedWithCR[err] = chunk.endsWith('\r');
                                            normalized.replace("\r\n", "\n").replace('\r', '\n');
                                            auto& buf = pending[err];
                                            buf += normalized;
                                            qsizetype cut;
                                            while ((cut = buf.indexOf('\n')) >= 0) {
                                                emitLine(err, buf.left(cut));
                                                buf.remove(0, cut + 1);
                                            }
                                            while (buf.size() > 65536) {
                                                emitLine(err, buf.left(65536));
                                                buf.remove(0, 65536);
                                            }
                                            // Publish a whole process read at once. The stage summary
                                            // also flushes any unterminated final line.
                                            if (!log.flush()) logError = true;
                                        });
            const auto elapsed = stageTimer.elapsed();
            row["elapsed_ms"] = elapsed;
            stages[i] = row;
            for (int ch = 0; ch < 2; ++ch)
                if (!pending[ch].isEmpty())
                    emitLine(ch, pending[ch]);
            if (!rawOut.flush() || !rawErr.flush())
                logError = true;
            if (freshPointfile && markedLeaks.size() == 1) {
                const auto& [index, marker] = markedLeaks.first();
                const auto crossing = tracedMapOpening(dir, marker);
                if (!crossing.isEmpty()) {
                    auto& finding = result.report.items[index];
                    const auto evidence = "点文件穿过外墙的洞口坐标 " + crossing + "，BSP 原始标记 " + marker;
                    line(stage + " · " + evidence);
                    finding.description = "地图泄漏，" + evidence;
                    finding.location = QString("build.log:%1").arg(lines);
                }
            }
            line(QString("%1 用时 %2 ms").arg(stage).arg(elapsed));
            if (!exit)
                return exit.error();
            row["exit_code"] = exit.value().code;
            row["crashed"] = exit.value().crashed;
            stages[i] = row;
            if (exit.value().crashed || exit.value().code || result.report.failed())
                return Error{exit.value().crashed ? "process.crash" : "process.failed",
                             exit.value().code || exit.value().crashed ? QString("Stage failed, exit code %1").arg(exit.value().code)
                                 : QString("编译器返回 0，但 %1 的输出包含错误。").arg(stage), stage};
            if (logError)
                return Error{"build.log", "Failed to persist log", log.fileName()};
            if (!output.isEmpty()) {
                const auto checked = verifyStageOutput(dir, output, before, row);
                stages[i] = row;
                if (!checked) return checked.error();
                line(stage + (before ? " 已确认本阶段新建或更新文件：" : " 已确认文件：") + output);
            }
            if (plan[i] == Stage::BSP && req.repairCarvedSurfaces) {
                const auto alternate = overrideFor(req, Stage::BSP);
                const auto kind = alternate ? alternate->family : adapter.family();
                const auto path = checkedOutputFile(dir, "level.bsp");
                QString status = "跳过，仅支持 SDHLT 和 HLTools 新生成的标准 BSP";
                if ((kind == Family::SDHLT || kind == Family::UnifiedHLTools) &&
                    !path.isEmpty() && !QFileInfo(dir.filePath("level.bsp")).isSymLink() &&
                    (output.isEmpty() || output == "level.bsp")) {
                    const auto source = MapDocument::read(dir.filePath("level.map"));
                    const auto raw = readBspBytes(path);
                    if (!source || !raw) {
                        status = "未能读取本次 MAP 或 BSP，保留编译器输出";
                    } else {
                        PrecisionBsp retry;
                        CarveSeamResult ordinary;
                        const bool needsPrecision = leafConflict || !smallRows.isEmpty();
                        if (!needsPrecision)
                            ordinary = repairCarveSeams(source.value(), raw.value());
                        if ((needsPrecision || ordinary.offPlane) && i > 0 && plan[i-1] == Stage::CSG &&
                            stages.at(i-1).toObject()["family"] == row["family"] &&
                            !checkedOutputFile(dir, "level.prt").isEmpty()) {
                            line(leafConflict ? "检测到 BSP 空间冲突，正在独立副本中尝试提高编译精度。"
                                              : "检测到雕刻小笔刷或面偏差，正在独立副本中尝试提高编译精度。");
                            retry = retryPrecisionBuild(source.value(), raw.value(), dir, adapter, commands[i-1],
                                commands[i], stages.at(i-1).toObject()["program_sha256"].toString(),
                                row["program_sha256"].toString(), req.timeoutMs,
                                QSet<QByteArray>(smallRows.cbegin(), smallRows.cend()), req.smallBrushVolume, leafConflict);
                            if (adapter.isCancelled()) return Error{"process.cancel", "已取消 BSP 精度复编", stage};
                            row["precision_attempts"] = retry.attempts;
                            if (!retry.scale) line("未采用高精度复编，保留原诊断。");
                        }
                        if (!retry.scale && needsPrecision)
                            ordinary = repairCarveSeams(source.value(), raw.value());
                        const auto& fixed = retry.scale ? retry.surfaces : ordinary;
                        row["carve_aligned_vertices"] = fixed.alignedVertices;
                        status = fixed.message;
                        row["carve_open_edges"] = fixed.openEdges;
                        if (!fixed.bytes.isEmpty()) {
                            const QString original = "level.before-seams.bsp";
                            auto savedOriginal = writeFile(dir.filePath(original), raw.value());
                            if (!savedOriginal) return savedOriginal.error();
                            if (retry.scale) {
                                const auto prt = dir.filePath("level.prt");
                                if (!QFile::copy(prt, dir.filePath("level.before-seams.prt")))
                                    return Error{"build.copy", "无法备份原始门户文件", prt};
                                for (const auto& [name, data] : QList<QPair<QString, QByteArray>>{
                                         {"CSG.precision.log", retry.csgLog}, {"BSP.precision.log", retry.bspLog},
                                         {"level.prt", retry.portals}}) {
                                    if (data.isEmpty()) continue;
                                    auto savedFile = writeFile(dir.filePath(name), data);
                                    if (!savedFile) return savedFile.error();
                                }
                                row["precision_scale"] = retry.scale;
                                row["precision_preserved_collision"] = !leafConflict;
                                if (!leafConflict) line("精度复编保留了首轮编译的站立、大型和蹲伏碰撞外壳。");
                                row["precision_prt_sha256"] = QString::fromLatin1(
                                    QCryptographicHash::hash(retry.portals, QCryptographicHash::Sha256).toHex());
                            }
                            if (dir.exists("level.ext")) {
                                const auto ext = surfaceExtents(fixed.bytes);
                                if (ext.isEmpty()) return Error{"build.extents", "无法重建光照范围", path};
                                const auto updated = writeFile(dir.filePath("level.ext"), ext);
                                if (!updated) return updated.error();
                            }
                            const auto written = writeFile(path, fixed.bytes);
                            if (!written) return written.error();
                            if (retry.scale) {
                                for (auto j = stageFindings; j < result.report.items.size(); ++j) {
                                    auto& item = result.report.items[j];
                                    if (item.rule_id != "compiler.output" || item.severity != "WARNING" ||
                                        !isLeafConflict(item.description)) continue;
                                    item.severity = "INFO";
                                    item.description.prepend("复编已消除原 BSP 空间冲突 · ");
                                    item.suggestion = "查看 BSP.precision.log 核对复编结果。";
                                }
                                int checked = 0;
                                double minimum = std::numeric_limits<double>::max();
                                for (auto it = smallRows.cbegin(); it != smallRows.cend(); ++it) {
                                    if (!retry.scaledVolumes.contains(it.value())) continue;
                                    auto& item = result.report.items[it.key()];
                                    const double volume = retry.scaledVolumes.value(it.value());
                                    minimum = std::min(minimum, volume);
                                    ++checked;
                                    item.severity = "INFO";
                                    item.description += QString(" 编译空间按 %1 倍复编，体积 %2 立方单位。原图尺寸保留。")
                                                            .arg(retry.scale).arg(volume, 0, 'g', 12);
                                    item.suggestion = "复编已通过检查，仍请检查窄道和斜面碰撞。";
                                }
                                if (checked) {
                                    row["precision_brushes"] = checked;
                                    row["precision_min_volume"] = minimum;
                                    line(QString("已核实 %1 个雕刻小笔刷，编译空间最小体积 %2 立方单位。")
                                             .arg(checked).arg(minimum, 0, 'g', 12));
                                }
                                line(QString(leafConflict ? "BSP 空间冲突已消除，按 %1 倍复编并还原地图尺寸。"
                                                          : "已按 %1 倍复编并还原地图尺寸。").arg(retry.scale));
                            }
                            row["carve_original"] = original;
                            row["carve_rebuilt_nodes"] = fixed.rebuiltNodes;
                            auto digest = [](const QByteArray& bytes) {
                                return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
                            };
                            row["carve_original_sha256"] = digest(raw.value());
                            row["output_after_sha256"] = digest(fixed.bytes);
                        }
                    }
                }
                row["carve_repair"] = status;
                line("雕刻接缝 · " + status);
            }
            auto copies = row["file_copies"].toArray();
            for (qsizetype index = 0; index < copies.size(); ++index) {
                if (adapter.isCancelled()) return Error{"process.cancel", "已取消文件复制", stage};
                auto copy = copies[index].toObject();
                const auto source = copy["source"].toString(), path = copy["destination"].toString();
                const auto copiedFile = copyStageFile(dir, stage, source, QFileInfo(path).fileName());
                copy["copied"] = bool(copiedFile);
                copies[index] = copy;
                row["file_copies"] = copies;
                stages[i] = row;
                if (!copiedFile) return copiedFile.error();
                line(stage + " 已复制 " + source + " → " + path);
            }
            row["completed"] = true;
            stages[i] = row;
            manifest["stages"] = stages;
            saved = persist();
            if (!saved)
                return saved;
        }
        if (plan != QList<Stage>{Stage::CSG} || req.options.onlyEntities) {
            const auto bsp = readBsp(dir.filePath("level.bsp"));
            auto checked = evaluate(bsp);
            for (const auto& finding : checked.items) {
                if (warnedAboutSpawn && finding.rule_id == "map.player_spawn") continue;
                result.report.items.append(finding);
            }
            result.report.stats = checked.stats;
            if (packageOutput && bsp && !result.report.failed()) {
                if (snapshot->resources && req.snapshotBuild.isEmpty()) {
                    // Preserve the live-build diagnostic while delivering only frozen bytes.
                    for (const auto value : *snapshot->resources) {
                        const auto entry = value.toObject();
                        const auto hash = hashFile(entry["source"].toString());
                        if (!hash || hash.value() != entry["sha256"].toString())
                            return Error{"build.package", "资源与编译前检查的内容不一致：" + entry["game_path"].toString(),
                                         entry["source"].toString()};
                    }
                }
                const auto bspBackend = overrideFor(req, Stage::BSP);
                const auto bspFamily = bspBackend ? bspBackend->family : adapter.family();
                auto delivery = preparePackage(dir, *snapshot, bsp.value(), resources, bspFamily == Family::Mock,
                                               mapWads, package);
                if (!delivery) return delivery.error();
                manifest["texture_delivery"] = delivery.value();
                if (delivery.value() == "embedded") line("已检查 BSP，所有引用纹理均已嵌入。");
                if (delivery.value() == "simulated") line("模拟编译器输出固定样例 BSP。纹理交付请使用实际编译器验证。");
            }
        } else {
            if (!QFileInfo::exists(dir.filePath("level.p0")))
                return Error{"build.output", "CSG produced no hull intermediate", "level.p0"};
            result.report.items.append({"build.csg", "INFO", "CSG intermediate produced.", "level.p0",
                                        "Use this build as the seed for BSP."});
        }
        return true;
    };
    auto outcome = run();
    if (!outcome) {
        const auto& error = outcome.error();
        line(error.code + " | " + error.message + " | " + error.location);
        fail({error.code, error.message + " (" + error.location + ")", QString("build.log:%1").arg(lines)});
    }
    QJsonArray post;
    if (snapshot) {
        for (auto value : snapshot->files) {
            const auto entry = value.toObject();
            const auto path = entry["source"].toString();
            if (!req.snapshotBuild.isEmpty()) {
                const auto frozenPath = dir.filePath("snapshot/" + entry["name"].toString());
                auto h = hashFile(frozenPath);
                post.append(QJsonObject{
                    {"source", path}, {"kind", "archived snapshot"}, {"sha256", h ? h.value() : QString()}});
                if (!h || h.value() != entry["sha256"].toString())
                    fail({"build.hash", "Archived input changed", frozenPath});
                continue;
            }
            if (req.draft && entry["role"] == "map") {
                post.append(
                    QJsonObject{{"source", path}, {"kind", "draft"}, {"sha256", req.draft->map.sha256()}});
                continue;
            }
            auto h = hashFile(path);
            post.append(QJsonObject{{"source", path}, {"sha256", h ? h.value() : QString()}});
            if (!h || h.value() != entry["sha256"].toString())
                fail({"build.hash", "Source changed during build", path});
        }
    }
    manifest["inputs_after"] = post;
    manifest["stages"] = stages;
    QJsonObject artifacts;
    for (const auto& n : dir.entryList(QDir::Files))
        if (artifactName(n)) {
            auto h = hashFile(dir.filePath(n));
            if (h)
                artifacts[n] = h.value();
            else
                fail(h.error());
        }
    manifest["artifacts"] = artifacts;
    if (logError) fail({"build.log", "Failed to persist log", log.fileName()});
    auto report = result.report.save(result.directory);
    if (!report)
        fail(report.error());
    result.status = adapter.isCancelled()                                   ? "cancelled"
                    : !outcome && outcome.error().code == "process.timeout" ? "timed_out"
                    : result.report.failed()                                ? "failed"
                                                                            : "succeeded";
    manifest["status"] = result.status;
    manifest["finished_utc"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const auto totalMs = buildTimer.elapsed();
    manifest["elapsed_ms"] = totalMs;
    if (result.status == "succeeded" && package.staging) {
        if (package.archive->rename(dir.filePath("package.zip")) &&
            dir.rename(QFileInfo(package.staging->path()).fileName(), "package")) {
            manifest["package_files"] = package.files;
            manifest["package_archive"] = "package.zip";
        } else {
            fail({"build.package", "无法发布地图资源包。", dir.path()});
            result.status = "failed";
            manifest["status"] = result.status;
            auto updated = result.report.save(result.directory);
            if (!updated) fail(updated.error());
        }
    }
    // Publish the successful manifest last. Return the package to temporary storage on write failure.
    const auto end = persist();
    if (!end) {
        fail(end.error());
        result.status = "failed";
        if (manifest.contains("package_files") && !dir.rename("package", QFileInfo(package.staging->path()).fileName()))
            fail({"build.package", "无法撤回未登记的地图资源包。", dir.filePath("package")});
        manifest.remove("package_files");
        manifest.remove("package_archive");
        manifest["status"] = result.status;
        auto updated = result.report.save(result.directory);
        if (!updated) fail(updated.error());
        updated = persist();
        if (!updated) fail(updated.error());
    } else if (manifest.contains("package_files")) {
        result.packageFiles = package.files;
        package.staging->setAutoRemove(false);
        package.archive->setAutoRemove(false);
        line("已生成地图资源包：" + dir.filePath("package.zip"));
    }
    line(QString("构建总用时 %1 ms").arg(totalMs));
    line("Build " + result.status);
    return result;
}
} // namespace gams
