#include "assistant_questions.h"
#include "door_lesson.h"
#include "ui_language.h"
#include "services/tutorials/reading.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <algorithm>

namespace gams {
namespace {
using Room = FirstMapProgress;
using Course = LessonCourse;

bool any(const QString& text, std::initializer_list<const char*> words) {
    for (const auto* word : words)
        if (text.contains(QString::fromUtf8(word))) return true;
    return false;
}

QString overview() {
    return uiText("试试这些目标") + "\n" +
           uiText("我想做个有出生点和灯的房间") + "\n" +
           uiText("我想让按钮控制滑动门") + "\n" +
           uiText("我想给墙换纹理") + "\n" +
           uiText("我想调亮一盏灯") + "\n" +
           uiText("我想做个有出生点和灯的房间，然后让按钮控制滑动门，最后完整编译");
}

QString outline(const MappingGoal& goal) {
    const auto title = goal.roomSteps ? uiText("房间任务") : uiText(lessonInfo(goal.course).title.toUtf8().constData());
    QStringList lines{title};
    int index = 0;
    for (const auto& step : goal.steps()) lines << QString::number(++index) + ". " + step;
    return lines.join('\n');
}

// This is an allow-list of tasks supported by the existing lesson evaluators.
// Unknown combinations are never reduced silently to a single course.
std::optional<MappingGoal> parseGoal(QString text) {
    if (MappingGoal::unsupportedFeature(text)) return {};
    const bool room = any(text, {"房间", "空心", "屋子", "小屋", "练习室", "房子"});
    if (room) {
        static const QRegularExpression omit(R"((?:不用|不要|无需|不需要|先不|不做|不加|不)(?:做|加|放|进行)?(?:编译|贴图|贴纹理|出生点|灯光|灯|亮度))");
        text.remove(omit);
    }
    if (any(text, {"不", "别", "取消", "停止", "撤销", "结束", "失败", "错误", "报错", "不了", "没", "无法"})) return {};
    const bool button = any(text, {"按钮", "按扭", "开关", "func_button"});
    const bool door = any(text, {"门", "func_door"});
    const bool paint = any(text, {"贴图", "纹理", "材质"});
    const bool spawn = any(text, {"出生", "重生", "复活", "玩家起点", "info_player_start"});
    const bool brightness = any(text, {"亮度", "调亮", "调暗", "照亮", "光照", "照明", "明亮", "有光", "_light"});
    const bool lamp = brightness || any(text, {"灯", "点光源", "light"});
    const bool compile = any(text, {"编译", "f9"});
    // A conjunction followed by another action must not silently grant
    // just one of those actions. Room checklists and ordered plans have
    // separate parsers. "按钮和门" is a pair, not two independent tasks.
    static const QRegularExpression extraAction(
        R"((?:和|与|并且?|同时|还要|还想|以及|外加|顺便|也要|、)(?:再|给|在|用|让|做|建|搭|画|造|放|加|增|添|装|改|更换|换|设|创|编译|贴|绑定))");
    const bool combined = extraAction.match(text).hasMatch();
    if (door || button) {
        if (combined) return {};
        if (room || lamp || spawn || paint || compile || !door) return {};
        if (button) return MappingGoal{Course::Door};
        if (any(text, {"滑动门", "门板", "平移门", "func_door"})) return MappingGoal{Course::Bind};
        return {};
    }
    const bool existing = any(text, {"已有", "现有", "现在的", "原来", "这个房间", "当前房间", "已经",
                                     "给房间", "给小屋", "在房间里", "在屋子里"});
    if (room && !existing) {
        // Never award a "room completed" check for an unrecognised extra feature.
        static const QRegularExpression vocabulary(
            R"((?:我的目标是|我希望|我打算|我需要|目标是|任务是|帮我规划|我想要?|想要?|我要|希望|我|请|自己|先|从零开始|从零|开始)"
            R"(|新建|制作|创建|建造|搭建|建|画|做|搭|造|练习室|房间|小屋|屋子|房子|房|空心|盒子|长方体|方块|掏空)"
            R"(|玩家起点|出生点|出生|重生|复活|玩家|info_player_start|灯光|亮度|照明|明亮|有光照|有光|调亮度|调亮|调暗)"
            R"(|光照|照亮|点光源|灯泡|灯|_?light|纹理|贴图|贴|墙面|墙壁|墙|地板|天花板|材质|完整|编译|f9)"
            R"(|设置|调整|调节|调|换|加|添|放置|放|摆|装|配|进行|一下|最后|接着|然后|之后|后|同时|并且|还要|上|里|内|中)"
            R"(|只要|只|需要|让|并|还|及|再|有|带|能|可以|好|要|的|在|且|和|与|把|给|按|一|个|间|盏|座|张|块|小|新|吧|呀|啊|呢|[，,、。.!！?？\s]))");
        if (!text.remove(vocabulary).isEmpty()) return {};
        unsigned steps = Room::bit(Room::Room);
        if (paint) steps |= Room::bit(Room::Texture);
        if (spawn) steps |= Room::bit(Room::Spawn);
        if (lamp) steps |= Room::bit(Room::Lamp);
        if (brightness) steps |= Room::bit(Room::Brightness);
        if (compile) steps |= Room::bit(Room::Compile);
        return MappingGoal{Course::FirstMap, steps};
    }
    if (combined || spawn || int(paint) + int(lamp) + int(compile) > 1) return {};
    if (paint) return MappingGoal{Course::Texture};
    if (lamp) return MappingGoal{brightness ? Course::Brightness : Course::Light};
    if (compile) return MappingGoal{Course::Compile};
    if (any(text, {"方块", "长方体", "立方体"})) return MappingGoal{Course::Block};
    return {};
}
// Require every independent action to match in full. A keyword inside an
// unsupported stage must not turn the rest into a plausible partial plan.
std::optional<Course> singleStage(QString part) {
    static const QRegularExpression lead(R"(^(?:请)?(?:我想要?|我要|我希望|我打算|我的目标是|想要?|希望|目标是|任务是|帮我规划|我需要)?先?)");
    part.remove(lead);
    struct Pattern { Course course; QRegularExpression action; };
    static const QList<Pattern> actions{
        {Course::Block, QRegularExpression(R"(^(?:画|做|建|创建|新建|搭)(?:一个|个)?(?:方块|长方体|立方体)$)")},
        {Course::Bind, QRegularExpression(R"(^(?:(?:把|将)(?:(?:这个|该)?(?:方块|固体)|它))?(?:做|建|做成|绑定为?|变成)(?:一扇|一个|个)?(?:滑动门|门板|平移门|func_door)$)")},
        {Course::Door, QRegularExpression(R"(^(?:做|让|用|按|加|设置)?(?:一个|个)?(?:按钮|开关|func_button)(?:控制|打开|开|直连|连接)(?:一扇|一个)?(?:滑动门|门|门板|func_door)$)")},
        {Course::Texture, QRegularExpression(R"(^(?:(?:给|为|在)(?:已有|现有|这个)?(?:墙面?|地面|地板|天花板|房间|方块))?(?:贴图|(?:贴|换|更换|贴上|换个)(?:纹理|材质))$)")},
        {Course::Light, QRegularExpression(R"(^(?:(?:给|在)(?:已有|现有|这个)?房间里?)?(?:放置?|添加|加|装)(?:一盏|一个|盏|个)?(?:灯|点光源|light)$)")},
        {Course::Brightness, QRegularExpression(R"(^(?:(?:调亮|调暗)(?:一盏|这盏)?(?:灯|点光源)|(?:调|调节|设置|调整|检查)(?:灯光?|点光源)?(?:的)?(?:亮度|_light))$)")},
        {Course::Compile, QRegularExpression(R"(^(?:按|做|执行|进行|检查|核对)?(?:一次)?(?:完整)?(?:编译|f9)(?:结果)?$)")},
    };
    for (const auto& rule : actions)
        if (rule.action.match(part).hasMatch()) return rule.course;
    return {};
}

bool spawnStage(const QString& part) {
    static const QRegularExpression spawn(
        R"(^先?(?:放置?|设置|加|添加|摆)?(?:一个|个)?(?:出生点|玩家起点|重生点|info_player_start)$)");
    return spawn.match(part).hasMatch();
}

std::optional<Course> namedStage(const QString& part, bool hasDoor = false) {
    if (part == "贴图" || part == "纹理" || part == "材质") return Course::Texture;
    if (part == "灯" || part == "点光源") return Course::Light;
    if (part == "亮度") return Course::Brightness;
    if (part == "门板" || part == "滑动门") return Course::Bind;
    if (part == "方块") return Course::Block;
    static const QRegularExpression pronoun(R"(^(?:让|用)?(?:按钮|开关)(?:打开|控制)它$)");
    if (hasDoor && pronoun.match(part).hasMatch()) return Course::Door;
    return singleStage(part);
}

// Edit a copy of a preview. The room checklist has a fixed internal order,
// while standalone courses can be moved relative to one another.
struct PlanEdit {
    unsigned room;
    QList<Course> stages;
    unsigned removed{};
    QString problem;

    explicit PlanEdit(const MappingGoal& goal) : room(goal.roomSteps), stages{goal.course} {
        stages.append(goal.following);
    }

    std::optional<Course> reference(const QString& name) const {
        static const QRegularExpression ordinal(R"(^第([1-5一二三四五])个?阶段$)");
        const auto match = ordinal.match(name);
        int index = -1;
        if (match.hasMatch()) {
            const auto number = match.captured(1);
            index = number.toInt() - 1;
            if (index < 0) index = int(QStringLiteral("一二三四五").indexOf(number));
        } else if (name == "最后一个阶段" || name == "最后阶段") {
            index = int(stages.size()) - 1;
        } else return namedStage(name);
        // Only the outer stages are numbered this way. Never detach a
        // room's checklist from its evaluator.
        if (stages.size() < 2 || index < 0 || index >= stages.size() || stages.at(index) == Course::FirstMap)
            return {};
        return stages.at(index);
    }

    bool changeRoom(Room::Step step, bool add) {
        if (!room) return false;
        unsigned bits = Room::bit(step);
        if (!add && !(room & bits)) return (removed & bits) != 0;
        if (add && step == Room::Brightness) bits |= Room::bit(Room::Lamp);
        if (!add && step == Room::Lamp) bits |= Room::bit(Room::Brightness);
        if (add && (removed & bits)) return false;
        if (add) room |= bits;
        else {
            room &= ~bits;
            removed |= bits;
        }
        return true;
    }

    bool change(const QString& part, bool add) {
        // Repeating a checklist label is harmless. An explicit extra object
        // cannot be represented by a single already-checked room item.
        if (spawnStage(part)) {
            if (add && (room & Room::bit(Room::Spawn)) && part.contains("一个")) {
                problem = "房间任务只能核对一个出生点，清单里已经有了。";
                return false;
            }
            return changeRoom(Room::Spawn, add);
        }
        const auto course = add ? namedStage(part, stages.contains(Course::Bind)) : reference(part);
        if (!course) return false;
        if (add && *course == Course::Light && (room & Room::bit(Room::Lamp)) &&
            any(part, {"一盏", "一个"})) {
            problem = "房间任务只能核对一盏灯，清单里已经有了。";
            return false;
        }
        if (room && !stages.contains(*course)) {
            switch (*course) {
            case Course::Light: return changeRoom(Room::Lamp, add);
            case Course::Brightness: return changeRoom(Room::Brightness, add);
            case Course::Texture: return changeRoom(Room::Texture, add);
            case Course::Compile:
                if (stages.size() == 1 || (room & Room::bit(Room::Compile)))
                    return changeRoom(Room::Compile, add);
                break;
            default: break;
            }
        }
        if (!add) return stages.removeOne(*course);
        if (stages.contains(*course)) return false;
        // A final compile belonging to a room becomes the last standalone
        // check as soon as another course follows that room.
        if (room & Room::bit(Room::Compile)) {
            room &= ~Room::bit(Room::Compile);
            stages << Course::Compile;
        }
        const auto end = stages.indexOf(Course::Compile);
        stages.insert(end < 0 ? stages.size() : end, *course);
        return true;
    }

    bool move(const QString& name, const QString& anchor, bool after) {
        const auto from = reference(name), to = reference(anchor);
        if (!from || !to || from == to || !stages.contains(*to) || !stages.removeOne(*from)) return false;
        stages.insert(stages.indexOf(*to) + int(after), *from);
        return true;
    }

    bool apply(QString part) {
        static const QRegularExpression moveStage(
            R"(^把(.+?)(?:放到|放在|移到|挪到)(.+?)(前面|之前|后面|之后)$)");
        static const QRegularExpression replace(R"(^把(.+?)(?:改成|换成)(.+)$)");
        static const QRegularExpression drop(R"(^把(.+?)(?:去掉|删掉|取消|移除)$)");
        static const QRegularExpression omit(R"(^(?:先不|不要|不用|取消|去掉|删掉|移除))");
        static const QRegularExpression extra(R"(^(?:然后|接着|最后|还要|另外)?再?(?:加上|补上|增加)?)");
        if (const auto m = moveStage.match(part); m.hasMatch())
            return move(m.captured(1), m.captured(2), m.captured(3) == "后面" || m.captured(3) == "之后");
        if (const auto m = replace.match(part); m.hasMatch()) {
            const auto before = reference(m.captured(1));
            const auto index = before ? stages.indexOf(*before) : -1;
            if (!change(m.captured(1), false) || !change(m.captured(2), true)) return false;
            const auto after = namedStage(m.captured(2), stages.contains(Course::Bind));
            if (index >= 0 && after && stages.contains(*after) && *after != Course::Compile)
                stages.move(stages.indexOf(*after), index);
            return true;
        }
        static const QRegularExpression adjustLight(
            R"(^(?:把(?:它|这盏灯)调[亮暗](?:一点)?|调(?:一下)?这盏灯的亮度)$)");
        if (adjustLight.match(part).hasMatch()) {
            if (!(room & Room::bit(Room::Lamp)) && !stages.contains(Course::Light)) return false;
            return change("亮度", true);
        }
        const auto dropped = drop.match(part);
        const bool add = !dropped.hasMatch() && !omit.match(part).hasMatch();
        if (dropped.hasMatch()) part = dropped.captured(1);
        else part.remove(add ? extra : omit);
        static const QRegularExpression conjunction("[和、]");
        for (const auto& item : part.split(conjunction))
            if (!change(item, add)) return false;
        return true;
    }

    std::optional<MappingGoal> finish() {
        if (stages.isEmpty() || stages.size() > 5) {
            problem = "请保留一到五个阶段。";
            return {};
        }
        const auto reversed = [&](Course first, Course second) {
            return stages.contains(second) && stages.indexOf(first) > stages.indexOf(second);
        };
        if (stages.contains(Course::Compile) && stages.last() != Course::Compile)
            problem = "请把完整编译放在最后，才能核对所有阶段的结果。";
        else if (reversed(Course::Block, Course::Bind) || reversed(Course::Bind, Course::Door))
            problem = "请先准备门板，再绑定为滑动门，最后连接按钮。";
        else if (reversed(Course::Light, Course::Brightness))
            problem = "请把放灯排在检查亮度之前。";
        if (!problem.isEmpty()) return {};
        return MappingGoal{stages.first(), room, stages.mid(1)};
    }
};

std::optional<MappingGoal> parsePlan(QString text) {
    text.remove(' ');
    static const QRegularExpression heading(R"(^(帮我规划|我的目标是|目标是|任务是)[:：])");
    text.replace(heading, "\\1");
    static const QRegularExpression separator(R"([，,。；;]?(?:然后再?|之后再?|接着|最后再?|再|并(?=调))|[，,。；;])");
    const auto parts = text.split(separator);
    if (parts.size() < 2) return parseGoal(text);
    const auto whole = parseGoal(text);
    // Keep the existing room evaluator for dependencies such as placing the
    // light before reading its brightness, with compilation as the final check.
    // A separately requested block is its own operation, not the room shell.
    const bool blockStage = std::any_of(parts.cbegin(), parts.cend(), [](const QString& part) {
        return singleStage(part) == Course::Block;
    });
    if (whole && whole->roomSteps && !blockStage) {
        const auto initial = parseGoal(parts.first());
        if (initial && initial->roomSteps) {
            bool lamp = initial->roomSteps & Room::bit(Room::Lamp);
            bool spawn = initial->roomSteps & Room::bit(Room::Spawn);
            for (qsizetype i = 1; i < parts.size(); ++i) {
                if (singleStage(parts.at(i)) == Course::Light) {
                    if (lamp) return {};
                    lamp = true;
                }
                if (spawnStage(parts.at(i))) {
                    if (spawn) return {};
                    spawn = true;
                }
            }
        }
        if (whole->roomSteps & Room::bit(Room::Compile)) {
            for (int i=0; i+1<parts.size(); ++i)
                if (any(parts.at(i), {"编译","f9"})) return {};
        }
        return whole;
    }
    auto first = parseGoal(parts.first());
    if (!first || first->course == Course::Compile || (first->roomSteps & Room::bit(Room::Compile))) return {};
    if (!first->roomSteps && singleStage(parts.first()) != first->course) return {};
    for (int i=1; i<parts.size(); ++i) {
        if (first->roomSteps && first->following.isEmpty() && spawnStage(parts.at(i))) {
            if (first->roomSteps & Room::bit(Room::Spawn)) return {};
            first->roomSteps |= Room::bit(Room::Spawn);
            continue;
        }
        const bool afterDoor = (first->following.isEmpty() ? first->course : first->following.last()) == Course::Bind;
        const auto course = afterDoor ? namedStage(parts.at(i), true) : singleStage(parts.at(i));
        if (!course || *course == first->course || first->following.contains(*course) ||
            (*course == Course::Compile && i+1 != parts.size())) return {};
        if (first->roomSteps && first->following.isEmpty()) {
            // A task about the new room must verify the actual wall and interior.
            if (*course == Course::Texture) { first->roomSteps |= Room::bit(Room::Texture); continue; }
            if (*course == Course::Light) {
                if (first->roomSteps & Room::bit(Room::Lamp)) return {};
                first->roomSteps |= Room::bit(Room::Lamp);
                continue;
            }
            if (*course == Course::Brightness) {
                first->roomSteps |= Room::bit(Room::Lamp) | Room::bit(Room::Brightness);
                continue;
            }
        }
        if (first->following.size() >= 4) return {};
        first->following << *course;
    }
    return first;
}
} // namespace

bool MappingGoal::unsupportedFeature(const QString& text) {
    return any(text, {"两间","多间","两个房间","三间","走廊","窗户","斜坡","特定颜色","红色","绿色","蓝色",
                   "旋转", "自动", "双开", "两扇", "多扇", "多个", "两盏", "闪烁", "开关灯",
                   "电梯", "传送", "水池", "天空", "楼梯", "梯子", "触发", "密码", "玻璃", "声音",
                   "音乐", "脚本", "延时", "延迟", "旋钮", "随机", "红光", "蓝光", "绿光",
                   "风扇", "造桥", "建桥", "升降", "func_door_rotating", "双扇"});
}

QString MappingGoal::stageTitle(LessonCourse course, int number, int total) {
    const auto title = course == Course::FirstMap ? uiText("房间任务") :
        uiText(lessonInfo(course).title.toUtf8().constData());
    return QString::number(number) + "/" + QString::number(total) + " · " + title;
}

QStringList MappingGoal::steps() const {
    if (roomSteps) {
        QStringList lines;
        for (int i = 0; i < Room::Count; ++i) {
            const auto step = Room::Step(i);
            if (!(roomSteps & Room::bit(step))) continue;
            switch (step) {
            case Room::Room: lines << uiText("搭建空心房间"); break;
            case Room::Texture: lines << uiText("给墙面贴图"); break;
            case Room::Spawn: lines << uiText("在房间内放置出生点。"); break;
            case Room::Lamp: lines << uiText("在房间内放一盏灯。"); break;
            case Room::Brightness: lines << uiText("检查点光源亮度"); break;
            case Room::Compile: lines << uiText("核对当前草稿的完整编译结果。"); break;
            case Room::Count: break;
            }
        }
        return lines;
    }
    switch (course) {
    case Course::Door:
        return {uiText("准备 func_door 和 func_button。"), uiText("先选按钮，按住 Ctrl 加选门，再按 Ctrl+K 连接。"),
                uiText("用 F5 验证门是否移动。")};
    case Course::Bind:
        return {uiText("单击要当门板的固体。"), uiText("按 Ctrl+T 绑定为 %1。").arg("func_door")};
    case Course::Texture:
        return {uiText("按 Shift+T 选择地图纹理。"), uiText("按 Shift+A 进入面纹理工具。"),
                uiText("在三维视图右键单击目标面。")};
    case Course::Brightness:
        return {uiText("放置点光源"), uiText("按 Alt+Enter 查看点光源的 _light。"),
                uiText("检查点光源亮度")};
    case Course::Light:
        return {uiText("按 Shift+E 切换到点实体工具。"), uiText("单击网格，在空处放一盏灯。")};
    case Course::Compile:
        return {uiText("按 F9 检查编译配置。是否开始编译由你决定。"), uiText("按 Alt+F3 查看编译日志。"),
                uiText("核对当前草稿的完整编译结果。")};
    case Course::Block:
        return {uiText("按 Shift+B 切换到固体工具。"), uiText("在顶视图拖出一个矩形，松开鼠标。"),
                uiText("按 Enter 创建方块。")};
    default: return {};
    }
}

QString MappingGoal::sources() const {
    QStringList ids;
    if (roomSteps) {
        ids << "leak";
        if (roomSteps & Room::bit(Room::Texture)) ids << "wad";
        if (roomSteps & Room::bit(Room::Lamp)) ids << "light";
        if (roomSteps & Room::bit(Room::Compile)) ids << "errors";
    } else ids << lessonInfo(course).article;
    QStringList titles;
    const auto catalog = tutorials::catalog();
    if (roomSteps)
        for (const auto& item : catalog["references"].toArray()) {
            const auto entry = item.toObject();
            if (entry["url"].toString().endsWith("/Tutorial:_In_the_Beginning_Part_1")) {
                titles << entry["site"].toString() + " · " + entry["title"].toString();
                break;
            }
        }
    for (const auto& item : catalog["articles"].toArray()) {
        const auto article = item.toObject();
        if (ids.contains(article["id"].toString()))
            titles << article["site"].toString() + " · " + article["title"].toString();
    }
    for (const auto stage : following) {
        const auto source = MappingGoal{stage}.sources();
        if (!source.isEmpty()) titles << source;
    }
    titles.removeDuplicates();
    return titles.join('\n');
}

void QuestionContext::reviewPlan(DoorLesson& lessonPanel, const QList<LessonCourse>& stages,
                                 const QStringList& titles, int index) {
    if (!draft || index <= 0 || index >= titles.size() || stages.size() != titles.size()) return;
    const auto& review = lessonPanel.reviewStages(*draft,index);
    repairStage = review.first;
    QStringList details, ordered;
    const auto more = [](int count) { return uiText("另有 %1 项，修正后再复查。").arg(count); };
    for (int i = 0; i < index; ++i) {
        const auto& step = review.steps.at(i);
        QStringList status = step.items;
        if (!step.dependency.isEmpty()) status.prepend(step.dependency);
        if (step.count > step.items.size()) status << more(step.count - int(step.items.size()));
        if (status.isEmpty()) status << (stages.at(i) == LessonCourse::Door
            ? uiText("静态直连仍有效。实际运动需用 F5 再确认。")
            : uiText("当前草稿仍符合这一阶段的检查条件。"));
        details << titles.at(i) + "\n" + status.join('\n');
        for (const auto& item : step.items) {
            if (ordered.size() >= DoorLesson::StageFindings::limit) break;
            const auto entry = titles.at(i) + "\n" + item;
            if (ordered.isEmpty()) firstRepair = entry;
            ordered << QString::number(ordered.size()+1) + ". " + entry;
        }
    }
    stageReview = details.join("\n\n");
    if (repairStage < 0) {
        repairPlan = uiText("前序阶段已通过复查。") + "\n\n" + lesson;
        return;
    }
    auto heading = uiText("待修正 %1 项").arg(review.total);
    if (draft->revisionReason() == "undo") heading.prepend(uiText("撤销后") + " · ");
    if (draft->revisionReason() == "redo") heading.prepend(uiText("重做后") + " · ");
    if (review.total > ordered.size()) ordered << more(review.total - int(ordered.size()));
    repairPlan = heading + "\n\n" + ordered.join("\n\n");
    // The later task may be locally complete. Never direct the learner to its
    // controls while the plan is blocked by a prerequisite.
    stageReady = false;
    const auto help = uiText("输入「修正顺序」查看清单，或点「回去修正」返回第一处问题。");
    readHelp = [help] { return help; };
    lesson = titles.at(index) + "\n" + uiText("前面有一步需要复查") + " · " + heading + "\n" +
             firstRepair + "\n\n" + uiText("修正后继续当前阶段。");
    if (review.total > 1) lesson += "\n" + help;
}

bool AssistantQuestions::reviseGoal(QString text, TutorialAnswer& answer) {
    const auto previous = previousProposal;
    previousProposal.reset();
    if ((!proposal && !previous) || paused || walking || !capture().draft) return false;
    static const QRegularExpression spaces(R"(\s+)");
    static const QRegularExpression ending(R"([。！!？?吧呀]+$)");
    text = text.toLower().remove(spaces).remove(ending);
    if (previous && (text == "恢复上一版计划" || text == "撤回刚才的调整")) {
        proposal = previous;
        return handleGoal("查看计划", answer);
    }
    if (!proposal || text == "取消计划") return false;
    if (text == "查看计划" || text == "查看任务" || text == "任务进度") {
        previousProposal = previous;
        return false;
    }
    static const QRegularExpression preface(R"(^(?:请|我还想|我想(?=再(?:加|放|贴|做))|那就))");
    text.remove(preface);
    static const QRegularExpression edit(
        R"(^(?:再(?:加|添|补|放|给墙|做|让|用|检查亮度|调|贴|装|画|把|完整编译|编译)|补上|加上|增加|添加|还要|另外|然后|接着|最后|)"
        R"(去掉|删掉|移除|取消(?:贴图|编译|放灯|出生点)|不要(?:检查亮度|编译|贴图|放灯|出生点|灯)|先不(?:编译|贴图|放灯)|不用(?:编译|贴图|放灯)|)"
        R"(把.+(?:改成|换成|放到|放在|移到|挪到|删掉|去掉|取消|移除)|把(?:它|这盏灯)调[亮暗]|调(?:一下)?这盏灯的亮度))");
    if (!edit.match(text).hasMatch()) return false;
    previousProposal = proposal;
    PlanEdit plan(*proposal);
    proposal.reset();
    static const QRegularExpression keepRest(R"([，,]?(?:其他|其余)(?:都|保持)?不变$)");
    static const QRegularExpression split(R"([，,；;])");
    text.remove(keepRest);
    if (text.endsWith("了")) text.chop(1);
    const auto parts = text.split(split);
    // A second numbered edit could refer to either the old or new order.
    if (parts.size() <= 5 && (parts.size() == 1 || !text.contains("阶段")) &&
        std::all_of(parts.cbegin(), parts.cend(), [&](const QString& part) {
            return plan.apply(part);
        }))
        proposal = plan.finish();
    if (!proposal) {
        answer.guidance = plan.problem.isEmpty() ? QStringLiteral("没法完整核对这次调整，请拆开要求。") : plan.problem;
        answer.guidance += "\n未开始任务。输入「恢复上一版计划」可以找回刚才的预览。";
        return true;
    }
    return handleGoal("查看计划", answer);
}

bool AssistantQuestions::handleGoal(const QString& text, TutorialAnswer& answer) {
    auto pending = proposal;
    proposal.reset();
    if (text == "能做哪些任务" || text == "任务示例" || text == "任务列表" ||
        text == uiText("能做哪些任务？").toLower().remove(QRegularExpression("[?？]$"))) {
        answer.guidance = overview();
        return true;
    }
    const bool show = text == "查看任务" || text == "任务进度" || text == "查看计划";
    if (text == "开始任务" || text == "按计划开始" || text == uiText("开始任务").toLower()) {
        if (!pending || walking || paused || !capture().draft) {
            answer.guidance = uiText("当前没有可开始的计划。请重新描述目标。");
            return true;
        }
        startGoal(*pending);
        sync();
        answer.facts = lesson;
        return true;
    }
    if (text == "取消计划" || text == uiText("取消计划").toLower()) {
        answer.facts = uiText("已关闭任务预览。") + (chatProgress >= 0 ? "\n" + lesson : QString());
        return true;
    }
    static const QRegularExpression sequence(
        R"(^(?:我?(?:修好了|改好了|改完了)[，,]?)?(?:(?:应该|现在|我该)?先(?:改|修|检查)哪一步|还有哪(?:几|些)步(?:骤)?没过|还剩几处|还有吗|为什么不能进入下一阶段|为什么不能下一阶段|按什么顺序修正)$)");
    const bool order = text == uiText("修正顺序").toLower() || text == "修正顺序" ||
                       (chatProgress >= 0 && sequence.match(text).hasMatch() && !capture().stageList.isEmpty());
    const bool repairing = text == uiText("回去修正").toLower() || text == "回去修正" ||
                        text == "返回出错阶段" || text == "回去修复";
    if (order || repairing || text == uiText("复查前面步骤").toLower() || text == "复查前面步骤" ||
        text == "复查前面阶段" || text == "检查之前的步骤" || text == "前面的步骤还对吗") {
        const auto state = capture();
        if (walking || paused) answer.facts = walking ? uiText("退出漫游后继续跟练。") : uiText("已暂停跟练");
        else if (state.stageReview.isEmpty()) answer.guidance = uiText("还没有可复查的前序阶段。");
        else if (order) {
            answer.facts = state.repairPlan.isEmpty() ? state.stageReview : state.repairPlan;
            if (state.repairStage >= 0) answer.guidance = uiText("修正后继续当前阶段。");
        } else if (repairing && state.repairStage >= 0) {
            controlCourse(LessonControl::Repair);
            sync();
            answer.facts = lesson;
            answer.guidance = state.firstRepair.isEmpty()
                ? state.stageReview.section("\n\n",state.repairStage,state.repairStage) : state.firstRepair;
        } else answer.facts = state.stageReview;
        return true;
    }
    if (text == "下一阶段" || text == "开始下一阶段" || text == "下一项任务") {
        if (capture().stageList.isEmpty()) {
            answer.guidance = uiText("当前没有分阶段任务。");
            return true;
        }
        if (!nextCourse.isEmpty() && !paused && !walking) controlCourse(LessonControl::Next);
        sync();
        answer.facts = lesson;
        return true;
    }
    if (show && !pending) {
        if (chatProgress >= 0) {
            answer.facts = lesson;
            answer.guidance = capture().stageList;
        }
        else answer.guidance = overview();
        return true;
    }
    if (!show) {
        auto intent = text;
        static const QRegularExpression design(R"(^请?帮我设计)");
        intent.replace(design, "帮我规划");
        for (const auto* example : {"我想做个有出生点和灯的房间", "我想让按钮控制滑动门",
                                    "我想给墙换纹理", "我想调亮一盏灯",
                                    "我想做个有出生点和灯的房间，然后让按钮控制滑动门，最后完整编译"}) {
            if (text == uiText(example).toLower()) intent = QString::fromUtf8(example);
        }
        static const QRegularExpression request(R"(^(?:请)?(?:我想要?|我要|我希望|我打算|我的目标是|想要?|希望|目标是|任务是|帮我规划|我需要|让玩家|做一个|做一间|搭一个|建一间|做个|让按钮))");
        if (!request.match(intent).hasMatch() || intent.startsWith("我想学") ||
            any(intent, {"教我","教教我","带我","为什么","怎么办","怎么回事","哪里错","出错","没反应","打不开",
                       "知道","了解","解释","含义","意思","什么是","怎么用","怎么查","查看","检查所选","日志","有什么区别"}))
            return false;
        if (!any(intent, {"房间","房子","小屋","屋子","空心","练习室","出生","重生","复活","门","灯","点光源",
                        "纹理","贴图","材质","编译","方块","长方体","立方体","func_","light","f9"})) return false;
        if (paused || walking || !capture().draft) {
            answer.facts = walking ? uiText("退出漫游后继续跟练。") : paused ? uiText("已暂停跟练") :
                           uiText("当前没有可检查的草稿。");
            return true;
        }
        pending = parsePlan(intent);
    }
    if (!pending) {
        answer.guidance = uiText("暂时无法完整核对这个目标。请拆成单独的任务。") + "\n" + overview();
        return true;
    }
    proposal = pending;
    QString preview = outline(*pending);
    if (!pending->following.isEmpty()) {
        const int count = 1 + int(pending->following.size());
        preview = "1/" + QString::number(count) + " · " + preview;
        int number = 1;
        for (const auto stage : pending->following)
            preview += "\n\n" + QString::number(++number) + "/" + QString::number(count) + " · " + outline({stage});
        preview += "\n" + uiText("会复查已通过的阶段。通过后点击箭头继续。");
    }
    answer.guidance = uiText("任务预览") + " · " + preview + "\n\n" +
                      uiText("开始后只给提示，不会自动改图或编译。");
    if (uiLanguage() == "zh-CN")
        answer.guidance += "\n开始前可以增删步骤或调整阶段顺序。想改回去就说「撤回刚才的调整」。";
    if (pending->course == Course::Brightness || pending->following.contains(Course::Brightness) || (pending->roomSteps & Room::bit(Room::Brightness)))
        answer.guidance += "\n" + uiText("只核对颜色和亮度字段，实际效果需烘焙后确认。");
    if (chatProgress >= 0) answer.guidance += "\n" + uiText("开始任务将切换当前跟练。");
    answer.source = pending->sources();
    return true;
}
} // namespace gams
