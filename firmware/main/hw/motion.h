#pragma once

#include <stdbool.h>

#include "driver/i2c_master.h"

typedef enum { MOTION_UPRIGHT, MOTION_SIDE, MOTION_UPSIDE_DOWN } motion_orientation_t;

typedef enum { MOTION_EVENT_LIFT, MOTION_EVENT_PUT_DOWN, MOTION_EVENT_ORIENTATION } motion_event_type_t;

typedef struct {
    motion_event_type_t type;
    motion_orientation_t orientation; // valid for MOTION_EVENT_ORIENTATION
} motion_event_t;

typedef void (*motion_cb_t)(const motion_event_t *ev);

// QMI8658 on the board's I2C bus, accelerometer at 50 Hz. Emits lift when the
// acceleration leaves 1 g for >100 ms, put_down after 2 s of stillness, and an
// orientation change when the gravity vector settles on another face.
bool motion_init(i2c_master_bus_handle_t bus, motion_cb_t cb);
motion_orientation_t motion_orientation(void);
bool motion_is_lifted(void);
const char *motion_orientation_name(motion_orientation_t o);
