#pragma once
#include "brush_scene.h"
#include "core/fgd/catalog.h"
#include "core/mdl_core/model.h"
#include "core/spr_core/sprite.h"
#include <QMatrix4x4>
#include <QFuture>
#include <memory>

namespace gams {
struct EditorCamera;
struct ModelLoadRow {
    QString path;
    int instances{}, unresolved{}, inView{};
    qint64 triangles{}, viewTriangles{};
};
struct ModelLoadReport {
    QList<ModelLoadRow> rows;
    qint64 triangles{}, viewTriangles{};
    int unresolved{};
    // Review threshold for the whole draft, independent of game limits.
    static constexpr qint64 reviewTriangles = 100000;
};
struct MapModel {
    std::shared_ptr<const mdl::Model> mesh;
    QMatrix4x4 transform;
    int sequence{}, skin{}, body{};
    float scale{1};
    mdl::Bounds localBounds() const;
    qint64 triangleCount() const;
    float hitDistance(QVector3D eye, QVector3D ray, float nearest, double seconds, float wireTolerance = 0) const;
    using DrawFace = std::function<void(const std::array<QVector3D, 3>&, const mdl::Triangle&, const QImage*)>;
    void faces(double seconds, const DrawFace& draw) const;
    struct GridMesh {
        QList<std::array<QVector3D, 3>> triangles;
        QVector3D low, high;
    };
    const GridMesh& gridMesh() const;
  private:
    mutable std::optional<GridMesh> gridPose;
};
struct MapSprite {
    std::shared_ptr<const spr::Sprite> asset;
    bool editorIcon{};
    QList<double> frameEnds;
    float scale{1};
    int frameAt(double seconds) const;
};
enum class FgdAssetState { Loaded, Missing, Failed };
struct FgdAssetSource {
    QString path, error;
    FgdAssetState state() const {
        if (!error.isEmpty()) return FgdAssetState::Failed;
        return path.isEmpty() ? FgdAssetState::Missing : FgdAssetState::Loaded;
    }
};
struct FgdAssetRow {
    QString reference;
    FgdAssetSource source;
    QStringList classes;
};
struct FgdAssetCache {
    QHash<QString, std::shared_ptr<const mdl::Model>> models;
    QHash<QString, std::shared_ptr<const spr::Sprite>> sprites;
    QList<FgdAssetRow> report;
};
class MapModels {
  public:
    ~MapModels();
    QStringList roots, installedRoots;
    bool invertPitch{};
    QVector3D rotationXYZ(const MapDraft& draft, int entity) const;
    QMap<QPair<int, QString>, QString> pickedFiles;
    bool animatedSprites{};
    void preloadFgdAssets(const QStringList& fgdFiles);
    QFuture<FgdAssetCache> preloadLocalFgdAssets(const FgdCatalog&);
    void refresh(const MapDraft&, const QList<ScenePoint>&, const FgdCatalog& = {});
    ModelLoadReport loadReport(const EditorCamera* camera = nullptr, QSize viewport = {}) const;
    const MapModel* get(int id) const {
        const auto it = instances.constFind(id);
        return it == instances.cend() ? nullptr : &it.value();
    }
    const MapSprite* sprite(int id) const {
        const auto it = sprites.constFind(id);
        return it == sprites.cend() ? nullptr : &it.value();
    }

  private:
    QHash<int, MapModel> instances;
    QHash<int, QString> loadPaths;
    QHash<QString, std::shared_ptr<const mdl::Model>> files;
    QFuture<FgdAssetCache> localFgdAssets;
    QHash<int, MapSprite> sprites;
    QHash<QString, std::shared_ptr<const spr::Sprite>> spriteFiles;
    QHash<QString, std::shared_ptr<const mdl::Model>> bundledModels;
    QHash<QString, std::shared_ptr<const spr::Sprite>> bundledSprites;
    QHash<QString, FgdAssetSource> bundledSources;
};
} // namespace gams
