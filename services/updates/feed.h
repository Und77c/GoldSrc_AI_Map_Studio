#pragma once
#include "core/project/result.h"
#include <QJsonObject>
#include <QUrl>

namespace gams::updates {
inline constexpr char baseUrl[] = "http://114.55.10.104/gams/updates/";
struct Release {
    QString name, version;
    int revision{};
    QUrl url;
    QByteArray sha256;
    qint64 bytes{};
    QUrl packageUrl;
};
struct Feed {
    Release app;
    QList<Release> compilers;
};
Result<Feed> readFeed(const QByteArray& envelope);
Result<Feed> readFeed(const QByteArray& envelope, const QByteArray& trustedModulus);
bool verifySignature(const QByteArray& payload, const QByteArray& signature, const QByteArray& modulus);
bool shouldNotify(int published, int installed, int seen);
}
