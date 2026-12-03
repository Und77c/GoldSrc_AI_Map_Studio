#include "ui_language.h"
#include "game_textures.h"
#include "core/wad_core/archive.h"
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
GameTextures::GameTextures() {
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(uiText("使用的纹理")));
    table = new QTableWidget(0, 3);
    table->setObjectName("profileWads");
    table->setHorizontalHeaderLabels({uiText("路径"), uiText("数量"), uiText("大小")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column : {1, 2})
        table->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(table, 1);
    auto* actions = new QHBoxLayout;
    layout->addLayout(actions);
    auto* files = new QPushButton(uiText("添加文件…"));
    auto* folder = new QPushButton(uiText("添加目录…"));
    remove = new QPushButton(uiText("删除"));
    up = new QPushButton("↑");
    down = new QPushButton("↓");
    up->setAccessibleName(uiText("上移纹理包"));
    down->setAccessibleName(uiText("下移纹理包"));
    up->setObjectName("profileWadUp");
    down->setObjectName("profileWadDown");
    remove->setObjectName("profileWadRemove");
    for (auto* button : {up, down})
        button->setFixedWidth(28);
    for (auto* button : {files, folder, remove, up, down})
        actions->addWidget(button);
    connect(files, &QPushButton::clicked, this,
            [this] { addFiles(QFileDialog::getOpenFileNames(this, uiText("添加纹理包"), {}, "WAD3 (*.wad)")); });
    connect(folder, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getExistingDirectory(this, uiText("添加此目录中的 WAD"));
        if (path.isEmpty())
            return;
        QStringList paths;
        for (const auto& file : QDir(path).entryInfoList({"*.wad"}, QDir::Files, QDir::Name))
            paths << file.absoluteFilePath();
        addFiles(paths);
    });
    connect(table, &QTableWidget::itemSelectionChanged, this, [this] { updateButtons(); });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int row = table->currentRow();
        table->removeRow(row);
        if (table->rowCount())
            table->selectRow(qMin(row, table->rowCount() - 1));
        updateButtons();
    });
    connect(up, &QPushButton::clicked, this, [this] { move(-1); });
    connect(down, &QPushButton::clicked, this, [this] { move(1); });
    layout->addWidget(new QLabel(uiText("纹理亮度")));
    auto* light = new QHBoxLayout;
    layout->addLayout(light);
    light->addWidget(new QLabel(uiText("暗")));
    brightness = new QSlider(Qt::Horizontal);
    brightness->setObjectName("profileBrightness");
    brightness->setRange(25, 200);
    brightness->setValue(100);
    light->addWidget(brightness);
    light->addWidget(new QLabel(uiText("亮")));
    auto* form = new QFormLayout;
    layout->addLayout(form);
    scale = new QDoubleSpinBox;
    scale->setObjectName("profileTextureScale");
    scale->setDecimals(3);
    scale->setRange(0.001, 128);
    scale->setValue(1);
    form->addRow(uiText("默认纹理比例"), scale);
    auto* palette = new QLineEdit(uiText("WAD3 内置调色板"));
    palette->setEnabled(false);
    form->addRow(uiText("调色板文件"), palette);
    updateButtons();
}
void GameTextures::move(int offset) {
    const int row = table->currentRow(), next = row + offset;
    if (row < 0 || next < 0 || next >= table->rowCount())
        return;
    for (int col = 0; col < table->columnCount(); ++col) {
        auto* item = table->takeItem(row, col);
        table->setItem(row, col, table->takeItem(next, col));
        table->setItem(next, col, item);
    }
    table->selectRow(next);
    updateButtons();
}
void GameTextures::updateButtons() {
    const int row = table->currentRow();
    remove->setEnabled(row >= 0);
    up->setEnabled(row > 0);
    down->setEnabled(row >= 0 && row + 1 < table->rowCount());
}
QVariantMap GameTextures::values() const {
    QStringList paths;
    for (int row = 0; row < table->rowCount(); ++row)
        paths << table->item(row, 0)->text();
    return {{"wads", paths}, {"brightness", brightness->value()}, {"scale", scale->value()}};
}
void GameTextures::restore(const QVariantMap& value) {
    table->setRowCount(0);
    addFiles(value.value("wads").toStringList());
    brightness->setValue(value.value("brightness", 100).toInt());
    scale->setValue(value.value("scale", 1.).toDouble());
    updateButtons();
}
void GameTextures::addFiles(const QStringList& paths) {
    auto known = values().value("wads").toStringList();
    for (const auto& path : paths) {
        const QFileInfo file(path);
        const auto canonical = file.canonicalFilePath();
        const auto name = QDir::cleanPath(canonical.isEmpty() ? file.absoluteFilePath() : canonical);
        if (known.contains(name, Qt::CaseInsensitive))
            continue;
        known << name;
        const int row = table->rowCount();
        table->insertRow(row);
        auto* label = new QTableWidgetItem(name);
        label->setToolTip(name);
        table->setItem(row, 0, label);
        if (isVisible())
            updateRow(row);
        table->selectRow(row);
    }
    updateButtons();
}
void GameTextures::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    for (int row = 0; row < table->rowCount(); ++row)
        if (!table->item(row, 1))
            updateRow(row);
}
void GameTextures::updateRow(int row) {
    const QFileInfo file(table->item(row, 0)->text());
    const auto wad = wad::Archive::open(file.absoluteFilePath());
    auto* count = new QTableWidgetItem;
    if (wad) {
        const auto& entries = wad.value().entries();
        count->setText(QString::number(
            std::count_if(entries.cbegin(), entries.cend(), [](const auto& e) { return e.previewable(); })));
    } else {
        count->setText(file.exists() ? uiText("无效") : uiText("缺失"));
        count->setToolTip(wad.error().message);
    }
    table->setItem(row, 1, count);
    table->setItem(
        row, 2, new QTableWidgetItem(file.exists() ? QLocale().formattedDataSize(file.size()) : QString("—")));
}
} // namespace gams
