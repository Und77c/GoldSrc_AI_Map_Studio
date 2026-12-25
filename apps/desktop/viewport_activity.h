#pragma once
#include <QEvent>
#include <QTimer>
#include <QWidget>
#include <functional>

namespace gams {
// Only automatic redraws follow this policy. Document changes, exposes and
// direct user interaction may always request a frame.
class ViewportActivity final : public QObject {
  public:
    void observe(QWidget* view, std::function<void()> changed) {
        notify = std::move(changed);
        idle.setSingleShot(true);
        idle.setInterval(5000);
        connect(&idle, &QTimer::timeout, this, [this] { set(State::Quiet); });
        view->installEventFilter(this);
    }
    bool suspended() const { return state == State::Suspended; }
    bool quiet() const { return state == State::Quiet; }
    static constexpr int quietMs = 100;
    void input() {
        if (suspended()) return;
        idle.start();
        set(State::Active);
    }

  private:
    enum class State { Suspended, Active, Quiet };
    State state{State::Suspended};
    QTimer idle;
    std::function<void()> notify;
    void set(State next) {
        if (state == next) return;
        state = next;
        notify();
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        auto* view = static_cast<QWidget*>(watched);
        switch (event->type()) {
        case QEvent::Hide:
        case QEvent::WindowDeactivate:
            idle.stop();
            set(State::Suspended);
            break;
        case QEvent::Show:
        case QEvent::WindowActivate:
            if (view->isVisible() && view->isActiveWindow() && !view->window()->isMinimized()) {
                idle.start();
                set(State::Active);
            }
            break;
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseMove:
        case QEvent::Wheel:
            // Activation may precede the restore/show notification. A real
            // foreground view can recover on the next input, never a hidden
            // or background view receiving a queued event.
            if (suspended() && view->isVisible() && view->isActiveWindow() &&
                !view->window()->isMinimized()) {
                idle.start();
                set(State::Active);
                break;
            }
            input();
            break;
        default: break;
        }
        return false;
    }
};
} // namespace gams
