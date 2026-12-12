#include "sound_output.h"
#ifdef Q_OS_WIN
#include <windows.h>
#include <xaudio2.h>
namespace gams {
struct SoundOutput::Native {
    HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* master = nullptr;
    IXAudio2SourceVoice* voice = nullptr;
    ~Native() {
        if (voice)
            voice->DestroyVoice();
        if (master)
            master->DestroyVoice();
        if (engine)
            engine->Release();
        if (SUCCEEDED(com))
            CoUninitialize();
    }
};
SoundOutput::~SoundOutput() { delete native; }
bool SoundOutput::start(const assets::Wave& sound, int first, int loop, int volume) {
    if (native || first < 0 || first >= sound.frames() || loop >= sound.frames())
        return false;
    native = new Native;
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = WORD(sound.channels());
    format.nSamplesPerSec = DWORD(sound.rate());
    format.wBitsPerSample = WORD(sound.bits());
    format.nBlockAlign = WORD(format.nChannels * format.wBitsPerSample / 8);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    if (FAILED(XAudio2Create(&native->engine)) ||
        FAILED(native->engine->CreateMasteringVoice(&native->master)) ||
        FAILED(native->engine->CreateSourceVoice(&native->voice, &format)))
        return false;
    setVolume(volume);
    XAUDIO2_BUFFER buffer{};
    buffer.pAudioData = reinterpret_cast<const BYTE*>(sound.samples().data());
    buffer.AudioBytes = UINT32(sound.samples().size());
    buffer.PlayBegin = first;
    buffer.PlayLength = sound.frames() - first;
    if (loop >= 0) {
        buffer.LoopBegin = loop;
        buffer.LoopLength = sound.frames() - loop;
        buffer.LoopCount = XAUDIO2_LOOP_INFINITE;
    } else
        buffer.Flags = XAUDIO2_END_OF_STREAM;
    return SUCCEEDED(native->voice->SubmitSourceBuffer(&buffer)) && SUCCEEDED(native->voice->Start());
}
void SoundOutput::setVolume(int percent) {
    if (native && native->voice)
        native->voice->SetVolume(qBound(0, percent, 100) / 100.0f);
}
qint64 SoundOutput::played() const {
    XAUDIO2_VOICE_STATE state{};
    native->voice->GetState(&state);
    return state.BuffersQueued ? qint64(state.SamplesPlayed) : -1;
}
} // namespace gams
#else
namespace gams {
SoundOutput::~SoundOutput() = default;
bool SoundOutput::start(const assets::Wave&, int, int, int) { return false; }
void SoundOutput::setVolume(int) {}
qint64 SoundOutput::played() const { return -1; }
} // namespace gams
#endif
