#pragma once
#include "brush_scene.h"
#include "view_bvh.h"

namespace gams {
// The pointer ray and the centre of the sampled pixel can differ. Share the
// tree, but query each ray separately and keep document order for depth ties.
class BrushPickIndex {
    QList<SceneBrush> source;
    ViewBvh tree;
    bool bounded{};
  public:
    bool matches(const QList<SceneBrush>& brushes) const { return source.isSharedWith(brushes); }
    void discardIfStale(const QList<SceneBrush>& brushes) {
        if (!source.isEmpty() && !matches(brushes)) *this = {};
    }
    void prepare(const QList<SceneBrush>& brushes) {
        if (matches(brushes)) return;
        source = brushes;
        bounded = true;
        tree.build(int(brushes.size()),[&](int i) {
            const auto& b = brushes.at(i);
            if (b.low == b.high) bounded = false;
            return ViewBounds{b.low,b.high};
        });
    }
    // The pixel path always visits brushes without usable bounds.
    bool canSample(const QList<SceneBrush>& brushes) const { return bounded && matches(brushes); }
    void query(QVector3D eye, QVector3D ray, float end, std::vector<int>& rows) const {
        rows.clear();
        tree.query([&](const auto& box) { return box.ray(eye,ray,end); },
                   [&](int i) { rows.push_back(i); });
        std::sort(rows.begin(),rows.end());
    }
};
} // namespace gams
