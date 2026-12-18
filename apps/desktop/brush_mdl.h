#pragma once
#include "brush_scene.h"
#include "services/compiler/brush_mdl.h"

namespace gams {
enum class MdlTiming { Now, OnBuild };
Result<BrushMdl> makeBrushMdl(const QList<const SceneBrush*>& brushes, const QString& filename,
                              const MdlTextureLoader& load, MdlFaceOptions options = {},
                              const QList<MdlBrush>& world = {});
Result<QStringList> convertBrushesToMdl(MapDraft& draft, const BrushScene& scene, const BrushKeys& keys,
                                        const QString& root, const QString& stem, bool separate,
                                        const MdlTextureLoader& load, MdlTiming timing = MdlTiming::Now,
                                        MdlFaceOptions options = {});
} // namespace gams
