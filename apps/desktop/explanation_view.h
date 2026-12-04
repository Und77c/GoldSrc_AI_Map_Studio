#pragma once
#include "services/ai/broker.h"
#include <QDialog>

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
};
} // namespace gams
