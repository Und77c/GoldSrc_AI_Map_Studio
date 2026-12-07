#include "road_seam.h"
#include "ui_language.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace {
constexpr double eps = .002;
Error unsuitable() {
    return {"seam.profile", uiText("无法识别连续的路边或岩壁脚。请分段选择，避开分叉、回头弯和台阶断层。"),
            "MAP"};
}
double project(QVector3D p, QVector3D axis) { return double(p.x()) * axis.x() + double(p.y()) * axis.y(); }
// Principal direction of the cliff footprint, weighted by area rather than by its triangulation.
QVector3D lengthAxis(const QList<const SceneBrush*>& cliff) {
    const auto origin = cliff.first()->low;
    double area = 0, x = 0, y = 0, xx = 0, yy = 0, xy = 0;
    for (auto* brush : cliff)
        for (const auto& face : brush->faces) {
            if (face.inward.z() <= 0)
                continue;
            for (int i = 1; i + 1 < face.vertices.size(); ++i) {
                const auto a = face.vertices[0] - origin, b = face.vertices[i] - origin,
                           c = face.vertices[i + 1] - origin;
                const double weight =
                    std::abs(double(b.x() - a.x()) * (c.y() - a.y()) - double(b.y() - a.y()) * (c.x() - a.x()));
                const double sx = a.x() + b.x() + c.x(), sy = a.y() + b.y() + c.y();
                area += weight;
                x += weight * sx / 3;
                y += weight * sy / 3;
                xx += weight * (sx * sx + a.x() * a.x() + b.x() * b.x() + c.x() * c.x()) / 12;
                yy += weight * (sy * sy + a.y() * a.y() + b.y() * b.y() + c.y() * c.y()) / 12;
                xy += weight * (sx * sy + a.x() * a.y() + b.x() * b.y() + c.x() * c.y()) / 12;
            }
        }
    if (area <= eps)
        return {};
    const double angle = .5 * std::atan2(2 * (xy - x * y / area), xx - yy - (x * x - y * y) / area);
    const QVector3D principal(float(std::cos(angle)), float(std::sin(angle)), 0);
    // Prefer parallel end caps when present. A bent strip's centroid axis alone
    // can cross a cap diagonally and pair its outer corner with the road shoulder.
    QList<QVector3D> footprint;
    QMap<int, QVector3D> directions;
    for (auto* brush : cliff)
        for (const auto& face : brush->faces) {
            if (face.inward.z() > 1e-7f)
                footprint.append(face.vertices);
            if (std::abs(face.inward.z()) > .001f)
                continue;
            auto n = QVector3D(face.inward.x(), face.inward.y(), 0).normalized();
            if (project(n, principal) < 0)
                n = -n;
            if (project(n, principal) < .75)
                continue;
            directions.insert(qRound(std::atan2(n.y(), n.x()) * 180. / 3.14159265), n);
        }
    auto axis = principal;
    double best = .02;
    for (auto n : directions) {
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (auto p : footprint) {
            lo = std::min(lo, project(p, n));
            hi = std::max(hi, project(p, n));
        }
        const QVector3D side(-n.y(), n.x(), 0);
        double leftMin = std::numeric_limits<double>::infinity(), leftMax = -leftMin;
        double rightMin = leftMin, rightMax = leftMax;
        for (auto p : footprint) {
            const double u = project(p, n), v = project(p, side);
            if (u - lo < eps) {
                leftMin = std::min(leftMin, v);
                leftMax = std::max(leftMax, v);
            }
            if (hi - u < eps) {
                rightMin = std::min(rightMin, v);
                rightMax = std::max(rightMax, v);
            }
        }
        const double score = std::min(leftMax - leftMin, rightMax - rightMin) * project(n, principal);
        if (score > best) {
            best = score;
            axis = n;
        }
    }
    return axis;
}
struct Edge {
    QVector3D a, b;
    double lo, hi;
    int face;
    QVector3D at(double t) const { return a + float((t - lo) / (hi - lo)) * (b - a); }
};
struct Outline {
    QList<Edge> edges;
    QList<double> knots;
    double lo{}, span{}, middle{};
};
Outline outline(const QList<const SceneBrush*>& brushes, QVector3D along, QVector3D across, bool top) {
    Outline out;
    double low = std::numeric_limits<double>::infinity(), high = -low;
    int faceId = 0;
    for (auto* brush : brushes)
        for (const auto& face : brush->faces) {
            if ((top ? -face.inward.z() : face.inward.z()) <= 1e-7f)
                continue;
            ++faceId;
            for (int i = 0; i < face.vertices.size(); ++i) {
                auto a = face.vertices[i], b = face.vertices[(i + 1) % face.vertices.size()];
                auto u = project(a, along), v = project(b, along);
                const auto w = project(a, across);
                low = std::min(low, w);
                high = std::max(high, w);
                out.knots.append(u);
                if (u > v) {
                    std::swap(a, b);
                    std::swap(u, v);
                }
                if (v - u > eps)
                    out.edges.append({a, b, u, v, faceId});
            }
        }
    if (out.knots.isEmpty())
        return out;
    const auto [first, last] = std::minmax_element(out.knots.cbegin(), out.knots.cend());
    out.lo = *first;
    out.span = *last - *first;
    out.middle = (low + high) * .5;
    std::sort(out.edges.begin(), out.edges.end(), [](const Edge& a, const Edge& b) { return a.lo < b.lo; });
    return out;
}
// Sweep the outline in longitudinal order. Pick the side facing the other selection.
// An exposed edge must span the entire interval and agree with the next one at the joint.
class Boundary {
  public:
    Boundary(const Outline& data, QVector3D toward, bool top) : data(data), toward(toward), top(top) {}
    std::optional<std::pair<QVector3D, QVector3D>> interval(double a, double b) {
        const double from = data.lo + a * data.span, to = data.lo + b * data.span, mid = (from + to) * .5;
        while (next < data.edges.size() && data.edges[next].lo <= mid)
            active.append(&data.edges[next++]);
        active.removeIf([&](const Edge* edge) { return edge->hi < mid; });
        const Edge* chosen = nullptr;
        double best = -std::numeric_limits<double>::infinity(), height = best;
        QHash<int, std::pair<double, double>> intervals;
        for (auto* edge : active) {
            const auto p = edge->at(mid);
            const double side = project(p, toward), z = top ? p.z() : -p.z();
            auto it = intervals.find(edge->face);
            if (it == intervals.end())
                intervals.insert(edge->face, {side, side});
            else {
                it->first = std::min(it->first, side);
                it->second = std::max(it->second, side);
            }
            if (side > best + 1e-5 || (std::abs(side - best) <= 1e-5 && z > height)) {
                best = side;
                height = z;
                chosen = edge;
            }
        }
        if (!chosen)
            return {};
        auto spans = intervals.values();
        std::sort(spans.begin(), spans.end());
        double covered = spans.first().second;
        for (const auto& [lo, hi] : spans) {
            if (lo > covered + .02)
                return {};
            covered = std::max(covered, hi);
        }
        const auto p = chosen->at(from), q = chosen->at(to);
        if (previous && (*previous - p).length() > .03f)
            return {};
        for (auto* edge : active)
            if (project(edge->at(from) - p, toward) > .02 || project(edge->at(to) - q, toward) > .02)
                return {};
        previous = q;
        return std::pair{p, q};
    }

  private:
    const Outline& data;
    QVector3D toward;
    bool top;
    qsizetype next{};
    QList<const Edge*> active;
    std::optional<QVector3D> previous;
};
} // namespace
Result<RoadSeam> roadSeamProfile(const QList<const SceneBrush*>& road, const QList<const SceneBrush*>& cliff) {
    if (road.isEmpty() || cliff.isEmpty())
        return unsuitable();
    RoadSeam result{lengthAxis(cliff), {}};
    if (result.along.isNull())
        return unsuitable();
    QVector3D across(-result.along.y(), result.along.x(), 0);
    const auto r = outline(road, result.along, across, true), c = outline(cliff, result.along, across, false);
    if (r.span <= eps || c.span <= eps || std::abs(r.middle - c.middle) <= eps)
        return unsuitable();
    if (r.middle > c.middle)
        across = -across;
    Boundary roadEdge(r, across, true), cliffEdge(c, -across, false);
    QList<double> samples{0., 1.};
    for (auto* outline : {&r, &c})
        for (double knot : outline->knots)
            samples.append((knot - outline->lo) / outline->span);
    std::sort(samples.begin(), samples.end());
    const double tolerance = eps / std::max(r.span, c.span);
    double last = 0;
    for (double u : samples) {
        if (u < 1 && (u - last <= tolerance || 1 - u <= tolerance))
            continue;
        if (u <= last)
            continue;
        const auto roadPair = roadEdge.interval(last, u), cliffPair = cliffEdge.interval(last, u);
        if (!roadPair || !cliffPair)
            return unsuitable();
        if (result.stations.isEmpty())
            result.stations.append({c.lo, roadPair->first - cliffPair->first});
        SeamStation end{c.lo + u * c.span, roadPair->second - cliffPair->second};
        auto& stops = result.stations;
        if (stops.size() >= 2) {
            const auto& a = stops[stops.size() - 2];
            const auto& b = stops.last();
            const auto expected = a.offset + float((b.distance - a.distance) / (end.distance - a.distance)) *
                                                 (end.offset - a.offset);
            if ((expected - b.offset).length() < .0005f)
                stops.removeLast();
        }
        stops.append(end);
        last = u;
    }
    if (result.stations.size() < 2)
        return unsuitable();
    return result;
}
namespace {
struct StripOutline {
    Outline bottom, top;
};
struct SectionEdges {
    const Edge *bottom, *top;
};
const Edge* outsideEdge(const Outline& outline, double station, QVector3D outward, bool top) {
    const Edge* best = nullptr;
    double side = -std::numeric_limits<double>::infinity(), height = side;
    for (const auto& edge : outline.edges) {
        if (edge.lo > station)
            break;
        if (edge.hi < station)
            continue;
        const auto p = edge.at(station);
        const double lateral = project(p, outward), z = top ? p.z() : -p.z();
        if (lateral > side + eps || (std::abs(lateral - side) <= eps && z > height)) {
            best = &edge;
            side = lateral;
            height = z;
        }
    }
    return best;
}
SectionEdges section(const StripOutline& strip, double u, QVector3D outward) {
    return {outsideEdge(strip.bottom, u, outward, false), outsideEdge(strip.top, u, outward, true)};
}
DockStation stationAt(const SectionEdges& source, const SectionEdges& target, double u) {
    return {u, source.bottom->at(u), source.top->at(u), target.bottom->at(u), target.top->at(u)};
}
DockStation interpolate(const DockStation& a, const DockStation& b, double u) {
    const auto t = float(std::clamp((u - a.distance) / (b.distance - a.distance), 0., 1.));
    return {u, a.bottom + t * (b.bottom - a.bottom), a.top + t * (b.top - a.top),
            a.targetBottom + t * (b.targetBottom - a.targetBottom),
            a.targetTop + t * (b.targetTop - a.targetTop)};
}
bool sameSection(const DockStation& a, const DockStation& b) {
    return (a.bottom - b.bottom).length() < .01f && (a.top - b.top).length() < .01f &&
           (a.targetBottom - b.targetBottom).length() < .01f && (a.targetTop - b.targetTop).length() < .01f;
}
double gap(const DockStation& s) {
    return std::max((s.top - s.targetTop).length(), (s.bottom - s.targetBottom).length());
}
struct DockRun {
    DockProfile profile;
    double score{};
};
bool coveredByNeighbor(QVector3D point, const QList<const SceneBrush*>& brushes, qsizetype except) {
    for (qsizetype i = 0; i < brushes.size(); ++i) {
        if (i == except) continue;
        const auto& brush = *brushes[i];
        if (point.x() < brush.low.x()-eps || point.x() > brush.high.x()+eps ||
            point.y() < brush.low.y()-eps || point.y() > brush.high.y()+eps ||
            point.z() < brush.low.z()-eps || point.z() > brush.high.z()+eps)
            continue;
        if (std::all_of(brush.faces.cbegin(), brush.faces.cend(), [&](const auto& face) {
                return project(point, face.inward) >= face.distance - eps;
            }))
            return true;
    }
    return false;
}
// Track every continuous facing rim, including one behind a separate, closer solid.
void matchSide(const StripOutline& source, const QList<StripOutline>& targets,
               const QList<const SceneBrush*>& brushes, const QList<double>& knots,
               QVector3D axis, QVector3D outward, QList<DockRun>& finished) {
    QList<DockRun> active;
    for (int i = 1; i < knots.size(); ++i) {
        const double a = knots[i - 1], b = knots[i], mid = (a + b) * .5;
        const auto src = section(source, mid, outward);
        QList<std::pair<DockStation, DockStation>> options;
        if (src.top && src.bottom) {
            for (qsizetype index = 0; index < targets.size(); ++index) {
                const auto& target = targets[index];
                if (mid < target.top.lo || mid > target.top.lo + target.top.span)
                    continue;
                const auto dst = section(target, mid, -outward);
                if (!dst.top || !dst.bottom)
                    continue;
                const auto from = stationAt(src, dst, a), to = stationAt(src, dst, b);
                auto facesSource = [&](const DockStation& s) {
                    return project(s.targetTop - s.top, outward) >= -.02 &&
                           project(s.targetBottom - s.bottom, outward) >= -.02;
                };
                if (!facesSource(from) || !facesSource(to) || std::max(gap(from), gap(to)) > vertexDockReach)
                    continue;
                const auto center = (from.targetTop + from.targetBottom + to.targetTop + to.targetBottom) * .25f;
                if (coveredByNeighbor(center - outward * .04f, brushes, index))
                    continue; // A shared side between target brushes is not a candidate rim.
                if (std::none_of(options.cbegin(), options.cend(), [&](const auto& pair) {
                        return sameSection(pair.first, from) && sameSection(pair.second, to);
                    }))
                    options.append({from, to});
            }
        }
        QList<DockRun> next;
        for (const auto& [from, to] : options) {
            auto previous = std::find_if(active.begin(), active.end(), [&](const auto& run) {
                return sameSection(run.profile.stations.last(), from);
            });
            DockRun run{{axis, {from}}};
            if (previous != active.end()) {
                run = std::move(*previous);
                active.erase(previous);
            }
            auto& stations = run.profile.stations;
            if (stations.size() >= 2 && sameSection(stations.last(), interpolate(stations[stations.size() - 2], to, a)))
                stations.removeLast();
            stations.append(to);
            run.score += (b - a) / (1. + (gap(from) + gap(to)) * .5);
            next.append(std::move(run));
        }
        finished.append(std::move(active));
        active = std::move(next);
    }
    finished.append(std::move(active));
}
} // namespace
Result<QList<DockProfile>> vertexDockProfiles(const QList<const SceneBrush*>& selected,
                                             const QList<const SceneBrush*>& neighbors) {
    QList<DockRun> runs;
    if (!selected.isEmpty() && !neighbors.isEmpty()) {
        const auto principal = lengthAxis(selected);
        for (auto axis : {principal, QVector3D(-principal.y(), principal.x(), 0)}) {
            if (axis.isNull())
                break;
            const QVector3D side(-axis.y(), axis.x(), 0);
            auto strip = [&](const QList<const SceneBrush*>& brushes) {
                return StripOutline{outline(brushes, axis, side, false), outline(brushes, axis, side, true)};
            };
            const auto source = strip(selected);
            QList<double> knots = source.top.knots + source.bottom.knots;
            QList<StripOutline> targets;
            for (auto* brush : neighbors) {
                auto target = strip({brush});
                for (const auto* cap : {&target.bottom, &target.top})
                    for (double u : cap->knots)
                        if (u > source.top.lo && u < source.top.lo + source.top.span)
                            knots.append(u);
                targets.append(std::move(target));
            }
            std::sort(knots.begin(), knots.end());
            QList<double> unique;
            for (auto u : knots)
                if (unique.isEmpty() || u - unique.last() > eps)
                    unique.append(u);
            for (auto outward : {side, -side})
                matchSide(source, targets, neighbors, unique, axis, outward, runs);
        }
    }
    if (runs.isEmpty())
        return Error{"dock.target", uiText("两组之间没有可对接的连续轮廓。请将两组靠近后再试。"),
                     "MAP"};
    std::stable_sort(runs.begin(), runs.end(), [](const auto& a, const auto& b) { return a.score > b.score; });
    QList<DockProfile> candidates;
    for (auto& run : runs)
        if (std::any_of(run.profile.stations.cbegin(), run.profile.stations.cend(),
                        [](const auto& station) { return gap(station) > .008f; }))
            candidates.append(std::move(run.profile));
    if (candidates.isEmpty())
        return Error{"dock.target", uiText("这一排顶点已贴合目标轮廓。"), "MAP"};
    return candidates;
}
QVector3D DockProfile::destination(QVector3D p) const {
    const double u = project(p, along);
    if (u < stations.first().distance - .01 || u > stations.last().distance + .01)
        return p;
    const auto end = std::lower_bound(stations.cbegin() + 1, stations.cend() - 1, u,
                                      [](const DockStation& s, double value) { return s.distance < value; });
    const auto s = interpolate(*(end - 1), *end, u);
    const auto vertical = s.top - s.bottom;
    if (vertical.lengthSquared() < 1e-8f)
        return p;
    const float t =
        std::clamp(QVector3D::dotProduct(p - s.bottom, vertical) / vertical.lengthSquared(), 0.f, 1.f);
    if ((p - (s.bottom + t * vertical)).length() > .015f)
        return p;
    return s.targetBottom + t * (s.targetTop - s.targetBottom);
}
} // namespace gams
