#pragma once
#include <QList>
#include <QString>

namespace gams {
struct BspCapacity {
    QString name;
    qint64 used, limit;
    bool bytes, approximateUsed, approximateLimit;
    double fraction() const { return double(used) / double(limit); }
};

struct BuildCapacities {
    QList<BspCapacity> rows;
    QString stage, log;
};

BuildCapacities readBuildCapacities(const QString& archive);
} // namespace gams
