#pragma once
#include <QHash>
#include <QStringList>
#include <QVector3D>
#include <functional>
class QWidget;
namespace gams {
bool editTextureLightDialog(QWidget* parent, const QString& path, QStringList textures, const QString& selected,
                            QWidget* viewport = nullptr,
                            const std::function<void(const QHash<QString, QVector3D>&, int bounces)>& preview = {});
}
