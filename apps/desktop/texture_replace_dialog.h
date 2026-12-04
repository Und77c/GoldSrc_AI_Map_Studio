#pragma once
#include <QString>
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
void showTextureReplacement(QWidget* parent, EditorMaterials& materials, const QString& from, const QString& to,
                            bool hasSelection, const std::function<QString(const TextureReplacement&)>& submit);
}
