#pragma once
#include "adapter.h"
#include "map_diagnostics.h"
#include "snapshot.h"
#include "core/project/project.h"
#include <QJsonArray>
#include <QSet>
namespace gams {
struct StageFileCopy {
    QString source, destination;
    bool enabled = true;
};
QString fileCopyError(const QList<StageFileCopy>& commands);
struct Map2CurveOptions {
    QString templateFile;
    int radius = 128, segments = 8;
    double angle = 90.;
    bool turnRight = false;
    static constexpr double minAngle = .01, maxAngle = 360.;
    // Each convex brush sector must span less than half a turn.
    static int minimumSegments(double degrees) { return degrees >= 360. ? 3 : degrees >= 180. ? 2 : 1; }
    bool valid() const {
        return !templateFile.trimmed().isEmpty() && radius >= 1 && radius <= 32768 &&
               angle >= minAngle && angle <= maxAngle && segments >= minimumSegments(angle) && segments <= 128;
    }
    QJsonObject json() const { return {{"template", templateFile}, {"radius", radius}, {"segments", segments}, {"angle", angle}, {"turn_right", turnRight}}; }
};
struct BuildRequest {
    Project project;
    QString toolDirectory, seedDirectory;
    Options options;
    std::optional<Stage> single;
    bool release = false;
    int timeoutMs = 600000;
    std::optional<BuildMapRevision> draft;
    QString snapshotBuild;
    QMap<Stage, StageBackend> stageBackends;
    bool includeVis = true, includeRad = true;
    QString editorProfile;
    bool includeCsg = true, includeBsp = true, lightFirst = false;
    QMap<Stage, QString> programs, expectedOutputs, stageArguments;
    QMap<Stage, QList<StageFileCopy>> fileCopies;
    bool embedTextures = false;
    bool repairCarvedSurfaces = false;
    bool packageForPlaytest = false;
    FgdCatalog fgd;
    QSet<Stage> requireUpdatedOutputs;
    // A one-click historical rerun pins both the selected inputs and the recorded commands.
    QString expectedSnapshotId;
    QJsonArray expectedStages;
    std::optional<Map2CurveOptions> map2Curve;
    double smallBrushVolume = defaultSmallBrushVolume;
    // Only disk builds from the workbench resolve missing WADs from the current profile.
    std::optional<QStringList> diskWadCandidates;
    // Local choices for this MAP only. Resolve against the actual frozen worldspawn.
    QMap<QString, QString> skyDirectories;
    bool packageCustomSky = false; // Replay package creation without reusing a local directory.
};
struct BuildResult {
    QString directory, status;
    Report report;
    QJsonObject packageFiles;
    QString customSky;
};
bool validStageOutputPath(const QString& path);
using LogSink = std::function<void(const QString&)>;
// One adapter per job. cancel() is safe from the UI thread.
BuildResult build(const BuildRequest&, CompilerAdapter&, const LogSink& sink = {}, const LogSink& logOpened = {});
} // namespace gams
