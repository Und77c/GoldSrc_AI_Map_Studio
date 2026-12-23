#pragma once
#include "core/project/result.h"
#include <QDialog>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QTableWidget>

namespace gams {
class BspView;
class EntityBrowser final : public QDialog {
  public:
    explicit EntityBrowser(QWidget* parent);
    static Result<EntityBrowser*> openBsp(QWidget* parent, const QString& path);
    void setGraph(const QJsonObject& graph);
    bool locate(const QString& sha256, int index);

  private:
    friend class BspPage;
    void keyPressEvent(QKeyEvent* event) override;
    void copyEntities();
    void copyRows(const QSet<int>& ids);
    void copyBspChain(const QSet<int>& ids);
    void setupBspSelection(BspView* perspective, const QString& shapeLibraryDirectory = {});
    void showBspEntityMenu(int row, QPoint globalPosition, const QString& shapeLibraryDirectory);
    void showBspProperties(int row);
    void saveBspEntities(const QSet<int>& rows, const QString& shapeLibraryDirectory);
    void showBspFeedback(const QString& message);
    void showBspGraph(const QString& shapeLibraryDirectory = {}, int focusRow = -1);
    void setupReport();
    void filterEntities();
    void clearFilters();
    BspView* view{};
    QLabel feedback;
    void showProperties(int index);
    void refreshFieldHints();
    void showLinks(int row);
    QJsonArray records;
    QJsonObject definitions;
    QHash<QString, QList<QPair<int, int>>> incoming;
    QString digest;
    QLabel identity;
    QListWidget entities, links;
    QTableWidget properties;
};
} // namespace gams
