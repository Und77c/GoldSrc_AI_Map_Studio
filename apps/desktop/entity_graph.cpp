#include "map_editor.h"
#include "bsp_assets.h"
#include "bsp_targets.h"
#include "bsp_view.h"
#include "entity_browser.h"
#include "entity_graph_create.h"
#include "entity_graph_panel.h"
#include <QElapsedTimer>
#include <QFormLayout>
#include <QListWidget>
#include <QTabWidget>
#include <QSlider>
#include "entity_graph_copy.h"
#include "entity_graph_layout.h"
#include "entity_graph_save.h"
#include "entity_kit_graph.h"
#include "window.h"
#include "map_overview_p.h"
#include <QApplication>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QHelpEvent>
#include <QInputDialog>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <cmath>
#include <QPainter>
#include <QPainterPath>
#include <QRadioButton>
#include <QScreen>
#include <QSortFilterProxyModel>
#include <QStringListModel>
#include <QToolButton>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <array>

namespace gams {
namespace {
using graph_layout::Layout;
using graph_layout::Camera;
// Keep the exact source pair, even for repeated outputs and shared names.
struct Link : map_analysis::Link {
    PairId pair;
    bool timed;
    int fieldRow{};
};

bool supportsDelay(const QString& type) {
    static const QSet<QString> types{"func_button", "func_rot_button", "button_target", "trigger_once",
        "trigger_multiple", "trigger_hurt", "trigger_auto", "trigger_relay", "trigger_counter",
        "func_door", "func_door_rotating", "func_breakable"};
    return types.contains(type);
}

struct Entity {
    int id;
    QString type, origin, delay;
    QStringList names;
    QList<Link> outgoing;
    int module{};
    bool bsp{};
    int missing{};
    QString title() const {
        const auto text = names.isEmpty() ? type : names.join(" | ");
        return bsp ? bspDisplayField(text) : text;
    }
    QString identity() const {
        auto result = "#" + QString::number(id);
        if (!names.isEmpty()) result += "   " + type;
        if (!origin.isEmpty()) result += "   (" + origin + ")";
        return result;
    }
    QString label() const {
        return "#" + QString::number(id) + "   " + type + (names.isEmpty() ? QString() : "   ·   " + title());
    }
};

// Index each field once. Keep shared names as groups, never a Cartesian
// product of senders and receivers. Only expand the page being displayed.
struct Graph {
    QList<Entity> entities;
    const QSet<QString>* external{};
    int firstRecord{};
    QHash<QString, QList<int>> owners;
    QHash<QString, QList<Link>> senders;
    bool dense{};
    QList<bool> linked;
    int linkedCount{};
    bool readOnly{};

    Graph(const QJsonArray& records, const FgdCatalog* catalog) : readOnly(true) {
        PairId pair = 1;
        for (int row = 0; row < records.size(); ++row) {
            const auto record = records.at(row).toObject();
            Entity node{row, record.value("classname").toString()};
            node.bsp = true;
            const auto pairs = record.value("pairs").toArray();
            for (int i = 0; row != 0 && i < pairs.size(); ++i) {
                const auto field = pairs.at(i).toArray();
                const auto key = field.at(0).toString();
                const auto value = field.at(1).toString();
                if (key == "origin") node.origin = value;
                if (key == "delay") node.delay = value;
                const auto target = bspTarget(node.type, key, value, catalog);
                if (!target.definition.isEmpty()) {
                    auto& rows = owners[target.definition];
                    if (rows.isEmpty() || rows.last() != row) {
                        rows << row;
                        node.names << target.definition;
                    }
                }
                if (!target.reference.isEmpty()) {
                    node.outgoing.append(Link{{row, key, target.reference, value, key == "master"}, pair++, target.timed, i});
                }
            }
            entities.append(std::move(node));
        }
        // Resolve after all definitions are known. A lone self-reference is not a connection.
        for (auto& node : entities) {
            node.outgoing.removeIf([&](const Link& link) {
                const auto targets = owners.constFind(link.name);
                return targets == owners.cend() || (targets->size() == 1 && targets->first() == node.id);
            });
            for (const auto& link : std::as_const(node.outgoing)) senders[link.name].append(link);
        }
        finish();
    }

    Graph(const MapDraft& draft, const FgdCatalog& catalog, const QSet<QString>* outside = nullptr)
        : external(outside) {
        const auto& records = draft.document().entities();
        // The empty assembly envelope isn't part of the kit's entity count.
        if (outside && records.size()>1 && records.front().brushes.isEmpty()) firstRecord = 1;
        for (int record = firstRecord; record < records.size(); ++record) {
            const int row = record - firstRecord;
            const int id = draft.entityIdAt(record);
            Entity node{id, draft.firstValue(id, "classname"), draft.firstValue(id, "origin"),
                        draft.firstValue(id, "delay")};
            const auto outputs = node.type == "multi_manager" ? managerOutputs(draft, id) : QList<ManagerOutput>();
            int timed = 0;
            const auto& pairs = records.at(record).pairs;
            for (int i = 0; i < pairs.size(); ++i) {
                const auto key = draft.display(pairs[i].key);
                const auto value = draft.display(pairs[i].value);
                if (timed < outputs.size() && outputs[timed].row == i) {
                    const auto& output = outputs[timed++];
                    node.outgoing.append(Link{{row, key, output.target, output.delay}, draft.pairId(id, i), true, i});
                    continue;
                }
                const auto role = EntityIndex::role(key, value, catalog.field(node.type, key));
                if (role == EntityIndex::Definition) {
                    auto& rows = owners[value];
                    if (rows.isEmpty() || rows.last() != row) {
                        rows << row;
                        node.names << value;
                    }
                } else if (role == EntityIndex::Reference || (!value.isEmpty() &&
                           ((node.type == "trigger_changetarget" && key.compare("m_iszNewTarget", Qt::CaseInsensitive) == 0) ||
                            (key == "netname" && node.type.startsWith("func_door")) ||
                            (key == "message" && (node.type == "path_corner" || node.type == "path_track"))))) {
                    node.outgoing.append(Link{{row, key, value, value, key == "master"}, draft.pairId(id, i), false, i});
                }
            }
            for (const auto& link : std::as_const(node.outgoing))
                if (!link.dynamic()) senders[link.name].append(link);
            if (outside) node.module = kitModule(node.type, std::any_of(node.outgoing.cbegin(), node.outgoing.cend(),
                [](const Link& link) { return !link.dynamic(); }));
            entities.append(std::move(node));
        }
        finish();
    }

    void finish() {
        linked.fill(false,entities.size());
        qint64 wires = 0;
        for (auto it = senders.cbegin(); it != senders.cend(); ++it) {
            const auto targets = owners.value(it.key());
            const auto eligible = [&](int row) { return entities.at(row).type.compare("worldspawn",Qt::CaseInsensitive)!=0; };
            if (targets.isEmpty() && (!external || !external->contains(it.key())))
                for (const auto& edge : it.value()) ++entities[edge.row].missing;
            if (!std::any_of(targets.cbegin(),targets.cend(),eligible) ||
                !std::any_of(it->cbegin(),it->cend(),[&](const Link& link) { return eligible(link.row); })) continue;
            for (int row : targets) if (eligible(row)) linked[row] = true;
            for (const auto& link : it.value()) if (eligible(link.row)) linked[link.row] = true;
            wires += it->size() * targets.size();
        }
        dense = wires > 48;
        linkedCount = int(linked.count(true));
    }

    int rowOf(int id) const {
        // Draft IDs are sorted, even after restoring a deleted entity.
        const auto it = std::lower_bound(entities.cbegin(), entities.cend(), id,
                                         [](const Entity& node, int value) { return node.id < value; });
        return it != entities.cend() && it->id == id ? int(it - entities.cbegin()) : -1;
    }
    QList<int> kitIds() const {
        QList<int> ids;
        for (const auto& entity : entities)
            if (entity.type.compare("worldspawn",Qt::CaseInsensitive)!=0) ids << entity.id;
        return ids;
    }
    GraphKitSelection connections(const QSet<int>& ids, bool includeWorld = false) const {
        GraphKitSelection result;
        result.ids = result.connected = ids;
        QList<int> queue;
        for (int id : ids) queue << rowOf(id);
        // Expand each name at most once per direction. A bank of repeated
        // outputs must not generate a sender-by-receiver table.
        QSet<QString> upstream, downstream;
        for (int i=0; i<queue.size(); ++i) {
            const auto& node = entities.at(queue.at(i));
            auto visit = [&](int row) {
                const auto& other = entities.at(row);
                if (result.connected.contains(other.id) ||
                    (!includeWorld && other.type.compare("worldspawn",Qt::CaseInsensitive)==0))
                    return;
                if (i<ids.size()) result.neighbours.insert(other.id);
                result.connected.insert(other.id);
                queue << row;
            };
            for (const auto& name : node.names) {
                if (upstream.contains(name)) continue;
                upstream.insert(name);
                for (const auto& link : senders.value(name)) visit(link.row);
            }
            for (const auto& link : node.outgoing) {
                if (link.dynamic() || downstream.contains(link.name)) continue;
                downstream.insert(link.name);
                for (int row : owners.value(link.name)) visit(row);
            }
        }
        return result;
    }
    struct Removal {
        QList<PairEdit> cleanup;
        QSet<int> neighbours;
        qint64 wires{};
        qsizetype shared{};
    };
    Removal removal(const QSet<int>& rows) const {
        Removal plan;
        QHash<QString, qsizetype> removedOwners;
        QSet<QString> expanded;
        for (int row : rows) {
            const auto& node = entities.at(row);
            for (const auto& name : node.names) ++removedOwners[name];
            for (const auto& link : node.outgoing) {
                const auto targets = link.dynamic() ? QList<int>() : owners.value(link.name);
                plan.wires += std::max<qsizetype>(1, targets.size());
                if (expanded.contains(link.name)) continue;
                expanded.insert(link.name);
                for (int target : targets)
                    if (!rows.contains(target)) plan.neighbours.insert(target);
            }
        }
        // Each surviving field is cleaned once, only if the last owner goes.
        for (auto it = removedOwners.cbegin(); it != removedOwners.cend(); ++it) {
            const auto& name = it.key();
            const bool shared = owners.value(name).size() > it.value();
            const auto incoming = senders.value(name);
            for (const auto& link : incoming) {
                if (rows.contains(link.row)) continue;
                plan.wires += it.value();
                plan.neighbours.insert(link.row);
                if (shared) ++plan.shared;
                else plan.cleanup.append({PairAction::Remove, entities.at(link.row).id, link.pair, {}, {}});
            }
        }
        return plan;
    }

    int initial(int selected) const {
        int first = -1;
        for (int row = 0; row < entities.size(); ++row) {
            const auto& node = entities[row];
            if (node.id == selected && node.type != "worldspawn") return row;
            if (first < 0 && !node.outgoing.isEmpty() && (!linkedCount || linked.at(row))) first = row;
        }
        if (first >= 0) return first;
        for (int row = 0; row < entities.size(); ++row)
            if (entities[row].type != "worldspawn") return row;
        return entities.isEmpty() ? -1 : 0;
    }

    struct Page {
        qint64 total{};
        struct Entry { int row; Link link; };
        QList<Entry> entries;
    };
    Page page(int row, bool incoming, qint64 start, int count) const {
        Page result;
        auto group = [&](qsizetype size, auto entry) {
            const auto begin = std::max<qint64>(0, start - result.total);
            for (auto i = begin; i < size && result.entries.size() < count; ++i)
                result.entries << entry(i);
            result.total += size;
        };
        if (incoming) {
            for (const auto& name : entities[row].names) {
                const auto links = senders.value(name);
                group(links.size(), [&](qsizetype i) { return Page::Entry{links[i].row, links[i]}; });
            }
        } else {
            for (const auto& link : entities[row].outgoing) {
                const auto rows = link.dynamic() ? QList<int>() : owners.value(link.name);
                group(std::max<qsizetype>(1, rows.size()), [&](qsizetype i) {
                    return Page::Entry{rows.value(i, -1), link};
                });
            }
        }
        return result;
    }
};

enum class RemovalChoice { Cancel, KeepBrushes, DeleteAll };
RemovalChoice confirmRemoval(QWidget& parent, const Graph& graph, const QSet<int>& rows,
                             const Graph::Removal& plan, qsizetype brushCount) {
    QDialog dialog(&parent);
    dialog.setWindowTitle(uiText("删除实体"));
    dialog.setObjectName("graphDeleteDialog");
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(18, 16, 18, 16);
    layout.setSpacing(10);
    auto label = [&](const QString& text) {
        auto* line = new QLabel(text, &dialog);
        line->setTextFormat(Qt::PlainText);
        line->setWordWrap(true);
        layout.addWidget(line);
        return line;
    };
    const auto fullTitle = rows.size() == 1 ? graph.entities.at(*rows.cbegin()).label()
                                            : uiText("将删除选中的 %1 个实体").arg(rows.size());
    auto* title = label(map_analysis::shortName(fullTitle));
    title->setToolTip(fullTitle.toHtmlEscaped());
    title->setStyleSheet("font-weight: bold; font-size: 15px;");
    auto showEntities = [&](const QSet<int>& entries, const QString& name) {
        auto* list = new QListWidget(&dialog);
        list->setObjectName(name);
        list->setUniformItemSizes(true);
        list->setSelectionMode(QAbstractItemView::NoSelection);
        for (int i = 0; i < graph.entities.size(); ++i)
            if (entries.contains(i)) list->addItem(graph.entities.at(i).label());
        list->setFixedHeight(std::min(5, list->count()) * list->sizeHintForRow(0) + 6);
        layout.addWidget(list);
    };
    if (rows.size() > 1) showEntities(rows, "graphDeleteSelection");
    label(uiText("将移除 %1 条连线，涉及 %2 个其他实体。")
        .arg(plan.wires).arg(plan.neighbours.size()))->setObjectName("graphDeleteImpact");
    if (!plan.neighbours.isEmpty()) showEntities(plan.neighbours, "graphDeleteNeighbours");
    if (!plan.cleanup.isEmpty())
        label(uiText("将清理其他实体中失效的 %1 个引用字段。").arg(plan.cleanup.size()));
    if (plan.shared)
        label(uiText("仍有同名实体，保留 %1 个引用字段。").arg(plan.shared));
    QRadioButton keep(uiText("保留 %1 个固体，转为世界固体").arg(brushCount));
    QRadioButton destroy(uiText("连同 %1 个固体一起删除").arg(brushCount));
    if (brushCount) {
        keep.setObjectName("graphKeepBrushes");
        destroy.setObjectName("graphDeleteBrushes");
        const auto style = QStringLiteral(
            "QRadioButton { padding: 6px; border-radius: 4px; }"
            "QRadioButton::indicator { width: 10px; height: 10px; border-radius: 7px;"
            " border: 2px solid #87929d; background: #242a30; }"
            "QRadioButton::indicator:checked { background: white; border: 2px solid #54caff; }"
            "QRadioButton:checked { background: #175574; color: white; }"
            "QRadioButton#graphDeleteBrushes:checked { background: #843633; }");
        keep.setStyleSheet(style);
        destroy.setStyleSheet(style);
        layout.addWidget(&keep);
        layout.addWidget(&destroy);
        keep.setChecked(true);
    }
    QDialogButtonBox buttons;
    auto* erase = buttons.addButton(uiText("删除实体"), QDialogButtonBox::DestructiveRole);
    erase->setObjectName("graphConfirmDelete");
    erase->setAutoDefault(false);
    if (brushCount)
        erase->setMinimumWidth(erase->fontMetrics().horizontalAdvance(uiText("删除实体和固体")) + 32);
    QObject::connect(&destroy, &QRadioButton::toggled, erase, [erase](bool all) {
        erase->setText(all ? uiText("删除实体和固体") : uiText("删除实体"));
    });
    auto* cancel = buttons.addButton(uiText("取消"), QDialogButtonBox::RejectRole);
    layout.addWidget(&buttons);
    cancel->setDefault(true);
    cancel->setFocus();
    QObject::connect(erase, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.setMinimumWidth(std::min(440, parent.screen()->availableGeometry().width() - 32));
    if (dialog.exec() != QDialog::Accepted) return RemovalChoice::Cancel;
    return keep.isChecked() ? RemovalChoice::KeepBrushes : RemovalChoice::DeleteAll;
}

const QColor blue("#63cbff"), gold("#ffbf60"), mint("#65e0c3"), red("#ff8e89");
const std::array<QColor,3> moduleColors{blue,mint,gold};

enum class Relation { None, Dim, Current, Input, Output, Both, Indirect };
QColor relationColor(Relation role) {
    switch (role) {
    case Relation::Current: return mint;
    case Relation::Input: return blue;
    case Relation::Output: return gold;
    case Relation::Both: return QColor("#ffa4dc");
    case Relation::Indirect: return QColor("#bdabff");
    default: return {};
    }
}
QString relationLabel(Relation role) {
    switch (role) {
    case Relation::Current: return uiText("当前实体");
    case Relation::Input: return uiText("上游");
    case Relation::Output: return uiText("下游");
    case Relation::Both: return uiText("双向");
    case Relation::Indirect: return uiText("间接关联");
    default: return {};
    }
}

// Keep navigation independent of the multi-selection used for editing.
struct Trace {
    int id = -1;
    bool chain{};
    QSet<int> inputs, outputs;
    QList<Relation> rows;
    bool active() const { return id >= 0; }
    Relation at(int row) const {
        return active() && row >= 0 && row < rows.size() ? rows.at(row) : Relation::None;
    }
    void resolve(const Graph& graph, int current) {
        inputs.clear();
        outputs.clear();
        rows.clear();
        if (!active()) return;
        const auto& node = graph.entities.at(current);
        id = node.id;
        rows.fill(Relation::Dim, graph.entities.size());
        if (chain) {
            const auto connected = graph.connections({id},true).connected;
            for (int i=0; i<rows.size(); ++i)
                if (connected.contains(graph.entities.at(i).id)) rows[i] = Relation::Indirect;
        }
        for (const auto& name : node.names)
            for (const auto& edge : graph.senders.value(name)) inputs.insert(edge.row);
        QSet<QString> sentNames;
        for (const auto& edge : node.outgoing) {
            if (edge.dynamic() || sentNames.contains(edge.name)) continue;
            sentNames.insert(edge.name);
            for (int target : graph.owners.value(edge.name)) outputs.insert(target);
        }
        for (int row : std::as_const(inputs)) rows[row] = Relation::Input;
        for (int row : std::as_const(outputs))
            rows[row] = inputs.contains(row) ? Relation::Both : Relation::Output;
        rows[current] = Relation::Current;
    }
    Relation wire(int from, int to) const {
        if (!active()) return Relation::None;
        if (at(from)==Relation::Current) return at(to)==Relation::Current ? Relation::Both : Relation::Output;
        if (at(to)==Relation::Current) return Relation::Input;
        return chain && at(from)!=Relation::Dim ? Relation::Indirect : Relation::Dim;
    }
};

class Card final : public QAbstractButton {
  public:
    explicit Card(QWidget* parent) : QAbstractButton(parent) {
        setAttribute(Qt::WA_Hover);
    }
    int row = -1;
    bool marked{};
    Relation relation{};
    double scale{1.};
    QString slotKey;
    QPointF logicalCenter;
    QString title, subtitle, field;
    Link link{};
    QPoint port(bool output) const { return {output ? width() - qRound(10*scale) : qRound(9*scale), height() / 2}; }
    bool hit(QPoint point, bool output) const {
        return isEnabled() && QLineF(point, port(output)).length() <= std::max(5., 12*scale);
    }
    QColor accent;
    void describe(int target, QString name, QString detail, QString fieldText, QColor color) {
        row = target;
        title = name;
        subtitle = detail;
        field = fieldText;
        accent = color;
        setEnabled(row >= 0);
        setCursor(row >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setText(title + "\n" + subtitle + "\n" + field);
        setToolTip("<p>" + text().toHtmlEscaped().replace('\n', "<br>") + "</p>");
        update();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (relation == Relation::Dim && !marked && !underMouse()) p.setOpacity(.36);
        p.scale(scale, scale);
        const int w = qRound(width()/scale), h = qRound(height()/scale);
        const bool hot = isEnabled() && (underMouse() || hasFocus());
        const auto trace = relationColor(relation);
        p.setBrush(marked ? QColor("#164e55") : trace.isValid() ? trace.darker(380) :
                   hot ? QColor("#263d51") : QColor("#1b2939"));
        p.setPen(trace.isValid() ? QPen(trace,std::max(2.,1.4/scale)) :
                 QPen(marked ? mint : hot ? accent : QColor("#405265"), marked || hot ? 2 : 1));
        p.drawRoundedRect(QRect(1, 1, w-2, h-2), 9, 9);
        if (marked) {
            p.setPen(QPen(mint, 2));
            p.drawLine(w-18, 11, w-14, 15);
            p.drawLine(w-14, 15, w-7, 7);
        }
        p.setPen(QPen(trace.isValid() ? trace : accent, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(14, 3, 42, 3);
        if (isEnabled()) {
            p.setPen(QPen(blue, 2));
            p.setBrush(QColor("#101b28"));
            p.drawEllipse(QPoint(9, h/2), 6, 6);
            p.setBrush(gold);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPoint(w-10, h/2), 6, 6);
        }
        const int line = fontMetrics().height() + 2;
        int y = (h - 3 * line) / 2;
        auto draw = [&](const QString& s, QColor color, bool bold) {
            QFont f = font();
            f.setBold(bold);
            p.setFont(f);
            p.setPen(color);
            p.drawText(22, y, w - 44, line, Qt::AlignVCenter | Qt::TextSingleLine,
                       p.fontMetrics().elidedText(s, Qt::ElideRight, w - 44));
            y += line;
        };
        draw(title, QColor("#f3f7ff"), true);
        draw(subtitle, QColor("#bac9d8"), false);
        draw(field, trace.isValid() ? trace : accent, false);
    }
};

// A child overlay keeps the selection visible on top of the card widgets.
class SelectionBox final : public QWidget {
  public:
    explicit SelectionBox(QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(101, 224, 195, 38));
        painter.setPen(mint);
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
};

class GraphMap final : public QLabel {
  public:
    using QLabel::QLabel;
    std::function<void(QPoint)> jump;
    void mousePressEvent(QMouseEvent* event) override {
        auto action = jump;
        if (action && event->button() == Qt::LeftButton) action(event->pos());
    }
};

class Board final : public QWidget {
    static QAction* addSaveAction(QMenu& menu, bool enabled) {
        auto* save = menu.addAction(uiText("保存到实体仓库…") + "\tCtrl+Shift+S");
        save->setObjectName("graphSaveKitAction");
        save->setEnabled(enabled);
        return save;
    }
    QAction* addCopyAction(QMenu& menu, bool enabled) const {
        auto* copy = menu.addAction((graph.readOnly ? uiText("复制实体到 MAP") : uiText("复制实体")) + "\tCtrl+C");
        if (!graph.readOnly) copy->setObjectName("graphCopy");
        copy->setEnabled(enabled);
        return copy;
    }
    QAction* addPasteAction(QMenu& menu) const {
        auto* paste = menu.addAction(uiText("粘贴实体") + "…\tCtrl+V");
        paste->setObjectName("graphPaste");
        paste->setEnabled(hasCopy);
        return paste;
    }
    static constexpr int capacity = 5;
    struct Side {
        std::array<Card*, capacity> cards{};
        QToolButton *prev, *next;
        qint64 start{}, total{};
        int visible{};
    };
    const Graph& graph;
    Card* center;
    Side left, right, shelf;
    QList<int> pinnedIds;
    QSet<int> markedIds;
    Trace trace;
    graph_tools::Route route;
    int pulseRow{-1};
    PairId pulsePair{};
    double progress{};
    bool navigator{}, wireLabels{true};
    GraphMap mini{this};
    QHash<int,int> folded; // row to representative row
    QList<QRect> groupBoxes;
    static QColor groupColor(int index) {
        static const QColor colors[]{"#499fcb","#36b89b","#a187ea","#df984c"};
        return colors[std::clamp(index,0,3)];
    }
    Relation displayRole(int row) const {
        if (row >= 0 && row == pulseRow) return Relation::Current;
        if (view.overview && !route.rows.isEmpty()) {
            if (!route.rows.contains(row)) return Relation::Dim;
            return row == current ? Relation::Current : Relation::Indirect;
        }
        return trace.at(row);
    }
    bool simplify{true};
    bool linkedOnly{true};
    bool included(int row) const { return !linkedOnly || graph.linked.at(row); }
    int overviewCount() const { return linkedOnly ? graph.linkedCount : int(graph.entities.size()); }
    struct Selection {
        QPoint start;
        Qt::KeyboardModifiers modifiers;
        QSet<int> initial;
        bool moved{};
    };
    std::optional<Selection> selection;
    SelectionBox selectionBox{this};
    QList<Card*> cards;
    Card* dragging{};
    PairId hoveredPair{};
    QPoint cursorPoint;
    int shelfHeight() const { return shelf.visible ? cardHeight() + 24 : 0; }

    Card* destination(QPoint point) const {
        for (auto* card : cards)
            if (card->isVisible() && card->hit(point - card->pos(), false)) return card;
        return nullptr;
    }
    void stopDrag() {
        if (!dragging) return;
        dragging->setCursor(Qt::PointingHandCursor);
        dragging = nullptr;
        update();
    }
    int current = -1;
    int pageSize;
    QTimer singleClick;
    int pendingRow = -1;

    Layout view;
    bool snap{};
    bool panning{};
    bool fitOnResize{};
    QPoint pressPoint;
    QPointF startPan;
    Card* pressed{};
    std::optional<Layout> beforeMove;
    QMap<QString,QPointF> startingPositions;
    QPointF grabCenter;
    QList<QPointF> automatic;
    QList<QRect> overviewRects;
    QHash<int, Card*> visibleRows;
    QList<Card*> spareCards;
    static constexpr int grid = 20;
    static constexpr int overviewWidth = 260;
    QPointF anchor() const { return {width() * .5, (height() + 45) * .5}; }
    QPointF screenAt(QPointF point) const {
        return anchor() + view.camera().pan + point * view.camera().zoom;
    }
    QPointF worldAt(QPointF point) const {
        return (point - anchor() - view.camera().pan) / view.camera().zoom;
    }
    QString allKey(int row) const { return "a/" + QString::number(graph.entities.at(row).id); }
    QPointF allCenter(int row) const { return view.positions.value(allKey(row), automatic.at(row)); }
    QRect cardRect(QPointF point, int w) const {
        const auto zoom = view.camera().zoom;
        auto box = QRect(0, 0, std::max(1, qRound(w*zoom)), std::max(1, qRound(cardHeight()*zoom)));
        box.moveCenter(screenAt(point).toPoint());
        return box;
    }
    void placeCard(Card* card, QString key, QPointF fallback, int w) {
        card->slotKey = std::move(key);
        card->logicalCenter = view.positions.value(card->slotKey, fallback);
        card->scale = view.camera().zoom;
        const auto box = cardRect(card->logicalCenter, w);
        card->setGeometry(box);
        if (box.top() < 46) card->setMask(QRegion(0, 46-box.top(), box.width(), box.height()));
        else card->clearMask();
        card->update();
    }
    void stopMove(bool cancel) {
        pressed = nullptr;
        if (!beforeMove) return;
        auto old = std::move(*beforeMove);
        beforeMove.reset();
        startingPositions.clear();
        if (cancel) { view = std::move(old); arrange(); }
        else if (old != view) layoutChanged(old);
    }
    void moveCard(QPoint point) {
        if (!pressed) return;
        if (!beforeMove) {
            if ((point - pressPoint).manhattanLength() < QApplication::startDragDistance()) return;
            fitOnResize = false;
            beforeMove = view;
            singleClick.stop();
            pressed->setDown(false);
            pressed->raise();
            grabCenter = pressed->logicalCenter;
            const bool group = markedIds.contains(graph.entities.at(pressed->row).id);
            startingPositions.insert(pressed->slotKey, grabCenter);
            if (group && view.overview) {
                for (int id : markedIds) {
                    const auto row = graph.rowOf(id);
                    if (row >= 0 && included(row)) startingPositions.insert(allKey(row), allCenter(row));
                }
            } else if (group) {
                for (const auto* card : cards)
                    if (!card->isHidden() && card->row >= 0 && markedIds.contains(graph.entities.at(card->row).id))
                        startingPositions.insert(card->slotKey, card->logicalCenter);
            }
        }
        auto delta = QPointF(point - pressPoint) / view.camera().zoom;
        if (snap) {
            const auto target = grabCenter + delta;
            delta = QPointF(std::round(target.x()/grid)*grid, std::round(target.y()/grid)*grid) - grabCenter;
        }
        for (auto it = startingPositions.cbegin(); it != startingPositions.cend(); ++it)
            view.positions[it.key()] = it.value() + delta;
        arrange();
    }
    bool panEvent(QMouseEvent* mouse) {
        const auto here = mapFromGlobal(mouse->globalPosition().toPoint());
        if (mouse->type() == QEvent::MouseButtonPress && mouse->button() == Qt::MiddleButton) {
            if (pressed || dragging) return true;
            singleClick.stop();
            panning = true;
            fitOnResize = false;
            pressPoint = here;
            startPan = view.camera().pan;
            setCursor(Qt::ClosedHandCursor);
            grabMouse();
            return true;
        }
        if (!panning) return false;
        view.camera().pan = startPan + here - pressPoint;
        if (mouse->type() == QEvent::MouseButtonRelease || !(mouse->buttons() & Qt::MiddleButton)) {
            panning = false;
            releaseMouse();
            unsetCursor();
        }
        arrange();
        return true;
    }
    void zoomAt(QPointF point, double factor) {
        if (interacting()) return;
        fitOnResize = false;
        singleClick.stop();
        const auto fixed = worldAt(point);
        auto& camera = view.camera();
        camera.zoom = std::clamp(camera.zoom * factor, view.overview ? .0001 : .05, 3.);
        camera.pan = point - anchor() - fixed * camera.zoom;
        arrange();
    }
    void wheelEvent(QWheelEvent* event) override {
        const bool horizontal = std::abs(event->angleDelta().x()) > std::abs(event->angleDelta().y()) ||
                                std::abs(event->pixelDelta().x()) > std::abs(event->pixelDelta().y());
        if (graph.external && (horizontal || event->modifiers().testFlag(Qt::ShiftModifier))) {
            const int pixels = horizontal ? event->pixelDelta().x() : event->pixelDelta().y();
            const int angle = horizontal ? event->angleDelta().x() : event->angleDelta().y();
            panBy(pixels ? pixels : angle);
            event->accept();
            return;
        }
        const auto ticks = event->angleDelta().y() ? event->angleDelta().y()/120. : event->pixelDelta().y()/80.;
        zoomAt(mapFromGlobal(event->globalPosition()), std::pow(1.15, ticks));
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (selection) {
            if (event->button() == Qt::LeftButton) {
                previewSelection(event->pos());
                finishSelection(false);
            }
            return;
        }
        if (!panEvent(event)) QWidget::mouseReleaseEvent(event);
    }

    void highlight() {
        if (selectionChanged) selectionChanged(!markedIds.isEmpty());
        for (auto* card : cards) {
            const bool selected = card->row >= 0 && card->row < graph.entities.size() &&
                                  markedIds.contains(graph.entities.at(card->row).id);
            auto role = displayRole(card->row);
            if (!view.overview && trace.active() && card != center && card->row==current)
                role = Relation::Both;
            if (card->marked == selected && card->relation == role) continue;
            card->marked = selected;
            card->relation = role;
            card->setAccessibleDescription(relationLabel(role));
            card->update();
        }
    }
    void selectionHint() {
        if (graph.readOnly) {
            status(markedIds.isEmpty() ? QString() : uiText("已选 %1 个实体，按 Ctrl+C 复制到 MAP。").arg(markedIds.size()));
            return;
        }
        status(markedIds.isEmpty() ? QString()
            : uiText("已选 %1 个实体。Ctrl+C 复制，Ctrl+D 创建副本，单击空白处取消选择。").arg(markedIds.size())
                + "\n" + uiText("拖动选中的卡片可整组移动，按 Delete 可查看删除清单。"));
    }
    void previewSelection(QPoint end) {
        if (!selection->moved && (end - selection->start).manhattanLength() < QApplication::startDragDistance())
            return;
        const bool first = !selection->moved;
        selection->moved = true;
        const auto area = QRect(selection->start, end).normalized().intersected(rect().adjusted(0, 46, 0, 0));
        selectionBox.setGeometry(area);
        if (first) {
            selectionBox.show();
            selectionBox.raise();
        }
        QSet<int> hits;
        auto include = [&](int row, const QRect& bounds) {
            if (row < 0 || !area.intersects(bounds)) return;
            const auto& node = graph.entities.at(row);
            if (node.type.compare("worldspawn", Qt::CaseInsensitive) != 0) hits.insert(node.id);
        };
        if (view.overview) {
            for (int row = 0; row < overviewRects.size(); ++row) include(row, overviewRects.at(row));
        } else {
            for (auto* card : std::as_const(cards))
                if (!card->isHidden()) include(card->row, card->geometry());
        }
        // Recalculate from the press snapshot, even when a repeated output
        // shows the same entity on more than one card.
        if (selection->modifiers & Qt::ControlModifier) {
            for (int id : selection->initial)
                if (!hits.remove(id)) hits.insert(id);
        } else if (selection->modifiers & Qt::ShiftModifier) {
            hits.unite(selection->initial);
        }
        if (!first && hits == markedIds) return;
        markedIds = std::move(hits);
        highlight();
        if (view.overview && view.all.zoom < .25) update();
        status(uiText("框选中 · 已选 %1 个实体 · Esc 取消").arg(markedIds.size()));
    }
    void finishSelection(bool cancel) {
        if (cancel) markedIds = selection->initial;
        else if (!selection->moved) {
            markedIds.clear();
            trace.id = -1;
            singleClick.stop();
        }
        selection.reset();
        selectionBox.hide();
        highlight();
        update();
        selectionHint();
    }
    static bool isCopyShortcut(const QKeyEvent& event) {
        return event.modifiers() == Qt::ControlModifier &&
               (event.key() == Qt::Key_C || event.key() == Qt::Key_V || event.key() == Qt::Key_D);
    }
    bool event(QEvent* event) override {
        // While the dialog gains focus, Qt can still match viewport actions
        // before the board or its cards receive the key press.
        if (event->type() == QEvent::ShortcutOverride && isCopyShortcut(*static_cast<QKeyEvent*>(event))) {
            event->accept();
            return true;
        }
        if (event->type()==QEvent::ToolTip && graph.external && view.overview && view.all.zoom < .25) {
            auto* help = static_cast<QHelpEvent*>(event);
            for (int row=0; row<overviewRects.size(); ++row) {
                const auto box = overviewRects.at(row);
                if (!box.contains(help->pos()) || help->pos().y()<46) continue;
                QToolTip::showText(help->globalPos(),graph.entities.at(row).label().toHtmlEscaped(),this,box);
                return true;
            }
        }
        if ((event->type() == QEvent::UngrabMouse || event->type() == QEvent::WindowDeactivate ||
             event->type() == QEvent::Hide) && selection)
            finishSelection(true);
        return QWidget::event(event);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (selection) return;
        if (panEvent(event) || foldedAt(event->pos()) >= 0) return;
        if (view.overview && view.all.zoom < .25 && event->button() == Qt::LeftButton) {
            for (int row = 0; row < overviewRects.size(); ++row)
                if (overviewRects[row].contains(event->pos())) {
                    if (graph.external) pick(row);
                    else follow(row);
                    return;
                }
        }
        if (event->button() == Qt::LeftButton && event->pos().y() >= 46 &&
            !childAt(event->pos()) && !atWire(event->pos())) {
            singleClick.stop();
            setFocus();
            selection = Selection{event->pos(), event->modifiers(), markedIds};
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }
    void keyPressEvent(QKeyEvent* event) override {
        if (selection) {
            if (event->key() == Qt::Key_Escape) finishSelection(true);
            event->accept();
            return;
        }
        if (pressed || panning) {
            if (event->key() == Qt::Key_Escape) {
                stopMove(true);
                if (panning) {
                    view.camera().pan = startPan;
                    panning = false;
                    releaseMouse();
                    unsetCursor();
                    arrange();
                }
            }
            event->accept();
            return;
        }
        if (event->key()==Qt::Key_Escape && trace.active() && !dragging) {
            trace.id = -1;
            singleClick.stop();
            highlight();
            update();
            return;
        }
        if (isCopyShortcut(*event)) {
            event->accept();
            if (graph.readOnly && event->key() != Qt::Key_C) return;
            if (event->isAutoRepeat() || dragging) return;
            singleClick.stop();
            if (event->key() == Qt::Key_V) return pasteEntities();
            if (view.overview && !overviewCount()) return;
            int row = current;
            for (auto* card : cards)
                if (card->hasFocus() && card->isVisible() && card->isEnabled()) row = card->row;
            copyEntities(markedIds.isEmpty() ? QSet<int>{graph.entities.at(row).id} : markedIds,
                         event->key() == Qt::Key_D);
            return;
        }
        if (event->key() != Qt::Key_Delete || (event->modifiers() & ~Qt::KeypadModifier))
            return QWidget::keyPressEvent(event);
        event->accept();
        if (graph.readOnly) return;
        if (event->isAutoRepeat() || dragging) return;
        singleClick.stop();
        if (!markedIds.isEmpty()) return eraseEntities(markedIds);
        for (const auto* card : cards) {
            if (card->hasFocus() && card->isVisible() && card->isEnabled()) {
                eraseEntities({graph.entities.at(card->row).id});
                return;
            }
        }
        if (hasFocus() && (!view.overview || (included(current) && !folded.contains(current)))) eraseEntities({graph.entities.at(current).id});
    }

    // The first release of a double click must not replace the card under the pointer.
    bool eventFilter(QObject* watched, QEvent* event) override {
        auto* card = static_cast<Card*>(watched);
        if (event->type() == QEvent::Wheel) {
            wheelEvent(static_cast<QWheelEvent*>(event));
            return true;
        }
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove ||
            event->type() == QEvent::MouseButtonRelease) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (panEvent(mouse)) return true;
            if (pressed == card && event->type() == QEvent::MouseMove) {
                if (mouse->buttons() & Qt::LeftButton) moveCard(mapFromGlobal(mouse->globalPosition().toPoint()));
                else stopMove(true);
                return true;
            }
            if (pressed == card && event->type() == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton) {
                const bool moved = beforeMove.has_value();
                stopMove(false);
                if (moved) return true;
            }
        }
        if (pressed == card && (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide ||
                                event->type() == QEvent::MouseButtonDblClick || event->type() == QEvent::ContextMenu))
            stopMove(true);
        if (dragging == card && (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide))
            stopDrag();
        if (!card->isEnabled()) return false;
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton && mouse->modifiers() == Qt::ControlModifier) {
                singleClick.stop();
                const auto& node = graph.entities.at(card->row);
                if (node.type.compare("worldspawn", Qt::CaseInsensitive) == 0) {
                    status(uiText("请选择完整的非世界实体。"));
                    return true;
                }
                if (!markedIds.remove(node.id)) markedIds.insert(node.id);
                card->setDown(false);
                setFocus();
                highlight();
                selectionHint();
                return true;
            }
            if (!graph.readOnly && mouse->button() == Qt::LeftButton && card->hit(mouse->pos(), true)) {
                singleClick.stop();
                status({});
                dragging = card;
                cursorPoint = card->pos() + mouse->pos();
                card->setCursor(Qt::CrossCursor);
                card->setDown(false);
                return true;
            }
            if (mouse->button() == Qt::LeftButton && event->type() == QEvent::MouseButtonPress &&
                !card->hit(mouse->pos(), false)) {
                singleClick.stop();
                pressed = card;
                pressPoint = mapFromGlobal(mouse->globalPosition().toPoint());
            }
        }
        if (dragging == card && (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonRelease)) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (event->type() == QEvent::MouseMove && !(mouse->buttons() & Qt::LeftButton)) {
                stopDrag();
                return false;
            }
            cursorPoint = card->pos() + mouse->pos();
            if (event->type() == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton) {
                const int from = dragging->row;
                auto* to = destination(cursorPoint);
                stopDrag();
                if (to) wire(from, to->row);
                else if (cursorPoint.y() > 45 && rect().contains(cursorPoint) && !childAt(cursorPoint)
                         && !atWire(cursorPoint)) createEntity(from);
                else status(uiText("请拖到接收实体左侧的蓝色圆点。"));
            }
            update();
            return true;
        }
        if (event->type() == QEvent::ContextMenu) {
            stopDrag();
            singleClick.stop();
            const auto* context = static_cast<QContextMenuEvent*>(event);
            QMenu menu(card);
            if (graph.readOnly) {
                auto* copy = addCopyAction(menu, true);
                auto* save = addSaveAction(menu, true);
                auto* locate = menu.addAction(uiText("在地图中定位"));
                const int row = card->row;
                const int id = graph.entities.at(row).id;
                const auto ids = markedIds.contains(id) ? markedIds : QSet<int>{id};
                auto* choice = menu.exec(context->globalPos());
                if (choice == copy) copyEntities(ids, false);
                if (choice == save) saveEntities(ids);
                if (choice == locate) locateRow(row);
                return true;
            }
            auto* properties = menu.addAction(uiText("属性…"));
            auto* locate = menu.addAction(graph.external ? uiText("在 3D 预览中定位") : uiText("在地图中定位"));
            const auto& node = graph.entities.at(card->row);
            const bool allowed = node.type.compare("worldspawn", Qt::CaseInsensitive) != 0;
            auto* copy = addCopyAction(menu, allowed);
            auto* duplicate = menu.addAction(uiText("创建副本") + "\tCtrl+D");
            auto* paste = addPasteAction(menu);
            auto* save = addSaveAction(menu, allowed);
            duplicate->setObjectName("graphDuplicate");
            duplicate->setEnabled(allowed);
            auto* remove = pinnedIds.contains(node.id) ? menu.addAction(uiText("从画布移除")) : nullptr;
            menu.addSeparator();
            const auto ids = markedIds.contains(node.id) ? markedIds : QSet<int>{node.id};
            auto* erase = menu.addAction((ids.size() > 1 ? uiText("删除选中的 %1 个实体").arg(ids.size())
                                                        : uiText("删除实体")) + "\tDel");
            erase->setObjectName("graphDeleteEntity");
            erase->setEnabled(allowed);
            const auto position = context->reason() == QContextMenuEvent::Keyboard
                ? card->mapToGlobal(card->rect().center()) : context->globalPos();
            const int row = card->row;
            auto* choice = menu.exec(position);
            if (choice == properties) edit(row);
            else if (choice == locate) locateRow(row);
            else if (choice == copy || choice == duplicate)
                copyEntities(ids, choice == duplicate);
            else if (choice == paste) pasteEntities();
            else if (choice == save) saveEntities(ids);
            else if (choice == erase) eraseEntities(ids);
            else if (remove && choice == remove) {
                pinnedIds.removeAll(node.id);
                arrange();
            }
            return true;
        }
        if (event->type() != QEvent::MouseButtonRelease && event->type() != QEvent::MouseButtonDblClick)
            return false;
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (mouse->button() != Qt::LeftButton) return false;
        if (event->type() == QEvent::MouseButtonDblClick) {
            singleClick.stop();
            card->setDown(false);
            edit(card->row);
            return true;
        }
        if (!card->isDown()) return false;
        card->setDown(false);
        if (card->rect().contains(mouse->position().toPoint())) {
            if (view.overview || card->row == current) {
                pick(card->row);
                return true;
            }
            pendingRow = card->row;
            singleClick.start(QApplication::doubleClickInterval());
        }
        return true;
    }

    void populate(Side& side, bool incoming) {
        auto page = graph.page(current, incoming, side.start, pageSize);
        if (side.start > 0 && side.start >= page.total) {
            side.start = page.total ? (page.total - 1) / pageSize * pageSize : 0;
            page = graph.page(current, incoming, side.start, pageSize);
        }
        side.total = page.total;
        side.visible = int(page.entries.size());
        side.prev->setVisible(side.total > pageSize);
        side.next->setVisible(side.total > pageSize);
        side.prev->setEnabled(side.start > 0);
        side.next->setEnabled(side.start + pageSize < side.total);
        for (int i = 0; i < capacity; ++i) {
            auto* card = side.cards[i];
            card->setVisible(i < side.visible);
            if (i >= side.visible) continue;
            const auto& [row, link] = page.entries[i];
            const auto& source = graph.entities[link.row];
            card->link = link;
            QString field = link.key + " = " + link.rawValue;
            if (link.timed) field += " s";
            else if (link.key == "target" && !source.delay.isEmpty() && supportsDelay(source.type))
                field = source.delay + " s   ·   " + field;
            if (link.master) field = uiText("条件") + "  ·  " + field;
            if (row < 0) {
                const bool dynamic = link.dynamic();
                const bool outside = graph.external && graph.external->contains(link.name);
                card->describe(-1, link.name, dynamic ? uiText("动态目标") :
                               outside ? uiText("组合外目标") : uiText("未找到对应的 targetname。"),
                               field, dynamic ? QColor("#c4a6ff") : outside ? gold : red);
                continue;
            }
            const auto& node = graph.entities[row];
            const auto matches = graph.owners.value(link.name).size();
            auto detail = node.identity();
            if (matches > 1) detail = uiText("同名 %1 项").arg(matches) + "   ·   " + detail;
            if (row == current) detail = uiText("引用自身") + "   ·   " + detail;
            card->describe(row, node.title(), detail, field, incoming ? blue : gold);
        }
    }

    static constexpr int perShelf = 3;
    void arrangeShelf() {
        // Hide pins already shown as neighbours. They reappear after disconnect/undo.
        QList<int> extra;
        for (int id : pinnedIds) {
            const int row = graph.rowOf(id);
            if (row < 0) continue;
            const auto visible = [row](Card* card) { return card->row == row; };
            if (row != current && !std::any_of(left.cards.begin(), left.cards.begin() + left.visible, visible)
                && !std::any_of(right.cards.begin(), right.cards.begin() + right.visible, visible))
                extra << row;
        }
        shelf.total = extra.size();
        if (shelf.start >= shelf.total) shelf.start = 0;
        shelf.visible = int(std::min<qint64>(perShelf, shelf.total - shelf.start));
        shelf.prev->setVisible(shelf.total > perShelf);
        shelf.next->setVisible(shelf.total > perShelf);
        shelf.prev->setEnabled(shelf.start > 0);
        shelf.next->setEnabled(shelf.start + perShelf < shelf.total);
        const int y = height() - shelfHeight() + 12, h = cardHeight(), w = width() * 27 / 100;
        shelf.prev->setGeometry(6, y + h / 2 - 13, 26, 26);
        shelf.next->setGeometry(width() - 32, y + h / 2 - 13, 26, 26);
        for (int i = 0; i < perShelf; ++i) {
            auto* card = shelf.cards[i];
            card->setVisible(i < shelf.visible);
            if (i >= shelf.visible) continue;
            const int row = extra.at(shelf.start + i);
            const auto& node = graph.entities[row];
            card->describe(row, node.title(), node.identity(), uiText("已加入画布"), QColor("#bba6ff"));
            placeCard(card, "p/" + QString::number(node.id),
                      QPointF((2*i + 1 - shelf.visible) * (w + 20) / 2, y+h/2-anchor().y()), w);
        }
    }

    QList<QList<int>> flowLayers(QList<int>& isolated) const {
        const int n = int(graph.entities.size());
        const int columns = std::max(6, int(std::ceil(std::sqrt(overviewCount() * .8))));
        QList<QList<int>> layers(columns);
        // Wait for the last sender of each name before placing its receivers.
        // Shared names cost one visit per endpoint, even for many-to-many links.
        struct Group { qsizetype remaining{}; int depth{}; };
        QHash<QString,Group> groups;
        for (auto it = graph.senders.cbegin(); it != graph.senders.cend(); ++it) {
            const auto count = std::count_if(it->cbegin(), it->cend(), [&](const Link& e) { return included(e.row); });
            if (count) groups.insert(it.key(),Group{count});
        }
        QList<int> ready, depth(n,0), pending(n,0);
        for (int row = 0; row < n; ++row) {
            if (!included(row)) continue;
            const auto& node = graph.entities.at(row);
            for (const auto& name : node.names)
                if (groups.contains(name)) ++pending[row];
            if (pending.at(row)) continue;
            if (node.outgoing.isEmpty()) isolated << row;
            else ready << row;
        }
        int next = 0, cycle = 0;
        for (;;) {
            if (next == ready.size()) {
                // Break a cycle in document order without scheduling any row twice.
                while (cycle < n && (!pending.at(cycle) || graph.entities.at(cycle).outgoing.isEmpty())) ++cycle;
                if (cycle == n) break;
                // A feedback edge may share the same name as an earlier input.
                for (const auto& name : graph.entities.at(cycle).names)
                    depth[cycle] = std::max(depth.at(cycle),groups.value(name).depth);
                pending[cycle] = 0;
                ready << cycle;
            }
            const int row = ready.at(next++);
            layers[depth.at(row) % columns] << row;
            for (const auto& edge : graph.entities.at(row).outgoing) {
                if (edge.dynamic()) continue;
                auto& group = groups[edge.name];
                group.depth = std::max(group.depth,depth.at(row)+1);
                if (--group.remaining) continue;
                for (int target : graph.owners.value(edge.name)) {
                    if (!pending.at(target)) continue;
                    depth[target] = std::max(depth.at(target),group.depth);
                    if (!--pending[target]) ready << target;
                }
            }
        }
        return layers;
    }
    void buildOverview() {
        automatic.resize(graph.entities.size());
        const int n = overviewCount();
        QList<int> isolated;
        QList<QList<int>> layers;
        if (graph.external && graph.dense) {
            // Match the legend and the module browser, keeping each bank together.
            layers.resize(3);
            for (int row=0; row<automatic.size(); ++row)
                if (included(row)) layers[graph.entities.at(row).module] << row;
        } else layers = flowLayers(isolated);
        if (graph.external) {
            // Keep overflow next to its own layer, rather than mixing unrelated
            // levels across a separate strip under the entire graph.
            if (!isolated.isEmpty()) layers.append(std::move(isolated));
            const double stride = cardHeight()+20.;
            const double aspect = std::max(1,width()-48) / double(std::max(1,height()-85));
            const int limit = std::max(3,int(std::ceil(std::sqrt(n*360. / (stride*aspect)))));
            double x = 0;
            for (const auto& layer : std::as_const(layers)) {
                const int size = int(layer.size());
                if (!size) continue;
                const int count = (size + limit - 1) / limit;
                for (int part = 0; part < count; ++part, x+=360.) {
                    const int begin = part*size/count, end = (part+1)*size/count;
                    for (int i = begin; i < end; ++i)
                        automatic[layer.at(i)] = QPointF(x, (i-begin-(end-begin-1)*.5)*stride);
                }
                if (graph.dense) x += 120.;
            }
            return;
        }
        const int columns = std::max(3,int(std::ceil(std::sqrt(isolated.size()*.8))));
        const int limit = std::max(6, int(std::ceil(std::sqrt(n)*1.6)));
        int heightInRows = 0;
        for (const auto& layer : std::as_const(layers))
            heightInRows = std::max(heightInRows, std::min(limit,int(layer.size())));
        const double stride = cardHeight()+20.;
        int column = 0;
        for (const auto& layer : std::as_const(layers)) {
            for (int start=0; start<layer.size(); start+=limit, ++column) {
                const int count = std::min(limit,int(layer.size())-start);
                for (int i=0; i<count; ++i)
                    automatic[layer.at(start+i)] = QPointF(column*360., ((heightInRows-count)*.5+i)*stride);
            }
        }
        for (int i=0; i<isolated.size(); ++i)
            automatic[isolated.at(i)] = QPointF((i%columns)*360., (heightInRows+i/columns)*stride);
    }
    void arrangeGroups() {
        folded.clear();
        groupBoxes.clear();
        for (const auto& group : view.groups) {
            QRect box;
            int representative = -1;
            for (int id : group.ids) {
                int row = graph.rowOf(id);
                if (row < 0 || !included(row)) continue;
                if (representative < 0) representative = row;
                if (group.folded) {
                    folded.insert(row,representative);
                    if (row == representative) box = overviewRects.at(row);
                    overviewRects[row] = {};
                } else box |= overviewRects.at(row);
            }
            groupBoxes.append(box);
        }
    }
    QRect portBox(int row) const {
        if (!folded.contains(row)) return overviewRects.at(row);
        return cardRect(allCenter(folded.value(row)),overviewWidth);
    }
    void drawGroups(QPainter& p) const {
        for (int i = 0; i < groupBoxes.size(); ++i) {
            const auto& group = view.groups.at(i);
            auto box = groupBoxes.at(i);
            if (box.isEmpty()) continue;
            const auto color = groupColor(group.color);
            if (!group.folded) box.adjust(-8,-24,8,7);
            p.setPen(QPen(color,1.5));
            auto fill = color;
            fill.setAlpha(group.folded ? 215 : 24);
            p.setBrush(fill);
            p.drawRoundedRect(box,7,7);
            const auto text = (group.folded ? QStringLiteral("▶  ") : QString()) +
                group.name + "  ·  " + QString::number(group.ids.size()) + "    " + group.note;
            p.setPen(group.folded ? QColor("#101b28") : color.lighter(135));
            p.drawText(box.adjusted(7,2,-5,-2),group.folded ? Qt::AlignCenter : Qt::AlignTop,
                       fontMetrics().elidedText(text,Qt::ElideRight,std::max(0,box.width()-12)));
        }
    }
    int foldedAt(QPoint point) const {
        if (view.overview)
            for (int i=0; i<groupBoxes.size(); ++i)
                if (view.groups.at(i).folded && groupBoxes.at(i).contains(point)) return i;
        return -1;
    }
    void drawNavigator() {
        mini.setVisible(navigator && view.overview);
        if (mini.isHidden()) return;
        mini.setGeometry(width()-192,height()-128,180,116);
        mini.raise();
        QPixmap pixmap(mini.size());
        pixmap.fill(QColor("#142538"));
        QPainter p(&pixmap);
        QRect area = rect().adjusted(0,46,0,0);
        for (const auto& box : overviewRects) area |= box;
        for (const auto& box : groupBoxes) area |= box;
        const auto scale = std::min(168./area.width(),104./area.height());
        const auto offset = QPointF(mini.rect().center()) - QPointF(area.center())*scale;
        mini.jump = [this,scale,offset](QPoint point) {
            if (interacting()) return;
            fitOnResize = false;
            view.all.pan += anchor() - (point-offset)/scale;
            arrange();
        };
        auto convert = [&](QRect box) {
            return QRectF(offset + QPointF(box.topLeft())*scale,
                          QSizeF(std::max(2.,box.width()*scale),std::max(2.,box.height()*scale)));
        };
        for (int r=0; r<overviewRects.size(); ++r)
            if (!overviewRects.at(r).isEmpty()) p.fillRect(convert(overviewRects.at(r)), r==current ? mint : blue);
        for (int i=0; i<groupBoxes.size(); ++i)
            if (!groupBoxes.at(i).isEmpty() && view.groups.at(i).folded)
                p.fillRect(convert(groupBoxes.at(i)),groupColor(view.groups.at(i).color));
        p.setPen(QPen(Qt::white,1));
        p.drawRect(convert(rect().adjusted(0,46,0,0)));
        p.setPen(QColor("#637e99"));
        p.drawRect(mini.rect().adjusted(0,0,-1,-1));
        p.end();
        mini.setPixmap(pixmap);
    }
    void arrangeOverview() {
        if (automatic.size() != graph.entities.size()) buildOverview();
        for (auto* side : {&left, &right, &shelf}) {
            side->prev->hide();
            side->next->hide();
            for (auto* card : side->cards) if (card) card->hide();
        }
        center->hide();
        const auto viewport = rect().adjusted(0, 46, 0, 0);
        overviewRects.resize(automatic.size());
        for (int row = 0; row < automatic.size(); ++row)
            overviewRects[row] = included(row) ? cardRect(allCenter(row), overviewWidth) : QRect{};
        arrangeGroups();
        // Reuse widgets as they leave the viewport. At very small scales draw
        // an overview with the painter instead of creating thousands of widgets.
        for (auto it = visibleRows.begin(); it != visibleRows.end();) {
            auto* card = it.value();
            if (card != pressed && (it.key() >= overviewRects.size() || view.all.zoom < .25 ||
                                    !overviewRects.at(it.key()).intersects(viewport))) {
                card->hide();
                spareCards << card;
                it = visibleRows.erase(it);
            } else ++it;
        }
        if (view.all.zoom < .25) {
            highlight();
            return;
        }
        for (int row = 0; row < overviewRects.size(); ++row) {
            if (!overviewRects.at(row).intersects(viewport) && (!pressed || pressed->row != row)) continue;
            auto*& card = visibleRows[row];
            if (!card) {
                if (!spareCards.isEmpty()) card = spareCards.takeLast();
                else {
                    card = new Card(this);
                    card->setObjectName("graphNode");
                    card->installEventFilter(this);
                    cards << card;
                    connect(card, &QAbstractButton::clicked, this, [this, node=card] { follow(node->row); });
                }
            }
            const auto& node = graph.entities.at(row);
            const auto color = row == current ? mint : graph.external ? moduleColors[node.module] :
                               node.outgoing.isEmpty() ? blue : gold;
            const auto accent = node.missing ? red : color;
            if (card->row != row || card->accent != accent || card->isHidden()) {
                auto field = "#" + QString::number(node.id);
                if (node.missing) field += "   ! " + uiText("缺失目标") + " × " + QString::number(node.missing);
                else if (!node.origin.isEmpty()) field += "   (" + node.origin + ")";
                card->describe(row, node.title(), node.names.isEmpty() ? uiText("（未命名）") : node.type,field,accent);
            }
            placeCard(card, allKey(row), automatic.at(row), overviewWidth);
            card->show();
        }
        highlight();
    }
    int cardHeight() const { return 3 * (fontMetrics().height() + 2) + 16; }
    void arrange() {
        if (current < 0 || current >= graph.entities.size()) return;
        if (viewUpdated) viewUpdated();
        if (view.overview) {
            arrangeOverview();
            drawNavigator();
            update();
            return;
        }
        mini.hide();
        for (auto* card : std::as_const(visibleRows)) {
            card->hide();
            spareCards << card;
        }
        visibleRows.clear();
        center->show();
        arrangeShelf();
        highlight();
        const int w = width() * 27 / 100, h = cardHeight(), mid = (height() - shelfHeight() + 36) / 2;
        const auto focus = QString::number(graph.entities.at(current).id);
        placeCard(center, "c/" + focus, QPointF(0, mid-anchor().y()), w);
        auto place = [&](const Side& side, int x) {
            side.prev->setVisible(side.total > pageSize);
            side.next->setVisible(side.total > pageSize);
            side.prev->setGeometry(x, 10, 28, 26);
            side.next->setGeometry(x + w - 28, 10, 28, 26);
            int y = mid - (side.visible * (h + 10) - 10) / 2;
            for (int i = 0; i < side.visible; ++i, y += h + 10) {
                auto* card = side.cards[i];
                card->show();
                const auto id = card->row < 0 ? -1 : graph.entities.at(card->row).id;
                const auto key = (&side == &left ? "i/" : "o/") + focus + "/" + QString::number(id) +
                                 "/" + QString::number(card->link.fieldRow);
                placeCard(card, key, QPointF(x+w/2, y+h/2) - anchor(), w);
            }
        };
        place(left, 16);
        place(right, width() - w - 16);
        update();
    }
    QPainterPath pathBetween(QPointF a, QPointF b, bool overviewWire = false) const {
        const double zoom = view.camera().zoom;
        const QPointF bend(std::clamp(std::abs(b.x() - a.x()) * .55, 24*zoom, 180*zoom), 0);
        QPainterPath path(a);
        const bool forward = b.x() >= a.x();
        if (overviewWire && (!forward || b.x()-a.x() > overviewWidth*zoom)) {
            // Route feedback and long jumps through the gaps between cards.
            // Branch near the receiver for forward links so shared paths split.
            const double gap = (cardHeight()*.5+10)*zoom;
            const auto base = forward ? b : a;
            const bool above = base.y()-gap >= 48 && (base.y()<(forward ? a : b).y() || base.y()+gap >= height()-2);
            double lane = base.y() + (above ? -gap : gap);
            const double exitX = std::max(a.x(),std::min(a.x()+30*zoom,width()-3.));
            const double entryX = std::min(b.x(),std::max(b.x()-24*zoom,3.));
            // Prefer a free horizontal lane for long links. Keep identical
            // geometry for painting and picking, and bound work on dense maps.
            if (overviewRects.size() <= 512 && zoom >= .25) {
                const double laneLeft = std::min(exitX,entryX), laneRight = std::max(exitX,entryX);
                auto cost = [&](double y) {
                    int score = y < 47 || y > height()-2 ? 2 : 0;
                    for (const auto& box : overviewRects) {
                        if (box.isEmpty() || box.right() < laneLeft || box.left() > laneRight) continue;
                        if (y >= box.top()-3 && y <= box.bottom()+3) score += 4;
                        for (const auto& stem : {QPointF(exitX,a.y()),QPointF(entryX,b.y())})
                            if (stem.x() >= box.left() && stem.x() <= box.right() &&
                                box.top() < std::max(y,stem.y()) && box.bottom() > std::min(y,stem.y())) ++score;
                    }
                    return score;
                };
                int best = cost(lane);
                for (int i = 1; best && i <= 7; i+=2)
                    for (int sign : {-1,1}) {
                        const auto candidate = base.y()+sign*gap*i;
                        const int score = cost(candidate);
                        if (score < best) { lane = candidate; best = score; }
                    }
            }
            path.lineTo(exitX,a.y());
            path.lineTo(exitX,lane);
            path.lineTo(entryX,lane);
            path.lineTo(entryX,b.y());
            path.lineTo(b);
        } else if (forward) {
            path.cubicTo(a + bend, b - bend, b);
        } else {
            const QPointF mid((a.x()+b.x())*.5, (a.y()+b.y())*.5);
            const auto turn = std::abs(a.y()-b.y()) < 100*zoom ? mid - QPointF(0, 75*zoom) : mid;
            path.cubicTo(a + bend,turn + bend,turn);
            path.cubicTo(turn - bend,b - bend,b);
        }
        return path;
    }
    QPainterPath cable(const Card* card, bool incoming) const {
        const auto from = (incoming ? card : center)->geometry();
        const auto to = (incoming ? center : card)->geometry();
        return pathBetween({qreal(from.right()), qreal(from.center().y())},
                           {to.left() - 7 * view.focus.zoom, qreal(to.center().y())});
    }
    template<class Visitor>
    void overviewWires(Visitor visit) const {
        const auto clip = QRectF(rect()).adjusted(-200,-200,200,200);
        auto line = [&](QPointF a, QPointF b, const Link* link, int from, int to) {
            if (!included(from) || !included(to)) return;
            if (folded.contains(from) && folded.value(from) == folded.value(to,-1)) return;
            if (!route.rows.isEmpty() && !route.accepts(from,to)) return;
            const auto role = !route.rows.isEmpty() ? Relation::Indirect :
                              link && pulsePair && pulsePair==link->pair ? Relation::Output : trace.wire(from,to);
            if (simplify && (role==Relation::Dim ||
                (role==Relation::None && graph.dense && from!=current && to!=current))) return;
            if (!clip.intersects(QRectF(a,b).normalized().adjusted(-1,-1,1,1))) return;
            visit(pathBetween(a,b,true), link, role);
        };
        auto port = [&](int row, bool output) {
            const auto box = portBox(row);
            return QPointF(output ? box.right() : box.left()-7*view.all.zoom, box.center().y());
        };
        for (auto it = graph.senders.cbegin(); it != graph.senders.cend(); ++it) {
            const auto targets = graph.owners.value(it.key());
            if (targets.isEmpty()) continue;
            if (it->size() * targets.size() > 256) {
                // A shared name can represent millions of pairs. Show a junction.
                const auto hub = (port(it->first().row,true) + port(targets.first(),false)) * .5;
                // Each half represents the entire opposite bank. Highlight only
                // branches that participate in an actual link with the current row.
                int receiver = targets.contains(current) ? current : targets.first();
                const auto& edges = it.value();
                const bool sends = std::any_of(edges.cbegin(),edges.cend(),[&](const Link& edge) { return edge.row==current; });
                int sender = sends ? current : edges.first().row;
                if (!route.rows.isEmpty()) {
                    // The default representatives may be outside a directed trace.
                    auto target = std::find_if(targets.cbegin(),targets.cend(),[&](int r) {
                        return route.rows.contains(r) && (route.previous.isEmpty() || route.previous.value(r,-1)>=0);
                    });
                    if (target == targets.cend()) continue;
                    receiver = *target;
                    auto source = std::find_if(edges.cbegin(),edges.cend(),[&](const Link& e) {
                        return route.accepts(e.row,receiver);
                    });
                    if (source == edges.cend()) continue;
                    sender = source->row;
                }
                for (const auto& edge : it.value()) line(port(edge.row,true), hub, &edge, edge.row, receiver);
                for (int target : targets) line(hub, port(target,false), nullptr, sender, target);
            } else {
                for (const auto& edge : it.value())
                    for (int target : targets) line(port(edge.row,true), port(target,false), &edge, edge.row, target);
            }
        }
    }
    const Link* atWire(QPoint point, QList<Link>* choices = nullptr) const {
        // Curves converge at the ports. Never act on an arbitrary first match.
        const Link* hit = nullptr;
        QSet<PairId> seen;
        auto collect = [&](const Link* link) {
            if (choices && !seen.contains(link->pair)) {
                choices->append(*link);
                seen.insert(link->pair);
            }
            hit = link;
        };
        QPainterPathStroker stroke;
        stroke.setWidth(12);
        if (view.overview) {
            if (view.all.zoom < .25 || point.y() < 46) return nullptr;

            overviewWires([&](const QPainterPath& path, const Link* link, Relation) {
                if (!link || !path.controlPointRect().adjusted(-6,-6,6,6).contains(point) ||
                    !stroke.createStroke(path).contains(point)) return;
                collect(link);
            });
            return hit;
        }
        for (const auto* side : {&left, &right})
            for (int i = 0; i < side->visible; ++i) {
                const auto* card = side->cards[i];
                const auto path = cable(card, side == &left);
                if (!path.controlPointRect().adjusted(-6, -6, 6, 6).contains(point) ||
                    !stroke.createStroke(path).contains(point)) continue;
                collect(&card->link);
            }
        return hit;
    }
    std::optional<Link> chooseWire(QPoint point, bool& found) {
        QList<Link> options;
        atWire(point,&options);
        found = !options.isEmpty();
        if (!found) return {};
        singleClick.stop();
        if (options.size() == 1) return options.first();
        QMenu menu(this);
        menu.setObjectName("graphWireChoice");
        menu.addSection(uiText("请选择连线"));
        for (int i = 0; i < options.size(); ++i) {
            const auto& edge = options.at(i);
            const auto& sender = graph.entities.at(edge.row);
            auto text = QString("#%1  ·  %2 → %3  ·  %4  [%5]").arg(sender.id)
                .arg(edge.key,edge.name,graph_tools::wireText(sender,edge)).arg(edge.fieldRow+1);
            menu.addAction(text.replace('&',"&&"))->setData(i);
        }
        if (auto* action = menu.exec(mapToGlobal(point))) return options.at(action->data().toInt());
        return {};
    }
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (graph.readOnly) return;
        const int group = foldedAt(event->pos());
        if (group >= 0) return toggleGroup(group);
        if (graph.external && view.overview && view.all.zoom < .25 && event->button()==Qt::LeftButton) {
            for (int row=0; row<overviewRects.size(); ++row)
                if (overviewRects.at(row).contains(event->pos())) return edit(row);
        }
        bool found{};
        if (event->button() == Qt::LeftButton)
            if (auto link = chooseWire(event->pos(),found)) changeWire(*link,false);
    }
    void contextMenuEvent(QContextMenuEvent* event) override {
        if (selection || graph.readOnly || foldedAt(event->pos()) >= 0) return;
        bool found{};
        const auto link = chooseWire(event->pos(),found);
        if (found && !link) return;
        singleClick.stop();
        QMenu menu(this);
        if (!link) {
            if (event->pos().y() <= 45 || childAt(event->pos())) return;
            auto* create = menu.addAction(uiText("创建实体…"));
            auto* paste = addPasteAction(menu);
            auto* save = addSaveAction(menu, !markedIds.isEmpty());
            auto* choice = menu.exec(event->globalPos());
            if (choice == create) createEntity(-1);
            else if (choice == paste) pasteEntities();
            else if (choice == save) saveEntities(markedIds);
            return;
        }
        menu.addAction(uiText("设置延迟…"));
        auto* detach = menu.addAction(uiText("断开连接"));
        auto* choice = menu.exec(event->globalPos());
        if (choice) changeWire(*link, choice == detach);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (selection) {
            if (event->buttons() & Qt::LeftButton) previewSelection(event->pos());
            else finishSelection(true);
            return;
        }
        if (panEvent(event)) return;
        const auto* link = atWire(event->pos());
        const PairId pair = link ? link->pair : 0;
        if (pair != hoveredPair) {
            hoveredPair = pair;
            setCursor(pair ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
    }
    void leaveEvent(QEvent*) override {
        hoveredPair = 0;
        unsetCursor();
        update();
    }
    void resizeEvent(QResizeEvent*) override {
        if (fitOnResize && view.overview) {
            if (view.positions.isEmpty()) automatic.clear();
            fit();
        } else arrange();
    }
    void drawKitHeader(QPainter& p, const QString& title) const {
        std::array<int,3> counts{};
        for (int row=0; row<graph.entities.size(); ++row)
            if (included(row)) ++counts[graph.entities.at(row).module];
        const QStringList labels{uiText("输入与触发"),uiText("控制逻辑"),uiText("显示与执行")};
        p.setPen(QColor("#eaf4ff"));
        p.drawText(14,0,170,45,Qt::AlignVCenter,title);
        const int w = (width()-186)/3;
        for (int i=0; i<3; ++i) {
            const int x = 186+i*w;
            p.fillRect(x,18,9,9,moduleColors[i]);
            p.setPen(moduleColors[i]);
            p.drawText(x+16,0,w-20,45,Qt::AlignVCenter,
                       fontMetrics().elidedText(labels[i]+"  "+QString::number(counts[i]),Qt::ElideRight,w-20));
        }
    }
    void drawMiniatures(QPainter& p) const {
        auto f = font();
        f.setPixelSize(std::clamp(qRound(cardHeight()*view.all.zoom)-2,9,12));
        p.setFont(f);
        for (int row=0; row<overviewRects.size(); ++row) {
            const auto& box = overviewRects.at(row);
            if (!rect().intersects(box)) continue;
            const auto& node = graph.entities.at(row);
            const bool marked = markedIds.contains(node.id);
            const auto role = displayRole(row);
            const bool dim = role==Relation::Dim && !marked;
            if (!graph.external && !trace.active() && route.rows.isEmpty() && pulseRow<0) {
                p.fillRect(box,marked ? mint : row==current ? blue : QColor("#365978"));
                continue;
            }
            const auto color = role != Relation::None ? relationColor(role) : moduleColors[node.module];
            p.fillRect(box,dim ? QColor("#22384c") : marked ? mint : trace.active() || row==current ? color : color.darker(300));
            if (!dim) p.fillRect(box.left(),box.top(),std::min(3,box.width()),box.height(),marked ? Qt::white : color);
            if (box.height() < 10) continue;
            p.setPen(dim ? QColor("#8095a9") : marked || trace.active() || row==current ? QColor("#101b28") : QColor("#f2f8ff"));
            const auto id = QString::number(node.id);
            if (p.fontMetrics().horizontalAdvance(id)+4 <= box.width())
                p.drawText(box,Qt::AlignCenter,id);
        }
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor("#101b28"));
        p.setPen(QColor("#243447"));
        auto spacing = grid * view.camera().zoom;
        while (spacing < 10) spacing *= 2;
        const auto origin = screenAt({});
        for (double y = 46 + std::fmod(origin.y()-46,spacing); y < height(); y += spacing) {
            if (y < 46) continue;
            for (double x = std::fmod(origin.x(),spacing); x < width(); x += spacing) p.drawPoint(QPointF(x,y));
        }
        p.drawLine(0, 45, width(), 45);
        if (view.overview) {
            p.setPen(mint);
            const auto title = (linkedOnly ? uiText("关联实体 · %1") : uiText("全部实体 · %1")).arg(overviewCount());
            if (!overviewCount()) {
                p.drawText(0,0,width(),45,Qt::AlignCenter,title);
                p.drawText(rect(),Qt::AlignCenter,uiText("没有相互连接的实体。取消勾选「仅看关联」可查看全部。"));
            } else if (!route.rows.isEmpty()) {
                p.drawText(0,0,width(),45,Qt::AlignCenter,uiText("已高亮 %1 个实体").arg(route.rows.size()));
            } else if (trace.active()) {
                const Relation roles[]{Relation::Current,Relation::Input,Relation::Output,Relation::Both,Relation::Indirect};
                const int columns = trace.chain ? 5 : 4;
                const int w = width()/columns;
                for (int i=0;i<columns;++i) {
                    auto caption = relationLabel(roles[i]);
                    if (i==0) caption += "  #"+QString::number(trace.id);
                    if (i==1) caption += "  "+QString::number(trace.inputs.size());
                    if (i==2) caption += "  "+QString::number(trace.outputs.size());
                    p.setPen(relationColor(roles[i]));
                    p.drawText(i*w,0,w,45,Qt::AlignCenter,fontMetrics().elidedText(caption,Qt::ElideRight,w-6));
                }
            } else if (graph.external) drawKitHeader(p,title);
            else p.drawText(0,0,width(),45,Qt::AlignCenter,title);
            p.save();
            p.setClipRect(rect().adjusted(0,46,0,0));
            drawGroups(p);
            struct Caption { QPainterPath path; QColor color; QString text; int copies{1}; };
            QList<Caption> captions;
            QList<QPointF> particles;
            auto drawWire = [&](const QPainterPath& path, const Link* edge, Relation role) {
                const bool hot = edge && hoveredPair && edge->pair == hoveredPair;
                const auto tone = relationColor(role);
                const auto color = tone.isValid() ? tone : role==Relation::Dim && !hot ? QColor("#2c4256") :
                                   edge && edge->row == current ? gold : blue;
                const double weight = tone.isValid() ? std::clamp(view.all.zoom*3.,1.7,4.) :
                                                       std::clamp(view.all.zoom*1.8,.5,2.5);
                QPen pen(color,hot ? 4.5 : weight);
                if (edge && edge->master) pen.setStyle(Qt::DashLine);
                if (edge && graph_tools::kills(*edge)) {
                    pen.setStyle(Qt::DashDotLine);
                    pen.setColor(QColor("#f28b92"));
                }
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                p.drawPath(path);
                if (edge && pulsePair && edge->pair == pulsePair)
                    particles.append(path.pointAtPercent(progress));
                if (edge && wireLabels && view.all.zoom >= .65 &&
                    (hot || role==Relation::Input || role==Relation::Output || role==Relation::Both ||
                     (!graph.dense && role==Relation::None))) {
                    const auto text = graph_tools::wireText(graph.entities.at(edge->row),*edge);
                    auto it = std::find_if(captions.begin(),captions.end(),
                        [&](const auto& caption){ return caption.path == path; });
                    if (it != captions.end()) {
                        if (++it->copies == 2) it->text += " / " + text;
                    } else if (captions.size()<80) captions.append({path,pen.color(),text});
                }
                if (view.all.zoom >= .25) {
                    const auto tip = path.currentPosition() + QPointF(7,0)*view.all.zoom;
                    p.setBrush(pen.color());
                    p.setPen(Qt::NoPen);
                    p.drawPolygon(QPolygonF{tip, tip-QPointF(10,5)*view.all.zoom, tip-QPointF(10,-5)*view.all.zoom});
                }
            };
            // Draw direct links last so they remain legible at dense crossings.
            struct Stroke { QPainterPath path; const Link* edge; Relation role; };
            QList<Stroke> direct;
            overviewWires([&](const QPainterPath& path, const Link* edge, Relation role) {
                if (role==Relation::Input || role==Relation::Output || role==Relation::Both)
                    direct.append({path,edge,role});
                else drawWire(path,edge,role);
            });
            for (const auto& stroke : std::as_const(direct)) drawWire(stroke.path,stroke.edge,stroke.role);
            // Paint captions last so another connection cannot cross the text.
            QList<QRect> placed;
            auto small = font();
            small.setPixelSize(12);
            p.setFont(small);
            const auto metrics = p.fontMetrics();
            for (const auto& caption : std::as_const(captions)) {
                const auto text = caption.copies>2 ? QString::number(caption.copies) + " ×" :
                    metrics.elidedText(caption.text,Qt::ElideRight,78);
                QRect label(0,0,metrics.horizontalAdvance(text)+8,metrics.height()+3);
                for (double t : {.5,.4,.6}) {
                    label.moveCenter(caption.path.pointAtPercent(t).toPoint());
                    auto touches = [&](const QRect& box){ return label.intersects(box); };
                    if (!rect().contains(label) || std::any_of(placed.cbegin(),placed.cend(),touches) ||
                        std::any_of(overviewRects.cbegin(),overviewRects.cend(),touches)) continue;
                    placed.append(label);
                    p.setPen(caption.color);
                    p.setBrush(QColor("#122333"));
                    p.drawRoundedRect(label,4,4);
                    p.drawText(label,Qt::AlignCenter,text);
                    break;
                }
            }
            p.setBrush(mint);
            p.setPen(Qt::NoPen);
            for (const auto& point : std::as_const(particles)) p.drawEllipse(point,5.,5.);
            if (view.all.zoom < .25) drawMiniatures(p);
            p.restore();
        } else drawFocus(p);
        if (dragging) {
            const auto* hovered = destination(cursorPoint);
            const auto color = !hovered ? gold : compatible(dragging->row, hovered->row) ? mint : red;
            p.setPen(QPen(color, 3, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawPath(pathBetween(dragging->pos() + dragging->port(true), cursorPoint));
            if (hovered) p.drawRoundedRect(hovered->geometry().adjusted(-3,-3,3,3), 11, 11);
        }
    }
    void drawFocus(QPainter& p) {
        p.setPen(mint);
        p.drawText(0, 0, width(), 45, Qt::AlignCenter, uiText("当前实体"));
        auto draw = [&](const Side& side, bool incoming) {
            const QColor color = incoming ? blue : gold;
            const int x = side.prev->x(), w = width() * 27 / 100;
            const auto range = side.total <= pageSize ? QString::number(side.total)
                : QString("%1–%2 / %3").arg(side.start + 1).arg(side.start + side.visible).arg(side.total);
            p.setPen(color);
            const auto caption = (incoming ? uiText("引用它的实体") : uiText("它引用的目标")) + "   " + range;
            p.drawText(x + 29, 0, w - 58, 45, Qt::AlignCenter,
                       fontMetrics().horizontalAdvance(caption) <= w - 58 ? caption : range);
            if (!side.visible && view.focus == Camera{} && view.positions.isEmpty()) {
                p.setPen(QColor("#9aafc4"));
                p.drawText(x, center->y(), w, center->height(), Qt::AlignCenter, uiText("无关联"));
            }
            p.save();
            p.setClipRect(rect().adjusted(0,46,0,0));
            for (int i = 0; i < side.visible; ++i) {
                const auto* card = side.cards[i];
                const auto path = cable(card, incoming);
                const QPointF b = path.currentPosition() + QPointF(7, 0)*view.focus.zoom;
                p.setPen(QPen(card->accent, card->link.pair == hoveredPair ? 4. : trace.active() && card->row>=0 ? 3. : 1.8,
                              card->row < 0 ? Qt::DashLine : Qt::SolidLine));
                p.setBrush(Qt::NoBrush);
                p.drawPath(path);
                p.setPen(Qt::NoPen);
                p.setBrush(card->accent);
                p.drawPolygon(QPolygonF{b, b - QPointF(10, 5)*view.focus.zoom, b - QPointF(10, -5)*view.focus.zoom});
            }
            p.restore();
        };
        draw(left, true);
        draw(right, false);
        if (shelf.visible && view.focus == Camera{} && view.positions.isEmpty()) {
            p.setPen(QColor("#405265"));
            p.drawLine(0, height() - shelfHeight(), width(), height() - shelfHeight());
        }
    }

  public:
    std::function<void(const Layout&)> layoutChanged;
    std::function<void()> viewUpdated;
    const Layout& layoutState() const { return view; }
    bool interacting() const { return pressed || dragging || panning || selection.has_value(); }
    void showMap(bool enabled) { navigator = enabled; arrange(); }
    void showLabels(bool enabled) { wireLabels = enabled; update(); }
    void setRoute(graph_tools::Route next) {
        route = std::move(next);
        highlight();
        update();
    }
    void animate(int row, PairId pair, double phase) {
        const bool changed = pulseRow != row;
        pulseRow = row;
        pulsePair = pair;
        progress = phase;
        if (changed) highlight();
        update();
    }
    std::function<void()> groupsChanged;
    void changeGroups(Layout old) {
        if (old == view) return;
        markedIds.clear();
        layoutChanged(old);
        arrange();
        groupsChanged();
    }
    void toggleGroup(int index) {
        if (index < 0 || index >= view.groups.size()) return;
        const auto old = view;
        view.groups[index].folded = !view.groups.at(index).folded;
        changeGroups(old);
    }
    void removeGroup(int index) {
        if (index < 0 || index >= view.groups.size()) return;
        const auto old = view;
        view.groups.removeAt(index);
        changeGroups(old);
    }
    void saveGroup(int index, graph_layout::Group item) {
        auto old = view;
        if (index >= 0 && index < view.groups.size()) {
            item.ids = view.groups.at(index).ids;
            item.folded = view.groups.at(index).folded;
            view.groups[index] = item;
        } else {
            const auto selected = copyIds();
            for (auto& group : view.groups)
                group.ids.removeIf([&](int id){ return selected.contains(id); });
            view.groups.removeIf([](const auto& group){ return group.ids.isEmpty(); });
            item.ids = selected.values();
            std::sort(item.ids.begin(),item.ids.end());
            view.groups.append(item);
        }
        changeGroups(old);
    }
    void lockSelection(bool enabled) {
        auto old = view;
        for (int id : copyIds()) {
            const int row = graph.rowOf(id);
            if (row < 0 || !included(row)) continue;
            if (enabled) {
                view.positions[allKey(row)] = allCenter(row);
                view.locked.insert(id);
            } else view.locked.remove(id);
        }
        if (old != view) layoutChanged(old);
        status(uiText("锁定位置") + " · " + QString::number(view.locked.size()));
    }
    void setSnap(bool enabled) { snap = enabled; }
    bool filtering() const { return view.overview && linkedOnly; }
    void filterOverview(bool enabled) {
        linkedOnly = enabled;
        trace.id = -1;
        hoveredPair = 0;
        automatic.clear();
    }
    void setSimplify(bool enabled) {
        simplify = enabled;
        hoveredPair = 0;
        unsetCursor();
        update();
    }
    void resetKit(graph_layout::Preferences prefs) {
        singleClick.stop();
        trace.id = -1;
        markedIds.clear();
        shelf.start = 0;
        prefs.layout.overview = true;
        restore(prefs);
        // The board gets its real viewport size only after the dialog lays out its tabs.
        fitOnResize = true;
    }
    void restore(const graph_layout::Preferences& prefs) {
        view = prefs.layout;
        snap = prefs.snap;
        pinnedIds = prefs.pins;
    }
    graph_layout::Preferences preferences() const {
        return {view, pinnedIds, graph.entities.at(current).id, snap};
    }
    graph_layout::Preferences kitPreferences() const {
        auto prefs = preferences();
        auto& positions = prefs.layout.positions;
        if (view.overview) {
            for (int row=0; row<automatic.size(); ++row)
                if (included(row)) positions[allKey(row)] = allCenter(row);
        } else {
            for (auto* card : cards) {
                if (card->isHidden() || card->row<0 || card->slotKey.isEmpty()) continue;
                positions[card->slotKey] = card->logicalCenter;
                const auto key = allKey(card->row);
                if (!positions.contains(key)) positions[key] = card->logicalCenter;
            }
        }
        return prefs;
    }
    std::function<void(bool)> selectionChanged;
    std::function<void(QSet<int>)> saveEntities;
    void saveSelection() {
        if (interacting() || (!graph.readOnly && markedIds.isEmpty())) return;
        singleClick.stop();
        saveEntities(copyIds());
    }
    void restoreLayout(const Layout& previous) {
        singleClick.stop();
        fitOnResize = false;
        view = previous;
        arrange();
        if (groupsChanged) groupsChanged();
    }
    void fit() {
        singleClick.stop();
        QRectF area;
        auto include = [&](QPointF c, double w) {
            area |= QRectF(c.x()-w/2, c.y()-cardHeight()*.5, w, cardHeight());
        };
        if (view.overview) {
            if (automatic.size() != graph.entities.size()) buildOverview();
            overviewRects.resize(automatic.size());
            arrangeGroups();
            for (int i = 0; i < automatic.size(); ++i)
                if (included(i) && (!folded.contains(i) || folded.value(i)==i)) include(allCenter(i), overviewWidth);
        } else {
            for (const auto* card : cards)
                if (!card->isHidden()) include(card->logicalCenter, width()*27/100);
        }
        if (area.isEmpty()) {
            view.camera() = {};
            arrange();
            return;
        }
        fitOnResize = (graph.external || graph.readOnly) && view.overview;
        auto& camera = view.camera();
        const double factor = std::min((width()-48.)/area.width(), (height()-85.)/area.height());
        camera.zoom = std::clamp(factor, .0001, 1.);
        camera.pan = -area.center() * camera.zoom;
        arrange();
    }
    void toggleOverview() {
        singleClick.stop();
        view.overview = !view.overview;
        if (view.overview) fit();
        else arrange();
        setFocus();
    }
    void autoArrange() {
        const auto old = view;
        view.positions.removeIf([&](QMap<QString,QPointF>::iterator it) {
            if (view.overview && view.locked.contains(it.key().section('/',1,1).toInt())) return false;
            return it.key().startsWith("a/") == view.overview;
        });
        view.camera() = {};
        if (view.overview) {
            automatic.clear();
            fit();
        }
        else arrange();
        if (view != old) layoutChanged(old);
    }
    void zoom(double factor) { zoomAt(anchor(), factor); }
    void panBy(int pixels) {
        if (interacting()) return;
        fitOnResize = false;
        singleClick.stop();
        view.camera().pan.rx() += pixels;
        arrange();
    }
    void revealCurrent() {
        if (!view.overview || current < 0 || current >= automatic.size() || !included(current)) return;
        if (folded.contains(current)) {
            for (auto& group : view.groups)
                if (group.ids.contains(graph.entities.at(current).id)) group.folded = false;
            arrange();
            if (groupsChanged) groupsChanged();
        }
        if (view.all.zoom < .25 || !rect().adjusted(0,46,0,0).contains(overviewRects[current])) {
            fitOnResize = false;
            view.all = {1., -allCenter(current)};
            arrange();
        }
    }
    bool hasCopy{};
    QSet<int> copyIds() const {
        return markedIds.isEmpty() ? QSet<int>{graph.entities.at(current).id} : markedIds;
    }
    std::function<void(QSet<int>, bool)> copyEntities;
    std::function<void()> pasteEntities;
    std::function<void(int)> follow, pick, edit, locateRow, createEntity;
    void traceCurrent() { trace.id = graph.entities.at(current).id; }
    void traceChain(bool enabled) {
        trace.chain = enabled;
        traceCurrent();
        trace.resolve(graph,current);
        highlight();
        update();
    }
    std::function<void(QSet<int>)> eraseEntities;
    std::function<void(int, int)> wire;
    std::function<bool(int, int)> compatible;
    std::function<void(Link, bool)> changeWire;
    std::function<void(QString)> status;
    void selectCopies(const QList<int>& rows) {
        markedIds.clear();
        for (int row : rows) markedIds.insert(graph.entities.at(row).id);
        pin(rows);
        selectionHint();
    }
    void pin(const QList<int>& rows) {
        singleClick.stop();
        QList<int> ids;
        for (int row : rows) ids << graph.entities.at(row).id;
        QSet<int> selected(ids.begin(), ids.end());
        pinnedIds.removeIf([&](int id) { return selected.contains(id); });
        pinnedIds = ids + pinnedIds;
        shelf.start = 0;
        arrange();
    }
    Board(const Graph& data, int availableHeight) : graph(data), center(new Card(this)) {
        setObjectName("graphBoard");
        mini.setObjectName("graphMiniMap");
        mini.hide();
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        cards << center;
        auto cardFont = font();
        cardFont.setPixelSize(fontMetrics().height());
        setFont(cardFont);
        singleClick.setSingleShot(true);
        singleClick.setTimerType(Qt::PreciseTimer);
        connect(&singleClick, &QTimer::timeout, this, [this] { follow(pendingRow); });
        center->setObjectName("graphCenter");
        center->installEventFilter(this);
        connect(center, &QAbstractButton::clicked, this, [this] { edit(current); });
        pageSize = std::clamp((availableHeight - 330) / (cardHeight() + 10), 1, capacity);
        setMinimumSize(670, 79 + cardHeight() + pageSize * (cardHeight() + 10));
        for (auto* side : {&left, &right, &shelf}) {
            const QString prefix = side == &left ? "graphIn" : side == &right ? "graphOut" : "graphPin";
            const int count = side == &shelf ? perShelf : capacity;
            for (int i = 0; i < count; ++i) {
                auto* card = new Card(this);
                side->cards[i] = card;
                cards << card;
                card->setObjectName(prefix);
                card->installEventFilter(this);
                connect(card, &QAbstractButton::clicked, this, [this, card] { follow(card->row); });
            }
            auto arrow = [&](int direction) {
                auto* button = new QToolButton(this);
                button->setObjectName(prefix + (direction < 0 ? "Prev" : "Next"));
                button->setArrowType(direction < 0 ? Qt::LeftArrow : Qt::RightArrow);
                button->setToolTip(direction < 0 ? uiText("上一页") : uiText("下一页"));
                connect(button, &QToolButton::clicked, this, [this, side, direction] {
                    singleClick.stop();
                    side->start += direction * (side == &shelf ? perShelf : pageSize);
                    if (side != &shelf) populate(*side, side == &left);
                    arrange();
                });
                return button;
            };
            side->prev = arrow(-1);
            side->next = arrow(1);
        }
    }
    void showRow(int row, bool keepPage = false) {
        singleClick.stop();
        stopDrag();
        hoveredPair = 0;
        current = row;
        if (trace.active() && graph.rowOf(trace.id)<0) trace.id = -1;
        trace.resolve(graph,row);
        automatic.clear();
        for (auto* item : std::as_const(visibleRows)) item->row = -1;
        markedIds.removeIf([&](int id) {
            const auto index = graph.rowOf(id);
            return index < 0 || (filtering() && !included(index));
        });
        if (!markedIds.isEmpty()) selectionHint();
        const auto& node = graph.entities[row];
        center->describe(row, node.title(), node.names.isEmpty() ? uiText("（未命名）") : node.type,
                         "#" + QString::number(node.id) + (node.origin.isEmpty() ? QString() : "   (" + node.origin + ")"),
                         mint);
        if (!keepPage) left.start = right.start = 0;
        populate(left, true);
        populate(right, false);
        arrange();
    }
    void revealOutput(const QString& name) {
        if (view.overview) { revealCurrent(); return; }
        qint64 offset = 0;
        for (const auto& link : graph.entities.at(current).outgoing) {
            if (link.name == name && (link.timed || link.key == "target")) {
                right.start = offset / pageSize * pageSize;
                populate(right, false);
                arrange();
                return;
            }
            offset += link.dynamic() ? 1 : std::max<qsizetype>(1, graph.owners.value(link.name).size());
        }
    }
};
} // namespace

namespace {
// Both hosts use the same graph controls and edit commands. Only the MAP
// window has an editor, persistent view settings and a map clipboard.
class GraphMatches final : public QSortFilterProxyModel {
    const Graph& graph;
    bool linkedOnly{};
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override {
        return (!linkedOnly || graph.linked.value(row)) && QSortFilterProxyModel::filterAcceptsRow(row,parent);
    }
  public:
    explicit GraphMatches(const Graph& data) : graph(data) {}
    void setLinkedOnly(bool enabled) {
        if (linkedOnly == enabled) return;
        linkedOnly = enabled;
        invalidateFilter();
    }
    int indexOf(int row) const { return mapFromSource(sourceModel()->index(row,0)).row(); }
};

struct GraphSession {
    QDialog& dialog;
    QWidget& page;
    const FgdCatalog& catalog;
    const ShapeLibrary& library;
    std::shared_ptr<const GraphCopy>& graphClipboard;
    std::function<MapDraft*()> activeDocument;
    std::function<bool(int)> editProperties;
    std::function<void()> notifyChange;
    MapEditor* editor{};
    QSettings* settings{};
    KitGraph* kit{};
    int exec();
};

int GraphSession::exec() {
    const auto* draft = activeDocument();
    if (!draft) return QDialog::Rejected;
    auto source = draft->documentId();
    auto version = draft->revision();
    Graph graph(*draft, catalog, kit ? &kit->external : nullptr);
    auto selected = [&] { return editor ? editor->selectedEntity() : -1; };
    int current = graph.initial(selected());
    if (current < 0) return QDialog::Rejected;
    const auto layoutKey = settings ? graph_layout::key(*draft) : QString();
    auto savedLayout = settings ? graph_layout::decode(settings->value(layoutKey).toByteArray(), *draft)
                                : graph_layout::Preferences{};
    if (editor && savedLayout.focus < 0 && (selected() < 0 || selected() == draft->entityIdAt(0)))
        savedLayout.layout.overview = true;
    if (savedLayout.focus >= 0 && (selected() < 0 || selected() == savedLayout.mapSelection))
        current = graph.rowOf(savedLayout.focus);

    const auto available = dialog.screen()->availableGeometry().size() - QSize(24, 64);
    QVBoxLayout layout(&page);
    if (kit) layout.setContentsMargins(5,5,5,5);
    QHBoxLayout tools;
    QPushButton back(uiText("返回上一个实体"));
    back.setObjectName("graphBack");
    QLineEdit search;
    search.setObjectName("graphSearch");
    search.setClearButtonEnabled(true);
    search.setPlaceholderText(uiText("搜索类名、名称或编号"));
    QComboBox matches;
    matches.setObjectName("graphMatches");
    matches.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    matches.setMinimumContentsLength(12);
    QPushButton add(uiText("加入画布…"));
    add.setObjectName("graphAdd");
    QPushButton makeEntity(uiText("创建实体…"));
    makeEntity.setObjectName("graphCreate");
    QPushButton locate(kit ? uiText("在 3D 预览中定位") : uiText("在地图中定位"));
    locate.setObjectName("graphLocate");
    tools.addWidget(&back);
    tools.addWidget(&search, 2);
    tools.addWidget(&matches, 3);
    tools.addWidget(&add);
    tools.addWidget(&makeEntity);
    tools.addWidget(&locate);
    layout.addLayout(&tools);
    Board board(graph, kit ? std::min(585, available.height() - 150) : available.height());
    board.restore(savedLayout);
    QHBoxLayout viewTools;
    QPushButton all(uiText("关联总览"));
    all.setObjectName("graphOverview");
    all.setMinimumWidth(all.fontMetrics().horizontalAdvance(uiText("聚焦当前实体")) + 24);
    all.setCheckable(true);
    QPushButton arrangeCards(uiText("自动排列"));
    arrangeCards.setObjectName("graphArrange");
    QPushButton fitCards(uiText("适应窗口"));
    fitCards.setObjectName("graphFit");
    QCheckBox snap(uiText("网格吸附"));
    snap.setObjectName("graphSnap");
    snap.setChecked(savedLayout.snap);
    QCheckBox linked(uiText("仅看关联"));
    linked.setObjectName("graphLinkedOnly");
    linked.setChecked(true);
    QCheckBox chain(uiText("整条关联链"));
    chain.setObjectName("graphTraceChain");
    chain.setToolTip(uiText("同时高亮间接关联的实体和连线"));
    QCheckBox simplify(uiText("简化连线"));
    simplify.setObjectName("graphSimplify");
    simplify.setChecked(true);
    simplify.setToolTip(uiText("单击实体后只显示相关连线。连线密集时默认只显示当前实体的连线。"));
    QLabel hint(uiText("空白处拖动框选 · Shift 追加 · Ctrl 反选 · 中键平移 · 滚轮缩放"));
    hint.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    hint.setToolTip(hint.text());
    if (kit) {
        hint.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        const auto navigation = uiText("中键平移 · 滚轮缩放 · Shift+滚轮横移");
        hint.setToolTip(hint.text() + "\n" + navigation);
        hint.setText(navigation.section(" · ",0,1));
    }
    if (page.palette().color(QPalette::Window).lightness() < 140) hint.setStyleSheet("color: #91a9bd;");
    QPushButton smaller("−"), larger("+");
    smaller.setObjectName("graphZoomOut");
    larger.setObjectName("graphZoomIn");
    QLabel percent;
    percent.setObjectName("graphZoom");
    percent.setAlignment(Qt::AlignCenter);
    percent.setMinimumWidth(48);
    for (auto* button : {&all, &arrangeCards, &fitCards, &smaller, &larger}) button->setAutoDefault(false);
    for (auto* button : {&smaller, &larger}) button->setFixedWidth(30);
    viewTools.addWidget(&all);
    viewTools.addWidget(&arrangeCards);
    viewTools.addWidget(&fitCards);
    viewTools.addSpacing(8);
    viewTools.addWidget(&snap);
    viewTools.addWidget(&linked);
    viewTools.addWidget(&simplify);
    viewTools.addWidget(&chain);
    QPushButton inspectButton(uiText("检查与模拟"));
    inspectButton.setObjectName("graphInspect");
    inspectButton.setCheckable(true);
    inspectButton.setAutoDefault(false);
    inspectButton.setToolTip(uiText("检查全图、模拟触发、追踪路径和整理分组"));
    viewTools.addWidget(&inspectButton);
    viewTools.addStretch();
    viewTools.addWidget(&hint, 10);
    viewTools.addStretch();
    if (kit) {
        for (int direction : {-1, 1}) {
            auto* pan = new QToolButton(&page);
            pan->setObjectName(direction < 0 ? "graphPanLeft" : "graphPanRight");
            pan->setArrowType(direction < 0 ? Qt::LeftArrow : Qt::RightArrow);
            pan->setToolTip(direction < 0 ? uiText("向左查看") : uiText("向右查看"));
            pan->setAccessibleName(pan->toolTip());
            pan->setAutoRepeat(true);
            pan->setFixedWidth(30);
            viewTools.addWidget(pan);
            QObject::connect(pan, &QToolButton::clicked, &board, [&,direction] {
                board.panBy(-direction * board.width() / 6);
            });
        }
    }
    viewTools.addWidget(&smaller);
    viewTools.addWidget(&percent);
    viewTools.addWidget(&larger);
    layout.addLayout(&viewTools);
    board.viewUpdated = [&] {
        const auto& state = board.layoutState();
        chain.setVisible(state.overview);
        linked.setVisible(state.overview);
        locate.setEnabled(!board.filtering() || graph.linkedCount>0);
        simplify.setVisible(state.overview);
        add.setVisible(!state.overview);
        const double value = 100*state.camera().zoom;
        percent.setText(QString::number(value, 'f', value < 1. ? 2 : 0) + "%");
        all.setChecked(state.overview);
        all.setText(state.overview ? uiText("聚焦当前实体") : uiText("关联总览"));
    };
    QObject::connect(&snap, &QCheckBox::toggled, &board, &Board::setSnap);
    QObject::connect(&simplify, &QCheckBox::toggled, &board, &Board::setSimplify);
    QObject::connect(&chain, &QCheckBox::toggled, &board, &Board::traceChain);
    QObject::connect(&fitCards, &QPushButton::clicked, &board, &Board::fit);
    QObject::connect(&arrangeCards, &QPushButton::clicked, &board, &Board::autoArrange);
    QObject::connect(&smaller, &QPushButton::clicked, &board, [&] { board.zoom(1/1.15); });
    QObject::connect(&larger, &QPushButton::clicked, &board, [&] { board.zoom(1.15); });
    QHBoxLayout workspace;
    graph_tools::Panel<Graph,Board> panel(graph,board);
    workspace.addWidget(&board,1);
    workspace.addWidget(&panel);
    layout.addLayout(&workspace,1);
    QHBoxLayout footer;
    const auto instructions = uiText("从金点拖到蓝点连接，拖到空白处创建并连接。双击改属性或延迟，右键连线可断开。")
                            + "\n" + uiText("Ctrl+单击多选，Ctrl+C 复制，Ctrl+V 粘贴，Ctrl+D 创建副本。");
    QLabel explanation(instructions);
    explanation.setMinimumHeight(2 * explanation.fontMetrics().lineSpacing());
    explanation.setObjectName("graphStatus");
    explanation.setTextFormat(Qt::PlainText);
    board.status = [&](const QString& text) { explanation.setText(text.isEmpty() ? instructions : text); };
    explanation.setWordWrap(true);
    footer.addWidget(&explanation, 1);
    QPushButton saveKit(uiText("保存到实体仓库…"));
    saveKit.setObjectName("graphSaveKit");
    saveKit.setToolTip(saveKit.text()+"  Ctrl+Shift+S");
    saveKit.setShortcut(QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_S));
    saveKit.setAutoDefault(false);
    saveKit.setEnabled(false);
    footer.addWidget(&saveKit);
    board.selectionChanged = [&](bool enabled) { saveKit.setEnabled(enabled); };
    QObject::connect(&saveKit,&QPushButton::clicked,&board,&Board::saveSelection);
    QPushButton undoEdit(uiText("撤销") + " (Ctrl+Z)");
    undoEdit.setObjectName("graphUndo");
    undoEdit.setShortcut(QKeySequence::Undo);
    undoEdit.setEnabled(false);
    footer.addWidget(&undoEdit);
    QPushButton redoEdit(uiText("重做") + " (Ctrl+Y)");
    redoEdit.setObjectName("graphRedo");
    redoEdit.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y));
    redoEdit.setEnabled(false);
    footer.addWidget(&redoEdit);
    QPushButton close(uiText("关闭"));
    if (!kit) footer.addWidget(&close);
    layout.addLayout(&footer);
    for (auto* button : {&back, &add, &makeEntity, &locate, &undoEdit, &redoEdit, &close}) button->setAutoDefault(false);

    QList<int> visited;
    QStringListModel model;
    auto updateLabels = [&] {
        QStringList labels;
        QList<KitNode> nodes;
        for (const auto& node : graph.entities) {
            labels << node.label();
            if (!kit || node.type == "worldspawn") continue;
            KitNode item{node.id, node.type, node.label(), node.names, {}};
            for (const auto& link : node.outgoing)
                if (!link.dynamic()) item.targets << link.name;
            nodes << item;
        }
        model.setStringList(labels);
        if (kit) kit->summarize(nodes);
    };
    updateLabels();
    GraphMatches filtered(graph);
    filtered.setSourceModel(&model);
    filtered.setFilterCaseSensitivity(Qt::CaseInsensitive);
    matches.setModel(&filtered);
    matches.setPlaceholderText(uiText("未找到"));
    QObject::connect(&search, &QLineEdit::textChanged, &dialog, [&] {
        const auto query = search.text().trimmed();
        filtered.setFilterFixedString(query);
        matches.setEnabled(matches.count() > 0);
        if (query.isEmpty()) matches.setCurrentIndex(filtered.indexOf(current));
        else if (matches.count()) matches.setCurrentIndex(0);
    });
    QObject::connect(&add, &QPushButton::clicked, &dialog, [&] {
        QDialog picker(&dialog);
        picker.setWindowTitle(add.text());
        picker.resize(460, 380);
        QVBoxLayout layoutPick(&picker);
        QLineEdit query;
        query.setObjectName("graphPickSearch");
        query.setPlaceholderText(search.placeholderText());
        layoutPick.addWidget(&query);
        QListView list;
        list.setObjectName("graphPickList");
        list.setEditTriggers(QAbstractItemView::NoEditTriggers);
        list.setSelectionMode(QAbstractItemView::ExtendedSelection);
        QSortFilterProxyModel choices;
        choices.setSourceModel(&model);
        choices.setFilterCaseSensitivity(Qt::CaseInsensitive);
        list.setModel(&choices);
        layoutPick.addWidget(&list);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        layoutPick.addWidget(&buttons);
        auto filter = [&] {
            choices.setFilterFixedString(query.text().trimmed());
            list.setCurrentIndex(choices.index(0, 0));
            buttons.button(QDialogButtonBox::Ok)->setEnabled(choices.rowCount() > 0);
        };
        QObject::connect(&query, &QLineEdit::textChanged, &picker, filter);
        QObject::connect(&list, &QListView::doubleClicked, &picker, &QDialog::accept);
        QObject::connect(&buttons, &QDialogButtonBox::accepted, &picker, &QDialog::accept);
        QObject::connect(&buttons, &QDialogButtonBox::rejected, &picker, &QDialog::reject);
        query.setText(search.text());
        filter();
        if (picker.exec() != QDialog::Accepted) return;
        QList<int> rows;
        for (const auto& index : list.selectionModel()->selectedIndexes())
            rows << choices.mapToSource(index).row();
        board.pin(rows);
        board.status(instructions);
    });
    auto show = [&](int row, bool keepPage = false) {
        board.status(instructions);
        if (board.filtering() && graph.linkedCount && !graph.linked.at(row))
            row = graph.initial(-1);
        current = row;
        filtered.setLinkedOnly(board.filtering());
        search.clear();
        matches.setEnabled(matches.count()>0);
        matches.setCurrentIndex(filtered.indexOf(row));
        back.setEnabled(!visited.isEmpty());
        board.showRow(row, keepPage);
        panel.showRow(row);
        if (kit) kit->highlight(graph.entities.at(row).id);
    };
    QObject::connect(&linked,&QCheckBox::toggled,&board,[&](bool enabled) {
        board.filterOverview(enabled);
        show(current);
        board.fit();
    });
    QObject::connect(&inspectButton,&QPushButton::toggled,&board,[&](bool open) {
        if (open && !board.layoutState().overview) {
            if (!graph.linked.at(current)) linked.setChecked(false);
            board.toggleOverview();
            show(current);
        }
        hint.setVisible(!open);
        panel.toggle(open);
        layout.activate();
        if (open) board.fit();
    });
    QObject::connect(&all,&QPushButton::clicked,&board,[&] {
        inspectButton.setChecked(false);
        board.toggleOverview();
        show(current);
    });
    board.pick = [&](int row) {
        if (row < 0) return;
        if (current != row) visited << current;
        board.traceCurrent();
        show(row);
        board.setFocus();
    };
    board.follow = [&](int row) {
        if (row < 0) return;
        if (board.filtering() && !graph.linked.at(row)) linked.setChecked(false);
        board.pick(row);
        board.revealCurrent();
    };
    auto activeDraft = [&]() -> MapDraft* {
        auto* active = activeDocument();
        if (!active || active->documentId() != source || active->revision() != version) {
            dialog.reject();
            return nullptr;
        }
        return active;
    };
    // Current and Back use display rows. Translate them through stable IDs
    // before replacing the graph, including when undo restores a middle row.
    // One chronological history. A null layout denotes a normal draft command.
    struct Command {
        std::optional<Layout> layout;
        int focus{-1};
    };
    QList<Command> undoLog, redoLog;
    auto updateHistory = [&] {
        const auto* active = activeDocument();
        undoEdit.setEnabled(!undoLog.isEmpty() && (undoLog.last().layout || (active && active->canUndo())));
        redoEdit.setEnabled(!redoLog.isEmpty() && (redoLog.last().layout || (active && active->canRedo())));
    };
    auto record = [&](Command command) {
        panel.record((command.layout ? uiText("调整布局") : uiText("实体修改")) +
                     "  ·  #" + QString::number(graph.entities.at(current).id));
        undoLog.append(std::move(command));
        if (undoLog.size() > 256) undoLog.removeFirst();
        redoLog.clear();
        updateHistory();
    };
    board.layoutChanged = [&](const Layout& old) { record({old, graph.entities.at(current).id}); };
    auto refresh = [&] {
        const auto* active = activeDocument();
        if (!active || active->documentId() != source || active->revision() != version + 1) {
            dialog.reject();
            return;
        }
        version = active->revision();
        const auto previousSize = graph.entities.size() + graph.firstRecord;
        const auto size = active->document().entities().size();
        Graph next(*active, catalog, kit ? &kit->external : nullptr);
        auto remap = [&](int row) { return next.rowOf(graph.entities.at(row).id); };
        current = remap(current);
        for (int& row : visited) row = remap(row);
        visited.removeAll(-1);
        QList<int> added;
        if (size > previousSize) {
            if (current >= 0) visited << current;
            // Undo may restore several non-adjacent rows. Surviving IDs stay in order.
            for (int row = 0, old = 0; row < next.entities.size(); ++row) {
                const int id = next.entities.at(row).id;
                while (old < graph.entities.size() && graph.entities.at(old).id < id) ++old;
                if (kit && id == 0) continue;
                if (old == graph.entities.size() || graph.entities.at(old).id != id) added << row;
            }
            current = added.value(0, -1);
        }
        const auto previousCount = graph.linkedCount;
        panel.invalidate();
        graph = std::move(next);
        if (current < 0)
            current = visited.isEmpty() ? graph.initial(selected()) : visited.takeLast();
        if (current < 0) {
            dialog.reject();
            return;
        }
        if (board.filtering() && std::any_of(added.cbegin(),added.cend(),[&](int row) {
                return !graph.linked.at(row);
            })) {
            const QSignalBlocker guard(&linked);
            linked.setChecked(false);
            board.filterOverview(false);
        }
        updateLabels();
        show(current, size == previousSize);
        if (board.filtering() && previousCount!=graph.linkedCount) board.fit();
        if (added.size() > 1) board.selectCopies(added);
        if (size > previousSize) board.revealCurrent();
        updateHistory();
        board.setFocus();
    };
    board.hasCopy = bool(graphClipboard);
    board.saveEntities = [&](const QSet<int>& ids) {
        const auto* active = activeDraft();
        if (!active || ids.isEmpty() || board.interacting()) return;
        if (editor && editor->hasPendingEdit()) return board.status(uiText("正在处理…"));
        auto selection = graph.connections(ids);
        selection.view = board.kitPreferences();
        if (kit) {
            selection.prefix = kit->prefix;
            selection.description = kitDescription(kit->metadata);
        }
        const auto snapshot = active->forkForBrushEdit();
        const auto saved = saveGraphKit(dialog, library, *snapshot, catalog, selection, [&] {
            const auto* latest = activeDocument();
            return latest && latest->documentId()==snapshot->documentId() &&
                   latest->revision()==snapshot->revision() && (!editor || !editor->hasPendingEdit());
        });
        if (saved.isEmpty()) return;
        if (kit) kit->saved(saved);
        board.status(uiText("已保存到实体仓库 → 我的组合 → %1").arg(saved));
        board.setFocus();
    };
    auto placeCopy = [&](const GraphCopy& copy, QVector3D delta) {
        auto* active = activeDraft();
        if (!active) return;
        if (editor && editor->hasPendingEdit()) return board.status(uiText("正在处理…"));
        auto prepared = prepareGraphCopy(copy, *active, catalog);
        if (!prepared) return board.status(prepared.error().message);
        PasteSeries options;
        options.offset = delta;
        const auto pasted = prepared.value().pasteSeries(*active, options);
        if (!pasted) return board.status(pasted.error().message);
        record({});
        notifyChange();
        refresh();
        if (copy.entities == 1 && dialog.isVisible()) board.selectCopies({current});
    };
    board.copyEntities = [&](const QSet<int>& ids, bool duplicate) {
        const auto* active = activeDraft();
        if (!active) return;
        if (editor && editor->hasPendingEdit()) return board.status(uiText("正在处理…"));
        const auto copy = captureGraphCopy(*active, catalog, ids);
        if (!copy) return board.status(copy.error().message);
        if (duplicate) return placeCopy(copy.value(), copy.value().offset);
        graphClipboard = std::make_shared<GraphCopy>(copy.value());
        board.hasCopy = true;
        board.setFocus();
        board.status(uiText("已复制 %1 个实体。按 Ctrl+V 指定粘贴位置。").arg(ids.size()));
    };
    board.pasteEntities = [&] {
        if (!activeDraft()) return;
        const auto copy = graphClipboard;
        if (!copy) return board.status(uiText("请先在关联图中复制实体。"));
        const auto delta = askGraphPlacement(dialog, *copy);
        if (delta) placeCopy(*copy, *delta);
    };
    board.createEntity = [&](int from) {
        auto* active = activeDraft();
        if (!active) return;
        if (editor && editor->hasPendingEdit()) return board.status(uiText("正在处理…"));
        std::optional<int> sender;
        if (from >= 0) {
            sender = graph.entities.at(from).id;
            const auto target = active->firstValue(*sender, "target");
            if (graph.entities.at(from).type != "multi_manager" && !target.isEmpty())
                return board.status(uiText("已有目标「%1」，请先断开原连接。").arg(target));
        }
        const auto choice = pickGraphEntity(dialog, *active, catalog, kit ? kit->scene : editor->brushScene(),
                                           kit ? BrushKeys{} : editor->selectedBrushes(), sender);
        active = activeDraft();
        if (!choice || !active) return;
        const auto result = active->createGraphEntity(version, choice->type, choice->origin, choice->brushes, sender);
        if (!result) return board.status(result.error().message);
        record({});
        notifyChange();
        refresh();
    };
    QObject::connect(&makeEntity, &QPushButton::clicked, &dialog, [&] { board.createEntity(-1); });
    board.eraseEntities = [&](const QSet<int>& ids) {
        auto* active = activeDraft();
        if (!active) return;
        if (editor && editor->hasPendingEdit()) return board.status(uiText("正在处理…"));
        QSet<int> rows;
        qsizetype count = 0;
        for (int id : ids) {
            const int row = graph.rowOf(id);
            if (row < 0) return board.status(uiText("草稿已变化，请重新执行操作。"));
            if (graph.entities.at(row).type.compare("worldspawn", Qt::CaseInsensitive) == 0)
                return board.status(uiText("不能删除世界实体。"));
            rows.insert(row);
            count += active->document().entities().at(active->rowOfEntity(id)).brushes.size();
        }
        const auto plan = graph.removal(rows);
        const auto choice = confirmRemoval(dialog, graph, rows, plan, count);
        active = activeDraft();
        if (!active || choice == RemovalChoice::Cancel) return;
        if (editor && editor->hasPendingEdit()) return board.status(uiText("正在处理…"));
        const auto result = active->removeGraphEntities(version, ids, choice == RemovalChoice::KeepBrushes, plan.cleanup);
        if (!result) return board.status(result.error().message);
        record({});
        notifyChange();
        refresh();
    };
    board.edit = [&](int row) {
        if (!activeDraft() || !editProperties(graph.entities[row].id)) return;
        if (kit) {
            current = row;
            notifyChange();
        }
        record({});
        refresh();
    };
    board.locateRow = [&](int row) {
        if (kit) {
            board.follow(row);
            kit->locate(graph.entities.at(row).id);
            return;
        }
        current = row;
        dialog.accept();
    };
    auto step = [&](bool forward) {
        auto* active = activeDraft();
        auto& from = forward ? redoLog : undoLog;
        auto& to = forward ? undoLog : redoLog;
        if (!active || from.isEmpty() || board.interacting()) return;
        if (from.last().layout) {
            const auto entry = from.takeLast();
            to.append(Command{board.layoutState(), entry.focus});
            const auto row = graph.rowOf(entry.focus);
            if (row >= 0 && row != current) show(row);
            panel.record(forward ? uiText("重做布局") : uiText("撤销布局"));
            board.restoreLayout(*entry.layout);
            show(current,true);
            updateHistory();
            board.setFocus();
            return;
        }
        if (!(forward ? active->redo() : active->undo())) return;
        panel.record(forward ? uiText("重做") : uiText("撤销"));
        to.append(from.takeLast());
        notifyChange();
        refresh();
    };
    QObject::connect(&undoEdit, &QPushButton::clicked, &dialog, [&] { step(false); });
    QObject::connect(&redoEdit, &QPushButton::clicked, &dialog, [&] { step(true); });
    auto commit = [&](const QList<PairEdit>& changes, int focus) {
        auto* active = activeDraft();
        if (!active || changes.isEmpty()) return;
        const auto result = active->apply(version, changes);
        if (!result) return board.status(result.error().message);
        if (!result.value()) return;
        if (current != focus) visited << current;
        current = focus;
        record({});
        notifyChange();
        refresh();
    };
    board.compatible = [&](int from, int to) {
        const auto* active = activeDocument();
        return active && active->documentId() == source && active->revision() == version &&
               DoorConnection{graph.entities[from].id, graph.entities[to].id}.validFor(*active);
    };
    board.wire = [&](int from, int to) {
        const auto* active = activeDraft();
        if (!active) return;
        const auto& sender = graph.entities[from];
        const auto& receiver = graph.entities[to];
        const DoorConnection connection{sender.id, receiver.id};
        if (!board.compatible(from, to))
            return board.status(uiText("无法按这个方向连接 %1 → %2。请检查实体类型。").arg(sender.type, receiver.type));
        const auto plan = connection.plan(*active, version);
        if (!plan) return board.status(plan.error().message);
        const auto& name = plan.value().name;
        const auto owners = graph.owners.value(name);
        if (map_analysis::Link{from, {}, name, {}}.dynamic() ||
            (!owners.isEmpty() && (owners.size() > 1 || owners.first() != to)))
            return board.status(uiText("请先给接收实体设置唯一的静态名称。"));
        if (plan.value().changes.isEmpty()) return board.status(uiText("已连接到「%1」。").arg(name));
        const auto oldTarget = active->firstValue(sender.id, "target");
        if (sender.type != "multi_manager" && !oldTarget.isEmpty() && oldTarget != name)
            return board.status(uiText("已有目标「%1」，请先断开原连接。").arg(oldTarget));
        commit(plan.value().changes, from);
        if (current == from) board.revealOutput(name);
    };
    board.changeWire = [&](Link link, bool disconnect) {
        const auto* active = activeDraft();
        if (!active) return;
        const auto& sender = graph.entities[link.row];
        const int id = sender.id;
        if (disconnect) {
            const auto count = graph.owners.value(link.name).size();
            if (!link.dynamic() && count > 1 && QMessageBox::question(&dialog, uiText("断开连接"),
                uiText("「%1」对应 %2 个实体。断开将同时移除这条引用的所有连线，继续吗？")
                    .arg(link.name).arg(count), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            commit({{PairAction::Remove, id, link.pair, {}, {}}}, current);
            return;
        }
        if (!link.timed && (link.key != "target" || !supportsDelay(sender.type)))
            return board.status(uiText("这种引用不支持设置延迟。"));
        PairId pair = link.timed ? link.pair : 0;
        if (!link.timed) {
            const auto& fields = active->document().entities().at(active->rowOfEntity(id)).pairs;
            for (int i = 0; i < fields.size(); ++i) {
                if (active->display(fields[i].key) != "delay") continue;
                if (pair) return board.status(uiText("发现重复字段 %1。").arg("delay"));
                pair = active->pairId(id, i);
            }
        }
        const auto old = link.timed ? link.rawValue : sender.delay;
        QInputDialog input(&dialog);
        input.setWindowTitle(uiText("设置延迟…"));
        input.setLabelText(link.timed ? uiText("管理器启动多少秒后触发「%1」？").arg(link.key)
                                    : uiText("发送方的延迟（秒），影响该实体的所有目标"));
        input.setTextValue(old.isEmpty() ? "0" : old);
        if (input.exec() != QDialog::Accepted) return;
        const auto value = input.textValue().trimmed();
        bool ok = false;
        const auto seconds = value.toFloat(&ok);
        if (!ok || !std::isfinite(seconds) || seconds < 0)
            return board.status(uiText("检查延迟值，请填写非负秒数。"));
        if (value == old || (!pair && seconds == 0)) return;
        commit({{pair ? PairAction::Set : PairAction::Append, id, pair,
                 link.timed ? link.key : QStringLiteral("delay"), value}}, current);
    };
    const auto chooseMatch = [&] {
        const auto index = filtered.index(matches.currentIndex(), 0);
        if (index.isValid()) board.follow(filtered.mapToSource(index).row());
    };
    QObject::connect(&search, &QLineEdit::returnPressed, &dialog, chooseMatch);
    QObject::connect(&matches, &QComboBox::activated, &dialog, chooseMatch);
    QObject::connect(&back, &QPushButton::clicked, &dialog, [&] { show(visited.takeLast()); });
    QObject::connect(&close, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(&locate, &QPushButton::clicked, &dialog, [&] { board.locateRow(current); });
    if (kit) {
        kit->focus = [&](int id) { board.follow(graph.rowOf(id)); };
        kit->currentMetadata = [&] {
            return kitGraphMetadata(board.kitPreferences(),graph.kitIds(),kitDescription(kit->metadata));
        };
        kit->reload = [&] {
            const auto& next = *kit->draft;
            source = next.documentId();
            version = next.revision();
            panel.invalidate();
            panel.clearHistory();
            graph = Graph(next, catalog, &kit->external);
            const auto prefs = kitGraphLayout(kit->metadata, graph.kitIds());
            board.resetKit(prefs);
            snap.setChecked(prefs.snap);
            current = graph.initial(prefs.focus);
            visited.clear();
            undoLog.clear();
            redoLog.clear();
            updateHistory();
            updateLabels();
            show(current);
            if (board.isVisible()) board.fit();
        };
    }
    if (kit) board.resetKit(kitGraphLayout(kit->metadata, graph.kitIds()));
    show(current);
    if (kit) return dialog.exec();
    dialog.resize(QSize(1080, 728).boundedTo(available));
    if (board.filtering() && !settings->value(layoutKey+"/linked",false).toBool())
        QTimer::singleShot(0,&board,&Board::fit);
    board.setFocus();
    const auto accepted = dialog.exec() == QDialog::Accepted;
    const auto* active = activeDocument();
    if (active && active->documentId() == source && active->revision() == version && current >= 0) {
        auto prefs = board.preferences();
        prefs.mapSelection = editor->selectedEntity();
        settings->setValue(layoutKey+"/linked",board.filtering());
        if (prefs.layout != Layout{} || prefs.snap || !prefs.pins.isEmpty())
            settings->setValue(layoutKey, graph_layout::encode(prefs, *active));
        else if (settings->contains(layoutKey)) settings->remove(layoutKey);
        if (accepted)
            editor->locateEntity(graph.entities[current].id, true);
    }
    return dialog.result();
}
} // namespace

namespace {
// Both entry points resolve the full BSP, regardless of report filters or
// visible geometry. Keep the same definitions while assets load asynchronously.
struct BspKitGraph {
    const BspView& view;
    const QJsonArray& records;
    const FgdCatalog catalog;
    const Graph graph;

    BspKitGraph(const BspView& viewport, const QJsonArray& data)
        : view(viewport), records(data), catalog(view.assets() ? view.assets()->catalog : FgdCatalog{}),
          graph(records, &catalog) {}

    QString save(QWidget& parent, const QString& directory, const QSet<int>& ids,
                 const graph_layout::Preferences& layout) const {
        auto selection = graph.connections(ids);
        selection.view = layout;
        const GraphKitSource source{
            [this](int row) { return graph.entities.at(row).label(); },
            [this](const QList<int>& rows) { return bspAssembly(records, rows, &view.source(), &view.solids()); },
            {} // The source BSP is read-only.
        };
        return saveGraphKit(parent, entityKitLibrary(directory), catalog, selection, source);
    }
};
} // namespace

void MapEditor::handleEntityChain(const QSet<int>& ids, bool save) {
    const auto* draft = studio.activeDraft();
    if (!draft || ids.isEmpty()) return;
    const auto& catalog = studio.catalog();
    auto chain = Graph(*draft, catalog).connections(ids);
    if (!save) {
        const auto copy = captureGraphCopy(*draft, catalog, chain.connected);
        if (!copy) return hint->setText(copy.error().message);
        writeSelectionClipboard(mapChainMime, copy.value().bytes);
        return;
    }
    chain.view.layout.overview = true;
    chain.view.focus = entity;
    const auto snapshot = draft->forkForBrushEdit();
    const auto saved = saveGraphKit(*this, entityLibrary(), *snapshot, catalog, chain, [&] {
        const auto* latest = studio.activeDraft();
        return latest && latest->documentId() == snapshot->documentId() &&
               latest->revision() == snapshot->revision() && !hasPendingEdit();
    });
    if (!saved.isEmpty()) hint->setText(uiText("已保存到实体仓库 → 我的组合 → %1").arg(saved));
}

void EntityBrowser::copyBspChain(const QSet<int>& ids) {
    if (!view || ids.isEmpty()) return;
    const BspKitGraph kit(*view, records);
    copyRows(kit.graph.connections(ids).connected);
}

void EntityBrowser::saveBspEntities(const QSet<int>& rows, const QString& shapeLibraryDirectory) {
    if (!view || rows.isEmpty()) return;
    const BspKitGraph kit(*view, records);
    graph_layout::Preferences layout;
    layout.layout.overview = true;
    layout.focus = entities.currentRow();
    const auto saved = kit.save(*window(), shapeLibraryDirectory, rows, layout);
    if (!saved.isEmpty()) showBspFeedback(uiText("已保存到实体仓库 → 我的组合 → %1").arg(saved));
}

void EntityBrowser::showBspGraph(const QString& shapeLibraryDirectory, int focusRow) {
    if (!view) return;
    const BspKitGraph kit(*view, records);
    const auto& graph = kit.graph;
    // A context click targets one member of a selection, even when another row has keyboard focus.
    // Only the toolbar can fall back to the linked overview.
    if (focusRow >= 0 && !graph.linked.value(focusRow)) {
        showBspFeedback(QString("#%1 · %2").arg(focusRow).arg(uiText("无关联")));
        return;
    }
    if (!graph.linkedCount) {
        QMessageBox::information(window(), uiText("实体关联图"), uiText("没有找到关联实体。"));
        return;
    }
    QDialog dialog(window());
    dialog.setObjectName("bspEntityGraphDialog");
    dialog.setWindowTitle(uiText("实体关联图") + " · " + uiText("BSP 只读"));
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint);
    const auto available = dialog.screen()->availableGeometry().size();
    dialog.resize(QSize(1060, 720).boundedTo(available - QSize(40, 80)));
    QVBoxLayout layout(&dialog);
    QHBoxLayout tools, actions;
    layout.addLayout(&tools);
    QLabel count(uiText("关联实体 · %1").arg(graph.linkedCount));
    QLineEdit search;
    search.setObjectName("graphSearch");
    search.setClearButtonEnabled(true);
    search.setPlaceholderText(uiText("搜索类名、名称或编号"));
    QStringList names;
    for (const auto& node : graph.entities) names << node.label();
    QStringListModel source(names);
    GraphMatches filtered(graph);
    filtered.setSourceModel(&source);
    filtered.setLinkedOnly(true);
    filtered.setFilterCaseSensitivity(Qt::CaseInsensitive);
    QComboBox matches;
    matches.setObjectName("graphMatches");
    matches.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    matches.setMinimumContentsLength(12);
    matches.setModel(&filtered);
    QPushButton toggle, fit(uiText("适应窗口")), locateButton(uiText("在地图中定位"));
    toggle.setObjectName("bspGraphOverview");
    locateButton.setObjectName("graphLocate");
    tools.addWidget(&count);
    tools.addWidget(&search, 2);
    tools.addWidget(&matches, 3);
    tools.addWidget(&toggle);
    tools.addWidget(&fit);
    tools.addWidget(&locateButton);
    Board board(graph, dialog.height());
    layout.addWidget(&board, 1);
    layout.addLayout(&actions);
    const auto hint = uiText("Ctrl+单击多选，Ctrl+C 复制到 MAP，双击定位。");
    QLabel status(hint);
    status.setTextFormat(Qt::PlainText);
    status.setWordWrap(true);
    status.setMinimumHeight(2 * status.fontMetrics().lineSpacing());
    QPushButton copy(uiText("复制实体到 MAP")), chain(uiText("复制整条关联链")), close(uiText("关闭"));
    QPushButton saveKit(uiText("保存到实体仓库…"));
    saveKit.setObjectName("graphSaveKit");
    saveKit.setToolTip(saveKit.text() + "  Ctrl+Shift+S");
    saveKit.setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    copy.setObjectName("bspGraphCopy");
    chain.setObjectName("bspGraphCopyChain");
    actions.addWidget(&status, 1);
    actions.addWidget(&copy);
    actions.addWidget(&chain);
    actions.addWidget(&saveKit);
    actions.addWidget(&close);
    for (auto* button : dialog.findChildren<QPushButton*>()) button->setAutoDefault(false);

    int current = focusRow >= 0 ? focusRow : entities.currentRow();
    const bool focused = graph.linked.value(current) && (focusRow >= 0 || entities.item(current)->isSelected());
    if (!focused) current = graph.linked.indexOf(true);
    board.layoutChanged = [](const Layout&) {};
    board.status = [&](const QString& message) { status.setText(message.isEmpty() ? hint : message); };
    board.copyEntities = [&](const QSet<int>& ids, bool) {
        copyRows(ids);
        board.status(feedback.text());
    };
    board.saveEntities = [&](const QSet<int>& ids) {
        if (ids.isEmpty() || board.interacting()) return;
        const auto saved = kit.save(dialog, shapeLibraryDirectory, ids, board.kitPreferences());
        if (!saved.isEmpty()) board.status(uiText("已保存到实体仓库 → 我的组合 → %1").arg(saved));
        board.setFocus();
    };
    board.edit = board.locateRow = [&](int row) {
        if (!view->locate(row)) return board.status(uiText("该实体没有可定位的坐标或模型。"));
        if (entities.item(row)->isHidden()) clearFilters();
        entities.setCurrentRow(row, QItemSelectionModel::ClearAndSelect);
        entities.scrollToItem(entities.item(row));
        dialog.accept();
    };
    board.pick = [&](int row) {
        if (!graph.linked.value(row)) return;
        current = row;
        search.clear();
        matches.setCurrentIndex(filtered.indexOf(row));
        board.status({});
        board.showRow(row);
        toggle.setText(board.filtering() ? uiText("聚焦当前实体") : uiText("关联总览"));
        board.setFocus();
    };
    board.follow = [&](int row) {
        board.traceCurrent();
        board.pick(row);
        board.revealCurrent();
    };
    connect(&search, &QLineEdit::textChanged, &filtered, &QSortFilterProxyModel::setFilterFixedString);
    auto choose = [&](int index) {
        if (index >= 0) board.follow(filtered.mapToSource(filtered.index(index, 0)).row());
    };
    connect(&matches, &QComboBox::activated, &dialog, choose);
    connect(&search, &QLineEdit::returnPressed, &dialog, [&] { choose(matches.currentIndex()); });
    connect(&toggle, &QPushButton::clicked, &dialog, [&] {
        board.toggleOverview();
        board.pick(current);
    });
    connect(&fit, &QPushButton::clicked, &board, &Board::fit);
    connect(&locateButton, &QPushButton::clicked, &dialog, [&] { board.locateRow(current); });
    connect(&copy, &QPushButton::clicked, &dialog, [&] { board.copyEntities(board.copyIds(), false); });
    connect(&saveKit, &QPushButton::clicked, &board, &Board::saveSelection);
    connect(&chain, &QPushButton::clicked, &dialog, [&] {
        board.copyEntities(graph.connections(board.copyIds()).connected, false);
    });
    connect(&close, &QPushButton::clicked, &dialog, &QDialog::reject);
    board.pick(current);
    if (!focused) toggle.click();
    else board.traceChain(false);
    dialog.exec();
}

void Window::showEntityGraph() {
    if (!studio.activeDraft() || editor->walkingPosition()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("实体关联图"));
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint);
    const auto library = editor->entityLibrary();
    GraphSession session{dialog, dialog, studio.catalog(), library, graphClipboard,
        [&] { return studio.activeDraft(); }, [&](int id) { return showMapProperties(id, &dialog); },
        [&] { studio.refreshDraft(); }, editor, &settings};
    session.exec();
}

int KitGraph::exec(QDialog& dialog, QWidget& page, const FgdCatalog& catalog, const ShapeLibrary& library) {
    std::shared_ptr<const GraphCopy> clipboard;
    GraphSession session{dialog, page, catalog, library, clipboard, [&] { return draft.get(); },
                         edit, changed, nullptr, nullptr, this};
    return session.exec();
}
} // namespace gams
