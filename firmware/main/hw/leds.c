#include "hw/leds.h"

#include <math.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"

static const char *TAG = "leds";

#define LED_GPIO 16
#define RING 8
#define LED_COUNT (RING * 3)
#define MAX_BRIGHTNESS 0.30f
#define FPS 30

// Twin order (front, back, left, right) -> first LED of that face's ring in the chain.
// The enclosure has the screen on the front, rings behind the left and right logos
// and under a round window on the top, chained left (0-7) -> top (8-15) -> right (16-23).
// The twin has no `top`: its `front` colour (the screen side) drives the top ring,
// and `back` has no ring.
static const int RING_OFFSET[4] = {8, -1, 0, 16};
// The side rings (faces 2 and 3, left and right) never go dark: with nothing to show they glow a soft
// neutral white at this level, so the cube still reads as on (offline, no state yet, a source down).
#define SIDE_FLOOR 0.12f

typedef struct {
    uint8_t r, g, b;
} rgb_t;

static const rgb_t NEUTRAL = {200, 205, 215};

static led_strip_handle_t s_strip;
static cs_led_t s_faces[4];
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

static void render(float t)
{
    cs_led_t faces[4];
    bool enabled;
    taskENTER_CRITICAL(&s_lock);
    memcpy(faces, s_faces, sizeof(faces));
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
                switch (faces[f].pattern) {
                case CS_PAT_BREATHE: // slow sine between 25 % and 100 %
                    level = 0.625f + 0.375f * sinf(t * 2.f * (float)M_PI / 4.f);
                    break;
                case CS_PAT_PULSE: // sharp beat every second
                    level = fmodf(t, 1.f) < 0.15f ? 1.f : 0.3f;
                    break;
                case CS_PAT_SPIN: { // one bright LED travelling around the ring with a tail
                    float head = fmodf(t * 1.5f, 1.f) * RING;
                    float d = fmodf(i - head + RING, RING);
                    level = d < 3.f ? 1.f - d / 3.f : 0.08f;
                    break;
                }
                default:
                    level = 1.f;
                }
            }
            set_pixel(RING_OFFSET[f] + i, c, level);
        }
    }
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
    }
    leds_apply(f);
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
