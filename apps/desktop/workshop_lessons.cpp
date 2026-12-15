#include "door_lesson.h"
#include "ui_language.h"
#include "services/compiler/player_clearance.h"
#include <QLabel>
#include <cmath>
#include <utility>

namespace gams {
namespace {
// The lesson teaches an explicit RGB + intensity. Preserve older forms and zeros
// without silently converting the user's fields or assuming an FGD default.
enum class LightValue { Missing, Duplicate, OtherFormat, Invalid, Dark, Ready };

LightValue inspectLight(const MapDraft& draft, int id, QString& raw) {
    const auto& entity = draft.document().entities().at(draft.rowOfEntity(id));
    int count = 0;
    for (const auto& pair : entity.pairs) {
        if (draft.display(pair.key) != "_light") continue;
        if (++count > 1) return LightValue::Duplicate;
        raw = draft.display(pair.value);
    }
    if (!count) return LightValue::Missing;
    const auto fields = raw.simplified().split(' ', Qt::SkipEmptyParts);
    if (fields.size() != 1 && fields.size() != 3 && fields.size() != 4) return LightValue::Invalid;
    bool colored = false;
    for (int i = 0; i < fields.size(); ++i) {
        bool ok;
        const double n = fields[i].toDouble(&ok);
        const bool intensity = fields.size() == 1 || i == 3;
        if (!ok || !std::isfinite(n) || n < 0 || n > (intensity ? 65535 : 255)) return LightValue::Invalid;
        if (intensity && n == 0) return LightValue::Dark;
        if (!intensity && n > 0) colored = true;
    }
    if (fields.size() >= 3 && !colored) return LightValue::Dark;
    return fields.size() == 4 ? LightValue::Ready : LightValue::OtherFormat;
}

// Brush indices can shift when an unrelated earlier brush is deleted. Only
// relocate a displaced group when exactly one complete geometry match remains.
int findGroup(const QList<MapBrush>& brushes, int index,
              const QList<QList<decltype(MapFace::points)>>& geometry, bool* ambiguous = nullptr) {
    const auto matches = [&](int start) {
        if (start < 0 || start + geometry.size() > brushes.size()) return false;
        for (int i = 0; i < geometry.size(); ++i) {
            const auto& brush = brushes.at(start + i);
            const auto& planes = geometry.at(i);
            if (brush.region != MapRegion::Known || planes.size() != brush.faces.size()) return false;
            for (int j = 0; j < planes.size(); ++j)
                if (planes.at(j) != brush.faces.at(j).points) return false;
        }
        return true;
    };
    if (matches(index)) return index;
    int found = -1;
    for (int i = 0; i + geometry.size() <= brushes.size(); ++i) {
        if (!matches(i)) continue;
        if (found >= 0) {
            if (ambiguous) *ambiguous = true;
            return -1;
        }
        found = i;
    }
    return found;
}

bool inside(const FirstMapProgress& room, QVector3D point) {
    for (int i = 0; i < 3; ++i)
        if (!(point[i] > room.low[i] && point[i] < room.high[i])) return false;
    return true;
}

bool uniquePoint(const MapDraft& draft, const MapEntity& entity) {
    if (entity.region != MapRegion::Known || !entity.brushes.isEmpty()) return false;
    int origins = 0, classes = 0;
    for (const auto& pair : entity.pairs) {
        const auto key = draft.display(pair.key);
        if (key == "origin") ++origins;
        if (key == "classname") ++classes;
    }
    return origins == 1 && classes == 1;
}

std::optional<QVector3D> lampPosition(const MapDraft& draft, int id) {
    const auto xyz = draft.firstValue(id, "origin").simplified().split(' ');
    if (xyz.size() != 3) return {};
    QVector3D point;
    for (int i = 0; i < 3; ++i) {
        bool ok;
        point[i] = xyz[i].toFloat(&ok);
        if (!ok || !std::isfinite(point[i])) return {};
    }
    return point;
}
} // namespace

QString FirstMapProgress::Placement::cause(const MapDraft& draft) const {
    switch (issue) {
    case Invalid: return uiText("无法确认点实体。请核对唯一的 classname 和 origin。");
    case Uncertain: return uiText("部分固体无法核对，暂时无法确认站立空间。");
    case Outside: return uiText("位置超出本课房间或落在边界上。");
    case Blocked: return uiText("站立空间与实体 #%1 的固体 %2 重叠。").arg(blocker).arg(brush);
    case Dim: break;
    }
    QString raw;
    const auto example = uiText("本课用红、绿、蓝、亮度四个数，例如 255 240 200 150。");
    switch (inspectLight(draft, id, raw)) {
    case LightValue::Missing: return uiText("草稿未填写") + "\n" + example;
    case LightValue::Duplicate: return uiText("发现重复字段 %1。").arg("_light");
    case LightValue::Invalid: return uiText("检查空值、数字和颜色范围 0–255。") + "\n" + example;
    case LightValue::OtherFormat: return "_light = " + raw.left(80) + "\n" + example;
    case LightValue::Dark: return "_light = " + raw.left(80) + "\n" +
        uiText("亮度为零或颜色全黑。若想照亮房间，请调整数值。") + "\n" + example;
    case LightValue::Ready: return {};
    }
    return {};
}

const FirstMapProgress::Placement* FirstMapProgress::current() const {
    return focused >= 0 && focused < issues.size() ? &issues.at(focused) : nullptr;
}

FirstMapProgress::Step FirstMapProgress::displayed() const {
    return current() ? current()->step : next();
}

void FirstMapProgress::focus(int selection, int delta) {
    selected = selection;
    if (delta && !issues.isEmpty()) {
        const int count = int(issues.size());
        for (int i = 0; i < count; ++i) {
            focused = focused < 0 ? (delta > 0 ? 0 : count - 1) : (focused + delta + count) % count;
            if (wants(issues.at(focused).step)) return;
        }
        focused = -1;
        return;
    }
    focused = -1;
    const auto step = next();
    for (int i = 0; i < issues.size(); ++i) {
        const auto& item = issues.at(i);
        if (!wants(item.step)) continue;
        if (item.id == selected) {
            focused = i;
            return;
        }
        if (focused < 0 && item.step == step) focused = i;
    }
}

std::optional<FirstMapProgress::Placement> FirstMapProgress::check(const MapDraft& draft, BuildEvidence::State build, int selection) {
    // A build can finish without an edit. Picking a tool must not re-scan the map.
    done[Compile] = build == BuildEvidence::State::Passed;
    if (revision == draft.revision() && document == draft.documentId()) {
        if (selected != selection) focus(selection);
        return {};
    }
    std::optional<Placement> prior;
    if (const auto* item = current(); item && item->issue != Placement::Uncertain) prior = *item;
    std::optional<Placement> verified;
    const auto pass = [&](Step step, int id) {
        done[step] = true;
        if (prior && prior->step == step && prior->id == id) verified = prior;
    };
    revision = draft.revision();
    done[Room] = done[Texture] = done[Spawn] = done[Lamp] = done[Brightness] = false;
    small = false;
    issues.clear();
    suggestedSpawn.reset();
    const auto previous = std::exchange(fingerprints, {});
    focus(selection);
    if (document != draft.documentId() || first < 0) return {};
    const auto& entities = draft.document().entities();
    const int row = draft.rowOfEntity(world);
    if (row < 0 || draft.firstValue(world, "classname") != "worldspawn") return {};
    const auto& brushes = entities.at(row).brushes;
    const int located = findGroup(brushes, first, planes);
    if (located < 0) return {};
    first = located;
    bool changed = false;
    int index = 0;
    for (int i = first; i < first + 6; ++i) {
        const auto& wall = brushes.at(i);
        for (const auto& face : wall.faces) {
            if (draft.display(face.texture).compare(textures.at(index), Qt::CaseInsensitive)) changed = true;
            ++index;
        }
    }
    const auto size = high - low;
    small = size.x() <= 32 || size.y() <= 32 || size.z() <= 72;
    if (small) return {};
    done[Room] = true;
    done[Texture] = changed;
    // The standing hull extends from origin - 35 to origin + 37. Probe only
    // coordinates we can display exactly, with the centre tried first.
    QList<QVector3D> candidates;
    const auto middle = (low + high) / 2;
    for (float y : {0.f, -.5f, .5f, -.95f, .95f}) {
        for (float x : {0.f, -.5f, .5f, -.95f, .95f}) {
            QVector3D point(std::round(middle.x() + x * (size.x()/2 - 16)),
                            std::round(middle.y() + y * (size.y()/2 - 16)),
                            std::floor(std::min(low.z() + 37, high.z() - 37)));
            if (point.x() >= low.x()+16 && point.x() <= high.x()-16 &&
                point.y() >= low.y()+16 && point.y() <= high.y()-16 && point.z() >= low.z()+35)
                candidates << point;
        }
    }
    const auto report = probePlayerClearance(draft.document(), candidates);
    suggestedSpawn = report.suggestedSpawn;
    for (const auto& site : report.sites) {
        if (site.teleport) continue;
        const int id = draft.entityIdAt(site.entity);
        if (!uniquePoint(draft, entities.at(site.entity)) || site.state == ClearanceState::InvalidOrigin)
            issues.append({Spawn, Placement::Invalid, id});
        else if (!inside(*this, site.standingCenter()))
            issues.append({Spawn, Placement::Outside, id});
        else if (site.state == ClearanceState::Blocked)
            issues.append({Spawn, Placement::Blocked, id, draft.entityIdAt(site.blocker), site.brush});
        else if (report.skippedBrushes || draft.document().region() != MapRegion::Known)
            issues.append({Spawn, Placement::Uncertain, id});
        else if (site.state == ClearanceState::Clear) pass(Spawn, id);
    }
    for (int i = 0; i < entities.size(); ++i) {
        const int id = draft.entityIdAt(i);
        if (draft.firstValue(id, "classname") != "light") continue;
        const auto point = lampPosition(draft, id);
        if (!uniquePoint(draft, entities.at(i)) || !point) {
            issues.append({Lamp, Placement::Invalid, id});
        } else if (!inside(*this, *point)) {
            issues.append({Lamp, Placement::Outside, id});
        } else {
            QString raw;
            pass(Lamp, id);
            if (inspectLight(draft, id, raw) == LightValue::Ready) pass(Brightness, id);
            else issues.append({Brightness, Placement::Dim, id});
        }
    }
    focus(selection);
    // Prefer a uniquely changed problem over arbitrary entity order. A manual
    // choice persists while the user stays on the same revision and selection.
    int changedIssue = -1, continuing = -1;
    for (int i = 0; i < issues.size(); ++i) {
        const auto& item = issues.at(i);
        const size_t value = qHashMulti(0, int(item.issue), int(item.step), item.blocker, item.brush,
            draft.firstValue(item.id, "origin"), draft.firstValue(item.id, "_light"));
        fingerprints.insert(item.id, value);
        if (previous.contains(item.id) && previous.value(item.id) == value) continue;
        if (item.step == next()) changedIssue = changedIssue == -1 ? i : -2;
        if (selection < 0 && prior && item.id == prior->id && item.step == prior->step &&
            draft.revisionReason() != "undo" && draft.revisionReason() != "redo") continuing = i;
    }
    if (continuing >= 0) focused = continuing;
    else if (changedIssue >= 0 && (!current() || current()->id != selection)) focused = changedIssue;
    return verified;
}

void DoorLesson::committed(LessonCourse kind, const MapDraft& draft, FaceKey key, int count) {
    if (paused() || document != draft.documentId() || course() != kind) return;
    const int row = draft.rowOfEntity(key[0]);
    if (row < 0 || key[1] < 0 || count < 1) return;
    const auto& brushes = draft.document().entities().at(row).brushes;
    if (key[1] + count > brushes.size()) return;
    BrushProof captured;
    captured.key = key;
    for (int i = 0; i < count; ++i) {
        const auto& brush = brushes.at(key[1] + i);
        if (brush.region != MapRegion::Known || brush.faces.isEmpty()) return;
        auto& planes = captured.geometry.emplaceBack();
        for (const auto& face : brush.faces) planes.append(face.points);
    }
    if (kind == LessonCourse::Texture) {
        const auto& faces = brushes.at(key[1]).faces;
        if (key[2] < 0 || key[2] >= faces.size()) return;
        appliedMaterial = draft.display(faces.at(key[2]).texture);
    }
    auto& proof = kind == LessonCourse::Room ? roomProof : kind == LessonCourse::Block ? blockProof : paintProof;
    proof = std::move(captured);
}

bool DoorLesson::BrushProof::matches(const MapDraft& draft, const QString& material) {
    if (geometry.isEmpty()) return false;
    if (checked == draft.revision()) return valid;
    checked = draft.revision();
    valid = false;
    const int row = draft.rowOfEntity(key[0]);
    if (row < 0) return false;
    const auto& brushes = draft.document().entities().at(row).brushes;
    const int located = findGroup(brushes, key[1], geometry);
    if (located < 0) return false;
    key[1] = located;
    valid = key[2] < 0 || draft.display(brushes.at(located).faces.at(key[2]).texture) == material;
    return valid;
}

void DoorLesson::clearStages() {
    stages.clear();
    reviewed.reset();
    review = {};
}

void DoorLesson::saveStage(int index, const MapDraft& draft) {
    // Also park the current stage when going back. Never save a completion flag.
    StageProof proof{course(), document};
    switch (course()) {
    case LessonCourse::FirstMap:
        proof.room = firstMap;
        for (int i = 0; i < draft.document().entities().size(); ++i) {
            const int id = draft.entityIdAt(i);
            const auto type = draft.firstValue(id,"classname");
            if (type == "light" || type.startsWith("info_player_")) proof.roomPoints.insert(id);
        }
        break;
    case LessonCourse::Block: proof.brush = blockProof; break;
    case LessonCourse::Texture:
        proof.brush = paintProof;
        proof.material = appliedMaterial;
        break;
    case LessonCourse::Light:
    case LessonCourse::Brightness: proof.subject = light; break;
    case LessonCourse::Bind: proof.subject = door; break;
    case LessonCourse::Door:
        proof.subject = button;
        proof.peer = door;
        break;
    default: break;
    }
    if (index == stages.size()) stages.append(std::move(proof));
    else if (index >= 0 && index < stages.size()) stages[index] = std::move(proof);
    reviewed.reset();
}

void DoorLesson::restoreStage(int index) {
    if (index < 0 || index >= stages.size()) return;
    const auto& proof = stages.at(index);
    if (proof.document != document || proof.course != course()) return;
    switch (course()) {
    case LessonCourse::FirstMap:
        firstMap = *proof.room;
        firstMap.revision.reset();
        break;
    case LessonCourse::Block: blockProof = proof.brush; break;
    case LessonCourse::Texture:
        paintProof = proof.brush;
        appliedMaterial = proof.material;
        break;
    case LessonCourse::Light:
    case LessonCourse::Brightness: light = proof.subject; break;
    case LessonCourse::Bind: door = proof.subject; break;
    case LessonCourse::Door:
        button = proof.subject;
        door = proof.peer;
        // A report of motion is not a simulation of the edited draft.
        observation = Observation::None;
        break;
    default: break;
    }
}

void DoorLesson::StageProof::collect(const MapDraft& draft, StageFindings& out, QSet<int>& invalidLights) {
    const auto missing = uiText("上次的对象已删除或类型已改变，请重新选择。");
    if (draft.documentId() != document) return out.add(missing);
    if (room) {
        using R = FirstMapProgress;
        room->check(draft, BuildEvidence::State::Missing, -1);
        if (!room->done[R::Room])
            return out.add(uiText("墙体已改变。可撤销改动恢复房间，或用新方块重新练习。"));
        // Use the requested step order, not the order of entities in the MAP.
        // A lamp outside the room cannot provide evidence for its brightness.
        for (const auto step : {R::Texture, R::Spawn, R::Lamp, R::Brightness}) {
            if (!room->wants(step) || (step == R::Brightness && !room->done[R::Lamp])) continue;
            const auto before = out.count;
            for (const auto& issue : std::as_const(room->issues)) {
                if (issue.step != step || (room->done[step] && !roomPoints.contains(issue.id))) continue;
                if (out.count >= StageFindings::limit) {
                    ++out.count;
                    continue;
                }
                const auto field = step == R::Brightness ? "_light" : "origin";
                const auto label = draft.firstValue(issue.id,"classname") + " #" + QString::number(issue.id);
                auto position = QString::fromLatin1(field);
                if (step != R::Brightness && issue.issue != R::Placement::Invalid)
                    position += " = " + draft.firstValue(issue.id,field).simplified().left(80);
                const auto action = step == R::Brightness ? uiText("按 Alt+Enter 查看点光源的 _light。") :
                    issue.issue == R::Placement::Uncertain ? uiText("请重新核对这一项。") :
                    issue.issue == R::Placement::Invalid ? uiText("选中点实体后按 Alt+Enter，修改 origin 坐标。") :
                    step == R::Lamp ? uiText("检查 light 的坐标，把灯移到房间内。") :
                    uiText("检查出生点坐标，移到房间内，给玩家留出站立空间。");
                out.add(label + " · " + position + "\n" + issue.cause(draft) + "\n" + action);
            }
            if (!room->done[step] && out.count == before) {
                const auto action = step == R::Texture ? uiText("在三维视图右键单击刚生成的墙面。") :
                    step == R::Spawn ? uiText("在房间内放置出生点。") :
                    step == R::Lamp ? uiText("在房间内放一盏灯。") : uiText("按 Alt+Enter 查看点光源的 _light。");
                out.add(R::stepName(step) + " · " + uiText("请重新核对这一项。") + "\n" + action);
            }
        }
        return;
    }
    if (course != LessonCourse::Light && course != LessonCourse::Brightness) {
        const auto issue = objectProblem(draft);
        if (!issue.isEmpty()) out.add(issue);
        return;
    }

    // Placement and brightness can share one lamp, or refer to different ones.
    // Count a shared prerequisite once. Still inspect an independent _light error.
    const auto label = "light #" + QString::number(subject) + " · ";
    const int row = draft.rowOfEntity(subject);
    const bool lamp = row >= 0 && draft.firstValue(subject, "classname") == "light";
    if (!lamp || !uniquePoint(draft,draft.document().entities().at(row)) || !lampPosition(draft,subject)) {
        if (invalidLights.contains(subject))
            out.dependency = label + uiText("先修正前面指出的同一对象，再复查这一步。");
        else {
            invalidLights.insert(subject);
            if (!lamp) out.add(label + missing);
            else {
                const auto raw = draft.firstValue(subject,"origin").simplified().left(80);
                out.add(label + "origin" + (raw.isEmpty() ? QString{} : " = " + raw) + "\n" +
                        uiText("无法确认点实体。请核对唯一的 classname 和 origin。") +
                        "\n" + uiText("选中点实体后按 Alt+Enter，修改 origin 坐标。"));
            }
        }
        if (!lamp || !uniquePoint(draft,draft.document().entities().at(row))) return;
    }
    QString raw;
    if (course == LessonCourse::Brightness && inspectLight(draft,subject,raw) != LightValue::Ready) {
        using P = FirstMapProgress::Placement;
        out.add(label + "_light\n" + P{FirstMapProgress::Brightness,P::Dim,subject}.cause(draft) +
                "\n" + uiText("按 Alt+Enter 查看点光源的 _light。"));
    }
}

QString DoorLesson::StageProof::objectProblem(const MapDraft& draft) {
    const auto missing = uiText("上次的对象已删除或类型已改变，请重新选择。");
    const auto& entities = draft.document().entities();
    if (course == LessonCourse::Bind) {
        const int row = draft.rowOfEntity(subject);
        if (row >= 0 && draft.editable(subject) && !entities.at(row).brushes.isEmpty() &&
            entities.at(row).region == MapRegion::Known && draft.firstValue(subject,"classname") == "func_door" &&
            std::count_if(entities.at(row).pairs.cbegin(), entities.at(row).pairs.cend(),
                          [&](const auto& p) { return draft.display(p.key) == "classname"; }) == 1) return {};
        return "func_door #" + QString::number(subject) + " · " + missing;
    }
    if (course == LessonCourse::Door) {
        guidance::Session check;
        const auto link = check.check(draft,{subject,peer});
        using State = guidance::LinkState;
        if (link.state == State::Connected) return {};
        const auto pair = "func_button #" + QString::number(subject) + " · target → func_door #" +
                          QString::number(peer) + " · targetname\n";
        if (link.state == State::Invalid) return pair + missing;
        if (link.state == State::Unknown) return pair + uiText("请重新核对这一项。");
        if (link.state == State::DuplicateTarget || link.state == State::DuplicateName)
            return pair + uiText("发现重复字段 %1。").arg(link.state == State::DuplicateTarget ? "target" : "targetname");
        const auto value = [](QString raw) {
            return raw.isEmpty() ? uiText("空值或未填写") : raw.simplified().left(80);
        };
        return pair + "target = " + value(link.target) + "\ntargetname = " + value(link.name) + "\n" +
               uiText("无法确认原来的直连。请核对两个字段和门名的唯一性。");
    }
    if (course == LessonCourse::Texture || course == LessonCourse::Block) {
        // Binding a brush moves it out of worldspawn. Follow a unique geometry
        // match across owners, but do not guess between coincident solids.
        if (brush.geometry.isEmpty()) return uiText("无法唯一定位原固体。请检查形状或撤销最近的修改。");
        brush.checked.reset();
        if (brush.matches(draft,material)) return {};
        {
            int owner = -1, index = -1;
            for (int row = 0; row < entities.size(); ++row) {
                bool ambiguous = false;
                const int match = findGroup(entities.at(row).brushes,-1,brush.geometry,&ambiguous);
                if (ambiguous) { owner = -1; break; }
                if (match < 0) continue;
                if (owner >= 0) { owner = -1; break; }
                owner = draft.entityIdAt(row);
                index = match;
            }
            if (owner < 0) return uiText("无法唯一定位原固体。请检查形状或撤销最近的修改。");
            brush.key[0] = owner;
            brush.key[1] = index;
            brush.checked.reset();
        }
        if (course == LessonCourse::Texture) {
            if (!brush.matches(draft,material)) {
                const auto& face = entities.at(draft.rowOfEntity(brush.key[0])).brushes.at(brush.key[1]).faces.at(brush.key[2]);
                return uiText("实体 #%1 · 固体 %2 · 面 %3").arg(brush.key[0]).arg(brush.key[1]).arg(brush.key[2]) +
                       "\n" + uiText("当前纹理为 %1。").arg(draft.display(face.texture).left(64)) +
                       uiText("请核对原纹理 %1。").arg(material.left(64));
            }
        }
        return {};
    }
    return uiText("请重新核对这一项。");
}

const DoorLesson::StageReview& DoorLesson::reviewStages(const MapDraft& draft, int count) {
    if (reviewed == draft.revision() && reviewedDocument == draft.documentId() &&
        reviewedLanguage == uiLanguage() && review.steps.size() == count) return review;
    review = {};
    reviewed = draft.revision();
    reviewedDocument = draft.documentId();
    reviewedLanguage = uiLanguage();
    QSet<int> invalidLights;
    for (int i = 0; i < count; ++i) {
        auto& step = review.steps.emplaceBack();
        if (i < stages.size()) stages[i].collect(draft, step, invalidLights);
        else step.add(uiText("请重新核对这一项。"));
        if (step.count && review.first < 0) review.first = i;
        review.total += step.count;
    }
    return review;
}

void DoorLesson::workshop(const MapDraft& draft, const DoorLessonInput& input) {
    roles->clear();
    if (input.walking) return cue(0, uiText("退出漫游后继续跟练。"), {});
    const bool full = course() == LessonCourse::FirstMap;
    auto step = course();
    if (full) {
        switch (firstMap.displayed()) {
        case FirstMapProgress::Room: step = LessonCourse::Room; break;
        case FirstMapProgress::Texture: step = LessonCourse::Texture; break;
        case FirstMapProgress::Brightness: step = LessonCourse::Brightness; break;
        default: step = LessonCourse::Compile; break;
        }
    }
    if (step == LessonCourse::Room) {
        if (!full && roomProof.matches(draft))
            return cue(4, uiText("已生成墙体。"), uiText("用 F5 检查内部空间。是否泄漏还需查看编译结果。"));
        const auto sizeHint = guidingBeginner() ? QString{} :
                              full ? uiText("在顶视图画 256 × 256 的方块，绘制厚度设为 160，向内掏空 16。")
                                   : uiText("先留足墙厚和室内高度。");
        const bool single = !input.mixed && input.brushes == 1 &&
                            draft.firstValue(input.selected, "classname") == "worldspawn";
        if (single && input.canHollow && (input.selecting || input.drawing) && !input.preview)
            return cue(3, uiText("按 Ctrl+H 制作空心房间。"),
                       uiText("检查方向和墙厚，预览合适后点「生成墙体」。"), "hollowBrush");
        if (input.drawing) {
            if (!input.block) return cue(1, uiText("在右侧形状列表选择「方块」。"), {}, "brushPrimitive");
            if (guidingBeginner() && input.thickness != 160)
                return cue(1, uiText("把蓝框里的绘制厚度改为 160。"),
                           uiText("从上往下画时，厚度就是房间的高度。"), "primitiveThickness");
            if (input.preview) return cue(2, uiText("按 Enter 创建方块。"),
                                          uiText("虚线框只是预览。Esc 可取消。"), "topView");
            if (guidingBeginner()) {
                if (input.material.isEmpty())
                    return cue(1, uiText("在蓝框里点一张纹理，给房间选墙面。"), {}, "dockMaterialTiles");
                hint.dragRoom = true;
                return cue(1, uiText("按住鼠标左键，从 1 拖到 2，再松开。"), sizeHint, "topView");
            }
            return cue(1, uiText("在顶视图拖出一个矩形，松开鼠标。"),
                       sizeHint, "topView");
        }
        if (!input.hasBrushes)
            return cue(0, uiText("按 Shift+B 切换到固体工具。"), sizeHint, "blockTool");
        if (!input.selecting) return cue(1, uiText("按 Shift+S 切换到选择工具。"), {}, "selectTool");
        return cue(2, uiText("单选一个普通方块作为房间外形。"),
                   uiText("保留已有实体。可另画一个方块练习。"), "topView");
    }
    if (step == LessonCourse::Texture) {
        if (!full && paintProof.matches(draft, appliedMaterial))
            return cue(4, uiText("已将 %1 写入一个面。").arg(appliedMaterial),
                       uiText("检查三维视图。贴图名称已写入，图像仍需对应的 WAD。"));
        if (!input.hasBrushes)
            return cue(0, uiText("先画一个方块，或新开本课练习图。"),
                       uiText("在顶视图拖出一个矩形，松开鼠标。"), "blockTool");
        roles->setText(input.material);
        if (guidingBeginner()) {
            if (input.viewHeight <= firstMap.low.z() || input.viewHeight >= firstMap.high.z())
                return cue(1, uiText("点「全图」，把视图对准房间中心。"), {}, "lessonFitMap");
            if (input.material.isEmpty() || firstMap.textures.contains(input.material, Qt::CaseInsensitive))
                return cue(1, uiText("在蓝框里点一张不同的纹理。"), uiText("当前纹理为 %1。").arg(input.material), "dockMaterialTiles");
        }
        if (input.material.isEmpty()) return cue(1, uiText("按 Shift+T 选择地图纹理。"),
                                                uiText("双击缩略图选用纹理。"), "activeMaterial");
        if (guidingBeginner() && !input.painting)
            return cue(2, uiText("按 Shift+A 进入面纹理工具。"), {}, "facePaintTool");
        if (!input.painting) return cue(2, uiText("按 Shift+A 进入面纹理工具。"),
                                        uiText("当前纹理为 %1。").arg(input.material) + "\n" +
                                        keys(uiText("按 Shift+T 选择地图纹理。")), "facePaintTool");
        if (guidingBeginner())
            return cue(3, uiText("在三维视图右键单击刚生成的墙面。"), uiText("当前纹理为 %1。").arg(input.material), "cameraView");
        return cue(3, full ? uiText("在三维视图右键单击刚生成的墙面。") : uiText("在三维视图右键单击目标面。"),
                   uiText("当前纹理为 %1。").arg(input.material) + "\n" +
                   uiText("请选择与原面不同的纹理。左键取样不算贴图。") + "\n" +
                   keys(uiText("按 Shift+T 选择地图纹理。")), full ? "cameraView" : nullptr);
    }
    if (step == LessonCourse::Brightness) {
        if (full) light = firstMap.current()->id;
        roles->setText("light  #" + QString::number(light));
        QString raw;
        const auto state = inspectLight(draft, light, raw);
        const auto edit = uiText("按 Alt+Enter 查看点光源的 _light。");
        const auto explain = [&](int progress, const QString& cause) {
            hint.entity = light;
            if (full && (input.mixed || input.selected != light)) {
                const auto pick = uiText("单选房间内的点光源 #%1。").arg(light);
                if (!input.selecting)
                    return cue(0, keys(uiText("按 Shift+S 切换到选择工具。")), pick + "\n" + edit + "\n" + cause, "topView");
                return cue(0, pick, edit + "\n" + cause, "topView");
            }
            if (guidingBeginner() && !input.selecting)
                return cue(0, uiText("按 Shift+S 切换到选择工具。"), edit, "selectTool");
            return cue(progress, roles->text() + " · " + edit, cause,
                       guidingBeginner() ? "lessonEntityProperties" : "topView");
        };
        if (state == LightValue::Ready)
            return cue(4, uiText("已核对颜色和亮度。实际效果需烘焙后确认。"), "_light = " + raw.left(80));
        const FirstMapProgress::Placement issue{FirstMapProgress::Brightness, FirstMapProgress::Placement::Dim, light};
        return explain(state == LightValue::Missing ? 1 : state == LightValue::Dark ? 3 : 2, issue.cause(draft));
    }
    using State = BuildEvidence::State;
    const auto log = uiText("按 Alt+F3 查看编译日志。");
    const auto retry = uiText("修正后重新编译，再核对当前草稿的结果。");
    switch (input.build) {
    case State::Missing:
        if (guidingBeginner())
            return cue(0, uiText("房间、出生点和灯都准备好了。"), keys(uiText("按 F9 检查编译配置。是否开始编译由你决定。")), "compileEditorDraft");
        return cue(0, uiText("这张地图还没有本次会话的 F9 记录，无法判断编译结果。"),
                   uiText("按 F9 检查编译配置。是否开始编译由你决定。"), "compileEditorDraft");
    case State::Stale: return cue(1, uiText("旧编译记录，当前草稿已改变。"), retry);
    case State::Derived: return cue(1, uiText("编译使用了派生输入，不能代表完整草稿。"), log);
    case State::Running: return cue(1, uiText("正在编译"), uiText("等待本次编译结束。"));
    case State::Cancelled: return cue(1, uiText("已取消编译"), log);
    case State::TimedOut: return cue(1, uiText("编译超时"), log);
    case State::Leak:
        return cue(2, uiText("发现泄漏。沿点文件检查通向外部的缺口。"),
                   uiText("报错中的实体是线索，先检查墙、地板和天花板的接缝。") + "\n" + retry);
    case State::Failed: return cue(2, log, uiText("先查第一条错误及其编译阶段。") + "\n" + retry);
    case State::Partial:
    case State::Entities:
        return cue(2, input.build == State::Entities ? uiText("仅更新实体") : uiText("局部编译"),
                   uiText("本课需要完整编译。按 F9 核对 CSG、BSP、VIS、RAD 四个阶段，关闭仅更新实体。") + "\n" + log,
                   "compileEditorDraft");
    case State::Warning: return cue(3, uiText("编译成功，仍有警告需要核对。"), log);
    case State::Passed: return cue(4, uiText("当前草稿编译成功，报告中没有错误或警告。"),
                                   uiText("仍需检查画面和实际运行效果。"));
    }
}
} // namespace gams
