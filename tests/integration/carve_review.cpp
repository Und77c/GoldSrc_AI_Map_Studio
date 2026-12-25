#include "tests/fixtures/brush_operations.h"
#include "apps/desktop/assistant_questions.h"
#include "apps/desktop/carve_review.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/window.h"
#include "core/map_core/brush_mesh.h"
#include <QAction>
#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QTest>
#include <QTextBrowser>
#include <gtest/gtest.h>

namespace gams {
namespace {
class CarveReviewTest : public ::testing::Test {
  protected:
    Window w;
    MapEditor* editor{};
    EntityStudio* studio{};
    MapDraft* draft{};
    AssistantQuestions* chat{};
    QWidget* top{};
    QLabel* label{};
    QPushButton *preview{}, *apply{}, *close{}, *next{};
    void SetUp() override {
        w.resize(1370,820);
        w.show();
        w.activateWindow();
        QApplication::processEvents();
        editor = static_cast<MapEditor*>(w.centralWidget());
        studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
        draft = studio->activeDraft();
        top = editor->findChild<QWidget*>("topView");
        chat = static_cast<AssistantQuestions*>(w.findChild<QDockWidget*>("assistantQuestions"));
        label = w.findChild<QLabel*>("carveReviewMessage");
        preview = w.findChild<QPushButton*>("carvePreview");
        apply = w.findChild<QPushButton*>("carveApply");
        close = w.findChild<QPushButton*>("carveDismiss");
        next = w.findChild<QPushButton*>("carveNext");
        ASSERT_TRUE(top && chat && label && preview && apply && close && next);
    }
    void carve(float centerY=0) {
        studio->refreshDraft();
        QApplication::processEvents();
        editor->frame();
        const float scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
        QTest::mouseClick(top,Qt::LeftButton,{},QPoint(top->width()/2,qRound(top->height()*.5-(24-centerY)*scale)));
        auto* action = w.findChild<QAction*>("carveBrush");
        ASSERT_TRUE(action && action->isEnabled());
        const auto before = draft->revision();
        action->trigger();
        QApplication::processEvents();
        ASSERT_EQ(draft->revision(),before+1);
    }
    void capture(const QString& name) {
        const auto dir=qEnvironmentVariable("GAMS_ASSISTANT_QA");
        if (!dir.isEmpty()) EXPECT_TRUE(w.grab().save(QDir(dir).filePath(name+".png")));
    }
};

TEST_F(CarveReviewTest, CarvedEntitySlabAtVolumeLimitIsLocatedPreviewedCancelledAndUndone) {
    ASSERT_TRUE(draft->addBox({.0625,-24,-1},{33,24,129},"CUT"));
    ASSERT_TRUE(draft->addBox({0,-.5,0},{32,.5,128},"WALL"));
    const auto wall=gams::fixtures::bindBrush(*draft, 0,1,"func_wall");
    ASSERT_TRUE(wall);
    const auto original=draft->document().originalBytes();
    ASSERT_NO_FATAL_FAILURE(carve());
    ASSERT_TRUE(label->isVisible());
    EXPECT_EQ(editor->selectedEntity(),wall.value().first);
    EXPECT_TRUE(label->text().contains("极薄")) << label->text().toStdString();
    EXPECT_TRUE(label->text().contains("短边"));
    EXPECT_TRUE(label->text().contains("小面"));
    const auto carved=draft->document().originalBytes();
    const auto version=draft->revision();
    ASSERT_NEAR(convexBrushVolume(draft->document().entities()[1].brushes[0]).value_or(0),8,.0001);
    chat->ask("判断是否检查出雕刻后的笔画错误");
    auto* history=chat->findChild<QTextBrowser*>("questionHistory");
    EXPECT_TRUE(history->toPlainText().contains("极薄")) << history->toPlainText().toStdString();
    preview->click();
    ASSERT_TRUE(apply->isVisible()) << label->text().toStdString();
    EXPECT_EQ(draft->document().originalBytes(),carved);
    EXPECT_EQ(draft->revision(),version);
    QTest::qWait(130);
    capture("carve-review-preview");
    close->click();
    EXPECT_FALSE(apply->isVisible());
    EXPECT_EQ(draft->document().originalBytes(),carved);
    chat->ask("预览雕刻修复");
    ASSERT_TRUE(apply->isVisible());
    apply->click();
    EXPECT_EQ(draft->revision(),version+1);
    EXPECT_EQ(draft->firstValue(wall.value().first,"classname"),"func_wall");
    EXPECT_EQ(editor->selectedEntity(),wall.value().first);
    ASSERT_EQ(editor->brushScene().brushes.size(),1);
    EXPECT_NEAR(editor->brushScene().brushes.first().high.x(),1,.001);
    EXPECT_EQ(editor->brushScene().brushes.first().faces.first().texture,"WALL");
    EXPECT_FALSE(label->isVisible());
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),carved);
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),original);
}

TEST_F(CarveReviewTest, TracksOnlyTheNewFragmentsAndRejectsStalePreview) {
    ASSERT_TRUE(draft->addBox({.0625,-24,-1},{33,24,257},"CUT"));
    ASSERT_TRUE(draft->addBox({0,-9,0},{32,-8,256},"WALL"));
    ASSERT_TRUE(draft->addBox({0,8,0},{32,9,256},"WALL"));
    ASSERT_TRUE(draft->addBox({0,39,0},{.0625,40,256},"OLD"));
    ASSERT_NO_FATAL_FAILURE(carve(8));
    ASSERT_TRUE(label->isVisible());
    EXPECT_TRUE(label->text().contains("已查 2 块")) << label->text().toStdString();
    EXPECT_TRUE(label->text().contains("固体 0"));
    ASSERT_TRUE(next->isVisible());
    next->click();
    EXPECT_TRUE(label->text().contains("固体 1"));
    EXPECT_TRUE(label->text().contains("2/2"));
    QTest::qWait(130);
    capture("carve-review-selection");
    preview->click();
    ASSERT_TRUE(apply->isVisible()) << label->text().toStdString();
    ASSERT_TRUE(draft->addBox({64,0,0},{96,32,32},"NEW"));
    const auto edited=draft->document().originalBytes();
    apply->click();
    EXPECT_EQ(draft->document().originalBytes(),edited);
    studio->refreshDraft();
    EXPECT_FALSE(label->isVisible());
}

TEST_F(CarveReviewTest, RefusesToThickenThroughAPointEntity) {
    ASSERT_TRUE(draft->addBox({0,-.5,0},{32,.5,256},"WALL"));
    ASSERT_TRUE(draft->addBox({.0625,-24,-1},{33,24,257},"CUT"));
    ASSERT_TRUE(draft->createPoint(draft->revision(),{{"classname","light"},{"origin","0.5 0 16"}}));
    ASSERT_NO_FATAL_FAILURE(carve());
    ASSERT_TRUE(label->isVisible());
    const auto bytes=draft->document().originalBytes();
    preview->click();
    EXPECT_FALSE(apply->isVisible());
    EXPECT_TRUE(label->text().contains("点实体")) << label->text().toStdString();
    EXPECT_EQ(draft->document().originalBytes(),bytes);
}

TEST_F(CarveReviewTest, LeavesTouchingFragmentsAlone) {
    ASSERT_TRUE(draft->addBox({0,-1,0},{32,0,256},"WALL"));
    ASSERT_TRUE(draft->addBox({0,0,0},{32,1,256},"NEIGHBOR"));
    ASSERT_TRUE(draft->addBox({.0625,-24,-1},{33,24,257},"CUT"));
    ASSERT_NO_FATAL_FAILURE(carve());
    ASSERT_TRUE(label->isVisible());
    const auto bytes=draft->document().originalBytes();
    preview->click();
    EXPECT_FALSE(apply->isVisible());
    EXPECT_TRUE(label->text().contains("其他固体")) << label->text().toStdString();
    EXPECT_EQ(draft->document().originalBytes(),bytes);
}

TEST_F(CarveReviewTest, MultipleRepairsPreserveRemainingTargetsAndSeparateUndoSteps) {
    ASSERT_TRUE(draft->addBox({0,-9,0},{32,-8,256},"WALL"));
    ASSERT_TRUE(draft->addBox({0,8,0},{32,9,256},"WALL"));
    ASSERT_TRUE(draft->addBox({-1,-24,-1},{31.9375,24,257},"CUT"));
    ASSERT_NO_FATAL_FAILURE(carve());
    ASSERT_TRUE(label->isVisible());
    const auto before=draft->document().originalBytes();
    preview->click();
    ASSERT_TRUE(apply->isVisible()) << label->text().toStdString();
    QTest::keyClick(top,Qt::Key_Escape);
    ASSERT_FALSE(apply->isVisible());
    EXPECT_EQ(draft->document().originalBytes(),before);
    preview->click();
    apply->click();
    EXPECT_TRUE(label->text().contains("固体 1")) << label->text().toStdString();
    EXPECT_FALSE(next->isVisible());
    EXPECT_NEAR(editor->brushScene().brushes[0].low.x(),31,.001);
    const auto one=draft->document().originalBytes();
    preview->click();
    ASSERT_TRUE(apply->isVisible());
    apply->click();
    EXPECT_FALSE(label->isVisible());
    EXPECT_NEAR(editor->brushScene().brushes[1].low.x(),31,.001);
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),one);
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(CarveReviewTest, ObliqueCutOnEntityMovesOnlyNewPlaneAndUndoes) {
    ASSERT_TRUE(draft->addBox({0,-16,0},{64,16,64},"WALL"));
    const auto owner = gams::fixtures::bindBrush(*draft, 0,0,"func_wall");
    ASSERT_TRUE(owner);
    ASSERT_TRUE(draft->addPrimitive(BrushPrimitive::Wedge,{-63.875,-24,-64},{128.125,24,128},2,8,"CUT",false));
    ASSERT_NO_FATAL_FAILURE(carve());
    ASSERT_EQ(editor->brushScene().brushes.size(),1);
    const auto before = draft->document().originalBytes();
    const auto version = draft->revision();
    const auto old = editor->brushScene().brushes.first();
    ASSERT_FALSE(old.axisAlignedBox);
    ASSERT_TRUE(label->isVisible()) << measureCarve(old).shortest;
    ASSERT_LT(measureCarve(old).shortest,.5f);
    chat->ask("不要自动修复斜切错误");
    EXPECT_FALSE(apply->isVisible());
    chat->ask("自动修复斜切错误");
    ASSERT_TRUE(apply->isVisible()) << label->text().toStdString();
    EXPECT_TRUE(label->text().contains("最短边"));
    EXPECT_EQ(draft->document().originalBytes(),before);
    EXPECT_EQ(draft->revision(),version);
    close->click();
    EXPECT_EQ(draft->document().originalBytes(),before);
    preview->click();
    QTest::qWait(130);
    capture("oblique-carve-preview");
    apply->click();
    EXPECT_EQ(draft->revision(),version+1);
    EXPECT_EQ(editor->selectedEntity(),owner.value().first);
    ASSERT_EQ(editor->brushScene().brushes.size(),1);
    const auto& repaired = editor->brushScene().brushes.first();
    EXPECT_TRUE(measureCarve(repaired).warning().isEmpty());
    EXPECT_EQ(repaired.low,old.low);
    EXPECT_EQ(repaired.high,old.high);
    ASSERT_EQ(repaired.faces.size(),old.faces.size());
    int moved=0;
    for (int i=0;i<old.faces.size();++i) {
        const auto& f = repaired.faces[i];
        EXPECT_EQ(f.texture,old.faces[i].texture);
        EXPECT_NEAR(QVector3D::dotProduct(f.inward,old.faces[i].inward),1,.0001);
        if (std::abs(f.distance-old.faces[i].distance)>.001f) {
            ++moved;
            EXPECT_LT(f.distance,old.faces[i].distance);
            EXPECT_LE(old.faces[i].distance-f.distance,1.001f);
            EXPECT_GT(std::abs(f.inward.x()*f.inward.z()),.1f);
        }
    }
    EXPECT_EQ(moved,1);
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(CarveReviewTest, IrregularOctagonRetainsSlopesAndChecksTheResult) {
    ASSERT_TRUE(draft->addPrimitive(BrushPrimitive::Cylinder,{-64,-16,0},{64,16,128},2,8,"STONE",false));
    ASSERT_TRUE(draft->addBox({-70,-24,-1},{-.0625,24,129},"CUT"));
    ASSERT_NO_FATAL_FAILURE(carve());
    ASSERT_EQ(editor->brushScene().brushes.size(),1);
    const auto old = editor->brushScene().brushes.first();
    const auto before = draft->document().originalBytes();
    ASSERT_FALSE(old.axisAlignedBox);
    ASSERT_TRUE(label->isVisible()) << measureCarve(old).shortest;
    preview->click();
    ASSERT_TRUE(apply->isVisible()) << label->text().toStdString();
    EXPECT_EQ(draft->document().originalBytes(),before);
    apply->click();
    ASSERT_EQ(editor->brushScene().brushes.size(),1);
    const auto& result = editor->brushScene().brushes.first();
    EXPECT_TRUE(measureCarve(result).warning().isEmpty());
    EXPECT_EQ(result.faces.size(),old.faces.size());
    EXPECT_LT(result.low.x(),old.low.x());
    EXPECT_EQ(result.high,old.high);
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(CarveReviewTest, RockRepairsSharedDividerWithoutChangingCutOrNeighbors) {
    ASSERT_TRUE(draft->addBox({-64,-16,0},{64,16,96},"BRICK_OXIDE"));
    ASSERT_TRUE(draft->addPrimitive(BrushPrimitive::Rock,{-32,-24,.0625},{32,24,84},2,8,"CUT",false,false,1.,37));
    editor->setWads({QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad")});
    studio->refreshDraft();
    QApplication::processEvents();
    editor->frame();
    const auto tool = editor->brushScene().brushes.last();
    const auto pos = (tool.low+tool.high)*.5f;
    const auto scale = std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
    QVector3D pick;
    for (auto p : brushCorners(tool)) if (p.y()>pick.y()) pick=p;
    QTest::mouseClick(top,Qt::LeftButton,{},QPoint(qRound(top->width()*.5+pick.x()*scale),
                                                   qRound(top->height()*.5-(pick.y()-pos.y())*scale)));
    auto* action=w.findChild<QAction*>("carveBrush");
    ASSERT_TRUE(action && action->isEnabled());
    action->trigger();
    QApplication::processEvents();
    ASSERT_TRUE(label->isVisible());
    const auto beforeScene=editor->brushScene();
    ASSERT_EQ(beforeScene.brushes.size(),17);
    const auto original=draft->document();
    const auto version=draft->revision();
    chat->ask("自动修复复杂斜切和不规则雕刻产生的笔刷错误");
    ASSERT_TRUE(apply->isVisible()) << label->text().toStdString();
    EXPECT_TRUE(label->text().contains("新分界")) << label->text().toStdString();
    ASSERT_EQ(draft->revision(),version);
    ASSERT_EQ(draft->document().originalBytes(),original.originalBytes());
    QTest::qWait(150);
    capture("rock-repair-preview");
    apply->click();
    ASSERT_EQ(draft->revision(),version+1);
    const auto& after=editor->brushScene();
    ASSERT_EQ(after.omitted,0);
    ASSERT_EQ(after.brushes.size(),beforeScene.brushes.size());
    int changes=0;
    double delta=0;
    for (int i=0;i<after.brushes.size();++i) {
        const auto& old=original.entities()[0].brushes[i];
        const auto& updated=draft->document().entities()[0].brushes[i];
        if (original.view(old.span)==draft->document().view(updated.span)) continue;
        ++changes;
        EXPECT_TRUE(measureCarve(after.brushes[i]).warning().isEmpty());
        for (const auto& face : after.brushes[i].faces) EXPECT_EQ(face.texture,"BRICK_OXIDE");
        delta+=convexBrushVolume(updated).value_or(-1)-convexBrushVolume(old).value_or(-2);
    }
    EXPECT_EQ(changes,2);
    EXPECT_NEAR(delta,0,1e-7);
    const auto layers=[](const BrushScene& scene,QVector3D p) {
        return std::count_if(scene.brushes.begin(),scene.brushes.end(),[&](const auto& b){
            return std::all_of(b.faces.begin(),b.faces.end(),[&](const auto& f){
                return QVector3D::dotProduct(f.inward,p)>f.distance;
            });
        });
    };
    for (float x=-63.77f;x<64;x+=3.5f) for (float y=-15.63f;y<16;y+=2.5f)
        for (float z=.31f;z<96;z+=3.25f) {
            const QVector3D p(x,y,z);
            ASSERT_EQ(layers(after,p),layers(beforeScene,p));
        }
    editor->undo(false);
    EXPECT_EQ(draft->document().originalBytes(),original.originalBytes());
}

TEST_F(CarveReviewTest, RefusesObliqueGrowthIntoPoint) {
    ASSERT_TRUE(draft->addBox({0,-16,0},{64,16,64},"WALL"));
    ASSERT_TRUE(draft->addPrimitive(BrushPrimitive::Wedge,{-63.875,-24,-64},{128.125,24,128},2,8,"CUT",false));
    ASSERT_TRUE(draft->createPoint(draft->revision(),{{"classname","light"},{"origin","32.3 0 32"}}));
    ASSERT_NO_FATAL_FAILURE(carve());
    const auto before=draft->document().originalBytes();
    ASSERT_TRUE(label->isVisible());
    chat->ask("自动修复斜切错误");
    EXPECT_FALSE(apply->isVisible());
    EXPECT_EQ(draft->document().originalBytes(),before);
}

TEST_F(CarveReviewTest, SphereAndCylinderRepartitionPreservesEveryOtherFragment) {
    for (bool sphere : {false,true}) {
        SCOPED_TRACE(sphere);
        auto d=MapDraft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n").value());
        ASSERT_TRUE(d.addBox({-64,-16,0},{64,16,96},"WALL"));
        ASSERT_TRUE(d.addPrimitive(sphere ? BrushPrimitive::Sphere : BrushPrimitive::Cylinder,
            {sphere ? -32. : -72.,-24,20},{63.9375,24,84},sphere ? 2 : 1,8,"CUT",false,false,1.,37));
        QList<CarveOutput> ranges;
        ASSERT_TRUE(BrushReshape::carve(d,BrushScene::build(d),{0,1},0,nullptr,nullptr,&ranges));
        ASSERT_EQ(ranges.size(),1);
        const auto scene=BrushScene::build(d);
        ASSERT_EQ(scene.brushes.size(),sphere ? 24 : 8);
        auto& range=ranges.first();
        range.last=int(scene.brushes.size())-1;
        const auto original=d.document().originalBytes();
        const auto& piece=scene.brushes.at(sphere ? 10 : 0);
        ASSERT_FALSE(measureCarve(piece).warning().isEmpty());
        auto repair=BrushReshape::repairCarveShape(d,scene,piece,range);
        ASSERT_TRUE(repair);
        EXPECT_EQ(d.document().originalBytes(),original);
        ASSERT_EQ(repair->pieces.size(),2);
        if (sphere) EXPECT_TRUE(repair->description.contains("最小面面积"));
        for (const auto& part : repair->pieces) EXPECT_TRUE(measureCarve(part).warning().isEmpty());
        const auto& updated=repair->prepared->document();
        const auto& after=updated.entities()[0].brushes;
        int changed=0;
        ASSERT_EQ(after.size(),scene.brushes.size());
        for (int i=0;i<after.size();++i)
            if (d.document().view(d.document().entities()[0].brushes[i].span)!=updated.view(after[i].span)) ++changed;
        EXPECT_EQ(changed,2);
        ASSERT_TRUE(d.commitBrushEdit(d.revision(),*repair->prepared));
        ASSERT_TRUE(d.undo());
        EXPECT_EQ(d.document().originalBytes(),original);
    }
}

TEST_F(CarveReviewTest, NormalDoorCutChecksEveryPieceWithoutOpeningWarning) {
    ASSERT_TRUE(draft->addBox({-96,-8,0},{96,8,112},"WALL"));
    ASSERT_TRUE(draft->addBox({-32,-24,0},{32,24,80},"CUT"));
    ASSERT_NO_FATAL_FAILURE(carve());
    EXPECT_FALSE(label->isVisible());
    editor->showQuestions();
    chat->ask("检查本次雕刻");
    const auto text=chat->findChild<QTextBrowser*>("questionHistory")->toPlainText();
    EXPECT_TRUE(text.contains("已检查 3 个固体，0 个需要复核")) << text.toStdString();
}
} // namespace
} // namespace gams
