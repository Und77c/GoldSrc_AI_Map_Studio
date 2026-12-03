#pragma once
#include <QVariantMap>
#include <QStringList>

namespace gams {
QString localSteamRoot();
QStringList installedModelRoots(const QString& profile, const QStringList& fgds,
                                const QVariantMap& resources, const QString& steamRoot);
}
