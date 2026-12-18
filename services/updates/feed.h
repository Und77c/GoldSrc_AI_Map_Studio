#pragma once
#include "core/project/result.h"
#include <QJsonObject>
#include <QUrl>

namespace gams::updates {
inline constexpr char releasesUrl[] = "https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/";
inline constexpr char manifestUrl[] = "https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/latest/download/latest.json";
enum class WindowsArch { X64, X86 };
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
Result<Feed> readFeed(const QByteArray& envelope, const QByteArray& trustedModulus,
                      WindowsArch arch = WindowsArch::X64);
bool verifySignature(const QByteArray& payload, const QByteArray& signature, const QByteArray& modulus);
bool shouldNotify(int published, int installed, int seen);
}
