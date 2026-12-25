#pragma once
#include "services/inspector/inspector.h"
#include <QDialog>

namespace gams {
class ExplanationDialog final : public QDialog {
  public:
    ExplanationDialog(MapDraft& draft, const QList<int>& selection, const inspector::Evidence& report,
                      QWidget* parent = nullptr, inspector::Inputs inputs = {});
    int selectedEntity = -1;
    PairId selectedPair{};
    bool repairApplied{};

};
} // namespace gams
