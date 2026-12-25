#pragma once
#include "entity_graph_analysis.h"
#include "entity_graph_layout.h"
#include "entity_kit_graph.h"
#include <QTreeWidget>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace gams::graph_tools {
// No document pointers are retained. The session invalidates snapshot rows
// before processing another event after a document replacement.
template<class Graph, class Board>
class Panel final : public QTabWidget {
    const Graph& graph;
    Board& board;
    int current{-1};
    QLabel *identity{}, *counts{}, *clock{}, *summary{};
    QComboBox *mode{}, *destination{}, *speed{}, *groups{}, *color{};
    QLineEdit *name{}, *note{};
    QListWidget *issues{}, *log{}, *history{};
    QTreeWidget* entities{};
    QPushButton *play{};
    QSlider* timeline{};

    bool dirty{true};
    QList<Event> events;
    int cursor{-1};
    double elapsed{};
    QTimer timer;
    QElapsedTimer ticks;
    QVBoxLayout* tab(const QString& title) {
        auto* page = new QWidget(this);
        addTab(page,title);
        auto* layout = new QVBoxLayout(page);
        layout->setContentsMargins(8,10,8,8);
        return layout;
    }
    static QHBoxLayout* line(QVBoxLayout* layout) {
        auto* row = new QHBoxLayout;
        layout->addLayout(row);
        return row;
    }
    static QLabel* label(QLayout* layout, const QString& text = {}) {
        auto* result = new QLabel(text);
        result->setTextFormat(Qt::PlainText);
        result->setWordWrap(true);
        layout->addWidget(result);
        return result;
    }
    QPushButton* button(QLayout* layout, const char* id, QString text, auto action) {
        auto* result = new QPushButton(text);
        result->setAutoDefault(false);
        result->setObjectName(id);
        layout->addWidget(result);
        connect(result,&QPushButton::clicked,this,action);
        return result;
    }
    static QComboBox* combo(QLayout* layout, const char* id) {
        auto* box = new QComboBox;
        box->setObjectName(id);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(3);
        layout->addWidget(box);
        return box;
    }
    static QListWidget* list(QVBoxLayout* layout, const char* id) {
        auto* items = new QListWidget;
        items->setObjectName(id);
        items->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        items->setWordWrap(true);
        items->setSpacing(2);
        layout->addWidget(items,1);
        return items;
    }
    void navigate(int row) {
        if (row >= 0 && row < graph.entities.size() && !board.interacting()) board.follow(row);
    }
    void check() {
        if (!dirty) return;
        dirty = false;
        issues->clear();
        const auto items = inspect(graph);
        const QStringList titles{uiText("错误"),uiText("警告"),uiText("提示")};
        const QColor colors[]{"#f27777","#e4ad44","#559bce"};
        int errors{}, warnings{};
        for (const auto& issue : items) {
            const auto& node = graph.entities.at(issue.row);
            auto* item = new QListWidgetItem(titles.at(issue.level) + "  ·  #" + QString::number(node.id)
                                            + "  " + node.type + "\n" + issue.text,issues);
            item->setData(Qt::UserRole,issue.row);
            item->setToolTip(item->text().toHtmlEscaped());
            auto background = colors[issue.level];
            background.setAlpha(30);
            item->setBackground(background);
            errors += issue.level == Issue::Error;
            warnings += issue.level == Issue::Warning;
        }
        summary->setText(uiText("错误 %1   ·   警告 %2   ·   提示 %3").arg(errors).arg(warnings)
                         .arg(items.size()-errors-warnings));
    }
    void trace() {
        const auto direction = Direction(mode->currentIndex());
        destination->setVisible(direction==Path);
        if (current < 0 || currentIndex()!=2 || isHidden()) return;
        auto selected = route(graph,current,direction,destination->currentIndex());
        counts->setText(direction == All ? uiText("沿静态引用查找，包含条件和删除关系。") :
                        selected.rows.isEmpty() ? uiText("没有找到有向路径") :
                        uiText("已高亮 %1 个实体").arg(selected.rows.size()));
        if (direction == Path && selected.rows.isEmpty()) selected.rows.insert(current);
        board.setRoute(std::move(selected));
    }
    void pause() {
        timer.stop();
        play->setText(uiText("播放"));
    }
    void resetPreview() {
        pause();
        cursor = -1;
        elapsed = 0;
        events.clear();
        timeline->setRange(0,0);
        log->clear();
        clock->setText("0.000 s");
        board.animate(-1,0,0);
    }
    void prepare() {
        if (!events.isEmpty() || current < 0) return;
        events = simulate(graph,current);
        for (const auto& event : events) {
            const auto& node = graph.entities.at(event.row);
            const auto text = QString::number(event.time,'f',3) + " s   ·   #" + QString::number(node.id) +
                              "   " + node.title() + (event.note.isEmpty() ? QString() : "\n" + event.note);
            auto* item = new QListWidgetItem(text,log);
            item->setToolTip(text.toHtmlEscaped());
        }
        timeline->setRange(0,std::max(0,int(events.size())-1));
    }
    void seek(int index) {
        if (index < 0 || index >= events.size()) return;
        cursor = index;
        const auto& event = events.at(index);
        elapsed = event.time;
        clock->setText(QString::number(elapsed,'f',3)+" s");
        log->setCurrentRow(index);
        log->scrollToItem(log->currentItem());
        const QSignalBlocker guard(timeline);
        timeline->setValue(index);
        board.animate(event.row,event.pair,1.);
    }
    void tick() {
        if (events.isEmpty() || board.interacting() || !isVisible() ||
            (QApplication::activeModalWidget() && QApplication::activeModalWidget()!=window())) return pause();
        elapsed += ticks.restart()*.001*speed->currentData().toDouble();
        if (cursor+1 >= events.size()) return pause();
        const auto& next = events.at(cursor+1);
        if (next.time <= elapsed) {
            const auto now = elapsed;
            seek(cursor+1);
            if (cursor+1 == events.size()) return pause();
            elapsed = now;
        }
        const auto& target = events.at(cursor+1);
        const double span = target.time-events.at(cursor).time;
        clock->setText(QString::number(elapsed,'f',3)+" s");
        board.animate(events.at(cursor).row,target.pair,span>0 ? std::clamp(1-(target.time-elapsed)/span,0.,1.) : 1.);
    }
    void editGroup(int index) {
        const auto item = board.layoutState().groups.value(index-1);
        name->setText(item.name);
        note->setText(item.note);
        color->setCurrentIndex(item.color);
    }
    void reloadGroups() {
        const int old = groups->currentIndex();
        const QSignalBlocker guard(groups);
        groups->clear();
        groups->addItem(uiText("新建分组"));
        for (const auto& item : board.layoutState().groups)
            groups->addItem((item.folded ? "▶  " : "▼  ") + item.name + "  ·  " + QString::number(item.ids.size()));
        groups->setCurrentIndex(std::clamp(old,0,groups->count()-1));
        editGroup(groups->currentIndex());
    }
    void activateTab() {
        if (currentIndex()!=1) {
            pause();
            board.animate(-1,0,0);
        } else if (cursor >= 0 && !timer.isActive()) seek(cursor);
        if (currentIndex()==2) trace();
        else board.setRoute({});
        if (!isHidden() && currentIndex()==0) check();
    }
  public:
    Panel(const Graph& data, Board& canvas) : graph(data), board(canvas) {
        setObjectName("graphTools");
        setFixedWidth(292);
        hide();
        auto* diagnosis = tab(uiText("检查"));
        summary = label(diagnosis);
        label(diagnosis,uiText("检查全部实体。单击定位，双击查看属性。"));
        issues = list(diagnosis,"graphIssues");
        connect(issues,&QListWidget::itemClicked,this,[this](auto* item){ navigate(item->data(Qt::UserRole).toInt()); });
        connect(issues,&QListWidget::itemDoubleClicked,this,[this](auto* item){ board.edit(item->data(Qt::UserRole).toInt()); });
        auto* checks = line(diagnosis);
        button(checks,"graphIgnore",uiText("暂时忽略"),[this] {
            if (auto* item = issues->currentItem()) item->setHidden(true);
        });
        button(checks,"graphCheck",uiText("重新检查"),[this] { dirty = true; check(); });

        auto* preview = tab(uiText("模拟"));
        label(preview,uiText("静态预览 · 从当前实体开始，按配置延迟推演。条件未知时停止该分支。"));
        clock = label(preview);
        clock->setObjectName("graphClock");
        timeline = new QSlider(Qt::Horizontal);
        timeline->setObjectName("graphTimeline");
        preview->addWidget(timeline);
        connect(timeline,&QSlider::valueChanged,this,[this](int value){ pause(); seek(value); });
        auto* controls = line(preview);
        play = button(controls,"graphPlay",uiText("播放"),[this] {
            if (timer.isActive()) return pause();
            prepare();
            if (events.isEmpty()) return;
            if (cursor<0 || cursor+1>=events.size()) seek(0);
            play->setText(uiText("暂停"));
            ticks.start();
            timer.start(33);
        });
        button(controls,"graphStep",uiText("单步"),[this] {
            pause();
            prepare();
            seek(cursor+1);
        });
        button(controls,"graphReplay",uiText("重播"),[this] { resetPreview(); play->click(); });
        speed = combo(controls,"graphSpeed");
        for (double rate : {.5,1.,2.,4.}) speed->addItem(QString::number(rate)+"×",rate);
        speed->setCurrentIndex(1);
        log = list(preview,"graphEvents");
        connect(log,&QListWidget::itemClicked,this,[this](auto* item){ pause(); seek(log->row(item)); });
        connect(&timer,&QTimer::timeout,this,[this]{ tick(); });
        resetPreview();

        auto* browse = tab(uiText("追踪"));
        identity = label(browse);
        mode = combo(browse,"graphDirection");
        mode->addItems({uiText("普通视图"),uiText("只看上游"),uiText("只看下游"),uiText("到指定实体的最短路径")});
        destination = combo(browse,"graphEnd");
        destination->hide();
        connect(mode,&QComboBox::currentIndexChanged,this,[this]{ trace(); });
        connect(destination,&QComboBox::currentIndexChanged,this,[this]{ trace(); });
        counts = label(browse);
        button(browse,"graphProperties",uiText("对象属性…"),[this]{ if (current>=0) board.edit(current); });
        auto* details = new QTabWidget;
        browse->addWidget(details,1);
        entities = new QTreeWidget;
        entities->setHeaderHidden(true);
        entities->setObjectName("graphEntityList");
        entities->setUniformRowHeights(true);
        entities->setIndentation(12);
        details->addTab(entities,uiText("实体列表"));
        connect(entities,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem* item,int) {
            if (item->parent()) navigate(item->data(0,Qt::UserRole).toInt());
        });
        history = new QListWidget;
        history->setObjectName("graphHistory");
        details->addTab(history,uiText("操作历史"));

        auto* layout = tab(uiText("整理"));
        auto* display = line(layout);
        auto* map = new QCheckBox(uiText("小地图"));
        map->setObjectName("graphNavigator");
        display->addWidget(map);
        connect(map,&QCheckBox::toggled,this,[this](bool on){ board.showMap(on); });
        auto* labels = new QCheckBox(uiText("连线标签"));
        labels->setChecked(true);
        labels->setObjectName("graphLabels");
        display->addWidget(labels);
        connect(labels,&QCheckBox::toggled,this,[this](bool on){ board.showLabels(on); });
        auto* lock = line(layout);
        button(lock,"graphLock",uiText("锁定位置"),[this]{ board.lockSelection(true); });
        button(lock,"graphUnlock",uiText("解除锁定"),[this]{ board.lockSelection(false); });
        label(layout,uiText("锁定后自动排列会保留位置。新组使用选区或当前实体，成员会移出原组。"));
        groups = combo(layout,"graphGroups");
        name = new QLineEdit;
        name->setPlaceholderText(uiText("分组名称"));
        name->setObjectName("graphGroupName");
        name->setMaxLength(64);
        layout->addWidget(name);
        note = new QLineEdit;
        note->setObjectName("graphNote");
        note->setMaxLength(256);
        note->setPlaceholderText(uiText("备注"));
        layout->addWidget(note);
        color = combo(layout,"graphColor");
        color->addItems({uiText("蓝色"),uiText("绿色"),uiText("紫色"),uiText("橙色")});
        button(layout,"graphGroup",uiText("保存分组"),[this] {
            if (name->text().trimmed().isEmpty()) { name->setFocus(); return; }
            const int index = groups->currentIndex()-1;
            board.saveGroup(index,{name->text().trimmed(),note->text().trimmed(),{},color->currentIndex()});
            if (index < 0) groups->setCurrentIndex(groups->count()-1);
        });
        auto* actions = line(layout);
        button(actions,"graphFold",uiText("折叠 / 展开"),[this]{ board.toggleGroup(groups->currentIndex()-1); });
        button(actions,"graphUngroup",uiText("解散分组"),[this]{ board.removeGroup(groups->currentIndex()-1); });
        layout->addStretch();
        connect(groups,&QComboBox::currentIndexChanged,this,[this](int i){ editGroup(i); });
        board.groupsChanged = [this]{ reloadGroups(); };
        connect(this,&QTabWidget::currentChanged,this,[this]{ activateTab(); });
    }
    void invalidate() {
        resetPreview();
        dirty = true;
        const QSignalBlocker guard(destination);
        destination->clear();
        entities->clear();
        current = -1;
        board.setRoute({});
    }
    void showRow(int row) {
        if (row != current && !events.isEmpty()) resetPreview();
        current = row;
        if (isHidden()) return;
        if (!destination->count()) {
            const QSignalBlocker guard(destination);
            const QStringList titles{uiText("输入与触发"),uiText("控制逻辑"),uiText("显示与执行")};
            QList<QTreeWidgetItem*> banks;
            for (const auto& title : titles) banks.append(new QTreeWidgetItem(entities,{title}));
            for (int i=0; i<graph.entities.size(); ++i) {
                const auto& entity = graph.entities.at(i);
                const auto text = entity.label();
                destination->addItem(text);
                if (entity.type=="worldspawn") continue;
                auto* bank = banks.at(kitModule(entity.type,!entity.outgoing.isEmpty()));
                auto* item = new QTreeWidgetItem(bank,{text});
                item->setData(0,Qt::UserRole,i);
                item->setToolTip(0,text.toHtmlEscaped());
            }
            for (auto* bank : banks) {
                bank->setText(0,bank->text(0)+"  ·  "+QString::number(bank->childCount()));
                bank->setExpanded(graph.entities.size()<50);
            }
            reloadGroups();
        }
        const auto& node = graph.entities.at(row);
        auto text = node.label().left(72) + "\n" + node.origin.left(64);
        if (!node.outgoing.isEmpty()) {
            const auto& edge = node.outgoing.first();
            text += "\n" + wireText(node,edge).left(24) + " → " + edge.name.left(32);
            if (node.outgoing.size()>1) text += "  (+" + QString::number(node.outgoing.size()-1) + ")";
        }
        identity->setText(text);
        activateTab();
    }
    void toggle(bool open) {
        setVisible(open);
        if (open) showRow(current);
        else { pause(); board.setRoute({}); board.animate(-1,0,0); }
    }
    void record(const QString& title) {
        history->insertItem(0,title);
        if (history->count()>256) delete history->takeItem(256);
    }
    void clearHistory() { history->clear(); }
};
} // namespace gams::graph_tools
