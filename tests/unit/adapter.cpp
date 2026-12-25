#include "services/compiler/adapter.h"
#include "services/qa/qa.h"
#include <QTemporaryDir>
#include <QtEndian>
#include <gtest/gtest.h>
using namespace gams;
TEST(Adapter, StageToolKeepsDefaultAndSharesCancellationWithOverrides) {
    MockAdapter main;
    main.architecture = ToolArchitecture::X64;
    const QMap<Stage, StageBackend> overrides{{Stage::VIS, {Family::SDHLT, "custom"}}};
    const StageTool ordinary(main, Stage::BSP, "base", overrides, {});
    EXPECT_EQ(&ordinary.backend, &main);
    EXPECT_EQ(ordinary.directory, "base");
    EXPECT_EQ(ordinary.backend.architecture, ToolArchitecture::X64);
    const StageTool custom(main, Stage::VIS, "base", overrides, {});
    EXPECT_EQ(custom.backend.family(), Family::SDHLT);
    EXPECT_EQ(custom.directory, "custom");
    EXPECT_FALSE(custom.backend.isCancelled());
    main.cancel();
    EXPECT_TRUE(custom.backend.isCancelled());
}
TEST(Adapter, WindowsArchitectureSelectsActualStageBinary) {
    QTemporaryDir package;
    ASSERT_TRUE(QDir(package.path()).mkpath("tools/Win64"));
    ASSERT_TRUE(QDir(package.path()).mkpath("tools/Win32"));
    auto makeProgram = [&](const QString& name, quint16 machine) {
        QByteArray bytes(70, '\0');
        bytes.replace(0, 2, "MZ");
        qToLittleEndian<quint32>(64, bytes.data() + 60);
        bytes.replace(64, 2, "PE");
        qToLittleEndian(machine, bytes.data() + 68);
        const auto path = package.filePath(name);
        EXPECT_TRUE(writeFile(path, bytes));
        QFile file(path);
        EXPECT_TRUE(file.setPermissions(file.permissions() | QFileDevice::ExeOwner));
        return QFileInfo(path).canonicalFilePath();
    };
    SDHLTAdapter sd;
    const auto names = sd.candidates(Stage::CSG);
    const auto amd64 = makeProgram("tools/Win64/" + names.last(), 0x8664);
    const auto intel = makeProgram("tools/Win32/" + names.last(), 0x014c);
    sd.architecture = ToolArchitecture::X64;
    EXPECT_EQ(sd.resolveProgram(Stage::CSG, package.path()), amd64);
    EXPECT_EQ(sd.resolveProgram(Stage::CSG, package.filePath("tools/Win32")), amd64);
    sd.architecture = ToolArchitecture::X86;
    EXPECT_EQ(sd.resolveProgram(Stage::CSG, package.filePath("tools/Win64")), intel);
    const auto flat64 = makeProgram(names.first(), 0x8664);
    const auto flat32 = makeProgram(names.last(), 0x014c);
    EXPECT_EQ(sd.resolveProgram(Stage::CSG, package.path()), flat32);
    sd.architecture = ToolArchitecture::X64;
    EXPECT_EQ(sd.resolveProgram(Stage::CSG, package.path()), flat64);

    UnifiedHLToolsAdapter hl;
    hl.architecture = ToolArchitecture::X64;
    const auto unified = hl.candidates(Stage::RAD).first();
    makeProgram(unified, 0x014c);
    EXPECT_TRUE(hl.resolveProgram(Stage::RAD, package.path()).isEmpty());
    const auto actual = makeProgram("tools/Win64/" + unified, 0x8664);
    for (int i = 0; i < stageNames.size(); ++i)
        EXPECT_EQ(hl.resolveProgram(Stage(i), package.path()), actual);
}

TEST(Adapter, ExpertArgumentsPreserveQuotedValuesAndWindowsPaths) {
    const auto parsed = parseStageArguments(R"(-label "room one" -path "C:\map tools\info" -empty "")");
    ASSERT_TRUE(parsed);
    EXPECT_EQ(parsed.value(), (QStringList{"-label", "room one", "-path", R"(C:\map tools\info)", "-empty", ""}));
    EXPECT_FALSE(parseStageArguments("-label \"unfinished"));
    EXPECT_FALSE(parseStageArguments("-FAST"));
    EXPECT_FALSE(parseStageArguments("-FAST", Stage::VIS));
    EXPECT_TRUE(parseStageArguments("-FAST", Stage::RAD));
    EXPECT_FALSE(parseStageArguments("-threads 0"));
    EXPECT_FALSE(parseStageArguments("-threads 1 -threads 4"));
    auto override = parseStageArguments("-THREADS 02");
    ASSERT_TRUE(override);
    Options options;
    options.threads = 4;
    Probe probe{Stage::VIS, "vis", "test", {}, {"-threads"}, {}};
    auto cmd = MockAdapter().buildCommand(probe, options, false, override.value());
    ASSERT_TRUE(cmd);
    EXPECT_EQ(cmd.value().args, (QStringList{"-threads", "2", "level"}));
    EXPECT_FALSE(parseStageArguments("another.map"));
}
TEST(Adapter, ExpertMapTemplateUsesOneFamilySpecificInput) {
    const auto parsed = parseStageArguments(R"(-label "$file suffix" -path "$path/$file.$ext" "$bspdir/$file")");
    ASSERT_TRUE(parsed);
    EXPECT_EQ(parsed.value(), (QStringList{"-label", "level suffix", "-path", "./level.map"}));
    const auto plain = parseStageArguments("$bspdir/$file");
    ASSERT_TRUE(plain);
    EXPECT_TRUE(plain.value().isEmpty());
    const Probe probe{Stage::CSG, "tool"};
    const auto command = UnifiedHLToolsAdapter().buildCommand(probe, {}, false, parsed.value());
    ASSERT_TRUE(command);
    EXPECT_EQ(command.value().args, (QStringList{"csg", "-nullifytrigger", "-label", "level suffix", "-path", "./level.map", "level.map"}));
    EXPECT_FALSE(parseStageArguments("-threads " + stageMapOperand));
    EXPECT_FALSE(parseStageArguments("-label \"incomplete " + stageMapOperand));
}
TEST(Adapter, NullifyTriggerIsOnlyDefaultForUnifiedHltoolsCsg) {
    UnifiedHLToolsAdapter hl;
    const Probe csg{Stage::CSG, "tool", "test", {}, {"-onlyents"}};
    const auto standard = hl.buildCommand(csg, {}, false);
    ASSERT_TRUE(standard);
    EXPECT_EQ(standard.value().args, (QStringList{"csg", "-nullifytrigger", "level.map"}));
    for (const auto* flag : {"-nullifytrigger", "-NULLIFYTRIGGER"}) {
        const auto expert = hl.buildCommand(csg, {}, false, {flag});
        ASSERT_TRUE(expert);
        EXPECT_EQ(expert.value().args, standard.value().args);
    }
    const auto duplicate = hl.buildCommand(csg, {}, false, {"-nullifytrigger", "-NULLIFYTRIGGER"});
    ASSERT_TRUE(duplicate);
    EXPECT_EQ(duplicate.value().args, standard.value().args);
    Options entities;
    entities.onlyEntities = true;
    const auto update = hl.buildCommand(csg, entities, false);
    ASSERT_TRUE(update);
    EXPECT_TRUE(update.value().args.contains("-onlyents"));
    EXPECT_EQ(update.value().args.count("-nullifytrigger"), 1);
    for (auto stage : {Stage::BSP, Stage::VIS, Stage::RAD}) {
        const auto command = hl.buildCommand({stage, "tool"}, {}, false);
        ASSERT_TRUE(command);
        EXPECT_FALSE(command.value().args.contains("-nullifytrigger"));
    }
    for (auto family : {Family::SDHLT, Family::ZHLT, Family::VHLT, Family::ValveSDK, Family::Mock}) {
        const auto command = adapterFor(family)->buildCommand(csg, {}, false);
        ASSERT_TRUE(command);
        EXPECT_EQ(command.value().args, QStringList{"level"});
    }
}
TEST(Adapter, MissingAndUnrecognized) {
    QTemporaryDir d;
    MockAdapter a;
    EXPECT_FALSE(a.detect(Stage::CSG, "", d.path()));
    ASSERT_TRUE(writeFile(d.filePath("bad-probe"), "1"));
    auto r = a.detect(Stage::CSG, MOCK_DIR, d.path());
    ASSERT_FALSE(r);
    EXPECT_EQ(r.error().code, "compiler.version");
}
TEST(Adapter, FamilyVersionAndStageCapabilities) {
    ZHLTAdapter z;
    VHLTAdapter v;
    SDHLTAdapter sd;
    HLToolsAdapter hl;
    EXPECT_TRUE(z.getVersion(Stage::CSG, "hlcsg v3.4 Final (Feb 25 2006)"));
    EXPECT_FALSE(z.getVersion(Stage::CSG, "hlcsg v3.4 VL34"));
    EXPECT_TRUE(v.getVersion(Stage::CSG, "hlcsg v3.4 VL34 64-bit"));
    EXPECT_TRUE(sd.getVersion(Stage::VIS, "sdHLVIS v1.2"));
    EXPECT_TRUE(hl.getVersion(Stage::RAD, "qrad.exe v 1.5 (Apr 6 2000)"));
    Probe p{Stage::VIS, "vis", "v1.3", "usage: vis [-level 0-4] bspfile", {"-threads"}};
    Options o;
    o.fullVis = true;
    EXPECT_FALSE(hl.buildCommand(p, o, false));
    o.fullVis = false;
    o.threads = 2;
    EXPECT_EQ(p.flags, QStringList({"-threads"}));
    EXPECT_EQ(hl.buildCommand(p, o, false).value().args, QStringList({"-threads", "2", "level"}));
}
TEST(Adapter, FastVisRequiresVerifiedSwitchAndExcludesFullVis) {
    MockAdapter compiler;
    Probe p{Stage::VIS, "vis", "test", {}, {}, {}};
    Options options;
    options.fastVis = true;
    EXPECT_FALSE(compiler.buildCommand(p, options, false));
    p.flags << "-fast" << "-full";
    ASSERT_TRUE(compiler.buildCommand(p, options, false));
    EXPECT_EQ(compiler.buildCommand(p, options, false).value().args, QStringList({"-fast", "level"}));
    options.fullVis = true;
    EXPECT_FALSE(compiler.buildCommand(p, options, false));
}
TEST(Adapter, ProbeEachMockStage) {
    QTemporaryDir d;
    MockAdapter a;
    for (int i = 0; i < 4; ++i) {
        auto p = a.detect(Stage(i), MOCK_DIR, d.path());
        ASSERT_TRUE(p) << (p ? "" : p.error().message.toStdString());
        EXPECT_TRUE(p.value().version.contains("v1.0"));
        EXPECT_TRUE(p.value().flags.contains("-threads"));
    }
    const QString sdk = qEnvironmentVariable("GAMS_TEST_HLTOOLS_DIR");
    if (!sdk.isEmpty()) {
        HLToolsAdapter real;
        for (int i = 0; i < 4; ++i) {
            auto p = real.detect(Stage(i), sdk, d.path());
            ASSERT_TRUE(p);
            std::cout << p.value().version.toStdString() << " | " << p.value().program.toStdString() << " | "
                      << p.value().flags.join(" ").toStdString() << "\n";
        }
    }
}

TEST(Adapter, RejectSwitchAdvertisedButNotAccepted) {
    QTemporaryDir d;
    ASSERT_TRUE(writeFile(d.filePath("reject-full"), ""));
    MockAdapter compiler;
    auto p = compiler.detect(Stage::VIS, MOCK_DIR, d.path());
    ASSERT_TRUE(p);
    EXPECT_FALSE(p.value().flags.contains("-full"));
    Options options;
    options.fullVis = true;
    EXPECT_FALSE(compiler.buildCommand(p.value(), options, false));
}

TEST(Adapter, FailedBaselineReportsOriginalMissingDependency) {
    QTemporaryDir dir;
    ASSERT_TRUE(writeFile(dir.filePath("missing-texlights"), ""));
    const auto probe = MockAdapter().detect(Stage::RAD, MOCK_DIR, dir.path());
    ASSERT_FALSE(probe);
    EXPECT_EQ(probe.error().code, "compiler.probe");
    EXPECT_TRUE(probe.error().message.contains("Couldn't open texlight file C:/synthetic tools/lights.rad"));
}
TEST(Adapter, DiagnosticSeverityComesFromPrefix) {
    ZHLTAdapter adapter;
    auto f = adapter.parseOutput("Error: warning limit exceeded", "build.log:4");
    ASSERT_TRUE(f);
    EXPECT_EQ(f->severity, "ERROR");
    EXPECT_EQ(f->location, "build.log:4");
    EXPECT_EQ(adapter.parseOutput("Warning: texture missing", "line")->severity, "WARNING");
    EXPECT_FALSE(adapter.parseOutput("0 errors", "line"));
    EXPECT_FALSE(adapter.parseOutput("Label: previous error: cleared", "line"));
    EXPECT_FALSE(adapter.parseOutput("Invocation: path with fatal error: old", "line"));
    EXPECT_TRUE(adapter.parseOutput("  ************ ERROR ************", "line"));
    EXPECT_TRUE(adapter.parseOutput("hlcsg: Fatal Error: cannot open input", "line"));
    const auto leak = adapter.parseOutput("   !!! LEAK - map is not sealed (hulls 0, 1, 2, 3)", "build.log:41");
    ASSERT_TRUE(leak);
    EXPECT_EQ(leak->rule_id, "compiler.leak");
    EXPECT_EQ(leak->severity, "ERROR");
    EXPECT_FALSE(adapter.parseOutput("done (with leak) in 0.0s", "line"));
    EXPECT_FALSE(adapter.parseOutput("Label: !!! LEAK - map is not sealed", "line"));
}

TEST(Adapter, RecognizesCsgBrushLimitWithoutGuessingTheToolVersion) {
    SDHLTAdapter adapter;
    const QString line = "Error: Exceeded MAX_MAP_BRUSHES";
    auto finding = adapter.parseOutput(line, "csg.log:4", Stage::CSG);
    ASSERT_TRUE(finding);
    EXPECT_EQ(finding->rule_id,"compiler.brush_limit");
    EXPECT_EQ(finding->severity,"ERROR");
    EXPECT_TRUE(finding->description.contains(line));
    for (const QString other : {"Warning: Exceeded MAX_MAP_BRUSHES","Error: Exceeded MAX_MAP_BRUSHES_EXTRA",
                                "Error: file named MAX_MAP_BRUSHES"}) {
        auto result = adapter.parseOutput(other,"log",Stage::CSG);
        EXPECT_TRUE(!result || result->rule_id!="compiler.brush_limit");
    }
}

TEST(Adapter, OnlyExplicitRadStyleOverflowProducesTheDedicatedFinding) {
    SDHLTAdapter adapter;
    for (const QString line : {"Warning: Too many light styles on a face at (0, 0, 64)",
                               "Warning: light style overflow: face 2",
                               "30%...Warning: Too many direct light styles on a face(0,0,64)",
                               "Maximum brightness loss (too many light styles on a face) = 18.250000 @(0,0,64)",
                               "total 2 warnings for too many styles"}) {
        auto finding = adapter.parseOutput(line, "build.log:9", Stage::RAD);
        ASSERT_TRUE(finding);
        EXPECT_EQ(finding->rule_id, "compiler.rad_style_overflow");
        EXPECT_EQ(finding->severity, "WARNING");
        EXPECT_TRUE(finding->description.contains(line));
        EXPECT_EQ(finding->location, "build.log:9");
        auto other = adapter.parseOutput(line, "build.log:9", Stage::BSP);
        EXPECT_TRUE(!other || other->rule_id != "compiler.rad_style_overflow");
    }
    for (const QString line : {"5 light styles", "Maximum brightness loss (too many light styles on a face) = 0.000000",
                               "total 0 warnings for too many styles", "Warning: lightmap atlas overflow",
                               "Warning: no light style overflow", "Label: Too many light styles on a face"}) {
        auto finding = adapter.parseOutput(line, {}, Stage::RAD);
        EXPECT_TRUE(!finding || finding->rule_id != "compiler.rad_style_overflow");
    }
    const auto error = adapter.parseOutput("Error: Too many light styles on a face", {}, Stage::RAD);
    ASSERT_TRUE(error);
    EXPECT_EQ(error->severity, "ERROR");
}

TEST(Adapter, ProgressTicksMayShareALineWithDiagnostics) {
    SDHLTAdapter adapter;
    const QString warning = "10%...20%...30%...Warning: Illegal Brush (edge without opposite face)";
    const auto finding = adapter.parseOutput(warning, "build.log:17");
    ASSERT_TRUE(finding);
    EXPECT_EQ(finding->severity, "WARNING");
    EXPECT_EQ(finding->location, "build.log:17");
    EXPECT_EQ(finding->description, warning);
    const auto error = adapter.parseOutput("90%...Error: invalid solid", "line");
    ASSERT_TRUE(error);
    EXPECT_EQ(error->severity, "ERROR");
    EXPECT_FALSE(adapter.parseOutput("10%...20%... (1.10 seconds)", "line"));
    EXPECT_FALSE(adapter.parseOutput("10%... summary: warning: old issue", "line"));
}
