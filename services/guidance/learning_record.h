#pragma once
#include "review.h"
#include <QByteArray>
#include <array>
#include <optional>

namespace gams::guidance {
// Fixed v1 slots, independent of the enum's numeric values. No free text,
// timestamps, document identifiers or event log can enter this record.
class LearningRecord {
  public:
    static constexpr std::array topics{Skill::Block, Skill::Bind, Skill::Door, Skill::Motion,
        Skill::Room, Skill::Texture, Skill::Spawn, Skill::Lamp, Skill::Brightness, Skill::Compile};
    enum Flag { Seen = 1, Practiced = 2, Difficult = 4, Passed = 8, Retry = 16 };

    void observe(Skill current, Skill obstacle, bool ready) {
        if (const auto i = slot(current)) {
            last = i;
            flags[i] |= Seen;
            if (ready) flags[i] |= Practiced;
        }
        if (const auto i = slot(obstacle)) flags[i] |= Seen | Difficult;
    }
    void answer(Skill skill, bool correct) {
        if (const auto i = slot(skill)) {
            flags[i] &= ~(Passed | Retry);
            flags[i] |= Seen | (correct ? Passed : Retry);
        }
    }
    Skill recent() const { return last ? topics[last - 1] : Skill::None; }
    bool has(Skill skill, Flag flag) const { return flags[slot(skill)] & flag; }
    Skill retry() const {
        for (auto skill : topics)
            if (has(skill, Retry)) return skill;
        return Skill::None;
    }
    Skill suggest(Skill current) const {
        if (const auto missed = retry(); missed != Skill::None) return missed;
        for (auto skill : topics)
            if (has(skill, Difficult) && !has(skill, Passed)) return skill;
        if (current != Skill::None && !has(current, Passed)) return current;
        if (last && !has(recent(), Passed)) return recent();
        for (auto skill : topics)
            if (has(skill, Seen) && !has(skill, Passed)) return skill;
        return Skill::None;
    }

    QByteArray encode() const {
        QByteArray data("1");
        data.append(char(last));
        for (size_t i = 1; i < flags.size(); ++i) data.append(char(flags[i]));
        return data;
    }
    static std::optional<LearningRecord> decode(const QByteArray& data) {
        if (data.size() != qsizetype(topics.size() + 2) || data.front() != '1') return {};
        LearningRecord out;
        out.last = quint8(data.at(1));
        if (out.last > topics.size()) return {};
        for (size_t i = 1; i < out.flags.size(); ++i) {
            const auto value = quint8(data.at(i + 1));
            if ((value & ~(Seen | Practiced | Difficult | Passed | Retry)) ||
                (value && !(value & Seen)) || ((value & Passed) && (value & Retry))) return {};
            out.flags[i] = value;
        }
        if (out.last && !out.has(out.recent(), Seen)) return {};
        return out;
    }

  private:
    static quint8 slot(Skill skill) {
        for (quint8 i = 0; i < topics.size(); ++i)
            if (topics[i] == skill) return i + 1;
        return 0;
    }
    quint8 last{};
    std::array<quint8, topics.size() + 1> flags{};
};
} // namespace gams::guidance
