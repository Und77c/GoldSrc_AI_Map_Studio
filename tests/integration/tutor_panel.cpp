#include "tests/fixtures/brush_operations.h"
#include <QTabBar>
#include <QDockWidget>
#include "apps/desktop/tutor_panel.h"
#include "apps/desktop/map_editor.h"
#include "apps/desktop/map_workspace.h"
#include "apps/desktop/ui_language.h"
#include "apps/desktop/window.h"
#include <QAction>
#include <QScopeGuard>
#include <QTextBrowser>
#include <QTest>
#include <gtest/gtest.h>

namespace gams {
namespace {
class TutorPanelTest : public ::testing::Test {
  protected:
    MapDraft draft{MapDocument::parse("{\n\"classname\" \"worldspawn\"\n}\n").value()};
    int button{}, door{};
    void SetUp() override {
        ASSERT_TRUE(draft.addBox({0, 0, 0}, {16, 8, 64}, "DOOR"));
        auto a = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
        ASSERT_TRUE(a);
        door = a.value().first;
        ASSERT_TRUE(draft.addBox({32, 0, 0}, {48, 16, 16}, "BUTTON"));
        auto b = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
        ASSERT_TRUE(b);
        button = b.value().first;
    }
};
TEST_F(TutorPanelTest, RechecksDirectConnectionAfterUndoAndRedo) {
    const auto before = checkDoorLinks(draft);
    ASSERT_EQ(before.rows.size(), 2);
    for (const auto& f : before.rows) EXPECT_EQ(f.level, CheckLevel::Review);
    DoorConnection link{button, door};
    ASSERT_TRUE(link.apply(draft, draft.revision()));
    const auto after = checkDoorLinks(draft);
    ASSERT_EQ(after.rows.size(), 2);
    for (const auto& f : after.rows) {
        EXPECT_EQ(f.level, CheckLevel::Matched);
        EXPECT_EQ(f.related, QList<int>{f.entity == button ? door : button});
    }
    ASSERT_TRUE(draft.undo());
    EXPECT_EQ(checkDoorLinks(draft).rows.first().level, CheckLevel::Review);
    ASSERT_TRUE(draft.redo());
    EXPECT_EQ(checkDoorLinks(draft).rows.first().level, CheckLevel::Matched);
}

TEST_F(TutorPanelTest, DuplicateNamesLinkOnlyToActualCandidatesAndDoNotPass) {
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, button, 0, "target", "Gate"},
                                              {PairAction::Append, door, 0, "targetname", "gate"}}));
    auto inspectButton = [&]() -> TutorFinding {
        for (const auto& item : checkDoorLinks(draft).rows)
            if (item.entity == button) return item;
        return {};
    };
    EXPECT_EQ(inspectButton().level, CheckLevel::Review);
    EXPECT_EQ(inspectButton().related, QList<int>{door});
    EXPECT_TRUE(inspectButton().evidence.contains("Gate") && inspectButton().evidence.contains("gate"));
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set, button, draft.pairId(button, 1), "target", "gate"}}));
    auto other = draft.createPoint(draft.revision(), {{"classname","info_target"}, {"origin","64 0 16"}, {"targetname","gate"}});
    ASSERT_TRUE(other);
    auto f = inspectButton();
    EXPECT_EQ(f.level, CheckLevel::Review);
    EXPECT_TRUE(f.title.contains("同名"));
    EXPECT_EQ(f.related, (QList<int>{door, other.value()}));
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, button, 0, "target", "gate"}}));
    for (const auto& item : checkDoorLinks(draft).rows) EXPECT_NE(item.level, CheckLevel::Matched);
    ASSERT_TRUE(draft.undo());
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Set, button, draft.pairId(button, 1), "target", "!dynamic"}}));
    EXPECT_EQ(inspectButton().level, CheckLevel::Unknown);
}
TEST_F(TutorPanelTest, InspectorLimitsSelectionAndKeepsOutsideIdentitiesHidden) {
    DoorConnection link{button, door};
    ASSERT_TRUE(link.apply(draft, draft.revision()));
    const auto selected = checkTutorSelection(draft, {button}, {});
    ASSERT_EQ(selected.rows.size(), 1);
    EXPECT_EQ(selected.rows.first().level, CheckLevel::Unknown);
    EXPECT_TRUE(selected.rows.first().related.isEmpty());
    const auto both = checkTutorSelection(draft, {button, door}, {});
    ASSERT_EQ(both.rows.size(), 2);
    EXPECT_EQ(both.rows.first().level, CheckLevel::Matched);
    EXPECT_EQ(both.rows.first().related.size(), 1);
    EXPECT_FALSE(checkTutorSelection(draft, {}, {}).notice.isEmpty());
    EXPECT_FALSE(checkTutorSelection(draft, QList<int>(17, button), {}).notice.isEmpty());
}
TEST(TutorPanelChecks, AssetEvidenceDistinguishesMissingStaleHistoricalAndAbsent) {
    auto source = MapDocument::parse(R"({
"classname" "env_sprite"
"model" "sprites/demo.spr"
"origin" "bad"
})");
    ASSERT_TRUE(source);
    MapDraft draft(source.value());
    inspector::Inputs inputs;
    auto asset = [&]() -> TutorFinding {
        const auto report = checkTutorSelection(draft, {draft.entityIdAt(0)}, inputs);
        EXPECT_EQ(report.rows.size(), 2);
        if (!report.rows.isEmpty()) EXPECT_EQ(report.rows.first().level, CheckLevel::Review);
        for (const auto& row : report.rows)
            if (row.key == "model") return row;
        return {};
    };
    EXPECT_EQ(asset().level, CheckLevel::Unknown);
    EXPECT_TRUE(asset().evidence.contains("Unavailable"));
    inputs.assets.emplace();
    inputs.assets->references.append({"MAP","Sprite","sprites/demo.spr","Missing"});
    EXPECT_TRUE(asset().evidence.contains("Stale"));
    EXPECT_EQ(asset().level, CheckLevel::Unknown);
    inputs.assets->mapHash = draft.document().sha256();
    inputs.assets->buildId = "prior";
    EXPECT_TRUE(asset().evidence.contains("Historical"));
    inputs.assets->buildId.clear();
    EXPECT_EQ(asset().level, CheckLevel::Review);
    EXPECT_TRUE(asset().title.contains("没有找到"));
    inputs.assets->references[0].status = "Resolved";
    EXPECT_EQ(asset().level, CheckLevel::Matched);
    EXPECT_EQ(draft.document().originalBytes(), source.value().originalBytes());
}

TEST_F(TutorPanelTest, StaleClickWalkingAndMapChangeRejectNavigation) {
    EntityStudio studio;
    QWidget owner;
    TutorContext state{&draft, {button}, false};
    int located = -1;
    TutorPanel panel(&owner, studio, [&] { return state; }, [&](int id) { located = id; });
    owner.resize(380, 640);
    panel.resize(360, 620);
    owner.show();
    panel.show();
    auto* scan = panel.findChild<QPushButton*>("tutorDoors");
    auto* go = panel.findChild<QPushButton*>("tutorLocate");
    auto* rows = panel.findChild<QListWidget*>("tutorResults");
    ASSERT_TRUE(scan && go && rows && scan->isEnabled());
    scan->click();
    ASSERT_EQ(rows->count(), 2);
    DoorConnection link{button, door};
    ASSERT_TRUE(link.apply(draft, draft.revision()));
    go->click();
    EXPECT_EQ(located, -1);
    EXPECT_EQ(rows->count(), 0);
    scan->click();
    ASSERT_TRUE(go->isEnabled());
    state.walking = true;
    go->click();
    EXPECT_EQ(located, -1);
    EXPECT_FALSE(scan->isEnabled());
    state.walking = false;
    panel.sync();
    scan->click();
    MapDraft other(draft.document());
    state.draft = &other;
    go->click();
    EXPECT_EQ(located, -1);
    EXPECT_EQ(rows->count(), 0);
}
TEST(TutorPanelChecks, EditorLocatesBothEndsWithoutWritingAndRechecksAfterUndo) {
    Window window;
    window.resize(1360, 830);
    window.show();
    QApplication::processEvents();
    auto* editor = static_cast<MapEditor*>(window.centralWidget());
    auto* studio = static_cast<EntityStudio*>(window.findChild<QWidget*>("mapStudio"));
    ASSERT_TRUE(editor && studio && studio->activeDraft());
    auto& draft = *studio->activeDraft();
    ASSERT_TRUE(draft.addBox({0,0,0}, {16,8,64}, "DOOR"));
    auto a = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(a);
    ASSERT_TRUE(draft.addBox({32,0,0}, {48,16,16}, "BUTTON"));
    auto b = gams::fixtures::bindBrush(draft, 0, 0, "func_button");
    ASSERT_TRUE(b);
    const int door = a.value().first, button = b.value().first;
    DoorConnection link{button, door};
    ASSERT_TRUE(link.apply(draft, draft.revision()));
    studio->refreshDraft();
    const auto before = draft.document().originalBytes();
    const auto revision = draft.revision();
    auto* open = window.findChild<QAction*>("openTutorPanel");
    ASSERT_TRUE(open);
    open->trigger();
    QApplication::processEvents();
    auto* dock = window.findChild<QWidget*>("tutorPanel");
    auto* rows = window.findChild<QListWidget*>("tutorResults");
    auto* detail = window.findChild<QTextBrowser*>("tutorDetail");
    auto* scan = window.findChild<QPushButton*>("tutorDoors");
    ASSERT_TRUE(dock && dock->isVisible() && rows && detail && scan);
    scan->click();
    ASSERT_EQ(rows->count(), 2);
    EXPECT_TRUE(detail->toPlainText().contains("F5"));
    window.findChild<QPushButton*>("tutorLocate")->click();
    EXPECT_EQ(editor->selectedEntity(), door);
    window.findChild<QPushButton*>("tutorLocateRelated")->click();
    EXPECT_EQ(editor->selectedEntity(), button);
    EXPECT_EQ(draft.revision(), revision);
    EXPECT_EQ(draft.document().originalBytes(), before);
    ASSERT_EQ(rows->currentRow(), 0);
    EXPECT_TRUE(detail->toPlainText().contains("func_door"));
    rows->setCurrentRow(1);
    EXPECT_TRUE(detail->toPlainText().contains("func_button"));
    const auto output = qEnvironmentVariable("GAMS_GUIDE_CAPTURE");
    if (!output.isEmpty()) {
        QApplication::processEvents();
        ASSERT_TRUE(dock->grab().save(output + "/tutor.png"));
    }
    ASSERT_TRUE(draft.undo());
    studio->refreshDraft();
    EXPECT_EQ(rows->count(), 0);
    scan->click();
    EXPECT_TRUE(detail->toPlainText().contains("草稿未填写"));
    if (!output.isEmpty()) {
        QApplication::processEvents();
        ASSERT_TRUE(dock->grab().save(output + "/tutor-unlinked.png"));
    }
    ASSERT_TRUE(draft.redo());
    studio->refreshDraft();
    scan->click();
    EXPECT_TRUE(detail->toPlainText().contains("F5"));
    window.findChild<QPushButton*>("tutorAsk")->click();
    auto* questions = window.findChild<QDockWidget*>("assistantQuestions");
    ASSERT_TRUE(questions && questions->isVisible());
    EXPECT_FALSE(dock->isVisible());
    EXPECT_TRUE(questions->isAncestorOf(dock));
    window.findChild<QTabBar*>("mapSections")->setCurrentIndex(1);
    window.findChild<QPushButton*>("mapIssues")->click();
    EXPECT_TRUE(dock->isVisible());
    EXPECT_TRUE(questions->isVisible());
    editor->locateEntity(button, true);
    window.findChild<QPushButton*>("tutorAsk")->click();
    window.findChild<QTabBar*>("mapSections")->setCurrentIndex(0);
    auto* selected = window.findChild<QPushButton*>("mapInspect");
    ASSERT_TRUE(selected && !selected->isHidden());
    selected->click();
    ASSERT_TRUE(dock->isVisible());
    EXPECT_GT(rows->count(), 0);
    auto* details = window.findChild<QPushButton*>("tutorDetails");
    ASSERT_TRUE(details && details->isEnabled());
    bool opened = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        opened = dialog->findChild<QTableWidget*>("inspectorFindings") != nullptr;
        dialog->reject();
    });
    details->click();
    EXPECT_TRUE(opened);
    EXPECT_EQ(draft.document().originalBytes(), before);
}

TEST_F(TutorPanelTest, SimilarNamesAreSuggestionsOnlyAndAmbiguityDoesNotPickAWinner) {
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, button, 0, "target", " GATE "},
                                              {PairAction::Append, door, 0, "targetname", "gate"}}));
    auto f = checkDoorLinks(draft).rows.last();
    EXPECT_EQ(f.entity, button);
    EXPECT_EQ(f.level, CheckLevel::Review);
    EXPECT_EQ(f.related, QList<int>{door});
    ASSERT_TRUE(draft.addBox({72,0,0}, {88,16,32}, "DOOR"));
    auto another = gams::fixtures::bindBrush(draft, 0, 0, "func_door");
    ASSERT_TRUE(another);
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, another.value().first, 0, "targetname", "Gate"}}));
    auto report = checkDoorLinks(draft);
    ASSERT_EQ(report.rows.size(), 3);
    for (const auto& row : report.rows) {
        EXPECT_NE(row.level, CheckLevel::Matched);
        EXPECT_TRUE(row.related.isEmpty());
    }
}
TEST_F(TutorPanelTest, LocalizedPanelEscapesMapTextAndClosesWithDocument) {
    ASSERT_TRUE(draft.apply(draft.revision(), {{PairAction::Append, button, 0, "target", "<b>private</b>"}}));
    EntityStudio studio;
    QWidget owner;
    TutorPanel panel(&owner, studio, [&] { return TutorContext{&draft, {button}, false}; }, [](int) {});
    const auto language = uiLanguage();
    const auto restore = qScopeGuard([&] { switchUiLanguage(language, panel); });
    owner.resize(520,720);
    panel.resize(500,700);
    owner.show();
    panel.show();
    auto* scan = panel.findChild<QPushButton*>("tutorDoors");
    auto* detail = panel.findChild<QTextBrowser*>("tutorDetail");
    auto* rows = panel.findChild<QListWidget*>("tutorResults");
    for (const auto* code : {"en", "ru", "ja", "ko", "zh-CN"}) {
        SCOPED_TRACE(code);
        switchUiLanguage(code, panel);
        panel.sync();
        scan->click();
        ASSERT_EQ(rows->count(), 2);
        rows->setCurrentRow(1);
        EXPECT_EQ(scan->text(), uiText("检查按钮与门"));
        EXPECT_TRUE(detail->toPlainText().contains("<b>private</b>"));
        EXPECT_TRUE(detail->toPlainText().contains(uiText("核对 target 和 targetname，包括大小写和空格。")));
    }
    panel.close();
    EXPECT_EQ(rows->count(), 0);
    EXPECT_TRUE(detail->toPlainText().isEmpty());
}
TEST(TutorPanelChecks, FloatingPanelDoesNotCrossDocuments) {
    MapWorkspace workspace;
    workspace.show();
    auto* first = workspace.activeDocument();
    ASSERT_TRUE(first);
    first->findChild<QAction*>("openTutorPanel")->trigger();
    auto* dock = first->findChild<QDockWidget*>("assistantQuestions");
    ASSERT_TRUE(dock);
    dock->setFloating(true);
    QApplication::processEvents();
    ASSERT_TRUE(dock->isVisible());
    auto other = workspace.open([](Window&) { return Result<bool>(true); });
    ASSERT_TRUE(other);
    QApplication::processEvents();
    EXPECT_FALSE(dock->isVisible());
    EXPECT_FALSE(workspace.activeDocument()->findChild<QWidget*>("tutorPanel"));
}
} // namespace
} // namespace gams
