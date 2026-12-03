#pragma once
#include "core/project/result.h"
#include <QJsonObject>
#include <QStringList>
namespace gams {
Result<QJsonObject> importScene(const QByteArray& bsp, const QStringList& wadPaths = {});
Result<QByteArray> readPreviewInput(const QString& path);
} // namespace gams
