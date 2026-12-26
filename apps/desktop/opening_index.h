#pragma once
#include "brush_scene.h"
#include "view_bvh.h"
#include <limits>

namespace gams {
// A short-lived index for the immutable opening snapshot. Building a full
// second picking tree would delay the first frame. Groups need just one pass.
class OpeningIndex {
    static constexpr int groupSize=64;
    static constexpr size_t limit=2048;
    std::vector<ViewBounds> groups;
    using Entry=std::pair<float,int>;
  public:
    explicit OpeningIndex(const QList<SceneBrush>& brushes)
        : groups((brushes.size()+groupSize-1)/groupSize) {
        QtConcurrent::blockingMap(groups,[&](ViewBounds& bounds) {
            const int start=int(&bounds-groups.data())*groupSize;
            const int end=std::min(start+groupSize,int(brushes.size()));
            const auto& first=brushes.at(start);
            bounds={first.low,first.high};
            for (int i=start+1;i<end;++i) {
                const auto& b=brushes.at(i);
                bounds.include({b.low,b.high});
            }
        });
    }
    std::vector<Entry> nearest(const QList<SceneBrush>& brushes,QVector3D eye,
                               const ViewFrustum& visible,int hidden) const {
        auto distance=[&](const ViewBounds& b) {
            float sum=0;
            for (int k=0;k<3;++k) {
                const float gap=std::max({0.f,b.lo[k]-eye[k],eye[k]-b.hi[k]});
                sum+=gap*gap;
            }
            return sum;
        };
        std::vector<Entry> order,found;
        order.reserve(groups.size());
        for (int i=0;i<int(groups.size());++i)
            if (visible(groups[i])) order.emplace_back(distance(groups[i]),i*groupSize);
        std::sort(order.begin(),order.end());
        found.reserve(2*limit+groupSize);
        auto trim=[&] {
            std::nth_element(found.begin(),found.begin()+limit,found.end());
            found.resize(limit);
            return std::max_element(found.begin(),found.end())->first;
        };
        float farthest=std::numeric_limits<float>::infinity();
        for (const auto& [lower,first] : order) {
            // Equal distances still compete by original document index.
            if (lower>farthest) break;
            const int end=std::min(first+groupSize,int(brushes.size()));
            for (int i=first;i<end;++i) {
                const auto& b=brushes.at(i);
                const ViewBounds bounds{b.low,b.high};
                if ((b.displayGroups&hidden) || !visible(bounds)) continue;
                const float d=distance(bounds);
                if (d<=farthest) found.emplace_back(d,i);
            }
            if (found.size()>=2*limit) farthest=trim();
        }
        if (found.size()>limit) trim();
        std::sort(found.begin(),found.end(),[](auto a,auto b){return a.second<b.second;});
        return found;
    }
};
} // namespace gams
