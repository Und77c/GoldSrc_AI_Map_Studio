#pragma once
#include "core/fgd/catalog.h"
#include <QDialog>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTextBrowser;

namespace gams {
class MapDraft;
QString guidePurpose(const QString& key);
QString guideArticle(const QString& key);
QString explainField(const QString& key, const QString& name);

// Compact reference for the class currently staged in Object Properties.
class EntityHelp final : public QDialog {
  public:
    explicit EntityHelp(QWidget* parent);
    void present(const FgdCatalog& definitions, const QString& name, const QStringList& keys,
                 const QString& selectedKey);

  private:
    QLineEdit* search;
    QTextBrowser* page;
};

// The window keeps a read-only snapshot, never a pointer into an editable draft.
class EntityGuide final : public QDialog {
  public:
    explicit EntityGuide(QWidget* parent);
    QString currentClass() const { return current; }
    void present(const FgdCatalog& definitions, const MapDraft* draft, int id, bool multiple, bool rebuild = false);

  private:
    void browse(const QString& key);
    void showFields();
    void followSelection();
    FgdCatalog catalog;
    QString language, selected, current;
    QList<QPair<QString, QString>> pairs;
    int brushCount{};
    QLabel* context;
    QPushButton* follow;
    QListWidget* classes;
    QLineEdit *search, *fieldSearch;
    QTextBrowser *overview, *fields;
};
} // namespace gams
