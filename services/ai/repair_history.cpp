#include "repair_history.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryFile>

namespace gams::ai {
namespace {
QString hash(QJsonObject object) {
    object.remove("recordHash");
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(object).toJson(QJsonDocument::Compact),
                                                        QCryptographicHash::Sha256)
                                   .toHex());
}
bool valid(const QJsonObject& record) {
    return record.value("format") == "gams.repair-record" && record.value("schemaVersion") == 1 &&
           record.value("outcome") == "Applied" && !record.value("transactionId").toString().isEmpty() &&
           !record.value("fields").toArray().isEmpty() && record.value("recordHash") == hash(record) &&
           QJsonDocument(record).toJson(QJsonDocument::Compact).size() <= 131072;
}
} // namespace
QJsonObject makeRepairRecord(const QJsonObject& proposal, const QJsonObject& committed, bool acknowledged) {
    const auto semantic = proposal.value("semantic").toObject();
    const auto post = committed.value("postCheck").toObject();
    const auto evidence = post.value("evidence").toObject();
    QJsonObject check{{"status", post.value("status")},
                      {"revision", post.value("revision")},
                      {"inputHash", post.value("inputHash")}};
    if (post.value("status") == "Checked") {
        check["assetState"] = evidence.value("assetState");
        check["schemaHash"] = evidence.value("schemaHash");
        check["assetFingerprint"] = evidence.value("assetFingerprint");
        check["findingCount"] = evidence.value("findings").toArray().size();
        int remaining = 0;
        for (const auto& target : post.value("targets").toArray())
            remaining += target.toObject().value("postStatus") == "StillReported" ? 1 : 0;
        check["targetRulesStillReported"] = remaining;
    } else {
        check["errorCode"] = post.value("errorCode");
    }
    QJsonObject record{{"format", "gams.repair-record"},
                       {"schemaVersion", 1},
                       {"outcome", "Applied"},
                       {"completedUtc", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
                       {"documentId", proposal.value("documentId")},
                       {"transactionId", committed.value("transactionId")},
                       {"proposalId", proposal.value("proposalId")},
                       {"diffDigest", proposal.value("diffDigest")},
                       {"before", QJsonObject{{"revision", proposal.value("baseRevision")},
                                              {"inputHash", proposal.value("beforeHash")}}},
                       {"after", QJsonObject{{"revision", committed.value("revision")},
                                             {"inputHash", proposal.value("afterHash")}}},
                       {"source", QJsonObject{{"kind", proposal.value("evidenceKind")},
                                              {"provider", proposal.value("provider")}}},
                       {"reason", proposal.value("reason")},
                       {"reasonVerified", false},
                       {"fields", proposal.value("diff")},
                       {"targets", post.value("targets")},
                       {"postCheck", check},
                       {"warningAcknowledgementRequired", semantic.value("acknowledgementRequired")},
                       {"warningsAcknowledged", acknowledged},
                       {"gameplayVerified", false}};
    record["recordHash"] = hash(record);
    return record;
}
Result<QByteArray> repairRecordExport(const QJsonObject& record, const MapDraft& observed) {
    if (!valid(record))
        return Error{"record.invalid", "Invalid or changed completion record.", {}};
    const auto id = observed.documentId().toString(QUuid::WithoutBraces);
    const auto revision = QString::number(observed.revision()), inputHash = observed.document().sha256();
    const auto after = record.value("after").toObject();
    QString relation = "DifferentDocument";
    if (record.value("documentId") == id) {
        relation = "DifferentContent";
        if (after.value("inputHash") == inputHash)
            relation = after.value("revision") == revision ? "ExactRevision" : "SameContent";
    }
    const QJsonObject output{
        {"format", "gams.repair-export"},
        {"schemaVersion", 1},
        {"record", record},
        {"observedDraft", QJsonObject{{"documentId", id}, {"revision", revision}, {"inputHash", inputHash}}},
        {"relation", relation},
        {"note", "Historical completion evidence, not a live check or a replay command. "
                 "Same content at a different revision does not renew evidence. Hash is not a signature."}};
    const auto bytes = QJsonDocument(output).toJson(QJsonDocument::Indented);
    if (bytes.size() > 262144)
        return Error{"record.limit", "Record exceeds the 256 KiB export budget.", {}};
    return bytes;
}
Result<bool> saveRepairRecord(const QString& path, const QByteArray& reviewedBytes) {
    if (reviewedBytes.size() > 262144)
        return Error{"record.limit", "Record exceeds the export budget.", path};
    const auto object = QJsonDocument::fromJson(reviewedBytes).object();
    if (object.value("format") != "gams.repair-export" || !valid(object.value("record").toObject()))
        return Error{"record.invalid", "Invalid completion export.", path};
    const QFileInfo info(path);
    if (!info.isAbsolute() || info.suffix().compare("json", Qt::CaseInsensitive) != 0 ||
        info.fileName().contains(':') || !info.dir().exists() || info.exists() || info.isSymLink())
        return Error{"record.destination", "Choose a new .json file in an existing directory.", path};
    QTemporaryFile temporary(info.dir().filePath(".gams-record-XXXXXX.tmp"));
    if (!temporary.open() || temporary.write(reviewedBytes) != reviewedBytes.size() || !temporary.flush())
        return Error{"record.write", "Could not write the complete record.", path};
    temporary.close();
    // Same-directory publication; Qt rename refuses an existing destination, including a racing writer.
    if (!temporary.rename(path))
        return Error{"record.publish", "Could not publish the new file; no existing file was replaced.", path};
    temporary.setAutoRemove(false);
    return true;
}
bool RepairHistory::append(const QJsonObject& record) {
    if (!valid(record))
        return false;
    for (const auto& prior : records_)
        if (prior.value("transactionId") == record.value("transactionId"))
            return false;
    if (records_.size() == 32) {
        records_.removeFirst();
        ++dropped_;
    }
    records_.append(record);
    return true;
}
void RepairHistory::clear() {
    records_.clear();
    dropped_ = 0;
}
} // namespace gams::ai
