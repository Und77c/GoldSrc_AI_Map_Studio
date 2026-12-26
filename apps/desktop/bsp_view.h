#pragma once
#include "bsp_transfer.h"
#include "editor_render.h"
#include "walk_gpu.h"
#include "viewport_activity.h"
#include <QCache>
#include <QElapsedTimer>
#include <QLabel>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <functional>

namespace gams {
struct BspAssets;
class ViewProfiler;
class BspView final : public QWidget {
  public:
    explicit BspView(const BspSource& source, QWidget* parent);
    const BspCells& solids() const { return cells; }
    const BrushScene& source() const { return scene; }
    const BspTextures& materials() const { return textures; }
    void setMaterials(BspTextures next);
    void setTextured(bool enabled);
    void setPvs(bool enabled);
    bool hasPvs() const { return visibility.available(); }
    int pvsRejected() const { return !usePvs || faceMask.isEmpty() ? -1 : int(faceMask.count(false)); }
    void setAssets(std::shared_ptr<BspAssets> next);
    const BspAssets* assets() const { return resources.get(); }
    void setTriggersVisible(bool enabled);
    void select(int row) { select(row,{row}); }
    void select(int row, const QSet<int>& selected);
    void setTargetLinksVisible(bool enabled);
    const TargetLinks& targetLinks() const { return links; }
    bool locate(int row);
    void setLabelsVisible(bool enabled);
    static constexpr int defaultLabelDistance = 512;
    void setLabelDistance(int units);
    QRect labelRect(int row) const;
    std::function<void(const EditorCamera&, const QString&)> status;
    void setFreeFlight(bool enabled);
    static constexpr int defaultFlightSpeed = 320, minFlightSpeed = 16, maxFlightSpeed = 4096;
    void setFlightSpeed(int unitsPerSecond);
    bool flying() const { return flight; }
    quint64 renderedFrames() const { return frames; }
    const EditorCamera& currentCamera() const { return camera; }
    std::function<void(int, bool)> picked;
    std::function<void(int, QPoint)> entityMenu;
    std::function<void()> flightStarted;

  private:
    void paintEvent(QPaintEvent*) override;
    void hideEvent(QHideEvent*) override;
    void moveEvent(QMoveEvent*) override;
    bool directPresent{};
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void stopMoving();
    void advance();
    struct Marker {
        QVector3D position;
        float diameter{};
        QString classname;
        bool trigger{}, boundsOnly{};
        QString target, caption;
        int captionWidth{};
        qsizetype brushIndex{-1};
    };
    QHash<int, Marker> markers;
    QJsonArray records;
    TargetLinks links;
    QSet<int> linkSelection;
    bool showLinks{true};
    void buildLinks();
    void refreshLinks();
    QHash<int, QRect> labelRects;
    QCache<quint64, QImage> labelImages{4 * 1024 * 1024};
    QFont labelFont;
    qreal labelScale{};
    bool showLabels{true}, showTriggers{true};
    float labelDistance{defaultLabelDistance};
    std::shared_ptr<BspAssets> resources;
    QTimer animation;
    ViewportActivity activity;
    void configureAnimation();
    QElapsedTimer animationClock;
    void drawTriggers(QPainter& painter);
    QHash<int, QPolygonF> fallbackHits;
    struct Candidate {
        int row;
        QPointF pixel;
        float depth;
        bool linked{}, occluded{};
    };
    void drawHiddenEndpoint(QPainter& painter, const Candidate& item, QColor color);
    QList<Candidate> nearbyLabels() const;
    void drawLabels(QPainter& painter, QList<Candidate>& visible, const QImage& pointIds);
    bool hasTriggers{};
    QVector3D triggerLow,triggerHigh;
    int hitEntity(QPoint pixel) const;
    BspCells cells;
    BrushScene scene;
    BspViewVisibility visibility;
    bool usePvs{};
    ViewProfiler* profiler{};
    struct LeafView { BrushScene scene; QBitArray mask; };
    // Retain the hot portal pair, plus a bounded LRU of older VIS results.
    mutable QCache<int,LeafView> recentLeaves{8*1024*1024};
    mutable int visBuilds{};
    mutable int cachedLeaf{-2}, previousLeaf{-2};
    mutable BrushScene previousScene;
    mutable QBitArray previousMask;
    mutable BrushScene filtered;
    mutable QBitArray faceMask;
    const BrushScene& visibleScene() const;
    BspTextures textures;
    QHash<QString, QImage> emptyTextures;
    const QHash<QString, QImage>& images() const { return textured ? textures.images : emptyTextures; }
    WalkGpu gpu{BrushApi::Vulkan};
    EditorCamera camera;
    QTimer timer;
    QElapsedTimer clock;
    QSet<int> keys;
    QVector3D center, home;
    float extent{256}, distance{120};
    int current{-1};
    int flightSpeed{defaultFlightSpeed};
    QPoint last;
    bool rightClickPending{};
    bool flight{}, textured{true};
    quint64 frames{};
};

class BspFrameRate final : public QLabel {
  public:
    explicit BspFrameRate(QWidget* parent);
    void track(BspView* view);

  private:
    bool eventFilter(QObject*, QEvent*) override;
    void alignInMenu();
    QPointer<BspView> source;
    QTimer sample;
    QElapsedTimer elapsed;
    quint64 previous{};
};
} // namespace gams
