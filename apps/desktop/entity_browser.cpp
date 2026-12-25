#include "entity_browser.h"
#include "bsp_assets.h"
#include "bsp_page.h"
#include "bsp_data.h"
#include "bsp_report.h"
#include "bsp_transfer.h"
#include "bsp_view.h"
#include "ui_language.h"
#include "user_preferences.h"
#include "viewport_layout.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTextDocument>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
void browseTextures(QWidget* parent, const BspTextures& textures) {
    QDialog dialog(parent);
    dialog.setObjectName("bspTextureBrowser");
    dialog.setWindowTitle(uiText("纹理浏览器"));
    dialog.resize(720, 480);
    QVBoxLayout layout(&dialog);
    QLineEdit filter;
    filter.setPlaceholderText(uiText("按纹理名称筛选"));
    layout.addWidget(&filter);
    QHBoxLayout row;
    layout.addLayout(&row);
    QListWidget list;
    list.setObjectName("bspTextureNames");
    list.setAlternatingRowColors(true);
    row.addWidget(&list, 1);
    QLabel preview, info;
    preview.setAlignment(Qt::AlignCenter);
    preview.setMinimumSize(280, 280);
    preview.setObjectName("bspTexturePreview");
    row.addWidget(&preview, 2);
    info.setWordWrap(true);
    info.setTextFormat(Qt::PlainText);
    info.setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout.addWidget(&info);
    auto names = textures.sizes.keys();
    names.sort();
    for (const auto& name : names) {
        auto* item = new QListWidgetItem(name, &list);
        if (!textures.images.contains(name))
            item->setText(name + " · " + uiText("缺失"));
        item->setData(Qt::UserRole, name);
    }
    QObject::connect(&filter, &QLineEdit::textChanged, &dialog, [&](const QString& text) {
        int first = -1;
        for (int i = 0; i < list.count(); ++i) {
            const bool match = list.item(i)->text().contains(text, Qt::CaseInsensitive);
            list.item(i)->setHidden(!match);
            if (match && first < 0)
                first = i;
        }
        list.setCurrentRow(first);
    });
    QObject::connect(&list, &QListWidget::currentItemChanged, &dialog, [&](QListWidgetItem* item) {
        preview.clear();
        info.clear();
        if (!item)
            return;
        const auto name = item->data(Qt::UserRole).toString();
        const auto size = textures.sizes.value(name);
        const auto image = textures.images.value(name);
        const auto source = image.isNull() ? uiText("缺失") : textures.archives.value(name, uiText("已内嵌"));
        info.setText(QString("%1 · %2 × %3 · %4").arg(name).arg(size.width()).arg(size.height()).arg(source));
        if (image.isNull())
            preview.setText(uiText("缺失"));
        else
            preview.setPixmap(QPixmap::fromImage(
                image.scaled(380, 360, Qt::KeepAspectRatio,
                             image.width() > 380 ? Qt::SmoothTransformation : Qt::FastTransformation)));
    });
    list.setCurrentRow(0);
    dialog.exec();
}

void addFlightSpeed(QBoxLayout* options, BspView* view) {
    auto* speed = new QSpinBox;
    speed->setObjectName("bspFlightSpeed");
    speed->setAccessibleName(uiText("飞行速度"));
    speed->setToolTip(uiText("WASD 和 Q/E 的移动速度，单位为地图单位/秒。默认 320，按住 Shift 加速。"));
    speed->setRange(BspView::minFlightSpeed, BspView::maxFlightSpeed);
    speed->setSingleStep(32);
    speed->setSuffix(" u/s");
    speed->setValue(BspView::defaultFlightSpeed);
    userPreferences::rememberNumber(*speed, "editor/bsp/flightSpeed");
    view->setFlightSpeed(speed->value());
    QObject::connect(speed, &QSpinBox::valueChanged, view, &BspView::setFlightSpeed);
    auto* speedLabel = new QLabel(uiText("飞行速度"));
    speedLabel->setBuddy(speed);
    speedLabel->setToolTip(speed->toolTip());
    auto* movement = new QHBoxLayout;
    movement->addWidget(speedLabel);
    movement->addWidget(speed);
    options->addLayout(movement);
}

void addTextureTools(QHBoxLayout* bar, BspView* view, const QString& path, const BspProfile& profile,
                     const QJsonArray& records, const std::function<void()>& refreshFields,
                     QBoxLayout* options = nullptr) {
    if (!options) options = bar;
    auto* textured = new QCheckBox(uiText("纹理"));
    textured->setObjectName("bspTextured");
    textured->setChecked(true);
    options->addWidget(textured);
    QObject::connect(textured, &QCheckBox::toggled, view, &BspView::setTextured);
    auto* names = new QCheckBox(uiText("实体名称"));
    names->setObjectName("bspLabels");
    names->setChecked(true);
    options->addWidget(names);
    QObject::connect(names, &QCheckBox::toggled, view, &BspView::setLabelsVisible);
    auto* distance = new QSpinBox;
    distance->setObjectName("bspLabelDistance");
    distance->setAccessibleName(uiText("实体名称显示距离"));
    distance->setToolTip(uiText("名称和选中坐标轴的显示距离，单位为地图单位。默认 512，0 为无限。"));
    distance->setRange(0, 65536);
    distance->setSingleStep(64);
    distance->setSpecialValueText(uiText("无限"));
    distance->setValue(BspView::defaultLabelDistance);
    userPreferences::rememberNumber(*distance, "editor/bsp/labelDistance");
    view->setLabelDistance(distance->value());
    QObject::connect(distance, &QSpinBox::valueChanged, view, &BspView::setLabelDistance);
    auto* caption = new QLabel(uiText("距离"));
    caption->setBuddy(distance);
    caption->setToolTip(distance->toolTip());
    auto* range = new QHBoxLayout;
    range->addWidget(caption);
    range->addWidget(distance);
    options->addLayout(range);
    auto* pvs = new QCheckBox("PVS");
    pvs->setObjectName("bspPvs");
    pvs->setEnabled(view->hasPvs());
    pvs->setToolTip(view->hasPvs() ? uiText("按当前叶区筛选世界面。透视查看时请关闭。") :
                                      uiText("此 BSP 没有可用的 VIS 数据"));
    if (view->hasPvs()) userPreferences::remember(*pvs,"editor/bsp/pvs");
    view->setPvs(pvs->isChecked());
    QObject::connect(pvs,&QCheckBox::toggled,view,&BspView::setPvs);
    options->addWidget(pvs);
    auto* triggers = new QCheckBox(uiText("触发区域"));
    triggers->setObjectName("bspTriggers");
    triggers->setChecked(true);
    options->addWidget(triggers);
    QObject::connect(triggers, &QCheckBox::toggled, view, &BspView::setTriggersVisible);
    auto* links = new QCheckBox(uiText("显示实体目标连线"));
    links->setObjectName("bspTargetLinks");
    links->setChecked(true);
    userPreferences::remember(*links,"editor/bsp/targetLinks");
    view->setTargetLinksVisible(links->isChecked());
    QObject::connect(links,&QCheckBox::toggled,view,&BspView::setTargetLinksVisible);
    options->addWidget(links);
    auto* open = new QPushButton(uiText("加载 WAD…"));
    open->setObjectName("bspLoadWad");
    open->setAutoDefault(false);
    bar->addWidget(open);
    auto* browse = new QPushButton;
    browse->setAutoDefault(false);
    browse->setObjectName("bspBrowseTextures");
    bar->addWidget(browse);
    auto* assets = new QLabel("FGD / MDL / SPR …");
    assets->setObjectName("bspAssetStatus");
    assets->setTextFormat(Qt::PlainText);
    assets->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    bar->addWidget(assets);
    auto* loader = new QFutureWatcher<std::shared_ptr<BspAssets>>(view);
    QObject::connect(loader, &QFutureWatcherBase::finished, view, [view, assets, loader, refreshFields] {
        const auto data = loader->result();
        view->setAssets(data);
        assets->setText(QString("FGD %1   MDL %2   SPR %3")
                            .arg(data->paths.size())
                            .arg(data->mdlCount)
                            .arg(data->spriteCount));
        assets->setToolTip(Qt::convertFromPlainText(
            (data->paths + data->models.roots + data->models.installedRoots + data->errors).join('\n')));
        refreshFields();
    });
    loader->setFuture(QtConcurrent::run([profile, path, records, points = view->source().points] {
        return BspAssets::load(profile, path, records, points);
    }));
    auto* status = new QLabel;
    status->setObjectName("bspTextureStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setMinimumWidth(90);
    bar->addWidget(status, 1);
    auto refresh = [view, browse] {
        const auto& t = view->materials();
        browse->setText(uiText("纹理浏览器") + QString("  %1 / %2").arg(t.images.size()).arg(t.sizes.size()));
    };
    refresh();
    QObject::connect(browse, &QPushButton::clicked, view, [view] {
        browseTextures(view->window(), view->materials());
        if (view->flying())
            view->setFocus();
    });
    using Images = QPair<BspTextures, QStringList>;
    auto* watcher = new QFutureWatcher<Images>(view);
    QObject::connect(watcher, &QFutureWatcher<Images>::finished, view, [=] {
        auto result = watcher->result();
        view->setMaterials(std::move(result.first));
        refresh();
        open->setEnabled(true);
        browse->setEnabled(true);
        status->setText(result.second.value(0));
        open->setToolTip(result.second.mid(0, 8).join('\n'));
    });
    auto resources = profile.resources;
    resources.insert("wads", resources.value("wads").toStringList() + profile.wads);
    auto load = [=](const QStringList& files) {
        open->setEnabled(false);
        browse->setEnabled(false);
        status->setText(uiText("正在加载纹理…"));
        watcher->setFuture(QtConcurrent::run([textures = view->materials(), path, resources, files]() mutable {
            const bool manual = !files.isEmpty();
            const auto paths = manual ? files : textures.findWads(path, resources);
            auto issues = textures.loadWads(paths, manual);
            return Images{std::move(textures), std::move(issues)};
        }));
    };
    QObject::connect(open, &QPushButton::clicked, view, [=] {
        const auto files = QFileDialog::getOpenFileNames(view, uiText("加载 WAD…"),
                                                         QFileInfo(path).absolutePath(), "WAD3 (*.wad)");
        if (!files.isEmpty())
            load(files);
        if (view->flying())
            view->setFocus();
    });
    if (view->materials().images.size() < view->materials().sizes.size())
        load({});
}
} // namespace
EntityBrowser::EntityBrowser(QWidget* parent) : QDialog(parent) {
    setWindowTitle(uiText("BSP 实体浏览器"));
    resize(900, 550);
    auto* layout = new QVBoxLayout(this);
    identity.setTextInteractionFlags(Qt::TextSelectableByMouse);
    identity.setWordWrap(true);
    identity.setObjectName("entityIdentity");
    layout->addWidget(&identity);
    auto* count = new QLabel;
    count->setObjectName("bspEntityCount");
    layout->addWidget(count);
    auto* tools = new QHBoxLayout;
    layout->addLayout(tools);
    auto* search = new QLineEdit;
    search->setObjectName("bspSearch");
    search->setPlaceholderText(uiText("搜索类名、字段或值"));
    tools->addWidget(search, 1);
    auto* copy = new QPushButton(uiText("复制实体到 MAP"));
    copy->setObjectName("copyBspEntities");
    copy->setAutoDefault(false);
    tools->addWidget(copy);
    connect(copy, &QPushButton::clicked, this, &EntityBrowser::copyEntities);
    search->setClearButtonEnabled(true);
    connect(search, &QLineEdit::textChanged, this, &EntityBrowser::filterEntities);
    auto* split = new QSplitter(this);
    layout->addWidget(split);
    entities.setObjectName("entityList");
    entities.setSelectionMode(QAbstractItemView::ExtendedSelection);
    auto* shortcut = new QShortcut(QKeySequence::Copy, &entities);
    shortcut->setContext(Qt::WidgetShortcut);
    connect(shortcut, &QShortcut::activated, this, &EntityBrowser::copyEntities);
    entities.setAlternatingRowColors(true);
    split->addWidget(&entities);
    auto* details = new QWidget(split);
    auto* pane = new QVBoxLayout(details);
    auto* heading = new QLabel(uiText("实体属性"), details);
    heading->setObjectName("bspPropertyTitle");
    heading->setTextFormat(Qt::PlainText);
    heading->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pane->addWidget(heading);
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
    pane->addWidget(&properties, 3);
    auto* caption = new QLabel(uiText("属性值"), details);
    caption->setTextFormat(Qt::PlainText);
    caption->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pane->addWidget(caption);
    auto* value = new QPlainTextEdit(details);
    value->setObjectName("bspPropertyValue");
    value->setAccessibleName(uiText("属性值"));
    value->setReadOnly(true);
    value->setTabChangesFocus(true);
    value->setFixedHeight(3 * value->fontMetrics().lineSpacing() + 12);
    caption->setBuddy(value);
    pane->addWidget(value);
    connect(properties.model(), &QAbstractItemModel::modelReset, value, [caption, value] {
        caption->setText(uiText("属性值"));
        value->clear();
    });
    connect(&properties, &QTableWidget::currentCellChanged, value, [this, caption, value](int row) {
        const auto* key = properties.item(row, 0);
        caption->setText(key ? uiText("属性值") + "   ·   " + key->text() : uiText("属性值"));
        const auto* item = properties.item(row, 1);
        value->setPlainText(item ? item->text() : QString{});
    });
    pane->addWidget(new QLabel(uiText("所选字段的引用关系"), details));
    links.setObjectName("entityLinks");
    pane->addWidget(&links, 1);
    split->setStretchFactor(1, 2);
    feedback.setObjectName("bspCopyStatus");
    feedback.setTextFormat(Qt::PlainText);
    feedback.setWordWrap(true);
    feedback.setStyleSheet("QLabel { color: palette(text); font-weight: bold; }");
    layout->addWidget(&feedback);
    connect(&entities, &QListWidget::currentRowChanged, this, &EntityBrowser::showProperties);
    connect(&entities, &QListWidget::currentRowChanged, heading, [this, heading](int row) {
        const auto* item = entities.item(row);
        heading->setText(item ? item->text() : uiText("实体属性"));
        heading->setToolTip(Qt::convertFromPlainText(heading->text()));
    });
    auto syncSelection = [this] {
        if (!view) return;
        QSet<int> rows;
        for (auto* item : entities.selectedItems())
            if (!item->isHidden()) rows.insert(entities.row(item));
        view->select(entities.currentRow(),rows);
    };
    connect(&entities,&QListWidget::currentRowChanged,this,syncSelection);
    connect(&entities,&QListWidget::itemSelectionChanged,this,syncSelection);
    connect(&entities, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!view)
            return;
        if (view->locate(entities.row(item)))
            feedback.clear();
        else
            feedback.setText(uiText("该实体没有可定位的坐标或模型。"));
    });
    connect(&properties, &QTableWidget::currentCellChanged, this, [this](int row) { showLinks(row); });
    connect(&links, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        const int index = item->data(Qt::UserRole).toInt();
        const int pair = item->data(Qt::UserRole + 1).toInt();
        if (locate(digest, index) && pair >= 0)
            properties.setCurrentCell(pair, 0);
    });
}

void EntityBrowser::filterEntities() {
    const auto query = findChild<QLineEdit*>("bspSearch")->text();
    const auto* classes = findChild<QComboBox*>("bspClassFilter");
    const auto cls = classes ? classes->currentData().toString() : QString{};
    const auto key = classes ? findChild<QLineEdit*>("bspKey")->text() : QString{};
    const auto value = classes ? findChild<QLineEdit*>("bspValue")->text() : QString{};
    const bool partial = !classes || findChild<QCheckBox*>("bspPartial")->isChecked();
    const bool invert = classes && findChild<QCheckBox*>("bspInvert")->isChecked();
    const auto matches = [partial](const QString& text, const QString& pattern) {
        return pattern.isEmpty() || (partial ? text.contains(pattern,Qt::CaseInsensitive)
                                             : text.compare(pattern,Qt::CaseInsensitive)==0);
    };
    int first = -1, shown = 0;
    for (int i = 0; i < entities.count(); ++i) {
        const auto record = records.at(i).toObject();
        auto* item = entities.item(i);
        bool found = item->text().contains(query,Qt::CaseInsensitive);
        bool pairMatch = key.isEmpty() && value.isEmpty();
        if (!found || !pairMatch) {
            for (const auto& entry : record.value("pairs").toArray()) {
                const auto pair = entry.toArray();
                const auto k = bspDisplayField(pair.at(0).toString());
                const auto v = bspDisplayField(pair.at(1).toString());
                found |= k.contains(query,Qt::CaseInsensitive) || v.contains(query,Qt::CaseInsensitive);
                // A key and its value must belong to the same pair, even for repeated keys.
                pairMatch |= matches(k,key) && matches(v,value);
                if (found && pairMatch) break;
            }
        }
        const bool match = found && (cls.isEmpty() || record.value("classname").toString()==cls) &&
                           ((key.isEmpty() && value.isEmpty()) || pairMatch != invert);
        item->setHidden(!match);
        if (match) {
            if (first < 0) first = i;
            ++shown;
        }
    }
    findChild<QLabel*>("bspEntityCount")->setText(uiText("显示 %1 / 共 %2 个实体").arg(shown).arg(entities.count()));
    entities.setCurrentRow(first,QItemSelectionModel::ClearAndSelect);
}

void EntityBrowser::clearFilters() {
    auto* search = findChild<QLineEdit*>("bspSearch");
    if (auto* classes = findChild<QComboBox*>("bspClassFilter")) {
        auto* key = findChild<QLineEdit*>("bspKey");
        auto* value = findChild<QLineEdit*>("bspValue");
        auto* invert = findChild<QCheckBox*>("bspInvert");
        const QSignalBlocker a(classes), b(key), c(value), d(invert), e(search);
        classes->setCurrentIndex(0);
        key->clear();
        value->clear();
        invert->setChecked(false);
        search->clear();
    } else {
        search->clear();
        return;
    }
    filterEntities();
}

void EntityBrowser::setupReport() {
    identity.hide();
    auto* column = static_cast<QVBoxLayout*>(layout());
    column->setContentsMargins(10,5,10,10);
    column->setSpacing(7);
    auto* split = findChild<QSplitter*>();
    auto* details = split->widget(1);
    details->layout()->setContentsMargins(0,0,0,0);
    details->hide();
    properties.setColumnWidth(0,146);
    properties.verticalHeader()->setDefaultSectionSize(25);
    entities.setToolTip(uiText("单击选择，双击定位，Ctrl+C 复制。"));
    entities.setUniformItemSizes(true);
    entities.setTextElideMode(Qt::ElideMiddle);
    entities.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* count = findChild<QLabel*>("bspEntityCount");
    auto* toggle = new QPushButton(uiText("实体属性"));
    toggle->setObjectName("bspDetails");
    toggle->setAutoDefault(false);
    toggle->setCheckable(true);
    auto* heading = new QHBoxLayout;
    column->removeWidget(count);
    heading->addWidget(count,1);
    heading->addWidget(toggle);
    column->insertLayout(1,heading);
    auto* filters = new QWidget;
    auto* fields = new QVBoxLayout(filters);
    fields->setContentsMargins(0,0,0,0);
    auto* classes = new QComboBox;
    classes->setObjectName("bspClassFilter");
    classes->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    classes->addItem(uiText("全部类名"));
    QSet<QString> names;
    for (const auto& record : records) names.insert(record.toObject().value("classname").toString());
    auto sorted = names.values();
    sorted.sort(Qt::CaseInsensitive);
    for (const auto& name : sorted) if (!name.isEmpty()) classes->addItem(name,name);
    fields->addWidget(classes);
    auto* pair = new QHBoxLayout;
    auto field = [&](const char* id, const QString& text) {
        auto* entry = new QLineEdit;
        entry->setObjectName(id);
        entry->setPlaceholderText(text);
        entry->setClearButtonEnabled(true);
        connect(entry,&QLineEdit::textChanged,this,&EntityBrowser::filterEntities);
        pair->addWidget(entry,1);
    };
    field("bspKey",uiText("属性名"));
    pair->addWidget(new QLabel("="));
    field("bspValue",uiText("属性值"));
    fields->addLayout(pair);
    auto* flags = new QHBoxLayout;
    auto* partial = new QCheckBox(uiText("部分匹配"));
    partial->setObjectName("bspPartial");
    partial->setChecked(true);
    auto* invert = new QCheckBox(uiText("排除匹配"));
    invert->setObjectName("bspInvert");
    flags->addWidget(partial);
    flags->addWidget(invert);
    flags->addStretch();
    auto* clear = new QPushButton(uiText("清除筛选"));
    clear->setAutoDefault(false);
    clear->setObjectName("bspResetFilters");
    flags->addWidget(clear);
    fields->addLayout(flags);
    column->insertWidget(column->indexOf(split)+1,filters);
    column->setStretch(column->indexOf(split),1);
    connect(toggle,&QPushButton::toggled,this,[this,filters,details,toggle](bool on) {
        if (auto* report = dynamic_cast<BspReport*>(parentWidget())) report->setDetails(on);
        entities.setVisible(!on);
        filters->setVisible(!on);
        details->setVisible(on);
        toggle->setText(on ? uiText("实体列表") : uiText("实体属性"));
    });
    connect(classes,&QComboBox::currentIndexChanged,this,&EntityBrowser::filterEntities);
    connect(partial,&QCheckBox::toggled,this,&EntityBrowser::filterEntities);
    connect(invert,&QCheckBox::toggled,this,&EntityBrowser::filterEntities);
    connect(clear,&QPushButton::clicked,this,&EntityBrowser::clearFilters);
}

BspPage::BspPage(const QString& file, const BspSource& source, const BspProfile& profile, QWidget* parent,
                 QString shapeLibraryDirectory)
    : QMainWindow(parent, Qt::Widget), path(file) {
    setWindowFlags(Qt::Widget);
    setObjectName("bspPage");
    const auto title = QFileInfo(path).fileName() + " · " + uiText("BSP 只读");
    setWindowTitle(studioTitle() + " - [" + title + "]");
    perspective = new BspView(source,nullptr);
    auto* dock = new BspReport(perspective);
    auto* panel = new EntityBrowser(dock);
    panel->setWindowFlags(Qt::Widget);
    panel->setObjectName("bspBrowser");
    dock->setWidget(panel);
    connect(dock->toggle,&QAction::toggled,this,[this,dock](bool show) {
        dock->setVisible(show && normalLayout.isEmpty());
        if (!show) perspective->setFocus();
    });

    panel->setupBspSelection(perspective, shapeLibraryDirectory);
    layout = new ViewportLayout(perspective, this);
    setCentralWidget(layout);
    layout->setDocumentTitle(title, false);
    panel->setGraph(source.graph);
    panel->setupReport();
    dock->setToolTip(source.graph.value("bsp_sha256").toString());

    auto* toolbar = addToolBar(uiText("BSP 只读"));
    toolbar->setObjectName("bspViewTools");
    toolbar->setFloatable(false);
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    toolbar->setStyleSheet(R"(
        QToolBar { background:#1a2029; border:0; spacing:6px; padding:3px 6px; }
        QToolBar QLabel { color:#bdcede; }
        QToolBar QPushButton, QToolBar QToolButton { background:#273648; color:#e3edf9;
            padding:5px 10px; border:0; border-radius:3px; }
        QToolBar QToolButton::menu-indicator { width:0; }
        QToolBar QPushButton:hover, QToolBar QToolButton:hover { background:#354b65; }
        QToolBar QPushButton:checked, QToolBar QToolButton:checked { background:#235781; color:white; }
    )");
    toolbar->addAction(dock->toggle);
    auto* graph = toolbar->addAction(uiText("实体关联图"), panel, [panel, shapeLibraryDirectory] {
        panel->showBspGraph(shapeLibraryDirectory);
    });
    graph->setObjectName("bspEntityGraph");
    auto* controls = new QWidget;
    auto* line = new QHBoxLayout(controls);
    line->setContentsMargins(2, 0, 2, 0);
    toolbar->addWidget(controls);
    auto* fly = new QPushButton(uiText("自由浏览"));
    fly->setObjectName("bspFreeFlight");
    fly->setCheckable(true);
    line->addWidget(fly);
    auto* display = new QToolButton;
    display->setObjectName("bspDisplayOptions");
    display->setText(uiText("显示选项")+"  ▾");
    display->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(display);
    menu->setStyleSheet("QMenu { background:#182334; border:1px solid #34485d; }"
                        "QCheckBox, QLabel { color:#edf4ff; }"
                        "QCheckBox:disabled { color:#8899ab; }"
                        "QSpinBox { background:#243950; color:white; min-height:24px; min-width:78px; }");
    auto* options = new QWidgetAction(menu);
    auto* settings = new QWidget;
    auto* switches = new QVBoxLayout(settings);
    switches->setContentsMargins(14,12,14,12);
    switches->setSpacing(10);
    options->setDefaultWidget(settings);
    menu->addAction(options);
    display->setMenu(menu);
    line->addWidget(display);
    addTextureTools(line, perspective, path, profile, panel->records, [panel] { panel->refreshFieldHints(); },switches);
    addFlightSpeed(switches, perspective);
    auto* windowMenu = menuBar()->addMenu(uiText("窗口(&W)"));
    auto command = [&](const QString& text, const QString& id, QKeySequence shortcut, auto callback) {
        auto* action = windowMenu->addAction(text, shortcut, this, callback);
        action->setObjectName(id);
        addAction(action);
        return action;
    };
    command(uiText("自由浏览"), "toggleBspFlight", QKeySequence(Qt::Key_F5), [fly] { fly->click(); });
    fly->setText(uiText("自由浏览") + "  F5");
    command(uiText("最大化 / 还原地图窗口"), "toggleMapWindow", {}, [this] { layout->toggleMapWindow(); });
    command(uiText("全屏"), "fullScreenLayout", QKeySequence(Qt::Key_F11),
            [this] { window()->setWindowState(window()->windowState() ^ Qt::WindowFullScreen); });
    windowMenu->addAction(dock->toggle);
    windowMenu->addAction(graph);
    auto* data = new QDockWidget(uiText("BSP 数据"), this);
    data->setObjectName("bspDataDock");
    data->setFeatures(QDockWidget::DockWidgetClosable);
    auto* rows = new QTableWidget;
    initBspTable(*rows, "bspLumpRows");
    fillBspTable(*rows, source.lumpRows);
    rows->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    rows->horizontalHeader()->setStretchLastSection(true);
    data->setWidget(rows);
    addDockWidget(Qt::RightDockWidgetArea, data);
    data->hide();
    auto* toggleData = data->toggleViewAction();
    toggleData->setObjectName("toggleBspData");
    toolbar->addAction(toggleData);
    windowMenu->addAction(toggleData);
    windowMenu->addAction(toolbar->toggleViewAction());
    fly->setToolTip(uiText("WASD 移动，Q 降 E 升，Shift 加速，右键拖动转向，滚轮前后移动，Esc 退出自由浏览。"));
    connect(fly, &QPushButton::toggled, perspective, &BspView::setFreeFlight);
    perspective->flightStarted = [fly] { fly->setChecked(true); };
    statusBar()->setSizeGripEnabled(false);
    statusBar()->setStyleSheet("QStatusBar { background:#161c24; } QStatusBar::item { border:0; }"
                              "QLabel { color:#e1ecfa; padding:2px 8px; }");
    auto* position = new QLabel;
    position->setObjectName("bspCameraStatus");
    position->setTextFormat(Qt::PlainText);
    statusBar()->addWidget(position);
    auto* legend = new QLabel;
    legend->setObjectName("bspLinkLegend");
    auto key = [](TargetLine::Kind kind, const QString& text) {
        return QString("<span style='color:%1'>%2</span>").arg(QColor(TargetLine::colorFor(kind)).name(),
                                                               text.toHtmlEscaped());
    };
    legend->setText(key(TargetLine::Incoming,uiText("上游"))+" &nbsp; "+
                    key(TargetLine::Outgoing,uiText("下游"))+" &nbsp; "+key(TargetLine::Both,uiText("双向")));
    legend->hide();
    statusBar()->addWidget(legend);
    auto* selected = new QLabel;
    selected->setObjectName("bspSelectionStatus");
    selected->setTextFormat(Qt::PlainText);
    selected->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    selected->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusBar()->addPermanentWidget(selected, 1);
    perspective->status = [this, position, selected, legend, title](const EditorCamera& c, const QString& entity) {
        legend->setVisible(!perspective->targetLinks().visible.isEmpty());
        position->setText(QString("Origin   %1  %2  %3      Angles   %4  %5  0")
                              .arg(qRound(c.eye.x()))
                              .arg(qRound(c.eye.y()))
                              .arg(qRound(c.eye.z()))
                              .arg(qRound(c.pitch))
                              .arg(qRound(std::remainder(c.yaw, 360.f))));
        const auto text = entity.isEmpty() ? title : entity;
        selected->setText(selected->fontMetrics().elidedText(text, Qt::ElideMiddle, selected->width()));
        selected->setToolTip(text);
    };
    auto* escape = new QShortcut(Qt::Key_Escape, this);
    connect(escape, &QShortcut::activated, fly, [fly] { fly->setChecked(false); });
}

void BspPage::setCompact(bool enabled) {
    if (enabled && normalLayout.isEmpty()) {
        normalLayout = saveState();
        perspective->findChild<QDockWidget*>("bspEntitiesDock")->hide();
        findChild<QToolBar*>("bspViewTools")->hide();
        findChild<QDockWidget*>("bspDataDock")->hide();
        perspective->setFocus();
    } else if (!enabled && !normalLayout.isEmpty()) {
        restoreState(normalLayout);
        normalLayout.clear();
        auto* report = perspective->findChild<QDockWidget*>("bspEntitiesDock");
        report->setVisible(report->findChild<QAction*>("bspToggleReport")->isChecked());
    }
}

Result<EntityBrowser*> EntityBrowser::openBsp(QWidget* parent, const QString& path) {
    const auto loaded = BspSource::read(path);
    if (!loaded)
        return loaded.error();
    auto* browser = new EntityBrowser(parent);
    browser->setAttribute(Qt::WA_DeleteOnClose);
    browser->setWindowFlags(browser->windowFlags() | Qt::WindowMinMaxButtonsHint);
    browser->setObjectName("bspBrowser");
    browser->setWindowTitle(QFileInfo(path).fileName() + " · " + uiText("BSP 实体浏览器"));
    auto* split = browser->findChild<QSplitter*>();
    auto* view = new BspView(loaded.value(), split);
    browser->setupBspSelection(view);
    browser->entities.setToolTip(uiText("单击选择，双击定位，Ctrl+C 复制。"));
    split->insertWidget(1, view);
    split->setSizes({220, 480, 350});
    auto* bar = new QHBoxLayout;
    auto* free = new QPushButton(uiText("自由浏览"));
    free->setObjectName("bspFreeFlight");
    free->setCheckable(true);
    view->flightStarted = [free] { free->setChecked(true); };
    free->setAutoDefault(false);
    bar->addWidget(free);
    auto* graph = new QPushButton(uiText("实体关联图"));
    graph->setObjectName("bspEntityGraph");
    graph->setAutoDefault(false);
    connect(graph, &QPushButton::clicked, browser, [browser] { browser->showBspGraph(); });
    bar->addWidget(graph);
    addTextureTools(bar, view, path, BspProfile::configured(), loaded.value().graph.value("records").toArray(),
                    [browser] { browser->refreshFieldHints(); });
    auto* fps = new BspFrameRate(browser);
    bar->addWidget(fps);
    fps->track(view);
    auto* help = new QLabel(uiText("左键选实体，右键拖动视图，滚轮缩放。Ctrl 多选。"));
    help->setWordWrap(true);
    connect(free, &QPushButton::toggled, view, [=](bool enabled) {
        view->setFreeFlight(enabled);
        help->setText(
            enabled ? uiText("WASD 移动，Q 降 E 升，Shift 加速，右键拖动转向，滚轮前后移动，Esc 退出自由浏览。")
                    : uiText("左键选实体，右键拖动视图，滚轮缩放。Ctrl 多选。"));
    });
    static_cast<QVBoxLayout*>(browser->layout())->insertLayout(2, bar);
    auto* navigation = new QHBoxLayout;
    navigation->addWidget(help, 1);
    addFlightSpeed(navigation, view);
    static_cast<QVBoxLayout*>(browser->layout())->insertLayout(3, navigation);
    browser->setGraph(loaded.value().graph);
    browser->resize(1120, 620);
    browser->show();
    return browser;
}

void EntityBrowser::keyPressEvent(QKeyEvent* event) {
    // A dialog can receive Escape even when its window shortcut was bypassed on focus change.
    if (event->key() == Qt::Key_Escape && view && view->flying()) {
        if (auto* fly = findChild<QPushButton*>("bspFreeFlight")) {
            fly->setChecked(false);
            event->accept();
            return;
        }
    }
    QDialog::keyPressEvent(event);
}

void EntityBrowser::setupBspSelection(BspView* perspective, const QString& shapeLibraryDirectory) {
    view = perspective;
    view->picked = [this](int row, bool add) {
        auto* item = entities.item(row);
        if (!item) return;
        if (item->isHidden()) clearFilters();
        entities.setCurrentRow(row, add ? QItemSelectionModel::Toggle : QItemSelectionModel::ClearAndSelect);
        entities.scrollToItem(item);
    };
    view->entityMenu = [this, shapeLibraryDirectory](int row, QPoint global) {
        // Clicking the world in 3D acts on the selection. The report can inspect worldspawn directly.
        showBspEntityMenu(row > 0 ? row : -1, global, shapeLibraryDirectory);
    };
    entities.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&entities, &QListWidget::customContextMenuRequested, this, [this, shapeLibraryDirectory](QPoint pos) {
        auto* item = entities.itemAt(pos);
        if (item)
            showBspEntityMenu(entities.row(item), entities.viewport()->mapToGlobal(pos), shapeLibraryDirectory);
    });
    auto* copy = new QShortcut(QKeySequence::Copy, view);
    copy->setContext(Qt::WidgetShortcut);
    connect(copy, &QShortcut::activated, this, &EntityBrowser::copyEntities);
}

void EntityBrowser::showBspEntityMenu(int row, QPoint globalPosition, const QString& shapeLibraryDirectory) {
    // A click on the selection keeps the group. Empty space can also act on
    // the current selection, including entities selected from the report.
    if (row >= 0 && entities.item(row) && !entities.item(row)->isSelected())
        view->picked(row, false);
    QSet<int> rows;
    for (auto* item : entities.selectedItems()) {
        const int id = entities.row(item);
        if (id > 0 && !item->isHidden()) rows.insert(id);
    }
    if (row < 0) {
        if (rows.isEmpty()) return;
        row = rows.contains(entities.currentRow()) ? entities.currentRow()
                                                  : *std::min_element(rows.cbegin(), rows.cend());
    }
    QMenu menu(view);
    menu.setObjectName("bspEntityMenu");
    auto* inspect = menu.addAction(uiText("实体属性…"));
    inspect->setObjectName("bspEntityProperties");
    if (row == 0) {
        if (menu.exec(globalPosition) == inspect) showBspProperties(row);
        return;
    }
    auto* graph = menu.addAction(uiText("实体关联图…"));
    graph->setObjectName("bspOpenEntityGraph");
    menu.addSeparator();
    auto* save = menu.addAction(uiText("保存到实体仓库…"));
    save->setObjectName("bspSaveKit");
    auto* copy = menu.addAction(uiText("复制实体到 MAP") + "\tCtrl+C");
    copy->setObjectName("bspCopySelected");
    auto* chain = menu.addAction(uiText("复制整条关联链到 MAP"));
    chain->setObjectName("bspCopyChain");
    const auto* action = menu.exec(globalPosition);
    if (action == inspect) showBspProperties(row);
    if (action == graph) showBspGraph(shapeLibraryDirectory, row);
    if (action == save) saveBspEntities(rows, shapeLibraryDirectory);
    if (action == copy) copyRows(rows);
    if (action == chain) copyBspChain(rows);
}

void EntityBrowser::showBspProperties(int row) {
    if (!entities.item(row)) return;
    entities.setCurrentRow(row, QItemSelectionModel::NoUpdate);
    if (auto* toggle = findChild<QPushButton*>("bspDetails")) {
        toggle->setChecked(true);
        if (auto* report = dynamic_cast<BspReport*>(parentWidget())) report->reveal();
    } else if (auto* split = findChild<QSplitter*>(); split && split->sizes().last() == 0) {
        split->setSizes({220, 480, 350});
    }
    properties.setFocus(Qt::OtherFocusReason);
}

void EntityBrowser::showBspFeedback(const QString& message) {
    feedback.setText(message);
    for (auto* owner = parentWidget(); owner; owner = owner->parentWidget()) {
        if (auto* page = dynamic_cast<BspPage*>(owner)) {
            page->statusBar()->showMessage(message, 10000);
            break;
        }
    }
}

void EntityBrowser::copyEntities() {
    QSet<int> rows;
    for (auto* item : entities.selectedItems())
        if (!item->isHidden()) rows.insert(entities.row(item));
    copyRows(rows);
}

void EntityBrowser::copyRows(const QSet<int>& ids) {
    if (ids.isEmpty()) {
        feedback.setText(uiText("请先选择实体。"));
        return;
    }
    auto rows = ids.values();
    std::sort(rows.begin(), rows.end());
    const auto result =
        bspSelection(records, rows, view ? &view->source() : nullptr, view ? &view->solids() : nullptr);
    if (!result) return showBspFeedback(result.error().message);
    auto* mime = new QMimeData;
    mime->setData(bspEntitiesMime, result.value());
    QApplication::clipboard()->setMimeData(mime);
    const auto* stored = QApplication::clipboard()->mimeData();
    if (!stored || stored->data(bspEntitiesMime) != result.value()) {
        showBspFeedback(uiText("无法写入剪贴板。"));
        return;
    }
    showBspFeedback(
        uiText("已复制 %1 个实体。切回 MAP 按 Ctrl+V 原位粘贴。请检查同名目标和资源。").arg(rows.size()));
}

void EntityBrowser::setGraph(const QJsonObject& graph) {
    findChild<QLineEdit*>("bspSearch")->clear();
    feedback.clear();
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
                if (pair.at(0).toString() == "targetname" && !pair.at(1).toString().isEmpty())
                    entities.item(i)->setText(entities.item(i)->text() + " · " +
                                              bspDisplayField(pair.at(1).toString()));
                if (classname.startsWith("trigger_", Qt::CaseInsensitive) &&
                    pair.at(0).toString() == "target" && !pair.at(1).toString().isEmpty())
                    entities.item(i)->setText(entities.item(i)->text() + " → " +
                                              bspDisplayField(pair.at(1).toString()));
                auto state = pair.at(2).toString();
                if (state == "resolved" || state == "multiple")
                    incoming[pair.at(1).toString()].append({i, j});
            }
        }
    }
    findChild<QLabel*>("bspEntityCount")->setText(uiText("显示 %1 / 共 %2 个实体").arg(records.size()).arg(records.size()));
    entities.setCurrentRow(records.isEmpty() ? -1 : 0);
    if (records.isEmpty()) {
        showProperties(-1);
        hide();
    }
}

bool EntityBrowser::locate(const QString& sha256, int index) {
    if (digest.isEmpty() || sha256 != digest || index < 0 || index >= records.size())
        return false;
    if (entities.item(index)->isHidden())
        clearFilters();
    entities.setCurrentRow(index);
    show();
    raise();
    return true;
}

void EntityBrowser::showProperties(int index) {
    feedback.clear();
    const QHash<QString, QString> referenceStates{{"missing", uiText("缺失")},
                                                  {"dynamic", uiText("运行时目标")},
                                                  {"resolved", uiText("已找到")},
                                                  {"multiple", uiText("多个目标")}};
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
                auto* item = new QTableWidgetItem(col == 2 ? referenceStates.value(value, value)
                                                           : bspDisplayField(value));
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
                item->setToolTip(Qt::convertFromPlainText(item->text()));
                properties.setItem(row, col, item);
            }
        }
    }
    refreshFieldHints();
    if (!pairs.isEmpty()) {
        properties.setCurrentCell(0, 0);
        showLinks(0);
    }
}

void EntityBrowser::refreshFieldHints() {
    if (!view || !view->assets())
        return;
    const auto& catalog = view->assets()->catalog;
    const auto cls = records.at(entities.currentRow()).toObject().value("classname").toString();
    for (int r = 0; r < properties.rowCount(); ++r) {
        auto* key = properties.item(r, 0);
        if (const auto* field = catalog.field(cls, key->text())) {
            const auto hint = field->description();
            if (!hint.isEmpty())
                key->setToolTip(Qt::convertFromPlainText(key->text() + "\n" + hint));
        }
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
