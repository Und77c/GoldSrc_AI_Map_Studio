#pragma once
#include "brush_gpu_data.h"
#include "walk_gpu.h"
#include <QMatrix4x4>
#include <span>

namespace gams {
class BrushD3d11 {
  public:
    BrushD3d11();
    ~BrushD3d11();
    bool begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid);
    void setWorld(const QMatrix4x4& view, float farClip);
    unsigned colorTexture(const QImage& rgba);
    unsigned lightTexture(const WalkLightmap& light);
    void releaseTexture(unsigned id);
    bool render(std::span<const BrushGpuVertex> vertices, std::span<const BrushGpuBatch> batches,
                WalkGpu::BrushPass pass, const ModelGpuFrame&, float modelFarClip,
                QImage& image, QList<float>& depth, QImage* pointIds);
    QString deviceName() const;

  private:
    struct State;
    std::unique_ptr<State> state;
};
}
