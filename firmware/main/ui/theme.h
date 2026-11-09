// Bluebox style guide colours, type scale and layout grid for the 466 px round AMOLED.
//
// The panel is 1.75" (about 44 mm across, 2.4 px per 0.1 mm) and is read from a desk at
// 50-80 cm. Every size here is chosen for that distance, not for how it looks on a monitor:
// nothing on screen is smaller than T_BODY (24 px, about 2.4 mm cap-to-descender).
// Screens use these tokens only; no per-screen font sizes or colours.
#pragma once

#include "lvgl.h"

#define SCREEN_W 466
#define SCREEN_H 466

// ---- colour ---------------------------------------------------------------------------
#define C_BG 0x000020
#define C_SURFACE 0x12152A
#define C_SURFACE2 0x14172A
#define C_LINE 0x1E2236
#define C_LINE2 0x23273D
#define C_TEXT 0xEEF0F5 // primary text
#define C_TEXT2 0xC9CDD6
// Secondary text. Brighter than the app's #8B90A0: grey that reads on a monitor gets lost on
// a 44 mm panel at arm's length (contrast on C_BG about 9:1).
#define C_MUTED 0xAEB3C2
#define C_DIM 0x5B6178 // decoration only (tracks, inactive icons), never text
#define C_DOT 0x2A2F45
#define C_LINK 0x8FB0FF

#define C_BLUE 0x2E7BFF
#define C_BLUE_DEEP 0x0052FF
#define C_BLUE_DARK 0x0033C8
#define C_BLUE_PALE 0x73A8FF
#define C_BLUE_BTN 0x1F4FD6
#define C_BLUE_FILL 0x172E6E
#define C_BLUE_TEXT 0xA9C2FF
#define C_NEW_BAR 0x2E7BFF

#define C_GREEN 0x5EE39A
#define C_GREEN_TEXT 0x6EE7A0
#define C_GREEN_FILL 0x0E2A1C
#define C_AMBER 0xF5C451
#define C_AMBER_FILL 0x3A2E0A
#define C_RED 0xFF7A7A
#define C_RED_FILL 0x3A1820
#define C_RED_BTN 0x7F1D1D

// ---- fonts (Montserrat, built into LVGL; enabled in sdkconfig.defaults) ----------------
#define F_24 (&lv_font_montserrat_24)
#define F_28 (&lv_font_montserrat_28)
#define F_32 (&lv_font_montserrat_32)
#define F_40 (&lv_font_montserrat_40)
#define F_48 (&lv_font_montserrat_48)

// ---- type scale -------------------------------------------------------------------------
#define T_HERO F_48 // the one number or word of the screen
#define T_TITLE F_32 // a single headline (detail screens)
#define T_PRIMARY F_28 // the item the screen is about
#define T_BODY F_24 // everything else; the floor

// ---- layout grid (y of the top edge) -----------------------------------------------------
// Content stays inside the middle band: about 80 % of the diameter at mid height and less near
// the top and bottom, where the circle narrows.
#define SAFE_X 53
#define SAFE_W 360
#define Y_HEADER 54 // context header ("PULL REQUESTS")
#define Y_HERO 88 // hero line
#define Y_ROW1 166 // first large row
#define ROW_H 80 // large row: primary line + body line
#define Y_MORE 336 // "+3 more" / hint under the rows
#define Y_FOOT 372 // last text line above the page dots

static inline lv_color_t C(uint32_t hex)
{
    return lv_color_hex(hex);
}

// Plain container: no border, no padding, no scrolling, transparent.
lv_obj_t *theme_box(lv_obj_t *parent, int x, int y, int w, int h);
// Full-screen root for a screen (opaque background).
lv_obj_t *theme_screen(lv_obj_t *parent);
lv_obj_t *theme_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color);
// Centered single line at a given y; ends in "..." if wider than `w` (0 = the safe width).
lv_obj_t *theme_center(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y);
// Single line of a given width, truncated with "...".
lv_obj_t *theme_line(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int w);
// Wrapped, centered paragraph of a given width, at most `lines` lines (then "...").
lv_obj_t *theme_paragraph(
    lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y, int w, int lines);
// Context header: T_BODY, uppercase, letter-spaced, centered at Y_HEADER.
lv_obj_t *theme_header(lv_obj_t *parent, const char *text, uint32_t color);
// Hero line: a big number or word with an optional T_PRIMARY suffix, centered at y.
void theme_hero(lv_obj_t *parent, const char *value, uint32_t value_color, const char *suffix,
    uint32_t suffix_color, int y);
lv_obj_t *theme_chip(lv_obj_t *parent, const char *text, uint32_t fg, uint32_t bg);
// Pill button (58 px tall, radius 29, T_BODY).
lv_obj_t *theme_button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg, int x, int y, int w);
// Centered T_BODY line at Y_FOOT.
lv_obj_t *theme_footer(lv_obj_t *parent, const char *text, uint32_t color);
// Page dots at the bottom (n dots, index `on` is the wide one).
void theme_dots(lv_obj_t *parent, int n, int on);
