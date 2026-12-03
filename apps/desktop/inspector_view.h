#pragma once
#include "services/inspector/inspector.h"
#include <QDialog>
#include <QTableWidget>
#include <functional>

namespace gams {
QWidget* evidenceView(const QJsonObject& evidence, QWidget* parent = nullptr);
QTableWidget* semanticView(const QJsonObject& semantic, QWidget* parent = nullptr);
class InspectorDialog final : public QDialog {
  public:
    InspectorDialog(const inspector::Evidence& evidence, QWidget* parent = nullptr,
                    std::function<void(InspectorDialog&)> explain = {});
    int selectedEntity = -1;
    PairId selectedPair{};
    bool repairApplied{};
};
} // namespace gams
