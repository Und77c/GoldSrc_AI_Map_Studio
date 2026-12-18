#include "map_copy.h"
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
Result<QString> destinationPath(const QString& path, const QString& source, const QString& originalCanonical) {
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
    if (target.compare(resolvedName(source), Qt::CaseInsensitive) == 0 ||
        target.compare(originalCanonical, Qt::CaseInsensitive) == 0)
        return Error{"copy.source", "The source MAP is reserved. Choose another filename.", path};
    if (gameTree(parent))
        return Error{"copy.game", "Choose a destination outside the game installation.", path};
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
Result<bool> publishExclusive(const QString& temp, const QString& target, const QString& hash) {
#ifdef Q_OS_WIN
    // Verify and rename the same file object. Keep other writers out through publication.
    HANDLE raw = CreateFileW(reinterpret_cast<LPCWSTR>(temp.utf16()), GENERIC_READ | DELETE, FILE_SHARE_READ,
                             nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (raw == INVALID_HANDLE_VALUE)
        return Error{"copy.verify", "Could not lock the temporary MAP for verification.", temp};
    const std::unique_ptr<void, decltype(&CloseHandle)> handle(raw, CloseHandle);
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(raw, &info) ||
        (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        info.nFileSizeHigh || info.nFileSizeLow > maxMapBytes)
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
    if (BCryptFinishHash(sha,reinterpret_cast<PUCHAR>(digest.data()),32,0)<0 ||
        QString::fromLatin1(digest.toHex()) != hash)
        return Error{"copy.verify", "Temporary MAP failed SHA256 verification.", temp};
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
    if (!verified || verified.value() != hash)
        return Error{"copy.verify", "Temporary MAP failed SHA256 verification.", temp};
    // Both names are in the same directory. link() atomically fails if the target exists.
    std::error_code error;
    std::filesystem::create_hard_link(QFileInfo(temp).filesystemFilePath(),
                                      QFileInfo(target).filesystemFilePath(), error);
    if (!error)
        return true;
#endif
    return Error{"copy.publish", QString::fromLocal8Bit(error.message().c_str()), target};
}
} // namespace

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
    if (draft.sourcePath_.isEmpty() || reviewedRevision != draft.revision())
        return Error{"copy.revision", "Reopen the review for the current source and revision.", destination};
    auto target = destinationPath(destination, draft.sourcePath_, draft.openedCanonical_);
    if (!target)
        return target.error();
    auto staged = std::shared_ptr<PendingMapCopy>(new PendingMapCopy);
    staged->target_ = target.value();
    staged->hash_ = draft.document().sha256();
    staged->documentId_ = draft.documentId();
    staged->revision_ = draft.revision();
    const auto name = QFileInfo(staged->target_)
                          .dir()
                          .filePath(".gams-" + QUuid::createUuid().toString(QUuid::WithoutBraces) + ".tmp");
    QFile file(name);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return Error{"copy.stage", file.errorString(), name};
    staged->temporary_ = name;
    const auto bytes = draft.document().originalBytes();
    if (file.write(bytes) != bytes.size() || !syncFile(file))
        return Error{"copy.write", "Could not write and flush the complete temporary MAP.", name};
    file.close();
    return staged;
}
Result<bool> PendingMapCopy::publish(MapDraft& draft, QString reviewedSourceFingerprint, bool backupSource) {
    if (temporary_.isEmpty() || draft.documentId() != documentId_)
        return Error{"copy.session", "This prepared copy no longer belongs to the active draft.", target_};
    auto destination = destinationPath(target_, draft.sourcePath_, draft.openedCanonical_);
    if (!destination)
        return destination.error();
    if (destination.value() != target_)
        return Error{"copy.path", "Destination directory changed during review.", target_};
    if (reviewedSourceFingerprint.isEmpty())
        reviewedSourceFingerprint = draft.original().sha256();
#ifdef Q_OS_WIN
    // Keep an existing source fixed from the final fingerprint check through the rename.
    HANDLE raw = CreateFileW(reinterpret_cast<LPCWSTR>(draft.sourcePath_.utf16()), GENERIC_READ,
                             FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (raw == INVALID_HANDLE_VALUE && !missing(GetLastError()))
        return Error{"copy.busy", "Source is busy or unreadable. Retry when the writer has finished.",
                     draft.sourcePath_};
    const std::unique_ptr<void, decltype(&CloseHandle)> sourceGuard(raw == INVALID_HANDLE_VALUE ? nullptr : raw,
                                                                    CloseHandle);
#endif
    auto observed = inspectDiskSource(draft.sourcePath_);
    if (!observed)
        return observed.error();
    if (observed.value().fingerprint != reviewedSourceFingerprint)
        return Error{"copy.conflict", "Source changed on disk. Review the current version before exporting.",
                     draft.sourcePath_};
    if (backupSource && QFileInfo::exists(draft.sourcePath_)) {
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
    auto result = publishExclusive(temporary_, target_, hash_);
    if (!result)
        return result.error();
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
    draft.savedHash_ = hash_;
    draft.savedRevision_ = revision_;
    draft.lastCopy_ = target_;
    return true;
}
} // namespace gams
