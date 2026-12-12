#include "ui_language.h"
#include "user_preferences.h"
#include "core/map_core/draft.h"
#include "editor_materials.h"
#include "zhlt_texture_help.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <utility>

namespace gams {
namespace {
QString groupTitle(const QString& path) {
    const QFileInfo file(path);
    return file.dir().dirName() + "/" + file.fileName();
}
class MaterialFilter final : public QSortFilterProxyModel {
  public:
    MaterialFilter(EditorMaterials* library, QObject* parent) : QSortFilterProxyModel(parent), materials(library) {
        setSourceModel(library);
        sort(0);
    }
    void filter(int pack, bool used, const QString& text) {
        if (source == pack && usedOnly == used && query == text) return;
        source = pack;
        usedOnly = used;
        query = text;
        invalidateFilter();
    }

  private:
    EditorMaterials* materials;
    QString query;
    int source{-1};
    bool usedOnly{};
    bool lessThan(const QModelIndex& a, const QModelIndex& b) const override {
        return materials->nameAt(a.row()).compare(materials->nameAt(b.row()), Qt::CaseInsensitive) < 0;
    }
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override {
        const auto ix = sourceModel()->index(row, 0, parent);
        const bool inGroup = source < 0 ? ix.data(EditorMaterials::EffectiveRole).toBool()
                                        : ix.data(EditorMaterials::SourceRole).toInt() == source;
        return inGroup && (!usedOnly || ix.data(EditorMaterials::UsedRole).toInt() > 0) &&
               (query.isEmpty() || materials->nameAt(row).contains(query, Qt::CaseInsensitive));
    }
};
class Tiles final : public QStyledItemDelegate {
  public:
    Tiles(QListView* view, EditorMaterials* materials, MaterialFilter* filter, bool compact)
        : QStyledItemDelegate(view), view(view), materials(materials), filter(filter), compact(compact) {
        idle.setSingleShot(true);
        connect(&idle, &QTimer::timeout, this, [this] {
            const int start = std::exchange(lastPainted, -1) + 1;
            if (!start || !this->view->isVisible() || !this->filter->sourceModel() ||
                this->materials->prefetchPending()) return;
            QList<int> rows;
            const int end = qMin(start + 32, this->filter->rowCount());
            for (int i = start; i < end; ++i)
                rows.append(this->filter->mapToSource(this->filter->index(i, 0)).row());
            this->materials->prefetchGallery(rows);
        });
        connect(filter, &QAbstractItemModel::modelAboutToBeReset, this, [this] { lastPainted = -1; });
    }
    double scale{1};
    int frame{};
    QSize imageSize(const QModelIndex& ix) const {
        QSize size = ix.data(EditorMaterials::SizeRole).toSize() * scale;
        const int limit = qMax(24, view->viewport()->width() - 16);
        return fit(size, limit);
    }
    QSize fit(QSize size, int limit) const {
        const QSize cap(compact ? qMin(82, limit) : limit, compact ? 74 : 1024);
        if (size.width() > cap.width() || size.height() > cap.height())
            size.scale(cap, Qt::KeepAspectRatio);
        return size.expandedTo({1, 1});
    }
    QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex& ix) const override {
        const auto size = imageSize(ix);
        const auto width = materials->captionWidth(filter->mapToSource(ix).row(), opt.fontMetrics);
        return {qMax(width + 5, size.width()) + 6,
                size.height() + opt.fontMetrics.height() + 10};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& ix) const override {
        lastPainted = ix.row();
        idle.start(35);
        const auto size = imageSize(ix);
        const QRect tile(opt.rect.topLeft() + QPoint(3, 3), size);
        const int row = filter->mapToSource(ix).row();
        const auto pix = materials->galleryImage(row, size, frame);
        p->save();
        p->setClipRect(opt.rect);
        p->fillRect(tile, QColor(26, 26, 26));
        if (!pix.isNull())
            p->drawPixmap(tile, pix, pix.rect());
        const QRect caption(tile.x(), tile.bottom() + 2,
                            qMax(size.width(), materials->captionWidth(row, opt.fontMetrics) + 5),
                            opt.fontMetrics.height() + 2);
        p->fillRect(caption, QColor(0, 22, 163));
        p->setPen(Qt::white);
        p->drawText(caption.adjusted(2, 0, -1, 0), Qt::AlignVCenter | Qt::AlignLeft,
                    opt.fontMetrics.elidedText(ix.data().toString(), Qt::ElideRight, caption.width() - 3));
        if (opt.state.testFlag(QStyle::State_Selected)) {
            p->setPen(QPen(Qt::white, 2));
            p->drawRect(tile.united(caption).adjusted(-1, -1, 1, 1));
        }
        p->restore();
    }

  private:
    mutable QTimer idle;
    mutable int lastPainted{-1};
    QListView* view;
    EditorMaterials* materials;
    MaterialFilter* filter;
    bool compact;
};
struct Gallery {
    QListView* list;
    MaterialFilter* filter;
    Tiles* tiles;
};
Gallery createGallery(EditorMaterials* materials, QWidget* parent, bool compact) {
    auto* list = new QListView(parent);
    list->setObjectName(compact ? "dockMaterialTiles" : "materialTiles");
    auto* filter = new MaterialFilter(materials, list);
    list->setModel(filter);
    auto font = list->font();
    font.setPointSizeF(8);
    list->setFont(font);
    auto* tiles = new Tiles(list, materials, filter, compact);
    list->setItemDelegate(tiles);
    list->setViewMode(QListView::IconMode);
    list->setMovement(QListView::Static);
    list->setResizeMode(QListView::Adjust);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setStyleSheet("QListView {background: black; border: 1px solid #777; padding: 2px;}");
    return {list, filter, tiles};
}
} // namespace

QWidget* EditorMaterials::createPalette(QWidget* parent, QLineEdit* active) {
    auto* panel = new QWidget(parent);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* groups = new QComboBox(panel);
    groups->setObjectName("dockMaterialPack");
    groups->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    layout->addWidget(groups);
    const auto [list, filter, tiles] = createGallery(this, panel, true);
    layout->addWidget(list, 1);
    auto* info = new QLabel(panel);
    info->setObjectName("dockMaterialDetails");
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    layout->addWidget(info);
    auto describe = [info](const QModelIndex& ix) {
        auto text = ix.data(Qt::ToolTipRole).toString();
        if (ix.isValid() && !ix.data(EffectiveRole).toBool())
            text += "\n" + uiText("同名纹理由更高优先级的 WAD 提供。");
        info->setText(text);
    };
    connect(list->selectionModel(), &QItemSelectionModel::currentChanged, panel, describe);
    auto sync = [=, this] {
        const int row = find(active->text().trimmed());
        const auto ix = filter->mapFromSource(index(row));
        list->setCurrentIndex(ix);
        if (ix.isValid())
            list->scrollTo(ix, QAbstractItemView::EnsureVisible);
        if (row < 0)
            info->setText(rowCount() ? QString{} : uiText("可在 F2 → 游戏配置 → 纹理中添加 WAD。"));
        else
            info->setText(index(row).data(Qt::ToolTipRole).toString());
    };
    auto refill = [=, this] {
        const auto previous = userPreferences::store().value("browser/materials/dockPack", groups->currentData()).toString();
        groups->clear();
        groups->addItem(uiText("所有纹理"), QString{});
        for (const auto& path : sourcePaths())
            groups->addItem(groupTitle(path), path);
        groups->setCurrentIndex(qMax(0, groups->findData(previous)));
        sync();
    };
    connect(groups, &QComboBox::currentIndexChanged, panel, [=](int group) {
        filter->filter(group - 1, false, {});
        sync();
    });
    connect(groups, &QComboBox::activated, panel, [groups] {
        userPreferences::store().setValue("browser/materials/dockPack", groups->currentData());
    });
    auto pickTile = [=](const QModelIndex& ix) {
        if (ix.data(EffectiveRole).toBool())
            active->setText(ix.data().toString());
        else
            describe(ix);
    };
    connect(list, &QListView::clicked, panel, pickTile);
    connect(list, &QListView::activated, panel, pickTile);
    connect(active, &QLineEdit::textChanged, panel, sync);
    connect(this, &QAbstractItemModel::modelReset, panel, refill);
    refill();
    return panel;
}

std::optional<EditorMaterials::Choice> EditorMaterials::pick(QWidget* parent, const QString& current,
                                                             bool brushSelected, std::optional<int> group, bool mapActions,
                                                             const std::function<QString(QWidget*)>& addImage) {
    QDialog dialog(parent);
    dialog.setObjectName("materialPicker");
    dialog.setWindowTitle(uiText("纹理浏览器"));
    dialog.setWindowFlags(dialog.windowFlags() | Qt::WindowMaximizeButtonHint);
    dialog.resize(QSize(966, 780).boundedTo(dialog.screen()->availableGeometry().size() * .92));
    QVBoxLayout layout(&dialog);
    layout.setContentsMargins(4, 4, 4, 4);
    layout.setSpacing(3);
    QTabBar packs;
    packs.setObjectName("materialPack");
    packs.setExpanding(false);
    packs.setUsesScrollButtons(true);
    packs.setElideMode(Qt::ElideMiddle);
    auto refillPacks = [&] {
        const QSignalBlocker block(packs);
        while (packs.count()) packs.removeTab(packs.count()-1);
        packs.addTab(uiText("所有纹理"));
        for (const auto& path : sourcePaths()) {
            const int tab = packs.addTab(groupTitle(path));
            packs.setTabToolTip(tab,path);
        }
    };
    refillPacks();
    layout.addWidget(&packs);
    const auto [list, filter, tiles] = createGallery(this, &dialog, false);
    layout.addWidget(list, 1);
    QGridLayout footer;
    layout.addLayout(&footer);
    QComboBox zoom;
    zoom.setObjectName("materialZoom");
    for (int n : {25, 50, 100, 200})
        zoom.addItem(QString("%1%").arg(n), n);
    zoom.setCurrentIndex(2);
    QLineEdit search;
    search.setObjectName("materialSearch");
    search.setClearButtonEnabled(true);
    QCheckBox used(uiText("仅使用的纹理")), animation(uiText("动画纹理"));
    used.setObjectName("usedMaterialsOnly");
    animation.setObjectName("animateMaterialTiles");
    QLabel details;
    details.setTextFormat(Qt::PlainText);
    details.setWordWrap(true);
    details.setObjectName("materialDetails");
    footer.addWidget(new QLabel(uiText("尺寸")), 0, 0);
    footer.addWidget(&zoom, 0, 1);
    footer.addWidget(new QLabel(uiText("过滤")), 0, 2);
    footer.addWidget(&search, 0, 3);
    footer.addWidget(&used, 1, 0, 1, 2);
    footer.addWidget(&animation, 2, 0, 1, 2);
    footer.addWidget(&details, 0, 4, 3, 1);
    footer.setColumnStretch(4, 1);
    QPushButton mark(uiText("标记")), replace(uiText("替换…"));
    mark.setObjectName("markMaterial");
    replace.setObjectName("replaceMaterial");
    QHBoxLayout actions;
    footer.addLayout(&actions, 1, 2, 1, 2);
    for (auto* b : {&mark, &replace}) {
        actions.addWidget(b);
        b->setVisible(mapActions);
        b->setAutoDefault(false);
    }
    QDialogButtonBox buttons;
    auto* add = buttons.addButton(uiText("添加图片…"),QDialogButtonBox::ActionRole);
    add->setObjectName("addTextureImage");
    add->setVisible(bool(addImage));
    auto* choose = buttons.addButton(uiText("选用纹理"), QDialogButtonBox::AcceptRole);
    auto* whole = buttons.addButton(uiText("贴到选中固体"), QDialogButtonBox::ActionRole);
    whole->setVisible(brushSelected);
    whole->setObjectName("applyBrushMaterial");
    buttons.addButton(uiText("取消"), QDialogButtonBox::RejectRole);
    choose->setDefault(true);
    footer.addWidget(&buttons, 2, 2, 1, 2);
    auto* load = buttons.addButton(uiText("加载 WAD…"), QDialogButtonBox::ActionRole);
    load->setVisible(mapActions && !rowCount());
    Action action = Action::Use;
    QObject events;
    connect(load, &QPushButton::clicked, &events, [&] {
        action = Action::Load;
        dialog.accept();
    });
    auto update = [&] {
        const auto ix = list->currentIndex();
        const auto src = filter->mapToSource(ix);
        const auto size = ix.data(SizeRole).toSize();
        const bool effective = ix.data(EffectiveRole).toBool();
        const bool valid =
            effective && validBrushTexture(ix.data().toString()) && !thumbnail(src.row()).isNull();
        QString info = rowCount() ? uiText("没有匹配的纹理") : uiText("尚未载入 WAD 纹理包");
        if (src.isValid()) {
            const auto& path = sources[ix.data(SourceRole).toInt()].path;
            info = QString("%1\n%2 × %3\n%4")
                       .arg(ix.data().toString())
                       .arg(size.width())
                       .arg(size.height())
                       .arg(groupTitle(path));
            const auto help = zhltTextureHelp(path, ix.data().toString());
            if (!help.isEmpty()) info += "\n" + help;
            if (!effective)
                info += uiText("\n同名纹理由更高优先级的 WAD 提供");
        }
        details.setText(info);
        choose->setEnabled(valid);
        whole->setEnabled(brushSelected && valid);
        mark.setEnabled(valid && ix.data(UsedRole).toInt() > 0);
        replace.setEnabled(valid);
    };
    auto refilter = [&] {
        const int selected = filter->mapToSource(list->currentIndex()).row();
        filter->filter(packs.currentIndex() - 1, used.isChecked(), search.text());
        const auto next = filter->mapFromSource(index(selected));
        list->setCurrentIndex(next.isValid() ? next : filter->index(0, 0));
        update();
    };
    connect(&packs, &QTabBar::currentChanged, &events, refilter);
    connect(&used, &QCheckBox::toggled, &events, refilter);
    connect(&search, &QLineEdit::textChanged, &events, refilter);
    connect(list->selectionModel(), &QItemSelectionModel::currentChanged, &events, update);
    connect(&zoom, &QComboBox::currentIndexChanged, &events, [&] {
        tiles->scale = zoom.currentData().toInt() / 100.;
        list->doItemsLayout();
        list->scrollTo(list->currentIndex());
    });
    connect(&search, &QLineEdit::returnPressed, choose, &QPushButton::click);
    QTimer timer;
    timer.setInterval(150);
    connect(&animation, &QCheckBox::toggled, &events, [&](bool enabled) {
        if (enabled)
            timer.start();
        else {
            timer.stop();
            tiles->frame = 0;
            list->viewport()->update();
        }
    });
    connect(&timer, &QTimer::timeout, &events, [&] {
        ++tiles->frame;
        list->viewport()->update();
    });
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(whole, &QPushButton::clicked, &events, [&] {
        action = Action::Brush;
        dialog.accept();
    });
    connect(&mark, &QPushButton::clicked, &events, [&] {
        action = Action::Mark;
        dialog.accept();
    });
    connect(&replace, &QPushButton::clicked, &events, [&] {
        action = Action::Replace;
        dialog.accept();
    });
    connect(list, &QListView::doubleClicked, &events, [&](const QModelIndex&) {
        if (choose->isEnabled())
            dialog.accept();
    });
    userPreferences::remember(zoom, "browser/materials/zoom");
    userPreferences::remember(used, "browser/materials/usedOnly");
    userPreferences::remember(animation, "browser/materials/animate");
    const auto packPaths = sourcePaths();
    const auto savedPack = userPreferences::store().value("browser/materials/pickerPack").toString();
    packs.setCurrentIndex(qBound(0, group.value_or(int(packPaths.indexOf(savedPack))) + 1, packs.count() - 1));
    connect(&packs, &QTabBar::currentChanged, &events, [this](int tab) {
        userPreferences::store().setValue("browser/materials/pickerPack", sourcePaths().value(tab - 1));
    });
    connect(add,&QPushButton::clicked,&events,[&] {
        const auto name = addImage(&dialog);
        if (name.isEmpty()) return;
        refillPacks();
        const auto src = index(find(name));
        packs.setCurrentIndex(src.data(SourceRole).toInt()+1);
        { const QSignalBlocker block(used); used.setChecked(false); }
        search.clear();
        refilter();
        list->setCurrentIndex(filter->mapFromSource(src));
        list->scrollTo(list->currentIndex());
        load->setVisible(mapActions && !rowCount());
    });
    refilter();
    const auto initial = filter->mapFromSource(index(find(current)));
    if (initial.isValid())
        list->setCurrentIndex(initial);
    search.setFocus();
    if (dialog.exec() != QDialog::Accepted)
        return {};
    if (action == Action::Load)
        return Choice{{}, action};
    if (!choose->isEnabled() || !list->currentIndex().isValid())
        return {};
    return Choice{list->currentIndex().data().toString(), action};
}
} // namespace gams
