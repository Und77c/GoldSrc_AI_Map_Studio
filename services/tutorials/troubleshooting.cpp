#include "troubleshooting.h"
#include <QHash>
#include <QRegularExpression>

namespace gams::tutorials {
namespace {
using P = Problem;
struct Signature {
    const char* text;
    Problem problem;
};
constexpr Signature signatures[] = {
    {"mixed face contents", P::Mixed}, {"bad surface extents", P::Extents},
    {"max_map_clipnodes", P::Clipnodes}, {"max_map_planes", P::Planes},
    {"plane with no normal", P::Degenerate}, {"brush with coplanar faces", P::Coplanar},
    {"has a coplanar plane", P::Coplanar}, {"too many light styles on a face", P::Styles},
    {"leak in hull", P::Leak}
};
bool wordChar(QChar c) {
    return c.unicode() < 128 && (c.isLetterOrNumber() || c == '_');
}
Problem signature(const QString& text, bool atStart) {
    for (const auto& [label, problem] : signatures) {
        const auto token = QLatin1StringView(label);
        const auto i = text.indexOf(token);
        if (i < 0 || (i && (atStart || wordChar(text.at(i-1))))) continue;
        const auto end = i + token.size();
        if (end == text.size() || !wordChar(text.at(end))) return problem;
    }
    return P::Unknown;
}
} // namespace

Problem findingProblem(const QString& rule, const QString& description) {
    static const QHash<QString, Problem> rules{
        {"compiler.leak", P::Leak}, {"map.possible_leak", P::PossibleLeak},
        {"compiler.rad_style_overflow", P::Styles}, {"map.degenerate_plane", P::Degenerate},
        {"map.duplicate_plane", P::Coplanar}, {"map.opposite_plane", P::Coplanar},
        {"map.invalid_texture_axes", P::Axes}, {"map.open_brush", P::OpenBrush},
        {"map.empty_solid_entity", P::EmptySolid}, {"map.missing_entity_target", P::Target},
        {"map.teleport_target", P::Target}, {"map.spawn_blocked", P::Blocked},
        {"map.teleport_blocked", P::Blocked}
    };
    if (rule != "compiler.output") return rules.value(rule, P::Unknown);
    // Match only a diagnostic heading, never a filename or a quotation later in the line.
    static const QRegularExpression prefix(
        R"(^(?:(?:(?:sd)?hl(?:csg|bsp|vis|rad)(?:_x64)?|qcsg|qbsp2|vis|qrad|hltools)(?:\.exe)?\s*:\s*)?)"
        R"([* ]*(?:fatal(?: error)?|error|warning)\s*[:*]+\s*(?:entity \d+,\s*brush \d+(?:,\s*side \d+)?:\s*)?=*\s*)");
    const auto line = description.left(320).simplified().toLower();
    const auto match = prefix.match(line);
    return match.hasMatch() ? signature(line.mid(match.capturedEnd()), true) : P::Unknown;
}

Problem questionProblem(const QString& question) {
    const auto q = question.simplified().toLower();
    if (auto p = signature(q, false); p != P::Unknown) return p;
    if (q.contains("疑似漏图") || q.contains("疑似漏点")) return P::PossibleLeak;
    if (q.contains("漏点") || q.contains("漏图") || q.contains("点文件") ||
        q.contains("map is not sealed") || q == "leak" || q.contains("leak 怎么")) return P::Leak;
    if (q.contains("样式溢出") || q.contains("光照样式过多") || q.contains("lightstyle overflow")) return P::Styles;
    if (q.contains("无效贴图轴") || q.contains("贴图轴共线")) return P::Axes;
    if (q.contains("笔刷未封闭") || q.contains("固体未封闭")) return P::OpenBrush;
    if (q.contains("面共线") || q.contains("退化面")) return P::Degenerate;
    if (q.contains("共面冲突") || q.contains("重复平面")) return P::Coplanar;
    return P::Unknown;
}

QString guideForQuestion(const QString& question) {
    const auto q = question.simplified().toLower();
    const bool button = q.contains("按钮") || q.contains("开关");
    if (q.contains("联锁") || q.contains("双开关") ||
        (button && (q.contains("都按") || q.contains("同时按") || q.contains("共同解锁") ||
                    (q.contains("两个") && q.contains("才能")))))
        return "interlock";
    if (q.contains("定时触发") || q.contains("延迟触发") ||
        (button && (q.contains("延时") || q.contains("延迟") || q.contains("先开灯再"))))
        return "sequence";
    static const QRegularExpression hint(R"((?:^|[^a-z0-9_])hint(?:$|[^a-z0-9_]))");
    if (q.contains("可见性分割") || (hint.match(q).hasMatch() &&
        (q == "hint" || q.contains("skip") || q.contains("brush") ||
         q.contains("拐角") || q.contains("掉帧") || q.contains("怎么") || q.contains("优化")))) return "hint";
    if (q.contains("r_speeds") || q.contains("wpoly") || q.contains("epoly")) return "rspeeds";
    if (q.contains("掉帧") || q.contains("地图卡顿")) return "visibility";
    if (q.contains("全黑") && (q.contains("灯") || q.contains("地图") || q.contains("编译"))) return "light";
    if (q.contains("铁丝网") || q.contains("镂空纹理")) return "mask";
    if (q.contains("动画纹理") || q.contains("动画贴图")) return "animation";
    if (q.contains("水纹理") || q.contains("水面贴图")) return "water";
    if (q.contains("凹固体") || q.contains("凹形笔刷")) return "convex";
    if (q.contains("点实体") && q.contains("固体实体")) return "entities";
    if (q.contains("编译流程") || (q.contains("csg") && q.contains("vis") && q.contains("rad"))) return "compile";
    return {};
}
} // namespace gams::tutorials
