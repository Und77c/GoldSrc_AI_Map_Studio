#include "assistant_questions.h"
#include "core/map_core/draft.h"
#include "ui_language.h"
#include <QRegularExpression>

namespace gams {
namespace {
using Topic = TutorialAnswer::Topic;
enum class Object { Current, Previous, Implicit };
struct Request {
    Topic topic = Topic::None;
    Object object = Object::Current;
    bool draftOnly{};
};

QString compact(QString q) {
    static const QRegularExpression punctuation(R"([，,。！!？?\s])");
    return q.toLower().remove(punctuation);
}

// Parse at most two read-only clauses. A rejected scope must never reach
// the broad F9 keyword fallback, even if the replacement is unclear.
enum class Decision { Unrelated, Decline, Clarify, Select };
struct ScopeRequest {
    Decision decision = Decision::Unrelated;
    Request request;
};

ScopeRequest scopeRequest(QString text, bool choosing) {
    if (!choosing && !text.contains("别") && !text.contains("不") && !text.contains("无需")) return {};
    static const QRegularExpression spaces(R"(\s+)");
    text = text.toLower().remove(spaces);
    // Keep punctuation until after the trailing refusal ("全图先别查，…")
    // so it cannot be mistaken for the start of the next clause.
    static const QRegularExpression clause(
        R"(^(?:也|但|然后)?(?:麻烦你?|请)?(?:这次|这回)?(?:先|暂时)?(?:我问的|我说的)?)"
        R"((?<no>不是|不要|别|不用|不想|无需|不(?=查|看|检查|分析))?(?:再|先)?(?:只|就|改成|改|是|我(?:问的是|问|说的是|想)|想)?)"
        R"((?:帮我|给我)?(?:查看|查查|查|看看|看|检查|分析|给)?(?:一下)?)"
        R"((?:(?<map>整张地图|这张地图|整张图|这张图|整图|全图)|)"
        R"((?<entity>当前选中(?:的实体|的)?|选中(?:的实体|实体|的)|所选(?:实体)?|这个实体|当前实体)|)"
        R"((?<build>(?:刚才|刚刚|上回|上次|上一次|这次|这回|最近(?:一次)?)?的?(?:编[译绎]|f9)(?:的?(?:结果|日志|报错|错误|记录|警告|诊断))?)|)"
        R"((?:它的)?(?:(?<chain>上下游|触发[链连]|触法链|触发关系)|(?<in>上[游由]|谁触发它|谁控制它|谁给它发信号|它听谁的)|(?<out>下[游由]|它触发谁|它控制谁))))"
        R"((?:做个体检|体检|就行)?(?<post>也?(?:先|暂时)?(?:别|不用|不要|不)(?:看|查|分析|检查)(?=了?[啊呀吧呢]*[，,；;。！？!?]|了?[啊呀吧呢]*$))?)"
        R"(了?[啊呀吧呢]*[，,；;。！？!?]*)");
    Topic denied = Topic::None, wanted = Topic::None;
    int clauses = 0;
    for (; clauses < 2 && !text.isEmpty(); ++clauses) {
        const auto m = clause.match(text);
        if (!m.hasMatch()) break;
        const auto topic = m.hasCaptured("map") ? Topic::MapFaults :
                           m.hasCaptured("entity") ? Topic::Faults :
                           m.hasCaptured("build") ? Topic::Build :
                           m.hasCaptured("chain") ? Topic::Chain :
                           m.hasCaptured("in") ? Topic::Inputs : Topic::Outputs;
        if (m.hasCaptured("no") || m.hasCaptured("post")) denied = topic;
        else wanted = topic;
        text.remove(0, m.capturedLength());
    }
    if (denied == Topic::None && !(choosing && clauses == 1 && text.isEmpty())) return {};
    if (!text.isEmpty() || denied == wanted ||
        (wanted == Topic::Chain && (denied == Topic::Inputs || denied == Topic::Outputs)))
        return {Decision::Clarify, {Topic::None, Object::Current, denied == Topic::Build}};
    if (wanted == Topic::None) return {Decision::Decline};
    const bool signal = wanted == Topic::Inputs || wanted == Topic::Outputs || wanted == Topic::Chain;
    return {Decision::Select, {wanted, signal ? Object::Implicit : Object::Current,
                               denied == Topic::Build && wanted == Topic::MapFaults}};
}

// Match only complete, read-only questions. Never feed corrected text to the
// lesson controls, field reader, name lookup or transcript.
Request interpret(QString q) {
    static const QRegularExpression preface(
        R"(^(?:请问|请|麻烦你?|能不能|能否|可以)?(?:帮我|帮忙|给我)?(?:瞅瞅|瞧瞧|瞧一下|看看|看一下|看|数数|查查|查一下|检查一下|理一下|理理|捋捋|捋一下)?)");
    static const QRegularExpression ending(R"([啊呀吧吗呢嘛]+$)");
    const bool inspection = q.contains("检查") || q.contains("查查");
    q.remove(preface).remove(ending);
    q.replace("按扭","按钮").replace("触法链","触发链").replace("触发连","触发链")
     .replace("上由","上游").replace("下由","下游").replace("编绎","编译");
    static const QRegularExpression mapFaults(
        R"(^给?(?:整图|全图|整张图|这张图|这图|地图|这张地图|整张地图)(?:做个体检|体检|查错|哪里不对劲|有啥毛病|有啥问题|有什么问题|咋了)$)");
    static const QRegularExpression overview(
        R"(^(?:整图|全图|这张图|整张图|这图|地图|图|这张地图|整张地图)(?:概况|里?都?有(?:些?什么|啥|多少实体))$)");
    static const QRegularExpression build(
        R"(^(?:刚才|刚刚|上回|上次)(?:编译|f9)(?:咋样了|怎么样了?|咋了|(?:过|成|成功)了?没|过了|成了|有啥问题)?$)");
    if (overview.match(q).hasMatch()) return {Topic::Map};
    if (build.match(q).hasMatch()) return {Topic::Build};
    if (mapFaults.match(q).hasMatch() || (inspection && (q == "全图" || q == "整图" || q == "整张地图")))
        return {Topic::MapFaults};
    if (inspection && q == "选中的") return {Topic::Faults};
    static const QRegularExpression subject(
        R"(^那?给?(?:(?<old>刚才那个|刚刚那个|之前那个)|(?<now>选中这个|选中的|这个实体|这个按钮|这扇门|这条|这个|这东西|这玩意儿?)|它)?的?)");
    const auto who = subject.match(q);
    const auto object = who.hasCaptured("old") ? Object::Previous :
                        who.hasCaptured("now") ? Object::Current : Object::Implicit;
    const auto rest = q.mid(who.capturedEnd());
    static const QRegularExpression symptom(R"(^(?:哪里坏了|哪里不对劲|有啥毛病|有啥问题|有什么问题|咋了|做个体检)$)");
    if (who.capturedLength() && symptom.match(rest).hasMatch()) return {Topic::Faults, object};
    if (rest == "触发链" || rest == "触发关系" || rest == "上下游") return {Topic::Chain, object};
    static const QRegularExpression output(R"(^(?:下游|连到哪[里儿]?了?|控制谁|连着谁|把?信号发给了?谁|会?触发谁)$)");
    static const QRegularExpression input(R"(^(?:上游|听谁的|信号是?从哪[里儿]?来的?|谁给它发信号|谁在?(?:控制|连着)它)$)");
    static const QRegularExpression controller(R"(^谁在?控制(?:这个按钮|这扇门|这个实体)$)");
    if (output.match(rest).hasMatch() || q == "它会触发什么") return {Topic::Outputs, object};
    if (input.match(rest).hasMatch() || q == "谁触发了它") return {Topic::Inputs, object};
    if (controller.match(q).hasMatch()) return {Topic::Inputs};
    return {};
}
} // namespace

bool AssistantQuestions::handleConversation(const QString& question, TutorialAnswer& answer) {
    const auto q = compact(question);
    const auto* last = turns.isEmpty() ? nullptr : &turns.constLast().answer;
    const auto label = [&](const char* title) { return q == compact(uiText(title)); };
    const bool choosing = last && last->chooseScope;
    const auto change = scopeRequest(question, choosing);
    if (change.decision == Decision::Decline) {
        discussed = {};
        answer.guidance = uiText("未执行检查。");
        return true;
    }
    static const QRegularExpression vague(
        R"(^(?:(?:请|麻烦你?|能不能|可以)?(?:帮我|帮忙)?(?:看看|瞅瞅|瞧瞧|瞧一下|查一下|检查一下)(?:好吗|可以吗|[吧吗呀啊呢])?|哪里不太对|咋回事|出啥问题了)$)");
    static const QRegularExpression ordinal(R"(^第([一二三四五六七八九十]|[1-9][0-9]?)(?:项|条)(?:呢|怎么修|怎么办|怎么改|什么意思)?$)");
    const auto rank = ordinal.match(q);
    const bool prompt = change.decision == Decision::Clarify || vague.match(q).hasMatch();
    Request request;
    if (change.decision == Decision::Select)
        request = change.request;
    else if (choosing && (label("选中实体") || q == "就看这一个"))
        request = {Topic::Faults};
    else if (choosing && label("整张地图"))
        request = {Topic::MapFaults};
    else if (choosing && label("上次编译"))
        request = {Topic::Build};
    else if (last && last->choiceTopic != Topic::None && (label("看刚才的") || q == "刚才那个"))
        request = {last->choiceTopic, Object::Previous};
    else if (last && last->choiceTopic != Topic::None && (label("看选中的") || q == "选中的"))
        request = {last->choiceTopic};
    else if (!prompt && !rank.hasMatch()) {
        // Keep the existing overview shortcut and its Chinese aliases intact.
        if (isMapOverviewQuestion(question.toLower())) return false;
        request = interpret(q);
        if (request.topic == Topic::None) return false;
    }
    auto c = capture();
    if (c.paused || c.walking) {
        answer.guidance = c.walking ? uiText("退出漫游后继续跟练。") : uiText("已暂停跟练");
        return true;
    }
    if (prompt) {
        if (change.decision == Decision::Clarify) {
            discussed = {};
            discussed.draftOnly = change.request.draftOnly;
        }
        answer.chooseScope = true;
        answer.guidance = uiText("你想检查哪一项？请选择范围，也可以直接输入。");
        return true;
    }
    int item = 0;
    if (rank.hasMatch()) {
        if (!last || (last->topic != Topic::Faults && last->topic != Topic::MapFaults) ||
            last->topic != discussed.topic || !c.draft || discussed.revision != c.draft->revision()) {
            answer.guidance = uiText("请先重新排查故障，再按新列表的编号提问。");
            return true;
        }
        item = rank.captured(1).toInt();
        if (!item) item = int(QStringLiteral("一二三四五六七八九十").indexOf(rank.captured(1))) + 1;
        request = {last->topic, last->topic == Topic::Faults ? Object::Previous : Object::Current,
                   discussed.draftOnly};
    }
    const int previous = discussed.entity;
    const bool changed = c.multiple || c.selected != previous;
    const bool usePrevious = request.object == Object::Previous ||
                             (request.object == Object::Implicit && previous >= 0);
    if (usePrevious) {
        if (!c.draft || previous < 0 || discussed.type.isEmpty()) return clarify(c, answer);
        const auto type = [&](int id) {
            return id < 0 || c.draft->rowOfEntity(id) < 0 ? QString{} : c.draft->firstValue(id, "classname").toLower();
        };
        if (type(previous) != discussed.type) {
            answer.guidance = uiText("上次的对象已删除或类型已改变，请重新选择。");
            return true;
        }
        if (changed && request.object == Object::Implicit && !discussed.explicitTarget) {
            const auto current = type(c.selected);
            if (c.multiple || current.isEmpty() || current.size() > 128) return clarify(c, answer);
            answer.choiceTopic = request.topic;
            answer.facts = uiText("刚才的对象") + " · " + discussed.type + " #" + QString::number(previous)
                         + "\n" + uiText("当前选中") + " · " + current + " #" + QString::number(c.selected);
            answer.guidance = uiText("你指的是刚才的对象，还是当前选中的对象？");
            return true;
        }
        c.selected = previous;
        c.multiple = false;
        c.selection.clear();
        c.linkHint.clear();
    }
    if (choosing && discussed.draftOnly && request.topic == Topic::MapFaults)
        request.draftOnly = true;
    if (request.draftOnly) c.buildEvidence = nullptr;
    switch (request.topic) {
    case Topic::Map: answer = mapOverview(c); break;
    case Topic::Build: answer = answerQuestion("上次编译报错", c); break;
    case Topic::MapFaults:
    case Topic::Faults: answer = diagnoseFaults(c, request.topic == Topic::MapFaults, item); break;
    case Topic::Inputs:
    case Topic::Outputs:
    case Topic::Chain: answer = triggerChain(c, request.topic); break;
    default: return false;
    }
    remember(c, answer);
    discussed.draftOnly = request.draftOnly;
    discussed.explicitTarget = usePrevious && changed;
    return true;
}
} // namespace gams
