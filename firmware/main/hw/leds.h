#pragma once

#include <stdbool.h>

#include "cube_state.h"

// Three WS2812B rings of 8 LEDs (WCMCU-2812B-8) on GPIO16: left logo, top window, right
// logo, chained left(0-7) -> top(8-15) -> right(16-23). Twin `front` drives the top ring;
// twin `back` has no ring.
// Patterns run in their own task at 30 Hz. Brightness is capped at 30 % of full scale.
void leds_init(void);
// Applies the twin's `leds` section (front, back, left, right).
void leds_apply(const cs_led_t faces[4]);
// All rings in one colour/pattern (boot, incident, offline, pairing).
void leds_all(cs_led_color_t color, cs_led_pattern_t pattern);
void leds_off(void);
// false blanks every ring (screen off, before deep sleep); patterns resume on true.
void leds_set_enabled(bool enabled);
