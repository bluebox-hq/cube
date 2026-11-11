#include "ui/logo.h"

#include "ui/theme.h"

// Source geometry: SVG viewBox "170 120 740 840" (docs/design, gen/logo.py).
#define VB_X 170
#define VB_Y 120
#define VB_W 740
#define VB_H 840

typedef struct {
    int16_t x, y;
} pt_t;

static const pt_t FACET_LEFT[] = {{262, 272}, {439, 162}, {439, 652}, {266, 755}, {262, 735}};
static const pt_t FACET_BOTTOM[] = {{439, 652}, {640, 737}, {640, 860}, {605, 912}, {287, 778}, {266, 755}};
static const pt_t FACET_RIGHT[] = {
    {640, 542}, {815, 435}, {818, 452}, {818, 745}, {795, 797}, {630, 907}, {640, 860}};
static const pt_t FACET_TOP[] = {{440, 453}, {615, 341}, {790, 410}, {815, 435}, {640, 542}, {610, 520}};

const uint32_t LOGO_BRAND[4] = {C_BLUE_DEEP, C_BLUE_DARK, C_BLUE, C_BLUE_PALE};
const uint32_t LOGO_AMBER[4] = {0xFF9F1C, 0xB86400, 0xFFB547, 0xFFD48A};
// Lighter than LOGO_BRAND: its dark facets vanish on black at the sleep brightness.
const uint32_t LOGO_SLEEP[4] = {0x2E7BFF, 0x1F5FE0, 0x73A8FF, 0xA9C2FF};

int logo_width_for(int height)
{
    return (height * VB_W + VB_H / 2) / VB_H;
}

static void facet(lv_layer_t *layer, const pt_t *pts, int n, lv_color_t color, float scale)
{
    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.color = color;
    dsc.opa = LV_OPA_COVER;
    for (int i = 1; i + 1 < n; i++) {
        const pt_t *tri[3] = {&pts[0], &pts[i], &pts[i + 1]};
        for (int k = 0; k < 3; k++) {
            dsc.p[k].x = (lv_value_precise_t)((tri[k]->x - VB_X) * scale);
            dsc.p[k].y = (lv_value_precise_t)((tri[k]->y - VB_Y) * scale);
        }
        lv_draw_triangle(layer, &dsc);
    }
}

static void free_buf(lv_event_t *e)
{
    lv_draw_buf_destroy(lv_event_get_user_data(e));
}

lv_obj_t *logo_create(lv_obj_t *parent, int height, const uint32_t palette[4])
{
    if (!palette) {
        palette = LOGO_BRAND;
    }
    int width = logo_width_for(height);
    lv_draw_buf_t *buf = lv_draw_buf_create(width, height, LV_COLOR_FORMAT_ARGB8888, 0);
    if (!buf) {
        return NULL;
    }
    lv_obj_t *canvas = lv_canvas_create(parent);
    lv_canvas_set_draw_buf(canvas, buf);
    lv_obj_add_event_cb(canvas, free_buf, LV_EVENT_DELETE, buf);
    lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_TRANSP);

    float scale = (float)height / VB_H;
    lv_layer_t layer;
    lv_canvas_init_layer(canvas, &layer);
    facet(&layer, FACET_LEFT, 5, C(palette[0]), scale);
    facet(&layer, FACET_BOTTOM, 6, C(palette[1]), scale);
    facet(&layer, FACET_RIGHT, 7, C(palette[2]), scale);
    facet(&layer, FACET_TOP, 6, C(palette[3]), scale);
    lv_canvas_finish_layer(canvas, &layer);
    return canvas;
}
