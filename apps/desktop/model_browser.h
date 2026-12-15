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
QWidget* createModelFilePreview(mdl::Model snapshot, QWidget* parent);
class ModelViewport;
class ModelBrowser : public QWidget {
  public:
    explicit ModelBrowser(QWidget* parent = nullptr, const QString& directory = {});
    bool openModel(const QString& path,const QString& expectedHash={});

  private:
    void selectSequence();
    void selectPart();
    void updateTexture();
    void updateFrame(float frame);
    const mdl::Model* model = nullptr;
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
