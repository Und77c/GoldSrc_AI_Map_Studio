#include "backup_retention.h"
#include "core/map_core/map_copy.h"
#include "ui_language.h"
#include "user_preferences.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QRegularExpression>

namespace gams {
namespace {
QString stamp(const QFileInfo& file) {
    return QString::number(file.size()) + ":" + QString::number(file.birthTime().toMSecsSinceEpoch()) +
           ":" + QString::number(file.lastModified().toMSecsSinceEpoch());
}

bool retain(const PublishedBackup& fresh) {
    const auto id = QCryptographicHash::hash(QDir::cleanPath(fresh.source).toCaseFolded().toUtf8(),
                                              QCryptographicHash::Sha256).toHex();
    QLockFile lock(QDir::temp().filePath("gams-backups-"+id+".lock"));
    if (!lock.tryLock()) return false;
    auto prefs = userPreferences::store();
    prefs.sync();
    if (prefs.status()!=QSettings::NoError) return false;
    const auto key = "editor/backup/history/"+id;
    const bool wad = fresh.source.endsWith(".wad",Qt::CaseInsensitive);
    bool ok = false;
    const int keep = prefs.value(wad ? "editor/backup/wadKeep" : "editor/backup/mapKeep",5).toInt(&ok);
    if (!ok || keep<0 || keep>10000) return false;
    const QFileInfo current(fresh.path);
    if (!current.isFile() || current.isSymLink()) return false;
    const auto suffix = fresh.path.mid(fresh.source.size());

    // Record successful saves in publication order. A rename preserves the
    // original's modification time, and the next save can reuse a freed number.
    // Only ever reconstruct names for this one source from validated suffixes.
    static const QRegularExpression entry(
        R"(\A((?:\.[1-9][0-9]{0,18})?\.bak):([0-9a-f]{64}):([0-9]+:-?[0-9]+:-?[0-9]+)\z)");
    QStringList records;
    const auto prior = prefs.value(key).toStringList();
    for (const auto& record : prior) {
        const auto match = entry.match(record);
        if (!match.hasMatch() || match.captured(1)==suffix) continue;
        const QFileInfo file(fresh.source+match.captured(1));
        if (file.isFile() && !file.isSymLink() && stamp(file)==match.captured(3)) records.append(record);
    }
    records.append(suffix+":"+fresh.hash+":"+stamp(current));
    // Persist the new receipt first. Never prune if the history could not be saved.
    prefs.setValue(key,records);
    prefs.sync();
    if (prefs.status()!=QSettings::NoError) return false;
    if (!keep || records.size()<=keep) return true;
    while (records.size()>keep) {
        const auto oldest = entry.match(records.first());
        const auto removed = removeVerifiedBackup({fresh.source,fresh.source+oldest.captured(1),oldest.captured(2)});
        if (!removed) break; // Busy: retry the oldest at the next save.
        records.removeFirst(); // Removed or no longer our file.
    }
    prefs.setValue(key,records);
    prefs.sync();
    return records.size()<=keep && prefs.status()==QSettings::NoError;
}
} // namespace

QString maintainBackups(const PendingMapCopy& saved) {
    QStringList failed;
    for (const auto& backup : saved.publishedBackups())
        if (!retain(backup)) failed << QFileInfo(backup.source).fileName();
    return failed.isEmpty() ? QString{} : uiText("部分旧备份未清理 · %1").arg(failed.join(", "));
}
} // namespace gams
