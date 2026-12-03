#pragma once
#include "broker.h"
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>

namespace gams::ai {
QString offlinePython();
QString offlineScript();
class OfflineRun final : public QObject {
  public:
    OfflineRun(Broker& broker, QString python, QString script, QObject* parent = nullptr);
    ~OfflineRun() override;
    void start(double deltaZ, int timeoutMs = 5000);
    void cancel();
    // Success carries proposalId; failure carries a stable code. No raw provider text is rendered.
    std::function<void(bool, QString)> finished;
    qsizetype receivedBytes() const { return received_; }
    qsizetype sentBytes() const { return sent_; }

  private:
    void read();
    bool send(const QJsonObject& frame);
    void fail(const QString& code);
    Broker& broker_;
    QString python_, script_, pending_, lastProposal_;
    QProcess process_;
    QTimer timer_;
    QTemporaryDir work_;
    QByteArray buffer_;
    qsizetype received_{}, sent_{};
    int messages_{};
    bool started_{}, ended_{};
};
} // namespace gams::ai
