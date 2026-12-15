#include "apps/desktop/entity_guide.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QListWidget>
#include <QScopeGuard>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
TEST(EntityGuide, DraftValuesRemainSeparateFromDefaultsAndUntrustedText) {
    auto parsed = MapDocument::parse(R"({
"classname" "func_door"
"targetname" "<b>west</b>"
"origin" "1.125 2.75 -3.5"
"speed" "0"
"spawnflags" "6"
"style" "1"
"note" ""
"note" "second"
})");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    auto fgd = FgdCatalog::parse(R"(@SolidClass = func_door : "Sliding door" [
        speed(integer) : "Speed" : 100
        wait(integer) : "Wait" : 7
        spawnflags(flags) = [ 1 : "Start open" : 1 2 : "Silent" : 0 4 : "Toggle" : 0 ]
        style(choices) : "Mode" : 0 = [ 0 : "Normal" 1 : "Fast" ]
    ])");
    ASSERT_TRUE(fgd);
    EntityGuide guide(nullptr);
    guide.present(fgd.value(), &draft, draft.entityIdAt(0), false);
    auto* overview = guide.findChild<QTextBrowser*>("guideOverview");
    auto* page = guide.findChild<QTextBrowser*>("guideFields");
    auto* filter = guide.findChild<QLineEdit*>("guideFieldSearch");
    ASSERT_TRUE(overview && page && filter);
    const QString text = overview->toPlainText();
    EXPECT_TRUE(text.contains("<b>west</b>") && text.contains("没有绑定"));
    EXPECT_TRUE(text.contains("hall_door") && text.contains("Ctrl+K") && text.contains("TWHL"));
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        guide.show();
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/overview.png"));
        guide.findChild<QTabWidget*>()->setCurrentIndex(1);
        QApplication::processEvents();
        ASSERT_TRUE(guide.grab().save(output + "/fields.png"));
    }
    EXPECT_TRUE(page->toPlainText().contains("1.125 2.75 -3.5"));
    EXPECT_TRUE(page->toPlainText().contains("空字符串") && page->toPlainText().contains("second"));
    filter->setText("speed");
    EXPECT_TRUE(page->toPlainText().contains("当前草稿 · 0") && page->toPlainText().contains("默认值：100"));
    filter->setText("wait");
    EXPECT_TRUE(page->toPlainText().contains("草稿未填写") && page->toPlainText().contains("默认值：7"));
    filter->setText("Start open");
    EXPECT_TRUE(page->toPlainText().contains("默认勾选"));
    EXPECT_TRUE(page->toPlainText().contains("当前选项 · Silent / Toggle"));
    filter->setText("Fast");
    EXPECT_TRUE(page->toPlainText().contains("0 = Normal"));
    EXPECT_TRUE(page->toPlainText().contains("当前选项 · Fast"));
    EXPECT_EQ(draft.document().originalBytes(), parsed.value().originalBytes());
}

TEST(EntityGuide, BrowsesOfflineWithoutSelectionAndClearsOldEvidence) {
    auto parsed = MapDocument::parse("{\n\"classname\" \"custom_entity\"\n\"note\" \"private_note\"\n}\n");
    ASSERT_TRUE(parsed);
    MapDraft draft(parsed.value());
    EntityGuide guide(nullptr);
    guide.present({}, &draft, draft.entityIdAt(0), false);
    auto* overview = guide.findChild<QTextBrowser*>("guideOverview");
    auto* fields = guide.findChild<QTextBrowser*>("guideFields");
    auto* search = guide.findChild<QLineEdit*>("guideSearch");
    ASSERT_TRUE(overview && fields && search);
    EXPECT_TRUE(overview->toPlainText().contains("当前 FGD 没有"));
    EXPECT_TRUE(fields->toPlainText().contains("private_note"));
    search->setText("no_such_entity");
    EXPECT_TRUE(overview->toPlainText().contains("没有匹配项"));
    EXPECT_FALSE(fields->toPlainText().contains("private_note"));
    guide.findChild<QPushButton*>("guideFollow")->click();
    EXPECT_TRUE(fields->toPlainText().contains("private_note"));
    guide.present({}, &draft, draft.entityIdAt(0), true);
    EXPECT_TRUE(overview->toPlainText().contains("多个实体"));
    EXPECT_FALSE(fields->toPlainText().contains("private_note"));
    guide.present({}, nullptr, -1, false);
    search->setText("梯子");
    EXPECT_TRUE(overview->toPlainText().contains("func_ladder"));
    search->setText("LIGHT");
    EXPECT_TRUE(overview->toPlainText().contains("点光源"));
    search->setText("no_such_entity");
    EXPECT_FALSE(overview->toPlainText().contains("点光源"));
}

TEST(EntityGuide, AllLessonsAndFgdRefreshAcrossLanguages) {
    EntityGuide guide(nullptr);
    const auto old = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(old, guide); });
    auto* page = guide.findChild<QTextBrowser*>("guideOverview");
    auto* list = guide.findChild<QListWidget*>("guideClasses");
    ASSERT_TRUE(page && list);
    for (const QString code : {"zh-CN", "en", "ja", "ko", "ru"}) {
        switchUiLanguage(code, guide);
        guide.present({}, nullptr, -1, false, true);
        ASSERT_EQ(list->count(), 11);
        for (int i = 0; i < list->count(); ++i) {
            list->setCurrentRow(i);
            const QString text = page->toPlainText();
            EXPECT_TRUE(text.contains("1. ") && text.contains("3. ") && text.contains("http"))
                << code.toStdString() << " " << list->currentItem()->text().toStdString();
        }
    }
    auto fgd = FgdCatalog::parse(R"(@BaseClass = Base [ ]
        @PointClass base(Base) = custom_effect : "Custom spark" [ style(integer) : "Style" : 3 ])");
    ASSERT_TRUE(fgd);
    guide.present(fgd.value(), nullptr, -1, false, true);
    ASSERT_EQ(list->count(), 12);
    guide.findChild<QLineEdit*>("guideSearch")->setText("Custom spark");
    EXPECT_TRUE(page->toPlainText().contains("Shift+E"));
    guide.present({}, nullptr, -1, false, true);
    EXPECT_FALSE(page->toPlainText().contains("Custom spark"));
}

TEST(EntityGuide, SwitchingMapHidesPreviousGuide) {
    MapWorkspace workspace;
    workspace.show();
    auto* first = workspace.activeDocument();
    ASSERT_TRUE(first);
    auto* action = first->findChild<QAction*>("openEntityGuide");
    ASSERT_TRUE(action);
    action->trigger();
    auto* dialog = first->findChild<QDialog*>("entityGuide");
    ASSERT_TRUE(dialog && dialog->isVisible());
    auto other = workspace.open([](Window&) { return Result<bool>(true); });
    ASSERT_TRUE(other);
    EXPECT_NE(first, workspace.activeDocument());
    EXPECT_FALSE(dialog->isVisible());
}

TEST(EntityGuide, EditorMenuFollowsSelectionAndReopensWithoutWriting) {
    Window window;
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    auto light = draft.createPoint(draft.revision(), {{"classname","light"}, {"origin","64 0 64"}});
    ASSERT_TRUE(light);
    auto sound = draft.createPoint(draft.revision(), {{"classname","ambient_generic"}, {"origin","0 0 16"}});
    ASSERT_TRUE(sound);
    studio->refreshDraft();
    const auto before = draft.document().originalBytes();
    const auto rev = draft.revision();
    auto* action = window.findChild<QAction*>("openEntityGuide");
    auto* button = window.findChild<QPushButton*>("selectionEntityGuide");
    ASSERT_TRUE(action && button);
    editor->locateEntity(light.value(), false);
    action->trigger();
    auto* dialog = window.findChild<QDialog*>("entityGuide");
    ASSERT_TRUE(dialog && dialog->isVisible() && !dialog->isModal());
    auto* overview = dialog->findChild<QTextBrowser*>("guideOverview");
    ASSERT_TRUE(overview);
    EXPECT_TRUE(overview->toPlainText().contains("点光源"));
    editor->locateEntity(sound.value(), false);
    EXPECT_TRUE(overview->toPlainText().contains("ambience/fan.wav"));
    const QString output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        QApplication::processEvents();
        ASSERT_TRUE(dialog->grab().save(output + "/sound.png"));
    }
    dialog->close();
    editor->locateEntity(light.value(), false);
    button->click();
    EXPECT_TRUE(dialog->isVisible() && overview->toPlainText().contains("点光源"));
    EXPECT_EQ(draft.document().originalBytes(), before);
    EXPECT_EQ(draft.revision(), rev);
}
} // namespace
} // namespace gams
