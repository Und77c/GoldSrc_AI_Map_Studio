#include "broker.h"
#include "explanation.h"
#include "repair.h"
#include "repair_history.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams::ai {
namespace {
QByteArray compact(const QJsonObject& obj) { return QJsonDocument(obj).toJson(QJsonDocument::Compact); }
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
int integer(const QJsonValue& v) {
    const double n = v.toDouble(-1);
    return v.isDouble() && n >= 0 && n <= std::numeric_limits<int>::max() && std::floor(n) == n ? int(n) : -1;
}
bool keys(const QJsonObject& obj, const QStringList& required) {
    if (obj.size() != required.size())
        return false;
    for (const auto& key : required)
        if (!obj.contains(key))
            return false;
    return true;
}
QJsonObject success(QJsonObject result) { return {{"result", result}}; }
} // namespace
QJsonObject failure(const QString& code, const QString& message) {
    return {{"error", QJsonObject{{"code", code}, {"message", message.isEmpty() ? code : message}}}};
}
Broker::Broker(MapDraft& draft, const QList<int>& selection, int lifetimeMs, inspector::Inputs inputs)
    : draft_(draft), documentId_(draft.documentId().toString(QUuid::WithoutBraces)), capability_(uuid()),
      beforeHash_(draft.document().sha256()), revision_(draft.revision()), lifetimeMs_(lifetimeMs),
      selection_(selection), inputs_(std::move(inputs)) {
    age_.start();
    problem_ = "Select 1–16 editable entities with at most 128 fields each (32 KiB context).";
    if (selection.isEmpty() || selection.size() > 16 || lifetimeMs <= 0)
        return;
    for (const int id : selection) {
        if (!draft.editable(id) || allowed_.contains(id))
            return;
        allowed_.insert(id);
        const auto& pairs = draft.document().entities()[draft.rowOfEntity(id)].pairs;
        if (pairs.size() > 128)
            return;
        QJsonArray fields;
        for (int row = 0; row < pairs.size(); ++row) {
            const auto key = draft.display(pairs[row].key), value = draft.display(pairs[row].value);
            if (key.size() > 256 || value.size() > 4096)
                return;
            fields.append(QJsonObject{
                {"pairId", QString::number(draft.pairId(id, row))}, {"key", key}, {"value", value}});
        }
        entities_.append(QJsonObject{{"entityId", id}, {"orderedPairs", fields}});
        if (QJsonDocument(entities_).toJson(QJsonDocument::Compact).size() > 32768)
            return;
    }
    auto checked = inspector::inspect(draft, selection, inputs_);
    if (!checked) {
        problem_ = checked.error().message;
        return;
    }
    evidence_ = checked.value();
    for (int i = 0; i < entities_.size(); ++i) {
        auto entity = entities_[i].toObject();
        entity.insert("constraints", evidence_->constraints.value(entity.value("entityId").toInt()));
        entities_[i] = entity;
    }
    if (QJsonDocument(entities_).toJson(QJsonDocument::Compact).size() > 32768)
        return;
    active_ = true;
    problem_.clear();
}
QString Broker::guard() const {
    if (!active_)
        return "PERMISSION_DENIED";
    if (age_.elapsed() >= lifetimeMs_)
        return "EXPIRED";
    if (draft_.documentId().toString(QUuid::WithoutBraces) != documentId_ || draft_.revision() != revision_ ||
        draft_.document().sha256() != beforeHash_)
        return "REVISION_CONFLICT";
    return {};
}
QJsonObject Broker::envelope(const QString& requestId, const QString& method, QJsonObject params) const {
    return {{"apiVersion", "1.0"},
            {"requestId", requestId},
            {"method", method},
            {"documentId", documentId_},
            {"revision", QString::number(revision_)},
            {"capability", capability_},
            {"params", params}};
}
void Broker::revoke() {
    active_ = false;
    proposals_.clear();
    replies_.clear();
}
QJsonObject Broker::dispatch(const QJsonObject& request) {
    const auto id = request.value("requestId").toString();
    auto reply = [&](QJsonObject obj) {
        obj.insert("requestId", id);
        return obj;
    };
    if (compact(request).size() > 65536)
        return reply(failure("LIMIT_EXCEEDED"));
    if (!keys(request,
              {"apiVersion", "requestId", "method", "documentId", "revision", "capability", "params"}) ||
        request.value("apiVersion") != "1.0" || id.isEmpty() || id.size() > 64 ||
        !request.value("method").isString() || !request.value("params").isObject())
        return reply(failure("INVALID_PARAMS"));
    if (request.value("capability") != capability_ || request.value("documentId") != documentId_)
        return reply(failure("PERMISSION_DENIED"));
    const auto error = guard();
    if (!error.isEmpty())
        return reply(failure(error));
    if (request.value("revision") != QString::number(revision_))
        return reply(failure("REVISION_CONFLICT"));
    const auto bytes = compact(request);
    if (replies_.contains(id)) {
        const auto& cached = replies_[id];
        return cached.request == bytes ? cached.response : reply(failure("REQUEST_ID_REUSED"));
    }
    if (replies_.size() >= 64)
        return reply(failure("LIMIT_EXCEEDED"));
    auto result = reply(execute(request.value("method").toString(), request.value("params").toObject()));
    if (compact(result).size() > 65536)
        result = reply(failure("LIMIT_EXCEEDED"));
    replies_.insert(id, {bytes, result});
    return result;
}
QJsonObject Broker::execute(const QString& method, const QJsonObject& params) {
    if (method == "entity.references" || method == "qa.list" || method == "asset.lookup") {
        const auto required = method == "entity.references"
                                  ? QStringList{"entityId", "direction", "cursor", "limit"}
                              : method == "asset.lookup" ? QStringList{"name", "cursor", "limit"}
                                                         : QStringList{"cursor", "limit"};
        if (!keys(params, required))
            return failure("INVALID_PARAMS");
        const int cursor = integer(params.value("cursor")), limit = integer(params.value("limit"));
        if (cursor < 0 || limit < 1 || limit > 16)
            return failure("INVALID_PARAMS");
        QJsonArray filtered;
        if (method == "qa.list")
            filtered = evidence_->findings;
        else if (method == "entity.references") {
            const int id = integer(params.value("entityId"));
            if (!allowed_.contains(id))
                return failure("PERMISSION_DENIED");
            const auto direction = params.value("direction").toString();
            if (direction != "incoming" && direction != "outgoing" && direction != "both")
                return failure("INVALID_PARAMS");
            for (const auto& item : evidence_->references) {
                const auto row = item.toObject();
                if (row.value("entityId").toInt() == id &&
                    (direction == "both" || row.value("direction") == direction))
                    filtered.append(row);
            }
        } else {
            const auto name = params.value("name").toString();
            if (!params.value("name").isString() || !inspector::safeName(name))
                return failure("INVALID_PARAMS");
            for (const auto& item : evidence_->resources)
                if (inspector::normalizedName(item.toObject().value("name").toString()) ==
                    inspector::normalizedName(name))
                    filtered.append(item);
            if (filtered.isEmpty())
                return failure("PERMISSION_DENIED", "Asset name is not in the authorized selection.");
        }
        if (cursor > filtered.size())
            return failure("INVALID_PARAMS");
        const int end = std::min(cursor + limit, int(filtered.size()));
        QJsonArray page;
        for (int i = cursor; i < end; ++i)
            page.append(filtered[i]);
        return success({{"items", page},
                        {"nextCursor", end},
                        {"truncated", end < filtered.size()},
                        {"revision", QString::number(revision_)},
                        {"inputHash", beforeHash_},
                        {"schemaHash", evidence_->schemaHash},
                        {"assetFingerprint", evidence_->assetFingerprint},
                        {"assetState", evidence_->assetState},
                        {"producerVersion", "gams-inspector-1"},
                        {"evidenceKind", "deterministic"}});
    }
    if (method == "map.describe") {
        if (!params.isEmpty())
            return failure("INVALID_PARAMS");
        return success({{"documentId", documentId_},
                        {"revision", QString::number(revision_)},
                        {"scope", "selected entities only"},
                        {"entityCount", allowed_.size()},
                        {"operations", QJsonArray{"SetValue"}}});
    }
    if (method == "entity.list") {
        if (!keys(params, {"cursor", "limit"}))
            return failure("INVALID_PARAMS");
        const int cursor = integer(params.value("cursor")), limit = integer(params.value("limit"));
        if (cursor < 0 || cursor > entities_.size() || limit < 1 || limit > 16)
            return failure("INVALID_PARAMS");
        QJsonArray page;
        const int end = std::min(cursor + limit, int(entities_.size()));
        for (int i = cursor; i < end; ++i)
            page.append(QJsonObject{{"entityId", entities_[i].toObject().value("entityId")}});
        return success({{"entities", page},
                        {"nextCursor", end},
                        {"truncated", end < entities_.size()},
                        {"revision", QString::number(revision_)}});
    }
    if (method == "entity.get") {
        if (!keys(params, {"entityId"}))
            return failure("INVALID_PARAMS");
        const int id = integer(params.value("entityId"));
        if (!allowed_.contains(id))
            return failure("PERMISSION_DENIED");
        for (const auto& entity : entities_)
            if (entity.toObject().value("entityId").toInt() == id)
                return success(entity.toObject());
    }
    if (method == "map.diff" || method == "map.discard") {
        if (!keys(params, {"proposalId"}) || !params.value("proposalId").isString())
            return failure("INVALID_PARAMS");
        const auto id = params.value("proposalId").toString();
        if (!proposals_.contains(id) || proposals_[id].consumed)
            return failure("PROPOSAL_UNAVAILABLE");
        if (method == "map.diff")
            return success(proposals_[id].view);
        proposals_[id].consumed = true;
        return success({{"discarded", true}});
    }
    if (method != "map.propose")
        return failure("PERMISSION_DENIED",
                       "Unsupported tool. Providers cannot commit, run commands or read files.");
    if (!keys(params, {"baseRevision", "reason", "ops"}) ||
        params.value("baseRevision") != QString::number(revision_) || !params.value("reason").isString() ||
        params.value("reason").toString().size() > 512 || !params.value("ops").isArray())
        return failure("INVALID_PARAMS");
    const auto ops = params.value("ops").toArray();
    if (ops.isEmpty() || ops.size() > 64 || proposals_.size() >= 8)
        return failure("LIMIT_EXCEEDED");
    if (!repairTarget_.isEmpty() && ops.size() != 1)
        return failure("REPAIR_SCOPE_VIOLATION");
    const auto batchFields = repairBatch_.value("fields").toArray();
    if (!repairBatch_.isEmpty() && ops.size() != batchFields.size())
        return failure("REPAIR_SCOPE_VIOLATION");
    QSet<QString> batchSeen;
    QList<PairEdit> edits;
    QJsonArray diff;
    for (const auto& value : ops) {
        if (!value.isObject())
            return failure("INVALID_OP");
        const auto op = value.toObject();
        if (!repairBatch_.isEmpty()) {
            QString fieldId;
            for (const auto& fieldValue : batchFields) {
                const auto field = fieldValue.toObject();
                if (op.value("entityId") == field.value("entityId") &&
                    op.value("pairId") == field.value("pairId"))
                    fieldId = field.value("fieldId").toString();
            }
            if (fieldId.isEmpty() || batchSeen.contains(fieldId))
                return failure("REPAIR_SCOPE_VIOLATION");
            batchSeen.insert(fieldId);
        }
        if (!repairTarget_.isEmpty()) {
            const auto target = repairTarget_.value("finding").toObject();
            if (op.value("entityId") != target.value("entityId") ||
                op.value("pairId") != target.value("pairId"))
                return failure("REPAIR_SCOPE_VIOLATION");
        }
        if (!keys(op, {"op", "entityId", "pairId", "expected", "value"}) || op.value("op") != "SetValue" ||
            !op.value("pairId").isString() || !op.value("expected").isString() ||
            !op.value("value").isString() || op.value("value").toString().size() > 4096)
            return failure("INVALID_OP");
        const int id = integer(op.value("entityId"));
        if (!allowed_.contains(id))
            return failure("PERMISSION_DENIED");
        bool parsed = false;
        const auto pairId = op.value("pairId").toString().toULongLong(&parsed);
        if (!parsed || !pairId || QString::number(pairId) != op.value("pairId").toString())
            return failure("INVALID_OP");
        const auto& pairs = draft_.document().entities()[draft_.rowOfEntity(id)].pairs;
        int row = 0;
        while (row < pairs.size() && draft_.pairId(id, row) != pairId)
            ++row;
        if (row == pairs.size() || draft_.display(pairs[row].value) != op.value("expected").toString())
            return failure("PRECONDITION_FAILED");
        const auto key = draft_.display(pairs[row].key);
        edits.append({PairAction::Set, id, pairId, key, op.value("value").toString()});
        diff.append(QJsonObject{{"entityId", id},
                                {"pairId", QString::number(pairId)},
                                {"key", key},
                                {"before", draft_.display(pairs[row].value)},
                                {"after", op.value("value")}});
    }
    const auto preview = draft_.preview(revision_, edits);
    if (!preview)
        return failure("INVALID_OP", preview.error().message);
    if (preview.value().sha256() == beforeHash_)
        return failure("NO_CHANGE");
    auto evaluated = inspector::inspect(draft_, selection_, inputs_, &preview.value());
    if (!evaluated)
        return failure(evaluated.error().code, evaluated.error().message);
    const auto introduced = inspector::introducedErrors(*evidence_, evaluated.value());
    if (!introduced.isEmpty()) {
        auto result = failure("SEMANTIC_REJECTED", "The proposal introduces invalid typed field values.");
        auto detail = result.value("error").toObject();
        detail.insert("findings", introduced);
        result["error"] = detail;
        return result;
    }
    if (!repairTarget_.isEmpty()) {
        const auto target = repairTarget_.value("finding").toObject();
        for (const auto& value : evaluated.value().findings) {
            const auto finding = value.toObject();
            if (finding.value("entityId") == target.value("entityId") &&
                finding.value("pairId") == target.value("pairId") &&
                finding.value("rule") == target.value("rule"))
                return failure("REPAIR_NOT_RESOLVED", "The selected rule is still reported for this field.");
        }
    }
    for (const auto& targetValue : repairBatch_.value("findings").toArray()) {
        const auto target = targetValue.toObject();
        for (const auto& value : evaluated.value().findings) {
            const auto finding = value.toObject();
            if (finding.value("entityId") == target.value("entityId") &&
                finding.value("pairId") == target.value("pairId") &&
                finding.value("rule") == target.value("rule"))
                return failure("REPAIR_NOT_RESOLVED",
                               "At least one selected rule is still reported; no batch proposed.");
        }
    }
    QJsonArray referenceChanges;
    for (const auto& afterValue : evaluated.value().references) {
        const auto after = afterValue.toObject();
        QJsonObject before;
        for (const auto& beforeValue : evidence_->references) {
            const auto row = beforeValue.toObject();
            if (row.value("entityId") == after.value("entityId") &&
                row.value("pairId") == after.value("pairId") &&
                row.value("direction") == after.value("direction")) {
                before = row;
                break;
            }
        }
        if (before != after)
            referenceChanges.append(QJsonObject{{"entityId", after.value("entityId")},
                                                {"pairId", after.value("pairId")},
                                                {"before", before},
                                                {"after", after}});
    }
    for (const auto& beforeValue : evidence_->references) {
        const auto before = beforeValue.toObject();
        bool present = false;
        for (const auto& afterValue : evaluated.value().references) {
            const auto after = afterValue.toObject();
            if (before.value("entityId") == after.value("entityId") &&
                before.value("pairId") == after.value("pairId") &&
                before.value("direction") == after.value("direction")) {
                present = true;
                break;
            }
        }
        if (!present)
            referenceChanges.append(QJsonObject{{"entityId", before.value("entityId")},
                                                {"pairId", before.value("pairId")},
                                                {"before", before},
                                                {"after", QJsonObject{}}});
    }
    QJsonObject semantic{{"before", evidence_->findings},
                         {"after", evaluated.value().findings},
                         {"referenceChanges", referenceChanges},
                         {"schemaHash", evaluated.value().schemaHash},
                         {"assetState", evaluated.value().assetState},
                         {"assetSnapshotHash", evaluated.value().assetSnapshotHash},
                         {"assetFingerprint", evaluated.value().assetFingerprint},
                         {"acknowledgementRequired", inspector::warnings(evaluated.value()) > 0}};
    const auto id = uuid();
    QJsonObject view{{"proposalId", id},
                     {"documentId", documentId_},
                     {"baseRevision", QString::number(revision_)},
                     {"reason", params.value("reason")},
                     {"diff", diff},
                     {"beforeHash", beforeHash_},
                     {"afterHash", preview.value().sha256()},
                     {"evidenceKind", provider_.value("endpoint").toString().startsWith("https://")
                                          ? "https_api_proposal"
                                      : !provider_.isEmpty()     ? "local_model_proposal"
                                      : !repairBatch_.isEmpty()  ? "manual_batch_repair_proposal"
                                      : !repairTarget_.isEmpty() ? "manual_repair_proposal"
                                                                 : "offline_simulation"},
                     {"provider", provider_},
                     {"warning", "Typed fields and static references checked; asset evidence is a frozen "
                                 "snapshot. Gameplay is unverified."},
                     {"semantic", semantic}};
    if (!repairTarget_.isEmpty())
        view.insert("repairTarget", repairTarget_);
    if (!repairBatch_.isEmpty())
        view.insert("repairBatch", repairBatch_);
    const auto digest =
        QString::fromLatin1(QCryptographicHash::hash(compact(view), QCryptographicHash::Sha256).toHex());
    view.insert("diffDigest", digest);
    if (compact(view).size() > 60000)
        return failure("LIMIT_EXCEEDED");
    proposals_.insert(id, {view, edits, preview.value().sha256(), false});
    return success(view);
}
bool Broker::bindModelProvider(const QString& endpoint, const QString& model, const QString& requestHash) {
    if (!guard().isEmpty() || !provider_.isEmpty() || !proposals_.isEmpty())
        return false;
    provider_ = {{"endpoint", endpoint}, {"model", model}, {"requestHash", requestHash}};
    return true;
}
bool Broker::bindRepairTarget(const QString& findingId, const QString& evidenceHash) {
    if (!guard().isEmpty() || !proposals_.isEmpty() || !repairBatch_.isEmpty())
        return false;
    const auto context = explanationContext(sharedEvidence(), entities_, {findingId});
    if (!context || context.value().value("evidenceHash") != evidenceHash)
        return false;
    const QJsonObject target{
        {"finding", context.value().value("findings").toArray()[0]},
        {"evidenceHash", evidenceHash},
        {"scope", "single diagnosed field"},
        {"successCriterion", "Selected rule absent in candidate snapshot; gameplay unverified"}};
    if (!repairTarget_.isEmpty() && repairTarget_ != target)
        return false;
    repairTarget_ = target;
    return true;
}
bool Broker::bindRepairBatch(const QJsonObject& context) {
    if (!guard().isEmpty() || !proposals_.isEmpty() || !repairTarget_.isEmpty())
        return false;
    QStringList ids;
    for (const auto& finding : context.value("findings").toArray())
        ids.append(finding.toObject().value("findingId").toString());
    const auto frozen = repairBatchContext(sharedEvidence(), entities_, ids);
    if (!frozen || frozen.value() != context || (!repairBatch_.isEmpty() && repairBatch_ != context))
        return false;
    repairBatch_ = context;
    return true;
}
QJsonObject Broker::proposal(const QString& id) const {
    const auto error = guard();
    if (!error.isEmpty())
        return failure(error);
    const auto it = proposals_.constFind(id);
    return it == proposals_.cend() || it->consumed ? failure("PROPOSAL_UNAVAILABLE") : success(it->view);
}
QJsonObject Broker::commitReviewed(const QString& id, const QString& digest, bool acknowledgeWarnings) {
    const auto error = guard();
    if (!error.isEmpty())
        return failure(error);
    auto it = proposals_.find(id);
    if (it == proposals_.end() || it->consumed)
        return failure("PROPOSAL_UNAVAILABLE");
    if (it->view.value("diffDigest") != digest)
        return failure("PRECONDITION_FAILED");
    if (it->view.value("semantic").toObject().value("acknowledgementRequired").toBool() && !acknowledgeWarnings)
        return failure("WARNING_ACKNOWLEDGEMENT_REQUIRED");
    const auto preview = draft_.preview(revision_, it->edits);
    if (!preview || preview.value().sha256() != it->afterHash)
        return failure("PRECONDITION_FAILED");
    const auto result = draft_.apply(revision_, it->edits);
    if (!result)
        return failure("INVALID_OP", result.error().message);
    it->consumed = true;
    QJsonObject committed{{"transactionId", uuid()}, {"revision", QString::number(draft_.revision())}};
    if (!repairBatch_.isEmpty() || !repairTarget_.isEmpty()) {
        // Recheck the committed revision. Asset snapshots may now be stale; never reuse candidate claims.
        const auto check = inspector::inspect(draft_, selection_, inputs_);
        QJsonObject post{{"status", check ? "Checked" : "Unavailable"},
                         {"revision", QString::number(draft_.revision())},
                         {"inputHash", draft_.document().sha256()}};
        if (check) {
            post["evidence"] = check.value().json();
            QJsonArray targets;
            const auto originalTargets = repairBatch_.isEmpty()
                ? QJsonArray{repairTarget_.value("finding")} : repairBatch_.value("findings").toArray();
            for (const auto& targetValue : originalTargets) {
                auto target = targetValue.toObject();
                bool reported = false;
                for (const auto& value : check.value().findings) {
                    const auto finding = value.toObject();
                    if (finding.value("entityId") == target.value("entityId") &&
                        finding.value("pairId") == target.value("pairId") &&
                        finding.value("rule") == target.value("rule"))
                        reported = true;
                }
                target["postStatus"] = reported ? "StillReported" : "NotReported";
                targets.append(target);
            }
            post["targets"] = targets;
        } else
            post["errorCode"] = check.error().code;
        committed["postCheck"] = post;
        committed["repairRecord"] = makeRepairRecord(it->view, committed, acknowledgeWarnings);
    }
    return success(committed);
}
} // namespace gams::ai
