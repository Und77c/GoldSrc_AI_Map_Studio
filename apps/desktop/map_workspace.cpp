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
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPainter>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QStyleHints>
#include <QUrl>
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
#include <dwmapi.h>
#endif

namespace gams {
namespace {
constexpr auto welcomeBackground = "#101923";
constexpr auto welcomeText = "#dcebf6";

class RecentMapButton final : public QPushButton {
    QString name, directory, type;
  public:
    explicit RecentMapButton(const QString& path) {
        const QFileInfo file(path);
        name = file.fileName();
        type = file.suffix().toUpper();
        directory = QDir::toNativeSeparators(file.path());
        setObjectName("recentMapOpen");
        setAccessibleName(name + "  " + directory);
        setToolTip(QDir::toNativeSeparators(path));
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool bsp = type=="BSP";
        const QRect badge(10,(height()-24)/2,44,24);
        p.setPen(Qt::NoPen);
        p.setBrush(bsp ? QColor("#48392b") : QColor("#143e50"));
        p.drawRoundedRect(badge,4,4);
        p.setPen(bsp ? QColor("#ffcc86") : QColor("#83d9f3"));
        p.drawText(badge,Qt::AlignCenter,type);
        const int width = this->width()-74;
        p.setPen(QColor("#edf6ff"));
        p.drawText(QRect(64,0,width,height()/2),Qt::AlignLeft|Qt::AlignBottom,
                   p.fontMetrics().elidedText(name,Qt::ElideMiddle,width));
        auto font = p.font();
        font.setBold(false);
        font.setPixelSize(12);
        p.setFont(font);
        p.setPen(QColor("#a7bfd2"));
        p.drawText(QRect(64,height()/2+2,width,height()/2),Qt::AlignLeft|Qt::AlignTop,
                   p.fontMetrics().elidedText(directory,Qt::ElideMiddle,width));
    }
};

class MapStartPage final : public QWidget {
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(),QColor(welcomeBackground));
        p.setPen(QColor("#1b2a38"));
        for (int x=width()/2%32; x<width(); x+=32) p.drawLine(x,0,x,height());
        for (int y=height()/2%32; y<height(); y+=32) p.drawLine(0,y,width(),y);
    }
  public:
    MapStartPage(QAction* load, QAction* create, const std::function<void(const RecentMap&)>& openRecent) {
        setObjectName("mapStartPage");
        auto* layout = new QVBoxLayout(this);
        auto* panel = new QFrame;
        panel->setObjectName("mapStartPanel");
        panel->setMinimumWidth(504);
        panel->setStyleSheet(
            "QFrame#mapStartPanel { background:#182633; border:1px solid #34495b; border-radius:12px; }"
            "QLabel { color:#b2c6d8; background:transparent; }"
            "QLabel#brand { color:#f2f7fb; font-size:30px; font-weight:bold; }"
            "QPushButton { color:#edf6ff; background:#24394b; border:1px solid #49657d;"
            " border-radius:6px; padding:13px 16px; font-size:15px; font-weight:bold; }"
            "QPushButton:hover { background:#314e65; }"
            "QPushButton#startLoad { background:#1069a8; border-color:#359bda; }"
            "QPushButton#startLoad:hover { background:#127bbf; }"
            "QPushButton:focus, QPushButton#startLoad:focus { border:2px solid #94dbff; padding:12px 15px; }"
            "QPushButton:pressed, QPushButton#startLoad:pressed { background:#0d507e; }"
            "QLabel#recentTitle { color:#edf6ff; font-size:14px; font-weight:bold; }"
            "QLabel#recentError { color:#ffc488; }"
            "QScrollArea, QScrollArea > QWidget, QWidget#recentRows { background:transparent; border:0; }"
            "QPushButton#recentMapOpen { background:#14202c; padding:0; border:1px solid #293e50; font-size:13px; }"
            "QPushButton#recentMapOpen:hover, QPushButton#recentMapOpen:focus { background:#21394c; border-color:#459bc9; }"
            "QToolButton#recentMapRemove { color:#90a8ba; font-size:18px; background:transparent; border:0; }"
            "QToolButton#recentMapRemove:hover, QToolButton#recentMapRemove:focus { color:white; background:#34495b; }");
        auto* content = new QVBoxLayout(panel);
        content->setContentsMargins(36,32,36,28);
        content->setSpacing(6);
        auto* branding = new QHBoxLayout;
        branding->setSpacing(14);
        auto* logo = new QLabel;
        logo->setPixmap(QApplication::windowIcon().pixmap(54,54));
        branding->addWidget(logo);
        auto* titles = new QVBoxLayout;
        titles->setSpacing(0);
        auto* brand = new QLabel("GAMS");
        brand->setObjectName("brand");
        titles->addWidget(brand);
        titles->addWidget(new QLabel("GoldSrc AI Map Studio"));
        branding->addLayout(titles);
        branding->addStretch();
        content->addLayout(branding);
        content->addSpacing(18);
        auto* choices = new QHBoxLayout;
        choices->setSpacing(14);
        auto button = [&](const char* name, const QString& label, QAction* action, QStyle::StandardPixmap icon) {
            auto* item = new QPushButton(style()->standardIcon(icon),label);
            item->setObjectName(name);
            item->setMinimumWidth(164);
            item->setIconSize(QSize(20,20));
            item->setToolTip(action->shortcut().toString(QKeySequence::NativeText));
            connect(item,&QPushButton::clicked,action,&QAction::trigger);
            choices->addWidget(item,1);
        };
        button("startLoad",uiText("加载地图"),load,QStyle::SP_DirOpenIcon);
        button("startNew",uiText("新建地图"),create,QStyle::SP_FileIcon);
        content->addLayout(choices);
        content->addSpacing(12);
        auto* hint = new QLabel(uiText("也可以将一个或多个 MAP 文件拖到此窗口"));
        hint->setAlignment(Qt::AlignCenter);
        hint->setWordWrap(true);
        content->addWidget(hint);
        content->addSpacing(14);
        auto* title = new QLabel(uiText("最近打开的地图"));
        title->setObjectName("recentTitle");
        content->addWidget(title);
        auto* empty = new QLabel(uiText("打开或保存地图后，会显示在这里。"));
        empty->setObjectName("recentEmpty");
        empty->setWordWrap(true);
        content->addWidget(empty);
        auto* list = new QScrollArea;
        list->setObjectName("recentMaps");
        list->setWidgetResizable(true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* rows = new QWidget;
        rows->setObjectName("recentRows");
        auto* entries = new QVBoxLayout(rows);
        entries->setContentsMargins(0,0,4,0);
        entries->setSpacing(4);
        entries->setAlignment(Qt::AlignTop);
        list->setWidget(rows);
        content->addWidget(list);
        auto* error = new QLabel;
        error->setObjectName("recentError");
        error->setWordWrap(true);
        error->hide();
        content->addWidget(error);
        auto resizeList = [=] {
            const int n = entries->count();
            empty->setVisible(n==0);
            list->setVisible(n>0);
            list->setMinimumHeight(std::min(n,2)*56);
            list->setMaximumHeight(std::min(n,5)*56);
        };
        for (const auto& entry : recentMaps()) {
            auto* row = new QWidget;
            row->setFixedHeight(52);
            auto* line = new QHBoxLayout(row);
            line->setContentsMargins(0,0,0,0);
            line->setSpacing(4);
            auto* file = new RecentMapButton(entry.path);
            auto* remove = new QToolButton;
            remove->setObjectName("recentMapRemove");
            remove->setText("×");
            remove->setToolTip(uiText("从列表移除，保留地图文件"));
            remove->setAccessibleName(remove->toolTip()+" "+QFileInfo(entry.path).fileName());
            remove->setFixedSize(26,26);
            line->addWidget(file,1);
            line->addWidget(remove);
            entries->addWidget(row);
            connect(file,&QPushButton::clicked,this,[=] {
                if (!QFileInfo(entry.path).isFile()) {
                    error->setText(uiText("找不到 %1，请检查文件位置或重新加载地图。").arg(QFileInfo(entry.path).fileName()));
                    error->show();
                    return;
                }
                error->hide();
                openRecent(entry);
            });
            connect(remove,&QToolButton::clicked,this,[=] {
                forgetRecentMap(entry.path);
                entries->removeWidget(row);
                row->hide();
                row->deleteLater();
                error->hide();
                resizeList();
            });
        }
        resizeList();
        layout->addWidget(panel,0,Qt::AlignCenter);
    }
};
}

MapWorkspace::MapWorkspace(Start start) : pages(new QStackedWidget), area(new QMdiArea(this)) {
    // The welcome page and BSP-only sessions have no Window document.
    Window::applyAppearance(userPreferences::store());
    connect(QApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        Window::updateAppearanceStyle();
        updateTitleBar();
    }, Qt::QueuedConnection);
    setAcceptDrops(true);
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
    createMapAction = emptyFileMenu->addAction(uiText("新建地图"), QKeySequence::New, this, [this] {
        const auto result = open([](Window& target) -> Result<bool> {
            if (!target.studio.draft()) return Error{"map.new", target.statusBar()->currentMessage(), {}};
            return true;
        });
        if (!result) QMessageBox::warning(this, uiText("新建地图"), result.error().message);
    });
    loadMapAction = emptyFileMenu->addAction(uiText("打开地图…"), QKeySequence::Open, this, [this] {
        QString filter;
        const auto paths = pickMapFiles(this, {}, filter);
        openFiles(paths, filter);
    });
    connect(area, &QMdiArea::subWindowActivated, this, [this](QMdiSubWindow* sub) {
        if (!sub || switching) return;
        if (auto* page = documentFor(sub); page && page != pages->currentWidget()) {
            views(page)->showFourViews();
            activatePage(page);
        }
    });
    if (start==Start::Choose) {
        showStartPage();
    } else {
        open([](Window&) -> Result<bool> { return true; });
    }
    resize(1110, 730);
    restoreGeometry(userPreferences::store().value("editor/layout/windowGeometry").toByteArray());
}

void MapWorkspace::updateTitleBar() {
#ifdef Q_OS_WIN
    if (!internalWinId() || QApplication::platformName() != "windows") return;
    const auto hwnd = reinterpret_cast<HWND>(internalWinId());
    HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW)};
    const bool highContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)
                              && (contrast.dwFlags & HCF_HIGHCONTRASTON);
    const auto background = welcome ? QColor(welcomeBackground) : palette().color(QPalette::Active, QPalette::Window);
    const auto text = welcome ? QColor(welcomeText) : palette().color(QPalette::Active, QPalette::WindowText);
    const BOOL dark = !highContrast && background.lightness() < 128;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    // Windows 11 supports exact colors. Keep the system colors in high contrast.
    const auto nativeColor = [highContrast](QColor color) -> COLORREF {
        return highContrast ? DWMWA_COLOR_DEFAULT : RGB(color.red(), color.green(), color.blue());
    };
    const COLORREF caption = nativeColor(background), label = nativeColor(text);
    if (SUCCEEDED(DwmSetWindowAttribute(hwnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption)))) {
        DwmSetWindowAttribute(hwnd, DWMWA_TEXT_COLOR, &label, sizeof(label));
    } else if (IsWindowVisible(hwnd)) {
        // Windows 10 caches caption colors until the frame changes activation.
        // Redraw just the non-client area without switching focus or activating the window.
        const bool active = GetActiveWindow() == hwnd;
        DefWindowProcW(hwnd, WM_NCACTIVATE, !active, 0);
        DefWindowProcW(hwnd, WM_NCACTIVATE, active, 0);
    }
#endif
}

void MapWorkspace::showStartPage() {
    setWindowModified(false);
    setWindowTitle(studioTitle());
    menuBar()->clear();
    menuBar()->setStyleSheet(QStringLiteral("QMenuBar { color:%1; background:%2; }"
                                            "QMenuBar::item:selected { background:#24394b; }")
                                 .arg(welcomeText, welcomeBackground));
    menuBar()->addMenu(emptyFileMenu);
    auto* body = centralWidget();
    body->setObjectName("startBody");
    body->setStyleSheet(QStringLiteral("QWidget#startBody { background:%1; }").arg(welcomeBackground));
    pages->hide();
    area->hide();
    updateBspLayout();
    // Rebuild from the current history, including maps opened or saved this session.
    welcome = new MapStartPage(loadMapAction,createMapAction,[this](const RecentMap& entry) {
        openFiles({entry.path},entry.filter);
    });
    body->layout()->addWidget(welcome);
    welcome->show();
    updateTitleBar();
}

void MapWorkspace::openFiles(const QStringList& paths, const QString& filter) {
    for (const auto& path : paths) {
        if (auto* current = activeDocument()) {
            current->showMapFile(path,filter,false);
            continue;
        }
        if (openBspIfSelected(this,path)) continue;
        if (auto* existing = findDocument(path)) {
            reuse(existing);
            rememberOpenedMap(path,filter);
            continue;
        }
        const auto result = open([&](Window& target) { return target.loadMapFile(path,filter); });
        if (result) rememberOpenedMap(path,filter);
        else if (!result.error().message.isEmpty())
            QMessageBox::warning(this,uiText("无法打开地图"),QFileInfo(path).fileName()+"\n"+result.error().message);
    }
}

void MapWorkspace::openStartupMaps(const QStringList& paths) {
    QStringList maps;
    for (const auto& path : paths) {
        const QFileInfo file(path);
        if (file.suffix().compare("map",Qt::CaseInsensitive)==0 && !file.isDir())
            maps << file.absoluteFilePath();
    }
    maps.removeDuplicates();
    openFiles(maps);
}

namespace {
QStringList droppedMaps(const QDropEvent& event) {
    QStringList paths;
    if (!(event.possibleActions() & Qt::CopyAction) || !event.mimeData()->hasUrls()) return paths;
    for (const auto& url : event.mimeData()->urls()) {
        if (!url.isLocalFile()) continue;
        const QFileInfo file(url.toLocalFile());
        if (file.suffix().compare("map",Qt::CaseInsensitive)==0 && file.isFile())
            paths << file.absoluteFilePath();
    }
    paths.removeDuplicates();
    return paths;
}
}

void MapWorkspace::dragEnterEvent(QDragEnterEvent* event) {
    if (droppedMaps(*event).isEmpty()) return event->ignore();
    event->setDropAction(Qt::CopyAction);
    event->accept();
}

void MapWorkspace::dropEvent(QDropEvent* event) {
    const auto paths = droppedMaps(*event);
    if (paths.isEmpty()) return event->ignore();
    event->setDropAction(Qt::CopyAction);
    event->accept();
    // Leave the native drag loop before opening files or displaying a warning.
    QTimer::singleShot(0,this,[this,paths] { openFiles(paths); });
}

void MapWorkspace::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    updateTitleBar();
    if (firstShow) {
        firstShow = false;
        if (auto* current = pageAt(pages->currentIndex())) views(current)->mapWindow()->showMaximized();
    }
}

void MapWorkspace::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) updateTitleBar();
    if (event->type() == QEvent::WindowStateChange) updateBspLayout();
}

void MapWorkspace::updateBspLayout() {
    auto* bsp = activeBsp();
    const bool compact = bsp && isFullScreen();
    const bool showTabs = pages->count() > 0 && !compact;
    tabs->setVisible(showTabs);
    mapList->setVisible(showTabs);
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
    if (welcome) {
        welcome->hide();
        welcome->deleteLater();
        welcome = nullptr;
        menuBar()->setStyleSheet({});
        centralWidget()->setStyleSheet({});
        centralWidget()->setObjectName({});
        updateTitleBar();
        pages->show();
        QTimer::singleShot(0,this,&MapWorkspace::offerBeginnerGuide);
    }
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
        const auto available = area->viewport()->rect();
        if (!available.contains(rect)) {
            // A restored window can fill the work area at high DPI. Putting
            // both at (0,0) then hides the older map's entire title bar.
            const auto origin = previousRect.topLeft().isNull() ? QPoint(24,24) : QPoint();
            rect.moveTopLeft(origin);
            rect.setSize(rect.size().boundedTo(available.adjusted(origin.x(),origin.y(),0,0).size()));
        }
        sub->setGeometry(rect);
        // Restoring a maximized MDI child also restores the host's old title.
        setWindowTitle(document->windowTitle());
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
        if (!draft->editor->flushPropertyWindow() || !draft->studio.allowDiscard()) return;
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
    }
    pages->removeWidget(document);
    refreshTabs();
    views(document)->detachMapArea();
    document->deleteLater();
    if (pages->count() == 0) showStartPage();
    else updateBspLayout();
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
    auto* promptOwner = modal;
    if (!promptOwner && activeDocument()) promptOwner = activeDocument()->editor->pendingPropertyWindow();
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
            if (!promptOwner) activate(page);
            asked = true;
            if (!page->studio.allowDiscard(promptOwner)) {
                approved = false;
                break;
            }
        }
        if (promptOwner && !asked) {
            approved = QMessageBox::question(promptOwner, uiText("关闭编辑器？"), uiText("关闭编辑器并放弃对话框中尚未应用的更改？"),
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
