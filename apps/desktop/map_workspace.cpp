#include "map_workspace.h"
#include "qa_trace.h"
#include "ui_language.h"
#include "bsp_page.h"
#include "bsp_assets.h"
#include "bsp_transfer.h"
#include "bsp_view.h"
#include "map_editor.h"
#include "map_import.h"
#include "user_preferences.h"
#include "viewport_layout.h"
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenuBar>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <algorithm>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace gams {
MapWorkspace::MapWorkspace() : pages(new QStackedWidget), area(new QMdiArea(this)) {
    auto* body = new QWidget;
    setCentralWidget(body);
    auto* column = new QVBoxLayout(body);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto* strip = new QHBoxLayout;
    strip->setContentsMargins(5, 2, 5, 2);
    strip->setSpacing(6);
    column->addLayout(strip);
    column->addWidget(pages, 1);
    auto* fps = new BspFrameRate(menuBar());
    connect(pages, &QStackedWidget::currentChanged, fps, [this, fps] {
        auto* page = activeBsp();
        fps->track(page ? page->perspective : nullptr);
    });
    mapList = new QToolButton;
    mapList->setObjectName("mapDocumentList");
    mapList->setPopupMode(QToolButton::InstantPopup);
    mapList->setStyleSheet("QToolButton { background: palette(highlight); color: palette(highlighted-text); "
                           "font-weight: bold; border-radius: 3px; padding: 5px 19px 5px 10px; }"
                           "QToolButton:disabled { background: palette(button); color: palette(button-text); }"
                           "QToolButton::menu-indicator { subcontrol-position: center right; right: 5px; }");
    auto* menu = new QMenu(mapList);
    mapList->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        populateMapMenu(menu);
    });
    strip->addWidget(mapList);
    tabs = new QTabBar;
    tabs->setObjectName("mapDocumentTabs");
    tabs->setTabsClosable(true);
    tabs->setExpanding(false);
    tabs->setUsesScrollButtons(true);
    tabs->setElideMode(Qt::ElideMiddle);
    tabs->setDrawBase(false);
    tabs->setFocusPolicy(Qt::NoFocus);
    tabs->setStyleSheet("QTabBar::tab { padding: 5px 10px; margin-right: 3px; "
                        "border-bottom: 3px solid transparent; background: palette(button); }"
                        "QTabBar::tab:hover { background: palette(alternate-base); }"
                        "QTabBar::tab:selected { background: palette(base); color: palette(text); "
                        "border-bottom-color: palette(highlight); font-weight: bold; }");
    strip->addWidget(tabs, 1);
    connect(tabs, &QTabBar::currentChanged, this, [this](int i) {
        if (auto* page = pageAt(i)) activatePage(page);
    });
    connect(tabs, &QTabBar::tabBarClicked, this, [this](int i) {
        // Clicking the already selected tab does not emit currentChanged.
        auto* page = pageAt(i);
        if (page && i == pages->currentIndex() && views(page)->mapWindow()->isMinimized())
            activatePage(page);
    });
    connect(tabs, &QTabBar::tabCloseRequested, this, [this](int i) {
        if (auto* page = pageAt(i)) closePage(page);
    });
    area->setObjectName("mapWindowArea");
    area->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    area->setOption(QMdiArea::DontMaximizeSubWindowOnActivation);
    emptyFileMenu = new QMenu(uiText("文件(&F)"), this);
    emptyFileMenu->addAction(uiText("新建地图"), QKeySequence::New, this, [this] {
        const auto result = open([](Window& target) -> Result<bool> {
            if (!target.studio.draft()) return Error{"map.new", target.statusBar()->currentMessage(), {}};
            return true;
        });
        if (!result) QMessageBox::warning(this, uiText("新建地图"), result.error().message);
    });
    emptyFileMenu->addAction(uiText("打开地图…"), QKeySequence::Open, this, [this] {
        QString filter;
        const auto paths = pickMapFiles(this, {}, filter);
        for (const auto& path : paths) {
            if (auto* current = activeDocument()) {
                current->showMapFile(path, filter, false);
                continue;
            }
            if (openBspIfSelected(this, path)) continue;
            const auto result = open([&](Window& target) { return target.loadMapFile(path, filter); });
            if (result) rememberOpenedMapDirectory(path);
            else if (!result.error().message.isEmpty())
                QMessageBox::warning(this, uiText("无法打开地图"), QFileInfo(path).fileName() + "\n" + result.error().message);
        }
    });
    connect(area, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow* sub) {
        if (!sub || switching) return;
        if (auto* page = documentFor(sub); page && page != pages->currentWidget()) {
            views(page)->showFourViews();
            activatePage(page);
        }
    });
    open([](Window&) -> Result<bool> { return true; });
    resize(1110, 730);
    restoreGeometry(activeDocument()->settings.value("editor/layout/windowGeometry").toByteArray());
}

void MapWorkspace::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (firstShow) {
        firstShow = false;
        if (auto* current = pageAt(pages->currentIndex())) views(current)->mapWindow()->showMaximized();
    }
}

void MapWorkspace::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) updateBspLayout();
}

void MapWorkspace::updateBspLayout() {
    auto* bsp = activeBsp();
    const bool compact = bsp && isFullScreen();
    tabs->setVisible(!compact);
    mapList->setVisible(!compact);
    if (bsp) bsp->setCompact(compact);
}

void MapWorkspace::offerBeginnerGuide() {
    auto* current = activeDocument();
    if (!isVisible() || !current || current->settings.value("assistant/beginnerGuideShown", false).toBool()) return;
    if (auto* guide = current->findChild<QAction*>("openBeginnerGuide")) {
        guide->trigger();
        current->settings.setValue("assistant/beginnerGuideShown", true);
    }
}

MapWorkspace::~MapWorkspace() {
    switching = true;
    for (int i = 0; i < pages->count(); ++i) views(pageAt(i))->detachMapArea();
    area->setParent(this);
}

Window* MapWorkspace::activeDocument() const {
    return dynamic_cast<Window*>(pages->currentWidget());
}
BspPage* MapWorkspace::activeBsp() const {
    return dynamic_cast<BspPage*>(pages->currentWidget());
}
QMainWindow* MapWorkspace::pageAt(int index) const {
    return qobject_cast<QMainWindow*>(pages->widget(index));
}
ViewportLayout* MapWorkspace::views(QMainWindow* page) {
    if (auto* bsp = dynamic_cast<BspPage*>(page)) return bsp->layout;
    return static_cast<Window*>(page)->editor->viewportLayout();
}
QString MapWorkspace::pagePath(QMainWindow* page) {
    if (auto* bsp = dynamic_cast<BspPage*>(page)) return bsp->path;
    return static_cast<Window*>(page)->studio.openedPath();
}

QList<Window*> MapWorkspace::documents() const {
    // Editing, compilation and discard checks apply only to MAP drafts.
    QList<Window*> result;
    for (int index = 0; index < pages->count(); ++index)
        if (auto* doc = dynamic_cast<Window*>(pageAt(index))) result << doc;
    return result;
}

QMainWindow* MapWorkspace::documentFor(QMdiSubWindow* sub) const {
    for (int i = 0; i < pages->count(); ++i)
        if (views(pageAt(i))->mapWindow() == sub) return pageAt(i);
    return nullptr;
}

Window* MapWorkspace::findDocument(const QString& path, const QString& projectRoot) const {
    const QFileInfo file(path);
    for (auto* page : documents()) {
        const auto& draft = page->studio.draft();
        if (!draft) continue;
        if (!path.isEmpty() && (file == QFileInfo(page->studio.openedPath()) ||
                                file == QFileInfo(draft->sourcePath()))) return page;
        if (path.isEmpty() && !projectRoot.isEmpty() && page->project.map.isEmpty() &&
            QFileInfo(projectRoot) == QFileInfo(page->project.root)) return page;
    }
    return nullptr;
}

void MapWorkspace::reuse(Window* document, const Project& requested) {
    QScopedValueRollback guard(switching, true);
    display(document);
    const auto name = QFileInfo(document->studio.openedPath()).fileName();
    QString message = uiText("已打开 %1，已切回原窗口。").arg(name);
    if (!requested.root.isEmpty() && document->project.root != requested.root) {
        if (document->project.root.isEmpty() && !document->busy()) {
            // Bind a loose MAP to its project without reloading the draft from disk.
            document->bindProject(requested, QDir(requested.root).filePath("project.gams"));
        } else {
            message = uiText("%1 已打开，已保留原窗口的工程设置。").arg(name);
        }
    }
    document->statusBar()->showMessage(message, 6000);
}

void MapWorkspace::populateMapMenu(QMenu* menu) {
    menu->clear();
    for (int i = 0; i < pages->count(); ++i) {
        auto* page = pageAt(i);
        auto* doc = dynamic_cast<Window*>(page);
        const auto path = pagePath(page);
        auto name = doc && doc->untitledMapPath == path ? QFileInfo(path).fileName() : QDir::toNativeSeparators(path);
        if (doc && doc->mapDirty) name += " *";
        auto* item = menu->addAction(name.replace('&', "&&"));
        item->setCheckable(true);
        item->setChecked(page == pages->currentWidget());
        connect(item, &QAction::triggered, page, [this, page] { activatePage(page); });
    }
}

void MapWorkspace::refreshTabs() {
    const QSignalBlocker block(tabs);
    const int count = pages->count();
    mapList->setText(uiText("已打开 %1 张地图").arg(count));
    mapList->setToolTip(uiText("已打开的地图"));
    mapList->setEnabled(count > 0);
    tabs->setAccessibleName(uiText("已打开的地图"));
    while (tabs->count() > count) tabs->removeTab(tabs->count() - 1);
    QHash<QString, QStringList> folders;
    for (int i = 0; i < count; ++i) {
        const QFileInfo file(pagePath(pageAt(i)));
        folders[file.fileName().toCaseFolded()].append(file.absolutePath());
    }
    for (int i = 0; i < count; ++i) {
        const auto* doc = dynamic_cast<Window*>(pageAt(i));
        const auto path = pagePath(pageAt(i));
        const QFileInfo file(path);
        auto label = file.fileName();
        const auto& group = folders.value(label.toCaseFolded());
        if (group.size() > 1) {
            // Keep just enough of the parent path to tell same-named maps apart.
            const auto parent = file.absolutePath();
            int depth = 1;
            while (depth <= parent.count('/') && std::any_of(group.cbegin(), group.cend(), [&](const auto& other) {
                return other != parent && other.section('/', -depth) == parent.section('/', -depth);
            })) ++depth;
            label += "  ·  " + QDir::toNativeSeparators(parent.section('/', -depth));
        }
        if (doc && doc->mapDirty) label.prepend("* ");
        label.replace('&', "&&");
        if (i == tabs->count()) tabs->addTab(label);
        else tabs->setTabText(i, label);
        tabs->setTabData(i, path);
        const auto location = doc && path == doc->untitledMapPath ? file.fileName() : QDir::toNativeSeparators(path);
        tabs->setTabToolTip(i, location + (doc && doc->mapDirty ? "\n" + uiText("有未保存的改动") : QString()));
    }
    tabs->setCurrentIndex(pages->currentIndex());
}

Result<Window*> MapWorkspace::open(const std::function<Result<bool>(Window&)>& load) {
    QScopedValueRollback guard(switching, true);
    auto page = std::make_unique<Window>(this);
    auto loaded = load(*page);
    if (!loaded) return loaded.error();
    if (auto* existing = findDocument(page->studio.openedPath())) {
        reuse(existing, page->project);
        return existing;
    }
    auto* document = page.release();
    addPage(document);
    return document;
}

Result<BspPage*> MapWorkspace::openBsp(const QString& path) {
    const QFileInfo file(path);
    for (int i = 0; i < pages->count(); ++i) {
        auto* bsp = dynamic_cast<BspPage*>(pageAt(i));
        if (bsp && QFileInfo(bsp->path) == file) {
            activatePage(bsp);
            return bsp;
        }
    }
    const auto loaded = BspSource::read(path);
    if (!loaded) return loaded.error();
    QScopedValueRollback guard(switching, true);
    auto profile=BspProfile::configured();
    auto* editor=activeDocument();
    if (!editor) editor=documents().value(0);
    if (editor) {
        profile.catalog=editor->studio.catalog();
        profile.fgds=editor->studio.fgdPaths();
        profile.compilerFgds=editor->toolResources.fgds;
        profile.wads=editor->toolResources.wads;
        profile.roots=editor->editorAssetRoots;
    }
    auto* bsp = new BspPage(file.absoluteFilePath(), loaded.value(), profile, this);
    auto* maps = bsp->menuBar()->addMenu(uiText("已打开的地图"));
    connect(maps, &QMenu::aboutToShow, this, [this, maps] { populateMapMenu(maps); });
    addPage(bsp);
    return bsp;
}

void MapWorkspace::addPage(QMainWindow* document) {
    auto* previous = pageAt(pages->currentIndex());
    auto* previousSub = previous ? views(previous)->mapWindow() : nullptr;
    QRect previousRect;
    // Keep the editor's maximized layout when opening a read-only reference beside it.
    const bool cascade = previousSub && dynamic_cast<Window*>(previous) && dynamic_cast<Window*>(document);
    if (cascade) {
        if (previousSub->isMaximized()) previousSub->showNormal();
        previousRect = previousSub->isMinimized() ? previousSub->property("normalViewRect").toRect()
                                                  : previousSub->geometry();
        if (!previousRect.isValid()) previousRect = QRect(0, 0, 640, 360);
    }
    pages->addWidget(document);
    document->menuBar()->hide();
    auto* layout = views(document);
    auto* sub = layout->mapWindow();
    layout->attachMapArea(area);
    layout->closeMap = [this, document] { closePage(document); };
    connect(document, &QWidget::windowTitleChanged, this, [this, document] {
        if (pages->currentWidget() == document) setWindowTitle(document->windowTitle());
    });
    display(document);
    refreshTabs();
    if (cascade) {
        sub->showNormal();
        auto rect = previousRect.translated(24, 24);
        if (!area->viewport()->rect().contains(rect)) rect.moveTopLeft(QPoint(0, 0));
        sub->setGeometry(rect);
    } else if (isVisible()) {
        sub->showMaximized();
    }
}

void MapWorkspace::display(QMainWindow* document) {
    const bool fromBsp = activeBsp() != nullptr;
    if (auto* old = activeDocument(); old && old != document) old->editor->interruptHeldGestures();
    auto* layout = views(document);
    layout->displayMapArea();
    pages->setCurrentWidget(document);
    updateBspLayout();
    const QSignalBlocker block(tabs);
    tabs->setCurrentIndex(pages->currentIndex());
    auto* bar = menuBar();
    for (auto* action : bar->actions()) bar->removeAction(action);
    if (activeBsp()) bar->addMenu(emptyFileMenu);
    bar->addActions(document->menuBar()->actions());
    setWindowTitle(document->windowTitle());
    setWindowModified(activeDocument() && activeDocument()->mapDirty);
    layout->revealDocument();
#ifdef GAMS_QA_TRACE
    if (QaTrace::forWidget(this)) QaTrace::follow(this,document,layout->allViews());
#endif
    area->setActiveSubWindow(layout->mapWindow());
    // Paste is bound to a map viewport. A tab click must be enough to receive Ctrl+V.
    if (fromBsp && activeDocument()) {
        if (auto* pane = layout->activeView(); pane && pane->isVisible())
            pane->setFocus(Qt::OtherFocusReason);
    }
}

void MapWorkspace::activate(Window* document) {
    activatePage(document);
}
void MapWorkspace::activatePage(QMainWindow* document) {
    if (switching || pages->indexOf(document) < 0) return;
    QScopedValueRollback guard(switching, true);
    display(document);
}

void MapWorkspace::requestClose(Window* document) {
    closePage(document);
}
void MapWorkspace::closePage(QMainWindow* document) {
    if (closing) {
        QTimer::singleShot(0, this, &QWidget::close);
        return;
    }
    if (pages->indexOf(document) < 0) return;
    auto* draft = dynamic_cast<Window*>(document);
    if (draft && draft->busy()) {
        draft->closePending_ = true;
        if (draft->adapter) draft->adapter->cancel();
        return;
    }
    activatePage(document);
    if (draft) {
        draft->closePending_ = false;
        if (!draft->studio.allowDiscard()) return;
    }
    QScopedValueRollback guard(switching, true);
    auto* sub = views(document)->mapWindow();
    const auto order = area->subWindowList(QMdiArea::ActivationHistoryOrder);
    for (auto it = order.crbegin(); it != order.crend(); ++it) {
        auto* candidate = *it;
        if (candidate == sub) continue;
        if (auto* page = documentFor(candidate)) {
            display(page);
            break;
        }
    }
    if (draft && documents().size() == 1) draft->editor->saveSessionLayout();
    if (pages->count() == 1) {
        // The shared MDI area must outlive the last page that displayed it.
        area->setParent(this);
        menuBar()->clear();
        menuBar()->addMenu(emptyFileMenu);
        setWindowModified(false);
        setWindowTitle(studioTitle());
    }
    pages->removeWidget(document);
    updateBspLayout();
    refreshTabs();
    views(document)->detachMapArea();
    document->deleteLater();
}

QDialog* MapWorkspace::activeDialog() const {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    for (QWidget* owner = dialog; owner; owner = owner->parentWidget())
        if (owner == this) return dialog;
    return nullptr;
}

#ifdef Q_OS_WIN
bool MapWorkspace::nativeEvent(const QByteArray& type, void* message, qintptr* result) {
    const auto* msg = static_cast<const MSG*>(message);
    if (msg->message == WM_CLOSE || (msg->message == WM_SYSCOMMAND && (msg->wParam & 0xfff0) == SC_CLOSE)) {
        if (auto* modal = activeDialog()) {
            // Windows can send a taskbar close to the owner while Qt has disabled it.
            if (confirmingExit) {
                modal->raise();
                modal->activateWindow();
            } else {
                QTimer::singleShot(0, this, &QWidget::close);
            }
            *result = 0;
            return true;
        }
    }
    return QMainWindow::nativeEvent(type, message, result);
}
#endif

void MapWorkspace::closeEvent(QCloseEvent* event) {
    closing = true;
    for (auto* page : documents()) {
        if (!page->busy()) continue;
        page->closePending_ = true;
        if (page->adapter) page->adapter->cancel();
        event->ignore();
        return;
    }
    auto* modal = activeDialog();
    if (!exitApproved) {
        if (confirmingExit) {
            event->ignore();
            return;
        }
        QScopedValueRollback guard(confirmingExit, true);
        bool asked = false;
        bool approved = true;
        if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
        for (auto* page : documents()) {
            if (!page->studio.draft() || !page->studio.draft()->dirty()) continue;
            if (!modal) activate(page);
            asked = true;
            if (!page->studio.allowDiscard(modal)) {
                approved = false;
                break;
            }
        }
        if (modal && !asked) {
            approved = QMessageBox::question(modal, uiText("关闭编辑器？"), uiText("关闭编辑器并放弃对话框中尚未应用的更改？"),
                                             QMessageBox::Close | QMessageBox::Cancel, QMessageBox::Cancel)
                       == QMessageBox::Close;
        }
        if (!approved) {
            closing = false;
            for (auto* doc : documents()) doc->closePending_ = false;
            event->ignore();
            return;
        }
    }
    if (modal) {
        // Let each nested exec() return before deleting its owning workspace.
        exitApproved = true;
        event->ignore();
        modal->reject();
        QTimer::singleShot(0, this, &QWidget::close);
        return;
    }
    exitApproved = false;
    userPreferences::store().setValue("editor/layout/windowGeometry", saveGeometry());
    // When a BSP is in front, retain the most recently used MAP layout.
    const auto order = area->subWindowList(QMdiArea::ActivationHistoryOrder);
    for (auto it = order.crbegin(); it != order.crend(); ++it) {
        if (auto* draft = dynamic_cast<Window*>(documentFor(*it))) {
            draft->editor->saveSessionLayout();
            break;
        }
    }
    event->accept();
}
}
