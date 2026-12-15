#include "ui_language.h"
#include "sprite_browser.h"
#include "model_browser.h"
#include "visual_preview.h"
#include "user_preferences.h"
#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>
namespace gams {
class SpriteCanvas final : public QWidget {
  public:
    using QWidget::QWidget;
    QImage image;
    QRect extent, frame;
    QList<QRgb> colors;
    bool additive = false;

    void setFrame(const spr::Sprite& sprite, int index, bool raw = false) {
        const auto& f = sprite.frames[index];
        image = sprite.image(index, raw);
        extent = sprite.extent;
        frame = QRect(f.origin.x(), -f.origin.y(), f.size.width(), f.size.height());
        additive = !raw && sprite.format == 1;
        update();
    }

  protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        QRect area = colors.isEmpty() ? rect() : rect().adjusted(0, 0, 0, -42);
        p.fillRect(rect(), QColor(38, 41, 46));
        if (image.isNull() || area.isEmpty())
            return;
        QPixmap tile(24, 24);
        tile.fill(QColor(78, 83, 89));
        {
            QPainter t(&tile);
            t.fillRect(0, 0, 12, 12, QColor(96, 101, 106));
            t.fillRect(12, 12, 12, 12, QColor(96, 101, 106));
        }
        double scale = std::min(double(area.width()) / extent.width(), double(area.height()) / extent.height());
        QSizeF size(extent.width() * scale, extent.height() * scale);
        QRectF box(QPointF(area.center()) - QPointF(size.width() / 2, size.height() / 2), size);
        p.fillRect(box, QBrush(tile));
        QPointF origin = box.topLeft() - QPointF(extent.topLeft()) * scale;
        if (additive)
            p.setCompositionMode(QPainter::CompositionMode_Plus);
        p.drawImage(QRectF(origin + QPointF(frame.topLeft()) * scale, QSizeF(frame.size()) * scale), image);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        for (int i = 0; i < colors.size(); ++i) {
            int x = i % 64, y = i / 64;
            p.fillRect(
                QRect(x * width() / 64, height() - 40 + y * 10, (x + 1) * width() / 64 - x * width() / 64, 10),
                QColor::fromRgb(colors[i]));
        }
    }
};
QWidget* createSpriteFilePreview(spr::Sprite sprite, QWidget* parent) {
    auto* canvas = new SpriteCanvas(parent);
    canvas->setObjectName("sprCanvas");
    canvas->setFrame(sprite, 0);
    if (sprite.frames.size() > 1) {
        auto* timer = new QTimer(canvas);
        auto duration = [](const spr::Frame& frame) {
            const double ms = frame.member < 0 ? 100. : frame.seconds * 1000.;
            return int(std::clamp(std::round(ms), 1., double(std::numeric_limits<int>::max())));
        };
        timer->start(duration(sprite.frames.first()));
        QObject::connect(timer, &QTimer::timeout, canvas, [canvas, timer, sprite = std::move(sprite), duration, index = 0]() mutable {
            index = (index + 1) % int(sprite.frames.size());
            canvas->setFrame(sprite, index);
            timer->setInterval(duration(sprite.frames[index]));
        });
    }
    return canvas;
}

SpriteBrowser::SpriteBrowser(QWidget* parent, const QString& directory) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    auto* bar = new QHBoxLayout;
    layout->addLayout(bar);
    auto* open = new QPushButton(uiText("打开 SPR…"));
    bar->addWidget(open);
    meta = new QLabel(uiText("请打开 GoldSrc 精灵"));
    meta->setTextFormat(Qt::PlainText);
    meta->setWordWrap(true);
    raw = new QCheckBox(uiText("使用原始调色板"));
    bar->addWidget(raw);
    bar->addStretch();
    layout->addWidget(meta);
    canvas = new SpriteCanvas;
    canvas->setObjectName("sprCanvas");
    canvas->setMinimumSize(240, 180);
    previews = new QStackedWidget;
    previews->addWidget(canvas);
    layout->addWidget(previews, 1);
    auto* row = new QHBoxLayout;
    layout->addLayout(row);
    play = new QPushButton(uiText("播放"));
    play->setObjectName("sprPlay");
    row->addWidget(play);
    slider = new QSlider(Qt::Horizontal);
    slider->setObjectName("sprFrame");
    slider->setAccessibleName(uiText("动画帧"));
    row->addWidget(slider, 1);
    fps = new QSpinBox;
    fps->setRange(1, 120);
    fps->setValue(10);
    fps->setSuffix(uiText(" 帧/秒"));
    fps->setAccessibleName(uiText("单帧播放速度"));
    fps->setToolTip(uiText("设置单帧的播放速度。帧组使用文件指定的时长。"));
    raw->setObjectName("sprPalette");
    fps->setObjectName("sprFps");
    userPreferences::remember(*raw, "browser/sprite/originalPalette");
    userPreferences::rememberNumber(*fps, "browser/sprite/fps");
    row->addWidget(fps);
    frameInfo = new QLabel;
    frameInfo->setObjectName("sprFrameInfo");
    frameInfo->setWordWrap(true);
    layout->addWidget(frameInfo);
    status = new QLabel;
    status->setObjectName("sprStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    play->setEnabled(false);
    slider->setEnabled(false);
    connect(open, &QPushButton::clicked, this, [this, directory] {
        auto path = QFileDialog::getOpenFileName(this, uiText("打开精灵"), directory, uiText("GoldSrc 精灵 (*.spr)"));
        if (!path.isEmpty())
            openSprite(path);
    });
    connect(slider, &QSlider::valueChanged, this, [this] {
        remainder = 0;
        clock.restart();
        render();
    });
    connect(raw, &QCheckBox::toggled, this, [this] { render(); });
    connect(play, &QPushButton::clicked, this, [this] {
        if (timer.isActive())
            stop();
        else {
            remainder = 0;
            clock.start();
            timer.start(15);
            play->setText(uiText("暂停"));
        }
    });
    connect(&timer, &QTimer::timeout, this, [this] { advance(); });
}
void SpriteBrowser::stop() {
    timer.stop();
    play->setText(uiText("播放"));
}
bool SpriteBrowser::openSprite(const QString& path, const QString& expectedHash) {
    auto result = loadVisualPreview(path);
    if (auto* error = std::get_if<Error>(&result)) {
        status->setText(QFileInfo(path).fileName() + " · " + error->message);
        return false;
    }
    auto* model = std::get_if<mdl::Model>(&result);
    const auto hash = model ? model->sha256 : std::get<spr::Sprite>(result).sha256;
    if (!expectedHash.isEmpty() && hash != expectedHash) {
        status->setText(uiText("SPR 文件已改动，请刷新资源索引。"));
        return false;
    }
    stop();
    if (previews->currentWidget() != canvas)
        delete previews->currentWidget();
    meta->setToolTip(path + "\nSHA256 " + hash);
    status->setText(visualPreviewWarning(result, path));
    raw->setEnabled(!model);
    fps->setEnabled(!model);
    if (model) {
        sprite.reset();
        canvas->image = {};
        canvas->colors.clear();
        play->setEnabled(false);
        slider->setEnabled(false);
        slider->setRange(0, 0);
        frameInfo->clear();
        meta->setText(QFileInfo(path).fileName() + " · MDL v10 · " +
                      QFileInfo(QDir::fromNativeSeparators(model->name)).fileName());
        previews->setCurrentIndex(previews->addWidget(createModelFilePreview(std::move(*model), previews)));
        return true;
    }
    sprite = std::move(std::get<spr::Sprite>(result));
    previews->setCurrentWidget(canvas);
    const QStringList formats{uiText("普通"), uiText("叠加"), uiText("索引透明"), uiText("透明度测试")};
    const QStringList axes{uiText("视平面平行且竖直"), uiText("朝向镜头且竖直"), uiText("视平面平行"), uiText("固定朝向"),
                                  uiText("视平面平行并可旋转")};
    meta->setText(uiText("%1 · %2 · %3 · %4 × %5 · %6 色")
                      .arg(QFileInfo(path).fileName(), formats[sprite->format], axes[sprite->orientation])
                      .arg(sprite->maximum.width())
                      .arg(sprite->maximum.height())
                      .arg(sprite->palette.size()));
    slider->setRange(0, int(sprite->frames.size() - 1));
    slider->setValue(0);
    play->setEnabled(sprite->frames.size() > 1);
    slider->setEnabled(sprite->frames.size() > 1);
    render();
    return true;
}
void SpriteBrowser::render() {
    if (!sprite)
        return;
    int i = slider->value();
    const auto& f = sprite->frames[i];
    canvas->colors = sprite->palette;
    canvas->setFrame(*sprite, i, raw->isChecked());
    frameInfo->setText(uiText("第 %1/%2 帧 · 槽位 %3/%4 · %5 · %6 × %7 · 原点 (%8, %9)")
                           .arg(i + 1)
                           .arg(sprite->frames.size())
                           .arg(f.group + 1)
                           .arg(sprite->groups)
                           .arg(f.member < 0
                                    ? uiText("单帧")
                                    : uiText("组内第 %1 帧 · %2 毫秒").arg(f.member + 1).arg(f.seconds * 1000))
                           .arg(f.size.width())
                           .arg(f.size.height())
                           .arg(f.origin.x())
                           .arg(f.origin.y()));
}
void SpriteBrowser::advance() {
    if (!isVisible()) {
        stop();
        return;
    }
    remainder += clock.restart() / 1000.;
    int i = slider->value();
    auto duration = [&](int n) {
        return sprite->frames[n].member < 0 ? 1. / fps->value() : sprite->frames[n].seconds;
    };
    double cycle = 0;
    for (int n = 0; n < sprite->frames.size(); ++n)
        cycle += duration(n);
    remainder = std::fmod(remainder, cycle);
    while (remainder >= duration(i)) {
        remainder -= duration(i);
        i = (i + 1) % sprite->frames.size();
    }
    if (i != slider->value()) {
        QSignalBlocker block(slider);
        slider->setValue(i);
        render();
    }
}
} // namespace gams
