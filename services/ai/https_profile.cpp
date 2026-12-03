#include "https_profile.h"
#include <QJsonDocument>
#include <QUuid>
#include <algorithm>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dpapi.h>
#endif

namespace gams::ai {
namespace {
constexpr auto profilesGroup = "ai/httpsProfilesV2";
QString profileKey(const QString& id) {
    if (id == legacyProfileId)
        return httpsProfileKey;
    const QUuid uuid(id);
    if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != id)
        return {};
    return QString(profilesGroup) + '/' + id;
}
}
QList<HttpsProfileEntry> httpsProfiles(QSettings& settings) {
    settings.beginGroup(profilesGroup);
    auto ids = settings.childKeys();
    settings.endGroup();
    if (settings.contains(httpsProfileKey))
        ids.prepend(legacyProfileId);
    QList<HttpsProfileEntry> entries;
    for (const auto& id : ids) {
        const auto key = profileKey(id);
        if (key.isEmpty())
            continue;
        const auto name = settings.value(key).toMap().value("name").toString();
        entries.append({id, name.isEmpty() ? (id == legacyProfileId ? QString("默认配置") : id) : name});
    }
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return entries;
}
Result<bool> clearHttpsProfile(QSettings& settings, const QString& id) {
    const auto key = profileKey(id);
    if (key.isEmpty())
        return Error{"INVALID_PROFILE_ID", "请选择要清除的配置。", {}};
    settings.remove(key);
    if (settings.value(activeProfileKey).toString() == id)
        settings.remove(activeProfileKey);
    settings.sync();
    if (settings.status() != QSettings::NoError || settings.contains(key))
        return Error{"SETTINGS_REMOVE_FAILED", "清除失败，请检查当前用户设置的写入权限。", {}};
    return true;
}

Result<bool> saveHttpsProfile(QSettings& settings, const LocalConfig& config, const QString& id,
                              const QString& name) {
#ifdef Q_OS_WIN
    const auto key = profileKey(id);
    const auto label = name.trimmed();
    const bool legacyFormat = id == legacyProfileId && label == "默认配置";
    if (key.isEmpty() || label.isEmpty() || label.size() > 64)
        return Error{"INVALID_PROFILE_NAME", "请输入 1 至 64 个字符的配置名称。", {}};
    for (const auto& entry : httpsProfiles(settings))
        if (entry.id != id && entry.name.compare(label, Qt::CaseInsensitive) == 0)
            return Error{"DUPLICATE_NAME", "已有同名配置，请换一个名称。", {}};
    if (!prepareConnectionTest(config).problem.isEmpty())
        return Error{"INVALID_PROFILE", "请检查接口地址、模型 ID 和 API Key。", {}};
    auto plain = QJsonDocument(QJsonObject{{"endpoint", config.endpoint}, {"model", config.model},
                                           {"key", config.apiKey}}).toJson(QJsonDocument::Compact);
    DATA_BLOB input{DWORD(plain.size()), reinterpret_cast<BYTE*>(plain.data())}, sealed{};
    const bool encrypted = CryptProtectData(&input, L"GAMS HTTPS profile", nullptr, nullptr, nullptr,
                                            CRYPTPROTECT_UI_FORBIDDEN, &sealed);
    SecureZeroMemory(input.pbData, input.cbData);
    if (!encrypted)
        return Error{"PROTECTION_FAILED", "Windows 无法加密配置，请重试。", {}};
    const QByteArray value(reinterpret_cast<const char*>(sealed.pbData), sealed.cbData);
    LocalFree(sealed.pbData);
    if (legacyFormat)
        settings.setValue(key, value);
    else
        settings.setValue(key, QVariantMap{{"name", label}, {"sealed", value}});
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return Error{"SETTINGS_WRITE_FAILED", "保存失败，请检查当前用户设置的写入权限。", {}};
    return true;
#else
    Q_UNUSED(settings);
    Q_UNUSED(config);
    Q_UNUSED(id);
    Q_UNUSED(name);
    return Error{"UNSUPPORTED", "此平台尚不支持安全保存 API Key。", {}};
#endif
}

Result<LocalConfig> loadHttpsProfile(const QSettings& settings, const QString& id) {
    const Error unreadable{"PROFILE_UNREADABLE", "无法读取已保存的配置，请重新填写并测试连接。", {}};
#ifdef Q_OS_WIN
    const auto key = profileKey(id);
    if (key.isEmpty())
        return unreadable;
    const auto record = settings.value(key);
    auto value = record.metaType().id() == QMetaType::QVariantMap ? record.toMap().value("sealed").toByteArray()
                                                                  : record.toByteArray();
    if (value.isEmpty() || value.size() > 64 * 1024)
        return unreadable;
    DATA_BLOB input{DWORD(value.size()), reinterpret_cast<BYTE*>(value.data())}, plain{};
    if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &plain))
        return unreadable;
    const auto object = QJsonDocument::fromJson(QByteArray::fromRawData(
        reinterpret_cast<const char*>(plain.pbData), plain.cbData)).object();
    SecureZeroMemory(plain.pbData, plain.cbData);
    LocalFree(plain.pbData);
    LocalConfig config{object.value("endpoint").toString(), object.value("model").toString(), {}};
    config.service = ModelService::HttpsApi;
    config.apiKey = object.value("key").toString();
    if (!prepareConnectionTest(config).problem.isEmpty())
        return unreadable;
    return config;
#else
    Q_UNUSED(settings);
    Q_UNUSED(id);
    return unreadable;
#endif
}
} // namespace gams::ai
