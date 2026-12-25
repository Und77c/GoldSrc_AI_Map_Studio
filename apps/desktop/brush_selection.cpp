#include "ui_language.h"
#include "core/map_core/brush_group.h"
#include "core/map_core/document_edit.h"
#include "core/map_core/source.h"
#include "brush_selection.h"
#include "qa_trace.h"
#include "brush_batch.h"
#include "brush_stamp.h"
#include <cmath>

namespace gams {
namespace {
Error invalid(QString message) { return {"brush.selection", std::move(message), "MAP"}; }
Result<QList<const SceneBrush*>> resolve(const MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                         QSet<int>* points = nullptr) {
    QList<const SceneBrush*> result;
    for (const auto& b : scene.brushes) {
        if (!keys.contains({b.entity, b.index}))
            continue;
        if (!d.editable(b.entity) || b.sourceDigest != d.document().sha256() || b.index < 0 ||
            b.index >= d.document().entities()[d.rowOfEntity(b.entity)].brushes.size())
            return invalid(uiText("草稿已改变，请重新选择固体。"));
        result.append(&b);
    }
    // Only deletion accepts mixed keys. Other operations still require every key to be a brush.
    if (points && result.size() != keys.size()) {
        for (const auto& [id,index] : keys) {
            if (index != -1) continue;
            if (!d.editable(id) || !d.document().entities().at(d.rowOfEntity(id)).brushes.isEmpty() ||
                d.firstValue(id,"classname").compare("worldspawn",Qt::CaseInsensitive) == 0)
                return invalid(uiText("无法安全写入整组选区。"));
            points->insert(id);
        }
    }
    if (keys.isEmpty() || result.size() + (points ? points->size() : 0) != keys.size())
        return invalid(uiText("请选择当前地图中的固体。"));
    return result;
}
MapSpan spanOf(const MapDraft& d, const SceneBrush& b) {
    return d.document().entities()[d.rowOfEntity(b.entity)].brushes[b.index].span;
}
struct Bounds {
    QVector3D low, high;
    void include(const SceneBrush& b) {
        for (int axis = 0; axis < 3; ++axis) {
            low[axis] = std::min(low[axis], b.low[axis]);
            high[axis] = std::max(high[axis], b.high[axis]);
        }
    }
    QVector3D center() const { return (low + high) * 0.5f; }
    float anchor(int axis, BrushAlignment alignment) const {
        switch (alignment) {
        case BrushAlignment::Minimum:
            return low[axis];
        case BrushAlignment::Maximum:
            return high[axis];
        case BrushAlignment::Center:
            return center()[axis];
        }
        Q_UNREACHABLE();
    }
};
Bounds boundsOf(const QList<const SceneBrush*>& selected) {
    Bounds bounds{selected.first()->low, selected.first()->high};
    for (const auto* brush : selected)
        bounds.include(*brush);
    return bounds;
}
Result<bool> stagePoints(const MapDraft& d, const QSet<int>& points, QVector3D delta,
                         const BrushLinearTransform& linear, QVector3D pivot, MapReplacements& changes) {
    const auto& doc = d.document();
    for (int id : points) {
        if (!d.editable(id) || d.firstValue(id,"classname")=="worldspawn")
            return invalid(uiText("无法安全写入整组选区。"));
        const auto& owner = doc.entities().at(d.rowOfEntity(id));
        const auto origin = std::find_if(owner.pairs.cbegin(),owner.pairs.cend(),[&](const auto& pair) {
            return doc.view(pair.key)=="origin";
        });
        if (!owner.brushes.isEmpty() || origin==owner.pairs.cend())
            return invalid(uiText("无法安全写入整组选区。"));
        auto value = movedOrigin(doc.view(origin->value),delta,linear,pivot);
        if (!value) return value.error();
        changes.insert(origin->value.begin,{origin->value,value.value()});
    }
    return true;
}
// Only the first entity can use the block writer. Everything following it
// must be staged separately and passed to the same atomic document join.
qsizetype worldPrefix(const MapDraft& d, const QList<const SceneBrush*>& items) {
    if (items.size()<512) return 0;
    const auto id = d.entityIdAt(0);
    if (d.firstValue(id,"classname")!="worldspawn") return 0;
    qsizetype n = 0;
    while (n<items.size() && items[n]->entity==id) ++n;
    if (n<512 || std::any_of(items.cbegin()+n,items.cend(),[&](const auto* b){return b->entity==id;}))
        return 0;
    return n;
}
} // namespace
Result<bool> BrushSelection::commit(MapDraft& d, const Replacements& changes, QString reason,
                                    const QSet<int>& removedOwners, int appendedOwners) {
    return commitValidated(d,changes,std::move(reason),removedOwners,appendedOwners,{});
}
Result<bool> BrushSelection::commitValidated(MapDraft& d, const Replacements& changes, QString reason,
                                             const QSet<int>& removedOwners, int appendedOwners,
                                             const QHash<qsizetype,MapDocument>& checked) {
    if (changes.isEmpty())
        return true;
#ifdef GAMS_QA_TRACE
    // These synchronous draft helpers have no widget. Only the UI thread
    // has a session, and only the phase name and timing are recorded.
    std::optional<QaOperation> phase;
    if (reason=="reshape_selection") phase.emplace(nullptr,"rewrite_brush_spans");
#endif
    auto out = rewriteMapSpans(d.document().originalBytes(), 0, changes);
    if (!out)
        return out.error();
#ifdef GAMS_QA_TRACE
    if (phase) phase.emplace(nullptr,"validate_brush_document");
#endif
    auto parsed = !checked.isEmpty() ? parseMapWithBrushes(std::move(out.value()),checked)
                : reason=="reshape_selection" ? reparseMapBrushes(d.document(),std::move(out.value()),changes)
                : MapDocument::parse(out.value());
    if (!parsed ||
        parsed.value().entities().size() !=
            d.document().entities().size() - removedOwners.size() + appendedOwners ||
        parsed.value().diagnostics().size() != d.document().diagnostics().size())
        return invalid(uiText("无法安全写入整组选区。"));
    auto next = d.current_;
    next.document = parsed.value();
    for (int row = int(next.entityIds.size()) - 1; row >= 0; --row) {
        if (removedOwners.contains(next.entityIds[row])) {
            next.entityIds.removeAt(row);
            next.ids.removeAt(row);
        }
    }
    PairId nextPair = d.nextId_;
    auto nextEntity = d.nextEntityId_;
    for (qsizetype row = next.ids.size(); row < next.document.entities().size(); ++row) {
        if (next.document.entities()[row].region != MapRegion::Known)
            return invalid(uiText("粘贴的实体无法完整读取。"));
        QList<PairId> fields;
        for (qsizetype i = 0; i < next.document.entities()[row].pairs.size(); ++i)
            fields.append(nextPair++);
        next.ids.append(std::move(fields));
        next.entityIds.append(nextEntity++);
    }
    d.nextEntityId_ = nextEntity;
#ifdef GAMS_QA_TRACE
    if (phase) phase.emplace(nullptr,"publish_undo_history");
#endif
    d.publish(std::move(next), nextPair, std::move(reason));
    return true;
}
Result<bool> BrushSelection::erase(MapDraft& d, const BrushScene& scene, const BrushKeys& keys) {
    return replaceWithModels(d, scene, keys, {}, 0);
}
Result<bool> BrushSelection::replaceWithModels(MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                               const QByteArray& models, int count) {
    QSet<int> points;
    auto selected = resolve(d, scene, keys, count ? nullptr : &points);
    if (!selected)
        return selected.error();
    const auto& doc = d.document();
    if (!count && keys.size()>=512 && doc.region()==MapRegion::Known && doc.entities().size()==1 &&
        doc.entities().first().brushes.size()==keys.size() && d.firstValue(d.entityIdAt(0),"classname")=="worldspawn") {
        // The complete validated world is being removed. Keep even the
        // comments between brushes without a sorted replacement per brush.
        const auto& world = doc.entities().first();
        QByteArray remaining;
        qsizetype from = 0;
        for (const auto& b : world.brushes) {
            remaining.append(doc.view({from,b.span.begin}));
            from = b.span.end;
        }
        remaining.append(doc.view({from,doc.originalBytes().size()}));
        auto parsed = MapDocument::parse(remaining);
        if (!parsed || parsed.value().region()!=MapRegion::Known || parsed.value().entities().size()!=1 ||
            !parsed.value().entities().first().brushes.isEmpty() ||
            parsed.value().entities().first().pairs.size()!=world.pairs.size())
            return invalid(uiText("无法安全删除全部固体。"));
        auto next = d.current_;
        next.document = parsed.value();
        d.publish(std::move(next),d.nextId_,"delete_selection");
        return true;
    }
    QHash<int, QList<int>> perOwner;
    // A point has zero brushes, so the complete-owner removal below also covers it.
    for (int id : std::as_const(points)) perOwner.insert(id, {});
    for (const auto* b : selected.value())
        perOwner[b->entity].append(b->index);
    Replacements changes;
    QSet<int> removed;
    for (auto it = perOwner.cbegin(); it != perOwner.cend(); ++it) {
        const int id = it.key();
        const auto& owner = d.document().entities()[d.rowOfEntity(id)];
        if (owner.region != MapRegion::Known)
            return invalid(uiText("无法编辑未完整解析的实体。"));
        if (it.value().size() == owner.brushes.size() &&
            d.firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) != 0) {
            changes.insert(owner.span.begin, {owner.span, {}});
            removed.insert(id);
        } else {
            for (int index : it.value()) {
                auto span = owner.brushes[index].span;
                changes.insert(span.begin, {span, {}});
            }
        }
    }
    if (count) {
        const auto pos = doc.originalBytes().size();
        changes.insert(pos, {{pos, pos}, models});
        return commit(d, changes, "convert_to_mdl", removed, count);
    }
    return commit(d, changes, "delete_selection", removed);
}
Result<bool> BrushSelection::setGroup(MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                      QUuid group) {
    if (!group.isNull() && keys.size() < 2)
        return invalid(uiText("请至少选择两个固体。"));
    auto selected = resolve(d, scene, keys);
    if (!selected)
        return selected.error();
    Replacements changes;
    for (auto* b : selected.value()) {
        if (b->group == group)
            continue;
        auto span = spanOf(d, *b);
        changes.insert(span.begin, {span, withBrushGroup(d.document().view(span).toByteArray(), group)});
    }
    return commit(d, changes, group.isNull() ? "ungroup_brushes" : "group_brushes");
}
Result<bool> BrushSelection::stageTransform(const MapDraft& d, const SceneBrush& brush, QVector3D delta,
                                            const BrushLinearTransform& matrix, QVector3D pivot,
                                            Replacements& changes, bool fitClassic, bool lockMove,
                                            bool lockScale, const QString& texture, QHash<qsizetype,MapDocument>* fragments) {
    // resolve() already checked the revision and index. Use the parsed source
    // planes directly instead of serializing and parsing the old brush again.
    const auto& owner = d.document().entities()[d.rowOfEntity(brush.entity)];
    auto stamp = BrushStamp::fromParsed(d.document(),owner.brushes[brush.index]);
    if (!stamp)
        return stamp.error();
    auto raw = stamp.value().transform(delta, matrix, std::nullopt, pivot, fitClassic, lockMove, lockScale);
    if (!raw)
        return raw.error();
    auto checked = BrushStamp::read(raw.value());
    if (!checked)
        return checked.error();
    auto bytes = raw.value();
    if (!texture.isEmpty()) {
        if (!validBrushTexture(texture))
            return invalid(uiText("请输入有效的纹理名。"));
        const auto& source = checked.value().brush_;
        for (auto it = source.faces.crbegin(); it != source.faces.crend(); ++it)
            bytes.replace(it->texture.begin - source.span.begin, it->texture.end - it->texture.begin,
                          texture.toLatin1());
    }
    const auto span = spanOf(d, brush);
    changes.insert(span.begin, {span, bytes});
    if (fragments) fragments->insert(span.begin,checked.value().doc_);
    return true;
}
Result<bool> BrushSelection::transformComponents(MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                                 const ComponentTransform& options) {
    return transformComponents(d,scene,keys,options,nullptr);
}
Result<bool> BrushSelection::transformComponents(MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                                 const ComponentTransform& options, BrushScene* prepared,
                                                 const QSet<int>& points) {
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(options.offset[axis]) || !std::isfinite(options.degrees[axis]) ||
            !std::isfinite(options.scale[axis]) || options.scale[axis] == 0)
            return invalid(uiText("请输入有效数字，各轴的缩放比例都不能为 0。"));
    }
    auto selected = resolve(d, scene, keys);
    if (!selected)
        return selected.error();
    const auto& shear = options.shear;
    if (!std::isfinite(shear.factor) || shear.movedAxis < 0 || shear.movedAxis > 2 ||
        shear.alongAxis < 0 || shear.alongAxis > 2 || shear.movedAxis == shear.alongAxis)
        return invalid(uiText("倾斜需要两个不同的轴和有效的比例。"));
    const auto linear = options.linear();
    if (linear.isIdentity() && options.offset.isNull() && options.texture.isEmpty())
        return true;
    const auto& items = selected.value();
    const auto pivot = options.pivot ? *options.pivot : boundsOf(items).center();
    std::array<Replacements,8> parts;
    auto& changes = parts.front();
    auto origins = stagePoints(d,points,options.offset,linear,pivot,changes);
    if (!origins) return origins.error();
    const bool scaleDrag = prepared && !scene.omitted && options.texture.isEmpty() &&
        options.lockMove==options.lockScale && options.degrees.isNull() && options.shear.factor==0 &&
        options.scale!=QVector3D(1,1,1) && options.scale.x()>0 && options.scale.y()>0 && options.scale.z()>0;
    const bool worldOnly = d.document().entities().size()==1 && d.firstValue(d.entityIdAt(0),"classname")=="worldspawn";
    const auto prefix = !scaleDrag ? 0 : worldOnly ? items.size() : worldPrefix(d,items);
    QHash<int, int> members;
    for (auto i=prefix;i<items.size();++i) ++members[items[i]->entity];
    // A brush entity's explicit pivot follows it only when all of its brushes participate.
    const auto& doc = d.document();
    for (auto it = members.cbegin(); it != members.cend(); ++it) {
        const auto& owner = doc.entities()[d.rowOfEntity(it.key())];
        if (owner.brushes.size() != it.value() || d.firstValue(it.key(), "classname") == "worldspawn")
            continue;
        for (const auto& pair : owner.pairs) {
            if (doc.view(pair.key) != "origin")
                continue;
            auto origin = movedOrigin(doc.view(pair.value), options.offset, linear, pivot);
            if (!origin)
                return origin.error();
            changes.insert(pair.value.begin, {pair.value, origin.value()});
        }
    }
    auto stage = [&](qsizetype first, qsizetype last) -> Result<bool> {
        auto ready = prepareBrushBatch(last-first,[&](qsizetype begin, qsizetype end, int slice) -> Result<bool> {
            for (auto i=begin; i<end; ++i) {
                auto result = stageTransform(d,*items[first+i],options.offset,linear,pivot,parts[slice],true,
                                             options.lockMove,options.lockScale,options.texture);
                if (!result) return result.error();
            }
            return true;
        });
        if (!ready) return ready.error();
        for (size_t i=1;i<parts.size();++i) changes.insert(std::move(parts[i]));
        return true;
    };
    auto ready = stage(prefix,items.size());
    if (!ready) return ready.error();
    if (prefix) {
        BrushKeys world;
        if (prefix!=items.size()) {
            world.reserve(prefix);
            for (qsizetype i=0;i<prefix;++i) world.insert({items[i]->entity,items[i]->index});
        }
        auto fast = transformWorld(d,doc,world.isEmpty() ? &keys : &world,options.offset,false,options.lockMove,
                                   &scene,prepared,options.scale,pivot,changes);
        if (!fast || fast.value()) return fast;
        ready = stage(0,prefix);
        if (!ready) return ready.error();
    }
    return commit(d,changes,"transform_components");
}
Result<bool> BrushSelection::align(MapDraft& d, const BrushScene& scene, const BrushKeys& keys, int axis,
                                   BrushAlignment alignment,bool lock) {
    if (axis < 0 || axis > 2 || keys.size() < 2)
        return invalid(uiText("请多选固体并指定对齐轴。"));
    auto selected = resolve(d, scene, keys);
    if (!selected)
        return selected.error();
    const float target = boundsOf(selected.value()).anchor(axis, alignment);
    QHash<QUuid, Bounds> groups;
    for (const auto* b : selected.value()) {
        if (b->group.isNull())
            continue;
        auto it = groups.find(b->group);
        if (it == groups.end())
            groups.insert(b->group, {b->low, b->high});
        else
            it->include(*b);
    }
    Replacements changes;
    for (const auto* b : selected.value()) {
        const auto bounds = b->group.isNull() ? Bounds{b->low, b->high} : groups.value(b->group);
        QVector3D delta;
        delta[axis] = target - bounds.anchor(axis, alignment);
        if (delta[axis] == 0)
            continue;
        auto result = stageTransform(d, *b, delta, {}, {}, changes,false,lock,lock);
        if (!result)
            return result.error();
    }
    return commit(d, changes, "align_selection");
}
Result<bool> BrushSelection::mirror(MapDraft& d, const BrushScene& scene, const BrushKeys& keys, int axis,bool lock) {
    if (axis < 0 || axis > 2)
        return invalid(uiText("请选择 X、Y 或 Z 轴。"));
    auto selected = resolve(d, scene, keys);
    if (!selected)
        return selected.error();
    const auto pivot = boundsOf(selected.value()).center();
    const auto matrix = BrushRotation::mirror(axis);
    Replacements changes;
    for (const auto* b : selected.value()) {
        auto result = stageTransform(d, *b, {}, {matrix}, pivot, changes,false,lock,lock);
        if (!result)
            return result.error();
    }
    return commit(d, changes, "mirror_selection");
}
Result<bool> BrushSelection::translateWorld(MapDraft& d, const MapDocument& source, const BrushKeys* selection,
                                            QVector3D delta, bool append, bool lock,
                                            const BrushScene* previous, BrushScene* prepared) {
    return transformWorld(d,source,selection,delta,append,lock,previous,prepared,{1,1,1},{});
}
Result<bool> BrushSelection::transformWorld(MapDraft& d, const MapDocument& source, const BrushKeys* selection,
                                            QVector3D delta, bool append, bool lock,
                                            const BrushScene* previous, BrushScene* prepared,
                                            QVector3D scale, QVector3D pivot, const MapReplacements& following) {
    const bool scaling = scale!=QVector3D(1,1,1);
    if (source.region()!=MapRegion::Known || d.document().region()!=MapRegion::Known ||
        source.entities().isEmpty() || d.document().entities().isEmpty()) return false;
    const auto& world = source.entities().first();
    const auto count = world.brushes.size();
    const auto id = d.entityIdAt(0);
    if (count<512 || !d.editable(id) || d.firstValue(id,"classname")!="worldspawn" ||
        (!append && !world.pairs.isEmpty() && world.pairs.last().span.end>world.brushes.first().span.begin))
        return false;
    if (selection) {
        if (&source!=&d.document() || selection->isEmpty() || (append && selection->size()!=count)) return false;
        for (const auto& key : *selection)
            if (key.first!=id || key.second<0 || key.second>=count) return false;
    } else if (!append || source.entities().size()!=1) return false;
    if (append) {
        for (int row=1;row<d.document().entities().size();++row)
            if (d.firstValue(d.entityIdAt(row),"classname").compare("worldspawn",Qt::CaseInsensitive)==0)
                return false;
        const auto& dest = d.document().entities().first().brushes;
        if (!dest.isEmpty() && (dest.first().faces.isEmpty() ||
            dest.first().faces.first().projection!=MapProjection::Valve220)) return false;
        if (dest.isEmpty() && d.firstValue(id,"mapversion")!="220") return false;
    }
    const bool partial = selection && selection->size()!=count;
    QByteArray mask;
    if (partial) {
        mask = QByteArray(count,'\0');
        for (const auto& key : *selection) mask[key.second]=1;
    }
    QHash<QUuid,QUuid> groups;
    for (const auto& b : world.brushes) {
        if (b.faces.size()<4 || b.faces.size()>128) return false;
        for (const auto& f : b.faces)
            if (f.projection!=MapProjection::Valve220) return false;
        if (append) {
            const auto group = brushGroup(source.view(b.span));
            if (!group.isNull() && !groups.contains(group)) groups.insert(group,QUuid::createUuid());
        }
    }
    // The closure check already computes every polygon. Retain those same
    // intersections for the editor instead of clipping a second time. Reuse
    // metadata only for a complete, unfiltered, current world in MAP order.
    const auto& owner = d.document().entities().first();
    const auto prefix = append ? owner.brushes.size() : 0;
    const bool mixed = d.document().entities().size()>1;
    const bool retain = previous && prepared && (!append || (!mixed && count>=32768)) &&
        !previous->omitted && !owner.brushes.isEmpty() && previous->brushes.size()>=owner.brushes.size() &&
        (mixed || (previous->points.isEmpty() && previous->entityLabels.isEmpty() &&
                   previous->brushes.size()==owner.brushes.size())) &&
        std::all_of(previous->brushes.cbegin(),previous->brushes.cbegin()+owner.brushes.size(),[&](const SceneBrush& b) {
            return b.entity==id && b.index==&b-previous->brushes.constData() && b.sourceDigest==d.document().sha256();
        });
    BrushScene result;
    SceneBrush* output = nullptr;
    if (retain) {
        result.brushes.resize(prefix+count);
        output = result.brushes.data();
        if (prefix) std::copy(previous->brushes.cbegin(),previous->brushes.cend(),output);
    }
    std::array<std::optional<MapDocument>,8> parts;
    auto ready = prepareBrushBatch(count,[&](qsizetype begin, qsizetype end, int slice) -> Result<bool> {
        auto part = scaling ? scaleMapBlock(source,begin,end,scale,pivot,delta,lock,mask)
                            : translateMapBlock(source,begin,end,delta,lock,append,mask,groups);
        if (!part) return part.error();
        QList<BrushPolygon> polygons;
        QVector3D low, high;
        SurfaceNames names;
        auto index = begin;
        for (const auto& b : part.value().entities().first().brushes) {
            const auto i = index++;
            if (partial && !mask.at(i)) {
                if (retain) output[i] = previous->brushes.at(i);
                continue;
            }
            if (retain) {
                auto& solid = output[prefix+i];
                solid.entity = id;
                solid.index = int(prefix+i);
                const auto& worldSettings = previous->brushes.first();
                solid.renderAmount = worldSettings.renderAmount;
                solid.renderEffect = worldSettings.renderEffect;
                solid.renderMode = worldSettings.renderMode;
                solid.lightmapStep = worldSettings.lightmapStep;
                const auto* unchanged = append ? nullptr : &previous->brushes.at(i);
                if (!meshSolid(part.value(),b,solid,{},&names,unchanged)) return invalid(uiText("固体没有闭合。"));
                low = solid.low;
                high = solid.high;
            } else if (!meshBrushPlanes(b,polygons,low,high)) return invalid(uiText("固体没有闭合。"));
            for (int axis=0;axis<3;++axis)
                if (low[axis]<-32768.01 || high[axis]>32768.01)
                    return invalid(uiText("结果超出地图编辑范围。"));
        }
        parts[slice] = part.value();
        return true;
    });
    if (!ready) return ready.error();
    QList<MapDocument> blocks;
    for (auto& part : parts)
        if (part) blocks.append(std::move(*part));
    auto joined = joinMapBrushes(d.document(),std::move(blocks),append,following);
    if (!joined) return joined.error();
    auto next = d.current_;
    next.document = joined.value();
    d.publish(std::move(next),d.nextId_,scaling ? "transform_components" : append ? "paste_selection" : "move_selection");
    if (retain) {
        for (auto& solid : result.brushes) solid.sourceDigest = d.document().sha256();
        *prepared = mixed ? buildWithWorld(d,std::move(result.brushes)) : std::move(result);
    }
    return true;
}

Result<bool> BrushSelection::transform(MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                       QVector3D delta, int h, int v, int quarter,bool lock,BrushScene* prepared,
                                       const QSet<int>& points) {
    if (h < 0 || h > 2 || v < 0 || v > 2 || h == v || quarter < -1 || quarter > 1)
        return invalid(uiText("旋转平面无效。"));
    auto selected = resolve(d, scene, keys);
    if (!selected)
        return selected.error();
    if (!quarter && points.isEmpty() && (keys.size()>=512 || scene.brushes.size()>=32768 ||
                                         (prepared && d.document().entities().size()==1))) {
        auto fast = translateWorld(d,d.document(),&keys,delta,false,lock,&scene,prepared);
        if (!fast || fast.value()) return fast;
    }
    const auto pivot = boundsOf(selected.value()).center();
    const auto rotation = BrushRotation::plane(h, v, quarter * 90);
    const auto& items = selected.value();
    std::array<Replacements,8> changes;
    std::array<QHash<qsizetype,MapDocument>,8> checked;
    const bool reuse = !quarter && items.size()>=512 && !points.isEmpty();
    // Keep the origins and the brush spans in one rewrite and one undo entry.
    auto origins = stagePoints(d,points,delta,{rotation},pivot,changes.front());
    if (!origins) return origins.error();
    // resolve() preserves scene order. Stage the entity brushes first so a
    // validated world block and every origin can be joined in one revision.
    const auto worldId = d.entityIdAt(0);
    auto worldCount = quarter ? 0 : worldPrefix(d,items);
    if (worldCount==items.size() && points.isEmpty()) worldCount = 0;
    auto stage = [&](qsizetype first, qsizetype last) -> Result<bool> {
        auto ready = prepareBrushBatch(last-first,[&](qsizetype begin, qsizetype end, int slice) -> Result<bool> {
            for (auto i = begin; i < end; ++i) {
                auto result = stageTransform(d,*items[first+i],delta,{rotation},pivot,changes[slice],false,lock,lock,
                                             {},reuse ? &checked[slice] : nullptr);
                if (!result) return result.error();
            }
            return true;
        });
        if (!ready) return ready.error();
        for (int i=1; i<changes.size(); ++i) changes.front().insert(std::move(changes[i]));
        return true;
    };
    auto ready = stage(worldCount,items.size());
    if (!ready) return ready.error();
    if (worldCount) {
        BrushKeys world;
        world.reserve(worldCount);
        for (qsizetype i=0; i<worldCount; ++i) world.insert({worldId,items[i]->index});
        auto fast = transformWorld(d,d.document(),&world,delta,false,lock,&scene,prepared,{1,1,1},{},changes.front());
        if (!fast || fast.value()) return fast;
        // Classic or interleaved world fields still use the general writer.
        ready = stage(0,worldCount);
        if (!ready) return ready.error();
    }
    if (reuse) {
        // Point origins and brushes may be interleaved. Account for every
        // replacement when translating old offsets to the published file.
        QHash<qsizetype,MapDocument> relocated;
        relocated.reserve(items.size());
        for (size_t i=1;i<checked.size();++i) checked.front().insert(checked[i]);
        qsizetype shift = 0;
        for (const auto& [span,bytes] : std::as_const(changes.front())) {
            const auto fragment = checked.front().constFind(span.begin);
            if (fragment!=checked.front().cend()) relocated.insert(span.begin+shift,fragment.value());
            shift += bytes.size()-(span.end-span.begin);
        }
        return commitValidated(d,changes.front(),"move_selection",{},0,relocated);
    }
    return commit(d, changes.front(), quarter ? "rotate_selection" : "move_selection");
}
} // namespace gams
