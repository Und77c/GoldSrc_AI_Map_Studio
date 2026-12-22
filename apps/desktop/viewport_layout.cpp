#include "ui_language.h"
#include "viewport_layout.h"
#include <QActionGroup>
#include <QDockWidget>
#include <QEvent>
#include <QMenu>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>
#include <QTimer>
#include <QVBoxLayout>

namespace gams {
namespace {
struct ModeTitle {
    const char* pane;
    const char* menu;
};
const QList<ModeTitle> titles{
    {"透视 · 带阴影纹理", "3D 带阴影纹理"}, {"顶视 · XY", "2D 顶视 · XY"},
    {"侧视 · XZ", "2D 侧视 · XZ"}, {"前视 · YZ", "2D 前视 · YZ"},
    {"透视 · 线框", "3D 线框"}, {"透视 · 实色", "3D 实色"}, {"透视 · 纹理", "3D 纹理"},
    {"透视 · 光照贴图网格", "3D 光照贴图网格"}, {"透视 · 平滑组（估算）", "3D 平滑组（估算）"},
    {"透视 · 光照预览（传统）", "3D 光照预览（传统）"}, {"透视 · 光照预览（光追）", "3D 光照预览（光追）"}};
const QString layoutKey = "editor/layout/defaultV1";
const QString sessionKey = "editor/layout/lastSessionV1";
QMdiSubWindow* addViewSubWindow(QMdiArea* area, QWidget* view) {
    auto* sub = area->addSubWindow(view, Qt::SubWindow | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                                        Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    // Ctrl+W belongs to the editor's Detach Entity action.
    for (auto* action : sub->systemMenu()->actions()) {
        auto shortcuts = action->shortcuts();
        if (shortcuts.removeAll(QKeySequence(Qt::CTRL | Qt::Key_W)))
            action->setShortcuts(shortcuts);
    }
    return sub;
}
}
const QList<int>& ViewportLayout::perspectiveModes() {
    // These IDs are stored in saved layouts. Display order is independent of the IDs.
    static const QList<int> modes{4, 5, 6, 0, 7, 8, traditionalMode, rayMode};
    return modes;
}
QString ViewportLayout::modeTitle(int mode) { return uiText(titles.value(mode, {"", ""}).pane); }
QString ViewportLayout::modeMenuTitle(int mode) { return uiText(titles.value(mode, {"", ""}).menu); }

ViewportLayout::ViewportLayout(QWidget* singleView, QWidget* parent)
    : QMainWindow(parent, Qt::Widget) {
    fixed << singleView;
    setupDocument(singleView);
}

void ViewportLayout::setupDocument(QWidget* content) {
    setObjectName("editorWorkbench");
    setWindowFlags(Qt::Widget);
    setDockNestingEnabled(true);
    pages = new QStackedWidget;
    setCentralWidget(pages);
    gridPage = new QWidget;
    auto* gridLayout = new QVBoxLayout(gridPage);
    gridLayout->setContentsMargins(0, 0, 0, 0);
    mapArea = new QMdiArea(gridPage);
    mapArea->setObjectName("mapWindowArea");
    gridLayout->addWidget(mapArea);
    gridPage->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    pages->addWidget(gridPage);
    documentWindow = addViewSubWindow(mapArea, content);
    documentWindow->setObjectName("mapDocumentWindow");
    documentWindow->setAttribute(Qt::WA_DeleteOnClose, false);
    documentWindow->installEventFilter(this);
    documentWindow->resize(640, 360);
    documentWindow->showMaximized();
    mdi = new QMdiArea;
    mdi->setObjectName("independentViews");
    mdi->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    mdi->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    mdi->setOption(QMdiArea::DontMaximizeSubWindowOnActivation);
    pages->addWidget(mdi);
}

ViewportLayout::ViewportLayout(Factory factory, ChangeMode change, QWidget* parent)
    : QMainWindow(parent, Qt::Widget), create(std::move(factory)), changeMode(std::move(change)) {
    rows = new QSplitter(Qt::Vertical);
    upper = new QSplitter(Qt::Horizontal);
    lower = new QSplitter(Qt::Horizontal);
    setupDocument(rows);
    rows->addWidget(upper);
    rows->addWidget(lower);
    for (auto* splitter : {rows, upper, lower})
        splitter->setChildrenCollapsible(false);
    rows->setObjectName("viewRows");
    upper->setObjectName("viewColumns");
    for (int i = 0; i < 4; ++i) {
        auto* pane = create(i);
        (i < 2 ? upper : lower)->addWidget(pane);
        fixed << pane;
    }
    gridPage->setMinimumSize(rows->minimumSizeHint());
    connect(upper, &QSplitter::splitterMoved, this, [this] { lower->setSizes(upper->sizes()); });
    connect(lower, &QSplitter::splitterMoved, this, [this] { upper->setSizes(lower->sizes()); });
    equalize();
}
QList<QWidget*> ViewportLayout::allViews() const {
    auto result = fixed;
    for (auto* window : mdi->subWindowList())
        if (window->widget()) result << window->widget();
    return result;
}
QWidget* ViewportLayout::activeView() const {
    if (independent && !previewing) {
        auto* sub = mdi->currentSubWindow();
        return sub && !sub->isHidden() ? sub->widget() : nullptr;
    }
    return fixed.value(current);
}
void ViewportLayout::focused(QWidget* pane) {
    const int index = int(fixed.indexOf(pane));
    if (index >= 0) current = index;
}
QList<QWidget*> ViewportLayout::selectableViews() const {
    if (!independent) return fixed;
    QList<QWidget*> panes;
    for (auto* sub : mdi->subWindowList())
        if (!sub->isHidden() && sub->widget()) panes << sub->widget();
    return panes;
}
void ViewportLayout::selectView(QWidget* pane) {
    if (independent) {
        auto* window = qobject_cast<QMdiSubWindow*>(pane->parentWidget());
        if (!window) return;
        if (window->isMinimized()) window->showNormal();
        mdi->setActiveSubWindow(window);
    } else {
        revealDocument();
        current = int(fixed.indexOf(pane));
        if (solo >= 0) maximizeGrid(current);
    }
    pane->setFocus();
}
void ViewportLayout::cycleView(int direction) {
    const auto panes = selectableViews();
    if (panes.isEmpty()) return;
    const auto position = panes.indexOf(activeView());
    selectView(panes[(position + direction + panes.size()) % panes.size()]);
}
QList<QByteArray> ViewportLayout::splits() const {
    return {rows->saveState(), upper->saveState(), lower->saveState()};
}
void ViewportLayout::restoreSplits(const QList<QByteArray>& state) {
    if (state.size() == 3) {
        rows->restoreState(state[0]);
        upper->restoreState(state[1]);
        lower->restoreState(state[2]);
    }
}
void ViewportLayout::maximizeGrid(int index) {
    if (solo == index) return;
    if (solo < 0) divided = splits();
    solo = index;
    upper->setVisible(index < 2);
    lower->setVisible(index < 0 || index >= 2);
    for (int i = 0; i < fixed.size(); ++i)
        fixed[i]->setVisible(index < 0 || i == index);
    if (index < 0) restoreSplits(divided);
    else current = index;
}
void ViewportLayout::equalize() {
    maximizeGrid(-1);
    for (auto* splitter : {rows, upper, lower})
        splitter->setSizes({1000, 1000});
}
void ViewportLayout::tileInDirection(Qt::Orientation direction) {
    QList<QMdiSubWindow*> windows;
    for (auto* sub : mdi->subWindowList()) {
        if (sub->isHidden()) continue;
        sub->showNormal();
        windows << sub;
    }
    if (windows.isEmpty()) return;
    const bool horizontal = direction == Qt::Horizontal;
    const auto area = mdi->viewport()->rect();
    const int span = horizontal ? area.width() : area.height();
    int offset = 0;
    for (int i = 0; i < windows.size(); ++i) {
        auto* sub = windows[i];
        const int next = int((i + 1) * qsizetype(span) / windows.size());
        const int length = next - int(i * qsizetype(span) / windows.size());
        if (horizontal) sub->setGeometry(offset, 0, length, area.height());
        else sub->setGeometry(0, offset, area.width(), length);
        offset += horizontal ? sub->width() : sub->height();
    }
}
QMdiSubWindow* ViewportLayout::addWindow(int mode) {
    auto* pane = create(mode);
    auto* window = addViewSubWindow(mdi, pane);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->installEventFilter(this);
    window->setWindowTitle(modeTitle(pane->property("viewMode").toInt()));
    window->resize(mdi->viewport()->width() / 2, mdi->viewport()->height() / 2);
    window->show();
    mdi->setActiveSubWindow(window);
    pane->setFocus();
    return window;
}
void ViewportLayout::setIndependent(bool on) {
    independent = on;
    independentAction->setChecked(on);
    pages->setCurrentWidget(on ? static_cast<QWidget*>(mdi) : gridPage);
    if (on && !seeded) {
        seeded = true;
        for (auto* pane : fixed) addWindow(pane->property("viewMode").toInt());
        mdi->tileSubWindows();
    }
    if (auto* pane = activeView()) pane->setFocus();
}
void ViewportLayout::previewCamera(bool start) {
    if (start == previewing) return;
    previewing = start;
    setEditorActive(editorActive);
    if (start) {
        priorSolo = solo;
        priorCurrent = current;
        priorMode = fixed.first()->property("viewMode").toInt();
        pages->setCurrentWidget(gridPage);
        revealDocument();
        changeMode(fixed.first(), 0);
        maximizeGrid(0);
        // The first walking frame must use the expanded pane, including
        // the HUD texture and the anchor for captured mouse movement.
        if (priorSolo < 0 && !independent) {
            rows->refresh();
            upper->refresh();
        }
        fixed.first()->setFocus();
    } else {
        changeMode(fixed.first(), priorMode);
        maximizeGrid(priorSolo);
        // Settle the row heights before painting the restored columns.
        // Otherwise Qt can render the upper row at full height first.
        if (priorSolo < 0 && !independent) {
            rows->refresh();
            upper->refresh();
            lower->refresh();
        }
        current = priorCurrent;
        pages->setCurrentWidget(independent ? static_cast<QWidget*>(mdi) : gridPage);
        if (auto* pane = activeView()) pane->setFocus();
    }
}
void ViewportLayout::setEditorActive(bool active) {
    editorActive = active;
    if (mapCommands) mapCommands->setEnabled(active && !previewing);
}
QString ViewportLayout::rayToolTip(bool available) {
    return available ? QString{} : uiText("当前显卡不支持硬件光追");
}
void ViewportLayout::setRayAvailable(bool available) {
    rayEnabled = available;
    if (rayAction) rayAction->setEnabled(available && activeView());
    if (newRayAction) newRayAction->setEnabled(available);
    for (auto* action : {rayAction, newRayAction})
        if (action) action->setToolTip(rayToolTip(available));
}
void ViewportLayout::toggleMapWindow() {
    const bool restore = documentWindow->isMaximized() && !documentWindow->isMinimized() && !documentWindow->isHidden();
    if (independent) setIndependent(false);
    mapArea->setActiveSubWindow(documentWindow);
    if (documentWindow->isMinimized() || restore) documentWindow->showNormal();
    if (!restore) documentWindow->showMaximized();
    fixed[current]->setFocus();
}
void ViewportLayout::installMenu(QMenu* menu, QSettings& settings, QMainWindow* outer) {
    mapCommands = new QActionGroup(this);
    mapCommands->setExclusive(false);
    prefs = &settings;
    mainFrame = outer;
    originalChrome = saveState();
    originalOuter = outer->saveState();
    auto action = [menu](const QString& title, const QString& id, auto callback) {
        auto* a = menu->addAction(title);
        a->setObjectName(id);
        QObject::connect(a, &QAction::triggered, menu, callback);
        return a;
    };
    action(uiText("新建窗口"), "newViewWindow", [this] {
        auto* pane = activeView();
        const int mode = pane ? pane->property("viewMode").toInt() : 0;
        setIndependent(true);
        addWindow(mode);
    });
    auto* next = action(uiText("下一个窗口"), "nextView", [this] { cycleView(1); });
    next->setShortcuts({QKeySequence("Ctrl+Tab"), QKeySequence("Ctrl+F6")});
    auto* previous = action(uiText("上一个窗口"), "previousView", [this] { cycleView(-1); });
    previous->setShortcuts({QKeySequence("Ctrl+Shift+Tab"), QKeySequence("Ctrl+Shift+F6")});
    menu->addSeparator();
    action(uiText("最大化 / 还原地图窗口"), "toggleMapWindow", [this] { toggleMapWindow(); });
    independentAction = action(uiText("独立视图窗口"), "independentLayout", [this](bool on) { setIndependent(on); });
    independentAction->setCheckable(true);
    auto* size = action(uiText("均分四视图"), "equalizeViews", [this] { setIndependent(false); equalize(); });
    size->setShortcut(QKeySequence("Ctrl+4"));
    auto* maximize = action(uiText("最大化 / 还原当前视图"), "maximizeView", [this] {
        if (independent) {
            if (auto* w = mdi->currentSubWindow()) {
                if (w->isMaximized()) w->showNormal(); else w->showMaximized();
            }
        } else maximizeGrid(solo < 0 ? current : -1);
    });
    maximize->setShortcut(QKeySequence("Shift+Z"));
    auto* modes = menu->addMenu(uiText("当前视图类型"));
    auto* newWindow = menu->addMenu(uiText("新建独立视图"));
    modes->setToolTipsVisible(true);
    newWindow->setToolTipsVisible(true);
    for (int i : QList<int>{1, 3, 2} + perspectiveModes()) {
        if (i == perspectiveModes().first()) {
            for (auto* modeMenu : {modes, newWindow})
                modeMenu->addAction(uiText("3D 视图"))->setEnabled(false);
        }
        auto* a = modes->addAction(modeMenuTitle(i));
        a->setCheckable(true);
        a->setObjectName(QString("layoutMode%1").arg(i));
        connect(modes, &QMenu::aboutToShow, a, [this, i, a] {
            auto* pane = activeView();
            a->setEnabled(pane && (i != rayMode || rayEnabled));
            a->setChecked(pane && pane->property("viewMode").toInt() == i);
        });
        connect(a, &QAction::triggered, this, [this, i] {
            if (auto* pane = activeView()) {
                changeMode(pane, i);
                pane->setFocus();
            }
        });
        auto* add = newWindow->addAction(modeMenuTitle(i));
        add->setObjectName(QString("newLayoutView%1").arg(i));
        if (i == rayMode) {
            rayAction = a;
            newRayAction = add;
            setRayAvailable(rayEnabled);
        }
        connect(add, &QAction::triggered, this, [this, i] { setIndependent(true); addWindow(i); });
    }
    auto* tile = action(uiText("平铺独立窗口"), "tileViews", [this] { mdi->tileSubWindows(); });
    auto* across = action(uiText("从左到右排列"), "tileAcross", [this] { tileInDirection(Qt::Horizontal); });
    auto* down = action(uiText("从上到下排列"), "tileDown", [this] { tileInDirection(Qt::Vertical); });
    auto* cascade = action(uiText("层叠独立窗口"), "cascadeViews", [this] { mdi->cascadeSubWindows(); });
    auto* switchTo = menu->addMenu(uiText("切换到窗口"));
    switchTo->setObjectName("switchLayoutView");
    connect(switchTo, &QMenu::aboutToShow, this, [this, switchTo] {
        switchTo->clear();
        int index = 0;
        for (auto* pane : selectableViews()) {
            auto* item = switchTo->addAction(QString("%1  %2").arg(++index).arg(modeTitle(pane->property("viewMode").toInt())));
            item->setCheckable(true);
            item->setChecked(pane == activeView());
            connect(item, &QAction::triggered, pane, [this, pane] { selectView(pane); });
        }
    });
    auto* close = action(uiText("关闭当前独立窗口"), "closeLayoutView", [this] { mdi->closeActiveSubWindow(); });
    fullScreenAction = action(uiText("全屏"), "fullScreenLayout", [outer](bool on) {
        outer->window()->setWindowState(outer->window()->windowState().setFlag(Qt::WindowFullScreen, on));
    });
    fullScreenAction->setCheckable(true);
    fullScreenAction->setChecked(outer->window()->isFullScreen());
    fullScreenAction->setShortcut(Qt::Key_F11);
    outer->window()->installEventFilter(this);
    auto updateWindowActions = [this, tile, across, down, cascade, close, switchTo, maximize, next, previous] {
        const bool hasView = activeView() != nullptr;
        for (auto* a : {tile, across, down, cascade, close})
            a->setEnabled(independent && hasView);
        switchTo->menuAction()->setEnabled(hasView);
        maximize->setEnabled(hasView);
        next->setEnabled(hasView);
        previous->setEnabled(hasView);
    };
    connect(mdi, &QMdiArea::subWindowActivated, this, updateWindowActions);
    connect(pages, &QStackedWidget::currentChanged, this, updateWindowActions);
    connect(menu, &QMenu::aboutToShow, this, updateWindowActions);
    updateWindowActions();
    menu->addSeparator();
    auto* panels = menu->addMenu(uiText("工具栏和面板"));
    for (auto* bar : outer->findChildren<QToolBar*>())
        if (!bar->objectName().isEmpty()) panels->addAction(bar->toggleViewAction());
    for (auto* dock : outer->findChildren<QDockWidget*>())
        if (!dock->objectName().isEmpty()) panels->addAction(dock->toggleViewAction());
    auto* status = panels->addAction(uiText("状态栏"));
    status->setCheckable(true);
    connect(panels, &QMenu::aboutToShow, status, [outer, status] { status->setChecked(!outer->statusBar()->isHidden()); });
    connect(status, &QAction::triggered, outer->statusBar(), &QWidget::setVisible);
    menu->addSeparator();
    auto* save = action(uiText("保存为默认布局"), "saveViewLayout", [this] { saveDefault(); });
    loadAction = action(uiText("载入默认布局"), "loadViewLayout", [this] { loadDefault(); });
    save->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton));
    loadAction->setIcon(style()->standardIcon(QStyle::SP_DialogOpenButton));
    if (auto* viewBar = findChild<QToolBar*>("viewToolsBar")) {
        viewBar->addSeparator();
        viewBar->addActions({loadAction, save});
    }
    loadAction->setEnabled(prefs->contains(layoutKey));
    autoLoad = action(uiText("打开地图时载入默认布局"), "autoViewLayout", [this](bool on) {
        prefs->setValue("editor/layout/autoLoad", on);
    });
    autoLoad->setCheckable(true);
    autoLoad->setChecked(prefs->value("editor/layout/autoLoad", true).toBool());
    action(uiText("恢复初始四视图布局"), "resetViewLayout", [this] { reset(); });
    for (auto* item : menu->actions())
        if (!item->isSeparator() && item != fullScreenAction && item != panels->menuAction())
            mapCommands->addAction(item);
    if (prefs->value("editor/layout/independentPreference", false).toBool()) setIndependent(true);
    pendingSession = prefs->contains(sessionKey);
    if (!pendingSession) documentOpened();
}
void ViewportLayout::setDocumentTitle(const QString& title, bool modified) {
    documentWindow->setWindowTitle(title + "[*]");
    documentWindow->setWindowModified(modified);
}
void ViewportLayout::attachMapArea(QMdiArea* area) {
    auto* previous = mapArea;
    const bool maximized = documentWindow->isMaximized();
    QRect geometry = maximized ? documentWindow->property("normalViewRect").toRect() : documentWindow->geometry();
    if (!geometry.isValid()) geometry = QRect(QPoint(), QSize(640, 360));
    const auto flags = documentWindow->windowFlags();
    previous->removeSubWindow(documentWindow);
    mapArea = area;
    area->addSubWindow(documentWindow, flags);
    documentWindow->setGeometry(geometry);
    if (maximized) documentWindow->showMaximized();
    else documentWindow->showNormal();
    delete previous;
}

void ViewportLayout::detachMapArea() {
    mapArea->removeSubWindow(documentWindow);
    documentWindow->hide();
    documentWindow->setParent(gridPage);
}

void ViewportLayout::displayMapArea() {
    if (mapArea->parentWidget() != gridPage) {
        gridPage->layout()->addWidget(mapArea);
        mapArea->show();
    }
    mapArea->setActiveSubWindow(documentWindow);
}

void ViewportLayout::revealDocument() {
    if (independent && !previewing) return;
    if (documentWindow->isHidden() || documentWindow->isMinimized()) {
        if (documentWindow->isMinimized()) documentWindow->showNormal();
        documentWindow->showMaximized();
        mapArea->setActiveSubWindow(documentWindow);
    }
}
void ViewportLayout::documentOpened() {
    revealDocument();
    if (!prefs || !autoLoad->isChecked() || !prefs->contains(layoutKey) || previewing) return;
    pendingSession = false;
    if (!isVisible()) {
        pendingDefault = true;
        return;
    }
    loadDefault();
    const bool preferred = prefs->value("editor/layout/independentPreference", independent).toBool();
    if (preferred != independent) setIndependent(preferred);
}
void ViewportLayout::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (pendingSession) {
        QTimer::singleShot(0, this, [this] {
            if (pendingSession) {
                pendingSession = false;
                applyLayout(prefs->value(sessionKey).toMap());
            }
        });
    } else if (pendingDefault) {
        pendingDefault = false;
        QTimer::singleShot(0, this, [this] { documentOpened(); });
    }
}
bool ViewportLayout::eventFilter(QObject* watched, QEvent* event) {
    if (watched == documentWindow && event->type() == QEvent::Close) {
        if (closeMap) closeMap();
        else documentWindow->hide();
        event->ignore();
        return true;
    }
    if (event->type() == QEvent::WindowStateChange && mainFrame && watched == mainFrame->window())
        fullScreenAction->setChecked(mainFrame->window()->isFullScreen());
    if (event->type() == QEvent::Move || event->type() == QEvent::Resize) {
        if (auto* sub = qobject_cast<QMdiSubWindow*>(watched); sub && !sub->isMaximized() && !sub->isMinimized())
            sub->setProperty("normalViewRect", sub->geometry());
    }
    return QMainWindow::eventFilter(watched, event);
}
QVariantMap ViewportLayout::layoutState() const {
    QVariantMap state;
    state["chrome"] = saveState();
    state["outer"] = mainFrame->saveState();
    state["status"] = !mainFrame->statusBar()->isHidden();
    state["fullscreen"] = mainFrame->window()->isFullScreen();
    state["independent"] = independent;
    state["seeded"] = seeded;
    state["mapWindowMaximized"] = documentWindow->isMaximized() || documentWindow->isMinimized();
    state["mapWindowRect"] = documentWindow->isMaximized() || documentWindow->isMinimized()
        ? documentWindow->property("normalViewRect").toRect() : documentWindow->geometry();
    state["solo"] = solo;
    state["current"] = current;
    QVariantList split, types, windows;
    for (const auto& part : solo < 0 ? splits() : divided) split << part;
    for (auto* pane : fixed) types << pane->property("viewMode");
    for (auto* sub : mdi->subWindowList(QMdiArea::StackingOrder)) {
        if (sub->isHidden()) continue;
        const QRect normal = sub->isMaximized() || sub->isMinimized() ? sub->property("normalViewRect").toRect() : sub->geometry();
        windows << QVariantMap{{"type", sub->widget()->property("viewMode")}, {"rect", normal},
                              {"max", sub->isMaximized()}, {"min", sub->isMinimized()},
                              {"active", sub == mdi->currentSubWindow()}};
    }
    state["split"] = split;
    state["types"] = types;
    state["windows"] = windows;
    return state;
}
void ViewportLayout::saveSession() {
    if (previewing) previewCamera(false);
    prefs->setValue(sessionKey, layoutState());
}
void ViewportLayout::saveDefault() {
    if (previewing) return;
    prefs->setValue(layoutKey, layoutState());
    prefs->setValue("editor/layout/independentPreference", independent);
    loadAction->setEnabled(true);
    mainFrame->statusBar()->showMessage(uiText("已保存默认窗口布局"), 3000);
}
void ViewportLayout::loadDefault() {
    if (previewing || !prefs->contains(layoutKey)) return;
    applyLayout(prefs->value(layoutKey).toMap());
}
void ViewportLayout::applyLayout(const QVariantMap& state) {
    const auto types = state.value("types").toList();
    if (types.size() != 4) return;
    restoreState(state.value("chrome").toByteArray());
    mainFrame->restoreState(state.value("outer").toByteArray());
    mainFrame->window()->setWindowState(mainFrame->window()->windowState().setFlag(Qt::WindowFullScreen, state.value("fullscreen").toBool()));
    mainFrame->statusBar()->setVisible(state.value("status", true).toBool());
    maximizeGrid(-1);
    for (int i = 0; i < 4; ++i) changeMode(fixed[i], qBound(0, types[i].toInt(), int(titles.size()) - 1));
    QList<QByteArray> split;
    for (const auto& part : state.value("split").toList()) split << part.toByteArray();
    restoreSplits(split);
    documentWindow->showNormal();
    auto mapRect = state.value("mapWindowRect").toRect();
    if (mapRect.isValid()) {
        const auto area = mapArea->viewport()->size();
        mapRect.setSize(mapRect.size().boundedTo(area).expandedTo(documentWindow->minimumSizeHint()));
        mapRect.moveLeft(qBound(0, mapRect.left(), qMax(0, area.width() - mapRect.width())));
        mapRect.moveTop(qBound(0, mapRect.top(), qMax(0, area.height() - mapRect.height())));
        documentWindow->setGeometry(mapRect);
    }
    if (state.value("mapWindowMaximized", true).toBool()) documentWindow->showMaximized();
    for (auto* sub : mdi->subWindowList()) delete sub;
    seeded = state.value("seeded").toBool();
    setIndependent(state.value("independent").toBool());
    QMdiSubWindow* active = nullptr;
    for (const auto& record : state.value("windows").toList()) {
        const auto row = record.toMap();
        auto* sub = addWindow(qBound(0, row.value("type").toInt(), int(titles.size()) - 1));
        auto rect = row.value("rect").toRect();
        if (rect.isValid()) {
            const auto available = mdi->viewport()->size();
            rect.moveLeft(qBound(0, rect.left(), qMax(0, available.width() - 60)));
            rect.moveTop(qBound(0, rect.top(), qMax(0, available.height() - 25)));
            sub->setGeometry(rect);
        }
        if (row.value("max").toBool()) sub->showMaximized();
        if (row.value("min").toBool()) sub->showMinimized();
        if (row.value("active").toBool()) active = sub;
    }
    if (active) mdi->setActiveSubWindow(active);
    current = qBound(0, state.value("current").toInt(), 3);
    maximizeGrid(qBound(-1, state.value("solo", -1).toInt(), 3));
    if (auto* pane = activeView()) pane->setFocus();
}
void ViewportLayout::reset() {
    setIndependent(false);
    documentWindow->showMaximized();
    for (auto* sub : mdi->subWindowList()) delete sub;
    seeded = false;
    restoreState(originalChrome);
    mainFrame->restoreState(originalOuter);
    mainFrame->window()->setWindowState(mainFrame->window()->windowState().setFlag(Qt::WindowFullScreen, false));
    mainFrame->statusBar()->show();
    for (int i = 0; i < 4; ++i) changeMode(fixed[i], i);
    equalize();
    current = 0;
    fixed.first()->setFocus();
}
} // namespace gams
