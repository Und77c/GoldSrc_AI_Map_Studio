#pragma once
#include "brush_clipboard.h"
#include "ui_language.h"
#include <QMouseEvent>
#include <QPainter>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <utility>

namespace gams {
// A fitted wire diagram keeps the entire series visible even if it extends past the map views.
class SpecialPastePreview final : public QWidget {
  public:
    explicit SpecialPastePreview(QWidget* parent) : QWidget(parent) {
        setObjectName("specialPastePreview");
        setMinimumSize(336, 164);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setProjection(0);
    }
    QSize sizeHint() const override { return {400, 210}; }
    void setProjection(int index) {
        projection = index;
        setCursor(index ? Qt::ArrowCursor : Qt::OpenHandCursor);
        setToolTip(index ? QString{} : uiText("拖动旋转预览"));
        update();
    }
    void setPreview(const PastePreview& series) {
        preview = series;
        update();
    }

  private:
    PastePreview preview;
    int projection{};
    QPointF last;
    double yaw{.62}, pitch{.48};

    void mousePressEvent(QMouseEvent* event) override {
        if (!projection && event->button() == Qt::LeftButton) {
            last = event->position();
            setCursor(Qt::ClosedHandCursor);
        }
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (projection || !(event->buttons() & Qt::LeftButton)) return;
        const auto delta = event->position() - last;
        last = event->position();
        yaw += delta.x() * .012;
        pitch = std::clamp(pitch + delta.y() * .012, -1.57, 1.57);
        update();
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        if (!projection) setCursor(Qt::OpenHandCursor);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#101923"));
        const int footer = fontMetrics().height() + 12;
        const QRectF area(18, 14, width()-36, height()-footer-28);
        p.setPen(QColor("#1c2b39"));
        for (int x = width()/2 % 20; x < width(); x += 20) p.drawLine(x,0,x,height()-footer);
        for (int y = int(area.center().y()) % 20; y < height()-footer; y += 20) p.drawLine(0,y,width(),y);

        const auto c = std::cos(yaw), s = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const auto project = [&](QVector3D a) -> QPointF {
            if (projection == 1) return {a.x(),-a.y()};
            if (projection == 2) return {a.x(),-a.z()};
            if (projection == 3) return {a.y(),-a.z()};
            return {a.x()*c + a.y()*s, (a.x()*s - a.y()*c)*sp - a.z()*cp};
        };
        std::optional<QRectF> bounds;
        const auto include = [&](QVector3D pos) {
            const auto xy = project(pos);
            if (!bounds) bounds.emplace(xy,xy);
            bounds->setLeft(std::min(xy.x(),bounds->left()));
            bounds->setRight(std::max(xy.x(),bounds->right()));
            bounds->setTop(std::min(xy.y(),bounds->top()));
            bounds->setBottom(std::max(xy.y(),bounds->bottom()));
        };
        for (auto* edges : {&preview.sourceEdges,&preview.edges})
            for (const auto& [a,b] : std::as_const(*edges)) { include(a); include(b); }
        for (auto* points : {&preview.sourcePoints,&preview.points})
            for (auto a : std::as_const(*points)) include(a);
        if (!bounds) return;
        const double scale = std::min(area.width()/std::max(.001,bounds->width()),
                                      area.height()/std::max(.001,bounds->height()));
        const auto screen = [&](QVector3D v) { return area.center() + (project(v)-bounds->center())*scale; };
        const QColor source("#63cdff"), copy("#ffcc65");
        p.setRenderHint(QPainter::Antialiasing, preview.edges.size() < 4000);
        const auto draw = [&](const auto& edges, const auto& points, QPen pen, double radius) {
            p.setPen(pen);
            for (const auto& [a,b] : edges) p.drawLine(screen(a),screen(b));
            for (auto v : points) p.drawEllipse(screen(v),radius,radius);
        };
        draw(preview.edges,preview.points,QPen(copy,1.5),4);
        draw(preview.sourceEdges,preview.sourcePoints,QPen(source,1.5,Qt::DashLine),6);
        p.fillRect(0,height()-footer,width(),footer,QColor("#192734"));
        int x = 12;
        const auto legend = [&](QColor color, const QString& text, Qt::PenStyle style) {
            const int y = height()-footer/2;
            p.setPen(QPen(color,2,style));
            p.drawLine(x,y,x+20,y);
            x += 26;
            p.setPen(color);
            p.drawText(QRect(x,height()-footer,width()-x,footer),Qt::AlignVCenter | Qt::AlignLeft,text);
            x += fontMetrics().horizontalAdvance(text) + 20;
        };
        legend(source,uiText("原对象"),Qt::DashLine);
        legend(copy,preview.boundsOnly ? uiText("副本（仅外框）") : uiText("粘贴副本"),Qt::SolidLine);
    }
};
} // namespace gams
