#include "lesson_focus.h"
#include "door_lesson.h"
#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QPainter>
#include <QScrollArea>
#include <QTimer>
#include <QToolBar>
#include <cmath>

namespace gams {
const QList<LessonInfo>& lessonList() {
    static const auto list = [] {
        QFile file(":/guidance/courses.json");
        if (!file.open(QIODevice::ReadOnly)) qFatal("Missing built-in lessons");
        const auto root = QJsonDocument::fromJson(file.readAll()).object();
        const QStringList ids{"door", "block", "bind", "light", "room", "texture", "brightness", "compile", "first_map"};
        const auto entries = root.value("courses").toArray();
        if (root.value("version").toInt() != 1 || entries.size() != ids.size())
            qFatal("Unsupported built-in lesson catalog");
        QList<LessonInfo> result;
        for (const auto& entry : entries) {
            const auto obj = entry.toObject();
            const int index = int(result.size());
            if (obj["id"].toString() != ids[index]) qFatal("Invalid built-in lesson order");
            LessonInfo info{LessonCourse(index), obj["title"].toString(), obj["article"].toString(),
                            obj["practice"].toString(), {}, {}, ids[index]};
            const auto next = ids.indexOf(obj["next"].toString());
            if (next >= 0) info.next = LessonCourse(next);
            for (const auto& item : obj["anchors"].toArray()) info.anchors << item.toString();
            result.append(info);
        }
        return result;
    }();
    return list;
}

const LessonInfo& lessonInfo(LessonCourse course) {
    return lessonList().at(int(course));
}

namespace {
class Marker final : public QWidget {
  public:
    explicit Marker(QWidget* target) : QWidget(target) {
        setObjectName("lessonHighlight");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto bounds = QRectF(rect()).adjusted(2, 2, -2, -2);
        p.setPen(QPen(QColor("#063d69"), 4));
        p.drawRoundedRect(bounds, 4, 4);
        p.setPen(QPen(QColor("#48d9ff"), 2));
        p.drawRoundedRect(bounds, 4, 4);
    }
};
}

LessonFocus::LessonFocus(QWidget* host, QObject* owner, const std::function<void()>& refresh)
    : QObject(owner), editor(host) {
    auto watch = [this, refresh](QAction* action) {
        connect(action, &QAction::changed, this, [this, action, refresh, key = action->shortcut()]() mutable {
            if (key == action->shortcut()) return;
            key = action->shortcut();
            QTimer::singleShot(0, this, refresh);
        });
    };
    for (const auto* bar : editor->findChildren<QToolBar*>()) {
        for (auto* a : bar->actions()) {
            const auto id = a->objectName();
            if (id != "blockTool" && id != "selectTool" && id != "pointTool" &&
                id != "facePaintTool" && id != "hollowBrush" && id != "bindBrushSelection" && id != "connectEntities") continue;
            actions.insert(a->objectName(), a);
            watch(a);
        }
    }
    // The shared MDI area can contain other documents' top views. The menu action
    // belongs to the window whose central widget is this editor.
    if (auto* frame = qobject_cast<QMainWindow*>(editor->parentWidget())) {
        for (const auto* id : {"clearMapSelection", "chooseEditorMaterial", "compileEditorDraft"}) {
            if (auto* action = frame->findChild<QAction*>(id)) {
                actions.insert(action->objectName(), action);
                watch(action);
            }
        }
    }
    if (auto* dock = editor->findChild<QDockWidget*>("mapPropertiesDock")) {
        properties = dock->toggleViewAction();
        watch(properties);
    }
}
LessonFocus::~LessonFocus() { clear(); }

QWidget* LessonFocus::control(const QString& id) const {
    if (id.isEmpty()) return nullptr;
    if (id == "hollowBrush") {
        auto* button = editor->findChild<QWidget*>("hollowBrushButton");
        if (button && button->isVisible()) return button;
    }
    if (const auto a = actions.value(id)) {
        for (auto* obj : a->associatedObjects())
            if (auto* bar = qobject_cast<QToolBar*>(obj); bar && (editor->isAncestorOf(bar) || bar->parentWidget() == editor->parentWidget()))
                if (auto* button = bar->widgetForAction(a)) return button;
        return nullptr;
    }
    return editor->findChild<QWidget*>(id);
}

QString LessonFocus::keys(QString text) const {
    // These hints each name one command. A remapped key must not be substituted twice.
    bool replaced = false;
    const auto substitute = [&](const char* original, QAction* action) {
        if (replaced || !action || !text.contains(original)) return;
        auto label = action->shortcut().toString(QKeySequence::NativeText);
        if (label.isEmpty()) label = action->text().remove('&');
        if (!label.isEmpty()) {
            text.replace(original, label);
            replaced = true;
        }
    };
    substitute("Shift+B", actions.value("blockTool"));
    substitute("Shift+S", actions.value("selectTool"));
    substitute("Shift+E", actions.value("pointTool"));
    substitute("Shift+A", actions.value("facePaintTool"));
    substitute("Shift+T", actions.value("chooseEditorMaterial"));
    substitute("Ctrl+H", actions.value("hollowBrush"));
    substitute("F9", actions.value("compileEditorDraft"));
    substitute("Ctrl+T", actions.value("bindBrushSelection"));
    substitute("Ctrl+K", actions.value("connectEntities"));
    substitute("Ctrl+Q", actions.value("clearMapSelection"));
    substitute("F6", properties);
    return text;
}

void drawLessonTarget(QPainter& p, const QRect& view, const LessonTarget& target, const QRectF& bounds,
                      const std::optional<QPointF>& point, const QPolygonF& face) {
    const QColor cyan("#48d9ff"), amber("#ffae52"), ink("#10202b");
    p.save();
    p.setBrush(Qt::NoBrush);
    if (target.dragRoom && !bounds.isEmpty()) {
        // Keep both handles reachable at high zoom and on smaller screens.
        const auto box = bounds.intersected(QRectF(view).adjusted(18, 18, -18, -18));
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(cyan, 2, Qt::DashLine));
        p.setBrush(QColor(72,217,255,26));
        p.drawRect(box);
        int n = 1;
        for (const auto corner : {box.topLeft(), box.bottomRight()}) {
            p.setPen(QPen(ink, 2));
            p.setBrush(cyan);
            p.drawEllipse(corner, 11, 11);
            p.drawText(QRectF(corner - QPointF(11,11), QSizeF(22,22)), Qt::AlignCenter, QString::number(n++));
        }
    } else if (!bounds.isEmpty()) {
        const bool blocker = target.surface[1] >= 0;
        p.setPen(QPen(blocker ? amber : cyan, 2, Qt::DashLine));
        const int pad = blocker ? 1 : 6;
        p.drawRoundedRect(bounds.adjusted(-pad,-pad,pad,pad), 4, 4);
    }
    if (!face.isEmpty()) {
        // Vertical faces collapse to a line in the top view. Trace the actual edges in both cases.
        p.setPen(QPen(ink, 5));
        p.drawPolygon(face);
        p.setPen(QPen(cyan, 3));
        p.setBrush(QColor(72,217,255,42));
        p.drawPolygon(face);
    }
    if (point && std::isfinite(point->x()) && std::isfinite(point->y()) &&
        view.width() >= 80 && view.height() >= 64) {
        const QRectF safe = QRectF(view).adjusted(18,18,-18,-18);
        auto center = *point;
        if (QRectF(view).contains(center)) {
            p.setPen(QPen(ink, 5));
            p.drawEllipse(center, 12, 12);
            p.setPen(QPen(cyan, 3));
            p.drawEllipse(center, 12, 12);
        } else {
            // Clip the ray to the inset viewport, keeping the direction at any aspect ratio.
            const auto ray = center - safe.center();
            center = safe.center() + ray / std::max(std::abs(ray.x()) * 2 / safe.width(),
                                                    std::abs(ray.y()) * 2 / safe.height());
            const auto direction = ray / std::hypot(ray.x(), ray.y());
            const QPointF normal(-direction.y(), direction.x());
            p.setPen(QPen(ink, 2));
            p.setBrush(cyan);
            p.drawPolygon(QPolygonF{center + direction * 11, center - direction * 8 + normal * 8,
                                   center - direction * 8 - normal * 8});
        }
        if (target.placement) {
            p.restore();
            return;
        }
        const auto name = "#" + QString::number(target.entity);
        const QSizeF size(p.fontMetrics().horizontalAdvance(name) + 12, p.fontMetrics().height() + 4);
        const auto x = center.x() + 16 + size.width() < view.right() ? center.x() + 16 : center.x() - 16 - size.width();
        const auto y = qBound(view.top() + 3., center.y() - size.height() / 2,
                              qMax(view.top() + 3., view.bottom() - size.height() - 3.));
        const QRectF tag(QPointF(qMax(3., x), y), size);
        p.setBrush(ink);
        p.setPen(cyan);
        p.drawRoundedRect(tag, 4, 4);
        p.drawText(tag, Qt::AlignCenter, name);
    }
    p.restore();
}

void LessonFocus::clear() {
    if (!marker) return;
    qApp->removeEventFilter(this);
    delete marker.data();
    blocked = false;
}
LessonTarget LessonFocus::highlighted(const QWidget* view) const {
    return marker && marker->isVisible() && marker->parentWidget() == view ? current : LessonTarget{};
}
void LessonFocus::point(QWidget* target, LessonTarget mark) {
    if (!target) return clear();
    if (marker && marker->parentWidget() == target) {
        if (current != mark) {
            current = mark;
            target->update();
        }
        return;
    }
    clear();
    current = mark;
    marker = new Marker(target);
    qApp->installEventFilter(this);
    blocked = QApplication::activeModalWidget() != nullptr;
    updateMarker();
}
void LessonFocus::updateMarker() {
    if (!marker) return;
    auto* target = marker->parentWidget();
    if (!target || blocked || !target->isVisible() || !target->isEnabled()) {
        marker->hide();
        return;
    }
    for (auto* p = target->parentWidget(); p; p = p->parentWidget())
        if (auto* scroll = qobject_cast<QScrollArea*>(p)) {
            scroll->ensureWidgetVisible(target, 4, 8);
            // A tool change can insert form rows after this signal. Wait for the final layout too.
            QTimer::singleShot(0, marker, [area = QPointer<QScrollArea>(scroll), target] {
                if (!area || !target->isVisible() || !area->widget() || !area->widget()->isAncestorOf(target)) return;
                const auto center = target->mapTo(area->widget(), target->rect().center());
                area->ensureVisible(center.x(), center.y(), 4, target->height() / 2 + 12);
            });
            break;
        }
    marker->setGeometry(target->rect());
    marker->raise();
    marker->show();
}
bool LessonFocus::eventFilter(QObject* obj, QEvent* event) {
    if (!marker) return false;
    switch (event->type()) {
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::EnabledChange:
        if (obj == marker->parentWidget()) updateMarker();
        break;
    case QEvent::DynamicPropertyChange:
        if (obj == marker->parentWidget() &&
            static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName() == "viewMode")
            clear();
        break;
    case QEvent::WindowBlocked:
    case QEvent::WindowUnblocked:
        if (obj == editor->window()) {
            blocked = event->type() == QEvent::WindowBlocked;
            updateMarker();
        }
        break;
    default: break;
    }
    return false;
}
} // namespace gams
