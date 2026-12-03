#pragma once
#include "local_run.h"
#include <QSettings>

namespace gams::ai {
inline constexpr auto httpsProfileKey = "ai/httpsProfileV1";
inline constexpr auto legacyProfileId = "legacy";
inline constexpr auto activeProfileKey = "ai/activeHttpsProfile";
struct HttpsProfileEntry {
    QString id, name;
};
QList<HttpsProfileEntry> httpsProfiles(QSettings& settings);
Result<bool> saveHttpsProfile(QSettings& settings, const LocalConfig& config,
                              const QString& id = legacyProfileId, const QString& name = QStringLiteral("默认配置"));
Result<LocalConfig> loadHttpsProfile(const QSettings& settings, const QString& id = legacyProfileId);
Result<bool> clearHttpsProfile(QSettings& settings, const QString& id = legacyProfileId);
} // namespace gams::ai
