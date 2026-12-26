#include "adapter.h"
#include "bundled.h"
#include <QJsonDocument>
#include <QJsonObject>
#include "core/map_core/source.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtEndian>
namespace gams {
namespace {
QStringList stageInvocation(Family family, Stage stage, QStringList options) {
    if (family == Family::UnifiedHLTools)
        options.prepend(stageNames.at(int(stage)).toLower());
    options << (family == Family::UnifiedHLTools && stage == Stage::CSG ? "level.map" : "level");
    return options;
}

// Cold tools and concurrent builds can take several seconds to print help.
// These commands never receive the project MAP. Keep their deadline separate
// from the user-configured timeout of an actual compile stage.
Result<ProcessExit> runProbe(CompilerAdapter& adapter, Stage stage, const Command& command,
                             const QString& work, const Output& collect) {
    constexpr int timeoutMs = 15000;
    auto result = adapter.execute(command, work, timeoutMs, collect);
    if (!result && result.error().code == "process.timeout")
        return Error{"process.timeout",
                     QString("%1 编译前工具探测超时（%2 秒），尚未开始正式编译。")
                         .arg(stageNames.at(int(stage))).arg(timeoutMs / 1000),
                     command.program};
    return result;
}
QString executable(QString name) {
#ifdef _WIN32
    return name + ".exe";
#else
    return name;
#endif
}
QString hl(Stage s) { return "hl" + stageNames.at(int(s)).toLower(); }
bool matches(const QString& text, const QString& expr) {
    return QRegularExpression(expr,
                              QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption)
        .match(text)
        .hasMatch();
}
} // namespace
QStringList ZHLTAdapter::candidates(Stage s) const { return {executable(hl(s))}; }
QStringList VHLTAdapter::candidates(Stage s) const { return {executable(hl(s)), executable(hl(s) + "_x64")}; }
QStringList SDHLTAdapter::candidates(Stage s) const {
    return {executable("sd" + hl(s) + "_x64"), executable("sd" + hl(s))};
}
QStringList UnifiedHLToolsAdapter::candidates(Stage) const { return {executable("hltools")}; }
QStringList ValveSDKAdapter::candidates(Stage s) const {
    return {executable(QStringList{"qcsg", "qbsp2", "vis", "qrad"}.at(int(s)))};
}
QStringList MockAdapter::candidates(Stage s) const {
    return {executable("gams_mock_" + stageNames.at(int(s)).toLower())};
}
std::shared_ptr<CompilerAdapter> adapterFor(Family f) {
    switch (f) {
    case Family::ZHLT:
        return std::make_shared<ZHLTAdapter>();
    case Family::VHLT:
        return std::make_shared<VHLTAdapter>();
    case Family::SDHLT:
        return std::make_shared<SDHLTAdapter>();
    case Family::HLTools:
        return std::make_shared<HLToolsAdapter>();
    case Family::UnifiedHLTools:
        return std::make_shared<UnifiedHLToolsAdapter>();
    case Family::Mock:
        return std::make_shared<MockAdapter>();
    }
    return {};
}
Result<ProcessExit> CompilerAdapter::execute(const Command& cmd, const QString& work, int timeoutMs,
                                             const Output& output) {
    QProcess process;
    process.setWorkingDirectory(work);
    QElapsedTimer clock;
    clock.start();
    if (isCancelled())
        return Error{"process.cancel", "Cancelled", cmd.program};
    process.start(cmd.program, cmd.args, QIODevice::ReadOnly);
    auto drain = [&] {
        auto out = process.readAllStandardOutput(), err = process.readAllStandardError();
        if (!out.isEmpty())
            output(false, out);
        if (!err.isEmpty())
            output(true, err);
    };
    while (process.state() != QProcess::NotRunning) {
        if (isCancelled() || clock.elapsed() >= timeoutMs) {
            process.kill();
            process.waitForFinished(3000);
            drain();
            return Error{isCancelled() ? "process.cancel" : "process.timeout",
                         isCancelled() ? "Cancelled" : "Stage timed out", cmd.program};
        }
        process.waitForFinished(40);
        drain();
    }
    drain();
    if (process.error() == QProcess::FailedToStart)
        return Error{"process.start", process.errorString(), cmd.program};
    return ProcessExit{process.exitCode(), process.exitStatus() == QProcess::CrashExit};
}
Result<QString> CompilerAdapter::getVersion(Stage stage, const QString& help) const {
    const QString sn = stageNames.at(int(stage)).toLower();
    QString pattern;
    switch (family()) {
    case Family::ZHLT:
        pattern = "(^|\\n)\\s*hl" + sn +
                  "(?:\\.exe)?\\s+v?\\d+(?:\\.\\d+)+\\s+(?:Final\\b|Beta\\b|SSE\\s*2\\b|rel\\s+Custom "
                  "Build\\b)[^\\r\\n]*";
        break;
    case Family::VHLT:
        pattern = "(^|\\n)\\s*hl" + sn + "(?:\\.exe)?\\s+v[\\d.]+\\s+VL\\d+[^\\r\\n]*";
        break;
    case Family::SDHLT:
        pattern = "(^|\\n)\\s*sdhl" + sn + "(?:_x64)?(?:\\.exe)?\\s+v?\\s*\\d[^\\r\\n]*";
        break;
    case Family::HLTools:
        pattern = "(^|\\n)\\s*" + QFileInfo(candidates(stage).first()).completeBaseName() +
                  "(?:\\.exe)?\\s+v\\s*\\d+(?:\\.\\d+)+[^\\r\\n]*";
        break;
    case Family::UnifiedHLTools:
        pattern = R"((?:^|\n)\s*hltools\s+(?:version\s+)?v?\d+(?:\.\d+)+[^\r\n]*)";
        break;
    case Family::Mock:
        pattern = "(^|\\n)GAMS-MOCK " + sn + " v1\\.0\\b";
        break;
    }
    auto match = QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption).match(help);
    if (!match.hasMatch())
        return Error{"compiler.version", "No recognized version banner for the selected family and stage", sn};
    return match.captured().trimmed();
}
Family programFamily(Stage stage, const QString& filename, Family fallback) {
    // ZHLT and VHLT share hl*.exe. The banner resolves that ambiguity at probe time.
    for (const auto type : {Family::UnifiedHLTools, Family::SDHLT, Family::ValveSDK, Family::ZHLT, Family::VHLT}) {
        if (!adapterFor(type)->candidates(stage).contains(filename, Qt::CaseInsensitive)) continue;
        if (type == Family::ZHLT && fallback == Family::VHLT) return fallback;
        return type;
    }
    return fallback;
}

Family confirmedProgramFamily(Stage stage, Family selected, const QString& version) {
    if (selected != Family::ZHLT && selected != Family::VHLT) return selected;
    const auto other = selected == Family::ZHLT ? Family::VHLT : Family::ZHLT;
    return adapterFor(other)->getVersion(stage, version) ? other : selected;
}

QStringList CompilerAdapter::candidateFlags(Stage stage, const QString& help) const {
    QStringList flags;
    auto advertised = [&](QString flag) { return matches(help, "(?:^|[\\s\\[])" + flag + "(?=[\\s\\]:]|$)"); };
    if (stage == Stage::CSG && advertised("-onlyents"))
        flags << "-onlyents";
    if (advertised("-threads"))
        flags << "-threads";
    if (stage == Stage::VIS) {
        if (advertised("-fast"))
            flags << "-fast";
        if (advertised("-full"))
            flags << "-full";
        if (family() == Family::HLTools && matches(help, "-level\\s+0-4"))
            flags << "-level";
    }
    if (stage == Stage::RAD)
        for (auto f : {"-extra", "-lights"})
            if (advertised(f))
                flags << f;
    return flags;
}
ToolArchitecture systemToolArchitecture(const QString& cpu) {
    // Use the host CPU reported by Qt, including when running under WOW64.
    return cpu.contains("64") ? ToolArchitecture::X64 : ToolArchitecture::X86;
}
ToolArchitecture windowsToolArchitecture(const QString& program) {
    QFile file(program);
    if (!file.open(QIODevice::ReadOnly)) return ToolArchitecture::Auto;
    const auto dos = file.read(64);
    if (dos.size() != 64 || !dos.startsWith("MZ")) return ToolArchitecture::Auto;
    if (!file.seek(qFromLittleEndian<quint32>(dos.constData() + 60))) return ToolArchitecture::Auto;
    const auto pe = file.read(6);
    if (pe.size() != 6 || pe.first(4) != QByteArray("PE\0\0", 4)) return ToolArchitecture::Auto;
    switch (qFromLittleEndian<quint16>(pe.constData() + 4)) {
    case 0x8664: return ToolArchitecture::X64;
    case 0x014c: return ToolArchitecture::X86;
    default: return ToolArchitecture::Auto;
    }
}
QString toolsetMarker(Family family, const QString& root) {
    return QDir(root).filePath(family == Family::SDHLT ? "sdhlt.current" : "hltools.current");
}

BundledToolset activeToolset(Family family, const QString& root) {
    QFile marker(toolsetMarker(family, root));
    if (!marker.open(QIODevice::ReadOnly) || marker.size() > 2048) return {};
    const auto obj = QJsonDocument::fromJson(marker.readAll()).object();
    const auto relative = obj.value("directory").toString();
    static const QRegularExpression path(R"(\Atoolset-[a-zA-Z0-9]{6}(?:/[a-zA-Z0-9_()+. -]+)*\z)");
    if (!path.match(relative).hasMatch() || QDir::cleanPath(relative) != relative) return {};
    const auto base = QFileInfo(root).canonicalFilePath();
    const auto directory = QFileInfo(QDir(root).filePath(relative)).canonicalFilePath();
    if (base.isEmpty() || directory.isEmpty() || QDir(base).relativeFilePath(directory) != relative) return {};
    return {directory, obj.value("version").toString()};
}

static QString bundledDirectoryAtRoot(Family family, ToolArchitecture architecture, const QString& root) {
    const auto name = family == Family::SDHLT ? "sdhlt" : family == Family::UnifiedHLTools ? "hltools" : nullptr;
    if (!name) return {};
    auto adapter = adapterFor(family);
    adapter->architecture = architecture;
    const auto complete = [&](const QString& directory) {
        if (directory.isEmpty()) return false;
        for (int i = 0; i < stageNames.size(); ++i)
            if (adapter->resolveProgram(Stage(i), directory).isEmpty()) return false;
        return true;
    };
    const auto active = activeToolset(family, root);
    if (complete(active.directory)) return active.directory;
    const auto original = QDir(root).filePath(QString::fromLatin1(name));
    return complete(original) ? QFileInfo(original).canonicalFilePath() : QString{};
}

ToolArchitecture bundledToolArchitecture(const QString& applicationDirectory) {
    const auto host = systemToolArchitecture();
    // The x86 portable package ships only 32-bit SDHLT, even when launched on WoW64.
    // Prefer complete native toolsets and never alter an explicit architecture.
    if (host == ToolArchitecture::X86 || sizeof(void*) == 8) return host;
    const QDir app(applicationDirectory.isEmpty() ? QCoreApplication::applicationDirPath() : applicationDirectory);
    const auto root = app.filePath("compiler-toolsets");
    if (!bundledDirectoryAtRoot(Family::UnifiedHLTools, host, root).isEmpty() ||
        !bundledDirectoryAtRoot(Family::SDHLT, host, root).isEmpty()) return host;
    return bundledDirectoryAtRoot(Family::SDHLT, ToolArchitecture::X86, root).isEmpty()
               ? host : ToolArchitecture::X86;
}

QString bundledCompilerDirectory(Family family, ToolArchitecture architecture, const QString& applicationDirectory) {
    const QDir app(applicationDirectory.isEmpty() ? QCoreApplication::applicationDirPath() : applicationDirectory);
    if (architecture == ToolArchitecture::Auto) architecture = bundledToolArchitecture(applicationDirectory);
    return bundledDirectoryAtRoot(family, architecture, app.filePath("compiler-toolsets"));
}

QString sharedCompilerResourceDirectory() {
    if (!QCoreApplication::instance()) return {};
    return QDir(QCoreApplication::applicationDirPath()).filePath("compiler-toolsets/shared");
}

QStringList compilerResourceDirectories(const QString& directory, const QString& program,
                                        const QString& sharedDirectory) {
    QStringList roots;
    const auto path = program.isEmpty() ? directory.trimmed() : QFileInfo(program).absolutePath();
    if (!path.isEmpty() && QDir(path).exists()) {
        QDir package(path);
        roots << package.absolutePath();
        const QStringList architectures{"win32", "win64", "x86", "x64"};
        if (architectures.contains(package.dirName(), Qt::CaseInsensitive) && package.cdUp())
            roots << package.absolutePath();
        const QStringList bins{"tools", "bin"};
        if (bins.contains(package.dirName(), Qt::CaseInsensitive) && package.cdUp())
            roots << package.absolutePath();
        for (const auto& bin : bins) roots << package.filePath(bin);
    }
    if (!sharedDirectory.isEmpty()) roots << sharedDirectory;
    roots.removeDuplicates();
    return roots;
}

QString findCompilerResource(const QStringList& roots, const QStringList& names) {
    for (const auto& root : roots) for (const auto& name : names) {
        const auto files = QDir(root).entryInfoList({name}, QDir::Files | QDir::Readable);
        if (!files.isEmpty()) return files.first().canonicalFilePath();
    }
    return {};
}

bool usesSdhltToolWad(Family family) {
    return family == Family::SDHLT || family == Family::UnifiedHLTools;
}

QString findSdhltToolWad(const QString& directory, const QString& program, const QString& sharedDirectory) {
    const QStringList names{"sdhlt.wad"};
    if (!sharedDirectory.isEmpty()) {
        const auto shared = findCompilerResource({sharedDirectory}, names);
        if (!shared.isEmpty()) return shared;
        // An update-only installation may have SDHLT's WAD but no shared folder yet.
        const auto root = QFileInfo(sharedDirectory).absolutePath();
        const auto sd = bundledDirectoryAtRoot(Family::SDHLT, ToolArchitecture::Auto, root);
        if (!sd.isEmpty()) {
            const auto installed = findCompilerResource(compilerResourceDirectories(sd, {}, {}), names);
            if (!installed.isEmpty()) return installed;
        }
    }
    return findCompilerResource(compilerResourceDirectories(directory, program, {}), names);
}

QString CompilerAdapter::resolveProgram(Stage stage, const QString& directory, const QString& explicitProgram) const {
    if (!explicitProgram.isEmpty()) {
        const QFileInfo file(explicitProgram);
        return file.isAbsolute() && file.isFile() && file.isExecutable() ? file.canonicalFilePath() : QString();
    }
    const auto specified = directory.trimmed();
    const auto target = specified.isEmpty() && architecture == ToolArchitecture::Auto
                            ? bundledToolArchitecture() : architecture;
    const auto resolved = specified.isEmpty() ? bundledCompilerDirectory(family(), target) : specified;
    const QDir tools(resolved);
    if (resolved.isEmpty() || !tools.exists()) return {};
    const bool selectable = family() == Family::SDHLT || family() == Family::UnifiedHLTools;
    const bool strict = selectable && target != ToolArchitecture::Auto;
    QStringList roots{tools.absolutePath()};
    if (selectable) {
        const QStringList archDirs{"Win64", "x64", "Win32", "x86"};
        QDir package = tools;
        if (archDirs.contains(tools.dirName(), Qt::CaseInsensitive)) {
            if (strict && package.cdUp()) roots << package.absolutePath();
        } else {
            for (const auto* sub : {"tools", "bin"}) roots << tools.filePath(sub);
        }
        const auto bases = roots;
        for (const auto& base : bases)
            for (const auto& archDir : archDirs) roots << QDir(base).filePath(archDir);
    }
    for (const auto& root : roots)
        for (const auto& file : candidates(stage)) {
            const QFileInfo info(QDir(root).filePath(file));
            if (info.isFile() && info.isExecutable() && (!strict || windowsToolArchitecture(info.filePath()) == target)) {
                return info.canonicalFilePath();
            }
        }
    return {};
}
Result<Probe> CompilerAdapter::detect(Stage stage, const QString& directory, const QString& work,
                                      const QString& explicitProgram) {
    const QString program = resolveProgram(stage, directory, explicitProgram);
    if (program.isEmpty())
        return Error{"compiler.missing", architecture == ToolArchitecture::X64 ? "x64 compiler executable missing" :
                     architecture == ToolArchitecture::X86 ? "x86 compiler executable missing" : "Compiler executable not configured or missing",
                     explicitProgram.isEmpty() ? stageNames.at(int(stage)) : explicitProgram};
    const auto programHash = hashFile(program);
    if (!programHash) return programHash.error();
    QByteArray help;
    const bool unified = family() == Family::UnifiedHLTools;
    const auto sub = stageNames.at(int(stage)).toLower();
    auto r = runProbe(*this, stage,
        {program, unified ? QStringList{sub, "--help"} : QStringList{}}, work,
        [&](bool, const QByteArray& chunk) { help += chunk.left(qMax<qsizetype>(0, 131072 - help.size())); });
    if (!r)
        return r.error();
    if (r.value().crashed)
        return Error{"compiler.version", "Compiler crashed while probing", program};
    QString usage = QString::fromLocal8Bit(help);
    QString banner = usage;
    if (unified) {
        QByteArray version;
        auto collect = [&](bool, const QByteArray& s) {
            version += s.left(qMax<qsizetype>(0, 8192 - version.size()));
        };
        auto res = runProbe(*this, stage, {program, {"--version"}}, work, collect);
        if (res && !res.value().crashed && (res.value().code != 0 || !getVersion(stage, QString::fromLocal8Bit(version)))) {
            version.clear();
            res = runProbe(*this, stage, {program, {"--help"}}, work, collect);
        }
        if (!res)
            return res.error();
        if (res.value().crashed || res.value().code != 0)
            return Error{"compiler.version", "Version query failed", program};
        banner = QString::fromLocal8Bit(version);
    }
    auto v = getVersion(stage, banner);
    if (!v && !explicitProgram.isEmpty()) {
        const auto actual = confirmedProgramFamily(stage, family(), banner);
        if (actual != family()) v = adapterFor(actual)->getVersion(stage, banner);
    }
    if (!v)
        return v.error();
    if (!matches(usage,
                 R"(\b(?:mapfile|bspfile|sourcefile|mapname|map_file|mapname\.map|<map>|<filename>)\b)") &&
        !matches(usage, R"((?:usage|syntax)[^\r\n]*(?:<map>|\[mapname\]|<filename>))") &&
        !(unified && matches(usage, "^\\s*hltools\\s+" + sub + R"(\s+\[options\]\s+<map>)")))
        return Error{"compiler.usage", "Cannot verify positional map argument in usage", program};
    // Some classic SDK builds advertise switches which their argument parser rejects.
    // Probe missing inputs only. Never pass a source path to a capability probe.
    if (family() == Family::HLTools && QFileInfo(work).absoluteFilePath().contains('.'))
        return Error{
            "compiler.workpath",
            "Classic tools can truncate dotted directory names. Choose a working directory without dots.",
            work};
    QString diagnostic;
    auto baseline = accepts(stage, program, {}, work, &diagnostic);
    if (!baseline)
        return baseline.error();
    if (!baseline.value())
        return Error{"compiler.probe",
                     v.value() + " cannot verify positional input. " + diagnostic,
                     program};
    Probe result{stage, program, v.value(), usage, {}, {}, {}, programHash.value()};
    result.verifiedInvocations.append(stageInvocation(family(), stage, {}));
    for (const auto& flag : candidateFlags(stage, usage)) {
        QStringList args{flag};
        if (flag == "-threads")
            args << "1";
        if (flag == "-level")
            args << "4";
        if (flag == "-lights")
            args << "input.rad";
        auto ok = accepts(stage, program, args, work);
        if (!ok)
            return ok.error();
        if (ok.value()) {
            result.flags << flag;
            result.verifiedInvocations.append(stageInvocation(family(), stage, args));
        } else {
            result.rejected << flag;
        }
    }
    return result;
}
Result<bool> CompilerAdapter::accepts(Stage stage, const QString& program, QStringList args,
                                      const QString& work, QString* diagnostic) {
    QTemporaryDir scratch(QDir(work).filePath("gamsprobe-XXXXXX"));
    if (!scratch.isValid())
        return Error{"compiler.probe", "Cannot create private capability probe directory", work};
    auto rad = writeFile(scratch.filePath("input.rad"), "");
    if (!rad)
        return rad.error();
    const auto hull = args.indexOf("-hullfile");
    if (stage == Stage::CSG && hull >= 0 && args.value(hull + 1) == "input.hull" &&
        !QFile::copy(QDir(work).filePath("input.hull"), scratch.filePath("input.hull")))
        return Error{"compiler.probe", "Cannot stage the archived hull file for the argument probe", work};
    if (family() == Family::UnifiedHLTools)
        args.prepend(stageNames.at(int(stage)).toLower());
    args << (family() == Family::UnifiedHLTools && stage == Stage::CSG ? "gamsprobeabsent.map"
                                                                       : "gamsprobeabsent");
    QByteArray evidence;
    auto attempt = runProbe(*this, stage, {program, args}, scratch.path(), [&](bool, const QByteArray& chunk) {
        evidence += chunk.left(qMax<qsizetype>(0, 131072 - evidence.size()));
    });
    if (!attempt)
        return attempt.error();
    const QString msg = QString::fromLocal8Bit(evidence);
    if (diagnostic) {
        const auto lines = msg.trimmed().split('\n', Qt::SkipEmptyParts);
        // The SDK prints the missing file after the decorative ERROR banner.
        for (const auto& line : lines) {
            const auto finding = parseOutput(line, {});
            if (finding && finding->severity == "ERROR") *diagnostic = line.trimmed().left(2048);
        }
        if (diagnostic->isEmpty()) *diagnostic = msg.simplified().right(2048);
        if (diagnostic->isEmpty()) *diagnostic = "No diagnostic output from compiler.";
    }
    // Evidence is an input-open failure naming our private sentinel.
    return !attempt.value().crashed &&
           !matches(msg, "(?:unknown|unrecognized|invalid|unsupported|unexpected) "
                         "(?:option|parameter|switch|argument)") &&
           matches(
               msg,
               R"((?:open|missing|not found|find|does not exist|doesn't exist|failed to load|could not load|could not read map source)[^\r\n]*gamsprobeabsent|gamsprobeabsent[^\r\n]*(?:not found|no such file|does not exist|doesn't exist))");
}

Result<bool> CompilerAdapter::verifyInvocation(Stage stage, const Command& cmd, const QString& work) {
    if (cmd.args.isEmpty() || (family() == Family::UnifiedHLTools && cmd.args.size() < 2))
        return Error{"compiler.option", "Missing stage input", cmd.program};
    auto args = cmd.args;
    args.removeLast();
    if (family() == Family::UnifiedHLTools)
        args.removeFirst();
    auto ok = accepts(stage, cmd.program, args, work);
    if (!ok)
        return ok.error();
    if (!ok.value())
        return Error{"compiler.option", "The exact stage arguments failed the input probe", cmd.program};
    return true;
}
Result<bool> CompilerAdapter::validateConfiguration(const Probe& p, const Options& o, bool rad) const {
    QString missing;
    if (o.threads < 0 || o.threads > 256 || (o.threads && !p.flags.contains("-threads")))
        missing = "threads";
    if (p.stage == Stage::CSG && o.onlyEntities && !p.flags.contains("-onlyents"))
        missing = "CSG entities only";
    if (p.stage == Stage::VIS && o.fastVis && (o.fullVis || !p.flags.contains("-fast")))
        missing = "fast VIS";
    if (p.stage == Stage::VIS && o.fullVis && !p.flags.contains("-full") && !p.flags.contains("-level"))
        missing = "full VIS";
    if (p.stage == Stage::RAD && o.extraRad && !p.flags.contains("-extra"))
        missing = "extra RAD";
    if (p.stage == Stage::RAD && rad && !p.flags.contains("-lights"))
        missing = "RAD file";
    if (!missing.isEmpty())
        return Error{"compiler.option", "Unsupported or invalid option: " + missing, p.program};
    return true;
}
QString stageOptionText(const QString& commandParameters) {
    auto options = commandParameters.trimmed();
    static const QRegularExpression finalMap(R"re((?:^|\s+)(?:"\$bspdir/\$file"|\$bspdir/\$file)$)re");
    const auto match = finalMap.match(options);
    if (match.hasMatch()) options.truncate(match.capturedStart());
    return options;
}
Result<QStringList> parseStageArguments(const QString& text, std::optional<Stage> stage) {
    QStringList arguments;
    QString word;
    bool quoted = false, started = false;
    for (const QChar ch : stageOptionText(text)) {
        if (ch == '"') {
            quoted = !quoted;
            started = true;
        } else if (!quoted && ch.isSpace()) {
            if (started) arguments << word;
            word.clear();
            started = false;
        } else {
            word += ch;
            started = true;
        }
    }
    if (quoted) return Error{"compiler.option", "附加参数缺少右侧双引号。", text};
    if (started) arguments << word;
    static const QRegularExpression directory(R"(\$(?:bspdir|path)\b)");
    static const QRegularExpression filename(R"(\$file\b)"), extension(R"(\$ext\b)");
    for (auto& arg : arguments)
        arg.replace(directory, ".").replace(filename, "level").replace(extension, "map");
    if (!arguments.isEmpty() && !arguments.first().startsWith('-'))
        return Error{"compiler.option", "请从编译开关开始填写，地图输入会自动添加。", text};
    static const QStringList managed{"-onlyents", "-full", "-level", "-extra", "-lights"};
    bool hasThreads = false, hasHull = false;
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        auto& arg = arguments[i];
        if (managed.contains(arg, Qt::CaseInsensitive) ||
            (stage != Stage::RAD && arg.compare("-fast", Qt::CaseInsensitive) == 0))
            return Error{"compiler.option", arg + " 由阶段选项或工程 RAD 设置控制。", text};
        if (arg.compare("-hullfile", Qt::CaseInsensitive) == 0) {
            if (hasHull || arguments.value(i + 1).isEmpty() || arguments.value(i + 1).startsWith('-'))
                return Error{"compiler.option", "请为 -hullfile 指定一个碰撞配置文件。", text};
            hasHull = true;
            arg = "-hullfile";
            ++i;
            continue;
        }
        if (arg.compare("-threads", Qt::CaseInsensitive) == 0) {
            const int count = arguments.value(i + 1).toInt();
            if (hasThreads || count < 1 || count > 256)
                return Error{"compiler.option", "请填写一次 -threads 和 1 至 256 之间的线程数。", text};
            hasThreads = true;
            arg = "-threads";
            arguments[++i] = QString::number(count);
        }
    }
    return arguments;
}
Result<Command> CompilerAdapter::buildCommand(const Probe& p, const Options& o, bool rad,
                                             const QStringList& extraArguments) const {
    const auto threadIndex = extraArguments.indexOf("-threads");
    auto effective = o;
    if (threadIndex >= 0) effective.threads = extraArguments.value(threadIndex + 1).toInt();
    auto valid = validateConfiguration(p, effective, rad);
    if (!valid)
        return valid.error();
    QStringList args;
    if (p.stage == Stage::CSG && o.onlyEntities)
        args << "-onlyents";
    if (o.threads && threadIndex < 0)
        args << "-threads" << QString::number(o.threads);
    if (p.stage == Stage::VIS && o.fastVis)
        args << "-fast";
    if (p.stage == Stage::VIS && o.fullVis) {
        if (p.flags.contains("-full"))
            args << "-full";
        else
            args << "-level" << "4";
    }
    if (p.stage == Stage::RAD && o.extraRad)
        args << "-extra";
    if (p.stage == Stage::RAD && rad)
        args << "-lights" << "input.rad";
    if (family() == Family::UnifiedHLTools && p.stage == Stage::CSG) {
        const QString flag = QStringLiteral("-nullifytrigger");
        const auto insertAt = args.size();
        bool hasFlag = false;
        for (const auto& arg : extraArguments) {
            if (arg.compare(flag, Qt::CaseInsensitive) != 0) {
                args << arg;
            } else if (!hasFlag) {
                args << flag;
                hasFlag = true;
            }
        }
        if (!hasFlag) args.insert(insertAt, flag);
    } else {
        args << extraArguments;
    }
    return Command{p.program, stageInvocation(family(), p.stage, std::move(args))};
}
std::optional<Finding> CompilerAdapter::parseOutput(const QString& line, const QString& at, std::optional<Stage> stage) const {
    static const QRegularExpression leak(R"(^\s*!!!\s+LEAK\s*-\s*map is not sealed\b)",
                                         QRegularExpression::CaseInsensitiveOption);
    if (leak.match(line).hasMatch())
        return Finding{"compiler.leak", "ERROR", "地图泄漏，内部空间与外界连通。 " + line.trimmed(), at,
                       "查看洞口坐标或编译器生成的点文件，封闭缺口后重新编译。"};
    static const QRegularExpression re(R"(^\s*(?:[0-9]{1,3}%\.{3}\s*)*)"
                                       R"((?:(?:(?:sd)?hl(?:csg|bsp|vis|rad)(?:_x64)?|qcsg|qbsp2|vis|qrad|hltools)(?:\.exe)?\s*:\s*)?[*\s]*(fatal(?:\s+error)?|error|warning)(?:\s*[:*]|\s*$))",
                                       QRegularExpression::CaseInsensitiveOption);
    const auto match = re.match(line);
    const bool error = match.hasMatch() && match.captured(1).compare("warning", Qt::CaseInsensitive) != 0;
    if (error && stage == Stage::CSG &&
        line.mid(match.capturedEnd()).trimmed().compare("Exceeded MAX_MAP_BRUSHES", Qt::CaseInsensitive) == 0)
        return Finding{"compiler.brush_limit", "ERROR", "固体数量超过当前 CSG 编译器的上限。 " + line.trimmed(), at,
                       "可继续编辑和保存 MAP。请减少固体数量，或选择支持更多固体的编译器后重试。"};
    if (stage == Stage::RAD) {
        const auto message = line.mid(match.hasMatch() ? match.capturedEnd() : 0).trimmed();
        static const QRegularExpression excess(
            R"(^(?:too many (?:direct )?(?:light\s*)?styles (?:on|for) (?:a |the )?face\b)"
            R"(|total [1-9]\d* warnings? for too many styles$)"
            R"(|(?:light\s*)?style overflow(?: detected)?(?:[.!]?$|(?:\s*:\s*|\s+(?:on|at)\s+)face\b)))",
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression loss(
            R"(^maximum brightness loss \(too many light styles on a face\)\s*=\s*([\d.]+)(?:\s|$))",
            QRegularExpression::CaseInsensitiveOption);
        if (excess.match(message).hasMatch() || loss.match(message).captured(1).toDouble() > 0)
            return Finding{"compiler.rad_style_overflow", error ? "ERROR" : "WARNING",
                           "RAD 报告光照样式溢出。 " + line.trimmed(), at, "查看本次 RAD 原文中的位置和样式信息。"};
    }
    if (!match.hasMatch())
        return {};
    return Finding{"compiler.output", error ? "ERROR" : "WARNING", line.trimmed(), at,
                   "Review the stage log and source input."};
}

StageTool::StageTool(CompilerAdapter& main, Stage selected, const QString& defaultDirectory,
                     const QMap<Stage, StageBackend>& overrides, const QMap<Stage, QString>& programs)
    : custom(overrides.contains(selected) ? adapterFor(overrides.value(selected).family) : nullptr),
      stage(selected), program(programs.value(selected)), backend(custom ? *custom : main),
      directory(custom ? overrides.value(selected).directory : defaultDirectory) {
    if (custom) custom->shareCancellation(main);
}

std::optional<Error> probeCompilerStages(CompilerAdapter& main, const QString& directory, const StageCheck& check,
                                        const QMap<Stage, StageBackend>& overrides, const QMap<Stage, QString>& programs) {
    QTemporaryDir work;
    if (!work.isValid()) return Error{"compiler.probe", work.errorString(), directory};
    for (int i = 0; i < stageNames.size(); ++i) {
        if (main.isCancelled()) return Error{"compiler.cancelled", "Cancelled", directory};
        const auto stage = Stage(i);
        const StageTool tool(main, stage, directory, overrides, programs);
        const auto probe = tool.detect(work.path());
        if (auto stop = check(stage, probe)) return stop;
    }
    if (main.isCancelled()) return Error{"compiler.cancelled", "Cancelled", directory};
    return {};
}
} // namespace gams
