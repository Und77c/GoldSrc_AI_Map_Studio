#include "ui_language.h"
#include "brush_selection.h"
#include "brush_stamp.h"
#include <cmath>

namespace gams {
namespace {
Error invalid(QString message) { return {"brush.selection", std::move(message), "MAP"}; }
Result<QList<const SceneBrush*>> resolve(const MapDraft& d, const BrushScene& scene, const BrushKeys& keys) {
    QList<const SceneBrush*> result;
    for (const auto& b : scene.brushes) {
        if (!keys.contains({b.entity, b.index}))
            continue;
        if (!d.editable(b.entity) || b.sourceDigest != d.document().sha256() || b.index < 0 ||
            b.index >= d.document().entities()[d.rowOfEntity(b.entity)].brushes.size())
            return invalid(uiText("草稿已改变，请重新选择固体。"));
        result.append(&b);
    }
    if (result.isEmpty() || result.size() != keys.size())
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
} // namespace
Result<bool> BrushSelection::commit(MapDraft& d, const Replacements& changes, QString reason,
                                    const QSet<int>& removedOwners, int appendedOwners) {
    if (changes.isEmpty())
        return true;
    auto out = rewriteMapSpans(d.document().originalBytes(), 0, changes);
    if (!out)
        return out.error();
    auto parsed = MapDocument::parse(out.value());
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
    d.publish(std::move(next), nextPair, std::move(reason));
    return true;
}
Result<bool> BrushSelection::erase(MapDraft& d, const BrushScene& scene, const BrushKeys& keys) {
    auto selected = resolve(d, scene, keys);
    if (!selected)
        return selected.error();
    QHash<int, QList<int>> perOwner;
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
        auto raw = d.document().view(span).toByteArray();
        if (!b->group.isNull())
            raw.remove(1, raw.indexOf('\n'));
        if (!group.isNull())
            raw.insert(1, " // GAMS-GROUP " + group.toByteArray(QUuid::WithoutBraces) + "\n");
        changes.insert(span.begin, {span, raw});
    }
    return commit(d, changes, group.isNull() ? "ungroup_brushes" : "group_brushes");
}
Result<bool> BrushSelection::stageTransform(const MapDraft& d, const SceneBrush& brush, QVector3D delta,
                                            const BrushLinearTransform& matrix, QVector3D pivot,
                                            Replacements& changes, bool fitClassic, bool lockMove,
                                            bool lockScale, const QString& texture) {
    auto stamp = BrushStamp::capture(d, brush);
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
        const auto& source = checked.value().doc_.entities().first().brushes.first();
        for (auto it = source.faces.crbegin(); it != source.faces.crend(); ++it)
            bytes.replace(it->texture.begin - source.span.begin, it->texture.end - it->texture.begin,
                          texture.toLatin1());
    }
    const auto span = spanOf(d, brush);
    changes.insert(span.begin, {span, bytes});
    return true;
}
Result<bool> BrushSelection::transformComponents(MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                                 const ComponentTransform& options) {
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
    const auto pivot = options.pivot.value_or(boundsOf(selected.value()).center());
    Replacements changes;
    QHash<int, int> members;
    for (const auto* b : selected.value()) {
        auto result = stageTransform(d, *b, options.offset, linear, pivot, changes, true,options.lockMove,options.lockScale,options.texture);
        if (!result)
            return result.error();
        ++members[b->entity];
    }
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
    return commit(d, changes, "transform_components");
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
Result<bool> BrushSelection::transform(MapDraft& d, const BrushScene& scene, const BrushKeys& keys,
                                       QVector3D delta, int h, int v, int quarter,bool lock) {
    if (h < 0 || h > 2 || v < 0 || v > 2 || h == v || quarter < -1 || quarter > 1)
        return invalid(uiText("旋转平面无效。"));
    auto selected = resolve(d, scene, keys);
    if (!selected)
        return selected.error();
    const auto pivot = boundsOf(selected.value()).center();
    const auto rotation = BrushRotation::plane(h, v, quarter * 90);
    Replacements changes;
    for (auto* b : selected.value()) {
        auto result = stageTransform(d, *b, delta, {rotation}, pivot, changes,false,lock,lock);
        if (!result)
            return result.error();
    }
    return commit(d, changes, quarter ? "rotate_selection" : "move_selection");
}
} // namespace gams
