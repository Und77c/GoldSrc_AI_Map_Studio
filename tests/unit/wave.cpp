#include "core/assets/wave.h"
#include "tests/fixtures/synthetic.h"
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
using namespace gams::assets;
namespace {
QByteArray sized(QByteArray wav) {
    fixture::put(wav, 4, quint32(wav.size() - 8));
    return wav;
}
bool writeWave(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}
TEST(Wave, LoopCopyPreservesPcmPaddingUnknownChunksAndOriginal) {
    QTemporaryDir temp;
    const auto source = temp.filePath("fan.wav"), copy = temp.filePath("loop.wav");
    auto raw = fixture::pcmWave(42);
    raw.insert(36, QByteArray::fromHex("4a554e4b01000000ff00"));
    raw = sized(raw);
    ASSERT_TRUE(writeWave(source, raw));
    const auto opened = Wave::open(source);
    ASSERT_TRUE(opened);
    const auto& wave = opened.value();
    EXPECT_EQ(wave.frames(), 2);
    EXPECT_EQ(wave.rate(), 8000);
    EXPECT_EQ(wave.cue(), -1);
    EXPECT_FALSE(wave.saveLoopCopy(source, 0));
    EXPECT_FALSE(wave.saveLoopCopy(copy, 2));
    ASSERT_TRUE(wave.saveLoopCopy(copy, 1));
    EXPECT_FALSE(wave.saveLoopCopy(copy, 0));
    QFile output(copy);
    ASSERT_TRUE(output.open(QIODevice::ReadOnly));
    auto bytes = output.readAll();
    ASSERT_EQ(bytes.mid(46, 36),
              QByteArray::fromHex("637565201c00000001000000010000000100000064617461000000000000000001000000"));
    EXPECT_EQ(sized(bytes.remove(46, 36)), raw);
    const auto loop = Wave::open(copy);
    ASSERT_TRUE(loop);
    EXPECT_EQ(loop.value().cue(), 1);
    EXPECT_EQ(loop.value().samples(), wave.samples());
    const auto reset = temp.filePath("whole.wav");
    ASSERT_TRUE(loop.value().saveLoopCopy(reset, 0));
    const auto whole = Wave::open(reset);
    ASSERT_TRUE(whole);
    EXPECT_EQ(whole.value().cue(), 0);
    EXPECT_EQ(QFileInfo(reset).size(), QFileInfo(copy).size());
    QFile original(source);
    ASSERT_TRUE(original.open(QIODevice::ReadOnly));
    EXPECT_EQ(original.readAll(), raw);
}
TEST(Wave, ReadsTrailingCueInStereoFramesAndRejectsBrokenMetadata) {
    QTemporaryDir tmp;
    auto path = tmp.filePath("ambience.wav");
    auto raw = QByteArray::fromHex("524946460000000057415645666d74201000000001000200225600008858010004001000646"
                                   "17461080000000000ffff01000200");
    auto cue = QByteArray::fromHex("637565201c00000001000000070000000000000064617461000000000000000001000000");
    ASSERT_TRUE(writeWave(path, sized(raw + cue)));
    auto sound = Wave::open(path);
    ASSERT_TRUE(sound);
    EXPECT_EQ(sound.value().channels(), 2);
    EXPECT_EQ(sound.value().bits(), 16);
    EXPECT_EQ(sound.value().frames(), 2);
    EXPECT_EQ(sound.value().cue(), 1);
    for (auto bad : {raw + cue.left(35), raw + cue + cue, raw + cue + raw.mid(36), raw.left(41)}) {
        ASSERT_TRUE(writeWave(path, sized(bad)));
        EXPECT_FALSE(Wave::open(path));
    }
    for (int at : {8, 20, 32}) {
        auto malformed = cue;
        fixture::put(malformed, at, 0xffffffffu);
        ASSERT_TRUE(writeWave(path, sized(raw + malformed)));
        EXPECT_FALSE(Wave::open(path));
    }
}
TEST(Wave, UpdatesOnlyFirstPointAndKeepsIdsAndTrailingMetadata) {
    QTemporaryDir tmp;
    auto raw = fixture::pcmWave();
    auto cue = QByteArray::fromHex("637565203400000002000000"
                                  "070000000100000064617461000000000000000001000000"
                                  "090000000100000064617461000000000000000001000000");
    raw = sized(raw + cue + QByteArray::fromHex("4a554e4b010000001200"));
    const auto path = tmp.filePath("two.wav"), copy = tmp.filePath("new.wav");
    ASSERT_TRUE(writeWave(path, raw));
    const auto wave = Wave::open(path);
    ASSERT_TRUE(wave);
    EXPECT_EQ(wave.value().cueCount(), 2);
    ASSERT_TRUE(wave.value().saveLoopCopy(copy, 0));
    QFile output(copy);
    ASSERT_TRUE(output.open(QIODevice::ReadOnly));
    const int offset = int(raw.indexOf("cue "));
    fixture::put(raw, offset + 16, 0);
    fixture::put(raw, offset + 32, 0);
    EXPECT_EQ(output.readAll(), raw);
}
TEST(Wave, InvalidFilesAndUnsupportedPlaybackAreReported) {
    QTemporaryDir tmp;
    auto path = tmp.filePath("ambience.wav");
    auto raw = fixture::pcmWave();
    for (int n = 0; n < raw.size(); ++n) {
        ASSERT_TRUE(writeWave(path, raw.left(n)));
        EXPECT_FALSE(Wave::open(path));
    }
    fixture::put(raw, 20, quint16(7));
    ASSERT_TRUE(writeWave(path, raw));
    EXPECT_TRUE(validateWave(path));
    EXPECT_FALSE(Wave::open(path));
}
} // namespace
