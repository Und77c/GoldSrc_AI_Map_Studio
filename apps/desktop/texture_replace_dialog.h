#pragma once
#include "surface_mapping.h"
#include <QString>
#include <map>
#include <functional>

class QWidget;
namespace gams {
class EditorMaterials;
enum class TextureMatch { Exact, Contains, Substitute };
struct TextureReplacement {
    QString from, to;
    TextureMatch match;
    bool selectedOnly, includeHidden, markOnly;
    double scaleFactor;
};
struct TextureChanges {
    QList<SurfaceEdit> edits;
    QList<FaceKey> matches;
    BrushKeys objects;
    QStringList textures;
    bool namesOnly{};
};
Result<TextureChanges> planTextureReplacement(const MapDraft& draft, const TextureReplacement& op,
    const BrushKeys& selected, const BrushKeys& visible, const std::map<FaceKey, EditableSurface>& pending,
    bool trackHidden, qsizetype reserve = 0);

void showTextureReplacement(QWidget* parent, EditorMaterials& materials, const QString& from, const QString& to,
                            bool hasSelection, const std::function<QString(const TextureReplacement&)>& submit);
}
