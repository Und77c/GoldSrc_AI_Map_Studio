#pragma once
#include <QStringList>
#include <QMap>
class QWidget;
namespace gams {
QWidget* createSkyPreview(QWidget* parent, const QStringList& roots);
class MapDocument;
void inheritSkyDirectory(const MapDocument&, const QString& source, const QString& target);
struct SkyChoice {
    QString name, directory;
};
SkyChoice chooseSkyBox(QWidget* parent, const QStringList& roots, const SkyChoice& current);
QMap<QString, QString> skyDirectories(const QString& mapPath);
void rememberSkyDirectory(const QString& mapPath, const SkyChoice& choice);
} // namespace gams
