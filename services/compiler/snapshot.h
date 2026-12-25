#pragma once
#include "core/assets/index.h"
#include "core/map_core/draft.h"
#include "core/project/project.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <optional>

namespace gams {
struct BuildMapRevision {
    QString sourcePath, documentId, baseHash;
    quint64 revision;
    MapDocument map;
    QString reason;
    QString unfilteredMapHash;
    QString preTerrainLayerMapHash;
    static BuildMapRevision capture(const MapDraft& draft);
    QJsonObject identity() const;
};
struct SeedResourceReferences {
    QJsonObject mapFile;
    QStringList gamePaths;
};
struct BuildSnapshot {
    QJsonObject identity;
    QJsonArray files;
    QString id;
    // Input-only v1 snapshots have no runtime resource inventory.
    std::optional<QJsonArray> resources;
    QJsonObject record() const;
    Result<SeedResourceReferences> seedReferences(const QDir& workspace) const;
    QJsonArray legacyInputs() const;
    QList<assets::PackageResource> archivedResources(const QDir& workspace) const;
};
bool validBuildFileName(const QString& name);
// Keep the parsed source only through preflight. It is never part of the saved manifest.
struct CapturedInputs {
    BuildSnapshot snapshot;
    MapDocument map;
};
// Each build owns a complete private snapshot. The compiler only sees derived working copies.
Result<CapturedInputs> freezeInputs(const Project&, const std::optional<BuildMapRevision>&,
                                   const QDir& workspace, const FgdCatalog& fgd, QList<Error>& problems,
                                   const QString& hullFile = {}, const SeedResourceReferences* seedInputs = nullptr,
                                   const QString& pendingModelDirectory = {}, const QString& compilerWad = {},
                                   const std::optional<QStringList>& diskWadCandidates = {},
                                   const QMap<QString, QString>& skyDirectories = {});
Result<BuildSnapshot> verifySnapshot(const QDir& workspace, const QString& expectedId,
                                     QByteArray* verifiedMapPreview = nullptr);
Result<CapturedInputs> reuseSnapshot(const Project&, const QString& previousBuild, const QDir& workspace,
                                    const QString& expectedId, const FgdCatalog& fgd, QList<Error>& problems,
                                    const SeedResourceReferences* seedInputs = nullptr, const QString& pendingModelDirectory = {});
Result<bool> materializeSnapshot(const BuildSnapshot&, const QDir& workspace);
} // namespace gams
