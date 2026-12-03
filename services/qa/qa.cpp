#include "qa.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
namespace gams {
namespace {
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
struct ReportLabels {
    const char *code, *title, *heading, *statistics, *entities, *definitions;
    QStringList findings, fields;
};
const ReportLabels& labelsFor(ReportLanguage language) {
    static const ReportLabels labels[] = {
        {"en", "GAMS QA", "BSP QA report", "Statistics", "Entity Browser", "Targetname definitions",
         {"Rule","Severity","Description","Location","Suggestion"}, {"Entity","Class","Key","Value","Reference"}},
        {"zh-CN", "GAMS 检查报告", "BSP 检查报告", "统计数据", "实体浏览器", "目标名称定义",
         {"规则","严重程度","说明","位置","建议"}, {"实体","实体类","字段","值","引用"}},
        {"ru", "Отчёт GAMS", "Отчёт о проверке BSP", "Статистика", "Обозреватель сущностей", "Определения targetname",
         {"Правило","Важность","Описание","Расположение","Рекомендация"}, {"Сущность","Класс","Ключ","Значение","Ссылка"}},
        {"ja", "GAMS 検査レポート", "BSP 検査レポート", "統計", "エンティティブラウザー", "targetname の定義",
         {"ルール","重要度","説明","場所","対処方法"}, {"エンティティ","クラス","キー","値","参照"}},
        {"ko", "GAMS 검사 보고서", "BSP 검사 보고서", "통계", "엔티티 브라우저", "targetname 정의",
         {"규칙","심각도","설명","위치","권장 조치"}, {"엔티티","클래스","키","값","참조"}}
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
    out += QString("</tbody></table><h2>%1</h2><pre>").arg(labels.statistics);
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
Report evaluate(const Result<Bsp>& result) {
    Report r;
    if (!result) {
        const auto& e = result.error();
        r.items.append(
            {e.code, "FATAL", e.message, e.location, "Inspect the first invalid field or recompile the BSP."});
        return r;
    }
    const auto& b = result.value();
    QJsonArray lumps, textures;
    for (int i = 0; i < 15; ++i) {
        const auto& l = b.lumps[i];
        QJsonObject row{{"name", lumpNames[i]}, {"offset", l.offset}, {"bytes", l.length}};
        if (i != 0 && i != 2 && i != 4 && i != 8)
            row["records"] = l.count;
        lumps.append(row);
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
    r.stats = {{"version", b.version},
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
