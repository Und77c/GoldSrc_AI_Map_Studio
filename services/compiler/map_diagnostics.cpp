#include "map_diagnostics.h"
#include "brush_box.h"
#include "map_leak.h"
#include "core/map_core/carve_stamp.h"
#include "player_clearance.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/source.h"
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <optional>

namespace gams {
namespace {
using Point = std::array<double, 3>;
std::optional<Point> parseOrigin(QByteArrayView text) {
    const auto fields = text.toByteArray().simplified().split(' ');
    if (fields.size() != 3)
        return {};
    Point p;
    for (int axis = 0; axis < 3; ++axis) {
        bool ok;
        p[axis] = fields[axis].toDouble(&ok);
        if (!ok || !std::isfinite(p[axis]))
            return {};
    }
    return p;
}

struct FacePlane {
    Point normal;
    qsizetype side;
};

// Check all three defining points against the other plane, in both directions.
// The tolerance covers double-precision arithmetic, not the compiler's grid snapping.
bool onPlane(const Point& normal, const Point& anchor, const std::array<Point, 3>& points) {
    for (const auto& point : points) {
        double distance = 0, scale = 0;
        for (int axis = 0; axis < 3; ++axis) {
            distance += normal[axis] * (point[axis] - anchor[axis]);
            scale += std::abs(normal[axis]) * (std::abs(point[axis]) + std::abs(anchor[axis]));
        }
        if (std::abs(distance) > 64 * std::numeric_limits<double>::epsilon() * scale)
            return false;
    }
    return true;
}

// Power-of-two scaling preserves directions without overflowing the determinant products.
Point scaledAxis(Point axis) {
    const double largest = std::max({std::abs(axis[0]), std::abs(axis[1]), std::abs(axis[2])});
    if (largest != 0 && largest != 1) {
        const int exponent = std::ilogb(largest);
        for (double& value : axis)
            value = std::scalbn(value, -exponent);
    }
    return axis;
}

bool parallelToNormal(const Point& axis, const Point& normal) {
    for (int a = 0; a < 3; ++a) {
        const int b = (a + 1) % 3, c = (a + 2) % 3;
        const double left = normal[b] * axis[c], right = normal[c] * axis[b];
        if (std::abs(left - right) > 8 * std::numeric_limits<double>::epsilon() *
                                         (std::abs(left) + std::abs(right)))
            return false;
    }
    return true; // Includes the zero axis.
}

QString textureAxisError(const MapFace& face, const Point& faceNormal) {
    if (face.projection != MapProjection::Valve220)
        return {};
    const auto normal = scaledAxis(faceNormal);
    const auto u = scaledAxis(face.axes[0]), v = scaledAxis(face.axes[1]);
    // n dot (u cross v) is the signed area of the two in-plane directions, scaled by |n|.
    // Bound cancellation by the original products, before any terms have been subtracted.
    double area = 0, magnitude = 0;
    for (int a = 0; a < 3; ++a) {
        const int b = (a + 1) % 3, c = (a + 2) % 3;
        const double left = normal[a] * u[b] * v[c], right = normal[a] * u[c] * v[b];
        area += left - right;
        magnitude += std::abs(left) + std::abs(right);
    }
    if (std::abs(area) > 8 * std::numeric_limits<double>::epsilon() * magnitude)
        return {};
    const bool missingU = parallelToNormal(u, normal), missingV = parallelToNormal(v, normal);
    if (missingU && missingV)
        return "U、V 轴在面上都没有方向";
    if (missingU || missingV)
        return missingU ? "U 轴在面上没有方向" : "V 轴在面上没有方向";
    return "U、V 轴在面上落在同一条直线上";
}

// Only use float bounds for integral MAP points in the supported range. Their
// coordinates and differences are exact, and distinct planes cannot be within
// the coplanarity tolerance. All ambiguous cases keep the full diagnostics.
std::optional<double> gridBoxVolume(const MapBrush& brush) {
    QVector3D low, high;
    std::array<int, 6> axes;
    if (!detail::boxBounds(brush, low, high, &axes)) return {};
    for (int side = 0; side < 6; ++side) {
        const auto& face = brush.faces[side];
        for (const auto& point : face.points)
            for (double v : point)
                if (std::abs(v) > 65535 || std::trunc(v) != v) return {};
        Point normal{};
        normal[axes[side]] = 1; // Reversing the normal does not change texture axis validity.
        if (!textureAxisError(face, normal).isEmpty()) return {};
    }
    const auto size = high - low;
    return double(size.x()) * size.y() * size.z();
}

bool checkBrushPlanes(const MapBrush& brush, qsizetype entity, qsizetype brushIndex, QList<Finding>& findings) {
    const auto& faces = brush.faces;
    bool validGeometry = brush.region == MapRegion::Known;
    const auto where = QString("entity %1, brush %2").arg(entity).arg(brushIndex);
    std::multimap<double, FacePlane> known;
    double extent = 1;
    for (const auto& face : faces)
        for (const auto& point : face.points)
            for (double coordinate : point)
                extent = std::max(extent, std::abs(coordinate));
    constexpr double angularTolerance = 1e-12;
    for (qsizetype side = 0; side < faces.size(); ++side) {
        const auto& p = faces[side].points;
        Point normal;
        for (int a = 0; a < 3; ++a) {
            const int b = (a + 1) % 3, c = (a + 2) % 3;
            normal[a] = (p[1][b] - p[0][b]) * (p[2][c] - p[0][c]) - (p[1][c] - p[0][c]) * (p[2][b] - p[0][b]);
        }
        const auto length = std::hypot(normal[0], normal[1], normal[2]);
        if (length == 0) {
            validGeometry = false;
            const auto at = where + QString(", side %1").arg(side);
            findings.append({"map.degenerate_plane", "ERROR", at + "：面的三个点重合或共线。", at,
                             "移动顶点或重建此面，使三个点能确定一个平面。"});
            continue;
        }
        if (!std::isfinite(length) || brush.region != MapRegion::Known)
            continue;
        const auto axisError = textureAxisError(faces[side], normal);
        if (!axisError.isEmpty()) {
            findings.append({"map.invalid_texture_axes", "ERROR",
                             QString("无效贴图轴：面 %1，%2。").arg(side).arg(axisError),
                             where + QString(", side %1").arg(side),
                             "双击定位到该面，调整 U、V 轴，使贴图在面上有两个独立的方向。"});
        }
        for (double& value : normal)
            value /= length;
        // Absolute plane distance indexes candidates regardless of winding. Verify geometry before reporting.
        const double offset = std::abs(std::inner_product(normal.begin(), normal.end(), p[0].begin(), 0.0));
        if (!std::isfinite(offset))
            continue;
        const double window = 4 * angularTolerance * extent;
        bool foundSame = false, foundOpposite = false;
        for (auto it = known.lower_bound(offset - window); it != known.end() && it->first <= offset + window;
             ++it) {
            const auto& prior = it->second;
            const bool same = std::inner_product(normal.begin(), normal.end(), prior.normal.begin(), 0.0) > 0;
            if (same ? foundSame : foundOpposite)
                continue;
            const double sign = same ? 1.0 : -1.0;
            bool parallel = true;
            for (int a = 0; a < 3; ++a)
                parallel &= std::abs(normal[a] - sign * prior.normal[a]) <= angularTolerance;
            const auto& original = faces[prior.side].points;
            if (!parallel || !onPlane(prior.normal, original[0], p) || !onPlane(normal, p[0], original))
                continue;
            const auto at = where + QString(", sides %1 and %2").arg(prior.side).arg(side);
            validGeometry = false;
            const auto message = QString("%1：面 %2 与面 %3 位于同一平面，方向%4。")
                                     .arg(same ? "重复面" : "反向重合面")
                                     .arg(prior.side)
                                     .arg(side)
                                     .arg(same ? "相同" : "相反");
            findings.append({same ? "map.duplicate_plane" : "map.opposite_plane", "ERROR", message, at,
                             "双击定位笔刷并核对两个面，移除多余的面或修正面定义。"});
            if (same)
                foundSame = true;
            else
                foundOpposite = true;
        }
        // One representative per orientation keeps triples informative and large repeated groups linear in
        // output.
        if (!foundSame)
            known.emplace(offset, FacePlane{normal, side});
    }
    return validGeometry;
}

QString mapText(QByteArrayView bytes) {
    return bytes.isValidUtf8() ? QString::fromUtf8(bytes) : QString::fromLatin1(bytes);
}

// Call in source order so reporting many fields only scans the MAP once per pass.
struct MapLineCursor {
    qsizetype offset = 0, line = 1;
    QString location(const MapDocument& map, qsizetype keyOffset, qsizetype entity) {
        line += sourceLineBreaks(map.view({offset, keyOffset}));
        offset = keyOffset;
        return QString("MAP 第 %1 行 · entity %2").arg(line).arg(entity);
    }
};

bool implicitMapField(const QString& key, bool world) {
    static const QSet<QString> common{"classname", "origin", "targetname", "angle", "angles", "spawnflags"};
    return common.contains(key) || (world && (key == "mapversion" || key == "wad"));
}

void checkEntityFields(const MapDocument& map, const FgdCatalog& fgd, QList<Finding>& findings) {
    if (fgd.classes().isEmpty() || map.region() == MapRegion::Damaged)
        return;
    struct Reference {
        const MapPair* pair;
        qsizetype entity;
        QString sender;
        bool acceptsClass;
    };
    QList<Reference> references;
    QSet<QByteArrayView> names, classnames;
    MapLineCursor propertyLines;
    for (qsizetype i = 0; i < map.entities().size(); ++i) {
        const auto& entity = map.entities().at(i);
        QByteArrayView classname, targetname;
        for (const auto& pair : entity.pairs) {
            const auto key = map.view(pair.key);
            const auto value = map.view(pair.value);
            if (key == "classname" && classname.isNull())
                classname = value;
            if (key == "targetname" && !value.isEmpty()) {
                names.insert(value);
                if (targetname.isNull()) targetname = value;
            }
        }
        if (classname.isEmpty()) continue;
        classnames.insert(classname);
        const auto classKey = mapText(classname).toLower();
        const auto cls = fgd.classes().constFind(classKey);
        if (cls == fgd.classes().cend()) continue;
        const auto label = targetname.isEmpty() ? mapText(classname)
            : QString("%1（targetname=%2）").arg(mapText(classname), mapText(targetname));
        for (const auto& pair : entity.pairs) {
            const auto key = mapText(map.view(pair.key));
            const auto fieldKey = key.toLower();
            const auto field = cls->fields.constFind(fieldKey);
            if (field == cls->fields.cend()) {
                // Outputs and HLTools texture tables use arbitrary target or texture names as keys.
                if (classKey != "multi_manager" && !cls->bases.contains("hltoolstexturetable") &&
                    !implicitMapField(fieldKey, classKey == "worldspawn"))
                    findings.append({"map.undeclared_entity_field", "WARNING",
                                     QString("实体 %1 的字段“%2”未在当前游戏的 FGD 中声明。").arg(label, key),
                                     propertyLines.location(map, pair.key.begin, i),
                                     "请核对属性拼写。模组自定义属性可以保留。"});
                continue;
            }
            const auto value = map.view(pair.value);
            if (value.isEmpty() || field->ambiguous) continue;
            if (field->type == "target_source")
                names.insert(value);
            const bool acceptsClass = field->type == "target_name_or_class";
            if ((field->type == "target_destination" || acceptsClass) && !value.startsWith('!'))
                references.append({&pair, i, label, acceptsClass});
        }
    }

    // Resolve in MAP order after collecting all names, including forward references.
    MapLineCursor targetLines;
    for (const auto& ref : references) {
        const auto target = map.view(ref.pair->value);
        if (names.contains(target) || (ref.acceptsClass && classnames.contains(target))) continue;
        findings.append({"map.missing_entity_target", "WARNING",
                         QString("发送方 %1 的字段 %2 找不到实体目标“%3”。")
                             .arg(ref.sender, mapText(map.view(ref.pair->key)), mapText(target)),
                         targetLines.location(map, ref.pair->key.begin, ref.entity),
                         "核对目标名称的拼写，或确认该目标会在运行时创建。"});
    }
}

} // namespace

QList<Finding> checkBrushInput(const MapBrush& brush, int entity, int brushIndex) {
    QList<Finding> findings;
    const auto where = QString("entity %1, brush %2").arg(entity).arg(brushIndex);
    if (brush.region != MapRegion::Known)
        return {{"map.unknown_brush","WARNING","无法完整读取笔刷。",where,"请先检查 MAP 面记录。"}};
    const auto box = gridBoxVolume(brush);
    if (!box && !checkBrushPlanes(brush,entity,brushIndex,findings)) return findings;
    if (!box && (brush.faces.size()<4 || hasUnboundedBrushInterior(brush))) {
        findings.append({"map.open_brush","WARNING","笔刷未封闭。",where,"检查缺失的面和面的朝向。"});
    } else if (const auto volume = box ? box : convexBrushVolume(brush); !volume || *volume<=0) {
        findings.append({"map.invalid_brush","WARNING","无法确认笔刷有封闭的体积。",where,
                         "检查面的朝向、重合顶点和多余的切面。"});
    } else if (defaultSmallBrushVolume-*volume > 64*std::numeric_limits<double>::epsilon()*defaultSmallBrushVolume) {
        findings.append({"map.small_brush","WARNING",QString("小笔刷体积 %1 立方单位。").arg(*volume),where,
                         "检查尺寸和斜切面，确认是否需要保留这个细节。"});
    }
    return findings;
}

QList<Finding> checkMapInput(const MapDocument& map, bool checkOpening, const FgdCatalog& fgd,
                             double smallBrushVolume, QHash<QString, QByteArray>* smallCarves) {
    if (smallCarves) smallCarves->clear();
    QList<Finding> findings;
    // Only reject unambiguous delimiter errors. Opaque editor extensions pass through.
    static const QHash<QString, QString> syntax{
        {"map.unclosed_entity", "实体缺少结束花括号 }"}, {"map.unclosed_brush", "笔刷缺少结束花括号 }"},
        {"map.unexpected_close", "多余的结束花括号 }"},  {"map.unclosed_quote", "字符串缺少结束引号"},
        {"map.unclosed_comment", "块注释缺少结束符 */"}, {"map.missing_value", "实体键缺少值"}};
    for (const auto& diagnostic : map.diagnostics()) {
        const auto message = syntax.constFind(diagnostic.code);
        if (message != syntax.cend())
            findings.append({diagnostic.code, "ERROR", *message,
                             QString("MAP byte %1").arg(diagnostic.span.begin), "检查标记处的 MAP 语法。"});
    }
    bool spawn = false;
    QList<Point> spawnOrigins;
    MapLineCursor classLines;
    MapLineCursor brushLines;
    QList<Finding> brushWarnings;
    for (qsizetype e = 0; e < map.entities().size(); ++e) {
        const auto& entity = map.entities()[e];
        QByteArrayView classname, targetname, origin;
        const MapPair* classPair = nullptr;
        for (const auto& pair : entity.pairs) {
            const auto key = map.view(pair.key);
            if (key == "classname") {
                classPair = &pair;
                classname = map.view(pair.value);
            } else if (key == "targetname" && targetname.isNull()) {
                targetname = map.view(pair.value);
            } else if (key == "origin") {
                origin = map.view(pair.value);
            }
        }
        if (classPair && entity.region == MapRegion::Known && entity.brushes.isEmpty()) {
            const auto name = QString::fromUtf8(classname);
            const auto cls = fgd.classes().constFind(name.toLower());
            // worldspawn owns the map; the entity index also treats it as World, not Solid.
            if (cls != fgd.classes().cend() && cls->kind == "solidclass" &&
                name.compare("worldspawn", Qt::CaseInsensitive) != 0) {
                QString label = name;
                if (!targetname.isEmpty()) {
                    const auto target = targetname.isValidUtf8() ? QString::fromUtf8(targetname)
                                                                 : QString::fromLatin1(targetname);
                    label += QStringLiteral("（targetname=%1）").arg(target);
                }
                findings.append({"map.empty_solid_entity", "ERROR",
                                 QString("固体实体 %1 没有笔刷。").arg(label),
                                 classLines.location(map, classPair->key.begin, e),
                                 "为该实体绑定笔刷，或核对所选游戏 FGD 与实体类型。"});
            }
        }
        if (isPlayerSpawn(QString::fromLatin1(classname))) {
            spawn = true;
            if (checkOpening) {
                if (auto start = parseOrigin(origin))
                    spawnOrigins.append(*start);
            }
        }
        const bool isWorld = classname.compare("worldspawn", Qt::CaseInsensitive) == 0;
        for (qsizetype b = 0; b < entity.brushes.size(); ++b) {
            const auto& brush = entity.brushes[b];
            if (isWorld && brush.region == MapRegion::Known && !brush.faces.isEmpty() &&
                std::all_of(brush.faces.cbegin(), brush.faces.cend(), [&](const MapFace& face) {
                    return map.view(face.texture).compare("ORIGIN", Qt::CaseInsensitive) == 0;
                })) {
                brushWarnings.append({"map.world_origin_brush", "WARNING",
                    QString("实体 %1 的笔刷 %2 是误放在世界中的 ORIGIN 笔刷。").arg(mapText(classname)).arg(b),
                    brushLines.location(map, brush.span.begin, e) + QString(", brush %1").arg(b),
                    "将标记轴心的 ORIGIN 笔刷归入对应的笔刷实体，或删除多余的标记。"});
            }
            const auto box = gridBoxVolume(brush);
            if (!box && !checkBrushPlanes(brush, e, b, findings)) continue;
            if (!box && hasUnboundedBrushInterior(brush)) {
                const auto name = classname.isEmpty() ? QStringLiteral("（无 classname）") : mapText(classname);
                const auto label = targetname.isEmpty() ? name : QString("%1（targetname=%2）").arg(name, mapText(targetname));
                brushWarnings.append({"map.open_brush", "WARNING",
                    QString("实体 %1 的笔刷 %2 几何上未封闭。").arg(label).arg(b),
                    brushLines.location(map, brush.span.begin, e) + QString(", brush %1").arg(b),
                    "核对缺失的面和面的朝向。"});
                continue;
            }
            if (smallBrushVolume <= 0) continue;
            const auto volume = box ? box : convexBrushVolume(brush);
            // A sloped face can place a mathematically equal volume a few ulps below the limit.
            const double roundoff = 64 * std::numeric_limits<double>::epsilon() * smallBrushVolume;
            if (volume && smallBrushVolume - *volume > roundoff) {
                brushWarnings.append({"map.small_brush", "WARNING",
                    QString("小笔刷体积 %1 立方单位，低于阈值 %2。").arg(*volume, 0, 'g', 12).arg(smallBrushVolume, 0, 'g', 12),
                    brushLines.location(map, brush.span.begin, e) + QString(", brush %1").arg(b),
                    "核对该笔刷的尺寸和斜切面；有意保留的小细节可继续编译。"});
                if (smallCarves) {
                    const auto stamp = verifiedStamp(map.view(brush.span).toByteArray());
                    if (!stamp.isEmpty()) smallCarves->insert(brushWarnings.last().location, stamp);
                }
            }
        }
    }
    if (!spawn && map.region() == MapRegion::Known)
        findings.append(missingPlayerSpawn());
    if (checkOpening && findings.isEmpty() && map.region() == MapRegion::Known) {
        if (auto leak = estimateMapLeak(map, spawnOrigins))
            findings.append(*leak);
    }
    checkEntityFields(map, fgd, findings);
    findings.append(brushWarnings);
    const auto clearance = checkPlayerClearance(map);
    for (const auto& site : clearance.sites) {
        if (site.state == ClearanceState::Clear) continue;
        const auto where = QString("entity %1").arg(site.entity);
        const auto name = site.target.isEmpty() ? site.classname : site.classname + " · " + site.target;
        if (site.state == ClearanceState::Blocked) {
            const auto p = site.origin;
            findings.append({site.teleport ? "map.teleport_blocked" : "map.spawn_blocked", "WARNING",
                QString("%1 %2 (%3 %4 %5) 的站立空间与 %6 重叠（entity %7, brush %8）。")
                    .arg(site.teleport ? "传送落点" : "出生点", name).arg(p.x(),0,'g',9).arg(p.y(),0,'g',9)
                    .arg(p.z(),0,'g',9).arg(site.obstacle).arg(site.blocker).arg(site.brush),
                where, "请在地图菜单中检查出生点和传送落点，为站立玩家留出 32 × 32 × 72 单位的空间。"});
        } else if (site.state == ClearanceState::InvalidOrigin) {
            findings.append({"map.invalid_player_origin","WARNING",name + " 缺少有效的落点坐标。",where,
                             "请核对 origin 的三个坐标。"});
        } else if (site.state == ClearanceState::DuplicateTarget || site.state == ClearanceState::MissingTarget) {
            const auto* targetField = fgd.field("trigger_teleport","target");
            if (site.state == ClearanceState::MissingTarget && !site.target.isEmpty() && !site.target.startsWith('!') &&
                targetField && !targetField->ambiguous && targetField->type == "target_destination" &&
                map.region() != MapRegion::Damaged) continue; // Already reported by checkEntityFields.
            findings.append({"map.teleport_target","WARNING",
                name + (site.state == ClearanceState::DuplicateTarget ? " 有多个同名目标，无法确定传送落点。" :
                                                                       " 找不到传送目标。"),
                where, "请核对 trigger_teleport 的 target 和落点的 targetname。"});
        }
    }
    return findings;
}
} // namespace gams
