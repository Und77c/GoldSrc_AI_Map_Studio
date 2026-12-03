#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

namespace gams::tutorials {
const QJsonObject& catalog();
QStringList originalParagraphs(const QString& url);
struct Reading {
    QString title, sourceTitle, url, site, digest, passage, id;
    QStringList steps;
    int paragraph = 0;
    bool fromLocalArticle = false;
};

// Returns a small, ordered set of passages and the associated localised practice notes.
QList<Reading> study(const QString& question, const QString& language, const QString& selectedClass = {});
QJsonArray modelReferences(const QString& question, const QString& selectedClass = {});
bool planningQuestion(const QString& question);
} // namespace gams::tutorials
