#pragma once
#include "draft.h"
#include <memory>

namespace gams {
// A missing source has a distinct, reviewable fingerprint. Other I/O errors propagate.
struct DiskSource {
    QString fingerprint;
    QByteArray bytes;
};
Result<DiskSource> inspectDiskSource(const QString& sourcePath);

struct PublishedBackup {
    QString source, path, hash;
};
// Refuse changed, linked or unreadable entries even if a caller has a receipt.
Result<bool> removeVerifiedBackup(const PublishedBackup& backup);

// Only the explicit Save command may update the opened MAP. FirstSave binds
// an untitled/imported draft to its newly created MAP. Copies stay independent.
enum class MapSaveMode { Copy, FirstSave, Current };

class PendingMapCopy {
  public:
    static Result<std::shared_ptr<PendingMapCopy>> prepare(const MapDraft& draft, quint64 reviewedRevision,
                                                           const QString& destination);
    static Result<std::shared_ptr<PendingMapCopy>> prepare(const MapDraft& draft, quint64 reviewedRevision,
                                                           const QString& destination, const QString& wadName,
                                                           MapSaveMode mode = MapSaveMode::Copy);
    ~PendingMapCopy();
    PendingMapCopy(const PendingMapCopy&) = delete;
    PendingMapCopy& operator=(const PendingMapCopy&) = delete;
    // Publishes the prepared revision even if further in-memory edits have occurred.
    // By default the on-disk source must still match the opening fingerprint.
    Result<bool> publish(MapDraft& draft, QString reviewedSourceFingerprint = {}, bool backupSource = false);

    // Transfer only a successful export's metadata from a background fork.
    bool recordPublication(MapDraft& draft) const;
    const QString& wadBackup() const { return wadBackup_; }
    const QString& mapBackup() const { return mapBackup_; }
    QList<PublishedBackup> publishedBackups() const;

  private:
    bool published_{};
    PendingMapCopy() = default;
    QString target_, temporary_, hash_, draftHash_, wadPath_;
    QByteArray wadBytes_, previousWad_;
    QString wadBackup_, wadBackupHash_;
    bool wadOnly_{};
    QUuid documentId_;
    quint64 revision_{};
    std::optional<MapDocument> mergedMap_;
    MapSaveMode mode_{MapSaveMode::Copy};
    QString sourceHash_, mapBackup_;
    std::optional<DraftSnapshot> savedSource_;
};
} // namespace gams
