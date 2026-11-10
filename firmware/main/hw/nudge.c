#include "hw/nudge.h"

#include <math.h>

// Deviation of the measured vector from the baseline that counts as movement. The QMI8658 at
// +-4 g rests within about +-0.02 g per axis (|deviation| <= ~0.035 g over three axes), so this
// leaves more than 3x margin on a still desk. A gentle pick-up peaks around 0.15 g; turning the
// cube by 10 degrees alone moves gravity by ~0.17 g.
#define NUDGE_G 0.12f
// The deviation must last this long: three samples at 50 Hz. Filters single-sample spikes; a firm
// knock on the desk may still pass, which is acceptable (it only wakes the screen).
#define NUDGE_HOLD_MS 60
// Time constant of the baseline. Long enough that a slow 45 degree tilt over a second still leaves
// the baseline behind by more than NUDGE_G; short enough that after the cube is put down in a new
// orientation the baseline settles there (below NUDGE_G) within several seconds.
#define NUDGE_BASE_TAU_MS 3000.f
// At most one nudge per second while the cube is being handled.
#define NUDGE_MIN_GAP_MS 1000
#define NUDGE_SINCE_MAX 0x7fffffffu

void nudge_init(nudge_t *n)
{
    n->base[0] = n->base[1] = n->base[2] = 0.f;
    n->has_base = false;
    n->over_ms = 0;
    n->since_event_ms = NUDGE_SINCE_MAX;
}

bool nudge_step(nudge_t *n, float ax, float ay, float az, uint32_t dt_ms)
{
    float a[3] = {ax, ay, az};
    if (n->since_event_ms < NUDGE_SINCE_MAX - dt_ms) {
        n->since_event_ms += dt_ms;
    } else {
        n->since_event_ms = NUDGE_SINCE_MAX;
    }
    if (!n->has_base) {
        // The first sample is the baseline: no nudge at boot whatever the orientation.
        for (int i = 0; i < 3; i++) {
            n->base[i] = a[i];
        }
        n->has_base = true;
        return false;
    }
    float d2 = 0.f;
    for (int i = 0; i < 3; i++) {
        float d = a[i] - n->base[i];
        d2 += d * d;
    }
    // Exponential moving average; tracks always, so a new resting orientation becomes the baseline.
    float k = (float)dt_ms / (NUDGE_BASE_TAU_MS + (float)dt_ms);
    for (int i = 0; i < 3; i++) {
        n->base[i] += k * (a[i] - n->base[i]);
    }
    if (d2 <= NUDGE_G * NUDGE_G) {
        n->over_ms = 0;
        return false;
    }
    if (n->over_ms < NUDGE_HOLD_MS) {
        n->over_ms += dt_ms; // capped: no overflow while handled for a long time
    }
    if (n->over_ms < NUDGE_HOLD_MS || n->since_event_ms < NUDGE_MIN_GAP_MS) {
        return false;
    }
    n->since_event_ms = 0;
    return true;
}
