#pragma once
#include "services/ai/broker.h"
#include <QDialog>

namespace gams {
class RepairDialog final : public QDialog {
  public:
    RepairDialog(MapDraft& draft, const QList<int>& selection, const QString& findingId,
                 QWidget* parent = nullptr, inspector::Inputs inputs = {});
    RepairDialog(MapDraft& draft, const QList<int>& selection, const QStringList& findingIds,
                 QWidget* parent = nullptr, inspector::Inputs inputs = {});
    ~RepairDialog() override;

  protected:
    void done(int result) override;

  private:
    RepairDialog(MapDraft& draft, const QList<int>& selection, const QStringList& findingIds, QWidget* parent,
                 inspector::Inputs inputs, bool batch);
    ai::Broker broker_;
    bool applied_{};
};
} // namespace gams
