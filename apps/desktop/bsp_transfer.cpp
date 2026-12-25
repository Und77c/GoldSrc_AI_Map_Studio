#include "bsp_transfer.h"
#include "brush_clipboard.h"
#include "core/bsp_core/bsp.h"
#include "core/bsp_core/visibility.h"
#include "core/wad_core/archive.h"
#include "services/qa/qa.h"
#include "ui_language.h"
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace gams {
// Keep graph keys byte-exact for references and copying. Decode UTF-8 only for display and search.
QString bspDisplayField(const QString& value) {
    const auto bytes = value.toLatin1();
    return bytes.isValidUtf8() && QString::fromLatin1(bytes) == value ? QString::fromUtf8(bytes) : value;
}

namespace {
using V = QVector3D;
float scalar(const char* p) { return std::bit_cast<float>(qFromLittleEndian<quint32>(p)); }
V vectorAt(const char* p) { return {scalar(p), scalar(p + 4), scalar(p + 8)}; }
bool inRange(V p) {
    for (int i = 0; i < 3; ++i)
        if (!std::isfinite(p[i]) || std::abs(p[i]) > 32768)
            return false;
    return true;
}
QByteArray number(double x) { return QByteArray::number(x, 'g', 10); }
QByteArray xyz(V p) { return number(p.x()) + ' ' + number(p.y()) + ' ' + number(p.z()); }

// Hull 0 partitions the unexpanded model into solid and empty cells. Render faces
// alone can omit touching faces, and an invisible trigger may have no faces at all.
QList<SceneBrush> solidCells(const QByteArray& bytes, const Bsp& bsp, const char* model, V shift,
                             const SceneBrush& rendered, bool trigger, int& budget) {
    const auto root = qFromLittleEndian<int>(model + 36);
    if (root < 0 || budget <= 0)
        return {};
    const V expectedLow = vectorAt(model) + shift, expectedHigh = vectorAt(model + 12) + shift;
    if (!inRange(expectedLow) || !inRange(expectedHigh))
        return {};
    for (int i = 0; i < 3; ++i)
        if (expectedLow[i] >= expectedHigh[i])
            return {};
    QList<SceneBrush> result;
    QList<BrushPlane> planes;
    V low(65536, 65536, 65536), high = -low;
    auto build = [&] {
        const auto n = int(planes.size());
        budget -= n * (n + int(rendered.faces.size()));
        if (budget < 0 || n < 4 || result.size() >= 128)
            return false;
        QList<BrushPolygon> polygons;
        for (const auto& plane : std::as_const(planes))
            polygons.append({plane.inward, plane.distance, {}});
        SceneBrush cell{};
        cell.entity = rendered.entity;
        cell.index = int(result.size());
        if (!meshBspCell(polygons, cell.low, cell.high) || !inRange(cell.low) || !inRange(cell.high))
            return false;
        for (int i = 0; i < 3; ++i) {
            if (cell.high[i] - cell.low[i] < .001f)
                return false;
            low[i] = std::min(low[i], cell.low[i]);
            high[i] = std::max(high[i], cell.high[i]);
        }
        for (const auto& polygon : polygons) {
            BrushSurface surface;
            surface.inward = polygon.inward;
            surface.distance = polygon.distance;
            surface.vertices = polygon.vertices;
            surface.texture = trigger ? "AAATRIGGER" : "NULL";
            const auto basis = classicTextureBasis(surface.inward);
            surface.u = basis[0];
            surface.v = basis[1];
            // Use the closest coplanar fragment for the material and Valve 220 axes.
            float best = std::numeric_limits<float>::max();
            for (const auto& face : rendered.faces) {
                if (face.texture.isEmpty() || (face.inward - surface.inward).lengthSquared() > .000001f ||
                    std::abs(face.distance - surface.distance) > .05f)
                    continue;
                const auto score = (face.vertices.first() - (cell.low + cell.high) * .5f).lengthSquared();
                if (score >= best)
                    continue;
                best = score;
                surface.texture = face.texture;
                surface.u = face.u;
                surface.v = face.v;
                surface.shift = face.shift;
            }
            cell.faces.append(std::move(surface));
        }
        result.append(std::move(cell));
        return true;
    };
    // inspectBsp has checked indices. Bound traversal separately for shared subtrees.
    int remaining = 4096;
    auto walk = [&](auto&& self, int node, int depth) -> bool {
        if (--remaining < 0 || --budget < 0 || depth > 64)
            return false;
        if (node < 0) {
            const auto leaf = -1LL - node;
            if (leaf >= bsp.lumps[10].count)
                return false;
            const int contents = qFromLittleEndian<int>(bytes.constData() + bsp.lumps[10].offset + 28 * leaf);
            return contents == -2 ? build() : contents == -1;
        }
        if (node >= bsp.lumps[5].count)
            return false;
        const auto* split = bytes.constData() + bsp.lumps[5].offset + 24LL * node;
        const auto index = qFromLittleEndian<int>(split);
        if (index < 0 || index >= bsp.lumps[1].count)
            return false;
        const auto* p = bytes.constData() + bsp.lumps[1].offset + 20LL * index;
        V normal = vectorAt(p);
        const float len = normal.length();
        if (!std::isfinite(len) || len < .99f || len > 1.01f || !std::isfinite(scalar(p + 12)))
            return false;
        normal /= len;
        float distance = scalar(p + 12) / len + V::dotProduct(normal, shift);
        if (std::abs(distance) > 65536)
            return false;
        for (int side = 0; side < 2; ++side) {
            const int child = qFromLittleEndian<qint16>(split + 4 + 2 * side);
            auto previous = planes;
            auto parallel = std::find_if(planes.begin(), planes.end(), [&](const auto& f) {
                return (f.inward - normal).lengthSquared() < 1e-12f;
            });
            if (parallel == planes.end())
                planes.append({normal, distance});
            else
                parallel->distance = std::max(parallel->distance, distance);
            if (!self(self, child, depth + 1))
                return false;
            planes = std::move(previous);
            normal = -normal;
            distance = -distance;
        }
        return true;
    };
    if (!walk(walk, root, 0) || result.isEmpty())
        return {};
    // Some compilers pad the model bounds by one unit. Bounds never supply geometry.
    for (int i = 0; i < 3; ++i)
        if (std::abs(low[i] - expectedLow[i]) > 1.05f || std::abs(high[i] - expectedHigh[i]) > 1.05f)
            return {};
    return result;
}

// Only accept a single closed convex shell. A concave model must never silently become its convex hull.
QByteArray convexBrush(const SceneBrush& model) {
    if (model.faces.size() < 4 || model.faces.size() > 128)
        return {};
    QByteArray out = "{\n";
    QList<float> areas;
    for (const auto& face : model.faces) {
        const auto& vertices = face.vertices;
        if (vertices.size() < 3 || vertices.size() > 256 || face.texture.isEmpty() ||
            face.texture.contains('"') || face.texture.contains('\n') || face.texture.contains('\r'))
            return {};
        V a = vertices.first(), b, c;
        float area = 0, best = 0;
        for (int i = 2; i < vertices.size(); ++i) {
            const float signedArea =
                V::dotProduct(V::crossProduct(vertices[i - 1] - a, vertices[i] - a), face.inward);
            area += signedArea;
            if (std::abs(signedArea) > best) {
                best = std::abs(signedArea);
                b = vertices[i - 1];
                c = vertices[i];
                if (signedArea < 0)
                    std::swap(b, c);
            }
        }
        if (best < 0.001f || V::dotProduct(V::normal(a, b, c), face.inward) < 0.99999f)
            return {};
        for (const auto& other : model.faces) {
            if (&other != &face && (other.inward - face.inward).lengthSquared() < 1e-10f &&
                std::abs(other.distance - face.distance) < 0.01f)
                return {};
            for (auto point : other.vertices) {
                const auto side = V::dotProduct(point - a, face.inward);
                if (side < -0.01f || (&other == &face && side > 0.01f))
                    return {};
            }
        }
        areas.append(std::abs(area));
        const auto u = face.u.length(), v = face.v.length();
        if (!(u > 0 && v > 0 && std::isfinite(u) && std::isfinite(v)))
            return {};
        out += "( " + xyz(a) + " ) ( " + xyz(b) + " ) ( " + xyz(c) + " ) \"" + face.texture.toLatin1() +
               "\" [ " + xyz(face.u / u) + ' ' + number(face.shift.x()) + " ] [ " + xyz(face.v / v) + ' ' +
               number(face.shift.y()) + " ] 0 " + number(1. / u) + ' ' + number(1. / v) + '\n';
    }
    out += "}\n";
    // Re-mesh the MAP planes and compare each polygon, catching missing, clipped and split surfaces.
    auto parsed = MapDocument::parse("{\n" + out + "}\n");
    if (!parsed || parsed.value().region() != MapRegion::Known || parsed.value().entities().size() != 1 ||
        parsed.value().entities().first().brushes.size() != 1)
        return {};
    QList<BrushPolygon> mesh;
    V low, high;
    if (!meshBrushPlanes(parsed.value().entities().first().brushes.first(), mesh, low, high) ||
        mesh.size() != areas.size())
        return {};
    for (int i = 0; i < mesh.size(); ++i) {
        const auto& p = mesh[i].vertices;
        float area = 0;
        for (int j = 2; j < p.size(); ++j)
            area += V::crossProduct(p[j - 1] - p[0], p[j] - p[0]).length();
        if (std::abs(area - areas[i]) > std::max(0.01f, area * 0.0005f))
            return {};
        const auto& original = model.faces[i].vertices;
        for (const auto corner : p)
            if (std::none_of(original.begin(), original.end(),
                             [&](V v) { return (v - corner).lengthSquared() <= 0.0001f; }))
                return {};
    }
    return out;
}
} // namespace

Result<BspSource> BspSource::read(const QString& path) {
    const auto bytes = readBspBytes(path);
    if (!bytes)
        return bytes.error();
    const auto checked = inspectBsp(bytes.value());
    if (!checked)
        return checked.error();
    const auto& bsp = checked.value();
    auto fail = [&](QString message) { return Error{"bsp.open", message, path}; };
    if (!bsp.lumps[14].count || bsp.entityRecords.isEmpty() ||
        bsp.entityRecords.first().classname.compare("worldspawn", Qt::CaseInsensitive))
        return fail(uiText("BSP 缺少世界模型或 worldspawn。"));
    BspSource source;
    source.graph = describeEntities(bsp);
    source.lumpRows = describeLumps(bsp);
    // All lump ranges, record indices and signed surfedges were checked by inspectBsp.
    auto at = [&](int lump, qint64 offset) {
        return bytes.value().constData() + bsp.lumps[lump].offset + offset;
    };
    if (!bsp.pvs.compressed.isEmpty() && bsp.lumps[5].count && bsp.lumps[1].count) {
        source.visibility = {bsp.pvs, QByteArray(at(5,0),bsp.lumps[5].length),
                             QByteArray(at(1,0),bsp.lumps[1].length), qFromLittleEndian<int>(at(14,36))};
    }
    auto& textures = source.textures;
    for (const auto& field : bsp.entityRecords.first().fields) {
        if (field.key.compare("wad", Qt::CaseInsensitive))
            continue;
        for (auto ref : field.value.split(';', Qt::SkipEmptyParts)) {
            const auto name = ref.trimmed().replace('\\', '/').section('/', -1);
            if (name.endsWith(".wad", Qt::CaseInsensitive) && !name.contains(':') &&
                textures.wadNames.size() < 256 && !textures.wadNames.contains(name, Qt::CaseInsensitive))
                textures.wadNames << name;
        }
    }
    for (int slot = 0; slot < bsp.textureBySlot.size(); ++slot) {
        const int id = bsp.textureBySlot[slot];
        if (id < 0)
            continue;
        const auto& texture = bsp.textures[id];
        const auto name = texture.name.toUpper();
        if (name.isEmpty() || textures.images.contains(name))
            continue;
        const QSize size(texture.width, texture.height);
        textures.sizes.insert(name, size);
        if (!texture.embedded || !textures.accepts(name, size))
            continue;
        const int offset = qFromLittleEndian<int>(at(2, 4LL + 4LL * slot));
        const auto image = wad::decodeMip(QByteArrayView(at(2, offset), bsp.lumps[2].length - offset));
        if (image)
            textures.insert(name, image.value());
    }
    int corners = 0, faces = 0, cellBudget = 2000000;
    for (int row = 0; row < bsp.entityRecords.size(); ++row) {
        const auto& entity = bsp.entityRecords[row];
        int model = row ? -1 : 0;
        std::optional<V> origin;
        for (const auto& field : entity.fields) {
            if (row && field.key == "targetname" && !field.value.isEmpty())
                source.scene.entityLabels.insert(row, bspDisplayField(field.value));
            if (field.key == "origin")
                origin = parseBspOrigin(field.value);
            if (row && field.key == "model" && field.value.startsWith('*'))
                model = field.value.mid(1).toInt();
        }
        if (origin && !inRange(*origin))
            origin.reset();
        if (model < 0) {
            if (origin)
                source.scene.points.append(ScenePoint{row, *origin, entity.classname});
            continue;
        }
        const V shift = origin.value_or(V{});
        const char* m = at(14, 64LL * model);
        const int start = qFromLittleEndian<int>(m + 56), count = qFromLittleEndian<int>(m + 60);
        if ((faces += count) > 200000)
            return fail(uiText("BSP 超出预览大小限制。"));
        SceneBrush solid{};
        solid.entity = row;
        solid.low = V(32768, 32768, 32768);
        solid.high = -solid.low;
        for (int i = 0; i < count; ++i) {
            const char* f = at(7, 20LL * (start + i));
            const char* plane = at(1, 20LL * qFromLittleEndian<quint16>(f));
            const char* tex = at(6, 40LL * qFromLittleEndian<qint16>(f + 10));
            const int first = qFromLittleEndian<int>(f + 4), n = qFromLittleEndian<qint16>(f + 8);
            if ((corners += n) > 2000000)
                return fail(uiText("BSP 超出预览大小限制。"));
            BrushSurface surface;
            surface.inward = vectorAt(plane).normalized() * (qFromLittleEndian<quint16>(f + 2) ? 1.f : -1.f);
            surface.u = vectorAt(tex);
            surface.v = vectorAt(tex + 16);
            surface.shift = {scalar(tex + 12) - V::dotProduct(surface.u, shift),
                             scalar(tex + 28) - V::dotProduct(surface.v, shift)};
            const int texture = bsp.textureBySlot.at(qFromLittleEndian<int>(tex + 32));
            if (texture >= 0)
                surface.texture = bsp.textures.at(texture).name;
            for (int j = 0; j < n; ++j) {
                const int edge = qFromLittleEndian<int>(at(13, 4LL * (first + j)));
                const int vertex =
                    qFromLittleEndian<quint16>(at(12, 4LL * std::abs(edge) + (edge < 0 ? 2 : 0)));
                const V point = vectorAt(at(3, 12LL * vertex)) + shift;
                if (!inRange(point))
                    return fail(uiText("BSP 坐标超出编辑范围。"));
                for (int axis = 0; axis < 3; ++axis) {
                    solid.low[axis] = std::min(solid.low[axis], point[axis]);
                    solid.high[axis] = std::max(solid.high[axis], point[axis]);
                }
                surface.vertices.append(point);
            }
            surface.distance = V::dotProduct(surface.inward, surface.vertices.first());
            // The cached Vulkan pass culls back faces by winding, unlike the streamed plane test.
            const auto a = surface.vertices.first();
            for (int j = 2; j < n; ++j) {
                const auto normal = V::crossProduct(surface.vertices[j - 1] - a, surface.vertices[j] - a);
                const auto side = V::dotProduct(normal, surface.inward);
                if (std::abs(side) < 0.0001f)
                    continue;
                if (side < 0)
                    std::reverse(surface.vertices.begin(), surface.vertices.end());
                break;
            }
            solid.faces.append(std::move(surface));
        }
        if (row > 0) {
            const bool trigger = entity.classname.startsWith("trigger_", Qt::CaseInsensitive);
            auto cells = solidCells(bytes.value(), bsp, m, shift, solid, trigger, cellBudget);
            if (!cells.isEmpty()) {
                if (!count) {
                    for (const auto& cell : std::as_const(cells)) {
                        solid.faces += cell.faces;
                        for (int a = 0; a < 3; ++a) {
                            solid.low[a] = std::min(solid.low[a], cell.low[a]);
                            solid.high[a] = std::max(solid.high[a], cell.high[a]);
                        }
                    }
                }
                source.cells.insert(row, std::move(cells));
            } else if (!count && trigger) {
                solid.low = vectorAt(m) + shift;
                solid.high = vectorAt(m + 12) + shift;
                bool valid = inRange(solid.low) && inRange(solid.high);
                for (int a = 0; a < 3; ++a)
                    valid = valid && solid.low[a] < solid.high[a];
                if (!valid)
                    continue;
            }
            if (trigger) {
                solid.displayGroups = TriggerGroup;
                solid.renderMode = 2;
                solid.renderAmount = 144;
            }
        }
        if (!solid.faces.isEmpty() || (solid.displayGroups & TriggerGroup))
            source.scene.brushes.append(std::move(solid));
    }
    return source;
}

Result<BrushClipboard> bspAssembly(const QJsonArray& records, const QList<int>& rows, const BrushScene* scene,
                                   const BspCells* cells) {
    QByteArray raw = "{\n\"classname\" \"worldspawn\"\n}\n";
    for (int row : rows) {
        auto fail = [&](QString message) {
            return Error{"bsp.copy", QString("#%1 · ").arg(row) + message, "BSP"};
        };
        const auto record = records.at(row).toObject();
        if (record.value("classname").toString().trimmed().compare("worldspawn", Qt::CaseInsensitive) == 0)
            return fail(uiText("worldspawn 是整张地图的设置，不能复制。"));
        raw += "{\n";
        const auto type = record.value("classname").toString().toLower();
        const bool mayTranslate = type.startsWith("trigger_") || type == "func_door" ||
                                  type == "func_illusionary" || type == "func_wall";
        bool inlineModel = false, origin = false;
        qsizetype originStart = 0, originLength = 0;
        for (const auto& entry : record.value("pairs").toArray()) {
            const auto pair = entry.toArray();
            const auto key = pair.at(0).toString(), value = pair.at(1).toString();
            // inspectBsp uses Latin-1 as a reversible byte mapping, including for UTF-8 input.
            for (const auto& token : {key, value})
                if (token.contains('"') || token.contains('\n') || token.contains('\r') ||
                    token.contains(QChar::Null) || QString::fromLatin1(token.toLatin1()) != token)
                    return fail(uiText("实体字段无法安全写入 MAP。"));
            if (key.trimmed().compare("model", Qt::CaseInsensitive) == 0 && value.trimmed().startsWith('*')) {
                if (inlineModel || key != "model" || !value.startsWith('*'))
                    return fail(uiText("实体字段无法安全写入 MAP。"));
                inlineModel = true;
                continue;
            }
            if (key == "origin") {
                const auto point = parseBspOrigin(value);
                if (origin || !point || !inRange(*point))
                    return fail(uiText("点实体需要唯一的有效 origin。"));
                origin = true;
                originStart = raw.size();
            }
            raw += '"' + key.toLatin1() + "\" \"" + value.toLatin1() + "\"\n";
            if (key == "origin")
                originLength = raw.size() - originStart;
        }
        if (inlineModel) {
            QByteArray brush;
            if (origin && !mayTranslate)
                return fail(uiText("无法验证固体的完整形状，未复制。"));
            // A closed visible component alone can omit other, invisible parts of the same entity.
            const auto parts = cells ? cells->value(row) : QList<SceneBrush>{};
            if (scene && parts.size() <= 1) {
                for (const auto& model : scene->brushes)
                    if (model.entity == row) {
                        brush = convexBrush(model);
                        break;
                    }
            }
            if (brush.isEmpty()) {
                for (const auto& cell : parts) {
                    const auto part = convexBrush(cell);
                    if (part.isEmpty()) {
                        brush.clear();
                        break;
                    }
                    brush += part;
                }
            }
            if (brush.isEmpty())
                return fail(uiText("无法验证固体的完整形状，未复制。"));
            if (origin)
                raw.remove(originStart, originLength);
            raw += brush;
        } else if (!origin) {
            return fail(uiText("点实体需要唯一的有效 origin。"));
        }
        raw += "}\n";
    }
    return BrushClipboard::readAssembly(raw);
}

Result<QByteArray> bspSelection(const QJsonArray& records, const QList<int>& rows, const BrushScene* scene,
                                const BspCells* cells) {
    const auto validated = bspAssembly(records, rows, scene, cells);
    if (!validated)
        return validated.error();
    return validated.value().bytes();
}
} // namespace gams
