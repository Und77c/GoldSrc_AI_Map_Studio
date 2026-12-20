#include "primitive_profile.h"
#include "terrain_seam.h"
#include "draft.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <set>
#include <tuple>
#include <vector>

namespace gams {
namespace {
using Point = PrimitivePoint;
Point difference(Point a, Point b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point cross(Point a, Point b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double dot(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

PrimitiveSolid prism(const PrimitiveFace& base, int axis, double end = 1) {
    auto top = base;
    for (auto& p : top)
        p[axis] = end;
    PrimitiveSolid solid{base, top};
    for (int i = 0; i < base.size(); ++i) {
        const auto j = (i + 1) % base.size();
        solid.append({base[i], top[i], top[j], base[j]});
    }
    return solid;
}

PrimitiveSolid sphere(int sides, int axis) {
    // Use the requested count at the equator. Shorter rings towards the poles
    // also refine the side profile while keeping a 32-segment sphere within 128 faces.
    const int h = (axis + 1) % 3, v = (axis + 2) % 3;
    auto ring = [&](int count, double latitude, double phase) {
        PrimitiveFace points;
        for (int i = 0; i < count; ++i) {
            const double angle = 2 * std::numbers::pi * (i + phase) / count;
            Point p{};
            p[h] = std::cos(latitude) * std::cos(angle);
            p[v] = std::cos(latitude) * std::sin(angle);
            p[axis] = std::sin(latitude);
            points.append(p);
        }
        return points;
    };
    const auto equator = ring(sides, 0, 0);
    PrimitiveSolid solid;
    for (int sign : {-1, 1}) {
        auto base = equator;
        double basePhase = 0;
        const int layers = sides >= 20 ? 2 : sides >= 6 ? 1 : 0;
        for (int layer = 1; layer <= layers; ++layer) {
            const int count = layers == 1 ? sides / 2 : layer == 1 ? sides / 2 - sides / 6 : sides / 6;
            // Stagger successive rings so each connecting face is a triangle.
            const double phase = layer * std::numbers::sqrt2 / 8;
            const auto next = ring(count, sign * layer * std::numbers::pi / (2 * (layers + 1)), phase);
            // In order of edge-normal angle, join each edge to the supporting
            // vertex of the other ring. This keeps the belt convex with uneven counts.
            const int n = int(base.size());
            int i = 0, j = 0;
            while (i < n || j < count) {
                const double a = (i + .5 + basePhase) / n, b = (j + .5 + phase) / count;
                PrimitiveFace face{base[i % n], next[j % count]};
                if (j < count && (i == n || b < a)) {
                    ++j;
                    face.append(next[j % count]);
                } else {
                    ++i;
                    face.append(base[i % n]);
                }
                solid.append(face);
            }
            base = next;
            basePhase = phase;
        }
        Point pole{};
        pole[axis] = sign;
        for (int i = 0; i < base.size(); ++i)
            solid.append({base[i], pole, base[(i + 1) % base.size()]});
    }
    Point low{1, 1, 1}, high{-1, -1, -1};
    for (const auto& face : solid)
        for (const auto& p : face)
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], p[k]);
                high[k] = std::max(high[k], p[k]);
            }
    for (auto& face : solid)
        for (auto& p : face)
            for (int k = 0; k < 3; ++k)
                p[k] = (p[k] - low[k]) / (high[k] - low[k]);
    return solid;
}

QList<PrimitiveSolid> unitGeometry(BrushPrimitive shape, int drawAxis, int sides, quint32 seed) {
    const int axis = shape == BrushPrimitive::Wedge ? (drawAxis == 0 ? 0 : 1) : drawAxis;
    const int h = (axis + 1) % 3, v = (axis + 2) % 3;
    auto vertex = [=](double u, double w, double d = 0.) {
        Point p{};
        p[h] = u;
        p[v] = w;
        p[axis] = d;
        return p;
    };
    if (shape == BrushPrimitive::Sphere)
        return {sphere(sides, axis)};
    if (shape == BrushPrimitive::Block) {
        PrimitiveSolid solid;
        for (int dim = 0; dim < 3; ++dim)
            for (double side : {0., 1.}) {
                Point a{};
                a[dim] = side;
                auto b = a, c = a;
                b[(dim + 1) % 3] = 1;
                c[(dim + 2) % 3] = 1;
                auto corner = b;
                corner[(dim + 2) % 3] = 1;
                solid.append({a, b, corner, c});
            }
        return {solid};
    }
    if (shape == BrushPrimitive::Wedge) {
        return {prism({vertex(0, 0), vertex(1, v == 2 ? 0 : 1), vertex(v == 2 ? 1 : 0, 1)}, axis)};
    }
    if (shape == BrushPrimitive::Arch) {
        // A half ellipse in the drawing plane, with the opening towards its lower edge.
        auto arc = [&](int i, double radius) {
            const double theta = std::numbers::pi * i / sides;
            const double peak = std::sin(std::numbers::pi * (sides / 2) / sides);
            const double x = .5 + .5 * radius * std::cos(theta);
            const double y = i == sides ? 0. : radius * std::sin(theta) / peak;
            return h < v ? vertex(x, y) : vertex(y, x);
        };
        QList<PrimitiveSolid> pieces;
        for (int i = 0; i < sides; ++i)
            pieces.append(prism({arc(i, 1), arc(i + 1, 1), arc(i + 1, .625), arc(i, .625)}, axis));
        return pieces;
    }
    // A rotated, unevenly spaced convex ring separates the two rock tips.
    const bool vary = shape == BrushPrimitive::Rock && seed;
    double phase = .4, rotation = 0., tiltH = .26, tiltV = .1;
    double topH = .62, topV = .39, bottomH = .36, bottomV = .58;
    if (vary) {
        std::mt19937 generator(seed);
        auto sample = [&] { return double(generator()) / 4294967296.; };
        phase = 2 * std::numbers::pi * sample();
        rotation = std::numbers::pi * sample();
        tiltH = .6 * (sample() - .5);
        tiltV = .6 * (sample() - .5);
        topH = .33 + .34 * sample();
        topV = .33 + .34 * sample();
        bottomH = .33 + .34 * sample();
        bottomV = .33 + .34 * sample();
    }
    PrimitiveFace ring;
    double minH = 1, maxH = -1, minV = 1, maxV = -1;
    for (int i = 0; i < sides; ++i) {
        double angle = 2 * std::numbers::pi * i / sides;
        if (shape == BrushPrimitive::Rock)
            angle += rotation + .29 * std::sin(2 * angle + phase);
        const double x = std::cos(angle), y = std::sin(angle);
        ring.append(vertex(x, y));
        minH = std::min(minH, x);
        maxH = std::max(maxH, x);
        minV = std::min(minV, y);
        maxV = std::max(maxV, y);
    }
    for (auto& p : ring) {
        p[h] = (p[h] - minH) / (maxH - minH);
        p[v] = (p[v] - minV) / (maxV - minV);
        if (shape == BrushPrimitive::Rock)
            p[axis] = vary ? .5 + tiltH * (p[h] - .5) + tiltV * (p[v] - .5) : .35 + .26 * p[h] + .1 * p[v];
    }
    if (shape == BrushPrimitive::Cylinder)
        return {prism(ring, axis)};
    const bool rock = shape == BrushPrimitive::Rock;
    const Point tip = rock ? vertex(topH, topV, 1) : vertex(.5, .5, 1);
    const Point foot = vertex(bottomH, bottomV, 0);
    PrimitiveSolid solid;
    if (!rock)
        solid.append(ring);
    for (int i = 0; i < sides; ++i) {
        const auto& next = ring[(i + 1) % sides];
        solid.append({ring[i], tip, next});
        if (rock)
            solid.append({ring[i], next, foot});
    }
    return {solid};
}

// Offset two copies of a convex outline and slice a different corner off each end.
PrimitiveSolid cutRock(const Point& size, int drawAxis, int sides, bool integerPoints, quint32 seed) {
    std::mt19937 generator(seed);
    auto sample = [&] { return double(generator()) / 4294967296.; };
    const int depth = (drawAxis + 1 + int(generator() % 2)) % 3;
    const int h = (depth + 1) % 3, v = (depth + 2) % 3;
    const double rotation = 2 * std::numbers::pi * sample();
    const double lean = 1.1 * (sample() - .5);
    const int first = int(sample() * sides), opposite = (first + sides / 2) % sides;
    int divisor = 2 + int(generator() % 2);
    const double widthH = .72 + .21 * sample(), widthV = .72 + .21 * sample();
    PrimitiveFace outline;
    Point minimum{2,2,2}, maximum{-2,-2,-2};
    for (int i = 0; i < sides; ++i) {
        const double angle = rotation + 2 * std::numbers::pi * (i + .44 * (sample() - .5)) / sides;
        Point p{};
        p[h] = std::cos(angle) + lean * std::sin(angle);
        p[v] = std::sin(angle);
        outline.append(p);
        for (int axis : {h,v}) {
            minimum[axis] = std::min(minimum[axis], p[axis]);
            maximum[axis] = std::max(maximum[axis], p[axis]);
        }
    }
    auto snap = [integerPoints](double x) { return integerPoints ? std::round(x) : x; };
    // A common scale ratio keeps every broad side planar even after grid snapping.
    auto ringSpan = [&](int axis) {
        const double gridLimit = size[axis] / divisor;
        const double width = axis == h ? widthH : widthV;
        return integerPoints ? std::min(std::floor(gridLimit),snap(gridLimit * width)) : gridLimit * width;
    };
    auto ringStep = [&](const Point& p, int axis, double span) {
        return snap((p[axis] - minimum[axis]) / (maximum[axis] - minimum[axis]) * span);
    };
    if (integerPoints) {
        // A coarse lattice can flatten small facets. Use the full grid when it preserves more corners.
        const double sh = ringSpan(h), sv = ringSpan(v);
        for (int i = 0; i < sides; ++i) {
            const auto &a = outline[i], &b = outline[(i+1)%sides], &c = outline[(i+2)%sides];
            const double bx = ringStep(b,h,sh), by = ringStep(b,v,sv);
            if ((bx-ringStep(a,h,sh))*(ringStep(c,v,sv)-by) <= (by-ringStep(a,v,sv))*(ringStep(c,h,sh)-bx)) {
                divisor = 1;
                break;
            }
        }
    }
    const int numerator = std::max(1,divisor - 1);
    Point span{};
    span[h] = ringSpan(h);
    span[v] = ringSpan(v);
    PrimitiveFace nearRing, farRing;
    for (const auto& p : outline) {
        Point near{}, far{};
        far[depth] = 1.;
        for (int axis : {h,v}) {
            const double step = ringStep(p,axis,span[axis]);
            const bool leansPositive = outline[first][axis] >= outline[opposite][axis];
            const double nearStart = leansPositive ? 0. : size[axis] - divisor * span[axis];
            const double farStart = leansPositive ? size[axis] - numerator * span[axis] : 0.;
            near[axis] = (nearStart + divisor * step) / size[axis];
            far[axis] = (farStart + numerator * step) / size[axis];
        }
        nearRing.append(near);
        farRing.append(far);
    }
    auto front = nearRing, back = farRing;
    const bool cutFront = sides >= 4, cutBack = sides >= 5;
    if (cutFront) front.removeAt(first);
    if (cutBack) back.removeAt(opposite);
    PrimitiveSolid faces{front, back};
    for (int i = 0; i < sides; ++i) {
        const int j = (i + 1) % sides;
        PrimitiveFace side;
        if (!cutFront || i != first) side.append(nearRing[i]);
        if (!cutFront || j != first) side.append(nearRing[j]);
        if (!cutBack || j != opposite) side.append(farRing[j]);
        if (!cutBack || i != opposite) side.append(farRing[i]);
        faces.append(side);
    }
    const auto previous = [sides](int i) { return (i + sides - 1) % sides; };
    if (cutFront) faces.append({nearRing[previous(first)], farRing[first], nearRing[(first+1)%sides]});
    if (cutBack) faces.append({farRing[previous(opposite)], nearRing[opposite], farRing[(opposite+1)%sides]});
    return faces;
}

// Return the perimeter of a supporting plane, dropping points inside a flat face or along its edges.
PrimitiveFace hullFace(PrimitiveFace points, const Point& normal) {
    if (points.size() == 3) return points;
    int drop = 0;
    for (int k = 1; k < 3; ++k)
        if (std::abs(normal[k]) > std::abs(normal[drop])) drop = k;
    const int h = (drop+1)%3, v = (drop+2)%3;
    std::sort(points.begin(),points.end(),[=](const Point& a,const Point& b) {
        return std::tie(a[h],a[v]) < std::tie(b[h],b[v]);
    });
    auto half = [=](auto first, auto last) {
        PrimitiveFace chain;
        for (; first != last; ++first) {
            while (chain.size() >= 2) {
                const auto ab = difference(chain.last(),chain[chain.size()-2]);
                const auto bc = difference(*first,chain.last());
                if (ab[h]*bc[v] - ab[v]*bc[h] > 0.) break;
                chain.removeLast();
            }
            chain.append(*first);
        }
        chain.removeLast();
        return chain;
    };
    return half(points.cbegin(),points.cend()) + half(points.crbegin(),points.crend());
}

PrimitiveSolid stoneHull(const PrimitiveFace& points) {
    PrimitiveSolid faces;
    std::set<std::vector<int>> emitted;
    for (int a=0; a<points.size(); ++a) for (int b=a+1; b<points.size(); ++b) for (int c=b+1; c<points.size(); ++c) {
        const auto n = cross(difference(points[b],points[a]),difference(points[c],points[a]));
        const double length = std::sqrt(dot(n,n));
        if (length < 1.e-15) continue;
        const double tolerance = length * 1.e-10;
        bool positive = false, negative = false;
        for (int i=0; i<points.size(); ++i) {
            const double distance = dot(n,difference(points[i],points[a]));
            if (distance > tolerance) positive = true;
            else if (distance < -tolerance) negative = true;
            if (positive && negative) break;
        }
        if (positive == negative) continue;
        std::vector<int> onPlane;
        for (int i=0; i<points.size(); ++i)
            if (std::abs(dot(n,difference(points[i],points[a]))) <= tolerance) onPlane.push_back(i);
        if (!emitted.insert(onPlane).second) continue;
        PrimitiveFace face;
        for (int i : onPlane) face.append(points[i]);
        faces.append(hullFace(face,n));
    }
    return faces;
}

PrimitiveSolid boulderGeometry(Point low, Point high, int drawAxis, int sides, bool integerPoints, quint32 seed) {
    std::mt19937 rng(seed);
    auto sample = [&] { return double(rng()) / 4294967296.; };
    PrimitiveFace directions, cloud;
    Point minimum{2,2,2}, maximum{-2,-2,-2};
    const double lean = .50 * (sample() - .5);
    // Spread points over the entire stone. Later samples fill the gaps between earlier ones.
    for (int i=0; i<sides+3; ++i) {
        Point direction{};
        double best = -1.;
        for (int attempt=0; attempt<16; ++attempt) {
            const double z = 2.*sample()-1., angle = 2.*std::numbers::pi*sample();
            const double horizontal = std::sqrt(1.-z*z);
            const Point candidate{horizontal*std::cos(angle),horizontal*std::sin(angle),z};
            double gap = 2.;
            for (const auto& previous : directions) gap = std::min(gap,1.-dot(candidate,previous));
            if (gap > best) { direction = candidate; best = gap; }
        }
        directions.append(direction);
        const double radius = .78 + .28*sample();
        Point p{};
        for (int k=0; k<3; ++k) p[(drawAxis+1+k)%3] = radius*direction[k];
        p[0] += lean*p[2];
        p[2] = std::max(-.58,p[2]); // A broken lower face gives some stones a resting surface.
        cloud.append(p);
        for (int k=0; k<3; ++k) {
            minimum[k] = std::min(minimum[k],p[k]);
            maximum[k] = std::max(maximum[k],p[k]);
        }
    }
    PrimitiveFace points;
    for (auto p : cloud) {
        for (int k=0; k<3; ++k) {
            p[k] = low[k] + (high[k]-low[k])*(p[k]-minimum[k])/(maximum[k]-minimum[k]);
            if (integerPoints) p[k] = std::round(p[k]);
        }
        if (!points.contains(p)) points.append(p);
    }
    return stoneHull(points);
}

// Unit-space room shell. Thickness and doorway dimensions are measured in map units.
QList<PrimitiveSolid> houseGeometry(const Point& size) {
    const double tx = 16 / size[0], ty = 16 / size[1], tz = 16 / size[2];
    const double left = .5 - 32 / size[0], right = .5 + 32 / size[0];
    const double lintel = tz + 96 / size[2];
    auto box = [](Point lo, Point hi) {
        auto solid = prism({{lo[0], lo[1], 0}, {hi[0], lo[1], 0},
                            {hi[0], hi[1], 0}, {lo[0], hi[1], 0}}, 2);
        for (auto& face : solid)
            for (auto& p : face)
                p[2] = p[2] == 0 ? lo[2] : hi[2];
        return solid;
    };
    return {box({0,0,0}, {1,1,tz}), box({0,0,1-tz}, {1,1,1}),
            box({0,0,tz}, {tx,1,1-tz}), box({1-tx,0,tz}, {1,1,1-tz}),
            box({tx,1-ty,tz}, {1-tx,1,1-tz}),
            box({tx,0,tz}, {left,ty,1-tz}), box({right,0,tz}, {1-tx,ty,1-tz}),
            box({left,0,lintel}, {right,ty,1-tz})};
}

// Adjacent deck segments share their entire end face. The longer horizontal axis spans the bridge.
QList<PrimitiveSolid> bridgeGeometry(const Point& size, int sides) {
    const int span = size[0] >= size[1] ? 0 : 1;
    auto vertex = [=](int i, double thickness) {
        const double along = double(i) / sides;
        const double peak = double(sides / 2) * (sides - sides / 2);
        Point p{};
        p[span] = along;
        p[2] = .75 * i * (sides - i) / peak + thickness;
        return p;
    };
    QList<PrimitiveSolid> solids;
    for (int i = 0; i < sides; ++i)
        solids.append(prism({vertex(i, 0), vertex(i + 1, 0),
                             vertex(i + 1, .25), vertex(i, .25)}, 1 - span));
    return solids;
}

struct TerrainVertex { Point top{}, bottom{}; };

PrimitiveSolid terrainColumn(const TerrainVertex& first, const TerrainVertex& second, const TerrainVertex& third) {
    const auto &a = first.top, &b = second.top, &c = third.top;
    const auto &x = first.bottom, &y = second.bottom, &z = third.bottom;
    return {{a,b,c}, {x,y,z}, {a,b,y,x}, {b,c,z,y}, {c,a,x,z}};
}

QList<PrimitiveSolid> terrainGeometry(BrushPrimitive shape, const Point& size, int segments, quint32 seed) {
    const bool cliff = shape == BrushPrimitive::Cliff;
    const int along = size[0] >= size[1] ? 0 : 1;
    constexpr int bands = 4;
    // Shared stations keep neighbouring triangular brushes joined after grid snapping.
    QList<std::array<TerrainVertex,bands+1>> stations(segments+1);
    const auto phase = terrainPhases(seed);
    double minBase = 2., maxBase = -2.;
    double peak = 0;
    for (int i = 0; i <= segments; ++i) {
        const double u = double(i) / segments;
        const auto profile = terrainSectionProfile(cliff,u,phase,false);
        for (int j = 0; j <= bands; ++j) {
            const double v = double(j) / bands;
            const double across = v + (j > 0 && j < bands ? profile.ridgeOffset : 0.);
            const double height = profile.heights[j];
            auto& vertex = stations[i][j];
            auto& point = vertex.top;
            point[along] = u;
            point[1-along] = across;
            point[2] = height;
            peak = std::max(peak,height);
            vertex.bottom = point;
            double base = seed ? std::sin(9*u + 2*v + phase[4]) + .45 * std::cos(16*u - 4*v + phase[5]) : 0.;
            vertex.bottom[2] = base;
            minBase = std::min(minBase,base);
            maxBase = std::max(maxBase,base);
        }
    }
    for (auto& station : stations)
        for (auto& vertex : station) {
            const double relief = seed ? .30 * (vertex.bottom[2] - minBase) / (maxBase - minBase) : 0.;
            vertex.top[2] = relief + (1. - relief) * vertex.top[2] / peak;
            vertex.bottom[2] = 0.;
        }
    QList<PrimitiveSolid> solids;
    for (int i = 0; i < segments; ++i) for (int j = 0; j < bands; ++j) {
        const auto &a = stations[i][j], &b = stations[i+1][j];
        const auto &c = stations[i+1][j+1], &d = stations[i][j+1];
        if ((i+j)%2 == 0) {
            solids.append(terrainColumn(a,b,c));
            solids.append(terrainColumn(a,c,d));
        } else {
            solids.append(terrainColumn(a,b,d));
            solids.append(terrainColumn(b,c,d));
        }
    }
    return solids;
}

// Rounding a flat ellipse can put three successive corners on the same
// line. Keep its extent and segment count, adjusting only a weak turn.
void stabilizeCylinder(PrimitiveSolid& solid, int axis, const Point& low, const Point& high) {
    auto ring = solid.first();
    const int count = int(ring.size());
    const int h = (axis + 1) % 3, v = (axis + 2) % 3;
    auto turns = [&](int i) {
        const auto a = difference(ring[i], ring[(i + count - 1) % count]);
        const auto b = difference(ring[(i + 1) % count], ring[i]);
        return cross(a, b)[axis] > .01 * std::sqrt(dot(a, a) * dot(b, b));
    };
    bool changed = false;
    for (int i = 0; i < count; ++i) {
        if (turns(i))
            continue;
        const auto original = ring[i];
        for (int dim : {h, v}) {
            if (original[dim] == low[dim] || original[dim] == high[dim])
                continue;
            for (int step : {-1, 1}) {
                ring[i][dim] += step;
                if (turns(i) && turns((i + 1) % count) && turns((i + count - 1) % count))
                    break;
                ring[i] = original;
            }
            if (ring[i] != original) {
                changed = true;
                break;
            }
        }
    }
    if (changed)
        solid = prism(ring, axis, high[axis]);
}

bool orientConvexFaces(PrimitiveSolid& solid) {
    std::set<Point> points;
    for (const auto& face : solid)
        points.insert(face.begin(), face.end());
    for (auto& face : solid) {
        const auto a = face[0];
        const auto n = cross(difference(face[1], a), difference(face[2], a));
        const double length = std::sqrt(dot(n, n));
        if (length == 0)
            return false;
        int insideSign = 0;
        for (const auto& p : points) {
            const double distance = dot(n, difference(p, a)) / length;
            if (face.contains(p)) {
                if (std::abs(distance) > 1e-8)
                    return false;
            } else {
                if (std::abs(distance) < 1e-10)
                    return false;
                const int sign = distance > 0 ? 1 : -1;
                if (insideSign && insideSign != sign)
                    return false;
                insideSign = sign;
            }
        }
        if (!insideSign)
            return false;
        for (int i = 0; i < face.size(); ++i) {
            const auto& b = face[(i + 1) % face.size()];
            const auto& c = face[(i + 2) % face.size()];
            if (dot(n, cross(difference(b, face[i]), difference(c, b))) <= 0)
                return false;
        }
        if (insideSign < 0)
            std::reverse(face.begin() + 1, face.end());
    }
    return true;
}
} // namespace

bool terrainStripJoined(const QList<PrimitiveSolid>& solids, qsizetype spans, bool closed) {
    if (spans <= 0 || solids.size() % 8 || solids.size() / 8 != spans)
        return false;
    // The full side must coincide, including the crest. Its winding is opposite in the neighbour.
    auto shareSide = [](const PrimitiveSolid& a, const PrimitiveSolid& b) {
        for (const auto& face : a) {
            if (face.size() != 4) continue;
            for (const auto& other : b) {
                if (other.size() != 4) continue;
                const auto start = other.indexOf(face[0]);
                if (start >= 0 && face[1] == other[(start + 3) % 4] &&
                    face[2] == other[(start + 2) % 4] && face[3] == other[(start + 1) % 4])
                    return true;
            }
        }
        return false;
    };
    for (qsizetype span = 0; span < spans; ++span) {
        for (int band = 0; band < 4; ++band) {
            const auto first = 8 * span + 2 * band;
            if (!shareSide(solids[first], solids[first + 1])) return false;
            if (band < 3 && !shareSide(solids[first + 1], solids[first + 2])) return false;
            if (span + 1 < spans || closed) {
                // Alternating diagonals decide which triangle touches each cross section.
                const auto next = (span + 1) % spans;
                const auto endPiece = first + (span + band) % 2;
                const auto startPiece = 8 * next + 2 * band + 1 - (next + band) % 2;
                if (!shareSide(solids[endPiece], solids[startPiece])) return false;
            }
        }
    }
    return true;
}

std::array<double,6> terrainPhases(quint32 seed) {
    std::array<double,6> phase{};
    if (seed) {
        std::mt19937 generator(seed);
        for (auto& value : phase) value = 2 * std::numbers::pi * (double(generator()) / 4294967296.);
    }
    return phase;
}

TerrainSectionProfile terrainSectionProfile(bool cliff, double u, const std::array<double,6>& phase, bool closed) {
    // Integer wave counts make closed ridges periodic at the seam.
    const double cycle = 2*std::numbers::pi*u;
    TerrainSectionProfile section;
    section.ridgeOffset = .07*std::sin((closed ? cycle : 8*u)+.3+phase[0]) +
                          .045*std::sin((closed ? 3*cycle : 18*u)+phase[1]);
    const double skyline = .76 + .16*std::sin((closed ? 2*cycle : 11*u)+phase[2]) +
                           .08*std::cos((closed ? 4*cycle : 23*u)+phase[3]);
    constexpr std::array<double,5> cliffHeights{.08,.18,.32,1.,.83};
    for (int j = 0; j < 5; ++j) {
        const double slope = 1.-std::abs(j*.5-1.);
        const double taper = closed ? 1. : std::sin(std::numbers::pi*u);
        section.heights[j] = cliff ? cliffHeights[j]*skyline : .06+taper*slope*skyline;
    }
    return section;
}

const char* primitiveTag(BrushPrimitive shape) {
    switch (shape) {
    case BrushPrimitive::Block: return "block";
    case BrushPrimitive::Wedge: return "wedge";
    case BrushPrimitive::Cylinder: return "cylinder";
    case BrushPrimitive::Cone: return "cone";
    case BrushPrimitive::Sphere: return "sphere";
    case BrushPrimitive::Rock: return "rock";
    case BrushPrimitive::Arch: return "arch";
    case BrushPrimitive::House: return "house";
    case BrushPrimitive::ArchedBridge: return "arched_bridge";
    case BrushPrimitive::Cliff: return "cliff";
    case BrushPrimitive::Mountain: return "mountain";
    }
    return "";
}

Result<QList<PrimitiveSolid>> primitiveGeometry(BrushPrimitive shape, Point low, Point high, int drawAxis,
                                                int sides, bool integerPoints, quint32 seed, RockProfile rockProfile) {
    if (shape < BrushPrimitive::Block || shape > BrushPrimitive::Mountain || drawAxis < 0 || drawAxis > 2)
        return Error{"brush.edit", "未知固体形状或绘制方向。", "MAP"};
    if (shape != BrushPrimitive::Block && shape != BrushPrimitive::Wedge && shape != BrushPrimitive::House &&
        (sides < 3 || sides > 32))
        return Error{"brush.edit", "边数或分段数须在 3 到 32 之间。", "MAP"};
    for (int i = 0; i < 3; ++i) {
        if (integerPoints) {
            low[i] = std::round(low[i]);
            high[i] = std::round(high[i]);
        }
        if (!std::isfinite(float(low[i])) || !std::isfinite(float(high[i])) ||
            !std::isfinite(float(high[i] - low[i])) || float(low[i]) >= float(high[i]))
            return Error{"brush.edit", "固体的坐标必须有限，各边必须有长度。", "MAP"};
    }
    if (shape == BrushPrimitive::Rock && seed && rockProfile == RockProfile::Boulder) {
        auto stone = boulderGeometry(low,high,drawAxis,sides,integerPoints,seed);
        if (stone.size() < 4 || !orientConvexFaces(stone))
            return Error{"brush.edit", "岩石空间不足，请增大绘制范围或减少分段。", "MAP"};
        return QList<PrimitiveSolid>{stone};
    }
    const auto size = difference(high, low);
    QList<PrimitiveSolid> solids;
    if (shape == BrushPrimitive::House) {
        if (size[0] < 128 || size[1] < 96 || size[2] < 144)
            return Error{"brush.edit", "房子至少需要 128 × 96 × 144 单位，以容纳墙体和入口。", "MAP"};
        solids = houseGeometry(size);
    } else if (shape == BrushPrimitive::ArchedBridge) {
        solids = bridgeGeometry(size, sides);
    } else if (shape == BrushPrimitive::Cliff || shape == BrushPrimitive::Mountain) {
        solids = terrainGeometry(shape, size, sides, seed);
    } else {
        if (shape == BrushPrimitive::Rock && seed && rockProfile == RockProfile::Cut)
            solids.append(cutRock(size, drawAxis, sides, integerPoints, seed));
        else
            solids = unitGeometry(shape, drawAxis, sides, seed);
    }
    for (auto& solid : solids) {
        for (auto& face : solid)
            for (auto& p : face)
                for (int i = 0; i < 3; ++i) {
                    p[i] = low[i] + p[i] * (high[i] - low[i]);
                    if (integerPoints)
                        p[i] = std::round(p[i]);
                }
        if (shape == BrushPrimitive::Cylinder && integerPoints)
            stabilizeCylinder(solid, drawAxis, low, high);
        if (!orientConvexFaces(solid))
            return Error{"brush.edit", "固体面重合或无法构成凸体，请增大尺寸或减少分段。", "MAP"};
    }
    if ((shape == BrushPrimitive::Cliff || shape == BrushPrimitive::Mountain) &&
        !terrainStripJoined(solids, sides, false))
        return Error{"brush.edit", "地形分块缺失或接缝未闭合。", "MAP"};
    return solids;
}
} // namespace gams
