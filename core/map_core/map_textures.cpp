#include "map_textures.h"
#include "core/project/project.h"
#include "core/wad_core/archive.h"
#include <QCryptographicHash>
#include <QDir>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace gams {
bool MapDraft::ownsTemporaryWad(const QString& path) const {
    return textureScratch_ && QFileInfo(path).absolutePath().compare(textureScratch_->path(),Qt::CaseInsensitive)==0;
}

Result<QString> MapDraft::stageTextureWad(const QString& name, const QByteArray& bytes) {
    if (!wad::validImageTextureName(name) || !wad::ImagePack::verified(bytes))
        return Error{"wad.import","无效的图片纹理包。",name};
    if (!textureScratch_)
        textureScratch_ = std::make_shared<QTemporaryDir>(QDir::temp().filePath("gams-images-XXXXXX"));
    if (!textureScratch_->isValid() || gameTree(textureScratch_->path()))
        return Error{"wad.import","无法创建临时纹理目录。",textureScratch_->path()};
    // Immutable versions are shared by undo, redo and background snapshots.
    const auto hash = QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();
    const auto path = textureScratch_->filePath("gams_" + name + "_" + hash.left(16) + ".wad");
    QFile prior(path);
    if (!QFileInfo(path).isSymLink() && prior.open(QIODevice::ReadOnly) &&
        prior.size() == bytes.size() && prior.readAll() == bytes) return path;
    QTemporaryFile file;
    auto result = writeTextureExport(file,path,bytes);
    if (!result) return result.error();
    file.setAutoRemove(false);
    return path;
}

Result<bool> writeTextureExport(QTemporaryFile& file, const QString& path, const QByteArray& wad) {
    if (wad.isEmpty()) return true;
    file.setFileTemplate(QFileInfo(path).dir().filePath(".gams-images-XXXXXX"));
    if (!file.open() || file.write(wad) != wad.size() || !file.flush())
        return Error{"copy.wad_write","无法写入自定义纹理包。",path};
    file.close();
    // QTemporaryFile never replaces an existing target. Keep auto-remove on
    // until the matching MAP has also been published.
    if (!file.rename(path)) {
        if (QFileInfo::exists(path) || QFileInfo(path).isSymLink())
            return Error{"copy.wad_exists","纹理包已存在，请换一个名称。",path};
        return Error{"copy.wad_write","无法保存自定义纹理包。",path};
    }
    return true;
}

Result<TextureExport> prepareTextureExport(const MapDraft& draft, const QString& destination,
                                           const QString& requestedName, bool allowMerge, bool saveCurrent) {
    TextureExport result{draft.document(),{},{},{}};
    const auto& entities = draft.document().entities();
    const auto source = QFileInfo(draft.sourcePath()).absoluteDir();
    const QFileInfo target(destination);
    const auto folder = target.absoluteDir();
    wad::ImagePack pack;
    QString localName;
    QByteArray localBytes;
    int locals = 0;
    bool staged = false;
    QStringList refs, external;
    int slot = -1;
    PairId field = 0;
    int world = -1;
    for (int row = 0; row < entities.size(); ++row) {
        const int id = draft.entityIdAt(row);
        if (draft.firstValue(id,"classname") != "worldspawn") continue;
        const auto& pairs = entities[row].pairs;
        for (int i = 0; i < pairs.size(); ++i) {
            if (draft.display(pairs[i].key) != "wad") continue;
            auto values = draft.display(pairs[i].value).split(';');
            QStringList rewritten;
            for (auto ref : values) {
                const auto path = QDir::fromNativeSeparators(ref.trimmed());
                const QFileInfo file(source.absoluteFilePath(path));
                const bool temporary = draft.ownsTemporaryWad(file.absoluteFilePath());
                const bool local = file.fileName().endsWith(".wad",Qt::CaseInsensitive) &&
                                   file.absolutePath() == source.absolutePath();
                QFile input(file.absoluteFilePath());
                const bool managed = (temporary || local) && !file.isSymLink() && file.isFile() &&
                                     input.open(QIODevice::ReadOnly) && wad::ImagePack::marked(input.read(28));
                if (!managed) {
                    if (temporary)
                        return Error{"copy.wad_missing","临时纹理包丢失或已改变，未保存地图。",path};
                    external.append(file.fileName());
                    if (source != folder && QDir::isRelativePath(path) && !path.isEmpty() && file.isFile())
                        ref = file.absoluteFilePath();
                    rewritten.append(ref);
                    continue;
                }
                const auto archive = wad::Archive::open(file.absoluteFilePath());
                if (!archive || !archive.value().isImagePack() ||
                    (temporary && !file.completeBaseName().endsWith("_"+archive.value().sha256().left(16))))
                    return Error{"copy.wad_changed","自定义纹理包校验失败，未保存地图。",path};
                if (temporary) {
                    staged = true;
                } else {
                    ++locals;
                    localName = file.fileName();
                    localBytes = archive.value().contents();
                }
                const auto appended = pack.append(archive.value().contents(),{},true);
                if (!appended) return appended.error();
                if (slot < 0) {
                    world = id;
                    field = draft.pairId(id,i);
                    slot = int(rewritten.size());
                    rewritten.append(QString());
                } else if (field != draft.pairId(id,i)) {
                    return Error{"copy.wad_field","地图中有多个自定义纹理路径字段。",path};
                }
            }
            if (field && field == draft.pairId(id,i)) refs = rewritten;
        }
        break;
    }
    if (slot < 0 || (saveCurrent && !staged)) return result;
    auto name = requestedName.isEmpty() ? target.completeBaseName()+".wad" : requestedName.trimmed();
    // Only a normal save may extend a referenced pack. Recovery copies and
    // exports to other directories must stay independent of the source.
    const bool original = target==QFileInfo(draft.sourcePath());
    const bool extend = allowMerge && (staged || original) &&
                        locals==1 && source==folder && requestedName.isEmpty();
    // Removing a texture detaches the original pack. Re-merging it would silently
    // bring the removed texture back and mark the removal as saved.
    if (original && !extend && !saveCurrent)
        return Error{"copy.source","没有可直接合并的自定义包，请另存为新的 MAP。",destination};
    if (extend) name = localName;
    if (!name.endsWith(".wad",Qt::CaseInsensitive)) name += ".wad";
    static const QRegularExpression invalid(R"([<>:"/\\|?*;\x00-\x1f]|^(?:CON|NUL|AUX|PRN|COM[1-9¹²³]|LPT[1-9¹²³])\.)",
                                            QRegularExpression::CaseInsensitiveOption);
    if (name.size() > 255 || invalid.match(name).hasMatch() || name.startsWith('.') || name.size() <= 4)
        return Error{"copy.wad_name","请输入有效的 WAD 文件名，不要包含路径。",name};
    result.path = folder.filePath(name);
    const QFileInfo existing(result.path);
    if (external.contains(name,Qt::CaseInsensitive) || existing.isSymLink() || existing.isJunction())
        return Error{"copy.wad_exists","纹理包已存在或地图已引用同名包，请换一个名称。",result.path};
    if (extend) {
        result.previous = localBytes;
    } else if (existing.exists()) {
        // An image removed from an already referenced pack must not be
        // reintroduced by treating that detached file as a merge target.
        bool detached = false;
        if (saveCurrent && !draft.original().entities().isEmpty()) {
            const auto& originalMap = draft.original();
            for (const auto& pair : originalMap.entities().first().pairs) {
                if (originalMap.view(pair.key)!="wad") continue;
                const auto oldRefs = QString::fromUtf8(originalMap.view(pair.value)).split(';');
                for (const auto& ref : oldRefs)
                    if (QFileInfo(source.absoluteFilePath(QDir::fromNativeSeparators(ref.trimmed())))==existing)
                        detached = true;
            }
        }
        if (!allowMerge || !requestedName.isEmpty() || !existing.isFile() || detached)
            return Error{"copy.wad_exists","纹理包已存在，请换一个名称。",result.path};
        const auto prior = wad::Archive::open(result.path);
        if (!prior || !prior.value().isImagePack())
            return Error{"copy.wad_exists","已有 WAD 未通过 GAMS 校验，请换一个名称。",result.path};
        result.previous = prior.value().contents();
        wad::ImagePack combined;
        const auto base = combined.append(result.previous);
        if (!base) return base.error();
        const auto more = combined.append(pack.finish(),{},true);
        if (!more) return more.error();
        pack = std::move(combined);
    }
    refs[slot] = name;
    auto snapshot = draft.forkForBrushEdit();
    const auto changed = snapshot->apply(draft.revision(),{{PairAction::Set,world,field,"wad",refs.join(';')}});
    if (!changed) return changed.error();
    result.map = snapshot->document();
    result.wad = pack.finish();
    return result;
}
} // namespace gams
