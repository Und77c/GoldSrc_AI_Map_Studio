#include "inspector.h"
#include "core/map_core/entity_index.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>

namespace gams::inspector {
namespace {
QString digest(const QByteArray& bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
QString hashOnly(const QString& text) {
    static const QRegularExpression sha("^[0-9a-fA-F]{64}$");
    return sha.match(text).hasMatch() ? text.toLower() : QString();
}
Error limit() {
    return {"LIMIT_EXCEEDED", "Inspector budget exceeded; narrow the selection or document.", "Inspector"};
}
struct Location {
    int entity, row;
};
QString signature(const QJsonObject& issue) {
    return issue.value("rule").toString() + ':' + QString::number(issue.value("entityId").toInt()) + ':' +
           issue.value("pairId").toString() + ':' + issue.value("valueHash").toString();
}
} // namespace
QString normalizedName(QString name) { return QDir::cleanPath(name.replace('\\', '/')).toCaseFolded(); }
bool safeName(QString name) {
    name.replace('\\', '/');
    return !name.isEmpty() && name.size() <= 4096 && !name.startsWith('/') && !name.contains(':') &&
           !name.contains(QChar(0)) && !name.split('/').contains("..");
}
bool assetField(const QString& cls, const QString& key, const FgdCatalog& fgd) {
    const auto* field = fgd.field(cls, key);
    return key.compare("model", Qt::CaseInsensitive) == 0 ||
           ((cls == "env_beam" || cls == "env_laser") && key == "texture") ||
           (cls == "env_shooter" && key == "shootmodel") ||
           (field && !field->ambiguous && (field->type == "studio" || field->type == "sprite"));
}
QJsonObject Evidence::json() const {
    return {{"producerVersion", "gams-inspector-1"},
            {"evidenceKind", "deterministic"},
            {"documentId", documentId},
            {"revision", revision},
            {"inputHash", inputHash},
            {"schemaHash", schemaHash},
            {"assetState", assetState},
            {"assetSnapshotHash", assetSnapshotHash},
            {"assetFingerprint", assetFingerprint},
            {"scope", "Selected fields; related unselected identities are hidden. Frozen asset evidence, not "
                      "live validation."},
            {"findings", findings},
            {"references", references},
            {"assets", resources}};
}
Result<Evidence> inspect(const MapDraft& base, const QList<int>& selection, const Inputs& inputs,
                         const MapDocument* candidate) {
    const auto& doc = candidate ? *candidate : base.document();
    if (doc.originalBytes().size() > 16 * 1024 * 1024 || doc.entities().size() > 10000 || selection.isEmpty() ||
        selection.size() > 16)
        return limit();
    if (doc.entities().size() != base.document().entities().size())
        return Error{"INVALID_PARAMS", "Candidate structure changed.", "Inspector"};
    QSet<int> allowed;
    for (int id : selection) {
        if (base.rowOfEntity(id) < 0 || allowed.contains(id))
            return Error{"INVALID_PARAMS", "Invalid selection.", "Inspector"};
        allowed.insert(id);
    }
    const bool utf8 = doc.originalBytes().isValidUtf8();
    auto text = [&](MapSpan span) {
        return utf8 ? QString::fromUtf8(doc.view(span)) : QString::fromLatin1(doc.view(span));
    };
    auto classname = [&](int row) {
        for (const auto& pair : doc.entities()[row].pairs)
            if (text(pair.key) == "classname")
                return text(pair.value);
        return QString();
    };
    Evidence out;
    out.documentId = base.documentId().toString(QUuid::WithoutBraces);
    out.revision = QString::number(base.revision());
    out.inputHash = doc.sha256();
    QHash<QString, QList<Location>> definitions, uses;
    int total = 0;
    for (int entity = 0; entity < doc.entities().size(); ++entity) {
        const auto& pairs = doc.entities()[entity].pairs;
        if (pairs.size() != base.document().entities()[entity].pairs.size())
            return Error{"INVALID_PARAMS", "Candidate fields changed.", "Inspector"};
        if ((total += int(pairs.size())) > 50000)
            return limit();
        const auto cls = classname(entity);
        for (int row = 0; row < pairs.size(); ++row) {
            const auto key = text(pairs[row].key), value = text(pairs[row].value);
            const auto role = EntityIndex::role(key, value, inputs.catalog.field(cls, key));
            if (role == EntityIndex::Definition)
                definitions[value].append({entity, row});
            if (role == EntityIndex::Reference && !value.startsWith('!'))
                uses[value].append({entity, row});
        }
    }
    const auto& assetIndex = inputs.assets;
    out.assetState = !assetIndex                                       ? "Unavailable"
                     : assetIndex->mapHash != base.document().sha256() ? "Stale"
                     : !assetIndex->buildId.isEmpty()                  ? "Historical"
                     : assetIndex->references.size() > 50000           ? "LimitExceeded"
                                                                       : "Snapshot";
    QHash<QString, QList<const assets::Reference*>> resourcesByName;
    if (out.assetState == "Snapshot") {
        out.assetSnapshotHash = assetIndex->mapHash;
        for (const auto& ref : assetIndex->references)
            if (ref.stage == "MAP" && ref.type != "Texture" && ref.type != "Declared WAD")
                resourcesByName[normalizedName(ref.name)].append(&ref);
    }
    // Only asset names already present in the authorized base selection can reveal evidence.
    QSet<QString> authorizedNames;
    for (int id : selection) {
        const int entity = base.rowOfEntity(id);
        const auto cls = base.firstValue(id, "classname");
        for (const auto& pair : base.document().entities()[entity].pairs)
            if (assetField(cls, base.display(pair.key), inputs.catalog))
                authorizedNames.insert(normalizedName(base.display(pair.value)));
    }
    QJsonArray schemaIdentity;
    qsizetype schemaBytes = 0;
    int examinedEdges = 0;
    for (int id : selection) {
        const int entity = base.rowOfEntity(id);
        const auto& pairs = doc.entities()[entity].pairs;
        if (pairs.size() > 128)
            return limit();
        const auto cls = classname(entity);
        for (int row = 0; row < pairs.size(); ++row) {
            const auto key = text(pairs[row].key), value = text(pairs[row].value);
            if (key.size() > 256 || value.size() > 4096)
                return limit();
            const auto pairId = QString::number(base.pairId(id, row));
            auto issue = [&](QString rule, QString severity, QString message) {
                QJsonObject item{{"rule", rule},
                                 {"severity", severity},
                                 {"entityId", id},
                                 {"pairId", pairId},
                                 {"key", key},
                                 {"message", message},
                                 {"valueHash", digest(value.toUtf8())},
                                 {"evidenceKind", "deterministic"},
                                 {"producerVersion", "gams-inspector-1"},
                                 {"inputHash", out.inputHash},
                                 {"revision", out.revision}};
                item.insert("findingId",
                            digest((out.documentId + out.revision + out.inputHash + signature(item)).toUtf8()));
                out.findings.append(item);
            };
            const auto* field = inputs.catalog.field(cls, key);
            const auto& originalPair = base.document().entities()[entity].pairs[row];
            const auto originalValue = base.display(originalPair.value);
            const auto originalClass = base.firstValue(id, "classname");
            if (candidate && originalValue != value &&
                EntityIndex::role(key, originalValue, inputs.catalog.field(originalClass, key)) ==
                    EntityIndex::Definition) {
                for (const auto& use : uses.value(originalValue)) {
                    if (!allowed.contains(base.entityIdAt(use.entity))) {
                        issue("reference.outside_impact", "WARNING",
                              "Changing this definition may affect references outside the selection. Expand "
                              "the selection to inspect them.");
                        break;
                    }
                }
            }
            if (key == "classname" && !inputs.catalog.classes().isEmpty() &&
                !inputs.catalog.classes().contains(value.toLower()))
                issue("field.class", "WARNING",
                      "Class is not declared by the loaded FGD; its field semantics are unverified.");
            FgdField origin;
            if (!field && key.compare("origin", Qt::CaseInsensitive) == 0) {
                origin.key = key;
                origin.type = "origin";
                field = &origin;
            }
            if (field) {
                if (field->type.size() > 128)
                    return limit();
                QJsonArray options;
                for (const auto& option : field->options) {
                    if (options.size() == 32)
                        break;
                    options.append(option.value.left(256));
                }
                QJsonObject constraint{{"pairId", pairId},
                                       {"type", field->type},
                                       {"ambiguous", field->ambiguous},
                                       {"choices", options},
                                       {"truncated", field->options.size() > 32}};
                out.constraints[id].append(constraint);
                // Hash every declared option, while the provider view remains bounded.
                QJsonArray allOptions;
                if (field->options.size() > 4096)
                    return limit();
                for (const auto& option : field->options) {
                    schemaBytes += option.value.toUtf8().size();
                    if (schemaBytes > 1024 * 1024)
                        return limit();
                    allOptions.append(option.value);
                }
                auto identity = constraint;
                identity["choices"] = allOptions;
                identity["entityId"] = id;
                schemaIdentity.append(identity);
                const auto hint = field->hint(value);
                if (!hint.isEmpty()) {
                    const bool uncertain = field->ambiguous || hint == "Contains unlisted flag bits";
                    issue(field == &origin ? "field.origin" : "field.fgd", uncertain ? "WARNING" : "ERROR",
                          hint);
                }
            }
            const auto role = EntityIndex::role(key, value, field);
            if (role != EntityIndex::None) {
                const bool outgoing = role == EntityIndex::Reference;
                const auto matches = outgoing && value.startsWith('!') ? QList<Location>{}
                                     : outgoing                        ? definitions[value]
                                                                       : uses[value];
                if ((examinedEdges += int(matches.size())) > 100000)
                    return limit();
                QJsonArray visible;
                bool hidden = false, truncated = false;
                for (const auto& location : matches) {
                    const int targetId = base.entityIdAt(location.entity);
                    if (!allowed.contains(targetId)) {
                        hidden = true;
                        continue;
                    }
                    if (visible.size() >= 32) {
                        truncated = true;
                        continue;
                    }
                    visible.append(
                        QJsonObject{{"entityId", targetId},
                                    {"pairId", QString::number(base.pairId(targetId, location.row))}});
                }
                const auto state = value.startsWith('!') && outgoing ? QString("Dynamic")
                                   : hidden                          ? QString("OutsideSelection")
                                   : matches.isEmpty()  ? (outgoing ? QString("Missing") : QString("Unused"))
                                   : matches.size() > 1 ? QString("Multiple")
                                                        : QString("Resolved");
                out.references.append(QJsonObject{{"entityId", id},
                                                  {"pairId", pairId},
                                                  {"key", key},
                                                  {"name", value},
                                                  {"direction", outgoing ? "outgoing" : "incoming"},
                                                  {"status", state},
                                                  {"matches", visible},
                                                  {"truncated", truncated}});
                if (outgoing && state == "Missing")
                    issue(
                        "reference.missing", "WARNING",
                        "No static definition in this parsed MAP snapshot; runtime targets are not verified.");
                if (outgoing && state == "Multiple")
                    issue(
                        "reference.multiple", "WARNING",
                        "Multiple static definitions; this may be intentional. Review the visible candidates.");
                if (outgoing && state == "OutsideSelection")
                    issue("reference.scope", "INFO",
                          "Related entities exist outside this selection. Their identities and fields are "
                          "hidden.");
            }
            if (assetField(cls, key, inputs.catalog) && !value.isEmpty()) {
                QString state = out.assetState == "Snapshot" ? "Unindexed" : out.assetState;
                QJsonArray candidates;
                bool truncated = false;
                if (!safeName(value))
                    state = "Invalid";
                else if (value.startsWith('*')) {
                    static const QRegularExpression internal("^\\*[0-9]+$");
                    state = internal.match(value).hasMatch() ? "Internal" : "Invalid";
                } else if (value.startsWith('!'))
                    state = "Unknown";
                else if (out.assetState == "Snapshot" && authorizedNames.contains(normalizedName(value))) {
                    const auto found = resourcesByName.value(normalizedName(value));
                    if (found.size() == 1) {
                        const auto* ref = found[0];
                        const QStringList statuses{"Resolved", "Missing", "Invalid",
                                                   "Conflict", "Unknown", "Internal"};
                        state = statuses.contains(ref->status) ? ref->status : "Unknown";
                        for (const auto& item : ref->candidates) {
                            if (candidates.size() == 16) {
                                truncated = true;
                                break;
                            }
                            if (item.file < 0 || item.file >= assetIndex->files.size()) {
                                state = "Invalid";
                                continue;
                            }
                            const auto& file = assetIndex->files[item.file];
                            candidates.append(
                                QJsonObject{{"ordinal", candidates.size()},
                                            {"sha256", hashOnly(item.hash)},
                                            {"fileSha256", hashOnly(file.hash)},
                                            {"member", item.member},
                                            {"readable", item.problem.isEmpty() && file.issue.isEmpty()}});
                        }
                    } else if (found.size() > 1)
                        state = "Ambiguous";
                }
                out.resources.append(QJsonObject{{"entityId", id},
                                                 {"pairId", pairId},
                                                 {"key", key},
                                                 {"name", value},
                                                 {"status", state},
                                                 {"candidates", candidates},
                                                 {"truncated", truncated},
                                                 {"snapshotMapHash", out.assetSnapshotHash}});
                if (state == "Invalid")
                    issue("asset.invalid", "WARNING",
                          "Invalid asset name or invalid entry in the frozen asset index.");
                else if (state == "Missing")
                    issue("asset.missing", "WARNING",
                          "Not found in the supplied asset-index snapshot; refresh Asset Manager to check "
                          "current files.");
                else if (state == "Conflict" || state == "Ambiguous")
                    issue("asset.conflict", "WARNING",
                          "Conflicting asset candidates in the supplied snapshot; review Asset Manager search "
                          "order.");
                else if (state != "Resolved" && state != "Internal")
                    issue("asset.unverified", "WARNING",
                          "Asset not verified. Refresh Asset Manager for this draft; dynamic loading is "
                          "outside this check.");
            }
            if (out.findings.size() > 512 || out.references.size() > 256 || out.resources.size() > 256)
                return limit();
        }
    }
    out.schemaHash = digest(QJsonDocument(schemaIdentity).toJson(QJsonDocument::Compact));
    out.assetFingerprint = digest(QJsonDocument(out.resources).toJson(QJsonDocument::Compact));
    for (int i = 0; i < out.findings.size(); ++i) {
        auto item = out.findings[i].toObject();
        item["findingId"] = digest((out.documentId + out.revision + out.inputHash + out.schemaHash +
                                    out.assetState + out.assetFingerprint + signature(item))
                                       .toUtf8());
        out.findings[i] = item;
    }
    if (QJsonDocument(out.json()).toJson(QJsonDocument::Compact).size() > 262144)
        return limit();
    return out;
}
QJsonArray introducedErrors(const Evidence& before, const Evidence& after) {
    QSet<QString> prior;
    for (const auto& issue : before.findings)
        if (issue.toObject().value("severity") == "ERROR")
            prior.insert(signature(issue.toObject()));
    QJsonArray result;
    for (const auto& issue : after.findings)
        if (issue.toObject().value("severity") == "ERROR" && !prior.contains(signature(issue.toObject())))
            result.append(issue);
    return result;
}
int warnings(const Evidence& evidence) {
    int count = 0;
    for (const auto& issue : evidence.findings)
        if (issue.toObject().value("severity") != "INFO")
            ++count;
    return count;
}
} // namespace gams::inspector
