#pragma once
#include "broker.h"
#include "point_plan.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QStringList>
#include <QTimer>
#include <functional>

namespace gams::ai {
enum class LocalTask { Proposal, ExplainFindings, RepairFinding, RepairBatch, CreatePoints };
enum class ModelService { Loopback, HttpsApi, ChatGptAccount };
struct LocalConfig {
    QString endpoint, model, instruction;
    LocalTask task = LocalTask::Proposal;
    QStringList findingIds;
    ModelService service = ModelService::Loopback;
    QString apiKey;
};
struct LocalRequest {
    QString endpoint, model, problem;
    QByteArray body;
    QJsonObject explanationContext;
    QJsonObject pointContext;
};
// Offline preview. Tutorial references come from the version-checked local reading library;
// creating a preview never connects to a provider or opens a map file.
LocalRequest prepareLocalRequest(const Broker& broker, const LocalConfig& config);
LocalRequest prepareAssistantRequest(const LocalConfig&, const QJsonObject& context);
LocalRequest prepareConnectionTest(const LocalConfig& config);
LocalRequest prepareLocalPointRequest(const PointPlan& plan, const LocalConfig& config, const QString& prefix);
class LocalRun final : public QObject {
  public:
    // Fixed HTTPS connection test, independent of any draft or task.
    explicit LocalRun(const LocalConfig& config);
    // Assistant construction request. Only the supplied, bounded geometry summary is shared.
    LocalRun(const LocalConfig& config, const QJsonObject& buildContext);
    LocalRun(Broker& broker, const LocalConfig& config, QObject* parent = nullptr);
    LocalRun(PointPlan& plan, const LocalConfig& config, const QString& prefix, QObject* parent = nullptr);
    ~LocalRun() override;
    // Trusted UI must authorize the exact frozen request before calling start.
    void start(bool authorized, int timeoutMs = 60000);
    void cancel();
    // Proposal mode returns a proposalId; explanation mode returns EXPLANATION_READY.
    // Read the validated, read-only snapshot through explanation() in the latter case.
    std::function<void(bool, QString)> finished;
    const LocalRequest& request() const { return request_; }
    qsizetype receivedBytes() const { return buffer_.size(); }
    QJsonObject explanation() const { return explanation_; }
    QJsonObject pointProposal() const { return pointProposal_; }
    QJsonObject buildProposal() const { return buildProposal_; }

  private:
    void read();
    void complete();
    void fail(const QString& code);
    void initializeNetwork();
    Broker* broker_{};
    PointPlan* pointPlan_{};
    LocalRequest request_;
    LocalTask task_;
    QByteArray apiKey_;
    QJsonObject explanation_;
    QJsonObject pointProposal_;
    bool buildRequest_{};
    QJsonObject buildProposal_;
    QNetworkAccessManager network_;
    QNetworkReply* reply_{};
    QTimer timer_;
    QByteArray buffer_;
    bool started_{}, ended_{};
};
} // namespace gams::ai
