#include "walk_lighting.h"
#include <QFile>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <memory>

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
QHash<QString, QVector3D> readEmission(const QString& path) {
    QHash<QString, QVector3D> result;
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
        return result;
    while (!file.atEnd()) {
        auto line = QString::fromLatin1(file.readLine()).section("//", 0, 0).simplified();
        const auto name = line.section(' ', 0, 0);
        if (!name.isEmpty() && !name.startsWith('#'))
            result.insert(name.toUpper(), intensity(line.section(' ', 1)));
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

WalkLighting::WalkLighting(const MapDraft& d, const BrushScene& scene, const QString& radPath, Shadows mode)
    : shadowMode(mode), emission(readEmission(radPath)) {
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
    for (const auto& b : scene.brushes) {
        const auto cls = d.firstValue(b.entity, "classname");
        if (!(b.displayGroups & (ClipGroup | HintGroup | TriggerGroup)) &&
            (cls == "worldspawn" || cls == "func_wall"))
            occluders.append(b);
        if (emission.isEmpty())
            continue;
        for (const auto& face : b.faces) {
            const auto rgb = emission.value(face.texture.toUpper());
            if (rgb.isNull())
                continue;
            Source s;
            s.kind = Kind::Panel;
            s.rgb = rgb;
            s.channel = steady;
            s.direction = -face.inward;
            for (auto v : face.vertices)
                s.origin += v;
            s.origin = s.origin / float(face.vertices.size()) + s.direction;
            for (int i = 1; i + 1 < face.vertices.size(); ++i)
                s.area += .5f * QVector3D::crossProduct(face.vertices[i] - face.vertices[0],
                                                        face.vertices[i + 1] - face.vertices[0])
                                    .length();
            sources.append(s);
        }
    }
    if (mode == Shadows::Hardware && !sources.isEmpty())
        hardware = VulkanShadows::create(occluders);
    updateGains();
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

const BrushSurface* WalkLighting::firstHit(QVector3D from, QVector3D dir, float limit) const {
    const BrushSurface* hit = nullptr;
    for (const auto& b : occluders) {
        const auto end = from + dir * limit;
        bool outside = false;
        for (int i = 0; i < 3; ++i)
            outside |= std::max(from[i], end[i]) < b.low[i] || std::min(from[i], end[i]) > b.high[i];
        if (outside)
            continue;
        float enter = 0, leave = limit;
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
            limit = enter;
        }
    }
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

const WalkLightmap* WalkLighting::surface(const SceneBrush& brush, int index, int axis) {
    if (sources.isEmpty() && emission.isEmpty())
        return nullptr;
    const auto& face = brush.faces[index];
    const auto key = qMakePair(qMakePair(brush.entity, brush.index), index);
    auto* tile = cache.object(key);
    if (!tile || tile->anchor != face.vertices.first() || tile->normal != face.inward) {
        auto built = std::make_unique<Surface>();
        built->anchor = face.vertices.first();
        built->normal = face.inward;
        auto& m = built->map;
        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
        float umax = m.u0 = built->anchor[u], vmax = m.v0 = built->anchor[v];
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
        QHash<int, int> layerFor;
        const auto emitted = emission.value(face.texture.toUpper());
        built->layers.append({0, QVector<QVector3D>(m.colors.size(), QVector3D(.18f, .18f, .18f) + emitted)});
        layerFor.insert(0, 0);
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
        struct Sample { qsizetype pixel; QVector3D gain; };
        std::vector<ShadowRay> rays;
        std::vector<Sample> samples;
        for (const auto& source : sources) {
            rays.clear();
            samples.clear();
            for (qsizetype pixel = 0; pixel < positions.size(); ++pixel) {
                ShadowRay ray;
                const auto gain = contribution(source, positions[pixel], -face.inward, ray);
                if (gain.isNull()) continue;
                rays.push_back(ray);
                samples.push_back({pixel, gain});
            }
            if (hardware && !hardware->trace(rays)) hardware.reset();
            for (size_t i = 0; i < rays.size(); ++i) {
                const auto& ray = rays[i];
                if (shadowMode != Shadows::DirectLight) {
                    bool blocked;
                    if (hardware) {
                        blocked = source.kind == Kind::Sun ? !hardware->sky(ray.hit) : ray.hit >= 0;
                    } else {
                        const auto* hit = firstHit(ray.origin, ray.direction, ray.distance);
                        blocked = source.kind == Kind::Sun ? !hit || hit->texture.compare("SKY", Qt::CaseInsensitive) != 0 : hit != nullptr;
                    }
                    if (blocked) continue;
                }
                if (!layerFor.contains(source.channel)) {
                    layerFor.insert(source.channel, int(built->layers.size()));
                    built->layers.append({source.channel, QVector<QVector3D>(m.colors.size())});
                }
                built->layers[layerFor.value(source.channel)].samples[samples[i].pixel] += samples[i].gain;
            }
        }
        const auto cost = 1 + (1 + built->layers.size()) * m.colors.size() * sizeof(QVector3D) / 1024;
        tile = built.get();
        if (!cache.insert(key, built.release(), cost))
            return nullptr;
    }
    if (tile->generation != generation) {
        // Channel zero is permanently on. A flicker elsewhere cannot change a static-only tile.
        if (tile->generation && tile->layers.size() == 1) {
            tile->generation = generation;
            return &tile->map;
        }
        tile->map.colors.fill({});
        for (const auto& layer : tile->layers) {
            const auto gain = channels[layer.channel].gain;
            if (gain == 0)
                continue;
            for (int i = 0; i < layer.samples.size(); ++i)
                tile->map.colors[i] += layer.samples[i] * gain;
        }
        tile->generation = generation;
    }
    return &tile->map;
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
