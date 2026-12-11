#include "map_workspace.h"
#include "map_editor.h"
#include "map_import.h"
#include "user_preferences.h"
#include "viewport_layout.h"
#include <QApplication>
#include <QCloseEvent>
#include <QFileInfo>
#include <QMessageBox>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenuBar>
#include <QScopedValueRollback>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace gams {
MapWorkspace::MapWorkspace() : pages(new QStackedWidget), area(new QMdiArea(this)) {
    setCentralWidget(pages);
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
            page->tabs.setCurrentWidget(page->editor);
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

MapWorkspace::~MapWorkspace() {
    switching = true;
    for (auto* doc : documents()) {
        doc->tabs.blockSignals(true);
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

Result<Window*> MapWorkspace::open(const std::function<Result<bool>(Window&)>& load) {
    QScopedValueRollback guard(switching, true);
    auto* previous = activeDocument();
    auto* previousSub = previous ? previous->editor->viewportLayout()->mapWindow() : nullptr;
    auto page = std::make_unique<Window>(this);
    auto loaded = load(*page);
    if (!loaded) return loaded.error();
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
    document->tabs.blockSignals(true);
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
