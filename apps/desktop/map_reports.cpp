#include "ui_language.h"
#include "user_preferences.h"
#include "map_editor.h"
#include "window.h"
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QMessageBox>
#include <QScreen>
#include <QTabWidget>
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
    // This explicit audit also checks helper sprites that the viewports skip.
    MapModels audit;
    QFutureWatcher<FgdAssetCache> scan;
    auto inspect = [&] {
        audit.roots = models.roots;
        audit.installedRoots = models.installedRoots;
        audit.preloadFgdAssets(studio.fgdPaths());
        scan.setFuture(audit.preloadLocalFgdAssets(studio.catalog()));
    };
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
        const auto future = scan.future();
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
    connect(&fgdPreload, &QFutureWatcherBase::started, &dialog, inspect);
    connect(&scan, &QFutureWatcherBase::started, &dialog, update);
    connect(&scan, &QFutureWatcherBase::finished, &dialog, update);
    inspect();
    update();
    dialog.exec();
}

namespace {
class EntityReportPage final : public QWidget {
    EntityStudio& studio;
    MapEditor* editor;
    QTabWidget& pages;
    std::function<void(int)> properties;
    QUuid document;
    quint64 revision{};
    QVBoxLayout layout{this};
    QHBoxLayout heading, filters, fields, actions;
    QLabel count, breakdown;
    QComboBox kind, classFilter;
    QLineEdit query, keyFilter, valueFilter;
    QCheckBox hidden{uiText("包括隐藏对象")}, exact{uiText("精确匹配")};
    QTableWidget table;
    QPushButton mark{uiText("标记")}, locate{uiText("转到")}, props{uiText("属性…")},
        hide{uiText("隐藏")}, reveal{uiText("取消隐藏")}, erase{uiText("删除…")};
    QDialogButtonBox close{QDialogButtonBox::Close};

    int selected() const {
        auto* item = table.item(table.currentRow(), 0);
        return item ? item->data(Qt::UserRole).toInt() : -1;
    }
    void buttons() {
        auto* draft = studio.activeDraft();
        if (!draft) return;
        const int id = selected();
        const bool world = id >= 0 && draft->firstValue(id, "classname") == "worldspawn";
        for (auto* button : {&mark, &locate, &props, &hide, &reveal, &erase})
            button->setEnabled(id >= 0);
        hide.setEnabled(id >= 0 && !world && !editor->isEntityHidden(id));
        reveal.setEnabled(id >= 0 && editor->isEntityHidden(id));
        erase.setEnabled(id >= 0 && !world && draft->editable(id));
    }
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        refresh();
    }

  public:
    void refresh() {
        auto* draft = studio.activeDraft();
        if (!draft) {
            table.setRowCount(0);
            setEnabled(false);
            return;
        }
        setEnabled(!editor->walkingPosition());
        const int previous = selected();
        table.setRowCount(0);
        if (document != draft->documentId() || revision != draft->revision()) {
            document = draft->documentId();
            revision = draft->revision();
            QStringList classes;
            for (const auto& entry : studio.entityIndex().entities)
                if (!entry.classname.isEmpty()) classes << entry.classname;
            classes.removeDuplicates();
            classes.sort(Qt::CaseInsensitive);
            const QSignalBlocker guard(&classFilter);
            const auto previousClass = classFilter.currentData();
            classFilter.clear();
            classFilter.addItem(uiText("全部类名"));
            for (const auto& name : classes) classFilter.addItem(name,name);
            classFilter.setCurrentIndex(qMax(0,classFilter.findData(previousClass)));
        }
        const auto& index = studio.entityIndex();
        const auto classname = classFilter.currentData().toString();
        int points = 0, solids = 0;
        int next = 0;
        for (int row = 0; row < index.entities.size(); ++row) {
            const auto& entry = index.entities[row];
            if (!classname.isEmpty() && entry.classname != classname) continue;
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
            points += entry.kind == "Point";
            solids += entry.kind == "Solid";
            table.insertRow(pos);
            const QStringList values{entry.classname, entry.targetname, draft->firstValue(id, "target"),
                                     invisible ? uiText("隐藏") : uiText("显示")};
            for (int column = 0; column < values.size(); ++column) {
                table.setItem(pos, column, new QTableWidgetItem(values[column]));
                table.item(pos,column)->setToolTip(values[column].toHtmlEscaped());
            }
            table.item(pos,3)->setTextAlignment(Qt::AlignCenter);
            table.item(pos, 0)->setData(Qt::UserRole, id);
            if (id == previous)
                next = pos;
        }
        count.setText(uiText("显示 %1 / 共 %2 个实体").arg(table.rowCount()).arg(index.entities.size()));
        breakdown.setText(uiText("点实体 %1　固体实体 %2　其他 %3").arg(points).arg(solids)
                          .arg(table.rowCount()-points-solids));
        if (table.rowCount())
            table.selectRow(next);
        buttons();
    }
    EntityReportPage(EntityStudio& source, MapEditor* map, QTabWidget& manager, std::function<void(int)> edit)
        : studio(source), editor(map), pages(manager), properties(std::move(edit)) {
        layout.setSpacing(10);
        count.setObjectName("reportEntityCount");
        auto titleFont = count.font();
        titleFont.setBold(true);
        count.setFont(titleFont);
        heading.addWidget(&count,1);
        breakdown.setObjectName("reportEntityTypes");
        heading.addWidget(&breakdown);
        layout.addLayout(&heading);
        kind.setObjectName("reportEntityKind");
        kind.addItems({uiText("全部实体"), uiText("点实体"), uiText("固体实体")});
        classFilter.setObjectName("reportClassFilter");
        classFilter.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        classFilter.setMinimumContentsLength(13);
        query.setObjectName("entitySearch");
        query.setClearButtonEnabled(true);
        query.setPlaceholderText(uiText("搜索类名、键或值"));
        hidden.setObjectName("includeHiddenEntities");
        hidden.setChecked(true);
        filters.addWidget(&kind);
        filters.addWidget(&classFilter,2);
        filters.addWidget(&query,3);
        filters.addWidget(&hidden);
        layout.addLayout(&filters);
        keyFilter.setClearButtonEnabled(true);
        valueFilter.setClearButtonEnabled(true);
        keyFilter.setPlaceholderText(uiText("属性名"));
        valueFilter.setPlaceholderText(uiText("属性值"));
        fields.addWidget(&keyFilter,1);
        fields.addWidget(new QLabel("="));
        fields.addWidget(&valueFilter,1);
        fields.addWidget(&exact);
        layout.addLayout(&fields);
        columns(table, {uiText("类"), uiText("名称"), uiText("目标"), uiText("可见性")});
        table.setObjectName("reportEntities");
        table.verticalHeader()->setDefaultSectionSize(qMax(25,table.fontMetrics().height()+8));
        table.horizontalHeader()->setSectionResizeMode(3,QHeaderView::ResizeToContents);
        table.horizontalHeader()->setMinimumSectionSize(84);
        table.setAlternatingRowColors(true);
        table.setShowGrid(false);
        table.setWordWrap(false);
        table.setEditTriggers(QAbstractItemView::NoEditTriggers);
        layout.addWidget(&table,1);
        layout.addLayout(&actions);
        auto* editFields = new QPushButton(uiText("批量编辑"));
        editFields->setObjectName("editEntityFields");
        actions.addWidget(editFields);
        connect(editFields, &QPushButton::clicked, this, [this] {
            const int id = selected();
            pages.setCurrentIndex(1);
            if (id >= 0) studio.selectEntity(id);
        });
        for (auto* button : {&mark, &locate, &props}) actions.addWidget(button);
        actions.addStretch();
        for (auto* button : {&hide, &reveal, &erase}) actions.addWidget(button);
        actions.addSpacing(12);
        close.button(QDialogButtonBox::Close)->setText(uiText("关闭"));
        actions.addWidget(&close);
        connect(&close,&QDialogButtonBox::rejected,this,[this] { window()->close(); });
        connect(&table, &QTableWidget::itemSelectionChanged, this, &EntityReportPage::buttons);
        for (auto* button : {&mark, &locate})
            connect(button, &QPushButton::clicked, this, [this, button] {
                editor->locateEntity(selected(), button == &locate);
                window()->close();
            });
        connect(&props, &QPushButton::clicked, this, [this] {
            properties(selected());
            refresh();
        });
        connect(&table, &QTableWidget::cellDoubleClicked, this, [this] { props.click(); });
        for (auto* button : {&hide, &reveal})
            connect(button, &QPushButton::clicked, this, [this, button] {
                editor->setEntityHidden(selected(), button == &hide);
                refresh();
            });
        connect(&erase, &QPushButton::clicked, this, [this] {
            const int id = selected();
            const auto original = document;
            const auto before = revision;
            if (QMessageBox::question(this, uiText("删除实体"), uiText("从草稿中删除所选实体？可撤销。")) != QMessageBox::Yes)
                return;
            if (!studio.activeDraft() || studio.activeDraft()->documentId() != original || studio.activeDraft()->revision() != before) {
                refresh();
                return;
            }
            auto result = studio.activeDraft()->removeEntity(id);
            if (!result) {
                QMessageBox::warning(this, uiText("删除实体"), result.error().message);
                return;
            }
            studio.refreshDraft();
            refresh();
        });
        connect(&kind, &QComboBox::currentIndexChanged, this, &EntityReportPage::refresh);
        connect(&classFilter, &QComboBox::currentIndexChanged, this, &EntityReportPage::refresh);
        for (auto* field : {&query, &keyFilter, &valueFilter})
            connect(field, &QLineEdit::textChanged, this, &EntityReportPage::refresh);
        connect(&exact, &QCheckBox::toggled, this, &EntityReportPage::refresh);
        connect(&hidden, &QCheckBox::toggled, this, &EntityReportPage::refresh);
        userPreferences::remember(kind, "editor/report/entityKind");
        userPreferences::remember(hidden, "editor/report/includeHidden");
        userPreferences::remember(exact, "editor/report/exact");
    }
};
} // namespace

void Window::setupEntityManager() {
    auto* pages = new QTabWidget;
    pages->setObjectName("entityManager");
    auto* report = new EntityReportPage(studio, editor, *pages, [this, pages](int id) {
        showMapProperties(id, pages);
    });
    pages->addTab(report, uiText("实体报告"));
    // Keep the tab alive when the Window-owned studio is destroyed. Removing the
    // current tab during teardown would show the report against a dying draft.
    auto* batch = new QWidget;
    auto* batchLayout = new QVBoxLayout(batch);
    batchLayout->setContentsMargins(0, 0, 0, 0);
    batchLayout->addWidget(&studio);
    pages->addTab(batch, uiText("批量编辑"));
    addToolWindow(pages, uiText("实体管理"));
    refreshEntityReport = [report] { if (report->isVisible()) report->refresh(); };
}
} // namespace gams
