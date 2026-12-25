#include "walk_entities.h"
#include <span>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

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
    if (brush.walkThrough) return {};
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

Trace sweepBox(const CollisionWorld& world, QVector3D a, QVector3D b, QVector3D size) {
    Trace best;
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

Trace sweep(const CollisionWorld& world, QVector3D a, QVector3D b, WalkerHull hull) {
    return sweepBox(world,a,b,hull.extents());
}

// Use only the small PM_CheckStuck probes. Larger teleports can skip a
// thin detail in a source MAP. Validate the entire hull at every candidate.
bool freeStuckHull(const CollisionWorld& world, QVector3D& origin, WalkerHull hull) {
    const auto attempt = [&](QVector3D offset) {
        const auto candidate = origin+offset;
        if (sweep(world,candidate,candidate,hull).solid) return false;
        origin = candidate;
        return true;
    };
    constexpr float nudge = .125f;
    for (int axis : {2,1,0})
        for (float sign : {-nudge,nudge}) {
            QVector3D offset;
            offset[axis] = sign;
            if (attempt(offset)) return true;
        }
    for (float x : {-nudge,nudge})
        for (float y : {-nudge,nudge})
            for (float z : {-nudge,nudge})
                if (attempt({x,y,z})) return true;
    return false;
}

bool categorize(const CollisionWorld& scene, QVector3D& origin, float vz, WalkerHull hull,
                bool* stuck = nullptr) {
    if (vz > 180 && !stuck) return false;
    const auto below = origin - 2 * up;
    const auto hit = sweep(scene, origin, vz>180 ? origin : below, hull);
    if (stuck) *stuck = hit.solid;
    if (vz>180 || hit.normal.z() < walkable) return false;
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

bool WalkEntities::blocksSpawn(QVector3D origin) const {
    return sweep({solids,collisionBlocks,blockSize},origin,origin,{}).solid;
}
float WalkEntities::initialFallLimit(float originZ) const {
    float lowest = originZ;
    if (!collisionBlocks.empty()) {
        for (const auto& block : collisionBlocks) lowest = std::min(lowest,block.lo.z());
    } else {
        for (const auto& solid : solids.brushes) lowest = std::min(lowest,solid.low.z());
    }
    return lowest-4096;
}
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
void checkVelocity(QVector3D& velocity) {
    for (int axis=0;axis<3;++axis) {
        const float value = velocity[axis];
        velocity[axis] = std::isfinite(value) ? std::clamp(value,-2000.f,2000.f) : 0.f;
    }
}

} // namespace

WalkerStep movePlayer(const CollisionWorld& world, WalkerState& s, QVector3D& origin, QVector3D& velocity,
    QVector3D direction, bool jump, float dt, bool slow, int maxSpeed, int airAcceleration, bool duck,
    QVector3D push, float gravityScale) {
    dt = std::clamp(dt, 0.f, .05f);
    WalkerStep step;
    const bool halfLife = s.game == WalkGame::HalfLife;
    if (maxSpeed <= 0) maxSpeed = halfLife ? BrushScene::halfLifeWalkSpeed : BrushScene::defaultWalkSpeed;
    s.staminaMs = halfLife ? 0.f : std::max(0.f, s.staminaMs - 1000 * dt);
    // The ordinary floor probe also reports a solid start. Avoid another
    // collision query on every movement tick when the player is clear.
    bool stuck = false;
    s.grounded = categorize(world, origin, velocity.z(), s.hull, &stuck);
    if (stuck && dt>0) {
        if (!freeStuckHull(world,origin,s.hull)) {
            velocity = {};
            return step;
        }
        s.grounded = categorize(world, origin, velocity.z(), s.hull);
    }
    // HL's PM_Duck scales input only when already in the short hull.
    const bool cropDuck = s.hull.crouched || (!halfLife && (duck || s.duckTransition));
    stance(world, s, origin, duck, dt, velocity.z());
    const float recovery = 1.f - s.staminaMs * .00019f;
    const float halfGravity = 400 * gravityScale * dt;
    velocity.setZ(velocity.z() - halfGravity);
    // PM_AddCorrectGravity checks each component before jumping, ground
    // friction or acceleration can propagate an invalid or excessive speed.
    checkVelocity(velocity);
    if (jump && !s.jumpHeld && s.grounded) {
        step.takeoffSpeed = horizontal(velocity);
        float speed = velocity.length();
        if (halfLife) {
            const float limit = 1.7f * maxSpeed;
            if (speed > limit) velocity *= (limit / speed) * .65f;
        } else if (speed > 1.2f * maxSpeed) velocity *= .96f * maxSpeed / speed;
        velocity.setZ(std::sqrt(2.f * 800 * 45) * recovery - halfGravity);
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
    // A continuous trigger supplies a base velocity for this step, not
    // another impulse every tick. Sweep it against the same walls as input.
    if (push.z()>0) s.grounded = false;
    velocity += push;
    checkVelocity(velocity);
    const auto moved = s.grounded ? walkMove(world, origin, velocity, s.hull, dt)
                                  : slide(world, origin, velocity, s.hull, dt, true);
    origin = moved.pos;
    velocity = moved.vel;
    for (int axis=0; axis<3; ++axis)
        if (push[axis]!=0 && velocity[axis]!=0) velocity[axis] -= push[axis];
    s.grounded = categorize(world, origin, velocity.z(), s.hull);
    velocity.setZ(s.grounded ? 0.f : std::max(-2000.f, velocity.z() - halfGravity));
    if (s.grounded) step.groundContact = moved.landing.value_or(origin.toPointF());
    return step;
}
namespace {
// PM_CheckWaterJump uses the player's facing, not the strafe direction.
// Probe the lip and the opening with points, then check that the actual
// MAP hull fits along the way up and over the edge.
QVector3D bankPush(const CollisionWorld& world, QVector3D origin, QVector3D velocity,
                   QVector3D facing, WalkerHull hull) {
    facing.setZ(0);
    if (facing.isNull() || velocity.z()<-180 || dot(velocity,facing)<0) return {};
    const auto reach = facing.normalized()*24;
    const auto low = origin+up*8;
    const auto wall = sweepBox(world,low,low+reach,{});
    if (wall.solid || wall.fraction>=1 || std::abs(wall.normal.z())>=.1f) return {};
    const auto high = origin+up*hull.halfHeight();
    if (sweepBox(world,high,high+reach,{}).fraction<1) return {};
    const auto top = sweepBox(world,high+reach,low+reach,{});
    if (top.normal.z()<walkable) return {};
    const auto raised = origin+up*(top.end(high+reach,low+reach).z()+hull.halfHeight()-origin.z());
    if (sweep(world,origin,raised,hull).fraction<1 ||
        sweep(world,raised,raised+reach,hull).fraction<1) return {};
    return -50*wall.normal;
}
} // namespace

WalkerStep WalkEntities::advancePlayer(QVector3D& origin, QVector3D& velocity,
    QVector3D direction, bool jump, float dt, bool slow, int maxSpeed, int airAcceleration, bool duck,
    QVector3D viewForward) {
    const CollisionWorld world{solids,collisionBlocks,blockSize};
    const auto walk = [&] {
        if (!immersion || velocity.z()<=0) waterJump = 0;
        if (immersion==2 && !waterJump && !duck && dt>0) {
            waterJumpPush = bankPush(world,origin,velocity,viewForward.isNull() ? direction : viewForward,player.hull);
            if (!waterJumpPush.isNull()) {
                waterJump = 2.f;
                velocity.setZ(225);
            }
        }
        if (waterJump>0) {
            // Keep the wall-normal push until clear of the water. Releasing
            // the keys or turning mid-jump must not redirect the impulse.
            waterJump = std::max(0.f,waterJump-dt);
            player.grounded = false;
            player.jumpHeld = jump;
            const auto moved = slide(world,origin,{waterJumpPush.x(),waterJumpPush.y(),velocity.z()},
                                     player.hull,dt,true);
            origin = moved.pos;
            velocity = moved.vel;
            return WalkerStep{};
        } else if (swimming() && dt>0) {
            player.grounded = false;
            player.jumpHeld = jump;
            player.staminaMs = 0;
            // Crouch is a dive command here. Keep the current hull under low ceilings.
            stance(world,player,origin,false,dt,velocity.z());
            const float speed = maxSpeed>0 ? maxSpeed : player.game==WalkGame::HalfLife ?
                BrushScene::halfLifeWalkSpeed : BrushScene::defaultWalkSpeed;
            const float cap = speed*(slow ? .4f : .8f);
            auto wish = direction.normalized()*cap;
            if (duck && !jump) wish.setZ(-120.f);
            else if (wish.isNull()) wish = -up*48;
            if (wish.length()>cap) wish = wish.normalized()*cap;
            // PM_WaterMove damps the existing momentum and accelerates only
            // by the missing speed along the command, preserving lateral drift.
            if (jump && !duck) velocity.setZ(100);
            velocity += pushVelocity;
            checkVelocity(velocity);
            velocity *= 1-4*dt;
            const float speedWanted = wish.length();
            const float missing = speedWanted-velocity.length();
            const float budget = 10*speedWanted*dt;
            if (wish.z()>0 && velocity.z()<0) {
                // Preserve the editor's pitch-up control after a Ctrl dive:
                // spend the same acceleration budget reversing the descent.
                const auto change = wish-velocity;
                velocity += change.normalized()*std::min(change.length(),budget);
            } else if (missing>0) velocity += wish.normalized()*std::min(missing,budget);
            auto moved = slide(world,origin,velocity,player.hull,dt,true);
            // Holding jump should float at the surface, without alternating
            // between falling and swimming every few frames.
            if (jump && immersion==2 && moved.pos.z()>origin.z() && pushVelocity.z()==0) {
                sampleWater(moved.pos);
                if (immersion==1) {
                    auto surface = moved.pos;
                    surface.setZ(origin.z());
                    sampleWater(surface);
                    if (swimming() && sweep(world,moved.pos,surface,player.hull).fraction==1) {
                        moved.pos = surface;
                        moved.vel.setZ(0);
                    }
                }
            }
            origin = moved.pos;
            velocity = moved.vel;
            for (int i=0; i<3; ++i)
                if (velocity[i]!=0) velocity[i] -= pushVelocity[i];
            return WalkerStep{};
        }
        return movePlayer(world,player,origin,velocity,direction,jump,dt,slow,maxSpeed,airAcceleration,duck,pushVelocity,gravityScale);
    };
    if (ladders.isEmpty() || dt<=0) return walk();
    ladderDetach = std::max(0.f,ladderDetach-dt);
    if (ladderDetach>0) return walk();

    const float feet = origin.z()-player.hull.halfHeight();
    const auto touches = [&](const SceneBrush& ladder) {
        // Still straddling the lip after the feet clear it. Let the player
        // step onto the landing instead of falling into the gap in front.
        if (feet>ladder.high.z()+2) return false;
        auto probe = origin;
        probe.setZ(std::min(origin.z(),ladder.high.z()+player.hull.halfHeight()-1));
        // A backing wall can stop the hull one trace epsilon before a flush ladder.
        return sweepBrush(ladder,probe,probe,player.hull.extents()+QVector3D(2*skin,2*skin,0)).solid;
    };
    if (climbing() && !touches(ladders.at(ladderIndex))) ladderIndex = -1;
    if (!climbing()) {
        for (int i=0; i<ladders.size(); ++i) {
            const auto& ladder = ladders.at(i);
            if (!touches(ladder)) continue;
            // Use the actual face plane, including for ladders on angled walls.
            float nearest = -std::numeric_limits<float>::infinity();
            QVector3D normal;
            for (const auto& face : ladder.faces) {
                if (std::abs(face.inward.z())>.5f) continue;
                const float separation = face.distance-dot(face.inward,origin);
                if (separation<=nearest) continue;
                nearest = separation;
                normal = {-face.inward.x(),-face.inward.y(),0};
            }
            if (normal.isNull()) continue;
            normal.normalize();
            if (dot(direction,normal)>=-.1f) continue;
            // Back over the lip from the platform to descend.
            if (feet>=ladder.high.z()-skin) normal = -normal;
            ladderOut = normal;
            ladderIndex = i;
            jumpMeasurement.reset();
            break;
        }
        if (!climbing()) return walk();
    }
    const auto& ladder = ladders.at(ladderIndex);
    if (jump && !player.jumpHeld) {
        ladderIndex = -1;
        ladderDetach = .2f;
        velocity = ladderOut*220.f + up*200.f;
        player.jumpHeld = true;
        return walk();
    }
    direction.normalize();
    const auto into = -dot(direction,ladderOut);
    const bool supported = into<0 && sweep(world,origin,origin-up*2,player.hull).normal.z()>=walkable;
    if (into<0 && (feet<=ladder.low.z()+skin*2 || (supported && feet<ladder.high.z()-2))) {
        ladderIndex = -1;
        velocity = {};
        return walk();
    }
    player.jumpHeld = jump;
    player.grounded = false;
    stance(world,player,origin,duck,dt,0);
    const auto speed = (slow || player.hull.crouched) ? 80.f : 200.f;
    const auto rise = ladder.high.z()+player.hull.halfHeight()+skin-origin.z();
    auto climb = direction*speed;
    if ((into<0 && !supported) || rise>skin) {
        climb += ladderOut*(into*speed);
        climb.setZ(std::min(into*speed,std::max(0.f,rise)/dt));
    }
    const auto moved = slide(world,origin,climb,player.hull,dt);
    origin = moved.pos;
    velocity = moved.vel;
    return {};
}
} // namespace gams
