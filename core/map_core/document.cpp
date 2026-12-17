#include "document.h"
#include "document_edit.h"
#include "source.h"
#include <QCryptographicHash>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#endif

namespace gams {
namespace {
bool horizontal(char c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f'; }
bool newline(char c) { return c == '\n' || c == '\r'; }
MapRegion combine(MapRegion a, MapRegion b) { return std::max(a, b); }
QString mapDigest(const QByteArray& bytes) {
#ifdef Q_OS_WIN
    // CNG's input parameter is read-only despite its non-const signature.
    // Do not detach shared snapshots. All MAP inputs are bounded to 128 MiB.
    if (bytes.size() >= 65536) {
        QByteArray digest(32, Qt::Uninitialized);
        auto* input = reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.constData()));
        if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, input, ULONG(bytes.size()),
                       reinterpret_cast<PUCHAR>(digest.data()), ULONG(digest.size())) >= 0)
            return QString::fromLatin1(digest.toHex());
    }
#endif
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}
} // namespace

Result<QByteArray> rewriteMapSpans(QByteArrayView source, qsizetype base, const MapReplacements& changes) {
    qint64 size = source.size();
    for (const auto& [span, bytes] : changes)
        size += bytes.size() - (span.end - span.begin);
    if (size > maxMapBytes)
        return Error{"map.edit", "结果超出 MAP 大小限制。", "MAP"};
    QByteArray out;
    out.reserve(size);
    qsizetype from = base;
    for (const auto& [span, bytes] : changes) {
        if (span.begin < from || span.end < span.begin || span.end > base + source.size())
            return Error{"map.edit", "固体编辑范围发生变化。", "MAP"};
        out.append(source.data() + (from - base), span.begin - from);
        out.append(bytes);
        from = span.end;
    }
    out.append(source.data() + (from - base), source.size() - (from - base));
    return out;
}

class MapParser {
  public:
    explicit MapParser(MapDocument& document) : doc(document), text(document.bytes_) {
        auto nul = text.indexOf('\0');
        if (nul >= 0)
            text = text.first(nul);
        if (text.startsWith("\xef\xbb\xbf"))
            pos = 3;
    }

    static Result<MapDocument> parseAppend(const MapDocument& source, int row, QByteArray bytes) {
        if (source.region_ != MapRegion::Known)
            return MapDocument::parseOwned(std::move(bytes));
        MapDocument edited;
        edited.bytes_ = std::move(bytes);
        MapParser parser(edited);
        const auto& owner = source.entities_.at(row);
        parser.pos = owner.span.end-1;
        // Everything before the insertion is unchanged. Charge the original
        // nodes against the same budget as run(), including the open owner.
        edited.entities_.reserve(source.entities_.size());
        for (int i=0;i<=row;++i) {
            const auto& entity = source.entities_.at(i);
            parser.nodes += 1 + entity.pairs.size() + entity.brushes.size();
            for (const auto& brush : entity.brushes) parser.nodes += brush.faces.size();
            edited.entities_.append(entity);
        }
        // Read the new block in the final byte buffer so offsets are absolute.
        // Reparse following entities rather than relocating nested spans.
        auto suffix = parser.readEntity(owner.span.begin);
        if (parser.exhausted) return Error{"map.budget", "MAP syntax node budget exceeded", "MAP"};
        if (suffix.region!=MapRegion::Known || !suffix.pairs.isEmpty() ||
            suffix.span.end!=owner.span.end+(edited.bytes_.size()-source.bytes_.size()))
            return Error{"brush.edit","固体改动无法重新读取。","MAP"};
        auto& target = edited.entities_.last();
        target.span.end = suffix.span.end;
        target.brushes.append(std::move(suffix.brushes));
        if (!parser.run()) return Error{"map.budget", "MAP syntax node budget exceeded", "MAP"};
        edited.sha256_ = mapDigest(edited.bytes_);
        return edited;
    }

    bool run() {
        trivia();
        while (!done() && !exhausted) {
            const auto start = pos;
            if (take('{')) {
                if (!reserveNode())
                    break;
                auto entity = readEntity(start);
                doc.region_ = combine(doc.region_, entity.region);
                doc.entities_.append(std::move(entity));
            } else if (take('}')) {
                note(MapRegion::Damaged, start, pos, "map.unexpected_close");
            } else {
                unknown(start);
            }
            trivia();
        }
        if (text.size() < doc.bytes_.size())
            note(MapRegion::Damaged, text.size(), doc.bytes_.size(), "map.nul");
        if (doc.entities_.isEmpty() && doc.diagnostics_.isEmpty())
            note(MapRegion::Damaged, pos, pos, "map.no_entities");
        return !exhausted;
    }

  private:
    MapDocument& doc;
    QByteArrayView text;
    qsizetype pos{}, nodes{};
    bool exhausted{};
    bool done() const { return pos >= text.size(); }
    char peek() const { return done() ? '\0' : text[pos]; }
    bool take(char c) {
        if (peek() != c || done())
            return false;
        ++pos;
        return true;
    }
    bool reserveNode() {
        exhausted = ++nodes > maxMapNodes;
        return !exhausted;
    }
    void spaces() {
        while (horizontal(peek()))
            ++pos;
    }
    bool comment() const {
        return peek() == '/' && pos + 1 < text.size() && (text[pos + 1] == '/' || text[pos + 1] == '*');
    }
    void skipComment() {
        if (text[pos + 1] == '*') {
            const auto start = pos;
            const auto close = text.indexOf("*/", pos + 2);
            if (close < 0) {
                pos = text.size();
                note(MapRegion::Damaged, start, pos, "map.unclosed_comment");
            } else {
                pos = close + 2;
            }
            return;
        }
        while (!done() && !newline(peek()))
            ++pos;
    }
    void trivia() {
        for (;;) {
            spaces();
            if (comment()) {
                skipComment();
                continue;
            }
            if (!newline(peek()))
                return;
            ++pos;
        }
    }
    MapRegion note(MapRegion state, qsizetype start, qsizetype end, QString code) {
        doc.region_ = combine(doc.region_, state);
        if (reserveNode())
            doc.diagnostics_.append({state, {start, end}, std::move(code)});
        return state;
    }

    // GoldSrc path backslashes are literal. Delimiters and comments inside quotes are data.
    bool quoted(MapSpan& payload) {
        if (!take('"'))
            return false;
        const auto start = pos;
        while (!done() && peek() != '"' && !newline(peek()))
            ++pos;
        payload = {start, pos};
        if (take('"'))
            return true;
        pos = text.size(); // An unclosed string makes subsequent structural braces ambiguous.
        return false;
    }

    // Consume an unsupported statement including an optional balanced extension block.
    // Retain the parent's closing brace for its caller. No recursion on unknown nesting.
    MapRegion unknown(qsizetype start, MapRegion state = MapRegion::Opaque) {
        qsizetype depth = 0;
        while (!done()) {
            if (peek() == '/' && pos + 1 < text.size() && text[pos + 1] == '*') {
                skipComment();
                continue;
            }
            if (comment() || newline(peek())) {
                if (depth == 0) {
                    const auto end = pos;
                    trivia();
                    if (peek() != '{')
                        return note(state, start, end,
                                    state == MapRegion::Opaque ? "map.opaque" : "map.face_syntax");
                } else {
                    trivia();
                }
                continue;
            }
            if (peek() == '"') {
                MapSpan ignored;
                if (!quoted(ignored))
                    return note(MapRegion::Damaged, start, pos, "map.unclosed_quote");
            } else if (take('{')) {
                ++depth;
            } else if (peek() == '}') {
                if (depth == 0)
                    break;
                ++pos;
                if (--depth == 0)
                    break;
            } else {
                ++pos;
            }
        }
        if (depth != 0)
            return note(MapRegion::Damaged, start, pos, "map.unclosed_extension");
        return note(state, start, pos, state == MapRegion::Opaque ? "map.opaque" : "map.face_syntax");
    }

    MapEntity readEntity(qsizetype start) {
        MapEntity entity;
        trivia();
        while (!done() && peek() != '}' && !exhausted) {
            const auto begin = pos;
            if (take('{')) {
                if (!reserveNode())
                    break;
                auto brush = readBrush(begin);
                entity.region = combine(entity.region, brush.region);
                entity.brushes.append(std::move(brush));
            } else if (peek() == '"') {
                MapPair pair;
                if (!quoted(pair.key)) {
                    entity.region = note(MapRegion::Damaged, begin, pos, "map.unclosed_quote");
                    break;
                }
                const auto afterKey = pos;
                trivia();
                if (peek() != '"') {
                    entity.region = note(MapRegion::Damaged, begin, afterKey, "map.missing_value");
                    continue;
                }
                const auto valueStart = pos;
                if (!quoted(pair.value)) {
                    entity.region = note(MapRegion::Damaged, valueStart, pos, "map.unclosed_quote");
                    break;
                }
                pair.span = {begin, pos};
                if (!reserveNode())
                    break;
                entity.pairs.append(pair);
            } else {
                entity.region = combine(entity.region, unknown(begin));
            }
            trivia();
        }
        if (!take('}'))
            entity.region = note(MapRegion::Damaged, start, pos, "map.unclosed_entity");
        entity.span = {start, pos};
        return entity;
    }

    bool number(double& out) {
        spaces();
        const auto start = pos;
        // Common MAP coordinates and axes are short signed integers. Scan
        // them once, accepting only a complete token. Up to 15 decimal
        // digits fit exactly in a double, including the integer numerator
        // and denominator of short fixed-point values.
        const bool negative = take('-');
        const auto digits = pos;
        quint64 value = 0, divisor = 1;
        while (pos - digits < 15 && peek() >= '0' && peek() <= '9') {
            value = value * 10 + (peek() - '0');
            ++pos;
        }
        if (pos > digits && peek() == '.' && pos - digits < 15) {
            ++pos;
            while (pos - digits <= 15 && peek() >= '0' && peek() <= '9') {
                value = value * 10 + (peek() - '0');
                divisor *= 10;
                ++pos;
            }
        }
        auto delimiter = [&] {
            const auto c = peek();
            return done() || horizontal(c) || newline(c) || c == ')' || c == ']' ||
                   c == '(' || c == '[' || c == '{' || c == '}' || c == '"' || comment();
        };
        if (pos > digits && delimiter()) {
            out = divisor == 1 ? double(value) : double(value) / double(divisor);
            if (negative) out = -out;
            return true;
        }
        // Keep Qt's lexical and range checks for exponents, long or
        // malformed tokens. Include the entire prefix scanned above.
        while (!delimiter()) ++pos;
        if (pos == start || pos - start > 96)
            return false;
        bool ok = false;
        out = text.sliced(start, pos - start).toDouble(&ok);
        return ok && std::isfinite(out);
    }
    bool vector(char open, char close, std::array<double, 3>& xyz, double* fourth = nullptr) {
        spaces();
        if (!take(open))
            return false;
        for (auto& component : xyz)
            if (!number(component))
                return false;
        if (fourth && !number(*fourth))
            return false;
        spaces();
        return take(close);
    }
    bool face(MapFace& result) {
        result.span.begin = pos;
        for (auto& point : result.points)
            if (!vector('(', ')', point))
                return false;
        spaces();
        if (peek() == '"') {
            if (!quoted(result.texture))
                return false;
        } else {
            result.texture.begin = pos;
            while (!done() && !newline(peek()) && !horizontal(peek()) && peek() != '}' && peek() != '[' &&
                   peek() != '"' && !comment())
                ++pos;
            result.texture.end = pos;
        }
        if (result.texture.begin == result.texture.end)
            return false;
        spaces();
        if (peek() == '[') {
            result.projection = MapProjection::Valve220;
            for (size_t i = 0; i < 2; ++i)
                if (!vector('[', ']', result.axes[i], &result.shift[i]))
                    return false;
        } else if (!number(result.shift[0]) || !number(result.shift[1])) {
            return false;
        }
        if (!number(result.rotation) || !number(result.scale[0]) || !number(result.scale[1]))
            return false;
        result.span.end = pos;
        return true;
    }
    MapBrush readBrush(qsizetype start) {
        MapBrush brush;
        trivia();
        while (!done() && peek() != '}' && !exhausted) {
            const auto begin = pos;
            if (peek() == '(') {
                MapFace parsed;
                if (!face(parsed)) {
                    brush.region = combine(brush.region, unknown(begin, MapRegion::Damaged));
                } else {
                    spaces();
                    if (!done() && !newline(peek()) && peek() != '}' && !comment()) {
                        brush.region = combine(brush.region, unknown(begin));
                    } else if (reserveNode()) {
                        brush.faces.append(parsed);
                    }
                }
            } else {
                brush.region = combine(brush.region, unknown(begin));
            }
            trivia();
        }
        if (!take('}'))
            brush.region = note(MapRegion::Damaged, start, pos, "map.unclosed_brush");
        brush.span = {start, pos};
        return brush;
    }
};

Result<MapDocument> appendMapBrushes(const MapDocument& source, int row, const QByteArray& block) {
    if (row<0 || row>=source.entities().size() || source.entities().at(row).region!=MapRegion::Known)
        return Error{"brush.edit","无法编辑未解析的实体。","MAP"};
    auto bytes = source.originalBytes();
    if (block.size()>maxMapBytes-bytes.size()-2)
        return Error{"source.size", "MAP exceeds 128 MiB inspection limit", "MAP"};
    bytes.insert(source.entities().at(row).span.end-1, "\n"+block+"\n");
    return MapParser::parseAppend(source,row,std::move(bytes));
}

QByteArrayView MapDocument::view(MapSpan span) const {
    if (span.begin < 0 || span.end < span.begin || span.end > bytes_.size())
        return {};
    return QByteArrayView(bytes_).sliced(span.begin, span.end - span.begin);
}

Result<MapDocument> MapDocument::parseOwned(QByteArray bytes) {
    MapDocument doc;
    doc.bytes_ = std::move(bytes);
    if (!MapParser(doc).run())
        return Error{"map.budget", "MAP syntax node budget exceeded", "MAP"};
    doc.sha256_ = mapDigest(doc.bytes_);
    return doc;
}

Result<MapDocument> MapDocument::parse(QByteArrayView bytes) {
    if (bytes.size() > maxMapBytes)
        return Error{"source.size", "MAP exceeds 128 MiB inspection limit", "MAP"};
    return parseOwned(QByteArray(bytes.data(), bytes.size()));
}

Result<MapDocument> MapDocument::read(const QString& path) {
    auto bytes = readMapBytes(path);
    if (!bytes)
        return bytes.error();
    return parseOwned(bytes.value());
}
} // namespace gams
