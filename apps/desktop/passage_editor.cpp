#include "passage_editor.h"
#include "ui_language.h"
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace gams {
namespace {
class PassageView final : public QWidget {
  public:
    PassageView(bool elevation, QComboBox* position, std::function<PassagePlan()> stations)
        : elevation_(elevation), position_(position), stations_(std::move(stations)) {
        setObjectName(elevation ? "passageElevation" : "passagePlan");
        setMinimumSize(elevation ? QSize(160, 48) : QSize(220, 204));
        setFocusPolicy(Qt::ClickFocus);
        setCursor(Qt::PointingHandCursor);
    }

  private:
    bool elevation_;
    QComboBox* position_;
    std::function<PassagePlan()> stations_;

    QPointF pixel(const PassagePlan& stations, int i, double x) const {
        const double along = double(stations[i].y - stations.front().y) / (stations.back().y - stations.front().y);
        if (elevation_)
            return {10 + (width()-20)*along, height()*.5 - (stations[i].floor-16)*(height()-16)/32.};
        return {width()*.5 + x*(width()-16)/480., height()-20 - along*(height()-40)};
    }
    QPointF center(const PassagePlan& stations, int i) const {
        return pixel(stations, i, .5 * (stations[i].left + stations[i].right));
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        const auto stations = stations_();
        int closest = 0;
        double distance = width() + height();
        for (int i = 0; i < int(stations.size()); ++i) {
            const auto delta = center(stations, i) - event->position();
            const auto d = std::abs(elevation_ ? delta.x() : delta.y());
            if (d < distance) {
                closest = i;
                distance = d;
            }
        }
        if (closest > 0 && closest < int(stations.size())-1)
            position_->setCurrentIndex(closest-1);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#19212a"));
        p.setRenderHint(QPainter::Antialiasing);
        const auto stations = stations_();
        const int active = position_->currentIndex()+1;
        const int last = int(stations.size())-1;
        const QColor light("#dcf5ff"), accent("#ffbc62"), ink("#142d3d");
        if (elevation_) {
            p.setPen(QPen(QColor("#7897a9"), 1, Qt::DashLine));
            p.drawLine(0, height()/2, width(), height()/2);
        } else {
            QPolygonF floor;
            for (int i = 0; i <= last; ++i) floor << pixel(stations, i, stations[i].left);
            for (int i = last; i >= 0; --i) floor << pixel(stations, i, stations[i].right);
            p.setPen(QPen(QColor("#8fc5db"), 2));
            p.setBrush(QColor("#305770"));
            p.drawPolygon(floor);
            for (int i = 1; i < last; ++i) {
                p.setPen(QPen(i == active ? accent : QColor("#7198aa"), i == active ? 3 : 1));
                p.drawLine(pixel(stations,i,stations[i].left), pixel(stations,i,stations[i].right));
            }
            p.setPen(light);
            p.drawText(QRect(0,0,width(),20), Qt::AlignCenter, uiText("出口"));
            p.drawText(QRect(0,height()-20,width(),20), Qt::AlignCenter, uiText("入口"));
        }
        p.setPen(QPen(light, 1.5));
        for (int i = 1; i <= last; ++i) p.drawLine(center(stations,i-1), center(stations,i));
        for (int i = 1; i < last; ++i) {
            const auto pos = center(stations,i);
            const double radius = elevation_ ? 4. : 10.;
            p.setPen(QPen(ink, 1.5));
            p.setBrush(i == active ? accent : light);
            p.drawEllipse(pos, radius, radius);
            if (!elevation_) p.drawText(QRectF(pos.x()-10,pos.y()-10,20,20), Qt::AlignCenter, QString::number(i));
        }
    }
};
} // namespace

PassageEditor::PassageEditor(bool compact) {
    setObjectName("passageEditor");
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* help = new QLabel(uiText("点选编号调整通道。负值向左或向下，正值向右或向上。两端固定。"));
    help->setWordWrap(true);
    layout->addWidget(help);
    auto* row = new QBoxLayout(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    layout->addLayout(row, 1);
    position_ = new QComboBox;
    position_->setObjectName("passagePosition");
    for (int i = 1; i <= 5; ++i) position_->addItem(QString::number(i));
    auto stations = [this] { return passagePlan(section_, profile_); };
    plan_ = new PassageView(false, position_, stations);
    if (compact) plan_->setMinimumWidth(144);
    row->addWidget(plan_, 1);
    auto* column = new QVBoxLayout;
    row->addLayout(column, 1);
    auto* fields = new QFormLayout;
    fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    column->addLayout(fields);
    offset_ = new QSpinBox;
    offset_->setObjectName("passageOffset");
    offset_->setRange(-48, 48);
    offset_->setSingleStep(8);
    offset_->setKeyboardTracking(false);
    width_ = new QComboBox;
    width_->setObjectName("passageWidth");
    for (int percent : {75, 100, 125, 150}) width_->addItem(QString::number(percent) + "%", percent);
    rise_ = new QSpinBox;
    rise_->setObjectName("passageRise");
    rise_->setRange(-16, 16);
    rise_->setSingleStep(4);
    rise_->setKeyboardTracking(false);
    fields->addRow(uiText("调节位置"), position_);
    fields->addRow(uiText("左右偏移"), offset_);
    fields->addRow(uiText("通道宽度"), width_);
    fields->addRow(uiText("地面高差"), rise_);
    elevation_ = new PassageView(true, position_, stations);
    elevation_->setToolTip(uiText("地面侧视，左侧是入口。"));
    column->addWidget(elevation_, 1);
    auto* actions = new QHBoxLayout;
    column->addLayout(actions);
    auto* resetPoint = new QPushButton(uiText("恢复本段"));
    resetPoint->setObjectName("passageResetPoint");
    auto* resetAll = new QPushButton(uiText("恢复原形"));
    resetAll->setObjectName("passageReset");
    for (auto* button : {resetPoint, resetAll}) {
        button->setAutoDefault(false);
        actions->addWidget(button);
    }
    connect(position_, &QComboBox::currentIndexChanged, this, [this] { updateFields(); });
    auto edit = [this] {
        profile_[position_->currentIndex()] = {offset_->value(), width_->currentData().toInt(), rise_->value()};
        plan_->update();
        elevation_->update();
        changed(profile_);
    };
    connect(offset_, &QSpinBox::valueChanged, this, edit);
    connect(width_, &QComboBox::currentIndexChanged, this, edit);
    connect(rise_, &QSpinBox::valueChanged, this, edit);
    connect(resetPoint, &QPushButton::clicked, this, [this] {
        profile_[position_->currentIndex()] = {};
        updateFields();
        changed(profile_);
    });
    connect(resetAll, &QPushButton::clicked, this, [this] { restore(); });
}

void PassageEditor::display(TerrainSection section, const PassageProfile& profile, bool initial) {
    section_ = section;
    profile_ = profile;
    if (initial) position_->setCurrentIndex(2);
    updateFields();
}

void PassageEditor::updateFields() {
    const auto& point = profile_[position_->currentIndex()];
    const QSignalBlocker a(offset_), b(width_), c(rise_);
    offset_->setValue(point.offset);
    width_->setCurrentIndex(width_->findData(point.widthPercent));
    rise_->setValue(point.rise);
    plan_->update();
    elevation_->update();
}

PassageProfile PassageEditor::randomProfile(quint32 seed) {
    QRandomGenerator rng(seed);
    PassageProfile profile;
    for (auto& point : profile)
        point = {8 * (rng.bounded(7) - 3), 75 + 25 * rng.bounded(4), 4 * (rng.bounded(5) - 2)};
    return profile;
}
void PassageEditor::randomize(quint32 seed) {
    profile_ = randomProfile(seed);
    updateFields();
    changed(profile_);
}
} // namespace gams
