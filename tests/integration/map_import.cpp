#include "apps/desktop/brush_scene.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/user_preferences.h"
#include "apps/desktop/window.h"
#include "core/map_core/map_copy.h"
#include "core/map_core/source.h"
#include <QApplication>
#include <QFileDialog>
#include <QDockWidget>
#include <QMessageBox>
#include <QScopeGuard>
#include <QtEndian>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>

using namespace gams;
namespace {
QString fixture(const QString& name) { return QString(GAMS_SOURCE_DIR) + "/tests/fixtures/" + name; }
bool writeInput(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
} // namespace

TEST(MapImport, EditorProjectsPreserveBrushesEntitiesAndMapping) {
    EntityStudio studio;
    for (const auto& name : {"room121.jmf", "room122.jmf", "room.rmf", "room.vmf"}) {
        SCOPED_TRACE(name);
        const auto path = fixture("map_import/" + QString(name));
        const auto originalHash = hashFile(path).value();
        ASSERT_TRUE(studio.openMap(path)) << studio.openError().toStdString();
        EXPECT_TRUE(studio.isImported());
        const auto& draft = *studio.draft();
        EXPECT_NE(path, draft.sourcePath());
        const auto& entities = draft.document().entities();
        ASSERT_EQ(3, entities.size());
        const auto scene = BrushScene::build(draft);
        EXPECT_EQ(6, scene.brushes.size());
        EXPECT_EQ(0, scene.omitted);
        ASSERT_EQ(2, scene.points.size());
        EXPECT_EQ(QVector3D(0, 0, 48), scene.points.first().position);
        ASSERT_EQ(6, entities[0].brushes.size());
        for (const auto& brush : entities[0].brushes)
            ASSERT_EQ(6, brush.faces.size());
        const auto& face = entities[0].brushes.first().faces.first();
        EXPECT_EQ(MapProjection::Valve220, face.projection);
        EXPECT_DOUBLE_EQ(1, face.axes[0][1]);
        EXPECT_EQ("GRID", draft.document().view(face.texture).toByteArray());
        EXPECT_EQ(originalHash, hashFile(path).value());
    }
}

TEST(MapImport, SidecarWadAndNestedResourcesLoadWithoutChangingTheDraft) {
    QTemporaryDir dir;
    ASSERT_TRUE(QDir(dir.path()).mkpath("demo/models"));
    ASSERT_TRUE(QFile::copy(fixture("mdl/workshop_fan.mdl"), dir.filePath("demo/models/fan.mdl")));
    auto bytes = readMapBytes(fixture("wad/workshop.wad")).value();
    const int table = qFromLittleEndian<qint32>(bytes.constData() + 8);
    // Invalidate one texture while leaving a second one readable.
    ASSERT_EQ(quint8(bytes[table + 12]), 0x43);
    bytes[table + 13] = 1;
    const QString damaged = QString::fromLatin1(bytes.constData() + table + 16);
    const auto wad = dir.filePath("art.wad");
    ASSERT_TRUE(writeInput(wad, bytes));
    const auto path = dir.filePath("demo.ent");
    ASSERT_TRUE(writeInput(path, "{\"classname\" \"worldspawn\"}\n"
                                 "{\"classname\" \"cycler_sprite\" \"model\" \"models/fan.mdl\"}\n"
                                 "{\"classname\" \"ambient_generic\" \"message\" \"ambience/missing.wav\"}\n"));
    Window window;
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor = static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* messages = window.findChild<QDockWidget*>("editorMessages")->findChild<QPlainTextEdit*>();
    ASSERT_TRUE(studio && editor && messages);
    ASSERT_TRUE(studio->openMap(path));
    EXPECT_FALSE(studio->draft()->dirty());
    EXPECT_TRUE(editor->hasMaterial("BRICK_OXIDE") || editor->hasMaterial("GAMS_RELAY"));
    EXPECT_FALSE(editor->hasMaterial(damaged));
    ASSERT_TRUE(QTest::qWaitFor([&] { return messages->toPlainText().contains("ambience/missing.wav"); }));
    EXPECT_TRUE(messages->toPlainText().contains("art.wad · " + damaged));
    EXPECT_FALSE(messages->toPlainText().contains("models/fan.mdl"));
    EXPECT_EQ(readMapBytes(wad).value(), bytes);
    const auto next = dir.filePath("other.map");
    ASSERT_TRUE(writeInput(next, "{\"classname\" \"worldspawn\"}\n"));
    ASSERT_TRUE(studio->openMap(next));
    EXPECT_FALSE(editor->hasMaterial("BRICK_OXIDE"));
    EXPECT_FALSE(editor->hasMaterial("GAMS_RELAY"));
    const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QTimer::singleShot(0, [&] {
        if (auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
            dialog->setDirectory(dir.path());
            static_cast<QDialog*>(dialog)->accept();
        }
    });
    window.findChild<QAction*>("loadMapResourceDirectory")->trigger();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
    EXPECT_TRUE(editor->hasMaterial("BRICK_OXIDE"));
    EXPECT_FALSE(studio->draft()->dirty());
}

TEST(MapImport, ImportedProjectSavesAndReopensAsIndependentMap) {
    EntityStudio studio;
    QTemporaryDir dir;
    const auto source = fixture("map_import/room122.jmf");
    const auto sourceHash = hashFile(source).value();
    ASSERT_TRUE(studio.openMap(source));
    auto& draft = *studio.activeDraft();
    const auto temporary = draft.sourcePath();
    ASSERT_TRUE(
        draft.createPoint(draft.revision(), {{"classname", "info_target"}, {"targetname", "exported"}}));
    const auto destination = dir.filePath("export.map");
    auto copy = PendingMapCopy::prepare(draft, draft.revision(), destination);
    ASSERT_TRUE(copy);
    ASSERT_TRUE(copy.value()->publish(draft));
    ASSERT_TRUE(studio.openMap(destination));
    EXPECT_FALSE(studio.isImported());
    EXPECT_FALSE(QFileInfo::exists(temporary));
    EXPECT_EQ(4, studio.draft()->document().entities().size());
    EXPECT_EQ(sourceHash, hashFile(source).value());
}

TEST(MapImport, NativeAndQuakeDialectsShareTheMapExtension) {
    QTemporaryDir dir;
    const auto path = dir.filePath("same.map");
    auto input = readMapBytes(fixture("room/room.map")).value();
    EXPECT_LT(input.capacity(), 64 * 1024); // This small fixture must not reserve the 128 MiB file limit.
    EntityStudio studio;
    for (int dialect = 0; dialect < 4; ++dialect) {
        auto lines = input.split('\n');
        for (auto& line : lines) {
            if (!line.startsWith('('))
                continue;
            if (dialect == 1 || dialect == 2)
                line = line.first(line.indexOf("GRID")) + "GRID 8 16 0 1 1";
            if (dialect >= 2)
                line = line.trimmed() + " 1 2 3";
        }
        ASSERT_TRUE(writeInput(path, lines.join('\n')));
        ASSERT_TRUE(studio.openMap(path)) << studio.openError().toStdString();
        EXPECT_EQ(dialect >= 2, studio.isImported());
        const auto& world = studio.draft()->document().entities().first();
        ASSERT_EQ(6, world.brushes.size());
        ASSERT_EQ(6, world.brushes.first().faces.size());
        if (dialect == 1 || dialect == 2)
            EXPECT_DOUBLE_EQ(8, world.brushes.first().faces.first().shift[0]);
    }
}

TEST(MapImport, QuakeThreeMatrixAndCurvedPatch) {
    QTemporaryDir dir;
    const auto path = dir.filePath("geometry.map");
    QByteArray bytes = "{\n\"classname\" \"worldspawn\"\n{\nbrushDef\n{\n";
    const auto source = readMapBytes(fixture("room/room.map")).value();
    int sides = 0;
    for (auto line : source.split('\n')) {
        if (line.startsWith('(')) {
            bytes += line.first(line.indexOf("GRID")) + "( ( 0.5 0 0.25 ) ( 0 0.5 0.5 ) ) STONE 0 0 0\n";
            if (++sides == 6)
                break;
        }
    }
    bytes += "}\n}\n{\npatchDef2\n{\nCURVE\n( 3 3 0 0 0 )\n(\n";
    for (int x = 0; x < 3; ++x) {
        bytes += "(";
        for (int y = 0; y < 3; ++y)
            bytes += QString("( %1 %2 %3 %4 %5 )")
                         .arg(x * 32)
                         .arg(y * 32)
                         .arg(x == 1 ? 16 : 0)
                         .arg(x * 0.5)
                         .arg(y * 0.5)
                         .toLatin1();
        bytes += ")\n";
    }
    bytes += ")\n}\n}\n}\n";
    ASSERT_TRUE(writeInput(path, bytes));
    auto doc = readEditorMap(path, {});
    ASSERT_TRUE(doc) << doc.error().message.toStdString();
    ASSERT_TRUE(doc.value().imported);
    const auto& brushes = doc.value().document.entities().first().brushes;
    ASSERT_EQ(33, brushes.size());
    EXPECT_EQ(6, brushes.first().faces.size());
    EXPECT_DOUBLE_EQ(32, brushes.first().faces.first().shift[0]);
    for (int i = 1; i < brushes.size(); ++i) {
        EXPECT_EQ(5, brushes[i].faces.size());
        SceneBrush mesh;
        ASSERT_TRUE(SceneBrush::mesh(doc.value().document, brushes[i], mesh));
    }
}

TEST(MapImport, EntityOnlyAndFailedImportKeepOriginalDraft) {
    QTemporaryDir dir;
    EntityStudio studio;
    const auto ent = dir.filePath("entities.ent");
    auto lump = QByteArray("{\"classname\" \"worldspawn\"}\n{\"classname\" \"light\" \"origin\" \"1 2 3\"}\n");
    lump.append('\0');
    ASSERT_TRUE(writeInput(ent, lump));
    ASSERT_TRUE(studio.openMap(ent));
    EXPECT_EQ("1 2 3", studio.draft()->firstValue(studio.draft()->entityIdAt(1), "origin"));
    EXPECT_TRUE(studio.draft()->document().entities().first().brushes.isEmpty());
    const auto id = studio.draft()->documentId();
    for (auto suffix : {"jmf", "rmf", "vmf", "ent"}) {
        const auto bad = dir.filePath("invalid." + QString(suffix));
        ASSERT_TRUE(writeInput(bad, "invalid"));
        EXPECT_FALSE(studio.openMap(bad));
        EXPECT_FALSE(studio.openError().isEmpty());
        EXPECT_EQ(studio.draft()->documentId(), id);
    }
    const auto path = dir.filePath("terrain.vmf");
    ASSERT_TRUE(writeInput(path, "world\n{\nsolid\n{\nside\n{\ndispinfo\n{\n}\n}\n}\n}\n"));
    EXPECT_FALSE(studio.openMap(path));
    EXPECT_TRUE(studio.openError().contains("位移"));
    EXPECT_EQ(lump, readMapBytes(ent).value());
}

TEST(MapImport, FileOpenActionDefaultsToAllAndLoadsProject) {
    Window window;
    auto* action = window.findChild<QAction*>("openEditorMap");
    ASSERT_TRUE(action);
    const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto path = fixture("map_import/room122.jmf");
    bool sawPicker = false;
    QTimer::singleShot(0, [&] {
        auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (!dlg)
            return;
        sawPicker = true;
        EXPECT_EQ(mapOpenFilters().split(";;"), dlg->nameFilters());
        EXPECT_EQ(dlg->nameFilters().first(), dlg->selectedNameFilter());
        dlg->selectFile(path);
        static_cast<QDialog*>(dlg)->accept();
    });
    action->trigger();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
    EXPECT_TRUE(sawPicker);
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->draft());
    EXPECT_TRUE(studio->isImported());
    EXPECT_EQ(3, studio->draft()->document().entities().size());
}

TEST(MapImport, OpenDialogRemembersSuccessfulSourceFolderAcrossWindows) {
    QTemporaryDir root;
    QDir folders(root.path());
    ASSERT_TRUE(folders.mkdir("configured"));
    ASSERT_TRUE(folders.mkdir("sources"));
    const auto configured = folders.filePath("configured");
    const auto sources = folders.filePath("sources");
    const auto good = folders.filePath("sources/room.ent");
    const auto bad = folders.filePath("configured/broken.ent");
    ASSERT_TRUE(writeInput(good, "{\"classname\" \"worldspawn\"}\n"));
    ASSERT_TRUE(writeInput(bad, "invalid"));
    userPreferences::store().setValue("editor/game/resources", QVariantMap{{"mapDir", configured}});

    const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([previous] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
    auto pick = [&](Window& window, const QString& expected, const QString& path = {}) {
        bool shown = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            shown = true;
            EXPECT_EQ(QFileInfo(expected), QFileInfo(dialog->directory().absolutePath()));
            if (path.isEmpty()) {
                dialog->setDirectory(configured);
                dialog->reject();
            } else {
                dialog->selectFile(path);
                static_cast<QDialog*>(dialog)->accept();
            }
        });
        window.findChild<QAction*>("openEditorMap")->trigger();
        EXPECT_TRUE(shown);
    };
    {
        Window window;
        pick(window, configured, good);
        auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
        ASSERT_TRUE(studio->isImported());
        EXPECT_NE(QFileInfo(studio->draft()->sourcePath()).absolutePath(), sources);
    }
    // Load a copy of the saved profile to exercise a fresh settings cache.
    const auto profile = folders.filePath("next-profile");
    ASSERT_TRUE(folders.mkpath("next-profile/GAMS"));
    const auto savedFile = QFileInfo(userPreferences::store().fileName());
    ASSERT_TRUE(QFile::copy(savedFile.absoluteFilePath(), QDir(profile).filePath("GAMS/" + savedFile.fileName())));
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, profile);
    Window next;
    pick(next, sources);
    QTimer dismissWarning;
    bool failed = false;
    QObject::connect(&dismissWarning, &QTimer::timeout, [&] {
        if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            failed = true;
            warning->accept();
        }
    });
    dismissWarning.start(10);
    pick(next, sources, bad);
    dismissWarning.stop();
    EXPECT_TRUE(failed);
    pick(next, sources);
    ASSERT_TRUE(folders.rename("sources", "moved"));
    pick(next, configured);
}
