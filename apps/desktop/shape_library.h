#pragma once
#include "brush_clipboard.h"
#include "custom_terrain.h"
#include "core/map_core/terrain_section.h"
#include <QDir>

namespace gams {
struct TerrainSettings {
    int length{}, width{}, height{}, segments{};
    std::optional<CurvedRoad> road;
    bool slope{};
    std::optional<RiverProfile> river;
    std::optional<CustomTerrain> custom;
    std::optional<BrushClipboard> source;
};
struct ShapeEntry {
    int preset{-1};
    QString category, name;
    QString key() const;
};
struct ShapeCategory {
    QString id, label;
};

class ShapeLibrary {
  public:
    explicit ShapeLibrary(QDir directory) : directory_(std::move(directory)) {}
    static QStringList terrainNames();
    static std::optional<TerrainSection> terrainSection(int index);
    static std::optional<BrushPrimitive> nativePrimitive(int index);
    static std::optional<TerrainSettings> parameters(int index);
    static Result<BrushClipboard> generate(int index, const TerrainSettings&, std::stop_token stop = {});
    static Result<BrushClipboard> terrain(int index);
    QStringList favorites() const;
    bool setFavorite(const QString& key, bool checked) const;
    QList<ShapeEntry> quickEntries() const;
    QList<ShapeCategory> categories() const;
    QStringList savedNames(const QString& category = {}) const;
    Result<bool> removeSavedKit(const QString& name) const;
    Result<bool> save(QString name, const MapDraft&, const BrushKeys&, const QString& category = {}) const;
    Result<bool> saveFragment(QString name, const BrushClipboard&, const QString& category = {},
                              TerrainKind kind = TerrainKind::Auto) const;
    struct StoredShape { QByteArray bytes; TerrainKind kind; QByteArray kitMetadata; };
    Result<StoredShape> storedShape(QString name, const QString& category = {}) const;
    Result<QByteArray> readEntry(QString name, const QString& category = {}) const;
    Result<BrushClipboard> load(QString name, const QString& category = {}) const;

  private:
    Result<QDir> categoryDir(const QString& category) const;
    Result<QString> entryPath(QString name, const QString& category) const;
    QDir directory_;
};
} // namespace gams
