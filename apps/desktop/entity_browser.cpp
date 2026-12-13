#include "ui_language.h"
#include "entity_browser.h"
#include <QHeaderView>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

namespace gams {
EntityBrowser::EntityBrowser(QWidget* parent) : QDialog(parent) {
    setWindowTitle(uiText("BSP 实体浏览器"));
    resize(900, 550);
    auto* layout = new QVBoxLayout(this);
    identity.setTextInteractionFlags(Qt::TextSelectableByMouse);
    identity.setWordWrap(true);
    identity.setObjectName("entityIdentity");
    layout->addWidget(&identity);
    auto* split = new QSplitter(this);
    layout->addWidget(split);
    entities.setObjectName("entityList");
    entities.setAlternatingRowColors(true);
    split->addWidget(&entities);
    auto* details = new QWidget(split);
    auto* pane = new QVBoxLayout(details);
    pane->addWidget(new QLabel(uiText("实体属性"), details));
    properties.setObjectName("entityProperties");
    properties.setColumnCount(3);
    properties.setHorizontalHeaderLabels({uiText("字段"), uiText("值"), uiText("引用")});
    properties.setAlternatingRowColors(true);
    properties.verticalHeader()->hide();
    properties.setEditTriggers(QAbstractItemView::NoEditTriggers);
    properties.setSelectionBehavior(QAbstractItemView::SelectRows);
    properties.setSelectionMode(QAbstractItemView::SingleSelection);
    properties.horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    properties.horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    pane->addWidget(&properties, 2);
    pane->addWidget(new QLabel(uiText("所选字段的引用关系"), details));
    links.setObjectName("entityLinks");
    pane->addWidget(&links, 1);
    split->setStretchFactor(1, 2);
    connect(&entities, &QListWidget::currentRowChanged, this, &EntityBrowser::showProperties);
    connect(&properties, &QTableWidget::currentCellChanged, this, [this](int row) { showLinks(row); });
    connect(&links, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        const int index = item->data(Qt::UserRole).toInt();
        const int pair = item->data(Qt::UserRole + 1).toInt();
        if (locate(digest, index) && pair >= 0)
            properties.setCurrentCell(pair, 0);
    });
}

void EntityBrowser::setGraph(const QJsonObject& graph) {
    digest = graph.value("bsp_sha256").toString();
    records = graph.value("records").toArray();
    definitions = graph.value("definitions").toObject();
    incoming.clear();
    {
        QSignalBlocker block(entities);
        entities.clear();
        for (int i = 0; i < records.size(); ++i) {
            auto record = records.at(i).toObject();
            auto classname = record.value("classname").toString();
            entities.addItem(
                QString("#%1   %2").arg(i).arg(classname.isEmpty() ? uiText("（无实体类）") : classname));
            const auto pairs = record.value("pairs").toArray();
            for (int j = 0; j < pairs.size(); ++j) {
                auto pair = pairs.at(j).toArray();
                auto state = pair.at(2).toString();
                if (state == "resolved" || state == "multiple")
                    incoming[pair.at(1).toString()].append({i, j});
            }
        }
    }
    entities.setCurrentRow(records.isEmpty() ? -1 : 0);
    if (records.isEmpty()) {
        showProperties(-1);
        hide();
    }
}

bool EntityBrowser::locate(const QString& sha256, int index) {
    if (digest.isEmpty() || sha256 != digest || index < 0 || index >= records.size())
        return false;
    entities.setCurrentRow(index);
    show();
    raise();
    return true;
}

void EntityBrowser::showProperties(int index) {
    const QHash<QString, QString> referenceStates{
        {"missing", uiText("缺失")}, {"dynamic", uiText("运行时目标")}, {"resolved", uiText("已找到")}, {"multiple", uiText("多个目标")}};
    links.clear();
    const auto pairs = records.at(index).toObject().value("pairs").toArray();
    identity.setText(uiText("BSP SHA256 %1 · 实体 #%2").arg(digest).arg(index));
    {
        QSignalBlocker block(properties);
        properties.clearContents();
        properties.setRowCount(static_cast<int>(pairs.size()));
        for (int row = 0; row < pairs.size(); ++row) {
            auto pair = pairs.at(row).toArray();
            for (int col = 0; col < 3; ++col) {
                const auto value = pair.at(col).toString();
                auto* item = new QTableWidgetItem(col == 2 ? referenceStates.value(value, value) : value);
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                properties.setItem(row, col, item);
            }
        }
    }
    if (!pairs.isEmpty()) {
        properties.setCurrentCell(0, 0);
        showLinks(0);
    }
}

void EntityBrowser::showLinks(int row) {
    links.clear();
    const auto pairs = records.at(entities.currentRow()).toObject().value("pairs").toArray();
    const auto pair = pairs.at(row).toArray();
    const auto name = pair.at(1).toString();
    auto add = [this](int entity, int field, const QString& label) {
        auto* item = new QListWidgetItem(label, &links);
        item->setData(Qt::UserRole, entity);
        item->setData(Qt::UserRole + 1, field);
    };
    if (pair.at(0).toString() == "targetname") {
        for (const auto& [source, field] : incoming.value(name))
            add(source, field, uiText("来自实体 #%1 的字段 %2").arg(source).arg(field));
    } else if (pair.at(2) == "resolved" || pair.at(2) == "multiple") {
        for (auto id : definitions.value(name).toArray())
            add(id.toInt(), -1, uiText("指向实体 #%1").arg(id.toInt()));
    }
}
} // namespace gams
