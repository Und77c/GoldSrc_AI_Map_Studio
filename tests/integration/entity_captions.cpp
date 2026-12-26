#include "apps/desktop/entity_captions.h"
#include "apps/desktop/entity_studio.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QApplication>
#include <QSettings>
#include <QTest>
#include <QToolButton>
#include <gtest/gtest.h>

namespace gams {
TEST(EntityCaptions, SelectionAndTransparentWallsRespectTheVisibleScene) {
    MapDraft draft(MapDocument::parse("{ \"classname\" \"worldspawn\" }").value());
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_teleport_destination"},
        {"origin","160 0 0"},{"targetname","room2_toslide_fail"}}));
    ASSERT_TRUE(draft.addBox({64,-48,-48},{80,48,48},"hint"));
    auto scene=BrushScene::build(draft);
    ASSERT_EQ(scene.points.size(),1);
    const auto id=scene.points.first().entity;
    EditorCamera camera{{},0,0};
    EntityCaptions captions;
    BrushPickIndex index;
    const auto visible=[&](int selected=-1) {
        captions.prepare(&draft,scene,camera,{640,360},QFontMetrics(QApplication::font()),selected,0,index,{});
        return !captions.empty();
    };
    EXPECT_FALSE(visible());
    EXPECT_TRUE(visible(id));
    camera.transparentToolTextures=true;
    EXPECT_TRUE(visible());
    for (auto& face : scene.brushes.first().faces) face.texture="HINTWALL";
    EXPECT_FALSE(visible());
    scene.brushes.first().renderMode=2;
    scene.brushes.first().renderAmount=96;
    EXPECT_FALSE(visible());
    camera.entityOpacity=true;
    EXPECT_TRUE(visible());
    scene.brushes.first().renderAmount=255;
    EXPECT_FALSE(visible());
    scene.brushes.first().renderEffect=5;
    camera.animationFrame=10;
    EXPECT_TRUE(visible());
    ASSERT_TRUE(draft.addBox({96,-48,-48},{112,48,48},"WALL"));
    scene=BrushScene::build(draft);
    captions.invalidate();
    EXPECT_FALSE(visible());
    EXPECT_TRUE(visible(id));
    camera.eye={-512,0,0};
    EXPECT_TRUE(visible(id));
    camera.yaw=180;
    EXPECT_FALSE(visible(id));
}

TEST(EntityCaptions, CoincidentNamesGetSeparateRowsOutsideReservedArea) {
    MapDraft draft(MapDocument::parse("{ \"classname\" \"worldspawn\" }").value());
    ASSERT_TRUE(draft.createPoints(draft.revision(),{
        {{"classname","info_target"},{"origin","160 0 0"},{"targetname","III"}},
        {{"classname","info_target"},{"origin","180 0 0"},{"targetname","III"}},
        {{"classname","info_target"},{"origin","640 0 0"},{"targetname","III"}}
    }));
    const auto scene=BrushScene::build(draft);
    EntityCaptions captions;
    BrushPickIndex index;
    QImage image(640,360,QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    const QRect reserved(255,112,130,136);
    captions.prepare(&draft,scene,EditorCamera{{},0,0},image.size(),painter.fontMetrics(),-1,0,index,{},
                     {{draft.entityIdAt(3),-1}},reserved);
    captions.draw(painter);
    painter.end();
    int bands=0;
    bool previous=false, chosen=false;
    for (int y=0;y<image.height();++y) {
        bool ink=false;
        for (int x=0;x<image.width();++x) {
            if (!qAlpha(image.pixel(x,y))) continue;
            ASSERT_FALSE(reserved.contains(x,y));
            ink=true;
            chosen |= qRed(image.pixel(x,y))>qBlue(image.pixel(x,y))+50;
        }
        if (ink && !previous) ++bands;
        previous=ink;
    }
    EXPECT_TRUE(chosen);
    EXPECT_EQ(bands,3);
}

TEST(EntityCaptions, SelectedNameClearsTheMoveAxesAndStaysVisibleBehindHint) {
    QSettings prefs(QSettings::defaultFormat(),QSettings::UserScope,"GAMS","CompilerStudio");
    prefs.setValue("editor/render/directPresent",false);
    prefs.setValue("editor/render/moveAxes",true);
    Window window;
    window.resize(1480,920);
    window.show();
    QApplication::processEvents();
    auto* studio=static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    auto* editor=static_cast<MapEditor*>(window.findChild<QWidget*>("mapEditor"));
    auto* view=window.findChild<QWidget*>("cameraView");
    auto* names=window.findChild<QToolButton*>("showEntityNames");
    ASSERT_TRUE(studio && editor && view && names);
    auto& draft=*studio->activeDraft();
    ASSERT_TRUE(draft.createPoint(draft.revision(),{{"classname","info_teleport_destination"},
        {"origin","160 0 0"},{"targetname","room2_toslide_fail"}}));
    const int id=draft.entityIdAt(1);
    auto sample=[&](bool on) {
        names->setChecked(on);
        QTest::qWait(100);
        return view->grab().toImage().convertToFormat(QImage::Format_RGB32);
    };
    const auto dir=qEnvironmentVariable("GAMS_LAYOUT_SCREENSHOTS");
    auto check=[&](const QString& tag) {
        studio->refreshDraft();
        editor->locateEntity(id,false);
        editor->setPerspectivePose({},0,0,85);
        const auto off=sample(false), on=sample(true);
        ASSERT_TRUE(view->property("gpuFrameSize").toSize().isValid());
        ASSERT_FALSE(on.isNull());
        ASSERT_EQ(on.size(),off.size());
        if (!dir.isEmpty()) EXPECT_TRUE(on.save(dir+"/"+tag+".png"));
        int changed=0, covered=0, axis=0;
        for (int y=0;y<on.height();++y) for (int x=0;x<on.width();++x) {
            const auto dx=(x-on.width()/2)/on.devicePixelRatio();
            const auto dy=(y-on.height()/2)/on.devicePixelRatio();
            const bool zHandle=std::abs(dx)<=8 && dy>=-67 && dy<=-5;
            if (zHandle && off.pixelColor(x,y).blue()>off.pixelColor(x,y).red()+75) ++axis;
            if (on.pixel(x,y)==off.pixel(x,y)) continue;
            ++changed;
            if (zHandle) ++covered;
        }
        EXPECT_GT(axis,20);
        EXPECT_GT(changed,80);
        EXPECT_EQ(covered,0);
    };
    check("axes");
    ASSERT_TRUE(draft.addBox({64,-48,-48},{80,48,48},"HINT"));
    check("hint");
    auto* tools=window.findChild<QAction*>("barToolTransparency");
    ASSERT_TRUE(tools);
    tools->setChecked(true);
    check("transparent");
    editor->locateEntity(-1,false);
    const auto off=sample(false), on=sample(true);
    EXPECT_NE(off,on);
    if (!dir.isEmpty()) EXPECT_TRUE(on.save(dir+"/unselected.png"));
    tools->setChecked(false);
    const auto opaque=sample(true);
    EXPECT_EQ(opaque,sample(false));
}

} // namespace gams
