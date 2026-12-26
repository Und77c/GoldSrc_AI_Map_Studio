#include "ui_language.h"
#include "core/fgd/catalog.h"
#include "core/map_core/brush_group.h"
#include "brush_rotation.h"
#include "brush_scene.h"
#include "brush_paint.h"
#include "brush_batch.h"
#include <QtMath>
#include <QtConcurrentMap>
#include <QThreadPool>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>

namespace gams {
void FaceSmoothingGroups::update(const QList<SceneBrush>& brushes) {
    if (source.isSharedWith(brushes)) return;
    source = brushes;
    groups.clear();
    using Corner = std::array<qint64, 3>;
    auto corner = [](QVector3D p) -> Corner {
        return {qRound64(double(p.x()) * 64), qRound64(double(p.y()) * 64), qRound64(double(p.z()) * 64)};
    };
    // Keep every incident face (including non-manifold edges). The bucket
    // only narrows the search; equality still uses both snapped endpoints.
    struct Neighbor { Corner a, b; int entity, face, next; QVector3D normal; };
    size_t faces = 0, count = 0;
    for (const auto& brush : brushes) {
        faces += brush.faces.size();
        for (const auto& face : brush.faces) count += face.vertices.size();
    }
    std::vector<int> heads(std::bit_ceil(count),-1);
    std::vector<Neighbor> edges;
    edges.reserve(count);
    std::vector<int> parents;
    parents.reserve(faces);
    const auto hashCorner = [](const Corner& c) {
        return quint64(c[0])*0x9e3779b185ebca87ULL + quint64(c[1])*0xc2b2ae3d27d4eb4fULL +
               quint64(c[2])*0x165667b19e3779f9ULL;
    };
    auto root = [&](int face) {
        while (parents[face] != face) {
            parents[face] = parents[parents[face]];
            face = parents[face];
        }
        return face;
    };
    constexpr float cos45 = .70710678f;
    for (const auto& brush : brushes) {
        for (int i = 0; i < brush.faces.size(); ++i) {
            const auto& face = brush.faces[i];
            const int id = int(parents.size());
            parents.push_back(id);
            groups.insert_or_assign(groups.end(),FaceKey{brush.entity,brush.index,i},id);
            for (qsizetype j = 0; j < face.vertices.size(); ++j) {
                auto a = corner(face.vertices[j]), b = corner(face.vertices[(j + 1) % face.vertices.size()]);
                if (a == b) continue;
                if (b < a) std::swap(a, b);
                const auto hash = hashCorner(a) ^ std::rotl(hashCorner(b),23) ^ quint64(brush.entity);
                auto& head = heads[(hash ^ (hash >> 32)) & (heads.size()-1)];
                for (int n = head; n >= 0; n = edges[n].next) {
                    const auto& neighbor = edges[n];
                    if (neighbor.entity!=brush.entity || neighbor.a!=a || neighbor.b!=b) continue;
                    if (QVector3D::dotProduct(neighbor.normal, face.inward) < cos45) continue;
                    const int x = root(id), y = root(neighbor.face);
                    parents[std::max(x,y)] = std::min(x,y);
                }
                edges.push_back({a,b,brush.entity,id,head,face.inward});
                head = int(edges.size()-1);
            }
        }
    }
    for (auto& [key, group] : groups) group = root(group);
}
namespace {
bool isOpaqueJointTexture(const QString& name) {
    return !(name.startsWith('!') || name.startsWith('{') || name.startsWith('@') ||
             name.startsWith("SKY") || name.startsWith("ENV_SKY") || name.startsWith("CONTENT") ||
             name.startsWith("CLIP") || name.startsWith("BEVEL") || name.startsWith("TRANSLUCENT") ||
             name == "NOCLIP" || name == "NULLNOCLIP" || name == "ORIGIN" ||
             name == "BOUNDINGBOX" || name == "DONTCHOP" || name == "SPLITFACE" ||
             (textureDisplayGroup(name) & (HintGroup | ClipGroup | TriggerGroup)));
}
}
QVector3D entityFacing(const MapDraft& draft, int entity, const FgdCatalog& catalog, bool solid) {
    const auto classname = draft.firstValue(entity, "classname");
    const auto* anglesField = catalog.field(classname, "angles");
    const auto* angleField = catalog.field(classname, "angle");
    if (!anglesField && !angleField) return {};

    using Angles = BrushRotation::Vec;
    auto read = [](const QString& angles, const QString& angle) -> std::optional<Angles> {
        if (!angles.isEmpty())
            if (const auto parsed = parseMapVector(angles.toLatin1()); parsed) return parsed.value();
        bool ok = false;
        const auto yaw = angle.toDouble(&ok);
        if (!ok || !std::isfinite(yaw)) return {};
        if (yaw == -1 || yaw == -2) return Angles{yaw == -1 ? -90. : 90., 0, 0};
        return Angles{0, yaw, 0};
    };
    auto orientation = read(draft.firstValue(entity, "angles"), draft.firstValue(entity, "angle"));
    if (!orientation)
        orientation = read(anglesField ? anglesField->defaultValue.value_or(QString{}) : QString{},
                           angleField ? angleField->defaultValue.value_or(QString{}) : QString{});
    const auto [pitch, yaw, roll] = orientation.value_or(Angles{});
    if (solid && pitch == 0 && roll == 0 && (yaw == -1 || yaw == -2))
        return {0, 0, yaw == -1 ? 1.f : -1.f};
    const auto p = qDegreesToRadians(std::remainder(pitch, 360.));
    const auto y = qDegreesToRadians(std::remainder(yaw, 360.));
    return {float(std::cos(y) * std::cos(p)), float(std::sin(y) * std::cos(p)), float(-std::sin(p))};
}
bool isOpaqueJointBrush(const SceneBrush& brush) {
    return std::all_of(brush.faces.cbegin(), brush.faces.cend(), [](const auto& face) {
        return isOpaqueJointTexture(face.texture.toUpper());
    });
}
bool isVisibleSolidTexture(const QString& texture) {
    const auto name = texture.toUpper();
    return validBrushTexture(texture) && !textureDisplayGroup(name) && isOpaqueJointTexture(name);
}
bool jointCoversFace(const BrushSurface& face, const SceneBrush& adjacent) {
    constexpr float jointTolerance = .001f;
    const auto point = face.vertices.first();
    for (int axis = 0; axis < 3; ++axis) {
        if (point[axis] < adjacent.low[axis] - jointTolerance || point[axis] > adjacent.high[axis] + jointTolerance)
            return false;
    }
    const bool opposite = std::any_of(adjacent.faces.cbegin(), adjacent.faces.cend(), [&](const auto& back) {
        return (back.inward + face.inward).length() < .0001f &&
               std::abs(back.distance + face.distance) <= jointTolerance;
    });
    // The neighbor is convex. Containment of all vertices proves containment of the entire face.
    return opposite && std::all_of(face.vertices.cbegin(), face.vertices.cend(), [&](auto vertex) {
        return std::all_of(adjacent.faces.cbegin(), adjacent.faces.cend(), [&](const auto& boundary) {
            return QVector3D::dotProduct(vertex, boundary.inward) >= boundary.distance - jointTolerance;
        });
    });
}
static QString surfaceName(QByteArrayView raw, SurfaceNames* names) {
    if (names) {
        const auto it = names->constFind(raw);
        if (it != names->cend()) return *it;
    }
    auto text = QString::fromLatin1(raw);
    if (names && names->size() < 4096) names->insert(raw,text);
    return text;
}
static void classifySurfaces(SceneBrush& solid, const QString& classname);
bool meshSolid(const MapDocument& doc, const MapBrush& brush, SceneBrush& solid,
               const QString& classname, SurfaceNames* names, const SceneBrush* unchangedMaterials) {
    if (brush.region != MapRegion::Known || brush.faces.size() < 4 || brush.faces.size() > 128)
        return false;
    // A validated, same-index move/scale rewrites numbers only. The caller
    // installs the joined document digest after all slices have succeeded.
    if (unchangedMaterials && unchangedMaterials->faces.size()!=brush.faces.size()) return false;
    if (unchangedMaterials) {
        solid.group = unchangedMaterials->group;
        solid.displayGroups = unchangedMaterials->displayGroups;
    } else {
        solid.sourceDigest = doc.sha256();
        solid.group = brushGroup(doc.view(brush.span));
    }
    QList<BrushPolygon> polygons;
    if (!meshBrushPlanes(brush, polygons, solid.low, solid.high)) return false;
    solid.faces.reserve(polygons.size());
    for (qsizetype i = 0; i < polygons.size(); ++i) {
        auto& polygon = polygons[i];
        const auto& face = brush.faces[i];
        solid.faces.append({polygon.inward, polygon.distance, std::move(polygon.vertices),
                            unchangedMaterials ? unchangedMaterials->faces.at(i).texture
                                               : surfaceName(doc.view(face.texture),names)});
        solid.faces.last().setTextureMapping(face);
    }
    solid.rebuildBevels();
    if (unchangedMaterials) return true;
    classifySurfaces(solid,classname);
    return true;
}
static void classifySurfaces(SceneBrush& solid, const QString& classname) {
    bool noDraw = true, clip = true, hint = false, hintOrSkip = true, trigger = true;
    const QString* previous = nullptr;
    for (const auto& surface : std::as_const(solid.faces)) {
        if (previous && *previous==surface.texture) continue;
        previous = &surface.texture;
        const auto name = surface.texture.toUpper();
        noDraw &= textureDisplayGroup(name) == NoDrawGroup;
        clip &= name == "CLIP" || name == "PLAYERCLIP" || name == "MONSTERCLIP";
        hint |= name == "HINT";
        hintOrSkip &= name == "HINT" || name == "SKIP";
        trigger &= name == "AAATRIGGER" || name == "TRIGGER";
    }
    solid.displayGroups = (noDraw ? NoDrawGroup : 0) | (clip ? ClipGroup : 0) |
                          (hint && hintOrSkip ? HintGroup : 0) |
                          (trigger || classname.startsWith("trigger_", Qt::CaseInsensitive) ? TriggerGroup : 0);
}
bool SceneBrush::mesh(const MapDocument& doc, const MapBrush& brush, SceneBrush& solid,
                      const QString& classname) {
    return meshSolid(doc,brush,solid,classname,nullptr);
}
BrushScene BrushScene::build(const MapDraft& draft, const FgdCatalog* catalog) {
    return build(draft,catalog,nullptr);
}
std::optional<BrushMeshCache::View> BrushMeshCache::lookup(int entity,int index) const {
    if (!geometry.isEmpty()) {
        const auto owner=owners.constFind(entity);
        if (owner==owners.cend() || index<0 || index>=owner->count) return {};
        const auto at=owner->first+index;
        return View{geometry.at(at),spans.at(at),owner->trigger};
    }
    const auto entry=entries.constFind({entity,index});
    if (entry==entries.cend()) return {};
    return View{entry->brush,entry->source,entry->trigger};
}
static BrushScene buildScene(const MapDraft& draft, const FgdCatalog* catalog, BrushMeshCache* cache,
                             QList<SceneBrush> world, const MapDocument* before = nullptr) {
    BrushScene scene;
    // A mixed transform has just meshed the world during closure checks.
    // Read the remaining owners and point origins from the published bytes.
    const auto prepared = world.size();
    scene.brushes = std::move(world);
    BrushMeshCache next;
    // Split the work by brush count across entity boundaries. Thousands of
    // small func_detail owners otherwise never reach the parallel threshold.
    struct Owner {
        const MapEntity* entity;
        qsizetype first;
        int id, step, mode, opacity, effect;
        QString classname;
        bool trigger;
    };
    QList<Owner> owners;
    qsizetype total = 0;
    int worldStep = 16;
    for (int row = 0; row < draft.document().entities().size(); ++row) {
        const int id = draft.entityIdAt(row);
        if (draft.firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) != 0) continue;
        const int step = draft.firstValue(id, "zhlt_texturestep").toInt();
        if (step >= 2 && step <= 64) worldStep = step;
        break;
    }
    for (int row = 0; row < draft.document().entities().size(); ++row) {
        const int id = draft.entityIdAt(row);
        const auto& entity = draft.document().entities()[row];
        const auto classname = draft.firstValue(id, "classname");
        if (classname.compare("worldspawn", Qt::CaseInsensitive) != 0) {
            const auto name = draft.firstValue(id, "targetname");
            const auto type = classname.isEmpty() ? uiText("未知类别") : classname;
            scene.entityLabels.insert(id, name.isEmpty() ? type : QString("%1 (%2)").arg(type, name));
        }
        bool hasAmount = false;
        const int amount = draft.firstValue(id, "renderamt").toInt(&hasAmount);
        const int opacity = hasAmount ? qBound(0, amount, 255) : 255;
        const int mode = draft.firstValue(id, "rendermode").toInt();
        const int effect = draft.firstValue(id, "renderfx").toInt();
        const int step = draft.firstValue(id, "zhlt_texturestep").toInt();
        const bool trigger = classname.startsWith("trigger_",Qt::CaseInsensitive);
        if (!entity.brushes.isEmpty()) {
            owners.append({&entity,total,id,step >= 2 && step <= 64 ? step : worldStep,
                           mode,opacity,effect,classname,trigger});
            total += entity.brushes.size();
            continue;
        }
        const auto values = draft.firstValue(id, "origin").simplified().split(' ');
        if (values.size() != 3)
            continue;
        QVector3D position;
        bool valid = true;
        for (int i = 0; i < 3; ++i) {
            bool ok;
            position[i] = values[i].toFloat(&ok);
            valid &= ok && std::isfinite(position[i]) && std::abs(position[i]) <= 65535;
        }
        if (valid) scene.points << ScenePoint{id, position, classname, mode, opacity, effect};
    }
    scene.brushes.resize(total);
    auto* output = scene.brushes.data();
    const auto build = [&](qsizetype begin, qsizetype end) {
        SurfaceNames names;
        for (const auto& owner : std::as_const(owners)) {
            if (owner.first>=end) break;
            const auto& sources = owner.entity->brushes;
            const auto row = before ? draft.rowOfEntity(owner.id) : -1;
            const auto* previous = row>=0 && row<before->entities().size() ? &before->entities()[row].brushes : nullptr;
            const auto limit = std::min(end-owner.first,sources.size());
            for (auto i=std::max<qsizetype>(0,begin-owner.first); i<limit; ++i) {
                const auto& source = sources.at(i);
                auto& brush = output[owner.first+i];
                brush.entity = owner.id;
                brush.index = int(i);
                if (cache && source.region==MapRegion::Known) {
                    const auto entry = cache->lookup(owner.id,int(i));
                    if (entry && entry->trigger==owner.trigger &&
                        QByteArrayView(cache->bytes).sliced(entry->source.begin,entry->source.end-entry->source.begin)
                            == draft.document().view(source.span)) {
                        brush = entry->brush;
                        brush.sourceDigest = draft.document().sha256();
                    } else if (previous && i<previous->size() && entry && entry->trigger==owner.trigger) {
                        const auto& old = previous->at(i);
                        const auto& faces = source.faces;
                        if (old.span.begin==entry->source.begin && old.span.end==entry->source.end &&
                            old.faces.size()==faces.size() && entry->brush.faces.size()==faces.size() &&
                            std::equal(faces.cbegin(),faces.cend(),old.faces.cbegin(),
                                [](const auto& a,const auto& b){return a.points==b.points;})) {
                            brush = entry->brush;
                            brush.sourceDigest = draft.document().sha256();
                            brush.group = brushGroup(draft.document().view(source.span));
                            auto* outputFaces = brush.faces.data();
                            QByteArrayView lastName;
                            for (qsizetype j=0;j<faces.size();++j) {
                                const auto& a = old.faces[j];
                                const auto& b = faces[j];
                                const auto name = draft.document().view(b.texture);
                                outputFaces[j].texture = j && name==lastName ? outputFaces[j-1].texture : surfaceName(name,&names);
                                lastName = name;
                                if (a.projection!=b.projection || a.axes!=b.axes || a.scale!=b.scale ||
                                    a.shift!=b.shift || a.rotation!=b.rotation)
                                    outputFaces[j].setTextureMapping(b);
                            }
                            classifySurfaces(brush,owner.classname);
                        }
                    }
                }
                brush.lightmapStep = owner.step;
                brush.renderMode = owner.mode;
                brush.renderAmount = owner.opacity;
                brush.renderEffect = owner.effect;
                if (brush.faces.isEmpty() && !meshSolid(draft.document(),source,brush,owner.classname,&names))
                    brush.index = -1;
            }
        }
    };
    const auto remaining = total-prepared;
    if (remaining>=512 && !QThreadPool::globalInstance()->contains(QThread::currentThread())) {
        constexpr std::array<int,8> slices{0,1,2,3,4,5,6,7};
        // A terrain bank followed by thousands of cheap boxes leaves most
        // fixed slices idle. Keep writing by original index, but let each
        // worker take more work. Bound repeated owner scans for entity maps.
        std::atomic<qsizetype> cursor{prepared};
        QtConcurrent::blockingMap(slices.begin(),slices.end(),[&](int i) {
            if (remaining<16384 || owners.size()>128) {
                build(prepared+remaining*i/8,prepared+remaining*(i+1)/8);
                return;
            }
            constexpr qsizetype batch=1024;
            for (;;) {
                const auto begin=cursor.fetch_add(batch,std::memory_order_relaxed);
                if (begin>=total) break;
                build(begin,std::min(begin+batch,total));
            }
        });
    } else build(prepared,total);
    if (cache) {
        next.bytes = draft.document().originalBytes();
        const bool dense=total>=1024 && !prepared &&
            std::none_of(scene.brushes.cbegin(),scene.brushes.cend(),[](const auto& b){return b.index<0;});
        if (dense) next.spans.reserve(total);
        else next.entries.reserve(total);
        const bool cold=cache->geometry.isEmpty() && cache->entries.isEmpty();
        for (const auto& owner : std::as_const(owners)) {
            const auto& sources = owner.entity->brushes;
            if (dense) next.owners.insert(owner.id,{owner.first,sources.size(),owner.trigger});
            for (qsizetype i=0; i<sources.size(); ++i) {
                const auto& brush = scene.brushes.at(owner.first+i);
                if (brush.index<0) continue;
                if (!cold) {
                    const auto existing = cache->lookup(owner.id,brush.index);
                    if (existing && brush.faces.isSharedWith(existing->brush.faces)) ++next.reused;
                }
                if (dense) next.spans.append(sources.at(i).span);
                else next.entries.insert({owner.id,brush.index},{brush,sources.at(i).span,owner.trigger});
            }
        }
        if (dense) next.geometry=scene.brushes;
        *cache = std::move(next);
    }
    // Compact only after the cache has recorded each original owner/index.
    if (!cache || cache->geometry.isEmpty())
        scene.omitted = int(scene.brushes.removeIf([](const SceneBrush& b) { return b.index<0; }));
    if (catalog) scene.refreshTeleportDirections(draft, *catalog);
    return scene;
}
BrushScene BrushScene::build(const MapDraft& draft, const FgdCatalog* catalog, BrushMeshCache* cache) {
    return buildScene(draft,catalog,cache,{});
}
BrushScene buildAfterPaint(const MapDraft& draft, const MapDocument& before, BrushMeshCache& cache) {
    return buildScene(draft,nullptr,&cache,{},cache.bytes.isSharedWith(before.originalBytes()) ? &before : nullptr);
}
BrushScene buildWithWorld(const MapDraft& draft, QList<SceneBrush> world) {
    return buildScene(draft,nullptr,nullptr,std::move(world));
}
void BrushScene::refreshTeleportDirections(const MapDraft& draft, const FgdCatalog& catalog) {
    for (auto& point : points)
        if (point.isTeleportDestination()) point.forward = entityFacing(draft, point.entity, catalog, false);
}
// The expanded brush also has planes formed by a brush edge and a box edge.
void SceneBrush::rebuildBevels() {
    axisAlignedBox = faces.size() == 6 && std::all_of(faces.cbegin(), faces.cend(), [](const BrushSurface& face) {
        const auto n = face.inward;
        return face.vertices.size() == 4 && (int(n.x() != 0) + int(n.y() != 0) + int(n.z() != 0) == 1);
    });
    bevels.clear();
    if (axisAlignedBox) return;
    QVector3D interior;
    int vertices = 0;
    for (const auto& face : faces)
        for (auto v : face.vertices) {
            interior += v;
            ++vertices;
        }
    if (!vertices) return;
    interior /= float(vertices);
    for (const auto& face : faces) {
        for (int i = 0; i < face.vertices.size(); ++i) {
            const auto a = face.vertices[i];
            const auto edge = face.vertices[(i + 1) % face.vertices.size()] - a;
            for (int axis = 0; axis < 3; ++axis) {
                QVector3D unit;
                unit[axis] = 1;
                auto n = QVector3D::crossProduct(edge, unit).normalized();
                if (std::max({std::abs(n.x()), std::abs(n.y()), std::abs(n.z())}) >= .999999f || n.isNull())
                    continue;
                if (QVector3D::dotProduct(n, interior - a) < 0) n = -n;
                const float d = QVector3D::dotProduct(n, a);
                auto same = [&](const auto& plane) {
                    return (plane.inward - n).lengthSquared() < 1e-9f && std::abs(plane.distance - d) < .01f;
                };
                if (std::any_of(faces.cbegin(), faces.cend(), same) ||
                    std::any_of(bevels.cbegin(), bevels.cend(), same)) continue;
                auto inside = [&](const auto& f) {
                    return std::all_of(f.vertices.cbegin(), f.vertices.cend(), [&](auto v) {
                        return QVector3D::dotProduct(n, v) >= d - .001f;
                    });
                };
                if (std::all_of(faces.cbegin(), faces.cend(), inside)) bevels.append({n, d});
            }
        }
    }
}
bool BrushScene::blocksCamera(QVector3D eye, WalkerHull hull) const {
    return std::any_of(brushes.cbegin(), brushes.cend(), [&](const auto& b) { return b.overlapsWalker(eye, hull); });
}
} // namespace gams
