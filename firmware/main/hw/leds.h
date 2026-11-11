#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "cube_state.h"

// WS2812B chain on GPIO16 (layout in leds.c and firmware/README.md, "LEDs"). Enclosure v4.2: left ring
// (0-7) -> right ring (8-15) -> the 9-LED strip under the top fields OBSERVE | REPO | CODING (16-24, data
// entering under CODING). CONFIG_CUBE_LED_TOP_RING restores the older left -> top -> right rings, where
// twin `front` drives the top ring; twin `back` has no ring.
// Patterns run in their own task at 30 Hz. Brightness is capped (web panel, 30 % of full scale by default).
//
// Colours come from a palette (web panel, NVS) in the colour space of a browser's colour picker: each
// channel is gamma-corrected (2.2) before it is scaled, so a mixed colour such as amber keeps its hue on the
// LEDs. Levels (patterns, the floor, the cap) stay linear in PWM, as they were tuned on the device.
#define LEDS_PALETTE_COUNT 7
typedef enum {
    LEDS_PAL_BLUE, // palette index = cs_led_color_t - CS_LED_BLUE for blue ... grey
    LEDS_PAL_WHITE,
    LEDS_PAL_GREEN,
    LEDS_PAL_AMBER,
    LEDS_PAL_RED,
    LEDS_PAL_GREY, // fields: an unavailable source and the fallback before any state
    LEDS_PAL_NEUTRAL // side rings: the floor glow with nothing to show
} leds_pal_t;
#define LEDS_MAX_MIN 5
#define LEDS_MAX_MAX 60

// Safe before leds_init (only stores). Copies `palette` ({r, g, b} per leds_pal_t).
void leds_set_palette(const uint8_t palette[LEDS_PALETTE_COUNT][3]);
// The brightness cap in percent of full scale, LEDS_MAX_MIN..LEDS_MAX_MAX.
void leds_set_max_brightness(int percent);

// Diagnostic preview from the web panel: the targeted LEDs show one colour instead of the state, until
// leds_preview_stop() or LEDS_PREVIEW_S without a new call. Nothing is saved.
#define LEDS_PREVIEW_S 60
#define LEDS_T_LEFT 0x01u
#define LEDS_T_RIGHT 0x02u
#define LEDS_T_TOP 0x04u // the older top ring (CONFIG_CUBE_LED_TOP_RING)
#define LEDS_T_OBSERVE 0x08u
#define LEDS_T_REPO 0x10u
#define LEDS_T_CODING 0x20u
#define LEDS_T_ALL 0x3Fu
// `level` 0-100 % of the cap; `pattern` as in the twin.
void leds_preview(uint8_t r, uint8_t g, uint8_t b, int level, unsigned targets, cs_led_pattern_t pattern);
// A temporary cap (percent) for the normal rendering, e.g. while a slider moves; 0 ends it.
void leds_preview_max(int percent);
// Ends the colour preview and the temporary cap.
void leds_preview_stop(void);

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
