#include "brush_mdl.h"
#include "ui_language.h"

namespace gams {
Result<BrushMdl> makeBrushMdl(const QList<const SceneBrush*>& brushes, const QString& filename,
                              const MdlTextureLoader& load, MdlFaceOptions options,
                              const QList<MdlBrush>& world) {
    QList<MdlBrush> input;
    input.reserve(brushes.size());
    for (const auto* b : brushes)
        input.append({b->low, b->high, b->faces});
    return encodeBrushMdl(input, filename, load, uiText, options, world);
}
} // namespace gams
