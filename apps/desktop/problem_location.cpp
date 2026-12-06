#include "problem_location.h"
#include <QRegularExpression>
#include <cmath>

namespace gams {
ProblemLocation parseProblemLocation(const QString& input) {
    ProblemLocation result;
    if (input.size() > 8192) return result;
    const auto line = input.trimmed();
    if (line.contains('\n') || line.contains('\r')) return result;
    static const QRegularExpression brush(
        R"(\bentity\s*[:#]?\s*(\d+)[\s,:-]+(?:brush|solid)\s*[:#]?\s*(\d+)\b(?:\s*,\s*(?:side\s+(\d+)|sides\s+(\d+)\s+and\s+(\d+))\b)?)",
        QRegularExpression::CaseInsensitiveOption);
    const auto match = brush.match(line);
    if (match.hasMatch()) {
        bool entityOk, brushOk;
        const int entity = match.captured(1).toInt(&entityOk);
        const int index = match.captured(2).toInt(&brushOk);
        if (entityOk && brushOk) result.sourceNumbers = qMakePair(entity, index);
        if (result.sourceNumbers && match.hasCaptured(3)) {
            bool ok;
            const int side = match.captured(3).toInt(&ok);
            if (ok) result.sides = {side};
        } else if (result.sourceNumbers && match.hasCaptured(5)) {
            bool firstOk, secondOk;
            const int first = match.captured(4).toInt(&firstOk), second = match.captured(5).toInt(&secondOk);
            if (firstOk && secondOk && first != second) result.sides = {first, second};
        }
    }

    static const QString number = R"(([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?))";
    static const QString separator = R"((?:\s*[,，]\s*|\s+))";
    static const QString triple = number + separator + number + separator + number;
    static const QRegularExpression patterns[]{
        QRegularExpression("^\\s*" + triple + "\\s*$"),
        QRegularExpression("\\(\\s*" + triple + "\\s*\\)"),
        QRegularExpression("\\[\\s*" + triple + "\\s*\\]"),
        QRegularExpression("(?:\\bat\\b|\\borigin\\b|\\bpoint(?:\\s+is)?\\b|@)\\s*:?\\s*" + triple + "(?=\\s*$|\\s*[)\\]]|\\s+[A-Za-z])",
                           QRegularExpression::CaseInsensitiveOption),
        QRegularExpression("\\bX\\s*[:=]\\s*" + number + "[,\\s]+Y\\s*[:=]\\s*" + number +
                           "[,\\s]+Z\\s*[:=]\\s*" + number + "(?![\\w.])", QRegularExpression::CaseInsensitiveOption)
    };
    for (const auto& pattern : patterns) {
        const auto coordinates = pattern.match(line);
        if (!coordinates.hasMatch()) continue;
        QVector3D point;
        bool valid = true;
        for (int axis = 0; axis < 3; ++axis) {
            bool ok;
            point[axis] = coordinates.captured(axis + 1).toFloat(&ok);
            valid &= ok && std::isfinite(point[axis]) && std::abs(point[axis]) <= 65535;
        }
        if (valid) result.point = point;
        break;
    }
    return result;
}
}
