#include "map_editor.h"
#include "entity_studio.h"
#include "ui_language.h"
#include <QAction>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QSpinBox>
#include <QTableWidget>

namespace gams {
QString MapEditor::numberedGroupName(int number) {
    // Stored in the MAP like any other named visibility group, independent of UI language.
    return QStringLiteral("组 %1").arg(number);
}
QString MapEditor::groupDisplayName(const QString& name) {
    if (uiLanguage() != "zh-CN")
        for (int n = 1; n <= 4; ++n)
            if (name == numberedGroupName(n)) return uiText("编号组 %1").arg(n);
    return name;
}
BrushKeys MapEditor::regionMembers() const {
    if (!regionPoints.isEmpty()) return regionRenderKeys;
    auto members = solids;
    const auto* d = studio.activeDraft();
    if (solids.isEmpty() && entity >= 0 && d && d->editable(entity) &&
        d->document().entities().at(d->rowOfEntity(entity)).brushes.isEmpty() &&
        d->firstValue(entity, "classname") != "worldspawn") members.insert({entity, -1});
    return members;
}
void MapEditor::selectRegion(BrushKeys members, bool additive) {
    QSet<int> points;
    members.removeIf([&](const auto& key) {
        if (key.second >= 0) return false;
        points.insert(key.first);
        return true;
    });
    const int primary = members.isEmpty() && points.size() == 1 ? *points.cbegin() : -1;
    setSelection(std::move(members), primary, {}, additive, std::move(points));
}
bool MapEditor::outsideNumberedGroup(int owner, int index) const {
    if (isolatedGroup.isEmpty()) return false;
    const auto found = layers.memberships.constFind({owner, index});
    return found == layers.memberships.cend() || !found->contains(isolatedGroup);
}
void MapEditor::storeNumberedGroup(int number) {
    auto* d = studio.activeDraft();
    if (!d || walkingPosition()) return;
    const auto members = regionMembers();
    if (members.isEmpty()) {
        hint->setText(uiText("先点选对象，或在二维视图框选要加入编号组的区域。"));
        return;
    }
    const auto name = numberedGroupName(number);
    auto next = layers;
    if (!next.groups.contains(name)) next.groups.insert(name, true);
    int added = 0;
    for (auto key : members) {
        auto& names = next.memberships[key];
        if (!names.contains(name)) { names.append(name); ++added; }
    }
    if (added && !applyLayers(next, revision)) return;
    hint->setText(uiText("已加入%1 · 新增 %2 个对象。Ctrl+%3 只看此组。").arg(groupDisplayName(name)).arg(added).arg(number));
}
void MapEditor::showNumberedGroup(int number) {
    if (!studio.activeDraft() || walkingPosition()) return;
    if (!number) {
        if (!isolatedGroup.isEmpty()) {
            isolatedGroup.clear();
            rebuildVisibility();
            hint->setText(uiText("已退出编号组，恢复之前的视图。"));
        }
        return;
    }
    const auto name = numberedGroupName(number);
    if (std::none_of(layers.memberships.cbegin(), layers.memberships.cend(),
                     [&](const QStringList& names) { return names.contains(name); })) {
        hint->setText(uiText("%1 还没有成员。先框选，再按 Ctrl+Shift+%2 加入。").arg(groupDisplayName(name)).arg(number));
        return;
    }
    if (problemSolo) clearProblem();
    isolatedGroup = name;
    rebuildVisibility();
    BrushKeys visible;
    for (const auto& b : scene.brushes)
        if (!(b.displayGroups & viewportHiddenGroups())) visible.insert({b.entity, b.index});
    for (const auto& p : scene.points) visible.insert({p.entity, -1});
    selectRegion(visible);
    hint->setText(uiText("仅显示%1 · %2 个可见对象。Ctrl+0 返回。").arg(groupDisplayName(name)).arg(visible.size()));
}
void MapEditor::addLayerMenus(QMenu* edit) {
    layerMenu = edit->addMenu(uiText("自定义可见组"));
    connect(layerMenu, &QMenu::aboutToShow, this, [this] {
        layerMenu->clear();
        for (int n = 1; n <= 4; ++n) {
            auto* group = layerMenu->addMenu(uiText("编号组 %1").arg(n));
            group->addAction(uiText("加入所选对象\tCtrl+Shift+%1").arg(n), this, [this,n] { storeNumberedGroup(n); });
            group->addAction(uiText("选回并只显示此组\tCtrl+%1").arg(n), this, [this,n] { showNumberedGroup(n); });
        }
        layerMenu->addAction(uiText("退出编号组\tCtrl+0"), this, [this] { showNumberedGroup(0); })
            ->setEnabled(!isolatedGroup.isEmpty());
        layerMenu->addSeparator();
        layerMenu->addAction(uiText("管理组和所选对象…"), this, &MapEditor::manageLayers)->setObjectName("manageVisibilityGroups");
        if (!layers.groups.isEmpty()) layerMenu->addSeparator();
        for (auto i = layers.groups.begin(); i != layers.groups.end(); ++i) {
            auto* toggle = layerMenu->addAction(groupDisplayName(i.key()).replace("&", "&&"));
            toggle->setCheckable(true);
            toggle->setChecked(i.value());
            connect(toggle, &QAction::triggered, this, [this, name = i.key()](bool visible) {
                auto next = layers;
                next.groups[name] = visible;
                applyLayers(next, revision);
            });
        }
    });
    underlayMenu = edit->addMenu(uiText("二维视图底图"));
    int plane = 0;
    for (const auto* label : {"顶视图 (XY)…", "侧视图 (XZ)…", "前视图 (YZ)…"}) {
        ++plane;
        underlayMenu->addAction(uiText(label), this, [this, plane] { editUnderlay(plane); })
            ->setObjectName("gridUnderlay" + QString::number(plane));
    }
    pathMenu = edit->addMenu(uiText("整条路径"));
    for (const auto& [label, cmd] : {std::pair{"复制整条路径", PathCommand::Duplicate}, {"反向", PathCommand::Reverse},
               {"从所选点之后拆开", PathCommand::Split}, {"合并到另一条路径…", PathCommand::Merge}})
        pathMenu->addAction(uiText(label), this, [this, cmd] { editPath(cmd); })->setObjectName(
            QStringList{"duplicatePath","reversePath","splitPath","mergePath"}.at(int(cmd)));
}
bool MapEditor::applyLayers(const EditorLayers& next, quint64 expected) {
    auto* d = studio.activeDraft();
    if (!d || document != d->documentId() || walkingPosition()) return false;
    auto members = regionMembers();
    const auto result = next.save(*d, expected, layers);
    changed(result);
    if (!result) return false;
    members.removeIf([&](auto key) { return next.hidden(key.first, key.second) || outsideNumberedGroup(key.first, key.second); });
    selectRegion(std::move(members));
    return true;
}
void MapEditor::manageLayers() {
    auto* d = studio.activeDraft();
    if (!d || walkingPosition()) return;
    const auto expected = d->revision();
    const auto original = d->documentId();
    const BrushKeys members = regionMembers();
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("自定义可见组"));
    QVBoxLayout layout(&dialog);
    QTableWidget table(0,3);
    table.setObjectName("visibilityGroupTable");
    table.setHorizontalHeaderLabels({uiText("组名"), uiText("显示"), uiText("所选对象属于此组")});
    table.horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setSelectionMode(QAbstractItemView::SingleSelection);
    table.setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout.addWidget(&table);
    auto append = [&](const QString& name, bool visible) {
        const int row = table.rowCount();
        table.insertRow(row);
        auto* label = new QTableWidgetItem(groupDisplayName(name));
        label->setData(Qt::UserRole, name);
        table.setItem(row, 0, label);
        int count = 0;
        for (const auto& key : members) count += layers.memberships.value(key).contains(name);
        for (int col = 1; col <= 2; ++col) {
            auto* item = new QTableWidgetItem;
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            if (col == 2 && members.isEmpty()) item->setFlags(Qt::NoItemFlags);
            item->setCheckState(col == 1 ? (visible ? Qt::Checked : Qt::Unchecked) :
                count == 0 ? Qt::Unchecked : count == members.size() ? Qt::Checked : Qt::PartiallyChecked);
            table.setItem(row,col,item);
        }
    };
    for (auto it = layers.groups.begin(); it != layers.groups.end(); ++it) append(it.key(), it.value());
    table.resizeColumnsToContents();
    table.horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    QHBoxLayout create;
    QLineEdit name;
    name.setMaxLength(128);
    name.setPlaceholderText(uiText("新组名称"));
    QPushButton add(uiText("添加组")), remove(uiText("删除选中组"));
    create.addWidget(&name);
    create.addWidget(&add);
    create.addWidget(&remove);
    layout.addLayout(&create);
    connect(&add, &QPushButton::clicked, &dialog, [&] {
        const auto text = name.text().trimmed();
        if (text.isEmpty()) return;
        for (int i = 0; i < table.rowCount(); ++i)
            if (table.item(i,0)->data(Qt::UserRole).toString() == text) { table.selectRow(i); return; }
        append(text, true);
        table.selectRow(table.rowCount()-1);
        if (!members.isEmpty()) table.item(table.rowCount()-1,2)->setCheckState(Qt::Checked);
        name.clear();
    });
    connect(&remove, &QPushButton::clicked, &dialog, [&] { if (table.currentRow() >= 0) table.removeRow(table.currentRow()); });
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addWidget(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    dialog.resize(520,330);
    if (dialog.exec() != QDialog::Accepted || original != document) return;
    auto next = layers;
    next.groups.clear();
    for (int row = 0; row < table.rowCount(); ++row) {
        const auto group = table.item(row,0)->data(Qt::UserRole).toString();
        next.groups.insert(group, table.item(row,1)->checkState() == Qt::Checked);
        const auto state = table.item(row,2)->checkState();
        for (const auto& key : members) {
            if (state == Qt::Checked && !next.memberships.value(key).contains(group)) next.memberships[key].append(group);
            if (state == Qt::Unchecked && next.memberships.contains(key)) next.memberships[key].removeAll(group);
        }
    }
    for (auto it = next.memberships.begin(); it != next.memberships.end();) {
        it.value().removeIf([&](const QString& group) { return !next.groups.contains(group); });
        if (it.value().isEmpty()) it = next.memberships.erase(it);
        else ++it;
    }
    applyLayers(next, expected);
}

void MapEditor::editUnderlay(int plane) {
    if (!studio.activeDraft() || walkingPosition()) return;
    const auto expected = revision;
    const auto original = document;
    auto u = layers.underlays.value(plane);
    QDialog dialog(this);
    dialog.setWindowTitle(underlayMenu->actions().at(plane-1)->text());
    QFormLayout layout(&dialog);
    QLabel file(u.filename);
    file.setTextFormat(Qt::PlainText);
    QPushButton browse(uiText("选择 PNG / BMP…")), remove(uiText("移除底图"));
    layout.addRow(&file, &browse);
    QDoubleSpinBox x, y, scale;
    for (auto* box : {&x,&y}) { box->setRange(-262144,262144); box->setDecimals(3); }
    x.setValue(u.anchor.x());
    y.setValue(u.anchor.y());
    scale.setDecimals(4);
    scale.setRange(.0001, 65536);
    scale.setValue(u.unitsPerPixel);
    QSpinBox light;
    light.setRange(0,100);
    light.setSuffix("%");
    light.setValue(u.brightness);
    layout.addRow(plane == 3 ? uiText("左上角 Y") : uiText("左上角 X"), &x);
    layout.addRow(plane == 1 ? uiText("左上角 Y") : uiText("左上角 Z"), &y);
    layout.addRow(uiText("每像素的地图单位"), &scale);
    layout.addRow(uiText("亮度"), &light);
    layout.addRow(&remove);
    remove.setEnabled(!u.png.isEmpty());
    connect(&browse, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getOpenFileName(&dialog, uiText("选择底图"), {}, "PNG / BMP (*.png *.bmp)");
        if (path.isEmpty()) return;
        const auto loaded = GridUnderlay::load(path);
        if (!loaded) { QMessageBox::warning(&dialog, dialog.windowTitle(), loaded.error().message); return; }
        u = loaded.value();
        file.setText(u.filename);
        remove.setEnabled(true);
    });
    connect(&remove, &QPushButton::clicked, &dialog, [&] { u = {}; file.clear(); remove.setEnabled(false); });
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addRow(&buttons);
    connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || original != document) return;
    auto next = layers;
    if (u.png.isEmpty()) next.underlays.remove(plane);
    else {
        u.anchor = {x.value(), y.value()};
        u.unitsPerPixel = scale.value();
        u.brightness = light.value();
        next.underlays.insert(plane,u);
    }
    applyLayers(next, expected);
}
void MapEditor::editPath(PathCommand command) {
    auto* d = studio.activeDraft();
    if (!d || walkingPosition()) return;
    EditorPaths paths(*d);
    const auto selected = entity;
    auto chain = paths.chain(selected);
    if (!chain) { hint->setText(chain.error().message); return; }
    QString head;
    if (command == PathCommand::Merge) {
        const auto heads = paths.mergeHeads(selected);
        if (heads.isEmpty()) { hint->setText(uiText("需要另一条有唯一名称的开放路径。")); return; }
        const auto original = document;
        bool ok = false;
        head = QInputDialog::getItem(this, uiText("合并路径"), uiText("将当前路径的终点连接到"), heads, 0, false, &ok);
        if (!ok || original != document) return;
    }
    std::array<double,3> offset{};
    offset[activePlaneH] = grid->currentText().toDouble();
    auto result = paths.edit(command, selected, head, offset);
    if (!result) { hint->setText(result.error().message); return; }
    studio.refreshDraft();
    choose(result.value(), -1);
    hint->setText(uiText("已更新路径，Ctrl+Z 可撤销。"));
}
} // namespace gams
