#pragma once
#include "problem_location.h"
#include "services/tutorials/troubleshooting.h"
#include <QStringList>
#include <QSet>
#include <QUuid>

namespace gams {
class MapDraft;
struct BuildRequest;
struct Report;

// One window, one F9 run. Keep no draft pointers, paths or full logs.
class BuildEvidence {
  public:
    void begin(const BuildRequest& request);
    void finish(const QString& directory, const QString& status, const Report& report);
    QStringList summary(const MapDraft* draft) const;
    enum class State { Missing, Stale, Derived, Running, Cancelled, TimedOut, Failed, Leak, Partial, Entities, Warning, Passed };
    State state(const MapDraft& draft) const;
    QList<tutorials::Problem> problems(const MapDraft& draft) const;
    QString firstDiagnostic(const MapDraft& draft) const {
        return problems(draft).isEmpty() ? QString{} : diagnostics.value(0);
    }
    bool pending() const { return running; }
    struct Site {
        ProblemLocation location;
        int line{};
        QString group;
    };
    QUuid runId() const { return token; }
    Site site(const MapDraft& draft, int index) const;
    bool cleared(const MapDraft& draft, const QUuid& previousRun, const QString& group) const;
  private:
    QUuid token;
    QList<Site> sites;
    QSet<QString> warnings;
    QUuid document;
    quint64 revision{};
    QString mapHash, run, outcome;
    QStringList diagnostics;
    QList<tutorials::Problem> classifications;
    enum class Scope { Full, Partial, Entities } scope{};
    bool derived{}, running{}, firstErrorLeak{};
};
QString firstBuildAdvice(const QList<tutorials::Problem>& problems);
} // namespace gams
