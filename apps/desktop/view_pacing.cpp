#include "view_pacing.h"
#include <QWindow>
#ifdef Q_OS_WIN
#include <QGuiApplication>
#include <QScreen>
#include <qt_windows.h>
#include <dwmapi.h>
#endif

namespace gams {
ViewPacing::Refresh ViewPacing::desktopRefresh(QWindow* window) {
#ifdef Q_OS_WIN
    // A global DWM sample cannot identify the timing of a secondary monitor.
    if (window && window->screen()==QGuiApplication::primaryScreen()) {
        DWM_TIMING_INFO info{};
        info.cbSize = sizeof(info);
        LARGE_INTEGER freq{}, now{};
        if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr,&info)) && info.qpcRefreshPeriod &&
            QueryPerformanceFrequency(&freq) && QueryPerformanceCounter(&now)) {
            const double ms = 1000. / freq.QuadPart;
            const double period = double(info.qpcRefreshPeriod) * ms;
            const double lead = (double(info.qpcVBlank) - now.QuadPart) * ms;
            if (std::abs(lead) <= period * 2)
                return {period,std::fmod(lead + 2 * period,period)};
        }
    }
#else
    Q_UNUSED(window);
#endif
    return {};
}

ViewPacing::Schedule ViewPacing::navigationDelay(QWindow* window) {
#ifdef Q_OS_WIN
    const double interval = lastInput.isValid() ? lastInput.nsecsElapsed()/1.e6 : 0;
    lastInput.start();
    if (interval == 0 || interval > 4) {
        const auto [period,remaining] = desktopRefresh(window);
        if (period>0) {
            const auto schedule = desktopSchedule(interval,period,remaining);
            static const bool trace = qEnvironmentVariableIsSet("GAMS_PRESENT_TRACE");
            if (trace) {
                LARGE_INTEGER freq{}, now{};
                QueryPerformanceFrequency(&freq);
                QueryPerformanceCounter(&now);
                qInfo("pace interval=%.4f period=%.4f remaining=%.4f cost=%.4f ticks=%d qpc=%.9f flush=%d",
                      interval, period, remaining, renderMs, schedule.ticks, double(now.QuadPart)/freq.QuadPart,
                      int(schedule.flushPartial));
            }
            return schedule;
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
