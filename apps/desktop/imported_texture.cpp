#include "imported_texture.h"
#include "core/map_core/draft.h"
#include "ui_language.h"
#include "user_preferences.h"
#include "core/project/project.h"
#include "core/wad_core/archive.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace gams {
namespace importedTexture {
namespace {
QString key(const QString& path) {
    const auto file = QDir::cleanPath(path).toCaseFolded().toUtf8();
    return "editor/importedTextures/" + QCryptographicHash::hash(file,QCryptographicHash::Sha256).toHex();
}
} // namespace

bool matches(const QString& path, const QByteArray& digest) {
    return !digest.isEmpty() && userPreferences::store().value(key(path)).toByteArray() == digest;
}

Result<bool> detach(MapDraft& draft, const QString& mapPath, const QString& path, const QString& name) {
    const auto unavailable = Error{"wad.detach",uiText("无法确认导入来源或地图引用，未移除纹理。"),path};
    const QFileInfo file(path);
    if (draft.document().region() != MapRegion::Known || file.isSymLink() ||
        file.canonicalFilePath().compare(QDir::cleanPath(path),Qt::CaseInsensitive) || gameTree(file.absolutePath()))
        return unavailable;
    const auto archive = wad::Archive::open(path);
    if (!archive) return unavailable;
    const auto& items = archive.value().entries();
    const bool legacy = file.dir().dirName()=="gams_textures" && items.size()==1 &&
                        matches(path,archive.value().sha256());
    if ((!legacy && !archive.value().isImagePack()) ||
        std::count_if(items.cbegin(),items.cend(),[&](const auto& item){ return item.name==name; })!=1)
        return unavailable;
    const auto profiles = userPreferences::store().value("editor/game/resources").toMap().value("wads").toStringList();
    for (const auto& profile : profiles)
        if (QFileInfo(profile) == QFileInfo(path)) return unavailable;
    const auto busy = Error{"wad.in_use",uiText("地图正在使用此纹理，请先替换后再移除。"),name};
    // Inspect the current MAP again after confirmation, including hidden brushes and decals.
    const auto& entities = draft.document().entities();
    int world = -1;
    for (int row = 0; row < entities.size(); ++row) {
        const auto& owner = entities[row];
        const int id = draft.entityIdAt(row);
        if (owner.region != MapRegion::Known) return unavailable;
        if (draft.firstValue(id,"classname") == "worldspawn") {
            if (world >= 0) return unavailable;
            world = row;
        }
        for (const auto& pair : owner.pairs)
            if (!draft.display(pair.key).compare("texture",Qt::CaseInsensitive) &&
                !draft.display(pair.value).compare(name,Qt::CaseInsensitive)) return busy;
        for (const auto& solid : owner.brushes) {
            if (solid.region != MapRegion::Known) return unavailable;
            for (const auto& face : solid.faces)
                if (!draft.display(face.texture).compare(name,Qt::CaseInsensitive)) return busy;
        }
    }
    if (world < 0) return unavailable;
    const int id = draft.entityIdAt(world);
    const auto& pairs = entities[world].pairs;
    PairId field = 0;
    QStringList refs;
    for (int i = 0; i < pairs.size(); ++i) {
        if (draft.display(pairs[i].key) != "wad") continue;
        if (field) return unavailable;
        field = draft.pairId(id,i);
        refs = draft.display(pairs[i].value).split(';');
    }
    const QDir base = QFileInfo(mapPath).absoluteDir();
    const auto found = std::find_if(refs.cbegin(),refs.cend(),[&](const QString& ref) {
        const auto relative = QDir::fromNativeSeparators(ref.trimmed());
        return !relative.isEmpty() && QFileInfo(base.absoluteFilePath(relative)) == QFileInfo(path);
    });
    if (!field || found==refs.cend()) return unavailable;
    const auto index = found-refs.cbegin();
    if (items.size()==1) {
        refs.removeAt(index);
    } else {
        wad::ImagePack remaining;
        auto packed = remaining.append(archive.value().contents(),name);
        if (!packed) return packed.error();
        const auto staged = draft.stageTextureWad("PACK",remaining.finish());
        if (!staged) return staged.error();
        refs[index] = staged.value();
    }
    const bool empty = std::all_of(refs.cbegin(),refs.cend(),[](const QString& ref){return ref.trimmed().isEmpty();});
    const PairEdit edit{empty ? PairAction::Remove : PairAction::Set,id,field,"wad",refs.join(';')};
    return draft.apply(draft.revision(),{edit});
}
} // namespace importedTexture
} // namespace gams
