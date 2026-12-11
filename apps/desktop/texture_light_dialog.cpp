#include "texture_light_dialog.h"
#include "texture_light_file.h"
#include "ui_language.h"
#include "walk_lighting.h"
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <algorithm>
#include <array>
#include <cmath>

namespace gams {
namespace {
void placeBesideView(QDialog& dialog, QWidget* viewport) {
    if (!viewport)
        return;
    const QRect view(viewport->mapToGlobal(QPoint{}), viewport->size());
    const auto screen = viewport->screen()->availableGeometry();
    const auto size = dialog.size();
    auto bounded = [&](int x, int y) {
        return QRect(
            QPoint(std::clamp(x, screen.left(), std::max(screen.left(), screen.right() - size.width() - 8)),
                   std::clamp(y, screen.top() + 32,
                              std::max(screen.top() + 32, screen.bottom() - size.height() - 8))),
            size);
    };
    const QRect choices[]{
        bounded(view.right() + 12, view.top()), bounded(view.left() - size.width() - 12, view.top()),
        bounded(view.left(), view.bottom() + 32), bounded(view.left(), view.top() - size.height() - 12)};
    auto overlap = [&](const QRect& r) {
        auto s = r.intersected(view);
        return s.width() * s.height();
    };
    const auto best = std::min_element(std::begin(choices), std::end(choices),
                                       [&](const QRect& a, const QRect& b) { return overlap(a) < overlap(b); });
    dialog.move(best->topLeft());
}
} // namespace
bool editTextureLightDialog(QWidget* parent, const QString& path, QStringList textures, const QString& selected,
                            QWidget* viewport,
                            const std::function<void(const QHash<QString, QVector3D>&, int)>& preview) {
    const auto file = TextureLightFile::open(path);
    if (!file) {
        QMessageBox::warning(parent, uiText("纹理发光（RAD）"), path + '\n' + file.error().message);
        return false;
    }
    textures.append(file.value().entries().keys());
    if (!selected.isEmpty())
        textures << selected;
    for (auto& name : textures)
        name = name.toUpper();
    textures.removeDuplicates();
    textures.sort();
    QDialog dialog(parent);
    dialog.setObjectName("textureLightDialog");
    dialog.setWindowTitle(uiText("纹理发光（RAD）"));
    QFormLayout form(&dialog);
    QComboBox texture;
    texture.setObjectName("radTexture");
    texture.addItems(textures);
    if (!selected.isEmpty())
        texture.setCurrentText(selected.toUpper());
    form.addRow(uiText("纹理"), &texture);
    QPushButton swatch;
    swatch.setObjectName("radColor");
    form.addRow(uiText("发光颜色"), &swatch);
    QColor color;
    QMap<QString, TextureLight> changes;
    auto setColor = [&](QColor value) {
        color = value;
        QPixmap chip(32, 16);
        chip.fill(color);
        swatch.setIcon(QIcon(chip));
        swatch.setText(color.name().toUpper());
    };
    QDoubleSpinBox brightness;
    brightness.setObjectName("radBrightness");
    brightness.setDecimals(4);
    brightness.setSingleStep(100);
    QSlider slider(Qt::Horizontal);
    slider.setObjectName("radBrightnessSlider");
    slider.setRange(0, 1000);
    auto* level = new QHBoxLayout;
    level->addWidget(&slider, 1);
    level->addWidget(&brightness);
    form.addRow(uiText("亮度"), level);
    QSpinBox bounces;
    bounces.setObjectName("radPreviewBounces");
    bounces.setRange(0, WalkLighting::maxPreviewBounces);
    bounces.setValue(file.value().bounces().value_or(1));
    bounces.setKeyboardTracking(false);
    bounces.setToolTip(uiText("0 次只看直射光，1 次适合快速调色。保存后，F9 光照编译会使用这里的次数。"));
    form.addRow(uiText("反射次数（预览和 F9）"), &bounces);
    auto syncSlider = [&] {
        const QSignalBlocker block(slider);
        slider.setValue(
            qRound(slider.maximum() * std::log1p(brightness.value()) / std::log1p(brightness.maximum())));
    };
    QObject::connect(&slider, &QSlider::valueChanged, &dialog, [&](int value) {
        brightness.setValue(
            std::round(std::expm1(std::log1p(brightness.maximum()) * value / slider.maximum())));
    });
    QHash<QString, QVector3D> saved;
    for (const auto& [name, light] : file.value().entries().asKeyValueRange())
        saved.insert(name, light.previewIntensity());
    QTimer redraw;
    redraw.setSingleShot(true);
    redraw.setInterval(32);
    auto publish = [&] {
        if (!preview)
            return;
        auto values = saved;
        for (const auto& [name, light] : changes.asKeyValueRange())
            values.insert(name, light.previewIntensity());
        // The displayed default is what Save will write for a new, otherwise untouched entry.
        if (!texture.currentText().isEmpty() && changes.isEmpty() && !saved.contains(texture.currentText()))
            values.insert(texture.currentText(), TextureLight{color, brightness.value()}.previewIntensity());
        preview(values, bounces.value());
    };
    QObject::connect(&redraw, &QTimer::timeout, &dialog, publish);
    auto schedule = [&] {
        if (preview && !redraw.isActive())
            redraw.start();
    };
    auto remember = [&] {
        changes[texture.currentText()] = {color, brightness.value()};
        schedule();
    };
    QObject::connect(&bounces, &QSpinBox::valueChanged, &dialog, schedule);
    QObject::connect(&brightness, &QDoubleSpinBox::valueChanged, &dialog, [&] {
        syncSlider();
        remember();
    });
    QObject::connect(&swatch, &QPushButton::clicked, &dialog, [&] {
        const auto before = changes;
        const auto original = color;
        QColorDialog picker(color, &dialog);
        picker.setWindowTitle(uiText("发光颜色"));
        picker.setOption(QColorDialog::DontUseNativeDialog);
        QObject::connect(&picker, &QColorDialog::currentColorChanged, &dialog, [&](const QColor& chosen) {
            setColor(chosen);
            remember();
        });
        picker.adjustSize();
        placeBesideView(picker, viewport);
        if (picker.exec() == QDialog::Accepted) {
            setColor(picker.currentColor());
            remember();
        } else {
            changes = before;
            setColor(original);
            schedule();
        }
    });
    QLabel scope(uiText("使用这张纹理的所有表面都会发光。亮度设为 0 可关闭发光。"));
    scope.setWordWrap(true);
    form.addRow(&scope);
    QLabel location(QDir::toNativeSeparators(path));
    location.setTextFormat(Qt::PlainText);
    location.setTextInteractionFlags(Qt::TextSelectableByMouse);
    location.setWordWrap(true);
    form.addRow(uiText("RAD 文件"), &location);
    QLabel error;
    error.setTextFormat(Qt::PlainText);
    error.setWordWrap(true);
    form.addRow(&error);
    error.hide();
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto* save = buttons.button(QDialogButtonBox::Save);
    save->setText(uiText("保存"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    form.addRow(&buttons);
    auto load = [&] {
        const auto light =
            changes.value(texture.currentText(), file.value().entries().value(texture.currentText()));
        setColor(light.color);
        const QSignalBlocker blocker(brightness);
        brightness.setRange(0., std::max(1000000., light.brightness));
        brightness.setValue(light.brightness);
        syncSlider();
        schedule();
        const bool hasTexture = texture.currentIndex() >= 0;
        for (QWidget* control : std::array<QWidget*, 4>{&swatch, &brightness, &slider, save})
            control->setEnabled(hasTexture);
        error.hide();
    };
    QObject::connect(&texture, &QComboBox::currentIndexChanged, &dialog, load);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (changes.isEmpty() && !file.value().entries().contains(texture.currentText()))
            remember();
        const auto result = file.value().save(changes, bounces.value());
        if (result)
            dialog.accept();
        else {
            error.setText(result.error().message);
            error.show();
        }
    });
    load();
    dialog.resize(440, dialog.sizeHint().height());
    placeBesideView(dialog, viewport);
    redraw.stop();
    publish();
    return dialog.exec() == QDialog::Accepted;
}
} // namespace gams
