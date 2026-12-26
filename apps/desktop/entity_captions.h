#pragma once
#include "brush_pick_index.h"
#include "editor_render.h"
#include "map_models.h"
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace gams {
// Reuse the filtered scene and picking tree. Native Vulkan presentation does
// not need to download a depth buffer just to place the editor's labels.
class EntityCaptions {
    struct Anchor {
        int id;
        QString name;
        QVector3D position;
        int groups;
        bool invisible;
        int brushIndex;
    };
    struct Label { QString text; QRect box; QColor color; };
    QList<Anchor> anchors;
    QList<Label> labels;
    bool ready{};

    void rebuild(const MapDraft& draft, const BrushScene& scene) {
        anchors.clear();
        ready = true;
        if (scene.entityLabels.isEmpty()) return;
        auto add = [&](const auto& item, QVector3D position, int groups, int brushIndex) {
            const auto name = draft.firstValue(item.entity,"targetname").simplified();
            if (!name.isEmpty())
                anchors.append({item.entity,name,position,groups,item.renderMode && !item.renderAmount,brushIndex});
        };
        for (const auto& point : scene.points) add(point,point.position,0,-1);
        for (const auto& brush : scene.brushes)
            if (scene.entityLabels.contains(brush.entity))
                add(brush,(brush.low+brush.high)*.5f,brush.displayGroups,brush.index);
    }
    static bool blocked(const SceneBrush& brush, const EditorCamera& camera, QVector3D ray, float distance, int hidden) {
        if (camera.entityOpacity && brush.renderMode &&
            animatedRenderAmount(brush.renderAmount,brush.renderEffect,camera.animationFrame)<255) return false;
        float enter = 0, leave = distance;
        const BrushSurface* front = nullptr;
        for (const auto& face : brush.faces) {
            const float speed = QVector3D::dotProduct(face.inward,ray);
            const float offset = face.distance-QVector3D::dotProduct(face.inward,camera.eye);
            if (std::abs(speed)<1e-6f) {
                if (offset>0) return false;
            } else if (speed<0) leave = std::min(leave,offset/speed);
            else if (offset/speed>enter) {
                enter = offset/speed;
                front = &face;
            }
            if (enter>leave) return false;
        }
        if (!front || enter<1 || enter>=distance) return false;
        const auto name = front->texture.toUpper();
        return !hiddenMapTexture(hidden,name) && !(camera.transparentToolTextures && isTransparentToolTexture(name));
    }
    static QRect place(QPoint center, QSize label, int gap, QRect viewport, const QRegion& occupied, bool selected) {
        const int w = label.width(), h = label.height();
        const int x = std::clamp(center.x()-w/2,2,std::max(2,viewport.width()-w-2));
        // Stay near the marker. Extra rows let adjacent names clear the axis tips.
        for (int row=0; row<=4; ++row) {
            const int offset = gap + row*(h+2);
            for (int y : {center.y()-offset-h,center.y()+offset}) {
                const QRect box(x,y,w,h);
                if (viewport.contains(box) && !occupied.intersects(box)) return box;
            }
        }
        if (selected && viewport.height()>=h) {
            const int y = std::clamp(center.y()-h/2,0,viewport.height()-h);
            for (int step=0; step<=4; ++step) {
                const int offset = gap + step*(h+2);
                for (int side : {center.x()+offset,center.x()-offset-w}) {
                    const QRect box(side,y,w,h);
                    if (viewport.contains(box) && !occupied.intersects(box)) return box;
                }
            }
        }
        return {};
    }
  public:
    void invalidate() { ready = false; labels.clear(); }
    bool empty() const { return labels.isEmpty(); }
    void prepare(const MapDraft* draft, const BrushScene& scene, const EditorCamera& camera, QSize size,
                 const QFontMetrics& metrics, int selected, int hidden, BrushPickIndex& index, const TargetLinks& links,
                 const BrushKeys& selection = {}, const QRegion& reserved = {}) {
        labels.clear();
        if (!draft || size.width()<48) return;
        if (!ready) rebuild(*draft,scene);
        if (anchors.isEmpty()) return;
        struct Candidate { const Anchor* anchor; QPoint pixel; float depth, squared; bool chosen; };
        QList<Candidate> candidates;
        const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right,forward);
        const auto lens = size.width()*camera.focalRatio;
        const QRect viewport({},size);
        for (const auto& anchor : anchors) {
            if (anchor.groups & hidden) continue;
            const bool chosen = anchor.id==selected || selection.contains({anchor.id,anchor.brushIndex});
            if (!chosen && anchor.invisible && camera.entityOpacity) continue;
            const auto delta = anchor.position-camera.eye;
            const float squared = delta.lengthSquared();
            if (!chosen && squared>512.f*512.f) continue;
            const auto z = QVector3D::dotProduct(delta,forward);
            if (z<1 || (camera.farClip>0 && z>camera.farClip)) continue;
            const QPointF pixel(size.width()*.5 + QVector3D::dotProduct(delta,right)*lens/z,
                                size.height()*.5 - QVector3D::dotProduct(delta,up)*lens/z);
            if (viewport.contains(pixel.toPoint())) candidates.append({&anchor,pixel.toPoint(),z,squared,chosen});
        }
        if (candidates.isEmpty()) return;
        std::stable_sort(candidates.begin(),candidates.end(),[](const Candidate& a,const Candidate& b) {
            if (a.chosen!=b.chosen) return a.chosen;
            return a.squared<b.squared;
        });
        if (!candidates.constLast().chosen) index.prepare(scene.brushes);
        std::vector<int> rows;
        QSet<int> placed;
        QRegion occupied = reserved;
        for (const auto& item : std::as_const(candidates)) {
            const auto& a = *item.anchor;
            if (placed.contains(a.id)) continue;
            if (!item.chosen) {
                const float distance = std::sqrt(item.squared);
                const auto ray = (a.position-camera.eye)/distance;
                index.query(camera.eye,ray,distance,rows);
                if (std::any_of(rows.cbegin(),rows.cend(),[&](int row) {
                    const auto& brush = scene.brushes.at(row);
                    return brush.entity!=a.id && !(brush.displayGroups & hidden) &&
                        blocked(brush,camera,ray,distance,hidden);
                })) continue;
            }
            const auto text = metrics.elidedText(a.name,Qt::ElideMiddle,std::min(size.width()-12,300));
            const int w = metrics.horizontalAdvance(text)+6, h = metrics.height()+4;
            float extent = pointCubeHalfSize;
            if (a.brushIndex<0 && camera.models && !camera.models->sprite(a.id) && !camera.models->get(a.id)) {
                if (const auto* box = camera.models->marker(a.id)) {
                    extent = std::abs(QVector3D::dotProduct(up,box->center));
                    for (int axis=0; axis<3; ++axis) extent += std::abs(up[axis])*box->half[axis];
                }
            }
            const int gap = qRound(std::clamp(extent*lens/item.depth+5.f,10.f,96.f));
            const auto box = place(item.pixel,{w,h},gap,viewport,occupied,item.chosen);
            if (box.isEmpty()) continue;
            const auto relation = links.relation(a.id);
            const auto ink = item.chosen ? QColor("#ffdc62") : relation==TargetLine::Overview
                ? QColor("#f1f3f5") : QColor::fromRgb(TargetLine::colorFor(relation));
            labels.append({text,box,ink});
            placed.insert(a.id);
            occupied += box.adjusted(-2,-1,2,1);
            if (labels.size()>=64) break;
        }
    }
    void draw(QPainter& painter) const {
        painter.save();
        for (const auto& label : labels) {
            painter.setPen(QColor(0,0,0,215));
            for (auto shift : {QPoint(1,1),QPoint(-1,-1),QPoint(1,-1),QPoint(-1,1)})
                painter.drawText(label.box.translated(shift),Qt::AlignCenter,label.text);
            painter.setPen(label.color);
            painter.drawText(label.box,Qt::AlignCenter,label.text);
        }
        painter.restore();
    }
};
} // namespace gams
