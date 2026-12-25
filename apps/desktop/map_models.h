#pragma once
#include "brush_scene.h"
#include "core/fgd/catalog.h"
#include "core/mdl_core/model.h"
#include "core/spr_core/sprite.h"
#include <QMatrix4x4>
#include <QFuture>
#include <memory>
#include <vector>

namespace gams {
struct EditorCamera;
struct EntityMarker {
    QVector3D center, half{8,8,8};
    std::array<QRgb,3> colors{qRgb(220,0,220),qRgb(178,0,178),qRgb(255,80,255)};
};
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
    mdl::Bounds localPoseBounds(double seconds) const;
    qint64 triangleCount() const;
    float hitDistance(QVector3D eye, QVector3D ray, float nearest, double seconds, float wireTolerance = 0) const;
    using DrawFace = std::function<void(const std::array<QVector3D, 3>&, const mdl::Triangle&, const QImage*)>;
    void faces(double seconds, const DrawFace& draw) const;
    struct BindVertex { QVector3D position; int bone; };
    std::vector<BindVertex> bindVertices() const;
    QList<QMatrix4x4> poseAt(double seconds) const;
    struct GridMesh {
        quint64 cacheKey{};
        QList<std::array<QVector3D, 3>> triangles;
        QVector3D low, high;
    };
    const GridMesh& gridMesh() const;
  private:
    friend class MapModels;
    mutable std::optional<GridMesh> gridPose;
};
struct MapSprite {
    std::shared_ptr<const spr::Sprite> asset;
    bool editorIcon{};
    QList<double> frameEnds;
    float scale{1};
    int timeline{-1}; // Shared asset and rate within this refresh.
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
    bool editorIcons{true};
    const EntityMarker* marker(int id) const {
        const auto it = markers.constFind(id);
        return it==markers.cend() ? nullptr : &it.value();
    }
    QMap<QPair<int, QString>, QString> pickedFiles;
    bool animatedSprites{};
    void preloadFgdAssets(const QStringList& fgdFiles);
    QFuture<FgdAssetCache> preloadLocalFgdAssets(const FgdCatalog&);
    void refresh(const MapDraft&, const QList<ScenePoint>&, const FgdCatalog& = {});
    using FieldLookup = std::function<QString(int, const char*)>;
    void refreshBsp(const QString& sourcePath, const QList<ScenePoint>& points, const FgdCatalog& catalog,
                    const FieldLookup& field);
    ModelLoadReport loadReport(const EditorCamera* camera = nullptr, QSize viewport = {}) const;
    const MapModel* get(int id) const { return instances.get(id); }
    std::unique_ptr<MapModels> copyForMovement() const;
    void placeModel(int id, QVector3D position);
    const MapSprite* sprite(int id) const { return sprites.get(id); }
    int spriteTimelines() const { return timelines; }
    qsizetype spriteCount() const { return sprites.items.size(); }

  private:
    void refreshInstances(const QString& sourcePath, const QList<ScenePoint>& points,
                          const FgdCatalog& catalog, const FieldLookup& field, bool bsp);
    // Keep both hot lists in scene traversal order. Bound the index by the
    // number of points, never by a possibly sparse or malformed entity ID.
    template<class T> struct PointAssets {
        QList<T> items;
        QList<int> ids;
        QHash<int,int> sparse;
        int indexOf(int id) const {
            return id>=0 && id<ids.size() ? ids[id] : sparse.value(id,-1);
        }
        const T* get(int id) const {
            if (items.isEmpty()) return nullptr;
            const int index = indexOf(id);
            return index<0 ? nullptr : &items[index];
        }
        T& append(int id, qsizetype count) {
            if (ids.isEmpty()) ids.fill(-1,count+1);
            if (id>=0 && id<ids.size()) ids[id] = int(items.size());
            else sparse.insert(id,int(items.size()));
            return items.emplaceBack();
        }
    };
    PointAssets<MapModel> instances;
    QHash<int,EntityMarker> markers;
    QHash<int, QString> loadPaths;
    QHash<QString, std::shared_ptr<const mdl::Model>> files;
    QFuture<FgdAssetCache> localFgdAssets;
    PointAssets<MapSprite> sprites;
    int timelines{};
    QHash<QString, std::shared_ptr<const spr::Sprite>> spriteFiles;
    QHash<QString, std::shared_ptr<const mdl::Model>> bundledModels;
    QHash<QString, std::shared_ptr<const spr::Sprite>> bundledSprites;
    QHash<QString, FgdAssetSource> bundledSources;
};
} // namespace gams
