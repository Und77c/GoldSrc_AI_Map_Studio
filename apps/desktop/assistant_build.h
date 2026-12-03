#pragma once
#include "brush_reshape.h"
#include "services/ai/local_run.h"
#include <QWidget>
#include <functional>

namespace gams {
struct AssistantBuildContext {
    MapDraft* draft{};
    std::optional<SceneBrush> brush;
    QString texture;
    QJsonObject geometry() const;
};

struct AssistantBuildPreview {
    QString description;
    std::function<Result<bool>(MapDraft&)> apply;
};
Result<AssistantBuildPreview> previewAssistantBuild(const AssistantBuildContext&, const QJsonObject&);

bool configureAssistantProvider(QWidget* parent, std::optional<ai::LocalConfig>& current, QString& profileId);
} // namespace gams
