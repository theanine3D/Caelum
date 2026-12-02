#ifndef PSO_HOST_INTERP_TIMING_H
#define PSO_HOST_INTERP_TIMING_H
#include <math.h>

/* Wall-clock presentation policy only; no guest clocks or future poses. */
typedef struct {
    double period, last_tick, render_seconds;
    int have_render_sample;
} PsoInterpClock;

static inline double pso_interp_adopt(PsoInterpClock* c, double ready, double adopted, int low_latency) {
    double at = low_latency && isfinite(ready) && ready > 0 && ready <= adopted ? ready : adopted;
    if (c->period <= 0) c->period = 1.0 / 30.0;
    if (c->last_tick > 0) {
        double d = at - c->last_tick;
        if (low_latency && (d <= 0 || d > .25)) {
            c->period = 1.0 / 30.0;
            c->render_seconds = 0; c->have_render_sample = 0;
        } else {
            if (d < 1.0 / 120.0) d = 1.0 / 120.0;
            if (d > .1) d = .1;
            c->period = .8 * c->period + .2 * d;
        }
    }
    c->last_tick = at;
    return at;
}

static inline void pso_interp_render_sample(PsoInterpClock* c, double seconds) {
    /* Loading, minimization and pipeline compilation are not steady render cost. */
    if (!isfinite(seconds) || seconds <= 0 || seconds > .1) return;
    c->render_seconds = c->have_render_sample ? .8 * c->render_seconds + .2 * seconds : seconds;
    c->have_render_sample = 1;
}

static inline double pso_interp_render_lead(const PsoInterpClock* c, int enabled) {
    if (!enabled || !c->have_render_sample) return 0;
    const double bound = .5 * c->period;
    return c->render_seconds < bound ? c->render_seconds : bound;
}

static inline double pso_interp_phase(double now, double tick_at, double period, double lead) {
    if (!isfinite(now) || !isfinite(tick_at) || !isfinite(period) || period <= 0) return 1;
    double a = (now - tick_at + lead) / period;
    return a < 0 ? 0 : a > 1 ? 1 : a;
}
#endif
