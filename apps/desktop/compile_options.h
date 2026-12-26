#pragma once
#include "compiler_parameters.h"
#include "core/project/result.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QJsonObject>
#include <QLineEdit>
#include <QMap>
#include <QSettings>
#include <QSpinBox>
#include <optional>
#include <functional>

namespace gams {
enum class CompileAction { SaveOptions, StartBuild };

struct RecordedBuildQuality {
    QString vis, rad, profile;
    static std::optional<RecordedBuildQuality> fromManifest(const QJsonObject& manifest);
};

class CompileOptions final : public QDialog {
  public:
    CompileOptions(QSettings& settings, const QString& visMode, const QString& radMode, QWidget* parent,
                   const QString& historicalProfile = {}, CompileAction action = CompileAction::SaveOptions,
                   const QString& seedDirectory = {}, std::function<bool(bool)> prepareBuild = {},
                   std::function<void()> configureTools = {},
                   std::function<ParameterSources()> parameterSources = {}, bool offerTerrainLayers = false,
                   std::function<void()> editLights = {}, std::function<QString()> lightFilePath = {});
    void addBuildLimits(QComboBox& outputMode, QSpinBox& threads, QSpinBox& timeout);
    QSize sizeHint() const override;
    static QString selectedProfileName(const QSettings& settings, const QString& visMode, const QString& radMode);
    QString seedDirectory() const;
    QString visMode() const { return vis.currentData().toString(); }
    QString radMode() const { return rad.currentData().toString(); }
    bool useTerrainLayers() const { return layeredTerrain && layeredTerrain->isEnabled() && layeredTerrain->isChecked(); }

  private:
    QVariantMap copyPlans;
    bool validProfilePlan{};
    Result<std::optional<int>> savedBounces{std::optional<int>{}};
    QComboBox csg, bsp, vis, rad;
    QLineEdit* seed{};
    QCheckBox* layeredTerrain{};
};
} // namespace gams
