#include "build_evidence.h"
#include "ui_language.h"
#include "services/compiler/build.h"
#include <QDir>

namespace gams {
namespace {
QString diagnosticGroup(const Finding& item) {
    const auto kind = tutorials::findingProblem(item.rule_id,item.description);
    if (kind == tutorials::Problem::Unknown) return item.rule_id;
    if (kind == tutorials::Problem::PossibleLeak) return QString::number(int(tutorials::Problem::Leak));
    return QString::number(int(kind));
}
} // namespace

void BuildEvidence::begin(const BuildRequest& request) {
    *this = {};
    if (!request.draft || !request.snapshotBuild.isEmpty()) return;
    token = QUuid::createUuid();
    const auto& input = *request.draft;
    document = QUuid(input.documentId);
    revision = input.revision;
    mapHash = input.map.sha256();
    derived = request.useMap2Prop || request.map2Curve.has_value() ||
              !input.unfilteredMapHash.isEmpty() || !input.preTerrainLayerMapHash.isEmpty();
    if (request.options.onlyEntities) scope = Scope::Entities;
    else if (request.single || !request.includeCsg || !request.includeBsp || !request.includeVis || !request.includeRad)
        scope = Scope::Partial;
    running = true;
}

void BuildEvidence::finish(const QString& directory, const QString& status, const Report& report) {
    if (!running) return;
    running = false;
    run = directory.isEmpty() ? QString() : QDir(directory).dirName().left(80);
    outcome = status;
    // Visible diagnostics are capped at three. A fourth warning can still be
    // the original issue. Retain only its category, never the full log.
    for (const auto& item : report.items)
        if (item.severity == "WARNING") warnings.insert(diagnosticGroup(item));
    // Keep errors ahead of warnings. Non-log locations may contain absolute paths.
    for (const auto* severity : {"ERROR", "WARNING"}) {
        for (const auto& item : report.items) {
            if (item.severity != severity) continue;
            if (diagnostics.isEmpty() && item.severity == "ERROR")
                firstErrorLeak = item.rule_id == "compiler.leak";
            const auto where = item.location.startsWith("build.log:") ? item.location.left(40) : item.rule_id.left(64);
            classifications << tutorials::findingProblem(item.rule_id, item.description);
            // The compiler report and preflight use different location formats.
            // Do not parse translated advice, suggestions, links or user questions.
            auto place = parseProblemLocation(item.location);
            const bool log = item.location.startsWith("build.log:");
            if (!place && log) place = parseProblemLocation(item.description);
            sites << Site{place, log ? item.location.mid(10).toInt() : 0, diagnosticGroup(item)};
            diagnostics << item.severity + "  " + where + "  " + item.description.simplified().left(320);
            if (diagnostics.size() == 1 && !item.suggestion.isEmpty())
                diagnostics.last() += "\n→ " + item.suggestion.simplified().left(180);
            if (diagnostics.size() == 3) return;
        }
    }
}

bool BuildEvidence::cleared(const MapDraft& draft, const QUuid& previousRun, const QString& group) const {
    if (previousRun.isNull() || previousRun == token) return false;
    const auto result = state(draft);
    return result == State::Passed || (result == State::Warning && !group.isEmpty() && !warnings.contains(group));
}

BuildEvidence::Site BuildEvidence::site(const MapDraft& draft, int index) const {
    if (index < 0 || index >= problems(draft).size()) return {};
    return sites.at(index);
}

QList<tutorials::Problem> BuildEvidence::problems(const MapDraft& draft) const {
    switch (state(draft)) {
    case State::Leak:
    case State::Failed:
    case State::Warning:
    case State::Partial:
    case State::Entities:
        return classifications;
    default:
        return {};
    }
}

BuildEvidence::State BuildEvidence::state(const MapDraft& draft) const {
    if (document.isNull() || document != draft.documentId()) return State::Missing;
    if (draft.revision() != revision || (!derived && draft.document().sha256() != mapHash)) return State::Stale;
    if (derived) return State::Derived;
    if (running) return State::Running;
    if (outcome == "cancelled") return State::Cancelled;
    if (outcome == "timed_out") return State::TimedOut;
    if (firstErrorLeak) return State::Leak;
    if (outcome != "succeeded" || diagnostics.value(0).startsWith("ERROR  ")) return State::Failed;
    if (scope == Scope::Entities) return State::Entities;
    if (scope == Scope::Partial) return State::Partial;
    return diagnostics.isEmpty() ? State::Passed : State::Warning;
}

QStringList BuildEvidence::summary(const MapDraft* draft) const {
    if (!draft || document.isNull() || draft->documentId() != document) return {};
    const auto label = running ? uiText("正在编译") :
        outcome == "succeeded" && diagnostics.value(0).startsWith("ERROR  ") ? uiText("编译失败") :
        outcome == "succeeded" && !diagnostics.isEmpty() ? uiText("编译成功，仍有警告需要核对。") :
        outcome == "succeeded" ? uiText("编译成功") : outcome == "failed" ? uiText("编译失败") :
        outcome == "cancelled" ? uiText("已取消编译") : outcome == "timed_out" ? uiText("编译超时") : outcome;
    const auto kind = scope == Scope::Entities ? uiText("仅更新实体") :
                      scope == Scope::Partial ? uiText("局部编译") : uiText("完整编译");
    QStringList result{"F9 · r" + QString::number(revision) + " · " + kind + " · " + label};
    if (!run.isEmpty()) result << run;
    if (draft->revision() != revision || (!derived && draft->document().sha256() != mapHash))
        result << uiText("旧编译记录，当前草稿已改变。");
    else if (derived)
        result << uiText("编译使用了派生输入，不能代表完整草稿。");
    else
        result << uiText("当前草稿") + " · " + mapHash.left(12);
    return result + diagnostics;
}
} // namespace gams
