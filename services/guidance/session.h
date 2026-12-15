#pragma once
#include "core/map_core/entity_link.h"
#include "review.h"
#include "coaching.h"
#include <QHash>
#include <chrono>
#include <optional>

namespace gams::guidance {
// Identifiers are local to one lesson. No paths, user input or map contents in the event log.
struct Frame {
    QUuid document, window;
    quint64 revision{};
    quint64 materialRevision{};
    int view = -1, tool = -1, selected = -1, solid = -1;
    int brushClass = -1, primitive = -1, pointClass = -1;
    qsizetype brushes{}, points{};
    int first = -1, second = -1;
    bool canLink{}, canBind{}, preview{}, walking{};
    bool operator==(const Frame&) const = default;
};
enum class Action { Start, View, Select, Tool, Preview, Edit, Create, Bind, Link, Undo, Redo, Pair, Paint };
enum class Outcome { Observed, Applied, Unchanged, Failed, Cancelled };
struct Event {
    quint64 sequence, before, after;
    Action action;
    Outcome result;
    int subject, peer;
    QString errorCode;
    int solid;
    FaceKey face;
    std::chrono::steady_clock::time_point at;
};
enum class LinkState { Invalid, Unknown, DuplicateTarget, DuplicateName, Dynamic, Ambiguous, Pending, Connected };
struct LinkCheck {
    LinkState state = LinkState::Invalid;
    QString target, name;
    bool undone{};
};

class Session {
  public:
    void observe(const Frame& frame, const QString& revisionReason = {}, bool clearingAfterEdit = false);
    bool finish(const Frame& frame, Action action, quint64 before, const QString& errorCode = {},
                FaceKey face = {-1,-1,-1});
    bool repeated() const { return matchingAttempts() >= 2; }
    int matchingAttempts() const;
    // Hash the identity and the relevant field separately. Never keep a copy of draft text.
    using Clock = std::chrono::steady_clock;
    void trackIssue(size_t key, size_t value, Clock::time_point now = Clock::now());
    void trackPlacement(Skill skill, int entity, size_t key, size_t value, Clock::time_point now = Clock::now());
    // Call only after a positive, per-object check in the next draft revision.
    void confirmPlacement(Skill skill, int entity, size_t value);
    enum class Pace { Earlier, Normal, Later };
    Pace pace(Skill skill) const { return practiceBySkill.value(skill).pace; }
    void resetPractice() { practiceBySkill.clear(); clearIssue(); corrected = {}; }
    Correction correction() const { return corrected; }
    bool trackingIssue(size_t key) const {
        return issue.active && issue.key == key && issue.revision == last.revision;
    }
    void clearIssue() { issue = {}; }
    bool persistentIssue() const { return issue.repeated; }
    const QList<Event>& events() const { return history; }
    const Frame& current() const { return last; }
    LinkCheck check(const MapDraft& draft, DoorConnection pair);

  private:
    void append(Action action, Outcome result, quint64 before, const QString& code = {},
                FaceKey face = {-1,-1,-1});
    struct Practice {
        Pace pace = Pace::Normal;
        int previousDirect = -1;
    };
    QHash<Skill, Practice> practiceBySkill;
    struct {
        size_t key{}, value{};
        quint64 revision{};
        bool active{}, repeated{};
        std::optional<Clock::time_point> changed, earlier;
        Skill skill = Skill::None;
        int entity = -1;
        bool struggled{}, retried{};
    } issue;
    Frame last;
    Correction corrected;
    quint64 sequence{};
    QList<Event> history;
    QUuid checkedDocument;
    quint64 checkedRevision{};
    DoorConnection checkedPair{-1, -1};
    LinkCheck cached;
};
} // namespace gams::guidance
