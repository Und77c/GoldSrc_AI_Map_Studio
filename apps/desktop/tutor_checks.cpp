#include "tutor_panel.h"
#include "door_lesson.h"
#include "services/compiler/player_clearance.h"
#include "ui_language.h"
#include <algorithm>

namespace gams {
namespace {
struct Endpoint {
    int id;
    bool button, brushes;
    int classCount;
    QStringList names;
};
struct Matches {
    int count{};
    QList<int> ids;
    void add(int id) {
        ++count;
        if (ids.size() < 17 && ids.value(ids.size() - 1, -1) != id) ids << id;
    }
};
QString fieldText(const QString& key, const QStringList& values) {
    if (values.isEmpty()) return key + " · " + uiText("草稿未填写");
    QStringList lines;
    for (const auto& item : values.mid(0, 4))
        lines << key + " = " + (item.isEmpty() ? uiText("空字符串") : "「" + item.left(128) + "」");
    return lines.join('\n');
}
QString limitMessage() {
    return uiText("超出本机检查范围，未得出结论。");
}
QString assetStatus(const QString& state) {
    if (state == "Unavailable") return uiText("当前地图没有可用的资源索引。");
    if (state == "Unindexed") return uiText("索引尚未检查此资源。");
    if (state == "Missing") return uiText("本次资源索引没有找到该文件。");
    if (state == "Invalid") return uiText("请核对资源相对路径和索引记录。");
    if (state == "Stale" || state == "Historical") return uiText("资源索引属于旧草稿或历史编译。");
    if (state == "Conflict" || state == "Ambiguous") return uiText("存在多个资源候选，请核对搜索顺序。");
    if (state == "Resolved") return uiText("已在对应的资源索引中找到。");
    if (state == "Internal") return uiText("内部模型编号，无需查找外部文件。");
    return uiText("没有可用的资源记录，无法确认文件是否缺失。");
}
} // namespace

// One pass to index the exact, case-sensitive names, then one result per endpoint.
// A shared target or a relay may be deliberate, so these rows are not errors.
TutorReport checkDoorLinks(const MapDraft& draft) {
    const auto& doc = draft.document();
    if (doc.region() != MapRegion::Known)
        return {{}, uiText("草稿有未解析的内容，无法确认目标唯一。")};
    if (doc.entities().size() > 10000 || doc.originalBytes().size() > 16 * 1024 * 1024)
        return {{}, limitMessage()};
    QHash<QString, Matches> definitions, buttons, similarDoors;
    QSet<int> validDoors;
    QList<Endpoint> endpoints;
    qsizetype pairs = 0;
    for (int row = 0; row < doc.entities().size(); ++row) {
        const auto& e = doc.entities().at(row);
        if ((pairs += e.pairs.size()) > 50000) return {{}, limitMessage()};
        const int id = draft.entityIdAt(row);
        QStringList types, names, outputs;
        for (const auto& p : e.pairs) {
            const auto key = doc.view(p.key);
            if (key == "classname") types << draft.display(p.value);
            else if (key == "target") outputs << draft.display(p.value);
            else if (key == "targetname") {
                names << draft.display(p.value);
                definitions[names.last()].add(id);
            }
        }
        const bool button = types.contains("func_button");
        if (!button && !types.contains("func_door")) continue;
        const auto& fields = button ? outputs : names;
        endpoints.append({id, button, !e.brushes.isEmpty(), int(types.size()), fields});
        if (types.size() != 1 || fields.size() != 1 || e.brushes.isEmpty() ||
            fields.first().trimmed().isEmpty() || e.region != MapRegion::Known) continue;
        if (button) buttons[fields.first()].add(id);
        else {
            validDoors.insert(id);
            similarDoors[fields.first().trimmed().toCaseFolded()].add(id);
        }
    }
    TutorReport report;
    for (const auto& e : endpoints) {
        const QString key = e.button ? "target" : "targetname";
        const auto name = e.names.value(0);
        TutorFinding f{e.id, CheckLevel::Review, key, {}, fieldText(key, e.names),
                       uiText("在实体属性中核对字段。本课只检查一个按钮直接控制一扇滑动门。"), {}};
        const auto receivers = definitions.value(name);
        const auto sources = buttons.value(name);
        if (e.classCount != 1) {
            f.key = "classname";
            f.title = uiText("发现重复字段 %1。").arg(f.key);
        } else if (!e.brushes) {
            f.title = uiText("这个实体需要固体，但草稿里没有绑定任何固体。");
            f.next = uiText("选中固体，选择固体实体类，按 Ctrl+T 绑定。");
        } else if (e.names.size() > 1) {
            f.title = uiText("发现重复字段 %1。").arg(key);
            f.next = uiText("先核对重复项，确认只保留一个有效值后再检查。");
        } else if (name.trimmed().isEmpty()) {
            f.title = uiText("未填写有效的 %1。").arg(key);
            f.next = uiText("先选按钮，按住 Ctrl 加选门，再按 Ctrl+K 连接。");
        } else if (name.startsWith('!')) {
            f.level = CheckLevel::Unknown;
            f.title = uiText("动态目标需要在运行时确认。");
        } else if (receivers.count > 1) {
            f.title = uiText("同名 targetname 有 %1 项，无法确认唯一的门。").arg(receivers.count);
            f.related = receivers.ids;
            f.next = uiText("逐个定位同名对象。若只想开一扇门，请给它单独的名字。");
        } else if (receivers.count == 1 && validDoors.contains(receivers.ids.first()) && sources.count > 0) {
            f.level = CheckLevel::Matched;
            f.title = uiText("按钮与门的名字匹配。按 F5 试门，确认门板有空间移动。");
            f.related = e.button ? receivers.ids : sources.ids;
            f.next = uiText("若门不动，检查移动方向、开启空间和使用标志。");
        } else {
            f.related = e.button ? receivers.ids : sources.ids;
            f.level = e.button && !receivers.count ? CheckLevel::Review : CheckLevel::Unknown;
            f.title = uiText("未找到完整的按钮直连滑动门。请核对两个名字和绑定的固体。");
            f.next = e.button && !receivers.count ? uiText("核对 target 和 targetname，包括大小写和空格。")
                                                 : uiText("中继、触碰开门或其他触发方式需要单独核对。");
            // A spelling hint is never proof of a connection.
            if (e.button && !receivers.count) {
                const auto nearby = similarDoors.value(name.trimmed().toCaseFolded());
                if (nearby.count == 1) {
                    f.related = nearby.ids;
                    const int candidate = f.related.first();
                    f.evidence += "\n" + uiText("可能是这扇门，请确认。") + "  #" + QString::number(candidate) +
                                  "\n" + fieldText("targetname", {draft.firstValue(candidate, "targetname")});
                }
            }
        }
        f.related.removeAll(e.id);
        if (f.related.size() > 16) f.related.resize(16);
        report.rows.append(std::move(f));
    }
    if (report.rows.isEmpty()) report.notice = uiText("草稿中没有 func_button 或 func_door。");
    return report;
}

void TutorReport::sortByLevel() {
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return a.level < b.level;
    });
}

TutorReport checkTutorSelection(const MapDraft& draft, const QList<int>& ids, const inspector::Inputs& inputs,
                                const FirstMapProgress* room) {
    if (ids.isEmpty() || ids.size() > 16) return {{}, uiText("请选择 1 至 16 个实体。")};
    if (draft.document().region() != MapRegion::Known)
        return {{}, uiText("草稿有未解析的内容，无法确认目标唯一。")};
    const auto result = inspector::inspect(draft, ids, inputs);
    if (!result) return {{}, limitMessage()};
    const auto& evidence = result.value();
    TutorReport report;
    report.inspected = true;
    using Placement = FirstMapProgress::Placement;
    auto appendIssue = [&](const Placement& item) {
        const bool brightness = item.step == FirstMapProgress::Brightness;
        report.rows.append({item.id, CheckLevel::Review, brightness ? "_light" : "origin",
            brightness ? uiText("按 Alt+Enter 查看点光源的 _light。") : uiText("检查所选"),
            item.cause(draft), brightness ? QString{} : uiText("选中点实体后按 Alt+Enter，修改 origin 坐标。"), {}});
    };
    if (room && room->document == draft.documentId() && room->revision == draft.revision() && room->done[FirstMapProgress::Room]) {
        for (const auto& issue : room->issues)
            if (ids.contains(issue.id)) appendIssue(issue);
    } else {
        bool spawn = false;
        for (int id : ids) {
            const auto type = draft.firstValue(id, "classname");
            spawn |= type == "info_player_start" || type == "info_player_deathmatch";
            if (type == "light" && !draft.firstValue(id, "_light").isEmpty()) {
                const Placement item{FirstMapProgress::Brightness, Placement::Dim, id};
                QString raw = draft.firstValue(id, "_light").simplified();
                if (raw.count(' ') == 3 && !item.cause(draft).isEmpty()) appendIssue(item);
            }
        }
        if (spawn) {
            const auto checked = checkPlayerClearance(draft.document());
            for (const auto& site : checked.sites) {
                const int id = draft.entityIdAt(site.entity);
                if (site.teleport || !ids.contains(id)) continue;
                if (site.state == ClearanceState::Blocked)
                    appendIssue({FirstMapProgress::Spawn, Placement::Blocked, id, draft.entityIdAt(site.blocker), site.brush});
                else if (site.state == ClearanceState::InvalidOrigin)
                    appendIssue({FirstMapProgress::Spawn, Placement::Invalid, id});
            }
        }
    }
    QHash<QString, QString> values;
    for (int id : ids) {
        const auto& entity = draft.document().entities().at(draft.rowOfEntity(id));
        for (int row = 0; row < entity.pairs.size(); ++row)
            values[QString::number(draft.pairId(id, row))] = draft.display(entity.pairs.at(row).value);
    }
    for (const auto& record : evidence.findings) {
        const auto item = record.toObject();
        const auto rule = item["rule"].toString();
        if (rule.startsWith("asset.") || rule.startsWith("reference.")) continue;
        const auto key = item["key"].toString();
        TutorFinding f{item["entityId"].toInt(), CheckLevel::Review, key,
            rule == "field.class" ? uiText("当前 FGD 没有此类定义，无法核实游戏支持情况。")
                                  : uiText("请核对字段格式和允许的值。"),
            fieldText(key, {values.value(item["pairId"].toString())}) + "\n" + item["message"].toString(),
            uiText("在实体百科的「属性详解」中核对类型和可选值。"), {}};
        if (rule == "field.origin" || key == "origin") f.next = uiText("实体原点的位置，依次为 X、Y、Z 坐标。");
        report.rows << f;
    }
    for (const auto& record : evidence.references) {
        const auto item = record.toObject();
        const auto state = item["status"].toString();
        const auto key = item["key"].toString();
        const bool outgoing = item["direction"].toString() == "outgoing";
        TutorFinding f{item["entityId"].toInt(), CheckLevel::Unknown, key, {},
                       fieldText(key, {item["name"].toString()}), uiText("核对 target 和 targetname，包括大小写和空格。"), {}};
        if (state == "OutsideSelection") f.title = uiText("有关联对象在选区外。加选后再检查。");
        else if (state == "Dynamic") f.title = uiText("动态目标需要在运行时确认。");
        else if (state == "Unused") f.title = uiText("没有找到对这个名字的静态引用。");
        else if (state == "Missing") {
            f.level = CheckLevel::Review;
            f.title = uiText("没有找到同名的静态目标。");
        } else if (state == "Multiple" && outgoing) {
            f.level = CheckLevel::Review;
            f.title = uiText("目标重名");
        } else {
            f.level = CheckLevel::Matched;
            f.title = uiText("在选区中找到静态引用。");
            f.next.clear();
        }
        for (const auto& match : item["matches"].toArray()) {
            const int id = match.toObject()["entityId"].toInt();
            if (id != f.entity && !f.related.contains(id)) f.related << id;
        }
        report.rows << f;
    }
    for (const auto& record : evidence.resources) {
        const auto item = record.toObject();
        const auto state = item["status"].toString();
        const auto key = item["key"].toString();
        const auto level = state == "Resolved" || state == "Internal" ? CheckLevel::Matched :
            state == "Invalid" || state == "Missing" || state == "Conflict" || state == "Ambiguous"
            ? CheckLevel::Review : CheckLevel::Unknown;
        report.rows.append({item["entityId"].toInt(), level, key, assetStatus(state),
                            fieldText(key, {item["name"].toString()}) + "\n" + state,
                            level == CheckLevel::Matched ? QString() : uiText("请在资源浏览器的「资源索引」中刷新后复查。"), {}});
    }
    if (report.rows.isEmpty()) report.notice = uiText("未发现字段提示或可列出的引用，未验证运行效果。");
    report.sortByLevel();
    return report;
}
} // namespace gams
