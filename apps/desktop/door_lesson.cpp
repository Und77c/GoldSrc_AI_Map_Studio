#include "door_lesson.h"
#include "lesson_focus.h"
#include "ui_language.h"
#include <QComboBox>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
QStringList values(const MapDraft& draft, int id, const QString& key) {
    QStringList result;
    const int row = draft.rowOfEntity(id);
    if (row < 0) return result;
    for (const auto& pair : draft.document().entities().at(row).pairs)
        if (draft.display(pair.key) == key) result.append(draft.display(pair.value));
    return result;
}
bool matches(const MapDraft& draft, int id, const QString& type) {
    const int row = draft.rowOfEntity(id);
    if (row < 0 || !draft.editable(id)) return false;
    const auto& entity = draft.document().entities().at(row);
    return entity.region == MapRegion::Known && !entity.brushes.isEmpty() &&
           values(draft, id, "classname") == QStringList{type};
}
} // namespace

DoorLesson::DoorLesson(QWidget* parent, std::function<void()> refresh, std::function<void()> practice,
                       std::function<void()> openRoom)
    : QDialog(parent, Qt::Tool) {
    setObjectName("doorLesson");
    focusHint = new LessonFocus(parent, this, refresh);
    connect(this, &QDialog::finished, this, [refresh] { refresh(); });
    setWindowTitle(uiText("互动跟练"));
    setAttribute(Qt::WA_ShowWithoutActivating);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);
    auto* header = new QHBoxLayout;
    courses = new QComboBox;
    courses->setObjectName("lessonCourse");
    for (const auto& info : lessonList()) courses->addItem(uiText(info.title.toUtf8().constData()));
    header->addWidget(courses, 1);
    help = new QPushButton(uiText("我卡住了"));
    help->setObjectName("lessonHelp");
    help->setAutoDefault(false);
    help->setCheckable(true);
    header->addWidget(help);
    auto* ask = new QPushButton(uiText("地图助手…"));
    ask->setObjectName("lessonQuestions");
    ask->setAutoDefault(false);
    header->addWidget(ask);
    layout->addLayout(header);
    auto label = [&](const char* name) {
        auto* text = new QLabel;
        text->setObjectName(name);
        text->setTextFormat(Qt::PlainText);
        text->setWordWrap(true);
        text->setMinimumWidth(290);
        layout->addWidget(text);
        return text;
    };
    roles = label("lessonRoles");
    setupGuidance(refresh);
    progress = new QProgressBar;
    progress->setObjectName("lessonProgress");
    progress->setRange(0, 4);
    progress->setFormat("%v / %m");
    layout->addWidget(progress);
    task = label("lessonTask");
    auto font = task->font();
    font.setBold(true);
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 2);
    task->setFont(font);
    reason = label("lessonReason");
    reason->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* feedback = new QHBoxLayout;
    layout->addLayout(feedback);
    auto response = [&](const char* id, const char* caption, Observation result) {
        auto* item = new QPushButton(uiText(caption));
        item->setObjectName(id);
        item->setAutoDefault(false);
        item->hide();
        feedback->addWidget(item);
        connect(item, &QPushButton::clicked, this, [this, result, refresh] {
            observation = result;
            refresh();
        });
        return item;
    };
    yes = response("lessonMoved", "我看到门动了", Observation::Moved);
    no = response("lessonStill", "门没动", Observation::Still);
    nextLesson = new QPushButton;
    nextLesson->setObjectName("lessonNext");
    nextLesson->setAutoDefault(false);
    nextLesson->hide();
    feedback->addWidget(nextLesson);
    connect(nextLesson, &QPushButton::clicked, this, &DoorLesson::advance);
    extra = label("lessonHelpText");
    extra->hide();
    connect(help, &QPushButton::toggled, this, &DoorLesson::updateHelp);
    layout->addStretch();
    auto* controls = new QHBoxLayout;
    layout->addLayout(controls);
    auto action = [&](const char* id, const char* title) {
        auto* item = new QPushButton(uiText(title));
        item->setObjectName(id);
        item->setAutoDefault(false);
        controls->addWidget(item);
        return item;
    };
    if (practice) {
        auto* open = action("lessonPractice", "新开练习图");
        connect(open, &QPushButton::clicked, this, std::move(practice));
    }
    if (openRoom) {
        room = action("lessonRoom", "F5 练习场");
        connect(room, &QPushButton::clicked, this, std::move(openRoom));
    }
    pause = action("lessonPause", "暂停跟练");
    pause->setCheckable(true);
    connect(pause, &QPushButton::toggled, this, [this, refresh](bool stopped) {
        updatePauseUi(stopped);
        refresh();
    });
    connect(action("lessonRestart", "重选对象"), &QPushButton::clicked, this, [this, refresh] {
        reset();
        refresh();
    });
    connect(action("lessonClose", "结束跟练"), &QPushButton::clicked, this, &QDialog::close);
    connect(this, &QDialog::finished, this, [this] { reset(); });
    connect(courses, &QComboBox::currentIndexChanged, this, [this, refresh] {
        beginner = false;
        // Keep the evidence for this document when the learner visits another lesson.
        setRoomPlan(0);
        activity = {};
        const QSignalBlocker block(guided);
        guided->setChecked(false);
        pairBox->hide();
        help->setChecked(false);
        pause->setChecked(false);
        refresh();
    });
    resize(426, 265);
    const auto screenArea = parent->screen()->availableGeometry();
    const auto corner = parent->mapToGlobal(QPoint(14, parent->height() - height() - 32));
    move(qBound(screenArea.left(), corner.x(), qMax(screenArea.left(), screenArea.right() - width())),
         qBound(screenArea.top() + 32, corner.y(), qMax(screenArea.top() + 32, screenArea.bottom() - height())));
}

bool DoorLesson::paused() const { return pause->isChecked(); }
bool DoorLesson::canAdvance() const {
    return !paused() && help->isEnabled() && completedSteps() == 4 && lessonInfo(course()).next.has_value();
}
bool DoorLesson::stageReady() const {
    // Door progress reaches 4/4 on a static link, before the F5 observation.
    if (paused() || !help->isEnabled() || completedSteps() != totalSteps()) return false;
    if (course() == LessonCourse::Door) return observation == Observation::Moved;
    return course() != LessonCourse::FirstMap || !firstMap.issueCount();
}
void DoorLesson::advance() {
    if (canAdvance()) selectCourse(*lessonInfo(course()).next);
}
void DoorLesson::startBeginnerGuide(QWidget* buildButton) {
    beginnerBuild = buildButton;
    beginner = true;
    showHint();
}
bool DoorLesson::guidingBeginner() const {
    return beginner && !paused() && help->isEnabled() && help->isChecked();
}
void DoorLesson::showHint() {
    if (!paused() && help->isEnabled()) help->setChecked(true);
}
void DoorLesson::hideHint() {
    practiceCue = false;
    help->setChecked(false);
    focusHint->clear();
}
int DoorLesson::highlightedEntity(const QWidget* view) const {
    return focusHint->highlighted(view).entity;
}
LessonTarget DoorLesson::highlight(const QWidget* view, const QUuid& doc, quint64 revision) const {
    const auto& frame = activity.current();
    if (frame.document != doc || frame.revision != revision || frame.walking || paused()) return {};
    return focusHint->highlighted(view);
}
QString DoorLesson::keys(QString text) const { return focusHint->keys(std::move(text)); }
void DoorLesson::setPaused(bool value) { pause->setChecked(value); }
void DoorLesson::updatePauseUi(bool stopped) {
    pause->setText(stopped ? uiText("继续跟练") : uiText("暂停跟练"));
    if (!stopped) {
        activity = {};
        return;
    }
    practiceCue = false;
    focusHint->clear();
    pairBox->hide();
    guided->setEnabled(false);
    task->setText(uiText("已暂停跟练"));
    reason->clear();
    yes->hide();
    no->hide();
    nextLesson->hide();
    extra->hide();
    if (beginnerBuild) beginnerBuild->hide();
    if (!beginner) help->setChecked(false);
    help->setEnabled(false);
}
void DoorLesson::suspend() {
    // Window teardown may already have destroyed the draft. Do not refresh the editor here.
    const QSignalBlocker block(pause);
    setPaused(true);
    updatePauseUi(true);
    activity = {};
    observation = Observation::None;
    focusHint->clear();
}
int DoorLesson::totalSteps() const { return progress->maximum(); }
int DoorLesson::completedSteps() const { return progress->value(); }
bool DoorLesson::awaitingFeedback() const {
    return !paused() && course() == LessonCourse::Door && !yes->isHidden() && !no->isHidden();
}
void DoorLesson::reportMovement(bool moved) {
    if (awaitingFeedback()) (moved ? yes : no)->click();
}
LessonCourse DoorLesson::course() const { return LessonCourse(courses->currentIndex()); }
void DoorLesson::selectCourse(LessonCourse next) { courses->setCurrentIndex(int(next)); }
QString DoorLesson::currentHint() const {
    return (roomPlan() ? uiText("房间任务") : courses->currentText()) + "\n" + task->text() + (paused() ? QString() : "\n" + reason->text());
}

QString DoorLesson::paceReport() const {
    using namespace guidance;
    QStringList lines;
    for (const auto step : {FirstMapProgress::Spawn, FirstMapProgress::Lamp, FirstMapProgress::Brightness}) {
        if (!firstMap.wants(step)) continue;
        const auto pace = activity.pace(FirstMapProgress::placementSkill(step));
        const auto label = FirstMapProgress::stepName(step) + " · ";
        if (pace == Session::Pace::Earlier)
            lines << label + uiText("提前提示") + "\n" + uiText("上次反复修改后才通过。再改一次仍有同样问题就展开步骤。");
        else if (pace == Session::Pace::Later)
            lines << label + uiText("减少提示") + "\n" + uiText("连续直接修正了两个不同对象。改三次仍有同样问题再展开步骤。");
        else lines << label + uiText("常规提示");
    }
    return lines.join('\n');
}

QString DoorLesson::coachingAdvice(bool detailed) const {
    using namespace guidance;
    if (paused() || activity.events().isEmpty() || activity.current().walking ||
        completedSteps() == totalSteps()) return {};
    const auto& last = activity.events().last();
    const bool full = course() == LessonCourse::FirstMap;
    const auto* issue = full ? firstMap.current() : nullptr;
    if (issue && (detailed || activity.persistentIssue())) {
        if (issue->issue == FirstMapProgress::Placement::Uncertain) return {};
        const auto early = !detailed && activity.pace(FirstMapProgress::placementSkill(issue->step)) == Session::Pace::Earlier
            ? uiText("提前提示") + " · " + uiText("上次在这里反复修改过。") + "\n" : QString{};
        const auto pick = early + keys(uiText("单选 #%1，按 Alt+Enter。")).arg(issue->id);
        if (issue->step == FirstMapProgress::Brightness)
            return pick + "\n" + uiText("检查 _light 的第四个数是否大于零，前三个数不能全为零。");
        if (issue->issue == FirstMapProgress::Placement::Invalid)
            return pick + "\n" + uiText("先核对字段是否重复，再检查 origin 是否为三个数字。");
        if (issue->issue == FirstMapProgress::Placement::Blocked)
            return early + uiText("调整 origin，给脚下和头顶留出空间。再检查重叠提示。");
        return early + uiText("按 X、Y、Z 顺序核对 origin。先改偏离房间的坐标，再看这项提示是否消失。");
    }
    if (!detailed && obstacle == Skill::None) return {};
    if (reverseSelection)
        return keys(uiText("按 Ctrl+Q 清空选区。")) + "\n" +
               uiText("单击按钮 #%1，按住 Ctrl 单击门 #%2。核对连接方向和原目标。").arg(button).arg(door);
    if (last.action == Action::Paint && last.result == Outcome::Unchanged &&
        (course() == LessonCourse::Texture || (full && firstMap.displayed() == FirstMapProgress::Texture)) &&
        last.face[0] >= 0 && last.face[1] >= 0 && last.face[2] >= 0)
        return uiText("双击另一种纹理。") + "\n" +
               (full ? uiText("在三维视图右键单击刚生成的墙面。") : uiText("在三维视图右键单击目标面。")) +
               "\n" + uiText("请选择与原面不同的纹理。左键取样不算贴图。");
    if (last.result == Outcome::Failed && !operationNote().isEmpty()) {
        if (last.action == Action::Create && last.errorCode == "brush.edit")
            return uiText("先点地图视图让它接收按键。拖出的矩形要有宽度和高度，按 Esc 可以重画。");
        if (last.action == Action::Bind)
            return keys(uiText("也可以点右侧「为实体」。先确认只选中了要转换的固体。"));
        if (last.action == Action::Link && last.subject == button && last.peer == door)
            return keys(uiText("分别按 Alt+Enter 检查两端。保留已有目标，先核对名称是否唯一。"));
    }
    if (!detailed) return {};
    if ((full && firstMap.displayed() == FirstMapProgress::Room) || course() == LessonCourse::Room) {
        if (hintControl == "blockTool")
            return uiText("在右侧形状列表选择「方块」。") + "\n" +
                   uiText("在顶视图拖出一个矩形，松开鼠标。") + "\n" + uiText("按 Enter 创建方块。");
        if (hintControl == "topView" && !activity.current().preview)
            return uiText("虚线框只是预览。Esc 可取消。") + "\n" + uiText("按 Enter 创建方块。");
    }
    if (course() == LessonCourse::Door && completedSteps() == 3)
        return uiText("在实体属性中核对字段。本课只检查一个按钮直接控制一扇滑动门。");
    return helpText();
}

void DoorLesson::reset() {
    beginner = false;
    setRoomPlan(0);
    practiceCue = false;
    focusHint->clear();
    const QSignalBlocker mode(guided);
    guided->setChecked(false);
    guided->setEnabled(true);
    pairBox->hide();
    listedDocument = {};
    document = {};
    button = door = -1;
    activity = {};
    blockProof = roomProof = paintProof = {};
    appliedMaterial.clear();
    light = -1;
    observation = Observation::None;
    help->setChecked(false);
    const QSignalBlocker block(pause);
    pause->setChecked(false);
    pause->setText(uiText("暂停跟练"));
}
QString DoorLesson::operationNote() const {
    using namespace guidance;
    if (activity.events().isEmpty() || activity.current().walking) return {};
    const auto& event = activity.events().last();
    const auto kind = course();
    const bool full = kind == LessonCourse::FirstMap;
    const bool drawing = kind == LessonCourse::Block || kind == LessonCourse::Bind ||
                         kind == LessonCourse::Door || kind == LessonCourse::Room ||
                         (full && firstMap.displayed() == FirstMapProgress::Room);
    if (event.action == Action::Paint) {
        if (kind != LessonCourse::Texture && !(full && firstMap.displayed() == FirstMapProgress::Texture)) return {};
        const auto [owner, brush, face] = event.face;
        if (owner < 0 || brush < 0 || face < 0) return {};
        const auto where = uiText("实体 #%1 · 固体 %2 · 面 %3").arg(owner).arg(brush).arg(face);
        if (event.result == Outcome::Applied && full &&
            (owner != firstMap.world || brush < firstMap.first || brush >= firstMap.first + 6))
            return where + "\n" + uiText("已贴到别处。请改贴房间墙体（实体 #%1，固体 %2–%3）。")
                .arg(firstMap.world).arg(firstMap.first).arg(firstMap.first + 5);
        if (event.result == Outcome::Unchanged && activity.repeated())
            return where + "\n" + uiText("多次贴图都没有变化。这个面已使用所选纹理。");
        if (event.result == Outcome::Failed)
            return where + "\n" + uiText("贴图未成功。请检查所选纹理和编辑器提示。");
        return {};
    }
    if (event.result == Outcome::Failed) {
        if (event.action == Action::Link && kind == LessonCourse::Door &&
            event.subject == button && event.peer == door)
            return uiText("连接未成功。核对按钮 #%1 的 target 和门 #%2 的 targetname。").arg(button).arg(door);
        if (event.action == Action::Bind && (kind == LessonCourse::Bind || kind == LessonCourse::Door))
            return uiText("绑定未成功。请单选普通固体，核对右侧的固体实体类。");
        if (event.action == Action::Create && drawing && event.errorCode == "brush.edit")
            return activity.repeated() ? uiText("多次创建未成功。先检查绘制厚度，再放大矩形重试。")
                                       : uiText("创建未成功。请检查预览尺寸和编辑器提示。");
        if ((event.action == Action::Link && kind == LessonCourse::Door) ||
            (event.action == Action::Create && drawing))
            return uiText("上一步未成功。请查看编辑器提示后重试。");
    }
    if (event.result == Outcome::Cancelled && event.action == Action::Preview && drawing)
        return activity.repeated() ? uiText("多次取消了预览。若要保留方块，松开鼠标后按 Enter。")
                                   : uiText("已取消预览，草稿没有改变。");
    if (event.result == Outcome::Cancelled && event.action != Action::Preview) return uiText("已取消。");
    return {};
}

void DoorLesson::cue(int done, const QString& action, const QString& why, const char* control) {
    const bool guidedMap = course() == LessonCourse::FirstMap;
    progress->setMaximum(guidedMap ? firstMap.total() : 4);
    if (guidedMap) done = firstMap.completed();
    progress->setValue(done);
    const auto note = (!guidedMap && done == 4) ? QString{} : operationNote();
    // Record the same verified conditions in all three guidance modes, without parsing UI text.
    using guidance::Skill;
    using guidance::Action;
    obstacle = Skill::None;
    if (!activity.events().isEmpty() && !activity.current().walking && done < totalSteps()) {
        const auto& event = activity.events().last();
        if (guidedMap && firstMap.current() && activity.persistentIssue()) {
            obstacle = FirstMapProgress::placementSkill(firstMap.current()->step);
        } else if ((reverseSelection || !note.isEmpty()) && activity.matchingAttempts() >= 3) {
            if (reverseSelection) obstacle = Skill::Door;
            else if (event.action == Action::Paint && event.result == guidance::Outcome::Unchanged)
                obstacle = Skill::Texture;
            else if (event.action == Action::Bind) obstacle = Skill::Bind;
            else if (event.action == Action::Link && event.subject == button && event.peer == door)
                obstacle = Skill::Door;
            else if (event.action == Action::Create && event.errorCode == "brush.edit") obstacle = Skill::Block;
        }
    }
    const bool changeTexture = !note.isEmpty() && activity.events().last().action == guidance::Action::Paint &&
                               activity.events().last().result == guidance::Outcome::Unchanged;
    auto instruction = changeTexture ? keys(uiText("按 Shift+T 选择地图纹理。")) : control ? keys(action) : action;
    if (guidingBeginner() && control && !changeTexture) {
        const auto id = QString::fromLatin1(control);
        if (id == "blockTool" || id == "facePaintTool" || id == "pointTool" || id == "selectTool")
            instruction = uiText("点左侧蓝框里的工具图标。");
        else if (id == "hollowBrush")
            instruction = uiText("点「制作空心房间」，把实心方块变成房间。");
        else if (id == "lessonEntityProperties")
            instruction = uiText("点「实体属性」，双击 _light 的值来调灯光。");
    }
    task->setText(instruction);
    auto detail = changeTexture ? note + "\n" + uiText("双击缩略图选用纹理。") : note.isEmpty() ? why : note + "\n" + why;
    if (guidedMap) {
        if (firstMap.first >= 0 && !firstMap.done[FirstMapProgress::Room] && !firstMap.small)
            detail = uiText("墙体已改变。可撤销改动恢复房间，或用新方块重新练习。") + "\n" + detail;
        if (firstMap.displayed() != firstMap.next())
            detail = uiText("输入「回到当前步骤」继续跟练。") + "\n" + detail;
        const int pending = firstMap.issueCount();
        if (pending > 1 || (pending && !firstMap.current())) {
            const auto count = uiText("待核对 %1 项，输入「下一个问题」逐个查看。").arg(pending);
            detail = count + "\n" + detail;
        }
        if (!guidingBeginner())
            detail = firstMap.checklist() + (detail.isEmpty() ? QString{} : "\n" + detail);
    }
    reason->setText(detail);
    hintControl = changeTexture ? QStringLiteral("activeMaterial") : QString::fromLatin1(control);
    if (!note.isEmpty() && activity.events().last().action == guidance::Action::Paint) {
        hint.surface = activity.events().last().face;
        hintControl = "topView";
    }
    const bool offerNext = canAdvance();
    if (offerNext) nextLesson->setText("→  " + courses->itemText(int(*lessonInfo(course()).next)));
    nextLesson->setVisible(offerNext);
    updateHelp();
    if (!isVisible()) return; // Inline coaching paints its own text, without a dialog layout.
    // Reserve enough space when a one-line hint becomes multiline evidence.
    for (auto* line : {task, reason})
        line->setMinimumHeight(line->heightForWidth(qMax(290, line->width())));
}

void DoorLesson::updateHelp() {
    const bool buildStep = guidingBeginner() && beginnerBuild && hintControl == "compileEditorDraft";
    if (beginnerBuild) beginnerBuild->setVisible(buildStep);
    const bool automatic = practiceCue && hint.entity >= 0 && hintControl == "topView";
    if ((!help->isChecked() && !automatic) || !help->isEnabled()) {
        focusHint->clear();
        extra->hide();
        return;
    }
    QWidget* target = nullptr;
    if (lessonInfo(course()).anchors.contains(hintControl)) {
        if (buildStep) target = beginnerBuild;
        else if (hintControl == "topView") target = topView ? topView() : nullptr;
        else if (hintControl == "cameraView") target = cameraView ? cameraView() : nullptr;
        else target = focusHint->control(hintControl);
    }
    focusHint->point(target, hintControl == "topView" ? hint : LessonTarget{});
    if (help->isChecked()) extra->setText(helpText());
    extra->setVisible(help->isChecked());
}

QString DoorLesson::helpText() const {
    if (paused() || !help->isEnabled()) return {};
    QString text;
    if (hintControl == "topView" && (hint.surface[0] >= 0 ||
        (hint.entity >= 0 && course() != LessonCourse::Door))) {
        if (!topView || !topView()) return uiText("先在视图左上角切换到二维顶视图。");
        if (hint.surface[2] >= 0)
            return uiText("青色线标出刚才点的面。竖面在顶视图里是一条线。");
        text = uiText("在顶视图找青色圆圈和编号。边缘箭头指向画面外的点。");
        if (hint.surface[1] >= 0) text += "\n" + uiText("橙色虚线框标出挡住玩家的固体范围。");
        return text;
    }
    if (course() == LessonCourse::FirstMap) {
        switch (firstMap.displayed()) {
        case FirstMapProgress::Room:
            return uiText("在顶视图画 256 × 256 的方块，绘制厚度设为 160，向内掏空 16。");
        case FirstMapProgress::Texture:
            return keys(uiText("按 Shift+T 选择地图纹理。")) + " " + uiText("双击缩略图选用纹理。");
        case FirstMapProgress::Spawn:
        case FirstMapProgress::Lamp:
            return keys(uiText("选中点实体后按 Alt+Enter，修改 origin 坐标。"));
        case FirstMapProgress::Brightness:
            return uiText("本课用红、绿、蓝、亮度四个数，例如 255 240 200 150。");
        case FirstMapProgress::Compile: return uiText("按 Alt+F3 查看编译日志。");
        case FirstMapProgress::Count: return uiText("仍需检查画面和实际运行效果。");
        }
    }
    if (course() == LessonCourse::Compile || course() == LessonCourse::Brightness ||
        course() == LessonCourse::Room || course() == LessonCourse::Texture) {
        if (course() == LessonCourse::Compile) return uiText("按 Alt+F3 查看编译日志。");
        if (course() == LessonCourse::Brightness)
            return uiText("本课用红、绿、蓝、亮度四个数，例如 255 240 200 150。");
        if (course() == LessonCourse::Texture)
            return keys(uiText("按 Shift+T 选择地图纹理。")) + " " + uiText("双击缩略图选用纹理。");
        return uiText("检查方向和墙厚，预览合适后点「生成墙体」。");
    }
    if (hintControl == "brushToEntity") {
        text = uiText("也可以点右侧「为实体」。先确认只选中了要转换的固体。");
        auto* bind = focusHint->control(hintControl);
        if (bind && !bind->isVisible()) text += "\n" + uiText("找不到右侧属性面板时，按 F6 显示。");
    } else if (hintControl == "editorBrushClass" || hintControl == "brushPrimitive" || hintControl == "editorPointClass")
        text = uiText("看右侧属性面板的下拉框。面板被隐藏时按 F6，内容太长时向下滚动。");
    else if (hintControl == "blockTool" || hintControl == "selectTool" || hintControl == "pointTool")
        text = uiText("点左侧制图工具栏中标出的图标。也可以先点地图视图，再按提示的快捷键。");
    else if (course() == LessonCourse::Light)
        text = uiText("在空处放灯。选中灯后按 Alt+Enter 查看颜色和亮度，放置成功不代表已烘焙光照。");
    else if (course() == LessonCourse::Block)
        text = uiText("先点地图视图让它接收按键。拖出的矩形要有宽度和高度，按 Esc 可以重画。");
    else if (progress->value() == 4 && course() == LessonCourse::Door)
        text = uiText("若门不动，检查移动方向、开启空间和使用标志。");
    else if (guided->isChecked() && !blocked.isEmpty())
        text = uiText("选中对应实体，按 Alt+Enter 核对属性，再回到这里查看结果。");
    else if (course() == LessonCourse::Door && progress->value() == 3) {
        text = uiText("按钮和门已经选对了。保留选区，回到地图视图后按 Ctrl+K。");
        text += "\n" + uiText("也可以点「编辑 → 连接实体」。");
    } else if (course() == LessonCourse::Door && hintControl == "topView" && hint.entity >= 0)
        text = task->text();
    else if (course() == LessonCourse::Door && progress->value() >= 2)
        text = uiText("按 Ctrl+Q 清空选区。") + " " + uiText("请先单击按钮，再按住 Ctrl 单击门板。");
    else
        text = uiText("在顶视图点轮廓线或中心叉。已有滑动门或按钮时，直接单击它即可。");
    if (hintControl == "topView" && topView) {
        const auto* view = topView();
        if (!view) text.prepend(uiText("先在视图左上角切换到二维顶视图。") + "\n");
        else if (hint.entity >= 0 && highlightedEntity(view) == hint.entity)
            text.prepend(uiText("请看顶视图中的青色虚线框。") + "\n");
    }
    return keys(text);
}

void DoorLesson::basics(const MapDraft& draft, const DoorLessonInput& input) {
    const bool drawing = course() == LessonCourse::Block;
    if (course() == LessonCourse::Room || course() == LessonCourse::Texture || course() == LessonCourse::Compile)
        return workshop(draft, input);
    const bool lighting = course() == LessonCourse::Light || course() == LessonCourse::Brightness;
    roles->setText(lighting ? "light" : drawing ? uiText("方块") : "worldspawn  →  func_door");
    if (input.walking) return cue(0, uiText("退出漫游后继续跟练。"), {});
    if (lighting) {
        auto validLight = [&](int id) {
            const int row = draft.rowOfEntity(id);
            if (row < 0 || !draft.editable(id) || !draft.document().entities().at(row).brushes.isEmpty() ||
                values(draft, id, "classname") != QStringList{"light"}) return false;
            const auto positions = values(draft, id, "origin");
            if (positions.size() != 1) return false;
            const auto xyz = positions.first().simplified().split(' ', Qt::SkipEmptyParts);
            if (xyz.size() != 3) return false;
            for (const auto& component : xyz) {
                bool ok;
                const auto number = component.toDouble(&ok);
                if (!ok || !std::isfinite(number)) return false;
            }
            return true;
        };
        // Placement can remember the new lamp. Property checks require a current single selection.
        if (course() == LessonCourse::Brightness) {
            light = -1;
            if (input.mixed)
                return cue(0, keys(uiText("按 Ctrl+Q 清空选区。")), uiText("已有灯时，直接选中它即可。"));
        }
        if (!input.mixed && validLight(input.selected)) light = input.selected;
        if (validLight(light)) {
            if (course() == LessonCourse::Brightness) return workshop(draft, input);
            roles->setText("light  #" + QString::number(light));
            return cue(4, uiText("已找到点光源。光照效果还需验证。"),
                       "origin = " + draft.firstValue(light, "origin").left(96));
        }
        if (!input.lightAvailable) return cue(0, uiText("当前游戏没有可选的 light 类。"),
                                               uiText("请检查游戏配置和 FGD。"));
        if (!input.placingPoint) return cue(0, uiText("按 Shift+E 切换到点实体工具。"),
                                            uiText("已有灯时，直接选中它即可。"), "pointTool");
        if (input.pointClass.compare("light", Qt::CaseInsensitive) != 0)
            return cue(1, uiText("在右侧点实体类中选择 light。"), uiText("点光源。像灯泡一样向四周照明。"),
                       "editorPointClass");
        return cue(3, uiText("单击网格，在空处放一盏灯。"), uiText("避免把光源放进墙里。"), "topView");
    }
    if (drawing && blockProof.matches(draft))
        return cue(4, uiText("方块已创建。"), uiText("下一课可以把这块固体绑定为滑动门。"));
    if (!drawing) {
        if (!input.mixed && matches(draft, input.selected, "func_door")) door = input.selected;
        if (matches(draft, door, "func_door"))
            return cue(4, uiText("已确认滑动门和它的固体。"), "func_door  #" + QString::number(door));
        if (input.mixed || input.brushes > 1)
            return cue(0, keys(uiText("按 Ctrl+Q 清空选区。")), uiText("请单选。多块固体一起绑定会变成同一个实体。"));
        if (input.brushes == 1 && !input.preview && draft.firstValue(input.selected, "classname") == "worldspawn") {
            if (!input.selecting && !input.drawing)
                return cue(0, uiText("按 Shift+S 切换到选择工具。"), {}, "selectTool");
            if (!input.canBind) return cue(1, uiText("先结束当前操作，再选择一块普通固体。"), {});
            if (input.brushClass != "func_door")
                return cue(2, uiText("在「固体实体类」中选择 %1。").arg("func_door"),
                           keys(uiText("找不到右侧属性面板时，按 F6 显示。")), "editorBrushClass");
            return cue(3, uiText("按 Ctrl+T 绑定为 %1。").arg("func_door"), uiText("只选类名还没有完成绑定。"), "brushToEntity");
        }
        if (!input.drawing)
            return cue(0, input.selecting ? uiText("单击要当门板的固体。") : uiText("按 Shift+S 切换到选择工具。"),
                       keys(uiText("没有方块？按 Shift+B，再在顶视图画一个矩形。")), input.selecting ? "topView" : "selectTool");
    }
    if (!input.drawing) return cue(0, uiText("按 Shift+B 切换到固体工具。"), {}, "blockTool");
    if (!input.block) return cue(1, uiText("在右侧形状列表选择「方块」。"), {}, "brushPrimitive");
    if (!input.preview) return cue(2, uiText("在顶视图拖出一个矩形，松开鼠标。"), {}, "topView");
    cue(3, uiText("按 Enter 创建方块。"), uiText("虚线框只是预览。Esc 可取消。"), "topView");
}

void DoorLesson::verifyPreview(const MapDraft& draft, const DoorLessonInput& input, const QString& name) {
    const auto evidence = "target = " + name.left(64) + "\ntargetname = " + name.left(64);
    if (input.walking) {
        observation = Observation::Walking;
        return cue(4, uiText("靠近按钮，按使用键 %1。").arg(input.useKey),
                   uiText("观察门板是否移动，再按 F5 返回。"));
    }
    if (observation == Observation::Walking) observation = Observation::Ask;
    if (observation == Observation::Ask) {
        yes->show();
        no->show();
        return cue(4, uiText("刚才在 F5 里看到门移动了吗？"), evidence);
    }
    if (observation == Observation::Moved)
        return cue(4, uiText("你已确认在 F5 里看到了门移动。"), evidence);
    if (observation == Observation::Still) {
        auto detail = uiText("若门不动，检查移动方向、开启空间和使用标志。");
        for (const auto& key : {"angle", "angles", "lip", "speed", "spawnflags"}) {
            const auto value = draft.firstValue(door, key);
            if (!value.isEmpty()) detail += "\n" + QString(key) + " = " + value.left(48);
        }
        return cue(4, uiText("连线正确。你反馈门没有移动。"), detail);
    }
    const auto next = input.practiceRoom ? uiText("按 F5 进入练习场试门。") :
        uiText("有地板的地图可按 F5 试门。也可以新开 F5 练习场。");
    cue(4, uiText("连接已确认。门是否移动还需验证。"), evidence + "\n" + next, "walkPreviewButton");
}

void DoorLesson::finish(const MapDraft& draft, guidance::Action action, quint64 before, const QString& errorCode,
                        FaceKey face) {
    if (paused() || document != draft.documentId() || activity.current().revision != draft.revision()) return;
    activity.finish(activity.current(), action, before, errorCode, face);
}

void DoorLesson::present(const MapDraft& draft, const DoorLessonInput& input) {
    if (document != draft.documentId()) {
        reset();
        document = draft.documentId();
        if (firstMap.document != document) firstMap = {};
    }
    if (paused()) return;
    auto frame = input.frame;
    frame.document = document;
    frame.window = windowId;
    frame.revision = draft.revision();
    frame.selected = input.selected;
    frame.brushes = input.brushes;
    frame.canLink = input.canLink;
    frame.canBind = input.canBind;
    frame.preview = input.preview;
    frame.walking = input.walking;
    if (input.link) {
        frame.first = input.link->source;
        frame.second = input.link->door;
    }
    activity.observe(frame, draft.revisionReason(), input.clearingAfterEdit);
    reverseSelection = false;
    hint = {};
    practiceCue = false;
    guided->setVisible(course() == LessonCourse::Door);
    guided->setEnabled(!input.walking);
    guided->setText(guided->isChecked() ? uiText("退出指定模式") : uiText("指定按钮和门"));
    help->setEnabled(!input.walking);
    courses->setEnabled(!input.walking);
    if (room) room->setVisible(course() == LessonCourse::Door && !input.practiceRoom && !input.walking);
    yes->hide();
    no->hide();
    if (course() == LessonCourse::FirstMap) return firstMapLesson(draft, input);
    if (course() != LessonCourse::Door) return basics(draft, input);

    const bool fixed = guided->isChecked();
    const bool reversed = !input.link && input.mixed && matches(draft, frame.first, "func_door") &&
                          matches(draft, frame.second, "func_button") &&
                          (!fixed || (frame.first == door && frame.second == button));
    const bool ordered = input.link && (!fixed || (input.link->source == button && input.link->door == door)) &&
                         matches(draft, input.link->source, "func_button") &&
                         matches(draft, input.link->door, "func_door") && input.link->validFor(draft);
    // Keep previous IDs through undo. Redo can restore the exact same objects.
    if (!input.walking && !fixed) {
        if (ordered) {
            button = input.link->source;
            door = input.link->door;
        } else if (reversed) {
            button = frame.second;
            door = frame.first;
        } else if (!input.mixed) {
            if (matches(draft, input.selected, "func_button")) button = input.selected;
            if (matches(draft, input.selected, "func_door")) door = input.selected;
        }
    }
    const bool hasDoor = matches(draft, door, "func_door");
    const bool hasButton = matches(draft, button, "func_button");
    if (fixed) updateGuidance(draft, input.walking);
    const int done = int(hasButton) + int(hasDoor);
    auto badge = [](int id, bool valid) { return valid ? "#" + QString::number(id) : QString("—"); };
    roles->setText("func_button  " + badge(button, hasButton) + "     →     func_door  " + badge(door, hasDoor));
    if (viewedButton != button || viewedDoor != door || viewedRevision != draft.revision()) {
        observation = Observation::None;
        viewedButton = button;
        viewedDoor = door;
        viewedRevision = draft.revision();
    }
    if (input.walking && done < 2)
        return cue(done, uiText("退出漫游后继续跟练。"), {});
    // Only the untouched built-in exercise has a known layout. Use the current selection,
    // never infer a missed modifier or selection order from a lone door.
    const bool inRoom = input.practiceRoom && !fixed && !draft.dirty() && !input.walking;
    const bool soloDoor = inRoom && input.selecting && !input.mixed && hasDoor && input.selected == door;
    const auto retry = [&] {
        practiceCue = true;
        cue(done, uiText("在顶视图单击左侧条纹按钮。"),
            uiText("现在只选中了门板。先单击按钮，再按住 Ctrl 单击门板，保留两个选中对象。"), "topView");
    };
    const auto select = uiText("按 Shift+S 切换到选择工具。");
    const auto material = uiText("练习图里，右边大块是门板，左边小块是按钮。") + "\n" +
                          keys(uiText("没有方块？按 Shift+B，再在顶视图画一个矩形。"));
    if (!hasDoor || !hasButton) {
        if (fixed) {
            const auto* choices = !hasButton ? buttonChoice : doorChoice;
            const QString type = !hasButton ? "func_button" : "func_door";
            if (choices->count() <= 1)
                return cue(done, uiText("没有可用的 %1。").arg(type),
                           uiText("退出指定模式后，可跟着提示创建并绑定固体。"));
            return cue(done, !hasButton ? uiText("请选择要排查的按钮。") : uiText("请选择要控制的滑动门。"),
                       uiText("下拉框只指定排查对象，不会修改地图。"));
        }
        if (inRoom && !input.mixed) {
            const bool pickDoor = hasButton && input.selected == button;
            // Only the bundled room has known roles before the user identifies them.
            const QString role = pickDoor ? "func_door" : "func_button";
            for (int row = 0; row < draft.document().entities().size(); ++row) {
                const int id = draft.entityIdAt(row);
                if (!matches(draft, id, role)) continue;
                if (hint.entity >= 0) { hint.entity = -1; break; }
                hint.entity = id;
            }
            if (soloDoor && hint.entity >= 0) return retry();
            practiceCue = pickDoor && input.selecting;
            const auto pick = pickDoor ? uiText("按住 Ctrl，再单击门板。") :
                              uiText("在顶视图单击左侧条纹按钮。");
            return cue(done, input.selecting ? pick : select,
                       uiText("这张练习图已有按钮和门。连接后可以按 F5 试门。"), input.selecting ? "topView" : "selectTool");
        }
        const QString wanted = hasDoor ? "func_button" : "func_door";
        const auto pick = hasDoor ? uiText("单击要当按钮的小方块。") : uiText("单击要当门板的固体。");
        const bool world = !input.mixed && input.brushes == 1 &&
                           draft.firstValue(input.selected, "classname") == "worldspawn";
        if (input.drawing && !input.block)
            return cue(done, uiText("在右侧形状列表选择「方块」。"), wanted, "brushPrimitive");
        if (input.drawing && input.preview)
            return cue(done, uiText("按 Enter 创建方块。"), uiText("虚线框只是预览。Esc 可取消。"), "topView");
        if (input.drawing && !world) {
            return cue(done, uiText("在顶视图拖出一个矩形，松开鼠标。"), wanted, "topView");
        }
        if (!input.selecting && !input.drawing) return cue(done, select, pick, "selectTool");
        if (world) {
            if (!input.canBind) return cue(done, uiText("先结束当前操作，再选择一块普通固体。"), wanted);
            if (input.brushClass != wanted)
                return cue(done, uiText("在「固体实体类」中选择 %1。").arg(wanted),
                           keys(uiText("找不到右侧属性面板时，按 F6 显示。")), "editorBrushClass");
            return cue(done, uiText("按 Ctrl+T 绑定为 %1。").arg(wanted), uiText("只选类名还没有完成绑定。"), "brushToEntity");
        }
        if (input.mixed || (input.brushes > 1 && draft.firstValue(input.selected, "classname") == "worldspawn"))
            return cue(done, keys(uiText("按 Ctrl+Q 清空选区。")), uiText("请单选。多块固体一起绑定会变成同一个实体。"));
        if (input.selected >= 0 && input.selected != button && input.selected != door)
            return cue(done, pick, uiText("这个对象不适合本步。请保留原实体，换一块普通固体。"));
        return cue(done, pick, material, "topView");
    }

    const auto check = activity.check(draft, {button, door});
    const auto& target = check.target;
    const auto& name = check.name;
    using guidance::LinkState;
    const auto inspect = uiText("在实体属性中核对字段。本课只检查一个按钮直接控制一扇滑动门。");
    if (check.state == LinkState::Unknown || check.state == LinkState::Invalid)
        return cue(done, uiText("草稿有未解析的内容，无法确认目标唯一。"), inspect);
    if (check.state == LinkState::DuplicateTarget || check.state == LinkState::DuplicateName) {
        const bool source = check.state == LinkState::DuplicateTarget;
        const auto owner = source ? "func_button #" + QString::number(button) : "func_door #" + QString::number(door);
        hint.entity = source ? button : door;
        return cue(done, owner + " · " + uiText("发现重复字段 %1。").arg(source ? "target" : "targetname"),
                   uiText("选中对应实体，按 Alt+Enter 核对属性，再回到这里查看结果。"), "topView");
    }
    if (check.state == LinkState::Dynamic)
        return cue(done, uiText("动态目标需要在运行时确认。"), inspect);
    if (fixed && !blocked.isEmpty()) return cue(done, blocked, inspect);
    if (check.state == LinkState::Ambiguous)
        return cue(done, uiText("门名「%1」被多个实体使用。").arg(name.left(64)), inspect);
    if (check.state == LinkState::Connected) return verifyPreview(draft, input, name);
    if (input.walking) return cue(done, uiText("退出漫游后继续跟练。"), inspect);
    if (!input.selecting) return cue(done, select, "func_button → func_door", "selectTool");
    if (fixed && input.link && !ordered)
        return cue(done, keys(uiText("当前选区和指定对象不一致，请先按 Ctrl+Q 清空选区。")), roles->text());
    if (ordered && input.canLink) {
        auto warning = !target.trimmed().isEmpty()
            ? uiText("会替换按钮原来的目标「%1」。想保留它就结束跟练。").arg(target.left(64))
            : uiText("编辑器会把按钮的 target 指向门的 targetname。");
        // Two ordinary clicks can leave only the door selected while the editor
        // still has a valid source. Show the remembered button without resetting progress.
        if (soloDoor) {
            hint.entity = button;
            practiceCue = true;
            warning.prepend(uiText("现在只选中了门板，编辑器已记住刚才的按钮。") + "\n");
        }
        return cue(3, uiText("按 Ctrl+K 连接按钮和门。"), warning, soloDoor ? "topView" : "connectEntities");
    }
    if (reversed) {
        reverseSelection = true;
        hint.entity = button;
        auto why = uiText("先选了门。请先单击按钮，再按住 Ctrl 单击门板。");
        if (activity.events().last().action == guidance::Action::Pair && activity.repeated())
            why += "\n" + uiText("多次先选了门 #%1。按钮 #%2 发出信号，必须先选它。").arg(door).arg(button);
        return cue(done, uiText("按 Ctrl+Q 清空选区。"), why, "topView");
    }
    if (input.mixed)
        return cue(done, keys(uiText("按 Ctrl+Q 清空选区。")), uiText("请先单击按钮，再按住 Ctrl 单击门板。"));
    hint.entity = input.selected == button ? door : button;
    if (soloDoor) return retry();
    practiceCue = inRoom && input.selected == button;
    if (input.selected == button && !input.mixed)
        return cue(done, uiText("按住 Ctrl，再单击门板。"), uiText("按钮发出信号，门接收信号。"), "topView");
    cue(done, uiText("先单击按钮，再准备选择门。"), check.undone && input.selected < 0
        ? uiText("刚刚撤销了连接。按钮和门还在。") : uiText("按钮发出信号，门接收信号。"), "topView");
}
} // namespace gams
