// Bluebox style guide colours and type ramps for the 466 px round AMOLED.
#pragma once

#include "lvgl.h"

#define SCREEN_W 466
#define SCREEN_H 466

#define C_BG 0x000020
#define C_SURFACE 0x12152A
#define C_SURFACE2 0x14172A
#define C_LINE 0x1E2236
#define C_LINE2 0x23273D
#define C_TEXT 0xEEF0F5
#define C_TEXT2 0xC9CDD6
#define C_MUTED 0x8B90A0
#define C_DIM 0x5B6178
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

#define F_12 (&lv_font_montserrat_12)
#define F_14 (&lv_font_montserrat_14)
#define F_16 (&lv_font_montserrat_16)
#define F_18 (&lv_font_montserrat_18)
#define F_20 (&lv_font_montserrat_20)
#define F_24 (&lv_font_montserrat_24)
#define F_28 (&lv_font_montserrat_28)
#define F_32 (&lv_font_montserrat_32)
#define F_40 (&lv_font_montserrat_40)
#define F_48 (&lv_font_montserrat_48)

static inline lv_color_t C(uint32_t hex)
{
    return lv_color_hex(hex);
}

// Plain container: no border, no padding, no scrolling, transparent.
lv_obj_t *theme_box(lv_obj_t *parent, int x, int y, int w, int h);
// Full-screen root for a screen (opaque background).
lv_obj_t *theme_screen(lv_obj_t *parent);
lv_obj_t *theme_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color);
// Centered single line at a given y.
lv_obj_t *theme_center(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y);
// Wrapped, centered paragraph of a given width.
lv_obj_t *theme_paragraph(
    lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y, int w);
// Small uppercase header with letter spacing, centered at y.
lv_obj_t *theme_header(lv_obj_t *parent, const char *text, int y, uint32_t color);
lv_obj_t *theme_chip(lv_obj_t *parent, const char *text, uint32_t fg, uint32_t bg);
// Pill button of the design (58 px tall, radius 29).
lv_obj_t *theme_button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg, int x, int y, int w);
lv_obj_t *theme_footer(lv_obj_t *parent, const char *text, int bottom, uint32_t color);
// Page dots at the bottom (n dots, index `on` is the wide one).
void theme_dots(lv_obj_t *parent, int n, int on);
