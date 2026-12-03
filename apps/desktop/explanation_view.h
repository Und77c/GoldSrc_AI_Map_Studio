#pragma once
#include "services/ai/local_run.h"
#include <QDialog>
#include <memory>

namespace gams {
class ExplanationDialog final : public QDialog {
  public:
    ExplanationDialog(MapDraft& draft, const QList<int>& selection, QWidget* parent = nullptr,
                      inspector::Inputs inputs = {});
    ~ExplanationDialog() override;
    int selectedEntity = -1;
    PairId selectedPair{};
    bool repairApplied{};

  private:
    ai::Broker broker_;
    std::unique_ptr<ai::LocalRun> run_;
    bool started_{};
};
} // namespace gams
