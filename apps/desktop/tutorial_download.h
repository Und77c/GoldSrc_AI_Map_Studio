#pragma once
#include <QJsonObject>
class QWidget;
namespace gams {
QString downloadTutorialPackage(QWidget* parent, const QString& installRoot, const QJsonObject& labels,
                                const QJsonObject& release);
}
