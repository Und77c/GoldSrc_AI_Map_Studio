#include <QStackedWidget>
#include "assistant_questions.h"
#include "lesson_focus.h"
#include "basic_operations.h"
#include "interior_texture.h"
#include "tool_practice.h"
#include "entity_guide.h"
#include "door_lesson.h"
#include "ui_language.h"
#include "core/map_core/draft.h"
#include "services/tutorials/reading.h"
#include "services/tutorials/troubleshooting.h"
#include <QApplication>
#include <QFutureWatcher>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QProgressBar>
#include <QRegularExpression>
#include <QPushButton>
#include <QTextBrowser>
#include <QTextBlock>
#include <QScrollBar>
#include <QTimer>
#include <QPointer>
#include <QToolBar>
#include <QTabBar>
#include <QToolButton>
#include <QCloseEvent>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include "tutor_request.h"
#ifdef GAMS_GEMINI_ASSISTANT
#include "gemini_settings.h"
#endif
#ifdef GAMS_TUTOR_TRANSPORT
#include "tutor_model.h"
#include <QInputDialog>
#endif

namespace gams {
namespace {
QString issueLink(quint64 generation, int number) {
    return QString("issue:%1/%2").arg(generation).arg(number);
}

enum class MountainRequest { None, Explain, Connect };
enum class DrawingRequest { None, Check, Repair };
DrawingRequest drawingRequest(QString text) {
    if (uiLanguage()!="zh-CN") return DrawingRequest::None;
    static const QRegularExpression spaces(R"([\s，,。！!]+)");
    text.remove(spaces);
    static const QRegularExpression repair(
        R"(^(?:请帮我|请|帮我|麻烦)?(?:自动)?(?:修复|修正|纠正|处理|修好)(?:一下)?(?:当前|这条|这个|这段|所选|选中|选择)?的?)"
        R"((?:(?:固体|实体)(?:或者?实体)?的?)?(?:续建|手绘|沿笔画续建)?(?:笔画|笔划)(?:的)?(?:预览|错误|问题)?$)");
    if (repair.match(text).hasMatch()) return DrawingRequest::Repair;
    if (text.contains("编译") || text.contains("日志") || text.contains("整图")) return DrawingRequest::None;
    static const QRegularExpression topic(
        R"(笔画|笔划|笔刷|沿线续建|续建(?:失败|错误|不了|报错)|(?:所选|选中|选择)[^。]{0,16}(?:固体|实体)(?:的)?(?:几何|错误|报错))");
    static const QRegularExpression problem(
        R"(检查|检测|诊断|排查|修复|处理|纠正|修正|报错|错误|画错|失败|问题|不对|无效|无法|不能|不行|不了|没反应|为什么|怎么改|重叠|相交|折返|太急|不闭合|未封闭)");
    if (topic.match(text).hasMatch() && problem.match(text).hasMatch()) return DrawingRequest::Check;
    return DrawingRequest::None;
}
MountainRequest mountainRequest(QString text) {
    if (uiLanguage() != "zh-CN" || !text.contains("山")) return MountainRequest::None;
    static const QRegularExpression spaces(R"([\s，,。！!？?]+)");
    static const QRegularExpression lead(
        R"(^(?:请问|请帮我|请|帮我|能不能|可以|我想要?|怎么|如何|怎样|在练习地?图上?|实际|实操|演示一下|演示|把|将|让)+)");
    static const QRegularExpression join(
        R"(^(连接|对接|拼接|连上)?(?:一?[个座段条块])?([横纵竖])(?:向|着|轴)?的?(?:山体|山脉|山)?)"
        R"((?:和|跟|与|还有|及|到|、)?(?:一?[个座段条块])?([横纵竖])(?:向|着|轴)?的?(?:山体|山脉|山))"
        R"((?:怎么|如何|怎样)?(连接|对接|拼接|连|接|拼)?(?:到一起|在一起|起来|上|一下)?(?:吗|呢|吧)?$)");
    const bool question = (!text.contains("演示") && (text.contains("怎么") || text.contains("如何") || text.contains("怎样"))) ||
                          text.contains("请问") || text.contains("能不能") || text.contains("可以") ||
                          text.contains("吗") || text.contains('?') || text.contains("？");
    text.remove(spaces).remove(lead);
    static const QRegularExpression pair(R"(一横一[纵竖]的?(?:两[座个段条块])?山体)");
    text.replace(pair, "横向山体和纵向山体");
    const auto m = join.match(text);
    if (!m.hasMatch() || (m.captured(2) == "横") == (m.captured(3) == "横") ||
        (m.captured(1).isEmpty() && m.captured(4).isEmpty())) return MountainRequest::None;
    return question ? MountainRequest::Explain : MountainRequest::Connect;
}

// A floating dock has its own backing store. During rapid picks, keep the
// evidence and controls synchronous but merge redundant paints of that window.
class AssistantBody final : public QWidget {
  public:
    AssistantBody() {
        interval.setSingleShot(true);
        interval.setInterval(40);
        connect(&interval, &QTimer::timeout, this, [this] {
            if (!badge) return;
            flush();
            interval.start();
        });
    }
    void selectionChanged(QWidget* label, QWidget* changedViewport) {
        if (!interval.isActive()) {
            interval.start(); // first pick paints immediately
            return;
        }
        if (!badge && label->updatesEnabled()) {
            badge = label;
            badge->setUpdatesEnabled(false);
        }
        // Re-enabling updates repaints the entire transcript. A new badge alone
        // needs no such repaint, even when several picks arrive in one burst.
        if (badge && !text && changedViewport && changedViewport->updatesEnabled()) {
            text = changedViewport;
            text->setUpdatesEnabled(false);
        }
    }
    void flush() {
        interval.stop();
        if (!badge) return;
        badge->setUpdatesEnabled(true);
        if (text) text->setUpdatesEnabled(true);
        badge = text = nullptr;
    }
  private:
    QTimer interval;
    QWidget *badge{}, *text{}; // both are children of this panel
};

QString teachingRequest(QString text) {
    // Normalize polite lead-ins only for local lesson routing. Preserve the original question.
    static const QRegularExpression prefix(R"(^(?:请问|请|可不可以|能不能|可以|能|从零开始|从零|麻烦你|麻烦)+)");
    static const QRegularExpression suffix(R"((?:吧|吗|呢|呀|啊)+$)");
    text.remove(prefix).remove(suffix).replace("按扭", "按钮");
    // Move only an explicit trailing request. A description of a mistake is not a lesson command.
    static const QRegularExpression trailing(
        R"((?:[，,。\s]+)(?:请|能不能|能|可以|可不可以)?(?:教教我|教我|带我做|带我学)(?:一下)?$)");
    const auto request = trailing.match(text);
    if (request.hasMatch()) {
        static const QRegularExpression lead(R"(^(?:我想|想|我要|我打算)?(?:自己)?(?=画|做|建|创|放|加|把|用|让|绑定))");
        text.truncate(request.capturedStart());
        text = "教我" + text.remove(lead);
    }
    return text.trimmed();
}
bool asksWhichDoor(const QString& text) {
    static const QRegularExpression door(
        R"(^(?:帮我|教我|带我|我想学|我想|如何|怎么)(?:怎么|如何)?(?:做|画|建|创建|制作)(?:一?[个扇道])?门$)");
    return door.match(text).hasMatch();
}
std::optional<LessonCourse> requestedCourse(const QString& text) {
    for (const auto& info : lessonList())
        if (text == uiText(info.title.toUtf8().constData()).toLower()) return info.course;
    if (text == "继续第一张地图" || text == "继续我的第一张图" || text == "继续第一张图") return LessonCourse::FirstMap;
    // Only a direct teaching request starts a course. Ordinary questions stay in chat.
    if (!text.startsWith("教我") && !text.startsWith("带我") && !text.startsWith("我想学") &&
        !text.startsWith("开始跟练") && !text.startsWith("teach me") && !text.startsWith("show me how"))
        return {};
    static const QRegularExpression correction(
        R"(不是|失败|报错|画错|做错|选错|连错|没反应|打不开|不动|没开)");
    static const QRegularExpression veto(R"(别|不要|不想|不用|不需要|先不|取消|撤销|结束|暂停|停止)");
    if (veto.match(text).hasMatch()) return {};
    if ((text.contains("编译") || text.contains("f9")) &&
        (text.contains("排查") || text.contains("排错") || text.contains("看懂") || text.contains("诊断") ||
         text.contains("日志") || text.contains("检查") || text.contains("核对") || text.contains("看编译结果")) &&
        !text.contains("不"))
        return LessonCourse::Compile;
    if (correction.match(text).hasMatch()) return {};
    static const QRegularExpression first(R"(第一张(?:小)?(?:地图|图)|从零(?:开始)?(?:做|画|制作)(?:一张|一幅)?(?:地图|图)|my first map)");
    if (first.match(text).hasMatch())
        return LessonCourse::FirstMap;
    if (text.contains("亮度") || text.contains("灯光颜色") || text.contains("调亮") || text.contains("调暗") || text.contains("调灯") || text.contains("光照") || text.contains("_light"))
        return LessonCourse::Brightness;
    static const QRegularExpression paint(R"((?:贴|换|更换|应用|刷|改)(?:上|一?[个张种]|一下)?(?:纹理|材质))");
    if (text.contains("贴图") || paint.match(text).hasMatch())
        return LessonCourse::Texture;
    const bool door = text.contains("门") || text.contains("door");
    if (door && (text.contains("按钮") || text.contains("开关") || text.contains("button"))) return LessonCourse::Door;
    if (door && (text.contains("绑定") || text.contains("滑动门") || text.contains("门板") ||
                 text.contains("平移门") || text.contains("func_door") || text.contains("sliding door"))) return LessonCourse::Bind;
    static const QRegularExpression placeLight(R"((?:放置?|加|添加|创建)(?:一?[个盏])?灯|装(?:一?[个盏])?灯$)");
    if (placeLight.match(text).hasMatch() || text.contains("点光源") || text.contains("light")) return LessonCourse::Light;
    if (text.contains("房间") || text.contains("空心") || text.contains("掏空")) return LessonCourse::Room;
    if (text.contains("方块") || text.contains("长方体") || text.contains("盒子") ||
        text.contains("立方体") || text.contains("block")) return LessonCourse::Block;
    return {};
}

QString plain(const QString& text) {
    return text.toHtmlEscaped().replace("\n", "<br>");
}
void translateGuides(QObject& panel) {
    for (const auto& value : tutorials::catalog()["articles"].toArray()) {
        const auto article = value.toObject();
        auto* action = panel.findChild<QAction*>("questionGuide_" + article["id"].toString());
        const auto notes = article["text"].toObject()[uiLanguage()].toArray();
        if (action && !notes.isEmpty()) action->setText(notes.first().toString());
    }
}
QPushButton* button(QHBoxLayout* row, const char* id, const char* title) {
    auto* b = new QPushButton(uiText(title));
    b->setObjectName(id);
    b->setAutoDefault(false);
    row->addWidget(b);
    return b;
}
} // namespace

// Explain the actual toolbar action without selecting it or inserting a chat turn.
class ToolGuide final : public QFrame {
  public:
    ToolGuide() {
        setObjectName("toolGuide");
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(12, 12, 12, 12);
        row->setSpacing(10);
        icon = new QLabel;
        icon->setFixedSize(32, 32);
        icon->setAlignment(Qt::AlignCenter);
        row->addWidget(icon, 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(5);
        row->addLayout(text, 1);
        title = new QLabel;
        title->setObjectName("toolGuideTitle");
        usage = new QLabel;
        usage->setObjectName("toolGuideUsage");
        for (auto* line : {title, usage}) {
            line->setTextFormat(Qt::PlainText);
            line->setWordWrap(true);
            line->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            text->addWidget(line);
        }
        setStyleSheet("QFrame#toolGuide { background:#133249; border:1px solid #2d607a; border-radius:7px; }"
                      "QFrame#toolGuide QLabel { color:#edf7ff; background:transparent; }"
                      "QLabel#toolGuideTitle { color:#73defa; font-weight:bold; }");
        hide();
    }
    void watch(QToolBar* bar) {
        if (!bar) return;
        toolbar = bar;
        for (auto* action : bar->actions()) {
            if (action->whatsThis().isEmpty()) continue;
            if (auto* button = bar->widgetForAction(action)) button->installEventFilter(this);
            connect(action, &QAction::changed, this, [this, action] {
                if (action == current || action == hovered) display();
            });
        }
    }
    void follow(QAction* action) {
        if (current == action) return;
        current = action;
        display();
    }
    void leaveTool() {
        hovered.clear();
        display();
    }
    void clearMarker() {
        if (!marker) return;
        marker->hide();
        marker->deleteLater();
        marker.clear();
    }
    void showOperation(TutorialAnswer& reply) {
        if (!toolbar || reply.toolIndex < 0) return;
        for (auto* action : toolbar->actions()) {
            if (!action->data().isValid() || action->data().toInt() != reply.toolIndex ||
                action->whatsThis().isEmpty()) continue;
            const auto key = action->shortcut().toString(QKeySequence::NativeText);
            if (!reply.defaultKey.isEmpty() && key != reply.defaultKey)
                reply.guidance.replace(reply.defaultKey, key.isEmpty() ? "「" + action->text() + "」" : key);
            auto* button = toolbar->widgetForAction(action);
            if (reply.operationStep < 0 || !button || !button->isVisible() || !action->isEnabled()) return;
            marker = new QFrame(button);
            marker->setObjectName("operationMarker");
            marker->setAttribute(Qt::WA_TransparentForMouseEvents);
            marker->setStyleSheet("#operationMarker { background:transparent; border:3px solid #00b8e6; border-radius:5px; }");
            marker->setGeometry(button->rect());
            marker->show();
            QTimer::singleShot(5000, marker, &QObject::deleteLater);
            return;
        }
    }
    bool answer(const QString& question, TutorialAnswer& reply) const {
        if (!toolbar) return false;
        auto text = question.simplified().toLower();
        while (!text.isEmpty() && QStringLiteral("。！!?？").contains(text.back())) text.chop(1);
        auto local = uiText("这个工具怎么用？").toLower();
        if (local.endsWith('?') || local.endsWith(QStringLiteral("？"))) local.chop(1);
        const bool active = text == "当前工具怎么用" || text == "现在的工具怎么用";
        const bool shown = text == "这个工具怎么用" || text == "这个工具是干什么的" || text == local;
        static const QRegularExpression usageQuery(
            QStringLiteral(R"(^(.+?)(?:怎么用|如何使用|是干什么的|有什么用|的用法)$)"));
        const auto match = usageQuery.match(text);
        if (!shown && !active && !match.hasMatch()) return false;
        const auto name = match.captured(1).trimmed();
        for (auto* action : toolbar->actions()) {
            if (!action->isEnabled() || action->whatsThis().isEmpty()) continue;
            if (shown || active) {
                if (shown && current ? action != current : !action->isChecked()) continue;
            } else {
                const auto key = action->shortcut().toString(QKeySequence::NativeText).toLower();
                if (name != action->text().toLower() && (key.isEmpty() || name != key) &&
                    !(action->objectName() == "blockTool" && (name == "方块工具" || name == "固体工具")) &&
                    !(action->objectName() == "pointTool" && name == "点实体工具") &&
                    !(action->objectName() == "facePaintTool" && name == "面纹理工具") &&
                    !(action->objectName() == "selectTool" && name == "选择工具")) continue;
            }
            reply.facts = caption(action) + "\n" + action->whatsThis();
            // Keep the live toolbar description, and offer its matching walkthrough.
            if (basicOperation(action->text(), reply)) reply.guidance.clear();
            return true;
        }
        return false;
    }
  private:
    static QString caption(const QAction* action) {
        const auto key = action->shortcut().toString(QKeySequence::NativeText);
        return action->text().remove('&') + (key.isEmpty() ? QString{} : "    " + key);
    }
    bool eventFilter(QObject* object, QEvent* e) override {
        if (auto* button = qobject_cast<QToolButton*>(object)) {
            if (e->type() == QEvent::Enter && button->isEnabled()) {
                hovered = button->defaultAction();
                display();
            } else if ((e->type() == QEvent::Leave || e->type() == QEvent::Hide) &&
                       hovered && hovered == button->defaultAction()) {
                leaveTool();
            }
        }
        return false;
    }
    void display() {
        if (!isEnabled()) return hide();
        const auto* action = hovered ? hovered.data() : current.data();
        if (!action) return hide();
        title->setText(caption(action));
        icon->setPixmap(action->icon().pixmap(28, 28));
        usage->setText(action->whatsThis());
        show();
    }
    QPointer<QToolBar> toolbar;
    QPointer<QFrame> marker;
    QPointer<QAction> current, hovered;
    QLabel *icon, *title, *usage;
};

void AssistantQuestions::attachTools(QToolBar* bar) { toolGuide->watch(bar); }

void AssistantQuestions::displayPage(QWidget* page) {
    auto* stack = static_cast<QStackedWidget*>(widget());
    if (stack->indexOf(page) < 0) stack->addWidget(page);
    stack->setCurrentWidget(page);
    show();
    raise();
}

void AssistantQuestions::setGuideAction(QAction* action) {
    auto* start = findChild<QPushButton*>("mapBeginner");
    start->setEnabled(true);
    connect(start, &QPushButton::clicked, action, &QAction::trigger);
    openGuide->setEnabled(true);
    refreshMapOptions();
    connect(openGuide, &QPushButton::clicked, action, &QAction::trigger);
}

AssistantQuestions::AssistantQuestions(QWidget* parent, std::function<QuestionContext()> read,
                                       QNetworkAccessManager* transport)
    : QDockWidget(uiText("地图助手"), parent), capture(std::move(read)) {
    setObjectName("assistantQuestions");
    setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    auto* panel = new AssistantBody;
    auto* stack = new QStackedWidget;
    stack->setObjectName("assistantPages");
    stack->addWidget(panel);
    assistantPage = panel;
    setWidget(stack);
    auto* outer = new QVBoxLayout(panel);
    outer->setContentsMargins(9, 6, 9, 9);
    outer->setSpacing(7);
    toolGuide = new ToolGuide;
    outer->addWidget(toolGuide);
    conversation = new QWidget;
    outer->addWidget(conversation, 1);
    auto* layout = new QVBoxLayout(conversation);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(7);
    auto* header = new QHBoxLayout;
    context = new QLabel;
    context->setTextFormat(Qt::PlainText);
    context->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    context->setObjectName("questionContext");
    header->addWidget(context, 1);
    openGuide = button(header, "questionBeginner", "继续跟练");
    openGuide->hide();
    openGuide->setEnabled(false);
    auto* explain = button(header, "lessonExplain", "本步详解");
    connect(explain, &QPushButton::clicked, this, [this] { showLessonExamples(); });
    optionsToggle = button(header, "questionOptions", "更多");
    optionsToggle->setCheckable(true);
    layout->addLayout(header);
    auto* optionsPanel = new QWidget;
    optionsPanel->setObjectName("questionOptionsPanel");
    auto* optionsLayout = new QVBoxLayout(optionsPanel);
    optionsLayout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(optionsPanel);
    optionsPanel->hide();
    connect(optionsToggle, &QPushButton::toggled, optionsPanel, &QWidget::setVisible);
    auto* shortcuts = new QHBoxLayout;
    optionsLayout->addLayout(shortcuts);
    auto* quick = button(shortcuts, "questionQuick", "快捷提问");
    auto* prompts = new QMenu(quick);
    quick->setMenu(prompts);
    auto* section = prompts;
    const auto prompt = [&](const char* id, const char* title) {
        auto* action = section->addAction(uiText(title));
        action->setObjectName(id);
        connect(action, &QAction::triggered, this, [this, action] { ask(action->text()); });
        return action;
    };
    prompt("questionGoals", "能做哪些任务？");
    addBasicOperations(*prompts, *this);
    prompt("questionExplain", "解释选择");
    section = prompts->addMenu(uiText("检查问题"));
    prompt("questionField", "这个字段从哪里来？");
    prompt("questionInspect", "检查所选");
    if (uiLanguage()=="zh-CN") {
        prompt("questionDrawing", "检查笔画错误");
        prompt("questionRepairDrawing", "修复笔画预览");
        prompt("questionCarve", "检查本次雕刻");
        prompt("questionRepairCarve", "自动修复雕刻");
        prompt("questionInterior", "把内部纹理替换成 NULL");
        prompt("questionInteriorDemo", "在练习图演示把山体内部纹理替换成 NULL");
        prompt("questionMountains", "将一个横向山体跟纵向山体连接起来");
    }
    prompt("questionMapOverview", "检查整张地图");
    prompt("questionTriggerChain", "分析触发链");
    prompt("questionDiagnose", "排查故障");
    prompt("questionRecheck", "复查刚才的问题");
    prompt("questionReviewStages", "复查前面步骤");
    prompt("questionRepairPlan", "修正顺序");
    prompt("questionBuild", "上一次编译报什么错？");
    auto* guides = prompts->addMenu(uiText("制图专题"));
    const auto group = [&](const char* title, std::initializer_list<const char*> ids) {
        auto* menu = guides->addMenu(uiText(title));
        for (const auto* id : ids) {
            auto* action = menu->addAction(QString());
            action->setObjectName("questionGuide_" + QString::fromLatin1(id));
            connect(action, &QAction::triggered, this, [this, action] {
                ask(uiText("制图专题") + " · " + action->text());
            });
        }
    };
    group("布局与性能", {"blockout","playtest","convex","visibility","rspeeds","hint"});
    group("实体与触发", {"entities","door","ladder","sequence","interlock","conveyor","vehicle"});
    group("纹理与天空", {"wad","mask","additive","animation","toggle","detail","water","sky"});
    group("光照与音效", {"light","relight","sprite","sound"});
    group("编译与排错", {"compile","errors","leak"});
    group("Sven Co-op", {"svindex","svtrigger","svnodes","svdoors","svsurvive"});
    translateGuides(*guides);
    section = prompts->addMenu(uiText("练习与复习"));
    prompt("questionSummary", "练习总结");
    prompt("questionMemory", "学习记忆");
    prompt("questionRecommend", "推荐下一课");
    prompt("questionQuiz", "开始自测");
    section = prompts->addMenu(uiText("提示设置"));
    prompt("questionPace", "提示节奏");
    coachOff = prompt("questionCoachOff", "暂停主动提示");
    coachOn = prompt("questionCoachOn", "恢复主动提示");
    coachOff->setVisible(false);
    coachOn->setVisible(false);
    prompt("questionAuto", "自动指导");
    prompt("questionBrief", "简短提示");
    prompt("questionDetailed", "详细指导");
    auto* reset = button(shortcuts, "clearQuestions", "清空对话");
    auto* tools = new QHBoxLayout;
    auto* learn = button(shortcuts, "questionCourses", "选课");
    auto* menu = new QMenu(learn);
    learn->setMenu(menu);
    for (const auto& info : lessonList()) {
        auto* action = menu->addAction(uiText(info.title.toUtf8().constData()));
        action->setObjectName("questionCourse" + QString::number(int(info.course)));
        connect(action, &QAction::triggered, this, [this, action] { ask(action->text()); });
    }
    menu->addSeparator();
    auto* current = menu->addAction(uiText("新开本课练习图"));
    current->setObjectName("questionCoursePractice");
    current->setVisible(false);
    auto* practice = menu->addAction(uiText("新开按钮练习场"));
    practice->setObjectName("questionPractice");
    practice->setVisible(false);
    connect(reset, &QPushButton::clicked, this, [this] {
        fix.reset();
        discussed = displayed = {};
        if (chatProgress >= 0) sync(true);
        else clear();
        entry->clear();
        if (inChat()) entry->setFocus();
    });
    optionsLayout->addLayout(tools);
    const auto fold = [this] { optionsToggle->setChecked(false); };
    for (auto* b : optionsPanel->findChildren<QPushButton*>())
        if (!b->menu()) connect(b, &QPushButton::clicked, this, fold);
    connect(menu, &QMenu::triggered, this, fold);
    connect(prompts, &QMenu::triggered, this, fold);
    setupMapOptions(layout, guides, menu);
    connect(optionsToggle, &QPushButton::toggled, this, [this](bool open) {
        mapOptions->setVisible(!open && !inChat() && chatProgress < 0 && !proposal && !fix);
    });
    progress = new QProgressBar;
    progress->setObjectName("questionProgress");
    progress->setRange(0, 4);
    progress->setFormat("%v / %m");
    layout->addWidget(progress);
    history = new QTextBrowser;
    history->setObjectName("questionHistory");
    history->setOpenLinks(false);
    connect(history, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        if (url.scheme() == "fix") {
            startFix(url);
            return;
        }
        if (url.scheme() == "issue") {
            sync();
            if (fix || !locateIssueEntity || turns.isEmpty() || inChat() || walking || paused || chatProgress >= 0) return;
            // sync() invalidates old reports on a selection, document or revision change.
            const auto targets = turns.constLast().answer.issueEntities;
            for (const auto& [number, id] : targets) {
                if (url != QUrl(issueLink(generation, number))) continue;
                locateIssueEntity(id);
                return;
            }
            return;
        }
        if (url == QUrl("steps:mountain") && !turns.isEmpty() && turns.constLast().answer.mountainExample) {
            ask("在练习图演示连接横向山体和纵向山体");
            return;
        }
        if (turns.isEmpty() || turns.constLast().answer.operation.isEmpty()) return;
        if (url == QUrl("steps:align") && openPointLinkPractice && turns.constLast().answer.operation == "顶点对齐移动") {
            openPointLinkPractice();
            return;
        }
        if (url == QUrl("steps:live") && openToolDemo && hasLiveDemo(turns.constLast().answer)) {
            openToolDemo(turns.constLast().answer.toolIndex);
            return;
        }
        if (url == QUrl("steps:start")) ask("演示一下");
        if (url == QUrl("steps:back")) ask("上一步");
        if (url == QUrl("steps:next")) ask("下一步");
        if (url == QUrl("steps:all")) ask("全部步骤");
    });
    history->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    history->document()->setDocumentMargin(12);
    auto font = history->font();
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 1);
    history->setFont(font);
    layout->addWidget(history, 1);
    setupFixControls(layout);
    setupCoach(layout);
    next = new QPushButton;
    next->setObjectName("questionNext");
    layout->addWidget(next);
    connect(next, &QPushButton::clicked, this, [this] {
        const auto offered = nextCourse;
        sync();
        if (controlCourse && !offered.isEmpty() && nextCourse == offered) controlCourse(LessonControl::Next);
    });
    repair = new QPushButton(uiText("回去修正"));
    repair->setObjectName("questionRepair");
    layout->addWidget(repair);
    connect(repair, &QPushButton::clicked, this, [this] {
        const auto offered = repairStage;
        const auto version = revision;
        const auto id = document;
        sync();
        if (offered >= 0 && offered == repairStage && version == revision && id == document)
            ask(repair->text());
    });
    coach = new QPushButton(uiText("带我排查"));
    coach->setObjectName("questionsCoach");
    coach->setAutoDefault(false);
    layout->addWidget(coach);
    connect(coach, &QPushButton::clicked, this, [this] {
        sync();
        if (!guidePair || turns.isEmpty()) return;
        const auto& answer = turns.last().answer;
        if (answer.guidedSubject >= 0) guidePair(answer.guidedSubject, answer.guidedPeer);
    });

    doorChoices = new QWidget;
    auto* choose = new QHBoxLayout(doorChoices);
    choose->setContentsMargins(0, 0, 0, 0);
    for (auto courseId : {LessonCourse::Bind, LessonCourse::Door}) {
        auto* pick = button(choose, courseId == LessonCourse::Bind ? "pickBind" : "pickDoor",
                            courseId == LessonCourse::Bind ? "只做门板" : "按钮开门");
        connect(pick, &QPushButton::clicked, this, [this, courseId] {
            sync();
            if (!turns.isEmpty() && turns.last().answer.chooseDoor)
                ask(uiText(lessonInfo(courseId).title.toUtf8().constData()));
        });
    }
    layout->addWidget(doorChoices);
    goalActions = new QWidget;
    auto* goalRow = new QHBoxLayout(goalActions);
    goalRow->setContentsMargins(0, 0, 0, 0);
    for (const bool accept : {true, false}) {
        auto* action = button(goalRow, accept ? "goalStart" : "goalDismiss", accept ? "开始任务" : "取消计划");
        connect(action, &QPushButton::clicked, this, [this, action] {
            sync();
            if (proposal) ask(action->text());
        });
    }
    layout->addWidget(goalActions);
    referenceChoices = new QWidget;
    auto* refs = new QHBoxLayout(referenceChoices);
    refs->setContentsMargins(0,0,0,0);
    const auto choice = [&](QHBoxLayout* row, const char* id, const char* title) {
        auto* pick = button(row, id, title);
        connect(pick, &QPushButton::clicked, this, [this, pick] {
            sync();
            if (pick->isVisible() && !turns.isEmpty()) ask(pick->text());
        });
    };
    choice(refs, "referenceOld", "看刚才的");
    choice(refs, "referenceCurrent", "看选中的");
    choice(refs, "referenceCompare", "对比一下");
    layout->addWidget(referenceChoices);
    scopeChoices = new QWidget;
    auto* scopes = new QHBoxLayout(scopeChoices);
    scopes->setContentsMargins(0,0,0,0);
    choice(scopes, "scopeEntity", "选中实体");
    choice(scopes, "scopeMap", "整张地图");
    choice(scopes, "scopeBuild", "上次编译");
    layout->addWidget(scopeChoices);
    memoryActions = new QWidget;
    auto* memoryRow = new QHBoxLayout(memoryActions);
    memoryRow->setContentsMargins(0,0,0,0);
    choice(memoryRow, "memoryEnable", "开启学习记忆");
    choice(memoryRow, "memoryRetry", "复习错题");
    choice(memoryRow, "memoryClear", "清除学习记忆");
    choice(memoryRow, "memoryKeep", "保留记录");
    choice(memoryRow, "memoryConfirm", "确认清除");
    layout->addWidget(memoryActions);
    reviewChoices = new QWidget;
    auto* options = new QHBoxLayout(reviewChoices);
    options->setContentsMargins(0, 0, 0, 0);
    for (bool yes : {true, false}) {
        auto* pick = button(options, yes ? "reviewTrue" : "reviewFalse", yes ? "判断为对" : "判断为错");
        connect(pick, &QPushButton::clicked, this, [this, pick] {
            sync();
            if (questionSkill != guidance::Skill::None) ask(pick->text());
        });
    }
    layout->addWidget(reviewChoices);
    reviewAgain = new QPushButton(uiText("开始自测"));
    reviewAgain->setObjectName("reviewAgain");
    layout->addWidget(reviewAgain);
    connect(reviewAgain, &QPushButton::clicked, this, [this] {
        sync();
        if (!turns.isEmpty() && turns.last().answer.offerQuiz) ask(uiText("开始自测"));
    });
    controls = new QWidget;
    auto* actions = new QHBoxLayout(controls);
    actions->setContentsMargins(0, 0, 0, 0);
    auto command = [&](const char* id, const char* name) {
        auto* b = button(actions, id, name);
        connect(b, &QPushButton::clicked, this, [this, b] { ask(b->text()); });
        return b;
    };
    stuck = command("questionStuck", "我卡住了");
    stuck->setToolTip(uiText("指给我看") + " · " + uiText("输入「收起标记」可关闭提示标记。"));
    moved = command("questionMoved", "我看到门动了");
    still = command("questionStill", "门没动");
    pause = command("questionPause", "暂停跟练");
    auto* end = button(tools, "questionEnd", "结束跟练");
    connect(end, &QPushButton::clicked, this, [this, end] { ask(end->text()); });
    layout->addWidget(controls);
    inputRow = new QWidget;
    auto* row = new QHBoxLayout(inputRow);
    row->setContentsMargins(0,0,0,0);
    entry = new QLineEdit;
    entry->setObjectName("questionInput");
    entry->setPlaceholderText(uiText("输入制图问题…"));
    entry->setMinimumHeight(32);
    entry->setMaxLength(512);
    entry->setClearButtonEnabled(true);
    row->addWidget(entry, 1);
    auto* send = button(row, "askQuestion", "发送");
    send->setMinimumHeight(32);
    send->setStyleSheet("QPushButton { background: #2266be; color: white; border-radius: 4px; padding: 0 12px; }"
                        "QPushButton:hover { background: #1956a5; } QPushButton:pressed { background: #164785; }");
    connect(send, &QPushButton::clicked, this, [this] { ask(entry->text()); });
    connect(entry, &QLineEdit::returnPressed, send, &QPushButton::click);
    layout->addWidget(inputRow);
#ifdef GAMS_TUTOR_TRANSPORT
    model = new TutorModel(this, transport);
#ifdef GAMS_LOCAL_TUTOR_MODEL
    auto* configure = new QPushButton(uiText("启用本机模型助手…"));
    configure->setObjectName("configureLocalTutor");
    optionsLayout->addWidget(configure);
    connect(configure, &QPushButton::clicked, this, [this, configure] {
        if (apiState != ApiState::Disabled) {
            setApiState(ApiState::Disabled);
            configure->setText(uiText("启用本机模型助手…"));
            return;
        }
        bool ok = false;
        const auto name = QInputDialog::getText(this, uiText("启用本机模型助手…"),
            uiText("输入本机已安装的模型名"), QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || name.isEmpty() || name.size() > 128) return;
        modelName = name;
        configure->setText(uiText("关闭 AI 助手"));
        setApiState(ApiState::Enabled);
        assistantTabs->setCurrentIndex(1);
    });
#endif
    more = new QPushButton(uiText("AI 补充解释…"));
    more->setToolTip(uiText("默认离线。仅在确认后发送给本机模型。"));
#else
    Q_UNUSED(transport);
    more = new QPushButton(uiText("资料与请求预览"));
    more->setToolTip(uiText("离线预览。本版本不会连接模型或发送请求。"));
#endif
    more->setObjectName("explainQuestion");
    layout->insertWidget(layout->indexOf(inputRow), more);
    connect(more, &QPushButton::clicked, this, &AssistantQuestions::explain);
#ifdef GAMS_TUTOR_TRANSPORT
    cancel = new QPushButton(uiText("取消"));
    cancel->setObjectName("cancelExplanation");
    layout->insertWidget(layout->indexOf(coach) + 1, cancel);
    connect(cancel, &QPushButton::clicked, this, [this] {
        ++generation;
        model->cancel();
        render();
    });
#endif
#ifdef GAMS_GEMINI_ASSISTANT
    auto& session = GeminiSession::current();
    connect(&session,&GeminiSession::changed,this,[this] {
        // Invalidate even a still-open preview when the key is replaced.
        setApiState(ApiState::Disabled);
        if (GeminiSession::current().enabled()) setApiState(ApiState::Enabled);
    });
    if (session.enabled()) apiState = ApiState::Enabled;
#endif
    updateAssistantMode();
}

void AssistantQuestions::clear(const QString& greeting) {
    toolGuide->clearMarker();
    ++generation;
    searching = false;
#ifdef GAMS_TUTOR_TRANSPORT
    model->cancel();
#endif
    proposal.reset();
    previousProposal.reset();
    turns.clear();
    questionSkill = guidance::Skill::None;
    introduction = greeting;
    render();
}
void AssistantQuestions::setToolPractice(ToolPractice* practice, QWidget* card) {
    practiceSession = practice;
    openGuide->setText(practice && !card ? uiText("继续跟练") : QString{});
    openGuide->setVisible(practice && !card);
    refreshMapOptions();
    conversation->setVisible(!card);
    toolGuide->setEnabled(!card);
    toolGuide->leaveTool();
    if (card) {
        if (card->parentWidget() != mainPage())
            static_cast<QVBoxLayout*>(mainPage()->layout())->addWidget(card, 1);
        card->show();
    }
}

TutorialAnswer AssistantQuestions::operationPreview(const QString& title) const {
    TutorialAnswer answer;
    // Full steps use the current key bindings without highlighting or switching tools.
    if (basicOperation(title, answer)) toolGuide->showOperation(answer);
    return answer;
}

void AssistantQuestions::offerBeginnerGuide(std::function<bool(bool)> start) {
    if (practiceSession) {
        practiceSession->resume();
        return;
    }
    if (!welcome) {
        welcome = new QFrame(mainPage());
        welcome->setObjectName("beginnerWelcome");
        welcome->setStyleSheet(
            "QFrame#beginnerWelcome { background:#12314a; border:1px solid #3985a4; border-radius:8px; }"
            "QFrame#beginnerWelcome QLabel { color:#f2faff; background:transparent; }"
            "QPushButton[recommended=true] { color:#072635; background:#62dafa; font-weight:bold;"
            " border:2px solid #b8f1ff; border-radius:5px; padding:6px; }"
            "QPushButton[recommended=true]:hover { background:#a2edff; }"
            "QPushButton#beginnerSkip { color:#d5ebf8; background:transparent; border:0; padding:4px; }"
            "QPushButton#beginnerSkip:hover { text-decoration:underline; }");
        auto* box = new QVBoxLayout(welcome);
        box->setContentsMargins(18, 18, 18, 18);
        box->setSpacing(14);
        box->addStretch();
        if (auto* draw = parentWidget() ? parentWidget()->findChild<QAction*>("blockTool") : nullptr) {
            auto* sample = new QLabel;
            sample->setPixmap(draw->icon().pixmap(40, 40));
            box->addWidget(sample, 0, Qt::AlignHCenter);
        }
        auto* title = new QLabel(uiText("一起做第一张地图"));
        auto font = title->font();
        font.setBold(true);
        if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 2);
        title->setFont(font);
        title->setWordWrap(true);
        title->setAlignment(Qt::AlignCenter);
        box->addWidget(title);
        auto* examples = findChild<QPushButton*>("mapExamples");
        const bool hasExamples = uiLanguage() == "zh-CN" && examples->isEnabled();
        auto* detail = new QLabel(hasExamples ? "第一次做图？先搭一个房间，再放一个出生点，两步就能进去试走。" :
                                  uiText("跟着蓝框练习，每次学一个工具。做对了再继续，做错了会告诉你怎么改。"));
        detail->setWordWrap(true);
        box->addWidget(detail);
        auto* hover = new QLabel(uiText("练习会在新图中打开，原图保留。"));
        hover->setWordWrap(true);
        box->addWidget(hover);
        if (uiLanguage() == "zh-CN") {
            if (hasExamples) {
                auto* practice = new QPushButton("案例跟练 · 从两步入门开始");
                practice->setProperty("recommended", true);
                practice->setObjectName("beginnerExamples");
                box->addWidget(practice);
                connect(practice, &QPushButton::clicked, examples, &QPushButton::click);
            }
            auto* guide = new QPushButton("功能说明与演示");
            guide->setObjectName("beginnerOperations");
            box->addWidget(guide);
            connect(guide, &QPushButton::clicked, this, &AssistantQuestions::showOperationGuide);
        }
        auto* tools = new QPushButton(uiText("跟练 11 个工具"));
        tools->setObjectName("beginnerTools");
        tools->setProperty("recommended", !hasExamples);
        box->addWidget(tools);
        connect(tools, &QPushButton::clicked, this, [this, start] {
            if (start(true)) dismissWelcome();
        });
        if (openToolDemo && uiLanguage() == "zh-CN") {
            auto* demo = new QPushButton("看助手演示 11 个工具");
            demo->setObjectName("beginnerDemo");
            box->addWidget(demo);
            connect(demo, &QPushButton::clicked, this, [this] {
                if (openToolDemo(ToolPractice::allTools)) dismissWelcome();
            });
        }
        auto* begin = new QPushButton(uiText("第一张地图"));
        begin->setObjectName("beginnerStart");
        box->addWidget(begin);
        auto* skip = new QPushButton(uiText("跳过"));
        skip->setObjectName("beginnerSkip");
        skip->setToolTip(uiText("地图助手") + " → " + uiText("学习中心") + " → " + uiText("新手引导"));
        box->addWidget(skip);
        box->addStretch();
        connect(skip, &QPushButton::clicked, this, &AssistantQuestions::dismissWelcome);
        connect(begin, &QPushButton::clicked, this, [this, start = std::move(start)] {
            if (start(false)) dismissWelcome();
        });
        static_cast<QVBoxLayout*>(mainPage()->layout())->addWidget(welcome, 1);
    }
    optionsToggle->setChecked(false);
    conversation->hide();
    welcome->show();
    auto* first = welcome->findChild<QPushButton*>("beginnerExamples");
    if (!first) first = welcome->findChild<QPushButton*>("beginnerTools");
    first->setFocus(Qt::OtherFocusReason);
}

void AssistantQuestions::dismissWelcome() {
    if (!welcome || welcome->isHidden()) return;
    welcome->hide();
    conversation->show();
}

void AssistantQuestions::showEvent(QShowEvent* event) {
    QDockWidget::showEvent(event);
    sync();
    if (fix && fixFocus) render();
}
void AssistantQuestions::hideEvent(QHideEvent* event) {
    if (fixFocus) fixFocus->clear();
    toolGuide->clearMarker();
    toolGuide->leaveTool();
#ifdef GAMS_TUTOR_TRANSPORT
    if (model && model->busy()) {
        ++generation;
        model->cancel();
        render();
    }
#endif
    QDockWidget::hideEvent(event);
}
void AssistantQuestions::closeEvent(QCloseEvent* event) {
    QDockWidget::closeEvent(event);
    if (!event->isAccepted()) return;
    if (practiceSession) practiceSession->pause();
    if (controlCourse && chatProgress >= 0) controlCourse(LessonControl::End);
    leaveDocument();
}
void AssistantQuestions::leaveDocument() {
    fix.reset();
    dismissWelcome();
    optionsToggle->setChecked(false);
    toolGuide->follow(nullptr);
    coaching = {};
    coachMuted = false;
    practiceCoach->hide();
    discussed = displayed = {};
    document = {};
    clear();
    entry->clear();
}
void AssistantQuestions::refreshBuildAnswers() {
    if (fix && fix->hint.kind == FixHint::Build) {
        if (structureFix()) {
            sync();
            if (structureFix()) checkStructure(capture());
        } else fix.reset();
        render();
    }
    if (!turns.isEmpty() && turns.constLast().answer.buildAnswer) {
        ++generation;
#ifdef GAMS_TUTOR_TRANSPORT
        model->cancel();
#endif
    }
    if (turns.removeIf([](const Turn& t) { return t.answer.buildAnswer; })) render();
}
void AssistantQuestions::sync(bool force) {
    auto c = capture();
    const auto doc = c.draft ? c.draft->documentId() : QUuid();
    const auto rev = c.draft ? c.draft->revision() : 0;
    toolGuide->follow(c.lessonTool);
    observePractice(c, doc != document);
    if (doc != document || c.chatProgress < 0) mode = GuidanceMode::Automatic;
    updateCoach(c, doc != document);
    if (c.chatProgress >= 0 && !c.paused && !c.walking && c.repairStage < 0) {
        // Keep warnings and locations intact. The short view omits the room checklist.
        if (mode == GuidanceMode::Brief && c.room) {
            const auto list = c.room->checklist();
            const auto pos = c.lesson.indexOf("\n" + list);
            if (pos >= 0) c.lesson.remove(pos, list.size() + 1);
        } else if (c.readAdvice && (mode == GuidanceMode::Detailed ||
                   (mode == GuidanceMode::Automatic && !coachMuted && !coaching.suppressed()))) {
            const auto advice = c.readAdvice(mode == GuidanceMode::Detailed);
            if (!advice.isEmpty() && !c.lesson.contains(advice))
                c.lesson += "\n\n" + uiText("分步指导") + "\n" + advice;
        }
    }
    const bool sameLesson = beginner == c.beginner && repairStage == c.repairStage && !force && course == c.course &&
        progressMaximum == c.progressMaximum && stageReady == c.stageReady && difficulty == c.difficulty &&
        roomPlan == c.roomPlan && chatProgress == c.chatProgress &&
        paused == c.paused && awaitingFeedback == c.awaitingFeedback && nextCourse == c.nextCourse &&
        document == doc && revision == rev && language == uiLanguage() && lesson == c.lesson;
    const bool newSelection = document != doc || selection != c.selection || selected != c.selected ||
                              multiple != c.multiple || selectedBrushes != c.brushes;
    if (!newSelection && sameLesson && walking == c.walking && linkHint == c.linkHint && linkPair == c.linkPair) {
        if (selectionReady != bool(c.selectionScene)) {
            updateSelectionAction(c);
            refreshMapOptions();
        }
        return;
    }
    const bool resetFocus = force || doc.isNull() || document != doc || language != uiLanguage() ||
                            course != c.course || roomPlan != c.roomPlan || paused != c.paused || walking != c.walking ||
                            (chatProgress < 0) != (c.chatProgress < 0);
    if (resetFocus) discussed = displayed = {};
    if (resetFocus || c.chatProgress >= 0) fix.reset();
    bool lostFix = false;
    if (fix && revision != rev) {
        fix->hint.evidence.clear();
        const int id = fix->hint.entity;
        lostFix = id >= 0 && (!c.draft || c.draft->rowOfEntity(id) < 0 ||
                              c.draft->firstValue(id, "classname") != fix->entityType);
        if (lostFix) fix.reset();
        if (fix && fixFocus) checkFixProgress(c);
    }
    if (selected != c.selected || multiple != c.multiple || selection != c.selection)
        discussed.explicitTarget = false;
    // Selection changes often replace only the short hint below the same heading.
    // Never retain a conversation, a proposed task or the old document's evidence.
    const bool inlineOnly = !c.beginner && !beginner && repairStage == c.repairStage && !resetFocus && chatProgress >= 0 && chatProgress == c.chatProgress &&
        progressMaximum == c.progressMaximum && awaitingFeedback == c.awaitingFeedback &&
        nextCourse == c.nextCourse && turns.isEmpty() && !proposal && !searching &&
        !lesson.isEmpty() && introduction == lesson && !c.lesson.isEmpty() &&
        lesson.section('\n',0,0) == c.lesson.section('\n',0,0);
    auto* panel = static_cast<AssistantBody*>(mainPage());
    if (inlineOnly && revision == rev && isFloating() && !isAncestorOf(QApplication::focusWidget()) && selected != c.selected)
        panel->selectionChanged(context, introduction == c.lesson ? nullptr : history->viewport());
    else panel->flush();
    const auto current = lessonFocus(c);
    // The learner may act on the inline hint before asking a single question.
    if (!resetFocus && displayed.topic == Topic::Issue && revision != rev &&
        (discussed.topic == Topic::None || discussed.topic == Topic::Step))
        discussed = displayed;
    displayed = current;
    // Bound an unanswered topic to the same eight revisions as the small chat window.
    if (!fix && rev > discussed.revision && rev - discussed.revision > 8) discussed = {};
    if (document != doc) entry->clear();
    document = doc;
    revision = rev;
    if (language != uiLanguage()) {
        language = uiLanguage();
        translateGuides(*this);
        assistantTabs->setTabText(0,uiText("地图助手"));
        assistantTabs->setTabText(1,uiText("AI 助手"));
        int tab = 0;
        for (const char* name : {"当前选择","地图检查","学习中心"}) {
            categories->setTabText(tab,uiText(name));
            categories->setTabToolTip(tab++,uiText(name));
        }
        findChild<QAction*>("questionBasics")->setVisible(language == "zh-CN");
    }
    lesson = c.lesson;
    beginner = c.beginner;
    course = c.course;
    roomPlan = c.roomPlan;
    progressMaximum = c.progressMaximum;
    stageReady = c.stageReady;
    difficulty = c.difficulty;
    chatProgress = c.chatProgress;
    nextCourse = c.nextCourse;
    repairStage = c.repairStage;
    paused = c.paused;
    awaitingFeedback = c.awaitingFeedback;
    linkHint = c.linkHint;
    setWindowTitle(uiText("地图助手"));
    selectedBrushes = c.brushes;
    selection = c.selection;
    walking = c.walking;
    selected = c.selected;
    multiple = c.multiple;
    const auto key = !multiple && c.draft && selected >= 0
        ? c.draft->firstValue(selected, "classname").left(60) : QString();
    worldBrush = key == "worldspawn" && !selectedBrushes.isEmpty();
    updateSelectionAction(c);
    const auto articleId = guideArticle(key.toLower());
    auto* article = findChild<QAction*>("questionGuide_" + articleId);
    auto* related = mapOptions->findChild<QPushButton*>("mapRelated");
    related->setText(article ? article->text() : QString());
    related->setToolTip(related->text());
    related->setProperty("article", articleId);
    if (newSelection) {
        const bool hasSelection = selected >= 0 || multiple || worldBrush;
        categories->setTabEnabled(0, hasSelection);
        categories->setCurrentIndex(hasSelection ? 0 : 1);
        if (!inChat() && chatProgress < 0) optionsToggle->setChecked(false);
    }
    refreshMapOptions();
    const auto label = worldBrush ? uiText("%1 块固体").arg(selectedBrushes.size())
        : multiple ? uiText("多选") : key.isEmpty() ? uiText("未选择")
        : "#" + QString::number(selected) + " · " + key;
    const auto heading = mode == GuidanceMode::Brief ? uiText("简短提示") :
                         mode == GuidanceMode::Detailed ? uiText("详细指导") : QString();
    context->setText(beginner ? uiText("新手引导") : heading.isEmpty() ? label : heading + "    " + label);
    context->setToolTip(context->text());
    if (chatProgress >= 0) {
        // A selection can change just the badge. Keep the lesson text and scroll position.
        if (sameLesson && turns.isEmpty() && introduction == lesson && !searching) return;
        if (inlineOnly) {
            if (introduction == lesson) return;
            auto* transcript = history->document();
            const auto body = transcript->firstBlock().next();
            if (body.isValid()) {
                introduction = lesson;
                QTextCursor cursor(body);
                cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
                // As in <br>, keep the hint in one paragraph. Insert literal text only.
                cursor.insertText(QString(lesson).replace('\n', QChar::LineSeparator), QTextCharFormat{});
                history->moveCursor(QTextCursor::Start);
                history->verticalScrollBar()->setValue(0);
                return;
            }
        }
        clear(lesson);
        return;
    }
    QString greeting;
    if (worldBrush) {
        greeting = selectionAction == SelectionAction::Mountains
            ? QStringLiteral("选中了一横一纵两座山。助手会在练习副本里补上 L 形转角，原图保持不变。")
            : brushSummary(c);
    } else if (!key.isEmpty()) {
        greeting = uiText("你选中了 %1。").arg(key);
        const auto purpose = guidePurpose(key.toLower());
        if (!purpose.isEmpty()) greeting += "\n" + purpose;
        if (!multiple && c.draft) {
            for (const char* field : {"targetname", "target"}) {
                const auto value = c.draft->firstValue(selected,field).left(96);
                if (!value.isEmpty()) greeting += "\n" + QString::fromLatin1(field) + " = " + value;
            }
        }
    } else if (multiple) {
        greeting = linkHint.isEmpty() ? uiText("选中了多个实体，请单选一个查看属性。") : linkHint;
    }
    if (!lesson.isEmpty()) {
        if (!greeting.isEmpty()) greeting += "\n\n";
        greeting += lesson;
    }
    clear(lostFix ? uiText("上次的对象已删除或类型已改变，请重新选择。") : greeting);
}
void AssistantQuestions::render() {
    static_cast<AssistantBody*>(mainPage())->flush();
    const bool learning = chatProgress >= 0;
    const bool chat = inChat();
    mapOptions->setVisible(!chat && !learning && !proposal && !optionsToggle->isChecked() && !fix);
    fixControls->setVisible(fix.has_value());
    if (fixFocus && !fix) fixFocus->clear();
    QString scope;
    switch (discussed.topic) {
    case Topic::Map:
    case Topic::MapFaults: scope = uiText("整张地图"); break;
    case Topic::Build: scope = uiText("上次编译"); break;
    case Topic::Inspection:
    case Topic::Chain:
    case Topic::Inputs:
    case Topic::Outputs:
    case Topic::Faults: scope = "#" + QString::number(discussed.entity); break;
    default: break;
    }
    mapRecheck->setVisible(!scope.isEmpty() && !walking && !paused && !searching);
    if (!scope.isEmpty()) {
        mapRecheck->setText(uiText("复查刚才的问题") + " · " + scope);
        mapRecheck->setToolTip(mapRecheck->text());
    }
    handoff->setVisible(!fix && !chat && !learning && apiState == ApiState::Enabled && !turns.isEmpty() && !searching);
    entry->setPlaceholderText(learning ? uiText("输入问题…  Esc 返回地图") : uiText("输入制图问题…"));
    progress->setVisible(learning);
    findChild<QAction*>("questionCoursePractice")->setEnabled(learning);
    next->setVisible(learning && !paused && !nextCourse.isEmpty());
    next->setText("→  " + nextCourse);
    repair->setVisible(learning && repairStage >= 0 && !paused && !walking && !proposal);
    if (learning) {
        progress->setFormat(lesson.section('\n', 0, 0) + "   %v / %m");
        progress->setMaximum(progressMaximum > 0 ? progressMaximum :
                             course == int(LessonCourse::FirstMap) ? FirstMapProgress::Count : 4);
        progress->setValue(chatProgress);
    }
    const bool choosing = !turns.isEmpty() && turns.constLast().answer.chooseDoor;
    doorChoices->setVisible(choosing);
    goalActions->setVisible(proposal.has_value());
    const auto* pending = paused || walking || turns.isEmpty() ? nullptr : &turns.constLast().answer;
    const bool choosingObject = pending && (!pending->choiceField.isEmpty() || pending->choiceTopic != Topic::None);
    const bool choosingScope = pending && pending->chooseScope;
    findChild<QPushButton*>("referenceCompare")->setVisible(choosingObject && !pending->choiceField.isEmpty());
    referenceChoices->setVisible(choosingObject);
    scopeChoices->setVisible(choosingScope);
    using Panel = TutorialAnswer::MemoryPanel;
    const auto panel = turns.isEmpty() ? Panel::None : turns.constLast().answer.memoryPanel;
    memoryActions->setVisible(panel != Panel::None);
    if (panel != Panel::None) {
        const auto showAction = [&](const char* id, bool visible) {
            memoryActions->findChild<QPushButton*>(id)->setVisible(visible);
        };
        showAction("memoryEnable", panel == Panel::Disabled);
        showAction("memoryRetry", panel == Panel::Retry && !paused && !walking);
        showAction("memoryClear", panel == Panel::Enabled || panel == Panel::Retry);
        showAction("memoryKeep", panel == Panel::Confirm);
        showAction("memoryConfirm", panel == Panel::Confirm);
    }
    const bool answering = !paused && !walking && questionSkill != guidance::Skill::None;
    const bool offering = pending && pending->offerQuiz;
    reviewChoices->setVisible(answering);
    reviewAgain->setVisible(offering);
    openGuide->setVisible(openGuide->isEnabled() && !practiceSession.isNull() && !learning && !proposal);
    findChild<QPushButton*>("lessonExplain")->setVisible(language == "zh-CN" && learning && !walking &&
        !paused && !proposal && (course == int(LessonCourse::Door) || course == int(LessonCourse::FirstMap)));
    findChild<QPushButton*>("questionEnd")->setVisible(learning);
    controls->setVisible(learning);
    pause->setText(paused ? uiText("继续跟练") : uiText("暂停跟练"));
    pause->setVisible(!awaitingFeedback);
    stuck->setVisible(!paused && !awaitingFeedback && !choosingObject && !choosingScope && !answering && !proposal);
    moved->setVisible(awaitingFeedback);
    still->setVisible(awaitingFeedback);
    const bool dark = history->palette().base().color().lightness() < 128;
    const QString accent = dark ? "#91caff" : "#175baa";
    const QString tint = dark ? "#233951" : "#e9f2ff";
    const auto author = "<b style='color:" + accent + "'>" + (chat ? uiText("AI 助手") : uiText("地图助手")) + "</b>";
    QString html;
    if (turns.isEmpty() && beginner && !lesson.isEmpty() && introduction == lesson) {
        const auto instruction = lesson.section('\n', 1, 1);
        const auto detail = lesson.section('\n', 2).trimmed();
        html = "<p style='color:" + accent + "'><b>" + uiText("现在试一试") + "</b></p><p><b>" +
               plain(instruction) + "</b></p>";
        if (!detail.isEmpty()) html += "<p>" + plain(detail) + "</p>";
    } else if (turns.isEmpty() && !introduction.isEmpty()) {
        html = author + "<p>" + plain(introduction) + "</p>";
    } else if (turns.isEmpty() && !chat) {
        html = "<p><b>" + uiText("选择实体或固体，查看相关选项。") + "</b></p><p>" +
               uiText("把鼠标停在左侧的工具图标上，就能看到用法。") + "</p>";
    } else if (turns.isEmpty()) {
        html = author + "<p>" + uiText("把鼠标停在左侧的工具图标上，就能看到用法。") +
               "</p><p>" + uiText("也可以直接问我，比如「这个工具怎么用？」") + "</p>";
        if (language == "zh-CN") html += "<p>试试「怎么复制物体」或「在练习图演示画方块」。</p>";
    }
    for (const auto& turn : std::as_const(turns)) {
        const auto& a = turn.answer;
        if (!chat && &turn != &turns.constLast()) continue;
        if (!chat) {
            html += "<p style='color:" + accent + "'><b>" + plain(turn.question) + "</b></p>";
        } else {
            html += "<table width='100%' cellspacing='0' cellpadding='8'><tr><td bgcolor='" + tint +
                    "' align='right' style='color:" + accent + "'><b>";
            if (&turn == &turns.constLast()) html += "<a name='latest'></a>";
            html += uiText("你") + "</b><br>" + plain(turn.question) + "</td></tr></table><p>" + author + "</p>";
        }
        auto section = [&](const char* heading, const QString& body) {
            if (!body.isEmpty()) html += "<p><b>" + uiText(heading) + "</b><br>" + plain(body) + "</p>";
        };
        section("本机检查", a.facts);
        if (!chat && !learning && !walking && !paused && !fix) {
            QStringList links;
            const auto link = [&](const QString& url, const QString& label) {
                return "<a style='color:" + accent + "' href='" + url + "'>" + plain(label) + "</a>";
            };
            for (const auto& hint : a.fixes) {
                auto line = QString("[%1] ").arg(hint.number);
                if (locateIssueEntity && a.issueEntities.contains({hint.number, hint.entity}))
                    line += link(issueLink(generation, hint.number), uiText("定位实体") + " #" +
                                 QString::number(hint.entity)) + " &nbsp; · &nbsp; ";
                line += link(QString("fix:%1/%2").arg(generation).arg(hint.number), uiText("教我修复"));
                links << line;
            }
            if (a.topic == Topic::Map)
                links << link(QString("fix:%1/report").arg(generation), uiText("排查故障"));
            if (!links.isEmpty()) html += "<p>" + links.join("</p><p>") + "</p>";
        }
        section("参考说明", a.guidance);
        if (&turn == &turns.constLast() && a.mountainExample && openMountainDemo)
            html += "<p><a style='color:" + accent + "' href='steps:mountain'>在练习副本连接</a></p>";
        if (&turn == &turns.constLast() && !a.operation.isEmpty()) {
            const auto link = [&](const QString& id, const QString& label) {
                return "<a style='color:" + accent + "' href='steps:" + id + "'>" + label + "</a>";
            };
            QStringList links;
            if (openToolDemo && hasLiveDemo(a)) links << link("live", "在练习图演示");
            if (openPointLinkPractice && a.operation == "顶点对齐移动") links << link("align", "在新图练习对齐两个方块");
            if (a.operationStep < 0) links << link("start", "分步演示（文字）");
            else {
                if (a.operationStep > 0) links << link("back", "上一步");
                if (a.operationStep + 1 < a.operationCount) links << link("next", "下一步");
                links << link("all", "全部步骤");
            }
            html += "<p>" + links.join("　") + "</p>";
        }
        if (chat) section("AI 补充解释", turn.supplement);
        section("依据", a.source);
    }
    history->setHtml(fix ? fixPage(accent) : html);
    coach->setVisible(guidePair && !turns.isEmpty() && turns.last().answer.guidedSubject >= 0);
    if (chat && !turns.isEmpty()) QTimer::singleShot(0, history, [this] { if (inChat()) history->scrollToAnchor("latest"); });
    bool canPreview = !searching && !turns.isEmpty() &&
        (!turns.last().answer.references.isEmpty() || turns.last().answer.search || choosing);
#ifdef GAMS_TUTOR_TRANSPORT
    canPreview = canPreview && !model->busy();
    cancel->setVisible(chat && model->busy());
#endif
    more->setVisible(chat && canPreview);
}

bool AssistantQuestions::handleLesson(const QString& question, TutorialAnswer& answer) {
    auto text = question.simplified().toLower();
    while (!text.isEmpty() && QStringLiteral("。！!?？").contains(text.back())) text.chop(1);
    const auto matches = [&](const char* label, const char* shortForm) {
        return text == uiText(label).toLower() || text == label || text == shortForm;
    };
    if (handleReview(text, answer)) return true;
    if (!startCourse || !controlCourse) return false;
    if (chatProgress >= 0) {
        const bool mute = matches("暂停主动提示", "先别提醒我");
        if (mute || matches("恢复主动提示", "继续提醒我")) {
            proposal.reset();
            coachMuted = mute;
            if (!mute) {
                mode = GuidanceMode::Automatic;
                coaching = {};
            }
            sync(true);
            answer.facts = lesson;
            answer.guidance = mute ? uiText("已暂停本课主动提示。基本检查仍保留。")
                                   : uiText("已恢复本课主动提示。");
            return true;
        }
        const bool automatic = matches("自动指导", "auto guidance");
        const bool brief = matches("简短提示", "brief hints");
        if (automatic || brief || matches("详细指导", "detailed guidance")) {
            mode = automatic ? GuidanceMode::Automatic : brief ? GuidanceMode::Brief : GuidanceMode::Detailed;
            sync(true);
            answer.facts = lesson;
            return true;
        }
    }
    const auto teaching = teachingRequest(text);
    // A single-button lesson cannot validate an interlock or a timed sequence.
    if (teaching.contains("按钮") || teaching.contains("开关") || teaching.contains("联锁")) {
        const auto guide = tutorials::guideForQuestion(teaching);
        if (guide == "interlock" || guide == "sequence") {
            proposal.reset();
            return false;
        }
    }
    const bool firstMap = course == int(LessonCourse::FirstMap);
    const bool review = firstMap && !paused && !walking;
    // Match complete commands. "先不要显示标记" must not trigger a positive action.
    static const QRegularExpression forward(R"(^(?:(?:看看|切到|换|再看)?下(?:一个|一处)(?:问题|错误)|(?:换|再看)一个问题)$)");
    static const QRegularExpression back(R"(^(?:看看|切到|返回|回到)?上(?:一个|一处)(?:问题|错误)$)");
    static const QRegularExpression resumeStep(R"(^(?:回到|返回)(?:当前步骤|进度)$)");
    static const QRegularExpression correction(
        R"(^(?:(?:我)?哪(?:里|儿)(?:做)?错了|为什么没(?:过|通过)|我做错了什么|错在哪(?:里)?|哪里(?:需要改|有问题|不对)|还有哪些问题)$)");
    static const QRegularExpression progressQuery(
        R"(^(?:(?:查看|看看|看|显示|我的|当前)?(?:课程|练习)?进度|(?:我)?做到(?:哪|哪一步|第几步)了|还(?:有|差)几步)$)");
    static const QRegularExpression hideMarker(R"(^(?:(?:隐藏|关闭|收起|取消|移除|关掉)(?:标记|高亮)|收起提示|把标记收起来)$)");
    static const QRegularExpression showMarker(
        R"(^(?:指给我看|标给我看|我卡住了|[指标]一下位置|标出位置|(?:帮我|在图上)?标出来|给我指一下|给我看看位置|显示标记)$)");
    // A corridor can be a location for a single light. Building the corridor
    // itself or validating its lighting is outside the placement lesson.
    static const QRegularExpression corridorLight(
        R"(^(?:教我|带我|我想学|开始跟练)(?:在|给|往)(?:这条|已有的?)?走廊(?:里|内|上方)?(?:放置?|加|添加|装)(?:一?[个盏])?(?:灯|点光源)$)");
    if ((teaching.startsWith("教我") || teaching.startsWith("带我") || teaching.startsWith("我想学") ||
         teaching.startsWith("开始跟练")) && MappingGoal::unsupportedFeature(teaching) &&
        !corridorLight.match(teaching).hasMatch()) {
        proposal.reset();
        answer.guidance = uiText("暂时无法完整核对这个目标。请拆成单独的任务。");
        return true;
    }
    if (asksWhichDoor(teaching)) {
        if (!capture().draft) return false;
        proposal.reset();
        answer.chooseDoor = true;
        answer.guidance = uiText("想先做一扇滑动门，还是学习用按钮开门？");
        return true;
    }
    if (startGoal && handleGoal(text, answer)) return true;
    if (auto requested = requestedCourse(teaching)) {
        if (!capture().draft) return false;
        startCourse(*requested);
    } else if (chatProgress < 0) {
        return false;
    } else if (review && (resumeStep.match(teaching).hasMatch() || text == uiText("回到当前步骤").toLower())) {
        controlCourse(LessonControl::ReturnToStep);
    } else if (review && (forward.match(teaching).hasMatch() || text == uiText("下一个问题").toLower())) {
        controlCourse(LessonControl::NextIssue);
    } else if (review && (back.match(teaching).hasMatch() || text == uiText("上一个问题").toLower())) {
        controlCourse(LessonControl::PreviousIssue);
    } else if (correction.match(teaching).hasMatch() || (firstMap && progressQuery.match(teaching).hasMatch())) {
        answer.facts = mode == GuidanceMode::Brief ? capture().lesson : lesson;
        return true;
    } else if (matches("结束跟练", "结束") || text == "结束任务" || text == "end lesson") {
        controlCourse(LessonControl::End);
        sync();
        answer.facts = uiText("跟练已结束。");
        return true;
    } else if (matches("暂停跟练", "暂停") || text == "暂停任务" || text == "pause") {
        controlCourse(LessonControl::Pause);
    } else if (matches("继续跟练", "继续") || text == "继续任务" || text == "resume") {
        controlCourse(LessonControl::Resume);
    } else if (awaitingFeedback && matches("我看到门动了", "门动了")) {
        controlCourse(LessonControl::Moved);
    } else if (awaitingFeedback && matches("门没动", "没动")) {
        controlCourse(LessonControl::Still);
    } else if (matches("收起标记", "取消标记") || text == "hide hint" ||
               hideMarker.match(teaching).hasMatch()) {
        controlCourse(LessonControl::HideHint);
    } else if (matches("我卡住了", "卡住了") || text == "stuck" || text == "不会了" || text == "点哪里" ||
               matches("指给我看", "标给我看") || text == "show me" ||
               showMarker.match(teaching).hasMatch()) {
        if (repairStage < 0) controlCourse(LessonControl::Hint);
        answer.guidance = capture().helpText();
    } else {
        return false;
    }
    sync();
    answer.facts = lesson;
    if (!paused && chatProgress >= 0) {
        const auto material = answerQuestion("下一步", capture());
        answer.references = material.references;
        answer.source = material.source;
    }
    return true;
}

void AssistantQuestions::ask(const QString& question) {
    const auto q = question.trimmed().left(512);
    if (q.isEmpty()) return;
    fix.reset();
    if (practiceSession) practiceSession->pause();
    dismissWelcome();
    optionsToggle->setChecked(false);
    sync();
    if (searching) {
        ++generation;
        searching = false;
        turns.removeLast();
        render();
    }
#ifdef GAMS_TUTOR_TRANSPORT
    model->cancel();
#endif
    if (entry->text().trimmed() == q) entry->clear();
    static const QRegularExpression live(
        R"(^(?:请|帮我|请帮我)?(?:在练习地?图上?(?:实际|实操)?|实际|实操)演示(?:一下)?\s*(.*?)\s*[？?！!。]*$)");
    const auto request = live.match(q);
    static const QRegularExpression showExample(R"(^(?:请|帮我)?(?:在练习地?图上?)?(?:实际)?演示(?:一下)?[吧。！!]*$)");
    const bool continueMountain = !turns.isEmpty() && turns.constLast().answer.mountainExample &&
                                  showExample.match(q).hasMatch();
    const auto mountain = continueMountain ? MountainRequest::Connect : mountainRequest(q);
    const bool liveRequest = openToolDemo && language == "zh-CN" && request.hasMatch();
    TutorialAnswer operation;
    const auto drawing = checkDrawing ? drawingRequest(q) : DrawingRequest::None;
    static const QRegularExpression carveQuery(
        R"(^(?:请|帮我|请帮我)?(?:检查|复查|排查|查看|诊断)(?:一下)?(?:这次|本次|上次|刚才的)?雕刻(?:后|后的)?(?:问题|结果|风险|错误|笔画错误|笔刷错误)?[？?。！!]*$)");
    static const QRegularExpression carveRepair(
        R"(^(?:请帮我|请|帮我)?(?:自动)?(?:修复|修正|处理)(?:一下)?(?:这次|本次|刚才的)?(?:复杂|不规则)?(?:斜切|雕刻))"
        R"((?:(?:和|或|与)(?:复杂|不规则)?(?:斜切|雕刻))?)"
        R"((?:后|产生)?的?(?:笔刷|笔画|固体|碎片|短边|薄片)?(?:错误|问题|风险)?[。！!]*$)");
    const bool repairCut = carveRepair.match(q).hasMatch();
    const bool carve = checkCarve && (repairCut || carveQuery.match(q).hasMatch() ||
        q=="预览雕刻修复" || q=="取消雕刻修复" || q=="下一个雕刻问题");
    const bool interior = checkInterior && InteriorTexture::matches(q);
    if (interior) {
        operation = checkInterior(q);
    } else if (carve) {
        operation = checkCarve(repairCut ? QStringLiteral("自动修复雕刻") : q);
    } else if (drawing != DrawingRequest::None) {
        operation = checkDrawing(drawing == DrawingRequest::Repair);
    } else if (mountain != MountainRequest::None) {
        if (mountain == MountainRequest::Connect && openMountainDemo) {
            operation.facts = openMountainDemo();
        } else {
            operation.mountainExample = true;
            operation.guidance = "选中一横一纵两座完整山体。助手会在练习副本里找出相邻端面，"
                                 "用多块凸固体补齐转角，检查两端接缝。图中还没有山体时，取消选择即可看内置示例。";
            operation.source = "TWHL · Why brushes can't be concave · GAMS 山体连接演示";
        }
    } else if (liveRequest) {
        const auto name = request.captured(1);
        if (name == "11个工具" || name == "11 个工具" || name == "全部工具") {
            if (openToolDemo(ToolPractice::allTools)) return;
        } else {
            if (name.isEmpty() && !turns.isEmpty() && !turns.constLast().answer.operation.isEmpty())
                operation = turns.constLast().answer;
            else basicOperation(name, operation);
            if (hasLiveDemo(operation) && openToolDemo(operation.toolIndex)) return;
        }
        operation.guidance.prepend("这项操作还不能在练习图自动演示。可以试试「在练习图演示画方块」或「在练习图演示贴图」。\n");
    }
    const bool referringElsewhere = discussed.explicitTarget && (multiple || selected != discussed.entity);
    const auto previous = turns.isEmpty() || referringElsewhere ? QString() : turns.last().answer.subject;
    TutorialAnswer answer = std::move(operation);
    // A complete field question such as “我想看看这盏灯的亮度” is not a request to start a lesson.
    toolGuide->clearMarker();
    const auto* prior = turns.isEmpty() ? nullptr : &turns.constLast().answer;
    const bool operationHandled = interior || carve || drawing != DrawingRequest::None ||
                                  mountain != MountainRequest::None || liveRequest;
    // While previewing a plan, “不要编译” removes a stage. Outside the
    // preview the ordinary read-only conversation rules still apply.
    const bool revised = !operationHandled && reviseGoal(q, answer);
    const bool handled = operationHandled || (!revised && (
        (prior && !prior->operation.isEmpty() && basicOperation(q, answer, prior)) ||
        toolGuide->answer(q, answer) || handleConversation(q, answer) || fieldDialogue(q, answer)));
    if (handled) {
        proposal.reset();
        previousProposal.reset();
        questionSkill = guidance::Skill::None;
    }
    const bool command = revised || (!handled && handleLesson(q, answer));
    const bool followed = handled || (!command && followUp(q, capture(), answer));
    if (!command && !followed) {
        auto state = capture();
        if (!turns.isEmpty() && !referringElsewhere) state.previousField = turns.constLast().answer.field;
        auto follow = q.simplified();
        while (!follow.isEmpty() && QStringLiteral("。！!?？").contains(follow.back())) follow.chop(1);
        const bool rephrase = follow == "换个说法" || follow == "没听懂" || follow == "能换种说法吗" ||
                              follow == "说简单点" || follow == "什么意思";
        if (rephrase && !state.previousField.isEmpty()) {
            answer = answerQuestion(state.previousField, state, previous);
            if (state.previousField == "target")
                answer.guidance = uiText("target 填要找到的对象名。例如按钮要打开名为 gate 的门，就填 gate。");
            else if (state.previousField == "targetname")
                answer.guidance = uiText("targetname 是这个对象自己的名字。其他对象用这个名字找到它。");
            else if (previous == "func_door" && state.previousField == "speed")
                answer.guidance = uiText("speed 控制门的移动速度。走同样的距离，速度加倍，时间减半。");
            else if (const auto meaning = explainField(previous, state.previousField); !meaning.isEmpty())
                answer.guidance = meaning;
        } else if (rephrase && !state.lesson.isEmpty()) {
            answer = answerQuestion("下一步", state);
            answer.guidance = state.helpText();
        } else if (rephrase && !turns.isEmpty() && !turns.constLast().answer.references.isEmpty()) {
            const auto& last = turns.constLast().answer;
            answer.subject = last.subject;
            answer.references = last.references;
            answer.guidance = last.references.first().section('\n', 0, 1);
            answer.source = last.source;
        } else answer = answerQuestion(q, state, previous);
    }
    if (!followed) {
        if (command && !proposal && !answer.chooseDoor && chatProgress >= 0) answer.topic = Topic::Step;
        remember(capture(), answer);
    }
    // Always re-evaluate commands and actions first. Only reuse an identical
    // local reply while its original context and visible controls still apply.
    if (command && !proposal && !searching && !turns.isEmpty() && !answer.search) {
        const auto& previousTurn = turns.constLast();
        if (previousTurn.question == q && previousTurn.answer == answer && previousTurn.supplement.isEmpty()) {
            history->scrollToAnchor("latest");
            return;
        }
    }
    const auto ticket = ++generation;
    toolGuide->showOperation(answer);
    if (proposal && !turns.isEmpty() && turns.constLast().answer.guidance == answer.guidance)
        turns.removeLast();
    if (turns.size() >= 8) turns.removeFirst();
    turns.append({q, answer, {}});
    searching = answer.search;
    if (searching) {
        turns.last().answer.guidance = uiText("正在查找本机教程…");
        using Results = QList<tutorials::Reading>;
        auto* job = new QFutureWatcher<Results>(this);
        connect(job, &QFutureWatcher<Results>::finished, this, [this, job, ticket] {
            job->deleteLater();
            if (ticket != generation) return;
            sync();
            if (ticket != generation) return;
            searching = false;
            auto& a = turns.last().answer;
            const auto readings = job->result();
            a.guidance = uiText("没有找到可靠依据。请补充实体类名、属性名或具体操作。");
            if (!readings.isEmpty()) {
                const auto& r = readings.first();
                QStringList notes = r.steps;
                notes.removeAll({});
                if (!notes.isEmpty() || !r.passage.isEmpty()) {
                    a.guidance = r.title + "\n" + (notes.isEmpty() ? r.passage.left(600) : notes.join('\n'));
                    if (!notes.isEmpty()) a.references << a.guidance;
                    a.source = r.site + " · " + r.sourceTitle + "\n" + r.url;
                    if (r.fromLocalArticle && notes.isEmpty())
                        a.source += " · §" + QString::number(r.paragraph) + " · SHA-256 " + r.digest.left(12);
                }
            }
            render();
        });
        job->setFuture(QtConcurrent::run([q, lang = language] { return tutorials::study(q, lang); }));
    }
    render();
    if (inChat()) entry->setFocus();
}

void AssistantQuestions::explain() {
    sync();
    if (!inChat() || turns.isEmpty() || searching || !isVisible()) return;
#ifdef GAMS_TUTOR_TRANSPORT
    if (model->busy()) return;
    const auto ticket = generation;
#endif
    const auto& last = turns.constLast();
    TutorRequest request{port, modelName, last.question, last.answer.references};
#ifdef GAMS_GEMINI_ASSISTANT
    request.gemini = GeminiSession::current().enabled();
    if (request.gemini) request.model = TutorRequest::geminiModel();
#endif
    if (request.references.isEmpty()) {
        if (!last.answer.search && !last.answer.chooseDoor) return;
        for (const auto& info : lessonList()) {
            if (last.answer.chooseDoor && info.course != LessonCourse::Bind && info.course != LessonCourse::Door) continue;
            request.courses << info.id;
            request.references << uiText(info.title.toUtf8().constData());
        }
    }
    QString optionalStep;
    if (chatProgress >= 0 && !paused && course >= 0 && course < lessonList().size()) {
        optionalStep = uiText(lessonList().at(course).title.toUtf8().constData()) +
                       " · " + QString::number(chatProgress) + "/" + QString::number(progress->maximum());
    }
    if (!previewTutorRequest(this, request, optionalStep)) return;
#ifdef GAMS_TUTOR_TRANSPORT
    sync();
    if (!inChat() || !isVisible() || generation != ticket || turns.isEmpty()) return;
    port = request.port;
    modelName = request.model;
    const auto receive = [this, ticket](const TutorReply& result) {
        sync();
        if (ticket != generation || turns.isEmpty() || !isVisible()) return;
        auto& supplement = turns.last().supplement;
        supplement = result.explanation.isEmpty()
            ? uiText("模型不可用或回复未通过检查，保留本机答案。") : result.explanation;
        for (const auto& info : lessonList())
            if (!result.course.isEmpty() && info.id == result.course)
                supplement += "\n" + uiText("更多") + " → " + uiText("选课") + " → " + uiText(info.title.toUtf8().constData());
        setApiState(result.explanation.isEmpty() ? ApiState::Unavailable : ApiState::Enabled);
        render();
    };
#ifdef GAMS_GEMINI_ASSISTANT
    if (request.gemini) GeminiSession::current().send(*model,request,receive);
    else
#endif
        model->send(request,receive);
    render();
#endif
}
} // namespace gams
