#pragma once
#include "core/map_core/draft.h"
#include <QJsonObject>

namespace gams::ai {
// Host-created completion evidence. No prompts, capabilities or unselected field values.
QJsonObject makeRepairRecord(const QJsonObject& proposal, const QJsonObject& committed, bool acknowledged);
Result<QByteArray> repairRecordExport(const QJsonObject& record, const MapDraft& observed);
Result<bool> saveRepairRecord(const QString& path, const QByteArray& reviewedBytes);
class RepairHistory final {
  public:
    bool append(const QJsonObject& record);
    void clear();
    const QList<QJsonObject>& records() const { return records_; }
    int dropped() const { return dropped_; }

  private:
    QList<QJsonObject> records_;
    int dropped_{};
};
} // namespace gams::ai
