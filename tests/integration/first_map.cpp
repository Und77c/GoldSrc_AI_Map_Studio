#include "apps/desktop/assistant_questions.h"
#include <QTabBar>
#include "apps/desktop/door_lesson.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/mountain_join.h"
#include "apps/desktop/window.h"
#include "apps/desktop/viewport_layout.h"
#include "services/tutorials/reading.h"
#include <QAction>
#include <QDoubleSpinBox>
#include <QEnterEvent>
#include <QMenu>
#include <QListView>
#include <QListWidget>
#include <QCheckBox>
#include <QDialog>
#include <QTableWidget>
#include <QMdiSubWindow>
#include <QToolBar>
#include <QToolButton>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QLineEdit>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTest>
#include <QTextBrowser>
#include <QTimer>
#include <gtest/gtest.h>

namespace gams {
namespace {
int interiorPixels(QWidget* view, QRgb color) {
    const auto image = view->grab().toImage();
    const auto margin = qRound(10 * image.devicePixelRatio());
    int count = 0;
    for (int y = margin; y < image.height() - margin; ++y)
        for (int x = margin; x < image.width() - margin; ++x)
            if (image.pixel(x,y) == color) ++count;
    return count;
}

TEST(BeginnerGuide, CompactChatKeepsActionsAndPreviewsAllToolsWithoutEditing) {
    MapWorkspace host;
    host.show();
    host.offerBeginnerGuide();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* panel = w->findChild<QDockWidget*>("assistantQuestions");
    ASSERT_TRUE(panel);
    auto* header = panel->findChild<QPushButton*>("questionOptions");
    auto* drawer = panel->findChild<QWidget*>("questionOptionsPanel");
    auto* guide = panel->findChild<QPushButton*>("mapBeginner");
    auto* page = panel->findChild<QTextBrowser*>("questionHistory");
    auto* input = panel->findChild<QLineEdit*>("questionInput");
    auto* skip = panel->findChild<QPushButton*>("beginnerSkip");
    ASSERT_TRUE(header && drawer && guide && page && input && skip);
    ASSERT_TRUE(skip->isVisible());
    EXPECT_FALSE(page->isVisible() || input->isVisible() || header->isVisible());
    skip->click();
    const auto visibleButtons = [panel] {
        QStringList result;
        for (auto* button : panel->findChildren<QPushButton*>())
            if (button->isVisible()) result << button->objectName();
        result.sort();
        return result;
    };
    EXPECT_FALSE(input->isVisible());
    static_cast<AssistantQuestions*>(panel)->setApiState(AssistantQuestions::ApiState::Enabled);
    panel->findChild<QTabBar*>("assistantTabs")->setCurrentIndex(1);
    const QStringList basic{"askQuestion", "questionOptions"};
    EXPECT_EQ(visibleButtons(), basic);
    ASSERT_TRUE(input->isVisible());
    const auto capture = [&](const QString& name) {
        const auto folder = qEnvironmentVariable("GAMS_BEGINNER_QA");
        if (!folder.isEmpty()) {
            QApplication::processEvents();
            EXPECT_TRUE(host.grab().save(QDir(folder).filePath(name + ".png")));
        }
    };
    capture("simple-chat");
    header->click();
    EXPECT_TRUE(drawer->isVisible());
    auto* quick = panel->findChild<QPushButton*>("questionQuick");
    ASSERT_TRUE(quick && quick->isVisible() && quick->menu());
    EXPECT_LE(quick->menu()->actions().size(), 7);
    auto* inspect = quick->menu()->findChild<QAction*>("questionInspect");
    ASSERT_TRUE(inspect);
    inspect->trigger();
    EXPECT_FALSE(drawer->isVisible());
    header->click();
    auto* clear = panel->findChild<QPushButton*>("clearQuestions");
    ASSERT_TRUE(clear && clear->isVisible());
    clear->click();
    EXPECT_EQ(visibleButtons(), basic);
    input->setText("origin");
    const auto before = page->toPlainText();
    const auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    auto* tools = w->findChild<QToolBar*>("mapToolsBar");
    auto* mode = w->findChild<QComboBox*>("editorTool");
    auto* title = panel->findChild<QLabel*>("toolGuideTitle");
    auto* usage = panel->findChild<QLabel*>("toolGuideUsage");
    ASSERT_TRUE(tools && mode && title && usage);
    const auto initial = mode->currentIndex();
    int count = 0;
    for (auto* action : tools->actions()) {
        if (action->isSeparator()) continue;
        auto* button = tools->widgetForAction(action);
        ASSERT_TRUE(button);
        QEnterEvent enter({}, {}, {});
        QApplication::sendEvent(button, &enter);
        EXPECT_TRUE(title->isVisible());
        EXPECT_TRUE(title->text().contains(action->text()));
        EXPECT_FALSE(usage->text().isEmpty());
        EXPECT_EQ(usage->text(), action->whatsThis());
        if (action->objectName() == "pointTool") capture("tool-preview");
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(button, &leave);
        EXPECT_FALSE(title->isVisible());
        ++count;
    }
    EXPECT_EQ(count, 11);
    EXPECT_EQ(mode->currentIndex(), initial);
    EXPECT_EQ(input->text(), "origin");
    EXPECT_EQ(page->toPlainText(), before);
    auto* chat = static_cast<AssistantQuestions*>(panel);
    chat->ask("这个工具怎么用？");
    EXPECT_TRUE(page->toPlainText().contains("选中和移动物体"));
    auto* block = w->findChild<QAction*>("blockTool");
    block->setShortcut(QKeySequence("Ctrl+Alt+B"));
    chat->ask("方块工具怎么用");
    EXPECT_TRUE(page->toPlainText().contains("Ctrl+Alt+B"));
    chat->ask("Shift+E 怎么用？");
    EXPECT_TRUE(page->toPlainText().contains("放置出生点或灯"));
    EXPECT_EQ(mode->currentIndex(), initial);
    EXPECT_EQ(draft->revision(), revision);
    panel->findChild<QTabBar*>("assistantTabs")->setCurrentIndex(0);
    panel->findChild<QTabBar*>("mapSections")->setCurrentIndex(2);
    ASSERT_TRUE(guide->isVisible());
    guide->click();
    EXPECT_TRUE(skip->isVisible());
    skip->click();
    EXPECT_EQ(input->text(), "origin");
}

TEST(BeginnerGuide, OperationGuideFindsEveryTopicAndSeparatesStepsFromPlayback) {
    MapWorkspace host;
    host.show();
    host.offerBeginnerGuide();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* chat = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    const auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = draft->revision();
    auto* welcome = chat->findChild<QPushButton*>("beginnerOperations");
    ASSERT_TRUE(welcome && welcome->isVisible());
    w->findChild<QAction*>("blockTool")->setShortcut(QKeySequence("Ctrl+Alt+B"));
    welcome->click();
    auto* guide = chat->findChild<QDialog*>("operationGuide");
    ASSERT_TRUE(guide && guide->isVisible());
    auto* search = guide->findChild<QLineEdit*>("operationSearch");
    auto* list = guide->findChild<QListWidget*>();
    auto* preview = guide->findChild<QTextBrowser*>();
    auto* live = guide->findChild<QPushButton*>("operationPlay");
    auto* steps = guide->findChild<QPushButton*>("operationSteps");
    auto* demos = guide->findChild<QCheckBox*>();
    auto* group = guide->findChild<QComboBox*>();
    ASSERT_TRUE(search && list && preview && live && steps && demos && group);
    EXPECT_EQ(group->count(), 7);
    ASSERT_GE(list->count(), 88);
    const auto folder = qEnvironmentVariable("GAMS_BEGINNER_QA");
    ASSERT_TRUE(list->currentItem());
    EXPECT_EQ(list->currentItem()->text(), "画方块");
    int playable = 0;
    for (int i = 0; i < list->count(); ++i) {
        list->setCurrentRow(i);
        const auto text = preview->toPlainText();
        EXPECT_TRUE(text.contains(list->item(i)->text()) && text.contains("1. ") && !text.contains("%1"));
        EXPECT_TRUE(steps->isEnabled());
        EXPECT_EQ(text.contains("播放时看什么"), live->isVisible());
        if (live->isVisible()) ++playable;
    }
    EXPECT_EQ(playable, 12);
    search->setText("放出生点");
    EXPECT_TRUE(preview->toPlainText().contains("玩家进入地图"));
    EXPECT_FALSE(live->isVisible());
    search->setText("放灯");
    EXPECT_TRUE(live->isVisible() && preview->toPlainText().contains("一盏灯"));
    search->setText("怎么画墙？");
    ASSERT_TRUE(list->currentItem());
    EXPECT_EQ(list->currentItem()->text(), "画方块");
    EXPECT_TRUE(live->isVisible() && preview->toPlainText().contains("Ctrl+Alt+B"));
    auto* reading = guide->findChild<QPushButton*>("relatedLesson");
    ASSERT_TRUE(reading && reading->isVisible());
    reading->click();
    auto* library = guide->findChild<QDialog*>("sourceLessons");
    ASSERT_TRUE(library && library->isVisible());
    EXPECT_TRUE(library->findChild<QTextBrowser*>()->toPlainText().contains("凸固体"));
    library->reject();
    EXPECT_EQ(list->currentItem()->text(), "画方块");
    if (!folder.isEmpty()) {
        QApplication::processEvents();
        EXPECT_TRUE(guide->grab().save(QDir(folder).filePath("operation-guide.png")));
    }
    search->setText("Ctrl + C");
    EXPECT_FALSE(reading->isVisible());
    EXPECT_TRUE(preview->toPlainText().contains("复制物体"));
    EXPECT_FALSE(live->isVisible());
    demos->click();
    EXPECT_FALSE(steps->isEnabled() || live->isVisible());
    EXPECT_TRUE(preview->toPlainText().contains("没有找到"));
    demos->click();
    group->setCurrentIndex(6);
    EXPECT_FALSE(steps->isEnabled());
    search->setText("F9");
    EXPECT_TRUE(preview->toPlainText().contains("编译地图"));
    steps->click();
    EXPECT_TRUE(chat->findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("第 1/"));
    EXPECT_EQ(host.activeDocument(), w);
    EXPECT_EQ(draft->revision(), before);
}

TEST(BeginnerGuide, PointLinkPracticeUsesRealControlsOnAnIndependentMap) {
    MapWorkspace host;
    host.resize(1440,900);
    host.show();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    const auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = draft->revision();
    auto* chat = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    chat->ask("如何对齐两个物体？");
    auto* history = chat->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history && history->toPlainText().contains("在新图练习对齐两个方块"));
    chat->findChild<QPushButton*>("mapOperations")->click();
    auto* guide = chat->findChild<QDialog*>("operationGuide");
    ASSERT_TRUE(guide);
    guide->findChild<QLineEdit*>("operationSearch")->setText("点对点连接");
    auto* exercise = guide->findChild<QPushButton*>("operationPointLinkPractice");
    ASSERT_TRUE(exercise && exercise->isVisible());
    EXPECT_TRUE(guide->findChild<QTextBrowser*>()->toPlainText().contains("蓝色圆点"));
    const auto out = qEnvironmentVariable("GAMS_ALIGN_SHOTS");
    if (!out.isEmpty()) EXPECT_TRUE(guide->grab().save(out+"/guide.png"));
    exercise->click();
    auto* page = host.activeDocument();
    ASSERT_NE(page,w);
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(page->centralWidget());
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    auto* link = editor->findChild<QPushButton*>("pointLinkButton");
    auto* help = editor->findChild<QLabel*>("pointLinkHelp");
    ASSERT_TRUE(top && top->isVisible() && link && link->isChecked() && help && help->isVisible());
    ASSERT_EQ(editor->brushScene().brushes.size(),2);
    if (!out.isEmpty()) EXPECT_TRUE(host.grab().save(out+"/practice.png"));
    const float scale = std::min(2.f,.82f*std::min(top->width()/256.f,top->height()/128.f));
    auto at = [&](int x,int y) { return QPoint(qRound(top->width()*.5+x*scale),qRound(top->height()*.5-y*scale)); };
    QTest::mouseClick(top,Qt::LeftButton,{},at(-48,16));
    ASSERT_TRUE(help->text().contains("2/2")) << help->text().toStdString() << " " << top->width() << "x" << top->height();
    const auto target = at(48,48);
    QMouseEvent move(QEvent::MouseMove,QPointF(target),QPointF(top->mapToGlobal(target)),
                     Qt::NoButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(top,&move);
    EXPECT_TRUE(help->text().contains("96 32 0"));
    if (!out.isEmpty()) EXPECT_TRUE(host.grab().save(out+"/practice-preview.png"));
    QTest::mouseClick(top,Qt::LeftButton,{},at(48,48));
    EXPECT_FALSE(link->isChecked());
    EXPECT_EQ(editor->brushScene().brushes[0].high,QVector3D(48,48,32));
    EXPECT_EQ(editor->brushScene().brushes[1].low,QVector3D(48,-16,0));
    bool completed = false;
    for (auto* label : editor->findChildren<QLabel*>())
        if (label->isVisible() && label->text().contains("练习完成")) completed = true;
    EXPECT_TRUE(completed);
    EXPECT_EQ(draft->revision(),before);
}

TEST(BeginnerGuide, OperationGuideFromAssistantOpensSingleDemoInSeparatePracticeMap) {
    MapWorkspace host;
    host.show();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    const auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = draft->revision();
    auto* chat = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    auto* open = chat->findChild<QPushButton*>("mapOperations");
    ASSERT_TRUE(open && open->isVisible());
    open->click();
    auto* guide = chat->findChild<QDialog*>("operationGuide");
    ASSERT_TRUE(guide);
    const auto folder = qEnvironmentVariable("GAMS_BEGINNER_QA");
    if (!folder.isEmpty()) {
        QApplication::processEvents();
        EXPECT_TRUE(guide->grab().save(QDir(folder).filePath("operation-home.png")));
    }
    guide->findChild<QLineEdit*>("operationSearch")->setText("画墙");
    guide->findChild<QPushButton*>("operationPlay")->click();
    auto* practice = host.activeDocument();
    ASSERT_NE(practice, w);
    // The practice window restores its layout before the queued demonstration starts.
    QApplication::processEvents();
    auto* progress = practice->findChild<QProgressBar*>("demoProgress");
    ASSERT_TRUE(progress);
    EXPECT_EQ(progress->maximum(), 1);
    practice->findChild<QPushButton*>("practiceEnd")->click();
    EXPECT_EQ(draft->revision(), before);
}

TEST(BeginnerGuide, SourceLessonsCoverBothCatalogsAndExplainEveryQuizOffline) {
    MapWorkspace host;
    host.show();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* chat = w->findChild<QDockWidget*>("assistantQuestions");
    const auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    chat->findChild<QTabBar*>("mapSections")->setCurrentIndex(2);
    auto* open = chat->findChild<QPushButton*>("mapSourceLessons");
    ASSERT_TRUE(open && open->isVisible());
    open->click();
    auto* dialog = chat->findChild<QDialog*>("sourceLessons");
    ASSERT_TRUE(dialog && dialog->isVisible());
    auto* source = dialog->findChild<QComboBox*>();
    auto* topics = dialog->findChild<QListWidget*>();
    auto* page = dialog->findChild<QTextBrowser*>();
    auto* search = dialog->findChild<QLineEdit*>();
    auto* a = dialog->findChild<QPushButton*>("quizA");
    auto* b = dialog->findChild<QPushButton*>("quizB");
    auto* result = dialog->findChild<QLabel*>("lessonFeedback");
    auto* link = dialog->findChild<QPushButton*>("lessonOriginal");
    ASSERT_TRUE(source && topics && page && search && a && b && result && link);
    QHash<QString,QJsonObject> articles;
    for (const auto& value : tutorials::catalog()["articles"].toArray()) {
        const auto article = value.toObject();
        const auto site = article["site"].toString();
        if (site == "THE303" || site == "TWHL") articles.insert(article["url"].toString(), article);
    }
    ASSERT_EQ(articles.size(), 23);
    int illustrated = 0;
    for (int site : {1, 2}) {
        source->setCurrentIndex(site);
        EXPECT_EQ(topics->count(), site == 1 ? 12 : 11);
        for (int i = 0; i < topics->count(); ++i) {
            topics->setCurrentRow(i);
            const auto url = link->toolTip();
            SCOPED_TRACE(url.toStdString());
            ASSERT_TRUE(articles.contains(url));
            const auto article = articles.take(url);
            EXPECT_EQ(article["site"].toString(), site == 1 ? "THE303" : "TWHL");
            EXPECT_TRUE(page->toPlainText().contains(article["title"].toString()));
            EXPECT_TRUE(page->toPlainText().contains(tutorials::sourceDigest(url).left(12)));
            EXPECT_TRUE(page->toPlainText().contains("动手试试"));
            const auto diagram = QUrl("diagram:" + article["id"].toString());
            if (page->toHtml().contains(diagram.toString())) {
                const auto image = page->document()->resource(QTextDocument::ImageResource, diagram).value<QImage>();
                EXPECT_FALSE(image.isNull());
                ++illustrated;
            }
            EXPECT_TRUE(result->text().isEmpty());
            ASSERT_TRUE(a->isVisible() && b->isVisible() && a->text() != b->text());
            a->click();
            const auto first = result->text();
            b->click();
            EXPECT_NE(first.startsWith("答对了"), result->text().startsWith("答对了"));
            EXPECT_GT(first.size(), 10);
            EXPECT_GT(result->text().size(), 10);
        }
    }
    EXPECT_TRUE(articles.isEmpty());
    EXPECT_EQ(illustrated, 8);
    search->setText("铁丝网");
    EXPECT_EQ(topics->count(), 0);
    EXPECT_FALSE(link->isEnabled() || a->isVisible() || b->isVisible());
    EXPECT_TRUE(result->text().isEmpty());
    source->setCurrentIndex(0);
    ASSERT_EQ(topics->count(), 1);
    EXPECT_TRUE(page->toPlainText().contains("{FENCE"));
    const auto folder = qEnvironmentVariable("GAMS_BEGINNER_QA");
    if (!folder.isEmpty()) {
        search->clear();
        source->setCurrentIndex(1);
        a->click();
        QApplication::processEvents();
        EXPECT_TRUE(dialog->grab().save(QDir(folder).filePath("the303.png")));
        source->setCurrentIndex(2);
        QApplication::processEvents();
        EXPECT_TRUE(dialog->grab().save(QDir(folder).filePath("twhl.png")));
        topics->setCurrentRow(2);
        QApplication::processEvents();
        EXPECT_TRUE(dialog->grab().save(QDir(folder).filePath("door.png")));
    }
    dialog->reject();
    EXPECT_EQ(host.activeDocument(), w);
    EXPECT_EQ(draft->revision(), revision);
}

TEST(BeginnerGuide, CaseLessonsPreviewDoesNotAwardProgressAndLaunchesEachFreshMap) {
    for (int choice : {0, 1, 2}) {
        SCOPED_TRACE(choice);
        MapWorkspace host;
        host.show();
        if (!choice) host.offerBeginnerGuide();
        QApplication::processEvents();
        auto* w = host.activeDocument();
        const auto* original = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
        const auto before = original->revision();
        auto* cases = w->findChild<QPushButton*>(choice ? "mapExamples" : "beginnerExamples");
        ASSERT_TRUE(cases && cases->isVisible());
        cases->click();
        auto* guide = w->findChild<QDialog*>("lessonExamples");
        ASSERT_TRUE(guide && guide->isVisible());
        auto* course = guide->findChild<QComboBox*>();
        auto* list = guide->findChild<QListWidget*>();
        auto* read = guide->findChild<QTextBrowser*>();
        auto* watch = guide->findChild<QPushButton*>("exampleWatch");
        auto* launch = guide->findChild<QPushButton*>("exampleStart");
        ASSERT_TRUE(course && list && read && watch && launch);
        ASSERT_EQ(course->count(), 3);
        course->setCurrentIndex(choice);
        ASSERT_EQ(list->count(), choice == 0 ? 2 : choice == 1 ? 6 : 3);
        for (int row = 0; row < list->count(); ++row) {
            list->setCurrentRow(row);
            const auto text = read->toPlainText();
            EXPECT_TRUE(text.contains("做对了") && text.contains("卡住了"));
            EXPECT_EQ(watch->isVisible(), choice != 2 && (row == 0 || (choice == 1 && (row == 1 || row == 3))));
        }
        if (choice == 0) EXPECT_TRUE(read->toPlainText().contains("出生点"));
        if (choice == 1) EXPECT_TRUE(read->toPlainText().contains("F9"));
        if (choice == 2) EXPECT_TRUE(read->toPlainText().contains("F5"));
        const int selected = choice == 1 ? 1 : 0;
        list->setCurrentRow(selected);
        auto* related = guide->findChild<QPushButton*>("relatedLesson");
        ASSERT_TRUE(related && related->isVisible());
        related->click();
        auto* library = guide->findChild<QDialog*>("sourceLessons");
        ASSERT_TRUE(library);
        const auto title = library->findChild<QTextBrowser*>()->toPlainText();
        EXPECT_TRUE(title.contains(choice == 0 ? "沿点文件找漏点" : choice == 1 ? "把自己的图片贴上墙" : "让按钮打开滑动门"));
        library->reject();
        EXPECT_EQ(list->currentRow(), selected);
        list->setCurrentRow(list->count() - 1);
        const auto folder = qEnvironmentVariable("GAMS_BEGINNER_QA");
        if (!folder.isEmpty()) {
            if (choice == 1) list->setCurrentRow(1);
            QApplication::processEvents();
            EXPECT_TRUE(guide->grab().save(QDir(folder).filePath(QString("lesson-%1.png").arg(choice))));
        }
        EXPECT_EQ(w, host.activeDocument());
        launch->click();
        QApplication::processEvents();
        auto* practice = host.activeDocument();
        ASSERT_NE(practice, w);
        auto* lesson = static_cast<DoorLesson*>(practice->findChild<QDialog*>("doorLesson"));
        ASSERT_TRUE(lesson);
        EXPECT_EQ(lesson->course(), choice == 2 ? LessonCourse::Door : LessonCourse::FirstMap);
        EXPECT_EQ(lesson->totalSteps(), choice == 0 ? 2 : choice == 1 ? 6 : 4);
        if (choice != 2) {
            ASSERT_TRUE(lesson->guidingBeginner() && lesson->roomProgress());
            EXPECT_TRUE(lesson->roomProgress()->wants(FirstMapProgress::Spawn));
            EXPECT_EQ(lesson->roomProgress()->wants(FirstMapProgress::Texture), choice == 1);
            EXPECT_EQ(lesson->completedSteps(), 0);
        }
        auto* explain = practice->findChild<QPushButton*>("lessonExplain");
        ASSERT_TRUE(explain && explain->isVisible());
        const int done = lesson->completedSteps();
        explain->click();
        auto* detail = practice->findChild<QDialog*>("lessonExamples");
        ASSERT_TRUE(detail && detail->isVisible());
        EXPECT_EQ(detail->findChild<QListWidget*>()->currentRow(), 0);
        EXPECT_FALSE(detail->findChild<QPushButton*>("exampleStart")->isVisible());
        detail->reject();
        EXPECT_EQ(lesson->completedSteps(), done);
        EXPECT_EQ(original->revision(), before);
    }
}

TEST(BeginnerGuide, CaseLessonsStarterCanFinishWithoutTextureOrBuildAndUndoReturnsToSpawn) {
    MapWorkspace host;
    host.show();
    QApplication::processEvents();
    auto* original = host.activeDocument();
    auto* cases = original->findChild<QPushButton*>("mapExamples");
    ASSERT_TRUE(cases);
    cases->click();
    auto* start = original->findChild<QPushButton*>("exampleStart");
    ASSERT_TRUE(start);
    start->click();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    ASSERT_NE(original, w);
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* lesson = static_cast<DoorLesson*>(w->findChild<QDialog*>("doorLesson"));
    ASSERT_TRUE(lesson && lesson->guidingBeginner());
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    ASSERT_TRUE(top);
    w->findChild<QAction*>("blockTool")->trigger();
    w->findChild<QDoubleSpinBox*>("primitiveThickness")->setValue(160);
    auto* tiles = w->findChild<QListView*>("dockMaterialTiles");
    const auto brick = tiles->model()->index(0, 0);
    QTest::mouseClick(tiles->viewport(), Qt::LeftButton, {}, tiles->visualRect(brick).center());
    const auto center = top->rect().center();
    const auto delta = QPoint(top->width()/3, top->height()/3);
    QTest::mousePress(top, Qt::LeftButton, {}, center - delta);
    QTest::mouseMove(top, center + delta);
    QTest::mouseRelease(top, Qt::LeftButton, {}, center + delta);
    QTest::keyClick(top, Qt::Key_Return);
    QTimer::singleShot(0, w, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    w->findChild<QPushButton*>("hollowBrushButton")->click();
    ASSERT_EQ(lesson->completedSteps(), 1) << lesson->currentHint().toStdString();
    ASSERT_EQ(lesson->roomProgress()->displayed(), FirstMapProgress::Spawn);
    ASSERT_EQ(lesson->beginnerTarget(), "lessonFitMap");
    w->findChild<QPushButton*>("lessonFitMap")->click();
    ASSERT_EQ(lesson->beginnerTarget(), "pointTool");
    w->findChild<QAction*>("pointTool")->trigger();
    auto* type = w->findChild<QComboBox*>("editorPointClass");
    type->setCurrentIndex(type->findText(type->findText("info_player_start") >= 0 ?
                                        "info_player_start" : "info_player_deathmatch"));
    QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
    ASSERT_EQ(lesson->completedSteps(), 2) << lesson->currentHint().toStdString();
    EXPECT_TRUE(lesson->currentHint().contains("F5"));
    EXPECT_FALSE(lesson->roomProgress()->done[FirstMapProgress::Texture]);
    EXPECT_FALSE(w->findChild<QToolButton*>("beginnerBuild")->isVisible());
    editor->undo(false);
    ASSERT_EQ(lesson->completedSteps(), 1);
    w->findChild<QPushButton*>("lessonExplain")->click();
    auto* guide = w->findChild<QDialog*>("lessonExamples");
    ASSERT_TRUE(guide);
    EXPECT_EQ(guide->findChild<QListWidget*>()->currentRow(), 1);
    EXPECT_TRUE(guide->findChild<QTextBrowser*>()->toPlainText().contains("出生点"));
}

TEST(BeginnerGuide, BasicMenuWalksEveryOperationAndHighlightsEachLiveToolWithoutSwitchingIt) {
    MapWorkspace host;
    host.show();
    host.offerBeginnerGuide();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* chat = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    ASSERT_TRUE(chat);
    chat->findChild<QPushButton*>("beginnerSkip")->click();
    auto* menu = chat->findChild<QAction*>("questionBasics");
    auto* page = chat->findChild<QTextBrowser*>("questionHistory");
    auto* tools = w->findChild<QToolBar*>("mapToolsBar");
    auto* mode = w->findChild<QComboBox*>("editorTool");
    ASSERT_TRUE(menu && menu->menu() && menu->isVisible() && page && tools && mode);
    const auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = draft->revision();
    const auto initial = mode->currentIndex();
    const auto reply = [&] { return page->toPlainText().section("参考说明", -1); };
    QSet<int> marked;
    int count = 0;
    for (auto* group : menu->menu()->actions()) {
        ASSERT_TRUE(group->menu());
        for (auto* entry : group->menu()->actions()) {
            SCOPED_TRACE(entry->text().toStdString());
            ++count;
            entry->trigger();
            ASSERT_TRUE(reply().contains(entry->text()) && reply().contains("1/")) << reply().toStdString();
            ASSERT_TRUE(page->toHtml().contains("steps:next"));
            for (auto* action : tools->actions()) {
                auto* button = tools->widgetForAction(action);
                if (!button) continue;
                for (auto* frame : button->findChildren<QFrame*>("operationMarker"))
                    if (frame->isVisible()) marked.insert(action->data().toInt());
            }
            page->anchorClicked(QUrl("steps:next"));
            EXPECT_TRUE(reply().contains("2/"));
            if (reply().contains("2/3")) {
                page->anchorClicked(QUrl("steps:next"));
                EXPECT_TRUE(reply().contains("3/3"));
            }
            EXPECT_FALSE(page->toHtml().contains("steps:next"));
            EXPECT_TRUE(page->toHtml().contains("steps:back"));
            page->anchorClicked(QUrl("steps:all"));
            EXPECT_TRUE(reply().contains("分步演示") && !reply().contains("%1"));
            EXPECT_EQ(mode->currentIndex(), initial);
            EXPECT_EQ(draft->revision(), revision);
        }
    }
    EXPECT_GE(count, 88);
    EXPECT_EQ(marked.size(), 11);
    w->findChild<QAction*>("blockTool")->setShortcut(QKeySequence("Ctrl+Alt+B"));
    chat->ask("方块工具怎么用");
    ASSERT_TRUE(reply().contains("分步演示"));
    chat->ask("演示一下");
    EXPECT_TRUE(reply().contains("Ctrl+Alt+B") && !reply().contains("Shift+B"));
    const auto folder = qEnvironmentVariable("GAMS_BEGINNER_QA");
    if (!folder.isEmpty()) {
        QApplication::processEvents();
        EXPECT_TRUE(host.grab().save(QDir(folder).filePath("basic-demo.png")));
    }
    chat->leaveDocument();
    for (auto* mark : tools->findChildren<QFrame*>("operationMarker")) EXPECT_FALSE(mark->isVisible());
    chat->ask("演示一下");
    EXPECT_FALSE(reply().contains("1/"));
}

TEST(BeginnerGuide, OnlyOffersOnceAndHelpCanReopenWithoutChangingTheDraft) {
    {
        MapWorkspace host;
        host.show();
        host.offerBeginnerGuide();
        QApplication::processEvents();
        auto* w = host.activeDocument();
        auto* skip = w->findChild<QPushButton*>("beginnerSkip");
        ASSERT_TRUE(skip && skip->isVisible());
        const auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
        const auto revision = draft->revision();
        skip->click();
        host.offerBeginnerGuide();
        EXPECT_FALSE(skip->isVisible());
        auto* replay = w->findChild<QAction*>("openBeginnerGuide");
        ASSERT_TRUE(replay);
        replay->trigger();
        EXPECT_TRUE(skip->isVisible());
        EXPECT_EQ(host.documents().size(), 1);
        EXPECT_EQ(draft->revision(), revision);
    }
    MapWorkspace again;
    again.show();
    again.offerBeginnerGuide();
    EXPECT_FALSE(again.findChild<QWidget*>("beginnerWelcome"));
}

TEST(BeginnerGuide, RestoredLayoutCannotHideTheGuideOrDrawingTools) {
    {
        MapWorkspace host;
        host.show();
        QApplication::processEvents();
        auto* page = host.activeDocument();
        page->findChild<QDockWidget*>("assistantQuestions")->hide();
        page->findChild<QToolBar*>("mapToolsBar")->hide();
        static_cast<MapEditor*>(page->centralWidget())->saveSessionLayout();
    }
    MapWorkspace host;
    host.show();
    QTimer::singleShot(0, &host, &MapWorkspace::offerBeginnerGuide);
    QApplication::processEvents();
    auto* start = host.findChild<QPushButton*>("beginnerStart");
    ASSERT_TRUE(start && start->isVisible());
    start->click();
    QApplication::processEvents();
    auto* page = host.activeDocument();
    EXPECT_TRUE(page->findChild<QDockWidget*>("assistantQuestions")->isVisible());
    EXPECT_TRUE(page->findChild<QToolBar*>("mapToolsBar")->isVisible());
}

TEST(BeginnerGuide, PracticeMarkersStayInTheirDocumentAndCloseWithTheAssistant) {
    MapWorkspace host;
    host.show();
    host.offerBeginnerGuide();
    QApplication::processEvents();
    auto* original = host.activeDocument();
    auto* start = original->findChild<QPushButton*>("beginnerTools");
    ASSERT_TRUE(start);
    start->click();
    QTest::qWait(120);
    auto* w = host.activeDocument();
    ASSERT_NE(w, original);
    auto* panel = w->findChild<QDockWidget*>("assistantQuestions");
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    auto* rail = w->findChild<QToolBar*>("mapToolsBar");
    ASSERT_TRUE(rail && top && panel);
    auto* mark = rail->findChild<QWidget*>("practiceMark");
    ASSERT_TRUE(mark && mark->isVisible());
    QTest::mouseClick(mark->parentWidget(), Qt::LeftButton);
    QApplication::processEvents();
    QPointer<QWidget> target = top->findChild<QWidget*>("practiceMark");
    ASSERT_TRUE(target && target->isVisible());
    host.activate(original);
    QApplication::processEvents();
    EXPECT_TRUE(!target || !target->isVisible());
    host.activate(w);
    QTest::qWait(50);
    ASSERT_TRUE(top->findChild<QWidget*>("practiceMark"));
    EXPECT_TRUE(top->findChild<QWidget*>("practiceMark")->isVisible());
    panel->close();
    EXPECT_FALSE(top->findChild<QWidget*>("practiceMark"));
    editor->showQuestions();
    QApplication::processEvents();
    EXPECT_TRUE(w->findChild<QTextBrowser*>("questionHistory")->isVisible());
    EXPECT_FALSE(rail->findChild<QWidget*>("practiceMark"));
    auto* resume = panel->findChild<QPushButton*>("questionBeginner");
    ASSERT_TRUE(resume && resume->isVisible());
    EXPECT_TRUE(resume->text().contains("继续"));
    resume->click();
    QApplication::processEvents();
    EXPECT_EQ(host.activeDocument(), w);
    EXPECT_EQ(host.documents().size(), 2);
    ASSERT_TRUE(top->findChild<QWidget*>("practiceMark"));
    auto* pause = w->findChild<QPushButton*>("practicePause");
    ASSERT_TRUE(pause);
    pause->click();
    auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    auto change = draft->createPoint(draft->revision(), {{"classname", "light"}, {"origin", "0 0 128"}});
    ASSERT_TRUE(change);
    static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->refreshDraft();
    EXPECT_FALSE(resume->text().contains("继续"));
    EXPECT_FALSE(resume->isVisible());
    EXPECT_FALSE(top->findChild<QWidget*>("practiceMark"));
}

TEST(BeginnerGuide, MountainProfilesHandleMirrorsAndGroupedSelections) {
    const auto empty = MapDocument::parse("{\n\"classname\" \"worldspawn\"\n\"mapversion\" \"220\"\n}\n");
    ASSERT_TRUE(empty);
    for (bool swapAxes : {false,true}) for (int sx : {-1,1}) for (int sy : {-1,1}) {
        SCOPED_TRACE(::testing::Message() << swapAxes << " " << sx << " " << sy);
        MapDraft d(empty.value());
        const auto add = [&](std::array<double,3> low,std::array<double,3> high,int segments,int seed) {
            for (int k=0;k<2;++k) if ((k==0 ? sx : sy)<0) {
                std::swap(low[k],high[k]);
                low[k]=-low[k];
                high[k]=-high[k];
            }
            if (swapAxes) {
                std::swap(low[0],low[1]);
                std::swap(high[0],high[1]);
            }
            return d.addPrimitive(BrushPrimitive::Mountain,low,high,2,segments,"BRICK_OXIDE",false,false,1.,seed);
        };
        ASSERT_TRUE(add({-320,-48,0},{-64,48,128},8,37));
        ASSERT_TRUE(add({0,0,0},{96,256,160},6,73));
        auto scene = BrushScene::build(d);
        BrushKeys all;
        for (bool first : {true,false}) {
            BrushKeys group;
            for (const auto& b : scene.brushes)
                if ((b.index<64)==first) group.insert({b.entity,b.index});
            EXPECT_FALSE(isMountainPair(d,scene,group));
            EXPECT_FALSE(planMountainJoin(d,scene,group));
            ASSERT_TRUE(BrushSelection::setGroup(d,scene,group,QUuid::createUuid()));
            scene = BrushScene::build(d);
            all.unite(group);
        }
        EXPECT_TRUE(isMountainPair(d,scene,all));
        const auto joined = planMountainJoin(d,scene,all);
        ASSERT_TRUE(joined) << joined.error().message.toStdString();
        EXPECT_GT(joined.value().count,5);
        for (int i=0;i<8;++i) all.remove({d.entityIdAt(0),i});
        EXPECT_FALSE(isMountainPair(d,scene,all));
        EXPECT_FALSE(planMountainJoin(d,scene,all));
    }
    MapDraft parallel(empty.value());
    ASSERT_TRUE(parallel.addPrimitive(BrushPrimitive::Mountain,{-320,-48,0},{-64,48,128},2,8,"BRICK_OXIDE",false,false,1.,37));
    ASSERT_TRUE(parallel.addPrimitive(BrushPrimitive::Mountain,{0,0,0},{256,96,128},2,8,"BRICK_OXIDE",false,false,1.,73));
    EXPECT_FALSE(planMountainJoin(parallel,BrushScene::build(parallel),{}));
}

TEST(BeginnerGuide, MountainChatRespectsGroupSelectionAndPausesOnSwitch) {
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
    for(int offset : {0,64}) {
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
    ASSERT_TRUE(top && input && input->isVisible());
    const auto& pieces = editor->brushScene().brushes;
    ASSERT_EQ(pieces.size(),128);
    const auto clickGroup=[&](int index,Qt::KeyboardModifiers mods) {
        editor->frame();
        QTest::qWait(100);
        const auto scale=0.82f*std::min(top->width()/416.f,top->height()/304.f);
        const auto p=pieces[index].faces.first().vertices.first();
        const QPoint target(qRound(top->width()*.5+(p.x()+112)*scale),qRound(top->height()*.5-(p.y()-104)*scale));
        QTest::mouseClick(top,Qt::LeftButton,mods,target);
        QTest::qWait(120);
    };
    clickGroup(28,{});
    const QString request="将一个横向山体跟纵向山体连接起来";
    chat->ask(request);
    EXPECT_EQ(host.activeDocument(),w);
    EXPECT_TRUE(page->toPlainText().contains("分开"));
    clickGroup(92,Qt::ControlModifier);
    const auto bytes = d.document().originalBytes();
    const auto revision = d.revision();
    chat->ask("在练习图演示"+request);
    auto* practice = host.activeDocument();
    ASSERT_NE(practice,w);
    QTest::qWait(200);
    auto* pause = practice->findChild<QPushButton*>("pauseMountainDemo");
    ASSERT_TRUE(pause);
    host.activate(w);
    QTest::qWait(1250);
    EXPECT_TRUE(pause->isChecked());
    EXPECT_EQ(d.revision(),revision);
    EXPECT_EQ(d.document().originalBytes(),bytes);
    host.activate(practice);
    pause->click();
    auto* demo = static_cast<MapEditor*>(practice->centralWidget());
    for (int i=0;i<115 && demo->brushScene().brushes.size()==128;++i) QTest::qWait(50);
    EXPECT_EQ(demo->brushScene().brushes.size(),141);
    EXPECT_EQ(d.revision(),revision);
    EXPECT_EQ(d.document().originalBytes(),bytes);
}

TEST(BeginnerGuide, MountainExamplePausesAndStopsBeforeMakingChanges) {
    MapWorkspace host;
    host.show();
    host.activateWindow();
    QTest::qWait(150);
    auto* original = host.activeDocument();
    auto* source = static_cast<MapEditor*>(original->centralWidget());
    auto* studio = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    const auto example = MountainDemo::prepare(*source);
    ASSERT_TRUE(example);
    EXPECT_TRUE(example.value().example);
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Block, {0,0,0}, {96,96,96},2,8,"BRICK_OXIDE",false,false,1.,0));
    studio->refreshDraft();
    const auto bytes = d.document().originalBytes();
    source->showQuestions();
    auto* chat = static_cast<AssistantQuestions*>(original->findChild<QDockWidget*>("assistantQuestions"));
    chat->ask("横向山体和纵向山体如何对接");
    ASSERT_EQ(host.activeDocument(),original);
    chat->ask("在练习图演示一下");
    auto* w = host.activeDocument();
    ASSERT_NE(w,original);
    auto* demo = static_cast<MapEditor*>(w->centralWidget());
    auto* copy = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = copy->revision();
    QTest::qWait(200);
    auto* pause = w->findChild<QPushButton*>("pauseMountainDemo");
    auto* stop = w->findChild<QPushButton*>("stopMountainDemo");
    ASSERT_TRUE(pause && stop);
    pause->click();
    EXPECT_TRUE(pause->isChecked());
    QTest::qWait(1200);
    EXPECT_TRUE(pause->isChecked());
    pause->click();
    for (int i=0;i<100 && demo->pendingCurveBrushes() && demo->pendingCurveBrushes().value().isEmpty();++i)
        QTest::qWait(50);
    ASSERT_TRUE(demo->pendingCurveBrushes());
    ASSERT_FALSE(demo->pendingCurveBrushes().value().isEmpty());
    stop->click();
    QTest::qWait(2100);
    EXPECT_TRUE(demo->pendingCurveBrushes().value().isEmpty());
    EXPECT_EQ(copy->revision(),revision);
    EXPECT_FALSE(copy->canUndo());
    EXPECT_EQ(d.document().originalBytes(),bytes);
}

TEST(BeginnerGuide, MountainRequestConnectsOnlyOnANewPracticeMap) {
    MapWorkspace host;
    host.show();
    host.activateWindow();
    QTest::qWait(150);
    auto* original = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"));
    auto& d = *studio->activeDraft();
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Mountain, {-320,-48,0}, {-64,48,128}, 2,8,"BRICK_OXIDE",false,false,1.,37));
    ASSERT_TRUE(d.addPrimitive(BrushPrimitive::Mountain, {0,0,0}, {96,256,128}, 2,8,"BRICK_OXIDE",false,false,1.,73));
    studio->refreshDraft();
    auto* editor = static_cast<MapEditor*>(original->centralWidget());
    editor->showQuestions();
    auto* chat = static_cast<AssistantQuestions*>(original->findChild<QDockWidget*>("assistantQuestions"));
    auto* input = chat->findChild<QLineEdit*>("questionInput");
    const auto bytes = d.document().originalBytes();
    const auto revision = d.revision();
    const QString request = "将一个横向山体跟纵向山体连接起来";
    chat->ask("不要" + request);
    chat->ask("在练习图演示不要" + request);
    chat->ask("一横一竖的两座山体如何连接？");
    EXPECT_TRUE(chat->findChild<QTextBrowser*>("questionHistory")->toHtml().contains("steps:mountain"));
    chat->ask("横向山体和纵向山体怎么连接？");
    EXPECT_EQ(host.documents().size(), 1);
    EXPECT_TRUE(chat->findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("端面"));
    input->setText(request);
    QTest::keyClick(input, Qt::Key_Return);
    auto* w = host.activeDocument();
    ASSERT_NE(w, original);
    auto* demo = static_cast<MapEditor*>(w->centralWidget());
    auto* copy = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto initial = copy->document().originalBytes();
    ASSERT_EQ(demo->brushScene().brushes.size(), 128);
    const auto capture = [&](const QString& name) {
        const auto dir = qEnvironmentVariable("GAMS_BEGINNER_QA");
        if (!dir.isEmpty()) EXPECT_TRUE(host.grab().save(QDir(dir).filePath(name + ".png")));
    };
    for (int i = 0; i < 100 && demo->pendingCurveBrushes() && demo->pendingCurveBrushes().value().isEmpty(); ++i) QTest::qWait(50);
    ASSERT_TRUE(demo->pendingCurveBrushes());
    ASSERT_FALSE(demo->pendingCurveBrushes().value().isEmpty());
    QTest::qWait(100);
    capture("mountain-preview");
    EXPECT_EQ(copy->document().originalBytes(), initial);
    for (int i = 0; i < 100 && !copy->canUndo(); ++i) QTest::qWait(50);
    QTest::qWait(200);
    capture("mountain-joined");
    const auto& pieces = demo->brushScene().brushes;
    ASSERT_EQ(pieces.size(),141);
    EXPECT_FALSE(demo->brushScene().omitted);
    int seams = 0;
    for (int i=0;i<128;++i) {
        const int axis = i<64 ? 0 : 1;
        const float end = i<64 ? -64.f : 0.f;
        for (const auto& face : pieces[i].faces) {
            if (face.vertices.size()!=4 || !std::all_of(face.vertices.begin(),face.vertices.end(),
                [&](auto p) { return std::abs(p[axis]-end)<.03f; })) continue;
            int matches = 0;
            for (int j=128;j<pieces.size();++j) for (const auto& other : pieces[j].faces) {
                if (other.vertices.size()!=4 || QVector3D::dotProduct(face.inward,other.inward)>-.99999f) continue;
                if (std::all_of(face.vertices.begin(),face.vertices.end(),[&](auto p) {
                    return std::any_of(other.vertices.begin(),other.vertices.end(),
                                       [&](auto q){ return (p-q).length()<.03f; });
                })) ++matches;
            }
            EXPECT_EQ(matches,1);
            ++seams;
        }
    }
    EXPECT_EQ(seams,8);
    EXPECT_EQ(d.document().originalBytes(), bytes);
    EXPECT_EQ(d.revision(), revision);
    demo->undo(false);
    EXPECT_EQ(copy->document().originalBytes(), initial);
    EXPECT_EQ(demo->brushScene().brushes.size(), 128);
}

TEST(BeginnerGuide, LiveDemoFromChatPreviewsAndCreatesAnUndoableBrushOnANewMap) {
    MapWorkspace host;
    host.show();
    host.activateWindow();
    QApplication::processEvents();
    auto* original = host.activeDocument();
    const auto* source = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = source->revision();
    auto* chat = static_cast<AssistantQuestions*>(original->findChild<QDockWidget*>("assistantQuestions"));
    auto* page = chat->findChild<QTextBrowser*>("questionHistory");
    chat->ask("怎么画方块");
    ASSERT_TRUE(page->toHtml().contains("steps:live"));
    page->anchorClicked(QUrl("steps:live"));
    auto* w = host.activeDocument();
    ASSERT_NE(w, original);
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* d = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    QTest::qWait(180);
    auto* status = w->findChild<QProgressBar*>("demoProgress");
    auto* hint = w->findChild<QLabel*>("practiceHint");
    auto* pause = w->findChild<QPushButton*>("practicePause");
    ASSERT_TRUE(status && hint && pause);
    ASSERT_EQ(editor->brushScene().brushes.size(), 1);
    const auto revision = d->revision();
    for (int i = 0; i < 120 && !hint->text().contains("Enter"); ++i) QTest::qWait(50);
    ASSERT_TRUE(hint->text().contains("Enter")) << hint->text().toStdString();
    pause->click();
    QTest::qWait(1300);
    EXPECT_EQ(d->revision(), revision);
    EXPECT_EQ(status->value(), 0);
    pause->click();
    for (int i = 0; i < 90 && !status->value(); ++i) QTest::qWait(50);
    ASSERT_EQ(status->value(), 1) << hint->text().toStdString();
    EXPECT_TRUE(d->canUndo());
    EXPECT_EQ(editor->brushScene().brushes.size(), 2);
    w->findChild<QPushButton*>("practiceEnd")->click();
    editor->undo(false);
    EXPECT_EQ(editor->brushScene().brushes.size(), 1);
    EXPECT_EQ(source->revision(), before);
    EXPECT_FALSE(source->canUndo());
}

TEST(BeginnerGuide, LiveDemoRestartsInterruptedDragAndNeverResumesInAnotherMap) {
    MapWorkspace host;
    host.show();
    host.activateWindow();
    QApplication::processEvents();
    auto* original = host.activeDocument();
    auto* chat = static_cast<AssistantQuestions*>(original->findChild<QDockWidget*>("assistantQuestions"));
    const auto* source = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto before = source->revision();
    chat->ask("不要在练习图演示裁切");
    chat->ask("在练习图演示编译地图");
    EXPECT_EQ(host.documents().size(), 1);
    EXPECT_TRUE(chat->findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("还不能"));
    chat->ask("请在练习地图上实际演示移动物体");
    auto* w = host.activeDocument();
    ASSERT_NE(w, original);
    QTest::qWait(180);
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    const auto initial = editor->brushScene().brushes.first().low;
    auto* pause = w->findChild<QPushButton*>("practicePause");
    auto* progress = w->findChild<QProgressBar*>("demoProgress");
    auto* hint = w->findChild<QLabel*>("practiceHint");
    ASSERT_TRUE(progress && hint && pause);
    for (int i = 0; i < 100 && !hint->text().contains("助手正按住"); ++i) QTest::qWait(50);
    ASSERT_TRUE(hint->text().contains("助手正按住")) << hint->text().toStdString();
    QTest::mouseClick(pause, Qt::LeftButton);
    EXPECT_TRUE(pause->text().contains("继续"));
    host.activate(original);
    QTest::qWait(1200);
    EXPECT_EQ(progress->value(), 0);
    EXPECT_EQ(editor->brushScene().brushes.first().low, initial);
    host.activate(w);
    QTest::qWait(120);
    pause->click();
    for (int i = 0; i < 100 && !progress->value(); ++i) QTest::qWait(50);
    ASSERT_EQ(progress->value(), 1) << hint->text().toStdString();
    EXPECT_GT(editor->brushScene().brushes.first().low.x(), initial.x());
    host.activate(original);
    chat->ask("在练习图演示放灯");
    auto* lamp = host.activeDocument();
    ASSERT_NE(lamp, original);
    QTest::qWait(150);
    auto* d = static_cast<EntityStudio*>(lamp->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = d->revision();
    host.activate(original);
    QTest::qWait(2600);
    EXPECT_EQ(d->revision(), revision);
    EXPECT_EQ(source->revision(), before);
    host.activate(lamp);
    auto* stop = lamp->findChild<QPushButton*>("practiceEnd");
    ASSERT_TRUE(stop);
    stop->click();
    QTest::qWait(500);
    EXPECT_EQ(d->revision(), revision);
}

TEST(BeginnerGuide, LiveDemoElevenToolsUsesRealResultsAndKeepsPracticeSeparate) {
    MapWorkspace host;
    host.show();
    host.activateWindow();
    host.offerBeginnerGuide();
    QApplication::processEvents();
    auto* original = host.activeDocument();
    auto* watch = original->findChild<QPushButton*>("beginnerDemo");
    ASSERT_TRUE(watch && watch->isVisible());
    watch->click();
    auto* w = host.activeDocument();
    ASSERT_NE(w, original);
    QTest::qWait(200);
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* d = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* progress = w->findChild<QProgressBar*>("demoProgress");
    auto* hint = w->findChild<QLabel*>("practiceHint");
    auto* title = w->findChild<QLabel*>("practiceTitle");
    ASSERT_TRUE(progress && hint && title);
    ASSERT_EQ(progress->maximum(), 11);
    EXPECT_FALSE(w->findChild<QProgressBar*>("toolsCompleted"));
    const auto directory = qEnvironmentVariable("GAMS_BEGINNER_QA");
    QSettings prefs(QSettings::defaultFormat(), QSettings::UserScope, "GAMS", "CompilerStudio");
    prefs.beginGroup("editor/statistics");
    for (int step = 1; step <= 11; ++step) {
        const auto before = d->revision();
        for (int tick = 0; tick < 175 && progress->value() < step && !title->text().contains("停止"); ++tick) {
            QTest::qWait(50);
            if (!directory.isEmpty() && (step == 3 || step == 8) && tick == 60)
                EXPECT_TRUE(host.grab().save(QDir(directory).filePath(QString("live-%1.png").arg(step))));
        }
        ASSERT_EQ(progress->value(), step) << title->text().toStdString() << hint->text().toStdString();
        if (step == 3 || step == 4 || (step >= 6 && step <= 10)) EXPECT_GT(d->revision(), before) << step;
        if (step == 5) EXPECT_EQ(w->findChild<QLineEdit*>("activeMaterial")->text(), "BRICK_OXIDE");
        if (step == 6) {
            bool painted = false;
            for (const auto& b : editor->brushScene().brushes)
                for (const auto& f : b.faces) painted |= f.texture == "CAUTION_STRIP";
            EXPECT_TRUE(painted);
        }
    }
    EXPECT_TRUE(prefs.allKeys().isEmpty());
    EXPECT_TRUE(title->text().contains("演示完成"));
    EXPECT_FALSE(hint->text().contains("独立完成"));
    QStringList types;
    for (int i = 0; i < d->document().entities().size(); ++i)
        types << d->firstValue(d->entityIdAt(i), "classname");
    EXPECT_EQ(types.count("light"), 1);
    EXPECT_EQ(types.count("path_corner"), 2);
    EXPECT_EQ(types.count("infodecal"), 1);
    EXPECT_FALSE(static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"))->activeDraft()->canUndo());
}

TEST(BeginnerGuide, ElevenToolsRequireRealResultsAndCorrectMistakes) {
    MapWorkspace host;
    host.show();
    host.activateWindow();
    host.offerBeginnerGuide();
    QApplication::processEvents();
    auto* original = host.activeDocument();
    const auto* source = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto version = source->revision();
    auto* start = original->findChild<QPushButton*>("beginnerTools");
    ASSERT_TRUE(start && start->isVisible());
    QTest::mouseClick(start, Qt::LeftButton);
    QTest::qWait(180);
    auto* w = host.activeDocument();
    ASSERT_NE(w, original);
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    auto* map = editor->viewportLayout()->mapWindow();
    auto* top = map->findChild<QWidget*>("topView");
    auto* camera = map->findChild<QWidget*>("cameraView");
    auto* rail = w->findChild<QToolBar*>("mapToolsBar");
    auto* progress = w->findChild<QProgressBar*>("toolsCompleted");
    auto* feedback = w->findChild<QLabel*>("practiceFeedback");
    auto* hint = w->findChild<QLabel*>("practiceHint");
    ASSERT_TRUE(top && camera && rail && progress && feedback && hint && progress->isVisible());
    const auto snapshot = [&](QString name) {
        const auto dir = qEnvironmentVariable("GAMS_BEGINNER_QA");
        if (dir.isEmpty())
            return;
        QTest::qWait(80);
        EXPECT_TRUE(host.grab().save(QDir(dir).filePath("tools-" + name + ".png")));
    };
    const auto button = [&](int id) -> QWidget* {
        for (auto* a : rail->actions())
            if (a->data().toInt() == id)
                return rail->widgetForAction(a);
        return nullptr;
    };
    const auto select = [&](int id) {
        auto* target = button(id);
        ASSERT_TRUE(target && target->isVisible());
        auto* mark = target->findChild<QWidget*>("practiceMark");
        EXPECT_TRUE(mark && mark->isVisible()) << hint->text().toStdString();
        const int previous = progress->value();
        QTest::mouseClick(target, Qt::LeftButton);
        QTest::qWait(35);
        EXPECT_EQ(progress->value(), previous);
    };
    const auto perform = [&](QWidget* pane, Qt::MouseButton key = Qt::LeftButton,
                             Qt::KeyboardModifiers mods = {}, bool drag = false) {
        auto* mark = pane->findChild<QWidget*>("practiceMark");
        ASSERT_TRUE(mark && mark->isVisible()) << hint->text().toStdString();
        EXPECT_TRUE(mark->testAttribute(Qt::WA_TransparentForMouseEvents));
        const auto from = mark->property("start").toPoint(), to = mark->property("finish").toPoint();
        ASSERT_TRUE(pane->rect().contains(from) && !from.isNull());
        if (drag) {
            ASSERT_TRUE(pane->rect().contains(to) && !to.isNull());
            QTest::mousePress(pane, key, mods, from);
            QTest::mouseMove(pane, to);
            QTest::mouseRelease(pane, key, mods, to);
        } else
            QTest::mouseClick(pane, key, mods, from);
        QTest::qWait(45);
    };
    const auto detail = [&] { return (hint->text() + " / " + feedback->text()).toStdString(); };
    snapshot("start");
    QTest::mouseClick(button(1), Qt::LeftButton);
    EXPECT_TRUE(feedback->text().contains("工具选错"));
    select(9);
    auto* grid = w->findChild<QComboBox*>("editorGrid");
    ASSERT_TRUE(grid);
    grid->setCurrentText("256");
    ASSERT_TRUE(grid->findChild<QWidget*>("practiceMark"));
    grid->setCurrentText("16");
    QTest::mouseClick(camera, Qt::LeftButton);
    EXPECT_TRUE(feedback->text().contains("视图"));
    perform(top, Qt::RightButton);
    EXPECT_EQ(progress->value(), 0);
    EXPECT_TRUE(feedback->text().contains("左键"));
    perform(top);
    ASSERT_EQ(progress->value(), 1) << detail();
    select(0);
    QTest::mouseClick(top, Qt::LeftButton, {}, QPoint(20, 60));
    EXPECT_EQ(progress->value(), 1);
    perform(top);
    ASSERT_EQ(progress->value(), 2) << detail();
    select(4);
    const auto before = draft->revision();
    perform(top, Qt::LeftButton, {}, true);
    EXPECT_EQ(progress->value(), 2);
    EXPECT_EQ(draft->revision(), before);
    EXPECT_TRUE(feedback->text().contains("Shift"));
    snapshot("vertex");
    const auto at = top->findChild<QWidget*>("practiceMark")->property("start").toPoint();
    QTest::mousePress(top, Qt::LeftButton, Qt::ShiftModifier, at);
    QTest::mouseMove(top, at - QPoint(25, 0));
    EXPECT_TRUE(hint->text().contains("2"));
    EXPECT_FALSE(hint->text().contains("松开左键"));
    QTest::mouseRelease(top, Qt::LeftButton, Qt::ShiftModifier, at - QPoint(25, 0));
    EXPECT_EQ(draft->revision(), before);
    EXPECT_EQ(progress->value(), 2);
    EXPECT_TRUE(feedback->text().contains("没有拖到"));
    w->findChild<QPushButton*>("practiceRecover")->click();
    QApplication::processEvents();
    EXPECT_EQ(progress->value(), 2);
    auto* vertex = top->findChild<QWidget*>("practiceMark");
    ASSERT_TRUE(vertex);
    const auto startVertex = vertex->property("start").toPoint();
    const auto finishVertex = vertex->property("finish").toPoint();
    QTest::mousePress(top, Qt::LeftButton, Qt::ShiftModifier, startVertex);
    QTest::mouseMove(top, finishVertex);
    EXPECT_TRUE(hint->text().contains("松开左键")) << detail();
    QTest::mouseMove(top, startVertex);
    EXPECT_FALSE(hint->text().contains("松开左键"));
    QTest::mouseMove(top, finishVertex);
    EXPECT_TRUE(hint->text().contains("松开左键"));
    EXPECT_EQ(progress->value(), 2);
    snapshot("release");
    QTest::mouseRelease(top, Qt::LeftButton, Qt::ShiftModifier, finishVertex);
    ASSERT_EQ(progress->value(), 3) << detail();
    EXPECT_GT(draft->revision(), before);
    select(3);
    auto* cutMark = top->findChild<QWidget*>("practiceMark");
    ASSERT_TRUE(cutMark);
    const auto fromCut = cutMark->property("start").toPoint();
    const auto toCut = cutMark->property("finish").toPoint();
    const auto beforeCut = draft->revision();
    QTest::mousePress(top, Qt::LeftButton, {}, fromCut);
    QTest::mouseMove(top, toCut);
    QTest::keyClick(top, Qt::Key_Return);
    EXPECT_EQ(draft->revision(), beforeCut);
    QTest::keyClick(top, Qt::Key_Escape);
    QTest::mouseRelease(top, Qt::LeftButton, {}, toCut);
    QApplication::processEvents();
    EXPECT_EQ(draft->revision(), beforeCut);
    EXPECT_EQ(progress->value(), 3);
    perform(top);
    EXPECT_EQ(progress->value(), 3);
    QTest::keyClick(top, Qt::Key_Escape);
    QApplication::processEvents();
    perform(top, Qt::LeftButton, {}, true);
    EXPECT_EQ(progress->value(), 3);
    EXPECT_TRUE(hint->text().contains("Enter")) << detail();
    auto* pause = w->findChild<QPushButton*>("practicePause");
    ASSERT_TRUE(pause && pause->isVisible());
    pause->click();
    EXPECT_FALSE(top->findChild<QWidget*>("practiceMark"));
    EXPECT_FALSE(progress->isVisible());
    auto* resume = w->findChild<QPushButton*>("questionBeginner");
    ASSERT_TRUE(resume && resume->isVisible());
    resume->click();
    QApplication::processEvents();
    EXPECT_EQ(host.activeDocument(), w);
    EXPECT_EQ(progress->value(), 3);
    EXPECT_TRUE(hint->text().contains("Enter"));
    EXPECT_TRUE(top->hasFocus());
    snapshot("cut");
    QTest::keyClick(top, Qt::Key_Return);
    QTest::qWait(120);
    ASSERT_EQ(progress->value(), 4) << detail();
    select(6);
    snapshot("sample");
    perform(camera);
    ASSERT_EQ(progress->value(), 5) << detail();
    select(5);
    auto* tiles = w->findChild<QListView*>("dockMaterialTiles");
    ASSERT_TRUE(tiles && tiles->isVisible() && tiles->model()->rowCount() >= 2);
    QTest::mouseClick(tiles->viewport(), Qt::LeftButton, {},
                      tiles->visualRect(tiles->model()->index(0, 0)).center());
    EXPECT_EQ(progress->value(), 5);
    EXPECT_TRUE(feedback->text().contains("一样")) << detail();
    snapshot("palette");
    auto* tileMark = tiles->viewport()->findChild<QWidget*>("practiceMark");
    ASSERT_TRUE(tileMark && tileMark->isVisible());
    EXPECT_EQ(tiles->indexAt(tileMark->geometry().center()).data().toString(), "CAUTION_STRIP");
    EXPECT_FALSE(tileMark->geometry().contains(tiles->visualRect(tiles->model()->index(0, 0)).center()));
    QTest::mouseClick(tiles->viewport(), Qt::LeftButton, {}, tileMark->geometry().center());
    QApplication::processEvents();
    perform(camera);
    EXPECT_EQ(progress->value(), 5);
    EXPECT_TRUE(feedback->text().contains("右键"));
    perform(camera, Qt::RightButton);
    ASSERT_EQ(progress->value(), 6) << detail();
    select(7);
    perform(camera);
    ASSERT_EQ(progress->value(), 7) << detail();
    select(1);
    snapshot("box");
    perform(top, Qt::LeftButton, {}, true);
    EXPECT_EQ(progress->value(), 7);
    QTest::keyClick(top, Qt::Key_Escape);
    QApplication::processEvents();
    EXPECT_EQ(progress->value(), 7);
    perform(top, Qt::LeftButton, {}, true);
    QTest::keyClick(top, Qt::Key_Return);
    ASSERT_EQ(progress->value(), 8) << detail();
    select(2);
    auto* type = w->findChild<QComboBox*>("editorPointClass");
    ASSERT_TRUE(type && type->isVisible());
    QTest::mouseClick(top, Qt::LeftButton);
    EXPECT_EQ(progress->value(), 8);
    type->setCurrentText("light");
    auto* lightMark = top->findChild<QWidget*>("practiceMark");
    ASSERT_TRUE(lightMark);
    const auto lightPos = lightMark->property("start").toPoint();
    const auto beforeLight = draft->revision();
    QTest::mousePress(top, Qt::LeftButton, {}, lightPos);
    QTest::mouseMove(top, lightPos + QPoint(35, 0));
    QTest::mouseRelease(top, Qt::LeftButton, {}, lightPos + QPoint(35, 0));
    EXPECT_EQ(draft->revision(), beforeLight);
    EXPECT_EQ(progress->value(), 8);
    EXPECT_TRUE(feedback->text().contains("不用拖动"));
    perform(top);
    ASSERT_EQ(progress->value(), 9) << detail();
    select(8);
    auto* pathMark = top->findChild<QWidget*>("practiceMark");
    ASSERT_TRUE(pathMark);
    const auto origin = pathMark->property("start").toPoint();
    perform(top);
    QTest::mouseClick(top, Qt::LeftButton, {}, origin);
    EXPECT_TRUE(feedback->text().contains("只要点 2")) << detail();
    EXPECT_EQ(progress->value(), 9);
    QTest::keyClick(top, Qt::Key_Return);
    EXPECT_EQ(progress->value(), 9);
    EXPECT_TRUE(feedback->text().contains("2")) << detail();
    snapshot("path");
    perform(top);
    EXPECT_EQ(progress->value(), 9);
    QTest::keyClick(top, Qt::Key_Return);
    ASSERT_EQ(progress->value(), 10) << detail();
    select(10);
    perform(camera);
    EXPECT_EQ(progress->value(), 10);
    perform(camera, Qt::LeftButton, {}, true);
    ASSERT_EQ(progress->value(), 11) << detail();
    EXPECT_EQ(source->revision(), version);
    snapshot("done");
    w->findChild<QPushButton*>("practiceEnd")->click();
    EXPECT_TRUE(w->findChild<QTextBrowser*>("questionHistory")->isVisible());
    EXPECT_FALSE(map->findChild<QWidget*>("practiceMark"));
}

TEST(BeginnerGuide, RealControlsAdvanceFromTheWelcomeCardToBuildSettings) {
    MapWorkspace host;
    host.show();
    host.activateWindow();
    host.offerBeginnerGuide();
    const auto snapshot = [&](const QString& name) {
        QApplication::processEvents();
        const auto dir = qEnvironmentVariable("GAMS_BEGINNER_QA");
        if (!dir.isEmpty()) {
            QTest::qWait(150);
            EXPECT_TRUE(host.grab().save(QDir(dir).filePath(name + ".png")));
        }
    };
    snapshot("welcome");
    auto* original = host.activeDocument();
    const auto* source = static_cast<EntityStudio*>(original->findChild<QWidget*>("mapStudio"))->activeDraft();
    const auto revision = source->revision();
    auto* start = original->findChild<QPushButton*>("beginnerStart");
    ASSERT_TRUE(start && start->isVisible());
    QTest::mouseClick(start, Qt::LeftButton);
    snapshot("guide");
    auto* w = host.activeDocument();
    ASSERT_NE(w, original);
    auto* editor = static_cast<MapEditor*>(w->centralWidget());
    auto* draft = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"))->activeDraft();
    ASSERT_NE(draft->documentId(), source->documentId());
    auto* lesson = static_cast<DoorLesson*>(w->findChild<QDialog*>("doorLesson"));
    ASSERT_TRUE(lesson && lesson->guidingBeginner());
    EXPECT_EQ(lesson->course(), LessonCourse::FirstMap);
    EXPECT_EQ(lesson->totalSteps(), 6);
    auto* rail = w->findChild<QToolBar*>("mapToolsBar");
    auto* tool = rail->widgetForAction(w->findChild<QAction*>("blockTool"));
    const auto marked = [](QWidget* target) {
        auto* frame = target ? target->findChild<QWidget*>("lessonHighlight") : nullptr;
        return frame && frame->isVisible() && frame->testAttribute(Qt::WA_TransparentForMouseEvents);
    };
    ASSERT_TRUE(marked(tool)) << lesson->currentHint().toStdString();
    auto* title = w->findChild<QLabel*>("toolGuideTitle");
    auto* usage = w->findChild<QLabel*>("toolGuideUsage");
    auto* page = w->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(title && usage && page && title->isVisible());
    EXPECT_TRUE(title->text().contains("绘制方块"));
    EXPECT_TRUE(usage->text().contains("Enter"));
    EXPECT_FALSE(page->toPlainText().contains("→ 房间"));
    auto* drawAction = w->findChild<QAction*>("blockTool");
    const auto originalKey = drawAction->shortcut();
    drawAction->setShortcut(QKeySequence("Ctrl+Alt+B"));
    EXPECT_TRUE(title->text().contains("Ctrl+Alt+B"));
    drawAction->setShortcut(originalKey);
    auto* otherTool = rail->widgetForAction(w->findChild<QAction*>("pointTool"));
    QEnterEvent enter({}, {}, {});
    QApplication::sendEvent(otherTool, &enter);
    EXPECT_TRUE(title->text().contains("放置实体"));
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(otherTool, &leave);
    EXPECT_TRUE(title->text().contains("绘制方块"));
    EXPECT_TRUE(marked(tool));
    auto* pause = w->findChild<QPushButton*>("questionPause");
    ASSERT_TRUE(pause);
    pause->click();
    EXPECT_FALSE(title->isVisible());
    EXPECT_FALSE(marked(tool));
    pause->click();
    ASSERT_TRUE(marked(tool));
    QTest::mouseClick(tool, Qt::LeftButton);
    snapshot("thickness");
    auto* thickness = w->findChild<QDoubleSpinBox*>("primitiveThickness");
    ASSERT_TRUE(marked(thickness)) << lesson->currentHint().toStdString();
    EXPECT_FALSE(marked(tool));
    thickness->setValue(160);
    auto* tiles = w->findChild<QListView*>("dockMaterialTiles");
    ASSERT_TRUE(marked(tiles)) << lesson->currentHint().toStdString();
    const auto brick = tiles->model()->index(0,0);
    QTest::mouseClick(tiles->viewport(), Qt::LeftButton, {}, tiles->visualRect(brick).center());
    snapshot("drag");
    auto* top = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("topView");
    ASSERT_TRUE(marked(top)) << lesson->currentHint().toStdString();
    ASSERT_TRUE(lesson->highlight(top, draft->documentId(), draft->revision()).dragRoom);
    EXPECT_TRUE(draft->document().entities().first().brushes.isEmpty());
    const auto center = top->rect().center();
    const auto delta = QPoint(top->width()/3, top->height()/3);
    QTest::mousePress(top, Qt::LeftButton, {}, center - delta);
    QTest::mouseMove(top, center + delta);
    QTest::mouseRelease(top, Qt::LeftButton, {}, center + delta);
    ASSERT_TRUE(lesson->currentHint().contains("Enter")) << lesson->currentHint().toStdString();
    QTest::keyClick(top, Qt::Key_Return);
    snapshot("hollow");
    auto* hollow = w->findChild<QPushButton*>("hollowBrushButton");
    ASSERT_TRUE(marked(hollow)) << lesson->currentHint().toStdString();
    QTimer::singleShot(0, w, [] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_TRUE(dialog);
        auto* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        EXPECT_FALSE(ok->styleSheet().isEmpty());
        ok->click();
    });
    QTest::mouseClick(hollow, Qt::LeftButton);
    snapshot("texture");
    ASSERT_EQ(lesson->completedSteps(), 1) << lesson->currentHint().toStdString();
    auto* fit = w->findChild<QPushButton*>("lessonFitMap");
    ASSERT_TRUE(marked(fit)) << lesson->currentHint().toStdString();
    QTest::mouseClick(fit, Qt::LeftButton);
    snapshot("palette");
    ASSERT_TRUE(marked(tiles)) << lesson->currentHint().toStdString();
    const auto stripe = tiles->model()->index(1,0);
    QTest::mouseClick(tiles->viewport(), Qt::LeftButton, {}, tiles->visualRect(stripe).center());
    auto* paint = rail->widgetForAction(w->findChild<QAction*>("facePaintTool"));
    ASSERT_TRUE(marked(paint)) << lesson->currentHint().toStdString();
    QTest::mouseClick(paint, Qt::LeftButton);
    snapshot("paint");
    auto* camera = editor->viewportLayout()->mapWindow()->findChild<QWidget*>("cameraView");
    ASSERT_TRUE(marked(camera)) << lesson->currentHint().toStdString();
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    snapshot("spawn");
    ASSERT_EQ(lesson->completedSteps(), 2) << lesson->currentHint().toStdString();
    auto* explain = w->findChild<QPushButton*>("lessonExplain");
    ASSERT_TRUE(explain && explain->isVisible());
    explain->click();
    auto* detail = w->findChild<QDialog*>("lessonExamples");
    ASSERT_TRUE(detail);
    EXPECT_EQ(detail->findChild<QListWidget*>()->currentRow(), 2);
    EXPECT_TRUE(detail->findChild<QTextBrowser*>()->toPlainText().contains("出生点"));
    detail->reject();
    auto* point = rail->widgetForAction(w->findChild<QAction*>("pointTool"));
    ASSERT_TRUE(marked(point)) << lesson->currentHint().toStdString();
    QTest::mouseClick(point, Qt::LeftButton);
    auto* type = w->findChild<QComboBox*>("editorPointClass");
    ASSERT_TRUE(type);
    const auto spawn = type->findText("info_player_start") >= 0 ? "info_player_start" : "info_player_deathmatch";
    for (auto name : {spawn, "light"}) {
        if (type->currentText() != name) {
            ASSERT_TRUE(marked(type)) << lesson->currentHint().toStdString();
            type->setCurrentIndex(type->findText(name));
        }
        snapshot(name);
        ASSERT_TRUE(marked(top)) << lesson->currentHint().toStdString();
        const auto placement = lesson->highlight(top, draft->documentId(), draft->revision()).placement;
        ASSERT_TRUE(placement);
        const auto room = lesson->roomProgress();
        ASSERT_TRUE(room);
        const auto middle = (room->high + room->low) / 2;
        const bool lamp = QString::fromLatin1(name) == "light";
        if (lamp) EXPECT_GT(placement->x(), middle.x());
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center() + QPoint(lamp ? top->width()/5 : 0, 0));
    }
    snapshot("brightness");
    ASSERT_EQ(lesson->completedSteps(), 4) << lesson->currentHint().toStdString();
    auto* select = rail->widgetForAction(w->findChild<QAction*>("selectTool"));
    ASSERT_TRUE(marked(select)) << lesson->currentHint().toStdString();
    QTest::mouseClick(select, Qt::LeftButton);
    snapshot("properties");
    auto* properties = w->findChild<QPushButton*>("lessonEntityProperties");
    ASSERT_TRUE(marked(properties)) << lesson->currentHint().toStdString();
    QTimer::singleShot(0, w, [w] {
        auto* dialog = w->findChild<QDialog*>("objectProperties");
        ASSERT_TRUE(dialog);
        auto* table = dialog->findChild<QTableWidget*>("mapFields");
        if (!table || !table->currentItem() || table->item(table->currentRow(),0)->text() != "_light") {
            dialog->reject();
            FAIL() << "Expected the brightness field";
        }
        table->currentItem()->setText("255 240 200 150");
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    QTest::mouseClick(properties, Qt::LeftButton);
    QApplication::processEvents();
    snapshot("compile");
    EXPECT_EQ(lesson->completedSteps(), 5) << lesson->currentHint().toStdString();
    auto* build = w->findChild<QToolButton*>("beginnerBuild");
    ASSERT_TRUE(marked(build));
    ASSERT_NE(build->defaultAction(), nullptr);
    EXPECT_EQ(build->defaultAction(), w->findChild<QAction*>("compileEditorDraft"));
    EXPECT_EQ(source->revision(), revision);
    w->findChild<QPushButton*>("questionOptions")->click();
    auto* end = w->findChild<QPushButton*>("questionEnd");
    ASSERT_TRUE(end && end->isVisible());
    end->click();
    EXPECT_FALSE(lesson->guidingBeginner());
    EXPECT_FALSE(build->isVisible());
    EXPECT_FALSE(w->findChild<QWidget*>("lessonHighlight"));
}

TEST(FirstMapLessons, OptInPracticeHasMaterialsAndLeavesSourceAlone) {
    MapWorkspace host;
    host.resize(1440, 900);
    host.show();
    QApplication::processEvents();
    auto* w = host.activeDocument();
    auto* studio = static_cast<EntityStudio*>(w->findChild<QWidget*>("mapStudio"));
    auto& draft = *studio->activeDraft();
    const auto bytes = draft.document().originalBytes();
    static_cast<MapEditor*>(w->centralWidget())->showQuestions();
    auto* dock = static_cast<AssistantQuestions*>(w->findChild<QDockWidget*>("assistantQuestions"));
    dock->ask("教我做个房间");
    auto* lesson = static_cast<DoorLesson*>(w->findChild<QDialog*>("doorLesson"));
    ASSERT_TRUE(lesson);
    dock->ask("不要教我做第一张地图");
    EXPECT_EQ(lesson->course(), LessonCourse::Room);
    dock->ask("带我从零做一张地图");
    ASSERT_EQ(lesson->course(), LessonCourse::FirstMap);
    w->findChild<QAction*>("questionCoursePractice")->trigger();
    QApplication::processEvents();
    auto* second = host.activeDocument();
    ASSERT_NE(second, w);
    auto* opened = static_cast<DoorLesson*>(second->findChild<QDialog*>("doorLesson"));
    ASSERT_TRUE(opened);
    EXPECT_EQ(opened->course(), LessonCourse::FirstMap);
    EXPECT_EQ(opened->completedSteps(), 0);
    auto* copy = static_cast<EntityStudio*>(second->findChild<QWidget*>("mapStudio"))->activeDraft();
    EXPECT_NE(copy->documentId(), draft.documentId());
    EXPECT_EQ(copy->firstValue(0, "wad"), "workshop.wad");
    EXPECT_TRUE(copy->document().entities().first().brushes.isEmpty());
    EXPECT_TRUE(QFile::exists(QFileInfo(copy->sourcePath()).dir().filePath("workshop.wad")));
    EXPECT_EQ(draft.document().originalBytes(), bytes);
}

class FirstMapExercise : public ::testing::Test {
  protected:
    BuildEvidence evidence;
    Window w;
    MapEditor* editor{};
    EntityStudio* studio{};
    AssistantQuestions* dock{};
    DoorLesson* lesson{};
    MapDraft& draft() { return *studio->activeDraft(); }
    void SetUp() override {
        w.resize(1440, 900);
        w.show();
        QApplication::processEvents();
        editor = static_cast<MapEditor*>(w.centralWidget());
        studio = static_cast<EntityStudio*>(w.findChild<QWidget*>("mapStudio"));
        editor->lessonBuild = &evidence;
        editor->showQuestions();
        dock = static_cast<AssistantQuestions*>(w.findChild<QDockWidget*>("assistantQuestions"));
        dock->ask("教我做第一张地图");
        lesson = static_cast<DoorLesson*>(w.findChild<QDialog*>("doorLesson"));
        ASSERT_TRUE(lesson);
        ASSERT_EQ(lesson->course(), LessonCourse::FirstMap);
    }
    void hollow(int height = 160, int side = 0) {
        ASSERT_TRUE(draft().addBox({-128,-128,0}, {128,128,double(height)}, "GRID"));
        studio->refreshDraft();
        editor->frame();
        auto* top = editor->findChild<QWidget*>("topView");
        QTest::mouseClick(top, Qt::LeftButton, {}, top->rect().center());
        auto* action = w.findChild<QAction*>("hollowBrush");
        ASSERT_TRUE(action && action->isEnabled());
        QTimer::singleShot(0, &w, [this, side] {
            auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_TRUE(modal);
            modal->findChild<QComboBox*>("wallDirection")->setCurrentIndex(side);
            modal->findChild<QSpinBox*>("wallThickness")->setValue(16);
            EXPECT_EQ(lesson->completedSteps(), 0);
            modal->accept();
        });
        action->trigger();
    }
    void check(int count, const QString& text) {
        studio->refreshDraft();
        EXPECT_EQ(lesson->completedSteps(), count) << lesson->currentHint().toStdString();
        EXPECT_TRUE(lesson->currentHint().contains(text)) << lesson->currentHint().toStdString();
    }
};

TEST_F(FirstMapExercise, PaceEarlierHelpNeedsARealFixAndAnotherFailedEdit) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto spawn = d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","400 0 53"}});
    ASSERT_TRUE(spawn);
    check(2,"400 0 53");
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    const auto set = [&](QString value) {
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,spawn.value(),d.pairId(spawn.value(),1),"origin",value}}));
        studio->refreshDraft();
    };
    set("410 0 53");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    set("420 0 53");
    EXPECT_FALSE(lesson->coachingAdvice(false).isEmpty());
    set("0 0 53");
    ASSERT_EQ(lesson->completedSteps(),3);
    set("450 0 53");
    set("450.00 -0 53");
    for (int i=0; i<12; ++i) dock->sync();
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    set("460 0 53");
    EXPECT_FALSE(lesson->coachingAdvice(false).isEmpty());
    EXPECT_TRUE(page->toPlainText().contains("提前提示")) << page->toPlainText().toStdString();
    dock->ask("简短提示");
    EXPECT_FALSE(page->toPlainText().contains("分步指导"));
    dock->ask("自动指导");
    EXPECT_TRUE(page->toPlainText().contains("分步指导"));
    const auto rev = d.revision();
    const auto bytes = d.document().originalBytes();
    dock->ask("提示节奏");
    EXPECT_TRUE(page->toPlainText().contains("出生点 · 提前提示"));
    EXPECT_TRUE(page->toPlainText().contains("亮度 · 常规提示"));
    EXPECT_EQ(d.revision(),rev);
    EXPECT_EQ(d.document().originalBytes(),bytes);
    EXPECT_EQ(lesson->completedSteps(),2);
    editor->undo(false);
    dock->ask("提示节奏");
    EXPECT_TRUE(page->toPlainText().contains("出生点 · 常规提示"));
}

TEST_F(FirstMapExercise, PaceTwoDistinctLightsDelayOnlyBrightnessHelp) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    int id = -1;
    const auto add = [&](QString origin) {
        auto light = d.createPoint(d.revision(),{{"classname","light"},{"origin",origin},{"_light","1 2 3 0"}});
        ASSERT_TRUE(light);
        id = light.value();
        studio->refreshDraft();
        editor->locateEntity(id,false);
        studio->refreshDraft();
        ASSERT_TRUE(lesson->currentHint().contains("_light"));
    };
    const auto set = [&](QString value) {
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,2),"_light",value}}));
        studio->refreshDraft();
    };
    add("0 0 96");
    set("1 2 3 100");
    set("1 2 3 0");
    set("1 2 3 120");
    dock->ask("提示节奏");
    EXPECT_TRUE(page->toPlainText().contains("亮度 · 常规提示"));
    add("16 0 96");
    set("1 2 3 140");
    add("32 0 96");
    EXPECT_EQ(editor->selectedEntity(),id) << "before question";
    auto* action = w.findChild<QAction*>("questionPace");
    ASSERT_TRUE(action);
    action->trigger();
    EXPECT_EQ(editor->selectedEntity(),id) << "after question";
    EXPECT_TRUE(page->toPlainText().contains("亮度 · 减少提示")) << page->toPlainText().toStdString();
    EXPECT_TRUE(page->toPlainText().contains("放灯 · 常规提示"));
    const auto out = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    EXPECT_EQ(editor->selectedEntity(),id) << "after events";
    if (!out.isEmpty()) EXPECT_TRUE(dock->grab().save(out + "/m21-pace.png"));
    set("2 2 3 0");
    EXPECT_EQ(editor->selectedEntity(),-1) << "refresh clears selection, the coach must not reselect";
    set("3 2 3 0");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    EXPECT_TRUE(lesson->currentHint().contains("_light"));
    dock->ask("详细指导");
    EXPECT_TRUE(page->toPlainText().contains("分步指导"));
    dock->ask("自动指导");
    EXPECT_FALSE(page->toPlainText().contains("分步指导"));
    set("4 2 3 0");
    EXPECT_TRUE(lesson->coachingAdvice(false).contains("第四个数"));
    EXPECT_EQ(editor->selectedEntity(),-1);
    dock->ask("暂停跟练");
    dock->ask("提示节奏");
    EXPECT_TRUE(page->toPlainText().contains("已暂停"));
    dock->ask("继续跟练");
    dock->ask("提示节奏");
    EXPECT_TRUE(page->toPlainText().contains("亮度 · 常规提示"));
}

TEST_F(FirstMapExercise, PaceDeletionAndQuizDoNotCountAsRepairs) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    for (int n=0; n<2; ++n) {
        auto lamp = d.createPoint(d.revision(),{{"classname","light"},{"origin","400 0 96"}});
        ASSERT_TRUE(lamp);
        studio->refreshDraft();
        editor->locateEntity(lamp.value(),false);
        studio->refreshDraft();
        ASSERT_TRUE(lesson->currentHint().contains("400 0 96"));
        dock->ask("开始自测");
        dock->ask("判断为对");
        ASSERT_TRUE(d.removePoint(lamp.value()));
        studio->refreshDraft();
    }
    dock->ask("提示节奏");
    EXPECT_TRUE(page->toPlainText().contains("放灯 · 常规提示"));
    EXPECT_FALSE(page->toPlainText().contains("减少提示"));
    lesson->setRoomPlan(FirstMapProgress::bit(FirstMapProgress::Room) | FirstMapProgress::bit(FirstMapProgress::Spawn));
    studio->refreshDraft();
    dock->ask("提示节奏");
    const auto scoped = page->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(scoped.contains("出生点 · 常规提示"));
    EXPECT_FALSE(scoped.contains("放灯 ·") || scoped.contains("亮度 ·"));
    dock->ask("结束跟练");
    dock->ask("提示节奏");
    EXPECT_TRUE(page->toPlainText().contains("先从「选课」开始跟练"));
}

TEST_F(FirstMapExercise, AuditLightFormattingPreservesRawValuesAndDoesNotCountAsRetries) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 53"}}));
    auto lamp = d.createPoint(d.revision(),{{"classname","light"},{"origin","0 0 96"},{"_light","40 40 40 0"}});
    ASSERT_TRUE(lamp);
    check(4,"_light");
    const auto set = [&](QString value) {
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,lamp.value(),d.pairId(lamp.value(),2),"_light",value}}));
        studio->refreshDraft();
        EXPECT_EQ(d.firstValue(lamp.value(),"_light"),value);
    };
    set("040 40 40 0");
    set("40 040 40 00");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    set("41 40 40 0");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    set("42 40 40 0");
    EXPECT_FALSE(lesson->coachingAdvice(false).isEmpty());
    set("42 40 40 80");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
}

TEST_F(FirstMapExercise, AuditFormattingIsNotAnotherFailedMove) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto point = d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","400 0 53"}});
    ASSERT_TRUE(point);
    check(2,"400 0 53");
    auto move = [&](QString value) {
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,point.value(),d.pairId(point.value(),1),"origin",value}}));
        studio->refreshDraft();
        EXPECT_EQ(d.firstValue(point.value(),"origin"),value);
    };
    move("400.0 0 53");
    move("400.00 -0 53.0");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    dock->ask("练习总结");
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    EXPECT_TRUE(page->toPlainText().contains("尚未发现重复卡点"));
    move("401 0 53");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    move("402 0 53");
    EXPECT_FALSE(lesson->coachingAdvice(false).isEmpty());
    move("0 0 53");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    EXPECT_EQ(lesson->completedSteps(),3);
}

TEST_F(FirstMapExercise, M29ProactiveSpawnCoachUsesConfirmedRepairAndNeverMovesSelection) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto point = d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","400 0 53"}});
    ASSERT_TRUE(point);
    check(2,"400 0 53");
    auto* card = dock->findChild<QWidget*>("practiceCoach");
    auto* line = dock->findChild<QLabel*>("coachStep");
    auto* show = dock->findChild<QPushButton*>("coachShow");
    auto* skip = dock->findChild<QPushButton*>("coachDismiss");
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(card && line && show && skip && top);
    auto move = [&](QString xyz) {
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,point.value(),d.pairId(point.value(),1),"origin",xyz}}));
        studio->refreshDraft();
    };
    EXPECT_FALSE(card->isVisible());
    move("410 0 53");
    for (int i = 0; i < 10; ++i) studio->refreshDraft();
    EXPECT_FALSE(card->isVisible());
    move("420 0 53");
    ASSERT_TRUE(card->isVisible() && show->isVisible());
    EXPECT_TRUE(line->text().contains("#" + QString::number(point.value())) && line->text().contains("origin"));
    EXPECT_TRUE(line->text().contains("第 1 个数") && line->text().contains("-112 < X < 112"))
        << line->text().toStdString();
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    const auto bytes = d.document().originalBytes();
    const auto rev = d.revision();
    const auto selected = editor->selectedEntity();
    QApplication::processEvents();
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) ASSERT_TRUE(dock->grab().save(path + "/coach.png"));
    show->click();
    EXPECT_EQ(lesson->highlightedEntity(top), point.value());
    EXPECT_EQ(editor->selectedEntity(), selected);
    EXPECT_EQ(d.revision(), rev);
    EXPECT_EQ(d.document().originalBytes(), bytes);
    move("0 0 53");
    ASSERT_TRUE(card->isVisible());
    EXPECT_TRUE(line->text().contains("出生点") && line->text().contains("已通过")) << line->text().toStdString();
    EXPECT_FALSE(show->isVisible());
    EXPECT_EQ(lesson->completedSteps(),3);
    if (!path.isEmpty()) ASSERT_TRUE(dock->grab().save(path + "/coach-fixed.png"));
    editor->undo(false);
    EXPECT_FALSE(card->isVisible());
    EXPECT_TRUE(d.canRedo());
    EXPECT_EQ(lesson->completedSteps(),2);
}

TEST_F(FirstMapExercise, M29CoachChecksVerticalSpawnOffsetAndReevaluatesAxisWithoutRounding) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    const auto spawn = d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","0 0 200"}});
    ASSERT_TRUE(spawn);
    studio->refreshDraft();
    auto* line = dock->findChild<QLabel*>("coachStep");
    ASSERT_TRUE(line);
    auto move = [&](QString xyz) {
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,spawn.value(),d.pairId(spawn.value(),1),"origin",xyz}}));
        studio->refreshDraft();
    };
    move("0 0 180");
    move("0 0 143");
    ASSERT_TRUE(line->isVisible());
    EXPECT_TRUE(line->text().contains("15 < Z < 143")) << line->text().toStdString();
    move("0 -112.125 53");
    EXPECT_TRUE(line->text().contains("第 2 个数") && line->text().contains("-112 < Y < 112"));
    EXPECT_EQ(d.firstValue(spawn.value(),"origin"), "0 -112.125 53");
}

TEST_F(FirstMapExercise, M29DismissedIssueStaysQuietAndDifferentLampCanAskAgain) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","0 0 53"}}));
    auto lamp = d.createPoint(d.revision(),{{"classname","light"},{"origin","0 0 96"},{"_light","40 40 40 0"}});
    ASSERT_TRUE(lamp);
    check(4,"_light");
    auto* line = dock->findChild<QLabel*>("coachStep");
    auto* skip = dock->findChild<QPushButton*>("coachDismiss");
    ASSERT_TRUE(line && skip);
    auto set = [&](int id, QString value) {
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,2),"_light",value}}));
        studio->refreshDraft();
    };
    set(lamp.value(),"50 40 40 0");
    set(lamp.value(),"60 40 40 0");
    ASSERT_TRUE(skip->isVisible());
    EXPECT_TRUE(line->text().contains("_light"));
    skip->click();
    set(lamp.value(),"70 40 40 0");
    EXPECT_FALSE(line->isVisible());
    dock->ask("练习总结");
    studio->refreshDraft();
    EXPECT_FALSE(line->isVisible());
    set(lamp.value(),"70 40 40 100");
    EXPECT_FALSE(line->isVisible());
    ASSERT_TRUE(d.removePoint(lamp.value()));
    studio->refreshDraft();
    auto other = d.createPoint(d.revision(),{{"classname","light"},{"origin","16 0 96"},{"_light","40 40 40 0"}});
    ASSERT_TRUE(other);
    studio->refreshDraft();
    set(other.value(),"50 40 40 0");
    set(other.value(),"60 40 40 0");
    EXPECT_TRUE(line->isVisible() && line->text().contains("#" + QString::number(other.value())));
    dock->ask("暂停跟练");
    EXPECT_FALSE(line->isVisible());
    dock->ask("继续跟练");
    EXPECT_FALSE(line->isVisible());
    set(other.value(),"70 40 40 0");
    set(other.value(),"80 40 40 0");
    ASSERT_TRUE(line->isVisible());
    ASSERT_TRUE(d.removePoint(other.value()));
    studio->refreshDraft();
    EXPECT_FALSE(line->isVisible());
}

TEST_F(FirstMapExercise, M28RemembersCheckedStepsWithoutRestoringDraftCompletion) {
    dock->ask("开启学习记忆");
    hollow();
    ASSERT_TRUE(draft().paintFace(0,0,0,"BRICK"));
    check(2,"出生点");
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    dock->ask("学习记忆");
    auto facts = page->toPlainText().section("AI 助手", -1);
    EXPECT_TRUE(facts.contains("实操曾通过 · 房间 / 贴图") && facts.contains("最近练习 · 出生点"))
        << facts.toStdString();
    ASSERT_TRUE(draft().undo());
    check(1,"贴图");
    dock->ask("学习记忆");
    EXPECT_TRUE(page->toPlainText().contains("实操曾通过 · 房间 / 贴图"));
    dock->ask("练习总结");
    EXPECT_TRUE(page->toPlainText().section("AI 助手", -1).contains("1/6"));
    EXPECT_TRUE(draft().canRedo());
}

TEST_F(FirstMapExercise, ReviewRetainsPastDifficultyButUsesLiveProgressAndDoesNotEdit) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto point = d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","400 0 53"}});
    ASSERT_TRUE(point);
    check(2,"400 0 53");
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    auto move = [&](QString position) {
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,point.value(),d.pairId(point.value(),1),"origin",position}}));
        studio->refreshDraft();
    };
    move("410 0 53");
    for (int i=0; i<10; ++i) studio->refreshDraft();
    dock->ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("尚未发现重复卡点"));
    dock->ask("简短提示");
    move("420 0 53");
    move("0 0 53");
    check(3,"→ 放灯");
    const auto bytes = d.document().originalBytes();
    const auto rev = d.revision();
    const auto selected = editor->selectedEntity();
    dock->ask("练习总结");
    const auto text = page->toPlainText();
    EXPECT_TRUE(text.contains("曾经卡住") && text.contains("出生点") && text.contains("3/6")) << text.toStdString();
    EXPECT_FALSE(text.contains("420 0 53"));
    EXPECT_TRUE(text.contains("→ 放灯"));
    QApplication::processEvents();
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(dock->grab().save(path + "/m18-review.png"));
    dock->ask("开始自测");
    EXPECT_TRUE(page->toPlainText().contains("出生点只要在房间内"));
    auto* yes = dock->findChild<QPushButton*>("reviewTrue");
    auto* no = dock->findChild<QPushButton*>("reviewFalse");
    ASSERT_TRUE(yes && no && yes->isVisible());
    yes->click();
    EXPECT_TRUE(page->toPlainText().contains("再想一想"));
    EXPECT_FALSE(yes->isVisible());
    dock->ask("开始自测");
    no->click();
    EXPECT_TRUE(page->toPlainText().contains("答对了"));
    dock->ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("已答对 1"));
    EXPECT_EQ(lesson->completedSteps(),3);
    EXPECT_EQ(editor->selectedEntity(),selected);
    EXPECT_EQ(d.document().originalBytes(),bytes);
    EXPECT_EQ(d.revision(),rev);
    dock->ask("结束跟练");
    dock->ask("教我做第一张地图");
    dock->ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("尚未发现重复卡点"));
    EXPECT_FALSE(page->toPlainText().contains("已答对 1"));
}

TEST_F(FirstMapExercise, ReviewRecommendsOnlyTheOfferedStageAndPrioritizesRepair) {
    auto& d = draft();
    dock->ask("我想画一个方块，再贴图，再做门板，最后编译");
    dock->ask("开始任务");
    ASSERT_EQ(lesson->course(),LessonCourse::Block);
    ASSERT_TRUE(d.addBox({0,0,0},{128,128,128},"GRID"));
    lesson->committed(LessonCourse::Block,d,{0,0,-1});
    studio->refreshDraft();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(page);
    dock->ask("推荐下一课");
    EXPECT_TRUE(page->toPlainText().contains("建议下一课") && page->toPlainText().contains("2/4"))
        << page->toPlainText().toStdString();
    EXPECT_EQ(lesson->course(),LessonCourse::Block);
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Texture);
    editor->undo(false);
    const auto rev = d.revision();
    dock->ask("推荐下一课");
    EXPECT_TRUE(page->toPlainText().contains("前面有一步需要复查"));
    EXPECT_FALSE(page->toPlainText().contains("建议下一课"));
    dock->ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("本次练过") && page->toPlainText().contains("画第一个方块"));
    EXPECT_EQ(lesson->course(),LessonCourse::Texture);
    EXPECT_EQ(d.revision(),rev);
}

TEST_F(FirstMapExercise, ReviewQuizExpiresOnPauseAndRevisionAndRequiresExplicitCommand) {
    auto* quiz = w.findChild<QAction*>("questionQuiz");
    auto* yes = dock->findChild<QPushButton*>("reviewTrue");
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(quiz && yes && page);
    dock->ask("不要开始自测");
    EXPECT_FALSE(yes->isVisible());
    quiz->trigger();
    EXPECT_TRUE(yes->isVisible());
    dock->ask("暂停跟练");
    EXPECT_FALSE(yes->isVisible());
    dock->ask("开始自测");
    EXPECT_FALSE(yes->isVisible());
    dock->ask("继续跟练");
    quiz->trigger();
    EXPECT_TRUE(yes->isVisible());
    ASSERT_TRUE(draft().addBox({0,0,0},{64,64,64},"GRID"));
    studio->refreshDraft();
    EXPECT_FALSE(yes->isVisible());
    yes->click();
    dock->ask("练习总结");
    EXPECT_TRUE(page->toPlainText().contains("已答对 0"));
    EXPECT_FALSE(page->toPlainText().contains("再想一想"));
}

TEST_F(FirstMapExercise, AdaptiveGuidanceCountsOnlyChangesToTheProblemField) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto point = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","400 0 53"}});
    ASSERT_TRUE(point);
    check(2, "400 0 53");
    auto* history = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history);
    const auto expanded = [&] { return history->toPlainText().contains("分步指导"); };
    const auto move = [&](QString xyz) {
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,point.value(),d.pairId(point.value(),1),"origin",xyz}}));
        studio->refreshDraft();
    };
    move("410 0 53");
    ASSERT_TRUE(d.addBox({500,500,0},{520,520,16},"GRID"));
    for (int i=0; i<5; ++i) studio->refreshDraft();
    EXPECT_FALSE(expanded());
    move("420 0 53");
    EXPECT_TRUE(expanded()) << history->toPlainText().toStdString();
    EXPECT_TRUE(history->toPlainText().contains("0 0 53"));
    const auto bytes = d.document().originalBytes();
    const auto rev = d.revision();
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    if (!output.isEmpty()) EXPECT_TRUE(dock->grab().save(output + "/m17-spawn.png"));
    dock->ask("简短提示");
    EXPECT_FALSE(expanded());
    EXPECT_TRUE(history->toPlainText().contains("420 0 53"));
    EXPECT_FALSE(history->toPlainText().contains("→ 出生点"));
    dock->ask("查看进度");
    EXPECT_TRUE(history->toPlainText().contains("→ 出生点"));
    dock->ask("自动指导");
    EXPECT_TRUE(expanded());
    EXPECT_EQ(d.revision(),rev);
    EXPECT_EQ(d.document().originalBytes(),bytes);
    move("0 0 53");
    EXPECT_EQ(lesson->completedSteps(),3);
    EXPECT_FALSE(expanded());
    editor->undo(false);
    EXPECT_FALSE(expanded());
    move("430 0 53");
    EXPECT_FALSE(expanded());
    dock->ask("暂停跟练");
    dock->ask("继续跟练");
    move("440 0 53");
    EXPECT_FALSE(expanded());
}

TEST_F(FirstMapExercise, AdaptiveLightIgnoresPositionEditsAndClearsOnValidBrightness) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 53"}}));
    auto lamp = d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 96"},{"_light","40 40 40 0"}});
    ASSERT_TRUE(lamp);
    check(4, "_light");
    const auto set = [&](int index, QString key, QString value) {
        ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,lamp.value(),d.pairId(lamp.value(),index),key,value}}));
        studio->refreshDraft();
    };
    set(2,"_light","50 40 40 0");
    set(1,"origin","10 0 96");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    set(2,"_light","60 40 40 0");
    EXPECT_TRUE(lesson->coachingAdvice(false).contains("第四个数"));
    set(2,"_light","60 40 40 100");
    EXPECT_TRUE(lesson->coachingAdvice(false).isEmpty());
    EXPECT_EQ(lesson->completedSteps(),5);
}

TEST_F(FirstMapExercise, AdaptiveModesAreExplicitAndExpireWithTheLesson) {
    const auto rev = draft().revision();
    auto* history = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history);
    auto* detail = w.findChild<QAction*>("questionDetailed");
    ASSERT_TRUE(detail);
    detail->trigger();
    const auto expanded = [&] { return history->toPlainText().contains("分步指导"); };
    EXPECT_TRUE(expanded());
    EXPECT_TRUE(history->toPlainText().contains("256"));
    dock->ask("暂停跟练");
    EXPECT_FALSE(expanded());
    dock->ask("继续跟练");
    EXPECT_TRUE(expanded());
    dock->ask("简短提示");
    EXPECT_FALSE(expanded());
    dock->ask("不要详细指导");
    dock->sync(true);
    EXPECT_FALSE(expanded());
    dock->ask("详细指导");
    EXPECT_TRUE(expanded());
    dock->ask("结束跟练");
    dock->ask("教我做第一张地图");
    EXPECT_FALSE(expanded());
    EXPECT_EQ(draft().revision(),rev);
}

TEST_F(FirstMapExercise, RoomEvidenceSurvivesResumeButNotUnrelatedPaintOrMissingWall) {
    hollow();
    check(1, "→ 贴图");
    editor->undo(false);
    check(0, "→ 房间");
    editor->undo(true);
    check(1, "→ 贴图");
    ASSERT_TRUE(draft().addBox({256,256,0}, {288,288,16}, "GRID"));
    ASSERT_TRUE(draft().paintFace(0,6,0,"BRICK"));
    check(1, "→ 贴图");
    ASSERT_TRUE(draft().paintFace(0,0,0,"BRICK"));
    check(2, "→ 出生点");
    auto* progress = w.findChild<QProgressBar*>("questionProgress");
    ASSERT_TRUE(progress);
    EXPECT_EQ(progress->maximum(), 6);
    EXPECT_TRUE(lesson->currentHint().contains("info_player_start"));
    EXPECT_TRUE(lesson->currentHint().contains("0 0 53"));
    QApplication::processEvents();
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) EXPECT_TRUE(dock->grab().save(output + "/m9-spawn.png"));
    dock->ask("暂停跟练");
    EXPECT_TRUE(lesson->paused());
    dock->ask("继续跟练");
    EXPECT_FALSE(lesson->paused());
    EXPECT_EQ(lesson->completedSteps(), 2);
    dock->ask("结束跟练");
    dock->ask("教我做个房间");
    EXPECT_EQ(progress->maximum(), 4);
    dock->ask("继续第一张地图");
    dock->ask("查看进度");
    EXPECT_EQ(progress->value(), 2);
    EXPECT_EQ(progress->maximum(), 6);
    ASSERT_TRUE(draft().removeBrush(0,2));
    check(0, "→ 房间");
    EXPECT_TRUE(lesson->currentHint().contains("墙体已改变"));
    editor->undo(false);
    check(2, "→ 出生点");
    MapDraft other(draft().document());
    lesson->present(other, {});
    EXPECT_EQ(lesson->completedSteps(), 0);
}

TEST_F(FirstMapExercise, TestsStandingSpaceBeforeGivingAnySpawnCoordinates) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.addBox({-24,-24,16}, {24,24,96}, "GRID"));
    check(2, "设为");
    EXPECT_FALSE(lesson->currentHint().contains("设为 0 0 53"));
    ASSERT_TRUE(d.addBox({-112,-112,16}, {112,112,96}, "GRID"));
    check(2, "未找到");
    EXPECT_FALSE(lesson->currentHint().contains("设为"));
    editor->undo(false);
    check(2, "设为");
}

TEST_F(FirstMapExercise, LowCeilingAccountsForPlayerOffset) {
    hollow(105); // Interior height 73. A spawn at floor + 37 would clip the ceiling.
    ASSERT_TRUE(draft().paintFace(0,0,0,"BRICK"));
    check(2, "0 0 52");
}

TEST_F(FirstMapExercise, SelectedAndRecentIssuesCycleWithoutEditingAndMatchInspection) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto a = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","400 0 53"}});
    auto b = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 24"}});
    ASSERT_TRUE(a && b);
    check(2, "待核对 2 项");
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,a.value(),d.pairId(a.value(),1),"origin","410 0 53"}}));
    check(2, "410 0 53");
    editor->locateEntity(b.value(),false);
    check(2, "重叠");
    const auto bytes = d.document().originalBytes();
    const auto revision = d.revision();
    dock->ask("检查所选");
    EXPECT_TRUE(dock->findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("站立空间与实体"));
    editor->showTutorPanel();
    w.findChild<QPushButton*>("tutorInspect")->click();
    EXPECT_TRUE(w.findChild<QTextBrowser*>("tutorDetail")->toPlainText().contains("站立空间与实体"));
    dock->ask("下一个问题");
    EXPECT_TRUE(lesson->currentHint().contains("410 0 53"));
    dock->ask("指给我看");
    EXPECT_EQ(lesson->highlightedEntity(editor->findChild<QWidget*>("topView")), a.value());
    dock->ask("上一个问题");
    EXPECT_TRUE(lesson->currentHint().contains("重叠"));
    for (int i = 0; i < 4; ++i) dock->ask("下一处问题");
    EXPECT_TRUE(lesson->currentHint().contains("重叠"));
    EXPECT_EQ(d.revision(), revision);
    EXPECT_EQ(editor->selectedEntity(), b.value());
    EXPECT_EQ(d.document().originalBytes(), bytes);
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(w.grab().save(path + "/m12-review.png"));
    ASSERT_TRUE(d.removePoint(a.value()));
    check(2, "重叠");
    EXPECT_FALSE(lesson->currentHint().contains("待核对 2 项"));
    editor->undo(false);
    check(2, "待核对 2 项");
    MapDraft other(d.document());
    lesson->present(other, {});
    EXPECT_EQ(lesson->completedSteps(), 0);
    EXPECT_FALSE(lesson->currentHint().contains("待核对"));
}

TEST_F(FirstMapExercise, SelectedLampCanBeCheckedBeforeTheSpawnStep) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    const auto lamp = d.createPoint(d.revision(), {{"classname","light"},{"origin","400 0 110"}});
    ASSERT_TRUE(lamp);
    check(2, "→ 出生点");
    editor->locateEntity(lamp.value(), false);
    check(2, "把灯移到房间内");
    dock->ask("回到当前步骤");
    EXPECT_TRUE(lesson->currentHint().contains("info_player_start"));
    EXPECT_EQ(editor->selectedEntity(), lamp.value());
}

TEST_F(FirstMapExercise, ReviewsExtraLampsWithoutSubtractingCompletedSteps) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 53"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 120"},{"_light","255 255 255 150"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","400 0 120"}}));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","32 0 120"},{"_light","255 255 255 0"}}));
    check(5, "→ 编译");
    dock->ask("下一个问题");
    EXPECT_TRUE(lesson->currentHint().contains("400 0 120"));
    dock->ask("下一个问题");
    EXPECT_TRUE(lesson->currentHint().contains("亮度为零"));
    EXPECT_EQ(lesson->completedSteps(), 5);
    dock->ask("回到当前步骤");
    EXPECT_TRUE(lesson->currentHint().contains("F9"));
    dock->ask("暂停跟练");
    dock->ask("上一个问题");
    EXPECT_TRUE(lesson->paused());
}

TEST_F(FirstMapExercise, FollowUpRechecksOriginalSpawnAndDistinguishesAnotherProblem) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    const auto player = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 24"}});
    ASSERT_TRUE(player);
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","800 0 110"}}));
    check(2,"重叠");
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    dock->ask("哪里错了");
    dock->ask("刚才那个为什么还不行");
    EXPECT_TRUE(page->toPlainText().section("刚才那个为什么还不行",-1).contains("重叠"));
    const int id = player.value();
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,id,d.pairId(id,1),"origin","32 0 53"}}));
    check(3,"→ 放灯");
    const auto rev = d.revision();
    const auto selection = editor->selectedEntity();
    dock->ask("我改好了，接下来呢？");
    const auto text = page->toPlainText();
    EXPECT_TRUE(text.contains("没有再发现") && text.contains("800 0 110")) << text.toStdString();
    EXPECT_FALSE(text.contains("0 0 24"));
    EXPECT_EQ(d.revision(),rev);
    EXPECT_EQ(editor->selectedEntity(),selection);
    QApplication::processEvents();
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(dock->grab().save(path + "/m13-follow.png"));
    editor->undo(false);
    dock->ask("刚才那个呢");
    EXPECT_TRUE(page->toPlainText().contains("重叠"));
    ASSERT_TRUE(d.removeBrush(0,1));
    studio->refreshDraft();
    dock->ask("再检查一下");
    EXPECT_TRUE(page->toPlainText().contains("无法复查原问题"));
}

TEST_F(FirstMapExercise, UnqualifiedQuestionMovesOnToTheNewIssue) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto player = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 24"}});
    ASSERT_TRUE(player);
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","800 0 110"}}));
    check(2,"重叠");
    dock->ask("哪里错了");
    const int id = player.value();
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,id,d.pairId(id,1),"origin","32 0 53"}}));
    check(3,"→ 放灯");
    dock->ask("我改好了，接下来呢");
    dock->ask("它现在怎么样了");
    const auto latest = dock->findChild<QTextBrowser*>("questionHistory")->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(latest.contains("800 0 110"));
    EXPECT_FALSE(latest.contains("没有再发现") || latest.contains("info_player_start"));
}

TEST_F(FirstMapExercise, ActsOnVisibleIssueBeforeAsking) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    const auto player = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","400 0 53"}});
    ASSERT_TRUE(player);
    check(2,"400 0 53");
    int id = player.value();
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,id,d.pairId(id,1),"origin","0 0 53"}}));
    check(3,"→ 放灯");
    dock->ask("我改好了，接下来呢");
    EXPECT_TRUE(dock->findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("没有再发现"));
}

TEST_F(FirstMapExercise, ChainRoomRepairsFollowActualEditsUndoAndRedo) {
    dock->ask("我想先做个有出生点和灯的房间，然后做门板，最后编译");
    dock->ask("开始任务");
    hollow();
    auto& d = draft();
    auto spawn = d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","0 0 53"}});
    auto lamp = d.createPoint(d.revision(),{{"classname","light"},{"origin","0 0 96"}});
    ASSERT_TRUE(spawn && lamp);
    check(3,"任务清单已通过");
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Bind);
    const int a = spawn.value(), b = lamp.value();
    const auto move = [&](int id, QString xyz) {
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,1),"origin",xyz}}));
        studio->refreshDraft();
    };
    move(b,"420 0 96");
    move(a,"400 0 53");
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    const auto selection = editor->selectedEntity();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    auto* back = dock->findChild<QPushButton*>("questionRepair");
    ASSERT_TRUE(page && back && back->isVisible());
    const auto reply = [&] { return page->toPlainText().section("AI 助手",-1); };
    const auto first = "info_player_start #" + QString::number(a);
    const auto second = "light #" + QString::number(b);
    EXPECT_TRUE(reply().contains("待修正 2 项") && reply().contains(first));
    EXPECT_FALSE(reply().contains(second)); // keep the automatic prompt short
    dock->ask("应该先改哪一步？");
    const auto plan = reply();
    EXPECT_TRUE(plan.contains("1/3") && plan.contains(first) && plan.contains(second)
                && plan.indexOf(first)<plan.indexOf(second)) << plan.toStdString();
    EXPECT_TRUE(plan.contains("400 0 53") && plan.contains("420 0 96"));
    EXPECT_TRUE(plan.contains("origin") && plan.contains("超出"));
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    if (!path.isEmpty()) EXPECT_TRUE(dock->grab().save(path + "/m22-chain.png"));
    dock->ask("我卡住了");
    EXPECT_TRUE(reply().contains(first));
    dock->ask("我修好了，还有哪几步没过？");
    EXPECT_TRUE(reply().contains("待修正 2 项"));
    dock->ask("下一阶段");
    EXPECT_EQ(lesson->course(),LessonCourse::Bind);
    EXPECT_EQ(editor->selectedEntity(),selection);
    EXPECT_EQ(d.revision(),rev);
    EXPECT_EQ(d.document().originalBytes(),before);
    move(a,"0 0 53");
    dock->ask("还剩几处？");
    EXPECT_TRUE(reply().contains("待修正 1 项") && reply().contains(second) && !reply().contains(first));
    editor->undo(false);
    dock->ask("修正顺序");
    EXPECT_TRUE(reply().contains("撤销后") && reply().contains("待修正 2 项"));
    editor->undo(true);
    dock->ask("修正顺序");
    EXPECT_TRUE(reply().contains("重做后") && reply().contains("待修正 1 项"));
    move(b,"0 0 96");
    dock->ask("我改好了，还有吗？");
    EXPECT_TRUE(reply().contains("前序阶段已通过复查") && !reply().contains(second));
    EXPECT_TRUE(back->isHidden());
    EXPECT_EQ(lesson->course(),LessonCourse::Bind);
}

TEST_F(FirstMapExercise, ChainSameLightSharesPositionCheckButKeepsBrightness) {
    auto& d = draft();
    auto point = d.createPoint(d.revision(),{{"classname","light"},{"origin","0 0 100"},{"_light","255 200 100 120"}});
    ASSERT_TRUE(point);
    const int id = point.value();
    studio->refreshDraft();
    editor->locateEntity(id,false);
    dock->ask("我想放灯，然后调整亮度，最后编译");
    dock->ask("开始任务");
    dock->ask("下一阶段");
    editor->locateEntity(id,false);
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Compile);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,1),"origin","broken"},
                                      {PairAction::Set,id,d.pairId(id,2),"_light","255 200 100 0"}}));
    studio->refreshDraft();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    const auto ask = [&](QString q) {
        dock->ask(q);
        return page->toPlainText().section("AI 助手",-1);
    };
    const auto plan = ask("修正顺序");
    EXPECT_TRUE(plan.contains("待修正 2 项") && plan.contains("1/3") && plan.contains("2/3"));
    EXPECT_TRUE(plan.contains("broken") && plan.contains("亮度为零")
                && plan.indexOf("origin") < plan.indexOf("_light")) << plan.toStdString();
    EXPECT_EQ(plan.count("无法确认点实体"),1);
    EXPECT_FALSE(ask("下一步点哪里").contains("F9"));
    EXPECT_FALSE(ask("我卡住了").contains("F9"));
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,2),"_light","255 200 100 150"}}));
    studio->refreshDraft();
    const auto remaining = ask("还有哪些步骤没过");
    EXPECT_TRUE(remaining.contains("待修正 1 项") && remaining.contains("broken"));
    EXPECT_FALSE(remaining.contains("亮度为零"));
    EXPECT_EQ(lesson->course(),LessonCourse::Compile);
    editor->undo(false);
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,1),"origin","0 0 96"}}));
    studio->refreshDraft();
    const auto last = ask("修正顺序");
    EXPECT_TRUE(last.contains("待修正 1 项") && last.contains("2/3") && last.contains("_light"));
    const auto rev = d.revision();
    dock->ask("回去修正");
    EXPECT_EQ(lesson->course(),LessonCourse::Brightness);
    EXPECT_EQ(d.revision(),rev);
}

TEST_F(FirstMapExercise, ChainRechecksOnlyTheRequestedRoomStepsAndBoundsLongLists) {
    dock->ask("我想先做个有出生点和灯的房间，然后做门板，最后编译");
    dock->ask("开始任务");
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.createPoint(d.revision(),{{"classname","info_player_start"},{"origin","0 0 53"}}));
    QList<int> lights;
    for (int i=0; i<8; ++i) {
        auto light = d.createPoint(d.revision(),{{"classname","light"},{"origin",QString::number(i*8)+" 0 96"}});
        ASSERT_TRUE(light);
        lights << light.value();
    }
    check(3,"任务清单已通过");
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Bind);
    for (int id : lights)
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,1),"origin","400 0 96"}}));
    studio->refreshDraft();
    dock->ask("修正顺序");
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    auto reply = page->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(reply.contains("待修正 8 项") && reply.contains("另有 2 项")) << reply.toStdString();
    EXPECT_EQ(reply.count("light #"),6);
    EXPECT_FALSE(reply.contains("_light"));
    for (int id : lights.mid(0,6))
        ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,1),"origin","0 0 96"}}));
    studio->refreshDraft();
    dock->ask("修正顺序");
    reply = page->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(reply.contains("待修正 2 项") && reply.contains("light #" + QString::number(lights.last())));
    EXPECT_FALSE(reply.contains("另有"));
}

TEST_F(FirstMapExercise, ChainMovedBrushShowsCurrentAndExpectedTextureBeforeBindingRepair) {
    dock->ask("我想画一个方块，再贴图，再做门板，最后编译");
    dock->ask("开始任务");
    auto& d = draft();
    ASSERT_TRUE(d.addBox({0,0,0},{128,128,128},"GRID"));
    lesson->committed(LessonCourse::Block,d,{0,0,-1});
    studio->refreshDraft();
    dock->ask("下一阶段");
    ASSERT_TRUE(d.paintFace(0,0,1,"BRICK"));
    lesson->committed(LessonCourse::Texture,d,{0,0,1});
    studio->refreshDraft();
    dock->ask("下一阶段");
    const auto moved = d.convertBrushes({{0,0}},"func_door");
    ASSERT_TRUE(moved);
    const int id = moved.value().cbegin()->first;
    studio->refreshDraft();
    editor->locateEntity(id,false);
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Compile);
    ASSERT_TRUE(d.paintFace(id,0,1,"WOOD"));
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,0),"classname","func_wall"}}));
    studio->refreshDraft();
    auto* page = dock->findChild<QTextBrowser*>("questionHistory");
    dock->ask("修正顺序");
    const auto plan = page->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(plan.contains("待修正 2 项") && plan.contains("2/4") && plan.contains("3/4"));
    EXPECT_TRUE(plan.contains("面 1") && plan.contains("WOOD") && plan.contains("BRICK")
                && plan.indexOf("WOOD") < plan.indexOf("func_door")) << plan.toStdString();
    ASSERT_TRUE(d.paintFace(id,0,1,"BRICK"));
    studio->refreshDraft();
    dock->ask("修正顺序");
    const auto remaining = page->toPlainText().section("AI 助手",-1);
    EXPECT_TRUE(remaining.contains("待修正 1 项") && remaining.contains("3/4") && !remaining.contains("WOOD"));
    const auto rev = d.revision();
    dock->ask("回去修正");
    EXPECT_EQ(lesson->course(),LessonCourse::Bind);
    EXPECT_EQ(d.revision(),rev);
}

TEST_F(FirstMapExercise, EarlierBrushSurvivesBindingButLostTextureRequiresRepair) {
    auto& d = draft();
    dock->ask("我想画一个方块，再贴图，再做门板，最后编译");
    dock->ask("开始任务");
    ASSERT_EQ(lesson->course(),LessonCourse::Block);
    ASSERT_TRUE(d.addBox({0,0,0},{128,128,128},"GRID"));
    lesson->committed(LessonCourse::Block,d,{0,0,-1});
    studio->refreshDraft();
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Texture);
    ASSERT_TRUE(d.paintFace(0,0,1,"BRICK"));
    lesson->committed(LessonCourse::Texture,d,{0,0,1});
    studio->refreshDraft();
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Bind);
    const auto moved = d.convertBrushes({{0,0}},"func_door");
    ASSERT_TRUE(moved);
    const auto owner = moved.value().cbegin()->first;
    studio->refreshDraft();
    editor->locateEntity(owner,false);
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Compile);
    ASSERT_TRUE(d.paintFace(owner,0,1,"WOOD"));
    studio->refreshDraft();
    auto* history = dock->findChild<QTextBrowser*>("questionHistory");
    EXPECT_TRUE(history->toPlainText().contains("2/4") && history->toPlainText().contains("BRICK")
                && history->toPlainText().contains("面 1")) << history->toPlainText().toStdString();
    auto* repair = dock->findChild<QPushButton*>("questionRepair");
    ASSERT_TRUE(repair && repair->isVisible());
    repair->click();
    ASSERT_EQ(lesson->course(),LessonCourse::Texture);
    editor->undo(false);
    EXPECT_EQ(lesson->completedSteps(),4);
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Bind);
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Compile);
    editor->undo(false);
    EXPECT_TRUE(history->toPlainText().contains("3/4") && history->toPlainText().contains("func_door"));
    editor->undo(false);
    editor->undo(false);
    EXPECT_TRUE(history->toPlainText().contains("1/4"));
}

TEST_F(FirstMapExercise, EarlierRoomBreakBlocksNextWithoutSwitchingOrEditing) {
    dock->ask("我想先做个有出生点和灯的房间，然后做门板，最后编译");
    dock->ask("开始任务");
    ASSERT_EQ(lesson->totalSteps(),3);
    hollow();
    auto& d = draft();
    auto player = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 53"}});
    ASSERT_TRUE(player);
    auto lamp = d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 108"}});
    ASSERT_TRUE(lamp);
    check(3,"任务清单已通过");
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Bind);
    auto* history = dock->findChild<QTextBrowser*>("questionHistory");
    auto* next = dock->findChild<QPushButton*>("questionNext");
    const auto id = lamp.value();
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,1),"origin","256 0 108"}}));
    studio->refreshDraft();
    const auto before = d.document().originalBytes();
    const auto rev = d.revision();
    const auto selected = editor->selectedEntity();
    const auto text = history->toPlainText();
    EXPECT_TRUE(text.contains("1/3") && text.contains("2/3") && text.contains("origin") &&
                text.contains("light #" + QString::number(id)) && text.contains("超出")) << text.toStdString();
    EXPECT_TRUE(text.contains("把灯移到房间内") && text.contains("修正后继续当前阶段"));
    auto* repair = dock->findChild<QPushButton*>("questionRepair");
    ASSERT_TRUE(repair && repair->isVisible());
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    if (!path.isEmpty()) EXPECT_TRUE(dock->grab().save(path + "/m16-room.png"));
    dock->ask("复查前面步骤");
    EXPECT_TRUE(history->toPlainText().contains("超出"));
    EXPECT_TRUE(next->isHidden());
    EXPECT_EQ(lesson->course(),LessonCourse::Bind);
    dock->ask("暂停任务");
    EXPECT_TRUE(repair->isHidden());
    dock->ask("回去修正");
    EXPECT_EQ(lesson->course(),LessonCourse::Bind);
    dock->ask("继续任务");
    ASSERT_TRUE(repair->isVisible());
    EXPECT_EQ(d.document().originalBytes(),before);
    EXPECT_EQ(editor->selectedEntity(),selected);
    repair->click();
    ASSERT_EQ(lesson->course(),LessonCourse::FirstMap);
    EXPECT_EQ(lesson->totalSteps(),3);
    EXPECT_EQ(d.revision(),rev);
    check(2,"超出");
    editor->undo(false);
    check(3,"任务清单已通过");
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Bind);
    EXPECT_TRUE(repair->isHidden());
    editor->undo(true);
    EXPECT_TRUE(repair->isVisible());
    editor->undo(false);
    EXPECT_TRUE(repair->isHidden());
    dock->ask("回去修正");
    EXPECT_EQ(lesson->course(),LessonCourse::Bind);
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","800 800 108"}}));
    studio->refreshDraft();
    EXPECT_TRUE(repair->isHidden()); // an unrelated new lamp does not invalidate the original one
    editor->undo(false);
    ASSERT_TRUE(d.addBox({-16,-16,44},{16,16,64},"GRID"));
    studio->refreshDraft();
    EXPECT_TRUE(history->toPlainText().contains("重叠"));
    editor->undo(false);
    ASSERT_TRUE(d.removeBrush(0,0));
    studio->refreshDraft();
    EXPECT_TRUE(history->toPlainText().contains("墙体"));
    dock->ask("结束任务");
    dock->ask("复查前面步骤");
    EXPECT_TRUE(repair->isHidden());
}

TEST_F(FirstMapExercise, EarlierLightUsesOriginalEntityAndGuardsAdvance) {
    auto& d = draft();
    auto original = d.createPoint(d.revision(),{{"classname","light"},{"origin","0 0 100"},{"_light","255 255 255 120"}});
    ASSERT_TRUE(original);
    auto other = d.createPoint(d.revision(),{{"classname","light"},{"origin","120 0 100"},{"_light","255 255 255 120"}});
    ASSERT_TRUE(other);
    studio->refreshDraft();
    editor->locateEntity(original.value(),false);
    dock->ask("我想放灯，然后调整亮度，最后编译");
    dock->ask("开始任务");
    ASSERT_EQ(lesson->course(),LessonCourse::Light);
    ASSERT_EQ(lesson->completedSteps(),4);
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Brightness);
    editor->locateEntity(other.value(),false);
    auto* next = dock->findChild<QPushButton*>("questionNext");
    ASSERT_TRUE(next->isVisible());
    const auto id = original.value();
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,id,d.pairId(id,1),"origin","invalid"}}));
    studio->refreshDraft();
    editor->locateEntity(other.value(),false);
    EXPECT_EQ(lesson->completedSteps(),4);
    ASSERT_TRUE(next->isHidden());
    dock->ask("下一阶段");
    EXPECT_EQ(lesson->course(),LessonCourse::Brightness);
    auto* history = dock->findChild<QTextBrowser*>("questionHistory");
    EXPECT_TRUE(history->toPlainText().contains("light #" + QString::number(id)));
    editor->undo(false);
    editor->locateEntity(other.value(),false);
    ASSERT_TRUE(next->isVisible());
    dock->ask("下一阶段");
    ASSERT_EQ(lesson->course(),LessonCourse::Compile);
    const auto second = other.value();
    ASSERT_TRUE(d.apply(d.revision(),{{PairAction::Set,second,d.pairId(second,2),"_light","0 0 0 0"}}));
    studio->refreshDraft();
    EXPECT_TRUE(history->toPlainText().contains("_light") && history->toPlainText().contains("2/3"));
    dock->ask("回去修正");
    EXPECT_EQ(lesson->course(),LessonCourse::Brightness);
    dock->ask("教我做第一张地图");
    EXPECT_EQ(lesson->totalSteps(),6);
    auto* repair = dock->findChild<QPushButton*>("questionRepair");
    ASSERT_TRUE(repair);
    EXPECT_TRUE(repair->isHidden());
}

TEST_F(FirstMapExercise, StagesWaitForFreshEvidenceAndExplicitNext) {
    auto* next = w.findChild<QPushButton*>("questionNext");
    auto* history = w.findChild<QTextBrowser*>("questionHistory");
    dock->ask("我想先做个房间，然后让按钮控制滑动门，最后完整编译");
    dock->ask("开始任务");
    ASSERT_EQ(lesson->totalSteps(),1);
    EXPECT_TRUE(next->isHidden());
    dock->ask("下一阶段");
    EXPECT_EQ(lesson->course(),LessonCourse::FirstMap);
    hollow();
    check(1,"任务清单已通过");
    EXPECT_TRUE(next->isVisible());
    EXPECT_TRUE(history->toPlainText().contains("1/3"));
    dock->ask("暂停任务");
    EXPECT_TRUE(next->isHidden());
    dock->ask("继续任务");
    editor->undo(false);
    EXPECT_TRUE(next->isHidden());
    dock->ask("下一阶段");
    EXPECT_EQ(lesson->course(),LessonCourse::FirstMap);
    editor->undo(true);
    ASSERT_TRUE(next->isVisible());
    const auto revision = draft().revision();
    next->click();
    EXPECT_EQ(lesson->course(),LessonCourse::Door);
    EXPECT_TRUE(history->toPlainText().contains("2/3"));
    EXPECT_TRUE(next->isHidden());
    dock->ask("查看计划");
    EXPECT_TRUE(history->toPlainText().contains("3/3"));
    dock->ask("下一阶段");
    EXPECT_EQ(lesson->course(),LessonCourse::Door);
    EXPECT_EQ(draft().revision(),revision);
    dock->ask("教我做第一张地图");
    EXPECT_EQ(lesson->totalSteps(),6);
    EXPECT_FALSE(history->toPlainText().contains("2/3"));
}

TEST_F(FirstMapExercise, GoalTracksOnlyRequestedStepsAndRespectsUndoAndFullCourse) {
    const auto bytes = draft().document().originalBytes();
    dock->ask("我想做一间有出生点和灯的房间");
    auto* progress = w.findChild<QProgressBar*>("questionProgress");
    ASSERT_EQ(progress->maximum(),6);
    dock->ask("开始任务");
    ASSERT_EQ(progress->maximum(),3);
    EXPECT_EQ(draft().document().originalBytes(),bytes);
    hollow();
    check(1,"→ 出生点");
    auto& d = draft();
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 108"}}));
    check(2,"→ 出生点");
    auto player = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 24"}});
    ASSERT_TRUE(player);
    check(2,"重叠");
    EXPECT_FALSE(lesson->currentHint().contains("亮度"));
    dock->ask("下一个问题");
    EXPECT_TRUE(lesson->currentHint().contains("重叠"));
    const auto id = player.value();
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,id,d.pairId(id,1),"origin","0 0 53"}}));
    check(3,"任务清单已通过");
    EXPECT_FALSE(lesson->currentHint().contains("编译通过"));
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    QApplication::processEvents();
    if (!path.isEmpty()) EXPECT_TRUE(dock->grab().save(path + "/m14-complete.png"));
    editor->undo(false);
    check(2,"重叠");
    editor->undo(true);
    check(3,"任务清单已通过");
    dock->ask("教我做第一张地图");
    EXPECT_EQ(progress->maximum(),6);
    check(3,"→ 贴图");
    dock->ask("我想让小屋有照明");
    dock->ask("开始任务");
    EXPECT_EQ(progress->maximum(),3);
    check(2,"→ 亮度");
    dock->ask("暂停任务");
    EXPECT_TRUE(lesson->paused());
    dock->ask("继续任务");
    check(2,"→ 亮度");
    dock->ask("结束任务");
    EXPECT_TRUE(progress->isHidden());
}

TEST_F(FirstMapExercise, GoalNeedsOnlyRequestedPaintAndFullBuild) {
    dock->ask("我想建个房间，贴图后完整编译");
    dock->ask("开始任务");
    hollow();
    check(1,"→ 贴图");
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,2,0,"BRICK"));
    check(2,"→ 编译");
    BuildRequest req;
    req.draft = BuildMapRevision::capture(d);
    for (bool full : {false,true}) {
        req.includeVis = full;
        evidence.begin(req);
        evidence.finish("synthetic","succeeded",{});
        editor->refreshBuildAnswers();
        check(full ? 3 : 2, full ? "任务清单已通过" : "局部编译");
    }
    ASSERT_TRUE(d.removeBrush(0,0));
    check(0,"墙体已改变");
}

TEST_F(FirstMapExercise, SmallInwardShellNeedsCorrection) {
    hollow(64);
    check(0, "房间太小");
}

TEST_F(FirstMapExercise, PaintOutsideLessonWallsIdentifiesActualFaceUntilUndo) {
    hollow();
    auto& d = draft();
    // A larger synthetic box surrounds the walls, so a centre pick hits its outer face.
    ASSERT_TRUE(d.addBox({-192,-192,-64}, {192,192,224}, "GRID"));
    check(1, "→ 贴图");
    editor->findChild<QLineEdit*>("activeMaterial")->setText("BRICK");
    w.findChild<QAction*>("facePaintTool")->trigger();
    editor->frame();
    QApplication::processEvents();
    auto* camera = editor->findChild<QWidget*>("cameraView");
    const auto before = d.revision();
    QTest::mouseClick(camera, Qt::RightButton, {}, camera->rect().center());
    ASSERT_EQ(d.revision(), before + 1);
    ASSERT_EQ(lesson->session().events().last().action, guidance::Action::Paint);
    EXPECT_EQ(lesson->session().events().last().result, guidance::Outcome::Applied);
    check(1, "已贴到别处");
    EXPECT_TRUE(lesson->currentHint().contains("固体 6 · 面 " + QString::number(lesson->session().events().last().face[2])));
    EXPECT_TRUE(lesson->currentHint().contains("固体 0–5"));
    auto* top = editor->findChild<QWidget*>("topView");
    const auto hit = lesson->session().events().last().face;
    dock->ask("指给我看");
    EXPECT_EQ(lesson->highlight(top,d.documentId(),d.revision()).surface, hit);
    EXPECT_GT(interiorPixels(top, qRgb(72,217,255)), 30);
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(top->grab().save(path + "/m11-face.png"));
    editor->undo(false);
    EXPECT_FALSE(lesson->currentHint().contains("已贴到别处"));
    EXPECT_EQ(lesson->completedSteps(), 1);
    EXPECT_EQ(lesson->highlight(top,d.documentId(),d.revision()), LessonTarget{});
}

TEST_F(FirstMapExercise, ShowMeMarksOnlyThePlayerAndBlockingBrushWithoutMovingOrEditing) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.addBox({-48,-32,16}, {40,32,96}, "GRID"));
    const auto player = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 53"}});
    ASSERT_TRUE(player);
    check(2, "重叠");
    editor->frame();
    QApplication::processEvents();
    auto* top = editor->findChild<QWidget*>("topView");
    ASSERT_TRUE(top && top->isVisible());
    const auto rev = d.revision();
    const auto bytes = d.document().originalBytes();
    const auto selection = editor->selectedEntity();
    const auto before = top->grab().toImage();
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    dock->ask("指给我看");
    auto* marker = top->findChild<QWidget*>("lessonHighlight");
    ASSERT_TRUE(marker && marker->testAttribute(Qt::WA_TransparentForMouseEvents));
    const auto current = lesson->highlight(top,d.documentId(),rev);
    EXPECT_EQ(current.entity, player.value());
    EXPECT_EQ(current.surface, (FaceKey{0,6,-1}));
    EXPECT_EQ(lesson->highlight(top,QUuid::createUuid(),rev), LessonTarget{});
    EXPECT_EQ(lesson->highlight(top,d.documentId(),rev+1), LessonTarget{});
    EXPECT_EQ(lesson->highlight(editor->findChild<QWidget*>("cameraView"),d.documentId(),rev), LessonTarget{});
    EXPECT_GT(interiorPixels(top, qRgb(72,217,255)), 30);
    EXPECT_GT(interiorPixels(top, qRgb(255,174,82)), 30);
    EXPECT_TRUE(dock->findChild<QTextBrowser*>("questionHistory")->toPlainText().contains("橙色"));
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(w.grab().save(path + "/m11-blocker.png"));
    dock->ask("收起标记");
    EXPECT_FALSE(top->findChild<QWidget*>("lessonHighlight"));
    EXPECT_EQ(top->grab().toImage(), before);
    EXPECT_EQ(editor->selectedEntity(), selection);
    EXPECT_EQ(d.document().originalBytes(), bytes);
    EXPECT_EQ(d.revision(), rev);
    EXPECT_EQ(lesson->completedSteps(), 2);
    w.findChild<QPushButton*>("questionStuck")->click();
    EXPECT_EQ(lesson->highlightedEntity(top), player.value());
    dock->ask("暂停跟练");
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    dock->ask("继续跟练");
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
}

TEST_F(FirstMapExercise, OutsideLampTracksCorrectionUndoAndRemoval) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 53"}}));
    const auto lamp = d.createPoint(d.revision(), {{"classname","light"},{"origin","4096 0 110"},
                                                    {"_light","255 220 180 125"}});
    ASSERT_TRUE(lamp);
    check(3, "边界");
    auto* top = editor->findChild<QWidget*>("topView");
    dock->ask("指给我看");
    EXPECT_EQ(lesson->highlightedEntity(top), lamp.value());
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(top->grab().save(path + "/m11-lamp.png"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,lamp.value(),d.pairId(lamp.value(),1),"origin","32 16 110"}}));
    check(5, "→ 编译");
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
    editor->undo(false);
    EXPECT_EQ(lesson->highlightedEntity(top), lamp.value());
    ASSERT_TRUE(d.removePoint(lamp.value()));
    check(3, "→ 放灯");
    EXPECT_EQ(lesson->highlightedEntity(top), -1);
}

TEST_F(FirstMapExercise, PinpointsBlockingBrushAndOutsideLampAndClearsResolvedIssues) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    ASSERT_TRUE(d.addBox({-24,-24,16}, {24,24,80}, "GRID"));
    const auto player = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 53"}});
    ASSERT_TRUE(player);
    const auto bytes = d.document().originalBytes();
    check(2, "站立空间与实体 #0 的固体 6 重叠");
    EXPECT_TRUE(lesson->currentHint().contains("info_player_start #" + QString::number(player.value())));
    EXPECT_TRUE(lesson->currentHint().contains("origin = 0 0 53"));
    EXPECT_FALSE(lesson->currentHint().contains("设为 0 0 53"));
    dock->ask("哪里错了？");
    auto* history = dock->findChild<QTextBrowser*>("questionHistory");
    ASSERT_TRUE(history);
    EXPECT_TRUE(history->toPlainText().contains("站立空间与实体 #0"));
    EXPECT_EQ(d.document().originalBytes(), bytes);
    const auto path = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!path.isEmpty()) EXPECT_TRUE(dock->grab().save(path + "/m10-blocked.png"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,player.value(),d.pairId(player.value(),1),"origin","64 0 53"}}));
    check(3, "→ 放灯");
    EXPECT_FALSE(lesson->currentHint().contains("重叠"));
    auto lamp = d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 144"}});
    ASSERT_TRUE(lamp);
    check(3, "边界");
    EXPECT_TRUE(lesson->currentHint().contains("light #" + QString::number(lamp.value())));
    EXPECT_TRUE(lesson->currentHint().contains("origin = 0 0 144"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,lamp.value(),d.pairId(lamp.value(),1),"origin","0 0 110"}}));
    check(4, "→ 亮度");
    EXPECT_FALSE(lesson->currentHint().contains("边界"));
    editor->undo(false);
    check(3, "边界");
}

TEST_F(FirstMapExercise, OutwardShellAndOutOfOrderSteps) {
    hollow(96,1);
    ASSERT_TRUE(draft().createPoint(draft().revision(), {{"classname","info_player_start"},{"origin","0 0 37"}}));
    ASSERT_TRUE(draft().createPoint(draft().revision(), {{"classname","light"},{"origin","0 0 88"},
                                                        {"_light","255 255 255 160"}}));
    check(4, "→ 贴图");
    ASSERT_TRUE(draft().paintFace(0,0,0,"BRICK"));
    check(5, "→ 编译");
}

TEST_F(FirstMapExercise, CorrectsPlacementChecksSameLampAndRejectsStaleBuild) {
    hollow();
    auto& d = draft();
    ASSERT_TRUE(d.paintFace(0,0,0,"BRICK"));
    auto spawn = d.createPoint(d.revision(), {{"classname","info_player_start"},{"origin","0 0 24"}});
    ASSERT_TRUE(spawn);
    check(2, "站立空间");
    const int id = spawn.value();
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,id,d.pairId(id,1),"origin","0 0 53"}}));
    check(3, "→ 放灯");
    ASSERT_TRUE(d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 150"},
                                             {"_light","255 255 255 160"}}));
    check(3, "把灯移到房间内");
    auto lamp = d.createPoint(d.revision(), {{"classname","light"},{"origin","0 0 100"},
                                             {"_light","255 255 255 0"}});
    ASSERT_TRUE(lamp);
    check(4, "→ 亮度");
    const int light = lamp.value();
    EXPECT_TRUE(lesson->currentHint().contains("#" + QString::number(light)));
    EXPECT_TRUE(lesson->currentHint().contains("_light = 255 255 255 0"));
    EXPECT_TRUE(lesson->currentHint().contains("亮度为零"));
    ASSERT_TRUE(d.apply(d.revision(), {{PairAction::Set,light,d.pairId(light,2),"_light","255 240 200 150"}}));
    check(5, "F9");
    BuildRequest req;
    req.draft = BuildMapRevision::capture(d);
    evidence.begin(req);
    editor->refreshBuildAnswers();
    EXPECT_TRUE(lesson->currentHint().contains("正在编译"));
    evidence.finish("synthetic","succeeded",{});
    editor->refreshBuildAnswers();
    check(6, "六步练习已完成");
    ASSERT_TRUE(d.removePoint(spawn.value()));
    check(4, "→ 出生点");
    editor->undo(false);
    check(5, "旧编译记录");
}
} // namespace
} // namespace gams
