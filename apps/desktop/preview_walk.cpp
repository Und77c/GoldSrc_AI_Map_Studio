#include "walk_entities.h"
#include <span>
#include <algorithm>
#include <array>
#include <cmath>

namespace gams {
namespace {
constexpr float skin = 1.f / 32, stepHeight = 18, walkable = .7f;
const QVector3D up{0, 0, 1};
float dot(QVector3D a, QVector3D b) { return QVector3D::dotProduct(a, b); }
float horizontal(QVector3D v) { return std::hypot(v.x(), v.y()); }

struct Trace {
    float fraction{1};
    QVector3D normal;
    bool solid{};
    QVector3D end(QVector3D a, QVector3D b) const { return a + fraction * (b - a); }
};

// Intersect the motion segment with the half spaces of brush + player box.
// Choose the limiting plane before backing away by the GoldSrc trace epsilon.
Trace sweepBrush(const SceneBrush& brush, QVector3D a, QVector3D b, QVector3D size) {
    float enter = -1, leave = 1, safe = 0;
    QVector3D normal;
    bool inside = true;
    auto clip = [&](float from, float to, QVector3D outward) {
        if (from >= 0 && to >= 0) return false;
        if (from >= 0) {
            inside = false;
            const float t = from / (from - to);
            if (t > enter) {
                enter = t;
                safe = std::max(0.f, (from - skin) / (from - to));
                normal = outward;
            }
        } else if (to >= 0) {
            leave = std::min(leave, from / (from - to));
        }
        return enter < leave;
    };
    for (int axis = 0; axis < 3; ++axis) {
        QVector3D unit;
        unit[axis] = 1;
        const float low = brush.low[axis] - size[axis], high = brush.high[axis] + size[axis];
        if (!clip(low - a[axis], low - b[axis], -unit) ||
            !clip(a[axis] - high, b[axis] - high, unit)) return {};
    }
    auto plane = [&](const auto& surface) {
        const auto n = surface.inward;
        const float d = surface.distance - dot({std::abs(n.x()), std::abs(n.y()), std::abs(n.z())}, size);
        return clip(d - dot(a, n), d - dot(b, n), -n);
    };
    for (const auto& f : brush.faces) if (!plane(f)) return {};
    for (const auto& f : brush.bevels) if (!plane(f)) return {};
    return {inside ? 0.f : safe, normal, inside};
}

struct CollisionWorld {
    const BrushScene& scene;
    std::span<const ViewBounds> blocks;
    int stride;
};

Trace sweep(const CollisionWorld& world, QVector3D a, QVector3D b, WalkerHull hull) {
    Trace best;
    const auto size = hull.extents();
    const QVector3D low = QVector3D(std::min(a.x(), b.x()), std::min(a.y(), b.y()), std::min(a.z(), b.z())) - size;
    const QVector3D high = QVector3D(std::max(a.x(), b.x()), std::max(a.y(), b.y()), std::max(a.z(), b.z())) + size;
    // Both levels cover the entire segment, including one-unit walls between endpoints.
    const ViewBounds swept{low,high};
    const auto& brushes = world.scene.brushes;
    const auto count = brushes.size();
    const qsizetype stride = world.blocks.empty() ? count : world.stride;
    for (qsizetype first=0, block=0; first<count; first+=stride, ++block) {
        if (!world.blocks.empty() && !world.blocks[block].intersects(swept)) continue;
        const auto end = std::min(first+stride,count);
        for (auto i=first; i<end; ++i) {
            const auto& brush = brushes[i];
            if (!swept.intersects({brush.low,brush.high})) continue;
            const auto hit = sweepBrush(brush, a, b, size);
            if (hit.solid) return hit;
            if (hit.fraction < best.fraction) best = hit;
        }
    }
    return best;
}

bool categorize(const CollisionWorld& scene, QVector3D& origin, float vz, WalkerHull hull) {
    if (vz > 180) return false;
    const auto below = origin - 2 * up;
    const auto hit = sweep(scene, origin, below, hull);
    if (hit.normal.z() < walkable) return false;
    origin = hit.end(origin, below);
    return true;
}

QVector3D clipVelocity(QVector3D v, QVector3D n) {
    auto out = v - dot(v, n) * n;
    for (int i = 0; i < 3; ++i)
        if (std::abs(out[i]) < .1f) out[i] = 0;
    return out;
}

struct Move {
    QVector3D pos, vel;
    bool blocked{};
    std::optional<QPointF> landing;
};
Move slide(const CollisionWorld& scene, QVector3D start, QVector3D velocity, WalkerHull hull, float dt, bool airborne = false) {
    Move m{start, velocity};
    QVector3D original = velocity;
    std::array<QVector3D, 4> planes;
    int count = 0;
    bool advanced = false;
    for (int bump = 0; bump < 4 && !m.vel.isNull(); ++bump) {
        const auto dest = m.pos + m.vel * dt;
        const auto hit = sweep(scene, m.pos, dest, hull);
        if (hit.solid) { m.vel = {}; m.blocked = true; break; }
        if (hit.fraction > 0) {
            advanced = true;
            m.pos = hit.end(m.pos, dest);
            original = m.vel;
            count = 0;
        }
        if (hit.fraction == 1) break;
        m.blocked = true;
        if (!m.landing && hit.normal.z() >= walkable && m.vel.z() < 0)
            m.landing = m.pos.toPointF();
        dt *= 1 - hit.fraction;
        planes[count++] = hit.normal;
        if (airborne && count == 1) {
            original = m.vel = clipVelocity(original, hit.normal);
            continue;
        }
        int i = 0;
        for (; i < count; ++i) {
            m.vel = clipVelocity(original, planes[i]);
            int j = 0;
            for (; j < count; ++j)
                if (j != i && dot(m.vel, planes[j]) < 0) break;
            if (j == count) break;
        }
        if (i == count) {
            m.vel = {};
            if (count == 2) {
                const auto crease = QVector3D::crossProduct(planes[0], planes[1]);
                m.vel = crease * dot(original, crease);
            }
        }
        if (dot(m.vel, velocity) <= 0) m.vel = {};
    }
    if (!advanced) m.vel = {};
    return m;
}
Move walkMove(const CollisionWorld& scene, QVector3D origin, QVector3D velocity, WalkerHull hull, float dt) {
    auto flat = slide(scene, origin, velocity, hull, dt);
    if (!flat.blocked) return flat;
    const auto above = origin + up * stepHeight;
    const auto rise = sweep(scene, origin, above, hull);
    if (rise.solid) return flat;
    auto raised = slide(scene, rise.end(origin, above), velocity, hull, dt);
    const auto below = raised.pos - up * stepHeight;
    const auto drop = sweep(scene, raised.pos, below, hull);
    if (drop.normal.z() < walkable) return flat;
    raised.pos = drop.end(raised.pos, below);
    if (horizontal(raised.pos - origin) < horizontal(flat.pos - origin)) return flat;
    raised.vel.setZ(flat.vel.z());
    return raised;
}

void stance(const CollisionWorld& scene, WalkerState& s, QVector3D& origin, bool duck, float dt, float vz) {
    s.duckMs = duck ? (s.duckHeld ? std::min(400.f, s.duckMs + dt * 1000) : 0.f) : 0.f;
    if (duck && !s.duckHeld && !s.hull.crouched) s.duckTransition = true;
    s.duckHeld = duck;
    bool wantHull = duck && (s.hull.crouched || !s.grounded || s.duckMs >= 400);
    if (wantHull != s.hull.crouched || (!duck && s.duckTransition)) {
        WalkerHull next{wantHull};
        // Classic PM_UnDuck attempts an 18-unit rise even on an early ground release.
        const auto dest = origin + up * (s.grounded ? (wantHull ? -18.f : 18.f) : 0.f);
        if (!sweep(scene,dest,dest,next).solid && (wantHull || !sweep(scene,dest,dest,s.hull).solid)) {
            s.hull = next;
            origin = dest;
            s.duckTransition = false;
            s.grounded = categorize(scene, origin, vz, s.hull);
        }
    }
    const float phase = s.duckMs / 400.f;
    const float standing = s.standingViewOffset();
    const float drop = standing + 18.f - WalkerState::crouchViewOffset;
    s.viewOffset = s.hull.crouched ? WalkerState::crouchViewOffset : standing - drop * phase * phase * (3 - 2 * phase);
}
} // namespace

bool SceneBrush::overlapsWalker(QVector3D origin, WalkerHull hull) const {
    return sweepBrush(*this, origin, origin, hull.extents()).solid;
}
std::optional<float> BrushScene::standingOrigin(const SceneBrush& brush, QVector3D p, WalkerHull hull) const {
    p.setZ(brush.high.z() + hull.halfHeight() + 1);
    auto below = p;
    below.setZ(brush.low.z() - hull.halfHeight() - 1);
    const auto hit = sweepBrush(brush, p, below, hull.extents());
    if (hit.normal.z() < walkable) return {};
    return hit.end(p, below).z();
}

namespace {
WalkerStep movePlayer(const CollisionWorld& world, WalkerState& s, QVector3D& origin, QVector3D& velocity,
    QVector3D direction, bool jump, float dt, bool slow, int maxSpeed, int airAcceleration, bool duck) {
    dt = std::clamp(dt, 0.f, .05f);
    WalkerStep step;
    const bool halfLife = s.game == WalkGame::HalfLife;
    if (maxSpeed <= 0) maxSpeed = halfLife ? BrushScene::halfLifeWalkSpeed : BrushScene::defaultWalkSpeed;
    s.staminaMs = halfLife ? 0.f : std::max(0.f, s.staminaMs - 1000 * dt);
    s.grounded = categorize(world, origin, velocity.z(), s.hull);
    // HL's PM_Duck scales input only when already in the short hull.
    const bool cropDuck = s.hull.crouched || (!halfLife && (duck || s.duckTransition));
    stance(world, s, origin, duck, dt, velocity.z());
    const float recovery = 1.f - s.staminaMs * .00019f;
    velocity.setZ(velocity.z() - 400 * dt);
    if (jump && !s.jumpHeld && s.grounded) {
        step.takeoffSpeed = horizontal(velocity);
        float speed = velocity.length();
        if (halfLife) {
            const float limit = 1.7f * maxSpeed;
            if (speed > limit) velocity *= (limit / speed) * .65f;
        } else if (speed > 1.2f * maxSpeed) velocity *= .96f * maxSpeed / speed;
        velocity.setZ(std::sqrt(2.f * 800 * 45) * recovery - 400 * dt);
        if (!halfLife) s.staminaMs = 1315.789429f;
        s.grounded = false;
    }
    s.jumpHeld = jump;
    if (s.grounded) {
        velocity.setZ(0);
        float speed = horizontal(velocity);
        if (speed >= .1f) {
            const auto ahead = origin + velocity * (16 / speed) - up * s.hull.halfHeight();
            const auto edge = sweep(world, ahead, ahead - 34 * up, s.hull);
            float friction = edge.fraction == 1 ? 8.f : 4.f;
            velocity *= std::max(0.f, speed - std::max(speed, 75.f) * friction * dt) / speed;
        }
        velocity *= recovery;
    }
    direction.setZ(0);
    const float input = direction.length();
    direction.normalize();
    // HL CL_CreateMove scales each axis before clamping the combined command.
    float wish = halfLife ? std::min(float(maxSpeed), input * 400.f * (slow ? .3f : 1.f))
                          : std::min(1.f, input) * maxSpeed * (slow ? .52f : 1.f);
    if (cropDuck) wish *= .333f;
    float available = (s.grounded ? wish : std::min(wish, 30.f)) - dot(velocity, direction);
    if (available > 0)
        velocity += direction * std::min(available, (s.grounded ? 10 : airAcceleration) * wish * dt);
    if (s.grounded && horizontal(velocity) < 1) velocity = {};
    for (int axis = 0; axis < 3; ++axis) velocity[axis] = std::clamp(velocity[axis], -2000.f, 2000.f);
    const auto moved = s.grounded ? walkMove(world, origin, velocity, s.hull, dt)
                                  : slide(world, origin, velocity, s.hull, dt, true);
    origin = moved.pos;
    velocity = moved.vel;
    s.grounded = categorize(world, origin, velocity.z(), s.hull);
    velocity.setZ(s.grounded ? 0.f : std::max(-2000.f, velocity.z() - 400 * dt));
    if (s.grounded) step.groundContact = moved.landing.value_or(origin.toPointF());
    return step;
}
} // namespace

WalkerStep BrushScene::advanceWalker(WalkerState& s, QVector3D& origin, QVector3D& velocity,
    QVector3D direction, bool jump, float dt, bool slow, int maxSpeed, int airAcceleration, bool duck) const {
    return movePlayer({*this,{},0},s,origin,velocity,direction,jump,dt,slow,maxSpeed,airAcceleration,duck);
}

WalkerStep WalkEntities::advancePlayer(QVector3D& origin, QVector3D& velocity,
    QVector3D direction, bool jump, float dt, bool slow, int maxSpeed, int airAcceleration, bool duck) {
    return movePlayer({solids,collisionBlocks,blockSize},player,origin,velocity,direction,jump,dt,slow,maxSpeed,airAcceleration,duck);
}
} // namespace gams
