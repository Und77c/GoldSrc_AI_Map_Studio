#pragma once

#include <QHash>
#include <QVector3D>
#include <algorithm>
#include <utility>

namespace gams {
// Keep the original coordinates and order. A cell only narrows the search:
// picking and reshaping have different distance tests (0.01 and 0.008).
class VertexLookup {
  public:
    explicit VertexLookup(QList<QVector3D> initial = {}) : points(std::move(initial)) {
        if (points.size()>=threshold) build();
    }

    bool contains(QVector3D p, auto match) const {
        if (cells.isEmpty())
            return std::any_of(points.cbegin(),points.cend(),[&](auto q) { return match(p,q); });
        // Integer grid vertices usually touch just one cell. Include both
        // neighbours when the tolerance crosses a half-unit boundary.
        constexpr double pad = .011;
        const int x1=qRound(p.x()+pad), y1=qRound(p.y()+pad), z1=qRound(p.z()+pad);
        for (int x=qRound(p.x()-pad); x<=x1; ++x)
            for (int y=qRound(p.y()-pad); y<=y1; ++y)
                for (int z=qRound(p.z()-pad); z<=z1; ++z) {
                    auto [it,end] = cells.equal_range(qHashMulti(0,x,y,z));
                    for (;it!=end;++it)
                        if (match(p,it.value())) return true;
                }
        return false;
    }

    void appendUnique(QVector3D point, auto match) {
        if (contains(point,match)) return;
        points.append(point);
        if (points.size()==threshold) build();
        else if (points.size()>threshold) index(point);
    }

    QList<QVector3D> takePoints() && { return std::move(points); }

  private:
    static constexpr int threshold = 64;
    QList<QVector3D> points;
    QMultiHash<size_t,QVector3D> cells;
    void index(QVector3D p) {
        cells.insert(qHashMulti(0,qRound(p.x()),qRound(p.y()),qRound(p.z())),p);
    }
    void build() {
        cells.reserve(points.size());
        for (auto p : std::as_const(points)) index(p);
    }
};
} // namespace gams
