#include "editor_render.h"
#include <set>
#include "editor_sky.h"
#include "missing_texture.h"
#include "walk_lighting.h"
#include "walk_gpu.h"
#include "map_models.h"
#include <QtMath>
#include <QPainter>
#include <QThreadPool>
#include <QtConcurrentMap>
#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

namespace gams {
QVector3D EditorCamera::forward() const {
    const auto y = qDegreesToRadians(yaw), p = qDegreesToRadians(pitch);
    return {std::cos(y) * std::cos(p), std::sin(y) * std::cos(p), std::sin(p)};
}
QVector3D EditorCamera::right() const {
    const auto y = qDegreesToRadians(yaw);
    return {std::sin(y), -std::cos(y), 0};
}
static constexpr float teleportArrowLength = 28.f, teleportArrowHeadHalfWidth = 3.5f;
std::array<QVector3D, 9> teleportArrowTriangles(const ScenePoint& point, const EditorCamera& camera) {
    const auto start = point.position;
    auto side = QVector3D::crossProduct(point.forward, camera.eye - start).normalized();
    if (side.isNull()) side = camera.right();
    const auto shaft = side * 0.9f;
    const auto head = side * teleportArrowHeadHalfWidth;
    const auto base = start + point.forward * 20.f;
    const auto tip = start + point.forward * teleportArrowLength;
    return {start - shaft, start + shaft, base + shaft, start - shaft, base + shaft, base - shaft,
            base - head, base + head, tip};
}
namespace {
using Vertex = WalkViewVertex;
struct Pixel {
    double x, y;
    float inv, u, v, h{}, k{};
};
// Draw the marks only on visible fragments of this face, including along partially occluded edges.
void drawFaceMarkers(QImage& image, const QList<float>& depth, QPainter& wire, const QPolygonF& polygon,
                     const QPolygonF& corners, QPointF origin, QPointF u, QPointF v,
                     float invCenter, QPointF invGradient) {
    const bool wireframe = wire.isActive();
    auto dot = [&](QPoint p, QRgb color) {
        if (!image.rect().contains(p)) return;
        const QPointF sample(p.x() + .5, p.y() + .5);
        if (!polygon.containsPoint(sample, Qt::OddEvenFill)) return;
        const float inv = invCenter + QPointF::dotProduct(invGradient, sample - origin);
        const float drawn = depth[p.y() * image.width() + p.x()];
        if (inv > 0 && std::abs(drawn - inv) <= inv * .0001f) image.setPixel(p, color);
    };
    auto stroke = [&](QPointF a, QPointF b, QRgb color) {
        if (wireframe) {
            wire.setPen(QPen(QColor::fromRgb(color), 1));
            wire.drawLine(a, b);
            return;
        }
        const int steps = qMax(1, qCeil(QLineF(a,b).length()));
        for (int i=0; i<=steps; ++i) dot((a + (b-a)*(double(i)/steps)).toPoint(), color);
    };
    auto unit = [](QPointF p) { const auto n = std::hypot(p.x(), p.y()); return n > 1e-6 ? p/n : QPointF{}; };
    auto axis = [&](QPointF direction, QRgb color, bool isU) {
        const auto d = unit(direction);
        if (d.isNull()) return;
        const auto bounds = polygon.boundingRect();
        const double length = std::min({25., bounds.width()*.27, bounds.height()*.27});
        if (length < 4) return;
        const auto tip = origin + d * length;
        const QPointF side(-d.y(),d.x());
        stroke(origin + side, tip + side, qRgb(25,25,25));
        stroke(origin,tip,color);
        for (int sign : {-1,1}) stroke(tip,tip - d*4 + side*(sign*2),color);
        if (length < 13) return;
        const auto label = tip + d*5 - QPointF(2,3);
        if (isU) {
            stroke(label,label+QPointF(0,5),color);
            stroke(label+QPointF(0,5),label+QPointF(4,5),color);
            stroke(label+QPointF(4,5),label+QPointF(4,0),color);
        } else {
            stroke(label,label+QPointF(2,5),color);
            stroke(label+QPointF(2,5),label+QPointF(4,0),color);
        }
    };
    const auto white = qRgb(250,250,250);
    for (const auto& p : corners) {
        if (!image.rect().adjusted(-8,-8,8,8).contains(p.toPoint())) continue;
        const auto inside = p + unit(origin-p)*3;
        stroke(inside-QPointF(3,0),inside+QPointF(3,0),white);
        stroke(inside-QPointF(0,3),inside+QPointF(0,3),white);
    }
    axis(u, qRgb(255,211,60), true);
    axis(v, qRgb(58,235,255), false);
}
QList<Vertex> clipDepth(const QList<Vertex>& poly, float plane, bool near) {
    QList<Vertex> out;
    auto a = poly.last();
    for (auto b : poly) {
        const bool insideA = near ? a.view.z() >= plane : a.view.z() <= plane;
        const bool insideB = near ? b.view.z() >= plane : b.view.z() <= plane;
        if (insideA != insideB) {
            float t = (plane - a.view.z()) / (b.view.z() - a.view.z());
            out << Vertex{a.view + (b.view - a.view) * t, a.uv + (b.uv - a.uv) * t,
                          a.plane + (b.plane - a.plane) * t};
        }
        if (insideB)
            out << b;
        a = b;
    }
    return out;
}
enum class SelectionTint { None, Object, Face, CubeEdges };
constexpr int faceMaskAlpha = 85;
constexpr float coverageTolerance = .00001f;

// For a fixed row, each barycentric edge test is a linear inequality in x.
// Restrict wide bounding boxes to a conservative span, then use the original
// pixel test inside it (including its tolerance on shared triangle edges).
class TriangleScanBounds {
  public:
    TriangleScanBounds(Pixel a, Pixel b, Pixel c, double det, int left, int right, int top, int bottom)
        : enabled(right - left >= 32 && bottom - top >= 3), originY(c.y) {
        if (!enabled) return;
        const double sign = det > 0 ? 1. : -1.;
        const double x0 = sign * (b.y - c.y), y0 = sign * (c.x - b.x);
        const double x1 = sign * (c.y - a.y), y1 = sign * (a.x - c.x);
        const double dx = left + .5 - c.x;
        const auto maxX = std::max(std::abs(dx), std::abs(right + .5 - c.x));
        const auto maxY = std::max(std::abs(top + .5 - c.y), std::abs(bottom + .5 - c.y));
        const double area = std::abs(det);
        // Allow for rounding of both edge numerators, their divisions, and 1-i-j.
        const double error = 16 * std::numeric_limits<double>::epsilon() *
                             (area + maxX * (std::abs(x0) + std::abs(x1)) + maxY * (std::abs(y0) + std::abs(y1)));
        const double pad = area * coverageTolerance + error;
        auto edge = [=](double x, double y, double bias) {
            return Edge{x * dx + bias + pad, y, x == 0 ? 0 : 1 / x};
        };
        edges = {edge(x0, y0, 0), edge(x1, y1, 0), edge(-x0-x1, -y0-y1, area)};
    }

    bool restrictRow(int y, int& left, int& right) const {
        if (!enabled) return true;
        const double dy = y + .5 - originY;
        double first = 0, last = right - left;
        for (const auto& edge : edges) {
            const double value = edge.atLeft + edge.slopeY * dy;
            if (edge.inverseX > 0) first = std::max(first, -value * edge.inverseX);
            else if (edge.inverseX < 0) last = std::min(last, -value * edge.inverseX);
            else if (value < 0) return false;
        }
        if (first > last) return false;
        right = left + int(std::ceil(last));
        left += int(first);
        return true;
    }
  private:
    struct Edge { double atLeft, slopeY, inverseX; };
    std::array<Edge, 3> edges;
    bool enabled;
    double originY;
};

// The editor's WAD cache uses ARGB32. Keep Qt's decoder for indexed model skins
// and other image formats, and respect the byte stride of each image.
struct TextureSampler {
    explicit TextureSampler(const QImage* source)
        : image(source), width(source ? source->width() : 0), height(source ? source->height() : 0),
          widthMask(mask(width)), heightMask(mask(height)),
          pixels(source && (source->format() == QImage::Format_ARGB32 || source->format() == QImage::Format_RGB32)
                 ? source->constBits() : nullptr), stride(pixels ? source->bytesPerLine() : 0) {}

    static int mask(int size) { return size > 0 && (size & (size - 1)) == 0 ? size - 1 : -1; }
    static int wrap(double uv, int size, int mask) {
        if (uv >= 0 && uv < size) return int(uv);
        if (uv >= -2147483648.0 && uv < 2147483648.0) {
            const int cell = int(std::floor(uv));
            if (mask >= 0) return cell & mask;
            const int remainder = cell % size;
            return remainder < 0 ? remainder + size : remainder;
        }
        const auto remainder = std::fmod(std::floor(uv), double(size));
        return int(remainder < 0 ? remainder + size : remainder);
    }
    QRgb at(int u, int v) const {
        return pixels ? reinterpret_cast<const QRgb*>(pixels + v * stride)[u] : image->pixel(u, v);
    }

    const QImage* image;
    int width, height, widthMask, heightMask;
    const uchar* pixels;
    qsizetype stride;
};

// A triangle owns its depth tests and blending until every band finishes.
// Small triangles (including single-pixel picks) stay on the calling thread.
template<class DrawRow>
void drawScanlines(int top, int bottom, int width, DrawRow&& draw) {
    constexpr int pixelsPerBand = 32768;
    const int height = bottom - top + 1;
    const auto pixels = qint64(width) * height;
    auto rows = [&](int first, int end) {
        for (int y = first; y < end; ++y) draw(y);
    };
    if (pixels < 2 * pixelsPerBand || height < 2) {
        rows(top, bottom + 1);
        return;
    }
    struct Workers : QThreadPool {
        Workers() { setMaxThreadCount(std::clamp(QThread::idealThreadCount(), 1, 4)); }
    };
    static Workers pool;
    const int bands = int(std::min<qint64>({pool.maxThreadCount(), height, pixels / pixelsPerBand}));
    if (bands == 1) { rows(top, bottom + 1); return; }
    std::array<int, 4> indices{0, 1, 2, 3};
    QtConcurrent::blockingMap(&pool, indices.begin(), indices.begin() + bands, [&](int band) {
        rows(top + height * band / bands, top + height * (band + 1) / bands);
    });
}

void triangle(QImage& image, QList<float>& depth, Pixel a, Pixel b, Pixel c, const QImage* tex, QRgb flat,
              float light, SelectionTint tint, const EditorCamera& camera, bool surface = false, int alpha = 255,
              bool sky = false, const WalkLightmap* lighting = nullptr, int pointId = -1) {
    const bool skyPass = sky && camera.dynamicSky;
    const auto forward = skyPass ? camera.forward() : QVector3D{};
    const auto skyRight = skyPass ? camera.right() : QVector3D{};
    const auto up = QVector3D::crossProduct(skyRight, forward);
    const float lens = image.width() * camera.focalRatio;
    // Near-clipped room-sized faces can project millions of pixels beyond the viewport.
    // Keep their edge weights in double precision until the final depth comparison.
    const double det = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
    if (std::abs(det) < 0.001f)
        return;
    int left = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
    int right = std::min(image.width() - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
    int top = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
    int bottom = std::min(image.height() - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
    if (left > right || top > bottom) return;
    const int stride = image.width();
    const TextureSampler sampler(tex);
    auto* colors = image.bits();
    const auto colorStride = image.bytesPerLine();
    auto* idPixels = camera.pointIds ? camera.pointIds->bits() : nullptr;
    const auto idStride = idPixels ? camera.pointIds->bytesPerLine() : 0;
    auto* depths = depth.data();
    const TriangleScanBounds bounds(a, b, c, det, left, right, top, bottom);
    drawScanlines(top, bottom, right - left + 1, [&](int y) {
        int first = left, last = right;
        if (!bounds.restrictRow(y, first, last)) return;
        auto* row = reinterpret_cast<QRgb*>(colors + y * colorStride);
        auto* ids = idPixels ? reinterpret_cast<quint32*>(idPixels + y * idStride) : nullptr;
        for (int x = first; x <= last; ++x) {
            const double dx = x + 0.5 - c.x, dy = y + 0.5 - c.y;
            const double i = ((b.y - c.y) * dx + (c.x - b.x) * dy) / det;
            const double j = ((c.y - a.y) * dx + (a.x - c.x) * dy) / det, k = 1 - i - j;
            if (std::min({i, j, k}) < -coverageTolerance)
                continue;
            const float z = float(i * a.inv + j * b.inv + k * c.inv);
            auto& old = depths[y * stride + x];
            if (z <= old)
                continue;
            const double s = (i * a.u + j * b.u + k * c.u) / z, t = (i * a.v + j * b.v + k * c.v) / z;
            QRgb color = flat;
            if (sampler.width && sampler.height) {
                if (!std::isfinite(s) || !std::isfinite(t))
                    continue;
                const int u = TextureSampler::wrap(s, sampler.width, sampler.widthMask);
                const int v = TextureSampler::wrap(t, sampler.height, sampler.heightMask);
                color = sampler.at(u, v);
                if (camera.filter) {
                    const int nextU = u + 1 == sampler.width ? 0 : u + 1;
                    const int nextV = v + 1 == sampler.height ? 0 : v + 1;
                    const auto rightPixel = sampler.at(nextU, v), below = sampler.at(u, nextV),
                               diagonal = sampler.at(nextU, nextV);
                    auto blend = [&](auto channel) {
                        return qRound(std::lerp(
                            std::lerp(double(channel(color)), double(channel(rightPixel)), s - std::floor(s)),
                            std::lerp(double(channel(below)), double(channel(diagonal)), s - std::floor(s)),
                            t - std::floor(t)));
                    };
                    color =
                        qRgba(blend([](QRgb x) { return qRed(x); }), blend([](QRgb x) { return qGreen(x); }),
                              blend([](QRgb x) { return qBlue(x); }), blend([](QRgb x) { return qAlpha(x); }));
                }
                if (camera.masked && qAlpha(color) < 128)
                    continue;
            }
            old = z;
            int r = int(qRed(color) * light), g = int(qGreen(color) * light), bl = int(qBlue(color) * light);
            if (lighting) {
                const auto gain =
                    lighting->sample((i * a.h + j * b.h + k * c.h) / z, (i * a.k + j * b.k + k * c.k) / z);
                r = int(std::min(255.f, qRed(color) * gain.x()));
                g = int(std::min(255.f, qGreen(color) * gain.y()));
                bl = int(std::min(255.f, qBlue(color) * gain.z()));
            }
            color = tint == SelectionTint::Object ? qRgb((r + 510) / 3, g / 3, bl / 3) : qRgb(r, g, bl);
            if (skyPass && camera.sky && camera.sky->available()) {
                const auto ray = forward + skyRight * ((x + .5f - image.width() * .5f) / lens) +
                                 up * ((image.height() * .5f - y - .5f) / lens);
                color = camera.sky->sample(ray);
            } else if (skyPass) {
                const float height = qBound(
                    0.f,
                    float(.5 - (y - image.height() * .5) / (image.width() * camera.focalRatio) + forward.z()),
                    1.f);
                const float cloud =
                    .5f +
                    .5f * std::sin(float(camera.skySeconds * .35 + camera.yaw * .025 + x * 4. / image.width()));
                color = qRgb(int(130 - 76 * height + 13 * cloud), int(173 - 73 * height + 12 * cloud),
                             int(202 - 30 * height + 10 * cloud));
            }
            if (surface && (camera.gridStep || camera.uvGrid)) {
                const double footprint = std::max(.01, 1. / (z * image.width() * camera.focalRatio));
                auto line = [&](double value, double step) {
                    return footprint < step * .42 &&
                           std::abs(std::remainder(value, step)) <= std::min(step * .22, footprint * .7);
                };
                if (camera.gridStep && (line((i * a.h + j * b.h + k * c.h) / z, camera.gridStep) ||
                                        line((i * a.k + j * b.k + k * c.k) / z, camera.gridStep)))
                    color = qRgb(82, 210, 220);
                if (camera.uvGrid && line(s, 16))
                    color = qRgb(245, 58, 44);
                if (camera.uvGrid && line(t, 16))
                    color = qRgb(77, 238, 68);
            }
            if (tint == SelectionTint::CubeEdges && std::max(std::abs(s), std::abs(t)) > .92)
                color = qRgb(255, 69, 69);
            if (tint == SelectionTint::Face) {
                constexpr int base = 255 - faceMaskAlpha;
                color = qRgb((base * qRed(color) + faceMaskAlpha * 255) / 255,
                             base * qGreen(color) / 255, base * qBlue(color) / 255);
            }
            if (alpha < 255) {
                const auto background = row[x];
                auto blend = [&](int src, int dst) { return (alpha * src + (255 - alpha) * dst) / 255; };
                color = qRgb(blend(qRed(color), qRed(background)), blend(qGreen(color), qGreen(background)),
                             blend(qBlue(color), qBlue(background)));
            }
            row[x] = color;
            if (ids) ids[x] = pointId + 1;
        }
    });
}
} // namespace
std::optional<QLineF> projectSegment(QVector3D a, QVector3D b, const EditorCamera& camera, QSize size) {
    const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right,forward);
    a -= camera.eye;
    b -= camera.eye;
    float za = QVector3D::dotProduct(a,forward), zb = QVector3D::dotProduct(b,forward);
    if (za > zb) { std::swap(za,zb); std::swap(a,b); }
    if (zb < 1 || (camera.farClip > 0 && za > camera.farClip)) return {};
    const auto delta = b-a;
    if (camera.farClip > 0 && zb > camera.farClip)
        b = a + delta*((camera.farClip-za)/(zb-za));
    if (za < 1) a += delta*((1-za)/(zb-za));
    auto pixel = [&](QVector3D p) {
        const auto k = size.width()*camera.focalRatio / QVector3D::dotProduct(p,forward);
        return QPointF(size.width()*.5+k*QVector3D::dotProduct(p,right),
                       size.height()*.5-k*QVector3D::dotProduct(p,up));
    };
    return QLineF(pixel(a),pixel(b));
}
QPolygonF projectPolygon(const QList<QVector3D>& vertices, const EditorCamera& camera, QSize size) {
    if (vertices.size() < 3)
        return {};
    const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right, forward);
    QList<Vertex> polygon;
    for (auto vertex : vertices) {
        const auto v = vertex - camera.eye;
        polygon.append(
            {{QVector3D::dotProduct(v, right), QVector3D::dotProduct(v, up), QVector3D::dotProduct(v, forward)},
             {}});
    }
    polygon = clipDepth(polygon, 1, true);
    if (!polygon.isEmpty() && camera.farClip > 0)
        polygon = clipDepth(polygon, camera.farClip, false);
    QPolygonF screen;
    for (const auto& vertex : polygon) {
        const auto k = size.width() * camera.focalRatio / vertex.view.z();
        screen.append({size.width() * 0.5 + k * vertex.view.x(), size.height() * 0.5 - k * vertex.view.y()});
    }
    return screen;
}
static QImage rasterizeMap(const BrushScene& scene, const EditorCamera& camera, QSize viewport,
                 const QHash<QString, QImage>& textures, int entity, int brush, int hiddenGroups,
                 const BrushKeys& selection, QVector3D selectionDelta, RenderStyle style,
                 bool highlightSelection, const QList<FaceKey>* selectedFaces, bool showFaceMask,
                 QPoint pixel = {}, MapSurfaceHit* hit = nullptr, WalkGpu* gpu = nullptr, std::stop_token stop = {}) {
    // For a placement click, rasterize only the pixel under the cursor with the usual projection.
    const QSize size = hit ? QSize(1, 1) : viewport;
    const float centerX = viewport.width() * .5f - pixel.x();
    const float centerY = viewport.height() * .5f - pixel.y();
    QImage image(size, QImage::Format_RGB32);
    if (image.isNull())
        return image;
    if (camera.pointIds) {
        if (camera.pointIds->size() != size || camera.pointIds->format() != QImage::Format_ARGB32)
            *camera.pointIds = QImage(size, QImage::Format_ARGB32);
        if (camera.pointIds->isNull()) return {};
        camera.pointIds->fill(0);
    }
    QList<float> depth;
    depth.resizeForOverwrite(qsizetype(size.width()) * size.height());
    if (!gpu) {
        image.fill(qRgb(28, 34, 41));
        depth.fill(0);
    }
    const auto f = camera.forward(), r = camera.right(), up = QVector3D::crossProduct(r, f);
    const float lens = viewport.width() * camera.focalRatio;
    // Allow a pixel around the viewport for wireframe strokes.
    const float horizontal = (viewport.width() * .5f + 1) / lens;
    const float vertical = (viewport.height() * .5f + 1) / lens;
    const std::array<QVector3D, 4> sides{f * horizontal + r, f * horizontal - r,
                                         f * vertical + up, f * vertical - up};
    QPainter wire;
    if (style == RenderStyle::Wireframe)
        wire.begin(&image);
    auto view = [&](QVector3D p) {
        p -= camera.eye;
        return QVector3D(QVector3D::dotProduct(p, r), QVector3D::dotProduct(p, up),
                         QVector3D::dotProduct(p, f));
    };
    auto project = [&](const Vertex& v) {
        const float inv = 1 / v.view.z();
        return Pixel{centerX + double(v.view.x()) * lens * inv,
                     centerY - double(v.view.y()) * lens * inv,
                     inv,
                     float(v.uv.x()) * inv,
                     float(v.uv.y()) * inv,
                     float(v.plane.x()) * inv,
                     float(v.plane.y()) * inv};
    };
    auto opacity = [&](const auto& object) {
        if (!camera.entityOpacity || !object.renderMode)
            return 255;
        const int base = object.renderAmount, effect = object.renderEffect;
        if (camera.animationFrame < 0 || effect < 1 || effect > 13)
            return base;
        const double t = camera.animationFrame * 0.1;
        if (effect <= 4) { // Narrow/wide pulse at two speeds.
            const double wave = std::sin(t * (effect % 2 ? 2.0 : 8.0));
            return std::clamp(base + qRound((effect <= 2 ? 16 : 64) * wave), 0, 255);
        }
        if (effect <= 8) {
            const int change = qRound(t * (effect % 2 ? 25.0 : 100.0));
            return std::clamp(base + (effect <= 6 ? -change : change), 0, 255);
        }
        if (effect <= 11)
            return std::sin(t * (effect == 9 ? 4.0 : effect == 10 ? 16.0 : 28.0)) >= 0 ? base : 0;
        const double rate = effect == 12 ? 3.0 : 9.0;
        return std::sin(t * rate) + std::sin(t * rate * 1.71) >= -0.35 ? base : 0;
    };
    BrushKeys overlayBrushes;
    std::set<FaceKey> markedFaces;
    if (selectedFaces) {
        for (const auto& key : *selectedFaces) overlayBrushes.insert({key[0], key[1]});
        markedFaces.insert(selectedFaces->begin(), selectedFaces->end());
    }
    if (camera.surfacePreview)
        for (const auto& [key, surface] : *camera.surfacePreview) overlayBrushes.insert({key[0], key[1]});
    if (gpu && !gpu->begin(size, camera.focalRatio, camera.filter, camera.masked, camera.gridStep, camera.uvGrid))
        return {};
    QList<const SceneBrush*> deferredBrushes;
    auto pass = WalkGpu::BrushPass::Stream;
    if (gpu && camera.cacheStaticBrushes && !camera.lighting && !camera.surfacePreview && selectionDelta.isNull() &&
        (!highlightSelection || (brush < 0 && selection.isEmpty() && (!selectedFaces || selectedFaces->isEmpty()))))
        pass = gpu->prepareStaticBrushes(scene, camera, textures, style, hiddenGroups);
    bool worldSpace = pass == WalkGpu::BrushPass::Upload;
    bool deferredOnly = false;
    struct Translucent {
        const SceneBrush* brush;
        const ScenePoint* point;
        float depth;
        int alpha;
        int faceIndex = -1;
    };
    QList<Translucent> transparent;
    const bool toolTransparency = camera.transparentToolTextures && !hit && style != RenderStyle::Wireframe;
    auto drawBrush = [&](const SceneBrush& solid, int alpha, int onlyFace = -1) {
        if (!alpha || (solid.displayGroups & hiddenGroups))
            return;
        const bool selected =
            (solid.entity == entity && solid.index == brush) || selection.contains({solid.entity, solid.index});
        const auto delta = selected ? selectionDelta : QVector3D{};
        // Surface-edit overlays can extend beyond the original bounds.
        if (!worldSpace && !overlayBrushes.contains({solid.entity, solid.index}) && solid.low != solid.high) {
            const auto center = (solid.low + solid.high) * .5f + delta - camera.eye;
            const auto half = (solid.high - solid.low) * .5f;
            for (const auto& normal : sides) {
                const float radius = std::abs(normal.x()) * half.x() + std::abs(normal.y()) * half.y() +
                                     std::abs(normal.z()) * half.z();
                if (QVector3D::dotProduct(center, normal) + radius < -.01f) return;
            }
        }
        const auto flatColor =
            style == RenderStyle::Flat
                ? QColor::fromHsv(int((201u + 43u * solid.entity + 137u * solid.index) % 360u), 177, 215).rgb()
                : qRgb(151, 171, 179);
        const int end = onlyFace < 0 ? int(solid.faces.size()) : onlyFace + 1;
        for (int faceIndex = std::max(0, onlyFace); faceIndex < end; ++faceIndex) {
            const FaceKey keyFace{solid.entity, solid.index, faceIndex};
            const BrushSurface* surface = &solid.faces[faceIndex];
            if (camera.surfacePreview) {
                const auto it = camera.surfacePreview->find(keyFace);
                if (it != camera.surfacePreview->end()) surface = &it->second;
            }
            const auto& face = *surface;
            const auto name = face.texture.toUpper();
            const int group = textureDisplayGroup(name);
            if (hiddenGroups & group)
                continue;
            int normalAxis = 0;
            for (int axis = 1; axis < 3; ++axis)
                if (std::abs(face.inward[axis]) > std::abs(face.inward[normalAxis]))
                    normalAxis = axis;
            const bool marked =
                highlightSelection &&
                (selectedFaces ? markedFaces.contains(keyFace) : selected);
            const bool dynamicSky = camera.dynamicSky && name == "SKY";
            const bool markersOnly = marked && selectedFaces && !showFaceMask && !dynamicSky;
            const bool translucentTool = toolTransparency && group;
            const bool deferred = (marked && selectedFaces) || dynamicSky || translucentTool;
            if (deferredOnly && !deferred) continue;
            if (gpu && deferred) {
                if (deferredBrushes.isEmpty() || deferredBrushes.last() != &solid)
                    deferredBrushes.append(&solid);
                // With the mask hidden, keep the original GPU texels when the user
                // selects another face. Only its depth-tested markers need readback.
                if (translucentTool || !markersOnly) continue;
            }
            const bool maskedSelection = marked && selectedFaces && showFaceMask;
            if (wire.isActive())
                wire.setPen(marked && !selectedFaces ? QColor("#ff4545") : QColor("#a4c5d4"));
            if (!worldSpace && style != RenderStyle::Wireframe &&
                QVector3D::dotProduct(face.inward, camera.eye - delta) > face.distance + 0.01f)
                continue;
            if (toolTransparency && onlyFace < 0 && (translucentTool || alpha < 255)) {
                if (face.vertices.size() < 3) continue;
                QVector3D center;
                for (const auto& vertex : face.vertices) center += vertex;
                center /= float(face.vertices.size());
                transparent.append({&solid, nullptr, view(center + delta).z(),
                                    translucentTool ? (alpha + 1) / 2 : alpha, faceIndex});
                continue;
            }
            QList<Vertex> input;
            input.reserve(face.vertices.size());
            float nearZ = std::numeric_limits<float>::infinity(), farZ = -nearZ;
            for (auto p : face.vertices) {
                const auto position = worldSpace ? p : view(p + delta);
                nearZ = std::min(nearZ, position.z());
                farZ = std::max(farZ, position.z());
                input << Vertex{position,
                                {QVector3D::dotProduct(p, face.u) + face.shift.x(),
                                 QVector3D::dotProduct(p, face.v) + face.shift.y()},
                                {(p + delta)[(normalAxis + 1) % 3], (p + delta)[(normalAxis + 2) % 3]}};
            }
            if (!worldSpace && (farZ < 1 || (camera.farClip > 0 && nearZ > camera.farClip))) continue;
            QList<Vertex> clipped;
            const bool clipNear = !worldSpace && nearZ < 1;
            if (clipNear) clipped = clipDepth(input, 1, true);
            const auto& nearPolygon = clipNear ? clipped : input;
            if (nearPolygon.isEmpty()) continue;
            const bool clipFar = !worldSpace && camera.farClip > 0 && farZ > camera.farClip;
            if (clipFar) clipped = clipDepth(nearPolygon, camera.farClip, false);
            const auto& poly = clipFar ? clipped : nearPolygon;
            if (poly.size() < 3)
                continue;
            auto markers = [&] {
                if (!marked || !selectedFaces) return;
                QPolygonF outline, corners;
                QVector3D centerView;
                for (const auto& vertex : poly) {
                    const auto at = project(vertex);
                    outline << QPointF(at.x, at.y);
                    centerView += vertex.view;
                }
                for (const auto& vertex : input) {
                    if (vertex.view.z() < 1 || (camera.farClip > 0 && vertex.view.z() > camera.farClip)) continue;
                    const auto at = project(vertex);
                    corners << QPointF(at.x,at.y);
                }
                centerView /= float(poly.size());
                const auto center = project({centerView, {}, {}});
                auto axis = [&](QVector3D along, QVector3D across) {
                    auto tangent = QVector3D::crossProduct(across, face.inward);
                    if (QVector3D::dotProduct(tangent, along) < 0) tangent = -tangent;
                    const float dz = QVector3D::dotProduct(tangent, f);
                    return QPointF(QVector3D::dotProduct(tangent,r) - centerView.x()*center.inv*dz,
                                   -QVector3D::dotProduct(tangent,up) + centerView.y()*center.inv*dz);
                };
                const auto dist = QVector3D::dotProduct(face.inward, face.vertices.first()+delta-camera.eye);
                if (std::abs(dist) < 1e-6f) return;
                const QPointF gradient(QVector3D::dotProduct(face.inward,r)/(lens*dist),
                                       -QVector3D::dotProduct(face.inward,up)/(lens*dist));
                drawFaceMarkers(image,depth,wire,outline,corners,{center.x,center.y},
                                axis(face.u,face.v),axis(face.v,face.u),center.inv,gradient);
            };
            if (deferredOnly && markersOnly) {
                markers();
                continue;
            }
            if (style == RenderStyle::Wireframe) {
                QPolygonF outline;
                for (const auto& vertex : poly) {
                    const auto at = project(vertex);
                    outline << QPointF(at.x, at.y);
                }
                if (maskedSelection) wire.setBrush(QColor(255, 0, 0, faceMaskAlpha));
                wire.drawPolygon(outline);
                if (maskedSelection) wire.setBrush(Qt::NoBrush);
                markers();
                continue;
            }
            const float light =
                style == RenderStyle::Textured
                    ? 1.0f
                    : 0.65f + 0.32f * QVector3D::dotProduct(-face.inward, QVector3D(-0.3f, -0.4f, 0.86f));
            auto tex = textures.constFind(name);
            if (camera.animationFrame >= 0 && name.size() >= 2 && name[0] == '+' && name[1].isDigit() &&
                tex != textures.cend() && tex->cacheKey() != missingMapTexture().cacheKey()) {
                int frames = 0;
                const auto suffix = name.mid(2);
                while (frames < 10) {
                    const auto frame = textures.constFind("+" + QString::number(frames) + suffix);
                    if (frame == textures.cend() || frame->cacheKey() == missingMapTexture().cacheKey()) break;
                    ++frames;
                }
                if (frames) tex = textures.constFind("+" + QString::number(camera.animationFrame % frames) + suffix);
            }
            const auto* lighting = camera.lighting && style == RenderStyle::Shaded && name != "SKY"
                ? camera.lighting->surface(solid, faceIndex, normalAxis) : nullptr;
            const auto tint = maskedSelection ? SelectionTint::Face :
                              marked && !selectedFaces ? SelectionTint::Object : SelectionTint::None;
            if (gpu) {
                gpu->face(poly, keyFace, style == RenderStyle::Flat || tex == textures.cend() ? nullptr : &tex.value(),
                          flatColor, light, lighting, tint == SelectionTint::Object);
                continue;
            }
            const float previousDepth = hit ? depth.front() : 0.f;
            const auto first = project(poly[0]);
            auto previous = project(poly[1]);
            for (int i = 2; i < poly.size(); ++i) {
                const auto next = project(poly[i]);
                triangle(image, depth, first, previous, next,
                         style == RenderStyle::Flat || tex == textures.cend() ? nullptr : &tex.value(),
                         flatColor, light, tint, camera, true, alpha, name == "SKY", lighting);
                previous = next;
            }
            if (hit && depth.front() > previousDepth)
                *hit = {face.vertices.front() + delta, -face.inward, solid.entity, solid.index};
            markers();
        }
    };
    const float cubeDepthExtent = pointCubeHalfSize * (std::abs(f.x()) + std::abs(f.y()) + std::abs(f.z()));
    auto drawPoint = [&](const ScenePoint& point, int alpha) {
        if (!alpha)
            return;
        const auto p = view(point.position);
        const bool centerClipped = p.z() < 1 || (camera.farClip > 0 && p.z() > camera.farClip);
        const bool teleport = point.isTeleportDestination();
        const bool direction = teleport && !point.forward.isNull();
        const float depthExtent = direction ? teleportArrowLength + teleportArrowHeadHalfWidth : cubeDepthExtent;
        if (p.z() + depthExtent < 1 || (camera.farClip > 0 && p.z() - depthExtent > camera.farClip)) return;
        const auto* sprite = camera.models ? camera.models->sprite(point.entity) : nullptr;
        if (sprite) {
            if (centerClipped || (hit && sprite->editorIcon)) return;
            const auto& asset = *sprite->asset;
            const auto& frame = asset.frames[sprite->frameAt(camera.spriteSeconds)];
            const double k = lens / p.z();
            const double step = k * sprite->scale;
            const double x0 = centerX + k * p.x() + frame.origin.x() * step;
            const double y0 = centerY - k * p.y() - frame.origin.y() * step;
            const QRectF bounds(x0, y0, frame.size.width() * step, frame.size.height() * step);
            if (wire.isActive()) {
                wire.setPen(point.entity == entity ? QColor("#ff4545") : QColor("#a4c5d4"));
                wire.drawRect(bounds);
                return;
            }
            const QRect visible = bounds.intersected(QRectF(image.rect())).toAlignedRect();
            const float inv = 1 / p.z();
            const auto* pixels = reinterpret_cast<const uchar*>(asset.bytes.constData() + frame.offset);
            for (int y = visible.top(); y <= visible.bottom(); ++y) {
                const int v = int(std::floor((y + .5 - y0) / step));
                if (v < 0 || v >= frame.size.height()) continue;
                auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
                auto* ids = camera.pointIds ? reinterpret_cast<quint32*>(camera.pointIds->scanLine(y)) : nullptr;
                for (int x = visible.left(); x <= visible.right(); ++x) {
                    const int u = int(std::floor((x + .5 - x0) / step));
                    if (u < 0 || u >= frame.size.width()) continue;
                    auto& z = depth[y * image.width() + x];
                    if (inv <= z) continue;
                    const int index = pixels[v * frame.size.width() + u];
                    if (asset.format == 3 && index == 255) continue;
                    const int a = asset.format == 2 ? alpha * index / 255 : alpha;
                    QRgb color = asset.palette[asset.format == 2 ? 255 : index];
                    const bool additive = asset.format == 1 || point.renderMode == 5;
                    if (!a || (additive && !(color & 0xffffff))) continue;
                    if (highlightSelection && point.entity == entity)
                        color = qRgb((qRed(color) + 510) / 3, qGreen(color) / 3, qBlue(color) / 3);
                    const auto back = row[x];
                    auto blend = [&](int src, int dst) {
                        return additive ? std::min(255, dst + a * src / 255) : (a * src + (255 - a) * dst) / 255;
                    };
                    row[x] = qRgb(blend(qRed(color), qRed(back)), blend(qGreen(color), qGreen(back)),
                                  blend(qBlue(color), qBlue(back)));
                    z = inv;
                    if (hit) *hit = {point.position, -f};
                    if (ids) ids[x] = point.entity + 1;
                }
            }
            return;
        }
        const auto* model = camera.models ? camera.models->get(point.entity) : nullptr;
        if (model &&
            (!camera.modelDistance || (point.position - camera.eye).length() <= camera.modelDistance)) {
            if (centerClipped) return;
            if (wire.isActive()) {
                wire.setPen(point.entity == entity ? QColor("#ff4545") : QColor("#a4c5d4"));
            }
            model->faces(
                camera.modelSeconds, [&](const auto& face, const mdl::Triangle& tri, const QImage* tex) {
                    std::array<Vertex, 3> input;
                    for (int i = 0; i < 3; ++i)
                        input[i] = {view(face[i]), QPointF(tri.corners[i].s, tri.corners[i].t)};
                    const auto [nearZ, farZ] = std::minmax({input[0].view.z(), input[1].view.z(), input[2].view.z()});
                    if (farZ < 1 || (camera.farClip > 0 && nearZ > camera.farClip)) return;
                    std::span<const Vertex> poly(input);
                    QList<Vertex> clipped;
                    if (nearZ < 1 || (camera.farClip > 0 && farZ > camera.farClip)) {
                        clipped = QList<Vertex>(input.begin(), input.end());
                        if (nearZ < 1) clipped = clipDepth(clipped, 1, true);
                        if (!clipped.isEmpty() && camera.farClip > 0 && farZ > camera.farClip)
                            clipped = clipDepth(clipped, camera.farClip, false);
                        poly = {clipped.constData(), size_t(clipped.size())};
                    }
                    if (poly.size() < 3)
                        return;
                    if (wire.isActive()) {
                        QPolygonF polygon;
                        for (const auto& v : poly) {
                            auto at = project(v);
                            polygon << QPointF(at.x, at.y);
                        }
                        wire.drawPolygon(polygon);
                    } else {
                        const float previousDepth = hit ? depth.front() : 0.f;
                        for (size_t i = 1; i + 1 < poly.size(); ++i)
                            triangle(image, depth, project(poly[0]), project(poly[i]), project(poly[i + 1]),
                                     style == RenderStyle::Flat ? nullptr : tex, qRgb(160, 178, 182), 1,
                                     highlightSelection && point.entity == entity ? SelectionTint::Object : SelectionTint::None,
                                     camera, false, alpha,
                                     false, nullptr, point.entity);
                        if (hit && depth.front() > previousDepth) {
                            auto normal = QVector3D::normal(face[1] - face[0], face[2] - face[0]);
                            if (QVector3D::dotProduct(normal, camera.eye - face[0]) < 0) normal = -normal;
                            *hit = {face[0], normal};
                        }
                    }
                });
            return;
        }
        if (hit) return; // The editor's point marker has no map surface.
        // Draw only the axis-aligned faces that face the eye. The same triangles
        // supply visible pixels, depth and picking IDs in both render backends.
        const QVector3D eye = camera.eye - point.position;
        const auto& colors = teleport ? teleportMarkerColors : pointMarkerColors;
        constexpr std::array<QPoint, 4> corners{QPoint(-1,-1), QPoint(1,-1), QPoint(1,1), QPoint(-1,1)};
        const auto tint = highlightSelection && point.entity == entity ? SelectionTint::CubeEdges : SelectionTint::None;
        const auto drawMarkerFace = [&](QList<Vertex> face, QRgb color, SelectionTint faceTint) {
            face = clipDepth(face, 1, true);
            if (!face.isEmpty() && camera.farClip > 0)
                face = clipDepth(face, camera.farClip, false);
            for (int i = 2; i < face.size(); ++i)
                triangle(image, depth, project(face[0]), project(face[i-1]), project(face[i]), nullptr,
                         color, 1.f, faceTint, camera, false, alpha, false, nullptr, point.entity);
        };
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(eye[axis]) <= pointCubeHalfSize) continue;
            QVector3D offset;
            offset[axis] = std::copysign(pointCubeHalfSize, eye[axis]);
            QList<Vertex> face;
            for (const auto corner : corners) {
                offset[(axis + 1) % 3] = corner.x() * pointCubeHalfSize;
                offset[(axis + 2) % 3] = corner.y() * pointCubeHalfSize;
                face.append({view(point.position + offset), QPointF(corner), {}});
            }
            drawMarkerFace(std::move(face), colors[axis], tint);
        }
        if (direction) {
            const auto verts = teleportArrowTriangles(point, camera);
            for (size_t i = 0; i < verts.size(); i += 3)
                drawMarkerFace({{view(verts[i]), {}, {}}, {view(verts[i + 1]), {}, {}}, {view(verts[i + 2]), {}, {}}},
                               entityDirectionColor, SelectionTint::None);
        }
    };
    QList<const SceneBrush*> softwareBrushes;
    auto submitBrush = [&](const SceneBrush& solid) {
        const int alpha = opacity(solid);
        if (!alpha) return;
        if (alpha < 255 && !toolTransparency)
            transparent.append({&solid, nullptr, view((solid.low + solid.high) * .5f).z(), alpha});
        else if (alpha < 255 || (pass != WalkGpu::BrushPass::Stream && camera.entityOpacity && solid.hasAnimatedOpacity()))
            softwareBrushes.append(&solid);
        else if (pass == WalkGpu::BrushPass::Reuse)
            deferredBrushes.append(&solid); // Only composited faces need another pass.
        else
            drawBrush(solid, alpha);
    };
    if (pass == WalkGpu::BrushPass::Reuse) {
        for (auto i : gpu->compositedBrushes()) submitBrush(scene.brushes[i]);
    } else {
        for (const auto& solid : scene.brushes) {
            if (stop.stop_requested()) return {};
            submitBrush(solid);
        }
    }
    QSet<int> gpuModels;
    if (gpu && camera.models) {
        QMatrix4x4 viewMatrix;
        auto viewRow = [&](QVector3D axis) { return QVector4D(axis, -QVector3D::dotProduct(axis, camera.eye)); };
        viewMatrix.setRow(0, viewRow(r));
        viewMatrix.setRow(1, viewRow(up));
        viewMatrix.setRow(2, viewRow(f));
        for (const auto& point : scene.points) {
            const auto* model = camera.models->get(point.entity);
            if (!model || opacity(point) != 255 || camera.models->sprite(point.entity)) continue;
            const float z = view(point.position).z();
            if (z < 1 || (camera.farClip > 0 && z > camera.farClip) ||
                (camera.modelDistance && (point.position - camera.eye).length() > camera.modelDistance)) continue;
            gpu->model(*model, camera, viewMatrix, style, point.entity, highlightSelection && point.entity == entity);
            gpuModels.insert(point.entity);
        }
    }
    if (gpu && !gpu->resolve(image, depth, camera.pointIds)) return {};
    worldSpace = false;
    gpu = nullptr; // Transparent surfaces share depth with models and sprites.
    deferredOnly = true;
    for (const auto* solid : deferredBrushes) drawBrush(*solid, 255);
    deferredOnly = false;
    for (const auto* solid : softwareBrushes) drawBrush(*solid, opacity(*solid));
    for (const auto& point : scene.points) {
        if (gpuModels.contains(point.entity)) continue;
        const int alpha = opacity(point);
        if (!alpha) continue;
        if (alpha < 255 || (camera.models && camera.models->sprite(point.entity)))
            transparent.append({nullptr, &point, view(point.position).z(), alpha});
        else
            drawPoint(point, alpha);
    }
    std::stable_sort(transparent.begin(), transparent.end(), [](auto a, auto b) { return a.depth > b.depth; });
    for (const auto& item : transparent) {
        if (item.brush)
            drawBrush(*item.brush, item.alpha, item.faceIndex);
        else
            drawPoint(*item.point, item.alpha);
    }
    if (wire.isActive())
        wire.end();
    return image;
}

QImage renderMapGpu(WalkGpu& gpu, const BrushScene& scene, const EditorCamera& camera, QSize size,
                        const QHash<QString, QImage>& textures, int entity, int brush, const BrushKeys& selection,
                        QVector3D delta, RenderStyle style, bool highlight, int hiddenGroups, const QList<FaceKey>* faces, bool faceMask) {
    if (style == RenderStyle::Wireframe) return {};
    return rasterizeMap(scene, camera, size, textures, entity, brush, hiddenGroups, selection, delta, style,
                        highlight, faces, faceMask, {}, nullptr, &gpu);
}
QImage renderShapeThumbnail(const BrushScene& scene, const EditorCamera& camera, QSize size, std::stop_token stop) {
    return rasterizeMap(scene, camera, size, {}, -1, -1, 0, {}, {}, RenderStyle::Shaded,
                        true, nullptr, true, {}, nullptr, nullptr, stop);
}
QImage renderMap(const BrushScene& scene, const EditorCamera& camera, QSize size,
                 const QHash<QString, QImage>& textures, int entity, int brush, int hiddenGroups,
                 const BrushKeys& selection, QVector3D selectionDelta, RenderStyle style,
                 bool highlightSelection, const QList<FaceKey>* selectedFaces, bool showFaceMask) {
    return rasterizeMap(scene, camera, size, textures, entity, brush, hiddenGroups, selection,
                        selectionDelta, style, highlightSelection, selectedFaces, showFaceMask);
}

QVector3D MapSurfaceHit::placementOrigin(QVector3D low, QVector3D high) const {
    // Align the supporting face, edge or corner of the upright box with the clicked point.
    QVector3D contact;
    for (int axis = 0; axis < 3; ++axis) {
        if (normal[axis] > 0) contact[axis] = low[axis];
        else if (normal[axis] < 0) contact[axis] = high[axis];
        else contact[axis] = std::clamp(0.f, low[axis], high[axis]);
    }
    return position - contact;
}

std::optional<MapSurfaceHit> pickMapSurface(const BrushScene& scene, EditorCamera camera, QSize viewport,
                                        QPoint pixel, const QHash<QString, QImage>& textures,
                                        int hiddenGroups, RenderStyle style) {
    if (!QRect(QPoint(), viewport).contains(pixel)) return {};
    camera.pointIds = nullptr;
    MapSurfaceHit hit;
    rasterizeMap(scene, camera, viewport, textures, -1, -1, hiddenGroups, {}, {},
                 style == RenderStyle::Wireframe ? RenderStyle::Textured : style,
                 false, nullptr, false, pixel, &hit);
    if (hit.normal.isNull()) return {};
    const float lens = viewport.width() * camera.focalRatio;
    const auto forward = camera.forward(), right = camera.right();
    const auto ray = forward + right * ((pixel.x() + .5f - viewport.width() * .5f) / lens)
                     + QVector3D::crossProduct(right, forward) * ((viewport.height() * .5f - pixel.y() - .5f) / lens);
    const float speed = QVector3D::dotProduct(hit.normal, ray);
    if (speed == 0) return {};
    const float depth = QVector3D::dotProduct(hit.normal, hit.position - camera.eye) / speed;
    const auto offset = camera.eye + ray * depth - hit.position;
    hit.position += offset - hit.normal * QVector3D::dotProduct(hit.normal, offset);
    return hit;
}
} // namespace gams
