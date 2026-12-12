#pragma once
#include "core/project/result.h"
#include <QByteArray>
#include <QByteArrayView>
class QIODevice;
namespace gams::assets {
// The compiler checks the RIFF structure without loading sample data or requiring a playback codec.
Result<bool> validateWave(const QString& path);

class Wave {
  public:
    static Result<Wave> open(const QString& path, const QString& expectedHash = {});
    Result<bool> saveLoopCopy(const QString& destination, int frame) const;
    int rate() const { return rate_; }
    int channels() const { return channels_; }
    int bits() const { return bits_; }
    int frames() const { return frames_; }
    int cue() const { return cue_; }
    int cueCount() const { return count_; }
    QByteArrayView samples() const { return QByteArrayView(bytes).sliced(dataOffset, dataSize); }

  private:
    friend Result<bool> validateWave(const QString&);
    static Result<bool> parse(QIODevice& file, const QString& path, Wave* preview);
    QByteArray bytes;
    int rate_{}, channels_{}, bits_{}, frames_{}, dataOffset{}, dataSize{};
    int cue_ = -1, count_{}, firstPoint{};
};
} // namespace gams::assets
