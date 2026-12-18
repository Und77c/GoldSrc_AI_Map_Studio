#include "brush_mdl.h"
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

namespace gams {
namespace {
// Studio v10, one rigid bone and one idle frame. Offsets are absolute file offsets.
struct Writer {
    QByteArray bytes;
    int reserve(int n) {
        const int at = int(bytes.size());
        bytes.append(n, '\0');
        return at;
    }
    void align() { reserve((4 - int(bytes.size()) % 4) % 4); }
    void integer(int at, int value) { qToLittleEndian<qint32>(value, bytes.data() + at); }
    void shortValue(int value) {
        const int at = reserve(2);
        qToLittleEndian<qint16>(qint16(value), bytes.data() + at);
    }
    void name(int at, const QString& value, int size = 64) {
        const auto text = value.toLatin1().left(size - 1);
        memcpy(bytes.data() + at, text.constData(), text.size());
    }
    void real(int at, float value) { integer(at, std::bit_cast<int>(value)); }
    void vector(int at, QVector3D v) {
        for (int i = 0; i < 3; ++i)
            real(at + i * 4, v[i]);
    }
    int table(int field, int count, int stride) {
        align();
        const int position = reserve(count * stride);
        integer(field, count);
        integer(field + 4, position);
        return position;
    }
};
struct Fan {
    QVector3D normal;
    struct Corner {
        int vertex, s, t;
    };
    QList<Corner> corners;
};
struct Mesh {
    QList<Fan> fans;
    int triangles{};
};
struct Part {
    QList<QVector3D> vertices;
    std::map<std::array<float, 3>, int> indices;
    std::map<int, Mesh> meshes;
    int triangles{}, normals{};
    void write(Writer& out, int body, QVector3D origin, int id) const {
        out.name(body, "part" + QString::number(id));
        out.integer(body + 64, 1);
        out.integer(body + 68, 1);
        const int model = out.reserve(112);
        out.integer(body + 72, model);
        out.name(model, "solid" + QString::number(id));
        int mesh = out.table(model + 72, int(meshes.size()), 20);
        // Bone assignments are zero for every vertex and normal.
        out.table(model + 80, int(vertices.size()), 1);
        out.table(model + 92, normals, 1);
        out.align();
        out.integer(model + 88, int(out.bytes.size()));
        for (auto p : vertices)
            out.vector(out.reserve(12), p - origin);
        out.integer(model + 100, int(out.bytes.size()));
        for (const auto& [skin, group] : meshes)
            for (const auto& fan : group.fans)
                out.vector(out.reserve(12), fan.normal);
        int base = 0;
        for (const auto& [skin, group] : meshes) {
            out.integer(mesh, group.triangles);
            out.integer(mesh + 4, int(out.bytes.size()));
            out.integer(mesh + 8, skin);
            out.integer(mesh + 12, int(group.fans.size()));
            out.integer(mesh + 16, base);
            // Studio fans use negative counts. Normals are contiguous per mesh.
            for (const auto& fan : group.fans) {
                out.shortValue(-int(fan.corners.size()));
                for (const auto& c : fan.corners) {
                    out.shortValue(c.vertex);
                    out.shortValue(base);
                    out.shortValue(c.s);
                    out.shortValue(c.t);
                }
                ++base;
            }
            out.shortValue(0);
            mesh += 20;
        }
        out.align();
    }
};
Error failure(const QString& message) { return {"mdl.export", message, {}}; }

// Shift the whole polygon by complete texture periods. Wrapping individual corners
// would change interpolation across a tiled face.
bool fitUv(QList<double>& values, int period) {
    auto [low, high] = std::minmax_element(values.cbegin(), values.cend());
    const double minPeriods = std::ceil((*high - 32767) / period);
    const double maxPeriods = std::floor((*low + 32768) / period);
    if (minPeriods > maxPeriods)
        return false;
    const double offset = std::clamp(0., minPeriods, maxPeriods) * period;
    for (double& v : values)
        v -= offset;
    return true;
}
} // namespace

Result<BrushMdl> encodeBrushMdl(const QList<MdlBrush>& brushes, const QString& filename,
                                const MdlTextureLoader& load, QString (*translate)(const char*),
                                MdlFaceOptions options, const QList<MdlBrush>& world) {
    if (brushes.isEmpty())
        return failure(translate("请选择当前地图中的固体。"));
    QVector3D low = brushes.first().low, high = brushes.first().high;
    std::vector<Part> parts(1);
    QList<QImage> images;
    QStringList names;
    int triangles = 0;
    qint64 pixels = 0;
    const auto geometry = prepareMdlFaces(brushes, options, world);
    if (geometry.missingSurface)
        return failure(translate("选区中有固体没有可导出的表面。"));
    for (const auto& brush : geometry.brushes) {
        for (int i = 0; i < 3; ++i) {
            low[i] = qMin(low[i], brush.low[i]);
            high[i] = qMax(high[i], brush.high[i]);
        }
        for (const auto& face : brush.faces) {
            const auto name = face.texture.toUpper();
            int skin = int(names.indexOf(name));
            if (skin < 0) {
                if (names.size() >= 100)
                    return failure(translate("单个 MDL 最多使用 100 张纹理，请分开转换。"));
                const auto image = load(name);
                if (image.format() != QImage::Format_Indexed8 || image.colorCount() != 256)
                    return failure(translate("无法读取原始纹理 %1，请先加载对应的 WAD。").arg(name));
                pixels += qint64(image.width()) * image.height();
                if (pixels > 16 * 1024 * 1024 || image.width() > 8192 || image.height() > 8192)
                    return failure(translate("纹理像素总量超出 MDL 预览限制，请分开转换。"));
                skin = int(names.size());
                names.append(name);
                images.append(image);
            }
            const int count = int(face.vertices.size());
            if (count < 3 || count > 2048)
                return failure(translate("无法转换此固体的面。"));
            QList<double> s, t;
            QList<std::array<float, 3>> keys;
            int added = 0;
            for (auto v : face.vertices) {
                auto u = std::round(QVector3D::dotProduct(v, face.u) + face.shift.x());
                auto w = std::round(QVector3D::dotProduct(v, face.v) + face.shift.y());
                if (!std::isfinite(u) || !std::isfinite(w) || std::abs(u) > 1e14 || std::abs(w) > 1e14)
                    return failure(translate("无法转换此固体的面。"));
                s.append(u);
                t.append(w);
                keys.append({v.x(), v.y(), v.z()});
                if (!parts.back().indices.contains(keys.last()))
                    ++added;
            }
            if (!fitUv(s, images[skin].width()) || !fitUv(t, images[skin].height()))
                return failure(translate("单面纹理坐标超出 16 位范围，请切分固体或增大纹理缩放值。"));
            if (parts.back().vertices.size() + added > 2048 || parts.back().normals == 2048 ||
                parts.back().triangles + count - 2 > 4080) {
                if (parts.size() == 32)
                    return failure(translate("单个 MDL 超过 32 个分块，请减少选区或分开转换。"));
                parts.emplace_back();
            }
            auto& part = parts.back();
            auto& mesh = part.meshes[skin];
            auto& fan = mesh.fans.emplaceBack();
            fan.normal = -face.inward;
            fan.corners.reserve(count);
            ++part.normals;
            part.triangles += count - 2;
            mesh.triangles += count - 2;
            triangles += count - 2;
            // Studio presents the clockwise side, opposite the outward lighting normal.
            const auto& v = face.vertices;
            const bool reverse = QVector3D::dotProduct(QVector3D::normal(v[0], v[1], v[2]), face.inward) < 0;
            for (int k = 0; k < count; ++k) {
                const int i = reverse ? count - 1 - k : k;
                auto [it, inserted] = part.indices.emplace(keys[i], int(part.vertices.size()));
                if (inserted)
                    part.vertices.append(v[i]);
                fan.corners.append({it->second, int(s[i]), int(t[i])});
            }
        }
    }
    const auto origin = (low + high) * .5f;
    Writer out;
    out.reserve(244);
    out.name(0, "IDST");
    out.integer(4, 10);
    out.name(8, filename);
    const int bone = out.table(140, 1, 112);
    out.name(bone, "root");
    out.integer(bone + 32, -1);
    for (int i = 0; i < 6; ++i)
        out.integer(bone + 40 + 4 * i, -1);
    const int seq = out.table(164, 1, 176);
    out.name(seq, "idle");
    out.real(seq + 32, 1.f);
    out.integer(seq + 56, 1);
    out.integer(seq + 120, 1);
    out.integer(seq + 124, out.reserve(12));
    out.name(out.table(172, 1, 104), "default");
    for (int field : {88, 112, seq + 96}) {
        out.vector(field, low - origin);
        out.vector(field + 12, high - origin);
    }
    const int bodies = out.table(204, int(parts.size()), 76);
    for (int i = 0; i < int(parts.size()); ++i)
        parts[i].write(out, bodies + 76 * i, origin, i);
    const int textures = out.table(180, int(images.size()), 80);
    out.integer(192, int(images.size()));
    out.integer(196, 1);
    out.integer(200, int(out.bytes.size()));
    for (int i = 0; i < images.size(); ++i)
        out.shortValue(i);
    out.align();
    out.integer(188, int(out.bytes.size()));
    for (int i = 0; i < images.size(); ++i) {
        const auto& image = images[i];
        const int at = textures + 80 * i;
        out.name(at, names[i] + ".bmp");
        out.integer(at + 64, names[i].startsWith('{') ? 64 : 0);
        out.integer(at + 68, image.width());
        out.integer(at + 72, image.height());
        out.integer(at + 76, int(out.bytes.size()));
        for (int y = 0; y < image.height(); ++y)
            out.bytes.append(reinterpret_cast<const char*>(image.constScanLine(y)), image.width());
        for (auto rgb : image.colorTable())
            for (int c : {qRed(rgb), qGreen(rgb), qBlue(rgb)})
                out.bytes.append(char(c));
    }
    out.integer(72, int(out.bytes.size()));
    return BrushMdl{std::move(out.bytes), origin, int(parts.size()), triangles, int(images.size())};
}

QByteArray staticModelEntity(const QString& filename, QVector3D p) {
    const auto origin = QByteArray::number(p.x(), 'g', 9) + ' ' + QByteArray::number(p.y(), 'g', 9) + ' ' +
                        QByteArray::number(p.z(), 'g', 9);
    return "\n{\n\"classname\" \"env_sprite\"\n\"model\" \"models/gams/" + filename.toLatin1() +
           "\"\n\"origin\" \"" + origin + "\"\n\"spawnflags\" \"1\"\n}\n";
}
} // namespace gams
