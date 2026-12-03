#include "point_plan.h"
#include "core/map_core/entity_index.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace gams::ai {
namespace {
Error fail(const QString& code, const QString& message) { return {code, message, "Point plan"}; }
bool keys(const QJsonObject& object, const QStringList& expected) {
    if (object.size() != expected.size())
        return false;
    for (const auto& key : expected)
        if (!object.contains(key))
            return false;
    return true;
}
QString digest(const QJsonObject& object) {
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),
                                                        QCryptographicHash::Sha256)
                                   .toHex());
}
bool identifier(const QString& value) {
    static const QRegularExpression pattern(R"(\A[A-Za-z_][A-Za-z0-9_]{0,31}\z)");
    return pattern.match(value).hasMatch();
}
} // namespace
PointPlan::PointPlan(MapDraft& draft, inspector::Inputs inputs, int lifetimeMs)
    : draft_(draft), inputs_(std::move(inputs)), documentId_(draft.documentId()), revision_(draft.revision()),
      beforeHash_(draft.document().sha256()), lifetimeMs_(lifetimeMs) {
    age_.start();
}
QString PointPlan::guard() const {
    if (!active_)
        return "PERMISSION_DENIED";
    if (age_.elapsed() >= lifetimeMs_)
        return "EXPIRED";
    if (draft_.documentId() != documentId_ || draft_.revision() != revision_ ||
        draft_.document().sha256() != beforeHash_)
        return "REVISION_CONFLICT";
    return {};
}
QStringList PointPlan::pointClasses() const {
    QSet<QString> names{"info_target", "info_teleport_destination"};
    for (auto it = inputs_.catalog.classes().cbegin(); it != inputs_.catalog.classes().cend(); ++it) {
        if (it->kind == "pointclass")
            names.insert(it.key());
        else
            names.remove(it.key());
    }
    auto result = names.values();
    result.sort();
    return result;
}
Result<QJsonObject> PointPlan::propose(const QJsonObject& plan) {
    const auto problem = guard();
    if (!problem.isEmpty())
        return fail(problem, "Reopen the point plan for the current draft.");
    if (!view_.isEmpty())
        return fail("PROPOSAL_EXISTS", "This immutable plan is already ready for review.");
    if (!modelContext_.isEmpty() && plan.value("prefix") != modelContext_.value("prefix"))
        return fail("POINT_SCOPE_VIOLATION", "The authorized name prefix cannot change.");
    if (QJsonDocument(plan).toJson(QJsonDocument::Compact).size() > 32768 ||
        draft_.document().originalBytes().size() > 16 * 1024 * 1024 ||
        draft_.document().entities().size() > 9992)
        return fail("LIMIT_EXCEEDED", "Plan or document exceeds the bounded preview budget.");
    if (!keys(plan, {"prefix", "reason", "entities"}) || !plan.value("prefix").isString() ||
        !identifier(plan.value("prefix").toString()) || !plan.value("reason").isString() ||
        plan.value("reason").toString().trimmed().isEmpty() || plan.value("reason").toString().size() > 512 ||
        !plan.value("entities").isArray())
        return fail("INVALID_PLAN", "Use a short name prefix, reason and explicit entity list.");
    const auto entities = plan.value("entities").toArray();
    if (entities.isEmpty() || entities.size() > 8)
        return fail("LIMIT_EXCEEDED", "Select 1–8 point entities.");
    QHash<QString, QString> names;
    QSet<QString> reserved;
    // Also reserve unresolved references: adding a definition must not silently attach existing entities.
    for (int row = 0; row < draft_.document().entities().size(); ++row) {
        const int entityId = draft_.entityIdAt(row);
        const auto cls = draft_.firstValue(entityId, "classname");
        for (const auto& pair : draft_.document().entities()[row].pairs) {
            const auto key = draft_.display(pair.key), value = draft_.display(pair.value);
            if (EntityIndex::role(key, value, inputs_.catalog.field(cls, key)) != EntityIndex::None)
                reserved.insert(value.toCaseFolded());
        }
    }
    for (const auto& value : entities) {
        const auto entity = value.toObject();
        const auto local = entity.value("localId").toString();
        if (!keys(entity, {"localId", "fields", "links"}) || !identifier(local) || names.contains(local) ||
            !entity.value("fields").isArray() || !entity.value("links").isArray())
            return fail("INVALID_ENTITY", "Entities require unique local IDs, fields and explicit links.");
        const auto name = plan.value("prefix").toString() + '_' + local;
        if (reserved.contains(name.toCaseFolded()))
            return fail("NAME_CONFLICT",
                        "A generated name is already used by a definition or reference. Change the prefix.");
        reserved.insert(name.toCaseFolded());
        names.insert(local, name);
    }
    QList<PointFields> points;
    const auto classes = pointClasses();
    for (const auto& value : entities) {
        const auto entity = value.toObject();
        const auto fields = entity.value("fields").toArray(), links = entity.value("links").toArray();
        if (fields.size() < 2 || fields.size() + links.size() + 1 > 32 || links.size() > 3)
            return fail("LIMIT_EXCEEDED", "Each point needs classname/origin and at most 32 final fields.");
        QMap<QString, QString> declared;
        PointFields result;
        for (const auto& item : fields) {
            const auto field = item.toObject();
            const auto key = field.value("key").toString(), text = field.value("value").toString();
            if (!keys(field, {"key", "value"}) || !field.value("value").isString() || key.isEmpty() ||
                key != key.toLower() || key.size() > 256 || text.size() > 4096 || declared.contains(key))
                return fail("INVALID_FIELD", "Use unique lowercase field keys and bounded string values.");
            declared.insert(key, text);
            result.append({key, text});
        }
        const auto cls = declared.value("classname");
        if (!classes.contains(cls) || !declared.contains("origin"))
            return fail("UNSUPPORTED_CLASS",
                        "Use a supported point class with an explicit origin; brush classes are unavailable.");
        for (const auto& [key, text] : result) {
            const auto* field = inputs_.catalog.field(cls, key);
            if (EntityIndex::role(key, "x", field) != EntityIndex::None || key == "targetname")
                return fail("RAW_REFERENCE", "Use local links; names are generated by the host.");
            if (key != "classname" && key != "origin" && key != "angles" && !field)
                return fail("UNKNOWN_FIELD", "Additional fields require an imported FGD declaration.");
            if (key == "origin" || key == "angles") {
                FgdField vector;
                vector.key = key;
                vector.type = "vector";
                if (!vector.hint(text).isEmpty())
                    return fail("INVALID_VECTOR", "Positions and angles need three finite numbers.");
            }
        }
        result.append({"targetname", names.value(entity.value("localId").toString())});
        QSet<QString> linked;
        for (const auto& item : links) {
            const auto link = item.toObject();
            const auto key = link.value("key").toString(), to = link.value("to").toString();
            if (!keys(link, {"key", "to"}) || !QStringList{"target", "master", "killtarget"}.contains(key) ||
                !names.contains(to) || linked.contains(key) || declared.contains(key))
                return fail("INVALID_LINK",
                            "Links must uniquely name target/master/killtarget and a local entity.");
            linked.insert(key);
            result.append({key, names.value(to)});
        }
        points.append(result);
    }
    const auto preview = draft_.previewPoints(revision_, points);
    if (!preview)
        return preview.error();
    const auto& candidate = *preview.value();
    QList<int> added;
    QJsonArray changes;
    for (int n = 0; n < points.size(); ++n) {
        const int row = int(draft_.document().entities().size()) + n, id = candidate.entityIdAt(row);
        added.append(id);
        QJsonArray fields;
        for (int f = 0; f < points[n].size(); ++f)
            fields.append(QJsonObject{{"pairId", QString::number(candidate.pairId(id, f))},
                                      {"key", points[n][f].first},
                                      {"before", QJsonValue::Null},
                                      {"after", points[n][f].second}});
        changes.append(QJsonObject{
            {"localId", entities[n].toObject().value("localId")}, {"entityId", id}, {"fields", fields}});
    }
    const auto checks = inspector::inspect(candidate, added, inputs_);
    if (!checks)
        return checks.error();
    for (const auto& finding : checks.value().findings)
        if (finding.toObject().value("severity") == "ERROR")
            return fail("SEMANTIC_REJECTED",
                        "The new entities contain invalid typed fields. No part of the batch was added.");
    QJsonObject view{{"proposalId", QUuid::createUuid().toString(QUuid::WithoutBraces)},
                     {"documentId", documentId_.toString(QUuid::WithoutBraces)},
                     {"baseRevision", QString::number(revision_)},
                     {"beforeHash", beforeHash_},
                     {"afterHash", candidate.document().sha256()},
                     {"reason", plan.value("reason")},
                     {"evidenceKind", provider_.isEmpty() ? "manual_point_plan" : "local_model_point_plan"},
                     {"provider", provider_},
                     {"modelContextHash", modelContext_.value("contextHash")},
                     {"entities", changes},
                     {"candidateChecks", checks.value().json()},
                     {"acknowledgementRequired", true},
                     {"warning", "Only point structure and static references are checked. "
                                 "Existing entities are unchanged; new references may have gameplay effects. "
                                 "Assets, collision and gameplay are unverified."}};
    view["diffDigest"] = digest(view);
    if (QJsonDocument(view).toJson(QJsonDocument::Compact).size() > 131072)
        return fail("LIMIT_EXCEEDED", "Point review exceeds the 128 KiB budget.");
    points_ = points;
    view_ = view;
    return view_;
}
Result<QJsonObject> PointPlan::commitReviewed(const QString& proposalId, const QString& hash,
                                              bool acknowledged) {
    const auto problem = guard();
    if (!problem.isEmpty())
        return fail(problem, "The reviewed draft is no longer available. Reopen the plan.");
    if (view_.isEmpty() || view_.value("proposalId") != proposalId || view_.value("diffDigest") != hash)
        return fail("PRECONDITION_FAILED", "Review the exact host-generated point proposal.");
    if (!acknowledged)
        return fail("WARNING_ACKNOWLEDGEMENT_REQUIRED",
                    "Acknowledge the unverified resource and gameplay behavior.");
    const auto preview = draft_.previewPoints(revision_, points_);
    if (!preview || preview.value()->document().sha256() != view_.value("afterHash"))
        return fail("PRECONDITION_FAILED", "The candidate no longer matches the reviewed bytes.");
    const auto created = draft_.createPoints(revision_, points_);
    if (!created)
        return created.error();
    active_ = false;
    QJsonArray ids;
    for (int id : created.value())
        ids.append(id);
    const auto checks = inspector::inspect(draft_, created.value(), inputs_);
    QJsonObject post{{"status", checks ? "Checked" : "Unavailable"},
                     {"revision", QString::number(draft_.revision())},
                     {"inputHash", draft_.document().sha256()}};
    if (checks)
        post["evidence"] = checks.value().json();
    else
        post["errorCode"] = checks.error().code;
    return QJsonObject{
        {"entityIds", ids}, {"revision", QString::number(draft_.revision())}, {"postCheck", post}};
}
Result<QJsonObject> PointPlan::modelContext(const QString& prefix) const {
    const auto problem = guard();
    if (!problem.isEmpty())
        return fail(problem, "Reopen the plan for the current draft.");
    if (!identifier(prefix))
        return fail("INVALID_PREFIX", "Choose a short ASCII name prefix.");
    if (!view_.isEmpty())
        return fail("PROPOSAL_EXISTS", "This session already contains a proposal.");
    const auto classes = pointClasses();
    if (classes.isEmpty() || classes.size() > 128)
        return fail("LIMIT_EXCEEDED",
                    "Model context allows at most 128 point classes. Manual input remains available.");
    QJsonArray schemas;
    for (const auto& cls : classes) {
        QJsonArray fields;
        const auto definition = inputs_.catalog.classes().constFind(cls);
        if (definition != inputs_.catalog.classes().cend()) {
            if (definition->fields.size() > 128)
                return fail("LIMIT_EXCEEDED", "FGD field context is too large.");
            for (auto it = definition->fields.cbegin(); it != definition->fields.cend(); ++it) {
                if (it.key() == "classname" || it.key() == "origin" || it.key() == "angles" ||
                    EntityIndex::role(it.key(), "x", &it.value()) != EntityIndex::None)
                    continue;
                if (it.key().size() > 256 || it->type.size() > 128 || it->options.size() > 128)
                    return fail("LIMIT_EXCEEDED", "FGD constraint context is too large.");
                QJsonArray options;
                for (const auto& option : it->options) {
                    if (option.value.size() > 256)
                        return fail("LIMIT_EXCEEDED", "FGD option exceeds context budget.");
                    options.append(option.value);
                }
                fields.append(QJsonObject{
                    {"key", it.key()}, {"type", it->type}, {"ambiguous", it->ambiguous}, {"choices", options}});
            }
        }
        schemas.append(QJsonObject{{"classname", cls}, {"additionalFields", fields}});
        if (QJsonDocument(schemas).toJson(QJsonDocument::Compact).size() > 28672)
            return fail("LIMIT_EXCEEDED",
                        "Reduce the FGD context before sharing; manual input remains available.");
    }
    QJsonObject context{
        {"workflow", "point_plan_model_v1"},
        {"documentId", documentId_.toString(QUuid::WithoutBraces)},
        {"revision", QString::number(revision_)},
        {"inputHash", beforeHash_},
        {"prefix", prefix},
        {"classes", schemas},
        {"commonFields", QJsonArray{"classname", "origin", "angles"}},
        {"linkKeys", QJsonArray{"target", "master", "killtarget"}},
        {"maxEntities", 8},
        {"maxFieldsPerEntity", 32},
        {"maxPlanBytes", 32768},
        {"scope",
         "New point entities only. No existing entity values, occupied names, assets or geometry are shared. "
         "Origin and angles require three finite numbers. Host will reject occupied names and invalid "
         "fields."}};
    context["contextHash"] = digest(context);
    return context;
}
bool PointPlan::bindModelContext(const QJsonObject& context, const QString& endpoint, const QString& model,
                                 const QString& requestHash) {
    const auto frozen = modelContext(context.value("prefix").toString());
    if (!frozen || frozen.value() != context || !provider_.isEmpty() || !view_.isEmpty())
        return false;
    modelContext_ = context;
    provider_ = {{"endpoint", endpoint}, {"model", model}, {"requestHash", requestHash}};
    return true;
}
Result<QJsonObject> PointPlan::proposeModel(const QJsonObject& context, const QJsonObject& response) {
    const auto problem = guard();
    if (!problem.isEmpty())
        return fail(problem, "The authorized draft changed or expired.");
    if (provider_.isEmpty() || context != modelContext_)
        return fail("POINT_SCOPE_VIOLATION", "No matching model context is authorized.");
    if (!keys(response, {"contextHash", "reason", "entities"}) ||
        response.value("contextHash") != context.value("contextHash"))
        return fail("POINT_CONTEXT_MISMATCH", "Model output must reference the exact shared context.");
    return propose({{"prefix", context.value("prefix")},
                    {"reason", response.value("reason")},
                    {"entities", response.value("entities")}});
}
void PointPlan::revoke() {
    active_ = false;
    points_.clear();
    view_ = {};
}
} // namespace gams::ai
