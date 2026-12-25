#include "ui_language.h"
#include "game_resources.h"
#include "asset_manager.h"
#include "core/map_core/source.h"
#include "services/compiler/snapshot.h"
#include "user_preferences.h"
#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>
#include <QVBoxLayout>
#include <QtConcurrent>
#include <algorithm>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shlobj.h>
#endif
namespace gams {
namespace {
bool showInFolder(const QString& path) {
#ifdef Q_OS_WIN
    const auto native = QDir::toNativeSeparators(path).toStdWString();
    const auto init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init)) return false;
    PIDLIST_ABSOLUTE item = nullptr;
    auto result = SHParseDisplayName(native.c_str(), nullptr, &item, 0, nullptr);
    if (SUCCEEDED(result)) {
        result = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        CoTaskMemFree(item);
    }
    CoUninitialize();
    return SUCCEEDED(result);
#else
    return QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
}
const QString mime = "application/x-gams-indexed-model";
class DropButton final : public QPushButton {
  public:
    using QPushButton::QPushButton;
    std::function<void(QString)> dropped;

  protected:
    void dragEnterEvent(QDragEnterEvent* e) override {
        if (e->mimeData()->hasFormat(mime))
            e->acceptProposedAction();
    }
    void dropEvent(QDropEvent* e) override {
        if (e->mimeData()->hasFormat(mime)) {
            dropped(QString::fromUtf8(e->mimeData()->data(mime)));
            e->acceptProposedAction();
        }
    }
};
QString rootsKey(const Project& p) { return "assetRoots/" + QString::fromLatin1(p.root.toUtf8().toHex()); }
QString assetStatus(const QString& value) {
    static const QHash<QString, const char*> names{
        {"Missing", "缺失"}, {"Invalid", "无效"}, {"Resolved", "已找到"}, {"Conflict", "有冲突"},
        {"Unknown", "未知"}, {"Unconfigured", "未配置"}, {"Empty slot", "空槽"}, {"Embedded", "已内嵌"}};
    const auto* label = names.value(value);
    return label ? uiText(label) : value;
}
QString assetType(const QString& value) {
    static const QHash<QString, const char*> names{
        {"Declared WAD", "声明的 WAD"}, {"Texture", "纹理"}, {"Texture slot", "纹理槽"},
        {"Companion", "配套文件"}, {"Brush model", "固体模型"}, {"Model field", "模型字段"}};
    const auto* label = names.value(value);
    return label ? uiText(label) : value;
}
} // namespace
class AssetTable final : public QAbstractTableModel {
  public:
    using QAbstractTableModel::QAbstractTableModel;
    assets::Index indexData;
    bool inventory = false;
    QSet<int> placeable;
    void replace(assets::Index next) {
        beginResetModel();
        indexData = std::move(next);
        placeable.clear();
        QSet<QString> seen;
        for (int i = 0; i < indexData.files.size(); ++i) {
            const auto& f = indexData.files[i];
            auto key = f.logical.toCaseFolded();
            if ((f.type == "MDL" || f.type == "SPR" || f.type == "WAV" || f.type == "WAD") && !seen.contains(key)) {
                seen.insert(key);
                if (f.issue.isEmpty())
                    placeable.insert(i);
            }
        }
        endResetModel();
    }
    void setMode(bool v) {
        beginResetModel();
        inventory = v;
        endResetModel();
    }
    int rowCount(const QModelIndex& p = {}) const override {
        return p.isValid() ? 0 : int(inventory ? indexData.files.size() : indexData.references.size());
    }
    int columnCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : 5; }
    QVariant headerData(int s, Qt::Orientation o, int role) const override {
        if (o != Qt::Horizontal || role != Qt::DisplayRole)
            return {};
        return (inventory ? QStringList{uiText("资源"), uiText("类型"), uiText("文件大小"), uiText("状态"), uiText("文件路径")}
                          : QStringList{uiText("资源"), uiText("阶段"), uiText("类型"), uiText("状态"), uiText("引用次数")})
            .value(s);
    }
    QVariant data(const QModelIndex& idx, int role) const override {
        if (idx.isValid() && inventory && role == Qt::ToolTipRole)
            return QDir::toNativeSeparators(indexData.files[idx.row()].path);
        if (!idx.isValid() || (role != Qt::DisplayRole && role != Qt::UserRole))
            return {};
        if (inventory) {
            const auto& f = indexData.files[idx.row()];
            switch (idx.column()) {
            case 0:
                return f.logical;
            case 1:
                return f.type;
            case 2:
                return f.bytes;
            case 3:
                if (f.metadataOnly()) return role == Qt::DisplayRole ? uiText("仅路径") : QString("Metadata");
                return f.issue.isEmpty() ? (role == Qt::DisplayRole ? uiText("已索引") : QString("Indexed")) : f.issue;
            default:
                return f.path;
            }
        }
        const auto& r = indexData.references[idx.row()];
        switch (idx.column()) {
        case 0:
            return r.name;
        case 1:
            return r.stage == "Compile" && role == Qt::DisplayRole ? uiText("编译") : r.stage;
        case 2:
            return role == Qt::DisplayRole ? assetType(r.type) : r.type;
        case 3:
            return role == Qt::DisplayRole ? assetStatus(r.status) : r.status;
        default:
            return r.sites.size();
        }
    }
    QString placement(int row) const {
        if (row < 0)
            return {};
        QString name, type;
        if (inventory) {
            if (!placeable.contains(row))
                return {};
            const auto& f = indexData.files[row];
            if (f.type == "WAD") return f.path;
            type = f.type;
            name = f.logical;
        } else {
            const auto& r = indexData.references[row];
            if (r.candidates.isEmpty() || r.status == "Invalid")
                return {};
            type = r.type;
            name = r.name;
        }
        return type == "MDL" || type == "SPR" || type == "WAV" ? QDir::fromNativeSeparators(name) : QString();
    }
    Qt::ItemFlags flags(const QModelIndex& idx) const override {
        return QAbstractTableModel::flags(idx) |
               (idx.isValid() && !placement(idx.row()).isEmpty() ? Qt::ItemIsDragEnabled : Qt::NoItemFlags);
    }
    QStringList mimeTypes() const override { return {mime}; }
    QMimeData* mimeData(const QModelIndexList& ids) const override {
        auto* m = new QMimeData;
        if (!ids.isEmpty())
            m->setData(mime, placement(ids.first().row()).toUtf8());
        return m;
    }
};
class AssetFilter final : public QSortFilterProxyModel {
  public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

  protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override {
        if (QSortFilterProxyModel::filterAcceptsRow(row, parent)) return true;
        const auto pattern = filterRegularExpression();
        for (int column : {1, 2, 3}) {
            if (pattern.match(sourceModel()->index(row, column, parent).data(Qt::UserRole).toString()).hasMatch())
                return true;
        }
        return false;
    }
};
AssetManager::AssetManager(QWidget* parent) : QWidget(parent) {
    revealFile = showInFolder;
    auto* layout = new QVBoxLayout(this);
    auto* bar = new QHBoxLayout;
    layout->addLayout(bar);
    scope = new QComboBox;
    scope->setObjectName("assetScope");
    scope->addItems({uiText("当前地图"), uiText("整个工程")});
    scope->hide();
    bar->addWidget(scope);
    connect(scope, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (switchScope) switchScope(index == 1);
    });
    auto* folder = new QPushButton(uiText("浏览文件夹…"));
    auto* roots = new QPushButton(uiText("资源搜索目录…"));
    roots->setObjectName("editAssetRoots");
    auto* addRoot = new QPushButton(uiText("添加目录…"));
    addRoot->setObjectName("addAssetRoot");
    scan = new QPushButton(uiText("刷新索引"));
    mode = new QComboBox;
    mode->addItems({uiText("引用"), uiText("文件")});
    mode->setObjectName("assetMode");
    search = new QLineEdit;
    search->setObjectName("assetFilter");
    search->setPlaceholderText(uiText("按名称、阶段或状态筛选，或粘贴文件路径定位"));
    search->setClearButtonEnabled(true);
    for (auto* w : {folder, addRoot, roots, scan})
        bar->addWidget(w);
    bar->addStretch();
    exportButton = new QPushButton(uiText("保存索引…"));
    bar->addWidget(exportButton);
    exportButton->setEnabled(false);
    status = new QLabel(uiText("打开工程或选择要浏览的文件夹。"));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    status->setObjectName("assetStatus");
    layout->addWidget(status);
    auto* filters = new QHBoxLayout;
    layout->addLayout(filters);
    mode->setAccessibleName(uiText("资源列表类型"));
    filters->addWidget(mode);
    filters->addWidget(search, 1);
    auto* split = new QSplitter(Qt::Vertical);
    layout->addWidget(split, 1);
    table = new QTableView;
    table->setObjectName("assetTable");
    model = new AssetTable(this);
    proxy = new AssetFilter(this);
    proxy->setSourceModel(model);
    proxy->setFilterKeyColumn(-1);
    proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    table->setModel(proxy);
    table->setDragEnabled(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();
    table->setAlternatingRowColors(true);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->setTextElideMode(Qt::ElideMiddle);
    for (int i : {1, 2, 3})
        table->horizontalHeader()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
    // The last column can also contain long paths. Fit its title without sizing to every path.
    auto* header = table->horizontalHeader();
    const auto fitTitle = [header] {
        header->resizeSection(4, qMax(header->sectionSize(4), header->sectionSizeHint(4)));
    };
    fitTitle();
    connect(proxy, &QAbstractItemModel::headerDataChanged, table, fitTitle);
    split->addWidget(table);
    detail = new QPlainTextEdit;
    detail->setObjectName("assetDetail");
    detail->setAccessibleName(uiText("所选资源的路径与引用位置"));
    detail->setReadOnly(true);
    split->addWidget(detail);
    split->setSizes({380, 160});
    auto* tools = new QHBoxLayout;
    candidates = new QComboBox;
    candidates->setObjectName("assetCandidates");
    candidates->setAccessibleName(uiText("候选资源路径"));
    candidates->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    candidates->setMinimumContentsLength(12);
    layout->addWidget(candidates);
    layout->addLayout(tools);
    connect(candidates, &QComboBox::currentTextChanged, candidates, &QWidget::setToolTip);
    reveal = new QPushButton(uiText("定位文件"));
    reveal->setObjectName("assetReveal");
    reveal->setToolTip(uiText("打开所在文件夹并选中文件"));
    copyPath = new QPushButton(uiText("复制路径"));
    copyPath->setObjectName("assetCopyPath");
    tools->addWidget(reveal);
    tools->addWidget(copyPath);
    connect(reveal, &QPushButton::clicked, this, &AssetManager::revealSelected);
    connect(copyPath, &QPushButton::clicked, this, [this] {
        const auto path = selectedPath();
        if (!path.isEmpty()) QApplication::clipboard()->setText(QDir::toNativeSeparators(path));
    });
    tools->addStretch();
    open = new QPushButton(uiText("在浏览器中打开"));
    open->setObjectName("assetOpen");
    tools->addWidget(open);
    auto* drop = new DropButton(uiText("放入地图草稿…"));
    placeButton = drop;
    drop->setObjectName("assetPlace");
    drop->setAcceptDrops(true);
    tools->addWidget(drop);
    connect(candidates, &QComboBox::currentIndexChanged, this,
            [this] { placeButton->setEnabled(!logicalForPlacement().isEmpty()); });
    auto placeSelected = [this](const QString& name) {
        if (!place || name.isEmpty() || name != logicalForPlacement()) return;
        const auto ids = candidates->currentData().toList();
        if (ids.isEmpty()) return;
        const auto& file = model->indexData.files[ids.first().toInt()];
        const auto valid = assets::validatePlacement(file.path);
        if (!valid) {
            status->setText(QFileInfo(valid.error().location).fileName() + " · " + valid.error().message);
            return;
        }
        place(name);
    };
    drop->dropped = placeSelected;
    connect(drop, &QPushButton::clicked, this, [this, placeSelected] { placeSelected(logicalForPlacement()); });
    connect(folder, &QPushButton::clicked, this, [this] {
        auto dir = QFileDialog::getExistingDirectory(this, uiText("选择资源文件夹"));
        if (!dir.isEmpty()) {
            Project p;
            p.root = dir;
            mode->setCurrentIndex(1);
            setContext(p);
        }
    });
    auto setRoots = [this](QStringList list) {
        if (!buildId.isEmpty()) return;
        list.removeDuplicates();
        QSettings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS","CompilerStudio").setValue(rootsKey(project),list);
        project.assetRoots=list;
        if (rootsChanged) rootsChanged(project);
        mode->setCurrentIndex(1);
        refresh();
    };
    connect(addRoot,&QPushButton::clicked,this,[this,setRoots] {
        if(project.root.isEmpty() || !buildId.isEmpty()) return;
        const auto dir=QFileDialog::getExistingDirectory(this,uiText("选择资源根目录（可包含 models、sprites、sound）"), project.root);
        if(dir.isEmpty()) return;
        auto list=project.assetRoots.isEmpty()?QStringList{project.root}:project.assetRoots;
        list << dir;
        setRoots(list);
    });
    connect(roots, &QPushButton::clicked, this, [this,setRoots] {
        if (project.root.isEmpty())
            return;
        bool ok = false;
        auto current = project.assetRoots.isEmpty() ? QStringList{project.root} : project.assetRoots;
        auto value = QInputDialog::getMultiLineText(this, uiText("资源搜索顺序"),
                                                    uiText("每行填写一个目录，优先使用排在前面的目录。"),
                                                    current.join('\n'), &ok);
        if (!ok)
            return;
        QStringList list;
        for (auto s : value.split('\n', Qt::SkipEmptyParts))
            if (!s.trimmed().isEmpty())
                list << QDir(project.root).absoluteFilePath(s.trimmed());
        setRoots(list);
    });
    connect(scan, &QPushButton::clicked, this, &AssetManager::refresh);
    connect(exportButton, &QPushButton::clicked, this, [this] {
        auto path =
            QFileDialog::getSaveFileName(this, uiText("保存资源依赖索引"), {}, "JSON (*.json)");
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            status->setText(f.errorString());
            return;
        }
        auto bytes = QJsonDocument(model->indexData.json()).toJson();
        if (f.write(bytes) != bytes.size() || !f.flush()) {
            f.remove();
            status->setText(uiText("无法写入完整的索引。"));
        }
    });
    connect(mode, &QComboBox::currentIndexChanged, this, [this](int i) {
        model->setMode(i == 1);
        table->horizontalHeader()->setSectionResizeMode(4, i == 1 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
        table->setCurrentIndex(proxy->index(0, 0));
        selected();
    });
    userPreferences::remember(*mode, "browser/assets/mode", true);
    connect(search, &QLineEdit::textChanged, this, &AssetManager::applyFilter);
    connect(table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { selected(); });
    connect(open, &QPushButton::clicked, this, &AssetManager::openSelected);
    connect(table, &QTableView::doubleClicked, this, [this](const QModelIndex& cell) {
        if (model->inventory && cell.column() == 4) revealSelected();
        else openSelected();
    });
    selected();
}
void AssetManager::applyFilter() {
    auto query = search->text().trimmed();
    if (query.size() >= 2 && query.startsWith('"') && query.endsWith('"'))
        query = query.mid(1, query.size() - 2);
    if (query.startsWith("file:", Qt::CaseInsensitive)) query = QUrl(query).toLocalFile();
    query.replace('\\', '/');
    if (query.contains('/')) query = QDir::cleanPath(query);
    const bool absolute = QDir::isAbsolutePath(query);
    if (absolute || (!model->inventory && query.contains('/') &&
        std::any_of(model->indexData.files.cbegin(), model->indexData.files.cend(),
                    [&](const auto& f) { return f.logical.compare(query, Qt::CaseInsensitive) == 0; })))
        mode->setCurrentIndex(1);
    proxy->setFilterFixedString(query);
    auto target = proxy->index(0, 0);
    if (model->inventory && !query.isEmpty()) {
        const int column = absolute ? 4 : 0;
        for (int i = 0; i < proxy->rowCount(); ++i) {
            if (proxy->index(i, column).data().toString().compare(query, Qt::CaseInsensitive) == 0) {
                target = proxy->index(i, 0);
                break;
            }
        }
    }
    table->setCurrentIndex(target);
    if (target.isValid()) table->scrollTo(target, QAbstractItemView::EnsureVisible);
    selected();
}
QStringList AssetManager::configuredRoots(const Project& p) {
    return QSettings(QSettings::defaultFormat(), QSettings::UserScope, "GAMS","CompilerStudio").value(rootsKey(p),p.assetRoots).toStringList();
}
void AssetManager::setLiveContext(Project p, bool entireProject, bool canSwitch) {
    setContext(std::move(p));
    const QSignalBlocker blocker(scope);
    scope->setCurrentIndex(entireProject ? 1 : 0);
    scope->setEnabled(canSwitch);
    scope->show();
}
void AssetManager::setContext(Project p, QString id, QHash<QString, QString> fingerprints, QString archive) {
    scope->hide(); // Folder, BSP and build snapshots have a fixed source.
    archivePath = std::move(archive);
    ++generation;
    dirty = true;
    project = std::move(p);
    buildId = std::move(id);
    frozenHashes = std::move(fingerprints);
    if (buildId.isEmpty()) project.assetRoots = configuredRoots(project);
    model->replace({});
    exportButton->setEnabled(false);
    selected();
    if (isVisible())
        refresh();
}
std::optional<assets::Index> AssetManager::evidence() const {
    if (pending || dirty || !buildId.isEmpty() || model->indexData.mapHash.isEmpty()) return {};
    return model->indexData;
}
void AssetManager::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    if (!dirty && !pending && buildId.isEmpty() && currentDraft && !project.map.isEmpty()) {
        auto doc = currentDraft(project.map);
        if (doc && doc->sha256() != model->indexData.mapHash)
            dirty = true;
    }
    if (dirty)
        refresh();
}
static Result<bool> loadArchive(const QString& archive, Project& p, QString& id,
                                QHash<QString, QString>& fingerprints) {
    const QDir dir(archive);
    QFile manifest(dir.filePath("manifest.json"));
    if (!manifest.open(QIODevice::ReadOnly) || manifest.size() > 4 * 1024 * 1024)
        return Error{"asset.build", uiText("报告不完整或格式无效。"), manifest.fileName()};
    const auto m = QJsonDocument::fromJson(manifest.read(4 * 1024 * 1024)).object();
    const auto snap = verifySnapshot(dir, m["snapshot_id"].toString());
    if (!snap) return snap.error();
    id = m["build_id"].toString(dir.dirName());
    p.map.clear();
    p.wads.clear();
    p.rad.clear();
    p.bsp.clear();
    if (snap.value().resources) {
        p.assetRoots = {dir.filePath("snapshot/resources")};
        for (const auto& resource : snap.value().archivedResources(dir))
            fingerprints.insert(resource.source, resource.sha256);
    }
    for (auto value : snap.value().files) {
        auto f = value.toObject();
        auto input = dir.filePath("snapshot/" + f["name"].toString());
        fingerprints.insert(input,f["sha256"].toString());
        if (f["role"] == "map")
            p.map = input;
        else if (f["role"] == "wad")
            p.wads << input;
        else if (f["role"] == "rad")
            p.rad = input;
    }
    auto expected = m["artifacts"].toObject()["level.bsp"].toString();
    if (!expected.isEmpty()) {
        p.bsp = dir.filePath("level.bsp");
        fingerprints.insert(p.bsp,expected);
    }
    return true;
}
void AssetManager::refresh() {
    if (project.root.isEmpty())
        return;
    if (pending) {
        dirty = true;
        ++generation;
        return;
    }
    dirty = false;
    pending = true;
    scan->setEnabled(false);
    exportButton->setEnabled(false);
    auto token = ++generation;
    auto doc = !buildId.isEmpty() || !currentDraft ? std::optional<MapDocument>{} : currentDraft(project.map);
    auto fgd = currentFgd ? currentFgd() : FgdCatalog{};
    status->setText(uiText("正在建立资源索引…"));
    auto* job = new QFutureWatcher<Result<assets::Index>>(this);
    connect(job, &QFutureWatcherBase::finished, this, [this, job, token] {
        pending = false;
        scan->setEnabled(true);
        auto result = job->result();
        job->deleteLater();
        if (token != generation) {
            if (isVisible() && dirty)
                refresh();
            return;
        }
        if (!result) {
            model->replace({});
            status->setText(result.error().message);
            selected();
            return;
        }
        model->replace(result.value());
        const auto& s = model->indexData;
        auto summary = s.inventoryOnly ? uiText("引用校验超过 2 GiB，仅显示文件列表。请缩小搜索目录后刷新。") :
            uiText("%1 处引用 · 命中 %2 个文件（%3 字节） · 去重后 %4 份内容（%5 字节） · %6 处未解析")
                .arg(s.uses)
                .arg(s.selectedFiles)
                .arg(s.selectedBytes)
                .arg(s.uniqueContents)
                .arg(s.contentBytes)
                .arg(s.unresolved);
        if (!s.inventoryOnly && s.references.isEmpty())
            summary = uiText("共 %1 个文件 · %2 个搜索目录").arg(s.files.size()).arg(s.roots.size());
        if (s.deferredFiles && !s.inventoryOnly) {
            const auto note = s.mapHash.isEmpty() && s.bspHash.isEmpty()
                ? uiText("受 2 GiB 校验上限限制，%1 个文件仅记录路径和大小，打开时再读取。")
                : uiText("%1 个未引用文件仅记录路径和大小，打开时再读取。");
            summary += "\n" + note.arg(s.deferredFiles);
        }
        status->setText(summary +
            (s.warnings.isEmpty() ? QString() : "\n" + s.warnings.mid(0, 3).join("\n")));
        status->setToolTip("MAP " + s.mapHash + "\nBSP " + s.bspHash + "\n" + s.roots.join("\n") + "\n" +
                           s.warnings.join("\n"));
        mode->setEnabled(!s.inventoryOnly);
        if (s.references.isEmpty() && !s.files.isEmpty())
            mode->setCurrentIndex(1);
        exportButton->setEnabled(!s.inventoryOnly);
        applyFilter();
    });
    auto searchProject = project;
    if (buildId.isEmpty() && (!project.map.isEmpty() || !project.bsp.isEmpty())) {
        const QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
        searchProject.assetRoots = gameSearchRoots(prefs.value("editor/game/resources").toMap(),
                                                   searchProject.assetRoots, searchProject.root);
    }
    job->setFuture(QtConcurrent::run(
        [p = std::move(searchProject), doc, id = buildId, fgd, expected = frozenHashes,
         archive = archivePath]() mutable -> Result<assets::Index> {
            if (!archive.isEmpty()) {
                auto loaded = loadArchive(archive, p, id, expected);
                if (!loaded) return loaded.error();
            }
            auto result = assets::scan(p, doc, id, fgd);
            if (!result || expected.isEmpty())
                return result;
            const auto& index = result.value();
            QHash<QString, QString> observed{{p.map, index.mapHash}, {p.bsp, index.bspHash}};
            for (const auto& f : index.files)
                observed.insert(f.path, f.hash);
            for (auto it = expected.cbegin(); it != expected.cend(); ++it) {
                // Sky faces and compiler hulls are verified snapshot members,
                // but neither format is a browser inventory item.
                const auto suffix = QFileInfo(it.key()).suffix().toLower();
                if (suffix == "tga" || suffix == "hull") {
                    const auto digest = hashFile(it.key());
                    if (digest && digest.value() == it.value()) continue;
                } else if (observed.value(it.key()) == it.value()) {
                    continue;
                }
                return Error{"asset.build", uiText("快照资源与清单不符：") + it.key(), it.key()};
            }
            return result;
        }));
}
QString AssetManager::logicalForPlacement() const {
    if (project.map.isEmpty() || !buildId.isEmpty() || pending || dirty || candidates->currentIndex() > 0)
        return {};
    return model->placement(proxy->mapToSource(table->currentIndex()).row());
}
void AssetManager::selected() {
    candidates->clear();
    QStringList text;
    int row = proxy->mapToSource(table->currentIndex()).row();
    const auto& idx = model->indexData;
    auto candidate = [&](assets::Candidate c) {
        const auto& f = idx.files[c.file];
        candidates->addItem(f.path + (c.member < 0 ? QString() : QString(" · #%1").arg(c.member)),
                            QVariantList{c.file, c.member});
        text << f.path;
        if (!c.hash.isEmpty()) text << "SHA256 " + c.hash;
        if (f.metadataOnly()) text << uiText("仅路径");
        if (!c.problem.isEmpty())
            text << c.problem;
    };
    if (row >= 0 && model->inventory) {
        auto& f = idx.files[row];
        candidate({row, -1, f.hash, f.issue});
    } else if (row >= 0) {
        const auto& r = idx.references[row];
        for (auto c : r.candidates)
            candidate(c);
        text << r.sites.mid(0, 500);
        if (r.sites.size() > 500)
            text << uiText("保存的索引包含所有引用位置。");
    }
    detail->setPlainText(text.join('\n'));
    const auto current = candidates->currentData().toList();
    reveal->setEnabled(!current.isEmpty());
    copyPath->setEnabled(!current.isEmpty());
    const auto type = current.isEmpty() ? QString() : idx.files[current.first().toInt()].type;
    open->setEnabled(type == "MDL" || type == "SPR" || type == "WAD" || type == "WAV");
    placeButton->setText(type == "WAD" ? uiText("加入地图纹理包") : type == "WAV" ? uiText("放置环境声音…") : uiText("放入地图草稿…"));
    placeButton->setEnabled(!logicalForPlacement().isEmpty());
}
QString AssetManager::selectedPath() const {
    const auto ids = candidates->currentData().toList();
    if (ids.isEmpty()) return {};
    return model->indexData.files.at(ids.first().toInt()).path;
}
void AssetManager::revealSelected() {
    const auto path = selectedPath();
    if (path.isEmpty()) return;
    if (!QFileInfo(path).isFile()) {
        status->setText(uiText("文件已移动或删除，请刷新索引。"));
        return;
    }
    if (!revealFile || !revealFile(path)) status->setText(uiText("无法定位文件，请复制路径后重试。"));
}
void AssetManager::openSelected() {
    if (candidates->currentIndex() < 0 || !openFile)
        return;
    auto ids = candidates->currentData().toList();
    auto& f = model->indexData.files[ids[0].toInt()];
    if (!openFile(f.path, f.type, ids[1].toInt(), f.hash))
        status->setText(uiText("无法打开此资源。若文件已改动，请刷新索引。"));
}
} // namespace gams
