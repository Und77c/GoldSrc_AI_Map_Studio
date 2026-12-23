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
        bool point;
    };
    struct Label { QString text; QRect box; QColor color; };
    QList<Anchor> anchors;
    QList<Label> labels;
    bool ready{};

    void rebuild(const MapDraft& draft, const BrushScene& scene) {
        anchors.clear();
        ready = true;
        if (scene.entityLabels.isEmpty()) return;
        auto add = [&](const auto& item, QVector3D position, int groups, bool point) {
            const auto name = draft.firstValue(item.entity,"targetname").simplified();
            if (!name.isEmpty())
                anchors.append({item.entity,name,position,groups,item.renderMode && !item.renderAmount,point});
        };
        for (const auto& point : scene.points) add(point,point.position,0,true);
        for (const auto& brush : scene.brushes)
            if (scene.entityLabels.contains(brush.entity))
                add(brush,(brush.low+brush.high)*.5f,brush.displayGroups,false);
    }
    static bool blocked(const SceneBrush& brush, QVector3D eye, QVector3D ray, float distance, int hidden) {
        float enter = 0, leave = distance;
        const BrushSurface* front = nullptr;
        for (const auto& face : brush.faces) {
            const float speed = QVector3D::dotProduct(face.inward,ray);
            const float offset = face.distance-QVector3D::dotProduct(face.inward,eye);
            if (std::abs(speed)<1e-6f) {
                if (offset>0) return false;
            } else if (speed<0) leave = std::min(leave,offset/speed);
            else if (offset/speed>enter) {
                enter = offset/speed;
                front = &face;
            }
            if (enter>leave) return false;
        }
        return front && enter>=1 && enter<distance && !hiddenMapTexture(hidden,front->texture.toUpper());
    }
  public:
    void invalidate() { ready = false; labels.clear(); }
    bool empty() const { return labels.isEmpty(); }
    void prepare(const MapDraft* draft, const BrushScene& scene, const EditorCamera& camera, QSize size,
                 const QFontMetrics& metrics, int selected, int hidden, BrushPickIndex& index, const TargetLinks& links) {
        labels.clear();
        if (!draft || size.width()<48) return;
        if (!ready) rebuild(*draft,scene);
        if (anchors.isEmpty()) return;
        struct Candidate { const Anchor* anchor; QPoint pixel; float depth, squared; };
        QList<Candidate> candidates;
        const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right,forward);
        const auto lens = size.width()*camera.focalRatio;
        const QRect viewport({},size);
        for (const auto& anchor : anchors) {
            if ((anchor.groups & hidden) || (anchor.invisible && camera.entityOpacity)) continue;
            const auto delta = anchor.position-camera.eye;
            const float squared = delta.lengthSquared();
            if (squared>512.f*512.f) continue;
            const auto z = QVector3D::dotProduct(delta,forward);
            if (z<1 || (camera.farClip>0 && z>camera.farClip)) continue;
            const QPointF pixel(size.width()*.5 + QVector3D::dotProduct(delta,right)*lens/z,
                                size.height()*.5 - QVector3D::dotProduct(delta,up)*lens/z);
            if (viewport.contains(pixel.toPoint())) candidates.append({&anchor,pixel.toPoint(),z,squared});
        }
        if (candidates.isEmpty()) return;
        std::stable_sort(candidates.begin(),candidates.end(),[&](const Candidate& a,const Candidate& b) {
            if ((a.anchor->id==selected)!=(b.anchor->id==selected)) return a.anchor->id==selected;
            return a.squared<b.squared;
        });
        index.prepare(scene.brushes);
        std::vector<int> rows;
        QSet<int> placed;
        QRegion occupied;
        for (const auto& item : std::as_const(candidates)) {
            const auto& a = *item.anchor;
            if (placed.contains(a.id)) continue;
            const float distance = std::sqrt(item.squared);
            const auto ray = (a.position-camera.eye)/distance;
            index.query(camera.eye,ray,distance,rows);
            if (std::any_of(rows.cbegin(),rows.cend(),[&](int row) {
                const auto& brush = scene.brushes.at(row);
                return brush.entity!=a.id && !(brush.displayGroups & hidden) &&
                    !(camera.entityOpacity && brush.renderMode && brush.renderAmount<255) &&
                    blocked(brush,camera.eye,ray,distance,hidden);
            })) continue;
            const auto text = metrics.elidedText(a.name,Qt::ElideMiddle,std::min(size.width()-12,300));
            const int w = metrics.horizontalAdvance(text)+6, h = metrics.height()+4;
            float extent = pointCubeHalfSize;
            if (a.point && camera.models && !camera.models->sprite(a.id) && !camera.models->get(a.id)) {
                if (const auto* box = camera.models->marker(a.id)) {
                    extent = std::abs(QVector3D::dotProduct(up,box->center));
                    for (int axis=0; axis<3; ++axis) extent += std::abs(up[axis])*box->half[axis];
                }
            }
            const int gap = qRound(std::clamp(extent*lens/item.depth+5.f,10.f,96.f));
            const int x = std::clamp(item.pixel.x()-w/2,2,std::max(2,size.width()-w-2));
            for (int y : {item.pixel.y()-gap-h,item.pixel.y()+gap}) {
                const QRect box(x,y,w,h);
                if (!viewport.contains(box) || occupied.intersects(box)) continue;
                const auto relation = links.relation(a.id);
                const auto ink = a.id==selected ? QColor("#ffdc62") : relation==TargetLine::Overview
                    ? QColor("#f1f3f5") : QColor::fromRgb(TargetLine::colorFor(relation));
                labels.append({text,box,ink});
                placed.insert(a.id);
                occupied += box.adjusted(-2,-1,2,1);
                break;
            }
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
