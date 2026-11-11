#include "hw/leds.h"

#include <math.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "sdkconfig.h"

static const char *TAG = "leds";

#define LED_GPIO 16
#define RING 8
#define MAX_BRIGHTNESS_DEFAULT 30 // percent; the web panel can set LEDS_MAX_MIN..LEDS_MAX_MAX
#define GAMMA 2.2f
#define FPS 30

// The whole WS2812B chain on IO16, in one place (firmware/README.md, "LEDs"):
//
//   enclosure v4.2 (default)          before v4.2 (CONFIG_CUBE_LED_TOP_RING)
//   0-7    left ring                  0-7    left ring
//   8-15   right ring                 8-15   top ring (twin `front`)
//   16-24  top field strip            16-23  right ring
//                                     24-32  top field strip, if fitted
//
// Twin order (front, back, left, right) -> first LED of that face's ring, -1 = no ring. `back` never had
// one; v4.2 replaced the top ring that showed `front` with the fields.
#if CONFIG_CUBE_LED_TOP_RING
#define RING_COUNT 3
static const int RING_OFFSET[4] = {8, -1, 0, 16};
#else
#define RING_COUNT 2
static const int RING_OFFSET[4] = {-1, -1, 0, 8};
#endif

// Top fields (ADR 0010): one uncut 9-LED strip, 3 LEDs per field, labelled OBSERVE | REPO | CODING from
// left to right. Data enters at the strip's DIN end; in v4.2 that is the right end, under CODING:
//   CODING 16-18 · REPO 19-21 · OBSERVE 22-24  (offset 16, DIN at CODING)
#define FIELD 3
#if CONFIG_CUBE_LED_FIELDS
#define FIELDS_OFFSET CONFIG_CUBE_LED_FIELDS_OFFSET
#define FIELDS_END (FIELDS_OFFSET + FIELD * CS_FIELD_COUNT)
#else
#define FIELDS_END 0
#endif
#define RINGS_END (RING * RING_COUNT)
#define LED_COUNT (FIELDS_END > RINGS_END ? FIELDS_END : RINGS_END)

// The side rings (faces 2 and 3, left and right) never go dark: with nothing to show they glow a soft
// neutral white at this level, so the cube still reads as on (offline, no state yet, a source down).
// The fields use the same glow for `grey` and as their fallback before any state arrives.
#define SIDE_FLOOR 0.12f
// Two states in one field: each colour shows for this long, fading through a dim point at the swap.
#define ALT_PERIOD_S 1.2f

// A colour after gamma correction: linear channel intensities 0..1.
typedef struct {
    float r, g, b;
} lin_t;

static led_strip_handle_t s_strip;
static cs_led_t s_faces[4];
static cs_led_t s_fields[CS_FIELD_COUNT] = {{CS_LED_GREY, CS_PAT_SOLID, CS_LED_OFF},
    {CS_LED_GREY, CS_PAT_SOLID, CS_LED_OFF}, {CS_LED_GREY, CS_PAT_SOLID, CS_LED_OFF}};
static bool s_enabled = true;
// Everything below is shared with the web panel's HTTP task and read by the LED task under s_lock.
static lin_t s_palette[LEDS_PALETTE_COUNT];
static int s_max_pct = MAX_BRIGHTNESS_DEFAULT;
static int s_max_preview_pct; // 0 = none
typedef struct {
    bool active;
    lin_t color;
    float level;
    unsigned targets;
    cs_led_pattern_t pattern;
    int64_t until_us; // the colour preview and the temporary cap both end here
} preview_t;
static preview_t s_preview;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

// The palette is gamma-corrected once, when it is set (the same as a lookup table per pixel, without one).
static lin_t linear(uint8_t r, uint8_t g, uint8_t b)
{
    return (lin_t){powf(r / 255.f, GAMMA), powf(g / 255.f, GAMMA), powf(b / 255.f, GAMMA)};
}

static const lin_t BLACK = {0.f, 0.f, 0.f};

static lin_t color_lin(const lin_t *palette, cs_led_color_t c)
{
    return c >= CS_LED_BLUE && c <= CS_LED_GREY ? palette[c - CS_LED_BLUE] : BLACK;
}

static uint32_t channel(float v)
{
    v = v * 255.f + 0.5f;
    return v <= 0.f ? 0 : v >= 255.f ? 255 : (uint32_t)v;
}

// `cap` is the brightness cap as a fraction of full scale; level and cap scale linearly in PWM.
static void set_pixel(int index, lin_t c, float level, float cap)
{
    float k = level * cap;
    led_strip_set_pixel(s_strip, index, channel(c.r * k), channel(c.g * k), channel(c.b * k));
}

// Level 0..1 of LED `i` of `n` in a ring or field for a pattern at time t.
static float pattern_level(cs_led_pattern_t pattern, float t, int i, int n)
{
    switch (pattern) {
    case CS_PAT_BREATHE: // slow sine between 25 % and 100 %
        return 0.625f + 0.375f * sinf(t * 2.f * (float)M_PI / 4.f);
    case CS_PAT_PULSE: // sharp beat every second
        return fmodf(t, 1.f) < 0.15f ? 1.f : 0.3f;
    case CS_PAT_SPIN: { // one bright LED travelling around the ring (along the field) with a tail
        float tail = n > FIELD ? 3.f : 1.5f;
        float head = fmodf(t * 1.5f, 1.f) * n;
        float d = fmodf(i - head + n, n);
        return d < tail ? 1.f - d / tail : 0.08f;
    }
    default:
        return 1.f;
    }
}

#if CONFIG_CUBE_LED_FIELDS
// Chain index of LED `pos` (0 = leftmost) of field `f`, counted left to right over the whole strip.
static int field_pixel(int f, int pos)
{
    int k = f * FIELD + pos;
#if CONFIG_CUBE_LED_FIELDS_DIN_AT_CODING
    return FIELDS_OFFSET + FIELD * CS_FIELD_COUNT - 1 - k; // data runs right to left
#else
    return FIELDS_OFFSET + k;
#endif
}

static void render_fields(
    const cs_led_t *fields, const lin_t *palette, const preview_t *pv, bool enabled, float t, float cap)
{
    for (int f = 0; f < CS_FIELD_COUNT; f++) {
        const cs_led_t *l = &fields[f];
        bool alternate = l->alt != CS_LED_OFF && l->color != CS_LED_OFF;
        // Alternating: colour and alt take turns every ALT_PERIOD_S, each rising and falling smoothly, so
        // the swap happens near the dim point instead of as a hard blink.
        int turn = (int)(t / ALT_PERIOD_S);
        float phase = fmodf(t, ALT_PERIOD_S) / ALT_PERIOD_S;
        cs_led_color_t color = alternate && (turn & 1) ? l->alt : l->color;
        bool grey = color == CS_LED_GREY;
        lin_t c = color_lin(palette, color);
        bool preview = pv->active && (pv->targets & (LEDS_T_OBSERVE << f));
        for (int pos = 0; pos < FIELD; pos++) {
            float level = 0.f;
            if (preview) {
                c = pv->color;
                level = enabled ? pv->level * pattern_level(pv->pattern, t, pos, FIELD) : 0.f;
            } else if (!enabled || color == CS_LED_OFF) {
                level = 0.f;
            } else if (grey) {
                level = SIDE_FLOOR;
            } else if (alternate) {
                level = 0.1f + 0.9f * sinf((float)M_PI * phase);
            } else {
                level = pattern_level(l->pattern, t, pos, FIELD);
            }
            set_pixel(field_pixel(f, pos), c, level, cap);
        }
    }
}
#endif

static void render(float t)
{
    cs_led_t faces[4];
    cs_led_t fields[CS_FIELD_COUNT];
    lin_t palette[LEDS_PALETTE_COUNT];
    preview_t pv;
    bool enabled;
    int max_pct;
    int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&s_lock);
    if ((s_preview.active || s_max_preview_pct) && now > s_preview.until_us) {
        s_preview.active = false; // nobody touched the panel for LEDS_PREVIEW_S: back to the state
        s_max_preview_pct = 0;
    }
    memcpy(faces, s_faces, sizeof(faces));
    memcpy(fields, s_fields, sizeof(fields));
    memcpy(palette, s_palette, sizeof(palette));
    pv = s_preview;
    enabled = s_enabled;
    max_pct = s_max_preview_pct ? s_max_preview_pct : s_max_pct;
    taskEXIT_CRITICAL(&s_lock);
    float cap = max_pct / 100.f;

    for (int f = 0; f < 4; f++) {
        if (RING_OFFSET[f] < 0) {
            continue;
        }
        bool side = f == 2 || f == 3;
        bool floor_only = side && faces[f].color == CS_LED_OFF;
        lin_t c = floor_only ? palette[LEDS_PAL_NEUTRAL] : color_lin(palette, faces[f].color);
        unsigned bit = f == 2 ? LEDS_T_LEFT : f == 3 ? LEDS_T_RIGHT : LEDS_T_TOP;
        bool preview = pv.active && (pv.targets & bit);
        if (preview) {
            c = pv.color;
        }
        for (int i = 0; i < RING; i++) {
            float level = 0.f;
            if (preview) {
                level = enabled ? pv.level * pattern_level(pv.pattern, t, i, RING) : 0.f;
            } else if (enabled && floor_only) {
                level = SIDE_FLOOR;
            } else if (enabled && faces[f].color != CS_LED_OFF) {
                level = pattern_level(faces[f].pattern, t, i, RING);
            }
            set_pixel(RING_OFFSET[f] + i, c, level, cap);
        }
    }
#if CONFIG_CUBE_LED_FIELDS
    render_fields(fields, palette, &pv, enabled, t, cap);
#else
    (void)fields;
#endif
    led_strip_refresh(s_strip);
}

static void led_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    float t = 0.f;
    for (;;) {
        render(t);
        t += 1.f / FPS;
        vTaskDelayUntil(&last, pdMS_TO_TICKS(1000 / FPS));
    }
}

void leds_init(void)
{
    led_strip_config_t strip_cfg = {
        .strip_gpio_num = LED_GPIO,
        .max_leds = LED_COUNT,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags.invert_out = false,
    };
    led_strip_rmt_config_t rmt_cfg = {
        .resolution_hz = 10 * 1000 * 1000,
        .mem_block_symbols = 64,
        .flags.with_dma = false,
    };
    if (led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip) != ESP_OK) {
        ESP_LOGE(TAG, "led strip init failed");
        return;
    }
    led_strip_clear(s_strip);
    xTaskCreate(led_task, "leds", 3072, NULL, 3, NULL);
}

void leds_apply(const cs_led_t faces[4])
{
    taskENTER_CRITICAL(&s_lock);
    memcpy(s_faces, faces, sizeof(s_faces));
    taskEXIT_CRITICAL(&s_lock);
}

void leds_all(cs_led_color_t color, cs_led_pattern_t pattern)
{
    cs_led_t f[4];
    for (int i = 0; i < 4; i++) {
        f[i].color = color;
        f[i].pattern = pattern;
        f[i].alt = CS_LED_OFF;
    }
    leds_apply(f);
}

void leds_apply_fields(const cs_led_t fields[CS_FIELD_COUNT])
{
    taskENTER_CRITICAL(&s_lock);
    memcpy(s_fields, fields, sizeof(s_fields));
    taskEXIT_CRITICAL(&s_lock);
}

void leds_fields_all(cs_led_color_t color, cs_led_pattern_t pattern)
{
    cs_led_t f[CS_FIELD_COUNT];
    for (int i = 0; i < CS_FIELD_COUNT; i++) {
        f[i].color = color;
        f[i].pattern = pattern;
        f[i].alt = CS_LED_OFF;
    }
    leds_apply_fields(f);
}

void leds_fields_neutral(void)
{
    leds_fields_all(CS_LED_GREY, CS_PAT_SOLID);
}

void leds_off(void)
{
    leds_all(CS_LED_OFF, CS_PAT_SOLID);
}

void leds_set_enabled(bool enabled)
{
    taskENTER_CRITICAL(&s_lock);
    s_enabled = enabled;
    taskEXIT_CRITICAL(&s_lock);
}

void leds_set_palette(const uint8_t palette[LEDS_PALETTE_COUNT][3])
{
    lin_t lin[LEDS_PALETTE_COUNT];
    for (int i = 0; i < LEDS_PALETTE_COUNT; i++) {
        lin[i] = linear(palette[i][0], palette[i][1], palette[i][2]);
    }
    taskENTER_CRITICAL(&s_lock);
    memcpy(s_palette, lin, sizeof(s_palette));
    taskEXIT_CRITICAL(&s_lock);
}

static int clamp_max(int percent)
{
    return percent < LEDS_MAX_MIN ? LEDS_MAX_MIN : percent > LEDS_MAX_MAX ? LEDS_MAX_MAX : percent;
}

void leds_set_max_brightness(int percent)
{
    percent = clamp_max(percent);
    taskENTER_CRITICAL(&s_lock);
    s_max_pct = percent;
    taskEXIT_CRITICAL(&s_lock);
}

void leds_preview(uint8_t r, uint8_t g, uint8_t b, int level, unsigned targets, cs_led_pattern_t pattern)
{
    lin_t c = linear(r, g, b); // powf outside the critical section
    float l = (level < 0 ? 0 : level > 100 ? 100 : level) / 100.f;
    taskENTER_CRITICAL(&s_lock);
    s_preview.color = c;
    s_preview.level = l;
    s_preview.targets = targets & LEDS_T_ALL;
    s_preview.pattern = pattern;
    s_preview.until_us = esp_timer_get_time() + LEDS_PREVIEW_S * 1000000LL;
    s_preview.active = true;
    taskEXIT_CRITICAL(&s_lock);
}

void leds_preview_max(int percent)
{
    taskENTER_CRITICAL(&s_lock);
    s_max_preview_pct = percent > 0 ? clamp_max(percent) : 0;
    s_preview.until_us = esp_timer_get_time() + LEDS_PREVIEW_S * 1000000LL;
    taskEXIT_CRITICAL(&s_lock);
}

void leds_preview_stop(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_preview.active = false;
    s_max_preview_pct = 0;
    taskEXIT_CRITICAL(&s_lock);
}
