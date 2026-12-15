#include "entity_library.h"
#include "ui_language.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace gams {
namespace {
QPixmap preview(const PreparedKit& kit, EntityKit kind) {
    QPixmap pix(416, 128);
    pix.fill(QColor("#101d26"));
    QPainter p(&pix);
    if (kind == EntityKit::Timer || kind == EntityKit::Display) {
        int x = 104;
        for (int digit : {1, 2, 3, 4, 5}) {
            p.drawImage(x, 10, kitSymbol(digit));
            x += 36;
            if (digit == 2 || digit == 4) {
                if (digit == 2)
                    p.fillRect(x + 2, 29, 5, 5, QColor("#65efd1"));
                p.fillRect(x + 2, 55, 5, 5, QColor("#65efd1"));
                x += 12;
            }
        }
        p.fillRect(42, 82, 332, 1, QColor("#31454c"));
        for (int i = 1; i <= 10; ++i)
            p.drawImage(QRect(67 + (i - 1) * 30, 90, 14, 28), kitSymbol(i % 10));
        if (kind == EntityKit::Timer)
            for (int i = 0; i < 3; ++i)
                p.drawImage(QRect(348 + i * 21, 34, 21, 21), kitSymbol(i + 10));
    } else if (kind == EntityKit::Buttons) {
        for (int i = 0; i < 3; ++i)
            p.drawImage(QRect(88 + i * 88, 32, 64, 64), kitSymbol(i + 10));
    } else {
        BrushScene scene;
        kit.clip.appendPreview(scene);
        const auto center = kit.clip.center();
        auto project = [center](QVector3D v) {
            v -= center;
            return QPointF(v.x() + .5 * v.y(), -.3 * v.y() - v.z());
        };
        double scale = 16;
        auto include = [&](QVector3D v) {
            const auto xy = project(v);
            scale = std::min({scale, 196 / (1 + std::abs(xy.x())), 54 / (1 + std::abs(xy.y()))});
        };
        for (const auto& b : scene.brushes) {
            include(b.low);
            include(b.high);
        }
        for (auto v : kit.clip.previewPoints())
            include(v);
        p.translate(208, 64);
        p.setPen(QColor("#65efd1"));
        p.setBrush(QColor(90, 215, 193, 32));
        for (const auto& b : scene.brushes)
            for (const auto& face : b.faces) {
                QPolygonF polygon;
                for (auto v : face.vertices)
                    polygon.append(project(v) * scale);
                p.drawPolygon(polygon);
            }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ffd07b"));
        for (auto v : kit.clip.previewPoints())
            p.drawEllipse(project(v) * scale, 2., 2.);
    }
    return pix;
}

QString instructions(EntityKit kind) {
    switch (kind) {
    case EntityKit::Timer:
        return uiText("三个按钮依次为开始、停止、清零。可把停止按钮移到终点。");
    case EntityKit::Buttons:
        return uiText("三个按钮分别触发 start、stop、reset。与控制器使用相同前缀。");
    case EntityKit::Controller:
        return uiText("每 0.1 秒计一次，逐位进位。按钮和显示板需另放，三者使用相同前缀。");
    case EntityKit::Display:
        return uiText("五位显示板，格式为分、秒和十分之一秒。与控制器使用相同前缀。");
    case EntityKit::Healing:
        return uiText("将触发区贴地放置。上方的隐形门向下移动，用负伤害加血。需要 AAATRIGGER。");
    case EntityKit::Saved:
        return uiText("组合内部连线会随前缀改名，通向组合外的目标保留原名。");
    }
    return {};
}
} // namespace

std::optional<BrushClipboard> chooseEntityKit(QWidget* parent, const ShapeLibrary& library,
                                              const MapDocument& dest,
                                              const std::function<Result<BrushClipboard>()>& capture) {
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("实体仓库"));
    dialog.setObjectName("entityLibrary");
    auto* root = new QVBoxLayout(&dialog);
    root->setSpacing(14);
    auto* columns = new QHBoxLayout;
    columns->setSpacing(16);
    root->addLayout(columns);
    auto* left = new QVBoxLayout;
    columns->addLayout(left);
    auto* list = new QListWidget;
    list->setObjectName("entityKits");
    list->setMinimumWidth(190);
    list->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    list->setSpacing(3);
    left->addWidget(list, 1);
    auto add = [&](QString label, EntityKit kind) {
        auto* item = new QListWidgetItem(label, list);
        item->setData(Qt::UserRole, int(kind));
        item->setToolTip(label);
        item->setSizeHint({qMax(172, list->fontMetrics().horizontalAdvance(label) + 12),
                           qMax(26, list->fontMetrics().height() + 8)});
        return item;
    };
    add(uiText("KZ 计时器 · 整套"), EntityKit::Timer);
    add(uiText("启停与清零按钮"), EntityKit::Buttons);
    add(uiText("计数控制器"), EntityKit::Controller);
    add(uiText("数字显示板"), EntityKit::Display);
    add(uiText("加血板"), EntityKit::Healing);
    auto* group = new QListWidgetItem(uiText("我的组合"), list);
    group->setFlags(Qt::NoItemFlags);
    for (const auto& name : library.savedNames())
        add(name, EntityKit::Saved);
    auto* save = new QPushButton(uiText("保存当前选区…"));
    save->setObjectName("saveEntityKit");
    save->setEnabled(bool(capture));
    save->setToolTip(uiText("选中需要一起保存的固体和点实体，再打开仓库。"));
    left->addWidget(save);

    auto* right = new QVBoxLayout;
    right->setSpacing(10);
    columns->addLayout(right, 1);
    auto label = [&] {
        auto* l = new QLabel;
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        l->setMinimumWidth(416);
        right->addWidget(l);
        return l;
    };
    auto* heading = label();
    auto font = heading->font();
    font.setBold(true);
    heading->setFont(font);
    auto* picture = new QLabel;
    picture->setStyleSheet("background-color: #101d26;");
    picture->setAlignment(Qt::AlignCenter);
    picture->setMinimumSize(416, 128);
    right->addWidget(picture);
    auto* help = label();
    auto* form = new QFormLayout;
    form->setVerticalSpacing(8);
    right->addLayout(form);
    auto* prefix = new QLineEdit("kz");
    prefix->setMaxLength(24);
    prefix->setObjectName("kitPrefix");
    form->addRow(uiText("名称前缀"), prefix);
    auto* mode = new QComboBox;
    mode->setObjectName("kitDisplay");
    mode->addItems({uiText("数字纹理 · func_wall_toggle"), "SPR · env_sprite"});
    form->addRow(uiText("数字显示"), mode);
    auto* pattern = new QLineEdit;
    pattern->setObjectName("kitPattern");
    pattern->setClearButtonEnabled(true);
    form->addRow(uiText("自定义资源"), pattern);
    auto* healing = new QSpinBox;
    healing->setRange(1, 10000);
    healing->setValue(10000);
    form->addRow(uiText("加血量"), healing);
    auto* status = label();
    status->setObjectName("kitStatus");
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* assets = label();
    right->addStretch();
    auto* actions = new QDialogButtonBox(QDialogButtonBox::Cancel);
    actions->button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    auto* place = actions->addButton(uiText("在网格中放置"), QDialogButtonBox::AcceptRole);
    place->setObjectName("placeEntityKit");
    place->setDefault(true);
    auto* exportButton = actions->addButton(uiText("导出默认资源…"), QDialogButtonBox::ActionRole);
    root->addWidget(actions);

    std::optional<BrushClipboard> pending;
    auto update = [&] {
        pending.reset();
        place->setEnabled(false);
        picture->clear();
        auto* item = list->currentItem();
        if (!item || item == group)
            return;
        const auto kind = EntityKit(item->data(Qt::UserRole).toInt());
        const bool digits = kind == EntityKit::Timer || kind == EntityKit::Display;
        const bool sprites = mode->currentIndex() == 1;
        heading->setText(item->text());
        help->setText(instructions(kind));
        form->setRowVisible(mode, digits);
        form->setRowVisible(pattern, digits);
        form->setRowVisible(healing, kind == EntityKit::Healing);
        pattern->setPlaceholderText(digitPattern(sprites));
        assets->setVisible(digits || kind == EntityKit::Buttons);
        assets->setText(digits ? uiText("上图为默认数字示意。留空使用默认资源，# 代表 0–9。请加载 "
                                        "gams_kz.wad，使用 SPR 时还需提供 sprites 目录。")
                               : uiText("请加载 gams_kz.wad 中的按钮纹理。"));
        QByteArray bytes;
        if (kind == EntityKit::Saved) {
            const auto read = library.readEntry(item->text());
            if (!read) {
                status->setText(read.error().message);
                return;
            }
            bytes = read.value();
        }
        const KitOptions options{kind, prefix->text(), sprites, pattern->text().trimmed(), healing->value()};
        const auto result = prepareKit(dest, options, bytes);
        if (!result) {
            status->setText(result.error().message);
            return;
        }
        const auto& kit = result.value();
        status->setText(uiText("%1 个实体 · %2 个固体 · 实际前缀 %3")
                            .arg(kit.entityCount)
                            .arg(kit.clip.previewKeys().size())
                            .arg(kit.prefix));
        picture->setPixmap(preview(kit, kind));
        pending = kit.clip;
        place->setEnabled(true);
    };
    QObject::connect(list, &QListWidget::currentItemChanged, &dialog, update);
    QObject::connect(prefix, &QLineEdit::textChanged, &dialog, update);
    QString patterns[2];
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
        patterns[1 - index] = pattern->text();
        const QSignalBlocker blocker(pattern);
        pattern->setText(patterns[index]);
        update();
    });
    QObject::connect(pattern, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(healing, &QSpinBox::valueChanged, &dialog, update);
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        auto selection = capture();
        if (!selection) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), selection.error().message);
            return;
        }
        const auto name = QInputDialog::getText(&dialog, uiText("保存当前选区…"), uiText("名称")).trimmed();
        if (name.isEmpty())
            return;
        const auto result = library.saveFragment(name, selection.value());
        if (!result) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), result.error().message);
            return;
        }
        list->setCurrentItem(add(name, EntityKit::Saved));
    });
    QObject::connect(exportButton, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getExistingDirectory(&dialog, uiText("导出默认资源…"));
        if (path.isEmpty())
            return;
        const auto result = exportKitAssets(QDir(path));
        if (!result)
            QMessageBox::warning(&dialog, dialog.windowTitle(), result.error().message);
        else
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     uiText("已导出 gams_kz.wad 和 10 个 SPR 文件。\n%1").arg(result.value()));
    });
    QObject::connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    list->setCurrentRow(0);
    dialog.resize(700, 478);
    return dialog.exec() == QDialog::Accepted ? pending : std::nullopt;
}
} // namespace gams
