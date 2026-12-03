#pragma once
#include "brush_scene.h"
#include "view_renderer.h"
#include <QImage>
#include <memory>

namespace gams {
struct WalkLightmap;
struct EditorCamera;
enum class RenderStyle;
struct WalkViewVertex {
    QVector3D view;
    QPointF uv, plane;
};

// Draw the opaque brush pass. The editor composites models, sprites and glass against its depth.
class WalkGpu {
  public:
    explicit WalkGpu(BrushApi api = BrushApi::OpenGL);
    ~WalkGpu();
    bool begin(QSize size, float focalRatio, bool filter, bool masked, int gridStep = 0, bool uvGrid = false);
    enum class BrushPass { Stream, Upload, Reuse };
    BrushPass prepareStaticBrushes(const BrushScene&, const EditorCamera&, const QHash<QString, QImage>&,
                                   RenderStyle, int hiddenGroups);
    qsizetype staticBufferBytes() const;
    const QList<qsizetype>& compositedBrushes() const;
    void face(const QList<WalkViewVertex>& polygon, FaceKey key, const QImage* texture, QRgb flat, float shade,
              const WalkLightmap* lighting, bool selected);
    bool resolve(QImage& image, QList<float>& depth);
    QString device() const;

  private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace gams
