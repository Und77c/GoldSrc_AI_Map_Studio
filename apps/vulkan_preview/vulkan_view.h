#pragma once
#include "mesh.h"
#include <QElapsedTimer>
#include <QVulkanWindow>
#include <functional>

namespace gams::vulkan {
class GeometryRenderer;

struct Benchmark {
    int intervals{};
    double fps{}, p95Ms{};
    QSize pixels;
};

class VulkanView final : public QVulkanWindow {
  public:
    QVulkanWindowRenderer* createRenderer() override;
    void setMesh(MeshPtr mesh);
    void resetCamera();
    void benchmark();
    void cancelBenchmark();

    QString gpuName, failure;
    bool drewMesh{};
    std::function<void(const Benchmark&)> benchmarkFinished;

  protected:
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

  private:
    friend class GeometryRenderer;
    QMatrix4x4 viewProjection(QSize extent);
    QVector3D eyeOffset() const;
    void frameRecorded();
    MeshPtr mesh_;
    QVector3D target_;
    float radius_{100}, distance_{300}, yaw_{-118}, pitch_{32};
    QPointF previousMouse_;
    QElapsedTimer timer_;
    qint64 lastFrameNs_{};
    QList<double> intervals_;
    QSize benchmarkPixels_;
};
} // namespace gams::vulkan
