#include "visibility.h"
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>

namespace gams {
namespace {
Error invalid(QString message) { return {"bsp.visibility", std::move(message), {}}; }
float scalar(const char* p) { return std::bit_cast<float>(qFromLittleEndian<quint32>(p)); }
QVector3D vectorAt(const char* p) { return {scalar(p), scalar(p + 4), scalar(p + 8)}; }
} // namespace
const char* BspWorld::record(int lump, qsizetype offset) const {
    return data.constData() + lumps[lump].offset + offset;
}
Result<BspWorld> BspWorld::loadVisibility(const QByteArray& input) {
    const auto checked = inspectBsp(input);
    if (!checked)
        return checked.error();
    BspWorld world;
    world.data = input;
    world.sha256 = checked.value().sha256;
    world.lumps = checked.value().lumps;
    if (!world.lumps[14].count)
        return invalid("Missing BSP world model");
    const auto model = world.record(14);
    world.root = qFromLittleEndian<int>(model + 36);
    world.pvs = checked.value().pvs;
    return world;
}

Result<BspWorld> BspWorld::load(const QByteArray& input) {
    auto visibility = loadVisibility(input);
    if (!visibility)
        return visibility.error();
    BspWorld world = visibility.value();
    int corners = 0;
    for (int i = 0; i < world.pvs.faceCount; ++i) {
        const auto face = world.record(7, 20LL * (world.pvs.firstFace + i));
        const int first = qFromLittleEndian<int>(face + 4), n = qFromLittleEndian<qint16>(face + 8);
        if ((corners += n) > 4000000)
            return invalid("World face corner budget exceeded");
        QList<QVector3D> polygon;
        for (int j = 0; j < n; ++j) {
            const int edge = qFromLittleEndian<int>(world.record(13, 4LL * (first + j)));
            const int vertex =
                qFromLittleEndian<quint16>(world.record(12, 4LL * std::abs(edge) + (edge < 0 ? 2 : 0)));
            const auto p = vectorAt(world.record(3, 12LL * vertex));
            if (!std::isfinite(p.lengthSquared()))
                return invalid("Non-finite BSP vertex");
            polygon.append(p);
        }
        world.polygons.append(std::move(polygon));
    }
    return world;
}
std::optional<QVector3D> parseBspOrigin(const QString& text) {
    const auto parts = text.simplified().split(' ');
    if (parts.size() != 3) return {};
    QVector3D point;
    for (int i = 0; i < 3; ++i) {
        bool ok;
        point[i] = parts[i].toFloat(&ok);
        if (!ok || !std::isfinite(point[i])) return {};
    }
    return point;
}

int leafAtPoint(int root, const char* nodes, const char* planes, QVector3D point) {
    int node = root;
    while (node >= 0) {
        const auto n = nodes + 24LL * node;
        const auto plane = planes + 20LL * qFromLittleEndian<int>(n);
        const float side = QVector3D::dotProduct(point, vectorAt(plane)) - scalar(plane + 12);
        if (!std::isfinite(side))
            return -1;
        node = qFromLittleEndian<qint16>(n + (side >= 0 ? 4 : 6));
    }
    return -1 - node;
}
int BspWorld::leafAt(QVector3D eye) const {
    return leafAtPoint(root, record(5), record(1), eye);
}
bool WorldPvs::isWorldLeaf(int leaf) const {
    return leaf > 0 && leaf <= visLeaves && leaf < leaves.size() / 28 &&
           qFromLittleEndian<int>(leaves.constData() + 28LL * leaf) != -2;
}
Visibility WorldPvs::visibility(int leaf) const {
    return decodeVisibility(leaf, nullptr);
}
Visibility WorldPvs::decodeVisibility(int leaf, const Visibility* previous) const {
    Visibility out;
    out.leaf = leaf;
    if (visLeaves >= leaves.size() / 28 || !isWorldLeaf(leaf)) {
        out.unavailable = "相机在实心或非世界叶子中";
        return out;
    }
    int pos = qFromLittleEndian<int>(leaves.constData() + 28LL * leaf + 4);
    const auto length = compressed.size();
    if (pos < 0 || !length) {
        out.unavailable = "此叶子无 VIS 数据";
        return out;
    }
    const int bytes = (visLeaves + 7) / 8;
    QByteArray row;
    row.reserve(bytes);
    while (row.size() < bytes) {
        if (pos >= length) {
            out.unavailable = "PVS 数据截断";
            return out;
        }
        const uchar bits = uchar(compressed.at(pos++));
        if (bits)
            row.append(char(bits));
        else {
            const int run = pos < length ? uchar(compressed.at(pos++)) : 0;
            if (!run || run > bytes - row.size()) {
                out.unavailable = "PVS 游程损坏";
                return out;
            }
            row.append(run, '\0');
        }
    }
    out.leaves = QBitArray::fromBits(row.constData(), visLeaves);
    // Distinct VIS offsets can encode the same set. Validate each row before reusing its face mask.
    if (previous && out.leaves == previous->leaves) {
        out.faces = previous->faces;
        out.visibleLeaves = previous->visibleLeaves;
        return out;
    }
    out.faces.resize(faceCount);
    out.visibleLeaves = int(out.leaves.count(true));
    for (int byte = 0; byte < bytes; ++byte) {
        for (unsigned bits = uchar(row.at(byte)); bits; bits &= bits - 1) {
            const int index = byte * 8 + std::countr_zero(bits);
            if (index >= visLeaves) break; // Padding in the last PVS byte.
            const auto l = leaves.constData() + 28LL * (index + 1);
            const int first = qFromLittleEndian<quint16>(l + 20), count = qFromLittleEndian<quint16>(l + 22);
            for (int j = 0; j < count; ++j) {
                const int face = qFromLittleEndian<quint16>(marks.constData() + 2LL * (first + j)) - firstFace;
                if (face >= 0 && face < faceCount) out.faces.setBit(face);
            }
        }
    }
    return out;
}

std::optional<QList<LeafVisibilityCount>> WorldPvs::topLeaves() const {
    if (compressed.isEmpty() || visLeaves <= 0 || visLeaves >= leaves.size() / 28) return {};
    QList<LeafVisibilityCount> top;
    QHash<int, LeafVisibilityCount> byOffset;
    Visibility previous;
    for (int leaf = 1; leaf <= visLeaves; ++leaf) {
        if (!isWorldLeaf(leaf)) continue;
        const int offset = qFromLittleEndian<int>(leaves.constData() + 28LL * leaf + 4);
        auto counts = byOffset.constFind(offset);
        if (counts == byOffset.cend()) {
            auto result = decodeVisibility(leaf, &previous);
            if (!result.unavailable.isEmpty()) return {};
            counts = byOffset.insert(offset, {leaf, result.visibleLeaves, int(result.faces.count(true))});
            previous = std::move(result);
        }
        const LeafVisibilityCount entry{leaf, counts->visibleLeaves, counts->candidateFaces};
        // Visit leaf numbers in ascending order, preserving that order for ties.
        const auto pos = std::upper_bound(top.cbegin(), top.cend(), entry, [](const auto& a, const auto& b) {
            return a.candidateFaces > b.candidateFaces;
        });
        if (pos != top.cend() || top.size() < 10) {
            top.insert(pos, entry);
            if (top.size() > 10) top.removeLast();
        }
    }
    return top;
}
} // namespace gams
