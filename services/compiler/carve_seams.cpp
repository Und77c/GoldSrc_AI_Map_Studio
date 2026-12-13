#include "carve_seams.h"
#include "core/bsp_core/bsp.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/carve_stamp.h"
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace gams {
namespace {
using Point = std::array<double, 3>;
using Polygon = std::vector<Point>;
using Ring = std::vector<int>;
using Edge = std::pair<int, int>;
using Lumps = std::array<QByteArray, 15>;
Point operator+(Point a, Point b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Point operator-(Point a, Point b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point operator*(Point a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
double dot(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point cross(Point a, Point b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double length(Point a) { return std::sqrt(dot(a, a)); }
struct Skip {
    QString reason;
};
void require(bool ok, const char* why) {
    if (!ok)
        throw Skip{QString::fromUtf8(why)};
}
Point unit(Point a) {
    const double d = length(a);
    require(d > 1.e-12 && std::isfinite(d), "无效法线");
    return a * (1. / d);
}
struct Plane {
    Point normal;
    double offset;
    double distance(Point p) const { return dot(normal, p) - offset; }
    Plane flipped() const { return {normal * (-1), -offset}; }
};
template <class T = int> T get(const QByteArray& b, int pos) {
    return qFromLittleEndian<T>(b.constData() + pos);
}
template <class T> void put(QByteArray& b, int pos, T value) { qToLittleEndian<T>(value, b.data() + pos); }
template <class T> void append(QByteArray& b, T v) {
    char buf[sizeof(T)];
    qToLittleEndian<T>(v, buf);
    b.append(buf, sizeof(T));
}
int word(const QByteArray& b, int pos) { return get<quint16>(b, pos); }
Point xyz(const QByteArray& b, int pos) {
    return {get<float>(b, pos), get<float>(b, pos + 4), get<float>(b, pos + 8)};
}
double area(const Polygon& q) {
    Point sum{};
    for (size_t i = 2; i < q.size(); ++i)
        sum = sum + cross(q[i - 1] - q[0], q[i] - q[0]);
    return .5 * length(sum);
}
Polygon clip(const Polygon& q, Plane p) {
    Polygon result;
    if (q.empty())
        return result;
    Point a = q.back();
    double s = p.distance(a);
    for (auto b : q) {
        const double t = p.distance(b);
        if ((s < 0) != (t < 0))
            result.push_back(a + (b - a) * (s / (s - t)));
        if (t >= 0)
            result.push_back(b);
        a = b;
        s = t;
    }
    return result;
}
// Fit one position to all planes meeting at a corner. Moving the vertex
// separately for each face would reopen the very edges that we just welded.
Point fitCorner(Point original, const std::vector<Plane>& planes) {
    auto fits = [&](Point v) {
        return std::all_of(planes.begin(), planes.end(), [&](const Plane& p) {
            double scale = std::abs(p.offset);
            for (int i = 0; i < 3; ++i)
                scale += std::abs(p.normal[i] * v[i]);
            return std::abs(p.distance(v)) <= 2 * std::numeric_limits<float>::epsilon() * scale;
        });
    };
    if (fits(original))
        return original;
    // Solve for a displacement, with a weak diagonal term to keep the
    // original coordinate along a free edge or a nearly parallel pair.
    double a[3][4]{};
    for (int i = 0; i < 3; ++i) {
        a[i][i] = 1.e-10;
        for (const auto& p : planes) {
            for (int j = 0; j < 3; ++j)
                a[i][j] += p.normal[i] * p.normal[j];
            a[i][3] -= p.normal[i] * p.distance(original);
        }
    }
    for (int i = 0; i < 3; ++i) {
        const double pivot = a[i][i];
        if (!(pivot > 1.e-14)) return original;
        for (double& v : a[i]) v /= pivot;
        for (int j = 0; j < 3; ++j) {
            if (i == j) continue;
            const double factor = a[j][i];
            for (int k = i; k < 4; ++k)
                a[j][k] -= factor * a[i][k];
        }
    }
    Point candidate{}, grid{};
    for (int i = 0; i < 3; ++i) {
        double value = original[i] + a[i][3];
        candidate[i] = std::abs(value) < 1.e-8 ? 0. : double(float(value));
        grid[i] = std::round(original[i]);
    }
    for (auto v : {candidate, grid})
        if (length(v - original) < .01 && fits(v))
            return v;
    return original;
}

int alignCorners(QByteArray& bytes, const Bsp& bsp, int model) {
    const auto& l = bsp.lumps;
    const int first = get(bytes, l[14].offset + 64 * model + 56);
    const int last = first + get(bytes, l[14].offset + 64 * model + 60);
    auto corner = [&](int face, int j) {
        const int edge = get(bytes, l[13].offset + 4 * (get(bytes, face + 4) + j));
        return word(bytes, l[12].offset + 4 * std::abs(edge) + (edge < 0 ? 2 : 0));
    };
    std::map<int, std::set<int>> incident;
    for (const auto& issue : bsp.faceGeometryIssues) {
        if (issue.faceIndex < first || issue.faceIndex >= last || issue.zeroArea || issue.maxPlaneDistance >= .01)
            continue;
        const int face = l[7].offset + 20 * issue.faceIndex;
        for (int j = 0; j < word(bytes, face + 8); ++j)
            incident.try_emplace(corner(face, j));
        if (incident.size() > 8192) return 0;
    }
    if (incident.empty()) return 0;
    for (int i = 0; i < l[7].count; ++i) {
        const int face = l[7].offset + 20 * i;
        for (int j = 0; j < word(bytes, face + 8); ++j) {
            auto it = incident.find(corner(face, j));
            if (it == incident.end()) continue;
            if (i < first || i >= last)
                incident.erase(it); // Never move another model's vertices.
            else
                it->second.insert(word(bytes, face));
        }
    }
    const auto originalBytes = bytes;
    int moved = 0;
    for (const auto& [index, refs] : incident) {
        if (refs.size() > 64) continue;
        std::vector<Plane> planes;
        for (int id : refs) {
            const int off = l[1].offset + 20 * id;
            planes.push_back({xyz(bytes, off), get<float>(bytes, off + 12)});
        }
        const int pos = l[3].offset + index * 12;
        const auto original = xyz(bytes, pos);
        const auto v = fitCorner(original, planes);
        if (v == original) continue;
        for (int i = 0; i < 3; ++i)
            put<float>(bytes, pos + 4 * i, float(v[i]));
        ++moved;
    }
    if (!moved) return 0;
    // A thin polygon can flip or lose a corner even after a sub-unit move.
    // Discard the candidate in either case, leaving the welded BSP intact.
    for (int i = first; i < last; ++i) {
        const int face = l[7].offset + 20 * i;
        Point before{}, after{};
        const int count = word(bytes, face + 8);
        if (count > 64) return 0;
        std::set<Point> seen;
        const auto point = [&](const QByteArray& data, int j) {
            return xyz(data, l[3].offset + 12 * corner(face, j));
        };
        const auto a = point(originalBytes, 0), b = point(bytes, 0);
        for (int j = 0; j < count; ++j) {
            if (!seen.insert(point(bytes, j)).second) return 0;
            if (j < 2) continue;
            before = before + cross(point(originalBytes, j - 1) - a, point(originalBytes, j) - a);
            after = after + cross(point(bytes, j - 1) - b, point(bytes, j) - b);
        }
        if (!(dot(before, after) > 0)) return 0;
    }
    return moved;
}

struct Box {
    Point lo, hi;
    bool contains(Point p) const {
        for (int k = 0; k < 3; ++k)
            if (p[k] < lo[k] - 2 || p[k] > hi[k] + 2)
                return false;
        return true;
    }
};
struct Surface {
    Polygon points;
    int side, tex;
    Ring leaves;
};
struct Node {
    int plane;
    std::array<int, 2> child;
    std::vector<Surface> old, patches;
    bool visited = false, damaged = false, eligible = false, locked = false;
};
struct Builder {
    Lumps lump;
    std::vector<Node> nodes;
    std::vector<Plane> planes;
    std::vector<Box> carved;
    std::vector<Plane> supports;
    struct Material {
        QString name;
        std::array<Point, 2> axes;
    };
    std::vector<Material> materials;
    std::map<int, QString> names;
    std::vector<std::vector<Plane>> solids;
    // Sum intersections with stamped brushes. Overlaps overestimate
    // support, so they cannot trigger the unsupported-face shortcut.
    double sourceArea(const Polygon& polygon) {
        double total = 0;
        for (const auto& brush : solids) {
            auto region = polygon;
            for (auto plane : brush) {
                spend(int(region.size()) + 1);
                plane.offset -= .002;
                region = clip(region, plane);
                if (region.size() < 3)
                    break;
            }
            total += area(region);
        }
        return total;
    }
    std::vector<int> owner;
    int budget = 30000000;
    void spend(int n = 1) {
        budget -= n;
        require(budget >= 0, "超出接缝检查工作量上限");
    }

    int model = 0, firstFace = 0, lastFace = 0;
    std::vector<Ring> refs;
    struct Opening {
        Plane plane;
        Box bounds;
    };
    std::vector<Opening> openings;
    std::vector<std::pair<Point, Point>> preserved;
    // A NULL or SKIP face may intentionally have no rendered polygon.
    // Never cap its perimeter. Only accept the very same boundary after repair.
    bool hiddenEdge(Point a, Point b) {
        for (const auto& hole : openings) {
            spend();
            if (hole.bounds.contains(a) && hole.bounds.contains(b) && std::abs(hole.plane.distance(a)) < .01 &&
                std::abs(hole.plane.distance(b)) < .01)
                return true;
        }
        return false;
    }
    void readMap(const MapDocument& map, const MapEntity& entity, Point origin) {
        for (const auto& b : entity.brushes) {
            bool hidden = false, tool = false;
            for (const auto& face : b.faces) {
                const auto texture = map.view(face.texture).toByteArray().toUpper();
                hidden |= texture == "NULL" || texture == "SKIP" || texture == "HINT";
                tool |= texture.startsWith("CLIP") || texture.startsWith("BEVEL") || texture.startsWith("!") ||
                        texture == "ORIGIN" || texture == "SKY";
            }
            const bool stamped = !tool && !verifiedStamp(map.view(b.span).toByteArray()).isEmpty();
            if (!hidden && !stamped)
                continue;
            require(b.faces.size() <= 128 && carved.size() < 4096 && openings.size() < 8192,
                    "雕刻块或隐藏面过多");
            QList<BrushPolygon> faces;
            QVector3D low, high;
            require(meshBrushPlanes(b, faces, low, high) && faces.size() == b.faces.size(), "无法核实原雕刻块");
            Box box{Point{low.x(), low.y(), low.z()} - origin, Point{high.x(), high.y(), high.z()} - origin};
            std::vector<Plane> solid;
            for (int i = 0; i < faces.size(); ++i) {
                const auto& f = faces[i];
                Point normal{f.inward.x(), f.inward.y(), f.inward.z()};
                Plane p{normal, f.distance - dot(normal, origin)};
                if (hidden) {
                    const auto tex = map.view(b.faces[i].texture).toByteArray().toUpper();
                    if (tex == "NULL" || tex == "SKIP" || tex == "HINT")
                        openings.push_back({p, box});
                }
                if (stamped) {
                    supports.push_back(p);
                    materials.push_back({QString::fromUtf8(map.view(b.faces[i].texture)).toUpper(),
                                         textureVectors(b.faces[i], -f.inward)});
                    solid.push_back(p);
                }
            }
            if (stamped) {
                carved.push_back(box);
                solids.push_back(std::move(solid));
            }
        }
    }
    bool local(Point p) {
        for (auto& b : carved) {
            spend();
            if (b.contains(p))
                return true;
        }
        return false;
    }
    bool supported(Plane p) {
        for (auto& b : supports) {
            spend();
            auto same = dot(p.normal, b.normal) > 0 ? b : b.flipped();
            if (length(p.normal - same.normal) < .001 && std::abs(p.offset - same.offset) < .125)
                return true;
        }
        return false;
    }
    int readBsp(const Bsp& bsp, const QByteArray& bytes) {
        const auto& l = bsp.lumps;
        require(model >= 0 && model < l[14].count && !l[8].length && !l[4].length && bsp.firstWorldFace == 0,
                "仅支持 VIS 和 RAD 前的标准 BSP");
        require(l[1].count <= 65536 && l[10].count > 1 && l[5].count > 0 && l[5].count < 32768 &&
                    l[7].count < 65535 && l[10].count < 32768 && l[13].count < 512000 && l[11].count < 65536,
                "超出经典 BSP 容量");
        qint64 end = 124;
        for (int i = 0; i < 15; ++i) {
            lump[i] = bytes.mid(l[i].offset, l[i].length);
            if (l[i].length)
                end = std::max(end, l[i].offset + l[i].length);
        }
        require(bytes.size() - end <= 3, "有扩展数据，保留原 BSP");
        require(get(lump[10], 0) == -2, "缺少实心叶");
        for (int i = 1; i < l[10].count; ++i) {
            int contents = get(lump[10], 28 * i);
            require(contents <= -1 && contents >= -15 && contents != -2, "未知叶内容");
        }
        int next = 0;
        for (int i = 0; i < l[14].count; ++i) {
            const int start = get(lump[14], 64 * i + 56), count = get(lump[14], 64 * i + 60);
            require(start == next, "模型面范围不连续");
            next += count;
            if (i == model) {
                firstFace = start;
                lastFace = next;
            }
        }
        require(next == l[7].count, "模型面范围不完整");
        for (int i = 0; i < l[1].count; ++i) {
            auto n = xyz(lump[1], 20 * i);
            require(std::abs(length(n) - 1) < .0001, "平面法线异常");
            planes.push_back({n, get<float>(lump[1], 20 * i + 12)});
        }
        refs.resize(l[7].count);
        for (int i = 1; i < l[10].count; ++i) {
            int f = word(lump[10], 28 * i + 20), count = word(lump[10], 28 * i + 22);
            spend(count);
            for (int j = f; j < f + count; ++j)
                refs[word(lump[11], 2 * j)].push_back(i);
        }
        std::map<std::pair<Point, Point>, std::vector<int>> unmatched;
        owner.assign(lastFace - firstFace, -1);
        for (int i = 0; i < l[5].count; ++i) {
            Node node{};
            node.plane = get(lump[5], 24 * i);
            node.child = {get<qint16>(lump[5], 24 * i + 4), get<qint16>(lump[5], 24 * i + 6)};
            int first = word(lump[5], 24 * i + 20), count = word(lump[5], 24 * i + 22);
            if (!count || first < firstFace || first >= lastFace) {
                require(!count || first + count <= firstFace || first >= lastFace, "节点面跨模型");
                nodes.push_back(std::move(node));
                continue;
            }
            require(first + count <= lastFace, "节点面跨模型");
            for (int j = first; j < first + count; ++j) {
                require(owner[j - firstFace] < 0 && word(lump[7], 20 * j) == node.plane, "面与节点不匹配");
                owner[j - firstFace] = i;
                Surface s{{}, word(lump[7], 20 * j + 2), word(lump[7], 20 * j + 10), std::move(refs[j])};
                // SKY and liquid boundaries are authored surfaces, even between
                // two non-solid leaves. Preserve both sides and the original texinfo.
                const int slot = get(lump[6], 40 * s.tex + 32);
                const int texture = bsp.textureBySlot.at(slot);
                const QString name = texture < 0 ? QString() : bsp.textures.at(texture).name.toUpper();
                node.locked |= get(lump[6], 40 * s.tex + 36) != 0 || name.startsWith('!') || name == "SKY" ||
                               name.startsWith('*');
                if (!node.locked)
                    names[s.tex] = name;
                int start = get(lump[7], 20 * j + 4), num = word(lump[7], 20 * j + 8);
                require(s.side <= 1 && num >= 3 && num <= 64, "不支持的面方向或边数");
                spend(num);
                for (int k = start; k < start + num; ++k) {
                    int e = get(lump[13], 4 * k);
                    s.points.push_back(xyz(lump[3], 12 * word(lump[12], 4 * std::abs(e) + (e < 0 ? 2 : 0))));
                }
                auto a = s.points.back();
                for (auto b : s.points) {
                    auto it = unmatched.find({b, a});
                    if (it == unmatched.end())
                        unmatched[{a, b}].push_back(i);
                    else {
                        it->second.pop_back();
                        if (it->second.empty())
                            unmatched.erase(it);
                    }
                    a = b;
                }
                node.old.push_back(std::move(s));
            }
            nodes.push_back(std::move(node));
        }
        require(std::find(owner.begin(), owner.end(), -1) == owner.end(), "存在孤立面");
        int open = 0;
        for (auto& [edge, list] : unmatched) {
            const auto& [a, b] = edge;
            if (hiddenEdge(a, b)) {
                preserved.insert(preserved.end(), list.size(), edge);
                continue;
            }
            require(local((a + b) * .5), "存在雕刻范围外的开放边");
            for (int id : list) {
                nodes[id].damaged = true;
                ++open;
            }
        }
        return open;
    }
    // Each polygon belongs to one definite pair of leaves, one on each
    // side of the node plane. Only a solid/air pair has a visible face.
    void descend(int id, const Polygon& q, int opposite, Node& root, int front = -1) {
        spend(int(q.size()) + 1);
        if (q.size() < 3)
            return;
        if (id < 0) {
            const int leaf = -id - 1;
            if (front < 0) {
                descend(opposite, q, 0, root, leaf);
                return;
            }
            if ((front == 0) == (leaf == 0) || area(q) < 1.e-10)
                return;
            const int side = front == 0;
            Surface s{q, side, -1, {front ? front : leaf}};
            if (side)
                std::reverse(s.points.begin(), s.points.end());
            root.patches.push_back(std::move(s));
            require(root.patches.size() < 8192, "切面分块过多");
            return;
        }
        const auto& n = nodes[id];
        const auto plane = planes[n.plane];
        bool pos = false, neg = false;
        for (auto v : q) {
            auto d = plane.distance(v);
            pos |= d > 1.e-8;
            neg |= d < -1.e-8;
        }
        if (!pos || !neg)
            descend(n.child[pos ? 0 : 1], q, opposite, root, front);
        else {
            descend(n.child[0], clip(q, plane), opposite, root, front);
            descend(n.child[1], clip(q, plane.flipped()), opposite, root, front);
        }
    }
    void visit(int id, std::vector<Plane>& path) {
        if (id < 0)
            return;
        auto& n = nodes[id];
        require(!n.visited && path.size() < 256, "节点重复或层次过深");
        const int start = word(lump[5], 24 * id + 20);
        require(!word(lump[5], 24 * id + 22) || (start >= firstFace && start < lastFace), "模型子树交叉");
        n.visited = true;
        const auto plane = planes[n.plane];
        for (int i = 0; i < 2; ++i) {
            path.push_back(i ? plane.flipped() : plane);
            visit(n.child[i], path);
            path.pop_back();
        }
        if (n.locked || !supported(plane))
            return;
        n.eligible = true;
        Point axis = std::abs(plane.normal[0]) > .8 ? Point{0, 1, 0} : Point{1, 0, 0};
        const auto x = unit(cross(plane.normal, axis)) * 100000;
        const auto y = cross(plane.normal, x);
        const auto o = plane.normal * (plane.offset / dot(plane.normal, plane.normal));
        Polygon q{o + x + y, o + x - y, o - x - y, o - x + y};
        for (const auto& p : path) {
            spend(int(q.size()));
            q = clip(q, p);
            if (q.size() < 3)
                break;
        }
        descend(n.child[0], q, n.child[1], n);
        // A tiny cutter face can leave an entire BSP half-space marked
        // solid far beyond the cut. Do not turn that space into a new wall.
        // Use the adjacent air leaf for drawing only, never in the BSP tree
        // written back to disk. Recompute the other pieces on this plane.
        if (n.patches.empty() || (n.child[0] != -1 && n.child[1] != -1))
            return;
        double previous = 0;
        for (const auto& f : n.old)
            previous += area(f.points);
        if (previous <= 0 || previous >= 5)
            return;
        const auto& patch =
            *std::max_element(n.patches.begin(), n.patches.end(),
                              [](const auto& a, const auto& b) { return area(a.points) < area(b.points); });
        const auto generated = area(patch.points);
        if (generated > std::max(25., previous * 5.) && sourceArea(patch.points) < generated * .10) {
            n.child[patch.side ? 0 : 1] = -1 - patch.leaves.front();
            n.patches.clear();
            descend(n.child[0], q, n.child[1], n);
        }
    }
    int donor(const Node& node, const Surface& patch) {
        Point center{};
        for (auto p : patch.points)
            center = center + p;
        center = center * (1. / patch.points.size());
        int best = -1;
        double nearest = 1e30;
        const auto n = planes[node.plane].normal;
        auto consider = [&](const Surface& f) {
            double outside = 0;
            auto a = f.points.back();
            for (auto b : f.points) {
                auto h = cross(b - a, n);
                outside =
                    std::max(outside, (f.side ? -1 : 1) * dot(h, a - center) / std::max(1.e-12, length(h)));
                a = b;
            }
            const double score = outside + (patch.side == f.side ? 0 : 1.e5);
            if (score < nearest) {
                nearest = score;
                best = f.tex;
            }
        };
        for (const auto& face : node.old) {
            spend(int(face.points.size()));
            consider(face);
        }
        if (best < 0)
            for (const auto& other : nodes) {
                spend();
                if (!other.locked && other.plane == node.plane)
                    for (const auto& face : other.old) {
                        spend(int(face.points.size()));
                        consider(face);
                    }
            }
        // A split at a water boundary can erase the last visible polygon on
        // a plane. Match its marked MAP material to an existing texture basis.
        if (best < 0) {
            const auto outward = patch.side ? planes[node.plane].flipped() : planes[node.plane];
            for (size_t i = 0; i < supports.size(); ++i) {
                spend();
                const auto& p = supports[i];
                if (length(p.normal + outward.normal) > .001 || std::abs(p.offset + outward.offset) > .125)
                    continue;
                for (const auto& [id, name] : names) {
                    spend();
                    if (name.isEmpty() || name != materials[i].name)
                        continue;
                    double difference = 0;
                    for (int k = 0; k < 2; ++k)
                        difference += length(materials[i].axes[k] - xyz(lump[6], 40 * id + 16 * k));
                    if (difference < .001 && difference < nearest) {
                        nearest = difference;
                        best = id;
                    }
                }
            }
        }
        require(best >= 0, "缺失面的纹理无法确定");
        return best;
    }
    // Keep the lightmap grids within the usual compiler subdivision size.
    void divide(std::vector<Surface>& out, Surface s, int depth = 0) {
        spend(int(s.points.size()));
        require(depth < 32 && out.size() < 16384, "纹理分割次数过多");
        for (int i = 0; i < 2; ++i) {
            const auto grad = xyz(lump[6], s.tex * 40 + i * 16);
            double lo = 1e30, hi = -1e30;
            for (auto p : s.points) {
                const auto d = dot(grad, p);
                lo = std::min(lo, d);
                hi = std::max(hi, d);
            }
            if (hi - lo <= 240.)
                continue;
            Plane half{grad, (lo + hi) * .5};
            auto other = s;
            other.points = clip(s.points, half);
            s.points = clip(s.points, half.flipped());
            divide(out, std::move(s), depth + 1);
            divide(out, std::move(other), depth + 1);
            return;
        }
        out.push_back(std::move(s));
    }
    // Preserve texture boundaries on one geometric plane. Intersect the
    // candidate patch with the old material islands before assigning the
    // uncovered part to its nearest neighbor.
    void materialize(const Node& node, Surface patch, std::vector<Surface>& out) {
        const auto normal = planes[node.plane].normal * (patch.side ? -1 : 1);
        std::map<int, double> coverage;
        for (const auto& old : node.old) {
            spend(int(old.points.size()));
            if (old.side == patch.side)
                coverage[old.tex] += area(old.points);
        }
        std::vector<Surface> remaining{std::move(patch)};
        if (coverage.size() > 1) {
            const int primary = std::max_element(coverage.begin(), coverage.end(), [](auto a, auto b) {
                                    return a.second < b.second;
                                })->first;
            for (const auto& old : node.old) {
                if (remaining.empty() || old.side != remaining.front().side || old.tex == primary)
                    continue;
                std::vector<Plane> borders;
                auto a = old.points.back();
                for (auto b : old.points) {
                    if (length(b - a) > 1.e-5) {
                        const auto n = unit(cross(b - a, normal));
                        borders.push_back({n, dot(n, a)});
                    }
                    a = b;
                }
                std::vector<Surface> next;
                for (auto& part : remaining) {
                    auto inner = part.points;
                    std::vector<Polygon> outside;
                    for (const auto& border : borders) {
                        spend(int(inner.size()) + 1);
                        if (inner.empty())
                            break;
                        bool cut = false;
                        for (auto p : inner)
                            cut |= border.distance(p) < -.0001;
                        if (!cut)
                            continue;
                        outside.push_back(clip(inner, border.flipped()));
                        inner = clip(inner, border);
                    }
                    if (area(inner) < .0001) {
                        next.push_back(std::move(part));
                        continue;
                    }
                    for (auto& region : outside)
                        if (area(region) > 1.e-10)
                            next.push_back({std::move(region), part.side, -1, part.leaves});
                    divide(out, {std::move(inner), part.side, old.tex, part.leaves});
                    require(next.size() < 1024, "同面纹理分块过多");
                }
                remaining = std::move(next);
            }
        }
        for (auto& f : remaining) {
            f.tex = donor(node, f);
            divide(out, std::move(f));
        }
    }
    int rebuild() {
        std::vector<Plane> path;
        visit(get(lump[14], model * 64 + 36), path);
        int count = 0;
        for (auto& node : nodes) {
            require(node.visited || node.old.empty(), "模型面不属于当前子树");
            if (!node.eligible)
                continue;
            std::array<double, 2> diff{};
            for (auto& f : node.old)
                diff[f.side] += area(f.points);
            for (auto& f : node.patches)
                diff[f.side] -= area(f.points);
            if (!node.damaged && std::abs(diff[0]) + std::abs(diff[1]) < 1.e-8)
                continue;
            std::vector<Surface> rebuilt;
            const auto nearby = [&](const Surface& f) {
                return std::any_of(f.points.begin(), f.points.end(), [&](Point v) { return local(v); });
            };
            if (!node.damaged && std::none_of(node.old.begin(), node.old.end(), nearby) &&
                std::none_of(node.patches.begin(), node.patches.end(), nearby))
                continue;
            for (auto& f : node.patches)
                materialize(node, std::move(f), rebuilt);
            node.old = std::move(rebuilt);
            ++count;
        }
        return count;
    }
    // Canonicalize only roundoff at shared corners. Use the same float
    // positions for the edge checks as the final on-disk representation.
    std::vector<Point> points;
    std::multimap<double, int> byX;
    int vertex(Point p) {
        constexpr double epsilon = .0001;
        for (auto it = byX.lower_bound(p[0] - epsilon); it != byX.end() && it->first <= p[0] + epsilon; ++it) {
            spend();
            if (length(points[it->second] - p) <= epsilon)
                return it->second;
        }
        require(points.size() < 65535, "顶点超限");
        int id = int(points.size());
        points.push_back(p);
        byX.emplace(p[0], id);
        return id;
    }
    std::map<Edge, std::vector<int>> edges;
    std::map<Edge, int> balance;
    void emitEdge(int i, int j) {
        if (i == j)
            return;
        Edge key = std::minmax(i, j);
        // GoldSrc RAD expects at most one face per direction per edge.
        // Solids touching along a line need distinct coincident edge pairs.
        int index;
        auto& opposite = edges[{j, i}];
        if (opposite.empty()) {
            index = int(lump[12].size() / 4);
            edges[{i, j}].push_back(index);
            append<quint16>(lump[12], quint16(key.first));
            append<quint16>(lump[12], quint16(key.second));
        } else {
            index = opposite.back();
            opposite.pop_back();
        }
        const int sign = i < j ? 1 : -1;
        balance[key] += sign;
        append<int>(lump[13], sign * index);
    }
    std::set<Point> boundary;
    void splitEdge(int i, int j, Ring* ring) {
        if (i == j)
            return;
        auto a = points[i], b = points[j];
        const auto axis = b - a;
        const double size = dot(axis, axis);
        std::vector<std::pair<double, int>> mid;
        const double eps = boundary.contains(a) || boundary.contains(b) ? .0008 : .00008;
        for (auto it = byX.lower_bound(std::min(a[0], b[0]) - eps);
             it != byX.end() && it->first <= std::max(a[0], b[0]) + eps; ++it) {
            spend();
            int k = it->second;
            if (k == i || k == j)
                continue;
            const auto d = points[k] - a;
            const auto t = dot(d, axis) / size;
            if (t > 0 && t < 1 && length(d - axis * t) <= eps)
                mid.emplace_back(t, k);
        }
        std::sort(mid.begin(), mid.end());
        auto record = [&](int from, int to) {
            if (!ring)
                balance[std::minmax(from, to)] -= from < to ? 1 : -1;
            else
                ring->push_back(from);
        };
        for (auto [t, k] : mid) {
            record(i, k);
            i = k;
        }
        record(i, j);
    }
    QByteArray serialize() {
        // Intersections along water boundaries are rounded separately by
        // the compiler. Keep their positions and split near-collinear runs.
        for (const auto& node : nodes)
            if (node.locked)
                for (const auto& f : node.old)
                    for (auto p : f.points)
                        boundary.insert(p);
        for (auto& node : nodes)
            for (auto& f : node.old)
                for (auto& p : f.points) {
                    for (auto& c : p) {
                        require(std::isfinite(c) && std::abs(c) <= 32769, "重建面超出坐标范围");
                        c = double(float(c));
                    }
                    vertex(p);
                }
        for (auto [a, b] : preserved) {
            vertex(a);
            vertex(b);
        }
        std::vector<Ring> marks(lump[10].size() / 28);
        const auto input = lump;
        for (int i : {3, 7, 11, 12, 13})
            lump[i].clear();
        for (auto p : points)
            for (auto c : p)
                append<float>(lump[3], float(c));
        append<int>(lump[12], 0);
        int faceCount = 0;
        // Copy all other models without welding coincident vertices or
        // sharing edges across moving doors, platforms and world geometry.
        std::map<int, int> oldVertices, oldEdges;
        auto copyFaces = [&](int begin, int end) {
            for (int j = begin; j < end; ++j) {
                const int start = get(input[7], 20 * j + 4), count = word(input[7], 20 * j + 8);
                require(count >= 3 && count <= 64, "子模型面边数异常");
                lump[7].append(input[7].constData() + 20 * j, 20);
                put<int>(lump[7], 20 * faceCount + 4, int(lump[13].size() / 4));
                for (int k = start; k < start + count; ++k) {
                    int e = get(input[13], 4 * k);
                    const int index = std::abs(e);
                    if (!oldEdges.contains(index)) {
                        oldEdges[index] = int(lump[12].size() / 4);
                        for (int off : {0, 2}) {
                            int v = word(input[12], 4 * index + off);
                            if (!oldVertices.contains(v)) {
                                require(lump[3].size() / 12 < 65535, "子模型顶点超限");
                                oldVertices[v] = int(lump[3].size() / 12);
                                lump[3].append(input[3].constData() + 12 * v, 12);
                            }
                            append<quint16>(lump[12], quint16(oldVertices[v]));
                        }
                    }
                    append<int>(lump[13], (e < 0 ? -1 : 1) * oldEdges[index]);
                }
                for (int leaf : refs[j])
                    marks[leaf].push_back(faceCount);
                ++faceCount;
            }
        };
        copyFaces(0, firstFace);
        for (int id = 0; id < int(nodes.size()); ++id) {
            auto& n = nodes[id];
            if (!n.visited)
                continue;
            const int first = faceCount;
            for (auto& f : n.old) {
                require(f.points.size() <= 256, "切面顶点过多");
                Ring ring;
                for (auto p : f.points) {
                    int k = vertex(p);
                    if (std::find(ring.begin(), ring.end(), k) == ring.end())
                        ring.push_back(k);
                }
                if (ring.size() < 3)
                    continue;
                Ring outline;
                for (size_t i = 0; i < ring.size(); ++i) {
                    splitEdge(ring[i], ring[(i + 1) % ring.size()], &outline);
                    require(outline.size() <= 256, "切面边过多");
                }
                // A T junction in a very thin triangle can put the same
                // segment on the perimeter twice in opposite directions.
                // Cancel the round trip before assigning RAD edge owners.
                for (size_t i = 0; outline.size() >= 3 && i < outline.size();) {
                    if (outline[i] != outline[(i + 2) % outline.size()]) {
                        ++i;
                        continue;
                    }
                    std::rotate(outline.begin(), outline.begin() + i, outline.end());
                    outline.erase(outline.begin(), outline.begin() + 2);
                    i = 0;
                }
                if (outline.size() < 3)
                    continue;
                require(std::set<int>(outline.begin(), outline.end()).size() == outline.size(),
                        "切面轮廓重复经过同一顶点");
                const auto start = int(lump[13].size() / 4);
                for (size_t i = 0; i < outline.size(); ++i)
                    emitEdge(outline[i], outline[(i + 1) % outline.size()]);
                int size = int(lump[13].size() / 4) - start;
                require(size >= 3 && size <= 64 && faceCount < 65535 && lump[13].size() / 4 < 512000 &&
                            lump[12].size() / 4 < 256000,
                        "面或边数量超限");
                append<quint16>(lump[7], quint16(n.plane));
                append<quint16>(lump[7], quint16(f.side));
                append<int>(lump[7], start);
                append<quint16>(lump[7], quint16(size));
                append<quint16>(lump[7], quint16(f.tex));
                append<qint64>(lump[7], 0);
                for (int leaf : f.leaves)
                    marks[leaf].push_back(faceCount);
                ++faceCount;
            }
            put<quint16>(lump[5], 24 * id + 20, quint16(first));
            put<quint16>(lump[5], 24 * id + 22, quint16(faceCount - first));
        }
        require(faceCount > firstFace, "重建后没有可见面");
        const int delta = faceCount - lastFace;
        require(qint64(refs.size()) + delta < 65536, "模型面数量超限");
        for (int i = 0; i < int(nodes.size()); ++i) {
            if (nodes[i].visited)
                continue;
            int first = word(lump[5], 24 * i + 20);
            if (first >= lastFace)
                put<quint16>(lump[5], 24 * i + 20, quint16(first + delta));
            else if (first >= firstFace)
                put<quint16>(lump[5], 24 * i + 20, quint16(firstFace));
        }
        put<int>(lump[14], 64 * model + 60, faceCount - firstFace);
        for (int i = model + 1; i < lump[14].size() / 64; ++i)
            put<int>(lump[14], 64 * i + 56, get(lump[14], 64 * i + 56) + delta);
        copyFaces(lastFace, int(refs.size()));
        require(lump[13].size() / 4 < 512000 && lump[12].size() / 4 < 256000, "子模型边数量超限");
        for (auto [a, b] : preserved)
            splitEdge(vertex(a), vertex(b), nullptr);
        int residual = 0;
        for (auto [e, n] : balance)
            residual += std::abs(n);
        if (residual)
            throw Skip{QString("仍有 %1 条未配对边").arg(residual)};
        for (int i = 0; i < int(marks.size()); ++i) {
            require(lump[11].size() / 2 + marks[i].size() <= 65535, "可见面索引超限");
            put<quint16>(lump[10], 28 * i + 20, quint16(lump[11].size() / 2));
            put<quint16>(lump[10], 28 * i + 22, quint16(marks[i].size()));
            for (int f : marks[i])
                append<quint16>(lump[11], quint16(f));
        }

        QByteArray output(124, 0);
        put<int>(output, 0, 30);
        for (int i = 0; i < 15; ++i) {
            put<int>(output, 4 + 8 * i, int(output.size()));
            put<int>(output, 8 + 8 * i, int(lump[i].size()));
            output += lump[i];
            while (output.size() % 4)
                output.append(char(0));
        }
        return output;
    }
};
QString keyValue(const MapDocument& map, const MapEntity& e, QStringView key) {
    for (const auto& p : e.pairs)
        if (QString::fromUtf8(map.view(p.key)) == key)
            return QString::fromUtf8(map.view(p.value));
    return {};
}
QString field(const BspEntity& e, QStringView key) {
    for (const auto& f : e.fields)
        if (f.key == key)
            return f.value;
    return {};
}
// Compiler model numbering can differ from MAP entity order. Match only
// unambiguous model owners. A targetname distinguishes repeated classes.
int modelIndex(const MapDocument& map, const MapEntity& e, const Bsp& bsp, Point& origin) {
    if (&e == &map.entities().first())
        return 0;
    const auto type = keyValue(map, e, u"classname"), name = keyValue(map, e, u"targetname");
    for (const auto& other : map.entities())
        if (&other != &e && !other.brushes.isEmpty() && keyValue(map, other, u"classname") == type &&
            keyValue(map, other, u"targetname") == name)
            return -1;
    int index = -1;
    for (const auto& record : bsp.entityRecords) {
        if (record.classname != type || field(record, u"targetname") != name)
            continue;
        const auto model = field(record, u"model");
        if (!model.startsWith('*'))
            continue;
        if (index != -1)
            return -1;
        bool ok = false;
        index = model.mid(1).toInt(&ok);
        if (!ok || index <= 0 || index >= bsp.lumps[14].count)
            return -1;
        const auto raw = field(record, u"origin").simplified();
        if (!raw.isEmpty()) {
            const auto coords = raw.split(' ');
            if (coords.size() != 3)
                return -1;
            for (int i = 0; i < 3; ++i) {
                origin[i] = coords[i].toDouble(&ok);
                if (!ok || !std::isfinite(origin[i]))
                    return -1;
            }
        }
    }
    return index;
}
} // namespace
CarveSeamResult repairCarveSeams(const MapDocument& map, const QByteArray& bsp) {
    CarveSeamResult result;
    try {
        auto parsed = inspectBsp(bsp);
        require(bool(parsed), "BSP 校验失败");
        QByteArray current = bsp;
        int checkedModels = 0;
        bool marked = false;
        for (const auto& entity : map.entities()) {
            if (std::none_of(entity.brushes.begin(), entity.brushes.end(), [&](const auto& brush) {
                    return !verifiedStamp(map.view(brush.span).toByteArray()).isEmpty();
                }))
                continue;
            marked = true;
            require(++checkedModels <= 32, "雕刻模型过多");
            Builder b;
            Point origin{};
            b.model = modelIndex(map, entity, parsed.value(), origin);
            require(b.model >= 0, "无法唯一匹配雕刻实体，请指定不同的名称");
            b.readMap(map, entity, origin);
            if (b.carved.empty())
                continue;
            const int open = b.readBsp(parsed.value(), current);
            if (open) {
                result.openEdges += open;
                int rebuilt = b.rebuild();
                require(rebuilt > 0, "未找到可修复的雕刻面");
                current = b.serialize();
                parsed = inspectBsp(current);
                require(bool(parsed), "接缝修复未通过 BSP 校验");
                result.rebuiltNodes += rebuilt;
            }
            if (!parsed.value().faceGeometryIssues.isEmpty()) {
                auto candidate = current;
                const int moved = alignCorners(candidate, parsed.value(), b.model);
                if (moved) {
                    auto check = inspectBsp(candidate);
                    if (check && check.value().faceGeometryIssues.size() < parsed.value().faceGeometryIssues.size()) {
                        current = std::move(candidate);
                        parsed = std::move(check);
                        result.alignedVertices += moved;
                    }
                }
            }
            for (const auto& issue : parsed.value().faceGeometryIssues)
                require(!issue.zeroArea && issue.maxPlaneDistance < .01, "重建后存在退化面或离面顶点");
        }
        require(marked, "未找到校验通过的雕刻块");
        result.offPlane = !parsed.value().faceGeometryIssues.empty() && checkedModels > 0;
        result.alreadyClosed = result.openEdges == 0;
        require(result.openEdges > 0 || result.alignedVertices > 0, "未发现未配对边");
        result.bytes = std::move(current);
        result.message = QString("已闭合 %1 条未配对边，重建了 %2 个节点的表面")
                             .arg(result.openEdges)
                             .arg(result.rebuiltNodes);
        if (result.alignedVertices)
            result.message += QString("，校正 %1 个共享顶点").arg(result.alignedVertices);
    } catch (const Skip& e) {
        result.message = e.reason;
        result.rebuiltNodes = 0;
        result.alignedVertices = 0;
    }
    return result;
}
} // namespace gams
