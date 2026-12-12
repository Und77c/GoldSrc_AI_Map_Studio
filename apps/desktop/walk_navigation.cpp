#include "walk_navigation.h"
#include "ui_language.h"
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>

namespace gams {
bool WalkNavigation::available(const BrushScene& scene, const WalkPoint& point) const {
    return point.flying || !scene.blocksCamera(point.origin, WalkerHull{point.crouched});
}

WalkNavigation::Action WalkNavigation::menu(QWidget* parent, const BrushScene& scene, WalkPoint current) {
    QDialog dialog(parent);
    dialog.setObjectName("walkMenu");
    dialog.setWindowTitle(uiText("F5 漫游 · 已暂停"));
    auto* layout = new QVBoxLayout(&dialog);
    auto group = [&](const QString& title) {
        auto* box = new QGroupBox(title, &dialog);
        layout->addWidget(box);
        auto* grid = new QGridLayout(box);
        grid->setSpacing(8);
        return grid;
    };
    Action result = Action::Resume;
    auto* checkpoints = group(uiText("存点与读点") + "  ·  1–5");
    auto* slotBox = new QComboBox;
    slotBox->setObjectName("walkSlot");
    auto coords = [](QVector3D p) {
        return QString("(%1, %2, %3)").arg(p.x(), 0, 'f', 1).arg(p.y(), 0, 'f', 1).arg(p.z(), 0, 'f', 1);
    };
    for (int i = 0; i < int(points.size()); ++i) {
        const auto& p = points[i];
        slotBox->addItem(QString("%1    %2").arg(i + 1).arg(p ? coords(p->origin) + "  " +
            (p->flying ? uiText("自由观看") : uiText("行走")) : uiText("空存点")));
    }
    slotBox->setCurrentIndex(slot);
    auto* save = new QPushButton(uiText("存点"));
    auto* load = new QPushButton(uiText("读点"));
    save->setObjectName("walkSave");
    load->setObjectName("walkLoad");
    checkpoints->addWidget(slotBox, 0, 0);
    checkpoints->setColumnStretch(0, 1);
    checkpoints->addWidget(save, 0, 1);
    checkpoints->addWidget(load, 0, 2);
    auto refresh = [&] { load->setEnabled(points[slotBox->currentIndex()].has_value()); };
    QObject::connect(slotBox, &QComboBox::currentIndexChanged, &dialog, refresh);
    refresh();

    auto* position = group(uiText("自定义出生点 · 玩家中心坐标"));
    auto* source = new QComboBox;
    source->setObjectName("walkSpawnSource");
    // A crouched centre is 18 units below a standing one on the same floor.
    if (current.crouched) current.origin.setZ(current.origin.z() + 18);
    QList<WalkPoint> choices;
    auto add = [&](const QString& name, WalkPoint p) {
        choices.append(p);
        source->addItem(name + "    " + coords(p.origin));
    };
    add(uiText("当前位置"), current);
    if (spawn) add(uiText("自定义出生点"), *spawn);
    for (const auto& p : scene.points)
        if (p.classname.startsWith("info_player_"))
            add(QString("%1  #%2").arg(p.classname).arg(p.entity), {p.position, automatic.yaw, 0});
    position->addWidget(source, 0, 0, 1, 5);
    auto field = [&](int column, const QString& title, const char* name, int limit) {
        auto* value = new QDoubleSpinBox;
        value->setObjectName(name);
        value->setDecimals(3);
        value->setRange(-limit, limit);
        position->addWidget(new QLabel(title), 1, column);
        position->addWidget(value, 2, column);
        return value;
    };
    auto* x = field(0, "X", "walkX", 65536);
    auto* y = field(1, "Y", "walkY", 65536);
    auto* z = field(2, "Z", "walkZ", 65536);
    auto* yaw = field(3, uiText("水平角"), "walkYaw", 360);
    auto* pitch = field(4, uiText("俯仰角"), "walkPitch", 85);
    auto fill = [&](int i) {
        const auto& p = choices.at(i);
        x->setValue(p.origin.x());
        y->setValue(p.origin.y());
        z->setValue(p.origin.z());
        yaw->setValue(std::remainder(p.yaw, 360.f));
        pitch->setValue(p.pitch);
    };
    QObject::connect(source, &QComboBox::currentIndexChanged, &dialog, fill);
    fill(0);
    auto* set = new QPushButton(uiText("设为出生点并前往"));
    set->setObjectName("walkSetSpawn");
    auto* reset = new QPushButton(uiText("恢复默认出生点"));
    reset->setObjectName("walkDefaultSpawn");
    position->addWidget(set, 3, 0, 1, 3);
    position->addWidget(reset, 3, 3, 1, 2);
    auto* warning = new QLabel;
    warning->setObjectName("walkWarning");
    warning->setWordWrap(true);
    warning->hide();
    position->addWidget(warning, 4, 0, 1, 5);

    auto* flight = group(uiText("自由观看"));
    auto* speed = new QComboBox;
    speed->setObjectName("walkFlightSpeed");
    for (int value : {100, 200, 400, 800, 1600}) speed->addItem(QString("%1 u/s").arg(value), value);
    speed->setCurrentIndex(speed->findData(flightSpeed));
    auto* toggle = new QPushButton(flying ? uiText("在此行走") : uiText("自由观看"));
    toggle->setObjectName("walkToggleFlight");
    flight->addWidget(new QLabel(uiText("飞行速度")), 0, 0);
    flight->addWidget(speed, 0, 1);
    flight->setColumnStretch(1, 1);
    flight->addWidget(toggle, 0, 2);

    auto* bottom = new QHBoxLayout;
    layout->addLayout(bottom);
    auto* back = new QPushButton(uiText("回出生点"));
    auto* resume = new QPushButton(uiText("继续漫游"));
    bottom->addWidget(back);
    bottom->addStretch();
    bottom->addWidget(resume);
    for (auto* button : dialog.findChildren<QPushButton*>()) button->setAutoDefault(false);
    resume->setDefault(true);
    auto finish = [&](Action action) {
        result = action;
        dialog.accept();
    };
    for (auto [button, action] : {std::pair{save, Action::Save}, {load, Action::Load}, {back, Action::Respawn},
                                  {toggle, Action::ToggleFlight}, {resume, Action::Resume}})
        QObject::connect(button, &QPushButton::clicked, &dialog, [&, action] { finish(action); });
    auto check = [&](const WalkPoint& p) {
        if (available(scene, p)) return true;
        warning->setText(uiText("位置被挡住，请换一个位置。"));
        warning->show();
        return false;
    };
    QObject::connect(set, &QPushButton::clicked, &dialog, [&] {
        WalkPoint p{{float(x->value()), float(y->value()), float(z->value())}, float(yaw->value()), float(pitch->value())};
        if (!check(p)) return;
        spawn = p;
        finish(Action::Respawn);
    });
    QObject::connect(reset, &QPushButton::clicked, &dialog, [&] {
        if (!check(automatic)) return;
        spawn.reset();
        finish(Action::Respawn);
    });
    if (dialog.exec() != QDialog::Accepted) return Action::Resume;
    slot = slotBox->currentIndex();
    flightSpeed = speed->currentData().toInt();
    return result;
}
} // namespace gams
