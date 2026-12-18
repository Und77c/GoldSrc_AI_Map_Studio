#include "deferred_mdl.h"
#include "brush_mdl.h"
#include "snapshot.h"
#include "services/qa/qa.h"
#include "core/mdl_core/model.h"
#include "core/wad_core/archive.h"
#include <QCache>
#include <QSet>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace gams {
namespace {
Error invalid(const QString& message, const QString& location = "gams_mdl") {
    return {"build.mdl", message, location};
}

bool meshForMdl(const MapDocument& doc, const MapBrush& brush, MdlBrush& solid) {
    QList<BrushPolygon> polygons;
    if (!meshBrushPlanes(brush, polygons, solid.low, solid.high)) return false;
    for (qsizetype i = 0; i < polygons.size(); ++i) {
        auto& poly = polygons[i];
        const auto& face = brush.faces[i];
        solid.faces.append({poly.inward, poly.distance, std::move(poly.vertices),
                            QString::fromLatin1(doc.view(face.texture))});
        solid.faces.last().setTextureMapping(face);
    }
    return true;
}

QList<MdlBrush> worldGeometry(const MapDocument& doc) {
    QList<MdlBrush> world;
    const auto& root = doc.entities().first();
    if (root.region != MapRegion::Known) return {};
    int classes = 0;
    for (const auto& field : root.pairs) {
        if (doc.view(field.key).compare("classname", Qt::CaseInsensitive)) continue;
        if (doc.view(field.value).compare("worldspawn", Qt::CaseInsensitive)) return {};
        ++classes;
    }
    if (classes != 1) return {};
    for (const auto& brush : root.brushes) {
        MdlBrush solid;
        if (meshForMdl(doc, brush, solid)) world.append(std::move(solid));
    }
    return world;
}

// Read only the frozen inputs, in the same order as the staged worldspawn.
class FrozenTextures {
    QCache<QString, wad::Archive> archives{wad::maxBytes};
    QHash<QString, QPair<QString, int>> entries;
    QStringList remaining;

    wad::Archive* open(const QString& path) {
        if (auto* cached = archives.object(path)) return cached;
        const auto loaded = wad::Archive::open(path);
        if (!loaded) return nullptr;
        auto* archive = new wad::Archive(loaded.value());
        return archives.insert(path, archive, archive->byteSize()) ? archive : nullptr;
    }
  public:
    FrozenTextures(const QDir& dir, const QStringList& wads) {
        for (const auto& file : wads) remaining.append(dir.filePath("snapshot/" + file));
    }
    QImage image(const QString& name) {
        while (!entries.contains(name) && !remaining.isEmpty()) {
            const auto path = remaining.takeFirst();
            const auto* archive = open(path);
            if (!archive) return {};
            int i = 0;
            for (const auto& e : archive->entries()) {
                const auto key = e.name.toUpper();
                if (e.previewable() && !entries.contains(key)) entries.insert(key, {path, i});
                ++i;
            }
        }
        if (!entries.contains(name)) return {};
        const auto [path, i] = entries.value(name);
        const auto* archive = open(path);
        if (!archive) return {};
        const auto pixels = archive->image(i, 0);
        return pixels ? pixels.value() : QImage{};
    }
};
}

Result<int> stageDeferredModels(QByteArray& mapBytes, const QDir& workspace, const QStringList& wads,
                                QList<assets::PackageResource>& resources) {
    if (!QLatin1StringView(mapBytes).contains(QLatin1StringView(deferredMdlClass), Qt::CaseInsensitive)) return 0;
    const auto parsed = MapDocument::parse(mapBytes);
    if (!parsed) return parsed.error();
    const auto& doc = parsed.value();
    QSet<QString> used;
    for (const auto& resource : resources) used.insert(resource.gamePath.toCaseFolded());
    QTemporaryDir staging(workspace.filePath(".models-XXXXXX"));
    if (!staging.isValid()) return invalid(staging.errorString());
    FrozenTextures textures(workspace, wads);
    MapReplacements changes;
    std::optional<QList<MdlBrush>> world;
    QList<assets::PackageResource> generated;
    for (const auto& entity : doc.entities()) {
        int markers = 0, names = 0, classes = 0;
        QString name;
        // Old markers predate automatic culling. Keep their original geometry.
        MdlFaceOptions options{false, false, true};
        bool hasSettings = false, invalidSettings = false;
        std::optional<bool> splitPartial;
        for (const auto& field : entity.pairs) {
            const auto key = doc.view(field.key);
            if (!key.compare("classname", Qt::CaseInsensitive)) {
                ++classes;
                if (!doc.view(field.value).compare(deferredMdlClass, Qt::CaseInsensitive)) ++markers;
            } else if (!key.compare(deferredMdlName, Qt::CaseInsensitive)) {
                name = QString::fromLatin1(doc.view(field.value));
                ++names;
            } else if (!key.compare(deferredMdlFaces, Qt::CaseInsensitive)) {
                const auto value = doc.view(field.value);
                if (hasSettings || value.size() != 1 || value[0] < '0' || value[0] > '7')
                    invalidSettings = true;
                else
                    options = MdlFaceOptions::fromFlags(value[0] - '0');
                hasSettings = true;
            } else if (!key.compare(deferredMdlSplit, Qt::CaseInsensitive)) {
                const auto value = doc.view(field.value);
                if (splitPartial.has_value() || (value != "0" && value != "1"))
                    invalidSettings = true;
                splitPartial = value == "1";
            }
        }
        if (!markers) continue;
        options.splitPartial = splitPartial.value_or(false);
        if (invalidSettings) return invalid("待转换的 MDL 面优化设置无效，请重新设置。");
        static const QRegularExpression legal(R"(\A[A-Za-z0-9_-]{1,40}(?:_[0-9]{3,7})?\z)");
        const auto filename = name + ".mdl";
        if (entity.region != MapRegion::Known || entity.brushes.isEmpty() || classes != 1 || names != 1 ||
            !legal.match(name).hasMatch() || !validBuildFileName(filename))
            return invalid("待转换的 MDL 缺少有效的固体或模型名，请重新设置。");
        const auto relative = "models/gams/" + filename;
        if (used.contains(relative.toCaseFolded()))
            return invalid("MDL 文件名重复，请重新命名：" + filename, relative);
        used.insert(relative.toCaseFolded());

        QList<MdlBrush> solids;
        for (const auto& brush : entity.brushes) {
            auto& solid = solids.emplaceBack();
            if (!meshForMdl(doc, brush, solid))
                return invalid("无法生成 MDL，请检查固体形状。", relative);
        }
        if (options.world && !world) world = worldGeometry(doc);
        const auto model = encodeBrushMdl(solids, filename, [&](const QString& key) { return textures.image(key); },
                                          [](const char* text) { return QString::fromUtf8(text); }, options,
                                          options.world ? *world : QList<MdlBrush>{});
        if (!model) return invalid(model.error().message, relative);
        const auto& bytes = model.value().bytes;
        const auto path = staging.filePath(filename);
        const auto written = writeFile(path, bytes);
        if (!written) return written.error();
        const auto check = mdl::open(path);
        if (!check) return invalid(check.error().message, relative);
        changes.insert(entity.span.begin, {entity.span, staticModelEntity(filename, model.value().origin)});
        generated.append({workspace.filePath(relative), relative,
                          QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())});
    }
    if (generated.isEmpty()) return 0;
    auto result = rewriteMapSpans(mapBytes, 0, changes);
    if (!result) return result.error();
    if (!workspace.mkdir("models") || !QDir().rename(staging.path(), workspace.filePath("models/gams")))
        return invalid("无法在本次构建目录中保存 MDL。", workspace.path());
    staging.setAutoRemove(false);
    mapBytes = result.value();
    resources.append(generated);
    return int(generated.size());
}
} // namespace gams
