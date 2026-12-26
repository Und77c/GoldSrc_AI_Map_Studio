#include "services/updates/compiler_install.h"
#include "services/compiler/bundled.h"
#include <QtCore/private/qzipwriter_p.h>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using namespace gams;
using namespace gams::updates;
namespace {
class CompilerInstall : public testing::Test {
  protected:
    QTemporaryDir root;
    QByteArray program;
    Release release;
    QByteArray zip(const QList<QPair<QString, QByteArray>>& items) {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        QZipWriter writer(&buffer);
        for (const auto& [name, content] : items) writer.addFile(name, content);
        writer.close();
        release.bytes = data.size();
        release.sha256 = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
        return data;
    }
    void SetUp() override {
        QFile f(MOCK_PROGRAM);
        ASSERT_TRUE(root.isValid() && f.open(QIODevice::ReadOnly));
        program = f.readAll();
        release.version = "v1.0.0";
    }
};
TEST_F(CompilerInstall, SelectsWin64AndKeepsSharedResources) {
    auto adapter = adapterFor(Family::SDHLT);
    QList<QPair<QString,QByteArray>> items{{"tools/lights.rad", "fixture"}};
    for (int i = 0; i < 4; ++i) {
        auto names = adapter->candidates(Stage(i));
        items.append({"tools/Win32/" + names.last(), program});
        items.append({"tools/Win64/" + names.first(), program});
    }
    const auto data = zip(items);
    const auto result = installCompilerArchive(data, release, root.path(), adapter);
    ASSERT_TRUE(result) << result.error().message.toStdString();
    EXPECT_TRUE(result.value().directory.endsWith("/tools/Win64"));
    EXPECT_TRUE(QFileInfo::exists(result.value().directory + "/../lights.rad"));
}
TEST_F(CompilerInstall, DetectsUnifiedReleaseThroughGlobalHelpAndAllStages) {
    const auto data = zip({{"hltools.exe", program}, {"release-help", "fixture"}});
    auto result = installCompilerArchive(data, release, root.path(), adapterFor(Family::UnifiedHLTools));
    ASSERT_TRUE(result) << result.error().message.toStdString();
}
TEST_F(CompilerInstall, InstallsBesideGamsAndRecognizesOnlyCompleteLocalToolsets) {
    const auto appDirectory = root.filePath("GAMS");
    const auto destination = compilerInstallRoot(appDirectory);
    EXPECT_EQ(destination, root.filePath("GAMS/compiler-toolsets"));
    const auto adapter = adapterFor(Family::UnifiedHLTools);
    const auto data = zip({{"hltools.exe", program}, {"release-help", "fixture"}});
    const auto legacy = installCompilerArchive(data, release, destination + "-old", adapter);
    ASSERT_TRUE(legacy) << legacy.error().message.toStdString();
    EXPECT_FALSE(hasInstalledCompiler(*adapter, destination, legacy.value().directory));
    const auto installed = installCompilerArchive(data, release, destination, adapter);
    ASSERT_TRUE(installed) << installed.error().message.toStdString();
    EXPECT_TRUE(hasInstalledCompiler(*adapter, destination, installed.value().directory));
    EXPECT_FALSE(hasInstalledCompiler(*adapter, destination, legacy.value().directory));
    EXPECT_TRUE(QFileInfo::exists(QDir(legacy.value().directory).filePath("hltools.exe")));
    ASSERT_TRUE(QFile::remove(QDir(installed.value().directory).filePath("hltools.exe")));
    EXPECT_FALSE(hasInstalledCompiler(*adapter, destination, installed.value().directory));
}
TEST_F(CompilerInstall, BundledDefaultsRequireACompleteToolsetForTheChosenFamily) {
    const auto base = root.filePath("compiler-toolsets");
    const auto sd = QDir(base).filePath("sdhlt");
    const auto unified = QDir(base).filePath("hltools");
    ASSERT_TRUE(QDir().mkpath(sd + "/tools/Win64") && QDir().mkpath(unified));
    const auto sdAdapter = adapterFor(Family::SDHLT);
    for (int i = 0; i < stageNames.size() - 1; ++i)
        ASSERT_TRUE(QFile::copy(MOCK_PROGRAM, QDir(sd).filePath("tools/Win64/" + sdAdapter->candidates(Stage(i)).first())));
    EXPECT_TRUE(bundledCompilerDirectory(Family::SDHLT, ToolArchitecture::Auto, root.path()).isEmpty());
    ASSERT_TRUE(QFile::copy(MOCK_PROGRAM, QDir(sd).filePath("tools/Win64/" + sdAdapter->candidates(Stage::RAD).first())));
    EXPECT_EQ(bundledCompilerDirectory(Family::SDHLT, ToolArchitecture::Auto, root.path()), QFileInfo(sd).canonicalFilePath());
    const auto tool = adapterFor(Family::UnifiedHLTools)->candidates(Stage::CSG).first();
    ASSERT_TRUE(QFile::copy(MOCK_PROGRAM, QDir(unified).filePath(tool)));
    EXPECT_EQ(bundledCompilerDirectory(Family::UnifiedHLTools, ToolArchitecture::Auto, root.path()),
              QFileInfo(unified).canonicalFilePath());
    EXPECT_TRUE(bundledCompilerDirectory(Family::VHLT, ToolArchitecture::Auto, root.path()).isEmpty());
    EXPECT_TRUE(sdAdapter->resolveProgram(Stage::CSG, unified).isEmpty());
}
TEST_F(CompilerInstall, RejectsCorruptionMissingStagesAndUnexpectedVersions) {
    auto adapter = adapterFor(Family::SDHLT);
    const auto data = zip({{adapter->candidates(Stage::CSG).first(), program}});
    EXPECT_FALSE(installCompilerArchive(data + "!", release, root.path(), adapter));
    EXPECT_FALSE(installCompilerArchive(data, release, root.path(), adapter));
    const auto unified = zip({{"hltools.exe", program}});
    release.version = "v9.8.7";
    EXPECT_FALSE(installCompilerArchive(unified, release, root.path(), adapterFor(Family::UnifiedHLTools)));
    EXPECT_TRUE(QDir(root.path()).isEmpty());
}
TEST_F(CompilerInstall, RejectsUnsafeArchiveNamesAndCancellation) {
    const auto data = zip({{"aux.txt", "bad"}, {"hltools.exe", program}});
    auto adapter = adapterFor(Family::UnifiedHLTools);
    EXPECT_FALSE(installCompilerArchive(data, release, root.path(), adapter));
    adapter->cancel();
    const auto clean = zip({{"hltools.exe", program}});
    EXPECT_FALSE(installCompilerArchive(clean, release, root.path(), adapter));
    EXPECT_TRUE(QDir(root.path()).isEmpty());
}
}

TEST_F(CompilerInstall, ManualZipSwitchesBundledDefaultOnlyAfterVerification) {
    const auto base = compilerInstallRoot(root.path());
    const auto original = base + "/hltools";
    ASSERT_TRUE(QDir().mkpath(original));
    ASSERT_TRUE(QFile::copy(MOCK_PROGRAM, original + "/hltools.exe"));
    auto adapter = adapterFor(Family::UnifiedHLTools);
    release.name = "HLTools";
    const auto data = zip({{"bin/hltools.exe", program}, {"bin/release-help", "test"}});
    QFile file(root.filePath("browser (1).zip"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(data), data.size());
    file.close();
    auto prepared = importCompiler(file.fileName(), release, base, adapter);
    ASSERT_TRUE(prepared) << prepared.error().message.toStdString();
    // MOCK_PROGRAM has the test executable's bitness. On WoW64 the automatic
    // selection must reject a 32-bit HLTools mock when looking for x64.
    constexpr auto fixtureArch = sizeof(void*) == 8 ? ToolArchitecture::X64 : ToolArchitecture::X86;
    const auto checkSelection = [&](const QString& expected) {
        EXPECT_EQ(bundledCompilerDirectory(adapter->family(), fixtureArch, root.path()), expected);
        EXPECT_EQ(bundledCompilerDirectory(adapter->family(), ToolArchitecture::Auto, root.path()),
                  fixtureArch == systemToolArchitecture() ? expected : QString{});
    };
    checkSelection(original);
    ASSERT_TRUE(publishCompiler(prepared.value(), release, base, *adapter));
    checkSelection(prepared.value().directory);
    EXPECT_EQ(activeToolset(adapter->family(), base).version, release.version);
    EXPECT_TRUE(QFile::exists(original + "/hltools.exe"));
    EXPECT_EQ(adapter->resolveProgram(Stage::CSG, original), original + "/hltools.exe");
    EXPECT_TRUE(bundledCompilerDirectory(Family::SDHLT, ToolArchitecture::Auto, root.path()).isEmpty());
    release.version = "v0.9.0";
    EXPECT_FALSE(publishCompiler(prepared.value(), release, base, *adapter));
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    ASSERT_EQ(file.write("X"), 1);
    file.close();
    EXPECT_FALSE(importCompiler(file.fileName(), release, base, adapter));
    checkSelection(prepared.value().directory);
    ASSERT_TRUE(QFile::remove(prepared.value().directory + "/hltools.exe"));
    checkSelection(original);
}

TEST_F(CompilerInstall, SdhltDefaultUsesNewResourcesAndRejectsEscapingMarker) {
    const auto base = compilerInstallRoot(root.path());
    auto adapter = adapterFor(Family::SDHLT);
    release.name = "SDHLT";
    QList<QPair<QString,QByteArray>> files{{"tools/sdhlt.wad", "fixture"}};
    for (int i = 0; i < 4; ++i) files.append({"tools/Win64/" + adapter->candidates(Stage(i)).first(), program});
    const auto data = zip(files);
    auto tools = installCompilerArchive(data, release, base, adapter);
    ASSERT_TRUE(tools);
    ASSERT_TRUE(publishCompiler(tools.value(), release, base, *adapter));
    const auto directory = bundledCompilerDirectory(adapter->family(), ToolArchitecture::Auto, root.path());
    EXPECT_EQ(directory, tools.value().directory);
    EXPECT_FALSE(findCompilerResource(compilerResourceDirectories(directory, {}, {}), {"sdhlt.wad"}).isEmpty());
    const auto shared = QDir(base).filePath("shared");
    const auto installedWad = findSdhltToolWad(directory, {}, shared);
    ASSERT_FALSE(installedWad.isEmpty());
    EXPECT_EQ(findSdhltToolWad(root.filePath("hltools"), {}, shared), installedWad);
    QFile marker(toolsetMarker(adapter->family(), base));
    ASSERT_TRUE(marker.open(QIODevice::WriteOnly));
    marker.write(R"({"directory":"toolset-abcdef/../../outside","version":"v1.0.0"})");
    marker.close();
    EXPECT_TRUE(activeToolset(adapter->family(), base).directory.isEmpty());
    EXPECT_TRUE(findSdhltToolWad(root.filePath("hltools"), {}, shared).isEmpty());
}
