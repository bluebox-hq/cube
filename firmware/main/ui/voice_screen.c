#include "ui/voice_screen.h"

#include <stddef.h>
#include <string.h>

#include "ui/theme.h"

// Geometry: the visual sits above the middle, the words below it, both inside the safe band.
#define CX (SCREEN_W / 2)
#define CY 188
#define CORE_D 120 // the disc at rest
#define CORE_SWELL 36 // how much the disc grows at full level (listening)
#define HALO_GAP 26 // the level ring around the disc
#define HALO_SWELL 40
#define RIPPLES 2
#define RIPPLE_MIN CORE_D
#define RIPPLE_MAX 330
#define RIPPLE_MS 2200
#define TITLE_Y 304
#define HINT_Y 350
#define ARC_D (SCREEN_W - 2 * RING_W - 8)
#define ARC_W 6
#define BARS 5
#define BAR_W 12
#define BAR_GAP 9
#define BAR_MIN 10
#define BAR_MAX 64
#define DOTS 3
#define DOT_D 16
#define DOT_MS 1200
#define BREATH_MS 1100

// Only one voice screen exists at a time; these point into it and are cleared when it goes.
static struct {
    lv_obj_t *root, *core, *halo, *arc;
    lv_obj_t *ripples[RIPPLES];
    lv_obj_t *bars[BARS];
    voice_screen_kind_t kind;
    int32_t level; // smoothed, 0-1000
} s;

static void on_delete(lv_event_t *e)
{
    if (lv_event_get_target(e) == s.root) {
        memset(&s, 0, sizeof(s));
    }
}

static lv_obj_t *disc(lv_obj_t *parent, int d)
{
    lv_obj_t *o = theme_box(parent, CX - d / 2, CY - d / 2, d, d);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    return o;
}

static void center_at(lv_obj_t *o, int d)
{
    lv_obj_set_size(o, d, d);
    lv_obj_set_pos(o, CX - d / 2, CY - d / 2);
}

// v 0..1000: a ripple leaves the disc and fades; its strength follows the level (listening, speaking).
static void ripple_exec(void *var, int32_t v)
{
    center_at(var, RIPPLE_MIN + (RIPPLE_MAX - RIPPLE_MIN) * v / 1000);
    int32_t strength = s.kind == VOICE_SCREEN_THINKING ? 0 : 150 + s.level * 85 / 100; // 0.15..1
    lv_obj_set_style_opa(var, (lv_opa_t)(LV_OPA_COVER * strength / 1000 * (1000 - v) / 1000 * 7 / 10), 0);
}

static void breathe_exec(void *var, int32_t v)
{
    center_at(var, v);
}

// v 0..DOT_MS: bright once in the first half of its cycle.
static void dot_exec(void *var, int32_t v)
{
    int32_t half = DOT_MS / 2;
    int32_t up = v < half / 2 ? v * 2 : v < half ? (half - v) * 2 : 0;
    lv_obj_set_style_opa(var, (lv_opa_t)(90 + (LV_OPA_COVER - 90) * up / half), 0);
}

static void loop(lv_obj_t *obj, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms, uint32_t back,
    uint32_t delay)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_reverse_duration(&a, back);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_early_apply(&a, false);
    if (back) {
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    }
    lv_anim_start(&a);
}

// A microphone drawn with three shapes: capsule, cradle, stem.
static void mic_glyph(lv_obj_t *core, uint32_t color)
{
    lv_obj_t *capsule = theme_box(core, 0, 0, 30, 50);
    lv_obj_set_style_radius(capsule, 15, 0);
    lv_obj_set_style_bg_color(capsule, C(color), 0);
    lv_obj_set_style_bg_opa(capsule, LV_OPA_COVER, 0);
    lv_obj_align(capsule, LV_ALIGN_CENTER, 0, -12);
    lv_obj_t *cradle = lv_arc_create(core);
    lv_obj_remove_style_all(cradle);
    lv_obj_set_size(cradle, 52, 52);
    lv_arc_set_bg_angles(cradle, 0, 180); // the lower half, full: drawn as the indicator
    lv_arc_set_range(cradle, 0, 1);
    lv_arc_set_value(cradle, 1);
    lv_obj_set_style_arc_opa(cradle, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_width(cradle, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(cradle, C(color), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(cradle, true, LV_PART_INDICATOR);
    lv_obj_remove_flag(cradle, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(cradle, LV_ALIGN_CENTER, 0, -10);
    lv_obj_t *stem = theme_box(core, 0, 0, 5, 14);
    lv_obj_set_style_bg_color(stem, C(color), 0);
    lv_obj_set_style_bg_opa(stem, LV_OPA_COVER, 0);
    lv_obj_align(stem, LV_ALIGN_CENTER, 0, 26);
}

static void words(lv_obj_t *root, const theme_ctx_t *ctx, const char *title, const char *hint)
{
    if (title && title[0]) {
        theme_center(root, title, T_TITLE, C_TEXT, TITLE_Y);
    }
    if (hint && hint[0]) {
        int y = title && title[0] ? HINT_Y : TITLE_Y + 8;
        theme_paragraph(root, hint, T_BODY, ctx->secondary, y, 330, 2);
    }
}

lv_obj_t *voice_screen(lv_obj_t *parent, const theme_ctx_t *ctx, voice_screen_kind_t kind, const char *title,
    const char *hint, uint32_t alert)
{
    memset(&s, 0, sizeof(s));
    s.kind = kind;
    lv_obj_t *root = theme_context_screen(parent, ctx);
    s.root = root;
    lv_obj_add_event_cb(root, on_delete, LV_EVENT_DELETE, NULL);
    uint32_t accent = ctx->dot;

    if (kind == VOICE_SCREEN_ERROR) {
        lv_obj_t *core = disc(root, CORE_D);
        lv_obj_set_style_bg_color(core, C(alert == C_RED ? C_RED_FILL : C_AMBER_FILL), 0);
        lv_obj_set_style_bg_opa(core, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(core, 4, 0);
        lv_obj_set_style_border_color(core, C(alert), 0);
        lv_obj_t *mark = theme_label(core, "!", T_HERO, alert);
        lv_obj_align(mark, LV_ALIGN_CENTER, 0, 0);
        words(root, ctx, title, hint);
        return root;
    }

    if (kind != VOICE_SCREEN_THINKING) {
        for (int i = 0; i < RIPPLES; i++) {
            lv_obj_t *r = disc(root, RIPPLE_MIN);
            lv_obj_set_style_border_width(r, 3, 0);
            lv_obj_set_style_border_color(r, C(accent), 0);
            lv_obj_set_style_opa(r, LV_OPA_TRANSP, 0);
            loop(r, ripple_exec, 0, 1000, RIPPLE_MS, 0, (uint32_t)i * RIPPLE_MS / RIPPLES);
            s.ripples[i] = r;
        }
    }
    if (kind == VOICE_SCREEN_LISTENING) {
        s.halo = disc(root, CORE_D + HALO_GAP);
        lv_obj_set_style_border_width(s.halo, 4, 0);
        lv_obj_set_style_border_color(s.halo, C(accent), 0);
        lv_obj_set_style_border_opa(s.halo, LV_OPA_40, 0);
    }

    s.core = disc(root, CORE_D);
    lv_obj_set_style_bg_color(s.core, C(accent), 0);
    lv_obj_set_style_bg_opa(s.core, kind == VOICE_SCREEN_LISTENING ? LV_OPA_COVER : LV_OPA_30, 0);
    lv_obj_set_style_border_width(s.core, 3, 0);
    lv_obj_set_style_border_color(s.core, C(accent), 0);

    switch (kind) {
    case VOICE_SCREEN_LISTENING:
        mic_glyph(s.core, ctx->bg);
        // The 15 s a question may take, filling clockwise from the top along the edge.
        s.arc = lv_arc_create(root);
        lv_obj_remove_style_all(s.arc);
        lv_obj_set_size(s.arc, ARC_D, ARC_D);
        lv_obj_center(s.arc);
        lv_arc_set_rotation(s.arc, 270);
        lv_arc_set_bg_angles(s.arc, 0, 360);
        lv_arc_set_range(s.arc, 0, 1000);
        lv_arc_set_value(s.arc, 0);
        lv_obj_set_style_arc_width(s.arc, ARC_W, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s.arc, C(accent), LV_PART_INDICATOR);
        lv_obj_set_style_arc_rounded(s.arc, true, LV_PART_INDICATOR);
        lv_obj_set_style_arc_opa(s.arc, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_remove_flag(s.arc, LV_OBJ_FLAG_CLICKABLE);
        break;
    case VOICE_SCREEN_THINKING: {
        loop(s.core, breathe_exec, CORE_D - 16, CORE_D + 8, BREATH_MS, BREATH_MS, 0);
        int w = DOTS * DOT_D + (DOTS - 1) * 12;
        for (int i = 0; i < DOTS; i++) {
            lv_obj_t *d = theme_box(root, CX - w / 2 + i * (DOT_D + 12), CY - DOT_D / 2, DOT_D, DOT_D);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(d, C(C_TEXT), 0);
            lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
            lv_obj_set_style_opa(d, 90, 0);
            loop(d, dot_exec, 0, DOT_MS, DOT_MS, 0, (uint32_t)i * DOT_MS / 6);
        }
        break;
    }
    default: { // speaking
        int w = BARS * BAR_W + (BARS - 1) * BAR_GAP;
        for (int i = 0; i < BARS; i++) {
            lv_obj_t *b =
                theme_box(root, CX - w / 2 + i * (BAR_W + BAR_GAP), CY - BAR_MIN / 2, BAR_W, BAR_MIN);
            lv_obj_set_style_radius(b, BAR_W / 2, 0);
            lv_obj_set_style_bg_color(b, C(C_TEXT), 0);
            lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
            s.bars[i] = b;
        }
        break;
    }
    }
    words(root, ctx, title, hint);
    voice_screen_level(0);
    return root;
}

void voice_screen_level(int level)
{
    if (!s.root) {
        return;
    }
    int32_t target = (level < 0 ? 0 : level > 100 ? 100 : level) * 10;
    // Quick to rise, slower to fall, like a VU meter.
    s.level += (target - s.level) * (target > s.level ? 6 : 2) / 10;
    if (s.kind == VOICE_SCREEN_LISTENING && s.core && s.halo) {
        int core = CORE_D + CORE_SWELL * s.level / 1000;
        center_at(s.core, core);
        center_at(s.halo, core + HALO_GAP + HALO_SWELL * s.level / 1000);
        lv_obj_set_style_border_opa(
            s.halo, (lv_opa_t)(LV_OPA_30 + (LV_OPA_COVER - LV_OPA_30) * s.level / 1000), 0);
    } else if (s.kind == VOICE_SCREEN_SPEAKING) {
        // Each bar has its own weight and a slow wobble, so a steady voice still moves.
        static const int8_t WEIGHT[BARS] = {5, 8, 10, 8, 5};
        uint32_t t = lv_tick_get();
        for (int i = 0; i < BARS; i++) {
            if (!s.bars[i]) {
                continue;
            }
            int32_t phase = (int32_t)((t / 7 + (uint32_t)i * 97) % 200);
            int32_t wobble = phase < 100 ? phase : 200 - phase; // 0..100
            int32_t h = BAR_MIN +
                (BAR_MAX - BAR_MIN) * s.level / 1000 * WEIGHT[i] / 10 * (70 + wobble * 3 / 10) / 100;
            lv_obj_set_height(s.bars[i], h);
            lv_obj_set_y(s.bars[i], CY - h / 2);
        }
    }
}

void voice_screen_progress(int permille)
{
    if (s.arc) {
        lv_arc_set_value(s.arc, permille < 0 ? 0 : permille > 1000 ? 1000 : permille);
    }
}
