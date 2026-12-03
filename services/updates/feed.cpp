#include "feed.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#endif

namespace gams::updates {
namespace {
constexpr char publicModulus[] =
    "E33CFF44793FCE29EE635665ED4974BF1063AB15BB24597DB07B7BE96BFAC4DF990AE03E38244FF3C8461E514D253F33"
    "B098C224FC53A3A24F5770C2B7E3870D0C9D208A19D751B8A28F11B0E2991610C0C634DC0119AAA9E1409AE8462B4E4A"
    "FF80ADF14BF5FD102D54D0D3429F15A4148A6B64F59934B506FB7F225E8767DD31DC8B4D8863C228B7386B32B9090153"
    "D5080378516B148A82D79B1B1A29434A156502B92B8043A86B86A4556D187FBED0274B6E078090814594B5C287DE6CD0"
    "655BC9C784F4876652D97519C8CBE919C53B1EBB4AD43A85B8D2EBDB6FE2F2C3E000C13B56659AE1D95A637649EC1889"
    "814A296616DE01D4E41EBD94E6E6623CDD43ACBEB70318D94CF426F717AFE328D303B35BF95396132A794A4278FBB20A"
    "7FA380D7E46F4F84A4972F17CC20ADBB0EAB04F37C33F8AA792A76C68D95CCFBB89B4C10936DB6F5D866D8E904A731A8"
    "E3CC1E975231470314F830782B33C252B4FD8A28612D8AAD147F055EBBF7A23B4F2B5A7A3DD4D837FE2B3BE660231139";
const Error invalid{"updates.invalid", "Invalid release feed", {}};

bool validVersion(const QString& version) {
    static const QRegularExpression legal("^[a-zA-Z0-9][a-zA-Z0-9._+-]{0,63}$");
    return legal.match(version).hasMatch();
}
}

bool verifySignature(const QByteArray& payload, const QByteArray& signature, const QByteArray& modulus) {
#ifdef Q_OS_WIN
    if (modulus.size() != 384 || signature.size() != modulus.size()) return false;
    BCRYPT_RSAKEY_BLOB header{BCRYPT_RSAPUBLIC_MAGIC, 3072, 3, 384, 0, 0};
    QByteArray blob(reinterpret_cast<const char*>(&header), sizeof(header));
    blob.append(QByteArray::fromHex("010001")).append(modulus);
    BCRYPT_ALG_HANDLE algorithm{};
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_RSA_ALGORITHM, nullptr, 0) < 0) return false;
    BCRYPT_KEY_HANDLE key{};
    bool valid = false;
    if (BCryptImportKeyPair(algorithm, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key,
                            reinterpret_cast<PUCHAR>(blob.data()), ULONG(blob.size()), 0) >= 0) {
        auto hash = QCryptographicHash::hash(payload, QCryptographicHash::Sha256);
        BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
        valid = BCryptVerifySignature(key, &padding, reinterpret_cast<PUCHAR>(hash.data()), ULONG(hash.size()),
                                      reinterpret_cast<PUCHAR>(const_cast<char*>(signature.constData())),
                                      ULONG(signature.size()), BCRYPT_PAD_PKCS1) >= 0;
        BCryptDestroyKey(key);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return valid;
#else
    Q_UNUSED(payload); Q_UNUSED(signature); Q_UNUSED(modulus);
    return false;
#endif
}

bool shouldNotify(int published, int installed, int seen) { return published > qMax(installed, seen); }

Result<Feed> readFeed(const QByteArray& envelope) {
    return readFeed(envelope, QByteArray::fromHex(publicModulus));
}

Result<Feed> readFeed(const QByteArray& envelope, const QByteArray& trustedModulus) {
    if (envelope.size() > 65536) return invalid;
    const auto outer = QJsonDocument::fromJson(envelope).object();
    const auto decode = [&](const char* key) {
        return QByteArray::fromBase64(outer.value(key).toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    };
    const auto payload = decode("payload");
    if (!verifySignature(payload, decode("signature"), trustedModulus)) return invalid;
    const auto data = QJsonDocument::fromJson(payload).object();
    if (data.value("schema").toInt() != 1 || !data.value("compilers").isArray()) return invalid;
    Feed feed;
    const auto app = data.value("app").toObject();
    const auto ver = app.value("version").toString();
    const auto bytes = app.value("bytes").toInteger();
    const auto digest = app.value("sha256").toString();
    static const QRegularExpression sha("^[a-f0-9]{64}$");
    if (!validVersion(ver) || app.value("revision").toInt() < 1 || bytes < 1 || bytes > 2147483648LL ||
        !sha.match(digest).hasMatch()) return invalid;
    feed.app = {"GAMS", ver, app.value("revision").toInt(),
                QUrl(QString::fromLatin1(baseUrl) + "GAMS-" + ver + "-win-x64.zip"), digest.toLatin1(), bytes};
    QSet<QString> names;
    for (const auto& item : data.value("compilers").toArray()) {
        const auto obj = item.toObject();
        const auto name = obj.value("name").toString(), version = obj.value("version").toString();
        const QUrl url(obj.value("url").toString(), QUrl::StrictMode);
        if (!validVersion(name) || !validVersion(version) || names.contains(name) || obj.value("revision").toInt() < 1 ||
            !url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty()) return invalid;
        names.insert(name);
        Release release{name, version, obj.value("revision").toInt(), url, {}, 0, {}};
        const auto package = obj.value("package").toObject();
        const auto repo = name == "SDHLT" ? QString("seedee/SDHLT") : QString("speedrun-16/hltools");
        const auto filename = name == "SDHLT" ? "sdhlt-" + version + ".zip" : QString("hltools-windows-x64.zip");
        const QUrl expected("https://github.com/" + repo + "/releases/download/" + version + "/" + filename);
        const auto sum = package.value("sha256").toString();
        const auto size = package.value("bytes").toInteger();
        if ((name == "SDHLT" || name == "HLTools") && package.value("url").toString() == expected.toString() &&
            sha.match(sum).hasMatch() && size > 0 && size <= 64 * 1024 * 1024) {
            release.packageUrl = expected;
            release.bytes = size;
            release.sha256 = sum.toLatin1();
        }
        feed.compilers.append(release);
    }
    return feed;
}
}
