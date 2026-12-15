#include "assistant_questions.h"
#include "basic_operations.h"
#include "build_evidence.h"
#include "entity_guide.h"
#include "door_lesson.h"
#include "tutor_panel.h"
#include "ui_language.h"
#include "core/map_core/draft.h"
#include "services/tutorials/reading.h"
#include <QFile>
#include <algorithm>
#include <QRegularExpression>

namespace gams {
namespace {
bool mentions(const QString& q, std::initializer_list<const char*> words) {
    for (const auto* word : words)
        if (q.contains(QString::fromUtf8(word))) return true;
    return false;
}
QStringList values(const MapDraft& draft, int id, const QString& key) {
    QStringList result;
    const int row = draft.rowOfEntity(id);
    if (row >= 0)
        for (const auto& pair : draft.document().entities().at(row).pairs)
            if (draft.display(pair.key) == key) result << draft.display(pair.value);
    return result;
}
QString displayValues(const QString& key, const QStringList& items) {
    QStringList lines;
    for (const auto& item : items.mid(0, 4))
        lines << key + " = " + (item.isEmpty() ? uiText("空字符串") : item.left(512));
    if (items.isEmpty()) lines << key + " · " + uiText("草稿未填写");
    if (items.size() > 1) lines << uiText("发现重复字段 %1。").arg(key);
    return lines.join('\n');
}

QString inspectDoor(const MapDraft& draft, int selected, TutorialAnswer& answer) {
    const auto report = checkDoorLinks(draft);
    for (const auto& row : report.rows) {
        if (row.entity != selected) continue;
        answer.guidance = row.next;
        answer.guidedSubject = selected;
        answer.guidedPeer = row.verifiedPeer();
        return row.evidence + "\n" + row.title;
    }
    return report.notice.isEmpty() ? uiText("超出本机检查范围，未得出结论。") : report.notice;
}
QString citation(const QJsonObject& article, int paragraph = 0) {
    const auto url = article["url"].toString();
    const auto digest = tutorials::sourceDigest(url);
    auto source = article["site"].toString() + " · " + article["title"].toString() + "\n" + url;
    if (paragraph) source += " · §" + QString::number(paragraph);
    if (!digest.isEmpty()) source += " · SHA-256 " + digest.left(12);
    return source;
}

void addArticle(TutorialAnswer& answer, const QString& id) {
    if (id.isEmpty()) return;
    for (const auto& value : tutorials::catalog()["articles"].toArray()) {
        const auto article = value.toObject();
        if (article["id"].toString() != id) continue;
        const auto notes = article["text"].toObject()[uiLanguage()].toArray();
        if (notes.size() < 2) return;
        QStringList steps;
        for (qsizetype i = 1; i < notes.size(); ++i)
            steps << QString::number(i) + ". " + notes.at(i).toString();
        answer.guidance += (answer.guidance.isEmpty() ? "" : "\n\n") + steps.join('\n');
        answer.source = citation(article);
        answer.references << notes.first().toString() + "\n" + steps.join('\n');
        return;
    }
}

struct Advice {
    QString text, article;
    int paragraph{};
};
Advice adviceFor(tutorials::Problem problem) {
    using P = tutorials::Problem;
    switch (problem) {
    case P::Leak:
        return {uiText("日志里的实体坐标通常是起点。沿同次 BSP 的点文件找外壳缺口，核对世界固体和实体原点。"), "leak", 22};
    case P::PossibleLeak:
        return {uiText("预检只能估算出口。先解决资源问题，再运行 BSP，用新日志和点文件确认。"), "leak", 16};
    case P::Styles:
        return {uiText("同一面最多容纳四种光照样式。检查照到该面的开关灯和闪烁灯，减少重叠的样式后重跑 RAD。"), "light", 134};
    case P::Mixed:
        return {uiText("核对同一笔刷各面的内容类型。检查 SKY、水和普通固体材质是否混用，把不同类型分到独立笔刷。"), "errors", 43};
    case P::Extents:
        return {uiText("检查报错面的纹理缩放是否异常，贴图轴是否垂直于面。一次只调整一项。"), "errors", 72};
    case P::Clipnodes:
        return {uiText("检查复杂细节产生的碰撞分区。先在副本简化一处玩家无法进入的细节，再比较 clipnodes 数量和通行情况。"), "errors", 91};
    case P::Planes:
        return {uiText("平面数量达到工具限制。先在副本简化一处多面细节，再比较 BSP 的平面数。"), "errors", 94};
    case P::Degenerate:
        return {uiText("核对报错面的三个点。重合或共线时无法确定平面，请重建该面并检查笔刷是否封闭。"), "errors", 27};
    case P::Coplanar:
        return {uiText("核对同一笔刷内共面的两张面及其朝向。检查重复面和反向重合面，确保剩余平面围成封闭凸体。"), "errors", 33};
    case P::Axes:
        return {uiText("定位报错面。U、V 轴投影到面上后应有两个独立方向，检查零轴、垂直和共线情况。"), "errors", 72};
    case P::OpenBrush:
        return {uiText("检查该笔刷是否缺面或朝向有误。把凹形拆成封闭凸体，再单独检查地图外壳。"), "convex", 45};
    case P::EmptySolid:
        return {uiText("核对当前 FGD 的固体实体类和所属笔刷。检查是否只剩属性，或笔刷绑到了其他实体。"), "entities", 17};
    case P::Target:
        return {uiText("按 FGD 核对发送字段和接收名称。检查 target 与 targetname 的拼写，传送落点还要排查重名。")};
    case P::Blocked:
        return {uiText("按报告中的实体和笔刷编号检查阻挡物。为站立玩家留出 32 × 32 × 72 单位的空间，再复查落点。")};
    default:
        return {};
    }
}

void addAdvice(TutorialAnswer& answer, const QList<tutorials::Problem>& problems) {
    QStringList steps, sources;
    for (qsizetype i = 0; i < problems.size(); ++i) {
        const auto advice = adviceFor(problems.at(i));
        if (advice.text.isEmpty() || problems.indexOf(problems.at(i)) != i) continue;
        QString labels;
        if (answer.buildAnswer) {
            for (qsizetype j = i; j < problems.size(); ++j)
                if (problems[j] == problems[i]) labels += "[" + QString::number(j + 1) + "] ";
        }
        steps << labels + advice.text;
        answer.references << advice.text;
        if (advice.article.isEmpty()) {
            sources << "GAMS · F9 · objects.md";
            continue;
        }
        for (const auto& value : tutorials::catalog()["articles"].toArray()) {
            const auto article = value.toObject();
            if (article["id"].toString() == advice.article)
                sources << citation(article, advice.paragraph);
        }
    }
    if (steps.isEmpty()) return;
    steps << uiText("用相同设置重新编译，对照新日志检查原问题是否消失。");
    if (!answer.guidance.isEmpty()) steps << answer.guidance;
    answer.guidance = steps.join('\n');
    if (!answer.source.isEmpty()) sources.prepend(answer.source);
    sources.removeDuplicates();
    answer.source = sources.join('\n');
}
// Search headings in the same bundled manual as the Help window. Never open a user path.
bool lookupManual(QString query, TutorialAnswer& answer) {
    const bool buildLog = query.contains("查看编译日志") || query.contains("编译日志在哪");
    const bool explicitSearch = mentions(query, {"手册", "manual", "マニュアル", "설명서", "руководство"});
    if (query.contains("测距") || (query.contains("量") && query.contains("距离"))) query = "测量距离";
    else if (query.contains("替换") && query.contains("纹理")) query = "替换纹理";
    else if (query.contains("纹理") && query.contains("发光")) query = "纹理发光";
    else if (buildLog) query = "Alt+F3";
    else if (!explicitSearch) return false;
    static const QRegularExpression noise(
        R"(手册|如何|怎么|怎样|在哪|查找|搜索|中的|里面|两个|对象的|墙面|manual|マニュアル|설명서|руководство|[\s？?。！!：:]+)");
    query.remove(noise);
    if (query.size() < 2) return false;
    for (const auto* chapter : {"objects.md", "materials.md", "compiler.md", "views.md",
                                 "projects.md", "toolbars.md", "getting-started.md", "shortcuts.md"}) {
        if (buildLog && QByteArrayView(chapter) != "compiler.md") continue;
        QFile file(manualSource(chapter).mid(3));
        if (!file.open(QIODevice::ReadOnly)) continue;
        QString heading;
        QStringList lines;
        while (!file.atEnd()) {
            auto line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.startsWith('#')) {
                if (!buildLog && !heading.isEmpty()) break;
                const auto title = line.remove('#').trimmed();
                if (buildLog || title.toLower().remove(noise).contains(query)) heading = title;
            } else if (!heading.isEmpty() && !line.isEmpty() && !line.startsWith("![") && !line.contains("---")) {
                if (buildLog && !line.contains(query, Qt::CaseInsensitive)) continue;
                lines << line.remove("**").remove(QChar(96)).left(400);
                if (buildLog) break;
                if (lines.size() == 3) break;
            }
        }
        if (lines.isEmpty()) continue;
        answer.guidance = lines.join('\n');
        answer.source = QString::fromLatin1(chapter) + " · " + heading;
        answer.references << answer.guidance;
        return true;
    }
    return false;
}

QString draftSource(const MapDraft& d) {
    return uiText("当前草稿") + " · r" + QString::number(d.revision());
}

TutorialAnswer inspectSelection(const QuestionContext& c, const QList<int>& ids) {
    TutorialAnswer a;
    if (c.walking || !c.draft || ids.isEmpty() || ids.size() > 16) {
        a.guidance = c.walking ? uiText("退出漫游后继续跟练。") : uiText("请选择 1 至 16 个实体。");
        return a;
    }
    inspector::Inputs inputs;
    if (c.catalog) inputs.catalog = *c.catalog;
    if (c.assetEvidence) inputs.assets = c.assetEvidence();
    a.topic = TutorialAnswer::Topic::Inspection;
    auto report = checkTutorSelection(*c.draft, ids, inputs, c.room);
    a.source = "Inspector · " + draftSource(*c.draft);
    std::stable_sort(report.rows.begin(), report.rows.end(),
                     [](const auto& x, const auto& y) { return x.level < y.level; });
    QStringList facts, advice;
    if (!report.notice.isEmpty()) facts << report.notice;
    for (const auto& item : report.rows.mid(0, 5)) {
        const auto evidence = "#" + QString::number(item.entity) + " · " + item.title + "\n" + item.evidence.left(240);
        const int number = int(facts.size()) + 1;
        facts << QString("[%1] ").arg(number) + evidence;
        if (item.level == CheckLevel::Review) {
            auto kind = FixHint::Field;
            if (item.key == "target") kind = FixHint::Target;
            if (item.key == "master") kind = FixHint::Master;
            auto step = item.next;
            if (item.key == "_light" && step.isEmpty())
                step = uiText("本课用红、绿、蓝、亮度四个数，例如 255 240 200 150。");
            a.fixes.append({number, item.entity, kind, evidence, step, item.key});
        }
        if (!item.next.isEmpty() && !advice.contains(item.next)) advice << item.next;
    }
    if (!report.rows.isEmpty()) advice << uiText("点「检查问题 → 检查所选」查看全部结果并定位。");
    a.facts = facts.join('\n');
    a.guidance = advice.join('\n');
    return a;
}

bool lookupShortcut(const QString& q, TutorialAnswer& answer) {
    static const QRegularExpression shortcut(R"(\b(?:(?:ctrl|shift|alt)\+)+[a-z0-9]+\b|\bf\d{1,2}\b)");
    static const QRegularExpression plus(R"(\s*\+\s*)");
    const auto key = shortcut.match(QString(q).replace(plus, "+")).captured();
    if (key.isEmpty()) return false;
    QFile source(manualSource("shortcuts.md").mid(3));
    if (!source.open(QIODevice::ReadOnly)) return false;
    QString section;
    while (!source.atEnd()) {
        auto line = QString::fromUtf8(source.readLine()).trimmed();
        if (line.startsWith('#')) section = line.remove('#').trimmed();
        if (!line.startsWith('|')) continue;
        auto matches = shortcut.globalMatch(line.section('|', 1, 1).toLower());
        while (matches.hasNext()) {
            if (matches.next().captured() != key) continue;
            answer.source = "shortcuts.md · " + section;
            answer.guidance = line.remove("**").remove(QChar(96)).replace('|', ' ').simplified();
            answer.references << answer.guidance;
            return true;
        }
    }
    return false;
}
} // namespace

QString firstBuildAdvice(const QList<tutorials::Problem>& problems) {
    return problems.isEmpty() ? QString{} : adviceFor(problems.first()).text;
}

TutorialAnswer reviewLastBuild(const QuestionContext& c) {
    TutorialAnswer a;
    const auto* d = c.draft;
    a.topic = TutorialAnswer::Topic::Build;
    a.buildAnswer = true;
    auto lines = c.buildEvidence ? c.buildEvidence->summary(d) :
                       c.compilerIssues ? c.compilerIssues() : QStringList();
    a.facts = lines.isEmpty() ? uiText("这张地图还没有本次会话的 F9 记录，无法判断编译结果。")
                              : lines.join('\n');
    a.source = "F9 · " + uiText("编译诊断");
    if (lines.isEmpty()) return a;
    TutorialAnswer manual;
    if (lookupManual("查看编译日志", manual)) {
        a.guidance = manual.guidance.section('\n', 0, 0);
        a.source += "\n" + manual.source;
        a.references << a.guidance;
    }
    if (c.buildEvidence && d) {
        const auto problems = c.buildEvidence->problems(*d);
        if (problems.isEmpty()) return a;
        const auto offset = lines.size() - problems.size();
        for (qsizetype i = 0; i < problems.size(); ++i) {
            a.fixes.append({int(i + 1), -1, FixHint::Build, lines[offset + i], adviceFor(problems.at(i)).text});
            a.fixes.last().diagnostic = int(i);
            lines[offset + i].prepend("[" + QString::number(i + 1) + "] ");
        }
        a.facts = lines.join('\n');
        a.guidance = uiText("按 Alt+F3 查看本次编译日志。");
        addAdvice(a, problems);
        if (problems.first() == tutorials::Problem::Unknown) {
            TutorialAnswer stages;
            addArticle(stages, "compile");
            a.guidance = stages.guidance + "\n" + a.guidance;
            a.source += "\n" + stages.source;
            a.references += stages.references;
        }
        return a;
    }
    if (std::none_of(lines.cbegin(), lines.cend(),
                     [](const auto& line) { return line.startsWith("ERROR  "); })) return a;
    TutorialAnswer help;
    addArticle(help, "errors");
    if (!help.guidance.isEmpty()) a.guidance += (a.guidance.isEmpty() ? "" : "\n\n") + help.guidance;
    a.references += help.references;
    if (!help.source.isEmpty()) a.source += "\n" + help.source;
    return a;
}

TutorialAnswer reviewSelectedEntities(const QuestionContext& c) {
    auto ids = c.multiple ? c.selection : QList<int>{c.selected};
    ids.removeIf([&](int id) { return !c.draft || c.draft->rowOfEntity(id) < 0; });
    return inspectSelection(c,ids);
}

TutorialAnswer mappingGuide(const QString& id) {
    TutorialAnswer answer;
    addArticle(answer,id);
    return answer;
}

TutorialAnswer answerQuestion(const QString& question, const QuestionContext& c, const QString& previous) {
    TutorialAnswer a;
    const auto q = question.trimmed().toLower();
    if (isMapOverviewQuestion(q)) return mapOverview(c);
    if (isDiagnosisQuestion(q)) {
        const bool global = q == uiText("排查整图故障").toLower() || q.contains("整图") || q.contains("全图");
        return diagnoseFaults(c, global || (c.selected < 0 && !c.multiple && !q.contains("实体") && !q.contains("所选")));
    }
    if (const auto topic = triggerQuestion(q); topic != TutorialAnswer::Topic::None)
        return triggerChain(c, topic);
    const auto prefix = uiText("制图专题").toLower() + " · ";
    if (q.startsWith(prefix)) {
        for (const auto& value : tutorials::catalog()["articles"].toArray()) {
            const auto article = value.toObject();
            const auto notes = article["text"].toObject()[uiLanguage()].toArray();
            if (notes.isEmpty()) continue;
            const auto title = notes.first().toString();
            if (q == prefix + title.toLower()) {
                addArticle(a, article["id"].toString());
                return a;
            }
        }
    }
    const auto* d = c.draft;
    const int id = d && !c.multiple && d->rowOfEntity(c.selected) >= 0 ? c.selected : -1;
    const auto selected = id < 0 ? QString() : d->firstValue(id, "classname").toLower();
    // Real-world forecasts can accidentally match mapping articles about rain.
    if (!mentions(q, {"地图", "制图", "场景", "效果", "实体", "env_", "编译"}) &&
        mentions(q, {"今天", "明天", "后天", "本周", "天气预报"}) &&
        mentions(q, {"天气", "下雨", "下雪", "气温", "降雨"})) {
        a.guidance = uiText("没有找到可靠依据。请补充实体类名、属性名或具体操作。");
        return a;
    }
    if (basicOperation(q, a)) return a;
    const bool recent = mentions(q, {"刚刚", "刚才", "方才", "上回", "上次", "上一次", "最近", "这次", "这回"});
    const auto problem = tutorials::questionProblem(q);
    const bool reportRequest = (recent && mentions(q, {"编译","f9","报告","日志","警告","报错"})) ||
        (q.contains("f9") && mentions(q, {"错误","报错","失败","结果","警告","诊断","error","warning"}));
    if (!reportRequest && problem != tutorials::Problem::Unknown) {
        addAdvice(a, {problem});
        return a;
    }
    const bool buildQuery = reportRequest || (recent && mentions(q, {"仅更新实体", "只更新了实体"})) ||
        (q.contains("编译") && mentions(q, {"出错", "没成功", "不成功", "未通过", "没通过"})) ||
        q == uiText("上一次编译报什么错？").toLower() ||
        mentions(q, {"上次编译", "上一次编译", "编译诊断", "编译报错", "编译失败", "编译错误", "last build",
                     "build error", "compile error", "ошибка сборки", "コンパイルエラー", "컴파일 오류"}) ||
        mentions(q, {"编译警告","编译有警告","专业诊断"});
    const bool where = !c.lesson.isEmpty() && mentions(q, {"点哪", "按哪", "选哪", "点击哪", "点什么", "按什么", "选什么"}) &&
        mentions(q, {"然后", "接着", "接下来", "下一步", "这步", "现在", "我该", "应该"});
    if (!buildQuery && (where || mentions(q, {"下一步", "接下来", "然后怎么", "这一步", "这步", "卡住", "跟练", "next step", "what next", "следующ", "次の", "다음"}) ||
        (!c.lesson.isEmpty() && ((q.startsWith("为什么") && q.size() <= 5) ||
            mentions(q, {"那一步", "现在该做", "现在做啥", "然后呢", "接着做什么", "接着怎么办"}))))) {
        a.topic = TutorialAnswer::Topic::Step;
        a.facts = c.lesson.isEmpty() ? uiText("点「选课」开始跟练，再问我下一步。") : c.lesson;
        if (where && !c.paused && !c.walking) a.guidance = c.helpText();
        a.source = uiText("互动跟练");
        if (!c.lessonArticle.isEmpty()) {
            TutorialAnswer material;
            addArticle(material, c.lessonArticle);
            a.references = material.references;
            a.source += "\n" + material.source;
        } else if (!c.paused && c.course == int(LessonCourse::Block)) {
            TutorialAnswer material;
            if (lookupShortcut("shift+b", material)) {
                a.references = material.references;
                a.source += "\n" + material.source;
            }
        }
        return a;
    }
    if (buildQuery) return reviewLastBuild(c);
    QList<int> ids = c.multiple ? c.selection : (id >= 0 ? QList<int>{id} : QList<int>{});
    if (!d) ids.clear();
    else ids.removeIf([&](int item) { return d->rowOfEntity(item) < 0; });
    const bool explain = q == uiText("解释选择").toLower() || mentions(q, {"解释选择", "选了什么", "选中了什么"});
    const bool check = mentions(q, {"检查", "查查", "核对", "有没有问题"}) &&
                       mentions(q, {"资源", "选中", "选区", "引用", "所选"});
    if (check || q == uiText("检查所选").toLower() || mentions(q, {"检查所选", "检查选区", "检查问题", "检查资源",
            "资源缺失", "缺资源", "资源丢失", "模型找不到", "检查引用", "选区有问题", "check selection", "missing asset"}))
        return inspectSelection(c, ids);
    if (c.multiple && (explain || q == uiText("这个实体是什么？").toLower())) {
        if (!ids.isEmpty() && ids.size() <= 16) {
            QStringList candidates;
            for (int item : ids)
                candidates << "#" + QString::number(item) + " · " + d->firstValue(item, "classname").left(80);
            a.facts = candidates.join('\n');
            a.source = draftSource(*d);
        }
        a.guidance = uiText("选中了多个实体，请单选一个查看属性。");
        return a;
    }
    if (!mentions(q, {"手册","manual","默认值","字段来源","从哪里来","这个实体","解释选择"})) {
        if (const auto guide = tutorials::guideForQuestion(q); !guide.isEmpty()) {
            addArticle(a, guide);
            return a;
        }
    }
    const bool link = mentions(q, {"开门", "门打不", "门不", "门没", "按钮控制", "不能连接", "怎么连接", "连不上",
        "联动", "connect", "open the door", "door won't", "открывается дверь", "ドアが開", "문이 열"}) ||
        (q.contains("连接") && (q.contains("门") || q.contains("按钮") || selected == "func_button" ||
                               selected == "func_door" || c.multiple)) ||
        (q.contains("门") && mentions(q, {"按钮", "打不开", "不动", "没反应", "无法打开", "开不了"})) ||
        (q.contains("door") && q.contains("won't")) ||
        (selected == "func_button" && mentions(q, {"没反应", "没用", "不动"}));
    if (!link && (lookupShortcut(q, a) || lookupManual(q, a))) return a;
    static const QRegularExpression token("[a-z_][a-z_0-9]*");
    QStringList words;
    auto matches = token.globalMatch(q);
    while (matches.hasNext()) words << matches.next().captured();
    // FGD base classes such as Target describe shared fields, not placeable entities.
    const auto knownEntity = [&](const QString& name) {
        if (!c.catalog) return false;
        const auto& classes = c.catalog->classes();
        const auto it = classes.constFind(name);
        return it != classes.cend() && it->kind != "baseclass";
    };
    for (const auto& word : words) {
        if (!guidePurpose(word).isEmpty() || knownEntity(word) ||
            word == selected || word.startsWith("func_") || word.startsWith("trigger_")) {
            a.subject = word;
            break;
        }
    }
    if (link && (a.subject.isEmpty() || a.subject == "func_door" || a.subject == "func_button")) {
        a.topic = TutorialAnswer::Topic::Door;
        a.subject = selected == "func_button" ? selected : "func_door";
        if (selected == "func_door" || selected == "func_button") {
            a.facts = selected + "  #" + QString::number(id) + "\n" +
                      inspectDoor(*d, id, a);
            const auto links = doorConnections(*d, id, selected == "func_door");
            if (!links.isEmpty()) a.facts += "\n" + links;
            if (selected == "func_door" && !links.isEmpty()) {
                QStringList settings;
                for (const auto& key : {"angle", "angles", "speed", "lip", "wait", "spawnflags"}) {
                    const auto fields = values(*d, id, key);
                    if (!fields.isEmpty()) settings << displayValues(key, fields);
                }
                if (!settings.isEmpty()) a.facts += "\n" + settings.join(" · ");
                if (!d->firstValue(id, "master").trimmed().isEmpty())
                    a.guidance.prepend(uiText("先核对 master 的解锁条件，再检查开门信号。解锁本身不会让门移动。") + "\n");
            }
        } else if (!c.linkHint.isEmpty()) a.facts = c.linkHint;
        else if (c.multiple) a.facts = uiText("选中了多个实体，请单选一个查看属性。");
        else a.guidance = uiText("先选按钮，按住 Ctrl 加选门，再按 Ctrl+K 连接。");
        if (!a.guidance.isEmpty()) a.references << a.guidance;
        addArticle(a, "door");
        if (d && !a.facts.isEmpty()) a.source = draftSource(*d) + "\n" + a.source;
        return a;
    }

    if (a.subject.isEmpty()) {
        if (mentions(q, {"滑动门", "门板", "做门", "个门", "扇门", "door"}) && !q.contains("旋转门")) a.subject = "func_door";
        else if (mentions(q, {"按钮", "button"})) a.subject = "func_button";
        else if (mentions(q, {"点光源", "放灯", "加灯", "灯光", "一盏灯"})) a.subject = "light";
        else if (q.contains("梯子")) a.subject = "func_ladder";
        else if (q.contains("环境音")) a.subject = "ambient_generic";
    }
    const bool explicitClass = !a.subject.isEmpty();
    const bool thisOne = explain || q == uiText("这个实体是什么？").toLower() ||
        mentions(q, {"这个", "选中", "当前", "选区", "this entity", "selected", "этот", "この", "이 엔티티"});
    const bool fieldFollowUp = q == uiText("这个字段从哪里来？").toLower() && !c.previousField.isEmpty();
    if (!explicitClass) a.subject = (thisOne && !fieldFollowUp) || previous.isEmpty() ? selected : previous;
    const bool same = !selected.isEmpty() && a.subject == selected;
    QStringList keys;
    for (const auto& word : words) {
        if (word == a.subject || keys.contains(word)) continue;
        if (!explainField(a.subject, word).isEmpty() || (c.catalog && c.catalog->field(a.subject, word)) ||
            (same && !values(*d, id, word).isEmpty()))
            keys << word;
        if (keys.size() >= 3) break;
    }
    if (q.contains("速度") && a.subject == "func_door" && !keys.contains("speed")) keys << "speed";
    if (q.contains("坐标") && !keys.contains("origin")) keys << "origin";
    const bool originQuery = q == uiText("这个字段从哪里来？").toLower() ||
        mentions(q, {"这个字段", "该字段", "这个属性", "这个值", "默认值", "从哪里来", "从哪来", "field source"});
    if (originQuery && keys.isEmpty()) {
        if (!c.previousField.isEmpty() && previous == a.subject) keys << c.previousField;
        else {
            if (id >= 0) {
                QStringList available;
                const auto& pairs = d->document().entities().at(d->rowOfEntity(id)).pairs;
                for (const auto& pair : pairs) {
                    const auto key = d->display(pair.key).left(64);
                    if (!available.contains(key)) available << key;
                    if (available.size() == 12) break;
                }
                a.facts = available.join(" · ");
                a.source = draftSource(*d);
            }
            a.guidance = uiText("请告诉我字段名，例如 speed 或 target。");
            return a;
        }
    }
    if (!keys.isEmpty()) {
        if (keys.size() == 1) {
            a.topic = TutorialAnswer::Topic::Field;
            a.field = keys.first();
        }
        QStringList facts, advice, sources;
        if (same) sources << draftSource(*d) + " · #" + QString::number(id);
        for (const auto& key : keys) {
            const auto raw = same ? values(*d, id, key) : QStringList{};
            if (same) facts << displayValues(key, raw);
            const auto* field = c.catalog ? c.catalog->field(a.subject, key) : nullptr;
            if (field && !field->ambiguous)
                sources << "FGD · " + field->origin + "." + key;
            if (field && field->ambiguous) {
                advice << key + " · " + uiText("FGD 定义冲突，仅显示原值。");
                continue;
            }
            auto meaning = explainField(a.subject, key);
            if (!meaning.isEmpty() && !originQuery) {
                advice << key + " · " + meaning;
                a.references << key + " · " + meaning;
            }
            if (field) {
                if (originQuery) {
                    advice << uiText("字段 %1 由 FGD 的 %2 类定义。").arg(key, field->origin);
                    if (same && !raw.isEmpty()) advice << uiText("上面显示的值直接来自草稿。");
                }
                advice << "FGD · " + key + " · " + field->type + " · " +
                          field->description(uiLanguage() == "zh-CN").left(1200);
                if (same && field->defaultValue) advice << uiText("FGD 默认值仅供参考，不会覆盖草稿。");
            } else if (same || originQuery) advice << key + " · " + uiText("当前 FGD 没有此字段定义。");
        }
        a.facts = facts.join('\n');
        a.guidance = advice.join('\n');
        a.source = (QStringList{a.subject} + sources).join('\n');
        return a;
    }
    const bool follow = mentions(q, {"怎么用", "怎么弄", "如何用", "干嘛", "是什么", "干什么", "做什么",
                                     "what is it", "how to use", "what does it", "为什么", "然后呢"});
    if (explicitClass || thisOne || (follow && !a.subject.isEmpty() && (q.size() < 12 || q.contains("how to use")))) {
        if (a.subject.isEmpty()) {
            a.guidance = c.multiple ? uiText("选中了多个实体，请单选一个查看属性。")
                                    : uiText("请先选中一个实体，或输入类名，例如 func_door。");
            return a;
        }
        a.topic = TutorialAnswer::Topic::Entity;
        const auto cls = c.catalog ? c.catalog->classes().value(a.subject) : FgdClass();
        const auto purpose = guidePurpose(a.subject);
        QStringList notes{a.subject};
        if (!purpose.isEmpty()) {
            notes << purpose;
            a.references << a.subject + " · " + purpose;
        }
        if (same) {
            const auto& entity = d->document().entities().at(d->rowOfEntity(id));
            a.facts = selected + "  #" + QString::number(id) + " · " +
                uiText("属性 %1 项 · 固体 %2 个").arg(entity.pairs.size()).arg(entity.brushes.size());
            if (cls.kind == "solidclass" && entity.brushes.isEmpty() && selected != "worldspawn")
                a.facts += "\n" + uiText("这个实体需要固体，但草稿里没有绑定任何固体。");
        }
        if (cls.kind.isEmpty() || cls.kind == "baseclass")
            notes << uiText("当前 FGD 没有此类定义，无法核实游戏支持情况。");
        else {
            if (!cls.description.isEmpty()) notes << "FGD · " + cls.description.left(400);
            if (cls.kind == "pointclass") notes << uiText("按 Shift+E，选择点实体类，再单击网格放置。");
            if (cls.kind == "solidclass" && a.subject != "worldspawn")
                notes << uiText("选中固体，选择固体实体类，按 Ctrl+T 绑定。");
        }
        a.guidance = notes.join('\n');
        addArticle(a, guideArticle(a.subject));
        if (same) a.source = draftSource(*d) + (a.source.isEmpty() ? "" : "\n" + a.source);
        return a;
    }
    a.subject.clear();
    a.search = !q.isEmpty();
    return a;
}
} // namespace gams
