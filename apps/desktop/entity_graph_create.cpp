#include "entity_graph_create.h"
#include "entity_studio.h"
#include "game_fgd_profiles.h"
#include "map_editor.h"
#include <QDialogButtonBox>
#include <QScreen>
#include <cmath>

namespace gams {
namespace {
QString xyz(QVector3D position) {
    return QString("%1 %2 %3").arg(position.x()).arg(position.y()).arg(position.z());
}

// These are search captions only. The active FGD determines which point classes exist.
QStringList captions(const FgdCatalog& active, const QString& type) {
    static const auto chinese = FgdCatalog::read(csFgdChinese);
    static const auto english = FgdCatalog::read(csFgdOriginal);
    QStringList names;
    auto append = [&](const FgdCatalog& catalog) {
        const auto found = catalog.classes().constFind(type.toLower());
        if (found != catalog.classes().cend() && !found->description.isEmpty())
            names << found->description;
    };
    append(active);
    if (chinese) append(chinese.value());
    if (english) append(english.value());
    names.removeDuplicates();
    return names;
}
} // namespace

std::optional<GraphCreation> pickGraphEntity(QWidget& parent, const MapDraft& draft, const FgdCatalog& catalog,
                                             const BrushScene& scene, const BrushKeys& selected,
                                             std::optional<int> sender) {
    QDialog dialog(&parent);
    dialog.setObjectName("graphCreateDialog");
    dialog.setWindowTitle(sender ? uiText("创建并连接") : uiText("创建实体"));
    dialog.resize(QSize(610, sender ? 390 : 530).boundedTo(parent.screen()->availableGeometry().size() - QSize(24, 64)));
    QVBoxLayout layout(&dialog);
    QLabel heading;
    heading.setTextFormat(Qt::PlainText);
    heading.setWordWrap(true);
    if (sender) heading.setText(uiText("只列出 %1 可以连接的实体。")
        .arg(draft.firstValue(*sender, "classname") + " #" + QString::number(*sender)));
    else heading.setText(uiText("选择实体类型，再指定位置或绑定已有固体。"));
    layout.addWidget(&heading);
    QLineEdit query;
    query.setObjectName("graphClassSearch");
    query.setPlaceholderText(uiText("搜索中文名、英文名或实体类名"));
    query.setClearButtonEnabled(true);
    layout.addWidget(&query);
    QListWidget classes;
    classes.setObjectName("graphClasses");
    classes.setUniformItemSizes(true);
    const auto listStyle = QStringLiteral(
        "QListWidget::item { padding: 4px 6px; }"
        "QListWidget::item:selected { background: #175574; color: white; border-left: 3px solid #63cbff; }");
    classes.setStyleSheet(listStyle);
    layout.addWidget(&classes, 3);
    QStringList types = bindableBrushClasses();
    if (catalog.classes().isEmpty()) {
        types << "light" << "info_target" << "info_player_start" << "info_player_deathmatch";
        types += pointTriggerClasses();
    } else {
        for (const auto& cls : catalog.classes())
            if (cls.kind == "pointclass" && cls.name.compare("worldspawn", Qt::CaseInsensitive) &&
                !bindableBrushClasses().contains(cls.name.toLower()))
                types << cls.name;
    }
    types.sort(Qt::CaseInsensitive);
    for (const auto& type : std::as_const(types)) {
        const bool solid = bindableBrushClasses().contains(type);
        if (sender && !DoorConnection::accepts(draft, *sender, type, solid)) continue;
        const auto names = captions(catalog, type);
        auto label = (solid ? uiText("固体实体") : uiText("点实体")) + "    " + type;
        if (!names.isEmpty()) label += "    ·    " + names.join(" / ");
        auto* item = new QListWidgetItem(label, &classes);
        item->setToolTip(label.toHtmlEscaped());
        item->setData(Qt::UserRole, type);
        QString aliases = type;
        aliases.replace('_', ' ');
        if (type == "multi_manager") aliases += " 定时触发器 多重管理器";
        if (type == "func_door") aliases += " 滑动门";
        if (type == "light") aliases += " 灯光 点光源";
        item->setData(Qt::UserRole + 1, label + " " + aliases);
    }

    QLabel placement;
    placement.setTextFormat(Qt::PlainText);
    placement.setWordWrap(true);
    layout.addWidget(&placement);
    QLineEdit origin;
    origin.setObjectName("graphOrigin");
    origin.setPlaceholderText("X Y Z");
    const auto initial = sender ? draft.firstValue(*sender, "origin") : QString();
    origin.setText(initial.isEmpty() ? QStringLiteral("0 0 0") : initial);
    layout.addWidget(&origin);
    QListWidget brushes;
    brushes.setObjectName("graphWorldBrushes");
    brushes.setSelectionMode(QAbstractItemView::ExtendedSelection);
    brushes.setUniformItemSizes(true);
    brushes.setStyleSheet(listStyle);
    layout.addWidget(&brushes, 2);
    int world = -1;
    for (int row = 0; row < draft.document().entities().size(); ++row) {
        const int id = draft.entityIdAt(row);
        if (draft.firstValue(id, "classname") == "worldspawn") {
            world = id;
            break;
        }
    }
    // A map may have tens of thousands of brushes. Point creation needs no list.
    bool loaded = false;
    auto loadBrushes = [&] {
        if (loaded || world < 0) return;
        loaded = true;
        const QSignalBlocker block(brushes);
        for (const auto& brush : scene.brushes) {
            if (brush.entity != world) continue;
            const auto label = QString("#%1     %2     →     %3").arg(brush.index).arg(xyz(brush.low), xyz(brush.high));
            auto* item = new QListWidgetItem(label, &brushes);
            item->setData(Qt::UserRole, brush.index);
            item->setSelected(selected.contains({world, brush.index}));
        }
        if (!brushes.selectedItems().isEmpty()) brushes.scrollToItem(brushes.selectedItems().first());
    };
    QLabel note;
    note.setTextFormat(Qt::PlainText);
    note.setWordWrap(true);
    layout.addWidget(&note);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* ok = buttons.button(QDialogButtonBox::Ok);
    ok->setText(dialog.windowTitle());
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout.addWidget(&buttons);
    auto selectedType = [&] {
        auto* item = classes.currentItem();
        return item && !item->isHidden() ? item->data(Qt::UserRole).toString() : QString();
    };
    auto update = [&] {
        const auto type = selectedType();
        const bool solid = bindableBrushClasses().contains(type);
        if (sender) classes.setMaximumHeight(solid ? 4 * (classes.fontMetrics().height() + 10) : QWIDGETSIZE_MAX);
        origin.setVisible(!type.isEmpty() && !solid);
        brushes.setVisible(solid);
        placement.setVisible(!type.isEmpty());
        QString error;
        if (type.isEmpty()) {
            error = classes.count() ? uiText("未找到") : uiText("没有可连接的实体类型。");
        } else if (solid) {
            loadBrushes();
            placement.setText(uiText("选择世界固体（编号、最小坐标 → 最大坐标）。按 Ctrl 可多选。"));
            if (brushes.selectedItems().isEmpty()) error = uiText("请先选择要绑定的世界固体。");
        } else {
            placement.setText(uiText("地图坐标 X Y Z（用空格分隔）"));
            const auto components = origin.text().simplified().split(' ');
            bool valid = components.size() == 3;
            for (const auto& value : components) {
                bool numeric = false;
                valid = valid && std::isfinite(value.toFloat(&numeric)) && numeric;
            }
            if (!valid) error = uiText("请输入三个有效坐标。");
        }
        auto summary = type;
        if (solid) summary += "    ·    " + uiText("已选 %1 个固体").arg(brushes.selectedItems().size());
        note.setText(error.isEmpty() ? summary : error);
        ok->setEnabled(error.isEmpty());
    };
    auto filter = [&] {
        const auto term = query.text().trimmed();
        int first = -1;
        const QSignalBlocker blocker(classes);
        for (int row = 0; row < classes.count(); ++row) {
            auto* item = classes.item(row);
            const auto type = item->data(Qt::UserRole).toString();
            const bool match = item->data(Qt::UserRole + 1).toString().contains(term, Qt::CaseInsensitive);
            item->setHidden(!match);
            if (match && (first < 0 || type.compare(term, Qt::CaseInsensitive) == 0)) first = row;
        }
        classes.setCurrentRow(first);
        update();
    };
    QObject::connect(&query, &QLineEdit::textChanged, &dialog, filter);
    QObject::connect(&classes, &QListWidget::currentRowChanged, &dialog, update);
    QObject::connect(&origin, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(&brushes, &QListWidget::itemSelectionChanged, &dialog, update);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    filter();
    query.setFocus();
    if (dialog.exec() != QDialog::Accepted || !ok->isEnabled()) return {};
    GraphCreation choice{selectedType(), {}, {}};
    if (bindableBrushClasses().contains(choice.type)) {
        for (auto* item : brushes.selectedItems()) choice.brushes.insert({world, item->data(Qt::UserRole).toInt()});
    } else {
        choice.origin = origin.text();
    }
    return choice;
}
} // namespace gams
