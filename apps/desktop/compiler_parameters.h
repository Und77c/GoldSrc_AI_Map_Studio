#pragma once
#include "services/compiler/adapter.h"
#include <QMap>
#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace gams {
// A family-only source supplies the offline reference lists used by the manual.
struct ParameterSources {
    ParameterSources() = default;
    ParameterSources(QMap<Stage, Family> available) : families(std::move(available)) {}
    ParameterSources(Family main, ToolArchitecture arch, QString directory,
                     QMap<Stage, StageBackend> overrides, QMap<Stage, QString> programs);
    QMap<Stage, Family> families;
    std::optional<Family> main;
    ToolArchitecture architecture = ToolArchitecture::Auto;
    QString directory;
    QMap<Stage, StageBackend> overrides;
    QMap<Stage, QString> programs;
};

class CompilerParameters final : public QWidget {
  public:
    CompilerParameters(QStackedWidget* arguments, const QList<QComboBox*>& modes);
    ~CompilerParameters() override;
    void setSources(const ParameterSources& sources);
    void setContext(std::optional<Stage> expertStage);
    Family csgFamily() const { return families.value(Stage::CSG, Family::Mock); }
    void syncChecks(bool refreshEditor = true);

  private:
    struct Catalogs;
    std::unique_ptr<Catalogs> catalogs;
    void selectStage();
    void selectOption();
    void updateCheckedValue();
    void applyOption(bool enabled);
    int selectedIndex() const;
    QStackedWidget* arguments;
    QList<QComboBox*> modes;
    QMap<Stage, Family> families;
    QWidget* picker;
    QVBoxLayout* body;
    QLabel* title;
    QComboBox* stages;
    QComboBox* options;
    QListWidget* checklist;
    QLabel* heading;
    QLabel* status;
    QSpinBox* value;
    QDoubleSpinBox* decimal;
    QLineEdit* color;
    QLineEdit* operand;
    QComboBox* choices;
    QLabel* help;
    QPushButton* add;
    QPushButton* variables;
    bool syncingValue = false;
};
} // namespace gams
