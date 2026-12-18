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

class PendingMapCopy {
  public:
    static Result<std::shared_ptr<PendingMapCopy>> prepare(const MapDraft& draft, quint64 reviewedRevision,
                                                           const QString& destination);
    ~PendingMapCopy();
    PendingMapCopy(const PendingMapCopy&) = delete;
    PendingMapCopy& operator=(const PendingMapCopy&) = delete;
    // Publishes the prepared revision even if further in-memory edits have occurred.
    // By default the on-disk source must still match the opening fingerprint.
    Result<bool> publish(MapDraft& draft, QString reviewedSourceFingerprint = {}, bool backupSource = false);

    // Transfer only a successful export's metadata from a background fork.
    bool recordPublication(MapDraft& draft) const;

  private:
    bool published_{};
    PendingMapCopy() = default;
    QString target_, temporary_, hash_;
    QUuid documentId_;
    quint64 revision_{};
};
} // namespace gams
