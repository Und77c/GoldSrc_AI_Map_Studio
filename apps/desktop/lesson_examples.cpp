#include "assistant_questions.h"
#include "basic_operations.h"
#include "door_lesson.h"
#include "tutorial_lessons.h"
#include "ui_language.h"
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTextBrowser>

namespace gams {
namespace {
using Room = FirstMapProgress;
constexpr unsigned starter = Room::starterPlan();
struct Page {
    const char *title, *why, *actions, *check, *rescue;
    const char* demo = nullptr;
};
constexpr Page roomPages[] = {
    {"搭出空心房间", "先做一个实心方块，再把中间掏空。地板、天花板和四面墙把玩家围在室内。",
     "点左侧方块工具。把绘制厚度设成 160，选一张砖纹理。|在顶视图沿蓝框从 1 拖到 2，画约 256 × 256 的矩形，松手按 Enter。|只选这个方块，按 Ctrl+H，向内掏空 16，点「生成墙体」。",
     "从侧面能看见内部空隙。助手认出本次生成的六块墙，房间这一步就完成了。",
     "只有虚线框时，先按 Enter。若房间太小，撤销掏空，再把方块放大。不要再包一层外壳。", "画方块"},
    {"给墙面换贴图", "给其中一面换上醒目的条纹，方便认出刚才改了哪里。",
     "按蓝框提示把房间放到视野中央。|在纹理栏选一张不同的图案，例如条纹。|切换到面纹理工具，在三维视图右键点一面墙。",
     "这面墙换了图案。助手会对照原先的纹理名称。",
     "左键会吸取纹理。若图案没变，重新选条纹，再用右键点刚才房间的墙。", "贴图"},
    {"放好出生点", "出生点决定玩家从哪里出发。俯视时在屋内，高度也要能让人站下。",
     "如果「全图」亮起蓝框，先点它，让放置高度对准屋内。|选点实体工具，在右侧选助手提示的出生点类型。单人练习常用 info_player_start。|在顶视图的蓝圈里单击一次。|从侧视图看高度，再打开「地图 → 出生点与传送检测」。",
     "出生点在室内，有足够的站立空间。按 F5 可以自己试走，按 Esc 返回。",
     "如果卡墙，点「定位阻挡固体」。选中出生点按 Alt+Enter，按助手给出的参考坐标改 origin，再复查。"},
    {"在屋里放灯", "灯的位置决定光从哪里发出。它和出生点是两个不同的物体。",
     "选点实体工具，把右侧的类型换成 light。|在顶视图里点蓝圈，避开出生点。|切到侧视图，检查灯在地板与天花板之间。",
     "助手找到房间内的 light，接下来会检查灯的颜色和亮度。",
     "若又放了一个出生点，按 Ctrl+Z 撤销。选好 light 再点一次。", "放灯"},
    {"调亮灯光", "灯的 _light 字段用四个数表示红、绿、蓝和亮度。",
     "用选择工具只选中房间里的灯，按 Alt+Enter。|双击 _light 的值，试填 255 240 200 150。|点「确定」，再看助手反馈。",
     "颜色不是全黑，最后一项大于零。实际光照效果还要在计算光照后查看。",
     "找不到 _light 时先检查选中的是 light。最后一项为 0 时，即使前三项很大也不会亮。"},
    {"检查编译结果", "编译把编辑用的 MAP 变成可运行的 BSP。打开设置不会开始编译。",
     "按 F9 或点「查看编译设置」，核对当前地图和编译配置。|准备好后再自行决定是否开始。|按 Alt+F3 查看日志，从第一处错误开始排查。",
     "只有当前草稿完整编译通过，这一项才会完成。看完说明或只打开设置都不会过关。",
     "没有配置编译工具时可以先停在这里。若日志提示 leak，检查六面墙之间是否有缝、实体是否跑到了房间外。"}
};
static_assert(std::size(roomPages) == Room::Count);
constexpr Page doorPages[] = {
    {"先选按钮，再选门", "按钮发出信号，门接收信号。顺序决定谁控制谁。",
     "在内置 F5 练习场切到选择工具。|在顶视图单击左侧小条纹按钮。|按住 Ctrl，再单击右侧大门板。",
     "两个物体同时被选中。按钮是 func_button，门是 func_door。",
     "只选到了门或顺序反了，按 Ctrl+Q 清空，再从按钮开始。自己的地图要先把两块固体分别绑定到这两个类。"},
    {"让按钮控制门", "门有一个名字。按钮要把信号发给这个名字。",
     "保留刚才两个物体的选区，按 Ctrl+K。|看助手显示的连接结果。|核对按钮的 target 和门的 targetname，例如两边都是 gate。",
     "助手确认两个字段相符，提示你试门。此时还需要亲眼确认门会移动。",
     "若提示已有目标，先核对原有连接。若门名重复，给这扇门单独取名，再检查按钮指向谁。"},
    {"走过去试门", "连线正确只是第一关。还要试试玩家能否按到按钮、能否穿过门洞。",
     "按 F5，走到条纹按钮旁，面对按钮。|按窗口提示的使用键，默认是 E。观察门板，再试着穿过去。|退出漫游，如实点「我看到门动了」或「门没动」。",
     "门板移开，玩家能从开口走过去。助手会把你的观察和连线检查分开记录。",
     "自由飞行时机关暂停。先切回行走，靠近按钮再试。仍不动就返回编辑器复查连接。"}
};
} // namespace

void AssistantQuestions::setExampleLauncher(LaunchExample launch) {
    auto* open = mapOptions->findChild<QPushButton*>("mapExamples");
    open->setEnabled(true);
    connect(open, &QPushButton::clicked, this, [this, launch] { showLessonExamples(launch); });
    refreshMapOptions();
}

void AssistantQuestions::showLessonExamples(LaunchExample launch) {
    if (uiLanguage() != "zh-CN" || walking) return;
    enum Case { Starter, Full, Door };
    const bool reviewing = !launch;
    int selectedCase = Starter, focus = 0;
    unsigned plan = 0;
    std::array<bool, Room::Count> done{};
    if (reviewing) {
        // Snapshot the checked steps. Never retain a pointer to the draft across UI events.
        const auto state = capture();
        if (state.walking || state.paused || state.chatProgress < 0) return;
        if (state.course == int(LessonCourse::FirstMap) && state.room) {
            plan = state.room->plan;
            selectedCase = plan == starter ? Starter : Full;
            focus = state.room->displayed();
            done = state.room->done;
        } else if (state.course == int(LessonCourse::Door)) {
            selectedCase = Door;
            focus = state.chatProgress >= 4 ? 2 : state.chatProgress >= 3 ? 1 : 0;
        } else return;
    }
    auto* dialog = new QDialog(this);
    dialog->setObjectName("lessonExamples");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(reviewing ? "本步详解" : "案例跟练");
    dialog->resize(800, 510);
    auto font = dialog->font();
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 1);
    dialog->setFont(font);
    auto* grid = new QGridLayout(dialog);
    grid->setContentsMargins(18, 18, 18, 18);
    grid->setSpacing(12);
    auto* coursePicker = new QComboBox;
    coursePicker->setAccessibleName("选择练习");
    coursePicker->addItems({"入门 · 搭房间，放出生点", "完整练习 · 第一张地图", "互动机关 · 按钮开门"});
    coursePicker->setCurrentIndex(selectedCase);
    coursePicker->setVisible(!reviewing);
    grid->addWidget(coursePicker, 0, 0);
    auto* note = new QLabel(reviewing ? "翻页只查看说明。关掉窗口，回到原来的步骤继续做。" :
                                      "左侧可以换课。开始跟练时会另开练习图，从第一步做起。");
    note->setWordWrap(true);
    grid->addWidget(note, 0, reviewing ? 0 : 1, 1, reviewing ? 3 : 2);
    auto* pages = new QListWidget;
    pages->setAccessibleName("练习步骤");
    pages->setStyleSheet("QListWidget::item { padding: 10px 6px; }"
                         "QListWidget::item:selected { background: #2266be; color: white; }");
    auto* details = new QTextBrowser;
    details->setAccessibleName("步骤和排查方法");
    details->document()->setDocumentMargin(16);
    grid->addWidget(pages, 1, 0);
    grid->addWidget(details, 1, 1, 1, 2);
    grid->setColumnStretch(1, 1);
    auto* watch = new QPushButton;
    watch->setObjectName("exampleWatch");
    auto* start = new QPushButton("新开练习图跟练");
    start->setObjectName("exampleStart");
    start->setVisible(!reviewing);
    auto* back = new QPushButton(reviewing ? "回到练习" : "关闭");
    for (auto* action : {back, watch, start}) {
        action->setAutoDefault(false);
        action->setMinimumHeight(34);
    }
    start->setStyleSheet("QPushButton { background: #62dafa; color: #072635; font-weight: bold;"
                         " border-radius: 4px; padding: 0 18px; } QPushButton:hover { background: #a2edff; }"
                         "QPushButton:focus { border: 2px solid #2266be; }");
    grid->addWidget(back, 2, 0);
    grid->addWidget(watch, 2, 1, 1, reviewing ? 2 : 1);
    grid->addWidget(start, 2, 2);
    auto* reading = relatedLessonButton(dialog);
    grid->addWidget(reading, 3, 1, 1, 2);
    const auto display = [=, this] {
        if (!pages->currentItem()) return;
        const auto index = pages->currentItem()->data(Qt::UserRole).toInt();
        const auto& page = coursePicker->currentIndex() == Door ? doorPages[index] : roomPages[index];
        static constexpr const char* roomReading[] = {"leak", "wad", "leak", "light", "relight", "compile"};
        static_assert(std::size(roomReading) == Room::Count);
        setRelatedLesson(reading, coursePicker->currentIndex() == Door ? "door" : roomReading[index]);
        auto html = QString("<h2>%1</h2><p>%2</p><hr>").arg(page.title, page.why);
        int n = 0;
        for (const auto& step : QString::fromUtf8(page.actions).split('|'))
            html += QString("<p><b>%1.</b>　%2</p>").arg(++n).arg(step.toHtmlEscaped());
        html += QString("<p><b>做对了</b>　%1</p><p><b>卡住了</b>　%2</p>").arg(page.check, page.rescue);
        TutorialAnswer example;
        const bool playable = openToolDemo && page.demo && basicOperation(page.demo, example) && hasLiveDemo(example);
        watch->setVisible(playable);
        watch->setProperty("tool", playable ? QVariant(example.toolIndex) : QVariant{});
        if (playable) {
            watch->setText("单独看「" + example.operation + "」演示");
            html += "<p>演示只展示这个工具，会另开练习图。看完从「窗口 → 已打开的地图」切回来。</p>";
        }
        details->setHtml(html);
    };
    const auto populate = [=] {
        const QSignalBlocker block(pages);
        pages->clear();
        const bool door = coursePicker->currentIndex() == Door;
        const auto mask = coursePicker->currentIndex() == Starter ? starter : plan;
        const int count = door ? int(std::size(doorPages)) : int(std::size(roomPages));
        int row = 0;
        for (int i = 0; i < count; ++i) {
            if (!door && mask && !(mask & Room::bit(Room::Step(i)))) continue;
            const auto& page = door ? doorPages[i] : roomPages[i];
            const auto mark = reviewing && !door && done[i] ? QString("✓") : QString::number(pages->count() + 1);
            if (i <= focus) row = pages->count();
            auto* item = new QListWidgetItem(mark + "   " + page.title, pages);
            item->setData(Qt::UserRole, i);
        }
        pages->setCurrentRow(row);
        display();
    };
    connect(coursePicker, &QComboBox::currentIndexChanged, dialog, populate);
    connect(pages, &QListWidget::currentRowChanged, dialog, display);
    connect(back, &QPushButton::clicked, dialog, &QDialog::reject);
    connect(start, &QPushButton::clicked, dialog, [this, dialog, coursePicker, launch] {
        if (!launch) return;
        const int choice = coursePicker->currentIndex();
        dialog->accept();
        if (launch(choice == Door ? LessonCourse::Door : LessonCourse::FirstMap, choice == Starter ? starter : 0u))
            dismissWelcome();
    });
    connect(watch, &QPushButton::clicked, dialog, [this, dialog, watch] {
        const auto tool = watch->property("tool");
        if (!openToolDemo || !tool.isValid()) return;
        dialog->accept();
        if (openToolDemo(tool.toInt())) dismissWelcome();
    });
    populate();
    dialog->open();
}
} // namespace gams
