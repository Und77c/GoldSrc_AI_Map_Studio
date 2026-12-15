#pragma once
#include <QList>

namespace gams::guidance {
// Keep only distinct topics. A quiz answer is never evidence of a map edit.
enum class Skill { None, Block, Bind, Door, Motion, Room, Texture, Spawn, Lamp, Brightness, Compile };

class ReviewBook {
  public:
    void observe(Skill current, Skill difficulty) {
        if (current != Skill::None && !covered.contains(current)) covered.append(current);
        if (difficulty == Skill::None || (!difficult.isEmpty() && difficult.first() == difficulty)) return;
        difficult.removeOne(difficulty);
        difficult.prepend(difficulty);
    }

    Skill suggest(Skill current) const {
        if (!retry.isEmpty()) return retry.first();
        for (auto skill : difficult)
            if (!passed.contains(skill)) return skill;
        if (current != Skill::None && !passed.contains(current)) return current;
        for (auto skill : covered)
            if (!passed.contains(skill)) return skill;
        return Skill::None;
    }

    void answer(Skill skill, bool correct) {
        if (skill == Skill::None) return;
        passed.removeOne(skill);
        retry.removeOne(skill);
        if (correct) passed.append(skill);
        else retry.append(skill);
    }

    const QList<Skill>& difficulties() const { return difficult; }
    qsizetype correctCount() const { return passed.size(); }
    qsizetype retryCount() const { return retry.size(); }

  private:
    QList<Skill> covered, difficult, passed, retry;
};
} // namespace gams::guidance
