#pragma once
#include <QString>

class QWidget;
namespace gams {
QString chooseVisualResource(QWidget* parent, const QString& start, const QString& filter);
} // namespace gams
