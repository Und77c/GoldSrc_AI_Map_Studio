#include "tests/fixtures/synthetic.h"
#include "tests/fixtures/fan_model_files.h"
#include <QDir>
#include "core/map_core/document.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QThread>
#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (QFileInfo(app.applicationFilePath()).completeBaseName() == "playtest-client") {
        const auto args = app.arguments().mid(1);
        if (args.size() != 4 || args[0] != "-game" || args[2] != "+map") return 20;
        QFile bsp(args[1] + "/maps/" + args[3] + ".bsp");
        if (!bsp.open(QIODevice::ReadOnly)) return 21;
        const auto bytes = bsp.readAll();
        QFile loaded("loaded-map.bsp");
        return loaded.open(QIODevice::WriteOnly) && loaded.write(bytes) == bytes.size() ? 0 : 22;
    }
    if (QFileInfo(app.applicationFilePath()).completeBaseName() == "curve-gui-fixture") {
        QFile marker("curve-gui-started");
        return argc == 1 && marker.open(QIODevice::WriteOnly) ? 0 : 1;
    }
    if (app.arguments().contains("--mapcompile")) {
        QFile input(app.arguments().value(1));
        if (!input.open(QIODevice::ReadOnly)) return 10;
        auto bytes = input.readAll();
        input.close();
        if (bytes.contains("\n\n")) return 15; // Exercise the converter's line-oriented MAP reader.
        const auto start = bytes.indexOf("{\n\"classname\" \"func_map2prop\"");
        if (start < 0) return 11;
        bytes.truncate(start);
        bytes += "{\n\"classname\" \"env_sprite\"\n\"model\" \"models/map2prop/fan.mdl\"\n}\n";
        QFile fan(GAMS_FIXTURE_DIR "/mdl/workshop_fan.mdl");
        if (!fan.open(QIODevice::ReadOnly)) return 12;
        const auto files = fixture::fanModelFiles(fan.readAll());
        for (auto it = files.begin(); it != files.end(); ++it) {
            QFile output("map2prop/" + QFileInfo(it.key()).fileName());
            if (!output.open(QIODevice::WriteOnly) || output.write(it.value()) != it.value().size()) return 13;
        }
        return input.open(QIODevice::WriteOnly) && input.write(bytes) == bytes.size() ? 0 : 14;
    }
    const auto executableName = QFileInfo(app.applicationFilePath()).completeBaseName().toLower();
    const bool unified = executableName == "hltools";
    const auto stage = unified ? app.arguments().value(1) : executableName.startsWith("sdhl")
        ? executableName.mid(4,3) : executableName.section('_', -1);
    const bool sdkVis = executableName == "vis";
    if (sdkVis && argc == 1) {
        puts("vis.exe v1.3 (Dec 30 1998)\nusage: vis [-threads #] [-level 0-4] bspfile");
        return 1;
    }
    if (sdkVis && app.arguments().contains("-level")) {
        puts("Unknown option -level");
        return 1;
    }
    if (argc == 1 && executableName.startsWith("sdhl")) {
        printf("%s v1.0.0 test\nusage: mapfile\n", qPrintable(executableName));
        return 1;
    }
    const bool releaseHelp = unified && QFileInfo::exists(QCoreApplication::applicationDirPath() + "/release-help");
    if (unified && app.arguments() == QStringList{app.arguments()[0], "--version"}) {
        if (releaseHelp) return 1;
        puts("hltools v1.0.0");
        return 0;
    }
    if (releaseHelp && app.arguments().value(1) == "--help") {
        puts(" hltools 1.0.0 - goldsrc map and asset toolchain (test)");
        return 0;
    }
    if (unified && argc == 3 && app.arguments().last() == "--help") {
        if (releaseHelp) {
            printf("usage\n  hltools %s [options] <map>\n", argv[1]);
            return 0;
        }
        printf("usage: hltools %s [options] <map> [-threads n] [-full] [-extra] [-lights file]\n", argv[1]);
        return 0;
    }
    if (argc == 1) {
        if (QFileInfo::exists("slow-probe")) QThread::msleep(5300);
        if (QFileInfo::exists("bad-probe")) {
            puts("unknown");
            return 1;
        }
        printf("GAMS-MOCK %s v1.0\nusage: mapfile [-threads n]", qPrintable(stage));
        if (stage == "csg")
            printf(" [-onlyents]");
        if (stage == "vis")
            printf(" [-full] [-fast]");
        if (stage == "rad")
            printf(" [-lights file] [-extra]");
        puts("");
        return 1;
    }
    if (app.arguments().last().startsWith("gamsprobeabsent")) {
        if (releaseHelp) {
            puts(app.arguments().value(1) == "csg" ? "could not read map source 'gamsprobeabsent.map'"
                                                    : "failed to load bsp 'gamsprobeabsent.bsp'");
            return 1;
        }
        if (stage == "rad" && QFileInfo::exists("../slow-rad-args") && app.arguments().contains("-extra"))
            QThread::msleep(5300);
        if (stage == "rad" && QFileInfo::exists("../missing-texlights")) {
            fputs("************ ERROR ************\nERROR: Couldn't open texlight file C:/synthetic tools/lights.rad\n", stderr);
            return 1;
        }
        if (app.arguments().contains("-unsupported-test-option")) {
            puts("Unknown option -unsupported-test-option");
            return 1;
        }
        if (QFileInfo::exists("../reject-two") && app.arguments().contains("2")) {
            puts("Invalid argument -threads");
            return 1;
        }
        if (app.arguments().contains("-full") && QFileInfo::exists("../reject-full")) {
            puts("Unknown option -full");
            return 1;
        }
        puts("Error opening gamsprobeabsent: no such file");
        return 1;
    }
    if (app.arguments().last() != "level" && !(unified && stage == "csg" && app.arguments().last() == "level.map"))
        return 2;
    QFile map("level.map");
    if (!map.open(QIODevice::ReadOnly))
        return 3;
    const auto instructions = map.readAll();
    printf("Starting %s\n", qPrintable(stage));
    auto invocation = app.arguments();
    invocation[0] = QFileInfo(app.applicationFilePath()).canonicalFilePath();
    printf("Invocation: %s\n", QJsonDocument(QJsonArray::fromStringList(invocation)).toJson(QJsonDocument::Compact).constData());
    const auto label = app.arguments().indexOf("-label");
    if (label >= 0) printf("Label: %s\n", qPrintable(app.arguments().value(label + 1)));
    fflush(stdout);
    if (instructions.contains("// crash-" + stage.toLatin1())) {
#ifdef _WIN32
        TerminateProcess(GetCurrentProcess(), 0xC0000005);
#else
        std::abort();
#endif
    }
    if (instructions.contains("// wait-" + stage.toLatin1()))
        QThread::msleep(4000);
    if (instructions.contains("// fail-" + stage.toLatin1())) {
        fputs("Error: synthetic stage failure\n", stderr);
        return 7;
    }
    if (stage == "bsp" && instructions.contains("// leak-bsp")) {
        puts("  !!! LEAK - map is not sealed (hulls 0, 1, 2, 3)");
        puts("    entity  light @ (0, 0, 96)");
        puts("    hole    (0, -2.5, 128)   marked in the pointfile");
        return 1;
    }
    if (instructions.contains("// progress-diagnostic-" + stage.toLatin1())) {
#ifdef _WIN32
        _setmode(_fileno(stderr), _O_BINARY);
#endif
        fputs("Working 42%\rWarning: progress warning\r", stderr);
        fflush(stderr);
        QThread::msleep(100);
        fputs("\nWorking 99%\rError: progress error\ntrailing message", stderr);
        return 0;
    }
    if (instructions.contains("// diagnostic-" + stage.toLatin1())) {
        fputs("Error: synthetic diagnostic\n", stderr);
        return 0;
    }
    auto create = [](QString name, QByteArray data) {
        QFile f(name);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
    };
    if (stage == "csg" && app.arguments().contains("-onlyents")) {
        QFile prior("level.bsp");
        const auto doc = gams::MapDocument::parse(instructions);
        if (!prior.open(QIODevice::ReadOnly) || !doc) return 5;
        auto bytes = prior.readAll();
        prior.close();
        if (bytes.size() < 124) return 5;
        QByteArray entities;
        for (const auto& entity : doc.value().entities()) {
            entities += "{\n";
            for (const auto& pair : entity.pairs) {
                entities.append(doc.value().view(pair.span));
                entities += '\n';
            }
            entities += "}\n";
        }
        entities += '\0';
        fixture::put(bytes, 4, int(bytes.size()));
        fixture::put(bytes, 8, int(entities.size()));
        return create("level.bsp", bytes + entities) ? 0 : 4;
    }
    if (stage == "csg")
        return create("level.p0", "mesh") ? 0 : 4;
    if (stage == "bsp")
        return QFileInfo::exists("level.p0") && create("level.prt", "portal") &&
                       create("level.bsp", fixture::bsp())
                   ? 0
                   : 5;
    if (!QFileInfo::exists("level.bsp") || (stage == "vis" && !QFileInfo::exists("level.prt")))
        return 6;
    return 0;
}
