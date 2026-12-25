#include "ui_language.h"
#include "wad_browser.h"
#include "editor_materials.h"
#include "zhlt_texture_help.h"
#include "user_preferences.h"
#include "core/wad_core/archive.h"
#include <QAbstractTableModel>
#include <QCache>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>
#include <QVBoxLayout>
#include <functional>

namespace gams {
class WadTable final : public QAbstractTableModel {
  public:
    using QAbstractTableModel::QAbstractTableModel;
    struct Row {
        int archive, entry, occurrence;
    };
    QList<wad::Archive> archives;
    QList<Row> rows;
    QHash<QString, int> totals;
    mutable QCache<int, QPixmap> thumbnails{160};
    void replace(QList<wad::Archive> next) {
        beginResetModel();
        archives = std::move(next);
        rows.clear();
        totals.clear();
        thumbnails.clear();
        for (int a = 0; a < archives.size(); ++a) {
            const auto& entries = archives[a].entries();
            for (int j = 0; j < entries.size(); ++j) {
                int occurrence = ++totals[entries[j].name.toUpper()];
                rows.append({a, j, occurrence});
            }
        }
        endResetModel();
    }
    const wad::Archive& archive(int row) const { return archives[rows[row].archive]; }
    const wad::Entry& entry(int row) const { return archive(row).entries()[rows[row].entry]; }
    int rowCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : int(rows.size()); }
    int columnCount(const QModelIndex& p = {}) const override { return p.isValid() ? 0 : 4; }
    QVariant headerData(int s, Qt::Orientation o, int role) const override {
        const QStringList names{uiText("纹理或条目"), uiText("尺寸"), "WAD", uiText("同名条目")};
        if (o == Qt::Horizontal && role == Qt::DisplayRole)
            return names.value(s);
        return QAbstractTableModel::headerData(s, o, role);
    }
    QVariant data(const QModelIndex& idx, int role) const override {
        if (!idx.isValid())
            return {};
        int n = idx.row();
        const auto& e = entry(n);
        const auto& a = archive(n);
        if (role == Qt::ToolTipRole)
            return QString("%1 · #%2 · %3")
                .arg(a.path())
                .arg(rows[n].entry)
                .arg(e.previewable() ? "Miptex" : e.problem);
        if (role == Qt::DecorationRole && idx.column() == 0 && e.previewable()) {
            auto ptr = thumbnails.object(n);
            if (!ptr) {
                auto img = a.image(rows[n].entry, 3);
                if (!img)
                    return {};
                auto pix =
                    QPixmap::fromImage(img.value().scaled(36, 30, Qt::KeepAspectRatio, Qt::FastTransformation));
                ptr = new QPixmap(pix);
                thumbnails.insert(n, ptr);
            }
            return *ptr;
        }
        if (role != Qt::DisplayRole)
            return {};
        switch (idx.column()) {
        case 0:
            return e.name.isEmpty() ? QStringLiteral("(unnamed)") : e.name;
        case 1:
            return e.previewable() ? QString("%1 × %2").arg(e.mip.width).arg(e.mip.height)
                                   : QStringLiteral("—");
        case 2:
            return QFileInfo(a.path()).fileName();
        case 3: {
            int total = totals.value(e.name.toUpper());
            return total > 1 ? QString("%1 / %2").arg(rows[n].occurrence).arg(total) : QString();
        }
        }
        return {};
    }
};
namespace {
QBrush checker() {
    QPixmap tile(16, 16);
    tile.fill(QColor(95, 100, 105));
    QPainter p(&tile);
    p.fillRect(0, 0, 8, 8, QColor(126, 131, 136));
    p.fillRect(8, 8, 8, 8, QColor(126, 131, 136));
    p.end();
    return QBrush(tile);
}
QLabel* plain(QString name = {}) {
    auto* l = new QLabel;
    l->setObjectName(name);
    l->setTextFormat(Qt::PlainText);
    return l;
}
} // namespace
class WadCanvas final : public QWidget {
  public:
    QImage pixels;
    std::function<void(QPoint)> probe;
    explicit WadCanvas(QWidget* parent = nullptr) : QWidget(parent), background(checker()) {
        setObjectName("wadCanvas");
        setMouseTracking(true);
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), background);
        if (!pixels.isNull())
            p.drawImage(rect(), pixels);
    }
    void mouseMoveEvent(QMouseEvent* e) override { pick(e->position()); }
    void mousePressEvent(QMouseEvent* e) override { pick(e->position()); }

  private:
    QBrush background;
    void pick(QPointF pos) {
        if (!pixels.isNull() && rect().contains(pos.toPoint()))
            probe({qBound(0, int(pos.x() * pixels.width() / width()), pixels.width() - 1),
                   qBound(0, int(pos.y() * pixels.height() / height()), pixels.height() - 1)});
    }
};
class WadPalette final : public QWidget {
  public:
    QList<QRgb> colors;
    std::function<void(int)> pick;
    int selected = -1;
    explicit WadPalette(QWidget* parent = nullptr) : QWidget(parent) {
        setObjectName("wadPalette");
        setFixedHeight(80);
        setToolTip(uiText("选择调色板颜色"));
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        for (int i = 0; i < colors.size(); ++i) {
            QRect cell = cellRect(i);
            p.fillRect(cell, QColor::fromRgb(colors[i]));
            if (qAlpha(colors[i]) == 0) {
                p.setPen(Qt::white);
                p.drawLine(cell.bottomLeft(), cell.topRight());
            }
            if (i == selected) {
                p.setPen(Qt::white);
                p.drawRect(cell.adjusted(0, 0, -1, -1));
                p.setPen(Qt::black);
                p.drawRect(cell.adjusted(1, 1, -2, -2));
            }
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        for (int i = 0; i < colors.size(); ++i)
            if (cellRect(i).contains(e->position().toPoint())) {
                pick(i);
                return;
            }
    }

  private:
    QRect cellRect(int i) const {
        int col = i % 32, row = i / 32;
        return QRect(QPoint(col * width() / 32, row * height() / 8),
                     QPoint((col + 1) * width() / 32 - 1, (row + 1) * height() / 8 - 1));
    }
};
WadBrowser::WadBrowser(QWidget* parent, const std::function<void()>& reloadMap) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    layout->addLayout(top);
    auto* open = new QPushButton(uiText("打开 WAD…"));
    open->setObjectName("wadOpen");
    auto* reload = new QPushButton(uiText("重新加载"));
    reload->setObjectName("wadReload");
    top->addWidget(open);
    top->addWidget(reload);
    followMap = new QPushButton(uiText("返回地图纹理包"));
    followMap->setObjectName("wadFollowMap");
    followMap->hide();
    top->addWidget(followMap);
    filter = new QLineEdit;
    filter->setObjectName("wadFilter");
    filter->setPlaceholderText(uiText("按纹理名称筛选"));
    filter->setClearButtonEnabled(true);
    top->addWidget(filter, 1);
    count = plain();
    top->addWidget(count);
    auto* split = new QSplitter;
    layout->addWidget(split, 1);
    catalog = new WadTable(this);
    proxy = new QSortFilterProxyModel(this);
    proxy->setSourceModel(catalog);
    proxy->setFilterKeyColumn(0);
    proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    table = new QTableView;
    table->setObjectName("wadEntries");
    table->setModel(proxy);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(34);
    table->setAlternatingRowColors(true);
    table->horizontalHeader()->setStretchLastSection(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->setColumnWidth(2, 117);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    split->addWidget(table);
    auto* right = new QWidget;
    auto* preview = new QVBoxLayout(right);
    preview->setContentsMargins(6, 0, 0, 0);
    split->addWidget(right);
    // Leave room for localized column headings even before a WAD is loaded.
    auto* header = table->horizontalHeader();
    const auto fitName = [header] {
        header->resizeSection(0, qMax(header->sectionSize(0), qMax(160, header->sectionSizeHint(0))));
    };
    fitName();
    connect(proxy, &QAbstractItemModel::headerDataChanged, table, fitName);
    split->setSizes({560, 440});
    title = plain("wadTitle");
    auto font = title->font();
    font.setBold(true);
    title->setFont(font);
    title->setText(uiText("请选择 WAD3 纹理"));
    preview->addWidget(title);
    details = plain("wadDetails");
    details->setWordWrap(true);
    details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    preview->addWidget(details);
    auto* options = new QHBoxLayout;
    preview->addLayout(options);
    mip = new QComboBox;
    mip->setObjectName("wadMip");
    mip->setAccessibleName(uiText("纹理层"));
    for (int i = 0; i < 4; ++i)
        mip->addItem(uiText("纹理层 %1").arg(i));
    options->addWidget(mip);
    zoom = new QComboBox;
    zoom->setObjectName("wadZoom");
    zoom->setAccessibleName(uiText("缩放比例"));
    zoom->addItems({uiText("适应视图"), "1:1", "2×", "4×", "8×"});
    options->addWidget(zoom);
    mask = new QCheckBox(uiText("显示镂空透明"));
    mask->setChecked(true);
    mask->setObjectName("wadMask");
    userPreferences::remember(*mip, "browser/wad/mip");
    userPreferences::remember(*zoom, "browser/wad/zoom");
    userPreferences::remember(*mask, "browser/wad/mask");
    options->addStretch();
    preview->addWidget(mask);
    scroll = new QScrollArea;
    scroll->setAlignment(Qt::AlignCenter);
    canvas = new WadCanvas;
    scroll->setWidget(canvas);
    scroll->viewport()->installEventFilter(this);
    preview->addWidget(scroll, 1);
    palette = new WadPalette;
    preview->addWidget(palette);
    sample = plain("wadSample");
    sample->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sample->setWordWrap(true);
    preview->addWidget(sample);
    notice = plain("wadNotice");
    notice->setWordWrap(true);
    layout->addWidget(notice);
    notice->hide();
    canvas->probe = [this](QPoint p) { inspectPixel(p); };
    palette->pick = [this](int i) { inspectColor(i); };
    connect(open, &QPushButton::clicked, this, [this] {
        auto paths = QFileDialog::getOpenFileNames(this, uiText("打开 WAD3 纹理包"), {},
                                                   uiText("WAD 纹理包 (*.wad);;所有文件 (*)"));
        if (!paths.isEmpty())
            openWads(paths);
    });
    connect(reload, &QPushButton::clicked, this, [this, reloadMap] {
        if (followingMap && reloadMap) return reloadMap();
        QStringList paths;
        for (const auto& a : catalog->archives)
            paths << a.path();
        if (!paths.isEmpty())
            loadWads(paths, {}, -1, nullptr);
    });
    connect(filter, &QLineEdit::textChanged, this, [this](const QString& pattern) {
        proxy->setFilterFixedString(pattern);
        if (!table->currentIndex().isValid() && proxy->rowCount())
            table->setCurrentIndex(proxy->index(0, 0));
        selectEntry();
    });
    connect(table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { selectEntry(); });
    connect(mip, &QComboBox::currentIndexChanged, this, [this] { updateMip(); });
    connect(mask, &QCheckBox::toggled, this, [this] { updateMip(); });
    connect(zoom, &QComboBox::currentIndexChanged, this, [this] { resizeCanvas(); });
    selectEntry();
}
int WadBrowser::sourceRow() const { return proxy->mapToSource(table->currentIndex()).row(); }
void WadBrowser::followMaterials(EditorMaterials& materials) {
    const auto resume = [this, &materials] {
        followingMap = true;
        followMap->hide();
        loadWads(materials.sourcePaths(), {}, -1, &materials);
    };
    connect(&materials, &QAbstractItemModel::modelReset, this, [this, resume] {
        if (followingMap) resume();
    });
    connect(followMap, &QPushButton::clicked, &materials, resume);
    resume();
}
bool WadBrowser::openWads(const QStringList& paths, const QString& expectedHash, int entry) {
    if (paths.isEmpty() || !loadWads(paths, expectedHash, entry, nullptr)) return false;
    if (followingMap) {
        followingMap = false;
        followMap->show();
    }
    return true;
}
bool WadBrowser::loadWads(const QStringList& paths, const QString& expectedHash, int entry,
                          const EditorMaterials* materials) {
    auto fail = [this, materials](QString msg) {
        // A failed file-open preserves the previous independent preview. A map
        // reset must never leave removed textures or their pixel data visible.
        if (materials) {
            catalog->replace({});
            selectEntry();
        }
        notice->setText(msg);
        notice->show();
        return false;
    };
    QList<wad::Archive> next;
    int rows = 0;
    qint64 budget = wad::maxBytes;
    for (const auto& path : paths) {
        auto a = materials ? materials->sourceArchive(int(next.size()), budget)
                           : wad::Archive::open(path, budget);
        if (!a)
            return fail(QFileInfo(path).fileName() + " · " + a.error().message);
        budget -= a.value().byteSize();
        rows += int(a.value().entries().size());
        if (rows > 131072 || next.size() >= 256)
            return fail(uiText("所选纹理包超过浏览器的条目容量。"));
        if(!expectedHash.isEmpty() && (a.value().sha256()!=expectedHash.toLatin1() || entry>=a.value().entries().size()))return fail(uiText("WAD 文件已改动，请刷新资源索引。"));
        next.append(a.value());
    }
    QString oldPath, oldName;
    int ordinal = -1, previous = sourceRow();
    if (previous >= 0) {
        oldPath = catalog->archive(previous).path();
        oldName = catalog->entry(previous).name;
        ordinal = catalog->rows[previous].entry;
    }
    catalog->replace(std::move(next));
    notice->hide();
    int row = -1;
    for (int i = 0; i < catalog->rowCount(); ++i) {
        if (catalog->archive(i).path() == oldPath && catalog->entry(i).name == oldName) {
            if (row < 0)
                row = i;
            if (catalog->rows[i].entry == ordinal) {
                row = i;
                break;
            }
        }
    }
    if(entry>=0){filter->clear();row=entry;}
    auto idx = row >= 0 ? proxy->mapFromSource(catalog->index(row, 0)) : QModelIndex();
    table->setCurrentIndex(idx.isValid() ? idx : proxy->index(0, 0));
    selectEntry();
    return true;
}
void WadBrowser::selectEntry() {
    int n = sourceRow();
    count->setText(uiText("显示 %1 条，共 %2 条").arg(proxy->rowCount()).arg(catalog->rowCount()));
    if (n < 0) {
        title->setText(catalog->archives.isEmpty() ? uiText("请打开 WAD3 纹理包") : uiText("没有匹配的纹理条目"));
        details->clear();
        details->setToolTip({});
    } else {
        const auto& a = catalog->archive(n);
        const auto& e = catalog->entry(n);
        auto row = catalog->rows[n];
        title->setText(e.name);
        auto info = uiText("%1 · 条目 #%2 · 类型 0x%3 · 偏移 %4 · 存储 %5 字节 / 原始 %6 字节%7")
                             .arg(QFileInfo(a.path()).fileName())
                             .arg(row.entry)
                             .arg(e.type, 2, 16, QChar('0'))
                             .arg(e.offset)
                             .arg(e.diskSize)
                             .arg(e.size)
                             .arg(e.previewable() ? QString() : "\n" + e.problem);
        const auto help = e.previewable() ? zhltTextureHelp(a.path(), e.name) : QString{};
        if (!help.isEmpty()) info += "\n" + help;
        details->setText(info);
        details->setToolTip(
            uiText("%1\nWAD SHA256 %2\n条目 SHA256 %3")
                .arg(a.path(), QString::fromLatin1(a.sha256()), QString::fromLatin1(a.entryHash(row.entry))));
    }
    bool ready = n >= 0 && catalog->entry(n).previewable();
    mip->setEnabled(ready);
    zoom->setEnabled(ready);
    mask->setEnabled(ready && catalog->entry(n).name.startsWith('{'));
    for (int i = 0; i < 4; ++i)
        mip->setItemText(i, ready ? uiText("纹理层 %1 · %2 × %3")
                                        .arg(i)
                                        .arg(catalog->entry(n).mip.width >> i)
                                        .arg(catalog->entry(n).mip.height >> i)
                                  : uiText("纹理层 %1").arg(i));
    updateMip();
}
void WadBrowser::updateMip() {
    canvas->pixels = {};
    int n = sourceRow();
    if (n >= 0 && catalog->entry(n).previewable()) {
        auto img = catalog->archive(n).image(catalog->rows[n].entry, mip->currentIndex(), mask->isChecked());
        if (img)
            canvas->pixels = img.value();
        else {
            notice->setText(img.error().message);
            notice->show();
        }
    }
    palette->colors = canvas->pixels.colorTable();
    palette->selected = -1;
    palette->update();
    sample->clear();
    if (!canvas->pixels.isNull())
        inspectPixel({0, 0});
    resizeCanvas();
    canvas->update();
}
void WadBrowser::inspectColor(int i, const QString& prefix) {
    if (i < 0 || i >= palette->colors.size())
        return;
    QRgb rgba = palette->colors[i];
    sample->setText(prefix + uiText("索引 %1 · RGB %2, %3, %4 · 透明度 %5")
                                 .arg(i)
                                 .arg(qRed(rgba))
                                 .arg(qGreen(rgba))
                                 .arg(qBlue(rgba))
                                 .arg(qAlpha(rgba)));
    palette->selected = i;
    palette->update();
}
void WadBrowser::inspectPixel(QPoint p) {
    if (canvas->pixels.valid(p))
        inspectColor(canvas->pixels.pixelIndex(p), QString("(%1, %2) · ").arg(p.x()).arg(p.y()));
}
void WadBrowser::resizeCanvas() {
    auto size = canvas->pixels.size();
    canvas->setVisible(!size.isEmpty());
    if (size.isEmpty())
        return;
    if (zoom->currentIndex() == 0) {
        // Reserve neither scrollbar in fit mode, even when leaving a zoomed-in view.
        size = size.scaled(scroll->maximumViewportSize().expandedTo({1, 1}), Qt::KeepAspectRatio);
    } else
        size *= 1 << (zoom->currentIndex() - 1);
    size = size.expandedTo({1, 1});
    if (canvas->size() != size)
        canvas->resize(size);
}
bool WadBrowser::eventFilter(QObject* o, QEvent* e) {
    if (o == scroll->viewport() && e->type() == QEvent::Resize)
        resizeCanvas();
    return QWidget::eventFilter(o, e);
}
} // namespace gams
