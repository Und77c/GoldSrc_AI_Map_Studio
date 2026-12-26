#include "bsp_view.h"
#include "user_preferences.h"
#include <QBackingStore>
#include <QWindow>
#include "core/bsp_core/visibility.h"
#include "bsp_assets.h"
#include "view_profiler.h"
#include "qa_trace.h"
#include "core/bsp_core/bsp.h"
#include "bsp_targets.h"
#include "ui_language.h"
#include "viewport_layout.h"
#include <QApplication>
#include <QKeyEvent>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace gams {
BspFrameRate::BspFrameRate(QWidget* parent) : QLabel(parent) {
    setObjectName("bspFrameRate");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    setText(QStringLiteral("9999 FPS"));
    setFixedWidth(sizeHint().width() + 6);
    hide();
    if (qobject_cast<QMenuBar*>(parent))
        parent->installEventFilter(this);
    connect(&sample, &QTimer::timeout, this, [this] {
        if (!source) {
            track(nullptr);
            return;
        }
        const auto now = source->renderedFrames();
        const auto ms = elapsed.restart();
        if (ms > 0)
            setText(QStringLiteral("%1 FPS").arg(qRound((now - previous) * 1000. / ms)));
        previous = now;
        alignInMenu();
    });
}

void BspFrameRate::track(BspView* view) {
    source = view;
    sample.stop();
    setVisible(view != nullptr);
    if (!view)
        return;
    setText(QStringLiteral("— FPS"));
    alignInMenu();
    previous = view->renderedFrames();
    elapsed.start();
    sample.start(500);
}

bool BspFrameRate::eventFilter(QObject* obj, QEvent* event) {
    if (obj == parentWidget() && source &&
        (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show))
        alignInMenu();
    return QLabel::eventFilter(obj, event);
}

void BspFrameRate::alignInMenu() {
    auto* bar = qobject_cast<QMenuBar*>(parentWidget());
    if (!bar)
        return;
    // Qt owns the MDI corner buttons. Leave them in place when maximizing a map.
    const auto* corner = bar->cornerWidget(Qt::TopRightCorner);
    const int right = corner && corner->isVisible() ? corner->x() : bar->width();
    setGeometry(right - width() - 8, 0, width(), bar->height());
}

void BspView::setPvs(bool enabled) {
    usePvs = enabled && hasPvs();
    update();
}
const BrushScene& BspView::visibleScene() const {
    if (!usePvs || scene.brushes.isEmpty() || scene.brushes.front().entity != 0) return scene;
    const int leaf = leafAtPoint(visibility.root,visibility.nodes.constData(),visibility.planes.constData(),camera.eye);
    // The BSP world and its VIS rows are immutable for the view lifetime.
    // Preserve implicit sharing so a return across a portal can reuse both
    // the filtered list and the corresponding resident geometry.
    if (cachedLeaf != leaf && previousLeaf==leaf) {
        std::swap(previousLeaf,cachedLeaf);
        std::swap(previousScene,filtered);
        previousMask.swap(faceMask);
    } else if (cachedLeaf != leaf) {
        // Take before inserting: a cache hit must survive any eviction.
        std::unique_ptr<LeafView> hit(recentLeaves.take(leaf));
        if (previousLeaf>=0 && !previousMask.isEmpty()) {
            const qsizetype bytes=previousMask.size()/8+1+
                previousScene.brushes.size()*sizeof(SceneBrush)+
                previousScene.brushes.constFirst().faces.size()*sizeof(BrushSurface);
            if (bytes<=recentLeaves.maxCost())
                recentLeaves.insert(previousLeaf,new LeafView{previousScene,previousMask},
                                    std::max<qsizetype>(bytes,1<<20));
        }
        previousLeaf = cachedLeaf;
        previousScene = filtered;
        previousMask = faceMask;
        cachedLeaf = leaf;
        if (hit) {
            filtered=std::move(hit->scene);
            faceMask=std::move(hit->mask);
            return filtered;
        }
        ++visBuilds;
        auto mask = visibility.world.visibility(leaf);
        const auto& faces = scene.brushes.front().faces;
        if (!mask.unavailable.isEmpty() || mask.faces.size() != faces.size() || !mask.faces.count(true)
            || !visibility.world.isWorldLeaf(leaf) || !mask.leaves.testBit(leaf-1)) {
            faceMask.clear();
            filtered = {};
        } else if (faceMask != mask.faces) {
            faceMask = std::move(mask.faces);
            filtered = scene;
            if (faceMask.count(false)==0) return filtered;
            auto& selected = filtered.brushes.front().faces;
            selected.clear();
            selected.reserve(faceMask.count(true));
            for (int i=0; i<faces.size(); ++i)
                if (faceMask.testBit(i)) selected.append(faces[i]);
        }
    }
    return faceMask.isEmpty() ? scene : filtered;
}
BspView::BspView(const BspSource& source, QWidget* parent)
    : QWidget(parent), cells(source.cells), scene(source.scene), visibility(source.visibility), textures(source.textures) {
    setObjectName("bspView");
    setAccessibleName(ViewportLayout::modeTitle(0));
    setProperty("viewMode", 0);
    setFocusPolicy(Qt::StrongFocus);
    setContextMenuPolicy(Qt::PreventContextMenu); // Decide between turning and a menu on release.
    directPresent=userPreferences::store().value("editor/render/directPresent",true).toBool();
    camera.largeCache = camera.cacheStaticBrushes = true;
    camera.filter = true;
    camera.entityOpacity = true;
    camera.transparentToolTextures = true;
    gpu.setBspMarkers(true);
    records = source.graph.value("records").toArray();
    connect(&animation, &QTimer::timeout, this, [this] {
        if (isVisible() && !timer.isActive())
            update();
    });
    activity.observe(this,[this] {
        if (activity.suspended()) stopMoving();
        configureAnimation();
    });
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(16);
    connect(&timer, &QTimer::timeout, this, &BspView::advance);
    setMinimumSize(320, 260);
    QVector3D low(32768, 32768, 32768), high = -low;
    auto include = [&](QVector3D p) {
        for (int i = 0; i < 3; ++i) {
            low[i] = std::min(low[i], p[i]);
            high[i] = std::max(high[i], p[i]);
        }
    };
    for (qsizetype i = 0; i < scene.brushes.size(); ++i) {
        const auto& b = scene.brushes.at(i);
        include(b.low);
        include(b.high);
        if (b.displayGroups & TriggerGroup) {
            if (!hasTriggers) triggerLow=triggerHigh=b.low;
            hasTriggers=true;
            auto extend=[&](QVector3D p) {
                for (int k=0;k<3;++k) {
                    triggerLow[k]=std::min(triggerLow[k],p[k]);
                    triggerHigh[k]=std::max(triggerHigh[k],p[k]);
                }
            };
            extend(b.low);
            extend(b.high);
            for (const auto& face : b.faces)
                for (auto p : face.vertices) extend(p);
        }
        if (b.entity > 0) {
            const auto classname = records.at(b.entity).toObject().value("classname").toString();
            Marker marker{(b.low + b.high) * .5f, (b.high - b.low).length(), classname};
            marker.brushIndex = i;
            marker.trigger = b.displayGroups & TriggerGroup;
            marker.boundsOnly = b.faces.isEmpty();
            if (marker.trigger) {
                const auto pairs = records.at(b.entity).toObject().value("pairs").toArray();
                for (const auto& entry : pairs) {
                    const auto pair = entry.toArray();
                    if (pair.at(0).toString() == "target")
                        marker.target = bspDisplayField(pair.at(1).toString());
                }
            }
            markers.insert(b.entity, marker);
        }
    }
    for (const auto& p : std::as_const(scene.points)) {
        include(p.position);
        markers.insert(p.entity, {p.position, 0, p.classname});
    }
    home = center = (low + high) * .5f;
    extent = std::max({256.f, high.x() - low.x(), high.y() - low.y(), high.z() - low.z()}) * 1.1f;
    buildLinks();
    locate(0);
}

void BspView::setAssets(std::shared_ptr<BspAssets> next) {
    resources = std::move(next);
    buildLinks();
    camera.models = &resources->models;
    camera.modelDistance = 0;
    animationClock.start();
    configureAnimation();
    update();
}
void BspView::configureAnimation() {
    if (resources && resources->animated && !activity.suspended())
        animation.start(activity.quiet() ? ViewportActivity::quietMs : 33);
    else
        animation.stop();
}
void BspView::setTriggersVisible(bool enabled) {
    if (showTriggers == enabled) return;
    showTriggers = enabled;
    buildLinks();
    labelRects.clear();
    fallbackHits.clear();
    update();
}
void BspView::setMaterials(BspTextures next) {
    textures = std::move(next);
    update();
}
void BspView::setTextured(bool enabled) {
    textured = enabled;
    if (flight)
        setFocus();
    update();
}
void BspView::setFreeFlight(bool enabled) {
    if (flight == enabled)
        return;
    stopMoving();
    flight = enabled;
    if (flight) {
        if (current > 0)
            locate(current);
        if (current <= 0) {
            for (const auto& point : std::as_const(scene.points)) {
                if (!isPlayerSpawn(point.classname))
                    continue;
                camera.eye = point.position + QVector3D(0, 0, 16);
                camera.pitch = 0;
                break;
            }
        }
        setFocus(Qt::OtherFocusReason);
    } else {
        locate(markers.contains(current) ? current : 0);
    }
    update();
}
void BspView::stopMoving() {
    timer.stop();
    keys.clear();
}
void BspView::setFlightSpeed(int unitsPerSecond) {
    flightSpeed = std::clamp(unitsPerSecond, minFlightSpeed, maxFlightSpeed);
}
void BspView::advance() {
    const auto elapsed = std::min<qint64>(clock.restart(), 100);
    const auto direction = camera.forward() * (keys.contains(Qt::Key_W) - keys.contains(Qt::Key_S)) +
                           camera.right() * (keys.contains(Qt::Key_D) - keys.contains(Qt::Key_A)) +
                           QVector3D(0, 0, keys.contains(Qt::Key_E) - keys.contains(Qt::Key_Q));
    if (!direction.isNull()) {
        const float speed = flightSpeed * (keys.contains(Qt::Key_Shift) ? 3.75f : 1.f);
        camera.eye += direction.normalized() * (speed * elapsed / 1000.f);
        update();
    }
}
void BspView::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_F3 && !e->modifiers()) {
        profiler = ViewProfiler::on(this);
        if (!profiler) profiler = new ViewProfiler(this);
        if (profiler->isVisible()) profiler->close();
        else { profiler->show(); update(); }
        return;
    }
    const auto key = e->key();
    const bool move = key==Qt::Key_W || key==Qt::Key_S || key==Qt::Key_A || key==Qt::Key_D ||
                      key==Qt::Key_Q || key==Qt::Key_E;
    if (hasFocus() && (move || (flight && key==Qt::Key_Shift)) &&
        !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        if (!e->isAutoRepeat()) {
            // Keyboard navigation starts in place. Explicit F5 still jumps to a spawn or selection.
            if (!flight) {
                flight = true;
                if (flightStarted) flightStarted();
            }
            if (e->modifiers().testFlag(Qt::ShiftModifier)) keys.insert(Qt::Key_Shift);
            keys.insert(key);
            if (move && !timer.isActive()) {
                // Keep keyboard flight responsive on high-refresh monitors without polling when idle.
                const auto hz = std::clamp(screen()->refreshRate(), 60., 240.);
                timer.setInterval(std::min(16, qRound(1000. / hz)));
                clock.start();
                timer.start();
            }
        }
        return;
    }
    QWidget::keyPressEvent(e);
}
void BspView::keyReleaseEvent(QKeyEvent* e) {
    if (keys.contains(e->key())) {
        if (!e->isAutoRepeat()) {
            advance();
            keys.remove(e->key());
            if (keys.isEmpty() || (keys.size()==1 && keys.contains(Qt::Key_Shift)))
                timer.stop();
        }
        return;
    }
    QWidget::keyReleaseEvent(e);
}
void BspView::focusOutEvent(QFocusEvent* e) {
    rightClickPending = false;
    stopMoving();
    QWidget::focusOutEvent(e);
}
void BspView::buildLinks() {
    EntityIndex index;
    QHash<int,QVector3D> positions;
    for (int row=1; row<records.size(); ++row) {
        const auto marker = markers.constFind(row);
        if (marker==markers.cend() || (marker->trigger && !showTriggers)) continue;
        const auto* box = resources && marker->brushIndex<0 ? resources->models.marker(row) : nullptr;
        positions.insert(row,box ? marker->position+box->center : marker->position);
        const auto pairs = records.at(row).toObject().value("pairs").toArray();
        for (int i=0; i<pairs.size(); ++i) {
            const auto pair = pairs.at(i).toArray();
            const auto key = pair.at(0).toString();
            const auto value = pair.at(1).toString();
            const auto target = bspTarget(marker->classname, key, value, resources ? &resources->catalog : nullptr);
            if (!target.definition.isEmpty()) index.definitions[target.definition].append({row,i});
            if (!target.reference.isEmpty()) index.references[target.reference].append({row,i});
        }
    }
    links.buildFocused(index,std::move(positions));
    refreshLinks();
}

void BspView::refreshLinks() {
    links.select(showLinks ? linkSelection : QSet<int>{},[this](int row) {
        const auto index = markers.constFind(row)->brushIndex;
        if (index<0) {
            const auto* box = resources ? resources->models.marker(row) : nullptr;
            return box ? box->half : QVector3D(pointCubeHalfSize,pointCubeHalfSize,pointCubeHalfSize);
        }
        const auto& b = scene.brushes.at(index);
        return (b.high-b.low)*.5f;
    });
}

void BspView::setTargetLinksVisible(bool enabled) {
    if (showLinks==enabled) return;
    showLinks = enabled;
    labelRects.clear();
    fallbackHits.clear();
    refreshLinks();
    update();
}

void BspView::select(int row, const QSet<int>& selected) {
    current = row;
    if (linkSelection!=selected) {
        linkSelection = selected;
        refreshLinks();
    }
    update();
}

bool BspView::locate(int row) {
    if (row == 0) {
        center = home;
        distance = extent * 1.5f;
    } else {
        auto it = markers.constFind(row);
        if (it == markers.cend())
            return false;
        center = it->position;
        // Frame the complete bounding sphere, including tall models in a wide view.
        const auto focal = width() * camera.focalRatio;
        const float ratio = 2.f * focal / std::max(1, std::min(width(), height()));
        distance = it->diameter > 0 ? std::max(72.f, .6f * it->diameter * std::hypot(1.f, ratio)) : 96.f;
    }
    stopMoving();
    camera.eye = center - camera.forward() * distance;
    if (row==current && linkSelection.contains(row)) update();
    else select(row);
    setFocus(Qt::OtherFocusReason);
    return true;
}

void BspView::setLabelsVisible(bool enabled) {
    showLabels = enabled;
    labelRects.clear();
    update();
}

void BspView::setLabelDistance(int units) {
    labelDistance = float(std::max(0, units));
    labelRects.clear();
    update();
}

QRect BspView::labelRect(int row) const { return labelRects.value(row); }

namespace {

bool inFront(float depth, float invScene) {
    return (depth - .125f) * invScene <= 1.f;
}

// A solid's center is normally behind its own front face. Check the actual visible
// fragment rather than allowing everything inside a potentially huge bounding box.
bool onBrush(const SceneBrush& brush, QVector3D p) {
    for (const auto& face : brush.faces) {
        if (std::abs(QVector3D::dotProduct(face.inward, p) - face.distance) > .125f)
            continue;
        bool inside = true;
        auto a = face.vertices.last();
        for (const auto& b : face.vertices) {
            const auto edge = b - a;
            if (QVector3D::dotProduct(QVector3D::crossProduct(edge, p - a), face.inward) < -.125f * edge.length()) {
                inside = false;
                break;
            }
            a = b;
        }
        if (inside)
            return true;
    }
    return false;
}

// projectSegment orders endpoints from near to far. Interpolate inverse depth along
// the screen-space line, clipping the iteration to the viewport even at the near plane.
void drawVisibleEdge(QPainter& painter, QLineF line, float za, float zb, const QList<float>& depth, QSize size) {
    const bool steep = std::abs(line.dy()) > std::abs(line.dx());
    const double start = steep ? line.y1() : line.x1();
    const double end = steep ? line.y2() : line.x2();
    const int limit = steep ? size.height() : size.width();
    double invA = 1. / std::max(1.f, std::min(za, zb));
    double invB = 1. / std::max(za, zb);
    if (start > end) {
        line = QLineF(line.p2(), line.p1());
        std::swap(invA, invB);
    }
    const double lo = std::min(start, end), hi = std::max(start, end);
    if (lo >= limit || hi < 0)
        return;
    const int first = int(std::max(0., lo)), last = int(std::min(double(limit - 1), hi));
    auto fraction = [&](double at) { return hi > lo ? std::clamp((at - lo) / (hi - lo), 0., 1.) : 0.; };
    int run = -1;
    for (int i = first; i <= last; ++i) {
        const double t = fraction(i + .5);
        const auto p = line.pointAt(t);
        const double minor = steep ? p.x() : p.y();
        bool visible = false;
        if (minor >= 0 && minor < (steep ? size.width() : size.height())) {
            const int x = steep ? int(minor) : i, y = steep ? i : int(minor);
            const double inv = std::lerp(invA, invB, t);
            visible = inv * (1. + .25 * inv) >= depth.at(y * size.width() + x);
        }
        if (visible && run < 0)
            run = i;
        if (run >= 0 && (!visible || i == last)) {
            painter.drawLine(line.pointAt(fraction(run)), line.pointAt(fraction(i + int(visible))));
            run = -1;
        }
    }
}
} // namespace

void BspView::drawTriggers(QPainter& painter) {
    fallbackHits.clear();
    if (!showTriggers || !hasTriggers)
        return;
    const auto& depth = gpu.overlayDepth();
    const auto forward = camera.forward();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    int edges = 0;
    for (const auto& b : std::as_const(scene.brushes)) {
        if (!(b.displayGroups & TriggerGroup))
            continue;
        const bool selected = b.entity == current;
        if (!selected && edges > 12000)
            continue;
        const bool estimate = b.faces.isEmpty();
        const QColor color = selected ? QColor("#ffe641") : QColor(255, 158, 67, 148);
        painter.setPen(QPen(color, selected ? 2.2 : 1., estimate ? Qt::DashLine : Qt::SolidLine));
        auto edge = [&](QVector3D a, QVector3D end) {
            ++edges;
            if (const auto line = projectSegment(a, end, camera, size()))
                drawVisibleEdge(painter, *line, QVector3D::dotProduct(a - camera.eye, forward),
                                QVector3D::dotProduct(end - camera.eye, forward), depth, size());
        };
        if (!estimate) {
            for (const auto& face : b.faces) {
                auto previous = face.vertices.last();
                for (const auto& vertex : face.vertices) {
                    edge(previous, vertex);
                    previous = vertex;
                }
                if (edges > 12000 && !selected)
                    break;
            }
        } else {
            // An unverified AABB is only a guide. Never use it as a clipboard brush.
            for (int mask = 0; mask < 8; ++mask) {
                QVector3D p = b.low;
                for (int axis = 0; axis < 3; ++axis)
                    if (mask & (1 << axis))
                        p[axis] = b.high[axis];
                for (int axis = 0; axis < 3; ++axis)
                    if (!(mask & (1 << axis))) {
                        auto tip = p;
                        tip[axis] = b.high[axis];
                        edge(p, tip);
                    }
            }
            const auto mid = (b.low + b.high) * .5f;
            if (auto pt = projectSegment(mid, mid, camera, size())) {
                const auto pixel = pt->p1().toPoint();
                if (!rect().contains(pixel) ||
                    !inFront(QVector3D::dotProduct(mid - camera.eye, forward),
                             depth.at(pixel.y() * width() + pixel.x())))
                    continue;
                const auto rect = QRectF(pt->p1() - QPointF(6, 6), QSizeF(12, 12));
                painter.fillRect(rect, color);
                fallbackHits.insert(b.entity, QPolygonF(rect));
            }
        }
    }
    painter.restore();
}

void BspView::drawHiddenEndpoint(QPainter& painter, const Candidate& item, QColor color) {
    const auto marker = markers.constFind(item.row);
    const auto* box = resources && marker->brushIndex<0 ? resources->models.marker(item.row) : nullptr;
    const auto anchor = box ? marker->position + box->center : marker->position;
    auto half = box ? box->half : QVector3D(pointCubeHalfSize,pointCubeHalfSize,pointCubeHalfSize);
    if (marker->brushIndex>=0) {
        const auto& brush = scene.brushes.at(marker->brushIndex);
        half = (brush.high-brush.low)*.5f;
    }
    painter.save();
    // Show bounds, not the surrounding wall or unrelated geometry. The small
    // central handle is the only extra pick area, even for a room-size trigger.
    if (fallbackHits.size()<128) {
        painter.setPen(QPen(color,1.5,marker->boundsOnly ? Qt::DashLine : Qt::SolidLine));
        for (int mask=0;mask<8;++mask) {
            auto p = anchor - half;
            for (int axis=0;axis<3;++axis)
                if (mask & (1<<axis)) p[axis] += 2*half[axis];
            for (int axis=0;axis<3;++axis) {
                if (mask & (1<<axis)) continue;
                auto tip = p;
                tip[axis] += 2*half[axis];
                if (auto projected = projectSegment(p,tip,camera,size())) painter.drawLine(*projected);
            }
        }
    }
    const QRectF handle(item.pixel-QPointF(5,5),QSizeF(10,10));
    painter.setPen(QPen(Qt::black,1.5));
    painter.setBrush(color);
    painter.drawRect(handle);
    fallbackHits.insert(item.row,QPolygonF(handle));
    painter.restore();
}

QList<BspView::Candidate> BspView::nearbyLabels() const {
    // Hidden labels can still be requested by selection or focused links.
    if (!showLabels && !markers.contains(current) && links.anchors.isEmpty() &&
        links.origins.isEmpty() && links.destinations.isEmpty()) return {};
    QList<Candidate> visible;
    const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right, forward);
    const float lens = width() * camera.focalRatio;
    for (auto it = markers.cbegin(); it != markers.cend(); ++it) {
        const int row = it.key();
        if (it->trigger && !showTriggers)
            continue;
        const bool linked = links.anchors.contains(row) || links.relation(row)!=TargetLine::Overview;
        if (!linked && row != current && (!showLabels || (!it->trigger && !scene.entityLabels.contains(row))))
            continue;
        const auto* box = linked && resources && it->brushIndex<0 ? resources->models.marker(row) : nullptr;
        const auto d = (box ? it->position+box->center : it->position) - camera.eye;
        const float z = QVector3D::dotProduct(d, forward);
        if (z < 1.f || (!linked && labelDistance > 0 && d.lengthSquared() > labelDistance * labelDistance))
            continue;
        const QPointF pixel(width() * .5 + QVector3D::dotProduct(d, right) * lens / z,
                            height() * .5 - QVector3D::dotProduct(d, up) * lens / z);
        if (rect().contains(pixel.toPoint()))
            visible.append({row, pixel, z, linked});
    }
    return visible;
}

void BspView::drawLabels(QPainter& painter, QList<Candidate>& visible, const QImage& pointIds) {
    if (visible.isEmpty())
        return;
    const auto& depth = gpu.overlayDepth();
    const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right, forward);
    const float lens = width() * camera.focalRatio;
    // Test the actual anchor before laying out text or publishing clickable rectangles.
    auto occluded = [&](const Candidate& item) {
        const int x = std::clamp(int(item.pixel.x()), 0, width() - 1);
        const int y = std::clamp(int(item.pixel.y()), 0, height() - 1);
        const float inv = depth.at(y * width() + x);
        if (inFront(item.depth, inv))
            return false;
        const auto index = markers.constFind(item.row)->brushIndex;
        if (index < 0)
            return pointIds.isNull() || pointIds.pixel(x, y) != quint32(item.row + 1);
        const auto ray = forward + right * ((x + .5f - width() * .5f) / lens) +
                         up * ((height() * .5f - y - .5f) / lens);
        return !onBrush(scene.brushes.at(index), camera.eye + ray / inv);
    };
    for (auto& item : visible) item.occluded = occluded(item);
    visible.removeIf([](const Candidate& item) { return item.occluded && !item.linked; });
    // Reserve space for the selection first, then the nearest named entities.
    std::sort(visible.begin(), visible.end(), [this](const Candidate& a, const Candidate& b) {
        if ((a.row == current) != (b.row == current))
            return a.row == current;
        if (a.linked != b.linked) return a.linked;
        return a.depth == b.depth ? a.row < b.row : a.depth < b.depth;
    });
    painter.setRenderHint(QPainter::Antialiasing);
    for (const auto& item : visible) {
        if (!item.occluded) continue;
        drawHiddenEndpoint(painter,item,linkSelection.contains(item.row) ? QColor("#ff4545")
                           : QColor::fromRgb(TargetLine::colorFor(links.relation(item.row))));
    }
    QFont font = painter.font();
    font.setPixelSize(16);
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    const auto fm = painter.fontMetrics();
    const auto scaleFactor = painter.device()->devicePixelRatioF();
    if (labelFont != font || labelScale != scaleFactor) {
        labelImages.clear();
        for (auto& marker : markers)
            marker.captionWidth = 0;
        labelFont = font;
        labelScale = scaleFactor;
    }
    QList<QRect> occupied;
    occupied.reserve(128);
    auto overlaps = [&](const QRect& box) {
        return std::any_of(occupied.cbegin(), occupied.cend(), [&](const QRect& r) { return r.intersects(box); });
    };
    for (const auto& item : visible) {
        const bool selected = item.row == current;
        auto& marker = markers.find(item.row).value();
        if (selected && !item.occluded) {
            const auto scale = std::clamp(74.f * item.depth / lens, 12.f, 1024.f);
            constexpr QRgb colors[]{qRgb(252, 63, 42), qRgb(80, 244, 58), qRgb(58, 116, 255)};
            for (int axis = 0; axis < 3; ++axis) {
                auto tip = marker.position;
                tip[axis] += scale;
                auto projected = projectSegment(tip, tip, camera, size());
                if (!projected)
                    continue;
                const QLineF line(item.pixel, projected->p1());
                if (line.length() < 4)
                    continue;
                const auto v = line.unitVector().p2() - line.p1();
                const QPointF side(-v.y() * 4, v.x() * 4);
                const auto head = line.p2(), base = head - 10 * v;
                painter.setPen(QPen(QColor(colors[axis]), 3));
                painter.drawLine(item.pixel, base);
                painter.setBrush(QColor(colors[axis]));
                painter.setPen(Qt::NoPen);
                painter.drawPolygon(QPolygonF{head, base + side, base - side});
            }
        }
        if (!showLabels)
            continue;
        // The BSP is immutable. Only the selection, font and device scale change label pixels.
        const auto relation = links.relation(item.row);
        const QRgb inkColor = selected ? (marker.trigger && !item.occluded ? qRgb(255,236,71) : qRgb(255,69,69)) :
            relation!=TargetLine::Overview ? TargetLine::colorFor(relation) :
            marker.trigger ? qRgb(255,236,71) : qRgb(241,243,245);
        const quint64 key = (quint64(inkColor)<<32) | quint32(item.row);
        // Also remember widths for labels that overlap others and never reach the paint step.
        if (!marker.captionWidth) {
            QString name = scene.entityLabels.value(item.row, marker.classname);
            if (marker.trigger && !marker.target.isEmpty())
                name = scene.entityLabels.value(item.row) + " → " + marker.target;
            if (marker.boundsOnly)
                name += " " + uiText("（估算范围）");
            // The viewport minimum width is 320.
            marker.caption = fm.elidedText(name.simplified(), Qt::ElideMiddle, 300);
            marker.captionWidth = fm.horizontalAdvance(marker.caption) + 6;
        }
        if (marker.caption.isEmpty())
            continue;
        const int w = marker.captionWidth;
        const int h = fm.height() + 4;
        const auto anchor = item.pixel.toPoint();
        const int gap = marker.diameter > 0 ? 10 : std::clamp(qRound(8 * lens / item.depth), 10, 96);
        QRect box(std::clamp(anchor.x() - w / 2, 2, std::max(2, width() - w - 2)), anchor.y() + gap, w, h);
        if (box.bottom() >= height() || overlaps(box))
            box.moveBottom(anchor.y() - gap);
        if (selected && !rect().contains(box))
            box.moveTop(std::clamp(anchor.y(), 0, height() - h));
        if (!rect().contains(box) || overlaps(box))
            continue;
        labelRects.insert(item.row, box);
        occupied.append(box.adjusted(-2, -1, 2, 1));
        const auto* cached = labelImages.object(key);
        if (!cached) {
            const auto& text = marker.caption;
            auto* image = new QImage(box.size() * scaleFactor, QImage::Format_ARGB32_Premultiplied);
            image->setDevicePixelRatio(scaleFactor);
            image->fill(Qt::transparent);
            QPainter ink(image);
            ink.setFont(font);
            ink.setRenderHint(QPainter::Antialiasing);
            ink.setPen(QColor(0, 0, 0, 210));
            const QRect local(QPoint(), box.size());
            for (const QPoint delta : {QPoint(1, 1), QPoint(-1, -1), QPoint(1, -1), QPoint(-1, 1)})
                ink.drawText(local.translated(delta), Qt::AlignCenter, text);
            ink.setPen(QColor::fromRgb(inkColor));
            ink.drawText(local, Qt::AlignCenter, text);
            ink.end();
            if (!labelImages.insert(key, image, image->sizeInBytes()))
                continue;
            cached = image;
        }
        painter.drawImage(box.topLeft(), *cached);
        if (labelRects.size() >= 128)
            break;
    }
}

void BspView::hideEvent(QHideEvent* event) {
    gpu.configurePresentation(nullptr);
    setProperty("vulkanPresented",false);
    QWidget::hideEvent(event);
}
void BspView::moveEvent(QMoveEvent* event) {
    QWidget::moveEvent(event);
    if (property("vulkanPresented").toBool()) update();
}
void BspView::paintEvent(QPaintEvent*) {
#ifdef GAMS_QA_TRACE
    QaPaint trace(this);
#endif
    if (animation.isActive())
        camera.spriteSeconds = camera.modelSeconds = animationClock.elapsed() / 1000.;
    if (!flight)
        camera.eye = center - camera.forward() * distance;
    const auto marker = markers.constFind(current);
    const int brush = marker != markers.cend() && marker->diameter > 0 ? 0 : -1;
    auto labels = nearbyLabels();
    // A trigger behind the eye cannot produce any lines or handles. Test
    // the farthest corner, keeping straddlers on the original overlay path.
    bool triggerOverlay=showTriggers && hasTriggers;
    if (triggerOverlay) {
        const auto forward=camera.forward();
        QVector3D tip;
        for (int i=0;i<3;++i) tip[i]=forward[i]<0 ? triggerLow[i] : triggerHigh[i];
        if (QVector3D::dotProduct(tip-camera.eye,forward)<-.25f) triggerOverlay=false;
    }
    const bool overlays=!labels.isEmpty() || !links.visible.isEmpty() || triggerOverlay;
    gpu.requireOverlayDepth(overlays);
    QRegion clip;
#ifdef Q_OS_WIN
    // Captures and software overlays need a backing-store image. Exclude
    // child widgets such as the floating report from the presentation mask.
    if (directPresent && !overlays && !sharedPainter() && isVisible() && !window()->isMinimized() &&
        QApplication::platformName()=="windows" && window()->windowHandle() &&
        window()->windowHandle()->isExposed()) {
        QPoint offset;
        const auto* device=redirected(&offset);
        if (!device || (device->devType()!=QInternal::Pixmap && backingStore() &&
                        backingStore()->handle() && device==backingStore()->paintDevice())) {
            clip=visibleRegion();
            clip-=childrenRegion();
        }
    }
#endif
    const bool wasPresented=property("vulkanPresented").toBool();
    gpu.configurePresentation(clip.isEmpty() ? nullptr : window()->windowHandle(),
                              QRect(mapTo(window(),QPoint()),size()),clip);
    QImage pointIds;
    auto renderCamera = camera;
    renderCamera.targetLinks = links.visible;
    profiler = ViewProfiler::on(this);
    const bool traceFrame = qEnvironmentVariableIsSet("GAMS_VIEW_TRACE");
    renderCamera.profile = traceFrame || (profiler && profiler->active());
    QElapsedTimer renderClock;
#ifdef GAMS_QA_TRACE
    if (trace.perspective) {
        renderCamera.profile = true;
        trace.style = "bsp_shaded";
        trace.tool = flight ? "flight" : "orbit";
        trace.eye = camera.eye;
        trace.yaw = camera.yaw;
        trace.pitch = camera.pitch;
        trace.animated = animation.isActive();
        trace.stage("render");
        trace.renderStart = trace.now();
    }
#endif
    if (renderCamera.profile) renderClock.start();
    if (std::any_of(labels.cbegin(), labels.cend(), [&](const auto& item) {
            return markers.constFind(item.row)->brushIndex < 0;
        }))
        renderCamera.pointIds = &pointIds;
    QElapsedTimer visClock;
    if (traceFrame) visClock.start();
    const auto& visible=visibleScene();
    if (traceFrame) setProperty("bspVisNs",visClock.nsecsElapsed());
    const auto frame = renderMapGpu(gpu, visible, renderCamera, size(), images(), current, brush, {}, {},
                                    RenderStyle::Shaded, true, showTriggers ? 0 : TriggerGroup);
    const bool presented=!clip.isEmpty() && gpu.presented();
    if (traceFrame) {
        setProperty("bspReadBytes",qlonglong(gpu.lastReadbackBytes()));
        setProperty("bspVisBuilds",visBuilds);
    }
    if (renderCamera.profile && (presented || !frame.isNull())) {
        auto stats = gpu.stats();
        stats.renderMs = renderClock.nsecsElapsed()/1.e6;
        stats.distance = int(camera.farClip);
        stats.modelDistance = camera.modelDistance;
        stats.pvsRejected = pvsRejected();
        if (traceFrame) {
            setProperty("bspGeometryBytes",stats.geometryBytes);
            setProperty("bspRenderMs",stats.renderMs);
            setProperty("bspLargeHeap",stats.heapBudget-stats.heapUsage>=(3ll<<30));
        }
#ifdef GAMS_QA_TRACE
        if (trace.perspective) {
            trace.stage("overlay");
            trace.state = "vulkan";
            trace.stats = stats;
            trace.brushes = int(scene.brushes.size());
            trace.points = int(scene.points.size());
        }
#endif
        if (profiler) profiler->sample(stats,int(scene.brushes.size()),int(scene.points.size()));
    }
    labelRects.clear();
    if (status) {
        const auto classname = markers.value(current).classname;
        const auto name = scene.entityLabels.value(current);
        status(camera, name.isEmpty() ? classname : name + " - " + classname);
    }
    setProperty("vulkanPresented",presented);
    setProperty("vulkanFrame", (presented || !frame.isNull()) && gpu.isVulkan());
    if (presented) {
        fallbackHits.clear();
        ++frames;
        return;
    }
    if (!clip.isEmpty()) gpu.configurePresentation(nullptr);
    if (wasPresented && !overlays && clip.isEmpty()) update();
    QPainter p(this);
    if (!frame.isNull()) {
        p.drawImage(rect(), frame);
        if (triggerOverlay) drawTriggers(p);
        else fallbackHits.clear();
        drawLabels(p, labels, pointIds);
        ++frames;
    } else {
#ifdef GAMS_QA_TRACE
        if (trace.perspective && trace.session) {
            trace.state = "failed";
            trace.session->error("bsp_frame_empty");
        }
#endif
        p.fillRect(rect(), QColor("#16202a"));
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter, uiText("Vulkan 不可用，无法显示 3D 视图。"));
    }
}
int BspView::hitEntity(QPoint pixel) const {
    for (auto it = labelRects.cbegin(); it != labelRects.cend(); ++it)
        if (it.value().contains(pixel))
            return it.key();
    // A BSP commonly stores thousands of world faces in a single brush. Reject polygons
    // wholly to one side of the cursor before the two software picking passes. Keep a
    // pixel of padding and use the original depth, mask and sprite tests for survivors.
    const auto& visible = visibleScene();
    BrushScene candidates = visible;
    const auto f = camera.forward(), r = camera.right(), up = QVector3D::crossProduct(r, f);
    const float lens = width() * camera.focalRatio;
    const auto x = r - f * ((pixel.x() + .5f - width() * .5f) / lens);
    const auto y = up + f * ((pixel.y() + .5f - height() * .5f) / lens);
    for (qsizetype i = 0; i < visible.brushes.size(); ++i) {
        const auto& faces = visible.brushes.at(i).faces;
        if (faces.size() < 64)
            continue;
        QList<BrushSurface> nearCursor;
        for (const auto& face : faces) {
            int outside = 15;
            for (const auto& vertex : face.vertices) {
                const auto p = vertex - camera.eye;
                const float dx = QVector3D::dotProduct(x, p), dy = QVector3D::dotProduct(y, p);
                const float pad = .125f + std::abs(QVector3D::dotProduct(f, p)) / lens;
                outside &= (dx < -pad) | ((dx > pad) << 1) | ((dy < -pad) << 2) | ((dy > pad) << 3);
                if (!outside)
                    break;
            }
            if (!outside)
                nearCursor.append(face);
        }
        candidates.brushes[i].faces = std::move(nearCursor);
    }
    const int row = pickMapPoint(candidates, camera, size(), pixel, images(), showTriggers ? 0 : TriggerGroup,
                                 RenderStyle::Shaded);
    if (row >= 0)
        return row;
    const auto hit = pickMapSurface(candidates, camera, size(), pixel, images(), showTriggers ? 0 : TriggerGroup,
                                    RenderStyle::Shaded);
    if (!hit || hit->entity == 0) {
        for (auto it = fallbackHits.cbegin(); it != fallbackHits.cend(); ++it)
            if (it.value().containsPoint(pixel, Qt::OddEvenFill))
                return it.key();
    }
    return hit ? hit->entity : -1;
}
void BspView::mousePressEvent(QMouseEvent* e) {
    setFocus(Qt::MouseFocusReason);
    last = e->pos();
    rightClickPending = e->button() == Qt::RightButton;
    if (e->button() != Qt::LeftButton || !picked)
        return;
    const int row = hitEntity(last);
    if (row >= 0)
        picked(row, e->modifiers().testFlag(Qt::ControlModifier));
}
void BspView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::RightButton) return;
    const bool click = rightClickPending && (e->pos() - last).manhattanLength() < QApplication::startDragDistance();
    rightClickPending = false;
    if (!click || !entityMenu || !rect().contains(e->pos())) return;
    stopMoving();
    entityMenu(hitEntity(last), e->globalPosition().toPoint());
}
void BspView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton)
        return;
    const int row = hitEntity(e->pos());
    if (row <= 0)
        return;
    if (picked)
        picked(row, false);
    locate(row);
}
void BspView::mouseMoveEvent(QMouseEvent* e) {
    if (!(e->buttons() & Qt::RightButton))
        return;
    const auto delta = e->pos() - last;
    if (rightClickPending && delta.manhattanLength() < QApplication::startDragDistance()) return;
    rightClickPending = false;
    last = e->pos();
    camera.yaw += delta.x() * (flight ? -.4f : .4f);
    camera.pitch = std::clamp(camera.pitch - delta.y() * .4f, -89.f, 89.f);
    update();
}
void BspView::wheelEvent(QWheelEvent* e) {
    const float step = std::pow(1.2f, e->angleDelta().y() / 120.f);
    if (flight)
        camera.eye += camera.forward() * (e->angleDelta().y() / 120.f * 32.f);
    else
        distance = std::clamp(distance / step, 8.f, 150000.f);
    update();
}
} // namespace gams
