#pragma once
#include "services/ai/local_run.h"
#include <QDialog>
#include <memory>
class QTableWidget;
namespace gams {
class PointPlanDialog final : public QDialog {
  public:
    PointPlanDialog(MapDraft& draft, QWidget* parent = nullptr, inspector::Inputs inputs = {});
    ~PointPlanDialog() override;
    QList<int> createdEntities;

  protected:
    void done(int result) override;

  private:
    void addRow();
    ai::PointPlan session_;
    std::unique_ptr<ai::LocalRun> run_;
    QTableWidget* points_{};
    bool applied_{};
};
} // namespace gams
