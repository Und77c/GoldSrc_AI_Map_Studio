#include "apps/desktop/map_editor.h"
#include "apps/desktop/shape_library_dialog.h"
#include "core/map_core/freehand.h"
#include <QLabel>
#include "apps/desktop/entity_studio.h"
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QListWidget>
#include <QScopeGuard>
#include <QSemaphore>
#include <QtConcurrentRun>
#include <QTimer>
#include <QTemporaryDir>
#include <QTest>
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>

namespace gams {
namespace {
const QByteArray world = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n";

TEST(ShapeLibrary, TerrainRerollsKeepSeamsFootprintMaterialsAndSavedSource) {
    MapDraft draft(MapDocument::parse(world).value());
    FreehandStroke stroke;
    stroke.points = {{0, 0}, {100, 20}, {200, 0}};
    stroke.terrain = StrokeTerrain::Mountain;
    stroke.width = 96;
    stroke.depth = 24;
    stroke.integerPoints = true;
    ASSERT_TRUE(draft.addFreehand(stroke, "MUD", false, .5));
    BrushKeys keys;
    const auto& brushes = draft.document().entities().first().brushes;
    for (int i = 0; i < brushes.size(); ++i)
        keys.insert({0, i});
    auto bytes = draft.document().originalBytes();
    const auto texture = brushes.first().faces.last().texture;
    bytes.replace(texture.begin, texture.end - texture.begin, "WETMUD");
    MapDraft painted(MapDocument::parse(bytes).value());
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    ASSERT_TRUE(library.save("泥地", painted, keys, "terrain"));
    const auto original = library.load("泥地", "terrain");
    ASSERT_TRUE(original && original.value().canVaryTerrain());
    const auto first = original.value().terrainVariation(13);
    const auto second = original.value().terrainVariation(31);
    ASSERT_TRUE(first && second);
    EXPECT_NE(first.value().bytes(), second.value().bytes());
    EXPECT_EQ(first.value().bytes(), original.value().terrainVariation(13).value().bytes());
    EXPECT_EQ(original.value().bytes(), library.readEntry("泥地", "terrain").value());
    EXPECT_EQ(library.savedNames("terrain").size(), 1);
    BrushScene before, after;
    original.value().appendPreview(before);
    second.value().appendPreview(after);
    ASSERT_EQ(before.brushes.size(), after.brushes.size());
    EXPECT_LT((original.value().center() - second.value().center()).length(), .001);
    QMap<QPair<int, int>, float> heights;
    int changed = 0, shared = 0;
    for (int i = 0; i < before.brushes.size(); ++i) {
        const auto& a = before.brushes[i];
        const auto& b = after.brushes[i];
        EXPECT_NEAR(a.low.z(), b.low.z(), .001);
        for (int j = 0; j < a.faces.size(); ++j) {
            const auto& face = a.faces[j];
            const auto& varied = b.faces[j];
            EXPECT_EQ(face.texture, varied.texture);
            EXPECT_EQ(face.u, varied.u);
            EXPECT_EQ(face.v, varied.v);
            if (face.inward.z() >= 0)
                continue;
            for (auto point : face.vertices) {
                auto nearest =
                    std::min_element(varied.vertices.begin(), varied.vertices.end(), [&](auto l, auto r) {
                        return std::hypot(l.x() - point.x(), l.y() - point.y()) <
                               std::hypot(r.x() - point.x(), r.y() - point.y());
                    });
                ASSERT_NE(nearest, varied.vertices.end());
                EXPECT_NEAR(nearest->x(), point.x(), .001);
                EXPECT_NEAR(nearest->y(), point.y(), .001);
                if (std::abs(nearest->z() - point.z()) > .01)
                    ++changed;
                const auto xy = qMakePair(qRound(point.x()), qRound(point.y()));
                if (heights.contains(xy)) {
                    ++shared;
                    EXPECT_NEAR(heights.value(xy), nearest->z(), .001);
                }
                heights.insert(xy, nearest->z());
            }
        }
    }
    EXPECT_GT(changed, 0);
    EXPECT_GT(shared, 0);
    std::stop_source stopped;
    stopped.request_stop();
    EXPECT_FALSE(original.value().terrainVariation(17, stopped.get_token()));
}

TEST(ShapeLibrary, RerollButtonPlacesLatestPreviewAndReopeningRestoresTemplate) {
    QTemporaryDir temp;
    ShapeLibrary library(QDir(temp.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addPrimitive(BrushPrimitive::Mountain, {0, 0, 0}, {256, 128, 24}, 2, 4, "MUD"));
    BrushKeys keys;
    for (int i = 0; i < draft.document().entities().first().brushes.size(); ++i)
        keys.insert({0, i});
    ASSERT_TRUE(library.save("mud", draft, keys, "terrain"));
    ASSERT_TRUE(draft.addBox({300, 0, 0}, {320, 20, 20}, "STONE"));
    ASSERT_TRUE(library.save("box", draft, {{0, int(keys.size())}}, "terrain"));
    const auto saved = library.readEntry("mud", "terrain").value();
    QDialog parent;
    for (bool vary : {true, false}) {
        QTimer::singleShot(0, &parent, [&, vary] {
            auto* dialog = parent.findChild<QDialog*>();
            auto close = qScopeGuard([&] { dialog->reject(); });
            auto* list = dialog->findChild<QListWidget*>();
            auto* reroll = dialog->findChild<QPushButton*>("rerollLibraryShape");
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            auto* preview = dialog->findChild<QLabel*>("shapePreview");
            list->setCurrentItem(list->findItems("box", Qt::MatchExactly).first());
            ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
            EXPECT_FALSE(reroll->isVisible());
            list->setCurrentItem(list->findItems("mud", Qt::MatchExactly).first());
            ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
            ASSERT_TRUE(reroll->isVisible());
            if (vary)
                for (int i = 0; i < 2; ++i) {
                    const auto previous = preview->pixmap().toImage();
                    reroll->click();
                    EXPECT_FALSE(place->isEnabled());
                    ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
                    EXPECT_NE(preview->pixmap().toImage(), previous);
                }
            close.dismiss();
            place->click();
        });
        const auto chosen = chooseLibraryShape(&parent, library, {});
        ASSERT_TRUE(chosen);
        EXPECT_EQ(chosen->bytes() == saved, !vary);
        EXPECT_EQ(library.readEntry("mud", "terrain").value(), saved);
        MapDraft dest(MapDocument::parse(world).value());
        ASSERT_TRUE(chosen->paste(dest, {64, 16, 8}));
        BrushScene preview;
        chosen->appendPreview(preview);
        const auto placed = BrushScene::build(dest);
        ASSERT_EQ(placed.brushes.size(), preview.brushes.size());
        for (int i = 0; i < placed.brushes.size(); ++i)
            EXPECT_NEAR(placed.brushes[i].high.z(), preview.brushes[i].high.z() + 8, .001);
        ASSERT_TRUE(dest.undo());
        EXPECT_EQ(dest.document().originalBytes(), world);
    }
}

TEST(ShapeLibrary, EveryTerrainPresetCanBePlacedAndUndone) {
    const auto names = ShapeLibrary::terrainNames();
    ASSERT_GE(names.size(), 6);
    QSet<QByteArray> distinct;
    MapDraft dest(MapDocument::parse(world).value());
    for (int i = 0; i < names.size(); ++i) {
        SCOPED_TRACE(names[i].toStdString());
        const auto shape = ShapeLibrary::terrain(i);
        ASSERT_TRUE(shape) << shape.error().message.toStdString();
        distinct.insert(shape.value().bytes());
        const auto placed = shape.value().paste(dest, {32, -48, 16});
        ASSERT_TRUE(placed) << placed.error().message.toStdString();
        EXPECT_EQ(placed.value().size(), shape.value().previewKeys().size());
        ASSERT_TRUE(dest.undo());
        EXPECT_EQ(dest.document().originalBytes(), world);
    }
    EXPECT_EQ(distinct.size(), names.size());
    EXPECT_FALSE(ShapeLibrary::terrain(-1));
}

TEST(ShapeLibrary, SharedBrushSourceRetainsGeometryValidationAndCanStop) {
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    auto bytes = draft.document().originalBytes();
    std::stop_source stop;
    stop.request_stop();
    auto cancelled = BrushClipboard::read(bytes, stop.get_token());
    ASSERT_FALSE(cancelled);
    EXPECT_EQ(cancelled.error().code, "shape.cancelled");
    const auto face = draft.document().entities().first().brushes.first().faces.first().span;
    bytes.remove(face.begin, face.end - face.begin);
    ASSERT_TRUE(MapDocument::parse(bytes));
    EXPECT_FALSE(BrushClipboard::read(bytes));
}

TEST(ShapeLibrary, ReopenedLibraryRetainsOnlySelectedBrushesAndOwnerFields) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QDir folder(dir.filePath("library"));
    {
        ShapeLibrary library(folder);
        MapDraft seed(MapDocument::parse(world).value());
        ASSERT_TRUE(seed.addBox({0, 0, 32}, {96, 48, 40}, "WOOD"));
        ASSERT_TRUE(seed.addBox({0, 0, 0}, {8, 8, 32}, "METAL"));
        auto bytes = seed.document().originalBytes();
        bytes += "{\n\"classname\" \"func_wall\"\n\"targetname\" \"leg\"\n" +
                 seed.document().view(seed.document().entities()[0].brushes[1].span).toByteArray() + "\n}\n";
        MapDraft source(MapDocument::parse(bytes).value());
        ASSERT_TRUE(library.save("桌子", source, {{0, 0}, {1, 0}}));
        EXPECT_FALSE(library.save("桌子", source, {{0, 1}}));
        EXPECT_FALSE(library.save("../outside", source, {{0, 1}}));
        EXPECT_FALSE(library.save("empty", source, {}));
        EXPECT_EQ(source.document().originalBytes(), bytes);
    }
    ShapeLibrary reopened(folder);
    EXPECT_EQ(reopened.savedNames(), QStringList{"桌子"});
    auto shape = reopened.load("桌子");
    ASSERT_TRUE(shape);
    MapDraft dest(MapDocument::parse(world).value());
    ASSERT_TRUE(shape.value().paste(dest, {128, 0, 0}));
    auto scene = BrushScene::build(dest);
    ASSERT_EQ(scene.brushes.size(), 2);
    EXPECT_EQ(scene.brushes[0].low, QVector3D(128, 0, 32));
    EXPECT_EQ(scene.brushes[1].low, QVector3D(128, 0, 0));
    EXPECT_EQ(scene.brushes[0].faces.first().texture, "WOOD");
    EXPECT_EQ(scene.brushes[1].faces.first().texture, "METAL");
    EXPECT_EQ(dest.firstValue(dest.entityIdAt(1), "targetname"), "leg");
    QFile broken(folder.filePath("shape-broken.gshape"));
    ASSERT_TRUE(broken.open(QIODevice::WriteOnly));
    broken.write("invalid");
    broken.close();
    EXPECT_FALSE(reopened.load("broken"));
    EXPECT_TRUE(reopened.load("桌子"));
}

TEST(ShapeLibrary, CategoriesKeepLegacyFilesAndIsolateSameNames) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const ShapeLibrary library(QDir(dir.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    auto legacy = BrushClipboard::capture(draft, {{0, 0}});
    ASSERT_TRUE(legacy);
    QFile original(dir.filePath("shape-样件.gshape"));
    ASSERT_TRUE(original.open(QIODevice::WriteOnly));
    ASSERT_EQ(original.write(legacy.value().bytes()), legacy.value().bytes().size());
    original.close();
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "METAL"));
    ASSERT_TRUE(library.save("样件", draft, {{0, 1}}, "terrain"));
    ASSERT_TRUE(library.save("样件", draft, {{0, 1}}, "user-庭院"));
    EXPECT_FALSE(library.save("样件", draft, {{0, 0}}, "user-庭院"));
    EXPECT_FALSE(library.save("样件", draft, {{0, 0}}, "user-../庭院"));
    EXPECT_FALSE(library.save("样件", draft, {{0, 0}}, "user-"));
    const ShapeLibrary reopened(QDir(dir.path()));
    const auto categories = reopened.categories();
    EXPECT_TRUE(std::any_of(categories.begin(), categories.end(), [](const ShapeCategory& c) {
        return c.id == "user-庭院" && c.label == "庭院";
    }));
    EXPECT_TRUE(reopened.savedNames("vehicles").isEmpty());
    EXPECT_EQ(reopened.savedNames(), QStringList{"样件"});
    EXPECT_EQ(reopened.savedNames("terrain"), QStringList{"样件"});
    EXPECT_EQ(reopened.savedNames("user-庭院"), QStringList{"样件"});
    auto old = reopened.load("样件");
    auto saved = reopened.load("样件", "user-庭院");
    ASSERT_TRUE(old && saved);
    EXPECT_EQ(old.value().bytes(), legacy.value().bytes());
    EXPECT_NE(saved.value().bytes(), old.value().bytes());
}

TEST(ShapeLibrary, RevisitingReusesPreviewAndSameSizeReplacementRefreshesPlacedShape) {
    QTemporaryDir dir;
    ShapeLibrary library(QDir(dir.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    ASSERT_TRUE(library.save("sample", draft, {{0, 0}}, "vehicles"));
    QDialog parent;
    QTimer::singleShot(0, [&] {
        auto* dialog = parent.findChild<QDialog*>();
        ASSERT_TRUE(dialog);
        auto rejectOnFailure = qScopeGuard([&] { dialog->reject(); });
        auto* categories = dialog->findChild<QComboBox*>("browseShapeCategory");
        auto* preview = dialog->findChild<QLabel*>("shapePreview");
        auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
        ASSERT_TRUE(categories && preview && place);
        const int row = categories->findData("vehicles");
        const int empty = categories->findData("furniture");
        auto revisit = [&] {
            categories->setCurrentIndex(empty);
            categories->setCurrentIndex(row);
        };
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        ASSERT_FALSE(preview->pixmap().isNull());
        const auto key = preview->pixmap().cacheKey();
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        EXPECT_EQ(preview->pixmap().cacheKey(), key);
        const auto bytes = library.readEntry("sample", "vehicles");
        ASSERT_TRUE(bytes);
        auto changed = bytes.value();
        changed.replace("WOOD", "IRON");
        ASSERT_NE(changed, bytes.value());
        QFile file(dir.filePath("category-vehicles/shape-sample.gshape"));
        auto replace = [&](const QByteArray& data) {
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            const bool ok = file.write(data) == data.size() && file.flush();
            file.close();
            return ok;
        };
        ASSERT_TRUE(replace(changed));
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        EXPECT_NE(preview->pixmap().cacheKey(), key);
        ASSERT_TRUE(replace("broken"));
        revisit();
        auto* status = dialog->findChild<QLabel*>("shapePreviewStatus");
        ASSERT_TRUE(status);
        ASSERT_TRUE(QTest::qWaitFor([&] { return status->text() != uiText("正在载入预览…"); }));
        EXPECT_FALSE(place->isEnabled());
        EXPECT_TRUE(preview->pixmap().isNull());
        ASSERT_TRUE(replace(changed));
        revisit();
        ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
        rejectOnFailure.dismiss();
        place->click();
    });
    auto selected = chooseLibraryShape(&parent, library, {});
    ASSERT_TRUE(selected);
    EXPECT_TRUE(selected->bytes().contains("IRON"));
    EXPECT_FALSE(selected->bytes().contains("WOOD"));
}

TEST(ShapeLibrary, PendingPreviewAllowsCancelAndDoubleClickPlacesOnlyCurrentSelection) {
    QTemporaryDir dir;
    const ShapeLibrary library(QDir(dir.path()));
    MapDraft draft(MapDocument::parse(world).value());
    ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "IRON"));
    ASSERT_TRUE(library.save("a", draft, {{0, 0}}, "vehicles"));
    ASSERT_TRUE(library.save("b", draft, {{0, 1}}, "vehicles"));

    // Hold the executor so pending, superseded and closed requests are deterministic.
    auto* pool = QThreadPool::globalInstance();
    const int limit = pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    QSemaphore release;
    auto blocked = QtConcurrent::run(pool, [&] { release.acquire(); });
    auto cleanup = qScopeGuard([&] {
        release.release();
        blocked.waitForFinished();
        pool->setMaxThreadCount(limit);
    });
    QDialog parent;
    for (bool close : {true, false}) {
        QTimer::singleShot(0, &parent, [&, close] {
            auto* dialog = parent.findChild<QDialog*>();
            ASSERT_TRUE(dialog);
            auto rejectOnFailure = qScopeGuard([&] { dialog->reject(); });
            auto* categories = dialog->findChild<QComboBox*>("browseShapeCategory");
            auto* list = dialog->findChild<QListWidget*>();
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            ASSERT_TRUE(categories && list && place);
            categories->setCurrentIndex(categories->findData("vehicles"));
            ASSERT_EQ(list->count(), 2);
            list->itemDoubleClicked(list->currentItem());
            list->setCurrentRow(1);
            EXPECT_FALSE(place->isEnabled());
            if (close) return;
            release.release();
            ASSERT_TRUE(QTest::qWaitFor([&] { return place->isEnabled(); }));
            ASSERT_TRUE(dialog->isVisible()); // The double click was for row zero.
            list->setCurrentRow(0);
            list->setCurrentRow(1);
            list->itemDoubleClicked(list->currentItem());
            // Bound the test if deferred placement fails.
            QTimer::singleShot(5000, dialog, &QDialog::reject);
            rejectOnFailure.dismiss();
        });
        const auto result = chooseLibraryShape(&parent, library, {});
        if (close) EXPECT_FALSE(result);
        else {
            ASSERT_TRUE(result);
            EXPECT_TRUE(result->bytes().contains("IRON"));
            EXPECT_FALSE(result->bytes().contains("WOOD"));
        }
    }
}

TEST(ShapeLibrary, PanelSavesSelectionReopensPreviewsCancelsAndPlacesCopy) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QDir folder(temp.filePath("shape-library"));
    const QString name = "桌椅", custom = "客厅";
    const auto customDir = folder.filePath("category-user-" + custom);
    const auto file = "shape-" + name + ".gshape";
    QFile map(temp.filePath("test.map"));
    ASSERT_TRUE(map.open(QIODevice::WriteOnly));
    ASSERT_EQ(map.write(world), world.size());
    map.close();
    EntityStudio studio;
    MapEditor editor(studio, nullptr, folder.absolutePath());
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(map.fileName()));
    editor.resize(1100, 760);
    editor.show();
    QApplication::processEvents();
    auto& draft = *studio.activeDraft();
    ASSERT_TRUE(draft.addBox({-32, -32, 0}, {32, 32, 32}, "WOOD"));
    studio.refreshDraft();
    editor.frame();
    auto* top = editor.findChild<QWidget*>("topView");
    auto* open = editor.findChild<QPushButton*>("openShapeLibrary");
    ASSERT_TRUE(top && open);
    const auto center = top->rect().center();
    QTest::mouseClick(top, Qt::LeftButton, {}, center);
    const auto before = draft.document().originalBytes();
    ASSERT_TRUE(open->isEnabled());
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto screenshot = qEnvironmentVariable("GAMS_SHAPE_LIBRARY_SCREENSHOT");
        if (!screenshot.isEmpty()) EXPECT_TRUE(dialog->grab().save(screenshot));
        auto* save = dialog->findChild<QPushButton*>("saveLibrarySelection");
        EXPECT_TRUE(save && save->isEnabled());
        if (save && save->isEnabled()) {
          for (bool create : {false, true}) {
            QTimer::singleShot(0, [&, create] {
                auto* input = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ASSERT_TRUE(input);
                input->findChild<QLineEdit*>("shapeName")->setText(name);
                auto* category = input->findChild<QComboBox*>("saveShapeCategory");
                if (create) category->setEditText(custom);
                else category->setCurrentIndex(category->findData("furniture"));
                input->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
                if (input->isVisible()) { input->reject(); FAIL() << "Save failed"; }
            });
            save->click();
            auto* browse = dialog->findChild<QComboBox*>("browseShapeCategory");
            EXPECT_EQ(browse->currentData().toString(), create ? "user-" + custom : "furniture");
            ASSERT_TRUE(dialog->findChild<QListWidget*>()->currentItem());
            EXPECT_EQ(dialog->findChild<QListWidget*>()->currentItem()->text(), name);
          }
        }
        dialog->reject();
    });
    open->click();
    ASSERT_TRUE(QFileInfo::exists(QDir(customDir).filePath(file)));
    ASSERT_TRUE(QFileInfo::exists(folder.filePath("category-furniture/" + file)));
    ASSERT_EQ(draft.document().originalBytes(), before);
    for (bool cancel : {true, false}) {
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto* category = dialog->findChild<QComboBox*>("browseShapeCategory");
            auto* list = dialog->findChild<QListWidget*>();
            EXPECT_EQ(category->currentData().toString(), "terrain");
            EXPECT_GE(list->count(), ShapeLibrary::terrainNames().size());
            category->setCurrentIndex(category->findData(cancel ? "furniture" : "user-" + custom));
            const auto items = list->findItems(name, Qt::MatchExactly);
            if (items.isEmpty()) { dialog->reject(); FAIL() << "Saved entry missing"; }
            list->setCurrentItem(items.first());
            auto* place = dialog->findChild<QPushButton*>("placeLibraryShape");
            if (!QTest::qWaitFor([&] { return place->isEnabled(); })) {
                dialog->reject();
                FAIL() << "Cannot place saved entry";
            }
            place->click();
        });
        open->click();
        const auto target = center + QPoint(64, 32);
        QTest::mouseMove(top, target);
        EXPECT_EQ(draft.document().originalBytes(), before);
        if (cancel) QTest::keyClick(top, Qt::Key_Escape);
        else QTest::mouseClick(top, Qt::LeftButton, {}, target);
    }
    EXPECT_EQ(BrushScene::build(draft).brushes.size(), 2);
    editor.undo(false);
    EXPECT_EQ(draft.document().originalBytes(), before);
}
} // namespace
} // namespace gams
