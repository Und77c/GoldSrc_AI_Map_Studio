#pragma once
#include "adapter.h"
#include "carve_seams.h"
#include <QDir>
#include <QSet>
#include <QJsonArray>

namespace gams {
struct PrecisionBsp {
    CarveSeamResult surfaces;
    QByteArray portals, csgLog, bspLog;
    QJsonArray attempts;
    int scale = 0;
    QHash<QByteArray, double> scaledVolumes;
};
QByteArray surfaceExtents(const QByteArray& bsp);
bool isLeafConflict(const QString& line);
PrecisionBsp retryPrecisionBuild(const MapDocument& map, const QByteArray& original, const QDir& build,
                                CompilerAdapter& runner, const Command& csg, const Command& bsp,
                                const QString& csgHash, const QString& bspHash, int timeoutMs,
                                const QSet<QByteArray>& smallCarves, double threshold, bool leafConflict);
} // namespace gams
