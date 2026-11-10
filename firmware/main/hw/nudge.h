#pragma once

#include <stdbool.h>
#include <stdint.h>

// Sensitive motion detector used to wake the cube and to stop the carousel. Separate from the
// strict lift in motion.c (|a| leaving 1 g by 0.4 g), which a gentle pick-up rarely reaches.
//
// It compares each accelerometer sample with a slowly low-pass-filtered baseline of the same
// vector. Lying still, the baseline equals gravity and the difference is sensor noise only.
// Picking the cube up, turning or tilting it moves the measured vector away from the baseline
// (a change of direction counts, not only of magnitude), so the difference grows. Pure: no
// hardware, no clock, no logging, so it can be tested on the host with synthetic traces.

typedef struct {
    float base[3]; // baseline, g
    bool has_base;
    uint32_t over_ms; // how long the deviation has stayed above the threshold
    uint32_t since_event_ms; // time since the last nudge (saturates)
} nudge_t;

void nudge_init(nudge_t *n);
// One sample in g, dt_ms after the previous one. True when this sample completes a nudge.
bool nudge_step(nudge_t *n, float ax, float ay, float az, uint32_t dt_ms);
