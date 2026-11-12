#include "ui/widgets.h"

#include <string.h>

#include "ui/theme.h"

#define ICON_W 40
// Entry animations: rows rise RISE_PX and fade in, one after the other.
#define RISE_PX 14
#define RISE_MS 350
#define ROW_STAGGER_MS 150
#define ROW_DELAY_MS(y) ((uint32_t)((y) > Y_ROW1 ? ((y) - Y_ROW1) / ROW_H : 0) * ROW_STAGGER_MS + 80)
#define DRAW_MS 350

// ---- ticker -----------------------------------------------------------------------------------

#define TICKER_GAP 48 // between the end of the title and its start again, a dim bullet in the middle

static uint32_t s_ticker_loop_ms;

uint32_t widget_ticker_loop_ms(void)
{
    return s_ticker_loop_ms;
}

void widget_ticker_reset(void)
{
    s_ticker_loop_ms = 0;
}

static void ticker_exec(void *var, int32_t v)
{
    lv_obj_set_style_translate_x(var, v, 0);
}

// The title in a clipped w-wide box at (x, y) of `parent`, scrolling when wider than w: one strip of
// "title  *  title" moved by one animation, so the loop is seamless and only this row is redrawn. False
// (and nothing created) when the title fits, or another ticker is already on the screen.
static bool ticker(lv_obj_t *parent, int x, int y, int w, const char *text)
{
    int tw = lv_text_get_width(text, (uint32_t)strlen(text), T_PRIMARY, 0);
    if (tw <= w || s_ticker_loop_ms != 0) {
        return false;
    }
    int h = lv_font_get_line_height(T_PRIMARY);
    lv_obj_t *box = theme_box(parent, x, y, w, h); // children outside it are clipped
    lv_obj_t *strip = theme_box(box, 0, 0, 2 * tw + TICKER_GAP, h);
    lv_obj_t *a = theme_label(strip, text, T_PRIMARY, C_TEXT);
    lv_obj_set_pos(a, 0, 0);
    lv_obj_t *dot = theme_label(strip, LV_SYMBOL_BULLET, T_PRIMARY, C_DIM);
    int dw = lv_text_get_width(LV_SYMBOL_BULLET, (uint32_t)strlen(LV_SYMBOL_BULLET), T_PRIMARY, 0);
    lv_obj_set_pos(dot, tw + (TICKER_GAP - dw) / 2, 0);
    lv_obj_t *b = theme_label(strip, text, T_PRIMARY, C_TEXT);
    lv_obj_set_pos(b, tw + TICKER_GAP, 0);

    uint32_t run_ms = (uint32_t)(tw + TICKER_GAP) * 1000 / WIDGET_TICKER_PX_S;
    lv_anim_t an;
    lv_anim_init(&an);
    lv_anim_set_var(&an, strip);
    lv_anim_set_exec_cb(&an, ticker_exec);
    lv_anim_set_values(&an, 0, -(tw + TICKER_GAP));
    lv_anim_set_duration(&an, run_ms);
    lv_anim_set_delay(&an, WIDGET_TICKER_REST_MS);
    lv_anim_set_repeat_delay(&an, WIDGET_TICKER_REST_MS);
    lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&an);
    s_ticker_loop_ms = WIDGET_TICKER_REST_MS + run_ms;
    return true;
}

lv_obj_t *widget_row(lv_obj_t *parent, int y, const widget_row_t *r, lv_event_cb_t on_click, void *user_data)
{
    lv_obj_t *row = theme_box(parent, SAFE_X, y, SAFE_W, ROW_H);
    lv_obj_set_style_radius(row, 16, 0);
    if (r->is_new) {
        lv_obj_t *bar = theme_box(row, 0, 14, 4, ROW_H - 28);
        lv_obj_set_style_bg_color(bar, C(C_NEW_BAR), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(bar, 2, 0);
    }
    if (on_click) {
        lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(row, C(C_SURFACE), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
        lv_obj_add_event_cb(row, on_click, LV_EVENT_CLICKED, user_data);
    }

    int x = 12;
    int line1 = lv_font_get_line_height(T_PRIMARY);
    if (r->spin) {
        lv_obj_t *sp = widget_spinner(row, 26, C_TEXT);
        lv_obj_set_pos(sp, x + 4, 8 + (line1 - 26) / 2);
    } else if (r->icon) {
        lv_obj_t *ic = theme_label(row, r->icon, T_PRIMARY, r->icon_color);
        lv_obj_set_pos(ic, x, 8);
        if (theme_entry_anim() && !strcmp(r->icon, LV_SYMBOL_OK)) {
            widget_draw_in(ic, ROW_DELAY_MS(y) + 200);
        }
    }
    x += r->no_icon ? 0 : ICON_W;

    int text_w = SAFE_W - x - 8;
    if (!(r->ticker && ticker(row, x, 8, text_w, r->title))) {
        lv_obj_t *title = theme_line(row, r->title, T_PRIMARY, C_TEXT, text_w);
        lv_obj_set_pos(title, x, 8);
    }
    if (r->meta) {
        lv_obj_t *line = theme_box(row, x, 8 + line1 + 2, text_w, lv_font_get_line_height(T_BODY));
        lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(line, 8, 0);
        r->meta(line, r->meta_ctx);
    } else if (r->sub && r->sub[0]) {
        lv_obj_t *sub = theme_line(row, r->sub, T_BODY, r->sub_color ? r->sub_color : C_MUTED, text_w);
        lv_obj_set_pos(sub, x, 8 + line1 + 2);
    }
    if (theme_entry_anim()) {
        widget_rise_in(row, ROW_DELAY_MS(y));
    }
    return row;
}

static void rise_exec(void *var, int32_t v)
{
    // v 0..RISE_PX: position and text opacity together. Text opacity is inherited by the labels and,
    // unlike the object opacity, needs no off-screen layer.
    lv_obj_set_style_translate_y(var, RISE_PX - v, 0);
    lv_obj_set_style_text_opa(var, (lv_opa_t)(v * 255 / RISE_PX), 0);
}

void widget_rise_in(lv_obj_t *obj, uint32_t delay_ms)
{
    lv_obj_set_style_translate_y(obj, RISE_PX, 0);
    lv_obj_set_style_text_opa(obj, LV_OPA_TRANSP, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, rise_exec);
    lv_anim_set_values(&a, 0, RISE_PX);
    lv_anim_set_duration(&a, RISE_MS);
    lv_anim_set_delay(&a, delay_ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void width_exec(void *var, int32_t v)
{
    lv_obj_set_width(var, v);
}

void widget_draw_in(lv_obj_t *label, uint32_t delay_ms)
{
    // Revealed left to right, as if drawn: the label is clipped to a growing width.
    lv_obj_update_layout(label);
    int32_t w = lv_obj_get_width(label);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(label, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, label);
    lv_anim_set_exec_cb(&a, width_exec);
    lv_anim_set_values(&a, 0, w);
    lv_anim_set_duration(&a, DRAW_MS);
    lv_anim_set_delay(&a, delay_ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
}

lv_obj_t *widget_card(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *c = theme_box(parent, x, y, w, h);
    lv_obj_set_style_radius(c, 14, 0);
    lv_obj_set_style_bg_color(c, C(C_SURFACE), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(c, C(C_LINE2), 0);
    lv_obj_set_style_border_width(c, 1, 0);
    return c;
}

lv_obj_t *widget_ring(
    lv_obj_t *parent, int diameter, int width, uint32_t color, uint32_t track, int per_mille)
{
    lv_obj_t *arc = lv_arc_create(parent);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(arc, diameter, diameter);
    lv_obj_center(arc);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_range(arc, 0, 1000);
    lv_arc_set_value(arc, per_mille);
    lv_obj_set_style_arc_width(arc, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, C(track), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, C(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, track == 0 ? LV_OPA_TRANSP : LV_OPA_COVER, LV_PART_MAIN);
    return arc;
}

static lv_obj_t *chart_base(lv_obj_t *parent, int x, int y, int w, int h, int n, lv_chart_type_t type)
{
    lv_obj_t *ch = lv_chart_create(parent);
    lv_obj_remove_style_all(ch);
    lv_obj_remove_flag(ch, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(ch, x, y);
    lv_obj_set_size(ch, w, h);
    lv_chart_set_type(ch, type);
    lv_chart_set_point_count(ch, (uint32_t)n);
    lv_chart_set_div_line_count(ch, 0, 0);
    lv_chart_set_update_mode(ch, LV_CHART_UPDATE_MODE_SHIFT);
    lv_obj_set_style_size(ch, 0, 0, LV_PART_INDICATOR);
    return ch;
}

lv_obj_t *widget_sparkline(
    lv_obj_t *parent, int x, int y, int w, int h, const float *v, int n, uint32_t color)
{
    lv_obj_t *ch = chart_base(parent, x, y, w, h, n, LV_CHART_TYPE_LINE);
    lv_chart_set_axis_range(ch, LV_CHART_AXIS_PRIMARY_Y, 0, 1000);
    lv_obj_set_style_line_width(ch, 2, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(ch, C(C_BLUE_FILL), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(ch, LV_OPA_COVER, LV_PART_ITEMS);
    lv_obj_set_style_bg_grad_dir(ch, LV_GRAD_DIR_VER, LV_PART_ITEMS);
    lv_obj_set_style_bg_grad_color(ch, C(C_BG), LV_PART_ITEMS);
    lv_obj_set_style_bg_main_stop(ch, 0, LV_PART_ITEMS);
    lv_obj_set_style_bg_grad_stop(ch, 255, LV_PART_ITEMS);
    lv_chart_series_t *s = lv_chart_add_series(ch, C(color), LV_CHART_AXIS_PRIMARY_Y);
    for (int i = 0; i < n; i++) {
        float f = v[i] < 0 ? 0 : v[i] > 1 ? 1 : v[i];
        lv_chart_set_next_value(ch, s, (int32_t)(f * 1000));
    }
    return ch;
}

lv_obj_t *widget_bars(lv_obj_t *parent, int x, int y, int w, int h, const int *v, int n, uint32_t color)
{
    int max = 1;
    for (int i = 0; i < n; i++) {
        if (v[i] > max) {
            max = v[i];
        }
    }
    lv_obj_t *ch = chart_base(parent, x, y, w, h, n, LV_CHART_TYPE_BAR);
    lv_chart_set_axis_range(ch, LV_CHART_AXIS_PRIMARY_Y, 0, max);
    lv_obj_set_style_pad_column(ch, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(ch, 2, LV_PART_ITEMS);
    lv_chart_series_t *s = lv_chart_add_series(ch, C(color), LV_CHART_AXIS_PRIMARY_Y);
    for (int i = 0; i < n; i++) {
        lv_chart_set_next_value(ch, s, v[i] > 0 ? v[i] : 0);
    }
    return ch;
}

static void spin_exec(void *var, int32_t v)
{
    lv_arc_set_rotation(var, v);
}

lv_obj_t *widget_spinner(lv_obj_t *parent, int size, uint32_t color)
{
    lv_obj_t *arc = lv_arc_create(parent);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(arc, size, size);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_angles(arc, 0, 90);
    lv_arc_set_range(arc, 0, 100);
    lv_obj_set_style_arc_width(arc, 3, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 3, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, C(C_DOT), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, C(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, arc);
    lv_anim_set_exec_cb(&a, spin_exec);
    lv_anim_set_values(&a, 0, 360);
    lv_anim_set_duration(&a, 1100);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
    return arc;
}

static void opa_exec(void *var, int32_t v)
{
    lv_obj_set_style_opa(var, (lv_opa_t)v, 0);
}

void widget_pulse(lv_obj_t *obj, uint32_t period_ms)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, opa_exec);
    lv_anim_set_values(&a, 255, 115);
    lv_anim_set_duration(&a, period_ms / 2);
    lv_anim_set_reverse_duration(&a, period_ms / 2);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
}

static void x_exec(void *var, int32_t v)
{
    lv_obj_set_x(var, v);
}

static void y_exec(void *var, int32_t v)
{
    lv_obj_set_y(var, v);
}

// The transition in flight: the screen coming in and the one going out (deleted at the end).
// Every new slide and every render() ends the previous transition first (widget_transition_finish),
// so the outgoing screen is never left behind: lv_anim_start() removes an earlier animation with the
// same var and exec_cb (lv_anim.c, remove_concurrent_anims), which used to drop the completed
// callback that deleted it (#32).
static lv_obj_t *s_entering, *s_leaving;

static void slide_done(lv_anim_t *a)
{
    (void)a;
    if (s_leaving) {
        lv_obj_delete(s_leaving);
    }
    s_leaving = NULL;
    s_entering = NULL;
}

void widget_transition_finish(void)
{
    if (s_entering) {
        // Deleting the animation does not run its completed callback, so clean up here.
        lv_anim_delete(s_entering, x_exec);
        lv_anim_delete(s_entering, y_exec);
        lv_obj_set_pos(s_entering, 0, 0);
    }
    if (s_leaving) {
        lv_obj_delete(s_leaving);
    }
    s_entering = NULL;
    s_leaving = NULL;
}

static void slide(lv_obj_t *fresh, lv_obj_t *old, int dx, int dy, uint32_t ms)
{
    if (s_leaving == old || s_leaving == fresh) {
        s_leaving = NULL; // cannot happen; never delete what we are about to animate
    }
    widget_transition_finish();
    lv_anim_exec_xcb_t exec = dx ? x_exec : y_exec;
    int from = dx ? dx * SCREEN_W : dy * SCREEN_H;
    if (dx) {
        lv_obj_set_x(fresh, from);
    } else {
        lv_obj_set_y(fresh, from);
    }
    s_entering = fresh;
    s_leaving = old;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, fresh);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, 0);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, slide_done);
    lv_anim_start(&a);
    if (old) {
        // Both screens move together, so the seam between them is visible on the way.
        lv_anim_t b = a;
        lv_anim_set_var(&b, old);
        lv_anim_set_values(&b, 0, -from);
        lv_anim_set_completed_cb(&b, NULL);
        lv_anim_start(&b);
    }
}

void widget_slide_in(lv_obj_t *fresh, lv_obj_t *old, int direction)
{
    slide(fresh, old, direction >= 0 ? 1 : -1, 0, 260);
}

void widget_slide_vertical(lv_obj_t *fresh, lv_obj_t *old, int direction)
{
    slide(fresh, old, 0, direction >= 0 ? 1 : -1, 340);
}

static void arc_value_exec(void *var, int32_t v)
{
    lv_arc_set_value(var, v);
}

lv_obj_t *widget_progress_edge(
    lv_obj_t *parent, uint32_t color, uint32_t total_ms, uint32_t elapsed_ms, lv_anim_completed_cb_t done)
{
    if (elapsed_ms >= total_ms) {
        elapsed_ms = total_ms ? total_ms - 1 : 0;
    }
    int32_t from = total_ms ? (int32_t)((uint64_t)elapsed_ms * 1000 / total_ms) : 0;
    lv_obj_t *arc = widget_ring(parent, SCREEN_W, RING_W, color, 0, from);
    lv_obj_set_style_arc_rounded(arc, false, LV_PART_INDICATOR);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, arc);
    lv_anim_set_exec_cb(&a, arc_value_exec);
    lv_anim_set_values(&a, from, 1000);
    lv_anim_set_duration(&a, total_ms - elapsed_ms);
    lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
    return arc;
}

void widget_fade_in(lv_obj_t *obj, uint32_t duration_ms, uint32_t delay_ms)
{
    lv_obj_set_style_opa(obj, LV_OPA_TRANSP, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, opa_exec);
    lv_anim_set_values(&a, 0, 255);
    lv_anim_set_duration(&a, duration_ms);
    lv_anim_set_delay(&a, delay_ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}
