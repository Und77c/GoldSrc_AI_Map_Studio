#include "editor_render.h"
#include "qa_trace.h"
#include <map>
#include "editor_sky.h"
#include "missing_texture.h"
#include "walk_lighting.h"
#include "walk_gpu.h"
#include "walk_coverage.h"
#include "coplanar_faces.h"
#include "map_models.h"
#include "model_pick.h"
#include "brush_pick_index.h"
#include <QtMath>
#include <QBitArray>
#include <QPainter>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QThreadPool>
#include <QtConcurrentMap>
#include <QtConcurrentRun>
#include <algorithm>
#include <bit>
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
int animatedRenderAmount(int base, int effect, int animationFrame) {
    if (animationFrame < 0 || effect < 1 || effect > 13)
        return base;
    const double t = animationFrame * 0.1;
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
// Equal depth is unreliable across different triangulations. Give the first
// unmasked tool surface ownership of the shared area in world space. QRegion
// is exact only for integral, axis-aligned rectangles.
class ToolPlaneCoverage {
  public:
    int clip(const SceneBrush& brush, const BrushSurface& face, bool masked,
             const QHash<QString,QImage>& textures, std::vector<QRegion>& pieces) {
        if (!brush.axisAlignedBox) return -1;
        const auto name = face.texture.toUpper();
        if (!isTransparentToolTexture(name)) return -1;
        const int axis = face.inward.x() ? 0 : face.inward.y() ? 1 : 2;
        const int u = (axis+1)%3, v = (axis+2)%3;
        const auto lo = brush.low, hi = brush.high;
        const auto integral = [](float x) { return std::abs(x)<=16777216 && x==std::trunc(x); };
        if (!integral(lo[u]) || !integral(lo[v]) || !integral(hi[u]) || !integral(hi[v])) return -1;
        const QRect rect(int(lo[u]),int(lo[v]),int(hi[u]-lo[u]),int(hi[v]-lo[v]));
        auto& plane = covered[{face.inward[axis]>0 ? axis+1 : -axis-1,face.distance}];
        int index = -1;
        if (plane.intersects(rect)) {
            index = int(pieces.size());
            pieces.push_back(QRegion(rect)-plane);
            if (pieces.back().isEmpty()) return index;
        }
        // Bound region operations on planes with many disjoint tiles.
        if (plane.rectCount()<128) {
            const auto tex = textures.constFind(name);
            if (!masked || tex==textures.cend() || WalkCoverage::opaqueTexture(*tex,opaque))
                plane += rect;
        }
        return index;
    }
  private:
    std::map<std::pair<int,float>,QRegion> covered;
    QHash<qint64,bool> opaque;
};

struct Pixel {
    double x, y;
    float inv, u, v, h{}, k{};
};
// Endpoints are in camera space. Keep the near endpoint first, as projectSegment expects.
bool clipSegmentDepth(QVector3D& a, QVector3D& b, float farClip) {
    if (a.z() > b.z()) std::swap(a,b);
    if (b.z() < 1 || (farClip > 0 && a.z() > farClip)) return false;
    const auto delta = b-a;
    if (farClip > 0 && b.z() > farClip) b = a + delta * ((farClip-a.z())/delta.z());
    if (a.z() < 1) a += delta * ((1-a.z())/delta.z());
    return true;
}

// Only link pixels need hidden-surface tests in an otherwise unfilled wire frame.
// Bounded storage even when thousands of links overlap at one destination.
struct LinkMask {
    int stride;
    std::vector<quint64> bits;
    QRect bounds;
    explicit LinkMask(QSize size) : stride((size.width()+63)/64), bits(size_t(stride)*size.height()) {}
    void add(int x, int y) {
        bits[y*stride+x/64] |= quint64(1) << (x%64);
        bounds |= QRect(x,y,1,1);
    }
    int next(int y, int x, int last) const {
        if (x>last) return x;
        const auto* row = bits.data()+y*stride;
        int word = x/64;
        auto set = row[word] & (~quint64(0) << (x%64));
        while (!set && word<last/64) set = row[++word];
        return word*64 + std::countr_zero(set);
    }
};
template<class Visit>
void visitLinkPixels(QSize size, Pixel a, Pixel b, QRgb color, int radius, Visit visit) {
    // Step along the longer screen axis and interpolate reciprocal depth at pixel centers.
    const bool steep = std::abs(b.y-a.y) > std::abs(b.x-a.x);
    if (steep) { std::swap(a.x,a.y); std::swap(b.x,b.y); }
    if (a.x > b.x) std::swap(a,b);
    const int width = steep ? size.height() : size.width();
    const int height = steep ? size.width() : size.height();
    const double start = std::max(0., std::floor(a.x));
    const double end = std::min(double(width-1), std::floor(b.x));
    if (start > end) return;
    for (int i = int(start); i <= int(end); ++i) {
        const double t = b.x > a.x ? std::clamp((i+.5-a.x)/(b.x-a.x),0.,1.) : double(b.inv > a.inv);
        const double minor = std::lerp(a.y,b.y,t);
        if (minor < -radius || minor >= height+radius) continue;
        const auto inv = std::lerp(double(a.inv),double(b.inv),t);
        for (int j=int(std::floor(minor))-radius;j<=int(std::floor(minor))+radius;++j) {
            if (j<0 || j>=height) continue;
            const int x = steep ? j : i, y = steep ? i : j;
            visit(x,y,inv,color);
        }
    }
}
// A worker collects either depth-tested pixels (solid view), or a mask
// and screen-space guides (wire view). Only the render thread writes the
// final image or submits Vulkan draws.
struct FaceGuides {
    QSize size;
    QRect gpuArea;
    std::vector<WalkGpu::PaintDot> dots;
    std::vector<QVector3D> mask;
    std::vector<std::pair<int,QRgb>> visiblePixels;
    QBitArray seen;
    QList<QPoint> crosses;
    QList<QLineF> shadow, u, v;
    void corner(QPoint p) {
        const int stride = size.width()+8;
        p += QPoint(4,4);
        if (uint(p.x())>=uint(stride) || uint(p.y())>=uint(size.height()+8)) return;
        if (seen.isEmpty()) seen.resize(qsizetype(stride)*(size.height()+8));
        const auto index = qsizetype(p.y())*stride+p.x();
        if (seen.testBit(index)) return;
        seen.setBit(index);
        crosses.append(p-QPoint(4,4));
    }
    void insetCorner(QPointF p, QPointF origin) {
        if (!QRect(QPoint(),size).adjusted(-8,-8,8,8).contains(p.toPoint())) return;
        const auto d = origin-p;
        const auto length = std::hypot(d.x(),d.y());
        corner((length>1e-6 ? p+(d/length)*3 : p).toPoint());
    }
    void paint(QImage& image) const {
        if (crosses.isEmpty() && shadow.isEmpty()) return;
        auto* pixels = reinterpret_cast<QRgb*>(image.bits());
        const int stride = image.bytesPerLine()/4;
        for (auto p : crosses) {
            if (uint(p.y())<uint(size.height()))
                for (int x=std::max(0,p.x()-3);x<=std::min(size.width()-1,p.x()+3);++x)
                    pixels[p.y()*stride+x] = qRgb(250,250,250);
            if (uint(p.x())<uint(size.width()))
                for (int y=std::max(0,p.y()-3);y<=std::min(size.height()-1,p.y()+3);++y)
                    pixels[y*stride+p.x()] = qRgb(250,250,250);
        }
        QPainter painter(&image);
        painter.setPen(QColor(25,25,25));
        painter.drawLines(shadow);
        painter.setPen(QColor(255,211,60));
        painter.drawLines(u);
        painter.setPen(QColor(58,235,255));
        painter.drawLines(v);
    }
};
// Draw the marks only on visible fragments of this face, including along partially occluded edges.
void drawFaceMarkers(QImage& image, const QList<float>& depth, QPainter& wire, const QPolygonF& polygon,
                     const QPolygonF& corners, QPointF origin, QPointF u, QPointF v,
                     float invCenter, QPointF invGradient, FaceGuides* batch = nullptr) {
    auto* guides = batch && !batch->size.isEmpty() ? batch : nullptr;
    const bool wireframe = !batch && wire.isActive();
    const bool gpuDots = batch && !batch->gpuArea.isEmpty();
    const QRect area = gpuDots ? batch->gpuArea : guides ? QRect(QPoint(),guides->size) : image.rect();
    auto dot = [&](QPoint p, QRgb color) {
        if (!area.contains(p)) return;
        const QPointF sample(p.x() + .5, p.y() + .5);
        const float inv = invCenter + QPointF::dotProduct(invGradient, sample - origin);
        if (gpuDots) {
            if (inv>0 && polygon.containsPoint(sample,Qt::OddEvenFill)) {
                const quint32 ink = color==qRgb(250,250,250) ? 0u : color==qRgb(25,25,25) ? 1u :
                                    color==qRgb(255,211,60) ? 2u : 3u;
                batch->dots.push_back({quint32(p.x()) | (quint32(p.y())<<15) | (ink<<30),inv});
            }
            return;
        }
        const float drawn = depth[p.y() * image.width() + p.x()];
        if (inv > 0 && std::abs(drawn - inv) <= inv * .0001f && polygon.containsPoint(sample, Qt::OddEvenFill)) {
            if (batch) batch->visiblePixels.emplace_back(p.y()*image.width()+p.x(),color);
            else image.setPixel(p, color);
        }
    };
    auto stroke = [&](QPointF a, QPointF b, QRgb color) {
        if (guides) {
            auto& lines = color==qRgb(25,25,25) ? guides->shadow : color==qRgb(255,211,60) ? guides->u : guides->v;
            lines.append(QLineF(a,b));
            return;
        }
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
        if (guides) {
            guides->insetCorner(p,origin);
            continue;
        }
        if (!area.adjusted(-8,-8,8,8).contains(p.toPoint())) continue;
        const auto inside = p + unit(origin-p)*3;
        stroke(inside-QPointF(3,0),inside+QPointF(3,0),white);
        stroke(inside-QPointF(0,3),inside+QPointF(0,3),white);
    }
    if ((guides || gpuDots) && !area.adjusted(-36,-36,36,36).contains(origin.toPoint())) return;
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
            const int truncated = int(uv);
            const int cell = truncated - int(truncated > uv);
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
constexpr int maxScanBands = 8;
QThreadPool& rasterPool() {
    struct Pool : QThreadPool {
        Pool() { setMaxThreadCount(std::clamp(QThread::idealThreadCount(), 1, maxScanBands)); }
    };
    static Pool pool;
    return pool;
}
constexpr std::array<int, maxScanBands> bandIndices{0, 1, 2, 3, 4, 5, 6, 7};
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
    auto& pool = rasterPool();
    const int bands = int(std::min<qint64>({pool.maxThreadCount(), height, pixels / pixelsPerBand}));
    if (bands == 1) { rows(top, bottom + 1); return; }
    QtConcurrent::blockingMap(&pool, bandIndices.begin(), bandIndices.begin() + bands, [&](int band) {
        rows(top + height * band / bands, top + height * (band + 1) / bands);
    });
}

struct RasterBand {
    uchar* colors;
    float* depths;
    uchar* ids;
    int first, end;
};
struct BrushTriangle {
    Pixel a, b, c;
    const QImage* texture;
    QRgb flat;
    float light;
    SelectionTint tint;
    int alpha;
    bool sky;
    int lightmapIndex;
};
template<bool depthOnly = false>
void triangle(QImage& image, QList<float>& depth, Pixel a, Pixel b, Pixel c, const QImage* tex, QRgb flat,
              float light, SelectionTint tint, const EditorCamera& camera, bool surface = false, int alpha = 255,
              bool sky = false, const WalkLightmap* lighting = nullptr, int pointId = -1, const RasterBand* band = nullptr,
              const LinkMask* links = nullptr) {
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
    if (links) {
        left = std::max(left,links->bounds.left());
        right = std::min(right,links->bounds.right());
        top = std::max(top,links->bounds.top());
        bottom = std::min(bottom,links->bounds.bottom());
    }
    if (left > right || top > bottom) return;
    const int stride = image.width();
    const TextureSampler sampler(tex);
    if (band && (band->end <= top || band->first > bottom)) return;
    auto* colors = band ? band->colors : image.bits();
    const auto colorStride = image.bytesPerLine();
    auto* idPixels = band ? band->ids : camera.pointIds ? camera.pointIds->bits() : nullptr;
    const auto idStride = idPixels ? camera.pointIds->bytesPerLine() : 0;
    auto* depths = band ? band->depths : depth.data();
    // The common editor overlay is a nearest-filtered, translucent WAD face.
    // Interpolate its three perspective numerators along the scanline. Keep the
    // general pixel shader below for grids, lighting and selection.
    const bool simpleOverlay = surface && alpha < 255 && tint == SelectionTint::None &&
        !skyPass && !lighting && !camera.filter && !camera.gridStep && !camera.uvGrid &&
        sampler.pixels && sampler.widthMask >= 0 && sampler.heightMask >= 0;
    const auto gradient = [&](double av, double bv, double cv) {
        return QPointF(((b.y-c.y)*(av-cv) + (c.y-a.y)*(bv-cv)) / det,
                       ((c.x-b.x)*(av-cv) + (a.x-c.x)*(bv-cv)) / det);
    };
    QPointF uGradient, vGradient, depthGradient;
    if (surface && camera.uvGrid) {
        uGradient = gradient(a.u,b.u,c.u);
        vGradient = gradient(a.v,b.v,c.v);
        depthGradient = gradient(a.inv,b.inv,c.inv);
    }
    const TriangleScanBounds bounds(a, b, c, det, left, right, top, bottom);
    auto drawRow = [&](int y) {
        int first = left, last = right;
        if (!bounds.restrictRow(y, first, last)) return;
        auto* row = reinterpret_cast<QRgb*>(colors + y * colorStride);
        auto* ids = idPixels ? reinterpret_cast<quint32*>(idPixels + y * idStride) : nullptr;
        if (simpleOverlay) {
            const double dy = y + .5 - c.y;
            const double ix = (b.y - c.y) / det, jx = (c.y - a.y) / det;
            const double dx = first + .5 - c.x;
            double i = ix * dx + (c.x - b.x) * dy / det;
            double j = jx * dx + (a.x - c.x) * dy / det;
            const double k = 1 - i - j;
            double inv = i * a.inv + j * b.inv + k * c.inv;
            double tu = i * a.u + j * b.u + k * c.u;
            double tv = i * a.v + j * b.v + k * c.v;
            const double dz = ix * (double(a.inv) - c.inv) + jx * (double(b.inv) - c.inv);
            const double du = ix * (double(a.u) - c.u) + jx * (double(b.u) - c.u);
            const double dv = ix * (double(a.v) - c.v) + jx * (double(b.v) - c.v);
            for (int x = first; x <= last; ++x, i += ix, j += jx, inv += dz, tu += du, tv += dv) {
                if (std::min({i, j, 1 - i - j}) < -coverageTolerance) continue;
                const float z = float(inv);
                auto& old = depths[y * stride + x];
                if (z <= old) continue;
                const double u = tu / z;
                const double v = tv / z;
                if (!std::isfinite(u) || !std::isfinite(v)) continue;
                const QRgb source = sampler.at(TextureSampler::wrap(u, sampler.width, sampler.widthMask),
                                               TextureSampler::wrap(v, sampler.height, sampler.heightMask));
                if (camera.masked && qAlpha(source) < 128) continue;
                const QRgb back = row[x];
                auto blend = [&](int src, int dst) { return (alpha * int(src * light) + (255 - alpha) * dst) / 255; };
                row[x] = qRgb(blend(qRed(source), qRed(back)), blend(qGreen(source), qGreen(back)),
                              blend(qBlue(source), qBlue(back)));
                old = z;
                if (ids) ids[x] = pointId + 1;
            }
            return;
        }
        auto next = [&](int x) {
            if constexpr (depthOnly) return links ? links->next(y,x,last) : x;
            else return x;
        };
        for (int x = next(first); x <= last; x = next(x+1)) {
            const double dx = x + 0.5 - c.x, dy = y + 0.5 - c.y;
            const double i = ((b.y - c.y) * dx + (c.x - b.x) * dy) / det;
            const double j = ((c.y - a.y) * dx + (a.x - c.x) * dy) / det, k = 1 - i - j;
            if (std::min({i, j, k}) < -coverageTolerance)
                continue;
            const float z = float(i * a.inv + j * b.inv + k * c.inv);
            auto& old = depths[y * stride + x];
            if (z <= old)
                continue;
            if constexpr (depthOnly) {
                if (!camera.masked || !tex || !tex->hasAlphaChannel()) {
                    old = z;
                    continue;
                }
            }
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
            if constexpr (depthOnly) continue;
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
                auto line = [](double value, double step, double width) {
                    return width < step * .42 &&
                           std::abs(std::remainder(value, step)) <= std::min(step * .22, width * .7);
                };
                if (camera.gridStep && (line((i * a.h + j * b.h + k * c.h) / z, camera.gridStep, footprint) ||
                                        line((i * a.k + j * b.k + k * c.k) / z, camera.gridStep, footprint)))
                    color = qRgb(82, 210, 220);
                if (camera.uvGrid) {
                    // Measure each texture axis across the same two-pixel quad as the GPU derivatives.
                    auto texelWidth = [&](QPointF grad, double coord) {
                        const auto dx = (grad.x() - coord * depthGradient.x()) / (z + (x % 2 ? -1 : 1) * depthGradient.x());
                        const auto dy = (grad.y() - coord * depthGradient.y()) / (z + (y % 2 ? -1 : 1) * depthGradient.y());
                        return std::max({.01, std::abs(dx), std::abs(dy)});
                    };
                    if (line(s, 16, texelWidth(uGradient, s))) color = qRgb(245, 58, 44);
                    if (line(t, 16, texelWidth(vGradient, t))) color = qRgb(77, 238, 68);
                }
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
    };
    if (links) {
        for (int y=top;y<=bottom;++y) drawRow(y);
    } else if (band) {
        for (int y = std::max(top, band->first); y < std::min(bottom + 1, band->end); ++y) drawRow(y);
    } else {
        drawScanlines(top, bottom, right - left + 1, drawRow);
    }
}
} // namespace
std::optional<QLineF> projectSegment(QVector3D a, QVector3D b, const EditorCamera& camera, QSize size) {
    const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right,forward);
    auto view = [&](QVector3D p) {
        p -= camera.eye;
        return QVector3D(QVector3D::dotProduct(p,right),QVector3D::dotProduct(p,up),QVector3D::dotProduct(p,forward));
    };
    a = view(a);
    b = view(b);
    if (!clipSegmentDepth(a,b,camera.farClip)) return {};
    auto pixel = [&](QVector3D p) {
        const auto k = size.width()*camera.focalRatio / p.z();
        return QPointF(size.width()*.5+k*p.x(), size.height()*.5-k*p.y());
    };
    return QLineF(pixel(a),pixel(b));
}
QPolygonF projectPolygon(const QList<QVector3D>& vertices, const EditorCamera& camera, QSize size) {
    if (vertices.size() < 3)
        return {};
    const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right, forward);
    QList<Vertex> polygon;
    polygon.reserve(vertices.size());
    bool clipNear=false, clipFar=false;
    for (auto vertex : vertices) {
        const auto v = vertex - camera.eye;
        const float depth=QVector3D::dotProduct(v,forward);
        clipNear |= depth<1;
        clipFar |= camera.farClip>0 && depth>camera.farClip;
        polygon.append(
            {{QVector3D::dotProduct(v, right), QVector3D::dotProduct(v, up), depth},
             {}});
    }
    if (clipNear) polygon = clipDepth(polygon, 1, true);
    if (!polygon.isEmpty() && clipFar)
        polygon = clipDepth(polygon, camera.farClip, false);
    QPolygonF screen;
    screen.reserve(polygon.size());
    for (const auto& vertex : polygon) {
        const auto k = size.width() * camera.focalRatio / vertex.view.z();
        screen.append({size.width() * 0.5 + k * vertex.view.x(), size.height() * 0.5 - k * vertex.view.y()});
    }
    return screen;
}
static QImage rasterizeMap(const BrushScene& original, EditorCamera camera, QSize viewport,
                 const QHash<QString, QImage>& textures, int entity, int brush, int hiddenGroups,
                 const BrushKeys& selection, QVector3D selectionDelta, RenderStyle style,
                 bool highlightSelection, const QList<FaceKey>* selectedFaces, bool showFaceMask,
                 QPoint pixel = {}, MapSurfaceHit* hit = nullptr, WalkGpu* gpu = nullptr, std::stop_token stop = {},
                 bool samplePoint = false, const BrushPickIndex* pickIndex = nullptr) {
    const bool resolvePlanes = (style==RenderStyle::Textured || style==RenderStyle::Shaded) &&
        !camera.lighting && !camera.surfacePreview && !camera.previewBrush && !selectedFaces &&
        selectionDelta.isNull() && (!gpu || !gpu->bspMarkers()) && !textures.isEmpty();
    BrushScene clippedScene;
    const bool clipWorld = resolvePlanes && !hit && !samplePoint;
    if (clipWorld) {
        clippedScene = gpu ? gpu->coplanarFaces().visible(original,camera,textures,hiddenGroups,
                                                          gpu->isVulkan() ? &rasterPool() : nullptr)
                           : CoplanarFaces{}.visible(original,camera,textures,hiddenGroups);
    }
    const auto& scene = clipWorld ? clippedScene : original;
    const bool grid = style == RenderStyle::LightmapGrid;
    const bool smoothing = style == RenderStyle::SmoothingGroups;
    FaceSmoothingGroups localGroups;
    if (grid || smoothing) camera.dynamicSky = false;
    if (grid) camera.uvGrid = true;
    if (smoothing) {
#ifdef GAMS_QA_TRACE
        QaSpan grouping(&QaPaint::smoothingMs,"smoothing_groups");
#endif
        if (!camera.smoothingGroups) camera.smoothingGroups = &localGroups;
        camera.smoothingGroups->update(scene.brushes);
    }
    // For a placement click, rasterize only the pixel under the cursor with the usual projection.
    const QSize size = (hit || samplePoint) ? QSize(1, 1) : viewport;
    const float centerX = viewport.width() * .5f - pixel.x();
    const float centerY = viewport.height() * .5f - pixel.y();
    QImage image;
    const bool vulkan = gpu && gpu->isVulkan();
    static const bool tracePresent = qEnvironmentVariableIsSet("GAMS_PRESENT_TRACE");
    QElapsedTimer phases;
    const bool trace = tracePresent && vulkan;
    if (trace) phases.start();
    qint64 brushesNs{}, actorsNs{}, sortNs{}, layersNs{}, resolveNs{}, spriteNs{}, modelNs{};
    qint64 sampleNs{}, submitNs{}, queuedFaces{}, submittedFaces{};
    WalkQueue::Timings work;
    qint64 compactNs{}, aheadNs{}, traversalNs{}, mergeNs{};
    int lanes = 1, passes = 0;
    const auto phaseLog = qScopeGuard([&] {
        if (trace && queuedFaces)
            qInfo("r24walk brush_test_us=%lld transform_us=%lld mask_us=%lld enqueue_us=%lld compact_us=%lld ahead_us=%lld vertices=%lld traversal_us=%lld merge_us=%lld lanes=%d passes=%d",
                  work.brush/1000,work.transform/1000,work.mask/1000,work.enqueue/1000,compactNs/1000,aheadNs/1000,
                  work.vertices,traversalNs/1000,mergeNs/1000,lanes,passes);
        if (trace && queuedFaces)
            qInfo("r22lit sample_us=%lld submit_us=%lld queued=%lld submitted=%lld",
                  sampleNs/1000,submitNs/1000,queuedFaces,submittedFaces);
        if (trace)
            qInfo("r12cpu brushes_us=%lld actors_us=%lld sort_us=%lld layers_us=%lld resolve_us=%lld total_us=%lld model_us=%lld sprite_us=%lld",
                  brushesNs/1000,actorsNs/1000,sortNs/1000,layersNs/1000,resolveNs/1000,phases.nsecsElapsed()/1000,
                  modelNs/1000,spriteNs/1000);
    });
    QList<float> localDepth;
    auto& depth = vulkan ? gpu->overlayDepth() : localDepth;
    const bool drawLinks = !hit && !samplePoint && !camera.targetLinks.isEmpty();
    // BSP connections are inspection overlays. Keep depth testing for editable MAP views.
    const bool bspLinks = drawLinks && gpu && gpu->bspMarkers();
    QList<float> wireLinkDepth;
    if (drawLinks && !gpu && style == RenderStyle::Wireframe)
        wireLinkDepth.fill(0, qsizetype(size.width()) * size.height());
    // Vulkan owns its readback image and can also present without a CPU copy.
    if (!vulkan) {
        image = QImage(size, QImage::Format_RGB32);
        if (image.isNull()) return {};
        depth.resizeForOverwrite(qsizetype(size.width()) * size.height());
    }
    if (camera.pointIds) {
        if (camera.pointIds->size() != size || camera.pointIds->format() != QImage::Format_ARGB32)
            *camera.pointIds = QImage(size, QImage::Format_ARGB32);
        if (camera.pointIds->isNull()) return {};
        if (!vulkan) camera.pointIds->fill(0);
    }
    if (!gpu) {
        image.fill(qRgb(28, 34, 41));
        depth.fill(0);
    }
    const auto f = camera.forward(), r = camera.right(), up = QVector3D::crossProduct(r, f);
    const float lens = viewport.width() * camera.focalRatio;
    // Broad phase for a single pick pixel. Keep the usual triangle coverage,
    // clipping, alpha tests and transparent ordering for every possible hit.
    // A prepared index is independent of the GPU texture budget. Only use
    // the exact scene snapshot and keep the full path for wire strokes.
    const bool indexedPixel=(samplePoint || hit) && style!=RenderStyle::Wireframe &&
                            pickIndex && pickIndex->canSample(scene.brushes);
    const bool narrow = (indexedPixel || (samplePoint && camera.largeCache) ||
                         (hit && (camera.transparentToolTextures || resolvePlanes))) &&
                        camera.spatialCulling &&
                        !camera.surfacePreview && selectionDelta.isNull() && lens > 0;
    const auto sampleRay = narrow ? f + r*((.5f-centerX)/lens) + up*((centerY-.5f)/lens) : QVector3D{};
    const auto sampleEnd = camera.farClip > 0 ? camera.farClip : std::numeric_limits<float>::max();
    std::vector<quint8> missedMarkers;
    if (samplePoint && narrow && style!=RenderStyle::Wireframe) {
        // The one-pixel ID image is already clear. When no marker can
        // cover this pixel there is no reason to rasterize its occluders.
        // Keep animated geometry, sprites and directional arrows exact.
        const auto possible = [&](const ScenePoint& point) {
            if ((!point.forward.isNull() && point.isTeleportDestination()) ||
                (camera.models && (camera.models->sprite(point.entity) || camera.models->get(point.entity))))
                return true;
            const auto* box = camera.models ? camera.models->marker(point.entity) : nullptr;
            const auto center = point.position + (box ? box->center : QVector3D{});
            const auto half = box ? box->half : QVector3D(pointCubeHalfSize,pointCubeHalfSize,pointCubeHalfSize);
            return ViewBounds{center-half,center+half}.ray(camera.eye,sampleRay,std::numeric_limits<float>::max());
        };
        const auto first=std::find_if(scene.points.cbegin(),scene.points.cend(),possible);
        if (first==scene.points.cend()) return image;
        // A hit on one lamp must not cause every other marker to be drawn.
        // Preserve the document order of all potential hits and leave model
        // and sprite tests independent of this marker-only rejection mask.
        missedMarkers.resize(scene.points.size());
        std::fill_n(missedMarkers.begin(),first-scene.points.cbegin(),quint8(1));
        for (auto it=first+1;it!=scene.points.cend();++it)
            missedMarkers[it-scene.points.cbegin()]=!possible(*it);
    }
    ModelPickRay modelRay(camera.eye,sampleRay,camera.modelSeconds);
    // Allow a pixel around the viewport for wireframe strokes.
    const float horizontal = (viewport.width() * .5f + 1) / lens;
    const float vertical = (viewport.height() * .5f + 1) / lens;
    std::array<QVector3D, 4> sides{f * horizontal + r, f * horizontal - r,
                                         f * vertical + up, f * vertical - up};
    QPainter wire;
    if (!gpu && style == RenderStyle::Wireframe)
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
    auto visitLinks = [&](auto visit) {
        for (const auto& link : camera.targetLinks) {
            auto a = view(link.from), b = view(link.to);
            const bool reverse = a.z()>b.z();
            if (!clipSegmentDepth(a,b,camera.farClip)) continue;
            if (reverse) std::swap(a,b); // Depth clipping sorts by distance, not by trigger direction.
            auto start = project({a,{},{}}), end = project({b,{},{}});
            const bool focused = link.kind!=TargetLine::Overview;
            visitLinkPixels(size,start,end,link.color(),focused && camera.targetLinks.size()<=64 ? 1 : 0,visit);
            if (!focused) continue;
            auto drawHead = [&](const Pixel& first, const Pixel& last) {
                const auto arrow = TargetLine::arrow({first.x,first.y},{last.x,last.y});
                if (!arrow) return;
                const auto inv = float(std::lerp(first.inv,last.inv,arrow->fraction));
                auto wingPixel = [inv](QPointF p) { return Pixel{p.x(),p.y(),inv,0,0}; };
                for (auto wing : {arrow->left,arrow->right})
                    visitLinkPixels(size,wingPixel(arrow->tip),wingPixel(wing),link.color(),1,visit);
            };
            drawHead(start,end);
            if (link.kind==TargetLine::Both) drawHead(end,start);
        }
    };
    auto paintLinks = [&](const QList<float>& occlusion) {
        visitLinks([&](int x,int y,double inv,QRgb color) {
            if (bspLinks || inv >= occlusion[y*size.width()+x]) image.setPixel(x,y,color);
        });
    };
    std::optional<LinkMask> linkMask;
    // Wireframe surfaces have no filled color. Keep their occlusion separate from marker picking.
    auto wireOccluder = [&](std::span<const Vertex> poly, const QImage* texture, const RasterBand* layer = nullptr) {
        if (wireLinkDepth.isEmpty()) return;
        const auto first = project(poly.front());
        for (size_t i = 2; i < poly.size(); ++i)
            triangle<true>(image, wireLinkDepth, first, project(poly[i-1]), project(poly[i]), texture, 0, 1,
                           SelectionTint::None, camera, false, 255, false, nullptr, -1, layer,
                           linkMask ? &*linkMask : nullptr);
    };
    auto opacity = [&](const auto& object) {
        if (!camera.entityOpacity || !object.renderMode)
            return 255;
        return animatedRenderAmount(object.renderAmount,object.renderEffect,camera.animationFrame);
    };
    BrushKeys overlayBrushes;
    // Marquees normally arrive in document order. Share that array and only
    // sort a private copy for unordered selections (e.g. Ctrl-clicks).
    QList<FaceKey> markedFaces;
    if (selectedFaces && highlightSelection) {
        markedFaces = *selectedFaces;
        if (!std::is_sorted(markedFaces.cbegin(),markedFaces.cend()))
            std::sort(markedFaces.begin(),markedFaces.end());
    }
    const bool gpuWire = gpu && style == RenderStyle::Wireframe;
    if (camera.surfacePreview && !gpuWire)
        for (const auto& [key, surface] : camera.surfacePreview->overrides) overlayBrushes.insert({key[0], key[1]});
    if (gpu) gpu->profile(camera.profile, camera.largeCache);
    if (gpu && !gpu->begin(size, camera.focalRatio, camera.filter, camera.masked, camera.gridStep, camera.uvGrid))
        return {};
    if (vulkan && selectedFaces && style==RenderStyle::Flat) gpu->enableFlatFacePaint();
    if (gpu && (!gpuWire || !drawLinks) && !gpu->wireDepth().size.isEmpty())
        gpu->wireDepth() = {};
    const bool nativeSky = gpu && camera.dynamicSky && gpu->configureSky(camera, size);
    // Stream selected faces with the same depth, filtering and blend order
    // as their unselected neighbours. Only UV guides need the resolved depth.
    const bool gpuFaces = vulkan && selectedFaces && !camera.lighting &&
        (!camera.dynamicSky || nativeSky) &&
        (style==RenderStyle::Textured || style==RenderStyle::Shaded || style==RenderStyle::Flat);
    struct GuideFace {
        const SceneBrush* solid;
        int index;
        QRect bounds;
        float nearZ;
    };
    std::vector<GuideFace> guideFaces;
    bool drawingGuides = false;
    QList<const SceneBrush*> deferredBrushes;
    auto pass = WalkGpu::BrushPass::Stream;
    // A BSP submodel has one render brush. Its selection tint is stable across camera changes.
    const bool bspSelection = gpu && gpu->bspMarkers() && highlightSelection && entity > 0 && brush == 0;
    const bool rangeSelection = gpuWire || (vulkan && camera.largeCache && !gpu->bspMarkers() &&
        highlightSelection && (brush >= 0 || !selection.isEmpty()) && !selectedFaces);
    // A full face marquee can use the same opaque world as normal navigation.
    // Validate actual keys, not just the count (hidden/missing faces are legal).
    const QImage* replacementImage = nullptr;
    const QImage* uniformImage = nullptr;
    auto fullMarquee = [&] {
        if (!gpuFaces || !camera.cacheStaticBrushes || !camera.largeCache || gpu->bspMarkers() ||
            size.width()>32768 || size.height()>32768 ||
            markedFaces.size()<2048 || hiddenGroups || !selectionDelta.isNull() || drawLinks ||
            !scene.points.isEmpty() || camera.previewBrush || camera.pointIds || camera.lighting) return false;
        const auto* preview = camera.surfacePreview;
        if (preview && (!preview->overrides.empty() || preview->selection!=markedFaces)) return false;
        QSet<QString> checked;
        auto material = [&](const QString& name, bool replacing) {
            const auto upper = name.toUpper();
            if (upper.startsWith('+') || (camera.dynamicSky && upper=="SKY") ||
                (camera.transparentToolTextures && isTransparentToolTexture(upper))) return false;
            if (style==RenderStyle::Flat) return true;
            const auto it = textures.constFind(upper);
            if (it==textures.cend() || it->isNull()) return !replacing;
            if (replacing) replacementImage = &it.value();
            else uniformImage = &it.value();
            return true;
        };
        if (preview && !material(preview->texture,true)) return false;
        qsizetype index = 0;
        const QString* last = nullptr;
        for (const auto& solid : scene.brushes) {
            if (solid.renderMode) return false;
            int f = 0;
            for (const auto& face : solid.faces) {
                if (index>=markedFaces.size() || markedFaces.at(index++)!=FaceKey{solid.entity,solid.index,f++}) return false;
                if (!last || *last!=face.texture) {
                    last = &face.texture;
                    if (!checked.contains(*last)) {
                        if (!material(*last,false)) return false;
                        checked.insert(*last);
                    }
                }
            }
        }
        if (checked.size()!=1) uniformImage = nullptr;
        return index==markedFaces.size();
    };
    bool densePaint = fullMarquee();
    BrushScene paintWorld;
    QHash<QString,QImage> paintTextures;
    if (densePaint) {
        auto& saved = gpu->paintGuides();
        // A committed rename changes the document, but not the vertex
        // positions, UV basis, directional shade or visibility bounds.
        // Keep the original mesh and its own material table paired until
        // a different layout is needed. Never relabel the normal cache.
        auto sameLayout = [&] {
            if (saved.source.isSharedWith(scene.brushes)) return true;
            if (saved.source.size()!=scene.brushes.size()) return false;
            return std::equal(saved.source.cbegin(),saved.source.cend(),scene.brushes.cbegin(),
                [](const SceneBrush& a,const SceneBrush& b) {
                    return a.entity==b.entity && a.index==b.index && a.low==b.low && a.high==b.high &&
                        a.faces.size()==b.faces.size() &&
                        std::equal(a.faces.cbegin(),a.faces.cend(),b.faces.cbegin(),[](const auto& x,const auto& y) {
                            return x.inward==y.inward && x.distance==y.distance && x.u==y.u && x.v==y.v &&
                                   x.shift==y.shift && x.vertices==y.vertices;
                        });
                });
        };
        if (sameLayout()) {
            saved.source = scene.brushes;
            if (!saved.resident.isEmpty() && (style==RenderStyle::Flat || replacementImage || uniformImage)) {
                paintWorld.brushes = saved.resident;
                paintTextures = saved.materials;
                if (!replacementImage) replacementImage = uniformImage;
            }
        }
        if (paintWorld.brushes.isEmpty()) {
            paintWorld.brushes = scene.brushes;
            paintTextures = textures;
        }
        // Validation excluded sky, tool layers and animated opacity.
        auto staticCamera = camera;
        staticCamera.dynamicSky = staticCamera.transparentToolTextures = staticCamera.entityOpacity = false;
        pass = gpu->prepareStaticBrushes(paintWorld,staticCamera,paintTextures,style,0,-1,true);
        densePaint = pass!=WalkGpu::BrushPass::Stream;
        if (densePaint) {
            gpu->densePaint(showFaceMask,replacementImage);
            camera.surfacePreview = nullptr;
            saved.resident = paintWorld.brushes;
            saved.materials = paintTextures;
        }
    } else if (gpu && (camera.cacheStaticBrushes || (vulkan && camera.patchOnly)) &&
        !camera.lighting && (gpuWire || !camera.surfacePreview) && selectionDelta.isNull() &&
        (rangeSelection || !highlightSelection || ((brush < 0 || bspSelection) && selection.isEmpty() &&
                                 (!selectedFaces || selectedFaces->isEmpty()))))
        pass = gpu->prepareStaticBrushes(scene, camera, textures, style, hiddenGroups, bspSelection ? entity : -1,
                                         camera.cacheDenseWorld || (rangeSelection && selection.size()>=2048));
    const bool previewLighting = style == RenderStyle::LegacyLighting || style == RenderStyle::RayLighting;
    bool residentLighting=false;
    if (vulkan && previewLighting && camera.lighting && !gpu->bspMarkers()) {
        camera.lighting->setPreviewBudget(scene.brushes.size(),camera.largeCache);
        if (camera.cacheStaticBrushes && camera.largeCache && !camera.surfacePreview && !camera.previewBrush &&
            !selectedFaces && !hiddenGroups && !hit && !samplePoint && selectionDelta.isNull()) {
            pass=gpu->prepareLitBrushes(scene,camera,textures,style);
            residentLighting=pass!=WalkGpu::BrushPass::Stream;
        }
    }
    if (gpu && !densePaint && !gpu->paintGuides().resident.isEmpty()) gpu->paintGuides() = {};
    if (gpuWire) {
        // Retain blinking edges even on an initially invisible frame. The
        // resident draw list applies visibility before selection highlighting.
        if (pass != WalkGpu::BrushPass::Reuse) {
#ifdef GAMS_QA_TRACE
            QaSpan mesh(&QaPaint::geometryMs,"wire_geometry");
#endif
            for (const auto& solid : scene.brushes) {
                if (solid.displayGroups & hiddenGroups) continue;
                if (!opacity(solid) && !(pass==WalkGpu::BrushPass::Upload && solid.hasAnimatedOpacity())) continue;
                gpu->wireBrush(solid,hiddenGroups);
            }
        }
        if (highlightSelection && !selectedFaces) gpu->stationaryHighlight(selection,entity,brush);
    }
    const bool streamWorld = vulkan && pass==WalkGpu::BrushPass::Stream && style==RenderStyle::Textured &&
        camera.largeCache && camera.batchTextures && scene.brushes.size()>=1024 &&
        !camera.lighting && !camera.dynamicSky && !camera.gridStep && !camera.uvGrid && !hiddenGroups &&
        !camera.surfacePreview && !camera.previewBrush && !selectedFaces && selectionDelta.isNull() &&
        selection.isEmpty() && brush<0;
    const auto groups = streamWorld && camera.animationFrame<0 && camera.cacheStaticBrushes &&
        camera.spatialCulling && scene.brushes.size()>=32768 && !gpu->bspMarkers() && !hit && !samplePoint
        ? gpu->streamGroups(scene) : std::span<const WalkGpu::StreamGroup>{};
    const bool liveTerrain = streamWorld &&
        (!groups.empty() || camera.animationFrame>=0 ||
         std::any_of(scene.brushes.cbegin(),scene.brushes.cend(),[](const auto& b){return b.entity!=0;})) &&
        gpu->prepareLiveTerrain(scene,camera,textures,!groups.empty());
    bool worldSpace = pass == WalkGpu::BrushPass::Upload;
    bool deferredOnly = false;
    struct Translucent {
        const SceneBrush* brush;
        const ScenePoint* point;
        float depth;
        int alpha;
        int faceIndex = -1;
        int projectedSprite = -1;
        int pieces = -1;
    };
    struct ProjectedSprite {
        QRectF bounds;
        int timeline;
        bool additive;
    };
    struct SpriteFrame {
        const MapSprite* source{};
        int index{};
    };
    std::vector<SpriteFrame> frames;
    std::vector<ProjectedSprite> projectedSprites;
    QList<Translucent> transparent;
    std::vector<QRegion> visiblePieces;
    QVector<BrushTriangle> brushTriangles;
    QVector<WalkLightmap> queuedLightmaps;
    bool queueTriangles = false;
    const bool batchLighting = !residentLighting && camera.lighting &&
        ((style == RenderStyle::RayLighting && camera.lighting->hardwareShadows()) ||
         (vulkan && (style == RenderStyle::Shaded || previewLighting) && camera.lighting->hasSurfaceLighting()));
    WalkBatch local;
    auto& batch = gpu && batchLighting ? gpu->walkBatch() : local;
    const auto clearBatch = qScopeGuard([&] {
        batch.clear();
        for (auto& q : batch.workers) q.clear();
    });
    WalkCoverage* coverage = nullptr;
    // Sample only the first few submitted faces for large opaque blockers.
    // These are the exact view-space polygons sent to this frame's depth pass.
    std::optional<WalkCoverage> streamMask;
    int probes=groups.empty() || camera.transparentToolTextures ? 0 : 64;
    if (batchLighting && vulkan && camera.spatialCulling &&
        !hit && !samplePoint && !camera.surfacePreview && !camera.previewBrush && !selectedFaces &&
        selectionDelta.isNull() && !size.isEmpty() && lens>0) {
        if (batch.coverage) batch.coverage->reset(size,lens,scene.brushes.size(),previewLighting);
        else batch.coverage.emplace(size,lens,scene.brushes.size(),previewLighting);
        coverage = &*batch.coverage;
        const auto capacity = std::min<qsizetype>(scene.brushes.size(),16384);
        batch.faces.reserve(capacity);
        batch.lightmaps.reserve(capacity);
        batch.vertices.reserve(4*capacity);
    }
    auto compact = [&](WalkQueue& queue) {
        auto& faces = queue.faces;
        auto& maps = queue.lightmaps;
        size_t kept = 0;
        for (size_t i=0; i<faces.size(); ++i) {
            const auto& face = faces[i];
            if (coverage->hiddenFace(face.bounds,std::span(queue.vertices).subspan(face.first,face.count))) continue;
            if (kept!=i) {
                faces[kept] = face;
                maps[kept] = std::move(maps[i]);
            }
            ++kept;
        }
        faces.resize(kept);
        maps.resize(kept);
    };
    auto flushLitFaces = [&](WalkQueue& queue) {
        if (trace) work.add(queue.timings);
        auto& litFaces = queue.faces;
        auto& lightmaps = queue.lightmaps;
        if (coverage && lanes==1) {
            if (trace) queuedFaces += litFaces.size();
            const auto start = trace ? phases.nsecsElapsed() : 0;
            compact(queue);
            if (trace) compactNs += phases.nsecsElapsed()-start;
        }
        const auto kept = litFaces.size();
        if (trace) {
            if (!coverage) queuedFaces += kept;
            submittedFaces += kept;
        }
        if (coverage && kept) {
            const auto begin = trace ? phases.nsecsElapsed() : 0;
            if (previewLighting) camera.lighting->preparePreviewEdges(lightmaps,scene,camera);
            else camera.lighting->prepareAhead(lightmaps,scene,camera);
            if (trace) aheadNs += phases.nsecsElapsed()-begin;
        }
        // New surfaces at the edges of a moving view can be scattered among
        // thousands of cached ones. Group the misses for the worker pool.
        // sampleSurfaces independently caps pending pixels and split jobs.
        const size_t batchSize = previewLighting ? 4096 : (coverage && sizeof(void*)==8 ? 1536 : 384);
        for (size_t start=0; start<kept; start+=batchSize) {
            const auto count = std::min(batchSize,kept-start);
            const auto begin = trace ? phases.nsecsElapsed() : 0;
#ifdef GAMS_QA_TRACE
            std::optional<QaSpan> sampling;
            if (previewLighting) sampling.emplace(&QaPaint::lightSampleMs,"light_sample");
#endif
            camera.lighting->sampleSurfaces(std::span(lightmaps).subspan(start,count),
                                            coverage && !previewLighting && lanes>1);
#ifdef GAMS_QA_TRACE
            sampling.reset();
            std::optional<QaSpan> submission;
            if (previewLighting) submission.emplace(&QaPaint::lightUploadMs,"light_submit");
#endif
            const auto sampled = trace ? phases.nsecsElapsed() : 0;
            // Preview and walk lightmaps use the same per-layer UV and clamp rules.
            // Pack equal-sized tiles before creating individual Vulkan resources.
            if (coverage && count>=8) gpu->groupLightmaps(queue,start,count);
            for (size_t i=start; i<start+count; ++i) {
                const auto& face = litFaces[i];
                const auto& map = lightmaps[i].result;
                gpu->faceSpan(std::span(queue.vertices).subspan(face.first,face.count),
                              face.key, face.texture, face.color, face.shade,
                              map.colors.isEmpty() ? nullptr : &map,
                              face.selected ? SelectionTint::Object : SelectionTint::None, face.sky);
            }
            if (trace) {
                sampleNs += sampled-begin;
                submitNs += phases.nsecsElapsed()-sampled;
            }
        }
        queue.clear();
    };
    const bool toolTransparency = camera.transparentToolTextures && style != RenderStyle::Wireframe;
    bool gpuBlend = false;
    auto screenBounds = [&](const QList<Vertex>& poly) {
        const auto first = project(poly.front());
        auto left = first.x, right = first.x, top = first.y, bottom = first.y;
        for (qsizetype i = 1; i < poly.size(); ++i) {
            const auto v = project(poly[i]);
            left = std::min(left,v.x);
            right = std::max(right,v.x);
            top = std::min(top,v.y);
            bottom = std::max(bottom,v.y);
        }
        return QRectF(left,top,right-left,bottom-top).adjusted(-1,-1,1,1)
            .intersected(QRectF(QPointF(),size)).toAlignedRect().intersected(QRect(QPoint(),size));
    };
    const BrushSurface* pickedPlane = nullptr;
    auto outsideView = [&](QVector3D center,QVector3D half) {
        for (const auto& normal : sides) {
            const float radius = std::abs(normal.x()) * half.x() + std::abs(normal.y()) * half.y() +
                                 std::abs(normal.z()) * half.z();
            if (QVector3D::dotProduct(center, normal) + radius < -.01f) return true;
        }
        return false;
    };
    // A diagonal link can have a screen-sized bounding rectangle while
    // occupying very few pixels. Project a conservative box before visiting
    // its faces. Keep near-plane straddlers for exact clipping.
    auto touchesLink = [&](QVector3D center,QVector3D half) {
        auto extent = [&](QVector3D axis) {
            return std::abs(axis.x())*half.x()+std::abs(axis.y())*half.y()+std::abs(axis.z())*half.z();
        };
        const auto z = QVector3D::dotProduct(f,center);
        const auto dz = extent(f);
        if (z+dz<.99f || (camera.farClip>0 && z-dz>camera.farClip+.01f)) return false;
        if (z-dz<1 || lens<=0) return true;
        const auto nearScale = lens/(z-dz), farScale = lens/(z+dz);
        auto span = [&](QVector3D axis,float origin) {
            const auto c = QVector3D::dotProduct(axis,center), d = extent(axis);
            const auto low = origin+(c-d)*(c<d ? nearScale : farScale);
            const auto high = origin+(c+d)*(c>-d ? nearScale : farScale);
            return std::pair{low-2,high+2};
        };
        const auto [left,right] = span(r,centerX);
        const auto [top,bottom] = span(-up,centerY);
        const auto& box = linkMask->bounds;
        if (right<box.left() || left>box.right() || bottom<box.top() || top>box.bottom()) return false;
        const int x0 = int(std::max(float(box.left()),left)), x1 = int(std::min(float(box.right()),right));
        const int y0 = int(std::max(float(box.top()),top)), y1 = int(std::min(float(box.bottom()),bottom));
        for (int y=y0;y<=y1;++y)
            if (linkMask->next(y,x0,x1)<=x1) return true;
        return false;
    };
    bool worldFill = false;
    // Distant quads only show their four corner marks. Vulkan already
    // clips and fills the face, so skip UV work and temporary polygons.
    auto smallQuad = [&](const BrushSurface& face, FaceGuides& guides) {
        if (face.vertices.size()!=4) return false;
        std::array<QPointF,4> corners;
        QVector3D center;
        for (int i=0;i<4;++i) {
            const auto p = view(face.vertices[i]);
            if (p.z()<1 || (camera.farClip>0 && p.z()>camera.farClip)) return false;
            center += p;
            const auto at = project({p,{},{}});
            corners[i] = {at.x,at.y};
        }
        const auto [left,right] = std::minmax_element(corners.begin(),corners.end(),
            [](QPointF a,QPointF b) { return a.x()<b.x(); });
        const auto [top,bottom] = std::minmax_element(corners.begin(),corners.end(),
            [](QPointF a,QPointF b) { return a.y()<b.y(); });
        if (std::min(right->x()-left->x(),bottom->y()-top->y())*.27>=4.) return false;
        const float dist = QVector3D::dotProduct(face.inward,face.vertices.first()-camera.eye);
        if (std::abs(dist)<1e-6f) return true;
        const auto at = project({center/4.f,{},{}});
        if (!guides.gpuArea.isEmpty()) {
            // A small face normally covers far fewer pixels than its 56
            // corner samples. Scan the covered span once and emit each white
            // pixel only once. Long thin faces keep the ordinary stroke path.
            const int x0 = qCeil(std::clamp(left->x()-.5,0.,double(size.width())));
            const int x1 = qCeil(std::clamp(right->x()-.5,0.,double(size.width())));
            const int y0 = qCeil(std::clamp(top->y()-.5,0.,double(size.height())));
            const int y1 = qCeil(std::clamp(bottom->y()-.5,0.,double(size.height())));
            if (x0>=x1 || y0>=y1) return true;
            if (y1-y0>24 || x1-x0>24) return false;
            const QPointF origin(at.x,at.y);
            const QPointF gradient(QVector3D::dotProduct(face.inward,r)/(lens*dist),
                                   -QVector3D::dotProduct(face.inward,up)/(lens*dist));
            std::array<QPoint,4> crosses;
            for (int i=0;i<4;++i) {
                const auto p = corners[i];
                const auto d = origin-p;
                const auto len = std::hypot(d.x(),d.y());
                crosses[i] = (len>1e-6 ? p+(d/len)*3 : p).toPoint();
            }
            for (int y=y0;y<y1;++y) {
                const double row = y+.5;
                double low = size.width(), high = 0;
                for (int i=0;i<4;++i) {
                    auto a = corners[i], b = corners[(i+1)%4];
                    if (a.y()>b.y()) std::swap(a,b);
                    if (row<a.y() || row>=b.y()) continue;
                    const auto x = a.x()+(b.x()-a.x())/(b.y()-a.y())*(row-a.y());
                    low = std::min(low,x);
                    high = std::max(high,x);
                }
                const int end = std::min(x1,qCeil(high-.5));
                for (int x=std::max(x0,qCeil(low-.5));x<end;++x) {
                    const auto covers = [=](QPoint p) {
                        return (x==p.x() && std::abs(y-p.y())<=3) || (y==p.y() && std::abs(x-p.x())<=3);
                    };
                    if (!std::any_of(crosses.begin(),crosses.end(),covers)) continue;
                    const float inv = at.inv+QPointF::dotProduct(gradient,QPointF(x+.5,row)-origin);
                    if (inv>0) guides.dots.push_back({quint32(x)|(quint32(y)<<15),inv});
                }
            }
            return true;
        }
        for (auto p : corners) guides.insetCorner(p,{at.x,at.y});
        return true;
    };
    auto processBrush = [&](WalkQueue& queue, const SceneBrush& solid, int alpha, int onlyFace,
                            const QRect* piece = nullptr, bool* replay = nullptr, const RasterBand* layer = nullptr,
                            FaceGuides* guides = nullptr) {
        const bool collectingWireFaces = gpuWire && guides;
        auto* mask = coverage ? &*queue.coverage : nullptr;
        auto& litFaces = queue.faces;
        auto& lightmaps = queue.lightmaps;
        if (!alpha || (solid.displayGroups & hiddenGroups))
            return;
        const bool selected = (!selectedFaces || !selectionDelta.isNull()) &&
            ((solid.entity == entity && solid.index == brush) || selection.contains({solid.entity, solid.index}));
        const auto delta = selected ? selectionDelta : QVector3D{};
        // Surface-edit overlays can extend beyond the original bounds.
        if (!worldSpace && !overlayBrushes.contains({solid.entity, solid.index}) && solid.low != solid.high) {
            const auto start = trace ? phases.nsecsElapsed() : 0;
            const auto timer = qScopeGuard([&] { if (trace) queue.timings.brush += phases.nsecsElapsed()-start; });
            const auto center = (solid.low + solid.high) * .5f + delta - camera.eye;
            const auto half = (solid.high - solid.low) * .5f;
            if (outsideView(center,half) || (linkMask && !touchesLink(center,half))) return;
            if (coverage && gpu && alpha==255 && !deferredOnly && onlyFace<0 &&
                mask->hiddenBrush(center,half,r,up,f)) return;
        }
        // A reused static scene with GPU blending defers only tool faces
        // here. The ordinary pass below still draws each sorted face, and
        // handles all previews, CPU layers and translucent entities.
        if (deferredOnly && gpuBlend && toolTransparency && pass == WalkGpu::BrushPass::Reuse) {
            const auto index = &solid - scene.brushes.constData();
            for (const auto& face : gpu->toolFaces(index)) {
                if (QVector3D::dotProduct(face.inward,camera.eye) > face.distance + .01f) continue;
                transparent.append({&solid,nullptr,view(face.center).z(),(alpha+1)/2,face.index});
            }
            return;
        }
        const auto brushColor =
            style == RenderStyle::Flat
                ? QColor::fromHsv(int((201u + 43u * solid.entity + 137u * solid.index) % 360u), 177, 215).rgb()
                : qRgb(151, 171, 179);
        const int end = onlyFace < 0 ? int(solid.faces.size()) : onlyFace + 1;
        for (int faceIndex = std::max(0, onlyFace); faceIndex < end; ++faceIndex) {
            const FaceKey keyFace{solid.entity, solid.index, faceIndex};
            const BrushSurface* surface = &solid.faces[faceIndex];
            if (collectingWireFaces && worldFill && smallQuad(*surface,*guides)) continue;
            const QString* replacement = nullptr;
            if (camera.surfacePreview) {
                const auto& preview = *camera.surfacePreview;
                if (!preview.overrides.empty()) {
                    const auto it = preview.overrides.find(keyFace);
                    if (it!=preview.overrides.end()) surface = &it->second;
                }
                if ((!collectingWireFaces || hiddenGroups) && !preview.selection.isEmpty() &&
                    std::binary_search(preview.selection.cbegin(),preview.selection.cend(),keyFace))
                    replacement = &preview.texture;
            }
            const auto& face = *surface;
            // A single-pixel pick already knows the first face actually covering
            // this texel. Keep it on ties without building a full render mesh.
            if (hit && pickedPlane && hit->brush>=0 && CoplanarFaces::samePlane(*pickedPlane,face)) continue;
            const auto flatColor = smoothing
                ? QColor::fromHsv(int((43u + 137u * camera.smoothingGroups->group(keyFace)) % 360u), 170, 230).rgb()
                : brushColor;
            if (!worldSpace && style != RenderStyle::Wireframe &&
                QVector3D::dotProduct(face.inward, camera.eye - delta) > face.distance + 0.01f)
                continue;
            if (densePaint && drawingGuides && guides && smallQuad(face,*guides)) continue;
            const auto& materialName = replacement ? *replacement : face.texture;
            const auto name = (collectingWireFaces && !hiddenGroups) || (drawingGuides && densePaint)
                ? QString{} : materialName.toUpper();
            if (hiddenMapTexture(hiddenGroups,name))
                continue;
            int normalAxis = 0;
            for (int axis = 1; axis < 3; ++axis)
                if (std::abs(face.inward[axis]) > std::abs(face.inward[normalAxis]))
                    normalAxis = axis;
            const bool marked = drawingGuides || (collectingWireFaces && worldFill) ||
                (!densePaint && highlightSelection && (!gpuWire || collectingWireFaces) &&
                 (selectedFaces ? std::binary_search(markedFaces.cbegin(),markedFaces.cend(),keyFace) : selected));
            if (collectingWireFaces && !marked) continue;
            const bool dynamicSky = !densePaint && camera.dynamicSky && name == "SKY";
            const bool markersOnly = marked && selectedFaces && !showFaceMask && !dynamicSky;
            const bool translucentTool = !densePaint && toolTransparency && isTransparentToolTexture(name);
            const bool deferred = (marked && selectedFaces && !gpuFaces && !gpuWire) || (dynamicSky && !nativeSky) || translucentTool;
            if (replay && deferred) {
                *replay = true;
                return;
            }
            if (deferredOnly && !deferred) continue;
            if (gpu && deferred && !gpuBlend) {
                if (deferredBrushes.isEmpty() || deferredBrushes.last() != &solid)
                    deferredBrushes.append(&solid);
                // With the mask hidden, keep the original GPU texels when the user
                // selects another face. Only its depth-tested markers need readback.
                if (translucentTool || gpuFaces || !markersOnly) continue;
            }
            const bool maskedSelection = marked && selectedFaces && showFaceMask;
            if (!guides && !gpuWire && wire.isActive())
                wire.setPen(marked && !selectedFaces ? QColor("#ff4545") : QColor("#a4c5d4"));
            if (toolTransparency && onlyFace < 0 && (translucentTool || alpha < 255)) {
                if (face.vertices.size() < 3) continue;
                QVector3D center;
                for (const auto& vertex : face.vertices) center += vertex;
                center /= float(face.vertices.size());
                transparent.append({&solid, nullptr, view(center + delta).z(),
                                    translucentTool ? (alpha + 1) / 2 : alpha, faceIndex});
                continue;
            }
            const auto transformStart = trace ? phases.nsecsElapsed() : 0;
            auto& input = queue.scratch;
            input.resizeForOverwrite(face.vertices.size());
            auto* out = input.data();
            float nearZ = std::numeric_limits<float>::infinity(), farZ = -nearZ;
            const float gridScale = grid ? 16.f / solid.lightmapStep : 1.f;
            for (auto p : face.vertices) {
                if (piece) {
                    // Clip the original rectangle before computing UVs, preserving winding and scale.
                    auto& u = p[(normalAxis+1)%3];
                    auto& v = p[(normalAxis+2)%3];
                    u = std::clamp(u,float(piece->x()),float(piece->x()+piece->width()));
                    v = std::clamp(v,float(piece->y()),float(piece->y()+piece->height()));
                }
                const auto position = worldSpace ? p : view(p + delta);
                nearZ = std::min(nearZ, position.z());
                farZ = std::max(farZ, position.z());
                *out++ = Vertex{position,
                                {(QVector3D::dotProduct(p, face.u) + face.shift.x()) * gridScale,
                                 (QVector3D::dotProduct(p, face.v) + face.shift.y()) * gridScale},
                                {(p + delta)[(normalAxis + 1) % 3], (p + delta)[(normalAxis + 2) % 3]}};
            }
            if (trace) {
                queue.timings.transform += phases.nsecsElapsed()-transformStart;
                queue.timings.vertices += input.size();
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
                                axis(face.u,face.v),axis(face.v,face.u),center.inv,gradient,
                                guides);
            };
            if (collectingWireFaces) {
                if (showFaceMask && !worldFill) {
                    const auto bounds = screenBounds(poly);
                    if (!bounds.isEmpty()) {
                        for (qsizetype i=2;i<poly.size();++i) {
                            guides->mask.push_back(poly.front().view);
                            guides->mask.push_back(poly[i-1].view);
                            guides->mask.push_back(poly[i].view);
                        }
                    }
                }
                markers();
                continue;
            }
            if (drawingGuides || (deferredOnly && markersOnly)) {
                markers();
                continue;
            }
            if (style == RenderStyle::Wireframe) {
                if (!wireLinkDepth.isEmpty()) {
                    const auto tex = textures.constFind(name);
                    wireOccluder({poly.constData(),size_t(poly.size())}, tex == textures.cend() ? nullptr : &tex.value(),layer);
                }
                if (gpuWire) continue;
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
            const float light = previewLighting ? .18f :
                (style == RenderStyle::Textured && !(vulkan && worldSpace && !gpu->bspMarkers())) || smoothing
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
            const auto tint = maskedSelection ? SelectionTint::Face :
                              marked && !selectedFaces ? SelectionTint::Object : SelectionTint::None;
            const auto* texture = style == RenderStyle::Flat || grid || smoothing || tex == textures.cend() ? nullptr : &tex.value();
            if (replay) {
                if (queue.vertices.size()+poly.size()>65536) {
                    *replay = true;
                    return;
                }
                litFaces.push_back({queue.vertices.size(),size_t(poly.size()),keyFace,texture,flatColor,light,
                                    tint==SelectionTint::Object,dynamicSky && nativeSky,{}});
                queue.vertices.insert(queue.vertices.end(),poly.cbegin(),poly.cend());
                continue;
            }
            const WalkLightmap* lighting = nullptr;
            if (gpu && batchLighting) {
                // With coverage, defer even cached faces until closer walls are known.
                // Otherwise queue from the first miss, preserving sky and face order.
                const bool sky = name == "SKY";
                if (!coverage && litFaces.empty() && !sky) lighting = camera.lighting->cachedLightmap(solid, faceIndex);
                if (coverage || !litFaces.empty() || (!sky && !lighting)) {
                    WalkCoverage::Bounds bounds{};
                    if (coverage) {
                        const auto start = trace ? phases.nsecsElapsed() : 0;
                        const auto timer = qScopeGuard([&] { if (trace) queue.timings.mask += phases.nsecsElapsed()-start; });
                        // Rounding in clipDepth can put a near vertex just behind the GPU
                        // clip plane. Use an inset polygon for occlusion only. Never cull
                        // the near face itself, or change the vertices used for drawing.
                        if (clipNear && std::any_of(poly.cbegin(),poly.cend(),
                                                   [](const Vertex& p) { return p.view.z()<1; })) {
                            mask->add(clipDepth(poly,1.01f,true),texture,camera.masked,camera.farClip);
                        } else {
                            bounds = mask->add(poly,texture,camera.masked,camera.farClip);
                            if (bounds.rejected) continue;
                        }
                    }
                    const auto enqueueStart = trace ? phases.nsecsElapsed() : 0;
                    litFaces.push_back({queue.vertices.size(),size_t(poly.size()),keyFace,texture,flatColor,light,tint == SelectionTint::Object,
                                        dynamicSky && nativeSky, bounds});
                    queue.vertices.insert(queue.vertices.end(),poly.cbegin(),poly.cend());
                    lightmaps.push_back({sky ? nullptr : &solid, faceIndex, normalAxis, {}});
                    if (trace) queue.timings.enqueue += phases.nsecsElapsed()-enqueueStart;
                    // Give late occluders a chance to hide earlier faces. Bound
                    // the deferred geometry separately from the lighting jobs.
                    if (lanes==1 && (litFaces.size() == (coverage ? 32768 : 384) || queue.vertices.size()>=131072)) {
                        flushLitFaces(queue);
                    }
                    continue;
                }
            } else if (camera.lighting && (style == RenderStyle::Shaded || previewLighting) && name != "SKY") {
                lighting = camera.lighting->surface(solid, faceIndex, normalAxis);
            }
            if (gpu) {
                const std::span<const Vertex> vertices(poly.constData(),size_t(poly.size()));
                if (gpuBlend) {
                    // Bound the copy of the previous color layer in framebuffer pixels.
                    const auto bounds = screenBounds(poly);
                    if (!bounds.isEmpty()) {
                        gpu->faceSpan(vertices,keyFace,texture,flatColor,light,nullptr,tint,false,bounds,alpha);
                        if (gpuFaces && marked) guideFaces.push_back({&solid,faceIndex,bounds,nearZ});
                    }
                    continue;
                }
                if (probes>0 && !groups.empty()) {
                    --probes;
                    if (!clipNear && !dynamicSky && alpha==255 && nearZ>1.01f &&
                        screenBounds(poly).width()>=size.width()/8) {
                        if (!streamMask) streamMask.emplace(size,lens,scene.brushes.size());
                        streamMask->add(vertices,texture,camera.masked,camera.farClip);
                    }
                }
                gpu->faceSpan(vertices,keyFace,texture,flatColor,light,lighting,
                              rangeSelection && worldSpace ? SelectionTint::None : tint,
                              dynamicSky && nativeSky,{},255,worldSpace && &solid==camera.previewBrush);
                if (gpuFaces && marked) {
                    const auto bounds = screenBounds(poly);
                    if (!bounds.isEmpty()) guideFaces.push_back({&solid,faceIndex,bounds,nearZ});
                }
                continue;
            }
            const float previousDepth = hit ? depth.front() : 0.f;
            int lightmapIndex = -1;
            if (queueTriangles && lighting) {
                // A later surface lookup can evict this tile. Share its samples until the batch finishes.
                lightmapIndex = int(queuedLightmaps.size());
                queuedLightmaps.append(*lighting);
            }
            const auto first = project(poly[0]);
            auto previous = project(poly[1]);
            for (int i = 2; i < poly.size(); ++i) {
                const auto next = project(poly[i]);
                if (queueTriangles)
                    brushTriangles.append({first, previous, next, texture, flatColor, light, tint, alpha,
                                           name == "SKY", lightmapIndex});
                else
                    triangle(image, depth, first, previous, next, texture, flatColor, light, tint, camera,
                             true, alpha, name == "SKY", lighting);
                previous = next;
            }
            if (hit && depth.front() > previousDepth) {
                *hit = {face.vertices.front() + delta, -face.inward, solid.entity, solid.index, materialName};
                if (resolvePlanes) pickedPlane = &face;
            }
            markers();
        }
    };
    const float cubeDepthExtent = pointCubeHalfSize * (std::abs(f.x()) + std::abs(f.y()) + std::abs(f.z()));
    auto markerClipped = [&](const ScenePoint& point, float z) {
        const auto* box = camera.models ? camera.models->marker(point.entity) : nullptr;
        const auto center = point.position + (box ? box->center : QVector3D{});
        if (box) z += QVector3D::dotProduct(box->center,f);
        auto radiusAlong = [&](const QVector3D& n) {
            return std::abs(n.x())*box->half.x()+std::abs(n.y())*box->half.y()+std::abs(n.z())*box->half.z();
        };
        const bool direction = point.isTeleportDestination() && !point.forward.isNull();
        const float extent = direction ? teleportArrowLength + teleportArrowHeadHalfWidth : box ? radiusAlong(f) : cubeDepthExtent;
        if (z + extent < 1 || (camera.farClip > 0 && z - extent > camera.farClip)) return true;
        for (const auto& normal : sides) {
            const float radius = direction ? extent * normal.length() : box ? radiusAlong(normal)
                : pointCubeHalfSize * (std::abs(normal.x()) + std::abs(normal.y()) + std::abs(normal.z()));
            if (QVector3D::dotProduct(center - camera.eye, normal) + radius < -.01f) return true;
        }
        return false;
    };
    auto drawBrush = [&](const SceneBrush& solid, int alpha, int onlyFace = -1) {
        processBrush(batch,solid,alpha,onlyFace);
    };
    auto drawLayer = [&](const Translucent& item) {
        if (item.pieces < 0) drawBrush(*item.brush,item.alpha,item.faceIndex);
        else for (const auto& rect : visiblePieces[item.pieces])
            processBrush(batch,*item.brush,item.alpha,item.faceIndex,&rect);
    };
    auto flushTriangles = [&] {
        if (brushTriangles.isEmpty()) return;
        const auto draw = [&](const BrushTriangle& t, const RasterBand* band) {
            const auto* lightmap = t.lightmapIndex >= 0 ? &queuedLightmaps.at(t.lightmapIndex) : nullptr;
            triangle(image, depth, t.a, t.b, t.c, t.texture, t.flat, t.light, t.tint, camera,
                     true, t.alpha, t.sky, lightmap, -1, band);
        };
        const auto& triangles = std::as_const(brushTriangles);
        if (triangles.size() < 8) {
            for (const auto& t : triangles) draw(t, nullptr);
        } else {
            auto& pool = rasterPool();
            const int count = std::min(image.height(), pool.maxThreadCount());
            RasterBand frame{image.bits(), depth.data(), camera.pointIds ? camera.pointIds->bits() : nullptr, 0, image.height()};
            QtConcurrent::blockingMap(&pool, bandIndices.begin(), bandIndices.begin() + count, [&](int n) {
                auto band = frame;
                band.first = frame.end * n / count;
                band.end = frame.end * (n + 1) / count;
                for (const auto& t : triangles) draw(t, &band);
            });
        }
        brushTriangles.clear();
        queuedLightmaps.clear();
    };
    auto spriteBounds = [&](const MapSprite& sprite, QVector3D p, int index = -1) {
        if (p.z() < 1 || (camera.farClip > 0 && p.z() > camera.farClip)) return QRectF();
        const auto& frame = sprite.asset->frames[index < 0 ? sprite.frameAt(camera.spriteSeconds) : index];
        const double k = lens / p.z();
        const double step = k * sprite.scale;
        return QRectF(centerX + k * p.x() + frame.origin.x() * step,
                      centerY - k * p.y() - frame.origin.y() * step,
                      frame.size.width() * step, frame.size.height() * step);
    };
#ifdef GAMS_QA_TRACE
    std::optional<QaSpan> linkTime;
#endif
    if (gpuWire) {
#ifdef GAMS_QA_TRACE
        std::optional<QaSpan> modelTime;
        if (QaPaint::current) modelTime.emplace(&QaPaint::modelMs,"wire_models");
#endif
        QMatrix4x4 matrix;
        auto row = [&](QVector3D axis) { return QVector4D(axis,-QVector3D::dotProduct(axis,camera.eye)); };
        matrix.setRow(0,row(r));
        matrix.setRow(1,row(up));
        matrix.setRow(2,row(f));
        for (const auto& point : scene.points) {
            if (!opacity(point)) continue;
            const bool selected = highlightSelection && (point.entity == entity || selection.contains({point.entity,-1}));
            const auto p = view(point.position);
            const auto* sprite = camera.models ? camera.models->sprite(point.entity) : nullptr;
            const auto* model = camera.models ? camera.models->get(point.entity) : nullptr;
            if (sprite) {
                auto bounds = spriteBounds(*sprite,p);
                if (bounds.intersects(QRectF(QPointF(),size))) gpu->wireSprite(bounds,p.z(),selected);
            } else if (model && (!camera.modelDistance || (point.position-camera.eye).length() <= camera.modelDistance))
                gpu->model(*model,camera,matrix,style,point.entity,selected);
            else if (!markerClipped(point,p.z()))
                gpu->marker(point,camera,matrix,selected);
        }
#ifdef GAMS_QA_TRACE
        modelTime.reset();
#endif
        std::vector<FaceGuides> wireGuides;
        if (!markedFaces.isEmpty()) {
            worldFill = showFaceMask && gpu->prepareWireFill(scene,markedFaces,hiddenGroups);
            // Only stream the selected polygons. The edge mesh stays resident
            // across mask toggles, selection changes and camera turns.
            worldSpace = false;
            const auto n = scene.brushes.size();
            const int workers = int(std::clamp<qsizetype>(n/512,1,rasterPool().maxThreadCount()));
            wireGuides.resize(workers);
            auto prepare = [&](int i) {
                WalkQueue queue;
                auto& part = wireGuides[i];
                part.size = size;
                for (qsizetype j=n*i/workers;j<n*(i+1)/workers;++j) {
                    const auto& b = scene.brushes.at(j);
                    processBrush(queue,b,opacity(b),-1,nullptr,nullptr,nullptr,&part);
                }
            };
            if (workers==1) prepare(0);
            else QtConcurrent::blockingMap(&rasterPool(),bandIndices.begin(),bandIndices.begin()+workers,prepare);
            if (!worldFill) for (const auto& part : wireGuides) gpu->wireMask(part.mask,faceMaskAlpha);
        }
        depth.clear();
        if (!wireGuides.empty() && gpu->presentingPaint()) {
            QImage ink(size,QImage::Format_ARGB32_Premultiplied);
            if (ink.isNull()) gpu->configurePresentation(nullptr);
            else {
                ink.fill(Qt::transparent);
                for (const auto& part : wireGuides) part.paint(ink);
                gpu->presentPaint(ink);
            }
        }
        if (!gpu->resolve(image,depth)) return {};
        if (!image.isNull()) for (const auto& part : wireGuides) part.paint(image);
        if (!drawLinks || image.isNull()) return image;

        // Vulkan draws the complete wire scene. Reuse the clipped faces below
        // for link occlusion only, including alpha holes and both sides of walls.
#ifdef GAMS_QA_TRACE
        std::optional<QaSpan> maskTime;
        if (auto* qa = QaPaint::current) {
            qa->linkCount = int(camera.targetLinks.size());
            linkTime.emplace(&QaPaint::linkMs,"wire_occlusion");
            maskTime.emplace(&QaPaint::maskMs,"wire_link_mask");
        }
#endif
        linkMask.emplace(size);
        visitLinks([&](int x,int y,double,QRgb) { linkMask->add(x,y); });
        const auto bounds = linkMask->bounds;
        if (bounds.isEmpty()) return image;
        // Allocate after checking for a matching static depth image.
        worldSpace = false;
        sides = {f*((centerX-bounds.left()+1)/lens)+r, f*((bounds.right()+2-centerX)/lens)-r,
                 f*((bounds.bottom()+2-centerY)/lens)+up, f*((centerY-bounds.top()+1)/lens)-up};
    }
    std::vector<quint8> rejected;
    auto inModelRange = [&](const ScenePoint& point) {
        return !camera.modelDistance || (point.position-camera.eye).length()<=camera.modelDistance;
    };
    auto drawPoint = [&](const ScenePoint& point, int alpha, const MapSprite* sprite = nullptr,
                         const RasterBand* modelLayer = nullptr) {
        if (!alpha)
            return;
        const auto p = view(point.position);
        const bool selectedPoint = point.entity == entity || selection.contains({point.entity, -1});
        if (sprite) {
            const auto bounds = spriteBounds(*sprite, p);
            if (bounds.isEmpty() || (hit && sprite->editorIcon)) return;
            const auto& asset = *sprite->asset;
            const auto& frame = asset.frames[sprite->frameAt(camera.spriteSeconds)];
            const double step = double(lens / p.z()) * sprite->scale;
            const double x0 = bounds.x(), y0 = bounds.y();
            if (wire.isActive()) {
                wire.setPen(selectedPoint ? QColor("#ff4545") : QColor("#a4c5d4"));
                wire.drawRect(bounds);
                if (wireLinkDepth.isEmpty()) return;
            }
            const QRect visible = bounds.intersected(QRectF(linkMask ? linkMask->bounds : image.rect())).toAlignedRect();
            if (visible.isEmpty()) return;
            flushTriangles();
            const float inv = 1 / p.z();
            const auto* pixels = reinterpret_cast<const uchar*>(asset.bytes.constData() + frame.offset);
            for (int y = visible.top(); y <= visible.bottom(); ++y) {
                const int v = int(std::floor((y + .5 - y0) / step));
                if (v < 0 || v >= frame.size.height()) continue;
                auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
                auto* ids = camera.pointIds ? reinterpret_cast<quint32*>(camera.pointIds->scanLine(y)) : nullptr;
                auto next = [&](int x) { return linkMask ? linkMask->next(y,x,visible.right()) : x; };
                for (int x = next(visible.left()); x <= visible.right(); x = next(x+1)) {
                    const int u = int(std::floor((x + .5 - x0) / step));
                    if (u < 0 || u >= frame.size.width()) continue;
                    auto& z = (wire.isActive() || gpuWire ? wireLinkDepth : depth)[y * image.width() + x];
                    if (inv <= z) continue;
                    const int index = pixels[v * frame.size.width() + u];
                    if (asset.format == 3 && index == 255) continue;
                    const int a = asset.format == 2 ? alpha * index / 255 : alpha;
                    QRgb color = asset.palette[asset.format == 2 ? 255 : index];
                    const bool additive = asset.format == 1 || point.renderMode == 5;
                    if (!a || (additive && !(color & 0xffffff))) continue;
                    if (wire.isActive() || gpuWire) { z = inv; continue; }
                    if (highlightSelection && selectedPoint)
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
        if (model && inModelRange(point)) {
            // Studio geometry may surround the eye even when its origin is behind it.
            // Clip the posed triangles below, just as the GPU clips opaque models.
            if (narrow && rejected.empty() && !modelRay.intersects(*model,sampleEnd)) return;
            if (gpuWire) {
                const auto box = model->localPoseBounds(camera.modelSeconds);
                const auto center = model->transform.map((box.min+box.max)*.5f)-camera.eye;
                const auto local = (box.max-box.min)*.5f;
                QVector3D half;
                for (int i=0;i<3;++i) for (int j=0;j<3;++j)
                    half[i] += std::abs(model->transform(i,j))*local[j];
                if (outsideView(center,half) || !touchesLink(center,half)) return;
            } else flushTriangles();
            if (!gpuWire && wire.isActive()) {
                wire.setPen(selectedPoint ? QColor("#ff4545") : QColor("#a4c5d4"));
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
                    if (gpuWire || wire.isActive()) {
                        wireOccluder(poly,tex,modelLayer);
                        if (gpuWire) return;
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
                                     highlightSelection && selectedPoint ? SelectionTint::Object : SelectionTint::None,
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
        if (markerClipped(point, p.z())) return;
        // Draw only the axis-aligned faces that face the eye. The same triangles
        // supply visible pixels, depth and picking IDs in both render backends.
        const auto* box = camera.models ? camera.models->marker(point.entity) : nullptr;
        const auto center = point.position + (box ? box->center : QVector3D{});
        const auto half = box ? box->half : QVector3D(pointCubeHalfSize,pointCubeHalfSize,pointCubeHalfSize);
        const QVector3D eye = camera.eye - center;
        flushTriangles();
        const bool teleport = point.isTeleportDestination();
        const bool direction = teleport && !point.forward.isNull();
        const auto& colors = box ? box->colors : teleport ? teleportMarkerColors : pointMarkerColors;
        constexpr std::array<QPoint, 4> corners{QPoint(-1,-1), QPoint(1,-1), QPoint(1,1), QPoint(-1,1)};
        const auto tint = highlightSelection && selectedPoint ? SelectionTint::CubeEdges : SelectionTint::None;
        bool cubeQueued = false;
        const auto drawMarkerFace = [&](QList<Vertex> face, QRgb color, SelectionTint faceTint) {
            face = clipDepth(face, 1, true);
            if (!face.isEmpty() && camera.farClip > 0)
                face = clipDepth(face, camera.farClip, false);
            if (gpuWire) {
                if (face.size()>=3) wireOccluder({face.constData(),size_t(face.size())},nullptr);
                return;
            }
            if (gpu && gpuBlend && face.size() >= 3) {
                const auto bounds = screenBounds(face);
                if (!bounds.isEmpty()) {
                    gpu->markerOverlay({face.constData(),size_t(face.size())},color,bounds,alpha,
                                       camera.pointIds ? quint32(point.entity)+1 : 0,
                                       faceTint==SelectionTint::CubeEdges,cubeQueued);
                    cubeQueued = !direction;
                }
                return;
            }
            for (int i = 2; i < face.size(); ++i)
                triangle(image, depth, project(face[0]), project(face[i-1]), project(face[i]), nullptr,
                         color, 1.f, faceTint, camera, false, alpha, false, nullptr, point.entity);
        };
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(eye[axis]) <= half[axis]) continue;
            QVector3D offset;
            offset[axis] = std::copysign(half[axis], eye[axis]);
            QList<Vertex> face;
            for (const auto corner : corners) {
                offset[(axis + 1) % 3] = corner.x() * half[(axis+1)%3];
                offset[(axis + 2) % 3] = corner.y() * half[(axis+2)%3];
                face.append({view(center + offset), QPointF(corner), {}});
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
    if (gpuWire) {
        const auto bounds = linkMask->bounds;
        auto& cache = gpu->wireDepth();
        const auto pixels = qsizetype(size.width())*size.height();
        // One blinking entity must not invalidate every static wall. Store
        // only depth independent of animation, then add live occluders below.
        const char* disabled = !camera.largeCache ? "cache_disabled" : pixels>(4<<20) ? "viewport_limit" :
            (camera.previewBrush || camera.surfacePreview) ? "preview" :
            camera.transparentToolTextures || camera.dynamicSky ? "material_mode" :
            stop.stop_requested() ? "cancelled" : nullptr;
        const char* miss = disabled ? disabled : cache.size.isEmpty() ? "cold" :
            cache.size!=size ? "resize" : cache.eye!=camera.eye || cache.yaw!=camera.yaw ||
            cache.pitch!=camera.pitch || cache.focal!=camera.focalRatio || cache.farClip!=camera.farClip ? "camera" :
            cache.hidden!=hiddenGroups || cache.masked!=camera.masked || cache.filter!=camera.filter ||
            cache.opacity!=camera.entityOpacity ? "visibility" :
            !cache.source.isSharedWith(scene.brushes) ? "scene" :
            !cache.textures.isSharedWith(textures) ? "textures" :
            cache.pixels!=linkMask->bits ? "mask" : nullptr;
        const bool same = !miss;
        const bool hitDepth = same && !cache.depths.isEmpty();
        if (hitDepth) wireLinkDepth = cache.depths;
        else wireLinkDepth.fill(0,pixels);
        const bool storeDepth = same && !hitDepth;
        if (!same) {
            cache = {};
            if (!disabled)
                cache = {scene.brushes,textures,linkMask->bits,{},size,camera.eye,camera.yaw,camera.pitch,
                         camera.focalRatio,camera.farClip,hiddenGroups,camera.masked,camera.filter,camera.entityOpacity};
        }
        if (storeDepth && camera.entityOpacity) {
            cache.animated.clear();
            for (int i=0;i<scene.brushes.size();++i)
                if (scene.brushes.at(i).hasAnimatedOpacity()) cache.animated.append(i);
        }
#ifdef GAMS_QA_TRACE
        if (auto* qa = QaPaint::current) {
            qa->linkHit = hitDepth;
            qa->depthReason = miss ? miss : hitDepth ? "hit" : "build";
            qa->movingOccluders = same ? int(cache.animated.size()) : -1;
        }
#endif
        std::vector<const ScenePoint*> models;
        auto occlude = [&](qsizetype n,size_t count) {
            if (!n && !count) return;
            const int workers = int(std::min<qsizetype>({rasterPool().maxThreadCount(),
                std::max(n/512,qsizetype(count/4)),
                1+(4<<20)/pixels}));
            if (workers<2 || (!count && (bounds.height()<8 || bounds.width()<8))) {
                for (qsizetype j=0;j<n;++j) {
                    const auto& b = scene.brushes.at(j);
                    if (!storeDepth || !camera.entityOpacity || !b.hasAnimatedOpacity()) drawBrush(b,opacity(b));
                }
                for (size_t j=0;j<count;++j) drawPoint(*models[j],opacity(*models[j]));
            } else {
                std::vector<float> extra(pixels*(workers-1));
                RasterBand target{image.bits(),wireLinkDepth.data(),nullptr,0,size.height()};
                QtConcurrent::blockingMap(&rasterPool(),bandIndices.begin(),bandIndices.begin()+workers,[&](int i) {
                    WalkQueue queue;
                    auto layer = target;
                    if (i) layer.depths = extra.data()+(i-1)*pixels;
                    for (auto j=n*i/workers;j<n*(i+1)/workers;++j) {
                        const auto& solid = scene.brushes.at(j);
                        if (storeDepth && camera.entityOpacity && solid.hasAnimatedOpacity()) continue;
                        processBrush(queue,solid,opacity(solid),-1,nullptr,nullptr,&layer);
                    }
                    for (size_t j=i;j<count;j+=workers)
                        drawPoint(*models[j],opacity(*models[j]),nullptr,&layer);
                });
                for (int y=bounds.top();y<=bounds.bottom();++y) {
                    for (int x=linkMask->next(y,bounds.left(),bounds.right());x<=bounds.right();
                         x=linkMask->next(y,x+1,bounds.right())) {
                        const auto index = y*size.width()+x;
                        for (int i=0;i<workers-1;++i)
                            target.depths[index] = std::max(target.depths[index],extra[i*pixels+index]);
                    }
                }
            }
        };
        if (storeDepth) {
#ifdef GAMS_QA_TRACE
            QaSpan buildTime(&QaPaint::staticDepthMs,"static_link_depth");
#endif
            occlude(scene.brushes.size(),0);
            if (!stop.stop_requested()) cache.depths = wireLinkDepth;
        }
#ifdef GAMS_QA_TRACE
        QaSpan liveTime(&QaPaint::liveDepthMs,same ? "live_link_depth" : "combined_link_depth");
#endif
        if (same) for (int j : std::as_const(cache.animated)) {
            const auto& b = scene.brushes.at(j);
            drawBrush(b,opacity(b));
        }
        for (const auto& point : scene.points) {
            const auto* sprite = camera.models ? camera.models->sprite(point.entity) : nullptr;
            if (!sprite && camera.models && camera.models->get(point.entity) && inModelRange(point))
                models.push_back(&point);
            else drawPoint(point,opacity(point),sprite);
        }
        occlude(same ? 0 : scene.brushes.size(),models.size());
        paintLinks(wireLinkDepth);
        return image;
    }
    QList<const SceneBrush*> softwareBrushes;
    auto submitBrush = [&](const SceneBrush& solid) {
        if (narrow && solid.low != solid.high &&
            !ViewBounds{solid.low,solid.high}.ray(camera.eye,sampleRay,sampleEnd)) return;
        // Live terrain excludes edits, hidden groups and selection. Keep
        // ordinary world rows out of the general polygon/lighting path.
        if (liveTerrain && !probes && !solid.entity && !solid.renderMode && solid.low!=solid.high) {
            const auto center = (solid.low+solid.high)*.5f-camera.eye;
            const auto half = (solid.high-solid.low)*.5f;
            if (outsideView(center,half)) return;
            // Straddling geometry still needs CPU clipping and UV interpolation.
            const float z = QVector3D::dotProduct(center,f);
            const float radius = std::abs(f.x())*half.x()+std::abs(f.y())*half.y()+std::abs(f.z())*half.z();
            if (z-radius>1.01f && (camera.farClip<=0 || z+radius<camera.farClip-.01f) &&
                gpu->submitTerrain(&solid-scene.brushes.constData(),solid,camera.eye)) return;
        }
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
    // Only the opaque lighting pass is independent of GPU state and overlay
    // lists. Workers visit contiguous ranges so ties retain document order.
    auto parallelWalk = [&] {
        const auto n = scene.brushes.size();
        if (!coverage || n<1024 || toolTransparency || (camera.dynamicSky && !nativeSky) ||
            QThread::idealThreadCount()<4) return false;
        if (n<12000) {
            qsizetype faces = 0;
            for (const auto& solid : scene.brushes) {
                faces += solid.faces.size();
                if (faces>=12000*6) break;
            }
            if (faces<12000*6) return false;
        }
        constexpr int maxLanes = 6;
        lanes = std::min(maxLanes,QThread::idealThreadCount()/2);
        auto& workers = batch.workers;
        workers.resize(lanes);
        static QThreadPool pool;
        const auto start = trace ? phases.nsecsElapsed() : 0;
        // Reproject likely occluders using this frame's geometry, visibility
        // and textures. Discard their draw requests: the normal traversal
        // must still submit every visible face in document order.
        if (previewLighting) batch.occluders.clear();
        for (const auto index : batch.occluders) {
            if (index>=n) continue;
            const auto& solid = scene.brushes[index];
            if (opacity(solid)==255) processBrush(batch,solid,255,-1);
            if (batch.faces.size()>=32768 || batch.vertices.size()>=131072) break;
        }
        bool seeded = !batch.faces.empty();
        if (trace) work.add(batch.timings);
        batch.clear();
        // Always finish the current MAP solid (at most 128 faces). Only the
        // contiguous prefix can draw, but every opaque depth proof is useful.
        constexpr size_t faceLimit = sizeof(void*)==8 ? 65536 : 32768;
        constexpr size_t vertexLimit = sizeof(void*)==8 ? 524288 : 131072;
        // Sample the input density without a second scene walk. Target up to
        // three input faces per slot before back-face and frustum rejection.
        qsizetype samples = 0, faces = 0;
        for (qsizetype i=0;i<n;i+=(n+127)/128) {
            const auto& solid = scene.brushes[i];
            if (!(solid.displayGroups & hiddenGroups)) faces += solid.faces.size();
            ++samples;
        }
        const auto maxWidth = std::clamp<qsizetype>(3*qsizetype(faceLimit)*lanes*samples /
            std::max<qsizetype>(1,faces),lanes,n);
        std::array<qsizetype,maxLanes> next{};
        qsizetype width = maxWidth;
        for (qsizetype first=0;first<n;) {
            const auto begin = trace && passes ? phases.nsecsElapsed() : start;
            ++passes;
            const auto count = std::min(n-first,width);
            auto boundary = [&](qsizetype lane) { return first+count*lane/lanes; };
            QtConcurrent::blockingMap(&pool,workers,[&](WalkQueue& queue) {
                if (!queue.coverage) queue.coverage.emplace(*coverage);
                else if (seeded) queue.coverage->resetFrom(*coverage);
                else queue.coverage->reset(size,lens,n,previewLighting);
                const auto lane = &queue-workers.data();
                const auto end = boundary(lane+1);
                auto& i = next[lane];
                i = boundary(lane);
                while (i<end && queue.faces.size()<faceLimit && queue.vertices.size()<vertexLimit) {
                    const auto& solid = scene.brushes[i++];
                    if (opacity(solid)==255) processBrush(queue,solid,255,-1);
                }
            });
            const auto merged = trace ? phases.nsecsElapsed() : 0;
            QtConcurrent::blockingMap(&pool,workers,[&](const WalkQueue& queue) {
                const auto part = &queue-workers.data();
                for (const auto& q : workers)
                    coverage->merge(*q.coverage,part,workers.size());
            });
            seeded = true;
            int last = 0;
            while (last+1<lanes && next[last]==boundary(last+1)) ++last;
            // Resize the next window to the observed capacity of the full
            // lane. Later speculative ranges will be revisited in source order.
            if (next[last]<boundary(last+1))
                width = (next[last]-boundary(last))*lanes;
            else width = std::min(maxWidth,width*2);
            first = next[last];
            for (int lane=0;lane<lanes;++lane) {
                auto& q = workers[lane];
                if (trace) queuedFaces += q.faces.size();
                if (lane>last) {
                    if (trace) work.add(q.timings);
                    q.clear();
                }
            }
            const auto checked = trace ? phases.nsecsElapsed() : 0;
            QtConcurrent::blockingMap(&pool,workers,compact);
            if (trace) {
                traversalNs += merged-begin;
                mergeNs += checked-merged;
                compactNs += phases.nsecsElapsed()-checked;
            }
            if (!previewLighting && passes==1) batch.rememberOccluders(scene.brushes.constData());
            gpu->reserveWalkVertices(first==n);
            for (int lane=0;lane<=last;++lane) flushLitFaces(workers[lane]);
        }
        if (camera.entityOpacity)
            for (const auto& solid : scene.brushes)
                if (solid.renderMode && opacity(solid)!=255) submitBrush(solid);
        return true;
    };
    // The animation frame and texture table are immutable during the scan.
    // Leave a gap for each brush requiring compositing, then submit that
    // brush on the render thread in its original position among opaque faces.
    auto streamSelection = [&] {
        const auto n = scene.brushes.size();
        // During live translation the full visible scene is streamed even
        // for a small selection. Split the scan by scene size in that case.
        const bool liveSelection = !camera.cacheStaticBrushes && selection.size()>=2 && n>=4096;
        const bool upload = worldSpace && rangeSelection && n>=4096 && !densePaint;
        if (!vulkan || (!upload && (pass!=WalkGpu::BrushPass::Stream || (!liveSelection && selection.size()<2048))) ||
            n<2048 ||
            gpuWire || camera.lighting || camera.surfacePreview || selectedFaces || camera.previewBrush ||
            !selectionDelta.isNull() || QThread::idealThreadCount()<4 ||
            (style!=RenderStyle::Textured && style!=RenderStyle::Shaded && style!=RenderStyle::Flat))
            return false;
        struct Lane {
            WalkQueue queue;
            std::vector<std::pair<size_t,qsizetype>> gaps;
        };
        std::array<Lane,maxScanBands> queues;
        for (qsizetype first=0;first<n;first+=32768) {
            const auto count = std::min<qsizetype>(32768,n-first);
            QtConcurrent::blockingMap(&rasterPool(),queues,[&](Lane& work) {
                const auto lane = &work-queues.data();
                const auto end = first + count*(lane+1)/maxScanBands;
                auto& q = work.queue;
                q.clear();
                work.gaps.clear();
                for (auto i=first+count*lane/maxScanBands; i<end; ++i) {
                    const auto& solid = scene.brushes[i];
                    const auto faces = q.faces.size(), vertices = q.vertices.size();
                    bool replay = opacity(solid)!=255 || vertices>=65536 ||
                                  (upload && camera.entityOpacity && solid.hasAnimatedOpacity());
                    if (!replay) processBrush(q,solid,255,-1,nullptr,&replay);
                    if (replay) {
                        // A tool face may follow ordinary faces of this solid.
                        q.faces.resize(faces);
                        q.vertices.resize(vertices);
                        work.gaps.emplace_back(faces,i);
                    }
                }
            });
            for (const auto& lane : queues) {
                const auto& q = lane.queue;
                size_t next = 0;
                auto flush = [&](size_t end) {
                    while (next<end) {
                        const auto& face = q.faces[next++];
                        gpu->faceSpan(std::span(q.vertices).subspan(face.first,face.count),face.key,
                                      face.texture,face.color,face.shade,nullptr,
                                      !upload && face.selected ? SelectionTint::Object : SelectionTint::None,face.sky);
                    }
                };
                for (auto [offset,index] : lane.gaps) {
                    flush(offset);
                    submitBrush(scene.brushes[index]);
                }
                flush(q.faces.size());
            }
        }
        return true;
    };
    // Layer pointers refer to this same immutable point array. Track coverage
    // by row instead of hashing each entity again during every pass.
    std::vector<quint8> submitted(gpu ? scene.points.size() : 0);
    auto markSubmitted = [&](const ScenePoint& point) {
        submitted[&point-scene.points.constData()] = 1;
    };
    auto onGpu = [&](const ScenePoint& point) {
        return !submitted.empty() && submitted[&point-scene.points.constData()];
    };
    auto submitActors = [&](qsizetype startIndex,bool blend,bool project,bool bsp,bool fast,bool residentOnly) {
        QMatrix4x4 viewMatrix;
        QList<const ScenePoint*> opaqueMarkers;
        auto viewRow = [&](QVector3D axis) { return QVector4D(axis, -QVector3D::dotProduct(axis, camera.eye)); };
        viewMatrix.setRow(0, viewRow(r));
        viewMatrix.setRow(1, viewRow(up));
        viewMatrix.setRow(2, viewRow(f));
        for (qsizetype i=startIndex; i<scene.points.size(); ++i) {
            const auto& point = scene.points.at(i);
            const auto* sprite = camera.models ? camera.models->sprite(point.entity) : nullptr;
            if (!project && (blend || fast) && sprite &&
                !spriteBounds(*sprite,view(point.position)).intersects(QRectF(QPointF(),size))) {
                markSubmitted(point);
                continue;
            }
            if (sprite || opacity(point) != 255) continue;
            const auto* model = camera.models ? camera.models->get(point.entity) : nullptr;
            const bool selectedPoint = highlightSelection && (point.entity == entity || selection.contains({point.entity, -1}));
            if (!model || (camera.modelDistance && (point.position-camera.eye).length() > camera.modelDistance)) {
                if (fast) {
                    // Even a distant marker used to force a full CPU depth plane.
                    // Preserve the CPU overlay order after all resident model poses.
                    if (!markerClipped(point,view(point.position).z()))
                        opaqueMarkers.append(&point);
                    markSubmitted(point);
                    continue;
                }
                if (!blend && !bsp) continue;
                if (!markerClipped(point,view(point.position).z()))
                    gpu->marker(point, camera, viewMatrix, selectedPoint);
            } else {
                const auto start = trace ? phases.nsecsElapsed() : 0;
                if (!gpu->model(*model, camera, viewMatrix, style, point.entity, selectedPoint, residentOnly)) return i;
                if (trace) modelNs += phases.nsecsElapsed()-start;
            }
            markSubmitted(point);
        }
        for (const auto* point : opaqueMarkers) {
            const bool selected = point->entity == entity || selection.contains({point->entity,-1});
            gpu->marker(*point,camera,viewMatrix,highlightSelection && selected);
        }
        return scene.points.size();
    };
    // Opaque streamed terrain owns the world buffers. The worker touches
    // only CPU actor data, and stops before the first non-resident pose.
    // In this mode transparent tools and sprites always use GPU blending.
    const bool parallelActors = liveTerrain && toolTransparency && !camera.pointIds && camera.models &&
        scene.points.size()>=2048 && rasterPool().maxThreadCount()>1;
    QFuture<qsizetype> actors;
    if (parallelActors) actors = QtConcurrent::run(&rasterPool(),[&] {
        return submitActors(0,true,true,false,false,true);
    });
    const auto joinActors = qScopeGuard([&] {
        if (parallelActors) actors.waitForFinished();
    });
    const auto farFirst = [](const auto& a,const auto& b) { return a.depth>b.depth; };
    std::vector<const ScenePoint*> skippedSprites;
    // Only reject definite misses in parallel. The caller still draws every
    // candidate in document order, including depth ties and transparent holes.
    if (narrow && camera.models && scene.points.size()>=8192 &&
        camera.models->spriteCount()>=2048 && rasterPool().maxThreadCount()>1) {
        const auto count = scene.points.size();
        const int bands = int(std::min<qsizetype>(rasterPool().maxThreadCount(),count/2048));
        rejected.resize(count);
        QtConcurrent::blockingMap(&rasterPool(),bandIndices.begin(),bandIndices.begin()+bands,[&](int band) {
            ModelPickRay ray(camera.eye,sampleRay,camera.modelSeconds);
            const auto start = qint64(count)*band/bands, end = qint64(count)*(band+1)/bands;
            for (auto i=start; i<end; ++i) {
                const auto& point = scene.points.at(i);
                if (const auto* sprite = camera.models->sprite(point.entity)) {
                    rejected[i] = !spriteBounds(*sprite,view(point.position)).intersects(QRectF(0,0,1,1));
                } else if (const auto* model = camera.models->get(point.entity); model && inModelRange(point)) {
                    // A distant model draws as a marker and needs the normal marker test.
                    rejected[i] = !ray.intersects(*model,sampleEnd);
                }
            }
        });
    }
    auto collectPointLayers = [&](QList<Translucent>& layers,bool projectSprites,bool parallelLayers) {
        const auto beforePoints = trace ? phases.nsecsElapsed() : 0;
        // Only asset and rate are shared. Each instance keeps its own
        // projected bounds (including scale) and blend mode.
        if (projectSprites && camera.models) {
            frames.assign(camera.models->spriteTimelines(),{});
            projectedSprites.reserve(camera.models->spriteCount());
            layers.reserve(layers.size()+camera.models->spriteCount());
        }
        auto skip = [&](const ScenePoint& point) {
            if (parallelLayers) skippedSprites.push_back(&point);
            else markSubmitted(point);
        };
        for (const auto& point : scene.points) {
            if (!missedMarkers.empty() && missedMarkers[&point-scene.points.constData()]) continue;
            if (!rejected.empty() && rejected[&point-scene.points.constData()]) continue;
            if (!parallelLayers && onGpu(point)) continue;
            const int alpha = opacity(point);
            const auto* sprite = camera.models && (projectSprites || narrow || alpha == 255)
                ? camera.models->sprite(point.entity) : nullptr;
            if (!alpha) {
                if (projectSprites && sprite) skip(point);
                continue;
            }
            if (alpha < 255 || sprite) {
                const auto p = view(point.position);
                if (narrow && rejected.empty() && sprite &&
                    !spriteBounds(*sprite,p).intersects(QRectF(0,0,1,1))) continue;
                Translucent layer{nullptr,&point,p.z(),alpha};
                if (projectSprites && sprite) {
                    auto& frame = frames[sprite->timeline];
                    if (!frame.source) {
                        frame = {sprite,sprite->frameAt(camera.spriteSeconds)};
                        if (parallelActors && parallelLayers) gpu->prepareSprite(*sprite,frame.index);
                    }
                    const auto bounds = spriteBounds(*sprite,p,frame.index);
                    if (!bounds.intersects(QRectF(QPointF(),size))) {
                        skip(point);
                        continue;
                    }
                    layer.projectedSprite = int(projectedSprites.size());
                    projectedSprites.push_back({bounds,sprite->timeline,
                                                sprite->asset->format==1 || point.renderMode==5});
                }
                layers.append(layer);
            } else if (!parallelLayers)
                drawPoint(point, alpha);
        }
        // For a placement pixel the opaque pass owns equal-depth ties.
        // Preserve source order within the remaining tools regardless of yaw.
        if (hit && resolvePlanes) return;
        const auto beforeSort = trace ? phases.nsecsElapsed() : 0;
        auto first = layers.begin(), end = layers.end();
        if (parallelLayers && std::is_sorted(first,end,[](const auto& a,const auto& b) { return a.depth < b.depth; })) {
            // Already ordered near to far. Reverse the layer order, then
            // restore the source order of every equal-depth blend group.
            std::reverse(first,end);
            for (auto it=first; it!=end;) {
                const auto start = it++;
                while (it!=end && it->depth == start->depth) ++it;
                std::reverse(start,it);
            }
        } else std::stable_sort(first,end,farFirst);
        if (trace) {
            sortNs += phases.nsecsElapsed()-beforeSort;
            if (parallelLayers)
                qInfo("sprite_layers count=%lld project_us=%lld sort_us=%lld",
                      qlonglong(layers.size()),(beforeSort-beforePoints)/1000,sortNs/1000);
        }
    };
    // With live terrain the opaque pass and projection only read the same
    // point array. Use a separate list while the main thread visits brushes.
    const bool earlyProjection = parallelActors && camera.models->spriteCount()>=2048 &&
                                 rasterPool().maxThreadCount()>=3;
    QList<Translucent> pointLayers;
    bool staged = false;
    QFuture<void> projection;
    if (earlyProjection) projection = QtConcurrent::run(&rasterPool(),[&] {
        collectPointLayers(pointLayers,true,true);
        // A complete resident list can be copied in runs between tool faces.
        // A cache miss or a translucent non-sprite needs the normal mixed path.
        if (pointLayers.size()<2048 || pointLayers.size()>65536) return;
        for (const auto& layer : std::as_const(pointLayers)) {
            if (layer.projectedSprite<0) return;
            const auto& [bounds,timeline,additive] = projectedSprites[layer.projectedSprite];
            const auto& [sprite,index] = frames[timeline];
            const auto& point = *layer.point;
            if (!gpu->stageSprite(*sprite,index,bounds,layer.depth,layer.alpha,
                                  additive,
                                  highlightSelection && point.entity==entity)) return;
        }
        gpu->batchStagedSprites();
        staged = true;
    });
    const auto joinProjection = qScopeGuard([&] {
        if (projection.isStarted()) projection.waitForFinished();
    });
#ifdef GAMS_QA_TRACE
    std::optional<QaSpan> collect;
    if (gpu && QaPaint::current) collect.emplace(&QaPaint::geometryMs,"brush_geometry");
#endif
    const bool denseMap = worldSpace && vulkan && camera.largeCache && camera.cacheDenseWorld &&
        !gpu->bspMarkers() && !selectedFaces && !camera.surfacePreview && !hit && !samplePoint &&
        brush < 0 && selection.isEmpty() && (style==RenderStyle::Textured || style==RenderStyle::Shaded);
    if (pass == WalkGpu::BrushPass::Reuse) {
        if (const auto changed = gpu->changedWorldBrushes(); !changed.empty()) {
            worldSpace = true;
            for (const auto& solid : changed) drawBrush(solid,255);
            worldSpace = false;
        }
        for (auto i : gpu->compositedBrushes()) submitBrush(scene.brushes[i]);
    } else if (worldSpace && (residentLighting || ((denseMap || densePaint || (rangeSelection && !selectedFaces && selection.size()>=2048)) && !gpuWire && !camera.lighting &&
               (style==RenderStyle::Shaded || style==RenderStyle::Textured ||
                style==RenderStyle::Flat || smoothing || grid) &&
               !hiddenGroups && (densePaint || !camera.dynamicSky) &&
               !camera.previewBrush && gpu->compositedBrushes().isEmpty() &&
               std::none_of(scene.brushes.cbegin(),scene.brushes.cend(),
                            [](const SceneBrush& solid) { return solid.renderMode!=0; })))) {
        // A static, opaque Vulkan upload needs no per-face screen clipping,
        // selection lookup or transparency pass. Keep the resolved coplanar
        // polygons and the same faceSpan layout and highlight ranges.
        QString material;
        const QImage* imageData=nullptr;
        auto& vertices=batch.scratch;
        const bool useTexture = residentLighting || style==RenderStyle::Textured || style==RenderStyle::Shaded;
        const auto& uploadWorld = densePaint ? std::as_const(paintWorld) : scene;
        const auto& uploadTextures = densePaint ? std::as_const(paintTextures) : textures;
        const bool packed = denseMap && !densePaint && gpu->packLargeOpaqueWorld(stop);
        if (stop.stop_requested()) return {};
        if (!packed) for (const auto& solid : uploadWorld.brushes) {
            if (stop.stop_requested()) return {};
            const auto base = style==RenderStyle::Flat
                ? QColor::fromHsv(int((201u+43u*solid.entity+137u*solid.index)%360u),177,215).rgb()
                : qRgb(151,171,179);
            const float uvScale = grid ? 16.f/solid.lightmapStep : 1.f;
            int index=0;
            for (const auto& face : solid.faces) {
                const FaceKey key{solid.entity,solid.index,index++};
                if (face.vertices.size()<3) continue;
                if (useTexture && (material.isNull() || material!=face.texture)) {
                    material=face.texture;
                    auto it=uploadTextures.constFind(material.toUpper());
                    imageData=it==uploadTextures.cend() ? nullptr : &it.value();
                }
                int axis=0;
                for (int j=1;j<3;++j)
                    if (std::abs(face.inward[j])>std::abs(face.inward[axis])) axis=j;
                vertices.resizeForOverwrite(face.vertices.size());
                auto* dest=vertices.data();
                for (const auto p : face.vertices)
                    *dest++={p,{(QVector3D::dotProduct(p,face.u)+face.shift.x())*uvScale,
                                (QVector3D::dotProduct(p,face.v)+face.shift.y())*uvScale},
                               {p[(axis+1)%3],p[(axis+2)%3]}};
                const float light=smoothing ? 1.f : .65f+.32f*QVector3D::dotProduct(-face.inward,QVector3D(-.3f,-.4f,.86f));
                const auto color = smoothing ?
                    QColor::fromHsv(int((43u+137u*camera.smoothingGroups->group(key))%360u),170,230).rgb() : base;
                const bool sky=residentLighting && nativeSky && face.texture.compare("SKY",Qt::CaseInsensitive)==0;
                gpu->faceSpan({vertices.constData(),size_t(vertices.size())},key,imageData,
                              color,light,nullptr,SelectionTint::None,sky);
            }
        }
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE")) qInfo("static opaque upload");
    } else if (narrow && pickIndex && pickIndex->canSample(scene.brushes)) {
        std::vector<int> candidates;
        pickIndex->query(camera.eye,sampleRay,sampleEnd,candidates);
        for (int i : candidates) submitBrush(scene.brushes.at(i));
    } else if (!groups.empty()) {
        gpu->beginIndexedStream();
        auto visible=[&](const WalkGpu::StreamGroup& group) {
            const auto center=(group.low+group.high)*.5f-camera.eye;
            const auto half=(group.high-group.low)*.5f+QVector3D(.25f,.25f,.25f);
            return !outsideView(center,half) &&
                   (!streamMask || !streamMask->hiddenBrush(center,half,r,up,f));
        };
        qsizetype leaf=0;
        for (const auto& parent : gpu->streamBlocks()) {
            if (stop.stop_requested()) return {};
            if (!visible(parent)) {
                leaf=parent.end;
                continue;
            }
            for (;leaf<parent.end;++leaf) {
                if (stop.stop_requested()) return {};
                if (!visible(groups[leaf])) continue;
                gpu->noteStreamGroup(leaf);
                const auto first=leaf ? groups[leaf-1].end : 0;
                const auto end=groups[leaf].end;
                // Refine a surviving leaf only once a large opaque face
                // has established coverage. Preserve order across the wall.
                for (auto i=first;i<end;) {
                    const auto next=std::min(i+8,end);
                    if (streamMask) {
                        const auto& b=scene.brushes.at(i);
                        ViewBounds box{b.low,b.high};
                        for (auto j=i+1;j<next;++j) {
                            const auto& other=scene.brushes.at(j);
                            box.include({other.low,other.high});
                        }
                        if (!visible({box.lo,box.hi,next})) {
                            i=next;
                            continue;
                        }
                    }
                    for (;i<next;++i) submitBrush(scene.brushes.at(i));
                }
            }
        }
    } else if (!parallelWalk() && !streamSelection()) {
        for (const auto& solid : scene.brushes) {
            if (stop.stop_requested()) return {};
            submitBrush(solid);
        }
    }
#ifdef GAMS_QA_TRACE
    collect.reset();
#endif
    if (camera.previewBrush) {
        worldSpace = vulkan && pass!=WalkGpu::BrushPass::Stream;
        drawBrush(*camera.previewBrush,255);
        worldSpace = false;
    }
    if (lanes==1) flushLitFaces(batch);
    if (coverage && !previewLighting) gpu->preloadLightmaps(*camera.lighting);
    // Keep CPU-only layers in their original order when they need to mix with tools.
    const bool brushLayers = !deferredBrushes.isEmpty() || !softwareBrushes.isEmpty();
    const bool blendMarkers = vulkan && !camera.gridStep && !camera.uvGrid && !gpu->bspMarkers() &&
        !scene.points.isEmpty() && (gpuFaces || (camera.largeCache && !camera.pointIds) || (toolTransparency && brushLayers));
    // Without tool transparency only a pure point overlay can be submitted here.
    // Ordinary translucent brushes need their own CPU ordering and material path.
    gpuBlend = vulkan && ((toolTransparency && brushLayers) ||
        (blendMarkers && !brushLayers && transparent.isEmpty())) &&
        !camera.lighting && (gpuFaces || (!camera.surfacePreview && (!selectedFaces || selectedFaces->isEmpty()))) &&
        (!camera.dynamicSky || nativeSky) &&
        std::none_of(softwareBrushes.cbegin(), softwareBrushes.cend(),
                     [&](const auto* solid) { return opacity(*solid) == 255; });
    if (trace) brushesNs = phases.nsecsElapsed();
    const bool bspMarkers = gpu && gpu->bspMarkers();
    const bool fastMarkers = vulkan && camera.largeCache && !gpuBlend && !bspMarkers;
    // A sprite can carry its own per-pixel ID. Keep nearer tool faces on
    // Vulkan even when the editor needs picking or depth for target links.
    const bool projectSprites = gpuBlend && (blendMarkers || (brushLayers && !bspMarkers));
    const bool parallelLayers = projectSprites && camera.batchTextures && camera.models && camera.models->spriteCount() >= 2048 &&
        rasterPool().maxThreadCount() > 1;
    // A change of compositing path must still join the speculative worker
    // before reusing the projection cache or touching any sprite slots.
    if (earlyProjection && !parallelLayers) {
        projection.waitForFinished();
        projectedSprites.clear();
        frames.clear();
    }
    auto collectBrushLayers = [&] {
        worldSpace = false;
        deferredOnly = true;
        for (const auto* solid : deferredBrushes) drawBrush(*solid, 255);
        deferredOnly = false;
        for (const auto* solid : softwareBrushes) drawBrush(*solid, opacity(*solid));
        if (toolTransparency && transparent.size()>1 && selectionDelta.isNull() &&
            !camera.surfacePreview && !selectedFaces && !camera.lighting) {
            ToolPlaneCoverage planes;
            for (auto& item : transparent) {
                if (item.faceIndex < 0) continue;
                item.pieces = planes.clip(*item.brush,item.brush->faces[item.faceIndex],
                                          camera.masked,textures,visiblePieces);
            }
        }
    };
    if (parallelLayers) {
        collectBrushLayers();
        if (earlyProjection) {
            std::stable_sort(transparent.begin(),transparent.end(),farFirst);
        } else {
            projection = QtConcurrent::run(&rasterPool(),[&] {
                collectPointLayers(transparent,true,true);
            });
        }
    }
    const auto firstActor = parallelActors ? actors.result() : 0;
    if (firstActor<scene.points.size() && gpu && (camera.models || gpuBlend || bspMarkers || fastMarkers))
        submitActors(firstActor,gpuBlend,projectSprites,bspMarkers,fastMarkers,false);
    if (trace) actorsNs = phases.nsecsElapsed()-brushesNs;
    auto collectLayers = [&] {
        if (parallelLayers) {
            projection.waitForFinished();
            if (staged) {
                // Both lists are far-first. Emit the original brush before
                // sprites at exactly the same depth, keeping each quad's bounds.
                auto it = pointLayers.cbegin();
                auto emitUntil = [&](auto end) {
                    if (end==it) return;
                    gpu->submitStagedSprites(it-pointLayers.cbegin(),end-it);
                    for (;it!=end;++it) markSubmitted(*it->point);
                };
                for (const auto& brushLayer : std::as_const(transparent)) {
                    emitUntil(std::lower_bound(it,pointLayers.cend(),brushLayer,farFirst));
                    drawLayer(brushLayer);
                }
                emitUntil(pointLayers.cend());
                transparent.clear();
            } else if (earlyProjection) {
                // Preserve ties by merging the original tool faces first.
                if (transparent.isEmpty()) transparent.swap(pointLayers);
                else {
                    const auto n = transparent.size();
                    transparent.append(std::move(pointLayers));
                    std::inplace_merge(transparent.begin(),transparent.begin()+n,transparent.end(),farFirst);
                }
            }
            for (const auto* point : skippedSprites) markSubmitted(*point);
            if (trace) sortNs = 0; // Included in the overlapping work.
        } else {
            collectBrushLayers();
            collectPointLayers(transparent,projectSprites,false);
        }
    };
    if (gpuBlend) {
        // Preserve back-to-front order. A plain translucent marker uses the same
        // previous-color blend as tool faces. Stop at the first CPU-only layer.
        collectLayers();
        qsizetype count = 0;
        for (const auto& item : std::as_const(transparent)) {
            if (item.point) {
                const auto& point = *item.point;
                if (!blendMarkers && item.projectedSprite < 0) break;
                const bool selected = highlightSelection && (point.entity == entity ||
                    (!selection.isEmpty() && selection.contains({point.entity,-1})));
                if (item.projectedSprite >= 0) {
                    const auto& [bounds,timeline,additive] = projectedSprites[item.projectedSprite];
                    const auto& [sprite,index] = frames[timeline];
                    const auto start = trace ? phases.nsecsElapsed() : 0;
                    const bool queued = gpu->spriteOverlay(*sprite,index,bounds,item.depth,
                                                          item.alpha,additive,
                                                          camera.batchTextures,selected,
                                                          camera.pointIds ? quint32(point.entity)+1 : 0,
                                                          projectedSprites.size()>=2048);
                    if (trace) spriteNs += phases.nsecsElapsed()-start;
                    if (!queued) break;
                } else {
                    if (camera.models && camera.models->get(point.entity)) break;
                    drawPoint(point,item.alpha);
                }
                markSubmitted(point);
            } else drawLayer(item);
            ++count;
        }
        transparent.remove(0, count);
        deferredBrushes.clear();
        softwareBrushes.clear();
    }
    auto* ink = densePaint ? &gpu->paintGuides() : nullptr;
    bool overflowGuides = false;
    const bool reuseInk = ink && ink->source.isSharedWith(scene.brushes) &&
        ink->size==size && ink->eye==camera.eye && ink->yaw==camera.yaw && ink->pitch==camera.pitch &&
        ink->focal==camera.focalRatio && ink->farClip==camera.farClip;
    if (ink) {
        std::vector<WalkGpu::PaintDot> dots;
        if (!reuseInk) {
            worldSpace = false;
            drawingGuides = true;
            const auto n = scene.brushes.size();
            const int workers = int(std::clamp<qsizetype>(n/256,1,rasterPool().maxThreadCount()));
            std::vector<FaceGuides> parts(workers);
            // Bound staging for stacks of overlapping close-up brushes. A
            // full worker slice switches to the exact CPU depth test below.
            const size_t limit = (64u<<20)/sizeof(WalkGpu::PaintDot)/workers;
            QtConcurrent::blockingMap(&rasterPool(),bandIndices.begin(),bandIndices.begin()+workers,[&](int i) {
                WalkQueue queue;
                parts[i].gpuArea = QRect(QPoint(),size);
                for (qsizetype j=n*i/workers;j<n*(i+1)/workers && parts[i].dots.size()<limit;++j)
                    processBrush(queue,scene.brushes.at(j),255,-1,nullptr,nullptr,nullptr,&parts[i]);
            });
            drawingGuides = false;
            // Preserve the original order at intersecting strokes. Only
            // candidates are cached; depth is tested again on every draw.
            size_t count = 0;
            for (const auto& part : parts) {
                count += part.dots.size();
                overflowGuides |= part.dots.size()>=limit;
            }
            if (overflowGuides) *ink = {};
            else {
                dots.reserve(count);
                for (const auto& part : parts) dots.insert(dots.end(),part.dots.begin(),part.dots.end());
                *ink = {scene.brushes,paintWorld.brushes,paintTextures,camera.eye,camera.yaw,camera.pitch,
                        camera.focalRatio,camera.farClip,size,int(count)};
            }
        }
        gpu->stagePaintDots(std::move(dots));
    }
    const bool noOverlays = !overflowGuides && !drawLinks && guideFaces.empty() && deferredBrushes.isEmpty() &&
                            softwareBrushes.isEmpty() && transparent.isEmpty();
    const bool complete = vulkan && noOverlays && std::all_of(scene.points.cbegin(), scene.points.cend(),
        [&](const ScenePoint& point) {
            if (onGpu(point) || !opacity(point)) return true;
            // Model geometry and sprite bounds can extend well beyond a clipped origin.
            if (camera.models && (camera.models->sprite(point.entity) || camera.models->get(point.entity))) return false;
            return markerClipped(point, view(point.position).z());
        });
    if (vulkan) {
        // Resolve overwrites the whole plane. Keep just the current frame's size,
        // and release it when switching back to GPU-only drawing.
        const qsizetype count = complete && !gpu->requiresOverlayDepth() ? 0 : qsizetype(size.width()) * size.height();
        if (depth.size() != count) depth = QList<float>(count, Qt::Uninitialized);
    }
    // A stationary editor selection needs tinted vertices only until deselection.
    // Don't retain a scene for drags, previews, face edits or lighting passes.
    const bool stationarySelection = camera.cacheStaticBrushes && highlightSelection && !selection.isEmpty() &&
        selectionDelta.isNull() && !selectedFaces && !camera.surfacePreview && !camera.lighting;
    if (rangeSelection && pass != WalkGpu::BrushPass::Stream)
        gpu->stationaryHighlight(selection,entity,brush);
    const auto beforeResolve = trace ? phases.nsecsElapsed() : 0;
    if (trace) layersNs = beforeResolve-brushesNs-actorsNs-sortNs;
    if (gpu && !gpu->resolve(image, depth, camera.pointIds, stationarySelection ? &scene : nullptr)) return {};
    if (trace) resolveNs = phases.nsecsElapsed()-beforeResolve;
    if (complete) return image;
    gpu = nullptr; // Transparent surfaces share depth with models and sprites.
    if (overflowGuides) {
        drawingGuides = true;
        for (const auto& solid : scene.brushes) drawBrush(solid,255);
        return image;
    }
    if (!guideFaces.empty()) {
        drawingGuides = true;
        // For dense marquees, skip a guide only if every pixel of every
        // touched tile is closer than its nearest vertex. Holes keep the
        // tile open. Small selections go straight to the per-dot test.
        constexpr int tile = 16;
        const int columns = (size.width()+tile-1)/tile;
        std::vector<float> farthest;
        if (guideFaces.size() >= 256) {
            farthest.assign(columns*((size.height()+tile-1)/tile),std::numeric_limits<float>::infinity());
            for (int y=0; y<size.height(); ++y) {
                const auto* row = depth.constData()+y*size.width();
                auto* cells = farthest.data()+(y/tile)*columns;
                for (int x=0; x<size.width(); x+=tile) {
                    float& value = cells[x/tile];
                    const int end = std::min(x+tile,size.width());
                    for (int i=x; i<end; ++i) value = std::min(value,row[i]);
                }
            }
        }
        auto hidden = [&](const GuideFace& face) {
            if (farthest.empty() || face.nearZ<=1) return false;
            const auto& b = face.bounds;
            const float limit = 1.001f/face.nearZ;
            for (int y=b.top()/tile; y<=b.bottom()/tile; ++y)
                for (int x=b.left()/tile; x<=b.right()/tile; ++x)
                    if (farthest[y*columns+x]<=limit) return false;
            return true;
        };
        const auto n = guideFaces.size();
        if (style==RenderStyle::Flat && n>=1024 && rasterPool().maxThreadCount()>1) {
            // Resolve against immutable GPU depth in parallel. Replay visible
            // pixels in face order so overlapping arrows keep the same color.
            const auto workers = int(std::min<size_t>(n/512,rasterPool().maxThreadCount()));
            std::vector<FaceGuides> parts(workers);
            QtConcurrent::blockingMap(&rasterPool(),bandIndices.begin(),bandIndices.begin()+workers,[&](int i) {
                WalkQueue queue;
                for (size_t j=n*i/workers;j<n*(i+1)/workers;++j) {
                    const auto& face = guideFaces[j];
                    if (!hidden(face)) processBrush(queue,*face.solid,255,face.index,nullptr,nullptr,nullptr,&parts[i]);
                }
            });
            auto* bits = reinterpret_cast<QRgb*>(image.bits());
            for (const auto& part : parts)
                for (const auto& [index,color] : part.visiblePixels) bits[index] = color;
        } else {
            for (const auto& face : guideFaces)
                if (!hidden(face)) drawBrush(*face.solid,255,face.index);
        }
        drawingGuides = false;
    }
    if (!gpuBlend) collectLayers();
    // Keep blending and depth order within each row, including across sprites.
    // Schedule a run of faces once instead of waking workers for each triangle.
    queueTriangles = transparent.size() >= 16 && !hit && !selectedFaces && !wire.isActive() &&
                     image.sizeInBytes() >= 256 * 1024;
    for (const auto& item : transparent) {
        if (item.brush) {
            drawLayer(item);
            if (queuedLightmaps.size() >= 128) flushTriangles();
        } else {
            drawPoint(*item.point, item.alpha, camera.models ? camera.models->sprite(item.point->entity) : nullptr);
        }
    }
    flushTriangles();
    if (wire.isActive())
        wire.end();
    if (drawLinks) {
        if (!wireLinkDepth.isEmpty())
            for (qsizetype i = 0; i < depth.size(); ++i) depth[i] = std::max(depth[i], wireLinkDepth[i]);
        paintLinks(depth);
    }
    return image;
}

bool supportsGpuWire(const BrushScene& scene, const EditorCamera& camera, QVector3D delta, const QList<FaceKey>*) {
    return delta.isNull() && !camera.lighting &&
           (!scene.brushes.isEmpty() || !scene.points.isEmpty());
}
QImage renderMapGpu(WalkGpu& gpu, const BrushScene& scene, const EditorCamera& camera, QSize size,
                        const QHash<QString, QImage>& textures, int entity, int brush, const BrushKeys& selection,
                        QVector3D delta, RenderStyle style, bool highlight, int hiddenGroups, const QList<FaceKey>* faces, bool faceMask) {
    if (style == RenderStyle::Wireframe) {
        // Live geometry previews still need the modified mesh and software IDs.
        if (!gpu.isVulkan() || !supportsGpuWire(scene,camera,delta,faces)) return {};
        auto wireCamera = camera;
        wireCamera.pointIds = nullptr;
        wireCamera.cacheStaticBrushes = true;
        wireCamera.dynamicSky = wireCamera.transparentToolTextures = wireCamera.uvGrid = false;
        wireCamera.gridStep = 0;
        // UVs and material names don't move edges. Only a change in tool
        // visibility needs a different mesh key. Keep the source immutable.
        auto wireScene = scene;
        if (hiddenGroups && camera.surfacePreview) {
            const auto& preview = *camera.surfacePreview;
            for (qsizetype i=0;i<scene.brushes.size();++i) {
                const auto& b = scene.brushes[i];
                auto update = [&](int f, const QString& name) {
                    if (f>=b.faces.size()) return;
                    if (hiddenMapTexture(hiddenGroups,b.faces[f].texture.toUpper()) !=
                        hiddenMapTexture(hiddenGroups,name.toUpper()))
                        wireScene.brushes[i].faces[f].texture = name;
                };
                const FaceKey start{b.entity,b.index,0};
                auto it = preview.overrides.lower_bound(start);
                for (;it!=preview.overrides.end() && it->first[0]==b.entity && it->first[1]==b.index;++it)
                    update(it->first[2],it->second.texture);
                auto key = std::lower_bound(preview.selection.cbegin(),preview.selection.cend(),start);
                for (;key!=preview.selection.cend() && (*key)[0]==b.entity && (*key)[1]==b.index;++key)
                    update((*key)[2],preview.texture);
            }
        }
        return rasterizeMap(wireScene,wireCamera,size,textures,entity,brush,hiddenGroups,selection,{},style,
                            highlight,faces,faceMask,{},nullptr,&gpu);
    }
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

int pickMapPoint(const BrushScene& scene, EditorCamera camera, QSize viewport, QPoint pixel,
                 const QHash<QString, QImage>& textures, int hiddenGroups, RenderStyle style,
                 const BrushKeys& moved, QVector3D offset, const BrushPickIndex* index) {
    QImage id;
    camera.pointIds = &id;
    if (!QRect(QPoint(), viewport).contains(pixel)) return -1;
    rasterizeMap(scene, camera, viewport, textures, -1, -1, hiddenGroups, moved, offset, style, false,
                 nullptr, false, pixel, nullptr, nullptr, {}, true, index);
    return id.isNull() ? -1 : int(id.pixel(0, 0)) - 1;
}

std::optional<MapSurfaceHit> pickMapSurface(const BrushScene& scene, EditorCamera camera, QSize viewport,
                                        QPoint pixel, const QHash<QString, QImage>& textures,
                                        int hiddenGroups, RenderStyle style, const BrushPickIndex* index) {
    if (!QRect(QPoint(), viewport).contains(pixel)) return {};
    camera.pointIds = nullptr;
    MapSurfaceHit hit;
    rasterizeMap(scene, camera, viewport, textures, -1, -1, hiddenGroups, {}, {},
                 style == RenderStyle::Wireframe ? RenderStyle::Textured : style,
                 false, nullptr, false, pixel, &hit, nullptr, {}, false, index);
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
