#include "entity_library.h"
#include "entity_kit_graph.h"
#include "entity_graph_save.h"
#include "entity_kit_preview.h"
#include "core/map_core/entity_index.h"
#include "ui_language.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QScreen>
#include <QTabWidget>
#include <QToolButton>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace gams {
namespace {
QPixmap preview(const PreparedKit& kit, EntityKit kind) {
    QPixmap pix(416, 128);
    pix.fill(QColor("#101d26"));
    QPainter p(&pix);
    if (kind == EntityKit::Timer || kind == EntityKit::Display) {
        int x = 104;
        for (int digit : {1, 2, 3, 4, 5}) {
            p.drawImage(x, 10, kitSymbol(digit));
            x += 36;
            if (digit == 2 || digit == 4) {
                if (digit == 2)
                    p.fillRect(x + 2, 29, 5, 5, QColor("#65efd1"));
                p.fillRect(x + 2, 55, 5, 5, QColor("#65efd1"));
                x += 12;
            }
        }
        p.fillRect(42, 82, 332, 1, QColor("#31454c"));
        for (int i = 1; i <= 10; ++i)
            p.drawImage(QRect(67 + (i - 1) * 30, 90, 14, 28), kitSymbol(i % 10));
        if (kind == EntityKit::Timer)
            for (int i = 0; i < 3; ++i)
                p.drawImage(QRect(348 + i * 21, 34, 21, 21), kitSymbol(i + 10));
    } else if (kind == EntityKit::Buttons) {
        for (int i = 0; i < 3; ++i)
            p.drawImage(QRect(88 + i * 88, 32, 64, 64), kitSymbol(i + 10));
    } else {
        BrushScene scene;
        kit.clip.appendPreview(scene);
        const auto center = kit.clip.center();
        auto project = [center](QVector3D v) {
            v -= center;
            return QPointF(v.x() + .5 * v.y(), -.3 * v.y() - v.z());
        };
        double scale = 16;
        auto include = [&](QVector3D v) {
            const auto xy = project(v);
            scale = std::min({scale, 196 / (1 + std::abs(xy.x())), 54 / (1 + std::abs(xy.y()))});
        };
        for (const auto& b : scene.brushes) {
            include(b.low);
            include(b.high);
        }
        for (auto v : kit.clip.previewPoints())
            include(v);
        p.translate(208, 64);
        p.setPen(QColor("#65efd1"));
        p.setBrush(QColor(90, 215, 193, 32));
        for (const auto& b : scene.brushes)
            for (const auto& face : b.faces) {
                QPolygonF polygon;
                for (auto v : face.vertices)
                    polygon.append(project(v) * scale);
                p.drawPolygon(polygon);
            }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ffd07b"));
        for (auto v : kit.clip.previewPoints())
            p.drawEllipse(project(v) * scale, 2., 2.);
    }
    return pix;
}

QString instructions(EntityKit kind) {
    switch (kind) {
    case EntityKit::Timer:
        return uiText("三个按钮依次为开始、停止、清零。可把停止按钮移到终点。");
    case EntityKit::Buttons:
        return uiText("三个按钮分别触发 start、stop、reset。与控制器使用相同前缀。");
    case EntityKit::Controller:
        return uiText("每 0.1 秒计一次，逐位进位。按钮和显示板需另放，三者使用相同前缀。");
    case EntityKit::Display:
        return uiText("五位显示板，格式为分、秒和十分之一秒。与控制器使用相同前缀。");
    case EntityKit::Healing:
        return uiText("将触发区贴地放置。上方的隐形门向下移动，用负伤害加血。需要 AAATRIGGER。");
    case EntityKit::Saved:
        return uiText("组合内部连线会随前缀改名，通向组合外的目标保留原名。");
    }
    return {};
}

// Collapse the actual graph by entity role. Keep count aggregation linear
// even when many senders share the same bank of receivers.
class Modules final : public QWidget {
    struct Column {
        QToolButton* header;
        QLabel* routes;
        QListWidget* members;
    };
    std::array<Column,3> columns;
    qint64 counts[3][3]{};
    QStringList titles{uiText("输入与触发"),uiText("控制逻辑"),uiText("显示与执行")};
  public:
    std::function<void(int)> open;
    Modules() {
        setAutoFillBackground(true);
        auto colors = palette();
        colors.setColor(QPalette::Window,QColor("#101b28"));
        setPalette(colors);
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(16,24,16,16);
        layout->setSpacing(44);
        for (int i=0; i<3; ++i) {
            auto* panel = new QWidget;
            auto* v = new QVBoxLayout(panel);
            v->setContentsMargins(0,0,0,0);
            auto& c = columns[i];
            c = {new QToolButton, new QLabel, new QListWidget};
            c.header->setObjectName("kitModule"+QString::number(i));
            c.header->setCheckable(true);
            c.header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            c.header->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
            const auto accent = QStringList{"#63cbff","#65e0c3","#ffbf60"}[i];
            c.header->setStyleSheet("QToolButton { background:#1b3044; color:"+accent+
                "; border:1px solid #35516a; border-top:3px solid "+accent+
                "; padding:10px 4px; border-radius:6px; font-weight:bold; } QToolButton:hover {background:#25415a;}");
            c.routes->setWordWrap(true);
            c.routes->setStyleSheet("background:#142435; color:#c9dfed; padding:10px; border-radius:5px;");
            c.routes->setTextFormat(Qt::PlainText);
            c.members->setObjectName("kitMembers"+QString::number(i));
            c.members->setUniformItemSizes(true);
            c.members->setStyleSheet("QListWidget {background:#101b28; color:#deedfa; border:none;}"
                                     "QListWidget::item {padding:6px;} QListWidget::item:selected {background:#175574;}");
            v->addWidget(c.header);
            v->addWidget(c.routes);
            v->addWidget(c.members,1);
            auto* space = new QLabel;
            space->setAlignment(Qt::AlignTop | Qt::AlignLeft);
            space->setStyleSheet("color:#91a9bd; padding:8px; background:#142435;");
            space->setObjectName("moduleSummary");
            space->setTextFormat(Qt::PlainText);
            space->setWordWrap(true);
            space->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
            v->addWidget(space,1);
            layout->addWidget(panel,1);
            auto expand = [c,space](bool on) {
                c.header->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
                c.members->setVisible(on);
                space->setVisible(!on);
            };
            connect(c.header,&QToolButton::toggled,this,expand);
            expand(false);
            connect(c.members,&QListWidget::itemClicked,this,[this](QListWidgetItem* item) {
                open(item->data(Qt::UserRole).toInt());
            });
        }
    }
    void load(const QList<KitNode>& nodes, const QSet<QString>& external, QComboBox& issues) {
        for (auto& c : columns) c.members->clear();
        issues.clear();
        QHash<QString,std::array<int,3>> owners;
        auto group = [](const KitNode& node) {
            return kitModule(node.type,!node.targets.isEmpty());
        };
        for (const auto& node : nodes) {
            const int i = group(node);
            auto* item = new QListWidgetItem(node.label,columns[i].members);
            item->setData(Qt::UserRole,node.id);
            item->setToolTip(node.label.toHtmlEscaped());
            for (const auto& name : node.names) ++owners[name][i];
        }
        for (auto& row : counts) std::fill_n(row,3,0);
        int outside = 0, missing = 0;
        for (const auto& node : nodes) {
            const int i = group(node);
            for (const auto& name : node.targets) {
                if (owners.contains(name)) {
                    const auto totals = owners.value(name);
                    for (int j=0; j<3; ++j) counts[i][j] += totals[j];
                } else {
                    const bool found = external.contains(name);
                    if (found) ++outside; else ++missing;
                    issues.addItem((found ? uiText("组合外目标") : uiText("缺失目标")) +
                                   "    #" + QString::number(node.id) + "  →  " + name,node.id);
                    issues.setItemData(issues.count()-1,QColor(found ? "#ffbf60" : "#ff8e89"),Qt::ForegroundRole);
                }
            }
        }
        issues.setPlaceholderText(uiText("组合外 %1 · 缺失 %2").arg(outside).arg(missing));
        issues.setCurrentIndex(-1);
        issues.setEnabled(issues.count()>0);
        for (int i=0; i<3; ++i) {
            auto& c = columns[i];
            const int count = c.members->count();
            c.header->parentWidget()->setVisible(count>0);
            c.header->setText(titles[i] + "   " + QString::number(count));
            QMap<QString,int> classes;
            for (const auto& node : nodes)
                if (group(node)==i) ++classes[node.type];
            QStringList summary;
            for (auto it = classes.cbegin(); it != classes.cend(); ++it)
                summary << it.key() + "   × " + QString::number(it.value());
            c.header->parentWidget()->findChild<QLabel*>("moduleSummary")->setText(summary.join("\n\n"));
            QStringList routes;
            for (int j=0; j<3; ++j)
                if (counts[i][j]) routes << (j==i ? "↻  " : "→  ") + titles[j] + "    × " + QString::number(counts[i][j]);
            c.routes->setText(routes.isEmpty() ? uiText("无组内输出") : routes.join("\n"));
            c.header->setChecked(count<=8);
        }
        update();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        int left = -1;
        for (int i=0; i<3; ++i) {
            const auto* header = columns[i].header;
            if (header->parentWidget()->isHidden()) continue;
            if (left >= 0) {
                const auto* before = columns[left].header;
                const auto y = header->mapTo(this,header->rect().center()).y();
                const int x = before->mapTo(this,before->rect().topRight()).x()+6;
                const int end = header->mapTo(this,QPoint()).x()-6;
                auto arrow = [&](int a,int b,int height) {
                    p.setPen(QPen(QColor("#65e0c3"),2));
                    p.drawLine(a,height,b,height);
                    const int dx = a < b ? -6 : 6;
                    p.drawLine(b,height,b+dx,height-4);
                    p.drawLine(b,height,b+dx,height+4);
                };
                if (counts[left][i]) arrow(x,end,y-(counts[i][left] ? 5 : 0));
                if (counts[i][left]) arrow(end,x,y+(counts[left][i] ? 5 : 0));
            }
            left = i;
        }
    }
};
} // namespace

std::optional<BrushClipboard> chooseEntityKit(QWidget* parent, const ShapeLibrary& library,
                                              const MapDocument& dest,
                                              const std::function<Result<BrushClipboard>()>& capture,
                                              const FgdCatalog& catalog, const KitPropertyContext& properties) {
    KitGraph graph;
    MapDraft destination(dest);
    const EntityIndex index(destination,catalog);
    for (auto it=index.definitions.cbegin(); it!=index.definitions.cend(); ++it) graph.external.insert(it.key());
    QDialog dialog(parent);
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint);
    dialog.setWindowTitle(uiText("实体仓库"));
    dialog.setObjectName("entityLibrary");
    auto* root = new QVBoxLayout(&dialog);
    root->setSpacing(14);
    auto* columns = new QHBoxLayout;
    columns->setSpacing(16);
    root->addLayout(columns,1);
    auto* left = new QVBoxLayout;
    auto* sidebar = new QWidget;
    sidebar->setLayout(left);
    left->setContentsMargins(0,0,0,0);
    sidebar->setFixedWidth(248);
    columns->addWidget(sidebar);
    auto* list = new QListWidget;
    list->setObjectName("entityKits");
    list->setMinimumWidth(190);
    list->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    list->setSpacing(3);
    left->addWidget(list, 1);
    auto add = [&](QString label, EntityKit kind) {
        auto* item = new QListWidgetItem(label, list);
        item->setData(Qt::UserRole, int(kind));
        item->setToolTip(label);
        item->setSizeHint({qMax(172, list->fontMetrics().horizontalAdvance(label) + 12),
                           qMax(26, list->fontMetrics().height() + 8)});
        return item;
    };
    add(uiText("KZ 计时器 · 整套"), EntityKit::Timer);
    add(uiText("启停与清零按钮"), EntityKit::Buttons);
    add(uiText("计数控制器"), EntityKit::Controller);
    add(uiText("数字显示板"), EntityKit::Display);
    add(uiText("加血板"), EntityKit::Healing);
    auto* group = new QListWidgetItem(uiText("我的组合"), list);
    group->setFlags(Qt::NoItemFlags);
    for (const auto& name : library.savedNames())
        add(name, EntityKit::Saved);
    graph.saved = [&](const QString& name) {
        // Saving just the selection keeps the current working copy open.
        auto* added = add(name,EntityKit::Saved);
        list->scrollToItem(added);
    };
    auto* save = new QPushButton(uiText("保存当前选区…"));
    save->setObjectName("saveEntityKit");
    save->setEnabled(bool(capture));
    save->setToolTip(uiText("选中需要一起保存的固体和点实体，再打开仓库。"));
    left->addWidget(save);
    auto* saveAs = new QPushButton(uiText("另存组合…"));
    saveAs->setObjectName("saveKitAs");
    left->addWidget(saveAs);
    auto* reset = new QPushButton(uiText("还原组合"));
    reset->setObjectName("resetKit");
    auto* remove = new QPushButton(uiText("删除组合…"));
    remove->setObjectName("deleteSavedKit");
    remove->setToolTip(uiText("仅可删除「我的组合」中的已保存条目。"));
    remove->setAutoDefault(false);
    remove->setEnabled(false);
    auto* kitActions = new QHBoxLayout;
    kitActions->addWidget(reset);
    kitActions->addWidget(remove);
    left->addLayout(kitActions);

    auto* right = new QVBoxLayout;
    right->setSpacing(10);
    columns->addLayout(right, 1);
    auto label = [&] {
        auto* l = new QLabel;
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        l->setMinimumWidth(416);
        right->addWidget(l);
        return l;
    };
    auto* heading = label();
    auto font = heading->font();
    font.setBold(true);
    heading->setFont(font);
    auto* issues = new QComboBox;
    issues->setObjectName("kitIssues");
    issues->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    issues->setMinimumContentsLength(20);
    auto* summary = new QHBoxLayout;
    auto* status = new QLabel;
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    summary->addWidget(status,1);
    summary->addWidget(issues);
    right->addLayout(summary);
    auto* tabs = new QTabWidget;
    tabs->setObjectName("kitTabs");
    right->addWidget(tabs,1);
    auto* modules = new Modules;
    auto* page = new QWidget;
    auto* full = new QWidget;
    auto* fullLayout = new QVBoxLayout(full);
    auto* preview3d = new KitPreview(graph.scene);
    auto* small = new QVBoxLayout;
    left->addLayout(small,1);
    small->addWidget(preview3d);
    auto* selected = new QLabel;
    selected->setTextFormat(Qt::PlainText);
    selected->setStyleSheet("background:#142435; color:#65e0c3; padding:5px;");
    selected->setWordWrap(true);
    left->addWidget(selected);
    tabs->addTab(modules,uiText("模块总览"));
    tabs->addTab(page,uiText("实体关联图"));
    tabs->addTab(full,uiText("3D 预览"));
    auto* picture = new QLabel;
    picture->setStyleSheet("background-color: #101d26;");
    picture->setAlignment(Qt::AlignCenter);
    picture->setMinimumSize(416, 128);
    tabs->addTab(picture,uiText("资源示意"));
    auto* hint3d = new QLabel(uiText("拖动旋转，滚轮缩放，单击实体查看连线。"));
    fullLayout->addWidget(hint3d);
    auto* fit = new QPushButton(uiText("适应窗口"));
    fit->setAutoDefault(false);
    fullLayout->addWidget(fit);
    QObject::connect(fit,&QPushButton::clicked,&dialog,[&] { preview3d->reset(); });
    QObject::connect(tabs,&QTabWidget::currentChanged,&dialog,[&] {
        if (tabs->currentWidget()==full) fullLayout->insertWidget(0,preview3d,1);
        else if (preview3d->parentWidget()==full) small->addWidget(preview3d);
        preview3d->show();
    });
    auto* help = label();
    help->setObjectName("kitHelp");
    auto* form = new QFormLayout;
    form->setVerticalSpacing(8);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    left->addLayout(form);
    auto* prefix = new QLineEdit("kz");
    prefix->setMaxLength(24);
    prefix->setObjectName("kitPrefix");
    form->addRow(uiText("名称前缀"), prefix);
    auto* mode = new QComboBox;
    mode->setObjectName("kitDisplay");
    mode->addItems({uiText("数字纹理 · func_wall_toggle"), "SPR · env_sprite"});
    form->addRow(uiText("数字显示"), mode);
    auto* pattern = new QLineEdit;
    pattern->setObjectName("kitPattern");
    pattern->setClearButtonEnabled(true);
    form->addRow(uiText("自定义资源"), pattern);
    auto* healing = new QSpinBox;
    healing->setRange(1, 10000);
    healing->setValue(10000);
    form->addRow(uiText("加血量"), healing);
    status->setObjectName("kitStatus");
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* assets = label();
    auto* actions = new QDialogButtonBox(QDialogButtonBox::Cancel);
    actions->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    auto* place = actions->addButton(uiText("在网格中放置"), QDialogButtonBox::AcceptRole);
    place->setObjectName("placeEntityKit");
    place->setAutoDefault(false);
    auto* exportButton = actions->addButton(uiText("导出默认资源…"), QDialogButtonBox::ActionRole);
    for (auto* button : {save,saveAs,reset,exportButton}) button->setAutoDefault(false);
    root->addWidget(actions);

    std::optional<BrushClipboard> pending;
    QString boundPrefix;
    auto open = [&](int id) {
        tabs->setCurrentWidget(page);
        graph.focus(id);
    };
    modules->open = preview3d->picked = open;
    QObject::connect(issues,&QComboBox::activated,&dialog,[&](int row) {
        if (row >= 0) open(issues->itemData(row).toInt());
    });
    graph.edit = [&](int id) { return graph.editProperties(dialog,id,catalog,properties); };
    graph.summarize = [&](const QList<KitNode>& nodes) { modules->load(nodes,graph.external,*issues); };
    graph.highlight = [&](int id) {
        preview3d->select(id);
        selected->setText("#" + QString::number(id) + "   " + graph.draft->firstValue(id,"classname"));
    };
    graph.locate = [&](int id) {
        graph.highlight(id);
        preview3d->reset();
        tabs->setCurrentWidget(full);
    };
    auto invalidate = [&] {
        pending.reset();
        place->setEnabled(false);
        saveAs->setEnabled(false);
        reset->setEnabled(false);
        tabs->setEnabled(false);
        issues->setEnabled(false);
        preview3d->setEnabled(false);
        graph.scene = {};
        preview3d->reset();
        picture->clear();
        selected->clear();
    };
    auto refresh = [&] {
        const auto& draft = *graph.draft;
        const bool modified = draft.dirty();
        for (QWidget* widget : QList<QWidget*>{prefix,mode,pattern,healing}) widget->setEnabled(!modified);
        reset->setEnabled(modified);
        heading->setText(list->currentItem()->text() + "     ·     " +
            (modified ? uiText("已修改副本，先另存或还原再调整模板") : uiText("独立副本，放置前不会更改地图")));
        graph.scene = BrushScene::build(draft,&catalog);
        preview3d->reset();
        preview3d->setEnabled(true);
        tabs->setEnabled(true);
        saveAs->setEnabled(pending.has_value());
        place->setEnabled(pending.has_value());
        if (!pending) {
            picture->clear();
            return;
        }
        const auto kind = EntityKit(list->currentItem()->data(Qt::UserRole).toInt());
        const int count = int(draft.document().entities().size())-1;
        status->setText(uiText("%1 个实体 · %2 个固体 · 实际前缀 %3")
                        .arg(count).arg(pending->previewKeys().size()).arg(boundPrefix));
        picture->setPixmap(preview({*pending,boundPrefix,count}, modified ? EntityKit::Saved : kind));
    };
    graph.changed = [&] {
        const auto clip = BrushClipboard::readAssembly(graph.draft->document().originalBytes());
        if (clip) pending = clip.value();
        else {
            pending.reset();
            status->setText(clip.error().message);
        }
        refresh();
    };
    auto update = [&] {
        invalidate();
        auto* item = list->currentItem();
        remove->setEnabled(item && item != group && EntityKit(item->data(Qt::UserRole).toInt()) == EntityKit::Saved);
        if (!item || item == group)
            return;
        const auto kind = EntityKit(item->data(Qt::UserRole).toInt());
        const bool digits = kind == EntityKit::Timer || kind == EntityKit::Display;
        const bool sprites = mode->currentIndex() == 1;
        heading->setText(item->text());
        help->setText(instructions(kind));
        form->setRowVisible(mode, digits);
        form->setRowVisible(pattern, digits);
        form->setRowVisible(healing, kind == EntityKit::Healing);
        pattern->setPlaceholderText(digitPattern(sprites));
        assets->setVisible(digits || kind == EntityKit::Buttons);
        assets->setText(digits ? uiText("留空使用默认数字，# 代表 0–9。请加载 gams_kz.wad，使用 SPR 时还需提供 sprites 目录。")
                               : uiText("请加载 gams_kz.wad 中的按钮纹理。"));
        QByteArray bytes;
        graph.metadata.clear();
        if (kind == EntityKit::Saved) {
            const auto read = library.storedShape(item->text());
            if (!read) {
                status->setText(read.error().message);
                return;
            }
            bytes = read.value().bytes;
            graph.metadata = read.value().kitMetadata;
            const auto description = kitDescription(graph.metadata);
            if (!description.isEmpty()) {
                help->setText(description);
                item->setToolTip(description.toHtmlEscaped());
            }
        }
        const KitOptions options{kind, prefix->text(), sprites, pattern->text().trimmed(), healing->value()};
        const auto result = prepareKit(dest, options, bytes, &catalog);
        if (!result) {
            status->setText(result.error().message);
            return;
        }
        const auto& kit = result.value();
        auto document = MapDocument::parse(kit.clip.bytes());
        if (!document) return status->setText(document.error().message);
        graph.draft = std::make_unique<MapDraft>(document.value());
        boundPrefix = kit.prefix;
        graph.prefix = kit.prefix;
        pending = kit.clip;
        refresh();
        tabs->setCurrentWidget(page);
        if (graph.reload) graph.reload();
    };
    auto modifiedCopy = [&] { return tabs->isEnabled() && graph.draft && graph.draft->dirty(); };
    auto discard = [&] {
        return !modifiedCopy() || QMessageBox::question(&dialog,dialog.windowTitle(),
            uiText("放弃当前组合副本的修改？"),QMessageBox::Yes | QMessageBox::No,QMessageBox::No)==QMessageBox::Yes;
    };
    auto switchKit = [&](QListWidgetItem* next) {
        if (next != list->currentItem()) {
            const QSignalBlocker guard(list);
            list->setCurrentItem(next);
        }
        for (QWidget* widget : QList<QWidget*>{prefix,mode,pattern,healing}) widget->setEnabled(true);
        update();
    };
    QObject::connect(list, &QListWidget::currentItemChanged, &dialog, [&](QListWidgetItem*, QListWidgetItem* old) {
        if (!discard()) {
            const QSignalBlocker guard(list);
            list->setCurrentItem(old);
            return;
        }
        switchKit(list->currentItem());
    });
    QObject::connect(remove,&QPushButton::clicked,&dialog,[&] {
        auto* item = list->currentItem();
        if (!item || EntityKit(item->data(Qt::UserRole).toInt()) != EntityKit::Saved) return;
        const auto name = item->text();
        QMessageBox question(QMessageBox::Warning,uiText("实体仓库"),{},
                             QMessageBox::Yes | QMessageBox::Cancel,&dialog);
        question.setTextFormat(Qt::PlainText);
        question.setText(uiText("永久删除「%1」？").arg(name));
        auto info = uiText("已放置到地图中的实体不受影响。此操作无法撤销。");
        if (modifiedCopy())
            info += "\n" + uiText("当前副本中未保存的修改也会丢失。");
        question.setInformativeText(info);
        question.button(QMessageBox::Yes)->setText(uiText("删除"));
        question.button(QMessageBox::Cancel)->setText(uiText("取消"));
        question.setDefaultButton(QMessageBox::Cancel);
        if (question.exec() != QMessageBox::Yes) return;
        const auto result = library.removeSavedKit(name);
        if (!result) {
            QMessageBox::warning(&dialog,dialog.windowTitle(),result.error().message);
            return;
        }
        const int row = list->row(item);
        auto* next = list->item(row+1);
        if (!next) next = list->item(row-1);
        switchKit(next == group ? list->item(0) : next);
        delete list->takeItem(row);
    });
    QObject::connect(reset,&QPushButton::clicked,&dialog,[&] { if (discard()) update(); });
    QObject::connect(saveAs,&QPushButton::clicked,&dialog,[&] {
        if (!pending) return;
        const auto name = QInputDialog::getText(&dialog,uiText("另存组合…"),uiText("名称")).trimmed();
        if (name.isEmpty()) return;
        auto clip = kitForStorage(*pending,boundPrefix,catalog);
        if (!clip) {
            QMessageBox::warning(&dialog,dialog.windowTitle(),clip.error().message);
            return;
        }
        auto stored = clip.value();
        if (graph.currentMetadata) stored.setKitMetadata(graph.currentMetadata());
        const auto saved = library.saveFragment(name,stored);
        if (!saved) {
            QMessageBox::warning(&dialog,dialog.windowTitle(),saved.error().message);
            return;
        }
        switchKit(add(name,EntityKit::Saved));
    });
    QObject::connect(prefix, &QLineEdit::textChanged, &dialog, update);
    QString patterns[2];
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        patterns[1 - index] = pattern->text();
        const QSignalBlocker blocker(pattern);
        pattern->setText(patterns[index]);
        update();
    });
    QObject::connect(pattern, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(healing, &QSpinBox::valueChanged, &dialog, update);
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        auto selection = capture();
        if (!selection) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), selection.error().message);
            return;
        }
        const auto name = QInputDialog::getText(&dialog, uiText("保存当前选区…"), uiText("名称")).trimmed();
        if (name.isEmpty())
            return;
        const auto result = library.saveFragment(name, selection.value());
        if (!result) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), result.error().message);
            return;
        }
        list->setCurrentItem(add(name, EntityKit::Saved));
    });
    QObject::connect(exportButton, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getExistingDirectory(&dialog, uiText("导出默认资源…"));
        if (path.isEmpty())
            return;
        const auto result = exportKitAssets(QDir(path));
        if (!result)
            QMessageBox::warning(&dialog, dialog.windowTitle(), result.error().message);
        else
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     uiText("已导出 gams_kz.wad 和 10 个 SPR 文件。\n%1").arg(result.value()));
    });
    QObject::connect(actions, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!pending) return;
        if (!graph.metadata.isEmpty() && graph.currentMetadata)
            pending->setKitMetadata(graph.currentMetadata());
        dialog.accept();
    });
    QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    list->setCurrentRow(0);
    if (!graph.draft) return {};
    dialog.resize(QSize(1220,805).boundedTo(dialog.screen()->availableGeometry().size()-QSize(24,64)));
    return graph.exec(dialog,*page,catalog,library) == QDialog::Accepted ? pending : std::nullopt;
}
} // namespace gams
