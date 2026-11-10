#pragma once

#include <stdbool.h>
#include <stdint.h>

// Is the cube in someone's hand? Used to start a conversation when it is picked up and to stop listening
// when it is put down (docs/adr/0009). Separate from the strict lift in motion.c, which reports movement,
// not holding: a cube held steadily in a hand reads 1 g and motion.c calls that "put down" after 2 s.
//
// Lying on a face, gravity points along one of the board's axes and the measured vector, smoothed over
// ~150 ms, stays put; in a hand the cube is tilted towards the face or keeps moving a little. So:
//  - picked up: away from the direction it lay in by more than ~6 degrees for 1 s, or moving with no
//    pause for 1.5 s (held upright in front of the face). A tap, a slide or a lift put straight back
//    settles before that and does not count;
//  - put down: still for 1.5 s lying on a face, or still for 6 s in any position.
// The thresholds are a first guess and need tuning on the real cube: motion.c logs each decision.
// Pure: no hardware, no clock, no logging, so it can be checked on the host with synthetic traces.

typedef enum { HANDHELD_NONE, HANDHELD_PICKED_UP, HANDHELD_PUT_DOWN } handheld_event_t;

typedef struct {
    float smooth[3]; // the measured vector, low-pass, g
    float desk[3]; // where gravity pointed while the cube last lay still, g
    float anchor[3]; // the smoothed vector when the current still spell began
    bool started;
    bool in_hand;
    uint32_t still_ms; // how long the smoothed vector has stayed near the anchor
    uint32_t away_ms; // how long it has been away from the desk direction
    uint32_t near_ms; // how long it has been back near the desk direction
    uint32_t active_ms; // how long it has kept moving without a pause
} handheld_t;

void handheld_init(handheld_t *h);
// One sample in g, dt_ms after the previous one.
handheld_event_t handheld_step(handheld_t *h, float ax, float ay, float az, uint32_t dt_ms);
static inline bool handheld_in_hand(const handheld_t *h)
{
    return h->in_hand;
}
