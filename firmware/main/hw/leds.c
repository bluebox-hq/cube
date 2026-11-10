#include "hw/leds.h"

#include <math.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "sdkconfig.h"

static const char *TAG = "leds";

#define LED_GPIO 16
#define RING 8
#define MAX_BRIGHTNESS 0.30f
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

typedef struct {
    uint8_t r, g, b;
} rgb_t;

static const rgb_t NEUTRAL = {200, 205, 215};

static led_strip_handle_t s_strip;
static cs_led_t s_faces[4];
static cs_led_t s_fields[CS_FIELD_COUNT] = {{CS_LED_GREY, CS_PAT_SOLID, CS_LED_OFF},
    {CS_LED_GREY, CS_PAT_SOLID, CS_LED_OFF}, {CS_LED_GREY, CS_PAT_SOLID, CS_LED_OFF}};
static bool s_enabled = true;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static rgb_t color_rgb(cs_led_color_t c)
{
    switch (c) {
    case CS_LED_BLUE:
        return (rgb_t){0, 82, 255};
    case CS_LED_WHITE:
        return (rgb_t){220, 225, 235};
    case CS_LED_GREEN:
        return (rgb_t){60, 220, 120};
    case CS_LED_AMBER:
        return (rgb_t){255, 150, 20};
    case CS_LED_RED:
        return (rgb_t){255, 40, 40};
    default:
        return (rgb_t){0, 0, 0};
    }
}

static void set_pixel(int index, rgb_t c, float level)
{
    float k = level * MAX_BRIGHTNESS;
    led_strip_set_pixel(s_strip, index, (uint32_t)(c.r * k), (uint32_t)(c.g * k), (uint32_t)(c.b * k));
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

static void render_fields(const cs_led_t *fields, bool enabled, float t)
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
        rgb_t c = grey ? NEUTRAL : color_rgb(color);
        for (int pos = 0; pos < FIELD; pos++) {
            float level = 0.f;
            if (!enabled || color == CS_LED_OFF) {
                level = 0.f;
            } else if (grey) {
                level = SIDE_FLOOR;
            } else if (alternate) {
                level = 0.1f + 0.9f * sinf((float)M_PI * phase);
            } else {
                level = pattern_level(l->pattern, t, pos, FIELD);
            }
            set_pixel(field_pixel(f, pos), c, level);
        }
    }
}
#endif

static void render(float t)
{
    cs_led_t faces[4];
    cs_led_t fields[CS_FIELD_COUNT];
    bool enabled;
    taskENTER_CRITICAL(&s_lock);
    memcpy(faces, s_faces, sizeof(faces));
    memcpy(fields, s_fields, sizeof(fields));
    enabled = s_enabled;
    taskEXIT_CRITICAL(&s_lock);

    for (int f = 0; f < 4; f++) {
        if (RING_OFFSET[f] < 0) {
            continue;
        }
        bool side = f == 2 || f == 3;
        bool floor_only = side && faces[f].color == CS_LED_OFF;
        rgb_t c = floor_only ? NEUTRAL : color_rgb(faces[f].color);
        for (int i = 0; i < RING; i++) {
            float level = 0.f;
            if (enabled && floor_only) {
                level = SIDE_FLOOR;
            } else if (enabled && faces[f].color != CS_LED_OFF) {
                level = pattern_level(faces[f].pattern, t, i, RING);
            }
            set_pixel(RING_OFFSET[f] + i, c, level);
        }
    }
#if CONFIG_CUBE_LED_FIELDS
    render_fields(fields, enabled, t);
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
