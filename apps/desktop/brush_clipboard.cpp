#include "ui_language.h"
#include "brush_clipboard.h"
#include "brush_batch.h"
#include "brush_selection.h"
#include "core/map_core/document_edit.h"
#include "core/map_core/source.h"
#include <cmath>
#include <set>

namespace gams {
namespace {
Error invalid(QString why) { return {"brush.clipboard", std::move(why), "MAP"}; }

// Use the same accumulated XYZ rotation and world-space offset for display and insertion.
struct PasteSteps {
    explicit PasteSteps(const PasteSeries& options) : step(BrushRotation::xyz(options.degrees)), offset(options.offset) {}
    BrushRotation step, rotation;
    QVector3D offset;
    QVector3D next(int copy) {
        rotation = rotation.followedBy(step);
        return offset * copy;
    }
};

Result<BrushRotation> pointRotation(QByteArrayView key, QByteArrayView value) {
    QVector3D xyz;
    if (key == "angles") {
        auto v = parseMapVector(value);
        if (!v) return v.error();
        xyz = QVector3D(std::remainder(v.value()[2], 360.), std::remainder(v.value()[0], 360.),
                        std::remainder(v.value()[1], 360.));
    } else {
        bool ok;
        const auto a = value.toDouble(&ok);
        if (!ok || !std::isfinite(a)) return invalid(uiText("实体 angle 无效。"));
        if (a == -1 || a == -2) xyz.setY(a == -1 ? -90 : 90);
        else xyz.setZ(std::remainder(a, 360.0));
    }
    return BrushRotation::xyz(xyz);
}
} // namespace
Result<BrushClipboard> BrushClipboard::capture(const MapDraft& d, const BrushKeys& keys) {
    QByteArray world = "{\n\"classname\" \"worldspawn\"\n", entities;
    const auto& doc = d.document();
    qsizetype found = 0;
    for (int row = 0; row < doc.entities().size(); ++row) {
        int id = d.entityIdAt(row);
        const auto& e = doc.entities()[row];
        bool isWorld = d.firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) == 0;
        if (e.brushes.isEmpty() && keys.contains({id,-1})) {
            if (isWorld || !d.editable(id) || e.region != MapRegion::Known)
                return invalid(uiText("无法安全写入整组选区。"));
            entities.append(doc.view(e.span));
            entities += '\n';
            ++found;
            continue;
        }
        BrushSelection::Replacements omitted;
        bool used = false;
        for (int i = 0; i < e.brushes.size(); ++i) {
            const auto span = e.brushes[i].span;
            if (keys.contains({id, i})) {
                if (!d.editable(id) || e.region != MapRegion::Known)
                    return invalid(uiText("请选择可编辑的固体。"));
                ++found;
                used = true;
                if (isWorld) {
                    world.append(doc.view(span));
                    world += '\n';
                }
            } else if (!isWorld)
                omitted.insert(span.begin, {span, {}});
        }
        if (used && !isWorld) {
            auto fragment = rewriteMapSpans(doc.view(e.span), e.span.begin, omitted);
            if (!fragment)
                return fragment.error();
            entities += fragment.value() + '\n';
        }
    }
    if (found == 0 || found != keys.size())
        return invalid(uiText("草稿已改变，请重新选择固体。"));
    return readSelection(world + "}\n" + entities);
}
Result<BrushClipboard> BrushClipboard::read(const QByteArray& bytes, std::stop_token stop) {
    return readFragment(bytes, stop, Fragment::Brushes);
}
Result<BrushClipboard> BrushClipboard::readSelection(const QByteArray& bytes) {
    return readFragment(bytes, {}, Fragment::Selection);
}
Result<BrushClipboard> BrushClipboard::readAssembly(const QByteArray& bytes) {
    return readFragment(bytes, {}, Fragment::Assembly);
}
Result<BrushClipboard> BrushClipboard::readFragment(const QByteArray& bytes, std::stop_token stop, Fragment kind) {
    auto doc = MapDocument::parse(bytes);
    if (!doc || doc.value().region() != MapRegion::Known || doc.value().entities().isEmpty())
        return invalid(uiText("剪贴板中的固体选区无法读取。"));
    BrushClipboard clip(doc.value());
    clip.assembly_ = kind == Fragment::Assembly;
    const bool allowPoints = kind != Fragment::Brushes;
    QVector3D low, high;
    QList<const MapBrush*> brushes;
    for (int row = 0; row < clip.source.entities().size(); ++row) {
        const auto& e = clip.source.entities()[row];
        int classes = 0;
        std::optional<QVector3D> point;
        for (const auto& pair : e.pairs) {
            const auto key = clip.source.view(pair.key);
            if (key == "classname") {
                const auto value = clip.source.view(pair.value);
                if (value.trimmed().isEmpty() ||
                    (value.compare("worldspawn", Qt::CaseInsensitive) == 0) != (row == 0))
                    return invalid(uiText("剪贴板实体的类别无效。"));
                ++classes;
            } else if ((clip.assembly_ || (allowPoints && e.brushes.isEmpty())) &&
                       key == "model" && clip.source.view(pair.value).startsWith('*')) {
                return invalid(uiText("剪贴板实体的类别无效。"));
            } else if (row > 0 && key == "origin") {
                auto checked = movedOrigin(clip.source.view(pair.value), {});
                if (!checked)
                    return checked.error();
                if (allowPoints && e.brushes.isEmpty()) {
                    auto v = parseMapVector(clip.source.view(pair.value));
                    if (!v || point) return invalid(uiText("点实体需要唯一的有效 origin。"));
                    point = QVector3D(v.value()[0], v.value()[1], v.value()[2]);
                }
            }
        }
        if (classes != 1 || (!allowPoints && row > 0 && e.brushes.isEmpty()))
            return invalid(uiText("剪贴板只支持地图固体和固体实体。"));
        if (allowPoints && row > 0 && e.brushes.isEmpty()) {
            if (!point) return invalid(uiText("点实体需要唯一的有效 origin。"));
            clip.points.append(*point);
        }
        for (const auto& brush : e.brushes) brushes.append(&brush);
    }
    // Many small brush entities together form a large selection. Partition
    // in MAP order across owners, retaining that order for preview and paste.
    clip.stamps.reserve(brushes.size());
    clip.ghosts.reserve(brushes.size());
    if (!brushes.isEmpty()) {
        std::array<QList<BrushStamp>,8> parts;
        auto ready = prepareBrushBatch(brushes.size(), [&](qsizetype begin, qsizetype end, int slice) -> Result<bool> {
            parts[slice].reserve(end-begin);
            for (auto i = begin; i < end; ++i) {
                if (stop.stop_requested()) return Error{"shape.cancelled", {}, {}};
                auto stamp = BrushStamp::fromParsed(clip.source, *brushes.at(i));
                if (!stamp) return stamp.error();
                parts[slice].append(stamp.value());
            }
            return true;
        });
        if (!ready) return ready.error();
        for (auto& part : parts) for (auto& stamp : part) {
            const auto& mesh = stamp.mesh_;
            if (clip.stamps.isEmpty()) {
                low = mesh.low;
                high = mesh.high;
            }
            for (int axis = 0; axis < 3; ++axis) {
                low[axis] = std::min(low[axis], mesh.low[axis]);
                high[axis] = std::max(high[axis], mesh.high[axis]);
            }
            clip.ghosts.insert({-2, int(clip.stamps.size())});
            clip.stamps.append(std::move(stamp));
        }
    }
    if (clip.stamps.isEmpty() && clip.points.isEmpty())
        return invalid(uiText("剪贴板中没有固体。"));
    if (clip.stamps.isEmpty()) low = high = clip.points.first();
    for (auto p : std::as_const(clip.points))
        for (int axis = 0; axis < 3; ++axis) {
            low[axis] = std::min(low[axis], p[axis]);
            high[axis] = std::max(high[axis], p[axis]);
        }
    clip.anchor = (low + high) * 0.5f;
    clip.extent = (high - low) * 0.5f;
    return clip;
}
Result<BrushClipboard> BrushClipboard::fromSingleBrush(const QByteArray& raw) {
    auto stamp = BrushStamp::read(raw);
    if (!stamp)
        return stamp.error();
    return read("{\n\"classname\" \"worldspawn\"\n" + raw + "\n}\n");
}
Result<BrushClipboard> BrushClipboard::fromPoint(const QByteArray& raw) {
    auto point = PointStamp::read(raw);
    if (!point)
        return point.error();
    auto parsed = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n" + raw);
    if (!parsed)
        return parsed.error();
    BrushClipboard clip(parsed.value());
    const auto& origin = point.value().origin();
    clip.points.append(QVector3D(origin[0], origin[1], origin[2]));
    return clip;
}

PastePreview BrushClipboard::previewSeries(const PasteSeries& options) const {
    PastePreview out;
    if (options.copies < 1 || options.copies > PasteSeries::maxCopies) return out;
    // Bound the live overlay independently of the number of objects being pasted.
    const int budget = 32768 / options.copies;
    out.boundsOnly = points.size() * 2 + stamps.size() * 6 > budget;
    for (const auto& stamp : stamps) {
        if (out.boundsOnly) break;
        std::set<std::array<float, 6>> seen;
        for (const auto& face : stamp.mesh_.faces) {
            const auto& v = face.vertices;
            for (qsizetype i = 0; i < v.size(); ++i) {
                auto a = v[i], b = v[(i + 1) % v.size()];
                if (std::array{a.x(),a.y(),a.z()} > std::array{b.x(),b.y(),b.z()}) std::swap(a,b);
                if (seen.insert({a.x(),a.y(),a.z(),b.x(),b.y(),b.z()}).second)
                    out.sourceEdges.append({a,b});
            }
            if (out.sourceEdges.size() + 2 * points.size() > budget) {
                out.boundsOnly = true;
                break;
            }
        }
    }
    if (out.boundsOnly) {
        out.sourceEdges.clear();
        for (int mask = 0; mask < 8; ++mask) {
            auto a = anchor - extent;
            for (int j = 0; j < 3; ++j)
                if (mask & (1 << j)) a[j] = anchor[j] + extent[j];
            for (int j = 0; j < 3; ++j) {
                if (mask & (1 << j)) continue;
                auto b = a;
                b[j] = anchor[j] + extent[j];
                out.sourceEdges.append({a,b});
            }
        }
    } else {
        out.sourcePoints = points;
    }
    const auto rotate = [](const BrushRotation& rotation, QVector3D v) {
        const auto q = rotation.apply({v.x(),v.y(),v.z()});
        return QVector3D(q[0],q[1],q[2]);
    };
    const auto brushEdges = out.sourceEdges.size();
    // Point entities translate in world space. Only their facing rotates.
    if (!out.sourcePoints.isEmpty()) {
        int index = 0;
        for (int row = 1; row < source.entities().size(); ++row) {
            const auto& entity = source.entities()[row];
            if (!entity.brushes.isEmpty()) continue;
            const auto origin = out.sourcePoints.at(index++);
            std::optional<BrushRotation> orientation;
            for (const auto& pair : entity.pairs) {
                const auto key = source.view(pair.key);
                if (key != "angles" && key != "angle") continue;
                auto r = pointRotation(key,source.view(pair.value));
                if (r) orientation = r.value();
                break;
            }
            if (orientation || (options.rotatePointAngles && !options.preserveMissingAngles))
                out.sourceEdges.append({origin,origin + rotate(orientation.value_or(BrushRotation{}),{16,0,0})});
        }
    }
    out.edges.reserve(options.copies * out.sourceEdges.size());
    out.points.reserve(options.copies * out.sourcePoints.size());
    PasteSteps steps(options);
    for (int i = 1; i <= options.copies; ++i) {
        const auto delta = steps.next(i);
        const auto moved = [&](QVector3D p) { return anchor + rotate(steps.rotation,p-anchor) + delta; };
        for (qsizetype k = 0; k < out.sourceEdges.size(); ++k) {
            const auto& [a,b] = out.sourceEdges.at(k);
            if (k < brushEdges && !stamps.isEmpty())
                out.edges.append({moved(a),moved(b)});
            else if (!out.boundsOnly && options.rotatePointAngles)
                out.edges.append({a+delta,a+delta+rotate(steps.rotation,b-a)});
            else
                out.edges.append({a+delta,b+delta});
        }
        for (const auto& p : std::as_const(out.sourcePoints)) out.points.append(p+delta);
    }
    return out;
}
void BrushClipboard::appendPreview(BrushScene& scene) const {
    for (int i = 0; i < stamps.size(); ++i) {
        auto mesh = stamps[i].mesh_;
        mesh.entity = -2;
        mesh.index = i;
        scene.brushes.append(std::move(mesh));
    }
}
Result<BrushKeys> BrushClipboard::paste(MapDraft& d, QVector3D delta) const {
    auto pasted = pasteSeries(d, {1, delta, {}});
    if (!pasted)
        return pasted.error();
    return pasted.value().brushes;
}
Result<PastedSelection> BrushClipboard::pasteCut(MapDraft& d, const PasteSeries& options,
                                                const BrushKeys& originals, int originalPoint) const {
    MapDraft staged(d.original_);
    staged.current_ = d.current_;
    staged.originalIds_ = d.originalIds_;
    staged.originalEntityIds_ = d.originalEntityIds_;
    staged.nextEntityId_ = d.nextEntityId_;
    staged.nextId_ = d.nextId_;
    staged.setUndoLimit(0);
    auto erased = originals.isEmpty() ? staged.removePoint(originalPoint)
                                      : BrushSelection::erase(staged, BrushScene::build(staged), originals);
    if (!erased) return erased.error();
    auto paste = pasteCopies(staged, options, true);
    if (!paste) return paste.error();
    d.nextEntityId_ = staged.nextEntityId_;
    d.publish(std::move(staged.current_), staged.nextId_, "paste_cut");
    return paste;
}
BrushClipboard BrushClipboard::movingWorld(std::shared_future<std::shared_ptr<MapDraft>> snapshot,
                                           BrushKeys keys, QVector3D low, QVector3D high) {
    // Only the portable clipboard owns the serialized brushes.
    BrushClipboard clip(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}").value());
    clip.movedWorld = std::move(snapshot);
    clip.ghosts = std::move(keys);
    clip.anchor = (low+high)*.5f;
    clip.extent = (high-low)*.5f;
    return clip;
}
Result<PastedSelection> BrushClipboard::pasteSeries(MapDraft& d, const PasteSeries& options,
                                                       const BrushScene* previous, BrushScene* prepared) const {
    if (localWorld()) {
        std::shared_ptr<MapDraft> moved;
        try { moved = movedWorld.get(); }
        catch (const std::future_error&) {}
        if (!moved || options.copies!=1 || !options.degrees.isNull() || d.document().entities().isEmpty() ||
            moved->document().entities().size()!=1 || moved->document().entities().first().brushes.size()!=ghosts.size() ||
            !d.acceptsFragmentEncoding(moved->document().originalBytes()))
            return invalid(uiText("无法读取移动后的固体，请重新复制。"));
        const auto first = d.document().entities().first().brushes.size();
        auto fast = BrushSelection::translateWorld(d,moved->document(),nullptr,options.offset,true,true,previous,prepared);
        if (!fast) return fast.error();
        if (!fast.value()) return invalid(uiText("无法向目标地图粘贴此选区。"));
        PastedSelection copy;
        copy.brushes.reserve(ghosts.size());
        for (int i=0;i<ghosts.size();++i) copy.brushes.insert({d.entityIdAt(0),int(first)+i});
        return copy;
    }
    return pasteCopies(d, options, false);
}
Result<PastedSelection> BrushClipboard::pasteCopies(MapDraft& d, const PasteSeries& options, bool movingFirst) const {
    if (options.copies < 1 || options.copies > PasteSeries::maxCopies)
        return invalid(uiText("副本数量超出范围。"));
    if (!d.acceptsFragmentEncoding(source.originalBytes()))
        return invalid(uiText("选区含有无效的 UTF-8 字节，无法粘贴到当前地图。"));
    if (stamps.isEmpty() && d.document().region() == MapRegion::Damaged)
        return invalid(uiText("当前地图无法安全插入这个点实体。"));
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(options.offset[i]) || !std::isfinite(options.degrees[i]))
            return invalid(uiText("偏移和角度必须是有限数值。"));
    const int firstNewRow = int(d.document().entities().size());
    int world = -1;
    for (int row = 0; row < firstNewRow; ++row) {
        const int id = d.entityIdAt(row);
        if (d.firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) == 0) {
            if (world >= 0)
                return invalid(uiText("地图包含多个 worldspawn。"));
            world = id;
        }
    }
    if (!d.editable(world) || d.document().entities()[d.rowOfEntity(world)].region != MapRegion::Known)
        return invalid(uiText("需要一个可编辑的 worldspawn。"));
    const auto& destWorld = d.document().entities()[d.rowOfEntity(world)];
    const int firstBrush = int(destWorld.brushes.size());
    if (options.copies==1 && options.degrees.isNull() && source.entities().size()==1 && stamps.size()>=512) {
        auto fast = BrushSelection::translateWorld(d,source,nullptr,options.offset,true,true);
        if (!fast) return fast.error();
        if (fast.value()) {
            PastedSelection copy;
            copy.brushes.reserve(stamps.size());
            for (int i=0;i<stamps.size();++i) copy.brushes.insert({world,firstBrush+i});
            return copy;
        }
    }
    QByteArray worldBrushes, owners;
    PasteSteps steps(options);
    QSet<QByteArray> occupied;
    QList<QByteArray> internal;
    if (options.relinkClones) {
        for (const auto& owner : d.document().entities())
            for (const auto& pair : owner.pairs)
                if (d.document().view(pair.key) == "targetname") occupied.insert(d.document().view(pair.value).toByteArray());
        for (const auto& owner : source.entities())
            for (const auto& pair : owner.pairs) {
                const auto name = source.view(pair.value).toByteArray();
                if (source.view(pair.key) == "targetname" && !name.isEmpty() && !internal.contains(name)) {
                    internal << name;
                    occupied.insert(name);
                }
            }
    }
    QHash<QByteArray,int> nextSuffix;
    for (int i = 1; i <= options.copies; ++i) {
        const auto delta = steps.next(i);
        QHash<QByteArray,QByteArray> names;
        // A cut moves the first instance. Existing entities may still target its original name.
        if (!movingFirst || i > 1) {
            for (const auto& base : internal) {
                QByteArray candidate;
                do { candidate = base + "_copy" + QByteArray::number(++nextSuffix[base]); }
                while (occupied.contains(candidate));
                occupied.insert(candidate);
                names.insert(base, candidate);
            }
        }
        auto result = appendCopy(d, world, delta, steps.rotation, options, names, worldBrushes, owners);
        if (!result)
            return invalid(uiText("第 %1 份：%2").arg(i).arg(result.error().message));
    }
    const int perCopy = int(source.entities().size()) - 1;
    if (owners.isEmpty() && !worldBrushes.isEmpty() && d.document().region()==MapRegion::Known) {
        // Reuse the unchanged world prefix. appendMapBrushes supplies the final newline.
        worldBrushes.chop(1);
        const auto row = d.rowOfEntity(world);
        auto parsed = appendMapBrushes(d.document(),row,worldBrushes);
        if (!parsed) return parsed.error();
        if (parsed.value().entities().size()!=firstNewRow || parsed.value().region()!=MapRegion::Known ||
            parsed.value().entities()[row].brushes.size()!=firstBrush + options.copies * stamps.size())
            return invalid(uiText("无法安全写入整组选区。"));
        auto next = d.current_;
        next.document = parsed.value();
        d.publish(std::move(next),d.nextId_,"paste_selection");
    } else {
        BrushSelection::Replacements changes;
        if (!worldBrushes.isEmpty()) {
            const auto pos = destWorld.span.end - 1;
            changes.insert(pos, {{pos, pos}, '\n' + worldBrushes});
        }
        if (!owners.isEmpty()) {
            const auto pos = d.document().originalBytes().size();
            changes.insert(pos, {{pos, pos}, '\n' + owners});
        }
        auto result = BrushSelection::commit(d, changes, "paste_selection", {}, options.copies * perCopy);
        if (!result) return result.error();
    }
    PastedSelection selected;
    for (int copy = 0; copy < options.copies; ++copy)
        for (int row = 0; row < source.entities().size(); ++row) {
            int id = row ? d.entityIdAt(firstNewRow + copy * perCopy + row - 1) : world;
            int count = int(source.entities()[row].brushes.size());
            if (row && !count) {
                selected.lastPoint = id;
                selected.points.insert(id);
            }
            for (int i = 0; i < count; ++i)
                selected.brushes.insert({id, row ? i : firstBrush + copy * count + i});
        }
    return selected;
}
Result<bool> BrushClipboard::appendCopy(const MapDraft& d, int world, QVector3D delta,
                                        const BrushRotation& rotation, const PasteSeries& options,
                                        const QHash<QByteArray,QByteArray>& names, QByteArray& worldBrushes,
                                        QByteArray& owners) const {
    QHash<QUuid, QUuid> groups;
    const auto budget = maxMapBytes - d.document().originalBytes().size();
    // A group can span several owners or batches. Allocate its new identity
    // once, and never mutate the table while a batch is running.
    qsizetype member = 0, first = 0;
    QList<QByteArray> prepared;
    const auto prepare = [&]() -> Result<bool> {
        first = member;
        const auto count = std::min<qsizetype>(4096,stamps.size()-first);
        for (qsizetype i=0; i<count; ++i) {
            const auto old = stamps[first+i].mesh_.group;
            if (!old.isNull() && !groups.contains(old))
                groups.insert(old, QUuid::createUuid());
        }
        prepared.resize(count);
        auto* output = prepared.data();
        return prepareBrushBatch(count, [&](qsizetype begin, qsizetype end, int) -> Result<bool> {
            for (auto i = begin; i < end; ++i) {
                const auto& stamp = stamps[first+i];
                auto raw = stamp.placedBytes(d, world, delta, groups.value(stamp.mesh_.group), rotation, anchor);
                if (!raw) return raw.error();
                auto checked = BrushStamp::read(raw.value());
                if (!checked) return checked.error();
                output[i] = raw.value();
            }
            return true;
        });
    };
    for (int row = 0; row < source.entities().size(); ++row) {
        const auto& e = source.entities()[row];
        BrushSelection::Replacements patches;
        for (const auto& b : e.brushes) {
            if (member-first == prepared.size()) {
                auto ready = prepare();
                if (!ready) return ready.error();
            }
            const auto& raw = prepared.at(member-first);
            ++member;
            if (worldBrushes.size() + owners.size() + raw.size() + 1 > budget)
                return invalid(uiText("结果超出 MAP 大小限制。"));
            if (!row)
                worldBrushes.append(raw).append('\n');
            else
                patches.insert(b.span.begin, {b.span, raw});
        }
        if (!row)
            continue;
        const bool point = e.brushes.isEmpty();
        bool oriented = false;
        for (const auto& p : e.pairs) {
            const auto key = source.view(p.key);
            if ((key == "targetname" || key == "target" || key == "killtarget" || key == "master") &&
                names.contains(source.view(p.value).toByteArray()))
                patches.insert(p.value.begin, {p.value, names.value(source.view(p.value).toByteArray())});
            if (key == "origin" && (!delta.isNull() || !rotation.isIdentity())) {
                auto moved =
                    movedOrigin(source.view(p.value), delta, {point ? BrushRotation{} : rotation}, anchor);
                if (!moved)
                    return moved.error();
                patches.insert(p.value.begin, {p.value, moved.value()});
            }
            if (point && options.rotatePointAngles && !rotation.isIdentity() && (key == "angles" || key == "angle")) {
                auto facing = pointRotation(key,source.view(p.value));
                if (!facing) return facing.error();
                const auto angles = facing.value().followedBy(rotation).entityAngles();
                if (key == "angle" && std::abs(angles[0]) < 1e-9 && std::abs(angles[2]) < 1e-9) {
                    const auto yaw = std::fmod(angles[1] + 360.0, 360.0);
                    patches.insert(p.value.begin, {p.value, QByteArray::number(yaw, 'g', 17)});
                } else {
                    if (key == "angle")
                        patches.insert(p.key.begin, {p.key, "angles"});
                    patches.insert(p.value.begin, {p.value, mapVectorBytes(angles)});
                }
                oriented = true;
            }
        }
        if (point && options.rotatePointAngles && !options.preserveMissingAngles && !rotation.isIdentity() && !oriented) {
            const auto pos = e.span.end - 1;
            patches.insert(pos, {{pos, pos}, "\n\"angles\" \"" + mapVectorBytes(rotation.entityAngles()) + "\"\n"});
        }
        auto owner = rewriteMapSpans(source.view(e.span), e.span.begin, patches);
        if (!owner)
            return owner.error();
        if (worldBrushes.size() + owners.size() + owner.value().size() + 1 > budget)
            return invalid(uiText("结果超出 MAP 大小限制。"));
        owners += owner.value() + '\n';
    }
    return true;
}
} // namespace gams
