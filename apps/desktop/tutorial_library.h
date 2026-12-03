#pragma once

#include <QDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QPixmap>
#include "tutorial_pages.h"

class QComboBox;
class QCheckBox;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTextBrowser;

namespace gams {
struct TutorialMapContext {
    QString name, selectedClass, target;
    qsizetype entities = -1, brushes = 0, targetMatches = 0;
};
class TutorialLibrary final : public QDialog {
  public:
    explicit TutorialLibrary(QWidget* parent = nullptr, const QString& dataDirectory = {});
    static QString answer(const QString& question, const TutorialMapContext& map = {});
    bool installArt(const QString& file);

  private:
    void refresh();
    void showArticle();
    void readInstalledArt();
    void viewImage(const QPixmap& image);
    TutorialPages pages_;
    QComboBox *language_, *section_;
    QLineEdit* query_;
    QListWidget* results_;
    QTextBrowser* reader_;
    QPushButton *install_, *zoom_, *openPages_, *download_;
    QCheckBox* original_;
    QJsonObject art_;
    QString artPath_;
    QPixmap currentImage_;
};
} // namespace gams
