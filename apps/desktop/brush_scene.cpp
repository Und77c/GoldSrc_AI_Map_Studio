#include "ui_language.h"
#include "brush_scene.h"
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace gams {
void BrushSurface::setTextureMapping(const MapFace& face) {
    const auto uv = textureVectors(face, inward);
    for (int i = 0; i < 3; ++i) {
        u[i] = float(uv[0][i]);
        v[i] = float(uv[1][i]);
    }
    shift = {face.shift[0], face.shift[1]};
}
int textureDisplayGroup(const QString& name) {
    if(name=="NODRAW" || name=="NULL") return NoDrawGroup;
    if(name=="HINT" || name=="SKIP") return HintGroup;
    if(name=="CLIP" || name=="PLAYERCLIP" || name=="MONSTERCLIP") return ClipGroup;
    if(name=="AAATRIGGER" || name=="TRIGGER") return TriggerGroup;
    return 0;
}
bool SceneBrush::mesh(const MapDocument& doc, const MapBrush& brush, SceneBrush& solid,
                      const QString& classname) {
    if (brush.region != MapRegion::Known || brush.faces.size() < 4 || brush.faces.size() > 128)
        return false;
    solid.sourceDigest = doc.sha256();
    const auto raw = doc.view(brush.span);
    constexpr QByteArrayView tag("{ // GAMS-GROUP ");
    if (raw.startsWith(tag)) {
        const auto end = raw.first(std::min<qsizetype>(raw.size(), tag.size() + 38)).indexOf('\n');
        if (end >= tag.size()) {
            const auto value = raw.sliced(tag.size(), end - tag.size()).trimmed();
            if (value.size() == 36)
                solid.group = QUuid::fromString(QString::fromLatin1(value));
        }
    }
    QList<BrushPolygon> polygons;
    if (!meshBrushPlanes(brush, polygons, solid.low, solid.high)) return false;
    for (qsizetype i = 0; i < polygons.size(); ++i) {
        auto& polygon = polygons[i];
        const auto& face = brush.faces[i];
        solid.faces.append({polygon.inward, polygon.distance, std::move(polygon.vertices),
                            QString::fromLatin1(doc.view(face.texture))});
        solid.faces.last().setTextureMapping(face);
    }
    bool noDraw = true, clip = true, hint = false, hintOrSkip = true, trigger = true;
    for (const auto& surface : solid.faces) {
        const auto name = surface.texture.toUpper();
        noDraw &= name == "NULL" || name == "NODRAW";
        clip &= name == "CLIP" || name == "PLAYERCLIP" || name == "MONSTERCLIP";
        hint |= name == "HINT";
        hintOrSkip &= name == "HINT" || name == "SKIP";
        trigger &= name == "AAATRIGGER" || name == "TRIGGER";
    }
    solid.rebuildBevels();
    solid.displayGroups = (noDraw ? NoDrawGroup : 0) | (clip ? ClipGroup : 0) |
                          (hint && hintOrSkip ? HintGroup : 0) |
                          (trigger || classname.startsWith("trigger_", Qt::CaseInsensitive) ? TriggerGroup : 0);
    return true;
}
BrushScene BrushScene::build(const MapDraft& draft) {
    BrushScene scene;
    for (int row = 0; row < draft.document().entities().size(); ++row) {
        const int id = draft.entityIdAt(row);
        const auto& entity = draft.document().entities()[row];
        const auto classname = draft.firstValue(id, "classname");
        if (classname.compare("worldspawn", Qt::CaseInsensitive) != 0) {
            const auto name = draft.firstValue(id, "targetname");
            const auto type = classname.isEmpty() ? uiText("未知类别") : classname;
            scene.entityLabels.insert(id, name.isEmpty() ? type : QString("%1 (%2)").arg(type, name));
        }
        bool hasAmount = false;
        const int amount = draft.firstValue(id, "renderamt").toInt(&hasAmount);
        const int opacity = hasAmount ? qBound(0, amount, 255) : 255;
        const int mode = draft.firstValue(id, "rendermode").toInt();
        const int effect = draft.firstValue(id, "renderfx").toInt();
        for (int index = 0; index < entity.brushes.size(); ++index) {
            SceneBrush brush{id, index};
            brush.renderMode = mode;
            brush.renderAmount = opacity;
            brush.renderEffect = effect;
            if (SceneBrush::mesh(draft.document(), entity.brushes[index], brush, classname))
                scene.brushes << std::move(brush);
            else
                ++scene.omitted;
        }
        if (!entity.brushes.isEmpty())
            continue;
        const auto values = draft.firstValue(id, "origin").simplified().split(' ');
        if (values.size() != 3)
            continue;
        QVector3D position;
        bool valid = true;
        for (int i = 0; i < 3; ++i) {
            bool ok;
            position[i] = values[i].toFloat(&ok);
            valid &= ok && std::isfinite(position[i]) && std::abs(position[i]) <= 65535;
        }
        if (valid)
            scene.points << ScenePoint{id, position, classname, mode, opacity, effect};
    }
    return scene;
}
// The expanded brush also has planes formed by a brush edge and a box edge.
void SceneBrush::rebuildBevels() {
    axisAlignedBox = faces.size() == 6 && std::all_of(faces.cbegin(), faces.cend(), [](const BrushSurface& face) {
        const auto n = face.inward;
        return face.vertices.size() == 4 && (int(n.x() != 0) + int(n.y() != 0) + int(n.z() != 0) == 1);
    });
    bevels.clear();
    QVector3D interior;
    int vertices = 0;
    for (const auto& face : faces)
        for (auto v : face.vertices) {
            interior += v;
            ++vertices;
        }
    if (!vertices) return;
    interior /= float(vertices);
    for (const auto& face : faces) {
        for (int i = 0; i < face.vertices.size(); ++i) {
            const auto a = face.vertices[i];
            const auto edge = face.vertices[(i + 1) % face.vertices.size()] - a;
            for (int axis = 0; axis < 3; ++axis) {
                QVector3D unit;
                unit[axis] = 1;
                auto n = QVector3D::crossProduct(edge, unit).normalized();
                if (std::max({std::abs(n.x()), std::abs(n.y()), std::abs(n.z())}) >= .999999f || n.isNull())
                    continue;
                if (QVector3D::dotProduct(n, interior - a) < 0) n = -n;
                const float d = QVector3D::dotProduct(n, a);
                auto same = [&](const auto& plane) {
                    return (plane.inward - n).lengthSquared() < 1e-9f && std::abs(plane.distance - d) < .01f;
                };
                if (std::any_of(faces.cbegin(), faces.cend(), same) ||
                    std::any_of(bevels.cbegin(), bevels.cend(), same)) continue;
                auto inside = [&](const auto& f) {
                    return std::all_of(f.vertices.cbegin(), f.vertices.cend(), [&](auto v) {
                        return QVector3D::dotProduct(n, v) >= d - .001f;
                    });
                };
                if (std::all_of(faces.cbegin(), faces.cend(), inside)) bevels.append({n, d});
            }
        }
    }
}
bool BrushScene::blocksCamera(QVector3D eye, WalkerHull hull) const {
    return std::any_of(brushes.cbegin(), brushes.cend(), [&](const auto& b) { return b.overlapsWalker(eye, hull); });
}
} // namespace gams
