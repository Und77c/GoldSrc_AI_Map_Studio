#include "walk_gpu.h"
#include <map>
#include "qa_trace.h"
#include "view_bvh.h"
#include <QElapsedTimer>
#include <QtConcurrent/QtConcurrentMap>
#include <QPointer>
#include <QWindow>
#include "brush_backend.h"
#include "map_models.h"
#include <tuple>
#include <utility>
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
#include "brush_d3d11.h"
#endif
#include "editor_render.h"
#include "editor_sky.h"
#include "walk_lighting.h"
#include "walk_coverage.h"
#include "coplanar_faces.h"
#include <QMatrix4x4>
#include <cstddef>
#include <algorithm>
#include <bit>
#include <bitset>
#include <array>
#include <list>
#include <map>
#include <unordered_map>
#include <vector>

namespace gams {
namespace {
using Vertex = BrushGpuVertex;
using Batch = BrushGpuBatch;
struct LightTexture {
    unsigned id{};
    QVector<QVector3D> samples;
    int layer{-1};
};
struct StaticBrushKey {
    QList<SceneBrush> brushes;
    QHash<QString, QImage> textures;
    RenderStyle style;
    int hiddenGroups;
    bool entityOpacity, dynamicSky, nativeSky, transparentToolTextures;
    bool fixedBspTextures;
    int selectedBspEntity;
    bool large, batch, denseSelection;
    qint64 wallBudget{};
};

constexpr qsizetype textureCacheLimit = 128 * 1024 * 1024;

// The static path binds even the materials behind the camera. When those
// images alone would overflow a constrained cache, stream visible faces
// instead of evicting and rebuilding the same world at every begin().
bool fitsWallTextures(const StaticBrushKey& key, bool filtered) {
    // Preserve the ordinary layout limit. Under pressure, if even the
    // entire table fits, avoid scanning the faces. A mip chain uses at
    // most twice the base level, including for one-pixel-wide strips.
    const auto limit=key.wallBudget ? key.wallBudget : textureCacheLimit;
    qint64 total=0;
    for (const auto& image : key.textures) {
        total+=qint64(image.width())*image.height()*4;
        if (total>limit) break;
    }
    if (!key.wallBudget) return total<=limit;
    if (total<=limit/(filtered ? 2 : 1)) return true;
    qint64 remaining=key.wallBudget;
    QSet<qint64> counted;
    for (const auto& brush : key.brushes) {
        if (brush.displayGroups & key.hiddenGroups) continue;
        for (const auto& face : brush.faces) {
            const auto image=key.textures.constFind(face.texture.toUpper());
            if (image==key.textures.cend() || image->isNull() || counted.contains(image->cacheKey())) continue;
            counted.insert(image->cacheKey());
            int w=image->width(),h=image->height();
            remaining-=qint64(w)*h*4;
            // Budget the possible mip chain without reading or converting pixels.
            while (filtered && (w>1 || h>1)) {
                w=std::max(1,w/2);
                h=std::max(1,h/2);
                remaining-=qint64(w)*h*4;
            }
            if (remaining<0) return false;
            if (counted.size()==key.textures.size()) return true;
        }
    }
    return true;
}
// A material commit can detach every polygon and rebuild all the lists.
// Retain the line and selection buffers only after verifying the actual
// vertex order, visibility, animation and bounds used by the draw ranges.
bool sameWireGeometry(const QList<SceneBrush>& before, const QList<SceneBrush>& after) {
    if (before.size()!=after.size()) return false;
    for (qsizetype i=0;i<before.size();++i) {
        const auto& a = before[i];
        const auto& b = after[i];
        if (a.entity!=b.entity || a.index!=b.index || a.low!=b.low || a.high!=b.high ||
            a.displayGroups!=b.displayGroups || a.renderMode!=b.renderMode || a.renderAmount!=b.renderAmount ||
            a.renderEffect!=b.renderEffect || a.faces.size()!=b.faces.size()) return false;
        if (a.faces.isSharedWith(b.faces)) continue;
        for (qsizetype j=0;j<a.faces.size();++j)
            if (a.faces[j].vertices!=b.faces[j].vertices) return false;
    }
    return true;
}
// Keep the existing streamed path for scenes that would require a large initial upload.
constexpr qsizetype staticBufferLimit = 16 * 1024 * 1024;
constexpr size_t wireLimit(bool large) {
    return large && sizeof(void*)==8 ? 1536u<<20 : 128u<<20;
}
constexpr qsizetype rgba32fBytes = 4 * sizeof(float);
size_t staticVertexBudget(const StaticBrushKey& key, bool largeWorld) {
    if (key.style == RenderStyle::Wireframe) {
        // Closed convex MAP solids have V <= 2F-4 and E <= 3F-6. This is a
        // reservation hint only. Check actual bytes for open or split meshes.
        size_t count = 0;
        for (const auto& solid : key.brushes) {
            if (solid.displayGroups & key.hiddenGroups) continue;
            count += 2 * std::max<qsizetype>(1,solid.faces.size()-2);
            if (count > wireLimit(key.large)/(sizeof(Vertex)+3*sizeof(quint32))) return 0;
        }
        return std::max<size_t>(1,count);
    }
    const size_t limit = largeWorld ? largeWorldLimit : key.denseSelection ? denseBufferLimit : 8*staticBufferLimit;
    auto measure=[&](qsizetype first,qsizetype end) {
        size_t total=0;
        for (auto i=first;i<end;++i) {
            const auto& solid=key.brushes.at(i);
            if (solid.displayGroups & key.hiddenGroups) continue;
            for (const auto& face : solid.faces) {
                if (!key.fixedBspTextures && face.texture.startsWith('+')) return limit+1;
                total+=qMax<qsizetype>(0,face.vertices.size()-2)*3*sizeof(Vertex);
                if (total>limit) return limit+1;
            }
        }
        return total;
    };
    const auto n=key.brushes.size();
    size_t bytes=0;
    // Once even a tetrahedron per solid exceeds the budget, the serial
    // early exit is cheaper than scheduling a full pass over the document.
    if (largeWorld && n>=65536 && size_t(n)<=limit/(12*sizeof(Vertex))) {
        std::array<size_t,32> parts{};
        QtConcurrent::blockingMap(parts,[&](size_t& count) {
            const auto i=&count-parts.data();
            count=measure(n*i/32,n*(i+1)/32);
        });
        for (auto part : parts) {
            if (part>limit-bytes) return 0;
            bytes+=part;
        }
    } else {
        bytes=measure(0,n);
        if (bytes>limit) return 0;
    }
    return size_t(bytes) / sizeof(Vertex);
}
void appendWireMesh(const SceneBrush& brush,int hiddenGroups,std::vector<Vertex>& vertices,
                    std::vector<quint32>& indices) {
    const int first = int(indices.size());
    const int base = int(vertices.size());
    // Keep insertion order and exact equality. A box normally needs only
    // eight corner slots and one bit per possible pair of endpoints.
    const bool indexed = brush.faces.size()>=16;
    std::array<int,8> corners{};
    quint64 smallEdges = 0;
    std::array<int,1024> points, edges;
    if (indexed) {
        points.fill(-1);
        edges.fill(-1);
    }
    auto bits = [](float v) { return v==0 ? 0u : std::bit_cast<quint32>(v); };
    auto slot = [](quint32 h) { return ((h ^ (h>>16))*0x9e3779b9u)>>22; };
    auto vertex = [&](const QVector3D& p) {
        auto same = [&](int i) {
            const auto& v = vertices[i];
            return p == QVector3D(v.x,v.y,v.z);
        };
        if (brush.axisAlignedBox && !indexed) {
            const int corner = (p.x()==brush.high.x()) | ((p.y()==brush.high.y())<<1) | ((p.z()==brush.high.z())<<2);
            int& saved = corners[corner];
            if (!saved) saved = int(vertices.size())+1;
            else if (same(saved-1)) return quint32(saved-1);
            else {
                // Edited or imprecise coordinates can occupy the same slot.
                for (int i=base;i<int(vertices.size());++i)
                    if (same(i)) return quint32(i);
            }
        } else if (indexed && vertices.size()-base<512) {
            auto i = slot(bits(p.x())*73856093u ^ bits(p.y())*19349663u ^ bits(p.z())*83492791u);
            while (points[i]>=0) {
                if (same(points[i])) return quint32(points[i]);
                i = (i+1)&1023;
            }
            points[i] = int(vertices.size());
        } else {
            for (int i=base; i<int(vertices.size()); ++i)
                if (same(i)) return quint32(i);
        }
        vertices.push_back({p.x(),p.y(),p.z(),0,0,0,0,164/255.f,197/255.f,212/255.f});
        return quint32(vertices.size()-1);
    };
    // Only compare edges inside this brush. Faces with a different display
    // group are filtered before insertion, so hiding one cannot erase a seam.
    for (const auto& face : brush.faces) {
        if (face.vertices.size()<3 || (hiddenGroups && hiddenMapTexture(hiddenGroups,face.texture.toUpper()))) continue;
        auto a = vertex(face.vertices.last());
        for (auto p : face.vertices) {
            const auto b = vertex(p);
            bool duplicate = a == b;
            auto same = [&](size_t i) {
                return (indices[i]==a && indices[i+1]==b) || (indices[i]==b && indices[i+1]==a);
            };
            if (!indexed && a-base<8 && b-base<8) {
                const auto bit = quint64(1)<<((std::min(a,b)-base)*8+(std::max(a,b)-base));
                duplicate = duplicate || (smallEdges&bit);
                smallEdges |= bit;
            } else if (indexed && indices.size()-first<1024 && !duplicate) {
                auto i = slot(std::min(a,b)*73856093u ^ std::max(a,b));
                while (edges[i]>=0 && !same(edges[i])) i = (i+1)&1023;
                duplicate = edges[i]>=0;
                if (!duplicate) edges[i] = int(indices.size());
            } else {
                for (size_t i=first; !duplicate && i<indices.size(); i+=2) duplicate = same(i);
            }
            if (!duplicate) { indices.push_back(a); indices.push_back(b); }
            a = b;
        }
    }
}

// All offsets, material bindings and visibility bounds below describe one
// particular GPU vertex layout. Swap them as a unit with its Vulkan buffers.
struct ResidentWorld {
    using Interval = std::pair<int,int>;
    std::optional<StaticBrushKey> staticKey;
    std::vector<Batch> staticBatches, chunks;
    struct Visibility {
        QMatrix4x4 view;
        float lensX,lensY,farClip;
        int culled;
    };
    std::optional<Visibility> lastVisibility;
    std::vector<Batch> visible;
    bool singleRun{};
    ViewBvh spatial;
    void extendBounds(int index,const ViewBounds& box) {
        lastVisibility.reset();
        spatial.extend(index,box);
    }
    std::vector<WalkGpu::StreamGroup> streamGroups,streamBlocks;
    bool groupsChecked{};
    QHash<QPair<int,int>,Interval> ranges;
    int residentEnd{};
    size_t reservedVertices{};
    QList<qsizetype> compositedBrushes;
    std::vector<WalkGpu::ToolFace> toolFaces;
    std::vector<size_t> toolOffsets;
    bool fitsStatic{};
    struct WireEffect { int first, end, amount, effect; };
    std::vector<WireEffect> wireEffects;
    // First line index and first vertex of each emitted wire brush.
    std::vector<std::pair<int,int>> wireOffsets;
    struct WireEdit { int brush, end, first, count; };
    std::map<int,WireEdit> wireEdits;
    int wireFrame{-1};
    qsizetype staticBytes{};
};
} // namespace
struct WalkGpu::State : ResidentWorld {
    ResidentWorld other, olderBsp;
    // One atlas shared by the mesh and its visibility chunks. Retain the
    // layout across a transient streamed edit, but never across light jobs.
    struct Preview {
        QList<SceneBrush> brushes;
        quint64 job{}, revision{}, alternateJob{}, alternateRevision{};
        bool tools{}, deferredSky{}, primaryRay{}, useAlternate{};
        unsigned id{}, alternate{};
        int width{}, height{};
        std::vector<WalkLighting::AtlasTile> tiles;
        size_t next{};
    } preview;
    bool uploadAtlas{};
    CoplanarFaces coplanar;
    WireDepth wireDepth;
    PaintGuides paintGuides;
    QPointer<QWindow> paintWindow;
    QRect paintArea;
    QRegion paintClip;
    unsigned paintDiffuse{};
    QList<SceneBrush> fillSource;
    QList<FaceKey> fillKeys;
    int fillCount{};
    bool bspMarkers{}, requireDepth{};
    std::unique_ptr<BrushBackend> backend;
    // The asset already owns indexed pixels. Retain only the GPU copy and
    // evict in last-use order, never an ID queued for this submission.
    using SpriteKey = QPair<const spr::Sprite*,int>;
    struct SpriteTexture {
        SpriteKey key;
        std::weak_ptr<const spr::Sprite> owner;
        unsigned id;
        qsizetype bytes;
        quint64 used;
        int cell{-1};
    };
    static_assert(spriteCell==128 && spriteColumns==16); // brush_vulkan.frag
    static constexpr qsizetype pageBytes = spritePage*spritePage*4;
    std::map<unsigned,std::bitset<spriteColumns*spriteColumns>> spritePages;
    std::list<SpriteTexture> spriteLru;
    QHash<SpriteKey, std::list<SpriteTexture>::iterator> spriteFrames;
    // A queued texture stays pinned until the next begin(). Most visible
    // sprites use one of a handful of timelines, even on very large maps.
    struct SpriteSlot { const spr::Sprite* asset{}; int index{}; unsigned id{}; int cell{-1}; };
    std::array<SpriteSlot,256> spriteSlots{};
    struct PreparedSprite { SpriteKey key; QImage image; };
    std::array<PreparedSprite,128> preparedSprites{};
    quint64 spriteEpoch{};
    qsizetype spriteBytes{};
    QList<float> overlayDepth;
    WalkBatch walk;
    bool indexedWalk{};
    bool vulkan{};
    static constexpr unsigned white = 0;
    ModelGpuFrame models, stagedSprites;
    bool queueSprite(const MapSprite&,int index,const QRectF&,float z,int alpha,bool additive,
                     bool batchTextures,bool selected,quint32 pickingId,bool atlas,bool stage);
    // Reorder only contiguous runs of mutually disjoint opaque poses. An
    // intersection with either box ends the proof, never the draw itself.
    struct PoseRows {
        ViewBounds row, previous;
        int axis{-1};
        bool multiple{}, increasing{};
        bool extend(const ViewBounds& box) {
            if ((multiple && previous.intersects(box)) || row.intersects(box)) return false;
            if (axis < 0) {
                for (int k=0; k<3; ++k)
                    if (row.hi[k]<box.lo[k] || box.hi[k]<row.lo[k]) {
                        axis = k;
                        increasing = row.hi[k]<box.lo[k];
                        break;
                    }
            }
            // A clipped row may start farther back than the previous one.
            if (increasing ? row.hi[axis]<box.lo[axis] : box.hi[axis]<row.lo[axis]) {
                row.include(box);
            } else {
                if (multiple) previous.include(row);
                else previous = row;
                multiple = true;
                row = box;
            }
            return true;
        }
    };
    struct PoseRun {
        size_t begin{}, end{};
        PoseRows first, second;
        int splitAxis{-1};
        float split{};
        bool extend(const ViewBounds& box) {
            // Instances on opposite sides of a path often alternate in file
            // order. Keep two independent row bounds separated by a plane.
            // Crossing that plane or touching a prior box ends the run.
            if (splitAxis < 0) {
                for (int k=0; k<3; ++k) {
                    const auto& initial = first.row;
                    if (initial.hi[k]<box.lo[k] || box.hi[k]<initial.lo[k]) {
                        splitAxis = k;
                        second.row = box;
                        if (box.hi[k]<initial.lo[k]) std::swap(first,second);
                        split = first.row.hi[k] + (second.row.lo[k]-first.row.hi[k])*.5f;
                        if (!(split < second.row.lo[k])) split = first.row.hi[k];
                        ++end;
                        return true;
                    }
                }
                return false;
            }
            if (box.hi[splitAxis]<=split) {
                if (!first.extend(box)) return false;
            } else if (box.lo[splitAxis]<=split || !second.extend(box)) return false;
            ++end;
            return true;
        }
    } poseRun;
    std::vector<ModelGpuDraw> grouped;
    std::vector<size_t> offsets;
    std::vector<int> usedBatches;
    void flushPoses() {
        const auto first = poseRun.begin, last = poseRun.end;
        poseRun = {};
        if (last-first < 16) return;
        // Stable counting sort in first-use order. Reset only touched slots.
        offsets.resize(models.batches.size());
        usedBatches.clear();
        for (size_t i=first; i<last; ++i) {
            const int batch = models.draws[i].firstBatch;
            if (!offsets[batch]++) usedBatches.push_back(batch);
        }
        if (usedBatches.size()>1 && usedBatches.size()<last-first) {
            size_t next = 0;
            for (int batch : usedBatches) next += std::exchange(offsets[batch],next);
            // For a long final run, copy only the leading markers/draws and
            // exchange the buffers instead of copying the entire sorted run back.
            const bool swapTail = last==models.draws.size() && first<last-first;
            const size_t prefix = swapTail ? first : 0;
            grouped.resize(prefix+last-first);
            std::copy_n(models.draws.begin(),prefix,grouped.begin());
            for (size_t i=first; i<last; ++i) {
                const auto& draw = models.draws[i];
                grouped[prefix+offsets[draw.firstBatch]++] = draw;
            }
            if (swapTail) models.draws.swap(grouped);
            else std::copy(grouped.begin(),grouped.end(),models.draws.begin()+first);
        }
        for (int batch : usedBatches) offsets[batch] = 0;
    }
    void queuePose(const ViewBounds& local, const QMatrix4x4& objectToWorld, const QMatrix4x4& eye) {
        const auto center = (local.lo+local.hi)*.5f, half = (local.hi-local.lo)*.5f;
        auto extent = [&](const QMatrix4x4& m,int i) {
            return std::abs(m(i,0))*half.x()+std::abs(m(i,1))*half.y()+std::abs(m(i,2))*half.z();
        };
        const float z = eye.map(center).z(), radius = extent(eye,2);
        if (!(z-radius>1.f)) return;
        // Allow for rasterization and transform rounding at the far edge.
        const auto p = objectToWorld.map(center);
        const float pad = (z+radius)*.25f/(viewport.width()*focal) + .000002f*(1+p.length()+z+radius);
        const QVector3D r(extent(objectToWorld,0)+pad,extent(objectToWorld,1)+pad,extent(objectToWorld,2)+pad);
        const ViewBounds box{p-r,p+r};
        const auto i = models.draws.size();
        if (poseRun.end==i && poseRun.begin<i && poseRun.extend(box)) return;
        flushPoses();
        poseRun = {i,i+1,{box}};
    }
    // Keep transient marker geometry out of the resident pose prefix.
    // Draws still occupy their original slots for equal-depth picking.
    struct PendingMarker { size_t draw; int first, count; bool wireSprite{}; };
    std::vector<PendingMarker> pendingMarkers;
    std::vector<Vertex> markerVertices;
    void appendSpriteEdges(quint32 start) {
        models.batches.push_back({white,white,int(models.actorIndices.size()),8});
        for (int i : {0,1,1,2,2,3,3,0}) models.actorIndices.push_back(start+i);
    }
    void appendMarkers() {
        if (pendingMarkers.empty()) return;
        const int base = int(models.vertices.size());
        models.vertices.insert(models.vertices.end(),markerVertices.begin(),markerVertices.end());
        for (const auto& marker : pendingMarkers) {
            auto& draw = models.draws[marker.draw];
            draw.firstBatch = int(models.batches.size());
            draw.endBatch = draw.firstBatch+1;
            if (marker.wireSprite) appendSpriteEdges(base+marker.first);
            else models.batches.push_back({white,white,base+marker.first,marker.count});
        }
        pendingMarkers.clear();
        markerVertices.clear();
    }
    using ModelKey = std::tuple<const mdl::Model*, int, int, int, bool, bool, bool, bool>;
    using BatchRange = std::pair<int, int>;
    struct FramePose {
        BatchRange batches;
        std::optional<ViewBounds> bounds;
        bool indexed{}, deferred{};
    };
    std::map<ModelKey, FramePose> modelBatches;
    QHash<QString,std::shared_ptr<const mdl::Model>> poseSources;
    struct ColdBounds {
        std::weak_ptr<const mdl::Model> mesh;
        ViewBounds box;
        double seconds;
    };
    std::map<ModelKey, ColdBounds> coldBounds;
    struct ResidentPose {
        std::weak_ptr<const mdl::Model> mesh;
        BatchRange batches;
        ViewBounds bounds;
        std::vector<MapModel::BindVertex> bind;
        std::vector<ViewBounds> blocks;
        QList<QMatrix4x4> bones;
        // A conservative animated bound can reject an entire offscreen pose
        // before expanding any triangle corners or scheduling GPU patches.
        std::vector<std::pair<int,ViewBounds>> boneBoxes;
        QList<QMatrix4x4> sampledBones;
        double sampledAt{-1};
        ViewBounds sampledBounds;
        bool visiblePose(const MapModel& model,double seconds,const QMatrix4x4& view,
                         float lensX,float lensY,float farClip) {
            if (bones.isEmpty() || bind.size()<size_t(bones.size())*8) return true;
            if (boneBoxes.empty()) {
                std::vector<int> slotsByBone(bones.size(),-1);
                for (const auto& v : bind) {
                    auto& slot=slotsByBone[v.bone];
                    if (slot<0) {
                        slot=int(boneBoxes.size());
                        boneBoxes.emplace_back(v.bone,ViewBounds{v.position,v.position});
                    } else boneBoxes[slot].second.include({v.position,v.position});
                }
            }
            if (sampledAt!=seconds || sampledBones.isEmpty()) {
                sampledAt=seconds;
                sampledBones=model.poseAt(seconds);
                bool first=true;
                for (const auto& [index,box] : boneBoxes) {
                    const auto& matrix=sampledBones.at(index);
                    const auto center=matrix.map((box.lo+box.hi)*.5f);
                    const auto half=(box.hi-box.lo)*.5f;
                    QVector3D extent;
                    for (int i=0;i<3;++i)
                        extent[i]=std::abs(matrix(i,0))*half.x()+std::abs(matrix(i,1))*half.y()+
                                  std::abs(matrix(i,2))*half.z()+.01f;
                    const ViewBounds part{center-extent,center+extent};
                    if (first) sampledBounds=part;
                    else sampledBounds.include(part);
                    first=false;
                }
            }
            return ViewFrustum::intersectsModel(view,lensX,lensY,farClip,sampledBounds);
        }
        size_t firstVertex{};
        bool indexed{};
        // Build the index list once, in source triangle order. Key by bind
        // position and bone, never the current pose: vertices that coincide
        // today can move apart tomorrow. UV seams and material slots stay split.
        void shareCorners(ModelGpuFrame& frame) {
            // Bound temporary hash storage and skip tiny poses.
            if (bind.size()<96 || bind.size()>262144) return;
            using Key = std::array<quint32,8>;
            struct Hash {
                size_t operator()(const Key& key) const noexcept {
                    return qHashBits(key.data(),key.size()*sizeof(quint32));
                }
            };
            std::unordered_map<Key,quint32,Hash> unique;
            unique.reserve(bind.size()/2);
            const auto start = frame.actorIndices.size();
            auto bits = [](float x) { return std::bit_cast<quint32>(x); };
            for (size_t i=0;i<bind.size();++i) {
                const auto& src = bind[i];
                const auto& v = frame.vertices[firstVertex+i];
                // Each corner uses either white textured colour or the same flat colour.
                const Key key{bits(src.position.x()),bits(src.position.y()),bits(src.position.z()),
                              quint32(src.bone),bits(v.u),bits(v.v),bits(v.s),bits(v.r)};
                const auto it = unique.try_emplace(key,quint32(firstVertex+i)).first;
                frame.actorIndices.push_back(it->second);
            }
            // When a mesh barely shares any corners, keep its linear draws.
            if (unique.size()*sizeof(Vertex)+bind.size()*sizeof(quint32)>=bind.size()*sizeof(Vertex)) {
                frame.actorIndices.resize(start);
                return;
            }
            size_t kept = 0;
            for (size_t i=0;i<bind.size();++i) {
                auto& index = frame.actorIndices[start+i];
                const size_t source = index-firstVertex;
                if (source==i) {
                    bind[kept] = bind[i];
                    frame.vertices[firstVertex+kept] = frame.vertices[firstVertex+i];
                    index = quint32(firstVertex+kept++);
                } else index = frame.actorIndices[start+source];
            }
            bind.resize(kept);
            frame.vertices.resize(firstVertex+kept);
            if (frame.wire) {
                // Remap the existing line endpoints, keeping every edge and
                // draw in source order. Only filled poses can be regrouped.
                for (size_t i=frame.batches[batches.first].first;i<start;++i) {
                    auto& index = frame.actorIndices[i];
                    index = frame.actorIndices[start+(index-firstVertex)];
                }
                frame.actorIndices.resize(start);
                return;
            }
            for (int i=batches.first;i<batches.second;++i)
                frame.batches[i].first += int(start)-int(firstVertex);
            indexed = true;
        }
        // Re-evaluate only blocks touched by a changed bone. Use posed
        // triangle corners for culling, just like the uncached path.
        void animate(ModelGpuFrame& frame, const MapModel& model, double seconds) {
#ifdef GAMS_QA_TRACE
            QaSpan poseTime(&QaPaint::poseMs,"model_pose");
#endif
            const auto next = sampledAt==seconds && !sampledBones.isEmpty() ? sampledBones : model.poseAt(seconds);
            if (bones == next) return;
            const size_t base = firstVertex;
            constexpr size_t stride = 96;
            const bool initial = bones.isEmpty();
            std::vector<quint8> moved(next.size(),initial);
            if (!initial)
                for (int i=0; i<next.size(); ++i) moved[i] = bones.at(i) != next[i];
            blocks.resize((bind.size()+stride-1)/stride);
            for (size_t i=0; i<bind.size(); i+=stride) {
                auto& box = blocks[i/stride];
                const auto end = std::min(i+stride,bind.size());
                // Avoid re-uploading a stationary stand on either side of a
                // rotor, without fragmenting the upload into per-bone draws.
                auto firstChanged = i, lastChanged = end;
                if (!initial) {
                    while (firstChanged<end && !moved[bind[firstChanged].bone]) ++firstChanged;
                    if (firstChanged==end) continue;
                    while (!moved[bind[lastChanged-1].bone]) --lastChanged;
                }
                for (size_t j=i; j<end; ++j) {
                    auto& dst = frame.vertices[base+j];
                    if (!initial && moved[bind[j].bone]) {
                        const auto p = next[bind[j].bone].map(bind[j].position);
                        dst.x = p.x();
                        dst.y = p.y();
                        dst.z = p.z();
                    }
                    const QVector3D p(dst.x,dst.y,dst.z);
                    if (j==i) box = {p,p};
                    else box.include({p,p});
                }
                if (!initial && base+firstChanged < frame.uploadedVertices) {
                    auto& patches = frame.posePatches;
                    if (!patches.empty() && patches.back().end == base+firstChanged)
                        patches.back().end = base+lastChanged;
                    else patches.push_back({base+firstChanged,base+lastChanged});
                }
            }
            bounds = blocks.front();
            for (const auto& box : blocks) bounds.include(box);
            bones = next;
        }
    };
    std::map<ModelKey, ResidentPose> residentPoses;
    size_t residentVertices{}, residentBatches{}, residentIndices{};
    unsigned quietActorFrames{}, quietStreamFrames{};
    float modelFarClip{};
    QString device;
    bool attempted{}, ready{}, filter{}, nativeSky{};
    struct DiffuseTexture {
        unsigned id{};
        qsizetype bytes{};
        quint64 lastFrame{};
    };
    QHash<qint64, DiffuseTexture> textures;
    std::map<FaceKey, LightTexture> lights;
    struct LightArray { size_t users; qsizetype bytes; };
    std::map<unsigned, LightArray> lightArrays;
    // A resized face can leave its layer behind. Charge the entire allocation
    // until its last user is gone, including during cache eviction.
    void releaseLight(const LightTexture& light) {
        if (light.layer>=0) {
            auto group = lightArrays.find(light.id);
            if (--group->second.users) return;
            cacheBytes -= group->second.bytes;
            lightArrays.erase(group);
        } else cacheBytes -= light.samples.size()*rgba32fBytes;
        backend->releaseTexture(light.id);
    }
    unsigned ambientLight{};
    qsizetype cacheBytes{};
    qsizetype nextModelBudget{}, modelBudget{}, modelUploaded{};
    bool modelPending{};
    int refinementFrames{};
    bool allowLarge{};
    qsizetype textureLimit() const {
        const auto limit=allowLarge && backend->largeHeap() ? 2 * textureCacheLimit : textureCacheLimit;
        return vulkan && ready ? qsizetype(std::min<qint64>(limit,backend->cacheCap())) : limit;
    }
    qsizetype residencyLimit() const {
        if (!allowLarge || !backend->largeHeap()) return textureLimit();
        return qsizetype(std::min(backend->cacheCap(),colorCacheBudget(backend->freeTextureHeap())));
    }
    std::vector<Vertex> vertices;
    size_t largeVertexCount{};
    std::unique_ptr<Vertex[]> packedWorld;
    Vertex* mappedWorld{};
    CompactWorldVertex* compactUpload{};
    std::vector<Batch> batches;
    std::vector<Batch> splitDraws, previewDraws;
    std::vector<Vertex> overflow;

    // Keep original offsets for BVH and selection. Only compact visible
    // non-resident spans after culling and splitting selection ranges.
    const std::vector<Batch>& streamTail(const std::vector<Batch>& draws) {
        if (overflow.empty() && previewDraws.empty()) return draws;
        splitDraws.clear();
        for (auto b : draws) {
            if (overflow.empty()) {
                splitDraws.push_back(b);
                continue;
            }
            if (b.first < residentEnd) {
                auto prefix = b;
                prefix.count = std::min(b.count,residentEnd-b.first);
                splitDraws.push_back(prefix);
                b.first += prefix.count;
                b.count -= prefix.count;
            }
            if (!b.count) continue;
            const auto start = overflow.begin() + (b.first-residentEnd);
            b.streamed = true;
            b.first = int(models.vertices.size());
            models.vertices.insert(models.vertices.end(),start,start+b.count);
            splitDraws.push_back(b);
        }
        splitDraws.insert(splitDraws.end(),previewDraws.begin(),previewDraws.end());
        return splitDraws;
    }
    std::vector<quint64> visibleMask;
    bool cull{};
    QSize viewport;
    // Keep the resident line indices and highlight ranges only if replaying
    // the new faces produces exactly the old topology in the same order.
    // Original index intervals remain the source of truth for culling and
    // selection. Small topology edits live in a bounded tail of both buffers.
    bool repackWire(const QList<SceneBrush>& next,int first,int last) {
        if (staticBatches.empty() || !staticKey || staticKey->brushes.size()<512 ||
            staticKey->hiddenGroups || !staticKey->large || bspMarkers) return false;
        auto edits = wireEdits;
        for (int i=first;i<=last;++i) {
            const auto& b = next[i];
            if (staticKey->brushes.at(i).faces.isSharedWith(b.faces)) continue;
            const auto slot = ranges.value({b.entity,b.index});
            if (b.renderMode || b.faces.size()>128) return rejectLayout("unsupported_brush");
            if (slot.second<=slot.first) return rejectLayout("missing_range");
            edits[slot.first] = {i,slot.second,0,0};
        }
        if (edits.empty() || edits.size()>128) return rejectLayout("edit_limit");
        const int base = int(staticBytes/sizeof(Vertex));
        const int offset = staticBatches.back().first+staticBatches.back().count;
        std::vector<Vertex> packet;
        std::vector<quint32> edges;
        for (auto& [start,edit] : edits) {
            const auto& b = next[edit.brush];
            edit.first = offset+int(edges.size());
            appendWireMesh(b,0,packet,edges);
            edit.count = offset+int(edges.size())-edit.first;
            if (edit.count<=0 || edges.size()>ModelGpuFrame::wireSpareIndices ||
                packet.size()>ModelGpuFrame::wireSpareVertices) return rejectLayout("wire_capacity");
        }
        for (auto& index : edges) index += base;
        // Include the whole new solid in every chunk touched by its old range.
        // A split at a chunk boundary can never hide the replacement's start.
        for (const auto& [start,edit] : edits) {
            const auto& b = next[edit.brush];
            ViewBounds box{b.low,b.high};
            for (int j=edit.first-offset;j<edit.first-offset+edit.count;++j) {
                const auto& v = packet[edges[j]-base];
                const QVector3D p(v.x,v.y,v.z);
                box.include({p,p});
            }
            for (int i=0;i<int(chunks.size()) && chunks[i].first<edit.end;++i)
                if (chunks[i].first+chunks[i].count>start) extendBounds(i,box);
        }
        wireEdits = std::move(edits);
        vertices = std::move(packet);
        models.wallIndices = std::move(edges);
        models.worldPatchFirst = base;
        models.indexPatchFirst = offset;
        patchCount = int(vertices.size());
        changedBrush = first;
#ifdef GAMS_QA_TRACE
        if (auto* qa = QaPaint::current) {
            qa->changedTopology = int(wireEdits.size());
            qa->indexBytes = int(models.wallIndices.size()*sizeof(quint32));
        }
#endif
        return true;
    }
    std::vector<Batch> remapped;
    const std::vector<Batch>& remapWire(const std::vector<Batch>& source) {
        if (!models.wire || wireEdits.empty() || pass!=BrushPass::Reuse) return source;
        remapped.clear();
        for (auto b : source) {
            const int end = b.first+b.count;
            auto it = wireEdits.lower_bound(b.first);
            if (it!=wireEdits.begin()) --it;
            auto emitRange = [&](int start,int n) {
                if (n<=0) return;
                auto copy = b;
                copy.first = start;
                copy.count = n;
                remapped.push_back(copy);
            };
            for (;it!=wireEdits.end() && it->first<end;++it) {
                const auto& edit = it->second;
                if (edit.end<=b.first) continue;
                if (it->first>=b.first) {
                    emitRange(b.first,it->first-b.first);
                    emitRange(edit.first,edit.count);
                }
                b.first = edit.end;
            }
            emitRange(b.first,end-b.first);
        }
        return remapped;
    }
    bool patchWire(const QList<SceneBrush>& next,int first,int last) {
        const auto& old = staticKey->brushes;
        const auto& front = next[first];
        const auto range = ranges.value({front.entity,front.index});
        auto cursor = std::lower_bound(wireOffsets.cbegin(),wireOffsets.cend(),range.first,
            [](auto entry,int start){ return entry.first<start; });
        if (cursor==wireOffsets.cend() || cursor->first!=range.first || range.second<=range.first) return false;
        const int base = cursor->second;
        std::vector<Vertex> prior,updated;
        std::vector<quint32> indices,replay;
        for (int i=first;i<=last;++i,++cursor) {
            const auto& solid = next[i];
            const auto where = ranges.value({solid.entity,solid.index});
            if (cursor==wireOffsets.cend() || cursor->first!=where.first ||
                where.first!=range.first+int(indices.size()) || cursor->second!=base+int(prior.size()) ||
                solid.renderMode || solid.faces.size()>128) return false;
            appendWireMesh(old[i],0,prior,indices);
            appendWireMesh(solid,0,updated,replay);
            if (prior.size()!=updated.size() || where.second!=range.first+int(indices.size()) ||
                replay.size()!=indices.size() || updated.size()>65536) return false;
        }
        if (updated.empty() || replay!=indices || (base+updated.size())*sizeof(Vertex)>size_t(staticBytes))
            return false;
        ViewBounds box{front.low,front.high};
        for (const auto& v : updated) {
            const QVector3D p(v.x,v.y,v.z);
            box.include({p,p});
        }
        // A brush may straddle two visibility chunks. Expand all touched
        // bounds conservatively so an edit can bring a culled wall into view.
        for (size_t i=0;i<chunks.size();++i) {
            const auto& part = chunks[i];
            if (part.first>=range.first+int(indices.size())) break;
            if (part.first+part.count>range.first) extendBounds(int(i),box);
        }
        vertices = std::move(updated);
        models.worldPatchFirst = base;
        patchCount = int(vertices.size());
        changedBrush = first;
        return true;
    }
    int changedBrush{-1}, changedCount{};
    int appendStart{-1}; // Absolute vertex offset of new world geometry.
    int patchCount{};
    QList<SceneBrush> pendingWorld;
    // A face patch occupies one contiguous vertex range. Wire edits can be sparse.
#ifdef GAMS_QA_TRACE
    const char* rejectReason{};
#endif
    bool rejectLayout(const char* why) {
#ifdef GAMS_QA_TRACE
        rejectReason = why;
#else
        Q_UNUSED(why);
#endif
        return false;
    }
    // The draft cache shares the immutable faces of every unchanged brush.
    bool reuseWorldLayout(const QList<SceneBrush>& next) {
        const auto& old = staticKey->brushes;
        if (!staticKey->large) return rejectLayout("cache_disabled");
        if (staticKey->hiddenGroups) return rejectLayout("filtered");
        if (next.size()<old.size()) return rejectLayout("removed");
        if (!vulkan || !staticBytes || bspMarkers || chunks.empty()) return rejectLayout("not_resident");
        if (staticKey->style==RenderStyle::SmoothingGroups || staticKey->style==RenderStyle::LightmapGrid)
            return rejectLayout("diagnostic_mode");
        const bool growing = next.size()>old.size();
        if (growing && staticKey->style!=RenderStyle::Textured && staticKey->style!=RenderStyle::Flat)
            return rejectLayout("added");
        int change = -1, last = -1;
        for (int i=0;i<old.size();++i) {
            const auto& a = old.at(i);
            const auto& b = next.at(i);
            if (a.entity!=b.entity || a.index!=b.index || a.displayGroups!=b.displayGroups ||
                a.renderMode!=b.renderMode || a.renderAmount!=b.renderAmount ||
                a.renderEffect!=b.renderEffect || a.lightmapStep!=b.lightmapStep) return rejectLayout("owner_or_flags");
            if (a.faces.isSharedWith(b.faces)) continue;
#ifdef GAMS_QA_TRACE
            if (auto* qa = QaPaint::current) ++qa->changedBrushes;
#endif
            if (growing || b.renderMode || (!models.wire && a.faces.size()!=b.faces.size()))
                return rejectLayout("material_or_shape");
            if (change<0) change = i;
            else if (!models.wire && (i!=last+1 || i-change>=512))
                return rejectLayout("disjoint_or_large_patch");
            last = i;
        }
        if (models.wire) {
            if (change<0) return true;
            if (wireEdits.empty() && last-change<32 &&
                old.at(change).faces.size()==next.at(change).faces.size() && patchWire(next,change,last)) return true;
            return repackWire(next,change,last);
        }
        // Extend either a reserved buffer or its existing streamed tail.
        // Require opaque world geometry in unchanged source order.
        if (growing) {
            const size_t start = size_t(staticBytes)/sizeof(Vertex)+overflow.size();
            size_t count = 0;
            for (int i=int(old.size());i<next.size();++i) {
                const auto& solid = next.at(i);
                if (solid.entity!=0 || solid.renderMode || solid.index!=i || solid.faces.isEmpty()) return false;
                for (const auto& face : solid.faces) {
                    const auto name = face.texture.toUpper();
                    if (name.startsWith('+') || name=="SKY" ||
                        (staticKey->transparentToolTextures && isTransparentToolTexture(name)) ||
                        face.vertices.size()<3) return false;
                    count += size_t(face.vertices.size()-2)*3;
                    if (start+count > 8*staticBufferLimit/sizeof(Vertex)) return false;
                }
            }
            if (overflow.empty()) {
                if (start+count>reservedVertices) return false;
                models.worldPatchFirst = int(start);
            }
            appendStart = int(start);
            changedBrush = int(old.size());
            patchCount = int(count);
            return true;
        }
        if (change<0) return true;
        // Check every brush before committing any offsets. A coplanar cut can
        // change a neighbour's triangle count even for a pure translation.
        int firstVertex = -1, endVertex = -1;
        for (int i=change;i<=last;++i) {
            const auto& solid = next.at(i);
            const auto range = ranges.value({solid.entity,solid.index});
            if (range.second<=range.first || size_t(range.second)*sizeof(Vertex)>size_t(staticBytes) ||
                (i>change && range.first!=endVertex)) return false;
            if (i==change) firstVertex = range.first;
            endVertex = range.second;
            qsizetype count = 0;
            for (int j=0;j<solid.faces.size();++j) {
                const auto& a = old.at(i).faces.at(j);
                const auto& b = solid.faces.at(j);
                if (a.texture!=b.texture || b.texture.startsWith('+') ||
                    (staticKey->transparentToolTextures && isTransparentToolTexture(b.texture.toUpper())) ||
                    b.texture.compare("SKY",Qt::CaseInsensitive)==0 || b.vertices.size()<3 ||
                    a.vertices.size()!=b.vertices.size()) return false;
                count += (b.vertices.size()-2)*3;
            }
            if (count!=range.second-range.first) return false;
        }
        changedBrush = change;
        changedCount = last-change+1;
        patchCount = endVertex-firstVertex;
        models.worldPatchFirst = firstVertex;
        return true;
    }
    bool preparePatch() {
        if (vertices.size()!=size_t(patchCount)) return false;
        if (models.wire) return true;
        if (appendStart>=0) {
            buildChunks(vertices,appendStart);
            if (!overflow.empty()) {
                overflow.insert(overflow.end(),vertices.begin(),vertices.end());
                vertices.clear();
            }
            for (auto batch : batches) {
                batch.first += appendStart;
                staticBatches.push_back(batch);
            }
            return true;
        }
        const auto start = models.worldPatchFirst;
        auto chunk = std::lower_bound(chunks.cbegin(),chunks.cend(),start,
            [](const Batch& b,int i) { return b.first+b.count<=i; });
        for (const auto& batch : batches) {
            int first = batch.first;
            while (first < batch.first+batch.count) {
                if (chunk==chunks.cend() || start+first<chunk->first) return false;
                const int end = std::min(batch.first+batch.count,chunk->first+chunk->count-start);
                int slot = 0;
                if (batch.diffuse!=chunk->diffuse) {
                    const auto it = std::find(chunk->extra.begin(),chunk->extra.end(),batch.diffuse);
                    if (it==chunk->extra.end()) return false;
                    slot = int(it-chunk->extra.begin())+1;
                }
                const auto& v = vertices[first];
                ViewBounds box{{v.x,v.y,v.z},{v.x,v.y,v.z}};
                for (;first<end;++first) {
                    auto& vertex = vertices[first];
                    vertex.s = float(slot);
                    const QVector3D point(vertex.x,vertex.y,vertex.z);
                    box.include({point,point});
                }
                // Retain the other brushes sharing this chunk. Overestimation
                // only costs culling efficiency until the next layout rebuild.
                extendBounds(int(chunk-chunks.cbegin()),box);
                if (start+first==chunk->first+chunk->count) ++chunk;
            }
        }
        return true;
    }
    // The visible batches change with the camera. Selection intervals only
    // change with the brush layout or the selected keys.
    BrushKeys highlightKeys;
    QPair<int,int> highlightBrush;
    bool highlightActive{};
    std::vector<Interval> highlights;
    std::vector<Batch> tinted;
    // Wire edges have no alpha. Keep their indices resident through a blink
    // and cut only invisible intervals out of the ordered draws before tinting.
    void hideWireEffects() {
        auto it = wireEffects.cbegin();
        auto advance = [&] {
            while (it!=wireEffects.cend() && animatedRenderAmount(it->amount,it->effect,wireFrame)) ++it;
        };
        advance();
        if (it==wireEffects.cend()) return;
        tinted.clear();
        for (auto batch : visible) {
            const int end = batch.first+batch.count;
            while (it!=wireEffects.cend() && it->first<end) {
                if (batch.first<it->first) {
                    batch.count = it->first-batch.first;
                    tinted.push_back(batch);
                }
                batch.first = std::max(batch.first,it->end);
                if (it->end>end) break;
                ++it;
                advance();
            }
            if (batch.first<end) {
                batch.count = end-batch.first;
                tinted.push_back(batch);
            }
        }
        visible.swap(tinted);
    }
    const std::vector<Batch>& tintVisible() {
        if (models.wire && !wireEffects.empty()) hideWireEffects();
        if (!highlightActive || highlights.empty()) return visible;
        tinted.clear();
        auto it = highlights.cbegin();
        for (const auto& b : visible) {
            const int end = b.first+b.count;
            int cursor = b.first;
            auto emitRange = [&](int next, bool highlighted) {
                if (next <= cursor) return;
                auto part = b;
                part.first = cursor;
                part.count = next-cursor;
                part.highlighted = highlighted;
                tinted.push_back(part);
                cursor = next;
            };
            while (it != highlights.cend() && it->first < end) {
                emitRange(it->first,false);
                emitRange(std::min(it->second,end),true);
                if (it->second > end) break;
                ++it;
            }
            emitRange(end,false);
        }
        return tinted;
    }
    QMatrix4x4 world;
    float farZ{}, focal{};
    ViewFrameStats frame;

    // Draw only contiguous runs, in source order. Equal-depth faces keep the original winner.
    template<class Mesh>
    void buildChunks(Mesh&& mesh, int offsetBase = 0) {
        lastVisibility.reset();
        singleRun=!offsetBase && batches.size()==1 && !models.wire;
        if (!offsetBase) chunks.clear();
        const auto priorCount = chunks.size();
        for (const auto& batch : batches) {
            if (batch.count <= 0) continue;
            const bool atlas = preview.id && batch.light==preview.id;
            if (staticKey->batch && !batch.sky && (batch.light == white || atlas) && chunks.size()>priorCount) {
                auto& prev = chunks.back();
                if (!prev.sky && prev.light == batch.light && prev.count + batch.count <= 576 &&
                    (!atlas || batch.diffuse)) {
                    int slot = 0;
                    if (batch.diffuse != prev.diffuse) {
                        slot = 1;
                        while (slot <= 7 && prev.extra[slot-1] && prev.extra[slot-1] != batch.diffuse) ++slot;
                    }
                    if (slot < 8) {
                        if (slot) {
                            prev.extra[slot-1] = batch.diffuse;
                            for (int i=batch.first; i<batch.first+batch.count; ++i) {
                                if constexpr (requires { mesh[i].tint; }) {
                                    if (atlas) mesh[i].tint = -float(slot)/8.f;
                                    else mesh[i].s = float(slot);
                                } else mesh[i].slot = quint8(slot);
                            }
                        }
                        prev.count += batch.count;
                        continue;
                    }
                }
            }
            for (int offset=0; offset<batch.count; offset+=576) {
                auto part = batch;
                part.first += offset;
                part.count = std::min(576,batch.count-offset);
                chunks.push_back(part);
            }
        }
        // Retain bounds of old chunks, including any previous single-brush refits.
        ViewBvh prior;
        if (offsetBase) {
            prior = std::move(spatial);
            for (auto i=priorCount;i<chunks.size();++i) chunks[i].first += offsetBase;
        }
        auto bounds = [&](const Batch& b) {
            auto at = [&](int j) -> const auto& {
                return mesh[models.wire ? models.wallIndices[j] : j-offsetBase];
            };
            const auto& v = at(b.first);
            ViewBounds box{{v.x,v.y,v.z},{v.x,v.y,v.z}};
            for (int j=b.first+1; j<b.first+b.count; ++j) {
                const auto& p = at(j);
                const QVector3D point(p.x,p.y,p.z);
                box.include({point,point});
            }
            return box;
        };
        // Reading a large packed mesh a second time on one thread delays
        // submission. Compute independent bounds in parallel, then build the
        // same ordered index. Worker threads never access the Vulkan device.
        if (!offsetBase && largeVertexCount && chunks.size()>=1024) {
            std::vector<ViewBounds> boxes(chunks.size());
            QtConcurrent::blockingMap(boxes,[&](ViewBounds& box) {
                box = bounds(chunks[&box-boxes.data()]);
            });
            spatial.build(int(chunks.size()),[&](int i) { return boxes[i]; });
        } else {
            spatial.build(int(chunks.size()),[&](int i) {
                return size_t(i)<priorCount ? prior.bounds(i) : bounds(chunks[i]);
            });
        }
    }
    void partitionWorld() {
        overflow.clear();
        if (models.wire || !staticKey) return;
        auto reserve = [&](size_t bytes) {
            if (backend->reserveWorld(bytes)) return true;
            if (!other.staticKey) return false;
            dropOtherWorld();
            return backend->reserveWorld(bytes);
        };
        // A large, stationary MAP or selection is redrawn at every camera tick.
        // Try one contiguous allocation on roomy devices, retaining the usual
        // 64/32/16 MiB prefix and streamed tail if the request is rejected.
        const size_t bytesNeeded = vertices.size()*sizeof(Vertex);
        if (staticKey->denseSelection && bytesNeeded>(64u<<20) && bytesNeeded<=largeWorldLimit &&
            reserve(bytesNeeded)) {
            reservedVertices = vertices.size();
            residentEnd = int(vertices.size());
            return;
        }
        residentEnd = reserveWorldPrefix(vertices.size(),staticKey->large,[&](size_t bytes) {
            // Allow a few creations without replacing the resident buffer.
            // Never exceed the normal 64 MiB budget or require extra space.
            if (staticKey->large && !bspMarkers && bytes >= (4u<<20) &&
                bytes==vertices.size()*sizeof(Vertex) && bytes <= (62u<<20) &&
                reserve(bytes+(2u<<20))) {
                reservedVertices = (bytes+(2u<<20))/sizeof(Vertex);
                return true;
            }
            reservedVertices = bytes/sizeof(Vertex);
            return reserve(bytes);
        });
        if (residentEnd<0) { ready = false; residentEnd = 0; return; }
        if (vertices.size() <= size_t(residentEnd)) return;
        overflow.assign(vertices.begin()+residentEnd,vertices.end());
        vertices.resize(residentEnd);
    }
    const std::vector<Batch>& visibleBatches(QSize size) {
        QElapsedTimer clock;
        clock.start();
        frame.chunks = int(chunks.size());
        const float lensX=2*focal, lensY=-2*focal*size.width()/size.height();
        // Only the unmodified resident list can be reused. Selection tint
        // is applied separately on each frame, including stationary views.
        const bool reusable=cull && chunks.size()>=8 && !models.wire && !preview.id;
        if (reusable && lastVisibility && lastVisibility->lensX==lensX && lastVisibility->lensY==lensY &&
            lastVisibility->farClip==farZ && lastVisibility->view==world) {
            frame.culled=lastVisibility->culled;
            frame.visibilityMs=clock.nsecsElapsed()/1.e6;
            return tintVisible();
        }
        lastVisibility.reset();
        // A bit per chunk keeps source order without sorting every camera turn.
        if (cull && chunks.size() >= 8) {
            visibleMask.assign((chunks.size()+63)/64,0);
            frame.culled = frame.chunks;
            spatial.query(ViewFrustum(world,lensX,lensY,farZ),
                          [&](int i) {
                              visibleMask[i/64] |= quint64(1) << (i%64);
                              --frame.culled;
                          });
        }
        visible.clear();
        auto append = [&](const Batch& b) {
            if (!visible.empty()) {
                auto& last = visible.back();
                if (last.first+last.count == b.first && last.diffuse == b.diffuse && last.light == b.light &&
                    last.sky == b.sky && last.extra == b.extra) {
                    last.count += b.count;
                    return;
                }
            }
            visible.push_back(b);
        };
        if (singleRun && !chunks.empty()) {
            // Consecutive visible chunks of the same original batch form
            // one draw. Skip whole runs of bits without scanning each chunk.
            auto range=[&](size_t first,size_t last) {
                auto batch=chunks[first];
                batch.count=chunks[last].first+chunks[last].count-batch.first;
                append(batch);
            };
            if (!frame.culled) range(0,chunks.size()-1);
            else for (size_t w=0;w<visibleMask.size();++w) {
                for (auto bits=visibleMask[w];bits;) {
                    const int first=std::countr_zero(bits);
                    const int end=first+std::countr_one(bits>>first);
                    range(w*64+first,w*64+end-1);
                    bits=end==64 ? 0 : bits & (~quint64(0)<<end);
                }
            }
        } else if (frame.culled) {
            for (size_t w=0; w<visibleMask.size(); ++w)
                for (auto bits=visibleMask[w]; bits; bits &= bits-1)
                    append(chunks[w*64+std::countr_zero(bits)]);
        } else {
            for (const auto& b : chunks) append(b);
        }
        if (reusable) lastVisibility=Visibility{world,lensX,lensY,farZ,frame.culled};
        frame.visibilityMs = clock.nsecsElapsed()/1.e6;
        // Both atlases have identical UVs. Leave the saved batches pointing
        // at the primary slot and only resolve the current draw list.
        if (preview.useAlternate)
            for (auto& batch : visible)
                if (batch.light==preview.id) batch.light=preview.alternate;
        return tintVisible();
    }
    // Keep individual face lists shared. Holding the outer brush list would
    // force a full scene copy every time a train changes position.
    static constexpr qsizetype streamStride=64;
    static constexpr size_t maxStreamGroups=768;
    std::vector<qsizetype> visibleGroups;
    struct Terrain {
        // Prioritize the last visible groups, then retain recent ones if space permits.
        // A negative offset always falls back to the original clipped stream.
        std::vector<int> offsets;
        std::vector<qsizetype> groups;
        bool limited{};
        QVector3D eye;
        size_t submitted{}, exposed{};
        struct Row {
            QList<BrushSurface> faces;
            quint32 firstVertex{}, firstFace{};
        };
        // Stream the hot plane data in draw order. Texture names, UVs and
        // polygon allocations are only needed when preparing the buffer.
        struct Plane {
            QVector3D inward;
            float distance;
            quint32 vertices;
            int palette;
        };
        std::vector<Row> rows;
        std::vector<Plane> planes;
        std::vector<Batch> materials;
        int lastPalette{-1};
        QHash<QString,QImage> images;
    } terrain;
    BrushPass pass{BrushPass::Stream};
    bool checkedStatic{};

    void dropOtherWorld() {
        if (!other.staticKey && !olderBsp.staticKey) return;
        other = {};
        olderBsp = {};
        backend->dropOtherWorld();
    }

    bool switchLayout(const BrushScene& scene, RenderStyle style, bool large, int hidden) {
        if (sizeof(void*)<8 || !large || !staticKey || !staticKey->large ||
            !staticBytes || !overflow.empty() || staticKey->hiddenGroups!=hidden) return false;
        const auto outgoing = staticKey->style;
        if (bspMarkers) {
            // The caller has checked the material table and will validate
            // every other draw setting after the swap. On a portal miss,
            // rotate a second small saved row into the lookup slot.
            if (style!=RenderStyle::Shaded || outgoing!=style || !staticKey->fixedBspTextures ||
                staticKey->brushes.isSharedWith(scene.brushes)) return false;
            if (other.staticKey && !other.staticKey->brushes.isSharedWith(scene.brushes) &&
                backend->rotateBspWorld())
                std::swap(other,olderBsp);
            if (!backend->exchangeWorld(false)) return false;
            if (other.staticKey && !other.staticKey->brushes.isSharedWith(scene.brushes)) other = {};
            std::swap(static_cast<ResidentWorld&>(*this),other);
            highlights.clear();
            highlightKeys = {};
            return true;
        }
        if (outgoing==style) return false;
        const auto& before = staticKey->brushes;
        // Only textured faces may use the clipped copy. Other diagnostic
        // layouts must identify the exact same source geometry.
        const bool matches = style==RenderStyle::Textured ? coplanar.sameWorld(before,scene.brushes) :
            outgoing==RenderStyle::Textured ? coplanar.sameWorld(scene.brushes,before) :
            before.isSharedWith(scene.brushes);
        if (!matches) return false;
        // A brief wire inspection between two surface styles should not
        // evict the much larger clipped texture mesh. Rebuild in the line
        // slot and leave the texture slot intact until its full key check.
        if (outgoing==RenderStyle::Wireframe && style!=RenderStyle::Textured &&
            other.staticKey && other.staticKey->style==RenderStyle::Textured &&
            coplanar.sameWorld(scene.brushes,other.staticKey->brushes)) {
            static_cast<ResidentWorld&>(*this) = {};
            highlights.clear();
            highlightKeys = {};
            return true;
        }
        if (!backend->exchangeWorld(outgoing==RenderStyle::Wireframe)) return false;
        // When a third style replaces the older one, reuse its allocation.
        // Invalidate the entire layout so the next pass must upload it.
        if (other.staticKey && other.staticKey->style!=style) other = {};
        std::swap(static_cast<ResidentWorld&>(*this),other);
        // Selection intervals use line indices in one layout and triangle
        // offsets in the other, even when the selected keys are unchanged.
        highlightKeys = {};
        highlights.clear();
        return true;
    }

    // Marker vertices already contain the face colours and world positions.
    // A mixed frame can keep IDs on the marker vertices. Never merge across
    // a tint change or edit resident model batches using the white texture.
    void batchMarkers(bool vertexIds) {
        size_t kept = 0;
        for (size_t i = 0; i < models.draws.size(); ++i) {
            const auto& draw = models.draws[i];
            if (draw.marker && kept) {
                auto& last = models.draws[kept-1];
                if (last.marker && last.selectionTint == draw.selectionTint && last.view == draw.view) {
                    auto& run = models.batches[last.firstBatch];
                    const auto& next = models.batches[draw.firstBatch];
                    if (run.first + run.count == next.first) {
                        if (vertexIds) last.pickingColor.setW(-1);
                        run.count += next.count;
                        continue;
                    }
                }
            }
            if (kept != i) models.draws[kept] = draw;
            ++kept;
        }
        models.draws.resize(kept);
    }
    // Share the same eight samplers for a run of sprites. Keep each quad's
    // bounds intact for the exact compositor's screen-tile dependencies.
    bool bindAtlasPages(ModelGpuFrame& target) {
        auto& layers = target.overlays;
        // Atlas pages stay pinned until submission. Keep them in texture-ID
        // order across camera turns instead of creating another descriptor
        // set for every permutation between two transparent brush faces.
        if (!spritePages.empty() && spritePages.size()<=8 &&
            std::all_of(layers.begin(),layers.end(),[&](const auto& layer) {
                // A packed frame has a nonzero extent above the sampler bits.
                return !layer.batchSprite || target.vertices[layer.batch.first].b>=8;
            })) {
            std::array<unsigned,8> pages{};
            int count = 0;
            for (const auto& page : spritePages) pages[count++] = page.first;
            for (auto& layer : layers) {
                if (!layer.batchSprite) continue;
                auto& batch = layer.batch;
                const auto slot = std::find(pages.begin(),pages.end(),batch.diffuse)-pages.begin();
                Q_ASSERT(slot<count);
                target.vertices[batch.first].b += float(slot);
                batch.diffuse = pages[0];
                std::copy(pages.begin()+1,pages.end(),batch.extra.begin());
                layer.batchSprite = false;
            }
            return true;
        }
        return false;
    }
    void batchSprites() {
        auto& layers = models.overlays;
        if (std::none_of(layers.begin(),layers.end(),[](const auto& b) { return b.batchSprite; }) ||
            bindAtlasPages(models)) return;
        for (size_t i=0; i<layers.size();) {
            auto& first = layers[i];
            if (!first.batchSprite) { ++i; continue; }
            const auto start = i++;
            auto& extra = first.batch.extra;
            while (i < layers.size() && layers[i].batchSprite) {
                const auto& batch = layers[i].batch;
                if (batch.diffuse != first.batch.diffuse) {
                    size_t slot = 0;
                    while (slot < extra.size() && extra[slot] && extra[slot] != batch.diffuse) ++slot;
                    if (slot == extra.size()) break;
                    extra[slot] = batch.diffuse;
                    models.vertices[batch.first].b += float(slot+1);
                }
                ++i;
            }
            if (extra[0]) {
                for (size_t j=start+1; j<i; ++j) {
                    layers[j].batch.diffuse = first.batch.diffuse;
                    layers[j].batch.extra = extra;
                }
            }
        }
    }
    void finishUpload(qsizetype bytes) {
        if (pass == BrushPass::Reuse) return;
        if (!bytes || pass!=BrushPass::Upload || !overflow.empty()) dropOtherWorld();
        staticBytes = 0;
        staticBatches.clear();
        if (pass == BrushPass::Upload && bytes > 0) {
            staticBytes = bytes;
            staticBatches.swap(batches);
            std::vector<Vertex>().swap(vertices);
            std::vector<quint32>().swap(models.wallIndices);
        } else if (!checkedStatic) staticKey.reset();
    }
    auto retireSprite(std::list<SpriteTexture>::iterator it) {
        if (it->cell>=0) {
            auto page = spritePages.find(it->id);
            page->second.reset(it->cell);
            if (page->second.none()) {
                spritePages.erase(page);
                backend->releaseTexture(it->id);
                cacheBytes -= pageBytes;
                spriteBytes -= pageBytes;
            }
        } else backend->releaseTexture(it->id);
        cacheBytes -= it->bytes;
        spriteBytes -= it->bytes;
        spriteFrames.remove(it->key);
        return spriteLru.erase(it);
    }
    unsigned spriteTexture(const std::shared_ptr<const spr::Sprite>& asset, int index, bool atlas, int& cell, unsigned timeline) {
        const SpriteKey key{asset.get(),index};
        if (const auto found = spriteFrames.constFind(key); found != spriteFrames.cend()) {
            auto it = found.value();
            if (it->used != spriteEpoch) {
                spriteLru.splice(spriteLru.end(),spriteLru,it);
                it->used = spriteEpoch;
            }
            cell = it->cell;
            return it->id;
        }
        const auto size = asset->frames[index].size;
        // Preserve the single-frame decode limit. A size cap alone does not
        // bound descriptor and allocation overhead for thousands of tiny frames.
        if (qint64((size.width()+3)&~3)*size.height() > (16ll<<20)) return 0;
        auto& prepared = preparedSprites[timeline%preparedSprites.size()];
        auto rgba = prepared.key==key ? std::move(prepared.image) : QImage{};
        if (rgba.isNull()) rgba = asset->image(index).convertToFormat(QImage::Format_RGBA8888);
        if (rgba.isNull()) return 0;
        // Charge the full page up front. Reuse holes without replacing any
        // frame still in the LRU, including quads queued for this submission.
        if (atlas && size.width()<=spriteCell && size.height()<=spriteCell &&
            size.width()*size.height()>=4096 && spriteLru.size()<4096) {
            auto page = std::find_if(spritePages.begin(),spritePages.end(),
                [](const auto& item) { return !item.second.all(); });
            // A full page need not be evicted to fit a single new frame.
            // Current-epoch nodes are pinned at the back of the list.
            if (page==spritePages.end() && !spritePages.empty() && spriteBytes+pageBytes>textureLimit()/2) {
                for (auto it=spriteLru.begin(); it!=spriteLru.end() && it->used!=spriteEpoch; ++it) {
                    if (it->cell<0) continue;
                    page = spritePages.find(it->id);
                    retireSprite(it); // All pages were full, so this one remains live.
                    break;
                }
            }
            const bool create = page==spritePages.end();
            if (!create || spriteBytes+pageBytes<=textureLimit()/2) {
                int free = 0;
                if (!create) while (page->second.test(free)) ++free;
                if (auto id = backend->uploadSpriteCell(create ? 0 : page->first,free,rgba)) {
                    if (create) {
                        cacheBytes += pageBytes;
                        spriteBytes += pageBytes;
                    }
                    cell = free;
                    spritePages[id].set(cell);
                    spriteLru.push_back({key,asset,id,0,spriteEpoch,cell});
                    spriteFrames.insert(key,std::prev(spriteLru.end()));
                    return id;
                }
            }
        }
        const auto id = backend->colorTexture(rgba);
        if (!id) return 0;
        const qsizetype bytes = qsizetype(size.width())*size.height()*4 + backend->mipBytes(id);
        while (spriteBytes+bytes > textureLimit()/2 || spriteLru.size() >= 4096) {
            if (spriteLru.empty() || spriteLru.front().used == spriteEpoch) {
                backend->releaseTexture(id);
                return 0;
            }
            retireSprite(spriteLru.begin());
        }
        spriteLru.push_back({key,asset,id,bytes,spriteEpoch});
        spriteFrames.insert(key,std::prev(spriteLru.end()));
        spriteBytes += bytes;
        cacheBytes += bytes;
        return id;
    }
    unsigned diffuseTexture(const QImage& image) {
        auto& entry = textures[image.cacheKey()];
        entry.lastFrame=spriteEpoch;
        if (!entry.id) {
            // The Vulkan backend can upload the editor's native little-endian
            // ARGB32 storage. The comparison backend requires RGBA.
            const bool native = vulkan && Q_BYTE_ORDER == Q_LITTLE_ENDIAN &&
                image.format() == QImage::Format_ARGB32 && image.bytesPerLine() == image.width()*4;
            const bool indexed = vulkan && Q_BYTE_ORDER == Q_LITTLE_ENDIAN && image.format()==QImage::Format_Indexed8;
            const auto rgba = native ? image : image.convertToFormat(indexed ? QImage::Format_ARGB32 : QImage::Format_RGBA8888);
            entry.bytes = rgba.sizeInBytes();
            entry.id = backend->colorTexture(rgba);
            if (entry.id) entry.bytes += backend->mipBytes(entry.id);
            if (!entry.id) ready = false;
            cacheBytes += entry.bytes;
        }
        return entry.id;
    }
    void clearGeometry(bool clearModels = true) {
        lastVisibility.reset();
        dropOtherWorld();
        if (preview.id) {
            backend->releaseTexture(preview.id);
            if (preview.alternate) backend->releaseTexture(preview.alternate);
            cacheBytes -= qsizetype(preview.width)*preview.height*rgba32fBytes*(preview.alternate ? 2 : 1);
        }
        preview = {};
        terrain = {};
        models.terrainUpload = std::vector<CompactWorldVertex>();
        if (clearModels) clearModelGeometry();
        overflow = std::vector<Vertex>();
        models.wallIndices.clear();
        wireEffects = std::vector<WireEffect>();
        wireOffsets = {};
        wireDepth = {};
        paintGuides = {};
        staticKey.reset();
        staticBatches.clear();
        staticBytes = 0;
    }
    QSet<unsigned> residentModelIds() const {
        QSet<unsigned> ids;
        for (size_t i=0; i<residentBatches; ++i) {
            const auto& batch = models.batches[i];
            ids.insert(batch.diffuse);
            for (auto id : batch.extra) if (id) ids.insert(id);
        }
        return ids;
    }
    // WAD reloads can replace individual pixel buffers without changing the
    // document. Retire keys that disappeared, retaining aliases and unchanged
    // materials. This runs before any geometry for the new key is submitted.
    void retireMaterials(const QHash<QString,QImage>& current) {
        if (!staticKey || staticKey->textures.isSharedWith(current)) return;
        terrain = {};
        models.terrainUpload = std::vector<CompactWorldVertex>();
        QSet<qint64> retained;
        retained.reserve(current.size());
        for (const auto& image : current) retained.insert(image.cacheKey());
        const auto residentIds = residentModelIds();
        for (const auto& image : std::as_const(staticKey->textures)) {
            const auto key = image.cacheKey();
            if (retained.contains(key)) continue;
            const auto it = textures.find(key);
            if (it == textures.end()) continue;
            if (residentBatches && residentIds.contains(it->id)) clearModelGeometry();
            backend->releaseTexture(it->id);
            cacheBytes -= it->bytes;
            textures.erase(it);
        }
    }
    void trimVulkanCache(qsizetype limit) {
        // Read last frame's actual draws before begin() resets the transient batches.
        QSet<unsigned> active;
        auto pin=[&](const Batch& batch) {
            active.insert(batch.diffuse);
            for (auto id : batch.extra) if (id) active.insert(id);
            active.insert(batch.light);
        };
        if (pass==BrushPass::Stream) for (const auto& batch : batches) pin(batch);
        for (const auto& batch : staticBatches) pin(batch);
        for (const auto& batch : other.staticBatches) pin(batch);
        for (const auto& batch : olderBsp.staticBatches) pin(batch);
        for (const auto& batch : terrain.materials) pin(batch);
        for (const auto& draw : models.draws)
            for (int i = draw.firstBatch; i < draw.endBatch; ++i) {
                active.insert(models.batches[i].diffuse);
                for (auto id : models.batches[i].extra) if (id) active.insert(id);
            }
        for (const auto& overlay : models.overlays) {
            active.insert(overlay.batch.diffuse);
            for (auto id : overlay.batch.extra) if (id) active.insert(id);
        }

        // The resident prefix includes invisible poses. Keep it across world
        // and lightmap evictions unless a referenced material actually goes.
        const auto residentIds = residentModelIds();
        // Drop the least recently requested unbound images first. A cold
        // texture from a previous view need not invalidate either world.
        std::vector<std::pair<quint64,qint64>> cold;
        for (auto it=textures.cbegin();it!=textures.cend();++it)
            if (!active.contains(it->id)) cold.emplace_back(it->lastFrame,it.key());
        std::sort(cold.begin(),cold.end());
        auto retire=[&](const DiffuseTexture& entry) {
            if (residentBatches && residentIds.contains(entry.id)) clearModelGeometry();
            backend->releaseTexture(entry.id);
            cacheBytes-=entry.bytes;
        };
        for (const auto& item : cold) {
            if (cacheBytes<=limit) return;
            retire(textures.take(item.second));
        }
        if (cacheBytes<=limit) return;
        std::erase_if(lights,[&](const auto& item) {
            if (cacheBytes<=limit || active.contains(item.second.id)) return false;
            releaseLight(item.second);
            return true;
        });
        if (cacheBytes<=limit) return;
        // The live set itself exceeds the budget. Invalidate its references
        // before releasing any image still named by a stored batch.
        clearGeometry(false);
        textures.removeIf([&](auto it) {
            if (cacheBytes<=limit) return false;
            retire(it.value());
            return true;
        });
        std::erase_if(lights,[&](const auto& item) {
            if (cacheBytes<=limit) return false;
            releaseLight(item.second);
            return true;
        });
    }
    void clearCache() {
        clearGeometry();
        while (!spriteLru.empty()) retireSprite(spriteLru.begin());
        for (const auto& entry : textures)
            backend->releaseTexture(entry.id);
        for (auto& item : lights)
            releaseLight(item.second);
        if (ambientLight) backend->releaseTexture(std::exchange(ambientLight,0));
        textures.clear();
        lights.clear();
        cacheBytes = 0;
    }
    void clearModelGeometry() {
        residentPoses.clear();
        models.posePatches.clear();
        residentVertices = residentBatches = models.uploadedVertices = 0;
        residentIndices = models.uploadedIndices = 0;
        models.actorIndices.clear();
        models.vertices.clear();
        models.batches.clear();
    }
};
WalkGpu::WalkGpu(BrushApi api) : state(std::make_unique<State>()) {
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
    if (api == BrushApi::Direct3D11) {
        state->backend = std::make_unique<BrushD3d11>();
        return;
    }
#else
    Q_UNUSED(api);
#endif
    state->vulkan = true;
    state->backend = makeVulkanBrushBackend();
}
WalkGpu::~WalkGpu() = default;

CoplanarFaces& WalkGpu::coplanarFaces() { return state->coplanar; }

WalkGpu::WireDepth& WalkGpu::wireDepth() { return state->wireDepth; }
WalkGpu::PaintGuides& WalkGpu::paintGuides() { return state->paintGuides; }
void WalkGpu::stagePaintDots(std::vector<PaintDot> dots) {
    state->models.paintDotCount = state->paintGuides.count;
    state->models.paintDots = std::move(dots);
}
bool WalkGpu::presentingPaint() const { return !state->paintWindow.isNull(); }
void WalkGpu::presentPaint(const QImage& guides) {
    auto& s = *state;
    if (s.paintWindow)
        s.backend->configurePresentation(s.paintWindow,s.paintArea,s.paintClip,
            guides.convertToFormat(QImage::Format_RGBA8888_Premultiplied));
}
void WalkGpu::densePaint(bool mask, const QImage* replacement) {
    auto& s = *state;
    s.models.paintMask = mask;
    if (replacement) {
        s.paintDiffuse = s.diffuseTexture(*replacement);
        s.models.paintUv = {1.f/replacement->width(),1.f/replacement->height(),s.filter ? .5f : 0.f,0};
    }
}
void WalkGpu::discardDocument() {
    state->wireDepth = {};
    state->paintGuides = {};
    state->fillSource = {};
    state->fillKeys = {};
    state->fillCount = 0;
    auto& s = *state;
    s.coplanar = {};
    // These arrays belong to the old document, not the Vulkan device.
    std::vector<StreamGroup>().swap(s.streamGroups);
    std::vector<StreamGroup>().swap(s.streamBlocks);
    std::vector<qsizetype>().swap(s.visibleGroups);
    s.groupsChecked=false;
    s.coldBounds.clear();
    s.nextModelBudget = s.refinementFrames = 0;
    s.modelPending = false;
    // Keep the device, window, pipelines and size-dependent targets.
    s.backend->discardGeometry();
    s.clearCache();
    s.models = {};
    s.quietActorFrames = s.quietStreamFrames = 0;
    s.stagedSprites = {};
    s.preparedSprites.fill({});
    s.poseRun = {};
    std::vector<ModelGpuDraw>().swap(s.grouped);
    std::vector<size_t>().swap(s.offsets);
    std::vector<int>().swap(s.usedBatches);
    s.pendingMarkers = std::vector<State::PendingMarker>();
    s.markerVertices = std::vector<Vertex>();
    s.modelBatches.clear();
    s.poseSources.clear();
    s.overlayDepth = {};
    s.walk = WalkBatch{};
    s.spatial = {};
    s.ranges = {};
    s.highlightKeys = {};
    s.highlights = std::vector<State::Interval>();
    s.compositedBrushes = {};
    s.toolFaces = std::vector<ToolFace>();
    s.toolOffsets = std::vector<size_t>();
    s.vertices = std::vector<Vertex>();
    s.packedWorld.reset();
    s.mappedWorld=nullptr;
    s.compactUpload=nullptr;
    s.batches = std::vector<Batch>();
    s.staticBatches = std::vector<Batch>();
    s.chunks = std::vector<Batch>();
    s.visibleMask = std::vector<quint64>();
    s.visible = std::vector<Batch>();
    s.tinted = std::vector<Batch>();
    s.pass = BrushPass::Stream;
    s.uploadAtlas = false;
}
std::shared_ptr<VulkanRayDevice> WalkGpu::rayDevice() {
    return state->backend->rayDevice();
}
void WalkGpu::configurePresentation(QWindow* parent, const QRect& area, const QRegion& mask) {
    configurePresentation(parent,area,mask,{});
}
void WalkGpu::configurePresentation(QWindow* parent, const QRect& area, const QRegion& mask, const QImage& guides) {
    state->paintWindow = guides.isNull() ? parent : nullptr;
    state->paintArea = area;
    state->paintClip = mask;
    state->backend->configurePresentation(parent, area, mask, guides);
}
bool WalkGpu::compactPresentation() {
    return state->backend->compactPresentation();
}
bool WalkGpu::presented() const {
    return state->backend->presented();
}
void WalkGpu::setDisplayBlending(bool enabled) {
    state->models.displayBlending = enabled;
}
void WalkGpu::profile(bool enabled, bool largeCache) {
    state->allowLarge = state->vulkan && largeCache;
    state->backend->profile(enabled);
}
void WalkGpu::limitModelUploads(qsizetype bytes) { state->nextModelBudget = bytes; }
bool WalkGpu::modelUploadsPending() const { return state->modelPending; }
ViewFrameStats WalkGpu::stats() const {
    auto out = state->backend->stats();
    out.chunks = state->frame.chunks;
    out.culled = state->frame.culled;
    out.visibilityMs = state->frame.visibilityMs;
    out.textureCache = state->cacheBytes;
    out.models = state->frame.models;
    out.visibleModels = state->frame.visibleModels;
    out.worldTriangles = state->models.wire ? 0 : int(state->staticBytes / sizeof(Vertex) / 3);
    return out;
}
hardware::Device WalkGpu::hardwareDevice() const { return state->backend->hardwareDevice(); }
QString WalkGpu::device() const { return state->device; }
bool WalkGpu::isVulkan() const { return state->vulkan; }
QList<float>& WalkGpu::overlayDepth() { return state->overlayDepth; }
WalkBatch& WalkGpu::walkBatch() { return state->walk; }
BrushTextureStats WalkGpu::textureStats() const {
    return state->backend->textureStats();
}
qsizetype WalkGpu::lastReadbackBytes() const {
    return state->backend->lastReadbackBytes();
}
qsizetype WalkGpu::staticBufferBytes() const {
    return state->backend && state->backend->compactWorld()
        ? state->staticBytes/sizeof(Vertex)*sizeof(CompactWorldVertex) : state->staticBytes;
}
std::span<const SceneBrush> WalkGpu::changedWorldBrushes() const {
    const auto& s = *state;
    if (s.changedBrush<0 || s.models.wire) return {};
    return {s.pendingWorld.constData()+s.changedBrush,
            s.appendStart>=0 ? size_t(s.pendingWorld.size()-s.changedBrush) : size_t(s.changedCount)};
}
const QList<qsizetype>& WalkGpu::compositedBrushes() const { return state->compositedBrushes; }
std::span<const WalkGpu::ToolFace> WalkGpu::toolFaces(qsizetype brush) const {
    const auto& s = *state;
    if (brush < 0 || size_t(brush)+1 >= s.toolOffsets.size()) return {};
    const auto first = s.toolOffsets[brush];
    return std::span<const ToolFace>(s.toolFaces).subspan(first, s.toolOffsets[brush+1]-first);
}
bool WalkGpu::begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid) {
    auto& s = *state;
    if (s.attempted && !s.ready)
        return false;
    const bool first = !s.attempted;
    s.nativeSky = false;
    s.focal = focal;
    s.viewport = size;
    s.cull = false;
    // Do not retain a large set after selection display has been disabled.
    if (!s.highlightActive) s.highlightKeys = {};
    s.highlightActive = false;
    s.frame = {};
    ++s.spriteEpoch;
    s.spriteSlots.fill({});
    s.preparedSprites.fill({});
    for (auto it=s.spriteLru.begin(); it!=s.spriteLru.end();) {
        if (it->owner.expired()) it = s.retireSprite(it);
        else ++it;
    }
    const auto limit = s.residencyLimit();
    if (s.vulkan && s.filter == filter && !first) {
        while (!s.spriteLru.empty() && (s.spriteBytes > s.textureLimit()/2 || s.cacheBytes > limit))
            s.retireSprite(s.spriteLru.begin());
        if (s.cacheBytes > limit) s.trimVulkanCache(limit);
    }
    s.poseSources.clear();
    if (std::any_of(s.residentPoses.begin(), s.residentPoses.end(),
                    [](const auto& entry) { return entry.second.mesh.expired(); }))
        s.clearModelGeometry();
    s.models.batches.resize(s.residentBatches);
    s.models.vertices.resize(s.residentVertices);
    s.models.wire = false;
    s.models.wireFillCount = 0;
    s.models.flatFacePaint = false;
    s.models.paintMask = false;
    s.models.paintDotCount = 0;
    s.models.paintDots.clear();
    s.models.paintUv = {};
    s.paintDiffuse = 0;
    s.models.liveTerrain = false;
    s.indexedWalk = false;
    s.models.wallIndices.clear();
    s.models.shadeWorld = false;
    s.models.actorIndices.resize(s.residentIndices);
    s.models.hasInstances = false;
    s.models.draws.clear();
    s.poseRun = {};
    s.pendingMarkers.clear();
    s.markerVertices.clear();
    s.models.overlays.clear();
    s.stagedSprites.overlays.clear();
    s.stagedSprites.vertices.clear();
    s.modelBatches.clear();
    // A cancelled frame may already have changed the CPU pose.
    if (!s.models.posePatches.empty()) {
        s.models.uploadedVertices = 0;
        s.models.posePatches.clear();
    }
    s.vertices.clear();
    s.packedWorld.reset();
    s.mappedWorld = nullptr;
    s.compactUpload = nullptr;
    s.largeVertexCount = 0;
    s.batches.clear();
    s.previewDraws.clear();
    s.pass = BrushPass::Stream;
    s.uploadAtlas = false;
    s.checkedStatic = false;
    s.changedBrush = -1;
    s.changedCount = 0;
    s.appendStart = -1;
    s.pendingWorld = {};
    s.models.worldPatchFirst = -1;
    s.models.indexPatchFirst = -1;
    s.models.reserveWire = false;
    s.attempted = true;
    if (s.filter != filter || s.cacheBytes > limit) s.clearCache();
    s.filter = filter;
    s.ready = s.backend->begin(size, focal, filter, masked, gridStep, uvGrid);
    s.refinementFrames = s.modelPending ? s.refinementFrames + 1 : 0;
    s.modelPending = false;
    s.modelUploaded = 0;
    s.modelBudget = std::exchange(s.nextModelBudget,0);
    // A bounded retry count also handles a shrinking heap or a working set
    // larger than the cache. Never leave a stationary view repainting forever.
    if (!s.ready || s.refinementFrames>=32 || s.residencyLimit()<=2*textureCacheLimit)
        s.modelBudget = 0;
    if (s.ready && first) s.device = s.backend->deviceName();
    return s.ready;
}
void WalkGpu::noteStreamGroup(qsizetype group) {
    // Bound row metadata even when most faces are ineligible. The upload
    // separately enforces the original vertex-count ceiling.
    if (state->visibleGroups.size()<State::maxStreamGroups) state->visibleGroups.push_back(group);
}

bool WalkGpu::prepareLiveTerrain(const BrushScene& scene, const EditorCamera& camera,
                                 const QHash<QString,QImage>& textures, bool grouped) {
    auto& s = *state;
    if (s.bspMarkers) return false;
    const bool limited=!s.backend->largeHeap();
    // On the small tier only use a bounded window, and only if headroom
    // can be measured. Never pin a full material archive under pressure.
    if (limited && (!grouped || s.backend->freeTextureHeap()<(64ll<<20) ||
                    s.cacheBytes>s.textureLimit()/2)) return false;
    auto& cache = s.terrain;
    auto& frame = s.models;
    const auto stride=State::streamStride;
    bool rebuild=!cache.images.isSharedWith(textures);
    if (grouped) {
        if (sizeof(void*)<8 || s.visibleGroups.size()<32 || camera.transparentToolTextures ||
            (!limited && s.textureLimit()<=textureCacheLimit)) return false;
        rebuild |= cache.limited!=limited || cache.offsets.size()!=s.streamGroups.size() ||
                   (cache.exposed>=1024 && cache.exposed*2>cache.submitted);
        if (!rebuild) {
            // Reuse overlapping windows. Never rely on the old visibility
            // decision for drawing or drop newly visible geometry.
            size_t hits=0;
            for (auto group : s.visibleGroups) hits+=cache.offsets[group]>=0;
            rebuild=hits*2<s.visibleGroups.size();
        }
    } else {
        rebuild |= !cache.offsets.empty() || cache.rows.size()!=size_t(scene.brushes.size());
    }
    if (rebuild) {
        // Avoid preloading a large WAD when only a few of its faces are visible.
        qsizetype bytes = 0;
        for (const auto& image : textures) {
            bytes += qsizetype(image.width())*image.height()*4;
            if (bytes>(limited ? (8ll<<20) : textureCacheLimit)) return false;
        }
        // Fill the new window first. Reuse spare rows for recent turns,
        // without widening the current view or changing its draw order.
        auto recent=std::move(cache.groups);
        cache = {};
        cache.images = textures;
        cache.eye=camera.eye;
        cache.limited=limited;
        if (grouped) {
            cache.offsets.assign(s.streamGroups.size(),-1);
            auto include=[&](qsizetype group) {
                if (size_t(group)>=cache.offsets.size() || cache.offsets[group]>=0 ||
                    cache.groups.size()>=State::maxStreamGroups) return;
                cache.offsets[group]=int(cache.groups.size()*stride);
                cache.groups.push_back(group);
            };
            for (auto group : s.visibleGroups) include(group);
            if (!limited) for (auto group : recent) include(group);
            cache.rows.resize(cache.groups.size()*stride);
        } else cache.rows.resize(scene.brushes.size());
        auto& vertices = frame.terrainUpload;
        vertices.clear();
        // Retain the old maximum vertex count even with 36-byte vertices.
        const size_t limit=limited ? (8u<<20)/sizeof(CompactWorldVertex) :
            (sizeof(void*)==8 ? 64u<<20 : 16u<<20)/sizeof(Vertex);
        // Keep texture slots stable across turns, even when faces disappear.
        // Only ordinary, textured worldspawn surfaces enter the fixed buffer.
        std::array<unsigned,8> ids{};
        int slotsUsed = 0;
        if (grouped) {
            vertices.reserve(std::min(limit,cache.rows.size()*24));
            cache.planes.reserve(cache.rows.size()*6);
        }
        // Keep the slot lookup local to this upload. A palette rollover
        // or material change always performs a fresh lookup.
        const QString* previous=nullptr;
        int slot=0, width=0, height=0;
        for (size_t j=0;j<cache.rows.size();++j) {
            const auto i=grouped ? cache.groups[j/stride]*stride+qsizetype(j%stride) : qsizetype(j);
            if (vertices.size()+3>limit) break;
            if (i>=scene.brushes.size()) continue; // A partial last group may precede retained groups.
            const auto& solid = scene.brushes[i];
            if (solid.entity || solid.renderMode || solid.faces.empty()) continue;
            auto& row = cache.rows[j];
            row.firstVertex = quint32(vertices.size());
            const auto start = cache.planes.size();
            for (const auto& face : solid.faces) {
                if (face.vertices.size()<3 || vertices.size()+face.vertices.size()>limit) break;
                // Leave the back of distant solids out of this upload. Keep
                // enough plane data to detect a newly exposed face on a move.
                if (grouped && QVector3D::dotProduct(face.inward,camera.eye)>face.distance+8.f) {
                    cache.planes.push_back({face.inward,face.distance,0,-1});
                    continue;
                }
                if (!previous || *previous!=face.texture) {
                    const auto name=face.texture.toUpper();
                    auto image=textures.constFind(name);
                    if (name.startsWith('+') || name.startsWith('!') || isTransparentToolTexture(name) ||
                        image==textures.cend() || image->isNull()) break;
                    const auto id=s.diffuseTexture(*image);
                    slot=0;
                    while (slot<slotsUsed && ids[slot]!=id) ++slot;
                    if (slot==int(ids.size())) slot=slotsUsed=0;
                    if (slot==slotsUsed) {
                        ids[slotsUsed++]=id;
                        if (!slot) cache.materials.push_back({id,s.white,0,0});
                        else cache.materials.back().extra[slot-1]=id;
                    }
                    previous=&face.texture;
                    width=image->width();
                    height=image->height();
                }
                cache.planes.push_back({face.inward,face.distance,quint32(face.vertices.size()),
                                        int(cache.materials.size())-1});
                const float offset = s.filter ? .5f : 0.f;
                for (auto p : face.vertices) {
                    const auto u = QVector3D::dotProduct(p,face.u)+face.shift.x();
                    const auto v = QVector3D::dotProduct(p,face.v)+face.shift.y();
                    vertices.push_back({p.x(),p.y(),p.z(),float(u+offset)/width,
                                        float(v+offset)/height,0,quint8(slot),0,1,0,0,0});
                }
            }
            if (cache.planes.size()-start==size_t(solid.faces.size())) {
                row.faces = solid.faces;
                row.firstFace = quint32(start);
            } else {
                vertices.resize(row.firstVertex);
                cache.planes.resize(start);
            }
        }
        if (vertices.empty()) cache.planes.clear();
    }
    if (cache.planes.empty()) return false;
    cache.lastPalette = -1;
    cache.submitted=cache.exposed=0;
    const auto r = camera.right(), f = camera.forward();
    frame.terrainView.setRow(0,QVector4D(r,camera.eye.x()));
    frame.terrainView.setRow(1,QVector4D(QVector3D::crossProduct(r,f),camera.eye.y()));
    frame.terrainView.setRow(2,QVector4D(f,camera.eye.z()));
    frame.liveTerrain = true;
    return true;
}

bool WalkGpu::submitTerrain(qsizetype index, const SceneBrush& solid, QVector3D eye) {
    auto& s = *state;
    auto& cache = s.terrain;
    if (!s.models.liveTerrain) return false;
    if (!cache.offsets.empty()) {
        if (size_t(index)/State::streamStride>=cache.offsets.size()) return false;
        const int base=cache.offsets[index/State::streamStride];
        if (base<0) return false;
        index=base+index%State::streamStride;
    }
    if (size_t(index)>=cache.rows.size()) return false;
    const auto& row = cache.rows[index];
    if (row.faces.isEmpty() || !row.faces.isSharedWith(solid.faces)) return false;
    auto& indices = s.models.wallIndices;
    auto first = row.firstVertex;
    const auto end = row.firstFace + quint32(row.faces.size());
    // Check before appending any indices so fallback draws the whole solid once.
    if (!cache.offsets.empty() && cache.eye!=eye) {
        ++cache.submitted;
        for (auto i=row.firstFace;i<end;++i) {
            const auto& face=cache.planes[i];
            if (!face.vertices && QVector3D::dotProduct(face.inward,eye)<=face.distance+.01f) {
                ++cache.exposed;
                return false;
            }
        }
    }
    for (auto i=row.firstFace; i<end; ++i) {
        const auto& face = cache.planes[i];
        const auto base = first;
        first += face.vertices;
        if (!face.vertices || QVector3D::dotProduct(face.inward,eye)>face.distance+.01f) continue;
        if (s.batches.empty() || cache.lastPalette!=face.palette || !s.batches.back().terrain) {
            cache.lastPalette = face.palette;
            auto& batch = s.batches.emplace_back(cache.materials[face.palette]);
            batch.terrain = true;
            batch.first = int(indices.size());
        }
        for (quint32 j=base+2;j<first;++j) {
            indices.push_back(base);
            indices.push_back(j-1);
            indices.push_back(j);
        }
        s.batches.back().count = int(indices.size())-s.batches.back().first;
    }
    return true;
}

qsizetype WalkGpu::previewTexelBudget(const BrushScene& scene, bool deferredSky, bool tools) const {
    const auto& s=*state;
    if (!s.vulkan || s.bspMarkers || sizeof(void*)<8 || !s.backend->largeHeap()) return 0;
    size_t vertices=0;
    for (const auto& brush : scene.brushes) {
        if (brush.renderMode) return 0;
        for (const auto& face : brush.faces) {
            if (face.vertices.size()<3) continue;
            vertices+=size_t(face.vertices.size()-2)*3;
            if (vertices>denseBufferLimit/sizeof(Vertex) || face.texture.startsWith('+') ||
                (deferredSky && face.texture.compare("SKY",Qt::CaseInsensitive)==0) ||
                (tools && isTransparentToolTexture(face.texture.toUpper()))) return 0;
        }
    }
    return (s.textureLimit()-s.cacheBytes)/rgba32fBytes;
}

WalkGpu::BrushPass WalkGpu::prepareLitBrushes(const BrushScene& scene, const EditorCamera& camera,
                                             const QHash<QString,QImage>& textures, RenderStyle style) {
    auto& s=*state;
    auto& p=s.preview;
    auto& lights=*camera.lighting;
    if (!s.vulkan || s.bspMarkers || sizeof(void*)<8 || !camera.largeCache || !s.backend->largeHeap() ||
        !lights.hasSurfaceLighting() || lights.hardwareFailed() ||
        (style==RenderStyle::RayLighting && !lights.hardwareShadows())) return BrushPass::Stream;
    const bool deferredSky=camera.dynamicSky && !s.nativeSky;
    if (p.tools!=camera.transparentToolTextures || p.deferredSky!=deferredSky ||
        !p.brushes.isSharedWith(scene.brushes) || !p.job) {
        // Both resident slots can reference the outgoing texture. Drop their
        // draw lists before releasing it, even when a new atlas won't fit.
        if (p.id) s.clearGeometry();
        p.brushes=scene.brushes;
        p.job=lights.previewId();
        p.revision=lights.revision();
        p.primaryRay=style==RenderStyle::RayLighting;
        p.tools=camera.transparentToolTextures;
        p.deferredSky=deferredSky;
        WalkLightmap atlas;
        std::vector<WalkLighting::AtlasTile> tiles;
        const auto budget=previewTexelBudget(scene,deferredSky,p.tools);
        if (budget<=0 || !lights.bakePreview(scene,atlas,tiles,budget))
            return BrushPass::Stream;
        p.id=s.backend->lightTexture(atlas);
        if (!p.id) return BrushPass::Stream;
        p.width=atlas.width;
        p.height=atlas.height;
        p.tiles=std::move(tiles);
        s.cacheBytes+=atlas.colors.size()*rgba32fBytes;
    } else if (p.id) {
        // Only a switch between direct and ray previews can claim a second
        // slot. Keep the original single-atlas path on constrained devices.
        const bool alternate = p.primaryRay!=(style==RenderStyle::RayLighting);
        const auto cost = qsizetype(p.width)*p.height*rgba32fBytes;
        const bool add = alternate && !p.alternate && cost<=(32<<20) &&
                         s.cacheBytes+cost<=std::min(s.textureLimit(),s.residencyLimit())*3/4;
        p.useAlternate=alternate && (p.alternate || add);
        auto& job=p.useAlternate ? p.alternateJob : p.job;
        auto& revision=p.useAlternate ? p.alternateRevision : p.revision;
        if (job!=lights.previewId() || revision!=lights.revision()) {
            WalkLightmap atlas;
            std::vector<WalkLighting::AtlasTile> tiles;
            if (!lights.bakePreview(scene,atlas,tiles) || atlas.width!=p.width || atlas.height!=p.height) {
                s.clearGeometry();
                return BrushPass::Stream;
            }
            if (add) {
                p.alternate=s.backend->lightTexture(atlas);
                if (p.alternate) s.cacheBytes+=cost;
                else p.useAlternate=false;
            }
            if ((!add || !p.alternate) &&
                !s.backend->updateLightTexture(p.useAlternate ? p.alternate : p.id,atlas)) {
                s.clearGeometry();
                return BrushPass::Stream;
            }
            (p.useAlternate ? p.alternateJob : p.job)=lights.previewId();
            (p.useAlternate ? p.alternateRevision : p.revision)=lights.revision();
        }
    }
    if (!p.id) return BrushPass::Stream; // Remember rejected layouts, too.
    const auto pass=prepareStaticBrushes(scene,camera,textures,style,0,-1,true);
    s.uploadAtlas=pass==BrushPass::Upload;
    p.next=0;
    return pass;
}

WalkGpu::BrushPass WalkGpu::prepareStaticBrushes(const BrushScene& scene, const EditorCamera& camera,
                                                 const QHash<QString, QImage>& textures, RenderStyle style,
                                                 int hiddenGroups, int selectedBspEntity, bool denseSelection) {
    auto& s = *state;
    s.checkedStatic = true;
    // Static Vulkan MAP geometry has no baked lighting. Shaded and
    // textured passes differ only in whether the shader applies face shade.
    const bool shaded = s.vulkan && !s.bspMarkers && style==RenderStyle::Shaded;
    if (shaded) style = RenderStyle::Textured;
    // The BSP viewer displays the named + texture as-is, unlike animated MAP previews.
    const bool large = s.vulkan && camera.largeCache && s.backend->largeHeap();
    if (camera.patchOnly && (!large || !s.staticBytes || !s.staticKey || s.staticKey->style!=style ||
                             hiddenGroups || s.bspMarkers)) return BrushPass::Stream;
    s.models.wire = style == RenderStyle::Wireframe;
    denseSelection = denseSelection && large && sizeof(void*)==8 && !s.models.wire && !s.bspMarkers;
    const bool batch = s.vulkan && camera.batchTextures && !s.models.wire;
    s.cull = camera.spatialCulling;
    const bool fixedBspTextures = (s.bspMarkers || large) && camera.animationFrame < 0;
    // BSP uses Shaded with named, fixed textures and the same image cache.
    const bool wallImages=style==RenderStyle::Textured || (s.bspMarkers && style==RenderStyle::Shaded);
    const auto cap=s.vulkan && wallImages ? s.backend->cacheCap() : 0;
    const qint64 wallBudget=cap>0 && cap<=textureCacheLimit ? cap : 0;
    const auto& key = s.staticKey;
    if (s.models.wire && s.staticBytes && key && key->style==style && !hiddenGroups &&
        !key->hiddenGroups && !s.bspMarkers && s.fillCount && !key->brushes.isSharedWith(scene.brushes) &&
        s.fillSource.isSharedWith(key->brushes) && sameWireGeometry(key->brushes,scene.brushes)) {
        // A retained textured layout still relies on its old material IDs.
        s.dropOtherWorld();
        s.retireMaterials(textures);
        s.staticKey->textures = textures;
        s.staticKey->brushes = scene.brushes;
        s.fillSource = scene.brushes;
    }
    // An edit can detach the material table while changing only usage
    // counts. Verify names and pixel identities once, then share it again.
    if (s.vulkan && key && !key->textures.isSharedWith(textures) && key->textures.size()==textures.size()) {
        auto unchanged = [&] {
            for (auto it=textures.cbegin();it!=textures.cend();++it) {
                const auto old = key->textures.constFind(it.key());
                if (old==key->textures.cend() || old->cacheKey()!=it->cacheKey()) return false;
            }
            return true;
        };
        if (unchanged()) s.staticKey->textures = textures;
    }
    // A matching source may still have different draw options. After the
    // swap, validate the incoming layout against the full key as usual.
    const bool retained = key && key->textures.isSharedWith(textures) &&
                          s.switchLayout(scene,style,large,hiddenGroups);
    s.wireFrame = camera.animationFrame;
    // A temporary WAD lookup can add or remove images while the same
    // wire mesh is on screen. Lines use white only. Keep the original key
    // so cancellation and the next textured pass still verify their images.
    const bool previewLines = s.models.wire && camera.surfacePreview && key &&
        key->style==style && key->brushes.isSharedWith(scene.brushes);
    const bool imagesChanged = key && !previewLines && !key->textures.isSharedWith(textures);
    const bool reset = !key ||
        key->large != large || key->batch != batch || key->wallBudget!=wallBudget ||
        (key->denseSelection!=denseSelection && (!s.fitsStatic || !s.overflow.empty() ||
            s.staticBytes>(64ll<<20) || !key->brushes.isSharedWith(scene.brushes))) ||
        imagesChanged ||
        key->selectedBspEntity != selectedBspEntity || key->fixedBspTextures != fixedBspTextures ||
        key->style != style || key->hiddenGroups != hiddenGroups || key->entityOpacity != camera.entityOpacity ||
        key->dynamicSky != camera.dynamicSky || key->nativeSky != s.nativeSky || key->transparentToolTextures != camera.transparentToolTextures;
#ifdef GAMS_QA_TRACE
    s.rejectReason = !key ? "first_upload" : key->style!=style ? "style" :
        imagesChanged ? "textures" : key->hiddenGroups!=hiddenGroups ? "visibility" :
        reset ? "draw_settings" : nullptr;
#endif
    const bool changed = !reset && !key->brushes.isSharedWith(scene.brushes);
    if ((reset || changed) && !(retained && !key)) s.dropOtherWorld();
    if (changed && s.reuseWorldLayout(scene.brushes)) {
        if (s.changedBrush >= 0) s.pendingWorld = scene.brushes;
        else s.staticKey->brushes = scene.brushes;
    } else if (reset || changed) {
        // Don't turn an unsupported drag into one full static upload per wheel tick.
        if (camera.patchOnly) return BrushPass::Stream;
        s.retireMaterials(textures);
        s.staticKey.emplace(StaticBrushKey{scene.brushes, textures, style, hiddenGroups, camera.entityOpacity,
                                           camera.dynamicSky, s.nativeSky, camera.transparentToolTextures,
                                           fixedBspTextures, selectedBspEntity, large, batch, denseSelection, wallBudget});
        const bool largeWorld = denseSelection && camera.cacheDenseWorld && style==RenderStyle::Textured;
        QElapsedTimer prep;
        prep.start();
        const auto vertexBudget = staticVertexBudget(*s.staticKey,largeWorld);
        const auto budgetUs=prep.nsecsElapsed()/1000;
        s.visibleGroups.clear();
        if (!s.terrain.offsets.empty()) {
            s.terrain={};
            s.models.terrainUpload=std::vector<CompactWorldVertex>();
        }
        s.streamGroups.clear();
        s.streamBlocks.clear();
        s.groupsChecked = false;
        s.fitsStatic = vertexBudget != 0 && (large || s.models.wire ||
                       vertexBudget <= staticBufferLimit / sizeof(Vertex)) &&
                       (s.models.wire || fitsWallTextures(*s.staticKey,s.filter));
        // Check actual device and host headroom before constructing the CPU
        // mesh. Remember a rejected layout like any other streaming world.
        if (s.fitsStatic && !s.models.wire && vertexBudget>denseBufferLimit/sizeof(Vertex)) {
            const bool compact=largeWorld;
            s.fitsStatic = s.backend->reserveWorld(vertexBudget*(compact ? sizeof(CompactWorldVertex) : sizeof(Vertex)));
        }
        s.models.wallIndices.clear();
        s.overflow.clear();
        if (s.fitsStatic) {
            if (largeWorld && vertexBudget>denseBufferLimit/sizeof(Vertex))
                s.largeVertexCount = vertexBudget;
            else s.vertices.reserve(vertexBudget);
            if (s.models.wire) s.models.wallIndices.reserve(3*vertexBudget);
        }
        s.compositedBrushes.clear();
        s.toolFaces.clear();
        s.toolOffsets.clear();
        if (s.fitsStatic && !s.models.wire && (camera.dynamicSky || camera.entityOpacity || camera.transparentToolTextures)) {
            // Reuse only immutable face data. Visibility, depth sorting and
            // per-entity opacity still depend on this frame's camera and time.
            const bool cacheTools = s.vulkan && camera.transparentToolTextures;
            if (cacheTools) s.toolOffsets.reserve(scene.brushes.size()+1);
            for (qsizetype i = 0; i < scene.brushes.size(); ++i) {
                const auto& solid = scene.brushes[i];
                if (cacheTools) s.toolOffsets.push_back(s.toolFaces.size());
                bool composited = false;
                for (int j=0; j<solid.faces.size(); ++j) {
                    const auto& face = solid.faces[j];
                    if (!s.nativeSky && camera.dynamicSky && face.texture.compare("SKY", Qt::CaseInsensitive)==0)
                        composited = true;
                    if (camera.transparentToolTextures) {
                        const auto name = face.texture.toUpper();
                        if (isTransparentToolTexture(name)) {
                            composited = true;
                            if (cacheTools && face.vertices.size() >= 3 &&
                                !hiddenMapTexture(hiddenGroups,name)) {
                                QVector3D center;
                                for (auto p : face.vertices) center += p;
                                center /= float(face.vertices.size());
                                s.toolFaces.push_back({face.inward,center,face.distance,j});
                            }
                        }
                    }
                    if (composited && !cacheTools) break;
                }
                if (composited || (camera.entityOpacity && solid.renderMode &&
                            (solid.renderAmount < 255 || solid.hasAnimatedOpacity())))
                    s.compositedBrushes.append(i);
            }
            if (cacheTools) s.toolOffsets.push_back(s.toolFaces.size());
        }
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("world budget_us=%lld setup_us=%lld tools=%d sky=%d opacity=%d",budgetUs,prep.nsecsElapsed()/1000,
                  int(camera.transparentToolTextures),int(camera.dynamicSky),int(camera.entityOpacity));
        s.staticBytes = 0;
    }
    if (!s.fitsStatic && !s.models.wire) return BrushPass::Stream;
    s.models.shadeWorld = shaded;
    const auto right = camera.right(), forward = camera.forward(), up = QVector3D::crossProduct(right, forward);
    QMatrix4x4 view;
    auto row = [&](QVector3D axis) { return QVector4D(axis, -QVector3D::dotProduct(axis, camera.eye)); };
    view.setRow(0, row(right));
    view.setRow(1, row(up));
    view.setRow(2, row(forward));
    s.pass = s.staticBytes ? BrushPass::Reuse : BrushPass::Upload;
    if (s.models.wire && !s.fitsStatic) {
        s.pass = BrushPass::Stream;
        s.models.wallIndices.clear();
    }
    s.models.reserveWire = s.models.wire && s.pass==BrushPass::Upload && large &&
                           !hiddenGroups && !s.bspMarkers && scene.brushes.size()>=512;
    if (!s.staticBytes) {
        s.wireEdits.clear();
        s.wireEffects.clear();
        s.wireOffsets.clear();
        s.ranges.clear();
        if (s.vulkan && s.fitsStatic && !s.bspMarkers)
            s.ranges.reserve(scene.brushes.size());
    }
    if (!s.staticBytes || s.appendStart>=0) s.highlightKeys = {};
#ifdef GAMS_QA_TRACE
    if (auto* qa = QaPaint::current) {
        qa->patchReason = s.models.indexPatchFirst>=0 ? "wire_repacked" :
            s.changedBrush>=0 ? "compatible" : s.rejectReason ? s.rejectReason :
            !changed ? "unchanged" : "layout_or_budget";
        qa->worldReason = s.pass==BrushPass::Stream ? "stream" :
            s.pass==BrushPass::Upload ? (changed ? "layout_changed" : "new_layout") :
            s.appendStart>=0 ? "append" : s.changedBrush>=0 ? (s.models.wire ? "wire_patch" : "face_patch") : "reuse";
    }
#endif
    s.world = view;
    s.farZ = camera.farClip;
    s.backend->setWorld(view, camera.farClip);
    return s.pass;
}
void WalkGpu::enableFlatFacePaint() { state->models.flatFacePaint = true; }

bool WalkGpu::prepareWireFill(const BrushScene& scene, const QList<FaceKey>& keys, int hidden) {
    auto& s = *state;
    if (!s.vulkan || !s.models.wire || hidden || s.bspMarkers || keys.size()<2048 ||
        s.pass==BrushPass::Stream || sizeof(void*)<8) return false;
    // Blinking or filtered faces must keep the per-frame visibility path.
    // Prove a complete ordered selection, including sparse entity IDs.
    if (s.fillCount && s.fillSource.isSharedWith(scene.brushes) && s.fillKeys==keys) {
        s.fillKeys = keys;
        s.models.wireFillCount = s.fillCount;
        return true;
    }
    qsizetype count = 0, index = 0;
    for (const auto& b : scene.brushes) {
        if (b.renderMode) return false;
        for (int f=0;f<b.faces.size();++f) {
            if (index>=keys.size() || keys[index++]!=FaceKey{b.entity,b.index,f}) return false;
            count += 3*std::max<qsizetype>(0,b.faces[f].vertices.size()-2);
        }
    }
    if (index!=keys.size() || !count || count>qsizetype((64u<<20)/sizeof(QVector3D))) return false;
    auto& out = s.models.wireFillUpload;
    out.reserve(size_t(count));
    for (const auto& b : scene.brushes) for (const auto& face : b.faces) {
        const auto& v = face.vertices;
        for (qsizetype i=2;i<v.size();++i) {
            out.push_back(v.first());
            out.push_back(v[i-1]);
            out.push_back(v[i]);
        }
    }
    s.fillSource = scene.brushes;
    s.fillKeys = keys;
    s.models.wireFillCount = s.fillCount = int(count);
    return true;
}

void WalkGpu::wireMask(std::span<const QVector3D> triangles, int alpha) {
    if (triangles.empty()) return;
    auto& frame = state->models;
    if (frame.overlays.empty())
        frame.overlays.push_back({{state->white,0,int(frame.vertices.size()),0},QRect(QPoint(),state->viewport)});
    for (const auto& p : triangles)
        frame.vertices.push_back({p.x(),p.y(),p.z(),0,0,float(alpha),0,1,0,0});
    frame.overlays.front().batch.count += int(triangles.size());
}

void WalkGpu::wireBrush(const SceneBrush& brush, int hiddenGroups) {
    auto& s = *state;
    auto& indices = s.models.wallIndices;
    const int first = int(indices.size());
    const int base = int(s.vertices.size());
    appendWireMesh(brush,hiddenGroups,s.vertices,indices);
    if (int(indices.size()) == first) return;
    if (s.pass==BrushPass::Upload) s.wireOffsets.emplace_back(first,base);
    if (s.pass==BrushPass::Upload && s.staticKey->entityOpacity && brush.hasAnimatedOpacity())
        s.wireEffects.push_back({first,int(indices.size()),brush.renderAmount,brush.renderEffect});
    s.ranges[{brush.entity,brush.index}] = {first,int(indices.size())};
    if (s.batches.empty()) s.batches.push_back({s.white,s.white,0,0});
    s.batches.back().count = int(indices.size());
}

void WalkGpu::wireSprite(QRectF bounds, float z, bool selected) {
    auto& s = *state;
    auto& frame = s.models;
    const bool defer = s.vulkan && s.allowLarge && frame.vertices.size()==s.residentVertices &&
                       frame.batches.size()==s.residentBatches && s.pendingMarkers.size()<2048;
    auto& vertices = defer ? s.markerVertices : frame.vertices;
    const auto start = quint32(vertices.size());
    const float k = z / (s.viewport.width()*s.focal);
    for (auto p : {bounds.topLeft(),bounds.topRight(),bounds.bottomRight(),bounds.bottomLeft()})
        vertices.push_back({float(p.x()-s.viewport.width()*.5)*k,float(s.viewport.height()*.5-p.y())*k,z,
                                  0,0,0,0,164/255.f,197/255.f,212/255.f});
    const int batch = int(frame.batches.size());
    if (defer) s.pendingMarkers.push_back({frame.draws.size(),int(start),4,true});
    else s.appendSpriteEdges(start);
    frame.draws.push_back({{}, {}, selected ? 1.f : 0.f,batch,defer ? batch : batch+1});
    s.modelFarClip = s.farZ;
}

void WalkGpu::stationaryHighlight(const BrushKeys& selection, int entity, int brush) {
#ifdef GAMS_QA_TRACE
    QaSpan span(&QaPaint::selectionMs,"selection_ranges");
#endif
    auto& s = *state;
    s.highlightActive = true;
    const QPair<int,int> single{entity,brush};
    if (s.pass==BrushPass::Reuse && !selection.isEmpty() &&
        s.highlightBrush==single && s.highlightKeys==selection) return;
    s.highlightKeys = s.pass==BrushPass::Stream ? BrushKeys{} : selection;
    s.highlightBrush = single;
    s.highlights.clear();
    auto add = [&](QPair<int,int> key) {
        const auto it = s.ranges.constFind(key);
        if (it != s.ranges.cend()) s.highlights.push_back(it.value());
    };
    // A marquee may contain point keys as well as brushes. Only collapse
    // the union if every non-overlapping mesh range is present, with no gaps.
    if (s.ranges.size()>=2048 && selection.size()>=s.ranges.size()) {
        int lo = INT_MAX, hi = 0;
        qint64 length = 0;
        bool full = true;
        for (auto it=s.ranges.cbegin();it!=s.ranges.cend();++it) {
            if (!selection.contains(it.key())) { full = false; break; }
            lo = std::min(lo,it->first);
            hi = std::max(hi,it->second);
            length += it->second-it->first;
        }
        if (full && length==hi-lo) {
            s.highlights.emplace_back(lo,hi);
            return;
        }
    }
    for (auto key : selection) add(key);
    if (brush >= 0 && !selection.contains({entity,brush})) add({entity,brush});
    std::sort(s.highlights.begin(),s.highlights.end());
    // Form a union before clipping to each visible material batch. Splitting
    // at every selected solid would turn a full selection into N draw calls.
    size_t count = 0;
    for (auto interval : s.highlights) {
        if (count && interval.first<=s.highlights[count-1].second)
            s.highlights[count-1].second = std::max(s.highlights[count-1].second,interval.second);
        else
            s.highlights[count++] = interval;
    }
    s.highlights.resize(count);
}
bool WalkGpu::configureSky(const EditorCamera& camera, QSize pixels) {
    auto& s = *state;
    if (!camera.sky || !camera.sky->available())
        s.nativeSky = s.backend->setProceduralSky(pixels, camera.forward().z(), float(camera.skySeconds * .35 + camera.yaw * .025));
    return s.nativeSky;
}
void WalkGpu::preloadLightmaps(WalkLighting& lighting) {
    auto& s = *state;
    if (!s.vulkan || !s.allowLarge || !s.backend->largeHeap()) return;
    // Prioritize current draws. Never overwrite a bound texture or evict
    // visible content to make room for speculative lightmaps.
    qsizetype remaining = 128*1024;
    const auto limit = s.textureLimit()*3/4;
    for (int i=0; i<32 && s.lights.size()<8192 && s.cacheBytes<limit; ++i) {
        FaceKey key;
        const auto* tile = lighting.takePrepared(key);
        if (!tile) break;
        if (tile->ambientOnly || s.lights.contains(key)) continue;
        const auto bytes = tile->colors.size()*rgba32fBytes;
        if (bytes>remaining || s.cacheBytes+bytes>limit) break;
        const auto id = s.backend->lightTexture(*tile);
        if (!id) break;
        s.lights.emplace(key,LightTexture{id,tile->colors});
        s.cacheBytes += bytes;
        remaining -= bytes;
    }
}

void WalkGpu::beginIndexedStream() {
    auto& s=*state;
    // Address all opaque faces in this stream the same way. Individual
    // fans share corners only within one face, including after clipping.
    s.visibleGroups.clear();
    if (!s.models.liveTerrain && s.vulkan && s.pass==BrushPass::Stream && !s.models.wire && s.vertices.empty())
        s.indexedWalk=true;
}

void WalkGpu::reserveWalkVertices(bool last) {
    auto& s = *state;
    // Choose one addressing mode before the first opaque batch. A later
    // window must keep it even if the remaining faces are all triangles.
    size_t points = 0, corners = 0;
    for (const auto& q : s.walk.workers)
        for (const auto& face : q.faces) {
            points += face.count;
            corners += (face.count-2)*3;
        }
    if (s.vertices.empty() && s.vulkan && s.pass == BrushPass::Stream && !s.models.wire)
        s.indexedWalk = points*sizeof(Vertex)+corners*sizeof(quint32) < corners*sizeof(Vertex);
    auto reserve = [last](auto& stream, size_t extra) {
        const auto count = stream.size()+extra, cap = stream.capacity();
        if (count>cap) stream.reserve(last ? count : std::max(count,cap+cap/2));
    };
    reserve(s.vertices,s.indexedWalk ? points : corners);
    if (s.indexedWalk) reserve(s.models.wallIndices, corners);
}

void WalkGpu::groupLightmaps(const WalkQueue& queue, size_t first, size_t count) {
    auto& s = *state;
    if (!s.vulkan) return;
    // Only pack new, equal-sized tiles. An array layer has its own filtered
    // edges and uses the same UVs as a standalone texture.
    std::map<std::pair<int,int>,std::vector<size_t>> groups;
    for (auto i=first; i<first+count; ++i) {
        const auto& m = queue.lightmaps[i].result;
        if (m.ambientOnly || m.colors.isEmpty() || m.colors.size()>1024 ||
            s.lights.contains(queue.faces[i].key)) continue;
        groups[{m.width,m.height}].push_back(i);
    }
    for (const auto& [size,indices] : groups) {
        constexpr size_t capacity = 64;
        for (size_t offset=0; offset+4<=indices.size(); offset+=capacity) {
            const auto n = std::min(capacity,indices.size()-offset);
            std::array<const WalkLightmap*,capacity> maps;
            for (size_t j=0; j<n; ++j) maps[j] = &queue.lightmaps[indices[offset+j]].result;
            const auto id = s.backend->lightArray({maps.data(),n});
            if (!id) break; // faceSpan will create individual textures.
            size_t users = 0;
            for (size_t j=0; j<n; ++j) {
                const auto& key = queue.faces[indices[offset+j]].key;
                users += s.lights.emplace(key,LightTexture{id,maps[j]->colors,int(j)}).second;
            }
            if (!users) {
                s.backend->releaseTexture(id);
                continue;
            }
            const auto bytes = qsizetype(n)*maps[0]->colors.size()*rgba32fBytes;
            s.lightArrays.emplace(id,State::LightArray{users,bytes});
            s.cacheBytes += bytes;
        }
    }
}

std::span<const WalkGpu::StreamGroup> WalkGpu::streamGroups(const BrushScene& scene) {
    auto& s = *state;
    const auto& brushes = scene.brushes;
    if (!s.staticKey || s.fitsStatic || !s.staticKey->brushes.isSharedWith(brushes)) return {};
    if (s.groupsChecked) return s.streamGroups;
    s.groupsChecked = true;
    // A rejected static upload still has a stable scene key. Preserve MAP
    // order and bound storage to one conservative box per 64 brushes.
    constexpr qsizetype stride = State::streamStride;
    s.streamGroups.reserve((brushes.size()+stride-1)/stride);
    for (qsizetype i=0;i<brushes.size();) {
        const auto end = std::min(i+stride,brushes.size());
        ViewBounds box{brushes[i].low,brushes[i].high};
        for (;i<end;++i) {
            const auto& solid = brushes[i];
            if (solid.entity || solid.renderMode || solid.low==solid.high) {
                s.streamGroups.clear();
                return {};
            }
            box.include({solid.low,solid.high});
        }
        s.streamGroups.push_back({box.lo,box.hi,end});
    }
    // Group consecutive leaves to skip 4096 brushes at a time without
    // changing the submission order of any leaf that survives.
    const auto leaves=qsizetype(s.streamGroups.size());
    for (qsizetype i=0;i<leaves;) {
        const auto end=std::min(i+stride,leaves);
        ViewBounds box{s.streamGroups[i].low,s.streamGroups[i].high};
        for (;i<end;++i) box.include({s.streamGroups[i].low,s.streamGroups[i].high});
        s.streamBlocks.push_back({box.lo,box.hi,end});
    }
    return s.streamGroups;
}

std::span<const WalkGpu::StreamGroup> WalkGpu::streamBlocks() const {
    return state->streamBlocks;
}

bool WalkGpu::packLargeOpaqueWorld(std::stop_token stop) {
    auto& s = *state;
    if (!s.largeVertexCount || s.pass!=BrushPass::Upload || !s.staticKey ||
        s.staticKey->hiddenGroups || s.uploadAtlas || !s.vertices.empty() || !s.batches.empty()) return false;
    const auto& key = *s.staticKey;
    QElapsedTimer packClock;
    packClock.start();
    // Discover material runs and offsets in independent pieces. Texture
    // resolution, upload and range lookup still follow document order on the
    // viewport thread. Keep scratch space bounded even for alternating names.
    struct Run { const QString* name; int count; };
    struct Chunk {
        qsizetype begin,end;
        int first{};
        std::vector<Run> runs;
    };
    std::vector<Chunk> chunks;
    for (qsizetype i=0;i<key.brushes.size();i+=1024)
        chunks.push_back({i,std::min(i+1024,key.brushes.size()),0,{}});
    std::vector<int> sizes(key.brushes.size());
    QtConcurrent::blockingMap(chunks,[&](Chunk& chunk) {
        for (auto i=chunk.begin;i<chunk.end && !stop.stop_requested();++i) {
            for (const auto& face : key.brushes.at(i).faces) {
                if (face.vertices.size()<3) continue;
                if (chunk.runs.empty() || *chunk.runs.back().name!=face.texture)
                    chunk.runs.push_back({&face.texture,0});
                const auto n=int(face.vertices.size()-2)*3;
                chunk.runs.back().count+=n;
                sizes[i]+=n;
            }
        }
    });
    int count=0;
    QString material;
    unsigned diffuse=s.white;
    for (auto& chunk : chunks) {
        if (stop.stop_requested()) return true;
        chunk.first=count;
        for (const auto& run : chunk.runs) {
            if (material.isNull() || material!=*run.name) {
                material=*run.name;
                const auto it=key.textures.constFind(material.toUpper());
                diffuse=it==key.textures.cend() || it->isNull() ? s.white : s.diffuseTexture(*it);
            }
            if (s.batches.empty() || s.batches.back().diffuse!=diffuse)
                s.batches.push_back({diffuse,s.white,count,0});
            s.batches.back().count+=run.count;
            count+=run.count;
        }
        int start=chunk.first;
        for (auto i=chunk.begin;i<chunk.end;++i) {
            const auto& brush=key.brushes.at(i);
            if (sizes[i]) s.ranges.insert({brush.entity,brush.index},{start,start+sizes[i]});
            start+=sizes[i];
        }
        chunk.runs.clear();
    }
    if (size_t(count)!=s.largeVertexCount) {
        s.batches.clear();
        s.ranges.clear();
        return false;
    }
    const auto layoutUs=packClock.nsecsElapsed()/1000;
    s.compactUpload=static_cast<CompactWorldVertex*>(
        s.backend->mapInitialWorld(size_t(count)*sizeof(CompactWorldVertex),true));
    if (!s.compactUpload) {
        if (!s.backend->reserveWorld(size_t(count)*sizeof(Vertex))) {
            s.batches.clear();
            s.ranges.clear();
            return false;
        }
        s.mappedWorld=static_cast<Vertex*>(s.backend->mapInitialWorld(size_t(count)*sizeof(Vertex),false));
        if (!s.mappedWorld) s.packedWorld=std::make_unique_for_overwrite<Vertex[]>(count);
    }
    const float offset = s.filter ? .5f : 0.f;
    auto pack = [&](const Chunk& chunk,auto* output) {
        auto* dest = output+chunk.first;
        QString name;
        int width=0, height=0;
        for (auto i=chunk.begin;i<chunk.end && !stop.stop_requested();++i) {
            for (const auto& face : key.brushes[i].faces) {
                if (face.vertices.size()<3) continue;
                if (name.isNull() || name!=face.texture) {
                    name=face.texture;
                    const auto it=key.textures.constFind(name.toUpper());
                    width=it==key.textures.cend() ? 0 : it->width();
                    height=it==key.textures.cend() ? 0 : it->height();
                }
                int axis=0;
                for (int j=1;j<3;++j)
                    if (std::abs(face.inward[j])>std::abs(face.inward[axis])) axis=j;
                const float shade=.65f+.32f*QVector3D::dotProduct(-face.inward,QVector3D(-.3f,-.4f,.86f));
                auto corner = [&](QVector3D p) {
                    const double u=QVector3D::dotProduct(p,face.u)+face.shift.x();
                    const double v=QVector3D::dotProduct(p,face.v)+face.shift.y();
                    const Vertex vertex{p.x(),p.y(),p.z(),width ? float(u+offset)/width : 0.f,
                            height ? float(v+offset)/height : 0.f,0,shade,
                            width ? 1.f : 151/255.f,width ? 1.f : 171/255.f,width ? 1.f : 179/255.f,
                            0,p[(axis+1)%3],p[(axis+2)%3],float(u),float(v)};
                    if constexpr (std::is_same_v<decltype(output),CompactWorldVertex*>)
                        return CompactWorldVertex::opaque(vertex,quint8(axis));
                    else return vertex;
                };
                const auto anchor = corner(face.vertices[0]);
                auto tip = corner(face.vertices[1]);
                for (qsizetype j=2;j<face.vertices.size();++j) {
                    *dest++ = anchor;
                    *dest++ = tip;
                    tip = corner(face.vertices[j]);
                    *dest++ = tip;
                }
            }
        }
    };
    const auto mapUs=packClock.nsecsElapsed()/1000;
    QtConcurrent::blockingMap(chunks,[&](const Chunk& chunk) {
        if (s.compactUpload) pack(chunk,s.compactUpload);
        else pack(chunk,s.mappedWorld ? s.mappedWorld : s.packedWorld.get());
    });
    if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
        qInfo("world layout_us=%lld mapped_us=%lld packed_us=%lld batches=%lld",layoutUs,mapUs,packClock.nsecsElapsed()/1000,qlonglong(s.batches.size()));
    return true;
}
void WalkGpu::faceSpan(std::span<const WalkViewVertex> poly, FaceKey key, const QImage* image, QRgb flat, float shade,
                   const WalkLightmap* lighting, SelectionTint tint, bool sky, QRect blendBounds, int alpha, bool transientWorld) {
    if (poly.size()<3) return;
    auto& s = *state;
    unsigned diffuse = s.white, light = s.white;
    int layer = -1;
    if (image && image->isNull())
        image = nullptr;
    if (image) {
        diffuse = s.diffuseTexture(*image);
        flat = qRgb(255, 255, 255);
    }
    const WalkLighting::AtlasTile* tile=nullptr;
    if (s.uploadAtlas && blendBounds.isEmpty() && !transientWorld) {
        if (s.preview.next>=s.preview.tiles.size()) { s.ready=false; return; }
        tile=&s.preview.tiles[s.preview.next++];
        light=s.preview.id;
        shade=1;
    } else if (lighting && s.vulkan && lighting->ambientOnly) {
        // A switched-off face may become lit again. Never let a later
        // per-face update overwrite this shared, constant texture.
        if (!s.ambientLight) {
            const WalkLightmap ambient{0,0,1,1,1,1,{lighting->colors.constFirst()}};
            s.ambientLight = s.backend->lightTexture(ambient);
            if (s.ambientLight) s.cacheBytes += rgba32fBytes;
            else s.ready = false;
        }
        light = s.ambientLight;
        shade = 1;
    } else if (lighting) {
        auto& entry = s.lights[key];
        if (!entry.id || entry.samples.constData() != lighting->colors.constData()) {
            const bool updated = entry.id && (entry.layer>=0
                ? s.backend->updateLightLayer(entry.id,entry.layer,*lighting)
                : s.backend->updateLightTexture(entry.id,*lighting));
            if (!updated) {
                if (entry.id) s.releaseLight(entry);
                entry = {};
                entry.id = s.backend->lightTexture(*lighting);
                if (!entry.id) s.ready = false;
                s.cacheBytes += lighting->colors.size()*rgba32fBytes;
            }
            entry.samples = lighting->colors;
        }
        light = entry.id;
        layer = entry.layer;
        shade = 1;
    }
    const bool overlay = !blendBounds.isEmpty();
    const bool sharedShade = s.vulkan && !s.bspMarkers && !overlay && !lighting &&
        s.pass!=BrushPass::Stream && s.staticKey && s.staticKey->style==RenderStyle::Textured;
    const float faceShade = sharedShade ? shade : 0.f;
    if (sharedShade) shade = 1.f;
    auto& vertices = overlay || transientWorld ? s.models.vertices : s.vertices;
    if (!overlay && !transientWorld && s.largeVertexCount && vertices.empty())
        vertices.reserve(s.largeVertexCount); // Mixed worlds use the original serial path.
    const bool indexed = s.indexedWalk && !overlay && !transientWorld;
    auto& indices = s.models.wallIndices;
    const int start = int(indexed ? indices.size() : vertices.size());
    const float offset = s.filter ? .5f : 0.f;
    const bool selected = tint == SelectionTint::Object;
    // Values above one request the editor's face mask after sky and grid shading.
    const float highlight = tint == SelectionTint::Face ? 2.f : selected ? 2.f/3.f : 0.f;
    const int width = image ? image->width() : 1;
    const int height = image ? image->height() : 1;
    auto append = [&](const WalkViewVertex& p) {
        vertices.push_back(
            {p.view.x(), p.view.y(), p.view.z(), image ? float(p.uv.x() + offset) / width : 0,
             image ? float(p.uv.y() + offset) / height : 0,
             tile ? float(tile->x + (p.plane.x()-tile->u0)*tile->us + .5) / s.preview.width :
             lighting ? float((p.plane.x() - lighting->u0) * lighting->us + .5) / lighting->width :
                        (overlay ? float(alpha) : 0.f),
             tile ? float(tile->y + (p.plane.y()-tile->v0)*tile->vs + .5) / s.preview.height :
             lighting ? float((p.plane.y() - lighting->v0) * lighting->vs + .5) / lighting->height : faceShade,
             qRed(flat) * shade / 255.f, qGreen(flat) * shade / 255.f, qBlue(flat) * shade / 255.f,
             layer>=0 ? float(-1-2*layer-int(selected)) : highlight,
             float(p.plane.x()), float(p.plane.y()), float(p.uv.x()), float(p.uv.y())});
    };
    if (indexed) {
        // Keep the original triangle order and each face's own UVs and tint.
        const auto base = quint32(vertices.size());
        for (const auto& point : poly) append(point);
        if (poly.size()==4)
            indices.insert(indices.end(),{base,base+1,base+2,base,base+2,base+3});
        else for (quint32 i = 2; i < poly.size(); ++i) {
            indices.push_back(base);
            indices.push_back(base+i-1);
            indices.push_back(base+i);
        }
    } else {
        // The next triangle in a fan shares the anchor and the preceding
        // tip. Preserve the flat vertex layout used by selection and patches.
        append(poly[0]);
        append(poly[1]);
        append(poly[2]);
        for (size_t i = 3; i < poly.size(); ++i) {
            const auto tip = vertices.back();
            vertices.push_back(vertices[start]);
            vertices.push_back(tip);
            append(poly[i]);
        }
    }
    const int count = int((indexed ? indices.size() : vertices.size())) - start;
    if (transientWorld) {
        // The same transient buffer as the non-resident world tail. Keep
        // depth testing, material UVs and draw order, but never cache this range.
        Batch batch{diffuse,light,start,count};
        batch.streamed = true;
        s.previewDraws.push_back(batch);
        return;
    }
    if (overlay) {
        s.models.overlays.push_back({{diffuse, 0, start, count}, blendBounds});
        return;
    }
    if (s.vulkan && (s.pass == BrushPass::Upload || s.appendStart>=0) && !s.bspMarkers && count > 0) {
        auto& range = s.ranges[{key[0],key[1]}];
        const int absolute = start + std::max(0,s.appendStart);
        if (!range.second) range.first = absolute;
        range.second = absolute+count;
    }
    if (!s.batches.empty() && !s.batches.back().terrain && s.batches.back().diffuse == diffuse &&
        s.batches.back().light == light && s.batches.back().sky == sky)
        s.batches.back().count += count;
    else
        s.batches.push_back({diffuse, light, start, count, sky});
}
bool WalkGpu::bspMarkers() const { return state->bspMarkers; }
void WalkGpu::requireOverlayDepth(bool enabled) { state->requireDepth = enabled; }
bool WalkGpu::requiresOverlayDepth() const { return state->requireDepth; }
void WalkGpu::setBspMarkers(bool enabled) { state->bspMarkers = enabled; }
void WalkGpu::prepareSprite(const MapSprite& sprite, int index) {
    // Called by the projection worker before any sprite submission. Limit
    // temporary decoded pixels to 128 small frames (8 MiB).
    if (!sprite.asset || index<0 || index>=sprite.asset->frames.size()) return;
    const auto size = sprite.asset->frames.at(index).size;
    if (size.width()>spriteCell || size.height()>spriteCell) return;
    auto& prepared = state->preparedSprites[unsigned(sprite.timeline)%state->preparedSprites.size()];
    const State::SpriteKey key{sprite.asset.get(),index};
    if (!prepared.image.isNull() || state->spriteFrames.contains(key)) return;
    prepared = {key,sprite.asset->image(index).convertToFormat(QImage::Format_RGBA8888)};
}
bool WalkGpu::spriteOverlay(const MapSprite& sprite, int index, const QRectF& bounds,
                            float z, int alpha, bool additive, bool batchTextures, bool selected, quint32 pickingId, bool atlas) {
    return state->queueSprite(sprite,index,bounds,z,alpha,additive,batchTextures,selected,pickingId,atlas,false);
}
bool WalkGpu::stageSprite(const MapSprite& sprite,int index,const QRectF& bounds,float z,int alpha,bool additive,bool selected) {
    return state->queueSprite(sprite,index,bounds,z,alpha,additive,true,selected,0,true,true);
}
void WalkGpu::batchStagedSprites() {
    // No page eviction while the projection worker owns the sprite cache.
    // Finalize sampler indices before merging tool faces.
    state->bindAtlasPages(state->stagedSprites);
}
void WalkGpu::submitStagedSprites(size_t first,size_t count) {
    const auto& staged = state->stagedSprites;
    auto& frame = state->models;
    Q_ASSERT(first<=staged.vertices.size() && count<=staged.vertices.size()-first);
    const auto offset = int(frame.vertices.size())-int(first);
    const auto start = frame.overlays.size();
    frame.vertices.insert(frame.vertices.end(),staged.vertices.begin()+first,staged.vertices.begin()+first+count);
    frame.overlays.insert(frame.overlays.end(),staged.overlays.begin()+first,staged.overlays.begin()+first+count);
    for (size_t i=start; i<frame.overlays.size(); ++i) frame.overlays[i].batch.first += offset;
}
bool WalkGpu::State::queueSprite(const MapSprite& sprite,int index,const QRectF& bounds,float z,int alpha,
                                  bool additive,bool batchTextures,bool selected,quint32 pickingId,bool atlas,bool stage) {
    if (!vulkan || !sprite.asset || index < 0 || index >= sprite.asset->frames.size()) return false;
    // The projection pass has already rejected off-screen sprites. For
    // interior quads avoid intersecting two floating point rectangles.
    QRect rect;
    if (bounds.width()>0 && bounds.height()>0 && bounds.left()>=0 && bounds.top()>=0 &&
        bounds.right()<=viewport.width() && bounds.bottom()<=viewport.height()) {
        const int x = int(bounds.left()), y = int(bounds.top());
        rect = QRect(x,y,int(std::ceil(bounds.right()))-x,int(std::ceil(bounds.bottom()))-y);
    } else {
        rect = bounds.intersected(QRectF(QPointF(),viewport)).toAlignedRect();
    }
    if (rect.isEmpty()) return !stage;
    const auto& info = sprite.asset->frames[index];
    auto& slot = spriteSlots[unsigned(sprite.timeline)%spriteSlots.size()];
    if (!slot.id || slot.asset != sprite.asset.get() || slot.index != index) {
        // The worker owns sprite slots and the LRU until projection joins.
        // Never allocate textures on this path, even for a single missing frame.
        if (stage && !spriteFrames.contains({sprite.asset.get(),index})) return false;
        slot = {sprite.asset.get(),index};
        slot.id = spriteTexture(sprite.asset,index,atlas && batchTextures && allowLarge,slot.cell,unsigned(sprite.timeline));
    }
    const auto diffuse = slot.id;
    if (!diffuse) return false;
    const float k = z / (viewport.width() * focal);
    auto& target = stage ? stagedSprites : models;
    const auto start = int(target.vertices.size());
    // One record per sprite. Store opposite clipped corners in position.xy
    // and uv, leaving the original fractional bounds for pixel-center sampling.
    const float cx = viewport.width()*.5f, cy = viewport.height()*.5f;
    const int extent = slot.cell<0 ? 0 : info.size.width()+(info.size.height()-1)*spriteCell;
    const int mode = (additive ? 2 : 1) + 2*std::max(0,slot.cell);
    target.vertices.push_back({(rect.left()-cx)*k, (cy-rect.top())*k, z,
        (rect.right()+1-cx)*k, (cy-(rect.bottom()+1))*k,
        // Two exact halves leave the blue channel free for the texture slot.
        float(alpha), float(mode), float(pickingId & 65535u),float(pickingId >> 16),float(extent*8),selected ? 1.f : 0.f,
        float(bounds.x()),float(bounds.y()),float(info.size.width()/bounds.width()),
        float(info.size.height()/bounds.height())});
    target.overlays.push_back({{diffuse,0,start,1},rect,batchTextures});
    target.overlays.back().batch.sprite = true;
    return true;
}

void WalkGpu::markerOverlay(std::span<const WalkViewVertex> face, QRgb color, const QRect& bounds,
                            int alpha, quint32 id, bool selected, bool joinCube) {
    auto& frame = state->models;
    const int first = int(frame.vertices.size());
    auto append = [&](const WalkViewVertex& p) {
        // Negative light UV identifies a marker. Grid coordinates are unused
        // on these faces, so carry the same two exact ID halves as sprites.
        frame.vertices.push_back({p.view.x(),p.view.y(),p.view.z(),float(p.uv.x()),float(p.uv.y()),
            float(alpha),selected ? -2.f : -1.f,qRed(color)/255.f,qGreen(color)/255.f,qBlue(color)/255.f,0,
            float(id & 65535u),float(id >> 16),0,0});
    };
    for (size_t i=2; i<face.size(); ++i) {
        append(face[0]);
        append(face[i-1]);
        append(face[i]);
    }
    const int count = int(frame.vertices.size())-first;
    // Visible faces of a convex marker have disjoint interiors. They can
    // share one previous-color copy. Direction arrows remain separate.
    if (joinCube && !frame.overlays.empty()) {
        auto& layer = frame.overlays.back();
        layer.batch.count += count;
        layer.bounds |= bounds;
    } else frame.overlays.push_back({{state->white,0,first,count},bounds});
    if (id) frame.hasInstances = true;
}

void WalkGpu::marker(const ScenePoint& point, const EditorCamera& camera, const QMatrix4x4& view, bool selected) {
    auto& frame = state->models;
    // Once another transient span has broken the prefix there is no
    // benefit to staging more markers. Bound the scratch space as well.
    const bool defer = state->vulkan && camera.largeCache && camera.batchTextures &&
        camera.models && frame.vertices.size()==state->residentVertices &&
        frame.batches.size()==state->residentBatches && state->pendingMarkers.size()<2048;
    auto& vertices = defer ? state->markerVertices : frame.vertices;
    const auto* box = camera.models ? camera.models->marker(point.entity) : nullptr;
    const auto center = point.position + (box ? box->center : QVector3D{});
    const auto half = box ? box->half : QVector3D(pointCubeHalfSize,pointCubeHalfSize,pointCubeHalfSize);
    const auto eye = camera.eye - center;
    const bool teleport = point.isTeleportDestination();
    constexpr std::array<QRgb, 3> bspColors{qRgb(214, 0, 208), qRgb(255, 23, 229), qRgb(255, 110, 246)};
    const auto& colors = box ? box->colors : state->bspMarkers ? bspColors : teleport ? teleportMarkerColors : pointMarkerColors;
    const quint32 id = quint32(point.entity)+1;
    constexpr QPoint corners[]{{-1,-1},{1,-1},{1,1},{-1,1}};
    const int first = int(vertices.size());
    auto vertex = [&](QVector3D pos, QPoint uv, QRgb color) {
        vertices.push_back({pos.x(), pos.y(), pos.z(), float(uv.x()), float(uv.y()),
                                  0, 0, qRed(color)/255.f, qGreen(color)/255.f, qBlue(color)/255.f, 0,
                                  float(id & 65535u),float(id >> 16),0,0});
    };
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(eye[axis]) <= half[axis]) continue;
        for (int i : {0,1,2,0,2,3}) {
            auto pos = center;
            pos[axis] += std::copysign(half[axis], eye[axis]);
            pos[(axis+1)%3] += corners[i].x()*half[(axis+1)%3];
            pos[(axis+2)%3] += corners[i].y()*half[(axis+2)%3];
            vertex(pos, corners[i], colors[axis]);
        }
    }
    if (teleport && !point.forward.isNull())
        for (auto pos : teleportArrowTriangles(point, camera)) vertex(pos, {}, entityDirectionColor);
    const int count = int(vertices.size())-first;
    if (!count) return;
    const int batch = int(frame.batches.size());
    if (defer) state->pendingMarkers.push_back({frame.draws.size(),first,count});
    else frame.batches.push_back({state->white,state->white,first,count});
    frame.draws.push_back({view,{qRed(id)/255.f,qGreen(id)/255.f,qBlue(id)/255.f,qAlpha(id)/255.f},
                           selected ? -1.f : 0.f,batch,defer ? batch : batch+1,true});
    state->modelFarClip = camera.farClip;
}
bool WalkGpu::model(const MapModel& model, const EditorCamera& camera, const QMatrix4x4& view,
                    RenderStyle style, int entity, bool selected, bool residentOnly) {
    auto& s = *state;
    auto& frame = s.models;
    const auto& sequences = model.mesh->sequences;
    const bool animated = model.sequence >= 0 && model.sequence < sequences.size() &&
                          sequences[model.sequence].frames > 1;
    // Keep the stopped wire pose immutable across playback and style switches.
    const bool updatePose = animated && (!frame.wire || camera.modelSeconds!=0) &&
                            s.vulkan && camera.largeCache && camera.batchTextures;
    const bool cacheable = updatePose || camera.modelSeconds == 0 || !animated;
    // Identical self-contained files can share a GPU pose even when their
    // paths differ. Leave document metadata and per-instance picking intact.
    // A main-file digest does not cover sibling textures or sequence groups.
    const auto* owner=&model.mesh;
    if (s.vulkan && camera.batchTextures && !model.mesh->sha256.isEmpty() &&
        model.mesh->companionNames.isEmpty()) {
        auto& alias=s.poseSources[model.mesh->sha256];
        if (!alias) alias=model.mesh;
        owner=&alias;
    }
    const auto key = std::make_tuple(owner->get(), model.sequence, model.body, model.skin,
                                     style == RenderStyle::Flat, camera.batchTextures, updatePose, frame.wire);
    auto [entry, inserted] = s.modelBatches.try_emplace(key);
    const auto transform = view * model.transform;
    if (!inserted && entry->second.deferred) {
        // Until the first visible instance, the entry holds only this frame's
        // conservative box. Do not allocate a map node per rejected instance.
        if (camera.spatialCulling && !residentOnly &&
            !ViewFrustum::intersectsModel(transform,2*s.focal,-2*s.focal*s.viewport.width()/s.viewport.height(),
                                          camera.farClip,*entry->second.bounds)) {
            ++s.frame.models;
            return true;
        }
        entry->second={};
        inserted=true;
    }
    const auto resident = inserted && cacheable ? s.residentPoses.find(key) : s.residentPoses.end();
    if (residentOnly && inserted && resident==s.residentPoses.end()) {
        s.modelBatches.erase(entry);
        return false;
    }
    frame.hasInstances = true;
    ++s.frame.models;
    if (inserted && resident != s.residentPoses.end()) {
        if (updatePose && camera.spatialCulling && !resident->second.visiblePose(model,camera.modelSeconds,
                transform,2*s.focal,-2*s.focal*s.viewport.width()/s.viewport.height(),camera.farClip)) {
            // Another instance may still be visible. It can reuse the sampled
            // matrices, but must update the resident vertices before drawing.
            entry->second.bounds=resident->second.sampledBounds;
            entry->second.deferred=true;
            return true;
        }
        if (updatePose) resident->second.animate(frame,model,camera.modelSeconds);
        entry->second = {resident->second.batches,resident->second.bounds,resident->second.indexed};
    } else if (inserted) {
        if (s.vulkan && camera.spatialCulling && !frame.wire && style!=RenderStyle::Flat &&
            !model.mesh->textures.isEmpty()) {
            // Use posed vertices, never the model origin or authored bounds.
            // Do not mark this mesh submitted when only this instance is hidden.
            const double seconds = animated ? camera.modelSeconds : 0.;
            auto found = s.coldBounds.find(key);
            if (found==s.coldBounds.end() || found->second.mesh.expired() || found->second.seconds!=seconds) {
                if (s.coldBounds.size()>=4096) s.coldBounds.clear();
                const auto box = model.localPoseBounds(seconds);
                found = s.coldBounds.insert_or_assign(key,State::ColdBounds{*owner,{box.min,box.max},seconds}).first;
            }
            if (!ViewFrustum::intersectsModel(transform,2*s.focal,-2*s.focal*s.viewport.width()/s.viewport.height(),
                                              camera.farClip,found->second.box)) {
                entry->second.bounds=found->second.box;
                entry->second.deferred=true;
                return true;
            }
        }
        const int firstBatch = int(frame.batches.size());
        const size_t firstVertex = frame.vertices.size();
        MapModel local;
        local.mesh = *owner;
        local.sequence = model.sequence;
        local.body = model.body;
        local.skin = model.skin;
        const QImage* lastImage = nullptr;
        unsigned diffuse = s.white;
        bool deferred = false, partial = false;
        local.faces(camera.modelSeconds, [&](const auto& points, const mdl::Triangle& triangle, const QImage* image) {
            if (frame.wire) {
                if (int(frame.batches.size()) == firstBatch)
                    frame.batches.push_back({s.white,s.white,int(frame.actorIndices.size()),0});
                const auto base = quint32(frame.vertices.size());
                for (auto p : points)
                    frame.vertices.push_back({p.x(),p.y(),p.z(),0,0,0,0,164/255.f,197/255.f,212/255.f});
                for (int i : {0,1,1,2,2,0}) frame.actorIndices.push_back(base+i);
                frame.batches.back().count += 6;
                return;
            }
            const bool material = style != RenderStyle::Flat && image && !image->isNull();
            if (image != lastImage) {
                deferred = false;
                if (material && s.modelBudget>0 && !s.textures.contains(image->cacheKey())) {
                    // Keep cutout depth and picking exact. Opaque faces can
                    // temporarily use the editor's flat tint at the same depth.
                    const auto bytes = qsizetype(image->width())*image->height()*4;
                    deferred = s.modelUploaded && bytes>s.modelBudget-s.modelUploaded && !image->hasAlphaChannel();
                    if (deferred) partial = s.modelPending = true;
                    else s.modelUploaded += bytes;
                }
                diffuse = material && !deferred ? s.diffuseTexture(*image) : s.white;
                lastImage = image;
            }
            const bool textured = material && !deferred;
            // Pack only consecutive triangles of this pose, in source order.
            // This lets a whole pose be instanced without reordering materials.
            int slot = 0;
            bool start = int(frame.batches.size()) == firstBatch;
            if (!start && frame.batches.back().diffuse != diffuse) {
                auto& extra = frame.batches.back().extra;
                if (s.vulkan && camera.batchTextures) {
                    while (slot < 7 && extra[slot] && extra[slot] != diffuse) ++slot;
                    if (slot < 7) extra[slot++] = diffuse;
                    else start = true;
                } else start = true;
            }
            if (start) {
                slot = 0;
                frame.batches.push_back({diffuse, s.white, int(frame.vertices.size()), 0});
            }
            const float offset = s.filter ? .5f : 0.f;
            for (int i = 0; i < 3; ++i) {
                const auto& v = points[i];
                const auto& uv = triangle.corners[i];
                frame.vertices.push_back({v.x(), v.y(), v.z(),
                    textured ? (uv.s + offset) / image->width() : 0.f,
                    textured ? (uv.t + offset) / image->height() : 0.f, float(slot), 0,
                    textured ? 1.f : 160/255.f, textured ? 1.f : 178/255.f, textured ? 1.f : 182/255.f});
            }
            frame.batches.back().count += 3;
        });
        entry->second.batches = {firstBatch, int(frame.batches.size())};
        // Keep only a contiguous prefix. Markers and uncached poses stay transient.
        const bool retain = !partial && cacheable && firstVertex == s.residentVertices && size_t(firstBatch) == s.residentBatches &&
            frame.vertices.size() * sizeof(Vertex) + frame.batches.size() * sizeof(Batch) +
                frame.actorIndices.size() * sizeof(quint32) <= size_t(staticBufferLimit) * (s.textureLimit() > textureCacheLimit ? 3 : 1);
        if ((retain || camera.spatialCulling) && frame.vertices.size() > firstVertex) {
            // Use actual pose vertices. Authored model boxes may omit scaled or rotated parts.
            const auto& v = frame.vertices[firstVertex];
            ViewBounds bounds{{v.x,v.y,v.z},{v.x,v.y,v.z}};
            for (size_t i=firstVertex+1; i<frame.vertices.size(); ++i) {
                const auto& vertex = frame.vertices[i];
                const QVector3D p(vertex.x,vertex.y,vertex.z);
                bounds.include({p,p});
            }
            entry->second.bounds = bounds;
            if (retain) {
                auto& pose = s.residentPoses.emplace(key, State::ResidentPose{*owner, entry->second.batches, bounds}).first->second;
                if (updatePose) {
                    pose.bind = model.bindVertices();
                    pose.firstVertex = firstVertex;
                    pose.shareCorners(frame);
                    entry->second.indexed = pose.indexed;
                    pose.animate(frame,model,camera.modelSeconds);
                }
                s.residentVertices = frame.vertices.size();
                s.residentBatches = frame.batches.size();
                s.residentIndices = frame.actorIndices.size();
            }
        }
    }
    if (camera.spatialCulling && entry->second.bounds &&
        !ViewFrustum::intersectsModel(transform,2*s.focal,-2*s.focal*s.viewport.width()/s.viewport.height(),
                                      camera.farClip,*entry->second.bounds)) return true;
    ++s.frame.visibleModels;
    const auto [first, end] = entry->second.batches;
    const quint32 id = quint32(entity) + 1;
    const QVector4D picking(qRed(id)/255.f, qGreen(id)/255.f, qBlue(id)/255.f, qAlpha(id)/255.f);
    if (entry->second.indexed && end==first+1 && entry->second.bounds)
        s.queuePose(*entry->second.bounds,model.transform,transform);
    frame.draws.push_back({transform, picking, selected ? (frame.wire ? 1.f : 2.f/3.f) : 0.f, first, end,
                           false,entry->second.indexed});
    s.modelFarClip = camera.farClip;
    return true;
}
bool WalkGpu::resolve(QImage& image, QList<float>& depth, QImage* pointIds,
                      const BrushScene* stationarySelection) {
    auto& s = *state;
    if (s.models.wire && s.pass==BrushPass::Upload &&
        s.vertices.size()*sizeof(Vertex)+s.models.wallIndices.size()*sizeof(quint32)>wireLimit(s.staticKey->large)) {
        s.fitsStatic = false;
        s.pass = BrushPass::Stream;
    }
    const bool cached = s.vulkan && (s.pass == BrushPass::Reuse || s.pass == BrushPass::Upload);
    if (s.changedBrush >= 0 && !s.preparePatch()) {
        s.staticBytes = 0;
        return false;
    }
    auto storage=std::move(s.packedWorld);
    auto* packed=storage ? storage.get() : std::exchange(s.mappedWorld,nullptr);
    auto* compact=std::exchange(s.compactUpload,nullptr);
    if (cached && s.pass == BrushPass::Upload) {
        if (s.models.wire && s.vertices.size()*sizeof(Vertex)+s.models.wallIndices.size()*sizeof(quint32) >
                                 BrushBackend::retainedWireLimit) s.dropOtherWorld();
        if (packed || compact) {
            // prepareStaticBrushes reserved the entire allocation before packing.
            if (compact) s.buildChunks(std::span(compact,s.largeVertexCount));
            else s.buildChunks(std::span(packed,s.largeVertexCount));
            s.reservedVertices = s.largeVertexCount;
            s.residentEnd = int(s.largeVertexCount);
        } else {
            s.buildChunks(s.vertices);
            s.partitionWorld();
        }
    }
    const bool tintStream = s.models.wire && !cached && (!s.highlights.empty() || !s.wireEffects.empty());
    if (tintStream) {
        s.lastVisibility.reset();
        s.visible = s.batches;
    }
    const auto& batches = tintStream ? s.tintVisible() : cached ? s.streamTail(s.visibleBatches(s.viewport)) :
                          s.pass == BrushPass::Reuse ? s.staticBatches : s.batches;
    // Keep the original batches and their texture IDs together. Reuse still
    // goes through prepareStaticBrushes and its full material/scene key.
    const bool preserve = s.vulkan && stationarySelection && s.pass == BrushPass::Stream &&
        s.staticBytes && s.staticKey && s.staticKey->brushes.isSharedWith(stationarySelection->brushes) &&
        s.vertices.size() <= staticBufferLimit / sizeof(Vertex);
    s.flushPoses();
    s.appendMarkers();
    if (s.vulkan && s.models.draws.size()>1 && (!pointIds || (!s.bspMarkers && !s.models.overlays.empty())))
        s.batchMarkers(pointIds!=nullptr);
    if (s.vulkan && s.models.overlays.size() > 1) s.batchSprites();
    const auto mode = preserve ? BrushPass::StreamSelection : s.pass;
    // Wait out brief turns. Count only completed streams, never the small
    // patch or empty vertex span of a still-resident world.
    auto trim=[&](std::vector<Vertex>& items,unsigned& quiet,bool eligible) {
        if (!s.vulkan || !eligible || items.capacity()*sizeof(Vertex)<(8u<<20) ||
            items.size()>items.capacity()/4) {
            quiet=0;
            return false;
        }
        if (++quiet<240) return false;
        quiet=0;
        items.shrink_to_fit();
        return true;
    };
    s.models.trimActors=trim(s.models.vertices,s.quietActorFrames,true);
    s.models.trimStream=trim(s.vertices,s.quietStreamFrames,mode==BrushPass::Stream && !packed && !compact);
    std::vector<Batch> preview;
    if (s.paintDiffuse) {
        preview = batches;
        for (auto& batch : preview) {
            batch.diffuse = s.paintDiffuse;
            batch.extra = {};
        }
    }
    const auto mesh = packed ? std::span<const Vertex>(packed,s.largeVertexCount)
                             : std::span<const Vertex>(s.vertices);
    s.ready = s.ready && s.backend->render(mesh, s.paintDiffuse ? preview : s.remapWire(batches),
                                           mode, s.models, s.modelFarClip, image, depth, pointIds);
    if (!s.models.wireFillUpload.empty()) s.models.wireFillUpload = std::vector<QVector3D>();
    if (s.fillCount && (!s.ready || !s.models.wireFillCount)) {
        s.fillSource = {};
        s.fillKeys = {};
        s.fillCount = 0;
    }
    if (s.ready) {
        if (s.models.liveTerrain && !s.models.terrainUpload.empty())
            s.models.terrainUpload = std::vector<CompactWorldVertex>();
        s.models.uploadedVertices = s.residentVertices;
        s.models.uploadedIndices = s.residentIndices;
        s.models.posePatches.clear();
    }
    if (s.changedBrush >= 0) {
        if (s.ready) {
            s.staticKey->brushes = std::move(s.pendingWorld);
            if (s.appendStart>=0 && s.overflow.empty())
                s.staticBytes += qsizetype(s.vertices.size()*sizeof(Vertex));
        } else s.staticBytes = 0;
    }
    // Layout ranges and patches are in logical vertices, irrespective of
    // the byte stride of the native resident buffer.
    const auto logicalBytes=compact ? s.largeVertexCount*sizeof(Vertex) : mesh.size_bytes();
    if (!preserve || !s.ready) s.finishUpload(s.ready ? qsizetype(logicalBytes) : 0);
    return s.ready;
}
} // namespace gams
