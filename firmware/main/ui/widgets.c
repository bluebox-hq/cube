#include "ui/widgets.h"

#include "ui/theme.h"

#define LIST_X 63
#define LIST_W 340
#define ROW_H 52

lv_obj_t *widget_list(lv_obj_t *parent, int y)
{
    lv_obj_t *list = theme_box(parent, LIST_X, y, LIST_W, SCREEN_H - y - 60);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 0, 0);
    return list;
}

lv_obj_t *widget_row(lv_obj_t *list, const widget_row_t *r, lv_event_cb_t on_click, void *user_data)
{
    lv_obj_t *row = theme_box(list, 0, 0, LIST_W, ROW_H);
    lv_obj_set_style_border_color(row, C(C_LINE), 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);
    if (r->is_new) {
        lv_obj_t *bar = theme_box(row, 0, 10, 3, ROW_H - 20);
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
    if (r->spin) {
        lv_obj_t *sp = widget_spinner(row, 18, C_TEXT);
        lv_obj_set_pos(sp, x + 3, (ROW_H - 18) / 2);
    } else if (r->icon) {
        lv_obj_t *ic = theme_label(row, r->icon, F_18, r->icon_color);
        lv_obj_set_pos(ic, x, 0);
        lv_obj_set_size(ic, 24, ROW_H);
        lv_obj_set_style_text_align(ic, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_top(ic, (ROW_H - 18) / 2, 0);
    }
    x += 24 + 12;

    int right_w = 0;
    if (r->chip) {
        lv_obj_t *chip = theme_chip(row, r->chip, r->chip_fg, r->chip_bg);
        lv_obj_align(chip, LV_ALIGN_RIGHT_MID, 0, 0);
        lv_obj_update_layout(chip);
        right_w = lv_obj_get_width(chip) + 10;
    }
    int text_w = LIST_W - x - right_w;
    bool two = r->sub && r->sub[0];
    lv_obj_t *title = theme_label(row, r->title, two ? F_16 : F_18, C_TEXT);
    lv_obj_set_width(title, text_w);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(title, x, two ? 7 : (ROW_H - 18) / 2);
    if (two) {
        lv_obj_t *sub = theme_label(row, r->sub, F_12, C_MUTED);
        lv_obj_set_width(sub, text_w);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(sub, x, 29);
    }
    return row;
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

// The screen on its way out. It is deleted when its slide completes, or at once by the next
// slide or by widget_slide_settle(), so it is never left behind: lv_anim_start() removes an
// earlier animation with the same var and exec_cb (lv_anim.c, remove_concurrent_anims), which
// used to drop the completed callback that deleted it.
static lv_obj_t *s_leaving;

static void delete_old(lv_anim_t *a)
{
    lv_obj_t *old = lv_anim_get_user_data(a);
    if (old && old == s_leaving) {
        s_leaving = NULL;
        lv_obj_delete(old);
    }
}

void widget_slide_settle(void)
{
    lv_obj_t *old = s_leaving;
    s_leaving = NULL;
    if (old) {
        lv_obj_delete(old); // also removes its slide animation
    }
}

void widget_slide_in(lv_obj_t *fresh, lv_obj_t *old, int direction)
{
    if (s_leaving == old || s_leaving == fresh) {
        s_leaving = NULL; // cannot happen; never delete what we are about to animate
    }
    widget_slide_settle();
    int from = direction >= 0 ? SCREEN_W : -SCREEN_W;
    lv_obj_set_x(fresh, from);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, fresh);
    lv_anim_set_exec_cb(&a, x_exec);
    lv_anim_set_values(&a, from, 0);
    lv_anim_set_duration(&a, 260);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_user_data(&a, old);
    lv_anim_set_completed_cb(&a, delete_old);
    lv_anim_start(&a);
    if (old) {
        s_leaving = old;
        lv_anim_t b;
        lv_anim_init(&b);
        lv_anim_set_var(&b, old);
        lv_anim_set_exec_cb(&b, x_exec); // replaces a slide-in still running on `old`
        lv_anim_set_values(&b, lv_obj_get_x(old), -from);
        lv_anim_set_duration(&b, 260);
        lv_anim_set_path_cb(&b, lv_anim_path_ease_out);
        lv_anim_start(&b);
    }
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
