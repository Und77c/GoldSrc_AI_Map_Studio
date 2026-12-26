#include "bsp_transfer.h"
#include "core/wad_core/archive.h"
#include "game_resources.h"
#include "ui_language.h"
#include <QCache>
#include <QMutex>
#include <memory>

namespace gams {
bool BspTextures::accepts(const QString& name, QSize size) const {
    // Bound expanded ARGB pixels, including when many slots share a single source.
    const qint64 area = qint64(size.width()) * size.height();
    return size.isValid() && !size.isEmpty() && sizes.value(name) == size &&
           pixels + (images.contains(name) ? 0 : area) <= 32LL * 1024 * 1024;
}

void BspTextures::insert(const QString& name, const QImage& indexed, const QString& path) {
    if (!accepts(name, indexed.size()))
        return;
    auto image = indexed.convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return;
    if (!images.contains(name))
        pixels += qint64(image.width()) * image.height();
    images.insert(name, std::move(image));
    if (!path.isEmpty())
        archives.insert(name, path);
}

namespace {
// Share immutable expanded pixels between BSP tabs. Never share Vulkan
// objects across devices. A path and timestamp alone cannot identify edits.
struct SharedMip {
    QByteArray source;
    QImage image;
};
QImage externalImage(const wad::Archive& archive,int slot,const QString& path) {
    const auto& entry=archive.entries().at(slot);
    const auto bytes=QByteArrayView(archive.contents()).sliced(entry.offset,entry.diskSize);
    const auto key=qMakePair(path,entry.name);
    static QMutex mutex;
    static QCache<QPair<QString,QString>,SharedMip> cache(16*1024*1024);
    {
        QMutexLocker lock(&mutex);
        const auto* old=cache.object(key);
        if (old && QByteArrayView(old->source)==bytes) return old->image;
    }
    const auto decoded=archive.image(slot,0);
    if (!decoded) return {};
    auto pixels=decoded.value().convertToFormat(QImage::Format_ARGB32);
    const auto cost=pixels.sizeInBytes()+bytes.size()+2*(path.size()+entry.name.size())+512;
    if (!pixels.isNull() && cost<=4*1024*1024) {
        auto item=std::make_unique<SharedMip>(SharedMip{bytes.toByteArray(),pixels});
        QMutexLocker lock(&mutex);
        cache.insert(key,item.release(),cost);
    }
    return pixels;
}
}

QStringList BspTextures::findWads(const QString& bspPath, const QVariantMap& resources) const {
    if (images.size() == sizes.size())
        return {};
    const QFileInfo bsp(bspPath);
    QDir folder = bsp.absoluteDir();
    QStringList roots{folder.absolutePath()};
    if (!folder.dirName().compare("maps", Qt::CaseInsensitive) && folder.cdUp())
        roots << folder.absolutePath();
    roots = gameSearchRoots(resources, roots, {});
    const auto configured = resources.value("wads").toStringList();
    QStringList paths;
    // A BSP may contain another author's absolute paths. Resolve only the basename in local roots.
    for (const auto& name : wadNames) {
        for (const auto& root : roots) {
            QFileInfo candidate(QDir(root).filePath(name));
            if (candidate.isFile()) {
                paths << candidate.absoluteFilePath();
                break;
            }
        }
        for (const auto& file : configured)
            if (!QFileInfo(file).fileName().compare(name, Qt::CaseInsensitive))
                paths << file;
    }
    for (const auto& file : bsp.absoluteDir().entryInfoList({"*.wad"}, QDir::Files, QDir::Name))
        paths << file.absoluteFilePath();
    paths << configured;
    if (wadNames.isEmpty()) {
        for (int i = 1; i < roots.size(); ++i)
            for (const auto& file : QDir(roots[i]).entryInfoList({"*.wad"}, QDir::Files, QDir::Name))
                paths << file.absoluteFilePath();
    }
    paths.removeDuplicates();
    return paths;
}

QStringList BspTextures::loadWads(const QStringList& paths, bool manual) {
    QStringList issues;
    QSet<QString> loaded;
    qint64 remaining = 512LL * 1024 * 1024;
    for (const auto& path : paths) {
        if (!manual && images.size() == sizes.size())
            break;
        const QFileInfo file(path);
        if (file.size() > remaining) {
            issues << uiText("BSP 超出预览大小限制。");
            break;
        }
        const auto wad = wad::Archive::open(path, remaining);
        if (!wad) {
            issues << file.fileName() + " · " + wad.error().message;
            continue;
        }
        remaining -= wad.value().byteSize();
        const auto& entries = wad.value().entries();
        for (int i = 0; i < entries.size(); ++i) {
            const auto& entry = entries[i];
            const auto name = entry.name.toUpper();
            // Embedded images always win. Manual choices may replace an earlier external source.
            if (loaded.contains(name) || (images.contains(name) && (!manual || !archives.contains(name))) ||
                !entry.previewable() || !accepts(name, QSize(entry.mip.width, entry.mip.height)))
                continue;
            const auto image=externalImage(wad.value(),i,file.absoluteFilePath());
            if (image.isNull()) continue;
            insert(name,image,file.absoluteFilePath());
            loaded.insert(name);
        }
    }
    if (manual && loaded.isEmpty() && issues.isEmpty())
        issues << uiText("没有匹配的外部纹理，请检查名称和尺寸。");
    return issues;
}
} // namespace gams
