#include "ui_language.h"
#include "qa_trace.h"
#include "game_resources.h"
#include "game_fgd_profiles.h"
#include "window.h"
#include "map_workspace.h"
#include "map_import.h"
#include "user_preferences.h"
#include "compile_options.h"
#include "compile_file_copies.h"
#include "map_editor.h"
#include "resource_browser.h"
#include "wad_browser.h"
#include "asset_manager.h"
#include "core/map_core/source.h"
#include "services/compiler/history.h"
#include "services/compiler/bsp_capacity.h"
#include <QApplication>
#include <QCloseEvent>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QSet>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonDocument>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointer>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSplitter>
#include <QScreen>
#include <QScrollArea>
#include <QStatusBar>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTextBlock>
#include <QTimer>
#include <QTimeZone>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include "history_log.h"
#include <algorithm>
namespace gams {
namespace {
constexpr int findingsPerPage = 32;
constexpr int issuesPerPage = 512;

// The report includes informational rows. The diagnostic list counts only
// actionable findings and keeps the original log and entity coordinates.
void populateIssues(QListWidget& list, const Report& report, int page, QListWidget* warnings = nullptr) {
    list.clear();
    if (warnings) warnings->clear();
    const int first = (page - 1) * issuesPerPage;
    const auto graph = report.stats.value("entity_qa").toObject();
    const auto digest = graph.value("bsp_sha256").toString();
    const auto count = graph.value("records").toArray().size();
    int row = 0;
    for (const auto& f : report.items) {
        if (f.severity == "INFO") continue;
        const bool visible = row >= first && row < first + issuesPerPage;
        ++row;
        const bool entity = f.rule_id == "bsp.entity_target" && !digest.isEmpty();
        if (!visible && !(entity && warnings)) continue;
        QListWidgetItem item(f.severity + "  " + f.description + "  " + f.location);
        if (f.location.startsWith("build.log:")) {
            item.setData(Qt::UserRole, f.location.section(':', 1).toInt());
            item.setData(Qt::UserRole + 3, f.description);
        }
        if (entity) {
            static const QRegularExpression entityLocation(
                R"(^Entities\[(\d+)\]\.(target|master|killtarget)$)");
            bool ok = false;
            const int index = entityLocation.match(f.location).captured(1).toInt(&ok);
            if (ok && index >= 0 && index < count) {
                item.setData(Qt::UserRole + 1, digest);
                item.setData(Qt::UserRole + 2, index);
                if (warnings) warnings->addItem(item.clone());
            }
        }
        if (visible) list.addItem(item.clone());
        if (!warnings && row >= first + issuesPerPage) break;
    }
    if (warnings) {
        warnings->setVisible(warnings->count() > 0);
        auto* selector = list.parentWidget()->findChild<QSpinBox*>("issuePage");
        const QSignalBlocker block(selector);
        const int pages = row ? (row - 1) / issuesPerPage + 1 : 1;
        selector->setRange(1, pages);
        selector->setSuffix(QString(" / %1").arg(pages));
        selector->setValue(1);
        selector->setVisible(pages > 1);
    }
}
QFormLayout* formSection(QBoxLayout& pageLayout, const QString& title) {
    auto* box = new QGroupBox(title);
    pageLayout.addWidget(box);
    auto* form = new QFormLayout(box);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    return form;
}
QString buildStatus(const QString& value) {
    if (value == "succeeded") return uiText("编译成功");
    if (value == "failed") return uiText("编译失败");
    if (value == "cancelled") return uiText("已取消编译");
    if (value == "timed_out") return uiText("编译超时");
    return value;
}
QString mapSource(const QString& value) {
    if (value == "disk") return uiText("磁盘上的 MAP");
    if (value == "draft") return uiText("实体草稿");
    if (value == "archived snapshot") return uiText("已存档的快照");
    return value;
}
QWidget* picker(QLineEdit& field, QWidget* parent, bool directory, QString filter = {}) {
    auto* w = new QWidget(parent);
    auto* l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(&field);
    auto* browse = new QPushButton(uiText("浏览…"), w);
    l->addWidget(browse);
    QObject::connect(browse, &QPushButton::clicked, w, [&field, w, directory, filter] {
        QString path = directory ? QFileDialog::getExistingDirectory(w, uiText("选择目录"), field.text())
                                 : QFileDialog::getOpenFileName(w, uiText("选择文件"), field.text(), filter);
        if (!path.isEmpty())
            field.setText(path);
    });
    return w;
}
QByteArray readSmall(const QString& p, qint64 limit) {
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.read(limit) : QByteArray();
}
QList<BuildHistoryRow> readBuildHistory(const QString& root, const QList<BuildHistoryRow>& cached) {
    QHash<QString, const BuildHistoryRow*> previous;
    for (const auto& row : cached) previous.insert(row.directory, &row);
    QList<BuildHistoryRow> rows;
    for (const QString& group : {QStringLiteral("build_qa"), QStringLiteral("build_release")}) {
        const QDir dir(QDir(root).filePath(group));
        for (const auto& entry : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time)) {
            const auto path = entry.filePath();
            const QFileInfo manifest(path + "/manifest.json");
            const auto modified = manifest.lastModified(QTimeZone::UTC);
            if (!modified.isValid()) continue;
            const auto bytes = manifest.size();
            const auto* old = previous.value(path);
            if (old && old->modified == modified && old->bytes == bytes) {
                rows.append(*old);
                continue;
            }
            const auto obj = QJsonDocument::fromJson(readSmall(manifest.filePath(), 4 * 1024 * 1024)).object();
            if (obj.isEmpty()) continue;
            rows.append({path, obj["started_utc"].toString(), obj["status"].toString(),
                         obj["editor_profile"].toString(), modified, bytes, group == "build_release"});
        }
    }
    return rows;
}
void showBuildCapacities(QWidget* parent, const QString& archive) {
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("BSP 容量") + " · " + QDir(archive).dirName());
    auto* layout = new QVBoxLayout(&dialog);
    auto* source = new QLabel(uiText("正在读取编译日志…"));
    source->setObjectName("capacitySource");
    layout->addWidget(source);
    auto* table = new QTableWidget(0, 6);
    table->setObjectName("bspCapacityTable");
    table->setHorizontalHeaderLabels({uiText("项目"), uiText("单位"), uiText("已用量"), uiText("上限"),
                                      uiText("剩余量"), uiText("占用比例")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    layout->addWidget(table);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QFutureWatcher<BuildCapacities> job;
    QObject::connect(&job, &QFutureWatcherBase::finished, &dialog, [&] {
        const auto report = job.result();
        source->setText(report.rows.isEmpty() ? uiText("未报告") : report.stage + " · " + report.log);
        table->setRowCount(int(report.rows.size()));
        auto number = [](qint64 n, bool approximate) {
            return (approximate ? QStringLiteral("≈") : QString()) + QString::number(n);
        };
        for (int i = 0; i < report.rows.size(); ++i) {
            const auto& row = report.rows[i];
            const bool approximate = row.approximateUsed || row.approximateLimit;
            const QStringList cells{row.name, row.bytes ? uiText("字节") : uiText("个"),
                number(row.used, row.approximateUsed), number(row.limit, row.approximateLimit),
                number(row.limit - row.used, approximate),
                (approximate ? QStringLiteral("≈") : QString()) + QString::number(100 * row.fraction(), 'g', 4) + '%'};
            for (int j = 0; j < cells.size(); ++j) {
                auto* cell = new QTableWidgetItem(cells[j]);
                if (j >= 2) cell->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                table->setItem(i, j, cell);
            }
        }
    });
    job.setFuture(QtConcurrent::run(readBuildCapacities, archive));
    dialog.resize(720, 560);
    dialog.exec();
}
class LogDoubleClick final : public QObject {
public:
    LogDoubleClick(QPlainTextEdit& view, std::function<bool(const QString&)> locate)
        : QObject(&view), view(view), locate(std::move(locate)) { view.viewport()->installEventFilter(this); }
protected:
    bool eventFilter(QObject*, QEvent* event) override {
        if (event->type() != QEvent::MouseButtonDblClick) return false;
        const auto* mouse = static_cast<QMouseEvent*>(event);
        return mouse->button() == Qt::LeftButton &&
               locate(view.cursorForPosition(mouse->position().toPoint()).block().text());
    }
private:
    QPlainTextEdit& view;
    std::function<bool(const QString&)> locate;
};
void alert(QWidget* w, const Error& e) { QMessageBox::warning(w, e.code, e.message + "\n" + e.location); }
} // namespace
void Window::addToolWindow(QWidget* content, const QString& title) {
    auto* dialog = new QDialog(this, Qt::WindowTitleHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    dialog->setWindowTitle(title);
    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    // On small screens even wrapped action rows can exceed the work area.
    auto* scroll = new QScrollArea(dialog);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(content);
    content->setAutoFillBackground(false);
    layout->addWidget(scroll);
    dialog->resize(QSize(960, 680).boundedTo(screen()->availableGeometry().size() - QSize(24, 56)));
}
void Window::showToolWindow(QWidget* content) {
    auto* dialog = content->window();
    dialog->setWindowState(dialog->windowState() & ~Qt::WindowMinimized);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}
Window::Window(MapWorkspace* workspace) : QMainWindow(workspace, workspace ? Qt::Widget : Qt::Window),
    mapWorkspace(workspace), settings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio") {
    if (workspace) setWindowFlags(Qt::Widget);
    else {
        applyAppearance(settings);
        connect(QApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &Window::updateAppearanceStyle,
                Qt::QueuedConnection);
    }
    setWindowTitle(studioTitle());
    resize(1110, 730);
    if (!workspace) restoreGeometry(settings.value("editor/layout/windowGeometry").toByteArray());
    auto* file = menuBar()->addMenu(uiText("文件(&F)"));
    createAction = file->addAction(uiText("新建工程…"));
    openAction = file->addAction(uiText("打开工程…"));
    openAction->setObjectName("openProjectFile");
    connect(createAction, &QAction::triggered, this, &Window::newDialog);
    connect(openAction, &QAction::triggered, this, [this] {
        auto p = QFileDialog::getOpenFileName(this, uiText("打开工程"), {}, uiText("GAMS 工程 (project.gams)"));
        if (!p.isEmpty()) {
            if (mapWorkspace) {
                const auto input = Project::open(p);
                if (!input) return alert(this, input.error());
                if (auto* existing = mapWorkspace->findDocument(input.value().map, input.value().root)) {
                    mapWorkspace->reuse(existing, input.value());
                    rememberRecentMap(input.value().map);
                    return;
                }
            }
            auto r = openInMapWindow([&](Window& target) { return target.openProject(p); });
            if (!r)
                alert(this, r.error());
        }
    });
    addToolWindow(&explorer, uiText("工程浏览器"));
    addToolWindow(&studio, uiText("实体工作台"));
    explorer.setObjectName("projectExplorer");
    explorer.setHeaderLabels({uiText("文件类型"), uiText("路径")});
    explorer.header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    explorer.setRootIsDecorated(false);
    explorer.setAlternatingRowColors(true);
    auto* wadBrowser = new WadBrowser(this);
    resourceBrowser = new ResourceBrowser(this);
    assetsPanel = new AssetManager(this);
    wadBrowser->setObjectName("wadBrowser");
    assetsPanel->setObjectName("assetManager");
    assetsPanel->currentDraft = [this](const QString& path) -> std::optional<MapDocument> {
        if (studio.draft() && QFileInfo(studio.draft()->sourcePath()) == QFileInfo(path))
            return studio.draft()->document();
        return {};
    };
    assetsPanel->currentFgd = [this] { return studio.catalog(); };
    assetsPanel->rootsChanged = [this](const Project& changed) {
        if (changed.root == project.root && changed.map == project.map) project.assetRoots = changed.assetRoots;
        if (studio.draft() && QFileInfo(studio.draft()->sourcePath())==QFileInfo(changed.map)) {
            refreshEditorRoots();
            syncEditorWads(true);
        }
    };
    studio.assetEvidence = [this]() -> std::optional<assets::Index> {
        const auto snapshot = assetsPanel->evidence();
        if (!snapshot || !studio.draft() ||
            QFileInfo(snapshot->mapPath) != QFileInfo(studio.draft()->sourcePath())) return {};
        return snapshot;
    };
    assetsPanel->openFile = [this, wadBrowser](const QString& path, const QString& type, int member, const QString& sha) {
        QWidget* target = nullptr;
        if (type == "WAD" && wadBrowser->openWads({path}, sha, member))
            target = wadBrowser;
        else if (resourceBrowser->openFile(path, type, sha))
            target = resourceBrowser;
        if (target)
            showToolWindow(target);
        return target != nullptr;
    };
    assetsPanel->place = [this](const QString& logical) {
        const auto map = assetsPanel->placementMap();
        if (map.isEmpty()) {
            statusBar()->showMessage(uiText("请先打开工程中的 MAP，再放置资源。"));
            return;
        }
        const bool wad = logical.endsWith(".wad", Qt::CaseInsensitive);
        auto* target = showMapFile(map, {}, !wad);
        if (!target) return;
        if (wad) {
            const auto result = target->addMapWad(logical);
            if (!result) QMessageBox::warning(target, "WAD", result.error().message);
            return;
        }
        target->studio.placeAsset(logical);
    };
    connect(&explorer, &QTreeWidget::itemDoubleClicked, this, [this, wadBrowser](QTreeWidgetItem* item) {
        if (item->text(0) == "WAD" && !item->text(1).isEmpty()) {
            showToolWindow(wadBrowser);
            wadBrowser->openWads({item->text(1)});
        }
        if (item->text(0) == "MAP" && !item->text(1).isEmpty())
            showMapFile(item->text(1), {}, true);
        if (item->text(0) == "BSP" && !item->text(1).isEmpty() && !busy_)
            inspect(item->text(1));
    });
    auto page = [this](const QString& id, const QString& title) {
        auto* content = new QWidget;
        content->setObjectName(id);
        addToolWindow(content, title);
        return content;
    };
    auto* compiler = page("compilerStudio", uiText("编译工作台"));
    auto* compilerLayout = new QVBoxLayout(compiler);
    auto* source = formSection(*compilerLayout, uiText("编译输入"));
    auto* projectAssets = new QPushButton(uiText("查看工程资源…"));
    projectAssets->setObjectName("projectAssets");
    connect(projectAssets, &QPushButton::clicked, this, [this] {
        auto context = project;
        if (studio.draft() && QFileInfo(studio.draft()->sourcePath()) == QFileInfo(project.map))
            for (const auto& wad : editorWads)
                if (!context.wads.contains(wad, Qt::CaseInsensitive)) context.wads.append(wad);
        assetsPanel->setContext(context);
        showToolWindow(assetsPanel);
    });
    stage.addItem("CSG → BSP → VIS → RAD");
    stage.addItems(stageNames);
    stage.addItem(uiText("按 F9 的阶段和顺序"), "editorPlan");
    mode.addItems({uiText("检查构建（QA）"), uiText("发布构建（Release）")});
    stage.setObjectName("stage");
    mode.setObjectName("buildOutputMode");
    userPreferences::remember(stage, "compiler/workbench/stage", true);
    userPreferences::remember(mode, "compiler/workbench/outputMode", true);
    buildInput.addItems(
        {uiText("磁盘上的工程 MAP"), uiText("实体工作台的当前草稿"), uiText("编译历史中选中的快照")});
    buildInput.setObjectName("buildInput");
    userPreferences::remember(buildInput, "compiler/workbench/input", true);
    source->addRow(uiText("MAP 来源"), &buildInput);
    seedDir.setPlaceholderText(uiText("仅单独运行 BSP、VIS 或 RAD 时使用"));
    source->addRow(uiText("前置编译目录"), picker(seedDir, compiler, true));
    source->addRow(projectAssets);
    source->setAlignment(projectAssets, Qt::AlignLeft);
    auto* options = formSection(*compilerLayout, uiText("编译参数"));
    options->addRow(uiText("编译阶段"), &stage);
    options->addRow(uiText("输出类型"), &mode);
    auto* limits = new QWidget;
    auto* limitRow = new QHBoxLayout(limits);
    limitRow->setContentsMargins(0, 0, 0, 0);
    threads.setRange(0, 256);
    threads.setObjectName("buildThreads");
    threads.setSpecialValueText(uiText("编译器默认值"));
    auto* threadLabel = new QLabel(uiText("线程数"));
    threadLabel->setBuddy(&threads);
    limitRow->addWidget(threadLabel);
    limitRow->addWidget(&threads);
    timeout.setRange(1, 86400);
    timeout.setObjectName("stageTimeout");
    timeout.setSuffix(uiText(" 秒"));
    auto* timeoutLabel = new QLabel(uiText("单阶段超时"));
    timeoutLabel->setBuddy(&timeout);
    limitRow->addSpacing(10);
    limitRow->addWidget(timeoutLabel);
    limitRow->addWidget(&timeout);
    limitRow->addStretch();
    options->addRow(limits);
    visQuality.setObjectName("visQuality");
    extraRad.setObjectName("extraRad");
    visQuality.addItem(uiText("正常"), "normal");
    visQuality.addItem(uiText("快速"), "fast");
    visQuality.addItem(uiText("完整"), "full");
    options->addRow(uiText("VIS 可见性"), &visQuality);
    options->addRow(&extraRad);
    auto* buildActions = new QHBoxLayout;
    compilerLayout->addLayout(buildActions);
    buildActions->addWidget(&run);
    buildActions->addWidget(&stop);
    status.setTextFormat(Qt::PlainText);
    status.setWordWrap(true);
    buildActions->addWidget(&status, 1);
    auto* diagnostics = new QGroupBox(uiText("编译诊断"));
    compilerLayout->addWidget(diagnostics, 1);
    auto* diagnosticsLayout = new QVBoxLayout(diagnostics);
    auto* issuePage = new QSpinBox;
    issuePage->setObjectName("issuePage");
    issuePage->setAccessibleName(uiText("编译诊断"));
    issuePage->setKeyboardTracking(false);
    issuePage->hide();
    diagnosticsLayout->addWidget(issuePage);
    diagnosticsLayout->addWidget(&issues);
    connect(issuePage, &QSpinBox::valueChanged, this, [this](int page) {
        populateIssues(issues, currentReport, page);
    });
    issues.setAlternatingRowColors(true);
    issues.setObjectName("issues");
    auto* inspector = page("bspInspector", uiText("BSP 检查器"));
    auto* iv = new QVBoxLayout(inspector);
    auto* bspActions = new QHBoxLayout;
    iv->addLayout(bspActions);
    bspActions->addWidget(&loadBsp);
    bspActions->addWidget(&openEntities);
    auto* bspAssets = new QPushButton(uiText("查看 BSP 资源…"));
    bspActions->addWidget(bspAssets);
    bspActions->addStretch();
    auto* previewGroup = new QGroupBox(uiText("三维预览"));
    auto* previewLayout = new QVBoxLayout(previewGroup);
    iv->addWidget(previewGroup);
    auto* previewRow = new QGridLayout;
    previewLayout->addLayout(previewRow);
    auto* showViewer = new QPushButton(uiText("打开或重载三维预览"), inspector);
    auto* reconnect = new QPushButton(uiText("重新连接预览器"), inspector);
    auto* closePreview = new QPushButton(uiText("关闭预览场景"), inspector);
    auto* chooseWads = new QPushButton(uiText("选择预览用 WAD…"), inspector);
    previewRow->addWidget(showViewer, 0, 0);
    previewRow->addWidget(chooseWads, 0, 1);
    previewRow->addWidget(reconnect, 1, 0);
    previewRow->addWidget(closePreview, 1, 1);
    previewRow->setColumnStretch(2, 1);
    showViewer->setObjectName("open3DPreview");
    closePreview->setObjectName("close3DPreview");
    previewStatus.setObjectName("previewStatus");
    connect(chooseWads, &QPushButton::clicked, this, [this] {
        auto paths = QFileDialog::getOpenFileNames(this, uiText("选择本次预览使用的 WAD"), project.root, "WAD3 (*.wad)");
        if (!paths.isEmpty()) {
            previewWads = paths;
            previewStatus.setText(uiText("请重新加载预览以使用 ") + paths.join(", "));
        }
    });
    previewStatus.setWordWrap(true);
    previewLayout->addWidget(&previewStatus);
    preview.status = [this](QString text) { previewStatus.setText(text); };
    connect(showViewer, &QPushButton::clicked, this, [this] {
        auto path = previewPath;
        if (!QFileInfo(path).isFile())
            path = QFileDialog::getOpenFileName(this, uiText("选择要预览的 BSP"), project.root, "GoldSrc BSP (*.bsp)");
        if (path.isEmpty()) return;
        auto result = preview.open(path, previewWads);
        if (!result) { alert(this,result.error()); return; }
        if (!preview.processId()) {
            auto start = preview.launch(previewExe.text());
            if (!start) alert(this,start.error());
        }
    });
    connect(reconnect, &QPushButton::clicked, this, [this] {
        auto result = preview.launch(previewExe.text());
        if (!result) previewStatus.setText(result.error().message);
    });
    connect(closePreview, &QPushButton::clicked, this, [this] { preview.closeScene(); });
    inspected.setTextInteractionFlags(Qt::TextSelectableByMouse);
    inspected.setWordWrap(true);
    iv->addWidget(&inspected);
    resourceSummary.setWordWrap(true);
    resourceSummary.hide();
    iv->addWidget(&resourceSummary);
    connect(bspAssets, &QPushButton::clicked, this, [this] {
        if (previewPath.isEmpty())
            return;
        QFileInfo info(previewPath);
        if (info.fileName() == "level.bsp" &&
            QFileInfo::exists(info.dir().filePath("snapshot/snapshot.json"))) {
            openBuildAssets(info.absolutePath());
            return;
        }
        auto p = project;
        if (QFileInfo(project.bsp) != info) {
            p.map.clear();
            p.rad.clear();
        }
        p.bsp = previewPath;
        p.wads = previewWads;
        if (p.root.isEmpty())
            p.root = info.absolutePath();
        assetsPanel->setContext(p);
        showToolWindow(assetsPanel);
    });
    openEntities.setObjectName("openEntities");
    openEntities.setEnabled(false);
    connect(&openEntities, &QPushButton::clicked, &browser, [this] {
        browser.show();
        browser.raise();
    });
    iv->addWidget(&lumps, 1);
    lumps.setObjectName("lumps");
    lumps.verticalHeader()->hide();
    lumps.setAlternatingRowColors(true);
    lumps.setColumnCount(4);
    lumps.setHorizontalHeaderLabels({uiText("数据块"), uiText("偏移量"), uiText("字节数"), uiText("记录数")});
    lumps.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    lumps.setEditTriggers(QAbstractItemView::NoEditTriggers);
    auto* historyPage = page("buildHistory", uiText("编译历史"));
    auto* historyLayout = new QVBoxLayout(historyPage);
    auto* historySplit = new QSplitter(Qt::Vertical);
    historyLayout->addWidget(historySplit, 1);
    historySplit->addWidget(&history);
    historySplit->addWidget(&provenance);
    historySplit->setStretchFactor(1, 2);
    history.setSelectionMode(QAbstractItemView::ExtendedSelection);
    history.setAlternatingRowColors(true);
    history.setToolTip(uiText("可选中两条记录进行对比。双击记录可打开检查报告。"));
    provenance.setObjectName("buildProvenance");
    provenance.setEditTriggers(QAbstractItemView::NoEditTriggers);
    provenance.setAlternatingRowColors(true);
    provenance.verticalHeader()->hide();
    reuseQuality.setObjectName("reuseBuildQuality");
    reuseQuality.setToolTip(uiText("单选一条记录了完整可见性和光照设置的构建。"));
    connect(&reuseQuality, &QPushButton::clicked, this, [this] {
        const auto selected = history.selectedItems();
        if (selected.size() != 1)
            return;
        const auto path = selected.first()->data(Qt::UserRole).toString();
        const auto manifest = QJsonDocument::fromJson(readSmall(path + "/manifest.json", 4 * 1024 * 1024)).object();
        const auto quality = RecordedBuildQuality::fromManifest(manifest);
        if (quality)
            reviewEditorBuild(CompileAction::SaveOptions, quality->vis, quality->rad, quality->profile);
        else {
            historyDetails();
            statusBar()->showMessage(uiText("这条历史记录缺少可复用的编译设置。"));
        }
    });
    auto* filesRow = new QHBoxLayout;
    filesRow->addWidget(&frozenMap);
    filesRow->addWidget(&historyLogs);
    auto* capacities = new QPushButton(uiText("BSP 容量"));
    capacities->setObjectName("viewBspCapacities");
    capacities->setEnabled(false);
    filesRow->addWidget(capacities);
    connect(&history, &QListWidget::itemSelectionChanged, this, [this, capacities] {
        capacities->setEnabled(history.selectedItems().size() == 1);
    });
    connect(capacities, &QPushButton::clicked, this, [this] {
        const auto selected = history.selectedItems();
        if (selected.size() == 1) showBuildCapacities(this, selected.first()->data(Qt::UserRole).toString());
    });
    auto* openCopies = new QPushButton(uiText("打开副本目录"));
    openCopies->setObjectName("openBuildCopies");
    filesRow->addWidget(openCopies);
    auto* historyAssets = new QPushButton(uiText("查看资源…"));
    filesRow->addWidget(historyAssets);
    filesRow->addStretch();
    auto* historyCommands = new QHBoxLayout;
    compareVisibility.setObjectName("compareHistoryVisibility");
    historyCommands->addWidget(&compareVisibility);
    connect(&compareVisibility, &QPushButton::clicked, this, &Window::compareHistoryVisibility);
    compareTextures.setObjectName("compareHistoryTextures");
    historyCommands->addWidget(&compareTextures);
    connect(&compareTextures, &QPushButton::clicked, this, &Window::compareHistoryTextures);
    historyCommands->addStretch();
    auto* rebuildRow = new QHBoxLayout;
    rebuildRow->addWidget(&reuseQuality);
    restoreSettings.setObjectName("restoreBuildSettings");
    rebuildRow->addWidget(&restoreSettings);
    connect(&restoreSettings, &QPushButton::clicked, this, [this] { restoreHistorySettings(false); });
    rerunHistory.setObjectName("rerunHistoricalBuild");
    rerunHistory.setToolTip(uiText("用这条记录的编译设置、地图和配套资源快照立即重跑。"));
    rebuildRow->addWidget(&rerunHistory);
    connect(&rerunHistory, &QPushButton::clicked, this, [this] { restoreHistorySettings(true); });
    auto copyDirectory = [this]() -> QString {
        const auto selected = history.selectedItems();
        if (selected.size() != 1) return {};
        const QDir build(selected.first()->data(Qt::UserRole).toString());
        const QFileInfo folder(build.filePath("exports"));
        return folder.isDir() && !folder.isSymLink() && !folder.isJunction() ? folder.absoluteFilePath() : QString();
    };
    openCopies->setEnabled(false);
    connect(&history, &QListWidget::itemSelectionChanged, this, [=] { openCopies->setEnabled(!copyDirectory().isEmpty()); });
    connect(openCopies, &QPushButton::clicked, this, [this, copyDirectory] {
        const auto path = copyDirectory();
        if (path.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
            statusBar()->showMessage(uiText("无法打开本次构建的副本目录。"));
    });
    historyLayout->addLayout(filesRow);
    historyLayout->addLayout(historyCommands);
    rebuildRow->addStretch();
    historyLayout->addLayout(rebuildRow);
    historyLogs.setObjectName("viewStageLogs");
    connect(&historyLogs, &QPushButton::clicked, this, &Window::showStageLogs);
    historyAssets->setObjectName("inspectBuildAssets");
    historyAssets->setEnabled(false);
    connect(&history, &QListWidget::itemSelectionChanged, this, [this, historyAssets] {
        historyAssets->setEnabled(history.selectedItems().size() == 1);
    });
    connect(historyAssets, &QPushButton::clicked, this, [this] {
        auto items = history.selectedItems();
        if (items.size() == 1)
            openBuildAssets(items.first()->data(Qt::UserRole).toString());
    });
    frozenMap.setObjectName("viewFrozenMap");
    connect(&history, &QListWidget::itemSelectionChanged, this, &Window::historyDetails);
    connect(&frozenMap, &QPushButton::clicked, this, &Window::viewFrozenMap);
    historyDetails();
    history.setObjectName("history");
    auto* reports = page("qaReport", uiText("检查报告"));
    auto* rv = new QVBoxLayout(reports);
    auto* reportActions = new QHBoxLayout;
    rv->addLayout(reportActions);
    exportQa.setObjectName("exportQa");
    reportActions->addWidget(&exportQa);
    reportActions->addStretch();
    previousPage.setObjectName("qaPrevious");
    nextPage.setObjectName("qaNext");
    reportPage.setObjectName("qaPage");
    reportPage.setAccessibleName(uiText("报告页码"));
    reportPage.setKeyboardTracking(false);
    reportActions->addWidget(&reportRange);
    reportActions->addWidget(&previousPage);
    reportActions->addWidget(&reportPage);
    reportActions->addWidget(&nextPage);
    connect(&previousPage, &QPushButton::clicked, &reportPage, &QSpinBox::stepDown);
    connect(&nextPage, &QPushButton::clicked, &reportPage, &QSpinBox::stepUp);
    connect(&reportPage, &QSpinBox::valueChanged, this, &Window::showReportPage);
    reportPage.setRange(1, 1);
    showReportPage();
    entityWarnings.setObjectName("entityWarnings");
    entityWarnings.setAccessibleName(uiText("实体警告，双击定位"));
    entityWarnings.setToolTip(uiText("双击打开实体属性"));
    entityWarnings.setMaximumHeight(140);
    rv->addWidget(&entityWarnings);
    entityWarnings.hide();
    qa.setObjectName("qaReportBody");
    qa.setPlaceholderText(uiText("打开 BSP 或运行编译后，可在这里查看检查结果。"));
    rv->addWidget(&qa);
    auto* config = page("toolDetection", uiText("编译工具检测"));
    auto* configLayout = new QVBoxLayout(config);
    auto* cv = formSection(*configLayout, uiText("主编译器"));
    auto familyLabels = familyNames;
    familyLabels[int(Family::Mock)] = uiText("合成测试编译器");
    familyLabels[int(Family::UnifiedHLTools)] = uiText("HLTools（统一命令行）");
    family.addItems(familyLabels);
    for (int i = 0; i < familyNames.size(); ++i) family.setItemData(i, familyNames[i]);
    family.setObjectName("family");
    toolDir.setObjectName("toolDir");
    cv->addRow(uiText("编译器工具组"), &family);
    previewExe.setText(settings.value("godotExecutable", qEnvironmentVariable("GAMS_GODOT_EXECUTABLE",
        QString::fromUtf8(GAMS_DEFAULT_GODOT))).toString());
    connect(&previewExe, &QLineEdit::textChanged, this, [this](const QString& path) {
        settings.setValue("godotExecutable",path);
    });
    cv->addRow(uiText("编译器目录"), picker(toolDir, config, true));
    auto* advanced = new QPushButton(uiText("高级工具组设置…"), config);
    advanced->setCheckable(true);
    configLayout->addWidget(advanced);
    auto* overrides = formSection(*configLayout, uiText("编译器工具组"));
    advanced->setObjectName("detectionAdvancedSettings");
    overrides->parentWidget()->hide();
    connect(advanced, &QPushButton::toggled, overrides->parentWidget(), &QWidget::setVisible);
    auto stageOverride = [&](QString stageName, QComboBox& choice, QLineEdit& dir) {
        choice.addItem(uiText("跟随主工具组"));
        choice.addItems(familyLabels);
        choice.setItemData(0, "inherit");
        for (int i = 0; i < familyNames.size(); ++i) choice.setItemData(i + 1, familyNames[i]);
        choice.setObjectName(stageName + "Family");
        dir.setObjectName(stageName + "Directory");
        const auto key = "editor/compiler/" + stageName;
        choice.setCurrentIndex(qBound(0,settings.value(key+"/family",0).toInt(),int(familyNames.size())));
        dir.setText(settings.value(key+"/directory").toString());
        overrides->addRow(stageName + uiText(" 工具组"), &choice);
        auto* pathPicker=picker(dir,config,true);
        overrides->addRow(stageName + uiText(" 目录"), pathPicker);
        pathPicker->setEnabled(choice.currentIndex()>0);
        connect(&choice, &QComboBox::currentIndexChanged, this, [this, key, pathPicker, stageName](int index) {
            settings.setValue(key + "/family", index);
            pathPicker->setEnabled(index > 0);
            auto programs = settings.value("editor/compiler/programs").toMap();
            if (programs.remove(stageName)) settings.setValue("editor/compiler/programs", programs);
        });
        connect(&dir,&QLineEdit::textChanged,this,[this,key](const QString& path){
            settings.setValue(key+"/directory",path);
        });
    };
    for (int i = 0; i < stageNames.size(); ++i)
        stageOverride(stageNames[i], stageFamilies[i], stageDirectories[i]);
    auto* previewForm = formSection(*configLayout, uiText("三维预览程序"));
    previewForm->addRow(uiText("Godot 4 可执行文件"), picker(previewExe, config, false, uiText("可执行文件 (*.exe);;所有文件 (*)")));
    toolInfo.setReadOnly(true);
    toolInfo.setObjectName("toolInfo");
    toolInfo.setAccessibleName(uiText("检测结果"));
    auto* detection = new QGroupBox(uiText("检测结果"));
    configLayout->addWidget(detection, 1);
    auto* detectionLayout = new QVBoxLayout(detection);
    detectionLayout->addWidget(&detect, 0, Qt::AlignLeft);
    detectionLayout->addWidget(&toolInfo, 1);
    addToolWindow(&console, uiText("编译日志"));
    addToolWindow(resourceBrowser, uiText("资源浏览器"));
    addToolWindow(wadBrowser, uiText("WAD 浏览器"));
    addToolWindow(assetsPanel, uiText("资源管理器"));
    console.setReadOnly(true);
    console.setPlaceholderText(uiText("编译开始后，命令和输出会显示在这里。"));
    console.setLineWrapMode(QPlainTextEdit::NoWrap);
    console.setObjectName("console");
    status.setObjectName("buildStatus");
    run.setObjectName("build");
    stop.setObjectName("cancel");
    const auto profile = activeGameProfile(settings);
    const auto savedProfile = settings.value("editor/game/profiles").toMap().value(profile).toMap();
    family.setCurrentIndex(qBound(0, settings.value("family", int(profileCompilerFamily(profile, savedProfile))).toInt(),
                                  int(familyNames.size() - 1)));
    toolDir.setText(settings.value("toolDir").toString());
    threads.setValue(settings.value("threads", 0).toInt());
    timeout.setValue(settings.value("timeout", 600).toInt());
    const auto savedVis = settings.value("visQuality", settings.value("fullVis", false).toBool() ? "full" : "normal");
    visQuality.setCurrentIndex(qMax(0, visQuality.findData(savedVis)));
    extraRad.setChecked(settings.value("extraRad", false).toBool());
    auto refresh = [this] {
        const auto bundled = bundledCompilerDirectory(Family(family.currentIndex()),
            ToolArchitecture(settings.value("editor/compiler/architecture").toInt()));
        toolInfo.setPlainText(toolDir.text().isEmpty() && stagePaths("editor/compiler/programs").isEmpty() && bundled.isEmpty()
                                  ? uiText("尚未配置编译器。") : uiText("尚未检测，请点击「检测编译器」。"));
    };
    connect(&family, &QComboBox::currentIndexChanged, this, [this, refresh](int index) {
        settings.setValue("family", index);
        settings.remove("editor/compiler/architecture");
        auto programs = settings.value("editor/compiler/programs").toMap();
        for (int i = 0; i < stageNames.size(); ++i)
            if (!stageFamilies[i].currentIndex()) programs.remove(stageNames[i]);
        settings.setValue("editor/compiler/programs", programs);
        refreshCompilerResources();
        refresh();
    });
    connect(&toolDir, &QLineEdit::textChanged, this, [this, refresh](const QString& path) {
        settings.setValue("toolDir", path);
        refreshCompilerResources();
        refresh();
    });
    refresh();
    connect(&threads, &QSpinBox::valueChanged, this, [this](int n) { settings.setValue("threads", n); });
    connect(&timeout, &QSpinBox::valueChanged, this, [this](int n) { settings.setValue("timeout", n); });
    connect(&visQuality, &QComboBox::currentIndexChanged, this, [this]() { settings.setValue("visQuality", visQuality.currentData()); });
    connect(&extraRad, &QCheckBox::toggled, this, [this](bool on) { settings.setValue("extraRad", on); });
    connect(&run, &QPushButton::clicked, this, &Window::compile);
    connect(&stop, &QPushButton::clicked, this, [this] {
        if (adapter)
            adapter->cancel();
    });
    connect(&detect, &QPushButton::clicked, this, &Window::probe);
    connect(&loadBsp, &QPushButton::clicked, this, [this] {
        auto p = QFileDialog::getOpenFileName(this, uiText("选择要检查的 BSP"), project.root, "GoldSrc BSP (*.bsp)");
        if (!p.isEmpty())
            inspect(p);
    });
    connect(&exportQa, &QPushButton::clicked, this, [this] {
        Project target = project;
        if (target.root.isEmpty())
            target.root = QFileDialog::getExistingDirectory(this, uiText("选择保存检查报告的工程目录"));
        if (target.root.isEmpty())
            return;
        auto w = newWorkspace(target, false);
        if (!w) {
            alert(this, w.error());
            return;
        }
        auto ok = currentReport.save(w.value());
        if (!ok)
            alert(this, ok.error());
        else
            statusBar()->showMessage(uiText("报告已保存到 ") + w.value());
    });
    connect(&history, &QListWidget::itemActivated, this, [this] { showHistory(); });
    auto locateEntity = [this](QListWidgetItem* item) {
        browser.locate(item->data(Qt::UserRole + 1).toString(), item->data(Qt::UserRole + 2).toInt());
    };
    connect(&entityWarnings, &QListWidget::itemActivated, this, locateEntity);
    connect(&entityWarnings, &QListWidget::itemDoubleClicked, this, locateEntity);
    connect(&issues, &QListWidget::itemDoubleClicked, this, locateEntity);
    connect(&issues, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (item->data(Qt::UserRole + 1).isValid()) {
            browser.locate(item->data(Qt::UserRole + 1).toString(), item->data(Qt::UserRole + 2).toInt());
            return;
        }
        auto pos = item->data(Qt::UserRole).toInt();
        if (pos <= 0)
            return;
        if (locateLogLine(item->data(Qt::UserRole + 3).toString(), logArchive)) return;
        const auto block = historyLog::locate(console, pos);
        if (!block.isValid()) {
            statusBar()->showMessage(uiText("无法读取 build.log 第 %1 行。").arg(pos), 8000);
            return;
        }
        showToolWindow(&console);
        QTextCursor cursor(block);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        console.setTextCursor(cursor);
        console.centerCursor();
    });
    connect(&watcher, &QFutureWatcher<JobView>::finished, this, [this] {
        flushLog();
        auto v = watcher.result();
        setBusy(false);
        if (v.kind == "build") {
            historyLog::finishLive(console);
            if (!v.details.isEmpty()) console.appendPlainText(v.details);
            if (lastEditorBuild.pending()) {
                lastEditorBuild.finish(v.path, v.status, v.report);
                editor->refreshBuildAnswers();
            }
            v.status = buildStatus(v.status);
            logArchive = v.path;
        }
        status.setText(v.status);
        statusBar()->showMessage(v.kind == "build" && !v.details.isEmpty() ? v.details : v.status + " " + v.path);
        if (v.kind == "probe")
            toolInfo.setPlainText(v.details);
        else {
            applyReport(v.report);
            inspected.setText(v.path);
            previewPath = v.kind == "build" ? QDir(v.path).filePath("level.bsp") : v.path;
            if (v.kind == "build" && v.historyGeneration == historyGeneration)
                updateHistory(v.history);
        }
        if (closePending_)
            close();
    });
    connect(&logTimer, &QTimer::timeout, this, &Window::flushLog);
    logTimer.start(100);
    status.setText(uiText("尚未打开工程"));
    toolResources = compilerResources(Family(family.currentIndex()), toolDir.text(),
                ToolArchitecture(settings.value("editor/compiler/architecture").toInt()));
    setupEditor(file);
    autosaveTimer.setParent(this);
    autosaveTimer.setObjectName("mapAutosaveTimer");
    connect(&autosaveTimer, &QTimer::timeout, this, &Window::autosave);
    configureAutosave();
    setBusy(false);
}
void Window::flushLog() {
    QStringList lines;
    QString path;
    bool dropped;
    {
        QMutexLocker lock(&logMutex);
        lines.swap(pendingLog);
        pendingChars = 0;
        path = pendingLogPath;
        dropped = std::exchange(droppedLog, false);
    }
    if (!lines.isEmpty())
        historyLog::appendLive(console, lines.join('\n'), path, dropped);
}
void Window::setBusy(bool value) {
    busy_ = value;
    if (value) rerunHistory.setEnabled(false);
    else if (history.selectedItems().size() == 1) historyDetails();
    for (auto* w : QList<QWidget*>{&stage, &mode, &threads, &visQuality, &extraRad, &timeout, &family, &toolDir,
                                   &seedDir, &detect, &loadBsp, &history, &buildInput})
        w->setEnabled(!value);
    if (auto* advanced = findChild<QPushButton*>("detectionAdvancedSettings")) {
        advanced->setEnabled(!value);
        stageFamilies.front().parentWidget()->setEnabled(!value);
    }
    if (toolDir.parentWidget())
        toolDir.parentWidget()->setEnabled(!value);
    if (seedDir.parentWidget())
        seedDir.parentWidget()->setEnabled(!value);
    openAction->setEnabled(!value);
    createAction->setEnabled(!value);
    run.setEnabled(!value && !project.root.isEmpty());
    stop.setEnabled(value && bool(adapter));
    cancelBuildAction->setEnabled(stop.isEnabled());
    exportQa.setEnabled(!value && !currentReport.items.isEmpty());
}
void Window::launch(std::function<JobView()> job) {
    ++reportGeneration;
    setBusy(true);
    status.setText(uiText("正在处理…"));
    watcher.setFuture(QtConcurrent::run(std::move(job)));
}
void Window::closeEvent(QCloseEvent* event) {
    if (busy_) {
        closePending_ = true;
        if (adapter)
            adapter->cancel();
        event->ignore();
        return;
    }
    if (mapWorkspace) {
        event->ignore();
        mapWorkspace->requestClose(this);
        return;
    }
    if (studio.allowDiscard()) {
        saveLastWindow();
        QMainWindow::closeEvent(event);
    } else {
        closePending_ = false;
        event->ignore();
    }
}
void Window::newDialog() {
    QDialog dlg(this);
    dlg.setWindowTitle(uiText("新建制图工程"));
    dlg.resize(660, 290);
    QFormLayout f(&dlg);
    QLineEdit root, map, rad, bsp;
    QPlainTextEdit wads;
    wads.setMaximumHeight(75);
    f.addRow(uiText("工程文件夹"), picker(root, &dlg, true));
    f.addRow(uiText("已有 MAP（可选）"), picker(map, &dlg, false, "MAP (*.map)"));
    auto* select = new QPushButton(uiText("选择 WAD 纹理包…"), &dlg);
    f.addRow(select, &wads);
    connect(select, &QPushButton::clicked, &dlg, [&] {
        auto paths = QFileDialog::getOpenFileNames(&dlg, uiText("选择 WAD 文件"), {}, "WAD (*.wad)");
        if (!paths.isEmpty())
            wads.setPlainText(paths.join('\n'));
    });
    f.addRow(uiText("光照定义（可选）"), picker(rad, &dlg, false, "RAD (*.rad)"));
    f.addRow(uiText("已有 BSP（可选）"), picker(bsp, &dlg, false, "BSP (*.bsp)"));
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(uiText("创建工程"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    f.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (root.text().trimmed().isEmpty()) {
            QMessageBox::warning(&dlg, uiText("工程目录"), uiText("请选择工程目录。"));
            return;
        }
        Project p{root.text(), map.text(), rad.text(), bsp.text(),
                  wads.toPlainText().split('\n', Qt::SkipEmptyParts)};
        auto r = openInMapWindow([&](Window& target) { return target.createProject(p); });
        if (!r)
            alert(&dlg, r.error());
        else
            dlg.accept();
    });
    dlg.exec();
}
Result<bool> Window::createProject(const Project& p) {
    Project initial=p;
    QTemporaryFile starter;
    if (p.map.isEmpty() && p.bsp.isEmpty()) {
        const auto root=QFileInfo(p.root).canonicalFilePath();
        if(root.isEmpty() || gameTree(root))return Error{"project.root",uiText("请选择游戏目录之外的工程文件夹。"),p.root};
        auto bytes=readMapBytes(untitledMapPath);
        if(!bytes)return bytes.error();
        MapDraft seed(MapDocument::parse(bytes.value()).value());
        QStringList names;
        for(const auto& wad:p.wads)names<<QFileInfo(wad).fileName();
        if(!names.isEmpty()) {
            auto result=seed.apply(0,{{PairAction::Append,0,0,"wad",names.join(';')}});
            if(!result)return result.error();
        }
        starter.setFileTemplate(QDir(root).filePath(".gams-map-XXXXXX.tmp"));
        const auto mapBytes=seed.document().originalBytes();
        if(!starter.open() || starter.write(mapBytes)!=mapBytes.size() || !starter.flush())
            return Error{"project.map",uiText("无法创建起始地图。"),root};
        starter.close();
        initial.map=QDir(root).filePath("untitled.map");
        if(!starter.rename(initial.map))return Error{"project.map",uiText("请选择空文件夹，或指定已有 MAP。"),initial.map};
    }
    auto c = initial.create();
    if (!c)
        return c;
    starter.setAutoRemove(false);
    return openProject(QDir(p.root).filePath("project.gams"));
}
Result<bool> Window::openProject(const QString& path) {
#ifdef GAMS_QA_TRACE
    QaOperation trace(this,"open_project");
    trace.result = "not_opened";
#endif
    auto p = Project::open(path);
    if (!p) {
#ifdef GAMS_QA_TRACE
        if (trace.session) trace.session->error(p.error().code);
#endif
        return p.error();
    }
    const auto source = p.value().map;
    QString mapPath = source.isEmpty() ? untitledMapPath : source;
    if (!studio.openMap(mapPath))
        return Error{"project.map", uiText("未切换工程。请检查地图文件或保留当前草稿。"), mapPath};
    bindProject(p.value(), path);
    rememberRecentMap(source);
#ifdef GAMS_QA_TRACE
    trace.result = "opened";
#endif
    return true;
}
void Window::bindProject(const Project& input, const QString& path) {
    project = input;
    project.assetRoots=AssetManager::configuredRoots(project);
    refreshEditorRoots();
    historyRoot = project.root;
    knownWads.clear();
    rememberWads(project.wads);
    logArchive.clear();
    liveMapHash.clear();
    historyLog::clear(console);
    syncEditorWads(true);
    assetsPanel->setContext(project);
    preview.closeScene();
    previewPath = project.bsp;
    previewWads = project.wads;
    buildInput.setCurrentIndex(userPreferences::index("compiler/workbench/input", buildInput.count(), 0));
    explorer.clear();
    auto row = [&](QString type, QString val) { new QTreeWidgetItem(&explorer, {type, val}); };
    row(uiText("工程"), path);
    row("MAP", project.map);
    for (auto& w : project.wads)
        row("WAD", w);
    row("RAD", project.rad);
    row("BSP", project.bsp);
    updateMapWindowTitle();
    seedDir.clear();
    inspected.clear();
    applyReport({});
    status.setText(uiText("已打开工程"));
    loadProjectHistory();
    setBusy(false);
}
QMap<Stage, QString> Window::stagePaths(const QString& key) const {
    const auto paths = settings.value(key).toMap();
    QMap<Stage, QString> result;
    for (int i = 0; i < stageNames.size(); ++i) {
        const auto path = paths.value(stageNames[i]).toString().trimmed();
        if (!path.isEmpty()) result.insert(Stage(i), path);
    }
    return result;
}
QMap<Stage, StageBackend> Window::selectedStageBackends() const {
    QMap<Stage, StageBackend> result;
    for (int i = 0; i < stageNames.size(); ++i) {
        const int index = stageFamilies[i].currentIndex();
        if (index > 0) result.insert(Stage(i), {Family(index - 1), stageDirectories[i].text()});
    }
    return result;
}
void Window::probe() {
    if (busy_)
        return;
    const QString dir = toolDir.text();
    adapter = adapterFor(Family(family.currentIndex()));
    adapter->architecture = ToolArchitecture(settings.value("editor/compiler/architecture").toInt());
    auto a = adapter;
    const auto backends = selectedStageBackends();
    const auto programs = stagePaths("editor/compiler/programs");
    launch([dir, a, backends, programs] {
        QTemporaryDir work;
        QStringList lines;
        bool ok = work.isValid();
        if (ok)
            for (int i = 0; i < 4; ++i) {
                const auto backend = backends.constFind(Stage(i));
                auto selected = a;
                auto directory = dir;
                if (backend != backends.cend()) {
                    selected = adapterFor(backend->family);
                    selected->shareCancellation(*a);
                    directory = backend->directory;
                }
                auto p = selected->detect(Stage(i), directory, work.path(), programs.value(Stage(i)));
                ok &= bool(p);
                if (p)
                    lines << stageNames[i] + "  " + p.value().version + "\n" + p.value().program + "\n" +
                                 p.value().flags.join(' ') +
                                 (p.value().rejected.isEmpty()
                                      ? QString()
                                      : uiText("\n不支持的参数：") + p.value().rejected.join(' ')) +
                                 "\n";
                else
                    lines << stageNames[i] + "  " + p.error().message + "  " + p.error().location;
                if (a->isCancelled())
                    break;
            }
        return JobView{
            "probe", ok ? uiText("已检测到四个编译阶段") : uiText("编译器检测未完成"), dir, lines.join('\n'), {}};
    });
}
void Window::compile() {
    if (busy_ || project.root.isEmpty())
        return;
    if (!settings.value("editor/game/enabled", true).toBool()) {
        status.setText(uiText("当前游戏配置已停用，请在游戏配置页启用地图编译。"));
        return;
    }
    BuildRequest req;
    req.project = project;
    const auto resources = settings.value("editor/game/resources").toMap();
    req.project.assetRoots = gameSearchRoots(resources, project.assetRoots, project.root);
    if (buildInput.currentIndex() == 1) {
        const auto& draft = studio.draft();
        if (!draft || QFileInfo(draft->sourcePath()) != QFileInfo(project.map)) {
            status.setText(uiText("请先在实体工作台打开本工程的 MAP 草稿。"));
            return;
        }
        req.draft = BuildMapRevision::capture(*draft);
        req.project.wads = editorWads;
    } else if (buildInput.currentIndex() == 2) {
        const auto selected = history.selectedItems();
        if (selected.size() != 1) {
            status.setText(uiText("请在编译历史中选中一条带快照的记录。"));
            return;
        }
        req.snapshotBuild = selected.first()->data(Qt::UserRole).toString();
    } else {
        req.diskWadCandidates = configuredWads();
    }
    if (stage.currentData() == "editorPlan")
        applyEditorStages(req);
    else if (stage.currentIndex())
        req.single = Stage(stage.currentIndex() - 1);
    startBuild(std::move(req));
}
void Window::startBuild(BuildRequest req, std::optional<GamePlaytest> playtest) {
    req.packageForPlaytest = playtest.has_value();
    req.smallBrushVolume = settings.value("editor/build/smallBrushVolume", defaultSmallBrushVolume).toDouble();
    req.embedTextures = settings.value("editor/build/embedTextures", true).toBool();
    req.repairCarvedSurfaces = settings.value("editor/build/repairCarvedSurfaces", false).toBool();
    req.toolDirectory = toolDir.text().trimmed();
    if (req.toolDirectory.isEmpty())
        req.toolDirectory = bundledCompilerDirectory(Family(family.currentIndex()),
            ToolArchitecture(settings.value("editor/compiler/architecture").toInt()));
    req.programs = stagePaths("editor/compiler/programs");
    req.stageArguments = stagePaths("editor/build/stageArguments");
    req.expectedOutputs = stagePaths("editor/build/expectedOutputs");
    const auto updatedOutputs = settings.value("editor/build/requireUpdatedOutputs").toStringList();
    for (int i = 0; i < stageNames.size(); ++i)
        if (updatedOutputs.contains(stageNames[i])) req.requireUpdatedOutputs.insert(Stage(i));
    const auto copyPlans = settings.value("editor/build/fileCopies").toMap();
    for (int i = 0; i < stageNames.size(); ++i)
        req.fileCopies.insert(Stage(i), stageFileCopies(copyPlans.value(stageNames[i]).toList()));
    req.stageBackends = selectedStageBackends();
    req.seedDirectory = seedDir.text();
    req.release = mode.currentIndex() == 1;
    const auto vis = visQuality.currentData();
    const bool runVis = req.single ? *req.single == Stage::VIS : req.includeVis;
    const bool runRad = req.single ? *req.single == Stage::RAD : req.includeRad;
    req.options = {threads.value(), runVis && vis == "full", runRad && extraRad.isChecked(),
                   runVis && vis == "fast", req.options.onlyEntities};
    req.timeoutMs = timeout.value() * 1000;
    // Only the editor F9 path supplies a profile. Capture after all input transforms are configured.
    if (!req.editorProfile.isEmpty()) {
        lastEditorBuild.begin(req);
        editor->refreshBuildAnswers();
    }
    launchBuild(std::move(req), Family(family.currentIndex()), playtest);
}
void Window::launchBuild(BuildRequest req, Family toolFamily, std::optional<GamePlaytest> playtest) {
    req.fgd = studio.catalog();
    historyRoot = req.project.root;
    adapter = adapterFor(toolFamily);
    adapter->architecture = ToolArchitecture(settings.value("editor/compiler/architecture").toInt());
    auto a = adapter;
    ++resourceCheckGeneration;
    logArchive.clear();
    liveMapHash = req.draft && req.snapshotBuild.isEmpty() && !req.map2Curve
                      ? req.draft->map.sha256() : QString();
    historyLog::clear(console);
    applyReport({});
    pendingLogPath.clear();
    launch([this, req, a, playtest, cached = historyRows, generation = ++historyGeneration] {
        auto log = [this](const QString& s) {
            QMutexLocker lock(&logMutex);
            pendingLog.append(s);
            pendingChars += s.size() + 1;
            while (pendingLog.size() > 1 && (pendingLog.size() > 4096 || pendingChars > 512 * 1024)) {
                pendingChars -= pendingLog.first().size() + 1;
                pendingLog.removeFirst();
                droppedLog = true;
            }
        };
        auto r = build(req, *a, log, [this](const QString& path) {
            QMutexLocker lock(&logMutex);
            pendingLogPath = path;
        });
        QString message;
        if (playtest && r.status == "succeeded" && !a->isCancelled()) {
            const auto started = playtest->start(r, [a] { return a->isCancelled(); });
            message = started ? uiText("已请求游戏加载地图 %1").arg(started.value())
                              : uiText("编译成功，游戏测试启动失败：%1").arg(started.error().message + " " + started.error().location);
        }
        return JobView{"build", r.status, r.directory, message, r.report,
                       readBuildHistory(req.project.root, cached), generation};
    });
}
void Window::inspect(const QString& path) {
    if (busy_)
        return;
    adapter.reset();
    launch([path] {
        auto r = evaluate(readBsp(path));
        return JobView{"inspect", r.failed() ? uiText("BSP 检查失败") : uiText("BSP 检查完成"), path, {}, r};
    });
}
void Window::showReportPage() {
    const auto& rep = currentReport;
    static const QHash<QString, ReportLanguage> languages{{"en", ReportLanguage::English}, {"ru", ReportLanguage::Russian},
                                                          {"ja", ReportLanguage::Japanese}, {"ko", ReportLanguage::Korean}};
    const int total = int(rep.items.size());
    const int page = reportPage.value();
    const int first = (page - 1) * findingsPerPage;
    const bool paged = reportPage.maximum() > 1;
    previousPage.setVisible(paged);
    nextPage.setVisible(paged);
    reportPage.setVisible(paged);
    reportRange.setVisible(paged);
    previousPage.setEnabled(page > 1);
    nextPage.setEnabled(page < reportPage.maximum());
    if (rep.items.isEmpty()) {
        qa.clear();
        return;
    }
    const Report visible{rep.items.mid(first, findingsPerPage), rep.stats};
    reportRange.setText(QString("%1–%2 / %3").arg(first + 1).arg(first + visible.items.size()).arg(total));
    qa.setHtml(visible.html(false, languages.value(uiLanguage(), ReportLanguage::Chinese)));
    qa.moveCursor(QTextCursor::Start);
}
void Window::refreshReportLabels() {
    showReportPage();
    const auto& rep = currentReport;
    const auto tex = rep.stats["texture_summary"].toObject();
    const auto light = rep.stats["lightmap_summary"].toObject();
    resourceSummary.setVisible(!tex.isEmpty());
    resourceSummary.setText(
        uiText("%1 个纹理槽（内嵌 %2 个，外部 %3 个） · %4 个受光面 · 光照数据 %5 字节 · 纹理尺寸 %6")
            .arg(rep.stats["texture_slots"].toInteger())
            .arg(tex["embedded"].toInteger())
            .arg(tex["external"].toInteger())
            .arg(light["lit_faces"].toInteger())
            .arg(rep.stats["lighting_bytes"].toInteger())
            .arg(tex["dimensions"].toObject().keys().join(", ")));
}
void Window::applyReport(const Report& rep) {
    ++reportGeneration;
    currentReport = rep;
    {
        const QSignalBlocker block(reportPage);
        const int pages = rep.items.isEmpty() ? 1 : 1 + int((rep.items.size() - 1) / findingsPerPage);
        reportPage.setRange(1, pages);
        reportPage.setSuffix(QString(" / %1").arg(pages));
        reportPage.setValue(1);
    }
    populateIssues(issues, rep, 1, &entityWarnings);
    const auto graph = rep.stats.value("entity_qa").toObject();
    browser.setGraph(graph);
    const auto digest = graph.value("bsp_sha256").toString();
    const auto count = graph.value("records").toArray().size();
    openEntities.setEnabled(!digest.isEmpty() && count > 0);
    lumps.setRowCount(0);
    refreshReportLabels();
    for (auto v : rep.stats["lumps"].toArray()) {
        auto obj = v.toObject();
        int idx = lumps.rowCount();
        lumps.insertRow(idx);
        int col = 0;
        for (auto key : {"name", "offset", "bytes", "records"})
            lumps.setItem(idx, col++, new QTableWidgetItem(obj[key].toVariant().toString()));
    }
    exportQa.setEnabled(!busy_ && !rep.items.isEmpty());
}
void Window::loadProjectHistory() {
    const auto generation = ++historyGeneration;
    history.clear();
    historyRows.clear();
    // Small archives are immediately available to commands that open a project.
    int count = 0;
    for (const QString& group : {QStringLiteral("build_qa"), QStringLiteral("build_release")}) {
        QDirIterator it(QDir(historyRoot).filePath(group), QDir::Dirs | QDir::NoDotAndDotDot);
        while (it.hasNext()) {
            it.next();
            if (++count <= 32) continue;
            auto* job = new QFutureWatcher<QList<BuildHistoryRow>>(this);
            connect(job, &QFutureWatcherBase::finished, this, [this, job, generation] {
                job->deleteLater();
                if (generation == historyGeneration) updateHistory(job->result());
            });
            job->setFuture(QtConcurrent::run([root = historyRoot] { return readBuildHistory(root, {}); }));
            return;
        }
    }
    if (count) updateHistory(readBuildHistory(historyRoot, {}));
}
void Window::updateHistory(const QList<BuildHistoryRow>& rows) {
    history.clearSelection();
    history.setCurrentItem(nullptr);
    QSet<QString> paths;
    for (const auto& row : rows) paths.insert(row.directory);
    QHash<QString, QListWidgetItem*> existing;
    for (int i = history.count() - 1; i >= 0; --i) {
        auto* item = history.item(i);
        const auto path = item->data(Qt::UserRole).toString();
        if (paths.contains(path)) existing.insert(path, item);
        else delete history.takeItem(i);
    }
    int index = 0;
    for (const auto& row : rows) {
        auto* item = existing.value(row.directory);
        const bool added = !item;
        if (added) {
            item = new QListWidgetItem;
            item->setData(Qt::UserRole, row.directory);
        }
        QStringList summary{row.started, row.release ? uiText("发布构建") : uiText("检查构建"), buildStatus(row.status)};
        if (!row.profile.isEmpty()) summary << row.profile;
        summary << QFileInfo(row.directory).fileName();
        const auto text = summary.join("   ");
        if (added || item->text() != text) {
            item->setText(text);
            item->setData(Qt::UserRole + 1, QDateTime::fromString(row.started, Qt::ISODate));
        }
        if (added) history.insertItem(index, item);
        else if (history.item(index) != item) history.insertItem(index, history.takeItem(history.row(item)));
        ++index;
    }
    historyRows = rows;
}
void Window::restoreHistorySettings(bool rerun) {
    const auto selected = history.selectedItems();
    if (busy_ || selected.size() != 1) return;
    const auto dir = selected.first()->data(Qt::UserRole).toString();
    const auto manifest = QJsonDocument::fromJson(readSmall(dir + "/manifest.json", 4 * 1024 * 1024)).object();
    const auto snapshotId = manifest["snapshot_id"].toString();
    if (rerun && (snapshotId.isEmpty() || !QFileInfo(dir + "/snapshot/snapshot.json").isFile())) {
        statusBar()->showMessage(uiText("这条记录缺少编译输入快照。"));
        return;
    }
    if (rerun && !settings.value("editor/game/enabled", true).toBool()) {
        statusBar()->showMessage(uiText("当前游戏配置已停用，请在游戏配置页启用地图编译。"));
        return;
    }
    const auto record = readHistoricalBuild(manifest);
    if (!record) {
        statusBar()->showMessage(record.error().message);
        return;
    }
    const auto& historical = record.value();
    const auto& req = historical.request;
    for (auto it = historical.toolHashes.cbegin(); it != historical.toolHashes.cend(); ++it) {
        const auto program = req.programs.value(it.key());
        const auto hash = hashFile(program);
        if (!hash || hash.value() != it.value() || !QFileInfo(program).isExecutable()) {
            statusBar()->showMessage(stageNames[int(it.key())] + uiText(" 工具缺失或已更改，无法恢复：") + program);
            return;
        }
    }
    QVariantMap programs, arguments, outputs, copies;
    QStringList updated;
    for (int i = 0; i < stageNames.size(); ++i) {
        const auto name = stageNames[i];
        const auto s = Stage(i);
        if (!req.programs.value(s).isEmpty()) programs[name] = req.programs.value(s);
        if (!req.stageArguments.value(s).isEmpty()) arguments[name] = req.stageArguments.value(s);
        if (!req.expectedOutputs.value(s).isEmpty()) outputs[name] = req.expectedOutputs.value(s);
        if (req.requireUpdatedOutputs.contains(s)) updated << name;
        QVariantList commands;
        for (const auto& copy : req.fileCopies.value(s))
            commands.append(QVariantMap{{"source", copy.source}, {"destination", copy.destination}, {"enabled", copy.enabled}});
        if (!commands.isEmpty()) copies[name] = commands;
    }
    settings.setValue("editor/build/stageArguments", arguments);
    settings.setValue("editor/build/expectedOutputs", outputs);
    settings.setValue("editor/build/requireUpdatedOutputs", updated);
    settings.setValue("editor/build/fileCopies", copies);
    settings.setValue("editor/build/embedTextures", req.embedTextures);
    settings.setValue("editor/build/repairCarvedSurfaces", req.repairCarvedSurfaces);
    settings.setValue("editor/build/smallBrushVolume", req.smallBrushVolume);
    settings.setValue("editor/build/visibleOnly", historical.visibleOnly);
    settings.setValue("editor/build/qualityProfile", QStringLiteral("自定义"));
    settings.setValue("editor/build/csgMode", req.includeCsg ? (req.options.onlyEntities ? "entities" : "normal") : "off");
    settings.setValue("editor/build/bspMode", req.includeBsp ? "normal" : "off");
    settings.setValue("editor/build/includeVis", req.includeVis);
    settings.setValue("editor/build/includeRad", req.includeRad);
    settings.setValue("editor/build/lightFirst", req.lightFirst);
    family.setCurrentIndex(int(historical.family));
    settings.remove("editor/compiler/architecture"); // History restores the exact recorded executables.
    toolDir.setText(req.toolDirectory);
    for (int i = 0; i < stageNames.size(); ++i) {
        const auto backend = req.stageBackends.constFind(Stage(i));
        const bool inherit = backend == req.stageBackends.cend();
        stageFamilies[i].setCurrentIndex(inherit ? 0 : int(backend->family) + 1);
        stageDirectories[i].setText(inherit ? QString() : backend->directory);
    }
    settings.setValue("editor/compiler/programs", programs);
    threads.setValue(req.options.threads);
    timeout.setValue(req.timeoutMs / 1000);
    visQuality.setCurrentIndex(visQuality.findData(req.options.fastVis ? "fast" : req.options.fullVis ? "full" : "normal"));
    extraRad.setChecked(req.options.extraRad);
    mode.setCurrentIndex(req.release ? 1 : 0);
    seedDir.setText(req.seedDirectory);
    stage.setCurrentIndex(stage.findData("editorPlan"));
    if (rerun) {
        auto replay = req;
        replay.snapshotBuild = dir;
        replay.expectedSnapshotId = snapshotId;
        replay.expectedStages = manifest["stages"].toArray();
        replay.project.root = historyRoot;
        const auto roots = historyRoot == project.root ? project.assetRoots : editorAssetRoots;
        replay.project.assetRoots = gameSearchRoots(settings.value("editor/game/resources").toMap(), roots, historyRoot);
        buildInput.setCurrentIndex(2);
        statusBar()->showMessage(uiText("正在按历史设置和输入快照重跑 ") + QFileInfo(dir).fileName());
        launchBuild(std::move(replay), historical.family);
        return;
    }
    statusBar()->showMessage(uiText("已恢复编译设置。按 F9 编译当前草稿，或在编译工作台选择输入后开始。"));
}
void Window::historyDetails() {
    const auto selected = history.selectedItems();
    provenance.clear();
    provenance.setRowCount(0);
    provenance.setColumnCount(0);
    frozenMap.setEnabled(false);
    historyLogs.setEnabled(selected.size() == 1);
    compareVisibility.setEnabled(selected.size() == 2);
    compareTextures.setEnabled(selected.size() == 2);
    reuseQuality.setEnabled(false);
    restoreSettings.setEnabled(false);
    rerunHistory.setEnabled(false);
    restoreSettings.setToolTip(uiText("请选择一条记录了各阶段命令的构建。"));
    if (selected.isEmpty() || selected.size() > 2)
        return;
    QStringList headers{uiText("项目")};
    QList<QMap<QString, QString>> builds;
    QStringList fields;
    for (auto* item : selected) {
        const auto path = item->data(Qt::UserRole).toString();
        const auto m = QJsonDocument::fromJson(readSmall(path + "/manifest.json", 4 * 1024 * 1024)).object();
        const auto revision = m["map_revision"].toObject();
        headers << QFileInfo(path).fileName();
        QMap<QString, QString> values;
        auto add = [&](const QString& name, const QString& value) {
            if (!fields.contains(name))
                fields << name;
            values.insert(name, value.isEmpty() ? uiText("未记录") : value);
        };
        add(uiText("状态"), buildStatus(m["status"].toString()));
        if (m.contains("editor_profile"))
            add(uiText("F9 编译方案"), m["editor_profile"].toString());
        auto addDuration = [&](const QString& label, const QJsonObject& record) {
            const auto ms = record.value("elapsed_ms").toInteger(-1);
            if (ms >= 0)
                add(label, ms < 1000 ? QString("%1 ms").arg(ms)
                                     : uiText("%1 秒").arg(ms / 1000.0, 0, 'f', 3));
        };
        addDuration(uiText("构建总用时"), m);
        const auto expected = m["expected_outputs"].toObject();
        const auto outputModes = m["output_check_modes"].toObject();
        const auto checkLabel = [&](const QString& name) {
            QString label = expected.value(name).toString();
            if (outputModes.value(name) == "created_or_updated") label += uiText(" · 本阶段新建或更新");
            return label;
        };
        for (auto it = expected.begin(); it != expected.end(); ++it)
            add(it.key() + uiText(" 文件检查"), checkLabel(it.key()) + uiText(" · 未执行检查"));
        for (const auto value : m["stages"].toArray()) {
            const auto record = value.toObject();
            const auto name = record["stage"].toString();
            addDuration(name + uiText(" 用时"), record);
            int copyIndex = 0;
            for (const auto copyEntry : record["file_copies"].toArray()) {
                const auto copy = copyEntry.toObject();
                QString statusText = uiText("未执行");
                if (copy.contains("copied")) statusText = copy["copied"].toBool() ? uiText("已复制") : uiText("失败");
                add(name + uiText(" 文件复制 %1").arg(++copyIndex),
                    copy["source"].toString() + " → " + copy["destination"].toString() +
                    " · " + statusText);
            }
            if (expected.contains(name) && (record.contains("output_found") || record.contains("output_check_result"))) {
                const QMap<QString, QString> outcomes{{"created", uiText("已新建")}, {"updated", uiText("已更新")},
                    {"unchanged", uiText("内容未变")}, {"unreadable", uiText("无法读取")}};
                const auto outcome = outcomes.value(record["output_check_result"].toString(),
                                                    record["output_found"].toBool() ? uiText("已找到") : uiText("缺失"));
                add(name + uiText(" 文件检查"), checkLabel(name) + " · " + outcome);
            }
        }
        if (m.contains("planned_stages"))
            add(uiText("编译阶段"), m["planned_stages"].toVariant().toStringList().join(" → "));
        if (revision["visible_only"].toBool())
            add(uiText("编译对象"), uiText("仅可见对象"));
        if (m["options"].toObject()["only_entities"].toBool())
            add(uiText("CSG 模式"), uiText("仅更新实体"));
        add(uiText("MAP 来源"), mapSource(m["input_kind"].toString()));
        add(uiText("文档 ID"), revision["document_id"].toString());
        add(uiText("修订版本"), revision["revision"].toString());
        add(uiText("打开时的 MAP SHA256"), revision["base_sha256"].toString());
        add(uiText("输入 MAP SHA256"), revision["map_sha256"].toString());
        add(uiText("快照 ID"), m["snapshot_id"].toString());
        add(uiText("送入编译器的 MAP SHA256"), m["staged_map_sha256"].toString());
        add("BSP SHA256", m["artifacts"].toObject()["level.bsp"].toString());
        add(uiText("编译器工具组"), m["family"].toString());
        add(uiText("前置编译"), m["seed_build_id"].toString());
        add(uiText("重跑自"), m["replayed_build_id"].toString());
        int position = 0;
        for (const auto input : m["inputs"].toArray()) {
            const auto e = input.toObject();
            add(uiText("输入 %1").arg(++position), e["staged"].toString() + "  " + e["sha256"].toString());
        }
        for (const auto value : m["stages"].toArray()) {
            const auto e = value.toObject();
            add(e["stage"].toString(),
                e["program"].toString() + "  " + e["version"].toString() + "  " +
                    QString::fromUtf8(QJsonDocument(e["argv"].toArray()).toJson(QJsonDocument::Compact)) +
                    "  " + e["program_sha256"].toString());
        }
        if (selected.size() == 1) {
            frozenMap.setEnabled(!m["snapshot_id"].toString().isEmpty());
            reuseQuality.setEnabled(RecordedBuildQuality::fromManifest(m).has_value());
            const auto restore = readHistoricalBuild(m);
            restoreSettings.setEnabled(!busy_ && bool(restore));
            rerunHistory.setEnabled(!busy_ && bool(restore) && !m["snapshot_id"].toString().isEmpty() &&
                                    QFileInfo(path + "/snapshot/snapshot.json").isFile());
            restoreSettings.setToolTip(restore ? uiText("将记录的设置用于下次 F9 或工作台编译。") : restore.error().message);
        }
        builds.append(values);
    }
    provenance.setColumnCount(int(headers.size()));
    provenance.setHorizontalHeaderLabels(headers);
    provenance.setRowCount(int(fields.size()));
    for (int row = 0; row < fields.size(); ++row) {
        provenance.setItem(row, 0, new QTableWidgetItem(fields[row]));
        for (int i = 0; i < builds.size(); ++i) {
            const auto text = builds[i].value(fields[row], "—");
            auto* cell = new QTableWidgetItem(text);
            cell->setToolTip(text);
            provenance.setItem(row, i + 1, cell);
            if (builds.size() == 2 && builds[0].value(fields[row]) != builds[1].value(fields[row])) {
                auto font = cell->font();
                font.setBold(true);
                cell->setFont(font);
            }
        }
    }
    provenance.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    provenance.horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
}
void Window::openBuildAssets(const QString& path) {
    // Keep the panel's generation check across verification and indexing.
    assetsPanel->setContext(project, QDir(path).dirName(), {}, path);
    showToolWindow(assetsPanel);
}
void Window::bindProblemLog(QPlainTextEdit& view, const QString& archive, QDialog* dialog) {
    view.setToolTip(uiText("双击含实体和固体编号或坐标的编译消息，可定位到地图。"));
    new LogDoubleClick(view, [this, archive, dialog](const QString& line) {
        if (!locateLogLine(line, archive.isEmpty() ? logArchive : archive)) return false;
        if (dialog) dialog->accept();
        return true;
    });
}
bool Window::locateLogLine(const QString& line, const QString& archive) {
    const auto issue = parseProblemLocation(line);
    if (!issue) return false;
    QString sourceHash = liveMapHash, stagedHash;
    if (!archive.isEmpty()) {
        const auto manifest = QJsonDocument::fromJson(readSmall(QDir(archive).filePath("manifest.json"),
                                                                4 * 1024 * 1024)).object();
        stagedHash = manifest["staged_map_sha256"].toString();
        // Rewriting worldspawn WAD paths preserves every brush number. Geometry generators may renumber them.
        const auto options = manifest["options"].toObject();
        sourceHash = options["use_map2prop"].toBool() || options.contains("map2curve") ? QString()
                     : manifest["map_revision"].toObject()["map_sha256"].toString();
    }
    auto navigate = [&](Window* target) {
        const auto* d = target ? target->studio.activeDraft() : nullptr;
        if (!d || (d->document().sha256() != sourceHash && d->document().sha256() != stagedHash)) return false;
        if (!target->editor->locateProblem(issue)) return false;
        target->activateMapWindow();
        return true;
    };
    if (navigate(this)) return true;
    for (auto* window : mapWindows())
        if (window != this && navigate(window)) return true;
    if (!archive.isEmpty() && !stagedHash.isEmpty()) {
        const auto path = QDir(archive).filePath("level.map");
        auto hash = hashFile(path);
        if (hash && hash.value() == stagedHash && QMessageBox::question(this, uiText("定位编译问题"),
            uiText("当前地图与编译输入不同，或其中找不到这个编号。打开当次编译的 MAP 查看？")) == QMessageBox::Yes) {
            if (navigate(showMapFile(path, {}, false))) return true;
        }
    }
    statusBar()->showMessage(uiText("未找到与编译输入匹配的问题位置。可用 Ctrl+Shift+G 手动核对坐标或编号。"), 12000);
    return false;
}
void Window::showStageLogs() {
    const auto selected = history.selectedItems();
    if (selected.size() != 1) return;
    const QDir dir(selected.first()->data(Qt::UserRole).toString());
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("构建日志 · ") + dir.dirName());
    dialog.resize(760, 480);
    QVBoxLayout layout(&dialog);
    QComboBox files;
    files.setObjectName("stageLogFiles");
    layout.addWidget(&files);
    QPlainTextEdit viewer;
    viewer.setObjectName("stageLogText");
    bindProblemLog(viewer, dir.absolutePath(), &dialog);
    viewer.setReadOnly(true);
    viewer.setLineWrapMode(QPlainTextEdit::NoWrap);
    layout.addWidget(&viewer, 1);
    auto add = [&](const QString& label, const QString& name) {
        const QFileInfo file(dir.filePath(name));
        if (file.isFile() && file.canonicalPath() == dir.canonicalPath())
            files.addItem(label, name);
    };
    add(uiText("完整编译日志"), "build.log");
    for (const auto& name : stageNames) {
        add(name + uiText(" · 标准输出"), name + ".stdout.log");
        add(name + uiText(" · 错误输出"), name + ".stderr.log");
    }
    auto display = [&] {
        if (files.count() == 0) {
            viewer.setPlainText(uiText("这次构建没有可读取的日志文件。"));
            return;
        }
        const auto name = files.currentData().toString();
        QFile log(dir.filePath(name));
        if (!log.open(QIODevice::ReadOnly)) {
            viewer.setPlainText(log.errorString());
            return;
        }
        constexpr qint64 limit = 2 * 1024 * 1024;
        const bool tail = log.size() > limit;
        if (tail && !log.seek(log.size() - limit)) {
            viewer.setPlainText(log.errorString());
            return;
        }
        const auto bytes = log.read(limit);
        const auto text = name == "build.log" ? QString::fromUtf8(bytes) : QString::fromLocal8Bit(bytes);
        viewer.setPlainText((tail ? uiText("仅显示文件末尾 2 MiB。\n") : QString()) + text);
        viewer.setPlaceholderText(uiText("该输出为空。"));
    };
    connect(&files, &QComboBox::currentIndexChanged, &dialog, display);
    display();
    QDialogButtonBox close(QDialogButtonBox::Close);
    close.button(QDialogButtonBox::Close)->setText(uiText("关闭"));
    layout.addWidget(&close);
    connect(&close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

void Window::viewFrozenMap() {
    const auto items = history.selectedItems();
    if (items.size() != 1) return;
    const QDir dir(items.first()->data(Qt::UserRole).toString());
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("快照 MAP · ") + dir.dirName());
    dialog.resize(820, 540);
    QVBoxLayout layout(&dialog);
    QLabel statusLabel(uiText("正在处理…"));
    layout.addWidget(&statusLabel);
    QPlainTextEdit content;
    content.setReadOnly(true);
    content.setLineWrapMode(QPlainTextEdit::NoWrap);
    layout.addWidget(&content);
    QFutureWatcher<Result<QPair<BuildSnapshot, QByteArray>>> job;
    connect(&job, &QFutureWatcherBase::finished, &dialog, [&] {
        const auto result = job.result();
        if (!result) {
            statusLabel.setText(uiText("无法验证快照中的 MAP"));
            content.setPlainText(result.error().message + "\n" + result.error().location);
            return;
        }
        const auto& [snapshot, bytes] = result.value();
        dialog.setWindowTitle(dialog.windowTitle() + " · r" + snapshot.identity["revision"].toString());
        const bool partial = snapshot.files.first().toObject()["bytes"].toInteger() > bytes.size();
        statusLabel.setVisible(partial);
        statusLabel.setText(uiText("仅显示已验证 MAP 的前 1 MiB。"));
        QByteArrayView text(bytes);
        // The preview boundary may fall in the middle of the last UTF-8 character.
        if (partial && !text.isValidUtf8()) {
            for (int cut = 1; cut <= 3 && cut < text.size(); ++cut) {
                if (text.chopped(cut).isValidUtf8()) {
                    text = text.chopped(cut);
                    break;
                }
            }
        }
        content.setPlainText(text.isValidUtf8() ? QString::fromUtf8(text) : QString::fromLocal8Bit(text));
    });
    job.setFuture(QtConcurrent::run([dir]() -> Result<QPair<BuildSnapshot, QByteArray>> {
        const auto m = QJsonDocument::fromJson(readSmall(dir.filePath("manifest.json"), 4 * 1024 * 1024)).object();
        QByteArray preview;
        const auto snapshot = verifySnapshot(dir, m["snapshot_id"].toString(), &preview);
        if (!snapshot) return snapshot.error();
        return QPair{snapshot.value(), std::move(preview)};
    }));
    dialog.exec();
}
namespace {
constexpr qint64 reportLimitMiB = sizeof(void*) == 8 ? 256 : 96;
Report readHistoryReport(const QString& dir) {
    QFile file(dir + "/qa.json");
    QJsonObject json;
    QString problem;
    if (!file.open(QIODevice::ReadOnly)) {
        problem = file.errorString();
    } else if (file.size() > reportLimitMiB * 1024 * 1024) {
        problem = uiText("报告超过 %1 MiB，请直接打开归档文件。").arg(reportLimitMiB);
    } else {
        const auto expected = file.size();
        const auto bytes = file.read(expected + 1);
        if (bytes.size() == expected && file.error() == QFile::NoError)
            json = QJsonDocument::fromJson(bytes).object();
        if (!json["items"].isArray()) problem = uiText("报告不完整或格式无效。");
    }
    Report r;
    if (!problem.isEmpty())
        r.items.append({"history.read", "ERROR", problem, file.fileName(), {}});
    r.stats = json["statistics"].toObject();
    const auto items = json["items"].toArray();
    r.items.reserve(items.size());
    for (const auto& v : items) {
        auto f = v.toObject();
        r.items.append({f["rule_id"].toString(), f["severity"].toString(), f["description"].toString(),
                        f["location"].toString(), f["suggestion"].toString()});
    }
    return r;
}
QThreadPool* reportPool() {
    // Do not parse several large JSON trees at once when the user switches rows.
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    return &pool;
}
} // namespace
void Window::showHistory() {
    if (!history.currentItem()) return;
    const QString dir = history.currentItem()->data(Qt::UserRole).toString();
    const auto size = QFileInfo(dir + "/qa.json").size();
    const bool background = size > 1024 * 1024 && size <= reportLimitMiB * 1024 * 1024;
    if (background) applyReport({});
    const auto generation = ++reportGeneration;
    auto display = [this, dir, generation](const Report& report) {
        if (generation != reportGeneration) return;
        applyReport(report);
        statusBar()->showMessage(dir);
    };
    if (background) {
        statusBar()->showMessage(uiText("正在处理…"));
        auto* job = new QFutureWatcher<Report>(this);
        job->setObjectName("historyReportReader");
        connect(job, &QFutureWatcherBase::finished, this, [job, display] {
            job->deleteLater();
            if (!job->isCanceled()) display(job->result());
        });
        connect(&history, &QListWidget::currentItemChanged, job, [job] { job->cancel(); });
        job->setFuture(QtConcurrent::run(reportPool(), [dir] { return readHistoryReport(dir); }));
    } else {
        display(readHistoryReport(dir));
    }
    inspected.setText(dir);
    seedDir.setText(dir);
    logArchive = dir;
    liveMapHash.clear();
    historyLog::load(console, dir + "/build.log");
    showToolWindow(qa.parentWidget());
}
} // namespace gams
