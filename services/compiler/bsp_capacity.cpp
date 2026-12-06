#include "bsp_capacity.h"
#include "adapter.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace gams {
namespace {
struct Quantity {
    qint64 value;
    bool approximate;
};

std::optional<Quantity> quantity(QString digits, const QString& unit) {
    digits.remove(',');
    bool ok = false;
    if (unit.isEmpty() || unit == "bytes") {
        const auto value = digits.toLongLong(&ok);
        if (ok) return Quantity{value, false};
    } else {
        const auto scale = unit == "KB" ? 1024LL : unit == "MB" ? 1024LL * 1024 : 1024LL * 1024 * 1024;
        const double value = digits.toDouble(&ok) * scale;
        if (ok && value < double(std::numeric_limits<qint64>::max()))
            return Quantity{std::llround(value), true};
    }
    return {};
}

std::optional<BspCapacity> parseRow(const QString& text, bool modern) {
    // The classic chart prints redundant memory columns for counted objects.
    static const QRegularExpression classic(
        R"(^\*?\s*(?<name>\w[\w .-]*?)\s+(?:(?<used>\d+)\s*/\s*(?<limit>\d+)|\[variable\])\s+(?<memory>\d+)\s*/\s*(?<maxmem>\d+)\s+\()");
    static const QRegularExpression compact(
        R"(^\*?\s*(?<name>\w[\w .-]*?)\s+(?<used>[\d,]+(?:\.\d+)?)\s*(?<usedUnit>bytes|KB|MB|GB)?\s*/\s*(?<limit>[\d,]+(?:\.\d+)?)\s*(?<limitUnit>bytes|KB|MB|GB)?\s*\()");
    const auto match = (modern ? compact : classic).match(text);
    if (!match.hasMatch()) return {};
    const bool variable = match.captured("used").isEmpty();
    const auto usedUnit = modern ? match.captured("usedUnit") : QString();
    const auto limitUnit = modern ? match.captured("limitUnit") : QString();
    if (usedUnit.isEmpty() != limitUnit.isEmpty()) return {};
    const auto used = quantity(match.captured(variable ? "memory" : "used"), usedUnit);
    const auto limit = quantity(match.captured(variable ? "maxmem" : "limit"), limitUnit);
    if (!used || !limit || !limit->value) return {};
    return BspCapacity{match.captured("name"), used->value, limit->value, variable || !usedUnit.isEmpty(),
                       used->approximate, limit->approximate};
}

BuildCapacities readChart(const QDir& dir, const QString& filename, const QString& stage = {}) {
    QFile file(dir.filePath(filename));
    if (!file.open(QIODevice::ReadOnly)) return {};
    BuildCapacities result;
    QString channel, currentStage = stage;
    bool inChart = false, modern = false, firstRow = false;
    while (!file.atEnd()) {
        const auto line = file.readLine();
        QByteArrayView body(line);
        QString prefix;
        if (stage.isEmpty()) {
            const auto marker = body.indexOf(" | ");
            if (marker < 0 || marker > 10) continue;
            prefix = QString::fromLatin1(body.first(marker));
            currentStage = prefix.section(' ', 0, 0);
            if (!stageNames.contains(currentStage) ||
                (prefix != currentStage + " stdout" && prefix != currentStage + " stderr")) continue;
            body = body.sliced(marker + 3);
        }
        body = body.trimmed();
        const bool classicHeader = body.startsWith("Object names") && body.contains("Maxobjs") && body.contains("Maxmem");
        if (classicHeader || body.startsWith("bsp usage (")) {
            modern = !classicHeader;
            inChart = firstRow = true;
            channel = prefix;
            continue;
        }
        if (!inChart || prefix != channel || body.startsWith("----")) continue;
        const auto row = parseRow(QString::fromLatin1(body), modern);
        if (!row) {
            // A malformed or unavailable numeric row doesn't invalidate its neighbours.
            if (!body.contains('/') || !body.contains('(')) inChart = false;
            continue;
        }
        if (firstRow) {
            result = {{}, currentStage, filename};
            firstRow = false;
        }
        result.rows.append(*row);
    }
    return result;
}
} // namespace

BuildCapacities readBuildCapacities(const QString& archive) {
    if (archive.isEmpty()) return {};
    const QDir dir(archive);
    auto report = readChart(dir, "build.log");
    // Full HLTools charts are written to a per-stage file. The console gives a filtered summary.
    // Use actual execution order, including builds configured to light before VIS.
    QFile manifest(dir.filePath("manifest.json"));
    QStringList stages;
    if (manifest.open(QIODevice::ReadOnly) && manifest.size() <= 4 * 1024 * 1024) {
        for (const auto row : QJsonDocument::fromJson(manifest.readAll()).object()["stages"].toArray()) {
            const auto name = row.toObject()["stage"].toString();
            if (stageNames.contains(name)) stages.append(name);
        }
    }
    if (!stages.contains(report.stage) && !report.stage.isEmpty()) stages.append(report.stage);
    for (auto it = stages.crbegin(); it != stages.crend(); ++it) {
        const auto& stage = *it;
        auto full = readChart(dir, "level." + stage.toLower() + ".log", stage);
        if (!full.rows.isEmpty()) { report = std::move(full); break; }
        if (report.stage == stage) break;
        auto raw = readChart(dir, stage + ".stdout.log", stage);
        if (raw.rows.isEmpty()) raw = readChart(dir, stage + ".stderr.log", stage);
        if (!raw.rows.isEmpty()) { report = std::move(raw); break; }
    }
    std::stable_sort(report.rows.begin(), report.rows.end(), [](const BspCapacity& a, const BspCapacity& b) {
        return a.fraction() > b.fraction();
    });
    return report;
}
} // namespace gams
