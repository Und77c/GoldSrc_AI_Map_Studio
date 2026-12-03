#pragma once
#include "core/project/result.h"
#include <QElapsedTimer>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <functional>
namespace gams {
class PreviewSession final : public QObject {
  public:
    explicit PreviewSession(QObject* parent = nullptr);
    ~PreviewSession() override;
    Result<bool> launch(const QString& godot, bool headless = false);
    Result<bool> open(const QString& bsp, const QStringList& wads = {});
    void closeScene();
    void shutdown();
    bool connected() const { return authenticated; }
    QString activeId() const { return active; }
    qint64 processId() const { return process.processId(); }
    void command(const QString& method, QJsonObject params = {});
    std::function<void(QString)> status;
    std::function<void(QJsonObject)> observed;

  private:
    void accept();
    void receive(QTcpSocket*);
    void message(QTcpSocket*, const QJsonObject&);
    QString request(QString method, QJsonObject params = {});
    void publish();
    void stop(QString reason);
    void releaseFiles();
    void prune();
    void tell(QString);
    QProcess process;
    QTcpServer server;
    QTimer clock;
    QElapsedTimer activity;
    QPointer<QTcpSocket> peer;
    bool authenticated = false, stopping = false;
    quint64 serial = 0, eventSeq = 0;
    QString session, nonce, desired, active, opening, closing, pingId;
    QTemporaryDir root;
    QJsonObject selected, previous, loading;
    QByteArray frozen, previousBytes, loadingBytes;
    QHash<QString, QString> leases;
    QSet<QString> pending;
};
} // namespace gams
