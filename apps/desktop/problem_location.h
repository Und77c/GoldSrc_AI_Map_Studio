#pragma once
#include <QList>
#include <QPair>
#include <QString>
#include <QVector3D>
#include <optional>

namespace gams {
struct ProblemLocation {
    std::optional<QPair<int,int>> sourceNumbers;
    std::optional<QVector3D> point;
    QList<int> sides;
    explicit operator bool() const { return sourceNumbers.has_value() || point.has_value(); }
};
ProblemLocation parseProblemLocation(const QString& line);
}
