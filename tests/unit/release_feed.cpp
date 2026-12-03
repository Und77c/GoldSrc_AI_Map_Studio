#include "services/updates/feed.h"
#include <QFile>
#include <QJsonDocument>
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
    ASSERT_EQ(result.value().compilers.size(), 1);
    EXPECT_EQ(result.value().compilers.first().version, "v1.2");
    EXPECT_FALSE(readFeed(envelope("valid"))); // An independently signed feed is rejected in production.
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
