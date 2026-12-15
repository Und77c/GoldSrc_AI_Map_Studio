#include "player_clearance.h"
#include "core/map_core/brush_mesh.h"
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
const QVector3D halfSize(16, 16, 36);
constexpr float tolerance = .001f;
struct Entity {
    QByteArrayView type, name, target, origin, landmark;
    int flags{};
};
Entity fields(const MapDocument& map, const MapEntity& entity) {
    Entity out;
    for (const auto& pair : entity.pairs) {
        const auto key = map.view(pair.key), value = map.view(pair.value);
        if (key == "classname")
            out.type = value;
        else if (key == "targetname")
            out.name = value;
        else if (key == "target")
            out.target = value;
        else if (key == "origin")
            out.origin = value;
        else if (key == "spawnflags")
            out.flags = value.toInt();
        else if (key == "landmark")
            out.landmark = value;
    }
    return out;
}
QString label(QByteArrayView text) {
    return text.isValidUtf8() ? QString::fromUtf8(text) : QString::fromLatin1(text);
}
bool coordinates(QByteArrayView text, QVector3D& point) {
    const auto parts = text.toByteArray().simplified().split(' ');
    if (parts.size() != 3)
        return false;
    for (int axis = 0; axis < 3; ++axis) {
        bool ok;
        point[axis] = parts[axis].toFloat(&ok);
        if (!ok || !std::isfinite(point[axis]) || std::abs(point[axis]) > 65535)
            return false;
    }
    return true;
}
bool staticSolid(const Entity& entity) {
    const auto type = entity.type;
    return type == "worldspawn" || type == "func_wall" || type == "func_detail" ||
           (type == "func_wall_toggle" && !(entity.flags & 1)) ||
           (type == "func_conveyor" && !(entity.flags & 2)) || type == "func_breakable";
}
bool nonBlocking(const MapDocument& map, const MapBrush& brush) {
    if (brush.faces.isEmpty())
        return false;
    return std::all_of(brush.faces.cbegin(), brush.faces.cend(), [&](const auto& face) {
        const auto name = map.view(face.texture);
        if (name.startsWith('!'))
            return true;
        for (auto tool : {"ORIGIN", "HINT", "SKIP", "MONSTERCLIP", "CONTENTWATER", "CONTENTSLIME",
                          "CONTENTLAVA", "CONTENTEMPTY"})
            if (name.compare(tool, Qt::CaseInsensitive) == 0)
                return true;
        return false;
    });
}

// Most rooms consist of axis-aligned blocks. Verify all six inward planes before
// taking the fast path, since the three MAP plane points need not be brush corners.
bool boxBounds(const MapBrush& brush, QVector3D& low, QVector3D& high) {
    if (brush.region != MapRegion::Known || brush.faces.size() != 6)
        return false;
    int mask = 0;
    for (const auto& face : brush.faces) {
        const auto& p = face.points;
        int i = 0;
        while (i < 3 && (p[0][i] != p[1][i] || p[0][i] != p[2][i]))
            ++i;
        if (i == 3 || std::abs(p[0][i]) > 65535)
            return false;
        const int j = (i + 1) % 3, k = (i + 2) % 3;
        const auto n = (p[1][j] - p[0][j]) * (p[2][k] - p[0][k]) - (p[1][k] - p[0][k]) * (p[2][j] - p[0][j]);
        if (!std::isfinite(n) || n == 0)
            return false;
        (n > 0 ? low : high)[i] = float(p[0][i]);
        mask |= 1 << (i + (n > 0 ? 0 : 3));
    }
    return mask == 63 && low.x() < high.x() && low.y() < high.y() && low.z() < high.z();
}

// Separating axes for an AABB and a convex brush: the three box axes (tested by
// the caller), brush face normals and every brush edge crossed with each box axis.
bool overlaps(const QList<BrushPolygon>& faces, QVector3D center) {
    auto radius = [](QVector3D n) {
        return QVector3D::dotProduct(halfSize, {std::abs(n.x()), std::abs(n.y()), std::abs(n.z())});
    };
    for (const auto& face : faces)
        if (QVector3D::dotProduct(center - face.vertices.front(), face.inward) + radius(face.inward) <=
            tolerance)
            return false;
    for (const auto& face : faces) {
        const auto& v = face.vertices;
        for (int i = 0; i < v.size(); ++i) {
            const auto edge = v[(i + 1) % v.size()] - v[i];
            for (int axis = 0; axis < 3; ++axis) {
                QVector3D unit;
                unit[axis] = 1;
                const auto n = QVector3D::crossProduct(edge, unit).normalized();
                if (n.isNull())
                    continue;
                const float r = radius(n) - tolerance;
                bool below = false, above = false;
                for (const auto& other : faces) {
                    for (auto vertex : other.vertices) {
                        const float d = QVector3D::dotProduct(vertex - center, n);
                        below |= d < r;
                        above |= d > -r;
                        if (below && above)
                            break;
                    }
                    if (below && above)
                        break;
                }
                if (!below || !above)
                    return false;
            }
        }
    }
    return true;
}
} // namespace

PlayerClearance checkPlayerClearance(const MapDocument& map) {
    return probePlayerClearance(map, {});
}

PlayerClearance probePlayerClearance(const MapDocument& map, const QList<QVector3D>& candidates) {
    PlayerClearance report;
    QList<Entity> entities;
    QHash<QByteArrayView, int> targets;
    QSet<QByteArrayView> referenced;
    for (const auto& entity : map.entities()) {
        const auto info = fields(map, entity);
        if (!info.name.isEmpty()) {
            auto match = targets.find(info.name);
            if (match == targets.end())
                targets.insert(info.name, int(entities.size()));
            else
                match.value() = -1;
        }
        if (info.type == "trigger_teleport" && !info.target.isEmpty())
            referenced.insert(info.target);
        entities << info;
    }
    QSet<int> checked;
    for (int i = 0; i < entities.size(); ++i) {
        const auto& info = entities[i];
        PlayerSite site;
        site.entity = i;
        if (info.type == "trigger_teleport") {
            if (info.flags & 2)
                continue; // No players
            site.teleport = true;
            site.target = label(info.target);
            const auto dest = targets.constFind(info.target);
            if (!info.landmark.isEmpty())
                site.state = ClearanceState::RelativeTarget;
            else if (dest == targets.cend())
                site.state = ClearanceState::MissingTarget;
            else if (*dest < 0)
                site.state = ClearanceState::DuplicateTarget;
            else {
                site.entity = *dest;
                if (checked.contains(site.entity))
                    continue;
                checked.insert(site.entity);
            }
        } else if (info.type == "info_teleport_destination" && !referenced.contains(info.name)) {
            site.teleport = true;
            site.target = label(info.name);
        } else if (info.type != "info_player_start" && info.type != "info_player_deathmatch")
            continue;
        site.classname = label(entities[site.entity].type);
        if (site.state == ClearanceState::Clear && !coordinates(entities[site.entity].origin, site.origin))
            site.state = ClearanceState::InvalidOrigin;
        report.sites.append(site);
    }
    // Probe hypothetical spawns in the same collision pass. Keep the public site list map-only.
    const auto actual = report.sites.size();
    if (map.region() == MapRegion::Known) {
        for (const auto& point : candidates) {
            if (!std::isfinite(point.lengthSquared()) || std::abs(point.x()) > 65535 ||
                std::abs(point.y()) > 65535 || std::abs(point.z()) > 65535) continue;
            PlayerSite probe;
            probe.origin = point;
            report.sites.append(probe);
        }
    }
    QList<int> order;
    for (int i = 0; i < report.sites.size(); ++i)
        if (report.sites[i].state == ClearanceState::Clear)
            order.append(i);
    if (order.isEmpty())
        return report;
    auto x = [&](int i) { return report.sites.at(i).origin.x(); };
    std::sort(order.begin(), order.end(), [&](int a, int b) { return x(a) < x(b); });
    for (int row = 0; row < entities.size(); ++row) {
        if (!staticSolid(entities[row]))
            continue;
        const auto& brushes = map.entities()[row].brushes;
        for (int b = 0; b < brushes.size(); ++b) {
            const auto& brush = brushes[b];
            if (nonBlocking(map, brush))
                continue;
            QVector3D low, high;
            QList<BrushPolygon> faces;
            if (!boxBounds(brush, low, high) && !meshBrushPlanes(brush, faces, low, high)) {
                ++report.skippedBrushes;
                continue;
            }
            const auto begin = std::lower_bound(order.cbegin(), order.cend(), low.x() - halfSize.x(),
                                                [&](int index, float bound) { return x(index) < bound; });
            for (auto it = begin; it != order.cend() && x(*it) < high.x() + halfSize.x(); ++it) {
                auto& site = report.sites[*it];
                if (site.state != ClearanceState::Clear)
                    continue;
                const auto center = site.standingCenter();
                bool separated = false;
                for (int axis = 0; axis < 3; ++axis)
                    separated |= center[axis] + halfSize[axis] - low[axis] <= tolerance ||
                                 high[axis] - (center[axis] - halfSize[axis]) <= tolerance;
                if (separated || (!faces.isEmpty() && !overlaps(faces, center)))
                    continue;
                site.state = ClearanceState::Blocked;
                site.blocker = row;
                site.brush = b;
                site.obstacle = label(entities[row].type);
            }
        }
    }
    if (!report.skippedBrushes) {
        for (auto i = actual; i < report.sites.size(); ++i)
            if (report.sites.at(i).state == ClearanceState::Clear) {
                report.suggestedSpawn = report.sites.at(i).origin;
                break;
            }
    }
    report.sites.resize(actual);
    return report;
}
} // namespace gams
