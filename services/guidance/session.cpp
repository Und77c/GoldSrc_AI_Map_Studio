#include "session.h"
#include <algorithm>

namespace gams::guidance {
void Session::append(Action action, Outcome result, quint64 before, const QString& code, FaceKey face) {
    if (history.size() >= 20) history.removeFirst();
    history.append(Event{++sequence, before, last.revision, action, result,
                         last.first >= 0 ? last.first : last.selected, last.second, code.left(64),
                         last.solid, face, std::chrono::steady_clock::now()});
}

int Session::matchingAttempts() const {
    if (history.isEmpty()) return 0;
    const auto& attempt = history.last();
    const bool pair = attempt.action == Action::Pair;
    const bool preview = attempt.action == Action::Preview && attempt.result == Outcome::Cancelled;
    if (!pair && !preview && attempt.result != Outcome::Failed &&
        !(attempt.action == Action::Paint && attempt.result == Outcome::Unchanged)) return 0;
    int count = 1;
    for (auto it = history.crbegin() + 1; it != history.crend(); ++it) {
        if (attempt.at - it->at > std::chrono::seconds(45) || it->after != attempt.after) break;
        if (it->action == Action::View ||
            (preview && it->action == Action::Preview && it->result == Outcome::Observed)) continue;
        // A new pair may start with a clear and picking the same source. A third
        // object is a different attempt even if the learner later returns here.
        if (pair && it->action == Action::Select) {
            const bool cleared = it->subject < 0 && it->peer < 0;
            const bool sameSource = it->subject == attempt.subject && (it->peer < 0 || it->peer == attempt.peer);
            if (cleared || sameSource) continue;
        }
        if (it->action != attempt.action || it->result != attempt.result ||
            it->errorCode != attempt.errorCode) break;
        if (attempt.action == Action::Paint) {
            if (it->face != attempt.face) break;
        } else if (it->subject != attempt.subject || it->peer != attempt.peer ||
                   (!pair && it->solid != attempt.solid)) break;
        ++count;
    }
    return count;
}

void Session::trackIssue(size_t key, size_t value, Clock::time_point now) {
    trackPlacement(Skill::None, -1, key, value, now);
}

void Session::trackPlacement(Skill skill, int entity, size_t key, size_t value, Clock::time_point now) {
    if (!issue.active || issue.key != key || issue.skill != skill || issue.entity != entity) {
        // A changed cause (e.g. outside -> blocked) interrupts the timed run,
        // but does not make this a first-try correction of the same field.
        const bool same = issue.active && entity >= 0 && issue.skill == skill && issue.entity == entity;
        const bool struggled = same && issue.struggled;
        issue = {key, value, last.revision, true};
        issue.skill = skill;
        issue.entity = entity;
        issue.retried = same;
        issue.struggled = struggled;
        return;
    }
    if (issue.revision == last.revision) return;
    issue.revision = last.revision;
    if (issue.value == value) return;
    issue.value = value;
    const auto mode = pace(skill);
    const auto& start = mode == Pace::Later ? issue.earlier : issue.changed;
    issue.repeated = mode == Pace::Earlier || (start && now - *start <= std::chrono::seconds(45));
    // One early prompt by itself must not keep the learner in early mode.
    issue.struggled |= issue.repeated && issue.changed && now - *issue.changed <= std::chrono::seconds(45);
    issue.retried = true;
    issue.earlier = issue.changed;
    issue.changed = now;
}

void Session::confirmPlacement(Skill skill, int entity, size_t value) {
    if (!issue.active || issue.skill != skill || entity < 0 || issue.entity != entity ||
        last.revision != issue.revision + 1 || issue.value == value ||
        (skill != Skill::Spawn && skill != Skill::Lamp && skill != Skill::Brightness)) return;
    if (issue.repeated) corrected = {skill, entity};
    auto& practice = practiceBySkill[skill];
    if (issue.struggled) {
        practice = {Pace::Earlier, -1};
    } else if (issue.retried) {
        practice = {};
    } else {
        if (practice.previousDirect >= 0 && practice.previousDirect != entity)
            practice.pace = Pace::Later;
        else if (practice.pace == Pace::Earlier)
            practice.pace = Pace::Normal;
        practice.previousDirect = entity;
    }
    clearIssue();
}

void Session::observe(const Frame& frame, const QString& reason, bool clearingAfterEdit) {
    if (history.isEmpty() || last.document != frame.document || last.window != frame.window) {
        *this = {};
        last = frame;
        append(Action::Start, Outcome::Observed, frame.revision);
        return;
    }
    if (frame == last) return;
    const auto old = last;
    corrected = {};
    last = frame;
    if (old.revision != frame.revision && (reason == "undo" || reason == "redo")) resetPractice();
    else {
        const bool sameTarget = issue.active && issue.entity >= 0 &&
            ((clearingAfterEdit && frame.selected < 0 && old.selected == issue.entity) ||
             (old.selected < 0 && frame.selected == issue.entity));
        if (old.walking != frame.walking || old.tool != frame.tool ||
            (old.selected != frame.selected && !sameTarget)) clearIssue();
    }
    if (old.revision != frame.revision) {
        const auto kind = reason == "undo" ? Action::Undo : reason == "redo" ? Action::Redo : Action::Edit;
        append(kind, Outcome::Applied, old.revision);
    } else if (old.tool != frame.tool || old.primitive != frame.primitive || old.walking != frame.walking ||
               old.materialRevision != frame.materialRevision ||
               old.brushClass != frame.brushClass || old.pointClass != frame.pointClass) {
        append(Action::Tool, Outcome::Observed, old.revision);
    } else if (old.preview != frame.preview) {
        append(Action::Preview, frame.preview ? Outcome::Observed : Outcome::Cancelled, old.revision);
    } else if (frame.first >= 0 && frame.second >= 0 &&
               (frame.first != old.first || frame.second != old.second)) {
        append(Action::Pair, Outcome::Observed, old.revision);
    } else if (frame.view != old.view && frame.selected == old.selected && frame.solid == old.solid &&
               frame.first == old.first && frame.second == old.second &&
               frame.brushes == old.brushes && frame.points == old.points) {
        append(Action::View, Outcome::Observed, old.revision);
    } else {
        append(Action::Select, Outcome::Observed, old.revision);
    }
}

bool Session::finish(const Frame& frame, Action action, quint64 before, const QString& errorCode, FaceKey face) {
    if (history.isEmpty() || frame != last || before > last.revision || last.revision - before > 1)
        return false;
    if (before != last.revision) {
        // A selection refresh can follow an edit. Never relabel undo/redo or a prior command.
        const auto change = std::find_if(history.crbegin(), history.crend(), [](const Event& event) {
            return event.before != event.after;
        });
        if (change == history.crend() || change->action != Action::Edit ||
            change->before != before || !errorCode.isEmpty()) return false;
    }
    const auto result = errorCode == "brush.cancelled" ? Outcome::Cancelled :
                        !errorCode.isEmpty() ? Outcome::Failed :
                        before == last.revision ? Outcome::Unchanged : Outcome::Applied;
    append(action, result, before, errorCode, face);
    return true;
}

namespace {
LinkCheck inspect(const MapDraft& d, DoorConnection pair) {
    LinkCheck out;
    if (!pair.validFor(d)) return out;
    auto fields = [&](int id, const QString& key) {
        QStringList values;
        for (const auto& p : d.document().entities().at(d.rowOfEntity(id)).pairs)
            if (d.display(p.key) == key) values << d.display(p.value);
        return values;
    };
    if (fields(pair.source, "classname") != QStringList{"func_button"} ||
        fields(pair.door, "classname") != QStringList{"func_door"}) return out;
    const auto targets = fields(pair.source, "target");
    const auto names = fields(pair.door, "targetname");
    out.target = targets.value(0);
    out.name = names.value(0);
    if (d.document().region() != MapRegion::Known) out.state = LinkState::Unknown;
    else if (targets.size() > 1) out.state = LinkState::DuplicateTarget;
    else if (names.size() > 1) out.state = LinkState::DuplicateName;
    else if (out.target.startsWith('!') || out.name.startsWith('!')) out.state = LinkState::Dynamic;
    else if (out.name.trimmed().isEmpty()) out.state = LinkState::Pending;
    else {
        // The editor's read-only plan checks uniqueness and exact matching without writing fields.
        const auto plan = pair.plan(d, d.revision());
        if (!plan) out.state = LinkState::Ambiguous;
        else out.state = plan.value().changes.isEmpty() ? LinkState::Connected : LinkState::Pending;
    }
    return out;
}
} // namespace

LinkCheck Session::check(const MapDraft& draft, DoorConnection pair) {
    if (checkedDocument != draft.documentId() || checkedRevision != draft.revision() ||
        checkedPair.source != pair.source || checkedPair.door != pair.door) {
        const bool undo = cached.state == LinkState::Connected && checkedDocument == draft.documentId() &&
                          checkedRevision + 1 == draft.revision() && draft.revisionReason() == "undo" &&
                          checkedPair.source == pair.source && checkedPair.door == pair.door;
        checkedDocument = draft.documentId();
        checkedRevision = draft.revision();
        checkedPair = pair;
        cached = inspect(draft, pair);
        cached.undone = undo && cached.state == LinkState::Pending;
    }
    return cached;
}
} // namespace gams::guidance
