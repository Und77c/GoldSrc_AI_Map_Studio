#include "apps/desktop/assistant_questions.h"
#include <QTabBar>
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/window.h"
#include "apps/desktop/viewport_layout.h"
#include <QComboBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QMdiSubWindow>
#include <QPushButton>
#include <QTest>
#include <QTextBrowser>
#include <gtest/gtest.h>

namespace gams {
namespace {
void checkMountain(bool grouped) {
    MapWorkspace host;
    host.resize(1420,870);
    host.show();
    host.activateWindow();
    QTest::qWait(220);
    auto* w = host.activeDocument();
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Mountain,{-320,-48,0},{-64,48,128},2,8,"BRICK_OXIDE",false,false,1.,37));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Mountain,{0,0,0},{96,256,128},2,8,"BRICK_OXIDE",false,false,1.,73));
    studio->refreshDraft();
    if (grouped) for(int offset : {0,64}) {
        BrushKeys group;
        for(int j=offset;j<offset+64;++j){
            const auto& b=editor->brushScene().brushes.at(j);
            group.insert({b.entity,b.index});
        }
        ASSERT_TRUE(BrushSelection::setGroup(d,editor->brushScene(),group,QUuid::createUuid()));
        studio->refreshDraft();
    }
    editor->setWads({QStringLiteral(GAMS_SOURCE_DIR "/tests/fixtures/wad/workshop.wad")});
    editor->showQuestions();
    QTest::qWait(200);
    editor->frame();
    auto* chat = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    auto* input = chat->findChild<QLineEdit*>("questionInput");
    auto* page = chat->findChild<QTextBrowser*>("questionHistory");
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    chat->setApiState(AssistantQuestions::ApiState::Enabled);
    chat->findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    ASSERT_TRUE(top && input && page && input->isVisible());
    const auto& pieces = editor->brushScene().brushes;
    ASSERT_EQ(pieces.size(),128);
    const auto scale=0.82f*std::min(top->width()/416.f,top->height()/304.f);
    const auto p=pieces[28].faces.first().vertices.first();
    const QPoint target(qRound(top->width()*.5+(p.x()+112)*scale),qRound(top->height()*.5-(p.y()-104)*scale));
    QTest::mouseClick(top,Qt::LeftButton,{},target);
    QTest::qWait(120);
    const auto bytes=d.document().originalBytes();
    const auto revision=d.revision();
    const auto before=pieces;
    input->setText("把内部纹理替换成null");
    QTest::keyClick(input,Qt::Key_Return);
    QTest::qWait(150);
    const auto answer=page->toPlainText();
    ASSERT_TRUE(answer.contains("168") && answer.contains("NULL")) << answer.toStdString();
    EXPECT_EQ(answer.contains("扩选"),!grouped);
    auto* apply=w->findChild<QPushButton*>("interiorApply");
    ASSERT_TRUE(apply && apply->isVisible() && apply->isEnabled());
    EXPECT_EQ(d.document().originalBytes(),bytes);
    EXPECT_EQ(d.revision(),revision);
    const auto dir=qEnvironmentVariable("GAMS_ASSISTANT_QA");
    if (!dir.isEmpty()) EXPECT_TRUE(host.grab().save(QDir(dir).filePath(grouped ? "interior-preview.png" : "interior-single.png")));
    apply->click();
    ASSERT_EQ(d.revision(),revision+1);
    ASSERT_EQ(pieces.size(),128);
    int changed=0;
    for(int i=0;i<128;++i) {
        ASSERT_EQ(pieces[i].faces.size(),before[i].faces.size());
        for(int f=0;f<before[i].faces.size();++f) {
            const auto& old=before[i].faces[f];
            const auto& face=pieces[i].faces[f];
            bool inside=false;
            if(i<64) for(int j=0;j<64;++j)
                if(i!=j && jointCoversFace(old,before[j])) {inside=true;break;}
            EXPECT_EQ(face.texture,inside ? QString("NULL") : old.texture);
            EXPECT_EQ(face.vertices,old.vertices);
            EXPECT_EQ(face.u,old.u);
            EXPECT_EQ(face.v,old.v);
            if(face.texture!=old.texture) ++changed;
        }
    }
    EXPECT_EQ(changed,168);
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),bytes);
}

TEST(InteriorTextureTest, ClickMountainPreviewApplyAndUndo) { checkMountain(true); }
TEST(InteriorTextureTest, SingleUngroupedHitFindsOnlyTheConnectedMountain) { checkMountain(false); }

class InteriorSelection : public ::testing::Test {
  protected:
    Window w;
    MapEditor* editor=static_cast<MapEditor*>(w.centralWidget());
    EntityStudio* studio=static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    MapDraft& d=*studio->activeDraft();
    AssistantQuestions* chat=static_cast<AssistantQuestions*>(w.findChild<QDockWidget*>("assistantQuestions"));
    QPushButton* apply=w.findChild<QPushButton*>("interiorApply");
    QLabel* message=w.findChild<QLabel*>("interiorMessage");
    void groupAndClick() {
        w.resize(1370,820);
        w.show();
        editor->showQuestions();
        studio->refreshDraft();
        BrushKeys group;
        for(const auto& b:editor->brushScene().brushes) group.insert({b.entity,b.index});
        ASSERT_TRUE(BrushSelection::setGroup(d,editor->brushScene(),group,QUuid::createUuid()));
        studio->refreshDraft();
        QTest::qWait(120);
        clickGroup();
    }
    void clickGroup() {
        editor->frame();
        auto* top=editor->findChild<QWidget*>("topView");
        ASSERT_TRUE(top && apply && message);
        const auto scale=std::clamp(.82f*std::min(top->width()/256.f,top->height()/128.f),.01f,2.f);
        QTest::mouseClick(top,Qt::LeftButton,{},QPoint(qRound(top->width()*.5-64*scale),top->height()/2));
        QApplication::processEvents();
    }
    void boxes(double gap=0) {
        ASSERT_TRUE(d.addBox({-64,-32,0},{0,32,64},"WALL"));
        ASSERT_TRUE(d.addBox({0,-32,0},{64,-gap,64},"LOW"));
        ASSERT_TRUE(d.addBox({0,gap,0},{64,32,64},"HIGH"));
        groupAndClick();
    }
    int count(const QString& texture) const {
        int n=0;
        for(const auto& b:editor->brushScene().brushes)
            for(const auto& f:b.faces) n+=f.texture==texture;
        return n;
    }
};

TEST_F(InteriorSelection, CombinedCoverageAndDifferentTargets) {
    boxes();
    const auto before=d.document().originalBytes();
    for(const QString name:{"NULL","NODRAW","SOLIDHINT","SKIP","HINT"}) {
        SCOPED_TRACE(name.toStdString());
        if(name!="NULL") clickGroup();
        chat->ask("把选中山体内部相互贴合的面换成 "+name+"，外面不动");
        ASSERT_TRUE(apply->isVisible() && apply->isEnabled()) << message->text().toStdString();
        EXPECT_TRUE(message->text().contains("5 面"));
        EXPECT_TRUE(message->text().contains(name));
        if(name=="HINT" || name=="SKIP") EXPECT_TRUE(message->text().contains("编译"));
        EXPECT_EQ(d.document().originalBytes(),before);
        apply->click();
        EXPECT_EQ(count(name),5);
        EXPECT_EQ(count("WALL"),5);
        editor->undo(false);
        EXPECT_EQ(d.document().originalBytes(),before);
    }
}

TEST_F(InteriorSelection, GapBetweenNeighborsLeavesLargeFaceUntouched) {
    boxes(1);
    chat->ask("把这座山体内部的纹理替换成 NULL，保留外表面");
    ASSERT_TRUE(apply->isEnabled());
    apply->click();
    EXPECT_EQ(count("NULL"),2);
    EXPECT_EQ(count("WALL"),6);
    chat->ask("把内部纹理替换成null");
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_TRUE(message->text().contains("已经是"));
}

TEST_F(InteriorSelection, AmbiguityNegationCancellationAndStalePreview) {
    boxes();
    const auto before=d.document().originalBytes();
    chat->ask("把内部纹理替换成其它特殊纹理");
    ASSERT_TRUE(apply->isVisible());
    EXPECT_FALSE(apply->isEnabled());
    auto* choice=w.findChild<QComboBox*>("interiorTexture");
    choice->setCurrentText("SKIP");
    EXPECT_TRUE(apply->isEnabled());
    w.findChild<QPushButton*>("interiorCancel")->click();
    EXPECT_FALSE(apply->isVisible());
    chat->ask("不要把内部纹理替换成 NULL");
    EXPECT_FALSE(apply->isVisible());
    chat->ask("怎么把山体内部纹理换成 NULL？");
    EXPECT_FALSE(apply->isVisible());
    chat->ask("把内部纹理替换成 NULL 或者 SKIP");
    EXPECT_FALSE(apply->isEnabled());
    chat->ask("把内部纹理替换成 SKIP");
    ASSERT_TRUE(apply->isEnabled());
    EXPECT_EQ(d.document().originalBytes(),before);
    ASSERT_TRUE(d.addBox({80,0,0},{96,32,32},"EXTRA"));
    const auto after=d.document().originalBytes();
    apply->click();
    EXPECT_EQ(d.document().originalBytes(),after);
    EXPECT_FALSE(apply->isVisible());
}

TEST_F(InteriorSelection, CarvedFramePreservesDoorOpeningAndUndo) {
    ASSERT_TRUE(d.addBox({-64,-32,0},{64,32,96},"WALL"));
    ASSERT_TRUE(d.addBox({-24,-40,-8},{24,40,64},"CUT"));
    const auto result=BrushReshape::carve(d,BrushScene::build(d),{d.entityIdAt(0),1});
    ASSERT_TRUE(result);
    groupAndClick();
    const auto before=d.document().originalBytes();
    chat->ask("把雕刻后内部面换成 NULL");
    ASSERT_TRUE(apply->isEnabled()) << message->text().toStdString();
    apply->click();
    EXPECT_GT(count("NULL"),0);
    const auto& scene=editor->brushScene();
    for(const auto& b:scene.brushes) for(const auto& face:b.faces) {
        if(face.texture!="NULL") continue;
        EXPECT_TRUE(std::any_of(scene.brushes.begin(),scene.brushes.end(),[&](const auto& neighbor) {
            return neighbor.index!=b.index && jointCoversFace(face,neighbor);
        }));
    }
    editor->undo(false);
    EXPECT_EQ(d.document().originalBytes(),before);
}

TEST(InteriorTextureTest, PracticeActuallyAppliesOnlyToNewMap) {
    MapWorkspace host;
    host.resize(1420,870);
    host.show();
    QTest::qWait(150);
    auto* original=host.activeDocument();
    auto& draft=*static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before=draft.document().originalBytes();
    auto* chat=static_cast<AssistantQuestions*>(original->findChild<QDockWidget*>("assistantQuestions"));
    chat->ask("在练习图演示把山体内部纹理替换成NULL");
    auto* practice=host.activeDocument();
    ASSERT_NE(original,practice);
    auto* editor=static_cast<MapEditor*>(practice->centralWidget());
    QTest::qWait(200);
    ASSERT_EQ(editor->brushScene().brushes.size(),64);
    ASSERT_TRUE(practice->findChild<QPushButton*>("interiorApply")->isVisible());
    const auto count=[&] {
        int n=0;
        for(const auto& b:editor->brushScene().brushes)
            for(const auto& f:b.faces) n+=f.texture=="NULL";
        return n;
    };
    EXPECT_EQ(count(),0);
    for(int i=0;i<90 && !count();++i) QTest::qWait(50);
    EXPECT_EQ(count(),168);
    EXPECT_EQ(draft.document().originalBytes(),before);
    editor->undo(false);
    EXPECT_EQ(count(),0);
}


TEST_F(InteriorSelection, SwitchingSelectionInvalidatesAndProtectionExcludesToolBrushes) {
    ASSERT_TRUE(d.addBox({-64,-32,0},{0,32,64},"WALL"));
    ASSERT_TRUE(d.addBox({0,-32,0},{64,0,64},"LOW"));
    ASSERT_TRUE(d.addBox({0,0,0},{64,32,64},"CLIP"));
    groupAndClick();
    const auto before=d.document().originalBytes();
    chat->ask("把内部纹理替换成 NULL");
    ASSERT_TRUE(apply->isEnabled());
    EXPECT_TRUE(message->text().contains("完全贴合 1 面"));
    auto* top=editor->findChild<QWidget*>("topView");
    QTest::mouseClick(top,Qt::LeftButton,{},QPoint(20,20));
    EXPECT_FALSE(apply->isVisible());
    apply->click();
    EXPECT_EQ(d.document().originalBytes(),before);
    EXPECT_EQ(count("CLIP"),6);
}

TEST_F(InteriorSelection, SeparateEntitiesDoNotHideEachOther) {
    ASSERT_TRUE(d.addBox({-64,-32,0},{0,32,64},"WALL"));
    ASSERT_TRUE(d.addBox({0,-32,0},{64,32,64},"WALL"));
    ASSERT_TRUE(d.convertBrush(0,1,"func_wall"));
    groupAndClick();
    chat->ask("把内部纹理替换成 NULL");
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_EQ(count("WALL"),12);
    EXPECT_TRUE(message->text().contains("完全贴合 0 面")) << message->text().toStdString();
}

TEST(InteriorTextureTest, SelectedCopyCanCancelWithoutWritingEitherDocument) {
    MapWorkspace host;
    host.resize(1420,870);
    host.show();
    QTest::qWait(150);
    auto* original=host.activeDocument();
    auto* studio=static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"));
    auto& draft=*studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-64,-32,0},{0,32,64},"BRICK_OXIDE"));
    ASSERT_TRUE(draft.addBox({0,-32,0},{64,32,64},"BRICK_OXIDE"));
    const auto world=draft.entityIdAt(0);
    ASSERT_TRUE(BrushSelection::setGroup(draft,BrushScene::build(draft),{{world,0},{world,1}},QUuid::createUuid()));
    studio->refreshDraft();
    auto* editor=static_cast<MapEditor*>(original->centralWidget());
    editor->showQuestions();
    QTest::qWait(150);
    editor->frame();
    auto* top=editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    QTest::mouseClick(top,Qt::LeftButton,{},top->rect().center());
    const auto before=draft.document().originalBytes();
    auto* chat=static_cast<AssistantQuestions*>(original->findChild<QDockWidget*>("assistantQuestions"));
    chat->ask("在练习图演示把内部纹理替换成 NULL");
    auto* practice=host.activeDocument();
    ASSERT_NE(original,practice);
    auto& copy=*static_cast<EntityStudio*>(practice->findChild<QWidget*>("mapStudio"))->activeDraft();
    ASSERT_EQ(copy.document().entities()[0].brushes.size(),2);
    const auto sample=copy.document().originalBytes();
    auto* stop=practice->findChild<QPushButton*>("interiorCancel");
    ASSERT_TRUE(stop->isVisible());
    stop->click();
    QTest::qWait(3250);
    EXPECT_EQ(copy.document().originalBytes(),sample);
    EXPECT_EQ(draft.document().originalBytes(),before);
}

} // namespace
} // namespace gams
