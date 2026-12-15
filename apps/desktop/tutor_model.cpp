#include "tutor_model.h"
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QTimer>

namespace gams {
namespace {
constexpr int maxReply = 32 * 1024;
} // namespace

TutorModel::TutorModel(QObject* parent, QNetworkAccessManager* transport)
    : QObject(parent), network(transport ? transport : new QNetworkAccessManager(this)) {
    network->setProxy(QNetworkProxy::NoProxy);
}
TutorModel::~TutorModel() { cancel(); }
void TutorModel::cancel() {
    auto* reply = pending.data();
    if (!reply) return;
    pending.clear();
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}
void TutorModel::send(const TutorRequest& data, std::function<void(TutorReply)> done, const QByteArray& googleKey) {
    cancel();
    if (!data.valid() || (data.gemini ? googleKey.isEmpty() : !googleKey.isEmpty())) return done({});
    const auto payload = data.body();
    QNetworkRequest request(data.url());
    QNetworkProxy proxy(QNetworkProxy::NoProxy);
    if (data.gemini) {
#ifdef GAMS_GEMINI_ASSISTANT
        if (googleKey.contains('\r') || googleKey.contains('\n') || payload.contains(googleKey)) return done({});
        request.setRawHeader("Authorization", "Bearer " + googleKey);
        proxy = QNetworkProxy(QNetworkProxy::DefaultProxy);
        const QUrl env(qEnvironmentVariable("HTTPS_PROXY"));
        if (env.scheme() == "http" && !env.host().isEmpty() && env.userInfo().isEmpty())
            proxy = QNetworkProxy(QNetworkProxy::HttpProxy, env.host(), quint16(env.port(80)));
#else
        return done({});
#endif
    }
    network->setProxy(proxy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    auto* reply = network->post(request, payload);
    pending = reply;
    reply->setReadBufferSize(maxReply + 1);
    connect(reply, &QNetworkReply::readyRead, this, [reply] {
        if (reply->bytesAvailable() > maxReply) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, data, done] {
        if (pending != reply) return;
        pending.clear();
        reply->disconnect(this);
        reply->deleteLater();
        const bool ok = reply->error() == QNetworkReply::NoError &&
                        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
                        !reply->attribute(QNetworkRequest::RedirectionTargetAttribute).isValid();
        auto result = ok ? validateTutorReply(reply->read(maxReply + 1), data) : TutorReply{};
        result.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        done(std::move(result));
    });
    auto* deadline = new QTimer(reply);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, this, [this, reply, done] {
        if (pending != reply) return;
        cancel();
        done({});
    });
    deadline->start(45000);
}
} // namespace gams
