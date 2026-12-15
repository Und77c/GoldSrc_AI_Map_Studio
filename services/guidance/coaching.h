#pragma once
#include "review.h"
#include <QUuid>
#include <array>

namespace gams::guidance {
// No field values or arbitrary messages. A new value on the same unresolved
// field must not bring back a prompt that the learner just dismissed.
struct CoachTarget {
    Skill skill = Skill::None;
    int entity = -1, peer = -1;
    QUuid room;
    std::array<int, 3> detail{-1, -1, -1};
    bool operator==(const CoachTarget&) const = default;
};

struct Correction {
    Skill skill = Skill::None;
    int entity = -1;
};

class Coaching {
  public:
    enum class View { Hidden, Suggestion, Confirmed };
    View view() const { return dismissed ? View::Hidden : display; }
    bool suppressed() const { return dismissed && display == View::Suggestion; }
    const CoachTarget& target() const { return current; }
    void dismiss() { dismissed = true; }

    void update(CoachTarget next, Correction fixed, const QUuid& room, quint64 revision) {
        if (next.skill != Skill::None) {
            if (current != next || display != View::Suggestion) dismissed = false;
            current = next;
            display = View::Suggestion;
            observed = revision;
            return;
        }
        // A disappearing warning alone is not a successful correction.
        if (display == View::Suggestion && current.entity >= 0 && current.skill == fixed.skill &&
            current.entity == fixed.entity && current.room == room && !room.isNull() &&
            revision > observed && revision - observed == 1) {
            display = View::Confirmed;
            observed = revision;
        } else if (display != View::Confirmed || revision != observed || room != current.room ||
                   fixed.skill != current.skill || fixed.entity != current.entity) {
            *this = {};
        }
    }

  private:
    CoachTarget current;
    View display = View::Hidden;
    quint64 observed{};
    bool dismissed{};
};
} // namespace gams::guidance
