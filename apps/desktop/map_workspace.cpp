#include "map_workspace.h"
#include "map_editor.h"
#include "viewport_layout.h"
#include <QCloseEvent>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QMenuBar>
#include <QScopedValueRollback>
#include <QStackedWidget>
#include <QTimer>
#include <memory>

namespace gams {
MapWorkspace::MapWorkspace() : pages(new QStackedWidget), area(new QMdiArea(this)) {
    setCentralWidget(pages);
    area->setObjectName("mapWindowArea");
    area->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    area->setOption(QMdiArea::DontMaximizeSubWindowOnActivation);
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
        activeDocument()->editor->viewportLayout()->mapWindow()->showMaximized();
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
    if (pages->count() == 1) open([](Window&) -> Result<bool> { return true; });
    pages->removeWidget(document);
    document->tabs.blockSignals(true);
    document->editor->viewportLayout()->detachMapArea();
    document->deleteLater();
}

void MapWorkspace::closeEvent(QCloseEvent* event) {
    closing = true;
    for (auto* page : documents()) {
        if (!page->busy()) continue;
        page->closePending_ = true;
        if (page->adapter) page->adapter->cancel();
        event->ignore();
        return;
    }
    for (auto* page : documents()) {
        if (!page->studio.draft() || !page->studio.draft()->dirty()) continue;
        activate(page);
        if (!page->studio.allowDiscard()) {
            closing = false;
            for (auto* doc : documents()) doc->closePending_ = false;
            event->ignore();
            return;
        }
    }
    auto* current = activeDocument();
    current->settings.setValue("editor/layout/windowGeometry", saveGeometry());
    current->editor->saveSessionLayout();
    event->accept();
}
}
