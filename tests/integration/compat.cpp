#include "core/map_core/source.h"
#include "services/compiler/build.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cstdio>
using namespace gams;
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const auto a = app.arguments();
    if (a.size() < 4)
        return 2;
    const auto names = QStringList{"zhlt", "vhlt", "sdhlt", "sdk", "mock", "hltools"};
    const auto id = names.indexOf(a[2]);
    if (id < 0)
        return 2;
    const auto adapter = adapterFor(Family(id));
    QJsonObject json;
    bool ok = true;
    if (a[1] == "probe" && a.size() == 4) {
        QTemporaryDir temp;
        if (!temp.isValid())
            return 2;
        QJsonArray stages;
        for (int i = 0; i < 4; ++i) {
            auto p = adapter->detect(Stage(i), a[3], temp.path());
            QJsonObject row{{"stage", stageNames[i]}, {"verified", bool(p)}};
            if (p) {
                row["version"] = p.value().version;
                row["program"] = p.value().program;
                auto hash = hashFile(p.value().program);
                if (!hash)
                    return 2;
                row["sha256"] = hash.value();
                row["accepted"] = QJsonArray::fromStringList(p.value().flags);
                row["rejected"] = QJsonArray::fromStringList(p.value().rejected);
            } else {
                row["code"] = p.error().code;
                row["description"] = p.error().message;
                row["location"] = p.error().location;
                ok = false;
            }
            stages.append(row);
        }
        json["stages"] = stages;
    } else if (a[1] == "build" && a.size() == 8) {
        auto p = Project::open(a[4]);
        if (!p)
            return 2;
        if ((a[6] != "full" && a[6] != "default") || (a[7] != "extra" && a[7] != "default"))
            return 2;
        BuildRequest r;
        r.project = p.value();
        r.project.root = a[5];
        r.toolDirectory = a[3];
        r.options = {1, a[6] == "full", a[7] == "extra"};
        r.timeoutMs = 3600000;
        auto b = build(r, *adapter);
        ok = b.status == "succeeded";
        json["status"] = b.status;
        json["work"] = b.directory;
        json["qa"] = b.report.json();
    } else
        return 2;
    json["family"] = familyNames[id];
    auto bytes = QJsonDocument(json).toJson();
    fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
    return ok ? 0 : 1;
}
