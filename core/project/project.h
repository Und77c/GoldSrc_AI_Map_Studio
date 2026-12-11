#pragma once
#include "result.h"
#include <QStringList>
namespace gams {
bool gameTree(const QString& directory);
struct Project {
    QString root, map, rad, bsp;
    QStringList wads;
    QStringList assetRoots;
    static Result<Project> open(const QString& file);
    Result<bool> create() const;
    QString textureLightPath() const;
};
Result<QString> newWorkspace(const Project& project, bool release);
} // namespace gams
