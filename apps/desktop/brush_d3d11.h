#pragma once
#include "brush_backend.h"

namespace gams {
class BrushD3d11 final : public BrushBackend {
  public:
    BrushD3d11();
    ~BrushD3d11() override;
    bool begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid) override;
    void setWorld(const QMatrix4x4& view, float farClip) override;
    unsigned colorTexture(const QImage& rgba) override;
    unsigned lightTexture(const WalkLightmap& light) override;
    void releaseTexture(unsigned id) override;
    bool render(std::span<const BrushGpuVertex> vertices, std::span<const BrushGpuBatch> batches,
                WalkGpu::BrushPass pass, const ModelGpuFrame&, float modelFarClip,
                QImage& image, QList<float>& depth, QImage* pointIds) override;
    QString deviceName() const override;

  private:
    struct State;
    std::unique_ptr<State> state;
};
}
