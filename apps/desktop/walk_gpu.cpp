#include "walk_gpu.h"
#include "view_bvh.h"
#include <QElapsedTimer>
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
#include <QMatrix4x4>
#include <cstddef>
#include <algorithm>
#include <bit>
#include <array>
#include <list>
#include <map>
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
};
// Keep the existing streamed path for scenes that would require a large initial upload.
constexpr qsizetype staticBufferLimit = 16 * 1024 * 1024;
// Dense MAP worlds and selections share the same resident buffer. A 100k
// brush terrain can exceed 200 MiB even with just one material. Use the same
// ceiling for the initial CPU build and the device allocation, otherwise
// every camera movement falls back to rebuilding the visible triangles.
constexpr qsizetype denseBufferLimit = 256ll << 20;
constexpr size_t wireLimit(bool large) {
    return large && sizeof(void*)==8 ? 1536u<<20 : 128u<<20;
}
constexpr qsizetype textureCacheLimit = 128 * 1024 * 1024;
constexpr qsizetype rgba32fBytes = 4 * sizeof(float);
size_t staticVertexBudget(const StaticBrushKey& key) {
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
    qsizetype bytes = 0;
    for (const auto& solid : key.brushes) {
        if (solid.displayGroups & key.hiddenGroups) continue;
        for (const auto& face : solid.faces) {
            if (!key.fixedBspTextures && face.texture.startsWith('+')) return 0;
            bytes += qMax<qsizetype>(0, face.vertices.size() - 2) * 3 * sizeof(Vertex);
            // Bound the CPU-side copy separately from the resident GPU prefix.
            if (bytes > (key.denseSelection ? denseBufferLimit : 8*staticBufferLimit)) return 0;
        }
    }
    qsizetype textureBytes = 0;
    for (const auto& image : key.textures) {
        textureBytes += qsizetype(image.width()) * image.height() * 4;
        if (textureBytes > textureCacheLimit) return 0;
    }
    return size_t(bytes) / sizeof(Vertex);
}
} // namespace
struct WalkGpu::State {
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
    };
    std::list<SpriteTexture> spriteLru;
    QHash<SpriteKey, std::list<SpriteTexture>::iterator> spriteFrames;
    // A queued texture stays pinned until the next begin(). Most visible
    // sprites use one of a handful of timelines, even on very large maps.
    struct SpriteSlot { const spr::Sprite* asset{}; int index{}; unsigned id{}; };
    std::array<SpriteSlot,256> spriteSlots{};
    quint64 spriteEpoch{};
    qsizetype spriteBytes{};
    QList<float> overlayDepth;
    WalkBatch walk;
    bool vulkan{};
    static constexpr unsigned white = 0;
    ModelGpuFrame models;
    using ModelKey = std::tuple<const mdl::Model*, int, int, int, bool, bool, bool, bool>;
    using BatchRange = std::pair<int, int>;
    struct FramePose { BatchRange batches; std::optional<ViewBounds> bounds; };
    std::map<ModelKey, FramePose> modelBatches;
    struct ResidentPose {
        std::weak_ptr<const mdl::Model> mesh;
        BatchRange batches;
        ViewBounds bounds;
        std::vector<MapModel::BindVertex> bind;
        std::vector<ViewBounds> blocks;
        QList<QMatrix4x4> bones;
        // Re-evaluate only blocks touched by a changed bone. Use posed
        // triangle corners for culling, just like the uncached path.
        void animate(ModelGpuFrame& frame, const MapModel& model, double seconds) {
            const auto next = model.poseAt(seconds);
            if (bones == next) return;
            const size_t base = frame.batches[batches.first].first;
            constexpr size_t stride = 96;
            const bool initial = bones.isEmpty();
            std::vector<quint8> moved(next.size(),initial);
            if (!initial)
                for (int i=0; i<next.size(); ++i) moved[i] = bones.at(i) != next[i];
            blocks.resize((bind.size()+stride-1)/stride);
            for (size_t i=0; i<bind.size(); i+=stride) {
                auto& box = blocks[i/stride];
                const auto end = std::min(i+stride,bind.size());
                if (!initial && std::none_of(bind.begin()+i,bind.begin()+end,
                        [&](const auto& v) { return moved[v.bone]; })) continue;
                for (size_t j=i; j<end; ++j) {
                    auto& dst = frame.vertices[base+j];
                    if (!initial) {
                        const auto p = next[bind[j].bone].map(bind[j].position);
                        dst.x = p.x();
                        dst.y = p.y();
                        dst.z = p.z();
                    }
                    const QVector3D p(dst.x,dst.y,dst.z);
                    if (j==i) box = {p,p};
                    else box.include({p,p});
                }
                if (!initial && base+i < frame.uploadedVertices) {
                    auto& patches = frame.posePatches;
                    if (!patches.empty() && patches.back().end == base+i) patches.back().end = base+end;
                    else patches.push_back({base+i,base+end});
                }
            }
            bounds = blocks.front();
            for (const auto& box : blocks) bounds.include(box);
            bones = next;
        }
    };
    std::map<ModelKey, ResidentPose> residentPoses;
    size_t residentVertices{}, residentBatches{}, residentIndices{};
    float modelFarClip{};
    QString device;
    bool attempted{}, ready{}, filter{}, nativeSky{};
    struct DiffuseTexture {
        unsigned id{};
        qsizetype bytes{};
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
    bool allowLarge{};
    qsizetype textureLimit() const {
        return allowLarge && backend->largeHeap() ? 2 * textureCacheLimit : textureCacheLimit;
    }
    std::vector<Vertex> vertices;
    std::vector<Batch> batches;
    std::vector<Batch> staticBatches;
    ViewBvh spatial;
    std::vector<Batch> chunks, visible, splitDraws, previewDraws;
    std::vector<Vertex> overflow;
    int residentEnd{};
    size_t reservedVertices{};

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
    using Interval = std::pair<int,int>;
    QHash<QPair<int,int>,Interval> ranges;
    int changedBrush{-1};
    int appendStart{-1}; // Absolute vertex offset of new world geometry.
    int patchCount{};
    QList<SceneBrush> pendingWorld;
    // Only a single opaque brush with identical draw layout is eligible.
    // The draft cache shares the immutable faces of every unchanged brush.
    bool reuseWorldLayout(const QList<SceneBrush>& next) {
        const auto& old = staticKey->brushes;
        if (!vulkan || !staticBytes || models.wire || bspMarkers || next.size()<old.size() ||
            !staticKey->large || staticKey->hiddenGroups || staticKey->style==RenderStyle::SmoothingGroups ||
            staticKey->style==RenderStyle::LightmapGrid || chunks.empty()) return false;
        const bool growing = next.size()>old.size();
        if (growing && staticKey->style!=RenderStyle::Textured && staticKey->style!=RenderStyle::Flat)
            return false;
        int change = -1;
        for (int i=0;i<old.size();++i) {
            const auto& a = old.at(i);
            const auto& b = next.at(i);
            if (a.entity!=b.entity || a.index!=b.index || a.displayGroups!=b.displayGroups ||
                a.renderMode!=b.renderMode || a.renderAmount!=b.renderAmount ||
                a.renderEffect!=b.renderEffect || a.lightmapStep!=b.lightmapStep) return false;
            if (a.faces.isSharedWith(b.faces)) continue;
            if (growing || change>=0 || b.renderMode || a.faces.size()!=b.faces.size()) return false;
            change = i;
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
                    if (name.startsWith('+') || name=="SKY" || textureDisplayGroup(name) ||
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
        const auto& solid = next.at(change);
        const auto range = ranges.value({solid.entity,solid.index});
        if (range.second<=range.first || size_t(range.second)*sizeof(Vertex)>size_t(staticBytes)) return false;
        int count = 0;
        for (int j=0;j<solid.faces.size();++j) {
            const auto& a = old.at(change).faces.at(j);
            const auto& b = solid.faces.at(j);
            if (a.texture!=b.texture || b.texture.startsWith('+') || textureDisplayGroup(b.texture.toUpper()) ||
                b.texture.compare("SKY",Qt::CaseInsensitive)==0 || b.vertices.size()<3 ||
                a.vertices.size()!=b.vertices.size()) return false;
            count += int(b.vertices.size()-2)*3;
        }
        if (count!=range.second-range.first) return false;
        changedBrush = change;
        patchCount = count;
        models.worldPatchFirst = range.first;
        return true;
    }
    bool preparePatch() {
        if (vertices.size()!=size_t(patchCount)) return false;
        if (appendStart>=0) {
            buildChunks(appendStart);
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
                spatial.extend(int(chunk-chunks.cbegin()),box);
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
    const std::vector<Batch>& tintVisible() {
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
    void buildChunks(int offsetBase = 0) {
        if (!offsetBase) chunks.clear();
        const auto priorCount = chunks.size();
        for (const auto& batch : batches) {
            if (batch.count <= 0) continue;
            if (staticKey->batch && !batch.sky && batch.light == white && chunks.size()>priorCount) {
                auto& prev = chunks.back();
                if (!prev.sky && prev.light == white && prev.count + batch.count <= 576) {
                    int slot = 0;
                    if (batch.diffuse != prev.diffuse) {
                        slot = 1;
                        while (slot <= 7 && prev.extra[slot-1] && prev.extra[slot-1] != batch.diffuse) ++slot;
                    }
                    if (slot < 8) {
                        if (slot) {
                            prev.extra[slot-1] = batch.diffuse;
                            for (int i=batch.first; i<batch.first+batch.count; ++i)
                                vertices[i].s = float(slot);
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
        spatial.build(int(chunks.size()), [&](int i) {
            if (size_t(i)<priorCount) return prior.bounds(i);
            const auto& b = chunks[i];
            auto at = [&](int j) -> const Vertex& {
                return vertices[models.wire ? models.wallIndices[j] : j-offsetBase];
            };
            const auto& v = at(b.first);
            ViewBounds box{{v.x,v.y,v.z},{v.x,v.y,v.z}};
            for (int j=b.first+1; j<b.first+b.count; ++j) {
                const auto& p = at(j);
                const QVector3D point(p.x,p.y,p.z);
                box.include({point,point});
            }
            return box;
        });
    }
    void partitionWorld() {
        overflow.clear();
        if (models.wire || !staticKey) return;
        // A large, stationary MAP or selection is redrawn at every camera tick.
        // Try one contiguous allocation on roomy devices, retaining the usual
        // 64/32/16 MiB prefix and streamed tail if the request is rejected.
        const size_t bytesNeeded = vertices.size()*sizeof(Vertex);
        if (staticKey->denseSelection && bytesNeeded>(64u<<20) && bytesNeeded<=denseBufferLimit &&
            backend->reserveWorld(bytesNeeded)) {
            reservedVertices = vertices.size();
            residentEnd = int(vertices.size());
            return;
        }
        residentEnd = reserveWorldPrefix(vertices.size(),staticKey->large,[&](size_t bytes) {
            // Allow a few creations without replacing the resident buffer.
            // Never exceed the normal 64 MiB budget or require extra space.
            if (staticKey->large && !bspMarkers && bytes >= (4u<<20) &&
                bytes==vertices.size()*sizeof(Vertex) && bytes <= (62u<<20) &&
                backend->reserveWorld(bytes+(2u<<20))) {
                reservedVertices = (bytes+(2u<<20))/sizeof(Vertex);
                return true;
            }
            reservedVertices = bytes/sizeof(Vertex);
            return backend->reserveWorld(bytes);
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
        // A bit per chunk keeps source order without sorting every camera turn.
        if (cull && chunks.size() >= 8) {
            visibleMask.assign((chunks.size()+63)/64,0);
            frame.culled = frame.chunks;
            spatial.query(ViewFrustum(world, 2*focal, -2*focal*size.width()/size.height(), farZ),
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
        if (frame.culled) {
            for (size_t w=0; w<visibleMask.size(); ++w)
                for (auto bits=visibleMask[w]; bits; bits &= bits-1)
                    append(chunks[w*64+std::countr_zero(bits)]);
        } else {
            for (const auto& b : chunks) append(b);
        }
        frame.visibilityMs = clock.nsecsElapsed()/1.e6;
        return tintVisible();
    }
    std::optional<StaticBrushKey> staticKey;
    QList<qsizetype> compositedBrushes;
    std::vector<ToolFace> toolFaces;
    std::vector<size_t> toolOffsets;
    BrushPass pass{BrushPass::Stream};
    bool fitsStatic{}, checkedStatic{}, wireOpacity{};
    int wireFrame{-1};
    qsizetype staticBytes{};

    // Marker vertices already contain the face colours and world positions.
    // Only their picking IDs differ. Keep the original order and never edit
    // resident model batches, even if those use the same white texture.
    void batchMarkers() {
        size_t kept = 0;
        for (size_t i = 0; i < models.draws.size(); ++i) {
            const auto& draw = models.draws[i];
            if (draw.marker && kept) {
                const auto& last = models.draws[kept-1];
                if (last.marker && last.selectionTint == draw.selectionTint && last.view == draw.view) {
                    auto& run = models.batches[last.firstBatch];
                    const auto& next = models.batches[draw.firstBatch];
                    if (run.first + run.count == next.first) {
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
    void batchSprites() {
        auto& layers = models.overlays;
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
                    models.vertices[batch.first].b = float(slot+1);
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
        staticBytes = 0;
        staticBatches.clear();
        if (pass == BrushPass::Upload && bytes > 0) {
            staticBytes = bytes;
            staticBatches.swap(batches);
            std::vector<Vertex>().swap(vertices);
            if (models.wire) std::vector<quint32>().swap(models.wallIndices);
        } else if (!checkedStatic) staticKey.reset();
    }
    auto retireSprite(std::list<SpriteTexture>::iterator it) {
        backend->releaseTexture(it->id);
        cacheBytes -= it->bytes;
        spriteBytes -= it->bytes;
        spriteFrames.remove(it->key);
        return spriteLru.erase(it);
    }
    unsigned spriteTexture(const std::shared_ptr<const spr::Sprite>& asset, int index) {
        const SpriteKey key{asset.get(),index};
        if (const auto found = spriteFrames.constFind(key); found != spriteFrames.cend()) {
            auto it = found.value();
            if (it->used != spriteEpoch) {
                spriteLru.splice(spriteLru.end(),spriteLru,it);
                it->used = spriteEpoch;
            }
            return it->id;
        }
        const auto size = asset->frames[index].size;
        // Preserve the single-frame decode limit. A size cap alone does not
        // bound descriptor and allocation overhead for thousands of tiny frames.
        if (qint64((size.width()+3)&~3)*size.height() > (16ll<<20)) return 0;
        auto pixels = asset->image(index);
        if (pixels.isNull()) return 0;
        const auto id = backend->colorTexture(pixels.convertToFormat(QImage::Format_RGBA8888));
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
        if (!entry.id) {
            // The Vulkan backend can upload the editor's native little-endian
            // ARGB32 storage. The comparison backend requires RGBA.
            const bool native = vulkan && Q_BYTE_ORDER == Q_LITTLE_ENDIAN &&
                image.format() == QImage::Format_ARGB32 && image.bytesPerLine() == image.width()*4;
            const auto rgba = native ? image : image.convertToFormat(QImage::Format_RGBA8888);
            entry.bytes = rgba.sizeInBytes();
            entry.id = backend->colorTexture(rgba);
            if (entry.id) entry.bytes += backend->mipBytes(entry.id);
            if (!entry.id) ready = false;
            cacheBytes += entry.bytes;
        }
        return entry.id;
    }
    void clearGeometry() {
        clearModelGeometry();
        overflow = std::vector<Vertex>();
        models.wallIndices.clear();
        staticKey.reset();
        staticBatches.clear();
        staticBytes = 0;
    }
    // WAD reloads can replace individual pixel buffers without changing the
    // document. Retire keys that disappeared, retaining aliases and unchanged
    // materials. This runs before any geometry for the new key is submitted.
    void retireMaterials(const QHash<QString,QImage>& current) {
        if (!staticKey || staticKey->textures.isSharedWith(current)) return;
        QSet<qint64> retained;
        retained.reserve(current.size());
        for (const auto& image : current) retained.insert(image.cacheKey());
        bool invalidated = false;
        for (const auto& image : std::as_const(staticKey->textures)) {
            const auto key = image.cacheKey();
            if (retained.contains(key)) continue;
            const auto it = textures.find(key);
            if (it == textures.end()) continue;
            if (!invalidated) {
                clearModelGeometry();
                invalidated = true;
            }
            backend->releaseTexture(it->id);
            cacheBytes -= it->bytes;
            textures.erase(it);
        }
    }
    void trimVulkanCache() {
        // Read last frame's actual draws before begin() resets the transient batches.
        QSet<unsigned> active;
        for (const auto& batch : pass == BrushPass::Stream ? batches : staticBatches) {
            active.insert(batch.diffuse);
            active.insert(batch.light);
        }
        for (const auto& draw : models.draws)
            for (int i = draw.firstBatch; i < draw.endBatch; ++i) {
                active.insert(models.batches[i].diffuse);
                for (auto id : models.batches[i].extra) if (id) active.insert(id);
            }
        for (const auto& overlay : models.overlays) {
            active.insert(overlay.batch.diffuse);
            for (auto id : overlay.batch.extra) if (id) active.insert(id);
        }

        // Cached batches contain texture IDs. Rebuild them after any eviction.
        clearGeometry();
        for (bool allowActive : {false, true}) {
            auto evict = [&](unsigned id, qsizetype bytes) {
                if (cacheBytes <= textureLimit() || (!allowActive && active.contains(id))) return false;
                backend->releaseTexture(id);
                cacheBytes -= bytes;
                return true;
            };
            textures.removeIf([&](auto it) { return evict(it.value().id, it.value().bytes); });
            std::erase_if(lights, [&](const auto& item) {
                if (cacheBytes<=textureLimit() || (!allowActive && active.contains(item.second.id))) return false;
                releaseLight(item.second);
                return true;
            });
            if (cacheBytes <= textureLimit()) break;
        }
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
void WalkGpu::discardDocument() {
    auto& s = *state;
    // Keep the device, window, pipelines and size-dependent targets.
    s.clearCache();
    s.backend->discardGeometry();
    s.models = {};
    s.modelBatches.clear();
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
    s.batches = std::vector<Batch>();
    s.chunks = std::vector<Batch>();
    s.visibleMask = std::vector<quint64>();
    s.visible = std::vector<Batch>();
    s.tinted = std::vector<Batch>();
    s.pass = BrushPass::Stream;
}
std::shared_ptr<VulkanRayDevice> WalkGpu::rayDevice() {
    return state->backend->rayDevice();
}
void WalkGpu::configurePresentation(QWindow* parent, const QRect& area, const QRegion& mask) {
    configurePresentation(parent,area,mask,{});
}
void WalkGpu::configurePresentation(QWindow* parent, const QRect& area, const QRegion& mask, const QImage& guides) {
    state->backend->configurePresentation(parent, area, mask, guides);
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
qsizetype WalkGpu::staticBufferBytes() const { return state->staticBytes; }
std::span<const SceneBrush> WalkGpu::changedWorldBrushes() const {
    const auto& s = *state;
    if (s.changedBrush<0) return {};
    return {s.pendingWorld.constData()+s.changedBrush,
            s.appendStart>=0 ? size_t(s.pendingWorld.size()-s.changedBrush) : size_t(1)};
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
    for (auto it=s.spriteLru.begin(); it!=s.spriteLru.end();) {
        if (it->owner.expired()) it = s.retireSprite(it);
        else ++it;
    }
    if (s.vulkan && s.filter == filter && !first) {
        const auto limit = s.textureLimit();
        while (!s.spriteLru.empty() && (s.spriteBytes > limit/2 || s.cacheBytes > limit))
            s.retireSprite(s.spriteLru.begin());
        if (s.cacheBytes > limit) s.trimVulkanCache();
    }
    if (std::any_of(s.residentPoses.begin(), s.residentPoses.end(),
                    [](const auto& entry) { return entry.second.mesh.expired(); }))
        s.clearModelGeometry();
    s.models.batches.resize(s.residentBatches);
    s.models.vertices.resize(s.residentVertices);
    s.models.wire = false;
    s.models.shadeWorld = false;
    s.models.actorIndices.resize(s.residentIndices);
    s.models.hasInstances = false;
    s.models.draws.clear();
    s.models.overlays.clear();
    s.modelBatches.clear();
    // A cancelled frame may already have changed the CPU pose.
    if (!s.models.posePatches.empty()) {
        s.models.uploadedVertices = 0;
        s.models.posePatches.clear();
    }
    s.vertices.clear();
    s.batches.clear();
    s.previewDraws.clear();
    s.pass = BrushPass::Stream;
    s.checkedStatic = false;
    s.changedBrush = -1;
    s.appendStart = -1;
    s.pendingWorld = {};
    s.models.worldPatchFirst = -1;
    s.attempted = true;
    if (s.filter != filter || s.cacheBytes > s.textureLimit()) s.clearCache();
    s.filter = filter;
    s.ready = s.backend->begin(size, focal, filter, masked, gridStep, uvGrid);
    if (s.ready && first) s.device = s.backend->deviceName();
    return s.ready;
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
    s.models.wire = style == RenderStyle::Wireframe;
    denseSelection = denseSelection && large && sizeof(void*)==8 && !s.models.wire && !s.bspMarkers;
    const bool batch = s.vulkan && camera.batchTextures && !s.models.wire;
    s.cull = camera.spatialCulling;
    const bool fixedBspTextures = (s.bspMarkers || large) && camera.animationFrame < 0;
    const auto& key = s.staticKey;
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
    const bool reset = !key || (s.models.wire && s.wireOpacity && s.wireFrame != camera.animationFrame) ||
        key->large != large || key->batch != batch ||
        (key->denseSelection!=denseSelection && (!s.fitsStatic || !s.overflow.empty() ||
            s.staticBytes>(64ll<<20) || !key->brushes.isSharedWith(scene.brushes))) ||
        !key->textures.isSharedWith(textures) ||
        key->selectedBspEntity != selectedBspEntity || key->fixedBspTextures != fixedBspTextures ||
        key->style != style || key->hiddenGroups != hiddenGroups || key->entityOpacity != camera.entityOpacity ||
        key->dynamicSky != camera.dynamicSky || key->nativeSky != s.nativeSky || key->transparentToolTextures != camera.transparentToolTextures;
    const bool changed = !reset && !key->brushes.isSharedWith(scene.brushes);
    if (changed && s.reuseWorldLayout(scene.brushes)) {
        if (s.changedBrush >= 0) s.pendingWorld = scene.brushes;
        else s.staticKey->brushes = scene.brushes;
    } else if (reset || changed) {
        s.retireMaterials(textures);
        s.staticKey.emplace(StaticBrushKey{scene.brushes, textures, style, hiddenGroups, camera.entityOpacity,
                                           camera.dynamicSky, s.nativeSky, camera.transparentToolTextures,
                                           fixedBspTextures, selectedBspEntity, large, batch, denseSelection});
        const auto vertexBudget = staticVertexBudget(*s.staticKey);
        s.fitsStatic = vertexBudget != 0 && (large || s.models.wire ||
                       vertexBudget <= staticBufferLimit / sizeof(Vertex));
        s.models.wallIndices.clear();
        s.overflow.clear();
        s.wireFrame = camera.animationFrame;
        s.wireOpacity = s.models.wire && camera.entityOpacity &&
            std::any_of(scene.brushes.cbegin(),scene.brushes.cend(),[](const auto& b){return b.hasAnimatedOpacity();});
        if (s.fitsStatic) {
            s.vertices.reserve(vertexBudget);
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
                        const int group = textureDisplayGroup(face.texture.toUpper());
                        if (group) {
                            composited = true;
                            if (cacheTools && !(hiddenGroups & group) && face.vertices.size() >= 3) {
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
    if (!s.staticBytes) s.ranges.clear();
    if (!s.staticBytes || s.appendStart>=0) s.highlightKeys = {};
    s.world = view;
    s.farZ = camera.farClip;
    s.backend->setWorld(view, camera.farClip);
    return s.pass;
}
void WalkGpu::wireBrush(const SceneBrush& brush, int hiddenGroups) {
    auto& s = *state;
    auto& indices = s.models.wallIndices;
    const int first = int(indices.size());
    const int base = int(s.vertices.size());
    // Keep insertion order and exact equality. Tiny brushes are faster with
    // a linear scan. Larger ones use local tables with a bounded load factor.
    const bool indexed = brush.faces.size()>=16;
    std::array<int,1024> points, edges;
    if (indexed) {
        points.fill(-1);
        edges.fill(-1);
    }
    auto bits = [](float v) { return v==0 ? 0u : std::bit_cast<quint32>(v); };
    auto slot = [](quint32 h) { return ((h ^ (h>>16))*0x9e3779b9u)>>22; };
    auto vertex = [&](const QVector3D& p) {
        auto same = [&](int i) {
            const auto& v = s.vertices[i];
            return p == QVector3D(v.x,v.y,v.z);
        };
        if (indexed && s.vertices.size()-base<512) {
            auto i = slot(bits(p.x())*73856093u ^ bits(p.y())*19349663u ^ bits(p.z())*83492791u);
            while (points[i]>=0) {
                if (same(points[i])) return quint32(points[i]);
                i = (i+1)&1023;
            }
            points[i] = int(s.vertices.size());
        } else {
            for (int i=base; i<int(s.vertices.size()); ++i)
                if (same(i)) return quint32(i);
        }
        s.vertices.push_back({p.x(),p.y(),p.z(),0,0,0,0,164/255.f,197/255.f,212/255.f});
        return quint32(s.vertices.size()-1);
    };
    // Only compare edges inside this brush. Faces with a different display
    // group are filtered before insertion, so hiding one cannot erase a seam.
    for (const auto& face : brush.faces) {
        if (face.vertices.size()<3 || (hiddenGroups && (hiddenGroups & textureDisplayGroup(face.texture.toUpper())))) continue;
        auto a = vertex(face.vertices.last());
        for (auto p : face.vertices) {
            const auto b = vertex(p);
            bool duplicate = a == b;
            auto same = [&](size_t i) {
                return (indices[i]==a && indices[i+1]==b) || (indices[i]==b && indices[i+1]==a);
            };
            if (indexed && indices.size()-first<1024 && !duplicate) {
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
    if (int(indices.size()) == first) return;
    s.ranges[{brush.entity,brush.index}] = {first,int(indices.size())};
    if (s.batches.empty()) s.batches.push_back({s.white,s.white,0,0});
    s.batches.back().count = int(indices.size());
}

void WalkGpu::wireSprite(QRectF bounds, float z, bool selected) {
    auto& s = *state;
    auto& frame = s.models;
    const auto start = quint32(frame.vertices.size());
    const float k = z / (s.viewport.width()*s.focal);
    for (auto p : {bounds.topLeft(),bounds.topRight(),bounds.bottomRight(),bounds.bottomLeft()})
        frame.vertices.push_back({float(p.x()-s.viewport.width()*.5)*k,float(s.viewport.height()*.5-p.y())*k,z,
                                  0,0,0,0,164/255.f,197/255.f,212/255.f});
    const int batch = int(frame.batches.size());
    frame.batches.push_back({s.white,s.white,int(frame.actorIndices.size()),8});
    for (int i : {0,1,1,2,2,3,3,0}) frame.actorIndices.push_back(start+i);
    frame.draws.push_back({{}, {}, selected ? 1.f : 0.f,batch,batch+1});
    s.modelFarClip = s.farZ;
}

void WalkGpu::stationaryHighlight(const BrushKeys& selection, int entity, int brush) {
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

void WalkGpu::reserveWalkVertices(bool last) {
    auto& s = *state;
    // Reserve once for the surviving fans, keeping amortized growth across
    // windows. Avoid copying large vertex streams during the first turn.
    size_t count = s.vertices.size();
    for (const auto& q : s.walk.workers)
        for (const auto& face : q.faces) count += (face.count-2)*3;
    const auto cap = s.vertices.capacity();
    if (count>cap) s.vertices.reserve(last ? count : std::max(count,cap+cap/2));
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

void WalkGpu::faceSpan(std::span<const WalkViewVertex> poly, FaceKey key, const QImage* image, QRgb flat, float shade,
                   const WalkLightmap* lighting, bool selected, bool sky, QRect blendBounds, int alpha, bool transientWorld) {
    auto& s = *state;
    unsigned diffuse = s.white, light = s.white;
    int layer = -1;
    if (image && image->isNull())
        image = nullptr;
    if (image) {
        diffuse = s.diffuseTexture(*image);
        flat = qRgb(255, 255, 255);
    }
    if (lighting && s.vulkan && lighting->ambientOnly) {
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
    const int start = int(vertices.size());
    const float offset = s.filter ? .5f : 0.f;
    auto append = [&](const WalkViewVertex& p) {
        vertices.push_back(
            {p.view.x(), p.view.y(), p.view.z(), image ? float(p.uv.x() + offset) / image->width() : 0,
             image ? float(p.uv.y() + offset) / image->height() : 0,
             lighting ? float((p.plane.x() - lighting->u0) * lighting->us + .5) / lighting->width :
                        (overlay ? float(alpha) : 0.f),
             lighting ? float((p.plane.y() - lighting->v0) * lighting->vs + .5) / lighting->height : faceShade,
             qRed(flat) * shade / 255.f, qGreen(flat) * shade / 255.f, qBlue(flat) * shade / 255.f,
             layer>=0 ? float(-1-2*layer-int(selected)) : (selected ? 2.f / 3.f : 0.f),
             float(p.plane.x()), float(p.plane.y()), float(p.uv.x()), float(p.uv.y())});
    };
    for (size_t i = 2; i < poly.size(); ++i) {
        append(poly[0]);
        append(poly[i - 1]);
        append(poly[i]);
    }
    const int count = int(vertices.size()) - start;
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
    if (!s.batches.empty() && s.batches.back().diffuse == diffuse && s.batches.back().light == light && s.batches.back().sky == sky)
        s.batches.back().count += count;
    else
        s.batches.push_back({diffuse, light, start, count, sky});
}
bool WalkGpu::bspMarkers() const { return state->bspMarkers; }
void WalkGpu::requireOverlayDepth(bool enabled) { state->requireDepth = enabled; }
bool WalkGpu::requiresOverlayDepth() const { return state->requireDepth; }
void WalkGpu::setBspMarkers(bool enabled) { state->bspMarkers = enabled; }
bool WalkGpu::spriteOverlay(const MapSprite& sprite, int index, const QRectF& bounds,
                            float z, int alpha, bool additive, bool batchTextures, bool selected) {
    auto& s = *state;
    if (!s.vulkan || !sprite.asset || index < 0 || index >= sprite.asset->frames.size()) return false;
    // The projection pass has already rejected off-screen sprites. For
    // interior quads avoid intersecting two floating point rectangles.
    QRect visible;
    if (bounds.width()>0 && bounds.height()>0 && bounds.left()>=0 && bounds.top()>=0 &&
        bounds.right()<=s.viewport.width() && bounds.bottom()<=s.viewport.height()) {
        const int x = int(bounds.left()), y = int(bounds.top());
        visible = QRect(x,y,int(std::ceil(bounds.right()))-x,int(std::ceil(bounds.bottom()))-y);
    } else {
        visible = bounds.intersected(QRectF(QPointF(),s.viewport)).toAlignedRect();
    }
    if (visible.isEmpty()) return true;
    const auto& info = sprite.asset->frames[index];
    auto& slot = s.spriteSlots[unsigned(sprite.timeline)%s.spriteSlots.size()];
    if (!slot.id || slot.asset != sprite.asset.get() || slot.index != index)
        slot = {sprite.asset.get(),index,s.spriteTexture(sprite.asset,index)};
    const auto diffuse = slot.id;
    if (!diffuse) return false;
    const float k = z / (s.viewport.width() * s.focal);
    auto& frame = s.models;
    const auto start = int(frame.vertices.size());
    // One record per sprite. Store opposite clipped corners in position.xy
    // and uv, leaving the original fractional bounds for pixel-center sampling.
    const float cx = s.viewport.width()*.5f, cy = s.viewport.height()*.5f;
    frame.vertices.push_back({(visible.left()-cx)*k, (cy-visible.top())*k, z,
        (visible.right()+1-cx)*k, (cy-(visible.bottom()+1))*k,
        float(alpha), additive ? 2.f : 1.f, 0,0,0,selected ? 1.f : 0.f,
        float(bounds.x()),float(bounds.y()),float(info.size.width()/bounds.width()),
        float(info.size.height()/bounds.height())});
    frame.overlays.push_back({{diffuse,0,start,1},visible,batchTextures});
    frame.overlays.back().batch.sprite = true;
    return true;
}

void WalkGpu::marker(const ScenePoint& point, const EditorCamera& camera, const QMatrix4x4& view, bool selected) {
    auto& frame = state->models;
    const auto eye = camera.eye - point.position;
    const bool teleport = point.isTeleportDestination();
    constexpr std::array<QRgb, 3> bspColors{qRgb(214, 0, 208), qRgb(255, 23, 229), qRgb(255, 110, 246)};
    const auto& colors = state->bspMarkers ? bspColors : teleport ? teleportMarkerColors : pointMarkerColors;
    constexpr QPoint corners[]{{-1,-1},{1,-1},{1,1},{-1,1}};
    const int first = int(frame.vertices.size());
    auto vertex = [&](QVector3D pos, QPoint uv, QRgb color) {
        frame.vertices.push_back({pos.x(), pos.y(), pos.z(), float(uv.x()), float(uv.y()),
                                  0, 0, qRed(color)/255.f, qGreen(color)/255.f, qBlue(color)/255.f, 0, 0, 0, 0, 0});
    };
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(eye[axis]) <= pointCubeHalfSize) continue;
        for (int i : {0,1,2,0,2,3}) {
            auto pos = point.position;
            pos[axis] += std::copysign(pointCubeHalfSize, eye[axis]);
            pos[(axis+1)%3] += corners[i].x()*pointCubeHalfSize;
            pos[(axis+2)%3] += corners[i].y()*pointCubeHalfSize;
            vertex(pos, corners[i], colors[axis]);
        }
    }
    if (teleport && !point.forward.isNull())
        for (auto pos : teleportArrowTriangles(point, camera)) vertex(pos, {}, entityDirectionColor);
    if (first == int(frame.vertices.size())) return;
    const int batch = int(frame.batches.size());
    frame.batches.push_back({state->white,state->white,first,int(frame.vertices.size())-first});
    const quint32 id = quint32(point.entity)+1;
    frame.draws.push_back({view,{qRed(id)/255.f,qGreen(id)/255.f,qBlue(id)/255.f,qAlpha(id)/255.f},
                           selected ? -1.f : 0.f,batch,batch+1,true});
    state->modelFarClip = camera.farClip;
}
void WalkGpu::model(const MapModel& model, const EditorCamera& camera, const QMatrix4x4& view,
                    RenderStyle style, int entity, bool selected) {
    auto& s = *state;
    auto& frame = s.models;
    frame.hasInstances = true;
    ++s.frame.models;
    const auto& sequences = model.mesh->sequences;
    const bool animated = model.sequence >= 0 && model.sequence < sequences.size() &&
                          sequences[model.sequence].frames > 1;
    const bool updatePose = animated && !frame.wire && s.vulkan && camera.largeCache && camera.batchTextures;
    const bool cacheable = updatePose || camera.modelSeconds == 0 || !animated;
    const auto key = std::make_tuple(model.mesh.get(), model.sequence, model.body, model.skin,
                                     style == RenderStyle::Flat, camera.batchTextures, updatePose, frame.wire);
    auto [entry, inserted] = s.modelBatches.try_emplace(key);
    const auto resident = inserted && cacheable ? s.residentPoses.find(key) : s.residentPoses.end();
    if (inserted && resident != s.residentPoses.end()) {
        if (updatePose) resident->second.animate(frame,model,camera.modelSeconds);
        entry->second = {resident->second.batches,resident->second.bounds};
    } else if (inserted) {
        const int firstBatch = int(frame.batches.size());
        const size_t firstVertex = frame.vertices.size();
        MapModel local;
        local.mesh = model.mesh;
        local.sequence = model.sequence;
        local.body = model.body;
        local.skin = model.skin;
        const QImage* lastImage = nullptr;
        unsigned diffuse = s.white;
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
            const bool textured = style != RenderStyle::Flat && image && !image->isNull();
            if (image != lastImage) {
                diffuse = textured ? s.diffuseTexture(*image) : s.white;
                lastImage = image;
            }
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
        const bool retain = cacheable && firstVertex == s.residentVertices && size_t(firstBatch) == s.residentBatches &&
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
                auto& pose = s.residentPoses.emplace(key, State::ResidentPose{model.mesh, entry->second.batches, bounds}).first->second;
                if (updatePose) {
                    pose.bind = model.bindVertices();
                    pose.animate(frame,model,camera.modelSeconds);
                }
                s.residentVertices = frame.vertices.size();
                s.residentBatches = frame.batches.size();
                s.residentIndices = frame.actorIndices.size();
            }
        }
    }
    const auto transform = view * model.transform;
    if (camera.spatialCulling && entry->second.bounds &&
        !ViewFrustum(transform,2*s.focal,-2*s.focal*s.viewport.width()/s.viewport.height(),
                     camera.farClip)(*entry->second.bounds)) return;
    ++s.frame.visibleModels;
    const auto [first, end] = entry->second.batches;
    const quint32 id = quint32(entity) + 1;
    const QVector4D picking(qRed(id)/255.f, qGreen(id)/255.f, qBlue(id)/255.f, qAlpha(id)/255.f);
    frame.draws.push_back({transform, picking, selected ? (frame.wire ? 1.f : 2.f/3.f) : 0.f, first, end});
    s.modelFarClip = camera.farClip;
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
    if (cached && s.pass == BrushPass::Upload) {
        s.buildChunks();
        s.partitionWorld();
    }
    const bool tintStream = s.models.wire && !cached && !s.highlights.empty();
    if (tintStream) s.visible = s.batches;
    const auto& batches = tintStream ? s.tintVisible() : cached ? s.streamTail(s.visibleBatches(s.viewport)) :
                          s.pass == BrushPass::Reuse ? s.staticBatches : s.batches;
    // Keep the original batches and their texture IDs together. Reuse still
    // goes through prepareStaticBrushes and its full material/scene key.
    const bool preserve = s.vulkan && stationarySelection && s.pass == BrushPass::Stream &&
        s.staticBytes && s.staticKey && s.staticKey->brushes.isSharedWith(stationarySelection->brushes) &&
        s.vertices.size() <= staticBufferLimit / sizeof(Vertex);
    if (s.vulkan && !pointIds && s.models.draws.size() > 1) s.batchMarkers();
    if (s.vulkan && s.models.overlays.size() > 1) s.batchSprites();
    const auto mode = preserve ? BrushPass::StreamSelection : s.pass;
    s.ready = s.ready && s.backend->render(s.vertices, batches, mode, s.models, s.modelFarClip, image, depth, pointIds);
    if (s.ready) {
        s.models.uploadedVertices = s.residentVertices;
        if (s.models.wire) s.models.uploadedIndices = s.residentIndices;
        s.models.posePatches.clear();
    }
    if (s.changedBrush >= 0) {
        if (s.ready) {
            s.staticKey->brushes = std::move(s.pendingWorld);
            if (s.appendStart>=0 && s.overflow.empty())
                s.staticBytes += qsizetype(s.vertices.size()*sizeof(Vertex));
        } else s.staticBytes = 0;
    }
    if (!preserve || !s.ready) s.finishUpload(s.ready ? qsizetype(s.vertices.size() * sizeof(Vertex)) : 0);
    return s.ready;
}
} // namespace gams
