#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <functional>

namespace gams::ai {
inline constexpr auto chatGptProfile = "chatgpt-account";
class ChatGptRun final : public QObject {
  public:
    enum class Mode { Login, Chat, Logout, Status, Models };
    ChatGptRun();
    ChatGptRun(QString executable, QStringList prefix, QString authHome);
    ~ChatGptRun() override;
    void start(Mode mode, QJsonArray messages = {}, QString model = {});
    void cancel();
    enum class Progress { StartingSession, AwaitingModel, Retrying };
    std::function<void(Progress, int)> progress;
    std::function<bool(const QUrl&)> openLogin;
    std::function<void(bool, QString, QJsonObject)> finished;
  private:
    void send(const QJsonObject& packet);
    void request(int id, const QString& method, const QJsonObject& params);
    void read();
    void handle(const QJsonObject& packet);
    void finish(bool ok, const QString& status, QJsonObject reply = {});
    QString executable_, home_, loginId_, threadId_, turnId_, answer_;
    QStringList prefix_;
    QTemporaryDir workspace_;
    QProcess process_;
    QTimer timer_;
    QJsonArray messages_, models_;
    QSet<QString> cursors_, modelIds_;
    QString model_;
    Mode mode_{Mode::Status};
    int retries_{};
    bool started_{}, done_{};
};
} // namespace gams::ai
