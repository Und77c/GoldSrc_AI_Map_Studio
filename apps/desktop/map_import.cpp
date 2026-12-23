#include "ui_language.h"
#include "map_import.h"
#include "map_workspace.h"
#include "entity_browser.h"
#include "game_resources.h"
#include "user_preferences.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QTimer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFutureWatcher>
#include <QScopeGuard>
#include <QThreadPool>
#include <QtConcurrentRun>

namespace gams {
static constexpr auto lastMapDirectoryKey = "editor/files/lastMapOpenDirectory";

QStringList pickMapFiles(QWidget* parent, const QString& projectRoot, QString& filter) {
    const auto dir = gamePath(userPreferences::store().value("editor/game/resources").toMap(), "mapDir");
    return QFileDialog::getOpenFileNames(parent, uiText("打开地图"),
        mapOpenDirectory(QFileInfo(dir).isDir() ? dir : projectRoot), mapOpenFilters(), &filter);
}

QString mapOpenDirectory(const QString& fallback) {
    const auto saved = userPreferences::store().value(lastMapDirectoryKey).toString();
    return !saved.isEmpty() && QFileInfo(saved).isDir() ? saved : fallback;
}

namespace {
constexpr auto recentKey = "editor/files/recentMaps";
constexpr int recentLimit = 10;
bool forcedMapImport(const QString& filter) {
    return filter.startsWith("Quake II ") || filter.startsWith("Quake III ");
}
void saveRecentMaps(const QList<RecentMap>& entries) {
    QVariantList records;
    for (const auto& entry : entries)
        records.append(QVariantMap{{"path",entry.path},{"filter",entry.filter}});
    userPreferences::store().setValue(recentKey,records);
}
}

QList<RecentMap> recentMaps() {
    QList<RecentMap> result;
    const auto records = userPreferences::store().value(recentKey).toList();
    for (const auto& record : records) {
        const auto data = record.toMap();
        const auto path = data.value("path").toString();
        // Avoid probing removable or disconnected drives during startup.
        if (path.isEmpty() || !QDir::isAbsolutePath(path)) continue;
        result.append({path,data.value("filter").toString()});
        if (result.size()==recentLimit) break;
    }
    return result;
}

static void removePath(QList<RecentMap>& entries, const QString& path) {
    entries.removeIf([&](const RecentMap& entry) {
#ifdef Q_OS_WIN
        return entry.path.compare(path,Qt::CaseInsensitive)==0;
#else
        return entry.path==path;
#endif
    });
}

void rememberRecentMap(const QString& sourcePath, const QString& filter) {
    if (sourcePath.isEmpty()) return;
    const auto path = QDir::cleanPath(QFileInfo(sourcePath).absoluteFilePath());
    auto entries = recentMaps();
    removePath(entries,path);
    // Only explicit Quake dialects change how an ambiguous .map is opened.
    entries.prepend({path,forcedMapImport(filter) ? filter : QString{}});
    if (entries.size()>recentLimit) entries.removeLast();
    saveRecentMaps(entries);
}

void forgetRecentMap(const QString& sourcePath) {
    auto entries = recentMaps();
    removePath(entries,sourcePath);
    saveRecentMaps(entries);
}

void rememberOpenedMap(const QString& sourcePath, const QString& filter) {
    userPreferences::store().setValue(lastMapDirectoryKey, QFileInfo(sourcePath).absolutePath());
    rememberRecentMap(sourcePath,filter);
}

QString mapOpenFilters() {
    return uiText("所有支持的地图 (*.jmf *.rmf *.map *.bsp *.ent *.vmf);;J.A.C.K. 工程 (*.jmf);;Half-Life RMF (*.rmf);;"
           "Half-Life MAP (*.map);;GoldSrc BSP v30 (*.bsp);;Half-Life ENT (*.ent);;Half-Life VMF (*.vmf);;"
           "Quake II MAP (*.map);;Quake III MAP (*.map);;Quake MAP (*.map)");
}

bool openBspIfSelected(QWidget* parent, const QString& path) {
    if (QFileInfo(path).suffix().compare("bsp", Qt::CaseInsensitive)) return false;
    auto open = [&]() -> Result<bool> {
        if (auto* workspace = dynamic_cast<MapWorkspace*>(parent->window())) {
            const auto page = workspace->openBsp(path);
            if (!page) return page.error();
        } else {
            const auto dialog = EntityBrowser::openBsp(parent->window(), path);
            if (!dialog) return dialog.error();
        }
        return true;
    };
    const auto opened = open();
    if (opened)
        rememberOpenedMap(path);
    else
        QMessageBox::warning(parent, uiText("无法打开地图"), QFileInfo(path).fileName() + "\n" + opened.error().message);
    return true;
}

static bool hasQuakeGeometry(const QByteArray& bytes) {
    static const QRegularExpression primitive(R"(\b(?:patchDef[23]|brushDef[23]?)\s*\{)");
    static const QRegularExpression flags(
        R"((?:^|\n)[ \t]*\([^\r\n]*\)[ \t]*[^()\s]+[ \t]+(?:[-+\d.eE]+[ \t]+){7}[-+\d.eE]+[ \t]*(?://[^\r\n]*)?(?:\r?$))",
        QRegularExpression::MultilineOption);
    static const QRegularExpression valveFlags(
        R"(\][ \t]+(?:[-+\d.eE]+[ \t]+){5}[-+\d.eE]+[ \t]*(?://[^\r\n]*)?(?:\r?$))",
        QRegularExpression::MultilineOption);
    const auto text = QString::fromLatin1(bytes);
    return primitive.match(text).hasMatch() || flags.match(text).hasMatch() ||
           valveFlags.match(text).hasMatch();
}

// A missing value means the file needs the existing external import path.
// No window, live draft or renderer is accessed by the preparation thread.
static std::optional<Result<OpenedMap>> readNative(const QString& path, bool forced, PreparedMapScene* out) {
    QElapsedTimer clock;
    clock.start();
    auto native = MapDocument::read(path);
    if (!native) return Result<OpenedMap>(native.error());
    if (forced || (native.value().region() != MapRegion::Known &&
                   hasQuakeGeometry(native.value().originalBytes()))) return std::nullopt;
    if (out) {
        const auto parsed = clock.nsecsElapsed()/1000;
        // A fresh draft assigns entity IDs in the same order as the published draft.
        const MapDraft snapshot(native.value());
        out->scene = BrushScene::build(snapshot,nullptr,&out->cache);
        out->built = true;
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("worker parse_us=%lld mesh_us=%lld",parsed,clock.nsecsElapsed()/1000-parsed);
    }
    return Result<OpenedMap>(OpenedMap{native.value(),path,{}});
}

Result<OpenedMap> readEditorMap(const QString& path, const QString& filter, PreparedMapScene* prepared) {
    const QFileInfo original(path);
    const auto ext = original.suffix().toLower();
    auto fail = [&](QString message) { return Error{"map.import", std::move(message), path}; };
    if (ext == "bsp")
        return fail(uiText("BSP 仅供浏览和复制实体，请从“打开地图”进入。"));
    if (ext == "map" || (ext != "jmf" && ext != "rmf" && ext != "ent" && ext != "vmf")) {
        const bool forced = forcedMapImport(filter);
        if (prepared && !forced && original.size() >= 1024 * 1024) {
            // Keep the synchronous open contract for project and tab callers. Let
            // Windows paint and deliver timers, but queue user edits until commit.
            // A dedicated coordinator leaves the global pool free for mesh slices.
            QThreadPool coordinator;
            coordinator.setMaxThreadCount(1);
            QEventLoop loop;
            QFutureWatcher<std::optional<Result<OpenedMap>>> watcher;
            QObject::connect(&watcher,&QFutureWatcherBase::finished,&loop,&QEventLoop::quit);
            QApplication::setOverrideCursor(Qt::BusyCursor);
            const auto cursor = qScopeGuard([] { QApplication::restoreOverrideCursor(); });
            watcher.setFuture(QtConcurrent::run(&coordinator,[path,prepared] {
                return readNative(path,false,prepared);
            }));
            if (!watcher.isFinished()) loop.exec(QEventLoop::ExcludeUserInputEvents);
            auto result = watcher.future().result();
            if (result) return *result;
        } else if (auto result = readNative(path,forced,nullptr)) {
            return *result;
        }
    }
    auto dir = std::make_shared<QTemporaryDir>();
    if (!dir->isValid())
        return fail(dir->errorString());
    const QString output = dir->filePath(original.completeBaseName() + ".map");
    if (ext == "ent") {
        auto source = readMapBytes(path);
        if (!source)
            return source.error();
        auto bytes = source.value();
        while (bytes.endsWith('\0'))
            bytes.chop(1);
        QFile file(output);
        if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
            !file.flush())
            return fail(file.errorString());
    } else {
        QProcess importer;
        auto program = QDir(QCoreApplication::applicationDirPath()).filePath("map-import/Gams.MapImport");
#ifdef Q_OS_WIN
        program += ".exe";
#endif
        importer.start(program, {original.absoluteFilePath(), output});
        if (!importer.waitForStarted())
            return fail(uiText("无法启动地图导入程序：") + importer.errorString());
        if (!importer.waitForFinished(250) && importer.state() != QProcess::NotRunning) {
            QProgressDialog progress(uiText("正在导入 ") + original.fileName(), uiText("取消"), 0, 0,
                                     QApplication::activeWindow());
            progress.setWindowTitle(uiText("打开地图"));
            progress.setWindowModality(Qt::ApplicationModal);
            progress.setMinimumDuration(0);
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&importer, &QProcess::finished, &progress, &QDialog::accept);
            QObject::connect(&timeout, &QTimer::timeout, &progress, &QDialog::reject);
            QObject::connect(&progress, &QProgressDialog::canceled, &progress, &QDialog::reject);
            timeout.start(60000);
            progress.exec();
            if (importer.state() != QProcess::NotRunning) {
                importer.kill();
                importer.waitForFinished();
                return timeout.isActive() ? Error{"map.cancel", {}, path} : fail(uiText("地图导入超时。"));
            }
        }
        if (importer.exitStatus() != QProcess::NormalExit || importer.exitCode() != 0) {
            const auto reason = QString::fromUtf8(importer.readAllStandardError()).trimmed();
            return fail(reason.isEmpty() ? uiText("地图导入程序异常退出。") : reason);
        }
    }
    auto doc = MapDocument::read(output);
    if (!doc)
        return doc.error();
    if (doc.value().entities().isEmpty() || doc.value().region() != MapRegion::Known)
        return fail(uiText("导入结果包含无法识别的实体或几何结构。"));
    return OpenedMap{doc.value(), output, dir};
}
} // namespace gams
