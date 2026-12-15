#pragma once
#include <QString>

namespace gams::tutorials {
// Only this classification survives the report. Never treat map fields as tutorial queries.
enum class Problem {
    Unknown, Leak, PossibleLeak, Styles, Mixed, Extents, Clipnodes, Planes, Degenerate,
    Coplanar, Axes, OpenBrush, EmptySolid, Target, Blocked
};
Problem findingProblem(const QString& rule, const QString& description);
Problem questionProblem(const QString& question);
QString guideForQuestion(const QString& question);
} // namespace gams::tutorials
