#include "apps/desktop/entity_library.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "core/map_core/entity_link.h"
#include "core/spr_core/sprite.h"
#include "core/wad_core/archive.h"
#include <QComboBox>
#include <QDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <gtest/gtest.h>
#include <map>

namespace gams {
namespace {
const QByteArray world = "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n";

TEST(EntityLibrary, ExportsAllDigitsWithMatchingPixelsAndNeverReplacesFiles) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto folder = exportKitAssets(QDir(tmp.path()));
    ASSERT_TRUE(folder) << folder.error().message.toStdString();
    EXPECT_FALSE(exportKitAssets(QDir(tmp.path())));
    const auto wad = wad::Archive::open(folder.value() + "/gams_kz.wad");
    ASSERT_TRUE(wad);
    ASSERT_EQ(wad.value().entries().size(), 13);
    QSet<QByteArray> hashes;
    for (int n = 0; n < 10; ++n) {
        EXPECT_EQ(wad.value().entries()[n].name, "GAMS_" + QString::number(n));
        auto bitmap = wad.value().image(n, 0);
        ASSERT_TRUE(bitmap);
        const auto sprite = spr::open(folder.value() + "/sprites/gams/" + QString::number(n) + ".spr");
        ASSERT_TRUE(sprite);
        ASSERT_EQ(sprite.value().frames.size(), 1);
        EXPECT_EQ(sprite.value().image(0).convertToFormat(QImage::Format_RGB32), kitSymbol(n));
        EXPECT_EQ(bitmap.value().convertToFormat(QImage::Format_RGB32), kitSymbol(n));
        hashes.insert(wad.value().entryHash(n));
    }
    EXPECT_EQ(hashes.size(), 10);
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!out.isEmpty() && !QDir(out).exists("GAMS-KZ"))
        EXPECT_TRUE(exportKitAssets(QDir(out)));
}

TEST(EntityLibrary, ComponentsSharePortsAndMixedSelectionRoundTripsWithoutCrossWiring) {
    MapDraft draft(MapDocument::parse(world).value());
    BrushKeys brushes;
    QSet<int> points;
    for (auto kind : {EntityKit::Buttons, EntityKit::Controller, EntityKit::Display}) {
        const auto kit = prepareKit(draft.document(), {kind, "race", true});
        ASSERT_TRUE(kit) << kit.error().message.toStdString();
        EXPECT_EQ(kit.value().prefix, "race");
        auto result = kit.value().clip.pasteSeries(draft, {1, {16, 32, 48}});
        ASSERT_TRUE(result) << result.error().message.toStdString();
        brushes.unite(result.value().brushes);
        points.unite(result.value().points);
    }
    EXPECT_EQ(brushes.size(), 3);
    EXPECT_GT(points.size(), 150);
    const auto saved = captureKit(draft, brushes, points);
    ASSERT_TRUE(saved);
    EXPECT_FALSE(BrushClipboard::read(saved.value().bytes()));
    const auto duplicate = prepareKit(draft.document(), {EntityKit::Timer, "race"});
    ASSERT_TRUE(duplicate);
    EXPECT_EQ(duplicate.value().prefix, "race_2");
    const auto kit = prepareKit(draft.document(), {EntityKit::Saved, "team"}, saved.value().bytes());
    ASSERT_TRUE(kit);
    const auto bytes = kit.value().clip.bytes();
    EXPECT_TRUE(bytes.contains("\"team_race_stop\" \"0\""));
    EXPECT_TRUE(bytes.contains("\"m_iszNewTarget\" \"team_race_step\""));
    EXPECT_TRUE(bytes.contains("\"target\" \"team_race_start\""));
    EXPECT_TRUE(bytes.contains("\"targetname\" \"team_race_d1_8\""));
    EXPECT_TRUE(bytes.contains("\"origin\" \"64 30 144\""));
    EXPECT_EQ(bytes.count("\"env_sprite\""), 42);
    const auto before = draft.document().originalBytes();
    auto result = kit.value().clip.pasteSeries(draft, {1, {256, 0, 0}});
    ASSERT_TRUE(result);
    EXPECT_EQ(result.value().points.size(), points.size());
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(draft.document().originalBytes(), before);
}

TEST(EntityLibrary, CustomResourcesHealingAndMalformedFragments) {
    auto doc = MapDocument::parse(world).value();
    const auto heal = prepareKit(doc, {EntityKit::Healing, "pad", false, {}, 100});
    ASSERT_TRUE(heal);
    EXPECT_EQ(heal.value().clip.previewKeys().size(), 2);
    EXPECT_TRUE(heal.value().clip.bytes().contains("\"dmg\" \"-100\""));
    EXPECT_TRUE(heal.value().clip.bytes().contains("\"target\" \"pad_heal\""));
    EXPECT_TRUE(heal.value().clip.bytes().contains("\"targetname\" \"pad_heal\""));
    auto custom = prepareKit(doc, {EntityKit::Display, "k", true, "sprites/blue/x#.spr"});
    ASSERT_TRUE(custom);
    EXPECT_TRUE(custom.value().clip.bytes().contains("sprites/blue/x9.spr"));
    EXPECT_EQ(custom.value().clip.previewPoints().size(), 42);
    auto texture = prepareKit(doc, {EntityKit::Display, "k", false, "NUMBER#"});
    ASSERT_TRUE(texture);
    EXPECT_EQ(texture.value().clip.previewKeys().size(), 42);
    EXPECT_TRUE(texture.value().clip.bytes().contains(" NUMBER9 "));
    EXPECT_FALSE(prepareKit(doc, {EntityKit::Display, "k", true, "sprites/../#.spr"}));
    EXPECT_FALSE(prepareKit(doc, {EntityKit::Display, "k", false, "NUMBER"}));
    EXPECT_FALSE(prepareKit(doc, {EntityKit::Display, "\""}));
    EXPECT_FALSE(BrushClipboard::readAssembly(world + "{\n\"classname\" \"light\"\n}\n"));
    EXPECT_FALSE(BrushClipboard::readAssembly(
        world + "{\n\"classname\" \"light\"\n\"origin\" \"0 0 0\"\n\"model\" \"*1\"\n}\n"));
    auto saved = prepareKit(
        doc, {EntityKit::Saved, "a"},
        world + "{\n\"classname\" \"multi_manager\"\n\"origin\" \"0 0 0\"\n\"targetname\" \"switch\"\n"
                "\"lamp#1\" \"1\"\n\"external\" \"2\"\n}\n"
                "{\n\"classname\" \"light\"\n\"origin\" \"1 1 1\"\n\"targetname\" \"lamp\"\n}\n");
    ASSERT_TRUE(saved);
    EXPECT_TRUE(saved.value().clip.bytes().contains("\"a_lamp#1\" \"1\""));
    EXPECT_TRUE(saved.value().clip.bytes().contains("\"external\" \"2\""));
}

TEST(EntityLibrary, BothMapFormatsKeepDigitsAlignedAndSecondSetHasIndependentNames) {
    for (const auto& source : {world, QByteArray("{\n\"classname\" \"worldspawn\"\n}\n")}) {
        MapDraft draft(MapDocument::parse(source).value());
        auto kit = prepareKit(draft.document(), {});
        ASSERT_TRUE(kit);
        const auto result = kit.value().clip.pasteSeries(draft, {1, {19, 73, 27}});
        ASSERT_TRUE(result) << result.error().message.toStdString();
        EXPECT_EQ(result.value().brushes.size(), 45);
        EXPECT_EQ(result.value().points.size(), 200);
        const auto& doc = draft.document();
        int panels = 0;
        for (int row = 1; row < doc.entities().size(); ++row) {
            const auto id = draft.entityIdAt(row);
            if (draft.firstValue(id, "classname") != "func_wall_toggle")
                continue;
            ++panels;
            const auto& brush = doc.entities()[row].brushes.first();
            const auto digit = draft.firstValue(id, "targetname").right(1);
            bool front = false;
            for (const auto& face : brush.faces) {
                EXPECT_EQ(doc.view(face.texture).toByteArray(), "GAMS_" + digit.toLatin1());
                if (!std::all_of(face.points.begin(), face.points.end(),
                                 [](const auto& p) { return p[1] == 69; }))
                    continue;
                front = true;
                for (const auto& p : face.points) {
                    EXPECT_NEAR(std::remainder(p[0] / face.scale[0] + face.shift[0], 32.), 0., .001);
                    EXPECT_NEAR(std::remainder(-p[2] / face.scale[1] + face.shift[1], 64.), 0., .001);
                }
            }
            EXPECT_TRUE(front);
        }
        EXPECT_EQ(panels, 42);
        auto second = prepareKit(draft.document(), {EntityKit::Timer, "kz", true});
        ASSERT_TRUE(second);
        EXPECT_EQ(second.value().prefix, "kz_2");
        ASSERT_TRUE(second.value().clip.pasteSeries(draft, {1, {512, 0, 0}}));
        EXPECT_TRUE(draft.document().originalBytes().contains("\"target\" \"kz_2_d1_9\""));
        ASSERT_TRUE(draft.undo());
        EXPECT_FALSE(draft.document().originalBytes().contains("kz_2_"));
        ASSERT_TRUE(draft.undo());
        EXPECT_EQ(draft.document().originalBytes(), source);
    }
}

// Drive only the emitted MAP connections in integer milliseconds. This is not a game runtime.
TEST(EntityLibrary, BothDisplaysCountCarryStopRestartAndResetWithOneVisibleDigitPerPlace) {
    const auto doc = MapDocument::parse(world).value();
    for (bool sprites : {false, true}) {
        const auto kit = prepareKit(doc, {EntityKit::Timer, "kz", sprites});
        ASSERT_TRUE(kit) << kit.error().message.toStdString();
        MapDraft d(MapDocument::parse(kit.value().clip.bytes()).value());
        QHash<QString, QList<int>> names;
        QHash<int, QString> targets;
        QHash<int, int> counters;
        QHash<QString, bool> visible;
        auto field = [&](int id, QString key) { return d.firstValue(id, key); };
        for (int row = 1; row < d.document().entities().size(); ++row) {
            const int id = d.entityIdAt(row);
            const auto name = field(id, "targetname");
            names[name].append(id);
            targets[id] = field(id, "target");
            if (field(id, "classname") == (sprites ? "env_sprite" : "func_wall_toggle"))
                visible[name] = field(id, "spawnflags") == (sprites ? "1" : "0");
        }
        ASSERT_EQ(visible.size(), 42);
        int now = 0;
        std::multimap<int, QPair<QString, int>> queue;
        auto fire = [&](QString event, int delay = 0, int value = 1) {
            if (!event.isEmpty())
                queue.emplace(now + delay, qMakePair(event, value));
        };
        auto advance = [&](int ms) {
            const int end = now + ms;
            int steps = 0;
            while (!queue.empty() && queue.begin()->first <= end) {
                ASSERT_LT(++steps, 50000);
                now = queue.begin()->first;
                const auto [event, value] = queue.begin()->second;
                queue.erase(queue.begin());
                ASSERT_TRUE(names.contains(event)) << event.toStdString();
                for (int id : names.value(event)) {
                    const auto type = field(id, "classname");
                    const auto target = targets[id];
                    if (type == "func_button")
                        fire(target);
                    else if (type == "trigger_changetarget") {
                        ASSERT_EQ(names.value(target).size(), 1);
                        targets[names.value(target).first()] = field(id, "m_iszNewTarget");
                    } else if (type == "trigger_relay")
                        fire(target, qRound(1000 * field(id, "delay").toDouble()),
                             field(id, "triggerstate").toInt());
                    else if (type == "multi_manager") {
                        for (const auto& output : managerOutputs(d, id))
                            fire(output.target, qRound(1000 * output.delay.toDouble()));
                    } else if (type == "game_counter_set")
                        fire(target, 0, -1);
                    else if (type == "game_counter") {
                        if (value == -1)
                            counters[id] = 0;
                        else if (++counters[id] == field(id, "health").toInt())
                            fire(target);
                    } else {
                        ASSERT_TRUE(visible.contains(event));
                        visible[event] = value == 1;
                    }
                }
            }
            now = end;
        };
        auto display = [&] {
            QString text;
            for (int i = 4; i >= 0; --i)
                for (int n = 0; n < 10; ++n)
                    if (visible.value(QString("kz_d%1_%2").arg(i).arg(n)))
                        text += QString::number(n);
            return text;
        };
        EXPECT_EQ(display(), "00000");
        fire("kz_start_button");
        advance(920);
        EXPECT_EQ(display(), "00009");
        advance(100);
        EXPECT_EQ(display(), "00010");
        advance(59000);
        EXPECT_EQ(display(), "01000");
        fire("kz_stop_button");
        advance(1000);
        EXPECT_EQ(display(), "01000");
        EXPECT_TRUE(queue.empty());
        fire("kz_start_button");
        advance(320);
        EXPECT_EQ(display(), "00003");
        fire("kz_reset_button");
        advance(500);
        EXPECT_EQ(display(), "00000");
        EXPECT_TRUE(queue.empty());
    }
}

TEST(EntityLibrary, PanelPlacesOnGridCancelsAndSavesCurrentSelection) {
    QTemporaryDir tmp;
    QFile file(tmp.filePath("empty.map"));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(world);
    file.close();
    EntityStudio studio;
    MapEditor editor(studio, nullptr, tmp.path());
    studio.documentChanged = [&] { editor.refresh(); };
    ASSERT_TRUE(studio.openMap(file.fileName()));
    editor.resize(1160, 760);
    editor.show();
    QApplication::processEvents();
    auto& draft = *studio.activeDraft();
    auto* top = editor.findChild<QWidget*>("topView");
    auto* open = editor.findChild<QPushButton*>("openEntityLibrary");
    ASSERT_TRUE(top && open && open->isEnabled());
    const auto target = top->rect().center() + QPoint(16, 32);
    for (bool cancel : {true, false}) {
        QTimer::singleShot(0, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(dialog);
            auto* mode = dialog->findChild<QComboBox*>("kitDisplay");
            auto* place = dialog->findChild<QPushButton*>("placeEntityKit");
            auto* pattern = dialog->findChild<QLineEdit*>("kitPattern");
            const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
            if (!out.isEmpty())
                EXPECT_TRUE(dialog->grab().save(out + "/entity-library.png"));
            mode->setCurrentIndex(1);
            pattern->setText("invalid");
            EXPECT_FALSE(place->isEnabled());
            pattern->clear();
            if (!place->isEnabled()) {
                dialog->reject();
                FAIL() << "Kit disabled";
            }
            place->click();
        });
        open->click();
        QTest::mouseMove(top, target);
        EXPECT_EQ(draft.document().originalBytes(), world);
        if (cancel)
            QTest::keyClick(top, Qt::Key_Escape);
        else
            QTest::mouseClick(top, Qt::LeftButton, {}, target);
    }
    ASSERT_EQ(draft.document().originalBytes().count("\"env_sprite\""), 42);
    const auto before = draft.document().originalBytes();
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto* save = dialog->findChild<QPushButton*>("saveEntityKit");
        if (!save->isEnabled()) {
            dialog->reject();
            FAIL() << "No selection";
        }
        QTimer::singleShot(0, [] {
            auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(input);
            input->setTextValue("race");
            input->accept();
        });
        save->click();
        EXPECT_EQ(dialog->findChild<QListWidget*>("entityKits")->currentItem()->text(), "race");
        dialog->reject();
    });
    open->click();
    const ShapeLibrary saved{QDir(tmp.filePath("entities"))};
    const auto entry = saved.readEntry("race");
    ASSERT_TRUE(entry);
    EXPECT_EQ(entry.value().count("\"env_sprite\""), 42);
    EXPECT_EQ(entry.value().count("\"func_button\""), 3);
    EXPECT_EQ(draft.document().originalBytes(), before);
    editor.undo(false);
    EXPECT_EQ(draft.document().originalBytes(), world);
}
} // namespace
} // namespace gams
