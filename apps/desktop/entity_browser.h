#pragma once
#include <QDialog>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QTableWidget>

namespace gams {
class EntityBrowser final : public QDialog {
  public:
    explicit EntityBrowser(QWidget* parent);
    void setGraph(const QJsonObject& graph);
    bool locate(const QString& sha256, int index);

  private:
    void showProperties(int index);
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
