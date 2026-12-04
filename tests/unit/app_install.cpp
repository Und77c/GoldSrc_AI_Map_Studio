#include <QtCore/private/qzipwriter_p.h>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <gtest/gtest.h>

namespace {
class AppInstall : public testing::Test {
  protected:
    QTemporaryDir root;
    QString work, bin, ticket, script, editor;
    QByteArray digest;
    const QString shell = QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/WindowsPowerShell/v1.0/powershell.exe");
    const QStringList flags{"-NoProfile", "-NonInteractive", "-ExecutionPolicy", "RemoteSigned", "-File"};
    static QByteArray read(const QString& path) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray{};
    }
    static bool write(const QString& path, const QByteArray& data) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
    }
    void SetUp() override {
        work = root.filePath("download");
        bin = root.filePath("installed editor");
        ticket = work + "/restart-123456";
        script = work + "/install_app.ps1";
        editor = bin + "/curve-gui-fixture.exe";
        ASSERT_TRUE(QDir().mkpath(ticket) && QDir().mkpath(bin));
        ASSERT_TRUE(QFile::copy(APP_INSTALL_SCRIPT, script));
        ASSERT_TRUE(write(editor, "old program") && write(bin + "/user.map", "saved map"));
    }
    void package(const QString& extra = {}) {
        QZipWriter zip(work + "/package.zip");
        zip.addFile("GAMS-new/gams.exe", read(MOCK_PROGRAM));
        zip.addFile("GAMS-new/a.txt", "new a");
        zip.addFile("GAMS-new/b.txt", "new b");
        if (!extra.isEmpty()) zip.addFile(extra, "unexpected");
        zip.close();
        ASSERT_EQ(zip.status(), QZipWriter::NoError);
        digest = QCryptographicHash::hash(read(work + "/package.zip"), QCryptographicHash::Sha256).toHex();
    }
    static bool appears(const QString& path) {
        QElapsedTimer elapsed;
        elapsed.start();
        while (!QFile::exists(path) && elapsed.elapsed() < 10000) QThread::msleep(40);
        return QFile::exists(path);
    }
    void handoff(bool approve) {
        package();
        QProcess parent, helper;
        parent.start(shell, {"-NoProfile", "-Command", "Start-Sleep -Seconds 60"});
        ASSERT_TRUE(parent.waitForStarted());
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("PATH", QFileInfo(MOCK_PROGRAM).absolutePath() + ";" + env.value("PATH"));
        helper.setProcessEnvironment(env);
        helper.start(shell, flags + QStringList{script, "-ApplicationPath", editor, "-Sha256", digest,
                                                "-ParentId", QString::number(parent.processId()), "-Ticket", ticket});
        ASSERT_TRUE(appears(ticket + "/ready"));
        if (approve) ASSERT_TRUE(write(ticket + "/approved", {}));
        EXPECT_EQ(read(editor), "old program");
        parent.kill(); // Release the synthetic editor PID after the helper is ready.
        ASSERT_TRUE(parent.waitForFinished(10000));
        ASSERT_TRUE(helper.waitForFinished(15000)) << helper.readAllStandardError().toStdString();
        ASSERT_EQ(helper.exitCode(), 0) << helper.readAllStandardError().toStdString();
        EXPECT_EQ(read(bin + "/user.map"), "saved map");
        if (approve) {
            EXPECT_EQ(read(bin + "/a.txt"), "new a");
            EXPECT_EQ(read(editor), read(MOCK_PROGRAM));
            EXPECT_TRUE(appears(bin + "/curve-gui-started"));
            EXPECT_FALSE(QFile::exists(work));
        } else {
            EXPECT_EQ(read(editor), "old program");
            EXPECT_FALSE(QFile::exists(bin + "/a.txt"));
        }
    }
};
TEST_F(AppInstall, WaitsForExitThenInstallsAndRestartsTheSamePortableEditor) { handoff(true); }
TEST_F(AppInstall, ExitingWithoutApprovalLeavesTheInstallationAlone) { handoff(false); }
TEST_F(AppInstall, RejectsDamagedPackagesAndRollsBackLockedFiles) {
    ASSERT_TRUE(write(bin + "/a.txt", "old a") && write(bin + "/b.txt", "old b"));
    const auto driver = root.filePath("verify.ps1");
    ASSERT_TRUE(write(driver, R"(param($helper,$archive,$digest,$editor)
. $helper
$lock = [IO.File]::Open([IO.Path]::Combine([IO.Path]::GetDirectoryName($editor),'b.txt'),'Open','Read','None')
try { Install-GamsPackage $archive $digest $editor { throw 'unexpected restart' } }
catch { Write-Output $_.Exception.Message; exit 1 }
finally { $lock.Dispose() }
)"));
    for (int attempt = 0; attempt < 3; ++attempt) {
        package(attempt == 2 ? "GAMS-new/../outside.txt" : QString{});
        QProcess p;
        p.start(shell, flags + QStringList{driver, script, work + "/package.zip",
                                           attempt == 0 ? QString(64, '0') : QString::fromLatin1(digest), editor});
        ASSERT_TRUE(p.waitForFinished(15000));
        EXPECT_EQ(p.exitCode(), 1);
        const auto output = p.readAllStandardOutput();
        EXPECT_FALSE(output.isEmpty()) << p.readAllStandardError().toStdString();
        EXPECT_FALSE(output.contains("unexpected restart"));
        if (attempt == 0) EXPECT_TRUE(output.contains("SHA-256"));
        if (attempt == 2) EXPECT_TRUE(output.contains("Invalid package path")) << output.toStdString();
        EXPECT_EQ(read(bin + "/a.txt"), "old a");
        EXPECT_EQ(read(bin + "/b.txt"), "old b");
        EXPECT_EQ(read(editor), "old program");
        EXPECT_FALSE(QFile::exists(root.filePath("outside.txt")));
    }
}
} // namespace
