#pragma once
#include "core/project/result.h"
#include "services/qa/qa.h"
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
namespace gams {
enum class Stage { CSG, BSP, VIS, RAD };
inline const QStringList stageNames{"CSG", "BSP", "VIS", "RAD"};
enum class Family { ZHLT, VHLT, SDHLT, ValveSDK, HLTools = ValveSDK, Mock, UnifiedHLTools };
inline const QStringList familyNames{
    "ZHLT", "VHLT", "SDHLT", "Valve SDK", "GAMS synthetic compiler", "HLTools (unified CLI)"};
enum class ToolArchitecture { Auto, X64, X86 };
ToolArchitecture windowsToolArchitecture(const QString& program);
QString bundledCompilerDirectory(Family family, ToolArchitecture architecture = ToolArchitecture::Auto,
                                 const QString& applicationDirectory = {});
QString sharedCompilerResourceDirectory();
QStringList compilerResourceDirectories(const QString& directory, const QString& program,
                                        const QString& sharedDirectory = sharedCompilerResourceDirectory());
QString findCompilerResource(const QStringList& roots, const QStringList& names);
bool usesSdhltToolWad(Family family);
struct Options {
    int threads = 0;
    bool fullVis = false, extraRad = false, fastVis = false, onlyEntities = false;
};
struct Probe {
    Stage stage;
    QString program, version, help;
    QStringList flags;
    QStringList rejected;
    // Successful sentinel probes for this detection only, expressed as build argv.
    QList<QStringList> verifiedInvocations;
    QString programSha256;
};
struct Command {
    QString program;
    QStringList args;
};
// The adapter supplies the final map operand for the selected compiler family.
inline const QString stageMapOperand = QStringLiteral("\"$bspdir/$file\"");
QString stageOptionText(const QString& commandParameters);
Result<QStringList> parseStageArguments(const QString& text, std::optional<Stage> stage = {});
struct ProcessExit {
    int code;
    bool crashed;
};
using Output = std::function<void(bool, const QByteArray&)>;
struct CompilerAdapter {
    virtual ~CompilerAdapter() = default;
    virtual Family family() const = 0;
    ToolArchitecture architecture = ToolArchitecture::Auto;
    virtual QStringList candidates(Stage stage) const = 0;
    QString resolveProgram(Stage stage, const QString& directory, const QString& explicitProgram = {}) const;
    Result<Probe> detect(Stage stage, const QString& directory, const QString& work,
                         const QString& explicitProgram = {});
    Result<bool> verifyInvocation(Stage stage, const Command& command, const QString& work);
    Result<QString> getVersion(Stage stage, const QString& help) const;
    QStringList getCapabilities(const Probe& verified) const { return verified.flags; }
    Result<bool> validateConfiguration(const Probe& probe, const Options& options, bool rad) const;
    Result<Command> buildCommand(const Probe& probe, const Options& options, bool rad,
                                 const QStringList& extraArguments = {}) const;
    Result<ProcessExit> execute(const Command&, const QString& work, int timeoutMs, const Output&);
    std::optional<Finding> parseOutput(const QString& line, const QString& location, std::optional<Stage> stage = {}) const;
    void shareCancellation(const CompilerAdapter& job) { cancelled = job.cancelled; }
    void cancel() { cancelled->store(true); }
    bool isCancelled() const { return cancelled->load(); }

  private:
    Result<bool> accepts(Stage stage, const QString& program, QStringList args, const QString& work,
                         QString* diagnostic = nullptr);
    QStringList candidateFlags(Stage stage, const QString& help) const;
    std::shared_ptr<std::atomic_bool> cancelled = std::make_shared<std::atomic_bool>(false);
};
struct ZHLTAdapter final : CompilerAdapter {
    Family family() const override { return Family::ZHLT; }
    QStringList candidates(Stage stage) const override;
};
struct VHLTAdapter final : CompilerAdapter {
    Family family() const override { return Family::VHLT; }
    QStringList candidates(Stage stage) const override;
};
struct SDHLTAdapter final : CompilerAdapter {
    Family family() const override { return Family::SDHLT; }
    QStringList candidates(Stage stage) const override;
};
struct ValveSDKAdapter final : CompilerAdapter {
    Family family() const override { return Family::ValveSDK; }
    QStringList candidates(Stage stage) const override;
};
using HLToolsAdapter = ValveSDKAdapter; // P1 API name, retains its historical SDK meaning.
struct UnifiedHLToolsAdapter final : CompilerAdapter {
    Family family() const override { return Family::UnifiedHLTools; }
    QStringList candidates(Stage) const override;
};
struct MockAdapter final : CompilerAdapter {
    Family family() const override { return Family::Mock; }
    QStringList candidates(Stage stage) const override;
};
std::shared_ptr<CompilerAdapter> adapterFor(Family family);
} // namespace gams
