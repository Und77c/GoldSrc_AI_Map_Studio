#pragma once
#include "door_motion.h"
#include "view_bvh.h"
#include <QPainter>
#include <array>
#include <memory>

namespace gams {
struct EditorCamera;
class DoorPreviews {
    struct EditCache;
    struct Layer;
  public:
    struct View {
        QSize size;
        const EditorCamera* camera;
        int horizontal, vertical;
        QVector3D center;
        float scale;
        bool selectedOnly{};
    };
    struct Guides {
        QList<QLineF> start, end, path;
        QList<QPolygonF> arrows;
        QList<QPair<QPointF,bool>> axial;
        void draw(QPainter&, bool selected) const;
    };
    struct Frame {
        Guides nearby, selected;
        bool empty() const {
            return nearby.start.isEmpty() && selected.start.isEmpty() && nearby.end.isEmpty() && selected.end.isEmpty();
        }
        void draw(QPainter&) const;
      private:
        friend class DoorPreviews;
        std::shared_ptr<Layer> layer;
    };
    void rebuild(const MapDraft&, const BrushScene&);
    bool preview(int id, const DoorFields* fields);
    Frame project(const View&, const BrushKeys&, int hidden) const;
  private:
    struct Door {
        int id{}, groups{};
        QList<int> members;
        ViewBounds box;
        DoorMotion motion;
        bool rotating{}, startOpen{};
        std::optional<QVector3D> originBrush;
        QList<QPair<QVector3D,QVector3D>> edges;
    };
    QList<Door> doors;
    QHash<int,int> doorIndex;
    std::optional<Door> pending;
    // Only populated while the property form is previewing a change.
    mutable std::array<std::shared_ptr<EditCache>,4> editViews;
    ViewBvh index;
};
} // namespace gams
