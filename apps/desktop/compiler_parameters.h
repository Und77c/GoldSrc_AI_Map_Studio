#pragma once
#include "services/compiler/adapter.h"
#include <QMap>
#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;

namespace gams {
class CompilerParameters final : public QWidget {
  public:
    CompilerParameters(QStackedWidget* arguments, std::function<void(Stage, const QString&)> setMode);
    void setContext(const QMap<Stage, Family>& available, std::optional<Stage> expertStage);

  private:
    void selectStage();
    void selectOption();
    void appendOption();
    QStackedWidget* arguments;
    std::function<void(Stage, const QString&)> setMode;
    QMap<Stage, Family> families;
    QWidget* picker;
    QLabel* title;
    QComboBox* stages;
    QComboBox* options;
    QSpinBox* value;
    QDoubleSpinBox* decimal;
    QLineEdit* color;
    QLineEdit* operand;
    QComboBox* choices;
    QLabel* help;
    QPushButton* add;
    QPushButton* variables;
};
} // namespace gams
