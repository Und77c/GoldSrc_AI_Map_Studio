#pragma once
#include "core/assets/index.h"
#include <QDir>

namespace gams {
inline constexpr auto deferredMdlClass = "gams_mdl";
inline constexpr auto deferredMdlName = "mdl_name";
inline constexpr auto deferredMdlFaces = "mdl_faces";
inline constexpr auto deferredMdlSplit = "mdl_split";

// Only the staged MAP is rewritten. The snapshot retains the editable source and WADs.
Result<int> stageDeferredModels(QByteArray& mapBytes, const QDir& workspace, const QStringList& wads,
                                QList<assets::PackageResource>& resources);
} // namespace gams
