#pragma once
#include "brush_scene.h"
#include "core/bsp_core/pvs.h"
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>

namespace gams {
inline constexpr auto bspEntitiesMime = "application/x-gams-bsp-entities";
QString bspDisplayField(const QString& value);
struct BspTextures {
    QHash<QString, QSize> sizes;
    QHash<QString, QImage> images;
    QHash<QString, QString> archives;
    QStringList wadNames;
    QStringList loadWads(const QStringList& paths, bool manual);
    QStringList findWads(const QString& bspPath, const QVariantMap& resources) const;
    bool accepts(const QString& name, QSize size) const;
    void insert(const QString& name, const QImage& indexed, const QString& path = {});

  private:
    qint64 pixels{};
};
using BspCells = QHash<int, QList<SceneBrush>>;
struct BspViewVisibility {
    WorldPvs world;
    QByteArray nodes, planes;
    int root{-1};
    bool available() const { return root >= 0 && !world.compressed.isEmpty() && world.visLeaves > 0; }
};
struct BspSource {
    BspViewVisibility visibility;
    BspCells cells;
    QJsonObject graph;
    QJsonArray lumpRows;
    BrushScene scene;
    BspTextures textures;
    static Result<BspSource> read(const QString& path);
};
class BrushClipboard;
Result<BrushClipboard> bspAssembly(const QJsonArray& records, const QList<int>& rows, const BrushScene* scene,
                                   const BspCells* cells);
Result<QByteArray> bspSelection(const QJsonArray& records, const QList<int>& rows, const BrushScene* scene,
                                const BspCells* cells = nullptr);
} // namespace gams
