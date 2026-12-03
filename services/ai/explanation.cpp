#include "explanation.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QSet>

namespace gams::ai {
namespace {
struct Guide {
    QString explanation, nextCheck;
};
Guide guide(const QString& rule) {
    if (rule == "field.origin")
        return {"位置需要三个有效数字，分别表示 X、Y、Z。当前值未通过这个格式检查。",
                "查看原始字段，确认三个坐标均为有限数字；不要根据这个提示猜测安全落点。"};
    if (rule == "field.fgd")
        return {"当前字段与导入的实体说明不完全一致；也可能是说明有歧义或包含未列出的标志位。",
                "核对原始诊断、字段类型及当前使用的 FGD。说明有歧义时先确认规则，勿直接改值。"};
    if (rule == "field.class")
        return {"导入的说明中没有这个实体类，因此字段约束可能不完整。",
                "确认实体类拼写及对应的 FGD；自定义实体还需核对插件说明。"};
    if (rule == "reference.missing")
        return {"这份 MAP 快照里没有找到同名的静态目标。它不证明游戏运行时一定没有目标。",
                "核对引用名与 targetname；若目标由插件或运行时创建，另查对应逻辑。"};
    if (rule == "reference.multiple")
        return {"同一个名称对应多个静态目标。这可能是有意的，不应仅凭此提示删除目标。",
                "查看 References 中可见的候选，确认触发多个目标是否符合设计。"};
    if (rule == "reference.scope")
        return {"相关实体在本次选区之外，当前没有共享它们的身份或字段。",
                "如需检查关联实体，请自行调整选区并重新检查；本次不会自动扩大范围。"};
    if (rule == "reference.outside_impact")
        return {"这个名称的变化可能影响选区外的引用，当前没有显示那些实体的身份。",
                "先检查相关引用，再决定是否修改名称。不要把隐藏关联当作不存在。"};
    if (rule == "asset.invalid")
        return {"资源名称或已提供的索引条目不符合当前检查规则。",
                "核对资源相对名称和索引诊断，再手动刷新 Asset Manager。"};
    if (rule == "asset.missing")
        return {"上一次匹配的资源索引没有找到它。这是快照结果，不代表磁盘当前状态。",
                "核对资源名称与搜索目录，刷新 Asset Manager 后重新检查；不要先删除引用。"};
    if (rule == "asset.conflict")
        return {"资源索引里有多个冲突候选，单凭名称不能确定使用哪一个。",
                "在 Asset Manager 中比较候选及搜索顺序，然后刷新并重新检查。"};
    if (rule == "asset.unverified")
        return {"当前没有足够的新鲜索引证据来确认资源。未验证不等于资源缺失。",
                "为当前草稿刷新 Asset Manager 并重新检查。动态加载仍需另行验证。"};
    return {"这是本地检查器给出的诊断；当前没有该规则的专用解释。",
            "先阅读原始诊断及对应字段。此说明不增加严重度，也不判定玩法是否正确。"};
}
bool keys(const QJsonObject& object, const QStringList& expected) {
    if (object.size() != expected.size())
        return false;
    for (const auto& key : expected)
        if (!object.contains(key))
            return false;
    return true;
}
bool prose(const QJsonValue& value, int limit) {
    if (!value.isString() || value.toString().trimmed().isEmpty() || value.toString().size() > limit)
        return false;
    for (const auto ch : value.toString())
        if (ch.category() == QChar::Other_Control && ch != '\n' && ch != '\t')
            return false;
    return true;
}
Error invalid(const QString& code) { return {code, code, {}}; }
} // namespace
QJsonArray ruleGuidance(const QJsonObject& evidence) {
    QJsonArray result;
    for (const auto& value : evidence.value("findings").toArray()) {
        const auto finding = value.toObject();
        const auto text = guide(finding.value("rule").toString());
        result.append(QJsonObject{{"finding", finding},
                                  {"explanation", text.explanation},
                                  {"nextCheck", text.nextCheck},
                                  {"evidenceKind", "rule_guidance"},
                                  {"producerVersion", "gams-explanation-1"}});
    }
    return result;
}
Result<QJsonObject> explanationContext(const QJsonObject& evidence, const QJsonArray& entities,
                                       const QStringList& findingIds) {
    if (findingIds.isEmpty() || findingIds.size() > 16)
        return invalid("EXPLANATION_SELECTION_LIMIT");
    QSet<QString> requested;
    for (const auto& id : findingIds) {
        if (id.isEmpty() || requested.contains(id))
            return invalid("INVALID_FINDING_SELECTION");
        requested.insert(id);
    }
    QJsonArray findings, fields;
    QSet<QString> emittedFields;
    for (const auto& value : evidence.value("findings").toArray()) {
        const auto finding = value.toObject();
        if (!requested.remove(finding.value("findingId").toString()))
            continue;
        findings.append(finding);
        bool located = false;
        for (const auto& entityValue : entities) {
            const auto entity = entityValue.toObject();
            if (entity.value("entityId") != finding.value("entityId"))
                continue;
            for (const auto& pairValue : entity.value("orderedPairs").toArray()) {
                const auto pair = pairValue.toObject();
                if (pair.value("pairId") != finding.value("pairId"))
                    continue;
                located = true;
                const auto identity =
                    QString::number(entity.value("entityId").toInt()) + ':' + pair.value("pairId").toString();
                if (!emittedFields.contains(identity)) {
                    emittedFields.insert(identity);
                    auto field = pair;
                    field["entityId"] = entity.value("entityId");
                    fields.append(field);
                }
            }
        }
        if (!located)
            return invalid("FINDING_LOCATION_UNAVAILABLE");
    }
    if (!requested.isEmpty())
        return invalid("INVALID_FINDING_SELECTION");
    QJsonObject context{{"findings", findings}, {"fields", fields}};
    for (const auto* name : {"documentId", "revision", "inputHash", "schemaHash", "assetState",
                             "assetSnapshotHash", "assetFingerprint"})
        context[name] = evidence.value(name);
    context["evidenceHash"] =
        QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(context).toJson(QJsonDocument::Compact),
                                                     QCryptographicHash::Sha256)
                                .toHex());
    return context;
}
Result<QJsonObject> validateExplanation(const QJsonObject& context, const QJsonObject& output,
                                        const QJsonObject& provider) {
    if (!keys(output, {"evidenceHash", "items"}) || !output.value("items").isArray() ||
        !output.value("evidenceHash").isString() ||
        output.value("evidenceHash") != context.value("evidenceHash"))
        return invalid("EXPLANATION_EVIDENCE_MISMATCH");
    const auto findings = context.value("findings").toArray(), items = output.value("items").toArray();
    if (items.isEmpty() || items.size() > 16 || items.size() != findings.size())
        return invalid("EXPLANATION_COVERAGE_MISMATCH");
    QHash<QString, QJsonObject> notes;
    for (const auto& value : items) {
        const auto item = value.toObject();
        const auto id = item.value("findingId").toString();
        if (!keys(item, {"findingId", "explanation", "nextCheck"}) || id.isEmpty() || notes.contains(id) ||
            !prose(item.value("explanation"), 1024) || !prose(item.value("nextCheck"), 512))
            return invalid("INVALID_EXPLANATION");
        notes.insert(id, item);
    }
    QJsonArray checked;
    // Host order and exact original finding: the model never supplies severity or location.
    for (const auto& finding : findings) {
        const auto id = finding.toObject().value("findingId").toString();
        if (!notes.contains(id))
            return invalid("UNKNOWN_FINDING");
        const auto item = notes.take(id);
        checked.append(QJsonObject{{"finding", finding},
                                   {"explanation", item.value("explanation")},
                                   {"nextCheck", item.value("nextCheck")},
                                   {"evidenceKind", "ai_hypothesis"}});
    }
    return QJsonObject{{"evidenceHash", context.value("evidenceHash")},
                       {"items", checked},
                       {"provider", provider},
                       {"evidenceKind", "ai_hypothesis"},
                       {"producerVersion", "gams-explanation-1"},
                       {"snapshot", context}};
}
} // namespace gams::ai
