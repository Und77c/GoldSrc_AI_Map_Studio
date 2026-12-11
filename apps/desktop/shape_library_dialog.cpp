#include "shape_library_dialog.h"
#include "editor_render.h"
#include "ui_language.h"
#include <QCache>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <memory>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace gams {
namespace {
QImage thumbnail(const BrushClipboard& shape, std::stop_token stop) {
    BrushScene scene;
    shape.appendPreview(scene);
    const auto center = shape.center();
    float radius = 1;
    for (const auto& brush : scene.brushes) {
        if (stop.stop_requested()) return {};
        for (const auto& face : brush.faces)
            for (auto vertex : face.vertices)
                radius = std::max(radius, (vertex - center).length());
    }
    EditorCamera camera;
    camera.yaw = 65;
    camera.pitch = -26;
    camera.eye = center - camera.forward() * (2.05f * radius + 1.f);
    return renderShapeThumbnail(scene, camera, {224, 192}, stop);
}

struct PreviewRequest {
    QString category, name;
    int preset;
    std::optional<BrushClipboard> terrainTemplate;
    quint32 seed{};
};
struct ShapePreview {
    BrushClipboard shape;
    QImage image;
    bool canVary{};
};
using PreviewCache = QCache<QByteArray, ShapePreview>;

Result<ShapePreview> preparePreview(const ShapeLibrary& library, const PreviewRequest& request,
                                    PreviewCache& cache, std::stop_token stop) {
    const Error cancelled{"shape.cancelled", {}, {}};
    if (stop.stop_requested()) return cancelled;
    if (request.terrainTemplate) {
        auto variant = request.terrainTemplate->terrainVariation(request.seed, stop);
        if (!variant) return variant.error();
        return ShapePreview{variant.value(), thumbnail(variant.value(), stop), true};
    }
    QByteArray bytes, key;
    if (request.preset >= 0) {
        key = QByteArray::number(request.preset);
    } else {
        auto entry = library.readEntry(request.name, request.category);
        if (!entry) return entry.error();
        bytes = entry.value();
        key = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    }
    if (stop.stop_requested()) return cancelled;
    if (const auto* cached = cache.object(key)) return *cached;
    auto shape = request.preset >= 0 ? ShapeLibrary::terrain(request.preset) : BrushClipboard::read(bytes, stop);
    if (!shape) return shape.error();
    if (stop.stop_requested()) return cancelled;
    ShapePreview result{shape.value(), thumbnail(shape.value(), stop),
                        request.preset < 0 && shape.value().canVaryTerrain()};
    if (stop.stop_requested()) return cancelled;
    // Charge serialized geometry and thumbnail pixels as in the original dialog cache.
    const auto cost = result.shape.bytes().size() + result.image.sizeInBytes();
    if (cost <= cache.maxCost()) cache.insert(key, new ShapePreview(result), cost);
    return result;
}
} // namespace

std::optional<BrushClipboard> chooseLibraryShape(QWidget* parent, const ShapeLibrary& library,
                                                 const std::function<Result<bool>(QString, QString)>& saveSelection) {
    QDialog dialog(parent);
    dialog.setWindowTitle(uiText("对象库"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* row = new QHBoxLayout;
    layout->addLayout(row);
    auto* column = new QVBoxLayout;
    row->addLayout(column, 1);
    QComboBox category;
    category.setObjectName("browseShapeCategory");
    auto* filter = new QFormLayout;
    filter->addRow(uiText("分类"), &category);
    column->addLayout(filter);
    auto populate = [&](QComboBox& combo) {
        combo.clear();
        for (const auto& entry : library.categories()) combo.addItem(entry.label, entry.id);
    };
    populate(category);
    QListWidget shapes;
    column->addWidget(&shapes);
    QLabel preview, status;
    preview.setObjectName("shapePreview");
    preview.setFixedSize(224, 192);
    preview.setAlignment(Qt::AlignCenter);
    row->addWidget(&preview);
    status.setObjectName("shapePreviewStatus");
    status.setTextFormat(Qt::PlainText);
    status.setWordWrap(true);
    layout->addWidget(&status);
    QDialogButtonBox buttons(QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    auto* reroll = buttons.addButton(uiText("换个造型"), QDialogButtonBox::ActionRole);
    reroll->setObjectName("rerollLibraryShape");
    reroll->hide();
    auto* save = buttons.addButton(uiText("保存当前选区…"), QDialogButtonBox::ActionRole);
    save->setObjectName("saveLibrarySelection");
    save->setEnabled(bool(saveSelection));
    save->setToolTip(uiText("先在地图中选中组成该形态的固体。"));
    auto* place = buttons.addButton(uiText("放置形态"), QDialogButtonBox::AcceptRole);
    place->setObjectName("placeLibraryShape");
    place->setDefault(true);
    layout->addWidget(&buttons);
    std::optional<BrushClipboard> selected;
    std::optional<BrushClipboard> terrainTemplate;
    quint32 seed = QRandomGenerator::global()->generate();
    // Only the active worker accesses this dialog's cache. Its inputs outlive a closed dialog.
    auto cache = std::make_shared<PreviewCache>(2 * 1024 * 1024);
    QFutureWatcher<Result<ShapePreview>> watcher;
    std::stop_source active;
    bool running = false, placeWhenReady = false;
    std::optional<PreviewRequest> pending;
    QObject connections;
    auto startPending = [&] {
        if (running || !pending) return;
        active = std::stop_source{};
        running = true;
        watcher.setFuture(QtConcurrent::run([library, request = *pending, cache, stop = active.get_token()] {
            return preparePreview(library, request, *cache, stop);
        }));
        pending.reset();
    };
    QObject::connect(&watcher, &QFutureWatcherBase::finished, &connections, [&] {
        running = false;
        if (active.stop_requested()) {
            startPending();
            return;
        }
        const auto result = watcher.result();
        if (!result) {
            status.setText(result.error().message);
            // A failed reroll leaves the last valid preview available.
            place->setEnabled(selected.has_value());
            reroll->setEnabled(terrainTemplate.has_value());
            placeWhenReady = false;
            return;
        }
        selected = result.value().shape;
        if (result.value().canVary && !terrainTemplate) terrainTemplate = selected;
        reroll->setVisible(terrainTemplate.has_value());
        reroll->setEnabled(terrainTemplate.has_value());
        preview.setPixmap(QPixmap::fromImage(result.value().image));
        status.setText(uiText("%1 块固体").arg(selected->previewKeys().size()));
        place->setEnabled(true);
        if (placeWhenReady) dialog.accept();
    });
    auto refresh = [&] {
        active.request_stop();
        pending.reset();
        placeWhenReady = false;
        selected.reset();
        terrainTemplate.reset();
        reroll->hide();
        preview.clear();
        place->setEnabled(false);
        auto* item = shapes.currentItem();
        if (!item) {
            status.setText(uiText("此分类还没有形态。"));
            return;
        }
        status.setText(uiText("正在载入预览…"));
        const auto preset = item->data(Qt::UserRole);
        pending = PreviewRequest{category.currentData().toString(), item->text(), preset.isValid() ? preset.toInt() : -1};
        startPending();
    };
    QObject::connect(reroll, &QPushButton::clicked, &dialog, [&] {
        if (!terrainTemplate || running) return;
        reroll->setEnabled(false);
        place->setEnabled(false);
        status.setText(uiText("正在载入预览…"));
        pending = PreviewRequest{{}, {}, -1, terrainTemplate, ++seed};
        startPending();
    });
    auto listCategory = [&](const QString& selectName = {}) {
        {
            const QSignalBlocker block(shapes);
            shapes.clear();
            const auto id = category.currentData().toString();
            if (id == "terrain") {
                const auto names = ShapeLibrary::terrainNames();
                for (int i = 0; i < names.size(); ++i) {
                    auto* item = new QListWidgetItem(uiText("%1（内置）").arg(names[i]), &shapes);
                    item->setData(Qt::UserRole, i);
                }
            }
            int initialRow = 0;
            for (const auto& name : library.savedNames(id)) {
                if (name == selectName) initialRow = shapes.count();
                shapes.addItem(name);
            }
            shapes.setCurrentRow(initialRow);
        }
        refresh();
    };
    QObject::connect(&category, &QComboBox::currentIndexChanged, &connections, [&] { listCategory(); });
    QObject::connect(&shapes, &QListWidget::currentRowChanged, &connections, refresh);
    QObject::connect(&shapes, &QListWidget::itemDoubleClicked, &connections, [&] {
        if (place->isEnabled()) dialog.accept();
        else placeWhenReady = running;
    });
    QObject::connect(save, &QPushButton::clicked, &dialog, [&] {
        placeWhenReady = false;
        QDialog form(&dialog);
        form.setWindowTitle(uiText("保存当前选区…"));
        auto* fields = new QFormLayout(&form);
        QLineEdit name;
        name.setObjectName("shapeName");
        QComboBox destination;
        destination.setObjectName("saveShapeCategory");
        destination.setEditable(true);
        destination.setInsertPolicy(QComboBox::NoInsert);
        populate(destination);
        destination.setCurrentIndex(destination.findData(category.currentData()));
        fields->addRow(uiText("形态名称"), &name);
        fields->addRow(uiText("分类"), &destination);
        fields->addRow(new QLabel(uiText("选择已有分类，或输入新分类名称。")));
        QLabel error;
        error.setTextFormat(Qt::PlainText);
        error.setWordWrap(true);
        fields->addRow(&error);
        error.hide();
        QDialogButtonBox actions(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        actions.button(QDialogButtonBox::Save)->setText(uiText("保存"));
        actions.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
        fields->addRow(&actions);
        QString savedCategory;
        QObject::connect(&actions, &QDialogButtonBox::rejected, &form, &QDialog::reject);
        QObject::connect(&actions, &QDialogButtonBox::accepted, &form, [&] {
            const auto label = destination.currentText().trimmed();
            int index = destination.currentIndex();
            if (index < 0 || destination.itemText(index) != label)
                index = destination.findText(label, Qt::MatchFixedString);
            savedCategory = index < 0 ? "user-" + label : destination.itemData(index).toString();
            const auto result = saveSelection(name.text().trimmed(), savedCategory);
            if (result) form.accept();
            else {
                error.setText(result.error().message);
                error.show();
            }
        });
        if (form.exec() != QDialog::Accepted) return;
        const QSignalBlocker block(category);
        populate(category);
        category.setCurrentIndex(category.findData(savedCategory, Qt::UserRole, Qt::MatchFixedString));
        listCategory(name.text().trimmed());
    });
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    listCategory();
    const auto outcome = dialog.exec();
    active.request_stop();
    return outcome == QDialog::Accepted ? selected : std::nullopt;
}
} // namespace gams
