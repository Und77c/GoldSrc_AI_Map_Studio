#pragma once
#include <QByteArray>
#include <QString>
#include <atomic>

namespace gams::tutorials {
struct InstalledPackage {
    QString manifest;
    QString error;
};
// Publish a verified directory only after all entries have been written successfully.
InstalledPackage installPackage(const QString& zipPath, const QString& root, const QByteArray& expectedSha256,
                                const std::atomic_bool& cancelled);
} // namespace gams::tutorials
