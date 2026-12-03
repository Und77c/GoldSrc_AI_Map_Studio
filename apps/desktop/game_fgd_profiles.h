#pragma once
#include <QSettings>
#include "services/compiler/adapter.h"

namespace gams {
struct CompilerResources {
    QStringList fgds;
    QStringList wads;
};
QString sharedCompilerResourceDirectory();
CompilerResources compilerResources(Family family, const QString& directory,
                                    ToolArchitecture architecture = ToolArchitecture::Auto,
                                    const QString& sharedDirectory = sharedCompilerResourceDirectory());
inline const QString csFgdOriginal = QStringLiteral(":/fgd/Counter-Strike/counter-strike.fgd");
inline const QString csFgdChinese = QStringLiteral(":/fgd/Counter-Strike/counter-strike.zh-CN.fgd");
QStringList bundledGameFgds(const QString& profile);
QVariantMap gameProfiles(const QSettings& settings);
Family profileCompilerFamily(const QString& profile, const QVariantMap& saved);
QStringList activeGameFgds(const QSettings& settings);
QString map2PropDefinition(const QString& program, const QString& overrideFile);
QString configuredMap2PropDefinition(const QSettings& settings);
}
