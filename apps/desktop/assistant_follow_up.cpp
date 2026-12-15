#include "assistant_questions.h"
#include "door_lesson.h"
#include "ui_language.h"
#include <QRegularExpression>

namespace gams {
namespace {
bool hasRoom(const QuestionContext& c) {
    return c.room && c.draft && !c.room->roomId.isNull() && c.room->document == c.draft->documentId() &&
           c.room->revision == c.draft->revision() && c.room->done[FirstMapProgress::Room];
}

QString typeOf(const MapDraft& draft, int id) {
    if (id < 0 || draft.rowOfEntity(id) < 0) return {};
    return draft.firstValue(id, "classname").toLower();
}
} // namespace

AssistantQuestions::Focus AssistantQuestions::lessonFocus(const QuestionContext& c) {
    if (!c.draft || c.walking || c.paused || c.lesson.isEmpty()) return {};
    Focus out;
    out.topic = Topic::Step;
    out.revision = c.draft->revision();
    if (hasRoom(c)) {
        if (const auto* issue = c.room->current()) {
            out.topic = Topic::Issue;
            out.entity = issue->id;
            out.type = typeOf(*c.draft, out.entity);
            out.room = c.room->roomId;
        }
    }
    return out;
}

void AssistantQuestions::remember(const QuestionContext& c, const TutorialAnswer& a) {
    discussed = {};
    if (!c.draft || c.walking || c.paused || a.topic == Topic::None) return;
    if (a.topic == Topic::Step) {
        discussed = lessonFocus(c);
        return;
    }
    if (a.topic != Topic::Build && a.topic != Topic::Map && a.topic != Topic::MapFaults) {
        if (c.multiple || c.selected < 0) return;
        const auto type = typeOf(*c.draft, c.selected);
        if (type.isEmpty() || type.size() > 128 || a.field.size() > 128 ||
            (!a.subject.isEmpty() && type != a.subject)) return;
        discussed.entity = c.selected;
        discussed.type = type;
        discussed.field = a.field;
    }
    discussed.topic = a.topic;
    discussed.revision = c.draft->revision();
}

bool AssistantQuestions::clarify(const QuestionContext& c, TutorialAnswer& answer, const QString& field) const {
    answer.guidance = uiText("请指明要复查的对象或字段，或先问一次「检查所选」。");
    if (discussed.topic != Topic::Field || !c.draft || c.multiple || c.selected == discussed.entity ||
        typeOf(*c.draft, discussed.entity) != discussed.type || typeOf(*c.draft, c.selected) != discussed.type)
        return true;
    const auto pending = turns.isEmpty() ? QString{} : turns.constLast().answer.choiceField;
    answer.choiceField = field.isEmpty() ? pending : field;
    if (answer.choiceField.isEmpty()) answer.choiceField = discussed.field;
    answer.guidance = uiText("请指明要查哪个对象的 %1。").arg(answer.choiceField);
    answer.facts = uiText("刚才的对象") + " · " + discussed.type + " #" + QString::number(discussed.entity)
        + "\n" + uiText("当前选中") + " · " + discussed.type + " #" + QString::number(c.selected);
    return true;
}

bool AssistantQuestions::fieldDialogue(const QString& question, TutorialAnswer& answer) {
    auto text = question.simplified().toLower();
    static const QRegularExpression punctuation(R"([，,。！!？?\s])");
    text.remove(punctuation);
    const auto buttonText = [&](const char* title) { return uiText(title).toLower().remove(punctuation); };
    if (text == buttonText("看刚才的")) text = "看刚才的";
    else if (text == buttonText("看选中的")) text = "看选中的";
    else if (text == buttonText("对比一下")) text = "对比一下";

    // Require a complete field request. Do not strip a negation and execute its remainder.
    static const QRegularExpression negative(
        R"(^(?:先|暂时)?(?:不要|别|不用|不是问|无需|不想)(?:对比|比较|看|问|查|它的|这个|刚才|选中))"
        R"(.*(?:一下|刚才的|选中的|坐标|位置|亮度|速度|字段|值|origin|_light|speed|targetname|target)(?:了|吧)?$)");
    if (negative.match(text).hasMatch()) {
        answer.guidance = uiText("未读取字段。");
        return true;
    }
    static const QRegularExpression query(
        R"(^(?:请|麻烦|能|可以|我想)?(?:帮我)?(?:换成)?(?:看看|看一下|看|查一下|查查)?(?:那)?)"
        R"((?:(?<pair>(?:这两个|跟选中的|和选中的)?(?:比|对比|比较)一下)|)"
        R"((?<old>(?:刚才|刚刚|之前)(?:那盏灯|那个实体|那个|的)|上一盏灯)|)"
        R"((?<selected>现在选的|选中的|当前这个|这盏灯|这个实体)|(?<it>它))?的?)"
        R"((?<key>位置|坐标|亮度|门速|速度|origin|_light|speed|targetname|target)?(?:现在)?(?:的?值|的?值是多少|是多少)?(?:呢|呀|啊|吧|吗)?$)");
    const auto m = query.match(text);
    if (!m.hasMatch()) return false;
    const bool pair = !m.captured("pair").isEmpty();
    const bool old = !m.captured("old").isEmpty();
    const bool current = !m.captured("selected").isEmpty();
    auto key = m.captured("key");
    if (!pair && key.isEmpty() && !current) {
        if (!old && m.captured("it").isEmpty()) return false;
        if (discussed.topic != Topic::Field && !text.contains("盏灯") && text != "看刚才的") return false;
    }
    // A bare key or a general entity question belongs to the normal question router.
    if (key == text && !key.isEmpty() && key.front().unicode() < 128) return false;
    if (key.isEmpty() && current && discussed.topic != Topic::Field && text != "看选中的") return false;
    auto c = capture();
    if (c.walking || c.paused) {
        answer.facts = c.walking ? uiText("退出漫游后继续跟练。") : uiText("已暂停跟练");
        return true;
    }
    if (!c.draft) return clarify(c, answer);
    const auto& draft = *c.draft;
    const bool known = discussed.topic == Topic::Field;
    const bool asksLamp = text.contains("盏灯") || key == "亮度";
    const bool asksDoor = key == "门速" || key == "速度";
    if (key == "位置" || key == "坐标") key = "origin";
    if (key == "亮度") key = "_light";
    if (key == "门速" || key == "速度") key = "speed";
    if (key.isEmpty() && known) {
        const auto pending = turns.isEmpty() ? QString{} : turns.constLast().answer.choiceField;
        key = pending.isEmpty() ? discussed.field : pending;
    }
    if (key.isEmpty() || ((pair || old) && !known)) return clarify(c, answer);
    const bool usePrevious = old || pair || (known && !current);
    const int id = usePrevious ? discussed.entity : c.selected;
    const auto type = typeOf(draft, id);
    if (usePrevious && type != discussed.type) {
        answer.facts = uiText("上次的对象已删除或类型已改变，请重新选择。");
        return true;
    }
    if (type.isEmpty() || type.size() > 128 || (!usePrevious && c.multiple)) return clarify(c, answer);
    if ((asksLamp && type != "light") || (asksDoor && type != "func_door")) {
        answer.guidance = uiText("请指明要复查的对象或字段，或先问一次「检查所选」。");
        return true;
    }
    if (pair && (c.multiple || c.selected == id || typeOf(draft, c.selected) != type)) {
        answer.guidance = uiText("请指明要复查的字段，并单选另一个同类型对象进行对比。");
        return true;
    }
    if (usePrevious && !old && !pair && !discussed.explicitTarget && (c.multiple || c.selected != id))
        return clarify(c, answer, key);

    const int selectedId = c.selected;
    c.multiple = false;
    c.selection.clear();
    c.linkHint.clear();
    c.previousField = key;
    const auto read = [&](int target) {
        c.selected = target;
        auto result = answerQuestion(uiText("这个字段从哪里来？"), c, type);
        result.facts.prepend(type + " #" + QString::number(target) + " · r" + QString::number(draft.revision()) + "\n");
        return result;
    };
    answer = read(id);
    remember(c, answer);
    discussed.explicitTarget = !pair && id != selectedId;
    if (pair) {
        const auto other = read(selectedId);
        answer.facts = uiText("刚才的对象") + " · " + answer.facts + "\n\n" +
                       uiText("当前选中") + " · " + other.facts;
        answer.source = answer.source.section('\n',0,0) + "\n" + other.source;
        answer.choiceField = key;
    }
    return true;
}

bool AssistantQuestions::followUp(const QString& question, QuestionContext c, TutorialAnswer& answer) {
    // Only complete requests may inherit an implicit object. Explicit commands,
    // names, negative requests and unrelated questions follow the normal router.
    auto text = question.simplified();
    static const QRegularExpression punctuation(R"([，,。！!？?\s])");
    text.remove(punctuation);
    static const QRegularExpression oldObject(
        R"(^(?:刚才|刚刚|之前|上次|前面|上一轮)(?:说的|提到的|问的|的)?(?:那个问题|那个对象|那个实体|那个字段|那个|那一项|那一处|它)?)");
    const bool recheck = text == uiText("复查刚才的问题").remove(punctuation) || text == "复查刚才的问题";
    const bool explicitOld = recheck || oldObject.match(text).hasMatch();
    text.remove(oldObject);
    static const QRegularExpression value(
        R"(^(?:那|它|这个字段|这个值|它的|那个字段)?(?:现在|目前)?的?(?:值是多少|是多少|值呢|填了什么|是什么值|改成什么了|的值|值是什么|写的什么|是多少了)(?:啊|呢|呀)?$)");
    static const QRegularExpression source(
        R"(^(?:那|它|这个|这个值|这个字段|它的)?是?(?:哪里来的|哪来的|从哪来的|从哪里来的|从哪里来|从哪来|默认值是多少|默认是多少|默认值呢|默认值吗|来自哪里|谁定义的)$)");
    static const QRegularExpression retry(
        R"(^(?:请|麻烦|能|可以)?(?:帮我)?(?:再帮我(?:看看|瞅一眼|查一下)|再查一次|再检查一下|重新检查|再看看|再检查一次|再看一下|再核对一下|复查一下|再查一下|再看一次)(?:吗|吧)?$)");
    static const QRegularExpression status(
        R"(^(?:那|它|这个|这样|这次|这回)?(?:现在)?(?:还有啥(?:问题|毛病)|算?过了[吗么]|(?:为什么|怎么)?(?:还是|还|又)?(?:不行|不对|没过|有问题|没通过|有错)[吗么]?|(?:好|行|对|可以|通过|修好|改对)了[吗么]|怎么样了|呢)$)");
    static const QRegularExpression changed(
        R"(^我?(?:改好了|改过了|改完了|已经改了|改了|修好了|弄好了|挪好了|调好了|做完了|撤销了|重做了)(?:现在|那)?)");
    static const QRegularExpression nextStep(R"(^(?:下一步(?:怎么做)?|下一步咋做|(?:接着|接下来|然后)(?:呢|怎么做|咋办|怎么办)?)$)");
    const bool fieldSource = source.match(text).hasMatch();
    const bool fieldValue = value.match(text).hasMatch();
    const bool edited = changed.match(text).hasMatch();
    text.remove(changed);
    const bool asksNext = edited && nextStep.match(text).hasMatch();
    const bool asksAgain = recheck || retry.match(text).hasMatch() || status.match(text).hasMatch() || asksNext ||
                           ((explicitOld || edited) && text.isEmpty());
    if (!asksAgain && !fieldSource && !fieldValue) return false;
    if (c.paused || c.walking) {
        answer.facts = c.walking ? uiText("退出漫游后继续跟练。") : uiText("已暂停跟练");
        return true;
    }
    auto focus = discussed;
    if (!explicitOld && focus.continuingLesson && !c.lesson.isEmpty()) focus = lessonFocus(c);
    if (!explicitOld && asksNext && !c.lesson.isEmpty() && focus.topic != Topic::Issue)
        focus = lessonFocus(c);
    if ((!explicitOld || recheck) && focus.topic == Topic::None && !fieldValue && !fieldSource)
        focus = lessonFocus(c);
    if (fieldSource && !explicitOld && focus.topic == Topic::None &&
        question.trimmed() == uiText("这个字段从哪里来？")) return false;
    if (!c.draft || focus.topic == Topic::None) return clarify(c, answer);
    if ((fieldValue || fieldSource) && focus.topic != Topic::Field) return clarify(c, answer);
    if (focus.topic == Topic::Map || focus.topic == Topic::MapFaults) {
        if (focus.draftOnly) c.buildEvidence = nullptr;
        answer = focus.topic == Topic::Map ? mapOverview(c) : diagnoseFaults(c, true);
        discussed.revision = c.draft->revision();
        return true;
    }
    if (focus.topic == Topic::Build) {
        answer = answerQuestion("上次编译报错", c);
        discussed.revision = c.draft->revision();
        return true;
    }
    if (focus.topic == Topic::Step) {
        answer = answerQuestion("下一步", c);
        answer.guidance = c.helpText();
        discussed = lessonFocus(c);
        return true;
    }

    const auto& draft = *c.draft;
    if (!explicitOld && !focus.explicitTarget && focus.topic != Topic::Issue &&
        (c.multiple || c.selected != focus.entity))
        return clarify(c, answer);
    if (typeOf(draft, focus.entity) != focus.type || focus.type.isEmpty()) {
        answer.facts = uiText("上次的对象已删除或类型已改变，请重新选择。");
        return true;
    }
    // Work on a local copy. Re-reading a previously discussed object must not
    // move the actual selection, show an unrelated pair, or touch the map.
    c.selected = focus.entity;
    c.multiple = false;
    c.selection.clear();
    c.linkHint.clear();
    if (focus.topic == Topic::Field) {
        c.previousField = focus.field;
        answer = answerQuestion(uiText("这个字段从哪里来？"), c, focus.type);
        if (asksAgain && !fieldValue && !fieldSource) {
            const bool door = (focus.type == "func_button" && focus.field == "target") ||
                              (focus.type == "func_door" && focus.field == "targetname");
            const auto check = answerQuestion(door ? "门为什么打不开" : "检查所选", c);
            if (!check.facts.isEmpty()) answer.facts += "\n" + check.facts;
            if (!check.guidance.isEmpty()) answer.guidance = check.guidance + "\n" + answer.guidance;
            if (!check.source.isEmpty()) answer.source += "\n" + check.source;
        }
    } else if (focus.topic == Topic::Chain || focus.topic == Topic::Inputs || focus.topic == Topic::Outputs ||
               focus.topic == Topic::Faults) {
        answer = focus.topic == Topic::Faults ? diagnoseFaults(c, false) : triggerChain(c, focus.topic);
        focus.explicitTarget |= explicitOld;
        focus.revision = draft.revision();
        discussed = focus;
        return true;
    } else if (focus.topic == Topic::Door) {
        answer = answerQuestion("门为什么打不开", c);
    } else if (focus.topic == Topic::Issue) {
        if (!hasRoom(c) || focus.room != c.room->roomId) {
            answer.guidance = uiText("练习房间已改变，无法复查原问题。请先核对当前房间。");
            return true;
        }
        const FirstMapProgress::Placement* pending = nullptr;
        for (const auto& issue : c.room->issues)
            if (issue.id == focus.entity) { pending = &issue; break; }
        // After showing the next step, unqualified questions refer to it.
        // An explicit "刚才那个" can still recheck the original ID after an undo.
        focus.continuingLesson = !pending;
        if (pending) {
            answer.facts = pending->cause(draft);
            answer.guidance = pending->step == FirstMapProgress::Brightness
                ? uiText("按 Alt+Enter 查看点光源的 _light。")
                : uiText("选中点实体后按 Alt+Enter，修改 origin 坐标。");
            if (pending == c.room->current()) {
                answer.facts = c.lesson;
                answer.guidance = c.helpText();
            }
        } else {
            answer.facts = uiText("这次检查没有再发现该对象的原问题。") + "\n\n" + c.lesson;
        }
    } else {
        answer = answerQuestion("检查所选", c);
    }
    auto identity = focus.type + " #" + QString::number(focus.entity) + " · r" + QString::number(draft.revision());
    if (draft.revision() == focus.revision) identity += " · " + uiText("草稿版本未变");
    answer.facts.prepend(identity + "\n");
    focus.explicitTarget |= explicitOld;
    discussed = focus;
    discussed.revision = draft.revision();
    return true;
}
} // namespace gams
