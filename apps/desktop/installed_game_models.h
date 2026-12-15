#pragma once
#include <QVariantMap>
#include <QStringList>

namespace gams {
QString localSteamRoot();
QString gameModFolder(const QString& profile);
QStringList installedModelRoots(const QString& profile, const QStringList& fgds,
                                const QVariantMap& resources, const QString& steamRoot);
}
