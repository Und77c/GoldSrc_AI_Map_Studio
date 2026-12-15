#pragma once
#include "core/spr_core/sprite.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <optional>
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QCheckBox;
class QStackedWidget;
namespace gams {
QWidget* createSpriteFilePreview(spr::Sprite sprite, QWidget* parent);
class SpriteCanvas;
class SpriteBrowser final : public QWidget {
  public:
    explicit SpriteBrowser(QWidget* parent = nullptr, const QString& directory = {});
    bool openSprite(const QString& path, const QString& expectedHash = {});

  private:
    void render();
    void stop();
    void advance();
    std::optional<spr::Sprite> sprite;
    SpriteCanvas* canvas;
    QStackedWidget* previews;
    QLabel *meta, *frameInfo, *status;
    QSlider* slider;
    QPushButton* play;
    QSpinBox* fps;
    QCheckBox* raw;
    QTimer timer;
    QElapsedTimer clock;
    double remainder = 0;
};
} // namespace gams
