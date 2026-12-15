#include "assistant_questions.h"
#include "build_evidence.h"
#include "map_overview_p.h"
#include "ui_language.h"
#include "core/map_core/entity_link.h"
#include "services/compiler/player_clearance.h"
#include <QRegularExpression>
#include <algorithm>
#include <utility>

namespace gams {
namespace {
using namespace map_analysis;

// Report independent observations in a stable order, never a probability or
// a claim that one observation caused another. Keep only the top three.
enum class Priority { Build, Structure, Value, Master, Target, Clearance, Warning, Review };
struct Check {
    Priority priority;
    QString evidence, action;
    int entityId;
    FixHint::Kind kind;
    QString key;
};
struct Diagnosis {
    const MapDraft& draft;
    const Overview& map;
    int selected;
    QList<Check> top;
    QStringList limits;
    int count{};

    void add(Priority priority, const QString& evidence, const QString& action, int entityId = -1,
             FixHint::Kind kind = FixHint::Review, const QString& key = {}) {
        ++count;
        auto it = std::find_if(top.begin(), top.end(), [priority](const Check& c) { return c.priority > priority; });
        if (top.size() == 3 && it == top.end()) return;
        top.insert(it, Check{priority, evidence, action, entityId, kind, key});
        if (top.size() > 3) top.removeLast();
    }
    void entity(int row);
    void links(const ChainScope& scope);
    void sites();
    void build(const BuildEvidence& record);
    void render(TutorialAnswer& answer, int itemNumber) const;
};

void Diagnosis::entity(int row) {
    const auto& n = map.nodes.at(row);
    const auto prefix = n.label() + " · ";
    if (n.ambiguous) {
        add(Priority::Structure, prefix + n.problem, uiText("核对实体属性中的缺失或重复字段，再检查连接。"), n.id);
        return;
    }
    const auto& entity = draft.document().entities().at(row);
    const bool button = n.type == "func_button" || n.type == "func_rot_button";
    const bool door = n.type == "func_door" || n.type == "func_door_rotating";
    if ((button || door) && entity.brushes.isEmpty())
        add(Priority::Structure, prefix + uiText("这个实体需要固体，但草稿里没有绑定任何固体。"),
            uiText("选中固体，选择固体实体类，按 Ctrl+T 绑定。"), n.id, FixHint::Bind);
    if (n.type == "multi_manager" && managerOutputs(draft, n.id).size() > maxManagerOutputs)
        add(Priority::Structure, prefix + uiText("输出超过 16 项，仅检查前 16 项。"),
            uiText("检查定时器输出顺序，确认需要的目标在前 16 项中。"), n.id);
    const bool counter = n.type == "trigger_counter";
    if (counter || n.type == "trigger_auto" || n.type == "trigger_relay") {
        QSet<QString> seen;
        for (const auto& pair : entity.pairs) {
            const auto key = draft.document().view(pair.key);
            if (key != "delay" && !(counter && key == "count")) continue;
            const auto field = QString::fromLatin1(key);
            if (seen.contains(field)) {
                add(Priority::Structure, prefix + uiText("发现重复字段 %1。").arg(field),
                    uiText("先核对重复项，确认只保留一个有效值后再检查。"), n.id);
                continue;
            }
            seen.insert(field);
            const auto value = draft.display(pair.value);
            const auto evidence = prefix + field + " = " + shortName(value);
            if (key == "delay" && !triggerAutoDelay(value))
                add(Priority::Value, evidence + " · " + uiText("延迟无效"), uiText("检查延迟值，请填写非负秒数。"), n.id, FixHint::Delay);
            if (key == "count" && triggerCounterCount(value) <= 0)
                add(Priority::Value, evidence + " · " + uiText("计数无效"), uiText("核对 count。请使用正整数，0 在本机预览中按默认值处理。"), n.id, FixHint::Count);
        }
    }
    if (button && draft.firstValue(n.id, "target").trimmed().isEmpty())
        add(Priority::Review, prefix + uiText("未填写有效的 %1。").arg("target"),
            uiText("若按钮需要发出信号，请核对接收对象的 targetname。"), n.id, FixHint::Target);
}

void Diagnosis::links(const ChainScope& scope) {
    // A case/space-insensitive match is a spelling hint only. Never traverse it.
    QHash<QString, int> spellings;
    for (auto it = map.owners.cbegin(); it != map.owners.cend(); ++it) {
        const auto key = it.key().trimmed().toCaseFolded();
        const int row = it.value().first();
        const bool unique = it.value().size() == 1 && !map.nodes.at(row).ambiguous && !spellings.contains(key);
        spellings.insert(key, unique ? row : -1);
    }
    for (int i = 0; i < map.links.size(); ++i) {
        const auto& link = map.links.at(i);
        if (selected >= 0 && !scope.links.contains(i) &&
            !(link.row == selected && map.nodes.at(selected).type == "trigger_teleport")) continue;
        const auto& n = map.nodes.at(link.row);
        if (n.type == "multi_manager" && link.key != "target" &&
            (link.rawValue.trimmed().isEmpty() || !triggerAutoDelay(link.rawValue))) {
            add(Priority::Value, n.label() + " · " + shortName(link.key) + " = " +
                (link.rawValue.isEmpty() ? uiText("空字符串") : shortName(link.rawValue)) + " · " + uiText("延迟无效"),
                uiText("检查延迟值，请填写非负秒数。"), n.id, FixHint::Timer, link.key);
        }
        if (link.dynamic()) {
            add(Priority::Review, map.connection(link), uiText("动态目标需要在运行时确认。"), n.id);
            continue;
        }
        const auto ids = map.owners.value(link.name);
        if (ids.isEmpty()) {
            auto evidence = map.connection(link);
            const int candidate = spellings.value(link.name.trimmed().toCaseFolded(), -1);
            if (candidate >= 0) {
                const auto& match = map.nodes.at(candidate);
                evidence += "\n" + uiText("拼写候选，尚未连接") + " · " + match.label() + " · targetname = " + shortName(match.name);
            }
            add(link.master ? Priority::Master : Priority::Target, evidence,
                link.master ? uiText("先核对 master 的解锁条件，再检查开门信号。解锁本身不会让门移动。")
                            : uiText("核对 target 和 targetname，包括大小写和空格。"), n.id,
                link.master ? FixHint::Master : link.key == "target" ? FixHint::Target : FixHint::TimerTarget);
        } else if (ids.size() > 1) {
            add(Priority::Review, map.connection(link), uiText("同名可能用于联动。请先确认是否需要同时触发。"), n.id);
        } else if (link.master && map.nodes.at(ids.first()).type == "multisource") {
            add(Priority::Review, map.connection(link), uiText("逐个核对联锁输入是否都已激活。"), n.id);
        }
    }
    if (scope.loop >= 0)
        add(Priority::Review, map.connection(map.links.at(scope.loop)) + " · " + uiText("可能存在回路"),
            uiText("回路可能是有意设计。检查延迟和重复触发条件。"), map.nodes.at(map.links.at(scope.loop).row).id);
    if (scope.truncated) limits << uiText("每个方向最多显示 12 条，已截断。可单选末端实体继续。");
}

void Diagnosis::sites() {
    if (!map.sites) return;
    if (selected >= 0) {
        const auto& type = map.nodes.at(selected).type;
        if (type != "info_player_start" && type != "info_player_deathmatch" &&
            type != "info_teleport_destination" && type != "trigger_teleport") return;
    }
    if (map.geometryTooLarge()) {
        limits << uiText("几何检查超出范围，未核对站立空间。");
        return;
    }
    int landing = selected;
    if (selected >= 0 && map.nodes.at(selected).type == "trigger_teleport") {
        const auto ids = map.owners.value(draft.firstValue(map.nodes.at(selected).id, "target"));
        if (ids.size() == 1) landing = ids.first();
    }
    const auto report = checkPlayerClearance(draft.document());
    for (const auto& site : report.sites) {
        if (selected >= 0 && site.entity != selected && site.entity != landing) continue;
        const auto& node = map.nodes.at(site.entity);
        if (node.ambiguous) continue;
        if (site.state == ClearanceState::Blocked)
            add(Priority::Clearance, node.label() + " · " + uiText("站立空间受阻，估算阻挡物为 %1，固体 %2。")
                .arg(map.nodes.at(site.blocker).label(), QString::number(site.brush)),
                uiText("按报告中的实体和笔刷编号检查阻挡物。为站立玩家留出 32 × 32 × 72 单位的空间，再复查落点。"), node.id, FixHint::Clearance);
        if (site.state == ClearanceState::InvalidOrigin)
            add(Priority::Value, node.label() + " · " + uiText("未填写有效的 %1。").arg("origin"),
                uiText("选中点实体后按 Alt+Enter，修改 origin 坐标。"), node.id, FixHint::Origin);
        if (site.state == ClearanceState::RelativeTarget)
            add(Priority::Review, node.label() + " · " + uiText("动态目标需要在运行时确认。"),
                uiText("动态目标需要在运行时确认。"), node.id);
    }
    if (report.skippedBrushes) limits << uiText("站立空间检查跳过了 %1 个固体。").arg(report.skippedBrushes);
}

void Diagnosis::build(const BuildEvidence& record) {
    using State = BuildEvidence::State;
    const auto state = record.state(draft);
    if (state == State::Stale) {
        limits << uiText("旧编译记录，当前草稿已改变。");
        return;
    }
    if (state == State::Derived) {
        limits << uiText("编译使用了派生输入，不能代表完整草稿。");
        return;
    }
    const bool failed = state == State::Leak || state == State::Failed;
    const auto problems = record.problems(draft);
    if (!failed && problems.isEmpty()) return;
    auto evidence = record.summary(&draft).value(0);
    if (const auto first = record.firstDiagnostic(draft); !first.isEmpty()) evidence += "\n" + first;
    const auto action = firstBuildAdvice(problems);
    add(failed ? Priority::Build : Priority::Warning, evidence,
        action.isEmpty() ? uiText("按 Alt+F3 查看本次编译日志。") : action, -1, FixHint::Build);
}

void Diagnosis::render(TutorialAnswer& answer, int itemNumber) const {
    if (itemNumber < 0 || itemNumber > top.size()) {
        answer.guidance = uiText("当前列表里没有这一项，请按显示的编号提问。");
        return;
    }
    QStringList facts, steps;
    if (top.isEmpty()) {
        facts << uiText("本次检查范围内未发现明确故障。");
        steps << uiText("仍需在运行时确认触发方式、初始状态和运动空间。");
    }
    for (int i = 0; i < top.size(); ++i) {
        if (itemNumber && itemNumber != i + 1) continue;
        const auto& item = top.at(i);
        const auto number = "[" + QString::number(i + 1) + "] ";
        auto title = i == 0 ? uiText("优先检查") : uiText("随后检查");
        if (item.priority == Priority::Review) title = uiText("待验证");
        facts << number + title + " · " + item.evidence;
        steps << number + item.action;
        answer.fixes.append({i + 1, item.entityId, item.kind, item.evidence, item.action, item.key});
        if (item.entityId >= 0 && draft.firstValue(item.entityId, "classname") != "worldspawn")
            answer.issueEntities.append({i + 1, item.entityId});
    }
    if (!itemNumber && count > top.size()) facts << uiText("另有 %1 条未展开。").arg(count - top.size());
    facts << limits;
    if (!top.isEmpty()) steps << uiText("每次只改一项，再点「复查刚才的问题」。");
    answer.facts = facts.join('\n');
    answer.guidance = steps.join('\n');
}
} // namespace

bool isDiagnosisQuestion(const QString& q) {
    static const QRegularExpression pattern(
        R"(^(?:请|麻烦)?(?:帮我|给我)?(?:(?:排查|诊断|检查)(?:一下)?(?:整图|全图|这个实体|当前实体|所选)?故障|(?:我)?(?:应该|该)?(?:优先|先)(?:检查|查|排查)(?:什么|哪里|哪儿|哪一项)|故障诊断|troubleshoot|diagnose faults)[。！!?？]*$)");
    return q == uiText("排查故障").toLower() || q == uiText("排查整图故障").toLower() || pattern.match(q).hasMatch();
}

TutorialAnswer diagnoseFaults(const QuestionContext& c, bool wholeMap, int itemNumber) {
    TutorialAnswer a;
    if (!c.draft || c.walking) {
        a.guidance = c.walking ? uiText("退出漫游后继续跟练。") : uiText("当前没有可检查的草稿。");
        return a;
    }
    const auto& d = *c.draft;
    const int row = wholeMap ? -1 : d.rowOfEntity(c.selected);
    if (!wholeMap && (c.multiple || row < 0)) {
        a.guidance = uiText("请单选一个实体，或输入「排查整图故障」。");
        return a;
    }
    a.topic = wholeMap ? TutorialAnswer::Topic::MapFaults : TutorialAnswer::Topic::Faults;
    a.source = uiText("当前草稿") + " · r" + QString::number(d.revision());
    Overview map;
    a.facts = map.read(d);
    if (!a.facts.isEmpty()) return a;
    Diagnosis diagnosis{d, map, row};
    ChainScope scope;
    if (wholeMap) {
        a.source += " · " + uiText("排查整图故障");
        if (c.buildEvidence) {
            a.buildAnswer = true;
            diagnosis.build(*c.buildEvidence);
        }
        if (map.worlds != 1)
            diagnosis.add(Priority::Structure, uiText("请核对 worldspawn 数量。"),
                          uiText("核对实体属性中的缺失或重复字段，再检查连接。"), -1, FixHint::World);
        for (int r = 0; r < map.nodes.size(); ++r) diagnosis.entity(r);
    } else {
        a.source += " · " + map.nodes.at(row).label();
        scope = chainScope(d, map, row);
        diagnosis.entity(row);
        for (int r = 0; r < map.nodes.size(); ++r)
            if (r != row && scope.rows.contains(r)) diagnosis.entity(r);
    }
    diagnosis.links(scope);
    diagnosis.sites();
    diagnosis.render(a, itemNumber);
    for (const auto& item : std::as_const(diagnosis.top))
        if (item.priority == Priority::Build || item.priority == Priority::Warning) a.source += " · F9";
    return a;
}
} // namespace gams
