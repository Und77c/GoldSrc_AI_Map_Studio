#pragma once
#include <QStringList>
class QWidget;
namespace gams {
QString chooseSkyBox(QWidget* parent, const QStringList& roots, const QString& current);
} // namespace gams
