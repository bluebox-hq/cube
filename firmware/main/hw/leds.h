#pragma once

#include <stdbool.h>

#include "cube_state.h"

// Four WS2812B rings of 8 LEDs on GPIO16, chained front(0-7) -> right(8-15) -> back(16-23) -> left(24-31).
// Patterns run in their own task at 30 Hz. Brightness is capped at 30 % of full scale.
void leds_init(void);
// Applies the twin's `leds` section (front, back, left, right).
void leds_apply(const cs_led_t faces[4]);
// All rings in one colour/pattern (boot, incident, offline, pairing).
void leds_all(cs_led_color_t color, cs_led_pattern_t pattern);
void leds_off(void);
// Rings only light when the cube is docked (powered from the dock, not the battery).
void leds_set_enabled(bool enabled);
