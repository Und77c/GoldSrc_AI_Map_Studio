#include "door_lesson.h"
#include "ui_language.h"
#include <QLabel>
#include <QPushButton>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
// This key is for coaching only. Keep the source tokens intact and never round
// to the coordinate precision used by the editor's display.
size_t practiceValue(const QString& value) {
    const auto text = value.simplified();
    const auto fields = text.split(' ');
    if (fields.size() > 4) return qHash(text);
    auto fingerprint = qHash(fields.size());
    for (const auto& field : fields) {
        bool ok = false;
        const auto n = field.toDouble(&ok);
        if (!ok || !std::isfinite(n)) return qHash(text);
        fingerprint = qHashMulti(fingerprint, n == 0 ? 0.0 : n);
    }
    return fingerprint;
}
} // namespace

guidance::Skill FirstMapProgress::placementSkill(Step step) {
    using guidance::Skill;
    return step == Step::Spawn ? Skill::Spawn : step == Step::Lamp ? Skill::Lamp :
           step == Step::Brightness ? Skill::Brightness : Skill::None;
}

namespace {
size_t fieldValue(const MapDraft& draft, const FirstMapProgress::Placement& item) {
    const auto field = item.step == FirstMapProgress::Brightness ? "_light" : "origin";
    return practiceValue(draft.firstValue(item.id, field));
}
} // namespace

void DoorLesson::rememberRoom(const MapDraft& draft, int world, int first, QVector3D low, QVector3D high) {
    if (paused() || document != draft.documentId() ||
        (course() != LessonCourse::FirstMap && course() != LessonCourse::Room)) return;
    const int row = draft.rowOfEntity(world);
    if (row < 0) return;
    const auto& brushes = draft.document().entities().at(row).brushes;
    if (first < 0 || first + 6 > brushes.size()) return;
    FirstMapProgress proof;
    proof.plan = firstMap.plan;
    proof.document = document;
    proof.roomId = QUuid::createUuid();
    proof.world = world;
    proof.first = first;
    proof.low = low;
    proof.high = high;
    for (int i = first; i < first + 6; ++i) {
        const auto& wall = brushes.at(i);
        if (wall.region != MapRegion::Known || wall.faces.size() != 6) return;
        auto& planes = proof.planes.emplaceBack();
        for (const auto& face : wall.faces) {
            planes.append(face.points);
            proof.textures.append(draft.display(face.texture));
        }
    }
    activity.resetPractice();
    firstMap = std::move(proof);
}

void DoorLesson::setRoomPlan(unsigned steps) {
    if (firstMap.plan == steps) return;
    hideHint();
    firstMap.plan = steps;
    firstMap.focus(firstMap.selected);
    activity = {};
}

QString FirstMapProgress::stepName(Step step) {
    switch (step) {
    case Room: return uiText("房间");
    case Texture: return uiText("贴图");
    case Spawn: return uiText("出生点");
    case Lamp: return uiText("放灯");
    case Brightness: return uiText("亮度");
    case Compile: return uiText("编译");
    case Count: break;
    }
    return {};
}

int FirstMapProgress::total() const {
    int result = 0;
    for (int i = 0; i < Count; ++i) result += wants(Step(i));
    return result;
}

int FirstMapProgress::completed() const {
    int result = 0;
    for (int i = 0; i < Count; ++i) result += wants(Step(i)) && done[i];
    return result;
}

int FirstMapProgress::issueCount() const {
    return int(std::count_if(issues.cbegin(), issues.cend(), [this](const Placement& p) { return wants(p.step); }));
}

FirstMapProgress::Step FirstMapProgress::next() const {
    for (int i = 0; i < Count; ++i)
        if (wants(Step(i)) && !done[i]) return Step(i);
    return Count;
}

QString FirstMapProgress::checklist() const {
    const auto current = next();
    const auto mark = [&](Step step) {
        return QString::fromUtf8(done[step] ? "✓" : current == step ? "→" : "·");
    };
    if (plan) {
        QStringList lines;
        for (int i = 0; i < Count; ++i)
            if (wants(Step(i))) lines << mark(Step(i)) + " " + stepName(Step(i));
        return lines.join("   ");
    }
    return uiText("%1 房间  %2 贴图  %3 出生点").arg(mark(Room), mark(Texture), mark(Spawn)) + "\n" +
           uiText("%1 放灯  %2 亮度  %3 编译").arg(mark(Lamp), mark(Brightness), mark(Compile));
}

void DoorLesson::cycleIssue(int delta) {
    if (course() != LessonCourse::FirstMap || paused() || !help->isEnabled()) return;
    hideHint();
    const int selected = firstMap.selected;
    activity.clearIssue();
    firstMap.focus(delta ? selected : -1, delta);
    firstMap.selected = selected;
}

const FirstMapProgress* DoorLesson::roomProgress() const {
    return !paused() && course() == LessonCourse::FirstMap ? &firstMap : nullptr;
}

void DoorLesson::firstMapLesson(const MapDraft& draft, const DoorLessonInput& input) {
    roles->clear();
    if (input.clearingAfterEdit && input.selected < 0 && firstMap.revision == draft.revision() &&
        firstMap.current() && firstMap.current()->id == firstMap.selected)
        firstMap.selected = -1; // Keep the just-checked problem, never reselect the object.
    const auto fixed = firstMap.check(draft, input.build, input.mixed ? -1 : input.selected);
    if (!input.walking && fixed)
        activity.confirmPlacement(FirstMapProgress::placementSkill(fixed->step), fixed->id, fieldValue(draft, *fixed));
    const auto* item = firstMap.current();
    if (input.walking || !item || item->issue == FirstMapProgress::Placement::Uncertain) {
        activity.clearIssue();
    } else {
        const auto key = qHashMulti(0, firstMap.roomId, int(item->step), int(item->issue),
                                    item->id, item->blocker, item->brush);
        if (!activity.trackingIssue(key))
            activity.trackPlacement(FirstMapProgress::placementSkill(item->step), item->id, key, fieldValue(draft, *item));
    }
    if (input.walking) return cue(0, uiText("退出漫游后继续跟练。"), {});
    const auto step = firstMap.displayed();
    if (step == FirstMapProgress::Room && firstMap.small)
        return cue(0, uiText("房间太小，请撤销掏空并加大方块。"),
                   uiText("在顶视图画 256 × 256 的方块，绘制厚度设为 160，向内掏空 16。"));
    if (step == FirstMapProgress::Spawn || step == FirstMapProgress::Lamp) {
        const bool spawn = step == FirstMapProgress::Spawn;
        const auto type = spawn ? input.spawnClass : QStringLiteral("light");
        if (type.isEmpty() || (!spawn && !input.lightAvailable))
            return cue(0, spawn ? uiText("当前游戏没有可选的出生点类。") : uiText("当前游戏没有可选的 light 类。"),
                       uiText("请检查游戏配置和 FGD。"));
        const auto center = (firstMap.low + firstMap.high) / 2;
        auto point = spawn ? firstMap.suggestedSpawn.value_or(center) : center;
        // Keep the two practice markers distinct in the top view.
        if (guidingBeginner() && !spawn) point.setX(center.x() + (firstMap.high.x() - center.x()) / 2);
        const auto position = spawn && !firstMap.suggestedSpawn
            ? uiText("未找到可确认的站立位置。请检查室内空地和阻挡物。")
            : uiText("可在属性中把 origin 设为 %1 %2 %3。").arg(point.x()).arg(point.y()).arg(point.z());
        if (item) {
            const auto& issue = *item;
            using Placement = FirstMapProgress::Placement;
            const auto label = draft.firstValue(issue.id, "classname") + " #" + QString::number(issue.id);
            const auto edit = keys(uiText("选中点实体后按 Alt+Enter，修改 origin 坐标。"));
            if (issue.issue == Placement::Uncertain)
                return cue(0, label, issue.cause(draft));
            if (issue.issue == Placement::Invalid)
                return cue(0, label + " · " + issue.cause(draft),
                           edit + "\n" + position);
            hint.entity = issue.id;
            if (issue.issue == Placement::Blocked) hint.surface = {issue.blocker, issue.brush, -1};
            const auto move = spawn ? uiText("检查出生点坐标，移到房间内，给玩家留出站立空间。")
                                    : uiText("检查 light 的坐标，把灯移到房间内。");
            const auto cause = issue.cause(draft);
            const auto origin = draft.firstValue(issue.id, "origin").simplified();
            const auto reference = issue.issue == Placement::Blocked
                ? uiText("请移到室内空处，避开这块固体。") + " " + position : position;
            return cue(0, label + " · " + move, "origin = " + origin.left(64) + "\n" + cause + "\n" + edit + " " + reference, "topView");
        }
        // The short course skips the texture step where the view normally gets centered.
        if (spawn && guidingBeginner() && firstMap.plan == FirstMapProgress::starterPlan() &&
            (input.viewHeight <= firstMap.low.z() || input.viewHeight >= firstMap.high.z()))
            return cue(0, uiText("点「全图」，把视图对准房间中心。"),
                       uiText("出生点决定玩家从哪里出发。"), "lessonFitMap");
        if (!input.placingPoint)
            return cue(0, uiText("按 Shift+E 切换到点实体工具。"),
                       guidingBeginner() ? (spawn ? uiText("出生点决定玩家从哪里出发。") : uiText("放灯")) : type + "\n" + position, "pointTool");
        if (input.pointClass.compare(type, Qt::CaseInsensitive))
            return cue(0, uiText("在点实体类中选择 %1。").arg(type),
                       guidingBeginner() ? (spawn ? uiText("出生点决定玩家从哪里出发。") : uiText("放灯")) : position, "editorPointClass");
        if (guidingBeginner() && (!spawn || firstMap.suggestedSpawn)) {
            hint.placement = point.toPointF();
            return cue(0, spawn ? uiText("在顶视图的蓝圈里单击，放下出生点。") :
                                 uiText("在顶视图的蓝圈里单击，放下一盏灯。"), {}, "topView");
        }
        return cue(0, spawn ? uiText("在房间内放置出生点。") : uiText("在房间内放一盏灯。"), position, "topView");
    }
    if (step == FirstMapProgress::Count && firstMap.plan == FirstMapProgress::starterPlan() &&
        guidingBeginner() && uiLanguage() == "zh-CN")
        return cue(firstMap.completed(), "房间和出生点都做好了！",
                   "按 F5 试走，看看能否站稳、走到四面墙边。按 Esc 返回。想学贴图和放灯，可从「地图助手 → 学习中心 → 新手引导」选「第一张地图」。");
    if (step == FirstMapProgress::Count && firstMap.plan)
        return cue(firstMap.completed(), uiText("任务清单已通过当前草稿检查。"),
                   uiText("仍需检查画面和实际运行效果。"));
    if (step == FirstMapProgress::Count)
        return cue(6, uiText("六步练习已完成，当前草稿编译通过。"), uiText("仍需检查画面和实际运行效果。"));
    workshop(draft, input);
}
} // namespace gams
