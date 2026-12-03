#include "apps/desktop/window.h"
#include "core/map_core/source.h"
#include "tests/fixtures/fan_model_files.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QDirIterator>
#include <QJsonDocument>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>

using namespace gams;
namespace {
bool finished(Window& w) {
    QElapsedTimer timer;
    timer.start();
    while (w.busy() && timer.elapsed() < 20000)
        QTest::qWait(10);
    return !w.busy();
}
} // namespace
TEST(SnapshotDesktop, RerunAsIsRestoresGameResourcesAndIdenticalPackage) {
    QTemporaryDir dir;
    auto read = [](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    const QString fixtures = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/");
    const QDir game(dir.filePath("game"));
    const auto fan = read(fixtures + "mdl/workshop_fan.mdl");
    ASSERT_GT(fan.size(), 244);
    auto assets = fixture::fanModelFiles(fan);
    assets["sprites/glow.spr"] = read(fixtures + "spr/beacon.spr");
    assets["sound/fan.wav"] = QByteArray::fromHex("524946462600000057415645666d74201000000001000100401f0000401f00000100080064617461020000008080");
    for (auto it = assets.cbegin(); it != assets.cend(); ++it) {
        ASSERT_TRUE(game.mkpath(QFileInfo(it.key()).path()));
        ASSERT_TRUE(writeFile(game.filePath(it.key()), it.value()));
    }
    ASSERT_TRUE(writeFile(game.filePath("sound/unused.wav"), "unused"));
    BuildRequest request;
    auto& p = request.project;
    p.root = dir.path();
    p.map = dir.filePath("runtime.map");
    p.wads = {fixtures + "room/grid.wad"};
    p.rad = fixtures + "room/room.rad";
    p.assetRoots = {game.path()};
    const auto map = read(fixtures + "room/room.map") + R"(
{ "classname" "ambient_generic" "origin" "0 0 64" "message" "fan.wav" }
{ "classname" "cycler" "origin" "16 0 16" "model" "models/props/fan.mdl" }
{ "classname" "env_sprite" "origin" "32 0 48" "model" "sprites/glow.spr" }
)";
    ASSERT_TRUE(writeFile(p.map, map));
    request.embedTextures = true;
    request.options.threads = 1;
    const auto vhlt = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    const auto backend = adapterFor(vhlt.isEmpty() ? Family::Mock : Family::VHLT);
    request.toolDirectory = vhlt.isEmpty() ? QString(MOCK_DIR) : vhlt;
    const auto first = build(request, *backend);
    ASSERT_EQ(first.status, "succeeded") << read(first.directory + "/build.log").toStdString();
    const QDir original(first.directory);
    auto inventory = [](const QDir& folder) {
        QJsonObject result;
        QDirIterator it(folder.path(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const auto path = it.next();
            const auto hash = hashFile(path);
            result[folder.relativeFilePath(path)] = hash ? hash.value() : QString();
        }
        return result;
    };
    const auto frozen = inventory(original.filePath("snapshot/resources"));
    ASSERT_EQ(frozen.keys(), assets.keys());
    ASSERT_EQ(frozen.size(), 5);
    const auto package = inventory(original.filePath("package"));
    auto expectedPackage = frozen;
    expectedPackage["maps/level.bsp"] = hashFile(original.filePath("level.bsp")).value();
    if (vhlt.isEmpty()) expectedPackage["grid.wad"] = hashFile(p.wads.first()).value();
    ASSERT_EQ(package, expectedPackage);
    for (auto it = assets.cbegin(); it != assets.cend(); ++it)
        EXPECT_EQ(read(original.filePath("snapshot/resources/" + it.key())), it.value());
    ASSERT_TRUE(writeFile(game.filePath("sound/fan.wav"), "new sound"));
    for (const auto& name : assets.keys())
        if (!name.endsWith(".wav")) ASSERT_TRUE(QFile::rename(game.filePath(name), game.filePath(name + ".moved")));

    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap saved;
    for (const auto& key : prefs.allKeys()) saved[key] = prefs.value(key);
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(p));
    auto* history = w.findChild<QListWidget*>("history");
    auto* rerun = w.findChild<QPushButton*>("rerunHistoricalBuild");
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    tabs->setCurrentWidget(w.findChild<QWidget*>("buildHistory"));
    w.findChild<QPushButton*>("inspectBuildAssets")->click();
    auto* assetStatus = tabs->currentWidget()->findChild<QLabel*>("assetStatus");
    ASSERT_TRUE(assetStatus);
    ASSERT_TRUE(QTest::qWaitFor([&] { return assetStatus->text().contains("处引用"); }, 10000))
        << assetStatus->text().toStdString();
    EXPECT_TRUE(assetStatus->toolTip().contains(original.filePath("snapshot/resources")));
    tabs->setCurrentWidget(w.findChild<QWidget*>("buildHistory"));
    ASSERT_TRUE(rerun->isEnabled());
    rerun->click();
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(history->count(), 2);
    const QDir replay(history->item(0)->data(Qt::UserRole).toString());
    const auto manifest = QJsonDocument::fromJson(read(replay.filePath("manifest.json"))).object();
    ASSERT_EQ(manifest["status"], "succeeded") << read(replay.filePath("build.log")).toStdString();
    EXPECT_EQ(manifest["replayed_build_id"], original.dirName());
    EXPECT_EQ(manifest["snapshot_id"], QJsonDocument::fromJson(read(original.filePath("manifest.json"))).object()["snapshot_id"]);
    EXPECT_EQ(inventory(replay.filePath("snapshot/resources")), frozen);
    EXPECT_EQ(inventory(replay.filePath("package")), package);
    EXPECT_EQ(manifest["package_files"], package);
    for (const auto& name : package.keys())
        EXPECT_EQ(read(replay.filePath("package/" + name)), read(original.filePath("package/" + name))) << name.toStdString();
    EXPECT_EQ(read(replay.filePath("level.bsp")), read(original.filePath("level.bsp")));
    RecordProperty("package_sha256", QJsonDocument(package).toJson(QJsonDocument::Compact).toStdString());
    // A good live sidecar must not mask a damaged archived one.
    const QString sidecar = "models/props/fan01.mdl";
    ASSERT_TRUE(QFile::rename(game.filePath(sidecar + ".moved"), game.filePath(sidecar)));
    ASSERT_TRUE(writeFile(replay.filePath("snapshot/resources/" + sidecar), "damaged"));
    history->setCurrentRow(0);
    rerun->click();
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(history->count(), 3);
    const QDir failed(history->item(0)->data(Qt::UserRole).toString());
    EXPECT_TRUE(read(failed.filePath("build.log")).contains("build.snapshot"));
    EXPECT_FALSE(QFileInfo::exists(failed.filePath("CSG.stdout.log")));
    EXPECT_FALSE(QFileInfo::exists(failed.filePath("package")));
}
TEST(SnapshotDesktop, RerunAsIsUsesSelectedInputsCommandsAndProducesIdenticalBsp) {
    QTemporaryDir dir;
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    QVariantMap saved;
    for (const auto& key : prefs.allKeys()) saved.insert(key, prefs.value(key));
    const auto restore = qScopeGuard([&] {
        prefs.clear();
        for (auto it = saved.cbegin(); it != saved.cend(); ++it) prefs.setValue(it.key(), it.value());
    });
    prefs.clear();
    const auto vhlt = qEnvironmentVariable("GAMS_RUN_MAP_VHLT");
    prefs.setValue("family", int(vhlt.isEmpty() ? Family::Mock : Family::VHLT));
    prefs.setValue("toolDir", vhlt.isEmpty() ? QString(MOCK_DIR) : vhlt);
    prefs.setValue("threads", 1);
    prefs.setValue("timeout", 29);
    prefs.setValue("visQuality", "fast");
    prefs.setValue("editor/build/lightFirst", true);
    prefs.setValue("editor/build/stageArguments", QVariantMap{{"BSP", "-verbose"}});
    prefs.setValue("editor/build/expectedOutputs", QVariantMap{{"CSG", "$file.p0"}});
    prefs.setValue("editor/build/requireUpdatedOutputs", QStringList{"CSG"});
    const QVariantMap copy{{"source", "$file.bsp"}, {"destination", "before light.bsp"}, {"enabled", true}};
    prefs.setValue("editor/build/fileCopies", QVariantMap{{"BSP", QVariantList{copy}}});

    Project p;
    p.root = dir.path();
    p.map = dir.filePath("room.map");
    p.wads = {dir.filePath("grid.wad")};
    p.rad = dir.filePath("room.rad");
    const QString fixture = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/");
    for (const auto& path : {p.map, p.wads.first(), p.rad})
        ASSERT_TRUE(QFile::copy(fixture + QFileInfo(path).fileName(), path));
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(p));
    auto* history = w.findChild<QListWidget*>("history");
    auto* rerun = w.findChild<QPushButton*>("rerunHistoricalBuild");
    ASSERT_TRUE(rerun);
    EXPECT_FALSE(rerun->isEnabled());
    auto* stages = w.findChild<QComboBox*>("stage");
    stages->setCurrentIndex(stages->findData("editorPlan"));
    w.findChild<QPushButton*>("build")->click();
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    const auto original = history->currentItem()->data(Qt::UserRole).toString();
    auto read = [](const QString& fileName) {
        QFile file(fileName);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const auto manifest = [&](const QString& path) {
        return QJsonDocument::fromJson(read(path + "/manifest.json")).object();
    };
    const auto before = manifest(original);
    ASSERT_EQ(before["status"], "succeeded") << read(original + "/build.log").toStdString();
    const auto bsp = read(original + "/level.bsp");
    ASSERT_TRUE(readBsp(original + "/level.bsp"));
    const auto receipt = vhlt.isEmpty() ? QByteArray("Invocation: ") : QByteArray("Command line: ");
    auto commands = [&](const QString& path) {
        QList<QByteArray> result;
        for (const auto& line : read(path + "/build.log").split('\n'))
            if (line.contains(" stdout | " + receipt)) result.append(line.trimmed());
        return result;
    };
    const auto expected = commands(original);
    ASSERT_EQ(expected.size(), 4);
    const QStringList order{"CSG", "BSP", "RAD", "VIS"};
    for (int i = 0; i < order.size(); ++i) EXPECT_TRUE(expected[i].startsWith(order[i].toLatin1() + " stdout | "));
    EXPECT_TRUE(expected[2].contains("input.rad"));

    auto* studio = static_cast<EntityStudio*>(static_cast<QTabWidget*>(w.centralWidget())->widget(1));
    auto* draft = studio->activeDraft();
    ASSERT_TRUE(draft);
    ASSERT_TRUE(draft->createPoint(draft->revision(), {{"classname", "info_target"}, {"targetname", "draft_only"}}));
    const auto draftHash = draft->document().sha256();
    const QByteArray newMap = "{\n\"classname\" \"worldspawn\"\n\"message\" \"changed on disk\"\n}\n";
    ASSERT_TRUE(writeFile(p.map, newMap));
    ASSERT_TRUE(writeFile(p.wads.first(), "changed WAD"));
    ASSERT_TRUE(writeFile(p.rad, "GRID 255 0 0 1000\n"));
    w.findChild<QComboBox*>("buildInput")->setCurrentIndex(1);
    stages->setCurrentIndex(1);
    w.findChild<QComboBox*>("family")->setCurrentIndex(int(Family::ZHLT));
    w.findChild<QLineEdit*>("toolDir")->clear();
    w.findChild<QSpinBox*>("buildThreads")->setValue(6);
    w.findChild<QSpinBox*>("stageTimeout")->setValue(1);
    w.findChild<QComboBox*>("visQuality")->setCurrentIndex(0);
    prefs.remove("editor/build");
    prefs.setValue("editor/compiler/programs", QVariantMap{{"CSG", "missing.exe"}});
    ASSERT_TRUE(rerun->isEnabled());
    rerun->click();
    ASSERT_TRUE(w.busy());
    EXPECT_FALSE(rerun->isEnabled());
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(history->count(), 2);
    const auto latest = history->item(0)->data(Qt::UserRole).toString();
    ASSERT_NE(latest, original);
    const auto after = manifest(latest);
    ASSERT_EQ(after["status"], "succeeded") << read(latest + "/build.log").toStdString();
    EXPECT_EQ(after["input_kind"], "archived snapshot");
    EXPECT_EQ(after["replayed_build_id"], before["build_id"]);
    for (const auto key : {"snapshot_id", "inputs", "options", "timeout_ms", "planned_stages", "output_check_modes"})
        EXPECT_EQ(after[key], before[key]) << key;
    ASSERT_EQ(after["inputs"].toArray().size(), 3);
    for (const auto& name : {"level.map", "grid.wad", "input.rad"}) {
        const auto archive = "/snapshot/" + QString(name);
        EXPECT_EQ(read(latest + archive), read(original + archive));
    }
    EXPECT_EQ(commands(latest), expected);
    EXPECT_EQ(read(latest + "/level.bsp"), bsp);
    EXPECT_EQ(read(original + "/level.bsp"), bsp);
    EXPECT_EQ(read(latest + "/exports/BSP/before light.bsp"), read(original + "/exports/BSP/before light.bsp"));
    EXPECT_EQ(w.findChild<QSpinBox*>("buildThreads")->value(), 1);
    EXPECT_EQ(draft->document().sha256(), draftHash);
    EXPECT_TRUE(draft->dirty());
    EXPECT_EQ(read(p.map), newMap);
    EXPECT_EQ(read(p.wads.first()), "changed WAD");
    EXPECT_EQ(read(p.rad), "GRID 255 0 0 1000\n");
    RecordProperty("actual_commands", expected.join('\n').toStdString());
    RecordProperty("original_bsp_sha256", hashFile(original + "/level.bsp").value().toStdString());
    RecordProperty("replayed_bsp_sha256", hashFile(latest + "/level.bsp").value().toStdString());

    history->setCurrentRow(0);
    history->item(1)->setSelected(true);
    EXPECT_FALSE(rerun->isEnabled());
    history->setCurrentRow(0, QItemSelectionModel::ClearAndSelect);
    ASSERT_TRUE(writeFile(latest + "/snapshot/input.rad", "damaged archive"));
    rerun->click();
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(history->count(), 3);
    const auto failed = history->item(0)->data(Qt::UserRole).toString();
    EXPECT_EQ(manifest(failed)["status"], "failed");
    EXPECT_TRUE(read(failed + "/build.log").contains("build.snapshot"));
    EXPECT_TRUE(commands(failed).isEmpty());
    history->setCurrentRow(0);
    EXPECT_FALSE(rerun->isEnabled());
}
TEST(SnapshotDesktop, BuildSelectedDraftThenCompareViewAndReplayHistory) {
    QTemporaryDir dir;
    Project p;
    p.root = dir.path();
    p.map = dir.filePath("base.map");
    const QByteArray source = "{\"classname\" \"worldspawn\" \"note\" \"original\"}";
    ASSERT_TRUE(writeFile(p.map, source));
    Window w;
    w.show();
    ASSERT_TRUE(w.createProject(p));
    auto* tabs = static_cast<QTabWidget*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(tabs->widget(1));
    auto* input = w.findChild<QComboBox*>("buildInput");
    auto* family = w.findChild<QComboBox*>("family");
    auto* build = w.findChild<QPushButton*>("build");
    auto* status = w.findChild<QLabel*>("buildStatus");
    auto* history = w.findChild<QListWidget*>("history");
    auto* provenance = w.findChild<QTableWidget*>("buildProvenance");
    auto* view = w.findChild<QPushButton*>("viewFrozenMap");
    auto* toolDir = w.findChild<QLineEdit*>("toolDir");
    ASSERT_TRUE(input && family && build && status && history && provenance && view && toolDir);
    EXPECT_EQ(input->currentIndex(), 0);
    input->setCurrentIndex(1);
    ASSERT_TRUE(studio->draft());
    EXPECT_EQ(QFileInfo(studio->draft()->sourcePath()), QFileInfo(p.map));
    auto* pairs = studio->findChild<QTableWidget*>("mapPairs");
    auto* value = studio->findChild<QLineEdit*>("mapEditValue");
    auto* set = studio->findChild<QPushButton*>("mapSet");
    ASSERT_TRUE(pairs && value && set);
    auto edit = [&](QString text) {
        pairs->setCurrentCell(1, 1);
        value->setText(text);
        set->click();
    };
    edit("first draft");
    family->setCurrentIndex(int(Family::Mock));
    toolDir->setText(MOCK_DIR);
    build->click();
    ASSERT_TRUE(w.busy());
    edit("second draft");
    EXPECT_EQ(studio->draft()->revision(), 2);
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(status->text(), "编译成功");
    ASSERT_EQ(history->count(), 1);
    history->setCurrentRow(0);
    auto detail = [&](QString field, int column) -> QString {
        for (int i = 0; i < provenance->rowCount(); ++i)
            if (provenance->item(i, 0)->text() == field)
                return provenance->item(i, column)->text();
        return {};
    };
    EXPECT_EQ(detail("修订版本", 1), "1");
    ASSERT_TRUE(view->isEnabled());
    bool sawOldMap = false;
    QTimer::singleShot(0, &w, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            if (auto* text = dialog->findChild<QPlainTextEdit*>())
                sawOldMap = text->isReadOnly() && text->toPlainText().contains("first draft") &&
                            !text->toPlainText().contains("second draft");
            dialog->accept();
        }
    });
    view->click();
    EXPECT_TRUE(sawOldMap);
    w.findChild<QPushButton*>("inspectBuildAssets")->click();
    ASSERT_EQ(tabs->tabText(tabs->currentIndex()), "资源管理器");
    auto* resources=tabs->currentWidget()->findChild<QLabel*>("assetStatus");
    ASSERT_TRUE(QTest::qWaitFor([&]{return resources->text().contains("处引用");},10000));
    EXPECT_FALSE(tabs->currentWidget()->findChild<QPushButton*>("assetPlace")->isEnabled());
    build->click();
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(status->text(), "编译成功");
    ASSERT_EQ(history->count(), 2);
    history->setCurrentRow(0);
    history->item(1)->setSelected(true);
    ASSERT_EQ(provenance->columnCount(), 3);
    EXPECT_NE(detail("修订版本", 1), detail("修订版本", 2));
    EXPECT_NE(detail("快照 ID", 1), detail("快照 ID", 2));
    history->clearSelection();
    history->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
    const auto archived = detail("快照 ID", 1);
    input->setCurrentIndex(2);
    build->click();
    ASSERT_TRUE(finished(w));
    ASSERT_EQ(status->text(), "编译成功");
    ASSERT_EQ(history->count(), 3);
    history->setCurrentRow(0);
    EXPECT_EQ(detail("快照 ID", 1), archived);
    EXPECT_EQ(detail("MAP 来源", 1), "已存档的快照");
    EXPECT_TRUE(studio->draft()->dirty());
    EXPECT_EQ(studio->draft()->original().originalBytes(), source);
}
