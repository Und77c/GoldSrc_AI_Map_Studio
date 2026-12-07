#include "freehand.h"
#include "terrain_seam.h"
#include "pattern.h"
#include <QRegion>
#include <QPainterPath>
#include <QtGui/private/qtriangulator_p.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace gams {
namespace {
using Loop = QList<QPointF>;
Result<QList<PrimitiveSolid>> extrudeLoops(const QList<Loop>&, const FreehandStroke&);
constexpr double epsilon = 1e-7;
Error invalid(const char* text) { return {"brush.freehand", QString::fromUtf8(text), "MAP"}; }
double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
double turn(QPointF a, QPointF b, QPointF c) { return cross(b - a, c - a); }
double length(QPointF p) { return std::hypot(p.x(), p.y()); }
double distanceToSegment(QPointF p, QPointF a, QPointF b) {
    const auto delta = b - a;
    const auto square = QPointF::dotProduct(delta, delta);
    const double t = square ? std::clamp(QPointF::dotProduct(p - a, delta) / square, 0., 1.) : 0.;
    return length(p - a - t * delta);
}

// Simplify in the drawing plane before snapping so diagonals do not become staircases.
Loop simplify(const Loop& points, double tolerance) {
    QList<QPair<int, int>> pending{{0, int(points.size()) - 1}};
    QList<bool> keep(points.size(), false);
    keep.first() = keep.last() = true;
    while (!pending.isEmpty()) {
        auto [a, b] = pending.takeLast();
        int furthest = a;
        double limit = tolerance;
        for (int i = a + 1; i < b; ++i) {
            const double d = distanceToSegment(points[i], points[a], points[b]);
            if (d > limit) {
                limit = d;
                furthest = i;
            }
        }
        if (furthest == a)
            continue;
        keep[furthest] = true;
        pending.append({a, furthest});
        pending.append({furthest, b});
    }
    Loop result;
    for (int i = 0; i < points.size(); ++i)
        if (keep[i])
            result.append(points[i]);
    return result;
}

void clean(Loop& loop, bool closed) {
    loop.erase(std::unique(loop.begin(), loop.end()), loop.end());
    if (closed && loop.size() > 1 && loop.first() == loop.last())
        loop.removeLast();
    for (int i = closed ? 0 : 1; loop.size() > 2 && i < loop.size() - (closed ? 0 : 1);) {
        const auto a = loop[(i + loop.size() - 1) % loop.size()], b = loop[i], c = loop[(i + 1) % loop.size()];
        if (distanceToSegment(b, a, c) < epsilon) {
            loop.removeAt(i);
            i = std::max(closed ? 0 : 1, i - 1);
        } else
            ++i;
    }
}
bool intersects(QPointF a, QPointF b, QPointF c, QPointF d) {
    if (distanceToSegment(a, c, d) < epsilon || distanceToSegment(b, c, d) < epsilon ||
        distanceToSegment(c, a, b) < epsilon || distanceToSegment(d, a, b) < epsilon)
        return true;
    return (turn(a, b, c) > 0) != (turn(a, b, d) > 0) && (turn(c, d, a) > 0) != (turn(c, d, b) > 0);
}
bool simple(const Loop& p, bool closed) {
    const int n = int(p.size()), edges = n - (closed ? 0 : 1);
    for (int i = 0; i < edges; ++i) {
        const auto a = p[i], b = p[(i + 1) % n];
        if (length(b - a) < epsilon)
            return false;
        if (closed || i + 2 < n) {
            const auto c = p[(i + 2) % n];
            if (std::abs(turn(a, b, c)) < epsilon && QPointF::dotProduct(b - a, c - b) <= 0)
                return false;
        }
        for (int j = i + 2; j < edges; ++j) {
            if (closed && !i && j == n - 1)
                continue;
            if (intersects(a, b, p[j], p[(j + 1) % n]))
                return false;
        }
    }
    return true;
}

// Ear clipping keeps the interior of a concave outline, including its notches.
Result<QList<Loop>> decompose(Loop p) {
    double area = 0;
    for (int i = 0; i < p.size(); ++i)
        area += cross(p[i], p[(i + 1) % p.size()]);
    if (std::abs(area) < epsilon)
        return invalid("轮廓太窄，请扩大范围。");
    if (area < 0)
        std::reverse(p.begin(), p.end());
    bool convex = p.size() <= 126;
    for (int i = 0; i < p.size(); ++i)
        convex &= turn(p[i], p[(i + 1) % p.size()], p[(i + 2) % p.size()]) > epsilon;
    if (convex)
        return QList<Loop>{p};
    QList<Loop> parts;
    while (p.size() > 3) {
        bool found = false;
        for (int i = 0; i < p.size(); ++i) {
            const auto a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
            if (turn(a, b, c) <= epsilon)
                continue;
            const bool occupied = std::any_of(p.cbegin(), p.cend(), [&](QPointF q) {
                return q != a && q != b && q != c && turn(a, b, q) >= -epsilon && turn(b, c, q) >= -epsilon &&
                       turn(c, a, q) >= -epsilon;
            });
            if (occupied)
                continue;
            parts.append({a, b, c});
            p.removeAt(i);
            found = true;
            break;
        }
        if (!found)
            return invalid("轮廓太窄，请扩大范围。");
    }
    if (turn(p[0], p[1], p[2]) <= epsilon)
        return invalid("轮廓太窄，请扩大范围。");
    parts.append(p);
    return parts;
}
QPointF rounded(QPointF p, double step) {
    return step > 0 ? QPointF(std::round(p.x() / step) * step, std::round(p.y() / step) * step) : p;
}

Loop miterOutline(const Loop& path, const FreehandStroke& s) {
    Loop left, right, normals;
    for (int i = 0; i < path.size() - (s.closed ? 0 : 1); ++i) {
        const auto edge = path[(i+1)%path.size()] - path[i];
        const auto t = edge / length(edge);
        normals.append({-t.y(), t.x()});
    }
    for (int i = 0; i < path.size(); ++i) {
        const auto a = normals[s.closed ? (i+normals.size()-1)%normals.size() : std::max(0,i-1)];
        const auto b = normals[std::min(i,int(normals.size()-1))];
        const double divisor = 1 + QPointF::dotProduct(a, b);
        if (divisor < .12)
            return {};
        const auto offset = (a + b) * (s.width * .5 / divisor);
        left.append(rounded(path[i] + offset, double(s.integerPoints)));
        right.prepend(rounded(path[i] - offset, double(s.integerPoints)));
    }
    return left + right;
}

QPainterPath strokeCoverage(const Loop& path, const FreehandStroke& s) {
    QPainterPath coverage(path.first());
    for (int i = 1; i < path.size(); ++i)
        coverage.lineTo(path[i]);
    if (s.closed) coverage.closeSubpath();
    if (s.closed && s.fillClosed) {
        coverage.setFillRule(Qt::OddEvenFill);
    } else {
        QPainterPathStroker pen;
        pen.setWidth(s.width);
        pen.setCapStyle(Qt::FlatCap);
        pen.setJoinStyle(Qt::BevelJoin);
        coverage = pen.createStroke(coverage);
        coverage.setFillRule(Qt::WindingFill);
    }
    return coverage;
}

// Resolve all contours together so holes and overlapping strokes survive tessellation.
Result<QList<Loop>> tessellateCoverage(QPainterPath coverage, bool integerPoints) {
    coverage = coverage.simplified();
    if (integerPoints) {
        QPainterPath snapped;
        for (auto contour : coverage.toSubpathPolygons()) {
            for (auto& p : contour)
                p = rounded(p, 1.);
            snapped.addPolygon(contour);
            snapped.closeSubpath();
        }
        coverage = snapped.simplified();
    }
    if (coverage.isEmpty())
        return invalid("轮廓太窄，请扩大范围。");
    const auto bounds = coverage.boundingRect();
    if (bounds.left() < -32768 || bounds.top() < -32768 || bounds.right() > 32768 || bounds.bottom() > 32768)
        return invalid("笔画超出地图坐标范围。");
    const auto mesh = qTriangulate(coverage);
    auto vertexIndex = [&](int index) -> qsizetype {
        if (mesh.indices.type() == QVertexIndexVector::UnsignedInt)
            return static_cast<const quint32*>(mesh.indices.data())[index];
        return static_cast<const quint16*>(mesh.indices.data())[index];
    };
    QList<Loop> triangles;
    for (int i = 0; i + 2 < mesh.indices.size(); i += 3) {
        Loop triangle;
        for (int j = 0; j < 3; ++j) {
            const auto at = 2 * vertexIndex(i + j);
            triangle.append(rounded({mesh.vertices[at], mesh.vertices[at + 1]}, double(integerPoints)));
        }
        const double area = turn(triangle[0], triangle[1], triangle[2]);
        if (std::abs(area) < epsilon)
            continue;
        if (area < 0)
            triangle.swapItemsAt(1, 2);
        triangles.append(triangle);
    }
    if (triangles.isEmpty())
        return invalid("轮廓太窄，请扩大范围。");
    return triangles;
}

// miterOutline stores the left rail forward and the right rail in reverse order.
QList<Loop> wallSections(const Loop& rails) {
    QList<Loop> sections;
    const auto n = rails.size();
    for (qsizetype i = 0; i+1 < n/2; ++i) {
        Loop quad{rails[i], rails[n-1-i], rails[n-2-i], rails[i+1]};
        // A thick wall or integer rounding can collapse or invert an inner edge.
        for (int j = 0; j < 4; ++j)
            if (turn(quad[j], quad[(j+1)%4], quad[(j+2)%4]) <= epsilon)
                return {};
        sections.append(quad);
    }
    return sections;
}

PrimitiveSolid column(const PrimitiveFace& base, PrimitiveFace top) {
    PrimitiveSolid solid{base};
    for (int i = 0; i < base.size(); ++i) {
        const int j = (i + 1) % base.size();
        solid.append({base[i],top[i],top[j],base[j]});
    }
    std::reverse(top.begin(),top.end());
    solid.append(top);
    return solid;
}

Result<QList<PrimitiveSolid>> pathTerrain(const Loop& path, const FreehandStroke& s, const QList<int>& controlIndices,
                                          QList<PrimitivePoint>* crestHandles) {
    if (s.terrainSegments < 3 || s.terrainSegments > 32) return invalid("边数或分段数须在 3 到 32 之间。");
    if (!simple(path,s.closed)) return invalid("地形路径发生交叉或折返，请拖动控制点分开路径。");
    const auto rails = miterOutline(path,s);
    const int n = int(path.size());
    const auto tight = invalid("地形内侧太窄或重叠，请减小线宽、拉开弯角或减少分段。");
    if (rails.isEmpty()) return tight;
    if (s.closed) {
        const auto left = rails.first(n), right = rails.last(n);
        if (!simple(left,true) || !simple(right,true)) return tight;
        for (int i=0; i<n; ++i) for (int j=0; j<n; ++j)
            if (intersects(left[i],left[(i+1)%n],right[j],right[(j+1)%n])) return tight;
    } else if (!simple(rails,true)) return tight;

    const int legs = n-(s.closed ? 0 : 1);
    double total = 0.;
    for (int i=0; i<legs; ++i) total += length(path[(i+1)%n]-path[i]);
    const auto phase = terrainPhases(s.seed);
    using Station = std::array<PrimitivePoint,5>;
    QList<Station> stations;
    QList<int> vertexStations;
    QList<double> fractions, sectionPeaks;
    double peak = 0.;
    auto station = [&](QPointF left, QPointF right, double u) {
        const auto profile = terrainSectionProfile(s.terrain==StrokeTerrain::Cliff,u,phase,s.closed);
        Station points{};
        for (int j=0; j<5; ++j) {
            const double t = .25*j + (j>0 && j<4 ? profile.ridgeOffset : 0.);
            const auto p = rounded(right+t*(left-right),double(s.integerPoints));
            points[j][(s.axis+1)%3] = p.x();
            points[j][(s.axis+2)%3] = p.y();
            points[j][s.axis] = profile.heights[j];
            peak = std::max(peak,profile.heights[j]);
        }
        stations.append(points);
        fractions.append(u);
        sectionPeaks.append(*std::max_element(profile.heights.begin(),profile.heights.end()));
    };
    double walked = 0.;
    for (int i=0; i<legs; ++i) {
        const int next = (i+1)%n;
        vertexStations.append(int(stations.size()));
        const double distance = length(path[next]-path[i]);
        const int steps = std::max(1,qRound(s.terrainSegments*distance/total));
        for (int j=0; j<steps; ++j) {
            const double t = double(j)/steps;
            station((1-t)*rails[i]+t*rails[next],(1-t)*rails[2*n-1-i]+t*rails[2*n-1-next],
                    (walked+t*distance)/total);
        }
        walked += distance;
    }
    if (!s.closed) {
        vertexStations.append(int(stations.size()));
        station(rails[n-1],rails[n],1.);
    }

    const double base = s.integerPoints ? std::round(s.base) : s.base;
    const double high = s.integerPoints ? std::round(s.base+s.depth) : s.base+s.depth;
    if (base < -32768 || high > 32768 || high<=base) return invalid("笔画超出地图坐标范围。");
    QList<double> crests, manualWeight(stations.size(),0.);
    for (double sectionPeak : sectionPeaks) crests.append((high-base)*sectionPeak/peak);
    const int count = int(stations.size()), controls = int(controlIndices.size());
    for (int i=0; !s.pointHeights.isEmpty() && i<controls-(s.closed ? 0 : 1); ++i) {
        const int next = (i+1)%controls;
        const double a = s.pointHeights[i], b = s.pointHeights[next];
        if (!a && !b) continue;
        const int first = vertexStations[controlIndices[i]], last = vertexStations[controlIndices[next]];
        const bool wraps = last < first;
        const double span = fractions[last]-fractions[first]+int(wraps);
        const double from = a ? a : crests[first], to = b ? b : crests[last];
        for (int j=first; j<=last+(wraps ? count : 0); ++j) {
            const int k = j%count;
            const double t = (fractions[k]-fractions[first]+int(j>=count))/span;
            crests[k] = std::lerp(from,to,t);
            manualWeight[k] = std::lerp(double(a>0),double(b>0),t);
        }
    }
    // Keep a raised mountain tip peaked even where the automatic end tapers to a flat cap.
    constexpr std::array<double,5> mountainSlopes{.06,.52,1.,.52,.06};
    for (int i=0; i<count; ++i) for (int j=0; j<5; ++j) {
        auto& p = stations[i][j];
        double ratio = p[s.axis]/sectionPeaks[i];
        if (s.terrain == StrokeTerrain::Mountain)
            ratio = std::lerp(ratio,mountainSlopes[j],manualWeight[i]);
        const double z = manualWeight[i]>0 ? base+crests[i]*ratio : base+(high-base)*p[s.axis]/peak;
        p[s.axis] = s.integerPoints ? std::max(base+1.,std::round(z)) : z;
        if (!(p[s.axis] > base)) return invalid("地形顶点与底面重合，请提高控制点高度。");
        for (auto value : p) if (std::abs(value)>32768) return invalid("笔画超出地图坐标范围。");
    }
    if (s.closed) stations.append(stations.first());
    QList<PrimitiveSolid> solids;
    auto triangle = [&](PrimitivePoint a, PrimitivePoint b, PrimitivePoint c) {
        auto xy = [&](const PrimitivePoint& p){return QPointF(p[(s.axis+1)%3],p[(s.axis+2)%3]);};
        if (turn(xy(a),xy(b),xy(c)) <= epsilon) return false;
        const PrimitiveFace top{a,b,c};
        a[s.axis] = b[s.axis] = c[s.axis] = base;
        solids.append(column({a,b,c},top));
        return true;
    };
    for (int i=0; i+1<stations.size(); ++i) for (int j=0; j<4; ++j) {
        const auto& a = stations[i][j], b = stations[i+1][j];
        const auto& c = stations[i+1][j+1], d = stations[i][j+1];
        if ((i+j)%2 == 0) {
            if (!triangle(a,b,c) || !triangle(a,c,d)) return tight;
        } else if (!triangle(a,b,d) || !triangle(b,c,d)) return tight;
    }
    if (!terrainStripJoined(solids, stations.size() - 1, s.closed))
        return invalid("地形分块缺失或接缝未闭合。");
    if (crestHandles) {
        const int crest = s.terrain==StrokeTerrain::Cliff ? 3 : 2;
        for (int index : controlIndices) crestHandles->append(stations[vertexStations[index]][crest]);
    }
    return solids;
}

Result<QList<Loop>> strokeFaces(const Loop& path, const FreehandStroke& s) {
    if (s.closed && !s.fillClosed) return tessellateCoverage(strokeCoverage(path,s), s.integerPoints);
    if (simple(path, s.closed)) {
        const auto rails = s.closed ? Loop{} : miterOutline(path, s);
        auto outline = s.closed ? path : rails;
        clean(outline, true);
        if (outline.size() >= 3 && (s.closed || simple(outline, true))) {
            if (!s.closed) {
                auto sections = wallSections(rails);
                if (!sections.isEmpty()) return sections;
            }
            auto parts = decompose(outline);
            if (parts)
                return parts;
        }
    }
    return tessellateCoverage(strokeCoverage(path,s), s.integerPoints);
}
// Round shallow bends with a quadratic arc. Preserve open ends and deliberate sharp corners.
Loop roundBends(const Loop& points, bool closed, double amount, QList<int>* controlIndices) {
    Loop result;
    const auto n = points.size();
    for (qsizetype i = 0; i < n; ++i) {
        const auto p = points[i];
        const auto a = points[(i + n - 1) % n] - p, b = points[(i + 1) % n] - p;
        const double la = length(a), lb = length(b);
        if (!amount || n<3 || (!closed && (i == 0 || i + 1 == n)) || std::min(la, lb) < epsilon ||
            (controlIndices && distanceToSegment(p,p+a,p+b)<epsilon) ||
            QPointF::dotProduct(a, b) >= 0) {
            if (controlIndices) controlIndices->append(int(result.size()));
            result.append(p);
            continue;
        }
        if (controlIndices) controlIndices->append(int(result.size())+2);
        const double radius = .45 * amount * std::min(la, lb);
        const auto entry = radius / la * a, exit = radius / lb * b;
        for (int j = 0; j <= 4; ++j) {
            const double t = j / 4.;
            result.append(p + (1-t)*(1-t)*entry + t*t*exit);
        }
    }
    return result;
}
} // namespace

QList<QPointF> freehandControlPoints(const FreehandStroke& s) {
    if (s.points.size() < 2 || s.points.size() > 4096) return s.points;
    auto samples = s.points;
    if (s.closed && samples.last() != samples.first()) samples.append(samples.first());
    auto points = simplify(samples, s.tolerance);
    clean(points, s.closed);
    return points;
}

Result<QList<PrimitiveSolid>> freehandGeometry(const FreehandStroke& s, QList<PrimitivePoint>* crestHandles) {
    if (crestHandles) crestHandles->clear();
    if (s.axis < 0 || s.axis > 2 || !std::isfinite(s.base) || !std::isfinite(s.depth) ||
        !std::isfinite(s.width) || !std::isfinite(s.grid) || !std::isfinite(s.tolerance) || s.depth <= 0 ||
        s.width <= 0 || s.tolerance < 0 || s.grid < 0 || !std::isfinite(s.smoothing) ||
        s.smoothing < 0 || s.smoothing > 1 || s.points.size() < 2)
        return invalid("请按住鼠标画一条线或一个轮廓。");
    if (s.points.size() > 4096)
        return invalid("线条过于复杂，请分几笔绘制。");
    for (auto p : s.points)
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || std::abs(p.x()) > 32768 ||
            std::abs(p.y()) > 32768)
            return invalid("笔画超出地图坐标范围。");
    const bool hasProfile = s.terrain != StrokeTerrain::None && !s.pointHeights.isEmpty();
    if (hasProfile && (s.pointHeights.size()!=s.points.size() ||
        std::any_of(s.pointHeights.begin(),s.pointHeights.end(),[](double h){return !std::isfinite(h) || h<0 || h>65536;})))
        return invalid("控制点高度无效。");
    const bool heights = hasProfile && std::any_of(s.pointHeights.begin(),s.pointHeights.end(),[](double h){return h>0.;});
    const bool keepControls = heights || (s.pointsAreControls && s.terrain!=StrokeTerrain::None);
    auto path = keepControls ? s.points : freehandControlPoints(s);
    for (auto& p : path)
        p = rounded(p, s.grid > 0 ? s.grid : double(s.integerPoints));
    if (!keepControls) clean(path, s.closed);
    if (path.size() < (s.closed ? 3 : 2))
        return invalid("笔画太短，请扩大范围。");
    if (path.size() > 128)
        return invalid("线条过于复杂，请分几笔绘制。");
    QList<int> controls;
    if (s.smoothing > 0 || keepControls) {
        path = roundBends(path, s.closed, s.smoothing, keepControls ? &controls : nullptr);
        // Anchors follow the drawing grid. Arc samples retain sub-grid curvature.
        if (s.integerPoints)
            for (auto& p : path) p = rounded(p, 1.);
        if (!keepControls) clean(path, s.closed);
        else {
            Loop unique;
            QList<int> remap;
            for (const auto& p : path) {
                if (unique.isEmpty() || p!=unique.last()) unique.append(p);
                remap.append(int(unique.size())-1);
            }
            if (s.closed && unique.size()>1 && unique.first()==unique.last()) {
                unique.removeLast();
                for (int& index : remap) if (index==unique.size()) index=0;
            }
            for (int& index : controls) index=remap[index];
            if (heights && (std::adjacent_find(controls.begin(),controls.end())!=controls.end() ||
                (s.closed && controls.first()==controls.last()))) return invalid("地形路径发生交叉或折返，请拖动控制点分开路径。");
            path = std::move(unique);
        }
    }
    if (path.size() < (s.closed ? 3 : 2)) return invalid("笔画太短，请扩大范围。");
    if (s.terrain != StrokeTerrain::None) return pathTerrain(path,s,controls,crestHandles);
    const auto loops = strokeFaces(path, s);
    if (!loops)
        return loops.error();
    return extrudeLoops(loops.value(), s);
}

namespace {
Result<QList<PrimitiveSolid>> extrudeLoops(const QList<Loop>& loops, const FreehandStroke& s) {
    const double low = s.integerPoints ? std::round(s.base) : s.base;
    const double high = s.integerPoints ? std::round(s.base + s.depth) : s.base + s.depth;
    if (low < -32768 || high > 32768 || high <= low)
        return invalid("笔画超出地图坐标范围。");
    QList<PrimitiveSolid> solids;
    for (const auto& loop : loops) {
        if (loop.size() < 3) return invalid("轮廓太窄，请扩大范围。");
        PrimitiveFace base, top;
        for (auto p : loop) {
            if (std::abs(p.x()) > 32768 || std::abs(p.y()) > 32768)
                return invalid("笔画超出地图坐标范围。");
            PrimitivePoint v{};
            v[(s.axis + 1) % 3] = p.x();
            v[(s.axis + 2) % 3] = p.y();
            v[s.axis] = low;
            base.append(v);
            v[s.axis] = high;
            top.append(v);
        }
        solids.append(column(base,std::move(top)));
    }
    return solids;
}
// Join neighbouring pieces only across a complete edge. Keep collinear vertices
// until the last pass so a later neighbour can still match a shared edge.
QList<Loop> mergePatternFaces(QList<Loop> parts) {
    using Vertex = std::pair<double,double>;
    using Edge = std::pair<Vertex,Vertex>;
    for (;;) {
        std::map<Edge,std::pair<int,int>> owners;
        QList<bool> used(parts.size(),false);
        bool changed = false;
        for (int i = 0; i < parts.size(); ++i) {
            const auto& a = parts[i];
            for (int j = 0; j < a.size(); ++j) {
                const auto p = a[j], q = a[(j+1)%a.size()];
                const Vertex start{p.x(),p.y()}, end{q.x(),q.y()};
                const auto other = owners.find({end,start});
                owners.emplace(Edge{start,end},std::pair{i,j});
                if (other == owners.end()) continue;
                const auto [k,l] = other->second;
                if (used[k] || k==i) continue;
                const auto& b = parts[k];
                if (a.size()+b.size()-2 > 126) continue;
                // Only the two corners at the former seam can become concave.
                if (turn(a[(j+a.size()-1)%a.size()],p,b[(l+2)%b.size()]) < 0 ||
                    turn(b[(l+b.size()-1)%b.size()],q,a[(j+2)%a.size()]) < 0) continue;
                Loop joined;
                for (int n=0; n<a.size(); ++n) joined.append(a[(j+1+n)%a.size()]);
                for (int n=2; n<b.size(); ++n) joined.append(b[(l+n)%b.size()]);
                parts[k] = std::move(joined);
                parts[i].clear();
                used[i] = used[k] = true;
                changed = true;
                break;
            }
        }
        if (!changed) break;
        parts.removeIf([](const Loop& loop){ return loop.isEmpty(); });
    }
    for (auto& loop : parts) clean(loop,true);
    return parts;
}
} // namespace

QPainterPath bitmapPattern(const QImage& image, int resolution) {
    if (image.isNull() || resolution < 2 || resolution > 256) return {};
    const auto sample = image.scaled(image.size().boundedTo({resolution,resolution}), Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
    QRegion ink;
    for (int y = 0; y < sample.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(sample.constScanLine(y));
        int start = -1;
        for (int x = 0; x <= sample.width(); ++x) {
            // Composite on white before thresholding, including antialiased transparent edges.
            const bool dark = x < sample.width() && (255-qGray(row[x]))*qAlpha(row[x]) > 127*255;
            if (dark && start < 0) start = x;
            if (!dark && start >= 0) {
                ink += QRect(start,y,x-start,1);
                start = -1;
            }
        }
    }
    QPainterPath path;
    path.addRegion(ink);
    return path.elementCount() > 8192 ? path : path.simplified();
}

Result<QList<PrimitiveSolid>> patternGeometry(const PatternDesign& p) {
    const auto bounds = p.path.boundingRect();
    if (bounds.isEmpty()) return invalid("请输入文字，或选择含黑色图案的 PNG。");
    if (p.axis < 0 || p.axis > 2 || !std::isfinite(p.height) || p.height <= 0 ||
        !std::isfinite(p.depth) || p.depth <= 0 || !std::isfinite(p.wallWidth) || p.wallWidth < 0 ||
        !std::all_of(p.anchor.begin(),p.anchor.end(),[](double v){ return std::isfinite(v); }))
        return invalid("图案尺寸或位置无效。");
    if (p.path.elementCount() > 8192) return invalid("图案过于复杂，请降低轮廓精度或减少文字。");
    const int h = p.axis == 0 ? 1 : 0, v = p.axis == 2 ? 1 : 2;
    const double scale = p.height / bounds.height();
    // Flatten at source resolution. Scaling the polygon afterwards keeps precision independent of map size.
    QPainterPath coverage;
    coverage.setFillRule(p.path.fillRule());
    for (const auto& contour : p.path.toSubpathPolygons()) {
        QPolygonF polygon;
        for (const auto pt : contour) {
            const double x = p.anchor[h] + (pt.x()-bounds.center().x())*scale;
            const double y = p.anchor[v] - (pt.y()-bounds.center().y())*scale;
            polygon.append(h == (p.axis+1)%3 ? QPointF(x,y) : QPointF(y,x));
        }
        coverage.addPolygon(polygon);
        coverage.closeSubpath();
    }
    if (p.wallWidth > 0) {
        QPainterPathStroker pen;
        pen.setWidth(p.wallWidth);
        pen.setJoinStyle(Qt::BevelJoin);
        coverage = pen.createStroke(coverage.simplified());
        coverage.setFillRule(Qt::WindingFill);
    }
    auto loops = tessellateCoverage(coverage,p.integerPoints);
    if (!loops) return loops.error();
    const auto parts = mergePatternFaces(loops.value());
    if (parts.size() > 1024) return invalid("图案超过 1024 块，请降低轮廓精度或减少文字。");
    FreehandStroke extrusion;
    extrusion.axis = p.axis;
    extrusion.base = p.anchor[p.axis];
    extrusion.depth = p.depth;
    extrusion.integerPoints = p.integerPoints;
    return extrudeLoops(parts,extrusion);
}
} // namespace gams
