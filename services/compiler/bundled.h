#pragma once
#include "adapter.h"

namespace gams {
struct BundledToolset {
    QString directory, version;
};
QString toolsetMarker(Family family, const QString& root);
BundledToolset activeToolset(Family family, const QString& root);
QString findSdhltToolWad(const QString& directory, const QString& program,
                         const QString& sharedDirectory = sharedCompilerResourceDirectory());
}
