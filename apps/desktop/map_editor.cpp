#include "ui_language.h"
#include "map_editor.h"
#include "door_preview.h"
#include "core/assets/index.h"
#include "special_paste_preview.h"
#include "brush_paint.h"
#include <QFutureSynchronizer>
#include <QSemaphore>
#include <thread>
#include <future>
#include "brush_pick_index.h"
#include "opening_index.h"
#include "entity_captions.h"
#include "point_link_preview.h"
#include "model_pick.h"
#include "wire_raster.h"
#include "vertex_lookup.h"
#include "vertex_stamps.h"
#include "brush_batch.h"
#include "view_profiler.h"
#include "qa_trace.h"
#include "view_pacing.h"
#include "viewport_activity.h"
#include "walk_input.h"
#include <QWindow>
#include <QBackingStore>
#include "map_memory.h"
#include "bsp_transfer.h"
#include "entity_graph_copy.h"
#include "mountain_join.h"
#include "carve_review.h"
#include "interior_texture.h"
#include "entity_guide.h"
#include "fgd_class_field.h"
#include "game_fgd_profiles.h"
#include "door_lesson.h"
#include "assistant_questions.h"
#include "tool_practice.h"
#include "tutor_panel.h"
#include "object_distance.h"
#include "sound_range.h"
#include "user_preferences.h"
#include "sky_browser.h"
#include "core/map_core/primitive_profile.h"
#include "core/map_core/source.h"
#include "viewport_layout.h"
#include "pattern_dialog.h"
#include "shape_library_dialog.h"
#include "entity_library.h"
#include "brush_selection.h"
#include "brush_rotation.h"
#include "entity_rotation.h"
#include "editor_materials.h"
#ifdef GAMS_VIEWPORT_LAB
#include "viewport_lab.h"
#include <QDir>
#endif
#include "editor_render.h"
#include "coplanar_faces.h"
#include "walk_gpu.h"
#include "walk_entities.h"
#include "walk_navigation.h"
#include "entity_studio.h"
#include <QActionGroup>
#include <QApplication>
#include <QCache>
#include <QScopeGuard>
#include <chrono>
#include <bit>
#include <span>
#include <atomic>
#include <QCheckBox>
#include <QClipboard>
#include <QCryptographicHash>
#include <QContextMenuEvent>
#include <QComboBox>
#include <QStandardItemModel>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMap>
#include <QLineEdit>
#include <QShortcut>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QProgressDialog>
#include <QtConcurrentRun>
#include <QtConcurrentMap>
#include <QThreadPool>
#include <QMessageBox>
#include <QCloseEvent>
#include <QMenu>
#include <QMdiSubWindow>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QPainterPath>
#include <QScreen>
#include <QSet>
#include <QScrollBar>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QTabletEvent>
#include <QSpinBox>
#include <QStatusBar>
#include <QStaticText>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QTimer>
#include <QVarLengthArray>
#include <QtMath>
#include <QToolButton>
#include <QTabBar>
#include <QToolBar>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <tuple>

namespace gams {
namespace {
constexpr auto selectionMime = "application/x-gams-brush-selection";
constexpr auto brushMime = "application/x-gams-map-brush";
constexpr auto pointMime = "application/x-gams-map-point";
QVector3D pointOrigin(const PointStamp& stamp) {
    const auto& p = stamp.origin();
    return QVector3D(p[0], p[1], p[2]);
}
constexpr int freehandShape = -1, patternShape = -2;
constexpr int walkStepMs = 10;
QString walkButtonText(WalkGame game, bool walking) {
    const auto action = walking ? uiText("结束行走  F5") : uiText("行走预览  F5");
    return action + (game == WalkGame::HalfLife ? QStringLiteral(" · Half-Life") : QStringLiteral(" · CS"));
}
constexpr auto boxInstructions = "拖出虚线框。拖框内移动，拖白点调大小，右侧参数实时预览。右键或 Enter 创建，Esc 取消。";
constexpr auto strokeInstructions = "按住左键画线，靠近亮起的起点可闭合。松开后可拖动控制点。右键或 Enter 生成，Esc 取消。";
QString selectionInstructions() {
    return uiText("点线框或中心叉选择，再点选区切换缩放、旋转和倾斜。拖选区内部移动，Shift+拖动复制。Ctrl+单击多选，Shift+单击切换重叠对象。");
}
class EditorHint final : public QLabel {
public:
    bool reserveSelectionHelp = false;
    int heightForWidth(int width) const override {
        const int current = QLabel::heightForWidth(width);
        if (!reserveSelectionHelp || width <= 0) return current;
        // Short selection and paste messages must not move the grid under the pointer.
        const auto help = fontMetrics().boundingRect(0, 0, width, QWIDGETSIZE_MAX,
                                                     Qt::TextWordWrap, selectionInstructions());
        return std::max(current, help.height());
    }
};
using namespace editorTools;
const std::array<const char*, 11> toolKeys{"Shift+S", "Shift+B", "Shift+E", "Shift+X", "Shift+V",
                                          "Shift+A", "", "Shift+D", "Shift+P", "Shift+G","Shift+C"};
// Same order as Tool, independent of the toolbar's visual order.
constexpr std::array<const char*, 11> toolUsage{
    "选中和移动物体。点线框或中心叉，拖动选区内部就能移动。",
    "画出房间的外形。在顶视图拖出矩形，按 Enter 生成方块。",
    "放置出生点或灯。先选实体类型，再在二维视图单击位置。",
    "把固体切开。选中固体，在二维视图拖出切线，按 Enter 确认。",
    "改变固体形状。拖动白点调整角，拖动黄点调整边。",
    "给墙面换纹理。选好纹理后，在三维视图右键点墙面。",
    "取用已有的纹理。在三维视图左键点一个面，就能取样。",
    "给表面加贴花。先填贴花名，再在三维视图单击表面。",
    "画路径。在二维视图依次点出路线，按 Enter 确认。",
    "看清细节。在二维视图左键放大，右键缩小。",
    "调整观察方向。在三维视图按住左键拖动，就能转头。"};
enum View { Perspective, Top, Front, Side };
constexpr qsizetype boundsPreviewThreshold = 2048;
// Dense screen-space outlines get expensive well before the bulk edit threshold.
constexpr qsizetype denseOutlineThreshold = 128;
using PreparedSelection = std::pair<Result<PastedSelection>, BrushScene>;
static auto componentEdit(BrushKeys keys, ComponentTransform options, QSet<int> points = {}) {
    return [keys=std::move(keys),options=std::move(options),points=std::move(points)]
           (MapDraft& target,const BrushScene& scene,BrushScene& prepared) -> Result<PastedSelection> {
        auto result = BrushSelection::transformComponents(target,scene,keys,options,&prepared,points);
        if (!result) return result.error();
        return PastedSelection{keys,-1,points};
    };
}

// Preserve a gesture in world units, including the snap setting at release.
// Mesh intersections can differ from the composed preview by a few ulps.
struct GridDrag {
    QVector3D delta;
    int h, v;
    float step;
    QPoint grip;
    QVector3D move(QVector3D anchor) const {
        auto result = delta;
        if (step && !delta.isNull())
            for (int axis : {h,v})
                result[axis] = std::round((anchor[axis]+delta[axis])/step)*step-anchor[axis];
        return result;
    }
    float edge(float current, float opposite, int axis, int direction) const {
        if (delta[axis]==0.f) return current;
        float target = current + delta[axis];
        float limit = opposite + direction; // Keep at least one world unit of thickness.
        if (step) {
            target = std::round(target / step) * step;
            limit = (direction > 0 ? std::ceil(limit / step) : std::floor(limit / step)) * step;
        }
        return direction > 0 ? std::max(target, limit) : std::min(target, limit);
    }
    void resize(QVector3D& low, QVector3D& high, ComponentTransform* transform) const {
        const auto from = low, size = high-low;
        for (const auto [axis,direction] : {std::pair{h,grip.x()},std::pair{v,grip.y()}}) {
            if (direction>0) high[axis] = edge(high[axis],low[axis],axis,direction);
            if (direction<0) low[axis] = edge(low[axis],high[axis],axis,direction);
        }
        if (transform) {
            transform->pivot = from;
            transform->offset = low-from;
            transform->scale = (high-low)/size;
        }
    }
};

QVector3D grabOffset(QVector3D pivot, QVector3D eye, QVector3D forward, float distance, float step) {
    auto delta = eye + forward*distance - pivot;
    // Suppress trig roundoff (including cos(90 degrees)) on unsnapped axes.
    const float tolerance = 4 * std::numeric_limits<float>::epsilon() * distance;
    for (int axis=0; axis<3; ++axis) {
        if (std::abs(delta[axis]) <= tolerance) delta[axis] = 0;
        else if (step > 0) delta[axis] = std::round(delta[axis]/step)*step;
    }
    return delta;
}

// A confirmed grab needs no preview mesh, widget or mouse capture. Recompute
// its pivot from the preceding validated geometry, including the point origins.
struct GrabCommand {
    QVector3D start, eye, forward;
    float snap{};
    QList<float> wheel;
    std::optional<QVector3D> offset(const BrushScene& scene, const BrushKeys& keys,
                                    const QSet<int>& points) const {
        constexpr float limit = std::numeric_limits<float>::max();
        QVector3D low(limit,limit,limit), high=-low;
        qsizetype found=0;
        auto include=[&](QVector3D a,QVector3D b) {
            for (int i=0;i<3;++i) {
                low[i]=std::min(low[i],a[i]);
                high[i]=std::max(high[i],b[i]);
            }
            ++found;
        };
        for (const auto& b : scene.brushes)
            if (keys.contains({b.entity,b.index})) include(b.low,b.high);
        for (const auto& p : scene.points)
            if (points.contains(p.entity)) include(p.position,p.position);
        if (!found || found!=keys.size()+points.size()) return {};
        const auto pivot=(low+high)*.5f;
        float distance=std::max(8.f,(pivot-start).length());
        for (float adjustment : wheel) distance=std::clamp(distance-adjustment,8.f,262144.f);
        return grabOffset(pivot,eye,forward,distance,snap);
    }
};

struct GrabMove {
    QUuid document;
    quint64 revision;
    QVector3D pivot;
    float distance;
    QList<int> subset;
    QString previousHint;
    std::optional<QPoint> cursor;
    BrushScene scene;
    QList<int> pointIndices;
    std::unique_ptr<MapModels> models;
    QVector3D delta;
    BrushScene background, moving;
};

struct SelectionWatcher final : QFutureWatcher<PreparedSelection> {
    std::optional<GrabMove> dropped;
    bool viewportDrop{};
    QSet<int> dropPoints;
    // Keep input only. The next pivot, scene and models must all come
    // from the accepted revision, even when the user already released G.
    struct Regrab {
        QPointer<QWidget> pane;
        GrabCommand command;
    };
    std::optional<Regrab> regrab;
    QList<GrabCommand> confirmedGrabs;
    bool batchingGrabs{};
    struct GrabBackdrop {
        QPointer<QWidget> pane;
        int projection;
        QVector3D center;
        float scale;
        QFont font;
        QPixmap image;
    };
    QList<GrabBackdrop> grabBackdrops;
    std::shared_ptr<std::atomic_bool> followup;
    void confirmGrab(const EditorCamera& camera) {
        regrab->command.eye=camera.eye;
        regrab->command.forward=camera.forward();
        confirmedGrabs.append(std::move(regrab->command));
        if (followup) followup->store(true);
        regrab.reset();
    }
    using QFutureWatcher<PreparedSelection>::QFutureWatcher;
    QPointer<QAction> nextCommand;
    bool preview{}, moveWorld{};
    // A subset keeps its original membership until publication. Unlike a
    // whole-world move it cannot retarget, move the backdrop or paste early.
    QList<int> subset;
    bool canContinue() const { return moveWorld || !subset.isEmpty(); }
    int renderPass{};
    bool preparedLink{};
    // GUI thread only. A drag is its own undo step. Consecutive arrow
    // repeats can still be folded into a single nudge.
    struct Motion {
        QVector3D offset;
        bool drag;
        BrushKeys targets;
        std::optional<ComponentTransform> stretch;
        std::optional<GridDrag> gesture;
        void rebase(QVector3D low, QVector3D high) {
            if (!gesture) return;
            if (stretch) gesture->resize(low,high,&*stretch);
            else offset = gesture->move(low);
        }
        void rebase(const BrushScene& scene) {
            if (!gesture || scene.brushes.isEmpty()) return;
            const bool all = targets.size()==scene.brushes.size();
            constexpr auto limit = std::numeric_limits<float>::max();
            QVector3D low(limit,limit,limit), high = -low;
            for (const auto& b : scene.brushes) {
                if (!all && !targets.contains({b.entity,b.index})) continue;
                for (int axis=0;axis<3;++axis) {
                    low[axis] = std::min(low[axis],b.low[axis]);
                    high[axis] = std::max(high[axis],b.high[axis]);
                }
            }
            if (low.x()<=high.x()) rebase(low,high);
        }
    };
    // Handle stretches are axis aligned. Compose the preview against
    // the immutable source without walking or copying the brushes.
    QVector3D initialScale{1,1,1};
    // Outside the interactive world queue, selectionDelta is reserved for
    // translations (including subsequent nudges and mixed point selections).
    QVector3D heldScaleOffset;
    std::optional<ComponentTransform> resizing;
    static QVector3D transformedOffset(QVector3D offset, const ComponentTransform& t) {
        const auto pivot = *t.pivot;
        return pivot + (offset-pivot)*t.scale + t.offset;
    }
    template<typename F> void forEachMotion(F apply) const {
        for (qsizetype i=0;i<stagedOffsets.size()-undoSteps;++i) apply(stagedOffsets[i]);
        for (const auto& m : moves) apply(m);
    }
    bool hasStretch() const {
        bool scaled = resizing.has_value() || initialScale!=QVector3D(1,1,1);
        forEachMotion([&](const Motion& m) { scaled |= m.stretch.has_value(); });
        return scaled;
    }
    QVector3D worldScale() const {
        auto scale = initialScale;
        forEachMotion([&](const Motion& m) { if (m.stretch) scale *= m.stretch->scale; });
        if (resizing) scale *= resizing->scale;
        return scale;
    }
    bool canStretch() const {
        bool full = true;
        forEachMotion([&](const Motion& m) { full &= m.targets==original; });
        return full;
    }
    QList<Motion> moves;
    QVector3D initial;
    BrushKeys original;
    QVector3D originalLow, originalHigh;
    mutable std::optional<QSet<QUuid>> originalGroups;
    std::shared_future<std::shared_ptr<MapDraft>> translated;
    bool boxing{}, additive{}, confirmBlock{};
    // The final edit consumes the translated document, not its rendered views.
    std::function<Result<PastedSelection>(MapDraft&,const BrushScene&,BrushScene&)> finalEdit;
    std::function<void(std::shared_ptr<MapDraft>)> save;
    bool deletingAll{}, applying{}, placed{}, saving{}, undoFinal{};
    bool finishing() const { return bool(finalEdit) || applying; }
    QRectF rectangle;
    // Keys are stable across translations. Keep the moving selection distinct
    // from the one that initiated the edit, including after another marquee.
    QVector3D offsetFor(const QPair<int,int>& key) const {
        auto value = initial;
        forEachMotion([&](const Motion& m) {
            if (m.stretch) value = transformedOffset(value,*m.stretch);
            else if (m.targets.contains(key)) value += m.offset;
        });
        return value;
    }
    struct Wire { QImage image; QTransform transform; QImage normal; };
    QHash<const QWidget*,Wire> wires;
    QPointer<QWidget> dragPane;
    QVector3D dragBase;
    std::function<void()> advance;
    QList<std::shared_ptr<MapDraft>> steps;
    QList<Motion> stagedOffsets;
    int undoSteps{};
    QString rejectedMove;
    void enqueue(QVector3D offset, bool drag, const BrushKeys& targets, std::optional<GridDrag> gesture = {}) {
        if (offset.isNull()) return;
        if (!drag && !moves.isEmpty() && !moves.last().drag && moves.last().targets==targets) {
            moves.last().offset += offset;
            if (moves.last().offset.isNull()) moves.removeLast();
        } else moves.append(Motion{offset,drag,targets,{},gesture});
    }
};

// The coordinator may wait for parallel validation and meshing on the global
// pool. Keep it outside that pool, including on single-core machines.
QThreadPool* selectionEditPool() {
    static QThreadPool pool;
    return &pool;
}
constexpr double extensionPickPixels = 12.;
constexpr double extensionSlipPixels = 8.;
QCursor selectionHandleCursor(const QPainterPath& shape) {
    QPixmap icon(64, 64);
    icon.setDevicePixelRatio(2);
    icon.fill(Qt::transparent);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::black, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::white);
    painter.drawPath(shape);
    painter.end();
    return QCursor(icon, 15, 16);
}
const QCursor& rotationCursor() {
    static const QCursor cursor = [] {
        const QRectF ring(6, 7, 19, 19);
        QPainterPath arc;
        arc.arcMoveTo(ring, 145);
        arc.arcTo(ring, 145, 295);
        QPainterPathStroker stroke;
        stroke.setWidth(3);
        stroke.setCapStyle(Qt::RoundCap);
        QPainterPath head;
        head.addPolygon(QPolygonF{{12, 7}, {20, 3}, {19, 12}});
        head.closeSubpath();
        return selectionHandleCursor(stroke.createStroke(arc).united(head));
    }();
    return cursor;
}
const QCursor& shearCursor(bool vertical) {
    static const auto cursors = [] {
        QPainterPath arrows;
        arrows.addPolygon(QPolygonF{{5, 9}, {19, 9}, {19, 5}, {27, 11}, {19, 17}, {19, 13}, {5, 13}});
        arrows.closeSubpath();
        QTransform opposite;
        opposite.translate(32, 32);
        opposite.scale(-1, -1);
        arrows.addPath(opposite.map(arrows));
        QTransform turn;
        turn.translate(32, 0);
        turn.rotate(90);
        return std::array{selectionHandleCursor(arrows), selectionHandleCursor(turn.map(arrows))};
    }();
    return cursors[vertical ? 1 : 0];
}
std::array<double, 3> coords(QVector3D p) { return {p.x(), p.y(), p.z()}; }
QString position(QVector3D p, int precision = -1) {
    return QString("%1 %2 %3").arg(p.x(), 0, 'g', precision).arg(p.y(), 0, 'g', precision).arg(p.z(), 0, 'g', precision);
}
QStringList displayGroupNames(int mask) {
    QStringList names;
    for (const auto [flag, name] : {std::pair{NoDrawGroup, "NODRAW / NULL"}, {HintGroup, "HINT"},
                                   {ClipGroup, "CLIP"}, {TriggerGroup, "TRIGGER"}})
        if (mask & flag) names << name;
    return names;
}
struct MeshHandle {
    QVector3D a, b;
    // References into the corner prefix for small convex solids.
    quint8 start{255}, end{255};
    bool edge() const { return (a-b).lengthSquared() > 0.0001f; }
    QVector3D center() const { return (a+b)*0.5f; }
};
bool nearVertex(QVector3D a, QVector3D b) { return (a-b).lengthSquared() < 0.0001f; }
bool hasVertex(const QList<QVector3D>& points, QVector3D p) {
    return std::any_of(points.begin(), points.end(), [&](auto q) { return nearVertex(p, q); });
}
QList<MeshHandle> meshHandles(const SceneBrush& solid) {
    const auto corners = brushCorners(solid);
    QList<MeshHandle> handles;
    for (auto corner : corners) handles.append({corner, corner});
    QSet<QPair<int,int>> seen;
    for (const auto& face : solid.faces) {
        QList<int> indices;
        for (auto p : face.vertices) {
            const auto it = std::find_if(corners.begin(), corners.end(), [&](auto q) { return nearVertex(p,q); });
            indices.append(int(it - corners.begin()));
        }
        for (int i = 0; i < indices.size(); ++i) {
            const int a = indices[i], b = indices[(i+1)%indices.size()];
            const QPair<int,int> key{std::min(a,b), std::max(a,b)};
            if (a == b || seen.contains(key) || key.second >= corners.size()) continue;
            seen.insert(key);
            handles.append({corners[a], corners[b],quint8(std::min(a,255)),quint8(std::min(b,255))});
        }
    }
    return handles;
}
struct WireRun {
    QColor color;
    QVector<QLineF> edges;
    QVector<QPointF> vertices, centers;
    QRectF bounds;
};
struct GridStroke {
    QColor color;
    bool selected{}, selecting{}, large{}, vertices{}, tinyOutline{};
};
template<class Project>
void paintGridSolid(QPainter& p, const SceneBrush& solid, QRectF bounds, GridStroke stroke, Project project) {
    const auto& [color,selected,selecting,large,vertices,tinyOutline] = stroke;
    // At overview scale even the 6 px centre cross obscures the entire
    // brush. Keep one visible mark per member until the user zooms in.
    if (selected && large && !vertices &&
        selecting && bounds.width() <= 4 && bounds.height() <= 4) {
        p.fillRect(QRectF(bounds.center() - QPointF(2,2), QSizeF(4,4)), color);
        return;
    }
    p.setPen(QPen(color, selected ? 2 : 1));
    if (solid.axisAlignedBox || tinyOutline) {
        p.drawRect(bounds);
        if (vertices)
            for (auto corner : {bounds.topLeft(), bounds.topRight(), bounds.bottomLeft(), bounds.bottomRight()})
                p.fillRect(QRectF(corner - QPointF(2,2), QSizeF(4,4)), p.pen().color());
    } else {
        for (const auto& face : solid.faces) {
            QVarLengthArray<QPointF, 16> polygon;
            for (const auto& v : face.vertices) polygon.append(project(v));
            p.drawPolygon(polygon.constData(), int(polygon.size()));
            if (vertices)
                for (const auto& corner : polygon)
                    p.fillRect(QRectF(corner - QPointF(2,2), QSizeF(4,4)), p.pen().color());
        }
    }
    if (selecting) {
        const auto center = project((solid.low + solid.high) * .5f);
        p.drawLine(center - QPointF(3,3), center + QPointF(3,3));
        p.drawLine(center - QPointF(-3,3), center + QPointF(-3,3));
    }
}

// Only value types cross the thread boundary. A view may move, resize or
// disappear before the edit finishes. Validate its transform again on paint.
struct MovedModelWire {
    MapModel model;
    QPointF origin;
    QImage image;
    bool matches(const MapModel& current) const {
        return current.mesh==model.mesh && current.transform==model.transform &&
               current.body==model.body && current.skin==model.skin && current.sequence==model.sequence &&
               current.scale==model.scale;
    }
};
using MovedModelWires = QHash<int,MovedModelWire>;
struct SelectionGrid {
    int h{}, v{}, hidden{};
    bool colors{}, vertices{};
    QSize size;
    qreal ratio{};
    float scale{};
    QVector3D center;
    BrushKeys keys;
    QRectF bounds;
    QImage marks, background, alternateMarks;
    MovedModelWires modelWires;
    bool preparingAlternate{};
    bool complete{true}, selecting{true};
    int border{};
    QTransform transform;
    QPointF origin;
    QVector<WireRun> wire;
    // Same work partition for the UI's detail repaint and the asynchronous
    // edit. Only immutable view parameters and keys are shared by workers.
    std::vector<SelectionGrid> split(qsizetype count, qsizetype chunk = boundsPreviewThreshold) const {
        const auto pixels = size*ratio;
        const auto bytes = qint64(pixels.width())*pixels.height()*4;
        if (bytes<=0) return {};
        const auto n = std::min<qint64>({12,QThreadPool::globalInstance()->maxThreadCount(),
                                         count/chunk,(32<<20)/bytes});
        if (n<2) return {};
        SelectionGrid part{h,v,hidden,colors,vertices,size,ratio,scale,center,keys};
        part.selecting = selecting;
        return std::vector<SelectionGrid>(size_t(n),part);
    }
    void drawSlice(const BrushScene& scene, size_t i, size_t n) {
        const std::span brushes(scene.brushes.constData(),size_t(scene.brushes.size()));
        const auto first = i*brushes.size()/n;
        draw(brushes.subspan(first,(i+1)*brushes.size()/n-first));
    }
    void mergeWires(const std::vector<SelectionGrid>& slices) {
        auto& run = wire.first();
        auto lines = run.edges.size(), points = run.vertices.size(), crosses = run.centers.size();
        for (const auto& slice : slices) {
            const auto& extra = slice.wire.first();
            lines += extra.edges.size();
            points += extra.vertices.size();
            crosses += extra.centers.size();
        }
        run.edges.reserve(lines);
        run.vertices.reserve(points);
        run.centers.reserve(crosses);
        for (const auto& slice : slices) {
            const auto& extra = slice.wire.first();
            run.bounds |= extra.bounds;
            run.edges += extra.edges;
            run.vertices += extra.vertices;
            run.centers += extra.centers;
            if (slice.background.isNull()) background = {};
            if (background.isNull()) continue;
            auto* dst = reinterpret_cast<QRgb*>(background.bits());
            const auto* src = reinterpret_cast<const QRgb*>(slice.background.constBits());
            const auto count = background.sizeInBytes()/4;
            for (qsizetype j=0;j<count;++j) dst[j] |= src[j];
        }
    }
    void merge(std::vector<SelectionGrid>& parts) {
        // Each layer uses one opaque colour. Combine identical
        // device pixels without a second logical-coordinate transform.
        for (const auto& part : parts)
            if (part.marks.isNull()) return;
        marks = std::move(parts.front().marks);
        auto* dst = reinterpret_cast<QRgb*>(marks.bits());
        for (const auto& part : parts) {
            complete &= part.complete;
            bounds |= part.bounds;
            if (part.marks.isNull()) continue;
            const auto* src = reinterpret_cast<const QRgb*>(part.marks.constBits());
            const auto pixels = marks.sizeInBytes()/4;
            for (qsizetype i=0;i<pixels;++i) dst[i] |= src[i];
        }
    }
    void draw(std::span<const SceneBrush> brushes, const std::atomic_bool* canceled = nullptr) {
        const auto pixels = size*ratio;
        if (qint64(pixels.width())*pixels.height()>4*1024*1024) return;
        marks = QImage(pixels,QImage::Format_ARGB32_Premultiplied);
        if (marks.isNull()) return;
        marks.setDevicePixelRatio(ratio);
        marks.fill(Qt::transparent);
        QPainter p(&marks);
        const QColor red(selecting ? "#ff4545" : "#ffc36c");
        const auto visible = QRectF(QPoint(),size).adjusted(-4,-4,4,4);
        auto project = [&](QVector3D point) {
            return QPointF(size.width()*.5+(point[h]-center[h])*scale,
                           size.height()*.5-(point[v]-center[v])*scale);
        };
        // This slice has one opaque colour. Include the square stroke caps,
        // vertex handles and centre cross before discarding any overdraw.
        auto filled = [&](QRectF box, const SceneBrush& solid) {
            if (box.width()*box.height()>512) return false;
            const double pad = vertices ? 2. : 1.5;
            box.adjust(-pad,-pad,pad,pad);
            if (selecting) {
                const auto center = project((solid.low+solid.high)*.5f);
                box |= QRectF(center-QPointF(4.5,4.5),QSizeF(9,9));
            }
            const auto rect = QRectF(box.topLeft()*ratio,box.bottomRight()*ratio)
                .intersected(QRectF(marks.rect())).toAlignedRect();
            for (int y=rect.top();y<=rect.bottom();++y) {
                const auto* row = reinterpret_cast<const QRgb*>(marks.constScanLine(y));
                for (int x=rect.left();x<=rect.right();++x) if (!row[x]) return false;
            }
            return true;
        };
        for (const auto& b : brushes) {
            if (canceled && canceled->load(std::memory_order_relaxed)) return;
            if (b.displayGroups & hidden) continue;
            if (!keys.contains({b.entity,b.index})) {
                complete = false;
                continue;
            }
            const auto box = QRectF(project(b.low),project(b.high)).normalized();
            bounds |= box;
            if (!visible.intersects(box.adjusted(-1,-1,1,1))) continue;
            if (keys.size()>=boundsPreviewThreshold && filled(box,b)) continue;
            paintGridSolid(p,b,box,{.color=red,.selected=true,.selecting=selecting,
                           .large=keys.size()>=boundsPreviewThreshold,.vertices=vertices},project);
        }
    }
};

// Keep the offscreen Vulkan device and its resident world on their creating
// thread. The edit coordinator hands the renderer to the viewport only after
// the initial draw returns. There is one caller and at most one job in flight.
class SelectionRenderer {
  public:
    QList<SceneBrush> source;
    SelectionRenderer() : worker([this] {
            WalkGpu gpu(BrushApi::Vulkan);
            // Initialise the private device while MAP validation is running.
            (void)gpu.rayDevice();
            for (;;) {
                ready.acquire();
                if (!job) break;
                job(gpu);
                done.release();
            }
        }) {}
    ~SelectionRenderer() { ready.release(); } // jthread joins before the semaphores are destroyed.
    void render(std::function<void(WalkGpu&)> draw) {
        job = std::move(draw);
        ready.release();
        done.acquire();
        job = {};
    }
  private:
    QSemaphore ready, done;
    std::function<void(WalkGpu&)> job;
    std::jthread worker;
};

// Render the static world into an image, using a private Vulkan device or the active software fallback.
// Neither the widget's GPU nor pointers to mutable editor state leave the GUI thread.
struct WorldFrame {
    EditorCamera camera;
    QSize pixels;
    RenderStyle style;
    int hidden{};
    bool blend{}, software{};
    QHash<QString,QImage> textures;
    QImage image;
    std::shared_ptr<SelectionRenderer> renderer;
    auto settings() const {
        const auto& c = camera;
        return std::tie(pixels,style,hidden,blend,software,c.eye,c.yaw,c.pitch,c.focalRatio,c.farClip,
                        c.filter,c.masked,c.gridStep,c.uvGrid,c.entityOpacity,c.cacheStaticBrushes,
                        c.transparentToolTextures,c.largeCache,c.spatialCulling,c.batchTextures);
    }
    void draw(const BrushScene& geometry, const BrushKeys& keys) {
        if (software) {
            image = renderMap(geometry,camera,pixels,textures,-1,-1,hidden,keys,{},style,true);
            return;
        }
        if (!renderer) renderer = std::make_shared<SelectionRenderer>();
        renderer->source = geometry.brushes;
        renderer->render([this,&geometry,&keys](WalkGpu& gpu) {
            gpu.setDisplayBlending(blend);
            image = renderMapGpu(gpu,geometry,camera,pixels,textures,-1,-1,keys,{},style,true,hidden);
        });
    }
};

} // namespace

static QHash<QString,int> materialUsage(const MapDraft* draft);

struct MapEditor::SelectionRefresh {
    bool viewportTranslation{};
    QList<std::shared_ptr<MapDraft>> grabSteps;
    bool deferredProjection{};
    QHash<QString,QImage> planeTextures;
    bool masked{}, transparentTools{};
    std::unique_ptr<CoplanarFaces> planes;
    std::shared_ptr<const PointLinkSet> delayed;
    std::shared_ptr<SelectionRefresh> pictures;
    QFuture<PreparedSelection> drawing;
    void prepareDestination(const BrushScene& scene,const MapDraft& draft,
                            std::shared_ptr<const PointLinkSet> source,QThreadPool* pool) {
        delayed=std::move(source);
        pictures=std::make_shared<SelectionRefresh>();
        pictures->keys=keys;
        pictures->world=true;
        pictures->grids=std::move(grids);
        pictures->frame=std::move(frame);
        auto index=QtConcurrent::run([&] { indexWorld(scene,draft); });
        measure(scene);
        index.waitForFinished();
        // Work on an immutable revision. The editor can commit and then
        // immediately undo while the Vulkan renderer still owns this copy.
        drawing=QtConcurrent::run(pool,[views=pictures,scene,snapshot=draft.forkForBrushEdit()]
                                  (QPromise<PreparedSelection>& task) {
            if (task.isCanceled()) return;
            QElapsedTimer timer;
            timer.start();
            views->render(scene,*snapshot,false,false,task);
            if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                qInfo("selection views_ms=%lld",timer.elapsed());
        });
    }
    decltype(renderedBrushBounds) boxes;
    std::shared_ptr<BrushMeshCache> cache;
    void indexWorld(const BrushScene& geometry,const MapDraft& draft) {
        const auto& doc = draft.document();
        if (cache->bytes.constData()==doc.originalBytes().constData()) return;
        // The move worker supplied validated meshes. Index only the published
        // revision, in parallel with the views, never the intermediate drags.
        BrushMeshCache next;
        next.bytes = doc.originalBytes();
        next.entries.reserve(geometry.brushes.size());
        const auto& sources = doc.entities().first().brushes;
        for (const auto& b : geometry.brushes)
            next.entries.insert({b.entity,b.index},{b,sources[b.index].span,false});
        *cache = std::move(next);
    }
    std::optional<Bounds> bounds;
    QSet<QUuid> groups;
    BrushKeys keys;
    EditorLayers layers;
    QString rejectedMove;
    QHash<QString,int> counts;
    std::array<std::optional<SelectionGrid>,4> grids;
    std::array<QFuture<MovedModelWires>,4> modelJobs;
    // Mixed maps still use normal entity, model and visibility refresh.
    // Only the 2D brush projection can be prepared from the worker scene.
    QList<SceneBrush> projectedBrushes;
    std::optional<WorldFrame> frame;
    bool world{};
    bool sameGrids(const SelectionRefresh& next) const {
        for (size_t i=0;i<grids.size();++i) {
            const auto& a = grids[i];
            const auto& b = next.grids[i];
            if (bool(a)!=bool(b)) return false;
            if (a && (a->size!=b->size || a->center!=b->center || a->scale!=b->scale ||
                      a->ratio!=b->ratio || a->hidden!=b->hidden || a->colors!=b->colors ||
                      a->vertices!=b->vertices || a->selecting!=b->selecting || a->border!=b->border)) return false;
        }
        return true;
    }
    void render(const BrushScene& geometry, const MapDraft& draft, bool first, bool reuseGrids,
                QPromise<PreparedSelection>& task);
    void prepareMixed(const BrushScene& geometry, const MapDraft& draft, const QSet<int>& points,
                      QPromise<PreparedSelection>& task) {
        if (geometry.omitted || std::none_of(grids.begin(),grids.end(),[](const auto& g){return g.has_value();})) {
            indexWorld(geometry,draft);
            measure(geometry);
            if (draft.revisionReason()!="move_selection") counts=materialUsage(&draft);
            return;
        }
        projectedBrushes=geometry.brushes;
        render(geometry,draft,true,false,task);
        if (points.isEmpty()) return;
        auto combined=keys;
        for (int id : points) combined.insert({id,-1});
        for (auto& grid : grids) if (grid) grid->keys=combined;
    }
    void measure(const BrushScene& geometry) {
        boxes.reserve(geometry.brushes.size());
        for (const auto& b : geometry.brushes) {
            boxes.insert({b.entity,b.index},{b.low,b.high});
            if (!keys.contains({b.entity,b.index})) continue;
            groups.insert(b.group);
            if (!bounds) bounds = Bounds{b.low,b.high};
            else for (int axis=0;axis<3;++axis) {
                bounds->low[axis] = std::min(bounds->low[axis],b.low[axis]);
                bounds->high[axis] = std::max(bounds->high[axis],b.high[axis]);
            }
        }
    }
};
class MapViewport final : public QWidget {
    friend class MapEditor;
  public:
    MapViewport(MapEditor& editor, View view) : QWidget(&editor), e(editor), kind(view) {
        settleLink.setSingleShot(true);
        connect(&settleLink,&QTimer::timeout,this,&MapViewport::prepareLink);
        candidates = rendererCandidates(e.viewRenderer);
        setObjectName(QStringList{"cameraView", "topView", "frontView", "sideView"}[view]);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setMinimumSize(120, 100);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        connect(&timer, &QTimer::timeout, this, [this] { tick(); });
        timer.setTimerType(Qt::PreciseTimer);
        timer.setInterval(walkStepMs);
        for (auto* bar : {&scrollX, &scrollY}) {
            bar->hide();
            connect(bar, &QScrollBar::valueChanged, this, [this, bar](int value) {
                if (kind == Perspective) return;
                const auto previousCenter = gridCenter;
                if (bar == &scrollX) gridCenter[horizontal()] = value;
                else gridCenter[vertical()] = -value;
                updateGridNavigation(previousCenter);
            });
        }
        modePicker.setObjectName("viewportModePicker");
        modePicker.move(6,5);
        modePicker.setToolTip(uiText("切换这个视图的投影和绘制模式"));
        for (int mode : QList<int>{1, 3, 2} + ViewportLayout::perspectiveModes()) {
            if (mode == ViewportLayout::perspectiveModes().first()) {
                modePicker.addItem(uiText("3D 视图"));
                auto* model = qobject_cast<QStandardItemModel*>(modePicker.model());
                model->item(modePicker.count() - 1)->setFlags(Qt::NoItemFlags);
            }
            modePicker.addItem(ViewportLayout::modeMenuTitle(mode), mode);
        }
        modePicker.setMaxVisibleItems(modePicker.count());
        modePicker.setSizeAdjustPolicy(QComboBox::AdjustToContents);
        modePicker.adjustSize();
        walkSpeedReadout.setObjectName("walkSpeedReadout");
        walkSpeedReadout.setAttribute(Qt::WA_TransparentForMouseEvents);
        walkSpeedReadout.setStyleSheet("color: white; background-color: rgba(22, 26, 31, 220); padding: 2px 7px;");
        walkSpeedReadout.move(7, 32);
        walkSpeedReadout.hide();
        walkNavigation.setObjectName("walkNavigation");
        walkNavigation.setAttribute(Qt::WA_TransparentForMouseEvents);
        walkNavigation.setStyleSheet("color: white; background-color: #163d52; padding: 2px 7px;");
        walkNavigation.move(7, 6);
        walkNavigation.hide();
        walkFpsReadout.setObjectName("walkFpsReadout");
        walkFpsReadout.setAttribute(Qt::WA_TransparentForMouseEvents);
        walkFpsReadout.setStyleSheet("color: white; background-color: #161a1f; padding: 2px 7px;");
        walkFpsReadout.setAttribute(Qt::WA_OpaquePaintEvent);
        walkFpsReadout.setAlignment(Qt::AlignCenter);
        walkFpsReadout.setText(QStringLiteral("9999 FPS"));
        walkFpsReadout.setFixedSize(walkFpsReadout.sizeHint());
        walkFpsReadout.hide();
        connect(&modePicker,&QComboBox::activated,this,[this](int row) {
            if (!(modePicker.model()->index(row, 0).flags() & Qt::ItemIsEnabled)) return;
            const auto mode = modePicker.itemData(row);
            if (!walking && mode.isValid()) { setMode(mode.toInt()); setFocus(); }
        });
        flyTimer.setSingleShot(true);
        flyTimer.setTimerType(Qt::PreciseTimer);
        connect(&flyTimer, &QTimer::timeout, this, [this] {
            if (kind != Perspective || walking || !hasFocus()) return;
            advanceFlight();
            scheduleFlight();
        });
        repaintTimer.setSingleShot(true);
        repaintTimer.setTimerType(Qt::PreciseTimer);
        compactPresentation.setSingleShot(true);
        compactPresentation.setTimerType(Qt::PreciseTimer);
        connect(&compactPresentation, &QTimer::timeout, this, [this] {
            if (!window()->isMinimized()) return;
            if (!walkGpu || !walkGpu->compactPresentation()) stopPresentation();
            else {
                lastCompact.start();
                setProperty("vulkanPresented",false);
            }
        });
        vertexSettle.setSingleShot(true);
        vertexSettle.setTimerType(Qt::PreciseTimer);
        // Wait one input frame. Starting a full MAP rewrite for each
        // intermediate position competes with the four viewport paints.
        vertexSettle.setInterval(16);
        connect(&vertexSettle,&QTimer::timeout,this,[this] {
            if (dragging!=Qt::LeftButton || e.tool->currentIndex()!=Vertex ||
                e.handles.isEmpty() || e.handleDelta.isNull() || !e.shapePreview || e.pendingShape) return;
            const auto& motion = vertexGeometry().classify(e.handles);
            if (motion.rigid) startVertexPreparation(motion.affected,e.handleDelta);
        });
        linkedGridTimer.setSingleShot(true);
        linkedGridTimer.setTimerType(Qt::PreciseTimer);
        connect(&linkedGridTimer, &QTimer::timeout, this, [this] { requestFrame(); });
        detailTimer.setSingleShot(true);
        detailTimer.setTimerType(Qt::PreciseTimer);
        detailTimer.setInterval(150);
        connect(&detailTimer, &QTimer::timeout, this, [this] {
            // Turning can continue after translation stops. Keep the linked
            // pan cache until the camera actually settles.
            if (kind != Perspective && e.lastNavigationInCamera && e.editNavigationClock.isValid() &&
                e.editNavigationClock.elapsed() < detailTimer.interval()) {
                detailTimer.start();
                return;
            }
            navigationKeys.clear();
            navigationSource.clear();
            navigationSelection = {};
            const bool hadLayers = !zoomLayers.empty();
            zoomLayers.clear();
            if (traceFrames && hadLayers)
                setProperty("gridWireReleases",property("gridWireReleases").toInt()+1);
            linkedPan = false;
            invalidateCameraBackdrop();
            requestFrame();
        });
        connect(&repaintTimer, &QTimer::timeout, this, [this] {
            if (std::exchange(navigationPending,false)) requestNavigationPaint(false);
            else requestFrame();
        });
        selectionFrame.setObjectName("selectionSceneRefresh");
        selectionFrame.setSingleShot(true);
        connect(&selectionFrame,&QTimer::timeout,this,[this] { requestFrame(); });
        connect(&animationTimer, &QTimer::timeout, this, [this] {
            if (!isVisible() || kind != Perspective) return;
            if (!walking && (detailTimer.isActive() ||
                (e.editNavigationClock.isValid() && e.editNavigationClock.elapsed() < detailTimer.interval()))) return;
            requestFrame();
        });
        activity.observe(this,[this] {
            if (traceInteraction && kind==Perspective)
                qInfo("viewportActivity %.9f walking=%d suspended=%d quiet=%d active=%d visible=%d minimized=%d focus=%d",
                      interactionTime(),int(walking),int(activity.suspended()),int(activity.quiet()),
                      int(isActiveWindow()),int(isVisible()),int(window()->isMinimized()),int(hasFocus()));
            if (activity.suspended()) {
                animationTimer.stop();
                timer.stop();
                clearNavigationInput();
                releaseWalkMouse();
                return;
            }
            if (kind != Perspective) return;
            configureAnimation();
            if (walking && !walkPaused) {
                walkCadence.deadline = 0;
                if (!timer.isActive() && elapsed.isValid()) {
                    // A suspended walk must not replay time spent in another app.
                    simulatedMs = walkSampleStartMs = elapsed.elapsed();
                    walkFrameCount = 0;
                    resetWalkView();
                    syncWalkMouse();
                    timer.start(walkStepMs);
                    // Display the current pose without waiting for the first simulation step.
                    walkCadence.resumePending = walkPacesRendering();
                    requestFrame();
                }
            }
        });
    }
    float scale{1};
    // Each pane owns its projection, including the depth used when drawing in 2D.
    QVector3D gridCenter;
    float minimumGridScale() const {
        // Fit the workspace even when it is wider than the view at 0.01 pixels per unit.
        const float fit = .9f * std::max(1, std::min(width(),height())) / e.worldSize;
        return std::min(.01f,fit);
    }
    EditorCamera camera, beforeWalk;
    std::optional<QPair<int,int>> hollowFloor;
    float lookDistance{96.f};
    View projection() const { return kind; }
    QPoint gridPixel(QVector3D world) const { return screen(world).toPoint(); }
    void rotateFromMenu(bool aim) {
        // Let the popup restore focus before arming a gesture that cancels on focus loss.
        QTimer::singleShot(0,this,[this,aim,doc=e.document,rev=e.revision,id=e.entity,solids=e.solids] {
            if (doc != e.document || rev != e.revision || id != e.entity || solids != e.solids) return;
            setFocus();
            if (startRotation() && rotation && aim) {
                rotation->aiming = true;
                setCursor(Qt::CrossCursor);
                requestFrame();
            }
        });
    }
    void cancelSelectionGesture() { finishGrab(false); endRotation(); }
    void reuseGridBackdrop() { if (kind != Perspective) cameraGuideUpdate = true; }
    void beginSelectionPreview(MapEditor::SelectionRefresh& refresh, SelectionWatcher& job) {
        // The edit prepares all projections of the new revision. Don't let
        // an unfinished marquee on the old revision compete with that work.
        if (fullMarksCancel) fullMarksCancel->store(true,std::memory_order_relaxed);
        heldCamera.reset();
        if (job.moveWorld && kind!=Perspective && isVisible() && !wireImage.isNull() &&
            wireSource.isSharedWith(e.scene.brushes) && wireHidden==e.viewportHiddenGroups() &&
            wireCenters && wireVertices==e.drawVertices) {
            auto red = wireImage.copy();
            if (!red.isNull()) {
                QPainter tint(&red);
                tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tint.fillRect(QRectF(QPointF(),red.deviceIndependentSize()),QColor("#ff4545"));
                tint.end();
                job.wires.insert(this,{std::move(red),wireTransform,wireImage});
            }
        }
        if (const auto view = worldFrame()) {
            heldCamera = view->camera;
            heldSize = size();
            if (!view->software && !refresh.frame) refresh.frame = *view;
        }
    }
    bool holdingSelection() const {
        const auto* job = static_cast<SelectionWatcher*>(e.pendingSelection.data());
        return job && job->preview && (kind!=Perspective || heldCamera.has_value());
    }
    // Hit-test the original immutable geometry in its own coordinates.
    // Do not start a normal gesture that would change the active selection
    // or commit against the old revision while validation is in flight.
    bool continueMove(SelectionWatcher& job, QMouseEvent* event) {
        if (kind==Perspective || walking || dragging!=Qt::NoButton ||
            e.tool->currentIndex()!=Select || e.placing() || e.ruler->isChecked() ||
            (event->modifiers() & ~Qt::ControlModifier) || event->button()!=Qt::LeftButton) return false;
        const auto pixel = event->position();
        job.additive = event->modifiers().testFlag(Qt::ControlModifier);
        job.boxing = false;
        if (e.selectionBounds) {
            const auto bounds = displayedBounds(&job);
            dragAnchor = bounds.low;
            const auto handle = gripAt(bounds,pixel);
            if (!handle.isNull() && !job.additive && e.handleMode==HandleMode::Scale &&
                e.solids==job.original && job.canStretch()) {
                resizeHandle = handle;
                boundsAtPress = bounds;
                job.resizing.emplace();
            }
        }
        if (!job.resizing) {
            const auto hits = gridHits(pixel,GridPick::Drag,&job);
            job.boxing = job.additive || std::none_of(hits.cbegin(),hits.cend(),[this](const GridHit& hit) {
                return e.solids.contains(hit.object);
            });
            if (job.boxing && (!job.subset.isEmpty() || job.hasStretch())) {
                job.boxing = false;
                return false;
            }
        }
        pendingMarquee.reset();
        job.rectangle = QRectF(pixel,pixel);
        setFocus();
        press = last = pixel;
        job.dragPane = this;
        job.dragBase = e.selectionDelta;
        if (job.resizing) setCursor(gripCursor(resizeHandle));
        else setCursor(job.boxing ? Qt::CrossCursor : Qt::SizeAllCursor);
        return true;
    }
    bool drawingBlock() const { return kind!=Perspective && dragging==Qt::LeftButton && !panning; }
    bool hasMarquee() const { return pendingMarquee.has_value(); }
    void trackMove(SelectionWatcher& job, QMouseEvent* event) {
        if (job.resizing) {
            auto bounds = boundsAtPress;
            const auto previousScale = job.resizing->scale;
            const auto previousOffset = job.resizing->offset;
            stretchBounds(bounds,event->position(),&*job.resizing);
            if (event->type()==QEvent::MouseMove && previousScale==job.resizing->scale &&
                previousOffset==job.resizing->offset) return;
            e.selectionDelta = job.transformedOffset(job.dragBase,*job.resizing);
            if (event->type()==QEvent::MouseButtonRelease) {
                const auto& t = *job.resizing;
                if (!t.linear().isIdentity() || !t.offset.isNull()) {
                    job.moves.append(SelectionWatcher::Motion{{},true,e.solids,t,gridDrag(event->position(),resizeHandle)});
                    e.hint->setText(uiText("正在更新，可继续移动或拉伸。Esc 取消。"));
                } else e.selectionDelta = job.dragBase;
                job.resizing.reset();
                job.dragPane.clear();
                unsetCursor();
            }
            e.updateViews(true);
            return;
        }
        if (job.boxing) {
            job.rectangle = QRectF(press,event->position()).normalized();
            requestFrame(true);
            if (event->type()!=QEvent::MouseButtonRelease) return;
            job.dragPane.clear();
            job.boxing = false;
            unsetCursor();
            BrushKeys hits;
            if (job.rectangle.width()>=4 || job.rectangle.height()>=4) {
                for (const auto& b : e.brushScene().brushes) {
                    const auto shift = screen(job.offsetFor({b.entity,b.index}))-screen({});
                    if (marqueeHits(b,job.rectangle.translated(-shift))) hits.insert({b.entity,b.index});
                }
                hits = e.expandGroups(std::move(hits));
            } else {
                const auto picked = gridHits(press,GridPick::First,&job);
                if (!picked.isEmpty()) hits = e.expandGroups({picked.first().object});
            }
            if (job.additive) hits.unite(e.solids);
            if (e.autoConfirmSelection || (job.rectangle.width()<4 && job.rectangle.height()<4))
                e.selectRegion(std::move(hits),job.additive);
            else {
                pendingMarquee = std::move(hits);
                gestureRevision = e.revision;
                gestureDocument = e.document;
                addToSelection = job.additive;
                pendingRectangle = job.rectangle;
                e.hint->setText(uiText("按 Enter 确认框选，Esc 取消。"));
            }
            return;
        }
        const auto offset = selectionDragOffset(event->position());
        const auto next = job.dragBase + offset;
        if (e.selectionDelta!=next) {
            e.selectionDelta = next;
            e.updateViews(true);
        }
        if (event->type()==QEvent::MouseButtonRelease) {
            job.enqueue(offset,true,e.solids,gridDrag(event->position()));
            job.dragPane.clear();
            unsetCursor();
        }
    }
    void invalidateCameraBackdrop() {
        cameraGuideUpdate = false;
        if (!holdingSelection()) cameraBackdrop = {};
        grabStrokes = {};
    }
    void clearGridImages(bool modelsOnly = false) {
        markerIndex={};
        clearDestination();
        invalidateCameraBackdrop();
        // Keep the last reference to the previous, large CPU projections
        // off the input thread when installing a prepared replacement.
        if (modelsOnly && e.selectionRefresh && e.selectionRefresh->world &&
            wireSource.size()>=32768 && !wireSource.isSharedWith(e.scene.brushes) &&
            !gridWire.isEmpty() && e.scene.brushes.size()<=wireSource.size()) {
            selectionEditPool()->start([wire=std::move(gridWire),old=std::move(selectionGrid),
                                         image=std::move(wireImage)] {});
        }
        selectionGrid.reset();
        navigationKeys.clear();
        navigationSource.clear();
        navigationSelection = {};
        // Unchanged model poses keep their keys. Other images age out
        // within the fixed byte budget, or on a full document reset.
        if (!modelsOnly) {
            gridImages.clear();
            visibleModelImages.clear();
        }
        // A translation changes label placement, not the shaped text. Its
        // cache key also includes the viewport width, font and DPI on paint.
        if (!modelsOnly || !e.selectionRefresh || !e.studio.activeDraft() ||
            e.studio.activeDraft()->revisionReason()!="move_selection") gridLabels.clear();
        if (modelsOnly && ((wireSource.isSharedWith(e.scene.brushes) &&
            wireLabels.isSharedWith(e.scene.entityLabels)) ||
            (isVisible() && e.scene.brushes.size()>wireSource.size()))) return;
        pendingWire = {};
        gridWire.clear();
        zoomLayers.clear();
        wireImage = {};
        wireSource.clear();
        wireLabels.clear();
    }
    std::optional<WorldFrame> worldFrame() const {
        const auto* profiler = ViewProfiler::on(this);
        const bool software = !walkGpu && (e.viewRenderer==ViewRenderer::Software || candidates.isEmpty());
        if (kind!=Perspective || !isVisible() || walking || lastFrame.isNull() || e.supersample ||
            (!software && (!walkGpu || !walkGpu->isVulkan() || walkGpu->presented() || directPresent)) ||
            (e.tool->currentIndex()!=Select && e.tool->currentIndex()!=Box) || e.liveTextureLights || !e.surfacePreview.empty() ||
            e.dynamicSky || e.sky.available() || e.textureAnimation || e.animateModels ||
            traceInteraction || traceFrames || (profiler && profiler->active())) return {};
        const auto style = renderStyle();
        if (style!=RenderStyle::Shaded && style!=RenderStyle::Flat && style!=RenderStyle::Textured) return {};
        auto c = sceneCamera();
        c.models = nullptr;
        if (c.sky || c.lighting || c.smoothingGroups || c.pointIds || c.surfacePreview || c.previewBrush) return {};
        c.cacheStaticBrushes = e.staticBrushCacheEnabled;
        c.gridStep = e.grid3d ? gridSize() : 0;
        c.uvGrid = e.uvGrid;
        return WorldFrame{c,frameSize(),style,e.viewportHiddenGroups(),c.largeCache && c.spatialCulling,software,
                          e.materials->renderImages(),{}};
    }
    bool applyWorldFrame(const MapEditor::SelectionRefresh& refresh) {
        if (kind!=Perspective || !refresh.world || !refresh.frame || refresh.frame->image.isNull()) return false;
        const auto& frame = *refresh.frame;
        const auto current = worldFrame();
        if (!current || current->settings()!=frame.settings() || current->textures.size()!=frame.textures.size() ||
            e.solids!=refresh.keys || !e.selectionDelta.isNull()) return false;
        // Updating texture usage can detach the hash without changing its images.
        if (!current->textures.isSharedWith(frame.textures)) {
            for (auto it=frame.textures.cbegin();it!=frame.textures.cend();++it) {
                const auto found = current->textures.constFind(it.key());
                if (found==current->textures.cend() || found->cacheKey()!=it->cacheKey()) return false;
            }
        }
        selectionFrame.stop();
        repaintTimer.stop();
        pickFrame.reset();
        retireSelectionRenderer();
        selectionRenderer = frame.renderer;
        // Drop the previous revision before it becomes the last owner of
        // the old scene. The viewport keeps its device for normal editing.
        if (selectionRenderer && walkGpu) walkGpu->discardDocument();
        lastFrame = frame.image;
        lastPixels = frame.pixels;
        sceneFrameDirty = false;
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE")) qInfo("selection %s frame ready",frame.software ? "software" : "Vulkan");
        return true;
    }
    void captureSelectionView(MapEditor::SelectionRefresh& refresh) const {
        if (!isVisible()) return;
        if (kind==Perspective) {
            if (!refresh.frame) refresh.frame = worldFrame();
            return;
        }
        refresh.grids[kind] = SelectionGrid{horizontal(),vertical(),e.viewportHiddenGroups(),e.groupColors,e.drawVertices,
                                            size(),devicePixelRatioF(),scale,gridCenter};
        refresh.grids[kind]->border = tightWireBounds ? 0 : 96;
        refresh.grids[kind]->selecting = e.tool->currentIndex()==Select;
    }
    // Only immutable model assets and a value copy of the grid projection
    // leave the UI thread. The edit and its validation run independently.
    static void prepareModelWires(MapEditor::SelectionRefresh& refresh, const BrushScene& scene,
                                  const MapModels& models, const QSet<int>& points, QVector3D delta) {
        if (points.isEmpty() || std::none_of(refresh.grids.begin(),refresh.grids.end(),
                                             [](const auto& grid) { return grid.has_value(); })) return;
        MovedModelWires moved;
        qint64 remaining = 256*1024;
        for (const auto& point : scene.points) {
            if (!points.contains(point.entity)) continue;
            const auto* source = models.get(point.entity);
            if (!source) continue;
            const auto triangles = source->triangleCount();
            if (!triangles || triangles>remaining) continue;
            remaining -= triangles;
            // Grid poses contain world coordinates. A copy of the previous
            // lazy pose would still describe the old location.
            auto& model = moved[point.entity].model;
            model.mesh = source->mesh;
            model.body = source->body;
            model.sequence = source->sequence;
            model.skin = source->skin;
            model.scale = source->scale;
            model.transform = source->transform;
            model.transform.setColumn(3,QVector4D(point.position+delta,1));
        }
        if (moved.isEmpty()) return;
        for (size_t i=0;i<refresh.grids.size();++i) if (refresh.grids[i]) {
            refresh.modelJobs[i] = QtConcurrent::run([grid=*refresh.grids[i],moved]() mutable {
                const auto project = [&](QVector3D p) -> QPointF {
                    return {grid.size.width()*.5+(p[grid.h]-grid.center[grid.h])*grid.scale,
                            grid.size.height()*.5-(p[grid.v]-grid.center[grid.v])*grid.scale};
                };
                const QRect view(QPoint(),grid.size);
                const qreal ratio = grid.ratio;
                qint64 budget = 24*1024*1024;
                for (auto& wire : moved) {
                    // Retain the image and identity, not a second copy of
                    // every model's triangles in each finished projection.
                    auto pose = wire.model;
                    const auto& mesh = pose.gridMesh();
                    if (mesh.triangles.isEmpty()) continue;
                    const auto bounds = QRectF(project(mesh.low),project(mesh.high)).normalized().adjusted(-2,-2,2,2);
                    if (!bounds.intersects(view)) continue;
                    const bool large = bounds.width()*ratio>256 || bounds.height()*ratio>256;
                    // Large models are normally drawn straight onto the
                    // viewport. Keep its pixel phase and clip at the edges.
                    const QRectF area = large ? QRectF(bounds.intersected(view).toAlignedRect()) : bounds;
                    if (large && ratio!=1) continue;
                    const QSize size(qCeil(area.width()*ratio),qCeil(area.height()*ratio));
                    const auto cost = qint64(size.width())*size.height()*4;
                    if (size.isEmpty() || cost>budget) continue;
                    wire.origin = area.topLeft();
                    wire.image = QImage(size,QImage::Format_ARGB32_Premultiplied);
                    if (wire.image.isNull()) continue;
                    budget -= cost;
                    wire.image.setDevicePixelRatio(ratio);
                    wire.image.fill(Qt::transparent);
                    QPainter painter(&wire.image);
                    painter.setPen(QColor("#ff4545"));
                    if (large) painter.translate(-wire.origin);
                    paintModelTriangles(painter,mesh,large ? QPointF{} : wire.origin,large,view,project);
                }
                return moved;
            });
        }
    }
    static void buildGrid(SelectionGrid& grid, const BrushScene& scene, qsizetype first, qsizetype end) {
        QElapsedTimer clock;
        clock.start();
        grid.wire = projectedWire(scene,grid.hidden,grid.colors,grid.h,grid.v,first,end);
        const auto projected = clock.elapsed();

        const auto pixels = grid.size*grid.ratio + QSize(2*grid.border,2*grid.border);
        if (qint64(pixels.width())*pixels.height()>4*1024*1024) return;
        auto& image = grid.background;
        image = QImage(pixels,QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) return;
        image.setDevicePixelRatio(grid.ratio);
        image.fill(Qt::transparent);
        auto& transform = grid.transform;
        transform.translate(grid.size.width()*.5,grid.size.height()*.5);
        transform.scale(grid.scale,grid.scale);
        transform.translate(-grid.center[grid.h],grid.center[grid.v]);
        grid.origin = transform.map(QPointF())*grid.ratio;
        const auto pad = grid.border/grid.ratio;
        transform *= QTransform::fromTranslate(pad,pad);
        const QRect viewport(QPoint(),image.deviceIndependentSize().toSize());
        if (grid.wire.size()==1 && grid.wire.front().color.alpha()==255 &&
            pixels.width()<=32767 && pixels.height()<=32767) {
            WireWork work;
            paintWireLayer(image,viewport,work,grid.wire.front(),transform,grid.vertices,grid.selecting);
        } else {
            QPainter painter(&image);
            paintWireRuns(painter,transform,viewport,grid.wire,grid.vertices,grid.selecting);
        }
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("selection grid=%d%d project_ms=%lld wire_ms=%lld",grid.h,grid.v,
                  projected,clock.elapsed()-projected);
    }
    void prepareGridWire(bool fresh = false) {
        selectionGrid.reset();
        // A paint marquee uses the stroke layer below. The
        // ordinary wire will validate its own source when needed again.
        if (e.tool->currentIndex()==FacePaint && !faceGrid.strokes.isNull()) return;
        if (e.selectionRefresh && e.selectionRefresh->world && e.selectionRefresh->delayed) return;
        if (kind == Perspective || !isVisible() || e.scene.brushes.size() <= 256) return;
        if (wireSource.isSharedWith(e.scene.brushes) && wireLabels.isSharedWith(e.scene.entityLabels) &&
            wireHidden == e.viewportHiddenGroups() && wireGroupColors == e.groupColors) return;
        if (e.selectionRefresh && (e.selectionRefresh->world ||
            e.selectionRefresh->projectedBrushes.isSharedWith(e.scene.brushes))) {
            auto& grid = e.selectionRefresh->grids[kind];
            if (grid && grid->hidden==e.viewportHiddenGroups() && grid->colors==e.groupColors &&
                grid->h==horizontal() && grid->v==vertical()) {
                if (traceFrames) setProperty("preparedGridBuilds",property("preparedGridBuilds").toInt()+1);
                pendingWire.reset();
                appendedBrushes = 0;
                wireSource = e.scene.brushes;
                wireLabels = e.scene.entityLabels;
                wireHidden = grid->hidden;
                wireGroupColors = grid->colors;
                gridWire = std::move(grid->wire);
                wireImage = std::move(grid->background);
                wireTransform = grid->transform;
                wireOrigin = grid->origin;
                wireScale = grid->scale;
                wireCenters = grid->selecting;
                wireVertices = grid->vertices;
                selectionGrid = std::exchange(grid,std::nullopt);
                auto& job = e.selectionRefresh->modelJobs[kind];
                if (job.isFinished() && !job.isCanceled() && job.resultCount())
                    selectionGrid->modelWires = job.takeResult();
                return;
            }
        }
        if (extendGridWire()) return;
        wireImage = {};
        appendedBrushes = 0;
        wireSource = e.scene.brushes;
        wireLabels = e.scene.entityLabels;
        wireHidden = e.viewportHiddenGroups();
        wireGroupColors = e.groupColors;
        // A changed document needs three independent projections. Share only
        // immutable scene data with the workers, never the pane or a painter.
        pendingWire = QtConcurrent::run(&MapViewport::projectedWire, e.scene, wireHidden,
                                        wireGroupColors, horizontal(), vertical(), qsizetype(0), qsizetype(-1), nullptr);
        openingProjection=nullptr;
        if (fresh && e.scene.brushes.size()>=65536 && sizeof(void*)==8) {
            auto* job=new QFutureWatcher<QVector<WireRun>>(this);
            openingProjection=job;
            connect(job,&QFutureWatcherBase::finished,this,[this,job] {
                job->deleteLater();
                if (openingProjection!=job) return;
                openingProjection=nullptr;
                if (!pendingWire || !wireSource.isSharedWith(e.scene.brushes)) return;
                invalidateCameraBackdrop();
                requestFrame();
            });
            job->setFuture(*pendingWire);
        }
    }
    void refreshHoverCursor() {
        if (underMouse()) updateHoverCursor(mapFromGlobal(QCursor::pos()), QApplication::keyboardModifiers());
    }
    void cancelMouseGesture() {
        cancelVertexPreparation();
        if (scaleDrag) {
            e.hint->setText(scaleDrag->previousHint);
            scaleDrag.reset();
            e.scalePreview.reset();
            e.updateViews();
        }
        draggedRing.reset();
        draggedArrow.reset();
        shiftCopy = ShiftCopy::None;
        draggedStrokePoint = -1;
        dragging = Qt::NoButton;
        adjustingBounds = marquee = moveSelection = panning = false;
        if (spaceHeld) setCursor(Qt::OpenHandCursor); else unsetCursor();
    }
    void interruptMouseGesture() {
        finishGrab(false);
        endRotation();
        if (pendingMarquee) { pendingMarquee.reset(); requestFrame(); }
        if (dragging == Qt::NoButton) return;
        const bool discardPreview = dragging == Qt::LeftButton && !panning &&
            (adjustingBounds || marquee || moveSelection || e.boundsPreview || e.stroke || e.cutLine || !e.handles.isEmpty());
        cancelMouseGesture();
        if (discardPreview) e.clearShape();
    }
    void updateRayOption(bool available) {
        auto* model = qobject_cast<QStandardItemModel*>(modePicker.model());
        auto* item = model->item(modePicker.findData(ViewportLayout::rayMode));
        item->setEnabled(available);
        item->setSelectable(available);
        item->setToolTip(ViewportLayout::rayToolTip(available));
        if (!available) otherLights.reset();
        if (!available && previewLights && previewLights->shadows == WalkLighting::Shadows::HardwareOnly)
            previewLights.reset();
        if (!available && renderStyle() == RenderStyle::RayLighting)
            setMode(ViewportLayout::traditionalMode);
    }
    std::shared_ptr<VulkanRayDevice> viewportRayDevice() {
        if (candidates.isEmpty() || candidates.first() != BrushApi::Vulkan) return {};
        if (!walkGpu) walkGpu = std::make_unique<WalkGpu>(BrushApi::Vulkan);
        return walkGpu->rayDevice();
    }
    void setMode(int mode) {
        if (mode == ViewportLayout::rayMode && !e.workspace->rayAvailable())
            mode = ViewportLayout::traditionalMode;
        if (property("viewMode").toInt() != mode) {
#ifdef GAMS_QA_TRACE
            if (auto* log = QaTrace::forWidget(this)) log->action("view_mode",mode);
#endif
            retireSelectionRenderer();
            clearGridImages();
            // Keep the last 3D lighting preview when comparing it with ordinary textures.
            if (!ViewportLayout::perspectiveModes().contains(mode) ||
                (previewLights && !previewLights->rad.isEmpty() &&
                 !previewLights->lighting.matchesEmissionFile(previewLights->rad)))
                previewLights.reset();
            // Smoothing depends on scene geometry, independent of the active view style.
            interruptMouseGesture();
            unsetCursor();
        }
        kind = mode >= 4 ? Perspective : View(mode);
        if (hasFocus()) {
            e.activePlaneH = kind == Perspective ? 0 : horizontal();
            e.activePlaneV = kind == Perspective ? 1 : vertical();
        }
        setProperty("viewMode", mode);
        if (e.doorLesson) QTimer::singleShot(0, &e, &MapEditor::refreshDoorLesson);
        setAccessibleName(ViewportLayout::modeTitle(mode));
        modePicker.setCurrentIndex(modePicker.findData(mode));
        if (auto* sub = qobject_cast<QMdiSubWindow*>(parentWidget())) sub->setWindowTitle(accessibleName());
        configureRendering();
    }
    bool walking{};
    WalkNavigation navigation;
    void showWalkHint() {
        if (walkMessage.isEmpty()) showNavigation();
        auto key = [&](WalkControls::Action action) { return WalkControls::names(e.walkControls.keys[action]); };
        QString text;
        if (navigation.flying) {
            text = uiText("自由观看 · %1 上升，%2 下降，%3 减速。Tab 打开漫游面板。")
                .arg(key(WalkControls::Jump), key(WalkControls::Crouch), key(WalkControls::Slow));
        } else {
            text = uiText("%1/%2 前后，%3/%4 左右，%5 跳跃，%6 慢走，%7 使用，%8 蹲伏，%9，Esc 返回。")
                .arg(key(WalkControls::Forward), key(WalkControls::Back), key(WalkControls::Left), key(WalkControls::Right),
                     key(WalkControls::Jump), key(WalkControls::Slow), key(WalkControls::Use), key(WalkControls::Crouch),
                     !e.mouseNavigation ? uiText("鼠标导航已关闭") : e.walkMouseLook ? uiText("移动鼠标转向") : uiText("按住右键转向"));
        }
        // Dropping the warning glyph on V can change line height by one
        // pixel, resizing the native surface and rebuilding its attachments.
        if (e.modelWarning->isVisible())
            text += "  " + e.modelWarning->text() + uiText("，可在「地图 → 模型绘制负载」查看。");
        e.hint->setText(text);
    }
    void syncWalkMouse() {
        const bool capture = walking && !walkPaused && e.walkMouseLook && e.mouseNavigation && hasFocus() && isVisible()
                             && isActiveWindow();
        if (capture && !cursorBeforeWalk) {
            cursorBeforeWalk = QCursor::pos();
            grabMouse(Qt::BlankCursor);
            setCursor(Qt::BlankCursor);
            walkCursorAnchor = mapToGlobal(rect().center());
            QCursor::setPos(walkCursorAnchor);
            walkMouse.start();
        } else if (!capture) releaseWalkMouse();
    }
    ViewPacing pacing;
    bool directPresent{};
    QByteArray lastPresentationState;
    QElapsedTimer stateClock;
    void tracePresentation(const char* reason) {
        if (!traceInteraction || kind != Perspective || lastPresentationState == reason) return;
        qInfo("r12state %.9f %s previous_ms=%.3f",interactionTime(),reason,
              stateClock.isValid() ? stateClock.nsecsElapsed()/1.e6 : 0.);
        stateClock.start();
        lastPresentationState = reason;
    }
    void stopPresentation() {
        compactPresentation.stop();
        lastCompact.invalidate();
        tracePresentation("inactive");
        pacing.reset();
        if (walkGpu) walkGpu->configurePresentation(nullptr);
        if (property("vulkanPresented").toBool()) setProperty("vulkanPresented", false);
    }
    // Only selections whose entire highlight is produced by the scene pass
    // may cover the QWidget. Point handles and facing arrows are Qt layers.
    bool sceneSelectionOnly() const {
        if (!e.regionPoints.isEmpty() || e.doorLink) return false;
        if (e.solids.isEmpty()) return e.entity < 0;
        const auto* draft = e.studio.activeDraft();
        if (!draft || !camera.largeCache || !e.staticBrushCacheEnabled || e.handlePreview || e.scalePreview ||
            e.liveTextureLights || (!e.surfacePreview.empty() && e.tool->currentIndex()!=FacePaint) ||
            (renderStyle()!=RenderStyle::Textured && renderStyle()!=RenderStyle::Shaded &&
             renderStyle()!=RenderStyle::Flat && renderStyle()!=RenderStyle::Wireframe &&
             renderStyle()!=RenderStyle::LegacyLighting && renderStyle()!=RenderStyle::RayLighting)) return false;
        // A multi-owner marquee can also be entirely GPU-drawn. Only trust
        // the guide list for this exact selection and FGD revision.
        if (e.solids.size()>=denseOutlineThreshold && currentDirectionGuides(*draft))
            return e.views.first()->directionGuides->arrows.isEmpty();
        const auto owner = e.selectedEntity();
        return owner >= 0 && draft->firstValue(owner,"classname") == "worldspawn" &&
               entityFacing(*draft,owner,e.studio.catalog(),true).isNull();
    }
    const char* presentationBlocker() const {
#ifdef Q_OS_WIN
        if (!directPresent) return "disabled";
        if (!e.nativePixels || e.powerSaving || e.supersample) return "resolution";
        QPoint offset;
        const auto* device = redirected(&offset);
        // QWidget::grab redirects to a pixmap, even before the first window
        // paint. A backing store has no usable paint device at that point.
        if (sharedPainter() || (device && device->devType() == QInternal::Pixmap)) return "capture";
        if (!isVisible() || !window()->windowHandle() || window()->isMinimized() ||
            QApplication::platformName() != "windows") return "window";
        if (device) {
            auto* store = backingStore();
            if (!window()->windowHandle()->isExposed() || !store || !store->handle() ||
                device != store->paintDevice()) return "capture";
        }
        // F5 suppresses editor handles, selection and rulers. Its own HUD
        // is composited on the swapchain, even if a tool was active on entry.
        if (walking) return nullptr;
        const bool translation = !walking && !e.selectionDelta.isNull() && !e.solids.isEmpty() &&
                                 !e.previewEdges.isEmpty() && !e.handlePreview;
        if (e.boundsPreview || (!e.selectionDelta.isNull() && !translation)) return "drag";
        if (e.cutLine || e.stroke || e.shapePreview || e.rockPreview || (!e.previewEdges.isEmpty() && !translation) ||
            !e.visibleCurveEdges.isEmpty() || !e.dockPreviewCandidates.isEmpty() || rotation || e.problemMarker ||
            e.pendingShape || e.pasteSolids || e.pastePointStamp ||
            (e.tool->currentIndex() != Select && e.tool->currentIndex() != FacePaint) ||
            (e.drawLinks && !e.entityLinks.visible.isEmpty()) || (e.ruler && e.ruler->isChecked()) ||
            (e.pointLinkButton && e.pointLinkButton->isChecked())) return "edit-guides";
        if (!sceneSelectionOnly()) return "selection-guides";
        return nullptr;
#else
        return "platform";
#endif
    }
    bool allowPresentation() const { return !presentationBlocker(); }
    void paintWalkBadge(QPainter& p) const {
        if (!navigation.flying && simulation->waterLevel()==3)
            p.fillRect(rect(),QColor(5,92,157,66));
        if (walkNavigation.isVisible()) return;
        const auto title = ViewportLayout::modeTitle(property("viewMode").toInt()) +
                           uiText(" · 行走    ") + position(camera.eye);
        const QRect badge(7,6,p.fontMetrics().horizontalAdvance(title)+14,22);
        p.fillRect(badge,QColor(22,26,31,220));
        p.setPen(Qt::white);
        p.drawText(badge,Qt::AlignCenter,title);
    }
    struct HudLabel {
        QString text;
        QRect rect;
        QFont font;
        qint64 palette;
        Qt::LayoutDirection direction;
        bool visible, enabled;
        bool operator==(const HudLabel&) const = default;
    };
    struct WalkHud {
        HudLabel navigation, speed, fps;
        bool submerged;
        bool operator==(const WalkHud&) const = default;
    };
    std::optional<WalkHud> lastHud;
    QImage hudImage, hudBackground;
    struct PreparedLabel { HudLabel state; QImage pixels; };
    std::array<PreparedLabel,3> preparedLabels{};
    bool hudPrimed{};
    static HudLabel labelState(const QLabel& l) {
        return {l.text(),l.geometry(),l.font(),l.palette().cacheKey(),
                l.layoutDirection(),l.isVisible(),l.isEnabled()};
    }
    void prepareWalkLabels() {
        if (hudPrimed || !directPresent || walking || kind!=Perspective) return;
        hudPrimed=true;
        QTimer::singleShot(0,this,[this] {
            if (walking || !isVisible() || kind!=Perspective) return;
            // Render the normal starting state while the labels are hidden.
            // The first walk may instead start underwater or at a saved point.
            showNavigation({},window()->width());
            walkFpsReadout.setText(QStringLiteral("— FPS"));
            walkSpeedReadout.setText(groundSpeedText(0,{}));
            walkSpeedReadout.adjustSize();
            int i=0;
            for (auto* label : {&walkNavigation,&walkFpsReadout,&walkSpeedReadout}) {
                auto& entry=preparedLabels[i++];
                const auto ratio=devicePixelRatioF();
                entry.pixels=QImage(label->size()*ratio,QImage::Format_RGBA8888_Premultiplied);
                if (entry.pixels.isNull()) continue;
                entry.pixels.setDevicePixelRatio(ratio);
                entry.pixels.fill(Qt::transparent);
                QPainter painter(&entry.pixels);
                painter.setFont(font());
                label->render(&painter,QPoint(),{},QWidget::DrawChildren);
                entry.state=labelState(*label);
                entry.state.visible=true;
            }
        });
    }
    // Paint the same Qt guides into a transparent texture. Limit the walking
    // upload to the HUD rows. A failed allocation must keep the QWidget path.
    QImage presentationGuides(QSize pixels, const DoorPreviews::Frame& doors, bool showLoading = false) {
        const auto ratio = devicePixelRatioF();
        std::optional<WalkHud> hud;
        if (walking) {
            const int bottom = std::max({28,walkSpeedReadout.geometry().bottom()+1,
                walkFpsReadout.geometry().bottom()+1,walkNavigation.geometry().bottom()+1});
            // The compositor extends the last plain row over the rest of the view.
            pixels.setHeight(std::min(pixels.height(),qCeil(bottom*ratio)+2));
            // The fallback badge includes the live position. Cache only the
            // normal label layout, including the underwater background.
            if (walkNavigation.isVisible()) {
                hud = WalkHud{labelState(walkNavigation),labelState(walkSpeedReadout),labelState(walkFpsReadout),
                              !navigation.flying && simulation->waterLevel()==3};
                if (hudImage.size()!=pixels || hudImage.devicePixelRatio()!=ratio)
                    lastHud.reset();
                if (lastHud==hud) return hudImage;
            }
        }
        // In flight only the coordinate label changes on most steps. Keep
        // its backing pixels intact and preserve the original order on overlap.
        const bool separateSpeed = hud && !hud->speed.rect.intersects(hud->fps.rect);
        const bool reuse = separateSpeed && lastHud && !hudBackground.isNull() &&
            hud->navigation==lastHud->navigation && hud->fps==lastHud->fps &&
            hud->submerged==lastHud->submerged;
        QImage overlay = reuse ? hudBackground.copy() : QImage(pixels,QImage::Format_RGBA8888_Premultiplied);
        if (overlay.isNull()) return {};
        if (!reuse) {
            overlay.setDevicePixelRatio(ratio);
            overlay.fill(Qt::transparent);
        }
        QPainter painter(&overlay);
        painter.setFont(font());
        auto drawLabel = [&](QLabel& label) {
            if (!label.isVisible()) return;
            const auto& entry=preparedLabels[&label==&walkNavigation ? 0 : &label==&walkFpsReadout ? 1 : 2];
            if (!entry.pixels.isNull() && entry.pixels.devicePixelRatio()==ratio && ratio==qRound(ratio)) {
                auto state=labelState(label);
                state.rect.moveTopLeft(entry.state.rect.topLeft());
                if (state==entry.state) {
                    if (traceFrames && qEnvironmentVariableIsSet("GAMS_VERIFY_HUD")) {
                        QImage check(entry.pixels.size(),entry.pixels.format());
                        check.setDevicePixelRatio(ratio);
                        check.fill(Qt::transparent);
                        QPainter live(&check);
                        live.setFont(font());
                        label.render(&live,QPoint(),{},QWidget::DrawChildren);
                        live.end();
                        qInfo("hud pixels %s equal=%d",qPrintable(label.objectName()),int(check==entry.pixels));
                    }
                    painter.drawImage(label.pos(),entry.pixels);
                    return;
                }
            }
            label.render(&painter,label.pos(),{},QWidget::DrawChildren);
        };
        if (!walking) {
            doors.draw(painter);
            drawPreviewEdges(painter);
            captions.draw(painter);
            drawTransformHandles(painter);
            if (showLoading) drawLoadingBadge(painter);
        } else {
            if (!reuse) {
                paintWalkBadge(painter);
                drawLabel(walkNavigation);
                if (!separateSpeed) drawLabel(walkSpeedReadout);
                drawLabel(walkFpsReadout);
                hudBackground = separateSpeed ? overlay.copy() : QImage{};
            }
            if (separateSpeed) drawLabel(walkSpeedReadout);
        }
        painter.end();
        if (hud) {
            lastHud = std::move(hud);
            hudImage = overlay;
        }
        return overlay;
    }
    // Lower explicit caps retain demand-driven idle rendering and the
    // existing animation timer, including the power-saving profile.
    bool walkPacesRendering() const { return walking && (!e.maxFps || e.maxFps>=1000/walkStepMs); }
    void configureAnimation() {
        if (walkPacesRendering()) {
            animationTimer.stop();
            if (!animationClock.isValid()) animationClock.start();
            return;
        }
        if (kind == Perspective && (e.textureAnimation || e.animateModels || e.dynamicSky || e.models.animatedSprites)) {
            if (!animationClock.isValid()) animationClock.start();
            if (activity.suspended()) {
                animationTimer.stop();
                return;
            }
            const bool vulkan = !candidates.isEmpty() && candidates.first() == BrushApi::Vulkan;
            // A lone low-rate sprite or a map with only animated WADs
            // need not wake the editor at the movement rate.
            const bool continuous = vulkan && ((e.models.animatedSprites && e.models.spriteTimelines() > 1) ||
                (e.animateModels && std::any_of(e.modelPoints.cbegin(),e.modelPoints.cend(),[&](const ScenePoint& point) {
                    const auto* model = e.models.get(point.entity);
                    return model && model->sequence >= 0 && model->sequence < model->mesh->sequences.size() &&
                           model->mesh->sequences[model->sequence].frames > 1;
                })));
            const auto normal = ViewPacing::animationInterval(vulkan,e.models.animatedSprites,continuous,e.maxFps);
            const auto interval = activity.quiet() ? std::max(normal,ViewportActivity::quietMs) : normal;
            const auto type = continuous && !activity.quiet() ? Qt::PreciseTimer : Qt::CoarseTimer;
            if (!animationTimer.isActive() || animationTimer.interval()!=interval || animationTimer.timerType()!=type) {
                animationTimer.setTimerType(type);
                animationTimer.start(interval);
            }
        } else animationTimer.stop();
    }
    void configureRendering() {
        // The same perspective pane is resized in place by F5. Keep its
        // native child alive until the next frame rechecks presentation.
        if (!switchingWalk || kind != Perspective) stopPresentation();
        directPresent = userPreferences::store().value("editor/render/directPresent",true).toBool();
        detailTimer.stop();
        zoomLayers.clear();
        lastFrame = {};
        configureAnimation();
        lastPixels = {};
        pickFrame.reset();
        walkCadence={};
        timer.setInterval(walkStepMs);
        requestFrame();
    }
    bool navigationPending{};
    void requestNavigationPaint(bool immediate, bool flushPartial = false) {
        sceneFrameDirty = true;
        // Keep the synchronous full repaint on an isolated notch. On
        // consecutive moves the native child presents the whole frame, so
        // Qt only needs a paint notification behind it.
        if (walkGpu && walkGpu->presented() && allowPresentation() && !e.maxFps &&
            !testAttribute(Qt::WA_WState_InPaintEvent) && window()->windowHandle()->isExposed() &&
            lastPixels == frameSize()) {
            auto clip = visibleRegion();
            if (modePicker.isVisible()) clip -= modePicker.geometry();
            if (!clip.isEmpty()) {
                if (immediate) repaint();
                else {
                    const QRect pixel(clip.begin()->topLeft(),QSize(1,1));
                    if (flushPartial) repaint(pixel);
                    else update(pixel);
                }
                return;
            }
        }
        requestFrame();
    }
    void cameraMoved(bool wheel = false, bool paintingWalk = false) {
        mapMemory::navigation();
        if (grabMove) updateGrab();
        if (kind == Perspective && (moveSelection || scaleDrag)) interruptMouseGesture();
        e.lastCameraView = this;
        if (!walking) {
            e.lastNavigationInCamera = true;
            e.editNavigationClock.start();
            // Refresh the point-picking image once the camera has settled.
            if (!e.scene.points.isEmpty()) detailTimer.start();
        }
        if (e.followCamera) e.center = camera.eye;
        const bool guide = e.drawCamera || e.tool->currentIndex() == CameraTool;
        if (e.followCamera || guide) updateGridNavigation({}, false, guide, e.followCamera);
        if (paintingWalk) {
            sceneFrameDirty = true;
            return;
        }
        // F5 has its own presentation clock. Queue one full update together with
        // the HUD instead of a separate timed, one-pixel navigation update.
        if (!walking && !e.maxFps && walkGpu && walkGpu->presented() && allowPresentation()) {
            // Keep the existing single-shot repaint timer. A newer camera
            // update must not keep pushing a scheduled frame into the future.
            const bool isolatedWheel = wheel && pacing.isolated();
            const auto schedule = pacing.navigationDelay(window()->windowHandle());
            if (schedule.ticks) {
                if (!repaintTimer.isActive()) {
                    navigationPending = true;
                    repaintTimer.start(schedule.ticks);
                }
                return;
            }
            requestNavigationPaint(isolatedWheel,wheel && schedule.flushPartial);
            return;
        }
        requestFrame();
    }
    QVector3D playerOrigin() const { return walkOrigin; }
    const BrushScene& prepareWalk(const MapDraft& draft) {
        return simulation.emplace(draft, e.isolatedGroup.isEmpty() && e.hiddenEntities.isEmpty() && e.hiddenBrushes.isEmpty() &&
            !e.layers.groups.values().contains(false) && !e.cordonEnabled ? e.scene :
            BrushScene::build(draft, &e.studio.catalog()), e.previewRadPath, e.walkControls.game, &walkWorld).scene();
    }
    // Give the event loop a turn between the updated grid and an expensive
    // 3D upload. Direct presentation has no backing image to draw meanwhile.
    void separateSelectionFrame() {
        if (kind==Perspective && isVisible() && !walking && !lastFrame.isNull() &&
            !e.maxFps && e.scene.brushes.size()>=32768)
            selectionFrame.start(16);
    }
    void requestFrame(bool boundsOnly = false) {
        if (e.pointLinkButton && !e.pointLinkButton->isChecked()) {
            discardLink();
            pointLinkData.reset();
            linkMarkers.clear();
            linkSurface.clear();
        }
        if (!walking) walkWorld.invalidateIfChanged(e.scene);
        if (vertexMesh && e.tool->currentIndex()!=Vertex) vertexMesh.reset();
        if (vertexDrag && e.tool->currentIndex()!=Vertex) vertexDrag.reset();
        // A new grid drag can start before the previous commit's 3D upload.
        // Keep its live outline responsive and refresh after a short pause.
        if (boundsOnly && selectionFrame.isActive() && !e.regionPoints.isEmpty() &&
            (e.handlePreview || !e.selectionDelta.isNull()) && !e.lastNavigationInCamera)
            selectionFrame.start(detailTimer.interval());
        if (!boundsOnly) selectionFrame.stop();
        if (!boundsOnly) sceneFrameDirty = true;
        pickIndex.discardIfStale(e.brushScene().brushes);
        if (inPerspectivePick && !e.maxFps && walkGpu && walkGpu->isVulkan() && isVisible()) {
            // Coalesce selection changes in this mouse event. A normal Qt
            // UpdateRequest can sit behind three expensive grid paints.
            if (!pickPaintPending) {
                pickPaintPending = true;
                QMetaObject::invokeMethod(this,[this] {
                    if (std::exchange(pickPaintPending,false) && isVisible()) repaint();
                },Qt::QueuedConnection);
            }
            return;
        }
        QWidget::update();
    }
    void discardDocument() {
        openingProjection=nullptr;
        openingRequested = kind==Perspective;
        opening.reset();
        if (property("openingPreview").toBool()) setProperty("openingPreview",false);
        if (property("openingPlanesReused").toBool()) setProperty("openingPlanesReused",false);
        captions = {};
        faceGrid = {};
        // Project binding clears the console. Report the first frame of a
        // replacement document even when the renderer itself is reused.
        reportedRenderer.clear();
        reportedWalking = false;
        walkWorld = {};
        stopPresentation();
        retireSelectionRenderer();
        if (walkGpu) walkGpu->discardDocument();
        directionGuides.reset();
        vertexMesh.reset();
        vertexDrag.reset();
        gridDirections.reset();
        pickFrame.reset();
        pickIndex = {};
        clearGridImages();
        previewLights.reset();
        otherLights.reset();
        smoothingGroups = {};
        lastFrame = {};
        lastPixels = {};
    }
    void resetRenderer() {
        retireSelectionRenderer();
        previewLights.reset();
        otherLights.reset();
        walkGpu.reset();
        candidates = rendererCandidates(e.viewRenderer);
        reportedRenderer.clear();
        reportedWalking = false;
        configureRendering();
        if (kind == Perspective) requestFrame();
    }
    bool switchingWalk{};
    void walk(bool active) {
        detailTimer.stop();
        zoomLayers.clear();
        flyTimer.stop();
        walking = active;
        lastHud.reset();
        hudImage = {};
        hudBackground = {};
        walkTurnPending = false;
        resetWalkView();
        navigation.flying = false;
        walkNavigation.setVisible(active);
        // The editor and walker share the same renderer and uploaded textures.
        if (!walkGpu) candidates = rendererCandidates(e.viewRenderer);
        configureRendering();
        modePicker.setVisible(!active);
        velocity = {};
        if (active) updateWalkSpeed();
        walkSpeedReadout.setVisible(active);
        walkFrameCount = 0;
        walkSampleStartMs = 0;
        walkFpsReadout.setText(QStringLiteral("— FPS"));
        walkFpsReadout.setVisible(active);
        simulatedMs = 0;
        clearNavigationInput();
        if (dragging == Qt::RightButton) dragging = Qt::NoButton;
        if (active) {
            navigation.automatic = {camera.eye, camera.yaw, camera.pitch};
            if (navigation.spawn && navigation.available(simulation->scene(), *navigation.spawn)) {
                camera.eye = navigation.spawn->origin;
                camera.yaw = navigation.spawn->yaw;
                camera.pitch = navigation.spawn->pitch;
            } else if (navigation.spawn) {
                navigation.spawn.reset();
                showNavigation(uiText("出生点被挡住，已恢复默认。"));
            }
            setFocus();
            walkOrigin = camera.eye;
            camera.eye.setZ(walkOrigin.z() + simulation->walker().viewOffset);
            walkFallLimit = simulation->initialFallLimit(walkOrigin.z());
            elapsed.start();
            resetWalkView();
            if (!activity.suspended()) timer.start();
        } else {
            walkMessage.clear();
            timer.stop();
            simulation.reset();
        }
        syncWalkMouse();
        requestFrame();
    }

    QString textureUnderCursor(QPointF pos) const {
        const auto hit = surfaceHit(pos);
        return hit ? hit->texture : QString{};
    }
    void beginTextureLightPreview() {
        const int mode = property("viewMode").toInt();
        if (mode != ViewportLayout::traditionalMode && mode != ViewportLayout::rayMode) {
            beforeTextureLights = mode;
            setMode(ViewportLayout::traditionalMode);
        }
        previewLights.reset();
    }
    void endTextureLightPreview() {
        previewLights.reset();
        if (beforeTextureLights) setMode(*beforeTextureLights);
        beforeTextureLights.reset();
        requestFrame();
    }
    // A pick can refresh actions and labels several times. Resolve the final selection
    // once on the next Qt turn, before the next 3D pick if events arrive back-to-back.
    bool queueCoachRefresh() {
        if (!inPerspectivePick) return false;
        if (!coachPending) {
            coachPending = true;
            QTimer::singleShot(0, this, [this] { flushCoach(); });
        }
        return true;
    }
  private:
    bool inPerspectivePick{}, coachPending{}, pickPaintPending{};
    void flushCoach() {
        if (!coachPending) return;
        coachPending = false;
        if (e.isVisible() && e.questions && e.questions->isVisible()) e.refreshDoorLesson();
    }
    std::optional<int> beforeTextureLights;
    MapEditor& e;
    View kind;
    QComboBox modePicker{this};
    QLabel walkSpeedReadout{this};
    QLabel walkNavigation{this};
    QString walkMessage;
    QElapsedTimer messageClock;
    bool walkPaused{};
    QLabel walkFpsReadout{this};
    int walkFrameCount{};
    qint64 walkSampleStartMs{};
    QVector3D handleAnchor;
    bool movingCutStart{};
    QPointF press, last;
    float practiceYaw{};
    struct ScaleDrag {
        int entity;
        float initial;
        QPointF handleOffset; // Empty for the existing vertical Alt-drag gesture.
        QString previousHint;
    };
    std::optional<ScaleDrag> scaleDrag;
    float scaleAt(QPointF cursor) const {
        const auto& drag = *scaleDrag;
        double factor;
        if (drag.handleOffset.isNull()) {
            const double pixels = press.y()-cursor.y();
            if (std::abs(pixels) < 1) return drag.initial;
            factor = std::exp2(std::clamp(pixels/80.,-10.,10.));
        } else {
            const double length = std::hypot(drag.handleOffset.x(),drag.handleOffset.y());
            const double pixels = QPointF::dotProduct(cursor-press,drag.handleOffset)/length;
            if (std::abs(pixels) < QApplication::startDragDistance()) return drag.initial;
            factor = 1 + pixels/length;
        }
        return std::clamp(float(drag.initial*factor),.01f,100.f);
    }
    QPointF scaleHandleOffset(QPointF origin) const {
        auto leg = [](double position, double span) {
            const double remaining = span-position;
            if (remaining >= 82 || remaining >= position) return std::clamp(remaining-10.,0.,72.);
            return -std::clamp(position-10.,0.,72.);
        };
        return {leg(origin.x(),width()),leg(origin.y(),height())};
    }
    Qt::MouseButton dragging{Qt::NoButton};
    QVector3D startWorld, dragAnchor;
    float dragDepth{};
    struct MoveArrow {
        int axis;
        QPointF origin, direction;
        float unitsPerPixel;
        QPointF tip() const { return origin + direction * 48; }
        QPointF labelCenter() const { return tip() + direction * 11; }
    };
    std::optional<MoveArrow> draggedArrow;
    int draggedStrokePoint = -1;
    double startCrestCoordinate = 0, startPointHeight = 0;
    bool leftStrokeStart{};
    // Project a world-axis circle into an ellipse in logical screen pixels. Keep a slim
    // minor axis even edge-on so that the front and back arcs can both be grabbed.
    struct RotationRing {
        int axis;
        QPointF center, major, minor;
        QPainterPath path() const {
            QPainterPath circle;
            circle.addEllipse(QPointF{},1,1);
            return QTransform(major.x(),major.y(),minor.x(),minor.y(),center.x(),center.y()).map(circle);
        }
        double angleAt(QPointF cursor) const {
            const auto offset = cursor-center;
            return qRadiansToDegrees(std::atan2(QPointF::dotProduct(offset,minor)/QPointF::dotProduct(minor,minor),
                                                QPointF::dotProduct(offset,major)/QPointF::dotProduct(major,major)));
        }
    };
    struct RingDrag {
        RotationRing ring;
        double lastAngle, accumulated{}, degrees{};
        bool started{};
    };
    std::optional<RingDrag> draggedRing;
    static void translateGeometry(SceneBrush& moved, const SceneBrush& original, QVector3D delta, bool lock) {
        moved.low = original.low+delta;
        moved.high = original.high+delta;
        for (qsizetype j=0;j<original.bevels.size();++j) {
            const auto& plane = original.bevels[j];
            moved.bevels[j].distance = plane.distance+QVector3D::dotProduct(plane.inward,delta);
        }
        for (qsizetype j=0;j<original.faces.size();++j) {
            const auto& src = original.faces[j];
            auto& face = moved.faces[j];
            face.distance = src.distance+QVector3D::dotProduct(src.inward,delta);
            face.shift = src.shift;
            if (lock)
                face.shift -= QPointF(QVector3D::dotProduct(src.u,delta),QVector3D::dotProduct(src.v,delta));
            auto* vertices = face.vertices.data();
            for (qsizetype k=0;k<src.vertices.size();++k) vertices[k] = src.vertices[k]+delta;
        }
    }
    std::optional<GrabMove> grabMove;

    const GrabMove* activeGrab() const {
        if (e.grabView && e.grabView->grabMove) return &*e.grabView->grabMove;
        const auto* job = static_cast<SelectionWatcher*>(e.pendingSelection.data());
        return job && job->dropped ? &*job->dropped : nullptr;
    }
    const MapModels& displayModels() const {
        const auto* grab = activeGrab();
        return grab && grab->models ? *grab->models : e.models;
    }

    bool grabCurrent() const {
        const auto* draft = e.studio.activeDraft();
        return grabMove && draft && draft->documentId() == grabMove->document &&
            draft->revision() == grabMove->revision && kind == Perspective && !walking &&
            e.tool->currentIndex() == Select && !e.placing() && !e.pendingSelection;
    }
    void finishGrab(bool commit) {
        if (!grabMove) return;
        const auto delta = grabMove->delta;
        const bool apply = commit && grabCurrent() && !delta.isNull();
        const auto cursor = grabMove->cursor;
        e.hint->setText(grabMove->previousHint);
        // Validate even small G drops off the UI thread on large maps.
        // Preserve the existing whole-world preview for very large selections.
        const bool defer = apply && !e.solids.isEmpty() && e.scene.brushes.size()>=1024 &&
                           e.solids.size()<boundsPreviewThreshold;
        if (defer) e.transformSelection(delta,0,MapEditor::SelectionGesture::Drag);
        e.grabView.clear();
        grabMove.reset();
        if (cursor && mouseGrabber() == this) releaseMouse();
        if (cursor && isActiveWindow()) QCursor::setPos(*cursor);
        unsetCursor();
        if (defer) return;
        e.updateViews();
        if (!apply) return;
        if (!e.solids.isEmpty()) {
            e.transformSelection(delta,0,MapEditor::SelectionGesture::Drag);
        } else {
            auto& draft = *e.studio.activeDraft();
            auto points = selectedPoints();
            if (auto origins = pointOrigins(draft,points))
                applyPointMove(draft,std::move(points),std::move(*origins),coords(delta));
        }
    }
    void updateGrab() {
        if (!grabCurrent()) { finishGrab(false); return; }
        // Recompute from the initial pivot. Turning and reversing the wheel must not accumulate drift.
        const float step = e.gridSnap && e.snapSelection ? gridSize() : 0;
        const auto delta=grabOffset(grabMove->pivot,camera.eye,camera.forward(),grabMove->distance,step);
        auto& grab = *grabMove;
        if (delta != grab.delta) {
            grab.delta = delta;
            grab.moving.brushes.clear();
            grab.moving.points.clear();
            // Render the selection itself once, at the same coordinates in every pane.
            // Always read the original geometry, even after hundreds of wheel events.
            for (int i : std::as_const(grab.subset)) {
                translateGeometry(grab.scene.brushes[i],e.scene.brushes.at(i),delta,e.textureMoveLock);
                grab.moving.brushes.append(grab.scene.brushes.at(i));
            }
            for (int i : std::as_const(grab.pointIndices)) {
                auto& point = grab.scene.points[i];
                point.position = e.scene.points.at(i).position + delta;
                if (grab.models) grab.models->placeModel(point.entity,point.position);
                grab.moving.points.append(point);
            }
            for (auto* pane : e.workspace->allViews()) static_cast<MapViewport*>(pane)->requestFrame();
        }
        requestFrame();
    }
    bool startGrab(const GrabCommand* queued = nullptr) {
        const auto* draft = e.studio.activeDraft();
        if (!draft || e.grabView || kind != Perspective || walking || rotation || dragging != Qt::NoButton ||
            e.tool->currentIndex() != Select || e.placing() || e.pendingSelection || e.editingSegments() ||
            e.pointLinkButton->isChecked() || e.ruler->isChecked() || e.boundsPreview || e.pendingShape ||
            e.handlePreview || e.problemSolo || !e.selectionDelta.isNull()) return false;
        auto bounds = e.selectionBounds;
        const auto points = selectedPoints();
        if (!points.isEmpty()) {
            const auto origins = pointOrigins(*draft,points);
            if (!origins) return false;
            for (const auto& origin : *origins) {
                const auto& v = origin.position;
                const QVector3D p{float(v[0]),float(v[1]),float(v[2])};
                if (!bounds) bounds = MapEditor::Bounds{p,p};
                for (int axis=0; axis<3; ++axis) {
                    bounds->low[axis] = std::min(bounds->low[axis],p[axis]);
                    bounds->high[axis] = std::max(bounds->high[axis],p[axis]);
                }
            }
        }
        if (!bounds) return false;
        const auto pivot = (bounds->low + bounds->high)*.5f;
        const auto start=queued ? queued->start : camera.eye;
        grabMove.emplace(GrabMove{draft->documentId(),draft->revision(),pivot,
            std::max(8.f,(pivot-start).length()),{},e.hint->text(),{},e.scene,{},{},{},e.scene,{}});
        if (queued) for (float distance : queued->wheel)
            grabMove->distance = std::clamp(grabMove->distance-distance,8.f,262144.f);
        // Start from the same mesh that Vulkan just displayed. Moving the
        // subset detaches this preview, never the editable scene.
        if (!e.pointRenderBrushes.isEmpty()) grabMove->scene.brushes = e.pointRenderBrushes;
        e.grabView = this;
        grabMove->moving.entityLabels = e.scene.entityLabels;
        // Cache scene indices for the life of this selection and revision.
        if (!e.solids.isEmpty()) {
            grabMove->subset.reserve(e.solids.size());
            grabMove->moving.brushes.reserve(e.solids.size());
            for (int i=0; i<e.scene.brushes.size(); ++i) {
                const auto& b = e.scene.brushes.at(i);
                if (!e.solids.contains({b.entity,b.index})) continue;
                grabMove->subset.append(i);
                grabMove->moving.brushes.append(b);
            }
            const auto& subset = grabMove->subset;
            if (!subset.isEmpty() && subset.last()-subset.first()+1==subset.size())
                grabMove->background.brushes.remove(subset.first(),subset.size());
            else grabMove->background.brushes.removeIf([&](const SceneBrush& b) {
                return e.solids.contains({b.entity,b.index});
            });
        }
        if (!points.isEmpty()) {
            for (int i=0; i<e.scene.points.size(); ++i) {
                const auto id = e.scene.points.at(i).entity;
                if (!points.contains(id)) continue;
                grabMove->pointIndices.append(i);
                grabMove->moving.points.append(e.scene.points.at(i));
                if (!grabMove->models && e.models.get(id)) grabMove->models = e.models.copyForMovement();
            }
            grabMove->background.points.removeIf([&](const ScenePoint& point) { return points.contains(point.entity); });
        }
        e.updateViews();
        last = mapFromGlobal(QCursor::pos());
        if (e.mouseNavigation && hasFocus() && isActiveWindow()) {
            grabMove->cursor = QCursor::pos();
            grabMouse(Qt::BlankCursor);
            setCursor(Qt::BlankCursor);
        }
        e.hint->setText(uiText("G 移动 · 鼠标转向 · WASD 移动 · 滚轮调距离 · 左键放下 · 右键或 Esc 取消"));
        updateGrab();
        return true;
    }
    void drawGrab(QPainter& p) const {
        const auto center = rect().center();
        const auto label = QStringLiteral("G   %1").arg(qRound(grabMove->distance));
        const auto width = p.fontMetrics().horizontalAdvance(label)+22;
        const QRect box(center.x()-width/2,height()-39,width,26);
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(16,22,31,220));
        p.drawRoundedRect(box,6,6);
        p.setPen(QColor("#ffd36b"));
        p.drawText(box,Qt::AlignCenter,label);
        p.setBrush(Qt::NoBrush);
        for (int pass=0; pass<2; ++pass) {
            p.setPen(QPen(pass ? QColor("#ffd36b") : QColor("#12171f"),pass ? 1.5 : 4));
            p.drawEllipse(center,5,5);
            p.drawPoint(center);
        }
        p.restore();
    }

    struct RotationSession {
        QUuid document;
        quint64 revision;
        BrushKeys solids;
        int entity;
        QVector3D pivot;
        EntityRotation orientation;
        int axis{-1};
        QString input;
        double degrees{};
        bool aiming{};
    };
    std::optional<RotationSession> rotation;

    bool startRotation() {
        const auto* draft = e.studio.activeDraft();
        if (!draft || kind != Perspective || walking || dragging != Qt::NoButton ||
            e.tool->currentIndex() != Select || e.placing() || e.pointLinkButton->isChecked() ||
            e.editingSegments() || e.boundsPreview || e.pendingShape) return false;
        RotationSession state{draft->documentId(), draft->revision(), e.solids, e.entity};
        if (!e.solids.isEmpty() && e.selectionBounds) {
            state.pivot = (e.selectionBounds->low + e.selectionBounds->high) * .5f;
        } else {
            const auto point = std::find_if(e.scene.points.cbegin(), e.scene.points.cend(),
                [&](const ScenePoint& p) { return p.entity == e.entity; });
            if (point == e.scene.points.cend()) return false;
            const auto& type = point->classname;
            const auto& catalog = e.studio.catalog();
            const bool light = type == "light_spot" || type == "light_environment";
            if (type == "light" || (!light && !e.models.get(e.entity) && !catalog.field(type,"angles") &&
                !catalog.field(type,"angle") && draft->firstValue(e.entity,"angles").isEmpty() &&
                draft->firstValue(e.entity,"angle").isEmpty() && !type.startsWith("info_player") &&
                !point->isTeleportDestination() && type != "cycler")) {
                e.hint->setText(uiText("这个点实体没有可调整的朝向。"));
                return true;
            }
            if (light && !draft->firstValue(e.entity,"target").isEmpty()) {
                e.hint->setText(uiText("这盏灯跟随目标实体。移动目标即可改变照射方向。"));
                return true;
            }
            state.pivot = point->position;
            state.orientation = EntityRotation::read(*draft, e.entity, catalog, e.models.get(e.entity) && e.models.invertPitch);
        }
        rotation = state;
        requestFrame();
        return true;
    }
    bool rotationCurrent() const {
        const auto* draft = e.studio.activeDraft();
        return rotation && draft && rotation->document == draft->documentId() && rotation->revision == draft->revision() &&
            rotation->solids == e.solids && rotation->entity == e.entity && e.tool->currentIndex() == Select && !walking;
    }
    void endRotation() {
        if (!rotation) return;
        rotation.reset();
        draggedRing.reset();
        dragging = Qt::NoButton;
        e.handlePreview.reset();
        e.modelRotationPreview.reset();
        unsetCursor();
        e.updateViews();
    }
    std::optional<std::array<RotationRing,3>> rotationRings() const {
        if (!rotationCurrent() || rotation->aiming) return {};
        const auto center = handleScreen(rotation->pivot);
        if (!center) return {};
        std::array<RotationRing,3> rings;
        const auto f = camera.forward(), r = camera.right(), up = QVector3D::crossProduct(r,f);
        for (int axis = 0; axis < 3; ++axis) {
            QVector3D normal;
            normal[axis] = 1;
            auto tangent = QVector3D::crossProduct(f,normal);
            tangent = tangent.lengthSquared() < 1e-8f ? r : tangent.normalized();
            const QPointF major(QVector3D::dotProduct(tangent,r),-QVector3D::dotProduct(tangent,up));
            const double radius = 68 + axis*8;
            const double ratio = std::copysign(std::max(.20f,std::abs(f[axis])),f[axis]);
            rings[axis] = {axis,*center,major*radius,QPointF(-major.y(),major.x())*(radius*ratio)};
        }
        return rings;
    }
    void drawRotationRings(QPainter& painter) const {
        if (!rotationCurrent()) return;
        painter.save();
        QString help = uiText("旋转 · X/Y/Z 选轴 · 拖环或输入角度 · Enter 应用 · Esc 取消");
        if (rotation->orientation.light) help += uiText(" · T 朝向此点");
        if (rotation->aiming) help = uiText("朝向此点 · 点击墙面 · Esc 取消");
        if (rotation->axis >= 0 && !rotation->aiming)
            help.prepend(QString("%1  %2°   ").arg(QChar("XYZ"[rotation->axis]))
                         .arg(rotation->input.isEmpty() ? QString::number(rotation->degrees,'f',1) : rotation->input));
        const auto area = rect().adjusted(5,5,-5,-5);
        const auto box = painter.boundingRect(area, Qt::AlignBottom | Qt::TextWordWrap, help);
        painter.fillRect(box.adjusted(-3,-2,3,2),QColor(25,25,28,220));
        painter.setPen(Qt::white);
        painter.drawText(area,Qt::AlignBottom | Qt::TextWordWrap,help);
        painter.restore();
        const auto rings = rotationRings();
        if (!rings) return;
        const std::array<QColor,3> colors{QColor("#e67871"),QColor("#80cc8e"),QColor("#80adf0")};
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(Qt::NoBrush);
        for (const auto& ring : *rings) {
            const bool active = rotation->axis == ring.axis;
            painter.setPen(QPen(colors[ring.axis],active ? 4 : 2));
            painter.drawPath(ring.path());
            painter.drawText(ring.center + ring.major + QPointF(3,-3), QString(QChar("XYZ"[ring.axis])));
        }
        painter.restore();
    }
    bool beginRingDrag(QPointF pixel) {
        const auto rings = rotationRings();
        if (!rings) return false;
        // At crossings pick the closest stroke; ties follow the painting order.
        double closest = 5;
        for (const auto& ring : *rings) {
            const auto polygon = ring.path().toFillPolygon();
            for (int i = 1; i < polygon.size(); ++i) {
                const auto a = polygon[i-1], edge = polygon[i]-a;
                const double t = std::clamp(QPointF::dotProduct(pixel-a,edge) /
                                            std::max(.001,QPointF::dotProduct(edge,edge)),0.,1.);
                const double distance = QLineF(pixel,a+t*edge).length();
                if (distance <= closest) {
                    closest = distance;
                    draggedRing = RingDrag{ring,ring.angleAt(pixel)};
                }
            }
        }
        if (!draggedRing) return false;
        rotation->axis = draggedRing->ring.axis;
        rotation->input.clear();
        previewRotation(0);
        return true;
    }
    void updateRingDrag(QPointF pixel) {
        auto& drag = *draggedRing;
        if (!drag.started && QLineF(press,pixel).length() < QApplication::startDragDistance()) return;
        if (QLineF(drag.ring.center,pixel).length() < 3) return;
        drag.started = true;
        const auto angle = drag.ring.angleAt(pixel);
        drag.accumulated += std::remainder(angle-drag.lastAngle,360.);
        drag.lastAngle = angle;
        drag.degrees = std::remainder(e.fixedRotation ? std::round(drag.accumulated/e.rotationStep)*e.rotationStep
                                                     : drag.accumulated,360.);
        previewRotation(drag.degrees);
    }
    ComponentTransform solidRotation() const {
        ComponentTransform transform;
        transform.pivot = rotation->pivot;
        transform.degrees[rotation->axis] = float(rotation->degrees);
        transform.lockMove = e.textureMoveLock;
        transform.lockScale = e.textureScaleLock;
        return transform;
    }
    void previewRotation(double degrees) {
        rotation->degrees = degrees;
        if (std::abs(degrees) < .00001) {
            e.handlePreview.reset();
            e.modelRotationPreview.reset();
        } else if (!rotation->solids.isEmpty()) {
            e.handlePreview = solidRotation();
        } else if (const auto* model = e.models.get(rotation->entity)) {
            QVector3D axis;
            axis[rotation->axis] = 1;
            QMatrix4x4 aroundOrigin;
            aroundOrigin.translate(rotation->pivot);
            aroundOrigin.rotate(float(degrees),axis);
            aroundOrigin.translate(-rotation->pivot);
            e.modelRotationPreview = aroundOrigin * model->transform;
        }
        e.updateViews();
    }
    BrushRotation pointRotation() const {
        const int axis = rotation->axis;
        const auto initial = BrushRotation::xyz(rotation->orientation.xyz);
        return axis < 0 ? initial : initial.followedBy(BrushRotation::plane((axis+1)%3,(axis+2)%3,rotation->degrees));
    }
    void applyPointRotation(BrushRotation::Vec angles) {
        auto& draft = *e.studio.activeDraft();
        const auto id = rotation->entity;
        const auto orientation = rotation->orientation;
        endRotation();
        const auto result = orientation.write(draft,id,angles);
        e.changed(result);
        if (result) e.choose(id,-1);
    }
    void applyRotation() {
        if (!rotationCurrent() || std::abs(std::remainder(rotation->degrees,360.)) < .00001) {
            endRotation();
            return;
        }
        if (rotation->solids.isEmpty()) {
            applyPointRotation(pointRotation().entityAngles());
        } else {
            const auto transform = solidRotation();
            endRotation();
            e.finishSelectionEdit(BrushSelection::transformComponents(*e.studio.activeDraft(),e.scene,e.solids,transform));
        }
    }
    void aimRotation(QPointF cursor) {
        const auto hit = surfaceHit(cursor);
        if (!hit) return;
        const auto ray = hit->position - rotation->pivot;
        if (ray.lengthSquared() < .0001f) return;
        const double pitch = qRadiansToDegrees(std::atan2(-double(ray.z()),std::hypot(double(ray.x()),double(ray.y()))));
        const double yaw = qRadiansToDegrees(std::atan2(double(ray.y()),double(ray.x())));
        applyPointRotation({pitch,yaw,rotation->orientation.xyz.x()});
    }
    bool rotationKey(QKeyEvent* key) {
        if (key->modifiers() & ~Qt::KeypadModifier) return false;
        const int code = key->key();
        if (!rotation) return code == Qt::Key_R && !key->isAutoRepeat() && startRotation();
        if (!rotationCurrent() || code == Qt::Key_Escape) { endRotation(); return true; }
        if (dragging != Qt::NoButton) return true;
        if (code == Qt::Key_T && rotation->orientation.light) {
            if (rotation->axis >= 0) previewRotation(0);
            rotation->aiming = true;
            setCursor(Qt::CrossCursor);
            requestFrame();
            return true;
        }
        const int axis = code >= Qt::Key_X && code <= Qt::Key_Z ? code - Qt::Key_X : -1;
        if (axis >= 0 && !rotation->aiming) {
            rotation->axis = axis;
            rotation->input.clear();
            previewRotation(0);
        } else if (rotation->axis >= 0 && !rotation->aiming) {
            auto& input = rotation->input;
            if (code == Qt::Key_Enter || code == Qt::Key_Return) {
                bool valid;
                input.toDouble(&valid);
                if (valid) applyRotation();
                return true;
            }
            if (code == Qt::Key_Backspace) input.chop(1);
            else if (code == Qt::Key_Minus && input.isEmpty()) input += '-';
            else if (code == Qt::Key_Period && !input.contains('.')) input += '.';
            else if (code >= Qt::Key_0 && code <= Qt::Key_9 && input.size() < 12) input += QChar(code);
            else return true;
            previewRotation(std::remainder(input.toDouble(),360.));
        }
        return true;
    }
    bool hasScaleHandle() const {
        return e.scaleHandle && e.solids.isEmpty() && e.entity >= 0 &&
               (e.models.get(e.entity) || e.models.sprite(e.entity));
    }
    std::optional<std::array<MoveArrow,3>> moveArrows() const {
        if (e.grabView || rotation || kind != Perspective || walking || e.tool->currentIndex() != Select || e.placing() ||
            (e.pointLinkButton && e.pointLinkButton->isChecked()) || (e.ruler && e.ruler->isChecked()) ||
            e.doorLink || e.pendingSelection ||
            e.boundsPreview || e.pendingShape || e.editingSegments() || e.handlePreview || e.problemSolo) return {};
        QVector3D pivot;
        if (!e.solids.isEmpty()) {
            if (!e.moveAxes || !e.selectionBounds) return {};
            pivot = (e.selectionBounds->low + e.selectionBounds->high)*.5f;
        } else {
            if (e.entity<0 || e.regionPoints.size()>1) return {};
            if (!e.moveAxes && !hasScaleHandle()) return {};
            const auto& points = e.brushScene().points;
            const auto point = std::find_if(points.cbegin(),points.cend(),
                [&](const ScenePoint& item) { return item.entity==e.entity; });
            if (point==points.cend()) return {};
            pivot = point->position;
        }
        const auto anchor = pivot + e.selectionDelta;
        const auto center = handleScreen(anchor);
        if (!center) return {};
        const auto f = camera.forward(), r = camera.right(), up = QVector3D::crossProduct(r,f);
        const float depth = QVector3D::dotProduct(anchor-camera.eye,f), lens = width()*camera.focalRatio;
        if (lens<=0 || depth<=0) return {};
        const auto offset = (*center - QPointF(width()*.5,height()*.5)) / lens;
        std::array<MoveArrow,3> arrows;
        for (int axis = 0; axis < 3; ++axis) {
            const QPointF projected = QPointF(r[axis],-up[axis]) - offset*f[axis];
            const double length = std::hypot(projected.x(),projected.y());
            // An end-on axis still needs a visible handle. Fan apart coincident screen directions.
            const auto direction = length < .12 ? QPointF(.7071,.7071) : projected/length;
            const auto angle = QLineF(QPointF{},direction).angle();
            auto visible = direction;
            for (int turn : {0,24,-24,48,-48}) {
                visible = QLineF::fromPolar(1,angle+turn).p2();
                if (std::none_of(arrows.begin(),arrows.begin()+axis,[&](const MoveArrow& prior) {
                        return QPointF::dotProduct(prior.direction,visible) > .94;
                    })) break;
            }
            arrows[axis] = {axis,*center,visible,float(depth/(lens*std::max(.45,length)))};
        }
        return arrows;
    }
    QLineF scaleHandleLine(QPointF origin) const {
        const auto offset = scaleDrag && !scaleDrag->handleOffset.isNull()
            ? scaleDrag->handleOffset * (e.scalePreview.value_or(scaleDrag->initial)/scaleDrag->initial)
            : scaleHandleOffset(origin);
        const auto handle = origin + offset;
        return {handle,handle - offset/std::max(1.,std::hypot(offset.x(),offset.y()))*17};
    }
    QRegion captionObstacles() const {
        QRegion reserved;
        if (modePicker.isVisible()) reserved += modePicker.geometry();
        if (const auto arrows = moveArrows()) {
            if (e.moveAxes) {
                for (const auto& arrow : *arrows)
                    reserved += QRectF(arrow.origin,arrow.labelCenter()).normalized().adjusted(-10,-10,10,10).toAlignedRect();
            }
            if (hasScaleHandle()) {
                const auto line = scaleHandleLine(arrows->front().origin);
                reserved += QRectF(line.p1(),line.p2()).normalized().adjusted(-8,-8,8,8).toAlignedRect();
            }
        }
        return reserved;
    }
    void drawTransformHandles(QPainter& painter) const {
        if (grabMove) { drawGrab(painter); return; }
        const auto arrows = moveArrows();
        if (!arrows) return;
        const std::array<QColor,3> colors{QColor("#ef6161"),QColor("#61ce78"),QColor("#62a8ff")};
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        if (e.moveAxes) {
            const QColor outline(18,23,31,220);
            for (const auto& arrow : *arrows) {
                const bool active = draggedArrow && draggedArrow->axis == arrow.axis;
                const auto tip = arrow.tip(), base = tip - arrow.direction*10;
                const QPointF side(-arrow.direction.y()*5,arrow.direction.x()*5);
                const QPolygonF head{tip,base+side,base-side};
                const auto from = arrow.origin+arrow.direction*4;
                painter.setPen(QPen(outline,active ? 7 : 5,Qt::SolidLine,Qt::RoundCap));
                painter.drawLine(from,base);
                painter.setPen(QPen(outline,2.5));
                painter.setBrush(outline);
                painter.drawPolygon(head);
                painter.setPen(QPen(colors[arrow.axis],active ? 4.5 : 3,Qt::SolidLine,Qt::RoundCap));
                painter.drawLine(from,base);
                painter.setPen(Qt::NoPen);
                painter.setBrush(colors[arrow.axis]);
                painter.drawPolygon(head);
                const auto label = arrow.labelCenter();
                painter.setBrush(outline);
                painter.drawEllipse(label,8,8);
                painter.setPen(colors[arrow.axis]);
                painter.drawText(QRectF(label-QPointF(8,8),QSizeF(16,16)),Qt::AlignCenter,QString(QChar("XYZ"[arrow.axis])));
            }
            painter.setBrush(Qt::white);
            painter.setPen(QPen(outline,1.5));
            painter.drawRect(QRectF(arrows->front().origin-QPointF(4,4),QSizeF(8,8)));
        }
        if (hasScaleHandle()) {
            const auto line = scaleHandleLine(arrows->front().origin);
            const QColor cyan("#68dedc");
            painter.setPen(QPen(cyan,2));
            painter.drawLine(line);
            painter.setPen(QPen(QColor("#203536"),1.5));
            painter.setBrush(cyan);
            painter.drawRect(QRectF(line.p1()-QPointF(6,6),QSizeF(12,12)));
        }
        painter.restore();
    }
    bool beginHandleDrag(QPointF pixel) {
        const auto arrows = moveArrows();
        if (!arrows) return false;
        const auto origin = arrows->front().origin;
        const auto offset = hasScaleHandle() ? scaleHandleOffset(origin) : QPointF{};
        const auto center = origin + offset;
        if (!offset.isNull() && QRectF(center-QPointF(8,8),QSizeF(16,16)).contains(pixel)) {
            const auto* model = e.models.get(e.entity);
            const auto* sprite = e.models.sprite(e.entity);
            if (model || sprite) {
                scaleDrag = ScaleDrag{e.entity,model ? model->scale : sprite->scale,offset,e.hint->text()};
                return true;
            }
        }
        if (!e.moveAxes) return false;
        double closest = 8;
        for (const auto& arrow : *arrows) {
            const auto relative = pixel - arrow.origin;
            const auto along = std::clamp(QPointF::dotProduct(relative,arrow.direction),10.,60.);
            const auto distance = QLineF(pixel,arrow.origin+along*arrow.direction).length();
            if (distance < closest) {
                draggedArrow = arrow;
                closest = distance;
            }
        }
        if (!draggedArrow) return false;
        if (e.solids.isEmpty()) beginPointDrag(e.entity);
        else {
            dragAnchor = e.selectionBounds->low;
            moveSelection = true;
        }
        if (!moveSelection) draggedArrow.reset();
        else requestFrame();
        return moveSelection;
    }
    QVector3D perspectiveDragOffset(QVector3D anchor, float depth, QPointF cursor) const {
        const auto forward = camera.forward(), right = camera.right();
        const float unitsPerPixel = depth / (width() * camera.focalRatio);
        auto delta = (right * float(cursor.x() - press.x()) +
                      QVector3D::crossProduct(right, forward) * float(press.y() - cursor.y())) * unitsPerPixel;
        if (e.gridSnap && e.snapSelection) {
            const float step = gridSize();
            for (int axis = 0; axis < 3; ++axis)
                delta[axis] = std::round((anchor[axis] + delta[axis]) / step) * step - anchor[axis];
        }
        return delta;
    }
    QVector3D selectionDragOffset(QPointF cursor) const {
        if ((cursor - press).manhattanLength() < QApplication::startDragDistance()) return {};
        if (kind == Perspective) {
            if (draggedArrow) {
                const int axis = draggedArrow->axis;
                const auto pixels = QPointF::dotProduct(cursor-press,draggedArrow->direction);
                if (std::abs(pixels) < 1) return {};
                float target = dragAnchor[axis] + float(pixels)*draggedArrow->unitsPerPixel;
                if (e.gridSnap && e.snapSelection) target = std::round(target/gridSize())*gridSize();
                QVector3D delta;
                delta[axis] = target - dragAnchor[axis];
                return delta;
            }
            return perspectiveDragOffset(dragAnchor, dragDepth, cursor);
        }
        return gridDrag(cursor).move(dragAnchor);
    }
    QPoint resizeHandle;
    using HandleMode = MapEditor::HandleMode;
    enum class ShiftCopy { None, PendingClick, Dragging };
    ShiftCopy shiftCopy{ShiftCopy::None};
    bool repeatSelectionClick{};
    MapEditor::Bounds boundsAtPress;
    bool adjustingBounds{}, rightDragged{}, marquee{}, addToSelection{}, moveSelection{};
    bool spaceHeld{}, panning{};
    quint64 gestureRevision{};
    QUuid gestureDocument;
    std::optional<QPair<int,int>> clickTarget;
    QPair<int, int> pressedObject{-1, -1};
    QSet<int> keys;
    QSet<int> taps;
    int wheelRemainder{};

    void clearNavigationInput() {
        flyTimer.stop();
        keys.clear();
        taps.clear();
        wheelRemainder = 0;
    }
    void useWalkTarget() {
        QString feedback;
        if (simulation->use(camera.eye, &feedback, camera.forward())) {
            e.hint->setText(feedback.isEmpty() ? uiText("按钮已触发。Esc 返回四视图。") : feedback);
            showNavigation(e.hint->text());
            requestFrame();
        }
    }
    bool activeWalkInput(WalkControls::Action action, const QSet<int>& inputs) const {
        const auto& bindings = e.walkControls.keys[action];
        return std::any_of(bindings.begin(), bindings.end(), [&](int key) { return inputs.contains(key); });
    }
    void tapWalkInput(int input) {
        if (e.walkControls.keys[WalkControls::Use].contains(input)) {
            if (!navigation.flying && !activeWalkInput(WalkControls::Use, keys)) useWalkTarget();
        } else taps.insert(input);
    }
    void pressWalkInput(int input) {
        if (!keys.contains(input)) tapWalkInput(input);
        keys.insert(input);
    }
    std::optional<QPoint> cursorBeforeWalk;
    WalkMouse walkMouse;
    QPoint walkCursorAnchor;
    void releaseWalkMouse() {
        walkMouse.stop();
        if (!cursorBeforeWalk) return;
        const QPoint restore = *cursorBeforeWalk;
        cursorBeforeWalk.reset();
        if (mouseGrabber() == this) releaseMouse();
        unsetCursor();
        QCursor::setPos(restore);
    }
    std::optional<BrushKeys> pendingMarquee;
    QRectF pendingRectangle;
    WalkEntities::WorldCache walkWorld;
    std::optional<WalkEntities> simulation;
    FaceSmoothingGroups smoothingGroups;
    struct PreviewLights {
        QUuid document;
        quint64 revision;
        QString rad;
        WalkLighting::Shadows shadows;
        QList<SceneBrush> brushes;
        QHash<QString, QImage> materials;
        WalkLighting lighting;
        double workerMs{};
        qsizetype bakeBudget{};
        bool scheduled{};
    };
    std::shared_ptr<PreviewLights> previewLights, otherLights;
    QFutureWatcher<std::shared_ptr<PreviewLights>>* lightJob{};
    bool rayPreviewFailed() const {
        return previewLights && previewLights->shadows == WalkLighting::Shadows::HardwareOnly &&
               (previewLights->lighting.hardwareFailed() || !walkGpu || !walkGpu->rayDevice());
    }
    // Shadow dispatch shares QRhi's device and queue. Yield between complete
    // batches on the viewport thread, never issue concurrent queue submissions.
    void schedulePreviewBatch() {
        if (previewLights->scheduled) return;
        previewLights->scheduled=true;
        QTimer::singleShot(0,this,[this,weak=std::weak_ptr(previewLights)] {
            const auto job=weak.lock();
            if (!job) return;
            job->scheduled=false;
            const auto* draft=e.studio.activeDraft();
            const auto expected=job->shadows==WalkLighting::Shadows::HardwareOnly
                ? RenderStyle::RayLighting : RenderStyle::LegacyLighting;
            if (previewLights!=job || walking || renderStyle()!=expected || e.liveTextureLights ||
                !draft || draft->documentId()!=job->document || draft->revision()!=job->revision ||
                !e.scene.brushes.isSharedWith(job->brushes) || e.previewRadPath!=job->rad ||
                !e.materials->renderImages().isSharedWith(job->materials)) return;
            if (job->lighting.advancePreview(e.scene,job->bakeBudget)) {
                schedulePreviewBatch();
                return;
            }
            job->bakeBudget=0;
            if (!job->rad.isEmpty() && !job->lighting.matchesEmissionFile(job->rad))
                previewLights.reset();
            requestFrame();
        });
    }
    WalkLighting* lightsForView(const BrushScene& shown, RenderStyle style) {
        const auto* draft = e.studio.activeDraft();
        if (!draft) return nullptr;
        const auto& materials = e.materials->renderImages();
        const auto shadows = style == RenderStyle::RayLighting
            ? WalkLighting::Shadows::HardwareOnly : WalkLighting::Shadows::DirectLight;
        auto matches = [&](const std::shared_ptr<PreviewLights>& item) {
            return item && item->document==draft->documentId() && item->revision==draft->revision() &&
                   item->rad==e.previewRadPath && item->brushes.isSharedWith(shown.brushes) &&
                   item->materials.isSharedWith(materials);
        };
#ifdef GAMS_QA_TRACE
        QaSpan timed(&QaPaint::lightSetupMs,"preview_lights");
        auto* qa = QaPaint::current;
        if (qa) qa->lightState = "reuse";
#endif
        const bool background = &shown==&e.scene && shown.brushes.size()>=2048 &&
                                !e.liveTextureLights && !walking && QThread::idealThreadCount()>2;
        if (!matches(otherLights) || !background) otherLights.reset();
        if (otherLights && otherLights->shadows==shadows &&
            (otherLights->rad.isEmpty() || otherLights->lighting.matchesEmissionFile(otherLights->rad)))
            previewLights.swap(otherLights);
        if (!matches(previewLights) || previewLights->shadows!=shadows ||
            (e.liveTextureLights && !previewLights->lighting.updatePreviewEmission(*e.liveTextureLights))) {
            if (background) {
                if (lightJob && lightJob->isFinished()) {
                    auto ready = lightJob->result();
                    lightJob->deleteLater();
                    lightJob = nullptr;
                    // A map switch or another edit may have overtaken the worker.
                    if (matches(ready) && ready->shadows==shadows &&
                        (ready->rad.isEmpty() || ready->lighting.matchesEmissionFile(ready->rad))) {
                        if (shadows==WalkLighting::Shadows::HardwareOnly)
                            ready->lighting.attachPreviewDevice(viewportRayDevice());
                        if (matches(previewLights) && previewLights->shadows!=shadows)
                            otherLights = std::move(previewLights);
                        previewLights = std::move(ready);
#ifdef GAMS_QA_TRACE
                        if (qa) {
                            qa->lightState = "ready";
                            qa->lightWorkerMs = previewLights->workerMs;
                        }
#endif
                        if (walkGpu && camera.largeCache && e.staticBrushCacheEnabled &&
                            !e.viewportHiddenGroups() && e.surfacePreview.empty() &&
                            previewLights->lighting.hasSurfaceLighting() && !previewLights->lighting.hardwareFailed()) {
                            // Keep a bounded CPU copy for a return from the other lighting mode.
                            const auto budget=walkGpu->previewTexelBudget(shown,e.dynamicSky,e.transparentToolTextures);
                            if (budget>0) {
                                previewLights->bakeBudget=budget;
                                schedulePreviewBatch();
                                return nullptr;
                            }
                        }
                        return &previewLights->lighting;
                    }
                }
                if (!lightJob) {
                    lightJob = new QFutureWatcher<std::shared_ptr<PreviewLights>>(this);
                    connect(lightJob,&QFutureWatcherBase::finished,this,[this] {
                        if (renderStyle()==RenderStyle::LegacyLighting || renderStyle()==RenderStyle::RayLighting)
                            requestFrame();
                    });
                    // The worker owns only immutable snapshots. All QRhi and
                    // ray queue submissions stay on the viewport thread.
                    lightJob->setFuture(QtConcurrent::run([copy=draft->forkForBrushEdit(),snapshot=shown,
                                                           rad=e.previewRadPath,shadows,materials] {
                        QElapsedTimer clock;
                        clock.start();
                        auto result = std::shared_ptr<PreviewLights>(new PreviewLights{copy->documentId(),
                            copy->revision(),rad,shadows,snapshot.brushes,materials,
                            WalkLighting(*copy,snapshot,rad,shadows,{},nullptr,&materials)});
                        result->workerMs = clock.nsecsElapsed()/1.e6;
                        return result;
                    }));
                }
#ifdef GAMS_QA_TRACE
                if (qa) qa->lightState = "preparing";
#endif
                return nullptr;
            }
#ifdef GAMS_QA_TRACE
            if (qa) qa->lightState = "synchronous";
#endif
            std::shared_ptr<VulkanRayDevice> device;
            if (shadows == WalkLighting::Shadows::HardwareOnly) device = viewportRayDevice();
            previewLights.reset(new PreviewLights{draft->documentId(), draft->revision(), e.previewRadPath, shadows,
                                                  shown.brushes, materials, WalkLighting(*draft, shown, e.previewRadPath, shadows, std::move(device),
                                                        e.liveTextureLights ? &*e.liveTextureLights : nullptr, &materials)});
        }
        if (background && previewLights->bakeBudget>0) {
            schedulePreviewBatch();
            return nullptr;
        }
        if (e.liveTextureLights) previewLights->lighting.setPreviewBounces(e.texturePreviewBounces);
        return &previewLights->lighting;
    }
    QElapsedTimer elapsed;
    qint64 simulatedMs{};
    WalkCadence walkCadence;
    QVector3D previousEye, walkViewOffset;
    QPointF lookTail;
    void resetWalkView() {
        previousEye=camera.eye;
        walkViewOffset={};
        lookTail={};
        walkCadence={};
    }
    QTimer timer;
    QTimer repaintTimer, animationTimer, flyTimer, selectionFrame{this};
    QTimer compactPresentation;
    QElapsedTimer lastCompact;
    ViewportActivity activity;
    QTimer detailTimer, linkedGridTimer, vertexSettle;
    std::unique_ptr<WalkGpu> walkGpu;
    // The preview never replaces the document, pick index or walk geometry.
    struct Opening {
        BrushScene preview;
        QList<SceneBrush> source;
        QHash<QString,QImage> textures;
        int hidden{};
        bool masked{},tools{};
        EditorCamera camera;
        QSize pixels;
        OpeningIndex index;
    };
    bool openingRequested{};
    std::optional<Opening> opening;
    QFutureWatcher<std::shared_ptr<CoplanarFaces>>* openingJob{};
    static BrushScene nearbyScene(const BrushScene& scene,const EditorCamera& view,QSize pixels,int hidden,
                                  const OpeningIndex& index) {
        const auto right=view.right(), forward=view.forward();
        QMatrix4x4 transform;
        auto row=[&](QVector3D axis){return QVector4D(axis,-QVector3D::dotProduct(axis,view.eye));};
        transform.setRow(0,row(right));
        transform.setRow(1,row(QVector3D::crossProduct(right,forward)));
        transform.setRow(2,row(forward));
        const float lens=2*view.focalRatio;
        ViewFrustum visible(transform,lens,lens*pixels.width()/pixels.height(),view.farClip);
        const auto candidates=index.nearest(scene.brushes,view.eye,visible,hidden);
        BrushScene result;
        result.points=scene.points;
        result.entityLabels=scene.entityLabels;
        result.brushes.reserve(candidates.size());
        for (const auto& entry : candidates) result.brushes.append(scene.brushes.at(entry.second));
        return result;
    }
    const BrushScene* openingScene(const EditorCamera& view,QSize pixels,int hidden,bool eligible) {
        const bool start=std::exchange(openingRequested,false);
        if (!start && !opening) return nullptr;
        const auto& textures=e.materials->renderImages();
        if (!eligible || !view.cacheStaticBrushes || !view.largeCache || !view.spatialCulling ||
            view.lighting || view.surfacePreview || textures.isEmpty() ||
            (renderStyle()!=RenderStyle::Textured && renderStyle()!=RenderStyle::Shaded)) {
            opening.reset();
            return nullptr;
        }
        if (start && !openingJob && sizeof(void*)==8 && QThread::idealThreadCount()>=4 &&
            e.scene.brushes.size()>=65536 && !pixels.isEmpty()) {
            OpeningIndex index(e.scene.brushes);
            auto preview=nearbyScene(e.scene,view,pixels,hidden,index);
            if (preview.brushes.isEmpty()) return nullptr;
            opening.emplace(Opening{std::move(preview),e.scene.brushes,textures,hidden,view.masked,
                                    view.transparentToolTextures,view,pixels,std::move(index)});
            auto* job=new QFutureWatcher<std::shared_ptr<CoplanarFaces>>(this);
            openingJob=job;
            connect(job,&QFutureWatcherBase::finished,this,[this,job] {
                openingJob=nullptr;
                job->deleteLater();
                if (!opening) return;
                const auto& scene=*opening;
                if (walkGpu && scene.source.isSharedWith(e.scene.brushes) &&
                    scene.textures.isSharedWith(e.materials->renderImages()) &&
                    scene.hidden==e.viewportHiddenGroups() && scene.masked==e.maskedTextures &&
                    scene.tools==e.transparentToolTextures && !walking) {
                    // visible() checks the full key once more at draw time.
                    std::swap(walkGpu->coplanarFaces(),*job->result());
                    setProperty("openingPlanesReused",true);
                }
                opening.reset();
                requestFrame();
            });
            job->setFuture(QtConcurrent::run([scene=e.scene,textures,hidden,masked=view.masked,
                                              tools=view.transparentToolTextures] {
                EditorCamera settings;
                settings.masked=masked;
                settings.transparentToolTextures=tools;
                QThreadPool pool;
                pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount()-3,1,8));
                auto planes=std::make_shared<CoplanarFaces>();
                planes->visible(scene,settings,textures,hidden,&pool);
                return planes;
            }));
        }
        if (!opening) return nullptr;
        if (!opening->source.isSharedWith(e.scene.brushes) || !opening->textures.isSharedWith(textures) ||
            opening->hidden!=hidden || opening->masked!=view.masked || opening->tools!=view.transparentToolTextures) {
            opening.reset();
            return nullptr;
        }
        // The full overlap job is independent of the camera.
        const auto& old=opening->camera;
        if (old.eye!=view.eye || old.forward()!=view.forward() || old.focalRatio!=view.focalRatio ||
            old.farClip!=view.farClip || opening->pixels!=pixels) {
            opening->preview=nearbyScene(e.scene,view,pixels,hidden,opening->index);
            opening->camera=view;
            opening->pixels=pixels;
        }
        return &opening->preview;
    }
    std::shared_ptr<SelectionRenderer> selectionRenderer;
    void retireSelectionRenderer() {
        if (selectionRenderer)
            selectionEditPool()->start([old=std::move(selectionRenderer)] {});
    }
    QSize lastGpuSize;
    BrushPickIndex pickIndex;
    bool preparingIndices{};
    void prepareSceneIndices() {
        const auto& brushes = e.scene.brushes;
        if (preparingIndices || brushes.size()<2048 || pickIndex.matches(brushes) ||
            walking || !camera.spatialCulling || e.shapePreview || e.rockPreview || vertexDrag) return;
        struct Prepared {
            BrushPickIndex pick;
            WalkEntities::WorldCache world;
        };
        // One snapshot at a time. Never wait for it from a click or F5.
        preparingIndices = true;
        auto* job = new QFutureWatcher<Prepared>(this);
        connect(job,&QFutureWatcherBase::finished,this,[this,job] {
            auto result = job->future().takeResult();
            job->deleteLater();
            preparingIndices = false;
            if (!result.pick.matches(e.scene.brushes)) {
                if (isVisible() && walkGpu && walkGpu->isVulkan()) prepareSceneIndices();
                return;
            }
            pickIndex = std::move(result.pick);
            walkWorld = std::move(result.world);
        });
        job->setFuture(QtConcurrent::run([brushes] {
            Prepared result;
            result.pick.prepare(brushes);
            result.world.prepare(brushes);
            return result;
        }));
    }
    EntityCaptions captions;
    std::vector<int> pickCandidates;
    const bool traceInteraction = qEnvironmentVariableIsSet("GAMS_INTERACTION_TRACE") ||
                                  qEnvironmentVariableIsSet("GAMS_PRESENT_TRACE");
    static double interactionTime() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    int interactionFrame{};
    double lastPickMs{-1};
    const bool traceFrames = qEnvironmentVariableIsSet("GAMS_VIEW_TRACE");
    int traceIndex{};
    QList<BrushApi> candidates;
    QString reportedRenderer;
    bool reportedWalking{};
    bool walkTurnPending{};
    // The guide moves every camera frame. The map beneath it changes only on a grid or scene update.
    std::optional<EditorCamera> heldCamera;
    QSize heldSize;
    QPixmap cameraBackdrop;
    // Only the brush strokes move rigidly. Point markers, names and other
    // view-dependent overlays still use their current coordinates.
    QPixmap grabStrokes;
    QVector3D grabStrokeDelta;
    QVector3D backdropCenter;
    float backdropScale{1};
    LessonTarget backdropLesson;
    QRectF backdropSelection;
    QFont cameraBackdropFont;
    bool cameraGuideUpdate{};
    float lastGridScale{};
    using GridImageKey = std::pair<std::pair<quint64, float>, std::pair<QRgb, qreal>>;
    QCache<GridImageKey, QImage> gridImages{8 * 1024 * 1024};
    // Screen-clipped projections for large wire models. Never allocate an
    // image the size of the actual MDL, which can span thousands of screens.
    QCache<GridImageKey, QImage> visibleModelImages{16 * 1024 * 1024};
    QSize modelViewSize;
    QVector3D modelViewCenter;
    qsizetype modelImageBudget{};
    struct GridLabel { QStaticText text; int width; };
    QHash<QString, GridLabel> gridLabels;
    QFont gridLabelFont;
    int gridLabelWidth{}, gridLabelDpi{};
    QElapsedTimer flyClock;
    double lastFlightMs{}, nextFlightMs{}, flightPeriodMs{}, flightElapsed{};
    QScrollBar scrollX{Qt::Horizontal, this}, scrollY{Qt::Vertical, this};
    QVector3D flightDirection() const {
        return camera.forward() * (keys.contains(Qt::Key_W) - keys.contains(Qt::Key_S)) +
               camera.right() * (keys.contains(Qt::Key_D) - keys.contains(Qt::Key_A));
    }
    void scheduleFlight() {
        // Keep fractional refresh periods across integer timer ticks. Don't
        // issue a burst of catch-up paints after a slow frame.
        const double now = flyClock.nsecsElapsed()/1.e6;
        nextFlightMs += flightPeriodMs;
        if (nextFlightMs-now < flightPeriodMs*.5) nextFlightMs = now+flightPeriodMs;
        flyTimer.start(qRound(nextFlightMs-now));
    }
    void advanceFlight() {
        const double now = flyClock.nsecsElapsed()/1.e6;
        const double ms = std::min(100.,now-lastFlightMs);
        lastFlightMs = now;
        const double distance = ViewPacing::flightDistance(flightElapsed,ms,e.flySpeed,e.flyAcceleration);
        flightElapsed += ms;
        if (!distance) return;
        camera.eye += flightDirection().normalized() * float(distance);
        cameraMoved();
    }
    void setFlightKey(int key, bool pressed) {
        if (keys.contains(key)==pressed) return;
        // Account for the last fraction of a frame in the old direction.
        if (flyTimer.isActive()) advanceFlight();
        if (pressed) keys.insert(key);
        else keys.remove(key);
        if (flightDirection().isNull()) {
            flyTimer.stop();
        } else if (!flyTimer.isActive()) {
            flightPeriodMs = ViewPacing::flightInterval(QWidget::screen()->refreshRate(),e.maxFps);
            lastFlightMs = nextFlightMs = flightElapsed = 0;
            flyClock.start();
            scheduleFlight();
        }
    }
    void drawTargetLinks(QPainter& p) const {
        const auto& links = e.entityLinks.visible;
        if (links.isEmpty()) return;
        p.save();
        const bool dense = links.size()>64;
        // Apply opacity once to the shafts. Repeated alpha blending at
        // crossings would turn a dense fan into a solid patch again.
        QImage layer;
        QPainter strokes;
        if (dense) {
            layer = QImage(size()*devicePixelRatioF(),QImage::Format_ARGB32_Premultiplied);
            if (!layer.isNull()) {
                layer.setDevicePixelRatio(devicePixelRatioF());
                layer.fill(Qt::transparent);
                strokes.begin(&layer);
            }
        }
        auto& lines = strokes.isActive() ? strokes : p;
        if (links.first().kind==TargetLine::Overview) {
            lines.setPen(QPen(Qt::green,1));
            for (const auto& link : links) lines.drawLine(screen(link.from),screen(link.to));
        } else {
            p.setRenderHint(QPainter::Antialiasing,!dense);
            const auto viewport = QRectF(rect()).adjusted(-10,-10,10,10);
            QSet<QPoint> occupiedHeads;
            for (const auto& link : links) {
                const auto a = screen(link.from), b = screen(link.to);
                if (!QRectF(a,b).normalized().adjusted(-1,-1,1,1).intersects(viewport)) continue;
                const auto color = QColor::fromRgb(link.color());
                const auto arrow = TargetLine::arrow(a,b);
                const auto endpoint = link.kind==TargetLine::Incoming ? a : b;
                if (!arrow) {
                    p.setPen(QPen(color,2));
                    p.drawEllipse(endpoint,6,6);
                    continue;
                }
                const auto inset = (b-a)*(6./QLineF(a,b).length());
                if (dense) {
                    // Keep every shaft and endpoint. Closely spaced heads
                    // share a direction cue instead of hiding the markers.
                    lines.setPen(QPen(color,1));
                    lines.drawLine(a+inset,b-inset);
                    p.fillRect(QRectF(endpoint-QPointF(1,1),QSizeF(3,3)),color);
                } else {
                    p.setPen(QPen(QColor(15,20,28,215),5,Qt::SolidLine,Qt::RoundCap));
                    p.drawLine(a+inset,b-inset);
                    p.setPen(QPen(color,2,Qt::SolidLine,Qt::RoundCap));
                    p.drawLine(a+inset,b-inset);
                    p.drawEllipse(endpoint,7,7);
                }
                auto drawHead = [&](const TargetLine::Arrow& tip) {
                    if (dense) {
                        if (!viewport.contains(tip.tip)) return;
                        const QPoint cell = (tip.tip/14.).toPoint();
                        if (occupiedHeads.contains(cell)) return;
                        for (int y=-1;y<=1;++y)
                            for (int x=-1;x<=1;++x) occupiedHeads.insert(cell+QPoint(x,y));
                    }
                    const QPolygonF head{tip.left,tip.tip,tip.right};
                    p.setPen(QPen(QColor(15,20,28,215),dense ? 3 : 5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                    p.drawPolygon(head);
                    p.setPen(QPen(color,1));
                    p.setBrush(color);
                    p.drawPolygon(head);
                    p.setBrush(Qt::NoBrush);
                };
                drawHead(*arrow);
                if (link.kind==TargetLine::Both) drawHead(*TargetLine::arrow(b,a));
            }
        }
        if (strokes.isActive()) {
            strokes.end();
            p.setOpacity(links.first().kind==TargetLine::Overview ? .22 : .36);
            p.drawImage(QPointF(),layer);
        }
        p.restore();
    }
    void syncScrollbars() {
        const bool show = kind != Perspective && e.viewScrollbars;
        for (auto* bar : {&scrollX, &scrollY}) {
            bar->setVisible(show);
            if (!show) continue;
            QSignalBlocker block(bar);
            const bool horizontalBar = bar == &scrollX;
            bar->setRange(-e.worldSize / 2, e.worldSize / 2);
            bar->setPageStep(qMax(1, qRound((horizontalBar ? width() : height()) / scale)));
            bar->setSingleStep(gridSize());
            bar->setValue(qRound(horizontalBar ? gridCenter[horizontal()] : -gridCenter[vertical()]));
            int w = scrollY.sizeHint().width(), h = scrollX.sizeHint().height();
            bar->setGeometry(horizontalBar ? QRect(0, height()-h, width()-w, h) :
                                             QRect(width()-w, 0, w, height()-h));
        }
    }
    void clampCenter() {
        for (int axis : {horizontal(), vertical()})
            gridCenter[axis] = qBound(-e.worldSize * .5f, gridCenter[axis], e.worldSize * .5f);
    }
    QElapsedTimer frameClock, animationClock;
    QSize lastPixels;
    // Qt containers share the displayed geometry and textures until an edit detaches them.
    struct PickFrame {
        QImage pointIds;
        EditorCamera camera;
        BrushScene scene;
        QHash<QString, QImage> textures;
        BrushKeys moved;
        QVector3D offset;
        SurfacePreview surfaces;
        int hiddenGroups{};
        RenderStyle style{};
    };
    std::optional<PickFrame> pickFrame;
    struct MarkerIndex {
        QList<ScenePoint> points;
        ViewBvh bounds;
        bool simple{};
        void prepare(const QList<ScenePoint>& source,const MapModels& models) {
            if (points.isSharedWith(source)) return;
            *this={};
            if (source.size()<256) return;
            points=source;
            // Animated assets and destination arrows need their original
            // coverage test. Never approximate them by the marker box.
            for (const auto& p : source)
                if ((!p.forward.isNull() && p.isTeleportDestination()) ||
                    models.get(p.entity) || models.sprite(p.entity)) return;
            bounds.build(int(source.size()),[&](int i) {
                const auto& p=source.at(i);
                const auto* box=models.marker(p.entity);
                const auto center=p.position+(box ? box->center : QVector3D{});
                const auto half=box ? box->half : QVector3D(pointCubeHalfSize,pointCubeHalfSize,pointCubeHalfSize);
                return ViewBounds{center-half,center+half};
            });
            simple=true;
        }
        bool misses(const PickFrame& frame,QSize size,QPoint pixel) const {
            const auto& c=frame.camera;
            if (!simple || !c.largeCache || !c.spatialCulling || !frame.offset.isNull() ||
                !frame.surfaces.empty() || !points.isSharedWith(frame.scene.points)) return false;
            // Sample the centre of the rendered pixel, not the mouse ray.
            const float lens=size.width()*c.focalRatio;
            if (!(lens>0)) return false;
            const auto forward=c.forward(),right=c.right();
            const auto ray=forward+right*((pixel.x()+.5f-size.width()*.5f)/lens)
                +QVector3D::crossProduct(right,forward)*((size.height()*.5f-pixel.y()-.5f)/lens);
            bool hit=false;
            bounds.query([&](const ViewBounds& b) {
                return !hit && b.ray(c.eye,ray,std::numeric_limits<float>::max());
            },[&](int) {hit=true;});
            return !hit;
        }
    } markerIndex;
    QImage lastFrame;
    bool sceneFrameDirty{true};
    void hideEvent(QHideEvent* event) override {
        finishGrab(false);
        // A minimized top-level window already hides its native children.
        // Shrink the presentation images only for a sustained minimize.
        if (event->spontaneous() && window()->isMinimized() && property("vulkanPresented").toBool()) {
            pacing.reset();
            // Replacing the swapchain images costs native allocations even
            // on the same window. Give repeated minimizes a longer grace period.
            compactPresentation.start(lastCompact.isValid() && lastCompact.elapsed()<30000 ? 5000 : 2000);
        } else {
            stopPresentation();
        }
        QWidget::hideEvent(event);
    }
    void showEvent(QShowEvent* event) override {
        compactPresentation.stop();
        QWidget::showEvent(event);
    }
    void resizeEvent(QResizeEvent* event) override {
        QWidget::resizeEvent(event);
        walkFpsReadout.move(width() - walkFpsReadout.width() - 7, 6);
        if (walking) showNavigation(walkMessage);
    }
    QVector3D velocity, walkOrigin;
    float walkFallLimit{};
    int horizontal() const { return kind == Side ? 1 : 0; }
    int vertical() const { return kind == Top ? 1 : 2; }
    int gridSize() const { return e.grid->currentText().toInt(); }
    // Worker painters must never query QWidget geometry or editor state.
    auto gridProjection() const {
        return [viewport=size(),h=horizontal(),v=vertical(),center=gridCenter,zoom=scale](QVector3D p) {
            return QPointF(viewport.width()*.5+(p[h]-center[h])*zoom,
                           viewport.height()*.5-(p[v]-center[v])*zoom);
        };
    }
    QPointF screen(QVector3D p) const {
        return {width() * 0.5 + (p[horizontal()] - gridCenter[horizontal()]) * scale,
                height() * 0.5 - (p[vertical()] - gridCenter[vertical()]) * scale};
    }
    QVector3D world(QPointF p, bool snap = true) const {
        auto v = gridCenter;
        v[horizontal()] += float(p.x() - width() * 0.5) / scale;
        v[vertical()] -= float(p.y() - height() * 0.5) / scale;
        for (int i = 0; snap && e.gridSnap && i < 3; ++i)
            v[i] = std::round(v[i] / gridSize()) * gridSize();
        return v;
    }
    GridDrag gridDrag(QPointF pixel, QPoint grip = {}) const {
        const bool snap = e.gridSnap && (e.snapSelection || (!grip.isNull() && e.pendingPrimitiveAxis));
        return {world(pixel,false)-world(press,false),horizontal(),vertical(),snap ? float(gridSize()) : 0.f,grip};
    }
    void stretchBounds(MapEditor::Bounds& b, QPointF pixel, ComponentTransform* preview) const {
        gridDrag(pixel,resizeHandle).resize(b.low,b.high,preview);
        if (preview) preview->lockMove = preview->lockScale = e.textureScaleLock;
    }
    MapEditor::Bounds displayedBounds(const SelectionWatcher* job) const {
        const auto factor = job ? job->worldScale() : QVector3D(1,1,1);
        const auto offset = job ? job->heldScaleOffset + e.selectionDelta : e.selectionDelta;
        return {e.selectionBounds->low*factor + offset, e.selectionBounds->high*factor + offset};
    }
    QPointF grip(const MapEditor::Bounds& b, int x, int y) const {
        const QRectF r = QRectF(screen(b.low), screen(b.high)).normalized();
        return {r.center().x() + x * (r.width() / 2 + 5), r.center().y() - y * (r.height() / 2 + 5)};
    }
    QPoint gripAt(const MapEditor::Bounds& bounds, QPointF pixel) const {
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                if (hasGrip(x,y) && QLineF(grip(bounds, x, y), pixel).length() <= 4.5) return {x, y};
        return {};
    }
    bool hasGrip(int x, int y) const {
        if (e.tool->currentIndex() == Select) {
            if (e.handleMode == HandleMode::Rotate) return x && y;
            if (e.handleMode == HandleMode::Shear) return bool(x) != bool(y);
        }
        return x || y;
    }
    QCursor gripCursor(QPoint handle) const {
        if (e.tool->currentIndex() == Select) {
            if (e.handleMode == HandleMode::Rotate) return rotationCursor();
            if (e.handleMode == HandleMode::Shear) return shearCursor(handle.x() != 0);
        }
        if (!handle.x()) return Qt::SizeVerCursor;
        if (!handle.y()) return Qt::SizeHorCursor;
        // The grip's vertical index increases toward the top of the pane.
        return handle.x() == handle.y() ? Qt::SizeBDiagCursor : Qt::SizeFDiagCursor;
    }
    QCursor boundsCursorAt(QPointF pixel, Qt::KeyboardModifiers mods) const {
        if (e.pointLinkButton && e.pointLinkButton->isChecked()) return Qt::CrossCursor;
        if (kind == Perspective || e.placing() || e.editingSegments()) return Qt::ArrowCursor;
        if (e.tool->currentIndex()==Box && e.primitive->currentData().toInt()==patternShape) return Qt::CrossCursor;
        if (e.tool->currentIndex()==Box && (e.freehandSelected() || e.extensionSelected() || e.stroke)) {
            if (strokePointAt(pixel)<0) return Qt::CrossCursor;
            return strokeHeightView() ? heightCursor() : Qt::OpenHandCursor;
        }
        if (e.tool->currentIndex() == Box && e.pendingPrimitiveAxis && e.boundsPreview) {
            const auto& b = *e.boundsPreview;
            const auto handle = gripAt(b, pixel);
            if (!handle.isNull()) return gripCursor(handle);
            if (QRectF(screen(b.low), screen(b.high)).normalized().contains(pixel)) return Qt::SizeAllCursor;
        }
        if (e.tool->currentIndex() != Select || !e.selectionBounds || mods.testFlag(Qt::ControlModifier))
            return Qt::ArrowCursor;
        const auto* job = static_cast<SelectionWatcher*>(e.pendingSelection.data());
        const auto bounds = displayedBounds(job);
        const auto handle = gripAt(bounds, pixel);
        if (!handle.isNull()) return gripCursor(handle);
        if (!QRectF(screen(bounds.low), screen(bounds.high)).normalized().contains(pixel))
            return Qt::ArrowCursor;
        if (job && job->preview && job->canContinue()) {
            const auto hits = gridHits(pixel,GridPick::Drag,job);
            for (const auto& hit : hits)
                if (e.solids.contains(hit.object)) return Qt::SizeAllCursor;
            return Qt::ArrowCursor;
        }
        for (const auto& solid : e.brushScene().brushes) {
            if (!e.solids.contains({solid.entity, solid.index}) ||
                !QRectF(screen(solid.low), screen(solid.high)).normalized().contains(pixel)) continue;
            for (const auto& face : solid.faces) {
                QPolygonF polygon;
                for (auto v : face.vertices) polygon << screen(v);
                if (polygon.containsPoint(pixel, Qt::OddEvenFill)) return Qt::SizeAllCursor;
            }
        }
        return Qt::ArrowCursor;
    }
    void updateHoverCursor(QPointF pixel, Qt::KeyboardModifiers mods) {
        if (grabMove || walking || spaceHeld || dragging != Qt::NoButton) return;
        const auto* job = static_cast<SelectionWatcher*>(e.pendingSelection.data());
        if (job && job->dragPane==this) return;
        if (e.ruler && e.ruler->isChecked()) { setCursor(Qt::CrossCursor); return; }
        const auto next = boundsCursorAt(pixel, mods);
        if (next.shape() == Qt::ArrowCursor) {
            if (testAttribute(Qt::WA_SetCursor)) unsetCursor();
        } else if (cursor() != next) setCursor(next);
    }
    bool beginResize(const MapEditor::Bounds& bounds) {
        resizeHandle = gripAt(bounds, press);
        if (resizeHandle.isNull()) return false;
        adjustingBounds = true;
        boundsAtPress = bounds;
        e.boundsPreview = bounds;
        if (e.tool->currentIndex() == Select) {
            e.handlePreview.emplace();
            e.handlePreview->pivot = (bounds.low + bounds.high) * .5f;
            e.handlePreview->lockMove = e.textureMoveLock;
            e.handlePreview->lockScale = e.handleMode == HandleMode::Shear ? e.vertexUvLock : e.textureScaleLock;
        }
        setCursor(gripCursor(resizeHandle));
        e.updateViews(e.handlePreview && e.dragSelection && e.scene.brushes.size()>256);
        return true;
    }
    void drawClipOutlines(QPainter& p) const {
        if (!e.cutLine || !e.pendingShape || !e.shapePreview) return;
        auto outline = [&](const BrushScene& scene, const BrushKeys& keys, QPen pen) {
            p.setPen(pen);
            for (const auto& solid : scene.brushes) {
                if ((solid.displayGroups & e.viewportHiddenGroups()) || !keys.contains({solid.entity, solid.index})) continue;
                for (const auto& face : solid.faces) {
                    for (qsizetype i = 0; i < face.vertices.size(); ++i) {
                        const auto a = face.vertices[i], b = face.vertices[(i + 1) % face.vertices.size()];
                        if (kind != Perspective) p.drawLine(screen(a), screen(b));
                        else if (auto line = projectSegment(a, b, camera, size())) p.drawLine(*line);
                    }
                }
            }
        };
        // Kept edges cover the matching original edges, leaving discarded edges visible in red.
        outline(e.scene, e.solids, QPen(QColor("#ff4545"), 1));
        outline(*e.shapePreview, e.pendingShape->resultSelection(), QPen(Qt::white, 2));
    }
    // Rasterize only the transient solid outline. Clip boundary cases with
    // Qt and keep other guides (curves, docking, etc.) on their own pens.
    bool drawDenseOutline(QPainter& p, QColor color) const {
        const auto ratio = devicePixelRatioF();
        const auto pixels = size()*ratio;
        if (pixels.width()>32767 || pixels.height()>32767 ||
            qint64(pixels.width())*pixels.height()>4*1024*1024) return false;
        QImage layer(pixels,QImage::Format_ARGB32_Premultiplied);
        if (layer.isNull()) return false;
        layer.fill(Qt::transparent);
        WireRaster raster(layer,color.rgba());
        QVarLengthArray<QLineF,512> clipped;
        for (const auto& [a,b] : std::as_const(e.previewEdges)) {
            QPointF from,to;
            if (kind==Perspective) {
                const auto line = projectSegment(a,b,camera,size());
                if (!line) continue;
                from = line->p1()*ratio;
                to = line->p2()*ratio;
            } else {
                from = screen(a)*ratio;
                to = screen(b)*ratio;
            }
            if (from==to || (from.x()<0 && to.x()<0) || (from.y()<0 && to.y()<0) ||
                (from.x()>=pixels.width() && to.x()>=pixels.width()) ||
                (from.y()>=pixels.height() && to.y()>=pixels.height())) continue;
            if (!raster.line(from,to)) clipped.append(QLineF(from,to));
        }
        if (!clipped.isEmpty()) {
            QPainter fallback(&layer);
            fallback.setPen(color);
            fallback.drawLines(clipped.constData(),int(clipped.size()));
        }
        layer.setDevicePixelRatio(ratio);
        p.drawImage(QPoint(),layer);
        return true;
    }
    void drawPreviewEdges(QPainter& p) {
        const auto* job = static_cast<SelectionWatcher*>(e.pendingSelection.data());
        const bool stretching = job && job->hasStretch();
        const bool stretchIn3D = kind == Perspective && (e.boundsPreview || stretching) && !e.pendingPrimitiveAxis;
        const bool dense = e.solids.size()>=denseOutlineThreshold && e.solids.size()<boundsPreviewThreshold &&
                           (e.handlePreview || stretching || !e.selectionDelta.isNull()) && !e.pasteSolids;
        p.setPen(stretchIn3D ? QPen(QColor("#ff4545"), 1) : QPen(QColor("#ffd36b"), 1, Qt::DashLine));
        const bool held = kind==Perspective && holdingSelection();
        auto drawEdge = [&](QVector3D a, QVector3D b) {
            // Match the displayed image while the next camera pose is rendering.
            auto line = kind == Perspective ? projectSegment(a,b,held ? *heldCamera : camera,held ? heldSize : size())
                                            : std::optional(QLineF(screen(a),screen(b)));
            if (held && line && heldSize!=size() && !heldSize.isEmpty())
                line = QTransform::fromScale(double(width())/heldSize.width(),double(height())/heldSize.height()).map(*line);
            if (!line) return;
            // Adjacent faces share edges. Start their dashes at the same screen endpoint.
            const auto direction = std::abs(line->dx()) >= std::abs(line->dy()) ? line->dx() : line->dy();
            p.drawLine(direction < 0 ? QLineF(line->p2(), line->p1()) : *line);
        };
        if (kind == Perspective && e.rockPreview && renderStyle() != RenderStyle::Wireframe) {
            for (const auto& face : e.rockPreview->brushes.constLast().faces) {
                if (QVector3D::dotProduct(face.inward,camera.eye) > face.distance + .01f) continue;
                for (int i=0; i<face.vertices.size(); ++i)
                    drawEdge(face.vertices[i],face.vertices[(i+1)%face.vertices.size()]);
            }
        } else if (!dense || held || !drawDenseOutline(p,p.pen().color())) {
            for (const auto& [a,b] : e.previewEdges) drawEdge(a,b);
        }
        if (e.specialPreview) {
            const auto& series = *e.specialPreview;
            p.save();
            p.setPen(QPen(QColor("#ffcc65"), 1, Qt::DashLine));
            for (const auto& [a,b] : series.edges) drawEdge(a,b);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor("#ffcc65"), 2));
            for (auto point : series.points) {
                if (kind != Perspective) p.drawEllipse(screen(point), 5., 5.);
                else if (auto line = projectSegment(point, point, camera, size())) p.drawEllipse(line->p1(), 5., 5.);
            }
            p.restore();
        }
        if (e.stroke) {
            p.save();
            QPainterPath silhouette, capOutline;
            if (kind == Perspective && e.stroke->terrain != StrokeTerrain::None) {
                // Paint far facets first so the ridge hides the back slope.
                QList<std::pair<float,int>> order;
                for (int i=0; i<e.strokeSurfaces.size(); ++i) {
                    const auto& face = e.strokeSurfaces[i];
                    const auto normal = QVector3D::normal(face[1]-face[0],face[2]-face[0]);
                    if (QVector3D::dotProduct(normal,camera.eye-face[0]) >= 0) continue;
                    QVector3D center;
                    for (auto point : face) center += point;
                    order.append({QVector3D::dotProduct(center/float(face.size())-camera.eye,camera.forward()),i});
                }
                std::sort(order.rbegin(),order.rend());
                p.setPen(Qt::NoPen);
                for (auto [distance,index] : order) {
                    const auto& face = e.strokeSurfaces[index];
                    const auto inward = QVector3D::normal(face[1]-face[0],face[2]-face[0]);
                    const float light = .64f + .32f*QVector3D::dotProduct(inward,QVector3D(.45f,.42f,-.79f));
                    p.setBrush(QColor::fromRgbF(.82f*light,.72f*light,.49f*light));
                    p.drawPolygon(projectPolygon(face,camera,size()));
                }
            } else if (kind == Perspective) {
                QPainterPath surface, caps;
                surface.setFillRule(Qt::WindingFill);
                caps.setFillRule(Qt::WindingFill);
                for (const auto& face : std::as_const(e.strokeSurfaces)) {
                    const auto inward = QVector3D::crossProduct(face[1]-face[0], face[2]-face[0]);
                    if (QVector3D::dotProduct(inward,camera.eye-face[0]) > 0) continue;
                    const auto polygon = projectPolygon(face,camera,size());
                    surface.addPolygon(polygon);
                    if (inward[e.stroke->axis] != 0) caps.addPolygon(polygon);
                }
                if (e.extensionSelected()) {
                    // Winding fill covers overlapping faces once. The extension already has
                    // explicit mesh edges, so rotating it needs no polygon union or outline.
                    p.fillPath(surface, QColor(255, 211, 107, 48));
                    p.fillPath(caps, QColor(255, 222, 141, 50));
                } else {
                    silhouette = surface.simplified();
                    p.fillPath(silhouette, QColor(255, 211, 107, 48));
                    capOutline = caps.simplified();
                    p.fillPath(capOutline, QColor(255, 222, 141, 50));
                }
            } else if (e.stroke->terrain!=StrokeTerrain::None && 3-horizontal()-vertical()!=e.stroke->axis) {
                // Project the outside faces so an interior summit is visible in elevation.
                QPainterPath elevation;
                elevation.setFillRule(Qt::WindingFill);
                for (const auto& face : e.strokeSurfaces) {
                    QPolygonF polygon;
                    for (const auto& point : face) polygon.append(screen(point));
                    const auto a=polygon[1]-polygon[0], b=polygon[2]-polygon[0];
                    if (a.x()*b.y()-a.y()*b.x()<=0) continue;
                    elevation.addPolygon(polygon);
                    elevation.closeSubpath();
                }
                silhouette=elevation.simplified();
                p.fillPath(silhouette,QColor(255,211,107,36));
                p.setPen(QPen(QColor("#ffd36b"),2));
                p.setBrush(Qt::NoBrush);
                p.drawPath(silhouette);
            }
            if (e.showStrokeSeams->isChecked()) {
                p.setPen(QPen(QColor("#958461"), 1, Qt::DashLine));
                for (const auto& [a,b] : e.strokeSeams) drawEdge(a,b);
            }
            p.setPen(kind == Perspective ? QPen(QColor("#ba9e65"), 1) : QPen(QColor("#ffd36b"), 2));
            if (e.extensionSelected()) {
                // Solid lines need no dash alignment. Submit the dense overlay in one batch.
                if (kind!=Perspective && !e.strokeExtension && e.strokeEdges.size()>512)
                    p.setPen(QPen(QColor("#ffd36b"),1));
                QList<QLineF> lines;
                lines.reserve(e.strokeEdges.size());
                for (const auto& [a,b] : std::as_const(e.strokeEdges)) {
                    if (kind!=Perspective) lines.append(QLineF(screen(a),screen(b)));
                    else if (auto line=projectSegment(a,b,camera,size())) lines.append(*line);
                }
                p.drawLines(lines);
            } else if (kind != Perspective || e.stroke->terrain == StrokeTerrain::None || e.showStrokeSeams->isChecked())
                for (const auto& [a,b] : e.strokeEdges) drawEdge(a,b);
            if (kind == Perspective) {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor("#efc772"), 1.5));
                p.drawPath(capOutline);
                p.setPen(QPen(QColor("#ffd36b"), 2));
                p.drawPath(silhouette);
            }
            const auto& stroke = *e.stroke;
            if (kind != Perspective && !stroke.points.isEmpty() &&
                (3-horizontal()-vertical()==stroke.axis || (strokeHeightView() && !e.strokeCrests.isEmpty()))) {
                QPolygonF ink;
                for (int i=0; i<stroke.points.size(); ++i) ink.append(strokeHandlePixel(i));
                if (!e.strokeFinished) {
                    if (dragging == Qt::LeftButton) ink.append(last);
                    p.setPen(QPen(QColor("#58e7ff"), 2));
                    p.drawPolyline(ink);
                    p.drawEllipse(ink.last(), 3., 3.);
                    p.setBrush(Qt::NoBrush);
                    p.setPen(QPen(stroke.closed ? QColor("#8aff99") : QColor("#58e7ff"), stroke.closed ? 3 : 1));
                    p.drawEllipse(ink.first(), 8., 8.);
                } else {
                    if ((stroke.terrain!=StrokeTerrain::None || e.extensionSelected()) && !strokeHeightView()) {
                        const bool invalidExtension = e.extensionSelected() && e.strokeEdges.isEmpty();
                        p.setPen(QPen(QColor(invalidExtension ? "#ef796f" : "#78b9c6"),1,Qt::DashLine));
                        p.drawPolyline(ink);
                        if (stroke.closed) p.drawLine(ink.last(),ink.first());
                    }
                    p.setPen(QPen(QColor("#183d46"), 1));
                    p.setBrush(QColor("#c2f4ff"));
                    for (auto pt : ink) p.drawEllipse(pt, 4., 4.);
                    if ((stroke.terrain!=StrokeTerrain::None || e.extensionSelected()) && e.selectedStrokePoint>=0 && e.selectedStrokePoint<ink.size()) {
                        p.setBrush(QColor("#ffd36b"));
                        p.drawEllipse(ink[e.selectedStrokePoint],6.,6.);
                    }
                }
            }
            p.restore();
        }
        p.save();
        p.setPen(QPen(QColor("#56dce8"), 1.5, Qt::DashLine));
        for (const auto& [a,b] : e.visibleCurveEdges) drawEdge(a,b);
        auto drawDockRim = [&](const DockProfile& profile, bool target) {
            for (qsizetype i = 1; i < profile.stations.size(); ++i) {
                const auto& a = profile.stations[i-1];
                const auto& b = profile.stations[i];
                drawEdge(target ? a.targetBottom : a.bottom, target ? b.targetBottom : b.bottom);
                drawEdge(target ? a.targetTop : a.top, target ? b.targetTop : b.top);
            }
        };
        p.setPen(QPen(QColor("#6798a4"), 2));
        for (const auto& profile : e.dockPreviewCandidates)
            drawDockRim(profile, true);
        if (e.dockPreviewIndex >= 0 && e.dockPreviewIndex < e.dockPreviewCandidates.size()) {
            const auto& picked = e.dockPreviewCandidates[e.dockPreviewIndex];
            p.setPen(QPen(QColor("#ffd36b"), 2, Qt::DashLine));
            drawDockRim(picked, false);
            p.setPen(QPen(QColor("#56e9f4"), 3));
            drawDockRim(picked, true);
        }
        p.restore();
        const bool scalePoints = e.handlePreview && e.handleMode==HandleMode::Scale && e.handlePreview->pivot;
        if ((!e.solids.isEmpty() || e.regionPoints.size() > 1) && !e.regionPoints.isEmpty() &&
            (scalePoints || stretching || (!e.selectionDelta.isNull() && !e.handlePreview))) {
            // Use the same fixed side and snapped scale as the brush handles.
            // Keep showing the destination while the worker validates the edit.
            const auto factor = scalePoints ? e.handlePreview->scale : stretching ? job->worldScale() : QVector3D(1,1,1);
            const auto shift = scalePoints ? SelectionWatcher::transformedOffset({},*e.handlePreview)
                                          : stretching ? job->heldScaleOffset+e.selectionDelta : e.selectionDelta;
            // Points on different floors often have exactly the same screen
            // position. Only collapse identical opaque, aliased grid outlines.
            const bool unique = kind!=Perspective && e.regionPoints.size()>=denseOutlineThreshold &&
                !p.testRenderHint(QPainter::Antialiasing) && p.brush().style()==Qt::NoBrush &&
                p.opacity()==1 && p.compositionMode()==QPainter::CompositionMode_SourceOver;
            QSet<QPair<qreal,qreal>> seen;
            if (unique) seen.reserve(e.regionPoints.size());
            QVarLengthArray<QRectF,128> markers;
            const auto visible = QRectF(rect()).adjusted(-6,-6,6,6);
            const auto forward = camera.forward(), right = camera.right(), up = QVector3D::crossProduct(right,forward);
            for (const auto& point : std::as_const(e.scene.points)) {
                if (!e.regionPoints.contains(point.entity)) continue;
                const auto destination = point.position*factor + shift;
                QPointF at;
                if (kind==Perspective) {
                    const auto v = destination-camera.eye;
                    const auto depth = QVector3D::dotProduct(v,forward);
                    if (depth<1 || (camera.farClip>0 && depth>camera.farClip)) continue;
                    const auto k = width()*camera.focalRatio/depth;
                    at = {width()*.5+QVector3D::dotProduct(v,right)*k,height()*.5-QVector3D::dotProduct(v,up)*k};
                } else at = screen(destination);
                if (!visible.contains(at)) continue;
                if (unique) {
                    const auto count = seen.size();
                    seen.insert({at.x(),at.y()});
                    if (count==seen.size()) continue;
                }
                markers.append(QRectF(at - QPointF(5,5), QSizeF(10,10)));
            }
            const auto pen = p.pen();
            const auto* rects = markers.constData();
            if (!markers.isEmpty() && !(kind==Perspective && p.brush().style()==Qt::NoBrush &&
                drawOpaqueLayers(p,markers.size(),[&](QPainter& layer,qsizetype begin,qsizetype end) {
                    layer.setPen(pen);
                    layer.drawRects(rects+begin,int(end-begin));
                }))) p.drawRects(rects,int(markers.size()));
            if (traceFrames) setProperty("mixedPreviewMarkers",int(markers.size()));
        }
        if ((e.selectionDelta.isNull() && !e.modelRotationPreview && !e.scalePreview) || !e.solids.isEmpty() || e.entity < 0) return;
        if (const auto* model = e.models.get(e.entity)) {
            auto box = model->localBounds();
            if (box.min == box.max && (e.modelRotationPreview || e.scalePreview)) box = {{-8,-8,-8},{8,8,8}};
            if (box.min != box.max) {
                auto transform = e.modelRotationPreview.value_or(model->transform);
                if (e.scalePreview) transform.scale(*e.scalePreview/model->scale);
                std::array<QVector3D,8> corners;
                for (int i = 0; i < 8; ++i)
                    corners[i] = transform.map(QVector3D{i & 1 ? box.max.x() : box.min.x(),
                                                       i & 2 ? box.max.y() : box.min.y(),
                                                       i & 4 ? box.max.z() : box.min.z()}) + e.selectionDelta;
                for (int i = 0; i < 8; ++i)
                    for (int bit : {1,2,4})
                        if (!(i & bit)) drawEdge(corners[i], corners[i | bit]);
                return;
            }
        }
        for (const auto& point : e.brushScene().points) {
            if (point.entity != e.entity) continue;
            const auto destination = point.position + e.selectionDelta;
            const auto center = handleScreen(destination);
            if (!center) return;
            if (const auto* sprite = e.models.sprite(e.entity)) {
                const auto depth = QVector3D::dotProduct(destination-camera.eye, camera.forward());
                const auto unit = e.scalePreview.value_or(sprite->scale) * (kind == Perspective ? width()*camera.focalRatio/depth : scale);
                const auto rect = sprite->asset->extent;
                p.drawRect(QRectF(*center + QPointF(rect.x(),rect.y()) * unit, QSizeF(rect.size()) * unit));
            } else {
                p.drawRect(QRectF(*center - QPointF(5,5), QSizeF(10,10)));
            }
            return;
        }
    }
    void drawCameraGuide(QPainter& painter) const {
        const auto* tracked = e.trackedCamera();
        if (!tracked) return;
        const auto& cam = tracked->camera;
        QPointF eye = screen(cam.eye);
        QPointF target = screen(cam.eye + cam.forward() * tracked->lookDistance);
        if (e.tool->currentIndex() == CameraTool && dragging == Qt::LeftButton && !panning && last != press) {
            eye = press;
            target = last;
        }
        painter.save();
        const QColor cameraColor("#68c9fd"), targetColor("#ffc761");
        painter.setPen(QPen(cameraColor, 1, Qt::DashLine));
        painter.drawLine(eye, target);
        painter.setBrush(Qt::NoBrush);
        auto mark = [&](QPointF at, bool isEye) {
            const auto color = isEye ? cameraColor : targetColor;
            const QRectF visible = QRectF(rect()).adjusted(10, 10, -10, -10);
            if (visible.isEmpty()) return;
            painter.setPen(QPen(color, 2));
            if (!visible.contains(at)) {
                // Point toward the off-screen position without moving the grid.
                const auto center = visible.center();
                const auto ray = at - center;
                const auto ratio = std::max(std::abs(ray.x()) / (visible.width() * .5),
                                            std::abs(ray.y()) / (visible.height() * .5));
                at = center + ray / ratio;
                const auto dir = ray / std::hypot(ray.x(), ray.y());
                const QPointF side(-dir.y(), dir.x());
                painter.drawPolyline(QPolygonF{at - dir * 6 + side * 4, at, at - dir * 6 - side * 4});
                at -= dir * 10;
            }
            if (isEye) {
                painter.drawEllipse(at, 5, 5);
                painter.drawPoint(at);
            } else {
                painter.drawLine(at - QPointF(4, 0), at + QPointF(4, 0));
                painter.drawLine(at - QPointF(0, 4), at + QPointF(0, 4));
            }
        };
        mark(eye, true);
        mark(target, false);
        painter.restore();
    }
    void drawGridLabel(QPainter& p, double x, double y, const QString& text) const {
        const int w = p.fontMetrics().horizontalAdvance(text) + 6, h = p.fontMetrics().height() + 2;
        const QRect box(std::clamp(int(x), 0, std::max(0, width() - w)),
                        std::clamp(int(y), 0, std::max(0, height() - h)), w, h);
        p.fillRect(box, QColor(23, 25, 28, 215));
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter, text);
    }
    void drawBounds(QPainter& p, const MapEditor::Bounds& b, bool grips) const {
        const QRectF r = QRectF(screen(b.low), screen(b.high)).normalized();
        p.setPen(QPen(QColor("#ffeeaf"), 1, Qt::DashLine));
        p.drawRect(r);
        if (grips)
            for (int x = -1; x <= 1; ++x)
                for (int y = -1; y <= 1; ++y)
                    if (hasGrip(x,y)) {
                        const auto pt = grip(b,x,y);
                        if (e.tool->currentIndex() == Select && e.handleMode != HandleMode::Scale) {
                            p.save();
                            p.setPen(Qt::NoPen);
                            if (e.handleMode == HandleMode::Rotate) {
                                p.setBrush(Qt::white);
                                p.drawEllipse(pt, 4, 4);
                            } else {
                                p.setBrush(QColor("#ffcf58"));
                                p.drawPolygon(QPolygonF{pt+QPointF(0,-5),pt+QPointF(5,0),
                                                        pt+QPointF(0,5),pt+QPointF(-5,0)});
                            }
                            p.restore();
                        } else p.fillRect(QRectF(pt - QPointF(3, 3), QSizeF(6, 6)), Qt::white);
                    }
        if (!e.drawDimensions) return;
        // Round each measured span, not the coordinates used for editing or snapping.
        const auto span = b.high - b.low;
        const auto dimension = [&](int axis) {
            return QString("%1 %2").arg(QChar("XYZ"[axis])).arg(qRound(span[axis]));
        };
        drawGridLabel(p, r.center().x() - 22, r.bottom() + 9, dimension(horizontal()));
        drawGridLabel(p, r.right() + 9, r.center().y() - 8, dimension(vertical()));
        drawGridLabel(p, r.left(), r.top() - 24,
                      QString("(%1, %2)").arg(qRound(b.low[horizontal()])).arg(qRound(b.low[vertical()])));
    }
    using WalkAction = WalkNavigation::Action;
    bool walkKeyAvailable(int key) const {
        const auto& bindings = e.walkControls.keys;
        return std::none_of(bindings.begin(), bindings.end(), [key](const auto& b) { return b.contains(key); });
    }
    void showNavigation(const QString& message = {}, int availableWidth=0) {
        if (!availableWidth) availableWidth=width();
        walkMessage = message;
        if (!message.isEmpty()) messageClock.start();
        QStringList parts{navigation.flying ? uiText("自由观看") : uiText("行走"),
                          uiText("存点 %1").arg(navigation.slot + 1), uiText("Tab 面板")};
        if (!message.isEmpty()) parts << message;
        else if (availableWidth > 550) {
            if (walkKeyAvailable(Qt::Key_K)) parts << "K " + uiText("存点");
            if (walkKeyAvailable(Qt::Key_L)) parts << "L " + uiText("读点");
            if (walkKeyAvailable(Qt::Key_V)) parts << "V " + (navigation.flying ? uiText("行走") : uiText("自由观看"));
            if (walkKeyAvailable(Qt::Key_R)) parts << "R " + uiText("回出生点");
        }
        const int space = std::max(1, availableWidth - walkFpsReadout.width() - 40);
        const auto metrics = walkNavigation.fontMetrics();
        auto text = parts.join("   ·   ");
        if (!message.isEmpty() && metrics.horizontalAdvance(text) > space) {
            // Drop the panel shortcut, then the slot number, before clipping feedback.
            text = parts[0] + " · " + parts[1] + " · " + message;
            if (metrics.horizontalAdvance(text) > space)
                text = parts[0] + " · " + message;
        }
        walkNavigation.setText(metrics.elidedText(text, Qt::ElideRight, space));
        walkNavigation.adjustSize();
    }
    WalkPoint currentWalkPoint() const {
        return {walkOrigin, camera.yaw, camera.pitch, navigation.flying,
                !navigation.flying && simulation->walker().hull.crouched};
    }
    void navigateWalk(WalkAction action) {
        auto& saved = navigation.points[navigation.slot];
        WalkPoint target;
        QString message;
        switch (action) {
        case WalkAction::Resume:
            showNavigation();
            return;
        case WalkAction::Save:
            saved = currentWalkPoint();
            showNavigation(uiText("已存点"));
            return;
        case WalkAction::Load:
            if (!saved) {
                showNavigation(uiText("空存点"));
                return;
            }
            target = *saved;
            message = uiText("已读点");
            break;
        case WalkAction::ToggleFlight:
            target = {camera.eye - QVector3D(0, 0, simulation->walker().standingViewOffset()), camera.yaw, camera.pitch, !navigation.flying};
            break;
        case WalkAction::Respawn:
            target = navigation.spawn.value_or(navigation.automatic);
            message = navigation.spawn ? uiText("自定义出生点") : uiText("回出生点");
            break;
        }
        if (!navigation.available(simulation->scene(), target)) {
            showNavigation(uiText("位置被挡住，请换一个位置。"));
            return;
        }
        clearNavigationInput();
        velocity = {};
        simulation->resetWalker(target.crouched);
        navigation.flying = target.flying;
        walkOrigin = target.origin;
        camera.eye = walkOrigin + QVector3D(0, 0, simulation->walker().viewOffset);
        camera.yaw = target.yaw;
        camera.pitch = target.pitch;
        resetWalkView();
        if (!navigation.flying) walkFallLimit = std::min(walkFallLimit, walkOrigin.z() - 4096);
        // V keeps the same viewpoint. Let the next step draw the changed
        // HUD without inserting an extra frame or restarting the clock.
        const auto now = elapsed.elapsed();
        const bool samePose = action==WalkAction::ToggleFlight && walkPacesRendering() &&
                              now-simulatedMs<walkStepMs;
        if (!samePose) simulatedMs = now;
        updateWalkSpeed();
        showNavigation(message);
        showWalkHint();
        if (!samePose) cameraMoved();
    }
    void walkMenu() {
        walkPaused = true;
        timer.stop();
        releaseWalkMouse();
        clearNavigationInput();
        auto next = navigation;
        const auto doc = e.document;
        const auto scene = simulation->scene();
        const auto action = next.menu(this, scene, currentWalkPoint());
        walkPaused = false;
        if (!walking || doc != e.document) return;
        navigation = next;
        simulatedMs = walkSampleStartMs = elapsed.elapsed();
        resetWalkView();
        walkFrameCount = 0;
        navigateWalk(action);
        setFocus();
        syncWalkMouse();
        if (!activity.suspended()) timer.start();
    }
    bool navigationKey(QKeyEvent* key, bool keyPressed) {
        if (key->modifiers() != Qt::NoModifier || !walkKeyAvailable(key->key())) return false;
        const bool once = keyPressed && !key->isAutoRepeat();
        switch (key->key()) {
        case Qt::Key_Tab: if (once) walkMenu(); break;
        case Qt::Key_K: if (once) navigateWalk(WalkAction::Save); break;
        case Qt::Key_L: if (once) navigateWalk(WalkAction::Load); break;
        case Qt::Key_V: if (once) navigateWalk(WalkAction::ToggleFlight); break;
        case Qt::Key_R: if (once) navigateWalk(WalkAction::Respawn); break;
        default:
            if (key->key() < Qt::Key_1 || key->key() > Qt::Key_5) return false;
            if (once) {
                navigation.slot = key->key() - Qt::Key_1;
                showNavigation(navigation.points[navigation.slot] ? uiText("可读点") : uiText("空存点"));
            }
        }
        key->accept();
        return true;
    }
    static QString groundSpeedText(int speed, const std::optional<WalkEntities::JumpMeasurement>& jump) {
        return uiText("水平速度  %1 u/s\n起跳速度  %2\n跳跃距离  %3")
            .arg(speed)
            .arg(jump ? QStringLiteral("%1 u/s").arg(qRound(jump->takeoffSpeed)) : QStringLiteral("—"),
                 jump ? QStringLiteral("%1 u").arg(jump->distance, 0, 'f', 1) : QStringLiteral("—"));
    }
    void updateWalkSpeed() {
        if (navigation.flying) {
            const QString text = QString("X  %1    Y  %2    Z  %3\n%4 u/s")
                .arg(walkOrigin.x(), 0, 'f', 1).arg(walkOrigin.y(), 0, 'f', 1).arg(walkOrigin.z(), 0, 'f', 1)
                .arg(qRound(velocity.length()));
            if (walkSpeedReadout.text() != text) {
                walkSpeedReadout.setText(text);
                walkSpeedReadout.adjustSize();
            }
            return;
        }
        const int speed = qRound(std::hypot(velocity.x(), velocity.y()));
        const auto& jump = simulation->lastJump();
        QString text=groundSpeedText(speed,jump);
        if (simulation->swimming()) {
            text = uiText("游泳  %1 u/s\n生命  %2    氧气  %3 秒\n跳跃键上浮 · 蹲伏键下潜")
                .arg(qRound(velocity.length())).arg(simulation->health()).arg(simulation->airSeconds());
        } else if (simulation->health()<100) {
            text += QStringLiteral("\nHP  %1").arg(simulation->health());
        }
        if (walkSpeedReadout.text() == text) return;
        walkSpeedReadout.setText(text);
        walkSpeedReadout.adjustSize();
    }
    void tick(bool paintingResume = false) {
        if (walkPaused || !walking) return;
        if (!walkMessage.isEmpty() && messageClock.elapsed() >= 2200) showNavigation();
        const double sampleTime=elapsed.nsecsElapsed()/1.e6;
        const auto now=qint64(sampleTime);
        if (cursorBeforeWalk) {
            const auto cursor = QCursor::pos();
            // The preview can resize after entering F5. Measure against the last warp in screen coordinates.
            const auto offset = walkMouse.take(cursor - walkCursorAnchor);
            walkCursorAnchor = mapToGlobal(rect().center());
            if (cursor != walkCursorAnchor) QCursor::setPos(walkCursorAnchor);
            if (!offset.isNull()) turnCamera(offset);
        }
        auto forward = camera.forward();
        if (!navigation.flying) {
            forward.setZ(0);
            forward.normalize();
        }
        const auto held = [&](WalkControls::Action action) {
            return activeWalkInput(action, keys) || activeWalkInput(action, taps);
        };
        const auto wheelAfterRelease = [&](WalkControls::Action action, bool previouslyHeld) {
            if (previouslyHeld && !activeWalkInput(action, keys))
                for (int wheel : {WalkControls::wheelUp, WalkControls::wheelDown})
                    if (e.walkControls.keys[action].contains(wheel) && taps.contains(wheel)) return wheel;
            return 0;
        };
        if (!simulation)
            return;
        const auto sampleMs = now - walkSampleStartMs;
        if (sampleMs >= 500) {
            if (traceFrames) qInfo()<<"F5 sample"<<now<<walkFrameCount<<camera.eye<<camera.yaw<<camera.pitch<<simulatedMs;
            walkFpsReadout.setText(QStringLiteral("%1 FPS").arg(qRound(1000.0 * walkFrameCount / sampleMs)));
            walkSampleStartMs = now;
            walkFrameCount = 0;
        }
        bool moved = false;
        // Fixed 100 Hz movement keeps air acceleration independent of redraw frequency.
        simulatedMs = std::max(simulatedMs, now - 1000);
        while (now - simulatedMs >= walkStepMs) {
            previousEye=camera.eye;
            const auto heading = !navigation.flying && simulation->swimming() ? camera.forward() : forward;
            auto dir = heading * (held(WalkControls::Forward) - held(WalkControls::Back)) +
                       camera.right() * (held(WalkControls::Right) - held(WalkControls::Left));
            if (navigation.flying) {
                dir.setZ(dir.z() + held(WalkControls::Jump) - held(WalkControls::Crouch));
                velocity = dir.normalized() * navigation.flightSpeed * (held(WalkControls::Slow) ? 0.25f : 1.f);
                walkOrigin += velocity * (walkStepMs / 1000.f);
                camera.eye = walkOrigin + QVector3D(0, 0, simulation->walker().standingViewOffset());
                moved |= !velocity.isNull();
                taps.clear();
                simulatedMs += walkStepMs;
                continue;
            }
            // A short duck, like a jump tap, needs a release between consecutive wheel inputs.
            const int nextJump = wheelAfterRelease(WalkControls::Jump, simulation->walker().jumpHeld);
            const int nextDuck = wheelAfterRelease(WalkControls::Crouch, simulation->walker().duckHeld);
            moved |= simulation->advance(walkOrigin, velocity, dir, held(WalkControls::Jump) && !nextJump, walkStepMs / 1000.f,
                                         held(WalkControls::Slow), e.walkControls.maxSpeed, e.walkControls.airAcceleration,
                                         held(WalkControls::Crouch) && !nextDuck, forward);
            if (simulation->health()==0) {
                navigateWalk(WalkAction::Respawn);
                if (simulation->health()==0) {
                    e.preview();
                    return;
                }
                showNavigation(uiText("生命耗尽，已回到出生点。"));
                return;
            }
            if (const auto& arrival = simulation->lastTeleport()) {
                camera.yaw = arrival->yaw;
                camera.pitch = arrival->pitch;
                forward = camera.forward();
                forward.setZ(0);
                forward.normalize();
            }
            taps.clear();
            if (nextJump) taps.insert(nextJump);
            if (nextDuck) taps.insert(nextDuck);
            camera.eye = walkOrigin + QVector3D(0, 0, simulation->walker().viewOffset);
            if (simulation->lastTeleport()) resetWalkView();
            simulatedMs += walkStepMs;
        }
        if (!navigation.flying && camera.eye.z() < walkFallLimit) {
            e.preview();
            e.frame();
            return;
        }
        updateWalkSpeed();
        walkTurnPending |= moved;
        // Held movement and raw mouse packets need not produce Qt key/mouse events.
        if (activity.quiet() && (walkTurnPending || !keys.isEmpty())) activity.input();
        // A lower explicit cap already gates presentation in paintContents.
        // Dispatch actual changes promptly and leave idle views asleep.
        if (!walkPacesRendering()) {
            walkViewOffset={};
            lookTail={};
            if (std::exchange(walkTurnPending,false)) cameraMoved();
            return;
        }
        const auto period=activity.quiet() ? double(ViewportActivity::quietMs)
                                           : WalkCadence::period(QWidget::screen()->refreshRate(),e.maxFps);
        if (walkCadence.due(sampleTime,period)) {
            if (!e.maxFps && !activity.quiet() && sampleTime>=walkCadence.nextSync &&
                walkGpu && walkGpu->isVulkan() && walkGpu->presented()) {
                const auto refresh = ViewPacing::desktopRefresh(window()->windowHandle());
                const double nowMs = elapsed.nsecsElapsed()/1.e6;
                walkCadence.align(nowMs,period,refresh.period,refresh.remaining);
                walkCadence.nextSync = nowMs+125;
                if (traceFrames) qInfo("walkSync %.4f %.4f %.4f %.9f",refresh.period,refresh.remaining,
                                       walkCadence.deadline-nowMs,interactionTime());
            }
            // Interpolate only the displayed pose. Never feed it back into
            // collision, trigger tests, checkpoints or subsequent movement.
            const float alpha=float(std::clamp((sampleTime-simulatedMs)/walkStepMs,0.,1.));
            walkViewOffset=(previousEye-camera.eye)*(1.f-alpha);
            if (walkViewOffset.lengthSquared()>64.f*64.f) walkViewOffset={};
            lookTail*=WalkCadence::blend(sampleTime-walkCadence.lastFrame);
            if (lookTail.manhattanLength()<.001) lookTail={};
            walkCadence.lastFrame=sampleTime;
            if (std::exchange(walkTurnPending,false)) cameraMoved(false,paintingResume);
            else if (paintingResume) sceneFrameDirty = true;
            else requestFrame();
        }
        timer.start(std::clamp(qRound(walkCadence.deadline-elapsed.nsecsElapsed()/1.e6),1,walkStepMs));
    }
    QSize frameSize() const {
        const bool native = e.nativePixels && !e.powerSaving;
        const auto requested = native ? size()*devicePixelRatioF() : size();
        const int limit = e.supersample ? 2048 : 4096;
        const QSize maximum = e.powerSaving ? QSize(480,360) : native ? QSize(limit,limit) : QSize(900,650);
        return requested.width() > maximum.width() || requested.height() > maximum.height()
            ? requested.scaled(maximum, Qt::KeepAspectRatio) : requested;
    }
    EditorCamera sceneCamera(bool plainWalk = false) const {
        auto view = camera;
        view.masked = e.maskedTextures;
        view.entityOpacity = e.entityOpacity;
        view.transparentToolTextures = !walking && e.transparentToolTextures;
        view.models = &displayModels();
        // Point entities (including a player start) must not evict the static
        // terrain. WalkGpu handles animated and translucent faces separately.
        view.cacheDenseWorld = (!walking || plainWalk) && e.scene.brushes.size()>=32768;
        view.modelDistance = e.modelDistance;
        return view;
    }
    // Large MDLs can cover several screens. Reject only triangles entirely
    // on one side, keeping lines that cross the view or the pick tolerance.
    static bool outsideGridRect(const QPointF (&v)[3], const QRectF& box) {
        return (v[0].x()<box.left() && v[1].x()<box.left() && v[2].x()<box.left()) ||
               (v[0].x()>box.right() && v[1].x()>box.right() && v[2].x()>box.right()) ||
               (v[0].y()<box.top() && v[1].y()<box.top() && v[2].y()<box.top()) ||
               (v[0].y()>box.bottom() && v[1].y()>box.bottom() && v[2].y()>box.bottom());
    }
    template<class Project>
    static void paintModelTriangles(QPainter& target, const MapModel::GridMesh& mesh, QPointF origin,
                                    bool clip, QRect viewport, Project project) {
        const QRectF visible = viewport.adjusted(-2,-2,2,2);
        for (const auto& triangle : mesh.triangles) {
            const QPointF points[]{project(triangle[0])-origin,project(triangle[1])-origin,
                                   project(triangle[2])-origin};
            if (!clip || !outsideGridRect(points,visible)) target.drawPolygon(points,3);
        }
    }
    QRectF drawGridModel(QPainter& painter, const MapModel& model) {
        const auto& mesh = model.gridMesh();
        if (mesh.triangles.isEmpty()) return {};
        const auto bounds = QRectF(screen(mesh.low), screen(mesh.high)).normalized();
        const auto padded = bounds.adjusted(-2, -2, 2, 2);
        if (!padded.intersects(rect())) return bounds;

        auto drawTriangles = [&](QPainter& target, QPointF origin, bool clip) {
            paintModelTriangles(target,mesh,origin,clip,rect(),[this](QVector3D p) { return screen(p); });
        };
        const auto dpr = painter.device()->devicePixelRatioF();
        if (detailTimer.isActive() && lastGridScale != scale &&
            scale <= lastGridScale * 4 && scale >= lastGridScale * .25f) {
            const GridImageKey previous{{mesh.cacheKey, lastGridScale}, {painter.pen().color().rgba(), dpr}};
            if (auto* image = gridImages.object(previous)) {
                const auto ratio = scale / lastGridScale;
                const auto target = bounds.topLeft() - QPointF(2, 2) * ratio;
                painter.drawImage(QRectF(target, image->deviceIndependentSize() * ratio), *image);
                return bounds;
            }
        }
        const GridImageKey key{{mesh.cacheKey, scale}, {painter.pen().color().rgba(), dpr}};
        if (padded.width() * dpr > 256 || padded.height() * dpr > 256) {
            const auto area = padded.intersected(QRectF(rect())).toAlignedRect();
            const auto cost = qint64(area.width())*area.height()*4;
            // Cache a stable prefix only. Cycling more images than the byte
            // limit through an LRU each frame would evict every useful hit.
            if (detailTimer.isActive() || mesh.triangles.size()<512 || dpr!=1 ||
                area.isEmpty() || cost>modelImageBudget) {
                drawTriangles(painter, {}, true);
                return bounds;
            }
            modelImageBudget -= cost;
            auto* image = visibleModelImages.object(key);
            if (!image) {
                QImage layer(area.size(),QImage::Format_ARGB32_Premultiplied);
                if (layer.isNull()) {
                    drawTriangles(painter, {}, true);
                    return bounds;
                }
                layer.fill(Qt::transparent);
                QPainter wire(&layer);
                wire.setPen(painter.pen());
                wire.translate(-area.topLeft());
                drawTriangles(wire, {}, true);
                wire.end();
                image = new QImage(std::move(layer));
                visibleModelImages.insert(key,image,cost);
            } else if (traceFrames) {
                setProperty("largeGridHits",property("largeGridHits").toInt()+1);
            }
            painter.drawImage(area.topLeft(),*image);
            return bounds;
        }
        auto* image = gridImages.object(key);
        if (!image) {
            image = new QImage(QSize(qCeil(padded.width() * dpr), qCeil(padded.height() * dpr)),
                               QImage::Format_ARGB32_Premultiplied);
            image->setDevicePixelRatio(dpr);
            image->fill(Qt::transparent);
            {
                QPainter wire(image);
                wire.setPen(painter.pen());
                drawTriangles(wire, padded.topLeft(), false);
            }
            gridImages.insert(key, image, image->sizeInBytes());
        }
        painter.drawImage(padded.topLeft(), *image);
        return bounds;
    }
    double gridDetailOpacity(double fade) const {
        if (!e.entityNameZoom) return 1.;
        const auto percent = scale*100.f;
        return std::clamp((double(percent)/e.entityNameZoom-1.)*fade,0.,1.);
    }
    double gridEntityOpacity(bool priority, const QRectF& bounds) const {
        const auto size = std::max(bounds.width(),bounds.height());
        return gridDetailOpacity(priority ? 2. : std::clamp(size/24.,.5,1.));
    }
    static void drawDirectionArrow(QPainter& p, const QLineF& line, double opacity = 1.) {
        const auto length = line.length();
        if (length < 1) return;
        const auto direction = (line.p2() - line.p1()) / length;
        const auto headLength = std::min(7., length * .4);
        const auto base = line.p2() - direction * headLength;
        const QPointF side(-direction.y() * headLength * .5, direction.x() * headLength * .5);
        const QPointF head[]{base - side, line.p2(), base + side};
        QColor ink(entityDirectionColor);
        ink.setAlphaF(float(opacity));
        p.setPen(QPen(ink, 2));
        p.drawLine(line);
        p.drawPolyline(head, 3);
    }
    void drawGridDirection(QPainter& p, QPointF center, QVector3D forward, double opacity) const {
        if (opacity<=0.) return;
        const QPointF facing(forward[horizontal()], -forward[vertical()]);
        const auto length = std::hypot(facing.x(), facing.y());
        if (length <= .001) return;
        const auto direction = facing / length;
        drawDirectionArrow(p, QLineF(center + direction * 6, center + direction * 24), opacity);
    }
    struct DirectionGuides {
        QUuid document;
        quint64 revision;
        int hidden;
        BrushKeys selection;
        QList<SceneBrush> brushes;
        QMap<QString,FgdClass> classes;
        QList<QPair<QVector3D,QVector3D>> arrows;
    };
    std::optional<DirectionGuides> directionGuides;
    bool currentDirectionGuides(const MapDraft& draft) const {
        const auto& cached = e.views.first()->directionGuides;
        return cached && cached->document==draft.documentId() && cached->revision==draft.revision() &&
               cached->hidden==e.viewportHiddenGroups() && cached->brushes.isSharedWith(e.scene.brushes) &&
               cached->classes.isSharedWith(e.studio.catalog().classes()) && cached->selection==e.solids;
    }
    static void drawPerspectiveDirection(QPainter& p, const EditorCamera& camera, QSize viewport,
                                         QVector3D center, QVector3D forward) {
        auto line = projectSegment(center,center+forward*40.f,camera,viewport);
        if (!line) return;
        // Include the arrowhead and pen when discarding off-screen segments.
        const auto outside = [](qreal a,qreal b,int edge) {
            return (a < -10 && b < -10) || (a > edge+10 && b > edge+10);
        };
        if (outside(line->x1(),line->x2(),viewport.width()) ||
            outside(line->y1(),line->y2(),viewport.height())) return;
        // Segment clipping sorts the endpoints in near-to-far order.
        if (QVector3D::dotProduct(forward,camera.forward())<0) line->setPoints(line->p2(),line->p1());
        drawDirectionArrow(p,*line);
    }
    struct GridDirections {
        decltype(DirectionGuides::arrows) arrows;
        View plane;
        QVector3D center;
        float scale;
        double opacity;
        QSize viewport;
        QImage image;
    };
    std::optional<GridDirections> gridDirections;
    bool drawDenseDirections(QPainter& p, const EditorCamera& projection, const DirectionGuides& guides, double opacity) {
        const auto& arrows = guides.arrows;
        const auto viewport = size();
        const auto ratio = devicePixelRatioF();
        const auto extent = viewport*ratio;
        if (extent.isEmpty() || p.testRenderHint(QPainter::Antialiasing) || p.opacity()!=1 ||
            p.compositionMode()!=QPainter::CompositionMode_SourceOver) return false;
        const auto pixels = qint64(extent.width())*extent.height();
        if (kind!=Perspective) {
            // Camera navigation moves the frustum over a stationary grid.
            // Keep the arrows above it, in the same order as a full paint.
            if (arrows.size()<denseOutlineThreshold || pixels>(4ll<<20)) return false;
            if (!gridDirections || !gridDirections->arrows.isSharedWith(arrows) ||
                gridDirections->plane!=kind || gridDirections->center!=gridCenter ||
                gridDirections->scale!=scale || gridDirections->opacity!=opacity || gridDirections->viewport!=viewport ||
                gridDirections->image.devicePixelRatio()!=ratio) {
                QImage image(extent,QImage::Format_ARGB32_Premultiplied);
                if (image.isNull()) return false;
                image.setDevicePixelRatio(ratio);
                image.fill(Qt::transparent);
                QPainter layer(&image);
                for (const auto& arrow : arrows) drawGridDirection(layer,screen(arrow.first),arrow.second,opacity);
                layer.end();
                gridDirections.emplace(GridDirections{arrows,kind,gridCenter,scale,opacity,viewport,std::move(image)});
            }
            p.drawImage(QPoint(),gridDirections->image);
            return true;
        }
        return drawOpaqueLayers(p,arrows.size(),[&](QPainter& painter,qsizetype begin,qsizetype end) {
            for (auto i=begin;i<end;++i)
                drawPerspectiveDirection(painter,projection,viewport,arrows[i].first,arrows[i].second);
        });
    }
    // Preserve Qt's joins, dashes and clipping. Every worker uses the same
    // opaque colour on transparent pixels, so overlapping marks agree.
    template<class Draw>
    bool drawOpaqueLayers(QPainter& p, qsizetype n, Draw draw, QImage* combined = nullptr) const {
        const auto ratio = devicePixelRatioF();
        const auto extent = size()*ratio;
        if (n<1024 || extent.isEmpty() || p.testRenderHint(QPainter::Antialiasing) || p.opacity()!=1 ||
            p.compositionMode()!=QPainter::CompositionMode_SourceOver) return false;
        const auto pixels = qint64(extent.width())*extent.height();
        const auto count = std::min<qint64>({8, QThreadPool::globalInstance()->maxThreadCount(),
                                            n/512, (8ll<<20)/pixels});
        if (count<2) return false;
        std::vector<QImage> layers;
        for (int i=0;i<count;++i)
            if (layers.emplace_back(extent,QImage::Format_ARGB32_Premultiplied).isNull()) return false;
        QtConcurrent::blockingMap(layers,[&](QImage& layer) {
            const auto lane = &layer-layers.data();
            layer.setDevicePixelRatio(ratio);
            layer.fill(Qt::transparent);
            QPainter painter(&layer);
            draw(painter,n*lane/count,n*(lane+1)/count);
        });
        if (combined) {
            *combined = std::move(layers.front());
            QPainter merge(combined);
            for (size_t i=1;i<layers.size();++i) merge.drawImage(QPoint(),layers[i]);
            merge.end();
            p.drawImage(QPoint(),*combined);
        } else for (const auto& layer : layers) p.drawImage(QPoint(),layer);
        return true;
    }
    void drawSelectionGuides(QPainter& p, const BrushScene& shown) {
        const auto* draft = e.studio.activeDraft();
        // All panes project the same world-space arrows. Keep one copy on the
        // primary pane. During translation the arrows still describe the
        // committed brushes. Only the separate preview outline moves.
        auto& cached = e.views.first()->directionGuides;
        const bool reuse = draft && &shown==&e.scene && e.solids.size()>=denseOutlineThreshold &&
                           (!e.handlePreview || e.handleMode==HandleMode::Scale);
        if (!reuse) cached.reset();
        if (!cached || kind==Perspective || cached->arrows.size()<denseOutlineThreshold) gridDirections.reset();
        if (!draft || (e.solids.isEmpty() && e.entity < 0)) return;
        const auto opacity = kind==Perspective ? 1. : gridDetailOpacity(2.);
        const auto& catalog = e.studio.catalog();
        const auto projection = sceneCamera();
        const auto draw = [&](QVector3D center, QVector3D forward) {
            if (forward.isNull()) return;
            if (kind != Perspective) {
                drawGridDirection(p, screen(center), forward, opacity);
            } else drawPerspectiveDirection(p,projection,size(),center,forward);
        };
        if (e.solids.isEmpty()) {
            const auto point = std::find_if(shown.points.cbegin(), shown.points.cend(),
                                            [&](const auto& p) { return p.entity == e.entity; });
            if (e.showSoundRange && point != shown.points.cend()) {
                if (const auto range = soundRange(*draft, *point)) {
                    const auto origin = point->position + e.selectionDelta;
                    if (kind == Perspective)
                        drawSoundSphere(p, *range, origin, projection);
                    else
                        drawSoundCircle(p, *range, screen(origin), scale);
                }
            }
            if (opacity<=0.) return;
            if (point != shown.points.cend() && rotationCurrent()) {
                const auto forward = pointRotation().apply({1,0,0});
                draw(point->position, QVector3D(forward[0],forward[1],forward[2]));
            } else if (point != shown.points.cend() && (point->classname == "light_spot" || point->classname == "light_environment")) {
                const auto target = draft->firstValue(e.entity,"target");
                const auto orientation = EntityRotation::read(*draft,e.entity,catalog,false);
                const auto forward = BrushRotation::xyz(orientation.xyz).apply({1,0,0});
                auto direction = QVector3D(forward[0],forward[1],forward[2]);
                if (!target.isEmpty()) {
                    for (const auto& other : shown.points)
                        if (draft->firstValue(other.entity,"targetname") == target)
                            direction = (other.position-point->position).normalized();
                }
                draw(point->position,direction);
            } else if (point != shown.points.cend() && !point->isTeleportDestination())
                draw(point->position, entityFacing(*draft, point->entity, catalog, false));
            return;
        }

        if (opacity<=0.) return;
        const auto hidden = e.viewportHiddenGroups();
        if (reuse && currentDirectionGuides(*draft)) {
            if (drawDenseDirections(p,projection,*cached,opacity)) return;
            for (const auto& arrow : std::as_const(cached->arrows)) draw(arrow.first,arrow.second);
            return;
        }
        if (reuse) {
            cached.emplace(DirectionGuides{draft->documentId(),draft->revision(),hidden,e.solids,
                                           shown.brushes,catalog.classes(),{}});
            if (traceFrames) {
                e.setProperty("directionGuideBuilds",e.property("directionGuideBuilds").toInt()+1);
                e.setProperty("directionGuideMembers",e.solids.size());
            }
        }
        QHash<int, QVector3D> directions;
        // Guides depend on the owner, not on the number of selected brushes.
        if (draft->document().entities().size()==1) {
            const int owner = draft->entityIdAt(0);
            directions.insert(owner,entityFacing(*draft,owner,catalog,true));
        } else {
            for (const auto& [entity, brush] : std::as_const(e.solids))
                if (!directions.contains(entity)) directions.insert(entity, entityFacing(*draft, entity, catalog, true));
        }
        directions.removeIf([](QHash<int, QVector3D>::iterator it) { return it.value().isNull(); });
        if (directions.isEmpty()) return;
        QHash<int, MapEditor::Bounds> bounds;
        for (const auto& solid : shown.brushes) {
            if (!directions.contains(solid.entity) || (solid.displayGroups & e.viewportHiddenGroups())) continue;
            auto it = bounds.find(solid.entity);
            if (it == bounds.end()) {
                bounds.insert(solid.entity, {solid.low, solid.high});
                continue;
            }
            for (int axis = 0; axis < 3; ++axis) {
                it->low[axis] = std::min(it->low[axis], solid.low[axis]);
                it->high[axis] = std::max(it->high[axis], solid.high[axis]);
            }
        }
        for (auto it = bounds.cbegin(); it != bounds.cend(); ++it) {
            const auto center = (it->low + it->high) * .5f;
            const auto forward = directions.value(it.key());
            if (reuse) cached->arrows.append({center,forward});
            draw(center,forward);
        }
    }
    // Cache world coordinates so a pan or zoom only changes the painter transform.
    // Preserve the drawing order across colour changes and paint labels in screen coordinates.
    std::optional<SelectionGrid> selectionGrid;
    struct FaceGrid {
        QImage strokes;
        QList<SceneBrush> source;
        QVector3D center;
        double scale{};
        int h{}, v{};
        bool vertices{}, large{};
        BrushKeys keys;
        int entity{}, brush{};
        bool navigating{}, groupColors{};
        bool sameGeometry(const QList<SceneBrush>& next) const {
            if (source.isSharedWith(next)) return true;
            if (source.size()!=next.size()) return false;
            return std::equal(source.cbegin(),source.cend(),next.cbegin(),[](const SceneBrush& a,const SceneBrush& b) {
                if (a.entity!=b.entity || a.index!=b.index || a.displayGroups!=b.displayGroups ||
                    a.low!=b.low || a.high!=b.high ||
                    a.axisAlignedBox!=b.axisAlignedBox || a.faces.size()!=b.faces.size()) return false;
                return a.faces.isSharedWith(b.faces) ||
                    std::equal(a.faces.cbegin(),a.faces.cend(),b.faces.cbegin(),
                        [](const auto& x,const auto& y) {return x.vertices==y.vertices;});
            });
        }
    } faceGrid;
    std::shared_ptr<std::atomic_bool> fullMarksCancel;
    BrushKeys navigationKeys;
    QList<SceneBrush> navigationSource;
    QVector<WireRun> navigationSelection;
    bool allSelected(const QList<SceneBrush>& brushes, const BrushKeys& selectedKeys) {
        if (navigationSource.isSharedWith(brushes) && navigationKeys==selectedKeys) return true;
        for (const auto& b : brushes)
            if (!selectedKeys.contains({b.entity,b.index})) return false;
        if (detailTimer.isActive()) {
            navigationSource = brushes;
            navigationKeys = selectedKeys;
        }
        return true;
    }
    QVector<WireRun> gridWire;
    // One transparent layer per projection. The extra border lets a pan expose
    // new lines without replaying the entire map for each mouse event.
    QImage wireImage;
    // Keep scratch storage only across consecutive wheel events. Every pass
    // still clears its pixels and uses the current projection.
    std::vector<QImage> zoomLayers;
    QTransform wireTransform;
    qsizetype appendedBrushes{};
    bool tightWireBounds{}, linkedPan{};
    QPointF wireOrigin;
    float wireScale{};
    bool wireVertices{}, wireCenters{};
    QList<SceneBrush> wireSource;
    QHash<int,QString> wireLabels;
    int wireHidden{};
    bool wireGroupColors{};
    std::optional<QFuture<QVector<WireRun>>> pendingWire;
    QFutureWatcher<QVector<WireRun>>* openingProjection{};
    static QVector<WireRun> projectedWire(const BrushScene& shown, int hidden, bool groupColors, int h,
                                          int verticalAxis, qsizetype firstBrush, qsizetype end = -1,
                                          const BrushKeys* filter = nullptr) {
        if (end<0) end = shown.brushes.size();
        QElapsedTimer wireClock;
        wireClock.start();
        const auto log=qScopeGuard([&] {
            if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE") && end-firstBrush>32768)
                qInfo("wire h=%d v=%d projection_us=%lld",h,verticalAxis,wireClock.nsecsElapsed()/1000);
        });
        QVector<WireRun> runs;
        using XY = std::pair<float,float>;
        // Pack the exact float coordinates, including a canonical zero.
        // Adjacent faces share most projected endpoints.
        // Number projected vertices once per colour run. Edge keys then fit
        // in a single word, and adjacent polygon edges reuse the last endpoint.
        // A large run contains millions of repeated endpoints. Cache exact
        // packed keys in bounded tables. A collision only evicts an entry:
        // drawing the same canonical opaque line twice in one run is safe.
        // Never reuse an id across a colour change or a selection filter.
        const bool local = !filter && end-firstBrush>=32768;
        struct Entry {
            quint64 key;
            quint32 run, id;
        };
        struct WireTable {
            std::vector<Entry> entries;
            explicit WireTable(size_t n) : entries(n) {}
            quint32& lookup(quint64 key, quint32 run) {
                // Mix both float coordinates, including zeros on grid lines.
                quint64 h=(key^(key>>27))*0x9e3779b97f4a7c15ULL;
                auto& slot=entries[(h>>32)&(entries.size()-1)];
                if (slot.run!=run || slot.key!=key) slot={key,run,0};
                return slot.id;
            }
        };
        WireTable edgeIds(local ? 65536 : 0), vertexIds(local ? 32768 : 0), centerIds(local ? 8192 : 0);
        QSet<quint64> edges, centers;
        QHash<quint64,quint32> vertices;
        auto packed = [](XY v) {
            auto bits = [](float x) { return x==0 ? quint32(0) : std::bit_cast<quint32>(x); };
            return (quint64(bits(v.first))<<32) | bits(v.second);
        };
        auto projected = [&](QVector3D v) { return XY{v[h], -v[verticalAxis]}; };
        auto first = [](auto& seen, const auto& key) {
            const auto count = seen.size();
            seen.insert(key);
            return seen.size()!=count;
        };
        for (qsizetype i=firstBrush;i<end;++i) {
            const auto& solid = shown.brushes.at(i);
            if (solid.displayGroups & hidden) continue;
            if (filter && !filter->contains({solid.entity,solid.index})) continue;
            QColor color(149, 186, 202);
            if (shown.entityLabels.contains(solid.entity)) color = QColor(204, 138, 255);
            else if (groupColors && solid.displayGroups)
                color = QColor::fromHsv((solid.displayGroups * 43) % 360, 150, 220);
            if (runs.isEmpty() || runs.last().color != color) {
                runs.append(WireRun{color, {}, {}, {}, {}});
                if (!local) {
                    edges.clear();
                    vertices.clear();
                    centers.clear();
                    if (runs.size()==1 && !groupColors) {
                        const auto n=std::min<qsizetype>(filter ? filter->size() : end-firstBrush,100000);
                        edges.reserve(3*n);
                        vertices.reserve(2*n);
                        centers.reserve(n);
                    }
                }
            }
            auto& run = runs.last();
            const auto low = projected(solid.low), high = projected(solid.high);
            run.bounds |= QRectF(QPointF(low.first,high.second),QPointF(high.first,low.second));
            const auto center = projected((solid.low + solid.high) * .5f);
            const auto serial=quint32(runs.size());
            const auto unique=[&](WireTable& table,QSet<quint64>& seen,quint64 key) {
                if (!local) return first(seen,key);
                return !std::exchange(table.lookup(key,serial),1u);
            };
            if (unique(centerIds,centers,packed(center))) run.centers.append({center.first,center.second});
            auto vertex = [&](const XY& xy) {
                const auto key=packed(xy);
                auto& index=local ? vertexIds.lookup(key,serial) : vertices[key];
                if (!index) {
                    run.vertices.append({xy.first,xy.second});
                    index = quint32(run.vertices.size());
                }
                return index;
            };
            auto edge = [&](quint32 a, quint32 b) {
                if (a==b) return;
                const auto key=(quint64(std::min(a,b))<<32)|std::max(a,b);
                if (!unique(edgeIds,edges,key)) return;
                const auto& from = run.vertices.at(a-1);
                const auto& to = run.vertices.at(b-1);
                const bool forward = from.x()<to.x() || (from.x()==to.x() && from.y()<to.y());
                run.edges.append(forward ? QLineF(from,to) : QLineF(to,from));
            };
            if (solid.axisAlignedBox) {
                // All six faces project onto the same four corners in an orthographic view.
                const auto a = vertex(low), b = vertex({low.first,high.second});
                const auto c = vertex(high), d = vertex({high.first,low.second});
                edge(a, b);
                edge(b, c);
                edge(c, d);
                edge(d, a);
                continue;
            }
            for (const auto& face : solid.faces) {
                if (face.vertices.isEmpty()) continue;
                auto from = vertex(projected(face.vertices.last()));
                for (const auto& v : face.vertices) {
                    const auto to = vertex(projected(v));
                    edge(from, to);
                    from = to;
                }
            }
        }
        return runs;
    }
    bool extendGridWire() {
        const auto& next = e.scene.brushes;
        const auto added = next.size()-wireSource.size();
        // Deduplication is local to each addition. Periodically rebuild to
        // remove shared edges across additions and bound the synchronous work.
        if (added<=0 || added+appendedBrushes>2048 || wireSource.isEmpty() || pendingWire ||
            wireHidden!=e.viewportHiddenGroups() || wireGroupColors!=e.groupColors ||
            wireLabels!=e.scene.entityLabels) return false;
        for (qsizetype i=0;i<wireSource.size();++i) {
            const auto& a = wireSource.at(i);
            const auto& b = next.at(i);
            if (a.entity!=b.entity || a.index!=b.index || a.displayGroups!=b.displayGroups ||
                a.axisAlignedBox!=b.axisAlignedBox || a.low!=b.low || a.high!=b.high ||
                !a.faces.isSharedWith(b.faces)) return false;
        }
        auto extra = projectedWire(e.scene,wireHidden,wireGroupColors,horizontal(),vertical(),wireSource.size());
        if (!wireImage.isNull()) {
            QPainter layer(&wireImage);
            paintWireRuns(layer,wireTransform,QRect(QPoint(),wireImage.deviceIndependentSize().toSize()),extra,wireVertices,wireCenters);
        }
        for (auto& run : extra) {
            if (gridWire.isEmpty() || gridWire.last().color!=run.color) {
                gridWire.append(std::move(run));
            } else {
                auto& previousRun = gridWire.last();
                previousRun.bounds |= run.bounds;
                previousRun.edges.append(std::move(run.edges));
                previousRun.vertices.append(std::move(run.vertices));
                previousRun.centers.append(std::move(run.centers));
            }
        }
        wireSource = next;
        wireLabels = e.scene.entityLabels;
        appendedBrushes += added;
        return true;
    }
    // During full-selection navigation the projected wire already contains
    // all visible edges and centres. Tint a copy, keeping the normal cache
    // intact for deselection and the exact two-pixel strokes on idle.
    void drawLoadingBadge(QPainter& painter) const {
        const auto text=uiText("正在加载地图几何体…");
        const auto box=painter.fontMetrics().boundingRect(text).adjusted(-6,-3,6,3);
        const QRect badge(QPoint(8,height()-box.height()-8),box.size());
        painter.save();
        painter.fillRect(badge,QColor(22,26,31,220));
        painter.setPen(Qt::white);
        painter.drawText(badge,Qt::AlignCenter,text);
        painter.restore();
    }
    bool drawNavigationWire(QPainter& p, const BrushScene& shown, bool preview, QVector3D translation = {}) {
        const int hidden = e.viewportHiddenGroups();
        if (!wireSource.isSharedWith(shown.brushes) || !wireLabels.isSharedWith(shown.entityLabels) ||
            wireHidden != hidden || wireGroupColors != e.groupColors) {
            wireImage = {};
            pendingWire = {};
            wireSource = shown.brushes;
            wireLabels = shown.entityLabels;
            wireHidden = hidden;
            wireGroupColors = e.groupColors;
            appendedBrushes = 0;
            gridWire = projectedWire(shown,hidden,wireGroupColors,horizontal(),vertical(),0);
        } else if (pendingWire) {
            if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                qInfo("projection kind=%d ready=%d",int(kind),int(pendingWire->isFinished()));
            gridWire = pendingWire->takeResult();
            pendingWire.reset();
        }
        QTransform transform;
        transform.translate(width() * .5, height() * .5);
        transform.scale(scale, scale);
        transform.translate(translation[horizontal()]-gridCenter[horizontal()], gridCenter[vertical()]-translation[vertical()]);
        // A zoom anchored away from the centre can move the entire map out of
        // view. Preserve the previous cache for the return trip.
        if (gridWire.size()==1 && !gridWire.front().bounds.isEmpty() &&
            !transform.mapRect(gridWire.front().bounds).intersects(QRectF(rect()).adjusted(-5,-5,5,5))) return preview;
        const int border = tightWireBounds ? 0 : 96;
        const auto ratio = devicePixelRatioF();
        const auto pixels = size()*ratio + QSize(2*border,2*border);
        const auto origin = transform.map(QPointF()) * ratio;
        const bool centers = e.tool->currentIndex() == Select;
        const auto shift = origin-wireOrigin;
        const auto offset = shift.toPoint();
        // Linked panes can have a different scale. During movement, snap
        // their background to the nearest device pixel. The 150 ms detail
        // repaint restores the exact transform. Picking always uses world coordinates.
        const bool movingLinkedPane = (linkedPan && detailTimer.isActive()) || !translation.isNull();
        auto blit = [&](QPointF at) {
            if (preview) {
                auto red = wireImage.copy();
                if (!red.isNull()) {
                    QPainter tint(&red);
                    tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tint.fillRect(QRectF(QPointF(),red.deviceIndependentSize()),QColor("#ff4545"));
                    tint.end();
                    p.drawImage(at,red);
                    return true;
                }
            }
            p.drawImage(at,wireImage);
            return false;
        };
        // When the complete projection fits in the cached image, even a
        // large camera jump cannot expose any missing lines or centre marks.
        const auto coversView = [&] {
            if (std::abs(offset.x())<=border && std::abs(offset.y())<=border) return true;
            if (!e.followCamera || gridWire.size()!=1 || gridWire.front().bounds.isEmpty()) return false;
            const QRectF imageRect(QPointF(),wireImage.deviceIndependentSize());
            return imageRect.adjusted(6,6,-6,-6).contains(wireTransform.mapRect(gridWire.front().bounds));
        };
        if (!wireImage.isNull() && wireImage.size()==pixels && wireImage.devicePixelRatio()==ratio &&
            wireScale==scale && wireVertices==e.drawVertices && wireCenters==centers &&
            coversView() &&
            (movingLinkedPane || (shift-offset).manhattanLength()<.001)) {
            return blit((QPointF(offset)-QPointF(border,border))/ratio);
        }
        if (traceFrames) setProperty("gridWireBuilds",property("gridWireBuilds").toInt()+1);
        if (wireImage.size()!=pixels) wireImage = {};
        wireVertices = e.drawVertices;
        wireCenters = centers;
        // Cap the optional layer at 16 MiB. Allocation failure and very large
        // displays still use the original vector renderer.
        if (wireImage.isNull() && qint64(pixels.width())*pixels.height() <= 4*1024*1024)
            wireImage = QImage(pixels,QImage::Format_ARGB32_Premultiplied);
        if (wireImage.isNull()) {
            paintWireRuns(p,transform,rect(),gridWire,wireVertices,wireCenters);
            return false;
        }
        wireImage.setDevicePixelRatio(ratio);
        wireImage.fill(Qt::transparent);
        wireScale = scale;
        const auto pad = border/ratio;
        transform *= QTransform::fromTranslate(pad,pad);
        // A detail paint at one end of the map must not crop the opposite
        // end out of a full-map cache. Shift by whole device pixels only.
        QPointF recenter;
        if (e.followCamera && gridWire.size()==1 && !gridWire.front().bounds.isEmpty()) {
            const QRectF area(QPointF(),wireImage.deviceIndependentSize());
            const auto bounds = transform.mapRect(gridWire.front().bounds);
            if (bounds.width()+14<=area.width() && bounds.height()+14<=area.height()) {
                recenter = ((area.center()-bounds.center())*ratio).toPoint();
                transform *= QTransform::fromTranslate(recenter.x()/ratio,recenter.y()/ratio);
            }
        }
        wireOrigin = origin+recenter;
        wireTransform = transform;
        const QRect viewport(QPoint(),wireImage.deviceIndependentSize().toSize());
        // A single opaque colour can be composited in independent slices.
        // Keep multi-colour runs in order and bound all scratch layers to 32 MiB.
        const int workers = std::clamp(QThreadPool::globalInstance()->maxThreadCount(),1,12);
        const int slices = gridWire.size()==1 && gridWire.front().color.alpha()==255 &&
                           pixels.width()<=32767 && pixels.height()<=32767 ? int(std::min<qsizetype>(
            {workers,gridWire.front().edges.size()/16000,(32<<20)/wireImage.sizeInBytes()})) : 1;
        std::vector<QImage> temporary;
        auto& layers = tightWireBounds && detailTimer.isActive() ? zoomLayers : temporary;
        if (!layers.empty() && (int(layers.size())!=slices || layers.front().size()!=pixels ||
                                layers.front().devicePixelRatio()!=ratio)) layers.clear();
        if (slices>1 && layers.empty()) {
            if (traceFrames) setProperty("gridWireAllocations",property("gridWireAllocations").toInt()+1);
            layers.reserve(slices);
            for (int i=0;i<slices;++i) {
                auto& image = layers.emplace_back(pixels,wireImage.format());
                if (image.isNull()) { layers.clear(); break; }
                image.setDevicePixelRatio(ratio);
            }
        }
        if (traceFrames) setProperty("gridWireSlices",layers.empty() ? 1 : slices);
        if (!layers.empty()) {
            paintWireLayers(layers,viewport);
        } else {
            QPainter layer(&wireImage);
            paintWireRuns(layer,transform,viewport,gridWire,wireVertices,wireCenters);
        }
        return blit(QPointF(-pad,-pad)-recenter/ratio);
    }
    struct WireWork {
        std::atomic<qsizetype> edges{}, vertices{}, centers{};
    };
    void paintWireLayers(std::vector<QImage>& layers, const QRect& viewport) {
        // Side elevations often fill only a narrow strip of the viewport.
        // Include the entire cross, vertex pen and pixel rounding on both sides.
        const auto bounds = wireTransform.mapRect(gridWire.front().bounds);
        const auto ratio = wireImage.devicePixelRatio();
        const auto margin = 6*std::max(1.,ratio);
        const auto row = [&](double y) {
            return qsizetype(std::clamp(y,0.,double(wireImage.height())))*wireImage.width();
        };
        const auto begin = row(bounds.top()*ratio-margin);
        const auto end = row(bounds.bottom()*ratio+margin);
        WireWork work;
        QtConcurrent::blockingMap(layers,[&](QImage& image) {
            auto* data = reinterpret_cast<QRgb*>(image.bits());
            std::fill(data+begin,data+end,QRgb(0));
            paintWireLayer(image,viewport,work,gridWire.front(),wireTransform,wireVertices,wireCenters);
        });
        // All layers are identical in device pixels and contain only zero
        // or the same opaque colour (no antialiasing). Their union is exact
        // and avoids a logical-coordinate image transform at fractional DPI.
        auto* dst = reinterpret_cast<QRgb*>(wireImage.bits());
        for (const auto& image : layers) {
            const auto* src = reinterpret_cast<const QRgb*>(image.constBits());
            for (qsizetype i=begin;i<end;++i) dst[i] |= src[i];
        }
    }
    static void paintCenters(QPainter& p, const QTransform& transform, const QRect& viewport,
                             const QColor& color, std::span<const QPointF> centers) {
        p.resetTransform();
        p.setPen(color);
        const auto markers = viewport.adjusted(-3,-3,3,3);
        QVarLengthArray<QLineF,512> crosses;
        for (const auto& center : centers) {
            const auto c = transform.map(center);
            if (!markers.contains(c.toPoint())) continue;
            crosses.append(QLineF(c - QPointF(3, 3), c + QPointF(3, 3)));
            crosses.append(QLineF(c - QPointF(-3, 3), c + QPointF(-3, 3)));
        }
        p.drawLines(crosses.constData(),int(crosses.size()));
    }
    static void paintWireLayer(QImage& image, const QRect& viewport, WireWork& work, const WireRun& run,
                               const QTransform& transform, bool drawVertices, bool drawCenters) {
        const auto ratio = image.devicePixelRatio();
        const auto device = transform * QTransform::fromScale(ratio,ratio);
        const auto visible = transform.inverted().mapRect(QRectF(viewport).adjusted(-4,-4,4,4));
        constexpr qsizetype block = 256;
        const auto blocks = [&](const auto& list, auto& cursor, auto draw) {
            const std::span all(list.constData(),size_t(list.size()));
            for (;;) {
                const auto i = cursor.fetch_add(block,std::memory_order_relaxed);
                if (i>=list.size()) break;
                draw(all.subspan(size_t(i),size_t(std::min(block,list.size()-i))));
            }
        };
        QPen pen(run.color);
        pen.setCosmetic(true);
        blocks(run.edges,work.edges,[&](std::span<const QLineF> lines) {
            QVarLengthArray<QLineF,block> fallback;
            WireRaster raster(image,run.color.rgba());
            for (const auto& line : lines) {
                if ((line.x1()<visible.left() && line.x2()<visible.left()) ||
                    (line.x1()>visible.right() && line.x2()>visible.right()) ||
                    (line.y1()<visible.top() && line.y2()<visible.top()) ||
                    (line.y1()>visible.bottom() && line.y2()>visible.bottom())) continue;
                if (!raster.line(device.map(line.p1()),device.map(line.p2()))) fallback.append(line);
            }
            if (fallback.isEmpty()) return;
            QPainter painter(&image);
            painter.setWorldTransform(transform);
            painter.setPen(pen);
            painter.drawLines(fallback.constData(),int(fallback.size()));
        });
        if (drawVertices) {
            pen.setWidth(4);
            blocks(run.vertices,work.vertices,[&](std::span<const QPointF> points) {
                QVarLengthArray<QPointF,block> fallback;
                WireRaster raster(image,run.color.rgba());
                for (const auto& point : points)
                    if (visible.contains(point) && !raster.vertex(device.map(point))) fallback.append(point);
                if (fallback.isEmpty()) return;
                QPainter painter(&image);
                painter.setWorldTransform(transform);
                painter.setPen(pen);
                painter.drawPoints(fallback.constData(),int(fallback.size()));
            });
        }
        if (drawCenters && ratio==1.) {
            // The centre crosses have two fixed six-pixel diagonals. Use
            // the same aliased raster as the edges when neither is clipped.
            // Leave clipping and scaled pens to Qt.
            blocks(run.centers,work.centers,[&](auto centers) {
                QVarLengthArray<QPointF,block> clipped;
                WireRaster raster(image,run.color.rgba());
                for (const auto& point : centers) {
                    if (!visible.contains(point)) continue;
                    const auto c = transform.map(point);
                    if (!raster.line(c-QPointF(3,3),c+QPointF(3,3)) ||
                        !raster.line(c-QPointF(-3,3),c+QPointF(-3,3))) clipped.append(point);
                }
                if (clipped.isEmpty()) return;
                QPainter painter(&image);
                paintCenters(painter,transform,viewport,run.color,{clipped.constData(),size_t(clipped.size())});
            });
        } else if (drawCenters) {
            QPainter painter(&image);
            blocks(run.centers,work.centers,[&](auto centers) {
                paintCenters(painter,transform,viewport,run.color,centers);
            });
        }
    }
    static void paintWireRuns(QPainter& p, const QTransform& transform, const QRect& viewport,
                              const QVector<WireRun>& runs, bool vertices, bool centers, QColor tint = {}) {
        p.save();
        for (const auto& run : runs) {
            p.setWorldTransform(transform);
            const auto color = tint.isValid() ? tint : run.color;
            QPen pen(color);
            pen.setCosmetic(true);
            p.setPen(pen);
            p.drawLines(run.edges.constData(),int(run.edges.size()));
            if (vertices) {
                pen.setWidth(4);
                p.setPen(pen);
                p.drawPoints(run.vertices.constData(),int(run.vertices.size()));
            }
            if (centers)
                paintCenters(p,transform,viewport,color,{run.centers.constData(),size_t(run.centers.size())});
        }
        p.restore();
    }
    // Opaque selection marks have no draw-order dependency. Keep the exact
    // per-face strokes when idle, with at most 32 MiB of temporary layers.
    // A tool switch only changes the highlight colour and centre crosses.
    // Keep the committed projection, then refine it if the new tool stays active.
    void prepareAlternateMarks() {
        if (selectionGrid->preparingAlternate) return;
        selectionGrid->preparingAlternate = true;
        const auto id = selectionGrid->marks.cacheKey();
        QTimer::singleShot(detailTimer.interval(),this,[this,id] {
            if (!selectionGrid || selectionGrid->marks.cacheKey()!=id) return;
            auto& base = *selectionGrid;
            const auto& currentKeys = e.regionPoints.isEmpty() ? e.solids : e.regionRenderKeys;
            if (e.pendingSelection || (e.tool->currentIndex()==Select)==base.selecting ||
                !wireSource.isSharedWith(e.scene.brushes) || base.keys!=currentKeys) {
                base.preparingAlternate = false;
                return;
            }
            SelectionGrid layer{base.h,base.v,base.hidden,base.colors,base.vertices,
                                base.size,base.ratio,base.scale,base.center,base.keys};
            layer.selecting = !base.selecting;
            auto* worker = new QFutureWatcher<QImage>(this);
            connect(worker,&QFutureWatcherBase::finished,this,[this,id,worker] {
                worker->deleteLater();
                if (!selectionGrid || selectionGrid->marks.cacheKey()!=id) return;
                selectionGrid->alternateMarks = worker->result();
                if ((e.tool->currentIndex()==Select)!=selectionGrid->selecting && !e.pendingSelection) {
                    invalidateCameraBackdrop();
                    requestFrame();
                }
            });
            worker->setFuture(QtConcurrent::run([layer=std::move(layer),brushes=wireSource]() mutable {
                layer.draw(std::span(brushes.constData(),size_t(brushes.size())));
                return layer.marks;
            }));
        });
    }
    // The complete world already has a wire image. Tint it immediately and
    // refine the two-pixel outlines without blocking the next drag. Keep just
    // one immutable snapshot per pane, even if several gestures overlap.
    void prepareFullMarks(const BrushScene& scene, const BrushKeys& selected) {
        if (fullMarksCancel && !fullMarksCancel->load(std::memory_order_relaxed)) return;
        fullMarksCancel = std::make_shared<std::atomic_bool>(false);
        SelectionGrid layer{horizontal(),vertical(),0,e.groupColors,e.drawVertices,
                            size(),devicePixelRatioF(),scale,gridCenter,selected};
        auto* worker = new QFutureWatcher<SelectionGrid>(this);
        connect(worker,&QFutureWatcherBase::finished,this,[this,worker,source=scene.brushes,cancel=fullMarksCancel] {
            worker->deleteLater();
            if (fullMarksCancel!=cancel) return;
            fullMarksCancel.reset();
            if (cancel->load(std::memory_order_relaxed) || !source.isSharedWith(e.scene.brushes) ||
                e.pendingSelection || e.preparingSelection || e.solids.size()!=source.size() ||
                e.tool->currentIndex()!=Select || e.viewportHiddenGroups()) return;
            auto result = worker->result();
            if (!result.complete || result.marks.isNull()) return;
            const auto& currentKeys = e.regionPoints.isEmpty() ? e.solids : e.regionRenderKeys;
            if (result.keys==currentKeys &&
                result.size==size() && result.ratio==devicePixelRatioF() && result.center==gridCenter &&
                result.scale==scale && result.vertices==e.drawVertices &&
                result.h==horizontal() && result.v==vertical()) {
                selectionGrid = std::move(result);
                if (traceFrames) setProperty("gridFullMarksReady",true);
            }
            // The drag owns its background until release or cancellation.
            if (e.handlePreview || e.scalePreview || !e.selectionDelta.isNull()) return;
            invalidateCameraBackdrop();
            requestFrame();
        });
        worker->setFuture(QtConcurrent::run([layer=std::move(layer),brushes=scene.brushes,cancel=fullMarksCancel]() mutable {
            layer.draw(std::span(brushes.constData(),size_t(brushes.size())),cancel.get());
            return std::move(layer);
        }));
    }
    bool drawSelectionLayers(QPainter& painter, const BrushScene& scene, const BrushKeys& selectedKeys,
                             QRectF& bounds) const {
        SelectionGrid grid{horizontal(),vertical(),0,e.groupColors,e.drawVertices,
                           size(),devicePixelRatioF(),scale,gridCenter,selectedKeys};
        auto layers = grid.split(scene.brushes.size(),denseOutlineThreshold);
        if (layers.empty()) return false;
        QtConcurrent::blockingMap(layers,[&](SelectionGrid& layer) {
            layer.drawSlice(scene,size_t(&layer-layers.data()),layers.size());
        });
        for (const auto& layer : layers)
            if (layer.marks.isNull()) return false;
        for (const auto& layer : layers) {
            painter.drawImage(QPoint(),layer.marks);
            bounds |= layer.bounds;
        }
        return true;
    }
    bool drawHeldWire(QPainter& p, const SelectionWatcher& job, QRectF bounds, QVector3D offset, bool marked) const {
        const auto it = job.wires.constFind(this);
        if (it==job.wires.cend()) return false;
        // Project the transparent wire once, independently of the paper. Only
        // reuse it while it contains all geometry visible at the new zoom.
        const auto& t = it->transform;
        const auto factor = scale/t.m11();
        if (factor<.25 || factor>4.) return false;
        const auto stretch = job.worldScale();
        const auto fx = factor*stretch[horizontal()], fy = factor*stretch[vertical()];
        const auto pos = screen(offset)-QPointF(t.dx()*fx,t.dy()*fy);
        const auto extent = it->image.deviceIndependentSize();
        const QRectF target(pos,QSizeF(extent.width()*fx,extent.height()*fy));
        const auto visible = bounds.adjusted(-5,-5,5,5).intersected(QRectF(rect()));
        if (visible.isEmpty()) return true;
        if (!target.adjusted(-.5,-.5,.5,.5).contains(visible)) return false;
        p.drawImage(target,marked ? it->image : it->normal);
        return true;
    }
    void drawGridPaper(QPainter& p) {
#ifdef GAMS_QA_TRACE
        QaSpan paper(&QaPaint::gridMs,"grid_paper");
#endif
        p.fillRect(rect(), QColor("#1c2127"));
        const auto underlay = e.layers.underlays.constFind(kind);
        if (underlay != e.layers.underlays.cend() && underlay->brightness > 0) {
            QVector3D anchor;
            anchor[horizontal()] = float(underlay->anchor.x());
            anchor[vertical()] = float(underlay->anchor.y());
            p.save();
            p.setOpacity(underlay->brightness / 100.);
            p.drawImage(QRectF(screen(anchor), QSizeF(underlay->image.size()) * (scale * underlay->unitsPerPixel)), underlay->image);
            p.restore();
        }
        if (!detailTimer.isActive()) lastGridScale = scale;
        float step = gridSize() * scale;
        while (step < (e.hideSmallGrid ? 7 : 1))
            step *= 2;
        const auto origin = screen({});
        auto drawGrid = [&](double spacing, QColor color) {
            auto start = [spacing](double v) { return std::fmod(std::fmod(v, spacing) + spacing, spacing); };
            p.setPen(QPen(color, 1, e.dashedGrid ? Qt::DashLine : Qt::SolidLine));
            for (double x = start(origin.x()); x < width(); x += spacing)
                p.drawLine(QPointF(x, 0), QPointF(x, height()));
            for (double y = start(origin.y()); y < height(); y += spacing)
                p.drawLine(QPointF(0, y), QPointF(width(), y));
        };
        if (e.showGrid) {
            drawGrid(step, QColor("#343d45"));
            if (e.highlightEvery) drawGrid(step * e.highlightEvery, QColor("#505e6c"));
        }
        p.setPen(QColor("#695859"));
        p.drawLine(QPointF(0, origin.y()), QPointF(width(), origin.y()));
        p.setPen(QColor("#526b65"));
        p.drawLine(QPointF(origin.x(), 0), QPointF(origin.x(), height()));
        const double half = e.worldSize * .5 * scale;
        const QRectF workspace(origin.x()-half, origin.y()-half, 2*half, 2*half);
        const QRectF visible(rect());
        if (!workspace.contains(visible.adjusted(-1,-1,1,1))) {
            p.save();
            QPainterPath outside;
            outside.addRect(visible);
            outside.addRect(workspace.intersected(visible));
            p.fillPath(outside, QColor(0,0,0,105));
            p.setPen(QPen(QColor("#e5a45c"),2));
            p.setBrush(Qt::NoBrush);
            p.drawRect(workspace);
            p.restore();
        }
    }
    bool drawGrabStrokes(QPainter& p, const GrabMove& grab, QColor color) {
        if (grab.subset.size()<denseOutlineThreshold || e.drawVertices || e.viewportHiddenGroups() ||
            e.tool->currentIndex()!=Select || p.testRenderHint(QPainter::Antialiasing)) return false;
        constexpr int pad = 64;
        const auto extent = size()+QSize(2*pad,2*pad);
        const auto ratio = devicePixelRatioF();
        const auto pixels = extent*ratio;
        if (qint64(pixels.width())*pixels.height()>2*1024*1024) return false;
        auto shift = screen(grab.delta)-screen(grabStrokeDelta);
        // Keep a margin so objects entering the view aren't clipped. Only
        // the live overlay is rounded to device pixels, never the MAP delta.
        if (grabStrokes.isNull() || std::abs(shift.x())>=pad || std::abs(shift.y())>=pad) {
            grabStrokes=QPixmap(pixels);
            if (grabStrokes.isNull()) return false;
            grabStrokes.setDevicePixelRatio(ratio);
            grabStrokes.fill(Qt::transparent);
            grabStrokeDelta=grab.delta;
            shift={};
            QPainter layer(&grabStrokes);
            layer.translate(pad,pad);
            const auto visible=QRectF(rect()).adjusted(-pad-5,-pad-5,pad+5,pad+5);
            const auto project=[this](QVector3D v){return screen(v);};
            const GridStroke stroke{color,true,true,grab.subset.size()>=boundsPreviewThreshold,false,false};
            for (const auto& b : grab.moving.brushes) {
                const auto bounds=QRectF(screen(b.low),screen(b.high)).normalized();
                if (visible.intersects(bounds.adjusted(-1,-1,1,1)))
                    paintGridSolid(layer,b,bounds,stroke,project);
            }
            if (traceFrames) setProperty("grabStrokeBuilds",property("grabStrokeBuilds").toInt()+1);
        }
        p.drawPixmap(shift-QPointF(pad,pad),grabStrokes);
        return true;
    }
    void drawGridScene(QPainter& p, const BrushScene& shown, const LessonTarget& lesson, int selectedEntity, int selectedBrush,
                       const BrushKeys& selectedKeys, bool ghost, QVector3D delta, QRectF& selectedBounds, bool overlay=false) {
        QElapsedTimer gridClock;
        gridClock.start();
        if (traceFrames) setProperty("gridSceneDraws",property("gridSceneDraws").toInt()+1);
        if (!overlay) drawGridPaper(p);
#ifdef GAMS_QA_TRACE
        auto* qa = QaPaint::current;
        const auto geoStart = qa ? qa->now() : 0;
        if (qa) qa->stage("grid_geometry");
#endif
        const QColor entityColor("#cc8aff");
        const QColor selectionColor = e.tool->currentIndex() == Select ? QColor("#ff4545") : QColor("#ffc36c");
        QMap<int, QRectF> labelBounds;
        // Zoom is measured in logical pixels per map unit, independently for each pane.
        const bool labels = e.showEntityNames && gridDetailOpacity(1.)>0.;
        QRectF lessonBounds;
        std::optional<QPointF> lessonPoint;
        QPolygonF lessonFace;
        // The grid wire layer is CPU-side. Large pastes can reuse it for
        // unselected originals even when the 3D renderer fell back to software.
        const auto* source = static_cast<MapViewport*>(e.lastCameraView.data());
        const bool largePartial = selectedKeys.size() >= denseOutlineThreshold && selectedKeys.size() < shown.brushes.size();
        // Point keys accompany the brushes in a marquee. They are painted
        // separately below and must not exclude a complete brush selection.
        const bool denseWorld = e.solids.size()>=denseOutlineThreshold && e.solids.size()==shown.brushes.size() &&
                                !labels && selectedKeys.size()>=shown.brushes.size();
        // Another drag may arrive before the first paint after publication.
        // Keep both the ordinary wire and the partial selection marks at
        // their committed positions. Only the live outline is transformed.
        const bool dragBackdrop = largePartial && e.dragSelection && e.selectionBounds &&
            shown.entityLabels.isEmpty() && !e.viewportHiddenGroups() && lesson==LessonTarget{} &&
            ((!e.boundsPreview && !e.handlePreview && !e.selectionDelta.isNull()) ||
             (e.boundsPreview && e.handlePreview && e.handleMode==HandleMode::Scale));
        const bool stationarySelection = e.tool->currentIndex()==Select && !e.cutLine &&
            ((!e.boundsPreview && !e.handlePreview) || dragBackdrop) &&
            !e.scalePreview && !e.pendingShape && !e.pasteSolids && delta.isNull();
        const bool stationary = stationarySelection &&
            (denseWorld || largePartial || (source && source->walkGpu && source->walkGpu->isVulkan()));
        // A primitive's preview edges are painted after the stationary map.
        // Previously a selection left by the last creation forced a full redraw.
        const bool creating = e.tool->currentIndex()==Box && !e.handlePreview && !e.scalePreview &&
                              !e.pendingShape && !e.pasteSolids && delta.isNull();
        const bool cachedWire = &shown == &e.scene && shown.brushes.size() > 256 &&
            ((selectedBrush < 0 && selectedKeys.isEmpty()) || stationary || creating) &&
            !ghost && (e.selectionDelta.isNull() || (selectedBrush < 0 && selectedKeys.isEmpty()) ||
                       (stationary && dragBackdrop));
        const auto& ready = selectionGrid;
        const bool alternate = ready && ready->selecting!=(e.tool->currentIndex()==Select);
        const bool noBrushLabels = shown.entityLabels.isEmpty() || !labels;
        const bool completeWorld = ready && ready->complete && shown.brushes.size()>=boundsPreviewThreshold &&
            selectedKeys.size()>=shown.brushes.size() && noBrushLabels &&
            !e.viewportHiddenGroups() && wireSource.isSharedWith(shown.brushes);
        // A drag can start before the first paint of the new revision. The
        // background stays at the committed position, the live outline moves
        // separately. Partial selections still require the underlying wire.
        // A handle can be pressed before the first paint after publication.
        // The cached marks still describe the committed layer under the outline.
        const bool stretching = completeWorld && e.tool->currentIndex()==Select && e.handlePreview &&
                                e.boundsPreview && e.handleMode==HandleMode::Scale && !e.pasteSolids;
        const bool marks = ready && (cachedWire || ready->complete) && (stationarySelection || creating || stretching) &&
            &shown==&e.scene && !ghost && noBrushLabels &&
            !ready->marks.isNull() && ready->vertices==e.drawVertices && (!alternate || completeWorld) &&
            lesson==LessonTarget{} && ready->keys==selectedKeys && ready->size==size() &&
            ready->ratio==devicePixelRatioF() && ready->scale==scale && ready->center==gridCenter &&
            ready->hidden==e.viewportHiddenGroups() && ready->h==horizontal() && ready->v==vertical();
        // A validated worker image already has the exact selection and bounds.
        const bool plainSelection = !marks && cachedWire && stationarySelection && e.selectionBounds &&
            selectedKeys.size()>=denseOutlineThreshold && (shown.entityLabels.isEmpty() || denseWorld) &&
            !e.viewportHiddenGroups() && lesson==LessonTarget{};
        // A complete selection layer already checked every brush. Reuse
        // that proof when the first wheel tick changes only the projection.
        if (completeWorld && plainSelection && detailTimer.isActive() && ready->keys==selectedKeys) {
            navigationSource = shown.brushes;
            navigationKeys = selectedKeys;
        }
        const bool fullWorld = plainSelection && selectedKeys.size()>=shown.brushes.size() &&
                               allSelected(shown.brushes,selectedKeys);
        const bool refine = fullWorld && shown.brushes.size()>=boundsPreviewThreshold && !detailTimer.isActive() &&
            !e.pendingSelection && !e.preparingSelection && !wireImage.isNull() &&
            qint64(wireImage.width())*wireImage.height()<=4*1024*1024;
        bool preview = cachedWire && !(marks && alternate) &&
                       drawNavigationWire(p,shown,fullWorld && (detailTimer.isActive() || refine));
        if (traceFrames) setProperty("gridFullSelectionPreview",preview);
        if (refine && preview) prepareFullMarks(shown,selectedKeys);
        // The normal wire already covers the map. During navigation only
        // project the selected subset once, then change its transform.
        if (plainSelection && largePartial && detailTimer.isActive()) {
            if (!navigationSource.isSharedWith(shown.brushes) || navigationKeys!=selectedKeys) {
                navigationSelection = projectedWire(shown,0,false,horizontal(),vertical(),0,-1,&selectedKeys);
                for (auto& run : navigationSelection) run.color = selectionColor;
                navigationSource = shown.brushes;
                navigationKeys = selectedKeys;
            }
            QTransform transform;
            transform.translate(width()*.5,height()*.5);
            transform.scale(scale,scale);
            transform.translate(-gridCenter[horizontal()],gridCenter[vertical()]);
            paintWireRuns(p,transform,rect(),navigationSelection,e.drawVertices,true);
            preview = true;
        }
        if (preview)
            selectedBounds = QRectF(screen(e.selectionBounds->low),screen(e.selectionBounds->high)).normalized();
        if (marks) {
            if (!alternate) p.drawImage(QPoint(),ready->marks);
            else if (!ready->alternateMarks.isNull()) p.drawImage(QPoint(),ready->alternateMarks);
            else {
                auto tinted = ready->marks.copy();
                QPainter tint(&tinted);
                tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tint.fillRect(rect(),selectionColor);
                tint.end();
                p.drawImage(QPoint(),tinted);
                prepareAlternateMarks();
            }
            selectedBounds = ready->bounds;
        }
        const auto visible = QRectF(rect()).adjusted(-4, -4, 4, 4);
        const bool painted = preview || marks || (plainSelection &&
                                                  drawSelectionLayers(p,shown,selectedKeys,selectedBounds));
        const auto modelWires = marks && !alternate && ready->selecting && !labels &&
            !detailTimer.isActive() ? ready->modelWires : MovedModelWires{};
        if (ready && (!marks || !completeWorld)) selectionGrid.reset();
        // A shape preview keeps the same brush keys during a vertex drag.
        // Cache just the fixed wire strokes, leaving labels, grid, point
        // entities and the moving solids live.
        QPainter fixed;
        QList<const SceneBrush*> movingBrushes;
        auto* strokes = vertexDrag && !painted && !ghost && lesson==LessonTarget{} &&
            delta.isNull() && selectedKeys==e.solids && !detailTimer.isActive()
            ? &vertexDrag->strokes : nullptr;
        if (strokes && strokes->isNull()) {
            const auto ratio = p.device()->devicePixelRatioF();
            *strokes = QImage(size()*ratio,QImage::Format_ARGB32_Premultiplied);
            if (strokes->isNull()) strokes = nullptr;
            else {
                strokes->setDevicePixelRatio(ratio);
                strokes->fill(Qt::transparent);
                fixed.begin(strokes);
            }
        }
        // Keep the original order of opaque strokes. The UI thread still
        // collects exact label and selection bounds, including point keys.
        const auto* grab = activeGrab();
        const bool stationaryGrab = grab && &shown==&grab->background;
        bool layered = overlay && grab && drawGrabStrokes(p,*grab,selectionColor);
        const bool vertexLayer = e.tool->currentIndex()==Vertex;
        const bool centers = e.tool->currentIndex()==Select;
        const bool groupColors = e.groupColors, vertices = e.drawVertices;
        const bool navigating = detailTimer.isActive();
        const auto* fixedDrag = strokes ? &*vertexDrag : nullptr;
        if (e.tool->currentIndex()!=FacePaint) faceGrid = {};
        const bool paintLayer = e.tool->currentIndex()==FacePaint && !strokes && !cachedWire &&
            &shown==&e.scene && shown.entityLabels.isEmpty() && shown.brushes.size()>=2048;
        bool boundsReady = false;
        const auto transform = p.deviceTransform();
        if (!layered && !painted && (!strokes || fixed.isActive()) && !ghost && delta.isNull() && e.selectionDelta.isNull() &&
            transform.type()<=QTransform::TxScale && transform.m11()==devicePixelRatioF() &&
            transform.m22()==transform.m11() && transform.dx()==std::floor(transform.dx()) &&
            transform.dy()==std::floor(transform.dy()) &&
            (stationaryGrab || paintLayer || selectedKeys.size()>=2048 || (vertexLayer && shown.brushes.size()>=2048 &&
                (!selectedKeys.isEmpty() || selectedBrush>=0))) && !e.cutLine && lesson==LessonTarget{} &&
            !e.viewportHiddenGroups() && (stationaryGrab || paintLayer || vertexLayer || cachedWire || (selectedKeys.size()>=shown.brushes.size() &&
            allSelected(shown.brushes,selectedKeys)))) {
            const auto project = gridProjection();
            const bool large = selectedKeys.size()>=boundsPreviewThreshold;
            const auto ratio = devicePixelRatioF();
            const bool reuse = paintLayer && !faceGrid.strokes.isNull() &&
                faceGrid.strokes.size()==size()*ratio && faceGrid.strokes.devicePixelRatio()==ratio &&
                faceGrid.center==gridCenter && faceGrid.scale==scale && faceGrid.h==horizontal() &&
                faceGrid.v==vertical() && faceGrid.vertices==vertices && faceGrid.large==large &&
                faceGrid.entity==selectedEntity && faceGrid.brush==selectedBrush && faceGrid.keys==selectedKeys &&
                faceGrid.navigating==navigating && faceGrid.groupColors==groupColors &&
                faceGrid.sameGeometry(shown.brushes);
            if (reuse) {
                p.drawImage(QPoint(),faceGrid.strokes);
                faceGrid.source = shown.brushes;
                layered = true;
                if (traceFrames) setProperty("paintGridReuses",property("paintGridReuses").toInt()+1);
            }
            // A nearly complete marquee also contains unselected solids.
            // Paint them in source order. Live drag members are composited
            // after the fixed layer by the same code as the serial path.
            QImage combined;
            if (!reuse) layered = drawOpaqueLayers(strokes ? fixed : p,shown.brushes.size(),[&](QPainter& layer,qsizetype first,qsizetype end) {
                std::optional<QRectF> lastBox;
                // On grab, batch consecutive opaque boxes of one colour. Flush
                // before any other stroke to preserve overlap and layer order.
                std::array<QRectF,128> boxes;
                std::array<QLineF,256> crosses;
                int count = 0;
                QColor ink;
                auto flushBoxes = [&] {
                    if (!count) return;
                    layer.setPen(QPen(ink,1));
                    layer.drawRects(boxes.data(),count);
                    if (centers) layer.drawLines(crosses.data(),2*count);
                    count = 0;
                };
                for (auto i=first;i<end;++i) {
                    const auto& solid = shown.brushes[i];
                    const auto key = qMakePair(solid.entity,solid.index);
                    const bool selected = (solid.entity==selectedEntity && solid.index==selectedBrush) ||
                                          selectedKeys.contains(key);
                    if (cachedWire && !selected) continue;
                    const auto box = QRectF(project(solid.low),project(solid.high)).normalized();
                    if (!visible.intersects(box.adjusted(-1,-1,1,1))) continue;
                    if (fixedDrag && (fixedDrag->affected.contains(key) ||
                        (solid.axisAlignedBox && box.width()<=10 && box.height()<=10 &&
                         fixedDrag->keys.contains(key)))) continue;
                    auto color = selectionColor;
                    if (!selected) {
                        lastBox.reset();
                        color = shown.entityLabels.contains(solid.entity) ? entityColor :
                            groupColors && solid.displayGroups ? QColor::fromHsv((solid.displayGroups*43)%360,150,220)
                                                              : QColor(149,186,202);
                    }
                    const GridStroke stroke{color,selected,centers,large,vertices,
                        navigating && !selected && !vertices && box.width()<=3 && box.height()<=3};
                    // Rows of boxes can project to identical front or side
                    // outlines. Compare exact coordinates, never rounded pixels.
                    if (solid.axisAlignedBox && selected) {
                        if (lastBox && lastBox->x()==box.x() && lastBox->y()==box.y() &&
                            lastBox->width()==box.width() && lastBox->height()==box.height()) continue;
                        lastBox = box;
                    }
                    if (stationaryGrab && !selected && !vertices && solid.axisAlignedBox) {
                        if (count==int(boxes.size()) || ink!=color) flushBoxes();
                        ink = color;
                        boxes[count] = box;
                        if (centers) {
                            const auto center = project((solid.low+solid.high)*.5f);
                            crosses[2*count] = {center-QPointF(3,3),center+QPointF(3,3)};
                            crosses[2*count+1] = {center-QPointF(-3,3),center+QPointF(-3,3)};
                        }
                        ++count;
                        continue;
                    }
                    flushBoxes();
                    paintGridSolid(layer,solid,box,stroke,project);
                }
                flushBoxes();
            },paintLayer ? &combined : nullptr);
            if (paintLayer && !reuse && layered)
                faceGrid = {std::move(combined),shown.brushes,gridCenter,scale,horizontal(),vertical(),vertices,large,
                            selectedKeys,selectedEntity,selectedBrush,navigating,groupColors};
            // The layer already contains the strokes. With no entity labels,
            // only the same selection bounds would require a second traversal.
            if (paintLayer && layered && e.regionPoints.isEmpty() && selectedKeys==e.solids &&
                (selectedKeys.size()<=1 || e.selectionBounds)) {
                if (selectedKeys.size()>1)
                    selectedBounds |= QRectF(screen(e.selectionBounds->low),screen(e.selectionBounds->high)).normalized();
                boundsReady = true;
            }
        }
#ifdef GAMS_QA_TRACE
        if (qa) {
            qa->layered = layered;
            qa->fixedStrokes = strokes!=nullptr;
        }
#endif
        // The fixed grab layer has no selection or lesson targets. Only
        // labelled entities need projecting again for the text pass.
        const bool labelsOnly = stationaryGrab && layered && !strokes;
        if (labelsOnly && (!labels || shown.entityLabels.isEmpty())) boundsReady = true;
        if (!painted && !boundsReady) for (const auto& solid : shown.brushes) {
            if (labelsOnly && !shown.entityLabels.contains(solid.entity)) continue;
            if (solid.displayGroups & e.viewportHiddenGroups())
                continue;
            const bool markedBrush = solid.entity == lesson.surface[0] && solid.index == lesson.surface[1];
            const bool selected = (solid.entity == selectedEntity && solid.index == selectedBrush) ||
                                  (!ghost && selectedKeys.contains({solid.entity, solid.index}));
            if (cachedWire && !selected && solid.entity != lesson.entity && !markedBrush &&
                (!labels || !shown.entityLabels.contains(solid.entity))) continue;
            if (selected && selectedKeys.size() > 1 && !e.cutLine) {
                const auto offset = delta + e.selectionDelta;
                selectedBounds |= QRectF(screen(solid.low + offset), screen(solid.high + offset)).normalized();
            }
            const auto offset = selected ? delta : QVector3D{};
            const auto bounds = QRectF(screen(solid.low + offset), screen(solid.high + offset)).normalized();
            if (!visible.intersects(bounds.adjusted(-1, -1, 1, 1))) continue;
            if (lesson.entity >= 0 && solid.entity == lesson.entity) lessonBounds |= bounds;
            if (markedBrush) {
                const auto face = lesson.surface[2];
                if (face < 0) lessonBounds = bounds;
                else if (face < solid.faces.size())
                    for (const auto& vertex : solid.faces.at(face).vertices) lessonFace.append(screen(vertex + offset));
            }
            QColor outline(149, 186, 202);
            if (shown.entityLabels.contains(solid.entity)) {
                outline = entityColor;
                if (labels) {
                    if (bounds.intersects(rect())) labelBounds[solid.entity] |= bounds;
                }
            } else if (e.groupColors && solid.displayGroups)
                outline = QColor::fromHsv((solid.displayGroups * 43) % 360, 150, 220);
            if ((layered && !strokes) || (cachedWire && !selected)) continue;
            if (strokes) {
                const auto key = qMakePair(solid.entity,solid.index);
                const bool active = vertexDrag->affected.contains(key);
                // Opaque corner and midpoint handles cover the outline of
                // a tiny stationary or rigidly translated box. Keep the wire
                // for deformations and neighbours without vertex handles.
                if ((!active || vertexDrag->rigid) && solid.axisAlignedBox &&
                    bounds.width()<=10 && bounds.height()<=10 && vertexDrag->keys.contains(key)) continue;
                if (active) {
                    movingBrushes.append(&solid);
                    continue;
                }
                if (layered || !fixed.isActive()) continue;
            }
            const auto color = selected ? selectionColor : outline;
            const bool tinyOutline = detailTimer.isActive() && !selected && !e.drawVertices &&
                                     bounds.width() <= 3 && bounds.height() <= 3;
            paintGridSolid(strokes ? fixed : p,solid,bounds,{color,selected,e.tool->currentIndex()==Select,
                           selectedKeys.size()>=boundsPreviewThreshold,e.drawVertices,tinyOutline},
                           [&](QVector3D v) { return screen(v+offset); });
        }
        if (strokes) {
            if (fixed.isActive()) fixed.end();
            p.drawImage(QPoint(),*strokes);
            for (const auto* solid : movingBrushes) {
                const auto bounds = QRectF(screen(solid->low),screen(solid->high)).normalized();
                paintGridSolid(p,*solid,bounds,{selectionColor,true,false,
                               selectedKeys.size()>=boundsPreviewThreshold,e.drawVertices,false},
                               [&](QVector3D v) { return screen(v); });
            }
        }
        const auto brushMs = gridClock.elapsed();
#ifdef GAMS_QA_TRACE
        const auto geoEnd = qa ? qa->now() : 0;
        if (qa) {
            qa->geometryMs += (geoEnd-geoStart)/1000.;
            qa->stage("grid_points");
        }
        const auto measuredPoints = qScopeGuard([&] {
            if (qa) {
                qa->pointsMs += (qa->now()-geoEnd)/1000.;
                qa->stage("grid_overlay");
            }
        });
#endif
        if (modelViewSize!=size() || modelViewCenter!=gridCenter) {
            visibleModelImages.clear();
            modelViewCenter = gridCenter;
            modelViewSize = size();
        }
        // Moving a mixed selection replaces every selected model pose.
        // Avoid filling a second set of screen images for a one-off frame.
        modelImageBudget = selectedKeys.isEmpty() ? visibleModelImages.maxCost() : 0;
        // Several floors can project onto exactly the same grid marker.
        // Keep the last opaque square in document order, but still lay out
        // every caption. Models, facing arrows and ruler overlays are distinct.
        std::vector<bool> covered;
        if (shown.points.size()>=1024 && !e.regionPoints.isEmpty() &&
            !(e.ruler && e.ruler->isChecked()) && !p.testRenderHint(QPainter::Antialiasing) &&
            p.opacity()==1 && p.compositionMode()==QPainter::CompositionMode_SourceOver) {
            covered.resize(shown.points.size());
            QSet<QPair<float,float>> occupied;
            occupied.reserve(shown.points.size());
            for (auto i=shown.points.size();i-->0;) {
                const auto& point = shown.points[i];
                if (!shown.entityLabels.contains(point.entity) || point.isTeleportDestination() ||
                    (e.gridModels && e.models.get(point.entity))) continue;
                const auto count = occupied.size();
                occupied.insert({point.position[horizontal()],point.position[vertical()]});
                covered[i] = count==occupied.size();
            }
        }
        for (const auto& entity : shown.points) {
            if (!shown.entityLabels.contains(entity.entity)) continue;
            auto xy = screen(entity.position);
            const QRectF marker(xy - QPointF(4, 4), QSizeF(8, 8));
            QRectF bounds = marker;
            if (entity.entity == lesson.entity) {
                lessonPoint = xy;
                bounds.adjust(-12, -12, 12, 12); // Leave space between the identifier ring and the class label.
            }
            if (e.ruler && e.ruler->isChecked()) {
                const auto box = e.ruler->pointBoxes().value(entity.entity);
                const auto frame = QRectF(screen(box.low),screen(box.high)).normalized();
                p.setPen(QPen(QColor("#58e5ff"), 1, Qt::DashLine));
                p.drawRect(frame);
                bounds |= frame;
            }
            if (!covered.empty() && covered[&entity-shown.points.constData()]) {
                if (labels && bounds.intersects(rect())) labelBounds.insert(entity.entity,bounds);
                continue;
            }
            const bool teleport = entity.isTeleportDestination();
            p.setPen(entity.entity == e.entity || selectedKeys.contains({entity.entity, -1}) ? selectionColor :
                     teleport ? QColor(teleportMarkerColors[2]) : entityColor);
            if (teleport) {
                p.fillRect(marker, QColor(teleportMarkerColors[1]));
            } else if (auto* model = e.gridModels ? displayModels().get(entity.entity) : nullptr) {
                const auto prepared = modelWires.constFind(entity.entity);
                if (prepared!=modelWires.cend() && !prepared->image.isNull() &&
                    selectedKeys.contains({entity.entity,-1}) && prepared->matches(*model)) {
                    p.drawImage(prepared->origin,prepared->image);
                    if (traceFrames) setProperty("preparedModelImages",property("preparedModelImages").toInt()+1);
                } else bounds |= drawGridModel(p, *model);
            } else {
                p.fillRect(marker, QColor(pointMarkerDark));
                const QSizeF cell = marker.size() * .5;
                p.fillRect(QRectF(marker.topLeft(), cell), QColor(pointMarkerLight));
                p.fillRect(QRectF(marker.center(), cell), QColor(pointMarkerLight));
            }
            p.drawRect(marker);
            if (teleport) {
                const bool priority = entity.entity==e.entity || e.entityLinks.destinations.contains(entity.entity) ||
                                      e.entityLinks.origins.contains(entity.entity);
                drawGridDirection(p, xy, entity.forward, gridEntityOpacity(priority,bounds));
            }
            if (labels && bounds.intersects(rect())) labelBounds.insert(entity.entity, bounds);
        }
        const auto pointMs = gridClock.elapsed();
        p.setPen(entityColor);
        const auto metrics = p.fontMetrics();
        if (gridLabelWidth != width() || gridLabelFont != p.font() || gridLabelDpi != logicalDpiY()) {
            gridLabels.clear();
            gridLabelWidth = width();
            gridLabelFont = p.font();
            gridLabelDpi = logicalDpiY();
        }
        const auto previousLabels = gridLabels.size();
        QRegion occupiedLabels;
        const auto drawLabel = [&](int id, const QRectF& bounds) {
            const bool destination = e.entityLinks.destinations.contains(id);
            const bool origin = e.entityLinks.origins.contains(id);
            const double opacity = gridEntityOpacity(id==e.entity || destination || origin,bounds);
            if (opacity<=0.) return;
            const auto name = shown.entityLabels.value(id);
            auto cached = gridLabels.find(name);
            if (cached == gridLabels.end()) {
                const auto label = metrics.elidedText(name, Qt::ElideRight, width() - 8);
                QStaticText text(label);
                text.setTextFormat(Qt::PlainText);
                cached = gridLabels.insert(name, {text, metrics.horizontalAdvance(label)});
            }
            const auto labelWidth = cached->width;
            const int x = qBound(4, qRound(bounds.center().x() - labelWidth * .5), qMax(4, width() - labelWidth - 4));
            const int line = metrics.height() + 2;
            const int above = qFloor(bounds.top()) - line - 2;
            const int below = qCeil(bounds.bottom()) + 4;
            for (int y : {above, below, above - line, below + line}) {
                const QRect box(x, y, labelWidth, line);
                if (!rect().contains(box) || occupiedLabels.intersects(box)) continue;
                occupiedLabels += box;
                QColor ink = destination || origin ? QColor::fromRgb(TargetLine::colorFor(e.entityLinks.relation(id))) : entityColor;
                ink.setAlphaF(float(opacity));
                p.setPen(ink);
                p.drawStaticText(box.topLeft(), cached->text);
                return;
            }
        };
        // Give the selection and its neighbours first choice of free caption space.
        if (auto selected = labelBounds.find(e.entity);selected!=labelBounds.end()) {
            drawLabel(selected.key(),selected.value());
            labelBounds.erase(selected);
        }
        if (!e.entityLinks.visible.isEmpty() && e.entityLinks.visible.first().kind!=TargetLine::Overview)
            for (auto it=labelBounds.begin();it!=labelBounds.end();) {
                if (e.entityLinks.destinations.contains(it.key()) || e.entityLinks.origins.contains(it.key())) {
                    drawLabel(it.key(),it.value());
                    it = labelBounds.erase(it);
                } else ++it;
            }
        for (auto it = labelBounds.cbegin(); it != labelBounds.cend(); ++it)
            drawLabel(it.key(), it.value());
        p.setPen(entityColor);
        if (traceFrames && gridLabels.size()>previousLabels)
            setProperty("gridLabelLayouts",property("gridLabelLayouts").toInt()+int(gridLabels.size()-previousLabels));
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE") && !shown.points.isEmpty())
            qInfo("grid kind=%d brush_ms=%lld points_ms=%lld labels_ms=%lld labels=%lld",int(kind),brushMs,
                  pointMs-brushMs,gridClock.elapsed()-pointMs,qint64(labelBounds.size()));
        if (lesson != LessonTarget{}) {
            auto area = rect();
            if (lessonPoint && modePicker.isVisible() &&
                (!QRectF(area).contains(*lessonPoint) || QRectF(modePicker.geometry()).contains(*lessonPoint)))
                area.setTop(modePicker.geometry().bottom() + 3);
            if (lesson.dragRoom) {
                if (modePicker.isVisible()) area.setTop(modePicker.geometry().bottom() + 3);
                const auto c = world(rect().center(), false);
                lessonBounds = QRectF(screen(c + QVector3D(-128,128,0)), screen(c + QVector3D(128,-128,0)));
            }
            if (lesson.placement) lessonPoint = screen(QVector3D(*lesson.placement));
            drawLessonTarget(p, area, lesson, lessonBounds, lessonPoint, lessonFace);
        }
    }
    void paintEvent(QPaintEvent* paintEventData) override {
        // Windows can deliver another expose before the first walk timer.
        // Use that paint for input already due, without posting a second paint.
        if (walkCadence.resumePending && !walkPaused && !activity.suspended() &&
            timer.isActive() && walkPacesRendering() && walkGpu && walkGpu->presented() &&
            walkCadence.resumeOnPaint(elapsed.elapsed()-simulatedMs, walkStepMs,
                                      !keys.isEmpty() || !taps.isEmpty(), sceneFrameDirty) &&
            allowPresentation())
            tick(true);
        pickPaintPending = false;
        QElapsedTimer paintClock;
        static const bool traceLoad = qEnvironmentVariableIsSet("GAMS_LOAD_TRACE");
        if (traceLoad || traceInteraction) paintClock.start();
        const auto measurePaint = qScopeGuard([&] {
            if (traceInteraction && kind == Perspective && walkGpu) {
                const auto stats = walkGpu->stats();
                qInfo("r12frame %.9f %d %d %d %d %lld %lld %lld %.3f %.3f %.3f %.3f %.3f %d %d %lld",
                      interactionTime(), ++interactionFrame, e.entity, e.brush, int(walkGpu->presented()),
                      stats.readbackBytes, stats.geometryBytes, stats.textureBytes, paintClock.nsecsElapsed()/1.e6,
                      stats.recordMs, stats.finishMs, stats.gpuMs, stats.visibilityMs, stats.rebuilds, stats.pipelines, stats.modelBytes);
            }
            if (traceLoad && paintClock.elapsed() >= 2)
                qInfo("pane kind=%d paint_us=%lld size=%dx%d",int(kind),paintClock.nsecsElapsed()/1000,width(),height());
        });
        navigationPending = false;
        const bool wasPresented = walkGpu && walkGpu->presented();
        QPainter p(this);
        paintContents(p, walking && !sceneFrameDirty && walkFpsReadout.geometry().contains(paintEventData->rect()));
        // A resize or backend failure can uncover the backing store while
        // handling a partial update. Repaint all of it on the next turn.
        if (wasPresented && (!walkGpu || !walkGpu->presented())) update();
    }
    void paintContents(QPainter& p, bool fpsOnly) {
#ifdef GAMS_QA_TRACE
        QaPaint trace(this,kind!=Perspective);
        if (trace.session) {
            static constexpr const char* tools[] = {"select","box","entity","clip","vertex","face",
                                                     "sample","decal","path","magnify","camera"};
            static constexpr const char* styles[] = {"shaded","textured","flat","wire","lightmap_grid",
                                                      "smoothing_groups","legacy_lighting","ray_lighting"};
            const auto index = e.tool->currentIndex();
            trace.tool = index>=0 && index<int(std::size(tools)) ? tools[index] : "unknown";
            trace.style = kind==Perspective ? styles[int(renderStyle())] : "grid";
            trace.walking = walking;
            trace.animated = e.animateModels;
            trace.links = !walking && e.drawLinks;
            trace.selected = int(e.solids.size());
            trace.vertices = int(e.selectedVertices.size());
            trace.eye = camera.eye;
            trace.yaw = camera.yaw;
            trace.pitch = camera.pitch;
            trace.fpsLimit = e.maxFps;
            trace.brushes = int(e.scene.brushes.size());
            trace.points = int(e.scene.points.size());
            if (trace.grid) trace.state = "grid";
        }
#endif
        syncScrollbars();
        {
#ifdef GAMS_QA_TRACE
            QaSpan prep(&QaPaint::selectionMs,"selection_prepare");
#endif
            prepareVertexDrag(p);
        }
        const auto* editing = static_cast<SelectionWatcher*>(e.pendingSelection.data());
        if (editing && editing->deletingAll && !editing->isCanceled()) {
            if (kind==Perspective) p.fillRect(rect(),QColor("#1c2127"));
            else drawGridPaper(p);
            return;
        }
        const bool showRock = !walking && kind == Perspective && e.rockPreview && renderStyle() != RenderStyle::Wireframe;
        const auto* grab = activeGrab();
        const auto& shown = walking ? simulation->scene() : grab ? grab->scene :
            showRock ? *e.rockPreview : e.shapePreview ? *e.shapePreview : e.scene;
        const auto* ghost = e.pasteStamp && e.pendingShape ? &e.pendingShape->pieces().first() : nullptr;
        const bool bulkPaste = e.pasteSolids && e.pasteSolids->previewKeys().size() >= boundsPreviewThreshold;
        auto selectedKeys = bulkPaste ? BrushKeys{} : e.pasteSolids ? e.pasteSolids->previewKeys() :
            e.pendingShape && e.pendingShape->selectionPreview() ? e.pendingShape->resultSelection() : e.solids;
        if (!walking && !e.placing() && !e.pendingShape && !e.regionPoints.isEmpty())
            selectedKeys = e.regionRenderKeys;
        const bool refining=showDestination(shown,selectedKeys);
        DoorPreviews::Frame doors;
        if (!walking && &shown==&e.scene && e.doorPreviews && !ghost && !e.pasteSolids &&
            !e.handlePreview && e.selectionDelta.isNull() && !refining && !e.problemSolo) {
            const auto* pose = kind!=Perspective ? nullptr : holdingSelection() ? &*heldCamera : &camera;
            doors = e.doorPreviews->project({size(),pose,horizontal(),vertical(),gridCenter,scale,true},
                                            e.solids,e.viewportHiddenGroups());
        }
        const auto delta = e.pasteSolids && !bulkPaste ? e.pasteOffset.value_or(QVector3D{}) : QVector3D{};
        const int selectedEntity = e.pasteSolids || (e.pendingShape && e.pendingShape->selectionPreview()) ? -1 : ghost ? ghost->entity : e.entity,
                  selectedBrush = e.pasteSolids ? -1 : ghost ? ghost->index : e.brush;
        // A point drag draws a destination box above the original model.
        // The grid and 3D scene stay at their committed positions until release.
        const bool pointOverlay = &shown==&e.scene && !walking && !ghost && !e.pasteSolids &&
            (e.pastePointStamp || (e.dragSelection && e.solids.isEmpty() && e.entity>=0 &&
                                    !e.selectionDelta.isNull()));
        if (kind == Perspective) {
            const QSize renderSize = frameSize();
            // The step clock already paces F5. A second elapsed-time gate
            // would reject the tick after a slightly late Vulkan frame.
            const int minInterval = e.maxFps && !walkPacesRendering() ? (1000 + e.maxFps - 1) / e.maxFps : 0;
            const bool displayed = walkGpu && walkGpu->presented() && allowPresentation() && lastPixels == renderSize;
            // Bounds are painted on top of the image. They never enter the
            // scene pass. A camera, texture, selection or animation update
            // requests a normal frame and invalidates reuse.
            // Closing a progress dialog can expose the same viewport twice.
            const bool largeSelection = pointOverlay || e.pointLinkButton->isChecked() ||
                (bulkPaste && e.pasteOffset) || selectedKeys.size()>=boundsPreviewThreshold ||
                (e.dragSelection && !e.solids.isEmpty() &&
                 (e.handlePreview || !e.selectionDelta.isNull() || (editing && editing->hasStretch())));
            // A changed FPS label can expose the backing store. With native
            // presentation the final HUD still needs compositing, but that
            // update must not count itself or schedule another scene frame.
            const bool reuseWalk = (walkPacesRendering() || (fpsOnly && !displayed)) && !sceneFrameDirty &&
                (displayed || (!lastFrame.isNull() && lastPixels==renderSize*(e.supersample ? 2 : 1)));
            const bool reuse = reuseWalk || (refining && !lastFrame.isNull()) || (!walking && !lastFrame.isNull() && (holdingSelection() ||
                (lastPixels==renderSize*(e.supersample ? 2 : 1) &&
                 (e.preparingSelection || selectionFrame.isActive() || (largeSelection && !sceneFrameDirty)))));
            if (!reuse && ((lastFrame.isNull() && !displayed) || !minInterval || frameClock.elapsed() >= minInterval)) {
                sceneFrameDirty = false;
                repaintTimer.stop();
                camera.spriteSeconds = e.models.animatedSprites ? animationClock.elapsed()/1000.0 : 0;
                camera.modelSeconds = e.animateModels ? animationClock.elapsed()/1000.0 : 0;
                camera.animationFrame = e.textureAnimation ? int((animationClock.elapsed() / 100) % 2520) : -1;
                // Only a fixed, unlit walk can use the world-space buffer. Moving
                // doors, light styles and emissive surfaces keep their live pass.
                const bool fixedWalk = walking && simulation->canCacheWorld();
                // WalkEntities shares a nonempty list only for a plain world.
                // With no tool faces, the unfiltered editor mesh is also the F5 mesh.
                const bool plainWalk = fixedWalk && !shown.brushes.isEmpty() &&
                    shown.brushes.isSharedWith(e.scene.brushes);
                const int hiddenGroups = walking ? (plainWalk ? 0 : walkHiddenGroups) : e.viewportHiddenGroups();
                auto viewCamera = sceneCamera(plainWalk);
                if (walking) {
                    viewCamera.eye+=walkViewOffset;
                    viewCamera.yaw-=float(lookTail.x());
                    viewCamera.pitch=std::clamp(viewCamera.pitch-float(lookTail.y()),-85.f,85.f);
#ifdef GAMS_QA_TRACE
                    trace.eye=viewCamera.eye;
                    trace.yaw=viewCamera.yaw;
                    trace.pitch=viewCamera.pitch;
#endif
                }
                auto* profiler = ViewProfiler::on(this);
                viewCamera.profile = traceInteraction || traceFrames || (profiler && profiler->active());
#ifdef GAMS_QA_TRACE
                viewCamera.profile |= trace.perspective;
#endif
                if (!walking && e.drawLinks) viewCamera.targetLinks = e.entityLinks.visible;
                const auto* captionDraft = !walking && e.showEntityNames && &shown==&e.scene ? e.studio.activeDraft() : nullptr;
                captions.prepare(captionDraft,shown,viewCamera,size(),fontMetrics(),selectedEntity,hiddenGroups,
                                 pickIndex,e.entityLinks,selectedKeys,captionDraft ? captionObstacles() : QRegion{});
                // Keep streaming the committed geometry while the same
                // vertex view is active. Navigation invalidates vertexDrag
                // and restores the normal static world cache.
                const bool vertexDrop = vertexDrag && vertexDrag->committed && e.handles.isEmpty() &&
                    vertexDrag->rigid && vertexDrag->affected.size()>=512;
                const bool cacheWorld = e.staticBrushCacheEnabled && (!walking || fixedWalk) &&
                                        !e.shapePreview && !showRock && !vertexDrop;
                const bool movingGroup = grab && grab->subset.size()>1;
                viewCamera.cacheStaticBrushes = cacheWorld && !movingGroup;
                viewCamera.patchOnly = cacheWorld && movingGroup && viewCamera.largeCache &&
                    (renderStyle()==RenderStyle::Textured || renderStyle()==RenderStyle::Shaded ||
                     renderStyle()==RenderStyle::Flat);
                if (!walking && !e.surfacePreview.empty()) viewCamera.surfacePreview = &e.surfacePreview;
                if (walking && !e.liveTextureLights && !fixedWalk) viewCamera.lighting = &simulation->lighting();
                else if (renderStyle() == RenderStyle::LegacyLighting || renderStyle() == RenderStyle::RayLighting)
                    viewCamera.lighting = lightsForView(shown, renderStyle());
                else if (renderStyle() == RenderStyle::SmoothingGroups)
                    viewCamera.smoothingGroups = &smoothingGroups;
                const bool waitingForLight = !walking && !viewCamera.lighting &&
                    (lightJob || (previewLights && previewLights->bakeBudget>0)) &&
                    (renderStyle()==RenderStyle::LegacyLighting || renderStyle()==RenderStyle::RayLighting);
                viewCamera.gridStep = e.grid3d && !walking ? gridSize() : 0;
                viewCamera.uvGrid = e.uvGrid && !walking;
                viewCamera.dynamicSky = e.dynamicSky;
                viewCamera.sky = &e.sky;
                viewCamera.skySeconds = e.dynamicSky ? animationClock.elapsed()/1000.0 : 0;

                // The red selection overlay would mask the texture light the user is tuning.
                bool selectionVisible = !e.liveTextureLights.has_value();
                if (!e.dragSelection) {
                    for (auto* widget : e.workspace->allViews()) {
                        auto* pane = static_cast<MapViewport*>(widget);
                        if (pane->dragging == Qt::LeftButton && !pane->panning && !pane->marquee &&
                            pane->press != pane->last) { selectionVisible = false; break; }
                    }
                }
                const auto pixels = e.supersample ? renderSize * 2 : renderSize;
                // The frame budget includes drawing time.
#ifdef GAMS_QA_TRACE
                trace.stage("render");
                if (trace.perspective) trace.renderStart = trace.now();
#endif
                frameClock.start();
                const auto* faces = !walking && e.tool->currentIndex() == FacePaint ? &e.textureFaces : nullptr;
                // A transient wire preview is not a device failure. Keep Vulkan
                // and its resident geometry available for the next normal frame.
                const bool tryGpu = e.viewRenderer != ViewRenderer::Software &&
                    (renderStyle()!=RenderStyle::Wireframe || supportsGpuWire(shown,viewCamera,delta,faces));
                QImage frame;
                QImage pointIds;
                bool presented = false;
                bool partial = false;
                if (!tryGpu && walkGpu) stopPresentation();
                if (selectionRenderer) {
                    // A marquee changes the highlight, not the resident mesh.
                    // Draw with the current keys on the same device so clearing
                    // the old selection does not reupload the entire world.
                    if (tryGpu && selectionVisible && !ghost && !faces && !e.placing() &&
                        &shown==&e.scene && selectedBrush<0 && delta.isNull() && e.selectionDelta.isNull() &&
                        selectionRenderer->source.isSharedWith(shown.brushes)) {
                        if (auto next = worldFrame(); next && !next->software) {
                            next->renderer = selectionRenderer;
                            next->draw(shown,selectedKeys);
                            frame = std::move(next->image);
                        }
                    }
                    if (frame.isNull()) retireSelectionRenderer();
                }
                while (frame.isNull() && tryGpu && !candidates.isEmpty()) {
                    if (!walkGpu) walkGpu = std::make_unique<WalkGpu>(candidates.first());
                    if (!walking && walkGpu->isVulkan() && &shown==&e.scene) {
                        prepareSceneIndices();
                        prepareWalkLabels();
                    }
                    auto renderCamera = viewCamera;
                    const char* blocked = walkGpu->isVulkan() ? presentationBlocker() : "other-backend";
                    if (!blocked && pixels != size()*devicePixelRatioF()) blocked = "size";
                    const auto* preview=openingScene(renderCamera,pixels,hiddenGroups,
                        !blocked && !walking && &shown==&e.scene && !faces && !ghost && !grab &&
                        selectedKeys.isEmpty() && selectedBrush<0 && delta.isNull() && !waitingForLight);
                    QImage guides;
                    if (!blocked && (preview || walking || grabMove || !doors.empty() || (e.moveAxes && !e.solids.isEmpty()) ||
                                     e.specialPreview || !e.previewEdges.isEmpty() || !captions.empty())) {
                        guides = presentationGuides(pixels,doors,preview!=nullptr);
                        if (guides.isNull()) blocked = "guides-allocation";
                    }
                    const auto guideUs = traceFrames ? frameClock.nsecsElapsed()/1000 : 0;
                    const bool allow = !blocked;
                    if (allow) {
                        auto clip = visibleRegion();
                        if (modePicker.isVisible()) clip -= modePicker.geometry();
                        if (clip.isEmpty()) blocked = "occluded";
                        walkGpu->configurePresentation(clip.isEmpty() ? nullptr : window()->windowHandle(),
                            QRect(mapTo(window(),QPoint()),size()), clip, guides);
                    } else walkGpu->configurePresentation(nullptr);
                    if (traceFrames && walking && !walkFrameCount)
                        qInfo("walk setup guides_us=%lld configure_us=%lld",guideUs,frameClock.nsecsElapsed()/1000-guideUs);
                    // A full ID plane also forces overlapping sprites back through
                    // the CPU compositor. Sample ordinary Vulkan selections on demand.
                    // Legacy lighting changes the color, not point visibility.
                    // Use the direct-present path's pixel query on click instead
                    // of waiting for a second full-frame transfer on every turn.
                    const bool localIds = walkGpu->isVulkan() && renderCamera.largeCache &&
                        renderCamera.spatialCulling && e.tool->currentIndex() == Select &&
                        !walking && !renderCamera.surfacePreview && &shown == &e.scene &&
                        (((renderStyle() == RenderStyle::LegacyLighting || renderStyle() == RenderStyle::RayLighting) &&
                          !e.liveTextureLights) ||
                         (!renderCamera.lighting && (renderStyle() == RenderStyle::Textured ||
                          renderStyle() == RenderStyle::Shaded || renderStyle() == RenderStyle::Flat)));
                    walkGpu->setDisplayBlending(localIds && !directPresent && !walking);
                    if (!allow && !localIds && renderStyle() != RenderStyle::Wireframe && walkGpu->isVulkan() && !walking && !shown.points.isEmpty() &&
                        dragging != Qt::RightButton && !detailTimer.isActive() &&
                        (!e.editNavigationClock.isValid() || e.editNavigationClock.elapsed() >= detailTimer.interval())) {
                        if (pickFrame) pointIds = std::move(pickFrame->pointIds);
                        renderCamera.pointIds = &pointIds;
                    }
                    if (showRock && walkGpu->isVulkan() && e.staticBrushCacheEnabled && !renderCamera.lighting &&
                        !renderCamera.surfacePreview && !faces && !ghost && delta.isNull() &&
                        (renderStyle()==RenderStyle::Textured || renderStyle()==RenderStyle::Flat ||
                         renderStyle()==RenderStyle::Shaded)) {
                        const auto& rock = shown.brushes.constLast();
                        const auto name = rock.faces.isEmpty() ? QString{} : rock.faces.constFirst().texture.toUpper();
                        if (!name.isEmpty() && name!="SKY" && !textureDisplayGroup(name) &&
                            !(renderCamera.transparentToolTextures && isTransparentToolTexture(name))) {
                            renderCamera.previewBrush = &rock;
                            renderCamera.cacheStaticBrushes = true;
                        }
                    }
                    if (!walking && !faces && !ghost && !renderCamera.surfacePreview &&
                        (renderStyle()==RenderStyle::Shaded || renderStyle()==RenderStyle::Textured))
                        walkGpu->limitModelUploads(32 << 20);
                    // Keep the resident Vulkan world after a point-only edit. Points,
                    // labels and picking still use the current scene.
                    const auto& input = renderCamera.previewBrush ? e.scene : shown;
                    std::optional<BrushScene> pointView;
                    if (&input==&e.scene && !e.pointRenderBrushes.isEmpty()) {
                        pointView = input;
                        pointView->brushes = e.pointRenderBrushes;
                    }
                    partial = preview && !blocked;
                    if (partial) renderCamera.cacheStaticBrushes=false;
                    frame = renderMapGpu(*walkGpu, partial ? *preview : pointView ? *pointView : input, renderCamera, pixels, e.materials->renderImages(),
                                             selectedEntity, selectedBrush, ghost ? BrushKeys{} : selectedKeys,
                                             delta, waitingForLight ? RenderStyle::Shaded : renderStyle(), selectionVisible, hiddenGroups,
                                             faces, !e.hideFaceMask);
                    presented = walkGpu->presented();
                    tracePresentation(presented ? "direct" : blocked ? blocked :
                                      frame.isNull() ? "device" : "composite");
                    if (presented || !frame.isNull()) {
                        if (walkGpu->modelUploadsPending() && !repaintTimer.isActive()) repaintTimer.start(1);
                        const auto rendered = presented ? pixels : frame.size();
                        if (lastGpuSize != rendered) {
                            lastGpuSize = rendered;
                            setProperty("gpuFrameSize",lastGpuSize);
                        }
                        break;
                    }
                    pointIds = {};
                    walkGpu.reset();
                    candidates.removeFirst();
                }
                if (presented) pacing.rendered(frameClock.nsecsElapsed()/1.e6);
                else pacing.reset();
                if (directPresent && property("vulkanPresented").toBool() != presented)
                    setProperty("vulkanPresented", presented);
                if (partial || property("openingPreview").toBool())
                    setProperty("openingPreview",partial && (presented || !frame.isNull()));
                if (walkGpu && walkGpu->isVulkan() && (directPresent || e.nativePixels))
                    setProperty("presentationReadBytes", qlonglong(walkGpu->lastReadbackBytes()));
                QString renderer = (presented || !frame.isNull()) ? walkGpu->device() :
                    tryGpu ? uiText("显卡加速不可用，使用软件绘制") : uiText("软件绘制");
                if (waitingForLight) renderer += uiText(" · 正在准备光照");
                if (renderStyle() == RenderStyle::Wireframe && (presented || !frame.isNull()))
                    renderer += QStringLiteral(" · ") + uiText("3D 线框");
                if (renderStyle() == RenderStyle::RayLighting && viewCamera.lighting &&
                    viewCamera.lighting->hardwareShadows())
                    renderer += uiText(" · Vulkan 硬件光追");
                // The console shows one mode at a time, even when both use the same device.
                if (reportedWalking != bool(walking) || renderer != reportedRenderer) {
                    reportedWalking = bool(walking);
                    reportedRenderer = renderer;
                    if (e.reportWalkRenderer)
                        e.reportWalkRenderer((walking ? uiText("F5 绘制方式 · ") : uiText("3D 绘制方式 · ")) + renderer);
                }
#ifdef GAMS_QA_TRACE
                if (trace.perspective && trace.session && tryGpu && !presented && frame.isNull()) trace.session->error("vulkan_fallback");
#endif
                if (!presented && frame.isNull()) frame = renderMap(shown, viewCamera, pixels, e.materials->renderImages(),
                                      selectedEntity, selectedBrush, hiddenGroups,
                                      ghost ? BrushKeys{} : selectedKeys, delta, renderStyle(), selectionVisible,
                                      faces, !e.hideFaceMask);
                if (!waitingForLight && renderStyle() == RenderStyle::RayLighting && rayPreviewFailed()) {
                    // Finish painting before changing picker state and invalidating preview caches.
                    QTimer::singleShot(0, this, [this] {
                        if (!e.workspace->rayAvailable() || !rayPreviewFailed()) return;
                        e.setRayAvailable(false);
                        if (e.reportWalkRenderer)
                            e.reportWalkRenderer(uiText("硬件光追不可用，已切换到传统光照预览。"));
                    });
                }
#ifdef GAMS_QA_TRACE
                trace.stage("overlay");
                if (trace.perspective && trace.session && !presented && frame.isNull()) {
                    trace.state = "failed";
                    trace.session->error("map_frame_empty");
                }
#endif
                if (viewCamera.profile && (presented || !frame.isNull())) {
                    const bool vulkanFrame = tryGpu && walkGpu && walkGpu->isVulkan();
                    auto sample = vulkanFrame ? walkGpu->stats() : ViewFrameStats{};
                    if (!vulkanFrame) {
                        sample.device = renderer;
                        sample.size = frame.size();
                        sample.recordMs = sample.finishMs = -1;
                    }
                    if ((sample.geometryBytes || sample.textureUploads) && qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                        qInfo("upload frame_us=%lld record_us=%.0f finish_us=%.0f geometry=%lld textures=%lld",
                              frameClock.nsecsElapsed()/1000, sample.recordMs*1000, sample.finishMs*1000,
                              sample.geometryBytes, sample.textureBytes);
                    if (traceFrames) {
                        setProperty("geometryUploadBytes",qlonglong(sample.geometryBytes));
                        setProperty("textureUploadBytes",qlonglong(sample.textureBytes));
                        setProperty("actorUploadBytes",qlonglong(sample.modelBytes));
                        setProperty("residentTextureBytes",qlonglong(sample.textureCache));
                        setProperty("vulkanHeapBytes",qlonglong(sample.heapUsage));
                        setProperty("residentTextureCount",sample.textures);
                    }
                    sample.renderMs = frameClock.nsecsElapsed()/1.e6;
                    sample.pickMs = lastPickMs;
                    sample.distance = int(viewCamera.farClip);
                    sample.modelDistance = viewCamera.modelDistance;
#ifdef GAMS_QA_TRACE
                    if (trace.perspective) {
                        trace.state = vulkanFrame ? "vulkan" : "software";
                        trace.direct = presented;
                        trace.stats = sample;
                        trace.brushes = int(shown.brushes.size());
                        trace.points = int(shown.points.size());
                    }
#endif
                    lastPickMs = -1;
                    if (profiler) profiler->sample(sample,int(shown.brushes.size()),int(shown.points.size()));
                    if (traceFrames && (++traceIndex == 20 || traceIndex == 800))
                        qInfo().noquote() << sample.device << "size" << sample.size << "render" << sample.renderMs
                            << "record" << sample.recordMs << "finish" << sample.finishMs << "gpu" << sample.gpuMs
                            << "draws" << sample.draws << "models" << sample.modelDraws << "overlays" << sample.overlayDraws
                            << "style" << int(renderStyle()) << "lines" << sample.lines << "triangles" << sample.triangles << "uploads" << sample.geometryBytes << sample.modelBytes
                            << sample.textureBytes << sample.textureUploads << "read" << sample.readbackBytes
                            << "chunks" << sample.chunks << sample.culled << "vram" << sample.heapUsage << sample.heapBudget
                            << "textureCache" << sample.textureCache << "modelInstances" << sample.visibleModels << sample.models;
                }
                lastFrame = std::move(frame);
                lastPixels = pixels;
                if (!partial && !grab && !walking && !shown.points.isEmpty() && renderStyle() != RenderStyle::Wireframe) {
                    auto& snapshot = pickFrame.emplace();
                    snapshot.pointIds = std::move(pointIds);
                    snapshot.camera = viewCamera;
                    snapshot.camera.surfacePreview = nullptr;
                    snapshot.camera.lighting = nullptr;
                    snapshot.camera.smoothingGroups = nullptr;
                    snapshot.scene = shown;
                    if (viewCamera.models==&e.models && viewCamera.largeCache && viewCamera.spatialCulling &&
                        walkGpu && walkGpu->isVulkan()) markerIndex.prepare(shown.points,e.models);
                    else markerIndex={};
                    snapshot.textures = e.materials->renderImages();
                    snapshot.style = renderStyle();
                    snapshot.hiddenGroups = e.viewportHiddenGroups();
                    if (viewCamera.surfacePreview) snapshot.surfaces = *viewCamera.surfacePreview;
                    if (!delta.isNull()) {
                        snapshot.offset = delta;
                        if (!ghost) snapshot.moved = selectedKeys;
                        snapshot.moved.insert({selectedEntity,selectedBrush});
                    }
                } else pickFrame.reset();
                if (e.supersample) lastFrame = lastFrame.scaled(renderSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                if (walking && !fpsOnly && (presented || !lastFrame.isNull())) ++walkFrameCount;
            } else if (!reuse && !fpsOnly && !repaintTimer.isActive()) repaintTimer.start(qMax(1, int(minInterval - frameClock.elapsed())));
            if (!lastFrame.isNull()) p.drawImage(rect(), lastFrame);
            doors.draw(p);
            if (!walking)
                drawPreviewEdges(p);
            if (!walking && e.showEntityNames && !lastFrame.isNull()) captions.draw(p);
            if (!walking && e.cutLine) {
                const auto& cut = *e.cutLine;
                const auto along = (cut.end-cut.start).normalized();
                const auto depth = cut.extrusion.normalized();
                float lo = 0, hi = (cut.end-cut.start).length();
                float bottom = std::numeric_limits<float>::max(), top = -bottom;
                for (const auto& b : e.scene.brushes) {
                    if (!e.solids.contains({b.entity,b.index})) continue;
                    for (const auto& face : b.faces) for (auto v : face.vertices) {
                        v -= cut.start;
                        const auto u = QVector3D::dotProduct(v,along), z = QVector3D::dotProduct(v,depth);
                        lo = std::min(lo,u); hi = std::max(hi,u);
                        bottom = std::min(bottom,z); top = std::max(top,z);
                    }
                }
                if (!along.isNull() && bottom <= top) {
                    const auto pad = float(gridSize());
                    const auto left = cut.start + along*(lo-pad), right = cut.start + along*(hi+pad);
                    const auto a = depth*(bottom-pad), b = depth*(top+pad);
                    p.setPen(QPen(QColor("#6ae6e5"),1));
                    p.setBrush(QColor(62,210,207,88));
                    p.drawPolygon(projectPolygon({left+a,right+a,right+b,left+b},camera,size()));
                    p.setBrush(Qt::NoBrush);
                }
                drawClipOutlines(p);
            }
        } else {
            // Keep the sample out of the wire and backdrop caches. Explicit
            // captures and active edits still require the exact projection.
            if (openingProjection && pendingWire && !pendingWire->isFinished() &&
                wireSource.isSharedWith(shown.brushes) && wireHidden==e.viewportHiddenGroups() &&
                &shown==&e.scene && !grab && !ghost && selectedBrush<0 && selectedKeys.isEmpty() &&
                !sharedPainter()) {
                QPoint offset;
                const auto* target=redirected(&offset);
                if (!target || target->devType()!=QInternal::Pixmap) {
                    drawGridPaper(p);
                    p.setPen(QColor(160,180,195,130));
                    p.setBrush(Qt::NoBrush);
                    const auto step=(shown.brushes.size()+1023)/1024;
                    for (qsizetype i=0;i<shown.brushes.size();i+=step) {
                        const auto& b=shown.brushes.at(i);
                        if (!(b.displayGroups & wireHidden))
                            p.drawRect(QRectF(screen(b.low),screen(b.high)).normalized());
                    }
                    drawLoadingBadge(p);
                    if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE")) qInfo("projection sample=%d",int(kind));
                    return;
                }
            }
            QRectF selectedBounds;
            const bool guideOnly = std::exchange(cameraGuideUpdate, false);
            const auto ratio = devicePixelRatioF();
            const auto pixelSize = size() * ratio;
            const auto lesson = kind == Top && e.doorLesson && &shown == &e.scene && !ghost
                ? e.doorLesson->highlight(this, e.document, e.revision) : LessonTarget{};
            // A normal paint has to draw the entire grid anyway. Retain
            // that fresh image so the first linked camera tick does not
            // rebuild all three large projections on the input thread.
            const bool selectedPoint = selectedBrush < 0 && selectedKeys.isEmpty() && selectedEntity>=0 && e.gridModels;
            // Retain the exact, ordered projection including selection colour.
            // Camera-only motion changes guides, not the vertex editing plane.
            const bool vertexBackdrop = e.tool->currentIndex()==Vertex && &shown==&e.scene &&
                shown.brushes.size()>=512 && (selectedBrush>=0 || !selectedKeys.isEmpty()) &&
                !ghost && !e.pendingShape && !e.cutLine && !e.pasteSolids && !e.handlePreview &&
                !e.scalePreview && e.selectionDelta.isNull() && e.handles.isEmpty() &&
                selectedKeys.size()<boundsPreviewThreshold && !vertexDrag;
            // The selection paint already has the stationary grid. Retain it
            // for the first axis movement, before the live outline appears.
            const bool axisBackdrop = e.moveAxes && e.dragSelection && e.tool->currentIndex()==Select &&
                &shown==&e.scene && shown.brushes.size()>=1024 && !e.solids.isEmpty() &&
                e.solids.size()<denseOutlineThreshold && !ghost && !e.pendingShape && !e.pasteSolids &&
                !e.handlePreview && !e.boundsPreview && !e.cutLine && e.selectionDelta.isNull();
            const bool primeBackdrop = axisBackdrop || vertexBackdrop || pointOverlay || e.pointLinkButton->isChecked() || (&shown == &e.scene && selectedBrush < 0 &&
                (selectedPoint || (shown.brushes.size() > 256 &&
                 ((e.drawCamera && !e.followCamera) || selectedKeys.size() >= denseOutlineThreshold))) &&
                !ghost && e.selectionDelta.isNull());
            // A second paint between input events still has the same stationary
            // map. The live outline and handles are painted separately below.
            const bool draggingDense = e.dragSelection && selectedKeys.size()>=denseOutlineThreshold &&
                (e.handlePreview || !e.selectionDelta.isNull()) && !sceneFrameDirty &&
                backdropScale==scale && backdropCenter==gridCenter && !e.pasteSolids && &shown==&e.scene;
            const bool reuseBackdrop = guideOnly || draggingDense || detailTimer.isActive() || e.preparingSelection ||
                ((vertexBackdrop || pointOverlay || (primeBackdrop && selectedPoint)) && !sceneFrameDirty &&
                 backdropScale==scale && backdropCenter==gridCenter) ||
                (primeBackdrop && selectedKeys.size() >= boundsPreviewThreshold && !sceneFrameDirty) ||
                (e.pointLinkButton->isChecked() && !sceneFrameDirty && backdropScale==scale && backdropCenter==gridCenter);
#ifdef GAMS_QA_TRACE
            trace.gridReason = cameraBackdrop.isNull() ? "cold" : cameraBackdrop.size()!=pixelSize ||
                cameraBackdrop.devicePixelRatio()!=ratio ? "resize" : backdropScale!=scale ? "zoom" :
                backdropCenter!=gridCenter ? "pan" : sceneFrameDirty ? "scene_dirty" :
                !primeBackdrop ? "live" : backdropLesson!=lesson ? "lesson" :
                cameraBackdropFont!=p.font() ? "font" : "redraw";
#endif
            if (!reuseBackdrop) sceneFrameDirty = false;
            const bool held = holdingSelection() && !cameraBackdrop.isNull();
            const auto* job = static_cast<SelectionWatcher*>(e.pendingSelection.data());
            const bool movingWorld = job && job->moveWorld && job->preview && &shown==&e.scene &&
                lesson==LessonTarget{} && !e.viewportHiddenGroups() && wireSource.isSharedWith(shown.brushes) &&
                !pendingWire;
            if (grab) {
                // The stationary layer excludes grabbed objects. Pan, zoom or a
                // changed viewport rebuilds it, but wheel depth and yaw do not.
                if (cameraBackdrop.isNull() || backdropCenter!=gridCenter || backdropScale!=scale ||
                    cameraBackdrop.size()!=pixelSize || cameraBackdrop.devicePixelRatio()!=ratio ||
                    cameraBackdropFont!=p.font()) {
                    grabStrokes={};
                    cameraBackdrop=QPixmap(pixelSize);
                    cameraBackdrop.setDevicePixelRatio(ratio);
                    backdropCenter=gridCenter;
                    backdropScale=scale;
                    cameraBackdropFont=p.font();
                    QPainter background(&cameraBackdrop);
                    background.setFont(p.font());
                    QRectF ignored;
                    drawGridScene(background,grab->background,{},-1,-1,{},false,{},ignored);
                }
                p.drawPixmap(QPoint(),cameraBackdrop);
                drawGridScene(p,grab->moving,{},selectedEntity,selectedBrush,selectedKeys,false,{},selectedBounds,true);
            } else if (refining) {
                drawGridPaper(p);
                p.drawImage(QPoint(),fixedLinkMask);
                p.drawImage(QPoint(),movedLinkMask);
                if (e.selectionBounds)
                    selectedBounds=QRectF(screen(e.selectionBounds->low),screen(e.selectionBounds->high)).normalized();
            } else if (movingWorld) {
                // Keep grid lines fixed and translate the actual wire layer.
                // A zoom can expose geometry outside the old screenshot.
                drawGridPaper(p);
                const bool all = selectedKeys==job->original;
                const auto offset = all ? e.selectionDelta : job->initial;
                const auto stretch = job->worldScale();
                if (e.selectionBounds) {
                    const auto bounds = displayedBounds(job);
                    selectedBounds = QRectF(screen(bounds.low),screen(bounds.high)).normalized();
                }
                const auto extent = QRectF(screen(job->originalLow*stretch+offset),
                                           screen(job->originalHigh*stretch+offset)).normalized();
                if (!drawHeldWire(p,*job,extent,offset,all)) {
                    if (stretch==QVector3D(1,1,1)) drawNavigationWire(p,shown,all,offset);
                    else {
                        QTransform transform;
                        const auto origin = screen(offset);
                        transform.translate(origin.x(),origin.y());
                        transform.scale(scale*stretch[horizontal()],scale*stretch[vertical()]);
                        paintWireRuns(p,transform,rect(),gridWire,e.drawVertices,true,QColor("#ff4545"));
                    }
                }
                if (!all && !selectedKeys.isEmpty()) {
                    const auto red = QColor("#ff4545");
                    const auto project = [&](QVector3D v) { return screen(v+e.selectionDelta); };
                    const bool overview = selectedKeys.size()>=boundsPreviewThreshold;
                    QPolygonF centers;
                    for (const auto& key : selectedKeys) {
                        if (key.second<0 || key.second>=shown.brushes.size()) continue;
                        const auto& b = shown.brushes.at(key.second);
                        const auto box = QRectF(project(b.low),project(b.high)).normalized();
                        if (!box.intersects(QRectF(rect()).adjusted(-5,-5,5,5))) continue;
                        if (overview && box.width()<=5 && box.height()<=8) centers.append(box.center());
                        else paintGridSolid(p,b,box,{.color=red,.selected=true,.selecting=true,
                                .large=overview,.vertices=e.drawVertices,.tinyOutline=overview},project);
                    }
                    p.setPen(QPen(red,4,Qt::SolidLine,Qt::SquareCap));
                    p.drawPoints(centers);
                }
            } else if (held) {
                // Reproject the previous grid during a pan, resize or zoom. The
                // selection outline is still drawn at the current world coordinates.
                const auto factor = scale/backdropScale;
                const auto extent = cameraBackdrop.deviceIndependentSize()*factor;
                const auto origin = screen(backdropCenter)-QPointF(extent.width()*.5,extent.height()*.5);
                p.fillRect(rect(),QColor("#1c2127"));
                p.drawPixmap(QRectF(origin,extent),cameraBackdrop,QRectF(cameraBackdrop.rect()));
                selectedBounds = QRectF(origin+backdropSelection.topLeft()*factor,backdropSelection.size()*factor);
            } else if (!reuseBackdrop && !primeBackdrop) {
                cameraBackdrop = {};
            } else if (!reuseBackdrop || cameraBackdrop.isNull() || backdropLesson != lesson || cameraBackdrop.size() != pixelSize ||
                       cameraBackdrop.devicePixelRatio() != ratio || cameraBackdropFont != p.font()) {
                cameraBackdrop = QPixmap(pixelSize);
                if (traceFrames) setProperty("gridBackdropBuilds",property("gridBackdropBuilds").toInt()+1);
                backdropCenter = gridCenter;
                backdropScale = scale;
                cameraBackdrop.setDevicePixelRatio(ratio);
                cameraBackdropFont = p.font();
                backdropLesson = lesson;
                backdropSelection = {};
                if (!cameraBackdrop.isNull()) {
                    QPainter background(&cameraBackdrop);
                    background.setFont(p.font());
                    drawGridScene(background, shown, lesson, selectedEntity, selectedBrush, selectedKeys, ghost, delta, backdropSelection);
                    sceneFrameDirty = false;
                }
            }
            if (!grab && !movingWorld && !refining && cameraBackdrop.isNull()) {
                drawGridScene(p, shown, lesson, selectedEntity, selectedBrush, selectedKeys, ghost, delta, selectedBounds);
            } else if (!grab && !movingWorld && !refining && !held) {
#ifdef GAMS_QA_TRACE
                trace.cachedGrid = trace.geometryMs==0;
#endif
                p.drawPixmap(QPoint(), cameraBackdrop);
                selectedBounds = backdropSelection;
            }
            // Cursor motion never changes the map underneath the drag.
            if (e.crosshair && underMouse()) {
                const auto cursor = mapFromGlobal(QCursor::pos());
                p.save();
                p.setPen(QPen(QColor("#aaaaaa"),1,Qt::DotLine));
                p.drawLine(0,cursor.y(),width(),cursor.y());
                p.drawLine(cursor.x(),0,cursor.x(),height());
                p.restore();
            }
            if (e.drawCamera || e.tool->currentIndex() == CameraTool)
                drawCameraGuide(p);
            if (e.pastePointStamp && e.pasteOffset) {
                const auto xy = screen(pointOrigin(*e.pastePointStamp) + *e.pasteOffset);
                p.setPen(QPen(QColor("#ffc36c"), 2, Qt::DashLine));
                p.drawRect(QRectF(xy - QPointF(5, 5), QSizeF(10, 10)));
            }
            if (e.pasteSolids && e.pasteOffset) {
                p.setPen(QPen(QColor("#ffc36c"), 2));
                for (auto point : e.pasteSolids->previewPoints())
                    p.drawEllipse(screen(point + *e.pasteOffset), 4., 4.);
            }
            drawClipOutlines(p);
            if (e.cutLine && e.cutLine->view == kind) {
                auto a = screen(e.cutLine->start), b = screen(e.cutLine->end);
                p.setPen(QPen(e.pendingShape ? QColor("#75dfb6") : QColor("#ffc36c"), 2));
                p.drawLine(a, b);
                for (auto pt : {a,b}) p.fillRect(QRectF(pt-QPointF(3,3), QSizeF(6,6)),Qt::white);
                auto middle = (a + b) * 0.5;
                auto d = b - a;
                double length = std::hypot(d.x(), d.y());
                if (length > 1) {
                    auto norm = QPointF(-d.y(), d.x()) / length;
                    for (int sign : {1, -1}) {
                        if ((sign == 1 && e.clipSide->currentIndex() == 1) ||
                            (sign == -1 && e.clipSide->currentIndex() == 0))
                            continue;
                        auto tip = middle + norm * (18 * sign);
                        p.drawLine(middle, tip);
                        p.drawLine(tip, tip - norm * (5 * sign) + d / length * 4);
                        p.drawLine(tip, tip - norm * (5 * sign) - d / length * 4);
                    }
                }
            }
            p.setPen(QPen(QColor("#83ce85"), 1, Qt::DashLine));
            if (e.cordonEnabled) {
                p.setPen(QPen(QColor("#ffb845"),1,Qt::DashLine));
                p.drawRect(QRectF(screen(e.cordonLow),screen(e.cordonHigh)).normalized());
            }
            p.setPen(QPen(QColor("#83ce85"),1,Qt::DashLine));
            for (const auto& link : e.pathLinks)
                p.drawLine(screen(link.first), screen(link.second));
            for (int i = 0; i < e.pathNodes.size(); ++i) {
                auto at = screen(e.pathNodes[i]);
                if (i)
                    p.drawLine(screen(e.pathNodes[i - 1]), at);
                p.fillRect(QRectF(at - QPointF(3, 3), QSizeF(6, 6)), Qt::yellow);
                p.drawText(at + QPointF(5, -4), QString::number(i + 1));
            }
            doors.draw(p);
            if (e.drawLinks) drawTargetLinks(p);
            // The grid background is stationary. Its cached selection rectangle is not.
            if (bulkPaste && e.pasteOffset) {
                const auto center = e.pasteSolids->center() + *e.pasteOffset;
                const auto half = e.pasteSolids->halfSize();
                selectedBounds = QRectF(screen(center-half),screen(center+half)).normalized();
            } else if (!movingWorld && e.selectionBounds && selectedKeys.size()>1 &&
                       (!e.selectionDelta.isNull() || (job && job->hasStretch()))) {
                const auto bounds = displayedBounds(job);
                selectedBounds = QRectF(screen(bounds.low),screen(bounds.high)).normalized();
            }
            if (!selectedBounds.isNull()) {
                p.setPen(QPen(QColor("#ffeeaf"), 1, Qt::DashLine));
                p.drawRect(selectedBounds);
                const auto pivot = selectedBounds.center();
                p.setPen(QColor("#ffeeaf"));
                p.drawLine(pivot - QPointF(4,0), pivot + QPointF(4,0));
                p.drawLine(pivot - QPointF(0,4), pivot + QPointF(0,4));
            }
            if (job && job->boxing && job->dragPane==this) {
                p.setPen(QPen(QColor("#ffc36c"),1,Qt::DashLine));
                p.drawRect(job->rectangle);
            }
            if ((marquee && dragging == Qt::LeftButton) || pendingMarquee) {
                p.setPen(QPen(QColor("#ffc36c"), 1, Qt::DashLine));
                p.drawRect(pendingMarquee ? pendingRectangle : QRectF(press, last).normalized());
            }
            if (e.boundsPreview) {
                if (!e.handlePreview || e.handleMode == HandleMode::Scale)
                    drawBounds(p, *e.boundsPreview, e.pendingPrimitiveAxis || e.tool->currentIndex() == Select);
            }
            else if (!grab && e.selectionBounds && e.tool->currentIndex() == Select && !e.pointLinkButton->isChecked())
                drawBounds(p, displayedBounds(job), true);
            else if (const auto* b = e.selectedSolid(); b && e.tool->currentIndex() == Box)
                drawBounds(p, {b->low, b->high}, false);
            if (e.specialPreview || !e.pendingPrimitiveAxis || e.extensionSelected() ||
                e.primitive->currentData().toInt() != int(BrushPrimitive::Block))
                drawPreviewEdges(p);
            if (adjustingBounds && e.handlePreview && e.handleMode == HandleMode::Rotate) {
                const int axis = 3 - horizontal() - vertical();
                const auto degrees = qRound(e.handlePreview->degrees[axis]) * (axis == 1 ? -1 : 1);
                drawGridLabel(p, last.x() + 14, last.y() - 24, QString("%1°").arg(degrees));
            }
        }
        if (kind == Perspective) {
            if (refining) p.drawImage(QPoint(),movedLinkMask);
            drawRotationRings(p);
        }
        if (!walking && e.pointLinkButton && e.pointLinkButton->isChecked()) drawPointLink(p);
        if (!walking && !e.pasteSolids && !e.pastePointStamp && !ghost) {
#ifdef GAMS_QA_TRACE
            QaSpan guides(&QaPaint::selectionMs,"selection_guides");
#endif
            drawSelectionGuides(p, shown);
            if (kind == Perspective) drawTransformHandles(p);
        }
        if (!walking && e.tool->currentIndex() == Vertex) {
#ifdef GAMS_QA_TRACE
            trace.stage("vertex_handles");
            const auto handlesStart = trace.now();
#endif
            drawVertexHandles(p);
#ifdef GAMS_QA_TRACE
            trace.handlesMs = (trace.now()-handlesStart)/1000.;
            trace.stage("overlay");
#endif
        }
        if (!walking && kind != Perspective && e.problemSolo && e.problemTarget && !ghost &&
            &shown == &e.scene && shown.brushes.size() == 1) {
            const auto& located = shown.brushes.first();
            const auto region = QRectF(screen(located.low), screen(located.high)).normalized();
            drawLessonTarget(p, rect(), {}, region, {}, {});
            for (int side : e.problemSides) {
                if (side < 0 || side >= located.faces.size()) continue;
                QPolygonF outline;
                for (const auto& v : located.faces.at(side).vertices) outline.append(screen(v));
                drawLessonTarget(p, rect(), {}, {}, {}, outline);
            }
        }
        if (!walking && e.problemMarker) {
            const auto target = *e.problemMarker;
            std::optional<QPointF> xy;
            if (kind == Perspective) {
                if (auto line = projectSegment(target, target, camera, size())) xy = line->p1();
            } else xy = screen(target);
            if (xy) {
                p.setPen(QPen(QColor("#ff5858"), 2));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(*xy, 6, 6);
                p.drawLine(*xy - QPointF(12,0), *xy + QPointF(12,0));
                p.drawLine(*xy - QPointF(0,12), *xy + QPointF(0,12));
            }
        }
        if (!walking) {
            if (e.ruler && e.ruler->isChecked())
                e.ruler->draw(p, [this](QVector3D v) { return handleScreen(v); });
            if (kind==Top && e.stroke && e.extensionSelected() && !e.extensionWarning.isEmpty()) {
                const auto area=rect().adjusted(14,10,-14-(e.viewScrollbars ? scrollY.width() : 0),
                                               -10-(e.viewScrollbars ? scrollX.height() : 0));
                const int flags=Qt::AlignBottom | Qt::TextWordWrap;
                const auto box=p.boundingRect(area,flags,e.extensionWarning);
                p.fillRect(box.adjusted(-7,-4,7,4),QColor(78,36,32));
                p.setPen(QColor("#ffded7"));
                p.drawText(area,flags,e.extensionWarning);
            }
            return;
        }
        paintWalkBadge(p);
    }
    struct GridHit {
        QPair<int,int> object;
        int stroke; // Distance in quarter pixels; interiors follow all wireframe hits.
        double depth; // Larger is closer to the viewer.
        bool entity;
        QUuid group;
    };
    bool marqueeHits(const SceneBrush& solid, const QRectF& marqueeBox) const {
        const QRectF bounds = QRectF(screen(solid.low), screen(solid.high)).normalized();
        if (e.centerOnly) return marqueeBox.contains(bounds.center());
        // The visible wire is a pixel wide, including for horizontal or vertical drag strips.
        const auto box = marqueeBox.adjusted(-0.5, -0.5, 0.5, 0.5);
        if (box.contains(bounds)) return true;
        if (box.left() > bounds.right() || box.right() < bounds.left() ||
            box.top() > bounds.bottom() || box.bottom() < bounds.top()) return false;
        // Select the visible wire edges, including a long edge crossing the
        // box with both ends outside. A surrounding room can still be ignored.
        const QLineF sides[]{{box.topLeft(), box.topRight()}, {box.topRight(), box.bottomRight()},
                              {box.bottomRight(), box.bottomLeft()}, {box.bottomLeft(), box.topLeft()}};
        for (const auto& face : solid.faces) {
            auto a = screen(face.vertices.last());
            for (const auto& vertex : face.vertices) {
                const auto b = screen(vertex);
                if (box.contains(b)) return true;
                const QLineF edge(a, b);
                for (const auto& side : sides)
                    if (edge.intersects(side, nullptr) == QLineF::BoundedIntersection) return true;
                a = b;
            }
        }
        return false;
    }
    enum class GridPick { First, Drag, Next, Context };
    QList<GridHit> gridHits(QPointF pixel, GridPick mode, const SelectionWatcher* job=nullptr) const {
        QList<GridHit> hits;
        const int axis = 3 - horizontal() - vertical();
        const int towardViewer = kind == Front ? -1 : 1;
        const auto pointer = pixel;
        auto cursorWorld = world(pixel, false);
        const auto stretch = job ? job->worldScale() : QVector3D(1,1,1);
        const bool uniform = job && e.solids==job->original && job->canStretch();
        if (uniform) {
            pixel -= screen(e.selectionDelta)-screen({});
            cursorWorld = world(pixel,false)/stretch;
        }
        constexpr int interior = 100;
        auto testFace = [&](const auto& vertices, QVector3D normal, double tolerance, GridHit& hit) {
            QPolygonF polygon;
            for (const auto& v : vertices) polygon << screen(v*stretch);
            if (!polygon.boundingRect().adjusted(-tolerance,-tolerance,tolerance,tolerance).contains(pixel)) return;
            if (polygon.containsPoint(pixel, Qt::OddEvenFill) && std::abs(normal[axis]) > 1e-7f) {
                const auto dz = QVector3D::dotProduct(normal, vertices[0] - cursorWorld) / normal[axis];
                hit.depth = std::max(hit.depth, double(towardViewer * (cursorWorld[axis] + dz)));
            }
            for (int i = 0; i < polygon.size(); ++i) {
                const auto j = (i + 1) % polygon.size();
                const auto edge = polygon[j] - polygon[i];
                const auto length2 = QPointF::dotProduct(edge, edge);
                const auto t = length2 > 0 ? std::clamp(QPointF::dotProduct(pixel-polygon[i], edge)/length2, 0., 1.) : 0.;
                const double distance = QLineF(pixel, polygon[i] + edge*t).length();
                if (distance > tolerance) continue;
                hit.stroke = std::min(hit.stroke, qRound(distance * 4));
                const auto z = vertices[i][axis] + t * (vertices[j][axis] - vertices[i][axis]);
                hit.depth = std::max(hit.depth, towardViewer * z);
            }
        };
        const auto& brushes = e.brushScene().brushes;
        const auto* subset = job && !job->subset.isEmpty() ? &job->subset : nullptr;
        const auto count = subset ? subset->size() : brushes.size();
        for (qsizetype i=0;i<count;++i) {
            const auto& solid = brushes.at(subset ? subset->at(i) : i);
            if (solid.displayGroups & e.viewportHiddenGroups()) continue;
            QVector3D shift;
            if (uniform) shift = e.selectionDelta;
            else if (job) {
                shift = job->offsetFor({solid.entity,solid.index});
                pixel = pointer-(screen(shift)-screen({}));
            }
            const auto bounds = QRectF(screen(solid.low*stretch),screen(solid.high*stretch)).normalized();
            if (!bounds.adjusted(-5,-5,5,5).contains(pixel)) continue;
            if (job && !uniform) cursorWorld = world(pixel,false)/stretch;
            GridHit hit{{solid.entity,solid.index}, interior, -std::numeric_limits<double>::infinity(),
                        e.scene.entityLabels.contains(solid.entity), solid.group};
            for (const auto& face : solid.faces) testFace(face.vertices, face.inward, 5., hit);
            if (e.tool->currentIndex() == Select) {
                const auto centerDistance = QLineF(pixel, bounds.center()).length();
                if (centerDistance <= 5.) {
                    hit.stroke = std::min(hit.stroke, qRound(centerDistance * 4));
                    if (!std::isfinite(hit.depth))
                        hit.depth = towardViewer * (solid.low[axis] + solid.high[axis]) * .5;
                }
                const bool grabSelected = (mode == GridPick::Drag || mode == GridPick::Context)
                                          && e.solids.contains(hit.object);
                if (hit.stroke == interior && !grabSelected && mode != GridPick::Next) continue;
            }
            if (std::isfinite(hit.depth)) {
                hit.depth = hit.depth*stretch[axis] + towardViewer * shift[axis];
                // Pending drags only ask whether the selection is under
                // the pointer. Normal picking still sorts all overlaps.
                if (job && mode==GridPick::Drag && e.solids.contains(hit.object)) return {hit};
                hits.append(hit);
            }
        }
        for (const auto& point : e.brushScene().points) {
            if (!e.scene.entityLabels.contains(point.entity)) continue;
            GridHit hit{{point.entity,-1}, interior, -std::numeric_limits<double>::infinity(), true, {}};
            if (e.ruler->isChecked()) {
                const auto box = e.ruler->pointBoxes().value(point.entity);
                const auto frame = QRectF(screen(box.low),screen(box.high)).normalized();
                if (frame.adjusted(-5,-5,5,5).contains(pixel)) {
                    const auto dx = std::min(std::abs(pixel.x()-frame.left()), std::abs(pixel.x()-frame.right()));
                    const auto dy = std::min(std::abs(pixel.y()-frame.top()), std::abs(pixel.y()-frame.bottom()));
                    hit.stroke = std::min(dx,dy) <= 5 ? qRound(4*std::min(dx,dy)) : interior;
                    hit.depth = towardViewer > 0 ? box.high[axis] : -box.low[axis];
                }
            }
            if (QLineF(screen(point.position), pixel).length() <= 8) {
                hit.stroke = 0;
                hit.depth = towardViewer * point.position[axis];
            }
            if (const auto* model = e.gridModels ? e.models.get(point.entity) : nullptr) {
                const auto& mesh = model->gridMesh();
                const auto bounds = QRectF(screen(mesh.low), screen(mesh.high)).normalized();
                if (bounds.adjusted(-2,-2,2,2).contains(pixel)) {
                    const QRectF pickBox(pixel-QPointF(2,2),QSizeF(4,4));
                    for (const auto& face : mesh.triangles) {
                        const QPointF projected[]{screen(face[0]*stretch),screen(face[1]*stretch),screen(face[2]*stretch)};
                        if (outsideGridRect(projected,pickBox)) continue;
                        testFace(face, QVector3D::normal(face[0],face[1],face[2]), 2., hit);
                    }
                }
            }
            if (std::isfinite(hit.depth)) hits.append(hit);
        }
        std::sort(hits.begin(), hits.end(), [](const GridHit& a, const GridHit& b) {
            if (a.stroke != b.stroke) return a.stroke < b.stroke;
            if (a.depth != b.depth) return a.depth > b.depth;
            if (a.entity != b.entity) return a.entity;
            return a.object < b.object;
        });
        return hits;
    }
    bool pick(QPointF xy, bool select = false, bool toggle = false, bool retainOnMiss = false,
              GridPick mode = GridPick::First) {
        auto hits = gridHits(xy, mode);
        if (mode == GridPick::Next && !e.ignoreGroups) {
            QSet<QUuid> seen;
            hits.removeIf([&](const GridHit& hit) {
                if (hit.group.isNull()) return false;
                if (seen.contains(hit.group)) return true;
                seen.insert(hit.group);
                return e.expandGroups({hit.object}).isEmpty();
            });
        }
        pressedObject = {-1,-1};
        if (!hits.isEmpty()) {
            const bool mixedDrag = mode == GridPick::Drag && !e.solids.isEmpty() && !e.regionPoints.isEmpty();
            const bool copyRegion = mode == GridPick::Next && e.solids.size() + e.regionPoints.size() > 1;
            auto selected = [&](const GridHit& hit) {
                if (hit.object.second >= 0) return e.solids.contains(hit.object);
                return (mixedDrag || copyRegion) ? e.regionPoints.contains(hit.object.first)
                                                 : e.solids.isEmpty() && e.entity == hit.object.first;
            };
            auto chosen = hits.cbegin();
            const auto current = std::find_if(hits.cbegin(), hits.cend(), selected);
            if (current != hits.cend()) {
                if (mode == GridPick::Next) {
                    chosen = std::find_if_not(std::next(current), hits.cend(), selected);
                    if (chosen == hits.cend()) chosen = hits.cbegin();
                    if (current->object.second >= 0 || copyRegion) {
                        // A click cycles the hit, but a drag copies the selection as it was on press.
                        clickTarget = chosen->object;
                        pressedObject = current->object;
                        shiftCopy = ShiftCopy::PendingClick;
                        return true;
                    }
                } else if (mode == GridPick::Context || mode == GridPick::Drag) {
                    if (mode == GridPick::Drag && e.solids.size() == 1 && chosen->stroke < current->stroke)
                        clickTarget = chosen->object;
                    chosen = current;
                }
            }
            pressedObject = chosen->object;
            // Pressing the already selected MDL starts a drag. Re-selecting
            // it would invalidate every grid before the first mouse move.
            if (mode==GridPick::Drag && select && !toggle && current!=hits.cend() &&
                pressedObject.second<0 && e.solids.isEmpty() && e.regionPoints.isEmpty() &&
                e.models.get(pressedObject.first) && !e.doorLink && !e.pendingShape &&
                !e.handlePreview && !e.modelRotationPreview && !e.scalePreview && !e.placing() &&
                e.tool->currentIndex()==Select) return true;
            if (mixedDrag && pressedObject.second < 0 && current != hits.cend()) {
                // Delay a plain click until release so a drag keeps the whole region.
                clickTarget = pressedObject;
                return true;
            }
        }
        if (!hits.isEmpty() || (!retainOnMiss && (!select || e.autoConfirmSelection))) {
            if (select) e.selectHit(pressedObject.first, pressedObject.second, toggle, true);
            else e.choose(pressedObject.first, pressedObject.second);
        }
        return !hits.isEmpty();
    }
    void beginPointDrag(int id) {
        const bool copying = shiftCopy == ShiftCopy::PendingClick && e.regionPoints.contains(id);
        if (id < 0 || (!copying && e.entity != id) || !e.solids.isEmpty()) return;
        for (const auto& point : e.brushScene().points) {
            if (point.entity != id) continue;
            pressedObject = {id, -1};
            dragAnchor = point.position;
            moveSelection = true;
            return;
        }
    }
    void measureHit(DistanceKey key, QPointF pixel) {
        const auto project = [this](QVector3D point) { return handleScreen(point); };
        const auto depth = [this](QVector3D point) {
            if (kind == Perspective) return QVector3D::dotProduct(point-camera.eye,camera.forward());
            return point[3-horizontal()-vertical()] * (kind == Front ? 1.f : -1.f);
        };
        const auto* eye = kind == Perspective ? &camera.eye : nullptr;
        const auto snapped = e.ruler->snap(e.scene,key,pixel,project,depth,eye);
        // A projected silhouette can fall between pixels. A near miss may still touch its edge.
        if (eye && key.first < 0) {
            for (const auto offset : {QPointF(3,0), QPointF(-3,0), QPointF(0,3), QPointF(0,-3),
                                      QPointF(3,3), QPointF(-3,3), QPointF(3,-3), QPointF(-3,-3)}) {
                const auto nearHit = surfaceHit(pixel + offset);
                if (!nearHit) continue;
                const DistanceKey candidate{nearHit->entity,nearHit->brush};
                if (const auto edge = e.ruler->snap(e.scene,candidate,pixel,project,depth,eye)) {
                    e.ruler->pick(e.scene,candidate,edge);
                    return;
                }
            }
        }
        e.ruler->pick(e.scene,key,snapped);
    }
    enum class PickAction { Select, SelectForDrag, Cycle, ContextMenu, ApplyTexture, Measure };
    bool cycleCoincident(const SceneBrush& hit, const BrushSurface& face, bool indexed) {
        // The normal ray has already resolved occlusion, including point entities.
        // Only cycle convex solids with the same complete set of bounding planes.
        const auto& brushes = e.brushScene().brushes;
        const auto count = indexed ? qsizetype(pickCandidates.size()) : brushes.size();
        const auto hidden = e.viewportHiddenGroups();
        struct Layer { DistanceKey key; QString texture; bool grouped; };
        QList<Layer> layers;
        QSet<QUuid> groups;
        for (qsizetype i=0; i<count; ++i) {
            const auto& b = brushes[indexed ? pickCandidates[i] : i];
            if (b.low!=hit.low || b.high!=hit.high || b.faces.size()!=hit.faces.size() ||
                (b.displayGroups & hidden) || (e.entityOpacity && b.renderMode && !b.renderAmount)) continue;
            const auto surface = std::find_if(b.faces.cbegin(),b.faces.cend(),[&](const auto& f) {
                return CoplanarFaces::samePlane(face,f);
            });
            if (surface==b.faces.cend() || (hidden & textureDisplayGroup(surface->texture.toUpper()))) continue;
            if (!b.faces.isSharedWith(hit.faces) &&
                !std::is_permutation(b.faces.cbegin(),b.faces.cend(),hit.faces.cbegin(),hit.faces.cend(),CoplanarFaces::samePlane))
                continue;
            const DistanceKey key{b.entity,b.index};
            const bool grouped = !e.ignoreGroups && !b.group.isNull();
            if (grouped) {
                if (groups.contains(b.group) || e.expandGroups({key}).isEmpty()) continue;
                groups.insert(b.group);
            }
            layers.append({key,surface->texture,grouped});
        }
        if (layers.size()<2) return false;
        // Use the live selection as the cursor so there are no saved scene
        // pointers or click positions to invalidate on edit, undo or filtering.
        auto members = e.regionMembers();
        qsizetype next = 0;
        bool replacing = false;
        for (qsizetype i=0; i<layers.size(); ++i) {
            const auto& prior = layers.at(i);
            if (!members.contains(prior.key)) continue;
            replacing = true;
            if (prior.grouped) members.subtract(e.expandGroups({prior.key}));
            else members.remove(prior.key);
            next = (i+1)%layers.size();
        }
        const auto& layer = layers.at(next);
        const auto [owner,index] = layer.key;
        const auto* draft = e.studio.activeDraft();
        if (!draft) return false;
        const auto row = draft->rowOfEntity(owner);
        if (replacing) {
            if (layer.grouped) members.unite(e.expandGroups({layer.key}));
            else members.insert(layer.key);
            e.selectRegion(std::move(members),true);
        } else {
            e.selectHit(owner,index,true,false);
        }
        e.selection->setText(e.selection->text() + '\n' +
            uiText("重合固体 %1/%2 · %3").arg(next+1).arg(layers.size()).arg(layer.texture) +
            (e.solids.size()>1 ? QString(" · Entity %1, Brush %2").arg(row).arg(index) : QString{}));
        return true;
    }
    std::optional<MapSurfaceHit> surfaceHit(QPointF cursor) const {
        if (!QRectF(rect()).contains(cursor)) return {};
        const QSize pixels = frameSize() * (e.supersample ? 2 : 1);
        const QPoint sample(int(cursor.x() * pixels.width() / width()),
                            int(cursor.y() * pixels.height() / height()));
        return pickMapSurface(e.scene, sceneCamera(), pixels, sample, e.materials->renderImages(),
                              e.viewportHiddenGroups(), renderStyle(), &pickIndex);
    }
    std::optional<QVector3D> surfacePlacementOrigin(QPointF cursor, const QString& type) const {
        const auto hit = surfaceHit(cursor);
        if (!hit) return {};
        const auto name = type.toLower();
        if (name == "info_player_start" || name == "info_player_deathmatch" ||
            name == "info_player_coop" || name == "info_vip_start") {
            const auto half = WalkerHull{}.extents();
            return hit->placementOrigin(-half, half);
        }
        const auto& classes = e.studio.catalog().classes();
        const auto cls = classes.constFind(name);
        if (cls == classes.cend() || !cls->bounds) return hit->position;
        const auto& [low, high] = *cls->bounds;
        return hit->placementOrigin({low[0], low[1], low[2]}, {high[0], high[1], high[2]});
    }
    void pickPerspective(QPointF pixel, Qt::KeyboardModifiers modifiers = {}, PickAction action = PickAction::Select) {
        const float lens = width() * camera.focalRatio;
        const auto forward = camera.forward(), right = camera.right();
        const auto up = QVector3D::crossProduct(right, forward);
        const auto ray = forward + right * float((pixel.x() - width() * 0.5) / lens) +
                         up * float((height() * 0.5 - pixel.y()) / lens);
        float nearest = camera.farClip > 0 ? camera.farClip : 1e9f;
        int entity = -1, brush = -1, faceIndex = -1;
        const BrushSurface* pickedSurface = nullptr;
        const SceneBrush* pickedSolid = nullptr;
        QElapsedTimer pickClock;
        pickClock.start();
        const auto inputTime = traceInteraction ? interactionTime() : 0.;
        double idMs{};
        bool missedAllMarkers=false;
        const auto logPick = qScopeGuard([&] {
            if (traceInteraction)
                qInfo("r12pick %.9f %d %d %d %d %d %.4f %.4f %.4f %.2f %.2f %.2f %lld markerMiss=%d",
                      inputTime, interactionFrame, entity, brush, e.entity, e.brush, lastPickMs, idMs,
                      pickClock.nsecsElapsed()/1.e6, camera.eye.x(), camera.eye.y(), camera.eye.z(), qlonglong(e.revision),int(missedAllMarkers));
        });
        const auto& brushes = e.brushScene().brushes;
        const bool indexed = camera.spatialCulling && brushes.size() >= 128;
        if (traceFrames) setProperty("pickIndexWarm",indexed && pickIndex.matches(brushes));
        if (indexed) {
            pickIndex.prepare(brushes);
            pickIndex.query(camera.eye,ray,nearest,pickCandidates);
        }
        const auto count = indexed ? qsizetype(pickCandidates.size()) : brushes.size();
        for (qsizetype i=0; i<count; ++i) {
            const auto& solid = brushes[indexed ? pickCandidates[i] : i];
            if (solid.displayGroups & e.viewportHiddenGroups())
                continue;
            float enter = -1e9f, leave = nearest;
            int front = -1;
            for (int f = 0; f < solid.faces.size(); ++f) {
                const auto& face = solid.faces[f];
                const float speed = QVector3D::dotProduct(face.inward, ray);
                const float offset = face.distance - QVector3D::dotProduct(face.inward, camera.eye);
                if (std::abs(speed) < 1e-6f) {
                    if (offset > 0) {
                        leave = -1e9f;
                        break;
                    }
                } else if (speed > 0) {
                    if (offset / speed > enter) {
                        enter = offset / speed;
                        front = f;
                    }
                } else
                    leave = std::min(leave, offset / speed);
            }
            if (enter >= 1 && enter <= leave && enter < nearest && front>=0 &&
                !(e.viewportHiddenGroups() & textureDisplayGroup(solid.faces[front].texture.toUpper())) &&
                !(e.entityOpacity && solid.renderMode && !solid.renderAmount)) {
                entity = solid.entity;
                brush = solid.index;
                nearest = enter;
                faceIndex = front;
                pickedSurface = &solid.faces[front];
                pickedSolid = &solid;
            }
        }
        lastPickMs = pickClock.nsecsElapsed()/1.e6;
        const int mode = e.tool->currentIndex();
        if (mode == FacePaint || mode == SampleTexture || mode == Decal) {
            if (faceIndex < 0) {
                e.hint->setText(uiText("请点击可见的固体表面。"));
                return;
            }
            if (mode == FacePaint && action == PickAction::Select &&
                !(modifiers & (Qt::ControlModifier | Qt::ShiftModifier))) {
                e.clickSurface({entity, brush, faceIndex}, *pickedSurface, camera);
                return;
            }
            e.choose(entity, brush);
            auto* d = e.studio.activeDraft();
            const auto& brushFaces = d->document().entities()[d->rowOfEntity(entity)].brushes[brush].faces;
            const auto& face = brushFaces[faceIndex];
            if (mode == SampleTexture) {
                e.material->setText(d->display(face.texture));
                e.hint->setText(uiText("已吸取纹理 · ") + e.material->text());
                if (e.toolPractice) e.toolPractice->passed(SampleTexture);
            } else if (mode == FacePaint) {
                const FaceKey key{entity, brush, faceIndex};
                if (action == PickAction::ApplyTexture) {
                    const auto source = d->documentId();
                    const auto version = d->revision();
                    const auto report = [&](quint64 before, const QString& error = {}) {
                        e.reportLessonResult(guidance::Action::Paint, source, before, error, key);
                    };
                    const auto name = e.material->text().trimmed();
                    if (name == d->display(face.texture)) {
                        e.recordTextureUse(name);
                        report(version);
                        return;
                    }
                    const auto attached = e.attachMaterial(name);
                    if (!attached) {
                        e.hint->setText(attached.error().message);
                        report(version, attached.error().code);
                        return;
                    }
                    const auto before = d->revision();
                    auto result = d->paintFace(entity, brush, faceIndex, name);
                    if (result && result.value() && e.doorLesson && (e.chatLesson || e.doorLesson->isVisible()))
                        e.doorLesson->committed(LessonCourse::Texture, *d, key);
                    e.changed(result);
                    if (result) {
                        e.recordTextureUse(name);
                        e.textureFaces = {key};
                        e.choose(entity, brush);
                    }
                    if (result && result.value() && e.toolPractice) e.toolPractice->passed(FacePaint);
                    report(before, result ? QString{} : result.error().code);
                } else if (modifiers.testFlag(Qt::ShiftModifier)) {
                    if (!modifiers.testFlag(Qt::ControlModifier)) e.textureFaces.clear();
                    QSet<int> selectedOnBrush;
                    for (const auto& [owner, index, selectedFace] : std::as_const(e.textureFaces))
                        if (owner == entity && index == brush) selectedOnBrush.insert(selectedFace);
                    if (selectedOnBrush.size() == brushFaces.size()) {
                        e.textureFaces.removeIf([&](const FaceKey& f) { return f[0] == entity && f[1] == brush; });
                        e.updateViews();
                    } else {
                        if (!selectedOnBrush.contains(faceIndex)) e.textureFaces.append(key);
                        for (int i = 0; i < brushFaces.size(); ++i)
                            if (i != faceIndex && !selectedOnBrush.contains(i)) e.textureFaces.append({entity, brush, i});
                        e.openSurfaceProperties(key);
                    }
                    e.hint->setText(uiText("已选 %1 个面 · 在右侧调整表面特性").arg(e.textureFaces.size()));
                } else if (modifiers.testFlag(Qt::ControlModifier)) {
                    if (!e.textureFaces.removeOne(key)) e.textureFaces.append(key);
                    e.hint->setText(uiText("已选 %1 个面 · 在右侧调整表面特性").arg(e.textureFaces.size()));
                    e.updateViews();
                }
            } else {
                const auto name = e.material->text().trimmed();
                if (name.isEmpty()) {
                    e.hint->setText(uiText("请先填写贴花纹理名。"));
                    return;
                }
                auto result = d->createPoint(d->revision(), {{"classname", "infodecal"},
                                                             {"texture", name},
                                                             {"origin", position(camera.eye + ray * nearest)}});
                if (result) {
                    e.studio.refreshDraft();
                    e.choose(result.value(), -1);
                    if (e.toolPractice) e.toolPractice->passed(Decal);
                } else
                    e.hint->setText(result.error().message);
            }
            return;
        }
        const bool painted = renderStyle() != RenderStyle::Wireframe && !lastPixels.isEmpty();
        const float wireTolerance = renderStyle() == RenderStyle::Wireframe
            ? 1.5f / ((lastPixels.isEmpty() ? width() : lastPixels.width()) * camera.focalRatio) : 0.f;
        int paintedPoint = -1;
        if (painted && !e.scene.points.isEmpty()) {
            // Mouse events can precede a queued paint. Never combine a brush ray
            // from the new camera with point IDs from the previous view or map.
            const auto sizeNow = e.supersample ? frameSize()*2 : frameSize();
            const bool current = pickFrame && lastPixels == sizeNow &&
                pickFrame->camera.eye == camera.eye && pickFrame->camera.yaw == camera.yaw &&
                pickFrame->camera.pitch == camera.pitch && pickFrame->camera.focalRatio == camera.focalRatio &&
                pickFrame->camera.farClip == camera.farClip && pickFrame->style == renderStyle() &&
                pickFrame->hiddenGroups == e.viewportHiddenGroups() &&
                pickFrame->scene.brushes.isSharedWith(e.scene.brushes) &&
                pickFrame->scene.points.isSharedWith(e.scene.points) &&
                pickFrame->textures.isSharedWith(e.materials->renderImages());
            const bool freshSample = !current && walkGpu && walkGpu->isVulkan() &&
                e.tool->currentIndex() == Select && !e.placing() && !e.pendingShape && !e.shapePreview;
            const auto pixels = freshSample ? sizeNow : lastPixels;
            const QPoint at(int(pixel.x() * pixels.width() / width()), int(pixel.y() * pixels.height() / height()));
            std::optional<int> id;
            if (freshSample) {
                auto active = sceneCamera();
                if (!e.surfacePreview.empty()) active.surfacePreview = &e.surfacePreview;
                id = pickMapPoint(e.scene, active, pixels, at, e.materials->renderImages(),
                                  e.viewportHiddenGroups(),renderStyle(),{},{},&pickIndex);
            } else if (current && markerIndex.misses(*pickFrame,pixels,at)) {
                id=-1;
                missedAllMarkers=true;
            } else if (pickFrame && pickFrame->pointIds.valid(at))
                id = int(pickFrame->pointIds.pixel(at)) - 1;
            if (id) paintedPoint = *id;
            else if (pickFrame) {
                auto camera = pickFrame->camera;
                camera.surfacePreview = pickFrame->surfaces.empty() ? nullptr : &pickFrame->surfaces;
                paintedPoint = pickMapPoint(pickFrame->scene, camera, lastPixels, at, pickFrame->textures,
                    pickFrame->hiddenGroups, pickFrame->style, pickFrame->moved, pickFrame->offset, &pickIndex);
            }
        }
        if (traceInteraction) idMs = pickClock.nsecsElapsed()/1.e6 - lastPickMs;
        ModelPickRay modelRay(camera.eye,ray,camera.modelSeconds,wireTolerance);
        if (!missedAllMarkers) for (const auto& p : e.brushScene().points) {
            if (p.entity == paintedPoint) { entity = p.entity; brush = -1; break; }
            if(e.entityOpacity && p.renderMode && !p.renderAmount) continue;
            const auto delta = p.position - camera.eye;
            const float z = QVector3D::dotProduct(delta, forward);
            const auto* model = e.models.get(p.entity);
            const bool drawnModel = model && (!e.modelDistance || delta.length() <= e.modelDistance);
            const auto* sprite = e.models.sprite(p.entity);
            if (!drawnModel && !sprite) {
                if (painted) continue; // A visible cube was already identified by its rendered pixel.
                const auto* box = e.models.marker(p.entity);
                const auto offset = delta + (box ? box->center : QVector3D{});
                float enter = -std::numeric_limits<float>::infinity(), leave = nearest;
                for (int axis = 0; axis < 3; ++axis) {
                    const auto half = box ? box->half[axis] : pointCubeHalfSize;
                    if (std::abs(ray[axis]) < 1e-7f) {
                        if (std::abs(offset[axis]) > half) { leave = -1; break; }
                        continue;
                    }
                    const float a = (offset[axis] - half) / ray[axis];
                    const float b = (offset[axis] + half) / ray[axis];
                    enter = std::max(enter, std::min(a, b));
                    leave = std::min(leave, std::max(a, b));
                }
                if (enter >= 1 && enter <= leave) { entity = p.entity; brush = -1; nearest = enter; }
                continue;
            }
            if (drawnModel) {
                if (!painted && (!camera.spatialCulling || modelRay.intersects(*model,nearest))) {
                    const float hit = model->hitDistance(camera.eye,ray,nearest,camera.modelSeconds,wireTolerance);
                    if (hit<nearest) { entity=p.entity; brush=-1; nearest=hit; continue; }
                }
                if (e.preciseModels) continue;
            }
            if (z < 1 || z >= nearest)
                continue;
            const QPointF screenPoint(width() * 0.5 + QVector3D::dotProduct(delta, right) * lens / z,
                                      height() * 0.5 - QVector3D::dotProduct(delta, up) * lens / z);
            if (sprite) {
                if (!painted) {
                    const auto& frame = sprite->asset->frames[sprite->frameAt(camera.spriteSeconds)];
                    const auto unit = lens/z * sprite->scale;
                    const QRectF rect(screenPoint + QPointF(frame.origin.x(), -frame.origin.y()) * unit,
                                      QSizeF(frame.size) * unit);
                    if (rect.adjusted(-1,-1,1,1).contains(pixel)) { entity = p.entity; brush = -1; nearest = z; }
                }
                continue;
            }
            if ((screenPoint - pixel).manhattanLength() <= std::clamp(5 * lens / z, 2.f, 14.f)) {
                entity = p.entity;
                brush = -1;
                nearest = z;
            }
        }
        if (action == PickAction::Measure) {
            measureHit({entity, brush},pixel);
            return;
        }
        flushCoach();
        const QScopedValueRollback picking(inPerspectivePick, mode == Select && action != PickAction::ContextMenu);
        if (action==PickAction::Cycle && brush>=0 && !e.doorLink &&
            cycleCoincident(*pickedSolid,*pickedSurface,indexed)) return;
        if (action == PickAction::ContextMenu) {
            if (entity >= 0) e.selectHit(entity, brush, false, true);
        } else if (mode == Select || ((mode == Vertex || mode == ClipBrush) && modifiers.testFlag(Qt::ControlModifier)))
            e.selectHit(entity, brush, modifiers.testFlag(Qt::ControlModifier), action == PickAction::SelectForDrag);
        else
            e.choose(entity, brush);
        const auto* draggedModel = e.models.get(entity);
        if (action == PickAction::SelectForDrag && brush < 0 && (!painted || paintedPoint == entity) &&
            (draggedModel || e.models.sprite(entity))) {
            beginPointDrag(entity);
            if (!moveSelection) return;
            // Keep the grabbed surface at its original camera depth even when the model origin is offset.
            const auto offset = dragAnchor - camera.eye;
            dragDepth = QVector3D::dotProduct(offset, forward);
            if (draggedModel && (!e.modelDistance || offset.length() <= e.modelDistance)) {
                const float miss = std::numeric_limits<float>::max();
                const float hit = draggedModel->hitDistance(camera.eye, ray, miss, camera.modelSeconds, wireTolerance);
                if (hit < miss) dragDepth = hit;
            }
        }
    }
    struct VertexMesh {
        struct Group {
            QVector3D low, high;
            QList<MeshHandle> markers;
            QPair<int,int> key;
            qsizetype sourceIndex;
        };
        struct Motion {
            QList<QVector3D> handles;
            QList<qsizetype> active;
            BrushKeys affected;
            bool rigid{};
        };
        Motion motion;
        QList<SceneBrush> source;
        BrushKeys selection;
        QList<Group> groups;
        // Fractional pixel phases are cached lazily, separately for each
        // simultaneous writer. Serial drawing reuses the first cache.
        std::array<VertexStamps,8> stamps;
        bool coversAllCorners(const QList<QVector3D>& handles) const {
            // A full marquee normally lists the corners in brush order.
            // A rebuilt face can start at a different corner, so check the
            // small block as a set. Shared corners fall back to VertexLookup.
            if (groups.size()<512 || groups.size()!=selection.size() || handles.size()<groups.size()*4)
                return false;
            qsizetype begin = 0;
            for (const auto& group : groups) {
                const auto first = group.markers.cbegin();
                const auto last = std::find_if(first,group.markers.cend(),[](const auto& h) { return h.edge(); });
                const auto count = last-first;
                if (!count || count>16 || begin+count>handles.size()) return false;
                const auto* block = handles.constData()+begin;
                for (auto it=first;it!=last;++it)
                    if (std::find(block,block+count,it->a)==block+count) return false;
                begin += count;
            }
            return begin==handles.size();
        }
        const Motion& classify(const QList<QVector3D>& handles) {
            if (motion.handles.isSharedWith(handles)) return motion;
            motion = {};
            motion.handles = handles;
            if (handles.isEmpty()) return motion;
            if (coversAllCorners(handles)) {
                motion.rigid = true;
                motion.affected = selection;
                motion.active.reserve(groups.size());
                for (qsizetype i=0;i<groups.size();++i) motion.active.append(i);
                return motion;
            }
            const VertexLookup selected(handles);
            motion.rigid = true;
            for (qsizetype i=0;i<groups.size();++i) {
                const auto& group = groups.at(i);
                bool any = false, all = true;
                // meshHandles puts all corners before the first edge. The
                // edit tolerance is slightly smaller than the pick radius.
                for (const auto& h : group.markers) {
                    if (h.edge()) break;
                    if (all && selected.contains(h.a,[](auto a,auto b) {
                        return (a-b).lengthSquared()<=.008f*.008f;
                    })) {
                        any = true;
                    } else {
                        all = false;
                        any |= selected.contains(h.a,nearVertex);
                    }
                    if (any && !all) break;
                }
                if (!any) continue;
                motion.active.append(i);
                motion.affected.insert(group.key);
                motion.rigid &= all;
            }
            return motion;
        }
    };
    std::optional<VertexMesh> vertexMesh;
    VertexMesh& vertexGeometry() const {
        // Like direction guides, all panes share one immutable world-space mesh.
        // Reading a non-const QList here would detach it from the grid and Vulkan caches.
        auto& mesh = e.views.first()->vertexMesh;
        QList<qsizetype> changed;
        if (mesh && !mesh->source.isSharedWith(e.scene.brushes) && mesh->selection==e.solids &&
            mesh->source.size()==e.scene.brushes.size()) {
            // A local edit preserves brush order. Reuse only the meshes that
            // the scene builder verified against the new document bytes.
            qsizetype group = 0;
            for (qsizetype i=0;i<mesh->source.size();++i) {
                const auto& old = mesh->source.at(i);
                const auto& solid = e.scene.brushes.at(i);
                if (old.entity!=solid.entity || old.index!=solid.index) {
                    group = -1;
                    break;
                }
                if (!mesh->selection.contains({solid.entity,solid.index})) continue;
                if (!old.faces.isSharedWith(solid.faces)) changed.append(group);
                ++group;
            }
            if (group==mesh->groups.size()) {
                mesh->source = e.scene.brushes;
                mesh->motion = {};
            }
        }
        if (!mesh || !mesh->source.isSharedWith(e.scene.brushes) || mesh->selection!=e.solids) {
            changed.clear();
            auto& next = mesh.emplace();
            next.source = e.scene.brushes;
            next.selection = e.solids;
            next.groups.reserve(e.solids.size());
            for (const auto& solid : std::as_const(next.source))
                if (next.selection.contains({solid.entity,solid.index})) {
                    changed.append(next.groups.size());
                    next.groups.append({solid.low,solid.high,{},{solid.entity,solid.index},
                                        &solid-next.source.constData()});
                }
        }
        if (!changed.isEmpty()) {
            // Allocate before dispatch. Workers fill disjoint groups and
            // never detach a shared scene or access a widget.
            auto* output = mesh->groups.data();
            const auto* source = mesh->source.constData();
            const auto* indices = changed.constData();
            prepareBrushBatch(changed.size(),[=](qsizetype begin,qsizetype end,int) -> Result<bool> {
                for (auto i=begin;i<end;++i) {
                    auto& group = output[indices[i]];
                    const auto& solid = source[group.sourceIndex];
                    group.low = solid.low;
                    group.high = solid.high;
                    group.markers = meshHandles(solid);
                }
                return true;
            });
        }
        return *mesh;
    }
    struct VertexOptions {
        bool strict, weld, uvLock, merge;
        bool operator==(const VertexOptions&) const = default;
    };
    VertexOptions vertexOptions() const {
        return {e.strictVertices,e.weldVertices,e.vertexUvLock,e.mergeCoplanar};
    }
    struct VertexPreparation {
        std::shared_ptr<MapDraft> draft;
        BrushScene source, prepared;
        BrushKeys moving;
        QVector3D delta;
        VertexOptions options;
        std::atomic_bool cancelled{};

        Result<bool> run() {
            return BrushReshape::commitVertexTranslation(*draft,source,moving,delta,
                options.strict,options.weld,options.uvLock,options.merge,prepared,&cancelled);
        }
    };
    std::shared_ptr<VertexPreparation> vertexPreparation;
    QFuture<Result<bool>> vertexResult;
    void cancelVertexPreparation() {
        vertexSettle.stop();
        if (!vertexPreparation) return;
        vertexPreparation->cancelled.store(true,std::memory_order_relaxed);
        // A completed but superseded mesh can own thousands of polygons.
        // Drop the last reference away from the mouse handler.
        if (vertexResult.isFinished())
            selectionEditPool()->start([old=std::move(vertexPreparation)] {});
        else vertexPreparation.reset();
        vertexResult = {};
    }
    void startVertexPreparation(const BrushKeys& moving, QVector3D delta) {
        auto* draft = e.studio.activeDraft();
        if (!draft || draft->revision()!=gestureRevision || draft->documentId()!=gestureDocument ||
            moving.size()<512 || QThread::idealThreadCount()<6) return;
        // One coordinator outside the global pool. Only immutable input and
        // a private draft cross threads. No widget or live history callback.
        auto job = std::make_shared<VertexPreparation>();
        job->draft = draft->forkForBrushEdit();
        job->source = e.scene;
        job->moving = moving;
        job->delta = delta;
        job->options = vertexOptions();
        vertexPreparation = job;
        vertexResult = QtConcurrent::run(selectionEditPool(),[job] { return job->run(); });
    }
    Result<bool> publishVertexTranslation(MapDraft& draft,const BrushKeys& moving,QVector3D delta,
                                          BrushScene& prepared) {
        if (vertexPreparation && vertexPreparation->delta==delta &&
            vertexPreparation->options==vertexOptions() && vertexPreparation->moving==moving &&
            vertexPreparation->source.brushes.isSharedWith(e.scene.brushes)) {
            auto job = std::move(vertexPreparation);
            const auto checked = vertexResult.takeResult();
            if (!checked || !checked.value()) return checked;
            auto result = draft.commitBrushEdit(gestureRevision,*job->draft);
            if (result && result.value()) prepared = std::move(job->prepared);
            return result;
        }
        cancelVertexPreparation();
        return BrushReshape::commitVertexTranslation(draft,e.scene,moving,delta,
            e.strictVertices,e.weldVertices,e.vertexUvLock,e.mergeCoplanar,prepared);
    }
    bool translateVertexPreview(QVector3D delta, bool releasing) {
        if (e.handles.size()<64 || delta.isNull()) return false;
        auto& mesh = vertexGeometry();
        const auto& motion = mesh.classify(e.handles);
        if (!motion.rigid || motion.active.size()<32) return false;
        // A translation preserves all planes and corners. Derive positions
        // from the immutable source on every step to avoid rounding drift.
        for (auto i : motion.active) {
            const auto& group = mesh.groups.at(i);
            for (int axis=0;axis<3;++axis)
                if (!std::isfinite(delta[axis]) || group.low[axis]+delta[axis]<-32768 ||
                    group.high[axis]+delta[axis]>32768) return false;
        }
        // A final unsampled position goes straight to validation. The
        // existing preview will be replaced before another paint.
        if (releasing && e.shapePreview && !e.pendingShape) return true;
        if (!releasing && motion.affected.size()>=512) vertexSettle.start();
        if (!e.shapePreview || e.pendingShape) {
            e.pendingShape.reset();
            e.shapePreview = e.scene;
            e.hint->setText(uiText("顶点与边预览 · 松开应用，Esc 取消。"));
        }
        // Detach the outer list once. Each selected group owns a distinct
        // output brush, including its lazily detached faces and vertices.
        auto* out = e.shapePreview->brushes.data();
        const auto* groups = mesh.groups.constData();
        const auto* source = mesh.source.constData();
        const auto* active = motion.active.constData();
        const bool lock = e.vertexUvLock;
        const auto translate = [=](qsizetype i) {
            const auto index = groups[i].sourceIndex;
            const auto& original = source[index];
            auto& moved = out[index];
            translateGeometry(moved,original,delta,lock);
        };
        prepareBrushBatch(motion.active.size(),[=](qsizetype begin,qsizetype end,int) -> Result<bool> {
            for (auto i=begin;i<end;++i) translate(active[i]);
            return true;
        });
        e.updateViews();
        return true;
    }
    void stageVertexDrag() {
#ifdef GAMS_QA_TRACE
        QaOperation measure(this,"vertex_reshape");
#endif
        e.showShape(BrushReshape::dragSelection(*e.studio.activeDraft(),e.scene,e.solids,e.handles,
                    e.handleDelta,e.strictVertices,e.weldVertices,e.vertexUvLock,e.mergeCoplanar));
    }
    // Only the handles and wire strokes are cached. The changed surfaces
    // still go through the regular live mesh and Vulkan preview.
    struct VertexDrag {
        QList<QVector3D> handles;
        QList<SceneBrush> source;
        BrushKeys keys, affected;
        QList<qsizetype> active;
        struct Projection {
            View view;
            QSize size;
            QTransform transform;
            QVector3D center, eye;
            float zoom, yaw, pitch, focal, farClip;
            int hidden;
            bool vertices, colors;
            bool operator==(const Projection&) const = default;
        } projection;
        QImage markers, strokes, movingMarkers;
        QPointF movingOrigin;
        QVector3D projectedDelta;
        bool rigid{};
        bool droppedOnNeighbour{};
        bool committed{};
        // When the selection changes on the same projection, the old
        // backdrop excluded these groups. Repair it before compositing.
        std::optional<QList<qsizetype>> repair;

        // An axis-aligned box is uniquely determined by its two extremes.
        // Only reuse its translated marker layer if the committed geometry
        // proves the same displacement for every moving box.
        std::optional<QVector3D> boxTranslation(const VertexDrag& next) const {
            if (!rigid || !next.rigid || movingMarkers.isNull() || active!=next.active ||
                affected!=next.affected || handles.isEmpty() || next.handles.isEmpty()) return {};
            const auto delta = next.handles.first()-handles.first();
            for (qsizetype i=0;i<source.size();++i) {
                const auto& a = source[i];
                if (!affected.contains({a.entity,a.index})) continue;
                const auto& b = next.source[i];
                if (!a.axisAlignedBox || !b.axisAlignedBox ||
                    a.low+delta!=b.low || a.high+delta!=b.high) return {};
            }
            return delta;
        }
        bool unchangedBackdrop(const QList<SceneBrush>& next) const {
            if (source.size()!=next.size()) return false;
            for (qsizetype i=0;i<next.size();++i) {
                const auto& a = source[i];
                const auto& b = next[i];
                if (a.entity!=b.entity || a.index!=b.index || a.displayGroups!=b.displayGroups) return false;
                if (!a.faces.isSharedWith(b.faces) && !affected.contains({a.entity,a.index})) return false;
            }
            return true;
        }
    };
    std::optional<VertexDrag> vertexDrag;
    void prepareVertexDrag(QPainter& p) {
        const auto& handles = e.handles.isEmpty() ? e.selectedVertices : e.handles;
        if (walking || e.solids.size()<denseOutlineThreshold ||
            e.tool->currentIndex()!=Vertex || p.testRenderHint(QPainter::Antialiasing)) {
            vertexDrag.reset();
            return;
        }
        auto transform = p.deviceTransform();
        // Layers are pane-local. Only the subpixel phase matters when a
        // backing-store paint and a QWidget grab use different origins.
        if (transform.type()<=QTransform::TxScale)
            transform.setMatrix(transform.m11(),0,0,0,transform.m22(),0,
                transform.dx()-std::floor(transform.dx()),transform.dy()-std::floor(transform.dy()),1);
        const VertexDrag::Projection projection{kind,size(),transform,gridCenter,camera.eye,scale,
            camera.yaw,camera.pitch,camera.focalRatio,camera.farClip,e.viewportHiddenGroups(),e.drawVertices,e.groupColors};
        const bool sameView = vertexDrag && vertexDrag->keys==e.solids && vertexDrag->projection==projection;
        if (sameView && (!vertexDrag->droppedOnNeighbour || e.handles.isEmpty()) &&
            vertexDrag->handles.isSharedWith(handles) &&
            vertexDrag->source.isSharedWith(e.scene.brushes)) return;
        // Release installs the moved points and a new revision. Check every
        // other brush and the final hit set (a weld can add another brush).
        const bool reuse = sameView && !handles.isEmpty() && e.handles.isEmpty() && e.studio.activeDraft() &&
            e.studio.activeDraft()->revisionReason()=="reshape_selection" &&
            !vertexDrag->source.isSharedWith(e.scene.brushes) && vertexDrag->unchangedBackdrop(e.scene.brushes);
        auto previous = std::move(vertexDrag);
        auto& cache = vertexDrag.emplace();
        cache.projection = projection;
        cache.handles = handles;
        cache.source = e.scene.brushes;
        cache.keys = e.solids;
        const auto& motion = vertexGeometry().classify(handles);
        cache.active = motion.active;
        cache.affected = motion.affected;
        cache.rigid = motion.rigid;
        if (sameView && previous->source.isSharedWith(cache.source) && !previous->droppedOnNeighbour &&
            !previous->repair && !previous->markers.isNull() &&
            previous->active.size()+cache.active.size()<=64) {
            cache.markers = std::move(previous->markers);
            cache.repair = std::move(previous->active);
        } else if (reuse && !previous->repair && cache.affected.contains(previous->affected)) {
            // A newly coincident neighbour hasn't moved yet. Its old outline
            // is still correct under the red point, but must leave the fixed
            // layer if another drag begins here.
            cache.committed = true;
            cache.droppedOnNeighbour = cache.affected.size()!=previous->affected.size();
            cache.markers = std::move(previous->markers);
            cache.strokes = std::move(previous->strokes);
            if (const auto offset = previous->boxTranslation(cache)) {
                if (kind!=Perspective) {
                    cache.movingOrigin = previous->movingOrigin-(screen(*offset)-screen(QVector3D{}));
                    cache.movingMarkers = std::move(previous->movingMarkers);
                } else if (previous->projectedDelta==*offset) {
                    // A perspective overlay is reusable only at the exact
                    // position already projected, never as a shifted image.
                    cache.movingMarkers = std::move(previous->movingMarkers);
                }
            }
        }
    }
    bool outsideGrid(const VertexMesh::Group& group, const QRectF& area) const {
        if (kind==Perspective) return false;
        const auto lo = screen(group.low), hi = screen(group.high);
        return hi.x()<area.left() || lo.x()>area.right() || lo.y()<area.top() || hi.y()>area.bottom();
    }
    auto handleProjection() const {
        const auto f = camera.forward(), r = camera.right(), up = QVector3D::crossProduct(r, f);
        const auto viewport = size();
        return [grid=gridProjection(),f,r,up,viewport,perspective=kind==Perspective,eye=camera.eye,
                farClip=camera.farClip,focal=camera.focalRatio](QVector3D point) -> std::optional<QPointF> {
            if (!perspective) return grid(point);
            const auto v = point - eye;
            const float depth = QVector3D::dotProduct(v, f);
            if (depth < 1 || (farClip > 0 && depth > farClip)) return {};
            const float scaleAtPoint = viewport.width() * focal / depth;
            return QPointF(viewport.width() * 0.5 + QVector3D::dotProduct(v, r) * scaleAtPoint,
                           viewport.height() * 0.5 - QVector3D::dotProduct(v, up) * scaleAtPoint);
        };
    }
    void drawVertexHandles(QPainter& p) {
        const auto& selection = e.handles.isEmpty() ? e.selectedVertices : e.handles;
        auto& mesh = vertexGeometry();
        const auto& motion = mesh.classify(selection);
        const VertexLookup vertices(motion.rigid ? QList<QVector3D>{} : selection);
        const auto& groups = mesh.groups;
        const auto visible = QRectF(rect()).adjusted(-5,-5,5,5);
        const QPen edge(QColor(221,221,221)), border(QColor(51,46,38));
        const std::array<QColor,3> colors{Qt::white,QColor(255,219,73),QColor(246,84,82)};
        struct Overlay {
            QImage image;
            std::optional<WireRaster> lines, squares;
            QVarLengthArray<QLineF,32> strokes;
            QList<QPointF> selected;
            size_t lane{};
        };
        Overlay main;
        auto& layer = main.image;
        auto& selected = main.selected;
        const bool perspective = kind==Perspective;
        const auto viewport = size();
        const auto delta = e.handleDelta;
        const auto transform = p.deviceTransform();
        const auto ratio = transform.m11();
        const bool dense = groups.size()>=denseOutlineThreshold && !p.testRenderHint(QPainter::Antialiasing);
        const bool scaled = transform.type()==QTransform::TxScale && ratio==transform.m22() &&
                            VertexStamps::supports(ratio);
        // Allow a full stamp for handles straddling a pane edge. Clip once
        // when compositing instead of starting a Qt painter for each one.
        const int margin = scaled ? qCeil(10*ratio)+2 : 0;
        QPointF offset;
        if (dense && (scaled || transform.type()<=QTransform::TxTranslate) &&
            width()*ratio+2*margin<=32766 && height()*ratio+2*margin<=32766) {
            // Keep the layer aligned to physical pixels even when the pane starts
            // at a fractional device coordinate on the window backing store.
            offset = {margin+transform.dx()-std::floor(transform.dx()),margin+transform.dy()-std::floor(transform.dy())};
            layer = QImage(qCeil(width()*ratio+offset.x())+margin,qCeil(height()*ratio+offset.y())+margin,
                           QImage::Format_ARGB32_Premultiplied);
            if (!layer.isNull()) {
                layer.setDevicePixelRatio(ratio);
                layer.fill(Qt::transparent);
                if (!scaled) {
                    main.lines.emplace(layer,edge.color().rgba());
                    main.squares.emplace(layer,border.color().rgba());
                }
            }
        }
        const auto project = handleProjection();
        const bool moving = !delta.isNull();
        p.save();
        p.setPen(border);
        auto marker = [&](Overlay& out, QPointF xy, int color) {
            if (!out.image.isNull()) {
                const auto point = xy*ratio+offset;
                if (out.squares ? out.squares->handle(point,colors[color].rgba())
                                : mesh.stamps[out.lane].draw(out.image,point,border.color().rgba(),colors[color].rgba())) return;
                QPainter clipped(&out.image);
                clipped.translate(offset/ratio);
                clipped.setPen(border);
                clipped.setBrush(colors[color]);
                clipped.drawRect(QRectF(xy-QPointF(3.5,3.5),QSizeF(7,7)));
            } else {
                p.setBrush(colors[color]);
                p.drawRect(QRectF(xy-QPointF(3.5,3.5),QSizeF(7,7)));
            }
        };
        selected.reserve(motion.active.size()*20);
        const auto drawGroup = [&](Overlay& out, const VertexMesh::Group& group, bool active) {
            auto& strokes = out.strokes;
            if (!perspective && (!active || !moving)) {
                const auto lo = *project(group.low), hi = *project(group.high);
                if (hi.x()<visible.left() || lo.x()>visible.right() ||
                    lo.y()<visible.top() || hi.y()>visible.bottom()) return;
            }
            const bool whole = active && motion.rigid;
            // Each box has 24 edge endpoints but only eight distinct corners.
            // Project them once. A clipped endpoint must stay clipped, even
            // when the edge midpoint is visible.
            std::array<std::optional<QPointF>,16> corners;
            int count = 0;
            if (!active && perspective) {
                for (const auto& h : group.markers) {
                    if (h.start!=255 || count==int(corners.size())) break;
                    corners[count++] = project(h.a);
                }
            }
            strokes.clear();
            for (const auto& h : group.markers) {
                if (!h.edge()) continue;
                const auto a = h.start<count ? corners[h.start] :
                    project(active && moving && (whole || vertices.contains(h.a,nearVertex)) ? h.a+delta : h.a);
                const auto b = h.end<count ? corners[h.end] :
                    project(active && moving && (whole || vertices.contains(h.b,nearVertex)) ? h.b+delta : h.b);
                if (!a || !b) continue;
                if (!out.image.isNull()) {
                    if ((a->x()<-2 && b->x()<-2) || (a->x()>viewport.width()+2 && b->x()>viewport.width()+2) ||
                        (a->y()<-2 && b->y()<-2) || (a->y()>viewport.height()+2 && b->y()>viewport.height()+2)) continue;
                    // A five-unit segment is fully under its opaque endpoint
                    // squares. In 2D its midpoint divides a ten-unit edge in half.
                    const auto span = std::max(std::abs(a->x()-b->x()),std::abs(a->y()-b->y()));
                    if ((scaled || whole) && span<=(perspective ? 5. : 10.)) continue;
                    // An unclipped 8x8 opaque stamp covers at least three
                    // pixels on each side of its centre. Skip a short edge
                    // only when both endpoint stamps are guaranteed to fit.
                    if (!active && out.squares && span<=5. &&
                        a->x()>=5 && b->x()>=5 && a->y()>=5 && b->y()>=5 &&
                        a->x()<viewport.width()-5 && b->x()<viewport.width()-5 &&
                        a->y()<viewport.height()-5 && b->y()<viewport.height()-5) continue;
                    if (out.lines && (*a==*b || out.lines->line(*a+offset,*b+offset))) continue;
                }
                strokes.append(QLineF(*a,*b));
            }
            if (!strokes.isEmpty()) {
                if (out.image.isNull()) {
                    p.setPen(edge);
                    p.drawLines(strokes.constData(),int(strokes.size()));
                    p.setPen(border);
                } else {
                    QPainter clipped(&out.image);
                    clipped.translate(offset/ratio);
                    clipped.setPen(edge);
                    clipped.drawLines(strokes.constData(),int(strokes.size()));
                }
            }
            for (auto it=group.markers.crbegin(); it!=group.markers.crend(); ++it) {
                const bool a = whole || (active && !selection.isEmpty() && vertices.contains(it->a,nearVertex));
                const bool b = whole || (active && !selection.isEmpty() && vertices.contains(it->b,nearVertex));
                const auto index = &*it-group.markers.constData();
                const auto xy = index<count ? corners[index] :
                    project(it->center() + ((int(a)+int(b))*0.5f)*delta);
                if (!xy || !visible.contains(*xy)) continue;
                if (a && b) out.selected.append(*xy);
                else marker(out,*xy,it->edge() ? 1 : 0);
            }
        };
        if (vertexDrag && !layer.isNull()) {
            auto& cache = *vertexDrag;
            if (cache.repair && cache.markers.size()!=layer.size()) {
                cache.markers = {};
                cache.repair.reset();
            }
            if (cache.repair) {
                // Only the old and new active brushes enter or leave the
                // fixed layer. Include their neighbours in original paint
                // order, but replace pixels only inside the damaged area.
                // In perspective a midpoint can survive a depth clip even
                // when neither end does, so include every projected handle.
                const auto footprint = [&](qsizetype i) {
                    const auto& group = groups[i];
                    QRectF bounds;
                    if (kind!=Perspective) {
                        bounds = QRectF(screen(group.low),screen(group.high)).normalized().adjusted(-6,-6,6,6);
                    } else {
                        for (const auto& h : group.markers)
                            if (const auto xy = project(h.center()))
                                bounds |= QRectF(*xy-QPointF(6,6),QSizeF(12,12));
                    }
                    bounds &= visible;
                    if (bounds.isEmpty()) return QRect{};
                    return QRectF(bounds.topLeft()*ratio+offset,bounds.size()*ratio)
                        .toAlignedRect().intersected(layer.rect());
                };
                QRect dirty;
                for (auto i : std::as_const(*cache.repair)) dirty |= footprint(i);
                for (auto i : std::as_const(cache.active)) dirty |= footprint(i);
                cache.repair.reset();
                if (!dirty.isEmpty()) {
                    for (qsizetype i=0;i<groups.size();++i)
                        if (footprint(i).intersects(dirty) && !cache.affected.contains(groups[i].key))
                            drawGroup(main,groups[i],false);
                    for (int y=dirty.top();y<=dirty.bottom();++y)
                        std::copy_n(layer.constScanLine(y)+4*dirty.x(),4*dirty.width(),
                                    cache.markers.scanLine(y)+4*dirty.x());
                    layer.fill(Qt::transparent);
                }
            }
            if (cache.markers.isNull()) {
                // Split only the fixed, opaque overlay. Keep groups
                // contiguous so later brushes still cover earlier handles.
                const auto& excluded = std::as_const(cache.affected);
                const auto lanes = groups.size()-cache.active.size()>=2048
                    ? std::min<qint64>({qint64(mesh.stamps.size()),QThreadPool::globalInstance()->maxThreadCount(),
                                        groups.size()/1024,(16ll<<20)/layer.sizeInBytes()}) : 0;
                std::vector<Overlay> parts(lanes>=2 ? lanes : 0);
                for (auto& part : parts) {
                    part.image = QImage(layer.size(),layer.format());
                    if (part.image.isNull()) {
                        parts.clear();
                        break;
                    }
                }
                if (parts.empty()) {
                    for (const auto& group : groups)
                        if (!cache.affected.contains(group.key)) drawGroup(main,group,false);
                } else {
                    QtConcurrent::blockingMap(parts,[&](Overlay& part) {
                        const auto i = &part-parts.data();
                        part.lane = size_t(i);
                        part.image.setDevicePixelRatio(ratio);
                        part.image.fill(Qt::transparent);
                        if (!scaled) {
                            part.lines.emplace(part.image,edge.color().rgba());
                            part.squares.emplace(part.image,border.color().rgba());
                        }
                        for (auto j=groups.size()*i/lanes;j<groups.size()*(i+1)/lanes;++j)
                            if (excluded.isEmpty() || !excluded.contains(groups[j].key)) drawGroup(part,groups[j],false);
                    });
                    QPainter composite(&layer);
                    for (const auto& part : parts) composite.drawImage(QPoint(),part.image);
                }
                if (cache.active.isEmpty()) {
                    cache.markers = std::move(layer);
                    p.drawImage(-offset/ratio,cache.markers);
                    p.restore();
                    return;
                }
                cache.markers = layer.copy();
                if (!cache.markers.isNull()) layer.fill(Qt::transparent);
            }
            p.drawImage(-offset/ratio,cache.markers);
            if (motion.rigid && !cache.movingMarkers.isNull() &&
                (kind!=Perspective || cache.projectedDelta==e.handleDelta)) {
                const auto shift = kind==Perspective ? QPointF{} : screen(e.handleDelta)-cache.movingOrigin;
                p.drawImage(shift-offset/ratio,cache.movingMarkers);
                p.restore();
                return;
            }
            for (auto i : std::as_const(cache.active)) drawGroup(main,groups[i],true);
        } else {
            for (const auto& group : groups)
                drawGroup(main,group,!motion.rigid || motion.affected.contains(group.key));
        }
        const bool combined = !layer.isNull() && VertexStamps::drawSelection(
            layer,offset,selected,border.color().rgba(),colors[2].rgba());
        if (!combined)
            for (auto xy : std::as_const(selected)) marker(main,xy,2);
        if (!layer.isNull()) p.drawImage(-offset/ratio,layer);
        if (!combined && selected.size()>1) {
            // Another selected outline must never cover a selected centre.
            p.setPen(QPen(colors[2],4,Qt::SolidLine,Qt::SquareCap));
            p.drawPoints(selected.constData(),int(selected.size()));
        }
        if (combined && vertexDrag && motion.rigid &&
            !vertexDrag->markers.isNull() && !vertexDrag->droppedOnNeighbour) {
            // Orthographic motion is a screen translation. Cache only when
            // the entire moving layer fits, so nothing is lost on re-entry.
            const auto safe = QRectF(rect()).adjusted(5,5,-5,-5);
            if (kind==Perspective) {
                vertexDrag->projectedDelta = e.handleDelta;
                vertexDrag->movingMarkers = std::move(layer);
            } else if (std::all_of(motion.active.cbegin(),motion.active.cend(),[&](auto i) {
                const auto& group = groups[i];
                return safe.contains(screen(group.low+e.handleDelta)) &&
                       safe.contains(screen(group.high+e.handleDelta));
            })) {
                vertexDrag->movingMarkers = std::move(layer);
                vertexDrag->movingOrigin = screen(e.handleDelta);
            }
        }
        p.restore();
    }
    std::optional<QPointF> handleScreen(QVector3D point) const {
        if (kind!=Perspective) return screen(point);
        return handleProjection()(point);
    }
    std::shared_ptr<const PointLinkSet> pointLinkData;
    // Keep the destination visible while the exact wires and Vulkan frame
    // are rebuilt. Once committed, hit tests use the validated meshes.
    std::shared_ptr<const PointLinkSet> clickSource;
    QPointer<QFutureWatcherBase> rebuilding;
    std::optional<pointLink::Layer> linkDestination;
    QImage movedLinkMask, fixedLinkMask;
    PointLinkProjection linkProjection() const {
        return {size(),devicePixelRatioF(),horizontal(),vertical(),scale,
            gridCenter,camera.eye,camera.yaw,camera.pitch,camera.focalRatio,camera.farClip,kind==Perspective,e.entityOpacity};
    }
    void clearDestination() {
        linkDestination.reset();
        movedLinkMask={};
        fixedLinkMask={};
        rebuilding.clear();
    }
    bool showDestination(const BrushScene& shown,const BrushKeys& markedKeys) {
        if (!linkDestination) return false;
        const auto projection=linkProjection();
        const bool checking=e.pendingSelection && rebuilding==e.pendingSelection.data();
        if (!rebuilding || walking || &shown!=&e.scene || (e.pendingSelection && !checking) || e.placing() ||
            e.pointLinkButton->isChecked() || e.tool->currentIndex()!=Select ||
            (checking ? e.selectionDelta!=linkDestination->delta : !e.selectionDelta.isNull()) ||
            markedKeys!=linkDestination->data->keys ||
            e.viewportHiddenGroups()!=linkDestination->data->hidden ||
            (kind==Perspective && linkDestination->view!=projection)) {
            linkDestination.reset();
            return false;
        }
        if (linkDestination->view!=projection) {
            linkDestination->view=projection;
            movedLinkMask={};
        }
        if (movedLinkMask.isNull()) {
            auto layer=*linkDestination;
            const double pixels=double(projection.size.width())*projection.size.height();
            if (pixels<=0) return false;
            layer.view.ratio=std::min(projection.ratio,std::sqrt((4.*1024*1024)/pixels));
            movedLinkMask=layer.overview();
            if (kind!=Perspective) {
                auto rest=layer;
                rest.kind=pointLink::Kind::Target;
                rest.delta={};
                fixedLinkMask=rest.overview(qRgb(149,186,202));
            }
        }
        return !movedLinkMask.isNull();
    }
    // A settled target may be inspected for some time before confirmation.
    // Keep the prospective revision and its four views completely private.
    // At most one such job runs, even when another target replaces it.
    struct LinkPreparation {
        QUuid document;
        quint64 revision;
        bool lock;
        QVector3D delta;
        std::shared_ptr<const PointLinkSet> source;
        std::shared_ptr<MapDraft> draft;
        std::shared_ptr<MapEditor::SelectionRefresh> refresh;
        QFuture<PreparedSelection> future;
    };
    std::shared_ptr<LinkPreparation> pendingLink, confirmingLink;
    QTimer settleLink;
    void discardLink() {
        settleLink.stop();
        if (!pendingLink) return;
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("alignment discard finished=%d",int(pendingLink->future.isFinished()));
        pendingLink->future.cancel();
        if (pendingLink->future.isFinished()) pendingLink->refresh->drawing.cancel();
        selectionEditPool()->start([old=std::move(pendingLink)] {});
    }
    void prepareLink() {
        auto* live=e.studio.activeDraft();
        if (!live || !e.pointLinkButton->isChecked() || !e.pointLinkHover || !e.pointLinkSource ||
            *e.pointLinkHover==*e.pointLinkSource || e.pendingSelection || e.solids.size()<32768 ||
            !e.regionPoints.isEmpty() || !e.hiddenBrushes.isEmpty() || !e.hiddenEntities.isEmpty() ||
            !e.isolatedGroup.isEmpty() || e.problemSolo || e.cordonEnabled || !e.layers.memberships.isEmpty() ||
            live->document().entities().size()!=1 || live->firstValue(live->entityIdAt(0),"classname")!="worldspawn" ||
            e.scene.omitted || e.scene.brushes.size()!=live->document().entities().first().brushes.size() ||
            live->document().originalBytes().size()>128*1024*1024) return;
        auto job=std::make_shared<LinkPreparation>();
        job->document=live->documentId();
        job->revision=live->revision();
        job->delta=*e.pointLinkHover-*e.pointLinkSource;
        job->lock=e.textureMoveLock;
        job->source=linkSet();
        job->draft=live->forkForBrushEdit();
        job->refresh=std::make_shared<MapEditor::SelectionRefresh>();
        auto& refresh=*job->refresh;
        refresh.layers=e.layers;
        refresh.cache=std::make_shared<BrushMeshCache>(e.meshCache);
        refresh.keys=e.solids;
        for (auto* pane : e.workspace->allViews())
            static_cast<MapViewport*>(pane)->captureSelectionView(refresh);
        struct PreparePool final : QThreadPool {
            PreparePool() { setMaxThreadCount(1); setThreadPriority(QThread::LowPriority); }
        };
        static PreparePool pool;
        job->future=QtConcurrent::run(static_cast<QThreadPool*>(&pool),[draft=job->draft,views=job->refresh,scene=e.scene,
                source=job->source,delta=job->delta,lock=job->lock,h=e.activePlaneH,v=e.activePlaneV](QPromise<PreparedSelection>& task) {
            if (task.isCanceled()) return;
            BrushScene geometry;
            auto result=BrushSelection::transform(*draft,scene,views->keys,delta,h,v,0,lock,&geometry);
            if (task.isCanceled()) return;
            if (!result) {
                task.addResult(PreparedSelection{result.error(),{}});
                return;
            }
            if (geometry.brushes.isEmpty()) geometry=BrushScene::build(*draft,nullptr,views->cache.get());
            views->layers=EditorLayers::read(*draft,&views->layers);
            views->world=!geometry.omitted && geometry.entityLabels.isEmpty() && geometry.points.isEmpty() &&
                         views->layers.memberships.isEmpty();
            if (task.isCanceled()) return;
            if (views->world && views->frame && !source->hidden)
                views->prepareDestination(geometry,*draft,source,&pool);
            else views->render(geometry,*draft,true,false,task);
            if (task.isCanceled()) {
                views->drawing.cancel();
                return;
            }
            PastedSelection moved;
            moved.brushes=views->keys;
            task.addResult(PreparedSelection{std::move(moved),std::move(geometry)});
        });
        pendingLink=std::move(job);
    }
    pointLink::Preview linkMarkers,linkSurface;
    const std::shared_ptr<const PointLinkSet>& linkSet() const {
        auto& parts=e.views.first()->pointLinkData;
        if (!parts || !parts->brushes.isSharedWith(e.scene.brushes) ||
            parts->hidden!=e.viewportHiddenGroups() || parts->keys!=e.solids)
            parts=std::make_shared<PointLinkSet>(e.scene.brushes,e.solids,e.viewportHiddenGroups());
        return parts;
    }
    void drawPointLink(QPainter& p) {
        const auto project = handleProjection();
        const auto& source = e.pointLinkSource;
        const auto& hover = e.pointLinkHover;
        using namespace pointLink;
        const auto& parts=linkSet();
        const auto projection=linkProjection();
        const auto color = source ? green : blue;
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        // Project translated faces without changing the scene used for picking or undo.
        if (source && hover && *source != *hover) {
            const auto delta = *hover - *source;
            linkSurface.paint(this,p,{parts,projection,Kind::Move,delta});
            p.setPen(QPen(green,1.5));
            p.setBrush(QColor(84,239,154,38));
            if (!e.regionPoints.isEmpty()) {
                for (const auto& point : std::as_const(e.scene.points)) {
                    if (!e.regionPoints.contains(point.entity)) continue;
                    if (auto at = project(point.position+delta)) p.drawRect(QRectF(*at-QPointF(5,5),QSizeF(10,10)));
                }
            }
            p.setPen(QPen(Qt::white,1.5,Qt::DashLine));
            if (kind != Perspective) p.drawLine(screen(*source),screen(*hover));
            else if (auto line = projectSegment(*source,*hover,camera,size())) p.drawLine(*line);
        } else linkSurface.clear();
        if (traceFrames) setProperty("alignmentDetailed",linkSurface.detailed());
        linkMarkers.paint(this,p,{parts,projection,source ? Kind::Target : Kind::Start,{}});
        if (e.pointLinkPractice && kind == Top && e.scene.brushes.size() == 2) {
            const auto& a = e.scene.brushes.constFirst();
            const auto& b = e.scene.brushes.constLast();
            const auto corner = source ? QVector3D(b.low.x(),b.high.y(),b.high.z()) : a.high;
            p.setPen(QPen(color,2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(screen(corner),12,12);
        }
        p.setPen(QPen(Qt::white,2));
        if (const auto xy = source ? project(*source) : std::nullopt) {
            p.setBrush(blue);
            p.drawEllipse(*xy,6,6);
        }
        if (const auto xy = hover ? project(*hover) : std::nullopt) {
            p.setBrush(color);
            if (source) p.drawRect(QRectF(*xy-QPointF(6,6),QSizeF(12,12)));
            else p.drawEllipse(*xy,6,6);
        }
        p.restore();
    }
    std::optional<QVector3D> pointLinkVertex(QPointF pixel) const {
        constexpr double tolerance = 8.;
        const bool pickingSource = !e.pointLinkSource;
        int bestDistance = int(tolerance * 4);
        float bestDepth = -std::numeric_limits<float>::infinity();
        std::optional<QVector3D> best;
        const float lens = width() * camera.focalRatio;
        const auto forward = camera.forward(), right = camera.right();
        const auto up = QVector3D::crossProduct(right, forward);
        const auto ray = (forward + right * float((pixel.x()-width()*.5)/lens)
                                  + up * float((height()*.5-pixel.y())/lens)).normalized();
        const auto project = handleProjection();
        const auto& parts=linkSet();
        for (const auto& row : pickingSource ? parts->selected : parts->targets) {
            if (kind==Perspective && e.entityOpacity && row.transparent) continue;
            if (kind == Perspective) {
                const auto center = (row.low + row.high) * .5f;
                const float radius = (row.high - center).length();
                const float farDepth = QVector3D::dotProduct(center-camera.eye,forward) + radius;
                if (farDepth < 1 || center.distanceToLine(camera.eye,ray) > radius+tolerance*farDepth/lens) continue;
            } else {
                const auto bounds = QRectF(screen(row.low),screen(row.high)).normalized();
                if (!bounds.adjusted(-tolerance,-tolerance,tolerance,tolerance).contains(pixel)) continue;
            }
            const auto& solid=parts->brushes.at(row.index);
            for (const auto& face : solid.faces) for (auto vertex : face.vertices) {
                const auto xy = project(vertex);
                if (!xy) continue;
                const double pixels = QLineF(*xy,pixel).length();
                if (pixels > tolerance) continue;
                // Meshed faces can project the same map corner a fraction of a pixel apart.
                const int distance = qRound(pixels * 4);
                const float depth = kind == Perspective ? -QVector3D::dotProduct(vertex-camera.eye,forward)
                    : vertex[3-horizontal()-vertical()] * (kind == Front ? -1.f : 1.f);
                if (distance > bestDistance || (distance == bestDistance && depth <= bestDepth)) continue;
                bestDistance = distance;
                bestDepth = depth;
                best = vertex;
            }
        }
        return best;
    }
    void hoverPointLink(std::optional<QVector3D> vertex) {
        if (vertex == e.pointLinkHover) return;
        e.pointLinkHover = vertex;
        auto* owner=e.views.first();
        owner->discardLink();
        if (sizeof(void*)==8 && vertex && e.pointLinkSource && e.solids.size()>=32768 &&
            QThread::idealThreadCount()>=6) owner->settleLink.start(250);
        e.updatePointLinkHelp();
        for (auto* view : e.workspace->allViews()) static_cast<MapViewport*>(view)->requestFrame(true);
    }
    QList<QVector3D> hitHandles(QPointF pixel, Qt::KeyboardModifiers modifiers) {
#ifdef GAMS_QA_TRACE
        QaOperation measure(this,"vertex_hit");
#endif
        QList<MeshHandle> candidates;
        float best = 8.f;
        const auto area = QRectF(pixel,QSizeF()).adjusted(-9,-9,9,9);
        const auto project = handleProjection();
        for (const auto& group : std::as_const(vertexGeometry().groups)) {
            if (outsideGrid(group,area)) continue;
            for (const auto& h : group.markers) {
                auto xy = project(h.center());
                if (!xy) continue;
                const float distance = float(QLineF(*xy, pixel).length());
                if (distance > best + 0.1f) continue;
                if (distance < best - 0.1f) candidates.clear();
                candidates.append(h);
                best = std::min(best, distance);
            }
        }
        if (candidates.isEmpty()) return {};
        if (std::any_of(candidates.begin(), candidates.end(), [](auto h){return !h.edge();}))
            candidates.removeIf([](auto h){return h.edge();});
        auto depth = [&](MeshHandle h) {
            auto p = h.center();
            return kind == Perspective ? -QVector3D::dotProduct(p-camera.eye,camera.forward())
                                       : p[3-horizontal()-vertical()];
        };
        std::stable_sort(candidates.begin(), candidates.end(), [&](auto a, auto b){return depth(a)<depth(b);});
        const auto picked = modifiers.testFlag(Qt::AltModifier) ? candidates.first() : candidates.last();
        handleAnchor = picked.center();
        if (!modifiers.testFlag(Qt::ShiftModifier)) candidates = {picked};
        VertexLookup points;
        for (const auto& h : candidates)
            for (auto p : {h.a,h.b}) points.appendUnique(p,nearVertex);
        return std::move(points).takePoints();
    }
    bool strokeHeightView() const {
        return kind!=Perspective && e.stroke && e.stroke->terrain!=StrokeTerrain::None &&
               (horizontal()==e.stroke->axis || vertical()==e.stroke->axis);
    }
    Qt::CursorShape heightCursor() const {
        return vertical()==e.stroke->axis ? Qt::SizeVerCursor : Qt::SizeHorCursor;
    }
    QPointF strokeHandlePixel(int index) const {
        if (strokeHeightView()) {
            const auto& p = e.strokeCrests[index];
            return screen(QVector3D(p[0],p[1],p[2]));
        }
        const auto& stroke = *e.stroke;
        const auto point = stroke.points[index];
        QVector3D v;
        v[stroke.axis] = stroke.base;
        v[(stroke.axis+1)%3] = point.x();
        v[(stroke.axis+2)%3] = point.y();
        return screen(v);
    }
    int strokePointAt(QPointF pixel) const {
        if (!e.strokeFinished || !e.stroke || kind == Perspective) return -1;
        if (e.stroke->axis!=3-horizontal()-vertical() &&
            (!strokeHeightView() || e.strokeCrests.size()!=e.stroke->points.size())) return -1;
        // The active handle is painted on top when two crests overlap in projection.
        if (strokeHeightView() && e.selectedStrokePoint>=0 && e.selectedStrokePoint<e.strokeCrests.size() &&
            QLineF(pixel,strokeHandlePixel(e.selectedStrokePoint)).length()<=6.) return e.selectedStrokePoint;
        int closest = -1;
        double distance = 8.;
        for (int i = 0; i < e.stroke->points.size(); ++i) {
            const double d = QLineF(pixel,strokeHandlePixel(i)).length();
            if (d<distance || (d==distance && (closest<0 || i==e.selectedStrokePoint))) {
                closest = i;
                distance = d;
            }
        }
        return closest;
    }
    void moveStrokePoint(QPointF pixel, bool releasing=false) {
        if (!e.stroke || draggedStrokePoint < 0 || draggedStrokePoint >= e.stroke->points.size()) return;
        // Mouse moves update the live preview. Release records the entire drag as one step.
        QScopedValueRollback defer(e.deferStrokeHistory,true);
        const auto v = world(pixel, false);
        const auto axis = e.stroke->axis;
        if (strokeHeightView()) {
            const double delta = v[axis]-world(press,false)[axis];
            if (!delta) {
                e.strokePointHeight->setValue(startPointHeight);
                return;
            }
            const double base = e.stroke->integerPoints ? std::round(e.stroke->base) : e.stroke->base;
            double coordinate = startCrestCoordinate+delta;
            const double step = e.gridSnap ? gridSize() : int(e.stroke->integerPoints);
            if (step>0) coordinate=std::round(coordinate/step)*step;
            const double minimum = e.stroke->integerPoints ? 1. : .01;
            e.strokePointHeight->setValue(std::max(minimum,coordinate-base));
            return;
        }
        const QPointF next(v[(axis+1)%3], v[(axis+2)%3]);
        if (e.extensionSelected()) {
            if (e.stroke->points.at(draggedStrokePoint)==next) return;
            e.stroke->points[draggedStrokePoint]=next;
            // Never let a previous valid MAP payload survive a movement.
            e.cancelStrokeValidation();
            e.strokeExtension.reset();
            if (releasing) return;
            e.strokeEdges.clear();
            e.strokeSurfaces.clear();
            const auto* draft=e.studio.activeDraft();
            if (draft && e.document==draft->documentId() && e.revision==draft->revision() && !e.stroke->closed) {
                const auto preview=previewStrokeDrag(*draft,e.scene,e.solids,e.stroke->points,e.extensionPickDistance,
                                                     &e.strokeDragCache,draggedStrokePoint);
                if (preview) {
                    e.strokeEdges=preview.value().edges;
                    e.strokeSurfaces=preview.value().faces;
                    e.hint->setText(uiText("拖动控制点调整路径，松开后检查并显示完整预览。"));
                } else e.showExtensionError(preview.error().message);
            }
            for (auto* view : e.workspace->allViews()) static_cast<MapViewport*>(view)->requestFrame();
            return;
        }
        e.stroke->points[draggedStrokePoint] = next;
        e.refreshStroke();
    }
    bool sampleStroke(QPointF pixel, bool final) {
        auto& stroke = *e.stroke;
        const auto v = world(pixel,false);
        const QPointF point(v[(stroke.axis+1)%3],v[(stroke.axis+2)%3]);
        if (stroke.points.isEmpty() || (point!=stroke.points.last() &&
            (final || QLineF(point,stroke.points.last()).length()*scale>=2))) {
            if (stroke.points.size() <= 4096) {
                stroke.points.append(point);
                const double fromStart = QLineF(stroke.points.first(),point).length()*scale;
                if (fromStart > 10) leftStrokeStart = true;
                stroke.closed = leftStrokeStart && stroke.points.size() >= 3 && fromStart <= 10;
                return true;
            }
        }
        return false;
    }
    void updateGesture(QPointF pixel, bool releasing=false) {
        if (dragging != Qt::LeftButton || walking)
            return;
        if (moveSelection) {
            if ((pixel-press).manhattanLength() >= QApplication::startDragDistance()) {
                repeatSelectionClick = false;
                if (shiftCopy == ShiftCopy::PendingClick) shiftCopy = ShiftCopy::Dragging;
            }
            const auto offset = selectionDragOffset(pixel);
            if (e.selectionDelta == offset) return;
            e.selectionDelta = offset;
            const bool point = kind!=Perspective && e.dragSelection && e.solids.isEmpty() && e.entity>=0;
            if (point || (kind!=Perspective && e.solids.size()>=boundsPreviewThreshold)) {
                // Use the same animation pacing as 2D navigation while the
                // live bounds are moving over the last 3D frame.
                e.lastNavigationInCamera = false;
                e.editNavigationClock.start();
            }
            e.updateViews(point || (e.solids.size()>=boundsPreviewThreshold && !offset.isNull()) ||
                          (e.dragSelection && !e.solids.isEmpty() && e.scene.brushes.size()>256));
            return;
        }
        if (e.boundsPreview && kind != Perspective) {
            auto end = world(pixel);
            MapEditor::Bounds b{startWorld, startWorld};
            if (adjustingBounds) {
                b = boundsAtPress;
                if (e.handlePreview && e.handleMode != HandleMode::Scale) {
                    auto& transform = *e.handlePreview;
                    const auto center = (b.low + b.high) * .5f;
                    if (e.handleMode == HandleMode::Rotate) {
                        const QLineF from(screen(center), press), to(screen(center), pixel);
                        if (to.length() < 1.) return;
                        const auto degrees = std::round(std::remainder(from.angleTo(to), 360.));
                        const int axis = 3-horizontal()-vertical();
                        transform.degrees[axis] = float(axis == 1 ? -degrees : degrees);
                    } else {
                        const auto moved = resizeHandle.y() ? horizontal() : vertical();
                        const auto along = resizeHandle.y() ? vertical() : horizontal();
                        const int side = resizeHandle.y() ? resizeHandle.y() : resizeHandle.x();
                        auto displacement = (world(pixel,false)-world(press,false))[moved];
                        if (e.gridSnap && e.snapSelection)
                            displacement = std::round(displacement/gridSize()) * gridSize();
                        auto pivot = center;
                        pivot[along] = side > 0 ? b.low[along] : b.high[along];
                        transform.pivot = pivot;
                        transform.shear = {moved, along, displacement / (side * (b.high[along]-b.low[along]))};
                    }
                } else if (resizeHandle.isNull()) {
                    auto delta = end - startWorld;
                    delta[3 - horizontal() - vertical()] = 0;
                    b.low += delta;
                    b.high += delta;
                } else {
                    stretchBounds(b,pixel,e.handlePreview ? &*e.handlePreview : nullptr);
                    // Many pointer positions snap to the same edge. The
                    // preview already represents this exact selection.
                    if (e.handlePreview && b.low==e.boundsPreview->low && b.high==e.boundsPreview->high)
                        return;
                }
            } else if (e.tool->currentIndex() == Box) {
                for (int i = 0; i < 3; ++i) {
                    b.low[i] = std::min(startWorld[i], end[i]);
                    b.high[i] = std::max(startWorld[i], end[i]);
                }
                b.high[3 - horizontal() - vertical()] += e.thickness->value();
            } else
                return;
            e.boundsPreview = b;
            if (adjustingBounds && !resizeHandle.isNull() && e.pendingPrimitiveAxis) {
                const int axis = *e.pendingPrimitiveAxis;
                const QSignalBlocker blocker(e.thickness);
                e.thickness->setValue(b.high[axis] - b.low[axis]);
            }
            if (e.handlePreview && e.solids.size()>=boundsPreviewThreshold) {
                e.lastNavigationInCamera = false;
                e.editNavigationClock.start();
            }
            e.updateViews(e.handlePreview && e.dragSelection && e.scene.brushes.size()>256);
            return;
        }
        if (e.tool->currentIndex() == ClipBrush && e.cutLine && e.cutLine->view == kind) {
            const auto end = world(pixel);
            auto& endpoint = movingCutStart ? e.cutLine->start : e.cutLine->end;
            if (end != endpoint) {
                endpoint = end;
                e.updateCut();
            }
        } else if (e.tool->currentIndex() == Vertex && !e.handles.isEmpty()) {
            QVector3D delta;
            if (QLineF(pixel, press).length() >= 2) {
                const auto anchor = handleAnchor;
                if (kind == Perspective) {
                    delta = perspectiveDragOffset(anchor, QVector3D::dotProduct(anchor-camera.eye, camera.forward()), pixel);
                } else
                    for (auto axis : {horizontal(), vertical()}) {
                        const auto pixels =
                            axis == horizontal() ? pixel.x() - press.x() : press.y() - pixel.y();
                        const float target = anchor[axis] + float(pixels) / scale;
                        delta[axis] = (e.gridSnap && e.snapSelection ? std::round(target / gridSize()) * gridSize() : target) - anchor[axis];
                    }
            }
            if (delta != e.handleDelta) {
                cancelVertexPreparation();
                e.handleDelta = delta;
                if (!translateVertexPreview(delta,releasing)) stageVertexDrag();
            }
        }
    }
    void focusInEvent(QFocusEvent* ev) override {
        syncWalkMouse();
        if (e.workspace) {
            e.workspace->focused(this);
            if (kind == Perspective && e.lastCameraView != this) {
                e.lastCameraView = this;
                if (e.drawCamera || e.tool->currentIndex() == CameraTool)
                    updateGridNavigation({}, false, true);
            }
        }
        e.updateBrushActions();
        e.activePlaneH = kind == Perspective ? 0 : horizontal();
        e.activePlaneV = kind == Perspective ? 1 : vertical();
        showCoordinates(mapFromGlobal(QCursor::pos()));
        QWidget::focusInEvent(ev);
    }
    void locatePaste(QPointF pixel) {
        if (kind == Perspective || !e.placing()) return;
        if (e.pendingSelection) {
            const auto* job = static_cast<SelectionWatcher*>(e.pendingSelection.data());
            if (!job->moveWorld || job->finishing() || !e.pasteSolids || !e.pasteSolids->localWorld()) return;
        }
        const auto target = world(pixel);
        const auto anchor = e.pasteSolids ? e.pasteSolids->center() :
                            e.pasteStamp ? e.pasteStamp->center() : pointOrigin(*e.pastePointStamp);
        QVector3D offset;
        offset[horizontal()] = target[horizontal()] - anchor[horizontal()];
        offset[vertical()] = target[vertical()] - anchor[vertical()];
        if (e.pastePointStamp || e.pasteSolids) {
            if (e.pasteOffset == offset) return;
            const bool bulk = e.pasteSolids && e.pasteSolids->previewKeys().size() >= boundsPreviewThreshold;
            if (e.pasteSolids && !bulk && !e.shapePreview) {
                e.shapePreview = e.scene;
                e.pasteSolids->appendPreview(*e.shapePreview);
            }
            const bool reuse = bulk && e.pasteOffset.has_value();
            e.pasteOffset = offset;
            if (e.pastePointStamp) {
                // The placement marker is drawn only on the grids. Leave
                // scheduled camera frames alone until placement or cancel.
                e.lastNavigationInCamera = false;
                e.editNavigationClock.start();
                for (auto* widget : e.workspace->allViews()) {
                    auto* pane = static_cast<MapViewport*>(widget);
                    if (pane->kind!=Perspective) pane->requestFrame(true);
                }
                return;
            }
            e.updateViews(reuse);
        } else
            e.previewPaste(offset);
    }
    QPair<int,double> strokeSegmentAt(QPointF pixel) const {
        const auto& stroke = *e.stroke;
        const int count = int(stroke.points.size());
        int segment = -1;
        double fraction = 0, nearest = 8.;
        for (int i=0; i<count-(stroke.closed ? 0 : 1); ++i) {
            const auto start = strokeHandlePixel(i);
            const auto direction = strokeHandlePixel((i+1)%count)-start;
            const double squaredLength = QPointF::dotProduct(direction,direction);
            if (!squaredLength) continue;
            const double t = QPointF::dotProduct(pixel-start,direction)/squaredLength;
            if (t<=0 || t>=1) continue;
            const double distance = QLineF(pixel,start+t*direction).length();
            if (distance<nearest) {
                nearest = distance;
                segment = i;
                fraction = t;
            }
        }
        return {segment,fraction};
    }
    void applyStrokeEdit(FreehandStroke candidate, int selection) {
        // Extensions are validated against the selected end faces in refreshStroke.
        // Keep even an invalid corner editable so it can be dragged back or undone.
        if (!e.extensionSelected()) {
            const auto geometry = freehandGeometry(candidate);
            if (!geometry) {
                e.hint->setText(uiText(geometry.error().message.toUtf8().constData()));
                return;
            }
        }
        e.stroke = std::move(candidate);
        e.selectedStrokePoint = selection;
        e.refreshStroke();
    }
    void deleteStrokePoint() {
        const auto& stroke = *e.stroke;
        const int index = e.selectedStrokePoint;
        if (index<0 || index>=stroke.points.size()) return;
        if (stroke.points.size()<=(stroke.closed ? 3 : 2)) {
            if (e.extensionSelected()) {
                e.hint->setText(uiText("续建路径至少需要 2 个控制点。"));
                return;
            }
            e.hint->setText(stroke.closed ? uiText("闭合山脊至少需要 3 个控制点。") :
                                           uiText("开放山脊至少需要 2 个控制点。"));
            return;
        }
        auto candidate = stroke;
        candidate.points.removeAt(index);
        if (!candidate.pointHeights.isEmpty()) candidate.pointHeights.removeAt(index);
        applyStrokeEdit(std::move(candidate),-1);
    }
    void mouseDoubleClickEvent(QMouseEvent* ev) override {
        if (grabMove) return;
        if (e.ruler->isChecked() && ev->button() == Qt::LeftButton) return;
        if (rotation || e.pointLinkButton->isChecked()) {
            mousePressEvent(ev);
            return;
        }
        if (ev->button()==Qt::LeftButton && ev->modifiers()==Qt::NoModifier && !walking && !spaceHeld &&
            !e.stroke && !e.pendingPrimitiveAxis && !e.placing() && !e.pendingShape &&
            (e.tool->currentIndex()==Select || e.tool->currentIndex()==Box)) {
            QPair<int,int> object{-1,-1};
            if (kind==Perspective) {
                if (const auto hit=surfaceHit(ev->position())) object={hit->entity,hit->brush};
            } else {
                const auto hits=gridHits(ev->position(),GridPick::Next);
                if (!hits.isEmpty()) object=hits.first().object;
            }
            if (object.second>=0 && e.reopenRidge(object.first,object.second)) {
                setFocus();
                ev->accept();
                return;
            }
        }
        if (ev->button()!=Qt::LeftButton || walking || spaceHeld || kind==Perspective ||
            e.tool->currentIndex()!=Box || !e.strokeFinished || !e.stroke ||
            (e.extensionSelected() ? kind!=Top || e.stroke->closed : e.stroke->terrain==StrokeTerrain::None) ||
            strokeHeightView() || strokePointAt(ev->position())>=0) {
            QWidget::mouseDoubleClickEvent(ev);
            return;
        }
        const auto& stroke = *e.stroke;
        const int count = int(stroke.points.size());
        if (!e.extensionSelected() && e.strokeCrests.size()!=count) return;
        const auto [segment,fraction] = strokeSegmentAt(ev->position());
        if (segment<0) return;

        const int next = (segment+1)%count;
        const QPointF point = stroke.points[segment]+fraction*(stroke.points[next]-stroke.points[segment]);
        const double gridStep = stroke.grid>0 ? stroke.grid : double(stroke.integerPoints);
        auto gridPoint = [gridStep](QPointF p) {
            if (gridStep>0) return QPointF(std::round(p.x()/gridStep),std::round(p.y()/gridStep))*gridStep;
            return p;
        };
        for (int i : {segment,next}) {
            if (gridPoint(point)==gridPoint(stroke.points[i])) {
                e.selectedStrokePoint = i;
                e.refreshStroke();
                return;
            }
        }

        auto candidate = stroke;
        const int index = segment+1; // Append when splitting the closing segment.
        candidate.points.insert(index,point);
        if (!candidate.pointHeights.isEmpty()) {
            double height = 0;
            if (stroke.pointHeights[segment]>0 || stroke.pointHeights[next]>0) {
                const double base = stroke.integerPoints ? std::round(stroke.base) : stroke.base;
                height = std::lerp(e.strokeCrests[segment][stroke.axis],e.strokeCrests[next][stroke.axis],fraction)-base;
                if (stroke.integerPoints) height=std::round(height);
            }
            candidate.pointHeights.insert(index,height);
        }
        applyStrokeEdit(std::move(candidate),index);
        setFocus();
        ev->accept();
    }
    void mousePressEvent(QMouseEvent* ev) override {
        if (grabMove) {
            if (ev->button() == Qt::LeftButton || ev->button() == Qt::RightButton)
                finishGrab(ev->button() == Qt::LeftButton);
            return;
        }
        if (rotation && !rotationCurrent()) endRotation();
        if (rotation) {
            if (dragging == Qt::NoButton && ev->button() == Qt::LeftButton) {
                press = last = ev->position();
                dragging = Qt::LeftButton;
                if (!rotation->aiming) beginRingDrag(press);
            }
            return;
        }
        if (walking) {
            setFocus();
            syncWalkMouse();
            const int input = WalkControls::mouseKey(ev->button());
            pressWalkInput(input);
            if (!e.walkMouseLook && ev->button() == Qt::RightButton) {
                press = last = ev->position();
                dragging = Qt::RightButton;
                rightDragged = false;
            }
            return;
        }
        if (dragging != Qt::NoButton && dragging != ev->button() && ev->buttons().testFlag(dragging))
            return;
        pendingMarquee.reset();
        clickTarget.reset();
        shiftCopy = ShiftCopy::None;
        repeatSelectionClick = false;
        setFocus();
        rightDragged = false;
        press = last = ev->position();
        dragging = ev->button();
        if (e.pointLinkButton->isChecked() && (dragging != Qt::LeftButton || spaceHeld)) hoverPointLink({});
        draggedArrow.reset();
        draggedRing.reset();
        adjustingBounds = marquee = moveSelection = false;
        panning = kind != Perspective && (dragging == Qt::MiddleButton || (spaceHeld && dragging == Qt::LeftButton));
        if (panning) {
            setCursor(Qt::ClosedHandCursor);
            return;
        }
        unsetCursor();
        if (e.ruler->isChecked() && dragging == Qt::LeftButton) {
            dragging = Qt::NoButton;
            setCursor(Qt::CrossCursor);
            if (kind == Perspective) pickPerspective(press, {}, PickAction::Measure);
            else {
                const auto hits = gridHits(press, GridPick::Next);
                measureHit(hits.isEmpty() ? DistanceKey{-1, -1} : hits.first().object,press);
            }
            e.updateViews();
            return;
        }
        if (e.pointLinkButton->isChecked() && dragging == Qt::LeftButton) {
            dragging = Qt::NoButton;
            setCursor(Qt::CrossCursor);
            const auto vertex = pointLinkVertex(press);
            if (!vertex) {
                hoverPointLink({});
                e.updatePointLinkHelp(true);
                return;
            }
            if (!e.pointLinkSource) {
                e.pointLinkSource = vertex;
                e.pointLinkHover.reset();
                e.updatePointLinkHelp();
                e.updateViews(true);
            } else {
                const auto delta = *vertex - *e.pointLinkSource;
                if (delta.isNull()) {
                    hoverPointLink(vertex);
                    return;
                }
                const bool practice = e.pointLinkPractice;
                auto* owner=e.views.first();
                QScopedValueRollback confirmed(owner->confirmingLink,std::move(owner->pendingLink));
                QScopedValueRollback clicked(owner->clickSource,linkSet());
                e.pointLinkButton->setChecked(false);
                e.transformSelection(delta, 0);
                if (owner->confirmingLink) {
                    owner->pendingLink=std::move(owner->confirmingLink);
                    owner->discardLink();
                }
                if (practice && e.scene.brushes.size() == 2) {
                    const auto& a = e.scene.brushes.constFirst();
                    const auto& b = e.scene.brushes.constLast();
                    if (a.high == QVector3D(b.low.x(),b.high.y(),b.high.z()))
                        e.hint->setText(uiText("练习完成！两个方块已经贴齐。按 Ctrl+Z 可撤销这次移动。"));
                }
            }
            updateHoverCursor(press, ev->modifiers());
            return;
        }
        if (e.editingSegments() && dragging == Qt::LeftButton) {
            dragging = Qt::NoButton;
            if (e.tool->currentIndex() == Select) {
                if (kind == Perspective) pickPerspective(press,ev->modifiers());
                else pick(press,true,ev->modifiers().testFlag(Qt::ControlModifier));
            }
            return;
        }
        if (!walking && e.tool->currentIndex()==CameraTool && dragging==Qt::LeftButton) {
            if (e.toolPractice) practiceYaw = camera.yaw;
            return;
        }
        if (!walking && e.tool->currentIndex() == Magnify &&
            (dragging == Qt::LeftButton || (kind != Perspective && dragging == Qt::RightButton))) {
            const float previous = scale;
            if (kind != Perspective)
                zoom(dragging == Qt::LeftButton ? 1.f : -1.f, press);
            if (e.toolPractice && kind == Top && scale > previous) e.toolPractice->passed(Magnify);
            dragging = Qt::NoButton;
            return;
        }
        addToSelection = ev->modifiers().testFlag(Qt::ControlModifier);
        gestureRevision = e.revision;
        gestureDocument = e.document;
        if (!walking && !e.placing() && e.dragScaleModels && e.tool->currentIndex()==Select &&
            dragging==Qt::LeftButton && ev->modifiers()==Qt::AltModifier) {
            if (kind==Perspective) pickPerspective(press); else pick(press,true);
            if (const auto* model = e.models.get(e.selectedEntity())) {
                scaleDrag = ScaleDrag{e.selectedEntity(),model->scale,{},e.hint->text()};
                return;
            }
        }
        if (e.placing() && dragging == Qt::LeftButton) {
            dragging = Qt::NoButton;
            if (kind != Perspective) {
                locatePaste(press);
                if (e.pendingCut && !e.pasteSolids && e.pasteOffset) {
                    auto clip = e.pastePointStamp ? BrushClipboard::fromPoint(e.pastePointStamp->bytes())
                                                  : BrushClipboard::fromSingleBrush(e.pasteStamp->bytes());
                    if (clip) e.placeSolids(clip.value(), *e.pasteOffset);
                    else e.hint->setText(clip.error().message);
                } else if (e.pasteSolids)
                    e.placeSolids(*e.pasteSolids, *e.pasteOffset);
                else if (e.pastePointStamp) {
                    auto destination = e.pastePointStamp->origin();
                    auto target = world(press);
                    destination[horizontal()] = target[horizontal()];
                    destination[vertical()] = target[vertical()];
                    e.placePoint(*e.pastePointStamp, destination);
                } else
                    e.commitShape();
            }
            return;
        }
        if (!walking && dragging == Qt::LeftButton && e.tool->currentIndex() == Vertex) {
            auto previous = e.selectedVertices;
            const auto oldBrushes = e.solids;
            e.clearShape();
            auto group = hitHandles(press, ev->modifiers());
            if (group.isEmpty()) {
                if (kind == Perspective)
                    pickPerspective(press, ev->modifiers());
                else if (!pick(press, addToSelection, addToSelection, true)) {
                    marquee = true;
                    if (addToSelection) e.selectedVertices = previous;
                    requestFrame();
                    return;
                }
                if (oldBrushes != e.solids) previous.clear();
                group = hitHandles(press, ev->modifiers());
            }
            if (!group.isEmpty()) {
                const bool already = std::all_of(group.begin(),group.end(),[&](auto v){return hasVertex(previous,v);});
                if (ev->modifiers().testFlag(Qt::ControlModifier)) {
                    e.handles = previous;
                    for (auto v : group) {
                        if (already) e.handles.removeIf([&](auto q){return nearVertex(q,v);});
                        else if (!hasVertex(e.handles,v)) e.handles.append(v);
                    }
                } else e.handles = already ? previous : group;
            }
            e.updateBrushActions();
            e.updateViews();
            return;
        }
        if (kind == Perspective) {
            if (dragging == Qt::LeftButton && ev->modifiers() == Qt::NoModifier &&
                beginHandleDrag(press)) return;
            if (!walking && dragging == Qt::LeftButton &&
                (e.tool->currentIndex() == Select ||
                 (e.tool->currentIndex() >= ClipBrush && e.tool->currentIndex() != Path))) {
                auto action = PickAction::Select;
                if (e.tool->currentIndex() == Select) {
                    if (ev->modifiers() == Qt::NoModifier) action = PickAction::SelectForDrag;
                    else if (ev->modifiers() == Qt::ControlModifier) action = PickAction::Cycle;
                }
                pickPerspective(press, ev->modifiers(), action);
            }
            return;
        }
        startWorld = world(press);
        if (dragging != Qt::LeftButton)
            return;
        if (e.tool->currentIndex() == Path) {
            if (e.pathNodes.size() < 8 && (e.pathNodes.isEmpty() || e.pathNodes.last() != startWorld))
                e.pathNodes.append(startWorld);
            e.hint->setText(uiText("路径点 %1/8 · Enter 创建，Esc 取消。").arg(e.pathNodes.size()));
            e.updateViews();
            return;
        }
        if (e.tool->currentIndex() == Box) {
            if (e.primitive->currentData().toInt() == QuickShapePanel::itemValue) {
                dragging = Qt::NoButton;
                if (const auto clip = e.quickShapes->selection()) {
                    QVector3D delta;
                    for (int axis : {horizontal(), vertical()})
                        delta[axis] = startWorld[axis] - clip->center()[axis];
                    e.placeSolids(*clip,delta);
                }
                return;
            }
            if (e.primitive->currentData().toInt() == patternShape) {
                dragging = Qt::NoButton;
                e.createPattern(startWorld,3-horizontal()-vertical());
                return;
            }
            if (e.freehandSelected() || e.extensionSelected() || e.stroke) {
                if (e.extensionSelected() && kind!=Top) {
                    e.hint->setText(uiText("请在顶视图从选区端面向外拖出路径。"));
                    dragging=Qt::NoButton;
                    return;
                }
                draggedStrokePoint = strokePointAt(press);
                if (draggedStrokePoint >= 0) {
                    e.selectedStrokePoint = draggedStrokePoint;
                    if (strokeHeightView()) {
                        startCrestCoordinate = e.strokeCrests[draggedStrokePoint][e.stroke->axis];
                        startPointHeight = e.stroke->pointHeights.value(draggedStrokePoint);
                    }
                    if (e.extensionSelected()) {
                        // Selecting a handle changes only its highlight, not the mesh.
                        e.confirmAfterValidation=false;
                        e.recordStrokeStep();
                        requestFrame();
                    } else e.refreshStroke();
                    setCursor(strokeHeightView() ? heightCursor() : Qt::ClosedHandCursor);
                    return;
                }
                // Windows delivers a full click before the double-click that inserts a point.
                if (e.extensionSelected() && e.strokeFinished && e.stroke && !e.stroke->closed &&
                    strokeSegmentAt(press).first>=0) {
                    dragging=Qt::NoButton;
                    return;
                }
                if (!e.freehandSelected() && !e.extensionSelected()) { dragging = Qt::NoButton; return; }
                leftStrokeStart = false;
                e.clearShape();
                e.renewPrimitiveSeed();
                const int axis=3-horizontal()-vertical();
                e.stroke.emplace();
                e.pendingPrimitiveAxis=axis;
                e.stroke->axis=axis;
                e.stroke->base=startWorld[axis];
                e.stroke->grid=e.gridSnap ? gridSize() : 0;
                e.stroke->integerPoints=!e.fractionalPrimitives;
                e.stroke->tolerance=std::max(2./scale,e.stroke->grid*.4);
                if (e.extensionSelected()) e.extensionPickDistance=extensionPickPixels/scale;
                sampleStroke(press,false);
                e.updateViews();
                return;
            }
            if (e.pendingPrimitiveAxis) {
                const auto& bounds = *e.boundsPreview;
                if (beginResize(bounds))
                    return;
                if (QRectF(screen(bounds.low), screen(bounds.high)).normalized().contains(press)) {
                    boundsAtPress = bounds;
                    resizeHandle = {};
                    adjustingBounds = true;
                    setCursor(Qt::SizeAllCursor);
                } else {
                    dragging = Qt::NoButton;
                }
                return;
            }
            e.renewPrimitiveSeed();
            e.pendingPrimitiveAxis = 3 - horizontal() - vertical();
            e.boundsPreview = MapEditor::Bounds{startWorld, startWorld};
            e.updateBrushActions();
            updateGesture(press);
            return;
        }
        if (e.tool->currentIndex() == Select) {
            const bool next = ev->modifiers() == Qt::ShiftModifier;
            if (e.selectionBounds && !addToSelection && !next) {
                if (beginResize(*e.selectionBounds))
                    return;
            }
            const auto mode = next ? GridPick::Next : addToSelection ? GridPick::First : GridPick::Drag;
            const auto previous = e.solids;
            marquee = !pick(press, true, addToSelection, false, mode);
            if (e.toolPractice && kind == Top && !marquee && !e.solids.isEmpty()) e.toolPractice->passed(Select);
            repeatSelectionClick = !marquee && ev->modifiers() == Qt::NoModifier &&
                                   !previous.isEmpty() && previous == e.solids && !clickTarget;
            moveSelection = !marquee && !addToSelection && !e.solids.isEmpty();
            if (moveSelection) setCursor(shiftCopy == ShiftCopy::PendingClick ? Qt::DragCopyCursor : Qt::SizeAllCursor);
            if (!marquee && !addToSelection) {
                if (!e.solids.isEmpty() && e.selectionBounds) {
                    dragAnchor = e.selectionBounds->low;
                } else if (!e.solids.isEmpty()) {
                    dragAnchor = QVector3D(1,1,1) * std::numeric_limits<float>::max();
                    for (const auto& solid : e.brushScene().brushes)
                        if (e.solids.contains({solid.entity,solid.index}))
                            for (int axis : {horizontal(),vertical()})
                                dragAnchor[axis] = std::min(dragAnchor[axis],solid.low[axis]);
                } else if (pressedObject.second < 0)
                    beginPointDrag(pressedObject.first);
            }
            return;
        }
        if (e.tool->currentIndex() == ClipBrush) {
            if (addToSelection) { pick(press, true, true, true); return; }
            if (e.solids.isEmpty()) pick(press);
            if (e.solids.isEmpty()) {
                e.hint->setText(uiText("请先选中要裁切的固体。"));
                return;
            }
            movingCutStart = false;
            if (e.cutLine && e.cutLine->view == kind) {
                movingCutStart = QLineF(screen(e.cutLine->start), press).length() <= 7;
                if (movingCutStart || QLineF(screen(e.cutLine->end), press).length() <= 7) return;
            }
            e.clearShape();
            QVector3D extrusion;
            extrusion[3 - horizontal() - vertical()] = kind == Front ? -64.f : 64.f;
            e.cutLine = MapEditor::CutLine{kind, startWorld, startWorld, extrusion};
            e.updateBrushActions();
            e.updateViews();
        }
    }
    void updateGridNavigation(QVector3D previousCenter, bool resized = false, bool cameraOverlay = false,
                              bool followCamera = false) {
        if (kind != Perspective) {
            e.lastNavigationInCamera = false;
            e.editNavigationClock.start();
        }
        for (auto* widget : e.workspace->allViews()) {
            auto* pane = static_cast<MapViewport*>(widget);
            if (pane->kind == Perspective || (kind != Perspective && pane != this)) continue;
            if (kind == Perspective) {
                previousCenter = pane->gridCenter;
                if (followCamera) pane->gridCenter = camera.eye;
            }
            const int h = pane->horizontal(), v = pane->vertical();
            const bool moved = previousCenter[h] != pane->gridCenter[h] || previousCenter[v] != pane->gridCenter[v];
            if (resized || cameraOverlay || moved) {
                if (kind == Perspective && cameraOverlay && !moved && !pane->detailTimer.isActive()) {
                    pane->cameraGuideUpdate = true;
                } else {
                    pane->invalidateCameraBackdrop();
                }
                if (kind != Perspective || (followCamera && e.scene.brushes.size()>256 && moved)) {
                    // Zoom redraws at a new scale each tick. Match the viewport clip exactly.
                    const bool tight = pane == this && resized;
                    if (pane->tightWireBounds != tight) {
                        pane->wireImage = {};
                        pane->zoomLayers.clear();
                    }
                    pane->tightWireBounds = tight;
                    pane->linkedPan = followCamera;
                    pane->detailTimer.start();
                }
                pane->refreshHoverCursor();
                if (pane != this && e.scene.brushes.size() > 256) {
                    // Present the active pane first. Linked grids use the latest centre and camera guide.
                    if (!pane->linkedGridTimer.isActive()) pane->linkedGridTimer.start(16);
                } else {
                    pane->requestFrame();
                }
            }
        }
    }
    void panBy(QPointF delta) {
        const auto previousCenter = gridCenter;
        gridCenter[horizontal()] -= float(delta.x()) / scale;
        gridCenter[vertical()] += float(delta.y()) / scale;
        clampCenter();
        updateGridNavigation(previousCenter);
    }
    void turnCamera(QPointF delta) {
        const auto old=QPointF(camera.yaw,camera.pitch);
        camera.yaw -= float(delta.x()) * e.mouseTurn;
        camera.pitch = std::clamp(camera.pitch + float(delta.y()) * (e.invertMouseY ? e.mouseTurn : -e.mouseTurn), -85.f, 85.f);
        if (walking) {
            if (walkPacesRendering()) lookTail+=QPointF(camera.yaw,camera.pitch)-old;
            walkTurnPending=true;
        }
        else cameraMoved();
    }
    void leaveEvent(QEvent* ev) override {
        if (e.pointLinkButton && e.pointLinkButton->isChecked()) hoverPointLink({});
        if (e.crosshair && kind!=Perspective) requestFrame(true);
        QWidget::leaveEvent(ev);
    }
    void mouseMoveEvent(QMouseEvent* ev) override {
        if (grabMove) {
            const auto delta = ev->position() - last;
            last = ev->position();
            if (!e.mouseNavigation || delta.isNull()) return;
            if (grabMove->cursor && !rect().adjusted(4,4,-4,-4).contains(last.toPoint())) {
                last = rect().center();
                QCursor::setPos(mapToGlobal(last.toPoint()));
            }
            turnCamera(delta);
            return;
        }
        if (rotation) {
            if (!rotationCurrent()) endRotation();
            else if (draggedRing) updateRingDrag(ev->position());
            return;
        }
        if (walking && e.walkMouseLook) return;
        auto delta = ev->position() - last;
        last = ev->position();
        updateHoverCursor(last, ev->modifiers());
        showCoordinates(last);
        if (!walking && e.pointLinkButton->isChecked() && dragging == Qt::NoButton) {
            hoverPointLink(pointLinkVertex(last));
            return;
        }
        if (scaleDrag) {
            const float target = scaleAt(last);
            if (target != scaleDrag->initial || e.scalePreview) {
                e.scalePreview = target;
                e.hint->setText(uiText("缩放 %1 倍 · 松开应用，Esc 取消").arg(target,0,'g',4));
                e.updateViews();
            }
            return;
        }
        if (!walking && dragging==Qt::LeftButton && e.tool->currentIndex()==CameraTool) {
            if(kind==Perspective) {
                camera.yaw-=float(delta.x())*e.mouseTurn;
                camera.pitch=std::clamp(camera.pitch-float(delta.y())*e.mouseTurn,-85.f,85.f);
                cameraMoved();
            } else requestFrame();
            return;
        }
        if (e.selectOnHover && !moveSelection && !walking && kind==Perspective && dragging==Qt::LeftButton && e.tool->currentIndex()==Select && !e.placing())
            pickPerspective(last);
        if (e.crosshair && kind != Perspective) requestFrame(true);
        if (dragging == Qt::RightButton) {
            if (!rightDragged) {
                delta = last - press;
                if (delta.manhattanLength() < QApplication::startDragDistance())
                    return;
                rightDragged = true;
            }
            if (kind != Perspective || !e.mouseNavigation)
                return;
            turnCamera(delta);
        } else if (panning) {
            panBy(delta);
            showCoordinates(last);
        } else if (e.placing() && kind != Perspective) {
            locatePaste(last);
        } else if (dragging == Qt::LeftButton) {
            if (draggedStrokePoint >= 0) {
                moveStrokePoint(last);
                return;
            }
            if (e.stroke && !e.strokeFinished && kind != Perspective) {
                if (sampleStroke(last,false) && !e.strokePreviewTimer.isActive())
                    e.strokePreviewTimer.start();
                requestFrame(); // The pen follows every move, including moves within one grid cell.
                return;
            }
            updateGesture(last);
            // updateGesture already requested the outline when it changed.
            // A full frame here would invalidate the stationary grid again.
            if (kind!=Perspective && e.dragSelection && moveSelection && e.solids.isEmpty() && e.entity>=0) return;
            if (kind!=Perspective && e.dragSelection && e.solids.size()>=denseOutlineThreshold &&
                (moveSelection || e.handlePreview)) return;
            if (e.dragSelection) requestFrame(); else e.updateViews();
        }
    }
    void mouseReleaseEvent(QMouseEvent* ev) override {
        if (rotation) {
            if (!rotationCurrent()) { endRotation(); return; }
            if (ev->button() != Qt::LeftButton || dragging != Qt::LeftButton) return;
            dragging = Qt::NoButton;
            if (rotation->aiming && QLineF(press,ev->position()).length() < QApplication::startDragDistance())
                aimRotation(ev->position());
            else if (draggedRing) {
                updateRingDrag(ev->position());
                const bool apply = draggedRing->started;
                draggedRing.reset();
                if (apply) applyRotation();
            }
            return;
        }
        if (walking) {
            keys.remove(WalkControls::mouseKey(ev->button()));
            if (dragging == ev->button()) dragging = Qt::NoButton;
            return;
        }
        if (draggedStrokePoint >= 0 && ev->button() == Qt::LeftButton) {
            if (ev->position() != press || last != press) moveStrokePoint(ev->position(),true);
            // A drag can finish at the very last move, or back on the starting pixel.
            // A click on a pending handle must not restart its validation.
            if (e.extensionSelected() && !e.strokeExtension && !e.strokeValidation) e.refreshStroke();
            else e.recordStrokeStep();
            draggedStrokePoint = -1;
            dragging = Qt::NoButton;
            updateHoverCursor(ev->position(), ev->modifiers());
            return;
        }
        if (!panning && kind!=Perspective && dragging==Qt::LeftButton && ev->button()==dragging &&
            e.stroke && !e.strokeFinished) {
            sampleStroke(ev->position(),true);
            dragging=Qt::NoButton;
            auto& points=e.stroke->points;
            e.strokePreviewTimer.stop();
            if (e.stroke->closed) points.last()=points.first();
            points = freehandControlPoints(*e.stroke);
            e.stroke->tolerance = 0;
            e.stroke->pointsAreControls = true;
            e.strokeFinished=true;
            e.refreshStroke();
            return;
        }
        if(!walking && !panning && dragging==Qt::LeftButton && ev->button()==dragging && e.tool->currentIndex()==CameraTool) {
            dragging=Qt::NoButton;
            if (kind == Perspective && e.toolPractice && camera.yaw != practiceYaw)
                e.toolPractice->passed(CameraTool);
            if(kind!=Perspective) {
                if (auto* view = e.trackedCamera()) {
                    const auto from = world(press, false);
                    const auto dir = world(ev->position(), false) - from;
                    auto& cam = view->camera;
                    for (int axis : {horizontal(), vertical()}) cam.eye[axis] = from[axis];
                    if (dir.lengthSquared() > 1) {
                        if (kind == Top) {
                            cam.yaw = qRadiansToDegrees(std::atan2(dir.y(), dir.x()));
                            if (std::abs(cam.pitch) >= 89.9f) cam.pitch = 0;
                            view->lookDistance = dir.length() / std::cos(qDegreesToRadians(cam.pitch));
                        } else {
                            cam.yaw = kind == Side ? (dir.y() >= 0 ? 90.f : -90.f) : (dir.x() >= 0 ? 0.f : 180.f);
                            cam.pitch = qRadiansToDegrees(std::atan2(dir.z(), std::hypot(dir.x(), dir.y())));
                            view->lookDistance = dir.length();
                        }
                    }
                    view->cameraMoved();
                }
            }
            return;
        }
        if (scaleDrag && ev->button()==Qt::LeftButton) {
            const int id = scaleDrag->entity;
            const float target = scaleAt(ev->position()), initial = scaleDrag->initial;
            cancelMouseGesture();
            auto* d = e.studio.activeDraft();
            if (!d || d->documentId()!=gestureDocument || d->revision()!=gestureRevision ||
                target == initial || e.entity != id || d->rowOfEntity(id)<0) return;
            PairId pair{};
            const auto& fields = d->document().entities()[d->rowOfEntity(id)].pairs;
            for (int i=0;i<fields.size();++i)
                if (d->display(fields[i].key)=="scale") { pair=d->pairId(id,i); break; }
            const auto result = d->apply(d->revision(),{{pair ? PairAction::Set : PairAction::Append,id,pair,
                                                         "scale",QString::number(target,'g',9)}});
            e.changed(result);
            if (result) e.choose(id,-1);
            return;
        }
        if (ev->button() != dragging)
            return;
        if (panning) {
            panBy(ev->position() - last);
            showCoordinates(ev->position());
            panning = false;
            dragging = Qt::NoButton;
            if (spaceHeld) setCursor(Qt::OpenHandCursor); else unsetCursor();
            return;
        }
        if (dragging == Qt::RightButton) {
            dragging = Qt::NoButton;
            if (!rightDragged && (ev->position() - press).manhattanLength() < QApplication::startDragDistance()) {
                if (e.pointLinkButton->isChecked()) {
                    e.pointLinkButton->setChecked(false);
                    updateHoverCursor(ev->position(), ev->modifiers());
                    return;
                }
                if (e.tool->currentIndex() == Box && e.pendingPrimitiveAxis) {
                    e.confirmPrimitive();
                    return;
                }
                if (kind == Perspective && !walking && e.tool->currentIndex() == FacePaint) {
                    const auto* draft = e.studio.activeDraft();
                    if (!e.placing() && draft && draft->documentId() == gestureDocument &&
                        draft->revision() == gestureRevision)
                        pickPerspective(press, {}, PickAction::ApplyTexture);
                    return;
                }
                // A link or multi-selection is the target of the context menu as a whole.
                if (e.tool->currentIndex() == Select && !e.doorLink && e.solids.size() + e.regionPoints.size() <= 1 &&
                    !e.placing() && !e.boundsPreview && !e.editingSegments()) {
                    if (kind == Perspective) pickPerspective(press, {}, PickAction::ContextMenu);
                    else pick(press, true, false, true, GridPick::Context);
                }
                e.openSelectionMenu(ev->globalPosition().toPoint(),this);
            }
            return;
        }
        updateGesture(ev->position(),true);
        vertexSettle.stop();
        const auto previous = dragging;
        dragging = Qt::NoButton;
        if (e.dragSelection) requestFrame(); else e.updateViews();
        auto* draft = e.studio.activeDraft();
        if (!draft || previous != Qt::LeftButton || ev->button() != previous)
            return;
        if (e.tool->currentIndex() == Select && (kind != Perspective || moveSelection)) {
            if (gestureDocument != e.document || gestureRevision != e.revision) {
                marquee = moveSelection = false;
                draggedArrow.reset();
                draggedRing.reset();
                e.modelRotationPreview.reset();
                e.selectionDelta = {};
                e.updateViews();
                return;
            }
            if (marquee) {
                marquee = false;
                const QRectF box = QRectF(press, ev->position()).normalized();
                if (box.width() >= 4 || box.height() >= 4) {
                    BrushKeys hits;
                    for (const auto& b : e.brushScene().brushes)
                        if (!(b.displayGroups & e.viewportHiddenGroups()) && marqueeHits(b, box))
                            hits.insert({b.entity, b.index});
                    auto next = e.expandGroups(std::move(hits));
                    for (const auto& point : e.brushScene().points)
                        if (box.contains(screen(point.position))) next.insert({point.entity, -1});
                    if (addToSelection)
                        next.unite(e.regionMembers());
                    if (e.autoConfirmSelection) e.selectRegion(std::move(next), addToSelection);
                    else {
                        pendingRectangle = box;
                        pendingMarquee = std::move(next);
                        e.hint->setText(uiText("按 Enter 确认框选，Esc 取消。"));
                        requestFrame();
                    }
                } else if (!e.autoConfirmSelection && !addToSelection) e.choose(-1,-1);
                return;
            }
            if (moveSelection) {
                moveSelection = false;
                auto delta = e.selectionDelta;
                e.selectionDelta = {};
                if (draggedArrow && !e.solids.isEmpty()) {
                    draggedArrow.reset();
                    if (!delta.isNull()) e.transformSelection(delta,0,MapEditor::SelectionGesture::Axis);
                    if (!e.pendingSelection) e.updateViews();
                    return;
                }
                if (shiftCopy == ShiftCopy::Dragging) {
                    if (!delta.isNull()) e.duplicateSolids(delta);
                } else if (clickTarget && delta.isNull() &&
                    QLineF(press, ev->position()).length() < QApplication::startDragDistance()) {
                    e.selectHit(clickTarget->first, clickTarget->second, false, false);
                    clickTarget.reset();
                } else if (pressedObject.second < 0 && e.solids.isEmpty()) {
                    const int id = pressedObject.first;
                    const auto axis = draggedArrow;
                    draggedArrow.reset();
                    const auto row = draft->rowOfEntity(id);
                    if (!delta.isNull() && id == e.entity && row >= 0) {
                        const auto& fields = draft->document().entities()[row].pairs;
                        for (int i = 0; i < fields.size(); ++i) {
                            if (draft->display(fields[i].key) != "origin") continue;
                            const auto target = dragAnchor + delta;
                            QString origin = position(target);
                            if (axis) {
                                auto coordinates = draft->firstValue(id,"origin").simplified().split(' ');
                                coordinates[axis->axis] = QString::number(target[axis->axis],'g',9);
                                origin = coordinates.join(' ');
                            }
                            QElapsedTimer commitClock;
                            if (traceFrames) commitClock.start();
                            const auto result = draft->apply(draft->revision(), {{PairAction::Set, id, draft->pairId(id,i),
                                                                                 "origin", origin}});
                            const auto applyUs = traceFrames ? commitClock.nsecsElapsed()/1000 : 0;
                            const QScopedValueRollback moving(e.movedPoint,
                                kind!=Perspective && result && result.value() ? id : -1);
                            e.changed(result);
                            if (traceFrames) qInfo("point apply_us=%lld refresh_us=%lld",applyUs,
                                                   commitClock.nsecsElapsed()/1000-applyUs);
                            if (result && kind == Perspective) e.choose(id,-1);
                            break;
                        }
                    }
                } else if (!delta.isNull())
                    e.transformSelection(delta, 0, MapEditor::SelectionGesture::Drag);
                else if (repeatSelectionClick) {
                    switch (e.handleMode) {
                    case HandleMode::Scale: e.setHandleMode(HandleMode::Rotate); break;
                    case HandleMode::Rotate: e.setHandleMode(HandleMode::Shear); break;
                    case HandleMode::Shear: e.setHandleMode(HandleMode::Scale); break;
                    }
                } else if (QLineF(press, ev->position()).length() < QApplication::startDragDistance())
                    e.selectHit(pressedObject.first, pressedObject.second, false, true);
                if (!e.pendingSelection) e.updateViews();
                return;
            }
            if (addToSelection)
                return;
        }
        if (adjustingBounds) {
            adjustingBounds = false;
            unsetCursor();
            if (!e.boundsPreview || e.pendingPrimitiveAxis) {
                updateHoverCursor(ev->position(), ev->modifiers());
                return;
            }
            e.boundsPreview.reset();
            const auto transform = std::exchange(e.handlePreview, std::nullopt);
            if (transform && (!transform->linear().isIdentity() || !transform->offset.isNull()) &&
                gestureDocument == e.document && gestureRevision == e.revision) {
                const auto points = e.handleMode==HandleMode::Scale ? e.regionPoints : QSet<int>{};
                if (e.solids.size()>=denseOutlineThreshold && e.scene.brushes.size()>256) {
                    e.startSelectionEdit({},MapEditor::SelectionAction::Transform,
                        componentEdit(e.solids,*transform,points),
                        e.handleMode==HandleMode::Scale ? &*transform : nullptr);
                    updateHoverCursor(ev->position(),ev->modifiers());
                    return;
                }
                e.finishSelectionEdit(BrushSelection::transformComponents(*draft,e.scene,e.solids,*transform,nullptr,points),points);
            }
            e.updateViews();
            updateHoverCursor(ev->position(), ev->modifiers());
            return;
        }
        if (e.tool->currentIndex() == ClipBrush)
            return;
        if (e.tool->currentIndex() == Vertex) {
            if (marquee) {
                marquee = false;
                const auto box = QRectF(press,ev->position()).normalized();
                if (box.width() >= 4 && box.height() >= 4) {
                    VertexLookup selected(std::move(e.selectedVertices));
                    for (const auto& group : std::as_const(vertexGeometry().groups)) {
                        if (outsideGrid(group,box)) continue;
                        for (const auto& h : group.markers)
                            if (box.contains(screen(h.center())))
                                for (auto v : {h.a,h.b})
                                    selected.appendUnique(v,nearVertex);
                    }
                    e.selectedVertices = std::move(selected).takePoints();
                } else if (!addToSelection) e.choose(-1,-1);
                e.updateViews();
                return;
            }
            if (!e.handles.isEmpty()) {
                auto selected = e.handles;
                const auto offset = e.handleDelta;
                // A rigid preview has no pending edit. Preserve the checked
                // geometry for refresh when the entire world is available.
                bool committed = false;
                if (e.shapePreview && !e.pendingShape && !offset.isNull()) {
                    if (gestureDocument!=draft->documentId() || gestureRevision!=draft->revision()) {
                        cancelVertexPreparation();
                        e.clearShape();
                        return;
                    }
                    const auto& motion = vertexGeometry().classify(e.handles);
                    if (motion.rigid && motion.affected.size()>=512) {
                        QElapsedTimer timer;
                        timer.start();
                        BrushScene prepared;
                        const bool prefetched = bool(vertexPreparation);
                        const auto result = publishVertexTranslation(*draft,motion.affected,offset,prepared);
                        if (!result) {
                            e.showShape(result.error());
                        } else if (result.value()) {
                            const auto writeUs = timer.nsecsElapsed()/1000;
                            // The validated scene replaces the entire preview.
                            // Release its detached polygons off the input thread.
                            selectionEditPool()->start([old=std::move(e.shapePreview->brushes)] {});
                            QScopedValueRollback ready(e.preparedBrushScene,&prepared);
                            committed = e.finishShapeCommit(result,e.solids);
                            if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                                qInfo("vertex release write_us=%lld refresh_us=%lld prefetched=%d",writeUs,
                                      timer.nsecsElapsed()/1000-writeUs,int(prefetched));
                        } else stageVertexDrag();
                    } else stageVertexDrag();
                }
                if (e.pendingShape) {
                    if (!e.commitShape()) return;
                    committed = true;
                }
                if (committed) {
                    for (auto& vertex : selected) vertex += offset;
                } else e.clearShape();
                e.selectedVertices = std::move(selected);
                e.updateViews();
            }
            return;
        }
        if (e.tool->currentIndex() == PointEntity) {
            const auto type = e.pointClass->currentText();
            if (type.isEmpty() || gestureDocument != draft->documentId() || gestureRevision != draft->revision()) return;
            const auto target = kind == Perspective
                ? surfacePlacementOrigin(ev->position(), type)
                : std::optional{world(ev->position())};
            if (!target) return;
            const auto origin = position(*target, kind == Perspective ? std::numeric_limits<float>::max_digits10 : -1);
            auto result = draft->createPoint(draft->revision(), pointCreationFields(type, origin));
            if (!result)
                e.hint->setText(result.error().message);
            else {
                e.studio.refreshDraft();
                e.choose(result.value(), -1);
                if (e.toolPractice && kind == Top) e.toolPractice->passed(PointEntity);
            }
        } else if (kind != Perspective && e.tool->currentIndex() == Box && e.boundsPreview) {
            const auto end = world(ev->position());
            if (startWorld[horizontal()] == end[horizontal()] || startWorld[vertical()] == end[vertical()]) {
                e.clearShape();
                return;
            }
            e.refreshDoorLesson();
            e.updateViews();
        }
    }
    void contextMenuEvent(QContextMenuEvent* ev) override {
        if (!walking && ev->reason() == QContextMenuEvent::Keyboard)
            e.openSelectionMenu(mapToGlobal(rect().center()),this);
        ev->accept();
    }
    void zoom(float steps, QPointF anchor) {
        const auto previousCenter = gridCenter;
        const float previous = scale;
        scale = std::clamp(scale * std::pow(1.25f, steps), minimumGridScale(), 32.f);
        const float offset = 1.f / previous - 1.f / scale;
        gridCenter[horizontal()] += float(anchor.x() - width() * 0.5) * offset;
        gridCenter[vertical()] -= float(anchor.y() - height() * 0.5) * offset;
        clampCenter();
        showCoordinates(anchor);
        updateGridNavigation(previousCenter, previous != scale);
    }
    void wheelEvent(QWheelEvent* ev) override {
        if (grabMove) {
            const float steps = ev->angleDelta().y()/120.f;
            grabMove->distance = std::clamp(grabMove->distance - steps*gridSize(),8.f,262144.f);
            updateGrab();
            ev->accept();
            return;
        }
        static const bool traceWheel = qEnvironmentVariableIsSet("GAMS_PRESENT_TRACE");
        if (traceWheel && kind == Perspective) qInfo("r12wheel %.9f %d",interactionTime(),ev->angleDelta().y());
        if (walking) {
            const int delta = ev->angleDelta().y();
            if (delta != 0) {
                if ((wheelRemainder < 0) != (delta < 0)) wheelRemainder = 0;
                wheelRemainder += delta;
                const int steps = wheelRemainder / 120;
                wheelRemainder %= 120;
                for (int i = 0; i < std::abs(steps); ++i)
                    tapWalkInput(steps > 0 ? WalkControls::wheelUp : WalkControls::wheelDown);
            }
            ev->accept();
            return;
        }
        float n = ev->angleDelta().y() / 120.f;
        if (kind == Perspective && e.mouseNavigation) {
            camera.eye += camera.forward() * n * 24;
            cameraMoved(true);
        }
        else if (kind != Perspective)
            zoom(n, ev->position());
        if (e.pointLinkButton->isChecked()) hoverPointLink(pointLinkVertex(ev->position()));
        showCoordinates(ev->position());
        // cameraMoved already requested (or scheduled) the perspective frame.
        if (kind != Perspective || !e.mouseNavigation) requestFrame();
        ev->accept();
    }
    bool event(QEvent* event) override {
        if (grabMove && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
            auto* key = static_cast<QKeyEvent*>(event);
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                const auto code = key->key();
                if (code == Qt::Key_Escape) finishGrab(false);
                else if (!(key->modifiers() & ~Qt::KeypadModifier)) {
                    switch (code) {
                    case Qt::Key_G: case Qt::Key_Return: case Qt::Key_Enter: finishGrab(true); break;
                    case Qt::Key_W: case Qt::Key_A: case Qt::Key_S: case Qt::Key_D: setFlightKey(code,true); break;
                    case Qt::Key_R: finishGrab(false); startRotation(); break;
                    }
                }
            }
            event->accept();
            return true;
        }
        if (walking && !walkPaused && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
            navigationKey(static_cast<QKeyEvent*>(event), event->type() == QEvent::KeyPress))
            return true;
        if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
            !walking && !rotation && !pendingMarquee && dragging == Qt::NoButton && e.layerMenu && e.layerMenu->isEnabled()) {
            const auto* key = static_cast<QKeyEvent*>(event);
            int number = key->key() - Qt::Key_0;
#ifdef Q_OS_WIN
            // Some Windows layouts report the shifted symbol (e.g. '!') instead of the digit.
            if (key->nativeVirtualKey() >= '0' && key->nativeVirtualKey() <= '4')
                number = int(key->nativeVirtualKey() - '0');
#endif
            if (number >= 0 && number <= 4) {
                const auto mods = key->modifiers() & ~Qt::KeypadModifier;
                const bool store = number && mods == (Qt::ControlModifier | Qt::ShiftModifier);
                // Preserve the existing Ctrl+3 / Ctrl+4 view commands for unassigned slots.
                const bool recall = mods == Qt::ControlModifier &&
                    (number < 3 || e.layers.groups.contains(e.numberedGroupName(number)));
                if (store || recall) {
                    if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                        if (store) e.storeNumberedGroup(number);
                        else e.showNumberedGroup(number);
                    }
                    event->accept();
                    return true;
                }
            }
        }
        if (rotation && event->type() == QEvent::ShortcutOverride) {
            const auto* key = static_cast<QKeyEvent*>(event);
            const int code = key->key();
            const bool editingKey = (code >= Qt::Key_X && code <= Qt::Key_Z) ||
                (code >= Qt::Key_0 && code <= Qt::Key_9) || code == Qt::Key_T || code == Qt::Key_Period ||
                code == Qt::Key_Minus || code == Qt::Key_Enter || code == Qt::Key_Return ||
                code == Qt::Key_Backspace || code == Qt::Key_Escape;
            if (editingKey && !(key->modifiers() & ~Qt::KeypadModifier)) { event->accept(); return true; }
        }
        if ((event->type()==QEvent::ShortcutOverride || event->type()==QEvent::KeyPress) &&
            !walking && e.strokeFinished && e.stroke && (e.extensionSelected() || e.stroke->terrain!=StrokeTerrain::None)) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo)) {
                if (event->type()==QEvent::KeyPress && dragging==Qt::NoButton)
                    e.undo(key->matches(QKeySequence::Redo));
                event->accept();
                return true;
            }
            if (key->key()==Qt::Key_Delete && !(key->modifiers() & ~Qt::KeypadModifier)) {
                // Claim Delete before the window's object-deletion shortcut.
                if (event->type()==QEvent::KeyPress && dragging==Qt::NoButton && !key->isAutoRepeat())
                    deleteStrokePoint();
                event->accept();
                return true;
            }
        }
        if (walking && event->type() == QEvent::ShortcutOverride) {
            const int key = static_cast<QKeyEvent*>(event)->key();
            const auto& bindings = e.walkControls.keys;
            if (key == Qt::Key_Escape || std::any_of(bindings.begin(), bindings.end(),
                    [key](const auto& inputs) { return inputs.contains(key); })) {
                event->accept();
                return true;
            }
        }
        if (e.tabletPen && (event->type() == QEvent::TabletPress || event->type() == QEvent::TabletMove ||
                            event->type() == QEvent::TabletRelease)) {
            auto* pen = static_cast<QTabletEvent*>(event);
            const auto type = event->type() == QEvent::TabletPress ? QEvent::MouseButtonPress :
                              event->type() == QEvent::TabletRelease ? QEvent::MouseButtonRelease : QEvent::MouseMove;
            QMouseEvent mouse(type, pen->position(), pen->globalPosition(), pen->button(), pen->buttons(), pen->modifiers());
            QWidget::event(&mouse);
            event->accept();
            return true;
        }
        if (event->type() == QEvent::KeyPress && !walking && dragging == Qt::NoButton) {
            const auto* key = static_cast<QKeyEvent*>(event);
            if ((key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) &&
                !(key->modifiers() & ~Qt::ShiftModifier)) {
                QList<int> modes = kind == Perspective ? ViewportLayout::perspectiveModes() : QList<int>{1, 2, 3};
                if (!e.workspace->rayAvailable()) modes.removeAll(ViewportLayout::rayMode);
                const int step = key->key() == Qt::Key_Backtab || key->modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1;
                setMode(modes[(modes.indexOf(property("viewMode").toInt()) + modes.size() + step) % modes.size()]);
                showCoordinates(mapFromGlobal(QCursor::pos()));
                event->accept();
                return true;
            }
        }
        return QWidget::event(event);
    }
    struct PointOrigin { int id, field; QStringList parts; BrushRotation::Vec position; };
    QSet<int> selectedPoints() const {
        auto points = e.regionPoints;
        if (e.solids.isEmpty() && points.isEmpty() && e.entity >= 0) points.insert(e.entity);
        return points;
    }
    std::optional<QList<PointOrigin>> pointOrigins(const MapDraft& draft, const QSet<int>& points) const {
        QList<PointOrigin> origins;
        const auto& doc = draft.document();
        for (const int id : points) {
            if (!draft.editable(id) || draft.firstValue(id,"classname") == "worldspawn") return {};
            const auto& owner = doc.entities().at(draft.rowOfEntity(id));
            const auto it = std::find_if(owner.pairs.cbegin(),owner.pairs.cend(),[&](const auto& pair) {
                return doc.view(pair.key) == "origin";
            });
            if (!owner.brushes.isEmpty() || it == owner.pairs.cend()) return {};
            const auto value = parseMapVector(doc.view(it->value));
            if (!value) { e.hint->setText(value.error().message); return {}; }
            origins.append({id,int(it-owner.pairs.cbegin()),draft.display(it->value).simplified().split(' '),value.value()});
        }
        return origins;
    }
    void applyPointMove(MapDraft& draft, QSet<int> points, QList<PointOrigin> origins, BrushRotation::Vec delta) {
        // Validate the whole selection before writing. Preserve unmodified components verbatim.
        QList<PairEdit> edits;
        for (auto& origin : origins) {
            for (int axis=0; axis<3; ++axis) {
                if (delta[axis] == 0) continue;
                const double target = origin.position[axis] + delta[axis];
                if (!std::isfinite(target) || std::abs(target) > 65535) {
                    e.hint->setText(uiText("实体 origin 超出坐标范围。"));
                    return;
                }
                origin.parts[axis] = QString::number(target,'g',17);
            }
            edits.append({PairAction::Set,origin.id,draft.pairId(origin.id,origin.field),"origin",origin.parts.join(' ')});
        }
        if (edits.isEmpty()) return;
        const auto result = draft.apply(draft.revision(),edits);
        const int single = edits.size() == 1 ? edits.first().entityId : -1;
        const QScopedValueRollback moving(e.movedPoint,result && result.value() ? single : -1);
        e.changed(result);
        if (result && result.value()) {
            if (single >= 0) e.choose(single,-1);
            else e.setSelection({},-1,{},false,std::move(points));
        }
    }
    void nudgeObjects(MapDraft& draft, int axis, int direction) {
        auto points = selectedPoints();
        auto origins = pointOrigins(draft,points);
        if (!origins) return;
        std::optional<double> edge;
        if (e.selectionBounds) {
            const auto bounds = displayedBounds(static_cast<SelectionWatcher*>(e.pendingSelection.data()));
            edge = direction > 0 ? bounds.high[axis] : bounds.low[axis];
        }
        for (const auto& origin : *origins) {
            const double shown = origin.position[axis] + e.selectionDelta[axis];
            if (!edge || (direction > 0 ? shown > *edge : shown < *edge)) edge = shown;
        }
        const double step = gridSize();
        double distance = direction * step;
        if (e.gridSnap && e.snapSelection && edge && step > 0) {
            const double line = direction > 0 ? std::floor(*edge / step) + 1 : std::ceil(*edge / step) - 1;
            distance = line * step - *edge;
        }
        if (!e.solids.isEmpty()) {
            QVector3D delta;
            delta[axis] = float(distance);
            e.transformSelection(delta,0);
            return;
        }
        BrushRotation::Vec delta{};
        delta[axis] = distance;
        applyPointMove(draft,std::move(points),std::move(*origins),delta);
    }
    void keyPressEvent(QKeyEvent* ev) override {
        if (kind == Perspective && ev->key() == Qt::Key_F3 && !ev->modifiers()) {
            auto* profiler = ViewProfiler::on(this);
            if (!profiler) profiler = new ViewProfiler(this);
            if (profiler->isVisible()) profiler->close();
            else { profiler->show(); requestFrame(); }
            return;
        }
        if (kind == Perspective && ev->modifiers() == (Qt::ControlModifier | Qt::AltModifier) &&
            (ev->key() == Qt::Key_BracketLeft || ev->key() == Qt::Key_BracketRight)) {
            const bool farther = ev->key() == Qt::Key_BracketRight;
            const int current = int(camera.farClip);
            int value = current;
            if (farther && current) {
                value = 0;
                for (int step = 512; step <= 32768; step *= 2)
                    if (step > current) { value = step; break; }
            } else if (!farther) {
                for (int step = 32768; step >= 512; step /= 2)
                    if (!current || step < current) { value = step; break; }
            }
            if (value == current) return;
            userPreferences::store().setValue("editor/render/farClip",value);
            userPreferences::store().setValue("editor/render/preset",4);
            for (auto* widget : e.workspace->allViews()) {
                auto* pane = static_cast<MapViewport*>(widget);
                pane->camera.farClip = pane->beforeWalk.farClip = float(value);
                if (pane->kind == Perspective) pane->requestFrame();
            }
            return;
        }
        if (!walking && ev->key() == Qt::Key_Escape && e.interiorTexture && e.interiorTexture->cancel()) return;
        if (!walking && ev->key() == Qt::Key_Escape && e.carveReview && e.carveReview->cancel()) return;
        if (e.ruler->isChecked() && ev->key() == Qt::Key_Escape) {
            e.ruler->setChecked(false);
            updateHoverCursor(last, ev->modifiers());
            return;
        }
        if (ev->key()==Qt::Key_G && !ev->modifiers() && !ev->isAutoRepeat() && startGrab()) {
            ev->accept();
            return;
        }
        if (rotationKey(ev)) { ev->accept(); return; }
        if (e.pointLinkButton->isChecked() && ev->key() == Qt::Key_Escape) {
            e.pointLinkButton->setChecked(false);
            updateHoverCursor(last, ev->modifiers());
            return;
        }
        if (e.editingRidge && ev->key()==Qt::Key_Escape) {
            cancelMouseGesture();
            e.tool->setCurrentIndex(Select);
            return;
        }
        if (ev->key() == Qt::Key_Control && underMouse())
            updateHoverCursor(mapFromGlobal(QCursor::pos()), ev->modifiers() | Qt::ControlModifier);
        if (e.editingSegments()) {
            if (ev->key() == Qt::Key_Escape) { e.clearShape(); return; }
            if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) { e.applySelectedSegments(); return; }
        }
        if (ev->key() == Qt::Key_Escape && scaleDrag) { cancelMouseGesture(); return; }
        if (ev->key() == Qt::Key_Escape) e.pendingCut.reset();
        if (pendingMarquee && (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter || ev->key() == Qt::Key_Escape)) {
            auto selection = std::move(*pendingMarquee);
            pendingMarquee.reset();
            if (ev->key() != Qt::Key_Escape && gestureDocument == e.document && gestureRevision == e.revision)
                e.selectRegion(std::move(selection), addToSelection);
            requestFrame();
            return;
        }
        if (kind != Perspective && dragging == Qt::NoButton) {
            if (ev->key() == Qt::Key_Space && ev->modifiers() == Qt::NoModifier) {
                spaceHeld = true;
                setCursor(Qt::OpenHandCursor);
                return;
            }
            const auto mods = ev->modifiers() & ~Qt::KeypadModifier;
            const bool plus = ev->key() == Qt::Key_Plus || ev->key() == Qt::Key_Equal;
            if ((mods == Qt::NoModifier || (plus && mods == Qt::ShiftModifier)) &&
                (plus || ev->key() == Qt::Key_Minus)) {
                auto anchor = mapFromGlobal(QCursor::pos());
                zoom(plus ? 1.f : -1.f, rect().contains(anchor) ? anchor : rect().center());
                return;
            }
        }
        if (!walking && ev->key() == Qt::Key_Escape && dragging == Qt::LeftButton && !panning) {
            cancelMouseGesture();
            e.clearShape();
            return;
        }
        if (!walking && !e.pathNodes.isEmpty() && (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)) {
            e.finishPath();
            return;
        }
        if (!walking && e.pendingPrimitiveAxis && (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)) {
            if (dragging == Qt::NoButton)
                e.confirmPrimitive();
            return;
        }
        if (!walking && (e.pendingPrimitiveAxis || e.boundsPreview || !e.pathNodes.isEmpty() || marquee) && ev->key() == Qt::Key_Escape) {
            marquee = false;
            dragging = Qt::NoButton;
            e.clearShape();
            return;
        }
        if (!walking && (e.cutLine || !e.handles.isEmpty() || !e.selectedVertices.isEmpty() || e.placing())) {
            if (ev->key() == Qt::Key_Escape) {
                e.clearShape();
                e.hint->setText(uiText("已取消本次几何编辑。"));
                return;
            }
            if (e.cutLine && (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)) {
                e.commitShape();
                return;
            }
        }
        if (!walking && dragging == Qt::NoButton && !e.curves.isEmpty() &&
            e.confirmCurvesButton->isEnabled() && (ev->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
            if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter) {
                e.confirmCurvesButton->click();
                return;
            }
            if (ev->key() == Qt::Key_Escape) {
                e.clearCurvesButton->click();
                return;
            }
        }
        if (!walking && ev->key() == Qt::Key_Escape && e.escapeClears) {
            e.choose(-1, -1);
            return;
        }
        const auto tool = e.tool->currentIndex();
        const bool nudgeObject = tool == Select && (!e.solids.isEmpty() || !e.regionPoints.isEmpty() || e.entity >= 0);
        if (kind != Perspective && (nudgeObject || (tool == Vertex && e.arrowNudge)) && dragging == Qt::NoButton &&
            !pendingMarquee && !e.placing() && !e.editingSegments() &&
            (ev->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
            int axis = -1, direction = 0;
            switch (ev->key()) {
            case Qt::Key_Left: axis = horizontal(); direction = -1; break;
            case Qt::Key_Right: axis = horizontal(); direction = 1; break;
            case Qt::Key_Up: axis = vertical(); direction = 1; break;
            case Qt::Key_Down: axis = vertical(); direction = -1; break;
            }
            if (auto* draft = e.studio.activeDraft(); axis >= 0 && draft) {
                if (nudgeObject) nudgeObjects(*draft,axis,direction);
                else if (!e.solids.isEmpty() && !e.selectedVertices.isEmpty()) {
                    QVector3D delta;
                    delta[axis] = direction * gridSize();
                    auto vertices = e.selectedVertices;
                    e.showShape(BrushReshape::dragSelection(*draft, e.scene, e.solids, vertices, delta,e.strictVertices,e.weldVertices,e.vertexUvLock,e.mergeCoplanar));
                    if (e.pendingShape && e.commitShape()) {
                        for (auto& vertex : vertices) vertex += delta;
                        e.selectedVertices = std::move(vertices);
                        e.updateViews();
                    }
                }
                return;
            }
        }
        if (kind != Perspective) {
            QWidget::keyPressEvent(ev);
            return;
        }
        if (walking && ev->key() == Qt::Key_Escape) {
            e.preview();
            return;
        }
        if (walking) {
            if (!ev->isAutoRepeat()) pressWalkInput(ev->key());
            ev->accept();
            return;
        }
        if (ev->key() != Qt::Key_W && ev->key() != Qt::Key_S && ev->key() != Qt::Key_A && ev->key() != Qt::Key_D) {
            QWidget::keyPressEvent(ev);
            return;
        }
        if (!ev->isAutoRepeat()) setFlightKey(ev->key(),true);
    }
    void keyReleaseEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_Control && underMouse())
            updateHoverCursor(mapFromGlobal(QCursor::pos()), ev->modifiers() & ~Qt::ControlModifier);
        if (ev->key() == Qt::Key_Space && !ev->isAutoRepeat() && spaceHeld) {
            spaceHeld = false;
            if (!panning) {
                unsetCursor();
                refreshHoverCursor();
            }
        }
        if (!ev->isAutoRepeat()) {
            if (walking) keys.remove(ev->key());
            else if (kind == Perspective) setFlightKey(ev->key(),false);
        }
    }
    void focusOutEvent(QFocusEvent* ev) override {
        releaseWalkMouse();
        pendingMarquee.reset();
        spaceHeld = false;
        interruptMouseGesture();
        unsetCursor();
        clearNavigationInput();
        QWidget::focusOutEvent(ev);
    }
    RenderStyle renderStyle() const {
        switch (property("viewMode").toInt()) {
        case 4: return RenderStyle::Wireframe;
        case 5: return RenderStyle::Flat;
        case 6: return RenderStyle::Textured;
        case 7: return RenderStyle::LightmapGrid;
        case 8: return RenderStyle::SmoothingGroups;
        case ViewportLayout::traditionalMode: return RenderStyle::LegacyLighting;
        case ViewportLayout::rayMode: return RenderStyle::RayLighting;
        default: return RenderStyle::Shaded;
        }
    }
    void showCoordinates(QPointF cursor) {
        if (!e.cursorStatus) return;
        if (kind == Perspective)
            e.cursorStatus->setText(uiText("相机  %1").arg(position(camera.eye)));
        else {
            const auto p = world(cursor);
            e.cursorStatus->setText(uiText("%1 %2   %3 %4    缩放 %5×")
                .arg(QChar("XYZ"[horizontal()])).arg(p[horizontal()])
                .arg(QChar("XYZ"[vertical()])).arg(p[vertical()]).arg(scale, 0, 'f', 2));
        }
    }
};
void MapEditor::refreshFgd() {
    syncPropertyWindow(true);
    if (questions && questions->isVisible()) questions->sync(true);
    refreshEntityGuide(true);
    refreshPointClasses();
    const auto choices = bindableBrushClasses();
    const auto selected = brushClass->currentText();
    {
        const QSignalBlocker block(brushClass);
        brushClass->clear();
        brushClass->addItems(choices);
        brushClass->setCurrentText(selected);
    }
    refreshFgdSources(*brushClass, studio.catalog());
    refreshFgdSources(*pointClass, studio.catalog());
    models.preloadFgdAssets(studio.fgdPaths());
    fgdPreload.setFuture(models.preloadLocalFgdAssets(studio.catalog()));
    if (const auto* draft = studio.activeDraft(); draft && draft->documentId() == document) {
        scene.refreshTeleportDirections(*draft, studio.catalog());
        refreshModels(*draft);
        refreshLanguageLabels();
    }
}
void MapEditor::refreshPointClasses() {
    const QString selected = pointClass->currentText();
    QStringList names;
    if (studio.fgdPaths().isEmpty()) {
        names = {"info_player_start", "light", "info_target", "info_player_deathmatch"};
        names += pointTriggerClasses();
    } else {
        // The catalog is keyed by lowercase name, so this is already in alphabetical order.
        for (const auto& cls : studio.catalog().classes())
            if (cls.kind == "pointclass" && cls.name.compare("worldspawn", Qt::CaseInsensitive) != 0)
                names << cls.name;
    }
    pointClass->clear();
    pointClass->setPlaceholderText(uiText("当前 FGD 没有点实体"));
    pointClass->addItems(names);
    pointClass->setEnabled(!names.isEmpty());
    const auto preferred = userPreferences::store().value("editor/defaultPointClass", selected).toString();
    int index = pointClass->findText(preferred, Qt::MatchFixedString);
    if (index < 0) index = pointClass->findText(selected, Qt::MatchFixedString);
    pointClass->setCurrentIndex(index >= 0 ? index : (names.isEmpty() ? -1 : 0));
}
MapEditor::~MapEditor() {
    if (pendingSelection) {
        qApp->removeEventFilter(this);
        pendingSelection->cancel();
    }
    mapMemory::documentReleased(scene.brushes.size(),mapMemory::Release::Close);
}
ShapeLibrary MapEditor::entityLibrary() const {
    return entityKitLibrary(shapeLibraryDirectory_);
}
MapEditor::MapEditor(EntityStudio& model, QWidget* parent, QString shapeLibraryDirectory)
    : QWidget(parent), studio(model),
      shapeLibraryDirectory_(shapeLibraryDirectory.isEmpty()
          ? defaultShapeLibraryDirectory()
          : std::move(shapeLibraryDirectory)) {
    strokePreviewTimer.setSingleShot(true);
    strokePreviewTimer.setInterval(16);
    connect(&strokePreviewTimer, &QTimer::timeout, this, &MapEditor::refreshStroke);
    setObjectName("mapEditor");
    models.editorIcons = false;
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 4);
    workspace = new ViewportLayout([this](int mode) {
        auto* pane = new MapViewport(*this, mode >= 4 ? Perspective : View(mode));
        if (workspace) pane->updateRayOption(workspace->rayAvailable());
        pane->setMode(mode);
        if (views.size() < 4) views << pane;
        else {
            pane->setObjectName("independentMapView");
            pane->camera = views.first()->camera;
            pane->lookDistance = views.first()->lookDistance;
            const auto* source = views[mode >= 4 ? 0 : mode];
            pane->scale = source->scale;
            pane->gridCenter = source->gridCenter;
            pane->addActions(views.first()->actions());
            pane->configureRendering();
        }
        return pane;
    }, [](QWidget* pane, int mode) { static_cast<MapViewport*>(pane)->setMode(mode); }, this);
    setRayAvailable(bool(views.first()->viewportRayDevice()));
    layout->addWidget(workspace, 1);
    auto* bar = new QToolBar(uiText("视图工具栏"), workspace);
    bar->setObjectName("viewToolsBar");
    workspace->addToolBar(Qt::TopToolBarArea, bar);
    tool = new QComboBox;
    tool->addItems({uiText("选择 / 移动"), uiText("绘制方块"), uiText("放置实体"), uiText("裁切固体"), uiText("顶点编辑"), uiText("纹理应用模式"), uiText("吸取面纹理"),
                    uiText("放置贴花"), uiText("绘制路径"), uiText("放大镜"),uiText("相机")});
    tool->setObjectName("editorTool");
#ifdef GAMS_QA_TRACE
    connect(tool,&QComboBox::currentIndexChanged,this,[this](int index) {
        if (auto* log = QaTrace::forWidget(this)) log->action("tool",index);
    });
#endif
    tool->setParent(this);
    tool->hide();
    bar->addWidget(new QLabel(uiText("网格")));
    grid = new QComboBox;
    grid->addItems({"1", "2", "4", "8", "16", "32", "64", "128", "256", "512"});
    grid->setCurrentText("16");
    grid->setObjectName("editorGrid");
    bar->addWidget(grid);
    auto* lines = new QToolButton;
    lines->setText(uiText("网格线"));
    lines->setCheckable(true);
    lines->setChecked(true);
    lines->setObjectName("showGridLines");
    auto viewportShortcut = [this](QAction* action, const QKeySequence& shortcut) {
        action->setShortcut(shortcut);
        action->setShortcutContext(Qt::WidgetShortcut);
        for (auto* view : views) view->addAction(action);
    };
    auto* toggleGrid = new QAction(uiText("显示或隐藏网格线"), this);
    toggleGrid->setObjectName("toggleGridLines");
    viewportShortcut(toggleGrid, QKeySequence("Shift+R"));
    connect(toggleGrid, &QAction::triggered, lines, &QToolButton::click);
    lines->setToolTip(uiText("显示或隐藏网格线 (Shift+R)"));
    bar->addWidget(lines);
    connect(lines, &QToolButton::toggled, this, [this](bool on) {
        showGrid = on;
        updateViews();
    });
    for (int d : {-1, 1}) {
        auto* step = new QToolButton;
        auto* changeGrid = new QAction(d < 0 ? "−" : "+", step);
        viewportShortcut(changeGrid, QKeySequence(d < 0 ? Qt::Key_BracketLeft : Qt::Key_BracketRight));
        changeGrid->setToolTip(d < 0 ? uiText("减小吸附间距 ([)") : uiText("增大吸附间距 (])"));
        changeGrid->setObjectName(d < 0 ? "smallerGrid" : "largerGrid");
        step->setDefaultAction(changeGrid);
        bar->addWidget(step);
        connect(changeGrid, &QAction::triggered, this, [this, d] {
            grid->setCurrentIndex(std::clamp(grid->currentIndex() + d, 0, grid->count() - 1));
        });
    }
    auto* names = new QToolButton;
    names->setObjectName("showEntityNames");
    names->setText(uiText("实体名"));
    names->setCheckable(true);
    names->setChecked(true);
    names->setToolTip(uiText("二维显示实体类别和名称。三维优先显示选中实体的名称，其他名称仅在 512 单位内显示。"));
    bar->addWidget(names);
    connect(names, &QToolButton::toggled, this, [this](bool on) {
        showEntityNames = on;
        updateViews();
    });
    auto* fit = new QPushButton(uiText("全图"));
    fit->setObjectName("lessonFitMap");
    bar->addWidget(fit);
    walkButton = new QPushButton(walkButtonText(walkControls.game, false));
    walkButton->setObjectName("walkPreviewButton");
    bar->addWidget(walkButton);
    modelWarning = bar->addAction(uiText("模型负载预检"), this, &MapEditor::showModelLoad);
    modelWarning->setObjectName("modelPreloadWarning");
    modelWarning->setVisible(false);
    clipSide = new QComboBox;
    clipSide->setObjectName("clipSide");
    clipSide->addItems({uiText("保留箭头侧"), uiText("保留另一侧"), uiText("保留两侧")});
    auto* clipControl = bar->addWidget(clipSide);
    connect(clipSide, &QComboBox::currentIndexChanged, this, [this] { updateCut(); });
    connect(clipSide, &QComboBox::activated, this, [this] {
        if (cutLine)
            focusPlane(cutLine->view);
    });
    filename = new QLabel;
    filename->setTextFormat(Qt::PlainText);
    bar->addWidget(filename);
    auto* rail = new QToolBar(uiText("制图工具栏"), workspace);
    rail->setObjectName("mapToolsBar");
    rail->setIconSize({26, 26});
    workspace->addToolBar(Qt::LeftToolBarArea, rail);
    toolActions = new QActionGroup(this);
    for (const int i : {Select, Magnify, CameraTool, PointEntity, Box, FacePaint, SampleTexture, Decal, ClipBrush, Vertex, Path}) {
        QPixmap pix(28, 28);
        pix.fill(Qt::transparent);
        QPainter icon(&pix);
        icon.setRenderHint(QPainter::Antialiasing);
        icon.setPen(QPen(QColor("#334450"), 1.5));
        icon.setBrush(QColor("#dee5e9"));
        if (i == Select)
            icon.drawPolygon(QPolygonF{{6, 3}, {22, 14}, {14, 15}, {17, 23}, {13, 25}, {10, 17}, {6, 21}});
        else if (i == Magnify) {
            icon.drawEllipse(QRect(3, 3, 15, 15));
            icon.drawLine(16, 16, 25, 25);
            icon.drawLine(7, 10, 14, 10);
            icon.drawLine(10, 7, 10, 14);
        } else if(i==CameraTool) {
            icon.drawRoundedRect(QRect(3,7,22,16),2,2);
            icon.drawEllipse(QRect(9,10,9,9));
            icon.drawLine(6,5,13,5);
        } else if (i == Box) {
            icon.drawPolygon(QPolygonF{{3, 9}, {14, 3}, {25, 9}, {25, 20}, {14, 26}, {3, 20}});
            icon.drawPolyline(QPolygonF{{3, 9}, {14, 15}, {25, 9}});
            icon.drawLine(14, 15, 14, 26);
        } else if (i == PointEntity) {
            icon.drawEllipse(QRect(8, 3, 12, 14));
            icon.drawLine(10, 19, 18, 19);
            icon.drawLine(11, 22, 17, 22);
            icon.drawLine(13, 24, 15, 24);
        }
        if (i == ClipBrush) {
            icon.drawPolygon(QPolygonF{{3, 22}, {3, 7}, {21, 7}, {10, 22}});
            icon.setPen(QPen(QColor("#b75232"), 2));
            icon.drawLine(8, 25, 24, 3);
        } else if (i == Vertex) {
            QPolygonF corners{{5, 21}, {8, 7}, {22, 5}, {21, 21}};
            icon.drawPolygon(corners);
            icon.setBrush(QColor("#eeb058"));
            for (auto p : corners)
                icon.drawRect(QRectF(p - QPointF(2, 2), QSizeF(4, 4)));
        }
        if (i == FacePaint || i == SampleTexture || i == Decal) {
            icon.drawPolygon(QPolygonF{{3, 7}, {19, 3}, {25, 21}, {9, 25}});
            icon.setBrush(i == SampleTexture ? QColor("#589ee8") : QColor("#d27246"));
            if (i == Decal)
                icon.drawEllipse(QRect(9, 9, 10, 10));
            else if (i == FacePaint)
                icon.drawPolygon(QPolygonF{{7, 9}, {17, 6}, {19, 13}, {9, 16}});
            else {
                icon.drawLine(8, 20, 19, 8);
                icon.drawEllipse(QRect(16, 5, 6, 6));
            }
        } else if (i == Path) {
            QPolygonF links{{5, 21}, {13, 7}, {23, 15}};
            icon.drawPolyline(links);
            icon.setBrush(QColor("#68a873"));
            for (auto pt : links)
                icon.drawEllipse(pt, 3, 3);
        }
        icon.end();
        auto* act = toolActions->addAction(tool->itemText(i));
        act->setData(i);
        act->setWhatsThis(uiText(toolUsage[i]));
        static constexpr std::array<const char*, 11> toolIds{
            "selectTool", "blockTool", "pointTool", "clipBrushTool", "vertexTool", "facePaintTool",
            "sampleTextureTool", "decalTool", "pathTool", "magnifyTool", "cameraTool"};
        act->setObjectName(toolIds[i]);
        act->setIcon(QIcon(pix));
        act->setCheckable(true);
        act->setChecked(i == 0);
        if (*toolKeys[i]) {
            viewportShortcut(act, QKeySequence(toolKeys[i]));
            act->setToolTip(QString("%1 (%2)").arg(act->text(), toolKeys[i]));
        }
        rail->addAction(act);
        connect(act, &QAction::triggered, this, [this, i] {
            if (ruler) ruler->setChecked(false);
            if (i == ClipBrush && tool->currentIndex() == ClipBrush)
                clipSide->setCurrentIndex((clipSide->currentIndex()+1)%clipSide->count());
            else tool->setCurrentIndex(i);
        });
        connect(tool, &QComboBox::currentIndexChanged, act,
                [act, i](int index) { act->setChecked(i == index); });
    }
    auto* panel = new QWidget;
    propertiesDock = new QDockWidget(uiText("对象与属性"), workspace);
    propertiesDock->setObjectName("mapPropertiesDock");
    propertiesDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    propertiesDock->setWidget(panel);
    workspace->addDockWidget(Qt::RightDockWidgetArea, propertiesDock);
    workspace->resizeDocks({propertiesDock}, {222}, Qt::Horizontal);
    propertiesDock->toggleViewAction()->setShortcut(Qt::Key_F6);
    auto* side = new QVBoxLayout(panel);
    side->setContentsMargins(4, 0, 0, 0);
    // A changing selection adds property controls. Scroll the inspector instead
    // of moving the map under the cursor between a pick and a paste.
    auto* objectScroll = new QScrollArea(panel);
    objectScroll->setWidgetResizable(true);
    objectScroll->setFrameShape(QFrame::NoFrame);
    auto* objectPage = new QWidget;
    auto* objectColumn = new QVBoxLayout(objectPage);
    objectColumn->setContentsMargins(0,0,0,0);
    objectScroll->setWidget(objectPage);
    side->addWidget(objectScroll,1);
    auto* objects = new QGroupBox(uiText("新建对象"));
    objectColumn->addWidget(objects);
    auto* form = creationForm = new QFormLayout(objects);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    materials = new EditorMaterials(this);
    material = new QLineEdit("GRID");
    material->setObjectName("activeMaterial");
    material->setMaxLength(15);
    thickness = new QDoubleSpinBox;
    thickness->setObjectName("primitiveThickness");
    thickness->setDecimals(3);
    thickness->setRange(1, std::numeric_limits<float>::max());
    thickness->setValue(64);
    pointClass = new QComboBox;
    pointClass->setObjectName("editorPointClass");
    connect(pointClass, &QComboBox::currentTextChanged, this, &MapEditor::refreshDoorLesson);
    refreshPointClasses();
    primitive = new QComboBox;
    primitive->setObjectName("brushPrimitive");
    primitive->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    primitive->setMinimumContentsLength(6);
    auto addShape = [&](BrushPrimitive shape, const char* label) {
        primitive->addItem(uiText(label), int(shape));
    };
    addShape(BrushPrimitive::Block, "方块");
    addShape(BrushPrimitive::Wedge, "楔形（斜坡）");
    addShape(BrushPrimitive::Cylinder, "圆柱");
    addShape(BrushPrimitive::Cone, "锥体");
    addShape(BrushPrimitive::Sphere, "球体");
    addShape(BrushPrimitive::Rock, "岩石");
    addShape(BrushPrimitive::Arch, "拱门");
    addShape(BrushPrimitive::Cliff, "岩壁");
    addShape(BrushPrimitive::Mountain, "山体");
    primitive->addItem(uiText("自由画线"),freehandShape);
    primitive->setPlaceholderText(uiText("沿笔画续建"));
    primitive->addItem(uiText("文字 / PNG 图案"),patternShape);
    sides = new QSpinBox;
    sides->setObjectName("primitiveSides");
    sides->setRange(3, 32);
    sides->setValue(8);
    sides->setEnabled(false);
    auto* category = new QComboBox;
    category->setObjectName("creationCategory");
    category->addItems({uiText("基本几何"), uiText("点实体")});
    form->addRow(uiText("类别"), category);
    category->setPlaceholderText(uiText("（无类别）"));
    form->addRow(uiText("对象"), primitive);
    quickShapes = new QuickShapePanel(ShapeLibrary{QDir(shapeLibraryDirectory_)}, primitive, [this](BrushClipboard clip) {
        if (!studio.activeDraft()) return;
        tool->setCurrentIndex(Select);
        clearShape();
        pendingCut.reset();
        pasteSolids = std::move(clip);
        focusPlacementGrid();
    });
    form->addRow(quickShapes);
    form->addRow(uiText("边数 / 分段"), sides);
    rerollShape = new QPushButton(uiText("换个造型"));
    rerollShape->setObjectName("rerollShape");
    rerollShape->setFocusPolicy(Qt::NoFocus);
    form->addRow(rerollShape);
    rerollShape->hide();
    connect(rerollShape, &QPushButton::clicked, this, [this] {
        renewPrimitiveSeed();
        if (strokeFinished) refreshStroke();
        updateViews();
    });
    strokeWidth = new QDoubleSpinBox;
    strokeWidth->setObjectName("freehandWidth");
    strokeWidth->setRange(1,32768);
    strokeWidth->setValue(16);
    form->addRow(uiText("线宽"), strokeWidth);
    strokePointHeight = new QDoubleSpinBox;
    strokePointHeight->setObjectName("freehandPointHeight");
    strokePointHeight->setRange(0,std::numeric_limits<float>::max());
    strokePointHeight->setKeyboardTracking(false);
    strokePointHeight->setSpecialValueText(uiText("自动"));
    strokePointHeight->setToolTip(uiText("从笔画底面量起。设为 0 恢复自动高度。"));
    form->addRow(uiText("控制点高度"),strokePointHeight);
    connect(strokePointHeight,&QDoubleSpinBox::valueChanged,this,[this](double height) {
        if (!stroke || stroke->terrain==StrokeTerrain::None || selectedStrokePoint<0 || selectedStrokePoint>=stroke->points.size()) return;
        auto& heights = stroke->pointHeights;
        if (heights.isEmpty()) heights.fill(0.,stroke->points.size());
        heights[selectedStrokePoint] = height;
        if (std::all_of(heights.begin(),heights.end(),[](double h){return h==0.;})) heights.clear();
        refreshStroke();
    });
    strokeMode = new QComboBox;
    strokeMode->setObjectName("freehandMode");
    strokeMode->addItems({uiText("沿线成墙"), uiText("填满轮廓")});
    strokeMode->setEnabled(false);
    form->addRow(uiText("闭合后"), strokeMode);
    strokeSmoothing = new QSpinBox;
    strokeSmoothing->setObjectName("freehandSmoothing");
    strokeSmoothing->setRange(0,100);
    strokeSmoothing->setSuffix("%");
    form->addRow(uiText("平滑"), strokeSmoothing);
    showStrokeSeams = new QCheckBox(uiText("显示切分线"));
    showStrokeSeams->setObjectName("freehandSeams");
    form->addRow(showStrokeSeams);
    showStrokeControls(false);
    connect(strokeMode, &QComboBox::currentIndexChanged, this, &MapEditor::refreshStroke);
    connect(strokeSmoothing, &QSpinBox::valueChanged, this, &MapEditor::refreshStroke);
    connect(showStrokeSeams, &QCheckBox::toggled, this, [this] {
        for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->requestFrame();
    });
    connect(strokeWidth,&QDoubleSpinBox::valueChanged,this,[this] { if (strokeFinished) refreshStroke(); });
    connect(primitive, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto shape = BrushPrimitive(primitive->itemData(index).toInt());
        const bool terrain = shape == BrushPrimitive::Mountain || shape == BrushPrimitive::Cliff;
        const bool keepPath = strokeFinished && extensionPickDistance==0 && (terrain || (!editingRidge && freehandSelected()));
        if (!keepPath && pendingPrimitiveAxis && (stroke || primitive->currentData().toInt()<0)) clearShape();
        sides->setEnabled(shape == BrushPrimitive::Sphere || shape == BrushPrimitive::Cylinder || shape == BrushPrimitive::Cone ||
                          shape == BrushPrimitive::Rock || shape == BrushPrimitive::Arch ||
                          shape == BrushPrimitive::Cliff || shape == BrushPrimitive::Mountain);
        tool->setCurrentIndex(Box);
        showStrokeControls(freehandSelected() || keepPath);
        quickShapes->showCurrent(true);
        creationForm->setRowVisible(thickness,!extensionSelected() && primitive->currentData().toInt()!=QuickShapePanel::itemValue);
        creationForm->setRowVisible(sides,primitive->currentData().toInt()>=0);
        if (keepPath) refreshStroke();
        else hint->setText(uiText(creationInstructions()));
        updateViews();
    });
    connect(sides, &QSpinBox::valueChanged, this, [this] {
        if (strokeFinished) refreshStroke();
        else if (pendingPrimitiveAxis) updateViews();
    });
    connect(thickness, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        if (doorLesson && doorLesson->guidingBeginner()) refreshDoorLesson();
        if (strokeFinished) { refreshStroke(); return; }
        if (!boundsPreview || !pendingPrimitiveAxis) return;
        const int axis = *pendingPrimitiveAxis;
        boundsPreview->high[axis] = boundsPreview->low[axis] + value;
        updateViews();
    });
    for (QWidget* input : std::array<QWidget*, 8>{primitive, sides, thickness, strokeWidth, strokeMode, strokeSmoothing, showStrokeSeams, strokePointHeight})
        input->installEventFilter(this);
    materialButton = new QPushButton(uiText("纹理浏览器…"));
    materialButton->setObjectName("browseMaterial");
    materialButton->setIconSize({26, 24});
    auto* textureDock = new QDockWidget(uiText("纹理"), workspace);
    textureDock->setObjectName("mapTextureDock");
    auto* texturePanel = new QWidget;
    auto* textureForm = new QFormLayout;
    textureForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    textureForm->addRow(uiText("当前纹理"), material);
    auto* textureActions = new QHBoxLayout;
    textureActions->addWidget(materialButton, 1);
    surfacePropertiesButton = new QPushButton(uiText("表面特性"));
    surfacePropertiesButton->setObjectName("dockSurfaceProperties");
    surfacePropertiesButton->setEnabled(false);
    surfacePropertiesButton->setToolTip(uiText("纹理工具下 Ctrl+单击选择面，再调整比例、移动和旋转"));
    connect(surfacePropertiesButton, &QPushButton::clicked, this, [this] {
        if (!textureFaces.isEmpty()) {
            tool->setCurrentIndex(FacePaint);
            openSurfaceProperties(textureFaces.first());
        }
    });
    textureActions->addWidget(surfacePropertiesButton);
    textureForm->addRow(textureActions);
    auto* emission = new QPushButton(uiText("纹理发光（RAD）…"));
    emission->setObjectName("dockTextureLight");
    connect(emission, &QPushButton::clicked, this, [this] {
        if (editTextureLight) editTextureLight(material->text().trimmed());
    });
    textureForm->addRow(emission);
    auto* palette = materials->createPalette(texturePanel, material);
    auto* dockLayout = new QVBoxLayout;
    dockLayout->addLayout(textureForm);
    dockLayout->addWidget(palette, 1);
    texturePanel->setLayout(dockLayout);
    textureDock->setWidget(texturePanel);
    workspace->splitDockWidget(propertiesDock, textureDock, Qt::Vertical);
    textureDock->toggleViewAction()->setShortcut(Qt::Key_F7);
    auto* filterDock = new QDockWidget(uiText("显示筛选"), workspace);
    filterDock->setObjectName("mapFilterDock");
    auto* filterPanel = new QWidget;
    auto* filterList = new QVBoxLayout(filterPanel);
    // The command bar exposes these actions as ND, HI, CL and TR.
    for (const auto [title, flag] : {std::pair{"NODRAW / NULL", NoDrawGroup},
                                     {"HINT", HintGroup},
                                     {"CLIP", ClipGroup},
                                     {"TRIGGER", TriggerGroup}}) {
        auto* item = new QAction(title, this);
        item->setObjectName("displayGroup" + QString::number(flag));
        item->setCheckable(true);
        item->setChecked(true);
        connect(item, &QAction::toggled, this, [this, flag](bool on) {
            if (on)
                hiddenGroups &= ~flag;
            else
                hiddenGroups |= flag;
            const bool hidden = std::any_of(scene.brushes.cbegin(), scene.brushes.cend(), [&](const auto& b) {
                return solids.contains({b.entity, b.index}) && (b.displayGroups & hiddenGroups);
            });
            if (hidden)
                choose(-1, -1);
            else if (doorLink)
                setSelection(solids);
            else
                updateViews();
        });
        auto* check = new QCheckBox(item->text());
        check->setChecked(item->isChecked());
        connect(check, &QCheckBox::toggled, item, &QAction::setChecked);
        connect(item, &QAction::toggled, check, &QCheckBox::setChecked);
        filterList->addWidget(check);
    }
    filterDock->setWidget(filterPanel);
    workspace->tabifyDockWidget(textureDock, filterDock);
    filterDock->hide();
    filterDock->toggleViewAction()->setShortcut(Qt::Key_F8);
    connect(materialButton, &QPushButton::clicked, this, &MapEditor::browseMaterial);
    connect(material, &QLineEdit::textChanged, this, &MapEditor::updateMaterialButton);
    connect(material, &QLineEdit::textChanged, this, [this] {
        ++lessonMaterialRevision;
        if (doorLesson && (doorLesson->course() == LessonCourse::Texture || doorLesson->course() == LessonCourse::FirstMap)) refreshDoorLesson();
    });
    connect(material, &QLineEdit::textChanged, this, [this] { if (rockPreview) updateViews(); });
    updateMaterialButton();
    form->addRow(uiText("绘制厚度"), thickness);
    auto* pointField = fgdClassField(*pointClass,studio.catalog());
    form->addRow(uiText("对象"), pointField);
    connect(category, &QComboBox::activated, this,
            [this](int index) { tool->setCurrentIndex(index ? PointEntity : Box); });
    connect(primitive, &QComboBox::activated, this, [this] { tool->setCurrentIndex(Box); });
    brushClass = new QComboBox;
    brushClass->setObjectName("editorBrushClass");
    brushClass->addItems(bindableBrushClasses());
    connect(brushClass, &QComboBox::currentTextChanged, this, &MapEditor::refreshDoorLesson);
    connect(primitive, &QComboBox::currentIndexChanged, this, &MapEditor::refreshDoorLesson);
    auto* brushField = fgdClassField(*brushClass,studio.catalog());
    form->addRow(uiText("固体实体类"), brushField);
    toWorld = new QPushButton(uiText("为固体"));
    toEntity = new QPushButton(uiText("为实体"));
    toWorld->setObjectName("brushToWorld");
    toEntity->setObjectName("brushToEntity");
    toWorld->setToolTip(uiText("移回地图几何；若是最后一块，同时移除该实体及其属性。可撤销。"));
    toEntity->setToolTip(uiText("将选中的固体绑成一个新实体。原实体移空时，其属性也随之移除。可撤销。"));
    auto* conversions = new QHBoxLayout;
    conversions->addWidget(toWorld);
    conversions->addWidget(toEntity);
    form->insertRow(0, uiText("转换"), conversions);
    libraryButton = new QPushButton(uiText("对象库"));
    libraryButton->setObjectName("openShapeLibrary");
    auto* libraries = new QHBoxLayout;
    libraries->addWidget(libraryButton);
    entityLibraryButton = new QPushButton(uiText("实体仓库"));
    entityLibraryButton->setObjectName("openEntityLibrary");
    libraries->addWidget(entityLibraryButton);
    form->addRow(libraries);
    connect(entityLibraryButton, &QPushButton::clicked, this, [this] {
        const auto* draft = studio.activeDraft();
        if (!draft) return;
        const auto source = draft->documentId();
        const auto version = draft->revision();
        const auto snapshot = draft->document();
        auto current = [this, source, version] {
            const auto* d = studio.activeDraft();
            return d && d->documentId() == source && d->revision() == version;
        };
        QSet<int> points;
        for (const auto& key : regionMembers())
            if (key.second < 0) points.insert(key.first);
        std::function<Result<BrushClipboard>()> capture;
        if (!points.isEmpty() || !solids.isEmpty())
            capture = [this, current, points, keys = solids]() -> Result<BrushClipboard> {
                if (!current()) return Error{"kit.selection", uiText("草稿已改变，请重新选择固体。"), {}};
                return captureKit(*studio.activeDraft(), keys, points);
            };
        const auto library = entityLibrary();
        auto roots = models.roots;
        roots.prepend(QFileInfo(studio.openedPath()).absolutePath());
        auto clip = chooseEntityKit(this, library, snapshot, capture, studio.catalog(),
                                    {roots, studio.gameFgdPaths().contains(csFgdChinese)});
        if (!clip || !current()) return;
        tool->setCurrentIndex(Select);
        clearShape();
        pendingCut.reset();
        pasteSolids = std::move(clip);
        focusPlacementGrid();
    });
    connect(libraryButton, &QPushButton::clicked, this, &MapEditor::openShapeLibrary);
    connect(toWorld, &QPushButton::clicked, this, [this] { convertSelection(true); });
    connect(toEntity, &QPushButton::clicked, this, [this] { convertSelection(false); });
    auto* selected = new QGroupBox(uiText("当前选择"));
    objectColumn->addWidget(selected);
    objectColumn->addStretch();
    auto* props = new QVBoxLayout(selected);
    ruler = new DistanceTool(this);
    props->addWidget(ruler->readout);
    selection = new QLabel;
    selection->setObjectName("editorSelectionInfo");
    selection->setTextFormat(Qt::PlainText);
    selection->setWordWrap(true);
    selection->setMinimumHeight(3 * selection->fontMetrics().lineSpacing() + 4);
    props->addWidget(selection);
    segmentInput = new QSpinBox;
    segmentInput->setObjectName("selectedPrimitiveSegments");
    segmentInput->setRange(3,32);
    segmentInput->setToolTip(uiText("调整后按 Enter 应用，Esc 取消"));
    segmentInput->installEventFilter(this);
    props->addWidget(segmentInput);
    segmentInput->hide();
    connect(segmentInput,&QSpinBox::valueChanged,this,&MapEditor::previewSelectedSegments);
    entityPropertiesButton = new QPushButton(uiText("实体属性…"));
    entityPropertiesButton->setObjectName("lessonEntityProperties");
    props->addWidget(entityPropertiesButton);
    auto* guideButton = new QPushButton(uiText("实体百科…"));
    guideButton->setObjectName("selectionEntityGuide");
    props->addWidget(guideButton);
    connect(guideButton, &QPushButton::clicked, this, &MapEditor::showEntityGuide);
    sizeButton = new QPushButton(uiText("固体尺寸 / 纹理…"));
    sizeButton->setObjectName("brushDimensions");
    props->addWidget(sizeButton);
    connect(sizeButton, &QPushButton::clicked, this, [this] {
        auto* draft = studio.activeDraft();
        if (!draft)
            return;
        for (const auto& b : scene.brushes)
            if (b.entity == entity && b.index == brush) {
                const int id = entity, index = brush;
                const auto lo = b.low, span = b.high - lo;
                QDialog dialog(this);
                dialog.setWindowTitle(uiText("对象属性"));
                dialog.resize(540, 350);
                QVBoxLayout layout(&dialog);
                QTabWidget pages;
                layout.addWidget(&pages);
                QWidget info, groups;
                pages.addTab(&info, uiText("类信息"));
                pages.addTab(&groups, uiText("可见组"));
                QFormLayout form(&info);
                form.addRow(uiText("类"), new QLabel(draft->firstValue(id, "classname") + uiText(" · 固体")));
                QVBoxLayout groupLayout(&groups);
                const auto names = displayGroupNames(b.displayGroups) + layers.memberships.value({entity, brush});
                groupLayout.addWidget(new QLabel(names.isEmpty() ? uiText("此固体未归入辅助可见组。") : names.join("、")));
                groupLayout.addStretch();
                std::array<QDoubleSpinBox, 3> sizes;
                std::array<double, 3> initialSizes;
                for (int i = 0; i < 3; ++i) {
                    sizes[i].setRange(0.125, 65536);
                    sizes[i].setDecimals(3);
                    sizes[i].setValue(span[i]);
                    initialSizes[i] = sizes[i].value();
                    form.addRow(uiText("尺寸 %1").arg(QChar("XYZ"[i])), &sizes[i]);
                }
                QLineEdit texture;
                texture.setPlaceholderText(uiText("保留各面的纹理"));
                texture.setMaxLength(15);
                form.addRow(uiText("所有面纹理"), &texture);
                QLabel guide;
                guide.hide();
                layout.addWidget(&guide);
                QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
                layout.addWidget(&buttons);
                if (questions)
                    questions->guideBrushSize(id,index,{&sizes[0],&sizes[1],&sizes[2]},
                                             *buttons.button(QDialogButtonBox::Ok),guide);
                connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                const auto docId = draft->documentId();
                const auto atRevision = draft->revision();
                if (dialog.exec() != QDialog::Accepted)
                    return;
                draft = studio.activeDraft();
                if (!draft || draft->documentId() != docId || draft->revision() != atRevision)
                    return;
                std::array<double, 3> scale{1., 1., 1.};
                for (int i = 0; i < 3; ++i)
                    if (sizes[i].value() != initialSizes[i]) scale[i] = sizes[i].value() / span[i];
                if (texture.text().trimmed().isEmpty() && scale == std::array{1., 1., 1.}) return;
                ComponentTransform transform;
                transform.pivot=lo;
                transform.scale={float(scale[0]),float(scale[1]),float(scale[2])};
                transform.lockMove=textureScaleLock;transform.lockScale=textureScaleLock;
                transform.texture=texture.text().trimmed();
                const auto attached = attachMaterial(transform.texture);
                if (!attached) { hint->setText(attached.error().message); return; }
                auto result=BrushSelection::transformComponents(*draft,scene,{{id,index}},transform);
                changed(result);
                if (result) {
                    if (!transform.texture.isEmpty()) recordTextureUse(transform.texture);
                    choose(id, index);
                }
                return;
            }
    });
    hollowButton = new QPushButton(uiText("制作空心房间…"));
    hollowButton->setObjectName("hollowBrushButton");
    hollowButton->setEnabled(false);
    props->addWidget(hollowButton);
    connect(hollowButton, &QPushButton::clicked, this, &MapEditor::hollowBrush);
    auto* del = new QPushButton(uiText("删除选中对象"));
    props->addWidget(del);
    connect(entityPropertiesButton, &QPushButton::clicked, this, [this] {
        if (properties)
            properties();
    });
    connect(del, &QPushButton::clicked, this, &MapEditor::erase);
    sizeButton->setEnabled(false);
    del->setEnabled(false);
    deleteButton = del;
    createCurveControls(props);
    extendStrokeButton=new QPushButton(uiText("沿笔画续建"));
    extendStrokeButton->setObjectName("extendSelectedStroke");
    props->addWidget(extendStrokeButton);
    connect(extendStrokeButton,&QPushButton::clicked,this,[this] {
        previousPrimitiveIndex = primitive->currentIndex();
        {
            const QSignalBlocker block(primitive);
            primitive->setCurrentIndex(-1);
        }
        tool->setCurrentIndex(Box);
        focusPlane(Top);
    });
    textureToolScroll = new QScrollArea;
    textureToolScroll->setObjectName("textureToolScroll");
    textureToolScroll->setWidgetResizable(true);
    textureToolScroll->setFrameShape(QFrame::NoFrame);
    side->addWidget(textureToolScroll, 1);
    auto* textureTools = new QWidget;
    auto* toolColumn = new QVBoxLayout(textureTools);
    toolColumn->setContentsMargins(0, 0, 2, 0);
    auto* surface = new QGroupBox(uiText("绘制用纹理"));
    auto* faceProperties = createSurfacePanel(textureTools);
    toolColumn->addWidget(faceProperties);
    toolColumn->addWidget(surface);
    toolColumn->addStretch();
    textureToolScroll->setWidget(textureTools);
    auto* surfaceForm = new QFormLayout(surface);
    surfaceForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    auto* surfaceName = new QLineEdit(material->text());
    surfaceName->setObjectName("toolMaterial");
    surfaceName->setMaxLength(material->maxLength());
    surfaceForm->addRow(uiText("当前纹理"), surfaceName);
    materialSwatch = new QLabel;
    materialSwatch->setAlignment(Qt::AlignCenter);
    materialSwatch->setObjectName("toolMaterialPreview");
    materialSwatch->setMinimumHeight(70);
    surfaceForm->addRow(materialSwatch);
    connect(surfaceName, &QLineEdit::textChanged, material, &QLineEdit::setText);
    connect(material, &QLineEdit::textChanged, surfaceName, &QLineEdit::setText);
    materialPreview = new QPushButton;
    materialPreview->setIconSize({64, 64});
    surfaceForm->addRow(materialPreview);
    auto showTextureInputs = [=, this](bool paletteOpen) {
        surfaceForm->setRowVisible(surfaceName, !paletteOpen);
        surfaceForm->setRowVisible(materialPreview, !paletteOpen);
        surfaceForm->setRowVisible(materialSwatch, paletteOpen);
    };
    connect(textureDock, &QDockWidget::visibilityChanged, this, showTextureInputs);
    showTextureInputs(!textureDock->isHidden());
    connect(materialPreview, &QPushButton::clicked, this, &MapEditor::browseMaterial);
    updateMaterialButton();
    auto showToolPanel = [=, this](int mode) {
        if (mode != Box && extensionSelected()) {
            const QSignalBlocker block(primitive);
            primitive->setCurrentIndex(previousPrimitiveIndex);
        }
        const bool texture = mode == FacePaint || mode == SampleTexture || mode == Decal;
        objectScroll->setVisible(!texture);
        objects->setVisible(!texture);
        selected->setVisible(!texture && mode != PointEntity);
        textureToolScroll->setVisible(texture);
        faceProperties->setVisible(mode == FacePaint);
        if (mode == FacePaint) {
            propertiesDock->show();
            propertiesDock->raise();
        }
        propertiesDock->setWindowTitle(texture ? tool->itemText(mode) :
                                       mode == Box || mode == PointEntity ? uiText("新建对象") : uiText("对象与属性"));
        category->setCurrentIndex(mode == Box ? 0 : mode == PointEntity ? 1 : -1);
        form->setRowVisible(primitive, mode == Box);
        form->setRowVisible(sides, mode == Box && !extensionSelected() && primitive->currentData().toInt()>=0);
        showStrokeControls(mode == Box && freehandSelected());
        quickShapes->showCurrent(mode == Box);
        form->setRowVisible(thickness, mode == Box && !extensionSelected() &&
                           primitive->currentData().toInt()!=QuickShapePanel::itemValue);
        form->setRowVisible(pointField, mode == PointEntity);
        form->setRowVisible(brushField, mode == Select || mode == Box);
    };
    connect(tool, &QComboBox::currentIndexChanged, this, showToolPanel);
    showToolPanel(tool->currentIndex());
    auto* toolHint = new EditorHint;
    hint = toolHint;
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::PlainText);
    layout->addWidget(hint);
    auto* alignment = new EditorHint;
    alignment->reserveSelectionHelp = true;
    pointLinkHelp = alignment;
    pointLinkHelp->setObjectName("pointLinkHelp");
    pointLinkHelp->setWordWrap(true);
    pointLinkHelp->setTextFormat(Qt::PlainText);
    pointLinkHelp->hide();
    layout->addWidget(pointLinkHelp);
    auto instructions = [this, clipControl, toolHint] {
        interruptHeldGestures();
        handleMode = HandleMode::Scale;
        clearShape();
        if (tool->currentIndex() == Select && !solids.isEmpty() && !pendingSelection) {
            const QScopedValueRollback keepSelectionOrigin(selectionForFacePaint);
            setSelection(expandGroups(solids));
        } else {
            segmentInput->setVisible(selectedPrimitive && tool->currentIndex() == Box);
            creationForm->setRowVisible(sides,!primitive->isHidden() && !extensionSelected() && primitive->currentData().toInt()>=0);
        }
        clipControl->setVisible(tool->currentIndex() == ClipBrush);
        toolHint->reserveSelectionHelp = tool->currentIndex() == Select;
        hint->setText(QStringList{
            selectionInstructions(),
            uiText(creationInstructions()), uiText("单击二维网格，或在 3D 窗口单击固体、模型或精灵的表面放置实体。"),
            uiText("在二维视图拖出切线。白色保留，红色舍弃。按 Enter 确认，Esc 取消。"),
            uiText("拖白点移动顶点，拖黄点移动整条边。Ctrl 加减选，Shift 拖重合手柄，Alt 选另一端。"),
            uiText("Shift+左键选整块，Ctrl+Shift+左键加选或取消整块，Ctrl+左键加选或取消单个面，右键贴纹理。"),
            uiText("在 3D 中单击一个面，把纹理名吸到右侧。"), uiText("填写贴花纹理名，在 3D 表面单击放置 infodecal。"),
            uiText("在网格依次点击 2–8 个路径点。Enter 创建，Esc 取消。"),
            uiText("在二维视图中左键放大、右键缩小。空格+左键拖动平移。"),
            uiText("在二维视图从相机位置（蓝圈）拖到观看点（橙色十字）。在透视图按住左键拖动转向。")}[tool->currentIndex()]);
    };
    connect(tool, &QComboBox::currentIndexChanged, this, [this, previous = tool->currentIndex()](int next) mutable {
        const bool fromSelection = previous == Select;
        const bool leavingFaces = previous == FacePaint;
        previous = next;
        if (leavingFaces && !finishSurfaceEdits()) {
            tool->setCurrentIndex(FacePaint);
            return;
        }
        if (leavingFaces) selectionForFacePaint = false;
        if (fromSelection && next == FacePaint && selectionForFacePaint) {
            textureFaces.clear();
            for (const auto& solid : std::as_const(scene.brushes)) {
                if (!solids.contains({solid.entity, solid.index})) continue;
                for (int i = 0; i < solid.faces.size(); ++i)
                    textureFaces.append({solid.entity, solid.index, i});
            }
        }
        updateViews();
    });
    connect(tool, &QComboBox::currentIndexChanged, this, instructions);
    auto* distanceHelp = new QLabel(uiText("测距 · 点边角锁定端点，点内部量最短间距。虚线框表示实体边界。空白处清除，Esc 退出。"));
    distanceHelp->setWordWrap(true);
    layout->addWidget(distanceHelp);
    distanceHelp->hide();
    connect(ruler, &QAction::toggled, this, [this, distanceHelp](bool active) {
        if (active) {
            interruptHeldGestures();
            pointLinkButton->setChecked(false);
            tool->setCurrentIndex(Select);
            if (tool->currentIndex() != Select) { ruler->setChecked(false); return; }
            ruler->begin(scene, regionMembers(), studio.catalog(), models);
        }
        ruler->readout->setVisible(active);
        distanceHelp->setVisible(active);
        hint->setVisible(!active && !pointLinkButton->isChecked());
        updateViews();
    });
    connect(tool, &QComboBox::currentIndexChanged, ruler, [this](int index) {
        if (index != Select) ruler->setChecked(false);
    });
    connect(pointLinkButton, &QPushButton::toggled, ruler, [this](bool active) {
        if (active) ruler->setChecked(false);
        if (active) hint->hide();
        pointLinkHelp->setVisible(active);
        if (!active) hint->setVisible(!ruler->isChecked());
    });
    instructions();
    connect(grid, &QComboBox::currentIndexChanged, this, [this] { updateViews(); });
    connect(fit, &QPushButton::clicked, this, [this] {
        frame();
        if (doorLesson && doorLesson->guidingBeginner()) refreshDoorLesson();
    });
    connect(walkButton, &QPushButton::clicked, this, &MapEditor::preview);
    choose(-1, -1);
}
QAction* MapEditor::distanceAction() const { return ruler; }
void MapEditor::addBrushActions(QMenu* menu) {
    menu->addSeparator();
    addLayerMenus(menu);
    auto action = [&](QString title, QString name, QKeySequence shortcut, auto callback) {
        auto* a = menu->addAction(title);
        a->setObjectName(name);
        a->setShortcut(shortcut);
        a->setShortcutContext(Qt::WidgetShortcut);
        for (auto* view : views)
            view->addAction(a);
        connect(a, &QAction::triggered, this, callback);
        return a;
    };
    action(uiText("选择地图纹理…"), "chooseEditorMaterial", QKeySequence("Shift+T"), [this] { browseMaterial(); });
    auto* deselect = action(uiText("清除选择"), "clearMapSelection", QKeySequence("Ctrl+Q"), [this] { choose(-1, -1); });
    deselect->setShortcuts({QKeySequence("Ctrl+Q"), QKeySequence("Shift+Q")});
    action(uiText("按编号或坐标定位…"), "goToBrush", QKeySequence("Ctrl+Shift+G"), [this] { goToBrush(); });
    copyAction = action(uiText("复制选中对象"), "copyBrush", QKeySequence::Copy, [this] { copySelection(); });
    cutAction = action(uiText("剪切选中对象"), "cutSelection", QKeySequence::Cut, [this] {
        const auto originalDocument = document;
        const auto originalRevision = revision;
        const auto selectedKeys = regionMembers();
        const int originalEntity = entity;
        if (copySelection() && document == originalDocument && revision == originalRevision &&
            selectedKeys == regionMembers() && entity == originalEntity) {
            if (restoreCut) {
                pendingCut = CutSource{batchSelection() ? selectedKeys : solids, entity};
                hint->setText(uiText("已剪切。完成粘贴时移动原对象，取消粘贴会保留原对象。"));
            } else erase();
        }
    });
    propertiesAction = action(uiText("对象属性…"), "selectionProperties", QKeySequence("Alt+Return"),
                              [this] { openSelectionProperties(); });
    pasteAction = action(uiText("粘贴到网格…"), "pasteBrush", QKeySequence::Paste,
                         [this] { beginPaste(QApplication::clipboard()->mimeData()); });
    specialPasteAction = action(uiText("特殊粘贴…"), "specialPaste", QKeySequence("Ctrl+Shift+V"), [this] {
        specialPaste(QApplication::clipboard()->mimeData());
    });
    duplicateAction =
        action(uiText("向右复制一格"), "duplicateBrush", QKeySequence("Ctrl+D"), [this] { duplicateBrush(); });
    bindAction = action(uiText("绑定到所选实体类"), "bindBrushSelection", QKeySequence("Ctrl+T"),
                        [this] { convertSelection(false); });
    detachAction = action(uiText("分离实体"), "detachBrushSelection", QKeySequence("Ctrl+W"),
                          [this] { convertSelection(true); });
    linkAction = action(uiText("连接实体"), "connectEntities", QKeySequence("Ctrl+K"), [this] { connectSelectedEntities(); });
    componentAction = action(uiText("变换组件…"), "transformComponents", QKeySequence("Ctrl+M"),
                             [this] { transformComponents(); });
    clockwiseAction = action(uiText("顺时针旋转 90°"), "turnBrushRight", QKeySequence("Ctrl+Shift+R"),
                             [this] { rotateBrush(true); });
    counterClockwiseAction = action(uiText("逆时针旋转 90°"), "turnBrushLeft", QKeySequence("Ctrl+R"),
                                    [this] { rotateBrush(false); });
    groupAction = action(uiText("组合"), "groupBrushes", QKeySequence("Ctrl+G"), [this] { groupSelection(false); });
    ungroupAction = action(uiText("取消组合"), "ungroupBrushes", QKeySequence("Ctrl+U"), [this] { groupSelection(true); });
    carveAction = action(uiText("雕刻"), "carveBrush", QKeySequence("Ctrl+Shift+C"), [this] { carveBrush(); });
    carveAction->setToolTip(uiText("用所选固体切除与其重叠的部分，成功后移除刀具。"));
    hollowAction = action(uiText("制作空心房间…"), "hollowBrush", QKeySequence("Ctrl+H"), [this] { hollowBrush(); });
    auto* transform = new QToolBar(uiText("变换工具栏"), workspace);
    transform->setObjectName("transformToolsBar");
    workspace->addToolBar(Qt::TopToolBarArea, transform);
    transform->addActions({componentAction, counterClockwiseAction, clockwiseAction});
    auto* operations = new QToolBar(uiText("对象操作工具栏"), workspace);
    operations->setObjectName("operationToolsBar");
    workspace->addToolBar(Qt::TopToolBarArea, operations);
    operations->addActions({groupAction, ungroupAction, hollowAction, carveAction, bindAction, detachAction, linkAction});
    transform->hide();
    operations->hide();
    connect(menu, &QMenu::aboutToShow, this, [this] {
        pasteAction->setProperty("clipboardFormats",{});
        updateBrushActions();
    });
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        // Windows can deliver our own notification after Ctrl+X or Ctrl+V.
        if (lastSelectionWrite && QApplication::clipboard()->mimeData() == lastSelectionWrite.data())
            return;
        lastSelectionWrite.clear();
        pasteAction->setProperty("clipboardFormats",{});
        pendingCut.reset();
        if (placing()) clearShape();
        updateBrushActions();
    });
    updateBrushActions();
}
void MapEditor::openSelectionProperties() {
    auto* draft = studio.activeDraft();
    if (problemTarget && *problemTarget == qMakePair(entity, brush) && !selectedSolid())
        editProblemSource();
    else if (brush >= 0 && draft && draft->firstValue(entity, "classname") == "worldspawn")
        sizeButton->click();
    else if (selectedEntity() >= 0 && properties)
        properties();
}
void MapEditor::openSelectionMenu(const QPoint& globalPosition, MapViewport* pane) {
    auto* d = studio.activeDraft();
    if (!d || !copyAction || views.first()->walking || placing() || stroke || boundsPreview || cutLine ||
        !handles.isEmpty() || !pathNodes.isEmpty())
        return;
    if (selectionMenu)
        selectionMenu->close();
    updateBrushActions();
    auto* menu = new QMenu(this);
    menu->setObjectName("selectionContextMenu");
    menu->addAction(ruler);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    selectionMenu = menu;
    connect(menu, &QMenu::aboutToHide, this, [this] { selectionMenu = nullptr; });
    if (pane->projection() == Perspective && editTextureLight) {
        const auto texture = pane->textureUnderCursor(pane->mapFromGlobal(globalPosition));
        if (!texture.isEmpty())
            menu->addAction(uiText("纹理发光（RAD）…"), this, [this, texture] { editTextureLight(texture); })
                ->setObjectName("faceTextureLight");
    }
    const bool hasObject = entity >= 0 || !solids.isEmpty() || !regionPoints.isEmpty();
    if (hasObject) menu->addAction(copyAction);
    if (tool->currentIndex() == Select && !hasPendingEdit()) {
        auto ids = selectedEntityIds();
        ids.removeIf([&](int id) {
            return !d->editable(id) || d->firstValue(id, "classname").compare("worldspawn", Qt::CaseInsensitive) == 0;
        });
        if (!ids.isEmpty()) {
            auto run = [this, ids, source = d->documentId(), version = d->revision()](bool save) {
                const auto* active = studio.activeDraft();
                if (active && active->documentId() == source && active->revision() == version && !hasPendingEdit())
                    handleEntityChain(ids, save);
            };
            menu->addAction(uiText("复制整条关联链"), this, [run] { run(false); })->setObjectName("mapCopyChain");
            menu->addAction(uiText("保存到实体仓库…"), this, [run] { run(true); })->setObjectName("mapSaveKit");
        }
    }
    if (hasObject) {
        menu->addAction(cutAction);
        menu->addAction(duplicateAction);
        menu->addAction(uiText("删除选中对象\tDel"), this, &MapEditor::erase);
    }
    if (pane->projection() == Perspective && tool->currentIndex() == Select && (entity >= 0 || !solids.isEmpty())) {
        menu->addAction(uiText("旋转选区（R）"),pane,[pane] { pane->rotateFromMenu(false); });
        if (solids.isEmpty() && d->firstValue(entity,"classname") == "light_spot")
            menu->addAction(uiText("朝向此点…"),pane,[pane] { pane->rotateFromMenu(true); });
    }
    menu->addAction(pasteAction);
    menu->addAction(specialPasteAction);
    menu->addSeparator();
    const bool hasPreview = tool->currentIndex() == FacePaint && hasSurfacePreviewStep(false);
    const bool canRestorePreview = tool->currentIndex() == FacePaint && hasSurfacePreviewStep(true);
    menu->addAction(uiText("撤销\tCtrl+Z"), this, [this] { undo(false); })->setEnabled(hasPreview || d->canUndo());
    menu->addAction(uiText("重做\tCtrl+Y"), this, [this] { undo(true); })->setEnabled(canRestorePreview || (!hasPreview && d->canRedo()));
    if (!solids.isEmpty()) {
        menu->addSeparator();
        menu->addAction(groupAction);
        menu->addAction(ungroupAction);
        menu->addAction(componentAction);
        auto* convert = menu->addAction(uiText("转换成 MDL…"), this, &MapEditor::convertToMdl);
        convert->setObjectName("convertBrushesToMdl");
        convert->setEnabled(!pendingSelection && tool->currentIndex() == Select);
        auto* align = menu->addMenu(uiText("对齐对象"));
        auto* flip = menu->addMenu(uiText("翻转对象"));
        align->setEnabled(groupAction->isEnabled()); // Two or more independently selectable objects.
        flip->setEnabled(tool->currentIndex() == Select);
        for (int axis = 0; axis < 3; ++axis) {
            const QString axisName = uiText("%1 轴").arg(QStringLiteral("XYZ").at(axis));
            auto* anchors = align->addMenu(axisName);
            for (const auto& [label, alignment] :
                 {std::pair{uiText("最小边"), BrushAlignment::Minimum}, {uiText("中心"), BrushAlignment::Center},
                  {uiText("最大边"), BrushAlignment::Maximum}}) {
                anchors->addAction(label, this, [this, axis, alignment] {
                    if (auto* draft = studio.activeDraft())
                        finishSelectionEdit(BrushSelection::align(*draft, scene, solids, axis, alignment,textureMoveLock));
                });
            }
            flip->addAction(axisName, this, [this, axis] {
                if (auto* draft = studio.activeDraft())
                    finishSelectionEdit(BrushSelection::mirror(*draft, scene, solids, axis,textureMoveLock));
            });
        }
        if (tool->currentIndex() == Select || tool->currentIndex() == Vertex) {
            menu->addAction(uiText("拉平岩壁底面"), this, [this] {
                auto* draft = studio.activeDraft();
                if (!draft || solids.isEmpty()) return;
                const auto plan = BrushReshape::flattenBase(*draft, scene, solids, vertexUvLock);
                showShape(plan);
                if (plan) commitShape();
            })->setObjectName("flattenCliffBase");
        }
        auto* rotation = menu->addMenu(uiText("旋转固体"));
        rotation->addAction(clockwiseAction);
        rotation->addAction(counterClockwiseAction);
    }
    if (selectedSolid()) {
        menu->addAction(carveAction);
        menu->addAction(hollowAction);
        menu->addAction(uiText("选择纹理…"), this, &MapEditor::browseMaterial);
    } else if (hollowAction->isEnabled()) menu->addAction(hollowAction);
    if (!solids.isEmpty()) {
        if (!pointLinkButton->isHidden())
            menu->addAction(pointLinkButton->text(),pointLinkButton,&QPushButton::click);
        if (bindAction->isEnabled()) {
            auto* bind = menu->addMenu(uiText("绑定到实体"));
            for (int i = 0; i < brushClass->count(); ++i) {
                auto title = brushClass->itemText(i);
                const auto source = brushClass->itemData(i,Qt::AccessibleDescriptionRole).toString();
                if (!source.isEmpty()) title += "    ·    " + source;
                bind->addAction(title.replace("&","&&"), this, [this, i] {
                    brushClass->setCurrentIndex(i);
                    convertSelection(false);
                });
            }
        }
        if (detachAction->isEnabled()) {
            menu->addAction(detachAction);
            if (selectedEntity() >= 0)
                menu->addAction(uiText("所属实体属性…"), this, [this] { if (properties) properties(); });
        }
    }
    if (entity >= 0 || !solids.isEmpty())
        menu->addAction(linkAction);
    if (layerMenu) menu->addMenu(layerMenu);
    if (pathMenu && solids.isEmpty() && d->firstValue(entity, "classname") == "path_corner")
        menu->addMenu(pathMenu);
    if (selectedEntity() >= 0) {
        menu->addSeparator();
        if (solids.isEmpty()) {
            const auto type = d->firstValue(entity, "classname");
            if (type == "trigger_counter")
                menu->addAction(uiText("设置触发次数…"), this, &MapEditor::editTriggerSetting)->setObjectName("counterCountAction");
            else if (type == "trigger_auto")
                menu->addAction(uiText("设置进图延迟…"), this, &MapEditor::editTriggerSetting)->setObjectName("autoDelayAction");
        }
        menu->addAction(propertiesAction);
        menu->addAction(uiText("实体百科…"), this, &MapEditor::showEntityGuide);
        menu->addAction(uiText("地图助手…"), this, &MapEditor::showQuestions);
        menu->addAction(uiText("检查问题"), this, &MapEditor::showTutorPanel);
    }
    menu->popup(globalPosition);
}
// World brushes commonly occupy their document slot. Filtering, omitted
// brushes and brush entities can shift the row. Always verify both IDs.
static const SceneBrush* selectionBrush(const BrushScene& scene,int owner,int index) {
    if (index<0) return nullptr;
    const auto matches = [&](const SceneBrush& solid) {
        return solid.entity==owner && solid.index==index;
    };
    if (index<scene.brushes.size() && matches(scene.brushes.at(index)))
        return &scene.brushes.at(index);
    const auto it = std::find_if(scene.brushes.cbegin(),scene.brushes.cend(),matches);
    return it==scene.brushes.cend() ? nullptr : &*it;
}
void MapEditor::updateBrushActions() {
    if (!hollowAction)
        return;
    const bool editing = !views.first()->walking;
    entityPropertiesButton->setEnabled(editing && selectedEntity() >= 0);
    sizeButton->setEnabled(editing && selectedSolid());
    deleteButton->setEnabled(editing && (entity >= 0 || !solids.isEmpty()));
    const bool idle = editing && !placing() && !cutLine && handles.isEmpty() && !stroke && !boundsPreview && pathNodes.isEmpty();
    ruler->setEnabled(idle || ruler->isChecked());
    const bool ready = isVisible() && idle;
    segmentInput->setEnabled(ready && (tool->currentIndex() == Select || tool->currentIndex() == Box));
    vertexDockButton->setVisible(editing && !solids.isEmpty() &&
                                 (tool->currentIndex() == Select || tool->currentIndex() == Vertex));
    vertexDockButton->setEnabled(ready);
    syncCurveControls(ready && tool->currentIndex() == Select);
    extendStrokeButton->setVisible(ready && tool->currentIndex()==Select && !solids.isEmpty());
    const bool selected = ready && selectedSolid();
    auto* draft = studio.activeDraft();
    const bool point = ready && entity >= 0 && brush < 0 && draft && draft->editable(entity) &&
                       draft->firstValue(entity, "classname").compare("worldspawn", Qt::CaseInsensitive) != 0;
    layerMenu->setEnabled(idle && draft);
    underlayMenu->setEnabled(idle && draft);
    pathMenu->setEnabled(point && draft->firstValue(entity, "classname") == "path_corner");
    libraryButton->setEnabled(idle && draft);
    entityLibraryButton->setEnabled(idle && draft);
    QSet<int> owners;
    const auto* movement = static_cast<SelectionWatcher*>(pendingSelection.data());
    const bool worldMove = movement && movement->moveWorld && movement->preview;
    if (((selectionRefresh && selectionRefresh->world) || worldMove) && !solids.isEmpty())
        owners.insert(solids.cbegin()->first);
    else for (const auto& key : std::as_const(solids))
        owners.insert(key.first);
    bool hasWorld = false, hasBound = false;
    for (int id : owners) {
        if (draft && draft->firstValue(id, "classname") == "worldspawn")
            hasWorld = true;
        else
            hasBound = true;
    }
    linkAction->setEnabled(ready && tool->currentIndex() == Select && doorLink.has_value());
    const bool canBind = ready && (hasWorld || owners.size() > 1);
    const bool canDetach = ready && hasBound;
    bindAction->setEnabled(canBind);
    detachAction->setEnabled(canDetach);
    toEntity->setEnabled(canBind);
    toWorld->setEnabled(canDetach);
    const bool batch = ready && batchSelection();
    copyAction->setEnabled(batch || selected || point);
    cutAction->setEnabled(batch || point || (selected && toEntity->isEnabled()));
    cutAction->setToolTip(!batch && selected && !toEntity->isEnabled() ? uiText("要保留所属实体，请用向右复制一格。")
                                                              : uiText("剪切到剪贴板"));
    duplicateAction->setEnabled(batch || selected || point);
    propertiesAction->setEnabled(ready && selectedEntity() >= 0);
    const bool terrain = ready && draft && regionPoints.isEmpty() &&
        solids.size() > 1 && solids.size() <= TerrainShell::maxColumns &&
        std::all_of(solids.cbegin(),solids.cend(),[&](auto key) {
            const int row = draft->rowOfEntity(key.first);
            if (row < 0 || key.first != solids.cbegin()->first) return false;
            const auto& brushes = draft->document().entities()[row].brushes;
            return key.second >= 0 && key.second < brushes.size() &&
                   isGeneratedTerrainBrush(draft->document().view(brushes[key.second].span));
        });
    hollowButton->setEnabled(selected || terrain);
    hollowAction->setEnabled(selected || terrain);
    carveAction->setEnabled(selected && tool->currentIndex() == Select && solids.size() == 1);
    componentAction->setEnabled(ready && tool->currentIndex() == Select && !solids.isEmpty());
    for (auto* a : {clockwiseAction, counterClockwiseAction})
        a->setEnabled(ready && !solids.isEmpty());
    QSet<QUuid> groups;
    if (selectionRefresh && selectionRefresh->world && solids==selectionRefresh->keys)
        groups = selectionRefresh->groups;
    else if (worldMove && solids==movement->original && movement->originalGroups)
        groups = *movement->originalGroups;
    else if (solids.size()==1) {
        const auto key = *solids.cbegin();
        if (const auto* solid = selectionBrush(scene,key.first,key.second)) groups.insert(solid->group);
    } else if (!solids.isEmpty()) {
        if (worldMove) {
            for (const auto& key : std::as_const(solids))
                groups.insert(scene.brushes.at(key.second).group);
            if (solids==movement->original) movement->originalGroups = groups;
        } else for (const auto& b : brushScene().brushes)
            if (solids.contains({b.entity, b.index}))
                groups.insert(b.group);
    }
    groupAction->setEnabled(ready && tool->currentIndex() == Select && solids.size() >= 2 && (groups.size() > 1 || groups.contains(QUuid{})));
    groups.remove(QUuid{});
    ungroupAction->setEnabled(ready && tool->currentIndex() == Select && !groups.isEmpty());
    for (auto* a : alignCommands) a->setEnabled(ready && tool->currentIndex()==Select && solids.size()>=2);
    for (auto* a : flipCommands) a->setEnabled(componentAction->isEnabled());
    if (mergeCommand) mergeCommand->setEnabled(ready && solids.size()>=2 && owners.size()==1);
    for(auto* a : {hideCommand,isolateCommand}) if (a) a->setEnabled(ready && (point || !solids.isEmpty() || !regionPoints.isEmpty()));
    // Querying native formats can cross process boundaries. Cache only
    // availability while selecting. Opening the menu or changing the
    // clipboard invalidates it, and paste itself always reads fresh data.
    enum Format { Text=1, MapObject=2, BspEntities=4 };
    const auto cached=pasteAction->property("clipboardFormats");
    int formats=cached.toInt();
    if (ready && !cached.isValid()) {
        if (const auto* mime=QApplication::clipboard()->mimeData()) {
            if (mime->hasFormat(bspEntitiesMime)) formats=BspEntities|MapObject;
            else if (mime->hasFormat(brushMime) || mime->hasFormat(pointMime) ||
                     mime->hasFormat(selectionMime) || mime->hasFormat(mapChainMime)) formats=MapObject;
            else if (mime->hasText()) formats=Text;
            pasteAction->setProperty("clipboardFormats",formats);
        }
    }
    pasteAction->setText(ready && (formats&BspEntities) ? uiText("原位粘贴 BSP 实体") : uiText("粘贴到网格…"));
    pasteAction->setEnabled(ready && formats);
    specialPasteAction->setEnabled(ready && (formats&MapObject));
    refreshDoorLesson();
}
Result<PointStamp> MapEditor::selectedPointStamp() const {
    const auto* d = studio.activeDraft();
    if (!d || !d->editable(entity) || brush >= 0)
        return Error{"point.copy", uiText("请选择点实体。"), "MAP"};
    const auto& doc = d->document();
    return PointStamp::read(doc.view(doc.entities()[d->rowOfEntity(entity)].span).toByteArray());
}
bool MapEditor::batchSelection() const {
    if (solids.size() + regionPoints.size() > 1) return true;
    const auto* solid = selectedSolid();
    return solid && !solid->group.isNull();
}
// Ctrl+C only needs the portable fragment. A current, complete world mesh
// already proves each selected brush was readable and closed. Never include
// world properties, unselected entities or editor metadata outside the brushes.
static QByteArray copyWorldBytes(const MapDraft& draft, const BrushScene& scene, const BrushKeys& keys) {
    const auto& doc = draft.document();
    if (doc.region()!=MapRegion::Known || doc.entities().isEmpty()) return {};
    const auto& brushes = doc.entities().first().brushes;
    const int world = draft.entityIdAt(0);
    if (brushes.isEmpty() || !draft.editable(world) || draft.firstValue(world,"classname")!="worldspawn" ||
        brushes.size()!=keys.size() || scene.brushes.size()<keys.size()) return {};
    QByteArray bytes("{\n\"classname\" \"worldspawn\"\n");
    bytes.reserve(brushes.last().span.end-brushes.first().span.begin+brushes.size()+40);
    for (int i=0; i<brushes.size(); ++i) {
        const auto& mesh = scene.brushes[i];
        if (mesh.entity!=world || mesh.index!=i || mesh.sourceDigest!=doc.sha256() ||
            !keys.contains({world,i})) return {};
        bytes.append(doc.view(brushes[i].span));
        bytes.append('\n');
    }
    bytes.append("}\n");
    return bytes.size()<=maxMapBytes ? bytes : QByteArray{};
}
// Native clipboards support delayed rendering. Advertise the two normal
// formats immediately, materialise only the selection captured at Ctrl+C.
// The producer never waits for an event on the GUI thread.
class MovingBrushMime final : public QMimeData {
  public:
    explicit MovingBrushMime(QFuture<QByteArray> payload) : bytes(std::move(payload)) {}
    std::optional<BrushClipboard> local;
    QUuid document;
    QStringList formats() const override { return {selectionMime,"text/plain"}; }
  protected:
    QVariant retrieveData(const QString& format, QMetaType type) const override {
        if (format!=selectionMime && format!="text/plain") return {};
        const auto raw = bytes.result();
        if (format==selectionMime) return raw;
        const auto text = raw.isValidUtf8() ? QString::fromUtf8(raw) : QString::fromLatin1(raw);
        return type.id()==QMetaType::QByteArray ? QVariant(text.toUtf8()) : QVariant(text);
    }
  private:
    QFuture<QByteArray> bytes;
};

bool MapEditor::copySelection() {
#ifdef GAMS_QA_TRACE
    QaOperation operation(this,"copy_selection");
#endif
    auto* job = static_cast<SelectionWatcher*>(pendingSelection.data());
    if (job && job->moveWorld && !job->hasStretch() && job->translated.valid() && !solids.isEmpty()) {
        auto motions = job->stagedOffsets.mid(0,job->stagedOffsets.size()-job->undoSteps);
        motions.append(job->moves);
        auto copied = std::make_shared<std::promise<std::shared_ptr<MapDraft>>>();
        auto snapshotReady = copied->get_future().share();
        auto payload = QtConcurrent::run(selectionEditPool(),
            [source=job->translated,keys=solids,motions,lock=textureMoveLock,copied]() -> QByteArray {
                std::shared_ptr<MapDraft> snapshot;
                try { snapshot = source.get(); }
                catch (const std::future_error&) { return {}; }
                if (!snapshot) return {};
                auto current = snapshot->forkForBrushEdit();
                for (const auto& move : motions) {
                    auto ok = BrushSelection::translateWorld(*current,current->document(),&move.targets,move.offset,false,lock);
                    if (!ok || !ok.value()) return {};
                }
                copied->set_value(current);
                const auto& doc = current->document();
                const auto& world = doc.entities().first().brushes;
                QByteArray out("{\n\"classname\" \"worldspawn\"\n");
                if (!world.isEmpty())
                    out.reserve(world.last().span.end-world.first().span.begin+world.size()+40);
                qsizetype count = 0;
                for (int i=0;i<world.size();++i) if (keys.size()==world.size() || keys.contains({current->entityIdAt(0),i})) {
                    out.append(doc.view(world[i].span));
                    out.append('\n');
                    ++count;
                }
                out.append("}\n");
                return count==keys.size() && out.size()<=maxMapBytes ? out : QByteArray{};
            });
        auto* mime = new MovingBrushMime(std::move(payload));
        if (solids==job->original && !pendingCut && std::all_of(motions.cbegin(),motions.cend(),
            [&](const auto& motion){ return motion.targets==solids; })) {
            mime->document = document;
            mime->local = BrushClipboard::movingWorld(snapshotReady,solids,
                job->originalLow+selectionDelta,job->originalHigh+selectionDelta);
        }
        publishSelection(mime);
        hint->setText(uiText("已复制当前选区，正在准备地图数据。"));
        return true;
    }
    const auto* solid = selectedSolid();
    QByteArray raw;
    auto capture = [&](const auto& result) {
        if (result)
            raw = result.value().bytes();
        else
            hint->setText(result.error().message);
    };
    const bool batch = batchSelection();
    const auto format = batch ? selectionMime : solid ? brushMime : pointMime;
    if (batch) {
        if (regionPoints.isEmpty() && solids.size() >= boundsPreviewThreshold)
            raw = copyWorldBytes(*studio.activeDraft(), scene, solids);
        if (!raw.isEmpty() && solids.size()>=32768 && selectionBounds &&
            studio.activeDraft()->document().entities().size()==1 &&
            studio.activeDraft()->firstValue(studio.activeDraft()->entityIdAt(0),"mapversion")=="220") {
            std::promise<std::shared_ptr<MapDraft>> source;
            source.set_value(studio.activeDraft()->forkForBrushEdit());
            QPromise<QByteArray> payload;
            payload.start();
            payload.addResult(raw);
            payload.finish();
            auto* mime = new MovingBrushMime(payload.future());
            mime->document = document;
            mime->local = BrushClipboard::movingWorld(source.get_future().share(),solids,
                                                       selectionBounds->low,selectionBounds->high);
            publishSelection(mime);
            hint->setText(uiText("已复制对象 · Ctrl+V 后在网格上选择位置。"));
            return true;
        }
        if (raw.isEmpty()) capture(BrushClipboard::capture(*studio.activeDraft(), regionMembers()));
    } else if (solid)
        capture(BrushStamp::capture(*studio.activeDraft(), *solid));
    else
        capture(selectedPointStamp());
    if (raw.isEmpty())
        return false;
    return writeSelectionClipboard(format, raw);
}
void MapEditor::publishSelection(QMimeData* mime) {
    lastSelectionWrite = mime;
    QApplication::clipboard()->setMimeData(mime);
    // Refresh immediately even when the platform queues dataChanged.
    pasteAction->setProperty("clipboardFormats",{});
    pendingCut.reset();
    if (placing()) clearShape();
    else updateBrushActions();
}
bool MapEditor::writeSelectionClipboard(const char* format, const QByteArray& raw) {
    auto* mime = new QMimeData;
    mime->setData(format, raw);
    mime->setText(raw.isValidUtf8() ? QString::fromUtf8(raw) : QString::fromLatin1(raw));
    publishSelection(mime);
    const auto* stored = QApplication::clipboard()->mimeData();
    if (!stored || stored->data(format) != raw) {
        hint->setText(uiText("无法写入剪贴板。"));
        return false;
    }
    hint->setText(uiText("已复制对象 · Ctrl+V 后在网格上选择位置。"));
    return true;
}
void MapEditor::transformComponents() {
    auto* draft = studio.activeDraft();
    if (!draft || !componentAction->isEnabled())
        return;
    const auto doc = draft->documentId();
    const auto rev = draft->revision();
    const auto selectedKeys = solids;
    QDialog dialog(this);
    dialog.setObjectName("componentTransformDialog");
    dialog.setWindowTitle(uiText("变换组件"));
    QGridLayout layout(&dialog);
    const QString axes = "XYZ";
    for (int axis = 0; axis < 3; ++axis)
        layout.addWidget(new QLabel(QString(axes[axis])), 0, axis + 1, Qt::AlignCenter);
    std::array<QDoubleSpinBox, 3> offsets, angles, scales;
    auto addRow = [&](int row, const QString& label, const QString& name, auto& boxes, double limit, double step) {
        layout.addWidget(new QLabel(label), row, 0);
        for (int axis = 0; axis < 3; ++axis) {
            auto& box = boxes[axis];
            box.setObjectName(name + axes[axis]);
            box.setAccessibleName(label + " " + axes[axis]);
            box.setDecimals(4);
            box.setRange(-limit, limit);
            box.setSingleStep(step);
            layout.addWidget(&box, row, axis + 1);
        }
    };
    addRow(1, uiText("移动距离"), "componentOffset", offsets, 65536, grid->currentText().toDouble());
    addRow(2, uiText("旋转角度"), "componentAngle", angles, 360, 1);
    addRow(3, uiText("缩放比例"), "componentScale", scales, 65536, 0.1);
    for (auto& angle : angles)
        angle.setSuffix("°");
    for (auto& scale : scales)
        scale.setValue(1);
    for (auto* row : {&offsets, &angles, &scales})
        for (auto& box : *row)
            userPreferences::rememberOnAccept(dialog, box, "editor/transform/" + box.objectName());
    layout.addWidget(new QLabel(uiText("以选区中心为基准，先缩放，再依次绕 X、Y、Z 轴旋转，最后移动。")), 4, 0, 1, 4);
    QLabel error;
    error.setObjectName("componentTransformError");
    error.setTextFormat(Qt::PlainText);
    error.setWordWrap(true);
    layout.addWidget(&error, 5, 0, 1, 4);
    error.hide();
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(uiText("应用"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout.addWidget(&buttons, 6, 0, 1, 4);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        auto* current = studio.activeDraft();
        if (!current || current->documentId() != doc || current->revision() != rev || solids != selectedKeys) {
            hint->setText(uiText("草稿或选区已改变，请重新执行变换组件。"));
            dialog.reject();
            return;
        }
        ComponentTransform options;
        for (int axis = 0; axis < 3; ++axis) {
            options.offset[axis] = float(offsets[axis].value());
            options.degrees[axis] = float(angles[axis].value());
            options.scale[axis] = float(scales[axis].value());
        }
        options.lockMove=textureMoveLock; options.lockScale=textureScaleLock;
        auto result = BrushSelection::transformComponents(*current, scene, selectedKeys, options);
        if (!result) {
            error.setText(result.error().message);
            error.show();
            return;
        }
        if (current->revision() != rev)
            finishSelectionEdit(result);
        dialog.accept();
    });
    offsets[0].setFocus();
    offsets[0].selectAll();
    dialog.exec();
}
void MapEditor::specialPaste(const QMimeData* mime) {
#ifdef GAMS_QA_TRACE
    QaOperation trace(this,"special_paste");
#endif
    if (!mime || !specialPasteAction->isEnabled() || !studio.activeDraft())
        return;
    auto read = [&]() -> Result<BrushClipboard> {
        if (mime->hasFormat(mapChainMime))
            return prepareMapChain(mime->data(mapChainMime), *studio.activeDraft(), studio.catalog());
        if (mime->hasFormat(bspEntitiesMime))
            return BrushClipboard::readAssembly(mime->data(bspEntitiesMime));
        if (mime->hasFormat(selectionMime))
            return BrushClipboard::readSelection(mime->data(selectionMime));
        if (mime->hasFormat(pointMime))
            return BrushClipboard::fromPoint(mime->data(pointMime));
        return BrushClipboard::fromSingleBrush(mime->data(brushMime));
    };
    auto clip = read();
    if (!clip) {
        hint->setText(clip.error().message);
        return;
    }
    const auto doc = studio.activeDraft()->documentId();
    const auto rev = studio.activeDraft()->revision();
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("特殊粘贴"));
    dialog.setObjectName("specialPasteDialog");
    QGridLayout layout(&dialog);
    QTabBar projection;
    projection.setObjectName("pasteProjection");
    for (auto label : {"3D","XY","XZ","YZ"}) projection.addTab(QString::fromLatin1(label));
    SpecialPastePreview preview(&dialog);
    connect(&projection, &QTabBar::currentChanged, &preview, &SpecialPastePreview::setProjection);
    layout.addWidget(&projection, 0, 0, 1, 4);
    layout.addWidget(&preview, 1, 0, 1, 4);
    layout.setRowStretch(1, 1);
    QSpinBox count;
    count.setObjectName("pasteCopies");
    // A prepared chain has one set of private target names. Reusing it in a
    // batch would connect the timers and doors across copies.
    count.setRange(1, mime->hasFormat(mapChainMime) ? 1 : PasteSeries::maxCopies);
    count.setEnabled(count.maximum() > 1);
    layout.addWidget(new QLabel(uiText("副本数量")), 2, 0);
    layout.addWidget(&count, 2, 1);
    layout.addWidget(new QLabel(uiText("每次偏移")), 4, 0);
    layout.addWidget(new QLabel(uiText("每次旋转")), 5, 0);
    std::array<QDoubleSpinBox, 3> offsets, angles;
    for (int i = 0; i < 3; ++i) {
        const QString axis(QChar("XYZ"[i]));
        layout.addWidget(new QLabel(axis), 3, i + 1, Qt::AlignCenter);
        offsets[i].setObjectName("pasteOffset" + axis);
        offsets[i].setRange(-65536, 65536);
        offsets[i].setDecimals(1);
        offsets[i].setSingleStep(1);
        angles[i].setObjectName("pasteRotation" + axis);
        angles[i].setDecimals(1);
        angles[i].setRange(-360, 360);
        angles[i].setSuffix("°");
        layout.addWidget(&offsets[i], 4, i + 1);
        layout.addWidget(&angles[i], 5, i + 1);
    }
    if (!clip.value().isAssembly()) {
        offsets[0].setValue(grid->currentText().toDouble());
        userPreferences::rememberOnAccept(dialog, count, "editor/paste/copies");
        for (auto* row : {&offsets, &angles})
            for (auto& box : *row)
                userPreferences::rememberOnAccept(dialog, box, "editor/paste/" + box.objectName());
    }
    layout.addWidget(new QLabel(uiText("从复制时的位置起算。第 1 份就应用一次偏移和旋转。")), 6, 0, 1, 4);
    QLabel error;
    error.setObjectName("specialPasteError");
    error.setTextFormat(Qt::PlainText);
    error.setWordWrap(true);
    layout.addWidget(&error, 7, 0, 1, 4);
    error.hide();
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(uiText("粘贴"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout.addWidget(&buttons, 8, 0, 1, 4);
    const auto parameters = [&] {
        PasteSeries options;
        options.copies = count.value();
        options.rotatePointAngles = rotatePointAngles;
        options.preserveMissingAngles = preserveMissingAngles;
        options.relinkClones = !clip.value().isAssembly() && relinkClones;
        for (int i = 0; i < 3; ++i) {
            options.offset[i] = float(offsets[i].value());
            options.degrees[i] = float(angles[i].value());
        }
        return options;
    };
    const auto redraw = [&] {
        for (auto* view : workspace->allViews())
            static_cast<MapViewport*>(view)->requestFrame();
    };
    const auto clearPreview = qScopeGuard([&] {
        specialPreview.reset();
        redraw();
    });
    const auto refresh = [&] {
        error.hide();
        specialPreview = clip.value().previewSeries(parameters());
        preview.setPreview(*specialPreview);
        redraw();
    };
    connect(&count, &QSpinBox::valueChanged, &dialog, refresh);
    for (auto* row : {&offsets, &angles})
        for (auto& box : *row)
            connect(&box, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    refresh();
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        auto* d = studio.activeDraft();
        if (!d || d->documentId() != doc || d->revision() != rev) {
            hint->setText(uiText("草稿已改变，请重新执行特殊粘贴。"));
            dialog.reject();
            return;
        }
        const auto options = parameters();
        auto result = pasteClipboard(clip.value(), options);
        if (!result) {
            error.setText(result.error().message);
            error.show();
            return;
        }
        specialPreview.reset();
        studio.refreshDraft();
        selectPasted(result.value());
        hint->setText(uiText("已粘贴 %1 份 · Ctrl+Z 撤销整批").arg(options.copies));
        dialog.accept();
    });
    count.setFocus();
    count.selectAll();
    dialog.exec();
}
void MapEditor::beginPaste(const QMimeData* mime) {
#ifdef GAMS_QA_TRACE
    QaOperation trace(this,"begin_paste");
#endif
    if (!mime || !studio.activeDraft()) return;
    if (const auto* local = dynamic_cast<const MovingBrushMime*>(mime);
        local && local->document==document && local->local && !pendingCut) {
        // Do not ask the native clipboard to serialize and reparse our own MAP.
        auto clip = *local->local;
        tool->setCurrentIndex(Select);
        clearShape();
        pasteSolids = std::move(clip);
        focusPlacementGrid();
        return;
    }
    if (!mime->hasFormat(brushMime) && !mime->hasFormat(pointMime) && !mime->hasFormat(selectionMime) &&
        !mime->hasFormat(bspEntitiesMime) && !mime->hasFormat(mapChainMime)) {
        if (!locateProblem(parseProblemLocation(mime->text())))
            hint->setText(uiText("请复制一个地图对象、一组 XYZ 坐标或一行编译报错。"));
        return;
    }
    tool->setCurrentIndex(Select);
    clearShape();
    if (mime->hasFormat(mapChainMime)) {
        auto clip = prepareMapChain(mime->data(mapChainMime), *studio.activeDraft(), studio.catalog());
        if (!clip) {
            hint->setText(clip.error().message);
            return;
        }
        pendingCut.reset();
        pasteSolids = clip.value();
    } else if (mime->hasFormat(selectionMime) || mime->hasFormat(bspEntitiesMime)) {
        auto clip = mime->hasFormat(bspEntitiesMime) ? BrushClipboard::readAssembly(mime->data(bspEntitiesMime))
                                                     : BrushClipboard::readSelection(mime->data(selectionMime));
        if (!clip) {
            hint->setText(clip.error().message);
            return;
        }
        if (mime->hasFormat(bspEntitiesMime)) {
            pendingCut.reset();
            const auto before = studio.activeDraft()->revision();
            placeSolids(clip.value(), {});
            if (studio.activeDraft()->revision() != before) {
                centerSelection(false);
                centerSelection(true);
            }
            return;
        }
        pasteSolids = clip.value();
    } else if (mime->hasFormat(pointMime)) {
        auto stamp = PointStamp::read(mime->data(pointMime));
        if (!stamp) {
            hint->setText(stamp.error().message);
            return;
        }
        pastePointStamp = stamp.value();
    } else {
        auto stamp = BrushStamp::read(mime->data(brushMime));
        if (!stamp) {
            hint->setText(stamp.error().message);
            return;
        }
        pasteStamp = stamp.value();
    }
    focusPlacementGrid();
}
void MapEditor::openShapeLibrary() {
    if (!studio.activeDraft()) return;
    const ShapeLibrary library{QDir(shapeLibraryDirectory_)};
    const auto source = document;
    const auto version = revision;
    std::function<Result<BrushClipboard>()> capture;
    if (!solids.isEmpty()) {
        capture = [this, source, version, keys = solids]() -> Result<BrushClipboard> {
            const auto* draft = studio.activeDraft();
            if (!draft || draft->documentId() != source || draft->revision() != version)
                return Error{"shape.selection", uiText("草稿已改变，请重新选择固体。"), {}};
            return BrushClipboard::capture(*draft,keys);
        };
    }
    const auto shape = chooseLibraryShape(this, library, capture);
    quickShapes->reloadFavorites();
    if (!shape || !studio.activeDraft() || studio.activeDraft()->documentId() != source) return;
    tool->setCurrentIndex(Select);
    clearShape();
    pendingCut.reset();
    pasteSolids = *shape;
    focusPlacementGrid();
}
void MapEditor::focusPlacementGrid() {
    const int plane = activePlaneH == 1 ? Side : activePlaneV == 2 ? Front : Top;
    focusPlane(plane);
    hint->setText(uiText("移到顶视、正视或侧视网格，单击放置对象。Esc 取消。"));
    updateBrushActions();
}
void MapEditor::previewPaste(QVector3D offset) {
    if (!pasteStamp || pasteOffset == offset)
        return;
    pasteOffset = offset;
    auto& d = *studio.activeDraft();
    int owner = -1;
    for (int row = 0; row < d.document().entities().size(); ++row) {
        const int id = d.entityIdAt(row);
        if (d.firstValue(id, "classname") == "worldspawn") {
            if (owner >= 0) {
                showShape(Error{"brush.paste", uiText("地图包含多个 worldspawn。"), "MAP"});
                return;
            }
            owner = id;
        }
    }
    showShape(pasteStamp->place(d, owner, offset));
}
Result<PastedSelection> MapEditor::pasteClipboard(const BrushClipboard& clip, const PasteSeries& options) {
#ifdef GAMS_QA_TRACE
    QaOperation operation(this,"paste_selection");
#endif
    auto* d = studio.activeDraft();
    if (pendingCut) return clip.pasteCut(*d, options, pendingCut->brushes, pendingCut->point);
    return clip.pasteSeries(*d, options);
}
void MapEditor::placeSolids(BrushClipboard clip, QVector3D delta) {
    PasteSeries options;
    options.offset = delta;
    options.relinkClones = !clip.isAssembly() && relinkClones;
    const bool bulk = clip.previewKeys().size() >= boundsPreviewThreshold;
    if (bulk && pasteSolids && !pendingCut && !clip.isAssembly()) {
        if (auto* job = static_cast<SelectionWatcher*>(pendingSelection.data())) {
            if (!job->moveWorld || job->finishing() || !clip.localWorld()) return;
            job->placed = true;
            job->finalEdit = [clip,options](MapDraft& target,const BrushScene& before,BrushScene& after) {
                return clip.pasteSeries(target,options,&before,&after);
            };
            hint->setText(uiText("正在放置固体，可按 Ctrl+S 保存结果。"));
            return;
        }
        startSelectionEdit(delta,SelectionAction::Copy,[clip,options](MapDraft& target,const BrushScene& before,BrushScene& after) {
            return clip.pasteSeries(target,options,&before,&after);
        });
        return;
    }
    auto result = bulk ? runBrushEdit(uiText("正在生成固体…"), [clip, options, cut = pendingCut](MapDraft& target) {
        if (cut) return clip.pasteCut(target,options,cut->brushes,cut->point);
        return clip.pasteSeries(target,options);
    }) : pasteClipboard(clip, options);
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    if (!bulk) studio.refreshDraft();
    if (clip.isAssembly() && kitPlaced && !clip.kitMetadata().isEmpty() && studio.activeDraft())
        kitPlaced(*studio.activeDraft(),clip.kitMetadata(),result.value());
    selectPasted(result.value());
}
void MapEditor::selectPasted(const PastedSelection& pasted) {
    const int primary = pasted.brushes.isEmpty() && pasted.points.size() == 1 ? pasted.lastPoint : -1;
    setSelection(pasted.brushes,primary,{},false,pasted.points);
}
void MapEditor::duplicateSolids(QVector3D delta) {
    PasteSeries options;
    options.offset = delta;
    options.relinkClones = relinkClones;
    auto duplicate = [keys = regionMembers(),brushesOnly = regionPoints.isEmpty(),options]
                     (MapDraft& draft,const BrushScene& before,BrushScene& after) -> Result<PastedSelection> {
        if (brushesOnly && keys.size() >= boundsPreviewThreshold && !draft.document().entities().isEmpty()) {
            const auto first = draft.document().entities().first().brushes.size();
            auto fast = BrushSelection::translateWorld(draft,draft.document(),&keys,options.offset,true,true,&before,&after);
            if (!fast) return fast.error();
            if (fast.value()) {
                PastedSelection copy;
                copy.brushes.reserve(keys.size());
                for (int i=0;i<keys.size();++i)
                    copy.brushes.insert({draft.entityIdAt(0),int(first)+i});
                return copy;
            }
        }
        auto clip = BrushClipboard::capture(draft,keys);
        if (!clip) return clip.error();
        return clip.value().pasteSeries(draft,options);
    };
    if (solids.size() >= boundsPreviewThreshold) {
        startSelectionEdit(delta,SelectionAction::Copy,std::move(duplicate));
        return;
    }
    BrushScene unused;
    auto result = duplicate(*studio.activeDraft(),scene,unused);
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    studio.refreshDraft();
    selectPasted(result.value());
}
void MapEditor::duplicateBrush() {
#ifdef GAMS_QA_TRACE
    QaOperation trace(this,"duplicate");
#endif
    pendingCut.reset();
    if (batchSelection()) {
        QVector3D delta;
        delta[activePlaneH] = grid->currentText().toFloat();
        duplicateSolids(delta);
        return;
    }
    auto* solid = selectedSolid();
    if (!solid) {
        auto point = selectedPointStamp();
        if (!point) {
            hint->setText(point.error().message);
            return;
        }
        auto destination = point.value().origin();
        destination[activePlaneH] += grid->currentText().toFloat();
        placePoint(point.value(), destination);
        return;
    }
    auto& d = *studio.activeDraft();
    auto stamp = BrushStamp::capture(d, *solid);
    if (!stamp) {
        hint->setText(stamp.error().message);
        return;
    }
    QVector3D offset;
    offset[activePlaneH] = grid->currentText().toFloat();
    auto copy = stamp.value().place(d, solid->entity, offset);
    if (!copy) {
        hint->setText(copy.error().message);
        return;
    }
    pendingShape = copy.value();
    commitShape();
}
void MapEditor::placePoint(const PointStamp& stamp, const std::array<double, 3>& destination) {
    if (relinkClones) {
        auto clip = BrushClipboard::fromPoint(stamp.bytes());
        if (!clip) { hint->setText(clip.error().message); return; }
        placeSolids(clip.value(), QVector3D(destination[0],destination[1],destination[2]) - pointOrigin(stamp));
        return;
    }
    auto result = studio.activeDraft()->pastePoint(stamp, destination);
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    studio.refreshDraft();
    choose(result.value(), -1);
}
void MapEditor::carveBrush() {
    auto* d = studio.activeDraft();
    if (!d || !carveAction->isEnabled() || solids.size() != 1)
        return;
    int riskyPieces = 0, simplified = 0;
    QList<CarveOutput> output;
    const auto result = BrushReshape::carve(*d, scene, *solids.cbegin(), hiddenGroups, &riskyPieces, &simplified,
                                             carveReview ? &output : nullptr);
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    if (result.value() == 0) {
        hint->setText(uiText("刀具没有穿入其他可见固体。请将刀具移入墙内再雕刻。"));
        return;
    }
    studio.refreshDraft();
    if (carveReview) carveReview->inspect(output);
    if (simplified > 0) {
        hint->setText(uiText("连续雕刻已清理 %1 个极薄碎块，仍有 %2 个风险碎块。请检查切口，Ctrl+Z 可撤销。")
                          .arg(simplified).arg(riskyPieces));
        return;
    }
    if (riskyPieces > 0) {
        hint->setText(uiText("雕刻后有 %1 个细小碎块可能导致编译失败。可按 Ctrl+Z 撤销，再减少刀具分段或调整位置。").arg(riskyPieces));
        return;
    }
    hint->setText(uiText("已雕刻 %1 个固体。墙块可单独编辑，Ctrl+Z 可还原刀具和原墙。").arg(result.value()));
}
void MapEditor::hollowBrush() {
    const auto* selected = selectedSolid();
    const auto* source = studio.activeDraft();
    if (!source || (!selected && solids.size() < 2) || views.first()->walking)
        return;
    const auto patch = connectedTerrain(*source, scene, solids, hiddenGroups);
    const auto solid = selected ? *selected : SceneBrush{};
    QDialog dialog(this);
    dialog.setObjectName("hollowDialog");
    dialog.setWindowTitle(uiText("制作空心房间"));
    QFormLayout form(&dialog);
    QCheckBox whole(uiText("整片地形（%1 块，向内掏空）").arg(patch.columns.size()));
    whole.setObjectName("hollowTerrain");
    whole.setChecked(!selected || !patch.columns.isEmpty());
    whole.setEnabled(selected != nullptr);
    if (!patch.columns.isEmpty()) form.addRow(&whole);
    QComboBox side;
    side.setObjectName("wallDirection");
    side.addItems({uiText("向内掏空（保持外尺寸）"), uiText("向外加壳（保持室内尺寸）")});
    form.addRow(uiText("方向"), &side);
    QSpinBox wall;
    wall.setObjectName("wallThickness");
    wall.setRange(1, 4096);
    wall.setValue(16);
    userPreferences::restoreNumber(wall, "editor/hollow/thickness");
    side.setCurrentIndex(userPreferences::index("editor/hollow/side", side.count(), 0));
    wall.setKeyboardTracking(false);
    form.addRow(uiText("墙厚（地图单位）"), &wall);
    QLabel summary;
    summary.setObjectName("hollowSummary");
    summary.setWordWrap(true);
    summary.setMinimumWidth(300);
    form.addRow(&summary);
    QCheckBox shellOnly(uiText("仅制作空壳（无需容纳玩家）"));
    shellOnly.setObjectName("hollowShellOnly");
    form.addRow(&shellOnly);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Ok)->setText(uiText("生成墙体"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    form.addRow(&buttons);
    const bool guidedRoom = selected && patch.columns.isEmpty() && doorLesson && doorLesson->guidingBeginner();
    if (guidedRoom) {
        auto* tip = new QLabel(uiText("向内掏空，墙厚填 16，然后点「生成墙体」。"));
        tip->setWordWrap(true);
        form.insertRow(0, tip);
    }
    auto* generate = buttons.button(QDialogButtonBox::Ok);
    auto updatePreview = [&] {
        auto* d = studio.activeDraft();
        if (!d) {
            dialog.reject();
            return;
        }
        const bool terrain = whole.isChecked();
        side.setEnabled(!terrain);
        auto result = terrain ? BrushReshape::hollowTerrain(*d,scene,patch,wall.value()) :
            BrushReshape::hollow(*d, solid, wall.value(),
                                 side.currentIndex() == 0 ? ShellDirection::Inward : ShellDirection::Outward);
        showShape(result);
        auto message = !result ? result.error().message : terrain
            ? uiText("将生成 %1 块墙体，斜顶厚度按竖直方向计算。").arg(result.value().resultSelection().size())
            : uiText("将生成 %1 块可单独编辑的墙体。").arg(result.value().pieces().size());
        const int inset = side.currentIndex() == 0 ? wall.value() : 0;
        const bool fits = result && (terrain ? fitsTerrainHull(scene,patch,result.value(),wall.value())
                                              : fitsStandingHull(solid,inset));
        shellOnly.setChecked(false);
        form.setRowVisible(&shellOnly, result && !fits);
        if (fits) {
            message += "\n" + uiText("可容纳站立玩家（32 × 32 × 72）。");
        } else if (result) {
            message = uiText("内部放不下站立玩家（32 × 32 × 72）。");
            if (terrain) {
                message += "\n" + uiText("请减小墙厚或放大地形。");
            } else if (!inset || !fitsStandingHull(solid,0)) {
                message += "\n" + uiText("原固体空间不足，请放大固体。");
            } else {
                int low = 0, high = inset;
                while (high-low > 1) {
                    const int mid = (low+high)/2;
                    if (fitsStandingHull(solid,mid)) low = mid;
                    else high = mid;
                }
                message += "\n" + (low ? uiText("请将墙厚减到 %1 或更小，或改用向外加壳。").arg(low)
                                       : uiText("请改用向外加壳或放大固体。"));
            }
        }
        if (result) message.prepend(uiText("墙体闭合，未发现破洞或重叠。") + "\n");
        summary.setText(message);
        hint->setText(message);
        generate->setEnabled(fits);
        if (guidedRoom) {
            QWidget* next = &side;
            if (side.currentIndex() == 0) next = wall.value() != 16 || !fits ? static_cast<QWidget*>(&wall) : generate;
            for (QWidget* item : std::array<QWidget*,3>{&side, &wall, generate})
                item->setStyleSheet(item == next ? "border: 2px solid #189ecb; padding: 3px;" : "");
        }
    };
    int singleDirection = side.currentIndex();
    connect(&shellOnly,&QCheckBox::toggled,generate,[&](bool checked) {
        generate->setEnabled(checked && shellOnly.isVisible() && pendingShape.has_value());
    });
    if (whole.isChecked()) side.setCurrentIndex(0);
    connect(&whole, &QCheckBox::toggled, &dialog, [&](bool terrain) {
        if (terrain) singleDirection = side.currentIndex();
        const QSignalBlocker block(side);
        side.setCurrentIndex(terrain ? 0 : singleDirection);
        updatePreview();
    });
    connect(&side, &QComboBox::currentIndexChanged, &dialog, updatePreview);
    connect(&wall, &QSpinBox::valueChanged, &dialog, updatePreview);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    updatePreview();
    if (dialog.exec() == QDialog::Accepted && generate->isEnabled() && pendingShape && studio.activeDraft()) {
        const auto before = studio.activeDraft()->revision();
        const bool world = !whole.isChecked() && studio.activeDraft()->firstValue(solid.entity, "classname") == "worldspawn";
        const int pieces = int(pendingShape->pieces().size());
        const bool rectangular = solid.axisAlignedBox && pieces == 6;
        // Terrain already supplies the complete selection. Single-brush shells
        // carry their final owner and index on each piece, starting with the floor.
        auto walls = pendingShape->resultSelection();
        for (const auto& piece : pendingShape->pieces())
            walls.insert({piece.entity,piece.index});
        if (finishShapeCommit(pendingShape->commit(*studio.activeDraft()),std::move(walls))) {
            if (tool->currentIndex() == Box) tool->setCurrentIndex(Select);
            if (!whole.isChecked()) views.first()->hollowFloor = qMakePair(solid.entity,solid.index);
            if (world && doorLesson && (chatLesson || doorLesson->isVisible())) {
                if (const auto* draft = studio.activeDraft(); draft && draft->revision() == before + 1) {
                    doorLesson->committed(LessonCourse::Room, *draft, {solid.entity, solid.index, -1}, pieces);
                    if (rectangular) {
                        const float inset = side.currentIndex() == 0 ? float(wall.value()) : 0.f;
                        const QVector3D margin(inset, inset, inset);
                        doorLesson->rememberRoom(*draft, solid.entity, solid.index, solid.low + margin, solid.high - margin);
                    }
                }
                refreshDoorLesson();
            }
            auto prefs = userPreferences::store();
            prefs.setValue("editor/hollow/thickness", wall.value());
            if (!whole.isChecked()) prefs.setValue("editor/hollow/side", side.currentIndex());
            hint->setText(shellOnly.isChecked() ? uiText("已生成空壳，内部没有站立空间。Ctrl+Z 可一次还原。")
                                                : uiText("已生成墙体。Ctrl+Z 可一次还原，F5 可进入行走预览。"));
        }
    } else {
        clearShape();
        hint->setText(uiText("已取消掏空。"));
    }
}
void MapEditor::rotateBrush(bool clockwise) {
    transformSelection({}, clockwise ? -1 : 1);
}
const SceneBrush* MapEditor::selectedSolid() const {
    return selectionBrush(scene,entity,brush);
}
bool MapEditor::event(QEvent* event) {
    // A clipboard change in another tab disables paste while this editor is hidden.
    if (event->type() == QEvent::Show)
        updateBrushActions();
    if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
        surfacePanel && tool->currentIndex() == FacePaint && !views.first()->walking && surfaceModeKey(event))
        return true;
    return QWidget::event(event);
}
bool MapEditor::eventFilter(QObject* watched, QEvent* event) {
    // Full-world translations keep brush indices stable. Other commands
    // that need a committed document must not read a stale draft.
    if (pendingSelection) {
        const auto type = event->type();
        auto* job = static_cast<SelectionWatcher*>(pendingSelection.data());
        if (job->regrab && watched==job->regrab->pane) {
            if (type==QEvent::FocusOut || type==QEvent::Hide) job->regrab.reset();
            else if (type==QEvent::Wheel) {
                auto* pane=static_cast<MapViewport*>(watched);
                job->regrab->command.wheel.append(static_cast<QWheelEvent*>(event)->angleDelta().y()/120.f*pane->gridSize());
                event->accept();
                return true;
            } else if (type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick) {
                const auto button=static_cast<QMouseEvent*>(event)->button();
                if (button==Qt::LeftButton) job->confirmGrab(static_cast<MapViewport*>(watched)->camera);
                if (button==Qt::RightButton) job->regrab.reset();
                return true;
            }
        }
        if (job->dragPane && watched==job->dragPane) {
            if (type==QEvent::MouseMove || type==QEvent::MouseButtonRelease) {
                auto* mouse = static_cast<QMouseEvent*>(event);
                if (type==QEvent::MouseMove || mouse->button()==Qt::LeftButton)
                    static_cast<MapViewport*>(job->dragPane.data())->trackMove(*job,mouse);
                return true;
            }
            if (type==QEvent::FocusOut || type==QEvent::UngrabMouse || type==QEvent::Hide) {
                job->dragPane->unsetCursor();
                job->dragPane.clear();
                job->resizing.reset();
                selectionDelta = job->dragBase;
                updateViews(true);
            }
        }
        if (type != QEvent::KeyPress && type != QEvent::ShortcutOverride && type != QEvent::Shortcut &&
            type != QEvent::MouseButtonPress && type != QEvent::MouseButtonDblClick && type != QEvent::Close)
            return false;
        auto* widget = qobject_cast<QWidget*>(watched);
        if (!widget && type == QEvent::Shortcut) widget = QApplication::focusWidget();
        if (!widget || widget->window()!=window()) return false;
        if (type == QEvent::Close && widget!=window()) return false;
        if (!job->rejectedMove.isEmpty()) {
            if (type==QEvent::Close) event->ignore();
            return true;
        }
        const bool canDrag = job->canContinue() && job->preview && !job->isCanceled() &&
                             !job->nextCommand && !job->dragPane && !job->finishing() && !job->save;
        // Translation-only clipboard snapshots cannot represent a stretch.
        // Route those shortcuts through the post-commit command queue.
        const bool interactive = canDrag && job->moveWorld && !job->hasStretch();
        if (interactive && pasteSolids && pasteSolids->localWorld() && workspace->allViews().contains(widget)) {
            if (type==QEvent::MouseButtonPress && static_cast<QMouseEvent*>(event)->button()==Qt::LeftButton)
                return false;
            if ((type==QEvent::KeyPress || type==QEvent::ShortcutOverride) &&
                static_cast<QKeyEvent*>(event)->key()==Qt::Key_Escape) return false;
        }
        if (interactive && type==QEvent::MouseButtonPress) {
            auto* button = qobject_cast<QToolButton*>(widget);
            if (button && toolActions->actions().contains(button->defaultAction())) return false;
            if (tool->currentIndex()==Box && primitive->currentData().toInt()==int(BrushPrimitive::Block) &&
                workspace->allViews().contains(widget) && static_cast<MapViewport*>(widget)->projection()!=Perspective &&
                static_cast<QMouseEvent*>(event)->button()==Qt::LeftButton) return false;
        }
        if (interactive && type==QEvent::Shortcut && toolActions->actions().contains(qobject_cast<QAction*>(watched)))
            return false;
        if (canDrag && (type==QEvent::MouseButtonPress || type==QEvent::MouseButtonDblClick) &&
            workspace->allViews().contains(widget) &&
            static_cast<MapViewport*>(widget)->continueMove(*job,static_cast<QMouseEvent*>(event)))
            return true;
        if (type==QEvent::Shortcut) {
            auto* action = qobject_cast<QAction*>(watched);
            if (interactive && action && (action==copyAction || action->shortcut()==QKeySequence::Delete))
                return false;
            if (interactive && action==pasteAction && !pendingCut) {
                const auto* mime = dynamic_cast<const MovingBrushMime*>(QApplication::clipboard()->mimeData());
                if (mime && mime->local && mime->document==document) return false;
            }
            const bool saving = action && (action->objectName()=="saveEditorMap" ||
                                           action->objectName()=="saveEditorMapAs");
            if (saving && !job->isCanceled() && !job->dragPane &&
                !job->nextCommand && !job->save && !job->saving) return false;
            if (job->finishing() || job->save || job->saving) return true;
            if (action && !job->dragPane && (action==duplicateAction || action==copyAction || action==pasteAction ||
                saving || (job->moveWorld && (action==clockwiseAction ||
                action==counterClockwiseAction || action==componentAction || action==cutAction ||
                action==groupAction || action==ungroupAction || action->shortcut()==QKeySequence::Delete)))) {
                auto& next = static_cast<SelectionWatcher*>(pendingSelection.data())->nextCommand;
                if (!next) next = action;
                hint->setText(uiText("更新完成后执行：%1。Esc 取消。").arg(next->text()));
                return true;
            }
        }
        if (type==QEvent::KeyPress || type==QEvent::ShortcutOverride) {
            auto* key = static_cast<QKeyEvent*>(event);
            const bool nextGrab=key->key()==Qt::Key_G && !key->modifiers();
            if (job->regrab && widget==job->regrab->pane &&
                (nextGrab || key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter ||
                 key->key()==Qt::Key_Escape || key->matches(QKeySequence::Undo))) {
                if (type==QEvent::KeyPress && !key->isAutoRepeat()) {
                    if (key->key()==Qt::Key_Escape || key->matches(QKeySequence::Undo)) job->regrab.reset();
                    else job->confirmGrab(static_cast<MapViewport*>(widget)->camera);
                }
                key->accept();
                return true;
            }
            if (nextGrab && job->viewportDrop && !job->regrab && !job->isCanceled() &&
                !job->nextCommand && !job->save && !job->saving && queuedNudge.isNull() &&
                workspace->allViews().contains(widget) && static_cast<MapViewport*>(widget)->projection()==Perspective) {
                if (type==QEvent::KeyPress && !key->isAutoRepeat()) {
                    auto* pane=static_cast<MapViewport*>(widget);
                    auto& next=job->regrab.emplace();
                    next.pane=widget;
                    next.command.start=pane->camera.eye;
                    next.command.snap=gridSnap && snapSelection ? pane->gridSize() : 0;
                    hint->setText(uiText("正在接续 G 移动，可滚轮调距离、左键放下或 Esc 取消。"));
                }
                key->accept();
                return true;
            }
            if (interactive && workspace->allViews().contains(widget)) {
                if (static_cast<MapViewport*>(widget)->hasMarquee() &&
                    (key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter || key->key()==Qt::Key_Escape))
                    return false;
                if (tool->currentIndex()==Box && pendingPrimitiveAxis && boundsPreview) {
                    if (key->key()==Qt::Key_Escape) return false;
                    if (key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter) {
                        if (type==QEvent::KeyPress) job->confirmBlock = true;
                        key->accept();
                        return true;
                    }
                }
            }
            if (key->key()==Qt::Key_Escape || key->matches(QKeySequence::Undo)) {
                if (!job->confirmedGrabs.isEmpty() || job->batchingGrabs) {
                    // Never cancel earlier confirmed drops with the unfinished tail.
                    if (type==QEvent::KeyPress && !key->isAutoRepeat() && !job->confirmedGrabs.isEmpty())
                        job->confirmedGrabs.removeLast();
                    key->accept();
                    return true;
                }
                if (job->finishing() && !job->save && !job->saving) {
                    // The latest command has its own undo boundary even before
                    // it reaches the live draft. Keep the preceding translation.
                    if (type==QEvent::KeyPress) {
                        job->undoFinal = job->applying;
                        job->finalEdit = {};
                        job->deletingAll = job->placed = false;
                        if (placing()) clearShape();
                        updateViews(true);
                    }
                    key->accept();
                    return true;
                }
                if (job->save || job->saving) { key->accept(); return true; }
                if (type==QEvent::KeyPress) {
                    if (job->dragPane) {
                        job->dragPane->unsetCursor();
                        job->dragPane.clear();
                        job->resizing.reset();
                        selectionDelta = job->dragBase;
                        updateViews(true);
                    } else if (key->matches(QKeySequence::Undo) && !job->moves.isEmpty()) {
                        job->moves.removeLast();
                        selectionDelta = solids.isEmpty() ? QVector3D{} : job->offsetFor(*solids.cbegin());
                        updateViews(true);
                    } else if (key->matches(QKeySequence::Undo) && job->undoSteps<job->stagedOffsets.size()) {
                        ++job->undoSteps;
                        selectionDelta = solids.isEmpty() ? QVector3D{} : job->offsetFor(*solids.cbegin());
                        updateViews(true);
                    } else pendingSelection->cancel();
                }
                key->accept();
                return true;
            }
            if (type==QEvent::ShortcutOverride) return false;
            if (!job->regrab && job->confirmedGrabs.isEmpty() && !job->batchingGrabs &&
                !job->dragPane && !job->nextCommand && !job->isCanceled() && !job->finishing() && !job->save &&
                !placing() && tool->currentIndex()==Select && !solids.isEmpty() && key->key()>=Qt::Key_Left && key->key()<=Qt::Key_Down &&
                !(key->modifiers() & ~Qt::KeypadModifier) && workspace->allViews().contains(widget))
                return false;
        }
        if (type==QEvent::MouseButtonPress && static_cast<QMouseEvent*>(event)->button()==Qt::MiddleButton)
            return false;
        if (type==QEvent::Close) event->ignore();
        hint->setText(uiText("正在更新固体，完成后可继续编辑或保存。Esc 取消。"));
        return true;
    }
    if (watched == pointLinkButton && event->type() == QEvent::KeyPress && pointLinkButton->isChecked() &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        pointLinkButton->setChecked(false);
        return true;
    }
    if (watched == segmentInput && selectedPrimitive && event->type() == QEvent::KeyPress) {
        const auto key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Escape) { clearShape(); return true; }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            segmentInput->interpretText();
            applySelectedSegments();
            return true;
        }
    }
    if (pendingPrimitiveAxis && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            if (editingRidge) tool->setCurrentIndex(Select);
            else clearShape();
            return true;
        }
        if (key->key() == Qt::Key_Enter || key->key() == Qt::Key_Return) {
            if (auto* spin = qobject_cast<QAbstractSpinBox*>(watched)) spin->interpretText();
            confirmPrimitive();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
bool MapEditor::editingSegments() const {
    return selectedPrimitive && segmentInput->value() != selectedPrimitive->segments;
}
void MapEditor::previewSelectedSegments() {
    segmentPreview.reset();
    auto* draft = studio.activeDraft();
    if (editingSegments() && draft) {
        auto preview = BrushReshape::resegmentPrimitive(*draft,scene,*selectedPrimitive,segmentInput->value());
        if (preview)
            segmentPreview = preview.value();
        else
            hint->setText(preview.error().message);
    }
    updateViews();
}
void MapEditor::applySelectedSegments() {
    auto* draft = studio.activeDraft();
    if (!segmentPreview || !draft) return;
    const auto replacement = segmentPreview->resultSelection();
    const auto result = segmentPreview->commit(*draft);
    changed(result);
    if (result) setSelection(replacement);
}
const char* MapEditor::creationInstructions() const {
    if (primitive->currentData().toInt()==QuickShapePanel::itemValue)
        return "在右侧调整预览，单击二维网格放置。";
    if (extensionSelected()) return "选中固体后，在顶视图从端面向外拖出路径。松手预览，Enter 或右键生成，Esc 取消。";
    if (primitive->currentData().toInt()==patternShape) return "在二维视图单击图案中心，选择文字或 PNG 后预览并生成。";
    return freehandSelected() ? strokeInstructions : boxInstructions;
}
bool MapEditor::freehandSelected() const { return primitive->currentData().toInt() == freehandShape; }
bool MapEditor::extensionSelected() const { return primitive->currentIndex() < 0; }
void MapEditor::showStrokeControls(bool visible) {
    creationForm->setRowVisible(strokePointHeight,false);
    for (QWidget* control : std::array<QWidget*,4>{strokeWidth, strokeMode, strokeSmoothing, showStrokeSeams})
        creationForm->setRowVisible(control, visible);
}
void MapEditor::recordStrokeStep() {
    if (deferStrokeHistory || !strokeFinished || !stroke) return;
    if (!extensionSelected() && stroke->terrain==StrokeTerrain::None) {
        strokeHistory.clear();
        strokeHistoryIndex = -1;
        return;
    }
    if (strokeHistoryIndex>=0 && strokeHistory[strokeHistoryIndex].stroke==*stroke) {
        strokeHistory[strokeHistoryIndex].selectedPoint = selectedStrokePoint;
        return;
    }
    strokeHistory.resize(strokeHistoryIndex+1);
    strokeHistory.append({*stroke,selectedStrokePoint});
    while (strokeHistory.size()>historyLevels+1) strokeHistory.removeFirst();
    strokeHistoryIndex = strokeHistory.size()-1;
}

void MapEditor::stepStrokeHistory(bool forward) {
    const auto next = strokeHistoryIndex+(forward ? 1 : -1);
    if (next<0 || next>=strokeHistory.size()) return;
    strokeHistoryIndex = next;
    const auto& step = strokeHistory[next];
    stroke = step.stroke;
    selectedStrokePoint = step.selectedPoint;
    QScopedValueRollback defer(deferStrokeHistory,true);
    if (!extensionSelected()) syncStrokeControls();
    refreshStroke();
}

void MapEditor::syncStrokeControls() {
    primitiveSeed = stroke->seed;
    const QSignalBlocker shapeGuard(primitive), widthGuard(strokeWidth), depthGuard(thickness),
                         segmentGuard(sides), smoothingGuard(strokeSmoothing);
    const auto shape = stroke->terrain==StrokeTerrain::Mountain ? BrushPrimitive::Mountain : BrushPrimitive::Cliff;
    primitive->setCurrentIndex(primitive->findData(int(shape)));
    strokeWidth->setValue(stroke->width);
    thickness->setValue(stroke->depth);
    sides->setValue(stroke->terrainSegments);
    strokeSmoothing->setValue(qRound(100*stroke->smoothing));
}

bool MapEditor::reopenRidge(int owner, int index) {
    auto* draft=studio.activeDraft();
    StoredRidge source;
    if (!draft) return false;
    if (!draft->readRidge(owner,index,source)) {
        const int row=draft->rowOfEntity(owner);
        if (row<0 || index<0 || index>=draft->document().entities()[row].brushes.size()) return false;
        const auto& brush=draft->document().entities()[row].brushes[index];
        if (brush.faces.isEmpty()) return false;
        const auto header=draft->document().view({brush.span.begin,brush.faces.first().span.begin});
        if (!header.contains("// GAMS-PRIMITIVE freehand-mountain") && !header.contains("// GAMS-PRIMITIVE freehand-cliff")) return false;
        hint->setText(uiText("这段地形没有与固体匹配的笔画记录，无法恢复原控制点。"));
        return true;
    }
    setSelection({});
    tool->setCurrentIndex(Box);
    editingRidge=source;
    propertiesDock->setWindowTitle(uiText("编辑山脊"));
    stroke=source.stroke;
    if (!stroke->pointsAreControls) {
        if (stroke->pointHeights.isEmpty()) stroke->points=freehandControlPoints(*stroke);
        stroke->pointsAreControls=true;
        stroke->tolerance=0;
    }
    pendingPrimitiveAxis=stroke->axis;
    strokeFinished=true;
    syncStrokeControls();
    sides->setEnabled(true);
    creationForm->setRowVisible(sides,true);
    showStrokeControls(true);
    shapePreview=scene;
    shapePreview->brushes.removeIf([&](const SceneBrush& b) {
        return b.entity==owner && b.index>=source.first && b.index<source.first+source.count;
    });
    refreshStroke();
    updateViews();
    return true;
}

void MapEditor::showExtensionError(const QString& reason) {
    extensionWarning=uiText("无法续建 · %1").arg(reason);
    hint->setText(extensionWarning);
}

void MapEditor::cancelStrokeValidation() {
    extensionWarning.clear();
    confirmAfterValidation=false;
    if (!strokeValidation) return;
    strokeValidation->cancel();
    strokeValidation->deleteLater();
    strokeValidation=nullptr;
}

void MapEditor::refreshExtension(const MapDraft& draft) {
    const auto points=stroke->points;
    const auto pick=extensionPickDistance;
    QList<QPointF> trimmed;
    // Only initial pen jitter may be removed, and only if the full path fails.
    if (strokeHistoryIndex<0 && points.size()>2 && points.size()<=512) {
        const double slip=pick*(extensionSlipPixels/extensionPickPixels);
        int next=1;
        while (next<points.size() && QLineF(points.first(),points[next]).length()<=slip) ++next;
        if (next>1 && next<points.size()) {
            trimmed=points;
            trimmed.remove(1,next-1);
        }
    }
    auto mesh=previewStrokeDrag(draft,scene,solids,points,pick,&strokeDragCache,selectedStrokePoint);
    if (!mesh && !trimmed.isEmpty()) {
        auto retry=previewStrokeDrag(draft,scene,solids,trimmed,pick,&strokeDragCache);
        if (retry) mesh=std::move(retry);
    }
    if (!mesh) {
        showExtensionError(mesh.error().message);
        return;
    }

    struct Checked {
        Result<StrokeExtension> result;
        QList<QPair<QVector3D,QVector3D>> edges;
        bool trimmed{};
    };
    const bool solidHint=supportsSolidHint && supportsSolidHint();
    const auto texture=material->text().trimmed();
    auto validate=[points,trimmed,pick,solidHint,texture](const MapDraft& source, const BrushScene& geometry,
                                                        const BrushKeys& selection, const std::function<bool()>& cancelled) {
        auto generate=[&](const QList<QPointF>& path) {
            return extendAlongStroke(source,geometry,selection,path,pick,solidHint,texture,cancelled);
        };
        Checked checked{generate(points)};
        if (!checked.result && !trimmed.isEmpty() && !(cancelled && cancelled())) {
            if (auto retry=generate(trimmed)) {
                checked.result=std::move(retry);
                checked.trimmed=true;
            }
        }
        if (checked.result) {
            std::set<std::pair<PrimitivePoint,PrimitivePoint>> seen;
            for (const auto& face : checked.result.value().faces) {
                if (cancelled && cancelled()) break;
                for (int i=0;i<face.size();++i) {
                    const auto a=face[i], b=face[(i+1)%face.size()];
                    const auto from=coords(a), to=coords(b);
                    if (seen.insert(std::minmax(from,to)).second) checked.edges.append({a,b});
                }
            }
        }
        return checked;
    };
    auto showChecked=[this,trimmed](const Checked& checked) {
        if (!checked.result) {
            strokeEdges.clear();
            strokeSurfaces.clear();
            showExtensionError(checked.result.error().message);
            return;
        }
        if (checked.trimmed) {
            stroke->points=trimmed;
            if (strokeHistoryIndex==0) strokeHistory[0].stroke=*stroke;
        }
        strokeExtension=checked.result.value();
        strokeSurfaces=strokeExtension->faces;
        strokeEdges=checked.edges;
        if (strokeExtension->batchCounts.size()>1)
            hint->setText(uiText("续建预览 · 自动分为 %1 段，共 %2 个新固体。Enter 或右键生成，Esc 取消。")
                          .arg(strokeExtension->batchCounts.size()).arg(strokeExtension->count));
        else
            hint->setText(uiText("续建预览 · %1 个新固体。拖点调整，双击虚线加点，Delete 删点，Ctrl+Z 撤销。Enter 或右键生成，Esc 取消。").arg(strokeExtension->count));
    };
    // Keep small edits immediate. Terrain can split each section into multiple solids.
    if (mesh.value().sections<96) {
        showChecked(validate(draft,scene,solids,{}));
        return;
    }
    strokeSurfaces=mesh.value().faces;
    strokeEdges=mesh.value().edges;
    hint->setText(uiText("正在载入预览…"));
    auto* watcher=new QFutureWatcher<Checked>(this);
    strokeValidation=watcher;
    connect(watcher,&QFutureWatcherBase::finished,this,
            [this,watcher,showChecked,points,selection=solids,id=document,version=revision] {
        if (strokeValidation!=watcher) return;
        strokeValidation=nullptr;
        watcher->deleteLater();
        const bool confirm=std::exchange(confirmAfterValidation,false);
        const auto* live=studio.activeDraft();
        if (!extensionSelected() || !stroke || stroke->points!=points || watcher->isCanceled()) return;
        if (!live || live->documentId()!=id || live->revision()!=version || selection!=solids) {
            strokeEdges.clear();
            strokeSurfaces.clear();
            showExtensionError(uiText("草稿已改变，请重新选择固体。"));
        } else showChecked(watcher->result());
        for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->requestFrame();
        if (confirm && strokeExtension) confirmPrimitive();
    });
    watcher->setFuture(QtConcurrent::run([validate,source=draft.forkForBrushEdit(),geometry=scene,selection=solids](QPromise<Checked>& task) {
        auto checked=validate(*source,geometry,selection,[&task]{return task.isCanceled();});
        if (!task.isCanceled()) task.addResult(std::move(checked));
    }));
}

void MapEditor::refreshStroke() {
    if (!stroke)
        return;
    cancelStrokeValidation();
    if (extensionSelected()) {
        strokeExtension.reset();
        strokeEdges.clear();
        strokeSurfaces.clear();
        if (strokeFinished && !stroke->closed) {
            const auto* draft=studio.activeDraft();
            if (!draft || document!=draft->documentId() || revision!=draft->revision())
                showExtensionError(uiText("草稿已改变，请重新选择固体。"));
            else refreshExtension(*draft);
        } else if (strokeFinished) showExtensionError(uiText("续建需要开放路径，请从端面向外重新画线。"));
        recordStrokeStep();
        for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->requestFrame();
        return;
    }
    const auto shape = BrushPrimitive(primitive->currentData().toInt());
    stroke->terrain = shape == BrushPrimitive::Mountain ? StrokeTerrain::Mountain :
                      shape == BrushPrimitive::Cliff ? StrokeTerrain::Cliff : StrokeTerrain::None;
    const bool terrain = stroke->terrain != StrokeTerrain::None;
    stroke->seed = primitiveSeed;
    stroke->terrainSegments = sides->value();
    creationForm->setRowVisible(strokeMode,!terrain);
    creationForm->setRowVisible(strokePointHeight,terrain && strokeFinished);
    strokePointHeight->setEnabled(selectedStrokePoint>=0);
    {
        const QSignalBlocker block(strokePointHeight);
        strokePointHeight->setValue(stroke->pointHeights.value(selectedStrokePoint));
    }
    stroke->fillClosed = !terrain && strokeMode->currentIndex() == 1;
    stroke->smoothing = strokeSmoothing->value() / 100.;
    strokeMode->setEnabled(strokeFinished && stroke->closed);
    strokeWidth->setEnabled(!(stroke->closed && stroke->fillClosed));
    stroke->depth = thickness->value();
    stroke->width = strokeWidth->value();
    recordStrokeStep();
    strokeEdges.clear();
    strokeSeams.clear();
    strokeSurfaces.clear();
    // Snap the moving pen without replacing the last editable corner after release.
    auto preview = *stroke;
    if (!strokeFinished && preview.closed) preview.points.last() = preview.points.first();
    const auto geometry = freehandGeometry(preview,&strokeCrests);
    if (geometry) {
        using Edge = std::pair<PrimitivePoint, PrimitivePoint>;
        std::map<Edge, int> baseEdges;
        auto surface = [this](const PrimitiveFace& face) {
            QList<QVector3D> vertices;
            for (auto p : face) vertices.append(QVector3D(p[0],p[1],p[2]));
            strokeSurfaces.append(vertices);
        };
        for (const auto& solid : geometry.value()) {
            const auto& base = solid.first();
            for (int i = 0; i < base.size(); ++i)
                ++baseEdges[std::minmax(base[i], base[(i+1)%base.size()])];
            surface(base);
            surface(solid.last());
        }
        // Each extruded part lists its side quads between its two caps.
        std::set<Edge> boundary, seams;
        for (const auto& solid : geometry.value()) {
            for (qsizetype i = 1; i + 1 < solid.size(); ++i) {
                const auto& side = solid[i];
                const bool exposed = baseEdges.at(std::minmax(side.first(), side.last())) == 1;
                if (exposed) surface(side);
                auto& edges = exposed ? boundary : seams;
                for (int j = 0; j < 4; ++j)
                    edges.insert(std::minmax(side[j],side[(j+1)%4]));
            }
        }
        auto appendEdge = [](auto& output, const Edge& edge) {
            const auto& [a,b] = edge;
            output.append({QVector3D(a[0],a[1],a[2]), QVector3D(b[0],b[1],b[2])});
        };
        for (const auto& edge : boundary) appendEdge(strokeEdges, edge);
        for (const auto& edge : seams)
            if (!boundary.contains(edge)) appendEdge(strokeSeams, edge);
        if (strokeFinished) {
            if (editingRidge) hint->setText(uiText("正在编辑原山脊 · %1 块笔刷。右键或 Enter 应用修改，Esc 取消。").arg(geometry.value().size()));
            else if (terrain) hint->setText(uiText("地形预览 · %1 块笔刷。双击虚线加点，Delete 删点，Ctrl+Z 撤销。画线视图拖点改走向，其他二维视图拖点调高。右键或 Enter 生成。").arg(geometry.value().size()));
            else hint->setText(uiText("拖点修形，也可在「对象」中选择山体或岩壁。右键或 Enter 生成，Esc 取消。"));
        }
    } else if (strokeFinished)
        hint->setText(uiText(geometry.error().message.toUtf8().constData()));
    for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->requestFrame();
}
template<class Edit>
auto MapEditor::runBrushEdit(const QString& label, Edit edit) -> std::invoke_result_t<Edit, MapDraft&> {
    auto prepared = studio.activeDraft()->forkForBrushEdit();
    const auto expected = prepared->revision();
    using Prepared = std::pair<std::invoke_result_t<Edit, MapDraft&>, BrushScene>;
    // Workers own their snapshot. A canceled or stale edit cannot publish its cache.
    auto nextCache = std::make_shared<BrushMeshCache>(meshCache);
    const bool bulk = solids.size() >= boundsPreviewThreshold ||
                      (pasteSolids && pasteSolids->previewKeys().size() >= boundsPreviewThreshold);
    auto job = QtConcurrent::run(bulk ? selectionEditPool() : QThreadPool::globalInstance(),
                                 [prepared, expected, nextCache, edit = std::move(edit)](QPromise<Prepared>& task) {
        if (task.isCanceled()) return;
        QElapsedTimer timer;
        timer.start();
        auto result = edit(*prepared);
        const auto editMs = timer.restart();
        if (task.isCanceled()) return;
        BrushScene geometry;
        if (result && prepared->revision() != expected) geometry = BrushScene::build(*prepared,nullptr,nextCache.get());
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("brush edit_ms=%lld geometry_ms=%lld",editMs,timer.elapsed());
        task.addResult(Prepared{std::move(result), std::move(geometry)});
    });
    QScopedValueRollback preparing(preparingSelection,bulk);
    QFutureWatcher<Prepared> watcher;
    watcher.setFuture(job);
    if (!job.isFinished()) {
        QEventLoop quick;
        connect(&watcher, &QFutureWatcherBase::finished, &quick, &QEventLoop::quit);
        QTimer::singleShot(120, &quick, &QEventLoop::quit);
        quick.exec(QEventLoop::ExcludeUserInputEvents);
    }
    if (!job.isFinished()) {
        QProgressDialog progress(label, uiText("取消"), 0, 0, this);
        progress.setObjectName("brushEditProgress");
        progress.setWindowModality(Qt::ApplicationModal);
        connect(&watcher, &QFutureWatcherBase::finished, &progress, &QDialog::accept);
        connect(&progress, &QProgressDialog::canceled, &progress, &QDialog::reject);
        if (progress.exec() != QDialog::Accepted) {
            job.cancel();
            return Error{"brush.cancelled", uiText("已取消。"), {}};
        }
    }
    preparingSelection = false;
    auto [result, geometry] = job.takeResult();
    if (!result) return result;
    auto* live = studio.activeDraft();
    if (!live) return Error{"brush.stale", uiText("草稿已变化，请重新执行操作。"), {}};
    const auto committed = live->commitBrushEdit(expected, *prepared);
    if (!committed) return committed.error();
    if (committed.value()) {
        meshCache = std::move(*nextCache);
        QScopedValueRollback ready(preparedBrushScene, &geometry);
        studio.refreshDraft();
    }
    return result;
}
void MapEditor::confirmPrimitive() {
    auto* draft = studio.activeDraft();
    if (!pendingPrimitiveAxis || (!boundsPreview && !stroke) || (stroke && !strokeFinished)) return;
    if (extensionSelected()) {
        if (strokeValidation) {
            confirmAfterValidation=true;
            hint->setText(uiText("正在载入预览…"));
            return;
        }
        if (!draft || document!=draft->documentId() || revision!=draft->revision() ||
            (strokeExtension && draft->rowOfEntity(strokeExtension->owner)<0)) {
            strokeExtension.reset();
            strokeEdges.clear();
            strokeSurfaces.clear();
            showExtensionError(uiText("草稿已改变，请重新选择固体。"));
            updateViews();
            return;
        }
        if (!strokeExtension || strokeEdges.isEmpty()) {
            if (extensionWarning.isEmpty()) showExtensionError(uiText("续建预览已失效，请拖动控制点重新预览。"));
            else hint->setText(extensionWarning);
            updateViews();
            return;
        }
        const auto& extension=*strokeExtension;
        const int owner=extension.owner;
        const int row=draft->rowOfEntity(owner);
        const int first=int(draft->document().entities()[row].brushes.size());
        const int count=extension.count;
        const auto result=runBrushEdit(uiText("正在生成固体…"), [extension](MapDraft& target) {
            return target.appendStrokeExtension(extension.document,extension.revision,extension.owner,extension.bytes,extension.count);
        });
        if (!result) { showExtensionError(result.error().message); updateViews(); return; }
        clearShape();
        tool->setCurrentIndex(Select);
        BrushKeys keys;
        for (int i=0;i<count;++i) keys.insert({owner,first+i});
        setSelection(std::move(keys));
        return;
    }
    if (!draft || (stroke && strokeEdges.isEmpty())) return;
    if (editingRidge && stroke) {
        const auto source=*editingRidge;
        const int row=draft->rowOfEntity(source.owner);
        if (row<0) return;
        const int previousCount=int(draft->document().entities()[row].brushes.size());
        const auto result=runBrushEdit(uiText("正在生成固体…"), [source, drawing = *stroke](MapDraft& target) {
            return target.replaceRidge(source, drawing);
        });
        if (!result) { hint->setText(uiText(result.error().message.toUtf8().constData())); return; }
        const int newCount=source.count+int(draft->document().entities()[row].brushes.size())-previousCount;
        clearShape();
        tool->setCurrentIndex(Select);
        BrushKeys keys;
        for (int i=0; i<newCount; ++i) keys.insert({source.owner,source.first+i});
        setSelection(std::move(keys));
        return;
    }
    // Attaching a profile WAD refreshes the editor and clears the transient wireframe.
    const auto bounds = boundsPreview;
    const auto drawing = stroke;
    const int axis = *pendingPrimitiveAxis;
    createBrushes([drawing, bounds, axis, shape = BrushPrimitive(primitive->currentData().toInt()),
                   segments = sides->value(), integer = !fractionalPrimitives, axes = faceAxes,
                   scale = defaultTextureScale, seed = primitiveSeed](MapDraft& target,const QString& name) {
        return drawing ? target.addFreehand(*drawing,name,axes,scale) :
            target.addPrimitive(shape,coords(bounds->low),coords(bounds->high),axis,segments,name,integer,axes,scale,seed);
    }, !drawing && primitive->currentData().toInt() == int(BrushPrimitive::Block));
}
void MapEditor::createPattern(QVector3D anchor, int axis) {
    auto* draft = studio.activeDraft();
    if (!draft) return;
    const auto doc = draft->documentId();
    const auto revisionAtOpen = draft->revision();
    PatternDesign initial;
    initial.anchor = coords(anchor);
    initial.axis = axis;
    initial.depth = thickness->value();
    initial.integerPoints = !fractionalPrimitives;
    const auto pattern = choosePattern(this,initial);
    if (!pattern) return;
    draft = studio.activeDraft();
    if (!draft || draft->documentId()!=doc || draft->revision()!=revisionAtOpen) {
        hint->setText(uiText("草稿已变化，请重新预览图案。"));
        return;
    }
    createBrushes([pattern, axes = faceAxes, scale = defaultTextureScale](MapDraft& target,const QString& name) {
        return target.addPattern(*pattern,name,axes,scale);
    });
}
void MapEditor::createBrushes(const std::function<Result<bool>(MapDraft&,const QString&)>& generate, bool block) {
    auto* draft = studio.activeDraft();
    if (!draft) return;
    const auto source = draft->documentId();
    const auto before = draft->revision();
    int worldRow = 0;
    while (worldRow < draft->document().entities().size() &&
           draft->firstValue(draft->entityIdAt(worldRow), "classname") != "worldspawn")
        ++worldRow;
    const int firstNewBrush = worldRow < draft->document().entities().size()
                                  ? int(draft->document().entities()[worldRow].brushes.size()) : 0;
    const auto name = material->text().trimmed();
    const auto attached = attachMaterial(name);
    if (!attached) {
        hint->setText(attached.error().message);
        reportLessonResult(guidance::Action::Create, source, before, attached.error().code);
        return;
    }
    const auto result = runBrushEdit(uiText("正在生成固体…"), [generate, name](MapDraft& target) {
        return generate(target, name);
    });
    if (!result) {
        hint->setText(result.error().message);
        reportLessonResult(guidance::Action::Create, source, before, result.error().code);
        return;
    }
    recordTextureUse(name);
    BrushKeys created;
    for (int i = firstNewBrush; i < draft->document().entities()[worldRow].brushes.size(); ++i)
        created.insert({draft->entityIdAt(worldRow), i});
    if (block && created.size() == 1 && doorLesson && (chatLesson || doorLesson->isVisible()))
        doorLesson->committed(LessonCourse::Block, *draft, {draft->entityIdAt(worldRow), firstNewBrush, -1});
    if (toolPractice && block && result.value() && created.size() == 1) toolPractice->passed(Box);
    if (resizeAfterCreate) tool->setCurrentIndex(Select);
    setSelection(std::move(created));
    reportLessonResult(guidance::Action::Create, source, before);
}
void MapEditor::clearShape() {
    resetShape();
    // The prepared vertex scene is installed synchronously by finishShapeCommit.
    // Its final selection will update the actions and views once.
    if (!selectionRefresh && !(preparedBrushScene && tool->currentIndex()==Vertex)) {
        updateBrushActions();
        updateViews();
    }
}
void MapEditor::resetShape() {
    modelRotationPreview.reset();
    scalePreview.reset();
    segmentPreview.reset();
    if (selectedPrimitive) {
        const QSignalBlocker block(segmentInput);
        if (!segmentInput->hasFocus()) segmentInput->setValue(selectedPrimitive->segments);
    }
    const auto* moving = static_cast<SelectionWatcher*>(pendingSelection.data());
    if (!moving || !moving->moveWorld || !moving->preview) selectionDelta = {};
    if (selectionMenu)
        selectionMenu->close();
    pastePointStamp.reset();
    pasteSolids.reset();
    pathNodes.clear();
    strokePreviewTimer.stop();
    if (stroke && !freehandSelected()) {
        showStrokeControls(false);
        hint->setText(uiText(creationInstructions()));
    }
    selectedStrokePoint = -1;
    strokeCrests.clear();
    strokeHistory.clear();
    strokeHistoryIndex = -1;
    if (editingRidge && tool->currentIndex()==Box) propertiesDock->setWindowTitle(uiText("新建对象"));
    editingRidge.reset();
    stroke.reset();
    cancelStrokeValidation();
    strokeDragCache={};
    strokeExtension.reset();
    extensionPickDistance=0;
    if (strokeWidth) strokeWidth->setEnabled(true);
    if (strokeMode) strokeMode->setEnabled(false);
    strokeSurfaces.clear();
    strokeSeams.clear();
    strokeFinished=false;
    strokeEdges.clear();
    boundsPreview.reset();
    handlePreview.reset();
    pendingPrimitiveAxis.reset();
    pasteStamp.reset();
    pasteOffset.reset();
    pendingShape.reset();
    shapePreview.reset();
    cutLine.reset();
    handles.clear();
    selectedVertices.clear();
    handleDelta = {};
}
void MapEditor::updateCut() {
    if (!cutLine || solids.isEmpty()) return;
    showShape(BrushReshape::cutSelection(*studio.activeDraft(), scene, solids, cutLine->start, cutLine->end,
                                         cutLine->extrusion, ClipSide(clipSide->currentIndex())));
}
void MapEditor::showShape(const Result<BrushReshape>& result) {
    pendingShape.reset();
    shapePreview.reset();
    if (!result)
        hint->setText(result.error().message);
    else {
        pendingShape = result.value();
        if (pendingShape->selectionPreview()) {
            shapePreview = *pendingShape->selectionPreview();
            hint->setText(cutLine ? uiText("白色保留，红色舍弃。拖端点调整切线，按 Enter 确认，Esc 取消。") : uiText("顶点与边预览 · 松开应用，Esc 取消。"));
            updateViews();
            return;
        }
        shapePreview = scene;
        auto& previewBrushes = shapePreview->brushes;
        const auto& pieces = pendingShape->pieces();
        if (pasteStamp) {
            previewBrushes.append(pieces.first());
            hint->setText(uiText("粘贴固体 · 在网格中单击放置，Esc 取消。"));
            updateViews();
            return;
        }
        for (int i = 0; i < previewBrushes.size(); ++i) {
            if (previewBrushes[i].entity != entity)
                continue;
            if (previewBrushes[i].index > brush)
                previewBrushes[i].index += int(pieces.size()) - 1;
            else if (previewBrushes[i].index == brush)
                previewBrushes[i] = pieces.first();
        }
        for (int i = 1; i < pieces.size(); ++i)
            previewBrushes.append(pieces[i]);
        hint->setText(uiText("顶点预览 · 松开鼠标应用，Esc 取消。"));
    }
    updateViews();
}
bool MapEditor::commitShape() {
#ifdef GAMS_QA_TRACE
    QaOperation measure(this,"shape_commit");
#endif
    if (!pendingShape)
        return false;
    BrushKeys resultKeys = pendingShape->resultSelection();
    if (!pendingShape->selectionPreview()) {
        const auto& first = pendingShape->pieces().first();
        resultKeys.insert({first.entity,first.index});
    }
    auto& draft = *studio.activeDraft();
    const auto before = draft.revision();
    auto write = [&] {
#ifdef GAMS_QA_TRACE
        QaOperation timed(this,"shape_write_undo");
#endif
        return pendingShape->commit(draft);
    };
    const auto result = write();
    // Only a validated vertex drag can supply this snapshot. Re-read every
    // changed solid from the published document. A filtered scene, changed
    // owner/order, new piece count or ambiguous geometry takes the full path.
    const auto local = [&]() -> std::optional<BrushScene> {
        auto reject = [&](const char* reason) -> std::optional<BrushScene> {
#ifdef GAMS_QA_TRACE
            measure.result = reason;
#else
            Q_UNUSED(reason);
#endif
            return {};
        };
        if (!result || !result.value()) return reject("no_change");
        if (draft.revision()!=before+1 || draft.revisionReason()!="reshape_selection")
            return reject("revision");
        if (tool->currentIndex()!=Vertex || handles.isEmpty() || !pendingShape->selectionPreview() ||
            preparedBrushScene) return reject("not_vertex_drag");
        const auto& preview = pendingShape->selectionPreview()->brushes;
        if (preview.size()!=scene.brushes.size()) return reject("piece_count");
        QList<int> edited;
        int faceChanges = 0;
        for (int i=0;i<preview.size();++i) {
            const auto& prev = scene.brushes.at(i);
            const auto& next = preview.at(i);
            if (prev.entity!=next.entity || prev.index!=next.index) return reject("source_order");
            if (!prev.faces.isSharedWith(next.faces)) {
                edited.append(i);
                faceChanges += prev.faces.size()!=next.faces.size();
            }
        }
#ifdef GAMS_QA_TRACE
        measure.touched = int(edited.size());
        measure.topology = faceChanges;
#endif
        if (scene.brushes.size()<512 || edited.isEmpty() || edited.size()>256)
            return reject("edit_size");
        if (scene.omitted || problemSolo || !hiddenEntities.isEmpty() || !hiddenBrushes.isEmpty() ||
            !isolatedGroup.isEmpty() || (cordonViews && cordonEnabled) ||
            scene.brushes.size()!=renderedBrushBounds.size() || scene.points.size()!=modelPoints.size())
            return reject("filtered_scene");
        const auto& doc = draft.document();
        qsizetype total = 0;
        for (const auto& owner : doc.entities()) total += owner.brushes.size();
        if (total!=preview.size()) return reject("incomplete_scene");
        BrushScene prepared = scene;
        auto* output = prepared.brushes.data();
        bool worldOnly = true;
        for (int i : edited) {
            const auto& prev = scene.brushes.at(i);
            const int row = draft.rowOfEntity(prev.entity);
            if (row<0 || row>=doc.entities().size()) return reject("owner");
            const auto& source = doc.entities().at(row).brushes;
            if (prev.index<0 || prev.index>=source.size()) return reject("brush_index");
            const auto classname = draft.firstValue(prev.entity,"classname");
            worldOnly &= classname=="worldspawn";
            SceneBrush mesh{prev.entity,prev.index};
            if (!SceneBrush::mesh(doc,source.at(prev.index),mesh,classname)) return reject("remesh");
            mesh.lightmapStep = prev.lightmapStep;
            mesh.renderMode = prev.renderMode;
            mesh.renderAmount = prev.renderAmount;
            mesh.renderEffect = prev.renderEffect;
            mesh.walkThrough = prev.walkThrough;
            output[i] = std::move(mesh);
        }
        for (auto& b : prepared.brushes) b.sourceDigest = doc.sha256();
#ifdef GAMS_QA_TRACE
        measure.result = worldOnly ? "local_world" : "local_entities";
#endif
        return prepared;
    };
    if (auto ready = local()) {
        QScopedValueRollback snapshot(preparedBrushScene,&*ready);
        return finishShapeCommit(result,std::move(resultKeys));
    }
    return finishShapeCommit(result,std::move(resultKeys));
}
bool MapEditor::finishShapeCommit(const Result<bool>& result, BrushKeys resultKeys) {
#ifdef GAMS_QA_TRACE
    QaOperation measure(this,"publish_shape");
#endif
    const bool clipped = cutLine.has_value();
    const bool movedHandle = !handles.isEmpty() && !handleDelta.isNull();
    clearShape();
    changed(result);
    if (result) {
        setSelection(resultKeys);
        if (toolPractice && result.value() && (clipped || movedHandle))
            toolPractice->passed(clipped ? ClipBrush : Vertex);
        hint->setText(uiText("几何已更新 · Ctrl+Z 撤销，F5 试走。"));
    }
    return bool(result);
}
void MapEditor::restoreConfiguration(const QSettings& prefs) {
    const auto controls = WalkControls::load(prefs);
    if (controls.game != walkControls.game && walkingPosition()) stopPreview();
    walkControls = controls;
    walkButton->setText(walkButtonText(walkControls.game, views.first()->walking));
    walkButton->setToolTip(QStringLiteral("%1 · %2 u/s")
        .arg(walkControls.game == WalkGame::HalfLife ? "Half-Life" : "CS 1.6").arg(walkControls.maxSpeed));
    walkMouseLook = prefs.value("editor/navigation/walkMouseLook", true).toBool();
    const auto resources = prefs.value("editor/game/resources").toMap();
    defaultTextureScale = qBound(.001, resources.value("scale", 1.).toDouble(), 128.);
    materials->setBrightness(resources.value("brightness", 100).toInt());
    updateMaterialButton();
    auto flag = [&](const char* key, bool initial = false) { return prefs.value(key, initial).toBool(); };
    fractionalPrimitives = flag("editor/primitive/fractional",true);
    restoreCut = flag("editor/clipboard/restoreCut");
    if (!restoreCut) pendingCut.reset();
    rotatePointAngles = flag("editor/clone/rotatePointAngles",true);
    preserveMissingAngles = flag("editor/clone/preserveMissingAngles");
    relinkClones = flag("editor/clone/relink");
    worldSize = qBound(64, prefs.value("editor/grid/worldSize", 262144).toInt(), 1048576);
    viewScrollbars = flag("editor/grid/scrollbars");
    fixedRotation = flag("editor/grid/fixedRotation");
    rotationStep = qBound(1, prefs.value("editor/grid/rotationStep",15).toInt(), 180);
    clockwiseAction->setText(uiText("顺时针旋转 90°"));
    counterClockwiseAction->setText(uiText("逆时针旋转 90°"));
    autoConfirmSelection = flag("editor/grid/autoConfirm", true);
    flySpeed = qBound(0, prefs.value("editor/navigation/speed",1000).toInt(),5000);
    flyAcceleration = qBound(0, prefs.value("editor/navigation/acceleration",500).toInt(),2000);
    tabletPen = flag("editor/navigation/tablet");
    crosshair = flag("editor/grid/crosshair");
    drawVertices = flag("editor/grid/vertices");
    preciseModels = flag("editor/models/precise");
    dragScaleModels = flag("editor/models/dragScale");
    const bool pitch = flag("editor/models/invertPitch");
    if (models.invertPitch != pitch) {
        models.invertPitch = pitch;
        if (auto* draft = studio.activeDraft()) refreshModels(*draft);
    }
    maskedTextures = flag("editor/render/alpha",true);
    cordonViews = flag("editor/cordon/views",true);
    if (cordonEnabled) rebuildVisibility();
    gridModels = flag("editor/grid/models");
    entityNameZoom = qBound(0,prefs.value("editor/grid/entityNameZoom",10).toInt(),200);
    animateModels = flag("editor/render/animateModels");
    modelDistance = qBound(0,prefs.value("editor/render/modelDistance",500).toInt(),5000);
    drawCamera = flag("editor/grid/camera", true);
    groupColors = flag("editor/grid/groupColors");
    // Older builds could persist centre-only picking. Start the new marquee behaviour in crossing mode.
    centerOnly = flag("editor/grid/marqueeCenterOnly");
    followCamera = flag("editor/grid/followCamera");
    arrowNudge = flag("editor/grid/nudge");
    resizeAfterCreate = flag("editor/grid/resizeAfterCreate");
    snapSelection = flag("editor/selection/snap", true);
    escapeClears = flag("editor/selection/escape");
    mouseNavigation = flag("editor/navigation/mouse", true);
    if (!views.isEmpty() && views.first()->walking) {
        views.first()->syncWalkMouse();
        views.first()->showWalkHint();
    }
    textureAnimation = flag("editor/render/animateTextures");
    powerSaving = flag("editor/render/powerSaving");
    nativePixels = flag("editor/render/nativePixels",true);
    supersample = flag("editor/render/antialias");
    dragSelection = flag("editor/render/dragSelection", true);
    moveAxes = flag("editor/render/moveAxes", true);
    scaleHandle = flag("editor/render/scaleHandle", false);
    maxFps = flag("editor/render/limitFps") ? qBound(5, prefs.value("editor/render/fps",60).toInt(), 240) : 0;
    if (powerSaving) maxFps = maxFps ? qMin(maxFps, 30) : 30;
    historyLevels = qBound(0, prefs.value("editor/history/levels",64).toInt(), 256);
    if (auto* draft = studio.activeDraft()) draft->setUndoLimit(historyLevels);
    if (auto* rail = findChild<QToolBar*>("mapToolsBar")) {
        const int side = flag("editor/tools/large", true) ? 26 : 16;
        rail->setIconSize(QSize(side, side));
    }
    materials->setCacheOptions(qBound(1,prefs.value("editor/textures/budgetMiB",64).toInt(),128),
                               flag("editor/textures/onDemand",true), textureAnimation);
    for (auto* widget : workspace->allViews()) {
        auto* pane = static_cast<MapViewport*>(widget);
        for (auto* c : {&pane->camera, &pane->beforeWalk}) {
            c->filter = flag("editor/render/filter");
            c->largeCache = flag("editor/render/largeCache",true);
            c->batchTextures = flag("editor/render/batchTextures",true);
            c->spatialCulling = flag("editor/render/spatialCulling",true);
            c->masked = flag("editor/render/alpha", true);
            c->farClip = qBound(0,prefs.value("editor/render/farClip",0).toInt(),50000);
        }
        pane->configureRendering();
    }
    refreshBarFlags();
    grid->setCurrentText(prefs.value("editor/grid/size", grid->currentText()).toString());
    pointClass->setCurrentText(prefs.value("editor/defaultPointClass", pointClass->currentText()).toString());
    brushClass->setCurrentText(prefs.value("editor/defaultBrushClass", brushClass->currentText()).toString());
    dashedGrid = prefs.value("editor/grid/dashed", false).toBool();
    hideSmallGrid = prefs.value("editor/grid/hideSmall", true).toBool();
    highlightEvery = prefs.value("editor/grid/highlight").toBool()
                         ? qBound(2, prefs.value("editor/grid/interval", 8).toInt(), 64) : 0;
    drawDimensions = prefs.value("editor/grid/dimensions", true).toBool();
    mouseTurn = 0.035f * qBound(1, prefs.value("editor/navigation/sensitivity", 10).toInt(), 40);
    invertMouseY = prefs.value("editor/navigation/invertY", false).toBool();
    if (prefs.contains("editor/camera/fov")) {
        const int degrees = qBound(30, prefs.value("editor/camera/fov").toInt(), 120);
        const float ratio = 0.5f / std::tan(degrees * 3.14159265f / 360.f);
        for (auto* widget : workspace->allViews()) {
            auto* pane = static_cast<MapViewport*>(widget);
            pane->camera.focalRatio = pane->beforeWalk.focalRatio = ratio;
        }
    }
    updateViews();
}
void MapEditor::previewDoorMotion(int id, const DoorFields* fields) {
    if (!doorPreviews || !doorPreviews->preview(id,fields)) return;
    for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->requestFrame();
}

void MapEditor::repaintSurfaceViews() {
    for (auto* view : workspace->allViews())
        if (static_cast<MapViewport*>(view)->projection() == Perspective) static_cast<MapViewport*>(view)->requestFrame();
}
void MapEditor::setViewRenderer(ViewRenderer renderer) {
    if (viewRenderer == renderer) return;
    viewRenderer = renderer;
    for (auto* view : workspace->allViews())
        static_cast<MapViewport*>(view)->resetRenderer();
    setRayAvailable(bool(views.first()->viewportRayDevice()));
}
void MapEditor::setRayAvailable(bool available) {
    workspace->setRayAvailable(available);
    for (auto* view : workspace->allViews())
        static_cast<MapViewport*>(view)->updateRayOption(available);
}
void MapEditor::setStaticBrushCacheEnabled(bool enabled) {
    if (staticBrushCacheEnabled == enabled) return;
    staticBrushCacheEnabled = enabled;
    repaintSurfaceViews();
}

void MapEditor::renewPrimitiveSeed() {
    quint32 next;
    do { next = QRandomGenerator::global()->generate(); } while (!next || next == primitiveSeed);
    primitiveSeed = next;
}

void MapEditor::updateViews(bool movingBoundsOnly) {
    if (rerollShape) {
        const auto shape = BrushPrimitive(primitive->currentData().toInt());
        rerollShape->setVisible(tool->currentIndex() == Box && (shape == BrushPrimitive::Mountain ||
                                shape == BrushPrimitive::Cliff || shape == BrushPrimitive::Rock));
        rerollShape->setEnabled(pendingPrimitiveAxis.has_value() && (boundsPreview.has_value() || strokeFinished));
    }
    if (surfacePanel) syncSurfaceProperties();
    if (surfacePropertiesButton) surfacePropertiesButton->setEnabled(!textureFaces.isEmpty());
    visibleCurveEdges.clear();
    if (carveReview) carveReview->drawPreview();
    if (interiorTexture) interiorTexture->drawPreview();
    for (const auto& curve : curves)
        if (!problemSolo && curveVisible(curve)) visibleCurveEdges.append(curve.geometry.edges);
    const auto* moving = static_cast<SelectionWatcher*>(pendingSelection.data());
    const auto stretch = moving ? moving->worldScale() : QVector3D(1,1,1);
    const auto offset = moving ? moving->heldScaleOffset + selectionDelta : selectionDelta;
    previewEdges.clear();
    rockPreview.reset();
    if (pendingPrimitiveAxis && boundsPreview) {
        const auto geometry = primitiveGeometry(BrushPrimitive(primitive->currentData().toInt()), coords(boundsPreview->low),
                                               coords(boundsPreview->high), *pendingPrimitiveAxis, sides->value(),
                                               !fractionalPrimitives, primitiveSeed);
        if (geometry) {
            if (primitive->currentData().toInt() == int(BrushPrimitive::Rock)) {
                // The editor renders this transient brush through the same depth and material pass as the map.
                SceneBrush rock{-2,0};
                rock.low = boundsPreview->low;
                rock.high = boundsPreview->high;
                for (const auto& polygon : geometry.value().first()) {
                    BrushSurface surface;
                    for (const auto& p : polygon) surface.vertices.append(QVector3D(p[0],p[1],p[2]));
                    const auto& points = surface.vertices;
                    surface.inward = QVector3D::normal(points[0],points[1],points[2]);
                    surface.distance = QVector3D::dotProduct(surface.inward,points[0]);
                    auto axes = classicTextureBasis(surface.inward);
                    if (faceAxes)
                        for (auto& axis : axes)
                            axis = (axis - QVector3D::dotProduct(axis,surface.inward)*surface.inward).normalized();
                    surface.u = axes[0] / defaultTextureScale;
                    surface.v = axes[1] / defaultTextureScale;
                    surface.texture = material->text().trimmed();
                    rock.faces.append(std::move(surface));
                }
                rockPreview = scene;
                rockPreview->brushes.append(std::move(rock));
            }
            std::set<std::pair<PrimitivePoint,PrimitivePoint>> edges;
            for (const auto& solid : geometry.value()) for (const auto& face : solid)
                for (int i = 0; i < face.size(); ++i)
                    edges.insert(std::minmax(face[i], face[(i+1)%face.size()]));
            for (const auto& [a,b] : edges)
                previewEdges.append({QVector3D(a[0],a[1],a[2]), QVector3D(b[0],b[1],b[2])});
        }
    } else if (segmentPreview) {
        for (const auto& piece : segmentPreview->pieces())
            for (const auto& face : piece.faces)
                for (int i = 0; i < face.vertices.size(); ++i)
                    previewEdges.append({face.vertices[i],face.vertices[(i+1)%face.vertices.size()]});
    } else if ((pasteSolids && pasteOffset && pasteSolids->previewKeys().size() >= boundsPreviewThreshold) ||
               (!pasteSolids && selectionBounds && solids.size()>=boundsPreviewThreshold &&
                (handlePreview || (!boundsPreview && (!offset.isNull() || stretch!=QVector3D(1,1,1)))))) {
        // Only the transient outline is simplified. Commit uses every source brush.
        const auto low = pasteSolids ? pasteSolids->center() + *pasteOffset - pasteSolids->halfSize()
                                     : selectionBounds->low*stretch + offset;
        const auto high = pasteSolids ? pasteSolids->center() + *pasteOffset + pasteSolids->halfSize()
                                      : selectionBounds->high*stretch + offset;
        // Apply the same transform to the eight original corners for scale,
        // rotation and shear. Keep the actual edit and its pivot untouched.
        const auto linear = handlePreview ? handlePreview->linear() : BrushLinearTransform{};
        auto corner = [&](QVector3D point) {
            if (!handlePreview || pasteSolids) return point;
            const auto pivot = *handlePreview->pivot;
            const auto q = linear.vector(coords(point-pivot));
            return pivot + handlePreview->offset + QVector3D(q[0],q[1],q[2]);
        };
        for (int mask = 0; mask < 8; ++mask) {
            const QVector3D a(mask & 1 ? high.x() : low.x(), mask & 2 ? high.y() : low.y(),
                              mask & 4 ? high.z() : low.z());
            for (int axis = 0; axis < 3; ++axis) {
                if (mask & (1 << axis)) continue;
                auto b = a;
                b[axis] = high[axis];
                previewEdges.append({corner(a),corner(b)});
            }
        }
    } else if (!solids.isEmpty() && (boundsPreview || handlePreview || !offset.isNull() || stretch!=QVector3D(1,1,1))) {
        const auto linear = handlePreview ? handlePreview->linear() : BrushLinearTransform{};
        const auto* subset = moving && moving->preview && !moving->subset.isEmpty() ? &moving->subset : nullptr;
        const auto count = subset ? subset->size() : scene.brushes.size();
        for (qsizetype index=0;index<count;++index) {
            const auto& solid = scene.brushes.at(subset ? subset->at(index) : index);
            if (!solids.contains({solid.entity, solid.index}) || (solid.displayGroups & hiddenGroups))
                continue;
            auto transformed = [&](QVector3D p) {
                if (handlePreview) {
                    const auto pivot = *handlePreview->pivot;
                    const auto q = linear.vector(coords(p-pivot));
                    return pivot + handlePreview->offset + QVector3D(q[0],q[1],q[2]);
                }
                if (!boundsPreview) return p*stretch + offset;
                return boundsPreview->low + (p-solid.low) * (boundsPreview->high-boundsPreview->low) /
                                            (solid.high-solid.low);
            };
            for (const auto& face : solid.faces)
                for (int i = 0; i < face.vertices.size(); ++i)
                    previewEdges.append({transformed(face.vertices[i]),
                                         transformed(face.vertices[(i+1)%face.vertices.size()])});
        }
    }
    for (auto* v : workspace->allViews()) {
        auto* pane = static_cast<MapViewport*>(v);
        if (movingBoundsOnly) pane->reuseGridBackdrop();
        else pane->invalidateCameraBackdrop();
        pane->refreshHoverCursor();
        pane->requestFrame(movingBoundsOnly);
    }
}
void MapEditor::revealDocument() { workspace->revealDocument(); }
void MapEditor::saveSessionLayout() {
    workspace->saveSession();
}
void MapEditor::installLayoutMenu(QMenu* menu, QSettings& settings, QMainWindow* main) {
    setupQuestions(main);
    const int startupTool = userPreferences::index("editor/tools/active", tool->count(), Select);
    // Keep the old index of the pattern option on disk. The former extension slot now falls back to Block.
    const int patternIndex = primitive->findData(patternShape);
    const int saved = userPreferences::index("editor/primitive/shape", primitive->count()+1, 0);
    int restored = saved == patternIndex || saved > patternIndex+1 ? 0 : std::min(saved, patternIndex);
    if (!(primitive->model()->flags(primitive->model()->index(restored,0)) & Qt::ItemIsEnabled)) restored = 0;
    primitive->setCurrentIndex(restored);
    connect(primitive, &QComboBox::currentIndexChanged, primitive, [this,patternIndex](int index) {
        if (primitive->currentData().toInt() == QuickShapePanel::itemValue) return;
        if (index >= 0) userPreferences::store().setValue("editor/primitive/shape", index == patternIndex ? index+1 : index);
    });
    userPreferences::rememberNumber(*sides, "editor/primitive/sides");
    userPreferences::rememberNumber(*thickness, "editor/primitive/thickness");
    userPreferences::remember(*clipSide, "editor/tools/clipSide");
    tool->setCurrentIndex(startupTool);
    connect(tool, &QComboBox::currentIndexChanged, &settings, [&settings](int value) {
        settings.setValue("editor/tools/active", value);
    });
    for (auto flag : {NoDrawGroup, HintGroup, ClipGroup, TriggerGroup}) {
        auto* action = findChild<QAction*>("displayGroup" + QString::number(flag));
        const auto key = "editor/displayGroups/" + QString::number(flag);
        action->setChecked(settings.value(key, true).toBool());
        connect(action, &QAction::toggled, &settings, [&settings, key](bool on) { settings.setValue(key, on); });
    }
    connect(pointClass, &QComboBox::textActivated, &settings, [&settings](const QString& name) {
        settings.setValue("editor/defaultPointClass", name);
    });
    connect(brushClass, &QComboBox::currentTextChanged, &settings, [&settings](const QString& name) {
        settings.setValue("editor/defaultBrushClass", name);
    });
    const auto lastMaterial = settings.value("editor/tools/material").toString();
    if (validBrushTexture(lastMaterial)) material->setText(lastMaterial);
    connect(material, &QLineEdit::textChanged, &settings, [&settings](const QString& name) {
        if (validBrushTexture(name)) settings.setValue("editor/tools/material", name);
    });
    for (auto [buttonName, key] : {std::pair{"showGridLines", "editor/grid/visible"},
                                   {"showEntityNames", "editor/grid/entityNames"}}) {
        auto* button = findChild<QToolButton*>(buttonName);
        button->setChecked(settings.value(key, true).toBool());
        connect(button, &QToolButton::toggled, &settings, [&settings, key](bool visible) {
            settings.setValue(key, visible);
        });
    }
    cursorStatus = new QLabel;
    selectionStatus = new QLabel(selection->text().section('\n', 0, 0));
    gridStatus = new QLabel(uiText("网格 ") + grid->currentText());
    cursorStatus->setObjectName("viewCoordinates");
    for (auto* field : {selectionStatus, cursorStatus, gridStatus}) {
        field->setTextFormat(Qt::PlainText);
        main->statusBar()->addPermanentWidget(field);
    }
    connect(grid, &QComboBox::currentTextChanged, gridStatus, [this](const QString& step) {
        gridStatus->setText(uiText("网格 ") + step);
    });
    connect(grid, &QComboBox::currentTextChanged, &settings, [&settings](const QString& step) {
        settings.setValue("editor/grid/size", step);
    });
    barSettings=&settings;
    workspace->installMenu(menu, settings, main);
    workspace->setEditorActive(true);
}
namespace {
std::optional<QPair<QVector3D,QVector3D>> facePointBounds(const MapBrush& brush) {
    std::optional<QPair<QVector3D,QVector3D>> bounds;
    for (const auto& face : brush.faces) for (const auto& p : face.points) {
        QVector3D v(p[0], p[1], p[2]);
        if (!std::isfinite(v.lengthSquared()))
            continue;
        if (!bounds) bounds = qMakePair(v, v);
        for (int axis = 0; axis < 3; ++axis) {
            bounds->first[axis] = std::min(bounds->first[axis], v[axis]);
            bounds->second[axis] = std::max(bounds->second[axis], v[axis]);
        }
    }
    return bounds;
}
QString sourceNumber(int row, int index) { return QString("Entity %1, Brush %2").arg(row).arg(index); }
class ProblemDock final : public QDockWidget {
public:
    using QDockWidget::QDockWidget;
    std::function<void()> closed;
protected:
    void closeEvent(QCloseEvent* event) override {
        QDockWidget::closeEvent(event);
        if (event->isAccepted()) closed();
    }
};
}
void MapEditor::ensureProblemPanel() {
    if (problemPanel) return;
    auto* dock = new ProblemDock(uiText("编译问题定位"), workspace);
    problemPanel = dock;
    dock->setObjectName("problemLocator");
    auto* contents = new QWidget(dock);
    auto* form = new QVBoxLayout(contents);
    problemDetails = new QLabel(contents);
    problemDetails->setObjectName("problemBrushDetails");
    problemDetails->setWordWrap(true);
    problemDetails->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addWidget(problemDetails);
    problemCandidates = new QComboBox(contents);
    problemCandidates->setObjectName("problemCandidates");
    form->addWidget(problemCandidates);
    connect(problemCandidates, &QComboBox::activated, this, [this](int n) {
        const auto key = problemCandidates->itemData(n).toPoint();
        const auto at = problemCandidates->itemData(n, Qt::UserRole + 1);
        selectProblemBrush(key.x(), key.y(), at.isValid() ? std::optional(at.value<QVector3D>()) : std::nullopt);
    });
    problemSourceButton = new QPushButton(uiText("查看或修改固体源文本…"), contents);
    problemSourceButton->setObjectName("editLocatedBrush");
    form->addWidget(problemSourceButton);
    connect(problemSourceButton, &QPushButton::clicked, this, &MapEditor::editProblemSource);
    auto* remove = new QPushButton(uiText("删除定位的固体"), contents);
    remove->setObjectName("deleteLocatedBrush");
    form->addWidget(remove);
    connect(remove, &QPushButton::clicked, this, [this] {
        if (problemTarget && studio.activeDraft())
            changed(studio.activeDraft()->repairBrushSource(problemTarget->first, problemTarget->second, {}));
    });
    problemSoloButton = new QPushButton(uiText("恢复原显示"), contents);
    form->addWidget(problemSoloButton);
    form->addStretch();
    dock->closed = [this] {
        const bool restore = problemSolo;
        clearProblem();
        if (restore) rebuildVisibility();
        else updateViews();
    };
    connect(problemSoloButton, &QPushButton::clicked, dock, &QDockWidget::close);
    dock->setWidget(contents);
    workspace->addDockWidget(Qt::RightDockWidgetArea, dock);
    // Share the inspector's space so the four views still fit on small screens.
    if (!propertiesDock->isFloating() && !propertiesDock->isHidden())
        workspace->tabifyDockWidget(propertiesDock, dock);
}
void MapEditor::clearProblem() {
    problemSolo = false;
    problemTarget.reset();
    problemSides.clear();
    problemMarker.reset();
    if (problemPanel) {
        problemCandidates->clear();
        problemPanel->hide();
    }
}
void MapEditor::selectProblemBrush(int row, int index, std::optional<QVector3D> at,
                                  const QList<int>& sides) {
    const auto* d = studio.activeDraft();
    if (!d || row < 0 || row >= d->document().entities().size()) return;
    const auto& brushes = d->document().entities()[row].brushes;
    if (index < 0 || index >= brushes.size()) return;
    ensureProblemPanel();
    const auto& raw = brushes[index];
    problemMarker.reset();
    problemTarget = qMakePair(d->entityIdAt(row), index);
    problemSolo = true;
    tool->setCurrentIndex(Select);
    rebuildVisibility();
    setSelection({*problemTarget});
    const bool drawn = !scene.brushes.isEmpty();
    const auto bounds = drawn ? std::optional(qMakePair(scene.brushes.first().low, scene.brushes.first().high))
                              : facePointBounds(raw);
    QString info = sourceNumber(row, index);
    const auto bytes = d->document().originalBytes();
    const auto brushLine = 1 + sourceLineBreaks(QByteArrayView(bytes).first(raw.span.begin));
    info += uiText(" · MAP 第 %1 行").arg(brushLine);
    problemSides.clear();
    if (std::all_of(sides.begin(), sides.end(), [&](int side) { return side >= 0 && side < raw.faces.size(); })) {
        problemSides = sides;
        for (int side : sides) {
            const auto preceding = d->document().view({raw.span.begin, raw.faces[side].span.begin});
            const auto label = sides.size() == 1 ? uiText("出错面 %1 · MAP 第 %2 行") : uiText("冲突面 %1 · MAP 第 %2 行");
            info += '\n' + label.arg(side).arg(brushLine + sourceLineBreaks(preceding));
        }
    }
    if (at) info += '\n' + uiText("报错坐标 · %1").arg(position(*at));
    if (!drawn) {
        info += uiText("\n无法绘制此固体。");
        if (!at && bounds) info += uiText("十字位置由可读的面坐标估算。");
        if (!at && !bounds) info += uiText("没有可用坐标，请查看源文本。");
    }
    if (at || bounds) centerProblem(at ? *at : (bounds->first + bounds->second) * .5f,
                                    bounds ? (bounds->second - bounds->first).length() * 1.3f : 128.f);
    problemDetails->setText(info);
    problemSourceButton->setEnabled(true);
    problemPanel->findChild<QPushButton*>("deleteLocatedBrush")->setEnabled(true);
    problemCandidates->setVisible(problemCandidates->count() > 0);
    problemPanel->show();
    problemPanel->raise();
}
void MapEditor::openLocatedSource(int owner, int index) {
    if (problemTarget == qMakePair(owner, index) && solids == BrushKeys{{owner,index}} && !walkingPosition())
        editProblemSource();
}
void MapEditor::editProblemSource() {
    auto* d = studio.activeDraft();
    if (!d || !problemTarget) return;
    const auto [id, index] = *problemTarget;
    const auto revisionAtOpen = d->revision();
    const int row = d->rowOfEntity(id);
    const auto& brush = d->document().entities()[row].brushes[index];
    const auto span = brush.span;
    QDialog dialog(this);
    dialog.setWindowTitle(sourceNumber(row, index));
    dialog.resize(730, 420);
    QVBoxLayout layout(&dialog);
    QPlainTextEdit source(d->display(span));
    source.setObjectName("problemBrushSource");
    source.setLineWrapMode(QPlainTextEdit::NoWrap);
    if (!problemSides.isEmpty()) {
        QList<QTextEdit::ExtraSelection> marks;
        QColor shade = source.palette().color(QPalette::Highlight);
        shade.setAlpha(100);
        for (int side : problemSides) {
            if (side >= brush.faces.size()) continue;
            const auto before = d->document().view({span.begin, brush.faces[side].span.begin});
            auto block = source.document()->findBlockByNumber(int(sourceLineBreaks(before)));
            if (!block.isValid()) continue;
            QTextEdit::ExtraSelection mark;
            mark.cursor = QTextCursor(block);
            mark.cursor.select(QTextCursor::LineUnderCursor);
            mark.format.setBackground(shade);
            marks.append(mark);
        }
        source.setExtraSelections(marks);
        if (!marks.isEmpty()) source.setTextCursor(QTextCursor(marks.first().cursor.block()));
    }
    layout.addWidget(&source);
    QLabel guide;
    guide.hide();
    layout.addWidget(&guide);
    QLabel feedback;
    layout.addWidget(&feedback);
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons.button(QDialogButtonBox::Save)->setText(uiText("保存"));
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout.addWidget(&buttons);
    if (questions)
        questions->guideBrushSource(id, index, source, *buttons.button(QDialogButtonBox::Save), guide);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (studio.activeDraft() != d || d->revision() != revisionAtOpen) { dialog.reject(); return; }
        if (!source.document()->isModified()) { dialog.accept(); return; }
        const auto text = source.toPlainText().trimmed();
        auto bytes = text.toUtf8();
        if (!d->document().originalBytes().isValidUtf8()) {
            bytes = text.toLatin1();
            if (QString::fromLatin1(bytes) != text) { feedback.setText(uiText("源文件编码无法保存这些字符。")); return; }
        }
        if (d->document().view(span).contains("\r\n")) bytes.replace("\n", "\r\n");
        if (bytes.isEmpty()) { feedback.setText(uiText("请输入完整固体，或使用删除按钮。")); return; }
        auto result = d->repairBrushSource(id, index, bytes);
        if (!result) { feedback.setText(result.error().message); return; }
        changed(result);
        dialog.accept();
        selectProblemBrush(row, index);
    });
    dialog.exec();
}
bool MapEditor::locateProblem(const ProblemLocation& location) {
    auto* d = studio.activeDraft();
    if (!d || !location || walkingPosition()) return false;
    if (location.sourceNumbers) {
        const auto [row, index] = *location.sourceNumbers;
        if (row >= 0 && row < d->document().entities().size() && index >= 0 &&
            index < d->document().entities()[row].brushes.size()) {
            ensureProblemPanel();
            problemCandidates->clear();
            selectProblemBrush(row, index, location.point, location.sides);
            return true;
        }
    }
    if (!location.point) return false;
    const bool restore = problemSolo;
    clearProblem();
    if (restore) rebuildVisibility();
    ensureProblemPanel();
    tool->setCurrentIndex(Select);
    setSelection({});
    const auto at = *location.point;
    centerProblem(at, 128.f);
    struct Candidate { float distance; int row, index; bool drawn; };
    QList<Candidate> nearby;
    const auto& doc = d->document();
    for (int row = 0; row < doc.entities().size(); ++row) {
        const auto& brushes = doc.entities()[row].brushes;
        for (int index = 0; index < brushes.size(); ++index) {
            const auto known = renderedBrushBounds.constFind({d->entityIdAt(row), index});
            const bool drawn = known != renderedBrushBounds.cend();
            auto bounds = drawn ? std::optional(known.value()) : facePointBounds(brushes[index]);
            if (!bounds) continue;
            QVector3D delta;
            for (int i = 0; i < 3; ++i)
                delta[i] = at[i] - std::clamp(at[i], bounds->first[i], bounds->second[i]);
            nearby.append({delta.length(), row, index, drawn});
        }
    }
    const int count = std::min<int>(nearby.size(), 12);
    std::partial_sort(nearby.begin(), nearby.begin()+count, nearby.end(), [](const auto& a, const auto& b) {
        return std::tie(a.distance,a.row,a.index) < std::tie(b.distance,b.row,b.index);
    });
    for (int i = 0; i < count; ++i) {
        const auto& c = nearby[i];
        problemCandidates->addItem(sourceNumber(c.row,c.index) + uiText(" · 距包围盒 %1").arg(c.distance,0,'f',1) +
                                   (c.drawn ? QString() : uiText("（估算）")), QPoint(c.row,c.index));
        problemCandidates->setItemData(i, at, Qt::UserRole + 1);
    }
    problemCandidates->setPlaceholderText(uiText("选择附近固体以单独显示"));
    problemCandidates->setCurrentIndex(-1);
    problemCandidates->setVisible(count > 0);
    auto details = uiText("报错坐标 · %1").arg(position(at));
    if (location.sourceNumbers) details += uiText("\n当前 MAP 找不到日志中的固体编号。");
    problemDetails->setText(details);
    problemSourceButton->setEnabled(false);
    problemPanel->findChild<QPushButton*>("deleteLocatedBrush")->setEnabled(false);
    problemPanel->show();
    problemPanel->raise();
    return true;
}
void MapEditor::listUnrenderableBrushes() {
    auto* d = studio.activeDraft();
    if (!d || walkingPosition()) return;
    const bool restore = problemSolo;
    clearProblem();
    if (restore) rebuildVisibility();
    ensureProblemPanel();
    const auto& doc = d->document();
    for (int row = 0; row < doc.entities().size(); ++row) {
        const auto& brushes = doc.entities()[row].brushes;
        for (int index = 0; index < brushes.size(); ++index) {
            if (!renderedBrushBounds.contains({d->entityIdAt(row),index}))
                problemCandidates->addItem(sourceNumber(row,index), QPoint(row,index));
        }
    }
    problemDetails->setText(uiText("当前 MAP 有 %1 个无法绘制的固体。").arg(problemCandidates->count()));
    problemCandidates->setPlaceholderText(uiText("选择无法绘制的固体"));
    problemCandidates->setCurrentIndex(-1);
    problemCandidates->setVisible(problemCandidates->count() > 0);
    problemSourceButton->setEnabled(false);
    problemPanel->findChild<QPushButton*>("deleteLocatedBrush")->setEnabled(false);
    problemPanel->show();
    problemPanel->raise();
}
void CarveReview::focusPiece(QVector3D low, QVector3D high) {
    // A sliver can be less than a pixel wide at map scale. Magnify the
    // clearest cross-section, keeping the other two panes for context.
    MapViewport* detail = nullptr;
    const auto span = high-low;
    float best = 0;
    for (auto* pane : editor.workspace->allViews()) {
        auto* view = static_cast<MapViewport*>(pane);
        const auto projection = view->projection();
        if (!view->isVisible() || projection==Perspective) continue;
        const auto scale = .65f * std::min(view->width()/std::max(2.f,span[projection==Side ? 1 : 0]),
                                           view->height()/std::max(2.f,span[projection==Top ? 1 : 2]));
        if (scale>best) { detail = view; best = scale; }
    }
    if (detail) detail->scale = std::clamp(best,.01f,32.f);
    editor.centerProblem((low+high)*.5f,span.length()*1.35f);
}
void MapEditor::centerProblem(QVector3D point, float distance) {
    problemMarker = center = point;
    for (auto* pane : workspace->allViews()) {
        auto* view = static_cast<MapViewport*>(pane);
        view->gridCenter = point;
        if (view->projection() == Perspective) {
            view->lookDistance = std::max(96.f, distance);
            view->camera.eye = point - view->camera.forward() * view->lookDistance;
        }
    }
    updateViews();
}
void MapEditor::goToBrush() {
    if (!studio.activeDraft() || views.first()->walking) return;
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("按编号或坐标定位"));
    QFormLayout form(&dialog);
    form.addRow(new QLabel(uiText("输入当前 MAP 中的编号，实体和固体均从 0 开始。")));
    QLineEdit input;
    input.setObjectName("problemLocationInput");
    input.setPlaceholderText(uiText("粘贴 X Y Z、(X, Y, Z) 或一行编译报错"));
    form.addRow(uiText("坐标或报错"), &input);
    QPushButton omitted(uiText("列出无法绘制的固体"));
    form.addRow(&omitted);
    connect(&omitted, &QPushButton::clicked, &dialog, [&] {
        dialog.accept();
        listUnrenderableBrushes();
    });
    QSpinBox row, index;
    row.setRange(0, std::numeric_limits<int>::max());
    index.setRange(0, std::numeric_limits<int>::max());
    row.setObjectName("sourceEntityNumber");
    index.setObjectName("sourceBrushNumber");
    form.addRow(uiText("实体编号"), &row);
    form.addRow(uiText("实体内的固体编号"), &index);
    QCheckBox solo(uiText("仅显示这个固体"));
    form.addRow(&solo);
    QLabel feedback;
    form.addRow(&feedback);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const auto* d = studio.activeDraft();
        if (!input.text().trimmed().isEmpty()) {
            if (locateProblem(parseProblemLocation(input.text()))) dialog.accept();
            else feedback.setText(uiText("无法定位。请检查坐标格式或 MAP 编号。"));
            return;
        }
        if (!d || row.value() >= d->document().entities().size() ||
            index.value() >= d->document().entities()[row.value()].brushes.size()) {
            feedback.setText(uiText("当前 MAP 中没有这个编号的固体。"));
            return;
        }
        if (solo.isChecked() || problemSolo) {
            locateProblem({qMakePair(row.value(), index.value()), {}});
            dialog.accept();
            return;
        }
        const int id = d->entityIdAt(row.value());
        for (const auto& solid : scene.brushes) {
            if (solid.entity != id || solid.index != index.value()) continue;
            if (solid.displayGroups & hiddenGroups) {
                feedback.setText(uiText("此固体已被隐藏。可在 F8 筛选面板中显示。"));
                return;
            }
            tool->setCurrentIndex(Select);
            setSelection({{id, solid.index}});
            centerSelection(false);
            dialog.accept();
            return;
        }
        // Hidden geometry still follows the ordinary visibility commands. Missing
        // meshes, however, must remain reachable by their MAP source number.
        if (renderedBrushBounds.contains({id, index.value()})) {
            feedback.setText(uiText("此固体已被隐藏。勾选「仅显示这个固体」即可查看。"));
            return;
        }
        selectProblemBrush(row.value(), index.value());
        dialog.accept();
    });
    dialog.exec();
}
MapViewport* MapEditor::trackedCamera() const {
    auto* last = static_cast<MapViewport*>(lastCameraView.data());
    if (last && last->projection() == Perspective && last->isVisible()) return last;
    auto* fallback = last && last->projection() == Perspective ? last : nullptr;
    for (auto* widget : workspace->allViews()) {
        auto* pane = static_cast<MapViewport*>(widget);
        if (pane->projection() != Perspective) continue;
        if (pane->isVisible()) return pane;
        if (!fallback) fallback = pane;
    }
    return fallback;
}
#ifdef GAMS_VIEWPORT_LAB
void MapEditor::openViewportLab() {
    auto* draft=studio.activeDraft();
    auto* pane=trackedCamera();
    if (!draft || !pane || walkingPosition()) {
        QMessageBox::information(this,"3D 对照测试","请打开 MAP 并切换到含透视视口的编辑布局。");
        return;
    }
    auto initial=pane->camera;
    initial.transparentToolTextures=transparentToolTextures;
    initial.models=&models;
    const auto sample=qApp->property("viewportDemoDirectory").toString();
    if (!sample.isEmpty()) { initial.eye={-96,-40,48}; initial.pitch=0; initial.yaw=0; }
    lab::ViewportLab dialog(*draft,studio.catalog(),scene,materials->renderImages(),initial,this);
    if (!sample.isEmpty()) {
        qApp->setProperty("viewportDemoDirectory",QVariant());
        for (const QString& file : {"room.bsp","room.prt","example.pts"}) {
            const auto loaded=dialog.loadFile(QDir(sample).filePath(file));
            if (!loaded) { QMessageBox::warning(this,"示例读取失败",loaded.error().message); break; }
        }
        dialog.findChild<QComboBox*>("labMode")->setCurrentIndex(0);
    }
    dialog.exec();
    const auto view=dialog.camera();
    pane->camera.eye=view.eye;
    pane->camera.yaw=view.yaw; pane->camera.pitch=view.pitch; pane->camera.focalRatio=view.focalRatio;
    pane->cameraMoved();
    if (dialog.editFace) {
        tool->setCurrentIndex(FacePaint);
        openSurfaceProperties(*dialog.editFace);
    }
}
#endif
void MapEditor::showModelLoad() {
    if (!studio.activeDraft()) return;
    const auto* pane = trackedCamera();
    const auto load = models.loadReport(pane ? &pane->camera : nullptr, pane ? pane->size() : QSize());
    QDialog dialog(this);
    dialog.setWindowTitle(uiText("模型绘制负载"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* summary = new QLabel(uiText("全图已解析 %1 个模型三角形　%2　未解析 %3 个实例")
        .arg(load.triangles)
        .arg(pane ? uiText("相机视野内估算 %1 个三角形").arg(load.viewTriangles) : uiText("当前无透视视图"))
        .arg(load.unresolved));
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* table = new QTableWidget(int(load.rows.size()), 6);
    table->setHorizontalHeaderLabels({uiText("模型"), uiText("全图实例"), uiText("全图三角形"), uiText("视野实例"), uiText("视野三角形"), uiText("未解析实例")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    auto* header = table->horizontalHeader();
    for (int i = 1; i < table->columnCount(); ++i) {
        auto* item = table->horizontalHeaderItem(i);
        auto title = item->text();
        if (header->fontMetrics().horizontalAdvance(title) <= 112) continue;
        const int space = title.indexOf(' ');
        if (space > 0) item->setText(title.replace(space, 1, '\n'));
    }
    header->setMinimumSectionSize(qMax(80, header->sectionSizeHint(0)));
    header->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    for (int i = 0; i < load.rows.size(); ++i) {
        const auto& row = load.rows[i];
        const QStringList cells{row.path, QString::number(row.instances), QString::number(row.triangles),
            pane ? QString::number(row.inView) : QString("—"), pane ? QString::number(row.viewTriangles) : QString("—"),
            QString::number(row.unresolved)};
        for (int j = 0; j < cells.size(); ++j)
            table->setItem(i, j, new QTableWidgetItem(cells[j]));
        table->item(i, 0)->setToolTip(row.path);
    }
    layout->addWidget(table);
    auto* note = new QLabel(uiText("按草稿中点实体引用的 MDL 和当前 body 统计。全图达到 %1 个三角形时提示复查。"
        "视野估算按相机方向筛选，包含墙后模型，未计算 BSP 可见集或运行时实体。"
        "可优先检查表首模型的重复摆放与网格细节。游戏内在相同机位切换 r_drawentities 1 / 0，对比 FPS 和 epoly。")
        .arg(ModelLoadReport::reviewTriangles));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(820, 430);
    dialog.exec();
}
void MapEditor::rememberPickedAsset(int id, const QString& reference, const QString& path) {
    models.pickedFiles.insert({id, reference}, path);
    if (auto* draft = studio.activeDraft(); draft && draft->revision() == revision) {
        refreshModels(*draft);
        updateViews();
    }
}
QWidget* MapEditor::beginTextureLightPreview() {
    QWidget* target = nullptr;
    for (auto* widget : workspace->allViews()) {
        auto* view = static_cast<MapViewport*>(widget);
        if (view->isVisible() && view->projection() == Perspective) {
            if (!target || view == workspace->activeView()) target = view;
            view->beginTextureLightPreview();
        }
    }
    if (!target) {
        target = workspace->activeView();
        if (target) static_cast<MapViewport*>(target)->beginTextureLightPreview();
    }
    return target;
}
void MapEditor::previewTextureLights(const QHash<QString, QVector3D>& emission, int bounces) {
    liveTextureLights = emission;
    texturePreviewBounces = bounces;
    for (auto* widget : workspace->allViews()) {
        auto* view = static_cast<MapViewport*>(widget);
        if (view->isVisible() && view->projection() == Perspective) view->requestFrame();
    }
}
void MapEditor::endTextureLightPreview() {
    liveTextureLights.reset();
    texturePreviewBounces = 1;
    for (auto* widget : workspace->allViews())
        static_cast<MapViewport*>(widget)->endTextureLightPreview();
}
void MapEditor::setModelRoots(const QStringList& roots, const QStringList& installedRoots) {
    if (models.roots == roots && models.installedRoots == installedRoots) return;
    models.roots = roots;
    models.installedRoots = installedRoots;
    fgdPreload.setFuture(models.preloadLocalFgdAssets(studio.catalog()));
    if (const auto* draft = studio.activeDraft(); draft && draft->documentId() == document) {
        refreshModels(*draft);
        loadSky();
        updateViews();
    }
}
void MapEditor::loadSky() {
    const auto* draft=studio.activeDraft();
    if (!draft || !dynamicSky) return;
    const auto name = assets::mapSkyName(draft->document());
    auto roots=models.roots;
    roots.prepend(QFileInfo(draft->sourcePath()).absolutePath());
    sky.load(roots, name, name.isEmpty() ? QString{} : skyDirectories(draft->sourcePath()).value(name.toLower()));
}
void MapEditor::configureViewTimers() {
    loadSky();
    if (barSettings)
        materials->setCacheOptions(qBound(1, barSettings->value("editor/textures/budgetMiB", 64).toInt(), 128),
                                   barSettings->value("editor/textures/onDemand", true).toBool(),
                                   textureAnimation);
    for (auto* widget : workspace->allViews())
        static_cast<MapViewport*>(widget)->configureRendering();
}
Result<MapDocument> MapEditor::visibleCompileMap() const {
    const auto* draft = studio.activeDraft();
    if (!draft)
        return Error{"build.visible", uiText("请先打开 MAP。"), {}};
    const auto& doc = draft->document();
    // Opaque objects that cannot be drawn are preserved unless their owner is explicitly hidden.
    BrushKeys omitted = hiddenBrushes;
    QSet<int> omitPoints = hiddenEntities;
    for (auto it = layers.memberships.begin(); it != layers.memberships.end(); ++it) {
        const auto [owner, index] = it.key();
        if (!layers.hidden(owner, index)) continue;
        if (index < 0) omitPoints.insert(owner);
        else omitted.insert(it.key());
    }
    if ((cordonEnabled && cordonViews) || hiddenGroups) {
        const auto outside = [&](QVector3D low, QVector3D high) {
            if (cordonEnabled && cordonViews)
                for (int axis = 0; axis < 3; ++axis)
                    if (high[axis] < cordonLow[axis] || low[axis] > cordonHigh[axis]) return true;
            return false;
        };
        const auto all = BrushScene::build(*draft);
        for (const auto& brush : all.brushes)
            if ((brush.displayGroups & hiddenGroups) || outside(brush.low, brush.high))
                omitted.insert({brush.entity, brush.index});
        for (const auto& point : all.points)
            if (outside(point.position, point.position)) omitPoints.insert(point.entity);
    }
    MapReplacements changes;
    for (int row = 0; row < doc.entities().size(); ++row) {
        const auto& entity = doc.entities()[row];
        const int id = draft->entityIdAt(row);
        const bool world = draft->firstValue(id, "classname") == "worldspawn";
        QList<MapSpan> brushes;
        for (int i = 0; i < entity.brushes.size(); ++i)
            if (omitPoints.contains(id) || omitted.contains({id, i}) || outsideNumberedGroup(id, i))
                brushes.append(entity.brushes[i].span);
        if (!world && (omitPoints.contains(id) || (entity.brushes.isEmpty() && outsideNumberedGroup(id, -1)) ||
                       (!brushes.isEmpty() && brushes.size() == entity.brushes.size()))) {
            changes.insert(entity.span.begin, {entity.span, {}});
        } else {
            for (auto span : brushes)
                changes.insert(span.begin, {span, {}});
        }
    }
    if (changes.isEmpty())
        return doc;
    auto bytes = rewriteMapSpans(doc.originalBytes(), 0, changes);
    if (!bytes)
        return bytes.error();
    return MapDocument::parse(bytes.value());
}

void MapEditor::refreshModels(const MapDraft& draft) {
    const bool animated = models.animatedSprites;
    models.refresh(draft, modelPoints, studio.catalog());
    for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->clearGridImages(true);
    if (animated != models.animatedSprites)
        for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->configureRendering();
    else if (animateModels || models.animatedSprites)
        for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->configureAnimation();
    const auto load = models.loadReport();
    const bool high = load.triangles >= ModelLoadReport::reviewTriangles;
    modelWarning->setVisible(high || load.unresolved > 0);
    modelWarning->setText(high ? uiText("⚠ 模型面数较高") : uiText("模型统计不完整"));
    modelWarning->setToolTip(uiText("全图已解析 %1 个模型三角形，%2 个实例未解析。点击查看各模型和相机视野估算。")
                                .arg(load.triangles).arg(load.unresolved));
}
void MapEditor::rebuildScene(const MapDraft& draft) {
    pointRenderBrushes.clear();
    if (preparedBrushScene) {
        scene = std::move(*preparedBrushScene);
        preparedBrushScene = nullptr;
    } else if (!studio.takeOpeningScene(scene,meshCache)) {
        scene = BrushScene::build(draft,nullptr,&meshCache);
    }
    scene.refreshTeleportDirections(draft, studio.catalog());
    if (selectionRefresh) renderedBrushBounds.swap(selectionRefresh->boxes);
    else {
        renderedBrushBounds.clear();
        renderedBrushBounds.reserve(scene.brushes.size());
        for (const auto& b : std::as_const(scene.brushes))
            renderedBrushBounds.insert({b.entity,b.index}, {b.low,b.high});
    }
    if (problemSolo && problemTarget) {
        scene.brushes.removeIf([&](const SceneBrush& b) {
            return b.entity != problemTarget->first || b.index != problemTarget->second;
        });
        scene.points.clear();
        for (auto& b : scene.brushes) b.displayGroups = 0;
        modelPoints.clear();
        refreshModels(draft);
        hiddenMemberGroups.clear();
        return;
    }
    // A pure translation cannot change model paths, sprite clocks or angles.
    // Use the coordinates read back from the validated MAP, never the preview.
    const bool reuseModels = selectionRefresh && selectionRefresh->viewportTranslation &&
        modelPoints.size()==scene.points.size() &&
        std::equal(modelPoints.cbegin(),modelPoints.cend(),scene.points.cbegin(),
            [](const auto& a,const auto& b) { return a.entity==b.entity && a.classname==b.classname; });
    if (reuseModels) {
        for (qsizetype i=0;i<modelPoints.size();++i) {
            const auto& point = scene.points.at(i);
            if (point.position!=modelPoints.at(i).position) models.placeModel(point.entity,point.position);
        }
        for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->clearGridImages(true);
    }
    modelPoints = scene.points;
    if (!reuseModels) refreshModels(draft);
    hiddenMemberGroups.clear();
    if (selectionRefresh && selectionRefresh->world) return;
    auto excluded = [&](QVector3D low, QVector3D high) {
        if (!cordonViews || !cordonEnabled)
            return false;
        for (int i = 0; i < 3; ++i)
            if (high[i] < cordonLow[i] || low[i] > cordonHigh[i])
                return true;
        return false;
    };
    scene.brushes.removeIf([&](const SceneBrush& b) {
        const bool omit = outsideNumberedGroup(b.entity, b.index) || layers.hidden(b.entity, b.index) || hiddenEntities.contains(b.entity) || hiddenBrushes.contains({b.entity, b.index}) ||
                          excluded(b.low, b.high);
        if (omit && !b.group.isNull())
            hiddenMemberGroups.insert(b.group);
        return omit;
    });
    scene.points.removeIf([&](const ScenePoint& p) {
        return outsideNumberedGroup(p.entity, -1) || layers.hidden(p.entity, -1) || hiddenEntities.contains(p.entity) || excluded(p.position, p.position);
    });
}
QString MapEditor::visibilityGroupText(int id) const {
    int mask = 0;
    for (const auto& solid : scene.brushes)
        if (solid.entity == id) mask |= solid.displayGroups;
    auto groups = displayGroupNames(mask);
    for (auto it = layers.memberships.begin(); it != layers.memberships.end(); ++it)
        if (it.key().first == id) groups.append(it.value());
    groups.removeDuplicates();
    return groups.isEmpty() ? uiText("未加入可见组。") : uiText("可见组 · ") + groups.join("、");
}
void MapEditor::setEntityHidden(int id, bool hidden) {
    if (!studio.activeDraft() || walkingPosition() || hidden == hiddenEntities.contains(id)) return;
    if (hidden) hiddenEntities.insert(id); else hiddenEntities.remove(id);
    rebuildVisibility();
}
void MapEditor::locateEntity(int id, bool centerViews) {
    if (walkingPosition()) return;
    setEntityHidden(id, false);
    BrushKeys members;
    // A read-only lookup must not detach the shared viewport geometry.
    for (const auto& solid : std::as_const(scene.brushes))
        if (solid.entity == id) members.insert({id, solid.index});
    if (!members.isEmpty()) setSelection(members);
    else choose(id, -1);
    if (centerViews) { centerSelection(false); centerSelection(true); }
}
void MapEditor::centerSelection(bool perspective) {
    if (views.first()->walking) return;
    QVector3D low, high;
    bool found = false;
    auto include = [&](QVector3D p) {
        if (!found) { low = high = p; found = true; }
        for (int axis = 0; axis < 3; ++axis) {
            low[axis] = std::min(low[axis], p[axis]);
            high[axis] = std::max(high[axis], p[axis]);
        }
    };
    for (const auto& solid : std::as_const(scene.brushes))
        if (solids.contains({solid.entity, solid.index})) { include(solid.low); include(solid.high); }
    for (const auto& point : std::as_const(scene.points))
        if (point.entity == entity || regionPoints.contains(point.entity)) include(point.position);
    if (!found) return;
    const auto middle = (low + high) * 0.5f;
    if (perspective) {
        for (auto* pane : workspace->allViews()) {
            auto* view = static_cast<MapViewport*>(pane);
            if (view->projection() == Perspective) {
                view->lookDistance = std::max(96.f, (high - low).length() * 1.3f);
                view->camera.eye = middle - view->camera.forward() * view->lookDistance;
            }
        }
    } else {
        center = middle;
        for (auto* pane : workspace->allViews()) static_cast<MapViewport*>(pane)->gridCenter = middle;
    }
    updateViews();
}
void MapEditor::focusPlane(int plane) {
    auto* active = static_cast<MapViewport*>(workspace->activeView());
    if (active && active->projection() == plane) { active->setFocus(); return; }
    for (auto* pane : workspace->allViews())
        if (pane->isVisible() && static_cast<MapViewport*>(pane)->projection() == plane) {
            pane->setFocus();
            return;
        }
}
BrushKeys MapEditor::expandGroups(BrushKeys keys) const {
    if (ignoreGroups) return keys;
    if (keys.size()==1) {
        const auto key = *keys.cbegin();
        if (const auto* b = selectionBrush(scene,key.first,key.second); b && b->group.isNull())
            return b->displayGroups & hiddenGroups ? BrushKeys{} : keys;
    }
    QSet<QUuid> groups, hidden = hiddenMemberGroups;
    for (const auto& b : scene.brushes) {
        if (b.displayGroups & hiddenGroups) {
            keys.remove({b.entity, b.index});
            hidden.insert(b.group);
        } else if (!b.group.isNull() && keys.contains({b.entity, b.index}))
            groups.insert(b.group);
    }
    for (const auto& b : scene.brushes) {
        if (b.group.isNull() || !groups.contains(b.group))
            continue;
        if (hidden.contains(b.group))
            keys.remove({b.entity, b.index});
        else
            keys.insert({b.entity, b.index});
    }
    return keys;
}
void MapEditor::selectHit(int id, int index, bool toggle, bool keepMembers) {
    if (!toggle && editingSegments() && id == selectedPrimitive->owner &&
        index >= selectedPrimitive->first && index < selectedPrimitive->first + selectedPrimitive->count) return;
    auto connectionToHit = [&]() -> std::optional<DoorConnection> {
        const DoorConnection candidate{selectedEntity(), id};
        const auto* draft = studio.activeDraft();
        if (draft && candidate.validFor(*draft))
            return candidate;
        if (!toggle && doorLink && selectedEntity() == id && doorLink->door == id)
            return doorLink;
        return {};
    };
    if (index < 0) {
        const auto link = connectionToHit();
        if (!toggle || link)
            setSelection({}, id, link);
        else if (doorLink)
            setSelection(solids);
        else if (id >= 0) {
            auto members = regionMembers();
            if (!members.remove({id, -1})) members.insert({id, -1});
            selectRegion(std::move(members), true);
        }
        return;
    }
    auto members = expandGroups({{id, index}});
    if (members.isEmpty()) {
        if (!toggle)
            choose(-1, -1);
        hint->setText(uiText("组合中有隐藏的固体，请先打开对应的显示过滤。"));
        return;
    }
    std::optional<DoorConnection> link;
    if (std::all_of(members.cbegin(), members.cend(), [id](const auto& key) { return key.first == id; }))
        link = connectionToHit();
    if (toggle) {
        auto next = link ? solids : regionMembers();
        if (next.contains({id, index}))
            next.subtract(members);
        else
            next.unite(members);
        if (link) setSelection(std::move(next), -1, link, true);
        else selectRegion(std::move(next), true);
    } else if (!keepMembers || !solids.contains({id, index})) {
        setSelection(std::move(members), -1, link);
    }
}
void MapEditor::finishSelectionEdit(const Result<bool>& result, QSet<int> points) {
    const auto selected = solids;
    const auto mode = handleMode;
    changed(result);
    if (result) {
        setSelection(selected, -1, {}, false, std::move(points));
        setHandleMode(mode);
        updateViews();
    }
}
void MapEditor::groupSelection(bool ungroup) {
    if (auto* d = studio.activeDraft())
        finishSelectionEdit(BrushSelection::setGroup(*d, scene, solids, ungroup ? QUuid{} : QUuid::createUuid()));
}
static QHash<QString,int> materialUsage(const MapDraft* draft) {
    if (draft && qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
        qInfo("material scan revision=%llu",draft->revision());
    QHash<QString, int> counts;
    if (draft) {
        // Most faces repeat a handful of names. Keep byte views local to
        // this revision, then decode and fold case once per distinct spelling.
        struct Usage { MapSpan span; int count{}; };
        using Table=QHash<QByteArrayView,Usage>;
        const auto& source = draft->document();
        auto scan = [&](Table& usage,const MapBrush* begin,const MapBrush* end) {
            QByteArrayView previous;
            Usage* entry = nullptr;
            for (auto solid=begin;solid!=end;++solid)
                for (const auto& face : solid->faces) {
                    const auto token = source.view(face.texture);
                    if (!entry || previous!=token) {
                        previous = token;
                        entry = &usage[token];
                        entry->span = face.texture;
                    }
                    ++entry->count;
                }
        };
        auto merge = [&](const Table& usage) {
            for (const auto& entry : usage)
                counts[draft->display(entry.span).toUpper()] += entry.count;
        };
        Table serial;
        for (const auto& owner : source.entities()) {
            const auto& brushes=owner.brushes;
            if (brushes.isEmpty()) continue;
            const auto* first=brushes.constData();
            if (brushes.size()<65536) {
                scan(serial,first,first+brushes.size());
                continue;
            }
            // Only workers read the immutable byte spans. Decode on the caller.
            std::array<Table,8> parts;
            QtConcurrent::blockingMap(parts,[&](Table& part) {
                const auto n=&part-parts.data();
                scan(part,first+n*brushes.size()/8,first+(n+1)*brushes.size()/8);
            });
            for (const auto& part : parts) merge(part);
        }
        merge(serial);
    }
    return counts;
}
void MapEditor::SelectionRefresh::render(const BrushScene& geometry, const MapDraft& draft, bool first,
                                          bool reuseGrids, QPromise<PreparedSelection>& task) {
    // All references stay valid until the projections have joined. A camera
    // retry only regenerates images, never the document or its statistics.
    // Keep the event loop and the Vulkan upload workers responsive while
    // several dense elevations compete for CPU time.
    struct ProjectionPool final : QThreadPool {
        ProjectionPool() {
            setMaxThreadCount(std::clamp(QThread::idealThreadCount()-3,1,10));
            setThreadPriority(QThread::LowPriority);
        }
    };
    static ProjectionPool projectionPool;
    QThreadPool& pool = projectionPool;
    std::array<std::vector<SelectionGrid>,4> parts;
    QFutureSynchronizer<void> jobs;
    // Only split a single opaque colour. Overlapping portions at slice
    // boundaries then have exactly the same coverage and colour as one run.
    std::array<std::vector<SelectionGrid>,4> wires;
    std::array<std::atomic<qsizetype>,4> pendingWires{};
    const auto total = geometry.brushes.size();
    const auto lanes = std::min<qsizetype>({3,pool.maxThreadCount()/3,total/32768});
    const bool uniform = !reuseGrids && lanes>1 && geometry.entityLabels.isEmpty() &&
        std::none_of(geometry.brushes.cbegin(),geometry.brushes.cend(),
                     [](const SceneBrush& solid) { return solid.displayGroups!=0; });
    for (size_t i=0;i<grids.size();++i) if (!reuseGrids && grids[i]) {
        auto& layerGrid = *grids[i];
        layerGrid.keys = keys;
        const auto pixels = layerGrid.size*layerGrid.ratio + QSize(2*layerGrid.border,2*layerGrid.border);
        const auto n = uniform && qint64(pixels.width())*pixels.height()<=1024*1024 ? lanes : 1;
        wires[i].resize(size_t(n-1),layerGrid);
        pendingWires[i] = n;
        for (qsizetype j=0;j<n;++j) {
            auto* target = j ? &wires[i][size_t(j-1)] : &layerGrid;
            jobs.addFuture(QtConcurrent::run(&pool,[target,&geometry,total,j,n,i,&layerGrid,&wires,&pendingWires] {
                MapViewport::buildGrid(*target,geometry,total*j/n,total*(j+1)/n);
                // The last slice joins this view while other views are still
                // rendering. Never wait on a nested task in the same pool.
                if (n>1 && pendingWires[i].fetch_sub(1,std::memory_order_acq_rel)==1) {
                    layerGrid.mergeWires(wires[i]);
                    wires[i].clear();
                }
            }));
        }
    }
    // Submit independent marks alongside projection generation. The edit
    // coordinator waits outside the global pool, even on a one-thread pool.
    for (size_t i=0;i<grids.size();++i) if (!reuseGrids && grids[i]) {
        auto& projection = *grids[i];
        parts[i] = projection.split(geometry.brushes.size());
        if (parts[i].empty()) {
            jobs.addFuture(QtConcurrent::run(&pool,[&projection,&geometry] { projection.drawSlice(geometry,0,1); }));
        } else {
            const auto n = parts[i].size();
            for (size_t j=0;j<n;++j)
                jobs.addFuture(QtConcurrent::run(&pool,[&geometry,layer=&parts[i][j],j,n] {
                    layer->drawSlice(geometry,j,n);
                }));
        }
    }
    if (first) jobs.addFuture(QtConcurrent::run(&pool,[this,&geometry,&draft] {
        indexWorld(geometry,draft);
    }));
    if (first) jobs.addFuture(QtConcurrent::run(&pool,[this,&geometry,&draft] {
        measure(geometry);
        if (draft.revisionReason()!="move_selection") counts = materialUsage(&draft);
    }));
    // Resolve overlapping faces while the same snapshot is projected in 2D.
    // The worker owns only CPU data. Vulkan stays on the viewport thread.
    if (first && !planeTextures.isEmpty() && !task.isCanceled()) {
        EditorCamera settings;
        settings.masked = masked;
        settings.transparentToolTextures = transparentTools;
        planes = std::make_unique<CoplanarFaces>();
        planes->visible(geometry,settings,planeTextures,0,&pool);
    }
    if (frame && !task.isCanceled()) {
        QElapsedTimer clock;
        clock.start();
        frame->draw(geometry,keys);
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("selection perspective_ms=%lld",clock.elapsed());
    }
    jobs.waitForFinished();
    for (size_t i=0;i<parts.size();++i)
        if (!parts[i].empty()) grids[i]->merge(parts[i]);
}
// An edit keeps the keys from the gesture even when a later marquee
// changes the selection before the next batch starts.
static auto translationEdit(BrushKeys targets, QVector3D delta,
                            int h, int v, bool lock, BrushKeys after, QSet<int> points = {}) {
    return [targets=std::move(targets),delta,h,v,lock,after=std::move(after),points=std::move(points)]
           (MapDraft& target,const BrushScene& geometry,BrushScene& output) -> Result<PastedSelection> {
        auto result = BrushSelection::transform(target,geometry,targets,delta,h,v,0,lock,&output,points);
        if (!result) return result.error();
        PastedSelection moved;
        moved.brushes = after;
        moved.points = points;
        return moved;
    };
}
void MapEditor::saveSelectionSnapshot(std::function<void(std::shared_ptr<MapDraft>)> save) {
    auto* job = static_cast<SelectionWatcher*>(pendingSelection.data());
    if (!job) {
        auto* live = studio.activeDraft();
        save(live ? live->forkForBrushEdit() : nullptr);
        return;
    }
    if (job->isCanceled() || job->save || job->saving || !job->rejectedMove.isEmpty()) {
        save({});
        return;
    }
    // During view rendering the last document is immutable. A save does
    // not depend on any of the outstanding wire images or GPU uploads.
    if (job->renderPass && job->moves.isEmpty() && !job->undoSteps && !job->finalEdit) {
        job->saving = true;
        save(job->steps.constLast()->forkForBrushEdit());
    } else job->save = std::move(save);
}
void MapEditor::startSelectionEdit(QVector3D delta, SelectionAction action, SelectionEdit edit,
                                   const ComponentTransform* stretch, SelectionGesture gesture) {
    auto* draft = studio.activeDraft();
    if (!draft || pendingSelection) return;
    const bool copy = action==SelectionAction::Copy;
    auto prepared = draft->forkForBrushEdit();
    const auto expected = prepared->revision();
    const auto mode = handleMode;
    auto cache = std::make_shared<BrushMeshCache>(meshCache);
    auto refresh = std::make_shared<SelectionRefresh>();
    refresh->cache = cache;
    refresh->layers = layers;
    refresh->world = scene.brushes.size()>=32768 && draft->document().entities().size()==1 &&
        draft->firstValue(draft->entityIdAt(0),"classname")=="worldspawn" &&
        hiddenBrushes.isEmpty() && hiddenEntities.isEmpty() && isolatedGroup.isEmpty() &&
        !problemSolo && !cordonEnabled && layers.memberships.isEmpty();
    auto* watcher = new SelectionWatcher(this);
    watcher->preview = refresh->world;
    watcher->initial = delta;
    watcher->original = solids;
    const bool scaling = stretch && stretch->pivot && stretch->scale.x()>0 && stretch->scale.y()>0 && stretch->scale.z()>0;
    const bool canDrag = refresh->world && (action==SelectionAction::Move || scaling) && selectionBounds && !scene.omitted &&
        scene.brushes.size()==draft->document().entities().first().brushes.size() &&
        !viewportHiddenGroups() && tool->currentIndex()==Select && !placing();
    watcher->moveWorld = canDrag && solids.size()==scene.brushes.size();
    if (canDrag && !watcher->moveWorld && solids.size()>=denseOutlineThreshold) {
        watcher->subset.reserve(solids.size());
        for (const auto& key : std::as_const(solids)) {
            if (key.second<0 || key.second>=scene.brushes.size() ||
                scene.brushes.at(key.second).index!=key.second || scene.brushes.at(key.second).entity!=key.first) {
                watcher->subset.clear();
                break;
            }
            watcher->subset.append(key.second);
        }
    }
    if (scaling) {
        watcher->initialScale = stretch->scale;
        const auto offset = watcher->transformedOffset({},*stretch);
        if (watcher->canContinue()) watcher->initial = offset;
        else watcher->heldScaleOffset = offset;
    }
    if (watcher->moveWorld) {
        watcher->originalLow = selectionBounds->low;
        watcher->originalHigh = selectionBounds->high;
    }
    if (action==SelectionAction::Move && grabView && grabView->grabMove && !watcher->preview)
        watcher->dropped = std::exchange(grabView->grabMove,std::nullopt);
    const bool queuedGrab=gesture==SelectionGesture::QueuedGrab;
    const bool axisDrop=gesture==SelectionGesture::Axis;
    watcher->viewportDrop = !watcher->preview && (axisDrop || queuedGrab || watcher->dropped);
    if (watcher->viewportDrop) {
        watcher->dropPoints = regionPoints;
        if (draft->document().originalBytes().size()<=32*1024*1024)
            watcher->followup=std::make_shared<std::atomic_bool>(false);
    }
    if (watcher->preview)
        for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->beginSelectionPreview(*refresh,*watcher);
    else if ((watcher->viewportDrop || (solids.size()>=boundsPreviewThreshold && !showEntityNames)) && !viewportHiddenGroups() &&
             hiddenBrushes.isEmpty() && hiddenEntities.isEmpty() && isolatedGroup.isEmpty() &&
             !problemSolo && !cordonEnabled && layers.memberships.isEmpty() && tool->currentIndex()==Select) {
        for (auto* view : workspace->allViews()) {
            auto* pane = static_cast<MapViewport*>(view);
            if (pane->projection()!=Perspective) pane->captureSelectionView(*refresh);
            else if (watcher->viewportDrop && pane->isVisible() && pane->walkGpu &&
                     scene.brushes.size()>=4096 && solids.size()>=128 &&
                     (pane->renderStyle()==RenderStyle::Shaded || pane->renderStyle()==RenderStyle::Textured)) {
                refresh->planeTextures = materials->renderImages();
                refresh->masked = maskedTextures;
                refresh->transparentTools = transparentToolTextures;
            }
        }
        if (action==SelectionAction::Move && gridModels)
            MapViewport::prepareModelWires(*refresh,scene,models,regionPoints,delta);
    }
    watcher->setObjectName("pendingSelectionEdit");
    pendingSelection = watcher;
    qApp->installEventFilter(this);
    if (!pasteSolids && !watcher->dropped && !queuedGrab) selectionDelta = watcher->initial;
    hint->setText((watcher->moveWorld && scaling) || !watcher->subset.isEmpty() ? uiText("正在更新，可继续移动或拉伸。Esc 取消。") :
                  action==SelectionAction::Transform ? uiText("正在更新固体，完成后可继续编辑或保存。Esc 取消。") :
                  watcher->moveWorld ? uiText("正在更新，可框选、切换工具、复制或继续移动。Esc 取消。") :
                  copy ? uiText("正在复制固体…  Esc 取消") : uiText("正在移动固体…  Esc 取消"));
    // G already drew the destination. Keep it visible instead of drawing
    // a second wire preview against the old scene while the worker runs.
    if (!watcher->dropped && !queuedGrab) updateViews(true);
    auto translated = std::make_shared<std::promise<std::shared_ptr<MapDraft>>>();
    if (watcher->moveWorld) watcher->translated = translated->get_future().share();
    auto& candidate=views.first()->confirmingLink;
    QFuture<PreparedSelection> precomputed;
    const bool reuse=candidate && action==SelectionAction::Move && refresh->world && !watcher->moveWorld &&
        candidate->document==draft->documentId() && candidate->revision==expected &&
        candidate->source->brushes.isSharedWith(scene.brushes) && candidate->source->keys==solids &&
        candidate->lock==textureMoveLock && candidate->delta==delta && regionPoints.isEmpty();
    if (reuse) {
        precomputed=candidate->future;
        prepared=candidate->draft;
        refresh=candidate->refresh;
        cache=refresh->cache;
        candidate.reset();
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("alignment prepared finished=%d",int(precomputed.isFinished()));
    }
    const auto& clicked=views.first()->clickSource;
    const bool direct=clicked && !reuse && action==SelectionAction::Move && canDrag && refresh->frame &&
        !watcher->moveWorld && solids.size()>=32768 && regionPoints.isEmpty() &&
        !clicked->hidden && clicked->keys==solids && clicked->brushes.isSharedWith(scene.brushes);
    if (direct || reuse) {
        for (auto* view : workspace->allViews()) {
            auto* pane=static_cast<MapViewport*>(view);
            if (direct) pane->captureSelectionView(*refresh);
            if (!pane->isVisible() || (reuse && precomputed.isFinished())) continue;
            pane->clearDestination();
            pane->rebuilding=watcher;
            pane->linkDestination=pointLink::Layer{clicked,pane->linkProjection(),pointLink::Kind::Move,delta};
        }
    }
    watcher->steps.append(prepared);
    watcher->preparedLink=reuse;
    watcher->advance = [this,watcher,expected,cache,mode,copy,refresh] {
        // A save must not see this draft until its worker has actually joined.
        if (std::exchange(watcher->preparedLink,false) && !refresh->delayed) watcher->renderPass=1;
        if (watcher->batchingGrabs && !watcher->isCanceled()) {
            watcher->steps.append(std::move(refresh->grabSteps));
            watcher->rejectedMove=std::exchange(refresh->rejectedMove,{});
        }
        const auto prepared = watcher->steps.constLast();
        auto* active = studio.activeDraft();
        // Limit simultaneous MAP snapshots, not the number of G commands.
        // Input arriving during validation remains in the GUI queue for the next batch.
        if (pendingSelection==watcher && !watcher->isCanceled() && watcher->viewportDrop &&
            !watcher->batchingGrabs && (refresh->deferredProjection || !watcher->confirmedGrabs.isEmpty()) && active &&
            active->documentId()==prepared->documentId() && active->revision()==expected &&
            prepared->revision()==expected+1 && prepared->revisionReason()=="move_selection" &&
            solids==watcher->original && solids==refresh->keys && regionPoints==watcher->dropPoints &&
            prepared->document().originalBytes().size()<=32*1024*1024) {
            watcher->batchingGrabs=true;
            QList<GrabCommand> commands;
            while (!watcher->confirmedGrabs.isEmpty() && commands.size()<(sizeof(void*)==8 ? 3 : 1))
                commands.append(watcher->confirmedGrabs.takeFirst());
            auto batch=watcher->future().takeResult();
            if (!refresh->deferredProjection && !refresh->projectedBrushes.isEmpty()) {
                refresh->grids={};
                for (auto* view : workspace->allViews()) {
                    auto* pane=static_cast<MapViewport*>(view);
                    if (pane->projection()!=Perspective) pane->captureSelectionView(*refresh);
                }
            }
            refresh->modelJobs={};
            watcher->setFuture(QtConcurrent::run(selectionEditPool(),
                [snapshot=prepared,cache,refresh,commands=std::move(commands),batch=std::move(batch),
                 points=regionPoints,h=activePlaneH,v=activePlaneV,lock=textureMoveLock](QPromise<PreparedSelection>& task) mutable {
                    // No intermediate preview, grid projection or GPU upload. Each
                    // successful translation still gets its own validated undo step.
                    refresh->boxes.clear();
                    refresh->bounds.reset();
                    refresh->groups.clear();
                    refresh->projectedBrushes.clear();
                    refresh->planes.reset();
                    for (const auto& command : std::as_const(commands)) {
                        if (task.isCanceled()) return;
                        const auto delta=command.offset(batch.second,refresh->keys,points);
                        if (!delta) {
                            refresh->rejectedMove=uiText("选区已变化。");
                            break;
                        }
                        if (delta->isNull()) continue;
                        auto next=snapshot->forkForBrushEdit();
                        auto moved=BrushSelection::transform(*next,batch.second,refresh->keys,*delta,h,v,0,lock,nullptr,points);
                        if (!moved) {
                            refresh->rejectedMove=moved.error().message;
                            break;
                        }
                        if (!moved.value()) continue;
                        batch.second=BrushScene::build(*next,nullptr,cache.get());
                        refresh->grabSteps.append(next);
                        snapshot=std::move(next);
                    }
                    if (task.isCanceled()) return;
                    refresh->prepareMixed(batch.second,*snapshot,points,task);
                    task.addResult(std::move(batch));
                }));
            return;
        }
        if (pendingSelection==watcher && !watcher->isCanceled() && refresh->world && active &&
            active->documentId()==prepared->documentId() && active->revision()==expected) {
            // Never replace the scene under a held pointer. Keep accepting
            // live motion without holding a worker thread or running a nested loop.
            bool drawing = false;
            if (watcher->moveWorld && tool->currentIndex()==Box)
                for (auto* view : workspace->allViews()) drawing |= static_cast<MapViewport*>(view)->drawingBlock();
            // On x64 keep a fourth release on the same selection in this
            // batch, avoiding a complete set of views between steps 3 and 4.
            const bool room = watcher->steps.size()<3 ||
                (sizeof(void*)==8 && watcher->steps.size()==3 && watcher->canStretch());
            const bool prepareNext = !watcher->moves.isEmpty() && room &&
                prepared->document().originalBytes().size()<=128*1024*1024;
            // A new held gesture postpones publication, but a previously
            // released gesture can already be validated on its own snapshot.
            if (drawing || (watcher->dragPane && (!prepareNext || watcher->undoSteps ||
                                                 !refresh->rejectedMove.isEmpty()))) {
                QTimer::singleShot(12,watcher,watcher->advance);
                return;
            }
            if (watcher->undoFinal && watcher->applying) {
                watcher->undoFinal = watcher->applying = false;
                watcher->steps.removeLast();
                watcher->renderPass = 0;
                refresh->rejectedMove.clear();
                watcher->setFuture(QtConcurrent::run(selectionEditPool(),
                    [snapshot=watcher->steps.constLast(),cache,refresh,keys=solids,
                     retired=watcher->future().takeResult()](QPromise<PreparedSelection>& task) {
                        if (task.isCanceled()) return;
                        refresh->boxes.clear();
                        refresh->bounds.reset();
                        refresh->groups.clear();
                        refresh->keys = keys;
                        refresh->layers = EditorLayers::read(*snapshot,&refresh->layers);
                        auto geometry = BrushScene::build(*snapshot,nullptr,cache.get());
                        PastedSelection moved;
                        moved.brushes = keys;
                        task.addResult(PreparedSelection{std::move(moved),std::move(geometry)});
                    }));
                return;
            }
            if (!refresh->rejectedMove.isEmpty() && watcher->applying) {
                watcher->steps.removeLast();
                watcher->applying = watcher->placed = watcher->deletingAll = false;
                watcher->rejectedMove = std::exchange(refresh->rejectedMove,{});
                watcher->nextCommand.clear();
                QTimer::singleShot(0,watcher,watcher->advance);
                return;
            }
            if (!refresh->rejectedMove.isEmpty()) {
                if (!watcher->undoSteps) {
                    watcher->rejectedMove = refresh->rejectedMove;
                    watcher->moves.clear();
                    watcher->finalEdit = {};
                    watcher->deletingAll = watcher->placed = false;
                    watcher->nextCommand.clear();
                    watcher->undoSteps = 1;
                    selectionDelta = solids.isEmpty() ? QVector3D{} : watcher->offsetFor(*solids.cbegin());
                    watcher->moveWorld = false;
                    watcher->subset.clear();
                    updateViews(true);
                }
                refresh->rejectedMove.clear();
            }
            // Ctrl+Z can arrive after the next move has already entered
            // validation. Restore the last accepted snapshot in the worker.
            if (watcher->undoSteps) {
                QList<std::shared_ptr<MapDraft>> removed;
                while (watcher->undoSteps>0) {
                    removed.append(watcher->steps.takeLast());
                    watcher->stagedOffsets.removeLast();
                    --watcher->undoSteps;
                }
                watcher->renderPass = 0;
                watcher->setFuture(QtConcurrent::run(selectionEditPool(),
                    [snapshot=watcher->steps.constLast(),cache,refresh,discard=std::move(removed),
                     retired=watcher->future().takeResult()](QPromise<PreparedSelection>& task) {
                        if (task.isCanceled()) return;
                        refresh->boxes.clear();
                        refresh->bounds.reset();
                        refresh->groups.clear();
                        auto geometry = BrushScene::build(*snapshot,nullptr,cache.get());
                        task.addResult(PreparedSelection{retired.first,std::move(geometry)});
                    }));
                return;
            }
            // Validate consecutive moves in their original order. Skip the
            // three projections and Vulkan upload for intermediate revisions.
            // Bound pending snapshots, then publish and carry on in a new batch.
            if (prepareNext) {
                auto motion = watcher->moves.takeFirst();
                auto next = prepared->forkForBrushEdit();
                watcher->steps.append(next);
                watcher->stagedOffsets.append(motion);
                auto batch = watcher->future().takeResult();
                watcher->renderPass = 0;
                watcher->setFuture(QtConcurrent::run(selectionEditPool(),
                    [next,cache,refresh,motion,h=activePlaneH,v=activePlaneV,lock=textureMoveLock,
                     batch=std::move(batch)](QPromise<PreparedSelection>& task) mutable {
                        if (task.isCanceled()) return;
                        BrushScene geometry;
                        motion.rebase(batch.second);
                        auto moved = motion.stretch
                            ? BrushSelection::transformComponents(*next,batch.second,motion.targets,*motion.stretch,&geometry)
                            : BrushSelection::transform(*next,batch.second,motion.targets,motion.offset,h,v,0,lock,&geometry);
                        if (!moved) {
                            refresh->rejectedMove = moved.error().message;
                            task.addResult(std::move(batch));
                            return;
                        }
                        if (task.isCanceled()) return;
                        if (geometry.brushes.isEmpty()) geometry = BrushScene::build(*next,nullptr,cache.get());
                        refresh->boxes.clear();
                        refresh->bounds.reset();
                        refresh->groups.clear();
                        if (geometry.omitted || geometry.brushes.size()!=batch.second.brushes.size()) {
                            refresh->rejectedMove = uiText("移动后固体数量发生变化。");
                            task.addResult(std::move(batch));
                            return;
                        }
                        task.addResult(PreparedSelection{std::move(batch.first),std::move(geometry)});
                    }));
                return;
            }
            if (watcher->finalEdit && watcher->moves.isEmpty() && watcher->rejectedMove.isEmpty()) {
                auto next = prepared->forkForBrushEdit();
                auto batch = watcher->future().takeResult();
                watcher->applying = true;
                watcher->renderPass = 0;
                watcher->steps.append(next);
                watcher->setFuture(QtConcurrent::run(selectionEditPool(),
                    [next,cache,refresh,apply=std::exchange(watcher->finalEdit,{}),
                     batch=std::move(batch)](QPromise<PreparedSelection>& task) mutable {
                        if (task.isCanceled()) return;
                        BrushScene geometry;
                        auto edited = apply(*next,batch.second,geometry);
                        if (!edited) {
                            refresh->rejectedMove = edited.error().message;
                            task.addResult(std::move(batch));
                            return;
                        }
                        if (task.isCanceled()) return;
                        if (geometry.brushes.isEmpty()) geometry = BrushScene::build(*next,nullptr,cache.get());
                        if (geometry.omitted || geometry.brushes.size()!=next->document().entities().first().brushes.size()) {
                            refresh->rejectedMove = uiText("编辑后固体数量不匹配。");
                            task.addResult(std::move(batch));
                            return;
                        }
                        refresh->boxes.clear();
                        refresh->bounds.reset();
                        refresh->groups.clear();
                        refresh->keys = edited.value().brushes;
                        refresh->layers = EditorLayers::read(*next,&refresh->layers);
                        task.addResult(PreparedSelection{std::move(edited),std::move(geometry)});
                    }));
                return;
            }
            if (watcher->save && watcher->moves.isEmpty() && watcher->rejectedMove.isEmpty()) {
                watcher->saving = true;
                std::exchange(watcher->save,{})(prepared->forkForBrushEdit());
            }
            // Capture the panes after the expensive MAP edit, so navigation
            // during validation does not cause a synchronous redraw at commit.
            SelectionRefresh current;
            for (auto* view : workspace->allViews())
                static_cast<MapViewport*>(view)->captureSelectionView(current);
            // Retry at most once if the camera changed during rendering. A
            // continuous pan must not postpone the actual edit indefinitely.
            const bool changedKeys = watcher->moveWorld && !watcher->applying && refresh->keys!=solids;
            const bool sameGrids = refresh->sameGrids(current);
            const bool sameCamera = bool(refresh->frame)==bool(current.frame) &&
                (!current.frame || current.frame->settings()==refresh->frame->settings());
            if (refresh->delayed && (watcher->steps.size()!=1 || watcher->applying || watcher->renderPass ||
                watcher->undoFinal || !watcher->moves.isEmpty() || watcher->dragPane ||
                !watcher->rejectedMove.isEmpty())) {
                refresh->drawing.cancel();
                refresh->delayed.reset();
            }
            if (!refresh->delayed && (!watcher->renderPass || changedKeys ||
                (watcher->renderPass==1 && (!sameGrids || !sameCamera)))) {
                const bool first = watcher->renderPass++ == 0 || changedKeys;
                // A turn after release changes the camera, not the three
                // completed orthographic projections of this same edit.
                const bool reuseGrids = !first && sameGrids;
                if (changedKeys) {
                    refresh->keys = solids;
                    refresh->bounds.reset();
                    refresh->groups.clear();
                }
                if (current.frame && !current.frame->software && refresh->frame)
                    current.frame->renderer = std::move(refresh->frame->renderer);
                refresh->frame = std::move(current.frame);
                if (!reuseGrids) refresh->grids = std::move(current.grids);
                auto batch = watcher->future().takeResult();
                watcher->setFuture(QtConcurrent::run(selectionEditPool(),
                    [prepared,refresh,first,reuseGrids,batch=std::move(batch)](QPromise<PreparedSelection>& task) mutable {
                        if (task.isCanceled()) return;
                        QElapsedTimer projection;
                        projection.start();
                        refresh->render(batch.second,*prepared,first,reuseGrids,task);
                        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                            qInfo("selection views_ms=%lld",projection.elapsed());
                        task.addResult(std::move(batch));
                    }));
                return;
            }
        }
        watcher->deleteLater();
        const auto cancelSave = qScopeGuard([&] { if (watcher->save) watcher->save({}); });
        if (pendingSelection!=watcher) return;
        pendingSelection = nullptr;
        qApp->removeEventFilter(this);
        auto remaining = std::exchange(queuedNudge,QVector3D{});
        auto* live = studio.activeDraft();
        if (!live || live->documentId()!=prepared->documentId() || live->revision()!=expected) {
            if (document==prepared->documentId() && revision==expected) {
                selectionDelta = {};
                updateViews();
            }
            return;
        }
        selectionDelta = {};
        auto failed = [this](const QString& message) {
            for (auto* view : workspace->allViews()) static_cast<MapViewport*>(view)->clearDestination();
            hint->setText(message);
            updateViews();
        };
        if (watcher->isCanceled()) return failed(uiText("已取消。"));
        auto [result,geometry] = watcher->future().takeResult();
        if (!result) return failed(result.error().message);
        // The grab background excludes the entire moving selection. Carry it
        // only along this uninterrupted chain. Never carry moving strokes.
        if (watcher->dropped && (watcher->regrab || !watcher->confirmedGrabs.isEmpty()) &&
            !geometry.omitted && !cordonEnabled && isolatedGroup.isEmpty() && layers.memberships.isEmpty() &&
            !viewportHiddenGroups() && hiddenBrushes.isEmpty() && hiddenEntities.isEmpty() &&
            geometry.brushes.size()==scene.brushes.size() && geometry.points.size()==scene.points.size()) {
            for (auto* view : workspace->allViews()) {
                auto* pane=static_cast<MapViewport*>(view);
                if (pane->projection()!=Perspective && !pane->cameraBackdrop.isNull())
                    watcher->grabBackdrops.append({pane,int(pane->projection()),pane->backdropCenter,
                        pane->backdropScale,pane->cameraBackdropFont,pane->cameraBackdrop});
            }
        }
        auto version = expected;
        for (const auto& step : std::as_const(watcher->steps)) {
            const auto committed = live->commitBrushEdit(version++,*step);
            if (!committed) return failed(committed.error().message);
            if (!committed.value()) return failed(uiText("没有改动。"));
        }
        QElapsedTimer publishClock;
        publishClock.start();
        auto retired = std::move(meshCache);
        auto previous = scene.brushes;
        auto previousSelection = solids;
        const bool preserveBox = watcher->moveWorld && tool->currentIndex()==Box && pendingPrimitiveAxis &&
                                 boundsPreview && !stroke && primitive->currentData().toInt()==int(BrushPrimitive::Block);
        const auto previewBox = boundsPreview;
        const auto previewAxis = pendingPrimitiveAxis;
        // clearShape drops the preview during refresh. Retain its shared MAP
        // and stamps until a worker can release the last reference.
        auto previousPaste = pasteSolids;
        const bool keepPaste = watcher->moveWorld && !watcher->placed && previousPaste && previousPaste->localWorld();
        const auto previousOffset = pasteOffset;
        meshCache = std::move(*cache);
        refresh->world = refresh->world && hiddenBrushes.isEmpty() && hiddenEntities.isEmpty() &&
            isolatedGroup.isEmpty() && !problemSolo && !cordonEnabled;
        {
            QScopedValueRollback preparedViews(selectionRefresh,refresh.get());
            QScopedValueRollback ready(preparedBrushScene,&geometry);
            refresh->viewportTranslation = watcher->viewportDrop && live->revisionReason()=="move_selection" &&
                watcher->original==result.value().brushes && watcher->dropPoints==result.value().points;
            if (refresh->viewportTranslation) studio.refreshTranslation(result.value().points,expected);
            else studio.refreshDraft();
            if (watcher->moveWorld && !watcher->applying) setSelection(previousSelection);
            else selectPasted(result.value());
        }
        if (preserveBox) {
            pendingPrimitiveAxis = previewAxis;
            boundsPreview = previewBox;
            updateBrushActions();
            updateViews();
        }
        if (!copy && tool->currentIndex()==Select) setHandleMode(mode);
        else if (copy) hint->setText(uiText("已复制固体。Ctrl+Z 撤销。"));
        if (refresh->delayed && refresh->world) {
            // Publish only the validated revision above. The renderer gets
            // immutable snapshots and never holds a reference to live state.
            auto frames=refresh->pictures;
            auto* paintJob=new QFutureWatcher<PreparedSelection>(this);
            paintJob->setObjectName("alignmentFrames");
            for (auto* view : workspace->allViews()) {
                auto* pane=static_cast<MapViewport*>(view);
                if (!pane->isVisible()) continue;
                pane->rebuilding=paintJob;
                pane->linkDestination=pointLink::Layer{refresh->delayed,pane->linkProjection(),
                                                        pointLink::Kind::Move,watcher->initial};
            }
            connect(paintJob,&QFutureWatcherBase::finished,this,
                [this,paintJob,frames,source=scene.brushes,doc=live->documentId(),version=live->revision()] {
                    paintJob->setObjectName({});
                    paintJob->deleteLater();
                    auto* active=studio.activeDraft();
                    const bool current=active && active->documentId()==doc && active->revision()==version &&
                        scene.brushes.isSharedWith(source) && !pendingSelection && solids==frames->keys &&
                        regionPoints.isEmpty() && !placing() && tool->currentIndex()==Select;
                    QScopedValueRollback ready(selectionRefresh,frames.get());
                    for (auto* view : workspace->allViews()) {
                        auto* pane=static_cast<MapViewport*>(view);
                        if (pane->rebuilding!=paintJob) continue;
                        pane->clearDestination();
                        if (current && pane->kind!=Perspective) pane->prepareGridWire();
                        const bool painted=current && pane->applyWorldFrame(*frames);
                        pane->requestFrame(painted);
                    }
                    if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                        qInfo("alignment views current=%d",int(current));
                });
            paintJob->setFuture(refresh->drawing);
        } else {
            auto planes = std::move(refresh->planes);
            for (auto* view : workspace->allViews()) {
                auto* pane = static_cast<MapViewport*>(view);
                // visible() still validates the texture and display settings at paint time.
                if (planes && refresh->viewportTranslation && pane->projection()==Perspective &&
                    pane->isVisible() && pane->walkGpu && refresh->projectedBrushes.isSharedWith(scene.brushes)) {
                    std::swap(pane->walkGpu->coplanarFaces(),*planes);
                    refresh->planes = std::move(planes);
                }
                if (!pane->applyWorldFrame(*refresh)) pane->separateSelectionFrame();
            }
        }
        // Release the old scene only after the renderer has let go of it.
        selectionEditPool()->start([mesh=std::move(retired),brushes=std::move(previous),
                                    planes=std::move(refresh->planes),
                                    selection=std::move(previousSelection),boxes=std::move(refresh->boxes),
                                    paste=keepPaste ? std::optional<BrushClipboard>{} : std::move(previousPaste)] {});
        if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            qInfo("selection publish_us=%lld world=%d passes=%d",publishClock.nsecsElapsed()/1000,
                  int(refresh->world),watcher->renderPass);
        if (!watcher->rejectedMove.isEmpty()) {
            hint->setText(uiText("已保留先前移动，后续操作未执行。%1").arg(watcher->rejectedMove));
            return;
        }
        if (!watcher->moves.isEmpty()) {
            auto motion = watcher->moves.takeFirst();
            const bool same = motion.targets==solids;
            if (same && selectionBounds) motion.rebase(selectionBounds->low,selectionBounds->high);
            if (motion.stretch)
                startSelectionEdit({},SelectionAction::Transform,componentEdit(motion.targets,*motion.stretch),&*motion.stretch);
            else
                startSelectionEdit(same ? motion.offset : QVector3D{},SelectionAction::Move,
                    translationEdit(motion.targets,motion.offset,activePlaneH,activePlaneV,textureMoveLock,solids));
            if (pendingSelection) {
                auto* next = static_cast<SelectionWatcher*>(pendingSelection.data());
                next->moveWorld &= same;
                if (!same) next->subset.clear();
                next->moves = std::move(watcher->moves);
                next->finalEdit = std::move(watcher->finalEdit);
                next->deletingAll = watcher->deletingAll;
                next->placed = watcher->placed;
                next->save = std::exchange(watcher->save,{});
                if (same && !solids.isEmpty()) selectionDelta = next->offsetFor(*solids.cbegin());
                else for (const auto& move : std::as_const(next->moves))
                    if (move.targets==solids) selectionDelta += move.offset;
                updateViews(true);
            }
        } else if (!remaining.isNull()) transformSelection(remaining,0);
        if (keepPaste && !pendingSelection) {
            pasteSolids = std::move(previousPaste);
            pasteOffset = previousOffset;
            focusPlacementGrid();
            updateViews(true);
        }
        if (refresh->viewportTranslation && !pendingSelection && solids==watcher->original &&
            regionPoints==watcher->dropPoints && document==prepared->documentId() && revision==version) {
            while (!watcher->confirmedGrabs.isEmpty()) {
                const auto delta=watcher->confirmedGrabs.takeFirst().offset(scene,solids,regionPoints);
                if (!delta) return failed(uiText("选区已变化。"));
                if (delta->isNull()) continue;
                startSelectionEdit(*delta,SelectionAction::Move,
                    translationEdit(solids,*delta,activePlaneH,activePlaneV,textureMoveLock,solids,regionPoints),
                    nullptr,SelectionGesture::QueuedGrab);
                if (auto* next=static_cast<SelectionWatcher*>(pendingSelection.data())) {
                    next->confirmedGrabs=std::move(watcher->confirmedGrabs);
                    next->regrab=std::move(watcher->regrab);
                    next->grabBackdrops=std::move(watcher->grabBackdrops);
                    next->save=std::exchange(watcher->save,{});
                    next->nextCommand=watcher->nextCommand;
                }
                return;
            }
        }
        if (watcher->save && !pendingSelection)
            std::exchange(watcher->save,{})(live->forkForBrushEdit());
        if (preserveBox && watcher->confirmBlock && !pendingSelection) {
            confirmPrimitive();
            return;
        }
        if (auto command = watcher->nextCommand) {
            if (pendingSelection)
                static_cast<SelectionWatcher*>(pendingSelection.data())->nextCommand = command;
            else if (command->isEnabled() && isVisible()) command->trigger();
        } else if (const auto& next=watcher->regrab; next && next->pane && refresh->viewportTranslation &&
                   !pendingSelection && next->pane->isVisible() && solids==watcher->original &&
                   regionPoints==watcher->dropPoints && document==prepared->documentId() && revision==version) {
            auto* pane=static_cast<MapViewport*>(next->pane.data());
            if (pane->startGrab(&next->command)) {
                for (const auto& backdrop : std::as_const(watcher->grabBackdrops)) {
                    auto* gridPane=static_cast<MapViewport*>(backdrop.pane.data());
                    if (!gridPane || gridPane->projection()!=backdrop.projection ||
                        gridPane->gridCenter!=backdrop.center || gridPane->scale!=backdrop.scale) continue;
                    gridPane->cameraBackdrop=backdrop.image;
                    gridPane->cameraBackdropFont=backdrop.font;
                    gridPane->backdropCenter=backdrop.center;
                    gridPane->backdropScale=backdrop.scale;
                }
            }
        }
    };
    connect(watcher,&QFutureWatcherBase::finished,this,watcher->advance);
    if (reuse) {
        watcher->setFuture(precomputed);
        return;
    }
    watcher->setFuture(QtConcurrent::run(selectionEditPool(),
        [prepared,cache,refresh,previous=scene,edit=std::move(edit),translated,scaling,share=watcher->moveWorld,
         dropped=watcher->viewportDrop,followup=watcher->followup,clicked=direct ? clicked : nullptr](QPromise<PreparedSelection>& task) mutable {
            // The clipboard can outlive this editor. Hand it the immutable
            // translated document before meshing, independent of GUI delivery.
            const auto complete = qScopeGuard([&] { if (share) translated->set_value({}); });
            if (task.isCanceled()) return;
            QElapsedTimer clock;
            clock.start();
            if (refresh->frame) refresh->frame->renderer = std::make_shared<SelectionRenderer>();
            BrushScene geometry;
            auto result = edit(*prepared,previous,geometry);
            if (share && result) {
                translated->set_value(prepared->forkForBrushEdit());
                share = false;
            }
            const auto edited = clock.elapsed();
            if (task.isCanceled()) return;
            if (result) {
                if (geometry.brushes.isEmpty()) geometry = BrushScene::build(*prepared,nullptr,cache.get());
                if (task.isCanceled()) return;
                refresh->keys = result.value().brushes;
                refresh->layers = EditorLayers::read(*prepared,&refresh->layers);
                refresh->world = refresh->world && prepared->document().entities().size()==1 &&
                    geometry.entityLabels.isEmpty() && geometry.points.isEmpty() && !geometry.omitted &&
                    refresh->layers.memberships.isEmpty() &&
                    (refresh->keys.size()>=boundsPreviewThreshold || prepared->revisionReason()=="move_selection" ||
                     (scaling && refresh->keys.size()>=denseOutlineThreshold));
                if (clicked && refresh->world && prepared->revisionReason()=="move_selection") {
                    refresh->prepareDestination(geometry,*prepared,clicked,selectionEditPool());
                } else if (followup && followup->load() && prepared->revisionReason()=="move_selection") {
                    // The GUI owns the command list. Even if the user removes
                    // its last item, the continuation still prepares the views.
                    refresh->deferredProjection=true;
                } else if (!refresh->world && (dropped || refresh->keys.size()>=boundsPreviewThreshold)) {
                    refresh->prepareMixed(geometry,*prepared,result.value().points,task);
                } else if (!refresh->world) {
                    refresh->indexWorld(geometry,*prepared);
                    refresh->measure(geometry);
                    if (prepared->revisionReason()!="move_selection")
                        refresh->counts = materialUsage(prepared.get());
                }
            } else refresh->world = false;
            if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
                qInfo("selection edit_ms=%lld scene_ms=%lld",edited,clock.elapsed()-edited);
            task.addResult(PreparedSelection{std::move(result),std::move(geometry)});
        }));
}
void MapEditor::transformSelection(QVector3D delta, int quarterTurns, SelectionGesture gesture) {
    auto* d = studio.activeDraft();
    if (!d) return;
    const bool axisDrop = gesture==SelectionGesture::Axis;
    const bool denseDrag = (axisDrop && scene.brushes.size()>=1024) ||
        (gesture!=SelectionGesture::Command && (grabView || solids.size()>=denseOutlineThreshold) && scene.brushes.size()>256);
    if (!pendingSelection && !denseDrag && solids.size() < boundsPreviewThreshold) {
        const auto points = quarterTurns ? QSet<int>{} : regionPoints;
        const auto result = BrushSelection::transform(*d, scene, solids, delta, activePlaneH, activePlaneV,
                                                      quarterTurns, textureMoveLock, nullptr, points);
        finishSelectionEdit(result, points);
        return;
    }
    const auto keys = solids;
    const auto mode = handleMode;
    if (!quarterTurns) {
        if (pendingSelection) {
            auto* watcher = static_cast<SelectionWatcher*>(pendingSelection.data());
            if (watcher->canContinue()) watcher->enqueue(delta,false,solids);
            else queuedNudge += delta;
            selectionDelta += delta;
            if (watcher->moveWorld)
                hint->setText(uiText("选区位移 %1，可继续拖动或微调。").arg(position(selectionDelta)));
            updateViews(true);
            return;
        }
        startSelectionEdit(delta,SelectionAction::Move,
                           translationEdit(keys,delta,activePlaneH,activePlaneV,textureMoveLock,keys,regionPoints),nullptr,gesture);
        return;
    }
    auto result = runBrushEdit(uiText("正在转换固体…"),
        [geometry = scene, keys, delta, h = activePlaneH, v = activePlaneV, quarterTurns, lock = textureMoveLock](MapDraft& target) {
            return BrushSelection::transform(target,geometry,keys,delta,h,v,quarterTurns,lock);
        });
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    setSelection(keys);
    setHandleMode(mode);
    updateViews();
}
void MapEditor::choose(int id, int index) {
    if (index >= 0) {
        BrushKeys keys{{id, index}};
        if (tool->currentIndex() == Select)
            keys = expandGroups(keys);
        setSelection(std::move(keys));
    } else
        setSelection({}, id);
}
void MapEditor::setHandleMode(HandleMode mode) {
    handleMode = mode;
    if (tool->currentIndex() != Select || solids.isEmpty()) return;
    switch (mode) {
    case HandleMode::Scale: hint->setText(uiText("缩放：拖方块调整大小。轻点选中固体切到旋转。")); break;
    case HandleMode::Rotate: hint->setText(uiText("拖角上的圆点可绕选区中心旋转，每步 1°。轻点选中固体切到倾斜。")); break;
    case HandleMode::Shear: hint->setText(uiText("倾斜：沿边拖动菱形，对边固定。轻点选中固体切回缩放。")); break;
    }
}
void MapEditor::setSelection(BrushKeys keys, int point, std::optional<DoorConnection> link, bool additive, QSet<int> points) {
#ifdef GAMS_QA_TRACE
    if (auto* log = QaTrace::forWidget(this)) log->action(additive ? "add_selection" : "set_selection",int(keys.size()));
#endif
    // A newly created object can be assigned to any slot immediately.
    if (!isolatedGroup.isEmpty() && ((point >= 0 && keys.isEmpty() && outsideNumberedGroup(point, -1)) ||
        std::any_of(keys.cbegin(), keys.cend(), [&](auto key) { return outsideNumberedGroup(key.first, key.second); }))) {
        isolatedGroup.clear();
        rebuildVisibility();
    }
    regionPoints = std::move(points);
    for (auto* pane : workspace->allViews()) static_cast<MapViewport*>(pane)->cancelSelectionGesture();
    resetShape(); // Refresh actions and views once, with the new selection below.
    doorLink = link;
    if (tool->currentIndex() == Select) selectionForFacePaint = true;
    const bool newSelection = keys != solids || keys.isEmpty();
    if (newSelection) views.first()->hollowFloor.reset();
    if (newSelection && pointLinkButton) pointLinkButton->setChecked(false);
    if (newSelection) {
        const auto added = additive ? keys - solids : keys;
        if (additive) {
            for (auto& batch : selectionBatches) batch.intersect(keys);
            selectionBatches.removeIf([](const BrushKeys& batch) { return batch.isEmpty(); });
        } else {
            selectionBatches.clear();
        }
        if (!added.isEmpty()) selectionBatches.append(added);
    }
    solids = std::move(keys);
    // Inserting point keys into a copy of solids detaches the entire set.
    // Do that once per selection instead of once per viewport per frame.
    regionRenderKeys = {};
    if (!regionPoints.isEmpty()) {
        regionRenderKeys = solids;
        regionRenderKeys.reserve(solids.size()+regionPoints.size());
        for (int id : std::as_const(regionPoints)) regionRenderKeys.insert({id,-1});
    }
    const auto* moving = static_cast<SelectionWatcher*>(pendingSelection.data());
    if (moving && moving->moveWorld && moving->preview)
        selectionDelta = solids.isEmpty() ? QVector3D{} : moving->offsetFor(*solids.cbegin());
    if (newSelection) setHandleMode(HandleMode::Scale);
    selectionBounds.reset();
    if (selectionRefresh && selectionRefresh->world && solids==selectionRefresh->keys)
        selectionBounds = selectionRefresh->bounds;
    else if (solids.size()==1) {
        const auto key = *solids.cbegin();
        if (const auto* b = selectionBrush(scene,key.first,key.second)) selectionBounds = Bounds{b->low,b->high};
    } else if (!solids.isEmpty()) for (const auto& b : brushScene().brushes) {
        if (!solids.contains({b.entity,b.index})) continue;
        if (!selectionBounds) selectionBounds = Bounds{b.low,b.high};
        else for (int axis = 0; axis < 3; ++axis) {
            selectionBounds->low[axis] = std::min(selectionBounds->low[axis], b.low[axis]);
            selectionBounds->high[axis] = std::max(selectionBounds->high[axis], b.high[axis]);
        }
    }
    const int id = solids.size() == 1 ? solids.cbegin()->first : point;
    const int index = solids.size() == 1 ? solids.cbegin()->second : -1;
    entity = id;
    brush = index;
    if (drawLinks) selectTargetLinks();
    const auto* d = studio.activeDraft();
    selectedPrimitive.reset();
    if (d && (tool->currentIndex() == Select || tool->currentIndex() == Box))
        selectedPrimitive = BrushReshape::identifyPrimitive(*d,scene,solids,!fractionalPrimitives);
    // Showing each button individually activates the whole selection panel
    // layout. Keep action state synchronous, but lay out the final set once.
    auto* panel = selection->parentWidget()->layout();
    const bool batchLayout = panel && panel->isEnabled() && selection->isVisible();
    if (batchLayout) panel->setEnabled(false);
    const auto restorePanel = qScopeGuard([&] {
        if (batchLayout) {
            panel->setEnabled(true);
            panel->invalidate();
        }
    });
    segmentInput->setVisible(selectedPrimitive.has_value());
    creationForm->setRowVisible(sides,!primitive->isHidden() && !extensionSelected() && primitive->currentData().toInt()>=0 && !(selectedPrimitive && tool->currentIndex() == Select));
    if (selectedPrimitive) {
        const QSignalBlocker block(segmentInput);
        segmentInput->setValue(selectedPrimitive->segments);
    }
    updateBrushActions();
    refreshLanguageLabels();
}
void MapEditor::refreshLanguageLabels() {
    syncPropertyWindow();
    refreshEntityGuide();
    refreshDoorLesson();
    walkButton->setText(walkButtonText(walkControls.game, views.first()->walking));
    if (ruler && ruler->isChecked()) ruler->updateText();
    const auto id = entity;
    const auto index = brush;
    const auto* d = studio.activeDraft();
    if (gridStatus) gridStatus->setText(uiText("网格 ") + grid->currentText());
    QString info = id < 0 || !d ? uiText("未选择") : d->firstValue(id, "classname");
    if (selectedPrimitive) {
        const QSignalBlocker block(segmentInput);
        const auto shape = selectedPrimitive->shape;
        const auto label = primitive->itemText(primitive->findData(int(shape))) +
            ((shape == BrushPrimitive::Sphere || shape == BrushPrimitive::Arch) ? uiText("分段") : uiText("边数"));
        segmentInput->setPrefix(label + "  ");
    }
    if (const auto* b = selectedSolid())
        info += uiText("\n固体 %1 · %2 面\n尺寸 %3\nMAP 编号 · Entity %4, Brush %5")
                    .arg(index + 1)
                    .arg(b->faces.size())
                    .arg(position(b->high - b->low))
                    .arg(d->rowOfEntity(entity)).arg(index);
    const int owner = selectedEntity();
    if (solids.size() > 1) {
        const bool grouped = ungroupAction && ungroupAction->isEnabled() && !groupAction->isEnabled();
        info = (grouped ? uiText("组合 · %1 个固体") : uiText("已选 %1 个固体")).arg(solids.size()) +
               uiText("\n拖动移动 · Ctrl+R 逆时针旋转 · Ctrl+Shift+R 顺时针旋转");
        if (owner >= 0 && d && d->firstValue(owner, "classname") != "worldspawn")
            info += uiText("\n所属实体 · ") + d->firstValue(owner, "classname");
    }
    if (selectedPrimitive) info += "\n" + segmentInput->prefix().trimmed() + uiText(" · Enter 应用，Esc 取消");
    if (doorLink && d)
        info += uiText("\n%1 → %2 · Ctrl+K 连接")
                    .arg(d->firstValue(doorLink->source, "classname"), d->firstValue(doorLink->door, "classname"));
    if (regionPoints.size() > 1 && solids.isEmpty())
        info = uiText("编号组选区 · %1 个点实体").arg(regionPoints.size());
    else if (!regionPoints.isEmpty() && !solids.isEmpty())
        info += uiText("\n编号组选区含 %1 个点实体").arg(regionPoints.size());
    if (!isolatedGroup.isEmpty()) info.prepend(uiText("仅显示%1 · Ctrl+0 返回\n").arg(groupDisplayName(isolatedGroup)));
    QString source;
    if (d && owner >= 0 && regionPoints.size() <= 1 && (regionPoints.isEmpty() || solids.isEmpty())) {
        const auto& classes = studio.catalog().classes();
        const auto cls = classes.constFind(d->firstValue(owner,"classname").toLower());
        if (cls != classes.cend() && cls->kind != "baseclass" && cls->name != "worldspawn")
            source = cls->sourceFile;
    }
    if (!source.isEmpty()) info += "\nFGD · " + QFileInfo(source).fileName();
    selection->setToolTip(source);
    selection->setText(info);
    if (selectionStatus)
        selectionStatus->setText(info.section('\n', 0, 0));
    updateViews();
}
void MapEditor::setPerspectivePose(QVector3D eye, float yaw, float pitch, float horizontalFov) {
    auto* pane = views.first();
    auto& camera = pane->camera;
    camera.eye = eye;
    camera.yaw = yaw;
    camera.pitch = std::clamp(pitch, -85.f, 85.f);
    camera.focalRatio = .5f / std::tan(qDegreesToRadians(std::clamp(horizontalFov, 1.f, 179.f) * .5f));
    if (pane->grabMove) pane->updateGrab();
    pane->requestFrame();
}
void MapEditor::startPointLinkPractice() {
    if (scene.brushes.size() != 2) return;
    prepareBeginnerViews();
    workspace->showPracticeGrid();
    tool->setCurrentIndex(Select);
    if (views[1]->projection() != Top) views[1]->setMode(Top);
    frame();
    choose(scene.brushes.constFirst().entity,scene.brushes.constFirst().index);
    pointLinkPractice = true;
    pointLinkButton->setChecked(true);
    focusPlane(Top);
}
void MapEditor::updatePointLinkHelp(bool missed) {
    if (pointLinkPractice && !missed && (!pointLinkSource || !pointLinkHover)) {
        pointLinkHelp->setText(!pointLinkSource
            ? "1/2  方块练习 · 在顶视图点左边方块右上角的蓝圈。Esc 退出。"
            : "2/2  方块练习 · 指向右边方块左上角的绿圈。看预览，单击确认移动。Esc 退出。");
    } else if (!pointLinkSource) {
        pointLinkHelp->setText(missed ? uiText("没选到起点。请点选中物体上的蓝色圆点。Esc 取消。")
                                     : uiText("1/2  选起点 · 点击选中物体上的蓝色圆点。整组选区会一起移动。Esc 取消。"));
    } else if (pointLinkHover) {
        const auto delta = *pointLinkHover - *pointLinkSource;
        pointLinkHelp->setText(delta.isNull() ? uiText("这两个角已经对齐。请换一个绿色方点，或按 Esc 取消。")
            : uiText("2/2  预览 · 位移 %1。单击确认移动，Esc 取消。").arg(position(delta)));
    } else if (std::none_of(scene.brushes.cbegin(),scene.brushes.cend(),[this](const auto& b) {
        return !(b.displayGroups & viewportHiddenGroups()) && !solids.contains({b.entity,b.index});
    })) {
        pointLinkHelp->setText(uiText("没有可用的目标。按 Esc 退出，留一个可见的物体不选，再试一次。"));
    } else {
        pointLinkHelp->setText(missed ? uiText("没选到目标。请点选区外其他物体上的绿色方点。Esc 取消。")
            : uiText("2/2  选目标 · 指向另一个物体的绿色方点预览，单击确认移动。Esc 取消。"));
    }
}
void MapEditor::frame() {
    constexpr auto limit = std::numeric_limits<float>::max();
    QVector3D lo(limit, limit, limit), hi = -lo;
    auto include = [&](QVector3D p) {
        for (int i = 0; i < 3; ++i) {
            lo[i] = std::min(lo[i], p[i]);
            hi[i] = std::max(hi[i], p[i]);
        }
    };
    // Framing is read-only. Detaching would invalidate pending projections.
    for (const auto& b : std::as_const(scene.brushes)) {
        include(b.low);
        include(b.high);
    }
    for (const auto& p : std::as_const(scene.points))
        include(p.position);
    if (lo.x() > hi.x())
        lo = hi = {};
    center = (hi + lo) * 0.5f;
    for (auto* pane : workspace->allViews()) {
        auto* view = static_cast<MapViewport*>(pane);
        view->gridCenter = center;
        const auto projection = view->projection();
        auto span = hi - lo;
        view->scale = std::clamp(0.82f * std::min(view->width() / std::max(256.f, span[projection == Side ? 1 : 0]),
                                                  view->height() / std::max(128.f, span[projection == Top ? 1 : 2])),
                                 view->minimumGridScale(), 2.f);
    }
    auto& camera = views.first()->camera;
    camera.yaw = 45;
    camera.pitch = -25;
    float distance = std::max(240.f, (hi - lo).length() * 1.35f);
    camera.eye = center - camera.forward() * distance;
    for (const auto& point : std::as_const(scene.points))
        if (point.classname.startsWith("info_player_") && !scene.blocksCamera(point.position)) {
            camera.eye = point.position;
            distance = 96.f;
            camera.pitch = -10;
            break;
        }
    for (auto* pane : workspace->allViews()) {
        auto* view = static_cast<MapViewport*>(pane);
        view->camera = camera;
        view->lookDistance = distance;
    }
    updateViews();
}
void MountainDemo::framePractice(MapEditor& editor) {
    editor.frame();
    auto* view = editor.trackedCamera();
    if (!view) return;
    // Match the top view orientation so both arms of the corner stay visible.
    auto& camera = view->camera;
    camera.yaw = 90;
    camera.pitch = -55;
    const auto forward = camera.forward();
    const auto right = camera.right();
    const auto up = QVector3D::crossProduct(right,forward);
    const float aspect = float(view->width()) / std::max(1,view->height());
    float distance = 96;
    for (const auto& brush : editor.scene.brushes) for (const auto& face : brush.faces) {
        for (const auto point : face.vertices) {
            const auto delta = point - editor.center;
            const float width = std::abs(QVector3D::dotProduct(delta,right));
            const float height = std::abs(QVector3D::dotProduct(delta,up));
            distance = std::max(distance,2.4f*camera.focalRatio*std::max(width,height*aspect)
                                          - QVector3D::dotProduct(delta,forward));
        }
    }
    view->lookDistance = distance;
    camera.eye = editor.center - forward*distance;
    editor.updateViews();
}
void MapEditor::interruptHeldGestures() {
    for (auto* pane : workspace->allViews())
        static_cast<MapViewport*>(pane)->interruptMouseGesture();
}
QSet<int> MapEditor::selectedEntityIds() const {
    QSet<int> ids = regionPoints;
    const int owner = selectedEntity();
    if (owner>=0) ids.insert(owner);
    else for (const auto& key : std::as_const(solids)) ids.insert(key.first);
    return ids;
}
void MapEditor::selectTargetLinks() {
    entityLinks.select(selectedEntityIds(),[&](int id) {
        // Only a single brush has an unambiguous box. A compound entity
        // can have a gap at its centre, so retain its original anchor.
        const auto box = renderedBrushBounds.constFind({id,0});
        if (box==renderedBrushBounds.cend() || renderedBrushBounds.contains({id,1})) return QVector3D{};
        return (box->second-box->first)*.5f;
    });
}
void MapEditor::rebuildTargetLinks(bool pointEdit) {
    entityLinks = {};
    auto* d = studio.activeDraft();
    if (!d || !drawLinks) return;
    QHash<int,QVector3D> positions;
    QHash<int,Bounds> boxes;
    for (const auto& b : std::as_const(scene.brushes)) {
        if (!scene.entityLabels.contains(b.entity)) continue;
        if (!boxes.contains(b.entity)) boxes.insert(b.entity,{b.low,b.high});
        auto& bounds = boxes[b.entity];
        for (int i=0;i<3;++i) {
            bounds.low[i] = std::min(bounds.low[i],b.low[i]);
            bounds.high[i] = std::max(bounds.high[i],b.high[i]);
        }
    }
    for (auto it=boxes.cbegin();it!=boxes.cend();++it)
        positions.insert(it.key(),(it->low+it->high)*.5f);
    for (const auto& p : std::as_const(scene.points)) positions.insert(p.entity,p.position);
    const auto index = pointEdit ? studio.entityIndex() : EntityIndex(*d, studio.catalog());
    entityLinks.build(*d,index,std::move(positions));
}
void MapEditor::refresh() {
    auto* d = studio.activeDraft();
    if (!d)
        return;
#ifdef GAMS_QA_TRACE
    QaOperation operation(this,"refresh_scene");
    if (operation.session && (document!=d->documentId() || revision!=d->revision()))
        operation.session->revision(d->revision(),document!=d->documentId() ? QStringLiteral("open_map") : d->revisionReason());
#endif
    // Only the synchronous notification for this one origin edit can reuse
    // the visible brush list. Visibility rebuilds, undo and other edits cannot.
    const int moved = std::exchange(movedPoint,-1);
    const bool pointEdit = moved>=0 && document==d->documentId() && d->revision()==revision+1 &&
        d->revisionReason()=="edit_fields" && !visibilityRefresh && !problemSolo &&
        !pendingSelection && !selectionRefresh && !preparedBrushScene && !(cordonViews && cordonEnabled);
    workspace->setDocumentTitle(QFileInfo(studio.openedPath()).fileName(), d->dirty());
    bool fresh = document != d->documentId();
    // A paused guide refers to this exact practice scene. Never restore it over later edits.
    if (toolPractice && (fresh || (toolPractice->isPaused() && revision != d->revision())))
        toolPractice->end();
    if (fresh) {
        if (!goalStages.isEmpty()) endChatLesson();
        views.first()->navigation = {};
        curves.clear();
        curveControlsFor.clear();
        curveStatus->clear();
    }
    else if (revision != d->revision()) pruneCurves(*d);
    if (fresh || (!visibilityRefresh && revision != d->revision())) {
        clearProblem();
        if (carveReview) carveReview->reset();
        if (interiorTexture) interiorTexture->reset();
    }
    if (fresh) d->setUndoLimit(historyLevels);
    filename->setText((QFileInfo(d->lastCopy().isEmpty() ? d->sourcePath() : d->lastCopy()).fileName()) +
                      (d->dirty() ? " *" : ""));
    if (!fresh && revision == d->revision())
        return;
    // A replacement or an external revision invalidates the held images too.
    // A successful selection commit clears pendingSelection before refreshing.
    if (pendingSelection) {
        auto* job = static_cast<SelectionWatcher*>(pendingSelection.data());
        if (job->dragPane) job->dragPane->unsetCursor();
        job->dragPane.clear();
        job->preview = false;
        pendingSelection->cancel();
    }
    ruler->setChecked(false);
    pointLinkButton->setChecked(false);
    textureFaces.clear();
    pendingCut.reset();
    interruptHeldGestures();
    if (views.first()->walking)
        stopPreview();
    document = d->documentId();
    revision = d->revision();
    if (fresh) {
        // Drop references held by hidden viewports too, before building the
        // replacement mesh. Ordinary revisions still use the resident caches.
        for (auto* view : workspace->allViews())
            static_cast<MapViewport*>(view)->discardDocument();
        mapMemory::documentReleased(scene.brushes.size(),mapMemory::Release::Replace);
        scene = {};
        meshCache = {};
        models.pickedFiles.clear();
        isolatedGroup.clear();
        hiddenEntities.clear();
        cordonEnabled = false;
    }
    if (fresh) {
        hiddenBrushIdentity.clear();
        hiddenBrushes.clear();
    } else if (!visibilityRefresh && !hiddenBrushIdentity.isEmpty()) {
        // Indices can shift after deleting another brush. Match only unchanged geometry.
        QHash<QPair<int, QByteArray>, QList<int>> candidates;
        QSet<int> owners;
        for (auto it = hiddenBrushIdentity.cbegin(); it != hiddenBrushIdentity.cend(); ++it)
            owners.insert(it.key().first);
        for (int owner : owners) {
            const int row = d->rowOfEntity(owner);
            if (row < 0)
                continue;
            const auto& brushes = d->document().entities()[row].brushes;
            for (int i = 0; i < brushes.size(); ++i) {
                auto digest =
                    QCryptographicHash::hash(d->document().view(brushes[i].span), QCryptographicHash::Sha256);
                candidates[{owner, digest}].append(i);
            }
        }
        auto previous = std::move(hiddenBrushIdentity);
        hiddenBrushIdentity.clear();
        hiddenBrushes.clear();
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
            auto& indices = candidates[{it.key().first, it.value()}];
            if (indices.isEmpty())
                continue;
            int index = it.key().second;
            if (!indices.removeOne(index))
                index = indices.takeFirst();
            auto key = qMakePair(it.key().first, index);
            hiddenBrushIdentity.insert(key, it.value());
            hiddenBrushes.insert(key);
        }
    }
    if (!pointEdit)
        layers = selectionRefresh ? std::move(selectionRefresh->layers) : EditorLayers::read(*d, fresh ? nullptr : &layers);
    if (!layers.groups.contains(isolatedGroup)) isolatedGroup.clear();
    QElapsedTimer meshClock;
    meshClock.start();
    const bool translated = preparedBrushScene && !fresh && d->revisionReason()=="move_selection";
    const bool vertexCommit = preparedBrushScene && !fresh && d->revisionReason()=="reshape_selection" &&
                              tool->currentIndex()==Vertex;
    // A whole-brush translation normally preserves every material, but a
    // coplanar merge can change the counts. Verify before skipping the scan.
    const bool sameMaterials = vertexCommit && !scene.omitted && !preparedBrushScene->omitted &&
        scene.brushes.size()==preparedBrushScene->brushes.size() &&
        std::equal(scene.brushes.cbegin(),scene.brushes.cend(),preparedBrushScene->brushes.cbegin(),
            [](const SceneBrush& a,const SceneBrush& b) {
                return a.entity==b.entity && a.index==b.index && a.faces.size()==b.faces.size() &&
                    (a.faces.isSharedWith(b.faces) ||
                     std::equal(a.faces.cbegin(),a.faces.cend(),b.faces.cbegin(),
                         [](const auto& f,const auto& g) { return f.texture==g.texture; }));
            });
    const auto updatePoint = [&] {
        if (!pointEdit) return false;
        const auto match = [moved](const ScenePoint& point) { return point.entity==moved; };
        const auto visible = std::find_if(scene.points.cbegin(),scene.points.cend(),match);
        const auto full = std::find_if(modelPoints.cbegin(),modelPoints.cend(),match);
        if (visible==scene.points.cend() || full==modelPoints.cend()) return false;
        // Read back the stored values, including any formatting or rounding.
        const auto parts = d->firstValue(moved,"origin").simplified().split(' ');
        if (parts.size()!=3) return false;
        QVector3D origin;
        for (int axis=0;axis<3;++axis) {
            bool ok;
            origin[axis] = parts[axis].toFloat(&ok);
            if (!ok || !std::isfinite(origin[axis]) || std::abs(origin[axis])>65535) return false;
        }
        const auto index = visible-scene.points.cbegin();
        const auto modelIndex = full-modelPoints.cbegin();
        scene.points[index].position = origin;
        modelPoints[modelIndex].position = origin;
        // This fast path changed only a point origin. The brush geometry is still
        // valid, but subsequent edits validate it against the entire document.
        const auto previous = scene.brushes;
        if (pointRenderBrushes.isEmpty()) pointRenderBrushes = previous;
        const auto& digest = d->document().sha256();
        for (auto& brush : scene.brushes) brush.sourceDigest = digest;
        // Only rebind projections proven to belong to the immediately
        // preceding geometry. Hidden groups and labels keep their own checks.
        for (auto* view : workspace->allViews()) {
            auto* pane = static_cast<MapViewport*>(view);
            if (pane->wireSource.isSharedWith(previous)) pane->wireSource = scene.brushes;
        }
        refreshModels(*d);
        return true;
    };
    if (!updatePoint()) {
#ifdef GAMS_QA_TRACE
        QaOperation rebuild(this,vertexCommit ? "install_vertex_scene" : "build_scene");
#endif
        rebuildScene(*d);
        if (!doorPreviews) doorPreviews = std::make_unique<DoorPreviews>();
        doorPreviews->rebuild(*d,scene);
    }
    if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
        qInfo("scene build_us=%lld",meshClock.nsecsElapsed()/1000);
    const bool viewportTranslation = translated && selectionRefresh && selectionRefresh->viewportTranslation;
    if (!pointEdit && !vertexCommit && !viewportTranslation) loadSky();
    if (!translated && !pointEdit && !sameMaterials) {
#ifdef GAMS_QA_TRACE
        QaOperation materialsTime(this,"refresh_materials");
#endif
        refreshMaterialImages();
    }
    for (auto* pane : workspace->allViews()) static_cast<MapViewport*>(pane)->captions.invalidate();
    pathLinks.clear();
    QHash<QString, QVector3D> nodes;
    for (const auto& p : scene.points)
        if (p.classname == "path_corner")
            nodes.insert(d->firstValue(p.entity, "targetname"), p.position);
    for (const auto& p : scene.points) {
        if (p.classname != "path_corner")
            continue;
        auto target = d->firstValue(p.entity, "target");
        if (!target.isEmpty() && nodes.contains(target))
            pathLinks.append({p.position, nodes.value(target)});
    }
    rebuildTargetLinks(pointEdit || viewportTranslation);
    refreshBarFlags();
    if (fresh) {
        workspace->documentOpened();
        frame();
    }
    // Edits also replace the scene. Prepare the independent projections in
    // parallel while the editor finishes selection and inspector updates.
    // A committed vertex drag keeps the same selection and uses the
    // marker/stroke layers. The ordinary wire rebuilds on demand on exit.
    if (!vertexCommit)
        for (auto* pane : workspace->allViews()) static_cast<MapViewport*>(pane)->prepareGridWire(fresh);
    // The editor drops selection on rebuild. This is not the learner choosing
    // another entity. The coach still sees the actual, empty selection.
    const QScopedValueRollback clearing(clearingAfterEdit, !fresh && !visibilityRefresh);
    // The synchronous caller installs the prepared selection immediately.
    // Avoid formatting and repainting a transient empty selection.
    if (vertexCommit || viewportTranslation || (selectionRefresh && selectionRefresh->world)) {
        solids.clear();
        selectionBatches.clear();
    } else if (!fresh && !visibilityRefresh && keepPropertySelection() &&
               d->rowOfEntity(propertyEntity()) >= 0 &&
               std::all_of(solids.cbegin(), solids.cend(), [&](const auto& key) {
                   return selectionBrush(scene, key.first, key.second) != nullptr;
               })) {
        // Committing A can rebuild the scene after the user already picked B.
        setSelection(solids, entity, {}, false, regionPoints);
    } else choose(-1, -1);
    if (scene.omitted)
        hint->setText(uiText("%1 个固体无法预览，源数据保留。").arg(scene.omitted));
}
bool MapEditor::currentMaterialSource(const QString& path) const { return materials->currentSource(path); }
QStringList MapEditor::setWads(const QStringList& paths, bool reuseArchives) {
    QElapsedTimer clock;
    clock.start();
    auto errors = materials->load(paths, reuseArchives);
    const auto catalog = clock.nsecsElapsed()/1000;
    refreshMaterialImages();
    if (qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
        qInfo("materials catalog_us=%lld images_us=%lld",catalog,clock.nsecsElapsed()/1000-catalog);
    if (!errors.isEmpty())
        hint->setText(errors.first());
    updateViews();
    const auto missing = materials->unavailableUsedTextures();
    if (!missing.isEmpty())
        errors << uiText("地图用到但无法预览的纹理") + " · " + missing.join(", ");
    return errors;
}
bool MapEditor::hasMaterial(const QString& name) const { return materials->find(name)>=0; }
void MapEditor::selectMaterial(const QString& name) { material->setText(name); updateMaterialButton(); }
void MapEditor::refreshMaterialImages() {
    // Opening a MAP and installing its WADs both refresh images. Only the
    // face counts are independent of the archives and safe to share.
    const auto* draft=studio.activeDraft();
    const auto id=draft ? draft->documentId() : QUuid{};
    const auto digest=draft ? draft->document().sha256() : QString{};
    if (selectionRefresh) {
        textureCounts=std::move(selectionRefresh->counts);
    } else if (!draft || usageDocument!=id || usageDigest!=digest) {
        textureCounts=materialUsage(draft);
        if (draft && qEnvironmentVariableIsSet("GAMS_LOAD_TRACE"))
            setProperty("materialUsageScans",property("materialUsageScans").toInt()+1);
    }
    usageDocument=id;
    usageDigest=digest;
    if (surfacePanel) updateSurfaceTextureHistory(id,textureCounts);
    materials->updateUsed(textureCounts);
    updateMaterialButton();
}
void MapEditor::updateMaterialButton() {
    int row = materials->find(material->text().trimmed());
    QSize size;
    const auto icon = QIcon(materials->previewImage(material->text(), {}, &size));
    materialButton->setIcon(icon);
    if (materialPreview) {
        materialPreview->setIcon(icon);
        if (icon.isNull())
            materialSwatch->setText(material->text() + uiText("\n无纹理预览"));
        else
            materialSwatch->setPixmap(icon.pixmap(80, 80));
        materialSwatch->setToolTip(material->text());
        materialPreview->setText(!size.isEmpty() ? uiText("浏览…  %1 × %2").arg(size.width()).arg(size.height()) : uiText("浏览纹理…"));
    }
    materialButton->setToolTip(row >= 0 ? materials->index(row).data(Qt::ToolTipRole).toString()
                                        : uiText("浏览本地图的 WAD 纹理（Shift+T）"));
}
Result<bool> MapEditor::attachMaterial(const QString& name) {
    const auto source = materials->sourcePath(name);
    return useMaterialSource && !source.isEmpty() ? useMaterialSource(source) : Result<bool>(true);
}
void MapEditor::browseMaterial() {
    if (views.first()->walking || stroke || boundsPreview || placing() || cutLine || !handles.isEmpty() ||
        !pathNodes.isEmpty()) {
        hint->setText(uiText("请先结束当前编辑或行走预览。"));
        return;
    }
    auto* draft = studio.activeDraft();
    if (!draft)
        return;
    auto doc = draft->documentId();
    auto rev = draft->revision();
    const int id = entity, index = brush;
    auto addImage = [&](QWidget* parent) -> QString {
        auto* current = studio.activeDraft();
        if (!current || current->documentId()!=doc || current->revision()!=rev || !addTextureImage) return {};
        const auto name = addTextureImage(parent);
        current = studio.activeDraft();
        if (!name.isEmpty() && current && current->documentId()==doc) rev=current->revision();
        return name;
    };
    auto removeImage = [&](const QString& path,const QString& name) -> Result<bool> {
        auto* current = studio.activeDraft();
        if (!current || current->documentId()!=doc || current->revision()!=rev)
            return Error{"wad.detach",uiText("草稿已改变，请重新选择纹理。"),path};
        auto result = removeImportedTexture(path,name);
        if (result) rev = current->revision();
        return result;
    };
    auto reload = [&] {
        const auto* current = studio.activeDraft();
        if (current && current->documentId() == doc && requestWads)
            requestWads(WadRequest::Reload);
    };
    auto choice = materials->pick(this, material->text(), selectedSolid() != nullptr, {}, true,
                                  addImage, removeImage, reload);
    if (!choice)
        return;
    draft = studio.activeDraft();
    if (!draft || draft->documentId() != doc || rev != draft->revision()) {
        hint->setText(uiText("草稿已改变，请重新选择纹理。"));
        return;
    }
    if (choice->action == EditorMaterials::Action::Load) {
        if (requestWads) requestWads(WadRequest::Choose);
        if (materials->rowCount() && document == doc) {
            if (index >= 0) choose(id, index);
            browseMaterial();
        }
        return;
    }
    if (choice->action == EditorMaterials::Action::Mark) {
        tool->setCurrentIndex(FacePaint);
        textureFaces.clear();
        for (const auto& solid : scene.brushes)
            for (int face = 0; face < solid.faces.size(); ++face)
                if (!solid.faces[face].texture.compare(choice->name, Qt::CaseInsensitive))
                    textureFaces.append({solid.entity, solid.index, face});
        updateViews();
        hint->setText(uiText("已标记 %1 个使用 %2 的面。").arg(textureFaces.size()).arg(choice->name));
        return;
    }
    if (choice->action == EditorMaterials::Action::Replace) {
        openTextureReplacement(material->text(), choice->name);
        return;
    }
    material->setText(choice->name);
    if (choice->action == EditorMaterials::Action::Brush) {
        const auto attached = attachMaterial(choice->name);
        if (!attached) { hint->setText(attached.error().message); return; }
        auto result = draft->paintBrush(id, index, choice->name);
        changed(result);
        if (result) {
            recordTextureUse(choice->name);
            choose(id, index);
        }
    } else if (tool->currentIndex() != Box && tool->currentIndex() != Decal) {
        tool->setCurrentIndex(FacePaint);
        hint->setText(uiText("已选 ") + choice->name + uiText("，在 3D 视图右键单击要贴纹理的面。"));
    }
}
void MapEditor::changed(const Result<bool>& result) {
    if (!result) {
#ifdef GAMS_QA_TRACE
        if (auto* log=QaTrace::forWidget(this)) log->error(result.error().code);
#endif
        hint->setText(result.error().message);
        return;
    }
    if (movedPoint>=0) studio.refreshPointOrigin(movedPoint);
    else studio.refreshDraft();
}
void MapEditor::undo(bool forward) {
#ifdef GAMS_QA_TRACE
    QaOperation operation(this,forward ? "redo" : "undo");
#endif
    if (views.first()->walking) return;
    if (!flushPropertyWindow()) return;
    if (strokeFinished && stroke && (extensionSelected() || stroke->terrain!=StrokeTerrain::None)) {
        stepStrokeHistory(forward);
        return;
    }
    const bool painting = tool->currentIndex() == FacePaint;
    if (painting && hasSurfacePreviewStep(forward)) {
        stepSurfacePreview(forward);
        return;
    }
    if (painting && forward && hasSurfacePreviewStep(false)) return;
    if (editingSegments() || stroke || boundsPreview || !pathNodes.isEmpty() || cutLine || !handles.isEmpty() || placing()) {
        clearShape();
        return;
    }
    auto* d = studio.activeDraft();
    if (!d || !(forward ? d->canRedo() : d->canUndo())) return;
    // Face indices belong to one revision. Keep a selection only on matching source geometry.
    auto brushAt = [&](int owner, int solid) -> const MapBrush* {
        const int row = d->rowOfEntity(owner);
        if (row < 0) return nullptr;
        const auto& brushes = d->document().entities()[row].brushes;
        return solid >= 0 && solid < brushes.size() ? &brushes[solid] : nullptr;
    };
    const auto selectedFaces = textureFaces;
    const auto previous = d->document();
    struct FaceRun { int owner, solid; qsizetype first; const MapBrush* source; };
    std::vector<FaceRun> runs;
    if (painting) for (qsizetype i=0;i<selectedFaces.size();++i) {
        const auto [owner,solid,face] = selectedFaces[i];
        if (runs.empty() || runs.back().owner!=owner || runs.back().solid!=solid)
            runs.push_back({owner,solid,i,brushAt(owner,solid)});
    }
    if (!(forward ? d->redo() : d->undo())) return;
    {
        BrushScene painted;
        QScopedValueRollback restore(preparedBrushScene);
        if (painting && selectedFaces.size()>=2048 && !preparedBrushScene) {
            painted = buildAfterPaint(*d,previous,meshCache);
            preparedBrushScene = &painted;
        }
        studio.refreshDraft();
    }
    // The immutable previous document owns every source above. Check each
    // contiguous brush once, retaining the exact order even for Ctrl-clicks.
    qsizetype keepFrom = 0;
    for (size_t i=0;i<runs.size();++i) {
        const auto& run = runs[i];
        const auto* restored = brushAt(run.owner,run.solid);
        if (run.source && restored && std::equal(run.source->faces.cbegin(),run.source->faces.cend(),
            restored->faces.cbegin(),restored->faces.cend(),[](const auto& a,const auto& b){return a.points==b.points;}))
            continue;
        textureFaces.append(selectedFaces.sliced(keepFrom,run.first-keepFrom));
        keepFrom = i+1<runs.size() ? runs[i+1].first : selectedFaces.size();
    }
    if (!runs.empty()) {
        if (!keepFrom) textureFaces = selectedFaces;
        else textureFaces.append(selectedFaces.sliced(keepFrom));
    }
    if (!textureFaces.isEmpty()) choose(textureFaces.first()[0], textureFaces.first()[1]);
}
void MapEditor::erase() {
#ifdef GAMS_QA_TRACE
    QaOperation trace(this,"erase");
#endif
    if (views.first()->walking) return;
    if (placing()) {
        clearShape();
        hint->setText(uiText("已取消粘贴。"));
        return;
    }
    auto* d = studio.activeDraft();
    if (auto* job = static_cast<SelectionWatcher*>(pendingSelection.data())) {
        if (!job->moveWorld || job->finishing() || solids.isEmpty()) return;
        job->deletingAll = solids==job->original;
        job->finalEdit = [keys=solids](MapDraft& target,const BrushScene& geometry,BrushScene&) -> Result<PastedSelection> {
            auto removed = BrushSelection::erase(target,geometry,keys);
            if (!removed) return removed.error();
            return PastedSelection{};
        };
        hint->setText(uiText("正在删除选区，可按 Ctrl+S 保存结果。"));
        updateViews(true);
        return;
    }
    if (d && problemTarget && brush >= 0 && *problemTarget == qMakePair(entity, brush))
        changed(d->repairBrushSource(entity, brush, {}));
    else if (d && batchSelection())
        changed(BrushSelection::erase(*d, scene, regionMembers()));
    else if (d && entity >= 0)
        changed(brush >= 0 ? d->removeBrush(entity, brush) : d->removePoint(entity));
}
std::optional<QVector3D> MapEditor::walkingPosition() const {
    return views.first()->walking ? std::optional<QVector3D>{views.first()->playerOrigin()} : std::nullopt;
}
void MapEditor::stopPreview() {
    if (placing() || stroke || boundsPreview || !pathNodes.isEmpty())
        clearShape();
    if (views.first()->walking)
        preview();
}
void MapEditor::preview() {
    ruler->setChecked(false);
    auto* v = views.first();
    bool start = !v->walking;
    if (start && cutLine) {
        hint->setText(uiText("裁切正在预览。请先按 Enter 确认或 Esc 取消，再按 F5 试走。"));
        focusPlane(cutLine->view);
        return;
    }
    interruptHeldGestures();
    if (selectionMenu)
        selectionMenu->close();
    if (start && (editingSegments() || placing() || stroke || boundsPreview || !pathNodes.isEmpty()))
        clearShape();
    if (start && !handles.isEmpty())
        clearShape();
    if (start && scene.brushes.isEmpty() && isolatedGroup.isEmpty()) {
        hint->setText(uiText("先画一个地板，再开始行走预览。"));
        return;
    }
    if (start) {
        auto* draft = studio.activeDraft();
        if (!draft)
            return;
        const auto& walkScene = v->prepareWalk(*draft);
        if (walkScene.brushes.isEmpty()) {
            v->walk(false);
            hint->setText(uiText("先画一个地板，再开始行走预览。"));
            return;
        }
        v->beforeWalk = v->camera;
        bool spawn = false;
        for (const auto& p : walkScene.points)
            if (p.classname.startsWith("info_player_") && !v->simulation->blocksSpawn(p.position)) {
                v->camera.eye = p.position;
                v->camera.pitch = 0;
                spawn = true;
                break;
            }
        if (!spawn) {
            const auto floorKey = v->hollowFloor.value_or(qMakePair(entity,brush));
            const auto selected = floorKey.first<0 || floorKey.second<0 ? walkScene.brushes.cend() :
                std::find_if(walkScene.brushes.cbegin(), walkScene.brushes.cend(),
                [&](const SceneBrush& b) { return b.entity == floorKey.first && b.index == floorKey.second; });
            const auto& floor = selected != walkScene.brushes.cend() ? *selected : walkScene.brushes.first();
            v->camera.eye = (floor.low + floor.high) * 0.5f;
            v->camera.eye.setZ(floor.high.z() + 37);
            v->camera.pitch = -10;
            // Start near the foot of a selected ramp and look uphill.
            for (const auto& face : floor.faces) {
                const auto n = face.inward;
                if (n.z() > -0.7f || n.z() < -0.9999f)
                    continue;
                QVector3D middle, low;
                float bottom = face.vertices.first().z();
                for (auto p : face.vertices) {
                    middle += p;
                    bottom = std::min(bottom, p.z());
                }
                middle /= float(face.vertices.size());
                int count = 0;
                for (auto p : face.vertices)
                    if (p.z() <= bottom + 0.01f) {
                        low += p;
                        ++count;
                    }
                auto foot = low / float(count) * 0.8f + middle * 0.2f;
                if (auto h = walkScene.standingOrigin(floor, foot)) {
                    foot.setZ(*h + 0.02f);
                    if (!v->simulation->blocksSpawn(foot)) {
                        v->camera.eye = foot;
                        v->camera.yaw = std::atan2(n.y(), n.x()) * 180.f / 3.14159265f;
                        v->camera.pitch = 0;
                        break;
                    }
                }
            }
        }
    }
    v->switchingWalk = true;
    workspace->previewCamera(start);
    v->walk(start);
    v->switchingWalk = false;
    toolActions->setEnabled(!start);
    if (previewChanged) previewChanged();
    updateBrushActions();
    walkButton->setText(walkButtonText(walkControls.game, start));
    if (start) {
        v->showWalkHint();
    } else {
        hint->setText(uiText("在任一网格继续编辑，F5 再次行走。"));
    }
    if (!start) {
        v->camera = v->beforeWalk;
        // Walking does not edit the projected map. Redraw the camera
        // overlay over the existing grids when the split layout returns.
        updateViews(true);
    }
}
void MapEditor::hideEvent(QHideEvent* event) {
    if (entityGuide && !event->spontaneous())
        entityGuide->hide();
    if (doorLesson && !event->spontaneous()) {
        if (chatLesson || doorLesson->isVisible()) doorLesson->suspend();
        doorLesson->hide();
    }
    if (questions && !event->spontaneous()) {
        questions->leaveDocument();
        if (questions->isFloating()) questions->hide();
    }
    QWidget::hideEvent(event);
}
void MapEditor::guideDoorPair(int subject, int peer) {
    if (walkingPosition()) return;
    const auto doc = document;
    const auto rev = revision;
    showDoorLesson();
    const auto* d = studio.activeDraft();
    if (!d || doc != document || rev != revision || d->documentId() != doc || d->revision() != rev) return;
    doorLesson->guideConnection(*d, subject, peer);
    refreshDoorLesson();
}
void MapEditor::showTutorPanel() {
    setupQuestions(workspace);
    if (!tutorPanel) {
        tutorPanel = new TutorPanel(questions, studio, [this] {
            TutorContext context;
            context.walking = views.first()->walking;
            const auto* d = studio.activeDraft();
            if (!d || d->documentId() != document || d->revision() != revision) return context;
            context.draft = d;
            if (doorLesson && (chatLesson || doorLesson->isVisible())) context.room = doorLesson->roomProgress();
            QSet<int> ids = regionPoints;
            for (const auto& key : solids) ids.insert(key.first);
            if (ids.isEmpty() && entity >= 0) ids.insert(entity);
            context.selection = ids.values();
            std::sort(context.selection.begin(), context.selection.end());
            return context;
        }, [this](int id) { locateEntity(id, true); });
        tutorPanel->guidePair = [this](int subject, int peer) { guideDoorPair(subject, peer); };
        connect(tutorPanel->findChild<QPushButton*>("tutorGuide"), &QPushButton::clicked,
                this, &MapEditor::showEntityGuide);
        connect(tutorPanel->findChild<QPushButton*>("tutorLesson"), &QPushButton::clicked,
                this, &MapEditor::showDoorLesson);
        connect(tutorPanel->findChild<QPushButton*>("tutorAsk"), &QPushButton::clicked,
                this, &MapEditor::showQuestions);
    }
    questions->displayPage(tutorPanel);
    tutorPanel->sync();
}
void MapEditor::refreshBuildAnswers() {
    if (questions) questions->refreshBuildAnswers();
    if (doorLesson && (doorLesson->course() == LessonCourse::Compile || doorLesson->course() == LessonCourse::FirstMap)) refreshDoorLesson();
}
void MapEditor::setupQuestions(QMainWindow* frame) {
    if (questions) return;
    questions = new AssistantQuestions(frame, [this] {
        QuestionContext state;
        state.catalog = &studio.catalog();
        state.compilerIssues = compilerIssues;
        state.buildEvidence = lessonBuild;
        state.assetEvidence = studio.assetEvidence;
        state.walking = views.first()->walking;
        const auto* draft = studio.activeDraft();
        if (draft && draft->documentId() == document && draft->revision() == revision) {
            state.draft = draft;
            state.selected = selectedEntity();
            state.brushes = solids;
            state.multiple = regionPoints.size() > 1 ||
                (!solids.isEmpty() && (state.selected < 0 || !regionPoints.isEmpty()));
            const bool canLink = linkAction && linkAction->isEnabled() && doorLink && doorLink->validFor(*draft);
            if (tool->currentIndex() == Select && ((propertiesAction && propertiesAction->isEnabled()) || canLink)) {
                state.selectionScene = &scene;
                if (canLink && (draft->firstValue(doorLink->source, "target").trimmed().isEmpty() ||
                                draft->firstValue(doorLink->source, "classname") == "multi_manager"))
                    state.linkPair = {doorLink->source, doorLink->door};
            }
            if (state.multiple) {
                QSet<int> ids;
                for (int id : regionPoints) {
                    ids.insert(id);
                    if (ids.size() > 16) break;
                }
                for (const auto& key : solids) {
                    if (ids.size() > 16) break;
                    ids.insert(key.first);
                }
                state.selection = ids.values();
                std::sort(state.selection.begin(), state.selection.end());
                const bool ordered = canLink && regionPoints.isEmpty() &&
                    draft->firstValue(doorLink->source, "classname") == "func_button" &&
                    draft->firstValue(doorLink->door, "classname") == "func_door" &&
                    std::all_of(solids.cbegin(), solids.cend(), [this](auto key) {
                        return key.first == doorLink->source || key.first == doorLink->door;
                    });
                if (ordered) {
                    const auto old = draft->firstValue(doorLink->source, "target");
                    state.linkHint = "func_button  #" + QString::number(doorLink->source) +
                                     " → func_door  #" + QString::number(doorLink->door) + "\n";
                    if (old.trimmed().isEmpty()) state.linkHint += uiText("按 Ctrl+K 连接按钮和门。");
                    else state.linkHint += "target = " + old.left(64) + "\n" +
                        uiText("按钮已有目标。请先单选按钮检查连接，避免覆盖原值。");
                } else if (state.linkPair.first >= 0) {
                    state.linkHint = uiText("\n%1 → %2 · Ctrl+K 连接").trimmed().arg(
                        draft->firstValue(doorLink->source, "classname"), draft->firstValue(doorLink->door, "classname"));
                } else if (!canLink)
                    state.linkHint = uiText("按 Ctrl+Q 清空选区。") + " " +
                                     uiText("请先单击按钮，再按住 Ctrl 单击门板。");
            }
            if (doorLesson && (chatLesson || doorLesson->isVisible())) {
                state.lesson = doorLesson->currentHint();
                state.room = doorLesson->roomProgress();
                state.course = int(doorLesson->course());
                if (chatLesson) {
                    state.chatProgress = doorLesson->completedSteps();
                    state.beginner = doorLesson->guidingBeginner();
                    if (state.beginner) {
                        const auto target = doorLesson->beginnerTarget();
                        if (target == "topView" || target == "cameraView")
                            state.lessonTool = toolActions->checkedAction();
                        else if (!target.isEmpty())
                            for (auto* action : toolActions->actions())
                                if (action->objectName() == target) state.lessonTool = action;
                    }
                    state.roomPlan = doorLesson->roomPlan();
                    state.progressMaximum = doorLesson->totalSteps();
                    state.paused = doorLesson->paused();
                    state.awaitingFeedback = doorLesson->awaitingFeedback();
                    state.stageReady = doorLesson->stageReady();
                    state.difficulty = doorLesson->difficulty();
                    state.practice = &doorLesson->session();
                    if (state.room) state.readPace = [this] { return doorLesson->paceReport(); };
                    state.readHelp = [this] { return doorLesson->helpText(); };
                    state.readAdvice = [this](bool detailed) { return doorLesson->coachingAdvice(detailed); };
                    if (!goalStages.isEmpty()) {
                        QStringList titles;
                        for (int i = 0; i < goalStages.size(); ++i)
                            titles << MappingGoal::stageTitle(goalStages.at(i), i+1, int(goalStages.size()));
                        state.lesson = titles.at(stageIndex) + "\n" + state.lesson.section('\n', 1);
                        state.stageList = titles.join('\n');
                        if (stageIndex > 0 && !state.walking && !state.paused)
                            state.reviewPlan(*doorLesson, goalStages, titles, stageIndex);
                        if (canStartNextStage()) state.nextCourse = titles.at(stageIndex+1);
                    } else if (doorLesson->canAdvance()) {
                        const auto next = *lessonInfo(doorLesson->course()).next;
                        state.nextCourse = uiText(lessonInfo(next).title.toUtf8().constData());
                    }
                }
                if (!doorLesson->paused() && state.repairStage < 0) state.lessonArticle = lessonInfo(doorLesson->course()).article;
            }
        }
        return state;
    });
    questions->runSelectionAction = [this](AssistantQuestions::SelectionAction action) {
        using Action = AssistantQuestions::SelectionAction;
        switch (action) {
        case Action::Bend: curveButton->click(); break;
        case Action::Extend: extendStrokeButton->click(); break;
        case Action::Properties: propertiesAction->trigger(); break;
        case Action::Link: linkAction->trigger(); break;
        default: break;
        }
    };
    connect(questions->findChild<QPushButton*>("mapEntityGuide"), &QPushButton::clicked,
            this, &MapEditor::showEntityGuide);
    questions->attachTools(workspace->findChild<QToolBar*>("mapToolsBar"));
    questions->checkDrawing = [this](bool repair) { return checkDrawing(repair); };
    if (uiLanguage()=="zh-CN") {
        carveReview = new CarveReview(*this);
        interiorTexture = new InteriorTexture(*this);
        questions->checkInterior = [this](const QString& request) { return interiorTexture->answer(request); };
        questions->checkCarve = [this](const QString& request) { return carveReview->answer(request); };
    }
    questions->guidePair = [this](int subject, int peer) { guideDoorPair(subject, peer); };
    questions->locateIssueEntity = [this](int id) { locateEntity(id, true); };
    questions->attachFixEditor(this, [this] { if (properties) properties(); }, [this]() -> QWidget* {
        for (auto* view : workspace->allViews())
            if (view->isVisible() && view->property("viewMode").toInt() == Top) return view;
        return nullptr;
    });
    questions->startGoal = [this](MappingGoal goal) {
        auto stages = goal.following;
        if (!stages.isEmpty()) stages.prepend(goal.course);
        beginChatLesson(goal.course, goal.roomSteps, stages);
    };
    questions->startCourse = [this](LessonCourse course) { beginChatLesson(course); };
    auto* back = new QShortcut(QKeySequence(Qt::Key_Escape), questions->findChild<QLineEdit*>("questionInput"));
    back->setContext(Qt::WidgetShortcut);
    connect(back, &QShortcut::activated, this, [this] {
        if (carveReview) carveReview->cancel();
        if (interiorTexture) interiorTexture->cancel();
        if (auto* view = workspace->activeView(); view && view->isVisible()) {
            if (questions->isFloating()) view->window()->activateWindow();
            view->setFocus(Qt::ShortcutFocusReason);
        }
    });
    questions->controlCourse = [this](LessonControl control) {
        if (!chatLesson) return;
        switch (control) {
        case LessonControl::End: endChatLesson(); break;
        case LessonControl::Pause: doorLesson->setPaused(true); break;
        case LessonControl::Resume: doorLesson->setPaused(false); break;
        case LessonControl::Moved: doorLesson->reportMovement(true); break;
        case LessonControl::Still: doorLesson->reportMovement(false); break;
        case LessonControl::Hint:
        case LessonControl::HideHint:
            if (control == LessonControl::Hint) doorLesson->showHint();
            else doorLesson->hideHint();
            refreshDoorLesson();
            break;
        case LessonControl::ReturnToStep:
        case LessonControl::NextIssue:
        case LessonControl::PreviousIssue:
            doorLesson->cycleIssue(control == LessonControl::ReturnToStep ? 0 : control == LessonControl::NextIssue ? 1 : -1);
            refreshDoorLesson();
            break;
        case LessonControl::Repair: {
            const auto* draft = studio.activeDraft();
            if (goalStages.isEmpty() || !draft || draft->documentId() != document || draft->revision() != revision ||
                doorLesson->paused() || views.first()->walking) break;
            const int target = doorLesson->reviewStages(*draft,stageIndex).first;
            if (target >= 0) beginChatLesson(goalStages.at(target), 0, goalStages, target);
            break;
        }
        case LessonControl::Next:
            if (goalStages.isEmpty()) doorLesson->advance();
            else {
                refreshDoorLesson();
                if (canStartNextStage())
                    beginChatLesson(goalStages.at(stageIndex+1), 0, goalStages, stageIndex+1);
            }
            break;
        }
    };
    connect(questions->toggleViewAction(), &QAction::triggered, this, [this](bool visible) {
        if (!visible) endChatLesson();
    });
    const auto bindTool = [this](const char* id, const char* button, const char* label, auto show) {
        auto* action = new QAction(uiText(label), this);
        action->setObjectName(id);
        connect(action, &QAction::triggered, this, show);
        connect(questions->findChild<QPushButton*>(button), &QPushButton::clicked, action, &QAction::trigger);
    };
    bindTool("openDoorLesson", "mapLesson", "互动跟练…", &MapEditor::showDoorLesson);
    questions->openSelectionCheck = [this] {
        showTutorPanel();
        tutorPanel->inspectSelection();
    };
    bindTool("openTutorPanel", "mapIssues", "检查问题", &MapEditor::showTutorPanel);
    frame->addDockWidget(Qt::RightDockWidgetArea, questions);
    frame->resizeDocks({questions}, {320}, Qt::Horizontal);
}
void MapEditor::showQuestions() {
    setupQuestions(workspace);
    questions->displayPage(questions->mainPage());
    questions->sync();
    questions->window()->activateWindow();
    questions->setFocus(Qt::OtherFocusReason);
}
void MapEditor::ensureDoorLesson() {
    if (toolPractice) toolPractice->end();
    if (!doorLesson) {
        std::function<void()> practice, room;
        if (openPractice) {
            practice = [this] { openPractice(doorLesson->course(), false, false); };
            room = [this] { openPractice(LessonCourse::Door, true, false); };
        }
        doorLesson = new DoorLesson(this, [this] { refreshDoorLesson(); }, practice, room);
        doorLesson->cameraView = [this]() -> QWidget* {
            for (auto* view : workspace->allViews())
                if (view->isVisible() && static_cast<MapViewport*>(view)->projection() == Perspective) return view;
            return nullptr;
        };
        doorLesson->topView = [this]() -> QWidget* {
            for (auto* view : workspace->allViews())
                if (view->isVisible() && view->property("viewMode").toInt() == Top) return view;
            return nullptr;
        };
        doorLesson->locate = [this](const QUuid& doc, quint64 rev, int id) {
            const auto* d = studio.activeDraft();
            if (d && doc == document && rev == revision && d->documentId() == doc && d->revision() == rev &&
                d->rowOfEntity(id) >= 0 && !walkingPosition()) locateEntity(id, true);
        };
        connect(doorLesson->findChild<QPushButton*>("lessonQuestions"), &QPushButton::clicked, this, [this] {
            showQuestions();
            questions->ask(uiText("下一步怎么做？"));
        });
    }
}
unsigned MapEditor::currentRoomPlan() const {
    return doorLesson && chatLesson ? doorLesson->roomPlan() : 0;
}
QList<LessonCourse> MapEditor::remainingStages() const {
    return chatLesson && !goalStages.isEmpty() ? goalStages.mid(stageIndex) : QList<LessonCourse>{};
}
bool MapEditor::canStartNextStage() const {
    const auto* draft = studio.activeDraft();
    return chatLesson && stageIndex+1 < goalStages.size() && doorLesson->course() == goalStages.at(stageIndex) &&
           draft && draft->documentId() == document && draft->revision() == revision &&
           !views.first()->walking && doorLesson->stageReady() &&
           doorLesson->reviewStages(*draft,stageIndex).first < 0;
}
void MapEditor::beginChatLesson(LessonCourse course, unsigned plan, QList<LessonCourse> stages, int index) {
    ensureDoorLesson();
    if (index < 0) doorLesson->clearStages();
    else doorLesson->saveStage(stageIndex, *studio.activeDraft());
    goalStages = std::move(stages);
    stageIndex = std::max(0,index);
    // Both presentations use the same evaluator. Only the right pane is visible here.
    doorLesson->hide();
    if (!chatLesson || doorLesson->course() != course) doorLesson->reset();
    chatLesson = true;
    doorLesson->selectCourse(course);
    doorLesson->setPaused(false);
    refreshDoorLesson();
    if (index >= 0) {
        doorLesson->restoreStage(index);
        refreshDoorLesson();
    } else if (course == LessonCourse::FirstMap && doorLesson->roomPlan() != plan) {
        doorLesson->setRoomPlan(plan);
        refreshDoorLesson();
    }
}
void MapEditor::endChatLesson() {
    if (!chatLesson) return;
    chatLesson = false;
    goalStages.clear();
    doorLesson->clearStages();
    doorLesson->reset();
}
void MapEditor::showDoorLesson() {
    if (entityGuide) entityGuide->hide();
    ensureDoorLesson();
    chatLesson = false;
    goalStages.clear();
    doorLesson->clearStages();
    doorLesson->show();
    refreshDoorLesson();
    doorLesson->raise();
}
void MapEditor::openLessonPractice() {
    if (chatLesson && doorLesson && openPractice) openPractice(doorLesson->course(), false, true);
}
void MapEditor::prepareBeginnerViews() {
    workspace->showFourViews();
    workspace->mapWindow()->showMaximized();
    for (const auto* id : {"mapToolsBar", "viewToolsBar"})
        if (auto* bar = workspace->findChild<QToolBar*>(id)) bar->show();
    if (auto* textures = workspace->findChild<QDockWidget*>("mapTextureDock")) {
        textures->show();
        textures->raise();
    }
    propertiesDock->show();
    propertiesDock->raise();
}

QPoint MapEditor::practicePixel(QWidget* pane, QVector3D world) const {
    return static_cast<MapViewport*>(pane)->gridPixel(world);
}

void MapEditor::fitPracticeViews() {
    if (views[0]->projection() != Perspective) views[0]->setMode(Perspective);
    if (views[1]->projection() != Top) views[1]->setMode(Top);
    frame();
    for (auto* pane : workspace->allViews()) {
        auto* view = static_cast<MapViewport*>(pane);
        if (view->projection() == Top)
            view->scale = std::min(view->width(), view->height()) / 420.f;
    }
    updateViews();
}

void MapEditor::startToolPractice() {
    if (toolPractice) return;
    showQuestions();
    toolPractice = new ToolPractice(*this);
}

void MapEditor::startBeginnerPractice(unsigned plan) {
    prepareBeginnerViews();
    frame();
    startPractice(LessonCourse::FirstMap, false, true, plan);
    // F9 often sits in the toolbar overflow. Share its action with a visible lesson button.
    auto* build = new QToolButton;
    build->setObjectName("beginnerBuild");
    build->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    build->setDefaultAction(parentWidget()->findChild<QAction*>("compileEditorDraft"));
    build->setText(uiText("查看编译设置…"));
    build->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    build->setMinimumHeight(30);
    build->hide();
    static_cast<QVBoxLayout*>(questions->mainPage()->layout())->insertWidget(0, build);
    doorLesson->startBeginnerGuide(build);
    if (auto* view = doorLesson->topView()) view->setFocus(Qt::OtherFocusReason);
    refreshDoorLesson();
    QTimer::singleShot(0, this, [this] {
        if (!doorLesson || !doorLesson->guidingBeginner()) return;
        for (auto* pane : workspace->allViews()) {
            auto* view = static_cast<MapViewport*>(pane);
            if (view->projection() == Top)
                view->scale = std::clamp(std::min(view->width() - 48, view->height() - 96) / 256.f, 0.12f, 2.f);
        }
        updateViews();
    });
}
void MapEditor::startPractice(LessonCourse course, bool room, bool inChat, unsigned plan, QList<LessonCourse> stages) {
    if (room) practiceRoom = document;
    if (inChat) {
        showQuestions();
        beginChatLesson(course, plan, std::move(stages));
        return;
    }
    showDoorLesson();
    doorLesson->selectCourse(course);
}
void MapEditor::reportLessonResult(guidance::Action action, const QUuid& source, quint64 before,
                                   const QString& error, FaceKey face) {
    if (!doorLesson || (!chatLesson && !doorLesson->isVisible()) || doorLesson->paused()) return;
    const auto* draft = studio.activeDraft();
    if (!draft || draft->documentId() != source || document != source || revision != draft->revision()) return;
    if (action == guidance::Action::Paint && doorLesson->course() != LessonCourse::Texture &&
        doorLesson->course() != LessonCourse::FirstMap) return;
    doorLesson->finish(*draft, action, before, error, face);
    if (!error.isEmpty() || action == guidance::Action::Paint) refreshDoorLesson();
}
void MapEditor::refreshDoorLesson() {
    if (questions && questions->isVisible() && (!doorLesson || !doorLesson->isVisible()) &&
        (!tutorPanel || !tutorPanel->isVisible())) {
        for (auto* view : views) if (view->queueCoachRefresh()) return;
    }
    const auto afterLesson = qScopeGuard([this] {
        if (tutorPanel && tutorPanel->isVisible()) tutorPanel->sync();
        if (questions && questions->isVisible()) questions->sync();
    });
    if (!doorLesson || (!chatLesson && !doorLesson->isVisible())) return;
    const auto* draft = studio.activeDraft();
    if (!draft || draft->documentId() != document || draft->revision() != revision) return;
    const int id = selectedEntity();
    DoorLessonInput input;
    auto& frame = input.frame;
    frame.materialRevision = lessonMaterialRevision;
    frame.view = int(workspace->allViews().indexOf(workspace->activeView()));
    frame.tool = tool->currentIndex();
    frame.primitive = primitive->currentIndex();
    frame.brushClass = brushClass->currentIndex();
    frame.pointClass = pointClass->currentIndex();
    frame.solid = brush;
    frame.points = regionPoints.size();
    // Only two explicit selection batches can prove reverse order. A box selection cannot.
    if (!doorLink && regionPoints.isEmpty() && selectionBatches.size() == 2) {
        auto owner = [](const BrushKeys& batch) {
            if (batch.isEmpty()) return -1;
            const int id = batch.cbegin()->first;
            return std::all_of(batch.cbegin(), batch.cend(), [id](auto key) { return key.first == id; }) ? id : -1;
        };
        frame.first = owner(selectionBatches.first());
        frame.second = owner(selectionBatches.last());
    }
    input.selected = id;
    input.clearingAfterEdit = clearingAfterEdit;
    input.brushes = solids.size();
    input.mixed = regionPoints.size() > 1 || (!solids.isEmpty() && (id < 0 || !regionPoints.isEmpty()));
    input.selecting = tool->currentIndex() == Select;
    input.drawing = tool->currentIndex() == Box;
    input.thickness = thickness->value();
    input.viewHeight = center.z();
    input.block = primitive->currentIndex() >= 0 && primitive->currentData().toInt() == int(BrushPrimitive::Block);
    input.preview = pendingPrimitiveAxis && boundsPreview && boundsPreview->high != boundsPreview->low;
    input.brushClass = brushClass->currentText();
    input.canBind = bindAction->isEnabled();
    input.canLink = linkAction->isEnabled();
    input.walking = views.first()->walking;
    input.practiceRoom = practiceRoom == document;
    input.placingPoint = tool->currentIndex() == PointEntity;
    input.pointClass = pointClass->currentText();
    const auto kind = doorLesson->course();
    const bool firstMap = kind == LessonCourse::FirstMap;
    if (firstMap) {
        for (auto name : {"info_player_start", "info_player_deathmatch"}) {
            if (pointClass->findText(name, Qt::MatchFixedString) < 0) continue;
            input.spawnClass = name;
            break;
        }
    }
    if ((firstMap || kind == LessonCourse::Compile) && lessonBuild) input.build = lessonBuild->state(*draft);
    if (firstMap || kind == LessonCourse::Room || kind == LessonCourse::Texture) {
        input.hasBrushes = !scene.brushes.isEmpty();
        input.canHollow = hollowAction && hollowAction->isEnabled();
        input.painting = tool->currentIndex() == FacePaint;
        input.material = material->text().trimmed();
        if (doorLesson->guidingBeginner() && materials->find(input.material) < 0)
            input.material.clear();
    }
    if (firstMap || kind == LessonCourse::Light || kind == LessonCourse::Brightness)
        input.lightAvailable = pointClass->findText("light", Qt::MatchFixedString) >= 0;
    if (input.walking) input.useKey = WalkControls::names(walkControls.keys[WalkControls::Use]);
    if (doorLink && regionPoints.isEmpty() && std::all_of(solids.cbegin(), solids.cend(), [this](auto key) {
            return key.first == doorLink->source || key.first == doorLink->door;
        }))
        input.link = doorLink;
    doorLesson->present(*draft, input);
}
void MapEditor::showEntityGuide() {
    if (!entityGuide) {
        entityGuide = new EntityGuide(this);
        connect(entityGuide->findChild<QPushButton*>("guideQuestions"), &QPushButton::clicked, this, [this] {
            showQuestions();
            const auto key = entityGuide->currentClass();
            questions->ask(key.isEmpty() ? uiText("这个实体是什么？") : key);
        });
        connect(entityGuide->findChild<QPushButton*>("guideDoorLesson"), &QPushButton::clicked,
                this, &MapEditor::showDoorLesson);
    }
    entityGuide->show();
    refreshEntityGuide(true);
    entityGuide->raise();
    entityGuide->activateWindow();
}
void MapEditor::refreshEntityGuide(bool rebuild) {
    if (rebuild && tutorPanel && tutorPanel->isVisible()) tutorPanel->sync(true);
    if (!entityGuide || !entityGuide->isVisible())
        return;
    const auto* draft = studio.activeDraft();
    const int id = selectedEntity();
    const bool multiple = regionPoints.size() > 1 || (!solids.isEmpty() && (id < 0 || !regionPoints.isEmpty()));
    entityGuide->present(studio.catalog(), draft && draft->documentId() == document ? draft : nullptr,
                         id, multiple, rebuild);
}
int MapEditor::propertyEntity() const {
    if (regionPoints.size() > 1 || (!regionPoints.isEmpty() && !solids.isEmpty())) return -1;
    return selectedEntity();
}
int MapEditor::selectedEntity() const {
    if (solids.isEmpty())
        return entity;
    const int owner = solids.cbegin()->first;
    const auto* movement = static_cast<SelectionWatcher*>(pendingSelection.data());
    if ((selectionRefresh && selectionRefresh->world) || (movement && movement->moveWorld && movement->preview)) return owner;
    for (const auto& key : solids)
        if (key.first != owner)
            return -1;
    return owner;
}
void MapEditor::connectSelectedEntities() {
    auto* d = studio.activeDraft();
    if (!d || !doorLink || !linkAction->isEnabled() || d->documentId() != document)
        return;
    const QString sourceClass = d->firstValue(doorLink->source, "classname");
    const auto connection = *doorLink;
    const auto version = revision;
    const auto source = document;
    std::optional<QString> delay;
    if (sourceClass == "multi_manager") {
        const auto docId = document;
        const auto name = d->firstValue(connection.door, "targetname");
        QString current = "0";
        for (const auto& output : managerOutputs(*d, connection.source)) {
            if (output.target == name) {
                current = output.delay;
                break;
            }
        }
        QInputDialog dialog(this);
        dialog.setObjectName("managerDoorDelay");
        dialog.setWindowTitle(uiText("设置管理器输出延迟"));
        dialog.setLabelText(uiText("管理器启动多少秒后触发「%1」？")
                                .arg(name.isEmpty() ? d->firstValue(connection.door, "classname") : name));
        dialog.setTextValue(current);
        if (dialog.exec() != QDialog::Accepted)
            return;
        d = studio.activeDraft();
        if (!d || d->documentId() != docId || d->revision() != version) {
            hint->setText(uiText("草稿已更改，请重新选择管理器和目标实体。"));
            return;
        }
        delay = dialog.textValue().trimmed();
    }
    const auto result = connection.apply(*d, version, delay);
    if (!result) {
        hint->setText(result.error().message);
        reportLessonResult(guidance::Action::Link, source, version, result.error().code);
        return;
    }
    if (delay) {
        if (version != d->revision())
            studio.refreshDraft();
        setSelection({}, connection.source);
        hint->setText(uiText("管理器启动 %2 秒后触发「%1」。点下一个目标，再按 Ctrl+K。").arg(result.value(), *delay));
        return;
    }
    if (revision == d->revision()) {
        reportLessonResult(guidance::Action::Link, source, version);
        hint->setText(uiText("已连接到「%1」。").arg(result.value()));
        return;
    }
    const auto keys = solids;
    const auto link = doorLink;
    const int point = keys.isEmpty() ? entity : -1;
    studio.refreshDraft();
    setSelection(keys, point, link);
    reportLessonResult(guidance::Action::Link, source, version);
    hint->setText(uiText("%1 已连接到「%2」。Ctrl+Z 可还原。").arg(sourceClass, result.value()));
}
void MapEditor::editTriggerSetting() {
    auto* d = studio.activeDraft();
    const int id = selectedEntity();
    if (!d)
        return;
    const auto type = d->firstValue(id, "classname");
    if (type != "trigger_counter" && type != "trigger_auto")
        return;
    const auto version = d->revision();
    const auto docId = d->documentId();
    bool accepted = false;
    QString delay;
    int count = 0;
    if (type == "trigger_auto") {
        auto previous = d->firstValue(id, "delay");
        delay = QInputDialog::getText(this, uiText("设置进图延迟"), uiText("进入 F5 预览后等待多少秒触发目标？"),
                                      QLineEdit::Normal, previous.isEmpty() ? "0" : previous, &accepted).trimmed();
    } else {
        const int previous = triggerCounterCount(d->firstValue(id, "count"));
        count = QInputDialog::getInt(this, uiText("设置触发次数"), uiText("收到多少次触发后开门？"),
                                     previous > 0 ? previous : defaultCounterCount, 1,
                                     std::numeric_limits<int>::max(), 1, &accepted);
    }
    if (!accepted)
        return;
    d = studio.activeDraft();
    if (!d || d->documentId() != docId || d->revision() != version) {
        hint->setText(uiText("草稿已更改，请重新选择触发器。"));
        return;
    }
    const auto result = type == "trigger_auto" ? setTriggerAutoDelay(*d, version, id, delay)
                                               : setTriggerCounterCount(*d, version, id, count);
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    if (result.value()) {
        studio.refreshDraft();
        choose(id, -1);
    }
    hint->setText(type == "trigger_auto" ? uiText("进入 F5 预览后 %1 秒触发目标。").arg(delay)
                                        : uiText("计数器将在第 %1 次触发时开门。").arg(count));
}
void MapEditor::convertSelection(bool world) {
    auto* d = studio.activeDraft();
    if (!d || solids.isEmpty() || document != d->documentId() || revision != d->revision())
        return;
    const auto before = revision;
    const auto source = document;
    auto result = runBrushEdit(uiText("正在转换固体…"), [keys = solids, dest = world ? QString("worldspawn") : brushClass->currentText()](MapDraft& target) {
        return target.convertBrushes(keys, dest);
    });
    if (!result) {
        hint->setText(result.error().message);
        if (!world) reportLessonResult(guidance::Action::Bind, source, before, result.error().code);
        return;
    }
    setSelection(result.value());
    if (!world) reportLessonResult(guidance::Action::Bind, source, before);
    hint->setText(world ? uiText("已将选区移回地图固体。Ctrl+Z 可还原。")
                        : uiText("已将 %1 块固体绑定到同一个 %2。Ctrl+Z 可还原。")
                              .arg(solids.size()).arg(brushClass->currentText()));
}
void MapEditor::finishPath() {
    if (pathNodes.size() < 2) {
        hint->setText(uiText("至少需要两个路径点。"));
        return;
    }
    auto* d = studio.activeDraft();
    if (!d)
        return;
    QSet<QString> occupied;
    for (int row = 0; row < d->document().entities().size(); ++row)
        for (const auto& pair : d->document().entities()[row].pairs)
            occupied.insert(d->display(pair.value).toCaseFolded());
    QStringList names;
    for (int n = 1; names.size() < pathNodes.size(); ++n) {
        auto name = QString("path_%1").arg(n);
        if (!occupied.contains(name))
            names << name;
    }
    QList<PointFields> fields;
    for (int i = 0; i < names.size(); ++i) {
        PointFields node{
            {"classname", "path_corner"}, {"targetname", names[i]}, {"origin", position(pathNodes[i])}};
        if (i + 1 < names.size())
            node.append({"target", names[i + 1]});
        fields.append(node);
    }
    auto result = d->createPoints(d->revision(), fields);
    if (!result) {
        hint->setText(result.error().message);
        return;
    }
    studio.refreshDraft();
    choose(result.value().first(), -1);
    if (toolPractice && names.size() >= 2) toolPractice->passed(Path);
    hint->setText(uiText("已创建 %1 个相连的路径点。").arg(names.size()));
}
} // namespace gams
