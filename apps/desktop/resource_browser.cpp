#include "resource_browser.h"
#include "game_resources.h"
#include "installed_game_models.h"
#include "model_browser.h"
#include "sky_browser.h"
#include "sound_browser.h"
#include "sprite_browser.h"
#include "ui_language.h"
#include <QComboBox>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTreeView>
#include <QVBoxLayout>

namespace gams {
namespace {
// Start the directory watcher only when the user visits this tab.
class ResourceTree final : public QTreeView {
  public:
    explicit ResourceTree(const QString& folder) : directory(folder) {}
    void locate(const QString& path) {
        initialize();
        auto* files = static_cast<QFileSystemModel*>(model());
        const auto item = files->index(path);
        if (!item.isValid()) return;
        for (auto parent = item.parent(); parent.isValid() && parent != rootIndex(); parent = parent.parent())
            expand(parent);
        // The preview has already verified this exact file and its expected hash.
        const QSignalBlocker block(selectionModel());
        setCurrentIndex(item);
        scrollTo(item, PositionAtCenter);
    }

  private:
    QString directory;
    void initialize() {
        if (!directory.isEmpty()) {
            auto* files = static_cast<QFileSystemModel*>(model());
            const auto root = files->setRootPath(directory);
            if (root.isValid()) {
                setRootIndex(root);
                directory.clear();
            } else {
                hide();
            }
        }
    }
    void showEvent(QShowEvent* event) override {
        initialize();
        QTreeView::showEvent(event);
        if (currentIndex().isValid()) scrollTo(currentIndex(), PositionAtCenter);
    }
};

bool hasAssets(const QString& path) {
    if (path.isEmpty()) return false;
    for (auto folder : {"models", "sprites", "sound", "gfx/env"})
        if (QFileInfo(QDir(path).filePath(folder)).isDir()) return true;
    return false;
}

QString gameFolder(const QString& base, const QString& profile) {
    if (base.isEmpty() || hasAssets(base)) return base;
    const auto mod = gameModFolder(profile);
    if (!mod.isEmpty() && QFileInfo(QDir(base).filePath(mod)).isDir()) return QDir(base).filePath(mod);
    const auto valve = QDir(base).filePath("valve");
    return hasAssets(valve) ? valve : base;
}
} // namespace

ResourceBrowser::ResourceBrowser(QWidget* parent) : QWidget(parent) {
    setObjectName("resourceBrowser");
    auto* layout = new QVBoxLayout(this);
    auto* location = new QWidget;
    auto* row = new QHBoxLayout(location);
    row->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(location);
    roots = new QComboBox;
    roots->setObjectName("resourceRoots");
    roots->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    roots->setPlaceholderText(uiText("请在 F2 中设置游戏目录，或在此选择目录"));
    row->addWidget(new QLabel(uiText("游戏目录")));
    row->addWidget(roots, 1);
    auto* choose = new QPushButton(uiText("选择目录…"));
    choose->setObjectName("chooseResourceRoot");
    row->addWidget(choose);
    auto* refresh = new QPushButton(uiText("刷新列表"));
    refresh->setObjectName("refreshResourceBrowser");
    row->addWidget(refresh);
    tabs = new QTabWidget;
    tabs->setObjectName("resourceTabs");
    layout->addWidget(tabs, 1);
    connect(tabs, &QTabWidget::currentChanged, this, [this, location] {
        location->setVisible(tabs->currentIndex() < 4);
    });
    connect(roots, &QComboBox::currentIndexChanged, this, &ResourceBrowser::loadRoot);
    connect(refresh, &QPushButton::clicked, this, &ResourceBrowser::loadRoot);
    connect(choose, &QPushButton::clicked, this, [this] {
        auto folder = QFileDialog::getExistingDirectory(this, uiText("游戏目录"), roots->currentData().toString());
        if (folder.isEmpty()) return;
        folder = gameFolder(folder, profile);
        const QSignalBlocker block(roots);
        if (roots->findData(folder) < 0) roots->addItem(QDir::toNativeSeparators(folder), folder);
        roots->setCurrentIndex(roots->findData(folder));
        loadRoot();
    });
}

void ResourceBrowser::setRoots(const QString& game, const QVariantMap& resources,
                               const QStringList& projectRoots, const QStringList& installed) {
    QStringList next;
    auto add = [&](const QString& path) {
        if (!path.isEmpty() && !next.contains(path, Qt::CaseInsensitive)) next << path;
    };
    add(gamePath(resources, "modDir"));
    const auto base = gamePath(resources, "baseDir");
    add(gameFolder(base, game));
    const QFileInfo exe(QDir::fromNativeSeparators(resources.value("gameExe").toString()));
    if (exe.isAbsolute()) add(gameFolder(exe.absolutePath(), game));
    for (const auto& path : projectRoots)
        if (hasAssets(path)) add(path);
    for (const auto& path : installed) add(path);
    if (models && next == configured && profile == game) return;
    profile = game;
    configured = next;
    const QSignalBlocker block(roots);
    roots->clear();
    for (const auto& path : configured) roots->addItem(QDir::toNativeSeparators(path), path);
    if (!configured.isEmpty()) roots->setCurrentIndex(0);
    loadRoot();
}

void ResourceBrowser::setPages(QWidget* index, QWidget* project, QWidget* wad) {
    indexPage = index;
    projectPage = project;
    wadPage = wad;
    if (!models) loadRoot();
    else addPages();
}

void ResourceBrowser::addPages() {
    if (!indexPage) return;
    tabs->addTab(indexPage, uiText("资源索引"));
    tabs->addTab(projectPage, uiText("工程文件"));
    tabs->addTab(wadPage, uiText("WAD 纹理"));
}

void ResourceBrowser::showWad() {
    if (wadPage) tabs->setCurrentWidget(wadPage);
}

void ResourceBrowser::showIndex() {
    if (indexPage) tabs->setCurrentWidget(indexPage);
}

void ResourceBrowser::loadRoot() {
    const auto root = roots->currentData().toString();
    roots->setToolTip(roots->currentText());
    const int previous = tabs->currentIndex();
    // Dispose the old file watchers, playback and pending sky previews together.
    const QSignalBlocker block(tabs);
    for (auto* page : {indexPage, projectPage, wadPage})
        if (page) tabs->removeTab(tabs->indexOf(page));
    while (tabs->count()) delete tabs->widget(0);
    const auto dir = [&](const QString& name) { return root.isEmpty() ? QString{} : QDir(root).filePath(name); };
    const auto start = [&](const QString& name) { return QFileInfo(dir(name)).isDir() ? dir(name) : root; };
    models = new ModelBrowser(this, start("models"));
    sprites = new SpriteBrowser(this, start("sprites"));
    sounds = new SoundBrowser(this, start("sound"));
    models->setObjectName("modelBrowser");
    sprites->setObjectName("spriteBrowser");
    sounds->setObjectName("soundBrowser");
    addFiles(models, uiText("模型") + " · MDL", "MDL", dir("models"));
    addFiles(sprites, uiText("精灵") + " · SPR", "SPR", dir("sprites"));
    addFiles(sounds, uiText("声音") + " · WAV", "WAV", dir("sound"));
    tabs->addTab(createSkyPreview(tabs, {root}), uiText("天空盒"));
    addPages();
    tabs->setCurrentIndex(qMax(0, previous));
    roots->parentWidget()->setVisible(tabs->currentIndex() < 4);
}

static QWidget* fileList(ResourceBrowser* browser, const QString& type, const QString& directory) {
    auto* side = new QWidget;
    auto* layout = new QVBoxLayout(side);
    layout->setContentsMargins(0, 9, 0, 9);
    if (directory.isEmpty() || !QFileInfo(directory).isDir()) {
        auto* empty = new QLabel(directory.isEmpty() ? uiText("请选择游戏目录") : uiText("目录不存在"));
        empty->setWordWrap(true);
        layout->addWidget(empty);
        layout->addStretch();
    } else {
        auto* filter = new QLineEdit;
        filter->setObjectName("resourceFilter" + type);
        filter->setClearButtonEnabled(true);
        filter->setPlaceholderText(uiText("筛选文件名"));
        layout->addWidget(filter);
        auto* tree = new ResourceTree(directory);
        tree->setObjectName("resourceFiles" + type);
        auto* files = new QFileSystemModel(tree);
        files->setFilter(QDir::Files | QDir::AllDirs | QDir::NoDotAndDotDot);
        files->setNameFilterDisables(false);
        const auto pattern = "*." + type.toLower();
        files->setNameFilters({pattern});
        tree->setModel(files);
        tree->setHeaderHidden(true);
        for (int i = 1; i < files->columnCount(); ++i) tree->hideColumn(i);
        tree->setUniformRowHeights(true);
        tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
        QObject::connect(filter, &QLineEdit::textChanged, files, [files, pattern](const QString& text) {
            files->setNameFilters({text.isEmpty() ? pattern : "*" + text + pattern});
        });
        QObject::connect(tree->selectionModel(), &QItemSelectionModel::currentChanged, tree,
                [browser, tree, files, type](const QModelIndex& index) {
            if (tree->isVisible() && index.isValid() && !files->isDir(index))
                browser->openFile(files->filePath(index), type, {});
        });
        layout->addWidget(tree);
    }
    return side;
}

void ResourceBrowser::addFiles(QWidget* preview, const QString& title, const QString& type, const QString& directory) {
    auto* page = new QWidget;
    auto* column = new QVBoxLayout(page);
    column->setSpacing(0);
    auto* split = new QSplitter;
    split->setObjectName("resourceSplit" + type);
    split->setChildrenCollapsible(false);
    auto* path = new QLineEdit(QDir::toNativeSeparators(directory));
    path->setObjectName("resourcePath" + type);
    path->setReadOnly(true);
    path->setToolTip(path->text());
    path->setCursorPosition(path->text().size());
    column->addWidget(path);
    column->addWidget(split, 1);
    split->addWidget(fileList(this, type, directory));
    split->addWidget(preview);
    split->setStretchFactor(1, 1);
    split->setSizes({230, 720});
    tabs->addTab(page, title);
}

bool ResourceBrowser::openFile(const QString& path, const QString& type, const QString& sha) {
    if (!models) loadRoot();
    const auto full = QFileInfo(path).absoluteFilePath();
    const auto folder = type == "MDL" ? "models" : type == "SPR" ? "sprites" : "sound";
    const auto contains = [&](const QString& dir) {
        return !dir.isEmpty() && full.startsWith(QDir::cleanPath(dir) + '/', Qt::CaseInsensitive);
    };
    const int tab = type == "MDL" ? 0 : type == "SPR" ? 1 : 2;
    auto* page = tabs->widget(tab);
    auto* tree = static_cast<ResourceTree*>(page->findChild<QTreeView*>("resourceFiles" + type));
    const bool fromTree = tree && tree->currentIndex().isValid() &&
        static_cast<QFileSystemModel*>(tree->model())->filePath(tree->currentIndex()) == full;
    if (!fromTree) {
        for (int i = 0; i < roots->count(); ++i) {
            if (!contains(QDir(roots->itemData(i).toString()).filePath(folder))) continue;
            roots->setCurrentIndex(i);
            break;
        }
    }
    if (type == "MDL" && models->openModel(path, sha)) tabs->setCurrentIndex(0);
    else if (type == "SPR" && sprites->openSprite(path, sha)) tabs->setCurrentIndex(1);
    else if (type == "WAV" && sounds->openSound(path, sha)) tabs->setCurrentIndex(2);
    else return false;
    page = tabs->currentWidget();
    auto* field = page->findChild<QLineEdit*>("resourcePath" + type);
    field->setText(QDir::toNativeSeparators(full));
    field->setToolTip(field->text());
    if (fromTree) return true;
    tree = static_cast<ResourceTree*>(page->findChild<QTreeView*>("resourceFiles" + type));
    if (!tree || !contains(static_cast<QFileSystemModel*>(tree->model())->rootPath())) {
        // Loose files can live outside the game's standard folders.
        auto* split = page->findChild<QSplitter*>("resourceSplit" + type);
        const auto root = QDir(roots->currentData().toString()).filePath(folder);
        auto* list = fileList(this, type, contains(root) ? root : QFileInfo(full).absolutePath());
        delete split->replaceWidget(0, list);
        tree = static_cast<ResourceTree*>(list->findChild<QTreeView*>("resourceFiles" + type));
    }
    if (tree) {
        page->findChild<QLineEdit*>("resourceFilter" + type)->clear();
        tree->locate(full);
    }
    return true;
}
} // namespace gams
