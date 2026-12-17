#include "ui_language.h"
#include "walk_entities.h"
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
QVector3D slideDirection(const MapDraft& d, int id, QVector3D size) {
    const auto angles = d.firstValue(id, "angles").simplified().split(' ');
    if (angles.size() == 3) {
        const float yawDegrees = number(angles[1], 0);
        const float pitch = qDegreesToRadians(number(angles[0], 0));
        if (pitch == 0 && number(angles[2], 0) == 0 && (yawDegrees == -1 || yawDegrees == -2))
            return {0, 0, yawDegrees == -1 ? 1.f : -1.f};
        const float yaw = qDegreesToRadians(yawDegrees);
        return {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), -std::sin(pitch)};
    }
    const auto angle = number(d.firstValue(id, "angle"), size.x() >= size.y() ? 0 : 90);
    if (angle == -1 || angle == -2)
        return {0, 0, angle == -1 ? 1.f : -1.f};
    return {std::cos(qDegreesToRadians(angle)), std::sin(qDegreesToRadians(angle)), 0};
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
} // namespace

WalkEntities::WalkEntities(const MapDraft& d, const BrushScene& editor, const QString& radPath, WalkGame game)
    : player{game}, lights(std::make_unique<WalkLighting>(d,editor,radPath)) {
    solids.points = editor.points;
    QHash<int, QList<SceneBrush>> owners;
    for (const auto& b : editor.brushes)
        owners[b.entity].append(b);
    for (int row = 0; row < d.document().entities().size(); ++row) {
        const int id = d.entityIdAt(row);
        auto brushes = owners.value(id);
        const auto type = d.firstValue(id, "classname"), target = d.firstValue(id, "target");
        if (type == "trigger_auto" && d.document().entities()[row].brushes.isEmpty()) {
            // The preview clock starts at zero. Resolve names when signals are delivered
            // so an auto can precede its door or manager in the MAP, even with zero delay.
            const auto delay = triggerAutoDelay(d.firstValue(id, "delay"));
            if (delay && !target.isEmpty() && d.firstValue(id, "globalstate").isEmpty())
                pendingSignals.insert(*delay, {target, SignalKind::DoorOrManager, {}});
            continue;
        }
        if (type == "trigger_counter" && d.document().entities()[row].brushes.isEmpty()) {
            const auto name = d.firstValue(id, "targetname");
            const int count = triggerCounterCount(d.firstValue(id, "count"));
            if (count > 0 && !name.isEmpty() && !target.isEmpty()) {
                const float delay = std::max(0.f, number(d.firstValue(id, "delay"), 0));
                namedCounters.insert(name, Counter{target, count, 0, delay});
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
                namedRelays.insert(name, Relay{target, delay, once});
            }
            continue;
        }
        const bool rotating = type == "func_door_rotating";
        std::optional<QVector3D> originBrush;
        if (rotating) {
            brushes.removeIf([&](const SceneBrush& b) {
                const bool origin = std::all_of(b.faces.cbegin(), b.faces.cend(), [](const auto& face) {
                    return face.texture.compare("ORIGIN", Qt::CaseInsensitive) == 0;
                });
                if (origin && !originBrush)
                    originBrush = (b.low + b.high) * 0.5f;
                return origin;
            });
        }
        if (brushes.isEmpty())
            continue;
        if (type.startsWith("trigger_")) {
            if (type == "trigger_multiple" || type == "trigger_once" || type == "trigger_hurt")
                zones.append({id, brushes, target, type == "trigger_once"});
            continue;
        }
        const int first = int(solids.brushes.size());
        solids.brushes.append(brushes);
        if (type == "func_button" || type == "func_rot_button" || type == "button_target")
            buttonTargets.insert(id, target);
        if (type != "func_door" && !rotating)
            continue;
        const auto name = d.firstValue(id, "targetname");
        if (name.isEmpty())
            continue;
        Door door;
        auto low = brushes.first().low, high = brushes.first().high;
        for (int i = 0; i < brushes.size(); ++i) {
            door.members.append(first + i);
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], brushes[i].low[k]);
                high[k] = std::max(high[k], brushes[i].high[k]);
            }
        }
        const auto size = high - low;
        if (rotating) {
            door.hinge = originBrush ? originBrush : mapOrigin(d.firstValue(id, "origin"));
            if (!door.hinge)
                door.hinge = (low + high) * 0.5f;
            const int flags = d.firstValue(id, "spawnflags").toInt();
            const int axis = flags & 64 ? 0 : flags & 128 ? 1 : 2;
            door.twoWay = axis == 2 && !(flags & 16); // Vertical hinge without the One-way flag.
            const float angle = number(d.firstValue(id, "distance"), 90);
            door.direction[axis] = angle < 0 ? -1.f : 1.f;
            if (flags & 2)
                door.direction = -door.direction;
            door.travel = std::abs(angle);
            for (const auto& panel : brushes)
                for (const auto& face : panel.faces)
                    for (const auto& vertex : face.vertices) {
                        auto radial = vertex - *door.hinge;
                        radial[axis] = 0;
                        door.radius = std::max(door.radius, radial.length());
                    }
        } else {
            door.direction = slideDirection(d, id, size);
            // A cardinal slide must stay parallel to a walker touching the panel.
            // Trig roundoff at 90 degrees otherwise sweeps the panel into the walker.
            for (int axis = 0; axis < 3; ++axis)
                if (std::abs(door.direction[axis]) < std::numeric_limits<float>::epsilon())
                    door.direction[axis] = 0;
            const auto n = door.direction;
            door.travel = std::max(0.f, dot({std::abs(n.x()), std::abs(n.y()), std::abs(n.z())}, size) -
                                            number(d.firstValue(id, "lip"), 0));
        }
        door.speed = number(d.firstValue(id, "speed"), 100);
        if (door.speed <= 0)
            door.speed = 100;
        door.wait = number(d.firstValue(id, "wait"), 3);
        namedDoors.insert(name, int(doors.size()));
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
    if (rest.size() >= 128) {
        collisionBlocks.reserve((rest.size()+blockSize-1)/blockSize);
        for (qsizetype i=0; i<rest.size(); ++i) {
            const auto& b = rest.at(i);
            if (i%blockSize==0) collisionBlocks.push_back({b.low,b.high});
            else collisionBlocks.back().include({b.low,b.high});
        }
    }
}
bool WalkEntities::activate(const QString& target, int caller, QString* feedback) {
    bool accepted = operateDoorsAndLights(target);
    const auto counters = namedCounters.equal_range(target);
    for (auto it = counters.first; it != counters.second; ++it) {
        auto& counter = it.value();
        if (counter.received == counter.required)
            continue;
        ++counter.received;
        if (counter.received == counter.required)
            schedule({counter.output, SignalKind::Door, {}}, counter.delay);
        if (feedback)
            *feedback = uiText("「%1」已触发 %2/%3 次。").arg(target).arg(counter.received).arg(counter.required);
        accepted = true;
    }
    accepted |= toggleMultiSources(target, caller, feedback);
    accepted |= fireRelays(target);
    return startManagers(target) || accepted;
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
            operateDoorsAndLights(gate.output);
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
        if (relay.spent || !schedule({relay.target, SignalKind::DoorOrManager, managerPath}, relay.delay))
            continue;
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
            accepted |= schedule({name, SignalKind::ManagerOutput, path}, delay);
            manager.busyUntil = std::max(manager.busyUntil, previewTime + delay);
        }
    }
    return accepted;
}
bool WalkEntities::schedule(TimedSignal signal, float delay) {
    const bool toManager = signal.kind != SignalKind::Door && namedManagers.contains(signal.target);
    // Queue even an immediate manager activation so long chains don't nest calls.
    if (delay == 0 && !toManager)
        return deliver(signal);
    const bool toController = signal.kind == SignalKind::ManagerOutput &&
                              (namedRelays.contains(signal.target) || namedMultiSources.contains(signal.target));
    if (!toManager && !namedDoors.contains(signal.target) && !lights->hasTarget(signal.target) && !toController)
        return false;
    pendingSignals.insert(previewTime + delay, std::move(signal));
    return true;
}
bool WalkEntities::deliver(const TimedSignal& signal) {
    bool accepted = operateDoorsAndLights(signal.target);
    if (signal.kind != SignalKind::Door)
        accepted |= startManagers(signal.target, signal.managerPath);
    if (signal.kind == SignalKind::ManagerOutput) {
        // The last manager on this output's path is the one wired to the input.
        accepted |= toggleMultiSources(signal.target, signal.managerPath.constLast());
        accepted |= fireRelays(signal.target, signal.managerPath);
    }
    return accepted;
}
bool WalkEntities::operateDoorsAndLights(const QString& target) {
    const auto ids = namedDoors.values(target);
    for (int i : ids) {
        auto& door = doors[i];
        if (door.motion == Motion::Open)
            door.remaining = door.wait;
        else
            door.motion = Motion::Opening;
    }
    const bool toggled = lights->toggle(target);
    return !ids.isEmpty() || toggled;
}
bool WalkEntities::use(QVector3D eye, QString* feedback) {
    if (feedback)
        feedback->clear();
    float best = 64 * 64;
    int nearest = -1;
    for (const auto& b : std::as_const(solids.brushes)) {
        if (!buttonTargets.contains(b.entity))
            continue;
        QVector3D boundsPoint;
        for (int i = 0; i < 3; ++i)
            boundsPoint[i] = std::clamp(eye[i], b.low[i], b.high[i]);
        if ((boundsPoint - eye).lengthSquared() > best)
            continue;
        const auto point = closestSurface(b, eye);
        const float distance = (point - eye).lengthSquared();
        if (distance > best)
            continue;
        if (std::any_of(solids.brushes.cbegin(), solids.brushes.cend(), [&](const SceneBrush& other) {
                return other.entity != b.entity && crosses(other, eye, point);
            }))
            continue;
        best = distance;
        nearest = b.entity;
    }
    return nearest >= 0 && activate(buttonTargets.value(nearest), nearest, feedback);
}
void WalkEntities::touch(QVector3D eye) {
    for (auto& zone : zones) {
        if (zone.spent)
            continue;
        const bool inside = std::any_of(zone.volumes.cbegin(), zone.volumes.cend(),
                                        [&](const auto& b) { return b.overlapsWalker(eye, player.hull); });
        if (inside && !zone.inside) {
            activate(zone.target, zone.entity);
            zone.spent = zone.once;
        }
        zone.inside = inside;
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
            if (panel.overlapsWalker(eye, player.hull) ||
                arcHitsWalker(rest.at(i), *door.hinge, axis, door.radius, eye, from, from + sweep, player.hull))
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
            if (crosses(rest.at(i), start, center - offset, player.hull.extents()))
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
            if (door.wait < 0)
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
        } else if (!opening && distance == 0)
            door.motion = Motion::Closed;
    }
    return moved;
}
bool WalkEntities::advance(QVector3D& eye, QVector3D& velocity, QVector3D direction, bool jump, float dt,
                           bool slow, int maxSpeed, int airAcceleration, bool wantCrouch) {
    dt = std::clamp(dt, 0.f, 0.05f);
    const auto before = eye;
    const float oldView = player.viewOffset;
    const auto previousLight = lights->revision();
    touch(eye);
    const double end = previewTime + dt;
    bool moved = false;
    while (!pendingSignals.isEmpty() && pendingSignals.firstKey() <= end) {
        auto next = pendingSignals.begin();
        const double due = next.key();
        const auto signal = next.value();
        pendingSignals.erase(next);
        if (due > previewTime)
            moved |= advanceDoors(eye, float(due - previewTime));
        previewTime = due;
        deliver(signal);
    }
    if (end > previewTime)
        moved |= advanceDoors(eye, float(end - previewTime));
    previewTime = end;
    const auto step = advancePlayer(eye, velocity, direction, jump, dt, slow, maxSpeed, airAcceleration, wantCrouch);
    if (step.takeoffSpeed)
        jumpMeasurement = JumpMeasurement{before.toPointF(), *step.takeoffSpeed};
    if (jumpMeasurement && !jumpMeasurement->landed) {
        const auto delta = step.groundContact.value_or(eye.toPointF()) - jumpMeasurement->origin;
        jumpMeasurement->distance = std::hypot(delta.x(), delta.y());
        jumpMeasurement->landed = step.groundContact.has_value();
    }
    touch(eye);
    lights->advance(previewTime);
    return moved || oldView != player.viewOffset || before != eye || previousLight != lights->revision();
}
} // namespace gams
