#include "apps/desktop/brush_mdl.h"
#include "apps/desktop/editor_materials.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "core/map_core/source.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QTest>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>

namespace gams {
namespace {
const auto header = QByteArray("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n");
const auto gridWad = QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/grid.wad");
QImage pixels(int size = 16) {
    QImage image(size, size, QImage::Format_Indexed8);
    for (int i = 0; i < 256; ++i)
        image.setColor(i, qRgb(i, 255 - i, i));
    image.fill(15);
    return image;
}
QImage grid(const QString&) {
    static const auto image = pixels();
    return image;
}
TEST(BrushMdl, LargeSurfaceAndTiledUvLimits) {
    QTemporaryDir dir;
    for (int width : {8192, 32768, 65535, 65536}) {
        SCOPED_TRACE(width);
        MapDraft draft(MapDocument::parse(header + "}\n").value());
        const double x = -std::ceil(width / 2.);
        ASSERT_TRUE(draft.addBox({x, -32, 0}, {x + width, 32, 32}, "GRID"));
        auto scene = BrushScene::build(draft);
        ASSERT_EQ(scene.brushes.size(), 1);
        const auto path = QString::number(width) + ".mdl";
        auto result = makeBrushMdl({&scene.brushes.first()}, path, grid);
        if (width == 65536) {
            ASSERT_FALSE(result);
            EXPECT_TRUE(result.error().message.contains("16"));
            for (auto& f : scene.brushes.first().faces) {
                f.u *= .5f;
                f.v *= .5f;
            }
            result = makeBrushMdl({&scene.brushes.first()}, path, grid);
        }
        ASSERT_TRUE(result) << qPrintable(result.error().message);
        ASSERT_TRUE(writeFile(dir.filePath(path), result.value().bytes));
        const auto model = mdl::open(dir.filePath(path));
        ASSERT_TRUE(model);
        EXPECT_FLOAT_EQ(model.value().bounds.max.x() - model.value().bounds.min.x(), float(width));
        EXPECT_EQ(model.value().parts.first().models.first().triangles.size(), 12);
        std::cout << "width " << width << " scale " << (width == 65536 ? 2 : 1) << " bytes "
                  << result.value().bytes.size() << std::endl;
    }
}
TEST(BrushMdl, MeshPartsAndWholeFileBoundary) {
    QTemporaryDir dir;
    if (qEnvironmentVariableIsSet("GAMS_MDL_KEEP_QA")) {
        dir.setAutoRemove(false);
        std::cout << "Large model " << qPrintable(dir.filePath("large.mdl")) << std::endl;
    }
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    const auto original = BrushScene::build(draft).brushes.first();
    QList<SceneBrush> boxes;
    boxes.reserve(8193);
    QList<const SceneBrush*> selected;
    for (int i = 0; i < 8193; ++i) {
        auto b = original;
        const QVector3D delta((i % 128) * 32.f, (i / 128) * 32.f, 0);
        b.low += delta;
        b.high += delta;
        for (auto& face : b.faces)
            for (auto& v : face.vertices)
                v += delta;
        boxes.append(b);
        selected.append(&boxes.last());
        const int count = i + 1;
        if (count != 256 && count != 257 && count != 8192 && count != 8193)
            continue;
        const auto result = makeBrushMdl(selected, "large.mdl", grid);
        if (count == 8193) {
            ASSERT_FALSE(result);
            EXPECT_TRUE(result.error().message.contains("32"));
            continue;
        }
        ASSERT_TRUE(result) << qPrintable(result.error().message);
        const auto& out = result.value();
        EXPECT_EQ(out.parts, (count + 255) / 256);
        ASSERT_TRUE(writeFile(dir.filePath("large.mdl"), out.bytes));
        const auto model = mdl::open(dir.filePath("large.mdl"));
        ASSERT_TRUE(model) << qPrintable(model.error().message);
        int vertices = 0, triangles = 0;
        for (const auto& part : model.value().parts) {
            ASSERT_EQ(part.models.size(), 1);
            const auto& sub = part.models.first();
            EXPECT_LE(sub.vertices.size(), 2048);
            vertices += int(sub.vertices.size());
            triangles += int(sub.triangles.size());
        }
        EXPECT_EQ(vertices, 8 * count);
        EXPECT_EQ(triangles, 12 * count);
        std::cout << "boxes " << count << " parts " << out.parts << " vertices " << vertices << " triangles "
                  << triangles << " bytes " << out.bytes.size() << std::endl;
    }
}
TEST(BrushMdl, WedgeRetainsWorldUvsAndFacingAcrossTwoMaterials) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Wedge, {64, 16, 0}, {96, 32, 48}, 0, 4, "GRID"));
    ASSERT_TRUE(draft.paintFace(0, 0, 0, "WOOD"));
    const auto scene = BrushScene::build(draft);
    const auto& brush = scene.brushes.first();
    auto result = makeBrushMdl({&brush}, "wedge.mdl", grid);
    ASSERT_TRUE(result);
    const auto path = dir.filePath("wedge.mdl");
    ASSERT_TRUE(writeFile(path, result.value().bytes));
    const auto model = mdl::open(path);
    ASSERT_TRUE(model);
    ASSERT_EQ(model.value().textures.size(), 2);
    const auto& part = model.value().parts.first().models.first();
    ASSERT_EQ(part.triangles.size(), 8);
    for (const auto& tri : part.triangles) {
        QVector3D p[3];
        for (int k = 0; k < 3; ++k)
            p[k] = part.vertices[tri.corners[k].vertex] + result.value().origin;
        const auto n = QVector3D::normal(p[0], p[1], p[2]);
        const auto found = std::find_if(brush.faces.cbegin(), brush.faces.cend(), [&](const auto& f) {
            return QVector3D::dotProduct(n, f.inward) > .999f &&
                   std::abs(QVector3D::dotProduct(p[0], f.inward) - f.distance) < .01f;
        });
        ASSERT_NE(found, brush.faces.cend());
        EXPECT_EQ(model.value().textures[tri.skinRef].name, found->texture + ".bmp");
        for (int k = 0; k < 3; ++k) {
            EXPECT_EQ(tri.corners[k].s, std::round(QVector3D::dotProduct(p[k], found->u) + found->shift.x()));
            EXPECT_EQ(tri.corners[k].t, std::round(QVector3D::dotProduct(p[k], found->v) + found->shift.y()));
        }
    }
}
TEST(BrushMdl, IndexedTexturesAndLimits) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    auto b = BrushScene::build(draft).brushes.first();
    const auto face = b.faces.first();
    b.faces.clear();
    for (int i = 0; i < 100; ++i) {
        b.faces.append(face);
        b.faces.last().texture = QString("T%1").arg(i);
    }
    b.faces.last().texture = "{MASK";
    const auto result = makeBrushMdl({&b}, "many.mdl", grid);
    ASSERT_TRUE(result);
    const auto path = dir.filePath("many.mdl");
    ASSERT_TRUE(writeFile(path, result.value().bytes));
    const auto model = mdl::open(path);
    ASSERT_TRUE(model);
    ASSERT_EQ(model.value().textures.size(), 100);
    EXPECT_EQ(model.value().textures.first().image, grid("T0"));
    EXPECT_EQ(qAlpha(model.value().textures.last().image.color(255)), 0);
    b.faces.append(face);
    EXPECT_FALSE(makeBrushMdl({&b}, "many.mdl", grid));
    b.faces.resize(16);
    auto big = [image = pixels(1024)](const QString&) { return image; };
    const auto full = makeBrushMdl({&b}, "big.mdl", big);
    ASSERT_TRUE(full);
    ASSERT_TRUE(writeFile(dir.filePath("big.mdl"), full.value().bytes));
    ASSERT_TRUE(mdl::open(dir.filePath("big.mdl")));
    std::cout << "16 x 1024x1024 bytes " << full.value().bytes.size() << std::endl;
    b.faces.append(face);
    EXPECT_FALSE(makeBrushMdl({&b}, "big.mdl", big));
}
TEST(BrushMdl, SameMapCombinedAndSeparateUndoAndBspDelivery) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    if (qEnvironmentVariableIsSet("GAMS_MDL_KEEP_QA")) {
        dir.setAutoRemove(false);
        std::cout << "QA output " << qPrintable(dir.path()) << std::endl;
    }
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("source.map");
    req.project.wads = {dir.filePath("grid.wad")};
    const auto tools = qEnvironmentVariable("GAMS_MDL_TEST_SDHLT");
    req.toolDirectory = tools.isEmpty() ? QString(MOCK_DIR) : tools;
    req.options.threads = 2;
    ASSERT_TRUE(QFile::copy(gridWad, req.project.wads.first()));
    ASSERT_TRUE(QFile::copy(QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/room/room.map"), req.project.map));
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    const auto existing = int(draft.document().entities().first().brushes.size());
    const auto firstModel = int(draft.document().entities().size());
    BrushKeys keys;
    const int count = qBound(128, qEnvironmentVariableIntValue("GAMS_MDL_COUNT"), 1024);
    QList<LayoutPiece> pieces;
    for (int i = 0; i < count; ++i) {
        const double x = (i % 16) * 15 - 120;
        const double z = (i / 128) * 12 + 16;
        pieces.append(
            {BrushPrimitive::Block, {x, (i / 16 % 8) * 15. - 60, z}, {x + 8, (i / 16 % 8) * 15. - 52, z + 8}});
        if (pieces.size() == 32 || i + 1 == count) {
            ASSERT_TRUE(draft.addLayout(pieces, "GRID"));
            pieces.clear();
        }
        keys.insert({draft.entityIdAt(0), existing + i});
    }
    const auto before = draft.document().originalBytes();
    const auto scene = BrushScene::build(draft);
    EditorMaterials materials;
    ASSERT_TRUE(materials.load(req.project.wads).isEmpty());
    materials.setBrightness(150);
    auto loader = [&](const QString& name) { return materials.originalImage(name); };
    for (const bool separate : {false, true}) {
        const auto files = convertBrushesToMdl(draft, scene, keys, dir.path(), "parts", separate, loader);
        ASSERT_TRUE(files) << qPrintable(files.error().message);
        const int n = separate ? count : 1;
        ASSERT_EQ(files.value().size(), n);
        EXPECT_EQ(draft.document().entities().first().brushes.size(), existing);
        if (count == 128)
            EXPECT_EQ(draft.firstValue(draft.entityIdAt(firstModel), "origin"),
                      separate ? "-116 -56 20" : "-3.5 -3.5 20");
        MapModels preview;
        preview.refresh(draft, BrushScene::build(draft).points);
        const auto report = preview.loadReport();
        EXPECT_EQ(report.unresolved, 0);
        EXPECT_EQ(report.triangles, count * 12);
        EXPECT_EQ(report.rows.size(), n);
        req.draft = BuildMapRevision::capture(draft);
        req.embedTextures = false;
        auto backend = adapterFor(tools.isEmpty() ? Family::Mock : Family::SDHLT);
        backend->architecture = ToolArchitecture::X64;
        const auto output = build(req, *backend);
        QFile log(output.directory + "/build.log");
        ASSERT_TRUE(log.open(QIODevice::ReadOnly));
        ASSERT_EQ(output.status, "succeeded") << log.readAll().toStdString();
        if (!tools.isEmpty()) {
            auto bsp = readBsp(output.directory + "/package/maps/level.bsp");
            ASSERT_TRUE(bsp);
            QSet<QString> refs;
            for (const auto& entity : bsp.value().entityRecords)
                for (const auto& field : entity.fields)
                    if (field.key == "model" && field.value.startsWith("models/gams/"))
                        refs.insert(field.value);
            EXPECT_EQ(refs.size(), n);
            for (const auto& ref : refs)
                EXPECT_TRUE(output.packageFiles.contains(ref));
            std::cout << "SDHLT BSP has " << refs.size() << " unique generated MDL paths" << std::endl;
        }
        for (const auto& file : files.value()) {
            const auto target = QDir(dir.path()).relativeFilePath(file);
            ASSERT_TRUE(output.packageFiles.contains(target));
            const auto delivered = QDir(output.directory).filePath("package/" + target);
            ASSERT_TRUE(mdl::open(delivered));
            ASSERT_EQ(hashFile(delivered).value(), hashFile(file).value());
        }
        EXPECT_FALSE(output.packageFiles.contains("models/gams/parts.mdl") && separate);
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), before);
        ASSERT_TRUE(draft.redo());
        ASSERT_TRUE(draft.undo());
        EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "parts", separate, loader));
        EXPECT_EQ(draft.document().originalBytes(), before);
    }
}
TEST(BrushMdl, CsgOnlyAndFailedBspDoNotPublishModels) {
    QTemporaryDir dir;
    BuildRequest req;
    req.project.root = dir.path();
    req.project.map = dir.filePath("draft.map");
    req.project.assetRoots = {dir.filePath("elsewhere")};
    req.toolDirectory = MOCK_DIR;
    ASSERT_TRUE(writeFile(req.project.map, header + "}\n"));
    MapDraft draft(MapDocument::read(req.project.map).value(), req.project.map);
    ASSERT_TRUE(draft.addBox({0,0,0},{16,16,16},"GRID"));
    auto files = convertBrushesToMdl(draft, BrushScene::build(draft), {{0,0}}, dir.path(), "sample", false, grid);
    ASSERT_TRUE(files);
    req.draft = BuildMapRevision::capture(draft);
    req.single = Stage::CSG;
    MockAdapter mock;
    const auto csg = build(req, mock);
    ASSERT_EQ(csg.status, "succeeded");
    EXPECT_FALSE(QFileInfo::exists(csg.directory + "/package"));
    req.single = Stage::BSP;
    req.seedDirectory = csg.directory;
    req.programs[Stage::BSP] = dir.filePath("missing.exe");
    const auto failed = build(req, mock);
    EXPECT_EQ(failed.status, "failed");
    EXPECT_FALSE(QFileInfo::exists(failed.directory + "/package"));
    EXPECT_TRUE(mdl::open(files.value().first()));
    req.programs.clear();
    const auto bsp = build(req, mock);
    ASSERT_EQ(bsp.status, "succeeded");
    EXPECT_TRUE(mdl::open(bsp.directory + "/package/models/gams/sample.mdl"));
}
TEST(BrushMdl, RejectsMissingMaterialUnsafeNameAndStaleSelectionWithoutPartialWrites) {
    QTemporaryDir dir;
    MapDraft draft(MapDocument::parse(header + "}\n").value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "GRID"));
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "MISSING"));
    const auto scene = BrushScene::build(draft);
    const BrushKeys keys{{0, 0}, {0, 1}};
    const auto rev = draft.revision();
    EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "../outside", true, grid));
    EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "valid", true,
                                     [](const QString& key) { return key == "GRID" ? grid(key) : QImage{}; }));
    EXPECT_EQ(draft.revision(), rev);
    EXPECT_FALSE(QFileInfo::exists(dir.filePath("models/gams/valid_001.mdl")));
    ASSERT_TRUE(draft.paintBrush(0, 1, "GRID"));
    EXPECT_FALSE(convertBrushesToMdl(draft, scene, keys, dir.path(), "valid", true, grid));
}
TEST(BrushMdl, RightClickConvertsInProjectWithoutTouchingSource) {
    QTemporaryDir dir;
    Project project;
    project.root = dir.path();
    project.map = dir.filePath("test.map");
    project.wads = {dir.filePath("grid.wad")};
    ASSERT_TRUE(QFile::copy(gridWad, project.wads.first()));
    const auto original = header + "\"wad\" \"grid.wad\"\n}\n";
    ASSERT_TRUE(writeFile(project.map, original));
    Window window;
    window.show();
    ASSERT_TRUE(window.createProject(project));
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor->hasMaterial("GRID"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-48, -48, 0}, {48, 48, 96}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    QApplication::processEvents();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    auto* menu = editor->findChild<QMenu*>("selectionContextMenu");
    ASSERT_TRUE(menu);
    auto* convert = menu->findChild<QAction*>("convertBrushesToMdl");
    ASSERT_TRUE(convert && convert->isEnabled());
    menu->hide();
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto close = qScopeGuard([&] {
            if (dialog->isVisible())
                dialog->reject();
        });
        ASSERT_EQ(dialog->objectName(), "brushMdlDialog");
        dialog->findChild<QLineEdit*>("brushMdlName")->setText("lamp");
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        EXPECT_EQ(dialog->result(), QDialog::Accepted);
    });
    convert->trigger();
    EXPECT_EQ(draft.firstValue(draft.entityIdAt(1), "model"), "models/gams/lamp.mdl");
    ASSERT_TRUE(mdl::open(dir.filePath("models/gams/lamp.mdl")));
    QApplication::processEvents();
    QTest::mouseClick(camera, Qt::LeftButton, {}, camera->rect().center());
    EXPECT_EQ(editor->selectedEntity(), draft.entityIdAt(1));
    editor->undo(false);
    EXPECT_EQ(editor->brushScene().brushes.size(), 1);
    EXPECT_TRUE(QFileInfo::exists(dir.filePath("models/gams/lamp.mdl")));
    EXPECT_EQ(MapDocument::read(project.map).value().originalBytes(), original);
}
} // namespace
} // namespace gams
