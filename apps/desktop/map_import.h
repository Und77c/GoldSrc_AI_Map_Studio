#pragma once
#include "core/map_core/document.h"
#include <QTemporaryDir>
#include <memory>

namespace gams {
QString mapOpenFilters();
QString mapOpenDirectory(const QString& fallback);
void rememberOpenedMapDirectory(const QString& sourcePath);
struct OpenedMap {
    MapDocument document;
    QString draftPath;
    std::shared_ptr<QTemporaryDir> imported;
};
Result<OpenedMap> readEditorMap(const QString& path, const QString& filter);
} // namespace gams
