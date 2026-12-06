#include "viewport_diagnostics.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace gams::lab {
namespace {
Error invalid(QString message) { return {"viewport.diagnostics", std::move(message), {}}; }
// PRT and point files are whitespace-delimited ASCII. Parse incrementally.
class Tokens {
    QByteArrayView remaining;

  public:
    explicit Tokens(QByteArrayView bytes) : remaining(bytes) {}
    QByteArrayView next() {
        while (!remaining.empty() && uchar(remaining.front()) <= ' ')
            remaining.slice(1);
        qsizetype n = 0;
        if (!remaining.empty() && (remaining.front() == '(' || remaining.front() == ')'))
            n = 1;
        else
            while (n < remaining.size() && uchar(remaining[n]) > ' ' && remaining[n] != '(' &&
                   remaining[n] != ')')
                ++n;
        const auto token = remaining.first(n);
        remaining.slice(n);
        return token;
    }
    bool integer(int& value) {
        bool ok;
        value = next().toInt(&ok);
        return ok;
    }
    bool point(QVector3D& p, QByteArrayView first) {
        for (int i = 0; i < 3; ++i) {
            bool ok;
            p[i] = (i ? next() : first).toFloat(&ok);
            if (!ok || !std::isfinite(p[i]) || std::abs(p[i]) > 10000000)
                return false;
        }
        return true;
    }
};
} // namespace
Result<Overlay> parseOverlay(const QByteArray& bytes, bool portal) {
    if (bytes.size() > 32 * 1024 * 1024)
        return invalid("Diagnostic file exceeds 32 MiB");
    Tokens tokens(bytes);
    Overlay out;
    out.closed = portal;
    constexpr int maxPoints = 500000;
    if (!portal) {
        QList<QVector3D> path;
        int points = 0;
        for (auto token = tokens.next(); !token.empty(); token = tokens.next()) {
            QVector3D p;
            if (token == "-") {
                // Segment-form .lin records use x y z - x y z.
                if (path.size() != 1 || ++points > maxPoints || !tokens.point(p, tokens.next()))
                    return invalid("Invalid leak segment");
                path.append(p);
                out.paths.append(std::move(path));
                path.clear();
                continue;
            }
            if (++points > maxPoints || !tokens.point(p, token))
                return invalid("Invalid point file coordinate");
            path.append(p);
        }
        if (path.size() == 1 || (path.empty() && out.paths.empty()))
            return invalid("A leak path needs at least two points");
        if (!path.empty())
            out.paths.append(std::move(path));
        return out;
    }
    int leaves, count;
    const auto header = tokens.next();
    bool validLeaves = false;
    if (header == "PRT1")
        validLeaves = tokens.integer(leaves);
    else
        leaves = header.toInt(&validLeaves);
    if (!validLeaves || leaves < 1 || leaves > 262144 || !tokens.integer(count) || count < 0 || count > 100000)
        return invalid("Expected leaf count and portal count");
    out.regionCount = leaves;
    out.incidentPortals.resize(leaves);
    // Some GoldSrc tools prefix the polygons with one detail-leaf count per cluster.
    auto probe = tokens;
    if (header != "PRT1" && !probe.next().empty()) {
        probe.next();
        probe.next();
        if (probe.next() != "(") {
            for (int i = 0; i < leaves; ++i) {
                int detail;
                if (!tokens.integer(detail) || detail < 0)
                    return invalid("Invalid detail-leaf table");
            }
        }
    }
    int total = 0;
    for (int i = 0; i < count; ++i) {
        int n, a, b;
        if (!tokens.integer(n) || n < 3 || n > 4096 || (total += n) > maxPoints || !tokens.integer(a) ||
            !tokens.integer(b) || a < 0 || b < 0 || a >= leaves || b >= leaves)
            return invalid("Invalid PRT1 portal record");
        QList<QVector3D> path;
        for (int j = 0; j < n; ++j) {
            QVector3D p;
            if (tokens.next() != "(" || !tokens.point(p, tokens.next()) || tokens.next() != ")")
                return invalid("Invalid PRT1 polygon");
            path.append(p);
        }
        out.paths.append(std::move(path));
        out.portalRegions.append({a, b});
        out.incidentPortals[a].append(i);
        if (b != a) out.incidentPortals[b].append(i);
    }
    if (!tokens.next().empty())
        return invalid("Unexpected trailing PRT1 records");
    return out;
}
int Overlay::neighborAcross(int portal, int region) const {
    const auto [a, b] = portalRegions.at(portal);
    return region == a ? b : a;
}

std::optional<PortalPath> Overlay::shortestPortalPath(int start, int end) const {
    if (start < 0 || end < 0 || start >= incidentPortals.size() || end >= incidentPortals.size())
        return std::nullopt;
    if (start == end) return PortalPath{{start}, {}};

    // Breadth-first discovery visits each region once. Keep the actual portal
    // used to enter it, since two regions can share several different polygons.
    QList<int> incoming(regionCount, -1);
    QList<int> queue{start};
    incoming[start] = -2;
    for (qsizetype i = 0; i < queue.size() && incoming[end] == -1; ++i) {
        const int region = queue.at(i);
        for (int portal : incidentPortals.at(region)) {
            const int next = neighborAcross(portal, region);
            if (incoming[next] != -1) continue;
            incoming[next] = portal;
            queue.append(next);
        }
    }
    if (incoming[end] == -1) return std::nullopt;
    PortalPath path;
    for (int region = end; region != start; ) {
        const int portal = incoming[region];
        path.regions.prepend(region);
        path.portals.prepend(portal);
        region = neighborAcross(portal, region);
    }
    path.regions.prepend(start);
    return path;
}

QList<Candidate> pickStack(const BrushScene& scene, const EditorCamera& camera, QSize size, QPoint pixel) {
    QList<Candidate> result;
    if (size.isEmpty() || camera.focalRatio <= 0)
        return result;
    const float lens = size.width() * camera.focalRatio;
    const auto f = camera.forward(), r = camera.right(), up = QVector3D::crossProduct(r, f);
    const auto ray = f + r * ((pixel.x() + .5f - size.width() * .5f) / lens) +
                     up * ((size.height() * .5f - pixel.y() - .5f) / lens);
    for (const auto& brush : scene.brushes) {
        // Intersect the convex brush's inward half-spaces. Keep one boundary per object.
        float enter = -INFINITY, leave = INFINITY;
        int front = -1, back = -1;
        for (int i = 0; i < brush.faces.size(); ++i) {
            const auto& face = brush.faces[i];
            const float offset = face.distance - QVector3D::dotProduct(face.inward, camera.eye);
            const float speed = QVector3D::dotProduct(face.inward, ray);
            if (std::abs(speed) < 1e-7f) {
                if (offset > 0.001f) {
                    leave = -INFINITY;
                    break;
                }
            } else if (speed > 0 && offset / speed > enter) {
                enter = offset / speed;
                front = i;
            } else if (speed < 0 && offset / speed < leave) {
                leave = offset / speed;
                back = i;
            }
        }
        const bool inside = enter < 1;
        const float distance = inside ? leave : enter;
        const int face = inside ? back : front;
        if (enter <= leave && face >= 0 && distance >= 1 && (!camera.farClip || distance <= camera.farClip))
            result.append({{brush.entity, brush.index, face}, distance});
    }
    for (const auto& p : scene.points) {
        const auto delta = p.position - camera.eye;
        const float depth = QVector3D::dotProduct(delta, f);
        if (depth >= 1 && (!camera.farClip || depth <= camera.farClip) &&
            (delta - ray * depth).length() <= pointCubeHalfSize)
            result.append({{p.entity, -1, -1}, depth});
    }
    std::stable_sort(result.begin(), result.end(), [](auto a, auto b) { return a.distance < b.distance; });
    return result;
}
} // namespace gams::lab
