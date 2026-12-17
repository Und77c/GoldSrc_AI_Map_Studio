#pragma once

#include <QtGlobal>
#include <QImage>

namespace gams::mapMemory {
// Keep small edits and minor variations in the system heap off this path.
constexpr bool worthReclaiming(quint64 committed, quint64 allocated) {
    return committed > allocated && committed - allocated >= 64ull * 1024 * 1024;
}
// Expand only complete WAD palettes. The image owns its pixels until its last copy dies.
QImage renderPixels(const QImage& indexed);
enum class Release { Replace, Close };
constexpr int reclaimDelay(Release reason, int pendingMs) {
    if (reason == Release::Close) return 45;
    return pendingMs >= 0 && pendingMs <= 45 ? pendingMs : 1200;
}
void documentReleased(qsizetype brushes, Release reason);
void navigation();
} // namespace gams::mapMemory
