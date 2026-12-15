#pragma once
#include <QJsonObject>
#include <QNetworkRequest>
#include <optional>

class QWidget;
namespace gams::diagnostics {
void recordRenderer(bool ready, const QString& name, quint32 api, quint32 driver);
QJsonObject systemInfo(QWidget* parent);
bool safeDescription(const QString& text);
QNetworkRequest domesticRequest();
void showSystemInfo(QWidget* parent);
void showReport(QWidget* parent, const QJsonObject& incident = {}, int category = 1);

// Only the main GUI owns a session. QA launches and helper tools never arm one.
class Session {
  public:
    explicit Session(const QString& directory);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    QJsonObject previous;
  private:
    QString path;
};
}
