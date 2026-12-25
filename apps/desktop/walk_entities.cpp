#include "ui_language.h"
#include "walk_entities.h"
#include "door_motion.h"
#include "editor_render.h"
#include "core/map_core/entity_link.h"
#include <QQuaternion>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace gams {
namespace {
float number(const QString& value, float fallback) {
    bool ok;
    const float n = value.toFloat(&ok);
    return ok && std::isfinite(n) ? n : fallback;
}
std::optional<bool> triggerState(const MapDraft& d, int id) {
    const auto state = d.firstValue(id,"triggerstate");
    if (state=="1") return true;
    if (state=="0") return false;
    return {};
}
QVector3D slideDirection(const QString& triple, const QString& single, QVector3D size) {
    const auto angles = triple.simplified().split(' ');
    if (angles.size() == 3) {
        const float yawDegrees = number(angles[1], 0);
        const float pitch = qDegreesToRadians(number(angles[0], 0));
        if (pitch == 0 && number(angles[2], 0) == 0 && (yawDegrees == -1 || yawDegrees == -2))
            return {0, 0, yawDegrees == -1 ? 1.f : -1.f};
        const float yaw = qDegreesToRadians(yawDegrees);
        return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), -std::sin(pitch)};
    }
    const auto angle = number(single, size.x() >= size.y() ? 0 : 90);
    if (angle == -1 || angle == -2)
        return {0, 0, angle == -1 ? 1.f : -1.f};
    return {std::cos(qDegreesToRadians(angle)), std::sin(qDegreesToRadians(angle)), 0};
}
QVector3D slideDirection(const MapDraft& d, int id, QVector3D size) {
    return slideDirection(d.firstValue(id,"angles"),d.firstValue(id,"angle"),size);
}
float dot(QVector3D a, QVector3D b) { return QVector3D::dotProduct(a, b); }

// Clip a segment to the convex brush. Padding sweeps the preview player's box against a moving door.
bool crosses(const SceneBrush& b, QVector3D a, QVector3D z, QVector3D padding = {}) {
    float begin = 0, end = 1;
    auto clip = [&](float d0, float d1) {
        if (d0 <= 0 && d1 <= 0)
            return false;
        if (d0 <= 0)
            begin = std::max(begin, d0 / (d0 - d1));
        if (d1 <= 0)
            end = std::min(end, d0 / (d0 - d1));
        return begin < end;
    };
    for (int i = 0; i < 3; ++i) {
        if (!clip(a[i] - b.low[i] + padding[i], z[i] - b.low[i] + padding[i]) ||
            !clip(b.high[i] - a[i] + padding[i], b.high[i] - z[i] + padding[i]))
            return false;
    }
    auto intersects = [&](const auto& f) {
        const auto n = f.inward;
        const float dist = f.distance - dot({std::abs(n.x()), std::abs(n.y()), std::abs(n.z())}, padding);
        return clip(dot(a, n) - dist, dot(z, n) - dist);
    };
    return std::all_of(b.faces.cbegin(), b.faces.cend(), intersects) &&
           std::all_of(b.bevels.cbegin(), b.bevels.cend(), intersects);
}
QVector3D closestSurface(const SceneBrush& b, QVector3D p) {
    QVector3D best = b.faces.first().vertices.first();
    auto consider = [&](QVector3D q) {
        if ((q - p).lengthSquared() < (best - p).lengthSquared())
            best = q;
    };
    for (const auto& f : b.faces) {
        auto q = p - f.inward * (dot(f.inward, p) - f.distance);
        if (std::all_of(b.faces.cbegin(), b.faces.cend(),
                        [&](const auto& plane) { return dot(plane.inward, q) >= plane.distance - 0.01f; }))
            consider(q);
        auto a = f.vertices.last();
        for (auto z : f.vertices) {
            auto edge = z - a;
            if (edge.lengthSquared() > 0)
                consider(a + edge * std::clamp(dot(p - a, edge) / edge.lengthSquared(), 0.f, 1.f));
            a = z;
        }
    }
    return best;
}
void translate(SceneBrush& b, const SceneBrush& base, QVector3D offset) {
    b.low = base.low + offset;
    b.high = base.high + offset;
    for (int i = 0; i < b.bevels.size(); ++i)
        b.bevels[i].distance = base.bevels[i].distance + dot(base.bevels[i].inward, offset);
    for (int f = 0; f < b.faces.size(); ++f) {
        auto& face = b.faces[f];
        const auto& src = base.faces[f];
        face.distance = src.distance + dot(src.inward, offset);
        face.shift = src.shift - QPointF(dot(src.u, offset), dot(src.v, offset));
        for (int k = 0; k < face.vertices.size(); ++k)
            face.vertices[k] = src.vertices[k] + offset;
    }
}

std::optional<QVector3D> mapOrigin(const QString& value) {
    const auto coords = value.simplified().split(' ');
    if (coords.size() != 3)
        return {};
    QVector3D result;
    for (int i = 0; i < 3; ++i) {
        bool ok;
        result[i] = coords[i].toFloat(&ok);
        if (!ok || !std::isfinite(result[i]) || std::abs(result[i]) > 65535)
            return {};
    }
    return result;
}

SceneBrush rotatedPanel(const SceneBrush& base, QVector3D hinge, QVector3D axis, float degrees) {
    SceneBrush panel = base;
    if (degrees == 0)
        return panel;
    const auto rotation = QQuaternion::fromAxisAndAngle(axis, degrees);
    bool first = true;
    for (auto& face : panel.faces) {
        const auto anchor = face.vertices.first();
        const QPointF uv(dot(face.u, anchor), dot(face.v, anchor));
        for (auto& vertex : face.vertices) {
            vertex = hinge + rotation.rotatedVector(vertex - hinge);
            if (first) {
                panel.low = panel.high = vertex;
                first = false;
            } else {
                for (int k = 0; k < 3; ++k) {
                    panel.low[k] = std::min(panel.low[k], vertex[k]);
                    panel.high[k] = std::max(panel.high[k], vertex[k]);
                }
            }
        }
        const auto p = face.vertices.first();
        face.inward = rotation.rotatedVector(face.inward);
        face.distance = dot(face.inward, p);
        face.u = rotation.rotatedVector(face.u);
        face.v = rotation.rotatedVector(face.v);
        face.shift += uv - QPointF(dot(face.u, p), dot(face.v, p));
    }
    panel.rebuildBevels();
    return panel;
}

// At the midpoint every swept vertex is at most 'reach' away from this pose.
// Subdivide only ambiguous arcs, so even a fast leaf cannot jump across the player.
bool arcHitsWalker(const SceneBrush& base, QVector3D hinge, QVector3D axis, float radius, QVector3D eye,
                   float from, float to, WalkerHull hull) {
    const float mid = (from + to) * 0.5f;
    const auto panel = rotatedPanel(base, hinge, axis, mid);
    if (panel.overlapsWalker(eye, hull))
        return true;
    const float reach = 2 * radius * std::sin(qDegreesToRadians(std::abs(to - from) * 0.25f));
    auto padding = hull.extents();
    for (int k = 0; k < 3; ++k)
        if (axis[k] == 0)
            padding[k] += reach;
    const auto center = eye;
    if (!crosses(panel, center, center, padding) || reach < 0.01f || mid == from || mid == to)
        return false;
    return arcHitsWalker(base, hinge, axis, radius, eye, from, mid, hull) ||
           arcHitsWalker(base, hinge, axis, radius, eye, mid, to, hull);
}
// Sharing the editor list also signals that F5 has no tool faces to hide.
// Check every face, including mixed walls whose display group is ordinary.
bool plainGeometry(const QList<SceneBrush>& brushes) {
    if (brushes.isEmpty()) return false;
    const int owner = brushes.constFirst().entity;
    // BrushScene normally stores brush entities after the world.
    if (brushes.constLast().entity!=owner) return false;
    QStringView last;
    for (const auto& brush : brushes) {
        if (brush.entity!=owner || brush.faces.isEmpty() || (brush.displayGroups & walkHiddenGroups)) return false;
        for (const auto& face : brush.faces) {
            if (last==face.texture) continue;
            if (face.texture.startsWith('!') || hiddenMapTexture(walkHiddenGroups,face.texture.toUpper())) return false;
            last = face.texture;
        }
    }
    return true;
}
void buildBlocks(const QList<SceneBrush>& brushes, int width, std::vector<ViewBounds>& blocks) {
    blocks.reserve((brushes.size()+width-1)/width);
    for (qsizetype i=0; i<brushes.size(); ++i) {
        const auto& b = brushes.at(i);
        if (i%width==0) blocks.push_back({b.low,b.high});
        else blocks.back().include({b.low,b.high});
    }
}
} // namespace

bool isDoorOrigin(const SceneBrush& b) {
    return std::all_of(b.faces.cbegin(), b.faces.cend(), [](const auto& face) {
        return face.texture.compare("ORIGIN", Qt::CaseInsensitive) == 0;
    });
}

DoorMotion doorMotion(const MapDraft& d, int id, bool rotating, int flags, QVector3D low, QVector3D high,
                      std::optional<QVector3D> originBrush) {
    DoorFields fields;
    fields.flags = flags;
    if (rotating) {
        fields.distance = d.firstValue(id,"distance");
        if (!originBrush) fields.origin = d.firstValue(id,"origin");
    } else {
        fields.angles = d.firstValue(id,"angles");
        fields.angle = d.firstValue(id,"angle");
        fields.lip = d.firstValue(id,"lip");
    }
    return doorMotion(fields,rotating,low,high,originBrush);
}

DoorMotion doorMotion(const DoorFields& fields, bool rotating, QVector3D low, QVector3D high,
                      std::optional<QVector3D> originBrush) {
    DoorMotion door;
    const int flags = fields.flags;
    const auto size = high - low;
    if (rotating) {
        door.hinge = originBrush ? originBrush : mapOrigin(fields.origin);
        if (!door.hinge)
            door.hinge = (low + high) * 0.5f;
        const int axis = door.axis = flags & 64 ? 0 : flags & 128 ? 1 : 2;
        door.twoWay = axis == 2 && !(flags & 16); // Vertical hinge without the One-way flag.
        const float angle = number(fields.distance, 90);
        door.direction[axis] = angle < 0 ? -1.f : 1.f;
        if (flags & 2)
            door.direction = -door.direction;
        door.travel = std::abs(angle);
    } else {
        door.direction = slideDirection(fields.angles, fields.angle, size);
        // A cardinal slide must stay parallel to a walker touching the panel.
        // Trig roundoff at 90 degrees otherwise sweeps the panel into the walker.
        for (int axis = 0; axis < 3; ++axis)
            if (std::abs(door.direction[axis]) < std::numeric_limits<float>::epsilon())
                door.direction[axis] = 0;
        const auto n = door.direction;
        door.travel = std::max(0.f, dot({std::abs(n.x()), std::abs(n.y()), std::abs(n.z())}, size) -
                                        number(fields.lip, 0));
    }
    return door;
}

bool WalkEntities::WorldCache::prepare(const QList<SceneBrush>& source) {
    *this = {};
    if (source.size()<128 || !plainGeometry(source)) return false;
    brushes = source;
    buildBlocks(brushes,blockSize,blocks);
    return true;
}

WalkEntities::WalkEntities(const MapDraft& d, const BrushScene& editor, const QString& radPath, WalkGame game,
                           WorldCache* cache)
    : player{game}, lights(std::make_unique<WalkLighting>(d,editor,radPath)) {
    solids.points = editor.points;
    // Resolve destinations before reading triggers so MAP order does not matter.
    QHash<QString,Arrival> destinations;
    solids.points.removeIf([&](const ScenePoint& p) {
        if (!p.isTeleportDestination()) return false;
        const auto name = d.firstValue(p.entity,"targetname");
        if (!name.isEmpty() && !destinations.contains(name)) {
            const auto angles = d.firstValue(p.entity,"angles").simplified().split(' ');
            const float yaw = number(d.firstValue(p.entity,"angle"),0);
            destinations.insert(name,{p.position, angles.size()==3 ? number(angles[1],yaw) : yaw,
                                      angles.size()==3 ? std::clamp(-number(angles[0],0),-89.f,89.f) : 0.f});
        }
        return true;
    });
    QHash<int, QList<SceneBrush>> owners;
    if (cache) cache->invalidateIfChanged(editor);
    const bool worldOwner = !editor.brushes.isEmpty() &&
        d.rowOfEntity(editor.brushes.constFirst().entity)>=0 &&
        d.firstValue(editor.brushes.constFirst().entity,"classname").toLower()=="worldspawn";
    const bool reuse = worldOwner && cache && !cache->brushes.isEmpty();
    const bool plain = reuse || (worldOwner && plainGeometry(editor.brushes));
    if (plain) {
        solids.brushes = editor.brushes;
    } else {
        for (const auto& b : editor.brushes)
            owners[b.entity].append(b);
    }
    for (int row = 0; row < d.document().entities().size(); ++row) {
        const int id = d.entityIdAt(row);
        auto brushes = owners.value(id);
        const auto type = d.firstValue(id, "classname").toLower(), target = d.firstValue(id, "target");
        if (type == "trigger_auto" && d.document().entities()[row].brushes.isEmpty()) {
            // The preview clock starts at zero. Resolve names when signals are delivered
            // so an auto can precede its door or manager in the MAP, even with zero delay.
            const auto delay = triggerAutoDelay(d.firstValue(id, "delay"));
            if (delay && !target.isEmpty() && d.firstValue(id, "globalstate").isEmpty())
                pendingSignals.insert(*delay, {target,id,{},triggerState(d,id)});
            continue;
        }
        if (type == "trigger_counter" && d.document().entities()[row].brushes.isEmpty()) {
            const auto name = d.firstValue(id, "targetname");
            const int count = triggerCounterCount(d.firstValue(id, "count"));
            if (count > 0 && !name.isEmpty() && !target.isEmpty()) {
                const float delay = std::max(0.f, number(d.firstValue(id, "delay"), 0));
                namedCounters.insert(name, Counter{id,target, count, 0, delay});
            }
            continue;
        }
        if (type == "multisource" && d.document().entities()[row].brushes.isEmpty()) {
            const auto name = d.firstValue(id, "targetname");
            if (!name.isEmpty() && !target.isEmpty() && d.firstValue(id, "globalstate").isEmpty())
                namedMultiSources.insert(name, MultiSource{target, {}});
            continue;
        }
        if (type == "multi_manager" && d.document().entities()[row].brushes.isEmpty()) {
            const auto name = d.firstValue(id, "targetname");
            if (!name.isEmpty()) {
                Manager manager;
                manager.entity = id;
                manager.threaded = d.firstValue(id, "spawnflags").toInt() & 1;
                const auto outputs = managerOutputs(d, id);
                for (int i = 0; i < outputs.size() && i < maxManagerOutputs; ++i) {
                    const auto delay = number(outputs[i].delay, -1);
                    if (delay >= 0)
                        manager.outputs.emplaceBack(outputs[i].target, delay);
                }
                namedManagers.insert(name, std::move(manager));
            }
            continue;
        }
        if (type == "trigger_relay" && d.document().entities()[row].brushes.isEmpty()) {
            const auto name = d.firstValue(id, "targetname");
            if (!name.isEmpty() && !target.isEmpty()) {
                const float delay = std::max(0.f, number(d.firstValue(id, "delay"), 0));
                const bool once = d.firstValue(id, "spawnflags").toInt() & 1;
                namedRelays.insert(name, Relay{id,target,delay,once,false,triggerState(d,id)});
            }
            continue;
        }
        const bool rotating = type == "func_door_rotating";
        std::optional<QVector3D> originBrush;
        if (rotating) {
            brushes.removeIf([&](const SceneBrush& b) {
                const bool origin = isDoorOrigin(b);
                if (origin && !originBrush)
                    originBrush = (b.low + b.high) * 0.5f;
                return origin;
            });
        }
        if (type=="worldspawn") {
            for (auto& brush : brushes) {
                for (const auto& face : std::as_const(brush.faces)) {
                    const auto texture = face.texture.toUpper();
                    if (!texture.startsWith('!') && texture!="CONTENTWATER") continue;
                    const int medium = texture.startsWith("!LAVA") ? -5 : texture.startsWith("!SLIME") ? -4 : -3;
                    brush.walkThrough = true;
                    liquids.append(Liquid{brush,medium});
                    break;
                }
            }
            // Compiler helpers have no player hull. Keep CLIP, PLAYERCLIP,
            // NULL and mixed visible walls solid even when their faces are hidden.
            brushes.removeIf([](const SceneBrush& b) {
                if (b.displayGroups & (TriggerGroup | HintGroup)) return true;
                return std::all_of(b.faces.cbegin(),b.faces.cend(),[](const BrushSurface& face) {
                    const auto name = face.texture.toUpper();
                    return name=="SKIP" || name=="ORIGIN" || name=="BOUNDINGBOX" ||
                           name=="MONSTERCLIP" || name=="NOCLIP" || name=="NULLNOCLIP" ||
                           name=="CONTENTEMPTY" || name=="CONTENTWATER";
                });
            });
            for (auto& brush : brushes) {
                brush.walkThrough |= std::any_of(brush.faces.cbegin(),brush.faces.cend(),[](const BrushSurface& face) {
                    return face.texture.compare("NOCLIP",Qt::CaseInsensitive)==0 ||
                           face.texture.compare("NULLNOCLIP",Qt::CaseInsensitive)==0;
                });
            }
        }
        if (brushes.isEmpty())
            continue;
        const bool ladderSkin = (type=="func_illusionary" || type=="func_water") &&
                                d.firstValue(id,"skin")=="-16";
        if (type=="func_ladder" || ladderSkin) {
            ladders.append(brushes);
            if (!ladderSkin) continue;
        }
        // The visual ladder mesh is often a separate illusionary brush.
        // Keep it visible without letting it wall off the climb volume.
        if (type=="func_illusionary" || type=="func_water") {
            const auto skin = d.firstValue(id,"skin").toInt();
            const int medium = !skin && type=="func_water" ? -3 : skin;
            for (auto& b : brushes) {
                b.walkThrough = true;
                if (medium>=-5 && medium<=-3) liquids.append(Liquid{b,medium});
            }
        }
        // Game rule volumes are not walls, regardless of their editor material.
        if (type=="func_buyzone" || type=="func_bomb_target" || type=="func_hostage_rescue" ||
            type=="func_escapezone" || type=="func_vip_safetyzone")
            continue;
        const auto flags = d.firstValue(id,"spawnflags").toInt();
        const auto name = d.firstValue(id,"targetname");
        const float delay = std::max(0.f,number(d.firstValue(id,"delay"),0));
        if (type.startsWith("trigger_")) {
            Zone zone{id,brushes,target,type=="trigger_once"};
            zone.delay = delay;
            if (type=="trigger_push") {
                zone.disabled = flags & 2;
                zone.once = flags & 1;
                const auto speed = std::clamp(number(d.firstValue(id,"speed"),40),0.f,2000.f);
                if (!speed) continue;
                zone.push = slideDirection(d,id,{})*speed;
            } else if (type=="trigger_teleport") {
                const auto destination = destinations.constFind(target);
                if ((flags & 2) || destination==destinations.cend()) continue;
                zone.destination = *destination;
            } else if (type=="trigger_once" || type=="trigger_multiple") {
                if (flags & 2) continue;
                zone.wait = number(d.firstValue(id,"wait"),0);
                zone.once |= zone.wait < 0;
            } else if (type=="trigger_hurt") {
                if (flags & 8) continue;
                zone.disabled = flags & 2;
                zone.targetOnce = flags & 1;
                zone.damage = number(d.firstValue(id,"dmg"),10);
                zone.wait = .5f;
            } else if (type=="trigger_gravity") {
                zone.gravity = std::clamp(number(d.firstValue(id,"gravity"),1),0.f,10.f);
            } else continue;
            if (!name.isEmpty()) namedZones.insert(name,int(zones.size()));
            zones.append(std::move(zone));
            continue;
        }
        const int first = int(solids.brushes.size());
        if (type=="func_wall_toggle") {
            Wall wall;
            wall.enabled = !(flags & 1);
            for (int i=0;i<brushes.size();++i) wall.panels.append(first+i);
            walls.insert(name,std::move(wall));
        }
        if (type=="func_conveyor") {
            Belt belt{{},slideDirection(d,id,{})*std::clamp(number(d.firstValue(id,"speed"),100),-2000.f,2000.f),name};
            for (int i=0; i<brushes.size(); ++i) {
                if (flags & 2) brushes[i].walkThrough = true;
                else belt.panels.append(first+i);
            }
            if (!(flags & 1) && !belt.panels.isEmpty()) belts.append(std::move(belt));
        }
        if ((type=="func_door" || rotating) && (flags & 8))
            for (auto& b : brushes) b.walkThrough = true;
        solids.brushes.append(brushes);
        if (type == "func_button" || type == "func_rot_button" || type == "button_target") {
            Button button{target,delay,(flags & 32) ? 0.f : number(d.firstValue(id,"wait"),0)};
            if (flags & 256)
                for (int i=0; i<brushes.size(); ++i) button.touchPanels.append(first+i);
            buttons.insert(id,std::move(button));
        }
        if (type != "func_door" && !rotating)
            continue;
        Door door;
        door.touchOpen = name.isEmpty() && !(flags & 256);
        door.toggle = flags & 32;
        door.entity = id;
        door.target = target;
        door.onClose = d.firstValue(id,"netname");
        door.delay = delay;
        auto low = brushes.first().low, high = brushes.first().high;
        for (int i = 0; i < brushes.size(); ++i) {
            door.members.append(first + i);
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], brushes[i].low[k]);
                high[k] = std::max(high[k], brushes[i].high[k]);
            }
        }
        const auto motion = doorMotion(d,id,rotating,flags,low,high,originBrush);
        door.hinge = motion.hinge;
        door.direction = motion.direction;
        door.travel = motion.travel;
        door.twoWay = motion.twoWay;
        if (rotating) {
            for (const auto& panel : brushes)
                for (const auto& face : panel.faces)
                    for (const auto& vertex : face.vertices) {
                        auto radial = vertex - *door.hinge;
                        radial[motion.axis] = 0;
                        door.radius = std::max(door.radius, radial.length());
                    }
        }
        door.speed = number(d.firstValue(id, "speed"), 100);
        if (door.speed <= 0)
            door.speed = 100;
        door.wait = number(d.firstValue(id, "wait"), 3);
        if (flags & 1) {
            // Start open swaps the two endpoints. Keep the editor mesh untouched.
            for (int i : door.members) {
                const auto base = solids.brushes.at(i);
                if (door.hinge) solids.brushes[i] = rotatedPanel(base,*door.hinge,door.direction,door.travel);
                else translate(solids.brushes[i],base,door.direction*door.travel);
            }
            door.direction = -door.direction;
            door.twoWay = false;
        }
        if (!name.isEmpty()) namedDoors.insert(name, int(doors.size()));
        if (flags & 256) useDoors.insert(id,int(doors.size()));
        doors.append(door);
    }
    // Register callers after reading every controller so MAP entity order is immaterial.
    if (!namedMultiSources.isEmpty()) {
        auto registerInput = [&](const QString& name, int id) {
            const auto gates = namedMultiSources.equal_range(name);
            for (auto it = gates.first; it != gates.second; ++it)
                it.value().inputs.insert(id, false);
        };
        for (int row = 0; row < d.document().entities().size(); ++row) {
            const int id = d.entityIdAt(row);
            registerInput(d.firstValue(id, "target"), id);
            if (d.firstValue(id, "classname") == "multi_manager") {
                const auto outputs = managerOutputs(d, id);
                for (int i = 0; i < outputs.size() && i < maxManagerOutputs; ++i)
                    registerInput(outputs[i].target, id);
            }
        }
    }
    rest = solids.brushes;
    updateWalls({});
    if (reuse) {
        collisionBlocks = cache->blocks;
    } else if (rest.size() >= 128) {
        buildBlocks(rest,blockSize,collisionBlocks);
        if (cache && plain && rest.isSharedWith(editor.brushes)) {
            cache->brushes = editor.brushes;
            cache->blocks = collisionBlocks;
        }
    }
}
bool WalkEntities::fire(const QString& target, int caller, float delay, QString* feedback) {
    if (target.isEmpty()) return false;
    if (!delay) return deliver({target,caller},feedback);
    return schedule({target,caller},delay);
}
bool WalkEntities::deliver(const TimedSignal& signal, QString* feedback) {
    const auto& target = signal.target;
    bool accepted = operateTargets(target,signal.enabled);
    const auto counters = namedCounters.equal_range(target);
    for (auto it = counters.first; it != counters.second; ++it) {
        auto& counter = it.value();
        if (counter.received == counter.required)
            continue;
        ++counter.received;
        if (counter.received == counter.required)
            schedule({counter.output,counter.entity,signal.path}, counter.delay);
        if (feedback)
            *feedback = uiText("「%1」已触发 %2/%3 次。").arg(target).arg(counter.received).arg(counter.required);
        accepted = true;
    }
    accepted |= toggleMultiSources(target,signal.caller,feedback);
    accepted |= fireRelays(target,signal.path);
    return startManagers(target,signal.path) || accepted;
}
bool WalkEntities::toggleMultiSources(const QString& target, int caller, QString* feedback) {
    bool accepted = false;
    const auto gates = namedMultiSources.equal_range(target);
    for (auto it = gates.first; it != gates.second; ++it) {
        auto& gate = it.value();
        auto input = gate.inputs.find(caller);
        if (input == gate.inputs.end())
            continue;
        input.value() = !input.value();
        const auto on = std::count(gate.inputs.cbegin(), gate.inputs.cend(), true);
        if (on == gate.inputs.size())
            operateTargets(gate.output);
        if (feedback)
            *feedback = uiText("「%1」已接通 %2/%3 路输入。").arg(target).arg(on).arg(gate.inputs.size());
        accepted = true;
    }
    return accepted;
}
bool WalkEntities::fireRelays(const QString& target, const QList<int>& managerPath) {
    bool accepted = false;
    const auto range = namedRelays.equal_range(target);
    for (auto it = range.first; it != range.second; ++it) {
        auto& relay = it.value();
        if (relay.spent || managerPath.contains(relay.entity)) continue;
        auto path = managerPath;
        path.append(relay.entity);
        if (!schedule({relay.target,relay.entity,path,relay.enabled},relay.delay)) continue;
        relay.spent = relay.once;
        accepted = true;
    }
    return accepted;
}
bool WalkEntities::startManagers(const QString& target, const QList<int>& managerPath) {
    bool accepted = false;
    const auto managers = namedManagers.equal_range(target);
    for (auto it = managers.first; it != managers.second; ++it) {
        auto& manager = it.value();
        if (managerPath.contains(manager.entity) || (!manager.threaded && previewTime < manager.busyUntil))
            continue;
        auto path = managerPath;
        path.append(manager.entity);
        for (const auto& [name, delay] : std::as_const(manager.outputs)) {
            accepted |= schedule({name,manager.entity,path}, delay);
            manager.busyUntil = std::max(manager.busyUntil, previewTime + delay);
        }
    }
    return accepted;
}
bool WalkEntities::schedule(TimedSignal signal, float delay) {
    const bool toController = namedManagers.contains(signal.target) || namedRelays.contains(signal.target) ||
                              namedCounters.contains(signal.target);
    // Keep controller chains iterative, including zero-delay links.
    if (delay == 0 && !toController)
        return deliver(signal);
    if (!toController && !namedDoors.contains(signal.target) && !lights->hasTarget(signal.target) &&
        !namedZones.contains(signal.target) && !namedMultiSources.contains(signal.target) && !walls.contains(signal.target) &&
        std::none_of(belts.cbegin(),belts.cend(),[&](const Belt& b){return b.name==signal.target;}))
        return false;
    pendingSignals.insert(previewTime + delay, std::move(signal));
    return true;
}
void WalkEntities::operateDoor(Door& door) {
    if (door.motion==Motion::Open) {
        if (door.toggle) door.motion = Motion::Closing;
        else door.remaining = door.wait;
    } else door.motion = Motion::Opening;
}
bool WalkEntities::operateTargets(const QString& target, std::optional<bool> enabled) {
    if (target.isEmpty()) return false;
    const auto volumes = namedZones.values(target);
    for (int index : volumes) {
        auto& zone = zones[index];
        const bool disabled = !enabled.value_or(zone.disabled);
        if (zone.disabled!=disabled) zone.inside = false;
        zone.disabled = disabled;
    }
    const auto range = walls.equal_range(target);
    for (auto it=range.first;it!=range.second;++it)
        it.value().enabled = enabled.value_or(!it.value().enabled);
    const auto ids = namedDoors.values(target);
    for (int i : ids) operateDoor(doors[i]);
    bool toggled = lights->toggle(target);
    for (auto& belt : belts)
        if (belt.name==target) {
            belt.speed = -belt.speed;
            toggled = true;
        }
    return !ids.isEmpty() || !volumes.isEmpty() || range.first!=range.second || toggled;
}
bool WalkEntities::updateWalls(std::optional<QVector3D> origin) {
    bool changed = false;
    for (auto& wall : walls) {
        if (wall.visible==wall.enabled) continue;
        // Never trap a walker inside a wall being switched back on.
        if (wall.enabled && origin && std::any_of(wall.panels.cbegin(),wall.panels.cend(),[&](int i){
            return rest.at(i).overlapsWalker(*origin,player.hull);
        })) continue;
        for (int i : wall.panels) {
            auto& panel = solids.brushes[i];
            panel.walkThrough = !wall.enabled;
            panel.displayGroups = rest.at(i).displayGroups | (wall.enabled ? 0 : walkToolGroup);
        }
        wall.visible = wall.enabled;
        changed = true;
    }
    return changed;
}
bool WalkEntities::press(int id, QString* feedback) {
    auto& button = buttons[id];
    if (previewTime+1e-6<button.nextUse || !fire(button.target,id,button.delay,feedback)) return false;
    button.nextUse = button.wait<0 ? std::numeric_limits<double>::infinity() : previewTime+button.wait;
    return true;
}
bool WalkEntities::use(QVector3D eye, QString* feedback, QVector3D forward) {
    if (feedback)
        feedback->clear();
    constexpr float reachSquared = 64 * 64;
    float best = std::numeric_limits<float>::infinity();
    int nearest = -1;
    for (const auto& b : std::as_const(solids.brushes)) {
        if (!buttons.contains(b.entity) && !useDoors.contains(b.entity))
            continue;
        QVector3D boundsPoint;
        for (int i = 0; i < 3; ++i)
            boundsPoint[i] = std::clamp(eye[i], b.low[i], b.high[i]);
        if ((boundsPoint - eye).lengthSquared() > reachSquared)
            continue;
        const auto point = closestSurface(b, eye);
        const float distance = (point - eye).lengthSquared();
        if (distance > reachSquared)
            continue;
        // Prefer a switch in the line of sight when two are in reach.
        const float facing = dot((point-eye).normalized(),forward);
        const float score = distance - reachSquared*facing;
        if (score>=best) continue;
        if (std::any_of(solids.brushes.cbegin(), solids.brushes.cend(), [&](const SceneBrush& other) {
                return !other.walkThrough && other.entity != b.entity && crosses(other, eye, point);
            }))
            continue;
        best = score;
        nearest = b.entity;
    }
    if (nearest<0) return false;
    if (useDoors.contains(nearest)) {
        operateDoor(doors[useDoors.value(nearest)]);
        if (feedback) *feedback = uiText("已操作门。");
        return true;
    }
    return press(nearest,feedback);
}
void WalkEntities::touch(QVector3D& eye, QVector3D& velocity, bool beforeMove) {
    bool inTeleport = false;
    for (auto& zone : zones) {
        if (zone.spent || zone.disabled)
            continue;
        const bool inside = std::any_of(zone.volumes.cbegin(), zone.volumes.cend(),
                                        [&](const auto& b) { return b.overlapsWalker(eye, player.hull); });
        if (zone.destination && inside) {
            inTeleport = true;
            if (!teleportLocked && !zone.inside) {
                auto landing = zone.destination->feet;
                landing.setZ(landing.z()+player.hull.halfHeight()+1.f);
                if (!solids.blocksCamera(landing,player.hull)) {
                    arrival = zone.destination;
                    ladderIndex = -1;
                    ladderDetach = 0;
                    waterJump = 0;
                    eye = landing;
                    velocity = {};
                    pushVelocity = {};
                    jumpMeasurement.reset();
                    teleportLocked = true;
                    // Never process the segment between two portals as a walk.
                    for (auto& other : zones) other.inside = false;
                    return;
                }
            }
        } else if (!zone.push.isNull() && inside) {
            if (zone.once) {
                velocity += zone.push;
                zone.spent = true;
            } else if (beforeMove) pushVelocity += zone.push;
        } else if (inside && zone.gravity) {
            gravityScale = *zone.gravity;
        } else if (inside && (!zone.inside || zone.wait>0) && previewTime+1e-6>=zone.nextUse) {
            if (zone.damage) hitPoints = std::clamp(hitPoints-*zone.damage*.5f,0.f,100.f);
            fire(zone.target,zone.entity,zone.delay);
            if (zone.targetOnce) zone.target.clear();
            zone.nextUse = previewTime+zone.wait;
            zone.spent = zone.once;
        }
        zone.inside = inside;
    }
    if (!inTeleport) teleportLocked = false;
    if (!beforeMove) return;
    const auto nearPanel = [&](int index) {
        return crosses(solids.brushes.at(index),eye,eye,player.hull.extents()+QVector3D(.1f,.1f,.1f));
    };
    for (auto& door : doors)
        if (door.touchOpen && door.motion==Motion::Closed &&
            std::any_of(door.members.cbegin(),door.members.cend(),nearPanel))
            operateDoor(door);
    for (auto it=buttons.begin(); it!=buttons.end(); ++it) {
        auto& b = it.value();
        const bool touching = std::any_of(b.touchPanels.cbegin(),b.touchPanels.cend(),nearPanel);
        if (touching && !b.touching) press(it.key());
        b.touching = touching;
    }
    if (velocity.z()<=0)
        for (const auto& belt : std::as_const(belts))
            for (int i : belt.panels) {
                const auto& panel = solids.brushes.at(i);
                if (std::abs(eye.z()-player.hull.halfHeight()-panel.high.z())<.2f && nearPanel(i)) {
                    pushVelocity += belt.speed;
                    return;
                }
            }
}
bool WalkEntities::wouldSwingTowardWalker(const Door& door, QVector3D eye) const {
    const auto center = eye;
    // Walking stops within one movement substep (2 units) of the closed panel.
    const auto contactPadding = player.hull.extents() + QVector3D(2, 2, 0);
    float nearest = std::numeric_limits<float>::infinity();
    bool toward = false;
    for (int i : door.members) {
        const auto& panel = rest.at(i);
        if (!crosses(panel, center, center, contactPadding))
            continue;
        const auto contact = closestSurface(panel, center);
        const auto toWalker = center - contact;
        const auto separation = toWalker.lengthSquared();
        if (separation < nearest) {
            nearest = separation;
            const auto tangent = QVector3D::crossProduct(door.direction, contact - *door.hinge);
            toward = dot(tangent, toWalker) > 0;
        }
    }
    return toward;
}
bool WalkEntities::moveDoor(const Door& door, float distance, QVector3D eye) {
    if (door.hinge) {
        const auto axis = door.reverseSwing ? -door.direction : door.direction;
        const float from = std::fmod(door.distance, 360.f);
        const float sweep = std::clamp(distance - door.distance, -360.f, 360.f);
        const float angle = std::fmod(distance, 360.f);
        QList<SceneBrush> panels;
        for (int i : door.members) {
            auto panel = rotatedPanel(rest.at(i), *door.hinge, axis, angle);
            if (!panel.walkThrough && (panel.overlapsWalker(eye, player.hull) ||
                arcHitsWalker(rest.at(i), *door.hinge, axis, door.radius, eye, from, from + sweep, player.hull)))
                return false;
            panels.append(std::move(panel));
        }
        for (int j = 0; j < panels.size(); ++j)
            solids.brushes[door.members[j]] = std::move(panels[j]);
    } else {
        const auto offset = door.direction * distance;
        const auto center = eye;
        const auto start = center - door.direction * door.distance;
        for (int i : door.members)
            if (!rest.at(i).walkThrough && crosses(rest.at(i), start, center - offset, player.hull.extents()))
                return false;
        for (int i : door.members)
            translate(solids.brushes[i], rest.at(i), offset);
    }
    // A door may move outside its original group. Enlarge only after a
    // successful move. The narrow phase always sees the current panel.
    if (!collisionBlocks.empty())
        for (int i : door.members) {
            const auto& panel = solids.brushes.at(i);
            collisionBlocks[i/blockSize].include({panel.low,panel.high});
        }
    return true;
}
bool WalkEntities::advanceDoors(QVector3D eye, float dt) {
    bool moved = false;
    for (auto& door : doors) {
        if (door.motion == Motion::Closed)
            continue;
        if (door.motion == Motion::Open) {
            if (door.toggle || door.wait < 0)
                continue;
            door.remaining -= dt;
            if (door.remaining > 0)
                continue;
            door.motion = Motion::Closing;
        }
        const bool opening = door.motion == Motion::Opening;
        const auto distance =
            std::clamp(door.distance + (opening ? 1 : -1) * door.speed * dt, 0.f, door.travel);
        if (distance != door.distance) {
            if (door.twoWay && opening && door.distance == 0)
                door.reverseSwing = wouldSwingTowardWalker(door, eye);
            if (!moveDoor(door, distance, eye)) {
                if (!opening)
                    door.motion = Motion::Opening;
                continue;
            }
            moved = true;
        }
        door.distance = distance;
        if (opening && distance == door.travel) {
            door.motion = Motion::Open;
            door.remaining = door.wait;
            fire(door.target,door.entity,door.delay);
        } else if (!opening && distance == 0) {
            door.motion = Motion::Closed;
            fire(door.onClose,door.entity,door.delay);
        }
    }
    return moved;
}
void WalkEntities::sampleWater(QVector3D origin) {
    immersion = contents = 0;
    if (liquids.isEmpty()) return;
    // Each point can be in a different brush in a tiled or stacked pool.
    const auto medium = [&](float offset) {
        const auto point = origin+QVector3D(0,0,offset);
        for (const auto& liquid : std::as_const(liquids))
            if (crosses(liquid.volume,point,point)) return liquid.contents;
        return 0;
    };
    contents = medium(1-player.hull.halfHeight());
    if (!contents) return;
    immersion = !medium(0) ? 1 : medium(player.viewOffset) ? 3 : 2;
    if (swimming()) jumpMeasurement.reset();
}
void WalkEntities::updateBreath(float dt) {
    if (dt<=0 || hitPoints<=0) return;
    if (immersion==3) {
        breath = std::max(0.f,breath-dt);
        if (!breath) {
            drownTime -= dt;
            if (drownTime<=0) {
                const float lost = std::min(hitPoints,5.f);
                hitPoints -= lost;
                drownDebt += lost;
                drownTime += 1;
            }
        }
    } else {
        breath = 12;
        drownTime = 0;
        const float recovered = std::min(drownDebt,5*dt);
        hitPoints = std::min(100.f,hitPoints+recovered);
        drownDebt -= recovered;
    }
    if ((contents==-4 || contents==-5) && previewTime>=nextBurn) {
        hitPoints = std::max(0.f,hitPoints-immersion*(contents==-5 ? 10.f : 4.f));
        nextBurn = previewTime+(contents==-5 ? .2 : 1.);
    }
}
bool WalkEntities::advance(QVector3D& eye, QVector3D& velocity, QVector3D direction, bool jump, float dt,
                           bool slow, int maxSpeed, int airAcceleration, bool wantCrouch, QVector3D viewForward) {
    dt = std::clamp(dt, 0.f, 0.05f);
    const auto before = eye;
    const float oldView = player.viewOffset;
    const int oldHealth = health(), oldAir = airSeconds(), oldLevel = immersion;
    const auto previousLight = lights->revision();
    arrival.reset();
    pushVelocity = {};
    touch(eye,velocity,true);
    const double end = previewTime + dt;
    bool moved = false;
    while (!pendingSignals.isEmpty() && pendingSignals.firstKey() <= end) {
        auto next = pendingSignals.begin();
        const double due = next.key();
        const auto signal = next.value();
        pendingSignals.erase(next);
        const auto interval = due-previewTime;
        previewTime = due;
        if (interval>0) moved |= advanceDoors(eye,float(interval));
        deliver(signal);
    }
    const auto interval = end-previewTime;
    previewTime = end;
    if (interval>0) moved |= advanceDoors(eye,float(interval));
    moved |= updateWalls(eye);
    sampleWater(eye);
    const auto step = advancePlayer(eye,velocity,direction,jump,dt,slow,maxSpeed,airAcceleration,wantCrouch,viewForward);
    if (step.takeoffSpeed)
        jumpMeasurement = JumpMeasurement{before.toPointF(), *step.takeoffSpeed};
    if (jumpMeasurement && !jumpMeasurement->landed) {
        const auto delta = step.groundContact.value_or(eye.toPointF()) - jumpMeasurement->origin;
        jumpMeasurement->distance = std::hypot(delta.x(), delta.y());
        jumpMeasurement->landed = step.groundContact.has_value();
    }
    touch(eye,velocity,false);
    sampleWater(eye);
    updateBreath(dt);
    lights->advance(previewTime);
    return moved || arrival || oldView != player.viewOffset || before != eye || previousLight != lights->revision() ||
           oldHealth!=health() || oldAir!=airSeconds() || oldLevel!=immersion;
}
} // namespace gams
