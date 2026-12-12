#include "apps/desktop/sound_browser.h"
#include "tests/fixtures/synthetic.h"
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <cmath>
#include <gtest/gtest.h>
using namespace gams;
namespace {
QString tone(const QTemporaryDir& tmp) {
    auto path = tmp.filePath("ambience.wav");
    QByteArray wav = fixture::pcmWave();
    wav.resize(44 + 22050);
    for (int i = 0; i < 22050; ++i)
        wav[44 + i] = char(128 + int(95 * std::sin(i * 0.075) * (0.6 + 0.4 * std::cos(i * 0.001))));
    fixture::put(wav, 4, quint32(wav.size() - 8));
    fixture::put(wav, 24, 11025);
    fixture::put(wav, 28, 11025);
    fixture::put(wav, 40, 22050);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(wav) != wav.size())
        return {};
    return path;
}
TEST(SoundBrowser, CueSelectionSaveReopenAndStaleIndex) {
    QTemporaryDir tmp;
    const auto file = tone(tmp);
    SoundBrowser browser;
    browser.resize(940, 520);
    browser.show();
    ASSERT_TRUE(browser.openSound(file));
    auto* loop = browser.findChild<QCheckBox*>("soundLoop");
    auto* cue = browser.findChild<QSpinBox*>("soundCue");
    auto* seek = browser.findChild<QSlider*>("soundSeek");
    ASSERT_TRUE(loop && cue && seek);
    EXPECT_FALSE(loop->isChecked());
    seek->setValue(5512);
    browser.findChild<QPushButton*>("soundMark")->click();
    EXPECT_EQ(cue->value(), 5512);
    EXPECT_TRUE(loop->isChecked());
    auto path = tmp.filePath("wind_loop.wav");
    ASSERT_TRUE(browser.saveLoopCopy(path));
    EXPECT_FALSE(browser.saveLoopCopy(file));
    ASSERT_TRUE(browser.openSound(path));
    EXPECT_EQ(cue->value(), 5512);
    EXPECT_EQ(seek->value(), 0);
    EXPECT_TRUE(loop->isChecked());
    const auto screenshots = qEnvironmentVariable("GAMS_TOOL_PAGE_SCREENSHOTS");
    if (!screenshots.isEmpty()) {
        QTest::qWait(150);
        EXPECT_TRUE(browser.grab().save(QDir(screenshots).filePath("sound-browser.png")));
    }
    EXPECT_FALSE(browser.openSound(file, "stale"));
    EXPECT_EQ(browser.findChild<QLabel*>("soundTitle")->text(), "wind_loop.wav");
    EXPECT_TRUE(browser.openSound(file));
    EXPECT_EQ(cue->value(), 0);
    EXPECT_FALSE(loop->isChecked());
}
TEST(SoundBrowser, MutedPlaybackWrapsAndStopsWhenHidden) {
    QTemporaryDir tmp;
    SoundBrowser browser;
    browser.show();
    ASSERT_TRUE(browser.openSound(tone(tmp)));
    browser.findChild<QSlider*>("soundVolume")->setValue(0);
    auto* seek = browser.findChild<QSlider*>("soundSeek");
    auto* start = browser.findChild<QPushButton*>("soundPlay");
    browser.findChild<QSpinBox*>("soundCue")->setValue(11025);
    browser.findChild<QCheckBox*>("soundLoop")->setChecked(true);
    seek->setValue(21600);
    start->click();
    if (start->text() != "暂停") {
        EXPECT_FALSE(browser.findChild<QLabel*>("soundStatus")->text().isEmpty());
        GTEST_SKIP() << "No audio output available";
    }
    EXPECT_TRUE(QTest::qWaitFor([&] { return seek->value() >= 11025 && seek->value() < 18000; }, 2000));
    start->click();
    int paused = seek->value();
    QTest::qWait(80);
    EXPECT_EQ(seek->value(), paused);
    start->click();
    browser.hide();
    EXPECT_EQ(start->text(), "播放");
    browser.show();
    browser.findChild<QCheckBox*>("soundLoop")->setChecked(false);
    seek->setValue(21400);
    start->click();
    EXPECT_TRUE(QTest::qWaitFor([&] { return seek->value() == 0 && start->text() == "播放"; }, 2000));
}
} // namespace
