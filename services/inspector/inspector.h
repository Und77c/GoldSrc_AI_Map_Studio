#pragma once
#include "core/assets/index.h"
#include "core/map_core/draft.h"
#include <QJsonArray>
#include <functional>

namespace gams::inspector {
struct Inputs {
    FgdCatalog catalog;
    std::optional<assets::Index> assets;

    static Inputs capture(const FgdCatalog* catalog, const std::function<std::optional<assets::Index>()>& evidence) {
        return {catalog ? *catalog : FgdCatalog{}, evidence ? evidence() : std::nullopt};
    }
};
struct Evidence {
    QString documentId, revision, inputHash, schemaHash, assetState, assetSnapshotHash, assetFingerprint;
    QJsonArray findings, references, resources;
    QHash<int, QJsonArray> constraints;
    QJsonObject json() const;
};
// Pure, bounded, read-only analysis. Uses a supplied asset snapshot; never scans disk.
// A candidate must retain the base's entity/field structure (P5 SetValue only).
Result<Evidence> inspect(const MapDraft& base, const QList<int>& selection, const Inputs& inputs = {},
                         const MapDocument* candidate = nullptr);
bool assetField(const QString& classname, const QString& key, const FgdCatalog& catalog);
QString normalizedName(QString name);
bool safeName(QString name);
QJsonArray introducedErrors(const Evidence& before, const Evidence& after);
int warnings(const Evidence& evidence);
} // namespace gams::inspector
