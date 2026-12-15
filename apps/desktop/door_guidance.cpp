#include "door_lesson.h"
#include "ui_language.h"
#include <QComboBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace gams {
namespace {
QString displayValue(const QString& raw) {
    if (raw.isEmpty()) return uiText("空字符串");
    return "「" + raw.left(80) + (raw.size() > 80 ? "…" : "") + "」";
}
QStringList fieldValues(const MapDraft& draft, int id, const QString& name) {
    QStringList values;
    const int row = draft.rowOfEntity(id);
    if (row >= 0)
        for (const auto& pair : draft.document().entities().at(row).pairs)
            if (draft.document().view(pair.key) == name) values << draft.display(pair.value);
    return values;
}
} // namespace

void DoorLesson::setupGuidance(const std::function<void()>& refresh) {
    auto* main = static_cast<QVBoxLayout*>(layout());
    guided = new QPushButton(uiText("指定按钮和门"));
    guided->setObjectName("lessonPinPair");
    guided->setCheckable(true);
    guided->setAutoDefault(false);
    main->addWidget(guided);
    pairBox = new QWidget;
    pairBox->setObjectName("lessonPair");
    auto* grid = new QGridLayout(pairBox);
    grid->setContentsMargins(0, 0, 0, 0);
    auto addChoice = [&](int row, const char* name, const char* jump, const char* label,
                         QComboBox*& choice, QPushButton*& find) {
        choice = new QComboBox;
        choice->setObjectName(name);
        choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        choice->setMinimumContentsLength(14);
        find = new QPushButton(uiText(label));
        find->setObjectName(jump);
        find->setAutoDefault(false);
        grid->addWidget(choice, row, 0);
        grid->addWidget(find, row, 1);
        connect(choice, &QComboBox::currentIndexChanged, this, [this, choice, row, refresh] {
            if (!guided->isChecked() || choice->currentIndex() < 0) return;
            (row == 0 ? button : door) = choice->currentData().toInt();
            refresh();
        });
        connect(find, &QPushButton::clicked, this, [this, row] {
            const int id = row == 0 ? button : door;
            if (guided->isChecked() && !paused() && id >= 0 && locate) locate(listedDocument, listedRevision, id);
        });
    };
    addChoice(0, "lessonButtonChoice", "lessonLocateButton", "定位按钮", buttonChoice, findButton);
    addChoice(1, "lessonDoorChoice", "lessonLocateDoor", "定位门板", doorChoice, findDoor);
    grid->setColumnStretch(0, 1);
    preview = new QLabel;
    preview->setObjectName("lessonPlan");
    preview->setWordWrap(true);
    preview->setTextFormat(Qt::PlainText);
    preview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    grid->addWidget(preview, 2, 0, 1, 2);
    main->addWidget(pairBox);
    pairBox->hide();
    connect(guided, &QPushButton::toggled, this, [this, refresh](bool active) {
        if (!active) pairBox->hide();
        listedDocument = {};
        refresh();
    });
}

void DoorLesson::guideConnection(const MapDraft& draft, int subject, int counterpart) {
    if (document != draft.documentId()) {
        reset();
        document = draft.documentId();
    }
    const QSignalBlocker changeCourse(courses), changeMode(guided);
    selectCourse(LessonCourse::Door);
    pause->setChecked(false);
    help->setChecked(false);
    button = door = -1;
    for (int id : {subject, counterpart}) {
        if (id < 0 || draft.rowOfEntity(id) < 0) continue;
        const auto type = draft.firstValue(id, "classname");
        if (type == "func_button" && button < 0) button = id;
        if (type == "func_door" && door < 0) door = id;
    }
    observation = Observation::None;
    guided->setChecked(true);
    listedDocument = {};
}

void DoorLesson::updateGuidance(const MapDraft& draft, bool walking) {
    pairBox->setVisible(!walking);
    const bool rebuild = listedDocument != draft.documentId() || listedRevision != draft.revision() ||
                         listedLanguage != uiLanguage();
    if (rebuild) {
        listedDocument = draft.documentId();
        listedRevision = draft.revision();
        listedLanguage = uiLanguage();
        const QSignalBlocker holdButton(buttonChoice), holdDoor(doorChoice);
        buttonChoice->clear();
        doorChoice->clear();
        buttonChoice->addItem(uiText("选择按钮") + " · func_button", -1);
        doorChoice->addItem(uiText("选择滑动门") + " · func_door", -1);
        const auto& records = draft.document().entities();
        for (int i = 0; i < records.size(); ++i) {
            const int id = draft.entityIdAt(i);
            if (records.at(i).brushes.isEmpty() || !draft.editable(id) ||
                records.at(i).region != MapRegion::Known) continue;
            const auto types = fieldValues(draft, id, "classname");
            if (types.size() != 1) continue;
            const auto& type = types.first();
            if (type != "func_button" && type != "func_door") continue;
            const bool source = type == "func_button";
            const auto name = draft.firstValue(id, source ? "target" : "targetname");
            auto* box = source ? buttonChoice : doorChoice;
            box->addItem("#" + QString::number(id) + "  " + type +
                         (name.isEmpty() ? QString() : "  ·  " + name.left(60)), id);
        }
        // Keep missing IDs in memory so undo can restore the original pair.
        buttonChoice->setCurrentIndex(qMax(0, buttonChoice->findData(button)));
        doorChoice->setCurrentIndex(qMax(0, doorChoice->findData(door)));
    }
    findButton->setEnabled(locate && buttonChoice->currentIndex() > 0 && !walking);
    findDoor->setEnabled(locate && doorChoice->currentIndex() > 0 && !walking);
    if (rebuild || plannedButton != button || plannedDoor != door) {
        plannedButton = button;
        plannedDoor = door;
        showPlan(draft);
    }
}

void DoorLesson::showPlan(const MapDraft& draft) {
    blocked.clear();
    preview->clear();
    if (buttonChoice->currentIndex() <= 0 || doorChoice->currentIndex() <= 0) return;
    const auto targets = fieldValues(draft, button, "target");
    const auto names = fieldValues(draft, door, "targetname");
    if (draft.document().region() != MapRegion::Known || targets.size() > 1 || names.size() > 1 ||
        targets.value(0).startsWith('!') || names.value(0).startsWith('!')) {
        blocked = uiText("请先核对字段，再预览连接。");
        return;
    }
    const auto plan = DoorConnection{button, door}.plan(draft, draft.revision());
    if (!plan) {
        blocked = names.value(0).trimmed().isEmpty() ? uiText("请先核对字段，再预览连接。")
            : uiText("门名「%1」被多个实体使用。").arg(names.value(0).left(64));
        return;
    }
    if (plan.value().changes.isEmpty()) {
        preview->setText(uiText("这两个对象已直连，无需再次连接。"));
        return;
    }
    QStringList lines{uiText("连接预览 · 尚未修改")};
    for (const auto& edit : plan.value().changes) {
        const auto old = edit.action == PairAction::Append ? uiText("草稿未填写")
            : displayValue(draft.firstValue(edit.entityId, edit.key));
        lines << "#" + QString::number(edit.entityId) + "  " + edit.key + "    " + old +
                 "  →  " + displayValue(edit.value);
    }
    if (!targets.value(0).trimmed().isEmpty())
        lines << uiText("会覆盖按钮原有目标。想保留原值，请不要连接。");
    preview->setText(lines.join('\n'));
}
} // namespace gams
