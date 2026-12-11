#include "model.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>

namespace gams::mdl {
namespace {
[[noreturn]] void invalid(const QString& reason) { throw Error{"MDL_INVALID", reason, {}}; }
void require(bool ok, const QString& why) {
    if (!ok)
        invalid(why);
}
constexpr int maxFile = 64 * 1024 * 1024;
constexpr qint64 maxTexturePixels = 16 * 1024 * 1024;
struct Budget {
    int remaining = 4000000;
    void use(int n) {
        require(n >= 0 && n <= remaining, "Model exceeds decoded element budget");
        remaining -= n;
    }
};
struct Reader {
    QByteArray b;
    void span(qint64 at, qint64 count, int stride) const {
        require(at >= 0 && at <= b.size() && count >= 0 && count <= (b.size() - at) / stride,
                "Data range exceeds MDL length");
    }
    int i(int p) const {
        span(p, 1, 4);
        return qFromLittleEndian<qint32>(b.constData() + p);
    }
    int u16(int p) const {
        span(p, 1, 2);
        return qFromLittleEndian<quint16>(b.constData() + p);
    }
    int s16(int p) const {
        span(p, 1, 2);
        return qFromLittleEndian<qint16>(b.constData() + p);
    }
    int byte(int p) const {
        span(p, 1, 1);
        return quint8(b[p]);
    }
    float f(int p) const {
        float v = std::bit_cast<float>(qint32(i(p)));
        require(std::isfinite(v) && std::abs(v) <= 1e8, "Invalid model coordinate or parameter");
        return v;
    }
    QVector3D vec(int p) const { return {f(p), f(p + 4), f(p + 8)}; }
    Bounds box(int p) const { return {vec(p), vec(p + 12)}; }
    QString name(int p, int size) const {
        span(p, size, 1);
        auto s = b.mid(p, size);
        return QString::fromLatin1(s.constData(), int(qstrnlen(s.constData(), size)));
    }
    int table(int countAt, int offsetAt, int stride, int limit) const {
        int n = i(countAt), p = i(offsetAt);
        require(n >= 0 && n <= limit, "Invalid table count");
        if (n)
            span(p, n, stride);
        return p;
    }
};
Reader readFile(const QString& path, const QByteArray& signature, QString* fullHash = nullptr) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw Error{"MDL_OPEN", file.errorString(), path};
    const qint64 size = file.size();
    require(size >= 8 && size <= maxFile, "File is empty, truncated or exceeds 64 MiB");
    Reader r{file.read(size + 1)};
    require(r.b.size() == size && size == file.size(), "Incomplete or changing model file");
    if (!r.b.startsWith(signature) || r.i(4) != 10)
        throw Error{"MDL_FORMAT",
                    QString("Unsupported signature %1, version %2 (%3 bytes)")
                        .arg(QString::fromLatin1(r.b.left(4).toHex()))
                        .arg(r.i(4))
                        .arg(r.b.size()),
                    path};
    const int headerSize = signature == "IDST" ? 244 : 76;
    r.span(0, 1, headerSize);
    const int declaredSize = r.i(72);
    require(declaredSize >= headerSize && declaredSize <= size, "Invalid or truncated declared MDL length");
    if (fullHash)
        *fullHash = QString::fromLatin1(QCryptographicHash::hash(r.b, QCryptographicHash::Sha256).toHex());
    // Trailing bytes belong to the file fingerprint, but are outside Studio offsets.
    r.b.truncate(declaredSize);
    return r;
}
void readTextures(const Reader& r, Model& m) {
    int p = r.table(180, 184, 80, 1024);
    qint64 total = 0;
    for (int j = 0; j < r.i(180); ++j, p += 80) {
        int w = r.i(p + 68), h = r.i(p + 72), idx = r.i(p + 76), flags = r.i(p + 64);
        require(w > 0 && w <= 8192 && h > 0 && h <= 8192, "Invalid texture dimensions");
        int pixels = w * h;
        total += pixels;
        require(total <= maxTexturePixels, "Decoded texture budget exceeded");
        r.span(idx, pixels + 768, 1);
        QList<QRgb> colors;
        int pal = idx + pixels;
        for (int k = 0; k < 256; ++k)
            colors.append(qRgba(r.byte(pal + 3 * k), r.byte(pal + 3 * k + 1), r.byte(pal + 3 * k + 2),
                                (flags & 64) && k == 255 ? 0 : 255));
        QImage image(w, h, QImage::Format_Indexed8);
        require(!image.isNull(), "Texture allocation failed");
        image.setColorTable(colors);
        for (int y = 0; y < h; ++y)
            memcpy(image.scanLine(y), r.b.constData() + idx + y * w, size_t(w));
        m.textures.append({r.name(p, 64), flags, image});
    }
    int refs = r.i(192), families = r.i(196), at = r.i(200);
    require(refs >= 0 && refs <= 1024 && families >= 0 && families <= 1024, "Invalid skin counts");
    if (refs * families)
        r.span(at, refs * families, 2);
    for (int j = 0; j < families; ++j) {
        QList<int> skin;
        for (int k = 0; k < refs; ++k, at += 2) {
            int tex = r.s16(at);
            require(tex >= 0 && tex < m.textures.size(), "Invalid skin texture reference");
            skin.append(tex);
        }
        m.skins.append(skin);
    }
}
void readBones(const Reader& r, Model& m) {
    int p = r.table(140, 144, 112, 512);
    for (int j = 0; j < r.i(140); ++j, p += 112) {
        Bone bone{r.name(p, 32), r.i(p + 32), {}, {}};
        require(bone.parent >= -1 && bone.parent < r.i(140), "Invalid bone parent");
        for (int k = 0; k < 6; ++k) {
            bone.base[k] = r.f(p + 64 + 4 * k);
            bone.scale[k] = r.f(p + 88 + 4 * k);
        }
        m.bones.append(bone);
    }
    QList<bool> done(m.bones.size(), false);
    while (m.boneOrder.size() < m.bones.size()) {
        auto before = m.boneOrder.size();
        for (int j = 0; j < m.bones.size(); ++j) {
            int parent = m.bones[j].parent;
            if (!done[j] && (parent < 0 || done[parent])) {
                done[j] = true;
                m.boneOrder.append(j);
            }
        }
        require(before < m.boneOrder.size(), "Cycle in bone hierarchy");
    }
}
PartModel readGeometry(const Reader& r, int p, const Model& m, Budget& budget) {
    PartModel out{r.name(p, 64), r.i(p + 72), {}, {}, {}};
    int mesh = r.table(p + 72, p + 76, 20, 4096);
    int verts = r.table(p + 80, p + 88, 12, 65536), bones = r.table(p + 80, p + 84, 1, 65536);
    r.table(p + 92, p + 100, 12, 65536);
    int nv = r.i(p + 80), nn = r.i(p + 92);
    budget.use(nv + out.meshes + 1);
    for (int j = 0; j < nv; ++j) {
        int bone = r.byte(bones + j);
        require(bone < m.bones.size(), "Invalid vertex bone");
        out.bones.append(bone);
        out.vertices.append(r.vec(verts + 12 * j));
    }
    for (int j = 0; j < out.meshes; ++j, mesh += 20) {
        int cmd = r.i(mesh + 4), skin = r.i(mesh + 8);
        require(skin >= 0 && (m.skins.isEmpty() || skin < m.skins.first().size()),
                "Invalid mesh skin reference");
        auto before = out.triangles.size();
        for (;;) {
            int n = r.s16(cmd);
            cmd += 2;
            if (!n)
                break;
            bool fan = n < 0;
            n = std::abs(n);
            require(n >= 3, "Invalid triangle primitive");
            r.span(cmd, n, 8);
            budget.use(n * 3);
            Corner first{}, prev{}, older{};
            for (int k = 0; k < n; ++k, cmd += 8) {
                Corner c{r.s16(cmd), r.s16(cmd + 4), r.s16(cmd + 6)};
                int normal = r.s16(cmd + 2);
                require(c.vertex >= 0 && c.vertex < nv && normal >= 0 && normal < nn,
                        "Invalid triangle vertex or normal");
                if (!k)
                    first = c;
                if (k >= 2) {
                    Triangle t{{fan ? first : older, prev, c}, skin};
                    if (!fan && k % 2)
                        std::swap(t.corners[0], t.corners[1]);
                    out.triangles.append(t);
                }
                older = prev;
                prev = c;
            }
        }
        require(out.triangles.size() - before == r.i(mesh), "Triangle count differs from command list");
    }
    return out;
}
void readAnimation(const Reader& r, Sequence& seq, int base, int bones, int blends, Budget& budget) {
    r.span(base, bones * blends, 12);
    budget.use(bones * blends * 6);
    for (int blend = 0; blend < blends; ++blend) {
        QList<Channels> tracks(bones);
        for (int j = 0; j < bones; ++j) {
            int record = base + 12 * (blend * bones + j);
            for (int axis = 0; axis < 6; ++axis) {
                int offset = r.u16(record + 2 * axis);
                if (!offset)
                    continue;
                int pos = record + offset;
                int covered = 0;
                while (covered < seq.frames) {
                    int valid = r.byte(pos), total = r.byte(pos + 1);
                    require(valid > 0 && valid <= total, "Invalid animation RLE span");
                    r.span(pos + 2, valid, 2);
                    budget.use(1 + valid);
                    covered += total;
                    Run run{covered, {}};
                    for (int k = 0; k < valid; ++k)
                        run.values.append(qint16(r.s16(pos + 2 + 2 * k)));
                    tracks[j][axis].append(std::move(run));
                    pos += 2 + 2 * valid;
                }
            }
        }
        seq.blends.append(std::move(tracks));
    }
}
QString sibling(const QFileInfo& main, const QString& suffix) {
    auto name = main.completeBaseName() + suffix + ".mdl";
    return main.dir().filePath(name);
}
bool available(const QFileInfo& main, const QString& path) {
    QFileInfo info(path);
    if (!info.exists())
        return false;
    require(info.isFile() &&
                QFileInfo(info.canonicalFilePath()).dir().canonicalPath() == main.dir().canonicalPath(),
            "Companion resolves outside model directory");
    return true;
}
} // namespace
Result<Model> open(const QString& path) {
    try {
        const QFileInfo main(path);
        Model m;
        Reader r = readFile(path, "IDST", &m.sha256);
        Budget budget;
        m.name = r.name(8, 64);
        m.source = main.absoluteFilePath();
        m.hull = r.box(88);
        m.bounds = r.box(112);
        readBones(r, m);
        if (r.i(180) == 0 && r.i(204) > 0) {
            QString tex = sibling(main, "T");
            m.companionNames<<QFileInfo(tex).fileName();
            if (available(main, tex)) {
                try {
                    readTextures(readFile(tex, "IDST"), m);
                    require(!m.textures.isEmpty(), "Empty texture companion");
                } catch (Error& error) {
                    error.location = tex;
                    throw;
                }
                m.dependencies << "Loaded " + QFileInfo(tex).fileName();
            } else {
                m.missingCompanions << QFileInfo(tex).fileName();
                m.dependencies << "Missing " + QFileInfo(tex).fileName();
            }
        } else
            readTextures(r, m);
        int part = r.table(204, 208, 76, 256);
        for (int j = 0; j < r.i(204); ++j, part += 76) {
            BodyPart b{r.name(part, 64), {}};
            int sub = r.table(part + 64, part + 72, 112, 256);
            for (int k = 0; k < r.i(part + 64); ++k, sub += 112)
                b.models.append(readGeometry(r, sub, m, budget));
            m.parts.append(std::move(b));
        }
        int groups = r.i(172), gp = r.table(172, 176, 104, 256);
        int sp = r.table(164, 168, 176, 4096);
        QList<Reader> other(groups);
        qint64 sideBytes = 0;
        for (int j = 1; j < groups; ++j) {
            auto file = sibling(main, QString("%1").arg(j, 2, 10, QChar('0')));
            m.companionNames<<QFileInfo(file).fileName();
            const auto declared = r.name(gp + j * 104 + 32, 64);
            bool exists = available(main, file);
            if (!exists) m.missingCompanions << QFileInfo(file).fileName();
            m.dependencies << QString("%1 %2 (declared %3)")
                                  .arg(exists ? "Loaded" : "Missing", QFileInfo(file).fileName(), declared);
            if (exists) {
                sideBytes += QFileInfo(file).size();
                require(sideBytes <= maxFile, "Sequence companion budget exceeded");
                other[j] = readFile(file, "IDSQ");
            }
        }
        for (int j = 0; j < r.i(164); ++j, sp += 176) {
            Sequence s{r.name(sp, 32), {},           r.f(sp + 32), r.i(sp + 56),   r.i(sp + 36),
                       r.i(sp + 156),  r.i(sp + 68), r.i(sp + 72), r.box(sp + 96), {}};
            int blends = r.i(sp + 120);
            require(s.group >= 0 && s.group < groups && s.frames > 0 && s.frames <= 65536 && s.fps >= 0 &&
                        s.fps <= 1000 && blends >= 1 && blends <= 16,
                    "Invalid sequence descriptor");
            if (s.group && other[s.group].b.isEmpty())
                s.unavailable = "Missing sequence group";
            else {
                qint64 base = qint64(r.i(sp + 124)) + (s.group ? 0 : r.i(gp + 100));
                require(base >= 0 && base <= maxFile, "Invalid animation offset");
                readAnimation(s.group ? other[s.group] : r, s, int(base), int(m.bones.size()), blends, budget);
            }
            m.sequences.append(std::move(s));
        }
        return m;
    } catch (Error& e) {
        if (e.location.isEmpty())
            e.location = path;
        return e;
    }
}
namespace {
float sample(const QList<Run>& runs, int frame) {
    if (runs.isEmpty())
        return 0;
    auto it = std::upper_bound(runs.begin(), runs.end(), frame,
                               [](int value, const Run& run) { return value < run.endFrame; });
    int first = it == runs.begin() ? 0 : (it - 1)->endFrame;
    return it->values[std::min(frame - first, int(it->values.size() - 1))];
}
QQuaternion rotation(const std::array<float, 6>& v) {
    constexpr float deg = 180.0f / std::numbers::pi_v<float>;
    return QQuaternion::fromAxisAndAngle(0, 0, 1, v[5] * deg) *
           QQuaternion::fromAxisAndAngle(0, 1, 0, v[4] * deg) *
           QQuaternion::fromAxisAndAngle(1, 0, 0, v[3] * deg);
}
} // namespace
QList<QMatrix4x4> pose(const Model& model, int sequence, float frame, int blend) {
    const Sequence* seq =
        sequence >= 0 && sequence < model.sequences.size() ? &model.sequences[sequence] : nullptr;
    if (seq && (blend < 0 || blend >= seq->blends.size()))
        seq = nullptr;
    frame = seq && std::isfinite(frame) ? std::clamp(frame, 0.f, float(seq->frames - 1)) : 0.f;
    int a = int(frame), b = seq ? std::min(a + 1, seq->frames - 1) : 0;
    float t = frame - a;
    QList<QMatrix4x4> transforms(model.bones.size());
    for (int index : model.boneOrder) {
        const auto& bone = model.bones[index];
        auto va = bone.base, vb = bone.base;
        if (seq)
            for (int axis = 0; axis < 6; ++axis) {
                const auto& track = seq->blends[blend][index][axis];
                va[axis] += bone.scale[axis] * sample(track, a);
                vb[axis] += bone.scale[axis] * sample(track, b);
            }
        QVector3D pos;
        for (int axis = 0; axis < 3; ++axis)
            pos[axis] = seq && seq->motionBone == index && (seq->motionType & (1 << axis))
                            ? 0
                            : std::lerp(va[axis], vb[axis], t);
        auto& matrix = transforms[index];
        if (bone.parent >= 0)
            matrix = transforms[bone.parent];
        matrix.translate(pos);
        matrix.rotate(QQuaternion::slerp(rotation(va), rotation(vb), t));
    }
    return transforms;
}
} // namespace gams::mdl
