#include "view_pacing.h"
#include <QWindow>
#ifdef Q_OS_WIN
#include <QGuiApplication>
#include <QScreen>
#include <qt_windows.h>
#include <dwmapi.h>
#endif

namespace gams {
ViewPacing::Schedule ViewPacing::navigationDelay(QWindow* window) {
#ifdef Q_OS_WIN
    const double interval = lastInput.isValid() ? lastInput.nsecsElapsed()/1.e6 : 0;
    lastInput.start();
    // Use the DWM timing sample only for a window on the primary monitor.
    if (window && window->screen() == QGuiApplication::primaryScreen() && (interval == 0 || interval > 4)) {
        DWM_TIMING_INFO info{};
        info.cbSize = sizeof(info);
        LARGE_INTEGER freq{}, now{};
        if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr,&info)) && info.qpcRefreshPeriod &&
            QueryPerformanceFrequency(&freq) && QueryPerformanceCounter(&now)) {
            const double ms = 1000. / freq.QuadPart;
            const double period = double(info.qpcRefreshPeriod) * ms;
            const double lead = (double(info.qpcVBlank) - now.QuadPart) * ms;
            if (std::abs(lead) <= period * 2) {
                const double remaining = std::fmod(lead + 2 * period,period);
                const auto schedule = desktopSchedule(interval,period,remaining);
                static const bool trace = qEnvironmentVariableIsSet("GAMS_PRESENT_TRACE");
                if (trace)
                    qInfo("pace interval=%.4f period=%.4f remaining=%.4f cost=%.4f ticks=%d qpc=%.9f flush=%d",
                          interval, period, remaining, renderMs, schedule.ticks, double(now.QuadPart)/freq.QuadPart,
                          int(schedule.flushPartial));
                return schedule;
            }
        }
    }
#else
    Q_UNUSED(window);
#endif
    leadMs = -1;
    late = earlyStart = false;
    headroomMs = 0;
    return {};
}
} // namespace gams
