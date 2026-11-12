#include "ui/theme.h"

const theme_ctx_t THEME_CTX_BLUEBOX = {.bg = C_CTX_BB_BG,
    .ring = C_CTX_BB_RING,
    .header = C_MUTED,
    .secondary = C_MUTED,
    .dot = C_CTX_BB_DOT,
    .dot_off = C_DOT};
const theme_ctx_t THEME_CTX_GITHUB = {.bg = C_CTX_GH_BG,
    .ring = C_CTX_GH_RING,
    .header = C_MUTED,
    .secondary = C_MUTED,
    .dot = C_CTX_GH_DOT,
    .dot_off = C_CTX_GH_DOT_OFF};
const theme_ctx_t THEME_CTX_AGENT = {.bg = C_CTX_AGENT_BG,
    .ring = C_CTX_AGENT_RING,
    .header = C_CTX_AGENT_RING,
    .secondary = C_CTX_AGENT_TEXT2,
    .dot = C_CTX_AGENT_RING,
    .dot_off = C_CTX_AGENT_DOT_OFF};

static const theme_ctx_t *s_ctx = &THEME_CTX_BLUEBOX;
static bool s_entry_anim;

void theme_set_context(const theme_ctx_t *ctx)
{
    s_ctx = ctx ? ctx : &THEME_CTX_BLUEBOX;
}

const theme_ctx_t *theme_context(void)
{
    return s_ctx;
}

void theme_set_entry_anim(bool on)
{
    s_entry_anim = on;
}

bool theme_entry_anim(void)
{
    return s_entry_anim;
}

#define POP_FROM (LV_SCALE_NONE * 9 / 10)
#define POP_MS 400

static void scale_exec(void *var, int32_t v)
{
    lv_obj_set_style_transform_scale(var, v, 0);
}

void theme_pop_in(lv_obj_t *obj, int w, int h)
{
    lv_obj_set_style_transform_pivot_x(obj, w / 2, 0);
    lv_obj_set_style_transform_pivot_y(obj, h / 2, 0);
    lv_obj_set_style_transform_scale(obj, POP_FROM, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, scale_exec);
    lv_anim_set_values(&a, POP_FROM, LV_SCALE_NONE);
    lv_anim_set_duration(&a, POP_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    lv_anim_start(&a);
}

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

lv_obj_t *theme_context_screen(lv_obj_t *parent, const theme_ctx_t *ctx)
{
    lv_obj_t *o = theme_screen(parent);
    lv_obj_set_style_bg_color(o, C(ctx->bg), 0);
    // The ring is the root's own border, so it costs no extra object.
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(o, C(ctx->ring), 0);
    lv_obj_set_style_border_width(o, RING_W, 0);
    lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
    return o;
}

lv_obj_t *theme_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, C(color), 0);
    lv_label_set_text(l, text ? text : "");
    return l;
}

lv_obj_t *theme_line(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int w)
{
    lv_obj_t *l = theme_label(parent, text, font, color);
    // LVGL only truncates with "..." when the label height is fixed; otherwise it wraps.
    lv_obj_set_size(l, w, lv_font_get_line_height(font));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    return l;
}

lv_obj_t *theme_center(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y)
{
    lv_obj_t *l = theme_line(parent, text, font, color, SAFE_W);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, SAFE_X, y);
    return l;
}

lv_obj_t *theme_paragraph(
    lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color, int y, int w, int lines)
{
    lv_obj_t *l = theme_label(parent, text, font, color);
    lv_obj_set_width(l, w);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(l, lines * lv_font_get_line_height(font));
    lv_obj_set_pos(l, (SCREEN_W - w) / 2, y);
    return l;
}

lv_obj_t *theme_header(lv_obj_t *parent, const char *text, uint32_t color)
{
    lv_obj_t *l = theme_center(parent, text, T_BODY, color, Y_HEADER);
    lv_obj_set_style_text_letter_space(l, 1, 0);
    return l;
}

lv_obj_t *theme_context_header(lv_obj_t *parent, const char *text)
{
    // The context in words, not only in colour (screen set v2). One line ("BLUEBOX - INVESTIGATIONS")
    // would not fit the circle at Y_HEADER, so the tag sits above the label.
    const char *tag = s_ctx == &THEME_CTX_BLUEBOX ? "BLUEBOX" : s_ctx == &THEME_CTX_GITHUB ? "REPO" : NULL;
    if (tag) {
        lv_obj_t *t =
            theme_center(parent, tag, T_BODY, s_ctx == &THEME_CTX_BLUEBOX ? C_BLUE_PALE : C_TEXT2, Y_CONTEXT);
        lv_obj_set_style_text_letter_space(t, 4, 0);
    }
    lv_obj_t *l = theme_center(parent, text, T_BODY, tag ? C_TEXT : s_ctx->header, Y_HEADER);
    lv_obj_set_style_text_letter_space(l, tag ? 3 : 1, 0);
    return l;
}

void theme_hero(lv_obj_t *parent, const char *value, uint32_t value_color, const char *suffix,
    uint32_t suffix_color, int y)
{
    lv_obj_t *v = theme_label(parent, value, T_HERO, value_color);
    lv_obj_t *s = suffix && suffix[0] ? theme_label(parent, suffix, T_PRIMARY, suffix_color) : NULL;
    lv_obj_update_layout(v);
    int vw = lv_obj_get_width(v);
    int sw = 0;
    if (s) {
        lv_obj_update_layout(s);
        sw = lv_obj_get_width(s);
        if (vw + 10 + sw > SAFE_W) {
            sw = SAFE_W - vw - 10;
            lv_obj_set_size(s, sw, lv_font_get_line_height(T_PRIMARY));
            lv_label_set_long_mode(s, LV_LABEL_LONG_MODE_DOTS);
        }
    }
    int x = (SCREEN_W - vw - (s ? 10 + sw : 0)) / 2;
    lv_obj_set_pos(v, x, y);
    if (s_entry_anim) {
        theme_pop_in(v, vw, lv_font_get_line_height(T_HERO));
    }
    if (s) {
        // Baseline of the suffix on the baseline of the value.
        int dy = lv_font_get_line_height(T_HERO) - lv_font_get_line_height(T_PRIMARY) - 4;
        lv_obj_set_pos(s, x + vw + 10, y + dy);
    }
}

lv_obj_t *theme_chip(lv_obj_t *parent, const char *text, uint32_t fg, uint32_t bg)
{
    lv_obj_t *o = lv_obj_create(parent);
    reset(o);
    lv_obj_set_size(o, LV_SIZE_CONTENT, 38);
    lv_obj_set_style_radius(o, 10, 0);
    lv_obj_set_style_bg_color(o, C(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(o, C(fg), 0);
    lv_obj_set_style_border_opa(o, LV_OPA_40, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_pad_hor(o, 12, 0);
    lv_obj_t *l = theme_label(o, text, T_BODY, fg);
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
    lv_obj_t *l = theme_label(o, text, T_BODY, fg);
    lv_obj_center(l);
    return o;
}

lv_obj_t *theme_footer(lv_obj_t *parent, const char *text, uint32_t color)
{
    return theme_center(parent, text, T_BODY, color, Y_FOOT);
}

void theme_dots(lv_obj_t *parent, int n, int on)
{
    int total = n * 9 + (n - 1) * 8 + 13; // the active dot is 22 wide
    int x = (SCREEN_W - total) / 2;
    for (int i = 0; i < n; i++) {
        int w = i == on ? 22 : 9;
        lv_obj_t *d = theme_box(parent, x, SCREEN_H - 30 - 9, w, 9);
        lv_obj_set_style_radius(d, 5, 0);
        lv_obj_set_style_bg_color(d, C(i == on ? s_ctx->dot : s_ctx->dot_off), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        x += w + 8;
    }
}
