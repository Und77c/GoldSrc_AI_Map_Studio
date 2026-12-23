#pragma once
#include "draft.h"

namespace gams {
const QStringList& bindableBrushClasses();
const QStringList& pointTriggerClasses();
PointFields pointCreationFields(const QString& type, const QString& origin);
inline constexpr int defaultCounterCount = 2;
int triggerCounterCount(const QString& value);
Result<bool> setTriggerCounterCount(MapDraft&, quint64 revision, int id, int count);
std::optional<double> triggerAutoDelay(const QString& value);
Result<bool> setTriggerAutoDelay(MapDraft&, quint64 revision, int id, const QString& value);

struct ManagerOutput {
    int row;
    QString key, target, delay;
};
inline constexpr int maxManagerOutputs = 16;
QString managerOutputTarget(const QString& key);
QList<ManagerOutput> managerOutputs(const MapDraft&, int manager);

struct ConnectionPlan {
    QString name;
    QList<PairEdit> changes;
};
struct DoorConnection {
    int source, door; // Stable IDs in selection order, including point controllers.
    bool validFor(const MapDraft&) const;
    static bool accepts(const MapDraft&, int source, const QString& destination, bool solid);
    Result<ConnectionPlan> plan(const MapDraft&, quint64 expectedRevision,
                                std::optional<QString> managerDelay = {}) const;
    Result<QString> apply(MapDraft&, quint64 expectedRevision, std::optional<QString> managerDelay = {}) const;
};
} // namespace gams
