#include "shape_library.h"
#include "ui_language.h"
#include "core/map_core/source.h"
#include <QRegularExpression>
#include <QTemporaryFile>
#include <algorithm>

namespace gams {
namespace {
struct TerrainPreset {
    const char* name;
    BrushPrimitive shape;
    std::array<double, 3> size;
    int segments;
    quint32 seed;
};
constexpr TerrainPreset presets[]{
    {"断崖", BrushPrimitive::Cliff, {256, 128, 192}, 5, 13},
    {"长岩壁", BrushPrimitive::Cliff, {512, 96, 160}, 8, 31},
    {"山脊", BrushPrimitive::Mountain, {384, 192, 128}, 6, 19},
    {"巨石", BrushPrimitive::Rock, {128, 96, 112}, 8, 37},
    {"缓坡", BrushPrimitive::Wedge, {256, 128, 48}, 3, 0},
    {"陡坡", BrushPrimitive::Wedge, {128, 128, 128}, 3, 0}
};
const QString prefix = QStringLiteral("shape-"), suffix = QStringLiteral(".gshape");
constexpr auto customFolderPrefix = "category-user-";
struct DefaultCategory { const char* id; const char* label; };
constexpr DefaultCategory defaults[]{{"terrain", "地形"}, {"vehicles", "车辆"}, {"buildings", "建筑"},
                                     {"furniture", "家具"}, {"", "未分类"}};
bool validName(const QString& name) {
    static const QRegularExpression invalid(R"([<>:"/\\|?*\x00-\x1f])");
    return !name.isEmpty() && name.size() <= 64 && !name.contains(invalid);
}
} // namespace

QStringList ShapeLibrary::terrainNames() {
    QStringList names;
    for (const auto& preset : presets) names << uiText(preset.name);
    return names;
}

Result<BrushClipboard> ShapeLibrary::terrain(int index) {
    if (index < 0 || index >= int(std::size(presets)))
        return Error{"shape.index", uiText("请选择形态。"), {}};
    const auto& preset = presets[index];
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n").value());
    auto made = draft.addPrimitive(preset.shape, {0, 0, 0}, preset.size, 2, preset.segments,
                                   "GRID", true, false, 1., preset.seed);
    if (!made) return made.error();
    return BrushClipboard::read(draft.document().originalBytes());
}

QList<ShapeCategory> ShapeLibrary::categories() const {
    QList<ShapeCategory> result;
    for (const auto& item : defaults) result.append({item.id, uiText(item.label)});
    for (const auto& folder : directory_.entryList({"category-user-*"}, QDir::Dirs | QDir::NoSymLinks, QDir::Name)) {
        const auto label = folder.sliced(qstrlen(customFolderPrefix));
        if (validName(label)) result.append({"user-" + label, label});
    }
    return result;
}

Result<QDir> ShapeLibrary::categoryDir(const QString& category) const {
    // Flat libraries created before categories are the uncategorized collection.
    if (category.isEmpty()) return directory_;
    const auto label = category.mid(5);
    const bool builtin = std::any_of(std::begin(defaults), std::end(defaults),
                                     [&](const auto& item) { return category == item.id; });
    if (!builtin && (!category.startsWith("user-") || !validName(label) || label.endsWith('.') || label != label.trimmed()))
        return Error{"shape.category", uiText("请输入有效的分类名称（最多 64 个字符）。"), {}};
    return QDir(directory_.filePath("category-" + category));
}

Result<QString> ShapeLibrary::entryPath(QString name, const QString& category) const {
    name = name.trimmed();
    if (!validName(name))
        return Error{"shape.name", uiText("请输入最多 64 个字符的有效文件名。"), {}};
    auto folder = categoryDir(category);
    if (!folder) return folder.error();
    return folder.value().filePath(prefix + name + suffix);
}

QStringList ShapeLibrary::savedNames(const QString& category) const {
    QStringList names;
    const auto folder = categoryDir(category);
    if (!folder) return names;
    for (const auto& file : folder.value().entryList({prefix + "*" + suffix}, QDir::Files | QDir::NoSymLinks, QDir::Name))
        names << file.mid(prefix.size(), file.size() - prefix.size() - suffix.size());
    return names;
}

Result<bool> ShapeLibrary::save(QString name, const MapDraft& draft, const BrushKeys& keys, const QString& category) const {
    auto clip = BrushClipboard::capture(draft, keys);
    if (!clip) return clip.error();
    return saveFragment(name, clip.value(), category);
}

Result<bool> ShapeLibrary::saveFragment(QString name, const BrushClipboard& clip, const QString& category) const {
    const auto path = entryPath(name, category);
    if (!path) return path.error();
    const Error duplicate{"shape.exists", uiText("已有同名形态，请换一个名称。"), path.value()};
    if (QFileInfo::exists(path.value())) return duplicate;
    const auto folder = QFileInfo(path.value()).dir();
    if (!folder.mkpath("."))
        return Error{"shape.mkdir", uiText("无法创建对象库目录。"), folder.absolutePath()};
    QTemporaryFile file(folder.filePath(".saving-XXXXXX"));
    const auto bytes = clip.bytes();
    if (!file.open() || file.write(bytes) != bytes.size() || !file.flush())
        return Error{"shape.write", file.errorString(), path.value()};
    // Publish only the complete fragment. A concurrent save cannot replace an existing entry.
    if (!file.rename(path.value())) {
        if (QFileInfo::exists(path.value())) return duplicate;
        return Error{"shape.write", file.errorString(), path.value()};
    }
    file.setAutoRemove(false);
    return true;
}

Result<QByteArray> ShapeLibrary::readEntry(QString name, const QString& category) const {
    const auto path = entryPath(name, category);
    if (!path) return path.error();
    return readMapBytes(path.value());
}

Result<BrushClipboard> ShapeLibrary::load(QString name, const QString& category) const {
    const auto bytes = readEntry(name, category);
    if (!bytes) return bytes.error();
    return BrushClipboard::read(bytes.value());
}
} // namespace gams
