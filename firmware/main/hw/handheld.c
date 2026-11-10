#include "hw/handheld.h"

#include <math.h>

// Time constant of the smoothing: well above the sensor noise (+-0.02 g per axis at rest, see nudge.c),
// well below how fast a hand moves the cube.
#define SMOOTH_TAU_MS 150.f
// Still means the smoothed vector stays within this of where the still spell began: ~2.3 degrees.
#define HANDHELD_SETTLE_G 0.04f
// Away from the desk direction: more than this (~6 degrees).
#define LEAVE_G 0.10f
// Resting on a face: gravity within ~10 degrees of one of the board's axes. The board sits square in the
// enclosure, so every face the cube can lie on puts gravity along X, Y or Z; a hand rarely holds it so.
#define FACE_COS 0.985f
// Picked up: away from the desk direction for AWAY_MS, or moving without a pause of PAUSE_MS for
// ACTIVE_MS (held upright in front of the face, where the direction alone does not change).
// Back within LEAVE_G for NEAR_RESET_MS restarts the away count, so a tap, a slide or a lift put
// straight back does not add up to a pick-up.
#define AWAY_MS 1000
#define ACTIVE_MS 1500
#define MOVING_MS 200 // still for less than this: still moving
#define PAUSE_MS 300 // still for this long: the movement paused
#define NEAR_RESET_MS 300
// Lying still on a face for this long while a candidate: set down (back, or somewhere else).
#define SET_DOWN_MS 600
// In hand: still on a face this long is put down; still this long in any position is put down too.
#define PUTDOWN_MS 1500
#define REST_MS 6000
#define SATURATE 0x7fffffffu

static float dist(const float a[3], const float b[3])
{
    float d0 = a[0] - b[0], d1 = a[1] - b[1], d2 = a[2] - b[2];
    return sqrtf(d0 * d0 + d1 * d1 + d2 * d2);
}

static void copy(float to[3], const float from[3])
{
    to[0] = from[0];
    to[1] = from[1];
    to[2] = from[2];
}

static void add(uint32_t *t, uint32_t dt)
{
    *t = *t < SATURATE - dt ? *t + dt : SATURATE;
}

static bool on_a_face(const float v[3])
{
    float m = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (m < 0.5f) {
        return false; // falling or thrown: not lying anywhere
    }
    float big = fmaxf(fabsf(v[0]), fmaxf(fabsf(v[1]), fabsf(v[2])));
    return big / m >= FACE_COS;
}

void handheld_init(handheld_t *h)
{
    *h = (handheld_t){0};
}

handheld_event_t handheld_step(handheld_t *h, float ax, float ay, float az, uint32_t dt_ms)
{
    float a[3] = {ax, ay, az};
    if (!h->started) {
        copy(h->smooth, a);
        copy(h->desk, a);
        copy(h->anchor, a);
        h->started = true;
        return HANDHELD_NONE;
    }
    float k = (float)dt_ms / (SMOOTH_TAU_MS + (float)dt_ms);
    for (int i = 0; i < 3; i++) {
        h->smooth[i] += k * (a[i] - h->smooth[i]);
    }
    if (dist(h->smooth, h->anchor) > HANDHELD_SETTLE_G) {
        copy(h->anchor, h->smooth);
        h->still_ms = 0;
    } else {
        add(&h->still_ms, dt_ms);
    }
    bool face = on_a_face(h->smooth);

    if (h->in_hand) {
        if ((h->still_ms >= PUTDOWN_MS && face) || h->still_ms >= REST_MS) {
            h->in_hand = false;
            h->away_ms = h->active_ms = h->near_ms = 0;
            copy(h->desk, h->smooth);
            return HANDHELD_PUT_DOWN;
        }
        return HANDHELD_NONE;
    }

    if (dist(h->smooth, h->desk) > LEAVE_G) {
        add(&h->away_ms, dt_ms);
        h->near_ms = 0;
    } else {
        add(&h->near_ms, dt_ms);
        if (h->near_ms >= NEAR_RESET_MS) {
            h->away_ms = 0;
        }
    }
    if (h->still_ms < MOVING_MS) {
        add(&h->active_ms, dt_ms);
    } else if (h->still_ms >= PAUSE_MS) {
        h->active_ms = 0;
    }
    if (h->still_ms >= SET_DOWN_MS && face) {
        // Lying still: wherever that is, it is the desk now (also follows a slow drift of the resting
        // direction).
        copy(h->desk, h->smooth);
        h->away_ms = 0;
        return HANDHELD_NONE;
    }
    if (h->away_ms >= AWAY_MS || h->active_ms >= ACTIVE_MS) {
        h->in_hand = true;
        return HANDHELD_PICKED_UP;
    }
    return HANDHELD_NONE;
}
