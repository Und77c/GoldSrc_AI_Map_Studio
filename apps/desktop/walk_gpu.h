#pragma once
#include "brush_scene.h"
#include "view_renderer.h"
#include <QImage>
#include <memory>

namespace gams {
struct WalkLightmap;
struct MapModel;
struct EditorCamera;
enum class RenderStyle;
struct WalkViewVertex {
    QVector3D view;
    QPointF uv, plane;
};

// Opaque brushes and models share depth. The editor composites translucent surfaces afterwards.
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
    void model(const MapModel&, const EditorCamera&, const QMatrix4x4& view, RenderStyle, int entity, bool selected);
    bool resolve(QImage& image, QList<float>& depth, QImage* pointIds = nullptr);
    QString device() const;

  private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace gams
