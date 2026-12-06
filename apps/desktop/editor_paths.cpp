#include "editor_paths.h"
#include "brush_selection.h"
#include "ui_language.h"
#include "core/map_core/source.h"
#include <cmath>

namespace gams {
namespace {
Error invalid(const char* message) { return {"editor.path", uiText(message), "path_corner"}; }
}
EditorPaths::EditorPaths(MapDraft& d) : draft(d), revision(d.revision()) {
    for (int row = 0; row < d.document().entities().size(); ++row) {
        const auto id = d.entityIdAt(row);
        const auto& ent = d.document().entities()[row];
        Node n;
        int names = 0, targets = 0, classes = 0;
        bool corner = false;
        for (int i = 0; i < ent.pairs.size(); ++i) {
            const auto& pair = ent.pairs[i];
            auto key = d.display(pair.key), value = d.display(pair.value);
            reserved.insert(value.toCaseFolded());
            if (key == "classname") {
                ++classes;
                corner |= value == "path_corner";
            } else if (key == "targetname") {
                n.name = value;
                definitions[value.toCaseFolded()].append(id);
                ++names;
            } else if (key == "target") {
                n.target = value;
                n.targetField = d.pairId(id, i);
                ++targets;
            }
        }
        if (!corner) continue;
        n.valid = d.editable(id) && ent.brushes.isEmpty() && names == 1 && !n.name.isEmpty() &&
                  targets <= 1 && classes == 1;
        nodes.insert(id, n);
        // Include malformed nodes as predecessors so a branch cannot be edited partially.
        for (const auto& pair : ent.pairs)
            if (d.document().view(pair.key) == "target" && pair.value.end > pair.value.begin)
                incoming[d.display(pair.value).toCaseFolded()].append(id);
    }
}
Result<CornerPath> EditorPaths::chain(int selected) const {
    if (draft.revision() != revision) return invalid("草稿已变化，请重新选择路径点。");
    if (!nodes.contains(selected)) return invalid("请先选择一个 path_corner 路径点。");
    auto check = [&](int id) {
        const auto n = nodes.constFind(id);
        return n != nodes.cend() && n->valid && definitions.value(n->name.toCaseFolded()).size() == 1 &&
               incoming.value(n->name.toCaseFolded()).size() <= 1;
    };
    const auto ambiguous = invalid("路径有重名、分支或无法识别的连接，请先检查路径点的 target 和 targetname。");
    int first = selected;
    QSet<int> seen;
    while (!seen.contains(first)) {
        if (!check(first)) return ambiguous;
        seen.insert(first);
        const auto prev = incoming.value(nodes.value(first).name.toCaseFolded());
        if (prev.isEmpty()) break;
        first = prev.first();
    }
    CornerPath path;
    seen.clear();
    int current = first;
    while (!seen.contains(current)) {
        if (!check(current)) return ambiguous;
        path.nodes.append(current);
        seen.insert(current);
        const auto target = nodes.value(current).target;
        if (target.isEmpty()) return path;
        const auto next = definitions.value(target.toCaseFolded());
        if (next.size() != 1 || !nodes.contains(next.first())) return ambiguous;
        current = next.first();
    }
    if (current != first) return ambiguous;
    path.loop = true;
    return path;
}
QStringList EditorPaths::mergeHeads(int selected) const {
    QStringList result;
    const auto source = chain(selected);
    if (!source || source.value().loop) return result;
    for (auto i = nodes.begin(); i != nodes.end(); ++i) {
        if (i.key() == source.value().nodes.first() || incoming.contains(i->name.toCaseFolded())) continue;
        if (chain(i.key())) result << i->name;
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}
Result<int> EditorPaths::edit(PathCommand command, int selected, QString secondHead, std::array<double,3> offset) {
    const auto found = chain(selected);
    if (!found) return found.error();
    const auto& path = found.value();
    const auto& ids = path.nodes;
    if (command == PathCommand::Duplicate) {
        // Copy raw entity blocks so comments, unknown fields and group memberships survive.
        QHash<QString,QByteArray> replacements;
        int suffix = 1;
        for (int id : ids) {
            QString name;
            do { name = QString("path_%1").arg(suffix++); } while (reserved.contains(name));
            replacements.insert(nodes.value(id).name.toCaseFolded(), name.toLatin1());
        }
        QByteArray appended;
        for (int id : ids) {
            const auto& ent = draft.document().entities()[draft.rowOfEntity(id)];
            const auto raw = draft.document().view(ent.span);
            const auto stamp = PointStamp::read(raw.toByteArray());
            if (!stamp) return stamp.error();
            MapReplacements changes;
            for (const auto& p : ent.pairs) {
                const auto key = draft.document().view(p.key);
                QByteArray value;
                if (key == "origin") {
                    QList<QByteArray> xyz;
                    for (int axis = 0; axis < 3; ++axis) {
                        const auto coord = stamp.value().origin()[axis] + offset[axis];
                        if (!std::isfinite(coord) || std::abs(coord) > 65535) return invalid("复制后路径点坐标超限。");
                        xyz.append(QByteArray::number(coord, 'g', 15));
                    }
                    value = xyz.join(' ');
                } else if (key == "targetname" || key == "target") {
                    value = replacements.value(draft.display(p.value).toCaseFolded());
                } else continue;
                changes.insert(p.value.begin, {p.value, value});
            }
            auto copy = rewriteMapSpans(raw, ent.span.begin, changes);
            if (!copy) return copy.error();
            appended += '\n' + copy.value() + '\n';
            if (appended.size() + draft.document().originalBytes().size() > maxMapBytes) return invalid("复制后超过 MAP 大小限制。");
        }
        const auto end = draft.document().originalBytes().size();
        const auto firstRow = draft.document().entities().size();
        auto result = BrushSelection::commit(draft, {{end, {{end,end}, appended}}}, "duplicate_path", {}, int(ids.size()));
        if (!result) return result.error();
        return draft.entityIdAt(int(firstRow));
    }

    QList<PairEdit> edits;
    auto target = [&](int id, const QString& name) {
        const auto& n = nodes[id];
        if (n.target == name) return;
        const auto action = name.isEmpty() ? PairAction::Remove : n.targetField ? PairAction::Set : PairAction::Append;
        edits.append({action, id, n.targetField, "target", name});
    };
    switch (command) {
    case PathCommand::Reverse:
        for (int i = 0; i < ids.size(); ++i) {
            const auto previous = i > 0 ? ids[i-1] : path.loop ? ids.last() : -1;
            target(ids[i], previous < 0 ? QString{} : nodes.value(previous).name);
        }
        break;
    case PathCommand::Split:
        if (nodes.value(selected).target.isEmpty()) return invalid("所选路径点已经是终点。");
        target(selected, {});
        break;
    case PathCommand::Merge: {
        const auto candidates = definitions.value(secondHead.toCaseFolded());
        if (candidates.size() != 1 || path.loop) return invalid("请选择另一条开放路径的起点。");
        const auto other = chain(candidates.first());
        if (!other || other.value().loop || other.value().nodes.first() != candidates.first() || ids.contains(candidates.first()))
            return invalid("请选择另一条开放路径的起点。");
        target(ids.last(), nodes.value(candidates.first()).name);
        break;
    }
    case PathCommand::Duplicate: Q_UNREACHABLE();
    }
    auto result = draft.apply(revision, edits);
    if (!result) return result.error();
    return command == PathCommand::Reverse ? ids.last() : selected;
}
} // namespace gams
