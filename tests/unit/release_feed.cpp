#include "services/updates/feed.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QtCore/private/qzipreader_p.h>
#include <gtest/gtest.h>

using namespace gams::updates;
class ReleaseFeed : public testing::Test {
  protected:
    QJsonObject fixtures;
    QByteArray modulus;
    void SetUp() override {
        QFile input(GAMS_UPDATE_FIXTURE);
        ASSERT_TRUE(input.open(QIODevice::ReadOnly));
        fixtures = QJsonDocument::fromJson(input.readAll()).object();
        modulus = QByteArray::fromHex(fixtures["modulus"].toString().toLatin1());
    }
    QByteArray envelope(const char* name) {
        return QJsonDocument(fixtures[name].toObject()).toJson(QJsonDocument::Compact);
    }
};
TEST_F(ReleaseFeed, ChecksSignatureAndParsesBothChannels) {
    const auto result = readFeed(envelope("valid"), modulus);
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value().app.revision, 8);
    EXPECT_EQ(result.value().app.url.fileName(), "GAMS-1.2-win-x64.zip");
    EXPECT_EQ(result.value().app.url, QUrl("https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/"
                                         "v1.2/GAMS-1.2-win-x64.zip"));
    EXPECT_FALSE(readFeed(envelope("valid"), modulus, WindowsArch::X86));
    ASSERT_EQ(result.value().compilers.size(), 1);
    EXPECT_EQ(result.value().compilers.first().version, "v1.2");
    EXPECT_FALSE(readFeed(envelope("valid"))); // An independently signed feed is rejected in production.
}
TEST(GitHubRelease, UsesProjectReleaseAsset) {
    EXPECT_EQ(QUrl(manifestUrl), QUrl("https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/latest/download/latest.json"));
}
TEST(GitHubRelease, ChecksSignedManifestAgainstLocalPackage) {
    const auto path = qEnvironmentVariable("GAMS_TEST_RELEASE_MANIFEST");
    if (path.isEmpty()) GTEST_SKIP() << "Set GAMS_TEST_RELEASE_MANIFEST to validate a staged release";
    QFile input(path);
    ASSERT_TRUE(input.open(QIODevice::ReadOnly));
    const auto bytes = input.readAll();
    const auto feed = readFeed(bytes);
    ASSERT_TRUE(feed);
    const auto& app = feed.value().app;
    const QString suffix = sizeof(void*) == 8 ? "-win-x64.zip" : "-win-x86.zip";
    EXPECT_EQ(app.url.fileName(), "GAMS-" + app.version + suffix);
    QFile archive(QFileInfo(input).dir().filePath(app.url.fileName()));
    ASSERT_TRUE(archive.open(QIODevice::ReadOnly));
    EXPECT_EQ(archive.size(), app.bytes);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    ASSERT_TRUE(hash.addData(&archive));
    EXPECT_EQ(hash.result().toHex(), app.sha256);
    if (app.revision >= 22) {
        QZipReader zip(archive.fileName());
        const auto entries = zip.fileInfoList();
        ASSERT_FALSE(entries.isEmpty());
        for (const auto& entry : entries) {
            const auto name = QFileInfo(entry.filePath).fileName().toLower();
            EXPECT_FALSE(name.startsWith("qt6opengl") || name == "opengl32sw.dll" ||
                         name == "libegl.dll" || name == "libglesv2.dll") << entry.filePath.toStdString();
        }
        EXPECT_EQ(zip.status(), QZipReader::NoError);
    }
    auto bad = QJsonDocument::fromJson(bytes).object();
    bad["signature"] = "";
    EXPECT_FALSE(readFeed(QJsonDocument(bad).toJson()));
}
TEST_F(ReleaseFeed, RejectsTamperingAndOversize) {
    for (const auto* key : {"signature", "payload"}) {
        auto outer = fixtures["valid"].toObject();
        auto bytes = QByteArray::fromBase64(outer[key].toString().toLatin1());
        bytes[5] ^= 1;
        outer[key] = QString::fromLatin1(bytes.toBase64());
        EXPECT_FALSE(readFeed(QJsonDocument(outer).toJson(), modulus));
    }
    EXPECT_FALSE(readFeed(QByteArray(65537, ' '), modulus));
}
TEST_F(ReleaseFeed, RejectsInvalidSignedRecords) {
    for (const auto* name : {"badSize", "badPath", "badURL", "duplicate"})
        EXPECT_FALSE(readFeed(envelope(name), modulus)) << name;
}
TEST(UpdateNotifications, OnlyNewRevisionsAreAnnounced) {
    EXPECT_TRUE(shouldNotify(3, 2, 0));
    EXPECT_FALSE(shouldNotify(3, 2, 3));
    EXPECT_FALSE(shouldNotify(2, 2, 0));
    EXPECT_FALSE(shouldNotify(1, 2, 0));
    EXPECT_TRUE(shouldNotify(4, 0, 3));
}

TEST(GitHubRelease, CompilerAssetsRequireStableTagsExactRepositoryAndDigest) {
    EXPECT_EQ(compilerApi("SDHLT"), QUrl("https://api.github.com/repos/seedee/SDHLT/releases/latest"));
    EXPECT_EQ(compilerApi("HLTools"), QUrl("https://api.github.com/repos/speedrun-16/hltools/releases/latest"));
    EXPECT_TRUE(compilerApi("Other").isEmpty());
    EXPECT_GT(compilerVersion("v1.10.0"), compilerVersion("v1.9.9"));
    EXPECT_EQ(compilerVersion("v1.10.0"), compilerVersion("v1.10"));
    EXPECT_TRUE(compilerVersion("v1.10-beta").isNull());
    for (const auto& name : QStringList{"SDHLT", "HLTools"}) {
        const auto repo = name == "SDHLT" ? "seedee/SDHLT" : "speedrun-16/hltools";
        const QString file = name == "SDHLT" ? "sdhlt-v1.10.0.zip" : "hltools-windows-x64.zip";
        const auto base = QString("https://github.com/%1/releases/").arg(repo);
        const auto url = base + "download/v1.10.0/" + file;
        QJsonObject asset{{"name", file}, {"browser_download_url", url}, {"size", 123}, {"state", "uploaded"},
                          {"digest", "sha256:" + QString(64, 'a')}};
        QJsonObject obj{{"tag_name", "v1.10.0"}, {"draft", false}, {"prerelease", false}};
        const auto read = [&] {
            obj["assets"] = QJsonArray{QJsonObject{}, asset};
            return githubCompiler(name, QJsonDocument(obj).toJson());
        };
        EXPECT_EQ(read().url, QUrl(base + "tag/v1.10.0"));
        EXPECT_EQ(read().packageUrl, QUrl(url));
        EXPECT_EQ(read().sha256, QByteArray(64, 'a'));
        obj["prerelease"] = true;
        EXPECT_TRUE(read().packageUrl.isEmpty());
        obj["prerelease"] = false;
        asset["browser_download_url"] = url + "?wrong";
        EXPECT_TRUE(read().packageUrl.isEmpty());
        asset["browser_download_url"] = url;
        asset["size"] = 67108865;
        EXPECT_TRUE(read().packageUrl.isEmpty());
        asset["size"] = 123;
        asset.remove("digest");
        EXPECT_TRUE(read().packageUrl.isEmpty());
    }
}
