#pragma once
#include "core/assets/wave.h"
namespace gams {
// The source Wave must outlive playback. Destroy the voice before replacing the file.
class SoundOutput final {
  public:
    SoundOutput() = default;
    ~SoundOutput();
    SoundOutput(const SoundOutput&) = delete;
    SoundOutput& operator=(const SoundOutput&) = delete;
    bool start(const assets::Wave& sound, int first, int loop, int volume);
    void setVolume(int percent);
    qint64 played() const;

  private:
#ifdef Q_OS_WIN
    struct Native;
    Native* native = nullptr;
#endif
};
} // namespace gams
