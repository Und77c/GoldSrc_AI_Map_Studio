#include "object_distance.h"
#include "editor_render.h"
#include "map_models.h"
#include "ui_language.h"
#include <QLabel>
#include <QPainter>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace gams {
namespace {
struct Shape {
    QVector3D low, high;
    const SceneBrush* brush{};
    QVector3D center() const { return (low + high) * .5f; }
    bool box() const { return !brush || brush->axisAlignedBox; }
};

QVector3D corner(QVector3D low, QVector3D high, int bits) {
    return {bits & 1 ? high.x() : low.x(), bits & 2 ? high.y() : low.y(), bits & 4 ? high.z() : low.z()};
}
DistanceBox marker(QVector3D origin) {
    const QVector3D half(pointCubeHalfSize, pointCubeHalfSize, pointCubeHalfSize);
    return {origin - half, origin + half};
}
DistanceBox entityBox(const ScenePoint& point, const FgdCatalog& catalog, const MapModels& models) {
    const auto cls = catalog.classes().constFind(point.classname.toLower());
    if (cls != catalog.classes().cend() && cls->bounds && cls->bounds->low != cls->bounds->high) {
        const auto& [lo, hi] = *cls->bounds;
        return {point.position + QVector3D(lo[0], lo[1], lo[2]),
                point.position + QVector3D(hi[0], hi[1], hi[2])};
    }
    if (const auto* model = models.get(point.entity)) {
        const auto bounds = model->localBounds();
        const auto start = model->transform.map(bounds.min);
        DistanceBox box{start, start};
        for (int i = 1; i < 8; ++i) {
            const auto vertex = model->transform.map(corner(bounds.min, bounds.max, i));
            for (int k = 0; k < 3; ++k) {
                box.low[k] = std::min(box.low[k], vertex[k]);
                box.high[k] = std::max(box.high[k], vertex[k]);
            }
        }
        if (box.low != box.high)
            return box;
    }
    return marker(point.position);
}
std::optional<Shape> lookup(const BrushScene& scene, DistanceKey key, const DistanceBoxes& boxes) {
    if (key.second == -1) {
        const auto it = boxes.constFind(key.first);
        if (it != boxes.cend())
            return Shape{it->low, it->high};
        for (const auto& point : scene.points)
            if (point.entity == key.first) {
                const auto box = marker(point.position);
                return Shape{box.low, box.high};
            }
    } else {
        for (const auto& brush : scene.brushes)
            if (brush.entity == key.first && brush.index == key.second && !brush.faces.isEmpty())
                return Shape{brush.low, brush.high, &brush};
    }
    return {};
}
template <typename Visit> void visitEdges(const Shape& shape, Visit visit, const QVector3D* eye = nullptr) {
    if (shape.brush) {
        for (const auto& face : shape.brush->faces) {
            if (eye && QVector3D::dotProduct(*eye, face.inward) > face.distance)
                continue;
            const auto& vertices = face.vertices;
            for (int i = 0; i < vertices.size(); ++i)
                visit(vertices[i], vertices[(i + 1) % vertices.size()]);
        }
    } else {
        for (int i = 0; i < 8; ++i)
            for (int bit : {1, 2, 4}) {
                if (i & bit)
                    continue;
                if (eye) {
                    bool visible = false;
                    for (int axis = 0; axis < 3; ++axis) {
                        if ((1 << axis) == bit)
                            continue;
                        visible |= (i & (1 << axis)) ? (*eye)[axis] >= shape.high[axis]
                                                     : (*eye)[axis] <= shape.low[axis];
                    }
                    if (!visible)
                        continue;
                }
                visit(corner(shape.low, shape.high, i), corner(shape.low, shape.high, i | bit));
            }
    }
}

// Work in double precision when projecting nearly parallel edges far from the origin.
struct Vec {
    double x{}, y{}, z{};
    Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec operator*(double t) const { return {x * t, y * t, z * t}; }
    double dot(Vec b) const { return x * b.x + y * b.y + z * b.z; }
    Vec cross(Vec b) const { return {y * b.z - z * b.y, z * b.x - x * b.z, x * b.y - y * b.x}; }
    QVector3D vector() const { return {float(x), float(y), float(z)}; }
};
Vec vec(QVector3D v) { return {v.x(), v.y(), v.z()}; }

Vec support(const Shape& shape, Vec direction) {
    if (!shape.brush)
        return vec(corner(shape.low, shape.high,
                          (direction.x > 0 ? 1 : 0) | (direction.y > 0 ? 2 : 0) | (direction.z > 0 ? 4 : 0)));
    double best = -std::numeric_limits<double>::infinity();
    Vec result;
    for (const auto& face : shape.brush->faces)
        for (auto vertex : face.vertices) {
            const auto projection = vec(vertex).dot(direction);
            if (projection > best) {
                best = projection;
                result = vec(vertex);
            }
        }
    return result;
}

struct Pair {
    Vec a, b;
    Vec delta() const { return a - b; }
};

// GJK distance. Project the origin onto each feature of the simplex (at most four vertices).
// Apply the same barycentric weights to both source shapes to recover the ruler endpoints.
Pair reduce(std::array<Pair, 4>& simplex, int& count) {
    Pair closest{};
    double best = std::numeric_limits<double>::infinity();
    int keep = 0;
    for (int mask = 1; mask < (1 << count); ++mask) {
        std::array<int, 4> ids{};
        int n = 0;
        for (int i = 0; i < count; ++i)
            if (mask & (1 << i))
                ids[n++] = i;
        const auto origin = simplex[ids[0]].delta();
        const auto u = simplex[ids[1]].delta() - origin;
        const auto v = simplex[ids[2]].delta() - origin;
        const auto w = simplex[ids[3]].delta() - origin;
        const auto normal = u.cross(v);
        std::array<double, 4> weights{};
        if (n == 2) {
            if (u.dot(u) == 0)
                continue;
            weights[1] = -origin.dot(u) / u.dot(u);
        } else if (n == 3) {
            const double area = normal.dot(normal);
            if (area == 0)
                continue;
            weights[1] = v.cross(origin).dot(normal) / area;
            weights[2] = origin.cross(u).dot(normal) / area;
        } else if (n == 4) {
            const double volume = normal.dot(w);
            if (volume == 0)
                continue;
            weights[1] = -origin.dot(v.cross(w)) / volume;
            weights[2] = -origin.dot(w.cross(u)) / volume;
            weights[3] = -origin.dot(normal) / volume;
        }
        weights[0] = 1 - weights[1] - weights[2] - weights[3];
        if (*std::min_element(weights.begin(), weights.end()) < 0)
            continue;
        Pair candidate{};
        for (int i = 0; i < n; ++i) {
            const auto& point = simplex[ids[i]];
            candidate.a = candidate.a + point.a * weights[i];
            candidate.b = candidate.b + point.b * weights[i];
        }
        const double d2 = candidate.delta().dot(candidate.delta());
        if (d2 < best) {
            best = d2;
            closest = candidate;
            keep = mask;
        }
    }
    int size = 0;
    for (int i = 0; i < count; ++i)
        if (keep & (1 << i))
            simplex[size++] = simplex[i];
    count = size;
    return closest;
}

std::optional<ObjectDistance> distanceBetween(const Shape& a, const Shape& b) {
    ObjectDistance out{};
    if (a.box() && b.box()) {
        for (int axis = 0; axis < 3; ++axis) {
            // Among equally short segments, prefer the first shared edge.
            const auto edge = std::max(a.low[axis], b.low[axis]);
            out.from[axis] = std::min(edge, a.high[axis]);
            out.to[axis] = std::min(edge, b.high[axis]);
        }
        return out;
    }
    std::array<Pair, 4> simplex{};
    int count = 0;
    Vec delta = vec(a.center()) - vec(b.center());
    Pair closest{};
    for (int iteration = 0; iteration < 64; ++iteration) {
        const Pair next{support(a, delta * (-1)), support(b, delta)};
        const double squared = delta.dot(delta);
        // The support plane bounds the remaining improvement in the distance.
        if (count && squared - next.delta().dot(delta) <= 1e-7 * std::sqrt(squared)) {
            out.from = closest.a.vector();
            out.to = closest.b.vector();
            return out;
        }
        simplex[count++] = next;
        closest = reduce(simplex, count);
        delta = closest.delta();
        if (count == 4 || delta.dot(delta) < 1e-14) {
            out.from = out.to = closest.a.vector();
            return out;
        }
    }
    return {};
}

QString number(double value) {
    QString text = QString::number(value, 'f', 3);
    while (text.endsWith('0'))
        text.chop(1);
    if (text.endsWith('.'))
        text.chop(1);
    return text;
}
} // namespace

std::optional<ObjectDistance> measureObjects(const BrushScene& scene, DistanceKey a, DistanceKey b,
                                             const DistanceBoxes& boxes) {
    const auto first = lookup(scene, a, boxes), second = lookup(scene, b, boxes);
    if (!first || !second || a == b)
        return {};
    return distanceBetween(*first, *second);
}

DistanceTool::DistanceTool(QWidget* parent) : QAction(uiText("测量距离"), parent), readout(new QLabel(parent)) {
    setObjectName("measureDistance");
    setCheckable(true);
    setShortcut(QKeySequence("Ctrl+Shift+D"));
    readout->setObjectName("distanceReadout");
    readout->setWordWrap(true);
    readout->setTextFormat(Qt::PlainText);
    readout->setTextInteractionFlags(Qt::TextSelectableByMouse);
    readout->hide();
}
void DistanceTool::begin(const BrushScene& scene, const BrushKeys& selection, const FgdCatalog& catalog,
                         const MapModels& models) {
    boxes.clear();
    for (const auto& point : scene.points)
        boxes.insert(point.entity, entityBox(point, catalog, models));
    first.reset();
    anchor.reset();
    outline.clear();
    result.reset();
    if (selection.size() <= 2)
        for (auto key : selection)
            pick(scene, key);
    updateText();
}

std::optional<QVector3D> DistanceTool::snap(const BrushScene& scene, DistanceKey key, QPointF pixel,
                                            const DistanceProjection& project,
                                            const std::function<float(QVector3D)>& depth,
                                            const QVector3D* eye) const {
    const auto shape = lookup(scene, key, boxes);
    if (!shape)
        return {};
    std::optional<QVector3D> best;
    bool vertex = false;
    int bestPixels = 20; // Five screen pixels, with quarter-pixel ties broken by depth.
    float bestDepth = std::numeric_limits<float>::infinity();
    visitEdges(
        *shape,
        [&](QVector3D a, QVector3D b) {
            const auto pa = project(a), pb = project(b);
            if (!pa || !pb)
                return;
            const auto edge = *pb - *pa;
            const double squared = QPointF::dotProduct(edge, edge);
            auto consider = [&](double t, bool corner) {
                if (vertex && !corner)
                    return;
                const int pixels = qRound(4 * QLineF(pixel, *pa + t * edge).length());
                if (pixels > 20 || (corner == vertex && pixels > bestPixels))
                    return;
                // A screen fraction is not a world-space fraction in a perspective view.
                if (eye)
                    t = t * depth(a) / ((1 - t) * depth(b) + t * depth(a));
                const auto position = a + float(t) * (b - a);
                const float z = depth(position);
                if (corner == vertex && pixels == bestPixels && z >= bestDepth)
                    return;
                best = position;
                bestDepth = z;
                bestPixels = pixels;
                vertex = corner;
            };
            consider(0, true);
            consider(1, true);
            if (squared > 1e-9)
                consider(std::clamp(QPointF::dotProduct(pixel - *pa, edge) / squared, 0., 1.), false);
        },
        eye);
    return best;
}

void DistanceTool::pick(const BrushScene& scene, DistanceKey key, std::optional<QVector3D> snapped) {
    const auto hit = lookup(scene, key, boxes);
    if (!hit || result) {
        first.reset();
        anchor.reset();
        outline.clear();
        result.reset();
    }
    if (hit && (!first || (*first == key && !anchor && snapped))) {
        first = key;
        anchor = snapped;
        outline.clear();
        if (!anchor)
            visitEdges(*hit, [&](QVector3D a, QVector3D b) { outline.append({a, b}); });
    } else if (hit && (key != *first || (anchor && snapped))) {
        auto source = lookup(scene, *first, boxes);
        if (!source)
            return;
        if (anchor)
            source = Shape{*anchor, *anchor};
        pinned = anchor.has_value() || snapped.has_value();
        result = distanceBetween(*source, snapped ? Shape{*snapped, *snapped} : *hit);
        if (!result) {
            readout->setText(uiText("无法计算间距，请重新点选。"));
            return;
        }
        outline.clear();
    }
    updateText();
}
void DistanceTool::updateText() {
    if (!result) {
        readout->setText(first ? uiText("测距 · 点击第二个对象或边角，Esc 退出")
                               : uiText("测距 · 点击两个边角或对象，Esc 退出"));
        return;
    }
    const auto gap = result->to - result->from;
    lengthText = uiText("%1 单位").arg(number(gap.length()));
    const auto title = pinned ? uiText("边角距离 %1") : uiText("最短间距 %1");
    readout->setText(title.arg(lengthText) + "\n" +
                     uiText("端点差 X %1  Y %2  Z %3\n再点一次重新测量，Esc 退出")
                         .arg(number(std::abs(gap.x())), number(std::abs(gap.y())), number(std::abs(gap.z()))));
}
void DistanceTool::draw(QPainter& p, const DistanceProjection& project) const {
    if (!first)
        return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QColor ink("#58e5ff");
    p.setPen(QPen(ink, 2));
    p.setBrush(QColor(16, 30, 39, 230));
    if (!result) {
        if (anchor) {
            if (auto point = project(*anchor))
                p.drawEllipse(*point, 5, 5);
        } else {
            for (const auto& edge : outline) {
                const auto a = project(edge.first), b = project(edge.second);
                if (a && b)
                    p.drawLine(*a, *b);
            }
        }
    } else {
        const auto a = project(result->from), b = project(result->to);
        if (a && b) {
            p.drawLine(*a, *b);
            p.drawEllipse(*a, 4, 4);
            p.drawEllipse(*b, 4, 4);
            const auto mid = (*a + *b) * .5;
            const qreal width = p.fontMetrics().horizontalAdvance(lengthText) + 14;
            const qreal height = p.fontMetrics().height() + 6;
            // Keep the label clear of the measured line even in nearly vertical projections.
            const auto delta = *b - *a;
            const auto rise = std::abs(delta.y());
            const auto run = std::abs(delta.x());
            const auto offset =
                run >= rise ? QPointF(0, -height * .5 - 7 - qMin(rise, width * rise / qMax(1., run)) * .5)
                            : QPointF(width * .5 + 7 + qMin(run, height * run / rise) * .5, 0);
            QRectF label(0, 0, width, height);
            label.moveCenter(mid + offset);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(label, 4, 4);
            p.setPen(ink);
            p.drawText(label, Qt::AlignCenter, lengthText);
        }
    }
    p.restore();
}
} // namespace gams
