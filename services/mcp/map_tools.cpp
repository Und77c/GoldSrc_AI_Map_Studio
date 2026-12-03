#include "map_tools.h"
#include "apps/desktop/editor_materials.h"
#include "apps/desktop/editor_render.h"
#include "apps/desktop/map_import.h"
#include "apps/desktop/map_models.h"
#include "core/assets/index.h"
#include "services/tutorials/reading.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <algorithm>

namespace gams::mcp {
namespace {
QStringList rootsFor(const QFileInfo& source, const QString& extra) {
    QStringList roots;
    for (const auto& path : {extra, source.absolutePath()}) {
        if (path.isEmpty()) continue;
        const QDir folder(path);
        for (const auto& name : {source.completeBaseName(), folder.dirName()}) {
            QDir child(folder.filePath(name));
            if (child.exists("models") || child.exists("sound") || child.exists("sprites") || child.exists("maps")) {
                roots << child.canonicalPath();
                break;
            }
        }
        roots << folder.canonicalPath();
    }
    roots.removeDuplicates();
    return roots;
}

QStringList packageWads(const MapDraft& draft, const QStringList& roots, QStringList& missing) {
    QStringList sidecars, resolved;
    for (const auto& root : roots) {
        for (const auto& file : QDir(root).entryInfoList({"*.wad"}, QDir::Files, QDir::Name))
            sidecars << file.canonicalFilePath();
    }
    for (int i = 0; i < draft.document().entities().size(); ++i) {
        const auto id = draft.entityIdAt(i);
        if (draft.firstValue(id, "classname") != "worldspawn") continue;
        for (const auto& ref : draft.firstValue(id, "wad").split(';', Qt::SkipEmptyParts)) {
            const auto name = QFileInfo(QString(ref).trimmed().replace('\\', '/')).fileName();
            if (!name.endsWith(".wad", Qt::CaseInsensitive)) continue;
            const auto found = std::find_if(sidecars.cbegin(), sidecars.cend(), [&](const QString& file) {
                return QFileInfo(file).fileName().compare(name, Qt::CaseInsensitive) == 0;
            });
            if (found == sidecars.cend()) missing << name;
            else resolved << *found;
        }
        break;
    }
    resolved.append(sidecars);
    resolved.removeDuplicates();
    missing.removeDuplicates();
    return resolved;
}

QJsonObject measure(const MapDraft& draft, const BrushScene& scene, const QStringList& roots,
                    const EditorMaterials& materials) {
    MapModels models;
    models.roots = roots;
    models.refresh(draft, scene.points);
    EditorCamera camera;
    camera.pitch = 0;
    camera.modelDistance = 500;
    camera.models = &models;
    QString origin = "editor_default";
    for (const auto& point : scene.points) {
        if (point.classname == "info_player_start" || point.classname == "info_player_deathmatch") {
            camera.eye = point.position + QVector3D(0, 0, 17);
            origin = point.classname;
            break;
        }
    }
    QJsonArray views;
    for (int yaw : {0, 90, 180, 270}) {
        camera.yaw = yaw;
        QList<double> timings[2];
        const QSize sizes[] = {{800, 450}, {480, 270}};
        for (int round = 0; round <= 5; ++round) {
            for (int slot = 0; slot < 2; ++slot) {
                const int mode = (slot + round) % 2;
                QElapsedTimer timer;
                timer.start();
                auto frame = renderMap(scene, camera, sizes[mode], materials.renderImages(),
                                       -1, -1, 0, {}, {}, RenderStyle::Textured);
                const double ms = timer.nsecsElapsed() / 1e6;
                if (frame.isNull()) return {};
                if (round) timings[mode].append(ms);
            }
        }
        for (int mode = 0; mode < 2; ++mode) {
            auto& t = timings[mode];
            std::sort(t.begin(), t.end());
            views.append(QJsonObject{{"yaw", yaw}, {"width", sizes[mode].width()}, {"height", sizes[mode].height()},
                                     {"median_ms", t.at(t.size()/2)}, {"max_ms", t.last()}});
        }
    }
    return {{"measurement", "editor CPU textured render only"}, {"camera_origin", origin},
            {"eye", QJsonArray{camera.eye.x(), camera.eye.y(), camera.eye.z()}},
            {"model_distance", camera.modelDistance}, {"samples_per_view", 5}, {"warmups_per_view", 1},
            {"model_triangles", models.loadReport().triangles}, {"views", views}};
}
} // namespace

Result<QJsonObject> analyze(const QString& path, const QString& assetRoot, bool benchmark) {
    const QFileInfo source(path);
    if (!source.isAbsolute() || !source.isFile() ||
        !QStringList{"map","rmf","jmf","ent","vmf"}.contains(source.suffix().toLower()))
        return Error{"map.path", "Supply an absolute path to an existing supported map.", path};
    if (!assetRoot.isEmpty() && (!QFileInfo(assetRoot).isAbsolute() || !QFileInfo(assetRoot).isDir()))
        return Error{"assets.root", "Asset root must be an existing absolute directory.", assetRoot};
    QElapsedTimer timer;
    timer.start();
    auto loaded = readEditorMap(source.absoluteFilePath(), {});
    if (!loaded) return loaded.error();
    const auto importMs = timer.elapsed();
    const auto& doc = loaded.value().document;
    if (doc.region() != MapRegion::Known || doc.entities().isEmpty())
        return Error{"map.geometry", "Incomplete or unsupported map geometry.", path};
    MapDraft draft(doc, loaded.value().draftPath);
    const auto roots = rootsFor(source, assetRoot);
    const auto scene = BrushScene::build(draft);
    QHash<QString,int> used;
    qsizetype brushes = 0;
    for (const auto& entity : doc.entities()) {
        brushes += entity.brushes.size();
        for (const auto& brush : entity.brushes)
            for (const auto& face : brush.faces) ++used[draft.display(face.texture).toUpper()];
    }
    EditorMaterials materials;
    QStringList missingWads;
    const auto wadIssues = materials.load(packageWads(draft, roots, missingWads));
    materials.updateUsed(used);
    QJsonObject result{{"map", source.absoluteFilePath()}, {"roots", QJsonArray::fromStringList(roots)},
                       {"import_ms", importMs}, {"entities", doc.entities().size()}, {"brushes", brushes},
                       {"preview_omitted_brushes", scene.omitted}};
    if (benchmark) {
        const auto timing = measure(draft, scene, roots, materials);
        if (timing.isEmpty()) return Error{"render.failed", "Renderer returned an empty frame.", path};
        result["benchmark"] = timing;
    } else {
        QJsonArray issues;
        for (const auto& issue : assets::checkEntityResources(doc, roots, {}))
            issues.append(QJsonObject{{"code", issue.code}, {"message", issue.message}, {"location", issue.location}});
        result["wads_loaded"] = QJsonArray::fromStringList(materials.sourcePaths());
        result["wad_warnings"] = QJsonArray::fromStringList(wadIssues);
        result["missing_wads"] = QJsonArray::fromStringList(missingWads);
        result["used_texture_names"] = used.size();
        result["missing_or_unreadable_textures"] = QJsonArray::fromStringList(materials.unavailableUsedTextures());
        result["entity_resource_issues"] = issues;
    }
    return result;
}

QJsonObject readings(const QString& question) {
    QJsonArray articles;
    for (const auto& r : tutorials::study(question, "zh-CN"))
        articles.append(QJsonObject{{"title", r.sourceTitle}, {"url", r.url}, {"sha256", r.digest},
                                    {"paragraph", r.paragraph}, {"text", r.passage}, {"local_article", r.fromLocalArticle}});
    return {{"readings", articles}};
}
} // namespace gams::mcp
