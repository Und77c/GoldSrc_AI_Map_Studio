#include "scene.h"
#include "bsp.h"
#include "core/wad_core/archive.h"
#include <QFile>
#include <QJsonArray>
#include <QPoint>
#include <QSet>
#include <QVector3D>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>

namespace gams {
namespace {
using V = QVector3D;
using View = QByteArrayView;
constexpr int atlasSize = 512;
constexpr qsizetype inputLimit = 256 * 1024 * 1024;
constexpr int maxCorners = 1000000;
Error invalid(QString reason) { return {"INVALID_SNAPSHOT", reason, "BSP preview"}; }
template <class T> T get(View bytes, qsizetype i) { return qFromLittleEndian<T>(bytes.data() + i); }
float fp(View b, qsizetype i) { return std::bit_cast<float>(get<quint32>(b, i)); }
V vec(View b, qsizetype i) { return {fp(b, i), fp(b, i + 4), fp(b, i + 8)}; }
bool finite(V v) { return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z()); }
V convert(V v) { return {-v.y(), v.z(), -v.x()}; }
QJsonArray xyz(V v) { return {v.x(), v.y(), v.z()}; }
QString name16(View data) {
    auto s = data.first(16);
    return QString::fromLatin1(s.first(s.indexOf('\0') < 0 ? 16 : s.indexOf('\0')));
}
QString base64(View data) { return QString::fromLatin1(data.toByteArray().toBase64()); }
struct WadEntry {
    QByteArray bytes;
};
Result<QHash<QString, WadEntry>> loadWads(const QStringList& paths, const QSet<QString>& wanted) {
    QHash<QString, WadEntry> found;
    qsizetype total = 0;
    for (const auto& path : paths) {
        auto file = readPreviewInput(path);
        if (!file)
            return file.error();
        const View b(file.value());
        auto entries = wad::directory(b);
        if (!entries)
            return invalid(entries.error().message + ": " + path);
        for (const auto& entry : entries.value()) {
            const QString key = entry.name.toUpper();
            if (!wanted.contains(key) || found.contains(key) || entry.type != 0x43 || entry.compression)
                continue;
            if (!entry.previewable())
                return invalid(entry.problem + ": " + key);
            total += entry.diskSize;
            if (total > 64 * 1024 * 1024)
                return invalid("WAD texture budget");
            found.insert(key, {b.sliced(entry.offset, entry.diskSize).toByteArray()});
        }
    }
    return found;
}
// Embedded mip ranges are validated by inspectBsp. WAD entries pass these same local range checks.
Result<QJsonObject> material(View tex, View pixels, qsizetype& budget) {
    int w = get<int>(tex, 16), h = get<int>(tex, 20);
    QString name = name16(tex);
    QJsonObject out{{"name", name}, {"w", w}, {"h", h}};
    if (pixels.empty())
        return out;
    auto validated = wad::inspectMip(pixels);
    if (!validated || validated.value().width != w || validated.value().height != h)
        return invalid("Invalid miptex pixels: " + name);
    const auto& mip = validated.value();
    budget += w * h;
    if (budget > 32 * 1024 * 1024)
        return invalid("Texture pixel budget");
    out["indices"] = base64(pixels.sliced(mip.offsets[0], w * h));
    out["palette"] = base64(pixels.sliced(mip.paletteOffset, 768));
    return out;
}
struct Atlas {
    QList<QByteArray> pages;
    int x = 0, y = 0, row = 0;
    QPoint insert(View samples, int w, int h) {
        if (x + w > atlasSize) {
            x = 0;
            y += row;
            row = 0;
        }
        if (pages.empty() || y + h > atlasSize) {
            pages.append(QByteArray(atlasSize * atlasSize * 3, '\xff'));
            x = y = row = 0;
        }
        QPoint at(x, y);
        for (int j = 0; j < h; ++j)
            memcpy(pages.last().data() + 3 * ((y + j) * atlasSize + x), samples.data() + 3 * j * w, 3 * w);
        x += w;
        row = std::max(row, h);
        return at;
    }
};
struct Surface {
    QByteArray pos, uv, uv2, indices;
};
void scalar(QByteArray& b, float f) {
    char buf[4];
    qToLittleEndian(std::bit_cast<quint32>(f), buf);
    b.append(buf, 4);
}
void index(QByteArray& b, int i) {
    char buf[4];
    qToLittleEndian(i, buf);
    b.append(buf, 4);
}
struct Corner {
    V p;
    float s, t;
};
float project(V p, View t, int off) {
    return float(double(p.x()) * fp(t, off) + double(p.y()) * fp(t, off + 4) + double(p.z()) * fp(t, off + 8) +
                 fp(t, off + 12));
}
} // namespace
Result<QByteArray> readPreviewInput(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > inputLimit)
        return invalid("Cannot read input: " + path);
    auto bytes = f.read(inputLimit + 1);
    if (bytes.size() != f.size() || bytes.size() > inputLimit || f.error() != QFileDevice::NoError)
        return invalid("Incomplete input: " + path);
    return bytes;
}
Result<QJsonObject> importScene(const QByteArray& data, const QStringList& wadPaths) {
    auto checked = inspectBsp(data);
    if (!checked)
        return checked.error();
    const auto& b = checked.value();
    std::array<View, 15> l;
    for (int i = 0; i < 15; ++i)
        l[i] = View(data).sliced(b.lumps[i].offset, b.lumps[i].length);
    auto count = [&](int id) { return b.lumps[id].count; };
    if (count(14) < 1 || count(14) > 4096 || count(7) > 150000 || count(1) > 131072 || count(5) > 131072 ||
        count(9) > 131072 || count(10) > 131072)
        return invalid("Scene record budget or missing world");
    QSet<QString> wanted;
    for (const auto& t : b.textures)
        if (!t.embedded)
            wanted.insert(t.name.toUpper());
    auto wads = loadWads(wadPaths, wanted);
    if (!wads)
        return wads.error();
    QJsonArray textures, planes, models, entities, surfaces, atlases, omissions;
    qsizetype pixelBudget = 0;
    int missing = 0, corners = 0, unlit = 0, extraStyles = 0, degenerate = 0;
    for (int i = 0; i < b.textureSlots; ++i) {
        int offset = get<int>(l[2], 4 + 4 * i);
        QJsonObject t{{"name", "<missing>"}, {"w", 16}, {"h", 16}};
        if (offset >= 0) {
            auto header = l[2].sliced(offset);
            View pixels;
            auto it = wads.value().constFind(name16(header).toUpper());
            if (get<quint32>(header, 24))
                pixels = header;
            else if (it != wads.value().constEnd())
                pixels = it->bytes;
            auto m = material(header, pixels, pixelBudget);
            if (!m)
                return m.error();
            t = m.value();
        }
        if (!t.contains("palette"))
            ++missing;
        textures.append(t);
    }
    for (int i = 0; i < count(1); ++i) {
        V n = vec(l[1], 20 * i);
        float dist = fp(l[1], 20 * i + 12);
        if (!finite(n) || !std::isfinite(dist) || n.lengthSquared() < 0.00001f)
            return invalid("Invalid plane");
        auto p = xyz(convert(n));
        p.append(dist);
        planes.append(p);
    }
    QList<V> translations(count(14), V());
    QSet<int> placed;
    int rotated = 0, unknownOrigins = 0, reused = 0;
    for (const auto& e : b.entityRecords) {
        QHash<QString, QString> fields;
        for (const auto& f : e.fields)
            fields.insert(f.key, f.value);
        V origin;
        bool hasOrigin = fields.contains("origin");
        if (hasOrigin) {
            auto parts = fields["origin"].simplified().split(' ');
            bool ok = parts.size() == 3;
            for (int i = 0; ok && i < 3; ++i)
                origin[i] = parts[i].toFloat(&ok);
            if (!ok || !finite(origin)) {
                hasOrigin = false;
                origin = {};
                ++unknownOrigins;
            }
        }
        int model = fields.value("model").startsWith('*') ? fields["model"].mid(1).toInt() : -1;
        const V instanceOrigin=origin;
        const bool validOrigin=!fields.contains("origin") || hasOrigin;
        if (model > 0) {
            if (!placed.contains(model))
                translations[model] = origin;
            else
                ++reused;
            placed.insert(model);
            if (fields.value("angles", "0 0 0") != "0 0 0" || fields.value("angle", "0") != "0")
                ++rotated;
            if (!hasOrigin) {
                origin = (vec(l[14], 64 * model) + vec(l[14], 64 * model + 12)) * 0.5f;
                hasOrigin = finite(origin);
            }
        }
        entities.append(QJsonObject{{"classname", e.classname},
                                    {"name", fields.value("targetname")},
                                    {"position", xyz(convert(origin))},
                                    {"located", hasOrigin},
                                    {"static_wall", e.classname=="func_wall" && fields.value("angles","0 0 0").simplified()=="0 0 0" &&
                                        fields.value("angle","0")=="0" && validOrigin},
                                    {"instance_origin", xyz(convert(instanceOrigin))},
                                    {"model", model}});
    }
    Atlas atlas;
    std::map<std::pair<int, int>, Surface> groups;
    QJsonArray faceStyles;
    for (int m = 0; m < count(14); ++m) {
        auto model = l[14].sliced(64 * m, 64);
        V low = vec(model, 0), high = vec(model, 12);
        if (!finite(low) || !finite(high) || !finite(vec(model, 24)))
            return invalid("Invalid model bounds/origin");
        QJsonArray heads;
        for (int h = 0; h < 4; ++h)
            heads.append(get<int>(model, 36 + 4 * h));
        models.append(QJsonObject{{"heads", heads},
                                  {"translation", xyz(convert(translations[m]))},
                                  {"bounds_a", xyz(convert(low))},
                                  {"bounds_b", xyz(convert(high))},
                                  {"origin", xyz(convert(vec(model, 24)))}});
        int first = get<int>(model, 56), end = first + get<int>(model, 60);
        for (int f = first; f < end; ++f) {
            auto face = l[7].sliced(20 * f, 20);
            int size = get<qint16>(face, 8), start = get<int>(face, 4);
            corners += size;
            if (corners > maxCorners)
                return invalid("Face traversal budget");
            auto tex = l[6].sliced(40 * get<qint16>(face, 10), 40);
            int slot = get<int>(tex, 32), light = get<int>(face, 16);
            auto desc = textures[slot].toObject();
            int w = desc["w"].toInt(), h = desc["h"].toInt();
            if (w <= 0 || h <= 0)
                return invalid("Texture dimensions");
            QList<Corner> poly;
            float minS = INFINITY, maxS = -INFINITY, minT = INFINITY, maxT = -INFINITY;
            for (int j = 0; j < size; ++j) {
                int edge = get<int>(l[13], 4LL * (start + j));
                int vertex = get<quint16>(l[12], 4LL * std::abs(qint64(edge)) + (edge < 0 ? 2 : 0));
                V p = vec(l[3], 12 * vertex);
                float s = project(p, tex, 0), t = project(p, tex, 16);
                if (!finite(p) || !std::isfinite(s) || !std::isfinite(t))
                    return invalid("Non-finite face vertex or UV");
                poly.append({convert(p + translations[m]), s, t});
                minS = std::min(minS, s);
                maxS = std::max(maxS, s);
                minT = std::min(minT, t);
                maxT = std::max(maxT, t);
            }
            double ls = std::floor(double(minS) / 16), lt = std::floor(double(minT) / 16);
            int page = -1;
            QPoint at;
            QJsonArray styles;
            int staticLayer = -1;
            for (int j = 0; !l[8].empty() && j < 4 && quint8(face[12 + j]) != 255; ++j) {
                int id = quint8(face[12 + j]);
                if (id == 0)
                    staticLayer = j;
                else
                    ++extraStyles;
                styles.append(id);
            }
            faceStyles.append(styles);
            if (light >= 0 && staticLayer >= 0) {
                double dx = std::ceil(double(maxS) / 16) - ls + 1, dy = std::ceil(double(maxT) / 16) - lt + 1;
                if (dx > atlasSize || dy > atlasSize)
                    return invalid("Lightmap face exceeds atlas");
                int nx = int(dx), ny = int(dy), span = 3 * nx * ny;
                at = atlas.insert(l[8].sliced(light + qint64(staticLayer) * span, span), nx, ny);
                page = int(atlas.pages.size()) - 1;
                if (page >= 64)
                    return invalid("Lightmap atlas budget");
            } else
                ++unlit;
            auto& group = groups[{slot, page}];
            int base = int(group.pos.size() / 12);
            for (auto c : poly) {
                for (int j = 0; j < 3; ++j)
                    scalar(group.pos, c.p[j]);
                scalar(group.uv, c.s / w);
                scalar(group.uv, c.t / h);
                scalar(group.uv2, float((c.s / 16.0 - ls + at.x() + 0.5) / atlasSize));
                scalar(group.uv2, float((c.t / 16.0 - lt + at.y() + 0.5) / atlasSize));
            }
            V normal = convert(vec(l[1], 20 * get<quint16>(face, 0)));
            if (get<quint16>(face, 2))
                normal = -normal;
            for (int j = 1; j + 1 < size; ++j) {
                auto cross = V::crossProduct(poly[j].p - poly[0].p, poly[j + 1].p - poly[0].p);
                float sign = V::dotProduct(normal, cross);
                if (!std::isfinite(sign))
                    return invalid("Invalid triangle");
                if (std::abs(sign) < 1e-8f) {
                    ++degenerate;
                    continue;
                }
                index(group.indices, base);
                index(group.indices, base + (sign < 0 ? j : j + 1));
                index(group.indices, base + (sign < 0 ? j + 1 : j));
            }
        }
    }
    for (auto& [key, g] : groups)
        if (!g.indices.isEmpty())
            surfaces.append(QJsonObject{{"texture", key.first},
                                        {"page", key.second},
                                        {"positions", base64(g.pos)},
                                        {"uv", base64(g.uv)},
                                        {"uv2", base64(g.uv2)},
                                        {"indices", base64(g.indices)}});
    for (auto& p : atlas.pages)
        atlases.append(base64(p));
    // Compact validated tree records: plane, front child, back child as signed little-endian int32.
    auto tree = [&](int id, int stride) {
        QByteArray treeBytes;
        for (int j = 0; j < count(id); ++j) {
            auto r = l[id].sliced(j * stride, stride);
            index(treeBytes, get<int>(r, 0));
            index(treeBytes, get<qint16>(r, 4));
            index(treeBytes, get<qint16>(r, 6));
        }
        return base64(treeBytes);
    };
    QByteArray leaves;
    for (int i = 0; i < count(10); ++i)
        index(leaves, get<int>(l[10], 28 * i));
    if (missing)
        omissions.append(QString("%1 unresolved textures (checkerboard)").arg(missing));
    if (unlit)
        omissions.append(QString("%1 faces without static light samples").arg(unlit));
    if (extraStyles)
        omissions.append(QString("%1 nonzero light styles recorded, not animated").arg(extraStyles));
    if (rotated)
        omissions.append(
            QString("%1 brush entities with angle fields shown in compiled orientation").arg(rotated));
    if (reused)
        omissions.append(
            QString("%1 additional inline-model instances represented by entity labels only").arg(reused));
    int special = 0;
    for (const auto& entry : textures) {
        const QString name = entry.toObject()["name"].toString().toLower();
        if (name.startsWith("sky") || name.startsWith('!') || name.startsWith('+') || name.startsWith('-'))
            ++special;
    }
    if (special)
        omissions.append(
            QString("%1 sky, liquid or animated texture slots shown as static textures").arg(special));
    if (unknownOrigins)
        omissions.append(QString("%1 invalid entity origins").arg(unknownOrigins));
    if (degenerate)
        omissions.append(QString("%1 zero-area fan triangles skipped").arg(degenerate));
    return QJsonObject{{"format_version", 1},       {"source_sha256", b.sha256}, {"textures", textures},
                       {"surfaces", surfaces},      {"atlas_size", atlasSize},   {"atlases", atlases},
                       {"face_styles", faceStyles}, {"planes", planes},          {"nodes", tree(5, 24)},
                       {"clipnodes", tree(9, 8)},   {"leaves", base64(leaves)},  {"models", models},
                       {"entities", entities},      {"omissions", omissions},    {"faces", int(count(7))}};
}
} // namespace gams
