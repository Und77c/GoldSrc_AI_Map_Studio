#include "ui_language.h"
#include "map_import.h"
#include "game_resources.h"
#include "user_preferences.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QProcess>
#include <QProgressDialog>
#include <QRegularExpression>
#include <QTimer>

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

void rememberOpenedMapDirectory(const QString& sourcePath) {
    userPreferences::store().setValue(lastMapDirectoryKey, QFileInfo(sourcePath).absolutePath());
}

QString mapOpenFilters() {
    return uiText("所有支持的地图 (*.jmf *.rmf *.map *.ent *.vmf);;J.A.C.K. 工程 (*.jmf);;Half-Life RMF (*.rmf);;"
           "Half-Life MAP (*.map);;Half-Life ENT (*.ent);;Half-Life VMF (*.vmf);;"
           "Quake II MAP (*.map);;Quake III MAP (*.map);;Quake MAP (*.map)");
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

Result<OpenedMap> readEditorMap(const QString& path, const QString& filter) {
    const QFileInfo original(path);
    const auto ext = original.suffix().toLower();
    auto fail = [&](QString message) { return Error{"map.import", std::move(message), path}; };
    if (ext == "map" || (ext != "jmf" && ext != "rmf" && ext != "ent" && ext != "vmf")) {
        auto native = MapDocument::read(path);
        if (!native)
            return native.error();
        const bool forced = filter.startsWith("Quake II ") || filter.startsWith("Quake III ");
        if (!forced &&
            (native.value().region() == MapRegion::Known || !hasQuakeGeometry(native.value().originalBytes())))
            return OpenedMap{native.value(), path, {}};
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
