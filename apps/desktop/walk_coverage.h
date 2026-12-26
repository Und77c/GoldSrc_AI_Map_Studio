#pragma once
#include "walk_gpu.h"
#include "walk_lighting.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
#include <vector>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace gams {
// Only opaque, depth-writing Vulkan faces can contribute to this screen mask.
// Each cell stores the depth bin of an upper bound for *all* its samples.
// Scan down screen columns. Tall walls then need fewer span calculations.
// Mask x is screen y, and mask y is screen x, including for brush queries.
class WalkCoverage {
  public:
    struct Bounds {
        int left{}, top{}, right{}, bottom{};
        float nearest{};
        bool rejected{};
        int openCell{-1};
    };
    WalkCoverage(QSize size, float lens, qsizetype brushes, bool preview = false) { reset(size,lens,brushes,preview); }
    void reset(QSize size, float lens, qsizetype brushes, bool preview = false) {
        // Limit mask work in sparse scenes. A coarser cell must still be
        // covered at every pixel before it can reject a face.
        const int span = std::max(size.width(),size.height());
        const int budget = preview ? 1280 : std::clamp(int(std::sqrt(double(brushes))*8),640,1280);
        step = std::max(1,(span+budget-1)/budget);
        width = (size.height()+step-1)/step;
        height = (size.width()+step-1)/step;
        center = {size.height()*.5,size.width()*.5};
        focal = lens;
        depth.assign(size_t(width)*height,packed(std::numeric_limits<float>::infinity()));
    }

    bool hiddenBrush(QVector3D offset, QVector3D half, QVector3D right, QVector3D up, QVector3D forward) const {
        // Enclose all eight corners in a view-aligned box. Use the nearer
        // depth for extents pointing away from the optical axis and the
        // farther depth for extents pointing towards it.
        auto radius = [&](QVector3D axis) {
            return std::abs(axis.x())*half.x()+std::abs(axis.y())*half.y()+std::abs(axis.z())*half.z()+.01f;
        };
        const float z = QVector3D::dotProduct(offset,forward), dz = radius(forward);
        if (!(z-dz>1) || !std::isfinite(z+dz)) return false;
        const double large = focal/(z-dz), small = focal/(z+dz);
        auto lower = [&](double v,double c,int n) {
            return int(std::clamp((c + v*(v<0 ? large : small)-1)/step,0.,double(n)));
        };
        auto upper = [&](double v,double c,int n) {
            return int(std::clamp((c + v*(v>0 ? large : small)+1)/step+1,0.,double(n)));
        };
        const float x = -QVector3D::dotProduct(offset,up), dx = radius(up);
        const float y = QVector3D::dotProduct(offset,right), dy = radius(right);
        if (!std::isfinite(std::abs(x)+dx) || !std::isfinite(std::abs(y)+dy)) return false;
        return hidden({lower(x-dx,center.x(),width),lower(y-dy,center.y(),height),
                       upper(x+dx,center.x(),width),upper(y+dy,center.y(),height),z-dz});
    }

    // Start a worker with the current camera and its fresh depth mask.
    // Keep each worker's texture opacity cache independent.
    void resetFrom(const WalkCoverage& frame) {
        step = frame.step;
        width = frame.width;
        height = frame.height;
        center = frame.center;
        focal = frame.focal;
        depth = frame.depth;
    }

    // Each worker owns its writes. A cell is covered if any worker proved
    // full coverage. Merge only after the workers have stopped writing.
    void merge(const WalkCoverage& other, size_t part=0, size_t parts=1) {
        Q_ASSERT(width==other.width && height==other.height && step==other.step);
        Q_ASSERT(part<parts);
        size_t i = depth.size()*part/parts;
        const size_t end = depth.size()*(part+1)/parts;
#if defined(__SSE2__) || defined(_M_X64)
        for (; i+8<=end; i+=8) {
            auto* p = reinterpret_cast<__m128i*>(depth.data()+i);
            const auto v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(other.depth.data()+i));
            _mm_storeu_si128(p,_mm_min_epi16(_mm_loadu_si128(p),v));
        }
#endif
        for (; i<end; ++i) depth[i] = std::min(depth[i],other.depth[i]);
    }

    Bounds add(std::span<const WalkViewVertex> poly, const QImage* texture,
               bool masked, float farClip) {
        return project(poly,texture,masked,farClip,this);
    }

    bool hiddenFace(const Bounds& box, std::span<const WalkViewVertex> poly) const {
        if (box.nearest<=1.f) return false;
        // The first pass found a cell that could see this face. If it still
        // can after the other walls were added, no second projection is needed.
        if (box.openCell>=0 && depth[box.openCell]>=packed(box.nearest*.9999f-.01f)) return false;
        if (hidden(box)) return true;
        if (box.right-box.left<2 || box.bottom-box.top<2 || poly.size()>edgeLimit) return false;
        return project(poly,nullptr,false,0,nullptr).rejected;
    }

  private:
    static constexpr size_t edgeLimit = 16;
    Bounds project(std::span<const WalkViewVertex> poly, const QImage* texture,
                   bool masked, float farClip, WalkCoverage* write) const {
        // Polygons have already been clipped against the near and far planes.
        // Keep unusual projections, but never use them to hide other geometry.
        const Bounds uncertain{0,0,width,height,0};
        std::array<QPointF,edgeLimit> points;
        if (poly.size()<3) return uncertain;
        const int count = int(poly.size());
        double left = 1e6, right = -left, top = left, bottom = right;
        float nearZ = std::numeric_limits<float>::infinity(), farZ = 0;
        for (int i=0; i<count; ++i) {
            const auto p = poly[i].view;
            if (!(p.z()>=1.f) || !std::isfinite(p.z())) return uncertain;
            const double k = focal/p.z();
            const double x = center.x()-p.y()*k, y = center.y()+p.x()*k;
            if (!(std::abs(x)<1e6 && std::abs(y)<1e6)) return uncertain;
            if (poly.size()<=edgeLimit) points[i] = {x,y};
            left = std::min(left,x);
            right = std::max(right,x);
            top = std::min(top,y);
            bottom = std::max(bottom,y);
            nearZ = std::min(nearZ,p.z());
            farZ = std::max(farZ,p.z());
        }
        // Single-sample Vulkan evaluates at pixel centers. Expand the query
        // and inset the occluder by a further eighth pixel for rounding.
        constexpr double guard = .125;
        Bounds box{std::clamp(int(std::ceil(left-.5-guard))/step,0,width),
                   std::clamp(int(std::ceil(top-.5-guard))/step,0,height),
                   std::clamp((int(std::floor(right-.5+guard))+step)/step,0,width),
                   std::clamp((int(std::floor(bottom-.5+guard))+step)/step,0,height),nearZ};
        if (write && hidden(box)) {
            box.rejected = true;
            return box;
        }
        // Large caps can be rejected by their entire projected rectangle.
        // Never approximate their outline when writing depth.
        if (poly.size()>edgeLimit || box.right-box.left<2 || box.bottom-box.top<2 ||
            (farClip>0 && farZ>=farClip*.9999f) ||
            (write && masked && texture && !opaqueTexture(*texture,write->opaqueTextures))) return box;

        // Intersect the inward half-planes of the convex face. Shrinking
        // each by the cell radius tests all four corners, even on slopes.
        const auto cross = [](QPointF a,QPointF b) { return a.x()*b.y()-a.y()*b.x(); };
        const double winding = cross(points[1]-points[0],points[2]-points[0]);
        if (std::abs(winding)<.01) return box;
        const double sign = winding>0 ? 1 : -1;
        struct Edge { double slope, x, outside; };
        std::array<Edge,edgeLimit> lower,upper;
        int lows = 0, highs = 0;
        int first = box.top, last = box.bottom;
        for (int i=0; i<count; ++i) {
            const auto a = points[i], b = points[(i+1)%count];
            if (i && i+1<count && sign*cross(a-points[0],b-points[0])<=.01) return box;
            const auto d = (b-a)*sign;
            const double nx = -d.y(), ny = d.x();
            const double inset = (.5*(step-1)+guard)*(std::abs(nx)+std::abs(ny));
            const double limit = (nx*a.x()+ny*a.y()+inset)/step;
            if (nx>0) lower[lows++] = {-ny/nx,limit/nx,(limit-2*inset/step)/nx};
            else if (nx<0) upper[highs++] = {-ny/nx,limit/nx,(limit-2*inset/step)/nx};
            else if (ny>0) first = std::max(first,int(std::ceil(limit/ny-.5)));
            else if (ny<0) last = std::min(last,int(limit/ny+.5));
            else return box;
        }
        // A sloped face can be fully covered even when its bounding box
        // sticks out. Expand every edge for queries, inset it for writes.
        if (nearZ>1.f) {
            const auto limit = packed(nearZ*.9999f-.01f);
            for (int row=box.top; row<box.bottom; ++row) {
                double lo = box.left, hi = box.right;
                for (int i=0; i<lows; ++i) lo = std::max(lo,lower[i].outside+lower[i].slope*(row+.5));
                for (int i=0; i<highs; ++i) hi = std::min(hi,upper[i].outside+upper[i].slope*(row+.5));
                if (lo>hi) continue;
                const int col = firstOpen(depth.data()+row*width,int(std::ceil(lo-.5)),int(hi+.5),limit);
                if (col>=0) {
                    box.openCell = row*width+col;
                    break;
                }
            }
            if (box.openCell<0) {
                box.rejected = true;
                return box;
            }
        }
        if (!write) return box;
        // Vulkan interpolates 1/z linearly in screen space. Fit a line along
        // screen X, then lower it until it bounds every vertex from below.
        // Every triangle is a convex combination of its vertices, so this
        // also works for clipped walls and faces tilted in both directions.
        double slope = 0, base = 0;
        const double farInv = 1. / farZ;
        if (farZ>nearZ*1.02f && last-first>=4) {
            int a = 0, b = 0;
            for (int i=1; i<count; ++i) {
                if (points[i].y()<points[a].y()) a = i;
                if (points[i].y()>points[b].y()) b = i;
            }
            slope = (1./poly[b].view.z()-1./poly[a].view.z())/(bottom-top);
            base = std::numeric_limits<double>::infinity();
            for (int i=0; i<count; ++i)
                base = std::min(base,1./poly[i].view.z()-slope*points[i].y());
            // Use the farther edge of the entire cell, including the guard.
            base -= std::abs(slope)*(.5*(step-1)+guard)+1.e-5/nearZ;
            slope *= step;
        }
        const auto flatDepth = packed(farZ);
        for (int row=first; row<last; ++row) {
            double lo = box.left, hi = box.right;
            for (int i=0; i<lows; ++i) lo = std::max(lo,lower[i].x+lower[i].slope*(row+.5));
            for (int i=0; i<highs; ++i) hi = std::min(hi,upper[i].x+upper[i].slope*(row+.5));
            if (lo>=hi) continue;
            const double inv = base+slope*(row+.5);
            const auto farDepth = inv>farInv ? packed(float(1./inv)) : flatDepth;
            const int end = int(hi+.5);
            auto* line = write->depth.data()+row*width;
            const int begin = int(std::ceil(lo-.5));
            int col = begin;
#if defined(__SSE2__) || defined(_M_X64)
            const auto z = _mm_set1_epi16(farDepth);
            for (; col+8<=end; col+=8) {
                auto* p = reinterpret_cast<__m128i*>(line+col);
                _mm_storeu_si128(p,_mm_min_epi16(_mm_loadu_si128(p),z));
            }
            // Repeating min on the overlap is harmless. Stay inside the span.
            if (col<end && col!=begin) {
                auto* p = reinterpret_cast<__m128i*>(line+end-8);
                _mm_storeu_si128(p,_mm_min_epi16(_mm_loadu_si128(p),z));
                continue;
            }
#endif
            for (; col<end; ++col) line[col] = std::min(line[col],farDepth);
        }
        return box;
    }

    bool hidden(const Bounds& box) const {
        if (box.nearest<=1.f) return false;
        const auto limit = packed(box.nearest*.9999f-.01f);
        for (int y=box.top; y<box.bottom; ++y)
            if (firstOpen(depth.data()+y*width,box.left,box.right,limit)>=0) return false;
        return true;
    }

    static int firstOpen(const qint16* line,int x,int end,qint16 limit) {
#if defined(__SSE2__) || defined(_M_X64)
        const auto z = _mm_set1_epi16(limit);
        for (; x+8<=end; x+=8) {
            const auto d = _mm_loadu_si128(reinterpret_cast<const __m128i*>(line+x));
            const unsigned bits = _mm_movemask_epi8(_mm_cmpgt_epi16(z,d));
            if (bits!=0xffff) return x+std::countr_one(bits)/2;
        }
#endif
        for (; x<end; ++x)
            if (line[x]>=limit) return x;
        return -1;
    }

  public:
    static bool opaqueTexture(const QImage& image, QHash<qint64,bool>& cache) {
        if (!image.hasAlphaChannel()) return true;
        // A hidden face may never upload its texture. Keep this cache independent of GPU IDs.
        const auto it = cache.constFind(image.cacheKey());
        if (it != cache.cend()) return it.value();
        const auto rgba = image.format() == QImage::Format_ARGB32 && Q_BYTE_ORDER == Q_LITTLE_ENDIAN
            ? image : image.convertToFormat(QImage::Format_RGBA8888);
        bool opaque = !rgba.isNull();
        for (int y=0; y<rgba.height() && opaque; ++y) {
            const auto* row = rgba.constScanLine(y);
            for (int x=0; x<rgba.width(); ++x)
                if (row[4*x+3]!=255) { opaque = false; break; }
        }
        if (cache.size() >= 8192) cache.clear();
        cache.insert(image.cacheKey(),opaque);
        return opaque;
    }
  private:
    QHash<qint64,bool> opaqueTextures;
    int step, width, height;
    QPointF center;
    double focal;
    // Positive IEEE depths sort by their high bits. Equal bins are always
    // treated as visible, so quantization can only reduce rejection.
    static qint16 packed(float z) { return qint16(std::bit_cast<quint32>(z)>>16); }
    std::vector<qint16> depth;
};

// Per-renderer frame storage. Keep capacities between turns, but never
// carry a depth value, texture pointer or lightmap request into another frame.
struct WalkQueue {
    struct Timings {
        qint64 brush{}, transform{}, mask{}, enqueue{}, vertices{};
        void add(const Timings& t) {
            brush += t.brush;
            transform += t.transform;
            mask += t.mask;
            enqueue += t.enqueue;
            vertices += t.vertices;
        }
    } timings;
    QList<WalkViewVertex> scratch;
    struct Face {
        size_t first, count;
        FaceKey key;
        const QImage* texture;
        QRgb color;
        float shade;
        bool selected, sky;
        WalkCoverage::Bounds bounds;
    };
    std::optional<WalkCoverage> coverage;
    std::vector<Face> faces;
    std::vector<WalkViewVertex> vertices;
    std::vector<WalkLighting::SurfaceRequest> lightmaps;
    void clear() {
        scratch.clear();
        timings = {};
        faces.clear();
        vertices.clear();
        lightmaps.clear();
    }
};
struct WalkBatch : WalkQueue {
    std::vector<WalkQueue> workers;
    // Only indices survive the frame. An index may refer to a different
    // brush next time, so it is just a suggestion for the next traversal.
    std::vector<qsizetype> occluders;

    void rememberOccluders(const SceneBrush* first) {
        occluders.clear();
        size_t total = 0;
        for (const auto& q : workers) total += q.faces.size();
        if (total<1800) return;

        // Rank by projected area. Keep a bounded min-heap even when several
        // workers are close to their queue limits.
        using Candidate = std::pair<int,qsizetype>;
        std::array<Candidate,160> candidates;
        auto end = candidates.begin();
        for (const auto& q : workers) {
            for (size_t i=0; i<q.faces.size(); ++i) {
                const auto& box = q.faces[i].bounds;
                const int area = (box.right-box.left)*(box.bottom-box.top);
                if (area<512 || !q.lightmaps[i].brush) continue;
                const Candidate candidate{area,q.lightmaps[i].brush-first};
                if (end==candidates.end()) {
                    if (candidate<=candidates.front()) continue;
                    std::pop_heap(candidates.begin(),end,std::greater<>());
                    --end;
                }
                *end++ = candidate;
                std::push_heap(candidates.begin(),end,std::greater<>());
            }
        }
        for (auto it=candidates.begin(); it!=end; ++it) occluders.push_back(it->second);
        std::sort(occluders.begin(),occluders.end());
        occluders.erase(std::unique(occluders.begin(),occluders.end()),occluders.end());
    }
};
} // namespace gams
