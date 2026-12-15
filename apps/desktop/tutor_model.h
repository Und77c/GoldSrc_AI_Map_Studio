#pragma once
#include "tutor_request.h"
#include <QNetworkAccessManager>
#include <QPointer>
#include <functional>

namespace gams {
class TutorModel final : public QObject {
  public:
    explicit TutorModel(QObject* parent, QNetworkAccessManager* transport = nullptr);
    ~TutorModel() override;
    void send(const TutorRequest&, std::function<void(TutorReply)> done, const QByteArray& googleKey = {});
    void cancel();
    bool busy() const { return !pending.isNull(); }
  private:
    QNetworkAccessManager* network;
    QPointer<QNetworkReply> pending;
};
} // namespace gams
