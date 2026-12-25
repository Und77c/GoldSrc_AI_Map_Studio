#include "qa.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
namespace gams {
QJsonObject describeEntities(const Bsp& bsp) {
    QJsonObject definitions;
    for (auto it = bsp.targetDefinitions.cbegin(); it != bsp.targetDefinitions.cend(); ++it) {
        QJsonArray owners;
        for (int owner : it.value())
            owners.append(owner);
        definitions.insert(it.key(), owners);
    }
    QJsonArray records;
    for (const auto& entity : bsp.entityRecords) {
        QJsonArray fields;
        for (const auto& field : entity.fields) {
            QJsonArray pair{field.key, field.value};
            if (field.isReference()) {
                const auto owners = bsp.targetDefinitions.constFind(field.value);
                QString state = "missing";
                if (field.value.startsWith('!'))
                    state = "dynamic";
                else if (owners != bsp.targetDefinitions.cend())
                    state = owners->size() == 1 ? "resolved" : "multiple";
                pair.append(state);
            }
            fields.append(pair);
        }
        records.append(QJsonObject{{"classname", entity.classname}, {"pairs", fields}});
    }
    return {{"bsp_sha256", bsp.sha256}, {"records", records}, {"definitions", definitions}};
}
namespace {
struct ReportLabels {
    const char *code, *title, *heading, *statistics, *entities, *definitions;
    QStringList findings, fields;
    const char *lightRanking, *noSamples;
    QStringList lightColumns;
    const char *leafRanking, *unknownVisibility;
    QStringList leafColumns;
    const char *fullStyles, *noFullStyles, *styleNumbers;
};
const ReportLabels& labelsFor(ReportLanguage language) {
    static const ReportLabels labels[] = {
        {"en", "GAMS QA", "BSP QA report", "Statistics", "Entity Browser", "Targetname definitions",
         {"Rule","Severity","Description","Location","Suggestion"}, {"Entity","Class","Key","Value","Reference"},
         "Top 10 faces by light samples", "No faces with light samples.", {"BSP face", "Texture", "RGB samples"},
         "Top 10 leaves by candidate world faces", "Cannot determine (missing or incomplete VIS data).",
         {"BSP leaf", "Potentially visible leaves", "Distinct candidate world faces"},
         "Faces using all four light style slots", "No faces use all four slots.", "Style IDs"},
        {"zh-CN", "GAMS 检查报告", "BSP 检查报告", "统计数据", "实体浏览器", "目标名称定义",
         {"规则","严重程度","说明","位置","建议"}, {"实体","实体类","字段","值","引用"},
         "光照采样数最多的 10 个面", "没有带光照采样的面。", {"BSP 面号", "纹理名", "RGB 采样数"},
         "候选世界面最多的 10 个叶区", "无法判断（缺少完整有效的 VIS 数据）。",
         {"BSP 叶区号", "潜在可见叶区数", "候选世界面数（已去重）"},
         "四个光照样式槽均已用满的面", "没有面用满四个样式槽。", "样式编号"},
        {"ru", "Отчёт GAMS", "Отчёт о проверке BSP", "Статистика", "Обозреватель сущностей", "Определения targetname",
         {"Правило","Важность","Описание","Расположение","Рекомендация"}, {"Сущность","Класс","Ключ","Значение","Ссылка"},
         "10 граней с наибольшим числом отсчётов освещения", "Нет граней с отсчётами освещения.",
         {"Индекс грани BSP", "Текстура", "Отсчёты RGB"},
         "10 листьев с наибольшим числом потенциально видимых граней мира", "Невозможно определить (нет полных данных VIS).",
         {"Лист BSP", "Потенциально видимые листья", "Уникальные грани мира"},
         "Грани со всеми четырьмя стилями освещения", "Нет граней с четырьмя стилями.", "Номера стилей"},
        {"ja", "GAMS 検査レポート", "BSP 検査レポート", "統計", "エンティティブラウザー", "targetname の定義",
         {"ルール","重要度","説明","場所","対処方法"}, {"エンティティ","クラス","キー","値","参照"},
         "ライトマップサンプル数の多い面（上位10件）", "ライトマップサンプルを持つ面はありません。",
         {"BSP 面番号", "テクスチャ名", "RGB サンプル数"},
         "候補ワールド面が多いリーフ（上位10件）", "判定不能（有効な VIS データが不足しています）。",
         {"BSP リーフ番号", "潜在的に可視のリーフ数", "候補ワールド面数（重複除外）"},
         "4 つの照明スタイル枠を使い切った面", "4 枠すべてを使用する面はありません。", "スタイル番号"},
        {"ko", "GAMS 검사 보고서", "BSP 검사 보고서", "통계", "엔티티 브라우저", "targetname 정의",
         {"규칙","심각도","설명","위치","권장 조치"}, {"엔티티","클래스","키","값","참조"},
         "조명 샘플 수 상위 10개 면", "조명 샘플이 있는 면이 없습니다.", {"BSP 면 번호", "텍스처 이름", "RGB 샘플 수"},
         "후보 월드 면 수 상위 10개 리프", "판단할 수 없음 (유효한 VIS 데이터 부족).",
         {"BSP 리프 번호", "잠재적으로 보이는 리프 수", "후보 월드 면 수 (중복 제외)"},
         "조명 스타일 슬롯 4개를 모두 사용하는 면", "슬롯 4개를 모두 사용하는 면이 없습니다.", "스타일 번호"}
    };
    return labels[static_cast<int>(language)];
}
QString headers(const QStringList& labels) { return "<th>" + labels.join("</th><th>") + "</th>"; }

QString entityHtml(const QJsonObject& graph, const ReportLabels& labels) {
    QString out = QString("<h2>%1</h2>").arg(labels.entities);
    out += "<p>BSP SHA256: " + graph.value("bsp_sha256").toString().toHtmlEscaped() + "</p>";
    out += "<table><tr>" + headers(labels.fields) + "</tr>";
    int index = 0;
    for (const auto record : graph.value("records").toArray()) {
        const auto entity = record.toObject();
        out += QString("<tr id='entity-%1'><th>%1</th><td>%2</td><td colspan='3'></td></tr>")
                   .arg(index++).arg(entity.value("classname").toString().toHtmlEscaped());
        for (const auto entry : entity.value("pairs").toArray()) {
            auto pair = entry.toArray();
            out += "<tr><td></td><td></td>";
            for (const auto value : pair)
                out += "<td>" + value.toString().toHtmlEscaped() + "</td>";
            out += "</tr>";
        }
    }
    out += QString("</table><h3>%1</h3><ul>").arg(labels.definitions);
    const auto definitions = graph.value("definitions").toObject();
    for (auto it = definitions.begin(); it != definitions.end(); ++it) {
        out += "<li>" + it.key().toHtmlEscaped() + " ";
        for (const auto id : it.value().toArray())
            out += QString("<a href='#entity-%1'>#%1</a> ").arg(id.toInt());
        out += "</li>";
    }
    return out + "</ul>";
}
} // namespace
Result<bool> writeFile(const QString& path, const QByteArray& data) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit())
        return Error{"file.write", f.errorString(), path};
    return true;
}
bool Report::failed() const {
    return std::any_of(items.begin(), items.end(),
                       [](const auto& f) { return f.severity == "ERROR" || f.severity == "FATAL"; });
}
QJsonObject Report::json() const {
    QJsonArray findings;
    for (const auto& f : items)
        findings.append(QJsonObject{{"rule_id", f.rule_id},
                                    {"severity", f.severity},
                                    {"description", f.description},
                                    {"location", f.location},
                                    {"suggestion", f.suggestion}});
    return {{"schema_version", 1}, {"items", findings}, {"statistics", stats}};
}
QString Report::html(bool includeEntityDetails, ReportLanguage language) const {
    const auto& labels = labelsFor(language);
    QString out = QString("<!doctype html><html lang=\"%1\"><meta charset=\"utf-8\"><title>%2</title>"
                          "<h1>%3</h1><table><thead><tr>%4</tr></thead><tbody>")
                      .arg(labels.code, labels.title, labels.heading, headers(labels.findings));
    for (const auto& f : items) {
        out += "<tr>";
        for (const auto& s : {f.rule_id, f.severity, f.description, f.location, f.suggestion})
            out += "<td>" + s.toHtmlEscaped() + "</td>";
        out += "</tr>";
    }
    auto summary = stats;
    auto graph = summary.take("entity_qa").toObject();
    out += "</tbody></table>";
    auto light = summary.value("lightmap_summary").toObject();
    const auto ranking = light.take("top_faces");
    const auto fullStyles = light.take("full_style_faces");
    if (ranking.isArray() || fullStyles.isArray()) summary["lightmap_summary"] = light;
    if (ranking.isArray()) {
        out += QString("<h2>%1</h2>").arg(labels.lightRanking);
        const auto rows = ranking.toArray();
        if (rows.isEmpty()) {
            out += QString("<p>%1</p>").arg(labels.noSamples);
        } else {
            out += "<table><thead><tr>" + headers(labels.lightColumns) + "</tr></thead><tbody>";
            for (const auto& entry : rows) {
                const auto row = entry.toObject();
                const auto texture = row.value("texture").toString(QStringLiteral("—"));
                out += QString("<tr><td>%1</td><td>%2</td><td>%3</td></tr>")
                           .arg(QString::number(row["face_index"].toInt()), texture.toHtmlEscaped(),
                                QString::number(row["rgb_samples"].toInteger()));
            }
            out += "</tbody></table>";
        }
    }
    if (fullStyles.isArray()) {
        out += QString("<h2>%1</h2>").arg(labels.fullStyles);
        const auto rows = fullStyles.toArray();
        if (rows.isEmpty()) {
            out += QString("<p>%1</p>").arg(labels.noFullStyles);
        } else {
            out += "<table><thead><tr>" + headers({labels.lightColumns[0], labels.lightColumns[1], labels.styleNumbers})
                   + "</tr></thead><tbody>";
            for (const auto entry : rows) {
                const auto row = entry.toObject();
                QStringList ids;
                for (const auto style : row["styles"].toArray()) ids << QString::number(style.toInt());
                out += QString("<tr><td>%1</td><td>%2</td><td>%3</td></tr>")
                           .arg(QString::number(row["face_index"].toInt()),
                                row["texture"].toString(QStringLiteral("—")).toHtmlEscaped(), ids.join(", "));
            }
            out += "</tbody></table>";
        }
    }
    const auto visibility = summary.take("visibility_summary").toObject();
    if (!visibility.isEmpty()) {
        out += QString("<h2>%1</h2>").arg(labels.leafRanking);
        if (visibility["status"] == "available") {
            out += "<table><thead><tr>" + headers(labels.leafColumns) + "</tr></thead><tbody>";
            for (const auto entry : visibility["top_leaves"].toArray()) {
                const auto row = entry.toObject();
                out += QString("<tr><td>%1</td><td>%2</td><td>%3</td></tr>")
                           .arg(row["leaf_index"].toInt()).arg(row["visible_leaves"].toInt())
                           .arg(row["candidate_world_faces"].toInt());
            }
            out += "</tbody></table>";
        } else {
            out += QString("<p>%1</p>").arg(labels.unknownVisibility);
        }
    }
    out += QString("<h2>%1</h2><pre>").arg(labels.statistics);
    out += QString::fromUtf8(QJsonDocument(summary).toJson()).toHtmlEscaped() + "</pre>";
    if (includeEntityDetails && !graph.isEmpty())
        out += entityHtml(graph, labels);
    return out + "</html>";
}
Result<bool> Report::save(const QString& dir) const {
    auto r = writeFile(QDir(dir).filePath("qa.json"), QJsonDocument(json()).toJson());
    if (!r)
        return r;
    return writeFile(QDir(dir).filePath("qa.html"), html().toUtf8());
}
Finding missingPlayerSpawn() {
    return {"map.player_spawn", "WARNING", "未找到常见的玩家出生点，玩家可能无法进入地图。",
            "Entities", "请按游戏模式检查出生点；使用自定义出生机制的模组可忽略此警告。"};
}
QJsonArray describeLumps(const Bsp& b) {
    QJsonArray lumps;
    for (int i = 0; i < 15; ++i) {
        const auto& l = b.lumps[i];
        QJsonObject row{{"name", lumpNames[i]}, {"offset", l.offset}, {"bytes", l.length}};
        if (i != 0 && i != 2 && i != 4 && i != 8)
            row["records"] = l.count;
        lumps.append(row);
    }
    return lumps;
}
Report evaluate(const Result<Bsp>& result) {
    Report r;
    if (!result) {
        const auto& e = result.error();
        r.items.append(
            {e.code, "FATAL", e.message, e.location, "Inspect the first invalid field or recompile the BSP."});
        return r;
    }
    const auto& b = result.value();
    if (std::none_of(b.entityRecords.cbegin(), b.entityRecords.cend(),
                     [](const BspEntity& entity) { return isPlayerSpawn(entity.classname); }))
        r.items.append(missingPlayerSpawn());
    for (const auto& spawn : b.solidPlayerSpawns)
        r.items.append({"bsp.spawn_in_solid", "WARNING",
                        QString("玩家出生点 %1 的原点 (%2) 落在世界模型的实心叶区 %3（CONTENTS_SOLID = -2）。")
                            .arg(b.entityRecords.at(spawn.entity).classname, spawn.origin).arg(spawn.leaf),
                        QString("Entities[%1].origin").arg(spawn.entity),
                        "将出生点原点移回房间的空处，再编译并检查。"});
    for (const auto& face : b.faceGeometryIssues) {
        QStringList reasons;
        if (face.zeroArea) reasons << "面积为零";
        if (face.maxPlaneDistance > 0)
            reasons << QString("顶点偏离所属平面，最大距离 %1 单位").arg(face.maxPlaneDistance, 0, 'g', 12);
        r.items.append({"bsp.face_geometry", "WARNING",
                        QString("BSP 面 %1（纹理 %2）的%3。").arg(face.faceIndex)
                            .arg(face.texture.isEmpty() ? QStringLiteral("未知") : face.texture, reasons.join("，")),
                        QString("Faces[%1]").arg(face.faceIndex), "核对该面的顶点和所属平面，修正后重新检查。"});
    }
    for (const auto& seam : b.tJunctions) {
        const auto& p = seam.point;
        r.items.append({"bsp.t_junction", "WARNING",
                        QString("世界面 %1 在接点 (%2, %3, %4) 存在疑似 T 形接缝。").arg(seam.faceIndex)
                            .arg(p[0], 0, 'g', 9).arg(p[1], 0, 'g', 9).arg(p[2], 0, 'g', 9),
                        QString("Faces[%1]").arg(seam.faceIndex), "检查长边在相邻面的接点处是否需要补上顶点。"});
    }
    if (!b.tJunctionSearchComplete)
        r.items.append({"bsp.t_junction_limit", "INFO", "T 形接缝检查达到上限，仅列出已确认的候选接点。",
                        "Models[0]", "可用较小的测试副本单独检查剩余区域。"});
    QJsonArray textures, topFaces, fullStyles;
    for (const auto& face : b.fullLightStyleFaces) {
        QJsonArray styles;
        for (const auto id : face.styles) styles.append(int(id));
        fullStyles.append(QJsonObject{{"face_index", face.faceIndex}, {"styles", styles},
                                     {"texture", face.texture.isEmpty() ? QJsonValue::Null : QJsonValue(face.texture)}});
    }
    for (const auto& face : b.topLightFaces)
        topFaces.append(QJsonObject{{"face_index", face.faceIndex},
                                    {"texture", face.texture.isEmpty() ? QJsonValue::Null : QJsonValue(face.texture)},
                                    {"rgb_samples", face.rgbSamples}});
    const auto lumps = describeLumps(b);
    for (int i = 0; i < 15; ++i) {
        const auto& l = b.lumps[i];
        if (!l.length) {
            const bool optional = i == 4 || i == 8 || i == 9;
            r.items.append({"bsp.empty", optional ? "INFO" : "WARNING", "Empty lump", lumpNames[i],
                            optional ? "Check whether this stage or hull was requested."
                                     : "Review source geometry and compiler output."});
        }
    }
    int oversized = 0;
    double largestArea = 0.0;
    for (const auto& t : b.textures) {
        if (t.width > 512 || t.height > 512)
            ++oversized;
        largestArea = std::max(largestArea, static_cast<double>(t.width) * t.height);
    }
    QJsonObject dimensions;
    int embedded = 0;
    for (const auto& t : b.textures) {
        const auto key = QString("%1x%2").arg(t.width).arg(t.height);
        dimensions[key] = dimensions[key].toInt() + 1;
        embedded += int(t.embedded);
    }
    if (b.missingTextureFaces)
        r.items.append({"bsp.face_texture", "WARNING",
                        QString("%1 faces reference an empty texture slot").arg(b.missingTextureFaces),
                        "Texinfo → Textures", "Check WAD resolution and compiler texture diagnostics."});
    for (const auto& ref : b.unresolvedTargets)
        r.items.append({"bsp.entity_target", "WARNING", "No static targetname matches " + ref.name,
                        QString("Entities[%1].%2").arg(ref.entity).arg(ref.key),
                        "Check targetname spelling or confirm a runtime-created destination."});
    for (auto& t : b.textures)
        textures.append(QJsonObject{{"name", t.name},
                                    {"width", qint64(t.width)},
                                    {"height", qint64(t.height)},
                                    {"embedded", t.embedded}});
    const auto rankedLeaves = b.pvs.topLeaves();
    QJsonArray leafRows;
    if (rankedLeaves) {
        for (const auto& row : *rankedLeaves)
            leafRows.append(QJsonObject{{"leaf_index", row.leaf}, {"visible_leaves", row.visibleLeaves},
                                        {"candidate_world_faces", row.candidateFaces}});
    }
    r.stats = {{"version", b.version},
               {"visibility_summary", QJsonObject{{"status", rankedLeaves ? "available" : "unavailable"},
                                                   {"top_leaves", leafRows}}},
               {"entity_qa", describeEntities(b)},
               {"bytes", b.size},
               {"entities", b.entities},
               {"texture_slots", b.textureSlots},
               {"texture_summary", QJsonObject{{"unique_headers", qint64(b.textures.size())},
                                               {"empty_slots", b.emptyTextureSlots},
                                               {"embedded", embedded},
                                               {"external", qint64(b.textures.size()) - embedded},
                                               {"dimensions", dimensions}}},
               {"lightmap_summary", QJsonObject{{"lit_faces", b.litFaces},
                                               {"faces_with_empty_light_span", b.facesWithEmptyLightSpan},
                                                {"referenced_rgb_samples", b.faceLightSamples},
                                                {"largest_face_rgb_samples", b.largestFaceSamples},
                                                {"top_faces", topFaces},
                                                {"full_style_faces", fullStyles},
                                                {"surface_luxels_before_packing", b.faceLuxels},
                                                {"largest_rectangle_axis", b.largestLightmapAxis},
                                                {"runtime_allocblock_measured", false}}},
               {"texture_risk_estimate", QJsonObject{{"textures_over_512_per_axis", oversized},
                                                     {"largest_texture_texels", largestArea},
                                                     {"runtime_measured", false}}},
               {"lighting_bytes", b.lumps[8].length},
               {"lumps", lumps},
               {"textures", textures}};
    r.items.append({"bsp.structure", "INFO", "Validated BSP30 header, record ranges and references.", "header",
                    "See the 15 lump statistics."});
    r.items.append(
        {"bsp.texture_estimate", "INFO",
         "Texture dimensions are an estimate of potential risk. Runtime AllocBlock usage is unmeasured.",
         "Textures", "Calibrate in an engine session."});
    if (!b.entities || !b.lumps[14].count)
        r.items.append(
            {"bsp.world", "ERROR", "World entity or model missing.", "world", "Check CSG and BSP logs."});
    return r;
}
} // namespace gams
