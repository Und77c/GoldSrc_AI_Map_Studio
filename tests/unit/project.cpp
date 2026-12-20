#include "core/project/project.h"
#include "core/map_core/source.h"
#include "services/qa/qa.h"
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <gtest/gtest.h>
using namespace gams;
TEST(Project, RejectGameMarkersInsideExistingBuildGroupBeforeCreatingWorkspace) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    Project p;
    p.root = tmp.path();
    for (bool release : {false, true}) {
        QDir group(tmp.filePath(release ? "build_release" : "build_qa"));
        ASSERT_TRUE(group.mkpath("."));
        ASSERT_TRUE(writeFile(group.filePath("liblist.gam"), "synthetic marker"));
        const auto result = newWorkspace(p, release);
        EXPECT_FALSE(result);
        if (!result) EXPECT_EQ(result.error().code, "build.path");
        EXPECT_TRUE(group.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
    }
}

TEST(MapInfo, RejectAmbiguousWorldAndPreserveIncompleteUtf8InLegacyWadName) {
    EXPECT_FALSE(worldWads(R"({"classname" "light" "classname" "worldspawn" "wad" "a.wad"})"));
    QByteArray name("a.wad\xe4\xb8");
    const auto result = worldWads("{\"classname\" \"worldspawn\" \"wad\" \"" + name + "\"}");
    ASSERT_TRUE(result && result.value());
    EXPECT_EQ(result.value()->refs, QStringList{QString::fromLocal8Bit(name)});
}

TEST(MapInfo, EncodingIncludesLastByteAndRecognizesBom) {
    QTemporaryDir tmp;
    const auto path = tmp.filePath("encoding.map");
    for (const auto& prefix : {QByteArray(), QByteArray("\xef\xbb\xbf")}) {
        auto bytes = prefix + "{\"classname\" \"worldspawn\"}\n// 中文";
        ASSERT_TRUE(writeFile(path, bytes));
        const auto valid = mapInfo(path);
        ASSERT_TRUE(valid);
        EXPECT_EQ(valid.value().encoding, prefix.isEmpty() ? "UTF-8 compatible" : "UTF-8 BOM");
        ASSERT_TRUE(writeFile(path, bytes.chopped(1)));
        const auto truncated = mapInfo(path);
        ASSERT_TRUE(truncated);
        EXPECT_EQ(truncated.value().encoding, "Unknown (non-UTF-8)");
    }
}

TEST(MapInfo, FileHashMatchesQtAcrossBlockBoundaries) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    for (int size : {0, 65535, 65536, 65537, 262144, 262145}) {
        SCOPED_TRACE(size);
        const auto path = tmp.filePath(QString("blocks-%1.bin").arg(size));
        QByteArray bytes(size, Qt::Uninitialized);
        for (int i = 0; i < size; ++i) bytes[i] = char((i + i / 65536) % 251);
        const auto written = writeFile(path, bytes);
        ASSERT_TRUE(written) << written.error().message.toStdString();
        const auto actual = hashFile(path);
        ASSERT_TRUE(actual);
        EXPECT_EQ(actual.value(), QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()));
    }
}

TEST(MapInfo, DISABLED_CompilerInputTiming) {
    QTemporaryDir tmp;
    const auto path = tmp.filePath("input.map");
    const QByteArray bytes = "{\"classname\" \"worldspawn\"\n" +
        QByteArray("{ ( 0 0 0 ) ( 1 0 0 ) ( 1 1 0 ) brick 0 0 0 1 1 }\n").repeated(131072) +
        "\"wad\" \"brick.wad\"}";
    ASSERT_TRUE(writeFile(path, bytes));
    const auto expected = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    for (int i = 0; i < 10; ++i) {
        QElapsedTimer timer;
        timer.start();
        const auto hash = hashFile(path);
        const auto hashNs = timer.nsecsElapsed();
        ASSERT_TRUE(hash);
        ASSERT_EQ(hash.value(), expected);
        timer.start();
        const auto wad = worldWads(bytes);
        const auto wadNs = timer.nsecsElapsed();
        ASSERT_TRUE(wad && wad.value());
        ASSERT_EQ(wad.value()->refs, QStringList{"brick.wad"});
        RecordProperty("hash_" + std::to_string(i) + "_ns", std::to_string(hashNs));
        RecordProperty("wad_" + std::to_string(i) + "_ns", std::to_string(wadNs));
    }
}
TEST(MapInfo, DISABLED_LargeSyntheticReadTiming) {
    QTemporaryDir tmp;
    const auto path = tmp.filePath("large.map");
    QByteArray bytes = "{\"classname\" \"worldspawn\"}\n//";
    bytes.resize(16 * 1024 * 1024, 'a');
    ASSERT_TRUE(writeFile(path, bytes));
    const auto hash = hashFile(path);
    ASSERT_TRUE(hash);
    QElapsedTimer timer;
    for (int i = -2; i < 15; ++i) {
        timer.start();
        const auto info = mapInfo(path);
        const auto us = timer.nsecsElapsed() / 1000;
        ASSERT_TRUE(info);
        ASSERT_EQ(info.value().sha256, hash.value());
        ASSERT_EQ(info.value().encoding, "UTF-8 compatible");
        if (i >= 0) printf("map_us %lld\n", static_cast<long long>(us));
    }
}
TEST(Project, RoundtripNoClobberAndIsolation) {
    QTemporaryDir tmp;
    Project p;
    p.root = tmp.path();
    p.map = tmp.filePath("original.map");
    p.wads << tmp.filePath("A.wad");
    ASSERT_TRUE(p.create());
    EXPECT_FALSE(p.create());
    auto opened = Project::open(tmp.filePath("project.gams"));
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened.value().map, p.map);
    auto a = newWorkspace(p, false), b = newWorkspace(p, false), c = newWorkspace(p, true);
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    ASSERT_TRUE(c);
    EXPECT_NE(a.value(), b.value());
    EXPECT_TRUE(c.value().contains("/build_release/"));
    p.map = QDir(a.value()).filePath("sample.map");
    EXPECT_FALSE(newWorkspace(p, false));
    ASSERT_TRUE(writeFile(tmp.filePath("hl.exe"), "marker"));
    EXPECT_FALSE(newWorkspace(p, true));
}
TEST(Project, RejectMalformedProject) {
    QTemporaryDir tmp;
    QString f = tmp.filePath("project.gams");
    ASSERT_TRUE(writeFile(f, "{}"));
    EXPECT_FALSE(Project::open(f));
}
TEST(MapInfo, WadScanSkipsBrushTextButChecksCommentsQuotesAndDepth) {
    const QByteArray prefix = "{\"classname\" \"worldspawn\"\n{ ";
    const QByteArray suffix = " }\n\"wad\" \"real.wad\" }";
    const auto field = worldWads(prefix + "dir/texture { \"}\" } // } \r\n/* } */" + suffix);
    ASSERT_TRUE(field && field.value());
    EXPECT_EQ(field.value()->refs, QStringList{"real.wad"});
    EXPECT_FALSE(worldWads(prefix + "/* unfinished" + suffix));
    EXPECT_FALSE(worldWads(prefix + "\"unfinished" + suffix));
    EXPECT_FALSE(worldWads(prefix + "{" + suffix));
    EXPECT_FALSE(worldWads(prefix + "/"));
}

TEST(MapInfo, ReliableWorldspawnKeys) {
    QTemporaryDir tmp;
    QString f = tmp.filePath("a.map");
    QByteArray b =
        "// export\n{\n\"classname\" \"worldspawn\"\n{ (1 2 3) }\n\"wad\" \"C:\\old\\a.wad;b.wad;\"\n}\n";
    ASSERT_TRUE(writeFile(f, b));
    auto info = mapInfo(f);
    ASSERT_TRUE(info);
    ASSERT_TRUE(info.value().wad);
    EXPECT_EQ(info.value().wad->refs.size(), 2);
    EXPECT_EQ(info.value().size, b.size());
    EXPECT_EQ(info.value().sha256, hashFile(f).value());
    EXPECT_TRUE(info.value().modified.isValid());
    EXPECT_TRUE(info.value().encoding.contains("UTF-8"));
    EXPECT_FALSE(worldWads("{\"wad\" \"broken\"}"));
    EXPECT_FALSE(hashFile(tmp.filePath("missing")));
}
