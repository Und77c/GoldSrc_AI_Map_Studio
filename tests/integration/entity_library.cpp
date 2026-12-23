#include "apps/desktop/entity_library.h"
#include "apps/desktop/entity_graph_save.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/game_fgd_profiles.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "core/map_core/entity_link.h"
#include "core/spr_core/sprite.h"
#include "core/wad_core/archive.h"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QScopeGuard>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWheelEvent>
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

void kitShot(QWidget& widget, QString name) {
    const auto folder = qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    if (!folder.isEmpty())
        EXPECT_TRUE(widget.grab().save(QDir(folder).filePath("kit-" + name + ".png")));
}

void inspectKit(std::function<void(QDialog&)> inspect) {
    QTimer::singleShot(0, [inspect] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
        ASSERT_EQ(dialog->objectName(),"entityLibrary");
        inspect(*dialog);
    });
}

QAbstractButton* kitCard(QDialog& dialog, const QString& type) {
    for (auto* card : dialog.findChildren<QAbstractButton*>("graphNode"))
        if (card->isVisible() && card->text().contains(type)) return card;
    return nullptr;
}

void focusKitCard(QDialog& dialog) {
    auto* all = dialog.findChild<QPushButton*>("graphOverview");
    ASSERT_TRUE(all && all->isChecked());
    all->click();
}

TEST(EntityLibraryGraph, DeleteSavedKitRequiresConfirmationAndKeepsOtherEntries) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const ShapeLibrary library{QDir(tmp.path())};
    const auto map = MapDocument::parse(world).value();
    const auto source = prepareKit(map,{EntityKit::Healing});
    ASSERT_TRUE(source);
    const QString first = "01 训练加血板", second = "02 终点加血板";
    for (const auto& name : {first,second}) ASSERT_TRUE(library.saveFragment(name,source.value().clip));
    inspectKit([&](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        auto* remove = dialog.findChild<QPushButton*>("deleteSavedKit");
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        ASSERT_TRUE(list && remove && board);
        for (int i=0; i<5; ++i) {
            list->setCurrentRow(i);
            EXPECT_FALSE(remove->isEnabled());
        }
        list->setCurrentRow(list->count()-2);
        ASSERT_TRUE(remove->isEnabled());
        QTest::keyClick(board,Qt::Key_D,Qt::ControlModifier);
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        ASSERT_TRUE(undo->isEnabled());
        int prompts = 0;
        auto answer = [&](bool accept) {
            QTimer::singleShot(0,&dialog,[&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                ASSERT_TRUE(box);
                ++prompts;
                EXPECT_TRUE(box->text().contains(list->currentItem()->text()));
                EXPECT_EQ(box->defaultButton(),box->button(QMessageBox::Cancel));
                if (undo->isEnabled()) EXPECT_TRUE(box->informativeText().contains("副本"));
                if (!accept) kitShot(*box,"delete-confirm");
                if (accept) box->button(QMessageBox::Yes)->click();
                else QTest::keyClick(box,Qt::Key_Return);
            });
            remove->click();
        };
        answer(false);
        ASSERT_EQ(prompts,1);
        EXPECT_TRUE(undo->isEnabled());
        EXPECT_EQ(list->currentItem()->text(),first);
        EXPECT_EQ(library.savedNames().size(),2);
        answer(true);
        ASSERT_EQ(prompts,2);
        EXPECT_EQ(list->currentItem()->text(),second);
        EXPECT_FALSE(undo->isEnabled());
        EXPECT_EQ(library.savedNames(),QStringList{second});
        EXPECT_EQ(library.readEntry(second).value(),source.value().clip.bytes());
        kitShot(dialog,"remaining");
        answer(true);
        EXPECT_EQ(prompts,3);
        EXPECT_FALSE(remove->isEnabled());
        EXPECT_TRUE(dialog.findChild<QPushButton*>("placeEntityKit")->isEnabled());
    });
    EXPECT_FALSE(chooseEntityKit(nullptr,library,map,{},{}));
    EXPECT_TRUE(ShapeLibrary(QDir(tmp.path())).savedNames().isEmpty());
    EXPECT_EQ(map.originalBytes(),world);
    EXPECT_TRUE(library.saveFragment(first,source.value().clip));
}

TEST(EntityLibraryGraph, MissingFileKeepsWorkingCopyAndDoesNotDeleteSimilarNames) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const ShapeLibrary library{QDir(tmp.path())};
    const auto map = MapDocument::parse(world).value();
    const auto source = prepareKit(map,{EntityKit::Healing});
    ASSERT_TRUE(source && library.saveFragment("keep",source.value().clip));
    EXPECT_FALSE(library.removeSavedKit(" keep "));
    EXPECT_FALSE(library.removeSavedKit("../keep"));
    EXPECT_EQ(library.savedNames(),QStringList{"keep"});
    inspectKit([&](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        list->setCurrentRow(list->count()-1);
        const auto file = tmp.filePath("shape-keep.gshape");
        const auto moved = tmp.filePath("shape-other.gshape");
        ASSERT_TRUE(QFile::rename(file,moved));
        bool warned = false;
        QTimer::singleShot(0,&dialog,[&] {
            auto* confirm = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_TRUE(confirm);
            QTimer::singleShot(0,&dialog,[&] {
                auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                ASSERT_TRUE(warning);
                warned = true;
                warning->accept();
            });
            confirm->button(QMessageBox::Yes)->click();
        });
        dialog.findChild<QPushButton*>("deleteSavedKit")->click();
        EXPECT_TRUE(warned);
        EXPECT_EQ(list->currentItem()->text(),"keep");
        EXPECT_TRUE(dialog.findChild<QPushButton*>("placeEntityKit")->isEnabled());
        EXPECT_EQ(library.readEntry("other").value(),source.value().clip.bytes());
    });
    EXPECT_FALSE(chooseEntityKit(nullptr,library,map,{},{}));
}

TEST(EntityLibraryGraph, WholeTimerFitsAndNavigatesWithoutChangingTheKit) {
    QTemporaryDir tmp;
    Window parent;
    const auto map = MapDocument::parse(world).value();
    const auto original = prepareKit(map, {EntityKit::Timer});
    ASSERT_TRUE(original);
    inspectKit([&](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* all = dialog.findChild<QPushButton*>("graphOverview");
        auto* fit = dialog.findChild<QPushButton*>("graphFit");
        auto* left = dialog.findChild<QToolButton*>("graphPanLeft");
        auto* right = dialog.findChild<QToolButton*>("graphPanRight");
        auto* zoom = dialog.findChild<QLabel*>("graphZoom");
        auto* status = dialog.findChild<QLabel*>("graphStatus");
        ASSERT_TRUE(list && board && all && fit && left && right && zoom && status);
        ASSERT_TRUE(board->isVisible() && all->isChecked());
        auto checkAll = [&] {
            QTest::mousePress(board,Qt::LeftButton,{},QPoint(4,50));
            QTest::mouseRelease(board,Qt::LeftButton,{},board->rect().bottomRight()-QPoint(3,3));
            EXPECT_TRUE(status->text().contains("245")) << status->text().toStdString();
            QTest::mouseClick(board,Qt::LeftButton,{},QPoint(4,50));
        };
        kitShot(dialog,"whole");
        checkAll();
        auto* simplify = dialog.findChild<QCheckBox*>("graphSimplify");
        ASSERT_TRUE(simplify && simplify->isChecked());
        const auto simple = board->grab().toImage();
        simplify->click();
        EXPECT_NE(board->grab().toImage(),simple);
        simplify->click();
        EXPECT_EQ(board->grab().toImage(),simple);
        const auto initial = zoom->text();
        auto wheel = [&](int angle, Qt::KeyboardModifiers modifiers = {}) {
            const auto center = board->rect().center();
            QWheelEvent event(center,board->mapToGlobal(center),{},QPoint(0,angle),
                              Qt::NoButton,modifiers,Qt::NoScrollPhase,false);
            QApplication::sendEvent(board,&event);
        };
        wheel(1200);
        EXPECT_NE(zoom->text(),initial);
        const auto enlarged = zoom->text();
        QAbstractButton* node = nullptr;
        for (auto* card : board->findChildren<QAbstractButton*>("graphNode"))
            if (card->isVisible() && board->rect().contains(card->geometry().center())) { node = card; break; }
        ASSERT_TRUE(node);
        const auto start = node->pos();
        const auto text = node->text();
        auto* forward = start.x()<board->width()/2 ? left : right;
        auto* reverse = forward==left ? right : left;
        forward->click();
        EXPECT_EQ(node->x()-start.x(),(forward==left ? 1 : -1)*board->width()/6);
        reverse->click();
        EXPECT_EQ(node->pos(),start);
        const int offset = forward==left ? 120 : -120;
        wheel(offset,Qt::ShiftModifier);
        EXPECT_EQ(node->pos(),start+QPoint(offset,0));
        EXPECT_EQ(zoom->text(),enlarged);
        const auto center = board->rect().center();
        QWheelEvent slide(center,board->mapToGlobal(center),QPoint(-offset,0),{},
                          Qt::NoButton,Qt::NoModifier,Qt::ScrollUpdate,false);
        QApplication::sendEvent(board,&slide);
        EXPECT_EQ(node->text(),text);
        EXPECT_EQ(node->pos(),start);
        EXPECT_EQ(zoom->text(),enlarged);
        kitShot(dialog,"enlarged");
        const auto size = dialog.size();
        dialog.resize(size-QSize(90,60));
        QApplication::processEvents();
        EXPECT_EQ(zoom->text(),enlarged);
        dialog.resize(size);
        QApplication::processEvents();
        fit->click();
        EXPECT_EQ(zoom->text(),initial);
        checkAll();
        list->setCurrentRow(4);
        ASSERT_TRUE(kitCard(dialog,"trigger_multiple") && kitCard(dialog,"func_door"));
        list->setCurrentRow(0);
        checkAll();
        dialog.findChild<QPushButton*>("placeEntityKit")->click();
    });
    const auto clip = chooseEntityKit(&parent,ShapeLibrary{QDir(tmp.path())},map,{},{});
    ASSERT_TRUE(clip);
    EXPECT_EQ(clip->bytes(),original.value().clip.bytes());
}

TEST(EntityLibraryGraph, TimerMiniatureTracesInPlaceAndDoubleClickOpensObjectProperties) {
    QTemporaryDir tmp;
    Window parent;
    const auto map = MapDocument::parse(world).value();
    const auto catalog = FgdCatalog::read(csFgdChinese);
    ASSERT_TRUE(catalog);
    inspectKit([](QDialog& dialog) {
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* zoom = dialog.findChild<QLabel*>("graphZoom");
        auto* save = dialog.findChild<QPushButton*>("graphSaveKit");
        ASSERT_TRUE(board && zoom && save);
        const auto initial = zoom->text();
        const auto image = board->grab().toImage();
        const auto scale = image.devicePixelRatio();
        // The first input is a solid blue miniature. Sample inside its left edge.
        QPoint point;
        for (int x=0; x<image.width() && point.isNull(); ++x)
            for (int y=qRound(47*scale); y+6*scale<image.height(); ++y) {
                if (image.pixelColor(x,y)!=QColor("#63cbff") ||
                    image.pixelColor(x,y+qRound(6*scale))!=QColor("#63cbff")) continue;
                point = QPoint(int(x/scale)+2,int(y/scale)+3);
                break;
            }
        ASSERT_FALSE(point.isNull());
        QTest::mouseClick(board,Qt::LeftButton,{},point);
        EXPECT_EQ(zoom->text(),initial);
        EXPECT_FALSE(save->isEnabled());
        auto traced = board->grab().toImage();
        EXPECT_EQ(traced.pixelColor(qRound(point.x()*scale),qRound(point.y()*scale)),QColor("#65e0c3"));
        kitShot(dialog,"trace");
        bool opened = false;
        QTimer::singleShot(0,&dialog,[&] {
            auto* edit = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(edit && edit!=&dialog);
            const auto close = qScopeGuard([&] { edit->reject(); });
            ASSERT_EQ(edit->objectName(),"objectProperties");
            EXPECT_EQ(edit->windowTitle(),"对象属性");
            auto* table = edit->findChild<QTableWidget*>("mapFields");
            auto* pages = edit->findChild<QTabWidget*>();
            auto* smart = edit->findChild<QPushButton*>("objectSmart");
            auto* classes = edit->findChild<QComboBox*>("objectClass");
            ASSERT_TRUE(table && pages && smart && classes && edit->findChild<QDoubleSpinBox*>("objectYaw"));
            EXPECT_EQ(classes->currentText(),"func_button");
            EXPECT_TRUE(smart->isChecked());
            EXPECT_EQ(pages->count(),3);
            EXPECT_EQ(pages->tabText(0),"类信息");
            EXPECT_EQ(pages->tabText(1),"标志");
            EXPECT_EQ(pages->tabText(2),"可见组");
            EXPECT_EQ(table->findItems("kz_start_button",Qt::MatchExactly).size(),1);
            EXPECT_GT(table->rowCount(),6);
            kitShot(*edit,"button-properties");
            pages->setCurrentIndex(1);
            auto* flag = pages->findChild<QCheckBox*>("spawnFlag1");
            ASSERT_TRUE(flag && flag->isChecked());
            flag->click();
            pages->setCurrentIndex(2);
            for (auto* check : pages->currentWidget()->findChildren<QCheckBox*>())
                EXPECT_FALSE(check->isVisible());
            opened = true;
        });
        QTest::mouseDClick(board,Qt::LeftButton,{},point);
        ASSERT_TRUE(opened);
        EXPECT_EQ(zoom->text(),initial);
        EXPECT_FALSE(dialog.findChild<QPushButton*>("graphUndo")->isEnabled());
        EXPECT_FALSE(save->isEnabled());
        dialog.findChild<QPushButton*>("graphFit")->click();
        EXPECT_EQ(zoom->text(),initial);
        QTest::mouseClick(board,Qt::LeftButton,{},QPoint(4,50));
        EXPECT_EQ(board->grab().toImage(),image);
    });
    EXPECT_FALSE(chooseEntityKit(&parent,ShapeLibrary{QDir(tmp.path())},map,{},catalog.value(),{{},true}));
}

TEST(EntityLibraryGraph, ModulesExpandAndVulkanPreviewSelectsGraphCard) {
    QTemporaryDir tmp;
    Window parent;
    MapDraft map(MapDocument::parse(world).value());
    inspectKit([&](QDialog& dialog) {
        auto* tabs = dialog.findChild<QTabWidget*>("kitTabs");
        auto* toggle = dialog.findChild<QToolButton*>("kitModule1");
        auto* logic = dialog.findChild<QListWidget*>("kitMembers1");
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        auto* preview = dialog.findChild<QWidget*>("kitPreview");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        ASSERT_TRUE(tabs && logic && toggle && preview && list && center);
        EXPECT_EQ(tabs->currentIndex(),1);
        tabs->setCurrentIndex(0);
        EXPECT_EQ(tabs->currentIndex(),0);
        EXPECT_GT(logic->count(),150);
        EXPECT_FALSE(logic->isVisible());
        toggle->click();
        QApplication::processEvents();
        ASSERT_TRUE(logic->isVisible());
        kitShot(dialog,"modules");
        const auto id = logic->item(0)->data(Qt::UserRole).toInt();
        QTest::mouseClick(logic->viewport(),Qt::LeftButton,{},logic->visualItemRect(logic->item(0)).center());
        EXPECT_EQ(tabs->currentIndex(),1);
        EXPECT_TRUE(center->text().contains("#" + QString::number(id)));
        EXPECT_EQ(preview->property("renderer").toString(),"Vulkan");
        QApplication::processEvents();
        kitShot(dialog,"timer");
        list->setCurrentRow(4);
        QApplication::processEvents();
        ASSERT_TRUE(center->text().contains("trigger_multiple"));
        kitShot(dialog,"graph");
        dialog.findChild<QPushButton*>("graphLocate")->click();
        QApplication::processEvents();
        EXPECT_EQ(tabs->currentIndex(),2);
        ASSERT_TRUE(preview->isVisible());
        kitShot(dialog,"preview");
        const auto upper = preview->rect().center()-QPoint(0,preview->height()/4);
        QTest::mouseClick(preview,Qt::LeftButton,{},upper);
        EXPECT_EQ(tabs->currentIndex(),1);
        EXPECT_TRUE(center->text().contains("func_door"));
    });
    EXPECT_FALSE(chooseEntityKit(&parent,ShapeLibrary{QDir(tmp.path())},map.document(),{},{}));
    EXPECT_EQ(map.document().originalBytes(),world);
}

TEST(EntityLibraryGraph, PointPropertiesValidateTheAssemblyAndStageYawAndFlagsAsOneEdit) {
    QTemporaryDir tmp;
    Window parent;
    const ShapeLibrary library{QDir(tmp.path())};
    const auto catalog = FgdCatalog::read(csFgdChinese);
    ASSERT_TRUE(catalog);
    const auto source = BrushClipboard::readAssembly(world+
        "{\n\"classname\" \"env_snow\"\n\"origin\" \"45.3 -26.93 0\"\n}\n");
    ASSERT_TRUE(source);
    ASSERT_TRUE(library.saveFragment("snow",source.value()));
    const auto map = MapDocument::parse(world).value();
    inspectKit([&](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        list->setCurrentRow(list->count()-1);
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        auto* redo = dialog.findChild<QPushButton*>("graphRedo");
        EXPECT_FALSE(kitCard(dialog,"env_snow"));
        dialog.findChild<QCheckBox*>("graphLinkedOnly")->click();
        auto* snow = kitCard(dialog,"env_snow");
        ASSERT_TRUE(undo && redo && snow);
        QTimer::singleShot(0,&dialog,[&] {
            auto* edit = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(edit && edit!=&dialog);
            const auto close = qScopeGuard([&] { if (edit->isVisible()) edit->reject(); });
            ASSERT_EQ(edit->objectName(),"objectProperties");
            auto* table = edit->findChild<QTableWidget*>("mapFields");
            auto* pages = edit->findChild<QTabWidget*>();
            auto* yaw = edit->findChild<QDoubleSpinBox*>("objectYaw");
            auto* buttons = edit->findChild<QDialogButtonBox*>();
            ASSERT_TRUE(table && pages && yaw && buttons);
            kitShot(*edit,"snow-properties");
            const auto origins = table->findItems("origin",Qt::MatchExactly);
            ASSERT_EQ(origins.size(),1);
            auto* pos = table->item(origins.first()->row(),1);
            pos->setText("bad");
            buttons->button(QDialogButtonBox::Ok)->click();
            ASSERT_TRUE(edit->isVisible());
            EXPECT_FALSE(undo->isEnabled());
            pos->setText("45.3 -26.93 0");
            yaw->setValue(90);
            pages->setCurrentIndex(1);
            auto* flag = pages->findChild<QCheckBox*>("spawnFlag1");
            ASSERT_TRUE(flag);
            flag->setChecked(true);
            buttons->button(QDialogButtonBox::Ok)->click();
            EXPECT_FALSE(edit->isVisible());
        });
        QTest::mouseDClick(snow,Qt::LeftButton);
        ASSERT_TRUE(undo->isEnabled());
        undo->click();
        EXPECT_FALSE(undo->isEnabled());
        ASSERT_TRUE(redo->isEnabled());
        redo->click();
        dialog.findChild<QPushButton*>("placeEntityKit")->click();
    });
    const auto clip = chooseEntityKit(&parent,library,map,{},catalog.value(),{{},true});
    ASSERT_TRUE(clip);
    EXPECT_TRUE(clip->bytes().contains("\"angles\" \"0 90 0\""));
    EXPECT_TRUE(clip->bytes().contains("\"spawnflags\" \"1\""));
    EXPECT_TRUE(clip->bytes().contains("\"origin\" \"45.3 -26.93 0\""));
    EXPECT_FALSE(clip->bytes().contains("\"targetname\""));
    EXPECT_EQ(library.readEntry("snow").value(),source.value().bytes());
    EXPECT_EQ(map.originalBytes(),world);
}

TEST(EntityLibraryGraph, EditUndoSaveAsAndPlaceOneIndependentCopy) {
    QTemporaryDir tmp;
    const ShapeLibrary library{QDir(tmp.path())};
    MapDraft map(MapDocument::parse(world).value());
    const auto original = prepareKit(map.document(), {EntityKit::Healing});
    ASSERT_TRUE(original);
    inspectKit([&](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        auto* undo = dialog.findChild<QPushButton*>("graphUndo");
        auto* redo = dialog.findChild<QPushButton*>("graphRedo");
        auto* prefix = dialog.findChild<QLineEdit*>("kitPrefix");
        ASSERT_TRUE(list && undo && redo && prefix);
        list->setCurrentRow(4);
        auto* out = kitCard(dialog,"func_door");
        ASSERT_TRUE(out && out->isVisible());
        QTimer::singleShot(0,[] {
            auto* edit = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(edit);
            const auto close = qScopeGuard([&] { if (edit->isVisible()) edit->reject(); });
            ASSERT_EQ(edit->objectName(),"objectProperties");
            auto* table = edit->findChild<QTableWidget*>("mapFields");
            ASSERT_TRUE(table);
            auto keys = table->findItems("dmg",Qt::MatchExactly);
            ASSERT_EQ(keys.size(),1);
            table->item(keys.first()->row(),1)->setText("-321");
            edit->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        QTest::mouseDClick(out,Qt::LeftButton);
        ASSERT_TRUE(undo->isEnabled());
        EXPECT_FALSE(prefix->isEnabled());
        undo->click();
        EXPECT_TRUE(prefix->isEnabled());
        redo->click();
        EXPECT_FALSE(prefix->isEnabled());
        QTimer::singleShot(0,[] {
            auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(input);
            input->setTextValue("testpad");
            input->accept();
        });
        dialog.findChild<QPushButton*>("saveKitAs")->click();
        ASSERT_EQ(list->currentItem()->text(),"testpad");
        prefix->setText("abc");
        EXPECT_EQ(map.document().originalBytes(),world);
        dialog.findChild<QPushButton*>("placeEntityKit")->click();
    });
    const auto clip = chooseEntityKit(nullptr,library,map.document(),{},{});
    ASSERT_TRUE(clip);
    EXPECT_EQ(map.document().originalBytes(),world);
    const auto stored = library.readEntry("testpad");
    ASSERT_TRUE(stored);
    EXPECT_TRUE(stored.value().contains("\"dmg\" \"-321\""));
    EXPECT_TRUE(stored.value().contains("\"target\" \"heal\""));
    EXPECT_TRUE(clip->bytes().contains("\"targetname\" \"abc_heal\""));
    EXPECT_TRUE(clip->bytes().contains("\"target\" \"abc_heal\""));
    EXPECT_TRUE(clip->bytes().contains("\"dmg\" \"-321\""));
    EXPECT_EQ(prepareKit(map.document(),{EntityKit::Healing}).value().clip.bytes(),original.value().clip.bytes());
    ASSERT_TRUE(clip->pasteSeries(map,{1,{16,16,32}}));
    EXPECT_EQ(map.document().entities().size(),3);
    ASSERT_TRUE(map.undo());
    EXPECT_EQ(map.document().originalBytes(),world);
}

TEST(EntityLibraryGraph, ExternalAndMissingTargetsStaySeparateAndCancelLeavesOriginal) {
    QTemporaryDir tmp;
    const ShapeLibrary library{QDir(tmp.path())};
    const auto source = BrushClipboard::readAssembly(world +
        "{\n\"classname\" \"multi_manager\"\n\"origin\" \"0 0 0\"\n\"external\" \"0\"\n\"missing\" \"1\"\n}\n");
    ASSERT_TRUE(source);
    ASSERT_TRUE(library.saveFragment("flow",source.value()));
    MapDraft map(MapDocument::parse(world).value());
    ASSERT_TRUE(map.createPoint(map.revision(),{{"classname","light"},{"origin","4 0 0"},{"targetname","external"}}));
    const auto before = map.document().originalBytes();
    inspectKit([](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        list->setCurrentRow(list->count()-1);
        auto* issues = dialog.findChild<QComboBox*>("kitIssues");
        ASSERT_TRUE(issues && issues->count()==2);
        EXPECT_TRUE(issues->itemText(0).contains("external"));
        EXPECT_TRUE(issues->itemText(1).contains("missing"));
        EXPECT_NE(issues->itemData(0,Qt::ForegroundRole),issues->itemData(1,Qt::ForegroundRole));
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        QTest::keyClick(board,Qt::Key_D,Qt::ControlModifier);
        EXPECT_FALSE(dialog.findChild<QPushButton*>("graphUndo")->isEnabled());
        dialog.findChild<QCheckBox*>("graphLinkedOnly")->click();
        QTest::keyClick(board,Qt::Key_D,Qt::ControlModifier);
        EXPECT_TRUE(dialog.findChild<QPushButton*>("graphUndo")->isEnabled());
    });
    EXPECT_FALSE(chooseEntityKit(nullptr,library,map.document(),{},{}));
    EXPECT_EQ(map.document().originalBytes(),before);
    EXPECT_EQ(library.readEntry("flow").value(),source.value().bytes());
}

TEST(EntityLibraryGraph, SavedControllerKeepsRepeatedOutputsAndExternalPorts) {
    const auto doc = MapDocument::parse(world).value();
    const auto kit = prepareKit(doc,{EntityKit::Controller,"race"});
    ASSERT_TRUE(kit);
    const auto stored = kitForStorage(kit.value().clip,"race",{});
    ASSERT_TRUE(stored);
    EXPECT_TRUE(stored.value().bytes().contains("\"target\" \"race_d0_0\""));
    EXPECT_TRUE(stored.value().bytes().contains("\"m_iszNewTarget\" \"step\""));
    const auto again = prepareKit(doc,{EntityKit::Saved,"race"},stored.value().bytes());
    ASSERT_TRUE(again);
    EXPECT_EQ(again.value().clip.bytes(),kit.value().clip.bytes());
}

TEST(EntityLibraryGraph, WireMarqueeDuplicateAndDeleteUseOnlyTheWorkingCopy) {
    QTemporaryDir tmp;
    const ShapeLibrary library{QDir(tmp.path())};
    const auto source = BrushClipboard::readAssembly(world +
        "{\n\"classname\" \"trigger_auto\"\n\"origin\" \"0 0 0\"\n}\n"
        "{\n\"classname\" \"multi_manager\"\n\"targetname\" \"timer\"\n\"origin\" \"48 0 0\"\n}\n");
    ASSERT_TRUE(source);
    ASSERT_TRUE(library.saveFragment("pair",source.value()));
    const auto map = MapDocument::parse(world).value();
    inspectKit([](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        list->setCurrentRow(list->count()-1);
        focusKitCard(dialog);
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* pin = dialog.findChild<QAbstractButton*>("graphPin");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        ASSERT_TRUE(board && center && pin && out);
        QTimer::singleShot(0,[] {
            auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(picker);
            picker->findChild<QLineEdit*>("graphPickSearch")->setText("multi_manager");
            picker->accept();
        });
        dialog.findChild<QPushButton*>("graphAdd")->click();
        ASSERT_TRUE(pin->isVisible());
        const QPoint start(center->width()-10,center->height()/2);
        const auto end = center->mapFromParent(pin->pos()+QPoint(9,pin->height()/2));
        QTest::mousePress(center,Qt::LeftButton,{},start);
        QTest::mouseRelease(center,Qt::LeftButton,{},end);
        ASSERT_TRUE(out->isVisible() && out->text().contains("kz_timer"));
        QTest::mousePress(board,Qt::LeftButton,{},QPoint(4,52));
        QTest::mouseRelease(board,Qt::LeftButton,{},board->rect().bottomRight()-QPoint(4,4));
        EXPECT_TRUE(dialog.findChild<QLabel*>("graphStatus")->text().contains("2"));
        QTest::keyClick(board,Qt::Key_D,Qt::ControlModifier);
        ASSERT_TRUE(dialog.findChild<QLabel*>("kitStatus")->text().contains("4"));
        QTimer::singleShot(0,[] {
            auto* confirm = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(confirm);
            const auto close = qScopeGuard([&] { if (confirm->isVisible()) confirm->reject(); });
            auto* items = confirm->findChild<QListWidget*>("graphDeleteSelection");
            ASSERT_TRUE(items && items->count()==2);
            confirm->findChild<QPushButton*>("graphConfirmDelete")->click();
        });
        QTest::keyClick(board,Qt::Key_Delete);
        EXPECT_TRUE(dialog.findChild<QLabel*>("kitStatus")->text().contains("2"));
        dialog.findChild<QPushButton*>("graphUndo")->click();
        EXPECT_TRUE(dialog.findChild<QLabel*>("kitStatus")->text().contains("4"));
        dialog.findChild<QPushButton*>("placeEntityKit")->click();
    });
    const auto clip = chooseEntityKit(nullptr,library,map,{},{});
    ASSERT_TRUE(clip);
    EXPECT_EQ(clip->previewPoints().size(),4);
    EXPECT_TRUE(clip->bytes().contains("\"target\" \"kz_timer\""));
    EXPECT_TRUE(clip->bytes().contains("\"target\" \"kz_timer_copy1\""));
    EXPECT_EQ(library.readEntry("pair").value(),source.value().bytes());
    EXPECT_EQ(map.originalBytes(),world);
}

TEST(EntityLibraryGraph, LastEntityCanBeRestoredAndSwitchingRequiresDiscard) {
    QTemporaryDir tmp;
    const ShapeLibrary library{QDir(tmp.path())};
    const auto source = BrushClipboard::readAssembly(world +
        "{\n\"classname\" \"light\"\n\"origin\" \"0 0 0\"\n}\n");
    ASSERT_TRUE(source && library.saveFragment("single",source.value()));
    const auto map = MapDocument::parse(world).value();
    inspectKit([](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        list->setCurrentRow(list->count()-1);
        focusKitCard(dialog);
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* place = dialog.findChild<QPushButton*>("placeEntityKit");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* matches = dialog.findChild<QComboBox*>("graphMatches");
        ASSERT_TRUE(board && center && place && matches);
        EXPECT_EQ(matches->count(),1);
        QTest::mouseClick(center,Qt::LeftButton,Qt::ControlModifier);
        bool confirmed = false;
        QTimer::singleShot(0,&dialog,[&] {
            auto* confirm = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(confirm);
            ASSERT_EQ(confirm->objectName(),"graphDeleteDialog");
            confirmed = true;
            confirm->findChild<QPushButton*>("graphConfirmDelete")->click();
        });
        QTest::keyClick(board,Qt::Key_Delete);
        ASSERT_TRUE(confirmed);
        ASSERT_FALSE(place->isEnabled());
        EXPECT_FALSE(dialog.findChild<QPushButton*>("saveKitAs")->isEnabled());
        QTimer::singleShot(0,[] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            ASSERT_TRUE(box);
            box->button(QMessageBox::No)->click();
        });
        list->setCurrentRow(0);
        EXPECT_EQ(list->currentItem()->text(),"single");
        dialog.findChild<QPushButton*>("graphUndo")->click();
        ASSERT_TRUE(place->isEnabled());
        EXPECT_TRUE(center->text().contains("light"));
        EXPECT_EQ(matches->count(),1);
        place->click();
    });
    const auto result = chooseEntityKit(nullptr,library,map,{},{});
    ASSERT_TRUE(result);
    EXPECT_EQ(result->bytes(),source.value().bytes());
}

TEST(EntityGraphSaveLibrary, SelectionAppearsImmediatelyAndRestoresItsEditedLayout) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    Window parent;
    const ShapeLibrary library{QDir(tmp.path())};
    const auto map = MapDocument::parse(world).value();
    inspectKit([&](QDialog& dialog) {
        auto* list = dialog.findChild<QListWidget*>("entityKits");
        list->setCurrentRow(4);
        focusKitCard(dialog);
        auto* board = dialog.findChild<QWidget*>("graphBoard");
        auto* center = dialog.findChild<QAbstractButton*>("graphCenter");
        auto* out = dialog.findChild<QAbstractButton*>("graphOut");
        auto* save = dialog.findChild<QPushButton*>("graphSaveKit");
        ASSERT_TRUE(board && center && out && save);
        QApplication::processEvents();
        const auto p = out->rect().center();
        const auto target = out->mapToGlobal(p) + QPoint(-15,-42);
        QTest::mousePress(out,Qt::LeftButton,{},p);
        QMouseEvent move(QEvent::MouseMove,out->mapFromGlobal(target),target,Qt::NoButton,Qt::LeftButton,{});
        QApplication::sendEvent(out,&move);
        QTest::mouseRelease(out,Qt::LeftButton,{},out->mapFromGlobal(target));
        EXPECT_LT(out->y(),center->y()-35);
        QTest::mousePress(board,Qt::LeftButton,{},QPoint(5,55));
        QTest::mouseRelease(board,Qt::LeftButton,{},center->geometry().center());
        ASSERT_TRUE(save->isEnabled());
        QTimer::singleShot(0,&dialog,[] {
            auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(picker);
            const auto close = qScopeGuard([&] { if (picker->isVisible()) picker->reject(); });
            ASSERT_EQ(picker->objectName(),"graphSaveKitDialog");
            auto* scope = picker->findChild<QComboBox*>("graphKitScope");
            ASSERT_TRUE(scope && scope->count()==2);
            scope->setCurrentIndex(1);
            picker->findChild<QLineEdit*>("graphKitName")->setText("补给站");
            picker->findChild<QLineEdit*>("graphKitDescription")->setText("下方触发区连接上方的隐形门");
            kitShot(*picker,"save");
            picker->findChild<QPushButton*>("graphKitConfirm")->click();
        });
        save->click();
        EXPECT_EQ(list->currentRow(),4);
        ASSERT_EQ(list->item(list->count()-1)->text(),"补给站");
        EXPECT_TRUE(save->isEnabled());
        const auto entry = library.storedShape("补给站");
        ASSERT_TRUE(entry);
        EXPECT_TRUE(entry.value().bytes.contains("\"targetname\" \"heal\""));
        EXPECT_EQ(kitDescription(entry.value().kitMetadata),"下方触发区连接上方的隐形门");
        list->setCurrentRow(list->count()-1);
        QApplication::processEvents();
        EXPECT_FALSE(save->isEnabled());
        EXPECT_EQ(dialog.findChild<QLabel*>("kitHelp")->text(),"下方触发区连接上方的隐形门");
        auto* trigger = kitCard(dialog,"trigger_multiple");
        auto* door = kitCard(dialog,"func_door");
        ASSERT_TRUE(trigger && door);
        EXPECT_LT(door->y(),trigger->y()-30);
        focusKitCard(dialog);
        EXPECT_TRUE(out->isVisible() && out->text().contains("kz_heal"));
        EXPECT_LT(out->y(),center->y()-30);
        kitShot(dialog,"restored");
        dialog.findChild<QPushButton*>("placeEntityKit")->click();
    });
    const auto clip = chooseEntityKit(&parent,library,map,{},{});
    ASSERT_TRUE(clip);
    EXPECT_EQ(clip->previewKeys().size(),2);
    EXPECT_EQ(kitDescription(clip->kitMetadata()),"下方触发区连接上方的隐形门");
    EXPECT_EQ(map.originalBytes(),world);
    EXPECT_FALSE(clip->bytes().contains("GAMS-KIT-GRAPH"));
}
} // namespace
} // namespace gams
