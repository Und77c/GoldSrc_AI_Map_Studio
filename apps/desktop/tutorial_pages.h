#pragma once
#include <QImage>
#include <QJsonObject>
#include <QTextBrowser>

namespace gams {
class TutorialPages {
  public:
    bool open(const QString& manifestPath);
    QString body(const QString& url, const QString& language = {}) const;
    bool translated(const QString& url, const QString& language) const;
    bool reviewed(const QString& url, const QString& language) const;
    bool append(QTextCursor& cursor, const QString& url, const QString& missingLabel, const QString& language = {}) const;
    QImage illustration(const QUrl& asset, int maxWidth = 0) const;

  private:
    QJsonObject pages_, images_;
    QJsonObject translations_, reviewed_;
    QString imageDirectory_;
};

class TutorialBrowser final : public QTextBrowser {
  public:
    explicit TutorialBrowser(const TutorialPages& pages) : pages_(pages) {}

  protected:
    QVariant loadResource(int type, const QUrl& url) override;

  private:
    const TutorialPages& pages_;
};
} // namespace gams
