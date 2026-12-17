#include "entity_browser.h"
#include "bsp_assets.h"
#include "bsp_page.h"
#include "bsp_transfer.h"
#include "bsp_view.h"
#include "ui_language.h"
#include "user_preferences.h"
#include "viewport_layout.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenuBar>
#include <QMimeData>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStatusBar>
#include <QTextDocument>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrentRun>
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

void addTextureTools(QHBoxLayout* bar, BspView* view, const QString& path, const BspProfile& profile,
                     const QJsonArray& records, const std::function<void()>& refreshFields) {
    auto* textured = new QCheckBox(uiText("纹理"));
    textured->setObjectName("bspTextured");
    textured->setChecked(true);
    bar->addWidget(textured);
    QObject::connect(textured, &QCheckBox::toggled, view, &BspView::setTextured);
    auto* names = new QCheckBox(uiText("实体名称"));
    names->setObjectName("bspLabels");
    names->setChecked(true);
    bar->addWidget(names);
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
    bar->addWidget(caption);
    bar->addWidget(distance);
    auto* pvs = new QCheckBox("PVS");
    pvs->setObjectName("bspPvs");
    pvs->setEnabled(view->hasPvs());
    pvs->setToolTip(view->hasPvs() ? uiText("按当前叶区筛选世界面。透视查看时请关闭。") :
                                      uiText("此 BSP 没有可用的 VIS 数据"));
    if (view->hasPvs()) userPreferences::remember(*pvs,"editor/bsp/pvs");
    view->setPvs(pvs->isChecked());
    QObject::connect(pvs,&QCheckBox::toggled,view,&BspView::setPvs);
    bar->addWidget(pvs);
    auto* triggers = new QCheckBox(uiText("触发区域"));
    triggers->setObjectName("bspTriggers");
    triggers->setChecked(true);
    bar->addWidget(triggers);
    QObject::connect(triggers, &QCheckBox::toggled, view, &BspView::setTriggersVisible);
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
    connect(search, &QLineEdit::textChanged, this, [this](const QString& query) {
        int first = -1;
        for (int i = 0; i < entities.count(); ++i) {
            auto* item = entities.item(i);
            bool match = item->text().contains(query, Qt::CaseInsensitive);
            if (!match) {
                for (const auto& entry : records.at(i).toObject().value("pairs").toArray()) {
                    const auto pair = entry.toArray();
                    if (bspDisplayField(pair.at(0).toString()).contains(query, Qt::CaseInsensitive) ||
                        bspDisplayField(pair.at(1).toString()).contains(query, Qt::CaseInsensitive)) {
                        match = true;
                        break;
                    }
                }
            }
            item->setHidden(!match);
            if (match && first < 0)
                first = i;
        }
        entities.setCurrentRow(first, QItemSelectionModel::ClearAndSelect);
    });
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
    feedback.setObjectName("bspCopyStatus");
    feedback.setTextFormat(Qt::PlainText);
    feedback.setWordWrap(true);
    feedback.setStyleSheet("QLabel { color: palette(text); font-weight: bold; }");
    layout->addWidget(&feedback);
    connect(&entities, &QListWidget::currentRowChanged, this, &EntityBrowser::showProperties);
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

BspPage::BspPage(const QString& file, const BspSource& source, const BspProfile& profile, QWidget* parent)
    : QMainWindow(parent, Qt::Widget), path(file) {
    setWindowFlags(Qt::Widget);
    setObjectName("bspPage");
    const auto title = QFileInfo(path).fileName() + " · " + uiText("BSP 只读");
    setWindowTitle("GoldSrc AI Map Studio - [" + title + "]");
    auto* dock = new QDockWidget(uiText("对象与属性"), this);
    dock->setObjectName("bspEntitiesDock");
    dock->setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
    dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
    auto* panel = new EntityBrowser(dock);
    panel->setWindowFlags(Qt::Widget);
    panel->setObjectName("bspBrowser");
    panel->identity.hide();
    panel->setMinimumWidth(286);
    panel->properties.setColumnWidth(0, 82);
    panel->entities.setToolTip(uiText("单击选择，双击定位，Ctrl+C 复制。"));
    auto* fields = panel->findChild<QSplitter*>();
    fields->setOrientation(Qt::Vertical);
    fields->setSizes({210, 380});
    panel->layout()->setContentsMargins(4, 4, 4, 4);
    dock->setWidget(panel);
    addDockWidget(Qt::RightDockWidgetArea, dock);
    resizeDocks({dock}, {310}, Qt::Horizontal);

    const auto pick = [panel](int row, bool add) {
        auto& list = panel->entities;
        if (list.item(row)->isHidden())
            panel->findChild<QLineEdit*>("bspSearch")->clear();
        list.setCurrentRow(row, add ? QItemSelectionModel::Toggle : QItemSelectionModel::ClearAndSelect);
        list.scrollToItem(list.item(row));
    };
    panel->view = perspective = new BspView(source, nullptr);
    perspective->picked = pick;
    auto* copy = new QShortcut(QKeySequence::Copy, perspective);
    copy->setContext(Qt::WidgetShortcut);
    connect(copy, &QShortcut::activated, panel, &EntityBrowser::copyEntities);
    layout = new ViewportLayout(perspective, this);
    setCentralWidget(layout);
    layout->setDocumentTitle(title, false);
    panel->setGraph(source.graph);
    dock->setToolTip(source.graph.value("bsp_sha256").toString());

    auto* toolbar = addToolBar(uiText("BSP 只读"));
    toolbar->setObjectName("bspViewTools");
    toolbar->setFloatable(false);
    auto* controls = new QWidget;
    auto* line = new QHBoxLayout(controls);
    line->setContentsMargins(2, 0, 2, 0);
    toolbar->addWidget(controls);
    auto* fly = new QPushButton(uiText("自由浏览"));
    fly->setObjectName("bspFreeFlight");
    fly->setCheckable(true);
    line->addWidget(fly);
    addTextureTools(line, perspective, path, profile, panel->records, [panel] { panel->refreshFieldHints(); });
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
    windowMenu->addAction(dock->toggleViewAction());
    windowMenu->addAction(toolbar->toggleViewAction());
    toolbar->addSeparator();
    toolbar->addAction(dock->toggleViewAction());
    fly->setToolTip(uiText("WASD 移动，Q 降 E 升，Shift 加速，右键拖动转向，滚轮前后移动，Esc 退出自由浏览。"));
    connect(fly, &QPushButton::toggled, perspective, &BspView::setFreeFlight);
    statusBar()->setSizeGripEnabled(false);
    auto* position = new QLabel;
    position->setObjectName("bspCameraStatus");
    position->setTextFormat(Qt::PlainText);
    statusBar()->addWidget(position);
    auto* selected = new QLabel;
    selected->setObjectName("bspSelectionStatus");
    selected->setTextFormat(Qt::PlainText);
    selected->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    selected->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusBar()->addPermanentWidget(selected, 1);
    perspective->status = [position, selected, title](const EditorCamera& c, const QString& entity) {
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
        findChild<QDockWidget*>("bspEntitiesDock")->hide();
        findChild<QToolBar*>("bspViewTools")->hide();
        perspective->setFocus();
    } else if (!enabled && !normalLayout.isEmpty()) {
        restoreState(normalLayout);
        normalLayout.clear();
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
    browser->view = view;
    browser->entities.setToolTip(uiText("单击选择，双击定位，Ctrl+C 复制。"));
    split->insertWidget(1, view);
    split->setSizes({220, 480, 350});
    view->picked = [browser](int row, bool add) {
        auto& list = browser->entities;
        if (list.item(row)->isHidden())
            browser->findChild<QLineEdit*>("bspSearch")->clear();
        list.setCurrentRow(row, add ? QItemSelectionModel::Toggle : QItemSelectionModel::ClearAndSelect);
        if (!browser->view->flying())
            list.setFocus();
    };
    auto* copy = new QShortcut(QKeySequence::Copy, view);
    copy->setContext(Qt::WidgetShortcut);
    connect(copy, &QShortcut::activated, browser, &EntityBrowser::copyEntities);
    auto* bar = new QHBoxLayout;
    auto* free = new QPushButton(uiText("自由浏览"));
    free->setObjectName("bspFreeFlight");
    free->setCheckable(true);
    free->setAutoDefault(false);
    bar->addWidget(free);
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
    static_cast<QVBoxLayout*>(browser->layout())->insertWidget(3, help);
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

void EntityBrowser::copyEntities() {
    QList<int> rows;
    for (int i = 0; i < entities.count(); ++i)
        if (entities.item(i)->isSelected() && !entities.item(i)->isHidden())
            rows.append(i);
    if (rows.isEmpty()) {
        feedback.setText(uiText("请先选择实体。"));
        return;
    }
    const auto result =
        bspSelection(records, rows, view ? &view->source() : nullptr, view ? &view->solids() : nullptr);
    if (!result) {
        feedback.setText(result.error().message);
        for (auto* owner = parentWidget(); owner; owner = owner->parentWidget()) {
            if (auto* page = dynamic_cast<BspPage*>(owner)) {
                page->statusBar()->showMessage(result.error().message, 10000);
                break;
            }
        }
        return;
    }
    auto* mime = new QMimeData;
    mime->setData(bspEntitiesMime, result.value());
    QApplication::clipboard()->setMimeData(mime);
    const auto* stored = QApplication::clipboard()->mimeData();
    if (!stored || stored->data(bspEntitiesMime) != result.value()) {
        feedback.setText(uiText("无法写入剪贴板。"));
        return;
    }
    feedback.setText(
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
        findChild<QLineEdit*>("bspSearch")->clear();
    entities.setCurrentRow(index);
    show();
    raise();
    return true;
}

void EntityBrowser::showProperties(int index) {
    if (view)
        view->select(index);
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
