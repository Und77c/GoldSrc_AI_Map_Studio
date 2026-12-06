#include "game_playtest.h"
#include "game_resources.h"
#include "ui_language.h"
#include "core/map_core/source.h"
#include "services/compiler/build.h"
#include <QCryptographicHash>
#include <QFile>
#include <QLockFile>
#include <QProcess>
#include <QScopeGuard>
#include <QTemporaryFile>

namespace gams {
Result<GamePlaytest> GamePlaytest::configured(const QVariantMap& resources) {
    const QFileInfo exe(resources.value("gameExe").toString().trimmed());
    const QFileInfo mod(gamePath(resources, "modDir"));
    if (!exe.isAbsolute() || !exe.isFile() || !exe.isExecutable() ||
        exe.suffix().compare("exe", Qt::CaseInsensitive) ||
        exe.baseName().startsWith("hlds", Qt::CaseInsensitive) ||
        exe.baseName().startsWith("srcds", Qt::CaseInsensitive))
        return Error{"playtest.config", uiText("请选择游戏客户端的执行文件。"), exe.filePath()};
    if (!mod.isDir() || mod.canonicalPath().compare(exe.canonicalPath(), Qt::CaseInsensitive))
        return Error{"playtest.config", uiText("请选择游戏执行文件旁的 Mod 子目录。"), mod.filePath()};
    // Chinese resource folders are mounted by GoldSrc on top of the actual mod.
    // Keep standalone mods that happen to end in a language suffix as selected.
    if (!QFileInfo(mod.absoluteFilePath() + "/liblist.gam").isFile()) {
        const QString name = mod.fileName();
        for (const QString suffix : {QStringLiteral("_schinese"), QStringLiteral("_tchinese")}) {
            if (!name.endsWith(suffix, Qt::CaseInsensitive) || name.size() == suffix.size()) continue;
            const QDir base(mod.dir().filePath(name.chopped(suffix.size())));
            if (QFileInfo(base.filePath("liblist.gam")).isFile())
                return GamePlaytest{exe.absoluteFilePath(), base.absolutePath()};
        }
    }
    return GamePlaytest{exe.absoluteFilePath(), mod.absoluteFilePath()};
}

Result<QString> GamePlaytest::start(const BuildResult& build, const std::function<bool()>& cancelled) const {
    const auto bspHash = build.packageFiles.value("maps/level.bsp").toString();
    if (build.status != "succeeded" || bspHash.size() != 64)
        return Error{"playtest.bsp", uiText("本次编译没有可测试的 BSP。"), build.directory};
    const QString map = "gams_" + bspHash.left(20);
    const QDir mod(modDirectory);
    QLockFile lock(mod.filePath(".gams-playtest.lock"));
    if (!lock.tryLock())
        return Error{"playtest.lock", uiText("无法锁定测试目录，请检查写入权限或稍后重试。"), modDirectory};

    const QDir package(QDir(build.directory).filePath("package"));
    QStringList createdFiles, createdDirectories;
    auto rollback = qScopeGuard([&] {
        for (const auto& file : createdFiles) QFile::remove(file);
        for (auto it = createdDirectories.crbegin(); it != createdDirectories.crend(); ++it)
            QDir().rmdir(*it);
    });
    const Error stopped{"playtest.cancelled", uiText("取消"), {}};
    for (auto it = build.packageFiles.begin(); it != build.packageFiles.end(); ++it) {
        if (cancelled && cancelled()) return stopped;
        const auto relative = it.key() == "maps/level.bsp" ? "maps/" + map + ".bsp" : it.key();
        auto parts = relative.split('/');
        QDir parent(mod);
        for (qsizetype i = 0; i < parts.size(); ++i) {
            const QFileInfo child(parent.filePath(parts[i]));
            if (!validBuildFileName(parts[i]) || child.isSymLink() || child.isJunction())
                return Error{"playtest.path", uiText("无效的测试资源路径。"), child.filePath()};
            if (i + 1 < parts.size()) {
                if (!child.exists() && parent.mkdir(parts[i])) createdDirectories << child.filePath();
                if (!parent.cd(parts[i]))
                    return Error{"playtest.path", uiText("无法创建测试资源目录。"), child.filePath()};
            }
        }
        const auto destination = mod.filePath(relative);
        const auto expected = it.value().toString();
        if (QFileInfo::exists(destination)) {
            const auto hash = hashFile(destination);
            if (!hash || hash.value() != expected)
                return Error{"playtest.conflict", uiText("Mod 目录已有同名文件，内容不同。"), destination};
            continue;
        }
        // Publish only verified, complete files. Rename refuses to replace an existing file.
        QFile source(package.filePath(it.key()));
        QTemporaryFile copy(parent.filePath(".gams-XXXXXX.tmp"));
        if (!source.open(QIODevice::ReadOnly) || !copy.open())
            return Error{"playtest.copy", uiText("无法复制测试资源。"), destination};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        while (!source.atEnd()) {
            if (cancelled && cancelled()) return stopped;
            const auto bytes = source.read(1024 * 1024);
            if (bytes.isEmpty() || copy.write(bytes) != bytes.size())
                return Error{"playtest.copy", uiText("无法复制测试资源。"), destination};
            hash.addData(bytes);
        }
        if (QString::fromLatin1(hash.result().toHex()) != expected || !copy.flush() || !copy.rename(destination))
            return Error{"playtest.copy", uiText("无法复制测试资源。"), destination};
        copy.setAutoRemove(false);
        createdFiles << destination;
    }
    QProcess game;
    game.setProgram(executable);
    game.setWorkingDirectory(QFileInfo(executable).absolutePath());
    game.setArguments({"-game", mod.dirName(), "+map", map});
    if (cancelled && cancelled()) return stopped;
    if (!game.startDetached())
        return Error{"playtest.start", game.errorString(), executable};
    rollback.dismiss();
    return map;
}
}
