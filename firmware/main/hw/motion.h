#pragma once

#include <stdbool.h>

#include "driver/i2c_master.h"

typedef enum { MOTION_UPRIGHT, MOTION_SIDE, MOTION_UPSIDE_DOWN } motion_orientation_t;

typedef enum {
    MOTION_EVENT_LIFT,
    MOTION_EVENT_PUT_DOWN,
    MOTION_EVENT_ORIENTATION,
    MOTION_EVENT_TILT, // the direction of gravity across the board changed (see motion_gravity_quarter)
    MOTION_EVENT_NUDGE, // any handling: picked up, turned or tilted, even gently (hw/nudge.h); <= 1/s
    MOTION_EVENT_IN_HAND, // now held in a hand (hw/handheld.h): starts a conversation (ADR 0009)
    MOTION_EVENT_OUT_OF_HAND, // put down again after MOTION_EVENT_IN_HAND: stops listening
} motion_event_type_t;

typedef struct {
    motion_event_type_t type;
    motion_orientation_t orientation; // valid for MOTION_EVENT_ORIENTATION
    int quarter; // valid for MOTION_EVENT_TILT: 0-3, or -1 when the board lies flat
} motion_event_t;

typedef void (*motion_cb_t)(const motion_event_t *ev);

// QMI8658 on the board's I2C bus, accelerometer at 50 Hz. Emits lift when the
// acceleration leaves 1 g for >100 ms, put_down after 2 s of stillness, and an
// orientation change when the gravity vector settles on another face. Also emits a nudge for
// gentler handling that does not reach a lift (used to wake the screen).
bool motion_init(i2c_master_bus_handle_t bus, motion_cb_t cb);
motion_orientation_t motion_orientation(void);
// Where gravity points across the board, in quarter turns 0-3 (the IMU sits flat on the
// board, so its X/Y plane is the screen plane). -1 while the screen faces up or down, or
// while the cube moves. Changes only after the new direction has held still for 2 s
// and is at least 30 degrees from the diagonal, so a wobble does not flip it.
int motion_gravity_quarter(void);
bool motion_is_lifted(void);
// True between MOTION_EVENT_IN_HAND and MOTION_EVENT_OUT_OF_HAND.
bool motion_in_hand(void);
const char *motion_orientation_name(motion_orientation_t o);
