#pragma once
#include "editor_render.h"
#include "view_bvh.h"
#include "walk_coverage.h"
#include <QtConcurrentMap>
#include <QThreadPool>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace gams {
// MAP solids are convex. On a shared plane, subtract the earlier solid's
// footprint by walking its other half-spaces. Only the inside fragment needs
// the next cut. Outside fragments retain their winding and texture mapping.
class CoplanarFaces {
    using Polygon = QList<QVector3D>;
    using Pieces = QList<Polygon>;
    static bool subtract(const Polygon& input, const SceneBrush& cover,
                         const BrushSurface& common, Pieces& output) {
        Polygon inside = input;
        const auto start = output.size();
        for (const auto& side : cover.faces) {
            if (&side == &common) continue;
            auto distance = [&](QVector3D p) {
                return QVector3D::dotProduct(side.inward,p) - side.distance;
            };
            // Usually the preceding panel has already exposed a thin strip
            // entirely outside the remaining covers. Avoid splitting it again.
            bool positive = false, negative = false;
            for (const auto p : std::as_const(inside)) {
                const float d = distance(p);
                positive |= d>0;
                negative |= d<0;
                if (positive && negative) break;
            }
            if (!negative) continue;
            if (!positive) {
                output.resize(start);
                output.append(input);
                return false;
            }
            Polygon next, outside;
            auto a = inside.constLast();
            float da = distance(a);
            for (const auto b : std::as_const(inside)) {
                const float db = distance(b);
                if ((da<0 && db>0) || (da>0 && db<0)) {
                    const auto cut = a + (b-a)*(da/(da-db));
                    next.append(cut);
                    outside.append(cut);
                }
                if (db>=0) next.append(b);
                if (db<=0) outside.append(b);
                a = b;
                da = db;
            }
            output.append(std::move(outside));
            inside = std::move(next);
        }
        return true;
    }

    QList<SceneBrush> source, result;
    ViewBvh tree;
    QHash<QString,QImage> materials;
    int hidden{};
    bool masked{}, tools{};

    // An opaque cover can affect both earlier tool faces and later solids.
    // Revisit neighbours at both ends, including solids that no longer touch.
    bool update(const QList<SceneBrush>& next) {
        if (source.size()!=next.size() || next.size()<1024 || materials.isEmpty()) return false;
        std::vector<int> moved;
        for (int i=0;i<next.size();++i) {
            const auto& a = source.at(i);
            const auto& b = next.at(i);
            if (a.faces.isSharedWith(b.faces) && a.low==b.low && a.high==b.high &&
                a.entity==b.entity && a.index==b.index && a.displayGroups==b.displayGroups &&
                a.renderMode==b.renderMode && a.renderAmount==b.renderAmount && a.renderEffect==b.renderEffect &&
                a.axisAlignedBox==b.axisAlignedBox && a.lightmapStep==b.lightmapStep &&
                a.group==b.group && a.sourceDigest==b.sourceDigest && a.bevels.isSharedWith(b.bevels)) continue;
            if (moved.size()>=512) return false;
            moved.push_back(i);
        }
        if (moved.empty()) {
            source = next;
            return true;
        }
        std::vector<unsigned char> dirty(next.size());
        auto neighbours = [&](ViewBounds area) {
            tree.query([&](const ViewBounds& b){return b.intersects(area);},
                       [&](int j){dirty[j] = 1;});
        };
        for (int i : moved) {
            dirty[i] = 1;
            neighbours(tree.bounds(i));
            const ViewBounds bounds{next[i].low,next[i].high};
            tree.refit(i,bounds);
            neighbours(bounds);
        }
        // Identical instances below can inherit the preceding brush's cut.
        for (int i=1;i<next.size();++i)
            if (dirty[i-1] && (next[i].faces.isSharedWith(next[i-1].faces) ||
                source.at(i).faces.isSharedWith(source.at(i-1).faces))) dirty[i] = 1;
        // Keep separate outer lists so moving a single instance next frame
        // need not detach tens of thousands of stationary brushes.
        for (int i : moved) source[i] = next[i];
        for (int i=0;i<next.size();++i)
            if (dirty[i]) result[i] = next[i];
        resolve(dirty);
        return true;
    }
    struct Cut {
        int index;
        // Identical neighbours inherit the preceding cut in document order.
        std::optional<QList<BrushSurface>> faces;
    };
    using Cuts = std::vector<Cut>;
    void resolveRange(int first, int end, const std::vector<unsigned char>& dirty, Cuts& cuts) const {
        constexpr int maxNeighbours = 256;
        const auto& brushes = std::as_const(source);
        QHash<qint64,bool> opaque;
        auto eligible = [&](const SceneBrush& b) {
            return !b.renderMode && !(b.displayGroups & hidden) && b.faces.size()>=4 && b.faces.size()<=128;
        };
        auto drawable = [&](const QString& name) {
            return name!="SKY" && !name.startsWith('+') && !hiddenMapTexture(hidden,name);
        };
        std::vector<int> candidates;
        for (int i=first; i<end; ++i) {
            if (!dirty.empty() && !dirty[i]) continue;
            const auto& solid = brushes[i];
            if (!eligible(solid)) continue;
            // Identical instances already use identical triangles. Reuse any
            // cuts from earlier, different solids without repeating the search.
            if (i && eligible(brushes[i-1]) && solid.faces.isSharedWith(brushes[i-1].faces)) {
                cuts.push_back({i,std::nullopt});
                continue;
            }
            // A shared outward-facing patch needs positive overlap in all
            // three dimensions. Neighbours that merely touch cannot cover it.
            candidates.clear();
            int visits = 0;
            tree.query([&](const ViewBounds& box) {
                if (visits>maxNeighbours) return false;
                for (int k=0; k<3; ++k)
                    if (box.hi[k]<=solid.low[k] || box.lo[k]>=solid.high[k]) return false;
                return true;
            },[&](int j) {
                ++visits;
                if ((j<i || (tools && j>i)) && eligible(brushes[j])) candidates.push_back(j);
            });
            // Never cut from a partial query. BVH traversal order may change
            // after an unrelated edit, which would change the visible winner.
            if (visits>maxNeighbours || candidates.empty()) continue;
            // In a stack of offset panels, the preceding panel usually covers
            // the entire common area. Cut with it before more distant neighbours.
            std::sort(candidates.rbegin(),candidates.rend());
            QList<BrushSurface> replacement;
            bool changed = false;
            for (const auto& face : solid.faces) {
                const auto name = face.texture.toUpper();
                const bool tool = tools && isTransparentToolTexture(name);
                Pieces pieces;
                bool trimmed = false;
                if (face.vertices.size()>=3 && drawable(name)) {
                    for (int j : candidates) {
                        // Opaque surfaces write depth before the tool pass even
                        // when the tool brush appears first in the MAP.
                        if (j>i && !tool) continue;
                        const auto& other = brushes[j];
                        const auto matching = std::find_if(other.faces.cbegin(),other.faces.cend(),[&](const auto& f) {
                            return samePlane(f,face) && f.vertices.size()>=3;
                        });
                        if (matching==other.faces.cend()) continue;
                        const auto prior = matching->texture.toUpper();
                        if (!drawable(prior) || (tools && isTransparentToolTexture(prior) && (!tool || j>i)))
                            continue;
                        const auto texture = materials.constFind(prior);
                        if (texture==materials.cend() || (masked && !WalkCoverage::opaqueTexture(*texture,opaque))) continue;
                        if (!trimmed) pieces = {face.vertices};
                        Pieces next;
                        for (const auto& p : std::as_const(pieces))
                            trimmed |= subtract(p,other,*matching,next);
                        // Fall back to the original face rather than expanding
                        // a pathological arrangement into thousands of slices.
                        if (next.size()>64) { trimmed = false; break; }
                        pieces = std::move(next);
                        if (pieces.isEmpty()) break;
                    }
                }
                if (!trimmed) {
                    if (changed) replacement.append(face);
                } else {
                    // Most overlapping bounds have no common face. Copy the
                    // untouched prefix only when the first cut is confirmed.
                    if (!changed) replacement = solid.faces.first(&face-solid.faces.constData());
                    changed = true;
                    for (auto& p : pieces) {
                        replacement.append(face);
                        replacement.last().vertices = std::move(p);
                    }
                }
            }
            if (changed) cuts.push_back({i,std::move(replacement)});
        }
    }
    void resolve(const std::vector<unsigned char>& dirty = {}, QThreadPool* pool = nullptr) {
        // Each worker reads the original solids and BVH. Only the caller
        // writes the shared Qt list, so identical runs may cross boundaries.
        const int count = int(source.size());
        const int lanes = pool && count>=4096 && dirty.empty()
            ? std::clamp(pool->maxThreadCount(),1,std::min(8,count/1024)) : 1;
        std::array<Cuts,8> parts;
        if (lanes==1) resolveRange(tools ? 0 : 1,count,dirty,parts[0]);
        else {
            constexpr std::array<int,8> indices{0,1,2,3,4,5,6,7};
            QtConcurrent::blockingMap(pool,indices.begin(),indices.begin()+lanes,[&](int lane) {
                resolveRange(lane==0 && !tools ? 1 : lane*count/lanes,
                             (lane+1)*count/lanes,dirty,parts[lane]);
            });
        }
        for (auto& part : parts) for (auto& cut : part) {
            const int i = cut.index;
            if (!cut.faces) {
                const auto& previous = result.at(i-1).faces;
                if (previous.isSharedWith(source.at(i).faces)) continue;
                cut.faces = previous;
            }
            result[i].faces = std::move(*cut.faces);
            result[i].axisAlignedBox = false;
        }
    }
  public:
    // The line mesh uses the input faces, while opaque triangles can use
    // a trimmed copy. Never pair a previous document with the current one.
    bool sameWorld(const QList<SceneBrush>& wire, const QList<SceneBrush>& textured) const {
        return wire.isSharedWith(textured) ||
            (wire.isSharedWith(source) && textured.isSharedWith(result));
    }
    static bool samePlane(const BrushSurface& a, const BrushSurface& b) {
        if (a.inward!=b.inward) return false;
        if (a.distance==b.distance) return true;
        // MAP computes the distance from an arbitrary vertex, so an inclined
        // plane reconstructed from different corners may differ by a few ulps.
        if (std::abs(a.inward.x())==1 || std::abs(a.inward.y())==1 || std::abs(a.inward.z())==1) return false;
        const auto scale = std::max(std::abs(a.distance),std::abs(b.distance));
        return std::abs(a.distance-b.distance)<=std::min(.001f,2*std::numeric_limits<float>::epsilon()*scale);
    }
    // Qt shares unchanged arrays. Camera motion needs neither a spatial
    // query nor a new vertex upload. Keep point animation out of this key.
    BrushScene visible(const BrushScene& scene, const EditorCamera& camera,
                       const QHash<QString,QImage>& textures, int groups, QThreadPool* pool = nullptr) {
        const bool reset = !materials.isSharedWith(textures) || hidden!=groups ||
                           masked!=camera.masked || tools!=camera.transparentToolTextures;
        if (reset || (!source.isSharedWith(scene.brushes) && !update(scene.brushes))) {
            source = scene.brushes;
            materials = textures;
            hidden = groups;
            masked = camera.masked;
            tools = camera.transparentToolTextures;
            result = source;
            tree = {};
            if (source.size()>=2 && !materials.isEmpty()) {
                tree.build(int(source.size()),[&](int i) {
                    return ViewBounds{source.at(i).low,source.at(i).high};
                });
                resolve({},pool);
            }
        }
        auto visible = scene;
        visible.brushes = result;
        return visible;
    }
};
} // namespace gams
