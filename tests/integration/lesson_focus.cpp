#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/viewport_layout.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QDialog>
#include <QDockWidget>
#include <QFile>
#include <QLineEdit>
#include <QMdiSubWindow>
#include <QPainter>
#include <QProgressBar>
#include <QTest>
#include <QTextBrowser>
#include <QToolBar>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(LessonFocus, OffscreenPointUsesTheCorrectEdgeAndVerticalFaceStaysALine) {
    QImage image(320,200,QImage::Format_RGB32);
    const auto count = [&](QRect area) {
        int pixels = 0;
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x)
                if (image.pixel(x,y) == qRgb(72,217,255)) ++pixels;
        return pixels;
    };
    const auto render = [&](QPointF point) {
        image.fill(Qt::black);
        QPainter painter(&image);
        drawLessonTarget(painter, image.rect(), LessonTarget{42}, {}, point, {});
    };
    render({4096,100});
    EXPECT_GT(count({294,88,26,24}), 30);
    EXPECT_EQ(count({0,0,160,200}), 0);
    render({160,-800});
    EXPECT_GT(count({148,0,24,26}), 30);
    EXPECT_EQ(count({0,100,320,100}), 0);
    render({100,120});
    EXPECT_GT(count({85,105,30,30}), 60);
    EXPECT_EQ(image.pixel(100,120), qRgb(0,0,0));
    image.fill(Qt::black);
    {
        QPainter painter(&image);
        const QPolygonF face{{32,45},{32,45},{32,145},{32,145}};
        drawLessonTarget(painter, image.rect(), LessonTarget{-1,{0,1,2}}, {}, {}, face);
    }
    EXPECT_GT(count({30,45,5,100}), 120);
    EXPECT_EQ(count({48,0,272,200}), 0);
}

TEST(LessonFocus, SingleLampFollowsExplicitHelpAndOnlyUsesTheTopView) {
    QWidget owner;
    QWidget top(&owner);
    owner.show();
    top.show();
    DoorLesson lesson(&owner, [] {}, {});
    lesson.selectCourse(LessonCourse::Brightness);
    MapDraft draft(MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value());
    auto lamp = draft.createPoint(draft.revision(), {{"classname","light"},{"origin","20 30 80"},{"_light","0"}});
    ASSERT_TRUE(lamp);
    DoorLessonInput input;
    input.selected = lamp.value();
    lesson.present(draft, input);
    lesson.showHint();
    EXPECT_TRUE(lesson.helpText().contains("二维顶视图"));
    EXPECT_EQ(lesson.highlightedEntity(&top), -1);
    lesson.topView = [&] { return &top; };
    lesson.present(draft, input);
    EXPECT_EQ(lesson.highlightedEntity(&top), lamp.value());
    input.walking = true;
    lesson.present(draft, input);
    EXPECT_EQ(lesson.highlightedEntity(&top), -1);
    input.walking = false;
    lesson.present(draft, input);
    EXPECT_EQ(lesson.highlightedEntity(&top), lamp.value());
    input.mixed = true;
    lesson.present(draft, input);
    EXPECT_EQ(lesson.highlightedEntity(&top), -1);
    EXPECT_EQ(draft.firstValue(lamp.value(), "_light"), "0");
}

TEST(LessonFocus, BuiltInCoursesHaveValidPracticeAndNextLessons) {
    ASSERT_EQ(lessonList().size(), 9);
    for (const auto& info : lessonList()) {
        EXPECT_FALSE(info.title.isEmpty());
        EXPECT_FALSE(info.anchors.isEmpty());
        if (!info.practice.isEmpty()) EXPECT_TRUE(QFile::exists(":/lessons/" + info.practice));
        QSet<int> seen;
        auto next = info.next;
        while (next) {
            ASSERT_FALSE(seen.contains(int(*next)));
            seen.insert(int(*next));
            next = lessonInfo(*next).next;
        }
    }
    EXPECT_EQ(lessonInfo(LessonCourse::Block).next, LessonCourse::Bind);
    EXPECT_EQ(lessonInfo(LessonCourse::Bind).next, LessonCourse::Door);
    EXPECT_FALSE(lessonInfo(LessonCourse::Door).next);
}

TEST(LessonFocus, HighlightsToolbarThenGridAndSuspendsForModalPauseAndClose) {
    Window w;
    w.resize(1440, 900);
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    auto* rail = w.findChild<QToolBar*>("mapToolsBar");
    auto* action = w.findChild<QAction*>("blockTool");
    auto* studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(top && rail && action && studio && studio->activeDraft());
    auto* button = rail->widgetForAction(action);
    ASSERT_TRUE(button && button->isVisible());
    const auto revision = studio->activeDraft()->revision();
    editor->showDoorLesson();
    auto* dialog = w.findChild<QDialog*>("doorLesson");
    auto* help = w.findChild<QPushButton*>("lessonHelp");
    auto* pause = w.findChild<QPushButton*>("lessonPause");
    auto* course = w.findChild<QComboBox*>("lessonCourse");
    ASSERT_TRUE(dialog && help && pause && course);
    course->setCurrentIndex(int(LessonCourse::Block));
    action->setShortcut(QKeySequence("Ctrl+Alt+B"));
    QApplication::processEvents();
    EXPECT_TRUE(w.findChild<QLabel*>("lessonTask")->text().contains("Ctrl+Alt+B"));
    help->click();
    auto* frame = button->findChild<QWidget*>("lessonHighlight");
    ASSERT_TRUE(frame && frame->isVisible());
    EXPECT_TRUE(frame->testAttribute(Qt::WA_TransparentForMouseEvents));
    EXPECT_EQ(frame->geometry(), button->rect());
    EXPECT_EQ(frame->focusPolicy(), Qt::NoFocus);
    QDialog modal(&w);
    modal.setWindowModality(Qt::ApplicationModal);
    modal.show();
    QApplication::processEvents();
    EXPECT_FALSE(frame->isVisible());
    modal.reject();
    QApplication::processEvents();
    EXPECT_TRUE(frame->isVisible());
    QTest::mouseClick(button, Qt::LeftButton);
    QApplication::processEvents();
    EXPECT_FALSE(button->findChild<QWidget*>("lessonHighlight"));
    frame = top->findChild<QWidget*>("lessonHighlight");
    ASSERT_TRUE(frame && frame->isVisible());
    w.resize(1180, 760);
    QApplication::processEvents();
    EXPECT_EQ(frame->geometry(), top->rect());
    pause->click();
    EXPECT_FALSE(top->findChild<QWidget*>("lessonHighlight"));
    pause->click();
    help->click();
    ASSERT_TRUE(top->findChild<QWidget*>("lessonHighlight"));
    dialog->close();
    EXPECT_FALSE(top->findChild<QWidget*>("lessonHighlight"));
    EXPECT_EQ(studio->activeDraft()->revision(), revision);
}

TEST(LessonFocus, DockMovesKeepsDraftInputAndAdvancesOnlyAfterRealEdits) {
    Window w;
    w.resize(1440, 900);
    w.show();
    w.activateWindow();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(w.centralWidget());
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    auto* dock = w.findChild<QDockWidget*>("assistantQuestions");
    auto* entry = w.findChild<QLineEdit*>("questionInput");
    auto* next = w.findChild<QPushButton*>("questionNext");
    auto* stuck = w.findChild<QPushButton*>("questionStuck");
    auto* tool = w.findChild<QComboBox*>("editorTool");
    auto* type = w.findChild<QComboBox*>("editorBrushClass");
    auto* bind = w.findChild<QPushButton*>("brushToEntity");
    auto* props = w.findChild<QDockWidget*>("mapPropertiesDock");
    auto* page = w.findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(dock && top && entry && next && stuck && tool && type && bind && props && page);
    w.findChild<QAction*>("questionCourse1")->trigger();
    EXPECT_FALSE(next->isVisible());
    entry->setText("保留这个问题");
    dock->setFloating(true);
    QApplication::processEvents();
    EXPECT_TRUE(dock->isFloating() && stuck->isVisible());
    dock->setFloating(false);
    w.addDockWidget(Qt::LeftDockWidgetArea, dock);
    QApplication::processEvents();
    EXPECT_EQ(w.dockWidgetArea(dock), Qt::LeftDockWidgetArea);
    EXPECT_EQ(entry->text(), "保留这个问题");
    tool->setCurrentIndex(1);
    const auto p = top->rect().center();
    QTest::mousePress(top, Qt::LeftButton, {}, p);
    QTest::mouseMove(top, p + QPoint(64,64));
    QTest::mouseRelease(top, Qt::LeftButton, {}, p + QPoint(64,64));
    EXPECT_FALSE(next->isVisible());
    QTest::keyClick(top, Qt::Key_Return);
    ASSERT_TRUE(next->isVisible());
    editor->undo(false);
    EXPECT_FALSE(next->isVisible());
    editor->undo(true);
    ASSERT_TRUE(next->isVisible());
    tool->setCurrentIndex(0);
    editor->locateEntity(0, false);
    next->click();
    type->setCurrentText("func_door");
    props->hide();
    stuck->click();
    EXPECT_TRUE(page->toPlainText().contains("F6"));
    props->show();
    QApplication::processEvents();
    auto* frame = bind->findChild<QWidget*>("lessonHighlight");
    ASSERT_TRUE(frame && frame->isVisible()) << page->toPlainText().toStdString();
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) ASSERT_TRUE(w.grab().save(output + "/m3-bind.png"));
    QTest::mouseClick(bind, Qt::LeftButton);
    ASSERT_TRUE(next->isVisible());
    EXPECT_FALSE(bind->findChild<QWidget*>("lessonHighlight"));
    next->click();
    EXPECT_TRUE(page->toPlainText().contains("按钮控制滑动门"));
    EXPECT_EQ(w.findChild<QProgressBar*>("questionProgress")->value(), 1);
}

TEST(LessonFocus, SwitchingDocumentsClearsHighlightsAndResumesOnlyTheOriginalCourse) {
    MapWorkspace workspace;
    workspace.resize(1440, 900);
    workspace.show();
    QApplication::processEvents();
    auto* original = workspace.activeDocument();
    original->findChild<QAction*>("questionCourse1")->trigger();
    original->findChild<QPushButton*>("questionStuck")->click();
    ASSERT_TRUE(original->findChild<QWidget*>("lessonHighlight"));
    auto other = workspace.open([](Window&) { return Result<bool>(true); });
    ASSERT_TRUE(other);
    QApplication::processEvents();
    EXPECT_FALSE(original->findChild<QWidget*>("lessonHighlight"));
    EXPECT_FALSE(other.value()->findChild<QProgressBar*>("questionProgress")->isVisible());
    workspace.activate(original);
    QApplication::processEvents();
    auto* page = original->findChild<QTextBrowser*>("questionHistory");
    EXPECT_TRUE(page->toPlainText().contains("已暂停跟练"));
    original->findChild<QPushButton*>("questionPause")->click();
    EXPECT_TRUE(page->toPlainText().contains("Shift+B"));
}
} // namespace
} // namespace gams
