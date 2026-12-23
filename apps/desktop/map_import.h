#pragma once
#include "core/map_core/document.h"
#include "brush_scene.h"
#include <QTemporaryDir>
#include <memory>

class QWidget;
namespace gams {
QStringList pickMapFiles(QWidget* parent, const QString& projectRoot, QString& filter);
QString mapOpenFilters();
bool openBspIfSelected(QWidget* parent, const QString& path);
QString mapOpenDirectory(const QString& fallback);
struct RecentMap {
    QString path;
    QString filter;
};
QList<RecentMap> recentMaps();
void rememberRecentMap(const QString& sourcePath, const QString& filter = {});
void forgetRecentMap(const QString& sourcePath);
void rememberOpenedMap(const QString& sourcePath, const QString& filter = {});
struct OpenedMap {
    MapDocument document;
    QString draftPath;
    std::shared_ptr<QTemporaryDir> imported;
};
// Lives only for an open transaction. The scene is unfiltered, in document order.
struct PreparedMapScene {
    BrushScene scene;
    BrushMeshCache cache;
    bool built{};
};
Result<OpenedMap> readEditorMap(const QString& path, const QString& filter, PreparedMapScene* prepared = nullptr);
} // namespace gams
