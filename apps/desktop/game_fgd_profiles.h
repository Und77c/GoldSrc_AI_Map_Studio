#pragma once
#include <QSettings>
#include "services/compiler/adapter.h"

namespace gams {
struct CompilerResources {
    QStringList fgds;
    QStringList wads;
};
CompilerResources configuredResources(const QSettings& settings, Family main, const QString& directory);
CompilerResources compilerResources(Family family, const QString& directory,
                                    ToolArchitecture architecture = ToolArchitecture::Auto,
                                    const QString& sharedDirectory = sharedCompilerResourceDirectory());
inline const QString csFgdOriginal = QStringLiteral(":/fgd/Counter-Strike/counter-strike.fgd");
inline const QString csFgdChinese = QStringLiteral(":/fgd/Counter-Strike/counter-strike.zh-CN.fgd");
QMap<QString, QString> compilerCaptions(const QStringList& games, const QStringList& compilers);
QStringList bundledGameFgds(const QString& profile);
QVariantMap gameProfiles(const QSettings& settings);
QString activeGameProfile(const QSettings& settings);
Family automaticCompiler(ToolArchitecture system = ToolArchitecture::Auto, const QString& applicationDirectory = {});
Family configuredCompiler(const QSettings& settings, const QString& profile, const QVariantMap& saved);
Family profileCompilerFamily(const QString& profile, const QVariantMap& saved);
QStringList activeGameFgds(const QSettings& settings);
}
