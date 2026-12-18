#include "ui_language.h"
#include "core/fgd/catalog.h"
#include "core/map_core/brush_group.h"
#include "brush_rotation.h"
#include "brush_scene.h"
#include "brush_batch.h"
#include <QtMath>
#include <QtConcurrentMap>
#include <QThreadPool>
#include <algorithm>
#include <array>
#include <cmath>

namespace gams {
void BrushSurface::setTextureMapping(const MapFace& face) {
    const auto uv = textureVectors(face, inward);
    for (int i = 0; i < 3; ++i) {
        u[i] = float(uv[0][i]);
        v[i] = float(uv[1][i]);
    }
    shift = {face.shift[0], face.shift[1]};
}
void FaceSmoothingGroups::update(const QList<SceneBrush>& brushes) {
    if (source.isSharedWith(brushes)) return;
    source = brushes;
    groups.clear();
    using Corner = std::array<qint64, 3>;
    auto corner = [](QVector3D p) -> Corner {
        return {qRound64(double(p.x()) * 64), qRound64(double(p.y()) * 64), qRound64(double(p.z()) * 64)};
    };
    struct Neighbor { int face; QVector3D normal; };
    std::map<std::tuple<int, Corner, Corner>, std::vector<Neighbor>> edges;
    std::vector<int> parents;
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
            groups[{brush.entity, brush.index, i}] = id;
            for (qsizetype j = 0; j < face.vertices.size(); ++j) {
                auto a = corner(face.vertices[j]), b = corner(face.vertices[(j + 1) % face.vertices.size()]);
                if (a == b) continue;
                if (b < a) std::swap(a, b);
                auto& touching = edges[{brush.entity, a, b}];
                for (const auto& neighbor : touching) {
                    if (QVector3D::dotProduct(neighbor.normal, face.inward) < cos45) continue;
                    const int x = root(id), y = root(neighbor.face);
                    parents[std::max(x,y)] = std::min(x,y);
                }
                touching.push_back({id, face.inward});
            }
        }
    }
    for (auto& [key, group] : groups) group = root(group);
}
int textureDisplayGroup(const QString& name) {
    // These comparisons also run on every visible transparent face.
    const QStringView key(name);
    if (key == u"NODRAW" || key == u"NULL" || key == u"SOLIDHINT") return NoDrawGroup;
    if (key == u"HINT" || key == u"SKIP") return HintGroup;
    if (key == u"CLIP" || key == u"PLAYERCLIP" || key == u"MONSTERCLIP") return ClipGroup;
    if (key == u"AAATRIGGER" || key == u"TRIGGER") return TriggerGroup;
    return 0;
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
bool meshSolid(const MapDocument& doc, const MapBrush& brush, SceneBrush& solid,
               const QString& classname, SurfaceNames* names) {
    if (brush.region != MapRegion::Known || brush.faces.size() < 4 || brush.faces.size() > 128)
        return false;
    solid.sourceDigest = doc.sha256();
    solid.group = brushGroup(doc.view(brush.span));
    QList<BrushPolygon> polygons;
    if (!meshBrushPlanes(brush, polygons, solid.low, solid.high)) return false;
    solid.faces.reserve(polygons.size());
    for (qsizetype i = 0; i < polygons.size(); ++i) {
        auto& polygon = polygons[i];
        const auto& face = brush.faces[i];
        solid.faces.append({polygon.inward, polygon.distance, std::move(polygon.vertices),
                            surfaceName(doc.view(face.texture),names)});
        solid.faces.last().setTextureMapping(face);
    }
    bool noDraw = true, clip = true, hint = false, hintOrSkip = true, trigger = true;
    for (const auto& surface : solid.faces) {
        const auto name = surface.texture.toUpper();
        noDraw &= textureDisplayGroup(name) == NoDrawGroup;
        clip &= name == "CLIP" || name == "PLAYERCLIP" || name == "MONSTERCLIP";
        hint |= name == "HINT";
        hintOrSkip &= name == "HINT" || name == "SKIP";
        trigger &= name == "AAATRIGGER" || name == "TRIGGER";
    }
    solid.rebuildBevels();
    solid.displayGroups = (noDraw ? NoDrawGroup : 0) | (clip ? ClipGroup : 0) |
                          (hint && hintOrSkip ? HintGroup : 0) |
                          (trigger || classname.startsWith("trigger_", Qt::CaseInsensitive) ? TriggerGroup : 0);
    return true;
}
bool SceneBrush::mesh(const MapDocument& doc, const MapBrush& brush, SceneBrush& solid,
                      const QString& classname) {
    return meshSolid(doc,brush,solid,classname,nullptr);
}
BrushScene BrushScene::build(const MapDraft& draft, const FgdCatalog* catalog) {
    return build(draft,catalog,nullptr);
}
BrushScene BrushScene::build(const MapDraft& draft, const FgdCatalog* catalog, BrushMeshCache* cache) {
    BrushScene scene;
    BrushMeshCache next;
    SurfaceNames names;
    if (cache) {
        next.bytes = draft.document().originalBytes();
        // Duplicating a world can double the table. Reserve for the new
        // document so inserting the copies does not rehash all originals.
        qsizetype capacity = 0;
        for (const auto& owner : draft.document().entities()) capacity += owner.brushes.size();
        next.entries.reserve(capacity);
    }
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
        const auto first = scene.brushes.size();
        auto buildBrush = [&](int index, SurfaceNames& table) {
            SceneBrush brush{id, index};
            const auto& source = entity.brushes[index];
            if (cache && source.region == MapRegion::Known) {
                const auto entry = cache->entries.constFind({id,index});
                if (entry != cache->entries.cend() && entry->trigger == trigger &&
                    QByteArrayView(cache->bytes).sliced(entry->source.begin,entry->source.end-entry->source.begin)
                        == draft.document().view(source.span)) {
                    brush = entry->brush;
                    brush.sourceDigest = draft.document().sha256();
                }
            }
            brush.lightmapStep = step >= 2 && step <= 64 ? step : worldStep;
            brush.renderMode = mode;
            brush.renderAmount = opacity;
            brush.renderEffect = effect;
            if (brush.faces.isEmpty() && !meshSolid(draft.document(), source, brush, classname, &table))
                brush.index = -1;
            return brush;
        };
        const int count = int(entity.brushes.size());
        if (count >= 512 && !QThreadPool::globalInstance()->contains(QThread::currentThread())) {
            // Workers only read the draft. Each writes a disjoint slice in source order.
            const auto base = scene.brushes.size();
            scene.brushes.resize(base + count);
            auto* output = scene.brushes.data() + base;
            constexpr std::array<int, 8> slices{0,1,2,3,4,5,6,7};
            QtConcurrent::blockingMap(slices.begin(), slices.end(), [&](int slice) {
                SurfaceNames localNames;
                for (int i = count * slice / 8; i < count * (slice + 1) / 8; ++i)
                    output[i] = buildBrush(i,localNames);
            });
            auto end = std::remove_if(output, output + count, [](const auto& b) { return b.index < 0; });
            scene.omitted += int(output + count - end);
            scene.brushes.resize(base + (end - output));
        } else {
            for (int i = 0; i < count; ++i) {
                auto brush = buildBrush(i,names);
                if (brush.index < 0) ++scene.omitted;
                else scene.brushes.append(std::move(brush));
            }
        }
        if (cache) {
            for (qsizetype i=first; i<scene.brushes.size(); ++i) {
                const auto& brush = scene.brushes.at(i);
                const auto key = qMakePair(id,brush.index);
                const auto before = cache->entries.constFind(key);
                if (before != cache->entries.cend() && brush.faces.isSharedWith(before->brush.faces)) ++next.reused;
                next.entries.insert(key,{brush,entity.brushes[brush.index].span,trigger});
            }
        }
        if (!entity.brushes.isEmpty())
            continue;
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
    if (cache) *cache = std::move(next);
    if (catalog) scene.refreshTeleportDirections(draft, *catalog);
    return scene;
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
