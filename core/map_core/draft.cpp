#include "draft.h"
#include "document_edit.h"
#include "source.h"
#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
Error reject(QString message, int id = -1) {
    return {"draft.rejected", std::move(message), id < 0 ? "MAP" : QString("Entity #%1").arg(id)};
}
struct Patch {
    MapSpan span;
    QByteArray bytes;
};
QByteArray newline(const MapDocument& doc) {
    const auto bytes = doc.originalBytes();
    const auto first = bytes.indexOf('\n');
    if (first >= 0)
        return first > 0 && bytes[first - 1] == '\r' ? "\r\n" : "\n";
    return bytes.contains('\r') ? "\r" : "\n";
}
bool sameDiagnostics(const MapDocument& before, const MapDocument& after) {
    const auto& a = before.diagnostics();
    const auto& b = after.diagnostics();
    if (a.size() != b.size())
        return false;
    for (qsizetype i = 0; i < a.size(); ++i)
        if (a[i].code != b[i].code || before.view(a[i].span) != after.view(b[i].span))
            return false;
    return true;
}
} // namespace
MapDraft::MapDraft(MapDocument source, QString sourcePath)
    : original_(source), current_{std::move(source), {}, {}} {
    if (!sourcePath.isEmpty()) {
        QFileInfo file(sourcePath);
        sourcePath_ = file.absoluteFilePath();
        openedCanonical_ = file.canonicalFilePath();
    }
    savedHash_ = original_.sha256();
    utf8_ = document().originalBytes().isValidUtf8();
    const auto& entities = document().entities();
    for (const auto& entity : entities) {
        current_.entityIds.append(nextEntityId_++);
        QList<PairId> ids;
        for (qsizetype i = 0; i < entity.pairs.size(); ++i)
            ids.append(nextId_++);
        current_.ids.append(std::move(ids));
    }
    originalIds_ = current_.ids;
    originalEntityIds_ = current_.entityIds;
    for (const auto& diagnostic : document().diagnostics())
        if (diagnostic.code == "map.unexpected_close" || diagnostic.code == "map.nul")
            rootLocked_ = true;
}
std::shared_ptr<MapDraft> MapDraft::forkForBrushEdit() const {
    auto prepared = std::shared_ptr<MapDraft>(new MapDraft(*this));
    prepared->history_ = {};
    prepared->undo_.clear();
    prepared->redo_.clear();
    prepared->undoLimit_ = 0;
    return prepared;
}
Result<bool> MapDraft::commitBrushEdit(quint64 expected, MapDraft& prepared) {
    if (documentId_ != prepared.documentId_ || revision_ != expected ||
        prepared.revision_ < expected || prepared.revision_ > expected + 1)
        return reject("草稿已变化，请重新执行操作。");
    if (prepared.revision_ == expected) return false;
    nextEntityId_ = prepared.nextEntityId_;
    publish(std::move(prepared.current_), prepared.nextId_, prepared.revisionReason_);
    return true;
}
int MapDraft::rowOfEntity(int id) const {
    const auto& ids = current_.entityIds;
    if (id >= 0 && id < ids.size() && ids[id] == id)
        return id;
    const auto it = std::lower_bound(ids.cbegin(), ids.cend(), id);
    return it != ids.cend() && *it == id ? int(it - ids.cbegin()) : -1;
}
bool MapDraft::editable(int id) const {
    const auto row = rowOfEntity(id);
    return !rootLocked_ && row >= 0 && document().entities()[row].region != MapRegion::Damaged;
}
QString MapDraft::display(MapSpan span) const {
    const auto bytes = document().view(span);
    return utf8_ ? QString::fromUtf8(bytes) : QString::fromLatin1(bytes);
}
QString MapDraft::firstValue(int id, const QString& key) const {
    const auto row = rowOfEntity(id);
    if (row < 0)
        return {};
    for (const auto& pair : document().entities().at(row).pairs)
        if (display(pair.key) == key)
            return display(pair.value);
    return {};
}
Result<QByteArray> MapDraft::encode(const QString& text) const {
    if (text.contains('"') || text.contains('\r') || text.contains('\n') || text.contains(QChar::Null))
        return reject("MAP quoted fields cannot contain quotes, newlines or NUL.");
    const auto bytes = text.toUtf8();
    if (QString::fromUtf8(bytes) != text)
        return reject("Field cannot be encoded losslessly.");
    if (!utf8_ && std::any_of(bytes.begin(), bytes.end(), [](char c) { return uchar(c) >= 128; }))
        return reject("Source encoding is unknown. Only ASCII replacements are safe.");
    return bytes;
}
void MapDraft::publish(DraftSnapshot next, PairId nextId, QString reason) {
    auto previous = std::move(current_);
    revisionReason_ = !reason.isEmpty() ? reason : next.entityIds.size() > previous.entityIds.size() ? "create_point" : "edit_fields";
    redo_.clear();
    undo_.append(previous);
    qsizetype retainedBytes = 0;
    for (const auto& state : std::as_const(undo_))
        retainedBytes += state.document.originalBytes().size();
    // Three successive edits of a ~350 MiB world must remain undoable.
    constexpr qsizetype historyBytes = 1152LL * 1024 * 1024;
    while (undo_.size() > undoLimit_ || retainedBytes > historyBytes)
        retainedBytes -= undo_.takeFirst().document.originalBytes().size();
    current_ = std::move(next);
    nextId_ = nextId;
    ++revision_;
    if (history_)
        history_(revision_, previous, current_);
}
bool MapDraft::step(QList<DraftSnapshot>& from, QList<DraftSnapshot>& to) {
    if (from.isEmpty())
        return false;
    const auto previous = current_;
    to.append(previous);
    revisionReason_ = &from == &undo_ ? "undo" : "redo";
    current_ = from.takeLast();
    ++revision_;
    if (history_)
        history_(revision_, previous, current_);
    return true;
}
bool MapDraft::undo() { return step(undo_, redo_); }
bool MapDraft::redo() { return step(redo_, undo_); }
void MapDraft::setUndoLimit(int levels) {
    undoLimit_ = std::clamp(levels, 0, 256);
    while (undo_.size() > undoLimit_) undo_.removeFirst();
    while (redo_.size() > undoLimit_) redo_.removeFirst();
}
int MapDraft::originalEntityRow(int id) const {
    const auto it=std::lower_bound(originalEntityIds_.cbegin(),originalEntityIds_.cend(),id);
    return it!=originalEntityIds_.cend() && *it==id ? int(it-originalEntityIds_.cbegin()) : -1;
}
Result<bool> MapDraft::removePoint(int id) {
    const int row=rowOfEntity(id);
    if (!editable(id)) return reject("无效的实体。",id);
    const auto& entity=document().entities()[row];
    if (!entity.brushes.isEmpty()) return reject("请选择一个点实体。",id);
    return removeEntity(id);
}
Result<bool> MapDraft::removeEntity(int id) {
    const int row = rowOfEntity(id);
    if (!editable(id)) return reject("无效的实体。",id);
    const auto& entity = document().entities()[row];
    if (entity.region != MapRegion::Known || firstValue(id,"classname").compare("worldspawn",Qt::CaseInsensitive)==0 ||
        std::any_of(entity.brushes.cbegin(), entity.brushes.cend(), [](const MapBrush& b){ return b.region != MapRegion::Known; }))
        return reject("不能删除世界实体或结构不完整的实体。",id);
    const bool point = entity.brushes.isEmpty();
    auto bytes=document().originalBytes();
    bytes.remove(entity.span.begin,entity.span.end-entity.span.begin);
    auto parsed=MapDocument::parse(bytes);
    if(!parsed || parsed.value().entities().size()+1!=document().entities().size() ||
       !sameDiagnostics(document(),parsed.value())) return reject("删除会改变其他实体的边界。",id);
    auto next=current_;
    next.entityIds.removeAt(row);
    next.ids.removeAt(row);
    next.document=parsed.value();
    publish(std::move(next),nextId_,point ? "remove_point" : "remove_entity");
    return true;
}
Result<bool> MapDraft::removeGraphEntities(quint64 expected, const QSet<int>& ids, bool keepBrushes,
                                           const QList<PairEdit>& references) {
    if (expected != revision() || ids.isEmpty())
        return reject("草稿已变化，请重新执行操作。");
    BrushKeys toWorld;
    QSet<int> erase;
    bool hasSolids = false;
    for (int id : ids) {
        if (!editable(id)) return reject("无效的实体。", id);
        const auto& node = document().entities().at(rowOfEntity(id));
        if (node.region != MapRegion::Known || firstValue(id,"classname").compare("worldspawn",Qt::CaseInsensitive)==0 ||
            std::any_of(node.brushes.cbegin(), node.brushes.cend(), [](const MapBrush& b) { return b.region != MapRegion::Known; }))
            return reject("不能删除世界实体或结构不完整的实体。", id);
        hasSolids |= !node.brushes.isEmpty();
        if (keepBrushes && !node.brushes.isEmpty()) {
            for (int i = 0; i < node.brushes.size(); ++i) toWorld.insert({id, i});
        } else erase.insert(id);
    }
    auto staged = forkForBrushEdit();
    if (!references.isEmpty()) {
        for (const auto& edit : references)
            if (edit.action != PairAction::Remove || ids.contains(edit.entityId))
                return reject("无效的引用字段。");
        const auto cleaned = staged->apply(expected, references);
        if (!cleaned) return cleaned.error();
    }
    if (!toWorld.isEmpty()) {
        const auto moved = staged->convertBrushes(toWorld, "worldspawn");
        if (!moved) return moved.error();
    }
    // Rebuild the survivor ID tables in source order. Parse once for the whole
    // set, including non-contiguous rows and intervening world conversions.
    auto& next = staged->current_;
    if (!erase.isEmpty()) {
        MapReplacements changes;
        QList<int> survivors;
        QList<QList<PairId>> fields;
        for (int row=0; row < next.entityIds.size(); ++row) {
            const int id = next.entityIds.at(row);
            if (erase.contains(id)) {
                const auto span = next.document.entities().at(row).span;
                changes.insert(span.begin, {span, {}});
            } else {
                survivors << id;
                fields.append(next.ids.at(row));
            }
        }
        auto bytes = rewriteMapSpans(next.document.originalBytes(), 0, changes);
        if (!bytes) return bytes.error();
        auto parsed = MapDocument::parse(bytes.value());
        if (!parsed || parsed.value().entities().size() != survivors.size() ||
            !sameDiagnostics(next.document, parsed.value()))
            return reject("删除会改变其他实体的边界。");
        next = {parsed.value(), std::move(fields), std::move(survivors)};
    }
    if (next.entityIds.size() + ids.size() != current_.entityIds.size())
        return reject("删除会改变其他实体的边界。");
    publish(std::move(next), staged->nextId_, !toWorld.isEmpty() ? "convert_brush" :
            hasSolids ? "remove_entity" : "remove_point");
    return true;
}
Result<PointStamp> PointStamp::read(const QByteArray& raw) {
    auto parsed = MapDocument::parse(raw);
    if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1)
        return reject("剪贴板中需要一个完整的点实体。");
    const auto& doc = parsed.value();
    const auto& ent = doc.entities().first();
    if (!ent.brushes.isEmpty() || doc.view(ent.span) != raw)
        return reject("请选择单个点实体。");
    PointStamp stamp;
    int origins = 0, classes = 0;
    for (const auto& pair : ent.pairs) {
        const auto key = doc.view(pair.key);
        if (key == "classname") {
            const auto value = doc.view(pair.value);
            if (value.isEmpty() || value.compare("worldspawn", Qt::CaseInsensitive) == 0)
                return reject("请选择一个有类别的点实体。");
            ++classes;
        }
        if (key != "origin")
            continue;
        ++origins;
        const auto parts = doc.view(pair.value).toByteArray().simplified().split(' ');
        if (parts.size() != 3)
            return reject("实体坐标无效。");
        for (int axis = 0; axis < 3; ++axis) {
            bool ok;
            stamp.origin_[axis] = parts[axis].toDouble(&ok);
            if (!ok || !std::isfinite(stamp.origin_[axis]) || std::abs(stamp.origin_[axis]) > 65535)
                return reject("实体坐标超出范围。");
        }
        stamp.originSpan_ = pair.value;
    }
    if (origins != 1 || classes != 1)
        return reject("需要唯一的实体类别和坐标。");
    stamp.raw_ = raw;
    stamp.pairCount_ = ent.pairs.size();
    return stamp;
}
Result<int> MapDraft::pastePoint(const PointStamp& stamp, const std::array<double, 3>& origin) {
    if (document().region() == MapRegion::Damaged || !acceptsFragmentEncoding(stamp.raw_))
        return reject("当前地图无法安全插入这个实体。");
    QList<QByteArray> parts;
    for (double n : origin) {
        if (!std::isfinite(n) || std::abs(n) > 65535)
            return reject("实体坐标超出范围。");
        parts.append(QByteArray::number(n, 'g', 15));
    }
    auto raw = stamp.raw_;
    raw.replace(stamp.originSpan_.begin, stamp.originSpan_.end - stamp.originSpan_.begin, parts.join(' '));
    const auto eol = newline(document());
    auto bytes = document().originalBytes();
    if (bytes.size() + raw.size() + 2 * eol.size() > maxMapBytes)
        return reject("已超出 MAP 大小限制。");
    auto parsed = MapDocument::parse(bytes + eol + raw + eol);
    if (!parsed || parsed.value().entities().size() != current_.ids.size() + 1 ||
        parsed.value().view(parsed.value().entities().last().span) != raw ||
        !sameDiagnostics(document(), parsed.value()))
        return reject("实体插入边界无效。");
    auto next = current_;
    next.document = parsed.value();
    const int id = nextEntityId_++;
    next.entityIds.append(id);
    QList<PairId> ids;
    PairId nextPair = nextId_;
    for (qsizetype i = 0; i < stamp.pairCount_; ++i)
        ids.append(nextPair++);
    next.ids.append(std::move(ids));
    publish(std::move(next), nextPair, "paste_point");
    return id;
}
QList<FieldChange> MapDraft::changes() const {
    QList<FieldChange> result;
    for (int id = 0; id < current_.ids.size(); ++id) {
        const auto& now = current_.ids[id];
        const int base = originalEntityRow(entityIdAt(id));
        const QList<PairId> before = originalIds_.value(base);
        // Appends allocate monotonically increasing IDs. A merge preserves source order and
        // distinguishes deleting then recreating a field from editing its original occurrence.
        int a = 0, b = 0;
        while (a < before.size() || b < now.size()) {
            if (b == now.size() || (a < before.size() && before[a] < now[b])) {
                result.append({entityIdAt(id), id, before[a], a, -1});
                ++a;
            } else if (a == before.size() || now[b] < before[a]) {
                result.append({entityIdAt(id), id, now[b], -1, b});
                ++b;
            } else {
                const auto& oldPair = original_.entities()[base].pairs[a];
                const auto& newPair = document().entities()[id].pairs[b];
                if (original_.view(oldPair.key) != document().view(newPair.key) ||
                    original_.view(oldPair.value) != document().view(newPair.value))
                    result.append({entityIdAt(id), id, now[b], a, b});
                ++a;
                ++b;
            }
        }
    }
    for (int row=0;row<originalEntityIds_.size();++row) {
        const int entity=originalEntityIds_[row];
        if(rowOfEntity(entity)>=0)continue;
        for(int i=0;i<originalIds_[row].size();++i)
            result.append({entity,-1,originalIds_[row][i],i,-1});
    }
    for (auto& change : result) change.originalEntityRow = originalEntityRow(change.entityId);
    return result;
}
Result<MapDocument> MapDraft::preview(quint64 expected, const QList<PairEdit>& edits) const {
    MapDraft candidate(current_.document);
    candidate.current_ = current_;
    candidate.revision_ = revision_;
    candidate.nextId_ = nextId_;
    candidate.nextEntityId_ = nextEntityId_;
    auto result = candidate.apply(expected, edits);
    if (!result)
        return result.error();
    return candidate.document();
}
Result<bool> MapDraft::apply(quint64 expected, const QList<PairEdit>& edits) {
    if (expected != revision_)
        return reject("The draft changed. Select the fields again.");
    if (edits.empty())
        return false;
    const auto& before = document();
    const auto eol = newline(before);
    QList<Patch> patches;
    QHash<int, QByteArray> additions;
    qsizetype replacementBytes = 0;
    QHash<int, QHash<PairId, int>> rows;
    QSet<PairId> touched, removed;
    auto ids = current_.ids;
    auto nextId = nextId_;
    for (const auto& edit : edits) {
        if (!editable(edit.entityId))
            return reject("Entity identity or boundaries are invalid.", edit.entityId);
        const int id = rowOfEntity(edit.entityId);
        const auto& entity = before.entities()[id];
        if (edit.action == PairAction::Append) {
            auto key = encode(edit.key), value = encode(edit.value);
            if (!key || !value || edit.key.isEmpty())
                return reject(!key ? key.error().message : !value ? value.error().message : "Enter a key.", id);
            replacementBytes += 2 * eol.size() + 5 + key.value().size() + value.value().size();
            if (replacementBytes > maxMapBytes)
                return reject("Draft exceeds MAP size limit.");
            additions[id] += eol + '"' + key.value() + "\" \"" + value.value() + '"' + eol;
            ids[id].append(nextId++);
            continue;
        }
        if (!rows.contains(id)) {
            auto& index = rows[id];
            const auto& pairIds = current_.ids[id];
            for (int row = 0; row < pairIds.size(); ++row)
                index.insert(pairIds[row], row);
        }
        const int row = rows.constFind(id).value().value(edit.pairId, -1);
        if (row < 0 || touched.contains(edit.pairId))
            return reject("Stale or repeated field in batch.", id);
        touched.insert(edit.pairId);
        const auto& pair = entity.pairs[row];
        if (edit.action == PairAction::Remove) {
            // Comments and whitespace between the quoted tokens belong to the source.
            patches.append(Patch{{pair.key.begin - 1, pair.key.end + 1}, {}});
            patches.append(Patch{{pair.value.begin - 1, pair.value.end + 1}, {}});
            removed.insert(edit.pairId);
            continue;
        }
        for (const auto& [span, text] : {std::pair{pair.key, edit.key}, std::pair{pair.value, edit.value}}) {
            if (display(span) == text)
                continue;
            auto bytes = encode(text);
            if (!bytes)
                return bytes.error();
            replacementBytes += bytes.value().size();
            if (replacementBytes > maxMapBytes)
                return reject("Draft exceeds MAP size limit.");
            patches.append({span, bytes.value()});
        }
    }
    for (auto it = additions.cbegin(); it != additions.cend(); ++it) {
        const auto close = before.entities()[it.key()].span.end - 1;
        patches.append({{close, close}, it.value()});
    }
    if (patches.isEmpty())
        return false;
    for (auto it = rows.cbegin(); !removed.empty() && it != rows.cend(); ++it)
        ids[it.key()].removeIf([&](PairId pair) { return removed.contains(pair); });
    std::sort(patches.begin(), patches.end(),
              [](const Patch& a, const Patch& b) { return a.span.begin < b.span.begin; });
    qsizetype size = before.originalBytes().size(), cursor = 0;
    for (const auto& p : patches)
        size += p.bytes.size() - (p.span.end - p.span.begin);
    if (size > maxMapBytes)
        return reject("Draft exceeds MAP size limit.");
    QByteArray updated;
    updated.reserve(size);
    for (const auto& p : patches) {
        if (cursor > p.span.begin)
            return reject("Overlapping field changes.");
        updated += before.view({cursor, p.span.begin});
        updated += p.bytes;
        cursor = p.span.end;
    }
    updated += before.view({cursor, before.originalBytes().size()});
    const bool movingPoint = edits.size()==1 && edits.first().action==PairAction::Set &&
                             edits.first().key=="origin" && patches.size()==1;
    auto parsed = movingPoint ? reparseMapPoint(before,rowOfEntity(edits.first().entityId),std::move(updated))
                              : MapDocument::parse(updated);
    if (!parsed)
        return parsed.error();
    if (parsed.value().entities().size() != ids.size() || !sameDiagnostics(before, parsed.value()))
        return reject("Changes would alter an unrecognized region or entity boundary.");
    for (int id = 0; id < ids.size(); ++id)
        if (parsed.value().entities()[id].pairs.size() != ids[id].size() ||
            parsed.value().entities()[id].brushes.size() != before.entities()[id].brushes.size())
            return reject("Change would alter surrounding syntax.", id);
    publish({parsed.value(), std::move(ids), current_.entityIds}, nextId);
    return true;
}
Result<std::shared_ptr<const MapDraft>> MapDraft::previewPoints(quint64 expected,
                                                              const QList<PointFields>& points) const {
    if (expected != revision_ || rootLocked_ || points.isEmpty() || points.size() > 8)
        return reject("Point batch requires the current revision and 1–8 entities at a safe boundary.");
    auto candidate = std::make_shared<MapDraft>(document());
    candidate->current_ = current_;
    candidate->originalIds_ = current_.ids;
    candidate->originalEntityIds_ = current_.entityIds;
    candidate->revision_ = revision_;
    candidate->nextId_ = nextId_;
    candidate->nextEntityId_ = nextEntityId_;
    candidate->utf8_ = utf8_;
    for (const auto& fields : points) {
        if (fields.isEmpty() || fields.size() > 32)
            return reject("A point batch entity requires 1–32 fields.");
        for (const auto& [key, value] : fields)
            if (key.size() > 256 || value.size() > 4096)
                return reject("Point batch field budget exceeded.");
        auto created = candidate->createPoint(candidate->revision_, fields);
        if (!created)
            return created.error();
    }
    candidate->revision_ = revision_ + 1;
    candidate->undo_.clear();
    candidate->redo_.clear();
    return std::shared_ptr<const MapDraft>(candidate);
}
Result<QList<int>> MapDraft::createPoints(quint64 expected, const QList<PointFields>& points) {
    const auto previewed = previewPoints(expected, points);
    if (!previewed)
        return previewed.error();
    const auto& candidate = *previewed.value();
    const auto added = candidate.current_.entityIds.mid(current_.entityIds.size());
    nextEntityId_ = candidate.nextEntityId_;
    publish(candidate.current_, candidate.nextId_);
    return added;
}
Result<int> MapDraft::createPoint(quint64 expected, const QList<QPair<QString, QString>>& fields) {
    if (expected != revision_ || document().region() == MapRegion::Damaged)
        return reject("Cannot append a template at this revision or damaged document boundary.");
    QByteArray bytes = document().originalBytes();
    const auto eol = newline(document());
    bytes += eol + '{' + eol;
    int classes = 0;
    QList<PairId> newIds;
    auto nextId = nextId_;
    for (const auto& [key, value] : fields) {
        auto k = encode(key), v = encode(value);
        if (!k || !v || key.isEmpty())
            return reject(!k ? k.error().message : !v ? v.error().message : "Template contains an empty key.");
        if (key == "classname") {
            ++classes;
            if (value.isEmpty() || value.compare("worldspawn", Qt::CaseInsensitive) == 0)
                return reject("A point template needs a non-world classname.");
        }
        if (bytes.size() + k.value().size() + v.value().size() + 6 + 2 * eol.size() > maxMapBytes)
            return reject("Template exceeds MAP size limit.");
        bytes += '"' + k.value() + "\" \"" + v.value() + '"' + eol;
        newIds.append(nextId++);
    }
    bytes += '}' + eol;
    if (classes != 1)
        return reject("A point template requires exactly one classname.");
    auto parsed = MapDocument::parse(bytes);
    if (!parsed)
        return parsed.error();
    const int id = int(document().entities().size());
    if (parsed.value().entities().size() != id + 1 ||
        parsed.value().entities().last().pairs.size() != fields.size() ||
        !sameDiagnostics(document(), parsed.value()))
        return reject("Unsafe template insertion boundary.");
    auto ids = current_.ids;
    ids.append(newIds);
    auto entityIds = current_.entityIds;
    const int allocated = nextEntityId_++;
    entityIds.append(allocated);
    publish({parsed.value(), std::move(ids), std::move(entityIds)}, nextId);
    return allocated;
}
} // namespace gams
