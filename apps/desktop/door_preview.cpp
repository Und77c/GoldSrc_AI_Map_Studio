#include "door_preview.h"
#include "editor_render.h"
#include <QQuaternion>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <vector>

namespace gams {
namespace {
constexpr int previewLimit = 32;

struct GridPath {
    using Point = std::array<float,3>;
    std::vector<std::pair<Point,Point>> edges;
    Point displacement{};
    std::array<float,2> pivot{};
    int axis{-1};
    bool twoWay{}, startOpen{};
    auto operator<=>(const GridPath&) const = default;
};

// Match the projected shape as well as its motion. Equal bounding boxes alone
// would merge different panels, opposite slides or different hinge positions.
GridPath gridPath(const QList<QPair<QVector3D,QVector3D>>& edges, const DoorMotion& motion,
                  bool startOpen, int h, int v) {
    GridPath key;
    key.startOpen = startOpen;
    const int depth = 3-h-v;
    const auto offset = motion.direction*motion.travel;
    if (motion.hinge) {
        key.axis = motion.axis;
        key.twoWay = motion.twoWay && !startOpen;
        key.pivot = {(*motion.hinge)[h],(*motion.hinge)[v]};
        key.displacement = {offset.x(),offset.y(),offset.z()};
    } else {
        // Only the sign of an axial slide appears in the dot/cross marker.
        const bool axial = offset[h]==0 && offset[v]==0;
        key.displacement = {offset[h],offset[v],axial ? std::copysign(1.f,offset[depth]) : 0.f};
    }
    auto point = [&](QVector3D p) -> GridPath::Point {
        // Rotation around an in-plane axis can bring depth into view.
        const float relative = motion.hinge && motion.axis!=depth ? p[depth]-(*motion.hinge)[depth] : 0.f;
        return {p[h],p[v],relative};
    };
    key.edges.reserve(edges.size());
    for (const auto& [a,b] : edges) {
        auto from = point(a), to = point(b);
        if (from==to) continue;
        if (to<from) std::swap(from,to);
        key.edges.emplace_back(from,to);
    }
    std::sort(key.edges.begin(),key.edges.end());
    key.edges.erase(std::unique(key.edges.begin(),key.edges.end()),key.edges.end());
    return key;
}
struct Projection {
    QSize size;
    int h, v, hidden;
    QVector3D center;
    float scale, yaw, pitch, farClip;
    bool operator==(const Projection&) const = default;
};
} // namespace

struct DoorPreviews::Layer {
    QSize size;
    QImage pixels;
    // Keep at most 16 MiB of transparent guide pixels per projection. Large
    // canvases and custom painter transforms can still reuse the geometry.
    bool draw(QPainter& p, const Guides& guides) {
        const auto transform = p.deviceTransform();
        const auto ratio = transform.m11();
        if (transform.type()>QTransform::TxScale || ratio<=0 || ratio!=transform.m22() ||
            p.opacity()!=1 || p.compositionMode()!=QPainter::CompositionMode_SourceOver)
            return false;
        const QSize extent(qCeil(size.width()*ratio),qCeil(size.height()*ratio));
        if (qint64(extent.width())*extent.height()>4*1024*1024) return false;
        if (pixels.size()!=extent || pixels.devicePixelRatio()!=ratio) {
            pixels = QImage(extent,QImage::Format_ARGB32_Premultiplied);
            if (pixels.isNull()) return false;
            pixels.setDevicePixelRatio(ratio);
            pixels.fill(Qt::transparent);
            QPainter painter(&pixels);
            painter.setRenderHint(QPainter::Antialiasing);
            guides.draw(painter,false);
        }
        p.drawImage(QPointF(),pixels);
        return true;
    }
};

struct DoorPreviews::EditCache {
    Projection projection;
    std::map<GridPath,int> paths;
    std::vector<Guides> neighbors;
    int omitted{-1};
    Guides combined;
    std::shared_ptr<Layer> layer;

    // The edited door takes one slot. If it coincides with a 2D neighbor,
    // remove that neighbor instead of dropping the last distinct path.
    void compose(Frame& frame, int skip) {
        if (skip!=omitted) {
            omitted = skip;
            combined = {};
            for (int i=0; i<int(neighbors.size()); ++i) {
                if (i==skip) continue;
                const auto& g = neighbors[i];
                combined.start += g.start;
                combined.end += g.end;
                combined.path += g.path;
                combined.arrows += g.arrows;
                combined.axial += g.axial;
            }
            layer = std::make_shared<Layer>();
            layer->size = projection.size;
        }
        frame.nearby = combined;
        frame.layer = layer;
    }
};

void DoorPreviews::rebuild(const MapDraft& draft, const BrushScene& scene) {
    pending.reset();
    editViews = {};
    doors.clear();
    doorIndex.clear();
    QHash<int,QList<const SceneBrush*>> panels;
    for (auto it=scene.entityLabels.cbegin(); it!=scene.entityLabels.cend(); ++it) {
        if (!it->startsWith("func_door",Qt::CaseInsensitive)) continue;
        const auto type = draft.firstValue(it.key(),"classname").toLower();
        if (type=="func_door" || type=="func_door_rotating") panels.insert(it.key(),{});
    }
    if (!panels.isEmpty()) {
        for (const auto& brush : scene.brushes) {
            auto it = panels.find(brush.entity);
            if (it!=panels.end()) it->append(&brush);
        }
    }
    for (auto it=panels.cbegin(); it!=panels.cend(); ++it) {
        const int id = it.key(), row = draft.rowOfEntity(id);
        // A partially hidden compound door would have a different width or hinge.
        if (row<0 || it->isEmpty() || it->size()!=draft.document().entities().at(row).brushes.size()) continue;
        const bool rotating = draft.firstValue(id,"classname").compare("func_door_rotating",Qt::CaseInsensitive)==0;
        const int flags = draft.firstValue(id,"spawnflags").toInt();
        Door door;
        door.id = id;
        door.startOpen = flags & 1;
        door.rotating = rotating;
        for (const auto* panel : *it) {
            door.members.append(panel->index);
            if (rotating && isDoorOrigin(*panel)) {
                if (!door.originBrush) door.originBrush = (panel->low+panel->high)*.5f;
                continue;
            }
            door.groups |= panel->displayGroups;
            const ViewBounds box{panel->low,panel->high};
            if (door.edges.isEmpty()) door.box = box;
            else door.box.include(box);
            // Adjacent faces wind in opposite directions along the shared edge.
            for (const auto& face : panel->faces) {
                for (qsizetype i=0; i<face.vertices.size(); ++i) {
                    const auto a = face.vertices[i], b = face.vertices[(i+1)%face.vertices.size()];
                    if (std::tuple(a.x(),a.y(),a.z()) < std::tuple(b.x(),b.y(),b.z()))
                        door.edges.append({a,b});
                }
            }
        }
        if (door.edges.isEmpty()) continue;
        door.motion = doorMotion(draft,id,rotating,flags,door.box.lo,door.box.hi,door.originBrush);
        // Keep stationary panels indexed so editing a zero travel can reveal a path.
        doorIndex.insert(id,int(doors.size()));
        doors.append(std::move(door));
    }
    index.build(int(doors.size()),[&](int i) { return doors.at(i).box; });
}

bool DoorPreviews::preview(int id, const DoorFields* fields) {
    if (!fields) {
        if (!pending || pending->id!=id) return false;
        pending.reset();
        editViews = {};
        return true;
    }
    const Door* source = nullptr;
    if (pending && pending->id==id) {
        source = &*pending;
    } else {
        const int row = doorIndex.value(id,-1);
        if (row<0) return false;
        source = &doors.at(row);
    }
    const auto motion = doorMotion(*fields,source->rotating,source->box.lo,source->box.hi,source->originBrush);
    const bool startOpen = fields->flags & 1;
    if (source->motion==motion && source->startOpen==startOpen) return false;
    if (!pending || pending->id!=id) {
        editViews = {};
        pending = *source; // Edges and brush IDs stay shared.
    }
    pending->motion = motion;
    pending->startOpen = startOpen;
    return true;
}

DoorPreviews::Frame DoorPreviews::project(const View& view, const BrushKeys& selection, int hidden) const {
    Frame frame;
    const auto* camera = view.camera;
    if (view.selectedOnly && selection.isEmpty()) return frame;
    if (doors.isEmpty() || view.size.isEmpty() || (!camera && view.scale<.125f)) return frame;
    const auto h = view.horizontal, v = view.vertical;
    const QPointF center(view.size.width()*.5,view.size.height()*.5);
    const QRectF viewport(QPointF(),view.size);
    auto screen = [&](QVector3D p) {
        p -= view.center;
        return center+QPointF(p[h]*view.scale,-p[v]*view.scale);
    };
    std::optional<ViewFrustum> frustum;
    QVector3D forward;
    if (camera) {
        forward = camera->forward();
        const auto r = camera->right();
        auto row = [&](QVector3D axis) { return QVector4D(axis,-QVector3D::dotProduct(axis,camera->eye)); };
        QMatrix4x4 matrix;
        matrix.setRow(0,row(r));
        matrix.setRow(1,row(QVector3D::crossProduct(r,forward)));
        matrix.setRow(2,row(forward));
        const float lens = camera->focalRatio*2;
        frustum.emplace(matrix,lens,lens*view.size.width()/view.size.height(),camera->farClip);
    }
    const auto distanceSquared = [&](const ViewBounds& box) {
        if (!camera) {
            const auto delta = (box.lo+box.hi)*.5f-view.center;
            return delta[h]*delta[h]+delta[v]*delta[v];
        }
        QVector3D closest;
        for (int k=0; k<3; ++k) closest[k] = std::clamp(camera->eye[k],box.lo[k],box.hi[k]);
        return (closest-camera->eye).lengthSquared();
    };
    const auto visible = [&](const ViewBounds& box) {
        if (!camera) {
            const auto rect = QRectF(screen(box.lo),screen(box.hi)).normalized();
            return rect.intersects(viewport) && std::max(rect.width(),rect.height())>=16;
        }
        return distanceSquared(box)<=1024.f*1024.f && (*frustum)(box);
    };
    auto line = [&](QVector3D a,QVector3D b) -> std::optional<QLineF> {
        if (camera) return projectSegment(a,b,*camera,view.size);
        return QLineF(screen(a),screen(b));
    };
    auto projectDoor = [&](const Door& door, bool selected, Guides& guides) {
        auto& authored = door.startOpen ? guides.end : guides.start;
        auto& other = door.startOpen ? guides.start : guides.end;
        const auto& motion = door.motion;
        const auto mid = (door.box.lo+door.box.hi)*.5f;
        for (const auto& [a,b] : door.edges)
            if (auto segment = line(a,b)) authored.append(*segment);
        auto route = [&](QVector3D a,QVector3D b,bool arrow) {
            if (door.startOpen) std::swap(a,b);
            auto segment = line(a,b);
            if (!segment) return;
            // projectSegment clips in increasing depth order. Restore the authored direction.
            if (camera && QVector3D::dotProduct(a-camera->eye,forward)>QVector3D::dotProduct(b-camera->eye,forward))
                *segment = QLineF(segment->p2(),segment->p1());
            const auto length = segment->length();
            if (!motion.hinge && length<.01 && !camera) {
                // A dot comes out of the plane, a cross travels into it.
                QVector3D right, up;
                right[h] = up[v] = 1;
                const auto normal = QVector3D::crossProduct(right,up);
                guides.axial.append({segment->p1(),QVector3D::dotProduct(normal,b-a)>0});
                return;
            }
            guides.path.append(*segment);
            if (!arrow || length<.01) return;
            const auto along = (segment->p2()-segment->p1())/length;
            const auto side = QPointF(-along.y(),along.x());
            const auto tip = segment->p2();
            const auto base = tip-along*(selected ? 10. : 7.);
            guides.arrows.append(QPolygonF{tip,base+side*4,base-side*4});
        };
        if (!motion.hinge) {
            const auto offset = motion.direction*motion.travel;
            for (const auto& [a,b] : door.edges)
                if (auto segment = line(a+offset,b+offset)) other.append(*segment);
            route(mid,mid+offset,true);
            return;
        }
        const auto hinge = *motion.hinge;
        // Trace a point near the free edge, even for a centre-pivot door.
        auto radial = mid-hinge;
        radial[motion.axis] = 0;
        if (radial.lengthSquared()<.01f) {
            radial = door.box.hi-mid;
            radial[motion.axis] = 0;
        } else {
            const auto half = door.box.hi-mid;
            const auto unit = radial.normalized();
            float reach = half.length();
            for (int k=0;k<3;++k)
                if (unit[k]!=0) reach = std::min(reach,half[k]/std::abs(unit[k]));
            radial += unit*reach;
        }
        const int swings = motion.twoWay && !door.startOpen ? 2 : 1;
        for (int swing=0; swing<swings; ++swing) {
            const auto axis = swing ? -motion.direction : motion.direction;
            const float degrees = std::fmod(motion.travel,360.f);
            const auto rotation = QQuaternion::fromAxisAndAngle(axis,degrees);
            auto moved = [&](QVector3D p) { return hinge+rotation.rotatedVector(p-hinge); };
            for (const auto& [a,b] : door.edges)
                if (auto segment = line(moved(a),moved(b))) other.append(*segment);
            const float sweep = degrees>0 ? degrees : 360.f;
            const int steps = int(std::ceil(sweep/7.5f));
            auto from = hinge+radial;
            for (int j=1; j<=steps; ++j) {
                const auto to = hinge+QQuaternion::fromAxisAndAngle(axis,sweep*j/steps).rotatedVector(radial);
                route(from,to,door.startOpen ? j==1 : j==steps);
                from = to;
            }
        }
    };
    auto active = [&](const Door& door) {
        const auto travel = door.motion.travel;
        return !(door.groups & hidden) && travel>0 && std::isfinite(travel) &&
               (door.rotating || travel<=131070.f);
    };
    // The normal projection path retains full multi-selection ordering.
    // In a single-door edit, rank the unchanging neighbors once per view.
    EditCache* cache = nullptr;
    auto finishEdit = [&] {
        int skip = previewLimit;
        if (active(*pending) && visible(pending->box)) {
            skip = previewLimit-1;
            if (!camera) {
                const auto key = gridPath(pending->edges,pending->motion,pending->startOpen,h,v);
                if (const auto it=cache->paths.find(key); it!=cache->paths.end()) skip=it->second;
            }
            projectDoor(*pending,true,frame.selected);
        }
        cache->compose(frame,skip);
    };
    if (!view.selectedOnly && pending && std::all_of(selection.cbegin(),selection.cend(),
                               [&](const auto& key) { return key.first==pending->id; })) {
        auto& slot = editViews[camera ? 3 : 3-h-v];
        const Projection key{view.size,h,v,hidden,camera ? camera->eye : view.center,
            camera ? camera->focalRatio : view.scale,camera ? camera->yaw : 0,
            camera ? camera->pitch : 0,camera ? camera->farClip : 0};
        if (slot && slot->projection==key) {
            cache = slot.get();
            finishEdit();
            return frame;
        }
        slot = std::make_shared<EditCache>();
        cache = slot.get();
        cache->projection = key;
    }
    // Cull whole branches before ranking. Never project edges or tessellate
    // arcs for a door outside the view or beyond the preview budget.
    struct Candidate {
        const Door* door;
        float distance;
        bool selected;
    };
    std::vector<Candidate> candidates;
    const auto visit = [&](int i) {
        const bool editing = pending && pending->id==doors.at(i).id;
        const auto& door = editing ? *pending : doors.at(i);
        if ((editing && cache) || !active(door)) return;
        const bool selected = (!view.selectedOnly && editing) || std::any_of(door.members.cbegin(),door.members.cend(),
            [&](int member) { return selection.contains({door.id,member}); });
        if (view.selectedOnly && !selected) return;
        candidates.push_back({&door,distanceSquared(door.box),selected});
    };
    if (view.selectedOnly && selection.size()<doors.size()) {
        // Point picks and ordinary single-brush selections need no scene scan.
        QSet<int> visited;
        for (const auto& key : selection) {
            const int i = doorIndex.value(key.first,-1);
            if (i<0 || visited.contains(i)) continue;
            visited.insert(i);
            if (visible(doors.at(i).box)) visit(i);
        }
    } else index.query(visible,visit);
    auto later = [](const Candidate& a,const Candidate& b) {
        if (a.selected!=b.selected) return !a.selected;
        if (a.distance!=b.distance) return a.distance>b.distance;
        return a.door->id>b.door->id;
    };
    std::make_heap(candidates.begin(),candidates.end(),later);
    std::set<GridPath> drawn;
    int count = 0;
    while (!candidates.empty() && count<previewLimit) {
        std::pop_heap(candidates.begin(),candidates.end(),later);
        const auto& door = *candidates.back().door;
        const bool selected = candidates.back().selected;
        candidates.pop_back();
        if (!camera) {
            auto key = gridPath(door.edges,door.motion,door.startOpen,h,v);
            if (cache) {
                if (!cache->paths.emplace(std::move(key),count).second) continue;
            } else if (!drawn.insert(std::move(key)).second) continue;
        }
        ++count;
        auto& guides = cache ? cache->neighbors.emplace_back() : selected ? frame.selected : frame.nearby;
        projectDoor(door,selected,guides);
    }
    if (cache) finishEdit();
    return frame;
}

void DoorPreviews::Guides::draw(QPainter& p, bool selected) const {
    const QColor from(54,224,240,selected ? 255 : 105), to(255,183,60,selected ? 255 : 135);
    p.setPen(QPen(from,selected ? 1.8 : 1.));
    p.drawLines(start);
    p.setPen(QPen(to,selected ? 1.8 : 1.,Qt::DashLine));
    p.drawLines(end);
    p.setPen(QPen(to,selected ? 2.4 : 1.5,Qt::SolidLine,Qt::RoundCap));
    p.drawLines(path);
    p.setBrush(to);
    p.setPen(Qt::NoPen);
    for (const auto& arrow : arrows) p.drawPolygon(arrow);
    for (const auto& [at,toward] : axial) {
        p.setBrush(QColor(19,30,40,210));
        p.setPen(QPen(to,1.6));
        p.drawEllipse(at,7.,7.);
        if (toward) {
            p.setBrush(to);
            p.drawEllipse(at,1.5,1.5);
        } else {
            p.drawLine(at-QPointF(3,3),at+QPointF(3,3));
            p.drawLine(at-QPointF(3,-3),at+QPointF(3,-3));
        }
    }
}

void DoorPreviews::Frame::draw(QPainter& p) const {
    if (empty()) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (!layer || (nearby.start.isEmpty() && nearby.end.isEmpty()) || !layer->draw(p,nearby))
        nearby.draw(p,false);
    selected.draw(p,true);
    p.restore();
}
} // namespace gams
