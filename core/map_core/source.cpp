#include "source.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
namespace gams {
qsizetype sourceLineBreaks(QByteArrayView text) {
    return text.count('\n') + text.count('\r') - text.count("\r\n");
}

Result<QString> hashFile(const QString& path) {
    QFile f(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!f.open(QIODevice::ReadOnly) || !hash.addData(&f) || f.error() != QFile::NoError)
        return Error{"source.read", f.errorString(), path};
    return QString::fromLatin1(hash.result().toHex());
}
Result<std::optional<WadField>> worldWads(const QByteArray& b) {
    qsizetype p = b.startsWith("\xef\xbb\xbf") ? 3 : 0;
    auto skip = [&] {
        while (p < b.size()) {
            if (QByteArrayView(" \t\r\n").contains(b[p])) {
                ++p;
                continue;
            }
            if (p + 1 < b.size() && b[p] == '/' && b[p + 1] == '/') {
                while (p < b.size() && b[p] != '\n' && b[p] != '\r')
                    ++p;
                continue;
            }
            if (p + 1 < b.size() && b[p] == '/' && b[p + 1] == '*') {
                const auto end = b.indexOf("*/", p + 2);
                p = end < 0 ? b.size() : end + 2;
                continue;
            }
            break;
        }
    };
    auto quoted = [&](qsizetype& start, QByteArray& token) {
        if (p >= b.size() || b[p++] != '"')
            return false;
        start = p;
        while (p < b.size() && b[p] != '"' && b[p] != '\0' && b[p] != '\r' && b[p] != '\n')
            ++p;
        if (p >= b.size() || b[p] != '"')
            return false;
        token = b.mid(start, p - start);
        ++p;
        return true;
    };
    const Error bad{"map.worldspawn", "Cannot reliably parse first worldspawn entity", "MAP"};
    skip();
    if (p >= b.size() || b[p++] != '{')
        return bad;
    std::optional<WadField> field;
    bool world = false, closed = false;
    while (true) {
        skip();
        if (p >= b.size())
            break;
        if (b[p] == '}') {
            ++p;
            closed = true;
            break;
        }
        if (b[p] == '{') {
            int depth = 0;
            do {
                skip();
                if (p >= b.size())
                    return bad;
                if (b[p] == '"') {
                    qsizetype start;
                    QByteArray t;
                    if (!quoted(start, t))
                        return bad;
                    continue;
                }
                if (b[p] == '{')
                    ++depth;
                if (b[p] == '}')
                    --depth;
                ++p;
            } while (depth);
            continue;
        }
        qsizetype start = 0;
        QByteArray key, val;
        if (!quoted(start, key))
            return bad;
        skip();
        if (!quoted(start, val))
            return bad;
        if (key == "classname")
            world = (val == "worldspawn");
        if (key == "wad") {
            if (field)
                return bad;
            QStringDecoder decoder(QStringDecoder::Utf8);
            QString decoded = decoder.decode(val);
            if (decoder.hasError())
                decoded = QString::fromLocal8Bit(val);
            field = WadField{start, val.size(), decoded.split(';', Qt::SkipEmptyParts)};
        }
    }
    if (!world || !closed)
        return bad;
    return field;
}
Result<QByteArray> readMapBytes(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return Error{"source.read", f.errorString(), path};
    const qint64 size = f.size();
    if (size < 0 || size > maxMapBytes)
        return Error{"source.size", "MAP exceeds 128 MiB inspection limit", path};
    const auto data = f.read(size + 1);
    if (data.size() != size || f.size() != size || f.error() != QFile::NoError)
        return Error{"source.read", "MAP read failed", path};
    return data;
}
Result<MapSourceInfo> mapInfo(const QString& path) {
    auto read = readMapBytes(path);
    if (!read)
        return read.error();
    const auto& data = read.value();
    const QFileInfo info(path);
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    [[maybe_unused]] const QString decoded = decoder.decode(data);
    const QString encoding = decoder.hasError()                ? "Unknown (non-UTF-8)"
                             : data.startsWith("\xef\xbb\xbf") ? "UTF-8 BOM"
                                                               : "UTF-8 compatible";
    auto refs = worldWads(data);
    return MapSourceInfo{
        info.absoluteFilePath(),
        QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()),
        encoding,
        data.size(),
        info.lastModified().toUTC(),
        refs ? refs.value() : std::nullopt};
}
} // namespace gams
