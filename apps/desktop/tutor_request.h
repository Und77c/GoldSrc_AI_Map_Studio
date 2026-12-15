#pragma once
#include <QUrl>
#include <QUuid>
#include <QStringList>
#include <optional>

class QWidget;
namespace gams {
// Only user-reviewed teaching material belongs here. No editor handles or document IDs.
struct TutorRequest {
    int port{};
    QString model, question;
    QStringList references;
    QString requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QStringList courses; // One whitelist entry per numbered reference in suggestion mode.
    bool gemini{};
    static QString geminiModel() { return QStringLiteral("gemini-3.1-flash-lite"); }
    QUrl url() const;
    QByteArray body() const;
    bool valid() const;
};
struct TutorReply {
    QString explanation;
    QString course;
    int httpStatus{};
};
TutorReply validateTutorReply(const QByteArray& bytes, const TutorRequest& request);
bool previewTutorRequest(QWidget* parent, TutorRequest& request, const QString& optionalStep);
} // namespace gams
