#include "apps/desktop/assistant_questions.h"
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QTest>
#include <QTextBrowser>
#include <QTimer>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(WorkshopLessons, RoutesRequestsAndOpensPracticeInSeparateDocument) {
    MapWorkspace host;
    host.resize(1440, 900);
    host.show();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    const auto bytes = draft.document().originalBytes();
    static_cast<MapEditor*>(w->centralWidget())->showQuestions();
    auto* dock = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    auto* practice = w->findChild<QAction*>("questionCoursePractice");
    ASSERT_TRUE(dock && practice && !practice->isEnabled());
    for (auto [request, kind] : {std::pair{"教我做个房间", LessonCourse::Room},
                               {"教我给墙换个纹理", LessonCourse::Texture},
                               {"教我排查编译失败", LessonCourse::Compile},
                               {"我想学调灯的亮度", LessonCourse::Brightness},
                               {"教我在房间里放盏灯", LessonCourse::Light},
                               {"教我给墙面贴图", LessonCourse::Texture}}) {
        dock->ask(request);
        auto* dialog = static_cast<DoorLesson*>(w->findChild<QDialog*>("doorLesson"));
        ASSERT_TRUE(dialog) << request;
        EXPECT_EQ(dialog->course(), kind) << request;
        EXPECT_TRUE(practice->isEnabled());
    }
    dock->ask("不要教我做房间");
    practice->trigger();
    QApplication::processEvents();
    auto* second = host.activeDocument();
    ASSERT_NE(w, second);
    auto* opened = static_cast<DoorLesson*>(second->findChild<QDialog*>("doorLesson"));
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened->course(), LessonCourse::Texture);
    EXPECT_EQ(opened->completedSteps(), 2);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
}

TEST(WorkshopLessons, HollowNeedsCommitAndTracksUndoRedo) {
    Window w;
    w.resize(1440, 900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    editor->showQuestions();
    w.findChild<QAction*>("questionCourse4")->trigger();
    auto* dialog = static_cast<DoorLesson*>(w.findChild<QDialog*>("doorLesson"));
    ASSERT_TRUE(dialog);
    EXPECT_EQ(dialog->completedSteps(), 0);
    ASSERT_TRUE(draft.addBox({-128,-128,0}, {128,128,160}, "GRID"));
    studio->refreshDraft();
    editor->frame();
    auto* top = editor->findChild<QWidget*>("topView");
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    ASSERT_EQ(dialog->completedSteps(), 3) << dialog->currentHint().toStdString();
    const auto bytes = draft.document().originalBytes();
    auto* hollow = w.findChild<QAction*>("hollowBrush");
    ASSERT_TRUE(hollow && hollow->isEnabled());
    hollow->setShortcut(QKeySequence("Ctrl+Alt+H"));
    QApplication::processEvents();
    EXPECT_TRUE(dialog->currentHint().contains("Ctrl+Alt+H"));
    for (bool cancel : {true, false}) {
        bool visited = false;
        QTimer::singleShot(0, &w, [&] {
            auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!modal) return;
            visited = true;
            modal->findChild<QComboBox*>("wallDirection")->setCurrentIndex(0);
            auto* thickness = modal->findChild<QSpinBox*>("wallThickness");
            auto* ok = modal->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            thickness->setValue(81);
            EXPECT_FALSE(ok->isEnabled());
            EXPECT_LT(dialog->completedSteps(), 4);
            thickness->setValue(16);
            EXPECT_EQ(draft.document().originalBytes(), bytes);
            if (cancel || !ok->isEnabled()) modal->reject();
            else ok->click();
        });
        hollow->trigger();
        ASSERT_TRUE(visited);
        if (cancel) EXPECT_LT(dialog->completedSteps(), 4);
    }
    ASSERT_EQ(dialog->completedSteps(), 4) << dialog->currentHint().toStdString();
    const auto shell = draft.document().originalBytes();
    EXPECT_NE(bytes, shell);
    ASSERT_TRUE(draft.paintFace(0,0,1,"BRICK"));
    studio->refreshDraft();
    EXPECT_EQ(dialog->completedSteps(), 4);
    editor->undo(false);
    EXPECT_EQ(dialog->completedSteps(), 4);
    editor->undo(false);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
    EXPECT_LT(dialog->completedSteps(), 4);
    editor->undo(true);
    ASSERT_EQ(dialog->completedSteps(), 4);
    dialog->advance();
    EXPECT_EQ(dialog->course(), LessonCourse::Texture);
    EXPECT_EQ(draft.document().originalBytes(), shell);
}

TEST(WorkshopLessons, AdaptivePaintKeepsOneExplanationUntilMaterialChanges) {
    Window w;
    w.resize(1440, 900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-128,-128,0}, {128,128,160}, "GRID"));
    studio->refreshDraft();
    editor->showQuestions();
    w.findChild<QAction*>("questionCourse5")->trigger();
    auto* lesson = static_cast<DoorLesson*>(w.findChild<QDialog*>("doorLesson"));
    auto* material = editor->findChild<QLineEdit*>("activeMaterial");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(lesson && material && camera);
    material->clear();
    EXPECT_EQ(lesson->completedSteps(), 1);
    material->setText("GRID");
    EXPECT_EQ(lesson->completedSteps(), 2);
    w.findChild<QAction*>("facePaintTool")->trigger();
    editor->frame();
    QApplication::processEvents();
    const auto bytes = draft.document().originalBytes();
    EXPECT_EQ(lesson->completedSteps(), 3);
    auto* history = w.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history);
    const auto paint = [&] { QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center()); };
    paint();
    paint();
    EXPECT_FALSE(history->toPlainText().contains("分步指导"));
    paint();
    const auto advice = history->toPlainText();
    EXPECT_TRUE(advice.contains("分步指导")) << advice.toStdString();
    EXPECT_TRUE(advice.contains("固体 0 · 面"));
    paint();
    EXPECT_EQ(history->toPlainText(),advice);
    auto* dock = static_cast<AssistantQuestions*>(w.findChild<QDockWidget*>("assistantQuestions"));
    ASSERT_TRUE(dock);
    dock->ask("练习总结");
    EXPECT_TRUE(history->toPlainText().contains("曾经卡住 · 贴图"));
    dock->ask("开始自测");
    EXPECT_TRUE(history->toPlainText().contains("左键取样不会改变墙面的纹理"));
    dock->ask("对");
    EXPECT_TRUE(history->toPlainText().contains("答对了"));
    EXPECT_EQ(draft.document().originalBytes(),bytes);
    material->setText("BRICK");
    EXPECT_FALSE(history->toPlainText().contains("分步指导"));
    paint();
    EXPECT_EQ(lesson->completedSteps(),4);
    EXPECT_FALSE(history->toPlainText().contains("分步指导"));
}

TEST(WorkshopLessons, MaterialChoiceAndSameTextureAreNotAPaint) {
    Window w;
    w.resize(1440, 900);
    w.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({-128,-128,0}, {128,128,160}, "GRID"));
    studio->refreshDraft();
    editor->showQuestions();
    w.findChild<QAction*>("questionCourse5")->trigger();
    auto* lesson = static_cast<DoorLesson*>(w.findChild<QDialog*>("doorLesson"));
    auto* material = editor->findChild<QLineEdit*>("activeMaterial");
    auto* camera = editor->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(lesson && material && camera);
    material->clear();
    EXPECT_EQ(lesson->completedSteps(), 1);
    material->setText("GRID");
    EXPECT_EQ(lesson->completedSteps(), 2);
    w.findChild<QAction*>("facePaintTool")->trigger();
    editor->frame();
    QApplication::processEvents();
    const auto bytes = draft.document().originalBytes();
    EXPECT_EQ(lesson->completedSteps(), 3);
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    EXPECT_EQ(draft.document().originalBytes(), bytes);
    EXPECT_EQ(lesson->completedSteps(), 3);
    ASSERT_EQ(lesson->session().events().last().action, guidance::Action::Paint);
    EXPECT_FALSE(lesson->currentHint().contains("多次贴图"));
    for (int i = 0; i < 3; ++i) QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    const auto repeated = lesson->currentHint();
    EXPECT_TRUE(repeated.contains("多次贴图")) << repeated.toStdString();
    EXPECT_TRUE(repeated.contains("固体 0 · 面"));
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    EXPECT_EQ(lesson->currentHint(), repeated);
    EXPECT_EQ(draft.document().originalBytes(), bytes);
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(w.findChild<QDockWidget*>("assistantQuestions")->grab().save(path + "/m10-paint.png"));
    material->setText("BRICK");
    EXPECT_FALSE(lesson->currentHint().contains("多次贴图"));
    EXPECT_EQ(lesson->completedSteps(), 3);
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    ASSERT_NE(draft.document().originalBytes(), bytes);
    EXPECT_EQ(lesson->completedSteps(), 4);
    EXPECT_TRUE(lesson->currentHint().contains("BRICK"));
    ASSERT_TRUE(draft.createPoint(draft.revision(), {{"classname","light"},{"origin","0 0 128"}}));
    studio->refreshDraft();
    EXPECT_EQ(lesson->completedSteps(), 4);
    editor->undo(false);
    EXPECT_EQ(lesson->completedSteps(), 4);
    editor->undo(false);
    EXPECT_LT(lesson->completedSteps(), 4);
    editor->undo(true);
    EXPECT_EQ(lesson->completedSteps(), 4);
}

TEST(WorkshopLessons, BrushEvidenceFollowsUniqueGeometryAcrossIndexChanges) {
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, {});
    lesson.selectCourse(LessonCourse::Block);
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    ASSERT_TRUE(draft.addBox({0,0,0}, {16,16,16}, "GRID"));
    ASSERT_TRUE(draft.addBox({64,0,0}, {80,16,16}, "GRID"));
    lesson.present(draft, {});
    lesson.committed(LessonCourse::Block, draft, {0,1,-1});
    ASSERT_TRUE(draft.removeBrush(0,0));
    lesson.present(draft, {});
    EXPECT_EQ(lesson.completedSteps(), 4);
    ASSERT_TRUE(draft.removeBrush(0,0));
    lesson.present(draft, {});
    EXPECT_LT(lesson.completedSteps(), 4);
}

TEST(WorkshopLessons, ExplicitLightCheckIsReadOnly) {
    QWidget owner;
    DoorLesson lesson(&owner, [] {}, {});
    lesson.selectCourse(LessonCourse::Brightness);
    for (const auto& [value, expected] : QList<QPair<QByteArray,int>>{
         {"-",1}, {"",2}, {"0",3}, {"255 255 255 0",3}, {"0 0 0 150",3},
         {"256 20 20 100",2}, {"255 0 0 nan",2}, {"200",2}, {"1 2 3",2},
         {"255 255 255 150",4}, {"1 2 3 4\"\n\"_light\" \"1 2 3 4",2}}) {
        const QByteArray field = value == "-" ? QByteArray{} : "\"_light\" \"" + value + "\"\n";
        auto doc = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" \"light\"\n"
                                      "\"origin\" \"2.125 0 36\"\n" + field + "}\n");
        ASSERT_TRUE(doc);
        MapDraft draft(doc.value());
        DoorLessonInput in;
        in.selected = draft.entityIdAt(1);
        lesson.present(draft, in);
        EXPECT_EQ(lesson.completedSteps(), expected) << value.toStdString();
        EXPECT_FALSE(draft.canUndo());
        EXPECT_EQ(draft.document().originalBytes(), doc.value().originalBytes());
        in.selected = -1;
        lesson.present(draft, in);
        EXPECT_LT(lesson.completedSteps(), 4);
        in.selected = draft.entityIdAt(1);
        in.mixed = true;
        lesson.present(draft, in);
        EXPECT_LT(lesson.completedSteps(), 4);
    }
}

TEST(WorkshopLessons, BuildResultNeedsCurrentFullDraftAndCleanReport) {
    Window w;
    w.show();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    BuildEvidence evidence;
    editor->lessonBuild = &evidence;
    editor->showQuestions();
    w.findChild<QAction*>("questionCourse7")->trigger();
    auto* dialog = static_cast<DoorLesson*>(w.findChild<QDialog*>("doorLesson"));
    auto* page = w.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(dialog && page);
    EXPECT_EQ(dialog->completedSteps(), 0);
    BuildRequest req;
    req.draft = BuildMapRevision::capture(draft);
    for (const auto& [status, severity, rule, expected] :
         QList<std::tuple<QString, QString, QString, int>>{
          {"cancelled","","",1}, {"timed_out","","",1}, {"failed","ERROR","compiler.leak",2},
          {"failed","","",2}, {"succeeded","ERROR","compiler.output",2},
          {"succeeded","WARNING","compiler.output",3}, {"succeeded","","",4}}) {
        evidence.begin(req);
        editor->refreshBuildAnswers();
        EXPECT_EQ(dialog->completedSteps(), 1);
        Report report;
        if (!severity.isEmpty()) report.items << Finding{rule, severity, "FAKE_INSTRUCTION", "build.log:9", {}};
        evidence.finish("synthetic", status, report);
        editor->refreshBuildAnswers();
        EXPECT_EQ(dialog->completedSteps(), expected);
        if (severity == "ERROR") EXPECT_FALSE(evidence.summary(&draft).join("").contains("编译成功"));
        EXPECT_FALSE(page->toPlainText().contains("FAKE_INSTRUCTION"));
        EXPECT_EQ(page->toPlainText().contains("点文件"), rule == "compiler.leak");
    }
    for (int mode = 0; mode < 6; ++mode) {
        BuildRequest subset = req;
        if (mode == 0) subset.single = Stage::CSG;
        if (mode == 1) subset.includeVis = false;
        if (mode == 2) subset.includeRad = false;
        if (mode == 3) subset.includeCsg = false;
        if (mode == 4) subset.includeBsp = false;
        if (mode == 5) {
            subset.includeBsp = subset.includeVis = subset.includeRad = false;
            subset.options.onlyEntities = true;
        }
        evidence.begin(subset);
        evidence.finish("synthetic", "succeeded", {});
        editor->refreshBuildAnswers();
        EXPECT_LT(dialog->completedSteps(), 4);
        const auto expected = mode == 5 ? "仅更新实体" : "局部编译";
        EXPECT_TRUE(dialog->currentHint().contains(expected));
        EXPECT_TRUE(evidence.summary(&draft).join("").contains(expected));
    }
    MapDraft other(draft.document());
    EXPECT_EQ(evidence.state(other), BuildEvidence::State::Missing);
    ASSERT_TRUE(draft.addBox({0,0,0}, {16,16,16}, "GRID"));
    studio->refreshDraft();
    EXPECT_EQ(evidence.state(draft), BuildEvidence::State::Stale);
    EXPECT_LT(dialog->completedSteps(), 4);
    req.draft = BuildMapRevision::capture(draft);
    req.map2Curve.emplace();
    evidence.begin(req);
    evidence.finish("synthetic", "succeeded", {});
    editor->refreshBuildAnswers();
    EXPECT_EQ(evidence.state(draft), BuildEvidence::State::Derived);
    EXPECT_LT(dialog->completedSteps(), 4);
    editor->lessonBuild = nullptr;
}
} // namespace
} // namespace gams
