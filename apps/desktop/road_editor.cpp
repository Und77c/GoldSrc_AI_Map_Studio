#include "road_editor.h"
#include "custom_terrain.h"
#include <numbers>
#include <cmath>
#include "ui_language.h"
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
// Both diagrams pick the numbered stations used to generate the actual mesh.
class RoadEditor::Diagram final : public QWidget {
  public:
    Diagram(QComboBox* position, bool compact, bool river) : position_(position), river_(river) {
        setObjectName(river ? "riverPlan" : "roadPlan");
        setMinimumSize(compact ? 144 : 220, compact ? 210 : 196);
        setCursor(Qt::PointingHandCursor);
    }
    void display(CurvedRoad road) {
        // A legacy four/five-span arc gains six spans on its first point edit.
        road.segments = std::max(6,road.segments);
        const auto result = roadStations(road);
        stations_ = result ? result.value() : QList<RoadStation>{};
        updateBounds();
    }
    void displayRiver(const QList<RiverStation>& rows) {
        // Keep both crests, both edges of the channel and its deepest vertex.
        stations_.clear();
        for (const auto& row : rows) {
            const auto& p = row.top;
            stations_.append(RoadStation{{p[0],p[2],p[3],p[4],p[6]},row.control});
        }
        updateBounds();
    }
    void displayCustom(const CustomTerrain& t) {
        stations_.clear();
        for (int i = 0; i <= 6; ++i) {
            const auto& s = t.sections[i];
            const auto p = i && i < 6 ? t.points[i-1] : PassageAdjustment{};
            const auto r = i && i < 6 ? t.river.points[i-1] : RiverAdjustment{};
            const double x = t.span*t.length*.01*i/6.;
            const double center = (s[0]+s[1])*.005*t.width + (river_ ? r.offset : p.offset);
            const double width = (s[1]-s[0])*t.width*.0001*(river_ ? r.widthPercent : p.widthPercent);
            const double z = t.surfaceHeight(s[2],(river_ ? r.widthPercent : p.widthPercent)*.01,
                r.depthPercent*.01,p.rise+x*std::tan(t.incline*std::numbers::pi/180.));
            RoadStation row;
            row.control = i < 6 ? i : 0;
            for (int j = 0; j < 5; ++j)
                row.top[j] = {x,-center+(2-j)*width*.25,river_ && (j==0 || j==4) ? t.relief*t.height*.01 : z};
            stations_.append(row);
        }
        updateBounds();
    }

  private:
    void updateBounds() {
        if (!stations_.isEmpty()) {
            low_ = high_ = stations_.first().top[0];
            for (const auto& station : std::as_const(stations_))
                for (const auto& p : station.top)
                    for (int axis = 0; axis < 3; ++axis) {
                        low_[axis] = std::min(low_[axis],p[axis]);
                        high_[axis] = std::max(high_[axis],p[axis]);
                    }
        }
        update();
    }

    QComboBox* position_;
    bool river_;
    QList<RoadStation> stations_;
    PrimitivePoint low_{}, high_{};
    int divider() const { return height()-52; }
    QPointF pixel(const PrimitivePoint& p) const {
        // Show the start at the bottom for straight and S-shaped roads.
        const double scale = std::min((width()-28.)/std::max(1.,high_[1]-low_[1]),
                                      (divider()-28.)/std::max(1.,high_[0]-low_[0]));
        return {width()*.5 - (p[1]-(low_[1]+high_[1])*.5)*scale,
                divider()*.5 - (p[0]-(low_[0]+high_[0])*.5)*scale};
    }
    QPointF elevation(int i) const {
        // Use the same depth scale even when one pool becomes much deeper.
        if (river_)
            return {12. + (width()-24.)*i/(stations_.size()-1),
                    divider()+7. + (high_[2]-stations_[i].top[2][2])*38./std::max({.001,1.5*high_[2],high_[2]-low_[2]})};
        const double span = std::max(16.,high_[2]-low_[2]);
        return {12. + (width()-24.)*i/(stations_.size()-1),
                height()-26. - (stations_[i].top[2][2]-(low_[2]+high_[2])*.5)*32./span};
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        const auto pos = event->position();
        int selected = -1;
        double best = width()+height();
        for (int i = 1; i+1 < stations_.size(); ++i) {
            if (!stations_[i].control) continue;
            const double distance = pos.y() >= divider() ? std::abs(elevation(i).x()-pos.x())
                : QLineF(pixel(stations_[i].top[2]),pos).length();
            if (distance < best) {
                best = distance;
                selected = stations_[i].control-1;
            }
        }
        if (selected >= 0) position_->setCurrentIndex(selected);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const QColor ink("#19212a"), light("#dcf5ff"), active("#ffbc62");
        p.fillRect(rect(),ink);
        if (stations_.isEmpty()) {
            p.setPen(active);
            p.drawText(rect(),Qt::AlignCenter | Qt::TextWordWrap,river_ ? uiText("河床尺寸超出范围。") : uiText("内弯过紧，请减小偏移或路宽。"));
            return;
        }
        p.setRenderHint(QPainter::Antialiasing);
        const int selected = position_->currentIndex()+1;
        QPolygonF road, center, side;
        for (int i = 0; i < stations_.size(); ++i) {
            road << pixel(stations_[i].top[0]);
            center << pixel(stations_[i].top[2]);
            side << elevation(i);
        }
        for (auto it = stations_.crbegin(); it != stations_.crend(); ++it)
            road << pixel(it->top[4]);
        p.setPen(QPen(QColor("#8fc5db"),1.5));
        p.setBrush(river_ ? QColor("#435e59") : QColor("#305770"));
        p.drawPolygon(road);
        if (river_) {
            QPolygonF channel;
            for (const auto& station : stations_) channel << pixel(station.top[1]);
            for (auto it = stations_.crbegin(); it != stations_.crend(); ++it) channel << pixel(it->top[3]);
            p.setPen(QPen(QColor("#75c5cf"),1));
            p.setBrush(QColor("#185b80"));
            p.drawPolygon(channel);
            QPolygonF depth = side;
            depth << QPointF(side.last().x(),divider()+7) << QPointF(side.first().x(),divider()+7);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#23475e"));
            p.drawPolygon(depth);
        }
        p.setPen(QColor("#526779"));
        p.drawLine(0,divider(),width(),divider());
        p.setPen(QPen(light,1.5,Qt::DashLine));
        p.drawPolyline(center);
        p.setPen(QPen(QColor("#80d6dc"),2));
        p.drawPolyline(side);
        for (int i = 0; i < stations_.size(); ++i) {
            const auto& station = stations_[i];
            if (!station.control) continue;
            const bool current = station.control == selected;
            p.setPen(QPen(current ? active : QColor("#7198aa"),current ? 3 : 1));
            p.drawLine(pixel(station.top[0]),pixel(station.top[4]));
        }
        for (int i = 0; i < stations_.size(); ++i) {
            const int id = stations_[i].control;
            if (!id && i != 0 && i+1 < stations_.size()) continue;
            p.setPen(QPen(ink,1.3));
            p.setBrush(id == selected ? active : id ? light : QColor("#80d6dc"));
            const double radius = id ? 9. : 4.;
            p.drawEllipse(center[i],radius,radius);
            p.drawEllipse(side[i],4.,4.);
            if (id) p.drawText(QRectF(center[i]-QPointF(10,10),QSizeF(20,20)),Qt::AlignCenter,QString::number(id));
        }
    }
};

RoadEditor::RoadEditor(bool compact, bool river, bool terrain) {
    if (river) river_.emplace();
    setObjectName(river ? "riverEditor" : "roadEditor");
    auto* layout = new QBoxLayout(compact ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight,this);
    layout->setContentsMargins(0,0,0,0);
    position_ = new QComboBox;
    position_->setObjectName(river ? "riverPosition" : "roadPosition");
    for (int i = 1; i <= 5; ++i) position_->addItem(QString::number(i));
    position_->setCurrentIndex(2);
    diagram_ = new Diagram(position_,compact,river);
    layout->addWidget(diagram_,1);
    auto* right = new QVBoxLayout;
    layout->addLayout(right,1);
    auto* help = new QLabel(terrain ? uiText("点编号调整这一段的偏移、宽度和高低。")
                                  : river ? uiText("点编号调河道。深度越大，河底越低。下图显示河底起伏。")
                                  : uiText("点编号调路线。负值向左或向下。下图从左到右显示高低。"));
    help->setWordWrap(true);
    right->addWidget(help);
    auto* fields = new QFormLayout;
    fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    right->addLayout(fields);
    auto input = [](const char* name, int low, int high, int step) {
        auto* spin = new QSpinBox;
        spin->setObjectName(name);
        spin->setRange(low,high);
        spin->setSingleStep(step);
        spin->setKeyboardTracking(false);
        return spin;
    };
    offset_ = river ? input("riverOffset",-256,256,8) : input("roadOffset",-128,128,8);
    width_ = input(river ? "riverWidthPercent" : "roadWidthPercent",50,150,5);
    width_->setSuffix("%");
    rise_ = river ? input("riverDepthPercent",25,200,5) : input("roadRise",-128,128,4);
    if (river) rise_->setSuffix("%");
    fields->addRow(uiText("调节位置"),position_);
    fields->addRow(uiText("左右偏移"),offset_);
    fields->addRow(terrain ? uiText("局部宽度") : river ? uiText("局部河宽") : uiText("局部路宽"),width_);
    fields->addRow(terrain ? uiText("局部高差") : river ? uiText("河床深度") : uiText("路面高差"),rise_);
    auto* actions = new QHBoxLayout;
    right->addLayout(actions);
    auto* reset = new QPushButton(uiText("恢复本段"));
    auto* clear = new QPushButton(uiText("重置五点"));
    reset->setObjectName(river ? "riverResetPoint" : "roadResetPoint");
    clear->setObjectName(river ? "riverResetAll" : "roadResetAll");
    for (auto* button : {reset,clear}) {
        button->setAutoDefault(false);
        actions->addWidget(button);
    }
    connect(position_,&QComboBox::currentIndexChanged,this,[this] { updateFields(); });
    auto edit = [this] {
        const int index = position_->currentIndex();
        if (river_) {
            river_->points[index] = {offset_->value(),width_->value(),rise_->value()};
            riverChanged(*river_);
        } else {
            points_[index] = {offset_->value(),width_->value(),rise_->value()};
            changed(points_);
        }
    };
    for (auto* spin : {offset_,width_,rise_})
        connect(spin,&QSpinBox::valueChanged,this,edit);
    auto restore = [this](bool all) {
        const int index = position_->currentIndex();
        if (river_) {
            if (all) river_->points = {};
            else river_->points[index] = {};
            riverChanged(*river_);
        } else {
            if (all) points_ = {};
            else points_[index] = {};
            changed(points_);
        }
    };
    connect(reset,&QPushButton::clicked,this,[restore] { restore(false); });
    connect(clear,&QPushButton::clicked,this,[restore] { restore(true); });
}

void RoadEditor::display(const CurvedRoad& road) {
    points_ = road.points;
    diagram_->display(road);
    updateFields();
}

void RoadEditor::displayRiver(int length, int width, int height, const RiverProfile& profile) {
    river_ = profile;
    const auto stations = riverStations(true,length,width,height,profile);
    diagram_->displayRiver(stations ? stations.value() : QList<RiverStation>{});
    updateFields();
}

void RoadEditor::displayCustom(const CustomTerrain& t) {
    if (river_) river_ = t.river;
    else points_ = t.points;
    diagram_->displayCustom(t);
    updateFields();
}

void RoadEditor::updateFields() {
    const int index = position_->currentIndex();
    const QSignalBlocker a(offset_), b(width_), c(rise_);
    offset_->setValue(river_ ? river_->points[index].offset : points_[index].offset);
    width_->setValue(river_ ? river_->points[index].widthPercent : points_[index].widthPercent);
    rise_->setValue(river_ ? river_->points[index].depthPercent : points_[index].rise);
    diagram_->update();
}
} // namespace gams
