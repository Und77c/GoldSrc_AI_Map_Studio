#include "ui_language.h"
#include "editor_materials.h"
#include "map_memory.h"
#include "missing_texture.h"
#include "zhlt_texture_help.h"
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPainter>
#include <QtConcurrentMap>
#include <QtConcurrentRun>
#include <algorithm>

namespace gams {
namespace {
int archiveCost(const wad::Archive& archive) { return int((archive.byteSize() + 1023) / 1024); }
} // namespace

bool EditorMaterials::Source::matches(const QFileInfo& file) const {
    return file.isFile() && path == file.absoluteFilePath() && bytes == file.size() && modified == file.lastModified();
}
bool EditorMaterials::currentSource(const QString& path) const {
    const QFileInfo file(path);
    return std::any_of(sources.cbegin(), sources.cend(), [&](const Source& source) { return source.matches(file); });
}
QStringList EditorMaterials::load(const QStringList& paths, bool reuseArchives) {
    beginResetModel();
    QHash<QString, wad::Archive> reusable;
    if (reuseArchives) {
        for (const int index : archives.keys()) {
            const auto& source = sources[index];
            if (paths.contains(source.path) && source.matches(QFileInfo(source.path)))
                reusable.insert(source.path, *archives.object(index));
        }
    }
    textures.clear();
    sources.clear();
    rows.clear();
    captionWidths.clear();
    names.clear();
    archives.clear();
    thumbs.clear();
    gallery.clear();
    QStringList errors;
    auto append = [&](const QString& path, const QDateTime& modified, const Result<wad::Archive>& loaded) {
        if (!loaded) {
            errors << QFileInfo(path).fileName() + " · " + loaded.error().message;
            return;
        }
        const auto& archive = loaded.value();
        const int source = int(sources.size());
        sources.append({archive.path(), archive.sha256(), archive.byteSize(), modified, archive.isImagePack()});
        for (int i = 0; i < archive.entries().size(); ++i) {
            const auto& e = archive.entries()[i];
            const auto key = e.name.toUpper();
            if (!e.previewable()) {
                if (e.type == 0x43)
                    errors << QFileInfo(path).fileName() + " · " + e.name + " · " + e.problem;
                continue;
            }
            const bool effective = !names.contains(key);
            if (effective) names.insert(key, int(rows.size()));
            rows.append({e.name, {e.mip.width, e.mip.height}, source, i, effective});
        }
        archives.insert(source, new wad::Archive(archive), archiveCost(archive));
    };
    // Read a small group concurrently, then publish in WAD precedence order on the GUI thread.
    struct Read {
        QString path;
        QDateTime modified;
        qint64 budget;
        std::optional<Result<wad::Archive>> result;
    };
    for (qsizetype i = 0; i < paths.size();) {
        QList<Read> batch;
        qint64 bytes = 0;
        while (i < paths.size() && batch.size() < 4) {
            const auto& path = paths[i];
            const QFileInfo file(path);
            const auto size = file.size();
            if (!batch.isEmpty() && size > 64 * 1024 * 1024 - bytes) break;
            auto& job = batch.emplaceBack(Read{path, file.lastModified(), size, {}});
            if (reusable.contains(path)) job.result.emplace(reusable.take(path));
            bytes += size;
            ++i;
        }
        auto read = [](Read& job) {
            if (!job.result) job.result = wad::Archive::open(job.path, job.budget);
        };
        if (batch.size() == 1) read(batch.first());
        else QtConcurrent::blockingMap(batch, read);
        for (const auto& job : std::as_const(batch)) append(job.path, job.modified, *job.result);
    }
    endResetModel();
    return errors;
}
int EditorMaterials::find(const QString& name) const { return names.value(name.toUpper(), -1); }
int EditorMaterials::captionWidth(int row, const QFontMetrics& metrics) const {
    if (row < 0 || row >= rows.size()) return 0;
    if (!captionMetrics || *captionMetrics != metrics || captionWidths.size() != rows.size()) {
        captionMetrics = metrics;
        captionWidths.fill(-1, rows.size());
    }
    auto& width = captionWidths[row];
    if (width < 0) width = metrics.horizontalAdvance(rows.at(row).name);
    return width;
}
QStringList EditorMaterials::unavailableUsedTextures() const {
    QStringList missing;
    for (auto it = uses.cbegin(); it != uses.cend(); ++it)
        if (find(it.key()) < 0) missing << it.key();
    missing.sort();
    return missing;
}
QString EditorMaterials::sourcePath(const QString& name) const {
    const auto row = find(name);
    return row >= 0 ? sources[rows[row].source].path : QString{};
}
void EditorMaterials::setBrightness(int percent) {
    percent = qBound(25, percent, 200);
    if (brightness_ == percent) return;
    brightness_ = percent;
    thumbs.clear();
    gallery.clear();
    textures.clear();
    updateUsed(uses);
    if (!rows.isEmpty()) emit dataChanged(index(0), index(rowCount()-1), {Qt::DecorationRole});
}
int EditorMaterials::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : int(rows.size());
}
static QImage decodeImage(const wad::Archive& archive, int entry, int mip, int brightness) {
    auto result = archive.image(entry, mip);
    if (!result) return {};
    if (brightness == 100) return result.value();
    auto pixels = result.value().convertToFormat(QImage::Format_ARGB32);
    auto channel = [brightness](int value) { return qMin(255, (value * brightness + 50) / 100); };
    for (int y = 0; y < pixels.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(pixels.scanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            const auto p = line[x];
            line[x] = qRgba(channel(qRed(p)), channel(qGreen(p)), channel(qBlue(p)), qAlpha(p));
        }
    }
    return pixels;
}
QImage EditorMaterials::originalImage(const QString& name) const {
    const int row = find(name);
    return row < 0 ? QImage{} : image(row, 0, true);
}
Result<wad::Archive> EditorMaterials::sourceArchive(int index, qint64 budget) const {
    if (index < 0 || index >= sources.size())
        return Error{"wad.source", uiText("尚未载入 WAD 纹理包"), {}};
    const auto& source = sources.at(index);
    if (source.bytes <= budget)
        if (const auto* cached = archives.object(index)) return *cached;
    auto archive = wad::Archive::open(source.path, budget);
    if (!archive) return archive.error();
    if (archive.value().sha256() != source.digest)
        return Error{"wad.changed", uiText("WAD 文件已改动，请刷新资源索引。"), source.path};
    return archive;
}
QImage EditorMaterials::image(int row, int mip, bool original) const {
    const auto& m = rows[row];
    auto* archive = archives.object(m.source);
    if (!archive) {
        auto a = sourceArchive(m.source, wad::maxBytes);
        if (!a) return {};
        archive = new wad::Archive(a.value());
        if (!archives.insert(m.source, archive, archiveCost(*archive)))
            return {};
    }
    return decodeImage(*archive,m.entry,mip,original ? 100 : brightness_);
}
QPixmap EditorMaterials::thumbnail(int row) const {
    if (row < 0 || row >= rows.size())
        return {};
    if (auto* cached = thumbs.object(row))
        return *cached;
    const auto size = rows[row].size;
    int mip = 0;
    while (mip < 3 && (std::max(size.width(), size.height()) >> (mip + 1)) >= 96)
        ++mip;
    auto pixels = image(row, mip);
    if (pixels.isNull())
        return {};
    auto tile = pixels.scaled(96, 96, Qt::KeepAspectRatio, Qt::FastTransformation);
    QPixmap pix(96, 96);
    pix.fill(Qt::transparent);
    QPainter painter(&pix);
    const QPoint origin((pix.width() - tile.width()) / 2, (pix.height() - tile.height()) / 2);
    if (rows[row].name.startsWith('{')) {
        painter.setClipRect(QRect(origin, tile.size()));
        for (int y = 0; y < tile.height(); y += 8)
            for (int x = 0; x < tile.width(); x += 8)
                painter.fillRect(QRect(origin + QPoint(x, y), QSize(8, 8)),
                                 ((x + y) / 8) % 2 ? QColor("#dedede") : QColor("#f4f4f4"));
    }
    painter.drawImage(origin, tile);
    painter.end();
    thumbs.insert(row, new QPixmap(pix));
    return pix;
}
QStringList EditorMaterials::sourcePaths() const {
    QStringList paths;
    for (const auto& source : sources) paths << source.path;
    return paths;
}

void EditorMaterials::prefetchGallery(const QList<int>& requestedRows) {
    if (prefetching || requestedRows.isEmpty()) return;
    QMap<int, Source> jobs;
    qint64 remaining = 64 * 1024 * 1024;
    for (const auto row : requestedRows) {
        if (row < 0 || row >= rows.size()) continue;
        const int id = rows.at(row).source;
        const auto& source = sources.at(id);
        if (archives.contains(id) || jobs.contains(id) || source.bytes > remaining) continue;
        jobs.insert(id, source);
        remaining -= source.bytes;
    }
    if (jobs.isEmpty()) return;
    using Snapshots = QMap<int, wad::Archive>;
    auto* watcher = new QFutureWatcher<Snapshots>(this);
    prefetching = true;
    const QPersistentModelIndex catalog(index(0));
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, catalog] {
        prefetching = false;
        watcher->deleteLater();
        if (!catalog.isValid()) return;
        const auto ready = watcher->result();
        for (auto it = ready.cbegin(); it != ready.cend(); ++it)
            if (!archives.contains(it.key()))
                archives.insert(it.key(), new wad::Archive(it.value()), archiveCost(it.value()));
    });
    // No QObject, pixmap or cache access on the worker. Resetting the model invalidates catalog.
    watcher->setFuture(QtConcurrent::run([jobs = std::move(jobs)] {
        Snapshots ready;
        for (auto it = jobs.cbegin(); it != jobs.cend(); ++it) {
            auto archive = wad::Archive::open(it->path, it->bytes);
            if (archive && archive.value().sha256() == it->digest) ready.insert(it.key(), archive.value());
        }
        return ready;
    }));
}

QPixmap EditorMaterials::galleryImage(int row, QSize target, int frame) const {
    if (row < 0 || row >= rows.size()) return {};
    const QString name = rows[row].name.toUpper();
    if (frame && name.size() > 2 && name[0] == '+' && name[1].isDigit() && find(name) == row) {
        const QString suffix = name.mid(2);
        int count = 0;
        while (count < 10 && find("+" + QString::number(count) + suffix) >= 0) ++count;
        if (count) row = find("+" + QString::number((frame + name[1].digitValue()) % count) + suffix);
    }
    const auto size = rows[row].size;
    int mip = 0;
    while (mip < 3 && (size.width() >> (mip + 1)) >= target.width() &&
           (size.height() >> (mip + 1)) >= target.height()) ++mip;
    const int key = row * 4 + mip;
    if (auto* hit = gallery.object(key)) return *hit;
    const auto pix = QPixmap::fromImage(image(row, mip));
    if (!pix.isNull()) gallery.insert(key, new QPixmap(pix), qMax(1, int(qint64(pix.width()) * pix.height() * 4 / 1024)));
    return pix;
}

QPixmap EditorMaterials::previewImage(const QString& name, QSize target, QSize* textureDimensions) const {
    const auto key = name.trimmed();
    const int row = find(key);
    auto pix = target.isValid() ? galleryImage(row, target) : thumbnail(row);
    QSize size;
    if (!pix.isNull()) {
        size = rows[row].size;
    } else if (!key.isEmpty()) {
        pix = QPixmap::fromImage(missingMapTexture());
        size = pix.size();
    }
    if (textureDimensions) *textureDimensions = size;
    return pix;
}

QVariant EditorMaterials::data(const QModelIndex& ix, int role) const {
    if (!ix.isValid() || ix.row() < 0 || ix.row() >= rows.size())
        return {};
    const auto& m = rows[ix.row()];
    switch (role) {
    case Qt::DisplayRole:
        return m.name;
    case Qt::DecorationRole:
        return thumbnail(ix.row());
    case EffectiveRole:
        return m.effective;
    case SizeRole:
        return m.size;
    case SourceRole:
        return m.source;
    case UsedRole:
        return m.effective ? uses.value(m.name.toUpper()) : 0;
    case Qt::ToolTipRole: {
        auto info = uiText("%1 · %2 × %3 · %4 个面使用")
            .arg(QFileInfo(sources[m.source].path).fileName())
            .arg(m.size.width())
            .arg(m.size.height())
            .arg(find(m.name) == ix.row() ? uses.value(m.name.toUpper()) : 0);
        const auto help = zhltTextureHelp(sources[m.source].path, m.name);
        if (!help.isEmpty()) info += "\n" + help;
        return info;
    }
    default:
        return {};
    }
}
void EditorMaterials::setCacheOptions(int megabytes, bool onDemand, bool animate) {
    if (budgetMiB == megabytes && onDemand_ == onDemand && animate_ == animate) return;
    budgetMiB = megabytes;
    onDemand_ = onDemand;
    animate_ = animate;
    textures.clear();
    updateUsed(uses);
}
void EditorMaterials::setPreviewTextures(QSet<QString> requested) {
    if (previewTextures == requested) return;
    previewTextures = std::move(requested);
    updateUsed(uses);
}
void EditorMaterials::updateUsed(QHash<QString, int> counts) {
    const bool changed = counts != uses;
    uses = std::move(counts);
    auto wanted = uses;
    for (const auto& name : previewTextures) wanted.insert(name, 1);
    if (animate_) {
        for (const auto& key : wanted.keys()) {
            if (key.size() < 2 || key[0] != '+' || !key[1].isDigit()) continue;
            for (int frame = 0; frame < 10; ++frame) {
                const auto name = "+" + QString::number(frame) + key.mid(2);
                if (find(name) >= 0) wanted.insert(name, 1);
            }
        }
    }
    textures.removeIf([&](auto it) { return (onDemand_ || changed) && !wanted.contains(it.key()); });
    qsizetype budget = qsizetype(budgetMiB) * 1024 * 1024;
    for (const auto& pixels : std::as_const(textures))
        if (pixels.cacheKey() != missingMapTexture().cacheKey()) budget -= pixels.sizeInBytes();
    QList<int> needed;
    for (auto it = wanted.cbegin(); it != wanted.cend(); ++it) {
        int row = find(it.key());
        if (textures.contains(it.key())) continue;
        if (row >= 0) needed << row;
        else if (!it.key().isEmpty()) textures.insert(it.key(), missingMapTexture());
    }
    std::sort(needed.begin(), needed.end()); // Decode each WAD's requested entries together.
    if (!onDemand_) {
        for (int i = 0; i < rows.size(); ++i) {
            const auto key = rows[i].name.toUpper();
            if (find(key) == i && !wanted.contains(key) && !textures.contains(key)) needed << i;
        }
    }
    // Reserve bytes in palette order before dispatch. Workers only read
    // immutable archives. QCache lookups, eviction and publication stay here.
    struct Decode {
        int row;
        const wad::Archive* archive;
        int entry;
        QImage pixels;
    };
    QList<Decode> batch;
    for (qsizetype next = 0; next < needed.size();) {
        batch.clear();
        qsizetype reserved = 0;
        while (next < needed.size() && batch.size() < 128 && reserved < 16*1024*1024) {
            const int row = needed[next];
            const auto& m = rows[row];
            const auto bytes = qsizetype(m.size.width()) * m.size.height() * 4;
            if (bytes > budget - reserved) {
                if (!batch.isEmpty()) break;
                ++next;
                continue;
            }
            const auto* archive = archives.object(m.source);
            if (!archive) break; // Reopening can evict a pending source.
            batch.append({row,archive,m.entry,{}});
            reserved += bytes;
            ++next;
        }
        auto decode = [brightness = brightness_](Decode& job) {
            job.pixels = mapMemory::renderPixels(decodeImage(*job.archive,job.entry,0,brightness));
        };
        if (batch.isEmpty()) {
            if (next == needed.size()) break;
            const int row = needed[next++];
            batch.append({row,nullptr,0,mapMemory::renderPixels(image(row,0))});
        } else if (batch.size() > 1 && reserved >= 1024*1024) {
            QtConcurrent::blockingMap(batch,decode);
        } else {
            for (auto& job : batch) decode(job);
        }
        for (auto& job : batch) {
            const auto key = rows[job.row].name.toUpper();
            if (job.pixels.isNull()) {
                if (wanted.contains(key)) textures.insert(key, missingMapTexture());
                continue;
            }
            budget -= job.pixels.sizeInBytes();
            textures.insert(key,std::move(job.pixels));
        }
    }
    if (changed && !rows.isEmpty())
        emit dataChanged(index(0), index(rowCount() - 1), {UsedRole, Qt::ToolTipRole});
}
} // namespace gams
