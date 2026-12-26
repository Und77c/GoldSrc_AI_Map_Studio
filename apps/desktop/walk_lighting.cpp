#include "walk_lighting.h"
#include "editor_render.h"
#include "texture_light_file.h"
#include "missing_texture.h"
#include <QtMath>
#include <QtConcurrentMap>
#include <QtConcurrentRun>
#include <QScopeGuard>
#include <QThread>
#include <QThreadPool>
#include <QElapsedTimer>
#include <algorithm>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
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
    static std::atomic<quint64> nextPreview{1};
    previewSerial = nextPreview.fetch_add(1, std::memory_order_relaxed);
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
    // Without a light or an emissive texture, none of the geometry can
    // cast a shadow. Avoid copying the entire world into each F5 session.
    const bool needOccluders = !sources.isEmpty() || !emission.isEmpty();
    // An unlit F5 session never requests surface samples or static shadow
    // candidates. Its collision world has already been prepared separately.
    if (!needOccluders && mode==Shadows::Software && !liveEmission && !bounceMaterials) return;
    int lastEntity = -1;
    bool castsShadow = false;
    for (const auto& b : scene.brushes) {
        if (lastEntity != b.entity) {
            lastEntity = b.entity;
            const auto cls = d.firstValue(b.entity, "classname");
            castsShadow = cls == "worldspawn" || cls == "func_wall";
            // Detail and grouped geometry stays fixed in F5 but does not
            // necessarily cast shadows. Keep these two decisions independent.
            if (mode == Shadows::Software && !liveEmission && !bounceMaterials &&
                (castsShadow || cls == "func_detail" || cls == "func_group" || cls == "func_illusionary"))
                staticEntities.insert(b.entity);
        }
        if (needOccluders && !(b.displayGroups & (ClipGroup | HintGroup | TriggerGroup)) &&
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
        if (mode != Shadows::Software && panels.size()>=32) findPanelGap();
        for (const auto& brush : std::as_const(occluders))
            for (const auto& face : brush.faces) {
                const auto name = face.texture.toUpper();
                if (!reflectance.contains(name))
                    reflectance.insert(name, isVisibleSolidTexture(name)
                        ? materialReflectance(bounceMaterials->value(name)) : QVector3D{});
            }
    }
    if ((mode == Shadows::Hardware || (mode == Shadows::HardwareOnly && device)) && !sources.isEmpty())
        hardware = VulkanShadows::create(occluders, std::move(device));
    const bool softwareShadows = !hardware && mode != Shadows::DirectLight &&
                                 mode != Shadows::HardwareOnly && !sources.isEmpty();
    if (!occluders.isEmpty() && (!panels.isEmpty() || (softwareShadows && occluders.size() > 6))) {
        // Only the private occluder copy uses this flag. The slab test must
        // use exactly the same planes as the general convex intersection.
        if (mode==Shadows::Software && sources.size()>128) {
            for (auto& b : occluders) {
                if (!b.axisAlignedBox) continue;
                unsigned planes=0;
                for (const auto& f : std::as_const(b.faces)) for (int k=0;k<3;++k) {
                    QVector3D axis;
                    axis[k]=1;
                    if (f.inward==axis && f.distance==b.low[k]) planes|=1u<<k;
                    if (f.inward==-axis && f.distance==-b.high[k]) planes|=8u<<k;
                }
                b.axisAlignedBox=b.faces.size()==6 && planes==63;
            }
        }
        occluderOrder.resize(occluders.size());
        std::iota(occluderOrder.begin(), occluderOrder.end(), 0);
        indexOccluders(0, int(occluders.size()));
        if (mode!=Shadows::Software && panels.size()>=32) indexHeightBands();
    }
    updateGains();
}

// Project the geometry onto each axis. If all emitters are in the same
// empty interval, a point in that interval sees every panel. Keep the
// endpoints well away from grazing contacts and floating point roundoff.
void WalkLighting::findPanelGap() {
    for (int axis : {2,0,1}) {
        float lo = sources.at(panels.first()).origin[axis], hi = lo;
        for (int i : std::as_const(panels)) {
            const float p = sources.at(i).origin[axis];
            lo = std::min(lo,p);
            hi = std::max(hi,p);
        }
        const float guard = .01f+1.e-5f*(1024.f+std::max(std::abs(lo),std::abs(hi)));
        float low = -std::numeric_limits<float>::infinity(), high = -low;
        for (const auto& brush : std::as_const(occluders)) {
            if (brush.high[axis]+guard < lo) low = std::max(low,brush.high[axis]+guard);
            else if (brush.low[axis]-guard > hi) high = std::min(high,brush.low[axis]-guard);
            else { high = low; break; }
        }
        if (low < high) {
            panelGap = {axis,low,high};
            return;
        }
    }
}

void WalkLighting::setPreviewBounces(int count) {
    count = std::clamp(count, 0, maxPreviewBounces);
    if (count == bounceCount) return;
    bounceCount = count;
    previewTask = {};
    previewStarted = false;
    cache.clear();
    ambientBrushes.clear();
    ++generation;
}

bool WalkLighting::updatePreviewEmission(const QHash<QString, QVector3D>& values) {
    if (emission == values) return true;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (!emissionChannels.contains(it.key())) return false;
    for (const auto& [name, index] : emissionChannels.asKeyValueRange()) {
        auto& channel = channels[index];
        const auto tint = values.value(name);
        if (channel.tint != tint) {
            channel.tint = tint;
            channel.changedAt = generation + 1;
        }
    }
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
        if (gain != c.gain) {
            changed = true;
            c.changedAt = generation + 1;
        }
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
    if (end - begin > (shadowMode==Shadows::Software && sources.size()>128 ? 3 : 6)) {
        // Median splits can put room-spanning walls in both child bounds.
        // Estimate ray work by surface area times brush count on each side.
        struct Bin {
            QVector3D low, high;
            int count{};
            void add(QVector3D a, QVector3D b, int n = 1) {
                if (!n) return;
                if (!count) { low = a; high = b; }
                else for (int k=0; k<3; ++k) {
                    low[k] = std::min(low[k],a[k]);
                    high[k] = std::max(high[k],b[k]);
                }
                count += n;
            }
            float cost() const {
                const auto d = high-low;
                return count*(d.x()*d.y()+d.y()*d.z()+d.z()*d.x());
            }
        };
        constexpr int bins = 12;
        auto bucket = [&](int i, int axis) {
            const auto& b = occluders.at(i);
            const float offset = (b.low[axis]+b.high[axis])*.5f-node.low[axis];
            return std::clamp(int(offset*bins/(node.high[axis]-node.low[axis])),0,bins-1);
        };
        float best = std::numeric_limits<float>::infinity();
        int axis = -1, split = 0;
        for (int k=0; k<3; ++k) {
            if (node.high[k]<=node.low[k]) continue;
            std::array<Bin,bins> group{};
            for (int i=begin; i<end; ++i) {
                const int id = occluderOrder.at(i);
                const auto& b = occluders.at(id);
                group[bucket(id,k)].add(b.low,b.high);
            }
            auto suffix = group;
            for (int i=bins-2; i>0; --i) {
                const auto& next = suffix[i+1];
                suffix[i].add(next.low,next.high,next.count);
            }
            Bin prefix;
            for (int i=1; i<bins; ++i) {
                const auto& prev = group[i-1];
                prefix.add(prev.low,prev.high,prev.count);
                // Bound the recursion even on highly skewed scenes.
                if (std::min(prefix.count,suffix[i].count)*16 < end-begin) continue;
                const float cost = prefix.cost()+suffix[i].cost();
                if (cost < best) { best = cost; axis = k; split = i; }
            }
        }
        int mid = begin + (end-begin)/2;
        if (axis >= 0) {
            auto* ids = occluderOrder.data();
            mid = int(std::partition(ids+begin,ids+end,[&](int id) { return bucket(id,axis)<split; })-ids);
        }
        const int left = indexOccluders(begin, mid), right = indexOccluders(mid, end);
        bounds[index].left = left;
        bounds[index].right = right;
        bounds[index].splitAxis = axis;
    }
    return index;
}

void WalkLighting::indexHeightBands() {
    // Keep the BVH for irregular scenes and very large or overlapping grids.
    // Build locally so a budget failure never publishes a partial index.
    QList<HeightBand> result;
    std::array<QList<int>,12> members;
    if (occluders.size()>65536) return;
    for (int i=0; i<occluders.size(); ++i) {
        const auto& brush = occluders.at(i);
        int j = 0;
        while (j<result.size() && (result[j].low.z()!=brush.low.z() || result[j].high.z()!=brush.high.z())) ++j;
        if (j==result.size()) {
            if (j==int(members.size())) return;
            result.append(HeightBand{brush.low,brush.high});
        }
        for (int k=0; k<2; ++k) {
            result[j].low[k] = std::min(result[j].low[k],brush.low[k]);
            result[j].high[k] = std::max(result[j].high[k],brush.high[k]);
        }
        members[j].append(i);
    }
    int cellsLeft = 65536, entriesLeft = 262144;
    for (int j=0; j<result.size(); ++j) {
        auto& band = result[j];
        const auto size = band.high-band.low;
        const float step = std::max(64.f,std::sqrt(size.x()*size.y()/float(members[j].size())));
        band.scale = 1.f/step;
        if (!(size.x()*band.scale<=4096 && size.y()*band.scale<=4096)) return;
        band.width = std::max(1,int(std::ceil(size.x()*band.scale)));
        band.height = std::max(1,int(std::ceil(size.y()*band.scale)));
        cellsLeft -= band.width*band.height;
        if (cellsLeft<0) return;
        band.cells.resize(band.width*band.height);
        for (int index : std::as_const(members[j])) {
            const auto& brush = occluders.at(index);
            const auto a = (brush.low-band.low)*band.scale, b = (brush.high-band.low)*band.scale;
            const int left = std::min(int(a.x()),band.width-1), top = std::min(int(a.y()),band.height-1);
            const int right = std::max(left,int(std::ceil(b.x()))-1), bottom = std::max(top,int(std::ceil(b.y()))-1);
            entriesLeft -= (right-left+1)*(bottom-top+1);
            if (entriesLeft<0) return;
            for (int y=top; y<=bottom; ++y)
                for (int x=left; x<=right; ++x) {
                    auto& cell = band.cells[y*band.width+x];
                    if (cell.size()>=32) return;
                    cell.append(index);
                }
        }
    }
    bands = std::move(result);
}

const BrushSurface* WalkLighting::firstHit(QVector3D from, QVector3D dir, float limit, float* hitDistance,
                                           int* blocker, int alternate) const {
    const BrushSurface* hit = nullptr;
    int hitIndex = -1;
    const auto segmentEnd = from + dir * limit;
#if defined(_M_X64)
    const bool slabs=blocker && !hitDistance && !bounds.isEmpty() &&
        shadowMode==Shadows::Software && sources.size()>128 &&
        std::abs(dir.x())>=1.e-6f && std::abs(dir.y())>=1.e-6f && std::abs(dir.z())>=1.e-6f;
#endif
    auto visitBrush = [&](int index) {
        const auto& b = occluders[index];
        const auto end = blocker ? segmentEnd : from + dir * limit;
        for (int i = 0; i < 3; ++i)
            if (std::max(from[i], end[i]) < b.low[i] || std::min(from[i], end[i]) > b.high[i]) return;
#if defined(_M_X64)
        // Local shadow queries only need a blocker. Do not substitute an
        // arbitrary face for a nearest-hit query (sunlight, SKY, bounces).
        if (slabs && b.axisAlignedBox) {
            const auto start=_mm_set_ps(0,from.z(),from.y(),from.x());
            const auto speed=_mm_set_ps(1,dir.z(),dir.y(),dir.x());
            const auto a=_mm_div_ps(_mm_sub_ps(_mm_set_ps(0,b.low.z(),b.low.y(),b.low.x()),start),speed);
            const auto z=_mm_div_ps(_mm_sub_ps(_mm_set_ps(limit,b.high.z(),b.high.y(),b.high.x()),start),speed);
            const auto nearT=_mm_min_ps(a,z);
            auto farT=_mm_max_ps(a,z);
            // A ray starting strictly inside has no entry face.
            if ((_mm_movemask_ps(_mm_cmpge_ps(nearT,_mm_setzero_ps()))&7)==0) return;
            const auto lo=_mm_max_ps(nearT,_mm_movehl_ps(nearT,nearT));
            farT=_mm_min_ps(farT,_mm_movehl_ps(farT,farT));
            const float begin=_mm_cvtss_f32(_mm_max_ss(lo,_mm_shuffle_ps(lo,lo,1)));
            const float endT=_mm_cvtss_f32(_mm_min_ss(farT,_mm_shuffle_ps(farT,farT,1)));
            if (begin<endT) {
                hit=&b.faces.constFirst();
                hitIndex=index;
                limit=begin;
            }
            return;
        }
#endif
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
    // Most local shadow rays cross many nodes. Compute the inverse once
    // and keep exact division on parallel axes and grazing intersections.
    const bool fast = (blocker || (hitDistance && shadowMode!=Shadows::Software)) && std::abs(dir.x())>=1e-8f &&
                      std::abs(dir.y())>=1e-8f && std::abs(dir.z())>=1e-8f;
#if defined(__SSE2__) || defined(_M_X64)
    __m128 origin, inverse;
#else
    QVector3D inv;
#endif
    auto intersects = [&](const BoundsNode& node) {
        if (fast) {
#if defined(__SSE2__) || defined(_M_X64)
            // Clip X, Y and Z together. Lane four clips to [0, limit].
            // Reduce the three slab intervals before the same grazing test.
            const auto a = _mm_mul_ps(_mm_sub_ps(_mm_set_ps(0,node.low.z(),node.low.y(),node.low.x()),origin),inverse);
            const auto b = _mm_mul_ps(_mm_sub_ps(_mm_set_ps(limit,node.high.z(),node.high.y(),node.high.x()),origin),inverse);
            auto lo = _mm_min_ps(a,b), hi = _mm_max_ps(a,b);
            lo = _mm_max_ps(lo,_mm_movehl_ps(lo,lo));
            hi = _mm_min_ps(hi,_mm_movehl_ps(hi,hi));
            const float enter = _mm_cvtss_f32(_mm_max_ss(lo,_mm_shuffle_ps(lo,lo,1)));
            const float leave = _mm_cvtss_f32(_mm_min_ss(hi,_mm_shuffle_ps(hi,hi,1)));
#else
            const auto a = (node.low-from)*inv;
            const auto b = (node.high-from)*inv;
            const float enter = std::max(0.f,std::max(std::min(a.x(),b.x()),
                std::max(std::min(a.y(),b.y()),std::min(a.z(),b.z()))));
            const float leave = std::min(limit,std::min(std::max(a.x(),b.x()),
                std::min(std::max(a.y(),b.y()),std::max(a.z(),b.z()))));
#endif
            const float guard = 1.e-6f*(1+enter);
            if (enter-leave > guard) return false;
            if (leave-enter > guard) return true;
        }
        float nearT = 0, farT = limit;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(dir[axis]) < 1e-8f) {
                if (from[axis] < node.low[axis] || from[axis] > node.high[axis]) return false;
            } else {
                float a = (node.low[axis] - from[axis]) / dir[axis], b = (node.high[axis] - from[axis]) / dir[axis];
                if (a > b) std::swap(a, b);
                nearT = std::max(nearT, a);
                farT = std::min(farT, b);
                if (nearT > farT) return false;
            }
        }
        return true;
    };
    auto visit = [&](auto&& self, int index) -> void {
        const auto& node = bounds[index];
        if (!intersects(node)) return;
        if (node.left < 0) {
            for (int i = node.begin; i < node.end; ++i) {
                visitBrush(occluderOrder[i]);
                if (blocker && hit) return;
            }
        } else {
            // Search towards the light first. Nearby samples often share
            // that blocker. Keep nearest-hit and coincident SKY ordering intact.
            const bool reverse = blocker && node.splitAxis>=0 && dir[node.splitAxis]>0;
            self(self, reverse ? node.right : node.left);
            if (!blocker || !hit) self(self, reverse ? node.left : node.right);
        }
    };
    // Adjacent samples of the same local light often share a blocker. Always
    // intersect the new ray. Sunlight still needs the nearest face and SKY ties.
    if (blocker && *blocker >= 0) {
        visitBrush(*blocker);
        if (hit) return hit;
    }
    // The previous row may hit a different solid than the previous pixel.
    // Both are candidates only. Test this ray before skipping the tree.
    if (blocker && alternate>=0 && alternate!=*blocker) {
        visitBrush(alternate);
        if (hit) {
            *blocker = hitIndex;
            return hit;
        }
    }
    if (!bands.isEmpty() && limit<=1024.f && std::abs(dir.z())>=1.e-6f) {
        // Clip to each height interval before looking up cells. Expand the
        // projection at seams, then use the original convex intersection
        // (including document-order ties) for every candidate.
        const float invZ = 1.f/dir.z();
        const float pad = .02f+1.e-5f*(std::abs(from.x())+std::abs(from.y())+limit);
        for (const auto& band : bands) {
            float t0 = (band.low.z()-from.z())*invZ, t1 = (band.high.z()-from.z())*invZ;
            if (t0>t1) std::swap(t0,t1);
            if (t1<-.01f || t0>limit+.01f) continue;
            const auto a = (from-band.low)+dir*std::max(0.f,t0);
            const auto b = (from-band.low)+dir*std::min(limit,t1);
            const float x0 = std::min(a.x(),b.x())-pad, y0 = std::min(a.y(),b.y())-pad;
            const float x1 = std::max(a.x(),b.x())+pad, y1 = std::max(a.y(),b.y())+pad;
            if (x1<0 || y1<0 || x0>band.high.x()-band.low.x() || y0>band.high.y()-band.low.y()) continue;
            const int left = int(std::max(0.f,x0)*band.scale), top = int(std::max(0.f,y0)*band.scale);
            const int right = std::min(band.width-1,int(x1*band.scale));
            const int bottom = std::min(band.height-1,int(y1*band.scale));
            for (int y=top; y<=bottom; ++y)
                for (int x=left; x<=right; ++x)
                    for (int i : band.cells[y*band.width+x]) {
                        visitBrush(i);
                        if (blocker && hit) {
                            *blocker = hitIndex;
                            return hit;
                        }
                    }
        }
    } else if (bounds.isEmpty()) {
        for (int i = 0; i < occluders.size(); ++i) visitBrush(i);
    } else {
        if (fast) {
#if defined(__SSE2__) || defined(_M_X64)
            origin = _mm_set_ps(0,from.z(),from.y(),from.x());
            inverse = _mm_div_ps(_mm_set1_ps(1.f),_mm_set_ps(1,dir.z(),dir.y(),dir.x()));
#else
            inv = {1.f/dir.x(),1.f/dir.y(),1.f/dir.z()};
#endif
        }
        visit(visit, 0);
    }
    if (blocker) *blocker = hitIndex;
    if (hitDistance) *hitDistance = limit;
    return hit;
}
static constexpr float minLightWeight = .0001f;
static constexpr float attenuationScale = 128.f * 128.f;
#if defined(_M_X64)
// Four independent texels. Match Qt 6 / MSVC's scaled 3-component hypot
// (including its order of operations), then use the same normalization,
// falloff and threshold as contribution(). Never reorder lights on a texel.
struct PointTexels {
    __m128 x,y,z;
    explicit PointTexels(const QVector3D* p)
        : x(_mm_setr_ps(p[0].x(),p[1].x(),p[2].x(),p[3].x())),
          y(_mm_setr_ps(p[0].y(),p[1].y(),p[2].y(),p[3].y())),
          z(_mm_setr_ps(p[0].z(),p[1].z(),p[2].z(),p[3].z())) {}

    struct Result {
        alignas(16) float weight[4],dx[4],dy[4],dz[4],distance[4];
    };
    template<bool shadows>
    int evaluate(QVector3D light,QVector3D normal,Result& out) const {
        const auto one=_mm_set1_ps(1.f);
        const auto abs=[](__m128 v) { return _mm_andnot_ps(_mm_set1_ps(-0.f),v); };
        const auto sq=[](__m128 v) { return _mm_mul_ps(v,v); };
        const auto a=_mm_sub_ps(_mm_set1_ps(light.x()),x);
        const auto b=_mm_sub_ps(_mm_set1_ps(light.y()),y);
        const auto c=_mm_sub_ps(_mm_set1_ps(light.z()),z);
        const auto xy=_mm_max_ps(abs(a),abs(b));
        const auto scale=_mm_max_ps(xy,abs(c));
        const auto divisor=_mm_or_ps(scale,_mm_and_ps(_mm_cmpeq_ps(scale,_mm_setzero_ps()),one));
        const auto p=_mm_div_ps(_mm_min_ps(abs(a),abs(b)),divisor);
        const auto q=_mm_div_ps(_mm_min_ps(xy,abs(c)),divisor);
        const auto length=_mm_mul_ps(scale,_mm_sqrt_ps(_mm_add_ps(_mm_add_ps(one,sq(p)),sq(q))));
        const auto epsilon=_mm_set1_ps(1.e-5f);
        const auto zero=_mm_cmple_ps(length,epsilon);
        const auto unit=_mm_or_ps(zero,_mm_cmple_ps(abs(_mm_sub_ps(length,one)),epsilon));
        const auto d=_mm_or_ps(_mm_and_ps(unit,one),_mm_andnot_ps(unit,length));
        const auto u=_mm_div_ps(a,d), v=_mm_div_ps(b,d), w=_mm_div_ps(c,d);
        const auto cosine=_mm_add_ps(_mm_add_ps(_mm_mul_ps(u,_mm_set1_ps(normal.x())),
                                                _mm_mul_ps(v,_mm_set1_ps(normal.y()))),
                                     _mm_mul_ps(w,_mm_set1_ps(normal.z())));
        const auto r2=_mm_add_ps(_mm_add_ps(sq(a),sq(b)),sq(c));
        const auto gain=_mm_mul_ps(cosine,_mm_div_ps(one,_mm_add_ps(one,_mm_div_ps(r2,_mm_set1_ps(attenuationScale)))));
        const auto mask=_mm_movemask_ps(_mm_andnot_ps(zero,_mm_cmpge_ps(gain,_mm_set1_ps(minLightWeight))));
        if (!mask) return 0;
        _mm_store_ps(out.weight,gain);
        if constexpr (shadows) {
            _mm_store_ps(out.dx,u);
            _mm_store_ps(out.dy,v);
            _mm_store_ps(out.dz,w);
            _mm_store_ps(out.distance,_mm_sqrt_ps(r2));
        }
        return mask;
    }
};
#endif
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
        weight *= 1.f / (1.f + squared / attenuationScale);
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
    if (weight < minLightWeight)
        return {};
    shadow = {p, distance, ray};
    return s.rgb * weight;
}

WalkLighting::Surface* WalkLighting::cachedSurface(const SceneBrush& brush, int index) {
    auto* tile = cache.object(qMakePair(qMakePair(brush.entity, brush.index), index));
    const auto& face = brush.faces[index];
    return tile && tile->normal == face.inward && tile->distance == face.distance &&
           tile->vertices == face.vertices && tile->texture == face.texture ? tile : nullptr;
}

bool WalkLighting::knownAmbient(const SceneBrush& brush, int face, int axis) const {
    if (ambientBrushes.empty() || unsigned(face)>=128) return false;
    const auto& entry = ambientBrushes[size_t(brush.index) & (ambientBrushes.size()-1)];
    return entry.faces.isSharedWith(brush.faces) && entry.unlit[axis][face];
}

void WalkLighting::rememberAmbient(const SceneBrush& brush, int face, int axis) {
    if (unsigned(face)>=128 || !staticEntities.contains(brush.entity)) return;
    if (ambientBrushes.empty()) {
        constexpr size_t limit = sizeof(void*)==8 ? 65536 : 8192;
        ambientBrushes.resize(std::bit_ceil(std::clamp<size_t>(occluders.size(),64,limit)));
    }
    // The index just selects a slot. Collisions replace the previous proof,
    // and a geometry edit detaches the shared Qt face list.
    auto& entry = ambientBrushes[size_t(brush.index) & (ambientBrushes.size()-1)];
    if (!entry.faces.isSharedWith(brush.faces)) entry = {brush.faces,{}};
    entry.unlit[axis].set(face);
}

static constexpr int maxTileSide = 48;
static WalkLightmap lightmapLayout(const BrushSurface& face, int axis) {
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
    m.width = std::clamp(int(std::ceil(du / 24)) + 1, 2, maxTileSide);
    m.height = std::clamp(int(std::ceil(dv / 24)) + 1, 2, maxTileSide);
    m.us = (m.width - 1) / du;
    m.vs = (m.height - 1) / dv;
    return m;
}

void WalkLighting::setPreviewBudget(qsizetype brushes, bool large) {
    // Keep the small-map and 32-bit budgets. A large streaming preview must
    // be able to revisit its visible tiles even when no atlas fits.
    const int mib = large && sizeof(void*)==8 && brushes>=32768 ? 128 : 32;
    if (cache.maxCost()!=mib*1024*1024) cache.setMaxCost(mib*1024*1024);
}

bool WalkLighting::bakePreview(const BrushScene& scene, WalkLightmap& atlas, std::vector<AtlasTile>& tiles, qsizetype maxTexels) {
    if (baking && baking->revision==revision() && baking->brushes.isSharedWith(scene.brushes) &&
        baking->next==baking->tiles.size() && !baking->tiles.empty() && baking->atlas.colors.size()<=maxTexels) {
        atlas=baking->atlas;
        tiles=baking->tiles;
        // Retain at most 4M samples per preview for a mode switch.
        if (atlas.colors.size()>4*1024*1024) baking.reset();
        return true;
    }
    baking.reset();
    return fillPreview(scene,atlas,tiles,maxTexels,nullptr);
}

bool WalkLighting::advancePreview(const BrushScene& scene, qsizetype maxTexels) {
    if (hardwareFailed() || !hasSurfaceLighting() || maxTexels<=0) return false;
    if (!baking || baking->revision!=revision() || !baking->brushes.isSharedWith(scene.brushes)) {
        baking=std::make_unique<PreviewBake>();
        baking->brushes=scene.brushes;
        baking->revision=revision();
    }
    auto& job=*baking;
    if (!fillPreview(scene,job.atlas,job.tiles,maxTexels,&job)) {
        baking.reset();
        return false;
    }
    return job.next<job.tiles.size();
}

bool WalkLighting::fillPreview(const BrushScene& scene, WalkLightmap& atlas, std::vector<AtlasTile>& tiles,
                               qsizetype maxTexels, PreviewBake* job) {
    QElapsedTimer elapsed;
    if (job) elapsed.start();
    // Plan in source order before issuing any shadow queries. Keep the
    // original sample spacing and RGBA32F filtering, also for sloped walls.
    constexpr int width = 2048, maxHeight = 4096;
    auto axisOf = [](const BrushSurface& face) {
        int axis=0;
        for (int j=1;j<3;++j)
            if (std::abs(face.inward[j])>std::abs(face.inward[axis])) axis=j;
        return axis;
    };
    if (!job || tiles.empty()) {
        int x=0, y=0, row=0;
        tiles.clear();
        for (const auto& brush : scene.brushes) {
            for (const auto& face : brush.faces) {
                if (face.vertices.size()<3) continue;
                const bool sky=face.texture.compare("SKY",Qt::CaseInsensitive)==0;
                const auto m=sky ? WalkLightmap{0,0,0,0,1,1,{}} : lightmapLayout(face,axisOf(face));
                if (x+m.width>width) { x=0; y+=row; row=0; }
                if (y+m.height>maxHeight) return false;
                tiles.push_back({m.u0,m.v0,m.us,m.vs,x,y});
                x+=m.width;
                row=std::max(row,m.height);
            }
        }
        if (tiles.empty()) return false;
        // All tiles are placed. Reject before allocating pixels or tracing any rays.
        if (qsizetype(width)*(y+row)>maxTexels) {
            tiles.clear();
            return false;
        }
        atlas.width=width;
        atlas.height=y+row;
        // The upload includes padding after the last tile in each row.
        // Initialize it as well so no stale heap contents reach the GPU.
        atlas.colors.fill(QVector3D{},width*atlas.height);
    }
    std::vector<SurfaceRequest> requests;
    requests.reserve(4096);
    size_t next=job ? job->next : 0;
    auto flush = [&] {
        if (requests.empty()) return true;
        // Static tiles only need the atlas. Dynamic layers may reuse the
        // existing surface budget on the next change of light intensity.
        sampleSurfaces(requests,true,false);
        if (hardwareFailed()) return false;
        for (const auto& request : requests) {
            const auto& m=request.result;
            const auto& tile=tiles[next++];
            if (!request.brush) {
                atlas.colors[tile.y*width+tile.x]={.18f,.18f,.18f};
                continue;
            }
            if (m.colors.isEmpty() || m.colors.size()!=m.width*m.height ||
                tile.x+m.width>width || tile.y+m.height>atlas.height) return false;
            for (int j=0;j<m.height;++j)
                std::copy_n(m.colors.constData()+j*m.width,m.width,
                            atlas.colors.data()+(tile.y+j)*width+tile.x);
        }
        requests.clear();
        return true;
    };
    // Pause only after collecting all outstanding queries. Keep a face
    // indivisible and cap batches by approximate sample/light pairs.
    const auto limit=hardware ? 420000u : 10000000u;
    size_t work=0;
    for (auto i=job ? job->brush : 0; i<scene.brushes.size(); ++i) {
        const auto& brush=scene.brushes[i];
        for (int index=job && i==job->brush ? job->face : 0; index<brush.faces.size(); ++index) {
            const auto& face=brush.faces[index];
            if (face.vertices.size()<3) continue;
            const bool sky=tiles[next+requests.size()].us==0;
            const int axis=axisOf(face);
            requests.push_back({sky ? nullptr : &brush,index,axis,{}});
            if (job && !sky) {
                const auto m=lightmapLayout(face,axis);
                work+=size_t(m.width)*m.height*sources.size();
            }
            if (requests.size()<4096 && work<limit) continue;
            if (!flush()) return false;
            work=0;
            if (job && elapsed.nsecsElapsed()>=3000000) {
                job->brush=i;
                job->face=index+1;
                job->next=next;
                return true;
            }
        }
    }
    if (!flush()) return false;
    if (job) {
        job->next=next;
        job->brush=scene.brushes.size();
    }
    return true;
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
    // Keep document order, including additions to the same colour channel.
    // Reject whole runs of distant sources before touching individual lights.
    struct Run {
        QVector3D low, high;
        int begin, end;
        bool downward{};
        float clearBelow{};
    };
    std::vector<Run> runs;
    const bool group = shadowMode!=Shadows::Software && nearby.size()>=32;
    const int stride = group ? 8 : int(nearby.size());
    const auto* ids = nearby.constData();
    for (int i=0; i<nearby.size(); i+=stride) {
        const auto p = sources[ids[i]].origin;
        auto& run = runs.emplace_back(Run{p,p,i,std::min(i+stride,int(nearby.size()))});
        if (group) {
            run.downward = true;
            for (int j=i; j<run.end; ++j) {
                const auto& source = sources[ids[j]];
                const auto q = source.origin;
                run.downward &= source.direction==QVector3D(0,0,-1) && q.z()==p.z();
                for (int k=0; k<3; ++k) {
                    run.low[k] = std::min(run.low[k],q[k]);
                    run.high[k] = std::max(run.high[k],q[k]);
                }
            }
            // A floor can see the lights in its own storey without being
            // able to see the lights one storey up. Keep crossing walls.
            run.clearBelow = p.z();
            if (run.downward && !bands.isEmpty()) {
                const float guard = .02f+1.e-5f*std::abs(p.z());
                float floor = -std::numeric_limits<float>::infinity();
                for (const auto& band : bands)
                    if (band.low.z()<=p.z()+guard) floor = std::max(floor,band.high.z()+guard);
                run.clearBelow = floor;
            }
        }
    }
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
            const bool clear = panelGap.axis>=0 && origin[panelGap.axis]>panelGap.low &&
                               origin[panelGap.axis]<panelGap.high;
            for (const auto& run : runs) {
                if (run.downward && (origin.z()>=run.low.z() || outward==QVector3D(0,0,-1))) continue;
                if (group) {
                    const auto a = run.low-origin, b = run.high-origin;
                    if (a.x()>reach+1 || b.x()<-reach-1 || a.y()>reach+1 || b.y()<-reach-1 ||
                        a.z()>reach+1 || b.z()<-reach-1) continue;
                    const auto behind = [](float lo, float hi, float n) {
                        return n>0 ? hi<=0 : n<0 ? lo>=0 : true;
                    };
                    if (behind(a.z(),b.z(),outward.z()) && behind(a.x(),b.x(),outward.x()) &&
                        behind(a.y(),b.y(),outward.y())) continue;
                }
                const bool open = clear || (run.downward && origin.z()>run.clearBelow);
                const bool parallel = run.downward && outward==QVector3D(0,0,1);
                for (int j=run.begin; j<run.end; ++j) {
                    const auto& panel = sources[ids[j]];
                    const auto delta = panel.origin-origin;
                    const float squared = delta.lengthSquared();
                    if (squared > reach*reach+1.f) continue;
                    // For parallel surfaces the two cosine factors give
                    // height²/distance². Leave slack at the normal cutoff.
                    if (parallel && squared*squared*squared*(.99f*minLightWeight) >
                        delta.z()*delta.z()*attenuationScale*panel.area) continue;
                    ShadowRay ray;
                    const auto gain = contribution(panel, origin, outward, ray);
                    int blocker = -1;
                    if (gain.isNull() || ray.distance > reach ||
                        (!open && firstHit(ray.origin, ray.direction, ray.distance,nullptr,&blocker))) continue;
                    add(panel.channel, pixel, gain * throughput / float(pathsPerSample));
                }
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

// A speculative batch owns its geometry and light state. No editor or view
// pointer can outlive a frame, even if F5 is closed while the job is running.
WalkLighting::WalkLighting(const WalkLighting& view, Background)
    : background(true), shadowMode(Shadows::Software), sources(view.sources), occluders(view.occluders),
      bounds(view.bounds), occluderOrder(view.occluderOrder), bands(view.bands),
      channels(view.channels), emission(view.emission) {}

// Drain coordinators before the sampling pool they use at shutdown.
struct LightingPools {
    QThreadPool sampling, coordinator;
};
static LightingPools& lightingPools() {
    static LightingPools pools;
    return pools;
}

void WalkLighting::preparePreviewEdges(std::span<const SurfaceRequest> visible, const BrushScene& scene,
                                       const EditorCamera& camera) {
    if (panelGap.axis<0 || bounceCount<2 || background) return;
    if (previewTask.isValid() && previewTask.isFinished()) {
        auto worker = previewTask.result();
        previewTask = {};
        for (const auto& key : worker->cache.keys()) {
            if (cache.contains(key)) continue;
            std::unique_ptr<Surface> tile(worker->cache.take(key));
            const auto cost = tile->costBytes();
            if (cache.totalCost()+cost > cache.maxCost()) continue;
            tile->generation = 0; // Reapply any changes to colour or intensity.
            cache.insert(key,tile.release(),cost);
        }
    }
    // One bounded pass while opening. Thin faces between pixel centres and
    // faces near the frustum edges can all become visible in one small turn.
    if (previewStarted || visible.empty() || QThread::idealThreadCount()<4) return;
    previewStarted = true;
    QSet<QPair<QPair<int,int>,int>> requested;
    requested.reserve(visible.size());
    for (const auto& r : visible)
        if (r.brush) requested.insert({{r.brush->entity,r.brush->index},r.faceIndex});
    const int axis = panelGap.axis;
    const auto forward = camera.forward(), right = camera.right();
    std::vector<std::pair<SceneBrush,int>> batch;
    int pixels = 0;
    for (const auto& brush : std::span(scene.brushes.constData(),std::min<qsizetype>(scene.brushes.size(),8192))) {
        if (pixels>=6144 || batch.size()>=512) break;
        const auto delta = (brush.low+brush.high)*.5f-camera.eye;
        const float z = dot(delta,forward);
        if (z<=0 || (camera.farClip>0 && z>camera.farClip) ||
            std::abs(dot(delta,right))*camera.focalRatio > .56f*z) continue;
        for (int i=0; i<brush.faces.size(); ++i) {
            const auto& face = brush.faces[i];
            const auto key = qMakePair(qMakePair(brush.entity,brush.index),i);
            if (face.vertices.size()<3 || std::abs(face.inward[axis])<.99f ||
                dot(face.inward,camera.eye)>face.distance || requested.contains(key) || cache.contains(key)) continue;
            const auto layout = lightmapLayout(face,axis);
            if (layout.width*layout.height>128) continue;
            batch.emplace_back(brush,i);
            pixels += layout.width*layout.height;
            break;
        }
    }
    if (pixels<128) return;
    auto worker = std::shared_ptr<WalkLighting>(new WalkLighting(*this, Background{}));
    worker->shadowMode = shadowMode;
    worker->panels = panels;
    worker->panelGap = panelGap;
    worker->reflectance = reflectance;
    worker->emissionChannels = emissionChannels;
    worker->bounceCount = bounceCount;
    worker->cache.setMaxCost(4*1024*1024);
    previewTask = QtConcurrent::run(&lightingPools().coordinator,[worker, axis, batch=std::move(batch)] {
        std::vector<SurfaceRequest> requests;
        for (const auto& [brush,i] : batch) requests.push_back({&brush,i,axis,{}});
        worker->sampleSurfaces(requests);
        return worker;
    });
}

const WalkLightmap* WalkLighting::takePrepared(FaceKey& key) {
    // Store keys only. An evicted tile must not stay alive in the upload queue.
    while (!prepared.empty()) {
        key = prepared.front();
        prepared.pop_front();
        if (auto* tile = cache.object({{key[0],key[1]},key[2]})) return &resolve(*tile);
    }
    return nullptr;
}

void WalkLighting::prepareAhead(std::span<const SurfaceRequest> candidates, const BrushScene& scene,
                                const EditorCamera& camera) {
    if (!tick || staticEntities.isEmpty() || sources.isEmpty() || sources.size()>128) return;
    const auto limit = cache.maxCost()/2;
    // Partition by brush so no two jobs compete for the same surface.
    // Use serial sampling in each job, leaving the foreground pool free.
    const int lanes = QThread::idealThreadCount() >= 6 ? 2 : 1;
    for (int lane=0; lane<lanes; ++lane) {
        auto& task = ahead[lane];
        if (task.isValid()) {
            if (!task.isFinished()) continue;
            auto worker = task.result();
            task = {};
            for (const auto& key : worker->cache.keys()) {
                if (cache.contains(key)) continue;
                std::unique_ptr<Surface> tile(worker->cache.take(key));
                // Reapply current flicker and switch state on first use.
                tile->generation = 0;
                const auto cost = tile->costBytes();
                if (cache.totalCost()+cost > limit || !cache.insert(key,tile.release(),cost)) continue;
                // Two CPU jobs can finish far more than one frame can upload.
                // Retain just the keys until the GPU catches up.
                if (prepared.size()<8192)
                    prepared.push_back({key.first.first,key.first.second,key.second});
            }
        }
        if (cache.totalCost() >= limit) continue;
        struct Candidate { SceneBrush brush; int face, axis; };
        std::vector<Candidate> batch;
        int pixels = 0;
        auto eligible = [&](const SceneBrush& brush) {
            return (brush.index ^ brush.entity)%lanes == lane &&
                   staticEntities.contains(brush.entity) && !brush.hasAnimatedOpacity();
        };
        auto queue = [&](const SceneBrush& brush, int face, int axis) {
            if (knownAmbient(brush,face,axis)) return;
            if (cache.contains(qMakePair(qMakePair(brush.entity,brush.index),face))) return;
            const auto layout = lightmapLayout(brush.faces[face],axis);
            batch.push_back({brush,face,axis});
            pixels += layout.width*layout.height;
        };
        auto full = [&] { return batch.size()>=96 || pixels>=4096; };
        for (const auto& r : candidates) {
            if (r.brush && eligible(*r.brush)) queue(*r.brush,r.faceIndex,r.axis);
            if (full()) break;
        }
        // Only use spare capacity after the current view. A turn can expose
        // distant groups beyond a side edge in just a few frames. Bound the
        // scan and visit each brush at most once per lane per walk.
        if (batch.empty()) {
            auto& next = nextBrush[lane];
            const auto end = std::min(next+128,scene.brushes.size());
            const auto forward = camera.forward();
            while (next<end && !full()) {
                const auto& brush = scene.brushes.at(next++);
                if (!eligible(brush)) continue;
                const auto delta = (brush.low+brush.high)*.5f-camera.eye;
                if (QVector3D::dotProduct(delta,forward)<0 ||
                    (camera.farClip>0 && delta.lengthSquared()>camera.farClip*camera.farClip)) continue;
                for (int i=0; i<brush.faces.size() && !full(); ++i) {
                    const auto& face = brush.faces[i];
                    if (face.vertices.size()<3 || QVector3D::dotProduct(face.inward,camera.eye)>face.distance+.01f ||
                        face.texture.compare("SKY",Qt::CaseInsensitive)==0) continue;
                    int axis = 0;
                    for (int k=1; k<3; ++k)
                        if (std::abs(face.inward[k])>std::abs(face.inward[axis])) axis = k;
                    queue(brush,i,axis);
                }
            }
        }
        if (batch.empty()) continue;
        auto worker = std::shared_ptr<WalkLighting>(new WalkLighting(*this, Background{}));
        task = QtConcurrent::run([worker, batch=std::move(batch)] {
            std::vector<SurfaceRequest> requests;
            for (const auto& b : batch) requests.push_back({&b.brush,b.face,b.axis,{}});
            worker->sampleSurfaces(requests);
            return worker;
        });
    }
}

// At a fixed fraction of the distance to a local light the whole sample
// box shrinks towards the light. A common interval strictly inside a single
// convex brush proves that every remaining ray is blocked. Require the
// entire box to start outside a plane, just like firstHit's entry test.
static bool blocksTile(const SceneBrush& brush, QVector3D center, QVector3D half, QVector3D light) {
    const float guard = .01f + 1.e-5f*(center.length()+half.length()+light.length());
    if (!std::isfinite(guard)) return false;
    float enter = 0, leave = 1;
    bool outside = false;
    for (const auto& face : brush.faces) {
        const auto n = face.inward;
        const float radius = std::abs(n.x())*half.x()+std::abs(n.y())*half.y()+std::abs(n.z())*half.z();
        const float side = dot(n,center)-face.distance;
        outside |= side+radius < -guard;
        const float a = side-radius-guard;
        const float b = dot(n,light)-face.distance-guard;
        if (a<=0) {
            if (b<=0) return false;
            enter = std::max(enter,a/(a-b));
        } else if (b<=0) leave = std::min(leave,a/(a-b));
        if (enter>=leave) return false;
    }
    return outside;
}

void WalkLighting::sampleSurfaces(std::span<SurfaceRequest> requests, bool shareAmbient, bool retain) {
    if (hardwareFailed()) {
        for (auto& request : requests) request.result = {};
        return;
    }
    struct PendingTile {
        SurfaceRequest* request;
        std::unique_ptr<Surface> tile;
        QHash<int, int> layerFor;
        QList<QVector3D> positions;
        float maxPlane = -std::numeric_limits<float>::infinity();
        QVector3D center, half;
        bool unobstructed{};
        void add(int channel, qsizetype pixel, QVector3D gain) {
            if (tile->layers.isEmpty()) tile->layers.append({0,tile->map.colors});
            if (channel==0) {
                tile->layers[0].samples[pixel] += gain;
                return;
            }
            auto layer = layerFor.constFind(channel);
            if (layer == layerFor.cend()) {
                layer = layerFor.insert(channel, int(tile->layers.size()));
                tile->layers.append({channel, QVector<QVector3D>(tile->map.colors.size())});
            }
            tile->layers[layer.value()].samples[pixel] += gain;
        }
    };
    struct Sample { int tile, pixel; QVector3D gain; int channel; bool sunlight; };
    std::vector<PendingTile> pending;
    // Equal-size dark faces start from one immutable array. The first
    // nonzero contribution detaches only the affected layer.
    QHash<int, QVector<QVector3D>> ambient;
    const bool compact = shareAmbient && !staticEntities.isEmpty() &&
        emission.isEmpty() && emissionChannels.isEmpty() && panels.isEmpty();
    auto ambientSamples = [&](int pixels) -> const QVector<QVector3D>& {
        auto& base = ambient[pixels];
        if (base.isEmpty()) base.fill({.18f,.18f,.18f},pixels);
        return base;
    };
    std::vector<ShadowRay> rays;
    std::vector<Sample> samples;
    size_t pendingPixels = 0;
    auto visibleInSoftware = [&](const ShadowRay& ray, bool sunlight, int& blocker, int alternate=-1) {
        const auto* hit = firstHit(ray.origin, ray.direction, ray.distance, nullptr, sunlight ? nullptr : &blocker,alternate);
        return sunlight ? hit && hit->texture.compare("SKY", Qt::CaseInsensitive) == 0 : !hit;
    };
    auto accumulate = [&](std::vector<ShadowRay>& batch, std::vector<Sample>& targets, bool traced) {
        int blocker = -1;
        const bool discard = !traced && shadowMode == Shadows::HardwareOnly;
        for (size_t i = 0; !discard && i < batch.size(); ++i) {
            const auto& sample = targets[i];
            const bool visible = traced
                ? (sample.sunlight ? hardware->sky(batch[i].hit) : batch[i].hit < 0)
                : visibleInSoftware(batch[i], sample.sunlight, blocker);
            if (visible) pending[sample.tile].add(sample.channel, sample.pixel, sample.gain);
        }
        batch.clear();
        targets.clear();
    };
    // Submit the next independent slot before consuming the previous one.
    // No worker may retain references into these temporary CPU vectors.
    std::vector<ShadowRay> activeRays;
    std::vector<Sample> activeSamples;
    auto trace = [&](bool last) {
        if (!rays.empty() && hardware && !hardware->enqueue(rays)) hardware.reset();
        auto finish = [&](auto& batch, auto& targets) {
            if (hardware && !hardware->collect(batch)) hardware.reset();
            accumulate(batch,targets,bool(hardware));
        };
        if (!activeRays.empty()) finish(activeRays,activeSamples);
        if (rays.empty()) return;
        if (!last && hardware) {
            rays.swap(activeRays);
            samples.swap(activeSamples);
        } else finish(rays,samples);
    };
    struct Hit { int channel, pixel; QVector3D gain; };
    struct RayBatch {
        std::vector<ShadowRay> rays;
        std::vector<Sample> samples;
    };
    std::mutex deviceLock;
    bool deviceFailed = false;
    auto submit = [&](RayBatch& batch) {
        if (batch.rays.empty()) return;
        bool traced;
        {
            std::lock_guard lock(deviceLock);
            traced = !deviceFailed && hardware->trace(batch.rays);
            if (!traced) deviceFailed = true;
        }
        accumulate(batch.rays,batch.samples,traced);
    };
    struct Work {
        PendingTile* tile;
        std::span<const Source> lights;
        std::vector<Hit> hits;
        RayBatch* batch{};
    };
    // These indices (plus one, zero means unknown) refer only to immutable
    // geometry within this call. No light contribution or hit is shared.
    using Blockers = std::array<std::atomic<int>,8>;
    std::array<Blockers,128> localHints{};
    const bool walkShadows = !staticEntities.isEmpty() && !bounds.isEmpty() &&
                             !sources.isEmpty() && sources.size()<=2048;
    // Keep small walks allocation-free. Bound scratch space for dense walks
    // and keep each source's octants independent across worker threads.
    const auto count = walkShadows ? size_t(sources.size()) : 0;
    std::vector<Blockers> denseHints(count>localHints.size() ? count : 0);
    auto* hints = denseHints.empty() ? localHints.data() : denseHints.data();
    constexpr int splitThreshold = 192;
    size_t splitPixels = 0;
    // The round-off guard depends only on the source. A preview can
    // evaluate the same lamp against thousands of independent face tiles.
    std::vector<float> guards;
    if ((shadowMode==Shadows::DirectLight && requests.size()>=64) || (!retain && hardware)) {
        guards.reserve(sources.size());
        for (const auto& source : std::as_const(sources))
            guards.push_back(1.e-5f*source.origin.length());
    }
    auto illuminate = [&](Work& work) {
        auto& item = *work.tile;
        const auto& positions = std::as_const(item.positions);
#if defined(_M_X64)
        // Keep one-off requests and non-point sources on the scalar path.
        std::vector<PointTexels> blocks;
        const bool walkPoints=walkShadows && shadowMode==Shadows::Software && sources.size()>128;
        if ((walkPoints || (!retain && (shadowMode==Shadows::DirectLight ||
                            (hardware && shadowMode==Shadows::HardwareOnly)))) &&
            work.lights.size()>=32 && work.lights.size()==size_t(sources.size()) &&
            !work.batch && !item.unobstructed && panels.isEmpty()) {
            blocks.reserve(positions.size()/4);
            for (qsizetype i=0;i+4<=positions.size();i+=4)
                blocks.emplace_back(positions.constData()+i);
        }
#endif
        for (const auto& source : work.lights) {
            int blocker = -1;
            const bool sunlight = source.kind == Kind::Sun;
            // All samples are on the same side of this light. Bound the
            // actual sample positions, leaving borderline cases to contribution.
            if (!sunlight) {
                const float guard = guards.empty() ? 1.e-5f*source.origin.length()
                                                   : guards[&source-sources.constData()];
                const float height = item.maxPlane + guard - dot(source.origin,item.tile->normal);
                if (height < 0) continue;
                // The cosine is at most height / distance. Even the closest
                // point in the sample box must reach contribution's cutoff.
                // Leave 1% slack for rounding. For panels both cosines are
                // bounded by one, but the area factor can be greater than one.
                if ((walkShadows || shadowMode != Shadows::Software) && (shadowMode==Shadows::DirectLight ||
                    source.kind == Kind::Panel || positions.size() >= 12)) {
                    const auto delta = source.origin-item.center;
                    float squared = 0;
                    for (int k=0; k<3; ++k) {
                        const float gap = std::max(0.f,std::abs(delta[k])-item.half[k]);
                        squared += gap*gap;
                    }
                    const float cutoff = .99f*minLightWeight*(1.f+squared/attenuationScale);
                    if (source.kind == Kind::Panel) {
                        if (source.area < cutoff*(squared+64.f)) continue;
                    } else if (height < cutoff*std::sqrt(squared)) continue;
                }
            }
            qsizetype firstPixel=0;
#if defined(_M_X64)
            if (!walkPoints && !blocks.empty() && source.kind==Kind::Point && !source.channel) {
                if (source.rgb.isNull()) continue;
                const auto normal=-item.tile->normal;
                QVector3D* colors=nullptr;
                auto evaluate=[&]<bool shadows>() {
                    for (const auto& block : blocks) {
                        PointTexels::Result result;
                        auto mask=block.evaluate<shadows>(source.origin,normal,result);
                        for (;mask;mask&=mask-1) {
                            const int lane=std::countr_zero(unsigned(mask));
                            const int pixel=int(firstPixel)+lane;
                            const auto gain=source.rgb*result.weight[lane];
                            if (gain.isNull()) continue;
                            if constexpr (shadows) {
                                rays.push_back({positions[pixel],result.distance[lane],
                                                {result.dx[lane],result.dy[lane],result.dz[lane]},ShadowRay::anyBlocker});
                                samples.push_back({int(&item-pending.data()),pixel,gain,0,false});
                                if (rays.size()==VulkanShadows::batchCapacity) trace(false);
                            } else {
                                if (!colors) {
                                    if (item.tile->layers.isEmpty()) item.tile->layers.append({0,item.tile->map.colors});
                                    colors=item.tile->layers[0].samples.data();
                                }
                                colors[pixel]+=gain;
                            }
                        }
                        firstPixel+=4;
                    }
                };
                if (hardware) evaluate.template operator()<true>();
                else if (shadowMode==Shadows::DirectLight) evaluate.template operator()<false>();
                if (firstPixel==positions.size()) continue;
            }
#endif
            // A steady point light with no shadow query needs neither ray
            // storage nor per-sample channel lookup. Preserve the scalar
            // normalization, cutoff and accumulation order of contribution().
            if (shadowMode==Shadows::DirectLight && source.kind==Kind::Point && !source.channel &&
                work.lights.size()==size_t(sources.size()) && !work.batch && !hardware) {
                if (source.rgb.isNull()) continue;
                const auto normal = -item.tile->normal;
                QVector3D* samples = nullptr;
                for (qsizetype pixel=firstPixel;pixel<positions.size();++pixel) {
                    const auto delta = source.origin-positions[pixel];
                    float weight = dot(normal,delta.normalized());
                    if (weight<=0) continue;
                    weight *= 1.f/(1.f+delta.lengthSquared()/attenuationScale);
                    if (weight<minLightWeight) continue;
                    const auto gain = source.rgb*weight;
                    if (gain.isNull()) continue;
                    if (!samples) {
                        if (item.tile->layers.isEmpty()) item.tile->layers.append({0,item.tile->map.colors});
                        samples = item.tile->layers[0].samples.data();
                    }
                    samples[pixel] += gain;
                }
                continue;
            }
            std::atomic<int>* hint = nullptr;
            if (walkShadows && !sunlight && positions.size()>=12) {
                const auto delta = item.center-source.origin;
                // Opposite sides of a light usually hit different walls.
                const int octant = (delta.x()>0) + 2*(delta.y()>0) + 4*(delta.z()>0);
                hint = &hints[&source-sources.constData()][octant];
                blocker = hint->load(std::memory_order_relaxed)-1;
                if (blocker>=0 && blocksTile(occluders.at(blocker),item.center,item.half,source.origin)) continue;
            }
            std::array<int,maxTileSide> columns;
            const int width = item.tile->map.width;
            if (hint) std::fill_n(columns.data(),width,-1);
#if defined(_M_X64)
            if (walkPoints && !blocks.empty() && source.kind==Kind::Point && !source.channel) {
                if (source.rgb.isNull()) continue;
                bool covered=false;
                for (const auto& block : blocks) {
                    PointTexels::Result result;
                    auto mask=block.evaluate<true>(source.origin,-item.tile->normal,result);
                    for (;mask;mask&=mask-1) {
                        const int lane=std::countr_zero(unsigned(mask));
                        const auto pixel=firstPixel+lane;
                        const int x=int(pixel%width);
                        const auto gain=source.rgb*result.weight[lane];
                        if (gain.isNull()) continue;
                        const ShadowRay ray{positions[pixel],result.distance[lane],
                                            {result.dx[lane],result.dy[lane],result.dz[lane]}};
                        if (visibleInSoftware(ray,false,blocker,hint ? columns[x] : -1))
                            item.add(0,pixel,gain);
                        else if (hint) {
                            columns[x]=blocker;
                            if (!pixel && blocker>=0 && blocksTile(occluders.at(blocker),item.center,item.half,source.origin)) {
                                hint->store(blocker+1,std::memory_order_relaxed);
                                covered=true;
                                break;
                            }
                        }
                    }
                    if (covered) break;
                    firstPixel+=4;
                }
                if (covered || firstPixel==positions.size()) continue;
            }
#endif
            int column = int(firstPixel%width);
            for (qsizetype pixel = firstPixel; pixel < positions.size(); ++pixel) {
                if (column==width) column = 0;
                const int x = column++;
                ShadowRay ray;
                const auto gain = contribution(source, positions[pixel], -item.tile->normal, ray);
                if (gain.isNull()) continue;
                if (hardware && !sunlight) ray.hit=ShadowRay::anyBlocker;
                if (item.unobstructed) {
                    item.add(source.channel,pixel,gain);
                } else if (work.batch) {
                    work.batch->rays.push_back(ray);
                    work.batch->samples.push_back({int(&item-pending.data()),int(pixel),gain,source.channel,sunlight});
                    if (work.batch->rays.size()==VulkanShadows::batchCapacity) submit(*work.batch);
                } else if (hardware) {
                    rays.push_back(ray);
                    samples.push_back({int(&item - pending.data()), int(pixel), gain, source.channel, sunlight});
                    if (rays.size() == VulkanShadows::batchCapacity) trace(false);
                } else if (shadowMode == Shadows::HardwareOnly) {
                    // An empty scene has no blockers or sky. Never retry a failed query on the CPU.
                    if (occluders.isEmpty() && !sunlight) item.add(source.channel, pixel, gain);
                } else if ((shadowMode == Shadows::DirectLight && (panels.isEmpty() || source.kind != Kind::Panel)) ||
                           visibleInSoftware(ray, sunlight, blocker,hint ? columns[x] : -1)) {
                    if (work.lights.size() == size_t(sources.size())) item.add(source.channel, pixel, gain);
                    else work.hits.push_back({source.channel, int(pixel), gain});
                } else if (pixel==0 && positions.size()>=12 && blocker>=0 &&
                           blocksTile(occluders.at(blocker),item.center,item.half,source.origin)) {
                    if (hint) hint->store(blocker+1,std::memory_order_relaxed);
                    break;
                } else if (hint) columns[x] = blocker;
            }
        }
    };
    // In open spaces a single empty box can prove visibility for thousands
    // of local rays. Test the union of the lights and the actual sample points.
    // A sun, a possible intersection or a grazing boundary keeps normal tracing.
    auto clearVolume = [&](auto&& self, int index, QVector3D low, QVector3D high) -> bool {
        const auto& node = bounds.at(index);
        for (int k=0; k<3; ++k)
            if (node.high[k] < low[k] || node.low[k] > high[k]) return true;
        return node.left>=0 && self(self,node.left,low,high) && self(self,node.right,low,high);
    };
    std::vector<VulkanShadows::Point> lamps,points;
    std::vector<QVector3D> shaded;
    // Baking an immutable preview needs only the final RGB. Dynamic layers,
    // emissive panels and cached surfaces still need individual contributions.
    if (hardware && !retain && shadowMode==Shadows::HardwareOnly && sources.size()>=128 &&
        sources.size()<=1024 && panels.isEmpty() && emission.isEmpty() && emissionChannels.isEmpty() &&
        std::all_of(sources.cbegin(),sources.cend(),[](const Source& s) {
            return s.kind==Kind::Point && s.channel==0;
        })) {
        for (const auto& s : std::as_const(sources)) lamps.push_back({s.origin,0,s.rgb});
    }
    auto publish = [&] {
        if (pending.empty()) return;
        if (hardware && !lamps.empty()) {
            points.clear();
            points.reserve(pendingPixels);
            for (const auto& item : pending)
                for (auto p : item.positions) points.push_back({p,0,-item.tile->normal});
            shaded.resize(points.size());
            if (!hardware->shade(lamps,points,shaded)) {
                hardware.reset();
                return;
            }
            size_t cursor=0;
            for (auto& item : pending) {
                auto& map=item.tile->map;
                std::copy_n(shaded.data()+cursor,map.colors.size(),map.colors.data());
                map.ambientOnly=std::all_of(map.colors.cbegin(),map.colors.cend(),[](QVector3D v) {
                    return v==QVector3D(.18f,.18f,.18f);
                });
                if (map.ambientOnly) map.colors=ambientSamples(int(map.colors.size()));
                // Repeated previews on this immutable lighting snapshot may
                // reuse steady RGB tiles. Leave most of the cache for layers.
                item.request->result=map;
                cursor+=item.positions.size();
                if (!map.ambientOnly && cache.totalCost()<cache.maxCost()/4) {
                    auto& tile=*item.tile;
                    tile.layers.append({0,map.colors});
                    tile.generation=generation;
                    const auto cost=tile.costBytes();
                    if (cache.totalCost()+cost<=cache.maxCost()/4) {
                        const auto& brush=*item.request->brush;
                        cache.insert({{brush.entity,brush.index},item.request->faceIndex},
                                     item.tile.release(),cost);
                    }
                }
            }
            pending.clear();
            pendingPixels=splitPixels=0;
            return;
        }
        const std::span<const Source> lights(sources.constData(), sources.size());
        auto& pool = lightingPools().sampling;
        if (shadowMode != Shadows::Software && !panels.isEmpty() && !bounds.isEmpty() &&
            lights.size()>=32 && pendingPixels>=128) {
            auto low = lights.front().origin, high = low;
            bool local = true;
            for (const auto& light : lights) {
                if (light.kind==Kind::Sun) { local = false; break; }
                for (int k=0; k<3; ++k) {
                    low[k] = std::min(low[k],light.origin[k]);
                    high[k] = std::max(high[k],light.origin[k]);
                }
            }
            if (local) {
                for (auto& item : pending) {
                    QVector3D a, b;
                    for (int k=0; k<3; ++k) {
                        a[k] = std::min(low[k],item.center[k]-item.half[k]);
                        b[k] = std::max(high[k],item.center[k]+item.half[k]);
                    }
                    const float pad = .01f+1.e-5f*(a.length()+b.length());
                    const QVector3D guard(pad,pad,pad);
                    item.unobstructed = clearVolume(clearVolume,0,a-guard,b+guard);
                }
            }
        }
        // Speculative preview jobs have no GPU. Only keep tiles proven
        // to have the same direct visibility on either rendering path.
        const bool previewWorker = background && !panels.isEmpty();
        if (previewWorker)
            std::erase_if(pending,[](const auto& item) { return !item.unobstructed; });
        // Each bounce job owns a whole tile. Preserve path and emitter order
        // within a sample, then accumulate direct light as before.
        const bool indirect = bounceCount && !panels.isEmpty() && !bounds.isEmpty();
        auto bounce = [&](PendingTile& item) {
            sampleBounce(*item.request->brush, -item.tile->normal, item.positions,
                [&](int channel, qsizetype pixel, QVector3D gain) { item.add(channel,pixel,gain); });
        };
        size_t clearPixels = 0;
        if (hardware)
            for (const auto& tile : pending)
                if (tile.unobstructed) clearPixels += tile.positions.size();
        const bool pipeline = hardware && !panels.isEmpty() && pending.size()>=32 &&
                              pendingPixels-clearPixels>=512 && lights.size()>=32 && pool.maxThreadCount()>=4;
        if (indirect && !pipeline) {
            if (pending.size()>1 && pendingPixels>=128)
                QtConcurrent::blockingMap(&pool,pending,bounce);
            else
                for (auto& item : pending) bounce(item);
        }
        if (hardware && !pipeline) {
            const auto capacity = std::min(VulkanShadows::batchCapacity, pendingPixels*lights.size());
            samples.reserve(capacity);
            rays.reserve(capacity);
            if (pendingPixels*lights.size()>capacity) {
                activeSamples.reserve(capacity);
                activeRays.reserve(capacity);
            }
        }
        // Split large faces by light so a single newly visible wall can use
        // several cores. Bound temporary hit lists and preserve addition order.
        const bool directBatch = shadowMode == Shadows::DirectLight && pending.size() > 1 &&
                                 pendingPixels*lights.size() >= 16384;
        const bool parallel = !background && (directBatch ||
            (shadowMode == Shadows::Software && pendingPixels*lights.size() >= 1024));
        if (pipeline) {
            // A worker owns all contributions to its tiles. Only GPU access
            // is serialized. Keep the device alive until every job drains.
            std::vector<RayBatch> lanes(std::min(12,pool.maxThreadCount()));
            std::atomic<size_t> next{};
            QtConcurrent::blockingMap(&pool,lanes,[&](RayBatch& batch) {
                batch.rays.reserve(VulkanShadows::batchCapacity);
                batch.samples.reserve(VulkanShadows::batchCapacity);
                for (;;) {
                    const auto i = next.fetch_add(1,std::memory_order_relaxed);
                    if (i>=pending.size()) break;
                    if (indirect) bounce(pending[i]);
                    Work work{&pending[i],lights,{},&batch};
                    illuminate(work);
                }
                submit(batch);
            });
            if (deviceFailed) hardware.reset();
        } else if (previewWorker || clearPixels) {
            // Workers only write independent tiles. All GPU submissions stay serial.
            QtConcurrent::blockingMap(&pool,pending,[&](PendingTile& item) {
                if (!item.unobstructed) return;
                Work work{&item,lights,{}};
                illuminate(work);
            });
            for (auto& item : pending) {
                if (item.unobstructed) continue;
                Work work{&item,lights,{}};
                illuminate(work);
            }
        } else if (parallel) {
            // With many lights a single floor can dominate a whole frame.
            // Divide its samples, keeping every pixel's source order and
            // sample intensities intact. Do not generate a hit list per ray.
            struct Patch {
                PendingTile part;
                PendingTile* owner;
                int x,y;
            };
            const bool splitSteady = walkShadows && shadowMode==Shadows::Software &&
                lights.size()>128 && splitPixels &&
                std::none_of(lights.begin(),lights.end(),[](const Source& light) {return light.channel!=0;});
            std::vector<Patch> patches;
            std::vector<Work> jobs;
            for (auto& tile : pending) {
                if (splitSteady &&
                    tile.positions.size()>=splitThreshold && tile.tile->layers.size()<=1) {
                    const auto& m=tile.tile->map;
                    constexpr int side=6;
                    for (int y=0;y<m.height;y+=side) for (int x=0;x<m.width;x+=side) {
                        auto& patch=patches.emplace_back();
                        patch.owner=&tile;
                        patch.x=x;
                        patch.y=y;
                        auto& part=patch.part;
                        part.request=tile.request;
                        part.maxPlane=tile.maxPlane;
                        part.tile=std::make_unique<Surface>();
                        part.tile->normal=tile.tile->normal;
                        auto& small=part.tile->map;
                        small.width=std::min(side,m.width-x);
                        small.height=std::min(side,m.height-y);
                        auto lo=tile.positions.at(y*m.width+x), hi=lo;
                        for (int v=0;v<small.height;++v) for (int u=0;u<small.width;++u) {
                            const int index=(y+v)*m.width+x+u;
                            const auto point=tile.positions.at(index);
                            part.positions.append(point);
                            small.colors.append(m.colors.at(index));
                            for (int k=0;k<3;++k) {
                                lo[k]=std::min(lo[k],point[k]);
                                hi[k]=std::max(hi[k],point[k]);
                            }
                        }
                        part.center=(lo+hi)*.5f;
                        part.half=(hi-lo)*.5f;
                    }
                    continue;
                }
                const auto stride = !directBatch && lights.size() <= 128 &&
                                    (!walkShadows || tile.positions.size()>=splitThreshold)
                    ? std::max<size_t>(1, 1024 / tile.positions.size()) : lights.size();
                for (size_t i=0; i<lights.size(); i+=stride)
                    jobs.push_back({&tile, lights.subspan(i, std::min(stride, lights.size()-i)), {}});
            }
            // An occluded tile can finish almost immediately. Let idle
            // workers pick up the remaining jobs, then reduce in light order.
            for (auto& patch : patches) jobs.push_back({&patch.part,lights,{}});
            if (walkShadows && jobs.size()>=32) {
                std::array<int,12> lanes{};
                std::atomic<size_t> next{};
                QtConcurrent::blockingMap(&pool,lanes,[&](int) {
                    for (;;) {
                        const auto i=next.fetch_add(1,std::memory_order_relaxed);
                        if (i>=jobs.size()) break;
                        illuminate(jobs[i]);
                    }
                });
            } else QtConcurrent::blockingMap(&pool, jobs, illuminate);
            for (const auto& job : jobs)
                for (const auto& hit : job.hits) job.tile->add(hit.channel, hit.pixel, hit.gain);
            for (const auto& patch : patches) {
                auto& owner=*patch.owner;
                const auto& small=patch.part.tile->map;
                const int width=owner.tile->map.width;
                if (patch.part.tile->layers.isEmpty()) continue;
                if (owner.tile->layers.isEmpty()) owner.tile->layers.append({0,owner.tile->map.colors});
                const auto& patchColors=patch.part.tile->layers.constFirst().samples;
                auto* dst=owner.tile->layers[0].samples.data();
                for (int v=0;v<small.height;++v)
                    std::copy_n(patchColors.constData()+v*small.width,small.width,dst+(patch.y+v)*width+patch.x);
            }
        } else {
            for (auto& item : pending) {
                Work work{&item, lights, {}};
                illuminate(work);
            }
        }
        trace(true);
        for (auto& item : pending) {
            if (hardwareFailed()) break;
            auto& request = *item.request;
            const auto& brush = *request.brush;
            const auto key = qMakePair(qMakePair(brush.entity, brush.index), request.faceIndex);
            auto* tile = item.tile.get();
            // Contributions are recorded before switch and flicker gains.
            // Only a grid with no contribution at all can skip future rays.
            if (tile->layers.isEmpty()) {
                rememberAmbient(brush,request.faceIndex,request.axis);
                request.result = tile->map;
                request.result.ambientOnly = true;
                continue;
            }
            const auto cost = tile->costBytes();
            // Resolve before handing ownership to QCache, which deletes
            // oversized entries. Never evict a visible tile for an atlas.
            request.result = resolve(*tile);
            if (retain || (tile->layers.size()>1 && cache.totalCost()+cost<=cache.maxCost()/2))
                cache.insert(key,item.tile.release(),cost);
        }
        pending.clear();
        pendingPixels = 0;
        splitPixels = 0;
    };
    // A large walk can cycle through more unlit faces than the tile cache
    // holds. Only skip a tile when every local light is below contribution's
    // existing cutoff. Sunlight, emitters and indirect light use the full path.
    const bool localOnly = shareAmbient && emission.isEmpty() && emissionChannels.isEmpty() &&
        panels.isEmpty() && sources.size()<=8 &&
        std::all_of(sources.cbegin(),sources.cend(),[](const Source& s) {
            return s.kind==Kind::Point || s.kind==Kind::Spot;
        });
    for (auto& request : requests) {
        request.result = {};
        if (!request.brush || !hasSurfaceLighting() || hardwareFailed()) continue;
        if (compact && knownAmbient(*request.brush,request.faceIndex,request.axis)) {
            auto& map = request.result;
            map = lightmapLayout(request.brush->faces[request.faceIndex],request.axis);
            map.colors = ambientSamples(map.width*map.height);
            map.ambientOnly = true;
            continue;
        }
        if (auto* tile=cachedSurface(*request.brush,request.faceIndex); tile && tile->axis==request.axis) {
            request.result=resolve(*tile);
            continue;
        }
        const auto& face = request.brush->faces[request.faceIndex];
        const auto layout = lightmapLayout(face,request.axis);
        const int axis = request.axis, u = (axis + 1) % 3, v = (axis + 2) % 3;
        auto position = [&](int x,int y) {
            QVector3D p;
            p[u] = layout.u0 + x / layout.us;
            p[v] = layout.v0 + y / layout.vs;
            p[axis] = (face.distance - face.inward[u] * p[u] - face.inward[v] * p[v]) / face.inward[axis];
            return p - face.inward * .5f;
        };
        if (localOnly) {
            // Sample coordinates are affine in x,y. Bound the full sample
            // rectangle, including samples outside the polygon on sloped faces.
            auto low = position(0,0), high = low;
            for (const auto p : {position(layout.width-1,0),position(0,layout.height-1),
                                 position(layout.width-1,layout.height-1)}) {
                for (int k=0;k<3;++k) {
                    low[k] = std::min(low[k],p[k]);
                    high[k] = std::max(high[k],p[k]);
                }
            }
            const auto pad = .01f+1.e-5f*(low.length()+high.length());
            auto mayReach = [&](const Source& source) {
                float squared = 0;
                for (int k=0;k<3;++k) {
                    const float gap = std::max({0.f,low[k]-source.origin[k],source.origin[k]-high[k]});
                    squared += gap*gap;
                }
                const float height = face.distance-dot(source.origin,face.inward)+pad+1.e-5f*source.origin.length();
                const float cutoff = .99f*minLightWeight*(1.f+squared/attenuationScale);
                return !(height<cutoff*std::sqrt(squared));
            };
            if (std::none_of(sources.cbegin(),sources.cend(),mayReach)) {
                if (compact) rememberAmbient(*request.brush,request.faceIndex,axis);
                request.result = layout;
                request.result.colors = ambientSamples(layout.width*layout.height);
                request.result.ambientOnly = true;
                continue;
            }
        }
        auto& item = pending.emplace_back(PendingTile{&request, std::make_unique<Surface>(), {}, {}});
        auto& tile = *item.tile;
        tile.axis=request.axis;
        tile.vertices = face.vertices;
        tile.texture = face.texture;
        tile.distance = face.distance;
        tile.normal = face.inward;
        tile.map = layout;
        const int pixels = tile.map.width * tile.map.height;
        const auto& m = tile.map;
        const auto name = emission.isEmpty() && emissionChannels.isEmpty() ? QString{} : face.texture.toUpper();
        const int emitter = emissionChannels.value(name, 0);
        const auto emitted = emitter ? QVector3D{} : emission.value(name);
        if (emitted.isNull()) {
            tile.map.colors = ambientSamples(pixels);
            if (!compact || !staticEntities.contains(request.brush->entity))
                tile.layers.append({0,tile.map.colors});
        } else {
            tile.layers.append({0,QVector<QVector3D>(pixels,QVector3D(.18f,.18f,.18f)+emitted)});
            tile.map.colors = tile.layers.constFirst().samples;
        }
        if (emitter) {
            item.layerFor.insert(emitter, int(tile.layers.size()));
            tile.layers.append({emitter, QVector<QVector3D>(m.colors.size(), QVector3D(1, 1, 1))});
        }
        auto& positions = item.positions;
        positions.reserve(m.colors.size());
        for (int y = 0; y < m.height; ++y)
            for (int x = 0; x < m.width; ++x) positions.append(position(x,y));
        auto low = positions.constFirst(), high = low;
        for (const auto& p : std::as_const(positions)) {
            item.maxPlane = std::max(item.maxPlane,dot(p,face.inward)+1.e-5f*(1+p.length()));
            for (int k=0; k<3; ++k) {
                low[k] = std::min(low[k],p[k]);
                high[k] = std::max(high[k],p[k]);
            }
        }
        item.center = (low+high)*.5f;
        item.half = (high-low)*.5f;
        // Group more small F5 tiles on x64. Keep the original limit on
        // split tiles with temporary hit lists, GPU rays and 32-bit builds.
        pendingPixels += tile.map.colors.size();
        if (pixels>=splitThreshold) splitPixels += pixels;
        const size_t budget = walkShadows && sizeof(void*)==8 ? 32768 : VulkanShadows::batchCapacity;
        if (pendingPixels>=budget || splitPixels>=VulkanShadows::batchCapacity) publish();
    }
    publish();
}

const WalkLightmap* WalkLighting::cachedLightmap(const SceneBrush& brush, int index) {
    if (auto* tile = cachedSurface(brush, index)) return &resolve(*tile);
    return nullptr;
}

const WalkLightmap* WalkLighting::surface(const SceneBrush& brush, int index, int axis) {
    if (!hasSurfaceLighting()) return nullptr;
    if (const auto* map = cachedLightmap(brush, index)) return map;
    SurfaceRequest request{&brush, index, axis, {}};
    sampleSurfaces({&request, 1});
    auto* tile = cachedSurface(brush, index);
    return tile ? &tile->map : nullptr;
}

const WalkLightmap& WalkLighting::resolve(Surface& tile) {
    if (tile.generation != generation) {
        // Compare with this tile's last visit, even if it was off screen for
        // several changes. Keeping the sample array also avoids a GPU upload.
        if (tile.generation && std::none_of(tile.layers.cbegin(),tile.layers.cend(),
                [&](const Layer& layer) { return channels.at(layer.channel).changedAt > tile.generation; })) {
            tile.generation = generation;
            return tile.map;
        }
        if (tile.layers.size() == 1) {
            tile.map.colors = tile.layers.constFirst().samples;
        } else {
            tile.map.colors.fill({});
            auto* colors = tile.map.colors.data();
            for (const auto& layer : std::as_const(tile.layers)) {
                const auto& channel = channels.at(layer.channel);
                const auto gain = channel.tint * channel.gain;
                if (gain.isNull())
                    continue;
                for (int i = 0; i < layer.samples.size(); ++i)
                    colors[i] += layer.samples[i] * gain;
            }
        }
        tile.map.ambientOnly = std::all_of(tile.map.colors.cbegin(),tile.map.colors.cend(),
            [](QVector3D color) { return color == QVector3D(.18f,.18f,.18f); });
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
