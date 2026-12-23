#pragma once
#include "document.h"
#include <QHash>
#include <QUuid>
#include <QVector3D>
#include <optional>

namespace gams {
class MapDraft;
struct SurfaceEdit;
// Ordered texture-only batches on known documents. Other edits need the
// general writer, including its duplicate detection and diagnostics.
std::optional<MapDocument> renameMapTextures(const MapDraft& draft, const QList<SurfaceEdit>& edits);
// Entries are independently parsed one-brush fragments keyed by the opening
// brace offset in the final byte stream. Nonmatching fragments are ignored.
Result<MapDocument> parseMapWithBrushes(QByteArray bytes, const QHash<qsizetype,MapDocument>& fragments);
// Reuse byte-identical brushes at their new offsets after a local shape edit.
Result<MapDocument> reparseMapBrushes(const MapDocument& source, QByteArray bytes, const MapReplacements& changes);
// Reuse verified geometry when a single point entity's fields change.
Result<MapDocument> reparseMapPoint(const MapDocument& source, int row, QByteArray bytes);
// Insert a newline-delimited brush block before the owner's closing brace.
// MapDraft checks the resulting brush count before publishing the snapshot.
Result<MapDocument> appendMapBrushes(const MapDocument& source, int row, const QByteArray& block);
// Translate a slice of a known Valve 220 world. A nonempty mask selects
// brushes by absolute index. Copy mode also remaps group comments.
Result<MapDocument> translateMapBlock(const MapDocument& source, qsizetype begin, qsizetype end,
                                      QVector3D delta, bool lock, bool append,
                                      QByteArrayView mask, const QHash<QUuid,QUuid>& groups);
// Positive axis-aligned scale about a shared pivot, then translation.
// The optional mask uses the same absolute brush indices as translateMapBlock.
Result<MapDocument> scaleMapBlock(const MapDocument& source, qsizetype begin, qsizetype end,
                                  QVector3D scale, QVector3D pivot, QVector3D delta, bool lock,
                                  QByteArrayView mask = {});
// Join individually validated, field-free brush blocks into the first entity.
// Each block is wrapped in a single pair of braces. Keep the original fields
// and reparse following entities at their new byte offsets. Changes to the
// following entities still refer to the original source offsets.
Result<MapDocument> joinMapBrushes(const MapDocument& source, QList<MapDocument> blocks, bool append,
                                   const MapReplacements& following = {});
} // namespace gams
