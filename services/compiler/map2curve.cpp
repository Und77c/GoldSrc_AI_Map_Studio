#include "map2curve.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/source.h"
#include <QCryptographicHash>
#include <QFile>
#include <cmath>
#include <numbers>

namespace gams {
namespace {
Error problem(const QString& text, const QString& file) { return {"build.map2curve", text, file}; }

const MapEntity* worldspawn(const MapDocument& doc) {
    const MapEntity* world = nullptr;
    for (const auto& entity : doc.entities()) {
        for (const auto& pair : entity.pairs) {
            if (doc.view(pair.key) != "classname" || doc.view(pair.value) != "worldspawn") continue;
            if (world) return nullptr;
            world = &entity;
        }
    }
    return world;
}

struct Profile {
    QList<BrushPolygon> faces;
    QVector3D low, high;
};

// Map2Curve's non-flat build_circlePi samples equal angles at constant radius.
// Translate the arc's first cross-section to the template's
// left cap and orient the starting tangent along +X. Both sides share samples.
struct Station {
    double sine, cosine;
    QVector3D bend(QVector3D point, double startX, double centerY) const {
        const double r = centerY - point.y();
        return {float(startX + r * sine), float(centerY - r * cosine), point.z()};
    }
    QVector3D rotate(QVector3D axis) const {
        return {float(cosine * axis.x() - sine * axis.y()), float(sine * axis.x() + cosine * axis.y()), axis.z()};
    }
};
// Specialize Gibshooter/Map2Curve header/frames.cpp, circle::build_circlePi
// (e33eee7), to the requested arc of its non-flat unit circle.
// Upstream starts at +Y and reverses the sampled ring. Select those indices
// directly, including half stations for the side texture orientations.
Station station(int halfStep, int segments, double angle, bool turnRight) {
    const double sign = turnRight ? -1. : 1.;
    if (halfStep == 0) return {0., 1.};
    const int steps = 2 * segments;
    // Keep the original sampling order at 90° for byte-identical archived builds.
    const double degrees = (steps - halfStep) * (angle / steps) + (90. - angle);
    if (degrees == 0.) return {sign, 0.};
    if (degrees == -90.) return {0., -1.};
    if (degrees == -180.) return {-sign, 0.};
    if (degrees == -270.) return {0., 1.};
    const double alpha = degrees * std::numbers::pi / 180.;
    return {sign * std::cos(alpha), std::sin(alpha)};
}
QByteArray number(double value) {
    // MAP compilers also read these as text. Avoid scientific notation and negative zero.
    return QByteArray::number(std::abs(value) < .0000005 ? 0. : value, 'f', 6);
}
QByteArray vectorText(QVector3D v) {
    return number(v.x()) + ' ' + number(v.y()) + ' ' + number(v.z());
}
bool valveMapping(const MapEntity& world, const MapDocument& doc, const MapFace& fallback) {
    for (const auto& pair : world.pairs)
        if (doc.view(pair.key) == "mapversion" && doc.view(pair.value) == "220") return true;
    if (!world.brushes.isEmpty() && !world.brushes.first().faces.isEmpty())
        return world.brushes.first().faces.first().projection == MapProjection::Valve220;
    return fallback.projection == MapProjection::Valve220;
}
QByteArray mapping(const MapFace& face, const BrushPolygon& polygon, const Station& orientation,
                   QVector3D sourceAnchor, QVector3D targetAnchor, bool valve) {
    auto scale = face.scale;
    for (auto& value : scale) if (value == 0.) value = 1.;
    if (!valve)
        return number(face.shift[0]) + ' ' + number(face.shift[1]) + ' ' + number(face.rotation) + ' ' +
               number(scale[0]) + ' ' + number(scale[1]);
    QByteArray result;
    const auto uv = textureVectors(face, polygon.inward);
    for (int i = 0; i < 2; ++i) {
        const QVector3D axis{float(uv[i][0]), float(uv[i][1]), float(uv[i][2])};
        const auto rotated = orientation.rotate(axis);
        const auto shift = face.shift[i] + QVector3D::dotProduct(axis, sourceAnchor) -
                           QVector3D::dotProduct(rotated, targetAnchor);
        result += "[ " + vectorText(rotated * float(scale[i])) + ' ' + number(shift) + " ] ";
    }
    return result + number(face.rotation) + ' ' + number(scale[0]) + ' ' + number(scale[1]);
}
}

Result<QJsonObject> prepareMap2Curve(const Map2CurveOptions& options, const QDir& build, const QDir& sourceDirectory,
                                     const QJsonObject& previous, bool archived, CompilerAdapter& adapter) {
    if (!options.valid()) return problem("请检查模板、内半径、转弯角度和分段数。每段角度须小于 180°。", options.templateFile);
    const auto archiveName = QStringLiteral("map2curve-template.map");
    const auto path = archived ? sourceDirectory.filePath(archiveName) : options.templateFile;
    const auto profileMap = MapDocument::read(path);
    if (!profileMap) return problem("无法读取弯道模板：" + profileMap.error().message, path);
    const auto& doc = profileMap.value();
    if ((!previous.isEmpty() || archived) && previous["template_sha256"] != doc.sha256())
        return problem("弯道模板已变化，请重新执行正常 CSG。", path);
    const auto* profileWorld = worldspawn(doc);
    if (doc.region() != MapRegion::Known || doc.entities().size() != 1 || !profileWorld || profileWorld->brushes.isEmpty())
        return problem("模板须只含一个 worldspawn 和其中的直笔刷。", path);
    const auto count = profileWorld->brushes.size() * options.segments;
    if (count > 8192) return problem("生成的弯道超过 8192 个笔刷，请减少分段或模板笔刷。", path);
    const auto staged = build.filePath("level.map");
    const auto target = MapDocument::read(staged);
    if (!target) return target.error();
    const auto* world = worldspawn(target.value());
    if (!world || world->region != MapRegion::Known)
        return problem("编译副本需要一个可解析的 worldspawn。", staged);

    QList<Profile> profiles;
    double startX = 0., endX = 0., innerY = 0.;
    for (const auto& brush : profileWorld->brushes) {
        if (adapter.isCancelled()) return Error{"process.cancel", "已取消弯道生成。", path};
        Profile profile;
        if (!meshBrushPlanes(brush, profile.faces, profile.low, profile.high))
            return problem("模板含有未闭合或退化的笔刷。", path);
        const double nearY = options.turnRight ? profile.low.y() : profile.high.y();
        if (profiles.isEmpty()) {
            startX = profile.low.x();
            endX = profile.high.x();
            innerY = nearY;
        }
        if (std::abs(profile.low.x() - startX) > .001 || std::abs(profile.high.x() - endX) > .001 ||
            endX - startX < .01)
            return problem("模板笔刷的左右端面须分别位于相同的 X 坐标。", path);
        int caps = 0;
        for (const auto& face : profile.faces) {
            if (std::hypot(face.inward.y(), face.inward.z()) < .000001) ++caps;
            else if (std::abs(face.inward.x()) > .000001)
                return problem("模板须沿 X 轴拉直，左右截面的形状应相同。", path);
        }
        if (caps != 2) return problem("模板笔刷需要两个垂直 X 轴的端面。", path);
        innerY = options.turnRight ? std::min(innerY, nearY) : std::max(innerY, nearY);
        profiles.append(std::move(profile));
    }
    // Place the centre beyond the inside edge so the starting cross-section stays in place.
    const double centerY = innerY + (options.turnRight ? -options.radius : options.radius);
    const bool valve = valveMapping(*world, target.value(), profileWorld->brushes.first().faces.first());
    const auto templateBytes = doc.originalBytes();
    auto bytes = target.value().originalBytes();
    QByteArray fragment("\n");
    for (int segment = 0; segment < options.segments; ++segment) {
        const auto left = station(2 * segment, options.segments, options.angle, options.turnRight);
        const auto right = station(2 * segment + 2, options.segments, options.angle, options.turnRight);
        const auto mid = station(2 * segment + 1, options.segments, options.angle, options.turnRight);
        for (qsizetype b = 0; b < profiles.size(); ++b) {
            if (adapter.isCancelled()) return Error{"process.cancel", "已取消弯道生成。", path};
            const auto& profile = profiles[b];
            fragment += "{\n";
            for (qsizetype i = 0; i < profile.faces.size(); ++i) {
                const auto& polygon = profile.faces[i];
                const auto& face = profileWorld->brushes[b].faces[i];
                std::array<QVector3D, 3> points;
                for (int j = 0; j < 3; ++j) {
                    const auto p = polygon.vertices[j];
                    const bool atStart = std::abs(p.x() - startX) < .001;
                    points[j] = (atStart ? left : right).bend(p, startX, centerY);
                    fragment += "( " + vectorText(points[j]) + " ) ";
                }
                if (QVector3D::crossProduct(points[1] - points[0], points[2] - points[0]).length() < .001f)
                    return problem("分段产生了退化面，请增加半径或减少分段。", path);
                const auto& orient = polygon.inward.x() > .999f ? left : polygon.inward.x() < -.999f ? right : mid;
                const auto texture = doc.view(face.texture);
                const bool quoted = templateBytes.at(face.texture.begin - 1) == '"';
                if (quoted) fragment += '"';
                fragment += texture;
                if (quoted) fragment += '"';
                fragment += ' ' + mapping(face, polygon, orient, polygon.vertices.first(), points[0], valve) + '\n';
            }
            fragment += "}\n";
            if (fragment.size() + bytes.size() > maxMapBytes)
                return problem("生成后超过 MAP 大小限制。", path);
        }
    }
    const auto digest = QString::fromLatin1(QCryptographicHash::hash(fragment, QCryptographicHash::Sha256).toHex());
    if ((!previous.isEmpty() || archived) && previous["brushes_sha256"] != digest)
        return problem("弯道几何与历史记录不符，请重新执行正常 CSG。", path);
    bytes.insert(world->span.end - 1, fragment);
    const auto archivedTemplate = writeFile(build.filePath(archiveName), templateBytes);
    if (!archivedTemplate) return archivedTemplate.error();
    QFile::setPermissions(staged, QFile::permissions(staged) | QFileDevice::WriteOwner);
    const auto saved = writeFile(staged, bytes);
    if (!saved) return saved.error();
    return QJsonObject{{"template_sha256", doc.sha256()}, {"brushes_sha256", digest}, {"brush_count", count},
                       {"map_sha256", QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}};
}
}
