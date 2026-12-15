#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

namespace gams::tutorials {
const QJsonObject& catalog();
// Edition of the indexed source. Does not open the local article cache.
QString sourceDigest(const QString& url);
struct Reading {
    QString title, sourceTitle, url, site, digest, passage, id;
    QStringList steps;
    int paragraph = 0;
    bool fromLocalArticle = false;
};

// Returns a small, ordered set of passages and the associated localised practice notes.
QList<Reading> study(const QString& question, const QString& language, const QString& selectedClass = {});
bool planningQuestion(const QString& question);
} // namespace gams::tutorials
