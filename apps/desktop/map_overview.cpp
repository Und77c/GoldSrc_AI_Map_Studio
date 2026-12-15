#include "assistant_questions.h"
#include "map_overview_p.h"
#include "ui_language.h"
#include "core/map_core/entity_link.h"
#include "services/compiler/player_clearance.h"
#include <QRegularExpression>
#include <utility>

namespace gams {
namespace map_analysis {
QString Overview::read(const MapDraft& d) {
    const auto& map = d.document();
    if (map.region() != MapRegion::Known)
        return uiText("草稿有未解析的内容，无法确认目标唯一。");
    const auto limit = uiText("超出本机检查范围，未得出结论。");
    if (map.entities().size() > 10000 || map.originalBytes().size() > 16 * 1024 * 1024) return limit;
    qsizetype fields = 0;
    for (int row = 0; row < map.entities().size(); ++row) {
        const auto& entity = map.entities().at(row);
        if ((fields += entity.pairs.size()) > 50000) return limit;
        Node n{d.entityIdAt(row)};
        QHash<QString, QString> values;
        QStringList repeats;
        for (const auto& pair : entity.pairs) {
            const auto key = map.view(pair.key);
            if (key != "classname" && key != "targetname" && key != "target" && key != "master" && key != "origin")
                continue;
            const auto k = QString::fromLatin1(key);
            const auto v = d.display(pair.value);
            if (values.contains(k) && !repeats.contains(k)) repeats << k;
            values.insert(k, v);
            // Keep even ambiguous definitions in the index, so a duplicate
            // cannot make a different receiver look unique.
            if (key == "targetname" && !v.trimmed().isEmpty()) {
                auto& ids = owners[v];
                if (ids.isEmpty() || ids.last() != row) ids << row;
            }
        }
        n.type = values.value("classname");
        n.name = values.value("targetname");
        n.ambiguous = !repeats.isEmpty() || n.type.trimmed().isEmpty();
        if (n.ambiguous)
            n.problem = repeats.isEmpty() ? uiText("未填写有效的 %1。").arg("classname")
                                          : uiText("发现重复字段 %1。").arg(repeats.join(", "));
        nodes << n;
        brushes += int(entity.brushes.size());
        for (const auto& brush : entity.brushes) {
            faces += int(brush.faces.size());
            complexBrush |= brush.faces.size() > 24;
        }
        if (n.ambiguous) {
            problems << n.label() + " · " + n.problem;
            continue;
        }
        worlds += n.type == "worldspawn";
        const bool spawn = n.type == "info_player_start" || n.type == "info_player_deathmatch";
        spawns += spawn;
        sites += spawn || n.type == "trigger_teleport" || n.type == "info_teleport_destination";
        lights += n.type == "light" || n.type == "light_spot" || n.type == "light_environment";
        const bool door = n.type == "func_door" || n.type == "func_door_rotating";
        const bool button = n.type == "func_button" || n.type == "func_rot_button";
        doors += door;
        buttons += button;
        if ((button || door) && entity.brushes.isEmpty())
            problems << n.label() + " · " + uiText("这个实体需要固体，但草稿里没有绑定任何固体。");
        auto add = [&](const QString& key, const QString& name, const QString& rawValue, bool master = false) {
            if (name.trimmed().isEmpty()) return;
            links.append(Link{row, key, name, rawValue, master});
            if (!links.last().dynamic()) senders[name].append(int(links.size()) - 1);
        };
        const auto target = values.value("target");
        const auto master = values.value("master");
        add("target", target, target);
        // Manager output keys are target names, including a literal "master".
        if (n.type != "multi_manager") add("master", master, master, true);
        if (n.type == "multi_manager") {
            const auto outputs = managerOutputs(d, n.id);
            if (outputs.size() > maxManagerOutputs)
                problems << n.label() + " · " + uiText("输出超过 16 项，仅检查前 16 项。");
            for (const auto& output : outputs.mid(0, maxManagerOutputs))
                add(output.key, output.target, output.delay);
        }
    }
    return {};
}

QString Overview::connection(const Link& link) const {
    const auto value = link.rawValue.isEmpty() ? uiText("空字符串") : shortName(link.rawValue);
    const auto prefix = nodes.at(link.row).label() + " · " + shortName(link.key) + " = " + value + " → ";
    if (link.dynamic()) return prefix + uiText("动态目标需要在运行时确认。");
    const auto targets = owners.value(link.name);
    if (targets.isEmpty()) return prefix + uiText("未找到对应的 targetname。");
    QStringList labels;
    for (int row : targets.mid(0, 3)) {
        const auto& n = nodes.at(row);
        labels << n.label() + (n.ambiguous ? " (?)" : "");
    }
    if (targets.size() > 3) labels << "…";
    return prefix + (targets.size() > 1 ? uiText("同名 %1 项").arg(targets.size()) + " · " : QString()) +
           labels.join(", ");
}

// Follow a bounded set of literal references. A master is a condition,
// never an inferred activation. Stop at shared names and visited nodes.
QString Overview::trace(int row, bool upstream) const {
    QList<int> pending{row};
    QSet<int> seen{row};
    QSet<int> printed;
    QStringList lines;
    for (int i = 0; i < pending.size(); ++i) {
        const int current = pending.at(i);
        const auto& node = nodes.at(current);
        if (node.ambiguous) continue;
        auto visit = [&](int index, int next) {
            if (printed.contains(index)) return;
            printed.insert(index);
            const auto& link = links.at(index);
            lines << connection(link);
            if (next >= 0 && !seen.contains(next)) {
                seen.insert(next);
                pending << next;
            }
        };
        if (upstream && !node.name.isEmpty()) {
            for (int index : senders.value(node.name)) {
                if (lines.size() > 8) break;
                const auto& link = links.at(index);
                visit(index, owners.value(node.name).size() == 1 ? link.row : -1);
            }
        }
        for (int index = 0; index < links.size() && lines.size() <= 8; ++index) {
            const auto& link = links.at(index);
            if (link.row != current || (upstream && !link.master)) continue;
            const auto ids = owners.value(link.name);
            visit(index, !link.dynamic() && ids.size() == 1 ? ids.first() : -1);
        }
        if (lines.size() > 8) {
            lines.last() = uiText("仅显示前 8 条关联。");
            break;
        }
    }
    return lines.join('\n');
}

void Overview::checkSites(const MapDraft& d) {
    if (!sites) return;
    // Keep synchronous geometry work small on the UI thread.
    if (geometryTooLarge()) {
        problems.prepend(uiText("几何检查超出范围，未核对站立空间。"));
        return;
    }
    const auto report = checkPlayerClearance(d.document());
    for (const auto& site : report.sites) {
        const auto& node = nodes.at(site.entity);
        if (node.ambiguous) continue;
        if (site.state == ClearanceState::Blocked)
            problems << node.label() + " · " + uiText("站立空间受阻，估算阻挡物为 %1，固体 %2。")
                .arg(nodes.at(site.blocker).label(), QString::number(site.brush));
        else if (site.state == ClearanceState::InvalidOrigin)
            problems << node.label() + " · " + uiText("未填写有效的 %1。").arg("origin");
        else if (site.state == ClearanceState::RelativeTarget)
            problems << node.label() + " · " + uiText("动态目标需要在运行时确认。");
    }
    if (report.skippedBrushes) problems.prepend(uiText("站立空间检查跳过了 %1 个固体。").arg(report.skippedBrushes));
}
} // namespace map_analysis

bool isMapOverviewQuestion(const QString& text) {
    static const QRegularExpression request(
        R"(^(?:(?:请|麻烦)?(?:帮我|给我)?(?:检查|复查|分析|看看|诊断)(?:一下)?(?:整张地图|整张图|这张地图|这张图|当前地图|全图|地图)|(?:这张图|这张地图|当前地图|整张地图)(?:有(?:什么|哪些|啥)问题|有没有问题)|全图检查|地图概况|地图体检|check (?:the )?(?:whole )?map)[。！!?？]*$)");
    return text == uiText("检查整张地图").toLower() || request.match(text).hasMatch();
}

QString doorConnections(const MapDraft& d, int id, bool upstream) {
    map_analysis::Overview overview;
    const int row = d.rowOfEntity(id);
    if (row < 0 || !overview.read(d).isEmpty()) return {};
    return overview.trace(row, upstream);
}

TutorialAnswer mapOverview(const QuestionContext& c) {
    TutorialAnswer a;
    if (!c.draft || c.walking) {
        a.guidance = c.walking ? uiText("退出漫游后继续跟练。") : uiText("当前没有可检查的草稿。");
        return a;
    }
    const auto& d = *c.draft;
    a.topic = TutorialAnswer::Topic::Map;
    a.source = uiText("当前草稿") + " · r" + QString::number(d.revision());
    map_analysis::Overview o;
    a.facts = o.read(d);
    if (!a.facts.isEmpty()) return a;
    if (o.worlds != 1) o.problems.prepend(uiText("请核对 worldspawn 数量。"));
    o.checkSites(d);
    int missing = 0, shared = 0, dynamic = 0;
    QStringList unresolved, groups;
    for (const auto& link : std::as_const(o.links)) {
        if (link.dynamic()) {
            ++dynamic;
            continue;
        }
        const auto matches = o.owners.value(link.name).size();
        if (!matches) {
            ++missing;
            if (unresolved.size() < 3) unresolved << o.connection(link);
        } else if (matches > 1) {
            ++shared;
            if (groups.size() < 2) groups << o.connection(link);
        }
    }
    QStringList lines{
        uiText("实体 %1 · 固体 %2 · 面 %3").arg(o.nodes.size()).arg(o.brushes).arg(o.faces),
        uiText("出生点 %1 · 灯光 %2 · 门 %3 · 按钮 %4").arg(o.spawns).arg(o.lights).arg(o.doors).arg(o.buttons),
        uiText("引用 %1 · 无匹配 %2 · 同名 %3 · 动态目标 %4").arg(o.links.size()).arg(missing).arg(shared).arg(dynamic)
    };
    if (!o.spawns) {
        lines << uiText("未发现 info_player_start 或 info_player_deathmatch。");
        a.fixes.append({1, -1, FixHint::Spawn, lines.last(), uiText("在房间内放置出生点。")});
    }
    lines << o.problems.mid(0, 4) << unresolved << groups;
    const auto omitted = o.problems.size() + missing + shared - qMin(qsizetype(4), o.problems.size()) -
                         unresolved.size() - groups.size();
    if (omitted) lines << uiText("另有 %1 条未展开。").arg(omitted);
    a.facts = lines.join('\n');
    QStringList tips;
    if (missing) tips << uiText("核对 target 和 targetname，包括大小写和空格。");
    if (shared) tips << uiText("同名可能用于联动。请先确认是否需要同时触发。");
    if (dynamic) tips << uiText("动态目标需要在运行时确认。");
    tips << uiText("只核对草稿字段和有限的站立空间。选中门或按钮后可点「排查故障」。");
    a.guidance = tips.join('\n');
    return a;
}
} // namespace gams
