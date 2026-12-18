#pragma once

#include "map_models.h"
#include "view_bvh.h"
#include <cmath>
#include <map>
#include <tuple>

namespace gams {
// Scoped to one click. Instances of the same mesh, sequence and body share
// the local pose, but each has its own world transform.
class ModelPickRay {
    struct PoseBox { QVector3D center, half; };
    std::map<std::tuple<const mdl::Model*, int, int>, PoseBox> boxes;
    QVector3D eye, ray;
    double seconds;
    float wireTolerance;

  public:
    ModelPickRay(QVector3D eye, QVector3D ray, double seconds, float wireTolerance = 0)
        : eye(eye), ray(ray), seconds(seconds), wireTolerance(wireTolerance) {}

    bool intersects(const MapModel& model, float nearest) {
        auto [it, inserted] = boxes.try_emplace({model.mesh.get(), model.sequence, model.body});
        if (inserted) {
            const auto bounds = model.localPoseBounds(seconds);
            it->second = {.5f*(bounds.min+bounds.max), .5f*(bounds.max-bounds.min)};
        }
        const auto& box = it->second;
        const auto center = model.transform.map(box.center);
        QVector3D extent;
        for (int i=0; i<3; ++i)
            for (int j=0; j<3; ++j) extent[i] += std::abs(model.transform(i,j))*box.half[j];
        if (wireTolerance > 0) {
            // hitDistance also accepts edges within depth * wireTolerance.
            // Use the farthest projection of this box onto the unnormalised
            // ray, capped by the current hit, so a grazing edge survives.
            QVector3D far = center-eye;
            for (int i=0; i<3; ++i) far[i] += ray[i]<0 ? -extent[i] : extent[i];
            const float depth = QVector3D::dotProduct(far,ray)/ray.lengthSquared();
            const float pad = std::clamp(depth,0.f,nearest)*wireTolerance;
            extent += QVector3D(pad,pad,pad);
        }
        return ViewBounds{center-extent,center+extent}.ray(eye,ray,nearest);
    }
};
} // namespace gams
