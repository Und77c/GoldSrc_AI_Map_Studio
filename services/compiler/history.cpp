#include "history.h"
#include <QFileInfo>

namespace gams {
namespace {
int familyIndex(const QString& name) {
    return name == "HLTools" ? int(Family::ValveSDK) : int(familyNames.indexOf(name));
}
bool readBackend(const QJsonValue& value, Stage stage, QMap<Stage, StageBackend>& backends) {
    if (value.isUndefined()) return true;
    const auto row = value.toObject();
    const int index = familyIndex(row["family"].toString());
    if (index < 0 || !row["directory"].isString()) return false;
    backends.insert(stage, {Family(index), row["directory"].toString()});
    return true;
}
bool readCopies(const QJsonValue& entries, QList<StageFileCopy>& copies, const QString& legacyPrefix = {}) {
    if (!entries.isArray()) return false;
    for (const auto entry : entries.toArray()) {
        const auto copy = entry.toObject();
        if (!copy["source"].isString() || !copy["destination"].isString()) return false;
        QString dest = copy["destination"].toString();
        if (legacyPrefix.isEmpty() && !copy["enabled"].isBool()) return false;
        if (!dest.startsWith(legacyPrefix)) return false;
        copies.append({copy["source"].toString(), dest.mid(legacyPrefix.size()), copy["enabled"].toBool(true)});
    }
    return true;
}
}

QJsonObject recordStageSettings(const BuildRequest& req) {
    QJsonObject stages;
    for (int i = 0; i < stageNames.size(); ++i) {
        const auto stage = Stage(i);
        QJsonArray copies;
        for (const auto& copy : req.fileCopies.value(stage))
            copies.append(QJsonObject{{"source", copy.source}, {"destination", copy.destination}, {"enabled", copy.enabled}});
        stages[stageNames[i]] = QJsonObject{{"program", req.programs.value(stage)},
            {"arguments", req.stageArguments.value(stage)}, {"output", req.expectedOutputs.value(stage)},
            {"require_updated", req.requireUpdatedOutputs.contains(stage)}, {"copies", copies}};
    }
    QJsonObject result{{"version", 1}, {"directory", req.toolDirectory}, {"stages", stages}, {"light_first", req.lightFirst}};
    for (const auto& [stage, backend] : req.stageBackends.asKeyValueRange())
        result[stageNames[int(stage)].toLower() + "_backend"] =
            QJsonObject{{"family", familyNames[int(backend.family)]}, {"directory", backend.directory}};
    return result;
}

Result<HistoricalBuild> readHistoricalBuild(const QJsonObject& m) {
    const Error incomplete{"history.settings", "这条记录缺少完整的编译命令或设置。", {}};
    const int family = familyIndex(m["family"].toString());
    if (family < 0 || !m["release"].isBool() || !m["seed"].isString()) return incomplete;
    HistoricalBuild restored;
    auto& req = restored.request;
    restored.family = Family(family);
    req.release = m["release"].toBool();
    req.seedDirectory = m["seed"].toString();
    req.timeoutMs = m["timeout_ms"].toInt(-1);
    const auto options = m["options"].toObject();
    for (auto key : {"full_vis", "fast_vis", "extra_rad", "only_entities", "embed_textures"})
        if (!options[key].isBool()) return incomplete;
    req.options = {options["threads"].toInt(-1), options["full_vis"].toBool(), options["extra_rad"].toBool(),
                   options["fast_vis"].toBool(), options["only_entities"].toBool()};
    if (req.options.threads < 0 || req.options.threads > 256 || (req.options.fastVis && req.options.fullVis) ||
        req.timeoutMs < 1000 || req.timeoutMs > 86400000 || req.timeoutMs % 1000) return incomplete;
    req.embedTextures = options["embed_textures"].toBool();
    req.repairCarvedSurfaces = options["repair_carved_surfaces"].toBool();
    if (options.contains("small_brush_volume")) {
        req.smallBrushVolume = options["small_brush_volume"].toDouble(-1);
        if (req.smallBrushVolume < 0) return incomplete;
    }
    req.packageForPlaytest = options["package_for_playtest"].toBool();
    if (options.contains("map2curve")) {
        const auto curve = options["map2curve"].toObject();
        if (curve.contains("turn_right") && !curve["turn_right"].isBool()) return incomplete;
        req.map2Curve = Map2CurveOptions{curve["template"].toString(), curve["radius"].toInt(), curve["segments"].toInt(),
            curve.contains("angle") ? curve["angle"].toDouble(0.) : 90., curve["turn_right"].toBool()};
        if (!req.map2Curve->valid()) return incomplete;
    }
    req.useMap2Prop = options["use_map2prop"].toBool();
    req.map2PropProgram = options["map2prop_program"].toString();
    req.studioMdlProgram = options["studiomdl_program"].toString();
    restored.visibleOnly = m["map_revision"].toObject()["visible_only"].toBool();

    const auto plan = m["planned_stages"].toArray();
    const auto rows = m["stages"].toArray();
    const bool raw = m.contains("restore_settings");
    if (plan.isEmpty() || rows.size() > plan.size() || (!raw && rows.size() != plan.size())) return incomplete;
    req.includeCsg = plan.contains("CSG");
    req.includeBsp = plan.contains("BSP");
    req.includeVis = plan.contains("VIS");
    req.includeRad = plan.contains("RAD");
    const auto settings = m["restore_settings"].toObject();
    if (raw) {
        if (settings["version"].toInt() != 1 || !settings["directory"].isString() ||
            !settings["light_first"].isBool()) return incomplete;
        req.toolDirectory = settings["directory"].toString();
        req.lightFirst = settings["light_first"].toBool();
        const auto stages = settings["stages"].toObject();
        for (int i = 0; i < stageNames.size(); ++i) {
            const auto stage = Stage(i);
            if (!readBackend(settings[stageNames[i].toLower() + "_backend"], stage, req.stageBackends)) return incomplete;
            const auto row = stages[stageNames[i]].toObject();
            for (auto key : {"arguments", "program", "output"})
                if (!row[key].isString()) return incomplete;
            if (!row["require_updated"].isBool() || !readCopies(row["copies"], req.fileCopies[stage])) return incomplete;
            req.programs[stage] = row["program"].toString();
            req.expectedOutputs[stage] = row["output"].toString();
            req.stageArguments[stage] = row["arguments"].toString();
            if (row["require_updated"].toBool()) req.requireUpdatedOutputs.insert(stage);
        }
    } else {
        req.lightFirst = req.includeVis && req.includeRad && plan.last() == "VIS";
    }
    QJsonArray expected;
    auto order = stageNames;
    if (req.lightFirst) order.swapItemsAt(2, 3);
    for (const auto& name : order)
        if (plan.contains(name)) expected.append(name);
    if (plan != expected || (req.options.onlyEntities && (!req.includeCsg || req.includeBsp))) return incomplete;

    auto all = m["prerequisites"].toArray();
    const auto prerequisiteCount = all.size();
    for (qsizetype i = 0; i < rows.size(); ++i) {
        if (rows[i].toObject()["stage"] != plan[i]) return incomplete;
        all.append(rows[i]);
    }
    const auto outputs = m["expected_outputs"].toObject();
    const auto modes = m["output_check_modes"].toObject();
    for (qsizetype i = 0; i < all.size(); ++i) {
        const auto row = all.at(i).toObject();
        const bool prerequisite = i < prerequisiteCount;
        const QString name = row["stage"].toString();
        const auto program = prerequisite && row.contains("verified_program") ? row["verified_program"].toString()
                                                                              : row["program"].toString();
        const int index = int(stageNames.indexOf(name)), backend = familyIndex(row["family"].toString());
        const auto hash = row["program_sha256"].toString();
        if (index < 0 || backend < 0 || !QFileInfo(program).isAbsolute() || hash.size() != 64 ||
            !row["extra_arguments"].isArray()) return incomplete;
        const auto stage = Stage(index);
        restored.toolHashes[stage] = hash;
        req.programs[stage] = program;
        if (raw) {
            const auto args = parseStageArguments(req.stageArguments.value(stage), stage);
            if (!args || row["extra_arguments"] != QJsonArray::fromStringList(args.value())) return incomplete;
            const auto effective = req.stageBackends.value(stage, {restored.family, {}}).family;
            if (!prerequisite && backend != int(effective)) return incomplete;
            continue;
        }
        if (req.toolDirectory.isEmpty()) req.toolDirectory = QFileInfo(program).absolutePath();
        if (backend != family) {
            req.stageBackends.insert(stage, {Family(backend), QFileInfo(program).absolutePath()});
        }
        QStringList quoted;
        for (const auto arg : row["extra_arguments"].toArray())
            quoted << ('"' + arg.toString() + '"');
        req.stageArguments[stage] = quoted.join(' ');
        const auto parsed = parseStageArguments(req.stageArguments[stage], stage);
        if (!parsed || QJsonArray::fromStringList(parsed.value()) != row["extra_arguments"]) return incomplete;
        if (prerequisite) continue;
        req.expectedOutputs[stage] = outputs[name].toString();
        if (modes[name] == "created_or_updated") req.requireUpdatedOutputs.insert(stage);
        else if (modes.contains(name) && modes[name] != "exists") return incomplete;
        req.fileCopies[stage].clear();
        if (!readCopies(row["file_copies"], req.fileCopies[stage], "exports/" + name + "/")) return incomplete;
    }
    for (const auto name : plan) {
        const auto stage = Stage(stageNames.indexOf(name.toString()));
        if (!parseStageArguments(req.stageArguments.value(stage), stage) || !validStageOutputPath(req.expectedOutputs.value(stage)) ||
            !fileCopyError(req.fileCopies.value(stage)).isEmpty()) return incomplete;
    }
    return restored;
}
} // namespace gams
