#pragma once
#include "editor_render.h"
#include <QWidget>

namespace gams {
class KitPreview final : public QWidget {
  public:
    explicit KitPreview(const BrushScene& scene);
    ~KitPreview() override;
    void reset();
    void select(int id);
    std::function<void(int)> picked;

  private:
    const BrushScene& scene;
    std::unique_ptr<WalkGpu> gpu;
    EditorCamera camera;
    QImage frame, ids;
    QHash<QString,QImage> textures;
    QVector3D center;
    float radius{1}, zoom{1};
    int selected{-1};
    QPoint press, last;
    bool dragging{};
    void invalidate();
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override { invalidate(); }
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
};
}
