#pragma once
#include "brush_scene.h"
#include <QAction>
#include <functional>

class QLabel;
class QPainter;

namespace gams {
class MapModels;
struct ObjectDistance {
    QVector3D from, to;
};
struct DistanceBox {
    QVector3D low, high;
};
using DistanceKey = QPair<int, int>;
using DistanceBoxes = QHash<int, DistanceBox>;
std::optional<ObjectDistance> measureObjects(const BrushScene& scene, DistanceKey a, DistanceKey b,
                                             const DistanceBoxes& boxes = {});
using DistanceProjection = std::function<std::optional<QPointF>(QVector3D)>;

class DistanceTool final : public QAction {
  public:
    explicit DistanceTool(QWidget* parent);
    QLabel* readout;
    void begin(const BrushScene& scene, const BrushKeys& selection, const FgdCatalog&, const MapModels&);
    const DistanceBoxes& pointBoxes() const { return boxes; }
    void pick(const BrushScene& scene, DistanceKey key, std::optional<QVector3D> snapped = {});
    std::optional<QVector3D> snap(const BrushScene&, DistanceKey, QPointF pixel, const DistanceProjection&,
                                  const std::function<float(QVector3D)>& depth, const QVector3D* eye) const;
    void draw(QPainter& painter, const DistanceProjection& project) const;
    void updateText();

  private:
    std::optional<DistanceKey> first;
    DistanceBoxes boxes;
    QList<QPair<QVector3D, QVector3D>> outline;
    bool pinned{};
    std::optional<QVector3D> anchor;
    std::optional<ObjectDistance> result;
    QString lengthText;
};
} // namespace gams
