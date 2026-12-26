#include "document.h"
#include "document_edit.h"
#include "draft.h"
#include "brush_group.h"
#include "brush_mesh.h"
#include <charconv>
#include <future>
#include <thread>
#include "source.h"
#include <QCryptographicHash>
#include <QVarLengthArray>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <windows.h>
#include <bcrypt.h>
#endif

namespace gams {
namespace {
// Nearby faces repeat the same fractional coordinates and locked texture
// shifts. Cache the original 17-digit spelling per worker, never round it.
// Keep replacing old coordinates as the slice advances. A map can exhaust
// the first 4096 values in just a few tiles. Compare the exact key on hits.
struct DecimalCache {
    struct Entry { double value{}; QByteArray text; };
    QList<Entry> entries;
    const QByteArray& format(double value) {
        if (entries.isEmpty()) entries.resize(4096);
        auto& entry = entries[qHash(value) % entries.size()];
        if (entry.value!=value || entry.text.isEmpty()) {
            entry.value = value;
            entry.text = QByteArray::number(value,'g',17);
        }
        return entry.text;
    }
};
// One contiguous write per coordinate/UV group. The inline storage covers
// ordinary faces, while scientific notation can grow without truncation.
using NumericFields = QVarLengthArray<char,384>;
void appendNumber(NumericFields& out, double x, DecimalCache& decimals) {
    if (std::abs(x) <= 1.e15 && std::trunc(x)==x) {
        char buffer[24];
        const auto end = std::to_chars(buffer,buffer+sizeof(buffer),qint64(x)).ptr;
        out.append(buffer,end-buffer);
    } else {
        const auto& text = decimals.format(x);
        out.append(text.constData(),text.size());
    }
}
bool horizontal(char c) { return c == ' ' || c == '\t' || c == '\v' || c == '\f'; }
bool newline(char c) { return c == '\n' || c == '\r'; }
MapRegion combine(MapRegion a, MapRegion b) { return std::max(a, b); }
QString mapDigest(const QByteArray& bytes) {
#ifdef Q_OS_WIN
    // CNG's input parameter is read-only despite its non-const signature.
    // Do not detach shared snapshots. All MAP inputs are bounded to 768 MiB.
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

    static Result<MapDocument> parseWithBrushes(QByteArray bytes, const QHash<qsizetype,MapDocument>* fragments,
                                               const MapDocument* source = nullptr, const MapReplacements* changes = nullptr) {
        if (bytes.size()>maxMapBytes)
            return Error{"source.size", "MAP exceeds 768 MiB inspection limit", "MAP"};
        MapDocument result;
        result.bytes_ = std::move(bytes);
        MapParser parser(result);
        parser.checkedBrushes = fragments;
        if (source && changes && source->region()==MapRegion::Known && source->diagnostics().isEmpty()) {
            parser.previous = source;
            auto edit = changes->cbegin();
            qsizetype delta = 0;
            for (const auto& entity : source->entities()) {
                for (const auto& brush : entity.brushes) {
                    while (edit!=changes->cend() && edit->first.end<=brush.span.begin) {
                        delta += edit->second.size()-(edit->first.end-edit->first.begin);
                        ++edit;
                    }
                    if (edit==changes->cend() || edit->first.begin>=brush.span.end)
                        parser.unchanged.insert(brush.span.begin+delta,&brush);
                }
            }
        }
        if (!parser.run()) return Error{"map.budget", "MAP syntax node budget exceeded", "MAP"};
        result.sha256_ = mapDigest(result.bytes_);
        return result;
    }

    static Result<MapDocument> parsePoint(const MapDocument& source, int row, QByteArray bytes) {
        if (bytes.size()>maxMapBytes)
            return Error{"source.size", "MAP exceeds 768 MiB inspection limit", "MAP"};
        if (source.region_!=MapRegion::Known || row<0 || row>=source.entities_.size() ||
            !source.entities_.at(row).brushes.isEmpty())
            return MapDocument::parseOwned(std::move(bytes));
        const auto& old = source.entities_.at(row);
        const auto delta = bytes.size()-source.bytes_.size();
        const auto end = old.span.end+delta;
        const QByteArrayView original(source.bytes_), edited(bytes);
        if (end<=old.span.begin+1 || edited.first(old.span.begin+1)!=original.first(old.span.begin+1) ||
            edited.sliced(end-1)!=original.sliced(old.span.end-1) || edited.contains('\0'))
            return MapDocument::parseOwned(std::move(bytes));
        MapDocument result;
        result.bytes_ = std::move(bytes);
        MapParser parser(result);
        parser.pos = old.span.begin+1;
        auto point = parser.readEntity(old.span.begin);
        // The syntax budget is unchanged only when this is still one point
        // with the same number of fields and exactly the expected boundary.
        if (parser.exhausted || point.span.end!=end || point.region!=MapRegion::Known ||
            !result.diagnostics_.isEmpty() || !point.brushes.isEmpty() || point.pairs.size()!=old.pairs.size())
            return MapDocument::parseOwned(std::move(result.bytes_));
        result.entities_ = source.entities_;
        result.entities_[row] = std::move(point);
        auto shift = [delta](MapSpan& span) { span.begin+=delta; span.end+=delta; };
        if (delta) for (auto i=row+1;i<result.entities_.size();++i) {
            auto& entity = result.entities_[i];
            shift(entity.span);
            for (auto& pair : entity.pairs) {
                shift(pair.span);
                shift(pair.key);
                shift(pair.value);
            }
            for (auto& brush : entity.brushes) {
                shift(brush.span);
                for (auto& face : brush.faces) {
                    shift(face.span);
                    shift(face.texture);
                }
            }
        }
        result.sha256_ = mapDigest(result.bytes_);
        return result;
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
            parser.chargeEntity(entity);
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

    static Result<MapDocument> translateBlock(const MapDocument& source, qsizetype begin, qsizetype end,
                                               QVector3D delta, bool lock, bool append, QByteArrayView mask,
                                               const QHash<QUuid,QUuid>& groups,
                                               QVector3D scale = {1,1,1}, QVector3D pivot = {}) {
        const bool scaling = scale!=QVector3D(1,1,1);
        const Error invalid{"brush.edit",scaling ? "无法安全写入整组选区。" : "无法安全平移此组固体。","MAP"};
        if (source.region_!=MapRegion::Known || source.entities_.isEmpty()) return invalid;
        const auto& world = source.entities_.first();
        const auto& input = world.brushes;
        if (begin<0 || end<=begin || end>input.size() || (!mask.isEmpty() && mask.size()!=input.size()) ||
            (!append && !world.pairs.isEmpty() && world.pairs.last().span.end>input.first().span.begin))
            return invalid;
        std::array<double,3> offset{};
        for (int axis=0;axis<3;++axis) {
            if (!(scale[axis]>0) || !std::isfinite(scale[axis])) return invalid;
            const double anchor = pivot[axis];
            offset[axis] = delta[axis]+(anchor-anchor*scale[axis]);
            if (!std::isfinite(offset[axis])) return invalid;
        }
        MapDocument result;
        auto& bytes = result.bytes_;
        bytes.reserve(input[end-1].span.end-input[begin].span.begin+32);
        bytes.append('{');
        MapEntity entity;
        entity.brushes.reserve(end-begin);
        DecimalCache decimals;
        NumericFields fields;
        for (auto i=begin;i<end;++i) {
            const auto& brush = input[i];
            if (append) bytes.append('\n');
            else if (i) bytes.append(source.view({input[i-1].span.end,brush.span.begin}));
            MapBrush next;
            next.span.begin = bytes.size();
            if (!mask.isEmpty() && !mask[i]) {
                bytes.append(source.view(brush.span));
                const auto shift = next.span.begin-brush.span.begin;
                next.faces = brush.faces;
                if (shift) for (auto& f : next.faces) {
                    f.span.begin+=shift;
                    f.span.end+=shift;
                    f.texture.begin+=shift;
                    f.texture.end+=shift;
                }
            } else {
                if (brush.faces.size()<4 || brush.faces.size()>128) return invalid;
                auto from = brush.span.begin;
                if (append) {
                    const auto group = brushGroup(source.view(brush.span));
                    if (!group.isNull() && groups.contains(group)) {
                        bytes.append(withBrushGroup(source.view({from,brush.faces.first().span.begin}).toByteArray(),groups.value(group)));
                        from = brush.faces.first().span.begin;
                    }
                }
                next.faces.reserve(brush.faces.size());
                // Preserve every delimiter outside the rewritten numeric fields.
                // Record spans while writing the same round-trip decimals that
                // will be saved, instead of tokenising the entire slice again.
                for (const auto& f : brush.faces) {
                    if (f.projection!=MapProjection::Valve220) return invalid;
                    bytes.append(source.view({from,f.span.begin}));
                    auto face = f;
                    face.span.begin = bytes.size();
                    fields.clear();
                    for (auto& point : face.points) {
                        fields.append("( ",2);
                        for (int axis=0;axis<3;++axis) {
                            point[axis] = point[axis]*scale[axis]+offset[axis];
                            if (!std::isfinite(point[axis])) return invalid;
                            appendNumber(fields,point[axis],decimals);
                            fields.append(' ');
                        }
                        fields.append(") ",2);
                    }
                    bytes.append(fields.constData(),fields.size());
                    auto token = f.texture;
                    if (source.bytes_.at(token.begin-1)=='"') { --token.begin; ++token.end; }
                    const auto shift = bytes.size()-token.begin;
                    face.texture.begin+=shift;
                    face.texture.end+=shift;
                    if (!lock) bytes.append(source.view({token.begin,f.span.end}));
                    else {
                        bytes.append(source.view(token));
                        fields.clear();
                        auto uv = textureVectors(f,{});
                        for (int k=0;k<2;++k) {
                            if (scaling) {
                                // Apply the inverse transpose to the UV gradient.
                                // Keep the unnormalised gradient for the shift.
                                auto& direction = face.axes[k];
                                for (int a=0;a<3;++a) {
                                    uv[k][a] /= scale[a];
                                    direction[a] /= scale[a];
                                }
                                const auto length = std::hypot(direction[0],direction[1],direction[2]);
                                if (!std::isfinite(length) || length==0) return invalid;
                                for (auto& x : direction) x /= length;
                                face.scale[k] = (f.scale[k]==0 ? 1 : f.scale[k])/length;
                                if (!std::isfinite(face.scale[k])) return invalid;
                            }
                            fields.append(" [ ",3);
                            for (double component : face.axes[k]) {
                                appendNumber(fields,component,decimals);
                                fields.append(' ');
                            }
                            face.shift[k] -= uv[k][0]*offset[0]+uv[k][1]*offset[1]+uv[k][2]*offset[2];
                            if (!std::isfinite(face.shift[k])) return invalid;
                            appendNumber(fields,face.shift[k],decimals);
                            fields.append(" ]",2);
                        }
                        for (double value : {face.rotation,face.scale[0],face.scale[1]}) {
                            fields.append(' ');
                            appendNumber(fields,value,decimals);
                        }
                        bytes.append(fields.constData(),fields.size());
                    }
                    face.span.end = bytes.size();
                    next.faces.append(face);
                    from = f.span.end;
                }
                bytes.append(source.view({from,brush.span.end}));
            }
            if (bytes.size()>maxMapBytes-2) return invalid;
            next.span.end = bytes.size();
            entity.brushes.append(std::move(next));
        }
        if (append && end==input.size()) bytes.append('\n');
        bytes.append('}');
        entity.span = {0,bytes.size()};
        result.entities_.append(std::move(entity));
        result.sha256_ = mapDigest(bytes);
        return result;
    }

    static Result<MapDocument> joinBrushes(const MapDocument& source, QList<MapDocument> blocks, bool append,
                                          const MapReplacements& following) {
        const Error invalid{"brush.edit","固体改动无法重新读取。","MAP"};
        if (source.region_ != MapRegion::Known || source.entities_.isEmpty() || blocks.isEmpty()) return invalid;
        const auto& owner = source.entities_.first();
        if (!append && (owner.brushes.isEmpty() || (!owner.pairs.isEmpty() &&
            owner.pairs.last().span.end > owner.brushes.first().span.begin))) return invalid;
        const auto begin = append ? owner.span.end-1 : owner.brushes.first().span.begin;
        const auto end = append ? begin : owner.brushes.last().span.end;
        QByteArray rewritten;
        auto tail = QByteArrayView(source.bytes_).sliced(owner.span.end);
        if (!following.isEmpty()) {
            auto changed = rewriteMapSpans(tail,owner.span.end,following);
            if (!changed) return changed.error();
            rewritten = changed.value();
            tail = rewritten;
        }
        qsizetype size = begin + (owner.span.end-end) + tail.size();
        qsizetype count = 0;
        for (const auto& block : std::as_const(blocks)) {
            if (block.region_ != MapRegion::Known || block.entities_.size()!=1 ||
                !block.entities_.first().pairs.isEmpty() || block.entities_.first().brushes.isEmpty())
                return invalid;
            const auto span = block.entities_.first().span;
            size += span.end-span.begin-2;
            if (size > maxMapBytes) return Error{"source.size","结果超出 MAP 大小限制。","MAP"};
            count += block.entities_.first().brushes.size();
        }
        if (!append && count != owner.brushes.size()) return invalid;
        MapDocument edited;
        auto& bytes = edited.bytes_;
        bytes.reserve(size);
        bytes.append(source.bytes_.constData(),begin);
        MapEntity world = owner;
        if (!append) world.brushes = {};
        world.brushes.reserve(world.brushes.size()+count);
        for (auto& block : blocks) {
            auto& entity = block.entities_.first();
            const auto offset = bytes.size()-entity.span.begin-1;
            bytes.append(block.view({entity.span.begin+1,entity.span.end-1}));
            auto shift = [offset](MapSpan& span) { span.begin+=offset; span.end+=offset; };
            for (auto& brush : entity.brushes) {
                shift(brush.span);
                for (auto& face : brush.faces) {
                    shift(face.span);
                    shift(face.texture);
                }
                world.brushes.append(std::move(brush));
            }
        }
        bytes.append(source.bytes_.constData()+end,owner.span.end-end);
        world.span.end = bytes.size();
        bytes.append(tail);
        MapParser parser(edited);
        parser.pos = world.span.end;
        parser.chargeEntity(world);
        edited.entities_.append(std::move(world));
        if (parser.overBudget() || !parser.run())
            return Error{"map.budget","地图的固体或面过多，请缩小选区。","MAP"};
        if (edited.region_!=MapRegion::Known || edited.entities_.size()!=source.entities_.size()) return invalid;
        edited.sha256_ = mapDigest(bytes);
        return edited;
    }

    static std::optional<MapDocument> renameTextures(const MapDraft& draft, const QList<SurfaceEdit>& edits) {
        const auto& source = draft.document();
        if (source.region_!=MapRegion::Known || !source.diagnostics_.isEmpty()) return {};
        // MAP input and output are bounded to 768 MiB. Prefix deltas let
        // independent brush ranges rebase their positions without rescanning.
        struct Rename { MapSpan token; int name, delta; };
        QList<Rename> changes;
        QList<QByteArray> names;
        changes.reserve(edits.size());
        qint64 size = source.bytes_.size();
        qsizetype previousEnd = 0;
        bool rebase = false;
        QString lastName;
        int lastOwner = -1, row = -1;
        for (const auto& edit : edits) {
            const auto [id,b,f] = edit.key;
            if (row<0 || lastOwner!=id) {
                row = draft.rowOfEntity(id);
                if (row<0 || !draft.editable(id)) return {};
                lastOwner = id;
            }
            const auto& owner = source.entities_[row];
            if (owner.region!=MapRegion::Known || b<0 || b>=owner.brushes.size()) return {};
            const auto& brush = owner.brushes[b];
            if (brush.region!=MapRegion::Known || f<0 || f>=brush.faces.size()) return {};
            const auto& face = brush.faces[f];
            if (edit.mapping) {
                const auto& m = *edit.mapping;
                if (m.shift!=face.shift || m.scale!=face.scale || m.rotation.value_or(face.rotation)!=face.rotation ||
                    (m.axes && (face.projection!=MapProjection::Valve220 || *m.axes!=face.axes))) return {};
            }
            const auto token = face.texture;
            if (token.begin<previousEnd) return {};
            previousEnd = token.end;
            // Only the validated ASCII token changes. Quotes, separators,
            // projection parameters and all other source bytes stay intact.
            if (names.isEmpty() || edit.texture!=lastName) {
                if (!validBrushTexture(edit.texture)) return {};
                lastName = edit.texture;
                names.append(lastName.toLatin1());
            }
            const auto& name = names.constLast();
            if (source.view(token)==name) continue;
            const auto diff = name.size()-(token.end-token.begin);
            size += diff;
            rebase |= diff!=0;
            changes.append({token,int(names.size()-1),int(size-source.bytes_.size())});
        }
        if (changes.isEmpty()) return source;
        if (size>maxMapBytes) return {};
        MapDocument result = source;
        QByteArray bytes;
        bytes.resizeForOverwrite(qsizetype(size));
        auto* out = bytes.data();
        qsizetype start = 0;
        for (const auto& change : std::as_const(changes)) {
            const auto& name = names.at(change.name);
            out = std::copy_n(source.bytes_.constData()+start,change.token.begin-start,out);
            out = std::copy_n(name.constData(),name.size(),out);
            start = change.token.end;
        }
        std::copy_n(source.bytes_.constData()+start,source.bytes_.size()-start,out);
        result.bytes_ = std::move(bytes);
        if (!rebase) {
            result.sha256_ = mapDigest(result.bytes_);
            return result;
        }
        // The byte snapshot is complete. Its digest can be calculated
        // alongside the independent copy-on-write metadata update.
        const bool large = changes.size()>=65536;
        auto digest = std::async(large ? std::launch::async : std::launch::deferred,
                                 [snapshot=result.bytes_] { return mapDigest(snapshot); });

        const auto begin = changes.constData(), end = begin+changes.size();
        const auto firstAfter = [=](qsizetype pos) {
            return std::upper_bound(begin,end,pos,[](qsizetype at,const Rename& edit) {return at<edit.token.end;});
        };
        auto relocate = [=](qsizetype& pos) {
            const auto it = firstAfter(pos);
            if (it!=begin) pos += it[-1].delta;
        };
        auto relocateBrushes = [=](MapBrush* first,MapBrush* limit) {
            auto it = firstAfter(first->span.begin);
            auto adjust = [&](qsizetype& pos) {
                while (it!=end && it->token.end<=pos) ++it;
                if (it!=begin) pos += it[-1].delta;
            };
            for (auto* brush=first;brush!=limit;++brush) {
                adjust(brush->span.begin);
                for (auto& face : brush->faces) {
                    adjust(face.span.begin);
                    adjust(face.texture.begin);
                    adjust(face.texture.end);
                    adjust(face.span.end);
                }
                adjust(brush->span.end);
            }
        };
        for (auto& entity : result.entities_) {
            relocate(entity.span.begin);
            relocate(entity.span.end);
            // Fields can appear between brushes, independent of their order.
            for (auto& pair : entity.pairs) {
                relocate(pair.span.begin);
                relocate(pair.key.begin);
                relocate(pair.key.end);
                relocate(pair.value.begin);
                relocate(pair.value.end);
                relocate(pair.span.end);
            }
            const auto n = entity.brushes.size();
            if (!n) continue;
            auto* brushes = entity.brushes.data();
            if (large && n>=8192) {
                std::array<std::future<void>,3> jobs;
                for (int i=0;i<3;++i)
                    jobs[i] = std::async(std::launch::async,relocateBrushes,brushes+n*i/4,brushes+n*(i+1)/4);
                relocateBrushes(brushes+n*3/4,brushes+n);
                for (auto& job : jobs) job.get();
            } else {
                relocateBrushes(brushes,brushes+n);
            }
        }
        result.sha256_ = digest.get();
        return result;
    }

    bool run(bool openingFile = false) {
        tryBrushRun = openingFile && sizeof(void*)>=8 && text.size()>=(8<<20);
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
    const QHash<qsizetype,MapDocument>* checkedBrushes{};
    const MapDocument* previous{};
    QHash<qsizetype,const MapBrush*> unchanged;
    QByteArrayView text;
    qsizetype pos{}, nodes{}, denseBrushes{}, faces{};
    qsizetype budget{maxMapNodes};
    bool tryBrushRun{};
    bool exhausted{};
    bool done() const { return pos >= text.size(); }
    char peek() const { return done() ? '\0' : text[pos]; }
    bool take(char c) {
        if (peek() != c || done())
            return false;
        ++pos;
        return true;
    }
    void chargeBrush(const MapBrush& brush) {
        if (brush.faces.size() >= 4) ++denseBrushes;
        else ++nodes;
    }
    void chargeEntity(const MapEntity& entity) {
        nodes += 1 + entity.pairs.size();
        for (const auto& brush : entity.brushes) {
            chargeBrush(brush);
            faces += brush.faces.size();
        }
    }
    bool overBudget() const {
        // Additional structural capacity is reserved for populated brushes.
        // Empty braces, entities, diagnostics and fields retain the old cap.
        return nodes > budget || nodes + denseBrushes > budget * 5 ||
               nodes + denseBrushes + faces > 32 * budget;
    }
    bool reserveNode(bool face = false) {
        if (face) ++faces;
        else ++nodes;
        exhausted = overBudget();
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

    // Only speculate once, at a real brush boundary. Newline + '{' is
    // merely a candidate split: every preceding slice must independently
    // consume exactly up to it, including comments, with no diagnostics.
    bool readBrushRun(MapEntity& entity) {
        const auto lanes=std::min(8u,std::thread::hardware_concurrency());
        if (lanes<2 || text.size()-pos<(8<<20)) return false;
        std::array<qsizetype,9> starts{};
        starts[0]=pos;
        for (unsigned i=1;i<lanes;++i) {
            const auto at=text.indexOf("\n{",pos+(text.size()-pos)*i/lanes);
            if (at<0 || at+1<=starts[i-1]) return false;
            starts[i]=at+1;
        }
        starts[lanes]=text.size();
        struct Slice {
            QList<MapBrush> brushes;
            qsizetype end{},faces{},nodes{},dense{};
        };
        std::array<Slice,8> slices;
        auto parseSlice=[&](unsigned i) {
            MapDocument scratch;
            MapParser part(scratch);
            part.text=text.first(starts[i+1]); // Keep absolute byte offsets.
            part.pos=starts[i];
            part.budget=maxMapNodes/lanes;
            auto& out=slices[i];
            while (part.take('{')) {
                auto brush=part.readBrush(part.pos-1);
                part.chargeBrush(brush);
                if (part.exhausted || part.overBudget() || brush.region!=MapRegion::Known) return;
                out.brushes.append(std::move(brush));
                part.trivia();
                if (!scratch.diagnostics_.isEmpty()) return;
            }
            if (out.brushes.isEmpty() || (i+1<lanes && !part.done())) return;
            out.end=part.pos;
            out.faces=part.faces;
            out.nodes=part.nodes;
            out.dense=part.denseBrushes;
        };
        std::array<std::future<void>,7> jobs;
        try {
            for (unsigned i=1;i<lanes;++i)
                jobs[i-1]=std::async(std::launch::async,parseSlice,i);
        } catch (const std::system_error&) {
            return false; // The futures join before the captured snapshots expire.
        }
        parseSlice(0);
        for (unsigned i=1;i<lanes;++i) jobs[i-1].get();
        qsizetype count=0;
        for (unsigned i=0;i<lanes;++i) {
            if (!slices[i].end) return false;
            count+=slices[i].brushes.size();
        }
        entity.brushes.reserve(count);
        for (unsigned i=0;i<lanes;++i) {
            auto& part=slices[i];
            faces+=part.faces;
            nodes+=part.nodes;
            denseBrushes+=part.dense;
            entity.brushes.append(std::move(part.brushes));
        }
        pos=slices[lanes-1].end;
        exhausted=overBudget();
        return true;
    }

    MapEntity readEntity(qsizetype start) {
        MapEntity entity;
        trivia();
        while (!done() && peek() != '}' && !exhausted) {
            const auto begin = pos;
            if (tryBrushRun && peek()=='{') {
                tryBrushRun=false;
                if (readBrushRun(entity)) continue;
            }
            if (take('{')) {
                auto brush = readBrush(begin);
                chargeBrush(brush);
                if (overBudget()) { exhausted = true; break; }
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
        // Common grid coordinates and Valve axes consist entirely of short
        // integers. Commit the cursor only after the closing delimiter.
        auto integers=[&] {
            const auto* p=text.data()+pos;
            const auto* end=text.data()+text.size();
            auto skip=[&] { while (p!=end && *p==' ') ++p; };
            auto component=[&](double& out) {
                skip();
                const bool negative=p!=end && *p=='-';
                if (negative) ++p;
                if (p==end || unsigned(*p-'0')>9) return false;
                unsigned value=0;
                do {
                    value=value*10+unsigned(*p++-'0');
                    if (value>=100000000) return false;
                } while (p!=end && unsigned(*p-'0')<=9);
                if (p==end || (*p!=' ' && *p!=close)) return false;
                out=negative ? -double(value) : double(value);
                return true;
            };
            for (auto& v : xyz) if (!component(v)) return false;
            if (fourth && !component(*fourth)) return false;
            skip();
            if (p==end || *p!=close) return false;
            pos=p-text.data()+1;
            return true;
        };
        if (integers()) return true;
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
        // The enclosing parser still consumes the complete entity stream.
        // Only reuse a brush if it landed at an actual brush boundary and
        // still has exactly the bytes that passed individual validation.
        const MapDocument* source = previous;
        const MapBrush* original = previous ? unchanged.value(start) : nullptr;
        if (checkedBrushes) {
            const auto part = checkedBrushes->constFind(start);
            if (part!=checkedBrushes->cend() && part->region()==MapRegion::Known &&
                part->entities().size()==1 && part->entities().first().brushes.size()==1) {
                source = &part.value();
                original = &source->entities().first().brushes.first();
            }
        }
        if (original && text.sliced(start).startsWith(source->view(original->span))) {
            MapBrush copy = *original;
            const auto delta = start-original->span.begin;
            const auto shift = [delta](MapSpan& span) { span.begin+=delta; span.end+=delta; };
            shift(copy.span);
            if (delta) for (auto& face : copy.faces) {
                shift(face.span);
                shift(face.texture);
            }
            pos = copy.span.end;
            faces += copy.faces.size();
            exhausted = overBudget();
            return copy;
        }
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
                    } else if (reserveNode(true)) {
                        // A typical solid has six planes. Avoid growing past six
                        // for every box, without reserving for empty fragments.
                        if (brush.faces.isEmpty()) brush.faces.reserve(6);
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
        // Do not retain six slots per fragment in a damaged or sparse file.
        if (brush.faces.size()<4) brush.faces.squeeze();
        brush.span = {start, pos};
        return brush;
    }
};

std::optional<MapDocument> renameMapTextures(const MapDraft& draft, const QList<SurfaceEdit>& edits) {
    return MapParser::renameTextures(draft,edits);
}

Result<MapDocument> parseMapWithBrushes(QByteArray bytes, const QHash<qsizetype,MapDocument>& fragments) {
    return MapParser::parseWithBrushes(std::move(bytes),&fragments);
}

Result<MapDocument> reparseMapBrushes(const MapDocument& source, QByteArray bytes, const MapReplacements& changes) {
    return MapParser::parseWithBrushes(std::move(bytes),nullptr,&source,&changes);
}

Result<MapDocument> reparseMapPoint(const MapDocument& source, int row, QByteArray bytes) {
    return MapParser::parsePoint(source,row,std::move(bytes));
}

Result<MapDocument> translateMapBlock(const MapDocument& source, qsizetype begin, qsizetype end,
                                      QVector3D delta, bool lock, bool append,
                                      QByteArrayView mask, const QHash<QUuid,QUuid>& groups) {
    return MapParser::translateBlock(source,begin,end,delta,lock,append,mask,groups);
}

Result<MapDocument> scaleMapBlock(const MapDocument& source, qsizetype begin, qsizetype end,
                                  QVector3D scale, QVector3D pivot, QVector3D delta, bool lock,
                                  QByteArrayView mask) {
    return MapParser::translateBlock(source,begin,end,delta,lock,false,mask,{},scale,pivot);
}
Result<MapDocument> joinMapBrushes(const MapDocument& source, QList<MapDocument> blocks, bool append,
                                   const MapReplacements& following) {
    return MapParser::joinBrushes(source,std::move(blocks),append,following);
}

Result<MapDocument> appendMapBrushes(const MapDocument& source, int row, const QByteArray& block) {
    if (row<0 || row>=source.entities().size() || source.entities().at(row).region!=MapRegion::Known)
        return Error{"brush.edit","无法编辑未解析的实体。","MAP"};
    if (block.isEmpty()) return source;
    auto bytes = source.originalBytes();
    if (block.size()>maxMapBytes-bytes.size()-2)
        return Error{"source.size", "MAP exceeds 768 MiB inspection limit", "MAP"};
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
        return Error{"source.size", "MAP exceeds 768 MiB inspection limit", "MAP"};
    return parseOwned(QByteArray(bytes.data(), bytes.size()));
}

Result<MapDocument> MapDocument::read(const QString& path) {
    auto bytes = readMapBytes(path);
    if (!bytes)
        return bytes.error();
    MapDocument doc;
    doc.bytes_ = std::move(bytes.value());
    if (!MapParser(doc).run(true))
        return Error{"map.budget", "MAP syntax node budget exceeded", "MAP"};
    doc.sha256_ = mapDigest(doc.bytes_);
    return doc;
}
} // namespace gams
