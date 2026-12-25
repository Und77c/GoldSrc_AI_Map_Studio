#pragma once
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QPointF>
#include <algorithm>
#include <cmath>
#include <utility>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#undef near
#undef far
#undef small
#endif

namespace gams {
// Relative packets are accumulated until a view tick. Do not request a
// background sink, suppress Qt events, or replace another mouse registration.
class WalkMouse final : public QAbstractNativeEventFilter {
    bool installed{}, relative{};
    QPointF pending;
  public:
    ~WalkMouse() override { stop(); }
    void start() {
#ifdef Q_OS_WIN
        if (installed) return;
        RAWINPUTDEVICE devices[32]{};
        UINT count=32;
        if (GetRegisteredRawInputDevices(devices,&count,sizeof(RAWINPUTDEVICE))==UINT(-1)) return;
        for (UINT i=0;i<count;++i)
            if (devices[i].usUsagePage==1 && (devices[i].usUsage==2 || !devices[i].usUsage)) return;
        RAWINPUTDEVICE mouse{1,2,0,nullptr};
        if (!RegisterRawInputDevices(&mouse,1,sizeof(mouse))) return;
        QCoreApplication::instance()->installNativeEventFilter(this);
        installed=true;
#endif
    }
    void stop() {
        pending={};
        relative=false;
#ifdef Q_OS_WIN
        if (!installed) return;
        if (auto* app=QCoreApplication::instance()) app->removeNativeEventFilter(this);
        RAWINPUTDEVICE mouse{1,2,RIDEV_REMOVE,nullptr};
        RegisterRawInputDevices(&mouse,1,sizeof(mouse));
        installed=false;
#endif
    }
    bool nativeEventFilter(const QByteArray&, void* message, qintptr*) override {
#ifdef Q_OS_WIN
        const auto* msg=static_cast<const MSG*>(message);
        if (!installed || msg->message!=WM_INPUT || GET_RAWINPUT_CODE_WPARAM(msg->wParam)!=RIM_INPUT) return false;
        RAWINPUT data{};
        UINT bytes=sizeof(data);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(msg->lParam),RID_INPUT,&data,&bytes,
                            sizeof(RAWINPUTHEADER))==UINT(-1) || data.header.dwType!=RIM_TYPEMOUSE) return false;
        const auto& mouse=data.data.mouse;
        if (mouse.usFlags & MOUSE_MOVE_ABSOLUTE) {
            relative=false;
            pending={};
        } else if (mouse.lLastX || mouse.lLastY) {
            relative=true;
            pending+=QPointF(mouse.lLastX,mouse.lLastY);
        }
#else
        Q_UNUSED(message);
#endif
        return false;
    }
    QPointF take(QPoint cursorDelta) {
        // Choose one source per interval. A previous relative packet must
        // not disable a subsequent absolute/remote cursor movement.
        if (std::exchange(relative,false)) return std::exchange(pending,QPointF{});
        return QPointF(cursorDelta);
    }
};

struct WalkCadence {
    double deadline{}, lastFrame{}, nextSync{};
    // Shift only the next redraw, never the physics clock. Start shortly
    // after vblank so small differences in render time stay on one side
    // of the compositor deadline. Ignore mismatched refresh rates.
    void align(double now, double step, double refresh, double remaining) {
        if (!(refresh>0 && std::abs(step-refresh)<step*.01 &&
              remaining>=0 && remaining<=refresh)) return;
        const double error = std::remainder(now+remaining+1.-deadline,refresh);
        deadline += std::clamp(error,-step*.1,step*.1);
    }
    bool resumePending{};
    // Only a single due step may run on a restore paint. Leave catch-up to the timer.
    bool resumeOnPaint(qint64 elapsedMs, int stepMs, bool input, bool dirty) const {
        return resumePending && input && !dirty && elapsedMs>=stepMs && elapsedMs<2*stepMs;
    }
    static double period(double hz, int cap) {
        const double target=std::clamp(hz>0 ? hz : 100.,60.,240.);
        return 1000./(cap>0 ? std::min(target,double(cap)) : target);
    }
    // Keep fractional periods. If a frame missed several deadlines, skip
    // them rather than submitting a burst of identical poses.
    bool due(double now, double step) {
        resumePending = false;
        if (deadline && now+.5<deadline) return false;
        if (!deadline || now-deadline>=step) deadline=now;
        deadline+=step;
        return true;
    }
    static double blend(double elapsedMs) {
        // Preserve the full accumulated angle. Only soften the displayed
        // sub-frame change, with a short, time-based tail.
        return std::exp(-std::max(0.,elapsedMs)/6.);
    }
};
} // namespace gams
