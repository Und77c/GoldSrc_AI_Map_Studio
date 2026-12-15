#include "tool_practice.h"
#include "assistant_questions.h"
#include "editor_materials.h"
#include "entity_studio.h"
#include "map_editor.h"
#include "ui_language.h"
#include "viewport_layout.h"
#include <QActionGroup>
#include <QApplication>
#include <QFile>
#include <QScopedValueRollback>
#include <QComboBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <array>

namespace gams {
using namespace editorTools;
namespace {
struct Exercise {
    Tool tool;
    const char* instruction;
    const char* correction;
};
constexpr std::array<Exercise, 11> lessons{
    {{Magnify, "在顶视图的圆圈里点一下左键，放大方块。", "用左键点一下。右键会缩小。"},
     {Select, "左键点顶视图里方块的中心叉，选中它。", "没选中方块。点圆圈里的中心叉，别点空白。"},
     {Vertex, "按住 Shift，用左键把 1 处的白点拖到 2，再松开。", "按住 Shift 再拖白点，让上下两个角一起移动。"},
     {ClipBrush, "按住左键从 1 拖到 2，让切线穿过方块。", "切线要穿过方块。按 Esc 清掉旧线，再从 1 拖到 2。"},
     {SampleTexture, "用左键点 3D 方块表面，吸取它的纹理。", "没有吸到纹理。请点圆圈内的砖面。"},
     {FacePaint, "用右键点 3D 方块表面，换上新纹理。", "这个面没有变化。换一张纹理，用右键点砖面。"},
     {Decal, "用左键点 3D 表面，放一个贴花标记。", "贴花要落在物体上。用左键点圆圈内的表面。"},
     {Box, "在顶视图按住左键，从 1 斜拖到 2，画出矩形。", "矩形要有宽和高。按 Esc 后沿对角线重新拖。"},
     {PointEntity, "左键点顶视图的圆圈，放置点实体。", "选好类型后，在顶视图的圆圈里点一下左键。"},
     {Path, "在顶视图用左键点 1，放下起点。", "还需要两个不同的位置。点一下圆圈，不要拖动。"},
     {CameraTool, "在 3D 视图按住左键，从 1 向右拖到 2 转动视角。", "只点一下不会转向。按住左键向右拖动。"}}};
constexpr int total = int(lessons.size());
} // namespace

// A single transparent child follows the real target, including when the dock moves.
class PracticeMark final : public QWidget {
  public:
    explicit PracticeMark(QWidget* target) : QWidget(target) {
        setObjectName("practiceMark");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }
    QPoint first, last;
    QPoint pointer;
    QString key;
    bool second{}, rightButton{}, onTarget{};
    bool reached(QPointF position) const {
        return QLineF(position, last).length() <= qMin(18., QLineF(first, last).length() * .42);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor blue(onTarget ? "#73efae" : "#56ddff"), ink("#062538");
        auto border = rect().adjusted(2, 2, -3, -3);
        for (const auto& pen : {QPen(ink, 5), QPen(blue, 3)}) {
            p.setPen(pen);
            p.drawRoundedRect(border, 5, 5);
        }
        auto f = font();
        f.setBold(true);
        f.setPixelSize(13);
        p.setFont(f);
        if (!key.isEmpty()) {
            const int mouseWidth = first.isNull() ? 0 : 19;
            QRect box(0, 0, p.fontMetrics().horizontalAdvance(key) + 20 + mouseWidth, 26);
            box.moveCenter({width() / 2, height() - 23});
            // Keep the cue clear of the drag handles and the view menu.
            for (int x : {width() / 2, box.width() / 2 + 9, width() - box.width() / 2 - 9}) {
                box.moveCenter({x, height() - 23});
                const auto margin = box.adjusted(-15, -15, 15, 15);
                if (!margin.contains(first) && !margin.contains(last))
                    break;
            }
            p.setPen(QPen(ink, 2));
            p.setBrush(blue);
            p.drawRoundedRect(box, 7, 7);
            if (mouseWidth) {
                const QRect mouse(box.left() + 10, box.top() + 4, 13, 18);
                p.setPen(QPen(ink, 1.5));
                p.drawRoundedRect(mouse, 6, 6);
                p.drawLine(mouse.left(), mouse.top() + 8, mouse.right(), mouse.top() + 8);
                p.drawLine(mouse.center().x(), mouse.top(), mouse.center().x(), mouse.top() + 8);
                p.setBrush(ink);
                p.drawRoundedRect(mouse.left() + (rightButton ? 7 : 1), mouse.top() + 2, 5, 6, 2, 2);
            }
            p.drawText(box.adjusted(mouseWidth, 0, 0, 0), Qt::AlignCenter, key);
        }
        if (first.isNull())
            return;
        const auto ring = [&](QPoint point, int number) {
            p.setBrush(Qt::NoBrush);
            for (const auto& pen : {QPen(ink, 5), QPen(blue, 2.5)}) {
                p.setPen(pen);
                p.drawEllipse(point, 11, 11);
            }
            if (!number)
                return;
            auto at = point + QPoint(number == 1 ? -14 : 14, point.y() < 42 ? 17 : -17);
            at.setX(qBound(13, at.x(), qMax(13, width() - 13)));
            p.setPen(QPen(ink, 2));
            p.setBrush(blue);
            p.drawEllipse(at, 10, 10);
            p.drawText(QRect(at - QPoint(10, 10), QSize(21, 21)), Qt::AlignCenter, QString::number(number));
        };
        if (!last.isNull()) {
            p.setPen(QPen(blue, 2, Qt::DashLine));
            p.drawLine(first, last);
            const QLineF axis(first, last);
            if (axis.length() >= 44) {
                const auto v = axis.unitVector().p2() - first;
                const QPointF n(-v.y(), v.x());
                const auto tip = QPointF(last) - v * 14;
                p.setBrush(blue);
                p.setPen(Qt::NoPen);
                p.drawPolygon(QPolygonF{tip, tip - v * 9 + n * 5, tip - v * 9 - n * 5});
            }
            ring(last, 2);
        }
        ring(first, second ? 2 : last.isNull() ? 0 : 1);
        if (!pointer.isNull()) {
            p.translate(pointer);
            p.setBrush(QColor("#ffda73"));
            p.setPen(QPen(ink, 2));
            p.drawPolygon(QPolygonF{{0, 0}, {2, 23}, {8, 17}, {13, 27}, {18, 24}, {13, 14}, {22, 14}});
        }
    }
};

ToolPractice::ToolPractice(MapEditor& editor)
    : QObject(&editor), e(editor), rail(e.workspace->findChild<QToolBar*>("mapToolsBar")) {
    card = new QFrame;
    card->setObjectName("toolPractice");
    card->setStyleSheet(
        "QFrame#toolPractice { background:#12314a; border:1px solid #3985a4; border-radius:8px; }"
        "#toolPractice QLabel { color:#f0f9ff; background:transparent; }"
        "#toolPractice QLabel#practiceTitle { color:#7be1ff; font-weight:bold; }"
        "#toolPractice QLabel#practiceHint { background:#0a2236; padding:10px; border-radius:6px; }"
        "#toolPractice QProgressBar { border:none; background:#254b62; border-radius:3px; }"
        "#toolPractice QProgressBar::chunk { background:#62dafa; border-radius:3px; }");
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(15, 16, 15, 12);
    layout->setSpacing(12);
    auto label = [](const char* name) {
        auto* line = new QLabel;
        line->setObjectName(name);
        line->setWordWrap(true);
        line->setTextFormat(Qt::PlainText);
        line->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        return line;
    };
    auto* row = new QHBoxLayout;
    icon = new QLabel;
    icon->setFixedSize(32, 32);
    title = label("practiceTitle");
    row->addWidget(icon);
    row->addWidget(title, 1);
    pauseButton = new QPushButton(uiText("暂停跟练"));
    pauseButton->setObjectName("practicePause");
    pauseButton->setFlat(true);
    pauseButton->setStyleSheet("color:#b7dfef; padding:4px");
    row->addWidget(pauseButton);
    connect(pauseButton, &QPushButton::clicked, this, [this] {
        if (demonstrating) togglePlayback();
        else pause();
    });
    layout->addLayout(row);
    progress = new QProgressBar;
    progress->setObjectName("toolsCompleted");
    progress->setRange(0, total);
    progress->setTextVisible(false);
    progress->setFixedHeight(6);
    layout->addWidget(progress);
    description = label("practiceUsage");
    instruction = label("practiceHint");
    feedback = label("practiceFeedback");
    for (auto* line : {description, instruction, feedback})
        layout->addWidget(line);
    layout->addStretch();
    if (e.questions->openToolDemo && uiLanguage() == "zh-CN") {
        auto* watch = new QPushButton("在新练习图演示这一步");
        watch->setObjectName("practiceWatch");
        layout->addWidget(watch);
        connect(watch, &QPushButton::clicked, this, [this] {
            if (!ended && !demonstrating && step < total)
                e.questions->openToolDemo(lessons[step].tool);
        });
    }
    recover = new QPushButton(uiText("重新定位"));
    recover->setObjectName("practiceRecover");
    exitButton = new QPushButton(uiText("结束跟练"));
    exitButton->setObjectName("practiceEnd");
    auto* controls = new QHBoxLayout;
    controls->addWidget(recover);
    controls->addWidget(exitButton);
    layout->addLayout(controls);
    connect(exitButton, &QPushButton::clicked, this, &ToolPractice::end);
    connect(recover, &QPushButton::clicked, this, &ToolPractice::retry);
    e.questions->setToolPractice(this, card);
    card->installEventFilter(this);
    for (auto* view : e.workspace->allViews())
        view->installEventFilter(this);
    connect(e.tool, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (ended || paused || step == total || phase == Phase::Done)
            return;
        dragging = blocked = false;
        const bool wrong = i != lessons[step].tool;
        feedback->setStyleSheet("color:#ffcf8e");
        feedback->setText(wrong ? uiText("工具选错了。请点蓝框里的「%1」。").arg(action(step)->text())
                                : QString{});
        if (i == PointEntity || i == Box) {
            e.propertiesDock->show();
            e.propertiesDock->raise();
        }
        if (i == FacePaint) {
            auto* dock = e.workspace->findChild<QDockWidget*>("mapTextureDock");
            dock->show();
            dock->raise();
        }
        refresh();
    });
    const auto settingChanged = [this] {
        if (ended || paused || step == total || phase == Phase::Done || !card)
            return;
        feedback->clear();
        refresh();
    };
    for (auto* box : {e.pointClass, e.primitive, e.grid})
        connect(box, &QComboBox::currentIndexChanged, this, settingChanged);
    connect(e.material, &QLineEdit::textChanged, this, settingChanged);
    if (auto* tiles = e.workspace->findChild<QListView*>("dockMaterialTiles")) {
        const auto updateTile = [this] {
            if (!ended && !paused && step < total && lessons[step].tool == FacePaint && !ready)
                QTimer::singleShot(0, this, &ToolPractice::refresh);
        };
        connect(tiles->model(), &QAbstractItemModel::modelReset, this, updateTile);
        connect(tiles->verticalScrollBar(), &QScrollBar::rangeChanged, this, updateTile);
        connect(tiles->verticalScrollBar(), &QScrollBar::valueChanged, this, updateTile);
        connect(e.workspace->findChild<QComboBox*>("dockMaterialPack"), &QComboBox::currentIndexChanged, this,
                updateTile);
        connect(tiles, &QListView::clicked, this, [this] {
            if (!ended && !paused && step < total && lessons[step].tool == FacePaint && !ready &&
                e.tool->currentIndex() == FacePaint && e.material->text() == sampled)
                feedback->setText(uiText("这张和砖面一样。点旁边的条纹纹理。"));
        });
    }
    retry();
}

QAction* ToolPractice::action(int index) const {
    for (auto* item : e.toolActions->actions())
        if (item->data().toInt() == lessons[index].tool)
            return item;
    return nullptr;
}

void ToolPractice::retry() {
    if (ended || step == total)
        return;
    dragging = blocked = false;
    e.interruptHeldGestures();
    e.clearShape();
    e.prepareBeginnerViews();
    if (auto* equalize = e.parentWidget()->findChild<QAction*>("equalizeViews"))
        equalize->trigger();
    e.fitPracticeViews();
    if (lessons[step].tool == FacePaint)
        e.workspace->findChild<QDockWidget*>("mapTextureDock")->raise();
    if (lessons[step].tool == Vertex || lessons[step].tool == ClipBrush) {
        if (!e.scene.brushes.isEmpty()) {
            const auto& solid = e.scene.brushes.first();
            e.choose(solid.entity, solid.index);
        }
    }
    feedback->clear();
    refresh();
}

void ToolPractice::pause() {
    if (ended || paused)
        return;
    if (demonstrating) return end();
    if (step == total)
        return end();
    paused = true;
    e.interruptHeldGestures();
    dragging = blocked = ready = false;
    delete mark.data();
    card->hide();
    e.questions->setToolPractice(this, nullptr);
}

void ToolPractice::resume() {
    if (ended || !paused)
        return;
    paused = false;
    feedback->clear();
    e.questions->setToolPractice(this, card);
    refresh();
    if (ready && pane)
        pane->setFocus(Qt::OtherFocusReason);
}

void ToolPractice::end() {
    if (ended)
        return;
    ended = true;
    playback.stop();
    if (demonstrating && phase != Phase::Done) {
        e.interruptHeldGestures();
        e.clearShape();
        e.updateViews();
    }
    e.toolPractice = nullptr;
    delete mark.data();
    if (card) {
        card->hide();
        card->deleteLater();
    }
    e.questions->setToolPractice(nullptr, nullptr);
    deleteLater();
}
void ToolPractice::passed(Tool which) {
    if (ended || paused || step == total || !ready || !card || !card->isVisible() ||
        lessons[step].tool != which || e.tool->currentIndex() != which)
        return;
    if (demonstrating) {
        if (sending) succeeded = true;
        return;
    }
    if (which == SampleTexture)
        sampled = e.material->text();
    feedback->setStyleSheet("color:#91ecc5");
    feedback->setText(uiText("✓ 已完成「%1」").arg(action(step)->text()));
    dragging = false;
    ++step;
    if (which == ClipBrush || which == Decal)
        e.fitPracticeViews();
    refresh();
}

void ToolPractice::showMark(QWidget* target, QRect area) {
    if (!mark || mark->parentWidget() != target) {
        delete mark.data();
        mark = new PracticeMark(target);
    }
    mark->setGeometry(area);
    mark->raise();
    mark->show();
    mark->update();
}

void ToolPractice::pointAtMaterial() {
    auto* tiles = e.workspace->findChild<QListView*>("dockMaterialTiles");
    auto* group = e.workspace->findChild<QComboBox*>("dockMaterialPack");
    if (!tiles || !group || !tiles->isVisible()) {
        instruction->setText(uiText("找不到练习视图，请点「重新定位」。"));
        return showMark(recover, recover->rect());
    }
    auto* model = tiles->model();
    QModelIndex choice;
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        const auto name = index.data().toString();
        if (!index.data(EditorMaterials::EffectiveRole).toBool() || !name.compare(sampled, Qt::CaseInsensitive))
            continue;
        if (!choice.isValid())
            choice = index;
        if (name == "CAUTION_STRIP") {
            choice = index;
            break;
        }
    }
    if (!choice.isValid()) {
        instruction->setText(uiText("打开纹理列表，选择「所有纹理」。"));
        return showMark(group, group->rect());
    }
    auto* area = tiles->viewport();
    if (!area->rect().contains(tiles->visualRect(choice).center()))
        tiles->scrollTo(choice, QAbstractItemView::PositionAtCenter);
    instruction->setText(uiText("点蓝框里的「%1」。").arg(choice.data().toString()));
    showMark(area, tiles->visualRect(choice).intersected(area->rect()));
}

void ToolPractice::refresh() {
    if (ended || paused || !card || dragging || (demonstrating && phase == Phase::Done))
        return;
    ready = waiting = false;
    if (mark)
        mark->hide();
    if (!card->isVisible())
        return;
    progress->setValue(step - firstStep);
    if (step == total) {
        if (auto* watch = card->findChild<QPushButton*>("practiceWatch")) watch->hide();
        delete mark.data();
        title->setText(uiText("11 个工具全部完成"));
        pauseButton->hide();
        description->hide();
        icon->hide();
        instruction->setText(uiText("你已经独立完成了 11 项操作。现在可以在练习图里自由试试。"));
        recover->hide();
        exitButton->setText(uiText("完成"));
        return;
    }
    auto* item = action(step);
    const auto& lesson = lessons[step];
    const Tool tool = lesson.tool;
    title->setText((demonstrating ? QString("演示  ") : QString()) +
                   QString("%1 / %2   %3").arg(step - firstStep + 1).arg(progress->maximum()).arg(item->text()));
    icon->setPixmap(item->icon().pixmap(30, 30));
    description->setText(item->whatsThis());
    const auto point = [&](QWidget* target, QString text, QPoint from = {}, QPoint to = {}, QString key = {}) {
        instruction->setText(demonstrating ? "演示中，无需操作。\n" + text : text);
        if (!target)
            return;
        const QRect inside = target->rect().adjusted(11, 11, -11, -11);
        if (target == pane &&
            ((!from.isNull() && !inside.contains(from)) || (!to.isNull() && !inside.contains(to)))) {
            ready = false;
            instruction->setText(uiText("找不到练习视图，请点「重新定位」。"));
            target = recover;
            from = to = QPoint{};
            key.clear();
        }
        showMark(target, target->rect());
        mark->first = from;
        mark->last = to;
        mark->rightButton = tool == FacePaint;
        mark->onTarget = false;
        if (!from.isNull()) {
            if (tool == Vertex)
                key = uiText("Shift + 左键拖动");
            else if (!to.isNull() && tool != Path)
                key = uiText("左键拖动");
            else
                key = mark->rightButton ? uiText("右键单击") : uiText("左键单击");
        }
        mark->key = key;
        mark->second = tool == Path && e.pathNodes.size() == 1;
        mark->setProperty("start", from);
        mark->setProperty("finish", to);
    };
    if (e.tool->currentIndex() != tool) {
        auto* button = rail->widgetForAction(item);
        if (button && !button->isVisible()) {
            auto* more = rail->findChild<QWidget*>("qt_toolbar_ext_button");
            if (more && more->isVisible())
                return point(more, uiText("展开工具栏，选择「%1」。").arg(item->text()));
        }
        return point(button, uiText("点蓝框里的「%1」。").arg(item->text()));
    }
    if (tool == FacePaint && (e.material->text().trimmed().isEmpty() ||
                              e.material->text().trimmed().compare(sampled, Qt::CaseInsensitive) == 0))
        return pointAtMaterial();
    if (tool == Decal && e.material->text().trimmed().isEmpty())
        return point(e.workspace->findChild<QListView*>("dockMaterialTiles"),
                     uiText("点一张纹理作为练习贴花。"));
    if (tool == Box &&
        (e.primitive->currentIndex() < 0 || e.primitive->currentData().toInt() != int(BrushPrimitive::Block)))
        return point(e.primitive, uiText("把形状换成「方块」。"));
    if (tool == PointEntity && e.pointClass->findText("light") >= 0 && e.pointClass->currentText() != "light")
        return point(e.pointClass, uiText("打开蓝框里的列表，选择 light（灯）。"));
    const bool camera = tool == SampleTexture || tool == FacePaint || tool == Decal || tool == CameraTool;
    if (!camera && e.gridSnap && e.grid->currentText().toInt() > 32)
        return point(e.grid, uiText("网格太大。请把蓝框里的网格改为 16。"));
    pane.clear();
    for (auto* view : e.workspace->allViews()) {
        const int mode = view->property("viewMode").toInt();
        if (view->isVisible() && (camera ? ViewportLayout::perspectiveModes().contains(mode) : mode == 1)) {
            pane = view;
            break;
        }
    }
    if (!pane)
        return point(recover, uiText("找不到练习视图，请点「重新定位」。"));
    ready = true;
    const auto pixel = [&](float x, float y) { return e.practicePixel(pane, {x, y, 0}); };
    const auto center = pane->rect().center();
    const auto text = uiText(lesson.instruction);
    waiting = (tool == ClipBrush && e.cutLine && e.pendingShape) ||
              (tool == Box && e.pendingPrimitiveAxis && e.boundsPreview) ||
              (tool == Path && e.pathNodes.size() >= 2);
    if (waiting && demonstrating)
        return point(pane, "先看虚线预览，再由助手按 Enter 确认。", {}, {}, "Enter");
    if (waiting)
        return point(pane, uiText("现在是预览。按 Enter 确认，按 Esc 可以重来。"), {}, {}, "Enter");
    if ((tool == Vertex || tool == ClipBrush) && e.solids.isEmpty()) {
        ready = false;
        return point(recover, uiText("方块还没选中。点「重新定位」恢复选区。"));
    }
    switch (tool) {
    case Select:
        if (demonstrating && firstStep == step)
            return point(pane, "拖动方块中心，向右移动一段距离。", pixel(0, 0), pixel(64, 0));
        return point(pane, text, pixel(0, 0));
    case Vertex:
        return point(pane, text, pixel(-96, -96), pixel(-32, -96));
    case ClipBrush:
        return point(pane, text, pixel(0, 80), pixel(0, -112));
    case Box:
        return point(pane, text, pixel(e.center.x() + 68, 80), pixel(e.center.x() + 148, -16));
    case PointEntity:
        return point(pane, text, pixel(e.center.x() - 124, 48));
    case Path:
        if (e.pathNodes.size() == 1) {
            return point(pane, uiText("起点已放好。再点 2，放下终点。"), pixel(e.center.x() + 100, -132));
        }
        return point(pane, text, pixel(e.center.x() - 100, -132), pixel(e.center.x() + 100, -132));
    case CameraTool:
        return point(pane, text, center - QPoint(36, 0), center + QPoint(36, 0));
    default:
        return point(pane, text, camera ? center : pixel(0, 0));
    }
}

void ToolPractice::demonstrate(MapEditor& editor, int tool) {
    // The only caller opens a new untitled document with the bundled MAP and WAD.
    // Recheck the actual source before even selecting a tool.
    QFile sample(":/lessons/tool-practice.map");
    const auto* draft = editor.studio.activeDraft();
    if (editor.toolPractice || !draft || draft->dirty() || !sample.open(QIODevice::ReadOnly) ||
        sample.readAll() != draft->document().originalBytes()) return;
    int index = 0;
    if (tool != allTools) {
        while (index < total && lessons[index].tool != tool) ++index;
        if (index == total) return;
    }
    editor.startToolPractice();
    auto& demo = *editor.toolPractice;
    demo.demonstrating = true;
    demo.firstStep = demo.step = index;
    demo.lastStep = tool == allTools ? total : index + 1;
    demo.demoDocument = draft->documentId();
    demo.demoRevision = draft->revision();
    demo.progress->setObjectName("demoProgress");
    demo.progress->setRange(0, demo.lastStep - index);
    demo.pauseButton->setText("暂停演示");
    demo.exitButton->setText("停止演示");
    demo.recover->hide();
    if (auto* watch = demo.card->findChild<QPushButton*>("practiceWatch")) watch->hide();
    demo.feedback->setText("助手正在操作练习副本，原图保持不变。");
    demo.playback.setSingleShot(true);
    connect(&demo.playback, &QTimer::timeout, &demo, &ToolPractice::playFrame);
    demo.retry();
    demo.playback.start(750);
}

void ToolPractice::togglePlayback() {
    if (ended || phase == Phase::Done) return;
    suspended = !suspended;
    if (suspended) {
        playback.stop();
        // Losing focus cancels a real viewport drag. Replay that one gesture
        // from its start, never send a release into a different view.
        if (phase == Phase::Drag) {
            dragging = false;
            e.interruptHeldGestures();
            phase = Phase::Prepare;
        }
        pauseButton->setText("继续演示");
        feedback->setText("演示已暂停。继续后从这里接着演示。");
    } else {
        pauseButton->setText("暂停演示");
        feedback->clear();
        refresh();
        playback.start(350);
    }
}

void ToolPractice::finishDemo(const QString& error) {
    playback.stop();
    phase = Phase::Done;
    dragging = false;
    delete mark.data();
    e.interruptHeldGestures();
    if (!error.isEmpty()) e.clearShape();
    pauseButton->hide();
    exitButton->setText("自己试试");
    title->setText(error.isEmpty() ? "演示完成" : "演示已停止");
    description->setText("只操作了练习副本，不计入你的跟练进度。");
    instruction->setText(error.isEmpty() ? "点「自己试试」接手这张图。刚才的地图编辑可用 Ctrl+Z 撤销。" : error);
    feedback->setText(QString("已演示 %1 / %2 项").arg(progress->value()).arg(progress->maximum()));
}

void ToolPractice::sendMouse(QEvent::Type type, QPoint position) {
    // Send directly to this practice pane. The system cursor never moves.
    const auto tool = lessons[step].tool;
    const auto button = tool == FacePaint ? Qt::RightButton : Qt::LeftButton;
    const auto modifiers = tool == Vertex ? Qt::ShiftModifier : Qt::NoModifier;
    QMouseEvent mouse(type, position, pane->mapToGlobal(position),
                      type == QEvent::MouseMove ? Qt::NoButton : button,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : button, modifiers);
    QApplication::sendEvent(pane, &mouse);
}

void ToolPractice::playFrame() {
    if (ended || suspended || phase == Phase::Done || !card) return;
    auto* draft = e.studio.activeDraft();
    if (!draft || draft->documentId() != demoDocument) return end();
    if (draft->revision() != demoRevision)
        return finishDemo("练习图已被修改。为保留你的操作，演示已停止。");
    if (!card->isVisible() || !e.isVisible() || QApplication::activeModalWidget() ||
        QApplication::activePopupWidget() || e.walkingPosition()) return togglePlayback();
    const auto tool = lessons[step].tool;
    const auto advance = [this](Phase next, int delay) {
        if (ended || phase == Phase::Done) return;
        phase = next;
        if (!suspended) playback.start(delay);
    };
    const auto failed = [this] {
        finishDemo("未能完成「" + action(step)->text() + "」。请检查工具、视图和练习资源，再重新演示。");
    };
    if (phase == Phase::Choose) {
        succeeded = false;
        if (!action(step)->isEnabled()) return failed();
        if (e.tool->currentIndex() != tool) action(step)->trigger();
        if (tool == FacePaint) {
            sampled = "BRICK_OXIDE";
            e.selectMaterial(sampled);
        }
        refresh();
        return advance(Phase::Prepare, 650);
    }
    if (phase != Phase::Verify && e.tool->currentIndex() != tool) return failed();
    if (phase == Phase::Prepare) {
        if (tool == Box) e.primitive->setCurrentIndex(e.primitive->findData(int(BrushPrimitive::Block)));
        if (tool == PointEntity) {
            if (e.pointClass->findText("light") < 0) return finishDemo("当前实体列表中没有 light，无法演示放灯。");
            e.pointClass->setCurrentText("light");
        }
        if (tool == FacePaint || tool == Decal || tool == Box) {
            if (!e.hasMaterial("CAUTION_STRIP")) return finishDemo("练习纹理 CAUTION_STRIP 尚未载入。");
            e.selectMaterial("CAUTION_STRIP");
        }
        if (e.grid->currentText().toInt() != 16) e.grid->setCurrentText("16");
        refresh();
        if (!ready || !pane || !mark || !mark->isVisible() || mark->first.isNull()) return failed();
        start = mark->first;
        finish = tool == Path ? QPoint{} : mark->last;
        mark->pointer = start;
        mark->update();
        feedback->setText(tool == FacePaint ? "已选条纹纹理，接下来右键贴到砖面。" :
                          tool == PointEntity ? "已选 light，接下来单击放灯。" : "看黄色指针的位置。");
        return advance(Phase::Press, 750);
    }
    if (phase == Phase::Verify) {
        if (!succeeded) return failed();
        feedback->setStyleSheet("color:#91ecc5");
        feedback->setText("✓ 已演示「" + action(step)->text() + "」");
        progress->setValue(++step - firstStep);
        if (step == lastStep) return finishDemo();
        if (tool == ClipBrush || tool == Decal) e.fitPracticeViews();
        refresh();
        return advance(Phase::Choose, 950);
    }
    if (!ready || !pane || !pane->isVisible() || !mark || mark->parentWidget() != pane) return failed();
    // Suppress personal operation counters only for the synchronous playback events.
    QScopedValueRollback recording(e.operationCompleted, std::function<void(const QString&)>{});
    QScopedValueRollback dispatch(sending, true);
    if (phase == Phase::Confirm) {
        if (!waiting) return failed();
        QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(pane, &key);
        if (ended) return;
        demoRevision = draft->revision();
        return advance(Phase::Verify, 600);
    }
    if (phase == Phase::Press) {
        if (mark->first != start || (!finish.isNull() && mark->last != finish)) return failed();
        pane->setFocus(Qt::OtherFocusReason);
        sendMouse(QEvent::MouseButtonPress, start);
        frame = 0;
        if (!finish.isNull()) return advance(Phase::Drag, 100);
    } else {
        constexpr int frames = 24;
        const double t = double(++frame) / frames;
        const QPoint position = start + (finish - start) * (t * t * (3 - 2 * t));
        mark->pointer = position;
        mark->update();
        sendMouse(QEvent::MouseMove, position);
        if (frame < frames) return advance(Phase::Drag, 36);
    }
    if (ended || !pane) return;
    sendMouse(QEvent::MouseButtonRelease, finish.isNull() ? start : finish);
    if (ended) return;
    if (tool == Select && !finish.isNull() && demoRevision == draft->revision()) return failed();
    demoRevision = draft->revision();
    if (succeeded) return advance(Phase::Verify, 650);
    refresh();
    if (waiting) {
        feedback->setText("先看预览。接下来按 Enter 确认。");
        return advance(Phase::Confirm, 1150);
    }
    if (tool == Path && e.pathNodes.size() == 1 && mark && mark->second && start != mark->first)
        return advance(Phase::Prepare, 450);
    failed();
}

void ToolPractice::afterAttempt(int attempted, int nodes, bool confirm) {
    if (ended || paused || step != attempted || dragging || !card || !card->isVisible())
        return;
    refresh();
    if (!ready)
        return;
    if ((!confirm && waiting) || (lessons[step].tool == Path && e.pathNodes.size() > nodes))
        feedback->clear();
    else if (lessons[step].tool == Path && e.pathNodes.size() == 1)
        feedback->setText(uiText("终点不能和起点重合。请点 2，再按 Enter。"));
    else
        feedback->setText(uiText(lessons[step].correction));
}

bool ToolPractice::eventFilter(QObject* object, QEvent* event) {
    if (ended || paused || !card)
        return false;
    const auto type = event->type();
    if (demonstrating) {
        if (phase == Phase::Done) return false;
        if (!sending && object == card && type == QEvent::Hide && !suspended) togglePlayback();
        if (!sending && object != card) {
            if (object == pane && phase == Phase::Drag && !suspended &&
                (type == QEvent::WindowDeactivate || type == QEvent::Resize)) togglePlayback();
            if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick ||
                type == QEvent::Wheel || type == QEvent::KeyPress) {
                if (type == QEvent::KeyPress && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
                    end();
                else finishDemo("已停止演示。现在可以自己操作练习图。");
                return true;
            }
            if (type == QEvent::MouseMove || type == QEvent::MouseButtonRelease) return true;
        }
    }
    if (object == pane && dragging && (type == QEvent::WindowDeactivate || type == QEvent::FocusOut)) {
        dragging = false;
        e.interruptHeldGestures();
        QTimer::singleShot(0, this, &ToolPractice::refresh);
    }
    if (object == card && type == QEvent::Hide) {
        dragging = blocked = false;
        if (mark)
            mark->hide();
    }
    if (type == QEvent::Show || type == QEvent::Resize || type == QEvent::Wheel ||
        (type == QEvent::DynamicPropertyChange &&
         static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName() == "viewMode")) {
        QTimer::singleShot(0, this, &ToolPractice::refresh);
        return false;
    }
    if (object == card || !card->isVisible() || step == total)
        return false;
    const auto& lesson = lessons[step];
    if (dragging && object == pane && mark && type == QEvent::MouseMove) {
        const bool inside = mark->reached(static_cast<QMouseEvent*>(event)->position());
        if (inside != mark->onTarget) {
            mark->onTarget = inside;
            mark->key = inside ? uiText("松开左键") : uiText("拖到 2");
            if (demonstrating)
                instruction->setText(inside ? "指针已到达 2，助手将松开左键。" : "助手正按住左键，拖向 2。");
            else
                instruction->setText(inside ? uiText("已对准。现在松开左键。")
                                            : uiText("按住左键，拖到 2 的圆圈里。"));
            mark->update();
        }
        return false;
    }
    if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) {
        if (dragging)
            return true;
        auto* mouse = static_cast<QMouseEvent*>(event);
        const auto button = lesson.tool == FacePaint ? Qt::RightButton : Qt::LeftButton;
        feedback->setStyleSheet("color:#ffcf8e");
        nodesBefore = int(e.pathNodes.size());
        blocked = true;
        if (waiting)
            feedback->setText(uiText("先按 Enter 确认这一步。"));
        else if (!ready)
            feedback->setText(uiText("先操作蓝框里的控件。"));
        else if (object != pane)
            feedback->setText(uiText("点错视图了。请在蓝框里的视图操作。"));
        else if (mouse->button() != button)
            feedback->setText(button == Qt::RightButton ? uiText("这一步用鼠标右键。")
                                                        : uiText("这一步用鼠标左键。"));
        else if (lesson.tool == Vertex && !mouse->modifiers().testFlag(Qt::ShiftModifier))
            feedback->setText(uiText(lesson.correction));
        else if (mark && !mark->first.isNull() &&
                 QLineF(mouse->position(), mark->first).length() > (lesson.tool == Vertex ? 8 : 18))
            feedback->setText(mark->second ? uiText("起点已经放好了。只要点 2。")
                                           : uiText("请从蓝色圆圈内开始。"));
        else {
            feedback->clear();
            blocked = false;
            if (mark && !mark->last.isNull() && lesson.tool != Path) {
                dragging = true;
                mark->key = uiText("拖到 2");
                instruction->setText(demonstrating ? "助手正按住左键，拖向 2。" : uiText("按住左键，拖到 2 的圆圈里。"));
                mark->update();
            }
        }
        return blocked;
    }
    if (type == QEvent::MouseButtonRelease && blocked) {
        blocked = false;
        return true;
    }
    if (type == QEvent::MouseButtonRelease && ready && lesson.tool == PointEntity && object == pane && mark &&
        QLineF(static_cast<QMouseEvent*>(event)->position(), mark->first).length() > 18) {
        e.interruptHeldGestures();
        feedback->setText(uiText("只要在圆圈里点一下，不用拖动。"));
        return true;
    }
    if (type == QEvent::MouseButtonRelease && dragging) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton)
            return true;
        dragging = false;
        if (object != pane || !mark || !mark->reached(mouse->position())) {
            // Cancel before the editor commits a vertex move or accepts a misplaced preview.
            e.interruptHeldGestures();
            feedback->setText(uiText("没有拖到 2。请从 1 按住左键，拖到 2 再松开。"));
            refresh();
            return true;
        }
    }
    if (type == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Escape) {
            if (dragging) {
                dragging = false;
                blocked = true;
                e.interruptHeldGestures();
            }
            feedback->clear();
            QTimer::singleShot(0, this, &ToolPractice::refresh);
            return false;
        }
        if (key != Qt::Key_Return && key != Qt::Key_Enter)
            return false;
        if (dragging)
            return true;
        refresh();
        if (!waiting || object != pane) {
            if (!ready)
                feedback->setText(uiText("先操作蓝框里的控件。"));
            else if (waiting && object != pane) {
                pane->setFocus(Qt::OtherFocusReason);
                feedback->setText(uiText("焦点已回到蓝框里，请再按一次 Enter。"));
            } else if (lesson.tool == Path && e.pathNodes.size() == 1)
                feedback->setText(uiText("起点已经放好了。只要点 2。"));
            else
                feedback->setText(uiText(lesson.correction));
            return true;
        }
    } else if (type != QEvent::MouseButtonRelease)
        return false;
    if (demonstrating) return false;
    QTimer::singleShot(0, this, [this, attempted = step, nodes = nodesBefore, type] {
        afterAttempt(attempted, nodes, type == QEvent::KeyPress);
    });
    return false;
}
} // namespace gams
