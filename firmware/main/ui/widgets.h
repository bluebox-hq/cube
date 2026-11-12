#pragma once

#include <stdbool.h>

#include "lvgl.h"

typedef struct {
    const char *icon; // LV_SYMBOL_* or NULL; its colour carries the state
    uint32_t icon_color;
    const char *title; // T_PRIMARY, one line
    const char *sub; // T_BODY, one line; may be NULL
    uint32_t sub_color; // 0 = C_MUTED
    bool is_new;
    bool spin; // animated spinner instead of `icon`
    bool ticker; // the title scrolls when it does not fit (the first row of a list only)
    bool no_icon; // no state icon: the text starts at the row's left edge
    // Fills the supporting line instead of `sub`: called with a flex row container (left to right,
    // vertically centred) at the line's place.
    void (*meta)(lv_obj_t *line, const void *ctx);
    const void *meta_ctx;
} widget_row_t;

// Rows a list screen shows: the top item and one more, at legible size. The rest is a count.
#define WIDGET_LIST_ROWS 2

// A large row (SAFE_W x ROW_H) at y: state icon, title, one supporting line.
// Ticker (screen set v2): a title that does not fit scrolls at WIDGET_TICKER_PX_S, resting
// WIDGET_TICKER_REST_MS before every loop, and comes round again after a dim bullet. One per screen.
#define WIDGET_TICKER_PX_S 60
#define WIDGET_TICKER_REST_MS 1500
// Length of one loop of the ticker on the screen built last, rest included; 0 when it has none. Reset it
// before building a screen.
uint32_t widget_ticker_loop_ms(void);
void widget_ticker_reset(void);
lv_obj_t *widget_row(lv_obj_t *parent, int y, const widget_row_t *r, lv_event_cb_t on_click, void *user_data);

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
// Between contexts: from below (+1) or above (-1); both screens are visible while they move.
void widget_slide_vertical(lv_obj_t *fresh, lv_obj_t *old, int direction);
// Ends a transition still running (the old screen is deleted, the new one put in place).
// Call before deleting or replacing the current screen.
void widget_transition_finish(void);
// Carousel progress: an arc over the edge ring that fills over `total_ms` (starting `elapsed_ms` in,
// when a screen is rebuilt mid-way), then calls `done`.
lv_obj_t *widget_progress_edge(
    lv_obj_t *parent, uint32_t color, uint32_t total_ms, uint32_t elapsed_ms, lv_anim_completed_cb_t done);
void widget_fade_in(lv_obj_t *obj, uint32_t duration_ms, uint32_t delay_ms);
// Entry animations (only while theme_entry_anim()): rise 14 px and fade in; a label drawn in left to right.
void widget_rise_in(lv_obj_t *obj, uint32_t delay_ms);
void widget_draw_in(lv_obj_t *label, uint32_t delay_ms);
