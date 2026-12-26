#pragma once
#include <QMatrix4x4>
#include <QtConcurrentMap>
#include <QThreadPool>
#include <algorithm>
#include <array>
#include <vector>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace gams {
struct ViewBounds {
    QVector3D lo, hi;
    void include(const ViewBounds& b) {
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], b.lo[k]);
            hi[k] = std::max(hi[k], b.hi[k]);
        }
    }
    bool intersects(const ViewBounds& b) const {
        for (int k = 0; k < 3; ++k)
            if (lo[k] > b.hi[k] || hi[k] < b.lo[k]) return false;
        return true;
    }
    bool ray(QVector3D eye, QVector3D direction, float end) const {
        float start = 0;
        for (int k = 0; k < 3; ++k) {
            // Keep grazes at the rounded edges of reconstructed brush polygons.
            const float a = lo[k] - .25f - eye[k], b = hi[k] + .25f - eye[k];
            if (!direction[k]) {
                if (a > 0 || b < 0) return false;
            } else {
                const float u = a / direction[k], v = b / direction[k];
                start = std::max(start, std::min(u,v));
                end = std::min(end, std::max(u,v));
                if (start > end) return false;
            }
        }
        return true;
    }
};

class ViewFrustum {
    std::array<QVector4D,6> planes;
  public:
    // A parent fully inside a plane certifies all its children. Keep the
    // original scalar test below as an independent single-box reference.
    class Traversal {
        const std::array<QVector4D,6>& planes;
#if defined(_M_X64) || defined(__SSE2__)
        __m128 x,y,z,w;
#endif
      public:
        explicit Traversal(const ViewFrustum& view) : planes(view.planes) {
#if defined(_M_X64) || defined(__SSE2__)
            auto column=[&](int j) {
                return _mm_setr_ps(planes[0][j],planes[1][j],planes[2][j],planes[3][j]);
            };
            x=column(0); y=column(1); z=column(2); w=column(3);
#endif
        }
        // -1 rejects the box, zero accepts the entire subtree. Side planes
        // share one bit since they are evaluated together on SSE2.
        int classify(const ViewBounds& box,int pending) const {
            int next=0;
            int first=0;
#if defined(_M_X64) || defined(__SSE2__)
            first=4;
            if (pending&15) {
                const auto x0=_mm_mul_ps(x,_mm_set1_ps(box.lo.x())), x1=_mm_mul_ps(x,_mm_set1_ps(box.hi.x()));
                const auto y0=_mm_mul_ps(y,_mm_set1_ps(box.lo.y())), y1=_mm_mul_ps(y,_mm_set1_ps(box.hi.y()));
                const auto z0=_mm_mul_ps(z,_mm_set1_ps(box.lo.z())), z1=_mm_mul_ps(z,_mm_set1_ps(box.hi.z()));
                auto outside=[&](__m128 a,__m128 b,__m128 c) {
                    const auto d=_mm_add_ps(_mm_add_ps(_mm_add_ps(a,b),c),w);
                    return _mm_movemask_ps(_mm_cmplt_ps(d,_mm_set1_ps(-.25f)));
                };
                if (outside(_mm_max_ps(x0,x1),_mm_max_ps(y0,y1),_mm_max_ps(z0,z1))) return -1;
                next=outside(_mm_min_ps(x0,x1),_mm_min_ps(y0,y1),_mm_min_ps(z0,z1));
            }
#endif
            for (int i=first;i<6;++i) {
                if (!(pending&(1<<i))) continue;
                const auto& p=planes[i];
                auto distance=[&](const QVector3D& a,const QVector3D& b) {
                    return p.x()*(p.x()<0 ? a.x() : b.x()) + p.y()*(p.y()<0 ? a.y() : b.y()) +
                           p.z()*(p.z()<0 ? a.z() : b.z()) + p.w();
                };
                if (distance(box.lo,box.hi)<-.25f) return -1;
                if (distance(box.hi,box.lo)<-.25f) next|=1<<i;
            }
            return next;
        }
    };
    // Model instances each have a different matrix and only one box. Test
    // all four side planes together without materializing a frustum per draw.
    static bool intersectsModel(const QMatrix4x4& view,float lensX,float lensY,float farClip,const ViewBounds& b) {
#if defined(_M_X64) || defined(__SSE2__)
        const auto lens = _mm_setr_ps(lensX,-lensX,lensY,-lensY);
        const auto* m = view.constData();
        auto sides = [&](int i) {
            const auto col = _mm_loadu_ps(m+4*i);
            const auto xy = _mm_shuffle_ps(col,col,_MM_SHUFFLE(1,1,0,0));
            return _mm_add_ps(_mm_set1_ps(m[4*i+2]),_mm_mul_ps(xy,lens));
        };
        auto support = [&](int i) {
            const auto p = sides(i);
            return _mm_max_ps(_mm_mul_ps(p,_mm_set1_ps(b.lo[i])),_mm_mul_ps(p,_mm_set1_ps(b.hi[i])));
        };
        const auto distance = _mm_add_ps(_mm_add_ps(_mm_add_ps(support(0),support(1)),support(2)),sides(3));
        if (_mm_movemask_ps(_mm_cmplt_ps(distance,_mm_set1_ps(-.25f)))) return false;
        auto depth = [&](int i,bool opposite) {
            const auto z = opposite ? -m[i*4+2] : m[i*4+2];
            return z*(z<0 ? b.lo[i] : b.hi[i]);
        };
        if (depth(0,false)+depth(1,false)+depth(2,false)+(m[14]-1.f)<-.25f) return false;
        return farClip<=0 || !(depth(0,true)+depth(1,true)+depth(2,true)+(farClip-m[14])<-.25f);
#else
        return ViewFrustum(view,lensX,lensY,farClip)(b);
#endif
    }
    // brush_vulkan.vert emits (lensX*x, lensY*y, 1, z). Depth is reversed.
    ViewFrustum(const QMatrix4x4& view, float lensX, float lensY, float farClip) {
        const auto z = view.row(2), x = view.row(0)*lensX, y = view.row(1)*lensY;
        planes = {z+x, z-x, z+y, z-y, z-QVector4D(0,0,0,1),
                  farClip > 0 ? QVector4D(0,0,0,farClip)-z : QVector4D{}};
    }
    bool operator()(const ViewBounds& b) const {
        for (const auto& p : planes) {
            const QVector3D extreme(p.x() < 0 ? b.lo.x() : b.hi.x(), p.y() < 0 ? b.lo.y() : b.hi.y(),
                                    p.z() < 0 ? b.lo.z() : b.hi.z());
            if (p.x()*extreme.x()+p.y()*extreme.y()+p.z()*extreme.z()+p.w() < -.25f)
                return false;
        }
        return true;
    }
};

// Stable input indices let callers retain draw order and equal-distance picking ties.
class ViewBvh {
    struct Node {
        ViewBounds bounds;
        int parent, left = -1, right = -1, item = -1;
    };
    std::vector<Node> nodes;
    std::vector<int> leaves;
    struct Item { ViewBounds bounds; int id; };
    struct Part { Item* begin; Item* end; int parent, index; };
    template<bool parallel = false>
    int split(Item* begin, Item* end, int parent, int index=0, std::vector<Part>* jobs=nullptr) {
        if constexpr (parallel) {
            if (jobs && end-begin<=32768) {
                jobs->push_back({begin,end,parent,index});
                return index;
            }
        } else index = int(nodes.size());
        auto box = begin->bounds;
        for (auto it = begin+1; it < end; ++it) box.include(it->bounds);
        if constexpr (parallel) nodes[index] = {box,parent};
        else nodes.push_back({box,parent});
        if (end-begin == 1) {
            leaves[begin->id] = index;
            nodes[index].item = begin->id;
        } else {
            const auto span = box.hi - box.lo;
            int k = span.x() > span.y() ? 0 : 1;
            if (span.z() > span[k]) k = 2;
            auto mid = begin + (end-begin)/2;
            std::nth_element(begin, mid, end, [k](const Item& a, const Item& b) {
                return a.bounds.lo[k]+a.bounds.hi[k] < b.bounds.lo[k]+b.bounds.hi[k];
            });
            // A subtree of n items occupies exactly 2*n-1 nodes. Independent
            // partitions write disjoint ranges in the same preorder as split().
            nodes[index].left = split<parallel>(begin,mid,index,index+1,jobs);
            nodes[index].right = split<parallel>(mid,end,index,index+2*int(mid-begin),jobs);
        }
        return index;
    }
    template<class Test, class Visit>
    void query(int i, const Test& test, const Visit& visit) const {
        const auto& n = nodes[i];
        if (!test(n.bounds)) return;
        if (n.item >= 0) visit(n.item);
        else {
            query(n.left,test,visit);
            query(n.right,test,visit);
        }
    }
  public:
    template<class Bounds> void build(int count, Bounds bounds, QThreadPool* pool=nullptr) {
        nodes.clear();
        leaves.resize(count);
        if (!count) return;
        nodes.reserve(2*count);
        std::vector<Item> items;
        items.reserve(count);
        for (int i=0; i<count; ++i) items.push_back({bounds(i), i});
        if (pool && count>=65536 && pool->maxThreadCount()>1) {
            nodes.resize(2*size_t(count)-1);
            std::vector<Part> jobs;
            split<true>(items.data(),items.data()+count,-1,0,&jobs);
            QtConcurrent::blockingMap(pool,jobs,[this](const Part& part) {
                split<true>(part.begin,part.end,part.parent,part.index);
            });
        } else split(items.data(), items.data()+count, -1);
    }
    void extend(int item, const ViewBounds& added) {
        auto box = nodes[leaves.at(item)].bounds;
        box.include(added);
        refit(item,box);
    }
    ViewBounds bounds(int item) const { return nodes[leaves.at(item)].bounds; }
    void refit(int item, ViewBounds box) {
        const int leaf = leaves.at(item);
        nodes[leaf].bounds = box;
        for (int i = nodes[leaf].parent; i >= 0; i = nodes[i].parent) {
            auto& n = nodes[i];
            n.bounds = nodes[n.left].bounds;
            n.bounds.include(nodes[n.right].bounds);
        }
    }
    template<class Test, class Visit> void query(const Test& test, const Visit& visit) const {
        if (!nodes.empty()) query(0,test,visit);
    }
    template<class Visit> void query(const ViewFrustum& view,const Visit& visit) const {
        if (nodes.empty()) return;
        const ViewFrustum::Traversal planes(view);
        const auto traverse=[&](auto&& self,int index,int end,int pending)->void {
            const auto& node=nodes[index];
            const int next=planes.classify(node.bounds,pending);
            if (next<0) return;
            if (node.item>=0) {
                visit(node.item);
            } else if (!next) {
                // Both serial and parallel builds store subtrees in preorder.
                for (int i=index+1;i<end;++i)
                    if (nodes[i].item>=0) visit(nodes[i].item);
            } else {
                self(self,node.left,node.right,next);
                self(self,node.right,end,next);
            }
        };
        traverse(traverse,0,int(nodes.size()),63);
    }
};
} // namespace gams
