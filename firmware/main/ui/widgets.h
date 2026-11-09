#pragma once

#include <stdbool.h>

#include "lvgl.h"

typedef struct {
    const char *icon; // LV_SYMBOL_* or NULL
    uint32_t icon_color;
    const char *title;
    const char *sub; // may be NULL
    const char *chip; // may be NULL
    uint32_t chip_fg, chip_bg;
    bool is_new;
    bool spin; // animated spinner instead of `icon`
} widget_row_t;

// List column of the design: x 63, width 340, rows 52 px with hairlines.
lv_obj_t *widget_list(lv_obj_t *parent, int y);
lv_obj_t *widget_row(lv_obj_t *list, const widget_row_t *r, lv_event_cb_t on_click, void *user_data);

// Rounded surface card.
lv_obj_t *widget_card(lv_obj_t *parent, int x, int y, int w, int h);
// Full-circle progress ring centred on the screen, value 0..1000 (per mille), starting at 12 o'clock.
lv_obj_t *widget_ring(
    lv_obj_t *parent, int diameter, int width, uint32_t color, uint32_t track, int per_mille);
// Area sparkline from normalised values (0..1).
lv_obj_t *widget_sparkline(
    lv_obj_t *parent, int x, int y, int w, int h, const float *v, int n, uint32_t color);
// Column chart from integer values.
lv_obj_t *widget_bars(lv_obj_t *parent, int x, int y, int w, int h, const int *v, int n, uint32_t color);
// Small rotating arc (the "spin" icon of the design).
lv_obj_t *widget_spinner(lv_obj_t *parent, int size, uint32_t color);
// Pulsing opacity animation (incident ring, autonomy arc).
void widget_pulse(lv_obj_t *obj, uint32_t period_ms);
// Slide a freshly created screen in from the right (+1) or left (-1) and delete `old` afterwards.
// A slide still running from an earlier call ends first: its outgoing screen is deleted at once.
void widget_slide_in(lv_obj_t *fresh, lv_obj_t *old, int direction);
// Deletes the screen a running slide is still moving out, if any. Call before deleting the
// screen that slide moved in, or that screen's slide (and with it the deletion) is lost.
void widget_slide_settle(void);
void widget_fade_in(lv_obj_t *obj, uint32_t duration_ms, uint32_t delay_ms);
