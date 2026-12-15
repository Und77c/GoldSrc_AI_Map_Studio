#pragma once
#include "core/map_core/draft.h"
#include <QPolygonF>
#include <QPointer>
#include <QWidget>
#include <functional>
#include <optional>

namespace gams {
// Indices only, scoped to the current draft revision. A negative face means the whole brush.
struct LessonTarget {
    int entity = -1;
    FaceKey surface{-1, -1, -1};
    bool dragRoom{};
    std::optional<QPointF> placement;
    bool operator==(const LessonTarget&) const = default;
};

void drawLessonTarget(QPainter&, const QRect&, const LessonTarget&, const QRectF& bounds,
                      const std::optional<QPointF>& point, const QPolygonF& face);

// The marker lives on the target widget, so it follows docking, scrolling and DPI changes.
class LessonFocus final : public QObject {
  public:
    LessonFocus(QWidget* editor, QObject* owner, const std::function<void()>& refresh);
    ~LessonFocus() override;
    void point(QWidget* target, LessonTarget mark);
    LessonTarget highlighted(const QWidget* view) const;
    void clear();
    QWidget* control(const QString& id) const;
    QString keys(QString text) const;
  private:
    bool eventFilter(QObject*, QEvent*) override;
    void updateMarker();
    QWidget* editor;
    QPointer<QWidget> marker;
    QHash<QString, QPointer<QAction>> actions;
    QPointer<QAction> properties;
    bool blocked{};
    LessonTarget current;
};
} // namespace gams
