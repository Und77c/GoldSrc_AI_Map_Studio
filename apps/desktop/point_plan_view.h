#pragma once
#include "services/ai/point_plan.h"
#include <QDialog>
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
    QTableWidget* points_{};
    bool applied_{};
};
} // namespace gams
