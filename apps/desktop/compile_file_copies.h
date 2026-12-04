#pragma once
#include "services/compiler/build.h"
#include <QVariant>

class QWidget;
namespace gams {
QList<StageFileCopy> stageFileCopies(const QVariantList& rows);
std::optional<QVariantList> editStageFileCopies(QWidget* parent, Stage stage, const QVariantList& rows,
                                               const QString& defaultSource, bool addNew = false);
}
