#pragma once

#include <stdbool.h>

#include "cube_state.h"

// WS2812B chain on GPIO16 (layout in leds.c and firmware/README.md, "LEDs"). Enclosure v4.2: left ring
// (0-7) -> right ring (8-15) -> the 9-LED strip under the top fields OBSERVE | REPO | CODING (16-24, data
// entering under CODING). CONFIG_CUBE_LED_TOP_RING restores the older left -> top -> right rings, where
// twin `front` drives the top ring; twin `back` has no ring.
// Patterns run in their own task at 30 Hz. Brightness is capped at 30 % of full scale.
void leds_init(void);
// Applies the twin's `leds` section (front, back, left, right).
void leds_apply(const cs_led_t faces[4]);
// All rings in one colour/pattern (boot, incident, offline, pairing). Leaves the top fields as they are.
void leds_all(cs_led_color_t color, cs_led_pattern_t pattern);
// Applies the twin's `leds.fields` (observe, repo, coding); `alt` makes a field alternate (ADR 0010).
void leds_apply_fields(const cs_led_t fields[CS_FIELD_COUNT]);
// All three fields in one colour/pattern (incident).
void leds_fields_all(cs_led_color_t color, cs_led_pattern_t pattern);
// The fields' fallback with no state to show (boot, pairing, offline, an older cloud): a dim neutral glow.
void leds_fields_neutral(void);
void leds_off(void);
// false blanks every ring and field (screen off, before deep sleep); patterns resume on true.
void leds_set_enabled(bool enabled);
