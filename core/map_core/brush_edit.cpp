#include "draft.h"
#include "document_edit.h"
#include "core/map_core/brush_group.h"
#include "visibility_members.h"
#include "freehand.h"
#include "pattern.h"
#include "terrain_section.h"
#include "entity_link.h"
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace gams {
namespace {
using Point = std::array<double, 3>;
QByteArray point(const Point& p) {
    return "( " + QByteArray::number(p[0], 'g', 15) + " " + QByteArray::number(p[1], 'g', 15) + " " +
           QByteArray::number(p[2], 'g', 15) + " )";
}
Error invalid(QString message) { return {"brush.edit", std::move(message), "MAP"}; }
} // namespace
bool validBrushTexture(const QString& name) {
    static const QRegularExpression pattern(R"(\A[A-Za-z0-9_+!~{.-]{1,15}\z)");
    return pattern.match(name).hasMatch();
}
namespace {
Result<int> appendSolids(QByteArray& block, const QList<PrimitiveSolid>& solids, const char* tag,
                         const QString& texture, bool valve220, bool faceAxes, double textureScale, quint32 seed = 0,
                         const QByteArray& ridgeSource = {}, QUuid group = {}, const QList<QByteArray>& memberships = {}) {
    if (!std::isfinite(textureScale) || textureScale <= 0)
        return invalid("新固体纹理比例必须是有限正数。");
    const auto scale = QByteArray::number(textureScale, 'g', 15);
    const auto scales = " 0 " + scale + " " + scale + "\n";
    auto face = [&](const Point& a, const Point& b, const Point& c, int major) {
        block += point(a) + " " + point(b) + " " + point(c) + " " + texture.toLatin1();
        if (faceAxes) {
            Point ab{}, ac{}, normal{};
            for (int i = 0; i < 3; ++i) {
                ab[i] = b[i] - a[i];
                ac[i] = c[i] - a[i];
            }
            for (int i = 0; i < 3; ++i)
                normal[i] = ab[(i + 1) % 3] * ac[(i + 2) % 3] - ab[(i + 2) % 3] * ac[(i + 1) % 3];
            const auto length = std::hypot(normal[0], normal[1], normal[2]);
            if (length > 0)
                for (auto& component : normal)
                    component /= length;
            int dominant = 0;
            for (int i = 1; i < 3; ++i)
                if (std::abs(normal[i]) > std::abs(normal[dominant]))
                    dominant = i;
            Point u{}, v{};
            u[dominant == 0 ? 1 : 0] = 1;
            v[dominant == 2 ? 1 : 2] = -1;
            auto tangent = [&](Point& axis) {
                double dot = 0;
                for (int i = 0; i < 3; ++i)
                    dot += axis[i] * normal[i];
                for (int i = 0; i < 3; ++i)
                    axis[i] -= dot * normal[i];
                const double len = std::hypot(axis[0], axis[1], axis[2]);
                for (auto& component : axis)
                    component /= len;
                return len;
            };
            const auto su = tangent(u), sv = tangent(v);
            if (valve220) {
                for (auto axis : {u, v}) {
                    block += " [";
                    for (auto component : axis)
                        block += " " + QByteArray::number(component, 'g', 15);
                    block += " 0 ]";
                }
                block += scales;
            } else
                block +=
                    " 0 0 0 " + QByteArray::number(su * textureScale, 'g', 15) + " " + QByteArray::number(sv * textureScale, 'g', 15) + "\n";
            return;
        }
        if (valve220) {
            block += major == 0 ? " [ 0 1 0 0 ]" : " [ 1 0 0 0 ]";
            block += major == 2 ? " [ 0 -1 0 0 ]" : " [ 0 0 -1 0 ]";
        } else
            block += " 0 0";
        block += scales;
    };
    int part = 0;
    for (const auto& solid : solids) {
        block += "{" + brushGroupComment(group);
        if (!memberships.isEmpty())
            block += memberships[(2 * qsizetype(part) + 1) * memberships.size() / (2 * solids.size())];
        block += '\n';
        if (!ridgeSource.isEmpty()) {
            block += "// GAMS-RIDGE-PART " + QByteArray::number(part++) + '\n';
            if (part==1) block += "// GAMS-RIDGE-V1 " + ridgeSource + '\n';
        }
        block += QByteArray("// GAMS-PRIMITIVE ") + tag + '\n';
        if (seed) block += "// GAMS-VARIATION " + QByteArray::number(seed) + '\n';
        for (const auto& polygon : solid) {
            const auto& a = polygon[0];
            const auto& b = polygon[1];
            const auto& c = polygon[2];
            Point normal{};
            for (int axis = 0; axis < 3; ++axis) {
                const int h = (axis + 1) % 3, v = (axis + 2) % 3;
                normal[axis] = std::abs((b[h]-a[h])*(c[v]-a[v]) - (b[v]-a[v])*(c[h]-a[h]));
            }
            const int major = int(std::max_element(normal.begin(), normal.end()) - normal.begin());
            face(a, b, c, major);
        }
        block += "}\n";
    }
    return int(solids.size());
}

Result<int> appendPrimitive(QByteArray& block, const LayoutPiece& part, const QString& texture,
                            bool valve220, bool integerPoints, bool faceAxes, double textureScale, quint32 seed = 0) {
    const auto geometry = primitiveGeometry(part.shape, part.low, part.high, part.depthAxis, part.sides, integerPoints, seed);
    if (!geometry) return geometry.error();
    const QByteArray tag = part.shape == BrushPrimitive::Rock && seed ? "boulder-" + QByteArray::number(part.sides) : QByteArray(primitiveTag(part.shape));
    return appendSolids(block, geometry.value(), tag.constData(), texture, valve220, faceAxes, textureScale, part.shape == BrushPrimitive::Rock ? seed : 0);
}

Result<int> worldOwner(const MapDraft& draft) {
    int world = -1;
    for (int row = 0; row < draft.document().entities().size(); ++row) {
        const int id = draft.entityIdAt(row);
        if (draft.firstValue(id, "classname") == "worldspawn") {
            if (world >= 0) return invalid("地图有多个 worldspawn。");
            world = id;
        }
    }
    if (world < 0) return invalid("地图缺少 worldspawn。");
    return world;
}

bool usesValve220(const MapDraft& draft, int world) {
    for (const auto& brush : draft.document().entities()[draft.rowOfEntity(world)].brushes)
        if (!brush.faces.isEmpty()) return brush.faces.first().projection == MapProjection::Valve220;
    return draft.firstValue(world, "mapversion") == "220";
}

QByteArray ridgeSource(const StoredRidge& ridge) {
    const auto& s = ridge.stroke;
    QJsonArray points;
    for (int i=0; i<s.points.size(); ++i) {
        QJsonArray p{s.points[i].x(),s.points[i].y()};
        if (!s.pointHeights.isEmpty()) p.append(s.pointHeights[i]);
        points.append(p);
    }
    QJsonObject source{{"points",points},{"axis",s.axis},{"base",s.base},{"depth",s.depth},{"width",s.width},
        {"grid",s.grid},{"tolerance",s.tolerance},{"closed",s.closed},{"integer",s.integerPoints},
        {"fill",s.fillClosed},{"smooth",s.smoothing},{"cliff",s.terrain==StrokeTerrain::Cliff},
        {"segments",s.terrainSegments},{"seed",qint64(s.seed)},{"controls",s.pointsAreControls},
        {"texture",ridge.texture},{"valve220",ridge.valve220},{"faceAxes",ridge.faceAxes},{"scale",ridge.textureScale}};
    return QJsonDocument(source).toJson(QJsonDocument::Compact);
}

bool decodeRidge(const QByteArray& json, StoredRidge& ridge) {
    const auto data = QJsonDocument::fromJson(json).object();
    const auto points = data.value("points").toArray();
    if (points.size()<2 || points.size()>4096) return false;
    auto& s = ridge.stroke;
    for (const auto entry : points) {
        const auto p = entry.toArray();
        if ((p.size()!=2 && p.size()!=3) || !p[0].isDouble() || !p[1].isDouble()) return false;
        s.points.append({p[0].toDouble(),p[1].toDouble()});
        if (p.size()==3) s.pointHeights.append(p[2].toDouble());
    }
    s.axis = data["axis"].toInt(-1);
    s.base = data["base"].toDouble();
    s.depth = data["depth"].toDouble();
    s.width = data["width"].toDouble();
    s.grid = data["grid"].toDouble();
    s.tolerance = data["tolerance"].toDouble();
    s.closed = data["closed"].toBool();
    s.integerPoints = data["integer"].toBool();
    s.fillClosed = data["fill"].toBool();
    s.smoothing = data["smooth"].toDouble();
    s.terrain = data["cliff"].toBool() ? StrokeTerrain::Cliff : StrokeTerrain::Mountain;
    s.terrainSegments = data["segments"].toInt();
    s.seed = quint32(data["seed"].toInteger());
    s.pointsAreControls = data["controls"].toBool();
    ridge.texture = data["texture"].toString();
    ridge.valve220 = data["valve220"].toBool();
    ridge.faceAxes = data["faceAxes"].toBool();
    ridge.textureScale = data["scale"].toDouble();
    return validBrushTexture(ridge.texture);
}

Result<int> writeFreehand(QByteArray& block, const StoredRidge& ridge, QUuid group = {}, const QList<QByteArray>& memberships = {}) {
    const auto& stroke = ridge.stroke;
    const auto geometry = freehandGeometry(stroke);
    if (!geometry) return geometry.error();
    const char* tag = stroke.terrain==StrokeTerrain::Mountain ? "freehand-mountain" :
                      stroke.terrain==StrokeTerrain::Cliff ? "freehand-cliff" : "freehand";
    return appendSolids(block,geometry.value(),tag,ridge.texture,ridge.valve220,ridge.faceAxes,ridge.textureScale,
                        0,stroke.terrain==StrokeTerrain::None ? QByteArray{} : ridgeSource(ridge), group, memberships);
}
QList<QByteArray> ridgeMemberships(const MapDocument& doc, const QList<MapBrush>& brushes, int first, int count) {
    QList<QByteArray> lines;
    for (int i = first; i < first + count; ++i) {
        const auto raw = doc.view(brushes[i].span);
        const auto line = visibilityMemberLine(raw);
        lines.append(raw.sliced(line.begin, line.end-line.begin).toByteArray().replace("\r\n","\n"));
    }
    return lines;
}
Result<QByteArray> terrainMap(const Result<QList<PrimitiveSolid>>& geometry) {
    if (!geometry) return geometry.error();
    QByteArray block = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n";
    const auto count = appendSolids(block, geometry.value(), "terrain-section", "GRID", true, false, 1.);
    if (!count) return count.error();
    return block + "}\n";
}
} // namespace
Result<QByteArray> curvedRoadMap(const CurvedRoad& road) {
    return terrainMap(curvedRoadGeometry(road));
}
Result<QByteArray> riverBedMap(bool bend, int length, int width, int height, const RiverProfile& profile) {
    return terrainMap(riverBedGeometry(bend,length,width,height,profile));
}
Result<QByteArray> terrainSectionMap(TerrainSection section) {
    return terrainSectionMap(section, {});
}
Result<QByteArray> terrainSectionMap(TerrainSection section, const PassageProfile& profile) {
    return terrainMap(terrainSectionGeometry(section, profile));
}

Result<bool> MapDraft::addBox(const Point& low, const Point& high, const QString& texture) {
    return addPrimitive(BrushPrimitive::Block, low, high, 2, 4, texture);
}
Result<bool> MapDraft::addPrimitive(BrushPrimitive shape, const Point& low, const Point& high, int depthAxis,
                                    int sides, const QString& texture) {
    return addPrimitive(shape, low, high, depthAxis, sides, texture, false);
}
Result<bool> MapDraft::addPrimitive(BrushPrimitive shape, const Point& minimum, const Point& maximum, int depthAxis,
                                    int sides, const QString& texture, bool integerPoints,bool faceAxes, double textureScale, quint32 seed) {
    if (!validBrushTexture(texture)) return invalid("请输入有效的纹理名（最多 15 个 ASCII 字符）。");
    const auto world = worldOwner(*this);
    if (!world) return world.error();
    QByteArray block;
    const auto count = appendPrimitive(block, {shape, minimum, maximum, depthAxis, sides}, texture,
                                       usesValve220(*this, world.value()), integerPoints, faceAxes, textureScale, seed);
    if (!count) return count.error();
    return patchBrush(world.value(), -1, block.chopped(1), count.value() - 1);
}

Result<bool> MapDraft::addFreehand(const FreehandStroke& stroke, const QString& texture, bool faceAxes, double textureScale) {
    if (!validBrushTexture(texture)) return invalid("请输入有效的纹理名（最多 15 个 ASCII 字符）。");
    const auto world = worldOwner(*this);
    if (!world) return world.error();
    QByteArray block;
    const StoredRidge ridge{stroke,texture,usesValve220(*this,world.value()),faceAxes,textureScale};
    const auto count = writeFreehand(block,ridge);
    if (!count) return count.error();
    return patchBrush(world.value(), -1, block.chopped(1), count.value()-1);
}

Result<bool> MapDraft::appendGeneratedBrushes(const QUuid& documentId, quint64 expectedRevision, int owner,
                                            const QByteArray& brushes, int count) {
    if (documentId != this->documentId() || expectedRevision != revision() || count < 1 || brushes.isEmpty())
        return invalid("草稿或选区已变化，请重新绘制路径。");
    return patchBrush(owner,-1,brushes.trimmed(),count-1);
}

bool MapDraft::readRidge(int owner, int brush, StoredRidge& ridge) const {
    const int row = rowOfEntity(owner);
    if (row<0) return false;
    const auto& brushes = document().entities()[row].brushes;
    if (brush<0 || brush>=brushes.size()) return false;
    const auto& bytes = document().originalBytes();
    auto fragment = [&](int index,int limit) {
        const auto span = brushes[index].span;
        const auto line = visibilityMemberLine(document().view(span));
        auto header = bytes.mid(span.begin,std::min<qsizetype>(span.end-span.begin,limit + 64 + line.end-line.begin));
        header.remove(line.begin,line.end-line.begin);
        return withBrushGroup(std::move(header), {}).replace("\r\n","\n");
    };
    const QByteArray prefix = "{\n// GAMS-RIDGE-PART ";
    const auto header = fragment(brush,80);
    if (!header.startsWith(prefix)) return false;
    bool ok = false;
    const int part = header.mid(prefix.size()).split('\n').first().toInt(&ok);
    if (!ok || part<0 || part>brush) return false;
    const int first = brush-part;
    const QByteArray sourcePrefix = prefix+"0\n// GAMS-RIDGE-V1 ";
    const auto source = fragment(first,512*1024);
    if (!source.startsWith(sourcePrefix)) return false;
    const auto end = source.indexOf('\n',sourcePrefix.size());
    StoredRidge found;
    if (end<0 || !decodeRidge(source.mid(sourcePrefix.size(),end-sourcePrefix.size()),found)) return false;
    QByteArray expected;
    const auto count = writeFreehand(expected,found,brushGroup(document().view(brushes[first].span)));
    if (!count || part>=count.value() || count.value()>brushes.size()-first) return false;
    // Only replace a complete, unmodified run. Preserve independently edited geometry and face materials.
    const auto begin = brushes[first].span.begin;
    MapReplacements annotations;
    for (int i = first; i < first + count.value(); ++i) {
        const auto span = brushes[i].span;
        const auto line = visibilityMemberLine(document().view(span));
        if (line.begin != line.end) annotations.insert(span.begin + line.begin, {{span.begin + line.begin, span.begin + line.end}, {}});
    }
    auto stripped = rewriteMapSpans(document().view({begin,brushes[first+count.value()-1].span.end}),begin,annotations);
    if (!stripped) return false;
    auto actual = stripped.value();
    if (actual.replace("\r\n","\n")!=expected.chopped(1)) return false;
    found.owner=owner; found.first=first; found.count=count.value();
    found.document=documentId(); found.revision=revision();
    ridge=std::move(found);
    return true;
}

Result<bool> MapDraft::replaceRidge(const StoredRidge& original, const FreehandStroke& stroke) {
    StoredRidge ridge;
    if (original.document!=documentId() || original.revision!=revision() ||
        !readRidge(original.owner,original.first,ridge) || stroke.terrain==StrokeTerrain::None)
        return invalid("山脊已变化，请重新选择。");
    if (ridge.stroke==stroke) return true;
    ridge.stroke=stroke;
    QByteArray block;
    const auto span = document().entities()[rowOfEntity(ridge.owner)].brushes[ridge.first].span;
    const auto count=writeFreehand(block,ridge,brushGroup(document().view(span)),
        ridgeMemberships(document(), document().entities()[rowOfEntity(ridge.owner)].brushes, ridge.first, ridge.count));
    if (!count) return count.error();
    return patchBrush(ridge.owner,ridge.first,block.chopped(1),count.value()-ridge.count,ridge.count);
}

Result<bool> MapDraft::addPattern(const PatternDesign& design, const QString& texture, bool faceAxes, double textureScale) {
    if (!validBrushTexture(texture)) return invalid("请输入有效的纹理名（最多 15 个 ASCII 字符）。");
    const auto world = worldOwner(*this);
    if (!world) return world.error();
    const auto geometry = patternGeometry(design);
    if (!geometry) return geometry.error();
    QByteArray block;
    const auto count = appendSolids(block,geometry.value(),"pattern",texture,usesValve220(*this,world.value()),
                                    faceAxes,textureScale);
    if (!count) return count.error();
    return patchBrush(world.value(),-1,block.chopped(1),count.value()-1);
}

Result<bool> MapDraft::addLayout(const QList<LayoutPiece>& parts, const QString& texture,
                                 const QList<PointFields>& points) {
    if (parts.isEmpty() || parts.size() > 48 || points.size() > 8 || !validBrushTexture(texture))
        return invalid("组合方案的部件数量、点实体数量或纹理无效。");
    const auto world = worldOwner(*this);
    if (!world) return world.error();
    const bool valve220 = usesValve220(*this, world.value());
    int solidCount = 0;
    QByteArray block;
    for (const auto& part : parts) {
        const auto count = appendPrimitive(block, part, texture, valve220, false, false, 1.);
        if (!count) return count.error();
        solidCount += count.value();
        if (solidCount > 256) return invalid("一次组合最多生成 256 个固体。");
    }
    if (points.isEmpty()) return patchBrush(world.value(), -1, block.chopped(1), solidCount - 1);

    // Stage both edits with the live ID counters, then publish a single undo record.
    MapDraft staged(document());
    staged.current_ = current_;
    staged.nextId_ = nextId_;
    staged.nextEntityId_ = nextEntityId_;
    staged.utf8_ = utf8_;
    staged.setUndoLimit(0);
    const auto placed = staged.patchBrush(world.value(), -1, block.chopped(1), solidCount - 1);
    if (!placed) return placed.error();
    const auto added = staged.createPoints(staged.revision(), points);
    if (!added) return added.error();
    nextEntityId_ = staged.nextEntityId_;
    publish(std::move(staged.current_), staged.nextId_, "add_layout");
    return true;
}
Result<bool> MapDraft::paintBrush(int id, int index, const QString& texture) {
    if (!editable(id) || !validBrushTexture(texture))
        return invalid("请选择有效的固体和纹理。");
    const auto& brushes = document().entities()[rowOfEntity(id)].brushes;
    if (index < 0 || index >= brushes.size() || brushes[index].region != MapRegion::Known)
        return invalid("请选择一个完整的固体。");
    const auto& brush = brushes[index];
    auto bytes = document().view(brush.span).toByteArray();
    const auto name = texture.toLatin1();
    for (auto it = brush.faces.crbegin(); it != brush.faces.crend(); ++it)
        bytes.replace(it->texture.begin - brush.span.begin, it->texture.end - it->texture.begin, name);
    if (document().view(brush.span) == bytes)
        return true;
    return patchBrush(id, index, bytes);
}
FaceAxes rotatedTextureAxes(const FaceAxes& axes, double degrees) {
    const double radians = std::remainder(degrees, 360.) * std::numbers::pi / 180.;
    auto result = axes;
    for (int i = 0; i < 3; ++i) {
        result[0][i] = std::cos(radians) * axes[0][i] - std::sin(radians) * axes[1][i];
        result[1][i] = std::sin(radians) * axes[0][i] + std::cos(radians) * axes[1][i];
    }
    return result;
}
Result<bool> MapDraft::paintFace(int id, int index, int face, const QString& texture,
                                 std::optional<FaceMapping> mapping) {
    return paintFaces(revision_, {{{id, index, face}, texture, mapping}});
}
Result<bool> MapDraft::paintFaces(quint64 expectedRevision, const QList<SurfaceEdit>& edits) {
    if (expectedRevision != revision_ || rootLocked_)
        return invalid("草稿已改变或已锁定，请重新选面。");
    if (edits.size()>=256) {
        if (auto painted = renameMapTextures(*this,edits)) {
            if (painted->originalBytes().isSharedWith(document().originalBytes())) return true;
            auto next = current_;
            next.document = std::move(*painted);
            publish(std::move(next),nextId_,"edit_brush");
            return true;
        }
    }
    MapReplacements changes;
    QSet<int> owners;
    QSet<qsizetype> seen;
    for (const auto& edit : edits) {
        const auto [id, index, face] = edit.key;
        const auto row = rowOfEntity(id);
        if (!editable(id) || !validBrushTexture(edit.texture))
            return invalid("请选择可编辑的面并填写有效纹理名。");
        const auto& owner = document().entities()[row];
        if (owner.region != MapRegion::Known || index < 0 || index >= owner.brushes.size())
            return invalid("无法编辑此固体。");
        const auto& brush = owner.brushes[index];
        if (brush.region != MapRegion::Known || face < 0 || face >= brush.faces.size())
            return invalid("请选择完整固体上的面。");
        const auto& f = brush.faces[face];
        if (seen.contains(f.span.begin))
            return invalid("选面重复。");
        seen.insert(f.span.begin);
        owners.insert(row);
        if (document().view(f.texture) != edit.texture.toLatin1())
            changes.insert(f.texture.begin, {f.texture, edit.texture.toLatin1()});
        if (!edit.mapping) continue;
        const auto& m = *edit.mapping;
        const auto angle = m.rotation.value_or(f.rotation);
        auto axes = m.axes.value_or(f.axes);
        if (!m.axes && f.projection == MapProjection::Valve220 && angle != f.rotation)
            axes = rotatedTextureAxes(f.axes, angle - f.rotation);
        if (!std::isfinite(angle) || (m.axes && f.projection != MapProjection::Valve220))
            return invalid("当前格式无法保存此纹理投影。");
        if (angle == f.rotation && axes == f.axes && m.shift == f.shift && m.scale == f.scale) continue;
        auto number = [](double n) { return QByteArray::number(n, 'g', 17); };
        QByteArray params;
        for (int i = 0; i < 2; ++i) {
            if (!std::isfinite(m.shift[i]) || !std::isfinite(m.scale[i]) || m.scale[i] == 0)
                return invalid("纹理偏移必须有效，比例不能为零。");
            if (f.projection == MapProjection::Valve220) {
                params += " [";
                for (double n : axes[i]) {
                    if (!std::isfinite(n)) return invalid("纹理轴无效。");
                    params += " " + number(n);
                }
                params += " " + number(m.shift[i]) + " ]";
            } else params += " " + number(m.shift[i]);
        }
        params += " " + number(angle) + " " + number(m.scale[0]) + " " + number(m.scale[1]);
        auto start = f.texture.end;
        if (document().view({start, start + 1}) == "\"") ++start;
        changes.insert(start, {{start, f.span.end}, params});
    }
    if (changes.isEmpty()) return true;
    auto bytes = rewriteMapSpans(document().originalBytes(), 0, changes);
    if (!bytes) return bytes.error();
    auto parsed = MapDocument::parse(bytes.value());
    if (!parsed) return parsed.error();
    if (parsed.value().entities().size() != document().entities().size())
        return invalid("无法重新读取贴图结果。");
    for (int row : owners)
        if (parsed.value().entities()[row].region != MapRegion::Known)
            return invalid("无法重新读取贴图结果。");
    auto next = current_;
    next.document = parsed.value();
    publish(std::move(next), nextId_, "edit_brush");
    return true;
}
Result<bool> MapDraft::paintFacesWithWadField(quint64 expected, const QList<SurfaceEdit>& edits, const PairEdit& wad) {
    auto staged = forkForBrushEdit();
    auto painted = staged->paintFaces(expected, edits);
    if (!painted) return painted.error();
    auto attached = staged->apply(staged->revision(), {wad});
    if (!attached) return attached.error();
    publish(std::move(staged->current_), staged->nextId_, "edit_brush");
    return true;
}
Result<int> MapDraft::replaceTexture(quint64 expectedRevision, const QString& from, const QString& to) {
    if (!validBrushTexture(from) || !validBrushTexture(to))
        return invalid("请填写有效的原纹理名和新纹理名。");
    QList<SurfaceEdit> edits;
    const auto& entities = document().entities();
    for (int row = 0; row < entities.size(); ++row) {
        const auto& brushes = entities[row].brushes;
        for (int b = 0; b < brushes.size(); ++b)
            for (int f = 0; f < brushes[b].faces.size(); ++f) {
                const auto name = display(brushes[b].faces[f].texture);
                if (name != to && name.compare(from, Qt::CaseInsensitive) == 0)
                    edits.append({{entityIdAt(row), b, f}, to, {}});
            }
    }
    auto result = paintFaces(expectedRevision, edits);
    if (!result) return result.error();
    return int(edits.size());
}
Result<std::pair<int, int>> MapDraft::convertBrush(int id, int index, const QString& dest) {
    auto result = convertBrushes({{id, index}}, dest);
    if (!result)
        return result.error();
    return *result.value().cbegin();
}
Result<BrushKeys> MapDraft::convertBrushes(const BrushKeys& selected, const QString& dest) {
    if (rootLocked_ || selected.isEmpty())
        return invalid("请选择可编辑的固体。");
    const bool toWorld = dest == "worldspawn";
    if (!toWorld && !bindableBrushClasses().contains(dest))
        return invalid("请选择有效的固体实体类。");
    int world = -1;
    for (int id : current_.entityIds) {
        if (firstValue(id, "classname") != "worldspawn")
            continue;
        if (world != -1)
            return invalid("地图有多个 worldspawn。");
        world = id;
    }
    const auto& doc = document();
    if (world < 0 || doc.entities()[rowOfEntity(world)].region != MapRegion::Known)
        return invalid("无法读取 worldspawn。");

    QHash<int, int> counts;
    for (const auto& [id, index] : selected) {
        if (!editable(id))
            return invalid("请选择当前地图中的固体。");
        const auto& owner = doc.entities()[rowOfEntity(id)];
        if (owner.region != MapRegion::Known || index < 0 || index >= owner.brushes.size() ||
            owner.brushes[index].region != MapRegion::Known)
            return invalid("请选择完整的固体。");
        ++counts[id];
    }
    if (counts.size() == 1) {
        if (toWorld && counts.contains(world))
            return invalid("选区已经属于地图固体。");
        if (!toWorld && !counts.contains(world))
            return invalid("所选固体已属于同一个实体。");
    }

    const auto& worldspawn = doc.entities()[rowOfEntity(world)];
    const int target = toWorld ? world : nextEntityId_;
    const int firstIndex = toWorld ? int(worldspawn.brushes.size()) : 0;
    auto next = current_;
    auto pairCounter = nextId_;
    MapReplacements changes;
    QList<MapSpan> moved;
    const QUuid newGroup = !toWorld && selected.size() > 1 ? QUuid::createUuid() : QUuid{};
    auto movedBytes = [&](MapSpan span) {
        auto bytes = doc.view(span).toByteArray();
        return newGroup.isNull() ? bytes : withBrushGroup(std::move(bytes), newGroup);
    };
    QSet<int> removedOwners;
    BrushKeys result;
    QByteArray insertion = toWorld ? QByteArray("\n") : "\n{\n\"classname\" \"" + dest.toLatin1() + "\"\n";
    // Iterate in source order so the new brush indexes are independent of click order.
    for (int row = 0; row < doc.entities().size(); ++row) {
        const int id = entityIdAt(row);
        if (!counts.contains(id))
            continue;
        const auto& owner = doc.entities()[row];
        const bool removeOwner = id != world && counts.value(id) == owner.brushes.size();
        for (int i = 0; i < owner.brushes.size(); ++i) {
            if (!selected.contains({id, i}))
                continue;
            if (toWorld && id == world) {
                result.insert({id, i});
                continue;
            }
            const auto span = owner.brushes[i].span;
            result.insert({target, firstIndex + int(moved.size())});
            moved.append(span);
            insertion.append(movedBytes(span));
            insertion += '\n';
            if (!removeOwner)
                changes.insert(span.begin, {span, {}});
        }
        if (removeOwner) {
            removedOwners.insert(id);
            changes.insert(owner.span.begin, {owner.span, {}});
        }
    }
    // Remove from the end to keep surviving entity and field IDs in their original rows.
    for (int row = int(next.entityIds.size()) - 1; row >= 0; --row) {
        if (removedOwners.contains(next.entityIds[row])) {
            next.entityIds.removeAt(row);
            next.ids.removeAt(row);
        }
    }
    if (!toWorld) {
        insertion += "}\n";
        next.entityIds.append(target);
        next.ids.append(QList<PairId>{pairCounter++});
    }
    auto at = toWorld ? worldspawn.span.end - 1 : doc.originalBytes().size();
    changes.insert(at, {{at, at}, insertion});
    auto bytes = rewriteMapSpans(doc.originalBytes(), 0, changes);
    if (!bytes)
        return bytes.error();
    auto parsed = MapDocument::parse(bytes.value());
    if (!parsed || parsed.value().entities().size() != next.entityIds.size() ||
        parsed.value().diagnostics().size() != doc.diagnostics().size())
        return invalid("转换后的地图无法完整读取。");
    const auto& owner = parsed.value().entities()[next.entityIds.indexOf(target)];
    if (owner.region != MapRegion::Known || owner.brushes.size() != firstIndex + moved.size())
        return invalid("转换后的实体无法完整读取。");
    for (int i = 0; i < moved.size(); ++i)
        if (parsed.value().view(owner.brushes[firstIndex + i].span) != movedBytes(moved[i]))
            return invalid("转换后的固体与原固体不一致。");
    next.document = parsed.value();
    if (!toWorld)
        ++nextEntityId_;
    publish(std::move(next), pairCounter, "convert_brush");
    return result;
}
// A compiler can identify a brush even when its faces cannot form a mesh.
Result<bool> MapDraft::repairBrushSource(int id, int index, const QByteArray& replacement) {
    const int row = rowOfEntity(id);
    if (rootLocked_ || row < 0 || index < 0 || index >= document().entities()[row].brushes.size())
        return invalid("无法确认源固体。");
    const auto& owner = document().entities()[row];
    const auto span = owner.brushes[index].span;
    if (span.end >= owner.span.end || !document().view(span).endsWith('}'))
        return invalid("固体缺少可靠的结束边界。");
    for (const auto& issue : document().diagnostics()) {
        if (issue.code.startsWith("map.unclosed") && issue.span.begin < owner.span.end &&
            issue.span.end > owner.span.begin)
            return invalid("实体括号、注释或引号未闭合，无法安全修改固体。");
    }
    if (!replacement.isEmpty()) {
        auto sample = MapDocument::parse("{\n" + replacement + "\n}");
        if (!sample || sample.value().region() != MapRegion::Known || sample.value().entities().size() != 1 ||
            sample.value().entities().first().brushes.size() != 1 ||
            sample.value().view(sample.value().entities().first().brushes.first().span) != replacement)
            return invalid("请输入一个完整固体，只包含包围它的花括号和有效的面。");
    }
    auto bytes = document().originalBytes();
    bytes.replace(span.begin, span.end - span.begin, replacement);
    auto parsed = MapDocument::parse(bytes);
    if (!parsed || parsed.value().entities().size() != document().entities().size() ||
        parsed.value().entities()[row].brushes.size() != owner.brushes.size() - int(replacement.isEmpty()) ||
        parsed.value().entities()[row].pairs.size() != owner.pairs.size())
        return invalid("修改后实体或固体边界发生变化。");
    auto next = current_;
    next.document = parsed.value();
    publish(std::move(next), nextId_, "edit_brush");
    return true;
}
Result<bool> MapDraft::removeBrush(int entityId, int index) {
    if (index < 0)
        return invalid("请选择一个固体。");
    return patchBrush(entityId, index, {});
}
Result<bool> MapDraft::moveBrush(int id, int index, const Point& delta) {
    return transformBrush(id, index, {0, 0, 0}, {1, 1, 1}, delta);
}
Result<bool> MapDraft::transformBrush(int id, int index, const Point& anchor, const Point& scale,
                                      const Point& delta, const QString& newTexture) {
    if (!newTexture.isEmpty() && !validBrushTexture(newTexture))
        return invalid("纹理名无效。");
    for (const auto factor : scale)
        if (!std::isfinite(factor) || factor <= 0)
            return invalid("尺寸必须为正数。");
    int row = rowOfEntity(id);
    if (!editable(id) || index < 0 || index >= document().entities()[row].brushes.size())
        return invalid("请选择一个固体。");
    const auto& brush = document().entities()[row].brushes[index];
    if (brush.region != MapRegion::Known)
        return invalid("无法移动未解析的固体。");
    auto bytes = document().view(brush.span).toByteArray();
    for (auto it = brush.faces.crbegin(); it != brush.faces.crend(); ++it) {
        if (!newTexture.isEmpty())
            bytes.replace(it->texture.begin - brush.span.begin, it->texture.end - it->texture.begin,
                          newTexture.toLatin1());
        auto start = it->span.begin - brush.span.begin;
        for (auto p : it->points) {
            for (int axis = 0; axis < 3; ++axis) {
                p[axis] = anchor[axis] + (p[axis] - anchor[axis]) * scale[axis] + delta[axis];
                if (!std::isfinite(p[axis]) || std::abs(p[axis]) > 32769)
                    return invalid("移动超出了坐标范围。");
            }
            const auto a = bytes.indexOf('(', start), b = bytes.indexOf(')', a);
            if (a < 0 || b < a)
                return invalid("面坐标无效。");
            const auto replacement = point(p);
            bytes.replace(a, b - a + 1, replacement);
            start = a + replacement.size();
        }
    }
    return patchBrush(id, index, bytes);
}
Result<bool> MapDraft::patchBrush(int id, int index, const QByteArray& replacement, int extraBrushes, int replaceCount) {
    if (!editable(id))
        return invalid("需要一个有效的实体。");
    const auto row = rowOfEntity(id);
    const auto& entity = document().entities()[row];
    if (entity.region != MapRegion::Known || index >= entity.brushes.size() || replaceCount<1 ||
        (index>=0 && replaceCount>entity.brushes.size()-index))
        return invalid("无法编辑未解析的实体。");
    auto parseEdit = [&]() {
        if (index<0) return appendMapBrushes(document(),row,replacement);
        auto bytes = document().originalBytes();
        auto span = entity.brushes[index].span;
        bytes.replace(span.begin, entity.brushes[index+replaceCount-1].span.end-span.begin, replacement);
        return MapDocument::parse(bytes);
    };
    auto parsed = parseEdit();
    if (!parsed)
        return parsed.error();
    const auto count = entity.brushes.size() + extraBrushes +
                      (index < 0               ? 1
                       : replacement.isEmpty() ? -1
                                               : 0);
    if (parsed.value().entities().size() != document().entities().size() ||
        parsed.value().entities()[row].region != MapRegion::Known ||
        parsed.value().entities()[row].brushes.size() != count)
        return invalid("固体改动无法重新读取。");
    auto next = current_;
    next.document = parsed.value();
    publish(std::move(next), nextId_, "edit_brush");
    return true;
}
} // namespace gams
