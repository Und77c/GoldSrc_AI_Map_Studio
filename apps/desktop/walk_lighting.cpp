#include "walk_lighting.h"
#include "texture_light_file.h"
#include "missing_texture.h"
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <numeric>
#include <random>

namespace gams {
namespace {
float number(const QString& text, float fallback) {
    bool ok;
    const float v = text.toFloat(&ok);
    return ok && std::isfinite(v) ? v : fallback;
}
QVector3D intensity(const QString& text) {
    const auto parts = text.simplified().split(' ', Qt::SkipEmptyParts);
    if (parts.size() == 1) {
        const float white = std::clamp(number(parts[0], 0), 0.f, 65535.f) / 180;
        return {white, white, white};
    }
    if (parts.size() != 3 && parts.size() != 4)
        return {};
    const float power = parts.size() == 4 ? std::clamp(number(parts[3], 0), 0.f, 65535.f) : 255.f;
    auto component = [&](int i) { return std::clamp(number(parts[i], 0), 0.f, 255.f) * power / (255 * 180); };
    return {component(0), component(1), component(2)};
}
QHash<QString, QVector3D> readEmission(const QString& path, int& bounces) {
    QHash<QString, QVector3D> result;
    if (path.isEmpty()) return result;
    const auto file = TextureLightFile::open(path);
    if (!file) return result;
    bounces = file.value().bounces().value_or(1);
    for (const auto& [name, light] : file.value().entries().asKeyValueRange()) {
        result.insert(name, light.previewIntensity());
    }
    return result;
}
QByteArray pattern(const MapDraft& d, int id) {
    const auto custom = d.firstValue(id, "pattern").toLatin1();
    if (!custom.isEmpty() &&
        std::all_of(custom.begin(), custom.end(), [](char c) { return c >= 'a' && c <= 'z'; }))
        return custom;
    static const QList<QByteArray> styles{"m",
                                          "mmnmmommommnonmmonqnmmo",
                                          "abcdefghijklmnopqrstuvwxyzyxwvutsrqponmlkjihgfedcba",
                                          "mmmmmaaaaammmmmaaaaaabcdefgabcdefg",
                                          "mamamamamama",
                                          "jklmnopqrstuvwxyzyxwvutsrqponmlkj",
                                          "nmonqnmomnmomomno",
                                          "mmmaaaabcdefgmmmmaaaammmaamm",
                                          "mmmaaammmaaammmabcdefaaaammmmabcdefmmmaaaa",
                                          "aaaaaaaazzzzzzzz",
                                          "mmamammmmammamamaaamammma",
                                          "abcdefghijklmnopqrrqponmlkjihgfedcba",
                                          "mmnnmmnnnmmnn"};
    return styles.value(d.firstValue(id, "style").toInt(), "m");
}
float dot(QVector3D a, QVector3D b) { return QVector3D::dotProduct(a, b); }
// Cosine-weighted hemisphere samples integrate diffuse incoming light with equal weights.
constexpr int pathsPerSample = 16;
using BouncePaths = std::array<std::array<QVector3D, pathsPerSample>, WalkLighting::maxPreviewBounces>;
const BouncePaths& localBounceDirections() {
    static const BouncePaths directions = [] {
        BouncePaths result;
        std::array<int, pathsPerSample> order;
        std::iota(order.begin(), order.end(), 0);
        std::mt19937 generator(72643);
        for (int depth = 0; depth < int(result.size()); ++depth) {
            // Keep the fast first pass identical. Decorrelate later directions so a ray
            // does not repeatedly take the same angle off successive walls.
            if (depth) std::shuffle(order.begin(), order.end(), generator);
            for (int path = 0; path < pathsPerSample; ++path) {
                const int i = order[path];
                const float r2 = (i + .5f) / pathsPerSample, phi = i * 2.39996323f + depth * 1.618034f;
                result[depth][path] = {std::sqrt(r2) * std::cos(phi), std::sqrt(r2) * std::sin(phi), std::sqrt(1 - r2)};
            }
        }
        return result;
    }();
    return directions;
}
QVector3D worldDirection(QVector3D local, QVector3D normal) {
    const auto reference = std::abs(normal.z()) < .9f ? QVector3D(0,0,1) : QVector3D(0,1,0);
    const auto tangent = QVector3D::crossProduct(reference, normal).normalized();
    const auto bitangent = QVector3D::crossProduct(normal, tangent);
    return normal * local.z() + tangent * local.x() + bitangent * local.y();
}
QVector3D materialReflectance(const QImage& image) {
    if (image.isNull() || image.cacheKey() == missingMapTexture().cacheKey())
        return {.4f, .4f, .4f};
    const auto mean = image.scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0);
    return QVector3D(mean.redF(), mean.greenF(), mean.blueF()) * .75f;
}
QVector3D direction(const MapDraft& d, int id) {
    const auto angles = d.firstValue(id, "angles").simplified().split(' ');
    const float yaw = number(angles.value(1), number(d.firstValue(id, "angle"), 0));
    const float pitch = number(d.firstValue(id, "pitch"), number(angles.value(0), 0));
    if (yaw == -1 || yaw == -2)
        return {0, 0, yaw == -1 ? 1.f : -1.f};
    const float p = qDegreesToRadians(pitch), y = qDegreesToRadians(yaw);
    return {std::cos(p) * std::cos(y), std::cos(p) * std::sin(y), std::sin(p)};
}
} // namespace

WalkLighting::WalkLighting(const MapDraft& d, const BrushScene& scene, const QString& radPath, Shadows mode,
                           std::shared_ptr<VulkanRayDevice> device, const QHash<QString, QVector3D>* liveEmission,
                           const QHash<QString, QImage>* bounceMaterials)
    : shadowMode(mode), emission(liveEmission ? *liveEmission : readEmission(radPath, bounceCount)) {
    const int steady = channel({}, "m", true);
    QHash<QString, QVector3D> origins;
    for (const auto& p : scene.points) {
        const QString name = d.firstValue(p.entity, "targetname");
        if (!name.isEmpty())
            origins.insert(name, p.position);
    }
    for (const auto& p : scene.points) {
        if (p.classname != "light" && p.classname != "light_spot" && p.classname != "light_environment")
            continue;
        Source s;
        s.kind = p.classname == "light_environment" ? Kind::Sun
                 : p.classname == "light_spot"      ? Kind::Spot
                                                    : Kind::Point;
        if (s.kind == Kind::Spot && d.firstValue(p.entity, "_sky") == "1")
            s.kind = Kind::Sun;
        s.origin = p.position;
        const auto light = d.firstValue(p.entity, "_light");
        s.rgb = intensity(light.isEmpty() ? "255 255 255 200" : light);
        const auto target = origins.constFind(d.firstValue(p.entity, "target"));
        s.direction = target == origins.cend() ? direction(d, p.entity) : (*target - p.position).normalized();
        const float inner = std::clamp(number(d.firstValue(p.entity, "_cone"), 30), 0.f, 180.f);
        const float outer = std::clamp(number(d.firstValue(p.entity, "_cone2"), 45), inner, 180.f);
        s.inner = std::cos(qDegreesToRadians(inner));
        s.outer = std::cos(qDegreesToRadians(outer));
        const auto name = d.firstValue(p.entity, "targetname");
        s.channel = channel(name, pattern(d, p.entity),
                            name.isEmpty() || !(d.firstValue(p.entity, "spawnflags").toInt() & 1));
        sources.append(s);
    }
    // Keep the unit-white light contribution of each edited texture in a separate layer.
    // A color or brightness change can then reuse the visibility and attenuation samples.
    if (liveEmission) {
        for (const auto& [name, tint] : liveEmission->asKeyValueRange()) {
            emissionChannels.insert(name, int(channels.size()));
            channels.append({{}, "m", true, 0, tint});
        }
    }
    int lastEntity = -1;
    bool castsShadow = false;
    for (const auto& b : scene.brushes) {
        if (lastEntity != b.entity) {
            lastEntity = b.entity;
            const auto cls = d.firstValue(b.entity, "classname");
            castsShadow = cls == "worldspawn" || cls == "func_wall";
        }
        if (!(b.displayGroups & (ClipGroup | HintGroup | TriggerGroup)) &&
            castsShadow)
            occluders.append(b);
        if (emission.isEmpty())
            continue;
        for (const auto& face : b.faces) {
            const auto name = face.texture.toUpper();
            const auto emitter = emissionChannels.value(name, steady);
            const auto rgb = emitter != steady ? QVector3D(1, 1, 1) : emission.value(name);
            if (rgb.isNull())
                continue;
            Source s;
            s.kind = Kind::Panel;
            s.rgb = rgb;
            s.channel = emitter;
            s.direction = -face.inward;
            for (auto v : face.vertices)
                s.origin += v;
            s.origin = s.origin / float(face.vertices.size()) + s.direction;
            for (int i = 1; i + 1 < face.vertices.size(); ++i)
                s.area += .5f * QVector3D::crossProduct(face.vertices[i] - face.vertices[0],
                                                        face.vertices[i + 1] - face.vertices[0])
                                    .length();
            if (bounceMaterials) panels.append(int(sources.size()));
            sources.append(s);
        }
    }
    if (!panels.isEmpty() && !occluders.isEmpty()) {
        for (const auto& brush : std::as_const(occluders))
            for (const auto& face : brush.faces) {
                const auto name = face.texture.toUpper();
                if (!reflectance.contains(name))
                    reflectance.insert(name, isVisibleSolidTexture(name)
                        ? materialReflectance(bounceMaterials->value(name)) : QVector3D{});
            }
    }
    if (mode == Shadows::Hardware && !sources.isEmpty())
        hardware = VulkanShadows::create(occluders, std::move(device));
    const bool softwareShadows = !hardware && mode != Shadows::DirectLight && !sources.isEmpty();
    if (!occluders.isEmpty() && (!panels.isEmpty() || (softwareShadows && occluders.size() > 6))) {
        occluderOrder.resize(occluders.size());
        std::iota(occluderOrder.begin(), occluderOrder.end(), 0);
        indexOccluders(0, int(occluders.size()));
    }
    updateGains();
}

void WalkLighting::setPreviewBounces(int count) {
    count = std::clamp(count, 0, maxPreviewBounces);
    if (count == bounceCount) return;
    bounceCount = count;
    cache.clear();
    ++generation;
}

bool WalkLighting::updatePreviewEmission(const QHash<QString, QVector3D>& values) {
    if (emission == values) return true;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (!emissionChannels.contains(it.key())) return false;
    for (const auto& [name, index] : emissionChannels.asKeyValueRange())
        channels[index].tint = values.value(name);
    emission = values;
    ++generation;
    return true;
}

bool WalkLighting::matchesEmissionFile(const QString& path) const {
    int savedBounces = 1;
    return emission == readEmission(path, savedBounces) && bounceCount == savedBounces;
}

int WalkLighting::channel(const QString& name, const QByteArray& p, bool enabled) {
    for (int i = 0; i < channels.size(); ++i) {
        const auto& c = channels[i];
        if (c.name == name && c.pattern == p && c.enabled == enabled)
            return i;
    }
    const int id = int(channels.size());
    channels.append({name, p, enabled, 0});
    if (!name.isEmpty())
        targets.insert(name, id);
    return id;
}
bool WalkLighting::hasTarget(const QString& name) const { return targets.contains(name); }
bool WalkLighting::toggle(const QString& name) {
    const auto ids = targets.values(name);
    for (int id : ids)
        channels[id].enabled = !channels[id].enabled;
    if (!ids.isEmpty())
        updateGains();
    return !ids.isEmpty();
}
bool WalkLighting::advance(double seconds) {
    const auto next = qint64(seconds * 10);
    if (next == tick)
        return false;
    tick = next;
    return updateGains();
}
bool WalkLighting::updateGains() {
    bool changed = false;
    for (auto& c : channels) {
        const float gain = c.enabled ? (c.pattern[tick % c.pattern.size()] - 'a') / 12.f : 0.f;
        changed |= gain != c.gain;
        c.gain = gain;
    }
    if (changed)
        ++generation;
    return changed;
}

int WalkLighting::indexOccluders(int begin, int end) {
    const auto& first = occluders.at(occluderOrder.at(begin));
    BoundsNode node{first.low, first.high, begin, end};
    for (int i = begin + 1; i < end; ++i)
        for (int axis = 0; axis < 3; ++axis) {
            const auto& brush = occluders.at(occluderOrder.at(i));
            node.low[axis] = std::min(node.low[axis], brush.low[axis]);
            node.high[axis] = std::max(node.high[axis], brush.high[axis]);
        }
    const int index = int(bounds.size());
    bounds.append(node);
    if (end - begin > 6) {
        const auto width = node.high - node.low;
        int axis = width.y() > width.x() ? 1 : 0;
        if (width.z() > width[axis]) axis = 2;
        const int mid = begin + (end - begin) / 2;
        auto center = [&](int i) { return occluders.at(i).low[axis] + occluders.at(i).high[axis]; };
        std::nth_element(occluderOrder.begin()+begin, occluderOrder.begin()+mid, occluderOrder.begin()+end,
                         [&](int a, int b) { return center(a) < center(b); });
        const int left = indexOccluders(begin, mid), right = indexOccluders(mid, end);
        bounds[index].left = left;
        bounds[index].right = right;
    }
    return index;
}

const BrushSurface* WalkLighting::firstHit(QVector3D from, QVector3D dir, float limit, float* hitDistance,
                                           bool anyHit) const {
    const BrushSurface* hit = nullptr;
    int hitIndex = -1;
    auto visitBrush = [&](int index) {
        const auto& b = occluders[index];
        const auto end = from + dir * limit;
        bool outside = false;
        for (int i = 0; i < 3; ++i)
            outside |= std::max(from[i], end[i]) < b.low[i] || std::min(from[i], end[i]) > b.high[i];
        if (outside)
            return;
        // A coincident SKY and wall must resolve in document order, even after partitioning.
        float enter = 0, leave = index < hitIndex ? std::nextafter(limit, std::numeric_limits<float>::infinity()) : limit;
        const BrushSurface* entry = nullptr;
        for (const auto& face : b.faces) {
            const float side = dot(from, face.inward) - face.distance, speed = dot(dir, face.inward);
            if (std::abs(speed) < 1e-6f) {
                if (side < 0) {
                    leave = -1;
                    break;
                }
            } else {
                const float t = -side / speed;
                if (speed > 0 && t >= enter) {
                    enter = t;
                    entry = &face;
                } else if (speed < 0)
                    leave = std::min(t, leave);
            }
            if (enter >= leave)
                break;
        }
        if (entry && enter < leave) {
            hit = entry;
            hitIndex = index;
            limit = enter;
        }
    };
    auto visit = [&](auto&& self, int index) -> void {
        const auto& node = bounds[index];
        float nearT = 0, farT = limit;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(dir[axis]) < 1e-8f) {
                if (from[axis] < node.low[axis] || from[axis] > node.high[axis]) return;
            } else {
                float a = (node.low[axis] - from[axis]) / dir[axis], b = (node.high[axis] - from[axis]) / dir[axis];
                if (a > b) std::swap(a, b);
                nearT = std::max(nearT, a);
                farT = std::min(farT, b);
                if (nearT > farT) return;
            }
        }
        if (node.left < 0) {
            for (int i = node.begin; i < node.end; ++i) {
                visitBrush(occluderOrder[i]);
                if (anyHit && hit) return;
            }
        } else {
            self(self, node.left);
            if (!anyHit || !hit) self(self, node.right);
        }
    };
    if (bounds.isEmpty()) {
        for (int i = 0; i < occluders.size(); ++i) visitBrush(i);
    } else visit(visit, 0);
    if (hitDistance) *hitDistance = limit;
    return hit;
}
QVector3D WalkLighting::contribution(const Source& s, QVector3D p, QVector3D normal, ShadowRay& shadow) const {
    if (s.rgb.isNull())
        return {};
    const auto delta = s.origin - p;
    const auto ray = s.kind == Kind::Sun ? -s.direction : delta.normalized();
    float weight = dot(normal, ray);
    if (weight <= 0)
        return {};
    float distance = 262144;
    if (s.kind != Kind::Sun) {
        const float squared = delta.lengthSquared();
        distance = std::sqrt(squared);
        weight *= 1.f / (1.f + squared / (128.f * 128.f));
        if (s.kind == Kind::Spot) {
            const float angle = dot(s.direction, -ray);
            if (angle < s.outer)
                return {};
            if (angle < s.inner)
                weight *= (angle - s.outer) / (s.inner - s.outer);
        }
        if (s.kind == Kind::Panel)
            weight *= std::max(0.f, dot(s.direction, -ray)) * s.area / (squared + 64.f);
    }
    if (weight < .0001f)
        return {};
    shadow = {p, distance, ray};
    return s.rgb * weight;
}

WalkLighting::Surface* WalkLighting::cachedSurface(const SceneBrush& brush, int index) {
    auto* tile = cache.object(qMakePair(qMakePair(brush.entity, brush.index), index));
    const auto& face = brush.faces[index];
    return tile && tile->anchor == face.vertices.first() && tile->normal == face.inward ? tile : nullptr;
}

static WalkLightmap makeLightmap(const BrushSurface& face, int axis) {
    WalkLightmap m;
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    float umax = m.u0 = face.vertices.first()[u], vmax = m.v0 = face.vertices.first()[v];
    for (auto p : face.vertices) {
        m.u0 = std::min(m.u0, p[u]);
        umax = std::max(umax, p[u]);
        m.v0 = std::min(m.v0, p[v]);
        vmax = std::max(vmax, p[v]);
    }
    const float du = std::max(.01f, umax - m.u0), dv = std::max(.01f, vmax - m.v0);
    m.width = std::clamp(int(std::ceil(du / 24)) + 1, 2, 48);
    m.height = std::clamp(int(std::ceil(dv / 24)) + 1, 2, 48);
    m.us = (m.width - 1) / du;
    m.vs = (m.height - 1) / dv;
    m.colors.resize(m.width * m.height);
    return m;
}

// Extend a fixed set of paths one segment per bounce. Each hit samples the emitters
// into their original colour channels, so recolouring can reuse all path lengths.
void WalkLighting::sampleBounce(const SceneBrush& brush, QVector3D normal, const QList<QVector3D>& positions,
                                const std::function<void(int, qsizetype, QVector3D)>& add) const {
    if (!bounceCount || panels.isEmpty() || bounds.isEmpty()) return;
    constexpr float reach = 1024.f;
    const float maxDistance = (bounceCount + 1) * reach;
    QList<int> nearby;
    for (int index : std::as_const(panels)) {
        const auto& origin = sources[index].origin;
        QVector3D closest;
        for (int i = 0; i < 3; ++i)
            closest[i] = std::clamp(origin[i], brush.low[i], brush.high[i]);
        if ((origin - closest).lengthSquared() <= maxDistance * maxDistance) nearby.append(index);
    }
    if (nearby.isEmpty()) return;
    const auto& directions = localBounceDirections();
    std::array<QVector3D, pathsPerSample> firstDirections;
    for (int path = 0; path < pathsPerSample; ++path)
        firstDirections[path] = worldDirection(directions[0][path], normal);
    for (qsizetype pixel = 0; pixel < positions.size(); ++pixel) {
        auto gatherAtHit = [&](QVector3D& origin, QVector3D dir, QVector3D& throughput, QVector3D& outward) {
            float distance;
            const auto* wall = firstHit(origin, dir, reach, &distance);
            if (!wall) return false;
            throughput *= reflectance.value(wall->texture.toUpper());
            if (throughput.isNull()) return false;
            outward = -wall->inward;
            origin += distance * dir + .5f * outward;
            for (int index : std::as_const(nearby)) {
                const auto& panel = sources[index];
                ShadowRay ray;
                const auto gain = contribution(panel, origin, outward, ray);
                if (gain.isNull() || ray.distance > reach || firstHit(ray.origin, ray.direction, ray.distance)) continue;
                add(panel.channel, pixel, gain * throughput / float(pathsPerSample));
            }
            return true;
        };
        for (int path = 0; path < pathsPerSample; ++path) {
            auto firstHitPoint = positions[pixel];
            QVector3D firstWeight(1, 1, 1), firstNormal;
            if (!gatherAtHit(firstHitPoint, firstDirections[path], firstWeight, firstNormal) || bounceCount == 1)
                continue;
            // Share the first hit, then sample several outgoing directions. Split only
            // once so higher bounce counts increase work linearly rather than exponentially.
            constexpr int continuations = 8;
            for (int branch = 0; branch < continuations; ++branch) {
                auto origin = firstHitPoint, outward = firstNormal;
                auto weight = firstWeight / float(continuations);
                const int directionIndex = (path + branch * (pathsPerSample / continuations)) % pathsPerSample;
                for (int depth = 1; depth < bounceCount; ++depth) {
                    const auto dir = worldDirection(directions[depth][directionIndex], outward);
                    if (!gatherAtHit(origin, dir, weight, outward)) break;
                }
            }
        }
    }
}

void WalkLighting::sampleSurfaces(std::span<SurfaceRequest> requests) {
    struct PendingTile {
        SurfaceRequest* request;
        std::unique_ptr<Surface> tile;
        QHash<int, int> layerFor;
        void add(int channel, qsizetype pixel, QVector3D gain) {
            auto layer = layerFor.constFind(channel);
            if (layer == layerFor.cend()) {
                layer = layerFor.insert(channel, int(tile->layers.size()));
                tile->layers.append({channel, QVector<QVector3D>(tile->map.colors.size())});
            }
            tile->layers[layer.value()].samples[pixel] += gain;
        }
    };
    struct Sample { size_t tile; qsizetype pixel; QVector3D gain; int channel; bool sunlight; };
    std::vector<PendingTile> pending;
    std::vector<ShadowRay> rays;
    std::vector<Sample> samples;
    size_t pendingPixels = 0;
    auto visibleInSoftware = [&](const ShadowRay& ray, bool sunlight) {
        const auto* hit = firstHit(ray.origin, ray.direction, ray.distance, nullptr, !sunlight);
        return sunlight ? hit && hit->texture.compare("SKY", Qt::CaseInsensitive) == 0 : !hit;
    };
    auto trace = [&] {
        if (rays.empty()) return;
        if (!hardware->trace(rays)) hardware.reset();
        for (size_t i = 0; i < rays.size(); ++i) {
            const auto& sample = samples[i];
            const bool visible = hardware
                ? (sample.sunlight ? hardware->sky(rays[i].hit) : rays[i].hit < 0)
                : visibleInSoftware(rays[i], sample.sunlight);
            if (visible) pending[sample.tile].add(sample.channel, sample.pixel, sample.gain);
        }
        rays.clear();
        samples.clear();
    };
    auto publish = [&] {
        trace();
        for (auto& item : pending) {
            auto& request = *item.request;
            const auto& brush = *request.brush;
            const auto key = qMakePair(qMakePair(brush.entity, brush.index), request.faceIndex);
            auto* tile = item.tile.get();
            const auto cost = 1 + (1 + tile->layers.size()) * tile->map.colors.size() * sizeof(QVector3D) / 1024;
            if (cache.insert(key, item.tile.release(), cost))
                request.result = resolve(*tile);
        }
        pending.clear();
        pendingPixels = 0;
    };
    for (auto& request : requests) {
        request.result = {};
        if (!request.brush || (sources.isEmpty() && emission.isEmpty())) continue;
        if (auto* tile = cachedSurface(*request.brush, request.faceIndex)) {
            request.result = resolve(*tile);
            continue;
        }
        const auto& face = request.brush->faces[request.faceIndex];
        auto& item = pending.emplace_back(PendingTile{&request, std::make_unique<Surface>(), {{0, 0}}});
        auto& tile = *item.tile;
        tile.anchor = face.vertices.first();
        tile.normal = face.inward;
        tile.map = makeLightmap(face, request.axis);
        const auto& m = tile.map;
        const auto name = face.texture.toUpper();
        const int emitter = emissionChannels.value(name, 0);
        const auto emitted = emitter ? QVector3D{} : emission.value(name);
        tile.layers.append({0, QVector<QVector3D>(m.colors.size(), QVector3D(.18f, .18f, .18f) + emitted)});
        if (emitter) {
            item.layerFor.insert(emitter, int(tile.layers.size()));
            tile.layers.append({emitter, QVector<QVector3D>(m.colors.size(), QVector3D(1, 1, 1))});
        }
        const int axis = request.axis, u = (axis + 1) % 3, v = (axis + 2) % 3;
        QList<QVector3D> positions;
        positions.reserve(m.colors.size());
        for (int y = 0; y < m.height; ++y)
            for (int x = 0; x < m.width; ++x) {
                QVector3D p;
                p[u] = m.u0 + x / m.us;
                p[v] = m.v0 + y / m.vs;
                p[axis] = (face.distance - face.inward[u] * p[u] - face.inward[v] * p[v]) / face.inward[axis];
                positions.append(p - face.inward * .5f);
            }
        sampleBounce(*request.brush, -face.inward, positions, [&](int channel, qsizetype pixel, QVector3D gain) {
            item.add(channel, pixel, gain);
        });
        for (const auto& source : sources) {
            const bool sunlight = source.kind == Kind::Sun;
            for (qsizetype pixel = 0; pixel < positions.size(); ++pixel) {
                ShadowRay ray;
                const auto gain = contribution(source, positions[pixel], -face.inward, ray);
                if (gain.isNull()) continue;
                if (hardware) {
                    rays.push_back(ray);
                    samples.push_back({pending.size() - 1, pixel, gain, source.channel, sunlight});
                    if (rays.size() == VulkanShadows::batchCapacity) trace();
                } else if ((shadowMode == Shadows::DirectLight && (panels.isEmpty() || source.kind != Kind::Panel)) ||
                           visibleInSoftware(ray, sunlight)) {
                    item.add(source.channel, pixel, gain);
                }
            }
        }
        // Limit unfinished lightmaps as well as the GPU ray buffer on large faces.
        pendingPixels += m.colors.size();
        if (pendingPixels >= VulkanShadows::batchCapacity) publish();
    }
    publish();
}

const WalkLightmap* WalkLighting::surface(const SceneBrush& brush, int index, int axis) {
    if (sources.isEmpty() && emission.isEmpty()) return nullptr;
    if (auto* tile = cachedSurface(brush, index)) return &resolve(*tile);
    SurfaceRequest request{&brush, index, axis, {}};
    sampleSurfaces({&request, 1});
    auto* tile = cachedSurface(brush, index);
    return tile ? &tile->map : nullptr;
}

const WalkLightmap& WalkLighting::resolve(Surface& tile) {
    if (tile.generation != generation) {
        // Channel zero is permanently on. A flicker elsewhere cannot change a static-only tile.
        if (tile.generation && tile.layers.size() == 1) {
            tile.generation = generation;
            return tile.map;
        }
        tile.map.colors.fill({});
        for (const auto& layer : tile.layers) {
            const auto& channel = channels[layer.channel];
            const auto gain = channel.tint * channel.gain;
            if (gain.isNull())
                continue;
            for (int i = 0; i < layer.samples.size(); ++i)
                tile.map.colors[i] += layer.samples[i] * gain;
        }
        tile.generation = generation;
    }
    return tile.map;
}
QVector3D WalkLightmap::sample(float u, float v) const {
    u = std::clamp((u - u0) * us, 0.f, float(width - 1));
    v = std::clamp((v - v0) * vs, 0.f, float(height - 1));
    const int x = std::min(int(u), width - 2), y = std::min(int(v), height - 2), i = y * width + x;
    const float a = u - x, b = v - y;
    return (colors[i] * (1 - a) + colors[i + 1] * a) * (1 - b) +
           (colors[i + width] * (1 - a) + colors[i + width + 1] * a) * b;
}
} // namespace gams
