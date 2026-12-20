#pragma once
#include "core/project/result.h"
#include "brush_scene.h"
#include <QThread>
#include <QThreadPool>
#include <QtConcurrentMap>
#include <array>

namespace gams {
// One table per worker. Keys borrow bytes only for the duration of a
// document slice. Mesh faces own the decoded, case-preserving names.
using SurfaceNames = QHash<QByteArrayView,QString>;
// The joined revision already has a validated, ordered world mesh.
BrushScene buildWithWorld(const MapDraft&, QList<SceneBrush> world);
bool meshSolid(const MapDocument&, const MapBrush&, SceneBrush&, const QString& classname, SurfaceNames*,
               const SceneBrush* unchangedMaterials = nullptr);

// Keep the draft read-only until every slice has passed validation. Join in
// MAP order, so the first error is independent of thread scheduling.
template<class Work>
Result<bool> prepareBrushBatch(qsizetype count, Work work) {
    if (count < 512 || QThreadPool::globalInstance()->contains(QThread::currentThread()))
        return work(0, count, 0);
    std::array<Error,8> errors;
    constexpr std::array<int,8> slices{0,1,2,3,4,5,6,7};
    QtConcurrent::blockingMap(slices.begin(), slices.end(), [&](int slice) {
        auto result = work(count*slice/8, count*(slice+1)/8, slice);
        if (!result) errors[slice] = result.error();
    });
    for (const auto& error : errors)
        if (!error.code.isEmpty()) return error;
    return true;
}
} // namespace gams
