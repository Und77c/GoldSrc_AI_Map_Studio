#include "map_leak.h"
#include "sloped_slit.h"
#include <QDir>
#include <QFile>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace gams {
namespace {
using leak::Box;
using leak::Point;
using leak::Solid;
using Index = std::array<int, 3>;
constexpr std::array names{"-X", "+X", "-Y", "+Y", "-Z", "+Z"};

std::optional<Solid> brushBox(const MapBrush& brush) {
    if (brush.region != MapRegion::Known)
        return {};
    Solid box{};
    Index count{};
    for (const auto& face : brush.faces) {
        const auto& p = face.points;
        int a = 0;
        while (a < 3 && (p[0][a] != p[1][a] || p[0][a] != p[2][a]))
            ++a;
        if (a == 3 || count[a] == 2)
            break;
        if (count[a]++ == 0)
            box.low[a] = p[0][a];
        else {
            box.high[a] = std::max(box.low[a], p[0][a]);
            box.low[a] = std::min(box.low[a], p[0][a]);
        }
    }
    if (brush.faces.size() != 6 || count != Index{2, 2, 2}) {
        // Enclose sloped solids conservatively. A path in the remaining air cannot cut the slope.
        QVector3D low, high;

        QList<BrushPolygon> mesh;
        if (!meshBrushPlanes(brush, mesh, low, high))
            return {};
        // Keep the original double-precision planes for clearance tests, especially far from (0,0,0).
        for (qsizetype i = 0; i < mesh.size(); ++i) {
            const auto& p = brush.faces[i].points;
            Point n{};
            for (int a = 0; a < 3; ++a) {
                const int b = (a + 1) % 3, c = (a + 2) % 3;
                n[a] = (p[1][b] - p[0][b]) * (p[2][c] - p[0][c]) - (p[1][c] - p[0][c]) * (p[2][b] - p[0][b]);
            }
            const auto length = std::hypot(n[0], n[1], n[2]);
            if (!(length > 0) || !std::isfinite(length))
                return {};
            for (auto& value : n)
                value /= length;
            box.planes.append({n, p[0], std::move(mesh[i].vertices)});
        }
        for (int a = 0; a < 3; ++a) {
            box.low[a] = std::floor(double(low[a]) * 1024) / 1024;
            box.high[a] = std::ceil(double(high[a]) * 1024) / 1024;
        }
    }
    for (int a = 0; a < 3; ++a)
        if (!(box.low[a] < box.high[a]) || box.low[a] < -65535 || box.high[a] > 65535)
            return {};
    return box;
}

struct Passage {
    int axis, sign;
    Box face;
    Point center() const {
        Point p{};
        for (int a = 0; a < 3; ++a)
            p[a] = std::midpoint(face.low[a], face.high[a]);
        return p;
    }
};

QString position(const Point& p) {
    return QString("(%1, %2, %3)").arg(p[0], 0, 'g', 12).arg(p[1], 0, 'g', 12).arg(p[2], 0, 'g', 12);
}

struct AirGrid {
    std::array<std::vector<double>, 3> edges;
    Index size{}, stride{};
    // -2 solid, -1 unexplored air, otherwise predecessor (the start points to itself).
    std::vector<int> parent;

    int coordinate(int id, int axis) const { return id / stride[axis] % size[axis]; }
    int edgeIndex(int axis, double value) const {
        const auto& e = edges[axis];
        return int(std::lower_bound(e.begin(), e.end(), value) - e.begin());
    }

    bool prepare(const QList<Solid>& boxes) {
        int cells = 1;
        constexpr int maxCells = 1024 * 1024;
        for (int a = 0; a < 3; ++a) {
            auto& e = edges[a];
            for (const auto& box : boxes) {
                e.push_back(box.low[a]);
                e.push_back(box.high[a]);
            }
            std::sort(e.begin(), e.end());
            e.erase(std::unique(e.begin(), e.end()), e.end());
            e.insert(e.begin(), e.front() - 16);
            e.push_back(e.back() + 16);
            size[a] = int(e.size()) - 1;
            stride[a] = cells;
            if (size[a] > maxCells / cells)
                return false;
            cells *= size[a];
        }
        // Eight corner updates per box, then a 3D prefix sum, even for many overlapping solids.
        parent.assign(cells, 0);
        for (const auto& box : boxes) {
            Index lo{}, hi{};
            for (int a = 0; a < 3; ++a) {
                lo[a] = edgeIndex(a, box.low[a]);
                hi[a] = edgeIndex(a, box.high[a]);
            }
            for (int x : {lo[0], hi[0]})
                for (int y : {lo[1], hi[1]})
                    for (int z : {lo[2], hi[2]}) {
                        const bool subtract = ((x == hi[0]) + (y == hi[1]) + (z == hi[2])) % 2;
                        parent[x + y * stride[1] + z * stride[2]] += subtract ? -1 : 1;
                    }
        }
        for (int a = 0; a < 3; ++a)
            for (int id = stride[a]; id < cells; ++id)
                if (coordinate(id, a) != 0)
                    parent[id] += parent[id - stride[a]];
        for (int& value : parent)
            value = value > 0 ? -2 : -1;
        return true;
    }

    int escape(const QList<Point>& starts) {
        std::vector<int> queue;
        for (const auto& start : starts) {
            int id = 0;
            bool inside = true;
            for (int a = 0; a < 3; ++a) {
                const auto& e = edges[a];
                if (start[a] <= e[1] || start[a] >= e[size[a] - 1]) {
                    inside = false;
                    break;
                }
                id += int(std::upper_bound(e.begin(), e.end(), start[a]) - e.begin() - 1) * stride[a];
            }
            if (inside && parent[id] == -1) {
                parent[id] = id;
                queue.push_back(id);
            }
        }
        for (size_t head = 0; head < queue.size(); ++head) {
            const int id = queue[head];
            for (int a = 0; a < 3; ++a) {
                const int pos = coordinate(id, a);
                if (pos == 0 || pos == size[a] - 1)
                    return id;
                for (int sign : {-1, 1}) {
                    const int next = id + sign * stride[a];
                    if (parent[next] != -1)
                        continue;
                    parent[next] = id;
                    queue.push_back(next);
                }
            }
        }
        return -1;
    }

    std::optional<Point> slopedOpening(const QList<Solid>& solids, const QList<Point>& starts,
                                       const QList<Point>& route) const {
        if (std::none_of(solids.begin(), solids.end(), [](const auto& s) { return !s.planes.isEmpty(); }))
            return {};
        // Label the connected air on either side of the conservative brush bounds.
        // Shell padding makes cell 0 an exterior seed regardless of the map orientation.
        std::vector<int> labels(parent.size(), -1);
        std::vector<int> queue;
        for (int seed = 0; seed < int(parent.size()); ++seed) {
            if (parent[seed] == -2 || labels[seed] >= 0)
                continue;
            queue.assign(1, seed);
            labels[seed] = seed;
            for (size_t head = 0; head < queue.size(); ++head) {
                const int id = queue[head];
                for (int a = 0; a < 3; ++a) {
                    const int pos = coordinate(id, a);
                    for (int sign : {-1, 1}) {
                        if (pos + sign < 0 || pos + sign >= size[a])
                            continue;
                        const int next = id + sign * stride[a];
                        if (parent[next] == -2 || labels[next] >= 0)
                            continue;
                        labels[next] = seed;
                        queue.push_back(next);
                    }
                }
            }
        }
        auto component = [&](const Point& p) {
            int id = 0;
            for (int a = 0; a < 3; ++a) {
                const auto& e = edges[a];
                if (p[a] <= e.front() || p[a] >= e.back())
                    return labels[0];
                id += int(std::upper_bound(e.begin(), e.end(), p[a]) - e.begin() - 1) * stride[a];
            }
            return labels[id];
        };
        if (!route.isEmpty()) {
            bool outside = false;
            for (int a = 0; a < 3; ++a)
                outside |= route.last()[a] < edges[a][1] || route.last()[a] > edges[a][size[a] - 1];
            if (!outside || component(route.last()) != labels[0])
                return {};
        }
        QSet<int> reachable;
        for (const auto& p : starts) {
            const int id = component(p);
            if (id >= 0 && id != labels[0])
                reachable.insert(id);
        }
        if (reachable.isEmpty())
            return {};
        return leak::slitOpening(solids, component, labels[0], reachable, route);
    }

    std::vector<unsigned char> bracketedAxes() const {
        // Along the escape path, locate the last passage bounded on both transverse axes.
        // This can be well inside the map bounds when other buildings extend past the hole.
        std::vector<unsigned char> walls(parent.size());
        for (int a = 0; a < 3; ++a) {
            for (int start = 0; start < int(parent.size()); ++start) {
                if (coordinate(start, a))
                    continue;
                int first = size[a], last = -1;
                for (int p = 0; p < size[a]; ++p)
                    if (parent[start + p * stride[a]] == -2) {
                        first = std::min(first, p);
                        last = p;
                    }
                for (int p = first + 1; p < last; ++p)
                    walls[start + p * stride[a]] |= 1 << a;
            }
        }
        return walls;
    }
    static bool leavesPassage(const std::vector<unsigned char>& walls, int from, int to, int axis) {
        const int transverse = 7 ^ (1 << axis);
        return (walls[from] & transverse) == transverse && (walls[to] & transverse) != transverse;
    }
    std::optional<Passage> opening(int outside) const {
        const auto walls = bracketedAxes();
        for (int to = outside; parent[to] != to; to = parent[to]) {
            const int from = parent[to];
            int a = 0;
            while (std::abs(to - from) != stride[a])
                ++a;
            if (!leavesPassage(walls, from, to, a))
                continue;
            Box face{};
            for (int b = 0; b < 3; ++b) {
                const int index = coordinate(from, b);
                face.low[b] = edges[b][index];
                face.high[b] = edges[b][index + 1];
            }
            face.low[a] = face.high[a] = edges[a][coordinate(from, a) + (to > from)];
            return Passage{a, to > from ? 1 : -1, face};
        }
        return {};
    }

    // Walk the actual line segments, including turns on cell boundaries. Only shared faces
    // can furnish a crossing. An edge/corner contact has no unique opening plane.
    std::optional<Point> trace(const QList<Point>& route) const {
        const auto walls = bracketedAxes();
        int previous = -1;
        std::optional<Point> lastExit;
        int budget = 1024 * 1024;
        for (qsizetype i = 1; i < route.size(); ++i) {
            const auto& a = route[i - 1];
            const auto& b = route[i];
            if (a == b)
                continue;
            std::vector<double> cuts{0, 1};
            for (int axis = 0; axis < 3; ++axis) {
                const auto& e = edges[axis];
                const auto start = std::upper_bound(e.begin(), e.end(), std::min(a[axis], b[axis]));
                const auto end = std::lower_bound(e.begin(), e.end(), std::max(a[axis], b[axis]));
                for (auto it = start; it < end; ++it) {
                    if (--budget < 0)
                        return {};
                    cuts.push_back((*it - a[axis]) / (b[axis] - a[axis]));
                }
            }
            std::sort(cuts.begin(), cuts.end());
            for (size_t k = 1; k < cuts.size(); ++k) {
                if (cuts[k] - cuts[k - 1] < 1e-12)
                    continue;
                int id = 0;
                Point cross{};
                for (int axis = 0; axis < 3; ++axis) {
                    const auto& e = edges[axis];
                    const auto mid = std::lerp(a[axis], b[axis], std::midpoint(cuts[k - 1], cuts[k]));
                    if (mid <= e.front() || mid >= e.back())
                        return lastExit;
                    id += int(std::upper_bound(e.begin(), e.end(), mid) - e.begin() - 1) * stride[axis];
                    cross[axis] = std::lerp(a[axis], b[axis], cuts[k - 1]);
                }
                if (parent[id] == -2)
                    return {};
                if (previous >= 0 && previous != id) {
                    for (int axis = 0; axis < 3; ++axis)
                        if (std::abs(id - previous) == stride[axis] &&
                            std::abs(coordinate(id, axis) - coordinate(previous, axis)) == 1 &&
                            leavesPassage(walls, previous, id, axis))
                            lastExit = cross;
                }
                previous = id;
            }
        }
        for (int a = 0; a < 3; ++a)
            if (route.last()[a] < edges[a][1] || route.last()[a] > edges[a][size[a] - 1])
                return lastExit;
        return {}; // A truncated line inside the map cannot confirm an exterior crossing.
    }
};

std::optional<Finding> straightEscape(const QList<Solid>& boxes, const Point& origin) {
    std::array<bool, 6> blocked{};
    for (const auto& box : boxes) {
        for (int a = 0; a < 3; ++a) {
            const auto inside = [&](int b) {
                return origin[b] >= box.low[b] - 1 && origin[b] <= box.high[b] + 1;
            };
            if (!inside((a + 1) % 3) || !inside((a + 2) % 3))
                continue;
            blocked[2 * a] |= box.low[a] <= origin[a] + 1;
            blocked[2 * a + 1] |= box.high[a] >= origin[a] - 1;
        }
    }
    QStringList directions;
    for (int d = 0; d < 6; ++d)
        if (!blocked[d])
            directions << names[d];
    if (directions.isEmpty())
        return {};
    return Finding{"map.possible_leak", "WARNING",
                   "疑似漏图：从出生点沿 " + directions.join(", ") + " 方向到地图外没有遇到笔刷。", "MAP",
                   "修复资源后运行 BSP 确认洞口。"};
}

QList<Solid> collectBoxes(const MapDocument& map) {
    QList<Solid> boxes;
    for (const auto& entity : map.entities()) {
        for (const auto& brush : entity.brushes) {
            auto box = brushBox(brush);
            if (!box)
                return {};
            boxes.append(*box);
        }
    }
    return boxes;
}
} // namespace

std::optional<Finding> estimateMapLeak(const MapDocument& map, const QList<Point>& starts) {
    if (starts.isEmpty())
        return {};
    const auto boxes = collectBoxes(map);
    if (boxes.isEmpty())
        return {};
    AirGrid grid;
    if (!grid.prepare(boxes))
        return straightEscape(boxes, starts.first());
    const int outside = grid.escape(starts);
    if (outside < 0) {
        if (auto p = grid.slopedOpening(boxes, starts, {})) {
            // The displayed point moves less than the clearance required by the segment test.
            for (auto& v : *p)
                v = std::round(v * 10000.) / 10000.;
            return Finding{"map.possible_leak", "WARNING",
                           "疑似漏图：斜缝的估算洞口坐标 " + position(*p) + "。", "MAP",
                           "双击查看斜面之间的开口，修复资源后运行 BSP 确认。"};
        }
        return straightEscape(boxes, starts.first());
    }
    const auto opening = grid.opening(outside);
    if (!opening)
        return Finding{"map.possible_leak", "WARNING",
                       "疑似漏图：找到从出生点到地图外的通路，洞口位置待 BSP 确认。", "MAP",
                       "修复资源后运行 BSP，沿点文件排查。"};
    const auto description =
        QString("疑似漏图：估算洞口坐标 %1，沿 %2 通向地图外。")
            .arg(position(opening->center()), names[2 * opening->axis + (opening->sign > 0)]);
    return Finding{"map.possible_leak", "WARNING", description, "MAP",
                   "双击查看通道出口附近的笔刷，修复资源后重新运行 BSP 确认。"};
}

// Match the BSP marker to this build's continuous LIN route before following that route to the exterior.
QString tracedMapOpening(const QDir& build, QString marker) {
    QFile file(build.filePath("level.lin"));
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
        return {};
    auto parse = [](const QList<QByteArray>& fields, int first) -> std::optional<Point> {
        Point p;
        for (int a = 0; a < 3; ++a) {
            bool ok;
            p[a] = fields[first + a].toDouble(&ok);
            if (!ok || !std::isfinite(p[a]) || std::abs(p[a]) > 131072)
                return {};
        }
        return p;
    };
    auto close = [](const Point& a, const Point& b, double epsilon) {
        for (int i = 0; i < 3; ++i)
            if (std::abs(a[i] - b[i]) > epsilon)
                return false;
        return true;
    };
    const auto components = marker.remove('(').remove(')').toLatin1().split(',');
    if (components.size() != 3)
        return {};
    const auto marked = parse(components, 0);
    if (!marked)
        return {};
    QList<Point> route;
    bool foundMarker = false;
    while (!file.atEnd() && route.size() < 65536) {
        const auto fields = file.readLine(512).simplified().split(' ');
        if (fields.size() != 7 || fields[3] != "-")
            return {};
        const auto a = parse(fields, 0), b = parse(fields, 4);
        if (!a || !b || (!route.isEmpty() && !close(route.last(), *a, 0.001)))
            return {};
        if (route.isEmpty())
            route << *a;
        route << *b;
        foundMarker |= close(route.last(), *marked, 0.01);
    }
    if (!file.atEnd() || !foundMarker || route.size() < 2)
        return {};
    const auto map = MapDocument::read(build.filePath("level.map"));
    if (!map || map.value().region() != MapRegion::Known)
        return {};
    const auto boxes = collectBoxes(map.value());
    AirGrid grid;
    if (boxes.isEmpty() || !grid.prepare(boxes))
        return {};
    auto crossing = grid.trace(route);
    if (!crossing)
        crossing = grid.slopedOpening(boxes, {route.first()}, route);
    return crossing && !close(*crossing, *marked, 0.01) ? position(*crossing) : QString();
}
} // namespace gams
