#include "assistant_questions.h"
#include "mountain_join.h"
#include "tutorial_lessons.h"
#include "ui_language.h"
#ifdef GAMS_GEMINI_ASSISTANT
#include "gemini_settings.h"
#endif
#include "core/map_core/brush_mesh.h"
#include "core/map_core/draft.h"
#include "services/compiler/map_diagnostics.h"
#include <algorithm>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QTabBar>
#include <QVBoxLayout>

namespace gams {
namespace {
enum Section { Selection, Map, Learn };
}

TutorialAnswer inspectBrushes(const QuestionContext& state) {
    TutorialAnswer result;
    if (state.walking || !state.draft || state.brushes.isEmpty()) {
        result.guidance = state.walking ? uiText("退出漫游后继续跟练。") : uiText("请重新选择固体。");
        return result;
    }
    const auto& entities = state.draft->document().entities();
    int checked = 0, count = 0, budget = 16384;
    QStringList examples;
    if (state.brushes.size() > 2048) {
        result.guidance = uiText("请缩小选区，每次最多检查 2048 个固体。");
        return result;
    }
    auto keys = state.brushes.values();
    std::sort(keys.begin(), keys.end());
    for (const auto& [owner, index] : keys) {
        const int row = state.draft->rowOfEntity(owner);
        if (row < 0 || row >= entities.size() || index < 0 || index >= entities[row].brushes.size()) continue;
        const auto& brush = entities[row].brushes[index];
        if (budget <= 0) break;
        if (brush.faces.size() > 128 || brush.faces.size() > budget) continue;
        budget -= int(brush.faces.size());
        ++checked;
        for (const auto& issue : checkBrushInput(brush, row, index)) {
            ++count;
            if (examples.size() < 3) {
                const auto evidence = QString("#%1 / %2  ").arg(owner).arg(index) + issue.description;
                auto advice = issue.suggestion;
                if (issue.rule_id == "map.open_brush" || issue.rule_id == "map.invalid_brush")
                    advice += "\n" + uiText("凹形要拆成几块封闭的凸固体。");
                result.fixes.append({count, owner, FixHint::Brush, evidence, advice, issue.rule_id, index,
                                     parseProblemLocation(issue.location).sides});
                examples << QString("[%1] ").arg(count) + evidence + "\n" + issue.suggestion;
            }
        }
    }
    result.facts = uiText("已检查 %1 / %2 块固体，发现 %3 项问题。").arg(checked).arg(keys.size()).arg(count);
    result.guidance = examples.join("\n\n");
    return result;
}

QString AssistantQuestions::brushSummary(const QuestionContext& state) const {
    if (!state.draft || state.brushes.isEmpty()) return {};
    if (state.brushes.size() != 1) return uiText("%1 块固体").arg(state.brushes.size());
    const auto [owner, index] = *state.brushes.cbegin();
    const auto& map = state.draft->document();
    const int row = state.draft->rowOfEntity(owner);
    if (row < 0 || row >= map.entities().size() || index < 0 ||
        index >= map.entities()[row].brushes.size()) return uiText("请重新选择固体。");
    const auto& brush = map.entities()[row].brushes[index];
    QStringList lines{uiText("固体") + " #" + QString::number(index)};
    QVector3D low, high;
    QList<BrushPolygon> faces;
    if (brush.faces.size() <= 64 && meshBrushPlanes(brush, faces, low, high)) {
        const auto span = high - low;
        lines << uiText("尺寸") + QString("   %1 × %2 × %3").arg(span.x()).arg(span.y()).arg(span.z());
    }
    QStringList textures;
    for (const auto& face : brush.faces) {
        const auto name = QString::fromLatin1(map.view(face.texture).left(64));
        if (!name.isEmpty() && !textures.contains(name)) textures << name;
        if (textures.size() == 4) { textures.last() = "…"; break; }
    }
    if (!textures.isEmpty()) lines << uiText("纹理") + "   " + textures.join(" · ");
    return lines.join('\n');
}

void AssistantQuestions::setupMapOptions(QVBoxLayout* layout, QMenu* guides, QMenu* courses) {
    assistantTabs = new QTabBar;
    assistantTabs->setObjectName("assistantTabs");
    assistantTabs->addTab(uiText("地图助手"));
    assistantTabs->addTab(uiText("AI 助手"));
    layout->insertWidget(0, assistantTabs);
    connect(assistantTabs, &QTabBar::currentChanged, this, [this] { updateAssistantMode(); });

    apiNotice = new QLabel;
    apiNotice->setWordWrap(true);
    apiNotice->setObjectName("apiNotice");
    layout->addWidget(apiNotice);
    mapOptions = new QWidget;
    mapOptions->setObjectName("mapOptions");
    auto* grid = new QGridLayout(mapOptions);
    grid->setContentsMargins(0,0,0,0);
    grid->setColumnStretch(0,1);
    grid->setColumnStretch(1,1);
    categories = new QTabBar;
    categories->setObjectName("mapSections");
    categories->setElideMode(Qt::ElideRight);
    categories->setUsesScrollButtons(false);
    categories->setStyleSheet("QTabBar::tab { padding: 6px 4px; border-bottom: 2px solid transparent; }"
                              "QTabBar::tab:selected { border-color: palette(highlight); font-weight: bold; }"
                              "QTabBar::tab:hover { background: palette(alternate-base); }");
    for (const char* name : {"当前选择","地图检查","学习中心"}) {
        const int i = categories->addTab(uiText(name));
        categories->setTabToolTip(i, uiText(name));
    }
    grid->addWidget(categories, 0, 0, 1, 2);
    connect(categories, &QTabBar::currentChanged, this, [this] { refreshMapOptions(); });
    layout->addWidget(mapOptions);
    const auto option = [&](const char* id, const char* title, int slot, int width = 1) {
        auto* button = new QPushButton(uiText(title));
        button->setObjectName(id);
        button->setMinimumHeight(29);
        button->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        button->setToolTip(button->text());
        grid->addWidget(button, 1 + slot/2, slot%2, 1, width);
        return button;
    };
    const auto run = [this](QPushButton* button, auto read, const char* guide = "", bool checkSelection = false) {
        connect(button, &QPushButton::clicked, this, [this, button, read, guide, checkSelection] {
            sync();
            if (button->isHidden()) return;
            optionsToggle->setChecked(false);
            if (checkSelection && openSelectionCheck) return openSelectionCheck();
            fix.reset();
            discussed = displayed = {};
            clear();
            const auto state = capture();
            auto result = read(state);
            remember(state, result);
            // Only bundled notes may be offered in the optional request preview.
            if (result.references.isEmpty() && *guide)
                result.references = mappingGuide(QString::fromLatin1(guide)).references;
            turns.append({button->text(), std::move(result), {}});
            render();
        });
    };
    run(option("mapInspect","检查所选",0), reviewSelectedEntities, "entities", true);
    run(option("mapTrace","分析触发链",1), [](const QuestionContext& c) {
        return triggerChain(c, Topic::Chain);
    }, "entities");
    run(option("mapFaults","排查故障",2), [](const QuestionContext& c) {
        return diagnoseFaults(c, false);
    }, "entities");
    option("mapEntityGuide","实体百科…",3);
    auto* related = option("mapRelated","制图专题",4,2);
    run(related, [related](const QuestionContext&) {
        return mappingGuide(related->property("article").toString());
    });
    run(option("mapBrushCheck","检查固体",0), inspectBrushes, "convex");
    run(option("mapTextureHelp","贴图",1), [](const QuestionContext&) { return mappingGuide("wad"); });
    run(option("mapConvex","固体教程",2), [](const QuestionContext&) { return mappingGuide("convex"); });
    run(option("mapOverview","检查整张地图",0), mapOverview, "playtest");
    run(option("mapDiagnosis","排查故障",1), [](const QuestionContext& c) {
        return diagnoseFaults(c, true);
    }, "errors");
    run(option("mapLastBuild","上次编译",2), reviewLastBuild, "compile");
    option("mapIssues","检查问题",3);
    option("mapGuides","制图专题",0)->setMenu(guides);
    option("mapCourses","选课",1)->setMenu(courses);
    option("mapBasics","基础操作",2)->setMenu(findChild<QAction*>("questionBasics")->menu());
    option("mapLesson", "互动跟练…", 4);
    option("mapBeginner", "新手引导", 5)->setEnabled(false);
    auto* library = option("mapSourceLessons", "THE303 与 TWHL 教程", 6, 2);
    connect(library, &QPushButton::clicked, this, [this] { showTutorialLessons(this); });
    auto* guide = option("mapOperations", "功能说明与演示", 10);
    connect(guide, &QPushButton::clicked, this, &AssistantQuestions::showOperationGuide);
    option("mapExamples", "案例跟练", 11)->setEnabled(false);
    selectionButton = option("mapSelectionAction", "", 8, 2);
    selectionButton->setMinimumHeight(34);
    selectionButton->setStyleSheet("QPushButton { border: 1px solid palette(highlight); border-radius: 3px; }"
                                  "QPushButton:hover { background: palette(highlight); color: palette(highlighted-text); }");
    connect(selectionButton, &QPushButton::clicked, this, [this] {
        const auto action = selectionAction;
        const auto pair = linkPair;
        const auto id = document;
        const auto version = revision;
        const auto keys = selectedBrushes;
        const auto owner = selected;
        sync();
        if (!selectionButton->isVisible() || action != selectionAction || pair != linkPair ||
            id != document || version != revision || keys != selectedBrushes || owner != selected) return;
        if (action == SelectionAction::Mountains)
            ask("将一个横向山体跟纵向山体连接起来");
        else if (runSelectionAction)
            runSelectionAction(action);
    });
    mapRecheck = option("mapRecheck", "复查刚才的问题", 6, 2);
    connect(mapRecheck, &QPushButton::clicked, this, [this] {
        sync();
        if (mapRecheck->isVisible()) findChild<QAction*>("questionRecheck")->trigger();
    });
    handoff = new QPushButton(uiText("让 AI 进一步分析"));
    handoff->setObjectName("mapToAi");
    connect(handoff, &QPushButton::clicked, this, [this] {
        sync();
        if (apiState == ApiState::Enabled && !turns.isEmpty()) assistantTabs->setCurrentIndex(1);
    });
    layout->addWidget(handoff);
}

void AssistantQuestions::updateSelectionAction(const QuestionContext& state) {
    selectionReady = state.selectionScene != nullptr;
    linkPair = state.linkPair;
    selectionAction = SelectionAction::None;
    if (!selectionReady || !state.draft || state.walking) return;
    QString label;
    if (worldBrush && language == "zh-CN" && openMountainDemo &&
        isMountainPair(*state.draft, *state.selectionScene, selectedBrushes)) {
        selectionAction = SelectionAction::Mountains;
        label = "连接这两座山（练习副本）";
    } else if (!runSelectionAction) {
        return;
    } else if (linkPair.first >= 0) {
        selectionAction = SelectionAction::Link;
        label = uiText("连接实体") + QString("  #%1 → #%2").arg(linkPair.first).arg(linkPair.second);
    } else if (worldBrush && selectedBrushes.size() == 2) {
        selectionAction = SelectionAction::Bend;
        label = uiText("弯道连接");
    } else if (worldBrush) {
        selectionAction = SelectionAction::Extend;
        label = uiText("沿笔画续建");
    } else if (!multiple && selected >= 0 && state.draft->firstValue(selected,"classname") != "worldspawn") {
        selectionAction = SelectionAction::Properties;
        label = uiText("实体属性…");
    }
    selectionButton->setText(label);
    selectionButton->setToolTip(label);
}

void AssistantQuestions::refreshMapOptions() {
    const bool hasSelection = selected >= 0 || multiple || !selectedBrushes.isEmpty();
    categories->setTabEnabled(Selection, hasSelection);
    const int section = categories->currentIndex();
    const bool brush = worldBrush;
    const bool entity = section == Selection && !brush && !multiple && hasSelection;
    // Showing each button can activate the grid and its parent layouts.
    // Only lay out the completed set, preserving an already disabled layout.
    auto* grid = mapOptions->layout();
    const bool enabled = grid->isEnabled();
    const auto show = [this,grid](const char* name, bool visible) {
        auto* button = mapOptions->findChild<QPushButton*>(name);
        if (button->isHidden() != visible) return;
        grid->setEnabled(false);
        button->setVisible(visible);
    };
    show("mapSelectionAction", section == Selection && selectionAction != SelectionAction::None);
    show("mapInspect", section == Selection && !brush);
    show("mapTrace", entity);
    show("mapRelated", entity && !mapOptions->findChild<QPushButton*>("mapRelated")->text().isEmpty());
    show("mapFaults", entity);
    show("mapEntityGuide", entity || section == Learn);
    show("mapBrushCheck", section == Selection && brush);
    show("mapTextureHelp", section == Selection && brush);
    show("mapConvex", section == Selection && brush);
    show("mapOverview", section == Map);
    show("mapDiagnosis", section == Map);
    show("mapLastBuild", section == Map);
    show("mapIssues", section == Map || (section == Selection && brush));
    show("mapGuides", section == Learn);
    show("mapCourses", section == Learn);
    show("mapLesson", section == Learn);
    show("mapBeginner", section == Learn && openGuide->isEnabled() && practiceSession.isNull());
    show("mapBasics", section == Learn && language == "zh-CN");
    show("mapSourceLessons", section == Learn && language == "zh-CN");
    show("mapOperations", language == "zh-CN" && !walking);
    show("mapExamples", language == "zh-CN" && !walking && mapOptions->findChild<QPushButton*>("mapExamples")->isEnabled());
    if (enabled && !grid->isEnabled()) {
        grid->setEnabled(true);
        grid->invalidate();
    }
}

bool AssistantQuestions::inChat() const {
    return apiState != ApiState::Disabled && assistantTabs->currentIndex() == 1;
}

void AssistantQuestions::setApiState(ApiState state) {
    if (apiState == state) return;
    apiState = state;
    if (state == ApiState::Disabled) {
        assistantTabs->setCurrentIndex(0);
        entry->clear();
        modelName.clear();
        port = 11434;
        sync(true);
    }
    updateAssistantMode();
}

void AssistantQuestions::updateAssistantMode() {
    const bool chat = inChat();
    if (chat) fix.reset();
    optionsToggle->setChecked(false);
    assistantTabs->setVisible(apiState != ApiState::Disabled);
    inputRow->setVisible(chat);
    apiNotice->setVisible(chat);
    apiNotice->setText(apiState == ApiState::Unavailable ? uiText("连接失败，可重试或切回地图助手。")
                       : model ? uiText("默认离线。仅在确认后发送给本机模型。")
                               : uiText("离线预览。本版本不会连接模型或发送请求。"));
#ifdef GAMS_GEMINI_ASSISTANT
    const bool google = GeminiSession::current().enabled();
    if (google && apiState != ApiState::Unavailable)
        apiNotice->setText(uiText("Google Gemini · 提问先在本机处理。点「AI 补充解释」预览并确认发送。"));
    if (auto* local = findChild<QPushButton*>("configureLocalTutor")) {
        local->setVisible(!google);
        if (!google && apiState == ApiState::Disabled) local->setText(uiText("启用本机模型助手…"));
    }
    more->setToolTip(google ? uiText("仅在确认后发送给 Google。") :
                   model ? uiText("默认离线。仅在确认后发送给本机模型。") :
                           uiText("离线预览。本版本不会连接模型或发送请求。"));
#endif
    findChild<QPushButton*>("questionQuick")->setText(chat ? uiText("快捷提问") : uiText("更多工具"));
    findChild<QPushButton*>("clearQuestions")->setText(chat ? uiText("清空对话") : uiText("清除结果"));
    setFocusProxy(chat ? static_cast<QWidget*>(entry) : optionsToggle);
    render();
    if (chat && isVisible()) entry->setFocus();
}
} // namespace gams
