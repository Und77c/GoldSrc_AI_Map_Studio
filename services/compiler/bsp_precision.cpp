#include "bsp_precision.h"
#include "core/map_core/carve_stamp.h"
#include "core/map_core/brush_mesh.h"
#include "core/map_core/source.h"
#include <QElapsedTimer>
#include <QFile>
#include <QSet>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace gams {
bool isLeafConflict(const QString& line) {
    return line.contains("Ambiguous leafnode content", Qt::CaseInsensitive) ||
           line.contains("BSP LEAF CONTENT CONFLICTS", Qt::CaseInsensitive);
}
namespace {
constexpr int maxSidecar = 64 * 1024 * 1024;
QByteArray readLocal(const QDir& dir, const QString& name) {
    QFile file(dir.filePath(name));
    const QFileInfo info(file);
    if (!info.isFile() || info.isSymLink() || info.size() > maxSidecar || !file.open(QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(maxSidecar + 1);
    return bytes.size() == info.size() ? bytes : QByteArray{};
}
bool standard(const Bsp& b) {
    qint64 end = 124;
    for (const auto& l : b.lumps)
        if (l.length)
            end = std::max(end, l.offset + l.length);
    return b.size - end <= 3 && !b.lumps[4].length && !b.lumps[8].length && b.lumps[9].count > 0 &&
           b.worldFaceCount > 0 && b.lumps[14].count > 0;
}
template <typename T> T number(const QByteArray& b, qsizetype offset) {
    return qFromLittleEndian<T>(b.constData() + offset);
}
// Only distances change units. Plane normals, texture shifts, leaf numbers
// and clipnode links are dimensionless. Restore the original entity text
// (including origins) instead of rounding scaled key values a second time.
QByteArray restore(const QByteArray& raw, const Bsp& orig, const QByteArray& scaled, int factor,
                   bool keepCollision) {
    const auto parsed = inspectBsp(scaled);
    if (!parsed || !standard(parsed.value()))
        return {};
    const auto& b = parsed.value();
    if (b.lumps[14].count != orig.lumps[14].count || b.entityRecords.size() != orig.entityRecords.size())
        return {};
    auto model = [](const BspEntity& e) {
        for (const auto& f : e.fields)
            if (f.key == "model")
                return f.value;
        return QString{};
    };
    for (int i = 0; i < b.entityRecords.size(); ++i) {
        const auto& a = orig.entityRecords[i];
        const auto& other = b.entityRecords[i];
        if (a.classname != other.classname || model(a) != model(other))
            return {};
    }
    if (orig.textureSlots != b.textureSlots)
        return {};
    for (int slot = 0; slot < b.textureSlots; ++slot) {
        int left = orig.textureBySlot.at(slot), right = b.textureBySlot.at(slot);
        if (left < 0 || right < 0) {
            if (left != right)
                return {};
            continue;
        }
        const auto& x = orig.textures.at(left);
        const auto& t = b.textures.at(right);
        if (x.name != t.name || x.width != t.width || x.height != t.height || x.embedded != t.embedded)
            return {};
    }
    // Hull 0 (nodes and faces) and the three collision hulls (clipnodes)
    // index one plane table. For surface-only retries keep the original
    // table as a prefix. Only add planes needed by the new visual tree.
    constexpr int planeLimit = 32768;
    QVector<int> visualPlane;
    if (keepCollision) {
        if (orig.lumps[1].count > planeLimit || b.lumps[1].count > planeLimit) return {};
        visualPlane.fill(-1, b.lumps[1].count);
        for (int i = 0; i < b.lumps[5].count; ++i)
            visualPlane[number<int>(scaled, b.lumps[5].offset + 24 * i)] = 0;
        for (int i = 0; i < b.lumps[7].count; ++i)
            visualPlane[number<quint16>(scaled, b.lumps[7].offset + 20 * i)] = 0;
    }
    QByteArray restored(124, 0);
    qToLittleEndian<int>(30, restored.data());
    for (int i = 0; i < 15; ++i) {
        const auto& l = b.lumps[i];
        const bool useOriginal = i == 0 || (keepCollision && i == 9);
        QByteArray data = useOriginal ? raw.mid(orig.lumps[i].offset, orig.lumps[i].length)
                                      : scaled.mid(l.offset, l.length);
        auto adjust = [&](qsizetype pos, double multiplier) {
            qToLittleEndian<float>(float(number<float>(data, pos) * multiplier), data.data() + pos);
        };
        if (i == 1 || i == 3 || i == 6) {
            for (qsizetype k = 0; k < l.count; ++k) {
                if (i == 1)
                    adjust(20 * k + 12, 1. / factor);
                else if (i == 3)
                    for (int j : {0, 4, 8})
                        adjust(12 * k + j, 1. / factor);
                else
                    for (int j : {0, 4, 8, 16, 20, 24})
                        adjust(40 * k + j, float(factor));
            }
        } else if (i == 5 || i == 10) {
            // Integer node/leaf bounds must round outwards, also below zero.
            for (qsizetype k = 0; k < l.count; ++k)
                for (int j = 0; j < 6; ++j) {
                    const auto pos = (i == 5 ? 24 : 28) * k + 8 + 2 * j;
                    const double value = double(number<qint16>(data, pos)) / factor;
                    qToLittleEndian<qint16>(qint16(j < 3 ? std::floor(value) : std::ceil(value)),
                                            data.data() + pos);
                }
        } else if (i == 14) {
            for (qsizetype k = 0; k < l.count; ++k) {
                const auto base = orig.lumps[14].offset + 64 * k;
                for (int j = 0; j < 9; ++j) {
                    const float a = number<float>(raw, base + 4 * j);
                    const float v = number<float>(data, 64 * k + 4 * j) / factor;
                    if (!std::isfinite(a) || !std::isfinite(v) || std::abs(a - v) > (j < 6 ? 40.f : .01f))
                        return {};
                }
                // Preserve bounds and pivot. The visual root at +36 must
                // stay paired with the new nodes, leaves and portal file.
                data.replace(k * 64, 36, raw.constData() + base, 36);
                if (keepCollision)
                    data.replace(k * 64 + 40, 12, raw.constData() + base + 40, 12);
            }
        }
        if (keepCollision && i == 1) {
            auto planes = raw.mid(orig.lumps[1].offset, orig.lumps[1].length);
            QHash<QByteArray, int> index;
            for (int p = 0; p < orig.lumps[1].count; ++p)
                index.insert(planes.mid(20 * p, 20), p);
            for (int p = 0; p < visualPlane.size(); ++p) {
                if (visualPlane[p] < 0) continue;
                // Match the complete binary plane, including type and sign.
                const auto key = data.mid(20 * p, 20);
                if (!index.contains(key)) {
                    if (planes.size() / 20 >= planeLimit) return {};
                    index.insert(key, int(planes.size() / 20));
                    planes += key;
                }
                visualPlane[p] = index.value(key);
            }
            data = std::move(planes);
        } else if (keepCollision && i == 5) {
            for (int n = 0; n < l.count; ++n)
                qToLittleEndian<int>(visualPlane.at(number<int>(data, n * 24)), data.data() + n * 24);
        } else if (keepCollision && i == 7) {
            for (int f = 0; f < l.count; ++f)
                qToLittleEndian<quint16>(quint16(visualPlane.at(number<quint16>(data, f * 20))),
                                         data.data() + f * 20);
        }
        qToLittleEndian<int>(int(restored.size()), restored.data() + 4 + 8 * i);
        qToLittleEndian<int>(int(data.size()), restored.data() + 8 + 8 * i);
        restored += data;
        while (restored.size() % 4)
            restored.append(char(0));
    }
    return restored;
}
// A PRT can have extra leaf-count lines before its first polygon. Only
// coordinates inside parentheses are in scaled units.
QByteArray restorePortals(const QByteArray& input, int factor) {
    const auto line1 = input.indexOf('\n');
    const auto line2 = input.indexOf('\n', line1 + 1);
    if (line1 < 1 || line2 < 0)
        return {};
    bool okLeaves = false, okCount = false;
    const auto leaves = input.first(line1).trimmed().toInt(&okLeaves);
    const auto portals = input.sliced(line1 + 1, line2 - line1 - 1).trimmed().toInt(&okCount);
    if (!okLeaves || !okCount || leaves <= 0 || portals < 0 || input.count('(') != input.count(')') ||
        input.count('(') < qint64(portals) * 3)
        return {};
    QByteArray output;
    qsizetype pos = 0;
    while (pos < input.size()) {
        auto left = input.indexOf('(', pos);
        if (left < 0) {
            output += input.sliced(pos);
            break;
        }
        const auto right = input.indexOf(')', left + 1);
        if (right < 0 || right - left > 160)
            return {};
        const auto values = input.sliced(left + 1, right - left - 1).simplified().split(' ');
        if (values.size() != 3)
            return {};
        output.append(input.constData() + pos, left + 1 - pos);
        for (int k = 0; k < 3; ++k) {
            bool ok = false;
            double v = values[k].toDouble(&ok) / factor;
            if (!ok || !std::isfinite(v) || std::abs(v) > 32768)
                return {};
            if (k)
                output += ' ';
            output += QByteArray::number(v, 'f', 9);
        }
        output += ')';
        pos = right + 1;
        if (output.size() > maxSidecar)
            return {};
    }
    return output;
}
bool clean(const QByteArray& log) {
    const auto text = log.toLower();
    return !text.isEmpty() && !text.contains("warning:") && !text.contains("error:") &&
           !text.contains("leak in hull") && !text.contains("map is not sealed") &&
           !isLeafConflict(QString::fromLatin1(text));
}
} // namespace
// The compiler's .ext sidecar is indexed by face number. A repair can
// change both face order and count, even when no portals were changed.
QByteArray surfaceExtents(const QByteArray& data) {
    const auto parsed = inspectBsp(data);
    if (!parsed)
        return {};
    const auto& l = parsed.value().lumps;
    QByteArray out = QByteArray::number(l[7].count) + '\n';
    for (int i = 0; i < l[7].count; ++i) {
        const auto face = l[7].offset + 20 * i;
        auto tex = l[6].offset + 40 * number<quint16>(data, face + 10);
        auto first = number<int>(data, face + 4);
        auto count = number<quint16>(data, face + 8);
        std::array<double, 2> low{1.e30, 1.e30}, high{-1.e30, -1.e30};
        for (int j = 0; j < count; ++j) {
            int edge = number<int>(data, l[13].offset + 4 * (first + j));
            const int index = number<quint16>(data, l[12].offset + 4 * std::abs(edge) + (edge < 0 ? 2 : 0));
            const auto vertex = l[3].offset + 12 * index;
            for (int axis = 0; axis < 2; ++axis) {
                auto base = tex + 16 * axis;
                double projection = 0;
                for (int k = 0; k < 3; ++k)
                    projection +=
                        double(number<float>(data, vertex + 4 * k)) * number<float>(data, base + 4 * k);
                const double coord = float(projection + number<float>(data, base + 12)) / 16.;
                if (!std::isfinite(coord) || std::abs(coord) > 1.e9)
                    return {};
                low[axis] = std::min(low[axis], coord);
                high[axis] = std::max(high[axis], coord);
            }
        }
        if (count < 3)
            return {};
        out += QByteArray::number(int(std::floor(low[0]))) + ' ' + QByteArray::number(int(std::floor(low[1]))) +
               ' ' + QByteArray::number(int(std::ceil(high[0]))) + ' ' +
               QByteArray::number(int(std::ceil(high[1]))) + '\n';
    }
    return out;
}
PrecisionBsp retryPrecisionBuild(const MapDocument& map, const QByteArray& original, const QDir& build,
                                CompilerAdapter& runner, const Command& csg, const Command& bsp,
                                const QString& csgHash, const QString& bspHash, int timeoutMs,
                                const QSet<QByteArray>& smallCarves, double threshold, bool leafConflict) {
    PrecisionBsp result;
    const auto parsed = inspectBsp(original);
    if (!parsed || !standard(parsed.value()))
        return result;
    const auto& base = parsed.value();

    const auto has = [&](const QString& option) { return csg.args.contains(option, Qt::CaseInsensitive); };
    if (csg.args.isEmpty() || bsp.args.isEmpty() || has("-hullfile") || has("-scale") || has("-noclip") ||
        has("-onlyents") || bsp.args.contains("-noclip", Qt::CaseInsensitive) ||
        bsp.args.contains("-nohull2", Qt::CaseInsensitive) || bsp.args.contains("-nofill", Qt::CaseInsensitive))
        return result;
    bool smallest = false;
    for (int i = 1; i < csg.args.size(); ++i)
        if (csg.args[i - 1].compare("-cliptype", Qt::CaseInsensitive) == 0)
            smallest = csg.args[i].compare("smallest", Qt::CaseInsensitive) == 0;
    if (!smallest)
        return result;
    bool marked = false;
    QHash<QByteArray, const MapBrush*> pieces;
    for (const auto& entity : map.entities())
        for (const auto& brush : entity.brushes) {
            const auto stamp = verifiedStamp(map.view(brush.span).toByteArray());
            if (stamp.isEmpty()) continue;
            marked = true;
            if (smallCarves.contains(stamp))
                pieces.insert(stamp, &brush);
        }
    if (!marked)
        return result;
    double extent = 0;
    for (int k = 0; k < base.lumps[14].count; ++k)
        for (int j = 0; j < 9; ++j) {
            const double v = number<float>(original, base.lumps[14].offset + 64 * k + 4 * j);
            if (!std::isfinite(v))
                return result;
            extent = std::max(extent, std::abs(v));
        }
    // The intermediate entity origins must also fit the compiler's
    // +/-4096 range. A high multiplier is only useful for small rooms.
    int limit = std::min(64, int(32759 / (extent + 64)));
    for (const auto& entity : base.entityRecords) {
        for (const auto& field : entity.fields) {
            if (field.key != "origin")
                continue;
            const auto values = field.value.simplified().split(' ');
            if (values.size() != 3)
                return result;
            for (const auto& part : values) {
                bool ok = false;
                const auto v = part.toDouble(&ok);
                if (!ok || !std::isfinite(v))
                    return result;
                if (std::abs(v) > 1)
                    limit = std::min(limit, int(4095 / std::abs(v)));
            }
        }
    }
    // The threshold is still checked on the unmodified MAP. Independently
    // clip each stamped solid in the coordinates passed to CSG via -scale.
    // A source warning cannot be resolved by a change of units alone.
    auto volumesAt = [&](int scale) {
        QHash<QByteArray, double> volumes;
        for (auto it = pieces.cbegin(); it != pieces.cend(); ++it) {
            auto brush = *it.value();
            for (auto& face : brush.faces)
                for (auto& point : face.points)
                    for (auto& axis : point) axis *= scale;
            const auto v = convexBrushVolume(brush);
            if (v && std::isfinite(*v) && *v >= threshold)
                volumes.insert(it.key(), *v);
        }
        return volumes;
    };
    QSet<int> tried;
    QElapsedTimer elapsed;
    elapsed.start();
    for (const int factor : {8, 16, limit, 4, 2}) {
        if (factor < 2 || factor > limit || tried.contains(factor))
            continue;
        tried.insert(factor);
        if (runner.isCancelled() || elapsed.elapsed() >= timeoutMs)
            break;
        auto volumes = volumesAt(factor);
        if (!leafConflict && volumes.size() < pieces.size()) continue;
        QTemporaryDir dir(build.filePath("precision-XXXXXX"));
        if (!dir.isValid())
            break;
        QDir work(dir.path());
        if (!writeFile(work.filePath("level.map"), map.originalBytes()))
            break;
        for (const auto& name : build.entryList({"*.wad"}, QDir::Files | QDir::NoSymLinks))
            if (!QFile::copy(build.filePath(name), work.filePath(name)))
                return result;
        // Old-style .hull input uses full dimensions. Scaling the hulls and
        // world together keeps all three actor sizes in the original units.
        QByteArray dimensions;
        for (const auto& row : std::array<std::array<int, 3>, 3>{{{32, 32, 72}, {64, 64, 64}, {32, 32, 36}}})
            dimensions += QByteArray::number(row[0] * factor) + ' ' + QByteArray::number(row[1] * factor) +
                          ' ' + QByteArray::number(row[2] * factor) + '\n';
        if (!writeFile(work.filePath("precision.hull"), dimensions))
            break;
        Command scaled = csg;
        const auto operand = scaled.args.takeLast();
        scaled.args << "-scale" << QString::number(factor) << "-hullfile" << "precision.hull" << operand;
        QJsonObject attempt{{"scale", factor}, {"csg_argv", QJsonArray::fromStringList(scaled.args)}};
        auto execute = [&](const Command& command, const QString& expected, QByteArray& log) {
            const auto hash = hashFile(command.program);
            const auto left = timeoutMs - elapsed.elapsed();
            if (!hash || hash.value() != expected || left <= 0 || runner.isCancelled())
                return false;
            auto exit = runner.execute(command, work.path(), int(left), [&](bool, const QByteArray& bytes) {
                if (log.size() <= maxSidecar)
                    log += bytes;
            });
            return exit && !exit.value().crashed && !exit.value().code && log.size() <= maxSidecar &&
                   clean(log);
        };
        QByteArray csgLog, bspLog;
        auto reject = [&](QString why) {
            attempt["rejected"] = why;
            result.attempts.append(attempt);
        };
        if (!execute(scaled, csgHash, csgLog)) {
            reject("CSG");
            continue;
        }
        if (!execute(bsp, bspHash, bspLog)) {
            reject("BSP");
            continue;
        }
        auto bytes = readBspBytes(work.filePath("level.bsp"));
        if (!bytes) {
            reject("read");
            continue;
        }
        const auto normal = restore(original, base, bytes.value(), factor, !leafConflict);
        auto portals = restorePortals(readLocal(work, "level.prt"), factor);
        if (normal.isEmpty() || portals.isEmpty()) {
            reject("scale");
            continue;
        }
        auto fixed = repairCarveSeams(map, normal);
        if (fixed.bytes.isEmpty() && !fixed.alreadyClosed) {
            reject(fixed.message);
            continue;
        }
        if (fixed.bytes.isEmpty())
            fixed.bytes = normal;
        const auto verified = inspectBsp(fixed.bytes);
        if (!verified || verified.value().missingTextureFaces > base.missingTextureFaces ||
            std::any_of(verified.value().solidPlayerSpawns.cbegin(), verified.value().solidPlayerSpawns.cend(),
                        [&](const auto& spawn) {
                            return std::none_of(
                                base.solidPlayerSpawns.cbegin(), base.solidPlayerSpawns.cend(),
                                [&](const auto& previous) { return previous.entity == spawn.entity; });
                        })) {
            reject("validation");
            continue;
        }
        if (std::any_of(verified.value().faceGeometryIssues.begin(), verified.value().faceGeometryIssues.end(),
                        [](const auto& issue) { return issue.zeroArea || issue.maxPlaneDistance >= .01; })) {
            reject("geometry");
            continue;
        }
        if (!verified.value().faceGeometryIssues.isEmpty()) {
            if (!leafConflict) {
                reject("plane alignment");
                continue;
            }
            // A successful leaf repair alone is not evidence that all
            // small fragments passed their surface checks.
            volumes.clear();
        }
        result.scaledVolumes = std::move(volumes);
        result.scale = factor;
        result.surfaces = std::move(fixed);
        result.portals = std::move(portals);
        result.csgLog = std::move(csgLog);
        result.bspLog = std::move(bspLog);
        result.attempts.append(attempt);
        break;
    }
    return result;
}
} // namespace gams
