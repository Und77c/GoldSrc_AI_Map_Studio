#include "map_models.h"
#include "editor_render.h"
#include <algorithm>
#include <atomic>
#include <utility>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QtConcurrentRun>
#include <cmath>
namespace gams {
namespace {
QString visualPath(const FgdClass& cls) {
    if (!cls.visual) return {};
    if (!cls.visual->path.isEmpty()) return cls.visual->path;
    const auto field = cls.fields.constFind("model");
    return field != cls.fields.cend() ? field->defaultValue.value_or(QString{}) : QString{};
}

bool validAssetReference(const QString& name) {
    return !name.isEmpty() && QDir::isRelativePath(name) && !name.contains(':') && !name.split('/').contains("..");
}
// A cache lasts for exactly one scan. A missing or retargeted root is rechecked on refresh.
QString findAsset(const QStringList& directories, const QString& name, QHash<QString, QString>& canonicalRoots) {
    if (!validAssetReference(name)) return {};
    for (const auto& directory : directories) {
        auto found = canonicalRoots.constFind(directory);
        if (found == canonicalRoots.cend())
            found = canonicalRoots.insert(directory, QFileInfo(directory).canonicalFilePath());
        const auto& root = found.value();
        if (root.isEmpty()) continue;
        const QFileInfo file(QDir(root).filePath(name));
        if (!file.isFile()) continue;
        const auto path = file.canonicalFilePath();
        const auto relative = QDir(root).relativeFilePath(path);
        if (!path.isEmpty() && QDir::isRelativePath(relative) && relative != ".." && !relative.startsWith("../"))
            return path;
    }
    return {};
}

QString pathIdentity(const QString& path) {
#ifdef Q_OS_WIN
    return path.toCaseFolded();
#else
    return path;
#endif
}
QString assetKey(const QString& path) {
    const QFileInfo info(path);
    return pathIdentity(path) + "|" + QString::number(info.size()) + "|" + QString::number(info.lastModified().toMSecsSinceEpoch());
}
template<typename T>
QString preloadFile(const QString& path, const QString& key, const QHash<QString, std::shared_ptr<const T>>& previous,
                    QHash<QString, std::shared_ptr<const T>>& current, Result<T> (*decode)(const QString&)) {
    auto asset = previous.value(key);
    if (!asset) {
        const auto loaded = decode(path);
        if (!loaded) return loaded.error().message;
        asset = std::make_shared<T>(loaded.value());
    }
    current.insert(key, asset);
    return {};
}
}
int MapSprite::frameAt(double seconds) const {
    if (frameEnds.isEmpty() || seconds <= 0) return 0;
    const auto phase = std::fmod(seconds, frameEnds.last());
    return int(std::upper_bound(frameEnds.cbegin(), frameEnds.cend(), phase) - frameEnds.cbegin());
}
static QVector3D modelRotation(const QString& rotation, const QString& angle, bool invertPitch) {
    const auto angles = rotation.simplified().split(' ');
    if (angles.size() != 3) return {0,0,angle.toFloat()};
    return {angles[2].toFloat(), (invertPitch ? -1 : 1)*angles[0].toFloat(), angles[1].toFloat()};
}

void MapModels::preloadFgdAssets(const QStringList& fgdFiles) {
    bundledModels.clear();
    bundledSprites.clear();
    bundledSources.clear();
    QSet<QString> seen;
    for (const auto& file : fgdFiles) {
        if (!file.startsWith(":/fgd/")) continue;
        const auto root = QFileInfo(file).path();
        if (seen.contains(root)) continue;
        seen.insert(root);
        QDirIterator entries(root, {"*.mdl", "*.spr"}, QDir::Files, QDirIterator::Subdirectories);
        while (entries.hasNext()) {
            const auto path = entries.next();
            if (!editorIcons && path.endsWith(".spr",Qt::CaseInsensitive)) continue;
            const auto key = path.toCaseFolded();
            FgdAssetSource source{path, {}};
            if (path.endsWith(".mdl", Qt::CaseInsensitive)) {
                auto model = mdl::open(path);
                if (model) bundledModels.insert(key, std::make_shared<mdl::Model>(model.value()));
                else source.error = model.error().message;
            } else {
                auto sprite = spr::open(path);
                if (sprite) bundledSprites.insert(key, std::make_shared<spr::Sprite>(sprite.value()));
                else source.error = sprite.error().message;
            }
            bundledSources.insert(key, source);
        }
    }
}

MapModels::~MapModels() {
    localFgdAssets.cancel();
}

std::unique_ptr<MapModels> MapModels::copyForMovement() const {
    // Share the immutable assets, never the editor's cancellable loading job.
    auto models = std::make_unique<MapModels>();
    models->instances = instances;
    models->sprites = sprites;
    models->markers = markers;
    models->timelines = timelines;
    models->animatedSprites = animatedSprites;
    models->invertPitch = invertPitch;
    models->editorIcons = editorIcons;
    return models;
}

void MapModels::placeModel(int id, QVector3D position) {
    const int index = instances.indexOf(id);
    if (index < 0) return;
    auto& model = instances.items[index];
    model.transform.setColumn(3,QVector4D(position,1));
    model.gridPose.reset();
}

QFuture<FgdAssetCache> MapModels::preloadLocalFgdAssets(const FgdCatalog& catalog) {
    auto previous = localFgdAssets.isResultReadyAt(0) ? localFgdAssets.result() : FgdAssetCache{};
    localFgdAssets.cancel();
    auto search = roots + installedRoots;
    search.removeDuplicates();
    localFgdAssets = QtConcurrent::run([catalog, search, bundled = bundledSources, previous = std::move(previous),
                                       icons = editorIcons](QPromise<FgdAssetCache>& job) {
        using Location = QPair<QString, QString>;
        QMap<Location, QSet<QString>> references;
        for (const auto& cls : catalog.classes()) {
            if (job.isCanceled()) return;
            const auto visual = visualPath(cls).trimmed().replace('\\', '/');
            auto add = [&](QString name) {
                name = name.trimmed().replace('\\', '/');
                if (!name.endsWith(".mdl", Qt::CaseInsensitive) && !name.endsWith(".spr", Qt::CaseInsensitive)) return;
                if (!icons && name.endsWith(".spr",Qt::CaseInsensitive) && !name.compare(visual,Qt::CaseInsensitive)) return;
                const auto fallback = cls.visual && name == visual ? cls.visual->directory : QString{};
                references[{name, fallback}].insert(cls.name);
            };
            add(visual);
            for (const auto& field : cls.fields) {
                if (field.defaultValue) add(*field.defaultValue);
                if (field.type == "choices")
                    for (const auto& option : field.options) add(option.value);
            }
        }
        FgdAssetCache assets;
        QHash<QString, QString> canonicalRoots;
        QHash<QString, FgdAssetSource> decoded;
        QMap<Location, FgdAssetRow> rows;
        for (const auto& [location, classes] : references.asKeyValueRange()) {
            if (job.isCanceled()) return;
            const auto& [name, fallback] = location;
            auto directories = search;
            const bool packaged = fallback.startsWith(":/");
            if (!fallback.isEmpty() && !packaged) directories << fallback;
            const auto path = findAsset(directories, name, canonicalRoots);
            FgdAssetSource source;
            if (!path.isEmpty()) {
                const auto key = assetKey(path);
                if (!decoded.contains(key)) {
                    const auto error = name.endsWith(".mdl", Qt::CaseInsensitive)
                        ? preloadFile(path, key, previous.models, assets.models, mdl::open)
                        : preloadFile(path, key, previous.sprites, assets.sprites, spr::open);
                    decoded.insert(key, {path, error});
                }
                source = decoded.value(key);
            } else if (!validAssetReference(name)) {
                source.error = "Expected a relative asset path inside a search directory";
            } else if (packaged) {
                source = bundled.value(QDir::cleanPath(QDir(fallback).filePath(name)).toCaseFolded());
            }
            // Different FGDs can use the same relative name for different files.
            auto& row = rows[{pathIdentity(name), pathIdentity(source.path)}];
            if (row.reference.isEmpty()) { row.reference = name; row.source = source; }
            row.classes.append(classes.values());
        }
        assets.report = rows.values();
        for (auto& row : assets.report) { row.classes.removeDuplicates(); row.classes.sort(); }
        job.addResult(std::move(assets));
    });
    return localFgdAssets;
}

void MapModels::refresh(const MapDraft& draft, const QList<ScenePoint>& points, const FgdCatalog& catalog) {
    refreshInstances(draft.sourcePath(), points, catalog, [&](int id, const char* key) {
        return draft.firstValue(id, key);
    }, false);
}
void MapModels::refreshBsp(const QString& path, const QList<ScenePoint>& points, const FgdCatalog& catalog,
                           const FieldLookup& field) {
    refreshInstances(path, points, catalog, field, true);
}
void MapModels::refreshInstances(const QString& sourcePath, const QList<ScenePoint>& points,
                                 const FgdCatalog& catalog, const FieldLookup& field, bool bsp) {
    auto previous = std::exchange(instances,{});
    markers.clear();
    sprites = {};
    timelines = 0;
    QHash<QPair<const spr::Sprite*,double>,int> clocks;
    animatedSprites = false;
    loadPaths.clear();
    QHash<QString, std::shared_ptr<const mdl::Model>> retained;
    QHash<QString, std::shared_ptr<const spr::Sprite>> retainedSprites;
    const auto warm = localFgdAssets.isResultReadyAt(0) ? localFgdAssets.result() : FgdAssetCache{};
    QStringList directories = roots + installedRoots;
    directories.prepend(QFileInfo(sourcePath).absolutePath());
    directories.removeDuplicates();
    // Restrict hits and misses to this refresh so changes on disk are picked up on the next one.
    QHash<QPair<QString, QString>, QString> resolvedPaths;
    QHash<QString, QString> canonicalRoots;
    for (const auto& point : points) {
        if (!bsp && point.isTeleportDestination()) continue; // The editor draws its own marker and facing arrow.
        auto name = field(point.entity, "model");
        if (bsp && name.isEmpty()) name = field(point.entity, "sprite");
        const auto cls = catalog.classes().constFind(point.classname.toLower());
        const auto* visual = cls != catalog.classes().cend() && cls->visual ? &*cls->visual : nullptr;
        if (!editorIcons && !point.isTeleportDestination()) {
            EntityMarker marker;
            if (cls != catalog.classes().cend()) {
                if (cls->bounds) {
                    const auto& b = *cls->bounds;
                    for (int axis=0; axis<3; ++axis) {
                        if (b.high[axis]<=b.low[axis] || b.low[axis]<-65535 || b.high[axis]>65535) continue;
                        marker.center[axis] = (b.low[axis]+b.high[axis])*.5f;
                        marker.half[axis] = (b.high[axis]-b.low[axis])*.5f;
                    }
                }
                if (cls->color) {
                    const auto& rgb = *cls->color;
                    const QColor color(rgb[0],rgb[1],rgb[2]);
                    marker.colors = {color.rgb(),color.darker(125).rgb(),color.lighter(120).rgb()};
                }
            }
            markers.insert(point.entity,marker);
        }
        const bool fromFgd = name.isEmpty() && visual;
        if (fromFgd) name = visualPath(*cls);
        if (!editorIcons && fromFgd && name.endsWith(".spr",Qt::CaseInsensitive)) continue;
        name.replace('\\', '/');
        // Some FGDs declare studio() for classes whose model field also accepts sprites.
        const bool sprite = name.endsWith(".spr", Qt::CaseInsensitive);
        if (!sprite && !name.endsWith(".mdl", Qt::CaseInsensitive))
            continue;
        if (!fromFgd && !sprite && point.classname.compare("info_player_start", Qt::CaseInsensitive) != 0 &&
            point.classname.compare("info_player_deathmatch", Qt::CaseInsensitive) != 0)
            loadPaths.insert(point.entity, QDir::cleanPath(name));
        if (!QDir::isRelativePath(name) || name.contains(':') ||
            name.split('/').contains(".."))
            continue;
        QString path = fromFgd ? QString{} : pickedFiles.value({point.entity, name});
        if (!path.isEmpty() && !QFileInfo(path).isFile()) path.clear();
        QString extraRoot;
        QString bundledKey;
        if (fromFgd && !visual->directory.isEmpty()) {
            if (visual->directory.startsWith(":/fgd/"))
                bundledKey = QDir::cleanPath(QDir(visual->directory).filePath(name)).toCaseFolded();
            else
                extraRoot = visual->directory;
        }
        if (path.isEmpty()) {
            const auto key = qMakePair(extraRoot, name);
            auto found = resolvedPaths.constFind(key);
            if (found != resolvedPaths.cend()) {
                path = found.value();
            } else {
                auto searchRoots = directories;
                if (!extraRoot.isEmpty()) searchRoots.append(extraRoot);
                path = findAsset(searchRoots, name, canonicalRoots);
                resolvedPaths.insert(key, path);
            }
        }
        if (sprite) {
            if (!path.isEmpty() && !retainedSprites.contains(path)) {
                const auto key = assetKey(path);
                auto asset = warm.sprites.value(key, spriteFiles.value(key));
                if (!asset) {
                    auto loaded = spr::open(path);
                    if (loaded) {
                        asset = std::make_shared<spr::Sprite>(loaded.value());
                        spriteFiles.insert(key, asset);
                    }
                }
                retainedSprites.insert(path, asset);
            }
            const auto asset = path.isEmpty() ? bundledSprites.value(bundledKey) : retainedSprites.value(path);
            if (!asset) continue;
            const int index = int(sprites.items.size());
            auto& preview = sprites.append(point.entity,points.size());
            preview.asset = asset;
            preview.editorIcon = fromFgd && visual->helper == "iconsprite";
            const auto scale = field(point.entity, "scale").toFloat();
            preview.scale = std::isfinite(scale) && scale > 0 ? std::clamp(scale, .01f, 100.f) : 1.f;
            bool ok = false;
            double fps = field(point.entity, "framerate").toDouble(&ok);
            if (!ok || !std::isfinite(fps)) fps = 10;
            const auto key = qMakePair(asset.get(),fps);
            const auto clock = clocks.constFind(key);
            if (clock != clocks.cend()) {
                const auto& other = sprites.items.at(clock.value());
                preview.timeline = other.timeline;
                preview.frameEnds = other.frameEnds;
                continue;
            }
            preview.timeline = timelines++;
            clocks.insert(key,index);
            if (fps > 0 && asset->frames.size() > 1) {
                double total = 0;
                for (const auto& frame : asset->frames) {
                    total += frame.member < 0 ? 1. / fps : frame.seconds;
                    preview.frameEnds << total;
                }
                animatedSprites = true;
            }
            continue;
        }
        if (!path.isEmpty() && !retained.contains(path)) {
            const auto key = assetKey(path);
            auto mesh = warm.models.value(key, files.value(key));
            if (!mesh) {
                auto loaded = mdl::open(path);
                if (loaded) {
                    mesh = std::make_shared<mdl::Model>(std::move(loaded.value()));
                    files.insert(key, mesh);
                }
            }
            retained.insert(path, mesh);
        }
        const auto mesh = path.isEmpty() ? bundledModels.value(bundledKey) : retained.value(path);
        if (!mesh)
            continue;
        auto& model = instances.append(point.entity,points.size());
        model.mesh = mesh;
        model.transform.translate(point.position);
        const auto xyz = modelRotation(field(point.entity, "angles"), field(point.entity, "angle"), invertPitch);
        model.transform.rotate(xyz.z(),0,0,1);
        model.transform.rotate(xyz.y(),0,1,0);
        model.transform.rotate(xyz.x(),1,0,0);
        const auto scale = field(point.entity, "scale").toFloat();
        model.scale = std::isfinite(scale) && scale > 0 ? qBound(0.01f, scale, 100.f) : 1.f;
        model.transform.scale(model.scale);
        model.sequence = field(point.entity, "sequence").toInt();
        model.skin = field(point.entity, "skin").toInt();
        model.body = qMax(0, field(point.entity, "body").toInt());
        // Moving one point leaves the other models' world-space grid poses
        // unchanged. A reloaded file has a different mesh even at the same path.
        const auto* old = previous.get(point.entity);
        if (old && old->mesh==mesh && old->transform==model.transform &&
            old->sequence==model.sequence && old->skin==model.skin && old->body==model.body &&
            old->scale==model.scale)
            model = *old;
    }
    previous = {};
    for (auto it = files.begin(); it != files.end();) {
        if (it.value().use_count() == 1)
            it = files.erase(it);
        else
            ++it;
    }
    for (auto it = spriteFiles.begin(); it != spriteFiles.end();) {
        if (it.value().use_count() == 1) it = spriteFiles.erase(it);
        else ++it;
    }
}
mdl::Bounds MapModel::localBounds() const {
    if (sequence >= 0 && sequence < mesh->sequences.size()) {
        const auto& bounds = mesh->sequences[sequence].bounds;
        if (bounds.min != bounds.max) return bounds;
    }
    return mesh->bounds;
}
namespace {
template <typename Visitor>
void visitBody(const MapModel& model, Visitor visit) {
    int choice = model.body;
    for (const auto& part : model.mesh->parts) {
        if (part.models.isEmpty())
            continue;
        visit(part.models[choice % part.models.size()]);
        choice /= int(part.models.size());
    }
}

// Project the enclosing sphere. A model crossing a frustum edge remains a candidate.
bool inCamera(const MapModel& model, const EditorCamera& camera, QSize viewport) {
    const auto bounds = model.localBounds();
    if (bounds.min == bounds.max)
        return true;
    const auto offset = model.transform.map((bounds.min + bounds.max) * 0.5f) - camera.eye;
    const float radius = (bounds.max - bounds.min).length() * 0.5f * model.scale;
    const auto forward = camera.forward(), right = camera.right();
    const float depth = QVector3D::dotProduct(offset, forward);
    const float horizontal = 0.5f / camera.focalRatio;
    const float vertical = horizontal * viewport.height() / viewport.width();
    const auto within = [&](QVector3D axis, float slope) {
        return std::abs(QVector3D::dotProduct(offset, axis)) <= depth * slope + radius * std::hypot(1.f, slope);
    };
    return depth + radius >= 0 && within(right, horizontal) &&
           within(QVector3D::crossProduct(right, forward), vertical);
}
} // namespace
qint64 MapModel::triangleCount() const {
    qint64 total = 0;
    visitBody(*this, [&](const mdl::PartModel& sub) { total += sub.triangles.size(); });
    return total;
}
ModelLoadReport MapModels::loadReport(const EditorCamera* camera, QSize viewport) const {
    ModelLoadReport report;
    QHash<QString, ModelLoadRow> groups;
    for (auto it = loadPaths.cbegin(); it != loadPaths.cend(); ++it) {
        auto& row = groups[it.value()];
        ++row.instances;
        const auto* model = get(it.key());
        if (!model) {
            ++row.unresolved;
            ++report.unresolved;
            continue;
        }
        const auto triangles = model->triangleCount();
        row.triangles += triangles;
        report.triangles += triangles;
        if (camera && !viewport.isEmpty() && inCamera(*model, *camera, viewport)) {
            ++row.inView;
            row.viewTriangles += triangles;
            report.viewTriangles += triangles;
        }
    }
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
        report.rows.append(it.value());
        report.rows.last().path = it.key();
    }
    std::sort(report.rows.begin(), report.rows.end(), [](const auto& a, const auto& b) {
        if (a.viewTriangles != b.viewTriangles) return a.viewTriangles > b.viewTriangles;
        if (a.triangles != b.triangles) return a.triangles > b.triangles;
        return a.path < b.path;
    });
    return report;
}
float MapModel::hitDistance(QVector3D eye, QVector3D ray, float nearest, double seconds, float wireTolerance) const {
    const float rayLengthSquared = ray.lengthSquared();
    faces(seconds, [&](const auto& face, const auto&, const QImage*) {
        const auto a = face[1] - face[0], b = face[2] - face[0];
        const auto cross = QVector3D::crossProduct(ray, b);
        const float det = QVector3D::dotProduct(a, cross);
        if (std::abs(det) >= 1e-7f) {
            const auto start = eye - face[0];
            const auto q = QVector3D::crossProduct(start, a);
            const float u = QVector3D::dotProduct(start, cross) / det;
            const float v = QVector3D::dotProduct(ray, q) / det;
            const float t = QVector3D::dotProduct(b, q) / det;
            if (u >= 0 && v >= 0 && u + v <= 1 && t >= 1 && t < nearest) {
                nearest = t;
                return;
            }
        }
        if (wireTolerance <= 0 || rayLengthSquared == 0) return;
        // A rasterized wire also covers pixels whose center ray just misses the triangle.
        for (int i = 0; i < 3; ++i) {
            const auto start = face[i] - eye, edge = face[(i+1)%3] - face[i];
            const float along = QVector3D::dotProduct(start,ray) / rayLengthSquared;
            const float slope = QVector3D::dotProduct(edge,ray) / rayLengthSquared;
            const auto perpendicular = start - ray*along, side = edge - ray*slope;
            const float fraction = std::clamp(-QVector3D::dotProduct(perpendicular,side) /
                                              std::max(1e-12f,side.lengthSquared()),0.f,1.f);
            const float depth = along + fraction*slope;
            const float radius = depth*wireTolerance;
            if (depth >= 1 && depth < nearest && (perpendicular + side*fraction).lengthSquared() <= radius*radius)
                nearest = depth;
        }
    });
    return nearest;
}
const MapModel::GridMesh& MapModel::gridMesh() const {
    if (gridPose) return *gridPose;
    auto& grid = gridPose.emplace();
    // Entity ids can be reused after undo or replacement. Only identical
    // retained poses share a key across the three grid image caches.
    static std::atomic<quint64> nextKey{1};
    grid.cacheKey = nextKey.fetch_add(1, std::memory_order_relaxed);
    faces(0, [&](const auto& triangle, const auto&, const QImage*) {
        if (grid.triangles.isEmpty()) grid.low = grid.high = triangle[0];
        grid.triangles.append(triangle);
        for (const auto& vertex : triangle)
            for (int axis = 0; axis < 3; ++axis) {
                grid.low[axis] = std::min(grid.low[axis], vertex[axis]);
                grid.high[axis] = std::max(grid.high[axis], vertex[axis]);
            }
    });
    return grid;
}
QList<QMatrix4x4> MapModel::poseAt(double seconds) const {
    float frame = 0;
    if (sequence >= 0 && sequence < mesh->sequences.size()) {
        const auto& seq = mesh->sequences[sequence];
        if (seq.frames > 1)
            frame = float(std::fmod(seconds * seq.fps, seq.frames));
    }
    return mdl::pose(*mesh, sequence, frame);
}
mdl::Bounds MapModel::localPoseBounds(double seconds) const {
    const auto bones = poseAt(seconds);
    mdl::Bounds bounds{};
    bool first = true;
    // A pick needs a conservative box. Visit each posed vertex once without
    // expanding triangles, resolving skins, or applying an instance transform.
    visitBody(*this, [&](const mdl::PartModel& sub) {
        for (qsizetype i = 0; i < sub.vertices.size(); ++i) {
            const auto p = bones[sub.bones[i]].map(sub.vertices[i]);
            if (first) bounds = {p,p};
            else for (int axis=0; axis<3; ++axis) {
                bounds.min[axis] = std::min(bounds.min[axis],p[axis]);
                bounds.max[axis] = std::max(bounds.max[axis],p[axis]);
            }
            first = false;
        }
    });
    return bounds;
}
std::vector<MapModel::BindVertex> MapModel::bindVertices() const {
    // Match faces() corner order, including body group selection and UV seams.
    std::vector<BindVertex> result;
    result.reserve(size_t(triangleCount())*3);
    visitBody(*this,[&](const mdl::PartModel& sub) {
        for (const auto& tri : sub.triangles)
            for (const auto& corner : tri.corners)
                result.push_back({sub.vertices[corner.vertex],sub.bones[corner.vertex]});
    });
    return result;
}
void MapModel::faces(double seconds, const DrawFace& draw) const {
    const auto bones = poseAt(seconds);
    visitBody(*this, [&](const mdl::PartModel& sub) {
        QList<QVector3D> points;
        points.reserve(sub.vertices.size());
        for (int i = 0; i < sub.vertices.size(); ++i)
            points.append(transform.map(bones[sub.bones[i]].map(sub.vertices[i])));
        for (const auto& tri : sub.triangles) {
            const QImage* texture = nullptr;
            if (!mesh->skins.isEmpty()) {
                const auto& family = mesh->skins[skin >= 0 && skin < mesh->skins.size() ? skin : 0];
                const int index = family.value(tri.skinRef, -1);
                if (index >= 0 && index < mesh->textures.size())
                    texture = &mesh->textures[index].image;
            }
            draw({points[tri.corners[0].vertex], points[tri.corners[1].vertex], points[tri.corners[2].vertex]},
                 tri, texture);
        }
    });
}
} // namespace gams
