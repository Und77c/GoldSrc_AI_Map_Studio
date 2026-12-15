#pragma once
#include <QStringList>
class QWidget;
namespace gams {
QWidget* createSkyPreview(QWidget* parent, const QStringList& roots);
QString chooseSkyBox(QWidget* parent, const QStringList& roots, const QString& current);
} // namespace gams
