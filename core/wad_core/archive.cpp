#include "archive.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#endif

namespace gams::wad {
namespace {
using View = QByteArrayView;
template <class T> T read(View v, qsizetype p) { return qFromLittleEndian<T>(v.data() + p); }
QString name16(View bytes) {
    auto n = bytes.first(16);
    int end = int(n.indexOf('\0'));
    return QString::fromLatin1(end < 0 ? n : n.first(end));
}
Error invalid(const QString& reason) { return {"WAD_INVALID", reason, "WAD3"}; }
QByteArray snapshotDigest(QByteArray& bytes) {
#ifdef Q_OS_WIN
    // Archive reads are bounded to 256 MiB. CNG uses the system SHA-256 implementation.
    QByteArray digest(32, Qt::Uninitialized);
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(bytes.data()),
                   ULONG(bytes.size()), reinterpret_cast<PUCHAR>(digest.data()), ULONG(digest.size())) >= 0)
        return digest.toHex();
#endif
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}
} // namespace
Result<Miptex> inspectMip(View tex) {
    if (tex.size() < 40)
        return invalid("Truncated miptex header");
    Miptex m;
    m.width = read<qint32>(tex, 16);
    m.height = read<qint32>(tex, 20);
    if (m.width < 8 || m.height < 8 || m.width > 4096 || m.height > 4096)
        return invalid("Unsupported miptex dimensions");
    qint64 end = 40;
    for (int i = 0; i < 4; ++i) {
        qint64 offset = read<quint32>(tex, 24 + i * 4);
        if (offset < end)
            return invalid("Overlapping or unordered mip levels");
        end = offset + qint64(m.width >> i) * (m.height >> i);
        if (end > tex.size())
            return invalid("Mip level extends beyond entry");
        m.offsets[i] = int(offset);
    }
    if (end + 770 > tex.size() || read<quint16>(tex, end) != 256)
        return invalid("Missing or invalid 256-color palette");
    m.paletteOffset = int(end + 2);
    return m;
}
Result<QList<Entry>> directory(View bytes) {
    if (bytes.size() < 12 || bytes.first(4) != "WAD3")
        return invalid("Expected WAD3 header");
    int count = read<qint32>(bytes, 4), table = read<qint32>(bytes, 8);
    qint64 tableEnd = table + 32LL * count;
    if (count < 0 || count > 65536 || table < 12 || tableEnd > bytes.size())
        return invalid("Invalid WAD3 directory range");
    QList<Entry> result;
    result.reserve(count);
    for (int i = 0; i < count; ++i) {
        View row = bytes.sliced(table + 32LL * i, 32);
        Entry e;
        e.name = name16(row.sliced(16));
        e.type = quint8(row[12]);
        e.compression = quint8(row[13]);
        e.offset = read<qint32>(row, 0);
        e.diskSize = read<qint32>(row, 4);
        e.size = read<qint32>(row, 8);
        qint64 end = qint64(e.offset) + e.diskSize;
        e.rangeValid = e.offset >= 12 && e.diskSize >= 0 && e.size >= 0 && end <= bytes.size() &&
                       !(e.diskSize && e.offset < tableEnd && end > table);
        if (!e.rangeValid)
            e.problem = "Invalid entry range";
        else if (e.type != 0x43)
            e.problem = QString("Unsupported lump type 0x%1").arg(e.type, 2, 16, QChar('0'));
        else if (e.compression)
            e.problem = "Compressed entry unsupported";
        else if (e.size != e.diskSize)
            e.problem = "Uncompressed entry size mismatch";
        else {
            auto tex = bytes.sliced(e.offset, e.diskSize);
            auto checked = inspectMip(tex);
            if (!checked)
                e.problem = checked.error().message;
            else if (name16(tex).compare(e.name, Qt::CaseInsensitive) != 0)
                e.problem = "Directory and texture names differ";
            else
                e.mip = checked.value();
        }
        result.append(std::move(e));
    }
    return result;
}
Result<QByteArray> readPackedWad(const QString& pak, const QString& name) {
    QFile file(pak);
    const Error invalid{"pak.wad", "无法从 PAK 读取指定的 WAD。", pak};
    if (name != QFileInfo(name).fileName() || !name.endsWith(".wad", Qt::CaseInsensitive) ||
        !file.open(QIODevice::ReadOnly)) return invalid;
    auto header = file.read(12);
    auto u32 = [](const QByteArray& data, int offset) {
        return qFromLittleEndian<quint32>(data.constData() + offset);
    };
    if (header.size() != 12 || !header.startsWith("PACK")) return invalid;
    const qint64 start = u32(header,4), size = u32(header,8);
    if (start < 12 || start + size > file.size() || size % 64 || size > 64 * 65536 || !file.seek(start))
        return invalid;
    const auto index = file.read(size);
    if (index.size() != size) return invalid;
    for (int offset = 0; offset < size; offset += 64) {
        auto entry = index.mid(offset,56);
        entry.truncate(qstrlen(entry.constData()));
        if (QString::fromLatin1(entry).compare(name,Qt::CaseInsensitive)) continue;
        const qint64 position = u32(index,offset+56), length = u32(index,offset+60);
        if (position < 12 || length < 12 || length > maxBytes || position + length > file.size() ||
            (position < start + size && position + length > start) || !file.seek(position)) return invalid;
        auto bytes = file.read(length);
        if (bytes.size() == length && bytes.startsWith("WAD3")) return bytes;
        return invalid;
    }
    return invalid;
}
Result<Archive> Archive::readChecked(const QString& path, qint64 budget, bool hashSnapshot) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return Error{"WAD_OPEN", file.errorString(), path};
    const qint64 size = file.size();
    if (size < 0 || size > std::min(budget, maxBytes))
        return Error{"WAD_LIMIT", "WAD byte budget exceeded", path};
    Archive a;
    a.source = QFileInfo(path).absoluteFilePath();
    a.bytes = file.read(size + 1);
    if (size != a.bytes.size() || size != file.size())
        return Error{"WAD_READ", "Incomplete or changing WAD file", path};
    auto d = directory(a.bytes);
    if (!d)
        return Error{d.error().code, d.error().message, path};
    a.items = d.value();
    if (hashSnapshot) a.hash = snapshotDigest(a.bytes);
    return a;
}
Result<Archive> Archive::open(const QString& path, qint64 budget) {
    return readChecked(path, budget, true);
}
Result<int> Archive::previewableCount(const QString& path) {
    const auto result = readChecked(path, maxBytes, false);
    if (!result) return result.error();
    const auto& entries = result.value().items;
    return int(std::count_if(entries.cbegin(), entries.cend(), [](const auto& e) { return e.previewable(); }));
}
static Result<QImage> indexedImage(View bytes, const Miptex& mip, int level, bool masked) {
    if (level < 0 || level > 3)
        return invalid("Invalid entry or mip selection");
    const int w = mip.width >> level, h = mip.height >> level;
    QImage result(w, h, QImage::Format_Indexed8);
    if (result.isNull())
        return invalid("Image allocation failed");
    auto raw = reinterpret_cast<const uchar*>(bytes.data());
    auto pal = raw + mip.paletteOffset;
    QList<QRgb> colors;
    colors.reserve(256);
    for (int i = 0; i < 256; ++i)
        colors.append(qRgba(pal[3 * i], pal[3 * i + 1], pal[3 * i + 2],
                            masked && i == 255 && bytes.front() == '{' ? 0 : 255));
    result.setColorTable(colors);
    for (int y = 0; y < h; ++y)
        std::memcpy(result.scanLine(y), raw + mip.offsets[level] + y * w, size_t(w));
    return result;
}
Result<QImage> decodeMip(View bytes, int level, bool masked) {
    const auto checked = inspectMip(bytes);
    if (!checked) return checked.error();
    return indexedImage(bytes, checked.value(), level, masked);
}
Result<QImage> Archive::image(int entry, int level, bool masked) const {
    if (entry < 0 || entry >= items.size())
        return invalid("Invalid entry or mip selection");
    const auto& e = items[entry];
    if (!e.previewable())
        return invalid(e.problem);
    return indexedImage(View(bytes).sliced(e.offset, e.diskSize), e.mip, level, masked);
}
QByteArray Archive::entryHash(int index) const {
    if (index < 0 || index >= items.size())
        return {};
    const auto& e = items[index];
    if (!e.rangeValid)
        return {};
    return QCryptographicHash::hash(View(bytes).sliced(e.offset, e.diskSize), QCryptographicHash::Sha256)
        .toHex();
}
} // namespace gams::wad
