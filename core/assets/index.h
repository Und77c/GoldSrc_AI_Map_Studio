#pragma once
#include "core/fgd/catalog.h"
#include "core/map_core/document.h"
#include "core/project/project.h"
#include <QJsonObject>
#include <optional>
namespace gams::assets {
struct File {
    QString path, logical, type, hash, issue;
    qint64 bytes{};
    bool metadataOnly() const { return hash.isEmpty() && issue.isEmpty(); }
};
struct Candidate {
    int file = -1, member = -1;
    QString hash, problem;
};
struct Reference {
    QString stage, type, name, status;
    QStringList sites;
    QList<Candidate> candidates;
};
struct Index {
    QStringList roots, warnings;
    QString mapPath, bspPath, mapHash, bspHash, buildId;
    QList<File> files;
    QList<Reference> references;
    int uses{}, selectedFiles{}, uniqueContents{}, unresolved{};
    qint64 selectedBytes{}, contentBytes{};
    int deferredFiles{};
    bool inventoryOnly{};
    QJsonObject json() const;
};
Result<Index> scan(const Project& project, const std::optional<MapDocument>& draft = {}, QString buildId = {},
                   const FgdCatalog& fgd = {});
// Check an individual file in its intended role (a texture-only MDL can still be browsed).
Result<bool> validatePlacement(const QString& path, QStringList* companions = nullptr);
struct PackageResource {
    QString source, gamePath, sha256;
    bool modelCompanion = false;
};
QString mapSkyName(const MapDocument&);
Result<QStringList> mapSkyFiles(const MapDocument&, const QStringList& roots, const QString& faceDirectory = {});
QList<Error> checkEntityResources(const MapDocument&, const QStringList& roots, const FgdCatalog&,
                                  QList<PackageResource>* package = nullptr, const QStringList& priorReferences = {},
                                  const QString& pendingModelDirectory = {}, const QString& skyDirectory = {});
} // namespace gams::assets
