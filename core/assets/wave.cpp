#include "wave.h"
#include <QBuffer>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QtEndian>
namespace gams::assets {
namespace {
constexpr qint64 limit = 64 * 1024 * 1024;
}
Result<bool> validateWave(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error{"asset.wav", file.errorString(), path};
    return Wave::parse(file, path, nullptr);
}

Result<bool> Wave::parse(QIODevice& file, const QString& path, Wave* preview) {
    const Error invalid{"asset.wav", "WAV 的 RIFF/WAVE 文件头、音频格式或采样数据无效。", path};
    const auto header = file.read(12);
    if (header.size() != 12 || !header.startsWith("RIFF") || header.mid(8) != "WAVE")
        return invalid;
    const qint64 end = 8LL + qFromLittleEndian<quint32>(header.constData() + 4);
    if (end > file.size() || end < 12)
        return invalid;
    int maxCue = -1;
    bool format = false, samples = false;
    quint16 frameBytes = 0;
    // Skip unknown RIFF chunks and their even-byte padding without loading audio into memory.
    while (file.pos() < end) {
        if (end - file.pos() < 8)
            return invalid;
        const auto chunk = file.read(8);
        if (chunk.size() != 8)
            return invalid;
        const auto length = qFromLittleEndian<quint32>(chunk.constData() + 4);
        const qint64 next = file.pos() + length + (length & 1u);
        if (next > end)
            return invalid;
        if (chunk.startsWith("fmt ")) {
            if (format || length < 16)
                return invalid;
            const auto fmt = file.read(qMin<quint32>(length, 18));
            if (fmt.size() != qMin<quint32>(length, 18) || length == 17)
                return invalid;
            const auto tag = qFromLittleEndian<quint16>(fmt.constData());
            const auto channels = qFromLittleEndian<quint16>(fmt.constData() + 2);
            const auto rate = qFromLittleEndian<quint32>(fmt.constData() + 4);
            const auto align = qFromLittleEndian<quint16>(fmt.constData() + 12);
            if (!tag || !channels || !rate || !align)
                return invalid;
            if (length >= 18 && 18u + qFromLittleEndian<quint16>(fmt.constData() + 16) > length)
                return invalid;
            if (tag == 1 || tag == 3) {
                const auto bits = qFromLittleEndian<quint16>(fmt.constData() + 14);
                const auto byteRate = qFromLittleEndian<quint32>(fmt.constData() + 8);
                if (!bits || channels * ((bits + 7u) / 8u) != align || quint64(rate) * align != byteRate)
                    return invalid;
                frameBytes = align;
            }
            if (preview) {
                const auto bits = qFromLittleEndian<quint16>(fmt.constData() + 14);
                if (tag != 1 || channels > 2 || (bits != 8 && bits != 16) || rate < 1000 || rate > 200000)
                    return Error{"wave.codec", "仅支持 8/16 位单声道或双声道 PCM WAV（1000–200000 Hz）。",
                                 path};
                preview->rate_ = int(rate);
                preview->channels_ = channels;
                preview->bits_ = bits;
            }
            format = true;
        } else if (chunk.startsWith("data")) {
            if (!format || !length || (frameBytes && length % frameBytes))
                return invalid;
            if (preview) {
                if (samples)
                    return invalid;
                preview->dataOffset = int(file.pos());
                preview->dataSize = int(length);
                preview->frames_ = int(length / frameBytes);
            }
            samples = true;
        } else if (preview && chunk.startsWith("cue ")) {
            const Error broken{"wave.cue", "WAV 的 Cue 点无效或不指向 PCM 采样。", path};
            if (preview->firstPoint || length < 4)
                return broken;
            const auto count = qFromLittleEndian<quint32>(file.read(4).constData());
            if (!count || count > 65536 || 4ULL + 24ULL * count != length)
                return broken;
            preview->firstPoint = int(file.pos());
            preview->count_ = int(count);
            for (quint32 i = 0; i < count; ++i) {
                const auto point = file.read(24);
                if (point.size() != 24 || point.mid(8, 4) != "data" ||
                    qFromLittleEndian<quint64>(point.constData() + 12) != 0)
                    return broken;
                const auto frame = qFromLittleEndian<quint32>(point.constData() + 20);
                if (frame >= quint32(preview->bytes.size()))
                    return broken;
                if (!i)
                    preview->cue_ = int(frame);
                maxCue = qMax(maxCue, int(frame));
            }
        }
        if (!file.seek(next))
            return invalid;
    }
    if (!format || !samples)
        return invalid;
    if (preview && maxCue >= preview->frames_)
        return Error{"wave.cue", "Cue 点超出了声音长度。", path};
    return true;
}

Result<Wave> Wave::open(const QString& path, const QString& expectedHash) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error{"asset.wav", file.errorString(), path};
    if (file.size() > limit)
        return Error{"wave.size", "声音浏览器最多打开 64 MiB 的 WAV。", path};
    Wave wave;
    wave.bytes = file.read(file.size());
    if (wave.bytes.size() > limit || wave.bytes.size() != file.size() || file.error() != QFileDevice::NoError)
        return Error{"wave.read", "读取 WAV 失败，请重新打开。", path};
    if (!expectedHash.isEmpty() &&
        QCryptographicHash::hash(wave.bytes, QCryptographicHash::Sha256).toHex() != expectedHash.toLatin1())
        return Error{"wave.changed", "WAV 文件已改动，请刷新资源索引。", path};
    QBuffer buffer(&wave.bytes);
    buffer.open(QIODevice::ReadOnly);
    auto parsed = parse(buffer, path, &wave);
    if (!parsed)
        return parsed.error();
    return wave;
}

Result<bool> Wave::saveLoopCopy(const QString& destination, int frame) const {
    if (frame < 0 || frame >= frames_)
        return Error{"wave.cue", "Cue 点超出了声音长度。", destination};
    if (QFileInfo(destination).suffix().compare("wav", Qt::CaseInsensitive) != 0 ||
        QFileInfo::exists(destination))
        return Error{"wave.destination", "请选择新的 WAV 文件名，已有文件不会被覆盖。", destination};
    auto out = bytes;
    int point = firstPoint;
    if (!point) {
        if (bytes.size() > limit - 36)
            return Error{"wave.size", "添加 Cue 后会超过声音浏览器的 64 MiB 上限。", destination};
        // One cue record referring to the data chunk. Both positions are in sample frames, not bytes.
        QByteArray chunk(36, 0);
        chunk.replace(0, 4, "cue ");
        qToLittleEndian<quint32>(28, chunk.data() + 4);
        qToLittleEndian<quint32>(1, chunk.data() + 8);
        qToLittleEndian<quint32>(1, chunk.data() + 12);
        chunk.replace(20, 4, "data");
        out.insert(dataOffset - 8, chunk);
        point = dataOffset - 8 + 12;
        qToLittleEndian<quint32>(qFromLittleEndian<quint32>(bytes.constData() + 4) + 36, out.data() + 4);
    }
    qToLittleEndian<quint32>(frame, out.data() + point + 4);
    qToLittleEndian<quint32>(frame, out.data() + point + 20);
    QTemporaryFile temp(destination + ".XXXXXX");
    if (!temp.open() || temp.write(out) != out.size() || !temp.flush() || !temp.rename(destination))
        return Error{"wave.write", temp.errorString(), destination};
    temp.setAutoRemove(false);
    return true;
}
} // namespace gams::assets
