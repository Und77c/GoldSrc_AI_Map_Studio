#include "apps/desktop/brush_clipboard.h"
#include "apps/desktop/brush_selection.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QClipboard>
#include <QMenu>
#include <QMimeData>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
QByteArray emptyWorld(bool valve = true) {
    return valve ? "{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n"
                 : "{\n\"classname\" \"worldspawn\"\n}\n";
}
TEST(BrushClipboard, LegacyBrushBytesCannotEnterUtf8DraftOrConsumeUndoHistory) {
    MapDraft dest(MapDocument::parse(emptyWorld()).value());
    ASSERT_TRUE(dest.addBox({0, 0, 0}, {16, 16, 16}, "WOOD"));
    const auto& doc = dest.document();
    const auto box = doc.view(doc.entities().first().brushes.first().span).toByteArray();
    const auto legacyE = QByteArray::fromHex("e9");
    const auto owner = "{\n\"classname\" \"func_wall\"\n\"targetname\" \"caf" + legacyE + "\"\n";
    const auto fragment = emptyWorld() + owner + box + "\n}\n";
    auto clip = BrushClipboard::read(fragment);
    ASSERT_TRUE(clip);
    const auto before = doc.originalBytes();
    const auto revision = dest.revision();
    EXPECT_FALSE(clip.value().paste(dest, {}));
    EXPECT_FALSE(clip.value().pasteCut(dest, {}, {{0, 0}}, -1));
    auto legacyBox = box;
    legacyBox.replace("WOOD", QByteArray("caf") + legacyE);
    auto stamp = BrushStamp::read(legacyBox);
    ASSERT_TRUE(stamp);
    EXPECT_FALSE(stamp.value().place(dest, dest.entityIdAt(0), {}));
    EXPECT_EQ(dest.revision(), revision);
    EXPECT_EQ(dest.document().originalBytes(), before);
    EXPECT_FALSE(dest.canRedo());
    ASSERT_TRUE(dest.undo());
    EXPECT_EQ(dest.document().originalBytes(), emptyWorld());
    EXPECT_FALSE(dest.canUndo());
    MapDraft legacy(MapDocument::parse(fragment).value());
    ASSERT_TRUE(clip.value().paste(legacy, {32, 0, 0}));
    EXPECT_TRUE(legacy.document().originalBytes().contains(owner));
    auto utf8 = fragment;
    utf8.replace(legacyE, QByteArray::fromHex("c3a9"));
    auto utf8Clip = BrushClipboard::read(utf8);
    ASSERT_TRUE(utf8Clip);
    ASSERT_TRUE(utf8Clip.value().paste(dest, {}));
    EXPECT_EQ(dest.firstValue(dest.entityIdAt(1), "targetname"), QStringLiteral("café"));
}

TEST(BrushClipboard, DenseSmallOwnersKeepOrderAcrossBatchesAndRejectAnInvalidTail) {
    MapDraft seed(MapDocument::parse(emptyWorld()).value());
    ASSERT_TRUE(seed.addBox({0,0,0},{16,16,16},"FIRST"));
    ASSERT_TRUE(seed.addBox({32,0,0},{48,16,16},"SECOND"));
    ASSERT_TRUE(seed.addBox({32736,0,0},{32752,16,16},"END"));
    const auto& doc = seed.document();
    auto box = [&](int i) { return doc.view(doc.entities().first().brushes[i].span).toByteArray()+'\n'; };
    auto bytes = emptyWorld();
    const auto pair = box(0)+box(1);
    for (int i=0;i<1366;++i)
        bytes += "{\n\"classname\" \"func_wall\"\n\"targetname\" \"p"+QByteArray::number(i)+"\"\n"+
                 pair+box(i==1365 ? 2 : 0)+"}\n";
    auto clip = BrushClipboard::read(bytes);
    ASSERT_TRUE(clip);
    MapDraft dest(MapDocument::parse(emptyWorld()).value());
    EXPECT_FALSE(clip.value().paste(dest,{32,0,0}));
    EXPECT_EQ(dest.document().originalBytes(),emptyWorld());
    EXPECT_FALSE(dest.canUndo());
    auto pasted = clip.value().paste(dest,{-64,0,0});
    ASSERT_TRUE(pasted);
    ASSERT_EQ(pasted.value().size(),4098);
    BrushMeshCache cache;
    const auto scene = BrushScene::build(dest,nullptr,&cache);
    ASSERT_EQ(scene.brushes.size(),4098);
    EXPECT_EQ(cache.reused,0);
    const auto warm = BrushScene::build(dest,nullptr,&cache);
    ASSERT_EQ(warm.brushes.size(),4098);
    EXPECT_EQ(cache.reused,4098);
    for (int i=0;i<1366;++i) {
        const int owner = dest.entityIdAt(i+1);
        EXPECT_EQ(dest.firstValue(owner,"targetname"),QString("p%1").arg(i));
        for (int j=0;j<3;++j) {
            const auto& b = scene.brushes.at(i*3+j);
            EXPECT_EQ(b.entity,owner);
            EXPECT_EQ(b.index,j);
            EXPECT_TRUE(b.faces.isSharedWith(warm.brushes.at(i*3+j).faces));
            EXPECT_TRUE(pasted.value().contains({owner,j}));
            EXPECT_EQ(b.low.x(),j==1 ? -32 : i==1365 && j==2 ? 32672 : -64);
        }
    }
    ASSERT_TRUE(dest.undo());
    EXPECT_EQ(dest.document().originalBytes(),emptyWorld());
}

TEST(BrushClipboard, MixedGroupsAndOwnersSurviveCutAndTwoIndependentPastes) {
    MapDraft seed(MapDocument::parse(emptyWorld()).value());
    for (int i = 0; i < 7; ++i) {
        double x = 48 * i;
        ASSERT_TRUE(seed.addBox({x, 0, 0}, {x + 32, 16, 32}, "GRID"));
    }
    const auto& doc = seed.document();
    auto box = [&](int i) { return doc.view(doc.entities()[0].brushes[i].span).toByteArray() + "\n"; };
    auto bytes = emptyWorld();
    bytes.insert(bytes.lastIndexOf('}'), box(0) + box(1) + box(2) + box(3));
    bytes += "{\n\"classname\" \"func_wall\"\n\"targetname\" \"panel\" // label\n\"origin\" \"192 0 0\"\n"
             "\"custom\" \"one\"\n\"custom\" \"two\"\n" +
             box(4) + box(5) +
             "}\n"
             "{\n\"classname\" \"func_door\"\n" +
             box(6) +
             "}\n"
             "{\n\"classname\" \"light\"\n\"origin\" \"16 32 48\"\n}\n";
    MapDraft d(MapDocument::parse(bytes).value());
    const BrushKeys a{{0, 0}, {1, 0}}, b{{0, 1}, {0, 2}}, loose{{0, 3}, {2, 0}};
    const auto ga = QUuid::createUuid(), gb = QUuid::createUuid();
    ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), a, ga));
    ASSERT_TRUE(BrushSelection::setGroup(d, BrushScene::build(d), b, gb));
    const BrushKeys chosen = a | b | loose;
    const auto initial = d.document().originalBytes();
    auto clip = BrushClipboard::capture(d, chosen);
    ASSERT_TRUE(clip);
    auto portable = BrushClipboard::read(clip.value().bytes());
    ASSERT_TRUE(portable);
    EXPECT_FALSE(BrushClipboard::read(emptyWorld()));
    EXPECT_FALSE(BrushClipboard::read(clip.value().bytes() + "{\n\"classname\" \"light\"\n}\n"));
    EXPECT_FALSE(BrushClipboard::capture(d, {{0, 44}}));
    auto scene = BrushScene::build(d);
    const auto lightField = d.pairId(3, 1);
    const auto revision = d.revision();
    ASSERT_TRUE(BrushSelection::erase(d, scene, chosen));
    EXPECT_EQ(d.revision(), revision + 1);
    EXPECT_TRUE(d.document().entities()[0].brushes.isEmpty());
    EXPECT_EQ(d.document().entities()[1].brushes.size(), 1);
    EXPECT_EQ(d.rowOfEntity(2), -1);
    EXPECT_EQ(d.pairId(3, 1), lightField);
    auto cut = d.document().originalBytes();
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), initial);
    ASSERT_TRUE(d.redo());
    EXPECT_EQ(d.document().originalBytes(), cut);
    ASSERT_TRUE(portable.value().paste(d, {0, 64, 0}));
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), cut);
    ASSERT_TRUE(d.undo());
    auto prior = d.revision();
    EXPECT_FALSE(portable.value().paste(d, {32500, 0, 0}));
    EXPECT_EQ(d.revision(), prior);
    EXPECT_EQ(d.document().originalBytes(), initial);
    auto pasted = portable.value().paste(d, {0, 64, 0});
    ASSERT_TRUE(pasted);
    EXPECT_EQ(pasted.value().size(), 6);
    EXPECT_EQ(d.revision(), prior + 1);
    auto first = d.document().originalBytes();
    const auto copyId = d.entityIdAt(4);
    EXPECT_NE(copyId, 1);
    EXPECT_EQ(d.firstValue(copyId, "origin"), "192 64 0");
    EXPECT_EQ(d.firstValue(copyId, "targetname"), "panel");
    EXPECT_EQ(d.document().entities()[4].brushes.size(), 1);
    EXPECT_EQ(d.document().entities()[4].pairs.size(), 5);
    EXPECT_NE(d.pairId(copyId, 2), d.pairId(1, 2));
    EXPECT_EQ(first.count("// label"), 2);
    EXPECT_EQ(d.firstValue(d.entityIdAt(5), "classname"), "func_door");
    QHash<QPair<int, int>, QUuid> groups;
    for (const auto& s : BrushScene::build(d).brushes)
        groups.insert({s.entity, s.index}, s.group);
    const auto copyA = groups.value({0, 4}), copyB = groups.value({0, 5});
    EXPECT_FALSE(copyA.isNull());
    EXPECT_FALSE(copyB.isNull());
    EXPECT_NE(copyA, copyB);
    EXPECT_NE(copyA, ga);
    EXPECT_NE(copyB, gb);
    EXPECT_EQ(groups.value({copyId, 0}), copyA);
    EXPECT_EQ(groups.value({0, 6}), copyB);
    EXPECT_TRUE(groups.value({0, 7}).isNull());
    ASSERT_TRUE(portable.value().paste(d, {0, 128, 0}));
    auto second = d.document().originalBytes();
    EXPECT_EQ(second.count(copyA.toByteArray(QUuid::WithoutBraces)), 2);
    EXPECT_EQ(second.count(copyB.toByteArray(QUuid::WithoutBraces)), 2);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), first);
    ASSERT_TRUE(d.undo());
    EXPECT_EQ(d.document().originalBytes(), initial);
    ASSERT_TRUE(d.redo());
    EXPECT_EQ(d.document().originalBytes(), first);
    ASSERT_TRUE(d.redo());
    EXPECT_EQ(d.document().originalBytes(), second);
    MapDraft classic(MapDocument::parse(emptyWorld(false)).value());
    ASSERT_TRUE(portable.value().paste(classic, {0, -64, 0}));
    EXPECT_EQ(classic.document().entities()[0].brushes[0].faces[0].projection, MapProjection::Classic);
    EXPECT_EQ(classic.document().entities().size(), 3);
}
TEST(BrushClipboard, MenuAndShortcutsPasteCancelCutDeleteUndoWholeGroup) {
    if (QGuiApplication::platformName() != "offscreen")
        GTEST_SKIP() << "Uses the isolated clipboard";
    Window w;
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addBox({-64, -16, 0}, {-32, 16, 32}, "GRID"));
    ASSERT_TRUE(d.addBox({32, -16, 0}, {64, 16, 32}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    const auto scale = std::clamp(0.82f * std::min(top->width() / 256.f, top->height() / 128.f), 0.01f, 2.f);
    auto pos = [&](int x, int y) {
        return QPoint(qRound(top->width() * .5 + x * scale), qRound(top->height() * .5 - y * scale));
    };
    auto click = [&](int x, int y, Qt::KeyboardModifiers mods = {}) {
        QTest::mouseClick(top, Qt::LeftButton, mods, pos(x, y));
    };
    auto runMenu = [&](QString prefix) {
        QTest::mouseClick(top, Qt::RightButton, {}, pos(0, 0));
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        ASSERT_TRUE(menu);
        for (auto* a : menu->actions())
            if (a->text().startsWith(prefix)) {
                ASSERT_TRUE(a->isEnabled());
                menu->setActiveAction(a);
                QTest::keyClick(menu, Qt::Key_Return);
                // The offscreen platform clears its active window when it dismisses a popup.
                w.activateWindow();
                top->setFocus();
                QApplication::processEvents();
                return;
            }
        menu->close();
        FAIL() << "Missing menu item";
    };
    click(-48, 0);
    click(48, 0, Qt::ControlModifier);
    auto rev = d.revision();
    runMenu("复制选中");
    ASSERT_NE(QApplication::clipboard()->mimeData(), nullptr);
    ASSERT_TRUE(QApplication::clipboard()->mimeData()->hasFormat("application/x-gams-brush-selection"));
    QApplication::processEvents();
    ASSERT_EQ(QApplication::activePopupWidget(), nullptr);
    ASSERT_TRUE(w.findChild<QAction*>("pasteBrush")->isEnabled());
    ASSERT_EQ(QApplication::focusWidget(), top)
        << (QApplication::focusWidget() ? QApplication::focusWidget()->objectName().toStdString() : "no focus");
    ASSERT_TRUE(w.isActiveWindow());
    QTest::keyClick(top, Qt::Key_V, Qt::ControlModifier);
    ASSERT_FALSE(w.findChild<QAction*>("pasteBrush")->isEnabled()) << "placement did not begin";
    QTest::mouseMove(top, pos(0, 48));
    QTest::keyClick(top, Qt::Key_Escape);
    EXPECT_EQ(d.revision(), rev);
    ASSERT_TRUE(w.findChild<QAction*>("groupBrushes")->isEnabled()) << "selection lost on cancellation";
    ASSERT_EQ(QApplication::focusWidget(), top);
    QTest::keyClick(top, Qt::Key_G, Qt::ControlModifier);
    const auto initial = d.document().originalBytes();
    ASSERT_EQ(initial.count("GAMS-GROUP"), 2);
    runMenu("剪切");
    ASSERT_TRUE(BrushScene::build(d).brushes.isEmpty());
    QTest::keyClick(top, Qt::Key_Z, Qt::ControlModifier);
    ASSERT_EQ(d.document().originalBytes(), initial);
    runMenu("粘贴");
    click(0, 48);
    auto scene = BrushScene::build(d);
    ASSERT_EQ(scene.brushes.size(), 4);
    const auto pasted = d.document().originalBytes();
    EXPECT_NE(scene.brushes[0].group, scene.brushes[2].group);
    EXPECT_EQ(scene.brushes[2].group, scene.brushes[3].group);
    EXPECT_EQ(scene.brushes[2].low, scene.brushes[0].low + QVector3D(0, 48, 0));
    runMenu("删除选中");
    ASSERT_EQ(BrushScene::build(d).brushes.size(), 2);
    EXPECT_EQ(BrushScene::build(d).brushes.first().group, scene.brushes[0].group);
    QTest::keyClick(top, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(d.document().originalBytes(), pasted);
    QTest::keyClick(top, Qt::Key_Z, Qt::ControlModifier);
    EXPECT_EQ(d.document().originalBytes(), initial);
    click(-48, 0);
    QTest::keyClick(top, Qt::Key_D, Qt::ControlModifier);
    ASSERT_EQ(BrushScene::build(d).brushes.size(), 4);
    QTest::keyClick(top, Qt::Key_Delete);
    EXPECT_EQ(BrushScene::build(d).brushes.size(), 2);
}
} // namespace
} // namespace gams
