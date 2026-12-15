#pragma once
#include "brush_clipboard.h"
#include <QDir>

namespace gams {
struct ShapeCategory {
    QString id, label;
};

class ShapeLibrary {
  public:
    explicit ShapeLibrary(QDir directory) : directory_(std::move(directory)) {}
    static QStringList terrainNames();
    static Result<BrushClipboard> terrain(int index);
    QList<ShapeCategory> categories() const;
    QStringList savedNames(const QString& category = {}) const;
    Result<bool> save(QString name, const MapDraft&, const BrushKeys&, const QString& category = {}) const;
    Result<bool> saveFragment(QString name, const BrushClipboard&, const QString& category = {}) const;
    Result<QByteArray> readEntry(QString name, const QString& category = {}) const;
    Result<BrushClipboard> load(QString name, const QString& category = {}) const;

  private:
    Result<QDir> categoryDir(const QString& category) const;
    Result<QString> entryPath(QString name, const QString& category) const;
    QDir directory_;
};
} // namespace gams
