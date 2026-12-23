#include "entity_kit_preview.h"
#include "entity_library.h"
#include "ui_language.h"
#include "walk_gpu.h"
#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <cmath>

namespace gams {
KitPreview::KitPreview(const BrushScene& data) : scene(data) {
    setObjectName("kitPreview");
    setMinimumSize(210,125);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setCursor(Qt::OpenHandCursor);
    setToolTip(uiText("拖动旋转，滚轮缩放，单击实体查看连线。"));
    for (int i=0; i<10; ++i)
        textures.insert(digitPattern(false).replace('#',QString::number(i)).toUpper(),kitSymbol(i));
    textures.insert("GAMS_START", kitSymbol(10));
    textures.insert("GAMS_STOP", kitSymbol(11));
    textures.insert("GAMS_RESET", kitSymbol(12));
}
KitPreview::~KitPreview() = default;
void KitPreview::invalidate() {
    frame = {};
    ids = {};
    update();
}
void KitPreview::reset() {
    camera.yaw = 76;
    camera.pitch = -18;
    zoom = 1;
    QVector3D low, high;
    bool first = true;
    auto include = [&](QVector3D p) {
        if (first) low = high = p;
        first = false;
        for (int i=0; i<3; ++i) {
            low[i] = std::min(low[i],p[i]);
            high[i] = std::max(high[i],p[i]);
        }
    };
    for (const auto& b : scene.brushes) { include(b.low); include(b.high); }
    for (const auto& point : scene.points) include(point.position);
    center = (low + high) * .5f;
    radius = std::max(12.f, (high - low).length() * .5f + 5);
    invalidate();
}
void KitPreview::select(int id) {
    if (selected == id) return;
    selected = id;
    invalidate();
}
void KitPreview::paintEvent(QPaintEvent*) {
    if (frame.isNull() && (!scene.brushes.isEmpty() || !scene.points.isEmpty())) {
        if (!gpu) gpu = std::make_unique<WalkGpu>(BrushApi::Vulkan);
        const auto lens = camera.focalRatio * width() / std::min(width(),height());
        camera.eye = center - camera.forward() * (radius * std::hypot(1.f, 2.15f*lens) / zoom);
        camera.pointIds = &ids;
        BrushKeys keys;
        for (const auto& b : scene.brushes)
            if (b.entity == selected) keys.insert({selected,b.index});
        frame = renderMapGpu(*gpu, scene, camera, size(), textures, selected, -1, keys, {},
                             RenderStyle::Textured, true);
    }
    QPainter painter(this);
    if (frame.isNull()) {
        painter.fillRect(rect(), QColor("#101b28"));
        painter.setPen(QColor("#ffbf60"));
        painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, uiText("暂无 3D 预览"));
        return;
    }
    setProperty("renderer",gpu->isVulkan() ? "Vulkan" : "");
    painter.drawImage(0,0,frame);
    // An outline also identifies a selected item hidden by coincident digit faces.
    QRectF bounds;
    auto extend = [&](QVector3D p) {
        if (const auto line = projectSegment(p,p,camera,size()))
            bounds |= QRectF(line->p1(),QSizeF(1,1));
    };
    for (const auto& point : scene.points)
        if (point.entity == selected) extend(point.position);
    for (const auto& b : scene.brushes)
        if (b.entity == selected)
            for (const auto& face : b.faces)
                for (const auto& v : face.vertices) extend(v);
    if (!bounds.isEmpty()) {
        painter.setPen(QPen(QColor("#65e0c3"),2));
        painter.drawRoundedRect(bounds.adjusted(-6,-6,6,6),4,4);
    }
}
void KitPreview::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    press = last = e->pos();
    dragging = false;
    setCursor(Qt::ClosedHandCursor);
}
void KitPreview::mouseMoveEvent(QMouseEvent* e) {
    if (!(e->buttons() & Qt::LeftButton)) return;
    if (!dragging && (press - e->pos()).manhattanLength() < QApplication::startDragDistance()) return;
    dragging = true;
    camera.yaw += (e->pos().x() - last.x()) * .45f;
    camera.pitch = std::clamp(camera.pitch + (e->pos().y()-last.y())*.45f, -88.f,88.f);
    last = e->pos();
    invalidate();
}
void KitPreview::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    setCursor(Qt::OpenHandCursor);
    if (dragging || !frame.rect().contains(e->pos())) return;
    int id = ids.isNull() ? -1 : int(ids.pixel(e->pos()))-1;
    if (id < 0) {
        auto hit = pickMapSurface(scene,camera,size(),e->pos(),textures,0,RenderStyle::Textured);
        if (hit) id = hit->entity;
    }
    if (id > 0 && picked) picked(id);
}
void KitPreview::wheelEvent(QWheelEvent* e) {
    zoom = std::clamp(zoom * std::pow(1.15f,e->angleDelta().y()/120.f), .2f, 6.f);
    invalidate();
}
} // namespace gams
