#include "map_memory.h"
#ifdef Q_OS_WIN
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDebug>
#include <QTimer>
#include <QThreadPool>
#include <atomic>
#include <QPointer>
#include <qt_windows.h>
#endif

namespace gams::mapMemory {
QImage renderPixels(const QImage& indexed) {
#ifdef Q_OS_WIN
    // WADs keep tens of MiB of differently sized pixels live across many
    // small Qt allocations. Release these pages independently of the CRT heap.
    const auto bytes = qint64(indexed.width()) * indexed.height() * 4;
    if (indexed.format() == QImage::Format_Indexed8 && indexed.colorCount() == 256 &&
        bytes >= 32 * 1024 && bytes <= 256 * 1024 * 1024) {
        auto* pages = static_cast<uchar*>(VirtualAlloc(nullptr,SIZE_T(bytes),
            MEM_RESERVE | MEM_COMMIT,PAGE_READWRITE));
        if (pages) {
            QImage image(pages,indexed.width(),indexed.height(),indexed.width()*4,QImage::Format_ARGB32,
                [](void* p) { VirtualFree(p,0,MEM_RELEASE); },pages);
            if (!image.isNull()) {
                const auto table = indexed.colorTable();
                const auto* colors = table.constData();
                auto* dst = reinterpret_cast<QRgb*>(pages);
                for (int y = 0; y < indexed.height(); ++y) {
                    const auto* src = indexed.constScanLine(y);
                    for (int x = 0; x < indexed.width(); ++x) *dst++ = colors[src[x]];
                }
                return image;
            }
            VirtualFree(pages,0,MEM_RELEASE);
        }
    }
#endif
    return indexed.convertToFormat(QImage::Format_ARGB32);
}

#ifdef Q_OS_WIN
// The timer and navigation timestamp are used only on the GUI thread.
static QPointer<QTimer> timer;
static QElapsedTimer lastMotion;
static void reclaim() {
    const bool trace = qEnvironmentVariableIsSet("GAMS_VIEW_TRACE");
    QElapsedTimer elapsed;
    if (trace) elapsed.start();
    const auto heap = GetProcessHeap();
    HEAP_SUMMARY summary{sizeof(HEAP_SUMMARY)};
    if (!HeapSummary(heap,0,&summary) || !worthReclaiming(summary.cbCommitted,summary.cbAllocated))
        return;
    HEAP_OPTIMIZE_RESOURCES_INFORMATION request{HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION,0};
    const auto ok = HeapSetInformation(heap,HeapOptimizeResources,&request,sizeof(request));
    if (trace)
        qInfo("map heap ok=%d idle_us=%lld worker=1",int(ok),static_cast<long long>(elapsed.nsecsElapsed()/1000));
}
#endif

void navigation() {
#ifdef Q_OS_WIN
    if (timer && timer->isActive()) lastMotion.start();
#endif
}

void documentReleased(qsizetype brushes, Release reason) {
#ifdef Q_OS_WIN
    if (brushes < 512 || !qApp || QCoreApplication::closingDown()) return;
    // A replacement may immediately be followed by another one. Keep just
    // one request, with no editor or document reference across destruction.
    if (!timer) {
        timer = new QTimer(qApp);
        timer->setSingleShot(true);
        QObject::connect(timer,&QTimer::timeout,qApp,[] {
            static std::atomic_flag busy{};
            if (lastMotion.isValid() && lastMotion.elapsed() < 500) {
                timer->start(500);
                return;
            }
            if (busy.test_and_set()) {
                timer->start(100);
                return;
            }
            QThreadPool::globalInstance()->start([] {
                reclaim();
                busy.clear();
            },-1);
        });
    }
    if (reason == Release::Close) lastMotion.invalidate();
    timer->start(reclaimDelay(reason,timer->remainingTime()));
#else
    Q_UNUSED(brushes);
    Q_UNUSED(reason);
#endif
}
} // namespace gams::mapMemory
