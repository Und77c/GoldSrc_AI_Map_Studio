#include "assistant_questions.h"
#include "map_overview_p.h"
#include "ui_language.h"
#include "core/map_core/entity_link.h"
#include <QRegularExpression>
#include <algorithm>

namespace gams {
namespace {
using namespace map_analysis;

// A target can also be a teleport destination, path or another non-signal
// reference. Only follow the supported senders. Never traverse a master as
// an activation or infer current on/off state from the number of inputs.
using Topic = TutorialAnswer::Topic;
struct TriggerTrace {
    const MapDraft& draft;
    const Overview& map;
    QHash<int, QList<int>> outgoing;
    QHash<QString, QList<int>> incoming;
    QHash<int, int> masters;
    QSet<int> invalidTime, inspected, inputRows;
    ChainScope* scope{};
    QStringList conditions, details;
    bool missing{}, shared{}, cycle{}, truncated{}, timed{}, invalid{}, interlock{}, gated{}, duplicate{};

    TriggerTrace(const MapDraft& d, const Overview& o);
    void describe(int row);
    QString inputs(int row) const;
    QStringList walk(int start, bool reverse);
};

TriggerTrace::TriggerTrace(const MapDraft& d, const Overview& o) : draft(d), map(o) {
    static const QSet<QString> emitters{
        "func_button", "func_rot_button", "button_target", "trigger_once", "trigger_multiple",
        "trigger_hurt", "trigger_auto", "trigger_relay", "trigger_counter", "multisource",
        "func_door", "func_door_rotating", "func_breakable"
    };
    QHash<int, double> seconds;
    for (int i = 0; i < map.links.size(); ++i) {
        const auto& link = map.links.at(i);
        if (link.master) {
            masters.insert(link.row, i);
            continue;
        }
        const auto& type = map.nodes.at(link.row).type;
        if (type == "multi_manager") {
            if (link.key == "target") continue; // not a timed output in managerOutputs()
            const auto time = triggerAutoDelay(link.rawValue);
            if (!time || link.rawValue.trimmed().isEmpty()) invalidTime.insert(i);
            else seconds.insert(i, *time);
        } else if (!emitters.contains(type)) continue;
        outgoing[link.row] << i;
        if (!link.dynamic()) incoming[link.name] << i;
    }
    for (auto it = outgoing.begin(); it != outgoing.end(); ++it) {
        if (map.nodes.at(it.key()).type != "multi_manager") continue;
        // Equal delays keep their original order. Invalid values sort last.
        std::stable_sort(it.value().begin(), it.value().end(), [&](int a, int b) {
            if (seconds.contains(a) != seconds.contains(b)) return seconds.contains(a);
            return seconds.value(a) < seconds.value(b);
        });
    }
}

QString TriggerTrace::inputs(int row) const {
    const auto& n = map.nodes.at(row);
    if (n.name.isEmpty() || map.owners.value(n.name).size() != 1)
        return uiText("无法按唯一名称核对输入。");
    QSet<int> sources;
    QStringList labels;
    for (int i : incoming.value(n.name)) {
        const auto sender = map.links.at(i).row;
        if (sources.contains(sender) || invalidTime.contains(i)) continue;
        sources.insert(sender);
        if (labels.size() < 4) labels << map.nodes.at(sender).label();
    }
    if (sources.size() > labels.size()) labels << "…";
    return uiText("输入来源 %1").arg(sources.size()) + (labels.isEmpty() ? "" : " · " + labels.join(", "));
}

void TriggerTrace::describe(int row) {
    if (inspected.contains(row)) return;
    inspected.insert(row);
    const auto& n = map.nodes.at(row);
    if (n.ambiguous) {
        duplicate = true;
        details << n.label() + " · " + uiText("关键字段缺失或有重复字段，停止追踪。");
        return;
    }
    if (masters.contains(row)) {
        if (scope) scope->links.insert(masters.value(row));
        gated = true;
        const auto& gate = map.links.at(masters.value(row));
        conditions << map.connection(gate);
        if (!gate.dynamic()) {
            const auto ids = map.owners.value(gate.name);
            missing |= ids.isEmpty();
            shared |= ids.size() > 1;
            if (ids.size() == 1) {
                const auto& owner = map.nodes.at(ids.first());
                if (scope) scope->rows.insert(ids.first());
                if (owner.ambiguous) duplicate = true;
                else if (owner.type == "multisource") {
                    interlock = true;
                    if (!inputRows.contains(ids.first())) {
                        inputRows.insert(ids.first());
                        conditions << owner.label() + " · " + inputs(ids.first());
                    }
                }
            }
        }
    }
    if (n.type == "multisource" && !inputRows.contains(row)) {
        inputRows.insert(row);
        interlock = true;
        conditions << n.label() + " · " + inputs(row);
    }
    if (n.type == "multi_manager") {
        timed = true;
        if (managerOutputs(draft, n.id).size() > maxManagerOutputs)
            details << n.label() + " · " + uiText("输出超过 16 项，仅检查前 16 项。");
    }
    if (n.type != "trigger_auto" && n.type != "trigger_counter" && n.type != "trigger_relay") return;
    QStringList fields;
    QHash<QString, QStringList> values;
    for (const auto& pair : draft.document().entities().at(row).pairs) {
        const auto key = draft.document().view(pair.key);
        if (key == "delay" || key == "count" || key == "triggerstate" || key == "globalstate")
            values[QString::fromLatin1(key)] << draft.display(pair.value);
    }
    static const QStringList keys{"delay", "count", "triggerstate", "globalstate"};
    for (const auto& key : keys) {
        const bool counter = n.type == "trigger_counter" && key == "count";
        if (!values.contains(key) && !counter) continue;
        const auto items = values.value(key);
        if (items.size() > 1) {
            fields << uiText("发现重复字段 %1。").arg(key);
            duplicate = true;
            continue;
        }
        const auto v = items.value(0);
        auto line = key + " = " + (items.isEmpty() ? uiText("草稿未填写") :
                    v.isEmpty() ? uiText("空字符串") : shortName(v));
        if (key == "delay" && !triggerAutoDelay(v)) {
            line += " · " + uiText("延迟无效");
            invalid = true;
        }
        if (counter) {
            const int count = triggerCounterCount(v);
            line += " · " + (count ? uiText("本机预览按 %1 次计数").arg(count) : uiText("计数无效"));
        }
        fields << line;
    }
    if (!fields.isEmpty()) details << n.label() + " · " + fields.join(" · ");
}

QStringList TriggerTrace::walk(int start, bool reverse) {
    QStringList lines;
    QSet<int> path, visited;
    // Only a back edge to the current path closes a cycle. Different timed
    // outputs and converging branches retain their own evidence rows.
    const auto visit = [&](auto&& self, int row, int depth) -> void {
        const auto& node = map.nodes.at(row);
        describe(row);
        if (node.ambiguous || visited.contains(row)) return;
        visited.insert(row);
        path.insert(row);
        const auto edges = reverse ? incoming.value(node.name) : outgoing.value(row);
        for (int i : edges) {
            if (lines.size() >= 12) {
                truncated = true;
                break;
            }
            const auto& link = map.links.at(i);
            const auto labels = map.owners.value(link.name);
            if (scope) scope->links.insert(i);
            auto text = QString::number(depth) + " · " + map.connection(link);
            if (invalidTime.contains(i)) {
                text += " · " + uiText("延迟无效");
                invalid = true;
            }
            if (!link.dynamic()) {
                missing |= labels.isEmpty();
                shared |= labels.size() > 1;
            }
            if (link.dynamic() || labels.size() != 1 || invalidTime.contains(i)) {
                lines << text;
                continue;
            }
            const int next = reverse ? link.row : labels.first();
            if (path.contains(next)) {
                if (scope && scope->loop < 0) scope->loop = i;
                lines << text + " · " + uiText("可能存在回路");
                cycle = true;
            } else {
                lines << text;
                self(self, next, depth + 1);
            }
        }
        path.remove(row);
    };
    visit(visit, start, 1);
    if (lines.isEmpty()) lines << uiText("未找到可追踪的静态信号。");
    return lines;
}
} // namespace

map_analysis::ChainScope map_analysis::chainScope(const MapDraft& draft, const Overview& map, int row) {
    ChainScope scope;
    TriggerTrace trace(draft, map);
    trace.scope = &scope;
    trace.walk(row, true);
    trace.walk(row, false);
    scope.rows.unite(trace.inspected);
    scope.truncated = trace.truncated;
    return scope;
}

TutorialAnswer triggerChain(const QuestionContext& c, TutorialAnswer::Topic topic) {
    TutorialAnswer answer;
    if (!c.draft || c.walking) {
        answer.guidance = c.walking ? uiText("退出漫游后继续跟练。") : uiText("当前没有可检查的草稿。");
        return answer;
    }
    const auto& d = *c.draft;
    const int start = d.rowOfEntity(c.selected);
    if (c.multiple || start < 0) {
        answer.guidance = uiText("请单选一个实体，例如按钮、中继、定时器或门，再分析触发链。");
        return answer;
    }
    answer.source = uiText("当前草稿") + " · r" + QString::number(d.revision());
    Overview map;
    answer.facts = map.read(d);
    if (!answer.facts.isEmpty()) return answer;
    answer.topic = topic;
    const auto& node = map.nodes.at(start);
    TriggerTrace trace(d, map);
    QStringList facts{node.label()};
    if (topic != Topic::Outputs) {
        facts << uiText("上游 · 谁触发它") << trace.walk(start, true);
    }
    if (topic != Topic::Inputs) {
        facts << uiText("下游 · 它触发谁") << trace.walk(start, false);
    }
    if (!trace.conditions.isEmpty()) facts << uiText("解锁条件与联锁输入") << trace.conditions;
    if (!trace.details.isEmpty()) facts << uiText("字段与限制") << trace.details;
    if (trace.truncated) facts << uiText("每个方向最多显示 12 条，已截断。可单选末端实体继续。");
    answer.facts = facts.join('\n');
    QStringList tips;
    if (trace.duplicate) tips << uiText("先核对重复项，确认只保留一个有效值后再检查。");
    if (trace.missing) tips << uiText("核对 target 和 targetname，包括大小写和空格。");
    if (trace.invalid) tips << uiText("检查延迟值，请填写非负秒数。");
    if (trace.shared) tips << uiText("同名可能用于联动。请先确认是否需要同时触发。");
    if (trace.cycle) tips << uiText("回路可能是有意设计。检查延迟和重复触发条件。");
    if (trace.interlock) tips << uiText("逐个核对联锁输入是否都已激活。");
    if (trace.gated) tips << uiText("先核对 master 的解锁条件，再检查开门信号。解锁本身不会让门移动。");
    if (trace.timed) tips << uiText("定时器的秒数从这台定时器启动时算起。");
    tips << uiText("行首数字是与所选实体相隔的连接数。静态引用不能证明游戏中的触发结果。");
    answer.guidance = tips.join('\n');
    return answer;
}

TutorialAnswer::Topic triggerQuestion(const QString& text) {
    static const QRegularExpression chain(
        R"(^(?:请|麻烦)?(?:帮我|给我)?(?:分析|检查|查看|追踪|看看|查查)(?:一下)?(?:当前|选中|所选|这个|这条|它)?(?:实体)?的?(?:触发链|触发关系|触发逻辑|信号链)$)");
    static const QRegularExpression inputs(
        R"(^(?:谁(?:会|能|在)?触发(?:了)?(?:它|这个实体|这个门|这扇门|这个按钮)|(?:查看|检查|追踪)?上游(?:信号|触发链)?|它由谁触发|who triggers (?:it|this))$)");
    static const QRegularExpression outputs(
        R"(^(?:(?:它|这个按钮|这个实体)(?:会|能)?触发(?:了)?(?:谁|什么|哪些实体)|(?:查看|检查|追踪)?下游(?:信号|触发链)?|what does (?:it|this) trigger)$)");
    auto q = text.simplified();
    while (!q.isEmpty() && QStringLiteral("。！!?？").contains(q.back())) q.chop(1);
    if (q == uiText("分析触发链").toLower() || q == "trace trigger chain" || chain.match(q).hasMatch())
        return Topic::Chain;
    if (q == uiText("谁触发了它").toLower() || inputs.match(q).hasMatch()) return Topic::Inputs;
    if (q == uiText("它会触发什么").toLower() || outputs.match(q).hasMatch()) return Topic::Outputs;
    return Topic::None;
}
} // namespace gams
