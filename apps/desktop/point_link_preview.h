#pragma once
#include "editor_render.h"
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QPainter>
#include <QTimer>
#include <QWidget>
#include <QtConcurrentRun>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace gams {
// Preserve MAP order for coincident picks. All panes use the same immutable
// partition until the tool closes, the selection changes or the scene changes.
struct PointLinkSet {
    struct Row { QVector3D low, high; int index; bool transparent; };
    QList<SceneBrush> brushes;
    BrushKeys keys;
    int hidden;
    QList<Row> selected, targets;
    PointLinkSet(const QList<SceneBrush>& scene, const BrushKeys& selection, int mask)
        : brushes(scene), keys(selection), hidden(mask) {
        selected.reserve(selection.size());
        for (int i=0;i<scene.size();++i) {
            const auto& b=scene[i];
            if (b.displayGroups & mask) continue;
            auto& rows=keys.contains({b.entity,b.index}) ? selected : targets;
            rows.append({b.low,b.high,i,b.renderMode && !b.renderAmount});
        }
    }
};

// Value-only copy of the projection. No editor, GPU or QWidget access from paint jobs.
struct PointLinkProjection {
    QSize size;
    qreal ratio;
    int h,v;
    float scale;
    QVector3D center,eye;
    float yaw,pitch,focal,farClip;
    bool perspective,opacity;
    bool operator==(const PointLinkProjection&) const = default;
    QPointF grid(QVector3D a) const {
        return {size.width()*.5+(a[h]-center[h])*scale,size.height()*.5-(a[v]-center[v])*scale};
    }
    EditorCamera camera() const {
        EditorCamera c;
        c.eye=eye; c.yaw=yaw; c.pitch=pitch; c.focalRatio=focal; c.farClip=farClip;
        return c;
    }
    bool visible(const PointLinkSet::Row& row) const { return !(perspective && opacity && row.transparent); }
};

namespace pointLink {
enum class Kind { Start, Target, Move };
inline const QColor blue("#47baff"), green("#54ef9a");
struct Layer {
    std::shared_ptr<const PointLinkSet> data;
    PointLinkProjection view;
    Kind kind;
    QVector3D delta;
    bool operator==(const Layer&) const = default;
    const QList<PointLinkSet::Row>& rows() const { return kind==Kind::Target ? data->targets : data->selected; }
    // The private movement layer contains only green ink. Dense terrain can
    // cover the same pixel hundreds of times. Skip a face only if its entire
    // footprint, including the antialiased stroke, is already opaque.
    bool covered(const QImage& image,const QPolygonF& polygon) const {
        const auto rect=polygon.boundingRect().adjusted(-1.5,-1.5,1.5,1.5)
            .intersected(QRectF(QPointF{},view.size));
        if (rect.isEmpty()) return true;
        if (rect.width()*rect.height()>4096) return false;
        const int left=std::max(0,qFloor(rect.left()*view.ratio));
        const int right=std::min(image.width(),qCeil(rect.right()*view.ratio));
        const int bottom=std::min(image.height(),qCeil(rect.bottom()*view.ratio));
        for (int y=std::max(0,qFloor(rect.top()*view.ratio));y<bottom;++y) {
            const auto* row=reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x=left;x<right;++x) if (qAlpha(row[x])!=255) return false;
        }
        return true;
    }
    // Tiny faces dominate a zoomed-out selection. On the private green layer
    // compute the coverage of a 1.5 px stroke directly from the closed path.
    // Keep one fill per face, even for overlapping or reversed projections.
    bool smallFace(QImage& image,const QPolygonF& polygon) const {
        const auto n=polygon.size();
        if (n<3) return true;
        if (n>16 || view.ratio<1) return false;
        const auto box=polygon.boundingRect();
        const float ratio=float(view.ratio), radius=.75f*ratio+.5f;
        if (box.width()*ratio>24 || box.height()*ratio>24 ||
            box.width()*box.height()*ratio*ratio>160) return false;
        const auto rect=QRectF(box.topLeft()*ratio,box.bottomRight()*ratio)
            .adjusted(-radius,-radius,radius,radius).intersected(QRectF(image.rect()));
        if (rect.isEmpty()) return true;
        const auto pixels=rect.toAlignedRect().intersected(image.rect());
        struct Edge { float x,y,dx,dy,inv; };
        Edge edges[16];
        auto prev=polygon.last()*ratio;
        for (int i=0;i<n;++i) {
            const auto next=polygon[i]*ratio;
            const float dx=float(next.x()-prev.x()),dy=float(next.y()-prev.y());
            const float len=dx*dx+dy*dy;
            edges[i]={float(prev.x()),float(prev.y()),dx,dy,len>1.e-12f ? 1/len : 0};
            prev=next;
        }
        static const auto ink=[]{
            std::array<QRgb,256> colors;
            for (int a=0;a<256;++a) colors[a]=qPremultiply(qRgba(84,239,154,a));
            return colors;
        }();
        for (int y=pixels.top();y<=pixels.bottom();++y) {
            auto* line=reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x=pixels.left();x<=pixels.right();++x) {
                const int alpha=qAlpha(line[x]);
                if (alpha==255) continue;
                float distance=radius*radius;
                bool inside=false;
                for (int i=0;i<n;++i) {
                    const auto& e=edges[i];
                    const float u=x+.5f-e.x,v=y+.5f-e.y;
                    if ((v<0)!=(v<e.dy) && ((v*e.dx>u*e.dy)==(e.dy>0))) inside=!inside;
                    const float t=std::clamp((u*e.dx+v*e.dy)*e.inv,0.f,1.f);
                    const float a=u-e.dx*t,b=v-e.dy*t;
                    distance=std::min(distance,a*a+b*b);
                    if (distance<=(radius-1)*(radius-1)) break;
                }
                const int fill=inside ? 38 : 0;
                const int coverage=fill+qRound((255-fill)*std::clamp(radius-std::sqrt(distance),0.f,1.f));
                if (coverage) line[x]=ink[alpha+((255-alpha)*coverage+127)/255];
            }
        }
        return true;
    }
    void draw(QPainter& p, const std::atomic_bool* stop=nullptr, int stride=1,QImage* image=nullptr) const {
        const auto camera=view.camera();
        const auto f=camera.forward(), r=camera.right(), up=QVector3D::crossProduct(r,f);
        const auto area=QRectF(QPointF{},view.size).adjusted(-4,-4,4,4);
        const bool move=kind==Kind::Move;
        QSet<QPair<int,int>> marked;
        p.setRenderHint(QPainter::Antialiasing);
        if (move) {
            p.setPen(QPen(green,1.5));
            p.setBrush(QColor(84,239,154,38));
        } else {
            p.setPen(QPen(QColor("#102538"),1.25));
            p.setBrush(kind==Kind::Start ? blue : green);
        }
        const auto& items=rows();
        QPolygonF polygon;
        for (qsizetype i=0;i<items.size();i+=stride) {
            if (stop && stop->load(std::memory_order_relaxed)) return;
            const auto& row=items[i];
            if (!view.visible(row)) continue;
            if (!view.perspective && !area.intersects(QRectF(view.grid(row.low+delta),view.grid(row.high+delta)).normalized())) continue;
            for (const auto& face : data->brushes.at(row.index).faces) {
                if (move) {
                    polygon.resize(face.vertices.size());
                    bool clip=false;
                    int j=0;
                    for (auto vertex : face.vertices) {
                        vertex+=delta;
                        if (!view.perspective) {
                            polygon[j++]=view.grid(vertex);
                            continue;
                        }
                        const auto a=vertex-view.eye;
                        const float z=QVector3D::dotProduct(a,f);
                        if (z<1 || (view.farClip>0 && z>view.farClip)) {
                            clip=true;
                            break;
                        }
                        const float k=view.size.width()*view.focal/z;
                        polygon[j++]={view.size.width()*.5+QVector3D::dotProduct(a,r)*k,
                                      view.size.height()*.5-QVector3D::dotProduct(a,up)*k};
                    }
                    if (clip) {
                        auto moved=face.vertices;
                        for (auto& corner : moved) corner+=delta;
                        polygon=projectPolygon(moved,camera,view.size);
                    }
                    if (image && items.size()>=1024 && smallFace(*image,polygon)) continue;
                    if (!image || !covered(*image,polygon)) p.drawPolygon(polygon);
                    continue;
                }
                for (auto vertex : face.vertices) {
                    QPointF xy;
                    if (view.perspective) {
                        const auto a=vertex-view.eye;
                        const float z=QVector3D::dotProduct(a,f);
                        if (z<1 || (view.farClip>0 && z>view.farClip)) continue;
                        const float k=view.size.width()*view.focal/z;
                        xy={view.size.width()*.5+QVector3D::dotProduct(a,r)*k,
                            view.size.height()*.5-QVector3D::dotProduct(a,up)*k};
                    } else xy=view.grid(vertex);
                    if (!area.contains(xy)) continue;
                    const auto count=marked.size();
                    marked.insert({qRound(xy.x()/6),qRound(xy.y()/6)});
                    if (count==marked.size()) continue;
                    if (kind==Kind::Target) p.drawRect(QRectF(xy-QPointF(3.5,3.5),QSizeF(7,7)));
                    else p.drawEllipse(xy,4,4);
                }
            }
        }
    }
    // During motion cover every brush, including disjoint parts. Record four
    // signed corners per rectangle, then accumulate coverage once per pixel.
    // Thousands of overlapping solids in a side projection cost no extra fills.
    QImage overview(QRgb color=qPremultiply(qRgba(84,239,154,140))) const {
        // The live mask only needs logical resolution. Detail uses device pixels.
        const auto ratio=std::min(1.,view.ratio);
        QImage image(view.size*ratio,QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) return {};
        image.setDevicePixelRatio(ratio);
        image.fill(Qt::transparent);
        auto* pixels=reinterpret_cast<QRgb*>(image.bits());
        const int w=image.width(), h=image.height();
        const int pitch=w+1;
        std::vector<int> coverage((w+1)*(h+1));
        const auto camera=view.camera();
        const auto f=camera.forward(), r=camera.right(), up=QVector3D::crossProduct(r,f);
        auto absAxes=[](QVector3D a){return QVector3D(std::abs(a.x()),std::abs(a.y()),std::abs(a.z()));};
        const auto ar=absAxes(r), au=absAxes(up), af=absAxes(f);
        auto fill=[&](float x0,float y0,float x1,float y1) {
            if (!(x0<w && y0<h && x1>0 && y1>0)) return;
            const int left=int(std::max(0.f,x0)), right=int(std::min(float(w),x1+1));
            const int top=int(std::max(0.f,y0))*pitch, bottom=int(std::min(float(h),y1+1))*pitch;
            ++coverage[top+left];
            --coverage[top+right];
            --coverage[bottom+left];
            ++coverage[bottom+right];
        };
        const float scale=view.scale*float(ratio);
        const auto origin=view.center-delta;
        for (const auto& row : rows()) {
            if (!view.perspective) {
                fill(w*.5f+(row.low[view.h]-origin[view.h])*scale,h*.5f-(row.high[view.v]-origin[view.v])*scale,
                     w*.5f+(row.high[view.h]-origin[view.h])*scale,h*.5f-(row.low[view.v]-origin[view.v])*scale);
                continue;
            }
            if (!view.visible(row)) continue;
            const auto mid=(row.low+row.high)*.5f;
            const auto a=mid+delta-view.eye, half=row.high-mid;
            const auto z=QVector3D::dotProduct(a,f), dz=QVector3D::dotProduct(half,af);
            if (z+dz<1 || (view.farClip>0 && z-dz>view.farClip)) continue;
            const float k=w*view.focal/std::max(1.f,z);
            const float x=QVector3D::dotProduct(a,r)*k, y=-QVector3D::dotProduct(a,up)*k;
            const float dx=QVector3D::dotProduct(half,ar)*k, dy=QVector3D::dotProduct(half,au)*k;
            fill(w*.5f+x-dx,h*.5f+y-dy,w*.5f+x+dx,h*.5f+y+dy);
        }
        for (int y=0;y<h;++y) {
            int sum=0;
            auto* row=coverage.data()+y*pitch;
            for (int x=0;x<w;++x) {
                sum+=row[x];
                row[x+pitch]+=row[x];
                pixels[y*w+x]=sum ? color : 0;
            }
        }
        return image;
    }
};

class Preview {
    struct Job {
        Layer layer;
        std::shared_ptr<std::atomic_bool> stop=std::make_shared<std::atomic_bool>(false);
        QImage quick, detail;
        ~Job() { stop->store(true,std::memory_order_relaxed); }
    };
    std::shared_ptr<Job> current;
  public:
    void clear() { current.reset(); }
    bool detailed() const { return current && !current->detail.isNull(); }
    void paint(QWidget* pane,QPainter& p,Layer layer) {
        // Bound per-pane allocations on very large or high-DPI desktops.
        const double pixels=double(layer.view.size.width())*layer.view.size.height();
        if (pixels<=0) return;
        layer.view.ratio=std::min(layer.view.ratio,std::sqrt((4.*1024*1024)/pixels));
        if (current && current->layer!=layer) clear();
        if (layer.rows().size()<128) {
            layer.draw(p);
            return;
        }
        if (!current) {
            current=std::make_shared<Job>();
            current->layer=layer;
            const bool moving=layer.kind==Kind::Move;
            if (moving) current->quick=layer.overview();
            // Only a settled projection needs a full image. Changing target,
            // navigating, or leaving the tool cancels the old job and its upload.
            QTimer::singleShot(moving ? 80 : 0,pane,[pane,weak=std::weak_ptr(current)] {
                const auto job=weak.lock();
                if (!job) return;
                auto* watcher=new QFutureWatcher<QImage>(pane);
                QObject::connect(watcher,&QFutureWatcherBase::finished,pane,[weak,pane,watcher] {
                    watcher->deleteLater();
                    if (auto ready=weak.lock()) {
                        ready->detail=watcher->result();
                        if (!ready->detail.isNull()) ready->quick={};
                        pane->update();
                    }
                });
                watcher->setFuture(QtConcurrent::run([layer=job->layer,stop=job->stop] {
                    QElapsedTimer timer;
                    timer.start();
                    QImage image(layer.view.size*layer.view.ratio,QImage::Format_ARGB32_Premultiplied);
                    if (image.isNull() || stop->load()) return QImage{};
                    image.setDevicePixelRatio(layer.view.ratio);
                    image.fill(Qt::transparent);
                    QPainter painter(&image);
                    layer.draw(painter,stop.get(),1,&image);
                    painter.end();
                    if (!stop->load() && layer.kind==Kind::Move && qEnvironmentVariableIsSet("GAMS_VIEW_TRACE"))
                        qInfo("alignment pane=%d%d perspective=%d ms=%lld",layer.view.h,layer.view.v,
                              int(layer.view.perspective),timer.elapsed());
                    return image;
                }));
            });
        }
        if (!current->detail.isNull()) p.drawImage(QPoint(),current->detail);
        else if (!current->quick.isNull()) p.drawImage(QPoint(),current->quick);
        else layer.draw(p,nullptr,1+int(layer.rows().size()/64));
    }
};
} // namespace pointLink
} // namespace gams
