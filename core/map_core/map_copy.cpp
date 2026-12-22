#include "map_copy.h"
#include "map_textures.h"
#include "core/wad_core/archive.h"
#include "core/project/project.h"
#include "source.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QScopeGuard>
#include <cstring>
#include <filesystem>
#ifdef Q_OS_WIN
#include <io.h>
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#endif

namespace gams {
namespace {
#ifdef Q_OS_WIN
bool missing(DWORD error) { return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND; }
#endif
QString resolvedName(const QString& path) {
    QFileInfo file(path);
    return QDir(file.dir().canonicalPath()).filePath(file.fileName());
}
Result<QString> destinationPath(const QString& path, const QString& source, const QString& originalCanonical,
                                bool allowSource = false) {
    QFileInfo file(path);
    const auto parent = file.dir().canonicalPath();
    const auto name = file.fileName();
    if (!file.isAbsolute() || parent.isEmpty() || !name.endsWith(".map", Qt::CaseInsensitive))
        return Error{"copy.path", "Choose a new .map file in an existing directory.", path};
#ifdef Q_OS_WIN
    static const QRegularExpression reserved(R"(^(CON|NUL|AUX|PRN|COM[1-9¹²³]|LPT[1-9¹²³])(?:\.|$))",
                                             QRegularExpression::CaseInsensitiveOption);
    const auto normalized = QDir::fromNativeSeparators(path);
    if (normalized.startsWith("//?/") || normalized.startsWith("//./") || normalized.mid(2).contains(':') ||
        reserved.match(name).hasMatch())
        return Error{"copy.path", "Choose a regular Windows filename.", path};
#endif
    const auto target = QDir(parent).filePath(name);
    if (gameTree(parent))
        return Error{"copy.game", "Choose a destination outside the game installation.", path};
    if (allowSource && file.isFile() && !file.isSymLink() && !originalCanonical.isEmpty() &&
        target.compare(originalCanonical,Qt::CaseInsensitive)==0 && QFileInfo(source)==file)
        return target;
    if (target.compare(resolvedName(source), Qt::CaseInsensitive) == 0 ||
        target.compare(originalCanonical, Qt::CaseInsensitive) == 0)
        return Error{"copy.source", "The source MAP is reserved. Choose another filename.", path};
    if (file.exists() || file.isSymLink())
        return Error{"copy.exists", "This destination already exists. Choose a new filename.", path};
    return target;
}
bool syncFile(QFile& file) {
    if (!file.flush())
        return false;
#ifdef Q_OS_WIN
    return ::_commit(file.handle()) == 0;
#else
    return ::fsync(file.handle()) == 0;
#endif
}
enum class FileOperation { Publish, Move, RemoveBackup };
Result<bool> verifiedOperation(const QString& temp, const QString& target, const QString& hash,
                               FileOperation operation) {
    const bool remove = operation==FileOperation::RemoveBackup;
#ifdef Q_OS_WIN
    // Hash, move or remove on the same handle, excluding concurrent writers.
    HANDLE raw = CreateFileW(reinterpret_cast<LPCWSTR>(temp.utf16()), GENERIC_READ | DELETE, FILE_SHARE_READ,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw == INVALID_HANDLE_VALUE)
        return Error{"copy.verify", "Could not lock the temporary MAP for verification.", temp};
    const std::unique_ptr<void, decltype(&CloseHandle)> handle(raw, CloseHandle);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(raw, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        info.nFileSizeHigh || info.nFileSizeLow > maxMapBytes ||
        (operation!=FileOperation::Publish && (info.nNumberOfLinks!=1 || (info.dwFileAttributes & FILE_ATTRIBUTE_READONLY))))
        return Error{"copy.verify", "Temporary MAP is no longer a regular bounded file.", temp};
    // Stream from the same locked handle used for the exclusive rename.
    BCRYPT_HASH_HANDLE sha{};
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&sha,nullptr,0,nullptr,0,0)<0)
        return Error{"copy.verify", "Could not initialize SHA256.", temp};
    const auto release = qScopeGuard([&] { BCryptDestroyHash(sha); });
    std::array<char, 64 * 1024> buffer;
    DWORD count{};
    do {
        if (!ReadFile(raw, buffer.data(), DWORD(buffer.size()), &count, nullptr))
            return Error{"copy.verify", "Could not read the complete temporary MAP.", temp};
        if (count && BCryptHashData(sha,reinterpret_cast<PUCHAR>(buffer.data()),count,0)<0)
            return Error{"copy.verify", "Could not verify the complete temporary MAP.", temp};
    } while (count);
    QByteArray digest(32,Qt::Uninitialized);
    if (BCryptFinishHash(sha,reinterpret_cast<PUCHAR>(digest.data()),32,0)<0)
        return Error{"copy.verify", "Temporary MAP failed SHA256 verification.", temp};
    if (QString::fromLatin1(digest.toHex())!=hash) {
        if (remove) return false; // A changed backup is no longer managed.
        return Error{"copy.verify", "Temporary MAP failed SHA256 verification.", temp};
    }
    if (remove) {
        FILE_DISPOSITION_INFO disposition{TRUE};
        if (!SetFileInformationByHandle(raw,FileDispositionInfo,&disposition,sizeof(disposition)))
            return Error{"backup.busy","无法清理旧备份。",temp};
        return true;
    }
    const QString native = QDir::toNativeSeparators(target);
    const auto length = native.size() * sizeof(wchar_t);
    QByteArray storage(sizeof(FILE_RENAME_INFO) + length, '\0');
    auto* rename = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    rename->ReplaceIfExists = FALSE;
    rename->FileNameLength = DWORD(length);
    std::memcpy(rename->FileName, native.utf16(), size_t(length));
    if (SetFileInformationByHandle(raw, FileRenameInfo, rename, DWORD(storage.size())))
        return true;
    const auto error = std::error_code(int(GetLastError()), std::system_category());
#else
    auto verified = hashFile(temp);
    if (remove) {
        if (!verified) return verified.error();
        if (verified.value()!=hash) return false;
        std::error_code ec;
        if (std::filesystem::hard_link_count(QFileInfo(temp).filesystemFilePath(),ec)!=1 || ec ||
            !QFile::remove(temp)) return Error{"backup.busy","无法清理旧备份。",temp};
        return true;
    }
    if (!verified || verified.value() != hash)
        return Error{"copy.verify", "Temporary MAP failed SHA256 verification.", temp};
    // Both names are in the same directory. link() atomically fails if the target exists.
    std::error_code error;
    std::filesystem::create_hard_link(QFileInfo(temp).filesystemFilePath(),
                                      QFileInfo(target).filesystemFilePath(), error);
    if (!error && operation==FileOperation::Move && !QFile::remove(temp)) {
        QFile::remove(target);
        return Error{"copy.move","无法移动原文件。",temp};
    }
    if (!error)
        return true;
#endif
    return Error{"copy.publish", QString::fromLocal8Bit(error.message().c_str()), target};
}
Result<bool> publishExclusive(const QString& temp, const QString& target, const QString& hash,
                              bool moveOriginal = false) {
    return verifiedOperation(temp,target,hash,moveOriginal ? FileOperation::Move : FileOperation::Publish);
}

QString wadDigest(const QByteArray& bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}

Result<QString> moveToBackup(const QString& path, const QString& hash) {
    auto candidate = path+".bak";
    for (qint64 n=1; QFileInfo::exists(candidate) || QFileInfo(candidate).isSymLink(); ++n) {
        candidate = path+"."+QString::number(n)+".bak";
    }
    // Verify the current contents and move the same locked file on Windows.
    // A new file appearing at the backup path wins and aborts the save.
    auto saved = publishExclusive(path,candidate,hash,true);
    if (!saved)
        return Error{"copy.backup","原文件已改变、被占用或无法备份，未更新。",path};
    return candidate;
}

// Move the verified original itself to a fresh backup name. Every subsequent
// move is also exclusive: a competing file must never be replaced on rollback.
Result<bool> mergeWad(const QString& path, const QByteArray& prior, const QByteArray& next,
                      QString& backup, QString& oldHash, const std::function<Result<bool>()>& publishMap) {
    const QFileInfo file(path);
    if (file.isSymLink() || !file.isFile() || !wad::ImagePack::verified(prior) ||
        !wad::ImagePack::verified(next))
        return Error{"copy.wad_changed","自定义纹理包校验失败，未更新。",path};
    if (prior==next) {
        const auto current = wad::Archive::open(path);
        if (!current || current.value().contents()!=prior)
            return Error{"copy.wad_changed","纹理包已发生变化，请重新加载。",path};
        return publishMap();
    }
    const auto temp = file.dir().filePath(".gams-wad-"+QUuid::createUuid().toString(QUuid::WithoutBraces));
    QFile pending(temp);
    if (!pending.open(QIODevice::WriteOnly|QIODevice::NewOnly))
        return Error{"copy.wad_write",pending.errorString(),temp};
    bool ownsTemp = true;
    const auto cleanup = qScopeGuard([&] { if (ownsTemp) pending.remove(); });
    if (pending.write(next)!=next.size() || !syncFile(pending))
        return Error{"copy.wad_write","无法写入新的纹理包，原包未改变。",path};
    pending.close(); // Release the native handle before the locked no-replace move.
    oldHash = wadDigest(prior);
    const auto newHash = wadDigest(next);
    auto saved = moveToBackup(path,oldHash);
    if (!saved)
        return Error{"copy.wad_backup","原纹理包已改变、被占用或无法备份，未更新。",path};
    backup = saved.value();
    const auto installed = publishExclusive(temp,path,newHash,true);
    Error failure{"copy.wad_write","新纹理包写入失败，原包已还原。",path};
    if (installed) {
        ownsTemp = false;
        auto published = publishMap();
        if (published) return true;
        failure = published.error();
        if (!publishExclusive(path,temp,newHash,true))
            return Error{"copy.wad_restore","地图保存失败，无法自动还原。原纹理包位于 "+backup,backup};
        ownsTemp = true;
    }
    if (!publishExclusive(backup,path,oldHash,true))
        return Error{"copy.wad_restore","无法自动还原。原纹理包位于 "+backup,backup};
    backup.clear();
    return failure;
}
} // namespace

Result<bool> removeVerifiedBackup(const PublishedBackup& backup) {
    const QFileInfo source(backup.source), file(backup.path);
    static const QRegularExpression suffix(R"(\A(?:\.[1-9][0-9]{0,18})?\.bak\z)");
    if (!source.isAbsolute() || !source.isFile() || source.isSymLink() ||
        (source.suffix().compare("map",Qt::CaseInsensitive) && source.suffix().compare("wad",Qt::CaseInsensitive)) ||
        !backup.path.startsWith(backup.source) || !suffix.match(backup.path.mid(backup.source.size())).hasMatch() ||
        !file.isFile() || file.isSymLink() || file.isJunction() ||
        file.canonicalFilePath().compare(QDir::cleanPath(backup.path),Qt::CaseInsensitive) ||
        gameTree(file.canonicalPath())) return false;
    return verifiedOperation(backup.path,{},backup.hash,FileOperation::RemoveBackup);
}

QList<PublishedBackup> PendingMapCopy::publishedBackups() const {
    QList<PublishedBackup> result;
    if (!published_) return result;
    if (!mapBackup_.isEmpty()) result.append({target_,mapBackup_,sourceHash_});
    if (!wadBackup_.isEmpty()) result.append({wadPath_,wadBackup_,wadBackupHash_});
    return result;
}

Result<DiskSource> inspectDiskSource(const QString& path) {
    if (path.isEmpty())
        return Error{"copy.source", "No source file is associated with this draft.", path};
#ifdef Q_OS_WIN
    if (GetFileAttributesW(reinterpret_cast<LPCWSTR>(path.utf16())) == INVALID_FILE_ATTRIBUTES) {
        if (missing(GetLastError()))
            return DiskSource{"missing", {}};
        return Error{"copy.source", "Unable to inspect the source file.", path};
    }
#else
    if (!QFileInfo::exists(path))
        return DiskSource{"missing", {}};
#endif
    auto bytes = readMapBytes(path);
    if (!bytes)
        return bytes.error();
#ifdef Q_OS_WIN
    QByteArray digest(32,Qt::Uninitialized);
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.value().constData())),
                   ULONG(bytes.value().size()),reinterpret_cast<PUCHAR>(digest.data()),32)>=0)
        return DiskSource{QString::fromLatin1(digest.toHex()),bytes.value()};
#endif
    return DiskSource{
        QString::fromLatin1(QCryptographicHash::hash(bytes.value(), QCryptographicHash::Sha256).toHex()),
        bytes.value()};
}
PendingMapCopy::~PendingMapCopy() {
    if (!temporary_.isEmpty())
        QFile::remove(temporary_);
}
Result<std::shared_ptr<PendingMapCopy>> PendingMapCopy::prepare(const MapDraft& draft, quint64 reviewedRevision,
                                                                const QString& destination) {
    return prepare(draft,reviewedRevision,destination,{});
}
Result<std::shared_ptr<PendingMapCopy>> PendingMapCopy::prepare(const MapDraft& draft, quint64 reviewedRevision,
                                                                const QString& destination, const QString& wadName,
                                                                MapSaveMode mode) {
    if (draft.sourcePath_.isEmpty() || reviewedRevision != draft.revision())
        return Error{"copy.revision", "Reopen the review for the current source and revision.", destination};
    auto target = destinationPath(destination, draft.sourcePath_, draft.openedCanonical_,mode!=MapSaveMode::FirstSave);
    if (!target)
        return target.error();
    auto staged = std::shared_ptr<PendingMapCopy>(new PendingMapCopy);
    staged->target_ = target.value();
    staged->mode_ = mode;
    staged->sourceHash_ = draft.original().sha256();
    const bool original = staged->target_.compare(draft.openedCanonical_,Qt::CaseInsensitive)==0;
    if (mode==MapSaveMode::Current && (!original || !QFileInfo(destination).isFile() ||
        QFileInfo(destination).isSymLink() || !QFileInfo(destination).isWritable()))
        return Error{"copy.source","原地图不可写、已移动或为链接，请另存为新文件。",destination};
    staged->wadOnly_ = original && mode==MapSaveMode::Copy;
    const auto output = prepareTextureExport(draft,staged->target_,wadName,true,mode==MapSaveMode::Current);
    if (!output) return output.error();
    staged->wadPath_ = output.value().path;
    staged->wadBytes_ = output.value().wad;
    staged->previousWad_ = output.value().previous;
    const auto& map = output.value().map;
    const auto bytes = map.originalBytes();
    if (mode!=MapSaveMode::Copy) {
        staged->savedSource_ = draft.current_;
        staged->savedSource_->document = map;
    }
    if (mode!=MapSaveMode::Copy || (!staged->previousWad_.isEmpty() &&
        QFileInfo(staged->target_).absoluteDir()==QFileInfo(draft.sourcePath()).absoluteDir()))
        staged->mergedMap_ = map;
    staged->draftHash_ = draft.document().sha256();
    staged->hash_ = map.sha256();
    staged->documentId_ = draft.documentId();
    staged->revision_ = draft.revision();
    if (mode==MapSaveMode::Current && staged->hash_==staged->sourceHash_) {
        staged->wadOnly_ = true;
        return staged;
    }
    if (staged->wadOnly_) {
        // Source MAPs remain read-only, even when the user selects the opened path.
        if (staged->previousWad_.isEmpty() || bytes!=draft.original().originalBytes())
            return Error{"copy.source","地图内容有改动或没有可合并的自定义包，请另存为新的 MAP。",destination};
        return staged;
    }
    const auto name = QFileInfo(staged->target_)
                          .dir()
                          .filePath(".gams-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".tmp");
    QFile file(name);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return Error{"copy.stage", file.errorString(), name};
    staged->temporary_ = name;
    if (file.write(bytes) != bytes.size() || !syncFile(file))
        return Error{"copy.write", "Could not write and flush the complete temporary MAP.", name};
    file.close();
    return staged;
}
Result<bool> PendingMapCopy::publish(MapDraft& draft, QString reviewedSourceFingerprint, bool backupSource) {
    if (published_ || (!wadOnly_ && temporary_.isEmpty()) || draft.documentId() != documentId_)
        return Error{"copy.session", "This prepared copy no longer belongs to the active draft.", target_};
    const bool current = mode_==MapSaveMode::Current;
    auto destination = destinationPath(target_, draft.sourcePath_, draft.openedCanonical_,wadOnly_ || current);
    if (!destination)
        return destination.error();
    if (destination.value() != target_)
        return Error{"copy.path", "Destination directory changed during review.", target_};
    if (current && (target_.compare(draft.openedCanonical_,Qt::CaseInsensitive)!=0 ||
                    sourceHash_!=draft.original().sha256()))
        return Error{"copy.conflict","当前地图已改变，未覆盖原文件。",target_};
    if (current)
        reviewedSourceFingerprint = sourceHash_;
    else if (reviewedSourceFingerprint.isEmpty())
        reviewedSourceFingerprint = draft.original().sha256();
#ifdef Q_OS_WIN
    // In-place saves require a second handle with DELETE access for the
    // verified backup rename. Neither handle shares writes.
    HANDLE raw = CreateFileW(reinterpret_cast<LPCWSTR>(draft.sourcePath_.utf16()), GENERIC_READ,
                             FILE_SHARE_READ | (current ? FILE_SHARE_DELETE : 0), nullptr, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE && !missing(GetLastError()))
        return Error{"copy.busy", "Source is busy or unreadable. Retry when the writer has finished.",
                     draft.sourcePath_};
    const std::unique_ptr<void, decltype(&CloseHandle)> sourceGuard(raw == INVALID_HANDLE_VALUE ? nullptr : raw,
                                                                    CloseHandle);
#endif
    auto observed = inspectDiskSource(draft.sourcePath_);
    if (!observed)
        return observed.error();
    if (observed.value().fingerprint != reviewedSourceFingerprint ||
        (wadOnly_ && observed.value().fingerprint!=hash_))
        return Error{"copy.conflict", "Source changed on disk. Review the current version before exporting.",
                     draft.sourcePath_};
    if (!current && !wadOnly_ && backupSource && QFileInfo::exists(draft.sourcePath_)) {
        const auto path = target_ + ".source.bak";
        auto existing = hashFile(path);
        if (!existing || existing.value() != reviewedSourceFingerprint) {
            QFile backup(QFileInfo(target_).dir().filePath(".gams-backup-" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
            if (!backup.open(QIODevice::WriteOnly | QIODevice::NewOnly))
                return Error{"copy.backup", backup.errorString(), path};
            const auto cleanup = qScopeGuard([&] { backup.remove(); });
            const auto& bytes = observed.value().bytes;
            if (backup.write(bytes) != bytes.size() || !syncFile(backup))
                return Error{"copy.backup", "Cannot save the original MAP backup.", path};
            backup.close();
            auto written = publishExclusive(backup.fileName(), path, reviewedSourceFingerprint);
            if (!written) return written.error();
        }
    }
    auto publishMap = [&]() -> Result<bool> {
        if (wadOnly_) return true;
        if (!current) return publishExclusive(temporary_,target_,hash_);
        auto saved = moveToBackup(target_,sourceHash_);
        if (!saved) return saved.error();
        mapBackup_ = saved.value();
        auto installed = publishExclusive(temporary_,target_,hash_);
        if (installed) return true;
        if (!publishExclusive(mapBackup_,target_,sourceHash_,true))
            return Error{"copy.restore","保存失败，无法自动还原。原地图位于 "+mapBackup_,mapBackup_};
        mapBackup_.clear();
        return Error{"copy.install","保存失败，已还原原地图。",target_};
    };
    if (!previousWad_.isEmpty()) {
        auto result = mergeWad(wadPath_,previousWad_,wadBytes_,wadBackup_,wadBackupHash_,publishMap);
        if (!result) return result.error();
    } else {
        QTemporaryFile images;
        auto written = writeTextureExport(images,wadPath_,wadBytes_);
        if (!written) return written.error();
        auto result = publishMap();
        if (!result) return result.error();
        images.setAutoRemove(false);
    }
#ifdef Q_OS_WIN
    temporary_.clear(); // The exclusive move consumed our private name.
#else
    if (QFile::remove(temporary_))
        temporary_.clear();
#endif
    published_ = true;
    return recordPublication(draft);
}
bool PendingMapCopy::recordPublication(MapDraft& draft) const {
    if (!published_ || draft.documentId()!=documentId_) return false;
    if (savedSource_) {
        // Baseline and stable field/owner IDs must describe the same revision.
        // Do not reopen the document: undo and any newer edits stay in memory.
        if (draft.original().sha256()!=sourceHash_) return false;
        draft.original_ = savedSource_->document;
        draft.originalIds_ = savedSource_->ids;
        draft.originalEntityIds_ = savedSource_->entityIds;
        draft.sourcePath_ = draft.openedCanonical_ = target_;
    }
    draft.savedHash_ = draftHash_;
    draft.savedRevision_ = revision_;
    // The saved WAD now contains the staged images. Drop those extra references
    // only on the exact revision we exported, never over a later edit.
    if (mergedMap_ && draftHash_!=hash_) {
        if (draft.revision()==revision_ && draft.document().sha256()==draftHash_) {
            draft.current_.document = *mergedMap_;
            draft.revisionReason_ = "edit_fields";
            ++draft.revision_;
        }
        if (draft.revision()==revision_+1 && draft.document().sha256()==hash_) {
            draft.savedHash_ = hash_;
            draft.savedRevision_ = draft.revision();
        }
    }
    draft.lastCopy_ = target_;
    return true;
}
} // namespace gams
