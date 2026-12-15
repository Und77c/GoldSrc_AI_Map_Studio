#include "assistant_questions.h"
#include "door_lesson.h"
#include "ui_language.h"
#include "services/compiler/player_clearance.h"
#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>

namespace gams {
namespace {
using guidance::Skill;
using guidance::CoachTarget;
using View = guidance::Coaching::View;
using Placement = FirstMapProgress::Placement;

CoachTarget targetFor(const QuestionContext& state) {
    CoachTarget target{state.difficulty};
    if (target.skill == Skill::None) return {};
    if (target.skill == Skill::Spawn || target.skill == Skill::Lamp || target.skill == Skill::Brightness) {
        const auto* room = state.room;
        if (!room || room->roomId.isNull() || room->document != state.draft->documentId() ||
            room->revision != state.draft->revision()) return {};
        const auto* issue = room->current();
        if (!issue || issue->issue == Placement::Uncertain ||
            FirstMapProgress::placementSkill(issue->step) != target.skill) return {};
        target.room = room->roomId;
        target.entity = issue->id;
        target.detail = {int(issue->issue), issue->blocker, issue->brush};
    } else if (state.practice && !state.practice->events().isEmpty()) {
        const auto& event = state.practice->events().last();
        target.entity = event.subject;
        target.peer = event.peer;
        target.detail = target.skill == Skill::Texture ? event.face :
                        FaceKey{int(event.action),event.solid,-1};
    }
    return target;
}

// Show only the first out-of-range component. The room check uses a player's
// standing center, so convert its limits back to origin coordinates.
QString coordinateTip(const CoachTarget& target, const QuestionContext& state) {
    const auto xyz = state.draft->firstValue(target.entity, "origin").simplified().split(' ');
    if (!state.room || xyz.size() != 3) return {};
    const bool spawn = target.skill == Skill::Spawn;
    const auto offset = spawn ? PlayerSite{}.standingCenter() : QVector3D{};
    for (int i = 0; i < 3; ++i) {
        bool ok{};
        const auto value = xyz.at(i).toFloat(&ok);
        if (!ok || !std::isfinite(value)) return {};
        const auto center = value + offset[i];
        if (center > state.room->low[i] && center < state.room->high[i]) continue;
        const auto axis = QStringLiteral("XYZ").mid(i,1);
        return uiText("%1 #%2 · 先改 origin 的第 %3 个数。房间范围要求 %4 < %5 < %6。")
            .arg(spawn ? uiText("出生点") : uiText("放灯")).arg(target.entity).arg(i+1)
            .arg(double(state.room->low[i])-offset[i],0,'g',10).arg(axis)
            .arg(double(state.room->high[i])-offset[i],0,'g',10);
    }
    return {};
}

QString instruction(const CoachTarget& target, const QuestionContext& state) {
    const auto id = QString::number(target.entity);
    switch (target.skill) {
    case Skill::Block: return uiText("方块没有建成。先检查预览框是否有宽度、高度和厚度。");
    case Skill::Bind: return uiText("绑定未成功。先只选中一个普通固体，再核对实体类。");
    case Skill::Door: return uiText("先选按钮，再按住 Ctrl 选门。连接前检查原目标。");
    case Skill::Texture: return uiText("这个面已经用过该纹理。先换一种纹理，再右键点目标面。");
    case Skill::Brightness:
        return uiText("灯 #%1 · 核对 _light 的四个数。颜色不能全黑，亮度要大于零。").arg(id);
    case Skill::Spawn:
    case Skill::Lamp:
        if (target.detail[0] == Placement::Invalid)
            return uiText("#%1 · 检查 origin 是否重复，坐标应为三个数字。").arg(id);
        if (target.detail[0] == Placement::Blocked)
            return uiText("出生点 #%1 · 调整 origin，避开阻挡固体并留出站立空间。").arg(id);
        if (const auto tip = coordinateTip(target,state); !tip.isEmpty()) return tip;
        return target.skill == Skill::Spawn ? uiText("出生点 #%1 · 先核对 origin，把出生点移到房间内。").arg(id)
                                            : uiText("灯 #%1 · 先核对 origin，把灯移到房间内。").arg(id);
    default: return {};
    }
}
} // namespace

void AssistantQuestions::setupCoach(QVBoxLayout* layout) {
    practiceCoach = new QFrame;
    practiceCoach->setObjectName("practiceCoach");
    practiceCoach->setFrameShape(QFrame::StyledPanel);
    auto* column = new QVBoxLayout(practiceCoach);
    column->setContentsMargins(9, 7, 9, 7);
    column->setSpacing(6);
    coachStep = new QLabel;
    coachStep->setObjectName("coachStep");
    coachStep->setTextFormat(Qt::PlainText);
    coachStep->setWordWrap(true);
    column->addWidget(coachStep);
    auto* row = new QHBoxLayout;
    coachShow = new QPushButton(uiText("指给我看"));
    coachShow->setObjectName("coachShow");
    coachDismiss = new QPushButton(uiText("先自己试"));
    coachDismiss->setObjectName("coachDismiss");
    for (auto* button : {coachShow, coachDismiss}) {
        button->setAutoDefault(false);
        row->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this,button] {
            const auto target = coaching.target();
            const auto version = revision;
            const auto doc = document;
            const auto view = coaching.view();
            sync();
            if (!button->isVisible() || target != coaching.target() || version != revision ||
                doc != document || view != coaching.view()) return;
            if (button == coachShow) {
                ask(uiText("指给我看"));
            } else {
                coaching.dismiss();
                sync();
                practiceCoach->hide();
            }
        });
    }
    column->addLayout(row);
    layout->addWidget(practiceCoach);
    practiceCoach->hide();
}

void AssistantQuestions::updateCoach(const QuestionContext& state, bool changedDocument) {
    if (changedDocument || state.chatProgress < 0 || course != state.course || roomPlan != state.roomPlan) {
        coaching = {};
        coachMuted = false;
    }
    const bool active = state.chatProgress >= 0 && state.draft;
    coachOff->setVisible(active && !coachMuted);
    coachOn->setVisible(active && coachMuted);
    if (!active || coachMuted || state.paused || state.walking || state.repairStage >= 0 ||
        state.awaitingFeedback || mode != GuidanceMode::Automatic) {
        coaching = {};
        practiceCoach->hide();
        return;
    }
    const auto fixed = state.practice ? state.practice->correction() : guidance::Correction{};
    const auto room = state.room ? state.room->roomId : QUuid{};
    const auto target = state.stageReady ? CoachTarget{} : targetFor(state);
    coaching.update(target, fixed, room, state.draft->revision());
    if (coaching.view() == View::Hidden) {
        practiceCoach->hide();
        return;
    }
    const bool success = coaching.view() == View::Confirmed;
    QString message;
    if (success) {
        const auto name = fixed.skill == Skill::Spawn ? uiText("出生点") :
                          fixed.skill == Skill::Lamp ? uiText("放灯") : uiText("亮度");
        message = uiText("%1 #%2 已通过这项检查。").arg(name).arg(fixed.entity);
    } else {
        message = instruction(target, state);
        if (!message.isEmpty()) message.prepend(uiText("陪练提示") + " · ");
    }
    coachStep->setText(message);
    coachShow->setVisible(!success);
    coachDismiss->setText(success ? uiText("收起反馈") : uiText("先自己试"));
    practiceCoach->setVisible(!message.isEmpty());
}
} // namespace gams
