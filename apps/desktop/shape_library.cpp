#include "shape_library.h"
#include "ui_language.h"
#include "core/map_core/source.h"
#include "core/map_core/terrain_section.h"
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QSettings>
#include <algorithm>

namespace gams {
namespace {
struct TerrainPreset {
    const char* name;
    BrushPrimitive shape;
    std::array<double, 3> size;
    int segments;
    quint32 seed;
    bool level{};
};
constexpr TerrainPreset presets[]{
    {"断崖", BrushPrimitive::Cliff, {256, 128, 192}, 5, 13},
    {"长岩壁", BrushPrimitive::Cliff, {512, 96, 160}, 8, 31},
    {"山脊", BrushPrimitive::Mountain, {384, 192, 128}, 6, 19},
    {"巨石", BrushPrimitive::Rock, {128, 96, 112}, 8, 37},
    {"缓坡", BrushPrimitive::Wedge, {256, 128, 48}, 3, 0},
    {"陡坡", BrushPrimitive::Wedge, {128, 128, 128}, 3, 0},
    {"平路", BrushPrimitive::Mountain, {384, 128, 32}, 12, 0, true}
};
struct SectionPreset {
    const char* name;
    TerrainSection section;
};
constexpr SectionPreset sections[]{
    {"拱形隧道", TerrainSection::Tunnel},
    {"洞穴通道", TerrainSection::Cave},
    {"弯曲河床", TerrainSection::RiverBend},
    {"直河床", TerrainSection::StraightRiver}
};
constexpr int firstSection = int(std::size(presets));
constexpr int firstRoad = firstSection + int(std::size(sections));
constexpr int firstNative = firstRoad + 2;
constexpr TerrainPreset nativePresets[]{
    {"山体", BrushPrimitive::Mountain, {384, 256, 160}, 8, 17},
    {"岩壁", BrushPrimitive::Cliff, {384, 128, 192}, 8, 29}
};

const TerrainPreset* primitivePreset(int index) {
    if (index >= 0 && index < firstSection) return &presets[index];
    if (index >= firstNative && index < firstNative + int(std::size(nativePresets)))
        return &nativePresets[index-firstNative];
    return nullptr;
}

QString presetId(int index) {
    if (const auto* p = primitivePreset(index)) return QString::fromUtf8(p->name);
    if (index >= firstSection && index < firstRoad) return QString::fromUtf8(sections[index-firstSection].name);
    if (index == firstRoad) return QStringLiteral("弯曲路面");
    if (index == firstRoad+1) return QStringLiteral("弯曲斜坡");
    return {};
}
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

QString ShapeEntry::key() const {
    // Source names are independent of the UI language and list order.
    return preset >= 0 ? "builtin/" + presetId(preset) : "saved/" + category + "/" + name;
}

QStringList ShapeLibrary::favorites() const {
    QSettings settings(directory_.filePath("favorites.ini"), QSettings::IniFormat);
    const QStringList initialFavorites{ShapeEntry{firstNative}.key(), ShapeEntry{firstNative+1}.key()};
    return settings.value("objects", initialFavorites).toStringList();
}

bool ShapeLibrary::setFavorite(const QString& key, bool checked) const {
    auto keys = favorites();
    if (keys.contains(key) == checked) return true;
    if (checked) keys.append(key);
    else keys.removeAll(key);
    if (!directory_.mkpath(".")) return false;
    QSettings settings(directory_.filePath("favorites.ini"), QSettings::IniFormat);
    settings.setValue("objects", keys);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QList<ShapeEntry> ShapeLibrary::quickEntries() const {
    QList<ShapeEntry> entries;
    const auto keys = favorites();
    const auto names = terrainNames();
    for (int i = 0; i < names.size(); ++i) {
        ShapeEntry entry{i, "terrain", names[i]};
        if (keys.contains(entry.key())) entries.append(entry);
    }
    for (const auto& key : keys) {
        if (!key.startsWith("saved/")) continue;
        ShapeEntry entry{-1, key.section('/',1,1), key.section('/',2)};
        const auto path = entryPath(entry.name,entry.category);
        if (path && QFileInfo(path.value()).isFile()) entries.append(entry);
    }
    return entries;
}

QStringList ShapeLibrary::terrainNames() {
    QStringList names;
    for (int i = 0; i < firstNative + int(std::size(nativePresets)); ++i)
        names << uiText(presetId(i).toUtf8().constData());
    return names;
}

std::optional<TerrainSection> ShapeLibrary::terrainSection(int index) {
    if (index < firstSection || index >= firstRoad) return {};
    return sections[index - firstSection].section;
}

std::optional<BrushPrimitive> ShapeLibrary::nativePrimitive(int index) {
    if (index < firstNative) return {};
    if (const auto* p = primitivePreset(index)) return p->shape;
    return {};
}

std::optional<TerrainSettings> ShapeLibrary::parameters(int index) {
    if (const auto* p = primitivePreset(index))
        return TerrainSettings{int(p->size[0]), int(p->size[1]), int(p->size[2]),
                               p->shape == BrushPrimitive::Wedge ? 0 : p->segments};
    if (index == firstRoad || index == firstRoad+1) {
        TerrainSettings result;
        result.slope = index != firstRoad;
        result.road = CurvedRoad{};
        result.road->incline = result.slope ? 12 : 0;
        return result;
    }
    if (const auto section = terrainSection(index)) {
        if (*section == TerrainSection::RiverBend) {
            TerrainSettings settings{768,288,96};
            settings.river.emplace();
            return settings;
        }
        if (*section == TerrainSection::StraightRiver) return TerrainSettings{256,288,96};
    }
    return {};
}

Result<BrushClipboard> ShapeLibrary::terrain(int index) {
    return generate(index, parameters(index).value_or(TerrainSettings{}));
}

Result<BrushClipboard> ShapeLibrary::generate(int index, const TerrainSettings& settings, std::stop_token stop) {
    if (index < 0 && settings.custom && settings.source)
        return reshapeTerrain(*settings.source,*settings.custom,stop);
    if (index == firstRoad || index == firstRoad+1) {
        auto road = settings.road.value_or(CurvedRoad{});
        if (index == firstRoad) road.incline = 0;
        const auto map = curvedRoadMap(road);
        if (!map) return map.error();
        return BrushClipboard::read(map.value());
    }
    if (const auto section = terrainSection(index)) {
        const auto map = *section == TerrainSection::RiverBend || *section == TerrainSection::StraightRiver
            ? riverBedMap(*section == TerrainSection::RiverBend, settings.length, settings.width, settings.height,
                          settings.river.value_or(RiverProfile{}))
            : terrainSectionMap(*section);
        if (!map) return map.error();
        auto result = BrushClipboard::read(map.value());
        if (!result || *section != TerrainSection::RiverBend) return result;
        // The centers of both joins stay on Y=0 even for an asymmetric channel.
        auto clip = result.value();
        clip.setPlacementCenter({settings.length*.5f,0,settings.height*.5f});
        return clip;
    }
    const auto* preset = primitivePreset(index);
    if (!preset) return Error{"shape.index", uiText("请选择形态。"), {}};
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n").value());
    const PrimitivePoint size{double(settings.length),double(settings.width),double(settings.height)};
    auto made = draft.addPrimitive(preset->shape, {0, 0, 0}, size, 2,
                                   settings.segments ? settings.segments : preset->segments,
                                   "GRID", true, false, 1., preset->seed);
    if (!made) return made.error();
    auto shape = BrushClipboard::read(draft.document().originalBytes());
    if (shape && preset->level) return shape.value().levelTerrain();
    return shape;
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

Result<bool> ShapeLibrary::removeSavedKit(const QString& name) const {
    const auto path = entryPath(name, {});
    if (!path) return path.error();
    // Never let trimming or a case-insensitive lookup redirect a deletion.
    const QFileInfo file(path.value());
    if (name != name.trimmed() || !savedNames().contains(name) || !file.isFile() || file.isSymLink())
        return Error{"kit.missing", uiText("未找到可删除的组合文件。"), path.value()};
    QFile entry(path.value());
    if (!entry.remove()) return Error{"kit.remove", entry.errorString(), path.value()};
    return true;
}

Result<bool> ShapeLibrary::save(QString name, const MapDraft& draft, const BrushKeys& keys, const QString& category) const {
    auto clip = BrushClipboard::capture(draft, keys);
    if (!clip) return clip.error();
    return saveFragment(name, clip.value(), category);
}

// One atomic file keeps the type with its MAP, even if the user moves the library.
static const QByteArray typeHeader = "// GAMS-SHAPE-TYPE-V1 ";
static const QByteArray kitHeader = "// GAMS-KIT-GRAPH-V1 ";
Result<bool> ShapeLibrary::saveFragment(QString name, const BrushClipboard& clip, const QString& category,
                                        TerrainKind kind) const {
    const auto path = entryPath(name, category);
    if (!path) return path.error();
    const Error duplicate{"shape.exists", uiText("已有同名形态，请换一个名称。"), path.value()};
    if (QFileInfo::exists(path.value())) return duplicate;
    const auto folder = QFileInfo(path.value()).dir();
    if (!folder.mkpath("."))
        return Error{"shape.mkdir", uiText("无法创建对象库目录。"), folder.absolutePath()};
    QTemporaryFile file(folder.filePath(".saving-XXXXXX"));
    if (kind == TerrainKind::Auto) kind = detectTerrain(clip);
    auto bytes = typeHeader + terrainKindId(kind) + '\n';
    if (clip.isAssembly() && !clip.kitMetadata().isEmpty())
        bytes += kitHeader + clip.kitMetadata().toBase64() + '\n';
    bytes += clip.bytes();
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

Result<ShapeLibrary::StoredShape> ShapeLibrary::storedShape(QString name, const QString& category) const {
    const auto path = entryPath(name, category);
    if (!path) return path.error();
    const auto raw = readMapBytes(path.value());
    if (!raw) return raw.error();
    const auto& bytes = raw.value();
    if (!bytes.startsWith(typeHeader)) return StoredShape{bytes,TerrainKind::Auto};
    const auto end = bytes.indexOf('\n');
    if (end < 0) return Error{"shape.read",uiText("请选择形态。"),path.value()};
    const auto id = bytes.mid(typeHeader.size(),end-typeHeader.size()).trimmed();
    auto start = end+1;
    QByteArray metadata;
    if (QByteArrayView(bytes).sliced(start).startsWith(kitHeader)) {
        const auto lineEnd = bytes.indexOf('\n',start);
        if (lineEnd < 0) return Error{"shape.read",uiText("请选择形态。"),path.value()};
        const auto data = start+kitHeader.size();
        metadata = QByteArray::fromBase64(bytes.mid(data,lineEnd-data).trimmed(),QByteArray::AbortOnBase64DecodingErrors);
        start = lineEnd+1;
    }
    return StoredShape{bytes.mid(start),terrainKindFromId(id),metadata};
}

Result<QByteArray> ShapeLibrary::readEntry(QString name, const QString& category) const {
    const auto entry = storedShape(name,category);
    if (!entry) return entry.error();
    return entry.value().bytes;
}

Result<BrushClipboard> ShapeLibrary::load(QString name, const QString& category) const {
    const auto bytes = readEntry(name, category);
    if (!bytes) return bytes.error();
    return BrushClipboard::read(bytes.value());
}
} // namespace gams
