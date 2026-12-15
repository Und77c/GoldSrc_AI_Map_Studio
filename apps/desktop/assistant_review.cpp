#include "assistant_questions.h"
#include "door_lesson.h"
#include "ui_language.h"
#include "user_preferences.h"
#include "services/guidance/learning_record.h"
#include "core/map_core/draft.h"
#include <utility>

namespace gams {
namespace {
using guidance::Skill;
using guidance::LearningRecord;
using Panel = TutorialAnswer::MemoryPanel;
using Room = FirstMapProgress;
constexpr Skill roomSteps[] = {Skill::Room, Skill::Texture, Skill::Spawn,
                               Skill::Lamp, Skill::Brightness, Skill::Compile};
static_assert(std::size(roomSteps) == Room::Count);
struct Card {
    const char* label;
    const char* statement;
    bool correct;
    const char* explanation;
};

Card card(Skill skill) {
    switch (skill) {
    case Skill::Block:
        return {"画第一个方块", "画方块时，虚线预览还需要按 Enter 确认。", true, "虚线框只是预览。Esc 可取消。"};
    case Skill::Bind:
        return {"将固体绑定为滑动门", "选好 func_door 类就完成了绑定。", false, "只选类名还没有完成绑定。"};
    case Skill::Door:
        return {"按钮控制滑动门", "连接时先选按钮，再选门板。", true, "按钮发出信号，门接收信号。"};
    case Skill::Motion:
        return {"F5", "按钮和门连好就能证明门会移动。", false, "单看连线无法确认门会移动，请在 F5 中观察。"};
    case Skill::Room:
        return {"房间", "只用 F5 看一遍房间就能排除泄漏。", false, "用 F5 检查内部空间。是否泄漏还需查看编译结果。"};
    case Skill::Texture:
        return {"贴图", "左键取样不会改变墙面的纹理。", true, "请选择与原面不同的纹理。左键取样不算贴图。"};
    case Skill::Spawn:
        return {"出生点", "出生点只要在房间内，就不用检查站立空间。", false, "检查出生点坐标，移到房间内，给玩家留出站立空间。"};
    case Skill::Lamp:
        return {"放灯", "修改点光源的 origin 可以移动灯。", true, "选中点实体后按 Alt+Enter，修改 origin 坐标。"};
    case Skill::Brightness:
        return {"亮度", "本课的 _light 第四个数表示亮度。", true, "本课用红、绿、蓝、亮度四个数，例如 255 240 200 150。"};
    case Skill::Compile:
        return {"编译", "修改草稿后，之前编译成功就代表当前版本通过。", false, "修正后重新编译，再核对当前草稿的结果。"};
    case Skill::None: break;
    }
    return {"", "", false, ""};
}

Skill topic(const QuestionContext& state) {
    switch (LessonCourse(state.course)) {
    case LessonCourse::Block: return Skill::Block;
    case LessonCourse::Bind: return Skill::Bind;
    case LessonCourse::Door: return state.chatProgress == 4 ? Skill::Motion : Skill::Door;
    case LessonCourse::Light: return Skill::Lamp;
    case LessonCourse::Room: return Skill::Room;
    case LessonCourse::Texture: return Skill::Texture;
    case LessonCourse::Brightness: return Skill::Brightness;
    case LessonCourse::Compile: return Skill::Compile;
    case LessonCourse::FirstMap:
        if (state.room) {
            const auto step = state.room->displayed();
            if (step != Room::Count) return roomSteps[step];
            for (int i = Room::Count - 1; i >= 0; --i)
                if (state.room->wants(Room::Step(i))) return roomSteps[i];
        }
        return Skill::Room;
    }
    return Skill::None;
}
void recordPractice(LearningRecord& record, Skill active, const QuestionContext& c) {
    if (c.course == int(LessonCourse::FirstMap) && c.room && c.draft &&
        c.room->document == c.draft->documentId() && c.room->revision == c.draft->revision()) {
        for (int i = 0; i < Room::Count; ++i) {
            const auto step = Room::Step(i);
            if (!c.room->wants(step) || !c.room->done[i]) continue;
            bool unresolved = false;
            for (const auto& issue : c.room->issues)
                if (issue.step == step) { unresolved = true; break; }
            if (!unresolved) record.observe(roomSteps[i], Skill::None, true);
        }
    }
    record.observe(active, c.difficulty, c.stageReady);
}

// Open the current user's profile for each change. Never write back an old
// window's snapshot after another window has cleared or updated the record.
struct LocalHistory {
    static constexpr auto key = "assistant/learning/v1";
    QSettings prefs = userPreferences::store();
    std::optional<LearningRecord> record;
    bool invalid{};

    LocalHistory() {
        prefs.setFallbacksEnabled(false);
        if (prefs.contains(key)) {
            record = LearningRecord::decode(prefs.value(key).toByteArray());
            invalid = !record;
        }
    }
    bool save() {
        if (record) {
            const auto data = record->encode();
            if (prefs.value(key).toByteArray() != data) prefs.setValue(key, data);
        } else prefs.remove(key);
        prefs.sync();
        return prefs.status() == QSettings::NoError;
    }
};

void describeHistory(const LearningRecord& record, TutorialAnswer& a) {
    QStringList lines{uiText("学习记忆已开启，仅保存在本机。")};
    if (record.recent() != Skill::None)
        lines << uiText("最近练习") + " · " + uiText(card(record.recent()).label);
    const auto list = [&](LearningRecord::Flag flag, const QString& heading) {
        QStringList names;
        for (auto skill : LearningRecord::topics)
            if (record.has(skill, flag)) names << uiText(card(skill).label);
        if (!names.isEmpty()) lines << heading + " · " + names.join(" / ");
        return names.size();
    };
    list(LearningRecord::Practiced, uiText("实操曾通过"));
    list(LearningRecord::Difficult, uiText("曾经卡住"));
    const auto passed = list(LearningRecord::Passed, uiText("答对的主题"));
    const auto retry = list(LearningRecord::Retry, uiText("待复习的错题"));
    lines << uiText("自测答对 %1，待复习 %2。").arg(passed).arg(retry);
    a.facts = lines.join('\n');
    a.guidance = uiText("历史结果不计入当前草稿进度。清空对话会保留学习记忆。");
    const auto next = record.suggest(Skill::None);
    if (next != Skill::None) {
        a.guidance += "\n" + uiText("建议复习") + " · " + uiText(card(next).label);
        a.offerQuiz = !retry;
    }
    a.memoryPanel = retry ? Panel::Retry : Panel::Enabled;
}
} // namespace

void AssistantQuestions::observePractice(const QuestionContext& state, bool changedDocument) {
    if (changedDocument || (chatProgress >= 0 && state.chatProgress < 0)) {
        practiceBook = {};
        visited.clear();
        currentSkill = questionSkill = Skill::None;
    }
    if (state.chatProgress < 0 || state.walking || state.paused || !state.draft ||
        state.course < 0 || state.course > int(LessonCourse::FirstMap)) return;
    const auto active = LessonCourse(state.course);
    if (!visited.contains(active)) visited.append(active);
    const auto previous = currentSkill;
    currentSkill = topic(state);
    practiceBook.observe(currentSkill, state.difficulty);
    // Avoid accessing settings during ordinary viewport and selection refreshes.
    if (previous == currentSkill && state.difficulty == difficulty && state.stageReady == stageReady &&
        chatProgress == state.chatProgress && !paused && !walking) return;
    LocalHistory saved;
    if (saved.record) {
        recordPractice(*saved.record, currentSkill, state);
        memoryWriteFailed = !saved.save();
    }
}

bool AssistantQuestions::handleReview(const QString& text, TutorialAnswer& answer) {
    // Only the very next turn may answer this card. Context changes also clear it.
    const auto pending = std::exchange(questionSkill, Skill::None);
    const auto matches = [&](const char* label) { return text == label || text == uiText(label).toLower(); };
    const bool pace = matches("提示节奏") || text == "为什么提前提示" || text == "为什么这样提示";
    const bool summary = matches("练习总结") || text == "本次总结" || text == "我练了什么" ||
                         text == "我的薄弱点" || text == "我哪里容易错";
    const bool recommend = matches("推荐下一课") || text == "下一课学什么" || text == "接下来学什么";
    const bool quiz = matches("开始自测") || text == "复习一下" || text == "考考我" || text == "再练一题";
    const bool yes = matches("判断为对") || text == "对";
    const bool no = matches("判断为错") || text == "错";
    const bool show = matches("学习记忆") || text == "我上次学到哪了" || text == "学习记录" ||
                      text == "我上次学了什么" || text == "我掌握了什么" || text == "我的错题";
    const bool enable = matches("开启学习记忆");
    const bool erase = matches("清除学习记忆") || text == "关闭学习记忆";
    const bool confirming = !turns.isEmpty() && turns.constLast().answer.memoryPanel == Panel::Confirm;
    const bool confirm = confirming && matches("确认清除");
    const bool keep = confirming && matches("保留记录");
    const bool retry = matches("复习错题") || text == "再考我错过的题";
    const bool response = pending != Skill::None && (yes || no);
    if (!pace && !summary && !recommend && !quiz && !response && !show && !enable &&
        !erase && !confirm && !keep && !retry) return false;
    // Review commands are handled before handleGoal. They must retire a
    // previous preview too, or its Start button acts on an unrelated turn.
    proposal.reset();
    LocalHistory saved;
    auto& record = saved.record;
    if (show || enable || erase || confirm || keep || (retry && !record)) {
        if (confirm) {
            record.reset();
            memoryWriteFailed = !saved.save();
            if (!memoryWriteFailed) {
                turns.removeIf([](const Turn& t) {
                    return t.answer.memoryPanel != Panel::None || t.answer.reviewResult;
                });
                practiceBook = {};
                practiceBook.observe(currentSkill, Skill::None);
                answer.facts = uiText("已清除学习记录并关闭学习记忆。");
            }
        } else if (erase && (record || saved.invalid)) {
            answer.memoryPanel = Panel::Confirm;
            answer.facts = uiText("清除本机学习记录并关闭学习记忆？此操作无法撤销。");
        } else if (saved.invalid) {
            answer.memoryPanel = Panel::Enabled;
            answer.facts = uiText("学习记录无法读取。可清除后重新开启。");
        } else {
            if (enable && !record) {
                record.emplace();
                if (chatProgress >= 0 && !paused && !walking)
                    recordPractice(*record, currentSkill, capture());
                memoryWriteFailed = !saved.save();
            }
            if (record && !memoryWriteFailed) describeHistory(*record, answer);
            else if (!record) {
                answer.memoryPanel = Panel::Disabled;
                answer.facts = uiText("学习记忆未开启。");
                answer.guidance = uiText("开启后，仅在本机记录练习主题、实操通过情况、卡点和自测结果。不保存地图或聊天内容。");
            }
        }
        if (memoryWriteFailed) answer.guidance = uiText("无法保存学习记录，请检查本机设置。");
        return true;
    }
    const bool active = chatProgress >= 0 && currentSkill != Skill::None;
    if (!active && !(record && (quiz || retry || response))) {
        answer.facts = uiText("先从「选课」开始跟练。");
        return true;
    }
    if (walking || paused) {
        answer.facts = walking ? uiText("退出漫游后继续跟练。") : uiText("已暂停跟练");
        return true;
    }
    if (pace) {
        const auto state = capture();
        const auto label = mode == GuidanceMode::Brief ? uiText("简短提示") :
                           mode == GuidanceMode::Detailed ? uiText("详细指导") : uiText("自动指导");
        answer.facts = uiText("提示节奏") + " · " + label;
        const auto report = state.readPace ? state.readPace() : QString{};
        if (report.isEmpty()) {
            answer.guidance = uiText("自动调整仅用于房间练习中的出生点、灯的位置和亮度。");
            return true;
        }
        answer.facts += "\n\n" + report;
        answer.guidance = uiText("自动指导时，常规提示在 45 秒内改两次仍有同样问题时展开。基本检查始终保留。");
        if (mode != GuidanceMode::Automatic)
            answer.guidance.prepend(uiText("当前使用你选的提示方式。输入「自动指导」可恢复自动调整。") + "\n");
        return true;
    }
    // A summary or quiz can display saved results without memory controls.
    // Clear those turns too, while keeping unrelated map questions.
    answer.reviewResult = true;
    const auto suggest = [&] {
        return record ? record->suggest(currentSkill) : practiceBook.suggest(currentSkill);
    };
    if (quiz || retry) {
        questionSkill = retry ? record->retry() : suggest();
        if (retry && questionSkill == Skill::None) {
            answer.facts = uiText("没有待复习的错题。");
            return true;
        }
        if (questionSkill == Skill::None) questionSkill = active ? currentSkill : record->recent();
        if (questionSkill == Skill::None) {
            answer.facts = uiText("先从「选课」开始跟练。");
            return true;
        }
        const auto test = card(questionSkill);
        answer.facts = uiText("判断题") + " · " + uiText(test.label) + "\n" + uiText(test.statement);
        return true;
    }
    if (response) {
        const auto test = card(pending);
        const bool correct = yes == test.correct;
        if (active) practiceBook.answer(pending, correct);
        if (record) {
            record->answer(pending, correct);
            memoryWriteFailed = !saved.save();
        }
        answer.facts = uiText(correct ? "答对了" : "再想一想") + " · " + uiText(test.label);
        answer.guidance = uiText(test.correct ? "判断为对" : "判断为错") + "\n" + uiText(test.explanation);
        if (memoryWriteFailed) answer.guidance += "\n" + uiText("无法保存学习记录，请检查本机设置。");
        answer.offerQuiz = suggest() != Skill::None;
        return true;
    }

    const auto state = capture();
    QStringList facts;
    if (summary) {
        QStringList titles;
        for (auto id : visited) titles << uiText(lessonInfo(id).title.toUtf8().constData());
        facts << uiText("本次练过") + " · " + titles.join(" / ");
    }
    facts << state.lesson.section('\n',0,0) + "  " + QString::number(state.chatProgress) + "/" +
             QString::number(state.progressMaximum);
    if (state.repairStage >= 0 || !state.stageReady)
        facts << state.lesson.section('\n',1);
    if (summary) {
        QStringList past;
        for (auto skill : practiceBook.difficulties()) past << uiText(card(skill).label);
        facts << (past.isEmpty() ? uiText("尚未发现重复卡点") : uiText("曾经卡住") + " · " + past.join(" / "));
        facts << uiText("自测按主题统计，已答对 %1，待复习 %2。").arg(practiceBook.correctCount()).arg(practiceBook.retryCount());
    }
    answer.facts = facts.join('\n');
    if (state.repairStage >= 0) answer.guidance = uiText("修正后继续当前阶段。");
    else if (!state.stageReady) answer.guidance = uiText("先完成当前步骤。");
    else if (!state.nextCourse.isEmpty()) answer.guidance = uiText("建议下一课") + " · " + state.nextCourse;
    else answer.guidance = uiText("本次练习已完成，可以复习。");
    const auto suggested = suggest();
    if (suggested != Skill::None) answer.guidance += "\n" + uiText("建议复习") + " · " + uiText(card(suggested).label);
    answer.offerQuiz = !record || suggested != Skill::None;
    if (!answer.offerQuiz) answer.guidance += "\n" + uiText("已答对所有已练主题。仍可主动重做当前题。");
    return true;
}
} // namespace gams
