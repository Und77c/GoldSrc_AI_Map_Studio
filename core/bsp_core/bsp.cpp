#include "bsp.h"
#include "visibility.h"
#include <QSet>
#include <QFile>
#include <QCryptographicHash>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace gams {
namespace {
constexpr qint64 maxBytes = 256LL * 1024 * 1024;
using Bytes = QByteArrayView;
template <class T> T number(Bytes bytes, qsizetype pos) { return qFromLittleEndian<T>(bytes.data() + pos); }
bool fits(qint64 pos, qint64 length, qint64 size) {
    return pos >= 0 && length >= 0 && pos <= size && length <= size - pos;
}
Error issue(QString code, QString msg, QString where) { return {code, msg, where}; }

Result<qint64> entities(Bytes text, Bsp& bsp) {
    const auto limit = [](QString detail) {
        return issue("bsp.entity_budget", "Entity inspection limit exceeded: " + detail, "Entities");
    };
    if (text.size() > entityBudget::bytes)
        return limit("lump bytes");
    if (text.empty())
        return qint64(0);
    if (text.back() != '\0')
        return issue("bsp.entities", "Missing final NUL", "Entities");
    qsizetype p = 0;
    auto space = [&] {
        while (p < text.size() - 1 && QByteArrayView(" \r\t\n").contains(text[p]))
            ++p;
    };
    auto quoted = [&](Bytes& token) {
        if (p >= text.size() - 1 || text[p++] != '"')
            return false;
        const auto begin = p;
        while (p < text.size() - 1 && text[p] != '"' && text[p] != '\0')
            ++p;
        token = text.sliced(begin, p - begin);
        return p < text.size() - 1 && text[p++] == '"';
    };
    int count = 0, pairs = 0, references = 0;
    space();
    while (p < text.size() - 1) {
        if (count >= entityBudget::entities)
            return limit("entity count");
        BspEntity record;
        if (text[p++] != '{')
            return issue("bsp.entities", "Expected opening brace", "Entities");
        space();
        while (p < text.size() - 1 && text[p] != '}') {
            Bytes key, value;
            if (!quoted(key))
                return issue("bsp.entities", "Invalid key", "Entities");
            space();
            if (!quoted(value))
                return issue("bsp.entities", "Invalid value", "Entities");
            if (key.size() > entityBudget::tokenBytes || value.size() > entityBudget::tokenBytes)
                return limit("key/value bytes");
            if (++pairs > entityBudget::pairs || record.fields.size() >= entityBudget::perEntity)
                return limit("key/value pair count");
            if (key == "model" && value.startsWith('*')) {
                const auto digits = value.sliced(1);
                bool ok = false;
                auto model = QString::fromLatin1(digits).toLongLong(&ok);
                if (!ok ||
                    !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }) ||
                    model <= 0 || model >= bsp.lumps[14].count)
                    return issue("bsp.entity_model", "Inline brush model is outside Models",
                                 QString("Entities[%1].model").arg(count));
            }
            EntityField field{QString::fromLatin1(key), QString::fromLatin1(value)};
            if (key == "classname" && record.classname.isEmpty())
                record.classname = field.value;
            if (key == "targetname" && !value.empty()) {
                auto& owners = bsp.targetDefinitions[field.value];
                if (owners.isEmpty() || owners.last() != count)
                    owners.append(count);
            }
            if (field.isReference() && ++references > entityBudget::references)
                return limit("reference count");
            record.fields.append(std::move(field));
            space();
        }
        if (p >= text.size() - 1 || text[p++] != '}')
            return issue("bsp.entities", "Unclosed entity", "Entities");
        bsp.entityRecords.append(std::move(record));
        ++count;
        space();
    }
    for (int i = 0; i < count; ++i)
        for (const auto& field : bsp.entityRecords.at(i).fields)
            if (field.isReference() && !field.value.startsWith('!') && !bsp.targetDefinitions.contains(field.value))
                bsp.unresolvedTargets.append({i, field.key, field.value});
    return count;
}

Result<bool> textures(Bytes data, Bsp& bsp) {
    auto bad = [] {
        return issue("bsp.textures", "Invalid miptex directory, dimensions, pixels or palette", "Textures");
    };
    if (data.empty())
        return true;
    if (data.size() < 4)
        return bad();
    const int count = number<qint32>(data, 0);
    if (count < 0 || count > 65536 || !fits(4, 4LL * count, data.size()))
        return bad();
    bsp.textureSlots = count;
    std::vector<int> entries;
    for (int i = 0; i < count; ++i) {
        const int off = number<qint32>(data, 4 + 4 * i);
        if (off == -1) {
            ++bsp.emptyTextureSlots;
            continue;
        }
        if (off < 4 + 4 * count || !fits(off, 40, data.size()))
            return bad();
        entries.push_back(off);
    }
    std::sort(entries.begin(), entries.end());
    entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto end = i + 1 < entries.size() ? entries[i + 1] : data.size();
        const auto tex = data.sliced(entries[i], end - entries[i]);
        if (tex.size() < 40)
            return bad();
        const auto w = number<quint32>(tex, 16), h = number<quint32>(tex, 20);
        if (!w || !h || w % 16 || h % 16)
            return bad();
        const bool embedded = number<quint32>(tex, 24) != 0;
        qint64 prev = 40;
        for (int mip = 0; mip < 4; ++mip) {
            const auto offset = number<quint32>(tex, 24 + mip * 4);
            const quint64 size = quint64(w >> mip) * (h >> mip);
            if (!embedded) {
                if (offset)
                    return bad();
                continue;
            }
            if (offset < prev || size > quint64(tex.size()) || !fits(offset, qint64(size), tex.size()))
                return bad();
            prev = offset + qint64(size);
        }
        if (embedded) {
            if (!fits(prev, 2, tex.size()))
                return bad();
            const auto colors = number<quint16>(tex, prev);
            if (colors != 256 || !fits(prev + 2, 3LL * colors, tex.size()))
                return bad();
        }
        const auto name = tex.first(16);
        bsp.textures.append({QString::fromLatin1(name.data(), name.indexOf('\0') < 0 ? 16 : name.indexOf('\0')),
                             w, h, embedded});
    }
    for(int i=0;i<count;++i){
        int off=number<qint32>(data,4+4*i);
        bsp.textureBySlot.append(off==-1?-1:int(std::lower_bound(entries.begin(),entries.end(),off)-entries.begin()));
    }
    return true;
}
// Called only after record widths and all cross-lump indices have been validated.
Result<bool> validateTree(Bytes records, int stride, bool clip) {
    struct Frame {
        int node;
        int next;
    };
    std::vector<unsigned char> color(size_t(records.size()/stride), 0);
    std::vector<Frame> stack;
    for (int i = 0; i < int(color.size()); ++i) {
        if (color[size_t(i)])
            continue;
        stack.push_back({i, 0});
        color[size_t(i)] = 1;
        while (!stack.empty()) {
            auto& top = stack.back();
            if (top.next == 2) {
                color[size_t(top.node)] = 2;
                stack.pop_back();
                continue;
            }
            int child = number<qint16>(records, qint64(stride) * top.node + 4 + 2 * top.next++);
            if (child < 0 || color[size_t(child)] == 2)
                continue;
            if (color[size_t(child)] == 1)
                return issue(clip ? "bsp.clipnode_cycle" : "bsp.node_cycle", "Hull tree contains a cycle",
                             QString("%1[%2]").arg(clip ? "Clipnodes" : "Nodes").arg(child));
            color[size_t(child)] = 1;
            stack.push_back({child, 0});
        }
    }
    return true;
}
using Position = std::array<double, 3>;
float fp(Bytes data, qint64 off) { return std::bit_cast<float>(number<quint32>(data, off)); }
Position position(Bytes data, qint64 off) {
    return {fp(data, off), fp(data, off + 4), fp(data, off + 8)};
}
Position faceCorner(const std::array<Bytes, 15>& l, qint64 surfIndex) {
    const auto surf = number<qint32>(l[13], 4 * surfIndex);
    const auto vertex = number<quint16>(l[12], 4 * std::abs(qint64(surf)) + (surf < 0 ? 2 : 0));
    return position(l[3], 12LL * vertex);
}

class FaceGeometry {
    Position normal, first{}, previous{};
    double planeDist, normalLength, maxResidual = 0;
    bool offPlane = false;

  public:
    bool zeroArea = true;
    explicit FaceGeometry(Bytes plane)
        : normal(position(plane, 0)), planeDist(fp(plane, 12)),
          normalLength(std::hypot(normal[0], normal[1], normal[2])) {}

    void addVertex(const Position& p, int index) {
        // A convex face has zero area exactly when all triangles in its fan have zero area.
        if (index == 0) first = p;
        if (zeroArea) {
            const Position edge{p[0] - first[0], p[1] - first[1], p[2] - first[2]};
            zeroArea = previous[1] * edge[2] == previous[2] * edge[1] &&
                       previous[2] * edge[0] == previous[0] * edge[2] &&
                       previous[0] * edge[1] == previous[1] * edge[0];
            previous = edge;
        }
        if (!(normalLength > 0) || !std::isfinite(normalLength) || !std::isfinite(planeDist)) return;
        const double x = normal[0] * p[0], y = normal[1] * p[1], z = normal[2] * p[2];
        const double residual = std::abs(x + y + z - planeDist);
        // The independently stored BSP plane and coordinates are single precision.
        const double scale = std::abs(x) + std::abs(y) + std::abs(z) + std::abs(planeDist);
        offPlane |= residual > 2 * std::numeric_limits<float>::epsilon() * scale;
        maxResidual = std::max(maxResidual, residual);
    }
    double maxPlaneDistance() const { return offPlane ? maxResidual / normalLength : 0.; }
};

Result<bool> validateGeometry(const std::array<Bytes, 15>& l, Bsp& b) {
    auto clips = validateTree(l[9],8,true);
    if (!clips) return clips.error();
    auto nodes = validateTree(l[5],24,false);
    if (!nodes) return nodes.error();
    qint64 budget = 0;
    for (int face = 0; face < b.lumps[7].count; ++face) {
        auto f = l[7].sliced(20LL * face, 20);
        auto location = QString("Faces[%1]").arg(face);
        int edges = number<qint16>(f, 8);
        if (edges < 3 || number<quint16>(f, 2) > 1)
            return issue("bsp.face", "Invalid face edge count or plane side", location);
        int start = number<qint32>(f, 4), light = number<qint32>(f, 16);
        auto tex = l[6].sliced(40LL * number<qint16>(f, 10), 40);
        auto mip = number<qint32>(tex, 32);
        if (number<qint32>(l[2], 4 + 4LL * mip) == -1)
            ++b.missingTextureFaces;
        // Before RAD, VHLT writes a zeroed style/offset record and an empty Lighting lump.
        const bool hasLightRecord = light != -1 && !(l[8].empty() && light == 0 && number<quint32>(f, 12) == 0);
        int styles = 0;
        for (int s = 0; hasLightRecord && s < 4; ++s) {
            if (quint8(f[12 + s]) == 255)
                continue;
            if (s != styles)
                return issue("bsp.light_styles", "Style after terminator", location);
            ++styles;
        }
        if (hasLightRecord && !styles) {
            // SDHLT can retain its current sample cursor on faces with no active styles.
            ++b.facesWithEmptyLightSpan;
        }
        budget += edges;
        if (budget > 32LL * 1024 * 1024)
            return issue("bsp.inspection_limit", "Face edge traversal exceeds inspection budget", location);
        double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
        FaceGeometry geometry(l[1].sliced(20LL * number<quint16>(f, 0), 20));
        for (int e = 0; e < edges; ++e) {
            const auto p = faceCorner(l, start + qint64(e));
            if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
                if (styles) return issue("bsp.light_extent", "Non-finite lightmap coordinate", location);
                return issue("bsp.vertex", "Non-finite face vertex", location);
            }
            geometry.addVertex(p, e);
            if (!styles) continue;
            for (int axis = 0; axis < 2; ++axis) {
                const int t = 16 * axis;
                double coord = p[0] * fp(tex, t) + p[1] * fp(tex, t + 4) + p[2] * fp(tex, t + 8) + fp(tex, t + 12);
                // GoldSrc stores the projected coordinate as a float before rounding to the 16-unit grid.
                coord = static_cast<float>(coord);
                if (!std::isfinite(coord))
                    return issue("bsp.light_extent", "Non-finite lightmap coordinate", location);
                lo[axis] = std::min(lo[axis], coord);
                hi[axis] = std::max(hi[axis], coord);
            }
        }
        const int texture = b.textureBySlot.at(mip);
        const auto textureName = texture < 0 ? QString{} : b.textures.at(texture).name;
        const double deviation = geometry.maxPlaneDistance();
        if (geometry.zeroArea || deviation > 0)
            b.faceGeometryIssues.append({face, textureName, geometry.zeroArea, deviation});
        if (!styles) continue;
        qint64 samples = styles;
        for (int axis = 0; axis < 2; ++axis) {
            auto extent = std::ceil(hi[axis] / 16) - std::floor(lo[axis] / 16) + 1;
            // Bound each multiplication using remaining RGB bytes before converting to int64.
            if (extent < 1 || extent > (b.lumps[8].length - light) / (3 * samples))
                return issue("bsp.light_span", "RGB samples for all styles exceed Lighting", location);
            samples *= qint64(extent);
            b.largestLightmapAxis = std::max(b.largestLightmapAxis, qint64(extent));
        }
        ++b.litFaces;
        if (styles == 4)
            b.fullLightStyleFaces.append({face, textureName,
                {quint8(f[12]), quint8(f[13]), quint8(f[14]), quint8(f[15])}});
        b.faceLuxels += samples / styles;
        b.faceLightSamples += samples;
        b.largestFaceSamples = std::max(b.largestFaceSamples, samples);
        auto& top = b.topLightFaces;
        constexpr int limit = 10;
        if (top.size() == limit) {
            if (samples <= top.last().rgbSamples)
                continue;
            top.removeLast();
        }
        // Faces arrive in BSP order. Insert after equal counts so lower face numbers win ties.
        auto position = std::upper_bound(top.begin(), top.end(), samples,
            [](qint64 count, const FaceLighting& entry) { return count > entry.rgbSamples; });
        top.insert(position, FaceLighting{face, textureName, samples});
    }
    return true;
}
// Each position is indexed once per geometric plane, even if separate BSP vertex
// records share it. An owner of -1 means more than one face uses this corner.
using CornerOwners = std::map<Position, int>;
using CornerIndex = std::array<std::vector<const CornerOwners::value_type*>, 3>;

bool checkJunctionEdge(const Position& a, const Position& b, int face, const CornerIndex& index,
                       qint64& remaining, std::set<Position>& hits) {
    const Position d{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const int axis = int(std::max_element(d.begin(), d.end(), [](double x, double y) {
        return std::abs(x) < std::abs(y);
    }) - d.begin());
    if (d[axis] == 0) return true;

    // Query the narrowest coordinate range before testing collinearity in 3D.
    auto first = index[0].begin(), last = index[0].end();
    for (int k = 0; k < 3; ++k) {
        const auto& entries = index[k];
        const double min = std::min(a[k], b[k]), max = std::max(a[k], b[k]);
        auto before = [k](auto entry, double x) { return entry->first[k] < x; };
        auto after = [k](double x, auto entry) { return x < entry->first[k]; };
        auto lo = k == axis ? std::upper_bound(entries.begin(), entries.end(), min, after)
                            : std::lower_bound(entries.begin(), entries.end(), min, before);
        auto hi = k == axis ? std::lower_bound(lo, entries.end(), max, before)
                            : std::upper_bound(lo, entries.end(), max, after);
        if (lo == hi) return true;
        if (hi - lo < last - first) { first = lo; last = hi; }
    }
    remaining -= last - first;
    if (remaining < 0) return false;
    for (auto it = first; it != last; ++it) {
        const auto& [p, owner] = **it;
        if (owner == face || p[axis] <= std::min(a[axis], b[axis]) || p[axis] >= std::max(a[axis], b[axis]))
            continue;
        bool onEdge = true;
        for (int k = 0; k < 3; ++k) {
            const double left = (p[k] - a[k]) * d[axis], right = (p[axis] - a[axis]) * d[k];
            onEdge &= std::abs(left - right) <= 8 * std::numeric_limits<double>::epsilon() *
                                                (std::abs(left) + std::abs(right));
        }
        if (onEdge) hits.insert(p);
    }
    return true;
}

void findWorldTJunctions(const std::array<Bytes, 15>& l, Bsp& bsp) {
    std::map<std::array<double, 4>, std::vector<int>> coplanar;
    auto issue = bsp.faceGeometryIssues.cbegin();
    for (int face = bsp.firstWorldFace; face < bsp.firstWorldFace + bsp.worldFaceCount; ++face) {
        while (issue != bsp.faceGeometryIssues.cend() && issue->faceIndex < face) ++issue;
        if (issue != bsp.faceGeometryIssues.cend() && issue->faceIndex == face) continue;
        const auto plane = l[1].sliced(20LL * number<quint16>(l[7], 20LL * face), 20);
        const auto n = position(plane, 0);
        const double dist = fp(plane, 12);
        if (!std::isfinite(n[0]) || !std::isfinite(n[1]) || !std::isfinite(n[2]) || !std::isfinite(dist)) continue;
        const double scale = *std::max_element(n.begin(), n.end(), [](double a, double b) {
            return std::abs(a) < std::abs(b);
        });
        if (scale != 0) coplanar[{n[0]/scale, n[1]/scale, n[2]/scale, dist/scale}].push_back(face);
    }

    qint64 remaining = 32LL * 1024 * 1024;
    for (const auto& [plane, faces] : coplanar) {
        if (faces.size() < 2) continue;
        CornerOwners owners;
        for (int face : faces) {
            const int start = number<qint32>(l[7], 20LL * face + 4), count = number<qint16>(l[7], 20LL * face + 8);
            for (int e = 0; e < count; ++e) {
                auto [it, inserted] = owners.try_emplace(faceCorner(l, start + e), face);
                if (!inserted && it->second != face) it->second = -1;
            }
        }
        CornerIndex index;
        for (int axis = 0; axis < 3; ++axis) {
            auto& sorted = index[axis];
            sorted.reserve(owners.size());
            for (const auto& entry : owners) sorted.push_back(&entry);
            std::sort(sorted.begin(), sorted.end(), [axis](auto a, auto b) { return a->first[axis] < b->first[axis]; });
        }
        for (int face : faces) {
            const int start = number<qint32>(l[7], 20LL * face + 4), count = number<qint16>(l[7], 20LL * face + 8);
            std::set<Position> hits;
            for (int e = 0; e < count; ++e) {
                // Test the stored segment itself. Winding direction does not affect its interior.
                const auto surf = number<qint32>(l[13], 4LL * (start + e));
                const auto edge = l[12].sliced(4 * std::abs(qint64(surf)), 4);
                const auto a = position(l[3], 12LL * number<quint16>(edge, 0));
                const auto b = position(l[3], 12LL * number<quint16>(edge, 2));
                if (!std::all_of(a.begin(), a.end(), [](double x) { return std::isfinite(x); }) ||
                    !std::all_of(b.begin(), b.end(), [](double x) { return std::isfinite(x); })) continue;
                if (!checkJunctionEdge(a, b, face, index, remaining, hits)) {
                    bsp.tJunctionSearchComplete = false;
                    return;
                }
            }
            for (const auto& p : hits) {
                if (bsp.tJunctions.size() >= 65536) {
                    bsp.tJunctionSearchComplete = false;
                    return;
                }
                bsp.tJunctions.append({face, p});
            }
        }
    }
    std::sort(bsp.tJunctions.begin(), bsp.tJunctions.end(), [](const TJunction& a, const TJunction& b) {
        return std::tie(a.faceIndex, a.point) < std::tie(b.faceIndex, b.point);
    });
}
} // namespace
bool isPlayerSpawn(const QString& classname) {
    static const QSet<QString> spawnClasses{
        "info_player_start", "info_player_deathmatch", "info_player_coop", "info_vip_start",
        "info_player_teamspawn", "info_player_team1", "info_player_team2", "info_player_team3",
        "info_player_team4", "info_player_axis", "info_player_allies", "info_player_dm2", "info_ctfspawn"
    };
    return spawnClasses.contains(classname);
}
Result<Bsp> inspectBsp(const QByteArray& data) {
    const Bytes bytes(data);
    if (bytes.size() < 124 || bytes.size() > maxBytes)
        return issue("bsp.header", "Header incomplete or file outside supported size", "header");
    Bsp b;
    b.size = bytes.size();
    b.version = number<qint32>(bytes, 0);
    if (b.version != 30)
        return issue("bsp.version", "Expected little-endian version 30", "header.version");
    constexpr int stride[] = {0, 20, 0, 12, 0, 24, 40, 20, 0, 8, 28, 2, 4, 4, 64};
    std::array<Bytes, 15> view;
    for (int i = 0; i < 15; ++i) {
        const int pos = number<qint32>(bytes, 4 + 8 * i), len = number<qint32>(bytes, 8 + 8 * i);
        if (!fits(pos, len, b.size) || (len && pos < 124))
            return issue("bsp.bounds", "Invalid offset or length", lumpNames[i]);
        for (int j = 0; j < i; ++j) {
            auto other = b.lumps[j];
            if (len && other.length && pos < other.offset + other.length && other.offset < qint64(pos) + len)
                return issue("bsp.overlap", "Non-empty lump ranges intersect", lumpNames[i]);
        }
        if (stride[i] && len % stride[i])
            return issue("bsp.count", "Partial fixed-size record", lumpNames[i]);
        b.lumps[i] = {pos, len, stride[i] ? len / stride[i] : 0};
        view[i] = bytes.sliced(pos, len);
    }
    auto ent = entities(view[0], b);
    if (!ent)
        return ent.error();
    b.entities = ent.value();
    auto tex = textures(view[2], b);
    if (!tex)
        return tex.error();
    auto n = [&](int id) { return b.lumps[id].count; };
    auto index = [&](qint64 x, int id) { return x >= 0 && x < n(id); };
    auto range = [&](qint64 x, qint64 len, int id) { return fits(x, len, n(id)); };
    for (int id : {1, 5, 6, 7, 9, 10, 11, 12, 13, 14}) {
        for (qint64 row = 0; row < n(id); ++row) {
            const Bytes r = view[id].sliced(row * stride[id], stride[id]);
            auto i32 = [&](int p) { return number<qint32>(r, p); };
            auto i16 = [&](int p) { return number<qint16>(r, p); };
            auto u16 = [&](int p) { return number<quint16>(r, p); };
            bool ok = true;
            switch (id) {
            case 1: {
                const auto normal = position(r, 0);
                if (normal == Position{} || !std::isfinite(normal[0]) || !std::isfinite(normal[1]) ||
                    !std::isfinite(normal[2]) || !std::isfinite(fp(r, 12)))
                    return issue("bsp.plane", "Plane has a zero normal or non-finite coefficients",
                                 QString("Planes[%1]").arg(row));
                break;
            }
            case 5:
                ok = index(i32(0), 1) && range(u16(20), u16(22), 7);
                for (int p : {4, 6})
                    ok &= i16(p) < 0 ? index(-1 - i16(p), 10) : index(i16(p), 5);
                break;
            case 6:
                // Unlit faces bypass lightmap projection but still use these coordinates.
                for (int p = 0; p < 32; p += 4)
                    if (!std::isfinite(fp(r, p)))
                        return issue("bsp.texinfo", "Non-finite texture axis or offset",
                                     QString("Texinfo[%1]").arg(row));
                ok = i32(32) >= 0 && i32(32) < b.textureSlots;
                break;
            case 7:
                ok = index(u16(0), 1) && range(i32(4), i16(8), 13) && index(i16(10), 6) &&
                     (i32(16) == -1 || fits(i32(16), 0, b.lumps[8].length));
                break;
            case 9:
                ok = index(i32(0), 1);
                for (int p : {4, 6})
                    ok &= i16(p) < 0 ? i16(p) >= -15 : index(i16(p), 9);
                break;
            case 10:
                // VHLT uses a zero cursor on the solid leaf before VIS creates any rows.
                ok = (i32(4) == -1 || (i32(4) == 0 && view[4].empty()) || fits(i32(4), 1, b.lumps[4].length)) &&
                     range(u16(20), u16(22), 11);
                break;
            case 11:
                ok = index(u16(0), 7);
                break;
            case 12:
                ok = index(u16(0), 3) && index(u16(2), 3);
                break;
            case 13:
                ok = index(std::abs(qint64(i32(0))), 12);
                break;
            case 14:
                ok = (i32(36) < 0 ? index(-1LL - i32(36), 10) : index(i32(36), 5)) &&
                     range(i32(56), i32(60), 7) && i32(52) >= 0 && i32(52) <= n(10);
                if (row == 0 && i32(52) == n(10))
                    return issue("bsp.reference", "World visleaf count includes the reserved solid leaf", "Models[0]");
                for (int p : {40, 44, 48})
                    ok &= i32(p) < 0 ? i32(p) >= -15 : index(i32(p), 9);
                break;
            }
            if (!ok)
                return issue("bsp.reference", "Reference outside target lump",
                             QString("%1[%2]").arg(lumpNames[id]).arg(row));
        }
    }
    auto deep = validateGeometry(view, b);
    if (!deep)
        return deep.error();
    if (n(14)) {
        b.firstWorldFace = number<qint32>(view[14], 56);
        b.worldFaceCount = number<qint32>(view[14], 60);
        findWorldTJunctions(view, b);
        b.pvs = {view[4].toByteArray(), view[10].toByteArray(), view[11].toByteArray(),
                 number<qint32>(view[14], 52), b.firstWorldFace, b.worldFaceCount};
        const int root = number<qint32>(view[14], 36); // World model, point hull (hull 0).
        for (int i = 0; i < b.entityRecords.size(); ++i) {
            const auto& entity = b.entityRecords.at(i);
            if (!isPlayerSpawn(entity.classname)) continue;
            // The scene importer also uses the last value for a repeated origin key.
            const auto it = std::find_if(entity.fields.crbegin(), entity.fields.crend(),
                                         [](const EntityField& f) { return f.key == "origin"; });
            if (it == entity.fields.crend()) continue;
            const auto point = parseBspOrigin(it->value);
            if (!point) continue;
            const int leaf = leafAtPoint(root, view[5].data(), view[1].data(), *point);
            if (leaf >= 0 && number<qint32>(view[10], 28LL * leaf) == -2)
                b.solidPlayerSpawns.append({i, leaf, it->value.simplified()});
        }
    }
    b.faceTextureSlots.reserve(n(7));
    for(int i=0;i<n(7);++i){
        int ti=number<quint16>(view[7],20*i+10);
        b.faceTextureSlots.append(number<qint32>(view[6],40*ti+32));
    }
    b.sha256 = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
    return b;
}
Result<QMap<QString, int>> Bsp::worldFacesByTexture() const {
    if (!lumps[14].count)
        return issue("bsp.world_model", "Missing BSP world model", "Models[0]");
    QList<int> perSlot(textureBySlot.size(), 0);
    for (int i = firstWorldFace; i < firstWorldFace + worldFaceCount; ++i)
        ++perSlot[faceTextureSlots.at(i)];
    QMap<QString, int> counts;
    for (qsizetype slot = 0; slot < perSlot.size(); ++slot) {
        if (perSlot.at(slot) == 0)
            continue;
        const int texture = textureBySlot.at(slot);
        const QString name = texture < 0 ? QString{} : textures.at(texture).name.toUpper();
        counts[name] += perSlot.at(slot);
    }
    return counts;
}
Result<QByteArray> readBspBytes(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return issue("bsp.file", file.errorString(), path);
    const qint64 size = file.size();
    if (size < 0 || size > maxBytes)
        return issue("bsp.header", "P1 file limit is 256 MiB", path);
    const auto data = file.read(size + 1);
    if (file.error() != QFileDevice::NoError || data.size() != size || file.size() != size)
        return issue("bsp.file", "Incomplete read", path);
    return data;
}
Result<Bsp> readBsp(const QString& path) {
    const auto bytes = readBspBytes(path);
    if (!bytes) return bytes.error();
    return inspectBsp(bytes.value());
}
} // namespace gams
