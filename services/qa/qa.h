#pragma once
#include "core/bsp_core/bsp.h"
#include <QJsonArray>
#include <QJsonObject>
namespace gams {
struct Finding {
    QString rule_id, severity, description, location, suggestion;
};
enum class ReportLanguage { English, Chinese, Russian, Japanese, Korean };
struct Report {
    QList<Finding> items;
    QJsonObject stats;
    bool failed() const;
    QJsonObject json() const;
    QString html(bool includeEntityDetails = true, ReportLanguage language = ReportLanguage::English) const;
    Result<bool> save(const QString& dir) const;
};
QJsonArray describeLumps(const Bsp& bsp);
QJsonObject describeEntities(const Bsp& bsp);
Report evaluate(const Result<Bsp>& result);
Finding missingPlayerSpawn();
Result<bool> writeFile(const QString& path, const QByteArray& data);
} // namespace gams
