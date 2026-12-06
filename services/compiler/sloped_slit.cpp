#include "sloped_slit.h"
#include <QHash>
#include <QPolygonF>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace gams::leak {
double Plane::signedDistance(const Point& p) const {
    double distance = 0;
    for (int a = 0; a < 3; ++a)
        distance += inward[a] * (p[a] - anchor[a]);
    return distance;
}
namespace {
constexpr double tolerance = 0.0001;
constexpr double narrowGap = 16.0;

Point interpolate(const Point& a, const Point& b, double t) {
    return {std::lerp(a[0], b[0], t), std::lerp(a[1], b[1], t), std::lerp(a[2], b[2], t)};
}
double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }

// Test a segment against the solid expanded by a small numerical tolerance.
// A clipped interval, even a single point, makes this an unsuitable air path.
bool hits(const Solid& solid, const Point& a, const Point& b) {
    double enter = 0, leave = 1;
    auto clip = [&](double start, double end) {
        start += tolerance;
        end += tolerance;
        if (start < 0 && end < 0)
            return false;
        if (start < 0)
            enter = std::max(enter, start / (start - end));
        if (end < 0)
            leave = std::min(leave, start / (start - end));
        return enter <= leave;
    };
    if (solid.planes.isEmpty())
        for (int i = 0; i < 3; ++i) {
            if (!clip(a[i] - solid.low[i], b[i] - solid.low[i]) ||
                !clip(solid.high[i] - a[i], solid.high[i] - b[i]))
                return false;
        }
    for (const auto& plane : solid.planes) {
        if (!clip(plane.signedDistance(a), plane.signedDistance(b)))
            return false;
    }
    return true;
}

// Convex face intersections may include a repeated closing vertex or be only an edge contact.
std::optional<QPointF> interiorPoint(QPolygonF polygon) {
    if (polygon.size() > 1 && polygon.first() == polygon.last())
        polygon.removeLast();
    if (polygon.size() < 3)
        return {};
    QPointF mean;
    for (const auto& p : polygon)
        mean += p;
    mean /= polygon.size();
    double twiceArea = 0;
    for (qsizetype i = 0; i < polygon.size(); ++i)
        twiceArea += cross(polygon[i] - mean, polygon[(i + 1) % polygon.size()] - mean);
    if (std::abs(twiceArea) <= tolerance * tolerance)
        return {};
    return mean;
}

struct Crossing {
    Point point;
    double order; // Later pointfile crossing, or shorter exterior probe when estimating.
};

struct Mouth {
    int passage;
    Point inside;
    Point normal{};
    std::array<Point, 4> rim{};
    Box bounds{};
    int air = -1;
    std::optional<Crossing> exit;
    bool joined = false;
};

std::optional<Point> sharedOpening(const Mouth& a, const Mouth& b) {
    if (a.passage == b.passage)
        return {};
    for (int axis = 0; axis < 3; ++axis)
        if (a.bounds.high[axis] + tolerance < b.bounds.low[axis] ||
            b.bounds.high[axis] + tolerance < a.bounds.low[axis])
            return {};
    auto distance = [&](const Point& p) {
        double d = 0;
        for (int k = 0; k < 3; ++k)
            d += a.normal[k] * (p[k] - a.rim[0][k]);
        return d;
    };
    for (const auto& p : b.rim)
        if (std::abs(distance(p)) > tolerance)
            return {};
    if (distance(a.inside) * distance(b.inside) >= 0)
        return {};
    int h = 0;
    for (int k = 1; k < 3; ++k)
        if (std::abs(a.normal[k]) > std::abs(a.normal[h]))
            h = k;
    const int u = (h + 1) % 3, v = (h + 2) % 3;
    auto project = [&](const Mouth& m) {
        QPolygonF polygon;
        for (const auto& p : m.rim)
            polygon << QPointF(p[u], p[v]);
        return polygon;
    };
    const auto center = interiorPoint(project(a).intersected(project(b)));
    if (!center)
        return {};
    Point p = a.rim[0];
    p[u] = center->x();
    p[v] = center->y();
    p[h] -= distance(p) / a.normal[h];
    return p;
}

struct Gap {
    const Plane& lower;
    const Plane& upper;
    int h;
    int u() const { return (h + 1) % 3; }
    int v() const { return (h + 2) % 3; }
    QPointF project(const Point& p) const { return {p[u()], p[v()]}; }
    QPolygonF footprint(const Plane& face) const {
        QPolygonF polygon;
        for (const auto& p : face.vertices)
            polygon << QPointF(p[u()], p[v()]);
        return polygon;
    }
    double height(const Plane& plane, QPointF p) const {
        return plane.anchor[h] - (plane.inward[u()] * (p.x() - plane.anchor[u()]) +
                                  plane.inward[v()] * (p.y() - plane.anchor[v()])) /
                                     plane.inward[h];
    }
    Point middle(QPointF p) const {
        Point result{};
        result[u()] = p.x();
        result[v()] = p.y();
        result[h] = std::midpoint(height(lower, p), height(upper, p));
        return result;
    }
    Mouth makeMouth(int passage, const Point& inside, QPointF a, QPointF b) const {
        Mouth mouth{passage, inside};
        const auto edge = b - a;
        const double length = std::hypot(edge.x(), edge.y());
        mouth.normal[u()] = -edge.y() / length;
        mouth.normal[v()] = edge.x() / length;
        for (int k = 0; k < 4; ++k) {
            const auto xy = (k == 0 || k == 3) ? a : b;
            auto& p = mouth.rim[k];
            p[u()] = xy.x();
            p[v()] = xy.y();
            p[h] = height(k < 2 ? lower : upper, xy);
            for (int j = 0; j < 3; ++j) {
                mouth.bounds.low[j] = k ? std::min(mouth.bounds.low[j], p[j]) : p[j];
                mouth.bounds.high[j] = k ? std::max(mouth.bounds.high[j], p[j]) : p[j];
            }
        }
        return mouth;
    }
    bool inAir(const Point& p) const {
        const double lo = -lower.signedDistance(p);
        const double hi = -upper.signedDistance(p);
        return lo > tolerance && hi > tolerance && lo + hi <= narrowGap;
    }

    // The BSP line can simplify the route on either side. Verify the crossing on the mouth plane itself.
    std::optional<Crossing> crossing(QPointF a, QPointF b, QPointF center, const QList<Point>& route) const {
        const auto edge = b - a;
        const double side = cross(edge, center - a);
        if (std::abs(side) < tolerance)
            return {};
        for (qsizetype i = route.size() - 1; i > 0; --i) {
            const double from = cross(edge, project(route[i - 1]) - a) / side;
            const double to = cross(edge, project(route[i]) - a) / side;
            if (from < -1e-6 || to > 1e-6 || from - to < 1e-6)
                continue;
            const Point p = interpolate(route[i - 1], route[i], std::clamp(from / (from - to), 0., 1.));
            const double along = QPointF::dotProduct(project(p) - a, edge) / QPointF::dotProduct(edge, edge);
            if (along > 0 && along < 1 && inAir(p))
                return Crossing{p, double(i - 1) + std::clamp(from / (from - to), 0., 1.)};
        }
        return {};
    }
};
} // namespace

std::optional<Point> slitOpening(const QList<Solid>& solids, const std::function<int(const Point&)>& component,
                                 int exterior, const QSet<int>& starts, const QList<Point>& route) {
    QList<const Plane*> slopes;
    for (const auto& solid : solids) {
        for (const auto& f : solid.planes) {
            int active = 0;
            for (int a = 0; a < 3; ++a)
                active += std::abs(f.inward[a]) > 1e-7;
            if (active >= 2)
                slopes << &f;
        }
    }
    int pairBudget = 250000, pathBudget = 2000000;
    auto clear = [&](const Point& a, const Point& b) {
        for (const auto& solid : solids) {
            if (--pathBudget < 0 || hits(solid, a, b))
                return false;
        }
        return true;
    };
    QList<Mouth> mouths;
    int passages = 0;
    for (qsizetype i = 0; i < slopes.size(); ++i) {
        const auto& first = *slopes[i];
        int h = 0;
        for (int a = 1; a < 3; ++a)
            if (std::abs(first.inward[a]) > std::abs(first.inward[h]))
                h = a;
        for (qsizetype j = i + 1; j < slopes.size(); ++j) {
            if (--pairBudget < 0 || pathBudget <= 0)
                return {};
            const auto& second = *slopes[j];
            const double alignment =
                std::inner_product(first.inward.begin(), first.inward.end(), second.inward.begin(), 0.);
            if (alignment > -0.99 || std::abs(second.inward[h]) < 0.1)
                continue;
            const Gap gap{first, second, h};
            const auto lhs = gap.footprint(first), rhs = gap.footprint(second);
            if (!lhs.boundingRect().intersects(rhs.boundingRect()))
                continue;
            auto footprint = lhs.intersected(rhs);
            const auto center = interiorPoint(footprint);
            if (!center)
                continue;
            const auto inside = gap.middle(*center);
            if (!gap.inAir(inside))
                continue;
            // Negative IDs distinguish passage interiors from the grid's air component IDs.
            const int node = -(++passages);
            for (qsizetype k = 0; k < footprint.size(); ++k) {
                const auto a = footprint[k], b = footprint[(k + 1) % footprint.size()];
                if (QPointF::dotProduct(b - a, b - a) < tolerance * tolerance)
                    continue;
                const Point mouth = gap.middle((a + b) / 2);
                if (!gap.inAir(mouth))
                    continue;
                const double length =
                    std::hypot(mouth[0] - inside[0], mouth[1] - inside[1], mouth[2] - inside[2]);
                if (length < tolerance)
                    continue;
                auto contact = gap.makeMouth(node, inside, a, b);
                // The true mouth can lie inside a slanted solid's broad bounding box.
                // Continue along its midplane until reaching ordinary air; check the entire link.
                for (double distance = 0.01; distance <= 4096; distance *= 2) {
                    const auto probe = interpolate(inside, mouth, 1 + distance / length);
                    if (!clear(inside, probe))
                        break;
                    const int id = component(probe);
                    if (id < 0)
                        continue;
                    contact.air = id;
                    if (id == exterior) {
                        if (route.isEmpty())
                            contact.exit = Crossing{mouth, -distance};
                        else {
                            if (pathBudget < route.size())
                                return {};
                            pathBudget -= int(route.size());
                            if (auto p = gap.crossing(a, b, *center, route);
                                p && clear(inside, p->point) && clear(p->point, probe))
                                contact.exit = p;
                        }
                    }
                    break;
                }
                // Bound the extra storage as well as the subsequent pair and segment checks.
                if (mouths.size() >= 32768)
                    return {};
                mouths.append(std::move(contact));
            }
        }
    }
    // An adjoining pair must share positive opening area AND both centers must reach
    // the same point without touching a world solid. Overlapping bounds alone are insufficient.
    std::sort(mouths.begin(), mouths.end(),
              [](const Mouth& a, const Mouth& b) { return a.bounds.low[0] < b.bounds.low[0]; });
    QHash<int, QList<int>> links;
    auto connect = [&](int a, int b) {
        links[a].append(b);
        links[b].append(a);
    };
    int joinBudget = 500000;
    for (qsizetype i = 0; i < mouths.size(); ++i) {
        auto& a = mouths[i];
        for (qsizetype j = i + 1; j < mouths.size(); ++j) {
            auto& b = mouths[j];
            if (b.bounds.low[0] > a.bounds.high[0] + tolerance)
                break;
            if (--joinBudget < 0 || pathBudget <= 0)
                return {};
            auto joint = sharedOpening(a, b);
            if (!joint || !clear(a.inside, *joint) || !clear(b.inside, *joint))
                continue;
            a.joined = b.joined = true;
            connect(a.passage, b.passage);
        }
    }
    for (const auto& mouth : mouths)
        if (!mouth.joined && mouth.air >= 0 && mouth.air != exterior)
            connect(mouth.passage, mouth.air);
    // Never expand the exterior component: it would make unrelated blind openings reachable.
    auto reachable = starts;
    auto queue = starts.values();
    for (qsizetype head = 0; head < queue.size(); ++head) {
        const auto found = links.constFind(queue[head]);
        if (found == links.cend())
            continue;
        for (int next : *found)
            if (!reachable.contains(next)) {
                reachable.insert(next);
                queue.append(next);
            }
    }
    std::optional<Crossing> last;
    for (const auto& mouth : mouths)
        if (!mouth.joined && mouth.exit && reachable.contains(mouth.passage) &&
            (!last || mouth.exit->order > last->order))
            last = mouth.exit;
    if (last)
        return last->point;
    return {};
}
} // namespace gams::leak
