#pragma once
#include "document.h"
#include <QHash>
#include <QUuid>
#include <QVector3D>

namespace gams {
// Insert a newline-delimited brush block before the owner's closing brace.
// MapDraft checks the resulting brush count before publishing the snapshot.
Result<MapDocument> appendMapBrushes(const MapDocument& source, int row, const QByteArray& block);
// Translate a slice of a known Valve 220 world. A nonempty mask selects
// brushes by absolute index. Copy mode also remaps group comments.
Result<MapDocument> translateMapBlock(const MapDocument& source, qsizetype begin, qsizetype end,
                                      QVector3D delta, bool lock, bool append,
                                      QByteArrayView mask, const QHash<QUuid,QUuid>& groups);
// Positive axis-aligned scale about a shared pivot, then translation.
// Geometry and projection fields are recorded as their decimals are emitted.
Result<MapDocument> scaleMapBlock(const MapDocument& source, qsizetype begin, qsizetype end,
                                  QVector3D scale, QVector3D pivot, QVector3D delta, bool lock);
// Join individually validated, field-free brush blocks into the first entity.
// Each block is wrapped in a single pair of braces. Keep the original fields
// and reparse following entities at their new byte offsets.
Result<MapDocument> joinMapBrushes(const MapDocument& source, QList<MapDocument> blocks, bool append);
} // namespace gams
