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
    "E8D5A27BA7AFFEE72B272D3B52FDCFA66E16A5EE6C88E5F47BEE014F4C3C8CB9C61B9B22EE2A5BE6815C52B345012787"
    "1348BA16CE33E7723346475A88C76E834C572C9748BFE0E071FB9D2DDAE2522F694C6DDCD7BF7507C496BE46954B9556"
    "6DAE9592ECF367FCD64C12E09F6FF00C5B73D4E7810C32F5CE48997F088A7A3971CEC672248BA665E6BB155211B0E499"
    "CF0B64B2BF3F2CF5CCC9E6552A13619F7FBFDA35C5B30E719678E421061EDF08A9F7A88A011770B7A2C64C47A68409D5"
    "0AAA2D6F7A894B133A173366FC2F7E3965F1773C675029C99F2051D0BF57D4CADEABB79EA27F4D24E23A5CA5E3361176"
    "2250D009F34C07D96EFDFC2A6662F0702850C27F51DC7F0DDFFE03C4A546644FE309780E568A9AEBB7C35A9E8554D7CF"
    "48B1E0D8EAC7631F8E5244273704E751FC44E8A6C3B70AA4CABAA7A3034C53E523BA6895744C036E7DCB6F96EB502B65"
    "3F955296742DFB4EF7C93182D983AB71509F0F3E3F0720961CFF9AED57F3B557A5C8279C701794552DE8A05673F33825";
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

namespace {
QString repository(const QString& name) {
    if (name == "SDHLT") return "seedee/SDHLT";
    if (name == "HLTools") return "speedrun-16/hltools";
    return {};
}

Release compilerAsset(const QString& name, const QString& tag, const QString& url, qint64 bytes,
                      const QString& sha) {
    const auto repo = repository(name);
    static const QRegularExpression digest(R"(\A[a-f0-9]{64}\z)");
    if (repo.isEmpty() || compilerVersion(tag).isNull() || bytes <= 0 || bytes > 64 * 1024 * 1024 ||
        !digest.match(sha).hasMatch()) return {};
    const auto filename = name == "SDHLT" ? "sdhlt-" + tag + ".zip" : QString("hltools-windows-x64.zip");
    const auto base = "https://github.com/" + repo + "/releases/";
    if (url != base + "download/" + tag + "/" + filename) return {};
    return {name, tag, 0, QUrl(base + "tag/" + tag), sha.toLatin1(), bytes, QUrl(url)};
}

Release pinnedCompiler(const QJsonObject& obj) {
    const auto package = obj.value("package").toObject();
    auto release = compilerAsset(obj.value("name").toString(), obj.value("version").toString(),
                                 package.value("url").toString(), package.value("bytes").toInteger(),
                                 package.value("sha256").toString());
    release.revision = obj.value("revision").toInt();
    return release;
}
}

QUrl compilerApi(const QString& name) {
    const auto repo = repository(name);
    return repo.isEmpty() ? QUrl{} : QUrl("https://api.github.com/repos/" + repo + "/releases/latest");
}

QVersionNumber compilerVersion(const QString& tag) {
    static const QRegularExpression stable(R"(\Av[0-9]{1,8}(?:\.[0-9]{1,8}){1,3}\z)");
    return stable.match(tag).hasMatch() ? QVersionNumber::fromString(tag.mid(1)).normalized() : QVersionNumber{};
}

QList<Release> pinnedCompilers(const QByteArray& json) {
    QList<Release> releases;
    for (const auto& entry : QJsonDocument::fromJson(json).array()) {
        const auto release = pinnedCompiler(entry.toObject());
        if (!release.packageUrl.isEmpty()) releases.append(release);
    }
    return releases;
}

Release githubCompiler(const QString& name, const QByteArray& json) {
    const auto obj = QJsonDocument::fromJson(json).object();
    if (obj.value("draft").toBool(true) || obj.value("prerelease").toBool(true)) return {};
    const auto tag = obj.value("tag_name").toString();
    for (const auto& item : obj.value("assets").toArray()) {
        const auto asset = item.toObject();
        const auto digest = asset.value("digest").toString();
        if (asset.value("state") != "uploaded" || !digest.startsWith("sha256:")) continue;
        const auto release = compilerAsset(name, tag, asset.value("browser_download_url").toString(),
                                           asset.value("size").toInteger(), digest.mid(7));
        if (!release.packageUrl.isEmpty() && asset.value("name") == release.packageUrl.fileName()) return release;
    }
    return {};
}

bool shouldNotify(int published, int installed, int seen) { return published > qMax(installed, seen); }

Result<Feed> readFeed(const QByteArray& envelope) {
    return readFeed(envelope, QByteArray::fromHex(publicModulus),
                    sizeof(void*) == 8 ? WindowsArch::X64 : WindowsArch::X86);
}

Result<Feed> readFeed(const QByteArray& envelope, const QByteArray& trustedModulus, WindowsArch arch) {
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
    const bool x86 = arch == WindowsArch::X86;
    const auto packageInfo = x86 ? app.value("x86").toObject() : app;
    const auto bytes = packageInfo.value("bytes").toInteger();
    const auto digest = packageInfo.value("sha256").toString();
    static const QRegularExpression sha("^[a-f0-9]{64}$");
    if (!validVersion(ver) || app.value("revision").toInt() < 1 || bytes < 1 || bytes > 2147483648LL ||
        !sha.match(digest).hasMatch()) return invalid;
    const auto suffix = x86 ? "-win-x86.zip" : "-win-x64.zip";
    const auto urlPath = QString::fromLatin1(releasesUrl) + "download/v" + ver + "/GAMS-" + ver + suffix;
    feed.app = {"GAMS", ver, app.value("revision").toInt(), QUrl(urlPath), digest.toLatin1(), bytes};
    QSet<QString> names;
    for (const auto& item : data.value("compilers").toArray()) {
        const auto obj = item.toObject();
        const auto name = obj.value("name").toString(), version = obj.value("version").toString();
        const QUrl url(obj.value("url").toString(), QUrl::StrictMode);
        if (!validVersion(name) || !validVersion(version) || names.contains(name) || obj.value("revision").toInt() < 1 ||
            !url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty()) return invalid;
        names.insert(name);
        Release release{name, version, obj.value("revision").toInt(), url, {}, 0, {}};
        const auto asset = pinnedCompiler(obj);
        if (!asset.packageUrl.isEmpty()) release = asset;
        feed.compilers.append(release);
    }
    return feed;
}
}
