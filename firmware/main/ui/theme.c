#include "ui/theme.h"

static void reset(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
}

lv_obj_t *theme_box(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *o = lv_obj_create(parent);
    reset(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    return o;
}

lv_obj_t *theme_screen(lv_obj_t *parent)
{
    lv_obj_t *o = theme_box(parent, 0, 0, SCREEN_W, SCREEN_H);
    lv_obj_set_style_bg_color(o, C(C_BG), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

lv_obj_t *theme_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, C(color), 0);
    lv_label_set_text(l, text);
    return l;
}

lv_obj_t *theme_center(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y)
{
    lv_obj_t *l = theme_label(parent, text, font, color);
    lv_obj_set_width(l, SCREEN_W);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(l, 0, y);
    return l;
}

lv_obj_t *theme_paragraph(
    lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y, int w)
{
    lv_obj_t *l = theme_label(parent, text, font, color);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_pos(l, (SCREEN_W - w) / 2, y);
    return l;
}

lv_obj_t *theme_header(lv_obj_t *parent, const char *text, int y, uint32_t color)
{
    lv_obj_t *l = theme_center(parent, text, F_14, color, y);
    lv_obj_set_style_text_letter_space(l, 2, 0);
    return l;
}

lv_obj_t *theme_chip(lv_obj_t *parent, const char *text, uint32_t fg, uint32_t bg)
{
    lv_obj_t *o = lv_obj_create(parent);
    reset(o);
    lv_obj_set_size(o, LV_SIZE_CONTENT, 22);
    lv_obj_set_style_radius(o, 6, 0);
    lv_obj_set_style_bg_color(o, C(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(o, C(fg), 0);
    lv_obj_set_style_border_opa(o, LV_OPA_40, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_pad_hor(o, 8, 0);
    lv_obj_t *l = theme_label(o, text, F_12, fg);
    lv_obj_center(l);
    return o;
}

lv_obj_t *theme_button(lv_obj_t *parent, const char *text, uint32_t bg, uint32_t fg, int x, int y, int w)
{
    lv_obj_t *o = lv_obj_create(parent);
    reset(o);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, 58);
    lv_obj_set_style_radius(o, 29, 0);
    lv_obj_set_style_bg_color(o, C(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_lighten(C(bg), 40), LV_STATE_PRESSED);
    lv_obj_t *l = theme_label(o, text, F_18, fg);
    lv_obj_center(l);
    return o;
}

lv_obj_t *theme_footer(lv_obj_t *parent, const char *text, int bottom, uint32_t color)
{
    lv_obj_t *l = theme_center(parent, text, F_14, color, 0);
    lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -bottom);
    return l;
}

void theme_dots(lv_obj_t *parent, int n, int on)
{
    int total = n * 7 + (n - 1) * 7 + 11; // the active dot is 18 wide
    int x = (SCREEN_W - total) / 2;
    for (int i = 0; i < n; i++) {
        int w = i == on ? 18 : 7;
        lv_obj_t *d = theme_box(parent, x, SCREEN_H - 30 - 7, w, 7);
        lv_obj_set_style_radius(d, 4, 0);
        lv_obj_set_style_bg_color(d, C(i == on ? C_TEXT : C_DOT), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        x += w + 7;
    }
}
