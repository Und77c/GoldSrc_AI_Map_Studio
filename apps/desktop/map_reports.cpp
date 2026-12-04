#include "ui_language.h"
#include "user_preferences.h"
#include "map_editor.h"
#include "window.h"
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QMessageBox>
#include <QScreen>
#include <QVBoxLayout>

namespace gams {
namespace {
void columns(QTableWidget& table, const QStringList& names) {
    table.setColumnCount(names.size());
    table.setHorizontalHeaderLabels(names);
    table.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table.verticalHeader()->hide();
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setSelectionMode(QAbstractItemView::SingleSelection);
}
void closeButton(QVBoxLayout& layout, QDialog& dialog) {
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    layout.addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
}
} // namespace
void MapEditor::showFgdAssetReport() {
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("FGD 素材清单"));
    dialog.resize(QSize(1030, 550).boundedTo(screen()->availableGeometry().size() - QSize(24, 64)));
    QVBoxLayout layout(&dialog);
    QHBoxLayout controls;
    QLabel summary;
    summary.setObjectName("fgdAssetSummary");
    controls.addWidget(&summary, 1);
    QComboBox filter;
    filter.setObjectName("fgdAssetFilter");
    filter.addItem(uiText("全部状态"), -1);
    filter.addItem(uiText("已预加载"), int(FgdAssetState::Loaded));
    filter.addItem(uiText("未找到"), int(FgdAssetState::Missing));
    filter.addItem(uiText("加载失败"), int(FgdAssetState::Failed));
    controls.addWidget(&filter);
    layout.addLayout(&controls);
    QTableWidget table;
    table.setObjectName("fgdAssetTable");
    columns(table, {uiText("状态"), uiText("FGD 引用路径"), uiText("来源文件"), uiText("引用实体类")});
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
    table.setAlternatingRowColors(true);
    table.setWordWrap(false);
    table.horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table.horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    table.setColumnWidth(1, 260);
    table.horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    table.setColumnWidth(3, 160);
    layout.addWidget(&table);
    closeButton(layout, dialog);

    const auto applyFilter = [&] {
        const int state = filter.currentData().toInt();
        for (int i = 0; i < table.rowCount(); ++i)
            table.setRowHidden(i, state != -1 && table.item(i, 0)->data(Qt::UserRole).toInt() != state);
    };
    const auto update = [&] {
        table.setRowCount(0);
        const auto future = fgdPreload.future();
        if (!future.isResultReadyAt(0)) {
            summary.setText(future.isRunning() ? uiText("正在预加载 FGD 素材…") : uiText("当前 FGD 没有模型或 SPR 引用"));
            return;
        }
        const auto rows = future.result().report;
        int loaded = 0, missing = 0, failed = 0;
        table.setRowCount(int(rows.size()));
        for (int i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            const auto state = row.source.state();
            QString label;
            switch (state) {
            case FgdAssetState::Loaded: label = uiText("已预加载"); ++loaded; break;
            case FgdAssetState::Missing: label = uiText("未找到"); ++missing; break;
            case FgdAssetState::Failed: label = uiText("加载失败"); ++failed; break;
            }
            auto path = row.source.path;
            if (path.startsWith(":/")) path = uiText("内置资源 · %1").arg(path);
            else if (!path.isEmpty()) path = QDir::toNativeSeparators(path);
            const QStringList cells{label, row.reference, path.isEmpty() ? QStringLiteral("—") : path, row.classes.join(", ")};
            for (int j = 0; j < cells.size(); ++j) {
                auto* item = new QTableWidgetItem(cells[j]);
                item->setToolTip(cells[j]);
                table.setItem(i, j, item);
            }
            auto* status = table.item(i, 0);
            status->setData(Qt::UserRole, int(state));
            if (!row.source.error.isEmpty()) status->setToolTip(row.source.error);
        }
        summary.setText(rows.isEmpty() ? uiText("当前 FGD 没有模型或 SPR 引用") :
            uiText("已预加载 %1　未找到 %2　加载失败 %3").arg(loaded).arg(missing).arg(failed));
        applyFilter();
    };
    connect(&filter, &QComboBox::currentIndexChanged, &dialog, applyFilter);
    connect(&fgdPreload, &QFutureWatcherBase::started, &dialog, update);
    connect(&fgdPreload, &QFutureWatcherBase::finished, &dialog, update);
    update();
    dialog.exec();
}

void Window::showEntityReport() {
    auto* draft = studio.activeDraft();
    if (!draft || editor->walkingPosition())
        return;
    const auto document = draft->documentId();
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("实体报告"));
    dialog.resize(QSize(650, 430).boundedTo(screen()->availableGeometry().size() - QSize(24, 64)));
    QVBoxLayout layout(&dialog);
    QHBoxLayout filters;
    QComboBox kind;
    kind.addItems({uiText("全部实体"), uiText("点实体"), uiText("固体实体")});
    QLineEdit query;
    query.setObjectName("entitySearch");
    query.setPlaceholderText(uiText("搜索类名、键或值"));
    QCheckBox hidden(uiText("包括隐藏对象"));
    hidden.setObjectName("includeHiddenEntities");
    hidden.setChecked(true);
    for (QWidget* widget : QList<QWidget*>{&kind, &query, &hidden})
        filters.addWidget(widget);
    layout.addLayout(&filters);
    QHBoxLayout fields;
    QLineEdit keyFilter, valueFilter;
    keyFilter.setPlaceholderText(uiText("属性名"));
    valueFilter.setPlaceholderText(uiText("属性值"));
    QCheckBox exact(uiText("精确匹配"));
    for (QWidget* widget : QList<QWidget*>{&keyFilter, &valueFilter, &exact})
        fields.addWidget(widget);
    layout.addLayout(&fields);
    QTableWidget table;
    columns(table, {uiText("类"), uiText("名称"), uiText("目标"), uiText("可见性")});
    table.setObjectName("reportEntities");
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout.addWidget(&table);
    QHBoxLayout actions;
    layout.addLayout(&actions);
    QPushButton mark(uiText("标记")), locate(uiText("转到")), props(uiText("属性…")), hide(uiText("隐藏")), reveal(uiText("取消隐藏")), erase(uiText("删除…"));
    for (auto* button : {&mark, &locate, &props, &hide, &reveal, &erase})
        actions.addWidget(button);
    auto selected = [&] {
        auto* item = table.item(table.currentRow(), 0);
        return item ? item->data(Qt::UserRole).toInt() : -1;
    };
    auto refresh = [&] {
        draft = studio.activeDraft();
        if (!draft || draft->documentId() != document) {
            dialog.reject();
            return;
        }
        const int previous = selected();
        table.setRowCount(0);
        const EntityIndex index(*draft, studio.catalog());
        int next = 0;
        for (int row = 0; row < index.entities.size(); ++row) {
            const auto& entry = index.entities[row];
            const int id = draft->entityIdAt(row);
            const bool invisible = editor->isEntityHidden(id);
            if ((!hidden.isChecked() && invisible) || (kind.currentIndex() == 1 && entry.kind != "Point") ||
                (kind.currentIndex() == 2 && entry.kind != "Solid"))
                continue;
            if (!query.text().isEmpty()) {
                const auto& pairs = draft->document().entities()[row].pairs;
                if (std::none_of(pairs.begin(), pairs.end(), [&](const auto& pair) {
                        return draft->display(pair.key).contains(query.text(), Qt::CaseInsensitive) ||
                               draft->display(pair.value).contains(query.text(), Qt::CaseInsensitive);
                    }))
                    continue;
            }
            if (!keyFilter.text().isEmpty() || !valueFilter.text().isEmpty()) {
                auto matches = [&](const QString& value, const QString& filter) {
                    return filter.isEmpty() ||
                           (exact.isChecked() ? value.compare(filter, Qt::CaseInsensitive) == 0
                                              : value.contains(filter, Qt::CaseInsensitive));
                };
                const auto& pairs = draft->document().entities()[row].pairs;
                if (std::none_of(pairs.begin(), pairs.end(), [&](const MapPair& pair) {
                        return matches(draft->display(pair.key), keyFilter.text()) &&
                               matches(draft->display(pair.value), valueFilter.text());
                    }))
                    continue;
            }
            const int pos = table.rowCount();
            table.insertRow(pos);
            const QStringList values{entry.classname, entry.targetname, draft->firstValue(id, "target"),
                                     invisible ? uiText("隐藏") : uiText("显示")};
            for (int column = 0; column < values.size(); ++column)
                table.setItem(pos, column, new QTableWidgetItem(values[column]));
            table.item(pos, 0)->setData(Qt::UserRole, id);
            if (id == previous)
                next = pos;
        }
        if (table.rowCount())
            table.selectRow(next);
    };
    auto buttons = [&] {
        const int id = selected();
        const bool world = id >= 0 && draft->firstValue(id, "classname") == "worldspawn";
        for (auto* button : {&mark, &locate, &props, &hide, &reveal, &erase})
            button->setEnabled(id >= 0);
        hide.setEnabled(id >= 0 && !world && !editor->isEntityHidden(id));
        reveal.setEnabled(id >= 0 && editor->isEntityHidden(id));
        erase.setEnabled(id >= 0 && !world && draft->editable(id));
    };
    connect(&table, &QTableWidget::itemSelectionChanged, &dialog, buttons);
    for (auto* button : {&mark, &locate})
        connect(button, &QPushButton::clicked, &dialog, [&, button] {
            tabs.setCurrentWidget(editor);
            editor->locateEntity(selected(), button == &locate);
            dialog.accept();
        });
    connect(&props, &QPushButton::clicked, &dialog, [&] {
        showMapProperties(selected());
        refresh();
    });
    connect(&table, &QTableWidget::cellDoubleClicked, &dialog, [&] { props.click(); });
    for (auto* button : {&hide, &reveal})
        connect(button, &QPushButton::clicked, &dialog, [&, button] {
            editor->setEntityHidden(selected(), button == &hide);
            refresh();
        });
    connect(&erase, &QPushButton::clicked, &dialog, [&] {
        const int id = selected();
        if (QMessageBox::question(&dialog, uiText("删除实体"), uiText("从草稿中删除所选实体？可撤销。")) != QMessageBox::Yes)
            return;
        if (!studio.activeDraft() || studio.activeDraft()->documentId() != document) {
            dialog.reject();
            return;
        }
        auto result = draft->removeEntity(id);
        if (!result) {
            QMessageBox::warning(&dialog, uiText("删除实体"), result.error().message);
            return;
        }
        studio.refreshDraft();
        refresh();
    });
    connect(&kind, &QComboBox::currentIndexChanged, &dialog, refresh);
    for (auto* field : {&query, &keyFilter, &valueFilter})
        connect(field, &QLineEdit::textChanged, &dialog, refresh);
    connect(&exact, &QCheckBox::toggled, &dialog, refresh);
    connect(&hidden, &QCheckBox::toggled, &dialog, refresh);
    userPreferences::remember(kind, "editor/report/entityKind");
    userPreferences::remember(hidden, "editor/report/includeHidden");
    userPreferences::remember(exact, "editor/report/exact");
    refresh();
    buttons();
    closeButton(layout, dialog);
    dialog.exec();
}
void Window::recordOperation(const QString& operation) {
    const auto key = "editor/statistics/" + operation;
    settings.setValue(key, settings.value(key).toLongLong() + 1);
}
void Window::showOperationStatistics() {
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("操作统计"));
    QVBoxLayout layout(&dialog);
    layout.addWidget(new QLabel(uiText("本机累计成功完成的操作次数")));
    QTableWidget table;
    columns(table, {uiText("操作"), uiText("次数")});
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
    const QList<QPair<QString, QString>> operations{
        {"solid", uiText("创建固体")}, {"solidEntity", uiText("创建固体实体")}, {"point", uiText("创建点实体")},
        {"merge", uiText("合并固体")}, {"mergePreservingShape", uiText("保形合并")}, {"carve", uiText("雕刻固体")},
        {"hollow", uiText("挖空固体")}, {"clip", uiText("固体剪切")},
        {"path", uiText("创建路径")},  {"decal", uiText("放置贴花")},           {"export", uiText("导出 MAP 副本")}};
    for (const auto& [key, label] : operations) {
        const int row = table.rowCount();
        table.insertRow(row);
        table.setItem(row, 0, new QTableWidgetItem(label));
        table.setItem(row, 1, new QTableWidgetItem(settings.value("editor/statistics/" + key, "0").toString()));
    }
    layout.addWidget(&table);
    closeButton(layout, dialog);
    dialog.resize(QSize(390, 380).boundedTo(screen()->availableGeometry().size() - QSize(24, 64)));
    dialog.exec();
}
} // namespace gams
