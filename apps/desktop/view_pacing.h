#pragma once

#include <QElapsedTimer>
#include <algorithm>
#include <array>
#include <cmath>

class QWindow;

namespace gams {
// Input that arrives once per refresh can straddle the compositor deadline.
// Keep a small dead band so sub-millisecond jitter does not toggle between
// presenting this refresh and the next. Never wait inside the render loop.
class ViewPacing {
    QElapsedTimer lastInput;
    std::array<double,5> costs{};
    int cursor{};
    double renderMs{};
    double leadMs{-1};
    bool late{}, earlyStart{};
    double headroomMs{};
  public:
    static double flightInterval(double refreshHz, int fpsLimit) {
        const double period = 1000. / std::clamp(refreshHz,60.,240.);
        // Match the viewport's whole-ms cap. Keep sampling input on very
        // low caps so a normal tick stays below the 100 ms stall guard.
        return fpsLimit > 0 ? std::max(period,std::min(50.,std::ceil(1000./fpsLimit))) : period;
    }
    static double flightDistance(double elapsedMs, double stepMs, int speed, int accelerationMs) {
        // Integrate the linear speed ramp, including steps crossing its end.
        const double ramp = std::clamp(accelerationMs-elapsedMs,0.,stepMs);
        const double fullSpeedMs = ramp > 0 ? stepMs-ramp + ramp*(elapsedMs+ramp*.5)/accelerationMs : stepMs;
        return speed*fullSpeedMs/1000.;
    }
    // The clock drives redraws only. Animation phase always comes from
    // elapsed time, including when a frame takes longer than this interval.
    static int animationInterval(bool vulkan, bool sprites, bool continuous, int fpsLimit) {
        if (!vulkan || !continuous) return sprites ? 33 : 100;
        return fpsLimit > 0 ? std::max(10,(1000+fpsLimit-1)/fpsLimit) : 10;
    }
    bool isolated() const { return !lastInput.isValid() || lastInput.elapsed() >= 40; }
    void reset() { lastInput.invalidate(); late = earlyStart = false; renderMs = 0; leadMs = -1; headroomMs = 0; }
    void rendered(double ms) {
        // An occasional OS stall can exceed the usual render cost by a
        // whole refresh. A moving median rejects isolated spikes but adapts
        // after three genuinely slow frames.
        if (renderMs <= 0) costs.fill(ms);
        costs[cursor] = ms;
        cursor = (cursor+1) % int(costs.size());
        auto sorted = costs;
        std::sort(sorted.begin(),sorted.end());
        renderMs = sorted[2];
    }
    int delay(double interval, double period, double remaining) {
        if (!(period >= 6 && period <= 20 && std::abs(interval-period) < period*.25 &&
              remaining >= 0 && remaining <= period && renderMs > 0 && renderMs < period*.5)) {
            leadMs = -1;
            late = earlyStart = false;
            headroomMs = 0;
            return 0;
        }
        // Allow time for submission and desktop composition after CPU work.
        // If the frame would land on the boundary, target the next refresh.
        // Filter timing jitter, but reacquire on a phase wrap or a real jump.
        // Use the actual time remaining for the timer, not the filtered value.
        // A single late message and its short successor shift the observed
        // phase by period - interval, even though the cadence hasn't changed.
        // Don't reacquire for that pair. A real step persists on the next tick.
        const double shift = remaining - leadMs;
        const bool jitter = std::abs(shift) < period*.25 &&
                            std::abs(shift + interval - period) < .35;
        if (leadMs < 0 || (std::abs(shift) > 1.5 && !jitter))
            leadMs = remaining;
        else
            leadMs += (remaining-leadMs) * .125;
        // The compositor deadline does not move when a cheaper batch
        // shortens CPU recording. Keep a stable lower bound on the lead,
        // bounded to half a refresh even on a high-refresh display.
        const double guard = std::min(earlyStart ? 3.1 : 4.,period*.5);
        const double budget = std::clamp(renderMs + (earlyStart ? 1.2 : 2.25),guard,period*.6);
        // Once late, leave enough room for one tick of input jitter before
        // moving back. Do not delay the initial early side of the gesture.
        // A slow drift can keep us in that band for several seconds.
        // Once the filtered lead has stayed clear of the render budget
        // for half a second, try the earlier refresh again.
        headroomMs = late && leadMs >= budget + .2 ? headroomMs + interval : 0.;
        late = leadMs < budget + (late && headroomMs < 500 ? std::min(1.1,period*.14) : 0.);
        if (late) earlyStart = false;
        if (!late || remaining < 1.) return 0;
        // On the late side avoid starting just early enough to sometimes
        // catch the current refresh. Never push a pending timer out again.
        // Faster recording can otherwise catch the earlier refresh on just
        // a few frames. Compensate by at most one timer tick.
        // For fast frames round the remaining time up to the next whole
        // tick. A truncated timer can still hit the earlier refresh.
        if (renderMs < 1.8) return std::min(4, int(std::ceil(remaining)));
        return remaining > 4.5 ? 4 : std::min(3, int(remaining));
    }
    int desktopDelay(double interval, double period, double remaining) {
        const int ticks = delay(interval,period,remaining);
        // The first wheel notch paints synchronously. When it had room
        // before vblank, avoid switching the second notch to a different
        // refresh solely because we just started tracking the cadence.
        if ((interval == 0 || interval >= 40) && period >= 8 && period <= 10 &&
            remaining <= period && renderMs > 0 && remaining >= std::max(3.1,renderMs+1.2)) {
            earlyStart = true;
            leadMs = remaining;
        }
        // Fast frames can still reach the earlier refresh with less than
        // one millisecond left. Keep a late gesture on the same target
        // through this edge, even when the generic timer rounded to zero.
        const bool lastTick = late && period >= 8 && period <= 10 && remaining < 1.;
        if (!ticks && !lastTick) return 0;
        // Late presents can still catch the preceding desktop update if
        // the timer fires near vblank. Keep the same target across changes
        // in recording cost, leaving room for the next input and render.
        const int limit = std::min(5, int(period - renderMs - 1.));
        return std::max(ticks,std::min(limit,int(std::ceil(remaining + .5))));
    }
    struct Schedule { int ticks{}; bool flushPartial{}; };
    Schedule desktopSchedule(double interval, double period, double remaining) {
        const int ticks = desktopDelay(interval,period,remaining);
        // On the early side a queued QWidget paint can cost another timer
        // tick. Keep the same target refresh when there is room to render
        // now but not enough room to also queue that paint.
        const bool tight = !ticks && earlyStart && !late && interval>0 && interval<period*1.25 &&
            period>=8 && period<=10 && remaining>renderMs+.5 && remaining<renderMs+2.25;
        return {ticks,tight};
    }
    struct Refresh { double period{}, remaining{}; };
    static Refresh desktopRefresh(QWindow* window);
    Schedule navigationDelay(QWindow* window);
};
} // namespace gams
