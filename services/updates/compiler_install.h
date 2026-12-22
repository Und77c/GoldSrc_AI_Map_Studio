#pragma once
#include "feed.h"
#include <QTemporaryDir>
#include "services/compiler/adapter.h"

namespace gams::updates {
struct PreparedToolset {
    QString directory;
    std::shared_ptr<QTemporaryDir> storage;
};
QString compilerInstallRoot(const QString& applicationDirectory);
bool hasInstalledCompiler(const CompilerAdapter& adapter, const QString& root, const QString& directory);
Result<QString> publishCompiler(const PreparedToolset& tools, const Release& release, const QString& root,
                                const CompilerAdapter& adapter);
Result<PreparedToolset> importCompiler(const QString& path, const Release& release, const QString& root,
                                       const std::shared_ptr<CompilerAdapter>& adapter);
Result<PreparedToolset> installCompilerArchive(QByteArray bytes, const Release& release, const QString& root,
                                       const std::shared_ptr<CompilerAdapter>& adapter);
Result<PreparedToolset> downloadCompiler(const Release& release, const QString& root,
                                 const std::shared_ptr<CompilerAdapter>& adapter);
}
