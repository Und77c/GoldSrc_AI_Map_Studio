#pragma once
#include "core/map_core/draft.h"
#include "services/inspector/inspector.h"
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

namespace gams::ai {
// Owned and called exclusively by the GUI thread. No JSON method can commit.
class Broker final {
  public:
    Broker(MapDraft& draft, const QList<int>& selection, int lifetimeMs = 120000,
           inspector::Inputs inputs = {});
    bool valid() const { return active_; }
    const QString& problem() const { return problem_; }
    QJsonObject envelope(const QString& requestId, const QString& method, QJsonObject params = {}) const;
    QJsonArray context() const { return entities_; }
    QJsonObject sharedEvidence() const { return evidence_ ? evidence_->json() : QJsonObject{}; }
    QJsonObject dispatch(const QJsonObject& request);
    QJsonObject proposal(const QString& id) const;
    // Trusted transport provenance, never exposed as a JSON tool.
    bool bindModelProvider(const QString& endpoint, const QString& model, const QString& requestHash);
    bool bindLocalProvider(const QString& endpoint, const QString& model, const QString& requestHash) {
        return bindModelProvider(endpoint, model, requestHash);
    }
    // Host-only restriction: one diagnosed field, with the original rule absent after the edit.
    bool bindRepairTarget(const QString& findingId, const QString& evidenceHash);
    bool bindRepairBatch(const QJsonObject& context);
    // Trusted desktop controller only: called after showing the host-generated diff.
    QJsonObject commitReviewed(const QString& id, const QString& digest, bool acknowledgeWarnings = false);
    void revoke();

  private:
    struct Proposal {
        QJsonObject view;
        QList<PairEdit> edits;
        QString afterHash;
        bool consumed{};
    };
    struct Reply {
        QByteArray request;
        QJsonObject response;
    };
    QJsonObject execute(const QString& method, const QJsonObject& params);
    QString guard() const;
    MapDraft& draft_;
    QString documentId_, capability_, beforeHash_, problem_;
    quint64 revision_{};
    int lifetimeMs_{};
    bool active_{};
    QElapsedTimer age_;
    QJsonArray entities_;
    QJsonObject provider_;
    QJsonObject repairTarget_;
    QJsonObject repairBatch_;
    QSet<int> allowed_;
    QHash<QString, Proposal> proposals_;
    QHash<QString, Reply> replies_;
    QList<int> selection_;
    inspector::Inputs inputs_;
    std::optional<inspector::Evidence> evidence_;
};
QJsonObject failure(const QString& code, const QString& message = {});
} // namespace gams::ai
