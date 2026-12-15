#include "map_workspace.h"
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
        if (auto* current = activeDocument()) current->populateMapMenu(menu);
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
        if (auto* page = static_cast<Window*>(pages->widget(i))) activate(page);
    });
    connect(tabs, &QTabBar::tabBarClicked, this, [this](int i) {
        // Clicking the already selected tab does not emit currentChanged.
        auto* page = activeDocument();
        if (page && i == pages->currentIndex() && page->editor->viewportLayout()->mapWindow()->isMinimized())
            activate(page);
    });
    connect(tabs, &QTabBar::tabCloseRequested, this, [this](int i) {
        if (auto* page = static_cast<Window*>(pages->widget(i))) requestClose(page);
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
            const auto result = open([&](Window& target) { return target.loadMapFile(path, filter); });
            if (result) rememberOpenedMapDirectory(path);
            else if (!result.error().message.isEmpty())
                QMessageBox::warning(this, uiText("无法打开地图"), QFileInfo(path).fileName() + "\n" + result.error().message);
        }
    });
    connect(area, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow* sub) {
        if (!sub || switching) return;
        if (auto* page = documentFor(sub); page && page != activeDocument()) {
            page->editor->viewportLayout()->showFourViews();
            activate(page);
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
        if (auto* current = activeDocument()) current->editor->viewportLayout()->mapWindow()->showMaximized();
    }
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
    for (auto* doc : documents()) {
        doc->editor->viewportLayout()->detachMapArea();
    }
    area->setParent(this);
}

Window* MapWorkspace::activeDocument() const {
    return static_cast<Window*>(pages->currentWidget());
}

QList<Window*> MapWorkspace::documents() const {
    QList<Window*> result;
    for (int index = 0; index < pages->count(); ++index)
        result << static_cast<Window*>(pages->widget(index));
    return result;
}

Window* MapWorkspace::documentFor(QMdiSubWindow* sub) const {
    for (auto* page : documents())
        if (page->editor->viewportLayout()->mapWindow() == sub) return page;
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

void MapWorkspace::refreshTabs() {
    const QSignalBlocker block(tabs);
    const auto docs = documents();
    mapList->setText(uiText("已打开 %1 张地图").arg(docs.size()));
    mapList->setToolTip(uiText("已打开的地图"));
    mapList->setEnabled(!docs.isEmpty());
    tabs->setAccessibleName(uiText("已打开的地图"));
    while (tabs->count() > docs.size()) tabs->removeTab(tabs->count() - 1);
    QHash<QString, QStringList> folders;
    for (auto* doc : docs) {
        const QFileInfo file(doc->studio.openedPath());
        folders[file.fileName().toCaseFolded()].append(file.absolutePath());
    }
    for (int i = 0; i < docs.size(); ++i) {
        const auto* doc = docs[i];
        const auto path = doc->studio.openedPath();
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
        if (doc->mapDirty) label.prepend("* ");
        label.replace('&', "&&");
        if (i == tabs->count()) tabs->addTab(label);
        else tabs->setTabText(i, label);
        tabs->setTabData(i, path);
        const auto location = path == doc->untitledMapPath ? file.fileName() : QDir::toNativeSeparators(path);
        tabs->setTabToolTip(i, location + (doc->mapDirty ? "\n" + uiText("有未保存的改动") : QString()));
    }
    tabs->setCurrentIndex(pages->currentIndex());
}

Result<Window*> MapWorkspace::open(const std::function<Result<bool>(Window&)>& load) {
    QScopedValueRollback guard(switching, true);
    auto* previous = activeDocument();
    auto* previousSub = previous ? previous->editor->viewportLayout()->mapWindow() : nullptr;
    auto page = std::make_unique<Window>(this);
    auto loaded = load(*page);
    if (!loaded) return loaded.error();
    if (auto* existing = findDocument(page->studio.openedPath())) {
        reuse(existing, page->project);
        return existing;
    }
    QRect previousRect;
    if (previousSub) {
        if (previousSub->isMaximized()) previousSub->showNormal();
        previousRect = previousSub->isMinimized() ? previousSub->property("normalViewRect").toRect()
                                                  : previousSub->geometry();
        if (!previousRect.isValid()) previousRect = QRect(0, 0, 640, 360);
    }
    auto* document = page.release();
    pages->addWidget(document);
    document->menuBar()->hide();
    auto* layout = document->editor->viewportLayout();
    auto* sub = layout->mapWindow();
    layout->attachMapArea(area);
    layout->closeMap = [this, document] { requestClose(document); };
    connect(document, &QWidget::windowTitleChanged, this, [this, document] {
        if (activeDocument() == document) setWindowTitle(document->windowTitle());
    });
    display(document);
    refreshTabs();
    if (previousSub) {
        sub->showNormal();
        auto rect = previousRect.translated(24, 24);
        if (!area->viewport()->rect().contains(rect)) rect.moveTopLeft(QPoint(0, 0));
        sub->setGeometry(rect);
    } else if (isVisible()) {
        sub->showMaximized();
    }
    return document;
}

void MapWorkspace::display(Window* document) {
    if (auto* old = activeDocument(); old && old != document) old->editor->interruptHeldGestures();
    auto* layout = document->editor->viewportLayout();
    layout->displayMapArea();
    pages->setCurrentWidget(document);
    const QSignalBlocker block(tabs);
    tabs->setCurrentIndex(pages->currentIndex());
    auto* bar = menuBar();
    for (auto* action : bar->actions()) bar->removeAction(action);
    bar->addActions(document->menuBar()->actions());
    setWindowTitle(document->windowTitle());
    setWindowModified(document->mapDirty);
    layout->revealDocument();
    area->setActiveSubWindow(layout->mapWindow());
}

void MapWorkspace::activate(Window* document) {
    if (switching || pages->indexOf(document) < 0) return;
    QScopedValueRollback guard(switching, true);
    display(document);
}

void MapWorkspace::requestClose(Window* document) {
    if (closing) {
        QTimer::singleShot(0, this, &QWidget::close);
        return;
    }
    if (pages->indexOf(document) < 0) return;
    if (document->busy()) {
        document->closePending_ = true;
        if (document->adapter) document->adapter->cancel();
        return;
    }
    activate(document);
    document->closePending_ = false;
    if (!document->studio.allowDiscard()) return;
    QScopedValueRollback guard(switching, true);
    auto* sub = document->editor->viewportLayout()->mapWindow();
    const auto order = area->subWindowList(QMdiArea::ActivationHistoryOrder);
    for (auto it = order.crbegin(); it != order.crend(); ++it) {
        auto* candidate = *it;
        if (candidate == sub) continue;
        if (auto* page = documentFor(candidate)) {
            display(page);
            break;
        }
    }
    if (pages->count() == 1) {
        document->editor->saveSessionLayout();
        // The shared MDI area must outlive the last page that displayed it.
        area->setParent(this);
        menuBar()->clear();
        menuBar()->addMenu(emptyFileMenu);
        setWindowModified(false);
        setWindowTitle((QStringLiteral("GoldSrc AI Map Studio ") + QCoreApplication::applicationVersion()).trimmed());
    }
    pages->removeWidget(document);
    refreshTabs();
    document->editor->viewportLayout()->detachMapArea();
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
    if (auto* current = activeDocument()) current->editor->saveSessionLayout();
    event->accept();
}
}
