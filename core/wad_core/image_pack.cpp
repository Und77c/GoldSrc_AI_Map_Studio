#include "archive.h"
#include <QCryptographicHash>
#include <QtEndian>
#include <utility>

namespace gams::wad {
namespace {
// The WAD directory gives absolute offsets. The space before the first lump
// carries a versioned format tag and a checksum, never an extra texture entry.
constexpr QByteArrayView tag("GAMS-IMAGES-01\r\n");
constexpr int digestAt = 12 + tag.size();
constexpr int firstLump = digestAt + 32;
QByteArray digest(QByteArrayView bytes) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(bytes.first(digestAt));
    hash.addData(bytes.sliced(firstLump));
    return hash.result();
}
}
bool ImagePack::marked(QByteArrayView bytes) {
    return bytes.size() >= digestAt && bytes.first(4) == "WAD3" && bytes.sliced(12,tag.size()) == tag;
}
bool ImagePack::verified(QByteArrayView bytes) {
    return marked(bytes) && bytes.size() >= firstLump && bytes.sliced(digestAt,32) == digest(bytes);
}

Result<bool> ImagePack::append(QByteArrayView bytes, const QString& omit, bool skipIdentical) {
    const auto entries = directory(bytes);
    if (!entries) return entries.error();
    if (data_.isEmpty()) data_ = QByteArray(firstLump,'\0');
    for (const auto& entry : entries.value()) {
        if (!entry.previewable() || !validImageTextureName(entry.name))
            return Error{"wad.image", "无效的自定义纹理。",entry.name};
        if (!entry.name.compare(omit,Qt::CaseInsensitive)) continue;
        const auto key = entry.name.toUpper();
        if (const auto prior = names_.constFind(key); prior!=names_.cend()) {
            // A live draft can still reference the staged image after a previous merge.
            if (skipIdentical && QByteArrayView(data_).sliced(prior->first,prior->second)==
                                     bytes.sliced(entry.offset,entry.size)) continue;
            return Error{"wad.duplicate", "自定义纹理包中存在重名纹理。",entry.name};
        }
        if (names_.size() >= 65536 || data_.size()+entry.size+table_.size()+32 > maxBytes)
            return Error{"wad.limit", "自定义纹理包超过大小限制。",entry.name};
        names_.insert(key,{data_.size(),entry.size});
        QByteArray row(32,'\0');
        qToLittleEndian<quint32>(quint32(data_.size()),row.data());
        qToLittleEndian<quint32>(entry.size,row.data()+4);
        qToLittleEndian<quint32>(entry.size,row.data()+8);
        row[12] = 0x43;
        row.replace(16,16,entry.name.toLatin1().leftJustified(16,'\0'));
        table_.append(row);
        data_.append(bytes.sliced(entry.offset,entry.size));
    }
    return true;
}

QByteArray ImagePack::finish() {
    if (empty()) return {};
    data_.replace(0,4,"WAD3");
    qToLittleEndian<quint32>(quint32(table_.size()/32),data_.data()+4);
    qToLittleEndian<quint32>(quint32(data_.size()),data_.data()+8);
    data_.replace(12,tag.size(),tag.toByteArray());
    data_.append(table_);
    data_.replace(digestAt,32,digest(data_));
    table_.clear();
    names_.clear();
    return std::exchange(data_,{});
}
} // namespace gams::wad
