#include "viewport_lab.h"
#include "core/bsp_core/scene.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QFileDialog>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams::lab {
namespace {
QString xyz(QVector3D v) {
    return QString("%1  %2  %3").arg(v.x(), 0, 'f', 2).arg(v.y(), 0, 'f', 2).arg(v.z(), 0, 'f', 2);
}
} // namespace
class LabCanvas final : public QWidget {
  public:
    LabCanvas(const BrushScene& map, const QHash<QString, QImage>& images, EditorCamera initial,
              QWidget* parent)
        : QWidget(parent), scene(map), textures(images), view(initial) {
        setMinimumSize(380, 280);
        setFocusPolicy(Qt::StrongFocus);
        view.pointIds = nullptr;
        setObjectName("labCanvas");
    }
    const BrushScene& scene;
    const QHash<QString, QImage>& textures;
    EditorCamera view;
    std::optional<BspWorld> world;
    Visibility pvs;
    QList<QList<QVector3D>> portalPaths;
    Overlay leak;
    bool compiled{}, drawPortals{true}, drawLeak{true};
    std::optional<FaceKey> selected;
    std::function<void(QPoint)> clicked;

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        QString caption;
        if (compiled && world) {
            p.fillRect(rect(), QColor("#18212a"));
            const int leaf = world->leafAt(view.eye);
            if (leaf != pvs.leaf)
                pvs = world->visibility(leaf);
            const bool valid = pvs.unavailable.isEmpty();
            p.setPen(QColor("#80c5d0"));
            for (int i = 0; i < world->polygons.size(); ++i) {
                if (valid && !pvs.faces.testBit(i))
                    continue;
                p.drawPolygon(projectPolygon(world->polygons[i], view, size()));
            }
            caption =
                QString("BSP 世界线框 · 叶子 %1 · ").arg(leaf) +
                (valid
                     ? QString("PVS %1 叶 / %2 个候选世界面").arg(pvs.visibleLeaves).arg(pvs.faces.count(true))
                     : pvs.unavailable + " · 显示全部世界面");
        } else {
            const auto pixels = size().scaled(QSize(900, 650), Qt::KeepAspectRatio).boundedTo(size());
            const int entity = selected ? (*selected)[0] : -1, brush = selected ? (*selected)[1] : -1;
            QList<FaceKey> faces;
            if (selected && brush >= 0)
                faces.append(*selected);
            p.drawImage(rect(), renderMap(scene, view, pixels, textures, entity, brush, 0, {}, {},
                                          RenderStyle::Textured, true, &faces, true));
            if (!faces.isEmpty()) {
                for (const auto& solid : scene.brushes)
                    if (solid.entity == entity && solid.index == brush) {
                        p.setPen(QPen(QColor("#ffd46e"), 2, Qt::DashLine));
                        p.drawPolygon(projectPolygon(solid.faces[faces.first()[2]].vertices, view, size()));
                        break;
                    }
            }
            caption = "MAP 草稿";
        }
        auto lines = [&](const QList<QList<QVector3D>>& paths, bool closed, QColor color) {
            p.setPen(QPen(color, 2));
            for (const auto& path : paths) {
                const int edges = int(path.size()) - (closed ? 0 : 1);
                for (int j = 0; j < edges; ++j) {
                    if (auto line = projectSegment(path[j], path[(j + 1) % path.size()], view, size()))
                        p.drawLine(*line);
                }
            }
        };
        if (drawPortals)
            lines(portalPaths, true, QColor("#65e49b"));
        if (drawLeak)
            lines(leak.paths, leak.closed, QColor("#ff8275"));
        p.setPen(Qt::white);
        p.fillRect(0, 0, width(), 44, QColor(15, 20, 26, 220));
        p.drawText(8, 17, caption);
        p.drawText(8, 36,
                   QString("XYZ %1    yaw %2°   pitch %3°   FOV %4°")
                       .arg(xyz(view.eye))
                       .arg(view.yaw, 0, 'f', 1)
                       .arg(view.pitch, 0, 'f', 1)
                       .arg(qRadiansToDegrees(2 * std::atan(0.5 / view.focalRatio)), 0, 'f', 1));
    }
    void mousePressEvent(QMouseEvent* e) override {
        setFocus();
        last = e->pos();
        if (e->button() == Qt::LeftButton && !compiled)
            clicked(last);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!e->buttons().testFlag(Qt::RightButton))
            return;
        const QPoint delta = e->pos() - last;
        last = e->pos();
        view.yaw -= delta.x() * .35f;
        view.pitch = qBound(-89.f, view.pitch - delta.y() * .35f, 89.f);
        update();
    }
    void wheelEvent(QWheelEvent* e) override {
        view.eye += view.forward() * (e->angleDelta().y() / 120.f * 32);
        update();
        e->accept();
    }
    void keyPressEvent(QKeyEvent* e) override {
        QVector3D delta;
        switch (e->key()) {
        case Qt::Key_W:
            delta = view.forward();
            break;
        case Qt::Key_S:
            delta = -view.forward();
            break;
        case Qt::Key_D:
            delta = view.right();
            break;
        case Qt::Key_A:
            delta = -view.right();
            break;
        case Qt::Key_E:
            delta.setZ(1);
            break;
        case Qt::Key_Q:
            delta.setZ(-1);
            break;
        default:
            QWidget::keyPressEvent(e);
            return;
        }
        view.eye += delta * (e->modifiers().testFlag(Qt::ShiftModifier) ? 64.f : 12.f);
        update();
    }

  private:
    QPoint last;
};

ViewportLab::ViewportLab(const MapDraft& map, const FgdCatalog& catalog, const BrushScene& brushes,
                         const QHash<QString, QImage>& textures, EditorCamera initial, QWidget* parent)
    : QDialog(parent), draft(map), scene(brushes) {
    setWindowTitle("GAMS · 3D 对照测试");
    resize(1120, 730);
    auto* layout = new QVBoxLayout(this);
    auto* toolbar = new QHBoxLayout;
    layout->addLayout(toolbar);
    auto button = [this](QBoxLayout* row, QString text, auto fn) {
        auto* b = new QPushButton(text, this);
        row->addWidget(b);
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, fn);
        return b;
    };
    mode = new QComboBox;
    mode->setObjectName("labMode");
    mode->addItem("MAP 草稿");
    toolbar->addWidget(mode);
    button(toolbar, "打开 BSP / PRT / 泄漏线…", [this] {
        const auto path =
            QFileDialog::getOpenFileName(this, "打开诊断文件", QFileInfo(draft.sourcePath()).absolutePath(),
                                         "诊断文件 (*.bsp *.prt *.pts *.lin)");
        if (path.isEmpty())
            return;
        auto result = loadFile(path);
        if (!result)
            QMessageBox::warning(this, "读取失败", result.error().message);
    });
    bookmarks = new QComboBox;
    bookmarks->setObjectName("labBookmarks");
    bookmarks->setMinimumWidth(130);
    toolbar->addWidget(bookmarks);
    button(toolbar, "存机位…", [this] { saveCamera(); });
    button(toolbar, "回到机位", [this] { restoreCamera(); });
    button(toolbar, "删除机位", [this] {
        if (bookmarks->currentIndex() >= 0) {
            bookmarks->removeItem(bookmarks->currentIndex());
            persistCameras();
        }
    });
    toolbar->addStretch();
    auto* split = new QSplitter;
    layout->addWidget(split, 1);
    canvas = new LabCanvas(scene, textures, initial, split);
    auto* side = new QWidget(split);
    auto* panel = new QVBoxLayout(side);
    split->setStretchFactor(0, 3);
    split->setSizes({790, 295});
    panel->addWidget(new QLabel("拾取候选（由近至远）"));
    hits = new QListWidget;
    hits->setObjectName("labHits");
    panel->addWidget(hits, 1);
    surface = new QLabel;
    surface->setWordWrap(true);
    surface->setTextInteractionFlags(Qt::TextSelectableByMouse);
    panel->addWidget(surface);
    auto* edit = button(panel, "在编辑器打开选中面的属性", [this] {
        if (!canvas->compiled && hits->currentRow() >= 0 && canvas->selected && (*canvas->selected)[1] >= 0) {
            editFace = canvas->selected;
            accept();
        }
    });
    edit->setObjectName("labEditFace");
    panel->addWidget(new QLabel("实体 QA · 双击定位字段"));
    issues = new QListWidget;
    issues->setObjectName("labIssues");
    panel->addWidget(issues, 1);
    fields = new QTableWidget(0, 2);
    fields->setObjectName("labFields");
    fields->setHorizontalHeaderLabels({"键", "值"});
    fields->horizontalHeader()->setStretchLastSection(true);
    fields->setEditTriggers(QAbstractItemView::NoEditTriggers);
    panel->addWidget(fields, 1);
    const EntityIndex index(draft, catalog);
    auto names = index.references.keys();
    names.sort();
    for (const auto& name : names) {
        if (index.definitions.contains(name))
            continue;
        for (auto loc : index.references.value(name)) {
            const auto& pair = map.document().entities()[loc.entity].pairs[loc.row];
            issues->addItem(QString("#%1 %2 · %3 → %4")
                                .arg(loc.entity)
                                .arg(index.entities[loc.entity].classname, map.display(pair.key), name));
            problems.append(loc);
        }
    }
    if (problems.isEmpty())
        issues->addItem("没有缺失的实体引用");
    auto* overlayBar = new QHBoxLayout;
    layout->addLayout(overlayBar);
    for (auto pair : {std::pair{QString("PRT 门户（绿）"), &canvas->drawPortals},
                      std::pair{QString("泄漏线（红）"), &canvas->drawLeak}}) {
        auto* check = new QCheckBox(pair.first);
        check->setChecked(true);
        overlayBar->addWidget(check);
        connect(check, &QCheckBox::toggled, this, [this, flag = pair.second](bool on) {
            *flag = on;
            canvas->update();
        });
    }
    files = new QLabel;
    files->setWordWrap(true);
    overlayBar->addWidget(files, 1);
    portalControls = new QWidget(this);
    auto* regionBar = new QHBoxLayout(portalControls);
    regionBar->setContentsMargins(0, 0, 0, 0);
    auto* regionLabel = new QLabel("PRT 起点区域");
    portalRegion = new QSpinBox;
    portalRegion->setObjectName("labPortalRegion");
    portalRegion->setSpecialValueText("全部区域");
    portalRegion->setKeyboardTracking(false);
    regionLabel->setBuddy(portalRegion);
    regionBar->addWidget(regionLabel);
    regionBar->addWidget(portalRegion);
    auto* destinationLabel = new QLabel("终点区域");
    portalDestination = new QSpinBox;
    portalDestination->setObjectName("labPortalDestination");
    portalDestination->setSpecialValueText("仅看邻区");
    portalDestination->setKeyboardTracking(false);
    destinationLabel->setBuddy(portalDestination);
    regionBar->addWidget(destinationLabel);
    regionBar->addWidget(portalDestination);
    portalSummary = new QLineEdit;
    portalSummary->setObjectName("labPortalNeighbors");
    portalSummary->setAccessibleName("门户邻区或最短路径");
    portalSummary->setReadOnly(true);
    portalSummary->setMaxLength(std::numeric_limits<int>::max());
    regionBar->addWidget(portalSummary, 1);
    layout->addWidget(portalControls);
    portalControls->hide();
    connect(portalRegion, &QSpinBox::valueChanged, this, &ViewportLab::updatePortalSelection);
    connect(portalDestination, &QSpinBox::valueChanged, this, &ViewportLab::updatePortalSelection);
    layout->addWidget(new QLabel(
        "右键拖动转向 · WASD 前后左右 · Q/E 升降 · 滚轮前进后退 · 单击 MAP 表面选择，同一点再点切换候选"));
    connect(mode, &QComboBox::currentIndexChanged, this, [this, edit](int i) {
        canvas->compiled = i == 1;
        hits->setEnabled(!i);
        edit->setEnabled(!i);
        canvas->update();
    });
    connect(hits, &QListWidget::currentRowChanged, this, [this](int i) { selectHit(i); });
    connect(issues, &QListWidget::itemDoubleClicked, this,
            [this](auto* item) { locateIssue(issues->row(item)); });
    canvas->clicked = [this](QPoint p) { pick(p); };
    const auto path = draft.sourcePath();
    const auto id = path.isEmpty() ? draft.document().sha256() : QFileInfo(path).absoluteFilePath();
    settingsKey = "cameras/" + QString::fromLatin1(
                                   QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex());
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "GAMS", "ViewportLab");
    const auto saved = QJsonDocument::fromJson(settings.value(settingsKey).toByteArray()).array();
    for (const auto& entry : saved) {
        const auto list = entry.toArray().toVariantList();
        if (list.size() == 7 && list.last().toFloat() > 0)
            bookmarks->addItem(list.first().toString(), list);
    }
}
EditorCamera ViewportLab::camera() const { return canvas->view; }
void ViewportLab::persistCameras() {
    QJsonArray list;
    for (int i = 0; i < bookmarks->count(); ++i)
        list.append(QJsonArray::fromVariantList(bookmarks->itemData(i).toList()));
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "GAMS", "ViewportLab");
    settings.setValue(settingsKey, QJsonDocument(list).toJson(QJsonDocument::Compact));
    settings.sync();
    if (settings.status() != QSettings::NoError)
        QMessageBox::warning(this, "机位保存失败", settings.fileName());
}
void ViewportLab::saveCamera() {
    bool ok = false;
    const auto name = QInputDialog::getText(this, "保存机位", "名称", QLineEdit::Normal,
                                            QString("机位 %1").arg(bookmarks->count() + 1), &ok)
                          .trimmed();
    if (!ok || name.isEmpty())
        return;
    const auto& c = canvas->view;
    QVariantList entry{name, c.eye.x(), c.eye.y(), c.eye.z(), c.yaw, c.pitch, c.focalRatio};
    bookmarks->addItem(name, entry);
    bookmarks->setCurrentIndex(bookmarks->count() - 1);
    persistCameras();
}
void ViewportLab::restoreCamera() {
    const auto a = bookmarks->currentData().toList();
    if (a.size() != 7)
        return;
    auto& c = canvas->view;
    c.eye = {a[1].toFloat(), a[2].toFloat(), a[3].toFloat()};
    c.yaw = a[4].toFloat();
    c.pitch = a[5].toFloat();
    c.focalRatio = a[6].toFloat();
    canvas->update();
}
Result<bool> ViewportLab::loadFile(const QString& path) {
    const auto ext = QFileInfo(path).suffix().toLower();
    if (ext == "bsp") {
        const auto bytes = readPreviewInput(path);
        if (!bytes)
            return bytes.error();
        auto world = BspWorld::load(bytes.value());
        if (!world)
            return world.error();
        canvas->world = world.value();
        canvas->pvs = {};
        bspPath = path;
        if (mode->count() == 1)
            mode->addItem("BSP 世界 / PVS");
        mode->setCurrentIndex(1);
    } else {
        if (ext != "prt" && ext != "pts" && ext != "lin")
            return Error{"lab.type", "不支持的诊断文件", path};
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return Error{"lab.open", file.errorString(), path};
        const auto bytes = file.read(32 * 1024 * 1024 + 1);
        if (file.error() != QFileDevice::NoError)
            return Error{"lab.read", file.errorString(), path};
        const auto result = parseOverlay(bytes, ext == "prt");
        if (!result)
            return result.error();
        if (ext == "prt") {
            portalData = result.value();
            portalPath = path;
            const QSignalBlocker block(portalRegion);
            const QSignalBlocker blockDestination(portalDestination);
            portalRegion->setRange(-1, portalData.regionCount - 1);
            portalDestination->setRange(-1, portalData.regionCount - 1);
            portalRegion->setValue(-1);
            updatePortalSelection();
            portalControls->show();
        } else {
            canvas->leak = result.value();
            leakPath = path;
        }
    }
    QStringList labels;
    if (!bspPath.isEmpty())
        labels << QFileInfo(bspPath).fileName();
    if (!portalPath.isEmpty())
        labels << QString("%1 · %2 个门户")
                      .arg(QFileInfo(portalPath).fileName())
                      .arg(portalData.paths.size());
    if (!leakPath.isEmpty())
        labels << QFileInfo(leakPath).fileName();
    files->setText(labels.join("   "));
    files->setToolTip(QStringList{bspPath, portalPath, leakPath}.join('\n'));
    canvas->update();
    return true;
}
void ViewportLab::updatePortalSelection() {
    const int region = portalRegion->value();
    portalDestination->setEnabled(region >= 0);
    if (region < 0) {
        const QSignalBlocker block(portalDestination);
        portalDestination->setValue(-1);
        canvas->portalPaths = portalData.paths;
        portalSummary->setText(QString("区域编号范围：0–%1").arg(portalData.regionCount - 1));
    } else if (portalDestination->value() >= 0) {
        const auto path = portalData.shortestPortalPath(region, portalDestination->value());
        canvas->portalPaths.clear();
        if (path) {
            for (int portal : path->portals) canvas->portalPaths.append(portalData.paths.at(portal));
            QStringList labels;
            for (int id : path->regions) labels << QString::number(id);
            portalSummary->setText(QString("最少 %1 扇门户 · %2").arg(path->portals.size()).arg(labels.join(" → ")));
        } else {
            portalSummary->setText("无连通路径");
        }
    } else {
        QList<QList<QVector3D>> visible;
        QSet<int> neighbors;
        for (int i : portalData.incidentPortals.at(region)) {
            visible.append(portalData.paths.at(i));
            const int neighbor = portalData.neighborAcross(i, region);
            if (neighbor != region) neighbors.insert(neighbor);
        }
        auto ids = neighbors.values();
        std::sort(ids.begin(), ids.end());
        QStringList labels;
        for (const int id : ids) labels << QString::number(id);
        portalSummary->setText(QString("%1 个门户 · 邻区编号：%2").arg(visible.size())
                               .arg(labels.isEmpty() ? QStringLiteral("无") : labels.join("、")));
        canvas->portalPaths = std::move(visible);
    }
    portalSummary->setCursorPosition(0);
    canvas->update();
}
void ViewportLab::pick(QPoint pixel) {
    const auto stack = pickStack(scene, canvas->view, canvas->size(), pixel);
    const int previous = hits->currentRow();
    const bool same = pixel == hits->property("lastPixel").toPoint() && stack.size() == candidates.size() &&
                      std::equal(stack.begin(), stack.end(), candidates.begin(),
                                 [](auto a, auto b) { return a.key == b.key; });
    hits->setProperty("lastPixel", pixel);
    hits->clear();
    candidates = stack;
    for (const auto& hit : candidates) {
        const auto [id, brush, face] = hit.key;
        hits->addItem(
            QString("#%1 %2 · %3 · %4 u")
                .arg(id)
                .arg(draft.firstValue(id, "classname"),
                     brush < 0 ? QString("点实体") : QString("实体刷 %1 / 面 %2").arg(brush).arg(face))
                .arg(hit.distance, 0, 'f', 1));
    }
    if (!candidates.empty())
        hits->setCurrentRow(same ? (previous + 1) % int(candidates.size()) : 0);
    else
        selectHit(-1);
}
void ViewportLab::selectHit(int row) {
    canvas->selected.reset();
    surface->clear();
    fields->setRowCount(0);
    if (row >= 0 && row < candidates.size()) {
        const auto key = candidates[row].key;
        canvas->selected = key;
        showFields(key[0], -1);
        for (const auto& brush : scene.brushes)
            if (brush.entity == key[0] && brush.index == key[1]) {
                const auto& f = brush.faces[key[2]];
                surface->setText(QString("%1\nU %2  偏移 %3\nV %4  偏移 %5")
                                     .arg(f.texture, xyz(f.u))
                                     .arg(f.shift.x())
                                     .arg(xyz(f.v))
                                     .arg(f.shift.y()));
                break;
            }
    }
    canvas->update();
}
void ViewportLab::showFields(int entity, int row) {
    const auto& pairs = draft.document().entities()[draft.rowOfEntity(entity)].pairs;
    fields->setRowCount(int(pairs.size()));
    for (int i = 0; i < pairs.size(); ++i) {
        fields->setItem(i, 0, new QTableWidgetItem(draft.display(pairs[i].key)));
        fields->setItem(i, 1, new QTableWidgetItem(draft.display(pairs[i].value)));
    }
    if (row >= 0) {
        fields->selectRow(row);
        fields->scrollToItem(fields->item(row, 0));
    }
}
void ViewportLab::locateIssue(int i) {
    if (i < 0 || i >= problems.size())
        return;
    mode->setCurrentIndex(0);
    hits->clear();
    candidates.clear();
    const auto loc = problems[i];
    const int id = draft.entityIdAt(loc.entity);
    showFields(id, loc.row);
    canvas->selected = FaceKey{id, -1, -1};
    for (const auto& point : scene.points)
        if (point.entity == id)
            canvas->view.eye = point.position - canvas->view.forward() * 96;
    for (const auto& b : scene.brushes)
        if (b.entity == id) {
            canvas->view.eye =
                (b.low + b.high) * .5f - canvas->view.forward() * std::max(96.f, (b.high - b.low).length());
            canvas->selected = FaceKey{id, b.index, 0};
            break;
        }
    canvas->update();
}
} // namespace gams::lab
