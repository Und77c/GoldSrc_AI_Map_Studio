#include "map2prop.h"
#include "core/map_core/source.h"
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

namespace gams {
namespace {
Error problem(const QString& message, const QString& path) { return {"build.map2prop", message, path}; }

Result<int> inspectProps(const MapDocument& map) {
    int props = 0;
    for (const auto& entity : map.entities()) {
        bool prop = false;
        for (const auto& pair : entity.pairs)
            prop |= map.view(pair.key) == "classname" && map.view(pair.value) == "func_map2prop";
        if (!prop) continue;
        ++props;
        // Map2Prop uses these fields as paths and passes the model name to studiomdl.
        for (const auto& pair : entity.pairs) {
            const auto key = map.view(pair.key);
            if (key != "outname" && key != "subdir") continue;
            auto value = QString::fromUtf8(map.view(pair.value)).replace('\\', '/');
            if (value.isEmpty()) continue;
            if (key == "subdir" && value.endsWith('/')) value.chop(1);
            if (key == "outname" && value.contains('/')) return problem("模型名称须为文件名。", value);
            for (const auto& part : value.split('/'))
                if (!validBuildFileName(part) || part.contains('%') || part.contains('!'))
                    return problem("模型输出路径须为构建目录内的普通相对路径。", value);
        }
    }
    if (props) {
        if (map.region() != MapRegion::Known) return problem("Map2Prop 无法可靠读取此 MAP。", "level.map");
        for (const auto& entity : map.entities())
            for (const auto& brush : entity.brushes)
                for (const auto& face : brush.faces) {
                    const auto texture = QString::fromUtf8(map.view(face.texture));
                    if (!validBuildFileName(texture))
                        return problem("纹理名不能用作 Map2Prop 的 BMP 文件名。", texture);
                }
    }
    return props;
}

Result<bool> restoreFile(const QDir& from, const QDir& to, const QString& name, const QString& sha) {
    const auto source = from.filePath(name), target = to.filePath(name);
    const QFileInfo info(source);
    if (info.canonicalFilePath() != QDir::cleanPath(source) || !info.isFile() ||
        !to.mkpath(QFileInfo(target).path()) || !QFile::copy(source, target))
        return problem("无法恢复 Map2Prop 产物。", source);
    const auto hash = hashFile(target);
    if (!hash || hash.value() != sha) return problem("Map2Prop 历史产物校验失败。", source);
    return true;
}

// Map2Prop reads one unindented directive per line and rejects blank lines inside entities.
// Copy the parsed tokens verbatim so vertex coordinates and texture alignment retain their precision.
QByteArray map2PropInput(const MapDocument& map) {
    QByteArray bytes;
    bytes.reserve(map.originalBytes().size());
    for (const auto& entity : map.entities()) {
        bytes += "{\n";
        for (const auto& pair : entity.pairs) {
            bytes += '"';
            bytes.append(map.view(pair.key));
            bytes += "\" \"";
            bytes.append(map.view(pair.value));
            bytes += "\"\n";
        }
        for (const auto& brush : entity.brushes) {
            bytes += "{\n";
            for (const auto& face : brush.faces) {
                bytes.append(map.view(face.span));
                bytes += '\n';
            }
            bytes += "}\n";
        }
        bytes += "}\n";
    }
    return bytes;
}

Result<bool> convert(const BuildRequest& req, CompilerAdapter& adapter, const MapDocument& source, const QDir& build, const QDir& output,
                     const QStringList& wads, QJsonObject& record, const LogSink& log) {
    // Map2Prop loads config.ini beside its executable. Keep it separate from installed tool/game settings.
    QTemporaryDir tool(build.filePath("map2prop-tool-XXXXXX"));
    if (!tool.isValid()) return problem("无法创建 Map2Prop 工具目录。", build.path());
    const auto program = tool.filePath("map2prop.exe");
    const QFileInfo prop(req.map2PropProgram), studio(req.studioMdlProgram);
    if (!prop.isAbsolute() || !prop.isFile() || !QFile::copy(prop.absoluteFilePath(), program))
        return problem("请在「工具 → Map2Prop」中选择本机 Map2Prop 程序。", req.map2PropProgram);
    if (!studio.isAbsolute() || !studio.isFile() || !studio.isExecutable())
        return problem("请在「工具 → Map2Prop」中选择 Sven Co-op SDK 的 studiomdl。", req.studioMdlProgram);
    const auto propHash = hashFile(program), studioHash = hashFile(studio.absoluteFilePath());
    if (!propHash) return propHash.error();
    if (!studioHash) return studioHash.error();
    record["program_sha256"] = propHash.value();
    record["studiomdl_sha256"] = studioHash.value();
    auto write = writeFile(tool.filePath("config.ini"), "[default]\noutput directory = map2prop\nautocompile = yes\n");
    if (!write) return write.error();
    // With no game/mod configured, the output directory is relative to the process working directory.
    const QDir work(output.filePath("models"));
    if (!work.mkpath("map2prop"))
        return problem("无法暂存 Map2Prop 的输入地图。", work.path());
    write = writeFile(work.filePath("level.map"), map2PropInput(source));
    if (!write) return write.error();
    QStringList paths;
    for (const auto& name : wads) paths << work.relativeFilePath(build.filePath(name));
    write = writeFile(work.filePath("wads.txt"), paths.join('\n').toLocal8Bit());
    if (!write) return write.error();
    const QStringList args{"level.map", "--mapcompile", "-m", studio.absoluteFilePath(), "-w", "wads.txt"};
    record["argv"] = QJsonArray::fromStringList(args);
    log("Map2Prop · 开始生成模型");
    auto result = adapter.execute({program, args}, work.path(), req.timeoutMs, [&](bool, const QByteArray& data) {
        log(QString::fromLocal8Bit(data).trimmed());
    });
    if (!result) return result.error();
    if (result.value().crashed || result.value().code != 0)
        return problem(QString("Map2Prop 运行失败（退出码 %1），请查看编译日志。").arg(result.value().code), prop.absoluteFilePath());
    if (!QFile::copy(work.filePath("level.map"), output.filePath("level.map")))
        return problem("无法保存转换后的地图。", output.path());
    return true;
}
}

Result<QJsonObject> prepareMap2Prop(const BuildRequest& req, CompilerAdapter& adapter, const QDir& build,
                                    const QStringList& wads, const QString& stagedHash,
                                    const QString& priorBuild, const QJsonObject& prior,
                                    QList<assets::PackageResource>& resources, const LogSink& log) {
    const QDir output(build.filePath("map2prop"));
    QJsonObject record{{"input_sha256", stagedHash}};
    const auto source = MapDocument::read(build.filePath("level.map"));
    if (!source) return source.error();
    const auto count = inspectProps(source.value());
    if (!count) return count.error();
    if (!count.value()) {
        const auto errors = assets::checkEntityResources(source.value(), {build.filePath("snapshot/resources")}, req.fgd);
        if (!errors.isEmpty()) return errors.first();
        log("Map2Prop · 地图没有 func_map2prop，跳过转换。");
        record["skipped"] = true;
        return record;
    }
    if (!output.mkpath(".")) return problem("无法创建模型输出目录。", output.path());
    if (!priorBuild.isEmpty()) {
        if (prior["input_sha256"] != stagedHash || !prior["models"].isObject())
            return problem("历史转换结果与当前地图不匹配，请重新运行正常 CSG。", priorBuild);
        const QDir previous(QDir(priorBuild).absoluteFilePath("map2prop"));
        auto restored = restoreFile(previous, output, "level.map", prior["map_sha256"].toString());
        if (!restored) return restored.error();
        const auto models = prior["models"].toObject();
        for (auto it = models.begin(); it != models.end(); ++it) {
            if (!it.key().startsWith("models/map2prop/") || !it.key().endsWith(".mdl", Qt::CaseInsensitive))
                return problem("历史记录的模型路径无效。", it.key());
            for (const auto& part : it.key().split('/'))
                if (!validBuildFileName(part)) return problem("历史记录的模型路径无效。", it.key());
            restored = restoreFile(previous, output, it.key(), it.value().toString());
            if (!restored) return restored.error();
        }
        record = prior;
        log("Map2Prop · 已校验并复用转换后的地图和模型。");
    } else {
        auto done = convert(req, adapter, source.value(), build, output, wads, record, log);
        if (!done) return done.error();
    }
    const auto map = MapDocument::read(output.filePath("level.map"));
    if (!map) return map.error();
    const auto remaining = inspectProps(map.value());
    if (!remaining || remaining.value() || map.value().entities().isEmpty() || map.value().region() != MapRegion::Known)
        return problem("Map2Prop 未生成完整的转换地图。", output.path());
    const auto errors = assets::checkEntityResources(map.value(), {output.path(), build.filePath("snapshot/resources")},
                                                     req.fgd);
    if (!errors.isEmpty()) return errors.first();
    QJsonObject models;
    QSet<QString> existing;
    for (const auto& asset : resources) existing.insert(asset.gamePath.toCaseFolded());
    // A template can also emit a model without placing an entity. Include every generated MDL.
    QDirIterator generated(output.filePath("models/map2prop"), {"*.mdl"}, QDir::Files, QDirIterator::Subdirectories);
    while (generated.hasNext()) {
        const auto path = generated.next();
        const auto name = output.relativeFilePath(path);
        if (generated.fileInfo().canonicalFilePath() != QDir::cleanPath(path))
            return problem("生成模型路径被重定向。", name);
        for (const auto& part : name.split('/'))
            if (!validBuildFileName(part)) return problem("生成模型路径无效。", name);
        if (existing.contains(name.toCaseFolded()))
            return problem("生成模型与已有资源使用了相同的打包路径。", name);
        const auto hash = hashFile(path);
        if (!hash) return hash.error();
        existing.insert(name.toCaseFolded());
        resources.append({path, name, hash.value()});
        models[name] = hash.value();
    }
    if (!priorBuild.isEmpty() && models != prior["models"].toObject())
        return problem("转换后的地图与已归档的模型不一致。", priorBuild);
    record["models"] = models;
    record["map_sha256"] = map.value().sha256();
    const auto staged = build.filePath("level.map");
    QFile::setPermissions(staged, QFile::permissions(staged) | QFileDevice::WriteOwner);
    const auto saved = writeFile(staged, map.value().originalBytes());
    if (!saved) return saved.error();
    log(QString("Map2Prop · 已检查 %1 个模型文件。").arg(models.size()));
    return record;
}
}
