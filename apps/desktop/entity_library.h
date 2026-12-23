#pragma once
#include "shape_library.h"
#include <QImage>

namespace gams {
QString defaultShapeLibraryDirectory();
ShapeLibrary entityKitLibrary(const QString& shapeLibraryDirectory = {});

enum class EntityKit { Timer, Buttons, Controller, Display, Healing, Saved };
struct KitOptions {
    EntityKit kit{EntityKit::Timer};
    QString prefix{"kz"};
    bool sprites{};
    QString pattern; // # is replaced by one digit. Empty selects the supplied assets.
    int healing{10000};
};
struct PreparedKit {
    BrushClipboard clip;
    QString prefix;
    int entityCount;
};
Result<BrushClipboard> captureKit(const MapDraft&, const BrushKeys&, const QSet<int>& points);
Result<PreparedKit> prepareKit(const MapDocument& destination, const KitOptions&, const QByteArray& saved = {},
                               const FgdCatalog* catalog = nullptr);
Result<BrushClipboard> kitForStorage(const BrushClipboard& clip, const QString& prefix, const FgdCatalog&);
QString digitPattern(bool sprites);
QImage kitSymbol(int number);
Result<QString> exportKitAssets(const QDir& parent);
struct KitPropertyContext {
    QStringList assetRoots;
    bool chineseFgd{};
};
std::optional<BrushClipboard> chooseEntityKit(QWidget*, const ShapeLibrary&, const MapDocument&,
                                              const std::function<Result<BrushClipboard>()>& capture,
                                              const FgdCatalog& catalog, const KitPropertyContext& properties = {});
} // namespace gams
