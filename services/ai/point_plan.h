#pragma once
#include "services/inspector/inspector.h"
#include <QElapsedTimer>
#include <QJsonObject>

namespace gams::ai {
// Trusted desktop session, independent of the existing SetValue-only model broker.
// A model can only propose; no JSON commit method is exposed.
class PointPlan final {
  public:
    PointPlan(MapDraft& draft, inspector::Inputs inputs = {}, int lifetimeMs = 120000);
    QStringList pointClasses() const;
    Result<QJsonObject> modelContext(const QString& prefix) const;
    bool bindModelContext(const QJsonObject& context, const QString& endpoint, const QString& model,
                          const QString& requestHash);
    Result<QJsonObject> proposeModel(const QJsonObject& context, const QJsonObject& response);
    Result<QJsonObject> propose(const QJsonObject& plan);
    Result<QJsonObject> commitReviewed(const QString& proposalId, const QString& digest, bool acknowledged);
    void revoke();

  private:
    QString guard() const;
    MapDraft& draft_;
    inspector::Inputs inputs_;
    QUuid documentId_;
    quint64 revision_{};
    QString beforeHash_;
    QElapsedTimer age_;
    int lifetimeMs_{};
    bool active_{true};
    QList<PointFields> points_;
    QJsonObject view_;
    QJsonObject modelContext_, provider_;
};
} // namespace gams::ai
