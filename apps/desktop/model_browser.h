#pragma once
#include "core/mdl_core/model.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>
#include <optional>
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QPlainTextEdit;
namespace gams {
class ModelViewport;
class ModelBrowser : public QWidget {
  public:
    explicit ModelBrowser(QWidget* parent = nullptr);
    bool openModel(const QString& path,const QString& expectedHash={});

  private:
    void selectSequence();
    void selectPart();
    void updateTexture();
    void updateFrame(float frame);
    std::optional<mdl::Model> model;
    ModelViewport* view;
    QLabel *fileLabel, *status, *texturePreview, *frameLabel;
    QPlainTextEdit* info;
    QComboBox *siblings, *sequence, *blend, *skin, *body, *variant, *texture;
    QPushButton* play;
    QSlider* slider;
    QTimer timer;
    QElapsedTimer elapsed;
    float frame = 0;
};
} // namespace gams
